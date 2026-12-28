// ---------------------------------------------------------------------------
// route_repair_audit - a repaired route field against a full build, bit for bit
// ---------------------------------------------------------------------------
// `build_centre_route_field` repairs a prior field of the same centre rather than walking
// the body again (centre_route.hpp, @p prior). This drives chains of repairs on small random
// bodies and compares every array of every one with a full build's:
//
//   roads laid, upgraded, downgraded and cut; tiles changing ground; ports and stations
//   opened and shut; hubs refused and allowed again; the pricing, the cover levels and the
//   hop factor moving; several changes between two repairs, and none.
//
// Half the bodies are one flat terrain, where equal-cost walks are everywhere: the
// predecessors are then decided by the tie rule alone. No generation, no Lua.
//
// Build: node tools/verify/build_harness.js route_repair_audit
// Run:   build_gen/verify/route_repair_audit.exe [--bodies N] [--steps N]
// Exits non-zero on any mismatch.

#include "world/centre_route.hpp"
#include "world/logistics.hpp"
#include "world/river_generation.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

namespace {

using rng = std::mt19937;
int pick(rng& r, int n) { return static_cast<int>(r() % static_cast<unsigned>(n)); }

template <class T>
bool same(const std::vector<T>& a, const std::vector<T>& b)
{
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
}

const char* differs(const centre_route_field& a, const centre_route_field& b)
{
    if (!same(a.road, b.road)) return "road";
    if (!same(a.road_prev, b.road_prev)) return "road_prev";
    if (!same(a.road_via, b.road_via)) return "road_via";
    if (!same(a.hub, b.hub)) return "hub";
    if (!same(a.hub_prev, b.hub_prev)) return "hub_prev";
    if (!same(a.hub_via, b.hub_via)) return "hub_via";
    if (!same(a.hub_seed, b.hub_seed)) return "hub_seed";
    if (!same(a.levels, b.levels) || a.lvl_road != b.lvl_road || a.lvl_road_prev != b.lvl_road_prev
        || a.lvl_hub != b.lvl_hub || a.lvl_hub_prev != b.lvl_hub_prev || a.lvl_hub_seed != b.lvl_hub_seed)
        return "levels";
    if (a.hubs.size() != b.hubs.size()) return "hubs";
    for (std::size_t i = 0; i < a.hubs.size(); ++i)
        if (a.hubs[i].tile != b.hubs[i].tile || a.hubs[i].kind != b.hubs[i].kind || a.hubs[i].seed != b.hubs[i].seed
            || a.hubs[i].partner != b.hubs[i].partner)
            return "hubs";
    return nullptr;
}

} // namespace

