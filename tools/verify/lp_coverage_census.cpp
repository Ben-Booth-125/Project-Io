// lp_coverage_census — BL-1351 (does generation's seeded Logistic Point
// sourcing cover every nation?). BL-1843 (LP cost model): the pool's cover is no longer
// production's gate and the seeding no longer lays a chain to every consumer, so rule 3
// is re-ruled onto the bill: EVERY CONSUMER HAS A HAUL ROUTE to its market centre (the bill
// pass's own `lp_quote_tile`), read per consumer with no excuse taken (`UC` reads the
// seeding's own stranded count beside it). A PURE READER: it builds the shipped campaign
// start, times the fold's `seed_logistics_sources` pass, and then measures what
// that pass left behind. Nothing here writes the world beyond the fold calls the
// app itself makes (LOGISTICS.md § Logistic Points, "One pool").
//
// The questions it answers, per nation and per seed:
//   * sources by network (road / rail / sea), and of the hubs THIS pass placed,
//     how many landed on a market centre_tile against a consumer's own tile.
//     That ratio decides whether a "centralised capital" picture can appear.
//   * pool against claim, and the realised margin against k_pool_margin (2.0).
//   * the coverage distribution over the nation's ground: the share of its tiles
//     at coverage 1, in the fade band (0 < c < 1) and at 0 — and the same over
//     its BUILDING tiles only, since those are what consume.
//   * points incident at the capital tile against the most distant covered tile,
//     plus mean points per tile in distance rings from the capital: the
//     diminishing-with-distance reading.
//   * landlocked against coastal, majors against minors.
//   * every nation whose pool falls short of its claim, named, with the shortfall.
//
// POINTS INCIDENT AT A TILE is this harness's own derived quantity, defined
// here and nowhere in src/world: the sum, over the host nation's running
// sources, of that source's made points x its reach at that tile
// (`lp_source_points[net] * building_supply_scalar(b) * lp_reach(net, d)`). The
// pool is not spatial — a nation spends one pool anywhere on its ground — so
// this is NOT a cap on what a tile can draw. It is the *shape of the source
// field*, which is the only thing a "points diminish with distance" question can
// be about.
//
// THE BEFORE BASELINE for three merged items (roads as edges; road tier reach
// 6/8/10 fading to double; rail 20 point-to-point). Re-runnable unchanged
// afterwards: every line is one record with named `key=value` fields, so a diff
// of two runs is a diff of numbers.
//
// A GATE ON THREE RULES (BL-1367; LOGISTICS.md § Where generation puts the sources):
// every capital holds a source; every capital is covered at full strength (under
// routing a tile's cover is at most 1, so that is the peak - NR-1063); every consumer
// has a haul route to its market centre (BL-1843: the bill, not the pool's cover, no
// excuse taken). One `R` line per seed and a
// `RULES` verdict; the exit code is 1 when any seed breaks a rule. Uncovered GROUND is
// not a rule - it is the room the logistics game is played in. Two more rules gate with
// the three: every capital stands on a city (`P`), and NO consumer is unconnectable (`UC`,
// BL-1420) - rule 3's excuse is checked, not trusted.
//
// Build:  bash tools/verify/build_lua_harness.sh lp_coverage_census
// Run:    build_gen/verify/lp_coverage_census.exe [--seeds 0,28,46]
//         bash tools/verify/par_seeds.sh lp_coverage_census --build

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/logistic_points.hpp"
#include "world/logistics.hpp"
#include "world/lp_bill.hpp"        // BL-1843: rule 3 reads the haul route
#include "world/placement_rules.hpp" // BL-1843: is_offshore_rig
#include "world/market_clearing.hpp"
#include "world/state_industry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct ring_acc
{
    double points = 0.0;
    long   tiles  = 0;
    void add(double p) { points += p; ++tiles; }
    double mean() const { return tiles > 0 ? points / static_cast<double>(tiles) : 0.0; }
};

/// Four distance rings from the capital, in grid steps.
constexpr int k_ring_edge[4] = {5, 10, 20, 1 << 30};

int ring_of(int d)
{
    for (int i = 0; i < 4; ++i)
        if (d <= k_ring_edge[i])
            return i;
    return 3;
}

struct nation_census
{
    entity_id   nation = null_entity;
    std::string name;
    bool        major    = false;
    bool        coastal  = false;
    int         tiles    = 0;
    int         sources[lp_network_count] = {0, 0, 0};
    int         hubs_centre = 0; ///< hubs this pass placed on a market centre_tile
    int         hubs_own    = 0; ///< ... and on a consumer's own tile
    double      pool  = 0.0;
    double      claim = 0.0;
    int         cov_full = 0, cov_fade = 0, cov_zero = 0;   ///< over its ground
    int         dry_tiles = 0;                              ///< ... of which DRY
    int         dry_full = 0, dry_fade = 0, dry_zero = 0;   ///< over its dry ground
    int         b_full = 0, b_fade = 0, b_zero = 0;         ///< over its BUILDING tiles
    int         c_full = 0, c_fade = 0, c_zero = 0;         ///< over its consumers
    double      cap_points = 0.0;
    double      max_points = 0.0;
    bool        has_capital = false; ///< BL-1367: a capital tile on the read body
    bool        cap_source  = false; ///< ... holding a running source of its own
    bool        cap_dark    = false; ///< ... or one that stands, idled by the funding gate
    float       cap_cover   = 0.0f;  ///< ... and its routed cover
    int         far_dist   = -1;
    double      far_points = 0.0;
    ring_acc    rings[4];
};

