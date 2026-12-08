#include "hard_coded_world.hpp"

#include "generation_cursor.hpp" // BL-1084: make_hard_coded_world is its stages, over one cursor

#include "province.hpp"

#include "body_names.hpp"
#include "city_names.hpp"
#include "colonisation.hpp"      // BL-871: colonisation_start_year, for the migration's own time-lapse
#include "continents.hpp"
#include "corporation_generation.hpp"
#include "creeds.hpp"
#include "era_minus_one.hpp"    // BL-462: the shared Era -1 invocation
#include "grudge_sentiment.hpp"  // BL-898: the Era -1 grudge record's one consumer
#include "history_ladder.hpp"
#include "history_sim.hpp"      // BL-271 wired into generation, 2026-08-12
#include "closing_rounds.hpp"   // BL-1278: the size floor and the total, inside the history
#include "logistics.hpp"        // BL-910: body_tile_grid, for the close's capital markets
#include "sim_terrain_build.hpp" // build_sim_terrain for the sim's terrain view
#include "law.hpp" // BL-343: seed_prototype_laws
#include "market_fold.hpp"      // BL-1125: markets can die
#include "market_found.hpp"     // BL-1841: the carve pricing and the capital premium, shared
#include "history_pattern_detectors.hpp"  // BL-1286: the pattern tags on the report
#include "nation_generation.hpp"
#include "orbital_system.hpp"
#include "population_generation.hpp"
#include "road_generation.hpp"
#include "settlement.hpp"
#include "system_composition.hpp" // BL-1822: the bodies a system-size preset adds
#include "stockpile_budget.hpp"  // BL-1086: the carve's competitors on a budget world
#include "tile_generation.hpp"
#include "river_generation.hpp"

#include <algorithm>
#include <array>
#include <cassert>      // BL-969: the handoff validators assert in debug builds
#include <chrono>       // BL-754: the generation budget, MEASURED not asserted
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <limits>       // BL-1086: the planned-charter count, saturated into the carve's int
#include <map>
#include <random>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

// Map an abundance tier to the deposit multiplier passed to generate_body_tiles.
// Earth-like `standard` is the ceiling (1.0×); leaner tiers step down (never up).
// See GENERATION_STRATEGY.md § The resource ceiling. Values authored in
// scripts/world_gen.lua (world_gen.deposit_scalar), BL-236.
float deposit_scalar_for(abundance_level a, const world_gen_config& cfg)
{
    switch (a)
    {
        case abundance_level::sparse:   return cfg.deposit_scalar[0];
        case abundance_level::lean:     return cfg.deposit_scalar[1];
        case abundance_level::standard: return cfg.deposit_scalar[2];
    }
    return cfg.deposit_scalar[2];
}

} // namespace

// BL-1286: declared in hard_coded_world.hpp. Generation calls it beside the
// fold record; `r_body_entry` (save_game.cpp) calls it after a load, so the
// derived tags never cross the save stream.
void fill_history_pattern_tags(generation_report::body_entry& be)
{
    be.nation_pattern_tags.clear();
    if (be.nation_polity.empty()) return;
    const history_pattern_reading reading = detect_history_patterns(
        be.prehistory_timelapse, be.exploration_timelapse, be.industrialisation_timelapse,
        be.settlement, home_grid_width); // the cradle's settlement grid, not the tile pass's (`tiles.gw`)
    be.nation_pattern_tags = fold_history_pattern_tags(reading, be.prehistory_timelapse, be.exploration_timelapse,
                                                       be.industrialisation_timelapse, be.nation_polity,
                                                       be.nation_absorbed_first,
                                                       be.nation_absorbed_count, be.nation_absorbed);
}

// THE MIGRATION'S OWN RECORD, declared in hard_coded_world.hpp: the wizard's
// Culture round lifts it off a finished report under --verify (BL-919), so it
// sits outside the anonymous namespace the rest of this file's helpers keep.
// ---------------------------------------------------------------------------
// The migration's own time-lapse (BL-871).
// ---------------------------------------------------------------------------
//
// `run_settlement` already dates every region it founds (`region::founded_year`)
// and reports when the flood itself finished (`settlement_state::
// migration_end_year`, BL-858 — "all habitable land has some culture"). Round
// 3 (Culture) wants a REPLAY of that walk, in the same `era_timelapse` shape
// round 4 already replays its own history through — one `owner_change` per
// founding, ascending by year, region-indexed exactly as `settlement.regions`
// is.
//
// THE "OWNER" IS A CULTURE, NOT A POLITY, and that is a deliberate departure
// from what `owner_change` names everywhere else it is produced
// (`history_sim.cpp`): there is no polity yet at founding time, only the
// people who reached the ground. `draw_lapse_map` colours by the index alone,
// so a culture id in this slot paints a map of PEOPLES rather than of REALMS —
// which is exactly what "who reached this ground first, and by which routes"
// (STARTUP.md § Round 3) is asking to see. The scoreboard's polity-keyed
// fields (`steps` / `samples` / `culture_changes`) are left empty: the
// migration has no living polities to rank, and an empty playback record is
// the documented "never ran" reading (era_timelapse.hpp), which is honest
// here — round 3 has no scoreboard content, not a broken one.
//
// PURE AND READ-ONLY: folds `settlement_state` as it stood the instant
// `run_settlement` returned, before the empire sim (or anything else) has
// touched it. No randomness, no clock, no write-back.
era_timelapse build_migration_timelapse(const settlement_state& ss, int64_t start_year,
                                        int64_t end_year)
{
    // Rebuild the roster's numbering from the settlement record alone: cradles
    // first (parentless, coined at the migration's start), then the daughters
    // in allocation order -- settlement.hpp says spawned ids run one past the
    // last cradle, so this is the same list `creed_state::cultures` ends up as.
    creed_state cs;
    std::size_t cradle_slots = 0;
    for (const auto& cy : ss.cradle_coined_year)
        if (cy.first >= 0) cradle_slots = std::max(cradle_slots, static_cast<std::size_t>(cy.first) + 1);
    cs.cultures.resize(cradle_slots); // placed BY ID, so a cradle slot is never a daughter slot
    for (const auto& cy : ss.cradle_coined_year)
    {
        if (cy.first < 0) continue;
        culture& cu    = cs.cultures[static_cast<std::size_t>(cy.first)];
        cu.parent      = -1;
        cu.coined_year = cy.second;
    }
    for (const culture& d : ss.spawned_cultures) cs.cultures.push_back(d);
    return build_migration_timelapse(ss, cs, start_year, end_year);
}

era_timelapse build_migration_timelapse(const settlement_state& ss, const creed_state& cs,
                                        int64_t start_year, int64_t end_year)
{
    era_timelapse t;
    t.start_year    = static_cast<int32_t>(start_year);
    t.years         = static_cast<int32_t>(std::max<int64_t>(0, end_year - start_year));
    t.region_stride = static_cast<int32_t>(ss.regions.size());

    // BL-1092: A RANGE COMES APART AT THE SPLIT YEAR (Ben, 2026-09-24, rulings
    // R11). The isolation pass rewrites a recultured region's culture to the
    // daughter, so folding the plurality alone painted the daughter's hue
    // from the region's FOUNDING year while the ticker fired the split at
    // `coined_year` — the map contradicted its own ticker. The settlement's
    // `culture_recultured` record says which regions moved, from whom, and
    // when; each such region is emitted PARENT-THEN-DAUGHTER: founded by the
    // people that reached it, re-owned by the daughter at the split step. The
    // record's `region` indexes the pre-partition list, so the live region is
    // found through its anchor (`region_reculture::anchor`). Report-side:
    // nothing at world setup reads this fold.
    std::vector<std::pair<int32_t, int32_t>> by_anchor; // (anchor, live index), sorted
    by_anchor.reserve(ss.regions.size());
    for (std::size_t i = 0; i < ss.regions.size(); ++i)
        if (ss.regions[i].anchor >= 0)
            by_anchor.emplace_back(ss.regions[i].anchor, static_cast<int32_t>(i));
    std::sort(by_anchor.begin(), by_anchor.end());
    std::vector<int32_t> founding_owner(ss.regions.size(), -1); // -1: the plurality
    std::vector<std::vector<std::pair<int64_t, int32_t>>> reculture_steps(ss.regions.size());
    for (const region_reculture& rc : ss.culture_recultured)
    {
        if (rc.anchor < 0 || rc.culture < 0) continue;
        const auto it = std::lower_bound(by_anchor.begin(), by_anchor.end(),
                                         std::make_pair(rc.anchor, INT32_MIN));
        if (it == by_anchor.end() || it->first != rc.anchor) continue; // not in this list
        const std::size_t live = static_cast<std::size_t>(it->second);
        // The record is ascending by year, so the FIRST entry for a region
        // names the people that founded it; a later one hands on again.
        if (founding_owner[live] < 0) founding_owner[live] = rc.parent;
        reculture_steps[live].emplace_back(rc.year, rc.culture);
    }

    t.changes.reserve(ss.regions.size() + ss.culture_recultured.size());
    for (std::size_t i = 0; i < ss.regions.size(); ++i)
    {
        const region& r = ss.regions[i];
        // THE FOUNDER, NOT TODAY'S PLURALITY: `region::founding_culture` is
        // the people that reached the ground and is never moved by the sim
        // (the isolation pass alone rewrites it, and its reculture record
        // above names the people before it). On the record built at the
        // migration's end the two are one; on a record adopted from a
        // FINISHED report (the --verify path, and every Begin/load
        // derivation) the plurality has drifted toward the conquerors over
        // sixteen centuries of assimilation, and folding it painted a
        // daughter's hue on ground it never founded. The plurality stays as
        // the fallback for a fixture that never set the founder.
        const int plurality = r.culture.plurality();
        const int founder   = founding_owner[i] >= 0   ? founding_owner[i]
                            : r.founding_culture >= 0 ? r.founding_culture
                                                      : plurality;
        if (founder < 0) continue; // Unpeopled ground never founded a region.
        t.changes.push_back(owner_change{
            static_cast<int32_t>(r.founded_year),
            static_cast<uint16_t>(i),
            static_cast<uint16_t>(founder)});
        for (const auto& [year, daughter] : reculture_steps[i])
            t.changes.push_back(owner_change{
                static_cast<int32_t>(std::max<int64_t>(year, r.founded_year)),
                static_cast<uint16_t>(i),
                static_cast<uint16_t>(daughter)});
    }
    // ASCENDING BY YEAR, matching every other producer of this format
    // (`era_timelapse.hpp`'s "the replay substrate" contract) — `owner_slice_at`
    // walks it in order and stops at the first change past the query year.
    // Stable, so a region's founding stays ahead of a same-year reculture.
    std::stable_sort(t.changes.begin(), t.changes.end(),
                     [](const owner_change& a, const owner_change& b) {
                         return a.year < b.year;
                     });

    // BL-916: the first region each people holds, by the year it came to hold
    // it, then by the region's founding year, then by index — where a people
    // first shows on the map, the ground its `culture_split` event is pinned
    // to, and (BL-1091) a cradle's seat. Read off the sorted changes, so a
    // daughter coined by isolation is pinned to the oldest region of the
    // range that came apart rather than to nothing.
    std::vector<int32_t> first_region(cs.cultures.size(), -1);
    std::vector<int32_t> first_year(cs.cultures.size(), 0);
    for (const owner_change& c : t.changes)
    {
        if (static_cast<std::size_t>(c.owner) >= first_region.size()) continue;
        int32_t& fr = first_region[c.owner];
        if (fr < 0) { fr = static_cast<int32_t>(c.region); first_year[c.owner] = c.year; continue; }
        // A same-year tie (a range coming apart at one step) prefers the
        // older ground. The list is ascending, so a later year never wins.
        if (c.year == first_year[c.owner]
            && ss.regions[static_cast<std::size_t>(c.region)].founded_year
                   < ss.regions[static_cast<std::size_t>(fr)].founded_year)
            fr = static_cast<int32_t>(c.region);
    }

    // THE SPLITS (BL-916; the migration's second kind, `cradle`, follows
    // below, BL-1091): a people splitting from its
    // parent. `culture::parent` and `coined_year` are what `run_settlement`
    // materialised from the walk's spawn list, so this is the same fact the
    // creeds roster already carries, dated and placed. Cradles have no parent
    // and emit nothing. Ascending by coined year, ties by culture id — the
    // allocation order, so the list is stable across machines.
    //
    // THE LINEAGE, NOT THE LIVING TREE (BL-1017). A split is a fact about who
    // a people split FROM, so the event names `coined_from` — the link the
    // boundary fold never rewrites — and a split whose name later folded is
    // still emitted: the record sees every split that happened. A culture
    // with no recorded lineage (a hand-built fixture) falls back to `parent`.
    for (std::size_t c = 0; c < cs.cultures.size(); ++c)
    {
        const culture& cu = cs.cultures[c];
        const int from = cu.coined_from >= 0 ? cu.coined_from : cu.parent;
        if (from < 0 || cu.coined_year == INT64_MIN) continue;
        lapse_event e;
        e.year   = static_cast<int32_t>(cu.coined_year);
        e.kind   = static_cast<uint8_t>(lapse_event_kind::culture_split);
        e.region = first_region[c] >= 0 ? static_cast<uint16_t>(first_region[c])
                                        : lapse_event_none;
        e.polity = static_cast<uint16_t>(c);
        e.other  = static_cast<uint16_t>(from);
        t.events.push_back(e);
    }

    // THE CRADLE IS ANNOUNCED (BL-1091; Ben, 2026-09-24, rulings R12;
    // COLONISATION.md § The domestication package): one `cradle` moment per
    // cradle people, dated the migration's start and pinned to the cradle's
    // seat — the first region it held. The cradle list is the settlement's
    // own (`cradle_coined_year`, every cradle at `colonisation_start_year`);
    // the name and the package the ticker says are the settlement's
    // pure-output records (`cradle_name` / `cradle_package`), resolved on
    // the read side, so the event carries the culture id and nothing else.
    // Ascending by culture id, which is the roster's order.
    {
        std::vector<int32_t> cradle_ids;
        for (const auto& [cid, year] : ss.cradle_coined_year)
            if (cid >= 0 && static_cast<std::size_t>(cid) < cs.cultures.size())
                cradle_ids.push_back(cid);
        std::sort(cradle_ids.begin(), cradle_ids.end());
        cradle_ids.erase(std::unique(cradle_ids.begin(), cradle_ids.end()), cradle_ids.end());
        for (const int32_t cid : cradle_ids)
        {
            lapse_event e;
            e.year   = static_cast<int32_t>(start_year);
            e.kind   = static_cast<uint8_t>(lapse_event_kind::cradle);
            e.region = first_region[static_cast<std::size_t>(cid)] >= 0
                           ? static_cast<uint16_t>(first_region[static_cast<std::size_t>(cid)])
                           : lapse_event_none;
            e.polity = static_cast<uint16_t>(cid);
            e.other  = lapse_event_none;
            t.events.push_back(e);
        }
    }
    // Ascending by year, and within a year the cradles first: the round's
    // opening lines are the peoples, then what became of them. Stable, so
    // the allocation order holds inside each class.
    std::stable_sort(t.events.begin(), t.events.end(),
                     [](const lapse_event& a, const lapse_event& b) {
                         if (a.year != b.year) return a.year < b.year;
                         const bool ca = a.kind == static_cast<uint8_t>(lapse_event_kind::cradle);
                         const bool cb = b.kind == static_cast<uint8_t>(lapse_event_kind::cradle);
                         return ca && !cb;
                     });
    return t;
}

namespace {

// ---------------------------------------------------------------------------
// Enclosed-sea measurement for the BL-276 acceptance gate. Returns the tile
// count of the LARGEST landlocked ocean component (any ocean component other
// than the biggest, which is the world ocean) — 0 if none. The gate reads it
// against two bars: the Mediterranean-scale arena (>= 300) and the small-sea
// floor (>= 30) under "a Rome-like start is never impossible" (Ben, 2026-08-03).
// ---------------------------------------------------------------------------
int largest_enclosed_sea(const world& w, const std::vector<entity_id>& tile_ids,
                         int gw, int gh)
{
    std::vector<char> ocean(tile_ids.size(), 0);
    for (std::size_t i = 0; i < tile_ids.size(); ++i)
        if (is_water(w.tiles.at(tile_ids[i]).substrate)) // BL-516: every water kind
            ocean[i] = 1;

    // Flood-fill ocean components on odd-r hex adjacency (columns wrap).
    std::vector<int> comp(ocean.size(), -1);
    std::vector<int> sizes;
    std::vector<int> stack;
    static const int even_d[6][2] = { {1,0},{-1,0},{0,-1},{-1,-1},{0,1},{-1,1} };
    static const int odd_d[6][2]  = { {1,0},{-1,0},{1,-1},{0,-1},{1,1},{0,1} };
    for (int i = 0; i < static_cast<int>(ocean.size()); ++i)
    {
        if (!ocean[static_cast<std::size_t>(i)] || comp[static_cast<std::size_t>(i)] != -1) continue;
        const int id = static_cast<int>(sizes.size());
        sizes.push_back(0);
        comp[static_cast<std::size_t>(i)] = id;
        stack.push_back(i);
        while (!stack.empty())
        {
            const int t = stack.back();
            stack.pop_back();
            ++sizes[static_cast<std::size_t>(id)];
            const int col = t % gw, row = t / gw;
            const auto& d = (row & 1) ? odd_d : even_d;
            for (int k = 0; k < 6; ++k)
            {
                const int nr = row + d[k][1];
                if (nr < 0 || nr >= gh) continue;
                const int nc = ((col + d[k][0]) % gw + gw) % gw;
                const int n = nr * gw + nc;
                if (ocean[static_cast<std::size_t>(n)] && comp[static_cast<std::size_t>(n)] == -1)
                {
                    comp[static_cast<std::size_t>(n)] = id;
                    stack.push_back(n);
                }
            }
        }
    }

    int main_id = -1, main_sz = 0;
    for (int i = 0; i < static_cast<int>(sizes.size()); ++i)
        if (sizes[static_cast<std::size_t>(i)] > main_sz) { main_sz = sizes[static_cast<std::size_t>(i)]; main_id = i; }
    int best = 0;
    for (int i = 0; i < static_cast<int>(sizes.size()); ++i)
        if (i != main_id) best = std::max(best, sizes[static_cast<std::size_t>(i)]);
    return best;
}

// ---------------------------------------------------------------------------
// The BL-276 acceptance gate, as one function. Reject-and-reroll over the
// homeworld tile seed, two bars — the hybrid Ben chose (2026-08-03: "about 90%
// likely ... never impossible to try"):
//
//   ARENA (>= 300 tiles): a playable Mediterranean. Three attempts only —
//     with the rift-basin mechanism (continents.cpp) putting a single seed
//     at ~58%, three tries land ~90% of worlds. Deliberately NOT retried to
//     exhaustion: the ~1-in-10 worlds without an arena are the wanted
//     hard-Rome tail.
//   FLOOR (>= 30 tiles): some enclosed sea, so trying is never impossible.
//     All six attempts may serve it; ~98% of seeds pass on attempt 0.
//
// Attempt 0 is the unfolded seed, so worlds already qualifying are untouched;
// on full exhaustion attempt 0 is kept honestly rather than clamping anything
// (the resolve_preferences idiom). Each probe is one scratch tile generation
// (~tens of ms). Extracted (2026-08-07) so the wizard's real-tile preview and
// make_hard_coded_world choose the SAME seed by calling the same code — a
// forked copy would drift and the preview would silently stop being the world.
uint32_t choose_home_tile_seed(const planetology_state& pl,
                               const std::vector<float>& bias,
                               const std::vector<uint8_t>& convergent,
                               uint32_t campaign_seed, float deposit_scalar)
{
    uint32_t chosen = campaign_seed ^ 0xE471001u;
    uint32_t floor_seed = 0;
    bool have_floor = false;
    for (int attempt = 0; attempt < 6; ++attempt)
    {
        const uint32_t candidate = (campaign_seed ^ 0xE471001u)
                                 ^ (static_cast<uint32_t>(attempt) * 0x9E3779B9u);
        world scratch;
        const entity_id probe = scratch.create_entity();
        const auto probe_tiles = generate_body_tiles(scratch, probe,
            home_grid_width, home_grid_height, pl.profile,
            candidate, deposit_scalar, &pl, nullptr, &bias, &convergent);
        const int sea = largest_enclosed_sea(scratch, probe_tiles,
                                             home_grid_width, home_grid_height);
        if (attempt < 3 && sea >= 300)
            return candidate;
        if (!have_floor && sea >= 30) { floor_seed = candidate; have_floor = true; }
        // Past the arena window with the floor already met: done searching.
        if (attempt >= 2 && have_floor) break;
    }
    if (have_floor) chosen = floor_seed;
    return chosen;
}

// BL-1089 -- THE REALMS' NAMES AT A SPAN'S CLOSE, the same one-rule footing as
// the chests below. Indexed by POLITY id, dead realms included (an absorbed
// or ended realm can still be named on a card): `polity::name`, coined once
// at founding and carried by id, so whichever span closed last hands nation
// generation the same table the wizard's board printed.
// BL-1310 -- THE SEATS AT A SPAN'S CLOSE, on the names' footing: indexed by
// POLITY id, `polity::capital` for a living realm, -1 for a dead one. The
// realm's seat is the nation's capital (NATION_GENERATION.md sec Pass 2d).
std::vector<int> polity_seats_at_close(const std::vector<polity>& polities)
{
    std::vector<int> seats;
    seats.reserve(polities.size());
    for (const polity& q : polities) seats.push_back(q.alive ? q.capital : -1);
    return seats;
}

std::vector<std::string> polity_names_at_close(const std::vector<polity>& polities)
{
    std::vector<std::string> names;
    names.reserve(polities.size());
    for (const polity& q : polities) names.push_back(q.name);
    return names;
}

// BL-1159 -- THE REALMS' INDUSTRIAL CROSSINGS AT A SPAN'S CLOSE, on the names'
// footing: indexed by POLITY id, dead realms included, `polity::industrial_year`
// as the sim recorded it (`k_never_industrialised` where it never crossed). The
// one timing a generated world carries; qualification reads it (POPULATION.md
// § Qualification, "Seeded from history").
std::vector<int64_t> polity_industrial_years_at_close(const std::vector<polity>& polities)
{
    std::vector<int64_t> years;
    years.reserve(polities.size());
    for (const polity& q : polities) years.push_back(q.industrial_year);
    return years;
}

// BL-975/BL-1053 -- THE CHESTS AT A SPAN'S CLOSE, one rule for every close
// world setup reads. Indexed by POLITY id: `region::treasury` summed over the
// regions flying that polity's flag at the close -- the chest is a fact about
// the ground and the flag over the ground owns it (settlement.hpp,
// `region::treasury`) -- in ascending region order, as integers, so the sum is
// exact. A polity holding no ground at the close has no entry above zero: a
// realm conquered inside the span is credited nothing, and its chest is in its
// conqueror's sum, because the ground it sat on is.
std::vector<int64_t> polity_treasuries_at_close(const std::vector<region>& regions)
{
    std::vector<int64_t> out;
    for (const region& rg : regions)
    {
        if (rg.nation < 0 || rg.treasury <= 0) continue;
        const std::size_t pol = static_cast<std::size_t>(rg.nation);
        if (pol >= out.size()) out.resize(pol + 1, 0);
        out[pol] += rg.treasury;
    }
    return out;
}

// BL-1053 -- A SPAN'S PARAMS AS THE FIXTURE KEEPS THEM. The resume pointers
// point into the handoff struct of the span before, which is a member of the
// generation cursor (BL-1084) and is freed with it, before the fixture reaches its caller,
// so a kept pointer is a dangling one. Every harness that re-runs a span from
// the fixture sets its own pointers onto the fixture's own copies; the
// captured params keep the forces, the span and the clock, and no address.
history_sim_params without_resume_pointers(history_sim_params p)
{
    p.resume_polities         = nullptr;
    p.resume_grudges          = nullptr;
    p.resume_contacts         = nullptr;
    p.resume_corridors        = nullptr;
    p.resume_sea_legs         = nullptr; // BL-1097's resume; missed until the BL-1084 review
    p.resume_dated_objects    = nullptr;
    p.resume_civilisations    = nullptr;
    p.resume_universal_creeds = nullptr;
    p.resume_live_roads       = nullptr;
    return p;
}

} // namespace

int generation_stage_count(const world_gen_config& cfg)
{
    // COUNTS THE `bump` CALLS THIS RUN WILL MAKE, never the label table
    // (BL-1053). The bar's numerator is `generation_progress::stage`, which
    // only `bump` advances, so a denominator taken from anything else is a
    // bar that cannot reach its end: the label table carries "Drifting
    // continents" (3), which no pass publishes, and the three spans' own
    // captions (8, 13, 14), of which the last two re-caption the history's
    // ONE stage rather than bumping -- so while the table was the count, a
    // campaign start topped out at 12 of 15.
    //
    // Seven stages every run reports: bump 0, 1, 2 and 4-7.
    if (cfg.stop_after_migration) return 7;       // returns after bump 7
    // The history (bump 8) is ONE stage whichever of its spans run: the
    // ancient era, then the exploration age and the Industrialisation span, each
    // re-captioned (labels 13, 14) with its own years on the inner bar. So
    // whether Exploration or the span runs never moves this count.
    if (cfg.stop_after_ancient_era || cfg.stop_after_exploration || cfg.stop_after_industrialisation)
        return 8;
    return 12;                                     // + bump 9-12: borders to finishing
}

generation_stage generation_stop_stage(const world_gen_config& cfg)
{
    // THE EARLIER STOP WINS, as it always did (BL-1084 keeps the order the
    // single call's early returns had): the migration's return sat inside the
    // settlement block, ahead of every other; the Empires stop gated the
    // Exploration span off; the Exploration stop gated the Industrialisation
    // span off; and the remaining returns ran in that order.
    if (cfg.stop_after_migration)         return generation_stage::culture;
    if (cfg.stop_after_ancient_era)       return generation_stage::empires;
    if (cfg.stop_after_exploration)       return generation_stage::exploration;
    if (cfg.stop_after_industrialisation) return generation_stage::industrialisation;
    return generation_stage::tail;
}

