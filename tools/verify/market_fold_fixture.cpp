// market_fold_fixture — BL-1125 (markets can die): a folded market's centre
// pulls nothing (Ben, 2026-12-07), so its tiles join the NEAREST standing
// market, its absorber only where the absorber is nearest.
//
// THE ONE HONEST ROW the census cannot give. On a generated world every reading
// of "the catchment passed" goes through market_for_tile itself; here the
// answer is known by construction, on a hand-laid strip:
//
//   one row, 40 columns (the column wraps), three markets, ascending id:
//     A at col 0,  B at col 10,  C at col 15.
//   Before the fold, by nearest centre (ties -> lowest id):
//     A holds cols 28..39 and 0..5   (col 5 ties A/B -> A; A/C meet at 27.5)
//     B holds cols 6..12             (col 12: B 2, C 3)
//     C holds cols 13..27
//   B folds into A. Then B's tiles split by the attraction alone: cols 6..7 go
//   to A (nearer), cols 8..12 to C (A/C meet at 7.5) -- C is a third market and
//   still wins them. Before 2026-12-07 the catchment passed to A whole; a tile
//   that still went to A at col 12 would be the retired ghost centre pulling.
//
// Also checked: every other tile routes where it did; the catchment raster
// (market_for_tile) and the full scan (market_for_tile_scan) agree on every
// tile; B's inventory and a pool keyed by B land in A; and a world snapshot
// round trip keeps every route.
//
// Build:  node tools/verify/build_harness.js market_fold_fixture
// Run:    ./build_gen/verify/market_fold_fixture.exe

#include "world/components.hpp"
#include "world/market_clearing.hpp"
#include "world/market_fold.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_fail = 0;

void check(bool ok, const char* id, const std::string& what)
{
    std::printf("%s  %s  %s\n", ok ? "PASS" : "FAIL", id, what.c_str());
    if (!ok) ++g_fail;
}

constexpr int k_gw = 40;

struct strip
{
    world     w;
    entity_id body = null_entity;
    std::vector<entity_id> tile; // by column
    entity_id a = null_entity, b = null_entity, c = null_entity;
};

entity_id add_market(strip& s, int col)
{
    const entity_id id = s.w.create_entity();
    market_component m{};
    m.body        = s.body;
    m.centre_tile = s.tile[static_cast<std::size_t>(col)];
    s.w.markets[id] = m;
    return id;
}

strip make_strip()
{
    strip s;
    s.body = s.w.create_entity();
    body_component bc{};
    bc.name        = "Strip";
    bc.type        = body_type::planet;
    bc.grid_width  = k_gw;
    bc.grid_height = 1;
    s.w.bodies[s.body] = bc;
    s.w.home_body      = s.body;
    for (int c = 0; c < k_gw; ++c)
    {
        const entity_id t = s.w.create_entity();
        tile_component tc{};
        tc.body      = s.body;
        tc.grid_x    = c;
        tc.grid_y    = 0;
        tc.substrate = terrain_substrate::sedimentary;
        tc.landform  = terrain_landform::plains;
        s.w.tiles[t] = tc;
        s.tile.push_back(t);
    }
    s.a = add_market(s, 0);
    s.b = add_market(s, 10);
    s.c = add_market(s, 15);
    return s;
}

std::vector<entity_id> routes(const world& w, const strip& s)
{
    std::vector<entity_id> r;
    for (const entity_id t : s.tile) r.push_back(market_for_tile(w, t));
    return r;
}

std::string name_of(const strip& s, entity_id m)
{
    return m == s.a ? "A" : m == s.b ? "B" : m == s.c ? "C" : "?";
}

} // namespace