/// Manhattan grid distance, x wrapping as the LP walk's neighbour step wraps.
int grid_dist(const world& w, entity_id a, entity_id b)
{
    const auto ia = w.tiles.find(a), ib = w.tiles.find(b);
    if (ia == w.tiles.end() || ib == w.tiles.end() || ia->second.body != ib->second.body)
        return -1;
    const auto bit = w.bodies.find(ia->second.body);
    const int gw = bit != w.bodies.end() ? bit->second.grid_width : 0;
    int dx = std::abs(ia->second.grid_x - ib->second.grid_x);
    if (gw > 0 && dx > gw - dx)
        dx = gw - dx;
    return dx + std::abs(ia->second.grid_y - ib->second.grid_y);
}

struct bucket
{
    const char* label;
    int   nations = 0;
    double pool = 0.0, claim = 0.0;
    long  tiles = 0, cov_full = 0, cov_fade = 0, cov_zero = 0;
    long  dry_tiles = 0, dry_full = 0, dry_fade = 0, dry_zero = 0;
    long  b_full = 0, b_fade = 0, b_zero = 0;
    long  c_full = 0, c_fade = 0, c_zero = 0;
    int   hubs_centre = 0, hubs_own = 0;
    int   no_pool = 0;   ///< nations holding ground with no pool at all
    int   no_claim = 0;  ///< ... with no consumer claiming anything
    int   all_dark = 0;  ///< ... with not one tile at coverage 1
    int   sources[lp_network_count] = {0, 0, 0};
    double cap_points = 0.0, far_points = 0.0;
    long   cap_n = 0;
    ring_acc rings[4];

    void add(const nation_census& n)
    {
        ++nations;
        pool += n.pool; claim += n.claim;
        tiles += n.tiles;
        cov_full += n.cov_full; cov_fade += n.cov_fade; cov_zero += n.cov_zero;
        dry_tiles += n.dry_tiles;
        dry_full += n.dry_full; dry_fade += n.dry_fade; dry_zero += n.dry_zero;
        b_full += n.b_full; b_fade += n.b_fade; b_zero += n.b_zero;
        c_full += n.c_full; c_fade += n.c_fade; c_zero += n.c_zero;
        hubs_centre += n.hubs_centre; hubs_own += n.hubs_own;
        if (n.pool <= 0.0)  ++no_pool;
        if (n.claim <= 0.0) ++no_claim;
        if (n.cov_full == 0) ++all_dark;
        for (std::size_t k = 0; k < lp_network_count; ++k)
            sources[k] += n.sources[k];
        if (n.far_dist >= 0)
        {
            cap_points += n.cap_points;
            far_points += n.far_points;
            ++cap_n;
        }
        for (int i = 0; i < 4; ++i)
        {
            rings[i].points += n.rings[i].points;
            rings[i].tiles  += n.rings[i].tiles;
        }
    }
};

double pct(long a, long b) { return b > 0 ? 100.0 * static_cast<double>(a) / static_cast<double>(b) : 0.0; }

