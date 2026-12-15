#include "survey_system.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

/// splitmix64's finaliser: the project's seeded-draw mechanism.
std::uint64_t prospect_mix(std::uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

} // namespace

void init_survey_states(world& w)
{
    for (auto& [id, b] : w.bodies)
    {
        const bool always_known = (id == w.home_body) || (id == w.star_body);
        if (always_known)
        {
            b.survey.phase         = survey_phase::surveyed;
            b.survey.regions_total = survey_region_count(b.grid_width, b.grid_height);
            b.survey.regions_done  = b.survey.regions_total;
            b.survey.ticks_remaining = 0;
        }
        else
        {
            b.survey = survey_state{}; // hidden, nothing revealed
        }
    }
}

// ---------------------------------------------------------------------------
// Mapping, then prospecting (BL-1600; BL-1798 (prospecting rework): the province
// is prospecting's unit) — see survey_system.hpp
// ---------------------------------------------------------------------------

namespace {

int region_count_of(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    return it == w.bodies.end() ? 0 : survey_region_count(it->second.grid_width, it->second.grid_height);
}

/// Is @p pid in @p k's prospected set (a binary search: the set is ascending)?
bool in_set(const body_survey_knowledge& k, uint32_t pid)
{
    return pid != 0 && std::binary_search(k.provinces.begin(), k.provinces.end(), pid);
}

/// Has @p k mapped every tile of @p pr? The mapped regions are a raster prefix, so
/// a province is mapped when its highest region lies below the prefix's end.
bool province_mapped_in(const world& w, const body_survey_knowledge& k, const province& pr)
{
    const auto bit = w.bodies.find(pr.body);
    if (bit == w.bodies.end() || pr.tiles.empty())
        return false;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    for (const entity_id t : pr.tiles)
    {
        const auto tit = w.tiles.find(t);
        if (tit == w.tiles.end())
            return false;
        const int r = survey_region_of(gw, gh, tit->second.grid_x, tit->second.grid_y);
        if (r < 0 || r >= k.regions_mapped)
            return false;
    }
    return true;
}

/// Is every province of @p body in @p k's set (and is there at least one)?
bool every_province_prospected(const world& w, const body_survey_knowledge& k, entity_id body)
{
    bool any = false;
    for (const province& pr : w.provinces.provinces)
    {
        if (pr.body != body)
            continue;
        any = true;
        if (!in_set(k, pr.id))
            return false;
    }
    return any;
}

/// A seat's mirror into ITS OWN fog store (see the header). Writes only a body
/// not already `surveyed`: `hidden`, or already mapped from orbit. BL-1882: the
/// first seat's store is `body_component::survey`, a seat past the first's is its
/// `world::seat_views` entry - so one seat's mapping never shows on another's map.
void mirror_player_view(world& w, entity_id nation, entity_id body, const body_survey_knowledge& k)
{
    if (nation == null_entity || w.nations.count(nation) == 0 || !holds_seat(w, nation)) // BL-1899: any seat; BL-1880: a dropped seat's view keeps filling
        return;
    {
        // Read before the slot is taken, so a seat past the first gains no entry
        // for a body its mirror does not move.
        const survey_state cur = seat_survey_of(w, nation, body);
        const bool orbit_owned = cur.phase == survey_phase::hidden
            || (cur.phase == survey_phase::scanning && cur.ticks_remaining == k_survey_ticks_orbit_mapped);
        if (!orbit_owned)
            return;
    }
    survey_state& s = *seat_survey_slot(w, nation, body);
    const bool all = k.regions_mapped >= k.regions_total && every_province_prospected(w, k, body);
    s.regions_total = k.regions_total;
    s.regions_done  = k.regions_mapped;
    if (all)
    {
        s.phase           = survey_phase::surveyed;
        s.ticks_remaining = 0;
    }
    else
    {
        s.phase           = survey_phase::scanning;
        s.ticks_remaining = k_survey_ticks_orbit_mapped;
    }
}

/// The tile at (col, row) of @p body: the raster index when it is warm, else a
/// walk of the tiles (an answer for a handful of tiles; a per-tile loop holds the
/// tile id and asks `survey_tile_id_prospected`).
entity_id tile_at(const world& w, entity_id body, int col, int row)
{
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return null_entity;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    if (col < 0 || row < 0 || col >= gw || row >= gh)
        return null_entity;
    if (const auto it = w.body_tile_index.find(body); it != w.body_tile_index.end())
    {
        const std::size_t i = static_cast<std::size_t>(row) * static_cast<std::size_t>(gw)
                            + static_cast<std::size_t>(col);
        if (i < it->second.size())
            return it->second[i];
    }
    for (const auto& [tid, tc] : w.tiles)
        if (tc.body == body && tc.grid_x == col && tc.grid_y == row)
            return tid;
    return null_entity;
}

} // namespace

