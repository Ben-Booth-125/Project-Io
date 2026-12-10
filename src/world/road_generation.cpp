#include "road_generation.hpp"

#include "components.hpp"
#include "hard_coded_world.hpp" // generation_progress -- the BL-1072 loading-bar tap
#include "logistics.hpp"
#include "market_clearing.hpp" // BL-1138: market_for_tile, a town's market
#include "hex_neighbors.hpp"   // port lanes: a port's mouths on its six hex sides
#include "logistic_points.hpp" // port lanes: lp_sea_walk measures the 50 (Ben, 2026-10-25)
#include "placement_rules.hpp" // ports in history: the stack cap
#include "ocean_currents.hpp" // BL-1098: the current field a lane's walk is priced with
#include "river_generation.hpp" // BL-1252: the snap prices its re-walk as the flood does

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

bool g_road_probe_fresh_floods = false; // BL-1119 measurement probe (road_generation.hpp)
bool g_road_probe_no_snap     = false; // BL-1252 measurement switch (road_generation.hpp)
int   g_road_probe_snap_run   = 0;     // BL-1252 measurement override: the snap's run (0: unset, kSnapRun)
float g_road_probe_snap_bound = 0.0f;  // BL-1252 measurement override: the cost bound (0: unset, kSnapCostBound)

namespace {

/// The route stamp_edge last laid -- after the BL-1252 snap, and copied before the BL-1119
/// probe clears the caches -- so the write-only traces record the route actually laid.
thread_local std::vector<entity_id> g_last_laid;

// Road tiers (BL-172 three-tier ladder; BL-146 shipped local/trunk). road_traversal_multiplier
// = 1/(1+0.5*tier): Track(1) x0.67, Road(2) x0.50, Highway(3) x0.40. Generation assigns a tier
// per edge from the two centres' scales; the player may then upgrade any tile (BL-172 place_road).
constexpr std::uint8_t kTrack   = 1;
constexpr std::uint8_t kRoad    = 2;
constexpr std::uint8_t kHighway = 3;
// Scale thresholds: a Highway joins two major centres (City=3 .. Metropolis=5); a Road needs at
// least one Town+ (scale 2); everything smaller (and every cross-nation border link) is a Track.
constexpr int          kMajorScale = 3;
constexpr int          kMidScale   = 2;

// Water crossing (Sprint B2, narrowed by BL-516). Roads stay a LAND feature — no water tile is
// ever stamped, so a crossing always leaves a gap in the raster; what a port does with that gap
// is BL-188's, not this pass's. What this rule decides is which crossings the pass will lay a
// road TOWARD: a strait, where both shores are stamped so a coastal or island nation joins the
// lattice and the corridor resumes on the far side — never open sea, where stamping would
// scatter disconnected road fragments across distant shores.
//
// BL-516 MADE THE DISTINCTION DATA. Before water had kinds, "is this a strait" could only be
// INFERRED from the length of the contiguous water run, because a three-tile clip across the
// corner of an ocean and a three-tile channel between two shores were the same tiles. Now they
// are not: a channel is made of `coast` (water with land beside it) and the open sea is
// `ocean`. So the rule is the conjunction — a crossing is a strait when it is SHORT and made
// of SHORE. The length bound stays because it is a second, independent claim (a road bridges a
// channel, it does not run twenty tiles along a shelf), and dropping it would let a long
// shallow shelf read as a crossing.
//
// THE LENGTH IS TWO (Ben, 2026-10-03, ruling the bridge cap): `kMaxCrossingTiles`,
// road_generation.hpp, read by every writer below.

// BL-620 (road generation scales to density). At demography-derived density (BL-610) the home
// body carries ~1,500-2,000 centres, almost all villages; the old pass ran pairwise A* between
// ALL centres per nation (O(n^2) A*, ~50k searches) plus cross-nation ALL-PAIRS A* for every
// border link (~100k more), and became ~56s of a ~58s world build. The restructure: the
// backbone lattice is built over TOWNS-AND-UP only (scale >= kMidScale, exactly the old MST +
// relative-neighbour shape), and each village joins LOCALLY — one Track spur to its nearest
// already-roaded same-nation tile, chosen from a grid-distance-prefiltered candidate set,
// never all-pairs. Low-stratum settlements get spur tracks, not lattice membership, which is
// also the historically honest shape.
//
// A village tries the kSpurCandidates nearest targets (a candidate can be unreachable, or its
// route can cross open sea and be refused by the strait rule) and gives up past
// kMaxSpurGridDist tiles — an isolated village keeps only its local street.
constexpr int kSpurCandidates  = 3;
constexpr int kMaxSpurGridDist = 40;

// Border links keep their contract — one Track between the nearest reachable centre pair of
// each territorially-adjacent nation pair — but the nearest pair is found by running A* over
// only the kBorderProbePairs closest pairs by wrapped grid distance, not over all n_a * n_b
// pairs. Terrain weight varies far less than a factor of kBorderProbePairs, so the true
// cheapest pair is in the probe set in practice; the probe order is deterministic
// (distance^2, then tile ids).
constexpr int kBorderProbePairs = 24;

// BL-618 as amended by BL-621 (era-relative road gates; Ben, 2026-08-25, ruling on
// NR-641): the gates read the nation's PERCENTILE among the world's nations — mid-rank
// on ties — never the absolute qualification fraction. Rationale: qualification's
// seeding is industrialisation timing, which is zero-signal at an antiquity epoch —
// every nation ties at the floor, and the absolute gates produced an all-Track default
// world. Relative standing is era-portable: an all-tied antiquity world grades every
// nation at 0.5 — Roads for every Town+ backbone edge, Highways for none, the
// Roman-roads-analogue backbone Ben asked to keep — while a spread industrial world
// promotes its leaders to Highways and demotes its laggards to Track-only lattices.
//   - Tier promotion is GATED: a Highway needs two major endpoints AND percentile >=
//     kHighwayPercentile; a Road needs one Town+ endpoint AND percentile >=
//     kRoadPercentile; a gated-out edge demotes one rung, never disappears.
//   - Redundancy loops are RATIONED cheapest-first: floor(count * percentile) kept, so
//     the median nation keeps half its loops and the MST is never rationed.
// Spurs, local streets and border links are Tracks already and are not modulated.
// BL-1119: the loops rationed are the ones the DETOUR TEST admits (kDetourRatio,
// road_generation.hpp) — the relative-neighbour redundancy edges that laid the lattice
// are gone. A delegated reading that keeps BL-618/BL-621 intact; Ben may overturn it.
constexpr float kRoadPercentile    = 0.40f;
constexpr float kHighwayPercentile = 0.80f;

// Tier for a backbone edge between two centres of the given scales (BL-172), gated by the
// owning nation's qualification PERCENTILE (BL-618/BL-621).
std::uint8_t edge_tier(int scale_a, int scale_b, float percentile)
{
    if (scale_a >= kMajorScale && scale_b >= kMajorScale
        && percentile >= kHighwayPercentile)
        return kHighway;
    if ((scale_a >= kMidScale || scale_b >= kMidScale)
        && percentile >= kRoadPercentile)
        return kRoad;
    return kTrack;
}

constexpr float kUnreachable = std::numeric_limits<float>::max();

/// A road node: one population centre on the body, tagged with its nation, scale and
/// grid position (BL-620: the spur / border prefilters need coordinates without a
/// tiles-map lookup per comparison).
struct road_node
{
    entity_id centre;
    entity_id tile;
    entity_id nation;
    int       scale;
    int       gx;
    int       gy;
};

entity_id nation_of(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return (it != w.tile_to_nation.end()) ? it->second : null_entity;
}

/// Why a route's crossings are or are not straits (see crossings_are_straits).
enum class crossing_verdict : std::uint8_t { strait, open_sea, too_long };

/// Every contiguous water run along @p p is a strait when it is SHORT (<= kMaxCrossingTiles,
/// the bridge cap) and made entirely of SHORE (`coast`, or a lake — enclosed water a causeway
/// crosses; never open `ocean`). See kMaxCrossingTiles for why both halves are needed. Open
/// sea anywhere answers `open_sea` before length is asked, so `too_long` names exactly the
/// routes the cap alone refuses.
crossing_verdict crossing_kind(const world& w, const logistics_path& p)
{
    // BL-516: one open-sea tile anywhere in the run disqualifies it outright,
    // however short the run is. That is the case the old length-only rule could
    // not see — a path clipping the corner of an ocean in three tiles.
    for (const entity_id t : p.tiles)
    {
        const auto it = w.tiles.find(t);
        if (it != w.tiles.end() && is_open_ocean(it->second.substrate))
            return crossing_verdict::open_sea;
    }
    return longest_water_run(w, p.tiles) > kMaxCrossingTiles ? crossing_verdict::too_long
                                                             : crossing_verdict::strait;
}

bool crossings_are_straits(const world& w, const logistics_path& p)
{
    return crossing_kind(w, p) == crossing_verdict::strait;
}

//
// BL-1252 (no parallel roads) -- THE SNAP. LOGISTICS.md § 4 (Ben, 2026-10-09): within
// a pass a route is priced on the field its destination's cost flood was first built on,
// and the floods are reused for speed. A road laid after that flood was built is
// invisible to the route, so the route can run beside it rather than ride it. And a
// route priced on a current flood can still pick a line one cell off a road when the two
// nearly tie. Either way the map gains a second road beside a serviceable one.
//
// The snap leaves the pricing alone and reshapes what is LAID. Before a route is
// stamped, every stretch of it that would lay at least kSnapRun consecutive NEW land
// tiles each within one cell (Chebyshev kSnapDist, columns wrapping) of a road the route
// does not hold is re-walked: a local search from the route tile before the stretch to
// the one after it, over the stretch's own tiles and the road cells beside them. The
// search minimises new ground: a road cell costs 1 to enter, a new tile kSnapNewCost.
// The re-walk replaces the stretch only when
//   - it lays FEWER new tiles,
//   - it does not fold the route back onto a cell the route (as rebuilt so far) holds
//     outside the stretch, so the laid path stays simple, and
//   - it costs no more than kSnapCostBound x the stretch it replaces, both priced on the
//     ONE cost model (`tile_traversal_cost` per hop, the flood's own edge: mean of the two
//     cells x the river discount of the side left) on the field as the stamp leaves it,
//     each tile at max(its road, the link's tier). This bound keeps the snap from
//     snaking a route through street cells at several times its priced cost.
// The re-walk is 4-connected, like every route, so connectivity holds. No flood is built
// and no cache is touched, so the pass keeps its time.
//
// WHAT IT LEAVES. The snap reads the adjacent-run measure (road_stale_flood_probe's d1):
// it does not touch a parallel two cells off, a run of one new tile, a stretch whose
// re-walk would fold or cost past the bound, contact by diagonal only, or the market
// roads (`lay_market_roads`, its own walk on the field as it stands).
//
// THE NUMBERS, measured on the sixteen curated seeds (BL-1252; d1 K8 pairs against
// FRESH's 103): 235 unsnapped; unbounded at run 2 47, at run 1 17, at run 3 153.
// kSnapRun is 2, not the probe's K, because a parallel is often laid piecewise, in short
// stretches by several routes into one hub, each too short to read as a run alone.
// The bound at run 2: 1.0 -> 203, 1.25 -> 190, 1.5 -> 120, 1.6 -> 108, 1.75 -> 59,
// 2.0 -> 56, 3.0 -> 47 (no re-walk costs 3x its stretch). A stretch is short, so stepping
// across to the road beside it is a large share of its cost; 1.75 is the tightest factor
// measured that holds the pairs under 103 with margin.
//
// Deterministic: a pure function of the path and the road field. The search orders its
// frontier on (cost, raster index), and stretches are walked in path order.
constexpr int   kSnapDist      = 1;
constexpr int   kSnapRun       = 2;
constexpr int   kSnapNewCost   = 4;
constexpr float kSnapCostBound = 1.75f;

struct road_snapper
{
    world&    w;
    int       gw = 0, gh = 0;
    const std::vector<entity_id>* grid = nullptr;
    long long snaps = 0;        ///< stretches re-walked onto a road (write-only stats)
    long long refused_cost = 0; ///< re-walks refused by kSnapCostBound (write-only stats)

    road_snapper(world& w_, entity_id body) : w(w_)
    {
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end()) return;
        gw = bit->second.grid_width;
        gh = bit->second.grid_height;
        if (gw <= 0 || gh <= 0) { gw = gh = 0; return; }
        grid = &body_tile_grid(w, body);
        if (static_cast<int>(grid->size()) < gw * gh) { gw = gh = 0; grid = nullptr; }
    }
    bool usable() const { return grid != nullptr; }

    const tile_component* tile_at(int r) const
    {
        const entity_id t = (*grid)[static_cast<std::size_t>(r)];
        if (t == null_entity) return nullptr;
        const auto it = w.tiles.find(t);
        return it != w.tiles.end() ? &it->second : nullptr;
    }

    /// A land cell ON the network: any of its six sides carries a road (BL-1340).
    bool road_cell(int r) const
    {
        const tile_component* tc = tile_at(r);
        return tc != nullptr && !is_water(tc->substrate) && tile_has_road(*tc);
    }

    /// The road tier of the EDGE between raster cells @p a and @p b, as the stamp at
    /// @p level would leave it: max(what stands, the level being laid). BL-1340 — the
    /// discount belongs to the crossing, so the walk below prices each hop by its own
    /// edge rather than by either cell.
    std::uint8_t edge_tier_after(int a, int b, std::uint8_t level) const
    {
        const int side = side_between(a, b);
        const tile_component* ta = tile_at(a);
        const tile_component* tb = tile_at(b);
        if (side < 0 || ta == nullptr || tb == nullptr)
            return 0;
        // Water is no bar (BL-1340, Ben 2026-10-17): the stamp lays a crossing over it and
        // the run is a bridge, so the hop is priced at the tier like any other.
        return std::max(road_tier_on_side(*ta, side), level);
    }

    /// The hex side of @p a that the hop a -> b crosses, with the east-west wrap; -1 if
    /// the two cells are not neighbours.
    int side_between(int a, int b) const
    {
        int dc = b % gw - a % gw;
        if (dc > 1)  dc -= gw;
        if (dc < -1) dc += gw;
        return hex_side_for_offset(dc, b / gw - a / gw, ((a / gw) & 1) != 0);
    }

    template <class Fn>
    void for_near(int r, Fn&& fn) const
    {
        const int x = r % gw, y = r / gw;
        for (int dy = -kSnapDist; dy <= kSnapDist; ++dy)
        {
            const int yy = y + dy;
            if (yy < 0 || yy >= gh) continue;
            for (int dx = -kSnapDist; dx <= kSnapDist; ++dx)
            {
                if (dx == 0 && dy == 0) continue;
                fn(yy * gw + ((x + dx) % gw + gw) % gw);
            }
        }
    }

    /// A raster walk priced as the flood prices it (`edge_traversal_cost`, the one hop
    /// price): hop a -> b = mean of the two nodes x a's river discount on the side left
    /// x the ROAD discount of that side, at the tier the stamp at @p level leaves it, with
    /// a bridged water node at its deck. Written out rather than delegated because the
    /// tier here is HYPOTHETICAL — what the stamp would leave, not what stands.
    float walk_cost(const std::vector<int>& cells, std::uint8_t level) const
    {
        float c = 0.0f;
        for (std::size_t k = 0; k + 1 < cells.size(); ++k)
        {
            const int a = cells[k], b = cells[k + 1];
            const int side = side_between(a, b);
            const tile_component& ta = *tile_at(a);
            const tile_component& tb = *tile_at(b);
            const std::uint8_t tier = edge_tier_after(a, b, level);
            const float rm = side >= 0 ? river_edge_discount(ta, side) : 1.0f;
            c += 0.5f * (road_edge_node_cost(ta, tier) + road_edge_node_cost(tb, tier))
                 * rm * road_traversal_multiplier(tier);
        }
        return c;
    }

    /// Re-walk every stretch of @p path that would lay new road beside a road (above),
    /// for a link stamped at @p level.
    void snap(std::vector<entity_id>& path, std::uint8_t level)
    {
        const std::size_t n = path.size();
        if (n < 3) return;
        const int   run_min = g_road_probe_snap_run > 0 ? g_road_probe_snap_run : kSnapRun;
        const float bound   = g_road_probe_snap_bound > 0.0f ? g_road_probe_snap_bound : kSnapCostBound;
        std::vector<int>  ras(n, -1);
        std::vector<char> land(n, 0), road(n, 0);
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto it = w.tiles.find(path[i]);
            if (it == w.tiles.end()) continue;
            ras[i]  = it->second.grid_y * gw + it->second.grid_x;
            land[i] = is_water(it->second.substrate) ? 0 : 1;
            road[i] = land[i] && tile_has_road(it->second);
        }
        // The cells the route holds AS REBUILT: the original path, less each replaced
        // stretch's interior, plus each re-walk's interior. Counted, so a cell the route
        // visits twice is read correctly.
        std::map<int, int> held;
        for (const int r : ras) if (r >= 0) ++held[r];
        const auto on_route = [&](int r) { const auto it = held.find(r); return it != held.end() && it->second > 0; };
        // A NEW land tile of the route with a road beside it that the route does not hold
        // (read against the route as rebuilt so far, as the walk reaches it).
        const auto beside = [&](std::size_t i) {
            if (!land[i] || road[i] || ras[i] < 0) return false;
            bool b = false;
            for_near(ras[i], [&](int u) { if (!b && road_cell(u) && !on_route(u)) b = true; });
            return b;
        };
        std::vector<entity_id> out;
        out.reserve(n);
        std::size_t c = 0; // path[c..] not yet copied to `out`
        bool changed = false;
        std::size_t i = 0;
        while (i < n)
        {
            if (!beside(i)) { ++i; continue; }
            const std::size_t run0 = i;
            std::size_t j = i;
            while (j + 1 < n && beside(j + 1)) ++j;
            i = j + 1;
            // The stretch [s, e]: the run with the route tile either side of it (a run at a
            // route end keeps that end, the centre the route serves).
            const std::size_t s = run0 > 0 ? run0 - 1 : run0;
            const std::size_t e = j + 1 < n ? j + 1 : j;
            if (static_cast<int>(j - run0 + 1) < run_min || s < c || s == e) continue;
            const int from = ras[s], to = ras[e];
            if (from < 0 || to < 0) continue;
            std::map<int, int> cell; // raster -> cost to enter
            for (std::size_t k = s; k <= e; ++k)
                if (ras[k] >= 0) cell[ras[k]] = road[k] ? 1 : kSnapNewCost;
            for (std::size_t k = run0; k <= j; ++k)
                if (ras[k] >= 0)
                    for_near(ras[k], [&](int u) { if (!cell.count(u) && road_cell(u)) cell[u] = 1; });
            // Dijkstra over those cells, 4-cardinal, columns wrapping.
            std::map<int, int> dist, par;
            std::set<std::pair<int, int>> pq;
            dist[from] = 0;
            par[from]  = -1;
            pq.insert({ 0, from });
            while (!pq.empty())
            {
                const auto [d, u] = *pq.begin();
                pq.erase(pq.begin());
                if (u == to) break;
                const int x = u % gw, y = u / gw;
                const int nb[4] = { y > 0 ? u - gw : -1, y + 1 < gh ? u + gw : -1,
                                    y * gw + (x + gw - 1) % gw, y * gw + (x + 1) % gw };
                for (const int v : nb)
                {
                    if (v < 0) continue;
                    const auto cit = cell.find(v);
                    if (cit == cell.end()) continue;
                    const int  nd  = d + cit->second;
                    const auto dit = dist.find(v);
                    if (dit != dist.end() && dit->second <= nd) continue;
                    if (dit != dist.end()) pq.erase({ dit->second, v });
                    dist[v] = nd;
                    par[v]  = u;
                    pq.insert({ nd, v });
                }
            }
            if (dist.count(to) == 0) continue;
            std::vector<int> seg;
            for (int u = to; u != -1; u = par[u]) seg.push_back(u);
            std::reverse(seg.begin(), seg.end());
            int new_before = 0, new_after = 0;
            for (std::size_t k = s + 1; k < e; ++k) new_before += (land[k] && !road[k]) ? 1 : 0;
            // The stretch's own cells, counted: what the rebuilt route holds INSIDE it.
            std::map<int, int> inside;
            for (std::size_t q = s; q <= e; ++q) if (ras[q] >= 0) ++inside[ras[q]];
            bool folds = false; // a cell the rebuilt route holds OUTSIDE the stretch
            for (std::size_t k = 1; k + 1 < seg.size(); ++k)
            {
                new_after += road_cell(seg[k]) ? 0 : 1;
                const auto hit = held.find(seg[k]);
                const int  h   = hit != held.end() ? hit->second : 0;
                const auto iit = inside.find(seg[k]);
                folds = folds || h > (iit != inside.end() ? iit->second : 0);
            }
            if (folds || new_after >= new_before) continue;
            std::vector<int> old(ras.begin() + static_cast<long>(s), ras.begin() + static_cast<long>(e) + 1);
            if (std::find(old.begin(), old.end(), -1) != old.end()) continue;
            if (walk_cost(seg, level) > bound * walk_cost(old, level))
            {
                ++refused_cost;
                continue;
            }
            for (std::size_t k = s + 1; k < e; ++k) --held[ras[k]];
            for (std::size_t k = 1; k + 1 < seg.size(); ++k) ++held[seg[k]];
            out.insert(out.end(), path.begin() + static_cast<long>(c), path.begin() + static_cast<long>(s));
            for (std::size_t k = 0; k + 1 < seg.size(); ++k)
                out.push_back((*grid)[static_cast<std::size_t>(seg[k])]);
            c = e;
            changed = true;
            ++snaps;
        }
        if (!changed) return;
        out.insert(out.end(), path.begin() + static_cast<long>(c), path.end());
        path = std::move(out);
    }
};