int64_t generation_step_cost_ms(int label_index, const world_params& params)
{
    // MEASURED, Release (/O2), 2026-09-24, by tools/verify/gen_step_costs.cpp on
    // the shipped arc (world_gen.lua's parsed config, the works table, seeds 0
    // and 28), cross-read against world_determinism's `[gen steps]` lines on
    // seeds ABCDEF01 and 12345678. Rounded central figures, in milliseconds:
    // the bar needs the PROPORTIONS right, not the machine's absolute speed,
    // so this is re-measured when a pass's cost moves materially, not per run.
    //
    // WHAT THE MEASUREMENT FOUND. The world build after the spans was dominated
    // by ONE pass: `generate_roads` ran 30-57 s of a 40-70 s build, nearly all
    // of it the village spur walk (~5,900 villages at ~4.7 ms of A* each on
    // seed 28). Next come the old-road stamp (4-7 s, ~1,350-3,300 corridors)
    // and `generate_nations`' density ripple (2-4 s, tiles x centres). Those
    // three are the passes that report progress within themselves; every other
    // step is under a second.
    //
    // RE-MEASURED 2026-09-25 (sprint 48, indicative on a loaded machine) after
    // BL-1119 (the roads tree, spurs only at 40,000 heads) and BL-1117 (the
    // nearest anchor as one field per body): roads 7-22 s, ~2.1x step 9 in the
    // same runs; the old-road stamp 7-15 s, ~2.3x step 9; the settle 14-21 s
    // (its first tick no longer floods the body once per anchor).
    // RE-MEASURED 2026-11-18 (Ben: "make the total progress bar more
    // accurate"), every step at once, by `gen_step_costs --finish 0 28`
    // (Release /O2; seed 0 = 41 nations, 32.3 s to the seat; seed 28 = 21
    // nations, 10.2 s). Each weight is the mean of the two seeds' `[gen steps]`
    // and `[finish_campaign_world]` figures. The old table had drifted badly:
    // borders was weighted 3500 for ~240 ms of work, and the search + settle
    // together 69% of the bar where they now cost ~64%.
    static constexpr int64_t cost[generation_stage_label_count] = {
        1,     //  0 Preparing
        76,    //  1 Forming the system            (80 / 73)
        205,   //  2 Settling chemistry            (139 / 272)
        0,     //  3 Drifting continents (never entered)
        136,   //  4 Raising terrain               (138 / 135)
        5,     //  5 Carving rivers                (5 / 5)
        1,     //  6 Seeding peoples
        9,     //  7 Founding regions              (11 / 7)
        1091,  //  8 Running the ancient era       (1831 / 351)
        239,   //  9 Drawing borders               (215 / 263; 3500 before)
        2066,  // 10 Laying roads                  (2973 / 1159)
        3,     // 11 Placing companies             (3 / 2)
        670,   // 12 Setting up markets, moons and garrisons (857 / 484)
        1235,  // 13 Running the exploration age   (2194 / 277)
        722,   // 14 Running the Industrialisation span (1176 / 269)
        1358,  // 15 Tracing the old roads         (2039 / 678)
        // The two steps finish_campaign_world runs after generation (BL-1085).
        7785,  // 16 Placing buildings  (build_stockpile_budget .. apply; 11376 / 4194)
        5613,  // 17 Settling industry  (run_settle, 36 ticks; 9231 / 1996)
    };
    if (label_index < 0 || label_index >= generation_stage_label_count) return 0;
    if (label_index == 8 && !era_minus_one_enabled(params)) return 1;
    return cost[label_index];
}

std::vector<entity_id> generate_home_surface_preview(world& w, entity_id body,
                                                     const world_params& params,
                                                     const world_gen_config& gen_cfg)
{
    // The same pipeline make_hard_coded_world runs for Kepler, and nothing else:
    // resolve, chain, Continents, the acceptance gate, the final generation.
    // Every seed formula below matches its twin in make_hard_coded_world by
    // construction (the gate IS the same function). Rivers and the political
    // layer are sibling passes the preview does not show, and are skipped.
    const float deposit_scalar = deposit_scalar_for(params.abundance, gen_cfg);
    const resolved_world rw = resolve_preferences(params.preferences, params.seed);

    body_inputs in = prototype_body(1);
    // The preview must describe the world the player will get, name included —
    // the chain writes the body's name into the biography prose it emits.
    const body_naming naming = generate_body_names(params.seed);
    in.name = naming.bodies[1].c_str();
    in.orbit_au = rw.home_orbit_au;
    const uint32_t body_seed = params.seed ^ prototype_body_seed(1);
    const planetology_state st = run_planetology(in, rw.params, body_seed);

    // BL-1339: the Life round's reroll moves the LAND, not the chain. Folded
    // here exactly as plan_body folds it for the homeworld, so the preview is
    // still the world (planetology.hpp sec home_land_roll_fold).
    const uint32_t land_fold = home_land_roll_fold(params.preferences);

    continent_state cs = run_continents(st, home_grid_width, home_grid_height,
                                        body_seed ^ 0xC0117E57u ^ land_fold);

    const uint32_t tile_seed = choose_home_tile_seed(st, cs.height_bias, cs.convergent,
                                                     params.seed ^ land_fold, deposit_scalar);
    generation_record record;
    std::vector<entity_id> tiles =
        generate_body_tiles(w, body, home_grid_width, home_grid_height,
                            st.profile, tile_seed, deposit_scalar, &st,
                            &record, &cs.height_bias, &cs.convergent, &cs,
                            gen_cfg.lake_size_cap);

    // RIVERS TOO (BL-915). The wizard's Culture and Empires maps draw the river
    // strokes under the political fill, and the only surface those rounds hold
    // is this one — so the river pass runs here with the SAME seed formula
    // make_hard_coded_world uses (`params.seed ^ 0x52490001u`), and the rivers
    // a frontier stalls at in the wizard are the rivers the campaign has. The
    // political layer stays skipped.
    generate_rivers(w, tiles, home_grid_width, home_grid_height,
                    record.height, /*seed=*/params.seed ^ 0x52490001u);
    return tiles;
}

// ===========================================================================
// THE STAGES (BL-1084) -- make_hard_coded_world as a composition
// ===========================================================================
//
// What was one 2,470-line function is six stage functions over one
// `generation_cursor` (world/generation_cursor.hpp owns what it holds, and why
// a copy of it resumes as its original). EVERY STAGE BODY BELOW IS THE SINGLE
// CALL'S OWN CODE, IN ITS ORDER: each stage binds the cursor members it reads
// to the names the code always used, so the passes, their seeds and their
// order are untouched and the composition is byte-identical to the function it
// replaced. What moved, and why none of it can move a byte:
//
//   * the lambdas the function defined (the step clock, `plan`,
//     `record_tile_inputs`, the handoff-violation recorder) are functions of the
//     cursor, because two stages call each of them;
//   * the Empires span's report and fixture counters are written at the end of
//     its own stage rather than after the two later spans -- fields neither
//     later span writes, so no reader can see the order;
//   * the history's close (the capital shells through the city names) is the
//     tail's first act -- generation_cursor.hpp says why no span boundary can
//     carry it;
//   * the `stop_after_*` flags no longer gate a span from inside it: they
//     choose the stage the composition runs to (`generation_stop_stage`), and
//     `close_stopped_generation` is the ending their early returns gave.

namespace {

using gen_clock = generation_cursor::clock_state::clock;

// --- The generation budget (BL-754) -------------------------------------
//
// Per-pass wall clock, REPORTED and never asserted. What a pass costs is
// not a number any check can own: it varies with the machine, the
// build type and what else is running. So it is measured, handed to the
// fixture (which has no save-seam presence — see era_minus_one.hpp) and
// printed once; nothing reads it back.
//
// THESE CLOCKS TOUCH NO CONTROL FLOW AND NO DIGEST. A `steady_clock` read
// inside `world/*` is only safe while it is write-only with respect to the
// world, and every use below is: the values land in the fixture and in one
// fprintf, and never in a branch, a seed, a hash or a stored field. The
// standing determinism rule forbids timing that can VARY OUTPUT, not
// measuring how long the output took.
int64_t ms_between(gen_clock::time_point a, gen_clock::time_point b)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
}

// Coarse progress for a caller drawing a loading screen on another thread.
// `bump` is the only writer and it only ever moves forward, so a reader
// never sees the fraction go backwards.
//
// --- The step plan and its clocks (BL-1072) -----------------------------
//
// Which captioned steps a run will enter, each weighted by its measured
// Release cost, so the outer bar moves by what a step costs rather than by
// counting steps as equals. BL-1084: the plan is `plan_generation_progress`
// (below, public), published by `run_generation_to` for exactly the stages
// that call will run -- never read off the stop flags, so a cursor resumed
// under a new sink plans the stages it resumes, whatever config it was begun
// with. The per-step clock beside it is REPORTED ONLY, on the BL-754 footing
// above.

// Enter a captioned step: close the clock on the one being left, fold its
// weight into the finished sum, then publish the new step's weight and
// caption. The inner bar is cleared FIRST, so a reader that sees the new
// sum never also sees the old step's full inner bar on top of it.
void enter_step(generation_cursor& c, int label_index)
{
    generation_cursor::clock_state& k        = c.clocks;
    generation_progress* const      progress = c.progress;
    const world_params&             params   = c.params;
    const gen_clock::time_point now = gen_clock::now(); // reported only
    if (k.step_label >= 0)
    {
        k.step_ms[static_cast<std::size_t>(k.step_label)] += ms_between(k.step_begin, now);
        if (progress != nullptr)
            progress->ms_step[static_cast<std::size_t>(k.step_label)].store(
                static_cast<int32_t>(k.step_ms[static_cast<std::size_t>(k.step_label)]),
                std::memory_order_relaxed);
    }
    k.step_label = label_index;
    k.step_begin = now;
    if (progress == nullptr) return;
    progress->sub_total.store(0, std::memory_order_relaxed);
    progress->sub_progress.store(0, std::memory_order_relaxed);
    progress->weight_done.store(progress->weight_done.load(std::memory_order_relaxed)
                                    + progress->weight_now.load(std::memory_order_relaxed),
                                std::memory_order_relaxed);
    progress->weight_now.store(generation_step_cost_ms(label_index, params),
                               std::memory_order_relaxed);
    progress->label.store(label_index, std::memory_order_relaxed);
}

// Progress WITHIN a step is reported by the pass itself, through
// `generation_progress::report_sub` (generate_nations, generate_roads,
// stamp_history_roads; the spans through the year counter).
void bump(generation_cursor& c, int label_index)
{
    enter_step(c, label_index);
    // COUNTED WITH OR WITHOUT A SINK (BL-1084): a staged build binds a sink per
    // round, so the count must run through the stages that had none, or the
    // tail's end-of-build assert would compare a partial count. Reported only.
    ++c.clocks.gen_stage;
    if (c.progress == nullptr) return;
    c.progress->stage.store(c.clocks.gen_stage, std::memory_order_relaxed);
}

// Index into the shared prototype body set (planetology.hpp). The wizard's
// live preview walks the same list with the same seeds and the same derived
// orbit, so the charts a player decided against describe exactly this world.
// Continents/Drift (BL-210 first slice): a sibling pass reading Engine's
// already-computed mobile_lid/theta, run BEFORE the tile pipeline. Its
// history merges into the body's biography (chain_stage::engine lines);
// its height bias feeds Pass 1 in place of pure noise. `plan` therefore
// needs the body's grid dims and an out-param for the bias.
// `convergent_out` is optional: only Kepler's Pass 5 currently reads it, and
// the other bodies have no mountain-bearing terrain worth steering.
// `body_id` is the world entity this plan describes. It is threaded in so the
// report entry carries an IDENTITY (BL-257) rather than leaving consumers to
// match a report entry to a world body by its display name.
planetology_state plan_body(generation_cursor& c, int proto_index, entity_id body_id,
                            int gw, int gh, std::vector<float>& bias_out,
                            std::vector<uint8_t>* convergent_out = nullptr,
                            continent_state* cs_out = nullptr)
{
    const world_params&      params = c.params;
    generation_report* const report = c.report;
    const body_naming&       naming = c.naming;
    const resolved_world&    rw     = c.rw;
    // BL-1638 (generated body mass): a non-home body's radius and density are
    // rolled from its seed and its mass is density x volume — the same call the
    // wizard's preview makes, so the chart and the world agree.
    body_inputs in = generated_prototype_body(proto_index, params.seed);
    // The generated name, not the prototype's placeholder literal — the
    // chain's biography lines quote it (BL-257). `naming` outlives `in`.
    in.name = naming.bodies[static_cast<std::size_t>(proto_index)].c_str();
    // Every reader of a body's mass — the orbital graph's climb, the low-orbit
    // slot count — reads this one generated value. The homeworld's was written
    // from the corridor (`home_mass`) where its component was built.
    if (!in.is_homeworld)
    {
        const auto bit = c.w.bodies.find(body_id);
        if (bit != c.w.bodies.end())
            bit->second.mass_earths = in.mass_earths;
    }
    if (in.is_homeworld)
        in.orbit_au = rw.home_orbit_au;
    // A moon travels with its planet. The homeworld's orbit is DERIVED from
    // the star, so a moon left at its authored 1.00 AU would sit somewhere
    // else in the system entirely — computing its instellation, and now its
    // eclipse geometry, against a star it is not actually that far from.
    // The prototype set's only moon (Selene) orbits the homeworld.
    else if (in.parent_mass_earths > 0.0f)
        in.orbit_au = rw.home_orbit_au;
    const uint32_t body_seed = params.seed ^ prototype_body_seed(proto_index);
    planetology_state st = run_planetology(in, rw.params, body_seed);

    // BL-1339 -- THE LIFE REROLL MOVES THE HOME BODY'S LAND. The fold reaches
    // the CONTINENTS pass only, and only on the homeworld: the chain above it
    // has already run, so every value the System round showed the player
    // (mass, metallicity, theta, mobile_lid, the archetype, the endowments,
    // and therefore the plate COUNT and drift SPEED derived from the thermal
    // budget) is bit-identical across any number of Life rolls. What moves is
    // where the plates sit, which way they drift, which are oceanic, and the
    // `height_bias` field that follows -- the land shape, which is the Life
    // round's own subject (planetology.hpp sec home_land_roll_fold). The other
    // bodies are the System round's drawing and keep their seeds.
    const uint32_t land_fold = in.is_homeworld ? home_land_roll_fold(params.preferences) : 0u;
    continent_state cs = run_continents(st, gw, gh, body_seed ^ 0xC0117E57u ^ land_fold);
    st.history.insert(st.history.end(),
                      std::make_move_iterator(cs.history.begin()),
                      std::make_move_iterator(cs.history.end()));
    cs.history.clear(); // moved-from; the biography owns these lines now.
    std::stable_sort(st.history.begin(), st.history.end(),
        [](const history_event& a, const history_event& b)
        { return a.years_before_epoch > b.years_before_epoch; });
    bias_out = cs.height_bias;
    if (convergent_out) *convergent_out = cs.convergent;
    // BL-765: Pass 6's Life phase asks the PLATE SET where a tile sat when
    // its fossils formed, so the whole continents result has to reach
    // generate_body_tiles, not just the two per-tile masks derived from it.
    // Copied rather than referenced because `cs` is moved into the report
    // below when one is being written.
    if (cs_out) *cs_out = cs;

    if (report)
    {
        // The pre-drawdown twin, for the History ledger's formed-against-left
        // chart. Drawdown is the chain's last act and consumes no randomness,
        // so re-running with the dial at zero yields the same world minus its
        // industrial history rather than a different roll. Continents are not
        // re-run — the twin is read for its endowment only.
        planetology_params undrawn = rw.params;
        undrawn.drawdown = 0.0f;
        report->bodies.push_back(generation_report::body_entry{
            in.name, body_id, in.is_homeworld, st,
            run_planetology(in, undrawn, body_seed), std::move(cs) });
    }
    return st;
}

// BL-1822 (system size): plan_body for a body a preset ADDS. The same chain,
// the same Continents call and the same report entry as plan_body; it differs
// only in where its inputs come from -- the added body's own rolled inputs and
// its own sub-seed, never a prototype slot -- so no reference body's stream is
// touched. Its inputs arrive with their orbit already set (a moon's is its
// parent's, system_composition.cpp).
planetology_state plan_added_body(generation_cursor& c, const body_inputs& in_rolled, const char* name,
                                  uint32_t sub_seed, entity_id body_id, int gw, int gh,
                                  std::vector<float>& bias_out, continent_state* cs_out)
{
    const world_params&      params = c.params;
    generation_report* const report = c.report;
    body_inputs in = in_rolled;
    in.name = name;
    const uint32_t body_seed = params.seed ^ sub_seed;
    planetology_state st = run_planetology(in, c.rw.params, body_seed);
    continent_state cs = run_continents(st, gw, gh, body_seed ^ 0xC0117E57u);
    st.history.insert(st.history.end(),
                      std::make_move_iterator(cs.history.begin()),
                      std::make_move_iterator(cs.history.end()));
    cs.history.clear();
    std::stable_sort(st.history.begin(), st.history.end(),
        [](const history_event& a, const history_event& b)
        { return a.years_before_epoch > b.years_before_epoch; });
    bias_out = cs.height_bias;
    if (cs_out) *cs_out = cs;
    if (report)
    {
        planetology_params undrawn = c.rw.params;
        undrawn.drawdown = 0.0f;
        report->bodies.push_back(generation_report::body_entry{
            in.name, body_id, false, st,
            run_planetology(in, undrawn, body_seed), std::move(cs) });
    }
    return st;
}

// Stamp the tile pass's own arguments onto the body's report entry (BL-303).
// Deliberately recorded at the CALL SITE rather than derived later: the
// homeworld's seed is chosen by the acceptance gate, and the convergent mask is
// passed for the homeworld alone, so any attempt to reconstruct these from
// world_params would be a second implementation waiting to disagree with this
// one. The Generation Ledger replays the pass from exactly these.
void record_tile_inputs(generation_cursor& c, entity_id body_id, uint32_t tile_seed,
                        int gw, int gh, bool used_convergent)
{
    generation_report* const report         = c.report;
    const float              deposit_scalar = c.deposit_scalar;
    if (!report)
        return;
    for (generation_report::body_entry& be : report->bodies)
        if (be.id == body_id)
        {
            be.tiles = generation_report::body_entry::tile_inputs{
                true, tile_seed, deposit_scalar, gw, gh, used_convergent };
            break;
        }
}

// BL-969: THE VALIDATOR RUNS HERE, NOT ONLY IN A HARNESS. Until
// this line both validators were thorough and called from two
// harnesses only, so the shipped path folded the struct and
// trusted it -- GENERATION_STRATEGY.md § What crosses each handoff
// says "a validator checks them rather than a reader trusting the
// sentence", and a check that runs off the shipped path is the
// sentence. Against `kepler_creeds`, the live table the fold read,
// so the copy in the struct and the table consumers still read
// are proven to agree at the fold.
//
// A violation is RECORDED, never repaired: onto the report so a
// harness can assert it stays false; one line to stderr so a
// release build is not silent; an assert so a debug build stops
// on it. Generation continues on the value as folded -- there is
// no "fixed" value to substitute, and inventing one here would be
// exactly the clamp this layer refuses.
void record_handoff_violation(generation_cursor& c, const char* which, const std::string& why)
{
    generation_report* const report = c.report;
    const std::string msg = std::string(which) + ": " + why;
    if (report != nullptr)
    {
        report->handoff_invalid = true;
        if (!report->handoff_violation.empty()) report->handoff_violation += "; ";
        report->handoff_violation += msg;
    }
    std::fprintf(stderr, "make_hard_coded_world: handoff validator failed -- %s\n",
                 msg.c_str());
    assert(false && "a handoff validator failed on the shipped path (BL-969)");
}

// A PATTERN OR TARGET MISSED (the history patterns, the nation-count targets)
// is recorded exactly as a handoff violation is -- onto the report and one line
// to stderr -- but it NEVER asserts (policy, 2026-10-13): an unlucky seed is a
// defect to report, not a reason for a debug app to stop. The structural
// validators above keep their assert; a broken fold is not a seed's luck.
void record_pattern_miss(generation_cursor& c, const char* which, const std::string& why)
{
    generation_report* const report = c.report;
    const std::string msg = std::string(which) + ": " + why;
    if (report != nullptr)
    {
        report->handoff_invalid = true;
        if (!report->handoff_violation.empty()) report->handoff_violation += "; ";
        report->handoff_violation += msg;
    }
    std::fprintf(stderr, "make_hard_coded_world: pattern missed (recorded) -- %s\n", msg.c_str());
}

// ---------------------------------------------------------------------------
// STAGE 1 -- THE LIFE GATE (bumps 0-5): the star, the system, the homeworld's
// tiles with their deposits, its rivers. Created here, in this order: the
// player entity, Helios, Cinder (and its tiles), Kepler (and its tiles).
// Selene and Pallas are the tail's.
// ---------------------------------------------------------------------------
void run_life_gate(generation_cursor& c)
{
    world&                   w       = c.w;
    const world_params&      params  = c.params;
    generation_report* const report  = c.report;
    const world_gen_config&  gen_cfg = c.gen_cfg;

    // The clocks (BL-754, BL-1072): reported only.
    c.clocks.world_begin      = gen_clock::now();
    c.clocks.settlement_begin = c.clocks.world_begin;
    c.clocks.settlement_end   = c.clocks.world_begin;
    c.clocks.era_end          = c.clocks.world_begin;
    c.clocks.step_begin       = c.clocks.world_begin;
    // (The plan was published by `run_generation_to`, BL-1084.)
    bump(c, 0);

    // The resource-abundance multiplier every body's deposit pass is scaled by.
    // At the default `standard` tier this is 1.0f, so a default-params world is
    // bit-identical to the pre-BL-114 generation.
    c.deposit_scalar = deposit_scalar_for(params.abundance, gen_cfg);
    const float deposit_scalar = c.deposit_scalar;

    // The system's catalogue (BL-257). Coined from one tongue, before anything
    // else runs — the planetology chain writes body names into the biography
    // prose it emits, so a name decided later would leave that prose stale.
    // See body_names.hpp for the register rule.
    c.naming = generate_body_names(params.seed);
    const body_naming& naming = c.naming;

    // ---------------------------------------------------------------------
    // Planetology (BL-167). A body-level sibling pass that runs BEFORE the
    // six-pass tile pipeline and DERIVES each body_profile that used to be a
    // hand-authored literal here. It also produces the per-resource endowment
    // the deposit pass multiplies by, and the readable history the generation
    // screen reveals. Architecture per BL-051: a sibling pass, not a change to
    // the six-pass core. See docs/generation/PLANETOLOGY.md.
    // ---------------------------------------------------------------------
    // Resolve the player's PREFERENCES into the parameters generation runs on.
    // This is where reject-and-reroll happens: the draw repeats, with the attempt
    // index folded in, until the homeworld clears the strict Earth-like floor. It
    // stays a pure function of (preferences, seed).
    c.rw = resolve_preferences(params.preferences, params.seed);
    const resolved_world& rw = c.rw;

    if (report)
    {
        report->preferences   = params.preferences;
        report->params        = rw.params;
        report->home_orbit_au = rw.home_orbit_au;
        report->attempts      = rw.attempts;
        report->bodies.clear();
        report->stage_lines.clear();
    }

    // Nation seeding is no longer parameterised here: generate_nations derives its own
    // seed budget from the body's habitable land area and merges on a minimum-viable
    // territory floor, so the nation count is an outcome rather than a target
    // (nation_generation.hpp; NATION_GENERATION.md § Pass 1).

    w.player_entity = w.create_entity();

    // -----------------------------------------------------------------------
    // System layout — a loose approximation of Sol.
    // -----------------------------------------------------------------------

    // Helios — the central star. A stationary body at the system centre with no
    // surface; its name titles the Solar minimap. Drawn through the same body
    // pass as every other body (with a star style), so it needs no special case.
    const entity_id helios = w.create_entity();
    w.bodies[helios] = body_component{
        .name                                 = naming.star,
        .type                                 = body_type::star,
        .parent                               = null_entity,
        .orbital_radius_au                    = 0.0f,
        .orbital_angle_rad                    = 0.0f,
        .orbital_angular_velocity_rad_per_day = 0.0f,
        .grid_width                           = 0,
        .grid_height                          = 0,
    };
    w.star_body = helios;

    // -----------------------------------------------------------------------
    // Cinder — hot inner planet (Mercury analogue, 0.39 AU)
    // 180×84 tile grid. Airless and scorching: no liquid water; volcanic and
    // barren surface, with rift zones and mountain ranges from high geology.
    // -----------------------------------------------------------------------

    const entity_id cinder = w.create_entity();
    w.bodies[cinder] = body_component{
        .name                                 = naming.bodies[0],
        .type                                 = body_type::planet,
        .parent                               = null_entity,
        .orbital_radius_au                    = 0.39f,
        .orbital_angle_rad                    = 0.40f,
        .orbital_angular_velocity_rad_per_day = kepler_angular_velocity(0.39f),
        .grid_width                           = 180,
        .grid_height                          = 84,
    };

    // Mercury-analogue physical facts; everything else is derived by the chain.
    std::vector<float> cinder_bias;
    continent_state cinder_cs;
    bump(c, 1);
    const planetology_state cinder_pl = plan_body(c, 0, cinder, 180, 84, cinder_bias, nullptr, &cinder_cs);
    const uint32_t cinder_tile_seed = params.seed ^ 0xC1D0001u;
    generate_body_tiles(w, cinder, 180, 84, cinder_pl.profile,
        cinder_tile_seed, deposit_scalar, &cinder_pl, nullptr, &cinder_bias, nullptr, &cinder_cs,
        gen_cfg.lake_size_cap);
    record_tile_inputs(c, cinder, cinder_tile_seed, 180, 84, /*used_convergent=*/false);

    // -----------------------------------------------------------------------
    // Kepler — temperate home planet (Earth analogue, ~1.0 AU)
    // 261×121 tile grid (home_grid_width/height — this comment said 312×145 until 2026-08-21,
    // which BL-424 stopped being true when it took the homeworld to 70% area).
    // Full climate gradient, 60% ocean, grassland and forest
    // belts. Two installations and a market authored after tile generation.
    // -----------------------------------------------------------------------

    c.kepler = w.create_entity();
    const entity_id kepler = c.kepler;
    w.bodies[kepler] = body_component{
        .name                                 = naming.bodies[1],
        .type                                 = body_type::planet,
        .parent                               = null_entity,
        // The homeworld orbits where its star can keep it wet, so this is derived
        // rather than authored (a dimmer star pulls the homeworld inward).
        .orbital_radius_au                    = rw.home_orbit_au,
        .orbital_angle_rad                    = 1.05f,
        .orbital_angular_velocity_rad_per_day = kepler_angular_velocity(rw.home_orbit_au),
        // These were the literals 180 / 84 until 2026-08-12, which quietly made
        // `home_grid_width`/`home_grid_height` a LIE: the header calls itself
        // "one authority for the grid the build and the wizard preview both
        // assume", and this site — the one that actually builds the homeworld —
        // did not read it. Changing the constants moved the preview and left the
        // world alone. Now genuinely one authority.
        .grid_width                           = home_grid_width,
        .grid_height                          = home_grid_height,
        // Carried down so the physical tile scale is derived from the chain
        // (body_km_per_tile, logistics.hpp) rather than authored beside it.
        .mass_earths                          = rw.params.home_mass,
    };

    // Kepler is the corporation's home planet — the game opens on its surface.
    w.home_body = kepler;

    // The homeworld. Its inputs sit inside the corridor where the identical
    // unmodified chain succeeds — the guarantee is on the INPUTS, never on the
    // gates (PLANETOLOGY.md § The homeworld rule). Every gate still runs, still
    // records its margin, and still writes its line.
    std::vector<float> kepler_bias;
    std::vector<uint8_t> kepler_convergent; // Pass 5 seeds mountain ranges along these
    bump(c, 2);
    continent_state kepler_cs;
    c.kepler_pl = plan_body(c, 1, kepler, home_grid_width, home_grid_height,
                            kepler_bias, &kepler_convergent, &kepler_cs);
    const planetology_state& kepler_pl = c.kepler_pl;
    // A non-null generation_record is requested here so the river pass below can read the
    // Pass-1 heightmap it captures; this is a pure capture (TILE_GENERATION.md § Generation
    // history hook) and does not perturb the deterministic tile surface itself.
    generation_record kepler_record;

    // Reject-and-reroll acceptance gate (BL-276) — extracted to
    // choose_home_tile_seed above, SHARED with the wizard's real-tile preview
    // so both choose the same seed by running the same code.
    // The Life reroll is folded into the gate's seed too (BL-1339): the plate
    // bias is half the coastline and the Pass-1 noise is the other half, so a
    // reroll that moved only the bias would still hand back a recognisable
    // raster. Zero-neutral, so attempt 0 of an unrerolled world is the seed it
    // always was.
    const uint32_t kepler_tile_seed = choose_home_tile_seed(
        kepler_pl, kepler_bias, kepler_convergent,
        params.seed ^ home_land_roll_fold(params.preferences), deposit_scalar);

    // TWO MORE HARDCODED 180/84 LIVED HERE UNTIL 2026-08-12 (this call and the
    // river pass below). They were the ones that actually mattered: setting
    // body_component.grid_width to 312x145 while this still generated 15,120
    // tiles produced an INTERNALLY INCONSISTENT world — a body claiming a grid
    // it did not have. home_surface_bench caught it as "preview composition !=
    // make_hard_coded_world Kepler, tile for tile", which is precisely the
    // "the preview silently stops being the world" failure the preview's own
    // header comment warns about.
    bump(c, 4);
    c.kepler_tiles = generate_body_tiles(w, kepler, home_grid_width, home_grid_height,
        kepler_pl.profile,
        kepler_tile_seed, deposit_scalar, &kepler_pl, &kepler_record, &kepler_bias, &kepler_convergent,
        &kepler_cs, gen_cfg.lake_size_cap);
    const std::vector<entity_id>& kepler_tiles = c.kepler_tiles;
    record_tile_inputs(c, kepler, kepler_tile_seed, 180, 84, /*used_convergent=*/true);

    // Rivers (BL-170) — sibling pass (BL-051 convention) over the same heightmap Pass 2
    // already thresholded; needs Kepler's ocean placement done, so it runs after
    // generate_body_tiles returns rather than being spliced into the six-pass core.
    bump(c, 5);
    generate_rivers(w, kepler_tiles, home_grid_width, home_grid_height,
                    kepler_record.height, /*seed=*/params.seed ^ 0x52490001u);
}