bool survey_knowledge_applies(const world& w, entity_id body)
{
    if (body == null_entity || body == w.home_body || body == w.star_body)
        return false;
    const auto it = w.bodies.find(body);
    return it != w.bodies.end() && it->second.type != body_type::star
        && survey_region_count(it->second.grid_width, it->second.grid_height) > 0
        && it->second.grid_width > 0 && it->second.grid_height > 0;
}

const body_survey_knowledge* survey_knowledge_of(const world& w, entity_id nation, entity_id body)
{
    const auto it = w.survey_knowledge.find({nation, body});
    return it == w.survey_knowledge.end() ? nullptr : &it->second;
}

bool survey_region_mapped(const world& w, entity_id nation, entity_id body, int region)
{
    if (body != null_entity && body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    return k != nullptr && region >= 0 && region < k->regions_mapped;
}

namespace {
int tile_region(const world& w, entity_id body, int col, int row)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end())
        return -1;
    const int gw = it->second.grid_width, gh = it->second.grid_height;
    if (col < 0 || row < 0 || col >= gw || row >= gh)
        return -1;
    return survey_region_of(gw, gh, col, row);
}
} // namespace

bool survey_tile_mapped(const world& w, entity_id nation, entity_id body, int col, int row)
{
    const int r = tile_region(w, body, col, row);
    return r >= 0 && survey_region_mapped(w, nation, body, r);
}

bool survey_province_mapped(const world& w, entity_id nation, const province& pr)
{
    if (pr.body != null_entity && pr.body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, pr.body);
    return k != nullptr && province_mapped_in(w, *k, pr);
}