/// The crossings of a route a writer may lay, as a half-open index range, and how many
/// it must drop.
///
/// BL-1376 — A BRIDGE IS LAID WHOLE OR NOT AT ALL (Ben, 2026-10-17). Since the ruling let a
/// crossing have a water end, every consecutive pair of a route was laid, water included — and
/// a route whose FIRST or LAST cells are water then laid a deck from the shore onto water that
/// continues nowhere. On the measured seed 105 of the 170 water tiles carrying road data held
/// exactly ONE crossing: half-hex jetties into the sea, laid, counted, billed by upkeep and
/// now drawn. They are not a landing or a quay — nothing is designed to stand on them — so the
/// pass stops laying them rather than the renderer stopping drawing them.
///
/// The atomic unit is therefore the route's **terminal water run**. An INTERIOR water run is
/// bounded by land on both sides by construction, so its whole bridge — both shore crossings
/// and the span between them — is laid as before; a run that reaches either end of the route
/// cannot be completed by anybody, so every crossing of it is dropped and counted. Nothing
/// else about the route changes: the land part of a corridor to a water-anchored region is
/// still laid, up to the last shore.
///
/// Neither the two-water-tile cap nor the no-open-ocean rule is touched: both still refuse the
/// whole route upstream (`crossing_kind`), and this only narrows what a route already admitted
/// may write.
struct crossing_window
{
    int lo      = 0; ///< first crossing index that may be laid
    int hi      = 0; ///< one past the last
    int dropped = 0; ///< crossings refused: a terminal water run's half crossings
};

/// @p n cells, @p wet telling water from land by cell index.
template <class Wet>
crossing_window layable_crossings(std::size_t n, Wet&& wet)
{
    crossing_window cw{};
    if (n < 2)
        return cw; // a one-cell route lays nothing: a road is an edge
    const int ncross = static_cast<int>(n) - 1;
    int       lead = 0, trail = 0;
    while (lead < static_cast<int>(n) && wet(static_cast<std::size_t>(lead)))
        ++lead;
    if (lead == static_cast<int>(n))
    {
        cw.dropped = ncross; // every cell water: no crossing here has a land end to finish on
        return cw;
    }
    while (trail < static_cast<int>(n) && wet(n - 1 - static_cast<std::size_t>(trail)))
        ++trail;
    cw.lo      = std::min(lead, ncross);
    cw.hi      = std::max(cw.lo, ncross - trail);
    cw.dropped = ncross - (cw.hi - cw.lo);
    return cw;
}

/// Stamp a road of @p level along the A* path between two tiles, taking the max on
/// overlap and skipping WATER OF EVERY KIND (roads are a land feature). No-op if unreachable, or
/// if the route crosses open sea rather than a strait (see kMaxCrossingTiles). Returns whether
/// the edge was laid; when @p stamped is given, appends every land tile of the route (BL-620:
/// the village-spur pass feeds these back as future spur targets). @p too_long, when given,
/// counts a refusal the bridge cap alone made (a shore crossing longer than kMaxCrossingTiles).
/// @p snapper, when given, re-walks the route's parallel stretches onto the road beside them
/// before the stamp (BL-1252, above). @p half_dropped, when given, counts the crossings a
/// terminal water run cost this route (BL-1376, `layable_crossings`). The route laid is left in
/// `g_last_laid` for the traces.
bool stamp_edge(world& w, entity_id body, entity_id ta, entity_id tb, std::uint8_t level,
                std::vector<entity_id>* stamped = nullptr, int* too_long = nullptr,
                road_snapper* snapper = nullptr, int* half_dropped = nullptr)
{
    const logistics_path& p = intra_body_path(w, body, ta, tb);
    if (!p.reachable)
        return false;
    if (p.crosses_ocean)
    {
        const crossing_verdict v = crossing_kind(w, p);
        if (v == crossing_verdict::too_long && too_long != nullptr)
            ++*too_long;
        if (v != crossing_verdict::strait)
            return false;
    }
    g_last_laid = p.tiles; // a copy: the cache may be cleared below (the BL-1119 probe)
    // The snap is the shipped pass's. The BL-1119 fresh-flood probe stays the reference
    // it was measured as (no snap), and the BL-1252 switch turns it off to read its effect.
    if (snapper != nullptr && snapper->usable() && !g_road_probe_fresh_floods && !g_road_probe_no_snap)
        snapper->snap(g_last_laid, level);
    // BL-1340 — THE RASTER LAYS EDGES, NOT TILES (LOGISTICS.md § 4). The route is a run
    // of hex neighbours, so each consecutive pair names one crossing: the edge
    // between them takes the max of what stands and @p level, both halves written
    // together (`lay_road_edge`). A single-tile route lays nothing — a road to nowhere
    // cannot be expressed. WATER NO LONGER ENDS THE RUN (Ben, 2026-10-17): the crossings
    // over a strait are the BRIDGE, and the route was already refused unless its water
    // runs are straits (`crossing_kind`), so no bridge is laid over open sea. BL-1376
    // narrows that to the run a bridge can finish: a water run reaching either END of the
    // route is dropped whole (`layable_crossings`), so no half crossing is written. `stamped`
    // still reports the TILES the route touched, which is what its readers (the traces,
    // the spur's "is this tile joined") ask of it.
    bool raised = false; // probe-only reading
    int  joined = 0;      // crossings of the route that carry a road once the stamp is done
    // BL-1376: a terminal water run's crossings are HALF a bridge, so they are not laid.
    const crossing_window cw = layable_crossings(g_last_laid.size(), [&](std::size_t i) {
        const auto it = w.tiles.find(g_last_laid[i]);
        return it != w.tiles.end() && is_water(it->second.substrate);
    });
    if (half_dropped != nullptr)
        *half_dropped += cw.dropped;
    for (std::size_t k = static_cast<std::size_t>(cw.lo); k < static_cast<std::size_t>(cw.hi); ++k)
    {
        const entity_id a = g_last_laid[k], b = g_last_laid[k + 1];
        const int side = road_side_between(w, a, b);
        if (side < 0)
            continue;
        raised = lay_road_edge(w, a, side, level) || raised;
        const auto ait = w.tiles.find(a);
        if (ait != w.tiles.end() && road_tier_on_side(ait->second, side) > 0)
            ++joined;
    }
    if (stamped)
        for (const entity_id t : g_last_laid)
        {
            const auto it = w.tiles.find(t);
            if (it != w.tiles.end() && tile_has_road(it->second))
                stamped->push_back(t);
        }
    if (g_road_probe_fresh_floods && raised) // BL-1119 probe: price the next route on the field as it stands
        invalidate_logistics_caches(w);
    // A STAMP THAT LAID NO CROSSING IS NOT A LINK (review of 0831de6d). A road is an edge,
    // so a route of one tile — or one whose every pair is unwritable — joins nothing,
    // and returning true had the spur loop mark its centre on-network, count the spur and
    // stop trying the remaining candidates. `joined`, not `raised`: a route laid along a
    // road that already stands raises nothing and yet IS joined, and refusing that would
    // have the loop re-try a candidate already served.
    return joined > 0;
}

// BL-768 — THE ANCIENT TIER RULE. Its own rule, not the industrial one: the
// gates above read a nation's qualification percentile, a field derived from
// industrialisation timing that does not exist in antiquity and has no spread to
// read when it does. What an ancient corridor has instead is how hard it was
// USED and what its two ends BUILT.
//
// kAncientRoadUses is MEASURED, not chosen, and the distribution turned out to
// be genuinely bimodal rather than merely skewed. `history_sweep 8 --epoch 1960`
// (2026-09-06) records 3,185 distinct corridors over eight worlds: 3,119 walked
// exactly ONCE — a founding party reaches new ground and never comes back — then
// six corridors in the whole sweep at two or three uses, then a tail of 60
// walked four or more, the busiest 218 times. There is a real gap, so the
// threshold is not a percentile dressed up as a constant: 4 is where the tail
// begins, and a Road therefore means "this line carried repeat traffic" rather
// than "this line existed". `history_sweep`'s BL-768 block prints the histogram,
// so a re-measure is a row to read rather than an argument to reopen.
constexpr int kAncientRoadUses = 4;

/// Tier for one recorded corridor. Integer throughout, matching the sim's own
/// fixed-point idiom rather than the float gates the modern pass uses.
///
/// The works promotion needs BOTH ends. A corridor is only as good as its worse
/// terminus — a paved trunk with a station at one end and nothing at the other
/// is a road that stops — and requiring both is what stops a single Way Station
/// promoting every line radiating out of one region.
std::uint8_t ancient_tier(int uses, int reach_a, int reach_b)
{
    std::uint8_t t = (uses >= kAncientRoadUses) ? kRoad : kTrack;
    if (reach_a > 0 && reach_b > 0 && t < kHighway)
        t = static_cast<std::uint8_t>(t + 1);
    return t;
}

/// The network's route cost between towns @p from and @p to over @p adj (the tree plus
/// the loops admitted so far; each link weighted by its DIRECT A* cost), or a value
/// above @p bound when that route costs more than @p bound or does not exist. A
/// bounded Dijkstra over the town graph — n is a nation's towns, so this is cheap
/// integer-indexed work, never a tile search.
///
/// Deterministic: adjacency lists are appended in the fixed edge order, the queue
/// orders on (cost, node index), and a node's settled cost is final.
double network_route_cost(const std::vector<std::vector<std::pair<int, double>>>& adj,
                          int from, int to, double bound)
{
    const double over = bound * 2.0 + 1.0;
    if (from == to)
        return 0.0;
    std::vector<double> dist(adj.size(), std::numeric_limits<double>::infinity());
    std::vector<char>   done(adj.size(), 0);
    using item = std::pair<double, int>;
    std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
    dist[static_cast<std::size_t>(from)] = 0.0;
    pq.push({ 0.0, from });
    while (!pq.empty())
    {
        const auto [dc, u] = pq.top();
        pq.pop();
        if (done[static_cast<std::size_t>(u)])
            continue;
        done[static_cast<std::size_t>(u)] = 1;
        if (dc > bound)
            return over; // every remaining route is longer still
        if (u == to)
            return dc;
        for (const auto& [v, c] : adj[static_cast<std::size_t>(u)])
        {
            const double nd = dc + c;
            if (nd < dist[static_cast<std::size_t>(v)])
            {
                dist[static_cast<std::size_t>(v)] = nd;
                pq.push({ nd, v });
            }
        }
    }
    return over; // no route at all: a different component of the tree
}

} // namespace