void print_bucket(const char* seed, const bucket& b)
{
    std::printf("B seed=%s class=%-10s nations=%d road=%d rail=%d sea=%d hub_centre=%d hub_own=%d "
                "centre_share=%.1f%% nopool=%d noclaim=%d alldark=%d pool=%.0f claim=%.0f margin=%.2f "
                "ground_full=%.1f%% fade=%.1f%% zero=%.1f%% dry_full=%.1f%% dry_fade=%.1f%% dry_zero=%.1f%% dry_tiles=%ld bld_full=%.1f%% bld_fade=%.1f%% bld_zero=%.1f%% "
                "cons_full=%.1f%% cons_fade=%.1f%% cons_zero=%.1f%% "
                "cap_pts=%.0f far_pts=%.0f ring0=%.1f ring1=%.1f ring2=%.1f ring3=%.1f "
                "rt0=%ld rt1=%ld rt2=%ld rt3=%ld rp0=%.0f rp1=%.0f rp2=%.0f rp3=%.0f\n",
                seed, b.label, b.nations, b.sources[0], b.sources[1], b.sources[2],
                b.hubs_centre, b.hubs_own,
                pct(b.hubs_centre, b.hubs_centre + b.hubs_own),
                b.no_pool, b.no_claim, b.all_dark,
                b.pool, b.claim, b.claim > 0.0 ? b.pool / b.claim : 0.0,
                pct(b.cov_full, b.tiles), pct(b.cov_fade, b.tiles), pct(b.cov_zero, b.tiles),
                pct(b.dry_full, b.dry_tiles), pct(b.dry_fade, b.dry_tiles),
                pct(b.dry_zero, b.dry_tiles), b.dry_tiles,
                pct(b.b_full, b.b_full + b.b_fade + b.b_zero),
                pct(b.b_fade, b.b_full + b.b_fade + b.b_zero),
                pct(b.b_zero, b.b_full + b.b_fade + b.b_zero),
                pct(b.c_full, b.c_full + b.c_fade + b.c_zero),
                pct(b.c_fade, b.c_full + b.c_fade + b.c_zero),
                pct(b.c_zero, b.c_full + b.c_fade + b.c_zero),
                b.cap_n > 0 ? b.cap_points / static_cast<double>(b.cap_n) : 0.0,
                b.cap_n > 0 ? b.far_points / static_cast<double>(b.cap_n) : 0.0,
                b.rings[0].mean(), b.rings[1].mean(), b.rings[2].mean(), b.rings[3].mean(),
                b.rings[0].tiles, b.rings[1].tiles, b.rings[2].tiles, b.rings[3].tiles,
                b.rings[0].points, b.rings[1].points, b.rings[2].points, b.rings[3].points);
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<std::uint32_t> seeds{0};
    bool per_nation = true;
    bool stack_hubs = true;
    (void)stack_hubs;
    bool colonial_ports = true; // ports in history (Ben, 2026-10-26)
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--seeds") && i + 1 < argc)
        {
            seeds.clear();
            std::stringstream ss(argv[++i]);
            std::string t;
            while (std::getline(ss, t, ','))
                if (!t.empty())
                    seeds.push_back(static_cast<std::uint32_t>(std::strtoul(t.c_str(), nullptr, 10)));
        }
        else if (!std::strcmp(argv[i], "--no-nations"))
        {
            per_nation = false;
        }
        else if (!std::strcmp(argv[i], "--no-stack"))
        {
            stack_hubs = false; // the stacked-hub pass held back: the before reading
        }
        else if (!std::strcmp(argv[i], "--no-colonial-ports"))
        {
            colonial_ports = false; // the ports in history held back: the before reading
        }
        else
        {
            std::fprintf(stderr, "usage: lp_coverage_census [--seeds a,b,c] [--no-nations] [--no-stack] "
                                 "[--no-colonial-ports]\n");
            return 2;
        }
    }

    std::vector<bucket> all;
    all.push_back({"ALL"});
    all.push_back({"major"});
    all.push_back({"minor"});
    all.push_back({"coastal"});
    all.push_back({"landlocked"});
    long   total_hubs = 0, total_shortfall_nations = 0, rule_fail_seeds = 0;
    double total_seed_ms = 0.0;

    for (const std::uint32_t seed : seeds)
    {
        lua_state lua;
        world_params p;
        p.seed = seed;
        auto start = std::make_unique<app_start_world>();
        // The shipped start, with the fold's last three calls HELD BACK so the
        // seeding pass can be timed on its own. `skip_state_handover` holds the
        // rail handover and the LP seeding with it (harness_params.hpp), and the
        // three are then made here in finish_campaign_world's own order.
        harness_charter_input in;
        in.skip_state_handover = true;
        build_app_base_world(lua, p, *start);
        apply_app_start_landscape(*start, in);
        world& w = start->w;
        state_handover_report handover = hand_over_state_industry(w, start->reg);
        hand_over_rail(w);
        colonial_port_report cp;
        if (colonial_ports)
            cp = place_colonial_ports(w); // ports in history, finish_campaign_world's order
        std::printf("CP seed=%u ends=%d groups=%d placed=%d at_port=%d open=%d unheld=%d no_room=%d "
                    "ext=%d ext_tiles=%d ext_failed=%d\n", seed, cp.ends, cp.groups, cp.placed,
                    cp.at_port, cp.open, cp.unheld, cp.no_room, cp.extensions, cp.extension_tiles,
                    cp.extensions_failed);
        // finish_campaign_world's site roads, before the seeding (Ben, 2026-10-24: the
        // network is the roads and the rail; every site joined to its capital's network).
        const site_road_stats sr = lay_site_roads_every_body(w);
        std::printf("SR seed=%u sites=%d roadless=%d joined=%d failed=%d rejoined=%d cut_off=%d crossings=%d\n",
                    seed, sr.sites, sr.sites_roadless, sr.sites_joined, sr.sites_failed,
                    sr.sites_rejoined, sr.sites_cut_off, sr.crossings_laid);

        // Hubs that already stood before the seeding pass: generation's, not this
        // pass's. Everything added below is the pass's own placement.
        std::set<entity_id> pre_hubs;
        for (const auto& [bid, b] : w.buildings)
            if (b.type == building_type::inland_logistics_hub)
                pre_hubs.insert(bid);

        // Ben, 2026-10-25: every port lays a sea lane to every other port within 50 water
        // tiles. The lane tiles and the standing ports, before and after the seeding.
        const auto lane_census = [&](int& lanes, int& ports) {
            lanes = 0;
            ports = 0;
            for (const auto& [tid, tc] : w.tiles)
                if (tc.lane_level > 0) ++lanes;
            for (const auto& [bid, b] : w.buildings)
                if (b.type == building_type::port && b.ticks_remaining <= 0) ++ports;
        };
        int lanes_before = 0, ports_before = 0;
        lane_census(lanes_before, ports_before);
        const auto t0 = std::chrono::steady_clock::now();
        lp_seed_report rep = seed_logistics_sources(w);
        const auto t1 = std::chrono::steady_clock::now();
        const double seed_ms =
            std::chrono::duration<double, std::milli>(t1 - t0).count();
        total_seed_ms += seed_ms;
        total_hubs += rep.hubs_placed;

        // The fold's own tail after the seeding (finish_campaign_world): the foundings'
        // reserve, then the reading AT THE FUNDING GATE (cold review) - a state source
        // the gate would idle on the first tick makes nothing and reaches nobody, so it
        // is idled for this reading, as `lp_seed_read_at_gate` does. The world is this
        // census's own and is discarded after, so nothing is restored.
        reserve_state_first_tick(w, start->reg, handover);
#ifdef LP_HAS_STACK_HUBS // absent on a pre-2026-10-26 tree, so the census builds there for a baseline
        if (stack_hubs)
            stack_logistics_hubs(w, start->reg, rep); // finish_campaign_world's (Ben, 2026-10-26)
        std::printf("ST seed=%u stacked_capital=%d stacked_centre=%d stacked_tiles=%d refused_cap=%d refused_funds=%d\n",
                    seed, rep.hubs_stacked_capital, rep.hubs_stacked_centre, rep.stacked_tiles,
                    rep.stack_refused_cap, rep.stack_refused_funds);
#endif
        print_state_node_fund(fund_state_nodes_from_firms(w, start->reg)); // BL-1398
        int gate_idled = 0;
        std::set<entity_id> dark_nations; // nations the gate idles a network node of
        {
            bool flipped = false;
            for (const entity_id bid : state_gate_would_idle(w, start->reg))
            {
                building_component& b = w.buildings.at(bid);
                lp_network net;
                if (lp_source_network(b.type, net) && lp_source_running(b))
                {
                    ++gate_idled;
                    if (const auto dn = w.tile_to_nation.find(b.tile); dn != w.tile_to_nation.end())
                        dark_nations.insert(dn->second);
                    // Name the nation whose source the gate idles, and why: its chest
                    // against the first tick's state bill.
                    const auto tn = w.tile_to_nation.find(b.tile);
                    if (tn != w.tile_to_nation.end() && w.nations.count(tn->second) != 0)
                    {
                        const nation_component& nc = w.nations.at(tn->second);
                        std::printf("G seed=%u nation=%u major=%d capital=%d treasury=%.1f bill=%.1f\n",
                                    seed, static_cast<unsigned>(tn->second),
                                    is_major_nation(w, tn->second) ? 1 : 0,
                                    nc.capital_tile == b.tile ? 1 : 0,
                                    static_cast<double>(nc.treasury),
                                    static_cast<double>(state_first_tick_bill(w, start->reg, tn->second)));
                    }
                }
                if (!b.state_idle)
                {
                    b.state_idle = true;
                    flipped = true;
                }
            }
            if (flipped)
                w.rail_networks.clear();
        }

        // --- the reading -----------------------------------------------------
        const lp_tick t = resolve_logistic_points(w);

        std::set<entity_id> centre_tiles;
        for (const auto& [mid, m] : w.markets)
            if (m.centre_tile != null_entity)
                centre_tiles.insert(m.centre_tile);

        // How many centre tiles the centre route could EVER have used: the
        // dedupe in the pass (`hub_tiles`) allows at most one hub per centre, so
        // this is the ceiling on `hub_centre` for the whole world.
        int centres_on_land = 0;
        for (const entity_id ct : centre_tiles)
        {
            const auto tit = w.tiles.find(ct);
            if (tit != w.tiles.end() && !is_water(tit->second.substrate)
                && w.tile_to_nation.count(ct) != 0)
                ++centres_on_land;
        }

        std::map<entity_id, nation_census> cen;
        for (const auto& [nid, n] : w.nations)
        {
            nation_census& c = cen[nid];
            c.nation = nid;
            c.name   = n.name;
            c.major  = is_major_nation(w, nid);
        }

        // Ground: tile counts, coastal flag, coverage per tile.
        std::map<entity_id, std::vector<entity_id>> ground; // nation -> tiles ascending
        for (const auto& [tile, nid] : w.tile_to_nation)
            ground[nid].push_back(tile);
        for (auto& [nid, tiles] : ground)
            std::sort(tiles.begin(), tiles.end());

        lp_reach_memo memo;
        for (const auto& [nid, tiles] : ground)
        {
            nation_census& c = cen[nid];
            c.nation = nid;
            for (const entity_id tile : tiles)
            {
                ++c.tiles;
                const float cov = lp_coverage_at(w, memo, tile);
                if (cov >= 1.0f)      ++c.cov_full;
                else if (cov > 0.0f)  ++c.cov_fade;
                else                  ++c.cov_zero;
                // DRY ground only. A nation owns its shelf water and its lakes
                // (`derive_water_ownership`, nation_generation.cpp), which no road
                // or rail field can ever enter, so the whole-ground share above
                // has an unreachable floor built into it.
                if (!is_water(w.tiles.at(tile).substrate))
                {
                    ++c.dry_tiles;
                    if (cov >= 1.0f)      ++c.dry_full;
                    else if (cov > 0.0f)  ++c.dry_fade;
                    else                  ++c.dry_zero;
                }
                // Coastal: a dry tile with a water neighbour, or a water tile held.
                if (!c.coastal)
                {
                    const tile_component& tc = w.tiles.at(tile);
                    if (is_water(tc.substrate))
                        c.coastal = true;
                    else
                    {
                        const auto bit = w.bodies.find(tc.body);
                        if (bit != w.bodies.end())
                        {
                            const int gw = bit->second.grid_width, gh = bit->second.grid_height;
                            const std::vector<entity_id>& grid = body_tile_grid(w, tc.body);
                            const int x = tc.grid_x, y = tc.grid_y;
                            const int cand[4] = {y > 0 ? (y - 1) * gw + x : -1,
                                                 y * gw + (x + 1) % gw,
                                                 y + 1 < gh ? (y + 1) * gw + x : -1,
                                                 y * gw + (x + gw - 1) % gw};
                            for (const int k : cand)
                            {
                                if (k < 0 || static_cast<std::size_t>(k) >= grid.size())
                                    continue;
                                const entity_id nt = grid[static_cast<std::size_t>(k)];
                                if (nt != null_entity && is_water(w.tiles.at(nt).substrate))
                                {
                                    c.coastal = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }

        // Pools and claims, and the sources as the resolver read them.
        for (const lp_nation_row& r : t.nations)
        {
            nation_census& c = cen[r.nation];
            c.nation = r.nation;
            c.pool   = r.pool;
            c.claim  = static_cast<double>(r.claim[0]) + r.claim[1] + r.claim[2];
            for (std::size_t k = 0; k < lp_network_count; ++k)
                c.sources[k] = r.sources[k];
        }

        // Where this pass's hubs landed: a market centre_tile, or a consumer's own.
        for (const auto& [bid, b] : w.buildings)
        {
            if (b.type != building_type::inland_logistics_hub || pre_hubs.count(bid) != 0)
                continue;
            const auto nit = w.tile_to_nation.find(b.tile);
            if (nit == w.tile_to_nation.end())
                continue;
            nation_census& c = cen[nit->second];
            c.nation = nit->second;
            if (centre_tiles.count(b.tile) != 0)
                ++c.hubs_centre;
            else
                ++c.hubs_own;
        }

        // Building tiles (every building, whatever its type) and consumers.
        for (const auto& [bid, b] : w.buildings)
        {
            const auto nit = w.tile_to_nation.find(b.tile);
            if (nit == w.tile_to_nation.end())
                continue;
            nation_census& c = cen[nit->second];
            c.nation = nit->second;
            const float cov = lp_coverage_at(w, memo, b.tile);
            if (cov >= 1.0f)     ++c.b_full;
            else if (cov > 0.0f) ++c.b_fade;
            else                 ++c.b_zero;
        }
        for (const lp_building_row& row : t.buildings)
        {
            if (row.nation == null_entity)
                continue;
            nation_census& c = cen[row.nation];
            if (row.coverage >= 1.0f)     ++c.c_full;
            else if (row.coverage > 0.0f) ++c.c_fade;
            else                          ++c.c_zero;
        }

        // The POINTS FIELD: per-source reach, accumulated on the source nation's
        // own ground only (a foreign tile draws on its own host's pool).
        std::unordered_map<entity_id, double> points;
        {
            std::vector<lp_source_row> srcs = t.sources;
            std::sort(srcs.begin(), srcs.end(),
                      [](const lp_source_row& a, const lp_source_row& b) { return a.building < b.building; });
            for (const lp_source_row& s : srcs)
            {
                if (s.nation == null_entity)
                    continue;
                const auto tit = w.tiles.find(s.tile);
                if (tit == w.tiles.end())
                    continue;
                const std::size_t ni = static_cast<std::size_t>(s.network);
                const float made = lp_source_points[ni]
                                 * building_supply_scalar(w.buildings.at(s.building));
                const auto field = lp_distance_field(w, tit->second.body, s.network, {s.tile});
                for (const auto& [tile, d] : field)
                {
                    const auto hit = w.tile_to_nation.find(tile);
                    if (hit == w.tile_to_nation.end() || hit->second != s.nation)
                        continue;
                    const float reach = lp_reach(s.network, d);
                    if (reach > 0.0f)
                        points[tile] += static_cast<double>(made) * reach;
                }
            }
        }

        // The capital reading, and the rings from it.
        for (auto& [nid, c] : cen)
        {
            const auto nit = w.nations.find(nid);
            if (nit == w.nations.end())
                continue;
            const entity_id cap = nit->second.capital_tile;
            const auto pit = points.find(cap);
            c.cap_points = pit != points.end() ? pit->second : 0.0;
            // BL-1367: the three rules of LOGISTICS.md § Where generation puts the
            // sources, read as checks.
            if (cap != null_entity && w.tile_to_nation.count(cap) != 0
                && w.tile_to_nation.at(cap) == nid)
            {
                c.has_capital = true;
                // A source STANDS on the capital whether or not the funding gate lets it
                // run; one that stands but is idled for want of money is DARK (Ben,
                // 2026-10-22: the firms on its ground fund the opening node bill, and
                // what is still dark is reported, not failed).
                for (const auto& [bid, b] : w.buildings)
                {
                    lp_network net;
                    if (b.tile != cap || !lp_source_network(b.type, net))
                        continue;
                    if (lp_source_running(b))
                        c.cap_source = true;
                    else if (b.state_idle)
                        c.cap_dark = true;
                }
                if (c.cap_source)
                    c.cap_dark = false;
                c.cap_cover = lp_coverage_at(w, memo, cap);
            }
            const auto git = ground.find(nid);
            if (git == ground.end())
                continue;
            for (const entity_id tile : git->second)
            {
                const auto p2 = points.find(tile);
                const double pv = p2 != points.end() ? p2->second : 0.0;
                c.max_points = std::max(c.max_points, pv);
                if (cap == null_entity)
                    continue;
                const int d = grid_dist(w, cap, tile);
                if (d < 0)
                    continue;
                c.rings[ring_of(d)].add(pv);
                // The most distant COVERED tile (coverage > 0 == points > 0).
                if (pv > 0.0 && d > c.far_dist)
                {
                    c.far_dist   = d;
                    c.far_points = pv;
                }
            }
        }

        // --- print ------------------------------------------------------------
        std::printf("=== seed %u ===\n", seed);
        {
            int lanes_after = 0, ports_after = 0;
            lane_census(lanes_after, ports_after);
            std::printf("L seed=%u lane_tiles_before=%d lane_tiles_after=%d ports_before=%d ports_after=%d\n",
                        seed, lanes_before, lanes_after, ports_before, ports_after);
        }
        std::printf("K seed=%u markets=%zu centres_on_land=%d\n", seed, w.markets.size(),
                    centres_on_land);
        std::printf("W seed=%u nations=%d hubs_placed=%d of_max=%.1f%% gen_hubs=%zu "
                    "src_road=%d src_rail=%d src_sea=%d consumers=%d routed=%d no_route=%d wading=%d "
                    "nobody=%d stranded=%d still_wading=%d ports=%d bridged=%d bill=%.1f depots_for_bill=%d seed_ms=%.0f\n",
                    seed, rep.nations, rep.hubs_placed, 100.0 * rep.hubs_placed / 4000.0,
                    pre_hubs.size(), rep.sources_by_net[0], rep.sources_by_net[1],
                    rep.sources_by_net[2], rep.consumers, rep.routed,
                    rep.no_route, rep.wading, rep.nobodys_ground, rep.stranded, rep.stranded_wading, rep.ports_placed, rep.islands_bridged,
                    static_cast<double>(rep.bill_total), rep.depots_for_bill, seed_ms);

        // BL-1361: every market's ANCHOR (its centre tile), where a shipment leaving it
        // draws: full cover, fading, none on a nation's ground, or nobody's ground.
        {
            int a_full = 0, a_fade = 0, a_zero = 0, a_nobody = 0;
            for (const auto& [mid, a] : t.trade_anchors)
            {
                (void)mid;
                if (a.nation == null_entity) ++a_nobody;
                else if (a.cover >= 1.0f)    ++a_full;
                else if (a.cover > 0.0f)     ++a_fade;
                else                         ++a_zero;
            }
            std::printf("A seed=%u anchors=%zu full=%d fade=%d zero=%d nobody=%d\n", seed,
                        t.trade_anchors.size(), a_full, a_fade, a_zero, a_nobody);
        }

        // BL-1367 THE RULES (LOGISTICS.md § Where generation puts the sources): every
        // capital holds a source; the capital is the peak of its nation's field - under
        // routing a tile's cover is at most 1, so no tile outruns a capital covered at
        // full strength (NR-1063); consumers are covered, save those the seeding counted
        // unconnectable. Ground is not a rule: most of it uncovered is intended.
        {
            int capitals = 0, cap_src = 0, cap_full = 0, cap_dark = 0, cap_unmet = 0;
            for (const auto& [nid, c] : cen)
            {
                (void)nid;
                if (!c.has_capital)
                    continue;
                ++capitals;
                if (c.cap_source)
                    ++cap_src;
                if (c.cap_dark)
                    ++cap_dark;
                if (c.cap_cover >= 1.0f)
                    ++cap_full;
                // Per capital (cold review): a running source covers it at full
                // strength, or its source stands dark.
                if (!(c.cap_source ? c.cap_cover >= 1.0f : c.cap_dark))
                    ++cap_unmet;
            }
            // Rules 1 and 2 hold where a capital's source stands and runs; a DARK one
            // (standing, its nation unable to fund it even after its firms paid) is
            // reported, not failed (Ben, 2026-10-22). A capital with no source fails.
            const bool r1 = cap_src + cap_dark == capitals;
            const bool r2 = cap_unmet == 0;
            // Rule 3, RE-RULED BY BL-1843 (LP cost model; LOGISTICS.md § What generation must
            // provide, "Every consumer has a haul route"; NR-1349, "No consumer is stranded by
            // geography"): the pool's cover is no longer production's gate, so rule 3 is no
            // longer "every consumer covered by the pool" but EVERY CONSUMER HAS A HAUL ROUTE -
            // the bill pass's own quote (`lp_quote_tile`, rigs through their own port) to the
            // market centre its tile clears in is reachable. No excuse is taken: the doc's
            // count "must be zero". A consumer of a DARK nation is reported, as before, and
            // still fails - a route is geography, not money.
            int uncovered = 0, unexplained = 0, dark_consumers = 0;
            {
                lp_route_cache routes;
                lp_route_cache_prepare(w, &start->reg, routes);
                for (const lp_building_row& row : t.buildings)
                {
                    if (row.nation == null_entity)
                        continue;
                    const auto bit = w.buildings.find(row.building);
                    if (bit == w.buildings.end())
                        continue;
                    const auto tit = w.tiles.find(bit->second.tile);
                    if (tit == w.tiles.end())
                        continue;
                    const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, bit->second.type,
                                                                      bit->second.target_resource);
                    const lp_haul_quote q = lp_quote_tile(w, routes, row.owner, market_for_tile(w, bit->second.tile),
                                                          bit->second.tile, rig);
                    if (q.reachable)
                        continue;
                    ++uncovered;
                    ++unexplained;
                    if (dark_nations.count(row.nation) != 0)
                        ++dark_consumers;
                    // Who it is and where, so a stranded consumer can be traced.
                    const auto nit = w.nations.find(row.nation);
                    std::printf("U seed=%u building=%u nation=%s col=%d row=%d no_port=%d\n", seed,
                                static_cast<unsigned>(row.building),
                                nit == w.nations.end() ? "-" : nit->second.name.c_str(),
                                tit->second.grid_x, tit->second.grid_y, q.no_port ? 1 : 0);
                }
            }
            // Nations the rules cannot read: no capital tile, or one on ground they do not
            // hold. Printed, so a vacuous pass is visible.
            int excluded = 0;
            for (const auto& [nid, c] : cen)
                if (!c.has_capital && w.nations.count(nid) != 0)
                    ++excluded;
            const bool r3 = unexplained == 0;
            std::printf("R seed=%u capitals=%d excluded=%d cap_source=%d cap_dark=%d cap_full=%d consumers=%d "
                        "uncovered=%d unconnectable=%d dark_consumers=%d unexplained=%d gate_idled=%d | %s "
                        "every-capital-holds-a-source | %s capital-is-the-peak | %s every-consumer-has-a-haul-route\n",
                        seed, capitals, excluded, cap_src, cap_dark, cap_full, rep.consumers, uncovered,
                        rep.stranded, dark_consumers, unexplained, gate_idled,
                        r1 ? "PASS" : "FAIL", r2 ? "PASS" : "FAIL", r3 ? "PASS" : "FAIL");
            // THE CAPITAL TILE IS A CITY (Ben, 2026-10-26; NATION_GENERATION.md § Pass 2e):
            // every capital on its nation's own ground stands on a population centre's
            // tile. A fourth rule, gated with the three.
            std::set<entity_id> centre_tiles_pc;
            for (const auto& [cid, tid] : w.population_centre_tile)
            {
                (void)cid;
                centre_tiles_pc.insert(tid);
            }
            int caps_read = 0, caps_on_city = 0;
            std::vector<entity_id> nids;
            for (const auto& [nid, nc] : w.nations) { (void)nc; nids.push_back(nid); }
            std::sort(nids.begin(), nids.end());
            for (const entity_id nid : nids)
            {
                const entity_id cap = w.nations.at(nid).capital_tile;
                if (cap == null_entity || w.tiles.count(cap) == 0)
                    continue;
                ++caps_read;
                if (centre_tiles_pc.count(cap) != 0)
                    ++caps_on_city;
                else
                    std::printf("PX seed=%u nation=%u col=%d row=%d own_ground=%d\n", seed,
                                static_cast<unsigned>(nid), w.tiles.at(cap).grid_x, w.tiles.at(cap).grid_y,
                                (w.tile_to_nation.count(cap) != 0 && w.tile_to_nation.at(cap) == nid) ? 1 : 0);
            }
            const bool r4 = caps_on_city == caps_read;
            std::printf("P seed=%u capitals=%d on_city=%d | %s every-capital-on-a-city\n", seed,
                        caps_read, caps_on_city, r4 ? "PASS" : "FAIL");
            // BL-1420 (a): NO CONSUMER IS UNCONNECTABLE. Rule 3 excuses a consumer the seeding
            // counted unconnectable; that excuse is itself a claim - "the seeding connects
            // every consumer" - and this is its check. Every `U` line above is a failure here,
            // and so is any consumer the seeding left cut off.
            // BL-1843: the seeding's own count is now haul routes - `stranded` (no route) and
            // `stranded_wading` (a route still on foot across water), NR-1349.
            const bool r5 = rep.stranded == 0;
            std::printf("UC seed=%u stranded=%d still_wading=%d | %s no-consumer-stranded\n", seed,
                        rep.stranded, rep.stranded_wading, r5 ? "PASS" : "FAIL");

            // THE CAPITAL'S SUPPLIED / REQUESTED (Ben, 2026-10-26): the routed requests
            // crossing the capital tile against what the chain makes available there
            // (`lp_route_flow`, the Logistics lens's own reading), at the funding gate.
            {
                lp_reach_memo fmemo;
                double sum_req = 0.0, sum_av = 0.0;
                int n_read = 0, n_short = 0, hubs_total = 0, stacked_caps = 0;
                for (const entity_id nid : nids)
                {
                    const entity_id cap = w.nations.at(nid).capital_tile;
                    const auto ct = w.tiles.find(cap);
                    if (ct == w.tiles.end())
                        continue;
                    int hubs = 0;
                    for (const auto& [bid, b] : w.buildings)
                        if (b.tile == cap && b.type == building_type::inland_logistics_hub && lp_source_running(b))
                            ++hubs;
                    const auto fl = lp_route_flow(w, fmemo, t, nid, ct->second.body);
                    const auto fit = fl.find(cap);
                    const double req = fit != fl.end() ? fit->second.requested : 0.0;
                    const double av  = fit != fl.end() ? fit->second.available : 0.0;
                    ++n_read;
                    hubs_total += hubs;
                    if (hubs > 1) ++stacked_caps;
                    if (av < req) ++n_short;
                    sum_req += req;
                    sum_av  += av;
                    if (per_nation)
                        std::printf("C seed=%u nation=%u major=%d hubs=%d requested=%.0f available=%.0f ratio=%.2f "
                                    "treasury=%.0f bill=%.1f\n",
                                    seed, static_cast<unsigned>(nid), is_major_nation(w, nid) ? 1 : 0, hubs,
                                    req, av, req > 0.0 ? av / req : 0.0,
                                    static_cast<double>(w.nations.at(nid).treasury),
                                    static_cast<double>(state_first_tick_bill(w, start->reg, nid)));
                }
                std::printf("CS seed=%u capitals=%d hubs=%d stacked_capitals=%d short=%d requested=%.0f available=%.0f\n",
                            seed, n_read, hubs_total, stacked_caps, n_short, sum_req, sum_av);
            }
            if (!(r1 && r2 && r3 && r4 && r5))
                ++rule_fail_seeds;
        }

        char seed_label[32];
        std::snprintf(seed_label, sizeof seed_label, "%u", seed);
        bucket seed_all{"ALL"}, seed_major{"major"}, seed_minor{"minor"},
               seed_coast{"coastal"}, seed_land{"landlocked"};
        for (const auto& [nid, c] : cen)
        {
            if (c.tiles == 0 && c.pool == 0.0 && c.claim == 0.0)
                continue; // a nation holding no ground this harness can read
            seed_all.add(c);
            (c.major ? seed_major : seed_minor).add(c);
            (c.coastal ? seed_coast : seed_land).add(c);
            all[0].add(c);
            all[c.major ? 1 : 2].add(c);
            all[c.coastal ? 3 : 4].add(c);
            if (per_nation)
                std::printf("N seed=%u nation=%u name=%s major=%d coastal=%d tiles=%d "
                            "road=%d rail=%d sea=%d hub_centre=%d hub_own=%d "
                            "pool=%.0f claim=%.0f margin=%.2f "
                            "g_full=%.3f g_fade=%.3f g_zero=%.3f dry=%d "
                            "d_full=%d d_fade=%d d_zero=%d "
                            "b_full=%d b_fade=%d b_zero=%d c_full=%d c_fade=%d c_zero=%d "
                            "cap_pts=%.0f max_pts=%.0f far_d=%d far_pts=%.0f\n",
                            seed, static_cast<unsigned>(nid), c.name.c_str(), c.major ? 1 : 0,
                            c.coastal ? 1 : 0, c.tiles, c.sources[0], c.sources[1], c.sources[2],
                            c.hubs_centre, c.hubs_own, c.pool, c.claim,
                            c.claim > 0.0 ? c.pool / c.claim : 0.0,
                            c.tiles > 0 ? static_cast<double>(c.cov_full) / c.tiles : 0.0,
                            c.tiles > 0 ? static_cast<double>(c.cov_fade) / c.tiles : 0.0,
                            c.tiles > 0 ? static_cast<double>(c.cov_zero) / c.tiles : 0.0,
                            c.dry_tiles, c.dry_full, c.dry_fade, c.dry_zero,
                            c.b_full, c.b_fade, c.b_zero, c.c_full, c.c_fade, c.c_zero,
                            c.cap_points, c.max_points, c.far_dist, c.far_points);
        }
        print_bucket(seed_label, seed_all);
        print_bucket(seed_label, seed_major);
        print_bucket(seed_label, seed_minor);
        print_bucket(seed_label, seed_coast);
        print_bucket(seed_label, seed_land);

        // Short pools, named. A pool below its claim produces below need even
        // where coverage is 1 (`granted / need` is the output scalar).
        for (const auto& [nid, c] : cen)
        {
            if (c.claim > 0.0 && c.pool < c.claim)
            {
                std::printf("S seed=%u SHORT nation=%u name=%s major=%d pool=%.0f claim=%.0f "
                            "short=%.0f ratio=%.2f\n",
                            seed, static_cast<unsigned>(nid), c.name.c_str(), c.major ? 1 : 0,
                            c.pool, c.claim, c.claim - c.pool, c.pool / c.claim);
                ++total_shortfall_nations;
            }
        }
        std::fflush(stdout);
    }

    std::printf("\n=== lp_coverage_census over %zu seed(s) ===\n", seeds.size());
    std::printf("T seeds=%zu hubs_placed=%ld seed_ms_total=%.0f seed_ms_mean=%.0f "
                "short_nations=%ld\n",
                seeds.size(), total_hubs, total_seed_ms,
                total_seed_ms / static_cast<double>(seeds.size()), total_shortfall_nations);
    for (const bucket& b : all)
        print_bucket("ALL", b);
    // BL-1367: the census is a GATE on the three generation rules.
    std::printf("RULES %s: %ld of %zu seed(s) break a rule\n", rule_fail_seeds == 0 ? "PASS" : "FAIL",
                rule_fail_seeds, seeds.size());
    std::fflush(stdout);
    return rule_fail_seeds == 0 ? 0 : 1;
}