// ---------------------------------------------------------------------------
// STAGE 2 -- CULTURE (bumps 6-7): the history ladder, the creeds, the
// migration. The Culture round's world. Its stop ending (the round's one tap
// publish and its record) is `publish_migration_round`, which only a build
// stopped here runs.
// ---------------------------------------------------------------------------
void run_culture(generation_cursor& c)
{
    world&                        w                 = c.w;
    const world_params&           params            = c.params;
    generation_report* const      report            = c.report;
    const entity_id               kepler            = c.kepler;
    const planetology_state&      kepler_pl         = c.kepler_pl;
    const std::vector<entity_id>& kepler_tiles      = c.kepler_tiles;
    history_ladder_state&         kepler_hist       = c.kepler_hist;
    creed_state&                  kepler_creeds     = c.kepler_creeds;
    settlement_state&             kepler_settlement = c.kepler_settlement;
    nation_params&                kepler_np         = c.kepler_np;

    // Kepler is the only body with a political layer in the prototype; its nation
    // count is derived, not authored. Selene/Cinder/Pallas stay unclaimed.
    // See docs/generation/NATION_GENERATION.md.
    //
    // POPULATION CENTRES MOVED (BL-610, centres from demography): the centre
    // pass lived here, before the ladder, until 2026-08-25. It now runs INSIDE
    // the settlement block below — after the Era -1 sim, whose region
    // populations decide the centre count and scales — and still before
    // generate_nations, so Pass 6 (substrate density) reads the centres during
    // nation territory assignment exactly as it always has.

    // The nation count is a CONSEQUENCE of Kepler's geography, not a target: seeds
    // scale with its habitable land area and every nation below the minimum viable
    // territory is absorbed into its largest neighbour (nation_params defaults —
    // world/nation_generation.hpp). Only the separation is body-specific here: a
    // tighter spacing than the default over-seeds the map, so the merge pass has
    // real material to absorb and the layer reads as varied and "grown".
    // The pre-national history ladder (BL-221, docs/lore/HISTORY.md Stages 0-2).
    // Runs BEFORE generate_nations because it DRIVES it: Stage 0 counts the
    // independent agrarian cradles the land supported, Stage 2 prices conquest
    // against exit, and nation_params_from_ladder turns that into the seed
    // budget the Voronoi pass grows from. The ladder does not narrate a map it
    // was handed — it is upstream of the map (Ben, 2026-07-30).
    kepler_hist =
        run_history_ladder(kepler_pl, w, kepler_tiles, home_grid_width, home_grid_height,
                           /*seed=*/params.seed ^ 0x5A11EDu);

    // Creeds (BL-235, docs/lore/CREEDS.md): one pantheon per cradle-culture,
    // each in its own generated tongue. Runs BEFORE generate_nations because
    // run_settlement (below) needs a pantheon and an aggression reading for
    // every cradle it may found from. Fragmentation no longer moves here
    // (BL-852) — the tribal marches retired; `record_cultural_contact` reads
    // the settled map's own culture shares once settlement has run, further
    // down this function.
    bump(c, 6);
    kepler_creeds =
        run_creeds(kepler_pl, kepler_hist, w, kepler_tiles, home_grid_width, home_grid_height,
                   /*seed=*/params.seed ^ 0xC4EED5u);

    // Settlement & industrialisation (BL-218, docs/lore/HISTORY.md Stages 3-4).
    // Regions are placed BEFORE the political map and become its seeds, so
    // nation borders grow out of ground people settled rather than out of a
    // random draw — "seeding changes, expansion does not". Each region
    // inherits its nearest cradle's culture, so the pantheons the creeds pass
    // raised are now mapped onto specific ground and specific ancient deposits.
    //
    // `kepler_settlement` and the records the later stages hand forward --
    // the ancient road record, the grudges and their cap, the region polity,
    // the chests and the realm names -- are the cursor's; each is documented
    // at its member in world/generation_cursor.hpp.

    kepler_np =
        nation_params_from_ladder(kepler_hist, nation_params{ .min_seed_separation = 5 });
    {
        // Aim the region budget at the political pass's own seed budget, so
        // the two agree by construction rather than by a tuned constant.
        int kepler_land = 0;
        for (const entity_id tid : kepler_tiles)
        {
            const auto it = w.tiles.find(tid);
            if (it != w.tiles.end() && !is_water(it->second.substrate))
                ++kepler_land;
        }
        const int budget = std::max(1, kepler_land / std::max(1, kepler_np.land_tiles_per_seed));

        bump(c, 7);
        c.clocks.settlement_begin = gen_clock::now(); // BL-754
        // THE SIM'S OWN START YEAR, so settlement knows which foundings to hand
        // forward rather than place (BL-846). Derived from the same helper the
        // era invocation uses a hundred lines below — there is no second
        // construction here, only an earlier read of the same one.
        //
        // INT64_MAX WHERE THE ERA WILL NOT RUN, and that guard is load-bearing:
        // a schedule with no sim to play it is a set of regions that never get
        // founded at all. `prehistory_years == 0` is exactly how the harnesses
        // that do not test the era avoid paying for it, so this path is taken
        // often and must leave the map complete.
        c.sim_start = era_minus_one_enabled(params)
                          ? era_minus_one_sim_params(params).start_year
                          : INT64_MAX;
        const int64_t sim_start = c.sim_start;

        // THE MIGRATION'S OWN SEED SLOT (world_params::span_seed, slot 0): the
        // Culture round's reroll bumps `span_seed[0]` and this is the only
        // fold that reads it, so a Culture reroll re-seeds the migration —
        // and the rounds below it, which run on the ground this lays down.
        // Additive, odd multiplier, zero-neutral: at 0 the seed is the bare
        // `params.seed ^ 0x5E77EDu` it always was. `era_seed` is NOT folded
        // here: it was always the Empires-onward term, and the migration
        // never varied under it.
        kepler_settlement = run_settlement(kepler_pl, kepler_hist, kepler_creeds, w,
                                           kepler_tiles, home_grid_width, home_grid_height, budget,
                                           /*seed=*/(params.seed ^ 0x5E77EDu)
                                               + params.span_seed[0] * 0x85EBCA6Bu,
                                           // BL-1047: generation's own year, never
                                           // the campaign epoch.
                                           /*stop_year=*/world_params::settlement_stop_year,
                                           /*sim_start_year=*/sim_start);
        c.clocks.settlement_end = gen_clock::now(); // BL-754

        // THE SETTLED CELLS BECOME THE SETTLED LINE'S RECORD (BL-849;
        // docs/generation/PROVINCES.md § The settled cells are a binding
        // input). `kepler_settlement.settled_cells` is raster-order, exactly
        // the order `kepler_tiles` holds this body's tile ids in, so the two
        // zip directly — same convention `col_sub`/`col_cov`/`col_river`
        // already use inside `run_settlement` itself.
        //
        // WRITTEN HERE because this is the one place both the raster and the
        // entity ids are in scope together. The province partition no longer
        // reads it (Ben, 2026-09-27, NR-954 B; BL-1150: the settlement lock
        // retired and a centre's fill crosses the settled line); the settled
        // cells seed the partition through the centres standing on them.
        for (std::size_t ci = 0;
            ci < kepler_settlement.settled_cells.size() && ci < kepler_tiles.size(); ++ci)
            if (kepler_settlement.settled_cells[ci] != 0 && kepler_tiles[ci] != null_entity)
                w.tile_settled.insert(kepler_tiles[ci]);

        // THE CULTURES THE MIGRATION COINED JOIN THE ROSTER (BL-856). Appended
        // rather than kept in a second list, so every downstream consumer -- the
        // sim's per-culture aggression read, the naming passes, the shares in
        // `region::culture` -- sees ONE flat vector and needs no second lookup
        // and no id remapping. The walk allocated their ids as
        // `cs.cultures.size() + n`, which is exactly where they land here.
        //
        // THEY ARRIVE ALREADY FOLDED (BL-1017): `run_settlement` closed the
        // round by folding every daughter that holds no ground into its
        // nearest living ancestor, so from this line on `culture::parent` is
        // the living tree every reader walks, and no id moves.
        kepler_creeds.cultures.insert(kepler_creeds.cultures.end(),
                                      kepler_settlement.spawned_cultures.begin(),
                                      kepler_settlement.spawned_cultures.end());

        // The cradle cultures' own country (BL-865). run_settlement could not
        // write these itself -- it holds the creeds by const reference -- so it
        // reports them and they are copied back here, beside the daughters that
        // already carry theirs.
        for (const auto& [cid, cls] : kepler_settlement.cradle_origin_class)
            if (cid >= 0 && cid < static_cast<int>(kepler_creeds.cultures.size()))
                kepler_creeds.cultures[static_cast<std::size_t>(cid)].origin_farm_class = cls;

        // The cradle cultures' own coining year (BL-870), the same round-trip
        // for the same reason, one line above.
        for (const auto& [cid, year] : kepler_settlement.cradle_coined_year)
            if (cid >= 0 && cid < static_cast<int>(kepler_creeds.cultures.size()))
                kepler_creeds.cultures[static_cast<std::size_t>(cid)].coined_year = year;

        // The cradle cultures' ground profile (BL-1107), the same round-trip
        // again. The daughters already carry theirs, inherited whole.
        for (const auto& [cid, gp] : kepler_settlement.cradle_profile)
            if (cid >= 0 && cid < static_cast<int>(kepler_creeds.cultures.size()))
                kepler_creeds.cultures[static_cast<std::size_t>(cid)].profile = gp;

        // Fragmentation from contact (BL-852, resolving NR-808;
        // docs/generation/COLONISATION.md § Fragmentation comes from
        // contact). The tribal marches retired: `record_cultural_contact`
        // reads how far two peoples' settlements interpenetrate off the
        // founding map itself — no pantheon comparison, no roll, no war.
        //
        // For each settled region, its NEAREST OTHER region (grid distance,
        // columns wrapping, lowest index breaks a tie — the same rule the
        // retired marches used for their own nearest-cradle search) tells
        // whether a different founding culture sits close enough to count as
        // contact; averaged over the whole settled map this is exactly the
        // breadth of frontier the doc asks for, with `founding_culture`
        // (`region::founding_culture`, never overwritten by a later
        // conquest) standing in for `culture_shares`'s plurality so this
        // reads the map colonisation actually drew rather than anything the
        // Era -1 sim has since fought over.
        {
            std::vector<int> region_mix_q;
            region_mix_q.reserve(kepler_settlement.regions.size());
            for (std::size_t i = 0; i < kepler_settlement.regions.size(); ++i)
            {
                const region& ri = kepler_settlement.regions[i];
                if (ri.anchor < 0 || ri.founding_culture < 0) continue;

                int best = -1, best_d = 1 << 30;
                for (std::size_t j = 0; j < kepler_settlement.regions.size(); ++j)
                {
                    if (j == i) continue;
                    const region& rj = kepler_settlement.regions[j];
                    if (rj.anchor < 0) continue;
                    const int dc = std::abs(ri.col - rj.col);
                    const int dr = std::abs(ri.row - rj.row);
                    const int d  = std::min(dc, home_grid_width - dc) + dr;
                    if (d < best_d) { best_d = d; best = static_cast<int>(j); }
                }
                if (best < 0) continue;
                region_mix_q.push_back(
                    kepler_settlement.regions[static_cast<std::size_t>(best)].founding_culture
                            != ri.founding_culture ? 1000 : 0);
            }
            record_cultural_contact(kepler_hist, region_mix_q);

            // The seed budget nation_params_from_ladder derives depends on
            // fragmentation_q, which just moved. Re-derive it over the
            // CONTACT reading so generate_nations (further down) inherits
            // the measured value; `land_tiles_per_seed` already did its one
            // job sizing the region budget above and is moot from here —
            // `seed_tiles`/`seed_polities` below override it from the
            // concrete settled map regardless.
            kepler_np = nation_params_from_ladder(
                kepler_hist, nation_params{ .min_seed_separation = 5 });
        }

        // THE POPULATION MAP, DRAWN EARLY (BL-766). Before the Era -1 sim, not
        // after it: every region whose ground farms easily is given an opening
        // urban headcount and the centres those heads stand up, so the sim runs
        // over a world that has cities in it and can grow, sack and raze them.
        //
        // This deliberately overturns BL-610's ORDERING while keeping its goal.
        // Centre count and scale are still the history's consequence — they are
        // carved from `region::centres` / `region::urban_population`, which only
        // this sim moves — but now because history grew and sacked the cities
        // rather than because they were placed after it had finished.
        //
        // Pure and seedless: a deterministic consequence of `farm_q`, which is
        // the shape the generation layer asks new stages to take.
        draw_urban_map(kepler_settlement);

        // THE MIGRATION HAS RUN (BL-871). A caller that only wants the Culture
        // round's own record — the wizard's round 3 — stops here, before the
        // Empires round's history sim has run at all. This is what makes round
        // 3's span the migration's OWN span (`colonisation_start_year` to
        // `settlement_state::migration_end_year`, a derived year) rather than
        // the fused span both rounds used to share: nothing below this point
        // has executed, so there is no empire history for round 3 to leak.
        //
        // Same pattern as `stop_after_ancient_era` below: the report is
        // finished before returning, because a caller wants
        // `generation_report` and must discard the half-built `world`.
        //
        // THE COAST TO 400 BCE (BL-947; docs/generation/CIVILISATION.md §
        // "The span is 400 BCE to 1200 CE" — "the Culture round ends when
        // the filling ends, and the world then coasts to 400 BCE holding
        // what migration left it"). `migration_end_year` is DERIVED per
        // seed (the diffusion frontier's own exhaustion year) and varies
        // seed to seed; round 3's DISPLAYED span always closes at the
        // Empires round's own opening year instead — `sim_start` above,
        // already the exact year `run_settlement` was told to stop
        // founding new regions at (BL-846) and the year
        // `era_minus_one_sim_params` opens the Empires sim on. Reusing
        // that value rather than a bare -400 literal means round 3's
        // coast target and round 4's own opening year can never drift
        // apart from each other.
        //
        // NEVER CLAMPED EARLIER than the true migration end (`std::max`):
        // a migration that overruns the boundary is measured (BL-947
        // sweep: 6/60 seeds, up to 343 years over on the tested set) and
        // is "a defect in the migration, not in this boundary" per the
        // same doc section, so the true (later) year is kept and shown
        // rather than cut short or hidden.
        //
        // Only applied when the era sim is actually configured to run
        // (`sim_start` is a real year, not the INT64_MAX sentinel a
        // `prehistory_years == 0` caller gets) — a caller with no
        // Empires round has no coast target to hold the map still until,
        // and keeps seeing the migration's own raw end exactly as before.
        c.culture_round_end_year =
            sim_start != INT64_MAX
                ? std::max(kepler_settlement.migration_end_year, sim_start)
                : kepler_settlement.migration_end_year;
        const int64_t culture_round_end_year = c.culture_round_end_year;

        // THE FOLD RUNS ON EVERY BUILD (BL-1104; Ben, 2026-09-24, R21). It sat
        // inside the stop branch below, so a full build never folded the
        // migration and the Empires record overwrote `prehistory_timelapse`
        // further down -- the adopted world carried no Culture past. Folded
        // HERE, before the Empires sim moves a region, from the same settled
        // map on both paths; pure over `kepler_settlement` and `kepler_creeds`
        // (a fold, not a run), so a build that keeps the record and one that
        // does not are the same build. Onto the CRADLE'S OWN ENTRY as
        // `migration_timelapse`, the field nothing at world setup reads; the
        // stop path below ALSO hands it forward as `prehistory_timelapse`,
        // which is what round 3 replays.
        // Folded only where something will hold it: a caller with no report
        // (a harness building a bare world) would pay the fold for a record
        // nobody keeps. The world is the same either way. BL-1084: NO STOP FLAG
        // IS READ HERE -- a build stopped at this stage with no report folds the
        // record on demand at its ending (`migration_lapse_of`), from the same
        // settlement and creeds, which nothing between here and there moves.
        c.migration_folded = (report != nullptr);
        c.migration_lapse  = c.migration_folded
                                 ? build_migration_timelapse(kepler_settlement, kepler_creeds,
                                                             colonisation_start_year,
                                                             culture_round_end_year)
                                 : era_timelapse{};
        const era_timelapse& migration_lapse = c.migration_lapse;
        if (report != nullptr)
            for (generation_report::body_entry& be : report->bodies)
                if (be.id == kepler)
                {
                    be.migration_timelapse = migration_lapse;
                    break;
                }
    }
}

// WHAT A STOPPED BUILD WRITES ONTO ITS REPORT, and nothing else (BL-1084): the
// report half of `close_stopped_generation`, onto @p rep. One function for
// both callers, so the report a stop-flag build hands back and the report the
// wizard's rounds read their record from (`stopped_report`, a copy) are one
// derivation. Reads the cursor; writes only @p rep.
//   * culture: the migration's record -- its counters, the settlement, and
//     `prehistory_timelapse` (what round 3 replays);
//   * empires / exploration / industrialisation: the settlement.
/// The migration's record at the Culture stage's close: the cursor's own fold
/// where the stage made one (a report was bound), else folded here into
/// @p scratch from the same settlement and creeds -- valid only at
/// `reached == culture`, where nothing has moved them since (BL-1084: so no
/// stage reads a stop flag to decide whether to fold).
const era_timelapse& migration_lapse_of(const generation_cursor& c, era_timelapse& scratch)
{
    if (c.migration_folded) return c.migration_lapse;
    scratch = build_migration_timelapse(c.kepler_settlement, c.kepler_creeds,
                                        colonisation_start_year, c.culture_round_end_year);
    return scratch;
}

void stamp_stopped_report(generation_report& rep, const generation_cursor& c)
{
    const entity_id         kepler            = c.kepler;
    const settlement_state& kepler_settlement = c.kepler_settlement;
    switch (c.reached)
    {
        case generation_stage::culture:
        {
            era_timelapse scratch;
            const era_timelapse& lapse = migration_lapse_of(c, scratch);
            rep.prehistory_years     = c.culture_round_end_year
                                     - colonisation_start_year;
            rep.prehistory_battles   = 0;   // The migration is a diffusion, not a
            rep.prehistory_conquests = 0;   // contest — COLONISATION.md owns why
            rep.prehistory_foundings = static_cast<int64_t>(kepler_settlement.regions.size());
            for (generation_report::body_entry& be : rep.bodies)
                if (be.id == kepler)
                {
                    be.settlement           = kepler_settlement;
                    be.prehistory_timelapse = lapse;
                    break;
                }
            break;
        }

        case generation_stage::empires:
        case generation_stage::exploration:
        case generation_stage::industrialisation:
            for (generation_report::body_entry& be : rep.bodies)
                if (be.id == kepler) { be.settlement = kepler_settlement; break; }
            break;

        case generation_stage::none:
        case generation_stage::life_gate:
        case generation_stage::tail:
            break;
    }
}

// The Culture round's own ending (BL-871, BL-914): what a build stopped after
// the migration hands its caller. Nothing else runs it -- a whole build never
// publishes the migration to the tap, and its report reads the later spans.
void publish_migration_round(generation_cursor& c)
{
    generation_progress* const progress               = c.progress;
    generation_report* const   report                 = c.report;
    const settlement_state&    kepler_settlement      = c.kepler_settlement;
    const int64_t              culture_round_end_year = c.culture_round_end_year;
    era_timelapse              scratch;
    const era_timelapse&       migration_lapse        = migration_lapse_of(c, scratch);

    // BL-914: round 3 gets the same tap round 4 does. `run_settlement`
    // itself is not instrumented (out of this item's files), so this is
    // ONE publish of the finished migration record rather than a
    // growing one — but it still lands here, on the worker thread,
    // before `make_hard_coded_world` returns and long before the
    // std::async future resolves on the app side. So the renderer's
    // playhead can start moving as soon as this publish happens rather
    // than waiting for the future AND the report-to-lapse conversion
    // both to finish, which is the whole gap this item closes.
    if (progress != nullptr && progress->lapse_tap != nullptr)
    {
        // Geometry alongside ownership, same reasoning as round 4's
        // per-founding publish (history_sim.cpp): the renderer cannot
        // draw a single tile without a region position.
        std::vector<int32_t>     tap_region_col;
        std::vector<int32_t>     tap_region_row;
        std::vector<std::string> tap_region_name;
        tap_region_col.reserve(kepler_settlement.regions.size());
        tap_region_row.reserve(kepler_settlement.regions.size());
        tap_region_name.reserve(kepler_settlement.regions.size());
        for (const region& r : kepler_settlement.regions)
        {
            tap_region_col.push_back(r.col);
            tap_region_row.push_back(r.row);
            tap_region_name.push_back(r.name);
        }
        progress->lapse_tap->publish_regions(tap_region_col, tap_region_row,
                                             tap_region_name);
        progress->lapse_tap->publish(
            migration_lapse.changes, migration_lapse.culture_changes,
            migration_lapse.events,
            static_cast<int32_t>(culture_round_end_year));
    }

    if (report) stamp_stopped_report(*report, c);
}