/// BL-621: each nation's qualification PERCENTILE among the world's nations, mid-rank on
/// ties — (count below + half the tied group) / N — over ascending nation ids. All-tied
/// -> 0.5 each. The ONE formula the road gates read (generate_roads, lay_market_roads).
std::map<entity_id, float> road_qualification_percentiles(const world& w)
{
    std::map<entity_id, float> out;
    std::vector<std::pair<entity_id, float>> qs;
    for (const auto& [nid, nc] : w.nations)
        qs.push_back({ nid, nc.qualification });
    std::sort(qs.begin(), qs.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    const int nn = static_cast<int>(qs.size());
    for (const auto& [nid, q] : qs)
    {
        int below = 0, tied = 0;
        for (const auto& [nid2, q2] : qs)
        {
            below += q2 < q;
            tied  += q2 == q;
        }
        out[nid] = nn > 0 ? (static_cast<float>(below) + 0.5f * static_cast<float>(tied))
                                / static_cast<float>(nn)
                          : 0.0f;
    }
    return out;
}

int longest_water_run(const world& w, const std::vector<entity_id>& path)
{
    int run = 0, longest = 0;
    for (const entity_id t : path)
    {
        const auto it = w.tiles.find(t);
        if (it == w.tiles.end() || !is_water(it->second.substrate))
        {
            run = 0;
            continue;
        }
        longest = std::max(longest, ++run);
    }
    return longest;
}

long long village_spur_size(const world& w, entity_id centre)
{
    if (const auto sit = w.gen_carve_centres.find(centre); sit != w.gen_carve_centres.end())
        return static_cast<long long>(sit->second.key);
    if (const auto pit = w.population_centres.find(centre); pit != w.population_centres.end())
        return static_cast<long long>(pit->second.population) * 1000;
    return 0;
}

void generate_roads(world& w, entity_id body, generation_progress* progress,
                    long long spur_floor_heads, road_generation_stats* stats,
                    road_generation_trace* trace)
{
    road_generation_stats st{}; // BL-1119 D1: filled as the pass goes, copied out at the end
    road_snapper          snapper(w, body); // BL-1252: no parallel roads
    // BL-1119 round 4: floods built so far — the per-site deltas in the stats (write-only).
    const auto floods_now = [&w]() {
        return static_cast<long long>(w.logistics_flood_fields.size());
    };
    // BL-1119 round 3: a laid route, whole, into the caller's trace (write-only). The
    // path is the one stamp_edge just laid — the pair cache answers it again unchanged.
    const auto record = [&](road_generation_trace::kind k, entity_id from, entity_id to,
                            entity_id nation) {
        if (trace == nullptr)
            return;
        road_generation_trace::route r;
        r.k      = k;
        r.from   = from;
        r.to     = to;
        r.nation = nation;
        r.path   = g_last_laid; // the route stamp_edge just laid (BL-1252: snapped)
        trace->routes.push_back(std::move(r));
    };
    // Grid geometry (BL-620: the spur and border prefilters measure wrapped grid
    // distance, so they need the body's dimensions up front).
    const auto bit = w.bodies.find(body);
    const int  gw  = (bit != w.bodies.end()) ? std::max(1, bit->second.grid_width) : 0;
    const int  gh  = (bit != w.bodies.end()) ? std::max(1, bit->second.grid_height) : 0;

    // Squared grid distance with the east-west column wrap (cylinder topology).
    auto wrapped_d2 = [&](int ax, int ay, int bx, int by) -> long long {
        int dx = std::abs(ax - bx);
        if (gw > 0)
            dx = std::min(dx, gw - dx);
        const int dy = ay - by;
        return static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy;
    };

    // 1. Collect this body's centres, ordered by tile id so the whole pass is
    //    independent of the unordered_map iteration order (determinism).
    std::vector<road_node> nodes;
    for (const auto& [centre, tile] : w.population_centre_tile)
    {
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end() || tit->second.body != body)
            continue;
        int scale = 1;
        if (const auto pit = w.population_centres.find(centre); pit != w.population_centres.end())
            scale = pit->second.scale;
        nodes.push_back({ centre, tile, nation_of(w, tile), scale,
                          tit->second.grid_x, tit->second.grid_y });
    }
    std::sort(nodes.begin(), nodes.end(),
              [](const road_node& a, const road_node& b) { return a.tile < b.tile; });
    if (nodes.empty())
    {
        if (stats != nullptr) *stats = st;
        return;
    }

    // 1b. Every centre's own tile carries at least a Track (Sprint B2 cut 1). Previously a
    //     nation with a single centre on this body fell straight through the backbone pass
    //     below and ended generation with no roaded tile anywhere in its territory — the
    //     census measured that as the ONLY cause of a road-less nation. A settlement has
    //     streets whether or not it has a neighbour to drive to, and this puts the nation on
    //     the lattice, gives the cross-nation border link below a roaded endpoint to reach,
    //     and gives the player's place_road something to extend from. Uniform (no
    //     single-centre special case) and order-independent: std::max means a centre that
    //     later sits on a Highway keeps the higher tier.
    //     BL-1340: a street is an EDGE now, so "this centre's own tile carries a Track"
    //     becomes ONE Track edge out of the centre — to the cheapest LAND neighbour by
    //     traversal cost, ties broken by the lower hex-side index. One edge, not six: a
    //     ring of streets round every centre would be the lattice this pass exists to
    //     avoid, while a tile with no edge at all could not be on the network at all.
    //     A centre with no land neighbour at all — a one-tile island — lays NO street:
    //     the only edge available to it would be a pier, a crossing onto open water that
    //     reaches nothing, and a pier is billed by upkeep and drawn for no gain. Such a
    //     centre joins the network only when a real route reaches it, which since the
    //     2026-10-17 ruling a route may do by bridging a strait. Deterministic (the cost
    //     is the neighbour's own weight, the tie-break is the side order) and
    //     order-independent (`lay_road_edge` only ever raises).
    for (const road_node& node : nodes)
    {
        const auto it = w.tiles.find(node.tile);
        if (it == w.tiles.end())
            continue;
        if (tile_has_road(it->second))
            continue; // already on the network: a later Highway through it keeps its tier
        int   best_side = -1;
        float best_cost = 0.0f;
        for (int s = 0; s < 6; ++s)
        {
            // Every side may carry a road (Ben, 2026-12-10, BL-1862): the cheapest of the
            // six land neighbours takes the street.
            if (!road_side_is_crossable(s, it->second.grid_y))
                continue;
            const entity_id nb = road_edge_neighbour(w, node.tile, s);
            if (nb == null_entity)
                continue;
            const auto nit = w.tiles.find(nb);
            if (nit == w.tiles.end() || is_water(nit->second.substrate))
                continue; // a street goes to LAND; the pier case is explained above
            const float c = tile_traversal_cost(nit->second);
            if (best_side < 0 || c < best_cost)
            {
                best_side = s;
                best_cost = c;
            }
        }
        if (best_side >= 0)
            lay_road_edge(w, node.tile, best_side, kTrack);
    }

    // Group node indices by nation (std::map → nation ids ascending, deterministic;
    // members inherit the tile-id sort above, so each list is tile-ordered).
    std::map<entity_id, std::vector<int>> by_nation;
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
        by_nation[nodes[i].nation].push_back(i);

    // BL-621: each nation's qualification PERCENTILE among the world's nations,
    // mid-rank on ties — (count below + half the tied group) / N. Computed once,
    // over ascending nation ids (float-free ranking, but the order is fixed
    // anyway so a future float term stays deterministic). All-tied -> 0.5 each.
    // (One formula, shared with lay_market_roads: road_qualification_percentiles.)
    const std::map<entity_id, float> qual_percentile = road_qualification_percentiles(w);

    // BL-1072 -- THE LOADING BAR'S COUNT. This pass is most of a world build's
    // wall clock (30-57 s Release, measured 2026-09-24), and nearly all of that
    // is the village spur walk, so the bar counts the work the loops below
    // naturally walk: one unit per backbone A* pair, one per village, and
    // `kBorderUnitsPerNation` per nation for the border links (reported in
    // proportion as that loop goes -- measured at about a dozen villages' worth
    // of A* per nation, 1.1 s against 5,873 villages' 27.5 s on seed 28).
    // Counted from the same `by_nation` the loops read, so it ends exactly on
    // its total. WRITE-ONLY: nothing below reads it back.
    //
    // BL-1119: the floor is decided here, once per village, and the count reads
    // it — a village below the floor lays no spur, so it is no unit of work.
    std::vector<char> spurs(nodes.size(), 0); // 1 = a village at/above the spur floor
    // 1 = a centre ON its nation's network: every town, and a village once its spur has
    // reached a tile joined to a town (the spur targets are only such tiles, BL-1119
    // round 3). The border links end only on these (Ben, 2026-09-25).
    std::vector<char> on_network(nodes.size(), 0);
    for (std::size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i].scale >= kMajorScale)
            ++st.majors;
        if (nodes[i].scale >= kMidScale)
        {
            on_network[i] = 1;
            continue;
        }
        ++st.villages;
        if (village_spur_size(w, nodes[i].centre) >= spur_floor_heads)
            spurs[i] = 1;
        else
            ++st.villages_below_floor;
    }

    constexpr long long kBorderUnitsPerNation = 24; // fitted 2026-09-25: 21 / 18 / 45 on seeds 0 / 28 / 46 (BL-1119)
    long long units_done = 0, units_total = 0;
    {
        for (const auto& [nation, members] : by_nation)
        {
            long long t = 0, v = 0;
            for (const int m : members)
            {
                if (nodes[m].scale >= kMidScale) ++t;
                else if (spurs[static_cast<std::size_t>(m)]) ++v;
            }
            if (t >= 2) st.units_backbone += t * (t - 1) / 2;
            if (gw > 0) st.units_spurs += v;
        }
        st.nation_groups = static_cast<int>(by_nation.size());
        st.units_border  = kBorderUnitsPerNation * static_cast<long long>(by_nation.size());
        units_total     = st.units_backbone + st.units_spurs + st.units_border;
    }
    const auto report_units = [&](long long done) {
        if (progress == nullptr || units_total <= 0) return;
        // Scaled into int range for the sink; exact at both ends.
        constexpr long long cap = 1000000;
        const long long total = std::min(units_total, cap);
        progress->report_sub(static_cast<int>(done * total / units_total),
                             static_cast<int>(total));
    };
    report_units(0);

    // 2+3. Per nation: a BACKBONE over towns-and-up (the Kruskal tree, then the loops the
    //      detour test admits — BL-1119), then each village at or above the spur floor
    //      joins the network locally with a Track spur.
    for (const auto& [nation, members] : by_nation)
    {
        // BL-618/BL-621: the nation's qualification PERCENTILE gates tier promotion
        // and rations the redundancy loops below. Unowned centres (null nation)
        // read 0 — below every gate, Track-only.
        float qualification = 0.0f;
        if (const auto pit = qual_percentile.find(nation); pit != qual_percentile.end())
            qualification = pit->second;

        // Spur target set: this nation's tiles ALREADY JOINED TO THE BACKBONE (BL-1119
        // round 3; LOGISTICS.md § 4) — every town's own street, then below the backbone
        // raster, then each spur once it has reached one of these. The std::set only
        // dedupes; candidate order never depends on it (the nearest-target scan is over
        // the vector with a strict (distance^2, tile-id) comparison).
        //
        // No village's street is a target until its own spur has joined, below-floor or
        // not: a spur ending on an unjoined village joined nothing, and two such villages
        // could each spur onto the other and both read as on the network while neither
        // touched a town. So a village is on its nation's network exactly when its road
        // reaches a town, and the spur walk can only extend what is already joined.
        struct spur_target { entity_id tile; int gx; int gy; };
        std::vector<spur_target> targets;
        std::set<entity_id>      target_seen;
        auto add_target = [&](entity_id t) {
            if (!target_seen.insert(t).second)
                return;
            const auto it = w.tiles.find(t);
            if (it == w.tiles.end())
                return;
            targets.push_back({ t, it->second.grid_x, it->second.grid_y });
        };
        for (const int m : members)
            if (nodes[m].scale >= kMidScale)
                add_target(nodes[m].tile);

        // --- Backbone: towns-and-up only (BL-620) ---------------------------------
        std::vector<int> towns;
        for (const int m : members)
            if (nodes[m].scale >= kMidScale)
                towns.push_back(m);
        const int n = static_cast<int>(towns.size());
        st.towns += n;
        if (n >= 2)
        {
            // Pairwise terrain-weighted A* costs; collect the reachable pairs as
            // candidate edges (a,b index into `towns`).
            //
            // DIRECTION (BL-1119 round 4; a path is directed and answered from its
            // destination's flood, BL-1126): a town pair is priced FROM THE LOWER TILE ID
            // TO THE HIGHER — `towns` is in tile order and a < b — and the link the tree or
            // the detour test chooses is laid in that same direction, so laying it reads
            // the cached answer. The nation's n towns cost n - 1 floods (every town but the
            // lowest is a destination), the fewest any direction can: every pair needs one
            // of its two ends flooded. The detour test's direct costs are these same
            // answers; it asks nothing of its own.
            struct edge { float cost; int a; int b; };
            std::vector<edge> edges;
            const long long floods_pairs_from = floods_now();
            for (int a = 0; a < n; ++a)
                for (int b = a + 1; b < n; ++b)
                {
                    const logistics_path& p =
                        intra_body_path(w, body, nodes[towns[a]].tile, nodes[towns[b]].tile);
                    // ONLY A LINK THAT CAN BE LAID IS A CANDIDATE (NR-945, LOGISTICS.md
                    // § 4). The flood crosses water at sea-leg cost, so an open-sea pair is
                    // "reachable" — and stamp_edge refuses it. Kept as a candidate it became
                    // a tree link that stranded a town, or an admitted loop in the test
                    // network that refused the real land loops beside it. Filtered here with
                    // stamp_edge's own rule, so a nation the sea divides builds one tree per
                    // landmass.
                    if (p.reachable)
                    {
                        const crossing_verdict v =
                            p.crosses_ocean ? crossing_kind(w, p) : crossing_verdict::strait;
                        if (v == crossing_verdict::too_long)
                            ++st.candidates_long_crossing;
                        if (v != crossing_verdict::strait)
                            ++st.candidates_unlayable;
                        else
                            edges.push_back({ p.cost, a, b });
                    }
                    report_units(++units_done); // BL-1072
                }
            st.floods_town_pairs += floods_now() - floods_pairs_from;

            // Deterministic edge order: cost, then lo-tile-id, then hi-tile-id.
            auto lo_tile = [&](const edge& e) { return std::min(nodes[towns[e.a]].tile, nodes[towns[e.b]].tile); };
            auto hi_tile = [&](const edge& e) { return std::max(nodes[towns[e.a]].tile, nodes[towns[e.b]].tile); };
            std::sort(edges.begin(), edges.end(), [&](const edge& e, const edge& f) {
                if (e.cost != f.cost) return e.cost < f.cost;
                if (lo_tile(e) != lo_tile(f)) return lo_tile(e) < lo_tile(f);
                return hi_tile(e) < hi_tile(f);
            });

            // Kruskal MST with union-find.
            std::vector<int> parent(n);
            for (int i = 0; i < n; ++i) parent[i] = i;
            std::function<int(int)> find = [&](int x) {
                while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
                return x;
            };
            std::vector<std::pair<int, int>> chosen;
            std::vector<std::vector<bool>> in_mst(n, std::vector<bool>(n, false));
            // The network as the detour test sees it: towns joined by the links laid so
            // far, each weighted by its DIRECT A* cost (BL-1119). Appended in edge order.
            std::vector<std::vector<std::pair<int, double>>> net(static_cast<std::size_t>(n));
            for (const edge& e : edges)
            {
                const int ra = find(e.a), rb = find(e.b);
                if (ra != rb)
                {
                    parent[ra] = rb;
                    chosen.emplace_back(e.a, e.b);
                    in_mst[e.a][e.b] = in_mst[e.b][e.a] = true;
                    net[static_cast<std::size_t>(e.a)].push_back({ e.b, static_cast<double>(e.cost) });
                    net[static_cast<std::size_t>(e.b)].push_back({ e.a, static_cast<double>(e.cost) });
                    ++st.mst_links;
                }
            }

            // THE DETOUR TEST (BL-1119; LOGISTICS.md § 4). The tree comes first, whole;
            // then every other reachable town pair, cheapest-first in the same (cost, lo,
            // hi) order, is laid only when the network's route between its two towns costs
            // more than kDetourRatio x its direct route. An admitted loop joins the network
            // at once, so a later candidate running beside it finds a serviceable route and
            // is refused — a second road beside a serviceable one is never built, and a loop
            // exists only where the tree forces a long way round. This replaces the
            // relative-neighbour redundancy edges, which laid the lattice.
            std::vector<std::pair<int, int>> loops;
            for (const edge& e : edges)
            {
                if (in_mst[e.a][e.b])
                    continue;
                ++st.loop_candidates;
                const double direct = static_cast<double>(e.cost);
                const double bound  = kDetourRatio * direct;
                if (network_route_cost(net, e.a, e.b, bound) > bound)
                {
                    loops.emplace_back(e.a, e.b);
                    net[static_cast<std::size_t>(e.a)].push_back({ e.b, direct });
                    net[static_cast<std::size_t>(e.b)].push_back({ e.a, direct });
                }
            }
            st.loops_admitted += static_cast<int>(loops.size());
            // BL-618/BL-621: ration the loops by qualification PERCENTILE, cheapest-first
            // (`loops` inherits the deterministic (cost, lo, hi) edge order). The MST is
            // never rationed — a nation's towns connect regardless; loops are the
            // qualified-labour luxury, and the median nation keeps half of them.
            //
            // BL-1119: the loops rationed are the ones the detour test admitted. Keeping a
            // cheapest-first PREFIX is consistent with the admission walk: every kept loop
            // was tested against a network holding only cheaper loops, all of them kept.
            const float loop_frac = std::clamp(qualification, 0.0f, 1.0f);
            const int loops_kept =
                static_cast<int>(static_cast<float>(loops.size()) * loop_frac);
            st.loops_kept += loops_kept;
            const std::size_t tree_count = chosen.size(); // chosen[0, tree_count) is the tree
            for (int i = 0; i < loops_kept; ++i)
                chosen.push_back(loops[static_cast<std::size_t>(i)]);

            // Rasterise: tier by the two towns' scales gated by qualification (BL-618),
            // and feed this nation's stamped tiles into the spur target set.
            std::vector<entity_id> stamped;
            const long long floods_lay_from = floods_now();
            for (std::size_t ci = 0; ci < chosen.size(); ++ci)
            {
                const auto [a, b] = chosen[ci];
                const bool is_tree = ci < tree_count;
                const std::uint8_t tier =
                    edge_tier(nodes[towns[a]].scale, nodes[towns[b]].scale, qualification);
                stamped.clear();
                const bool laid =
                    stamp_edge(w, body, nodes[towns[a]].tile, nodes[towns[b]].tile, tier, &stamped,
                               nullptr, &snapper, &st.half_crossings_refused);
                if (!laid)
                    ++(is_tree ? st.tree_links_refused : st.loops_refused);
                else
                    record(is_tree ? road_generation_trace::kind::tree
                                   : road_generation_trace::kind::loop,
                           nodes[towns[a]].tile, nodes[towns[b]].tile, nation);
                if (laid && nodes[towns[a]].scale >= kMajorScale
                    && nodes[towns[b]].scale >= kMajorScale)
                {
                    ++st.links_two_major;
                    if (tier == kHighway) ++st.links_highway;
                }
                for (const entity_id t : stamped)
                    if (nation_of(w, t) == nation)
                        add_target(t);
            }
            st.floods_backbone_lay += floods_now() - floods_lay_from;
        }

        // --- Village spurs (BL-620) -----------------------------------------------
        // Villages in tile-id order (members are already sorted), each laying one Track
        // to its nearest same-nation tile already JOINED to the backbone. A stamped spur's
        // tiles join the target set — they are joined, since the spur ends on a joined
        // tile — so later villages branch off earlier feeders rather than each running its
        // own long track; the incremental order is deterministic because the walk is.
        //
        // DIRECTION (BL-1119 round 4): a spur is priced from the village TO its target —
        // origin to destination, as LOGISTICS.md § 2 reads a path — so the flood is the
        // target's, and a target that is a town reuses the flood its backbone already
        // built. Measured 2026-09-25: pricing toward the village instead would build one
        // flood per spurring village (791 on seed 0 against this direction's 569).
        if (gw > 0)
        {
            constexpr long long kMaxSpurD2 =
                static_cast<long long>(kMaxSpurGridDist) * kMaxSpurGridDist;
            std::vector<entity_id> stamped;
            const long long floods_spurs_from = floods_now();
            for (const int m : members)
            {
                if (nodes[m].scale >= kMidScale)
                    continue; // towns are backbone members, not spur clients
                if (!spurs[static_cast<std::size_t>(m)])
                    continue; // BL-1119: below the spur floor, the street alone
                report_units(++units_done); // BL-1072: one village, before its A*
                // The kSpurCandidates nearest targets by (distance^2, tile id), capped.
                struct cand { long long d2; entity_id tile; };
                std::array<cand, kSpurCandidates> best;
                best.fill({ kMaxSpurD2 + 1, null_entity });
                for (const spur_target& t : targets)
                {
                    if (t.tile == nodes[m].tile)
                        continue;
                    const long long d2 = wrapped_d2(nodes[m].gx, nodes[m].gy, t.gx, t.gy);
                    if (d2 > kMaxSpurD2)
                        continue;
                    cand c{ d2, t.tile };
                    for (int s = 0; s < kSpurCandidates; ++s)
                        if (best[s].tile == null_entity || c.d2 < best[s].d2
                            || (c.d2 == best[s].d2 && c.tile < best[s].tile))
                            std::swap(c, best[s]);
                }
                bool laid = false;
                for (int s = 0; s < kSpurCandidates; ++s)
                {
                    if (best[s].tile == null_entity)
                        break;
                    stamped.clear();
                    if (!stamp_edge(w, body, nodes[m].tile, best[s].tile, kTrack, &stamped,
                                    &st.spurs_long_crossing, &snapper,
                                    &st.half_crossings_refused))
                        continue; // unreachable or open-sea route: try the next-nearest
                    for (const entity_id t : stamped)
                        if (nation_of(w, t) == nation)
                            add_target(t);
                    record(road_generation_trace::kind::spur, nodes[m].tile, best[s].tile, nation);
                    laid = true;
                    break;
                }
                ++(laid ? st.spurs_laid : st.spurs_failed);
                if (laid) on_network[static_cast<std::size_t>(m)] = 1;
            }
            st.floods_spurs += floods_now() - floods_spurs_from;
        }
    }

    // 5. Border links: one local road between the nearest centre pair of each
    //    territorially-adjacent nation pair, connecting the per-nation lattices.
    if (bit == w.bodies.end())
    {
        if (stats != nullptr) *stats = st;
        return;
    }
    const std::vector<entity_id>& grid = body_tile_grid(w, body); // grid_y*gw + grid_x

    // Territorial adjacency (sorted nation pair → adjacent), from a 4-cardinal
    // neighbour scan with east-west column wrap (matching the logistics topology).
    std::set<std::pair<entity_id, entity_id>> adjacency;
    auto note_adjacent = [&](entity_id na, entity_id nb) {
        if (na == null_entity || nb == null_entity || na == nb)
            return;
        adjacency.insert({ std::min(na, nb), std::max(na, nb) });
    };
    //
    // Cross-water adjacency (Sprint B2 cut 3): the scan used to look only at the immediate
    // 4-cardinal neighbour, so two nations facing each other across a single strait tile were
    // never "adjacent" and no border link was ever attempted — the shape that leaves a coastal
    // or island nation off the continental lattice entirely. The walk below instead scans each
    // row and column for the NEXT owned tile, tolerating a gap of up to kMaxCrossingTiles
    // unowned tiles (water, or unclaimed land) between them. A gap of 0 is the old direct-
    // neighbour case, so this strictly widens the relation rather than replacing it. The
    // stamp_edge strait bound then decides whether a road can actually follow the crossing.
    //
    // Deterministic: fixed row-major scan order, and `adjacency` is a std::set of sorted pairs,
    // so neither the discovery order nor the number of times a pair is found can vary the
    // result.
    auto scan_line = [&](auto at, int len, bool wraps) {
        for (int i = 0; i < len; ++i)
        {
            const entity_id na = nation_of(w, at(i));
            if (na == null_entity)
                continue;
            for (int step = 1; step <= kMaxCrossingTiles + 1; ++step)
            {
                const int j = i + step;
                if (j >= len && !wraps)
                    break;
                const entity_id nb = nation_of(w, at(wraps ? (j % len) : j));
                if (nb == null_entity)
                    continue;
                note_adjacent(na, nb);
                break; // the first owned tile past the gap is the neighbour; stop there
            }
        }
    };
    for (int r = 0; r < gh; ++r)
        scan_line([&](int c) { return grid[static_cast<std::size_t>(r) * gw + c]; }, gw, true);
    for (int cc = 0; cc < gw; ++cc)
        scan_line([&](int r) { return grid[static_cast<std::size_t>(r) * gw + cc]; }, gh, false);

    // A BORDER LINK ENDS ONLY ON A TOWN OR A SPURRING VILLAGE (Ben, 2026-09-25, the
    // density form; LOGISTICS.md § 4). Under the spur floor most villages keep a bare
    // street, and a link ending on one joined nothing — 106 of seed 46's 151 links did.
    // So each side's candidates are the centres ON their nation's network (`on_network`),
    // in the same tile order; a nation with none (every centre a bare street) offers no
    // endpoint, and that pair lays no link. `street_only` is kept as the stats' check
    // that no link ever ends off the network (write-only).
    std::map<entity_id, std::vector<int>> border_nodes;
    std::set<entity_id> street_only;
    for (const auto& [nation, members] : by_nation)
        for (const int m : members)
        {
            if (on_network[static_cast<std::size_t>(m)])
                border_nodes[nation].push_back(m);
            else
                street_only.insert(nodes[m].tile);
        }
    st.flood_fields_before_border = static_cast<long long>(w.logistics_flood_fields.size());

    // BL-1072: the border links carry the last units, spread over however
    // many adjacent pairs this map has.
    const long long border_units = kBorderUnitsPerNation * static_cast<long long>(by_nation.size());
    const long long border_base  = units_total - border_units;
    const long long border_pairs = static_cast<long long>(adjacency.size());
    long long       border_done  = 0;
    for (const auto& [na, nb] : adjacency)
    {
        report_units(border_base + border_done * border_units / std::max(1LL, border_pairs));
        ++border_done;
        if (by_nation.find(na) == by_nation.end() || by_nation.find(nb) == by_nation.end())
            continue; // a side with no centre at all on this body
        ++st.border_pairs;
        const auto ia = border_nodes.find(na);
        const auto ib = border_nodes.find(nb);
        if (ia == border_nodes.end() || ib == border_nodes.end())
        {
            ++st.border_pairs_no_endpoint; // one side is bare streets only
            continue;
        }

        // BL-620 prefilter: rank all cross pairs by wrapped grid distance (cheap integer
        // work), then A* only the kBorderProbePairs closest. The pair chosen is the
        // cheapest-by-A* among the probe set — deterministic: the probe order is
        // (distance^2, lo tile, hi tile) and the cost comparison is strict, so the first
        // minimum is canonical.
        struct border_pair { long long d2; entity_id ta; entity_id tb; };
        std::vector<border_pair> probe;
        probe.reserve(ia->second.size() * ib->second.size());
        for (const int a : ia->second)
            for (const int b : ib->second)
                probe.push_back({ wrapped_d2(nodes[a].gx, nodes[a].gy, nodes[b].gx, nodes[b].gy),
                                  nodes[a].tile, nodes[b].tile });
        std::sort(probe.begin(), probe.end(), [](const border_pair& x, const border_pair& y) {
            if (x.d2 != y.d2) return x.d2 < y.d2;
            if (x.ta != y.ta) return x.ta < y.ta;
            return x.tb < y.tb;
        });
        if (static_cast<int>(probe.size()) > kBorderProbePairs)
            probe.resize(kBorderProbePairs);

        // WHICH WAY THE PROBES ARE PRICED (BL-1119 round 4; a path is directed, BL-1126,
        // and answered from its destination's flood). Every probe of one nation pair is
        // priced the SAME way, so their costs compare like for like, and that way is
        // toward the side offering FEWER distinct probe endpoints — the fewer floods. A
        // tie keeps A -> B (the lower-id nation toward the higher), the direction the pass
        // always used. The chosen link is laid in the direction it was priced. A pure
        // function of the probe set, never of what a cache holds.
        std::set<entity_id> probe_a, probe_b;
        for (const border_pair& bp : probe)
        {
            probe_a.insert(bp.ta);
            probe_b.insert(bp.tb);
        }
        const bool toward_a = probe_a.size() < probe_b.size();

        float best = kUnreachable;
        entity_id best_from = null_entity, best_to = null_entity;
        for (const border_pair& bp : probe)
        {
            const entity_id from = toward_a ? bp.tb : bp.ta;
            const entity_id to   = toward_a ? bp.ta : bp.tb;
            const logistics_path& p = intra_body_path(w, body, from, to);
            if (p.reachable && p.cost < best)
            {
                best = p.cost;
                best_from = from;
                best_to   = to;
            }
        }
        const entity_id best_a = toward_a ? best_to : best_from; // nation A's endpoint
        const entity_id best_b = toward_a ? best_from : best_to; // nation B's endpoint
        if (best_from != null_entity
            && stamp_edge(w, body, best_from, best_to, kTrack, nullptr, &st.border_long_crossing,
                          &snapper, &st.half_crossings_refused))
        {
            record(road_generation_trace::kind::border, best_from, best_to, na);
            ++st.border_links;
            if (street_only.count(best_a) != 0 || street_only.count(best_b) != 0)
                ++st.border_links_street_only;
        }
    }

    report_units(units_total); // BL-1072: whole, whatever the border walk found
    st.floods_border = floods_now() - st.flood_fields_before_border;
    st.flood_fields = static_cast<long long>(w.logistics_flood_fields.size());
    st.snaps        = snapper.snaps;
    st.snaps_refused_cost = snapper.refused_cost;
    if (trace != nullptr)
        for (std::size_t i = 0; i < nodes.size(); ++i)
            if (on_network[i])
                trace->on_network.push_back(nodes[i].centre);
    if (stats != nullptr)
        *stats = st; // BL-1119 D1: write-only, read by nothing in this pass

    // The A* cost cache (world.astar_cost_cache) was populated road-free while this
    // pass measured centre-pair costs to lay the network out — correct for the MST
    // decision, but now stale: the stamped roads lower those same lanes' costs. Drop
    // it so the gameplay dispatch loop recomputes against the final road_level field
    // (the "invalidated when road_level changes" contract, world.hpp). The raster
    // index is road-independent and stays. Generation-time, so clearing all is cheap.
    // Roads change traversal cost, so they change reach and the nearest-anchor field
    // too: ONE call, the owner of the set (logistics.hpp), so a cache added later is
    // never missed here — the hand-written clear this replaced missed lp_anchor_fields.
    invalidate_logistics_caches(w);
}