int main()
{
    std::printf("market_fold_fixture — BL-1125: a folded market's tiles join the nearest standing market\n");
    strip s = make_strip();

    // -- before the fold: the known partition --
    const std::vector<entity_id> before = routes(s.w, s);
    {
        bool ok = true;
        for (int c = 0; c < k_gw; ++c)
        {
            const entity_id want = (c <= 5 || c >= 28) ? s.a : (c <= 12) ? s.b : s.c;
            if (before[static_cast<std::size_t>(c)] != want) ok = false;
        }
        check(ok, "F0", "before the fold: A holds 28..39 and 0..5, B 6..12, C 13..27 (column wrapped)");
    }

    // -- stock on B, to watch it move --
    // BL-1265: corporations hold no pools — the shelf is all a fold moves.
    s.w.markets.at(s.b).inventory[0] = 7.0f;

    fold_market_into(s.w, s.b, s.a);

    const std::vector<entity_id> after = routes(s.w, s);
    {
        bool split = true;
        for (int c = 6; c <= 12; ++c)
            if (after[static_cast<std::size_t>(c)] != (c <= 7 ? s.a : s.c)) split = false;
        check(split, "F1", "B's tiles split by nearness: cols 6..7 to A, cols 8..12 to C");
        check(after[12] == s.c,
              "F2", "col 12 routes to C (3 away), not to the absorber A (12 away): the folded centre "
                    "pulls nothing (got " + name_of(s, after[12]) + ")");
        bool rest_unchanged = true;
        for (int c = 0; c < k_gw; ++c)
            if ((c < 6 || c > 12) && after[static_cast<std::size_t>(c)] != before[static_cast<std::size_t>(c)])
                rest_unchanged = false;
        check(rest_unchanged, "F3", "every tile B did not hold routes exactly where it did before");
    }
    {
        // BL-1346: one fresh FIELD against the cached raster - the scan costs a field
        // per call now, because a tile's market depends on the body's roads.
        bool same = true;
        int fgw = 0, fgh = 0;
        const std::vector<entity_id> fresh = market_catchment_field(s.w, s.body, fgw, fgh);
        for (const entity_id t : s.tile)
        {
            const auto tit = s.w.tiles.find(t);
            if (tit == s.w.tiles.end()) continue;
            const int x = tit->second.grid_x, y = tit->second.grid_y;
            if (x < 0 || x >= fgw || y < 0 || y >= fgh) continue;
            if (market_for_tile(s.w, t)
                != fresh[static_cast<std::size_t>(y) * static_cast<std::size_t>(fgw)
                         + static_cast<std::size_t>(x)])
                same = false;
        }
        check(same, "F4", "the catchment raster and a freshly built field route every tile alike");
    }
    check(s.w.markets.count(s.b) == 0 && s.w.folded_markets.empty(),
          "F5", "B is gone from the markets and no fold record is written");
    check(s.w.markets.at(s.a).inventory[0] == 7.0f,
          "F6", "B's inventory (7) lands in A (BL-1265: no pools to move)");

    // -- a second fold: A into C, so C is the one market left --
    {
        strip t = make_strip();
        fold_market_into(t.w, t.b, t.a);
        fold_market_into(t.w, t.a, t.c);
        bool all_c = true;
        for (const entity_id tile : t.tile)
            if (market_for_tile(t.w, tile) != t.c) all_c = false;
        check(t.w.folded_markets.empty() && all_c,
              "F7", "with A and B folded, every tile routes to C, the one market standing");
    }

    // -- the round trip keeps every route --
    {
        std::stringstream ss;
        write_world_snapshot(s.w, ss);
        world back;
        const bool ok = read_world_snapshot(back, ss);
        bool same = ok;
        for (std::size_t c = 0; same && c < s.tile.size(); ++c)
            same = market_for_tile(back, s.tile[c]) == after[c];
        check(same, "F8", "a snapshot round trip keeps every route");
    }

    // -- an OLDER save's record: still read, still round-tripped, dropped when its
    //    absorber folds (nothing writes one now; BL-1847, Ben 2026-12-07) --
    {
        strip o = make_strip();
        const entity_id b_centre = o.w.markets.at(o.b).centre_tile;
        o.w.markets.erase(o.b);
        o.w.folded_markets[o.b] = folded_market{ o.body, b_centre, o.a };
        const bool read_old = market_for_tile(o.w, o.tile[12]) == o.a;
        std::stringstream ss;
        write_world_snapshot(o.w, ss);
        world back;
        const bool ok = read_world_snapshot(back, ss);
        check(read_old && ok && back.folded_markets == o.w.folded_markets
                  && market_for_tile(back, o.tile[12]) == o.a,
              "F9", "an older save's record still routes col 12 to A and survives a round trip");
        fold_market_into(o.w, o.a, o.c);
        check(o.w.folded_markets.empty(),
              "F10", "folding the record's absorber drops the record, so none names a dead market");
    }

    std::printf("\n%s (%d failure(s))\n", g_fail ? "FAIL" : "ALL PASS", g_fail);
    return g_fail ? 1 : 0;
}