// ---------------------------------------------------------------------------
// STAGE 3 -- THE EMPIRES SPAN (bump 8), 400 BCE -> 1200. Folds the 1200 handoff
// (`c.pass_one`) the Exploration span resumes from, and records the span's own
// report and fixture counters.
// ---------------------------------------------------------------------------
void run_empires(generation_cursor& c)
{
    const world&                   w                   = c.w;
    const world_params&            params              = c.params;
    generation_report* const       report              = c.report;
    generation_progress* const     progress            = c.progress;
    const works_registry* const    works               = c.works;
    era_minus_one_fixture* const   fixture             = c.fixture;
    const entity_id                kepler              = c.kepler;
    creed_state&                   kepler_creeds       = c.kepler_creeds;
    settlement_state&              kepler_settlement   = c.kepler_settlement;
    std::vector<history_corridor>& kepler_corridors    = c.kepler_corridors;
    std::vector<grudge>&           kepler_grudges      = c.kepler_grudges;
    int32_t&                       kepler_grudge_cap   = c.kepler_grudge_cap;
    std::vector<std::string>&      kepler_polity_names = c.kepler_polity_names;

    // ------------------------------------------------------------------
    // The year-tick sim, wired into generation (Ben, 2026-08-12).
    //
    // run_settlement founds regions and stops. Below the industrial era
    // it deliberately leaves the rest to "the year-tick sim", and that sim
    // HAS EXISTED SINCE BL-271 WITHOUT EVER BEING CALLED HERE — its only
    // caller was the tile inspector. So the campaign opened onto a world
    // that had been settled and then stood perfectly still: no wars, no
    // borders that had ever moved, nothing to inherit.
    //
    // Ben's ask, and the acceptance test for this block: "there is turmoil
    // at the beginning of the campaign... some losing / winning bodies, and
    // the game FEELS alive right from the first tick."
    //
    // 400 years at 4 years a tick — his figure. 100 decision rounds, ~110 ms
    // measured, against a generation budget of one minute that the whole
    // chain currently spends 2.4 s of.
    bump(c, 8);
    // THE GATE AND THE PARAMS ARE DERIVED, NOT AUTHORED HERE (BL-462).
    //
    // Every line of this invocation used to be written out at this one site,
    // where no other caller could read it — so every Era -1 harness took
    // `history_sim_params`'s struct default instead (4000 BCE -> 0 CE on six
    // bands, 136 rounds, against generation's 400 years on one 4-year band,
    // 100 rounds) and no check in the project measured the run that actually
    // generates a world. The derivations now live in era_minus_one.hpp and
    // the harnesses call the same ones. This block's BEHAVIOUR is unchanged:
    // the helpers reproduce it line for line.
    //
    // The settlement clause stays here because it is not a question about
    // params — `era_minus_one_fixture::ran` is the answer that includes it.
    if (era_minus_one_enabled(params) && !kepler_settlement.regions.empty())
    {
        c.era_ran = true;
        c.terrain = build_sim_terrain(w, kepler, home_grid_width, home_grid_height);
        const sim_terrain_arrays& terr = c.terrain;

        const history_sim_params hp    = era_minus_one_sim_params(params);
        const uint32_t           hseed = era_minus_one_sim_seed(params);

        // THE CAPTURE (BL-462). Everything a re-run needs that cannot be
        // re-derived from the report: the settlement BEFORE the sim mutates
        // it in place, the creeds the polity aggressions are read off, the
        // terrain, and the works pointer. Taken here, at the one call site,
        // so a harness constructs nothing of its own and has nothing left to
        // drift on. Costs nothing when no fixture was asked for.
        if (fixture != nullptr)
        {
            fixture->ran        = true;
            fixture->body       = kepler;
            fixture->gw         = home_grid_width;
            fixture->gh         = home_grid_height;
            fixture->settlement = kepler_settlement;
            fixture->creeds     = kepler_creeds;
            fixture->terrain    = terr;
            fixture->params     = hp;
            fixture->seed       = hseed;
            fixture->works      = works;
        }

        // The one pass long enough to earn the loading screen's inner bar
        // (~23 s of the ~25 s total): announce the year span, hand the sim
        // the year counter, and clear the announcement when the pass ends.
        if (progress != nullptr)
        {
            progress->sub_progress.store(0, std::memory_order_relaxed);
            progress->sub_total.store(
                static_cast<int>(hp.stop_year - hp.start_year),
                std::memory_order_relaxed);
        }

        const history_sim_state hs =
            run_history_sim(kepler_settlement, &kepler_creeds, terr.view(),
                            home_grid_width, home_grid_height, hp,
                            hseed,
                            progress != nullptr ? &progress->sub_progress
                                                : nullptr,
                            works, // BL-321: the Era -1 works table, or null.
                            progress != nullptr ? progress->lapse_tap
                                                : nullptr); // BL-914: null off the wizard's path.

        if (progress != nullptr)
            progress->sub_total.store(0, std::memory_order_relaxed);

        // BL-911: fold into the pass 1 -> pass 2 handoff HERE, while `hs`
        // and the now-final `kepler_settlement` ownership are both still
        // live, so the stamp pass below reads the crossed record rather
        // than reaching back into live sim state. `kepler_settlement` is
        // the ownership read `make_pass_one_output` wants — `run_history_sim`
        // took it by reference and wrote every ownership change into it in
        // place, so by this line it already holds the map at the epoch.
        c.pass_one = make_pass_one_output(
            kepler_settlement, hs, &kepler_creeds);
        const pass_one_output& kepler_pass_one = c.pass_one;

        // BL-969: THE VALIDATOR RUNS HERE, NOT ONLY IN A HARNESS -- see
        // `record_handoff_violation` for what a violation does and does not do.
        {
            std::string why;
            if (!pass_one_output_valid(kepler_pass_one, &why, &kepler_creeds))
                record_handoff_violation(c, "pass_one_output", why);
        }
        // BL-1287: THE RISE AND FALL IS ALWAYS HIT (GENERATION_STRATEGY.md sec
        // History patterns). A miss is a defect, recorded loudly as the
        // nation totals' is, never shipped as an outcome.
        if (hs.rise_fall_missed)
            record_pattern_miss(c, "rise_and_fall",
                                     "realm " + std::to_string(hs.rise_fall_realm) + " peaked at "
                                         + std::to_string(hs.rise_fall_peak_pm) + " per mille in "
                                         + std::to_string(hs.rise_fall_peak_year) + ": " + hs.rise_fall_why);
        // BL-1288: THE LATE CULTURE IS ALWAYS HIT -- its Empires half (chosen,
        // holding a realm at the close, lagging). A miss is a recorded defect.
        if (hs.late_culture_missed)
            record_pattern_miss(c, "late_culture",
                                     "culture " + std::to_string(hs.late_culture) + " at the Empires close (level "
                                         + std::to_string(hs.late_culture_level) + "): " + hs.late_culture_why);

        // BL-768/BL-911: the corridors the history walked, filtered to the
        // ones a surviving polity still holds an end of (§ The network is
        // the estate, and it crosses) — never the raw `hs.supply_corridors`
        // record, which carries corridors held by realms that fell too.
        kepler_corridors = kepler_pass_one.surviving_corridors;

        // BL-898: the directed grudge table, out of the block with the
        // corridors. READ FROM THE STRUCT (BL-969), not `hs.grudges`: the
        // struct is the whole of what crosses, and a consumer that reached
        // past it into the live sim state was the drift the validator
        // above exists to catch. Sparse, so the copy is a few dozen rows.
        kepler_grudges    = kepler_pass_one.grudges;
        kepler_grudge_cap = static_cast<int32_t>(hp.grudge_cap);
        kepler_polity_names = polity_names_at_close(kepler_pass_one.polities); // BL-1089
        c.kepler_polity_seats = polity_seats_at_close(kepler_pass_one.polities); // BL-1310
        c.kepler_last_span   = 1;
        c.kepler_polity_industrial_years =
            polity_industrial_years_at_close(kepler_pass_one.polities); // BL-1159

        // The sim narrates through the same history_event shape the other
        // generation passes use, so its wars join the world log without a
        // new case anywhere.
        //
        // A DELIBERATE `hs.` READ PAST THE FOLD (BL-969): the narrative
        // log is not on the doc's list of what crosses the handoff -- it
        // is the biography the ledgers print, joined to the settlement
        // record here for presentation, and nothing downstream computes
        // from it. Carrying it in the struct would widen the contract to
        // a table no consumer reads as data.
        kepler_settlement.history.insert(kepler_settlement.history.end(),
                                         hs.history.begin(), hs.history.end());

        // THE EMPIRES SPAN'S OWN COUNTERS, at the end of its own stage (BL-1084).
        // They sat after the two later spans in the single call; neither span
        // writes these fields, so the move is invisible to every reader.
        //
        // Report what the era actually produced, into the generation record
        // rather than to stdout. The acceptance test for this block is
        // behavioural ("turmoil... losing / winning bodies"), and a block
        // that silently produced a peaceful world would otherwise look
        // identical to one that was never called — which is exactly how
        // this sim went unwired for so long.
        //
        // DELIBERATE `hs.` READS PAST THE FOLD (BL-969): the four counters
        // are the record of the run, not items on the doc's list of what
        // crosses, and nothing at world setup computes from them. The
        // time-lapse, by contrast, IS on the struct (`pass_one_output::
        // timelapse`, folded from this same `hs`), so it is read there.
        if (report != nullptr)
        {
            report->prehistory_battles   = hs.battles;
            report->prehistory_conquests = hs.conquests;
            report->markets_destroyed_by_conquest[0] = hs.markets_destroyed; // BL-1125
            report->markets_destroyed_regions[0] = hs.markets_destroyed_regions;
            report->prehistory_foundings = hs.foundings;
            report->prehistory_years     = hs.years;
            // NR-733: the ownership history itself, so the Ages view can
            // REPLAY the era rather than re-running it. Recorded at the one
            // call site that ran it, which is what makes it generation's own
            // era and not a second construction of one.
            //
            // Onto the CRADLE'S OWN ENTRY, because that is the body the era
            // was fought over — every other entry keeps an empty record, and
            // the view reads empty as "never settled".
            for (generation_report::body_entry& be : report->bodies)
                if (be.id == kepler)
                    be.prehistory_timelapse = kepler_pass_one.timelapse;
        }

        // The same four counts into the fixture, so a harness holding one
        // can bind its re-run against them without also needing a report.
        // (`hs.` reads by design, as the Exploration stage's fixture block:
        // a fixture captures the live sim state, BL-969.)
        if (fixture != nullptr)
        {
            fixture->battles   = hs.battles;
            fixture->conquests = hs.conquests;
            fixture->foundings = hs.foundings;
            fixture->years     = hs.years;
        }
    }
}

// ---------------------------------------------------------------------------
// STAGE 4 -- THE EXPLORATION SPAN, 1200 -> 1660 (re-captions bump 8). Nested in
// the era: it runs only where the Empires span ran. Folds the 1660 handoff
// (`c.exploration`) the Industrialisation span resumes from.
// ---------------------------------------------------------------------------
void run_exploration(generation_cursor& c)
{
    if (c.history_closed)
    {
        std::fprintf(stderr, "make_hard_coded_world: the Exploration span refused -- the "
                             "history was closed at an earlier stop (close_stopped_generation)\n");
        return;
    }
    const world_params&            params                   = c.params;
    generation_report* const       report                   = c.report;
    generation_progress* const     progress                 = c.progress;
    const works_registry* const    works                    = c.works;
    era_minus_one_fixture* const   fixture                  = c.fixture;
    const entity_id                kepler                   = c.kepler;
    creed_state&                   kepler_creeds            = c.kepler_creeds;
    settlement_state&              kepler_settlement        = c.kepler_settlement;
    std::vector<history_corridor>& kepler_corridors         = c.kepler_corridors;
    std::vector<grudge>&           kepler_grudges           = c.kepler_grudges;
    int32_t&                       kepler_grudge_cap        = c.kepler_grudge_cap;
    std::vector<int64_t>&          kepler_polity_treasuries = c.kepler_polity_treasuries;
    std::vector<std::string>&      kepler_polity_names      = c.kepler_polity_names;
    const sim_terrain_arrays&      terr                     = c.terrain;
    const pass_one_output&         kepler_pass_one          = c.pass_one;

    // ------------------------------------------------------------
    // BL-931/BL-946 — THE EXPLORATION SPAN, 1200 -> exploration_stop_year,
    // on the SAME engine, immediately after the Empires round
    // closes above. Gated on `exploration_sim_enabled(params)`
    // (default TRUE since BL-946) so a caller can still opt out, and
    // never reached by a build stopped at the Empires stage -- the wizard's
    // OWN Empires-round launch (`gen_cfg.stop_after_ancient_era`) — that
    // round wants only the Empires history and must not pay for a
    // span it discards (BL-1084: the stop chooses the stage, not a gate).
    //
    // BL-956: WHEN THE SPAN RUNS, IT HANDS FORWARD ITS OWN VALUE.
    // The span is folded into `exploration_output` right after it
    // closes, and `kepler_corridors` / `kepler_grudges` above are
    // REPLACED by that value's 1660 grudges and surviving network
    // (filtered over THIS span's dead) — EXPLORATION.md § What this
    // phase hands Industrialisation: "A campaign that opens on the 1660
    // political map must not open on 1200's resentments and 1200's
    // roads." When the span does not run, the Empires values stand.
    if (c.era_ran && exploration_sim_enabled(params) && !kepler_pass_one.polities.empty())
    {
        c.exploration_ran = true;
        history_sim_params ep = exploration_sim_params(params);
        ep.resume_polities  = &kepler_pass_one.polities;
        ep.resume_grudges   = &kepler_pass_one.grudges;
        ep.resume_contacts  = &kepler_pass_one.contacts;
        ep.resume_corridors = &kepler_pass_one.surviving_corridors;
        // BL-1049: the civilisation and creed records the carried
        // indices point into cross here exactly as they cross at 1660
        // (the Industrialisation call below), so the span continues
        // the numbering instead of reopening both tables at 0 under
        // the Empires span's indices. Data, not a seed: what this span
        // coins still draws on its own stream (BL-1083).
        ep.resume_civilisations    = &kepler_pass_one.civilisations;
        ep.resume_universal_creeds = &kepler_pass_one.universal_creeds;

        // BL-937: the PRE-sim capture, taken before this call mutates
        // `kepler_settlement`/`kepler_creeds` in place — see the field
        // comments on `era_minus_one_fixture::pre_exploration_*` for
        // why a harness needs these rather than the post-sim state.
        if (fixture != nullptr)
        {
            fixture->pre_exploration_settlement = kepler_settlement;
            fixture->pre_exploration_creeds     = kepler_creeds;
            fixture->pre_exploration_polities   = kepler_pass_one.polities;
            fixture->pre_exploration_grudges    = kepler_pass_one.grudges;
            fixture->pre_exploration_corridors  = kepler_pass_one.surviving_corridors;
            fixture->pre_exploration_civilisations    = kepler_pass_one.civilisations;    // BL-1049
            fixture->pre_exploration_universal_creeds = kepler_pass_one.universal_creeds; // BL-1049
        }

        // BL-946: the loading screen's sub-bar AND the live lapse tap,
        // same `progress` pointer the Empires call above already
        // reads — so the wizard's new Exploration round gets the same
        // "wait is the round" live map the Empires round has, rather
        // than a silent hang followed by a populated map on landing.
        //
        // AND IT SAYS WHICH SPAN IT IS RUNNING (Ben, 2026-09-16). The
        // label was last set to "Running the ancient era" at stage 8
        // and never moved, so this pass counted ITS OWN 460 years
        // under the previous pass's name — "year 397 of 460" while the
        // line above said the ancient era, which is 1,600 years long.
        // A counter and a caption that describe different spans are
        // worse than either alone.
        enter_step(c, 13); // the exploration age (BL-1072: its own weight)
        if (progress != nullptr)
        {
            progress->sub_progress.store(0, std::memory_order_relaxed);
            progress->sub_total.store(
                static_cast<int>(ep.stop_year - ep.start_year),
                std::memory_order_relaxed);
        }

        const history_sim_state kepler_exploration_hs = run_history_sim(
            kepler_settlement, &kepler_creeds, terr.view(),
            home_grid_width, home_grid_height, ep,
            exploration_sim_seed(params),
            progress != nullptr ? &progress->sub_progress : nullptr,
            works,
            progress != nullptr ? progress->lapse_tap : nullptr); // BL-946: wired.

        if (progress != nullptr)
            progress->sub_total.store(0, std::memory_order_relaxed);

        kepler_settlement.history.insert(kepler_settlement.history.end(),
                                         kepler_exploration_hs.history.begin(),
                                         kepler_exploration_hs.history.end());

        // BL-956: fold the 1660 handoff while `kepler_exploration_hs`
        // and the now-final `kepler_settlement` ownership are both
        // live, then let world setup read ITS grudges and corridors.
        // BL-1288: ...and its Exploration half (colonised by another culture).
        if (kepler_exploration_hs.late_culture_missed)
            record_pattern_miss(c, "late_culture",
                                     "culture " + std::to_string(kepler_exploration_hs.late_culture)
                                         + " in Exploration (level " + std::to_string(kepler_exploration_hs.late_culture_level)
                                         + "): " + kepler_exploration_hs.late_culture_why);

        c.exploration = make_exploration_output(
            kepler_settlement, kepler_exploration_hs, &kepler_creeds);
        const exploration_output& kepler_exploration = c.exploration;

        // BL-969: validated on the shipped path, against the live
        // table, same discipline as the Empires fold above. The span
        // wrote `kepler_creeds` in place, so the struct's copy is the
        // 1660 table and this is the check that it is.
        {
            std::string why;
            if (!exploration_output_valid(kepler_exploration, &why, &kepler_creeds))
                record_handoff_violation(c, "exploration_output", why);
        }

        kepler_corridors  = kepler_exploration.surviving_corridors;
        c.kepler_sea_legs = kepler_exploration.sea_legs; // BL-1098: the lane stamp's record
        c.kepler_trade_record = kepler_exploration.trade_record; // BL-1268: the record Marketplaces are retrofitted from
        kepler_grudges    = kepler_exploration.grudges;
        kepler_grudge_cap = static_cast<int32_t>(ep.grudge_cap);

        // BL-975: THE TREASURIES CROSS TOO. Read off the handoff
        // struct's own region table, not the live sim state, because
        // this is on EXPLORATION.md's list of what the span hands
        // forward (BL-956 named it first). Summed per polity over the
        // regions it holds at 1660 — the chest is a fact about the
        // ground and the flag over the ground owns it (settlement.hpp,
        // `region::treasury`) — in ascending region order, as
        // integers, so the sum is exact. `generate_nations` Pass 7
        // converts it once (NATION_GENERATION.md § Pass 7). One rule
        // for every close world setup reads (BL-1053):
        // `polity_treasuries_at_close`.
        kepler_polity_treasuries = polity_treasuries_at_close(kepler_exploration.regions);
        kepler_polity_names      = polity_names_at_close(kepler_exploration.polities); // BL-1089
        c.kepler_polity_seats = polity_seats_at_close(kepler_exploration.polities); // BL-1310
        c.kepler_last_span   = 2;
        c.kepler_polity_industrial_years =
            polity_industrial_years_at_close(kepler_exploration.polities); // BL-1159

        if (fixture != nullptr)
            fixture->exploration_handoff = kepler_exploration;

        // BL-937: hand the sweep harness the span's real input and
        // output, on the same capture-not-re-derive footing as the
        // Empires block above. Costs nothing when no fixture was
        // asked for.
        //
        // DELIBERATE `kepler_exploration_hs` READS PAST THE FOLD
        // (BL-969): the fixture IS a capture of the live sim state --
        // that is what a harness re-running the span against
        // generation's own outcome needs -- so it takes the sim's
        // state by design, beside the handoff value it also holds.
        if (fixture != nullptr)
        {
            fixture->exploration_ran    = true;
            // BL-1053: no pointer into `kepler_pass_one`, which
            // lives on the cursor and dies with it (BL-1084).
            fixture->exploration_params = without_resume_pointers(ep);
            fixture->exploration_seed   = exploration_sim_seed(params);
            fixture->pre_exploration_contacts = kepler_pass_one.contacts;
            fixture->exploration_state        = kepler_exploration_hs;
        }

        // BL-946: THE RECORDED RECORD, same discipline as `hs` a few
        // lines below -- recorded once, here, at the one call site
        // that ran it, rather than re-derived by a consumer.
        //
        // DELIBERATE `kepler_exploration_hs` READS PAST THE FOLD
        // (BL-969): the four counters and the time-lapse are the
        // RECORD OF THE RUN for the generation screen and the Ages
        // view, not items on EXPLORATION.md's list of what the span
        // hands forward, and no world-setup consumer computes from
        // them. `exploration_output` carries no time-lapse for that
        // reason; widening it to carry one would put a presentation
        // artefact inside the contract.
        if (report != nullptr)
        {
            report->exploration_years     = kepler_exploration_hs.years;
            report->exploration_battles   = kepler_exploration_hs.battles;
            report->exploration_conquests = kepler_exploration_hs.conquests;
            report->markets_destroyed_by_conquest[1] = kepler_exploration_hs.markets_destroyed; // BL-1125
            report->markets_destroyed_regions[1] = kepler_exploration_hs.markets_destroyed_regions;
            report->exploration_foundings = kepler_exploration_hs.foundings;
            for (generation_report::body_entry& be : report->bodies)
                if (be.id == kepler)
                    be.exploration_timelapse = as_timelapse(kepler_exploration_hs);
        }
    }
}