int main(int argc, char** argv)
{
    int bodies = 40, steps = 250;
    for (int i = 1; i + 1 < argc; i += 2)
    {
        if (!std::strcmp(argv[i], "--bodies")) bodies = std::atoi(argv[i + 1]);
        if (!std::strcmp(argv[i], "--steps")) steps = std::atoi(argv[i + 1]);
    }
    long long compared = 0, bad = 0, moved = 0, hubbed = 0, railed = 0, cuts = 0, levelled = 0;
    for (int b = 0; b < bodies; ++b)
    {
        rng r(static_cast<unsigned>(1000 + b));
        auto wp = std::make_unique<world>();
        world& w = *wp;
        const int gw = 24 + 2 * pick(r, 20), gh = 12 + pick(r, 20);
        const entity_id body = w.create_entity();
        body_component bc{};
        bc.grid_width = gw;
        bc.grid_height = gh;
        w.bodies[body] = bc;
        const bool flat = b % 2 == 0;
        std::vector<entity_id> tiles;
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x)
            {
                const entity_id t = w.create_entity();
                tile_component tc{};
                tc.body = body; tc.grid_x = x; tc.grid_y = y;
                tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass; tc.cover_density = 150;
                tc.landform = flat ? terrain_landform::plains : static_cast<terrain_landform>(pick(r, 3));
                if (x > gw / 2 && x < gw / 2 + 7) tc.substrate = terrain_substrate::ocean; // a strait to port across
                w.tiles[t] = tc;
                tiles.push_back(t);
            }
        std::vector<entity_id> hubs;
        for (int i = 0; i < 6; ++i)
        {
            const entity_id t = tiles[static_cast<std::size_t>(pick(r, gh) * gw + (i % 2 ? gw / 2 : gw / 2 + 7))];
            const entity_id id = w.create_entity();
            building_component p{};
            p.type = building_type::port; p.tile = t; p.ticks_remaining = 0;
            w.buildings[id] = p;
            hubs.push_back(t);
        }
        const int ry = pick(r, gh);
        for (int x = 1; x < gw / 2; ++x)
            w.rail_track[tiles[static_cast<std::size_t>(ry * gw + x)]] = body; // any holder
        for (const int x : {1, gw / 4, gw / 2 - 1})
        {
            const entity_id id = w.create_entity();
            building_component p{};
            p.type = building_type::railway_station; p.ticks_remaining = 0;
            p.tile = tiles[static_cast<std::size_t>(ry * gw + x)];
            w.buildings[id] = p;
            hubs.push_back(p.tile);
        }
        const entity_id centres[2] = {tiles[static_cast<std::size_t>(pick(r, static_cast<int>(tiles.size())))],
                                      tiles[static_cast<std::size_t>(pick(r, static_cast<int>(tiles.size())))]};
        centre_route_field last[2];
        bool have[2] = {false, false};
        centre_hub_pricing pricing{};
        std::vector<entity_id> refused;
        float hop = 1.0f, bonus = 0.0f;
        for (int s = 0; s < steps; ++s)
        {
            for (int k = pick(r, 4); k > 0; --k)
            {
                const entity_id t = tiles[static_cast<std::size_t>(pick(r, static_cast<int>(tiles.size())))];
                const int what = pick(r, 20), side = pick(r, 6);
                if (what < 11) // a short run of road, as one is laid
                {
                    entity_id at = t;
                    for (int n = 1 + pick(r, 8); n > 0 && at != null_entity; --n)
                    {
                        lay_road_edge(w, at, side, static_cast<std::uint8_t>(1 + pick(r, 3)));
                        at = road_edge_neighbour(w, at, side);
                    }
                }
                else if (what < 14) // one crossing cut or changed, both its ends
                {
                    const entity_id o = road_edge_neighbour(w, t, side);
                    if (o != null_entity)
                    {
                        const std::uint8_t tier = static_cast<std::uint8_t>(pick(r, 2));
                        cuts += tier == 0 && road_tier_on_side(w.tiles.at(t), side) != 0;
                        set_road_tier_on_side(w.tiles.at(t), side, tier);
                        set_road_tier_on_side(w.tiles.at(o), (side + 3) % 6, tier);
                    }
                }
                else if (what == 14 && !flat)
                    w.tiles.at(t).landform = static_cast<terrain_landform>(pick(r, 3));
                else if (what == 15) // a hub shut or opened
                {
                    const entity_id h = hubs[static_cast<std::size_t>(pick(r, static_cast<int>(hubs.size())))];
                    for (auto& [id, bl] : w.buildings)
                        if (bl.tile == h)
                            bl.ticks_remaining = bl.ticks_remaining > 0 ? 0 : 5;
                }
                else if (what == 16)
                {
                    refused.clear();
                    for (const entity_id h : hubs)
                        if (pick(r, 3) == 0) refused.push_back(h);
                    std::sort(refused.begin(), refused.end());
                    refused.erase(std::unique(refused.begin(), refused.end()), refused.end());
                }
                else if (what == 17)
                    pricing.port_transfer = static_cast<float>(pick(r, 20));
                else if (what == 18)
                    hop = 1.0f / static_cast<float>(1 + pick(r, 5));
                else if (what == 19)
                    bonus = 0.5f * static_cast<float>(pick(r, 4));
                ++w.catchment_generation; // the ground and a direct road write have no writer to bump it
                invalidate_logistics_caches(w);
            }
            const std::shared_ptr<const centre_step_table> st = centre_steps_for(w, body);
            centre_route_cut cut;
            cut.road_bonus.assign(st->road_cells.size(), 0.0f);
            for (std::size_t i = 0; i < st->road_cells.size() && bonus > 0.0f; ++i)
                cut.road_bonus[i] = st->road_cells[i] % 3 == 0 ? 0.0f : st->road_cells[i] % 3 == 1 ? bonus : bonus + 0.5f;
            cut.levels = bonus > 0.0f ? std::vector<float>{bonus, bonus + 0.5f} : std::vector<float>{};
            cut.hop_factor = [&](centre_leg_kind, entity_id, entity_id) { return hop; };
            for (int c = 0; c < 2; ++c)
            {
                if (c == 1 && pick(r, 3) != 0)
                    continue; // the second centre's prior goes stale by several changes
                centre_route_field full = build_centre_route_field(w, centres[c], pricing, refused, &cut);
                if (have[c])
                {
                    const centre_route_field mended =
                        build_centre_route_field(w, centres[c], pricing, refused, &cut, &last[c]);
                    ++compared;
                    moved += !same(last[c].road, full.road) || !same(last[c].hub, full.hub);
                    hubbed += !full.hubs.empty();
                    levelled += full.levels.size() > 1;
                    for (const auto& h : full.hubs) if (h.kind == centre_leg_kind::rail) { ++railed; break; }
                    if (const char* what = differs(mended, full))
                    {
                        if (++bad <= 10)
                            std::printf("  MISMATCH body %d step %d centre %d: %s\n", b, s, c, what);
                    }
                    last[c] = mended; // the chain runs on the repaired field, never reset
                }
                else
                    last[c] = std::move(full);
                have[c] = true;
            }
        }
    }
    std::printf("compared %lld repaired fields with full builds: %lld moved, %lld with hubs, %lld with rail, %lld with"
                " cover levels, %lld crossings cut; %lld mismatches\n",
                compared, moved, hubbed, railed, levelled, cuts, bad);
    const bool covered = moved > 0 && hubbed > 0 && railed > 0 && levelled > 0 && cuts > 0;
    if (!covered)
        std::printf("  a case was never reached\n");
    std::printf("%s\n", bad == 0 && covered ? "ALL PASS" : "FAILED");
    return bad == 0 && covered ? 0 : 1;
}