bool survey_province_prospected(const world& w, entity_id nation, entity_id body, uint32_t pid)
{
    if (body != null_entity && body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    return k != nullptr && in_set(*k, pid);
}

bool survey_tile_id_prospected(const world& w, entity_id nation, entity_id tile)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return false;
    const entity_id body = tit->second.body;
    if (body != null_entity && body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    return k != nullptr && in_set(*k, w.provinces.province_of(tile));
}

bool survey_tile_prospected(const world& w, entity_id nation, entity_id body, int col, int row)
{
    if (body != null_entity && body == w.home_body)
        return tile_region(w, body, col, row) >= 0;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    if (k == nullptr || k->provinces.empty())
        return false;
    const entity_id t = tile_at(w, body, col, row);
    return t != null_entity && in_set(*k, w.provinces.province_of(t));
}

bool survey_region_prospected(const world& w, entity_id nation, entity_id body, int region)
{
    if (body != null_entity && body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    if (k == nullptr || region < 0 || region >= k->regions_mapped || k->provinces.empty())
        return false;
    const body_component& b = w.bodies.at(body);
    bool any = false;
    for (const auto& [tid, tc] : w.tiles)
    {
        if (tc.body != body || survey_region_of(b.grid_width, b.grid_height, tc.grid_x, tc.grid_y) != region)
            continue;
        any = true;
        if (!in_set(*k, w.provinces.province_of(tid)))
            return false;
    }
    return any;
}

survey_province_tally survey_province_counts(const world& w, entity_id nation, entity_id body)
{
    survey_province_tally t;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    const bool home = body != null_entity && body == w.home_body;
    for (const province& pr : w.provinces.provinces)
    {
        if (pr.body != body)
            continue;
        ++t.total;
        if (home)
        {
            ++t.mapped;
            ++t.prospected;
            continue;
        }
        if (k == nullptr)
            continue;
        if (province_mapped_in(w, *k, pr))
            ++t.mapped;
        if (in_set(*k, pr.id))
            ++t.prospected;
    }
    return t;
}

bool survey_body_surveyed_for(const world& w, entity_id nation, entity_id body)
{
    if (body != null_entity && body == w.home_body)
        return true;
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    if (k == nullptr || k->regions_total <= 0 || k->regions_mapped < k->regions_total)
        return false;
    return every_province_prospected(w, *k, body);
}

int survey_map_regions(world& w, entity_id nation, entity_id body, int k)
{
    if (k <= 0 || nation == null_entity || w.nations.count(nation) == 0 || !survey_knowledge_applies(w, body))
        return 0;
    const int total = region_count_of(w, body);
    auto it = w.survey_knowledge.find({nation, body});
    if (it == w.survey_knowledge.end())
    {
        body_survey_knowledge fresh;
        fresh.regions_total = total;
        it = w.survey_knowledge.emplace(std::make_pair(nation, body), std::move(fresh)).first;
    }
    body_survey_knowledge& kn = it->second;
    const int before = kn.regions_mapped;
    kn.regions_mapped = std::min(kn.regions_total, kn.regions_mapped + k);
    mirror_player_view(w, nation, body, kn);
    return kn.regions_mapped - before;
}

survey_prospect_result survey_prospect_province(world& w, entity_id nation, entity_id body, uint32_t* province_out,
                                                int draw_tick)
{
    if (province_out)
        *province_out = 0;
    if (nation == null_entity || w.nations.count(nation) == 0 || !survey_knowledge_applies(w, body))
        return survey_prospect_result::invalid;
    if (w.survey_knowledge.find({nation, body}) == w.survey_knowledge.end())
        return survey_prospect_result::not_mapped;

    // Prospecting reads the body's provinces, so a body with none is partitioned
    // here, by the generation rule (province.hpp `partition_body_if_unpartitioned`:
    // the same partition a founding would draw). A generated world partitioned
    // every gridded body already; this finds them drawn and does nothing.
    partition_body_if_unpartitioned(w, body);

    body_survey_knowledge& kn = w.survey_knowledge.at({nation, body});
    if (survey_body_surveyed_for(w, nation, body))
        return survey_prospect_result::complete;

    // BL-1820 (prospecting pace; Ben, 2026-12-03): a SEEDED UNIFORM DRAW among the
    // unprospected, wholly mapped provinces. The candidates are listed in the
    // partition's own order (a vector, ascending id), and the draw is seeded from
    // the world seed, the nation, the body, the month and how many provinces the
    // nation has prospected there - so two draws in one month differ, and a replay
    // draws the same provinces in the same order.
    std::vector<const province*> open;
    for (const province& pr : w.provinces.provinces) // ascending id
        if (pr.body == body && !in_set(kn, pr.id) && province_mapped_in(w, kn, pr))
            open.push_back(&pr);
    if (open.empty())
        return survey_prospect_result::not_mapped;
    const int tick = draw_tick == k_prospect_draw_world_tick ? w.current_econ_tick : draw_tick;
    std::uint64_t h = prospect_mix(static_cast<std::uint64_t>(w.provinces.seed) ^ 0x5052535045435455ull);
    h = prospect_mix(h ^ static_cast<std::uint64_t>(nation));
    h = prospect_mix(h ^ static_cast<std::uint64_t>(body));
    h = prospect_mix(h ^ static_cast<std::uint64_t>(static_cast<std::int64_t>(tick)));
    h = prospect_mix(h ^ static_cast<std::uint64_t>(kn.provinces.size()));
    const uint32_t pid = open[static_cast<std::size_t>(h % open.size())]->id;
    kn.provinces.insert(std::lower_bound(kn.provinces.begin(), kn.provinces.end(), pid), pid);
    if (province_out)
        *province_out = pid;
    mirror_player_view(w, nation, body, kn);
    return survey_prospect_result::prospected;
}

void seed_seat_survey_view(world& w, entity_id seat)
{
    // BL-1882: only a seat past the first; the first seat's mirror is the old store,
    // which campaign start and its own history already wrote. Ascending (nation, body).
    if (!is_extra_seat(w, seat))
        return;
    for (const auto& [key, kn] : w.survey_knowledge)
        if (key.first == seat && w.bodies.count(key.second) != 0)
            mirror_player_view(w, seat, key.second, kn);
}

int survey_prospect_provinces(world& w, entity_id nation, entity_id body, int k)
{
    int done = 0;
    for (int i = 0; i < k; ++i)
    {
        if (survey_prospect_province(w, nation, body) != survey_prospect_result::prospected)
            break;
        ++done;
    }
    return done;
}