// ---------------------------------------------------------------------------
// STAGE 5 -- THE INDUSTRIALISATION SPAN, 1660 -> 1960 (re-captions bump 8).
// Nested in Exploration: it runs only where that span ran.
// ---------------------------------------------------------------------------
void run_industrialisation(generation_cursor& c)
{
    if (!c.exploration_ran) return; // THE RUN PREDICATE IS THE NESTING (below)
    if (c.history_closed)
    {
        std::fprintf(stderr, "make_hard_coded_world: the Industrialisation span refused -- the "
                             "history was closed at an earlier stop (close_stopped_generation)\n");
        return;
    }
    world&                         w                        = c.w;
    const world_params&            params                   = c.params;
    generation_report* const       report                   = c.report;
    generation_progress* const     progress                 = c.progress;
    const works_registry* const    works                    = c.works;
    era_minus_one_fixture* const   fixture                  = c.fixture;
    const entity_id                kepler                   = c.kepler;
    const std::vector<entity_id>&  kepler_tiles             = c.kepler_tiles;
    creed_state&                   kepler_creeds            = c.kepler_creeds;
    settlement_state&              kepler_settlement        = c.kepler_settlement;
    std::vector<history_corridor>& kepler_corridors         = c.kepler_corridors;
    std::vector<grudge>&           kepler_grudges           = c.kepler_grudges;
    int32_t&                       kepler_grudge_cap        = c.kepler_grudge_cap;
    std::vector<int64_t>&          kepler_polity_treasuries = c.kepler_polity_treasuries;
    std::vector<std::string>&      kepler_polity_names      = c.kepler_polity_names;
    const sim_terrain_arrays&      terr                     = c.terrain;
    const exploration_output&      kepler_exploration       = c.exploration;

    // --------------------------------------------------------
    // BL-1040 — THE INDUSTRIALISATION SPAN, exploration_stop_year ->
    // industrialisation_stop_year (1660 -> 1960), as its OWN call to
    // the same engine, resumed from `kepler_exploration` above.
    //
    // THE RUN PREDICATE IS THIS BLOCK'S NESTING. It sits inside
    // the block that ran Exploration, so it runs if and only if
    // Exploration ran (Ben, 2026-09-18) -- never on an epoch test
    // of its own. Its own gate is the switch (on by default since
    // BL-1044); `stop_after_exploration` stops the composition
    // BEFORE this stage (BL-1084), so the Exploration round's
    // launch, exploration_sweep and the seed-library fingerprints
    // never pay for it.
    //
    // AFTER THE EXPLORATION FOLD AND VALIDATOR, BEFORE POPULATION
    // CENTRES: centres materialise from the 1960 demography, and
    // everything downstream that reads `kepler_settlement` (the
    // 1200-close market stand, nations, `gen_settlement`) reads
    // the 1960 map.
    //
    // BL-1053: A SPAN THAT CANNOT PLAY IS REFUSED BEFORE IT RUNS.
    // A stop year at or before Exploration's close is a span of no
    // years (or negative ones); run, its close would fail its own
    // validator ("closes on the year it opens") after the settlement
    // had been handed to the sim. Refused here instead, loudly, and
    // world setup reads the 1660 close as if the switch were off.
    const bool span_years_ordered =
        params.industrialisation_stop_year > params.exploration_stop_year;
    if (params.industrialisation_span_enabled && !span_years_ordered)
        std::fprintf(stderr,
                     "make_hard_coded_world: Industrialisation span refused -- industrialisation_stop_year "
                     "%lld is not after exploration_stop_year %lld\n",
                     static_cast<long long>(params.industrialisation_stop_year),
                     static_cast<long long>(params.exploration_stop_year));
    if (params.industrialisation_span_enabled && span_years_ordered)
    {
        // PARAMS FROM EXPLORATION'S DERIVATION, never the Empires
        // round's (era_minus_one.cpp says why), with every table
        // of the 1660 struct as the resume -- BL-1036's lossless
        // set: polities, grudges, contacts, the surviving corridor
        // record, the standing treaties and tribute, and the
        // civilisation and creed records so the numbering
        // continues. Trade flows rebuild from the treaties in the
        // span's first round (the resume pointer's comment).
        history_sim_params dp = industrialisation_sim_params(params);
        dp.resume_polities         = &kepler_exploration.polities;
        dp.resume_grudges          = &kepler_exploration.grudges;
        dp.resume_contacts         = &kepler_exploration.contacts;
        dp.resume_corridors        = &kepler_exploration.surviving_corridors;
        // BL-1097: the sea legs Exploration walked seed the span's own record, so a
        // lane earned by 1660 is still a lane at 1960 (the review's integration line).
        dp.resume_sea_legs         = &kepler_exploration.sea_legs;
        dp.resume_dated_objects    = &kepler_exploration.dated_objects;
        dp.resume_civilisations    = &kepler_exploration.civilisations;
        dp.resume_universal_creeds = &kepler_exploration.universal_creeds;
        const uint32_t dseed = industrialisation_sim_seed(params);

        // BL-1278 -- THE CLOSING ROUNDS' SPEC (closing_rounds.hpp): the
        // ground the tail's carve reads, as a value, and the tail's own seed
        // (run_tail's `params.seed ^ 0x4A71012u`), so the closing rounds plan
        // the floor and the total against the fold that will actually be
        // made. Co-owned by the fixture, so a replay closes the same way.
        auto closing = std::make_shared<closing_rounds_spec>();
        closing->ground           = nation_carve_ground_of(w, kepler_tiles, home_grid_width, home_grid_height);
        closing->nation_seed      = params.seed ^ 0x4A71012u;
        closing->min_nation_tiles = (fixture != nullptr && fixture->harness_floor_tiles > 0)
                                        ? fixture->harness_floor_tiles // harness-only seam (era_minus_one.hpp)
                                        : c.kepler_np.min_nation_tiles;
        closing->keep_city_states = c.kepler_np.keep_city_states;
        closing->total_target     = params.nation_total_target;
        dp.closing_rounds = closing.get();

        // BL-1278 -- THE TOTAL'S LEAN (NATION_GENERATION.md sec The nation
        // count is a target, stage 1; Ben, 2026-10-11): conquest appetite and
        // secession pressure in this span, keyed on the target against the
        // count the span OPENS on (the fold of the 1660 map after the floor --
        // the prediction the closing rounds make at its close). Per mille of
        // the gap, integer, clamped to +-1000:
        //   - APPETITE, both ways, at half weight: a world asked for half its
        //     opening count campaigns 25% harder; one asked for double, 50%
        //     less hard.
        //   - SECESSION, only when MORE nations are wanted: this span carries
        //     no secession floor of its own (0, Empires-only), so the lean
        //     gives it one -- the Empires span's floor, scaled by the gap. When
        //     fewer are wanted it stays 0: there is no secession to lower.
        // Unset target: no lean, dp untouched.
        if (params.nation_total_target > 0)
        {
            const closing_plan open_plan = plan_closing_rounds(
                kepler_settlement.regions, kepler_exploration.polities,
                closing_carve_cells(*closing, kepler_settlement.regions), closing->ground.gw,
                closing->ground.gh, closing->min_nation_tiles, closing->keep_city_states,
                /*total_target=*/0, &closing->ground.sub);
            const int n_open = std::max(1, open_plan.nations_after_floor);
            const int gap_q  = std::clamp((n_open - params.nation_total_target) * 1000 / n_open, -1000, 1000);
            dp.campaign_appetite_q = gap_q / 2;
            if (gap_q < 0)
                dp.secession_supply_floor_q = static_cast<int>(
                    (static_cast<int64_t>(era_minus_one_sim_params(params).secession_supply_floor_q) * (-gap_q))
                    / 1000);
        }

        // THE SPAN OPENS ON THE STRUCT. The region table the
        // resume reads is the handoff's own (equal to the live one
        // at this line -- the fold copied it -- so this moves
        // nothing today, and it keeps the struct the source if a
        // later fold ever differs from the live settlement). The
        // creeds stay the LIVE table: the span coins and folds
        // cultures in place, the naming passes below read it, and
        // the Exploration validator above has just proved it
        // equals `kepler_exploration.cultures` row for row.
        kepler_settlement.regions = kepler_exploration.regions;

        // BL-1051 -- THE SPAN-OPEN SURVEY (INDUSTRY_TREE.md sec The
        // scorer, "Forest is surveyed"). Every region the span
        // opens on is surveyed ONCE, from its own tiles, for fuel
        // and forest -- here because this is the one place both
        // the tiles and the 1660 region table are live (the sim has
        // neither `world&` nor tile ids by design). It writes four
        // NEW fields and nothing else -- two scores and the two
        // unclamped shares they are taken from (BL-1059, NR-900):
        // `energy_q`, the treasury endowment and every gate mean
        // stay as Exploration left them. INSIDE THE SWITCH, so with the span off none of
        // the four is ever written and no digest can see them.
        //
        // AFTER the struct copy above, so the 1660 handoff value
        // itself stays exactly the close Exploration folded (its
        // validator and the seed library read it); the survey is
        // what the span opens ON, not part of what Exploration hands.
        survey_regions_at_span_open(w, kepler_tiles, home_grid_width, home_grid_height,
                                    kepler_settlement.regions);
        if (fixture != nullptr)
            fixture->industrialisation_open_regions = kepler_settlement.regions;

        enter_step(c, 14); // the Industrialisation span (BL-1072: its own weight)
        if (progress != nullptr)
        {
            progress->sub_progress.store(0, std::memory_order_relaxed);
            progress->sub_total.store(
                static_cast<int>(dp.stop_year - dp.start_year),
                std::memory_order_relaxed);
        }

        const gen_clock::time_point t_span_begin = gen_clock::now(); // reported only
        const history_sim_state kepler_industrialisation_hs = run_history_sim(
            kepler_settlement, &kepler_creeds, terr.view(),
            home_grid_width, home_grid_height, dp, dseed,
            progress != nullptr ? &progress->sub_progress : nullptr,
            works,
            progress != nullptr ? progress->lapse_tap : nullptr);
        const int64_t span_ms = ms_between(t_span_begin, gen_clock::now());

        if (progress != nullptr)
            progress->sub_total.store(0, std::memory_order_relaxed);

        // The span's wars join the world log, as Exploration's do.
        kepler_settlement.history.insert(kepler_settlement.history.end(),
                                         kepler_industrialisation_hs.history.begin(),
                                         kepler_industrialisation_hs.history.end());

        // THE 1960 CLOSE, folded while the run and the now-final
        // settlement are both live, and validated on the shipped
        // path against the live creeds AND against the 1660 value
        // it resumed from (BL-969's discipline, one span later) --
        // and against the stop year it was asked to reach (BL-1053).
        const industrialisation_output kepler_industrialisation = make_industrialisation_output(
            kepler_settlement, kepler_industrialisation_hs, &kepler_creeds);
        c.fleet_1960 = kepler_industrialisation.fleet; // BL-1152: the cursor carries the 1960 ledger
        // BL-1278: the floor ran in the history; Pass 2c stands down, and the
        // tail holds the fold to the count the closing rounds planned.
        c.closing_predicted = kepler_industrialisation_hs.closing_predicted;
        if (c.closing_predicted >= 0) c.kepler_np.floor_in_history = true;
        // BL-1310 (NATION_GENERATION.md sec Pass 2e): the cessions relabelled
        // the carve where a region move could not carry them; the tail draws
        // the same relabels, by the receiving region's anchor tile.
        c.kepler_np.cell_overrides.clear();
        for (const auto& [tile, reg] : kepler_industrialisation_hs.closing_cell_overrides)
            if (reg >= 0 && static_cast<std::size_t>(reg) < kepler_settlement.regions.size()
                && kepler_settlement.regions[static_cast<std::size_t>(reg)].anchor >= 0)
                c.kepler_np.cell_overrides.emplace_back(
                    tile, kepler_settlement.regions[static_cast<std::size_t>(reg)].anchor);
        c.kepler_np.polity_core_tiles.assign(kepler_industrialisation_hs.closing_polity_core_tiles.begin(),
                                             kepler_industrialisation_hs.closing_polity_core_tiles.end());
        // The provinces a cession moved as regions: their seeds stand on
        // ceded ground (Pass 5 seats and names nobody by them).
        c.kepler_np.ceded_seed_tiles.clear();
        for (const int32_t reg : kepler_industrialisation_hs.closing_ceded_regions)
            if (reg >= 0 && static_cast<std::size_t>(reg) < kepler_settlement.regions.size()
                && kepler_settlement.regions[static_cast<std::size_t>(reg)].anchor >= 0)
                c.kepler_np.ceded_seed_tiles.push_back(kepler_settlement.regions[static_cast<std::size_t>(reg)].anchor);
        if (kepler_industrialisation_hs.closing_parts_detached > 0 || kepler_industrialisation_hs.closing_provinces_split > 0)
            record_pattern_miss(c, "closing_rounds",
                                std::to_string(kepler_industrialisation_hs.closing_parts_detached)
                                    + " ceded part(s) did not join their receiver, "
                                    + std::to_string(kepler_industrialisation_hs.closing_provinces_split)
                                    + " province(s) split (sec Pass 2e)");
        if (kepler_industrialisation_hs.closing_core_tiles_lost > 0)
            record_pattern_miss(c, "closing_rounds",
                                "the opening cessions moved " + std::to_string(kepler_industrialisation_hs.closing_core_tiles_lost)
                                    + " tile(s) of a realm's core (sec Pass 2e: a cession moves only ground outside a territory)");
        // A TARGET MISSED IS A DEFECT, never a reported outcome (sec The
        // nation count is a target: "both targets are always hit"). The
        // closing rounds stop short only when no legal step is left -- no
        // absorber, or no split that keeps both sides above the floor -- and
        // that is recorded loudly here rather than shipped off target.
        if (kepler_industrialisation_hs.closing_short_of_target)
            record_pattern_miss(c, "closing_rounds",
                                     "the total target " + std::to_string(params.nation_total_target)
                                         + " was not reached: the closing rounds stopped at "
                                         + std::to_string(c.closing_predicted) + " nations");
        // BL-1289: THE WORLD WAR IS ALWAYS HIT (GENERATION_STRATEGY.md sec
        // History patterns). A miss is a defect, recorded loudly, never an outcome.
        if (kepler_industrialisation_hs.world_war_missed)
            record_handoff_violation(c, "world_war",
                                     "war " + std::to_string(kepler_industrialisation_hs.world_war_year) + "-"
                                         + std::to_string(kepler_industrialisation_hs.world_war_peace_year) + ", "
                                         + std::to_string(kepler_industrialisation_hs.world_war_top_engaged)
                                         + " of the top powers engaged: " + kepler_industrialisation_hs.world_war_why);
        {
            std::string why;
            if (!industrialisation_output_valid(kepler_industrialisation, &why, &kepler_creeds,
                                           &kepler_exploration,
                                           params.industrialisation_stop_year))
                record_handoff_violation(c, "industrialisation_output", why);
        }

        // THE RECIPE BAND IS INDUSTRIAL, FOR EVERY NATION (BL-1273;
        // ERAS.md § Where the ladder starts, RESEARCH.md § Who holds
        // technology, Ben 2026-10-10). Every nation starts the
        // campaign at the same tech level, holding nothing, on the
        // industrial band: a start is asymmetric through geography,
        // history, population and the corporate web, never through
        // tech. This used to be derived from the history's industry
        // state (BL-1101's `derive_campaign_band`), which opened a
        // seed on which nobody crossed on the ancient roster; that
        // reading retired with this ruling. The field stays (and is
        // saved) so a load reads it back; `campaign_band_from_world`
        // bands every world industrial regardless.
        w.campaign_band = era_band::industrial;

        // BL-1053 -- WORLD SETUP READS THE 1960 CLOSE, NOT THE 1660
        // ONE. The live settlement the span left (ownership,
        // population, treasury, culture) is already read in place
        // by population centres, naming, the market stand, nations
        // and `gen_settlement`. The hoisted records are what still
        // held Exploration's values, set a few lines above, and
        // they are replaced here off the span's own fold, on the
        // pattern of Exploration's block replacing the Empires
        // values. With the span off none of these lines runs, and
        // setup reads the 1660 close exactly as it did.
        //   - GRUDGES: wars fought after 1660 leave theirs, and a
        //     grudge that decayed by 1960 seeds at its 1960 score;
        //     the cap is the span's own, the scale those scores
        //     were raised on.
        //   - THE SURVIVING NETWORK: roads walked after 1660 are
        //     stamped, and the corridors of realms dead by 1960
        //     are not (the fold filters over the span's dead).
        //     Junction markets count off this same record.
        //   - TREASURIES: summed under the flag over the ground at
        //     1960, so a polity founded after 1660 is credited its
        //     chest and one conquered after 1660 is credited none.
        kepler_corridors         = kepler_industrialisation.surviving_corridors;
        c.kepler_sea_legs        = kepler_industrialisation.sea_legs; // BL-1098: 1960's lanes
        c.kepler_rail_links      = kepler_industrialisation.rail_links; // BL-1255: the span's rail
        merge_trade_record(c.kepler_trade_record, kepler_industrialisation.trade_record); // BL-1268
        kepler_grudges           = kepler_industrialisation.grudges;
        kepler_grudge_cap        = static_cast<int32_t>(dp.grudge_cap);
        kepler_polity_treasuries = polity_treasuries_at_close(kepler_industrialisation.regions);
        kepler_polity_names      = polity_names_at_close(kepler_industrialisation.polities); // BL-1089
        c.kepler_polity_seats = polity_seats_at_close(kepler_industrialisation.polities); // BL-1310
        c.kepler_last_span   = 3;
        c.kepler_polity_industrial_years =
            polity_industrial_years_at_close(kepler_industrialisation.polities); // BL-1159

        // BL-1149 (the review fix): a span run with no works table earns no
        // scale credit and moves no one. Said on every build, like the
        // handoff validators' verdict, so a Lua-free world cannot pass for one
        // that ran the stream.
        if (kepler_industrialisation_hs.industry_scale_inert_rounds > 0)
            std::fprintf(stderr, "make_hard_coded_world: Industrialisation scale credit inert: no works "
                                 "table (%lld rounds; no region earned scale credit and the "
                                 "urbanisation stream moved no one)\n",
                         static_cast<long long>(kepler_industrialisation_hs.industry_scale_inert_rounds));

        // BL-1068: THE RECORDED RECORD, on Exploration's footing
        // above -- the four counters and the time-lapse are the
        // record of the run for the wizard's Industrialisation
        // round, recorded here, at the one call site that ran the
        // span. Write-only: nothing at world setup reads them, so
        // recording cannot steer the world (save_game_version 18).
        if (report != nullptr)
        {
            report->industrialisation_years     = kepler_industrialisation_hs.years;
            report->industrialisation_battles   = kepler_industrialisation_hs.battles;
            report->industrialisation_conquests = kepler_industrialisation_hs.conquests;
            report->markets_destroyed_by_conquest[2] = kepler_industrialisation_hs.markets_destroyed; // BL-1125
            report->markets_destroyed_regions[2] = kepler_industrialisation_hs.markets_destroyed_regions;
            report->industrialisation_foundings = kepler_industrialisation_hs.foundings;
            report->industrialisation_points_from_scale  = kepler_industrialisation_hs.industry_points_from_scale;
            report->industrialisation_stream_moved       = kepler_industrialisation_hs.urbanisation_heads_moved;
            report->industrialisation_stream_within      = kepler_industrialisation_hs.urbanisation_heads_within;
            report->industrialisation_scale_inert_rounds = kepler_industrialisation_hs.industry_scale_inert_rounds;
            for (generation_report::body_entry& be : report->bodies)
                if (be.id == kepler)
                    be.industrialisation_timelapse = as_timelapse(kepler_industrialisation_hs);
        }

        if (fixture != nullptr)
        {
            fixture->industrialisation_ran     = true;
            // BL-1053: no pointer into `kepler_exploration`, which
            // lives on the cursor and dies with it (BL-1084).
            fixture->industrialisation_params  = without_resume_pointers(dp);
            fixture->industrialisation_closing = closing; // keeps `closing_rounds` valid (BL-1278)
            fixture->industrialisation_seed    = dseed;
            fixture->industrialisation_handoff = kepler_industrialisation;
            fixture->industrialisation_state   = kepler_industrialisation_hs;
            // The profile is a process-wide accumulator the NEXT
            // run resets; nothing between the call and this line
            // runs the sim, and it is read only for a harness.
            fixture->industrialisation_rounds  = history_sim_last_profile().decision_rounds;
            fixture->ms_industrialisation      = span_ms;
            // BL-1041: the points' own accrual cost, same footing.
            fixture->ns_industrialisation_industry_points =
                history_sim_last_profile().ns_industry_points;
        }
    }
}

// ---------------------------------------------------------------------------
// THE HISTORY'S CLOSE, after whichever span ran last: the capital market
// shells, population centres, the nation seeding and the city names. The
// tail's first act, and a stopped span build's ending. Runs once.
// ---------------------------------------------------------------------------
void close_history(generation_cursor& c)
{
    if (c.history_closed) return;
    c.history_closed = true;

    world&                          w                        = c.w;
    const world_params&             params                   = c.params;
    era_minus_one_fixture* const    fixture                  = c.fixture;
    const entity_id                 kepler                   = c.kepler;
    const creed_state&              kepler_creeds            = c.kepler_creeds;
    settlement_state&               kepler_settlement        = c.kepler_settlement;
    nation_params&                  kepler_np                = c.kepler_np;
    const std::vector<int64_t>&     kepler_polity_treasuries = c.kepler_polity_treasuries;
    const std::vector<std::string>& kepler_polity_names      = c.kepler_polity_names;
    std::vector<int>&               kepler_region_polity     = c.kepler_region_polity;
    std::vector<entity_id>&         capital_market_shells    = c.capital_market_shells;

    // The shells stand only where the era ran: they sat inside its gate.
    if (c.era_ran)
    {
        // --- BL-910: capitals and markets stand at the 1200 CE close ---
        //
        // `run_history_sim` marked `region::has_market` on every living
        // polity's capital (CIVILISATION.md sec Capitals exist at the
        // close) -- a PLACE AND A VISIBLE CONDITION, not an order book:
        // the market spawned here is default-constructed (no supply, no
        // demand, no price, no inventory) except for its anchor. It is a
        // SEPARATE mechanism from the BL-768 resource/junction carve
        // below, which prices and populates the campaign's own market
        // set once population centres exist; that carve is unchanged and
        // this block does not fold into it, only stands ahead of it.
        {
            const std::vector<entity_id>& grid = body_tile_grid(w, kepler);
            if (static_cast<int>(grid.size()) >= home_grid_width * home_grid_height)
            {
                // Each land cell's region (`nearest_region`), built on the first
                // water anchor and only then: most worlds never need it.
                std::vector<int> cell_region;
                for (std::size_t ri = 0; ri < kepler_settlement.regions.size(); ++ri)
                {
                    const region& rg = kepler_settlement.regions[ri];
                    if (!rg.has_market) continue;
                    if (rg.row < 0 || rg.row >= home_grid_height
                     || rg.col < 0 || rg.col >= home_grid_width)
                        continue;
                    // A MARKET STANDS ON LAND (BL-1138 review): a region's anchor
                    // may be coastal water (BL-777), and a market centred at sea is
                    // one no road reaches. The shell stands on the nearest land tile
                    // OF ITS OWN REGION (the cells `nearest_region` gives it), else
                    // the nearest land of its own polity's regions (`region::nation`
                    // names the polity until the nations are derived) -- squared
                    // grid distance with the column wrap, ties to the lower raster
                    // index -- and, where neither holds land, on the nearest land
                    // tile there is (counted). The ANCHOR stays its binding: the fold's port gate
                    // reads the shell's region through it (`c.capital_shell_anchor`).
                    const entity_id region_anchor =
                        grid[static_cast<std::size_t>(rg.row) * home_grid_width
                             + static_cast<std::size_t>(rg.col)];
                    if (region_anchor == null_entity) continue;
                    entity_id anchor_tile = region_anchor;
                    if (const auto ait = w.tiles.find(anchor_tile);
                        ait != w.tiles.end() && is_water(ait->second.substrate))
                    {
                        const std::size_t ncell =
                            static_cast<std::size_t>(home_grid_width) * home_grid_height;
                        if (cell_region.empty())
                        {
                            cell_region.assign(ncell, -1);
                            for (std::size_t ci = 0; ci < ncell; ++ci)
                            {
                                const auto tit = w.tiles.find(grid[ci]);
                                if (tit == w.tiles.end() || is_water(tit->second.substrate)) continue;
                                cell_region[ci] = nearest_region(kepler_settlement,
                                    static_cast<int>(ci % home_grid_width),
                                    static_cast<int>(ci / home_grid_width), home_grid_width);
                            }
                        }
                        auto nearest_land = [&](auto admits) {
                            long long best_d2 = -1;
                            entity_id best = null_entity;
                            for (std::size_t ci = 0; ci < ncell; ++ci)
                            {
                                if (cell_region[ci] < 0 || !admits(cell_region[ci])) continue;
                                const int cc = static_cast<int>(ci % home_grid_width);
                                const int r  = static_cast<int>(ci / home_grid_width);
                                int dc = std::abs(cc - rg.col);
                                dc = std::min(dc, home_grid_width - dc);
                                const long long dr = r - rg.row;
                                const long long d2 = static_cast<long long>(dc) * dc + dr * dr;
                                if (best_d2 < 0 || d2 < best_d2) { best_d2 = d2; best = grid[ci]; }
                            }
                            return best;
                        };
                        const int own = static_cast<int>(ri);
                        entity_id best = nearest_land([&](int cr) { return cr == own; });
                        if (best == null_entity && rg.nation >= 0)
                            best = nearest_land([&](int cr) {
                                return kepler_settlement.regions[static_cast<std::size_t>(cr)].nation
                                       == rg.nation;
                            });
                        // A polity whose every region is seated at sea holds no land
                        // of its own to stand on; the market place is then the nearest
                        // land there is, and counted, so the case is never silent.
                        if (best == null_entity)
                        {
                            best = nearest_land([](int) { return true; });
                            if (best != null_entity && c.report != nullptr)
                                ++c.report->capital_shells_off_realm;
                        }
                        if (best != null_entity) anchor_tile = best;
                    }
                    market_component mc;
                    mc.body        = kepler;
                    mc.centre_tile = anchor_tile;
                    const entity_id shell_id = w.create_entity();
                    w.markets[shell_id] = mc;
                    capital_market_shells.push_back(shell_id);
                    c.capital_shell_anchor.push_back(region_anchor);
                }
            }
        }
    }
    // OUTSIDE the gate, deliberately: a skipped era must read as zero
    // elapsed rather than folding the whole remainder of generation into
    // the era's bucket (BL-754).
    c.clocks.era_end = gen_clock::now();

    // Population centres (BL-610, centres from demography): placed HERE,
    // after the Era -1 sim has grown, warred and plagued the regions'
    // populations, so the centre count and scale distribution are the
    // history's consequence rather than a land-area divisor and an
    // authored weighted draw. Same seed derivation as the pre-BL-610 call
    // site; only the position in the chain and the settlement argument
    // changed.
    generate_population_centres(w, kepler, /*seed=*/params.seed ^ 0x70701001u,
                                &kepler_settlement);

    kepler_np.seed_tiles = settlement_seed_tiles(kepler_settlement);

    // BL-769 — THE HISTORY'S POLITICAL MAP CROSSES THE HANDOFF. Read here,
    // BEFORE `derive_national_character` overwrites `region::nation` with
    // the nation index: until that call the field holds the POLITY id the
    // sim wrote as it ran. Phase 5 folds a polity's regions into one nation
    // instead of growing an independent realm out of each anchor.
    kepler_np.seed_polities = settlement_seed_polities(kepler_settlement);

    // BL-975 — THE HISTORY'S CHESTS CROSS WITH ITS MAP. Indexed by the
    // same polity ids `seed_polities` just read, so Pass 2d can land each
    // polity's treasury on the seed it folds to -- the chest at the same
    // close as the map (1660, or 1960 when the Industrialisation span ran:
    // BL-1053), so a polity's ids and its chest are never two dates.
    // Empty when the Exploration span did not run (opted out, or the
    // wizard's Empires-round launch), which credits nothing. The fixture
    // records exactly what this site handed nation generation.
    kepler_np.polity_treasuries = kepler_polity_treasuries;
    if (fixture != nullptr) fixture->setup_polity_treasuries = kepler_polity_treasuries;

    // BL-1089 — THE NAMES CROSS WITH THE MAP AND THE CHESTS, by the same
    // polity ids, so Pass 5 copies a realm's coined name across instead of
    // coining a second one (NATION_GENERATION.md § Pass 5).
    kepler_np.polity_names = kepler_polity_names;

    // BL-1310 -- THE SEATS CROSS WITH THE NAMES (NATION_GENERATION.md sec
    // Pass 2d, Ben 2026-10-17: the realm's seat at the close is always the
    // nation's capital tile). Per polity id, the raster tile of its seat
    // region's anchor -- which may stand on coastal water; the tail then
    // seats the nation on its nearest own land -- or -1 for a dead realm.
    kepler_np.polity_seat_tiles.assign(c.kepler_polity_seats.size(), -1);
    for (std::size_t p = 0; p < c.kepler_polity_seats.size(); ++p)
    {
        const int sr = c.kepler_polity_seats[p];
        if (sr < 0 || static_cast<std::size_t>(sr) >= kepler_settlement.regions.size()) continue;
        const region& rg = kepler_settlement.regions[static_cast<std::size_t>(sr)];
        kepler_np.polity_seat_tiles[p] = rg.anchor >= 0 ? rg.anchor : rg.row * home_grid_width + rg.col;
    }

    // BL-898 — THE SAME READ, KEPT FOR THE SAME WINDOW. `seed_polities`
    // above is filtered to anchored regions because `generate_nations`
    // reads it as a parallel array; the grudge seeding needs the polity of
    // EVERY region, including the unanchored ones, to work out which nation
    // a polity's ground ended up inside. One line, taken at the one moment
    // `region::nation` still holds a polity id.
    kepler_region_polity.reserve(kepler_settlement.regions.size());
    for (const region& p : kepler_settlement.regions)
        kepler_region_polity.push_back(p.nation);

    // Each anchor carries its region's tongue across into Pass 5, so a
    // nation is named in the speech of the people who settled its core
    // rather than out of a bank of its own (BL-290).
    kepler_np.seed_tongues.reserve(kepler_settlement.regions.size());
    for (const region& p : kepler_settlement.regions)
    {
        if (p.anchor < 0) continue;
        // BL-826 — PLURALITY. A nation is named in ONE tongue, so the
        // distribution has to collapse to a single answer here, and the
        // largest people on the core is it. The same rule city_names.cpp
        // applies to a town, applied to the realm grown from that ground.
        const int pc = p.culture.plurality();
        kepler_np.seed_tongues.push_back(
            pc >= 0 && pc < static_cast<int>(kepler_creeds.cultures.size())
                ? kepler_creeds.cultures[static_cast<std::size_t>(pc)].speech
                : tongue{});
    }

    // Same act for the cities: the placeholder names generate_population_
    // centres coined before there was any culture are replaced with names
    // in the nearest region's tongue.
    name_population_centres(w, kepler, home_grid_width, kepler_settlement, kepler_creeds,
                            /*seed=*/params.seed ^ 0xC17910E6u);
}

