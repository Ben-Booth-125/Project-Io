// Headless harness for the province partition (BL-466, rewritten for BL-515 —
// provinces GROWN from settlement and stopped by terrain).
//
// Four sections:
//   P — the partition's own invariants: coverage, no ocean, connectivity, the
//       hard 20-tile cap (12 is the PREFERENCE, reported not asserted — Ben,
//       2026-08-21, NR-438), the ascending-id contract, seeded determinism,
//       THE DERIVED-IDENTITY CONTRACT (P8: an id IS its lowest member tile),
//       and the settlement seeds (P9).
//       SCOPED BY BL-1133 (a province is its centre's ground; Ben, 2026-09-26):
//       on COVERED land (a body with seed centres) the fill runs until the
//       land is covered, so the band and the cap no longer bind there — the
//       size rows (P5a/P5a2, D1/D1a) read the HINTERLAND land the band still
//       draws, covered land's sizes are reported, and its own claims are G1
//       (an anchor founding stands only on an uncentred island), G2 (the
//       fill's ledger) and P9c by the anchor's scale.
//   C — THE COST MODEL, MEASURED. The pinning instrument for the height
//       coefficient province.hpp declares measurement-pinned, plus the
//       direction checks that prove the model draws the borders Ben ruled:
//       rivers and slopes divide. (The road-bind rows retired with BL-623,
//       provinces before roads — roads are no longer a partition input.)
//   D — the SIZE DISTRIBUTION across a seed sweep. REPORTED, not engineered:
//       organic borders are meant to be irregular, so D describes what the cost
//       model produced against the superseded 3x3 partition's numbers rather
//       than asserting a spread. Its one size assertion is the hard CAP of 20.
//   N — THE NORMALISING PASS (Ben, 2026-10-18; BL-1382), inside D's sweep:
//       settled land's size distribution BEFORE (the fill, rebuilt with the
//       pass off) and AFTER (shipped); every settled province inside its band
//       24·f(s)-100·f(s) save the counted exceptions, a left-under province
//       re-derived to have no merge target, every piece anchored, and the
//       shipped partition reproduced by a recompute.
//   W — the WATER bands (BL-516). Coastal water takes land's band, hard cap
//       included; the open ocean is "much larger, but not larger than say 80
//       tiles" (Ben, 2026-08-21). The 80 is the clamp GROWTH obeys and is
//       asserted as an exact identity, the distribution beneath it REPORTED —
//       the discipline NR-438's ruling set for the land ceiling.
//   S — the SERIALISATION SEAM, the risk in the item. Three properties:
//       S1  one appender / no reorder — a pre-BL-466 stream is a byte-exact
//           PREFIX of a post-BL-466 stream of the same log.
//       S2  an old save still loads — a stream that ends after its last history
//           record reads back cleanly, with the history intact.
//       S3  round-trip is bit-identical — write, read, write again, compare.
//
// Registered as the `province_partition_harness` CMake target (verifier-headless):
//   cmake --build build --target province_partition_harness
//   .\build\province_partition_harness.exe

#include "world/components.hpp"
#include "world/hard_coded_world.hpp"
#include "world/hex_neighbors.hpp"
#include "world/history_log.hpp"
#include "world/logistics.hpp"
#include "world/province.hpp"
#include "world/world.hpp"

#include "harness_params.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <set>
#include <unordered_map>
#include <vector>

static int g_failures = 0;

// --- BL-516 domain helpers -------------------------------------------------
// Deliberately RE-DERIVED here from the tile substrate rather than read out of
// province.cpp's `in_domain`: a check that calls the code it is checking proves
// nothing about it.

static bool domain_matches(terrain_substrate sub, province_kind k)
{
    switch (k)
    {
        case province_kind::land:
            return sub != terrain_substrate::ocean && sub != terrain_substrate::coast
                   && sub != terrain_substrate::lake;
        case province_kind::coastal_water:
            return sub == terrain_substrate::coast || sub == terrain_substrate::lake;
        case province_kind::open_ocean:
            return sub == terrain_substrate::ocean;
    }
    return false;
}

/// The PREFERENCE each domain's growth clamps to.
static std::size_t domain_preference(province_kind k)
{
    return (k == province_kind::open_ocean) ? k_sea_province_max_tiles : k_province_max_tiles;
}

static const char* domain_name(province_kind k)
{
    switch (k)
    {
        case province_kind::land:          return "land";
        case province_kind::coastal_water: return "coastal water";
        case province_kind::open_ocean:    return "open ocean";
    }
    return "?";
}

static void check(bool cond, const char* what)
{
    if (cond)
        std::printf("  PASS  %s\n", what);
    else
    {
        std::printf("  FAIL  %s\n", what);
        ++g_failures;
    }
}

// ---------------------------------------------------------------------------
// The PRE-BL-466 writer, transcribed. This is what a save written before this
// item looks like: magic, version, count, then the entry records — and then the
// stream ends. Kept here (not shared with history_log.cpp) deliberately: it is
// a frozen snapshot of the old format, and must not drift when the live one does.
// ---------------------------------------------------------------------------
static void legacy_write_history_log(const world& w, std::ostream& out)
{
    const auto u8  = [&out](uint8_t v) { out.write(reinterpret_cast<const char*>(&v), 1); };
    const auto u32 = [&out](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto i64 = [&out](int64_t v) { out.write(reinterpret_cast<const char*>(&v), 8); };
    const auto str = [&](const std::string& s) {
        u32(static_cast<uint32_t>(s.size()));
        if (!s.empty())
            out.write(s.data(), static_cast<std::streamsize>(s.size()));
    };

    u32(history_log_magic);
    u32(history_log_version);
    u32(static_cast<uint32_t>(w.history_log.size()));
    for (const world_history_entry& e : w.history_log)
    {
        i64(e.timestamp);
        u8(static_cast<uint8_t>(e.topic));
        u32(e.body);
        u32(e.corp);
        str(e.event);
        str(e.consequence);
    }
}

// ---------------------------------------------------------------------------
// N — THE NORMALISING PASS (Ben, 2026-10-18; BL-1382). The band is RE-DERIVED
// here from the ruling's words — too small below 24·f(s), too large above
// 100·f(s), f(s) = 1 + (s - 1)/2 — not read out of province.hpp.
// ---------------------------------------------------------------------------

static std::size_t ruled_floor(int s)   { return static_cast<std::size_t>(24.0 * (1.0 + (s - 1) / 2.0) + 0.5); }
static std::size_t ruled_ceiling(int s) { return static_cast<std::size_t>(100.0 * (1.0 + (s - 1) / 2.0) + 0.5); }

struct norm_sweep
{
    std::vector<std::size_t> before, after; ///< settled land province sizes, pooled
    int splits = 0, pieces = 0, unseeded = 0, merges = 0, indivisible = 0, no_target = 0;
    std::size_t after_over = 0, after_under = 0, under_with_target = 0, unanchored = 0,
                cross_nation = 0;
    std::size_t before_over = 0, before_under = 0;
};

static void print_dist(const char* label, std::vector<std::size_t> v)
{
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    const auto at = [&](double q) {
        return n ? v[std::min(n - 1, static_cast<std::size_t>(q * double(n)))] : std::size_t{ 0 };
    };
    std::printf("%s %zu provinces, min %zu p10 %zu median %zu p90 %zu max %zu\n", label, n,
                n ? v.front() : 0, at(0.10), at(0.50), at(0.90), n ? v.back() : 0);
}

/// One seed's before/after: @p sw is the shipped world, @p st the tally the
/// recompute of its partition returned.
static void measure_normalising_pass(world& sw,const province_absorption_stats& st, norm_sweep& out)
{
    std::map<entity_id, int> seed_scale, any_centre;
    for (const auto& [cid, tid] : sw.population_centre_tile)
    {
        const auto pit = sw.population_centres.find(cid);
        if (pit == sw.population_centres.end())
            continue;
        any_centre[tid] += pit->second.scale;
        if (!pit->second.province_anchor)
            seed_scale[tid] += pit->second.scale;
    }
    std::set<entity_id> covered;
    for (const auto& [tid, s] : seed_scale)
    {
        (void)s;
        const auto tit = sw.tiles.find(tid);
        if (tit != sw.tiles.end() && domain_matches(tit->second.substrate, province_kind::land))
            covered.insert(tit->second.body);
    }
    std::map<entity_id, std::vector<entity_id>> grids;
    std::map<entity_id, std::pair<int, int>>    dims;
    for (const auto& [bid, bc] : sw.bodies)
    {
        grids[bid] = body_tile_grid(sw, bid);
        dims[bid]  = { bc.grid_width, bc.grid_height };
    }
    const auto nation_of = [&](entity_id t) {
        const auto it = sw.tile_to_nation.find(t);
        return it == sw.tile_to_nation.end() ? null_entity : it->second;
    };
    const auto anchor_scale = [&](const province& p) {
        int best = 0;
        for (const entity_id t : p.tiles)
        {
            const auto it = seed_scale.find(t);
            if (it != seed_scale.end() && it->second > best)
                best = it->second;
        }
        return std::clamp(best, 1, 5);
    };
    const auto has_seed = [&](const province& p) {
        for (const entity_id t : p.tiles)
            if (seed_scale.count(t))
                return true;
        return false;
    };
    // Each land neighbour province of @p p (on its body's grid), with the hex
    // edges shared.
    const auto neighbours = [&](const province_partition& part, const province& p) {
        std::map<uint32_t, int> out_n;
        const auto& grid = grids.at(p.body);
        const int   gw   = dims.at(p.body).first;
        const int   gh   = dims.at(p.body).second;
        for (const entity_id t : p.tiles)
        {
            const tile_component& tc = sw.tiles.at(t);
            for (int s = 0; s < 6; ++s)
            {
                const auto c = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, s);
                if (c.gy < 0 || c.gy >= gh)
                    continue;
                int nx = c.gx % gw;
                if (nx < 0)
                    nx += gw;
                const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                if (n == null_entity)
                    continue;
                const auto nit = sw.tiles.find(n);
                if (nit == sw.tiles.end() || !domain_matches(nit->second.substrate, province_kind::land))
                    continue;
                const uint32_t q = part.province_of(n);
                if (q != p.id)
                    ++out_n[q];
            }
        }
        return out_n;
    };
    // Settled = covered land, less the uncentred islands: a province with no
    // seed centre that touches no land of its own nation outside itself.
    const auto settled = [&](const province_partition& part, const province& p) {
        if (province_kind_of(sw, p) != province_kind::land || !covered.count(p.body))
            return false;
        if (has_seed(p))
            return true;
        const entity_id own = nation_of(p.tiles.front());
        for (const auto& [q, e] : neighbours(part, p))
        {
            (void)e;
            const province* qp = part.find(q);
            if (qp != nullptr && nation_of(qp->tiles.front()) == own)
                return true; // a split piece
        }
        return false;
    };

    // BEFORE: the fill's own partition, the pass switched off.
    world wb = sw;
    build_province_partition(wb, sw.provinces.seed, nullptr, /*normalise=*/false);
    std::size_t before_n = 0, bo = 0, bu = 0;
    for (const province& p : wb.provinces.provinces)
    {
        if (province_kind_of(wb, p) != province_kind::land || !covered.count(p.body) || !has_seed(p))
            continue;
        ++before_n;
        out.before.push_back(p.tiles.size());
        const int s = anchor_scale(p);
        if (p.tiles.size() > ruled_ceiling(s)) ++bo;
        if (p.tiles.size() < ruled_floor(s))   ++bu;
    }

    // AFTER: the shipped partition.
    const province_partition& part = sw.provinces;
    std::size_t after_n = 0, over = 0, under = 0, with_target = 0, unanchored = 0, cross = 0;
    std::map<uint32_t, bool> is_settled;
    for (const province& p : part.provinces)
        is_settled[p.id] = settled(part, p);
    for (const province& p : part.provinces)
    {
        if (!is_settled[p.id])
            continue;
        ++after_n;
        out.after.push_back(p.tiles.size());
        const int s = anchor_scale(p);
        bool anchored = false;
        for (const entity_id t : p.tiles)
            if (any_centre.count(t)) anchored = true;
        if (!anchored) ++unanchored;
        const entity_id own = nation_of(p.tiles.front());
        for (const entity_id t : p.tiles)
            if (nation_of(t) != own) { ++cross; break; }
        if (p.tiles.size() > ruled_ceiling(s)) ++over;
        if (p.tiles.size() < ruled_floor(s))
        {
            ++under;
            for (const auto& [q, e] : neighbours(part, p))
            {
                (void)e;
                const province* qp = part.find(q);
                if (qp == nullptr || !is_settled[q] || nation_of(qp->tiles.front()) != own)
                    continue;
                const int qs = anchor_scale(*qp);
                if (p.tiles.size() + qp->tiles.size() <= ruled_ceiling(std::max(s, qs)))
                {
                    ++with_target;
                    break;
                }
            }
        }
    }
    std::printf("       normalising pass: settled %zu -> %zu; %d split (+%d pieces, %d unseeded ->"
                " new villages), %d merged; over ceiling %zu -> %zu (indivisible %d), under floor"
                " %zu -> %zu (no target %d)\n",
                before_n, after_n, st.norm_split, st.norm_pieces_added, st.norm_unseeded_pieces,
                st.norm_merged, bo, over, st.norm_indivisible, bu, under,
                st.norm_no_merge_target);
    out.before_over  += bo;
    out.before_under += bu;
    out.splits      += st.norm_split;
    out.pieces      += st.norm_pieces_added;
    out.unseeded    += st.norm_unseeded_pieces;
    out.merges      += st.norm_merged;
    out.indivisible += st.norm_indivisible;
    out.no_target   += st.norm_no_merge_target;
    out.after_over  += over;
    out.after_under += under;
    out.under_with_target += with_target;
    out.unanchored  += unanchored;
    out.cross_nation += cross;
}