// ---------------------------------------------------------------------------
// Ancient roads, stamped from the history's record (BL-768)
// ---------------------------------------------------------------------------

void stamp_history_roads(world& w, entity_id body,
                         const std::vector<history_road_node>& nodes,
                         const std::vector<history_corridor>&  corridors,
                         generation_progress* progress, history_road_stats* stats,
                         history_road_trace* trace)
{
    history_road_stats hs{};
    const long long floods_at_entry = static_cast<long long>(w.logistics_flood_fields.size());
    if (corridors.empty() || nodes.empty())
        return; // A world with no Era -1 pass. The whole call is a no-op.

    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return;
    const int gw = std::max(1, bit->second.grid_width);
    const int gh = std::max(1, bit->second.grid_height);

    // grid_y*gw + grid_x -> tile, the same raster index the region anchors use
    // (settlement.hpp § region::anchor) and the same one generate_roads' border
    // pass reads. Built once here, not per corridor.
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (static_cast<int>(grid.size()) < gw * gh)
        return;

    auto tile_of = [&](const history_road_node& n) -> entity_id {
        if (n.col < 0 || n.col >= gw || n.row < 0 || n.row >= gh)
            return null_entity;
        return grid[static_cast<std::size_t>(n.row) * gw + n.col];
    };

    // WHICH WAY A CORRIDOR IS PRICED (BL-1119 round 4, after BL-1126 made a path
    // directed: `intra_body_path(O, D)` is O -> D, answered from D's flood field). A
    // corridor is an unordered pair (`a < b` by region index), so its direction is a
    // choice, and the choice is the pass's cost: every distinct destination is one
    // whole-body flood. The history's corridors radiate from hubs — a parent region
    // and its foundings, a staging holding and its objectives — so each corridor is
    // priced TOWARD ITS BUSIER END: the endpoint tile more corridors touch, counted
    // over this call's own corridor set; a tie keeps the higher-index region `b`, the
    // direction the pass always used. One flood at a hub then answers every line into
    // it. A pure function of the corridor set — never of what a cache happens to hold.
    std::map<entity_id, int> corridor_degree;
    for (const history_corridor& c : corridors)
    {
        if (c.a >= nodes.size() || c.b >= nodes.size())
            continue;
        const entity_id ta = tile_of(nodes[c.a]);
        const entity_id tb = tile_of(nodes[c.b]);
        if (ta == null_entity || tb == null_entity || ta == tb)
            continue;
        ++corridor_degree[ta];
        ++corridor_degree[tb];
    }

    // `corridors` arrives sorted by (a, b) and is walked in that order. The ORDER
    // MATTERS: a later corridor's route can reuse an earlier one's road (its flood may
    // have seen it), and the BL-1252 snap re-walks a later corridor onto the roads
    // already laid. Stamping still takes the max per tile, so no tier is lowered.
    // BL-1072: one unit per corridor on the loading bar. Write-only.
    const int corridor_total = static_cast<int>(std::min<std::size_t>(corridors.size(), 1000000));
    int       corridor_done  = 0;
    std::set<entity_id> destinations; // BL-1119 round 4 stats: the tiles priced toward
    road_snapper        snapper(w, body); // BL-1252: no parallel roads
    for (const history_corridor& c : corridors)
    {
        if (progress != nullptr && corridor_done < corridor_total)
            progress->report_sub(++corridor_done, corridor_total);
        if (c.a >= nodes.size() || c.b >= nodes.size())
            continue; // A record written against a shorter node array.
        const history_road_node& na = nodes[c.a];
        const history_road_node& nb = nodes[c.b];

        const entity_id ta = tile_of(na);
        const entity_id tb = tile_of(nb);
        if (ta == null_entity || tb == null_entity || ta == tb)
            continue;
        // Toward the busier end; the tie keeps a -> b.
        const bool toward_a = corridor_degree[ta] > corridor_degree[tb];
        const entity_id from = toward_a ? tb : ta;
        const entity_id to   = toward_a ? ta : tb;

        // A region anchored on coastal water is legitimate (BL-777, the water
        // ownership ruling), and it simply carries no road: the corridor is laid
        // up to the last shore and the crossing ONTO the anchor is dropped, because
        // nothing continues past it (BL-1376, `layable_crossings` — this pass was the
        // largest source of the half crossings that ruling removed). The strait rule
        // still refuses a route that crosses open ocean. Neither is special-cased
        // here — the ancient network obeys the same rules the national lattice does.
        // BL-949: a corridor the sim carried at its THIRD rung (a Post Road,
        // `history_corridor::tier` 3 -- bought with capital, not walked) stamps
        // at the campaign ladder's top grade whatever its traffic reads. Read
        // off the carried rung, never off `uses`: a purchase adds one walk.
        std::uint8_t tier = ancient_tier(c.uses, na.reach_mod, nb.reach_mod);
        if (c.tier >= 3) tier = kHighway;
        ++hs.corridors;
        destinations.insert(to);
        if (stamp_edge(w, body, from, to, tier, nullptr, &hs.refused_long_crossing, &snapper,
                       &hs.half_crossings_refused))
        {
            ++hs.laid;
            if (trace != nullptr) // write-only: the route stamp_edge just laid (BL-1252: snapped)
                trace->routes.push_back({ from, to, tier, g_last_laid });
        }
    }
    hs.destinations = static_cast<int>(destinations.size());
    hs.floods = static_cast<long long>(w.logistics_flood_fields.size()) - floods_at_entry;
    hs.snaps  = snapper.snaps;
    hs.snaps_refused_cost = snapper.refused_cost;
    if (stats != nullptr)
        *stats = hs; // BL-1119 round 4: write-only

    // Same contract as generate_roads' tail: road_level moved, so every cache
    // keyed on traversal cost is stale — the whole set, through its one owner.
    invalidate_logistics_caches(w);
}

// ---------------------------------------------------------------------------
// Roads pull toward markets (BL-1138) — road_generation.hpp § the same title
// ---------------------------------------------------------------------------

namespace {

constexpr std::int64_t kNoCost = -1;

/// A cell's weight in the pass's integer unit: `tile_traversal_cost` (LOGISTICS.md § 1,
/// the one weight function) in millionths, rounded.
std::int64_t market_cell_weight(const tile_component& tc)
{
    // A PER-CELL PLANNER WEIGHT, NOT THE WORLD'S COST MODEL. BL-1340 moved the road
    // discount onto the edge, and this pass's grid is per cell: the walk it feeds chooses
    // which route to lay, and it must still prefer ground a road already serves (
    // LOGISTICS.md § 4, "it reuses the roads that already shorten it"). So the cell reads
    // the best tier on any of its sides — an estimate of the crossings a route through it
    // would use, within a hundredth of the edge-exact figure on a stamped lattice, where
    // a run of road gives every interior cell the run's tier on both sides. What a convoy
    // actually pays is the edge (`flood_edge_cost`); nothing outside this pass reads this.
    return static_cast<std::int64_t>(
        std::llround(static_cast<double>(tile_traversal_cost(tc)
                                         * road_traversal_multiplier(max_road_tier(tc))) * 1.0e6));
}

/// The body's raster as the pass walks it, kept current as the pass stamps.
struct market_cost_grid
{
    int gw = 0, gh = 0;
    std::vector<entity_id>    tile;   ///< raster -> tile (null = no cell)
    std::vector<std::int64_t> q;      ///< cell weight; kNoCost = no cell
    std::vector<char>         water;  ///< shore water / lake: entered in strait runs only
    std::vector<char>         ocean;  ///< open ocean: never entered (a walk may start on it)
    std::vector<char>         roaded; ///< land on the network: any side carries a road
    std::vector<entity_id>    nation; ///< the nation holding the cell
};

market_cost_grid build_market_cost_grid(world& w, entity_id body)
{
    market_cost_grid g;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end()) return g;
    g.gw = bit->second.grid_width;
    g.gh = bit->second.grid_height;
    if (g.gw <= 0 || g.gh <= 0) { g.gw = g.gh = 0; return g; }
    g.tile = body_tile_grid(w, body);
    const std::size_t n = static_cast<std::size_t>(g.gw) * static_cast<std::size_t>(g.gh);
    if (g.tile.size() < n) { g.gw = g.gh = 0; g.tile.clear(); return g; }
    g.q.assign(n, kNoCost);
    g.water.assign(n, 0);
    g.ocean.assign(n, 0);
    g.roaded.assign(n, 0);
    g.nation.assign(n, null_entity);
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto it = w.tiles.find(g.tile[i]);
        if (it == w.tiles.end()) continue;
        const tile_component& tc = it->second;
        g.q[i] = market_cell_weight(tc);
        g.nation[i] = nation_of(w, g.tile[i]);
        // BL-1340: a bridged water cell is ON the network too (a run of crossings over a
        // strait is a bridge), so `roaded` reads the field rather than the substrate. The
        // walk still admits water only inside a strait run, whatever this says.
        g.roaded[i] = tile_has_road(tc) ? 1 : 0;
        if (is_water(tc.substrate))
        {
            if (is_open_ocean(tc.substrate)) g.ocean[i] = 1;
            else                             g.water[i] = 1;
        }
    }
    return g;
}

/// One Dijkstra over (cell, water run 0..kMaxCrossingTiles) states: a water cell is
/// entered only within a run of at most kMaxCrossingTiles (a strait), open ocean never.
/// @p roads_only admits only roaded land; @p held_by (non-null) admits only land that
/// nation holds. Frontier ordered on (cost, state), unique. Stops when @p stop says so
/// of a settled cell (returning it), or past @p bound (>= 0); else -1.
struct market_walk
{
    std::vector<std::int64_t> dist;   ///< per state
    std::vector<std::int32_t> parent; ///< per state, -1 at a source
    int runs = kMaxCrossingTiles + 1;

    std::int64_t cell_cost(int cell) const
    {
        std::int64_t best = kNoCost;
        for (int r = 0; r < runs; ++r)
        {
            const std::int64_t d = dist[static_cast<std::size_t>(cell) * runs + r];
            if (d != kNoCost && (best == kNoCost || d < best)) best = d;
        }
        return best;
    }
    std::vector<int> path_to(int cell) const
    {
        int best_s = -1;
        std::int64_t best = kNoCost;
        for (int r = 0; r < runs; ++r)
        {
            const int s = cell * runs + r;
            const std::int64_t d = dist[static_cast<std::size_t>(s)];
            if (d != kNoCost && (best == kNoCost || d < best)) { best = d; best_s = s; }
        }
        std::vector<int> out;
        for (int s = best_s; s >= 0; s = parent[static_cast<std::size_t>(s)])
            out.push_back(s / runs);
        std::reverse(out.begin(), out.end());
        return out;
    }
};

template <class Stop>
int run_market_walk(const market_cost_grid& g, const std::vector<int>& sources, bool roads_only,
                    entity_id held_by, std::int64_t bound, Stop stop, market_walk& out,
                    long long* walks)
{
    if (walks != nullptr) ++*walks;
    const int runs = out.runs;
    const std::size_t n = static_cast<std::size_t>(g.gw) * static_cast<std::size_t>(g.gh);
    out.dist.assign(n * static_cast<std::size_t>(runs), kNoCost);
    out.parent.assign(n * static_cast<std::size_t>(runs), -1);
    std::vector<char> done(n * static_cast<std::size_t>(runs), 0);
    using item = std::pair<std::int64_t, int>;
    std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
    for (const int c : sources)
    {
        if (c < 0 || static_cast<std::size_t>(c) >= n || g.q[static_cast<std::size_t>(c)] == kNoCost)
            continue;
        const bool wet = g.water[static_cast<std::size_t>(c)] || g.ocean[static_cast<std::size_t>(c)];
        const int s = c * runs + (wet ? 1 : 0);
        if (out.dist[static_cast<std::size_t>(s)] == 0) continue;
        out.dist[static_cast<std::size_t>(s)] = 0;
        pq.push({ 0, s });
    }
    while (!pq.empty())
    {
        const auto [d, s] = pq.top();
        pq.pop();
        if (done[static_cast<std::size_t>(s)]) continue;
        if (bound >= 0 && d > bound) break;
        done[static_cast<std::size_t>(s)] = 1;
        const int c = s / runs, run = s % runs;
        if (stop(c)) return c;
        const int cx = c % g.gw, cy = c / g.gw;
        const int nbr[4][2] = { { cx - 1, cy }, { cx + 1, cy }, { cx, cy - 1 }, { cx, cy + 1 } };
        for (const auto& p : nbr)
        {
            if (p[1] < 0 || p[1] >= g.gh) continue;
            const int vx = ((p[0] % g.gw) + g.gw) % g.gw; // the east-west wrap
            const int v  = p[1] * g.gw + vx;
            const std::size_t vi = static_cast<std::size_t>(v);
            if (g.q[vi] == kNoCost || g.ocean[vi]) continue;
            int nrun = 0;
            if (g.water[vi])
            {
                nrun = run + 1;
                if (nrun > kMaxCrossingTiles) continue; // past a strait: open water
            }
            else
            {
                if (roads_only && !g.roaded[vi]) continue;
                if (held_by != null_entity && g.nation[vi] != held_by) continue;
            }
            const int ns = v * runs + nrun;
            const std::int64_t nd = d + g.q[static_cast<std::size_t>(c)] + g.q[vi];
            std::int64_t& cur = out.dist[static_cast<std::size_t>(ns)];
            if (cur == kNoCost || nd < cur)
            {
                cur = nd;
                out.parent[static_cast<std::size_t>(ns)] = s;
                pq.push({ nd, ns });
            }
        }
    }
    return -1;
}

int cell_of(const world& w, int gw, entity_id tile)
{
    const auto it = w.tiles.find(tile);
    if (it == w.tiles.end()) return -1;
    return it->second.grid_y * gw + it->second.grid_x;
}

} // namespace

void undo_market_roads(world& w, const market_road_trace& trace)
{
    // BL-1340: a raise is now (tile, the whole six-side mask before it). Both ends of
    // every laid edge have a record, so restoring the masks last-first restores both
    // halves of every crossing — the mirror invariant survives an undo.
    for (auto it = trace.raises.rbegin(); it != trace.raises.rend(); ++it)
    {
        const auto tit = w.tiles.find(it->first);
        if (tit != w.tiles.end()) tit->second.road_edges = it->second;
    }
    invalidate_logistics_caches(w);
}