// ---------------------------------------------------------------------------
// STAGE 6 -- THE TAIL (bumps 9-12): the history's close, then borders, roads,
// companies, the markets, Selene and Pallas, laws, provinces and garrisons.
// ---------------------------------------------------------------------------
void run_tail(generation_cursor& c)
{
    close_history(c);

    world&                               w                     = c.w;
    const world_params&                  params                = c.params;
    generation_report* const             report                = c.report;
    generation_progress* const           progress              = c.progress;
    era_minus_one_fixture* const         fixture               = c.fixture;
    const world_gen_config&              gen_cfg               = c.gen_cfg;
    const float                          deposit_scalar        = c.deposit_scalar;
    const body_naming&                   naming                = c.naming;
    const resolved_world&                rw                    = c.rw;
    const entity_id                      kepler                = c.kepler;
    const planetology_state&             kepler_pl             = c.kepler_pl;
    const std::vector<entity_id>&        kepler_tiles          = c.kepler_tiles;
    history_ladder_state&                kepler_hist           = c.kepler_hist;
    creed_state&                         kepler_creeds         = c.kepler_creeds;
    settlement_state&                    kepler_settlement     = c.kepler_settlement;
    const nation_params&                 kepler_np             = c.kepler_np;
    const std::vector<history_corridor>& kepler_corridors      = c.kepler_corridors;
    const std::vector<grudge>&           kepler_grudges        = c.kepler_grudges;
    const int32_t                        kepler_grudge_cap     = c.kepler_grudge_cap;
    const std::vector<int>&              kepler_region_polity  = c.kepler_region_polity;
    const std::vector<entity_id>&        capital_market_shells = c.capital_market_shells;
    generation_cursor::clock_state&      clk                   = c.clocks;

    bump(c, 9);
    // BL-1089: the fold's own record — which realm each nation is and which
    // it absorbed — read off the passes and put on the report, so Begin, a
    // load and the seat card all read one derivation (a pure read: filling it
    // draws nothing and changes no branch).
    nation_fold_record kepler_fold;
    const std::vector<entity_id> kepler_nations =
        generate_nations(w, kepler, kepler_tiles, home_grid_width, home_grid_height, kepler_np,
                         /*seed=*/params.seed ^ 0x4A71012u, progress, &kepler_fold);
    // BL-1278 -- THE DRIFT GUARD. The closing rounds planned the fold's count
    // from a preview of this very carve; the fold must produce it. A mismatch
    // means the preview and the carve have parted, and every target built on
    // it is then wrong without saying so -- so it is a handoff violation.
    if (c.closing_predicted >= 0 && static_cast<int>(kepler_nations.size()) != c.closing_predicted)
        record_pattern_miss(c, "closing_rounds",
                                 "the fold made " + std::to_string(kepler_nations.size())
                                     + " nations; the closing rounds planned "
                                     + std::to_string(c.closing_predicted));
    // BL-1310 -- THE SAME GUARD FOR THE STRAIT RULE: after closing rounds the
    // history ceded every exclave, so the tail's tile-level pass has nothing
    // left to cede. A cession there is the plan and the carve parting.
    if (c.closing_predicted >= 0 && kepler_fold.cessions > 0)
        record_pattern_miss(c, "closing_rounds",
                                 "the tail ceded " + std::to_string(kepler_fold.cessions)
                                     + " exclave(s) the closing rounds left (sec Pass 2e)");
    // BL-1310 round 4 review -- the tail's split, checked: every ceded part
    // joined its receiver, and no province was split on a settled world. Both
    // hold by construction; a breach is a handoff violation.
    if (fixture != nullptr)
    {
        fixture->tail_cessions        = kepler_fold.cessions;
        fixture->tail_cessions_split  = kepler_fold.cessions_split;
        fixture->tail_parts_detached  = kepler_fold.parts_detached;
        fixture->tail_provinces_split = kepler_fold.provinces_split;
        fixture->tail_cores_floor_moved = kepler_fold.cores_floor_moved;
        fixture->tail_islet_tiles_carried = kepler_fold.islet_tiles_carried;
        fixture->tail_cores_speck_moved   = kepler_fold.cores_speck_moved;
    }
    if (kepler_fold.parts_detached > 0 || kepler_fold.provinces_split > 0)
        record_pattern_miss(c, "strait_rule",
                            std::to_string(kepler_fold.parts_detached) + " ceded part(s) did not join their receiver, "
                                + std::to_string(kepler_fold.provinces_split) + " province(s) split (sec Pass 2e)");
    // BL-1310 -- EVERY LAUNCH OBEYS THE RULE (NATION_GENERATION.md sec Pass
    // 2e, Ben 2026-10-17). A launch that closed before Industrialisation ran
    // no closing round, so the tail's post-pass took its cessions: each is an
    // event of the LAST SPAN THAT RAN (`exclave_ceded`, kind 42), dated at
    // that span's close, with the same cause line the closing rounds write.
    if (c.closing_predicted < 0 && c.kepler_last_span > 0 && !kepler_fold.cession_log.empty())
    {
        const auto region_at = [&](int32_t tile) -> int {
            if (tile < 0) return -1;
            for (std::size_t r = 0; r < kepler_settlement.regions.size(); ++r)
                if (kepler_settlement.regions[r].anchor == tile) return static_cast<int>(r);
            return -1;
        };
        const auto realm_label = [&](int32_t p) -> std::string {
            if (p >= 0 && static_cast<std::size_t>(p) < c.kepler_polity_names.size()
                && !c.kepler_polity_names[static_cast<std::size_t>(p)].empty())
                return c.kepler_polity_names[static_cast<std::size_t>(p)];
            return p >= 0 ? std::string("a realm") : std::string("the unheld ground around it");
        };
        era_timelapse* lapse = nullptr;
        if (report != nullptr)
            for (generation_report::body_entry& be : report->bodies)
                if (be.id == kepler)
                    lapse = c.kepler_last_span == 1 ? &be.prehistory_timelapse
                          : c.kepler_last_span == 2 ? &be.exploration_timelapse
                                                    : &be.industrialisation_timelapse;
        int32_t close_year = 0;
        if (lapse != nullptr) close_year = lapse->start_year + lapse->years;
        for (const nation_fold_record::cession_record& cr : kepler_fold.cession_log)
        {
            const int reg = region_at(cr.seed_tile);
            const auto slot = [](int v) {
                return (v < 0 || v >= static_cast<int>(lapse_event_none)) ? lapse_event_none : static_cast<uint16_t>(v);
            };
            if (lapse != nullptr)
            {
                lapse_event e;
                e.year   = close_year;
                e.kind   = static_cast<uint8_t>(lapse_event_kind::exclave_ceded);
                e.region = slot(reg);
                e.polity = slot(cr.from_polity);
                e.other  = slot(cr.to_polity);
                lapse->events.push_back(e);
            }
            const std::string ground =
                reg >= 0 ? kepler_settlement.regions[static_cast<std::size_t>(reg)].name : std::string("Ground");
            kepler_settlement.history.push_back(history_event{
                years_from_calendar_year(close_year), chain_stage::legacy,
                ground + ", cut off from " + (cr.from_polity >= 0 ? realm_label(cr.from_polity)
                                                                   : std::string("the ground around it"))
                    + ", is ceded to " + realm_label(cr.to_polity) + " as the old order closes",
                std::string{}});
        }
    }
    if (report != nullptr)
        for (generation_report::body_entry& be : report->bodies)
            if (be.id == kepler)
            {
                be.nation_ids.assign(kepler_nations.begin(), kepler_nations.end());
                be.nation_polity         = kepler_fold.polity;
                be.nation_absorbed_first = kepler_fold.absorbed_first;
                be.nation_absorbed_count = kepler_fold.absorbed_count;
                be.nation_absorbed       = kepler_fold.absorbed;
                break;
            }

    // The political axes are OUTPUTS now (BL-218): expansionism from the
    // border-contest integral, economic_focus from the resource class of the
    // regions settled during industrialisation, ideology from
    // industrialisation timing against neighbours. This overwrites the random
    // Pass 4 draw, which stays as the fallback for bodies with no settlement.
    // BL-1159 (Ben, 2026-10-03): qualification reads the polity's own industrial
    // crossing at the last span's close (POPULATION.md § Qualification).
    derive_national_character(kepler_settlement, kepler_creeds, w,
                              kepler_nations, kepler_tiles, home_grid_width, home_grid_height,
                              &c.kepler_polity_industrial_years);

    // BL-898 — THE GRUDGES BITE. `derive_national_character` has just put the
    // nation index in `region::nation`, and `kepler_region_polity` holds what
    // that same field said one call earlier — so this is the first and only
    // moment both halves of the polity -> nation correspondence exist at once.
    //
    // WHAT THIS IS NOT. It is not a grudge term inside an actor. The Era -1
    // scorer reads nothing new (BL-827's ruling, written at the field in
    // `history_sim.hpp` § Grudges, stands untouched); the record crosses the
    // handoff and becomes SENTIMENT, which is where `RELATIONS.md` § What each
    // quantity was before said it belonged all along. A campaign-era actor that
    // later reads sentiment is reading a quantity with an authority doc and a
    // visible cause, not a hidden weight.
    //
    // THE MAPPING IS NOT 1:1 AND IS NOT MADE SO. `merge_undersized_nations`
    // absorbs realms below the size floor, so a polity can reach the epoch with
    // no nation of its own; its grudges are DROPPED rather than redirected
    // (`grudge_sentiment.hpp` says why). The representative nation of a polity
    // is whichever nation holds the most of its regions, ties to the lowest
    // nation index — an ascending walk over a vector, so the answer cannot
    // depend on a container's layout.
    //
    // BL-956/BL-1053: the table read here is the LAST span's close -- the
    // Industrialisation span's 1960 one when it ran, else Exploration's 1660 one
    // when that ran (see the spans' blocks above); the fixture records exactly
    // what this site was handed.
    if (fixture != nullptr) fixture->setup_grudges = kepler_grudges;
    if (!kepler_grudges.empty() && !kepler_nations.empty()
        && kepler_region_polity.size() == kepler_settlement.regions.size())
    {
        int max_polity = -1;
        for (int pol : kepler_region_polity)
            if (pol > max_polity) max_polity = pol;

        if (max_polity >= 0)
        {
            const std::size_t pcount  = static_cast<std::size_t>(max_polity) + 1;
            const std::size_t ncount  = kepler_nations.size();
            // [polity][nation] region counts. Dense and tiny (~40 x ~40).
            std::vector<int> tally(pcount * ncount, 0);
            for (std::size_t ri = 0; ri < kepler_settlement.regions.size(); ++ri)
            {
                const int pol = kepler_region_polity[ri];
                const int nat = kepler_settlement.regions[ri].nation;
                if (pol < 0 || nat < 0 || static_cast<std::size_t>(nat) >= ncount) continue;
                ++tally[static_cast<std::size_t>(pol) * ncount + static_cast<std::size_t>(nat)];
            }

            std::vector<entity_id> polity_nation(pcount, null_entity);
            for (std::size_t pol = 0; pol < pcount; ++pol)
            {
                int best = -1, best_n = -1;
                for (std::size_t n = 0; n < ncount; ++n)
                {
                    const int c = tally[pol * ncount + n];
                    if (c > best) { best = c; best_n = static_cast<int>(n); }
                }
                if (best > 0 && best_n >= 0)
                    polity_nation[pol] = kepler_nations[static_cast<std::size_t>(best_n)];
            }

            grudge_sentiment_params gsp;
            gsp.score_full = kepler_grudge_cap;

            std::vector<grudge_sentiment_seed> seeds;
            const grudge_sentiment_report grep_ =
                seed_grudge_sentiment(w.sentiment, kepler_grudges, polity_nation, gsp, &seeds);

            // BL-1470: KEEP THE CAUSE (RELATIONS.md § Where a grudge lands: a seeded
            // row carries the war that produced it). One record per row; where two
            // polities' grudges land on one pair the higher score names it, ties to
            // the first in the grudge table's own (from, to) order. The region is
            // kept by NAME — this settlement does not outlive setup.
            for (const grudge_sentiment_seed& s : seeds)
            {
                if (!s.has_cause)
                    continue;
                const std::pair<entity_id, entity_id> key{ s.observer, s.subject };
                const auto have = w.sentiment.seeds.find(key);
                if (have != w.sentiment.seeds.end() && have->second.score >= s.score)
                    continue;
                sentiment_seed_record rec;
                rec.year       = s.cause.year;
                rec.cause_kind = static_cast<uint8_t>(s.cause.kind);
                rec.score      = s.score;
                if (s.cause.region != owner_none
                    && static_cast<std::size_t>(s.cause.region) < kepler_settlement.regions.size())
                    rec.region = kepler_settlement.regions[s.cause.region].name.substr(
                        0, sentiment_seed_region_max);
                w.sentiment.seeds[key] = std::move(rec);
            }

            if (report != nullptr)
            {
                report->grudge_sentiment_rows      = grep_.rows_seeded;
                report->grudge_sentiment_dropped   =
                    grep_.below_floor + grep_.no_successor + grep_.self_pair + grep_.out_of_range;
            }
        }
    }

    // BL-750 — THE TARIFF POSTURE, ENACTED. `derive_national_character` has just
    // put the nation index in `region::nation`, so this is the first moment a
    // nation's inherited protection can be read; the law it bands to is an
    // ordinary `import_tariff` authored by that nation, which is what finally
    // gives NATIONS.md's "vocabulary ahead of its consumer" its instance.
    //
    // THIS IS THE ENACTMENT SEAM, NOT THE DERIVATION (BL-976): the span's
    // end-of-run block writes `polity::protection_q` from the scarcity signals,
    // the trade flows and the cultural preference (BL-1102, the stated formula
    // in history_sim.cpp; INDUSTRIALISATION.md § The boundary owns it), and
    // this is the one path that reads it. A nation whose derived protection
    // sits below the lowest tariff band enacts nothing, which is a legitimate
    // outcome rather than a gap (NATIONS.md § The import tariff's floor).
    seed_national_tariffs(w, kepler_nations,
                          derive_national_protection(
                              kepler_settlement, static_cast<int>(kepler_nations.size())));

    // Coverage (BL-463): the population pass above ran before there were borders,
    // so it could only derive its target from LAND AREA. The NATION term lands
    // here — one founding for each nation that ended up holding no centre at all,
    // which was 61% of them across an eight-seed census before this call existed.
    // It must precede generate_roads (a nation below two centres gets no road
    // lattice) and market seeding (a nation with no centre gets no market), which
    // is why one constant explained the settlement, road and hub gaps at once.
    ensure_national_population_centres(w, kepler, /*seed=*/params.seed ^ 0x70702002u);

    // The coverage foundings were coined after the naming pass ran, so they have
    // no name yet. Re-running it with the SAME seed is byte-stable for every
    // centre that already had one — the pass walks centres in sorted-id order off
    // an independent stream, and the new ids sort last, so the existing prefix of
    // draws is reproduced exactly and only the new centres consume fresh ones.
    name_population_centres(w, kepler, home_grid_width, kepler_settlement, kepler_creeds,
                            /*seed=*/params.seed ^ 0xC17910E6u);

    // Urban ground (BL-612, urban ground stamped): every centre — coverage
    // foundings included, which is why this follows ensure_national — paves a
    // footprint sized by its scale, so city ground is scarce and contested
    // from turn one. RNG-free; perturbs no stream. Runs before
    // generate_corporations so starting assets land on a world whose ground
    // already says where the cities are.
    stamp_urban_land_use(w, kepler, &kepler_settlement); // BL-1130: footprints stop at the cell

    // The creed lines merge into Kepler's biography — the same ladder history
    // the History ledger reads. No pass here pre-computes the story between
    // the start year and the epoch: the year-tick sims produce it live.
    kepler_hist.history.insert(kepler_hist.history.end(),
                               std::make_move_iterator(kepler_creeds.history.begin()),
                               std::make_move_iterator(kepler_creeds.history.end()));
    kepler_creeds.history.clear(); // moved-from; the ladder owns the lines now.

    // The settlement/industrialisation record joins the same biography.
    kepler_hist.history.insert(kepler_hist.history.end(),
                               std::make_move_iterator(kepler_settlement.history.begin()),
                               std::make_move_iterator(kepler_settlement.history.end()));
    kepler_settlement.history.clear(); // moved-from; the ladder owns the lines now.

    if (report)
    {
        for (generation_report::body_entry& be : report->bodies)
        {
            if (be.id != kepler) continue;
            be.state.history.insert(be.state.history.end(),
                                    kepler_hist.history.begin(), kepler_hist.history.end());
            // The region set travels with the report
            // (its `history` is already merged above and stays empty here,
            // matching the continents convention).
            be.settlement = kepler_settlement;
            std::stable_sort(be.state.history.begin(), be.state.history.end(),
                [](const history_event& a, const history_event& b)
                { return a.years_before_epoch > b.years_before_epoch; });
            break;
        }
    }

    // BL-623 (provinces before roads; Ben, 2026-08-25, resolving NR-640 as
    // option c): the homeworld's province partition runs HERE, before
    // generate_roads — the partition reads rivers and urban transforms but NOT
    // roads (the road-bind divisor retired with this reorder), and every
    // settlement-less province receives its anchor founding NOW, so the road
    // pass below stamps the lattice over the COMPLETE settlement set and every
    // anchor joins it like any village. The partition consumes no RNG stream
    // (stateless folds), so inserting it here perturbs nothing around it.
    //
    // Selene and the asteroids do not exist yet — they are authored below,
    // after the homeworld's political pipeline — so this call partitions the
    // bodies that do, and the CANONICAL whole-world partition is rebuilt at
    // the end of this function once every body's tiles exist. The rebuild
    // reproduces this partition byte-identically for the bodies present here:
    // the fill is a pure function of the pre-road world and the seed, none of
    // its inputs (heights, rivers, nation assignment, the non-anchor centre
    // set) changes after this point, and the anchors founded between the two
    // calls are skipped as seeds by their `province_anchor` flag
    // (province_partition_harness P6 is the identity's guard).
    //
    // BL-1382 (the normalising pass, Ben 2026-10-18): this call is also where
    // settled land provinces are evened out — the partition's pass 4 splits
    // the too-large and merges the too-small — so it lands exactly where the
    // ruling puts it: nations final (generate_nations above ran the strait
    // rule; the closing rounds ran inside the history), roads and firms not
    // yet placed. The split pieces' villages are founded just below.
    build_province_partition(w, params.seed ^ 0x50524F56u);

    // BL-611 (province centre anchor): every land province on the settled body
    // holds a centre — the leftover pockets the centre-seeded fill could not
    // reach, and the pieces the normalising pass split off (BL-1382), get a
    // scale-1 anchor founded on their best ground. RNG-free. The
    // re-name is the byte-stable re-run name_population_centres documents (new
    // ids sort last, the existing prefix of draws reproduces exactly); the
    // re-stamp is idempotent and paves only the new anchors' footprints.
    ensure_province_anchor_centres(w, kepler);
    name_population_centres(w, kepler, home_grid_width, kepler_settlement, kepler_creeds,
                            /*seed=*/params.seed ^ 0xC17910E6u);
    stamp_urban_land_use(w, kepler, &kepler_settlement); // BL-1130: footprints stop at the cell

    // THE CAPITAL ON ITS SEAT'S CITY (Ben, 2026-10-26; NATION_GENERATION.md § Pass
    // 2e): every province now holds a centre, so each capital tile moves onto its
    // seat province's anchor before anything downstream (roads, the seat's
    // industry, the Logistic Point hub) reads it. RNG-free; the seat province is
    // unchanged.
    {
        int unseated = 0;
        const int moved = seat_capitals_on_centres(w, &unseated);
        std::printf("[capital] %d capitals moved onto their seat's city (%d without one)\n",
                    moved, unseated);
        std::fflush(stdout);
    }

    // Road network (BL-146): stamp each nation's road lattice onto tile.road_edges — a
    // road is an EDGE between two tiles (BL-1340; LOGISTICS.md § 4), laid between
    // consecutive tiles of each link's A* path,
    // after nations + population centres exist — anchor foundings included
    // (BL-623), so they take local streets and spurs like any village and the
    // off-lattice centre class ends here. Deterministic; no seed of its own —
    // a pure function of the generated tiles/nations/centres.
    bump(c, 10);
    generate_roads(w, kepler, progress); // BL-1072: reports its village walk

    // ANCIENT ROADS, STAMPED FROM THE HISTORY (BL-768; Ben, the eight-phase
    // reorder point 4 — "we should also be laying simple roads to supply
    // provinces"). The Era -1 sim recorded every corridor it moved an army or a
    // founding party along; this stamps those lines onto the tile field at their
    // own ancient tier — traffic, and the works the corridor's two ends raised,
    // never the 1960 qualification percentile the national lattice reads.
    //
    // AFTER generate_roads, and the ordering is argued in road_generation.hpp:
    // stamping takes the max per tile, so this is purely additive and no
    // national road is downgraded, whereas stamping first would re-route the
    // whole national MST off the ancient corridors' cheapened ground.
    //
    // No-op when the era did not run — `kepler_corridors` is empty, and every
    // harness declaring `no_prehistory()` takes exactly that path. BL-956/
    // BL-1053: the set is the last span's surviving network -- the
    // Industrialisation span's 1960 one when it ran, else Exploration's 1660 one.
    if (fixture != nullptr) fixture->setup_corridors = kepler_corridors;
    if (!kepler_corridors.empty())
    {
        std::vector<history_road_node> road_nodes;
        road_nodes.reserve(kepler_settlement.regions.size());
        for (const region& p : kepler_settlement.regions)
            road_nodes.push_back(history_road_node{ p.col, p.row, p.work_reach_mod });
        enter_step(c, 15); // BL-1072: a step of its own, 4-7 s in Release
        stamp_history_roads(w, kepler, road_nodes, kepler_corridors, progress,
                            report != nullptr ? &report->history_roads : nullptr,
                            report != nullptr ? &report->history_road_links : nullptr);
    }

    // SEA LANES, STAMPED FROM THE LANE RECORD (BL-1098; LOGISTICS.md § 4b). Every
    // leg the spans' four writers earned a lane on is laid onto the water along a
    // water-only walk priced with the current, at the spans' own weight and lane
    // tier (`exploration_sim_params`, which the Industrialisation span inherits).
    // Purely water, so its order against the road stamps cannot matter; no-op when
    // no span ran (the record is empty).
    //
    // BL-1153 (NR-955 B): a lane end whose seat has no sea in reach starts from
    // its REALM's nearest coastal seat, so the stamp is handed each region's realm
    // -- the polity holding it at the last close, `kepler_region_polity`, the one
    // table that still says so once `region::nation` holds a nation index. The
    // table must be parallel to the regions; one that is not is a broken handoff
    // and is RAISED here (BL-969's rule: recorded, never repaired). It is still
    // handed as folded, and a region it does not reach reads as "no realm handed"
    // in the stamp's own count, never as an unheld seat.
    if (!c.kepler_sea_legs.empty())
    {
        std::vector<history_road_node> lane_nodes;
        lane_nodes.reserve(kepler_settlement.regions.size());
        for (const region& p : kepler_settlement.regions)
            lane_nodes.push_back(history_road_node{ p.col, p.row, p.work_reach_mod });
        if (kepler_region_polity.size() != kepler_settlement.regions.size())
            record_handoff_violation(c, "sea_lane_realms",
                "kepler_region_polity holds " + std::to_string(kepler_region_polity.size())
                + " rows for " + std::to_string(kepler_settlement.regions.size()) + " regions");
        if (fixture != nullptr) fixture->setup_lane_realms = kepler_region_polity;
        const history_sim_params lp = exploration_sim_params(params);
        stamp_sea_lanes(w, kepler, lane_nodes, c.kepler_sea_legs, kepler_region_polity, lp.sea_lane_tier1_uses,
                        lp.sea_current_weight_q, lp.sea_current_rotation_sense);
    }

    // THE RAIL RECORD (BL-1255; LOGISTICS.md § 4c, INDUSTRIALISATION.md § Who
    // lays rail). The links works-leaning realms laid in the Industrialisation
    // span, recorded as seat-tile pairs for the fold, which lays them between the
    // cities holding market centres (markets are carved after this stage). No-op
    // when the span did not run.
    if (!c.kepler_rail_links.empty())
    {
        std::vector<history_road_node> rail_nodes;
        rail_nodes.reserve(kepler_settlement.regions.size());
        for (const region& p : kepler_settlement.regions)
            rail_nodes.push_back(history_road_node{ p.col, p.row, p.work_reach_mod });
        std::vector<std::pair<int, int>> links;
        links.reserve(c.kepler_rail_links.size());
        for (const history_rail_link& l : c.kepler_rail_links)
            links.emplace_back(static_cast<int>(l.a), static_cast<int>(l.b));
        const rail_stamp_stats rs = stamp_history_rail(w, kepler, rail_nodes, links);
        std::printf("[rail] %d links recorded for the fold of %d (%d skipped)\n",
                    rs.laid, rs.links, rs.skipped);
        std::fflush(stdout);
    }

    // Attach installations to the first two land tiles found in raster order.
    // This lookup used to publish its first tile as `kepler_home_tile` for the
    // player unit stub further down; BL-635 deleted that stub (see below), and
    // with it the only reader outside this block.
    {
        auto land = first_land_tiles(kepler_tiles, w, home_grid_width, home_grid_height, 2);

        const entity_id kepler_extraction = w.create_entity();
        w.buildings[kepler_extraction] = building_component{
            .tile               = land.size() > 0 ? land[0] : null_entity,
            .type               = building_type::extraction_site,
            .workforce_assigned = 0.75f,
        };
        w.stockpiles[kepler_extraction] = stockpile_component{};

        const entity_id kepler_processor = w.create_entity();
        w.buildings[kepler_processor] = building_component{
            .tile               = land.size() > 1 ? land[1] : null_entity,
            .type               = building_type::processing_facility,
            .workforce_assigned = 0.50f,
        };
        w.stockpiles[kepler_processor] = stockpile_component{};
        // BL-1217 D6 (Ben, 2026-10-09): the pre-authored installation keeps its
        // default recipe whatever the want; assign_default_recipes exempts
        // exactly this id.
        w.authored_processor = kepler_processor;
    }

    // BL-132 change (3): corporations generate BEFORE markets, not after --
    // the reorder this item's design calls for, so market carving can read
    // where competing corporations actually cluster, not just raw nation
    // geology. Moved from its old post-market position (below); its own
    // ordering needs are already satisfied here: nations + kepler_settlement
    // exist (Pass 1/2/BL-219 focus), and the pre-authored installations just
    // above are in w.buildings for corporate asset placement to collision-avoid.
    // Corporations: 6-10 actors registered in the generated nations, including
    // the player's (which sets w.player_entity). See CORPORATION_GENERATION.md.
    //
    // BL-1086 — ON A BUDGET WORLD NO ROSTER IS LAID HERE (Ben, 2026-09-26,
    // option A; MARKETS.md § Market centres and seeding). A world whose firms
    // come from the charter budget has its whole web chartered by the landscape
    // search's winner (finish_campaign_world), which removed whatever this stage
    // laid: the roster was generated to be discarded, and the carve below read
    // it. So on such a world this stage lays nothing, and the carve counts the
    // budget's PLANNED charters per nation (`plan_charters_by_nation`) as the
    // competitors it reads — the specialists and firms each nation's centres
    // will charter, spent richest centre first under each body's stop (the
    // density ceiling), as the walk spends them. What the plan cannot see is
    // whether each charter then finds ground: per body the walk charters at most
    // the plan, per nation it can differ by the placements that fail (see
    // `plan_charters_by_nation`).
    //
    // THE BUDGET IS THE ONE finish_campaign_world BUILDS: the same builder
    // (`build_stockpile_budget`) over the same three inputs — the settlement's
    // regions (copied into `world::gen_settlement` at the tail's end), the
    // population carve's founded and dropped slots — at the shipped divisor, and
    // the same spend (`stockpile_charter_spend`). A BUDGET WORLD is the search's
    // own test, the ONE predicate (`read_budget_world`, which the search and the
    // apply also ask), without its one registry-bound step: this stage has no
    // recipe registry, so `charter_spend_world_refusal` is not asked here. Its
    // header says why that step cannot fire under the shipped constants, and
    // what happens if a tune ever lets it.
    //
    // EVERY OTHER WORLD IS TODAY'S, BYTE FOR BYTE: an empty budget (the legacy
    // arc, a no-prehistory fixture), a refused spend, or a budget that opens no
    // specialist lays the world-gen roster below and the carve reads it. The
    // budget read is pure: no entity, no draw, no write.
    bump(c, 11);
    // BL-1168: priced by the same trade reach the close's spend reads, off the
    // same regions, so the carve plans the charters the walk will make.
    const std::vector<std::int64_t> carve_reach =
        stockpile_region_reach(w, kepler_settlement.regions, k_stockpile_charter_reach);
    const stockpile_budget carve_stockpile =
        build_stockpile_budget(&kepler_settlement.regions, w.gen_carve_centres, w.gen_carve_dropped,
                               k_stockpile_price_divisor,
                               carve_reach.empty() ? nullptr : &carve_reach,
                               carve_reach.empty() ? charter_price_reach::world
                                                   : k_stockpile_charter_reach);
    const charter_spend_params carve_spend = stockpile_charter_spend(carve_stockpile);
    const bool carve_budget_world =
        is_budget_world(w, &carve_stockpile.budget, carve_spend, /*reg=*/nullptr);
    std::map<entity_id, charter_nation_plan> carve_planned;
    if (carve_budget_world)
    {
        carve_planned = plan_charters_by_nation(w, carve_stockpile.budget, carve_spend);
        // No roster, so no player corporation: the seat is drawn after the
        // search from the web it charters — the state `remove_specialist_roster`
        // left the world in when this stage still laid one.
        w.player_entity = null_entity;
    }
    else if (!era_minus_one_enabled(params))
    {
        // BL-1404: a world with NO HISTORY (`prehistory_years` 0, the
        // `no_prehistory()` fixture arc) has no stockpile to charter from, and
        // keeps the retired weighted roster so the harnesses built on it have
        // firms to read. The campaign always runs the history, so this never
        // reaches a shipped world; and `finish_campaign_world`'s apply would
        // remove it anyway (`lay_unchartered_world`).
        generate_corporations(w, corporation_params{ .corporation_count = gen_cfg.corporation_count,
                                                     .seed_starting_force = gen_cfg.seed_starting_force },
            /*seed=*/params.seed ^ 0x4A71012u, &kepler_settlement, progress);
    }
    else
    {
        // BL-1404 -- THE LEGACY PATH RETIRES (Ben, 2026-10-23): a world whose
        // history ran but left no charter budget (the legacy arc, a spend that
        // opens nothing) no longer lays `generate_corporations`' weighted roster.
        // It charters nothing and seats nobody; the finish's apply charters
        // nothing either (`lay_unchartered_world`). An empty economy is the
        // honest result. Said once, here.
        w.player_entity = null_entity;
        std::printf("[corporations] no charter budget: nothing chartered, nobody seated "
                    "(BL-1404, the legacy roster retired)\n");
        std::fflush(stdout);
    }

    // BL-1072: step 12 ("Setting up markets, moons and garrisons") is entered HERE, so its caption covers what is
    // actually left -- the markets, the other bodies, laws, provinces and
    // garrisons -- rather than being published after the last of it ran.
    bump(c, 12);

    // BL-1645 (world under 60 s): the Finishing step split into its passes,
    // REPORTED ONLY, on the step clocks' footing above -- the marks land in one
    // fprintf to stderr at the end, gated on the fixture as the step clocks are,
    // and never in a branch, a seed, a hash or a field.
    struct finish_marks
    {
        gen_clock::time_point t = gen_clock::now();
        std::string           line;
        void mark(const char* name)
        {
            const gen_clock::time_point now = gen_clock::now();
            line += ' ';
            line += name;
            line += ':';
            line += std::to_string(ms_between(t, now));
            t = now;
        }
    } fmarks;

    // Kepler markets — population-anchored but RESOURCE-CARVED (BL-096). Markets
    // still anchor to population-centre tiles (catchment routing via market_for_tile
    // partitions the map), but how finely a nation's territory is split into markets
    // is shaped by its tradeable-resource concentration: a resource-rich nation
    // fractures into more markets (a lower population-scale gate admits more of its
    // centres), a barren one folds into its neighbour (a higher gate — its smaller
    // centres get no market and their tiles route to the nearest neighbour's).
    // Nations are the carving actor, so a resource cluster spanning two nations'
    // territory yields two markets. One-pass at world-gen, deterministic; a small
    // seeded jitter varies the borderline split per campaign (fresh XOR offset,
    // uncorrelated with the nation/corp streams). BL-132 layers two more terms
    // onto this same nation-carved gate: the market SITE itself is a
    // resource<->population trade-flow proxy rather than the bare population
    // tile (see trade_flow_proxy_site below), and the concentration driving the
    // gate also reads how many distinct corporations are already competing in
    // the territory (corps_in_nation below), not raw geology alone.
    // Resources outside the tradeable prototype subset stay at base 0 and are never
    // traded. Supply/demand are seeded by the substrate injection each tick.
    {
        const market_component kepler_market_template{
            .body       = kepler,
            .base_price = gen_cfg.kepler_base_price,
        };
        // BL-1841 (markets found and close): HOW THE CARVE PRICES, RECORDED, so a
        // market opened after it (a major's capital market at the finish, a
        // found_market in play) is priced the same way. world_gen.lua is not held in
        // play; the world carries what it needs (market_carve_pricing, saved v112).
        {
            market_carve_pricing& cp = w.carve_pricing;
            cp = market_carve_pricing{};
            cp.body                  = kepler;
            cp.base_price            = gen_cfg.kepler_base_price;
            cp.endemic_source_price  = gen_cfg.endemic.source_price;
            cp.endemic_distance_gain = gen_cfg.endemic.distance_gain;
            for (const endemic_good& e : kepler_pl.endemics)
                cp.endemics.push_back(static_cast<uint8_t>(e.good));
            std::sort(cp.endemics.begin(), cp.endemics.end());
            cp.endemics.erase(std::unique(cp.endemics.begin(), cp.endemics.end()), cp.endemics.end());
        }

        // Per-nation tradeable-resource concentration = mean raw-deposit richness
        // per owned tile over the tradeable subset. Classified against the
        // cross-nation mean into a population-scale gate (2 = fracture, 3 = normal,
        // 4 = fold). Tunable via rich_factor / barren_factor.
        constexpr resource_type tradeable_raws[] = { resource_type::iron_ore,
                                                      resource_type::petroleum,
                                                      resource_type::water,
                                                      resource_type::agricultural_produce };
        const float rich_factor   = gen_cfg.market_carving.rich_factor;   // concentration >= mean × this → fracture (gate 2)
        const float barren_factor = gen_cfg.market_carving.barren_factor; // concentration <  mean × this → fold    (gate 4)

        // BL-132 change (3): how many DISTINCT corporations hold at least one
        // asset in a nation's territory — the actual competing-actor count a
        // reorder to "corps before markets" exists to make available. A
        // territory several corporations are already carving between them
        // reads as more commercially contested than the same raw geology held
        // by none, so it nudges toward fracture (more, finer markets) on top
        // of the geological concentration term below, rather than replacing it
        // — richness says there's something worth trading, corp presence says
        // multiple actors are already trading it.
        //
        // BL-1086: ON A BUDGET WORLD THE COMPETITORS ARE THE BUDGET'S PLANNED
        // CHARTERS (Ben, 2026-09-26, option A) — the specialists and firms each
        // nation's centres will charter under each body's ceiling, counted at
        // bump 11 above — because that world lays no roster to count, and the
        // roster the search will charter is the budget's. The count is the
        // walk's own arithmetic before placement; what ground the search's
        // winner then finds is not knowable here. Every other world counts the
        // laid roster, as always.
        std::map<entity_id, int> corps_in_nation; // std::map → ascending id (deterministic)
        if (carve_budget_world)
        {
            for (const auto& [nid, plan] : carve_planned)
                corps_in_nation[nid] = static_cast<int>(
                    std::min<int64_t>(plan.total(), std::numeric_limits<int>::max()));
        }
        else
        {
            for (const auto& [cid, cc] : w.gen_charters) // BL-1407: the laid charters
            {
                std::unordered_set<entity_id> nations_touched;
                for (const entity_id bid : cc.assets)
                {
                    const auto bit = w.buildings.find(bid);
                    if (bit == w.buildings.end())
                        continue;
                    const auto nit = w.tile_to_nation.find(bit->second.tile);
                    if (nit == w.tile_to_nation.end())
                        continue;
                    nations_touched.insert(nit->second);
                }
                for (const entity_id nid : nations_touched)
                    ++corps_in_nation[nid];
            }
        }
        // THE CARVE LEDGER (BL-1086): what the gate below counted, per nation,
        // and from which source — so a reader can see the carve's competitors
        // rather than infer them from a roster the search has since replaced.
        // Write-only, like every report field.
        if (report != nullptr)
        {
            report->carve_competitors_from_budget = carve_budget_world;
            report->carve_competitors.clear();
            for (const auto& [nid, n] : corps_in_nation)
            {
                generation_report::carve_competitor_row row;
                row.nation      = nid;
                row.competitors = n;
                if (carve_budget_world)
                {
                    const charter_nation_plan& plan = carve_planned.at(nid);
                    row.planned_specialists = plan.specialists;
                    row.planned_firms       = plan.firms;
                }
                report->carve_competitors.push_back(row);
            }
        }
        const float corp_presence_gain = gen_cfg.market_carving.corp_presence_gain;

        std::map<entity_id, float> concentration; // std::map → ascending id (deterministic)
        for (const auto& [nid, nc] : w.nations)
        {
            float sum = 0.0f;
            for (const resource_type rt : tradeable_raws)
                sum += nc.resource_abundance[static_cast<std::size_t>(rt)];
            const float tiles = static_cast<float>(std::max<std::size_t>(1, nc.tiles.size()));
            const auto cit = corps_in_nation.find(nid);
            const int  n_corps = (cit != corps_in_nation.end()) ? cit->second : 0;
            concentration[nid] = (sum / tiles) * (1.0f + corp_presence_gain * static_cast<float>(n_corps));
        }
        // Seeded jitter in ascending nation-id order (deterministic; fresh offset).
        {
            std::mt19937 jitter_rng(params.seed ^ 0xA5310096u);
            std::uniform_real_distribution<float> jitter(0.85f, 1.15f);
            for (auto& [nid, c] : concentration)
                c *= jitter(jitter_rng);
        }
        float mean_conc = 0.0f;
        if (!concentration.empty())
        {
            for (const auto& [nid, c] : concentration)
                mean_conc += c;
            mean_conc /= static_cast<float>(concentration.size());
        }
        auto gate_for_nation = [&](entity_id nid) -> int {
            const auto it = concentration.find(nid);
            if (it == concentration.end() || mean_conc <= 0.0f)
                return 3;
            if (it->second >= mean_conc * rich_factor)   return 2; // fracture: more markets
            if (it->second <  mean_conc * barren_factor) return 4; // fold: fewer markets
            return 3;
        };

        // ------------------------------------------------------------------
        // BL-768 — MARKETS EMERGE WHERE TRADE CONCENTRATED, not from population
        // alone. Ben, the eight-phase reorder point 4: "markets should begin to
        // emerge towards the end of this phase."
        //
        // The gate above is a nation-grain judgement — this nation's geology and
        // its competing corporations — and it says nothing about WHERE inside
        // that territory exchange actually happened. The history now does: every
        // corridor in `kepler_corridors` is a line the era supplied an army or a
        // founding party along, so a region several of them MEET at is a
        // junction, and a junction is where goods change hands.
        //
        // A JUNCTION IS A GRAPH PROPERTY, NOT A TUNED PERCENTILE. Degree — the
        // number of distinct corridors incident on a region — is a plain integer
        // count over a sorted record, so it cannot drift with a container's
        // layout and it needs no threshold argued from a distribution. It is
        // still MEASURED: over `history_sweep 8 --epoch 1960` (2026-09-06) the
        // 4,657 regions of eight worlds grade 1,297 at degree 0, 3,236 at 1-2,
        // and only 124 at 3 or more — the busiest at 66. So three keeps the
        // junction set at 2.7% of regions, which is the difference between a
        // line and a crossing rather than a nudge to the whole map.
        //
        // IT ONLY EVER LOWERS THE GATE, so this term ADDS markets and removes
        // none. Raising it at a quiet region would delete a market the economy
        // is already built on, and "markets emerge" is an emergence rather than
        // a cull. The floor is the existing FRACTURE gate (2), never below it,
        // so a village still never carries a market however many roads meet on
        // it — the ladder's own bottom rung is not moved.
        //
        // AND IT DROPS TO THAT FLOOR OUTRIGHT, rather than by one rung. One rung
        // was the first cut and it is the weaker claim: it only ever helps a
        // centre sitting exactly one scale under its nation's gate, so on the
        // shipping seed it opened no market at all. Dropping to the fracture gate
        // says the stronger and more historical thing — a crossroads fractures
        // into markets as finely as a rich nation's territory does, BECAUSE
        // trade concentrated there. That is an entrepôt on poor ground, which is
        // the shape a barren nation folded into its neighbour could not
        // otherwise produce.
        //
        // BL-1053: the record counted here is the one the road stamp above
        // read -- the last span's surviving network, 1960's when the
        // Industrialisation span ran -- so the markets the campaign opens on stand
        // on the junctions of the map it opens on. Captured at this site too,
        // because this is a second consumer of the record.
        if (fixture != nullptr) fixture->setup_junction_corridors = kepler_corridors;
        constexpr int kMarketJunctionDegree = 3;
        std::vector<int> region_corridor_degree(kepler_settlement.regions.size(), 0);
        for (const history_corridor& c : kepler_corridors)
        {
            if (c.a < region_corridor_degree.size()) ++region_corridor_degree[c.a];
            if (c.b < region_corridor_degree.size()) ++region_corridor_degree[c.b];
        }
        if (report != nullptr)
        {
            report->prehistory_corridors = static_cast<int64_t>(kepler_corridors.size());
            for (const int d : region_corridor_degree)
                if (d >= kMarketJunctionDegree) ++report->prehistory_junctions;
        }
        // `nearest_region` is the canonical read of a region's extent — the same
        // Voronoi over anchors that binds a centre to the region that grew it
        // (BL-783) and names it in that region's tongue. Reusing it is what makes
        // "this centre's region" one answer rather than two.
        auto centre_is_trade_junction = [&](entity_id pop_tile) -> bool {
            if (kepler_corridors.empty()) return false;
            const auto pit = w.tiles.find(pop_tile);
            if (pit == w.tiles.end()) return false;
            const int ri = nearest_region(kepler_settlement, pit->second.grid_x,
                                          pit->second.grid_y, home_grid_width);
            if (ri < 0 || ri >= static_cast<int>(region_corridor_degree.size()))
                return false;
            return region_corridor_degree[static_cast<std::size_t>(ri)]
                   >= kMarketJunctionDegree;
        };

        // Seed markets in ascending centre-id order for deterministic market ids.
        std::vector<entity_id> centre_ids;
        centre_ids.reserve(w.population_centres.size());
        for (const auto& [cid, pcc] : w.population_centres)
            centre_ids.push_back(cid);
        std::sort(centre_ids.begin(), centre_ids.end());

        // BL-132 change (2): markets centre on a static resource<->population
        // trade-flow PROXY rather than sitting exactly on the population tile.
        // Live trade routes don't exist at gen-time, so the proxy is the
        // strongest nearby pull toward a rich deposit: within a bounded radius
        // of the population tile, the site maximising richness/(1+dist^2) wins
        // (a simple gravity model — closer and richer both raise the pull),
        // defaulting back to the population tile itself when nothing nearby
        // beats it (the common case away from a rich cluster, which keeps this
        // a proxy rather than a relocation of every market). Kepler's raster
        // grid, built once here rather than per-market.
        constexpr int    market_gw = home_grid_width, market_gh = home_grid_height;
        constexpr int    proxy_radius = 8; // tiles — a market's plausible catchment reach
        std::vector<entity_id> kepler_tile_ids(
            static_cast<std::size_t>(market_gw * market_gh), null_entity);
        for (const auto& [tid, tc] : w.tiles)
        {
            if (tc.body != kepler)
                continue;
            const int idx = tc.grid_y * market_gw + tc.grid_x;
            if (idx >= 0 && idx < market_gw * market_gh)
                kepler_tile_ids[static_cast<std::size_t>(idx)] = tid;
        }
        auto tile_richness = [&](entity_id tid) -> float {
            const auto it = w.tiles.find(tid);
            if (it == w.tiles.end())
                return 0.0f;
            float sum = 0.0f;
            for (const resource_type rt : tradeable_raws)
                sum += it->second.resource_deposit[static_cast<std::size_t>(rt)];
            return sum;
        };
        auto trade_flow_proxy_site = [&](entity_id pop_tile) -> entity_id {
            const auto pit = w.tiles.find(pop_tile);
            if (pit == w.tiles.end())
                return pop_tile;
            const int pcol = pit->second.grid_x, prow = pit->second.grid_y;

            entity_id best_site  = pop_tile;
            float     best_score = tile_richness(pop_tile); // dist=0 -> /(1+0)
            for (int dr = -proxy_radius; dr <= proxy_radius; ++dr)
            {
                const int row = prow + dr;
                if (row < 0 || row >= market_gh)
                    continue;
                for (int dc = -proxy_radius; dc <= proxy_radius; ++dc)
                {
                    if (dr == 0 && dc == 0)
                        continue;
                    const int col = ((pcol + dc) % market_gw + market_gw) % market_gw;
                    const entity_id cand = kepler_tile_ids[
                        static_cast<std::size_t>(row * market_gw + col)];
                    if (cand == null_entity)
                        continue;
                    // A MARKET STANDS ON LAND (BL-1138 review): an offshore deposit
                    // is never a centre -- no road reaches it.
                    if (const auto cit = w.tiles.find(cand);
                        cit == w.tiles.end() || is_water(cit->second.substrate))
                        continue;
                    const float d2 = static_cast<float>(dr * dr + dc * dc);
                    const float score = tile_richness(cand) / (1.0f + d2);
                    if (score > best_score)
                    {
                        best_score = score;
                        best_site  = cand;
                    }
                }
            }
            return best_site;
        };

        int markets_seeded = 0;
        // BL-1125: the POPULATION tile each carve market was seeded from (its
        // centre is the trade-flow proxy site, up to `proxy_radius` away). The
        // gravity fold's port gate binds a market to a region through this
        // tile, as the junction rule binds a centre (`centre_is_trade_junction`).
        std::map<entity_id, entity_id> market_seed_tile;
        // A capital shell binds through its REGION'S ANCHOR, recorded at its spawn:
        // a shell moved off a water anchor onto land must still bind its own region.
        for (std::size_t k = 0; k < capital_market_shells.size() && k < c.capital_shell_anchor.size(); ++k)
        {
            market_seed_tile[capital_market_shells[k]] = c.capital_shell_anchor[k];
            if (report != nullptr)
                report->capital_shell_anchors.push_back({ capital_market_shells[k], c.capital_shell_anchor[k] });
        }
        for (const entity_id cid : centre_ids)
        {
            const population_centre_component& pcc = w.population_centres.at(cid);
            const auto tile_it = w.population_centre_tile.find(cid);
            if (tile_it == w.population_centre_tile.end())
                continue;
            const auto tc_it = w.tiles.find(tile_it->second);
            if (tc_it == w.tiles.end() || tc_it->second.body != kepler)
                continue;

            // Nation-carved population-scale gate for this centre's owning nation.
            int gate = 3;
            const auto nit = w.tile_to_nation.find(tile_it->second);
            if (nit != w.tile_to_nation.end())
                gate = gate_for_nation(nit->second);
            // BL-768: a centre standing where the history's corridors met is
            // gated as a rich nation's centres are. The GATE moves, not the
            // scale — a trade junction lets a smaller centre carry a market, it
            // does not make the centre big.
            const int nation_gate = gate;
            if (centre_is_trade_junction(tile_it->second))
                gate = std::min(gate, 2);
            // Counted HERE, where both gates are in hand, so the report carries
            // the exact number of markets the history's trade opened rather than
            // a difference between two worlds that do not share a settlement.
            if (report != nullptr && gate < nation_gate && pcc.scale >= gate
                && pcc.scale < nation_gate)
                ++report->markets_from_trade;
            if (pcc.scale < gate)
                continue; // folds into a neighbouring market (routed by market_for_tile)

            market_component mc = kepler_market_template;
            mc.centre_tile = trade_flow_proxy_site(tile_it->second);
            mc.price       = mc.base_price; // start at canonical base
            const entity_id carve_id = w.create_entity();
            w.markets[carve_id] = mc;
            market_seed_tile[carve_id] = tile_it->second;
            ++markets_seeded;
        }
        // Fallback: if no centre qualified, seed one unanchored market.
        if (markets_seeded == 0)
        {
            market_component mc = kepler_market_template;
            mc.price = mc.base_price;
            w.markets[w.create_entity()] = mc;
        }

        // ------------------------------------------------------------------
        // BL-1125 — MARKETS CAN DIE (MARKETS.md § Market centres and seeding).
        // On the whole home-body set — the capital shells and the carve, after
        // the junction rule has lowered every gate it lowers — so the rule
        // removes from the set the emergence produced, never from a part.
        // A folded market's inventory passes to its absorber; its centre pulls
        // nothing after, so its tiles join the nearest standing markets (Ben,
        // 2026-12-07; market_fold.hpp).
        //
        // 1. TWINS FOLD. A market centred on the same tile as a lower-id one
        //    folds into it: two centres whose best site is the same tile have
        //    one market place, and a twin could never win a tile anyway
        //    (catchment ties go to the lowest id).
        {
            const std::set<entity_id> shells(capital_market_shells.begin(),
                                             capital_market_shells.end());
            fmarks.mark("carve");
            const market_fold_tally twins = fold_twin_markets(w, kepler);
            fmarks.mark("twins");
            if (report != nullptr)
            {
                report->markets_folded_twins     = twins.folds;
                report->market_fold_goods_before = twins.inventory_before + twins.pools_before;
                report->market_fold_goods_after  = twins.inventory_after + twins.pools_after;
                report->market_fold_tiles_moved  = twins.catchment_tiles_moved;
                report->market_fold_misrouted    = twins.catchment_misrouted;
                for (const market_fold_record& r : twins.records)
                    if (shells.count(r.folded) != 0) ++report->shells_folded;
            }

            // 2. GRAVITY FOLD. A market inside a larger market's reach folds
            //    into it: trade goes where it concentrates. Larger is
            //    catchment population; reach is a traversal cost, the one
            //    calibrated constant `market_carving.gravity_reach`. A capital
            //    shell folds like any market -- it is a market place, and the
            //    rule is about where trade gathers, not whose court sits there.
            //
            //    A FOLD IS ONE A CONVOY COULD MAKE: a sea leg needs a port at
            //    both ends (SUPPLY.md § Infrastructure gates), so the reach
            //    crosses water only between two markets whose regions hold a
            //    built port at the close (`region::port_stock_q`). A market's
            //    region is the one `nearest_region` binds its POPULATION tile
            //    to -- the tile the carve seeded it from, not its proxy centre,
            //    which is exactly the binding the junction rule above uses. A
            //    capital shell binds through its region's own anchor, recorded at
            //    its spawn (its centre may have moved off a water anchor onto
            //    land). Otherwise the reach is measured over land.
            std::set<entity_id> port_centres;
            for (const auto& [mid, mc] : w.markets)
            {
                if (mc.body != kepler) continue;
                if (w.tiles.find(mc.centre_tile) == w.tiles.end()) continue;
                const auto sit = market_seed_tile.find(mid);
                const entity_id bind_tile = (sit != market_seed_tile.end()) ? sit->second : mc.centre_tile;
                const auto tit = w.tiles.find(bind_tile);
                if (tit == w.tiles.end()) continue;
                const int ri = nearest_region(kepler_settlement, tit->second.grid_x,
                                              tit->second.grid_y, home_grid_width);
                if (ri >= 0 && ri < static_cast<int>(kepler_settlement.regions.size())
                    && kepler_settlement.regions[static_cast<std::size_t>(ri)].port_stock_q > 0)
                    port_centres.insert(mc.centre_tile);
            }
            if (report != nullptr)
                report->ported_market_centres.assign(port_centres.begin(), port_centres.end());
            fmarks.mark("fold_prep");
            const market_fold_tally gravity =
                fold_markets_by_gravity(w, kepler, gen_cfg.market_carving.gravity_reach,
                                        &port_centres);
            fmarks.mark("gravity");
            if (report != nullptr)
            {
                report->markets_folded_gravity  = gravity.folds;
                report->markets_folded_across_water = gravity.folds_across_water;
                report->market_fold_goods_after = gravity.inventory_after + gravity.pools_after;
                report->market_fold_tiles_moved += gravity.catchment_tiles_moved;
                report->market_fold_misrouted   += gravity.catchment_misrouted;
                for (const market_fold_record& r : gravity.records)
                    if (shells.count(r.folded) != 0) ++report->shells_folded;
            }
        }

        // ------------------------------------------------------------------
        // BL-1138 — ROADS PULL TOWARD MARKETS (LOGISTICS.md § 4). HERE, after
        // the folds, because the markets are carved and folded only now, three
        // steps after `generate_roads` and the ancient stamp: this is the first
        // point the final market set exists. Its own pass over the laid
        // network: every market centre joined to its nation's own backbone,
        // each town's road weighed toward its market, and a trunk between
        // neighbouring market centres at the lattice's tier gates, the detour
        // test refusing what the network already serves (road_generation.hpp § Roads pull toward
        // markets). The fold above priced its reach on the network as it stood
        // before this pass and has decided; catchments are grid-nearest, never
        // traversal cost, so nothing this pass lays moves a catchment or a fold.
        fmarks.mark("pre_mroads");
        lay_market_roads(w, kepler,
                         report != nullptr ? &report->market_roads : nullptr,
                         report != nullptr ? &report->market_road_links : nullptr);
        fmarks.mark("market_roads");

        // ------------------------------------------------------------------
        // C -> D: endemic goods are priced BY DISTANCE FROM WHERE THEY GROW
        // (BL-191). This is the whole mercantile mechanic, and it needs no
        // change to the clearing engine: market_component::base_price is already
        // per-market and authored here, so a good is simply cheap at its origin
        // and dear far from it. Supply and demand then push around that base as
        // they do for every other resource.
        //
        // Distance is physical for now. "Geopolitical" earns its meaning when
        // diplomacy and AI behaviour land (Ben, 2026-07-22) — at which point the
        // multiplier below gains a political term rather than being replaced.
        // ------------------------------------------------------------------
        if (!kepler_pl.endemics.empty() && !w.markets.empty())
        {
            const float source_price   = gen_cfg.endemic.source_price;  ///< Cheap where it grows.
            const float distance_gain  = gen_cfg.endemic.distance_gain; ///< Multiplier across the globe.
            constexpr int   gw = home_grid_width, gh = home_grid_height;

            for (const endemic_good& e : kepler_pl.endemics)
            {
                const std::size_t ri = static_cast<std::size_t>(e.good);

                // Where it actually grows. Gathered once per good from w.tiles'
                // unordered walk — safe, because the only consumer below takes a
                // min over the set, which is order-independent.
                std::vector<std::pair<int, int>> sources;
                for (const auto& [tid, tc] : w.tiles)
                    if (tc.body == kepler && tc.resource_deposit[ri] > 0.0f)
                        sources.emplace_back(tc.grid_x, tc.grid_y);
                if (sources.empty())
                    continue; // this world never evolved it; nothing to price

                for (auto& [mid, mc] : w.markets)
                {
                    if (mc.body != kepler)
                        continue;

                    // An unanchored market has no location, so it prices at the
                    // midpoint rather than pretending to a distance it does not have.
                    // BL-1841: the arithmetic is shared with every market opened after
                    // the carve (market_found.hpp), so the two can never drift apart.
                    const auto tit = w.tiles.find(mc.centre_tile);
                    const bool anchored = tit != w.tiles.end();
                    mc.base_price[ri] = carve_endemic_base_price(
                        source_price, distance_gain, gw, gh, sources, anchored,
                        anchored ? tit->second.grid_x : 0, anchored ? tit->second.grid_y : 0);
                    mc.price[ri]      = mc.base_price[ri];
                }
            }
        }
    }

    fmarks.mark("carve_tail");
    // --- Capital markets are priced, at a premium (Ben, 2026-09-23) ---------
    //
    // The BL-910 capital markets stand at every living polity's capital from
    // the 1200 close, placed before the carve and default-constructed: base
    // price 0 for every good but the endemic ones set just above. An unpriced
    // good is never listed (clear_markets skips base_price <= 0), and under
    // pools per market (BL-1003) every building in a capital's catchment
    // produces into that capital's pool — so on the shipped verify world the
    // body's whole pooled steel (~3,000) sat unsellable in nine capitals and a
    // player's build starved beside it (BL-1066). Ben's ruling: the capitals
    // stay real markets, priced ABOVE the carve's — a capital is where a
    // realm's court, treasury and demand concentrate. So each shell takes the
    // carve template's base price for every good it lacks, and then every good,
    // endemic included, is lifted by the premium.
    //
    // The premium's size is authored, not derived (Ben, 2026-09-24, NR-916:
    // "1.25 is fine, we can tune later"). It is well inside the price band's
    // ceiling (10x), so a capital's steel can still be undercut by a haul from
    // a carve market.
    {
        // BL-1841: the constant is shared with a major's capital market (market_found.hpp).
        constexpr float kCapitalMarketPricePremium = k_capital_market_price_premium; // authored, tunable (NR-916)
        for (const entity_id sid : capital_market_shells)
        {
            const auto sit = w.markets.find(sid);
            if (sit == w.markets.end())
                continue;
            market_component& mc = sit->second;
            for (std::size_t ri = 0; ri < resource_count; ++ri)
            {
                if (mc.base_price[ri] <= 0.0f)
                    mc.base_price[ri] = gen_cfg.kepler_base_price[ri];
                mc.base_price[ri] *= kCapitalMarketPricePremium;
                mc.price[ri]       = mc.base_price[ri];
            }
        }
    }

    fmarks.mark("capitals");
    // -----------------------------------------------------------------------
    // BL-1347 — A CROSSING TO EVERY SITE THIS STAGE STAMPED (PRODUCTION.md § A
    // building needs a road; LOGISTICS.md § 4, "Generation roads every building site").
    // HERE, at the tail, because every road pass above it runs before a building
    // exists: the roster's holdings (generate_corporations), the two authored
    // installations and the state/hub stampers all land after `generate_roads` and after
    // the market pulls. Idempotent, so `finish_campaign_world` calls it again once the
    // winner's charters are laid and nothing is laid twice.
    // -----------------------------------------------------------------------
    {
        const site_road_stats srs = lay_site_roads(w, kepler);
        if (report != nullptr) report->site_roads = srs;
        std::printf("[site roads] %d site tile(s): %d unroaded, %d joined by a new Track, "
                    "%d unreachable (%d crossing(s) on the routes); edges %d/%d/%d -> %d/%d/%d\n",
                    srs.sites, srs.sites_roadless, srs.sites_joined, srs.sites_failed,
                    srs.crossings_laid,
                    srs.edges_before[0], srs.edges_before[1], srs.edges_before[2],
                    srs.edges_after[0], srs.edges_after[1], srs.edges_after[2]);
        std::fflush(stdout);
    }

    // THE PLAYER UNIT STUB IS GONE (BL-635, 2026-08-26), and its removal is the
    // deletion of a duplicate rather than a change of design.
    //
    // What stood here was a 50-head unit owned by `w.player_entity`, seeded on
    // the Kepler home tile with no muster base — written when nothing else in
    // the world produced a unit at all. Corporation generation has produced one
    // since BL-324: `seed_starting_military` gives every generated corporation a
    // military base and one 50-head unit on it. The player's corp IS a generated
    // corporation, so it collected both, and this stub was never removed.
    //
    // MEASURED (tools/verify/spawn_solvency.cpp, 8 seeds of the shipped spawn):
    // the seated corporation fielded 2 units / 100 heads on every single seed
    // while a rival that had any force at all fielded 1 unit / 50 heads. Under
    // BL-454's standing-force upkeep that asymmetry is not cosmetic — it is a
    // recurring cash cost the player alone pays, twice over, from turn one, and
    // nobody designed it.
    //
    // Removing it is not a subsidy: it takes the player's opening force DOWN to
    // exactly what every rival is handed, which is what a level opening means.
    // Nothing else referenced `kepler_unit`.

    fmarks.mark("site_roads");
    // -----------------------------------------------------------------------
    // Selene — Kepler's moon (Luna analogue)
    // 90×42 tile grid (the planet ratio at half scale). Airless regolith surface,
    // icy at the polar rows only, crater-dominated landforms.
    // -----------------------------------------------------------------------

    const entity_id selene = w.create_entity();
    w.bodies[selene] = body_component{
        .name                                 = naming.bodies[2],
        .type                                 = body_type::moon,
        .parent                               = kepler,
        .orbital_radius_au                    = 0.30f,
        .orbital_angle_rad                    = 0.0f,
        .orbital_angular_velocity_rad_per_day = 0.30f,
        .grid_width                           = 90,
        .grid_height                          = 42,
    };

    // Luna-analogue. orbit_au is its distance from the STAR (it shares Kepler's
    // instellation); parent_orbit_au is its distance from Kepler, which is what
    // drives the tidal term.
    std::vector<float> selene_bias;
    continent_state selene_cs;
    const planetology_state selene_pl = plan_body(c, 2, selene, 90, 42, selene_bias, nullptr, &selene_cs);
    const uint32_t selene_tile_seed = params.seed ^ 0x5E1E001u;
    generate_body_tiles(w, selene, 90, 42, selene_pl.profile,
        selene_tile_seed, deposit_scalar, &selene_pl, nullptr, &selene_bias, nullptr, &selene_cs,
        gen_cfg.lake_size_cap);
    record_tile_inputs(c, selene, selene_tile_seed, 90, 42, /*used_convergent=*/false);

    fmarks.mark("selene");
    // -----------------------------------------------------------------------
    // Asteroid belt — a band beyond Kepler. The belt itself is not a body; it
    // is system-level data the Solar canvas renders as a textured ring. One
    // notable asteroid (Pallas) sits within the band as a separate, selectable
    // body entity drawn over it, carrying a small tile grid (no water) so it is
    // explorable like the planets. See backlog.json (asteroid belt) and SOLAR.md.
    // -----------------------------------------------------------------------
    w.belt = asteroid_belt{ /*inner_radius_au=*/k_belt_inner_au, /*outer_radius_au=*/k_belt_outer_au };

    struct notable_asteroid
    {
        int         proto_index; ///< Its slot in the prototype set — and in `naming`.
        float       radius_au;
        float       angle_rad;
        uint32_t    seed;
    };
    constexpr notable_asteroid notables[] = {
        { 3, 3.05f, 4.6f, 0x9A11A5u },
    };

    for (const notable_asteroid& a : notables)
    {
        const entity_id id = w.create_entity();
        w.bodies[id] = body_component{
            .name                                 = naming.bodies[static_cast<std::size_t>(a.proto_index)],
            .type                                 = body_type::asteroid,
            .parent                               = null_entity,
            .orbital_radius_au                    = a.radius_au,
            .orbital_angle_rad                    = a.angle_rad,
            .orbital_angular_velocity_rad_per_day = kepler_angular_velocity(a.radius_au),
            .grid_width                           = 30,
            .grid_height                          = 14,
        };

        // Differentiated on 26-Al heat, then stripped: the core_fragment branch
        // exits the chain at accretion and the whole object becomes the deposit.
        std::vector<float> ast_bias;
        continent_state ast_cs;
        const planetology_state ast_pl = plan_body(c, a.proto_index, id, 30, 14, ast_bias, nullptr, &ast_cs);
        const uint32_t ast_tile_seed = params.seed ^ a.seed;
        generate_body_tiles(w, id, 30, 14, ast_pl.profile,
            ast_tile_seed, deposit_scalar, &ast_pl, nullptr, &ast_bias, nullptr, &ast_cs,
            gen_cfg.lake_size_cap);
        record_tile_inputs(c, id, ast_tile_seed, 30, 14, /*used_convergent=*/false);
    }

    fmarks.mark("asteroids");
    // -----------------------------------------------------------------------
    // BL-1822 -- THE SYSTEM'S SIZE (PLANETOLOGY.md § The system's size). The
    // bodies the preset ADDS to the reference system, created here, after
    // every reference body, so a Compact world is the reference world entity
    // for entity: nothing below runs for Compact. Each added body draws from
    // its OWN sub-seed (system_composition.cpp), so the homeworld, its moon,
    // the inner rock and the belt are byte-identical in every preset.
    //
    // Gas and ice giants are orbit-only: a body entity with orbits (and so the
    // orbital graph's nodes and slots) and moons, and no tile grid -- no
    // planetology chain, no tiles, no provinces. Every other added body runs
    // the chain, Continents and the tile pipeline as Selene does.
    // -----------------------------------------------------------------------
    {
        const std::vector<added_body> added =
            plan_added_bodies(system_size_from_int(params.system_size), params.seed, rw.params,
                              rw.home_orbit_au, w.belt.inner_radius_au, w.belt.outer_radius_au);
        const std::vector<std::string> added_names =
            generate_added_body_names(params.seed, naming, added);
        std::vector<entity_id> added_ids(added.size(), null_entity);
        int added_tiles = 0;
        for (std::size_t i = 0; i < added.size(); ++i)
        {
            const added_body& a = added[i];
            const entity_id   id = w.create_entity();
            added_ids[i] = id;
            const bool moon  = a.parent >= 0;
            const bool giant = added_body_is_giant(a.kind);
            body_type type = body_type::planet;
            switch (a.kind)
            {
            case added_body_kind::outer_rock:    type = body_type::planet;    break;
            case added_body_kind::rock_moon:
            case added_body_kind::giant_moon:    type = body_type::moon;      break;
            case added_body_kind::belt_asteroid: type = body_type::asteroid;  break;
            case added_body_kind::gas_giant:     type = body_type::gas_giant; break;
            case added_body_kind::ice_giant:     type = body_type::ice_giant; break;
            }
            w.bodies[id] = body_component{
                .name                                 = added_names[i],
                .type                                 = type,
                .parent                               = moon ? added_ids[static_cast<std::size_t>(a.parent)] : null_entity,
                .orbital_radius_au                    = a.orbit_au,
                .orbital_angle_rad                    = a.angle_rad,
                .orbital_angular_velocity_rad_per_day = moon ? a.angular_velocity_rad_per_day
                                                             : kepler_angular_velocity(a.orbit_au),
                .grid_width                           = a.grid_width,
                .grid_height                          = a.grid_height,
                .mass_earths                          = a.mass_earths,
            };
            if (giant)
            {
                // No chain runs on a giant, so its air is written here: it is
                // all atmosphere (the orbital graph's climb reads the class).
                w.bodies[id].atmosphere = atmosphere_class::thick;
                continue;
            }

            std::vector<float> bias;
            continent_state    cs;
            const planetology_state pl = plan_added_body(c, a.in, added_names[i].c_str(), a.sub_seed, id,
                                                         a.grid_width, a.grid_height, bias, &cs);
            const uint32_t tile_seed = params.seed ^ a.sub_seed;
            generate_body_tiles(w, id, a.grid_width, a.grid_height, pl.profile,
                tile_seed, deposit_scalar, &pl, nullptr, &bias, nullptr, &cs,
                gen_cfg.lake_size_cap);
            record_tile_inputs(c, id, tile_seed, a.grid_width, a.grid_height, /*used_convergent=*/false);
            added_tiles += a.grid_width * a.grid_height;
        }
        if (fixture != nullptr && !added.empty())
            std::fprintf(stderr, "[system size] %s: %d bodies added, %d tiles\n",
                         system_size_name(system_size_from_int(params.system_size)),
                         static_cast<int>(added.size()), added_tiles);
    }
    fmarks.mark("added_bodies");

    // Freeze each body's authored phase as its epoch angle, so the econ tick can
    // reconstruct positions purely from the day tick (orbital_angle_at_tick) while
    // orbital_angle_rad itself keeps advancing per frame for rendering.
    for (auto& [body_id, body] : w.bodies)
        body.orbital_epoch_angle_rad = body.orbital_angle_rad;

    // ---------------------------------------------------------------------
    // Per-stage system summary for the generation screen. Counts across the
    // bodies the chain just ran, so each revealed stage says what it actually
    // did system-wide rather than restating the design.
    // ---------------------------------------------------------------------
    if (report)
    {
        const auto& bs = report->bodies;
        auto count_if_stage = [&](life_stage min) {
            int n = 0;
            for (const auto& b : bs) if (b.state.peak >= min) ++n;
            return n;
        };
        auto named = [&](life_stage min) {
            std::string out;
            for (const auto& b : bs)
                if (b.state.peak >= min) { if (!out.empty()) out += ", "; out += b.name; }
            return out.empty() ? std::string("none") : out;
        };
        char buf[256];
        const planetology_params& pp = rw.params;

        std::snprintf(buf, sizeof buf,
            "Helios: %.2f solar masses, %.2f Gyr old, metallicity %.2fx solar.",
            static_cast<double>(pp.star_mass), static_cast<double>(pp.system_age_gyr),
            static_cast<double>(pp.metallicity));
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf, "%d bodies condensed from one disc.",
                      static_cast<int>(bs.size()));
        report->stage_lines.emplace_back(buf);

        int with_air = 0;
        for (const auto& b : bs)
            if (!atmosphere_is_airless(b.state.profile.atmosphere)) ++with_air; // the one airless rule (components.hpp)
        std::snprintf(buf, sizeof buf, "%d of %d held an atmosphere. The rest are exposed rock.",
                      with_air, static_cast<int>(bs.size()));
        report->stage_lines.emplace_back(buf);

        int mobile = 0;
        for (const auto& b : bs) if (b.state.mobile_lid) ++mobile;
        std::snprintf(buf, sizeof buf,
            "%d running a mobile lid. No subduction elsewhere means no porphyry copper.", mobile);
        report->stage_lines.emplace_back(buf);

        int wet = 0;
        for (const auto& b : bs)
            if (b.state.profile.hydrology == hydrological_state::liquid) ++wet;
        std::snprintf(buf, sizeof buf, "Liquid surface water on %d world%s.",
                      wet, wet == 1 ? "" : "s");
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf, "Life took hold on: %s.", named(life_stage::microbial).c_str());
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf, "%d world%s accumulated free oxygen.",
                      count_if_stage(life_stage::oxygenated),
                      count_if_stage(life_stage::oxygenated) == 1 ? "" : "s");
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf, "Land greened on: %s.", named(life_stage::land).c_str());
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf,
            "Fossil carbon on %d; unweathered surface ore on the dead ones.",
            count_if_stage(life_stage::oxygenated));
        report->stage_lines.emplace_back(buf);

        std::snprintf(buf, sizeof buf,
            "%.0f%% of the accessible homeworld endowment is already gone.",
            static_cast<double>(pp.drawdown * 100.0f));
        report->stage_lines.emplace_back(buf);
    }

    // BL-1403 (Ben, 2026-10-23; NATIONS.md § 4. Law authorship): NO EXTRACTION
    // LEVY IS SEEDED. BL-343/BL-480/BL-741 seeded one per nation, a transfer from
    // the firms extracting on its ground into its treasury; with every building
    // the nation's own (BL-1402), the author would charge itself. The treasury is
    // funded by its own buildings' sales instead. `seed_prototype_laws` stays for
    // the fixtures that exercise the levy machinery the save format still reads.

    // BL-466/BL-623: the CANONICAL whole-world province partition. The
    // homeworld was partitioned before its roads (BL-623, provinces before
    // roads — see that call above for the ordering rationale); Selene and the
    // asteroids were authored after it, so the partition is rebuilt here, LAST,
    // once every body's tiles exist. For the bodies the early call covered the
    // rebuild is byte-identical (the fill reads no road data and none of its
    // other inputs changed; anchor foundings are seed-skipped by their
    // `province_anchor` flag), so every anchor founded above still anchors the
    // same province. On every other body the partition runs here for the first
    // and only time. Same XOR offset — it IS the same partition; no RNG stream
    // is consumed, so this call perturbs nothing above it. See province.hpp.
    fmarks.mark("asteroids_report");
    build_province_partition(w, params.seed ^ 0x50524F56u);
    fmarks.mark("provinces");

    // BL-569: seed the province holder — since BL-611 from each land
    // province's ANCHOR centre's nation (plurality is the no-centre
    // fallback), now that the partition, every tile's nation assignment, and
    // the anchors all exist. `run_battles` moves entries thereafter; the seed
    // here is the only generation-time write.
    seed_province_holders(w);

    // BL-1708 (Ben, 2026-11-19; PROVINCES.md § A province's name): every province of
    // the canonical partition is named, now that it and every centre exist. A pure
    // function of the names and tongues already made: it draws from no stream.
    name_provinces(w, kepler, home_grid_width, kepler_settlement, kepler_creeds);

    // BL-571: nation garrisons — capital plus grudge-border provinces, sized
    // off each nation's treasury. Runs LAST of the three, because it reads
    // both `w.provinces` (just built) and `province_holder_for` (just
    // seeded) for the border-province test. See nation_generation.hpp.
    seed_nation_garrisons(w);
    fmarks.mark("holders_garrisons");
    // The step clocks' convention: stderr, gated on the fixture (see the budget block).
    if (fixture != nullptr)
        std::fprintf(stderr, "[finish passes] ms:%s\n", fmarks.line.c_str());

    // BL-1053: the count a whole build reports is the count its bumps made.
    // BL-1084: against the WHOLE build's count, not the cursor's config: a
    // cursor reaching the tail has run every stage whatever stop flags it was
    // begun with, and `gen_stage` counts with or without a sink bound.
    assert(clk.gen_stage == generation_stage_count(world_gen_config{})
           && "generation_stage_count disagrees with the bumps this run made");

    // --- The generation budget, reported (BL-754) ---------------------------
    //
    // Three destinations, and they are deliberately different. (1) The
    // progress sink, ALWAYS — that is what lets the app print its own budget
    // on its own generating screen, which is the half of BL-754 that was
    // still owed. (2) The fixture, when a caller asked for one. (3) One line
    // to stderr, gated on the fixture: stderr rather than stdout so a harness
    // parsing its own stdout is unaffected, and gated so the harness tier's
    // output stays exactly as it was when the app started publishing too.
    {
        const gen_clock::time_point t_world_end = gen_clock::now();

        // BL-1072: close the last step's clock (reported only, like the rest),
        // and fill the weighted bar: the build is whole.
        if (clk.step_label >= 0)
        {
            clk.step_ms[static_cast<std::size_t>(clk.step_label)] += ms_between(clk.step_begin, t_world_end);
            if (progress != nullptr)
                progress->ms_step[static_cast<std::size_t>(clk.step_label)].store(
                    static_cast<int32_t>(clk.step_ms[static_cast<std::size_t>(clk.step_label)]),
                    std::memory_order_relaxed);
        }
        if (progress != nullptr)
        {
            progress->sub_total.store(0, std::memory_order_relaxed);
            progress->weight_now.store(0, std::memory_order_relaxed);
            // The build is whole; the caller's steps after it (`weight_after`,
            // BL-1085) stay undone until finish_campaign_world enters them.
            progress->weight_done.store(progress->weight_total.load(std::memory_order_relaxed)
                                            - progress->weight_after.load(std::memory_order_relaxed),
                                        std::memory_order_relaxed);
        }

        const int64_t ms_total      = ms_between(clk.world_begin, t_world_end);
        const int64_t ms_before     = ms_between(clk.world_begin, clk.settlement_begin);
        const int64_t ms_settlement = ms_between(clk.settlement_begin, clk.settlement_end);
        const int64_t ms_era        = ms_between(clk.settlement_end, clk.era_end);
        const int64_t ms_after      = ms_between(clk.era_end, t_world_end);

        // Write-only tap. `budget_ready` is released last, so a renderer that
        // acquire-loads it sees all five values or none of them.
        if (progress != nullptr)
        {
            progress->ms_world_total.store(ms_total, std::memory_order_relaxed);
            progress->ms_before_settlement.store(ms_before, std::memory_order_relaxed);
            progress->ms_settlement.store(ms_settlement, std::memory_order_relaxed);
            progress->ms_era.store(ms_era, std::memory_order_relaxed);
            progress->ms_after_era.store(ms_after, std::memory_order_relaxed);
            progress->budget_ready.store(true, std::memory_order_release);
        }

        if (fixture != nullptr)
        {
            fixture->ms_world_total       = ms_total;
            fixture->ms_before_settlement = ms_before;
            fixture->ms_settlement        = ms_settlement;
            fixture->ms_era               = ms_era;
            fixture->ms_after_era         = ms_after;

            std::fprintf(stderr,
                         "[gen budget] total %lld ms  (pre-settlement %lld, settlement %lld, "
                         "era-1 %lld, post-era %lld)  epoch=%lld prehistory=%d\n",
                         static_cast<long long>(ms_total),
                         static_cast<long long>(ms_before),
                         static_cast<long long>(ms_settlement),
                         static_cast<long long>(ms_era),
                         static_cast<long long>(ms_after),
                         static_cast<long long>(params.epoch_year),
                         params.prehistory_years);
            // BL-1072: the per-step split the loading bar's weights are read from.
            std::fprintf(stderr, "[gen steps]");
            for (int l = 0; l < generation_stage_label_count; ++l)
                if (clk.step_ms[static_cast<std::size_t>(l)] > 0)
                    std::fprintf(stderr, " %d:%lld", l,
                                 static_cast<long long>(clk.step_ms[static_cast<std::size_t>(l)]));
            std::fprintf(stderr, "\n");
        }
    }

    // BL-977: the record the landscape search's roster axis regenerates
    // specialists from (world.hpp § gen_settlement). Its `history` was moved
    // into the ladder above; regions, charter and the industrial median — all
    // `generate_corporations` reads — are intact. Set whether or not a report
    // was requested, so the harness tier and the app hand the search one thing.
    w.gen_settlement = std::make_shared<const settlement_state>(kepler_settlement);

    // BL-1268 (TRADE.md § Trade in generation): the history's trade record,
    // converted to trade points at the campaign's authored rates
    // (`world_gen.trade_retrofit`), for the retrofit the finish spends it on
    // (`retrofit_marketplaces`). On `gen_settlement`'s footing: generation-time,
    // never saved or hashed. Region indices are this same settlement's.
    w.gen_trade_record = gen_trade_record_from_history(c.kepler_trade_record, gen_cfg.trade_retrofit);

    // BL-1003: corporations are generated (and their opening stock seeded)
    // before the home body's markets are carved, so that stock sits in a
    // body-level pool, or in a capital market the carve no longer routes the HQ
    // to. Move each into the corp's home market pool (PRODUCTION.md § Stockpile
    // and output flow).
    place_opening_stock(w);

    // BL-1286: THE PATTERN TAGS, LAST. Derived from the report's records, so
    // they are read here, once every one of them is final -- the settlement is
    // re-copied onto the report well after the fold record, and a fill taken
    // beside the fold read a settlement the load path never sees. The load
    // (`r_body_entry`) re-derives from the same final records.
    if (report != nullptr)
        for (generation_report::body_entry& be : report->bodies)
            if (be.id == kepler) { fill_history_pattern_tags(be); break; }
}

} // namespace