static void print_normalising_summary(const norm_sweep& n)
{
    std::printf("\nN — the normalising pass across the sweep (settled land; band 24·f(s)-100·f(s))\n");
    print_dist("  BEFORE (fill only):", n.before);
    print_dist("  AFTER  (shipped):  ", n.after);
    std::printf("  %d splits (+%d pieces, %d new villages), %d merges; counted exceptions:"
                " %d indivisible (over), %d no merge target (under)\n",
                n.splits, n.pieces, n.unseeded, n.merges, n.indivisible, n.no_target);
    std::printf("  before: %zu over ceiling, %zu under floor\n", n.before_over, n.before_under);
    std::printf("  after: %zu over ceiling, %zu under floor (%zu of them WITH a target), %zu unanchored,"
                " %zu spanning nations\n",
                n.after_over, n.after_under, n.under_with_target, n.unanchored, n.cross_nation);
}

int main()
{
    std::printf("Province partition harness (BL-466 partition, BL-515 organic borders)\n\n");

    // The partition is a generation output, so it needs a real generated world.
    // The Era -1 sim is not under test here.
    generation_report report;
    world             w = make_hard_coded_world(no_prehistory(world_params{}), &report);

    std::printf("P — partition invariants\n");

    const province_partition& part = w.provinces;
    check(!part.provinces.empty(), "P0  the partition is non-empty");

    // P1 — ascending, strictly unique ids. THE contract downstream reads.
    {
        bool ok = true;
        for (std::size_t i = 1; i < part.provinces.size(); ++i)
            if (part.provinces[i].id <= part.provinces[i - 1].id)
                ok = false;
        check(ok, "P1  province ids are strictly ascending (the iteration contract)");
    }

    // P2 — EVERY tile in exactly one province, and no province mixing domains.
    //
    // BL-516 WIDENED THE COVERAGE CLAIM AND NARROWED THE EXCLUSION CLAIM, which
    // is the whole shape of this item in one row. Coverage used to be "every
    // LAND tile"; water is partitioned now, so it is every tile. The old P2b
    // ("no province holds an ocean tile") is not deleted — NR-428 rules it must
    // be narrowed — it becomes the invariant that actually still holds and that
    // everything downstream depends on: A PROVINCE HOLDS ONE DOMAIN. That is
    // what keeps "a land province never spans water" true, and it is a stronger
    // statement than the old row, because it also forbids a lake joining the sea.
    {
        const std::size_t tile_total = w.tiles.size();

        std::unordered_map<entity_id, int> seen;
        bool                               mixed_domain  = false;
        bool                               body_mismatch = false;
        std::size_t                        members = 0;
        std::size_t                        by_kind[3] = { 0, 0, 0 };
        std::size_t                        prov_by_kind[3] = { 0, 0, 0 };
        for (const province& p : part.provinces)
        {
            const province_kind pk = province_kind_of(w, p);
            ++prov_by_kind[static_cast<std::size_t>(pk)];
            for (const entity_id t : p.tiles)
            {
                ++members;
                ++seen[t];
                ++by_kind[static_cast<std::size_t>(pk)];
                const auto it = w.tiles.find(t);
                if (it == w.tiles.end())
                {
                    mixed_domain = true;
                    continue;
                }
                if (!domain_matches(it->second.substrate, pk))
                    mixed_domain = true;
                if (it->second.body != p.body)
                    body_mismatch = true;
            }
        }

        const bool once = (seen.size() == members);
        check(members == tile_total && once,
              "P2a every tile belongs to exactly one province (land AND water, BL-516)");
        check(!mixed_domain,
              "P2b no province mixes domains (the land-only claim, narrowed: a land province"
              " still never spans water)");
        check(!body_mismatch, "P2c no province spans bodies");
        std::printf("        %zu tiles across %zu provinces — land %zu tiles/%zu prov,"
                    " coastal water %zu/%zu, open ocean %zu/%zu\n",
                    tile_total, part.provinces.size(), by_kind[0], prov_by_kind[0], by_kind[1],
                    prov_by_kind[1], by_kind[2], prov_by_kind[2]);
    }

    // P2d moved below the grids (it walks nation components on them): BL-1150
    // rewrote it from the retired settlement lock to the rule that replaced it.

    // P3 — tile_province agrees with the province membership, both ways.
    {
        bool ok = part.tile_province.size() > 0;
        for (const province& p : part.provinces)
            for (const entity_id t : p.tiles)
                if (part.province_of(t) != p.id)
                    ok = false;
        for (const auto& [t, id] : part.tile_province)
        {
            const province* p = part.find(id);
            if (p == nullptr || std::find(p->tiles.begin(), p->tiles.end(), t) == p->tiles.end())
                ok = false;
        }
        check(ok, "P3  tile_province and province membership agree in both directions");
    }

    // -----------------------------------------------------------------------
    // Grids, and the adjacent-land edge list every terrain row below reads.
    // Built ONCE: an edge is a pair (a < b) of hex-adjacent land tiles on one
    // body, plus the side index leading from a to b.
    // -----------------------------------------------------------------------
    struct land_edge
    {
        entity_id a = null_entity;
        entity_id b = null_entity;
        int       side = 0;
        float     dh = 0.0f;
        bool      river = false;
    };

    std::map<entity_id, std::vector<entity_id>> grids;
    std::map<entity_id, std::pair<int, int>>    dims;
    for (const auto& [bid, bc] : w.bodies)
    {
        grids[bid] = body_tile_grid(w, bid);
        dims[bid]  = { bc.grid_width, bc.grid_height };
    }

    // COVERED BODIES (BL-1133, a province is its centre's ground; Ben,
    // 2026-09-26). A body with a SEED centre (any centre not an anchor
    // founding) on its land has that land drawn by the unbounded centre fill,
    // and the size band no longer binds a province there; every other body's
    // land is still the spaced hinterland, drawn by the band. Re-derived here
    // from the centres, not read out of province.cpp. The size rows below are
    // scoped to what the band still draws, and the covered land gets rows of
    // its own (G, and P9c by the anchor's scale).
    std::set<entity_id> covered_bodies;
    for (const auto& [cid, tid] : w.population_centre_tile)
    {
        const auto pit = w.population_centres.find(cid);
        if (pit == w.population_centres.end() || pit->second.province_anchor)
            continue;
        const auto tit = w.tiles.find(tid);
        if (tit != w.tiles.end() && domain_matches(tit->second.substrate, province_kind::land))
            covered_bodies.insert(tit->second.body);
    }

    // P2d — THE SETTLED LINE IS NOT A BORDER (Ben, 2026-09-27, NR-954 B;
    // BL-1150, a centre's fill crosses the settled line). REWRITTEN from the
    // row that asserted BL-849's settlement lock ("every land province is
    // wholly settled or wholly unsettled"), which the ruling retired. The rule
    // that replaced it: a centre's region grows from settled ground into the
    // never-settled ground of its own nation, so never-settled country joins
    // the province of the centre that reaches it. Asserted by re-deriving it
    // here, not by reading province.cpp: on covered land, split the land into
    // NATION COMPONENTS (hex-connected land of one nation, null counted as a
    // nation, exactly the nation lock's reach); every tile of a component that
    // holds a seed centre must lie in a province holding a seed centre. A
    // settlement lock would strand the never-settled part of such a component
    // in an anchor-only province and fail this row.
    //
    // NOT VACUOUS: the row also requires some seeded province to hold
    // never-settled ground, i.e. the fill demonstrably crossed the line on
    // this world (the default world's land is ~80% never settled).
    {
        std::set<entity_id> seed_tiles;
        for (const auto& [cid, tid] : w.population_centre_tile)
        {
            const auto pit = w.population_centres.find(cid);
            if (pit == w.population_centres.end() || pit->second.province_anchor)
                continue;
            const auto tit = w.tiles.find(tid);
            if (tit != w.tiles.end() && covered_bodies.count(tit->second.body)
                && domain_matches(tit->second.substrate, province_kind::land))
                seed_tiles.insert(tid);
        }
        const auto nation_of = [&](entity_id t) {
            const auto it = w.tile_to_nation.find(t);
            return (it == w.tile_to_nation.end()) ? null_entity : it->second;
        };

        // Component labels, flood-filled in raster order per covered body.
        std::unordered_map<entity_id, std::size_t> comp_of;
        std::vector<bool>                          comp_has_seed;
        for (const entity_id bid : covered_bodies)
        {
            const auto& grid = grids.at(bid);
            const int   gw   = dims.at(bid).first;
            const int   gh   = dims.at(bid).second;
            for (const entity_id start : grid)
            {
                if (start == null_entity || comp_of.count(start))
                    continue;
                const auto sit = w.tiles.find(start);
                if (sit == w.tiles.end()
                    || !domain_matches(sit->second.substrate, province_kind::land))
                    continue;
                const std::size_t ci    = comp_has_seed.size();
                const entity_id   natn  = nation_of(start);
                bool              seeded = false;
                std::vector<entity_id> open{ start };
                comp_of[start] = ci;
                while (!open.empty())
                {
                    const entity_id cur = open.back();
                    open.pop_back();
                    if (seed_tiles.count(cur))
                        seeded = true;
                    const tile_component& tc = w.tiles.at(cur);
                    for (int s = 0; s < 6; ++s)
                    {
                        const auto c = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, s);
                        if (c.gy < 0 || c.gy >= gh)
                            continue;
                        int nx = c.gx % gw;
                        if (nx < 0)
                            nx += gw;
                        const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                        if (n == null_entity || comp_of.count(n))
                            continue;
                        const auto nit = w.tiles.find(n);
                        if (nit == w.tiles.end()
                            || !domain_matches(nit->second.substrate, province_kind::land)
                            || nation_of(n) != natn)
                            continue;
                        comp_of[n] = ci;
                        open.push_back(n);
                    }
                }
                comp_has_seed.push_back(seeded);
            }
        }

        // RE-SCOPED by BL-1382 (the normalising pass, Ben 2026-10-18): P2d is a
        // claim about the FILL, so it reads the fill's own partition — rebuilt
        // with the pass off. On the shipped one a piece the pass split off
        // holds no seed centre until its village is founded, and would read
        // as stranded ground; the pass's own claims are section N's.
        world wfill = w;
        build_province_partition(wfill, part.seed, nullptr, /*normalise=*/false);
        const province_partition& fill = wfill.provinces;

        std::set<uint32_t> seeded_provinces;
        for (const entity_id t : seed_tiles)
            seeded_provinces.insert(fill.province_of(t));

        std::size_t stranded = 0, crossed_tiles = 0, crossed_provinces = 0;
        std::size_t settled_tiles = 0, unsettled_tiles = 0;
        for (const province& p : fill.provinces)
        {
            if (province_kind_of(w, p) != province_kind::land || !covered_bodies.count(p.body))
                continue;
            const bool seeded = seeded_provinces.count(p.id) != 0;
            std::size_t s = 0, u = 0;
            for (const entity_id t : p.tiles)
            {
                const bool on = w.tile_settled.find(t) != w.tile_settled.end();
                if (on) { ++s; ++settled_tiles; } else { ++u; ++unsettled_tiles; }
                const auto cit = comp_of.find(t);
                if (!seeded && cit != comp_of.end() && comp_has_seed[cit->second])
                    ++stranded;
            }
            if (seeded && u > 0)
            {
                crossed_tiles += u;
                if (s > 0)
                    ++crossed_provinces;
            }
        }
        const std::size_t land_tiles = settled_tiles + unsettled_tiles;
        std::printf("        covered land: %zu/%zu tiles settled (%.1f%%); %zu never-settled tiles"
                    " held by seeded provinces, %zu of those provinces spanning the line;"
                    " %zu tiles of a seeded nation component left outside a seeded province\n",
                    settled_tiles, land_tiles,
                    land_tiles > 0 ? 100.0 * static_cast<double>(settled_tiles)
                                       / static_cast<double>(land_tiles)
                                   : 0.0,
                    crossed_tiles, crossed_provinces, stranded);
        check(!seed_tiles.empty() && stranded == 0 && crossed_provinces > 0,
              "P2d the settled line is not a border: every tile of a nation component holding"
              " a seed centre lies in a seeded province, and the fill crossed the line"
              " (NR-954 B, BL-1150)");
    }

    const auto collect_land_edges = [](const world& sw,
                                       const std::map<entity_id, std::vector<entity_id>>& gs,
                                       const std::map<entity_id, std::pair<int, int>>& ds) {
        std::vector<land_edge> out;
        for (const auto& [bid, grid] : gs)
        {
            const int gw = ds.at(bid).first;
            const int gh = ds.at(bid).second;
            if (gw <= 0 || gh <= 0)
                continue;
            for (const entity_id t : grid)
            {
                if (t == null_entity)
                    continue;
                const auto tit = sw.tiles.find(t);
                if (tit == sw.tiles.end() || is_water(tit->second.substrate)) // BL-516
                    continue;
                const tile_component& tc = tit->second;
                for (int s = 0; s < 6; ++s)
                {
                    const auto c = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, s);
                    if (c.gy < 0 || c.gy >= gh)
                        continue;
                    int nx = c.gx % gw;
                    if (nx < 0)
                        nx += gw;
                    const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                    if (n == null_entity || n <= t)
                        continue; // each edge once, from its lower tile
                    const auto nit = sw.tiles.find(n);
                    if (nit == sw.tiles.end() || is_water(nit->second.substrate)) // BL-516
                        continue;
                    land_edge e;
                    e.a      = t;
                    e.b      = n;
                    e.side   = s;
                    e.dh     = std::fabs(tc.height - nit->second.height);
                    e.river  = ((tc.river_edges >> s) & 1u) != 0u
                              || ((nit->second.river_edges >> ((s + 3) % 6)) & 1u) != 0u;
                    out.push_back(e);
                }
            }
        }
        return out;
    };

    const std::vector<land_edge> edges = collect_land_edges(w, grids, dims);

    // P4 — every province is hex-connected on its body's grid (columns wrap).
    //      Asserted over EVERY province since BL-516, sea included: connectivity
    //      is a claim about the fill, and the fill is the same one in all three
    //      domains. The land-only half of the old row moved to P2b, narrowed
    //      rather than deleted (NR-428).
    // P5 — the size band, MEASURED OVER HINTERLAND LAND PROVINCES. It is a
    //      GROWTH BUDGET, not a clamp (Ben, 2026-08-21): 7-12 soft, 3-12 hard,
    //      and TINY PROVINCES ARE KEPT. The water bands are section W's; mixing
    //      them into this histogram would make both unreadable and would
    //      silently move a land number nobody changed.
    //
    //      RE-SCOPED (BL-1133, a province is its centre's ground; Ben,
    //      2026-09-26): the band now binds only the land of a body with NO seed
    //      centre — the spaced hinterland. A covered body's land grows until it
    //      is covered, with no budget, no 12 and no 20, so its sizes are not a
    //      claim the band can make; they are REPORTED below (n, median, p90,
    //      max) and their own claims are rows G1-G2 and P9c.
    {
        bool                       all_connected = true;
        std::map<std::size_t, int> hist;
        std::vector<std::size_t>   covered_sizes;
        for (const province& p : part.provinces)
        {
            if (province_kind_of(w, p) == province_kind::land)
            {
                if (covered_bodies.count(p.body))
                    covered_sizes.push_back(p.tiles.size());
                else
                    ++hist[p.tiles.size()];
            }

            const auto& grid = grids.at(p.body);
            const int   gw   = dims.at(p.body).first;
            const int   gh   = dims.at(p.body).second;

            std::vector<entity_id> seen{ p.tiles.front() };
            for (std::size_t head = 0; head < seen.size(); ++head)
            {
                const auto tit = w.tiles.find(seen[head]);
                if (tit == w.tiles.end())
                    continue;
                for (int s = 0; s < 6; ++s)
                {
                    const auto c = hex_neighbors::neighbour(tit->second.grid_x,
                                                            tit->second.grid_y, s);
                    if (c.gy < 0 || c.gy >= gh)
                        continue;
                    int nx = c.gx % gw;
                    if (nx < 0)
                        nx += gw;
                    const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                    if (n == null_entity)
                        continue;
                    if (std::find(p.tiles.begin(), p.tiles.end(), n) == p.tiles.end())
                        continue;
                    if (std::find(seen.begin(), seen.end(), n) != seen.end())
                        continue;
                    seen.push_back(n);
                }
            }
            if (seen.size() != p.tiles.size())
                all_connected = false;
        }
        check(all_connected,
              "P4  every province is hex-connected on its body's grid (all three domains)");

        {
            std::sort(covered_sizes.begin(), covered_sizes.end());
            const std::size_t n = covered_sizes.size();
            std::printf("        COVERED land (%zu bodies): %zu provinces, size median %zu, p90 %zu,"
                        " max %zu — REPORTED; the band does not bind here (BL-1133)\n",
                        covered_bodies.size(), n, n ? covered_sizes[n / 2] : 0,
                        n ? covered_sizes[std::min(n - 1, static_cast<std::size_t>(0.9 * double(n)))]
                          : 0,
                        n ? covered_sizes.back() : 0);
        }

        std::size_t in_band = 0, total = 0, under_soft = 0, under_hard = 0, over = 0;
        std::printf("        HINTERLAND land size histogram:");
        for (const auto& [size, count] : hist)
        {
            std::printf(" %zu:%d", size, count);
            total += static_cast<std::size_t>(count);
            if (size >= k_province_min_tiles && size <= k_province_max_tiles)
                in_band += static_cast<std::size_t>(count);
            if (size < k_province_min_tiles)
                under_soft += static_cast<std::size_t>(count);
            if (size < k_province_hard_min_tiles)
                under_hard += static_cast<std::size_t>(count);
            if (size > k_province_max_tiles)
                over += static_cast<std::size_t>(count);
        }
        std::printf("\n");

        // P5a — THE HARD CAP, and the accounting identity beneath it.
        //
        // Ben ruled on NR-438 (2026-08-21): "We prefer up to 12 tiles, but up to
        // 20 is permitted in rare cases." So there are now two bounds doing two
        // different jobs, and this section keeps them apart deliberately:
        //
        //   k_province_max_tiles (12)      the PREFERENCE. Growth's own clamp —
        //                                  passes 1 and 2 stop dead here — but
        //                                  NOT a claim about shipped sizes, and
        //                                  therefore NOT asserted as one.
        //   k_province_hard_cap_tiles (20) the BOUND. Asserted. Nothing in the
        //                                  partition may ship larger.
        //
        // Pass 3 absorbs a one-tile province into its CHEAPEST neighbour, and
        // that neighbour may already be full, so a survivor can ship at 13 or
        // more. Under the ruling that is permitted rather than merely tolerated;
        // what must stay true is that it stays RARE and stays UNDER 20.
        //
        // Three rows, and the split between them is the whole point:
        //
        //   P5a  the hard cap, ASSERTED. The one size claim this harness makes.
        //   P5a2 the accounting identity, ASSERTED — every tile above the
        //        PREFERENCE arrived by absorption, so growth's own clamp is
        //        still proven separately. If growth ever leaks past 12 on its
        //        own, the two sides diverge and this fails.
        //   P5a3 "rare", REPORTED. The over-12 share was 4.9% at the ruling.
        //        Whether that counts as rare is Ben's judgement to make against
        //        a number, and no threshold for it has been chosen — so this
        //        prints and never fails. Asserting an unchosen threshold would
        //        be inventing the rule the ruling declined to state.
        // RE-SCOPED AGAIN (BL-1821, off-world province size; PROVINCES.md §
        // Off-world provinces, Ben 2026-12-03): on a generated world the only
        // HINTERLAND land is off the homeworld, and every off-world body now
        // draws the OFF-WORLD band (spacing 5, soft 22, growth cap 44), not
        // 7-12/20. So the 20-tile hard cap no longer names any land, and the
        // two rows assert what the off-world band claims instead:
        //   P5a  the accounting identity against the off-world growth cap --
        //        every tile above 44 arrived by absorption (the cap guards);
        //   P5a2 the band's one target: the off-world mean province within a
        //        quarter of the homeworld's (tiles over provinces, every domain).
        {
            std::size_t excess = 0, largest = 0;
            for (const auto& [size, count] : hist)
            {
                if (size > k_offworld_province_max_tiles)
                    excess += (size - k_offworld_province_max_tiles) * static_cast<std::size_t>(count);
                if (count > 0 && size > largest)
                    largest = size;
            }

            world                     w5 = w;
            province_absorption_stats st5;
            build_province_partition(w5, part.seed, &st5);

            std::printf("        largest HINTERLAND (off-world) land province %zu tiles over %zu"
                        " provinces (off-world growth cap %zu)\n",
                        largest, total, k_offworld_province_max_tiles);
            std::printf("        %zu tiles above the off-world cap; absorption made %d breaches"
                        " (%d singletons: %d absorbed, %d true islands, %d fixpoint passes)\n",
                        excess, st5.over_ceiling_created,
                        st5.singletons_before, st5.absorbed, st5.true_islands, st5.passes);
            // BL-516: LAND's own breach count. The tally sums three domains now,
            // so an identity asserted against the total could be satisfied by a
            // breach in the wrong one. Section W asserts the same identity for
            // each water domain against its own figure.
            check(total > 0 && excess == static_cast<std::size_t>(
                      st5.over_ceiling_by_domain[static_cast<std::size_t>(province_kind::land)]),
                  "P5a  every HINTERLAND (off-world) land tile above the off-world growth cap"
                  " arrived by absorption (BL-1821: the cap guards, it does not clamp)");

            std::size_t home_p = 0, home_t = 0, off_p = 0, off_t = 0;
            for (const province& p : part.provinces)
            {
                if (p.body == w.home_body) { ++home_p; home_t += p.tiles.size(); }
                else                       { ++off_p;  off_t  += p.tiles.size(); }
            }
            const double home_mean = home_p ? double(home_t) / double(home_p) : 0.0;
            const double off_mean  = off_p ? double(off_t) / double(off_p) : 0.0;
            std::printf("        off-world mean province %.2f tiles (%zu) against the homeworld's"
                        " %.2f (%zu), every domain\n", off_mean, off_p, home_mean, home_p);
            check(home_mean > 0.0 && off_mean >= 0.75 * home_mean && off_mean <= 1.25 * home_mean,
                  "P5a2 the off-world mean province is within a quarter of the homeworld's"
                  " (BL-1821, PROVINCES.md § Off-world provinces)");

            std::printf("        P5a3 REPORTED, never asserted: %.2f%% of provinces exceed the"
                        " preferred %zu (%zu of %zu). \"Rare\" is Ben's call against this"
                        " number; it was 4.9%% when the ceiling was ruled.\n",
                        total ? 100.0 * double(over) / double(total) : 0.0,
                        k_province_max_tiles, over, total);
        }

        // P5b — REPORTED, NOT ASSERTED, and deliberately so. Ben, 2026-08-21:
        // "Don't reject tiny provinces." The pre-BL-515 harness asserted here
        // that every sub-floor province was a true island with nothing to merge
        // into — that claim belonged to a merge pass that the ruling REMOVED, so
        // it is not merely awkward now, it is contrary to the ruling. It is
        // replaced by the number rather than dropped: a rise here is a signal
        // about the cost model, and reading it is the point.
        std::printf("        %zu of %zu below the %zu-tile SOFT floor, %zu below the %zu-tile"
                    " HARD floor (kept by ruling, never merged)\n",
                    under_soft, total, k_province_min_tiles, under_hard,
                    k_province_hard_min_tiles);
        std::printf("        %zu of %zu inside the %zu-%zu band\n", in_band, total,
                    k_province_min_tiles, k_province_max_tiles);

        // P5c — the floor that IS structural: a province in the partition always
        // holds at least one tile, so `tiles.front()` (and therefore `id`) is
        // always defined.
        bool nonempty = true;
        for (const province& p : part.provinces)
            if (p.tiles.empty())
                nonempty = false;
        check(nonempty, "P5c every province holds at least one tile (id is always defined)");

        // P5d — THE ABSORPTION RULING, asserted on the shipped partition rather
        // than on the pass's own bookkeeping. Ben, 2026-08-21: "We can add a
        // pass to capture all the 1 tile provinces." So a surviving one-tile
        // province must have had NOWHERE TO GO — no neighbour it MAY join:
        // none in its own domain (a TRUE ISLAND — reaching across water to
        // place it is exactly the rule the ruling does not ask for), and since
        // BL-611 none on land of its own NATION either (the nation lock:
        // ruling 5's hard edge would dissolve at exactly the border tiles it
        // exists to draw if a border singleton were absorbed across it).
        {
            std::size_t singles = 0, not_islands = 0;
            for (const province& p : part.provinces)
            {
                if (p.tiles.size() != 1)
                    continue;
                ++singles;
                const auto& grid = grids.at(p.body);
                const int   gw   = dims.at(p.body).first;
                const int   gh   = dims.at(p.body).second;
                const auto  tit  = w.tiles.find(p.tiles.front());
                if (tit == w.tiles.end())
                    continue;
                const bool is_land = province_kind_of(w, p) == province_kind::land;
                const auto own_nat = w.tile_to_nation.find(p.tiles.front());
                const entity_id own_nation =
                    (own_nat == w.tile_to_nation.end()) ? null_entity : own_nat->second;
                // BL-1150: no settled verdict is read — the settlement lock
                // (BL-849) retired, so a neighbour across the settled line was
                // always somewhere to go.
                for (int s = 0; s < 6; ++s)
                {
                    const auto c =
                        hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, s);
                    if (c.gy < 0 || c.gy >= gh)
                        continue;
                    int nx = c.gx % gw;
                    if (nx < 0)
                        nx += gw;
                    const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                    if (n == null_entity)
                        continue;
                    const auto nit = w.tiles.find(n);
                    // BL-516: "somewhere to go" means a neighbour IN THE SAME
                    // DOMAIN. A one-tile island's sea neighbours are no more
                    // available to it than they ever were, and a one-tile pond
                    // cannot be absorbed into the shore.
                    if (nit == w.tiles.end()
                        || !domain_matches(nit->second.substrate, province_kind_of(w, p)))
                        continue;
                    // BL-611: on land, "somewhere to go" also means the same
                    // nation — a foreign neighbour was never available.
                    if (is_land)
                    {
                        const auto nn = w.tile_to_nation.find(n);
                        const entity_id n_nation =
                            (nn == w.tile_to_nation.end()) ? null_entity : nn->second;
                        if (n_nation != own_nation)
                            continue;
                    }
                    ++not_islands;
                    break;
                }
            }
            std::printf("        %zu one-tile provinces survive, all with nowhere to go: %s\n",
                        singles, not_islands == 0 ? "yes" : "NO");
            check(not_islands == 0,
                  "P5d every surviving one-tile province had NOWHERE TO GO (no same-domain,"
                  " and on-land same-nation, neighbour; the settled line is no bar, BL-1150)");
        }
    }

    // P6 — determinism: recomputing from the stored seed reproduces the
    // partition exactly. The replay guard — and, since BL-623 (provinces
    // before roads), the guard of the two-call generation shape: the world
    // recomputed from here carries stamped roads and post-partition anchor
    // foundings, and the fill must reproduce anyway, because the road field is not
    // an input and `province_anchor` centres are seed-skipped. The homeworld's
    // early partition and the end-of-generation rebuild agree by exactly this
    // property.
    {
        world w2 = w;
        build_province_partition(w2, part.seed);
        bool same = w2.provinces.provinces.size() == part.provinces.size();
        if (same)
            for (std::size_t i = 0; i < part.provinces.size(); ++i)
                if (w2.provinces.provinces[i].id != part.provinces[i].id
                    || w2.provinces.provinces[i].body != part.provinces[i].body
                    || w2.provinces.provinces[i].tiles != part.provinces[i].tiles)
                    same = false;
        if (!same)
        {
            std::printf("        DIAG: %zu vs %zu provinces\n", part.provinces.size(),
                        w2.provinces.provinces.size());
            const std::size_t n = std::min(part.provinces.size(), w2.provinces.provinces.size());
            std::size_t shown = 0;
            for (std::size_t i = 0; i < n && shown < 5; ++i)
            {
                const province& a = part.provinces[i];
                const province& b = w2.provinces.provinces[i];
                if (a.id == b.id && a.body == b.body && a.tiles == b.tiles)
                    continue;
                std::printf("        DIAG [%zu] id %u/%u body %u/%u size %zu/%zu\n", i,
                            a.id, b.id, a.body, b.body, a.tiles.size(), b.tiles.size());
                ++shown;
            }
        }
        check(same, "P6  recompute from the stored seed reproduces the partition exactly");
    }

    // P7 — a different seed produces a different partition. The fill is
    // otherwise a pure function of terrain, so this is what proves
    // k_province_edge_jitter keeps the seed load-bearing rather than decorative.
    {
        world w3 = w;
        build_province_partition(w3, part.seed ^ 0xABCDEF01u);
        bool differs = w3.provinces.provinces.size() != part.provinces.size();
        if (!differs)
            for (std::size_t i = 0; i < part.provinces.size(); ++i)
                if (w3.provinces.provinces[i].tiles != part.provinces[i].tiles)
                {
                    differs = true;
                    break;
                }
        check(differs, "P7  a different seed yields a different partition");
    }

    // -----------------------------------------------------------------------
    // P8 — THE IDENTITY CONTRACT (BL-515). This row REPLACES the block-derived
    // rows the 3x3 partition carried: the old id layout was
    // `body_rank | block_raster_index | component`, and P8 used to recover a
    // body's block offset and count tiles sitting outside their base block.
    // That scheme is superseded — an id is now DERIVED FROM THE LOWEST MEMBER
    // TILE and nothing else — so the old row is not merely stale, it has no
    // subject. What replaces it asserts the new contract directly.
    // -----------------------------------------------------------------------
    {
        bool derived = true, unique = true, nonzero = true, sorted_members = true;
        std::unordered_map<uint32_t, int> id_seen;
        for (const province& p : part.provinces)
        {
            if (p.tiles.empty())
                continue;
            const entity_id lowest = *std::min_element(p.tiles.begin(), p.tiles.end());
            if (p.id != lowest)
                derived = false;
            if (p.tiles.front() != lowest)
                sorted_members = false;
            if (p.id == 0)
                nonzero = false;
            if (++id_seen[p.id] > 1)
                unique = false;
        }
        check(derived, "P8a every province id IS its lowest member tile (derived, not allocated)");
        check(sorted_members, "P8b member tiles are ascending, so tiles.front() == id");
        check(unique, "P8c ids are unique (a tile belongs to exactly one province)");
        check(nonzero, "P8d no id is 0 — null_entity is not a tile, so province_of's 0 is safe");
    }

    // P9 — THE SEEDS AND THE ANCHORS. Provinces GROW FROM POPULATION CENTRES
    // (Ben, 2026-08-21), so every centre must sit in a province — and since
    // BL-611 (province centre anchor, superseding "one seed each": at
    // demography-derived density two centres legitimately share a province
    // through singleton absorption, and the anchor-founding pass adds one to
    // every pocket the fill left) EVERY land province on a settled body holds
    // at least one centre, and the ANCHOR — the highest summed scale, ties to
    // the lowest tile id — decides the province's nation, agreeing with the
    // tile-derived plurality by construction (the nation-locked fill).
    {
        std::map<entity_id, int> centre_tile_scale;
        // SEEDS ONLY, kept separate (BL-611). `build_province_partition` skips a
        // centre flagged `province_anchor` when it gathers its seed set — such a
        // centre was FOUNDED AFTER the partition shipped, to anchor a pocket the
        // fill left over, so its province's size owes nothing to its scale. P9c
        // asks about SEED STRENGTH, so it must ask over the seed set the
        // partition actually used; every other row here wants all centres.
        std::map<entity_id, int> seed_tile_scale;
        std::size_t anchor_foundings = 0;
        for (const auto& [cid, tid] : w.population_centre_tile)
        {
            const auto pit = w.population_centres.find(cid);
            if (pit == w.population_centres.end())
                continue;
            centre_tile_scale[tid] += pit->second.scale;
            if (pit->second.province_anchor)
                ++anchor_foundings;
            else
                seed_tile_scale[tid] += pit->second.scale;
        }

        // Which bodies are SETTLED (hold any centre) — the anchor rule is a
        // settled-land rule; an unsettled body's land keeps the hinterland.
        std::set<entity_id> settled_bodies;
        for (const auto& [tid, scale] : centre_tile_scale)
        {
            (void)scale;
            const auto tit = w.tiles.find(tid);
            if (tit != w.tiles.end())
                settled_bodies.insert(tit->second.body);
        }

        bool                        all_placed = true;
        std::map<uint32_t, int>     province_centres;
        std::map<int, std::pair<int, std::size_t>> by_scale; // scale -> (count, total tiles)
        for (const auto& [tid, scale] : centre_tile_scale)
        {
            const uint32_t pid = part.province_of(tid);
            if (pid == 0)
            {
                all_placed = false;
                continue;
            }
            ++province_centres[pid];
            (void)scale;
        }
        // RE-SCOPED (BL-1133): P9c reads each COVERED-land province ONCE, by its
        // ANCHOR's scale — the highest summed seed-centre scale standing in it,
        // ties to the lowest tile — rather than once per seed centre. On
        // covered land half the centres can share a province (a centre hemmed
        // to its own tile by a larger one's reach is absorbed into it), so a
        // per-seed read would credit every hemmed village with the metropolis
        // province that swallowed it: the question is what a centre of each
        // scale DRAWS, and that is the province it anchors. Anchor foundings
        // anchor uncentred islands, not a seed's reach, and stay out of it.
        std::vector<std::size_t> seeded_sizes_by_anchor[6];
        for (const province& p : part.provinces)
        {
            if (province_kind_of(w, p) != province_kind::land || !covered_bodies.count(p.body))
                continue;
            int anchor_scale = 0;
            for (const entity_id tid : p.tiles)
            {
                const auto sit = seed_tile_scale.find(tid);
                if (sit != seed_tile_scale.end() && sit->second > anchor_scale)
                    anchor_scale = sit->second;
            }
            if (anchor_scale == 0)
                continue; // an uncentred island's anchor founding — G1's subject
            const int bucket = std::clamp(anchor_scale, 1, 5);
            auto& row = by_scale[bucket];
            ++row.first;
            row.second += p.tiles.size();
            seeded_sizes_by_anchor[bucket].push_back(p.tiles.size());
        }
        check(all_placed, "P9a every population-centre tile belongs to a province");

        // A1 — every land province on a settled body holds >= 1 centre.
        // A2 — the anchor's nation IS the tile-derived plurality nation, and
        //      IS the stored province_holder (BL-611: the centre decides).
        // A3 — no water province holds a centre (water is never settled).
        {
            std::size_t land_on_settled = 0, unanchored = 0, shared = 0;
            std::size_t anchor_mismatch = 0, holder_mismatch = 0, water_with_centre = 0;
            for (std::size_t i = 0; i < part.provinces.size(); ++i)
            {
                const province& p = part.provinces[i];
                const province_kind k = province_kind_of(w, p);

                // Does any centre stand here, and which tile anchors it?
                entity_id anchor       = null_entity;
                int       anchor_scale = 0;
                int       centres_here = 0;
                for (const entity_id tid : p.tiles) // ascending — the contract
                {
                    const auto cit = centre_tile_scale.find(tid);
                    if (cit == centre_tile_scale.end())
                        continue;
                    ++centres_here;
                    if (cit->second > anchor_scale)
                    {
                        anchor_scale = cit->second;
                        anchor       = tid;
                    }
                }

                if (k != province_kind::land)
                {
                    if (centres_here > 0)
                        ++water_with_centre;
                    continue;
                }
                if (!settled_bodies.count(p.body))
                    continue;

                ++land_on_settled;
                if (centres_here == 0) { ++unanchored; continue; }
                if (centres_here > 1) ++shared;

                // The anchor's nation.
                const auto an = w.tile_to_nation.find(anchor);
                const entity_id anchor_nation =
                    (an == w.tile_to_nation.end()) ? null_entity : an->second;

                // The tile-derived plurality (ordered tally, ascending walk).
                std::map<entity_id, int> tally;
                for (const entity_id tid : p.tiles)
                {
                    const auto it = w.tile_to_nation.find(tid);
                    if (it != w.tile_to_nation.end())
                        ++tally[it->second];
                }
                entity_id plurality = null_entity;
                int       best      = 0;
                for (const auto& [nid, n] : tally)
                    if (n > best) { best = n; plurality = nid; }

                if (anchor_nation != plurality)
                    ++anchor_mismatch;
                if (i < w.province_holder.size()
                    && w.province_holder[i] != anchor_nation)
                    ++holder_mismatch;
            }
            std::printf("        %zu land provinces on settled bodies; %zu multi-centre,"
                        " %zu unanchored\n",
                        land_on_settled, shared, unanchored);
            check(unanchored == 0,
                  "A1  every land province on a settled body holds >= 1 population centre"
                  " (BL-611)");
            check(anchor_mismatch == 0,
                  "A2a the anchor centre's nation IS the tile-derived plurality nation"
                  " (nation-locked fill)");
            check(holder_mismatch == 0,
                  "A2b the stored province_holder IS the anchor centre's nation");
            check(water_with_centre == 0,
                  "A3  no water province holds a population centre (water domains unchanged)");
        }

        // G — A PROVINCE IS ITS CENTRE'S GROUND (Ben, 2026-09-26; BL-1133). On
        // covered land the centre fill runs until its nation's land is covered,
        // across the settled line as well as within it (BL-1150), so:
        //
        //   G1  every covered-land province resting on an ANCHOR FOUNDING alone
        //       is an UNCENTRED ISLAND — asserted on the shipped partition,
        //       re-derived from tiles and nations: no tile of it touches land
        //       of its own nation outside it, whatever either side's settled
        //       verdict. (If one did, that ground belongs to a province some
        //       centre reached, and the fill would have reached this one too.)
        //       RE-SCOPED by BL-1150: it used to exempt a neighbour across the
        //       settled line, which the retired settlement lock kept apart.
        //   G2  the ledger, asserted: anchor-only provinces == anchor foundings
        //       == the partition's uncentred islands; and every seeded centre
        //       tile on covered land heads a province of its own except the
        //       ones absorbed as one-tile singletons — seeded provinces == seed
        //       tiles - centre singletons absorbed. That is "provinces =
        //       centres" stated with its one counted exception.
        {
            std::size_t anchor_only = 0, not_island = 0, seeded_provinces = 0, seed_tiles = 0;
            for (const auto& [tid, scale] : seed_tile_scale)
            {
                (void)scale;
                const auto tit = w.tiles.find(tid);
                if (tit != w.tiles.end() && covered_bodies.count(tit->second.body)
                    && domain_matches(tit->second.substrate, province_kind::land))
                    ++seed_tiles;
            }
            for (const province& p : part.provinces)
            {
                if (province_kind_of(w, p) != province_kind::land
                    || !covered_bodies.count(p.body))
                    continue;
                bool seeded = false, any_centre = false;
                for (const entity_id tid : p.tiles)
                {
                    if (seed_tile_scale.count(tid)) seeded = true;
                    if (centre_tile_scale.count(tid)) any_centre = true;
                }
                if (seeded) { ++seeded_provinces; continue; }
                if (!any_centre)
                    continue; // A1's failure, not G's
                ++anchor_only;
                const auto nat = w.tile_to_nation.find(p.tiles.front());
                const entity_id own_nation =
                    (nat == w.tile_to_nation.end()) ? null_entity : nat->second;
                const auto& grid = grids.at(p.body);
                const int   gw   = dims.at(p.body).first;
                const int   gh   = dims.at(p.body).second;
                bool touches = false;
                for (const entity_id t : p.tiles)
                {
                    const auto tit = w.tiles.find(t);
                    if (tit == w.tiles.end())
                        continue;
                    for (int s = 0; s < 6 && !touches; ++s)
                    {
                        const auto c =
                            hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, s);
                        if (c.gy < 0 || c.gy >= gh)
                            continue;
                        int nx = c.gx % gw;
                        if (nx < 0)
                            nx += gw;
                        const entity_id n = grid[static_cast<std::size_t>(c.gy) * gw + nx];
                        if (n == null_entity || part.province_of(n) == p.id)
                            continue;
                        const auto nit = w.tiles.find(n);
                        if (nit == w.tiles.end()
                            || !domain_matches(nit->second.substrate, province_kind::land))
                            continue;
                        const auto nn = w.tile_to_nation.find(n);
                        const entity_id n_nation =
                            (nn == w.tile_to_nation.end()) ? null_entity : nn->second;
                        if (n_nation != own_nation)
                            continue;
                        touches = true; // BL-1150: whatever the settled verdict
                    }
                    if (touches)
                        break;
                }
                if (touches)
                    ++not_island;
            }

            world                     wg = w;
            province_absorption_stats sg;
            build_province_partition(wg, part.seed, &sg);
            std::printf("        covered land: %zu seed-centre tiles head %zu provinces (%d hemmed"
                        " centre singletons absorbed); %zu rest on an anchor founding (%d uncentred"
                        " islands, %zu anchor foundings)\n",
                        seed_tiles, seeded_provinces, sg.covered_centre_singletons_absorbed,
                        anchor_only, sg.uncentred_regions, anchor_foundings);
            // RE-SCOPED by BL-1382 (the normalising pass, Ben 2026-10-18): a
            // piece the pass split off with no seed centre in it also rests on
            // an anchor founding alone, and it DOES touch its nation's land (it
            // was cut from a province). So G1 counts the non-islands and holds
            // them to the pass's own count of such pieces, and G2's ledger
            // gains the pass's two terms: unseeded pieces among the anchor
            // foundings, and the seeded-province delta its merges and splits
            // make.
            std::printf("        normalising pass: %d anchor-only provinces touch their nation's land"
                        " (split pieces: %d unseeded)\n",
                        static_cast<int>(not_island), sg.norm_unseeded_pieces);
            check(!covered_bodies.empty() && not_island == static_cast<std::size_t>(sg.norm_unseeded_pieces),
                  "G1  every covered-land province on an anchor founding alone is an UNCENTRED"
                  " ISLAND (touches no land of its own nation outside itself, across the settled"
                  " line or not; BL-1150) or a piece the normalising pass split off (BL-1382)");
            check(anchor_only == anchor_foundings
                      && anchor_only == static_cast<std::size_t>(sg.uncentred_regions + sg.norm_unseeded_pieces)
                      && static_cast<long long>(seeded_provinces)
                                 + sg.covered_centre_singletons_absorbed - sg.norm_seeded_delta
                             == static_cast<long long>(seed_tiles),
                  "G2  the fill's ledger: anchor foundings == uncentred islands + unseeded split"
                  " pieces, and seeded provinces == seed-centre tiles - hemmed singletons absorbed"
                  " + the normalising pass's seeded delta");
        }

        std::printf("        %zu anchor foundings excluded (not seeds, BL-611)\n",
                    anchor_foundings);
        std::printf("        covered-land province size by ANCHOR scale (n@mean, median/p90/max):");
        for (const auto& [scale, row] : by_scale)
        {
            std::vector<std::size_t> v = seeded_sizes_by_anchor[scale];
            std::sort(v.begin(), v.end());
            const std::size_t n = v.size();
            std::printf(" s%d:%d@%.2f(%zu/%zu/%zu)", scale, row.first,
                        row.first ? double(row.second) / double(row.first) : 0.0,
                        n ? v[n / 2] : 0,
                        n ? v[std::min(n - 1, static_cast<std::size_t>(0.9 * double(n)))] : 0,
                        n ? v.back() : 0);
        }
        std::printf("\n");

        // P9c — SEED STRENGTH SCALES WITH CENTRE SCALE (ruling 1), RE-SCOPED by
        // BL-1133. The budget that used to carry it (7 tiles at scale 1 to 12 at
        // scale 5) is gone; the WEIGHT ON REACH carries it now (NR-953: a
        // centre's scale divides its step cost, so a metropolis reaches five
        // times as far over the same ground). The claim is unchanged — the mean
        // province of the largest anchor scale present must beat the mean of the
        // smallest — and it is read over covered-land provinces by their
        // ANCHOR's scale (see above for why not per seed).
        //
        // WHEN THIS IS RED, READ THE SCALE ROW ABOVE IT. The top bucket is often
        // a handful of centres, so one terrain-boxed metropolis can invert the
        // comparison; a large centre also stands in a denser neighbourhood, so
        // competition can take back what the weight grants. Whether that is a
        // fault of the weight is a design call, not a threshold this harness may
        // invent: the row stays asserted so the question stays visible.
        if (by_scale.size() >= 2)
        {
            const auto& lo = *by_scale.begin();
            const auto& hi = *by_scale.rbegin();
            const double lo_mean = lo.second.first
                                       ? double(lo.second.second) / double(lo.second.first) : 0.0;
            const double hi_mean = hi.second.first
                                       ? double(hi.second.second) / double(hi.second.first) : 0.0;
            if (hi_mean <= lo_mean)
                std::printf("        scale %d (n=%d, mean %.2f) does not beat scale %d"
                            " (n=%d, mean %.2f) — see P9c's note\n",
                            hi.first, hi.second.first, hi_mean,
                            lo.first, lo.second.first, lo_mean);
            check(hi_mean > lo_mean,
                  "P9c a larger centre draws a larger province (the weight on reach, NR-953;"
                  " covered land, by the anchor's scale)");
        }
        else
            std::printf("        (P9c skipped — only one centre scale present)\n");
    }

    // -----------------------------------------------------------------------
    // C — THE COST MODEL, MEASURED. This section is the PINNING INSTRUMENT for
    // the two coefficients province.hpp says are pinned by measurement, and it
    // reports them on every run so either can be re-pinned without new tooling
    // (BL-463's discipline, BL-513's precedent).
    //
    //   C1  the adjacent-land |dh| distribution, and the k_province_height_cost
    //       it implies under the pinning rule: a gradient at the 90th
    //       percentile of steepness costs the same to cross as a river.
    //   C2  does the cost model actually draw the borders Ben ruled? Border
    //       share by edge class — river, steep, plain. A river that divides
    //       shows up as river edges being borders MORE often than plain ones,
    //       and a steep edge likewise. The roaded class (C2c) RETIRED with
    //       BL-623 (provinces before roads): roads are no longer a partition
    //       input, and measuring them against a partition drawn before they
    //       existed would report a settlement-clustering confound, not a rule.
    // -----------------------------------------------------------------------
    std::printf("\nC — the cost model, measured\n");
    float p90_dh = 0.0f;
    {
        // The pin is quoted over a SEED SWEEP, not one world: relief varies by
        // seed, and a coefficient pinned on a single world is pinned on an
        // accident. The primary world's own edges go in first, then six seeds.
        std::vector<float> dh;
        for (const land_edge& e : edges)
            dh.push_back(e.dh);
        std::size_t sweep_edges = 0;
        for (int sd = 0; sd < 6; ++sd)
        {
            world_params wp;
            wp.seed = static_cast<uint32_t>(sd);
            world sw = make_hard_coded_world(no_prehistory(wp));
            std::map<entity_id, std::vector<entity_id>> sg;
            std::map<entity_id, std::pair<int, int>>    sd_dims;
            for (const auto& [bid, bc] : sw.bodies)
            {
                sg[bid]      = body_tile_grid(sw, bid);
                sd_dims[bid] = { bc.grid_width, bc.grid_height };
            }
            const auto se = collect_land_edges(sw, sg, sd_dims);
            sweep_edges += se.size();
            for (const land_edge& e : se)
                dh.push_back(e.dh);
        }
        std::printf("  C0  sweep: %zu adjacent land edges over 6 seeds (+%zu on the primary"
                    " world)\n",
                    sweep_edges, edges.size());
        std::sort(dh.begin(), dh.end());

        double sum = 0.0;
        for (const float v : dh)
            sum += v;
        const auto pct = [&dh](double q) {
            if (dh.empty())
                return 0.0f;
            std::size_t i = static_cast<std::size_t>(q * double(dh.size()));
            if (i >= dh.size())
                i = dh.size() - 1;
            return dh[i];
        };
        const float p50 = pct(0.50), p90 = pct(0.90), p99 = pct(0.99);
        p90_dh = p90;

        std::printf("  C1  %zu edges pooled | mean |dh| %.4f  p50 %.4f  p90 %.4f  p99 %.4f\n",
                    dh.size(), dh.empty() ? 0.0 : sum / double(dh.size()), p50, p90, p99);
        std::printf("      implied k_province_height_cost = %d / p90 = %.1f  (shipped: %d)\n",
                    k_province_river_edge_cost,
                    p90 > 0.0f ? double(k_province_river_edge_cost) / double(p90) : 0.0,
                    k_province_height_cost);
        check(p90 > 0.0f, "C1  the retained heightmap carries real relief (BL-517)");
    }

    {
        struct tally { std::size_t n = 0, border = 0; };
        // BL-1156 (a river divides its banks; Ben, 2026-10-01, NR-962 B): the
        // river edge C2a asserts is the CROSSING — a step onto or off a course
        // sideways (one end a course tile, the step not along the flow), the
        // step the cost model charges. `river` (ALONG a course, the river bit)
        // is reported beside it. Plain ground is neither, and below p90.
        struct classes { tally river, cross, steep, plain, all; };
        classes pooled;
        std::map<entity_id, classes> by_body; // ordered: the rows print in body order
        for (const land_edge& e : edges)
        {
            const bool is_border = part.province_of(e.a) != part.province_of(e.b);
            const bool cross     = !e.river && (w.tiles.at(e.a).river_edges != 0
                                                || w.tiles.at(e.b).river_edges != 0);
            const auto bump      = [&](tally& t) { ++t.n; if (is_border) ++t.border; };
            classes& b = by_body[w.tiles.at(e.a).body];
            for (classes* c : { &pooled, &b })
            {
                bump(c->all);
                if (e.river)                   bump(c->river);
                if (cross)                     bump(c->cross);
                if (e.dh >= p90_dh)            bump(c->steep);
                if (!e.river && !cross && e.dh < p90_dh) bump(c->plain);
            }
        }
        const auto pctf = [](const tally& t) {
            return t.n ? 100.0 * double(t.border) / double(t.n) : 0.0;
        };
        std::printf("  C2  border share by edge class — all %.2f%% (%zu edges)\n",
                    pctf(pooled.all), pooled.all.n);
        std::printf("      pooled over bodies (REPORTED): crossing %6.2f%% (%zu)   along %6.2f%% (%zu)"
                    "   steep(>=p90) %6.2f%% (%zu)   plain %6.2f%% (%zu)\n",
                    pctf(pooled.cross), pooled.cross.n, pctf(pooled.river), pooled.river.n,
                    pctf(pooled.steep), pooled.steep.n, pctf(pooled.plain), pooled.plain.n);

        // The two claims the ruling makes about what a boundary IS, asserted
        // LIKE FOR LIKE: on every body carrying the edge class, against the
        // plain ground OF THAT BODY. RE-SCOPED with BL-1150 (a centre's fill
        // crosses the settled line), which exposed that the pooled comparison
        // mixed province grains: the covered home body (the only body with
        // rivers, its land drawn by a few hundred unbounded centre provinces)
        // against the hinterland bodies' 7-12 tile provinces, whose small
        // provinces make most plain edges borders. Measured on the primary
        // world: pooled river 44.52% vs plain 36.83% before BL-1150 and 14.92%
        // vs 30.40% after — a "failure" that is the plain denominator moving to
        // other bodies, while on the home body itself rivers divide both
        // before (44.52% vs 27.73%) and after (14.92% vs 12.13%). The per-body
        // claim is the ruling's (a river edge, other things equal, is the
        // likelier border); the pooled line stays printed. C2c (a road binds)
        // RETIRED with BL-623: roads are laid after the partition and are not
        // an input to it.
        std::size_t river_bodies = 0, steep_bodies = 0;
        bool        rivers_divide = true, slopes_divide = true;
        for (const auto& [bid, c] : by_body)
        {
            std::printf("      body %u%s: crossing %6.2f%% (%zu)   along %6.2f%% (%zu)   steep %6.2f%%"
                        " (%zu)   plain %6.2f%% (%zu)\n",
                        bid, covered_bodies.count(bid) ? " (covered)" : "", pctf(c.cross),
                        c.cross.n, pctf(c.river), c.river.n, pctf(c.steep), c.steep.n,
                        pctf(c.plain), c.plain.n);
            if (c.cross.n > 0)
            {
                ++river_bodies;
                // Against plain ground AND against the step along the course.
                // The second is the control: both classes touch a course, so
                // both share the confound that centres stand on rivers, and only
                // the cost model's geometry separates them (BL-1156: at river
                // cost 0 a crossing is a border no more often than travel along).
                if (!(pctf(c.cross) > pctf(c.plain)) || !(pctf(c.cross) > pctf(c.river)))
                    rivers_divide = false;
            }
            if (c.steep.n > 0)
            {
                ++steep_bodies;
                if (!(pctf(c.steep) > pctf(c.plain)))
                    slopes_divide = false;
            }
        }
        // REPORTED (BL-1150 review): the share of each class lying ON THE
        // SETTLED LINE (one side in `w.tile_settled`, the other not), per body
        // that has any. The line BL-849's retired lock drew a border along, so
        // a class that sits on it more often was bordered more often by the
        // lock rather than by its own edge cost.
        {
            std::map<entity_id, std::array<std::size_t, 4>> on_line; // river n/on, plain n/on
            for (const land_edge& e : edges)
            {
                const bool line = (w.tile_settled.count(e.a) != 0) != (w.tile_settled.count(e.b) != 0);
                auto& row = on_line[w.tiles.at(e.a).body];
                if (e.river) { ++row[0]; if (line) ++row[1]; }
                if (!e.river && e.dh < p90_dh) { ++row[2]; if (line) ++row[3]; }
            }
            for (const auto& [bid, row] : on_line)
            {
                if (row[1] + row[3] == 0)
                    continue;
                const double rp = row[0] ? 100.0 * double(row[1]) / double(row[0]) : 0.0;
                const double pp = row[2] ? 100.0 * double(row[3]) / double(row[2]) : 0.0;
                std::printf("      body %u on the settled line (REPORTED): river %.2f%% (%zu of %zu)"
                            "   plain %.2f%% (%zu of %zu)   ratio %.2f\n",
                            bid, rp, row[1], row[0], pp, row[3], row[2], pp > 0.0 ? rp / pp : 0.0);
            }
        }
        check(river_bodies > 0 && rivers_divide,
              "C2a on every body with rivers, a step across a course is a border more often than"
              " that body's plain ground and than a step along the course (a river divides its"
              " banks, BL-1156; like for like)");
        check(steep_bodies > 0 && slopes_divide,
              "C2b on every body with steep edges, a steep edge is a border more often than"
              " that body's plain ground (elevation divides; like for like since BL-1150)");
    }

    // -----------------------------------------------------------------------
    // D — THE SIZE DISTRIBUTION ACROSS SEEDS. REPORTED, not engineered. Organic
    // borders are meant to be irregular, so this table is a description of what
    // the cost model produced, and the ONLY size assertion it carries is the
    // HARD CAP of 20 (Ben, 2026-08-21, NR-438) — the 12-tile figure is a
    // preference and is reported, not asserted. The 3x3 block partition it replaces measured, over these same 6
    // seeds: 21,161 provinces, mean 9.11, 97.90% in the 7-12 band, 109 under
    // the floor (all true islands) and 336 over. That comparison is the honest
    // way to report what changed; it is NOT a target to match, and the cost
    // weights must not be tuned to chase it.
    // -----------------------------------------------------------------------
    std::printf("\nD — LAND size distribution across seeds (soft band %zu-%zu, hard floor %zu,"
                " preferred ceiling %zu, HARD CAP %zu)\n",
                k_province_min_tiles, k_province_max_tiles, k_province_hard_min_tiles,
                k_province_max_tiles, k_province_hard_cap_tiles);
    {
        constexpr int k_seeds = 6;
        std::size_t   all_total = 0, all_in_band = 0, all_under_soft = 0, all_under_hard = 0,
                    all_over = 0;
        std::size_t   all_tiles = 0;
        std::size_t   worst_floor = 0;
        std::size_t   worst_ceiling = 0;
        bool          floor_seen = false;

        // A — SINGLETON ABSORPTION (Ben, 2026-08-21), across EVERY domain since
        // BL-516: the pass runs once per domain and the tally sums them, so the
        // ledger below balances over land, shallows and open sea together.
        // Gathered in the same sweep
        // rather than a second one, because a seed's world costs more to build
        // than everything measured off it. The partition is RECOMPUTED from its
        // own stored seed purely to read the tally out; P6 asserts that
        // recompute reproduces the partition exactly, so the numbers below
        // describe the shipped partition and not a second, different one.
        std::size_t all_singles = 0, all_absorbed = 0, all_islands = 0, all_breach = 0;
        bool        sums_ok = true;

        // RE-SCOPED (BL-1133, a province is its centre's ground): the band
        // columns, and D1/D1a beneath them, read only HINTERLAND land (a body
        // with no seed centre) — the land the band still draws. COVERED land is
        // its own line per seed, REPORTED (count, median, p90, max, the
        // uncentred islands and the hemmed singletons absorbed): nothing bounds
        // it, so no size of it is a claim.
        std::vector<std::size_t> all_covered;
        std::size_t sweep_home_p = 0, sweep_home_t = 0, sweep_off_p = 0, sweep_off_t = 0; // BL-1821
        norm_sweep               norm;
        bool                     norm_recompute_ok = true;
        std::printf("  seed | provinces |  min  max   mean | <7  <3  >44 | %% in 7-12 |"
                    " 1-tile absorbed islands breach   (band columns HINTERLAND land only; the"
                    " three singleton columns are ALL-DOMAIN, breach is land's)\n");
        for (int sd = 0; sd < k_seeds; ++sd)
        {
            world_params wp;
            wp.seed = static_cast<uint32_t>(sd);
            world sw = make_hard_coded_world(no_prehistory(wp));

            // N0 (BL-1382): the shipped partition, kept to hold the recompute to.
            const province_partition shipped = sw.provinces;

            province_absorption_stats st;
            build_province_partition(sw, sw.provinces.seed, &st);

            {
                bool same = shipped.provinces.size() == sw.provinces.provinces.size();
                for (std::size_t i = 0; same && i < shipped.provinces.size(); ++i)
                    same = shipped.provinces[i].id == sw.provinces.provinces[i].id
                           && shipped.provinces[i].tiles == sw.provinces.provinces[i].tiles;
                if (!same)
                    norm_recompute_ok = false;
            }

            std::set<entity_id> sw_covered; // re-derived as for the primary world
            for (const auto& [cid, tid] : sw.population_centre_tile)
            {
                const auto pit = sw.population_centres.find(cid);
                if (pit == sw.population_centres.end() || pit->second.province_anchor)
                    continue;
                const auto tit = sw.tiles.find(tid);
                if (tit != sw.tiles.end()
                    && domain_matches(tit->second.substrate, province_kind::land))
                    sw_covered.insert(tit->second.body);
            }
            std::vector<std::size_t> covered;

            std::size_t n = 0, tiles = 0, lo = 0, hi = 0, us = 0, uh = 0, over = 0, in_band = 0;
            bool        lo_seen = false;
            for (const province& p : sw.provinces.provinces)
            {
                // BL-516: LAND ONLY, so this table keeps measuring the thing it
                // has always measured and the pre-BL-516 rows below it stay a
                // like-for-like comparison. Water has its own table, section W.
                if (province_kind_of(sw, p) != province_kind::land)
                    continue;
                if (sw_covered.count(p.body))
                {
                    covered.push_back(p.tiles.size());
                    continue;
                }
                const std::size_t sz = p.tiles.size();
                ++n;
                tiles += sz;
                if (!lo_seen || sz < lo) { lo = sz; lo_seen = true; }
                if (sz > hi) hi = sz;
                if (sz < k_province_min_tiles)       ++us;
                if (sz < k_province_hard_min_tiles)  ++uh;
                if (sz > k_offworld_province_max_tiles) ++over; // BL-1821: the off-world cap
                if (sz >= k_province_min_tiles && sz <= k_province_max_tiles) ++in_band;
            }
            for (const province& p : sw.provinces.provinces) // BL-1821: D1's means, every domain
            {
                if (p.body == sw.home_body) { ++sweep_home_p; sweep_home_t += p.tiles.size(); }
                else                        { ++sweep_off_p;  sweep_off_t  += p.tiles.size(); }
            }
            std::printf("  %4d | %9zu | %4zu %4zu %6.2f | %3zu %3zu %4zu | %6.2f%% |"
                        " %6d %8d %7d %6d\n",
                        sd, n, lo, hi, n ? double(tiles) / double(n) : 0.0, us, uh, over,
                        n ? 100.0 * double(in_band) / double(n) : 0.0, st.singletons_before,
                        st.absorbed, st.true_islands,
                        st.over_ceiling_by_domain[static_cast<std::size_t>(province_kind::land)]);
            {
                std::sort(covered.begin(), covered.end());
                const std::size_t c = covered.size();
                std::printf("       covered land: %zu provinces, median %zu p90 %zu max %zu;"
                            " %d uncentred islands, %d hemmed centre singletons absorbed\n",
                            c, c ? covered[c / 2] : 0,
                            c ? covered[std::min(c - 1, static_cast<std::size_t>(0.9 * double(c)))]
                              : 0,
                            c ? covered.back() : 0, st.uncentred_regions,
                            st.covered_centre_singletons_absorbed);
                all_covered.insert(all_covered.end(), covered.begin(), covered.end());
            }
            measure_normalising_pass(sw, st, norm);
            std::fflush(stdout);

            all_singles  += static_cast<std::size_t>(st.singletons_before);
            all_absorbed += static_cast<std::size_t>(st.absorbed);
            all_islands  += static_cast<std::size_t>(st.true_islands);
            // LAND's breach only (BL-516): D's `>12` column counts land provinces,
            // so the figure it is asserted against must be land's too. The
            // all-domain total is section W's business.
            all_breach   += static_cast<std::size_t>(
                st.over_ceiling_by_domain[static_cast<std::size_t>(province_kind::land)]);
            if (st.singletons_before != st.absorbed + st.true_islands)
                sums_ok = false;

            all_total      += n;
            all_tiles      += tiles;
            all_in_band    += in_band;
            all_under_soft += us;
            all_under_hard += uh;
            all_over       += over;
            if (!floor_seen || lo < worst_floor) { worst_floor = lo; floor_seen = true; }
            if (hi > worst_ceiling) worst_ceiling = hi;
        }

        std::printf("  ALL  | %9zu | %4zu %4zu %6.2f | %3zu %3zu %4zu | %6.2f%% |"
                    " %6zu %8zu %7zu %6zu\n",
                    all_total, worst_floor, worst_ceiling,
                    all_total ? double(all_tiles) / double(all_total) : 0.0, all_under_soft,
                    all_under_hard, all_over,
                    all_total ? 100.0 * double(all_in_band) / double(all_total) : 0.0, all_singles,
                    all_absorbed, all_islands, all_breach);
        {
            std::sort(all_covered.begin(), all_covered.end());
            const std::size_t c = all_covered.size();
            std::printf("  ALL covered land: %zu provinces, median %zu p90 %zu max %zu"
                        " (REPORTED; BL-1133 lifts the band there)\n",
                        c, c ? all_covered[c / 2] : 0,
                        c ? all_covered[std::min(c - 1, static_cast<std::size_t>(0.9 * double(c)))]
                          : 0,
                        c ? all_covered.back() : 0);
        }
        std::printf("  3x3 BASELINE (superseded, all land) |    1   18   9.11 | 109   -  336 |  97.90%%\n");
        std::printf("  BL-515 PRE-ABSORPTION (all land)    |    1   12   7.87 |6195 3008    0 |  74.71%%\n");

        // D1 — THE HARD CAP, across every seed. This is the size claim the
        // sweep asserts, and after Ben's 2026-08-21 ruling on NR-438 it is the
        // ONLY one: 12 is the preference growth clamps to, 20 is the bound
        // nothing may cross. `worst_ceiling` is the largest province over all
        // six seeds, so one number carries the whole sweep.
        // RE-SCOPED (BL-1821): the hinterland is off-world and draws the
        // off-world band, so the 20-tile cap names no land. D1 asserts that
        // band's target across the sweep instead: the off-world mean province
        // within a quarter of the homeworlds' (every domain, all seeds pooled).
        {
            const double hm = sweep_home_p ? double(sweep_home_t) / double(sweep_home_p) : 0.0;
            const double om = sweep_off_p ? double(sweep_off_t) / double(sweep_off_p) : 0.0;
            std::printf("  worst-case HINTERLAND province across %d seeds: %zu tiles (off-world cap %zu);"
                        " off-world mean %.2f against the homeworlds' %.2f\n",
                        k_seeds, worst_ceiling, k_offworld_province_max_tiles, om, hm);
            check(all_total > 0 && hm > 0.0 && om >= 0.75 * hm && om <= 1.25 * hm,
                  "D1  across every seed, the off-world mean province is within a quarter of the"
                  " homeworld's (BL-1821)");
        }

        // D1a — the accounting identity, kept separate from the cap so growth's
        // own clamp is still proven on its own terms. Absorption is the ONLY
        // licensed route past the preference: a survivor already at 12 that takes
        // in a singleton ships at 13, because the alternative is to choose a
        // costlier neighbour, which contradicts the cheapest-edge rule absorption
        // is defined by. If growth itself ever leaks past 12, `all_over` outruns
        // the breach count and this fails.
        check(all_over <= all_breach,
              "D1a no HINTERLAND (off-world) land province exceeds the off-world growth cap except"
              " where absorption breached it (BL-1821)");

        // D1b — "rare", REPORTED and never asserted. Ben ruled that over-12 is
        // "permitted in rare cases" without naming what rare is, and inventing a
        // threshold here would be inventing the half of the rule he declined to
        // state. So the sweep prints the share and leaves the judgement with him.
        std::printf("  over the off-world cap %zu: %zu of %zu provinces (%.2f%%) — REPORTED, not"
                    " asserted\n",
                    k_offworld_province_max_tiles, all_over, all_total,
                    all_total ? 100.0 * double(all_over) / double(all_total) : 0.0);

        // A1 — the absorption ledger balances. Every size-1 province that
        // existed is accounted for exactly once: absorbed, or kept as a true
        // island (no land neighbour, so nothing to absorb into).
        //
        // WHEN THIS IS RED, READ THE REMAINDER LINE FIRST. `province.hpp`'s
        // `province_absorption_stats` states the identity as two-way, and the
        // pass has a THIRD outcome it does not count: a pass-0 singleton that
        // another singleton chose as its cheapest neighbour GREW, so it was
        // never absorbed and is no longer an island. The ledger is short by
        // exactly that population. This is an accounting gap in the tally, not
        // a defect in the partition — nothing else in the harness moves with
        // it. Closing it needs a third counter in `province_absorption_stats`,
        // incremented in `province.cpp` where the chosen neighbour still holds
        // one tile; the identity then reads
        // `singletons_before == absorbed + true_islands + grew_by_absorbing`.
        if (!sums_ok)
            std::printf("        ledger short by %zu of %zu singletons — see A1's note:"
                        " a singleton that BECAME AN ABSORBER is neither absorbed nor an"
                        " island, and the tally counts no third outcome\n",
                        all_singles - (all_absorbed + all_islands), all_singles);
        check(sums_ok, "A1  every size-1 province was absorbed or is a true island");
        // A2 — the pass finished. No singleton survives that had somewhere to go.
        check(all_singles == 0 || all_absorbed > 0,
              "A2  the absorption pass ran and absorbed (the ruling had an effect)");
        // D2 — the partition covers every seed's land, so the mean is a real
        // statistic and not an artefact of a body that failed to partition.
        check(all_total > 0 && all_tiles > 0, "D2  every seed produced a non-empty partition");

        // N — THE NORMALISING PASS (Ben, 2026-10-18; BL-1382; PROVINCES.md
        // § The normalising pass), across the same six seeds. The BEFORE is the
        // fill's own partition, rebuilt with the pass switched off (an
        // instrument only); the AFTER is the shipped one. SETTLED land only:
        // covered land, less the uncentred islands.
        print_normalising_summary(norm);
        check(norm_recompute_ok,
              "N0  on every seed, a recompute from the stored seed reproduces the shipped"
              " (normalised) partition exactly — the pass is a pure function, and the villages"
              " it causes are seed-skipped");
        check(norm.unanchored == 0,
              "N1  every settled land province holds a population centre once the split pieces'"
              " villages are founded (ensure_province_anchor_centres)");
        check(norm.after_over == norm.indivisible && norm.after_under == norm.no_target,
              "N2  every settled land province sits inside its band 24·f(s)-100·f(s) save the"
              " counted exceptions (INDIVISIBLE above, NO TARGET below)");
        check(norm.under_with_target == 0,
              "N3  no province left under its floor had a merge target (re-derived: a same-nation"
              " settled neighbour the merge would not push over its ceiling)");
        check(norm.cross_nation == 0,
              "N4  no settled land province spans two nations after the pass");
        check(norm.splits > 0 && norm.merges > 0,
              "N5  the pass ran: it split and it merged (the ruling had an effect)");

        // N6 — the same claims on ONE WORLD WITH ITS HISTORY ON (the sweep above
        // is no-prehistory, as the rest of this harness is). Between the
        // homeworld's pre-road partition and the canonical rebuild at the end
        // of generation run roads, firms and the finish's construction; the
        // pass must still be reproduced there, and every piece's village must
        // still stand in its piece.
        {
            world pw = make_hard_coded_world(world_params{});
            const province_partition  shipped_p = pw.provinces;
            province_absorption_stats pst;
            build_province_partition(pw, pw.provinces.seed, &pst);
            bool same = shipped_p.provinces.size() == pw.provinces.provinces.size();
            for (std::size_t i = 0; same && i < shipped_p.provinces.size(); ++i)
                same = shipped_p.provinces[i].id == pw.provinces.provinces[i].id
                       && shipped_p.provinces[i].tiles == pw.provinces.provinces[i].tiles;
            norm_sweep pn;
            std::printf("  N6  history-on world (default params):\n");
            measure_normalising_pass(pw, pst, pn);
            print_dist("       BEFORE:", pn.before);
            print_dist("       AFTER: ", pn.after);
            check(same && pn.unanchored == 0 && pn.after_over == pn.indivisible
                      && pn.after_under == pn.no_target && pn.under_with_target == 0 && pn.cross_nation == 0,
                  "N6  on a history-on world the shipped partition is the recompute, every settled"
                  " province is anchored and inside its band save the counted exceptions");
        }
    }

    // -----------------------------------------------------------------------
    // W — THE WATER BANDS (BL-516). Ben, 2026-08-21: "We can also draw provinces
    // over the ocean, using 3-12 size coastal tile provinces. Ocean provinces
    // should be much larger, but not larger than say 80 tiles."
    //
    // The rows follow P5a's split exactly, because the same two jobs need
    // keeping apart. Coastal water inherits land's pair (preference 12, HARD CAP
    // 20 — asserted). Open ocean has ONE number, the 80 Ben named, and it is the
    // clamp GROWTH obeys; no separate sea hard cap exists, because inventing one
    // would invent a threshold nobody chose. So what carries the 80 is the exact
    // identity — every tile above it arrived by singleton absorption, never by
    // growth — which is a stronger claim than a headroom bound, and everything
    // else here is REPORTED.
    // -----------------------------------------------------------------------
    std::printf("\nW — water province bands (coastal %zu-%zu pref, hard cap %zu; open ocean"
                " growth clamp %zu)\n",
                k_province_hard_min_tiles, k_province_max_tiles, k_province_hard_cap_tiles,
                k_sea_province_max_tiles);
    {
        constexpr int k_seeds = 6;
        std::size_t   over_pref[3] = { 0, 0, 0 };     ///< provinces over the domain preference
        std::size_t   excess_by_kind[3] = { 0, 0, 0 };   ///< tiles over it
        std::size_t   absorbed_by_kind[3] = { 0, 0, 0 }; ///< how many absorption put there
        std::size_t   grand_n[3] = { 0, 0, 0 }, grand_tiles[3] = { 0, 0, 0 };
        std::size_t   grand_hi[3] = { 0, 0, 0 };
        std::size_t   at_clamp = 0; ///< open-ocean provinces sitting EXACTLY on the 80
        // Buckets over the ocean band, so the shape under the clamp is visible
        // without anyone having to pick a threshold to describe it.
        std::size_t   ocean_bucket[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };

        std::printf("  seed |     domain     | provinces |  min  max   mean | over pref\n");
        for (int sd = 0; sd < k_seeds; ++sd)
        {
            world_params wp;
            wp.seed = static_cast<uint32_t>(sd);
            world sw = make_hard_coded_world(no_prehistory(wp));
            province_absorption_stats wst;
            build_province_partition(sw, sw.provinces.seed, &wst);
            for (int ki = 1; ki <= 2; ++ki)
                absorbed_by_kind[ki] += static_cast<std::size_t>(wst.over_ceiling_by_domain[ki]);

            for (int ki = 1; ki <= 2; ++ki)
            {
                const province_kind pk = static_cast<province_kind>(ki);
                const std::size_t   pref = domain_preference(pk);
                std::size_t n = 0, tiles = 0, lo = 0, hi = 0, over = 0;
                bool        lo_seen = false;
                for (const province& p : sw.provinces.provinces)
                {
                    if (province_kind_of(sw, p) != pk)
                        continue;
                    const std::size_t sz = p.tiles.size();
                    ++n;
                    tiles += sz;
                    if (!lo_seen || sz < lo) { lo = sz; lo_seen = true; }
                    if (sz > hi) hi = sz;
                    if (sz > pref)
                    {
                        ++over;
                        excess_by_kind[ki] += sz - pref;
                    }
                    if (pk == province_kind::open_ocean)
                    {
                        if (sz == k_sea_province_max_tiles) ++at_clamp;
                        const std::size_t b = (sz - 1) / 10; // 1-10, 11-20, ... 81+
                        ocean_bucket[b < 9 ? b : 8] += 1;
                    }
                }
                std::printf("  %4d | %-14s | %9zu | %4zu %4zu %6.2f | %9zu\n", sd,
                            domain_name(pk), n, lo, hi,
                            n ? double(tiles) / double(n) : 0.0, over);
                std::fflush(stdout);

                over_pref[ki]   += over;
                grand_n[ki]     += n;
                grand_tiles[ki] += tiles;
                if (hi > grand_hi[ki]) grand_hi[ki] = hi;
            }
        }

        for (int ki = 1; ki <= 2; ++ki)
            std::printf("  ALL  | %-14s | %9zu | %4s %4zu %6.2f | %9zu\n",
                        domain_name(static_cast<province_kind>(ki)), grand_n[ki], "-",
                        grand_hi[ki],
                        grand_n[ki] ? double(grand_tiles[ki]) / double(grand_n[ki]) : 0.0,
                        over_pref[ki]);

        std::printf("  open-ocean size spread:");
        for (int b = 0; b < 9; ++b)
            std::printf(" %d-%d:%zu", b * 10 + 1, b == 8 ? 999 : (b + 1) * 10, ocean_bucket[b]);
        std::printf("\n");

        // W1 — Ben's 80, as the EXACT IDENTITY. Growth stops dead at the clamp;
        // singleton absorption can then carry a survivor past it, because the
        // alternative is to pick a costlier neighbour and contradict the
        // cheapest-edge rule absorption is defined by. So what is asserted is
        // that EVERY tile above 80 arrived that way — if growth ever leaks past
        // the clamp on its own, the two sides diverge and this fails.
        std::printf("        open ocean: %zu provinces over the %zu-tile clamp, %zu tiles of"
                    " excess, absorption accounts for %zu; %zu sit exactly ON it\n",
                    over_pref[2], k_sea_province_max_tiles, excess_by_kind[2],
                    absorbed_by_kind[2], at_clamp);
        check(excess_by_kind[2] == absorbed_by_kind[2],
              "W1  every open-ocean tile above Ben's 80-tile clamp arrived by absorption"
              " (growth's clamp holds)");

        // W2 — the shallows are on land's pair, hard cap included, so the cap
        // Ben set for a province is asserted over water as well as over land.
        std::printf("        coastal water: %zu provinces over the %zu-tile preference, %zu"
                    " tiles of excess, absorption accounts for %zu; largest %zu (hard cap"
                    " %zu)\n",
                    over_pref[1], k_province_max_tiles, excess_by_kind[1], absorbed_by_kind[1],
                    grand_hi[1], k_province_hard_cap_tiles);
        check(excess_by_kind[1] == absorbed_by_kind[1],
              "W2a every coastal-water tile above the PREFERRED ceiling arrived by absorption");
        check(grand_hi[1] <= k_province_hard_cap_tiles,
              "W2b no coastal-water province exceeds the HARD CAP (20 tiles), as on land");

        // W3 — water was actually partitioned. Guards against the whole section
        // silently measuring an empty set if the domain masks ever go wrong.
        check(grand_n[1] > 0 && grand_n[2] > 0,
              "W3  both water domains produced provinces (the sweep measured something)");
    }

    // -----------------------------------------------------------------------
    std::printf("\nS — serialisation seam\n");

    // make_hard_coded_world does not seed the genesis chapter (app.cpp's hook does),
    // so a headless world's history log is empty — and an empty log would make the
    // prefix check below cover only the 12-byte header. Push a few real-shaped
    // records first, so S1 proves no ENTRY moved, not merely that the header didn't.
    for (int i = 0; i < 4; ++i)
    {
        world_history_entry e;
        e.timestamp   = 1000 - i;
        e.topic       = (i % 2 == 0) ? history_topic::genesis : history_topic::decision;
        e.body        = w.bodies.empty() ? null_entity : w.bodies.begin()->first;
        e.corp        = null_entity;
        e.event       = "harness record " + std::to_string(i);
        e.consequence = (i == 2) ? std::string{} : "consequence " + std::to_string(i);
        w.history_log.push_back(std::move(e));
    }

    std::string legacy;
    {
        std::ostringstream os(std::ios::binary);
        legacy_write_history_log(w, os);
        legacy = os.str();
    }

    std::string current;
    {
        std::ostringstream os(std::ios::binary);
        write_history_log(w, os);
        current = os.str();
    }

    // S1 — one appender, no reorder.
    check(current.size() > legacy.size() && current.compare(0, legacy.size(), legacy) == 0,
          "S1  the pre-BL-466 stream is a byte-exact PREFIX of the current stream");
    std::printf("        legacy %zu bytes, current %zu bytes (+%zu appended)\n", legacy.size(),
                current.size(), current.size() - legacy.size());

    // S2 — a save written before this item still loads.
    {
        world             target;
        std::istringstream is(legacy, std::ios::binary);
        const bool         ok = read_history_log(target, is);
        check(ok, "S2a a pre-BL-466 stream loads (clean end-of-stream is not corruption)");
        check(ok && target.history_log.size() == w.history_log.size(),
              "S2b its history records survive the load intact");
        check(ok && target.provinces.provinces.empty(),
              "S2c it loads with an empty partition rather than garbage");
    }

    // S3 — round-trip is bit-identical.
    {
        world             target;
        std::istringstream is(current, std::ios::binary);
        const bool         ok = read_history_log(target, is);
        check(ok, "S3a the current stream reads back");

        std::ostringstream os(std::ios::binary);
        if (ok)
            write_history_log(target, os);
        check(ok && os.str() == current, "S3b write -> read -> write is bit-identical");
        check(ok && target.provinces.provinces.size() == part.provinces.size(),
              "S3c the partition survives the round trip");

        // And the derived index is rebuilt, not lost.
        bool index_ok = ok && target.provinces.tile_province.size()
                                  == part.tile_province.size();
        if (index_ok)
            for (const auto& [t, id] : part.tile_province)
                if (target.provinces.province_of(t) != id)
                    index_ok = false;
        check(index_ok, "S3d tile_province is rebuilt on read, matching the source");
    }

    // S4 — a malformed section is rejected outright rather than half-applied.
    {
        std::string truncated = current.substr(0, current.size() - 3);
        world       target;
        std::istringstream is(truncated, std::ios::binary);
        check(!read_history_log(target, is),
              "S4  a truncated province section is rejected, not partially applied");
    }

    std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "ALL PASS" : "FAILURES", g_failures,
                g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