void lay_market_roads(world& w, entity_id body, market_road_stats* stats, market_road_trace* trace)
{
    market_road_stats st{};
    market_cost_grid g = build_market_cost_grid(w, body);
    if (g.gw == 0)
    {
        if (stats != nullptr) *stats = st;
        return;
    }
    const int gw = g.gw;
    const std::size_t ncell = g.q.size();
    auto is_land = [&](int c) {
        const std::size_t i = static_cast<std::size_t>(c);
        return g.q[i] != kNoCost && !g.water[i] && !g.ocean[i];
    };

    // The markets: anchored, on this body, ascending id.
    struct mkt { entity_id id; entity_id tile; int cell; entity_id nation; int scale; };
    std::vector<mkt> markets;
    for (const auto& [mid, mc] : w.markets)
    {
        if (mc.body != body) continue;
        const int c = cell_of(w, gw, mc.centre_tile);
        if (c < 0 || static_cast<std::size_t>(c) >= ncell) continue;
        markets.push_back({ mid, mc.centre_tile, c, nation_of(w, mc.centre_tile), kMidScale });
    }
    std::sort(markets.begin(), markets.end(), [](const mkt& a, const mkt& b) { return a.id < b.id; });
    st.markets = static_cast<int>(markets.size());
    if (markets.empty())
    {
        if (stats != nullptr) *stats = st;
        return;
    }

    // The towns (scale >= 2), ascending tile; the highest centre scale per tile is what a
    // market end reads as its scale (a centre on no centre's tile reads as a Town).
    struct town { entity_id tile; int cell; entity_id nation; int scale; };
    std::vector<town> towns;
    std::map<entity_id, int> scale_at;
    for (const auto& [cid, tile] : w.population_centre_tile)
    {
        const auto tit = w.tiles.find(tile);
        if (tit == w.tiles.end() || tit->second.body != body) continue;
        const auto pit = w.population_centres.find(cid);
        const int sc = pit != w.population_centres.end() ? static_cast<int>(pit->second.scale) : 1;
        int& s = scale_at[tile];
        s = std::max(s, sc);
    }
    for (const auto& [tile, sc] : scale_at)
        if (sc >= kMidScale)
            towns.push_back({ tile, cell_of(w, gw, tile), nation_of(w, tile), sc });
    st.towns = static_cast<int>(towns.size());
    std::set<entity_id> nations_with_towns;
    for (const town& t : towns)
        if (t.nation != null_entity) nations_with_towns.insert(t.nation);
    auto has_backbone = [&](entity_id n) { return n != null_entity && nations_with_towns.count(n) != 0; };
    for (mkt& m : markets)
    {
        const auto it = scale_at.find(m.tile);
        if (it != scale_at.end()) m.scale = std::max(kMidScale, it->second);
        if (m.nation == null_entity) ++st.markets_unowned;
        if (!has_backbone(m.nation)) ++st.no_backbone;
    }

    const std::map<entity_id, float> pct = road_qualification_percentiles(w);
    auto pct_of = [&](entity_id n) {
        const auto it = pct.find(n);
        return it != pct.end() ? it->second : 0.0f; // unowned: below every gate (generate_roads' rule)
    };

    std::set<entity_id> raised;
    // Stamp a route at @p level (land cells only, max on overlap). EACH TILE TAKES THE TIER
    // OF THE NATION WHOSE LAND IT CROSSES (Ben, 2026-10-03): a tile's level is the link's,
    // capped by the gate at the percentile of the nation holding the tile (`edge_tier` of
    // the link's two end scales @p sa / @p sb), so a sub-0.40 nation's ground stays Track
    // and unowned land (percentile 0) reads Track. Returns the land cells on the route: a
    // route with none lays nothing.
    // BL-1340: the route lays EDGES between consecutive cells, WATER INCLUDED — a run of
    // crossings over a strait is a bridge (Ben, 2026-10-17). A crossing takes the lower of
    // the two ends' national gates — the same "lower of its two nations" reading the
    // trunk's tier already takes (Ben, 2026-10-03) — so a sub-0.40 nation's border still
    // stays Track and unowned land reads Track, whichever end of the edge is walked. A
    // WATER end gates nothing: nobody holds the sea, so reading its (absent) nation as
    // percentile 0 would drop every bridge to Track and cap a Highway at the first strait,
    // which is a gate on the WEATHER rather than on a nation's development.
    auto stamp = [&](const std::vector<int>& cells, std::uint8_t link_level, int sa, int sb,
                     std::vector<entity_id>* path) {
        int land = 0;
        int laid = 0; // crossings actually written
        for (const int c : cells)
        {
            if (path != nullptr) path->push_back(g.tile[static_cast<std::size_t>(c)]);
            if (is_land(c)) ++land;
        }
        // BL-1376: a bridge is laid whole or not at all, so a water run reaching either END
        // of the route — a join or pull that walks onto a water-centred market, say — is
        // dropped whole rather than laying a deck into open water (`layable_crossings`).
        const crossing_window cw =
            layable_crossings(cells.size(), [&](std::size_t i) { return !is_land(cells[i]); });
        st.half_crossings_refused += cw.dropped;
        for (std::size_t k = static_cast<std::size_t>(cw.lo); k < static_cast<std::size_t>(cw.hi); ++k)
        {
            const std::size_t ca = static_cast<std::size_t>(cells[k]);
            const std::size_t cb = static_cast<std::size_t>(cells[k + 1]);
            const entity_id ta = g.tile[ca], tb = g.tile[cb];
            if (ta == null_entity || tb == null_entity) continue;
            const int side = road_side_between(w, ta, tb);
            if (side < 0) continue;
            // The gate of each LAND end; a water end gates nothing (above). Both ends
            // water — the middle of a strait — takes the link's own level.
            std::uint8_t level = link_level;
            if (is_land(cells[k]))
                level = std::min(level, edge_tier(sa, sb, pct_of(g.nation[ca])));
            if (is_land(cells[k + 1]))
                level = std::min(level, edge_tier(sa, sb, pct_of(g.nation[cb])));
            const auto ait = w.tiles.find(ta);
            const auto bit = w.tiles.find(tb);
            if (ait == w.tiles.end() || bit == w.tiles.end()) continue;
            if (road_tier_on_side(ait->second, side) >= level) continue;
            // The masks BEFORE the lay, recorded only if the lay happens: pushing first
            // let a refused lay (a side no walk can cross, no neighbour) inflate
            // `raises_before`, which every replay in road_generation_harness indexes by
            // (review of 0831de6d).
            const std::uint16_t was_a = ait->second.road_edges;
            const std::uint16_t was_b = bit->second.road_edges;
            if (!lay_road_edge(w, ta, side, level)) continue;
            if (trace != nullptr)
            {
                trace->raises.push_back({ ta, was_a });
                trace->raises.push_back({ tb, was_b });
            }
            ++laid;
            raised.insert(ta);
            raised.insert(tb);
            g.roaded[ca] = 1;
            g.roaded[cb] = 1;
            g.q[ca] = market_cell_weight(ait->second); // the road now discounts the cell
            g.q[cb] = market_cell_weight(bit->second);
        }
        // BL-1340: A LINK IS LAID ONLY IF A CROSSING WAS WRITTEN. A road is an edge, so a
        // route of one cell lays nothing however much land it holds. Reporting such a link
        // as laid would have the pass claim a trunk it never stamped; it counts as
        // `trunk_empty` instead, which is what "admitted, but nothing laid" already means.
        // (A strait no longer causes this: the bridge over it is laid like any other run.)
        return laid > 0 ? land : 0;
    };
    auto raises_now = [&]() { return trace != nullptr ? trace->raises.size() : std::size_t{ 0 }; };

    market_walk mw;
    // ON ITS NATION'S BACKBONE: a road-only walk over the nation's OWN roads (and the
    // straits between them) from the centre reaches one of the nation's towns. A land
    // centre must carry a road itself; a water centre carries none.
    auto on_backbone = [&](const mkt& m) {
        if (!has_backbone(m.nation)) return false;
        if (is_land(m.cell) && !g.roaded[static_cast<std::size_t>(m.cell)]) return false;
        std::vector<char> target(ncell, 0);
        for (const town& t : towns)
            if (t.nation == m.nation) target[static_cast<std::size_t>(t.cell)] = 1;
        return run_market_walk(g, { m.cell }, /*roads_only=*/true, m.nation, -1,
                   [&](int c) { return target[static_cast<std::size_t>(c)] != 0; }, mw, &st.walks) >= 0;
    };
    auto count_off_backbone = [&]() {
        int off = 0;
        for (const mkt& m : markets)
            if (!on_backbone(m)) ++off;
        return off;
    };
    st.off_backbone_before = count_off_backbone();

    // 0. THE TRUNK'S PAIRS, on the network as found: each centre's K nearest centres by
    //    direct route, unioned, each priced from a land end (the lower id's when both are).
    std::vector<std::vector<std::int64_t>> found(markets.size());
    for (std::size_t i = 0; i < markets.size(); ++i)
    {
        run_market_walk(g, { markets[i].cell }, /*roads_only=*/false, null_entity, -1,
                        [](int) { return false; }, mw, &st.walks);
        found[i].resize(markets.size(), kNoCost);
        for (std::size_t j = 0; j < markets.size(); ++j)
            found[i][j] = mw.cell_cost(markets[j].cell);
    }
    struct pair_c { std::int64_t d; std::size_t a; std::size_t b; std::size_t from; };
    std::set<std::pair<std::size_t, std::size_t>> seen;
    std::vector<pair_c> pairs;
    for (std::size_t i = 0; i < markets.size(); ++i)
    {
        std::vector<std::pair<std::int64_t, std::size_t>> near;
        for (std::size_t j = 0; j < markets.size(); ++j)
        {
            if (j == i || markets[j].cell == markets[i].cell) continue;
            if (found[i][j] != kNoCost) near.push_back({ found[i][j], j });
        }
        std::sort(near.begin(), near.end());
        for (int k = 0; k < kMarketTrunkNeighbours && k < static_cast<int>(near.size()); ++k)
        {
            const std::size_t j = near[static_cast<std::size_t>(k)].second;
            const std::size_t lo = std::min(i, j), hi = std::max(i, j);
            if (!seen.insert({ lo, hi }).second) continue;
            // Priced from a LAND end: a walk never enters open ocean, so a price read
            // toward an ocean centre does not exist.
            std::size_t from = lo;
            if (!is_land(markets[lo].cell) && is_land(markets[hi].cell)) from = hi;
            const std::size_t to = from == lo ? hi : lo;
            const std::int64_t d = is_land(markets[from].cell) ? found[from][to] : kNoCost;
            pairs.push_back({ d, lo, hi, from });
        }
    }
    st.trunk_pairs = static_cast<int>(pairs.size());

    // 1. JOIN — every market centre on its nation's own backbone.
    for (const mkt& m : markets)
    {
        if (!has_backbone(m.nation)) continue; // counted in no_backbone: nothing to join
        if (on_backbone(m)) continue;
        // The nation's own joined roads: a road-only walk over its own roads from its towns.
        std::vector<int> src;
        for (const town& t : towns)
            if (t.nation == m.nation) src.push_back(t.cell);
        run_market_walk(g, src, /*roads_only=*/true, m.nation, -1, [](int) { return false; },
                        mw, &st.walks);
        std::vector<char> joined(ncell, 0);
        for (int c = 0; c < static_cast<int>(ncell); ++c)
            if (is_land(c) && g.roaded[static_cast<std::size_t>(c)] && mw.cell_cost(c) != kNoCost)
                joined[static_cast<std::size_t>(c)] = 1;
        market_road_trace::link l;
        l.k = market_road_trace::kind::join;
        l.from = m.tile;
        l.market_a = m.id;
        l.raises_before = raises_now();
        // The join is the nation's own road, so its route stays on the nation's own land
        // (and the straits between): a route over another nation's ground, or an
        // unclaimed margin, would leave the centre off its own backbone still.
        const int hit = run_market_walk(g, { m.cell }, /*roads_only=*/false, m.nation, -1,
            [&](int c) { return joined[static_cast<std::size_t>(c)] != 0; }, mw, &st.walks);
        if (hit < 0)
        {
            ++st.joins_failed;
            if (trace != nullptr) trace->links.push_back(std::move(l));
            continue;
        }
        l.to = g.tile[static_cast<std::size_t>(hit)];
        l.direct_q = mw.cell_cost(hit);
        l.tier = edge_tier(m.scale, kMidScale, pct_of(m.nation));
        const std::vector<int> route = mw.path_to(hit);
        l.laid = stamp(route, l.tier, m.scale, kMidScale, trace != nullptr ? &l.path : nullptr) > 0;
        if (l.laid) ++st.joins_laid;
        else        ++st.joins_failed;
        if (trace != nullptr) trace->links.push_back(std::move(l));
    }

    // 2. PULL — a town weighed by how much nearer the link brings it to its market.
    std::map<entity_id, std::size_t> market_index;
    for (std::size_t i = 0; i < markets.size(); ++i) market_index[markets[i].id] = i;
    std::vector<std::vector<std::size_t>> pull_towns(markets.size());
    for (std::size_t ti = 0; ti < towns.size(); ++ti)
    {
        const auto it = market_index.find(market_for_tile(w, towns[ti].tile));
        if (it == market_index.end()) continue;
        const mkt& m = markets[it->second];
        if (towns[ti].nation == null_entity || m.nation != towns[ti].nation) continue;
        if (towns[ti].cell == m.cell) continue;
        ++st.towns_in_nation;
        pull_towns[it->second].push_back(ti);
    }
    market_walk direct;
    for (std::size_t i = 0; i < markets.size(); ++i)
    {
        if (pull_towns[i].empty()) continue;
        const mkt& m = markets[i];
        std::vector<char> settled(pull_towns[i].size(), 0);
        bool first = true;
        for (;;)
        {
            run_market_walk(g, { m.cell }, /*roads_only=*/false, null_entity, -1,
                            [](int) { return false; }, direct, &st.walks);
            run_market_walk(g, { m.cell }, /*roads_only=*/true, null_entity, -1,
                            [](int) { return false; }, mw, &st.walks);
            // The heaviest town failing the detour test: gain = network - direct; a town
            // the network does not reach at all weighs most; ties to the lower tile.
            int best = -1;
            std::int64_t best_gain = 0, best_net = kNoCost;
            for (std::size_t k = 0; k < pull_towns[i].size(); ++k)
            {
                if (settled[k]) continue;
                const town& t = towns[pull_towns[i][k]];
                const std::int64_t d = direct.cell_cost(t.cell);
                if (d == kNoCost) { settled[k] = 1; continue; } // no layable route
                const std::int64_t net = mw.cell_cost(t.cell);
                if (net != kNoCost && net <= 2 * d) continue;
                if (first) ++st.pull_candidates;
                const std::int64_t gain = net == kNoCost
                                              ? std::numeric_limits<std::int64_t>::max()
                                              : net - d;
                if (best < 0 || gain > best_gain)
                {
                    best = static_cast<int>(k);
                    best_gain = gain;
                    best_net = net;
                }
            }
            first = false;
            if (best < 0)
            {
                // The market's pull walk is over: no town of it fails the test now.
                if (trace != nullptr)
                {
                    market_road_trace::link e;
                    e.k = market_road_trace::kind::pull_settled;
                    e.market_a = m.id;
                    e.to = m.tile;
                    e.raises_before = raises_now();
                    trace->links.push_back(std::move(e));
                }
                break;
            }
            settled[static_cast<std::size_t>(best)] = 1;
            const town& t = towns[pull_towns[i][static_cast<std::size_t>(best)]];
            market_road_trace::link l;
            l.k = market_road_trace::kind::pull;
            l.from = t.tile;
            l.to = m.tile;
            l.market_a = m.id;
            l.direct_q = direct.cell_cost(t.cell);
            l.network_q = best_net;
            l.raises_before = raises_now();
            l.tier = edge_tier(t.scale, m.scale, pct_of(t.nation));
            std::vector<int> route = direct.path_to(t.cell);
            std::reverse(route.begin(), route.end()); // town -> market
            l.laid = stamp(route, l.tier, t.scale, m.scale, trace != nullptr ? &l.path : nullptr) > 0;
            if (l.laid) ++st.pull_laid;
            if (trace != nullptr) trace->links.push_back(std::move(l));
        }
    }

    // 3. TRUNK — cheapest first; the detour test re-read at each pair's turn.
    std::sort(pairs.begin(), pairs.end(), [&](const pair_c& x, const pair_c& y) {
        const bool xu = x.d == kNoCost, yu = y.d == kNoCost;
        if (xu != yu) return !xu;
        if (x.d != y.d) return x.d < y.d;
        if (markets[x.a].id != markets[y.a].id) return markets[x.a].id < markets[y.a].id;
        return markets[x.b].id < markets[y.b].id;
    });
    for (const pair_c& p : pairs)
    {
        const mkt& from = markets[p.from];
        const mkt& to   = markets[p.from == p.a ? p.b : p.a];
        market_road_trace::link l;
        l.k = market_road_trace::kind::trunk;
        l.from = from.tile;
        l.to = to.tile;
        l.market_a = markets[p.a].id;
        l.market_b = markets[p.b].id;
        l.pair_q = p.d;
        l.raises_before = raises_now();
        if (p.d == kNoCost)
        {
            ++st.trunk_unpriced;
            if (trace != nullptr) trace->links.push_back(std::move(l));
            continue;
        }
        run_market_walk(g, { from.cell }, /*roads_only=*/false, null_entity, -1,
                        [&](int c) { return c == to.cell; }, direct, &st.walks);
        const std::int64_t d = direct.cell_cost(to.cell);
        l.direct_q = d;
        if (d == kNoCost)
        {
            ++st.trunk_unpriced;
            if (trace != nullptr) trace->links.push_back(std::move(l));
            continue;
        }
        run_market_walk(g, { from.cell }, /*roads_only=*/true, null_entity, 2 * d,
                        [&](int c) { return c == to.cell; }, mw, &st.walks);
        const std::int64_t net = mw.cell_cost(to.cell);
        l.network_q = net;
        if (net != kNoCost && net <= 2 * d)
        {
            ++st.trunk_refused; // a serviceable route already joins them
            if (trace != nullptr) trace->links.push_back(std::move(l));
            continue;
        }
        l.tier = edge_tier(from.scale, to.scale, std::min(pct_of(from.nation), pct_of(to.nation)));
        l.laid = stamp(direct.path_to(to.cell), l.tier, from.scale, to.scale,
                       trace != nullptr ? &l.path : nullptr) > 0;
        if (l.laid) ++st.trunk_laid;
        else        ++st.trunk_empty;
        if (trace != nullptr) trace->links.push_back(std::move(l));
    }

    st.off_backbone_after = count_off_backbone();
    st.tiles_raised = static_cast<int>(raised.size());
    if (stats != nullptr) *stats = st;
    // road_level moved: every traversal cache is stale (generate_roads' contract).
    if (!raised.empty()) invalidate_logistics_caches(w);
}


// ---------------------------------------------------------------------------
// BL-1347 -- GENERATION ROADS EVERY BUILDING SITE IT STAMPS
// ---------------------------------------------------------------------------
// A building needs a road on its tile (PRODUCTION.md § A building needs a road), and the
// rule binds the generated world as it binds play (Ben, 2026-10-16): exempting what
// generation laid would make the opening world the one place the rule does not hold. The
// road passes above run BEFORE any building exists -- the roster, the charters, the state
// handover and the hub/station seeding all stamp later -- so the crossing to a site cannot
// be laid by the pass that laid the lattice. This is that pass, run after the stampers.
//
// ONE TRACK PER UNROADED SITE, laid the way a village lays a spur (BL-620): the three
// nearest tiles that already carry a road, tried in order, `stamp_edge` doing the A*, the
// strait rules, the bridge cap and the BL-1252 snap exactly as every other link does. So
// what a site gets is a chain of crossings from the network out to it -- the same chain
// BL-1348 makes the player build -- and not a lone edge stranded in open country.
//
// DETERMINISTIC: sites are walked in (row, column, tile id) order off `world::buildings`'
// unordered map, candidates are ranked by (wrapped grid distance^2, tile id), and every
// tile a stamp roads joins the candidate set, so a later site branches off an earlier
// site's track exactly as a later village branches off an earlier spur.
//
// IDEMPOTENT: a site whose tile already carries a crossing is skipped, so calling it
// twice -- once at the tail of world generation, once after the charter web is laid --
// does no second work and lays no second road.
namespace {

/// THE OWN-GROUND JOIN, shared by the site pass (a site to its capital's network) and the
/// LP seeding's port link (a port's tile to the network on its own coast; Ben, 2026-10-25).
/// One raster view of a body, with the three cell tests both readers make.
struct own_ground_view
{
    const world& w;
    std::vector<entity_id> grid; // a copy: caches move as roads are laid
    int gw = 0, gh = 0;
    std::size_t ncell = 0;
    bool ok = false;

    own_ground_view(world& w_, entity_id body) : w(w_)
    {
        const auto bit = w.bodies.find(body);
        if (bit == w.bodies.end())
            return;
        gw = bit->second.grid_width;
        gh = bit->second.grid_height;
        if (gw <= 0 || gh <= 0)
            return;
        grid  = body_tile_grid(w_, body);
        ncell = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
        ok    = grid.size() >= ncell;
    }
    int cell_of(entity_id t) const
    {
        const auto it = w.tiles.find(t);
        return it == w.tiles.end() ? -1 : it->second.grid_y * gw + it->second.grid_x;
    }
    // The four cardinal neighbours of @p c in the LP walk's order (N, E, S, W), columns
    // wrapping; -1 off the grid.
    void neighbours(int c, int out[4]) const
    {
        const int x = c % gw, y = c / gw;
        out[0] = y > 0 ? (y - 1) * gw + x : -1;
        out[1] = y * gw + (x + 1) % gw;
        out[2] = y + 1 < gh ? (y + 1) * gw + x : -1;
        out[3] = y * gw + (x + gw - 1) % gw;
    }
    // The four above, then the row's two ROAD DIAGONALS (BL-1862): the steps a walk
    // ALONG roads takes, since every side may carry one. -1 off the grid.
    void road_neighbours(int c, int out[6]) const
    {
        neighbours(c, out);
        const int x = c % gw, y = c / gw;
        const int dx = road_diagonal_dc(y);
        for (int k = 0; k < 2; ++k)
        {
            const int yy = y + road_diagonal_dr(k);
            out[4 + k] = (yy < 0 || yy >= gh) ? -1 : yy * gw + ((x + dx) % gw + gw) % gw;
        }
    }
    const tile_component* at(int c) const
    {
        if (c < 0 || static_cast<std::size_t>(c) >= ncell) return nullptr;
        const entity_id t = grid[static_cast<std::size_t>(c)];
        if (t == null_entity) return nullptr;
        const auto it = w.tiles.find(t);
        return it != w.tiles.end() ? &it->second : nullptr;
    }
    bool own_dry(int c, entity_id nation) const
    {
        const tile_component* tc = at(c);
        return tc != nullptr && !is_water(tc->substrate)
            && nation_of(w, grid[static_cast<std::size_t>(c)]) == nation;
    }
    bool wet(int c) const
    {
        const tile_component* tc = at(c);
        return tc != nullptr && is_water(tc->substrate);
    }
    bool bridgeable(int c) const // shore water a bridge may span
    {
        const tile_component* tc = at(c);
        return tc != nullptr && is_water(tc->substrate) && !is_open_ocean(tc->substrate);
    }