// ===========================================================================
// The public composition (world/generation_cursor.hpp)
// ===========================================================================

generation_cursor begin_generation(const world_params& params, generation_report* report,
                                   const world_gen_config& gen_cfg,
                                   generation_progress* progress,
                                   const works_registry* works,
                                   era_minus_one_fixture* fixture)
{
    generation_cursor c;
    c.params   = params;
    c.gen_cfg  = gen_cfg;
    c.report   = report;
    c.progress = progress;
    c.works    = works;
    c.fixture  = fixture;
    return c;
}

void run_generation_to(generation_cursor& c, generation_stage target)
{
    // THE PLAN FOLLOWS THE RUN (BL-1084): a sink bound and not yet planned for
    // is handed the plan for exactly the stages this call runs -- the single
    // call's whole build, a resumed round's own stage -- never one read off the
    // stop flags the cursor was begun with. A caller that planned wider (round
    // 6: its span, the tail and the finish) has already claimed the sink.
    if (c.progress != nullptr && c.clocks.plan_sink != c.progress && c.reached < target)
        plan_generation_progress(c, target);

    // One stage at a time, in order, each exactly once: the cursor records the
    // last stage run, and a stage whose span does not run still advances it.
    while (c.reached < target)
    {
        switch (c.reached)
        {
            case generation_stage::none:              run_life_gate(c);         break;
            case generation_stage::life_gate:         run_culture(c);           break;
            case generation_stage::culture:           run_empires(c);           break;
            case generation_stage::empires:           run_exploration(c);       break;
            case generation_stage::exploration:       run_industrialisation(c); break;
            case generation_stage::industrialisation: run_tail(c);              break;
            case generation_stage::tail:              return;
        }
        c.reached = static_cast<generation_stage>(static_cast<uint8_t>(c.reached) + 1);
    }
}