    /// Grow @p h from @p q along roaded edges onto @p nation's own land or water.
    void grow(entity_id nation, std::set<int>& h, std::vector<int> q) const
    {
        for (std::size_t head = 0; head < q.size(); ++head)
        {
            const int c = q[head];
            const tile_component& tc = w.tiles.at(grid[static_cast<std::size_t>(c)]);
            int nb[6];
            road_neighbours(c, nb);
            for (const int v : nb)
            {
                if (v < 0 || h.count(v) != 0 || !(own_dry(v, nation) || wet(v))) continue;
                const int side = road_side_between(w, grid[static_cast<std::size_t>(c)],
                                                   grid[static_cast<std::size_t>(v)]);
                if (side < 0 || road_tier_on_side(tc, side) == 0) continue;
                h.insert(v);
                q.push_back(v);
            }
        }
    }

    /// The least-weight route from @p from to any LAND cell of @p h, over @p nation's own
    /// dry cells and bridge runs of at most kMaxCrossingTiles shore water; foreign ground
    /// and open ocean never. Returned @p h-end first, empty when there is none. States are
    /// (cell, water run 0..kMaxCrossingTiles); a (cost, state) frontier: deterministic.
    std::vector<int> route_to(entity_id nation, int from, const std::set<int>& h,
                              std::vector<std::int64_t>& jdist,
                              std::vector<std::int32_t>& jparent) const
    {
        constexpr int kRuns = kMaxCrossingTiles + 1;
        jdist.assign(ncell * kRuns, kNoCost);
        jparent.assign(ncell * kRuns, -1);
        using item = std::pair<std::int64_t, int>;
        std::priority_queue<item, std::vector<item>, std::greater<item>> pq;
        const auto weight = [&](int c) {
            return market_cell_weight(w.tiles.at(grid[static_cast<std::size_t>(c)]));
        };
        const int s0 = from * kRuns;
        jdist[static_cast<std::size_t>(s0)] = 0;
        pq.push({ 0, s0 });
        int reached = -1;
        while (!pq.empty())
        {
            const auto [d, s] = pq.top();
            pq.pop();
            if (d != jdist[static_cast<std::size_t>(s)]) continue; // stale
            const int c = s / kRuns, run = s % kRuns;
            if (run == 0 && h.count(c) != 0) { reached = s; break; } // home LAND
            int nb[4];
            neighbours(c, nb);
            for (const int v : nb)
            {
                int nrun = 0;
                if (bridgeable(v))
                {
                    nrun = run + 1;
                    if (nrun > kMaxCrossingTiles) continue; // past the bridge cap
                }
                else if (!own_dry(v, nation))
                    continue; // foreign ground, or open ocean
                const int ns = v * kRuns + nrun;
                const std::int64_t nd = d + weight(c) + weight(v);
                std::int64_t& cur = jdist[static_cast<std::size_t>(ns)];
                if (cur == kNoCost || nd < cur)
                {
                    cur = nd;
                    jparent[static_cast<std::size_t>(ns)] = s;
                    pq.push({ nd, ns });
                }
            }
        }
        std::vector<int> route;
        if (reached < 0) return route;
        for (int s = reached; s >= 0; s = jparent[static_cast<std::size_t>(s)])
            route.push_back(s / kRuns);
        return route;
    }
};

/// Lay a Track along every unroaded crossing of @p route; the crossings laid.
int lay_route_track(world& w, const own_ground_view& v, const std::vector<int>& route)
{
    int laid = 0;
    for (std::size_t k = 0; k + 1 < route.size(); ++k)
    {
        const entity_id ta = v.grid[static_cast<std::size_t>(route[k])];
        const entity_id tb = v.grid[static_cast<std::size_t>(route[k + 1])];
        const int side = road_side_between(w, ta, tb);
        if (side < 0) continue;
        if (road_tier_on_side(w.tiles.at(ta), side) == 0 && lay_road_edge(w, ta, side, kTrack))
            ++laid;
    }
    return laid;
}

} // namespace

site_road_stats lay_site_roads(world& w, entity_id body)
{
    site_road_stats st{};
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return st;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    if (gw <= 0 || gh <= 0)
        return st;

    const auto cell = [&](entity_id t) -> std::pair<int, int> {
        const auto it = w.tiles.find(t);
        return it != w.tiles.end() ? std::make_pair(it->second.grid_x, it->second.grid_y)
                                   : std::make_pair(-1, -1);
    };
    const auto wrapped_d2 = [&](int ax, int ay, int bx, int by) -> long long {
        long long dx = ax - bx;
        if (dx < 0) dx = -dx;
        if (gw - dx < dx) dx = gw - dx; // the shorter way round the cylinder
        const long long dy = ay - by;
        return dx * dx + dy * dy;
    };

    // The sites: every building's tile on this body, deduplicated, in raster order. A
    // tile is read once however many buildings stand on it -- the rule is about the
    // ground, so a stack of five costs one crossing.
    struct site { int gy; int gx; entity_id tile; };
    std::vector<site> sites;
    {
        std::vector<entity_id> tiles;
        tiles.reserve(w.buildings.size());
        for (const auto& [bid, bc] : w.buildings)
        {
            (void)bid;
            const auto tit = w.tiles.find(bc.tile);
            if (tit == w.tiles.end() || tit->second.body != body)
                continue;
            tiles.push_back(bc.tile);
        }
        std::sort(tiles.begin(), tiles.end());
        tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
        sites.reserve(tiles.size());
        for (const entity_id t : tiles)
        {
            const auto [gx, gy] = cell(t);
            sites.push_back({ gy, gx, t });
        }
        std::sort(sites.begin(), sites.end(), [](const site& a, const site& b) {
            if (a.gy != b.gy) return a.gy < b.gy;
            if (a.gx != b.gx) return a.gx < b.gx;
            return a.tile < b.tile;
        });
    }
    st.sites = static_cast<int>(sites.size());
    count_road_edges(w, st.edges_before);
    for (int k = 0; k < 3; ++k)
        st.edges_after[k] = st.edges_before[k];
    if (sites.empty())
        return st;

    // The targets: every tile on the body that carries a crossing. Collected once and
    // grown as the pass lays, exactly as the spur pass grows its own set.
    struct target { entity_id tile; int gx; int gy; };
    std::vector<target> targets;
    std::set<entity_id> have_target;
    const auto add_target = [&](entity_id t) {
        if (t == null_entity || !have_target.insert(t).second)
            return;
        const auto [gx, gy] = cell(t);
        if (gx >= 0) targets.push_back({ t, gx, gy });
    };
    {
        std::vector<entity_id> roaded;
        for (const auto& [tid, tc] : w.tiles)
            if (tc.body == body && tile_has_road(tc))
                roaded.push_back(tid);
        std::sort(roaded.begin(), roaded.end()); // order-independent of the tile map
        for (const entity_id t : roaded)
            add_target(t);
    }

    // THE NETWORK IS THE ROADS AND THE RAIL (Ben, 2026-10-24; LOGISTICS.md § Logistic
    // Points). A hub's points travel only along a roaded edge, and the LP seeding lays its
    // chain of hubs outward from the CAPITAL on the nation's own ground. So a site carrying
    // a road is not yet served: the road must belong to its nation's network -- the road
    // component holding its capital ("home"), over the nation's own land and the bridges
    // a roaded edge carries onto water (a bridge is a road, Ben 2026-10-17). A site off it
    // is joined by an own-ground Track: a Dijkstra over the nation's own dry cells (the
    // market pass's cell weight, so a route reuses the roads that already shorten it) to
    // the nearest LAND cell of home. Foreign ground never: the join builds only on the
    // nation's own tiles (NATIONS.md § Own ground). Water only as a BRIDGE (BL-1310: a
    // nation is one territory by land or a short strait; LOGISTICS.md § 4): a run of at
    // most kMaxCrossingTiles shore-water cells, never open ocean, landing on the nation's
    // own land -- the bridge cap every road writer honours, which is the tighter of the two
    // strait limits (`strait_tiles` is 3, the cap 2; the cap is Ben's ruling on what a
    // bridge may span, so a strait wider than it stays unbridged). A site with no such
    // route is counted `sites_cut_off` and falls through to the nearest-road rule below,
    // so the building still has its road; the seeding bridges it by sea.
    // Deterministic: raster cells, a (cost, state) frontier, nations in a std::map.
    const own_ground_view view(w, body); // the grid is a copy: caches move below
    const std::vector<entity_id>& grid = view.grid;
    const bool grid_ok = view.ok;
    const auto cell_index = [&](entity_id t) -> int {
        const auto [gx, gy] = cell(t);
        return gx < 0 ? -1 : gy * gw + gx;
    };
    const auto own_dry = [&](int c, entity_id nation) -> bool { return view.own_dry(c, nation); };
    std::map<entity_id, std::set<int>> home; // nation -> cells of its capital's network
    // Grow @p nation's home from @p seeds along roaded edges onto its own land or water.
    const auto grow_home = [&](entity_id nation, std::vector<int> q) {
        view.grow(nation, home[nation], std::move(q));
    };
    // @p nation's home, built on first ask; null when it has no capital on this body.
    const auto home_of = [&](entity_id nation) -> const std::set<int>* {
        if (!grid_ok || nation == null_entity) return nullptr;
        if (const auto it = home.find(nation); it != home.end())
            return it->second.empty() ? nullptr : &it->second;
        const auto nit = w.nations.find(nation);
        const entity_id cap = nit != w.nations.end() ? nit->second.capital_tile : null_entity;
        const int cc = cap != null_entity ? cell_index(cap) : -1;
        if (cc < 0 || w.tiles.at(cap).body != body || !own_dry(cc, nation))
        {
            home[nation]; // empty: no capital here, the nearest-road rule alone applies
            return nullptr;
        }
        home[nation].insert(cc);
        grow_home(nation, {cc});
        return &home[nation];
    };
    // The own-ground join from @p from to @p nation's home: true if a route was found and
    // laid. States are (cell, water run 0..kMaxCrossingTiles), as the market walk's.
    std::vector<std::int64_t> jdist;
    std::vector<std::int32_t> jparent;
    const auto join_home = [&](entity_id nation, int from) -> bool {
        const std::set<int>* h = home_of(nation);
        if (h == nullptr || !own_dry(from, nation)) return false;
        if (h->count(from) != 0) return true;
        const std::vector<int> route = view.route_to(nation, from, *h, jdist, jparent);
        if (route.empty()) return false; // home -> site, land at both ends
        st.crossings_laid += lay_route_track(w, view, route);
        for (const int c : route)
            add_target(grid[static_cast<std::size_t>(c)]);
        // The route and every fragment it touched are home now.
        std::set<int>& hm = home[nation];
        std::vector<int> fresh;
        for (const int c : route)
            if (hm.insert(c).second) fresh.push_back(c);
        grow_home(nation, std::move(fresh));
        return true;
    };

    road_snapper           snapper(w, body); // BL-1252: no parallel roads, here too
    std::vector<entity_id> stamped;
    for (const site& s : sites)
    {
        const auto tit = w.tiles.find(s.tile);
        if (tit == w.tiles.end())
            continue;
        const bool had_road = tile_has_road(tit->second);
        const entity_id site_nation = nation_of(w, s.tile);
        const int site_cell = cell_index(s.tile);
        if (const std::set<int>* h = home_of(site_nation);
            h != nullptr && own_dry(site_cell, site_nation) && h->count(site_cell) == 0)
        {
            if (!had_road) ++st.sites_roadless;
            if (join_home(site_nation, site_cell))
            {
                ++(had_road ? st.sites_rejoined : st.sites_joined);
                continue;
            }
            ++st.sites_cut_off;
            if (had_road)
                continue; // roaded, on ground its capital cannot reach by land
            --st.sites_roadless; // counted again by the nearest-road rule below
        }
        if (tile_has_road(tit->second))
            continue; // already served -- by the lattice, or by an earlier site's track
        ++st.sites_roadless;
        // The kSiteRoadCandidates nearest roaded tiles by (distance^2, tile id). No
        // distance cap: there are orders of magnitude fewer sites than villages, and a
        // site generation chose to stamp must end up roaded wherever it stands.
        struct cand { long long d2; entity_id tile; };
        std::array<cand, kSiteRoadCandidates> best;
        best.fill({ std::numeric_limits<long long>::max(), null_entity });
        for (const target& t : targets)
        {
            if (t.tile == s.tile)
                continue;
            cand c{ wrapped_d2(s.gx, s.gy, t.gx, t.gy), t.tile };
            for (int k = 0; k < kSiteRoadCandidates; ++k)
                if (best[k].tile == null_entity || c.d2 < best[k].d2
                    || (c.d2 == best[k].d2 && c.tile < best[k].tile))
                    std::swap(c, best[k]);
        }
        bool laid = false;
        for (int k = 0; k < kSiteRoadCandidates && !laid; ++k)
        {
            if (best[k].tile == null_entity)
                break;
            stamped.clear();
            if (!stamp_edge(w, body, s.tile, best[k].tile, kTrack, &stamped,
                            &st.long_crossing, &snapper, &st.half_crossings_refused))
                continue; // unreachable, or an open-sea route: try the next-nearest
            for (const entity_id t : stamped)
                add_target(t);
            st.crossings_laid += static_cast<int>(stamped.size() > 0 ? stamped.size() - 1 : 0);
            laid = true;
        }
        ++(laid ? st.sites_joined : st.sites_failed);
        if (laid)
            add_target(s.tile);
    }
    st.walks = static_cast<long long>(w.logistics_flood_fields.size());
    count_road_edges(w, st.edges_after);
    if (st.sites_joined > 0 || st.sites_rejoined > 0)
        invalidate_logistics_caches(w); // road_level moved: generate_roads' own contract
    return st;
}


site_road_stats lay_site_roads_every_body(world& w)
{
    std::vector<entity_id> bodies;
    for (const auto& [bid, bc] : w.bodies)
    {
        (void)bc;
        bodies.push_back(bid);
    }
    std::sort(bodies.begin(), bodies.end()); // deterministic: bodies is unordered
    site_road_stats out{};
    for (const entity_id b : bodies)
    {
        const site_road_stats s = lay_site_roads(w, b);
        out.sites          += s.sites;
        out.sites_roadless += s.sites_roadless;
        out.sites_joined   += s.sites_joined;
        out.sites_failed   += s.sites_failed;
        out.crossings_laid += s.crossings_laid;
        out.long_crossing  += s.long_crossing;
        out.half_crossings_refused += s.half_crossings_refused;
        out.sites_rejoined += s.sites_rejoined;
        out.sites_cut_off  += s.sites_cut_off;
        out.walks           = s.walks;
        for (int k = 0; k < 3; ++k)
        {
            out.edges_before[k] += s.edges_before[k];
            out.edges_after[k]  += s.edges_after[k];
        }
    }
    return out;
}

bool lay_own_ground_join(world& w, entity_id nation, entity_id from, entity_id anchor,
                         int* crossings_laid)
{
    const auto fit = w.tiles.find(from);
    const auto ait = w.tiles.find(anchor);
    if (nation == null_entity || fit == w.tiles.end() || ait == w.tiles.end()
        || fit->second.body != ait->second.body)
        return false;
    const own_ground_view view(w, fit->second.body);
    if (!view.ok)
        return false;
    const int fc = view.cell_of(from), ac = view.cell_of(anchor);
    if (fc < 0 || ac < 0 || !view.own_dry(fc, nation) || !view.own_dry(ac, nation))
        return false;
    // The network on the anchor's ground: the anchor and every cell its roads reach over
    // the nation's own land and the bridges onto water (a bridge is a road).
    std::set<int> h{ac};
    view.grow(nation, h, {ac});
    if (h.count(fc) != 0)
        return true; // already on it
    std::vector<std::int64_t> jdist;
    std::vector<std::int32_t> jparent;
    const std::vector<int> route = view.route_to(nation, fc, h, jdist, jparent);
    if (route.empty())
        return false;
    const int laid = lay_route_track(w, view, route);
    if (crossings_laid != nullptr)
        *crossings_laid += laid;
    if (laid > 0)
        invalidate_logistics_caches(w); // road_level moved: generate_roads' own contract
    return true;
}

// ---------------------------------------------------------------------------
// Sea lanes, stamped from the lane record (BL-1098)
// ---------------------------------------------------------------------------

int sea_lane_port(const std::vector<std::uint8_t>& sea, int gw, int gh, int col, int row, int radius)
{
    // BL-1152: the walker and the port rule live in ocean_currents.cpp now, where
    // the Era -1 sim's fleets read them too -- one walker, byte for byte.
    return nearest_sea_tile(sea, gw, gh, col, row, radius);
}

std::vector<int> sea_lane_walk(const std::vector<std::uint8_t>& sea, int gw, int gh,
                               const ocean_current_field* currents, int weight_q,
                               int from, int to)
{
    return sea_walk(sea, gw, gh, currents, weight_q, from, to);
}

namespace {

/// The sim's own region measure, restated on the flattened node: `region_distance`
/// (history_sim.cpp) -- Chebyshev between the two seats, columns wrapping because the
/// map is a cylinder, rows not. Restated rather than called because the stamp holds
/// `history_road_node`s, not `region`s; sea_lane_stamp_harness binds the pick against
/// `region_distance` itself.
int sea_lane_seat_distance(const history_road_node& a, const history_road_node& b, int gw)
{
    int dc = a.col - b.col;
    if (dc < 0) dc = -dc;
    if (gw > 0 && dc > gw / 2) dc = gw - dc;
    int dr = a.row - b.row;
    if (dr < 0) dr = -dr;
    return dc > dr ? dc : dr;
}

} // namespace

void stamp_sea_lanes(world& w, entity_id body,
                     const std::vector<history_road_node>& nodes,
                     const std::vector<sea_leg>&           legs,
                     const std::vector<int>&               region_realm,
                     int lane_tier_uses, int current_weight_q, int rotation_sense,
                     sea_lane_stats* stats, sea_lane_trace* trace, int reuse_cost_q)
{
    sea_lane_stats st{};
    if (legs.empty() || nodes.empty())
        return; // no span ran: the whole call is a no-op
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    if (gw <= 0 || gh <= 0)
        return;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    if (static_cast<int>(grid.size()) < gw * gh)
        return;

    // The body's substrate raster, the one input the sea mask and the current field
    // both read -- the same ground the spans built their field from.
    std::vector<terrain_substrate> substrate(static_cast<std::size_t>(gw) * gh, terrain_substrate::sedimentary);
    std::vector<std::uint8_t>      sea(static_cast<std::size_t>(gw) * gh, 0);
    for (int i = 0; i < gw * gh; ++i)
    {
        const auto it = w.tiles.find(grid[static_cast<std::size_t>(i)]);
        if (it == w.tiles.end())
            continue;
        substrate[static_cast<std::size_t>(i)] = it->second.substrate;
        sea[static_cast<std::size_t>(i)] = is_sea(it->second.substrate) ? 1 : 0;
    }
    const ocean_current_field currents =
        (ocean_current_weight_valid(current_weight_q) && current_weight_q > 0)
            ? build_ocean_currents(substrate, gw, gh, rotation_sense)
            : ocean_current_field{};

    // The earned lanes: at the tier, two distinct ends, both seats on the body.
    // `legs` arrives sorted by (a, b).
    std::vector<const sea_leg*> earned;
    for (const sea_leg& l : legs)
    {
        if (l.uses < lane_tier_uses || l.a == l.b)
            continue;
        if (l.a >= nodes.size() || l.b >= nodes.size())
            continue;
        const history_road_node& na = nodes[l.a];
        const history_road_node& nb = nodes[l.b];
        if (na.col < 0 || na.row < 0 || na.col >= gw || na.row >= gh
         || nb.col < 0 || nb.row < 0 || nb.col >= gw || nb.row >= gh)
            continue;
        earned.push_back(&l);
    }
    st.earned = static_cast<int>(earned.size());

    // A REALM'S PORT IS ITS NEAREST COASTAL REGION'S SEAT (BL-1153; LOGISTICS.md
    // § 4b, NR-955 B). Each region's own port is looked up once and kept; each
    // realm's regions are listed once, ascending, so the nearest coastal one is a
    // walk over a vector in index order and a tie falls to the lower region by
    // construction. Lookups are lazy: only a realm with an inland lane end is
    // ever searched.
    //
    // `region_realm` is parallel to `nodes` by contract, and the caller is where a
    // mis-sized table is caught and raised (hard_coded_world.cpp, the lane site). A
    // region the table does not reach is read as NO REALM HANDED -- its own reason,
    // never an unheld seat -- so a short table can neither index out of bounds nor
    // hide as a fact of the history.
    const std::size_t region_count = nodes.size();
    constexpr int kNoRealmHanded = -2;
    const auto realm_of = [&](int ri) -> int {
        return static_cast<std::size_t>(ri) < region_realm.size()
                   ? region_realm[static_cast<std::size_t>(ri)] : kNoRealmHanded;
    };
    std::vector<int> own_port(region_count, -2); // -2: not looked up yet
    const auto port_of = [&](int ri) -> int {
        int& p = own_port[static_cast<std::size_t>(ri)];
        if (p == -2)
        {
            const history_road_node& n = nodes[static_cast<std::size_t>(ri)];
            p = sea_lane_port(sea, gw, gh, n.col, n.row, kSeaLanePortRadius);
        }
        return p;
    };
    std::map<int, std::vector<int>> realm_regions; // realm -> its regions, ascending
    for (std::size_t ri = 0; ri < region_count; ++ri)
        if (realm_of(static_cast<int>(ri)) >= 0)
            realm_regions[realm_of(static_cast<int>(ri))].push_back(static_cast<int>(ri));

    // Where one lane end's port comes from: the region whose seat it is taken at
    // (the end itself, or its realm's nearest coastal region), or a reason there is
    // none. Memoised per region -- a seat that ends several lanes resolves once.
    enum class end_fail : std::uint8_t { none, no_realms, unheld, no_coast };
    struct end_pick { int seat = -1; int port = -1; end_fail fail = end_fail::none; };
    std::map<int, end_pick> picked;
    const auto pick_end = [&](int ri) -> end_pick {
        const auto hit = picked.find(ri);
        if (hit != picked.end())
            return hit->second;
        end_pick e;
        const int realm = realm_of(ri);
        if (port_of(ri) >= 0)
        {
            e.seat = ri;
            e.port = port_of(ri);
        }
        else if (realm == kNoRealmHanded)
            e.fail = end_fail::no_realms;
        else if (realm < 0)
            e.fail = end_fail::unheld;
        else
        {
            const history_road_node& from = nodes[static_cast<std::size_t>(ri)];
            // `ri` is held (realm >= 0), so its realm is listed: it lists `ri` itself.
            const std::vector<int>& mine = realm_regions.find(realm)->second;
            int best_d = std::numeric_limits<int>::max();
            for (const int rj : mine)
            {
                if (port_of(rj) < 0)
                    continue; // inland too
                const int d = sea_lane_seat_distance(from, nodes[static_cast<std::size_t>(rj)], gw);
                if (d < best_d) // strict: ascending walk, so a tie keeps the lower region
                {
                    best_d = d;
                    e.seat = rj;
                }
            }
            if (e.seat < 0)
                e.fail = end_fail::no_coast;
            else
                e.port = port_of(e.seat);
        }
        picked.emplace(ri, e);
        return e;
    };

    // PASS 1 -- every earned leg's two ports, and the legs that reach the walk.
    // A leg with an end that has no port is counted by the reason (a missing realm
    // table outranks an unheld seat, which outranks a coastless realm, so the split
    // never depends on which end is read first). A leg whose TWO ENDS LAND ON ONE
    // PORT TILE lays nothing, as the § 4a road stamp skips a corridor whose two
    // ends are one tile: there is no water between them to lay a lane on.
    struct leg_ends { const sea_leg* leg; end_pick a, b; };
    std::vector<leg_ends> walkable;
    walkable.reserve(earned.size());
    for (const sea_leg* lp : earned)
    {
        const end_pick ea = pick_end(lp->a);
        const end_pick eb = pick_end(lp->b);
        if (ea.fail != end_fail::none || eb.fail != end_fail::none)
        {
            ++st.no_port;
            if (ea.fail == end_fail::no_realms || eb.fail == end_fail::no_realms)
                ++st.no_port_no_realms;
            else if (ea.fail == end_fail::unheld || eb.fail == end_fail::unheld)
                ++st.no_port_unheld;
            else
                ++st.no_port_no_coast;
            continue;
        }
        if (ea.port == eb.port)
        {
            ++st.same_port;
            continue;
        }
        if (ea.seat != lp->a) ++st.moved_ends;
        if (eb.seat != lp->b) ++st.moved_ends;
        walkable.push_back(leg_ends{ lp, ea, eb });
    }

    // THE BUSIER END IS THE PORT THE LANE LANDS ON, counted AFTER the moves: the
    // record carries no direction, so a lane is walked toward the port tile more
    // walkable lanes touch -- the § 4a road stamp's rule, which keys its degree by
    // the tile a road lands on, not by the region that recorded it. Keyed by the
    // port TILE rather than the picked seat, because two seats may share one port
    // and a direction read off seats could then walk one port pair both ways (two
    // different paths with the current on: a braid). A TIE WALKS FROM THE LOWER
    // RASTER INDEX, so the direction is a pure function of the port pair and the
    // degree table, and one port pair is never walked both ways.
    std::map<int, int> degree; // port tile -> walkable lanes landing on it
    for (const leg_ends& le : walkable)
    {
        ++degree[le.a.port];
        ++degree[le.b.port];
    }

    // BUSIEST FIRST (kSeaLaneReuseCostQ): the lane with the most uses lays its
    // water first and later lanes reuse it; ties by the leg's (a, b), the record's
    // own order, so the order is total whatever order the record arrives in.
    std::sort(walkable.begin(), walkable.end(), [](const leg_ends& x, const leg_ends& y) {
        if (x.leg->uses != y.leg->uses) return x.leg->uses > y.leg->uses;
        if (x.leg->a != y.leg->a) return x.leg->a < y.leg->a;
        return x.leg->b < y.leg->b;
    });

    // The water lanes already lie on, as the walk reads it: whatever the tiles carry
    // on entry, then every lane this call lays, as it lays it.
    std::vector<std::uint8_t> laned(static_cast<std::size_t>(gw) * gh, 0);
    for (int i = 0; i < gw * gh; ++i)
    {
        const auto it = w.tiles.find(grid[static_cast<std::size_t>(i)]);
        if (it != w.tiles.end() && it->second.lane_level > 0 && sea[static_cast<std::size_t>(i)])
            laned[static_cast<std::size_t>(i)] = 1;
    }

    // PASS 2 -- walk and stamp. A directed port pair walked once is not walked
    // again: its lane is already laid, and a second leg between the same ports
    // would ride it end to end.
    std::map<std::pair<int, int>, std::vector<int>> walked;
    for (const leg_ends& le : walkable)
    {
        const sea_leg& l = *le.leg;
        const int da = degree[le.a.port];
        const int db = degree[le.b.port];
        const bool from_a = (da != db) ? (da < db) : (le.a.port < le.b.port);
        const end_pick& ef = from_a ? le.a : le.b;
        const end_pick& et = from_a ? le.b : le.a;
        const int from_port = ef.port;
        const int to_port   = et.port;
        const std::pair<int, int> key{ from_port, to_port };
        auto wit = walked.find(key);
        if (wit == walked.end())
            wit = walked.emplace(key, sea_walk_laned(sea, gw, gh, currents.empty() ? nullptr : &currents,
                                                     current_weight_q, &laned, reuse_cost_q,
                                                     from_port, to_port)).first;
        const std::vector<int>& path = wit->second;
        if (path.empty())
        {
            ++st.unreachable;
            continue;
        }
        for (const int idx : path)
        {
            const auto it = w.tiles.find(grid[static_cast<std::size_t>(idx)]);
            if (it == w.tiles.end() || !is_sea(it->second.substrate))
                continue; // the walk is water-only; belt and braces
            it->second.lane_level = std::max<std::uint8_t>(it->second.lane_level, 1);
            laned[static_cast<std::size_t>(idx)] = 1;
        }
        ++st.laid;
        st.path_tiles += static_cast<long long>(path.size());
        // PORTS IN HISTORY (Ben, 2026-10-26): where the lane lands, and the seat it was
        // taken from - the fold stands the port there (`place_colonial_ports`).
        {
            const auto seat_tile = [&](int seat) -> entity_id {
                if (seat < 0 || static_cast<std::size_t>(seat) >= nodes.size())
                    return null_entity;
                const history_road_node& n = nodes[static_cast<std::size_t>(seat)];
                if (n.col < 0 || n.row < 0 || n.col >= gw || n.row >= gh)
                    return null_entity;
                return grid[static_cast<std::size_t>(n.row * gw + n.col)];
            };
            w.gen_sea_lane_landings.emplace_back(grid[static_cast<std::size_t>(path.front())], seat_tile(ef.seat));
            w.gen_sea_lane_landings.emplace_back(grid[static_cast<std::size_t>(path.back())], seat_tile(et.seat));
        }
        if (trace != nullptr)
        {
            sea_lane_trace::lane tl;
            tl.a = l.a;
            tl.b = l.b;
            tl.uses = l.uses;
            tl.from_port = from_port;
            tl.to_port = to_port;
            tl.from_seat = ef.seat;
            tl.to_seat = et.seat;
            tl.path = path;
            trace->lanes.push_back(std::move(tl));
        }
    }
    for (int i = 0; i < gw * gh; ++i)
    {
        const auto it = w.tiles.find(grid[static_cast<std::size_t>(i)]);
        if (it != w.tiles.end() && it->second.lane_level > 0)
            ++st.lane_tiles;
    }
    if (stats != nullptr)
        *stats = st;

    // lane_level moved traversal cost on the water: every cache keyed on it is stale.
    if (st.laid > 0)
        invalidate_logistics_caches(w);
}

// ---------------------------------------------------------------------------
// Every port lays lanes (Ben, 2026-10-25; LOGISTICS.md § 4b) -- see the header
// ---------------------------------------------------------------------------