void gen_life_gate(generation_cursor& c)         { run_generation_to(c, generation_stage::life_gate); }
void gen_culture(generation_cursor& c)           { run_generation_to(c, generation_stage::culture); }
void gen_empires(generation_cursor& c)           { run_generation_to(c, generation_stage::empires); }
void gen_exploration(generation_cursor& c)       { run_generation_to(c, generation_stage::exploration); }
void gen_industrialisation(generation_cursor& c) { run_generation_to(c, generation_stage::industrialisation); }
void gen_tail(generation_cursor& c)              { run_generation_to(c, generation_stage::tail); }

void close_stopped_generation(generation_cursor& c)
{
    generation_report* const report = c.report;
    switch (c.reached)
    {
        case generation_stage::culture:
            // THE MIGRATION HAS RUN (BL-871): the Culture round's own ending.
            publish_migration_round(c);
            break;

        case generation_stage::empires:
        case generation_stage::exploration:
        case generation_stage::industrialisation:
        {
            close_history(c);
            //
            // THE ANCIENT ERA HAS RUN. A caller that only wanted the history — the
            // wizard's history round — stops here rather than paying for borders, roads
            // and companies it will discard (about 95% of the wall clock; see
            // world_gen_config::stop_after_ancient_era). The world left behind is
            // deliberately half-built and must not be played.
            //
            // THE REPORT IS FINISHED FIRST, AND THAT ORDERING IS THE WHOLE OF THIS
            // BLOCK. The first cut returned immediately and shipped a report carrying
            // the era's TIME-LAPSE but not its SETTLEMENT — `be.settlement` is assigned
            // a hundred lines below, past the return — so the wizard's round got an
            // ownership record with no region coordinates to draw it against and
            // rendered an empty map for four thousand years while its own header
            // reported 611 foundings.
            //
            // It survived the scripted check because that check cannot see this path:
            // under `--verify` the round ADOPTS the harness's own fully-built world
            // rather than running a stopped one, so five green assertions said nothing
            // about the branch. Caught by driving the built app, which is what the
            // live-click rule is for.
            //
            // BL-946: the wizard's Exploration round stops one round later than
            // the Empires round, on the same contract for the same reason; and
            // BL-1040 one span later again, with the Industrialisation span run
            // (when it was enabled and Exploration ran) and nothing of world
            // setup. One ending for all three (BL-1084). The close reads the
            // settlement and never writes it (population centres and city names
            // take it const), so the settlement stamped here is the one the span
            // left -- which is why `stopped_report` can stamp the same one
            // without closing anything.
            if (report) stamp_stopped_report(*report, c);
            break;
        }

        case generation_stage::none:
        case generation_stage::life_gate:
        case generation_stage::tail:
            break;
    }
}

generation_report stopped_report(const generation_cursor& c)
{
    generation_report rep = c.report != nullptr ? *c.report : generation_report{};
    stamp_stopped_report(rep, c);
    return rep;
}

void plan_generation_progress(generation_cursor& c, generation_stage target)
{
    // ONE PLAN PER RUN, FOR THE STAGES IT RUNS (BL-1084). `run_generation_to`
    // calls this for a sink it has not planned for -- the single call's whole
    // build, a resumed round's own stage -- and a caller planning wider than
    // one call (round 6: its span, the tail and the finish) calls it first,
    // which claims the sink. The predictions below read the params and what
    // has already run, never a stop flag. Reported only.
    generation_progress* const p = c.progress;
    if (p == nullptr) return;
    c.clocks.plan_sink = p;
    const world_params& params = c.params;

    // Whether each span will run: known once its stage has run, predicted
    // from the params before (the stage gates read the same predicates).
    const bool era  = c.reached >= generation_stage::empires ? c.era_ran
                                                             : era_minus_one_enabled(params);
    const bool expl = c.reached >= generation_stage::exploration
                          ? c.exploration_ran
                          : era && exploration_sim_enabled(params);
    const bool ind  = expl && params.industrialisation_span_enabled
                   && params.industrialisation_stop_year > params.exploration_stop_year;

    int64_t total = 0;
    int     first = -1;
    int     bumps = c.clocks.gen_stage;
    const auto step = [&](int label) {
        total += generation_step_cost_ms(label, params);
        if (first < 0) first = label;
    };
    for (uint8_t s = static_cast<uint8_t>(c.reached) + 1; s <= static_cast<uint8_t>(target); ++s)
    {
        switch (static_cast<generation_stage>(s))
        {
            case generation_stage::life_gate:
                for (int l : {0, 1, 2, 4, 5}) step(l);
                bumps += 5;
                break;
            case generation_stage::culture:
                step(6); step(7);
                bumps += 2;
                break;
            case generation_stage::empires:
                step(8);
                bumps += 1;
                break;
            case generation_stage::exploration:
                if (expl) step(13);
                break;
            case generation_stage::industrialisation:
                if (ind) step(14);
                break;
            case generation_stage::tail:
                for (int l : {9, 10, 11, 12}) step(l);
                if (era) step(15); // the old roads, where a history recorded corridors
                bumps += 4;
                break;
            case generation_stage::none:
                break;
        }
    }
    total += p->weight_after.load(std::memory_order_relaxed);
    p->weight_done.store(0, std::memory_order_relaxed);
    p->weight_now.store(0, std::memory_order_relaxed);
    p->weight_total.store(total, std::memory_order_relaxed);
    p->stage.store(c.clocks.gen_stage, std::memory_order_relaxed);
    p->stage_count.store(bumps, std::memory_order_relaxed);
    // The caption names the round's own first step from the first frame, so a
    // wait never shows "Preparing" or an earlier span's name ahead of it.
    if (first >= 0) p->label.store(first, std::memory_order_relaxed);
}

world make_hard_coded_world(world_params params, generation_report* report,
                            const world_gen_config& gen_cfg,
                            generation_progress* progress,
                            const works_registry* works,
                            era_minus_one_fixture* fixture)
{
    // THE COMPOSITION (BL-1084): every stage up to the one the stop flags name
    // (the tail when none is set), then the ending a stopped build had. One
    // path, stopped where the caller asked -- never a second construction.
    generation_cursor c = begin_generation(params, report, gen_cfg, progress, works, fixture);
    run_generation_to(c, generation_stop_stage(gen_cfg));
    close_stopped_generation(c); // a whole build (reached == tail) does nothing here
    return std::move(c.w);
}