namespace {

bool port_lane_standing(const building_component& b)
{
    return b.type == building_type::port && b.ticks_remaining <= 0 && !b.decommissioned;
}

/// One body's water as the lane walk reads it, built once per call. TWO WATERS: the
/// sea (ocean and coast) and the lakes, each walked on its own mask, so a lane never
/// passes from one into the other where a lake happens to touch the shore.
struct port_lane_body
{
    bool                      ok = false;
    int                       gw = 0, gh = 0;
    std::vector<std::uint8_t> sea;
    std::vector<std::uint8_t> lake;  ///< Ben, 2026-10-25 (NR-1061): ports lay lanes over lakes
    std::vector<std::uint8_t> laned; ///< any water already carrying a lane
    ocean_current_field       currents;
};

port_lane_body read_port_lane_body(world& w, entity_id body)
{
    port_lane_body pb;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return pb;
    pb.gw = bit->second.grid_width;
    pb.gh = bit->second.grid_height;
    if (pb.gw <= 0 || pb.gh <= 0)
        return pb;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const int n = pb.gw * pb.gh;
    if (static_cast<int>(grid.size()) < n)
        return pb;
    std::vector<terrain_substrate> substrate(static_cast<std::size_t>(n), terrain_substrate::sedimentary);
    pb.sea.assign(static_cast<std::size_t>(n), 0);
    pb.lake.assign(static_cast<std::size_t>(n), 0);
    pb.laned.assign(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i)
    {
        const auto it = w.tiles.find(grid[static_cast<std::size_t>(i)]);
        if (it == w.tiles.end())
            continue;
        substrate[static_cast<std::size_t>(i)] = it->second.substrate;
        const bool s = is_sea(it->second.substrate);
        const bool l = it->second.substrate == terrain_substrate::lake;
        pb.sea[static_cast<std::size_t>(i)]   = s ? 1 : 0;
        pb.lake[static_cast<std::size_t>(i)]  = l ? 1 : 0;
        pb.laned[static_cast<std::size_t>(i)] = ((s || l) && it->second.lane_level > 0) ? 1 : 0;
    }
    if (ocean_current_weight_valid(kPortLaneCurrentWeightQ) && kPortLaneCurrentWeightQ > 0)
        pb.currents = build_ocean_currents(substrate, pb.gw, pb.gh, kPortLaneRotationSense);
    pb.ok = true;
    return pb;
}

/// A port's mouths on one water (@p water: the sea mask or the lake mask): the tiles of
/// it on the port's six hex sides, raster indices ascending -- where a lane may start or end.
std::vector<int> port_lane_mouths(const world& w, const port_lane_body& pb,
                                  const std::vector<std::uint8_t>& water, entity_id tile)
{
    std::vector<int> out;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return out;
    for (int side = 0; side < 6; ++side)
    {
        const hex_neighbors::coord nb = hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, side);
        if (nb.gy < 0 || nb.gy >= pb.gh)
            continue;
        const int idx = nb.gy * pb.gw + ((nb.gx % pb.gw) + pb.gw) % pb.gw;
        if (water[static_cast<std::size_t>(idx)])
            out.push_back(idx);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// The standing ports on @p body, ascending building id, with their tiles.
std::vector<std::pair<entity_id, entity_id>> standing_ports(const world& w, entity_id body)
{
    std::vector<std::pair<entity_id, entity_id>> out;
    for (const auto& [bid, b] : w.buildings)
    {
        if (!port_lane_standing(b))
            continue;
        const auto tit = w.tiles.find(b.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            out.push_back({bid, b.tile});
    }
    std::sort(out.begin(), out.end());
    return out;
}

/// Lay the lane from port @p lo (its tile) to port @p hi: the lane walk from any of
/// lo's mouths to the first of hi's it reaches, entering laned water at the reuse
/// discount, then stamped. Writes the tiles and @p pb.laned; counts into @p st.
/// THE SEA FIRST, THEN A LAKE (Ben, 2026-10-25, NR-1061: "ports on a lake lay lanes over
/// the lake to other ports within 50"): a pair the sea joins is laned on the sea, with
/// the current; a pair the sea does not join but a lake both touch is laned over the
/// lake, as still water (a lake has no ocean current). Each walk stays on its own water.
void lay_one_port_lane(world& w, entity_id body, port_lane_body& pb, entity_id lo_tile,
                       entity_id hi_tile, port_lane_stats& st, port_lane_trace* trace,
                       entity_id lo, entity_id hi)
{
    std::vector<int> path;
    {
        const std::vector<int> from = port_lane_mouths(w, pb, pb.sea, lo_tile);
        const std::vector<int> to   = port_lane_mouths(w, pb, pb.sea, hi_tile);
        if (!from.empty() && !to.empty())
            path = sea_walk_laned_between(pb.sea, pb.gw, pb.gh, pb.currents.empty() ? nullptr : &pb.currents,
                                          kPortLaneCurrentWeightQ, &pb.laned, kSeaLaneReuseCostQ, from, to);
    }
    if (path.empty())
    {
        const std::vector<int> from = port_lane_mouths(w, pb, pb.lake, lo_tile);
        const std::vector<int> to   = port_lane_mouths(w, pb, pb.lake, hi_tile);
        if (!from.empty() && !to.empty())
        {
            path = sea_walk_laned_between(pb.lake, pb.gw, pb.gh, nullptr, 0, &pb.laned, kSeaLaneReuseCostQ,
                                          from, to);
            if (!path.empty())
                ++st.lake_laid;
        }
    }
    if (path.empty())
    {
        ++st.unreachable;
        return;
    }
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    for (const int idx : path)
    {
        const auto it = w.tiles.find(grid[static_cast<std::size_t>(idx)]);
        if (it == w.tiles.end() || !is_water(it->second.substrate))
            continue; // the walk is water-only; belt and braces
        if (it->second.lane_level == 0)
            ++st.tiles_added;
        it->second.lane_level = std::max<std::uint8_t>(it->second.lane_level, 1);
        pb.laned[static_cast<std::size_t>(idx)] = 1;
    }
    ++st.laid;
    st.path_tiles += static_cast<long long>(path.size());
    if (trace != nullptr)
        trace->lanes.push_back({lo, hi, path});
}

/// Every other standing port within the lane limit of @p tile, by the port reach's
/// own water measure (`lp_sea_walk`, bounded at the limit).
std::unordered_map<entity_id, float> port_lane_measure(world& w, entity_id body, entity_id tile)
{
    return lp_sea_walk(w, body, {tile}, port_lane_limit());
}

bool within_port_lane_limit(const std::unordered_map<entity_id, float>& f, entity_id tile)
{
    const auto it = f.find(tile);
    return it != f.end() && it->second > 0.0f && it->second <= port_lane_limit() + lp_full_eps;
}

} // namespace

float port_lane_limit()
{
    return lp_full_reach[static_cast<std::size_t>(lp_network::sea)];
}

port_lane_stats lay_port_lanes(world& w, entity_id port, port_lane_trace* trace)
{
    port_lane_stats st;
    const auto pit = w.buildings.find(port);
    if (pit == w.buildings.end() || !port_lane_standing(pit->second))
        return st;
    const entity_id tile = pit->second.tile;
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return st;
    const entity_id body = tit->second.body;
    port_lane_body pb = read_port_lane_body(w, body);
    if (!pb.ok)
        return st;
    st.ports = 1;
    const auto f = port_lane_measure(w, body, tile);
    // Ascending id of the other port; each pair walked from its LOWER id.
    for (const auto& [other, otile] : standing_ports(w, body))
    {
        if (other == port || !within_port_lane_limit(f, otile))
            continue;
        ++st.pairs;
        const bool port_lo = port < other;
        lay_one_port_lane(w, body, pb, port_lo ? tile : otile, port_lo ? otile : tile, st, trace,
                          port_lo ? port : other, port_lo ? other : port);
    }
    if (st.tiles_added > 0)
        invalidate_logistics_caches(w); // lane_level moved traversal cost on the water
    return st;
}

port_lane_stats lay_all_port_lanes(world& w, port_lane_trace* trace)
{
    port_lane_stats st;
    std::vector<entity_id> bodies;
    for (const auto& [bid, bc] : w.bodies)
    {
        (void)bc;
        bodies.push_back(bid);
    }
    std::sort(bodies.begin(), bodies.end()); // deterministic: bodies is unordered
    for (const entity_id body : bodies)
    {
        const std::vector<std::pair<entity_id, entity_id>> ports = standing_ports(w, body);
        if (ports.size() < 2)
        {
            st.ports += static_cast<int>(ports.size());
            continue;
        }
        port_lane_body pb = read_port_lane_body(w, body);
        if (!pb.ok)
            continue;
        st.ports += static_cast<int>(ports.size());
        // Pairs (lo, hi) in ascending order: lo outer, hi inner, both by building id.
        for (std::size_t i = 0; i < ports.size(); ++i)
        {
            const auto f = port_lane_measure(w, body, ports[i].second);
            for (std::size_t j = i + 1; j < ports.size(); ++j)
            {
                if (!within_port_lane_limit(f, ports[j].second))
                    continue;
                ++st.pairs;
                lay_one_port_lane(w, body, pb, ports[i].second, ports[j].second, st, trace,
                                  ports[i].first, ports[j].first);
            }
        }
    }
    if (st.tiles_added > 0)
        invalidate_logistics_caches(w);
    return st;
}

// ---------------------------------------------------------------------------
// Ports in history (Ben, 2026-10-26; LOGISTICS.md § 4b) -- see the header
// ---------------------------------------------------------------------------
colonial_port_report place_colonial_ports(world& w)
{
    colonial_port_report rep;
    if (w.gen_sea_lane_landings.empty())
        return rep;
    // One seat per end: the record sorted (end, seat), the first seat kept - the lower
    // tile id where several seats land at one end. A null seat sorts first and is
    // passed over when a real one exists.
    std::vector<std::pair<entity_id, entity_id>> rec = w.gen_sea_lane_landings;
    w.gen_sea_lane_landings.clear(); // generation-transient: the fold consumes it
    std::sort(rec.begin(), rec.end());
    std::map<entity_id, entity_id> seat_of; // end sea tile -> seat tile, ascending
    for (const auto& [end, seat] : rec)
    {
        auto it = seat_of.find(end);
        if (it == seat_of.end())
            seat_of.emplace(end, seat);
        else if (it->second == null_entity)
            it->second = seat;
    }

    // The six hex sides of a tile, as tile ids (null off the grid's rows; columns wrap).
    const auto sides = [&](entity_id t, std::array<entity_id, 6>& out) {
        out.fill(null_entity);
        const tile_component& tc = w.tiles.at(t);
        const auto bit = w.bodies.find(tc.body);
        if (bit == w.bodies.end())
            return;
        const int gw = bit->second.grid_width, gh = bit->second.grid_height;
        const std::vector<entity_id>& grid = body_tile_grid(w, tc.body);
        for (int side = 0; side < 6; ++side)
        {
            const hex_neighbors::coord nb = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
            if (nb.gy < 0 || nb.gy >= gh)
                continue;
            const std::size_t ci = static_cast<std::size_t>(nb.gy) * static_cast<std::size_t>(gw)
                                 + static_cast<std::size_t>(((nb.gx % gw) + gw) % gw);
            if (ci < grid.size())
                out[static_cast<std::size_t>(side)] = grid[ci];
        }
    };

    // Every standing port's mouths (mouth tile -> the lowest-id port it serves), and the
    // tiles holding a network source: read once, then kept current as ports stand.
    std::map<entity_id, entity_id> mouth_port;
    std::set<entity_id> source_tiles;
    std::array<entity_id, 6> nb{};
    const auto add_mouths = [&](entity_id port_tile, entity_id port) {
        sides(port_tile, nb);
        for (const entity_id m : nb)
        {
            // SEA mouths only (BL-1420 review): the one water predicate the harbour's
            // service test reads, so a group served here is served by the same measure.
            if (m == null_entity || !is_sea(w.tiles.at(m).substrate))
                continue;
            auto it = mouth_port.find(m);
            if (it == mouth_port.end())
                mouth_port.emplace(m, port);
            else if (port < it->second)
                it->second = port;
        }
    };
    {
        std::vector<entity_id> bids;
        for (const auto& [bid, b] : w.buildings)
        {
            (void)b;
            bids.push_back(bid);
        }
        std::sort(bids.begin(), bids.end());
        for (const entity_id bid : bids)
        {
            const building_component& b = w.buildings.at(bid);
            if (w.tiles.count(b.tile) == 0)
                continue;
            lp_network net;
            if (lp_source_network(b.type, net))
                source_tiles.insert(b.tile);
            if (port_lane_standing(b))
                add_mouths(b.tile, bid);
        }
    }

    // HARBOURS SHARED WITHIN TWO TILES (Ben, 2026-10-26, NR-1081): lane ends within two
    // HEX STEPS OVER THE SEA of each other share one harbour, and groups chain (A-B and
    // B-C make one group). Hex steps because a port's mouths are its six hex sides and
    // its reach is walked on them (`lp_sea_walk`); over the sea because a lane is laid
    // only on the sea, so two ends a headland parts are two harbours. Union-find over the
    // ends in ascending tile id; the group's key is its lowest end.
    std::vector<entity_id> ends;
    for (const auto& [end, seat] : seat_of)
    {
        (void)seat;
        if (w.tiles.count(end) != 0)
            ends.push_back(end);
    }
    rep.ends = static_cast<int>(ends.size());
    std::map<entity_id, std::size_t> end_index;
    for (std::size_t i = 0; i < ends.size(); ++i)
        end_index.emplace(ends[i], i);
    std::vector<std::size_t> parent(ends.size());
    for (std::size_t i = 0; i < parent.size(); ++i)
        parent[i] = i;
    const std::function<std::size_t(std::size_t)> root = [&](std::size_t i) {
        while (parent[i] != i)
        {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    };
    constexpr int k_harbour_share_steps = 2;
    std::array<entity_id, 6> hb{};
    for (std::size_t i = 0; i < ends.size(); ++i)
    {
        // Breadth-first over sea tiles, six hex sides, to depth two.
        std::vector<std::pair<entity_id, int>> q{{ends[i], 0}};
        std::set<entity_id> seen{ends[i]};
        for (std::size_t head = 0; head < q.size(); ++head)
        {
            const auto [t, d] = q[head];
            if (d > 0)
                if (const auto ei = end_index.find(t); ei != end_index.end())
                {
                    const std::size_t a = root(i), b = root(ei->second);
                    if (a != b)
                        parent[std::max(a, b)] = std::min(a, b); // the lower end roots
                }
            if (d >= k_harbour_share_steps)
                continue;
            sides(t, hb);
            for (const entity_id n : hb)
                if (n != null_entity && seen.insert(n).second && is_sea(w.tiles.at(n).substrate))
                    q.push_back({n, d + 1});
        }
    }
    std::map<std::size_t, std::vector<entity_id>> groups; // root -> member ends, ascending
    for (std::size_t i = 0; i < ends.size(); ++i)
        groups[root(i)].push_back(ends[i]);
    rep.groups = static_cast<int>(groups.size());

    // The lane walk's water per body, built once and kept current as extensions land.
    std::map<entity_id, port_lane_body> bodies;
    const auto body_of = [&](entity_id body) -> port_lane_body& {
        auto it = bodies.find(body);
        if (it == bodies.end())
            it = bodies.emplace(body, read_port_lane_body(w, body)).first;
        return it->second;
    };
    bool changed = false;
    // EACH MEMBER LANE REACHES ITS PORT: a member end that is not the port's own mouth is
    // walked on over the sea to the nearest of the port's sea mouths, by the lane walk
    // (four cardinal steps, the current, reuse of laid lanes), and stamped - so the map
    // shows the lane running into the harbour.
    const auto extend_to = [&](const std::vector<entity_id>& members, entity_id port) {
        const entity_id ptile = w.buildings.at(port).tile;
        const tile_component& pc = w.tiles.at(ptile);
        port_lane_body& pb = body_of(pc.body);
        if (!pb.ok)
            return;
        const std::vector<int> to = port_lane_mouths(w, pb, pb.sea, ptile);
        const std::set<int> to_set(to.begin(), to.end());
        const std::vector<entity_id>& grid = body_tile_grid(w, pc.body);
        for (const entity_id e : members)
        {
            const tile_component& ec = w.tiles.at(e);
            if (ec.body != pc.body)
                continue;
            const int ei = ec.grid_y * pb.gw + ec.grid_x;
            if (to_set.count(ei) != 0)
                continue; // the end is the port's own mouth
            const std::vector<int> path = to.empty() ? std::vector<int>{}
                : sea_walk_laned_between(pb.sea, pb.gw, pb.gh, pb.currents.empty() ? nullptr : &pb.currents,
                                         kPortLaneCurrentWeightQ, &pb.laned, kSeaLaneReuseCostQ, {ei}, to);
            if (path.empty())
            {
                ++rep.extensions_failed;
                continue;
            }
            for (const int idx : path)
            {
                const auto it = w.tiles.find(grid[static_cast<std::size_t>(idx)]);
                if (it == w.tiles.end() || !is_sea(it->second.substrate))
                    continue;
                if (it->second.lane_level == 0)
                {
                    ++rep.extension_tiles;
                    changed = true;
                }
                it->second.lane_level = std::max<std::uint8_t>(it->second.lane_level, 1);
                pb.laned[static_cast<std::size_t>(idx)] = 1;
            }
            ++rep.extensions;
        }
    };

    // THE SEA WITHIN TWO HEX STEPS of a set of sea tiles (BL-1420): breadth-first over the
    // sea, six hex sides, the harbour grouping's own measure. A harbour SERVES an end that
    // lies within two steps of one of its port's mouths - the spur the rule allows.
    std::array<entity_id, 6> sb{};
    const auto sea_within_two = [&](const std::vector<entity_id>& from) {
        std::set<entity_id> seen;
        std::vector<std::pair<entity_id, int>> q;
        for (const entity_id f : from)
            if (f != null_entity && is_sea(w.tiles.at(f).substrate) && seen.insert(f).second)
                q.push_back({f, 0});
        for (std::size_t head = 0; head < q.size(); ++head)
        {
            const auto [t, d] = q[head];
            if (d >= k_harbour_share_steps)
                continue;
            sides(t, sb);
            for (const entity_id n : sb)
                if (n != null_entity && is_sea(w.tiles.at(n).substrate) && seen.insert(n).second)
                    q.push_back({n, d + 1});
        }
        return seen;
    };
    // The sea mouths of a land tile: its six hex sides that are sea.
    const auto sea_mouths = [&](entity_id land_tile) {
        std::vector<entity_id> out;
        sides(land_tile, sb);
        for (const entity_id m : sb)
            if (m != null_entity && is_sea(w.tiles.at(m).substrate))
                out.push_back(m);
        return out;
    };
    // THE FOUR-WAY PIECE of each sea tile, per body (BL-1420 review): a lane is walked on
    // the four cardinal steps (`sea_walk_laned_between`), so two sea tiles a hex diagonal
    // alone joins are two pieces, and no lane runs from one to the other. Labelled by flood
    // over the lane walk's own sea mask, raster order; -1 off the sea.
    std::map<entity_id, std::vector<int>> pieces;
    const auto piece_of = [&](entity_id sea_tile) -> int {
        const tile_component& tc = w.tiles.at(sea_tile);
        auto it = pieces.find(tc.body);
        if (it == pieces.end())
        {
            const port_lane_body& pb = body_of(tc.body);
            std::vector<int> lab;
            if (pb.ok)
            {
                const int n = pb.gw * pb.gh;
                lab.assign(static_cast<std::size_t>(n), -1);
                int next = 0;
                std::vector<int> stack;
                for (int s = 0; s < n; ++s)
                {
                    if (!pb.sea[static_cast<std::size_t>(s)] || lab[static_cast<std::size_t>(s)] >= 0)
                        continue;
                    lab[static_cast<std::size_t>(s)] = next;
                    stack.assign(1, s);
                    while (!stack.empty())
                    {
                        const int u = stack.back();
                        stack.pop_back();
                        constexpr int dc[4] = {0, 0, -1, 1}, dr[4] = {-1, 1, 0, 0};
                        for (int k = 0; k < 4; ++k)
                        {
                            const int vr = u / pb.gw + dr[k];
                            if (vr < 0 || vr >= pb.gh)
                                continue; // rows do not wrap
                            const int v = vr * pb.gw + ((u % pb.gw + dc[k]) % pb.gw + pb.gw) % pb.gw;
                            if (pb.sea[static_cast<std::size_t>(v)] && lab[static_cast<std::size_t>(v)] < 0)
                            {
                                lab[static_cast<std::size_t>(v)] = next;
                                stack.push_back(v);
                            }
                        }
                    }
                    ++next;
                }
            }
            it = pieces.emplace(tc.body, std::move(lab)).first;
        }
        const std::size_t i = static_cast<std::size_t>(tc.grid_y) * static_cast<std::size_t>(
                                  body_of(tc.body).gw) + static_cast<std::size_t>(tc.grid_x);
        return i < it->second.size() ? it->second[i] : -1;
    };
    // The members a port on (or already at) @p port_tile leaves unserved: a member is served
    // by a sea mouth within two hex steps over the sea of it AND in its four-way piece, so a
    // lane can be walked from the member into the harbour.
    const auto unserved_by = [&](entity_id port_tile, const std::vector<entity_id>& members) {
        std::vector<std::pair<int, std::set<entity_id>>> reach; // (piece, sea within two)
        for (const entity_id m : sea_mouths(port_tile))
            reach.push_back({piece_of(m), sea_within_two({m})});
        std::vector<entity_id> out;
        for (const entity_id e : members)
        {
            const int pe = is_sea(w.tiles.at(e).substrate) ? piece_of(e) : -1;
            bool served = false;
            for (const auto& [pm, near] : reach)
                if (pe >= 0 && pm == pe && near.count(e) != 0)
                {
                    served = true;
                    break;
                }
            if (!served)
                out.push_back(e);
        }
        return out;
    };

    // EVERY END WITHIN TWO STEPS OF ITS PORT (BL-1420). Harbours chain (A beside B, B beside
    // C), so a chain can carry an end farther than two steps from any land beside another
    // end - and a port stood beside the nearest-seat end left that far end a dead spur on a
    // portless coast. The harbour's land is therefore chosen among the tiles whose mouths
    // lie within two steps of EVERY member end: first the land beside a member (the nearest
    // seats, as before), then the land beside the sea within two steps of a member. Where no
    // such land has room, the nearest-seat land beside a member stands the port as before,
    // and the members it leaves beyond two steps are served as a harbour of their own.
    std::function<bool(const std::vector<entity_id>&)> serve_group;
    serve_group = [&](const std::vector<entity_id>& members) {
        // A group already served: the lowest-id port one of its ends is a mouth of.
        entity_id serving = null_entity;
        for (const entity_id e : members)
            if (const auto mp = mouth_port.find(e); mp != mouth_port.end())
                if (serving == null_entity || mp->second < serving)
                    serving = mp->second;
        if (serving != null_entity)
        {
            ++rep.at_port;
            const std::vector<entity_id> rest = unserved_by(w.buildings.at(serving).tile, members);
            const std::set<entity_id> rest_set(rest.begin(), rest.end());
            std::vector<entity_id> near;
            for (const entity_id e : members)
                if (rest_set.count(e) == 0)
                    near.push_back(e);
            extend_to(near, serving);
            if (rest.empty())
                return true;
            if (rest.size() == members.size())
            {
                extend_to(rest, serving); // no progress: never recurse on an unchanged group
                return true;
            }
            ++rep.split;
            if (!serve_group(rest))
                extend_to(rest, serving); // none of their own: walked on to this port as before
            return true;
        }
        // THE HARBOUR: the land nearest the group's seats (the least Chebyshev distance to
        // any of them, columns wrapping; ties to the lower tile id).
        const int gw = w.bodies.at(w.tiles.at(members.front()).body).grid_width;
        std::vector<entity_id> seats;
        for (const entity_id e : members)
            if (const entity_id st = seat_of.at(e); st != null_entity && w.tiles.count(st) != 0)
                seats.push_back(st);
        const auto seat_distance = [&](entity_id t) {
            const tile_component& tc = w.tiles.at(t);
            int d = seats.empty() ? 0 : std::numeric_limits<int>::max();
            for (const entity_id st : seats)
            {
                const tile_component& sc = w.tiles.at(st);
                int dc = std::abs(tc.grid_x - sc.grid_x);
                if (gw > 0 && dc > gw / 2) dc = gw - dc;
                const int dr = std::abs(tc.grid_y - sc.grid_y);
                d = std::min(d, std::max(dc, dr));
            }
            return d;
        };
        const auto land_beside = [&](const std::vector<entity_id>& sea_tiles) {
            std::vector<std::pair<int, entity_id>> out;
            for (const entity_id s : sea_tiles)
            {
                sides(s, nb);
                for (const entity_id t : nb)
                    if (t != null_entity && !is_water(w.tiles.at(t).substrate))
                        out.push_back({seat_distance(t), t});
            }
            std::sort(out.begin(), out.end());
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        };
        // A candidate stands the port only with room AND a holder (BL-1420 review): held
        // ground is tested per candidate, so an unheld tile falls through to the next one
        // rather than failing the whole harbour. `saw_unheld` keeps the report's split
        // between a harbour with no room and one whose only room is ground nobody holds.
        bool saw_unheld = false;
        const auto has_room = [&](entity_id t) {
            const tile_component& tc = w.tiles.at(t);
            if (source_tiles.count(t) != 0
                || placement_rules::non_extraction_buildings_on_tile(w, t)
                           + placement_rules::capital_source_slot_held(w, t) // BL-1500
                       >= placement_rules::non_extraction_stack_cap(tc.substrate, tc.cover))
                return false;
            const auto tn = w.tile_to_nation.find(t);
            if (tn == w.tile_to_nation.end() || w.nations.count(tn->second) == 0)
            {
                saw_unheld = true;
                return false;
            }
            return true;
        };
        const std::vector<std::pair<int, entity_id>> land = land_beside(members);
        if (land.empty())
        {
            ++rep.open;
            return false;
        }
        entity_id harbour = null_entity;
        // 1. The land beside a member that serves every member.
        for (const auto& [d, t] : land)
        {
            (void)d;
            if (has_room(t) && unserved_by(t, members).empty())
            {
                harbour = t;
                break;
            }
        }
        // 2. The land beside the sea within two steps of a member that serves every member.
        if (harbour == null_entity)
        {
            const std::set<entity_id> ring = sea_within_two(members);
            for (const auto& [d, t] : land_beside(std::vector<entity_id>(ring.begin(), ring.end())))
            {
                (void)d;
                if (has_room(t) && unserved_by(t, members).empty())
                {
                    harbour = t;
                    break;
                }
            }
        }
        // 3. As before: the nearest-seat land beside a member with room.
        if (harbour == null_entity)
            for (const auto& [d, t] : land)
            {
                (void)d;
                if (has_room(t))
                {
                    harbour = t;
                    break;
                }
            }
        if (harbour == null_entity)
        {
            if (saw_unheld)
                ++rep.unheld; // room only on ground no nation holds
            else
                ++rep.no_room;
            return false;
        }
        const auto tn = w.tile_to_nation.find(harbour); // held: has_room tested it
        const entity_id bid = w.create_entity();
        building_component bc;
        bc.tile               = harbour;
        bc.type               = building_type::port;
        bc.workforce_assigned = 0.0f; // zero staff, as every network node
        bc.workforce_target   = default_workforce_target(bc.type); // full (Ben, 2026-10-26)
        bc.ticks_remaining    = 0;    // stands complete: the past built it
        w.buildings[bid]  = bc;
        w.stockpiles[bid] = stockpile_component{};
        w.nations.at(tn->second).state_assets.push_back(bid);
        source_tiles.insert(harbour);
        add_mouths(harbour, bid);
        ++rep.placed;
        changed = true;
        const std::vector<entity_id> rest = unserved_by(harbour, members);
        if (rest.empty())
        {
            extend_to(members, bid);
            return true;
        }
        const std::set<entity_id> rest_set(rest.begin(), rest.end());
        std::vector<entity_id> near;
        for (const entity_id e : members)
            if (rest_set.count(e) == 0)
                near.push_back(e);
        extend_to(near, bid);
        if (rest.size() == members.size())
        {
            extend_to(rest, bid); // no progress: never recurse on an unchanged group
            return true;
        }
        // The members beyond two steps: a harbour of their own. Where none can stand, their
        // lanes are walked on to this port as before, so every lane still reaches a port.
        ++rep.split;
        if (!serve_group(rest))
            extend_to(rest, bid);
        return true;
    };
    for (const auto& [key, members] : groups)
    {
        (void)key;
        serve_group(members);
    }
    if (changed)
        invalidate_logistics_caches(w);
    return rep;
}

void print_colonial_ports(const colonial_port_report& r)
{
    std::printf("[colonial ports] %d lane end(s) in %d harbour group(s) (+%d split off): %d ports stood in "
                "history, %d groups already at a port, %d open sea, %d on unheld ground, %d with "
                "no room; %d lanes walked on to their port (%d sea tiles, %d failed)\n",
                r.ends, r.groups, r.split, r.placed, r.at_port, r.open, r.unheld, r.no_room, r.extensions,
                r.extension_tiles, r.extensions_failed);
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// BL-1255 -- the rail record, carried to the fold (see the header)
// ---------------------------------------------------------------------------
rail_stamp_stats stamp_history_rail(world& w, entity_id body,
                                    const std::vector<history_road_node>& nodes,
                                    const std::vector<std::pair<int, int>>& links)
{
    rail_stamp_stats st;
    const auto bit = w.bodies.find(body);
    if (links.empty() || bit == w.bodies.end())
        return st;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const auto seat_tile = [&](int r) -> entity_id {
        if (r < 0 || static_cast<std::size_t>(r) >= nodes.size())
            return null_entity;
        const int x = nodes[static_cast<std::size_t>(r)].col, y = nodes[static_cast<std::size_t>(r)].row;
        if (x < 0 || x >= gw || y < 0 || y >= gh)
            return null_entity;
        return grid[static_cast<std::size_t>(y) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(x)];
    };
    for (const auto& [a, b] : links)
    {
        ++st.links;
        const entity_id ta = seat_tile(a), tb = seat_tile(b);
        if (ta == null_entity || tb == null_entity || ta == tb)
        {
            ++st.skipped;
            continue;
        }
        w.gen_rail_links.emplace_back(ta, tb);
        ++st.laid;
    }
    return st;
}
