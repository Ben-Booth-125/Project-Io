#include "nation_ai.hpp"
#include "unit_roster.hpp" // BL-1748: unit_reference_men

#include "components.hpp"
#include "economy_system.hpp" // BL-1335: economy_report (the tax scorer's budget read)
#include "nation_step.hpp"     // BL-1335: set_nation_tax_tier
#include "market_clearing.hpp" // BL-1929: market_for_tile (the shelf a base eats from)
#include "hex_neighbors.hpp"
#include "nation_tech.hpp"     // BL-1275: the research pick's verb and reads
#include "placement_rules.hpp" // BL-1275: is_depositless_site (the named-site scope)
#include "orbital_graph.hpp"   // BL-1589: orbital_node_valid (the space pick's nodes)
#include "recipe_registry.hpp"
#include "sea_combat.hpp"      // BL-1533: own_standing_ports (the ship kit weight)
#include "space_assets.hpp"    // BL-1589: the launch quote
#include "space_command.hpp"   // BL-1589: the one seam the space pick issues through
#include "space_tech_keys.hpp" // BL-1589: the near-space keys
#include "stance.hpp"
#include "stations.hpp"        // BL-1589: the station quote and budget
#include "offworld_base.hpp"   // BL-1608: the bodies a nation holds a base on; BL-1927: the Lander's quote
#include "economy_system.hpp"  // BL-1927: pad_intake_basket (a boost method's goods)
#include "rocket_flights.hpp"  // BL-1927: the running pads, the boost price, the return load
#include "space_battle.hpp"    // BL-1608: space_hostile
#include "space_bombard.hpp"   // BL-1608: blockade, the bombard verb and pick
#include "space_units.hpp"     // BL-1608: designs, raises, moves, refuel
#include "supply_system.hpp"   // BL-1929: trade_pending
#include "survey_system.hpp"   // BL-1608: what a nation has mapped and prospected
#include "unit_designs.hpp"     // BL-1533: ship_kit_item_by_id
#include "world.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <map>
#include <set>
#include <utility>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------------------
// The nation scorer (BL-542). Design and grant terms: nation_ai.hpp.
// ---------------------------------------------------------------------------
// Read the header first — it carries the objective, the three terms, and the
// determinism contract. This file carries the arithmetic and THE MAPPING.
//
// ============================ THE MAPPING ==================================
// Three terms, nine authored lines. Which term pushes which line, and why:
//
//   LINE                    PUSHED BY            WHY
//   ----------------------  -------------------  ---------------------------
//   logistics_maintenance   niche_fit            A niche you cannot DELIVER is
//                                                not a niche. The road is what
//                                                turns "I have it" into "they
//                                                can get it" (LOGISTICS.md:
//                                                logistics is the road).
//   schooling               calm                 The longest-horizon civil
//                                                line there is. A nation with
//                                                an army on its border defers
//                                                it; that deferral IS the
//                                                conflict term's cost.
//   military_research       threat               Lowers the cost of the war it
//                                                could not avoid. Term 2 is a
//                                                negative on EXPECTED cost, and
//                                                cost has two factors — this is
//                                                the one that is not deterrence.
//   academic_research       niche_gap + calm     Two pushes, deliberately. The
//                                                gap half is "make what I
//                                                cannot dig up"; the calm half
//                                                is the same civil-horizon
//                                                argument as schooling, at half
//                                                the weight because research
//                                                pays back sooner.
//   public_exploration      niche_gap            The OTHER answer to a niche it
//                                                cannot fill: look for ground it
//                                                does not know it has
//                                                (DISCOVERY.md's survey).
//   contracted_force        threat               The nation's force lever. It
//                                                BUYS force rather than raising
//                                                it (CONTRACTS.md, BL-377) —
//                                                which is also what gives the
//                                                player's mercenary company a
//                                                counterparty with money.
//   strategic_reserve       threat               Goods held against disruption.
//                                                A threatened nation stops
//                                                trusting the market to be there
//                                                next quarter.
//   public_works            niche_fit + calm     Build the capacity the niche
//                                                needs; and a calm nation builds
//                                                at all.
//   charters                niche_fit            The sharpest niche line: pay a
//                                                corporation to exist somewhere
//                                                it otherwise would not, which
//                                                is exactly how a nation turns a
//                                                complement it HOLDS into one it
//                                                SUPPLIES.
//   space_programme         calm                 The state's stake in the gate
//                                                into space (BL-644): satellite
//                                                launches are prestige spending
//                                                on the longest horizon of all,
//                                                and the first line a nation
//                                                with an army on its border
//                                                defers — the same argument as
//                                                schooling, further out.
//
// Term 3 (grudges) appears in NO row of that table, and that is the point. It
// enters one step earlier, as a per-neighbour multiplier inside terms 1 and 2,
// so it can never become a goal of its own. With terms 1 and 2 at zero, a grudge
// changes nothing at all — nation_scorer_harness R5c asserts exactly that.
// ===========================================================================

namespace {

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

/// Ascending nation ids. THE deterministic walk order and the stable index the
/// cadence stagger keys on — `corp_ai.cpp`'s `sorted_corp_ids`, one grain up.
std::vector<entity_id> sorted_nation_ids(const world& w)
{
    std::vector<entity_id> ids;
    ids.reserve(w.nations.size());
    for (const auto& kv : w.nations)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

/// Per-body raster: grid_y * grid_width + grid_x -> tile entity (or null).
///
/// THE ONE UNORDERED WALK IN THIS FILE, and it is safe by construction rather
/// than by convention: every tile writes exactly one cell, addressed by its own
/// (body, grid_x, grid_y), so no cell is written twice, nothing accumulates, and
/// the finished raster is identical whatever order `w.tiles` hands them over in.
/// `world::body_tile_grid` builds the same thing, but takes a non-const world
/// (it memoises into `world::body_tile_index`) and the scorer is pure.
using raster_map = std::unordered_map<entity_id, std::vector<entity_id>>;

raster_map build_raster(const world& w)
{
    raster_map r;
    r.reserve(w.bodies.size());
    for (const auto& [body_id, bc] : w.bodies)
    {
        if (bc.grid_width <= 0 || bc.grid_height <= 0)
            continue;
        r.emplace(body_id, std::vector<entity_id>(
                               static_cast<std::size_t>(bc.grid_width) *
                                   static_cast<std::size_t>(bc.grid_height),
                               null_entity));
    }
    for (const auto& [tile_id, tc] : w.tiles)
    {
        const auto rit = r.find(tc.body);
        if (rit == r.end())
            continue;
        const auto bit = w.bodies.find(tc.body);
        if (bit == w.bodies.end())
            continue;
        const int gw = bit->second.grid_width;
        const int gh = bit->second.grid_height;
        if (tc.grid_x < 0 || tc.grid_x >= gw || tc.grid_y < 0 || tc.grid_y >= gh)
            continue;
        rit->second[static_cast<std::size_t>(tc.grid_y) * static_cast<std::size_t>(gw) +
                    static_cast<std::size_t>(tc.grid_x)] = tile_id;
    }
    return r;
}

/// The odd-r hex neighbour of `tile` on `side` (0..5), or null_entity when the
/// step leaves the grid. Columns WRAP (the body is a cylinder), rows do not —
/// the same rule `province.cpp` and `logistics.cpp` walk.
entity_id neighbour_tile(const world& w, const raster_map& r, entity_id tile, int side)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return null_entity;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return null_entity;
    const auto rit = r.find(tit->second.body);
    if (rit == r.end())
        return null_entity;

    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    const hex_neighbors::coord c =
        hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, side);
    if (c.gy < 0 || c.gy >= gh || gw <= 0)
        return null_entity;
    int nx = c.gx % gw;
    if (nx < 0)
        nx += gw;
    return rit->second[static_cast<std::size_t>(c.gy) * static_cast<std::size_t>(gw) +
                       static_cast<std::size_t>(nx)];
}

/// Nation of the tile, or null_entity for unclaimed ground (ocean, a body with
/// no nation pass).
entity_id tile_nation(const world& w, entity_id tile)
{
    const auto it = w.tile_to_nation.find(tile);
    return it == w.tile_to_nation.end() ? null_entity : it->second;
}

// ---------------------------------------------------------------------------
// The horizon: who borders whom, and by how much
// ---------------------------------------------------------------------------

/// nation -> (neighbour -> shared tile-edge count). std::map on both levels, so
/// every later walk over a nation's neighbours is in ascending id order without
/// a sort at each use. The count is an INTEGER accumulation, so it is
/// associative and the tile-walk order cannot reach it; the walk is over each
/// nation's own `tiles` vector regardless, which is stored order, not hashed.
using border_map = std::map<entity_id, std::map<entity_id, int>>;

border_map build_borders(const world& w, const raster_map& r)
{
    border_map borders;
    for (const entity_id nid : sorted_nation_ids(w))
    {
        const nation_component& nc = w.nations.at(nid);
        auto&                   row = borders[nid];
        for (const entity_id tile : nc.tiles)
        {
            for (int side = 0; side < 6; ++side)
            {
                const entity_id nb = neighbour_tile(w, r, tile, side);
                if (nb == null_entity)
                    continue;
                const entity_id other = tile_nation(w, nb);
                if (other == null_entity || other == nid)
                    continue;
                ++row[other];
            }
        }
    }
    return borders;
}

// ---------------------------------------------------------------------------
// Term 3 — the grudge
// ---------------------------------------------------------------------------
// WHAT THIS IS STANDING IN FOR. NATIONS.md § Settled 4 puts the Era -1 pair
// outcomes — who invaded whom, who never touched whom — behind BL-541
// (directional tariffs), which derives them at campaign setup. They do not exist
// in `world` today: there is no campaign-era nation-pair table of any kind. So
// the grudge here is derived from the residue that DOES survive generation, and
// it is the residue the pre-history actually wrote:
//
//   - the CONTESTED BORDER. NATION_GENERATION.md derives `expansionism` from a
//     "border-contest integral" precisely because a long shared border is where
//     the sim's pressure went. A nation that grew into empty land has short
//     borders; one that grew by pressing against a neighbour has long ones.
//   - the PAIR'S POSTURE. Two aggressive neighbours are a grudge; two passive
//     ones are not, however long the border between them.
//
// It is ONE FUNCTION on purpose. When BL-541 lands the real pair outcomes, this
// body is what changes and nothing else in the scorer moves.
//
// DELIBERATELY NOT USING `ideology`. Its enumerator comments already read as
// pair sentiment ("hostile to mercantile/technocratic neighbours"), which is
// tempting and wrong to spend here: NATIONS.md § Settled makes SENTIMENT the
// substrate (BL-545) and this scorer must not fork a second, incompatible
// sentiment model in the week before it lands.

float posture_level(expansionism e)
{
    switch (e)
    {
    case expansionism::passive: return 0.0f;
    case expansionism::moderate: return 1.0f;
    case expansionism::aggressive: return 2.0f;
    }
    return 0.0f;
}

float grudge_from_border(const world& w, entity_id a, entity_id b, int border_len,
                         const nation_ai_params& p)
{
    if (a == b || border_len <= 0)
        return 0.0f;
    const auto ait = w.nations.find(a);
    const auto bit = w.nations.find(b);
    if (ait == w.nations.end() || bit == w.nations.end())
        return 0.0f;

    const float sat = p.grudge_border_saturation > 0.0f ? p.grudge_border_saturation : 1.0f;
    const float contested = std::min(1.0f, static_cast<float>(border_len) / sat);
    const float posture =
        (posture_level(ait->second.posture) + posture_level(bit->second.posture)) / 4.0f;

    return clamp01(p.grudge_border_weight * contested + p.grudge_posture_weight * posture);
}

// ---------------------------------------------------------------------------
// Term 1 inputs — profile shares and the price of a niche
// ---------------------------------------------------------------------------

/// A nation's output profile as SHARES that sum to 1, never as magnitudes.
/// This is the line "a nation scores well by producing what others need and
/// cannot make, never by producing the most" expressed as arithmetic: scale a
/// nation's whole abundance array by any positive factor and every share — and
/// therefore `niche_fit` — is unchanged. Asserted by R3b.
std::array<float, resource_count> abundance_share(const nation_component& nc)
{
    std::array<float, resource_count> out{};
    float                             total = 0.0f;
    for (std::size_t i = 0; i < resource_count; ++i)
        total += std::max(0.0f, nc.resource_abundance[i]);
    if (total <= 0.0f)
        return out;
    for (std::size_t i = 0; i < resource_count; ++i)
        out[i] = std::max(0.0f, nc.resource_abundance[i]) / total;
    return out;
}

/// The price weight of each resource ON THIS NATION'S OWN GROUND — the mean
/// resolved price across the markets of the bodies it holds tiles on,
/// renormalised so the mean weight is ~1 and floored by `price_floor`.
///
/// TERRESTRIAL: it never reads a market on a body this nation has no tile on.
/// A niche in something nobody near it values is a weak niche, which is what the
/// floor keeps it as, rather than nothing.
std::array<float, resource_count> price_weights(const world& w, entity_id nation,
                                                const nation_ai_params& p)
{
    std::array<float, resource_count> out{};
    out.fill(1.0f);

    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return out;

    // Bodies this nation stands on, ascending and unique.
    std::vector<entity_id> bodies;
    for (const entity_id tile : nit->second.tiles)
    {
        const auto tit = w.tiles.find(tile);
        if (tit != w.tiles.end())
            bodies.push_back(tit->second.body);
    }
    std::sort(bodies.begin(), bodies.end());
    bodies.erase(std::unique(bodies.begin(), bodies.end()), bodies.end());
    if (bodies.empty())
        return out;

    // Markets on those bodies, ascending — the accumulation order.
    std::vector<entity_id> mids;
    for (const auto& kv : w.markets)
        if (std::binary_search(bodies.begin(), bodies.end(), kv.second.body))
            mids.push_back(kv.first);
    std::sort(mids.begin(), mids.end());
    if (mids.empty())
        return out;

    std::array<float, resource_count> sum{};
    for (const entity_id mid : mids)
    {
        const market_component& mc = w.markets.at(mid);
        for (std::size_t i = 0; i < resource_count; ++i)
            sum[i] += std::max(0.0f, mc.price[i]);
    }

    float mean = 0.0f;
    for (std::size_t i = 0; i < resource_count; ++i)
        mean += sum[i];
    mean /= static_cast<float>(resource_count);
    if (mean <= 0.0f)
        return out;

    for (std::size_t i = 0; i < resource_count; ++i)
        out[i] = std::max(p.price_floor, sum[i] / mean);
    return out;
}

// ---------------------------------------------------------------------------
// Term 2 inputs — force standing near a border
// ---------------------------------------------------------------------------

struct force_tables
{
    /// nation -> force standing on its OWN ground. Deterrence.
    std::map<entity_id, float> own;
    /// threatened nation -> (nation the force stands in -> threatening force).
    /// Keyed by the SOURCE nation because the grudge discount is per-pair; a
    /// force on unclaimed ground keys on null_entity and gets no discount, which
    /// is the honest reading — an unattributable army on your border is fully
    /// threatening.
    std::map<entity_id, std::map<entity_id, float>> border;
};

force_tables build_force(const world& w, const raster_map& r, const nation_ai_params& p)
{
    force_tables t;

    std::vector<entity_id> uids;
    uids.reserve(w.units.size());
    for (const auto& kv : w.units)
        uids.push_back(kv.first);
    std::sort(uids.begin(), uids.end()); // pins the float accumulation below

    for (const entity_id uid : uids)
    {
        const unit_component& uc = w.units.at(uid);
        if (uc.count <= 0)
            continue;
        const float supply = static_cast<float>(uc.supply_factor_permille) / 1000.0f;
        const float raw    = p.force_scale * unit_reference_men(uc) * supply; // BL-1748: reference men
        if (raw <= 0.0f)
            continue;

        const entity_id home = tile_nation(w, uc.position);
        if (home != null_entity)
            t.own[home] += raw;

        // Which nations does this unit stand on the border OF? At most six, and
        // deduplicated: a unit in a salient touches one neighbour on three sides
        // and must count once, not three times.
        std::vector<entity_id> touched;
        for (int side = 0; side < 6; ++side)
        {
            const entity_id nb = neighbour_tile(w, r, uc.position, side);
            if (nb == null_entity)
                continue;
            const entity_id other = tile_nation(w, nb);
            if (other == null_entity || other == home)
                continue;
            touched.push_back(other);
        }
        std::sort(touched.begin(), touched.end());
        touched.erase(std::unique(touched.begin(), touched.end()), touched.end());

        for (const entity_id threatened : touched) // ascending: pinned
        {
            // PAIR-STATE (stance.hpp). A declared hostility toward the
            // threatened nation AMPLIFIES the force; it never substitutes for it,
            // so a hostile nation with no army near the border threatens nothing
            // and an undeclared army still threatens something. BL-1407: stance is
            // between nations (RELATIONS.md § Stance), so the share is 0 or 1.
            const float hostile_share = is_hostile(w, uc.owner, threatened) ? 1.0f : 0.0f;
            t.border[threatened][home] += raw * (1.0f + p.hostility_amplifier * hostile_share);
        }
    }
    return t;
}

} // namespace

// ---------------------------------------------------------------------------
// Public surface
// ---------------------------------------------------------------------------

bool nation_is_due(const world& w, entity_id n, int econ_tick, const nation_ai_params& p)
{
    if (w.nations.find(n) == w.nations.end())
        return false;
    const std::vector<entity_id> ids = sorted_nation_ids(w);
    const auto                   it  = std::lower_bound(ids.begin(), ids.end(), n);
    if (it == ids.end() || *it != n)
        return false;
    const int k     = std::max(1, p.cadence_k);
    const int index = static_cast<int>(it - ids.begin());
    // Index over the SORTED set, exactly as corp_ai.cpp keys its stagger. A
    // nation admitted with the highest id therefore lands in the last slot and
    // shifts nobody (R2b). A nation admitted with a LOWER id shifts everyone
    // above it by one — inherent to an index over a sorted set, true of
    // corp_ai's stagger too, and not something this file can fix without a
    // stored slot, which would be state the scorer is not allowed to hold.
    return (econ_tick % k) == (index % k);
}

float nation_grudge(const world& w, entity_id n, entity_id other, const nation_ai_params& p)
{
    if (n == other)
        return 0.0f;
    const auto nit = w.nations.find(n);
    if (nit == w.nations.end() || w.nations.find(other) == w.nations.end())
        return 0.0f;

    // Standalone accessor: builds its own raster and counts only THIS pair's
    // border. O(this nation's tiles); the sweep uses the shared `build_borders`
    // instead and never calls through here.
    const raster_map r = build_raster(w);
    int              border_len = 0;
    for (const entity_id tile : nit->second.tiles)
        for (int side = 0; side < 6; ++side)
        {
            const entity_id nb = neighbour_tile(w, r, tile, side);
            if (nb != null_entity && tile_nation(w, nb) == other)
                ++border_len;
        }
    return grudge_from_border(w, n, other, border_len, p);
}

entity_id nation_highest_grudge_neighbour(const world& w, entity_id n, const nation_ai_params& p)
{
    const auto nit = w.nations.find(n);
    if (nit == w.nations.end())
        return null_entity;

    // Standalone accessor, same shape as nation_grudge above: builds its own
    // raster and its own candidate set rather than reusing score_national_
    // budgets' shared build_borders, so a caller can ask this question for one
    // nation without a whole-world sweep.
    const raster_map r = build_raster(w);

    // std::map, so the argmax below walks ascending id with no separate sort —
    // seed_nation_garrisons' (nation_generation.cpp) own idiom for the same pick.
    std::map<entity_id, int> candidates;
    for (const entity_id tile : nit->second.tiles)
        for (int side = 0; side < 6; ++side)
        {
            const entity_id nb = neighbour_tile(w, r, tile, side);
            if (nb == null_entity)
                continue;
            const entity_id other = tile_nation(w, nb);
            if (other == null_entity || other == n)
                continue;
            ++candidates[other];
        }

    entity_id best        = null_entity;
    float     best_grudge = -1.0f;
    for (const auto& [other, len] : candidates) // ascending: strict '>' keeps the lowest tie
    {
        const float g = grudge_from_border(w, n, other, len, p);
        if (g > best_grudge)
        {
            best_grudge = g;
            best        = other;
        }
    }
    return best;
}

std::map<entity_id, nation_budget> score_national_budgets(const world& w,
                                                          const nation_ai_params& p,
                                                          int                     econ_tick,
                                                          nation_scorer_report*   report)
{
    std::map<entity_id, nation_budget> out;
    if (report)
        *report = nation_scorer_report{};

    const std::vector<entity_id> ids = sorted_nation_ids(w);
    if (ids.empty())
        return out;

    const raster_map   raster  = build_raster(w);
    const border_map   borders = build_borders(w, raster);
    const force_tables force   = build_force(w, raster, p);
    const int          k       = std::max(1, p.cadence_k);

    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        const entity_id         nid = ids[index];
        const nation_component& nc  = w.nations.at(nid);

        // A nation with no ground has no neighbours, no niche and no border, so
        // it has no opinion. Counted, not silently dropped.
        if (nc.tiles.empty())
        {
            if (report)
                ++report->skipped_landless;
            continue;
        }
        if (report)
            ++report->eligible;

        // Staggered cadence over the sorted set — see nation_is_due.
        if ((econ_tick % k) != (static_cast<int>(index) % k))
            continue;

        nation_score_terms terms;
        terms.nation = nid;

        // ---- The horizon ---------------------------------------------------
        const auto bit = borders.find(nid);
        if (bit != borders.end())
            for (const auto& [other, len] : bit->second) // std::map: ascending
                if (len > 0)
                    terms.neighbours.push_back(other);

        // ---- Term 1: niche fit --------------------------------------------
        // The neighbourhood profile is the mean over THIS NATION AND ITS
        // NEIGHBOURS and nothing wider — the terrestrial horizon, in the one
        // place where widening it would be easiest and most wrong. A neighbour
        // LACKS a resource when its share is below that local mean; this nation
        // can SUPPLY one when its own share is above it.
        const std::array<float, resource_count> a_share = abundance_share(nc);
        const std::array<float, resource_count> pw      = price_weights(w, nid, p);

        std::array<float, resource_count> mean_share{};
        for (std::size_t i = 0; i < resource_count; ++i)
            mean_share[i] = a_share[i];
        for (const entity_id other : terms.neighbours) // ascending: pinned
        {
            const std::array<float, resource_count> o_share =
                abundance_share(w.nations.at(other));
            for (std::size_t i = 0; i < resource_count; ++i)
                mean_share[i] += o_share[i];
        }
        {
            const float denom = static_cast<float>(terms.neighbours.size() + 1);
            for (std::size_t i = 0; i < resource_count; ++i)
                mean_share[i] /= denom;
        }

        float fit_raw = 0.0f;
        float gap_raw = 0.0f;
        for (const entity_id other : terms.neighbours) // ascending: pinned
        {
            const int   len    = bit->second.at(other);
            const float grudge = grudge_from_border(w, nid, other, len, p);
            // TERM 3, HALF ONE: a grudge makes this neighbour's niche less
            // attractive to complement. Multiplicative and per-neighbour, so it
            // scales a term rather than adding one.
            const float bias = std::max(0.0f, 1.0f - p.niche_grudge_bias * grudge);

            const std::array<float, resource_count> o_share =
                abundance_share(w.nations.at(other));

            float fit_n = 0.0f;
            float gap_n = 0.0f;
            for (std::size_t i = 0; i < resource_count; ++i) // authored enum order
            {
                const float lack = std::max(0.0f, (mean_share[i] - o_share[i]) * p.lack_scale);
                if (lack <= 0.0f)
                    continue;
                const float supply_edge = std::max(0.0f, a_share[i] - mean_share[i]);
                const float own_deficit = std::max(0.0f, mean_share[i] - a_share[i]);
                fit_n += supply_edge * lack * pw[i];
                gap_n += own_deficit * lack * pw[i];
            }
            fit_raw += bias * fit_n;
            gap_raw += bias * gap_n;
        }
        if (!terms.neighbours.empty())
        {
            const float n = static_cast<float>(terms.neighbours.size());
            const float ns = p.niche_scale > 0.0f ? p.niche_scale : 1.0f;
            const float gs = p.gap_scale > 0.0f ? p.gap_scale : 1.0f;
            terms.niche_fit = clamp01(fit_raw / (n * ns));
            terms.niche_gap = clamp01(gap_raw / (n * gs));
        }

        // ---- Term 2: conflict avoidance ------------------------------------
        float threat_raw = 0.0f;
        const auto fit_b = force.border.find(nid);
        if (fit_b != force.border.end())
            for (const auto& [source, amount] : fit_b->second) // std::map: ascending
            {
                terms.border_force += amount;
                float grudge = 0.0f;
                if (source != null_entity && bit != borders.end())
                {
                    const auto lit = bit->second.find(source);
                    if (lit != bit->second.end())
                        grudge = grudge_from_border(w, nid, source, lit->second, p);
                }
                // TERM 3, HALF TWO: a conflict with an old enemy is less costly
                // to ACCEPT, so its threat buys less avoidance. Same shape as
                // half one — a multiplier on an existing term, never a line.
                const float bias = std::max(0.0f, 1.0f - p.conflict_grudge_bias * grudge);
                threat_raw += bias * amount;
            }

        const auto own_it = force.own.find(nid);
        terms.own_force   = own_it == force.own.end() ? 0.0f : own_it->second;

        {
            const float damped =
                threat_raw / (1.0f + std::max(0.0f, p.deterrence_scale) * terms.own_force);
            const float ts = p.threat_scale > 0.0f ? p.threat_scale : 1.0f;
            terms.threat   = clamp01(damped / ts);
            terms.calm     = 1.0f - terms.threat;
        }

        // ---- Term 3, reported ----------------------------------------------
        if (!terms.neighbours.empty())
        {
            float g = 0.0f;
            for (const entity_id other : terms.neighbours) // ascending: pinned
                g += grudge_from_border(w, nid, other, bit->second.at(other), p);
            terms.mean_grudge = g / static_cast<float>(terms.neighbours.size());
        }

        // ---- The mapping ----------------------------------------------------
        // See § THE MAPPING at the top of this file for which term pushes which
        // line and why. Written out line by line, in the authored enum order,
        // rather than folded into a loop over a coefficient table: this is the
        // part a designer reads, and a table would hide it.
        nation_budget nb;
        auto&         wv = nb.weights;
        const float   b  = p.base_weight;

        wv[static_cast<std::size_t>(budget_priority::logistics_maintenance)] =
            b + p.niche_logistics * terms.niche_fit;
        wv[static_cast<std::size_t>(budget_priority::schooling)] =
            b + p.calm_schooling * terms.calm;
        wv[static_cast<std::size_t>(budget_priority::military_research)] =
            b + p.threat_milres * terms.threat;
        wv[static_cast<std::size_t>(budget_priority::academic_research)] =
            b + p.gap_academic * terms.niche_gap + p.calm_academic * terms.calm;
        wv[static_cast<std::size_t>(budget_priority::public_exploration)] =
            b + p.gap_exploration * terms.niche_gap;
        wv[static_cast<std::size_t>(budget_priority::contracted_force)] =
            b + p.threat_contracted * terms.threat;
        wv[static_cast<std::size_t>(budget_priority::strategic_reserve)] =
            b + p.threat_reserve * terms.threat;
        wv[static_cast<std::size_t>(budget_priority::public_works)] =
            b + p.niche_works * terms.niche_fit + p.calm_works * terms.calm;
        wv[static_cast<std::size_t>(budget_priority::charters)] =
            b + p.niche_charters * terms.niche_fit;
        wv[static_cast<std::size_t>(budget_priority::space_programme)] =
            b + p.calm_space * terms.calm;

        // Normalise in the authored enum order. `nation_budget` normalises on
        // read anyway; doing it here means the vector has ONE meaning rather
        // than two, and a surface can print a weight as the percentage it is.
        // A vector that sums to zero (base_weight 0, every term 0) is left at
        // zero — the header's own inertness condition, not an error.
        float total = 0.0f;
        for (std::size_t i = 0; i < priority_count; ++i)
        {
            wv[i] = std::max(0.0f, wv[i]);
            total += wv[i];
        }
        if (total > 0.0f)
            for (std::size_t i = 0; i < priority_count; ++i)
                wv[i] /= total;

        // The savings dial: a nation with nothing to fear withholds more.
        nb.reserve_fraction = clamp01(p.base_reserve + p.calm_reserve_bonus * terms.calm);

        out.emplace(nid, nb);
        if (report)
            report->scored.push_back(std::move(terms));
    }

    return out;
}

// ---------------------------------------------------------------------------
// The research pick (BL-1275; AI_OPPONENT.md § 11, Ben 2026-10-10 and 2026-10-15)
// ---------------------------------------------------------------------------
//
// THE SCORING RULE. score(node) = relief(node) - cost(node), both in milli-RP,
// relief = research_relief_rp x (direct(node) + reach(node)), in RELIEF UNITS
// (one home building-equivalent moved by 100%).
//
//   cost    node_cost_milli at TODAY's price index — what the queue will charge.
//
//   direct  what holding the node does for THIS nation:
//     extraction_rate   each home extraction site the scope matches x (factor - 1) x E(ext)
//     processing_yield  each home processing facility, its output goods' (factor - 1)
//                       averaged over the outputs (one building counts once) x E(proc)
//     logistics_cost    each home producer of a matched good, (1 - factor) averaged the
//                       same way (one building counts once) x E(log)
//     national_research the added share x max(1, home buildings) x E(res); the
//                       University-scoped share x the staffed Universities on its ground
//     unlocks           research_unlock_relief per thing the node unlocks — a recipe
//                       (x E(proc)), a building or a placement (x E(works)), the space
//                       gate (x E(space)); research_space_key_relief per other
//                       near-space mechanic key (x E(space), BL-1589) — read from the node's effects, read or
//                       declared unread (an unlock is worth its promise to the scorer)
//     kit               research_kit_relief per kit item the node opens (one
//                       `unlock_kit` row each) x the KIT WEIGHT — BL-1486 (Ben,
//                       2026-11-04): 0.5 x M + 0.5 x U, M = the nation's own
//                       military_research share x priority_count (average 1,
//                       unfunded 0), U = its own unit groups standing / (that +
//                       research_kit_units_half). No floor: a nation that funds no
//                       force research and fields nothing gives kit no worth. Read
//                       from the node's own rows, never the catalogue, and never
//                       another nation's kit, units or queue. A SHIP kit row
//                       (BL-1533, Ben 2026-11-08) is weighted with U read from its
//                       own ships instead, and is worth 0 with no standing port of
//                       its own
//     the next cluster  (a major) research_cluster_relief x E(res) x the cost units of
//                       the nodes it brings within reach (a node needing two groups
//                       counts half per group it completes), plus
//                       research_major_relief x E(res) x its own cost units: a major is
//                       the cluster it closes, so its worth scales with its ring
//
//   reach   the share of each major the node buys on the way: for every major M not
//           held or queued whose route (the enqueue planner's own preview — the
//           cheapest route, the one the queue would take) contains the node,
//           direct(M) x units(node) / units(route). The route shrinks as a nation
//           progresses, so each next node of a route it has begun is worth more
//           per unit: depth follows from the arithmetic, not from a goal. Nothing
//           is queued beyond the one node; no route is remembered. The two sides
//           of a pick-one pair carry the same share (either satisfies the route).
//
//   E(line) — THE BINDING TERMS — is the nation's own scored budget weight
//   (`w.nation_budgets`, from its niche fit, gap and threat), as
//   0.5 + 0.5 x weight x priority_count: an average line weighs 1, an unfunded
//   line 0.5, so a line shades the choice and never zeroes a lever. Unscored: 1.
//   ext = mean(charters, public_works); proc = mean(academic, public_works);
//   log = logistics_maintenance; res = academic_research; works = public_works;
//   space = space_programme.
//
// TIES. Score ties go to the lower node index — except between the two sides of
// a pick-one pair, which break by the nation's own seed (an FNV hash of its
// generated name and id), so nations diverge.
//
// An UNREAD modifier relieves nothing. A quest whose deed is unmet is never a
// candidate and never a route. No look beyond one ring of the tree, no memory.
// ---------------------------------------------------------------------------

namespace {

/// Relief is clamped to +/- this before it is rounded (the nation_tech cap).
constexpr std::int64_t k_relief_cap_milli = 4'000'000'000'000'000'000LL;

/// relief - cost, saturating: relief is clamped to +/- k_relief_cap_milli and a
/// cost is non-negative and itself capped, so the result is clamped to the band.
std::int64_t sat_sub(std::int64_t a, std::int64_t b)
{
    const std::int64_t lo = -k_relief_cap_milli;
    if (b > 0 && a < lo + b)
        return lo;
    if (b < 0 && a > k_relief_cap_milli + b)
        return k_relief_cap_milli;
    return a - b;
}

std::int64_t relief_to_milli(double relief_units, double rp_per_unit)
{
    const double m = relief_units * rp_per_unit * static_cast<double>(k_milli_per_rp);
    if (!std::isfinite(m))
        return 0;
    const double cap = static_cast<double>(k_relief_cap_milli);
    return static_cast<std::int64_t>(std::llround(std::clamp(m, -cap, cap)));
}

const io::dg::node& dg(int n) { return io::dg::nodes[static_cast<std::size_t>(n)]; }

struct home_profile
{
    std::map<std::pair<int, bool>, int> ext;   ///< (resource, depositless) -> sites
    std::map<std::uint16_t, int>        proc;  ///< recipe id -> facilities
    int universities = 0; ///< Staffed Universities on its ground (advance_research's count).
    int total        = 0;
    int fielded      = 0; ///< BL-1486: its OWN unit groups standing (count > 0), for the kit weight.
    int ports        = 0; ///< BL-1533: its OWN completed, standing ports, for the ship kit weight.
    int ships        = 0; ///< BL-1533: its OWN ships, for the ship kit weight.
};

home_profile build_home_profile(const world& w, entity_id nation)
{
    home_profile hp;
    // Integer counts only, under ordered keys: the walk order cannot reach the result.
    for (const entity_id owner : economic_owner_ids(w))
    {
        const std::vector<entity_id>* assets = assets_of(w, owner);
        if (assets == nullptr)
            continue;
        const bool home = owner_home_nation(w, owner) == nation;
        for (const entity_id bid : *assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.decommissioned || b.ticks_remaining > 0)
                continue;
            if (b.type == building_type::university && b.workforce_assigned > 0.0f)
                if (const auto tn = w.tile_to_nation.find(b.tile); tn != w.tile_to_nation.end() && tn->second == nation)
                    ++hp.universities;
            if (!home)
                continue;
            ++hp.total;
            if (b.type == building_type::extraction_site)
                ++hp.ext[{ static_cast<int>(b.target_resource),
                           placement_rules::is_depositless_site(w, b.tile, b.target_resource) }];
            else if (b.type == building_type::processing_facility && b.recipe != no_recipe)
                ++hp.proc[b.recipe];
        }
    }
    // BL-1486: the units it fields — its own groups only (the grant admits no
    // read of another nation's units). An integer count, so the map's walk
    // order cannot reach it.
    for (const auto& [uid, u] : w.units)
        if (u.count > 0 && owner_home_nation(w, u.owner) == nation)
            ++hp.fielded;
    // BL-1533 (AI_OPPONENT.md § 11, read 2026-11-08): its own ports and ships, and no
    // other nation's. Integer counts.
    hp.ports = static_cast<int>(own_standing_ports(w, nation).size());
    for (const auto& [sid, sh] : w.ships)
        if (sh.owner == nation)
            ++hp.ships;
    return hp;
}

struct line_emphasis
{
    double ext = 1.0, proc = 1.0, log = 1.0, res = 1.0, works = 1.0, space = 1.0;
    /// BL-1486: military_research's share x priority_count, with NO 0.5 floor
    /// (an average line 1, an unfunded line 0). Unscored: 1, as every line.
    double milres = 1.0;
};

line_emphasis emphasis_for(const world& w, entity_id nation)
{
    line_emphasis e;
    const auto it = w.nation_budgets.find(nation);
    if (it == w.nation_budgets.end())
        return e;
    double total = 0.0;
    for (const float x : it->second.weights)
        total += std::max(0.0f, x);
    if (!(total > 0.0))
        return e;
    const auto W = [&](budget_priority l) {
        const double share = static_cast<double>(std::max(0.0f, it->second.weights[static_cast<std::size_t>(l)]))
                           / total * static_cast<double>(priority_count);
        return 0.5 + 0.5 * share;
    };
    e.ext   = 0.5 * (W(budget_priority::charters) + W(budget_priority::public_works));
    e.proc  = 0.5 * (W(budget_priority::academic_research) + W(budget_priority::public_works));
    e.log   = W(budget_priority::logistics_maintenance);
    e.res   = W(budget_priority::academic_research);
    e.works = W(budget_priority::public_works);
    e.space = W(budget_priority::space_programme);
    e.milres = static_cast<double>(std::max(0.0f, it->second.weights[static_cast<std::size_t>(budget_priority::military_research)]))
             / total * static_cast<double>(priority_count);
    return e;
}

/// What an effect row unlocks, for the scorer: 0 nothing, 1 a recipe, 2 a
/// building or placement, 3 the space gate, 4 a near-space key (BL-1589). Read from the store's own kinds;
/// an unread row unlocks when it waits on a recipe and says "unlock", or waits
/// on a building or a placement the campaign does not yet carry.
int unlock_class(const io::dg::effect& ef)
{
    using io::dg::effect_kind;
    const std::string_view waits = ef.waits_on;
    const std::string_view what  = ef.what;
    switch (ef.kind)
    {
        case effect_kind::unlock_recipe:    return 1;
        case effect_kind::unlock_structure: return 2;
        case effect_kind::mechanic:
        {
            // BL-1589: Rocketry's dispatch key is the space gate (3); every other
            // near-space key is a space verb's promise (4); any other key, 0. BL-1522:
            // offshore drilling became a read mechanic; it still opens a placement (2),
            // as it did while it was an unread row waiting on "offshore placement".
            const std::string_view key = ef.target;
            if (key == "offshore_drilling")
                return 2;
            if (key == space_keys::dispatch)
                return 3;
            for (const std::string_view k : space_keys::near_space)
                if (key == k)
                    return 4;
            return 0;
        }
        case effect_kind::unread:
        {
            static constexpr std::string_view k_recipes[]   = { "fertiliser recipe", "plastics recipe", "microchip recipe" };
            static constexpr std::string_view k_buildings[] = { "Nuclear Plant", "Container Port", "offshore placement",
                                                                "coastal water placement" };
            for (const std::string_view r : k_recipes)
                if (waits == r && what.find("unlock") != std::string_view::npos)
                    return 1;
            for (const std::string_view b : k_buildings)
                if (waits == b)
                    return 2;
            return 0;
        }
        default: return 0;
    }
}

struct scorer_ctx
{
    const world&                           w;
    const recipe_registry&                 reg;
    const nation_ai_params&                p;
    entity_id                              nation;
    const std::bitset<io::dg::node_count>& held;
    home_profile                           hp;
    line_emphasis                          e;
};

bool open_target(const scorer_ctx& c, int m)
{
    // A node that may still become a candidate: unheld, not refused by a held
    // pair side, and not a quest whose deed is unmet.
    if (c.held.test(static_cast<std::size_t>(m)) || !deed_met(c.w, c.nation, m))
        return false;
    const int ex = dg(m).excludes;
    return ex < 0 || !c.held.test(static_cast<std::size_t>(ex));
}

/// direct(n), in relief units.
double direct_relief(const scorer_ctx& c, int n)
{
    const line_emphasis& e = c.e;
    double relief = 0.0;
    for (const auto& [key, count] : c.hp.ext)
    {
        effect_target at;
        at.resource = key.first;
        at.site     = extraction_site_name(static_cast<resource_type>(key.first), key.second);
        relief += count * (static_cast<double>(node_scalar_at(n, modifier_subject::extraction_rate, at)) - 1.0) * e.ext;
        effect_target lt;
        lt.resource = key.first;
        relief += count * (1.0 - static_cast<double>(node_scalar_at(n, modifier_subject::logistics_cost, lt))) * e.log;
    }
    for (const auto& [rid, count] : c.hp.proc)
    {
        const recipe* rc = c.reg.get_recipe(rid);
        if (rc == nullptr)
            continue;
        double yield = 0.0, haul = 0.0;
        int    nout  = 0;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(rc->outputs[r] > 0.0f))
                continue;
            effect_target at;
            at.group    = rc->group;
            at.recipe   = rc->name;
            at.resource = static_cast<int>(r);
            yield += static_cast<double>(node_scalar_at(n, modifier_subject::processing_yield, at)) - 1.0;
            effect_target lt;
            lt.resource = static_cast<int>(r);
            haul += 1.0 - static_cast<double>(node_scalar_at(n, modifier_subject::logistics_cost, lt));
            ++nout;
        }
        if (nout > 0)
            relief += count * (yield * e.proc + haul * e.log) / nout;
    }
    relief += (static_cast<double>(node_scalar_at(n, modifier_subject::national_research, effect_target{})) - 1.0)
            * std::max(1, c.hp.total) * e.res;
    if (c.hp.universities > 0)
    {
        effect_target ut;
        ut.building    = building_type::university;
        ut.scoped_only = true;
        relief += (static_cast<double>(node_scalar_at(n, modifier_subject::national_research, ut)) - 1.0)
                * c.hp.universities * e.res;
    }

    const io::dg::node& nd = dg(n);
    for (std::uint16_t i = nd.effect_begin; i < nd.effect_end; ++i)
        switch (unlock_class(io::dg::effects[i]))
        {
            case 1: relief += c.p.research_unlock_relief * e.proc;  break;
            case 2: relief += c.p.research_unlock_relief * e.works; break;
            case 3: relief += c.p.research_unlock_relief * e.space; break;
            case 4: relief += c.p.research_space_key_relief * e.space; break; // BL-1589
            default: break;
        }

    // BL-1486: the kit the node opens, one catalogue item per `unlock_kit` row
    // (tech_tree_store.js --check holds the rows and the catalogue equal), so
    // the scorer needs no link to the catalogue.
    // BL-1533 (Ben, 2026-11-08): a SHIP kit row is weighted by the nation's own fleet, not
    // its land units, and is worth nothing to a nation with no standing port of its own.
    int kit_items = 0, ship_items = 0;
    for (std::uint16_t i = nd.effect_begin; i < nd.effect_end; ++i)
        if (io::dg::effects[i].kind == io::dg::effect_kind::unlock_kit)
        {
            const char* id = io::dg::effects[i].target;
            if (id != nullptr && ship_kit_item_by_id(id) != k_no_kit_item)
                ++ship_items;
            else
                ++kit_items;
        }
    const double half = c.p.research_kit_units_half > 0.0f ? static_cast<double>(c.p.research_kit_units_half) : 1.0;
    if (kit_items > 0)
    {
        const double u    = static_cast<double>(c.hp.fielded);
        const double kit_weight = 0.5 * e.milres + 0.5 * (u / (u + half));
        relief += static_cast<double>(c.p.research_kit_relief) * kit_items * kit_weight;
    }
    if (ship_items > 0 && c.hp.ports > 0)
    {
        const double sh = static_cast<double>(c.hp.ships);
        const double ship_weight = 0.5 * e.milres + 0.5 * (sh / (sh + half));
        relief += static_cast<double>(c.p.research_kit_relief) * ship_items * ship_weight;
    }

    if (nd.t == io::dg::tier::major)
    {
        // The next cluster: the nodes this major brings within reach.
        double opened = 0.0;
        for (int m = 0; m < io::dg::node_count; ++m)
        {
            const io::dg::node& md = dg(m);
            if (m == n || !open_target(c, m))
                continue;
            int unmet = 0;
            bool completes = false;
            for (int g = 0; g < md.group_count; ++g)
            {
                bool met = false, has_n = false;
                for (const std::int16_t k : md.groups[static_cast<std::size_t>(g)])
                {
                    if (k < 0) continue;
                    met   |= c.held.test(static_cast<std::size_t>(k));
                    has_n |= k == n;
                }
                if (!met) { ++unmet; completes |= has_n; }
            }
            if (completes && unmet > 0)
                opened += static_cast<double>(md.cost_units) / unmet;
        }
        relief += (c.p.research_cluster_relief * opened + c.p.research_major_relief * nd.cost_units) * e.res;
    }
    return std::isfinite(relief) ? relief : 0.0;
}

/// BL-1613: direct(n) for EARLY SPACE node @p n, in relief units - the same rule
/// as `direct_relief`, over the Early Space tree's own rows. Its read modifiers
/// are processing_yield on propellant (priced over the nation's own processing
/// facilities, exactly as above); each far-space mechanic key is a space verb's
/// promise (research_space_key_relief x E(space), the near-space keys' rate); a
/// major is the cluster it closes (research_major_relief x E(space) x its cost
/// units - the space line, not the academic one, is what this tree serves). An
/// unread row relieves nothing.
double es_direct_relief(const scorer_ctx& c, int n)
{
    const line_emphasis& e = c.e;
    double relief = 0.0;
    for (const auto& [rid, count] : c.hp.proc)
    {
        const recipe* rc = c.reg.get_recipe(rid);
        if (rc == nullptr)
            continue;
        double yield = 0.0;
        int    nout  = 0;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(rc->outputs[r] > 0.0f))
                continue;
            effect_target at;
            at.group    = rc->group;
            at.recipe   = rc->name;
            at.resource = static_cast<int>(r);
            yield += static_cast<double>(early_space_node_scalar_at(n, modifier_subject::processing_yield, at)) - 1.0;
            ++nout;
        }
        if (nout > 0)
            relief += count * yield * e.proc / nout;
    }
    const io::es::node& nd = io::es::nodes[static_cast<std::size_t>(n)];
    for (std::uint16_t i = nd.effect_begin; i < nd.effect_end; ++i)
        if (io::es::effects[i].kind == io::es::effect_kind::mechanic)
            relief += c.p.research_space_key_relief * e.space;
    if (nd.t == io::es::tier::major)
        relief += c.p.research_major_relief * nd.cost_units * e.space;
    return std::isfinite(relief) ? relief : 0.0;
}

/// Deterministic per-nation bit for a pair tie: FNV-1a over the nation's
/// generated name and id.
bool pair_tie_prefers_higher(const world& w, entity_id nation)
{
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&](std::uint8_t b) { h = (h ^ b) * 1099511628211ull; };
    if (const auto it = w.nations.find(nation); it != w.nations.end())
        for (const char ch : it->second.name)
            mix(static_cast<std::uint8_t>(ch));
    for (int s = 0; s < 32; s += 8)
        mix(static_cast<std::uint8_t>((static_cast<std::uint64_t>(nation) >> s) & 0xFFu));
    return ((h >> 17) & 1u) != 0;
}

} // namespace

bool research_queue_idle(const world& w, entity_id nation)
{
    return research_queue_idle(w, nation, research_params{});
}

bool research_queue_idle(const world& w, entity_id nation, const research_params& rp)
{
    const auto it = w.nation_tech.find(nation);
    if (it == w.nation_tech.end())
        return true;
    for (const std::uint16_t q : it->second.queue)
        if (deed_met(w, nation, q))
            return false;
    // BL-1613: the Early Space tail. Read only when the Digitisation queue is idle,
    // so a nation with no tail answers exactly as before.
    bool any_tail = false;
    for (const std::uint16_t q : it->second.es_queue)
        if (q < io::es::node_count && !io::es::nodes[q].is_quest)
        {
            any_tail = true;
            break;
        }
    return !(any_tail && nation_meets_space_gate(w, nation, rp));
}

research_ai_pick choose_research_node(const world& w, const recipe_registry& reg,
                                      entity_id nation, const nation_ai_params& p)
{
    research_ai_pick pick;
    pick.nation = nation;
    if (w.nations.find(nation) == w.nations.end())
        return pick;

    static const std::bitset<io::dg::node_count> k_none{};
    const auto tit = w.nation_tech.find(nation);
    const std::bitset<io::dg::node_count>& held = tit != w.nation_tech.end() ? tit->second.held : k_none;

    scorer_ctx c{ w, reg, p, nation, held, build_home_profile(w, nation), emphasis_for(w, nation) };
    const research_params& rp    = reg.research();
    const std::int64_t     price = research_price_ppm(w, rp);

    // direct() is memoised per pick: a node may be a candidate and a major both.
    std::array<double, io::dg::node_count> direct{};
    std::array<bool, io::dg::node_count>   have{};
    const auto direct_of = [&](int n) {
        if (!have[static_cast<std::size_t>(n)])
        {
            direct[static_cast<std::size_t>(n)] = direct_relief(c, n);
            have[static_cast<std::size_t>(n)]   = true;
        }
        return direct[static_cast<std::size_t>(n)];
    };

    // Reach: each open major's worth, shared over its route by cost units.
    std::array<double, io::dg::node_count> reach{};
    std::vector<std::uint16_t> plan;
    for (int m = 0; m < io::dg::node_count; ++m)
    {
        if (dg(m).t != io::dg::tier::major || !open_target(c, m))
            continue;
        plan.clear();
        if (preview_enqueue(w, nation, m, &plan) != enqueue_result::queued || plan.empty())
            continue;
        double units = 0.0;
        for (const std::uint16_t k : plan)
            units += dg(k).cost_units;
        const double v = direct_of(m);
        if (!(units > 0.0) || !(v > 0.0))
            continue;
        for (const std::uint16_t k : plan)
            if (k != m) // the major itself is worth its direct value, not a share of it
                reach[k] += v * dg(k).cost_units / units;
    }
    // The planner's route takes the EARLIER side of a pick-one pair on a cost
    // tie; either side satisfies the requirement equally, so both sides carry
    // the larger share — the side is the nation's choice (its direct value,
    // then its seed), never the planner's tie-break.
    for (int a = 0; a < io::dg::node_count; ++a)
    {
        const int b = dg(a).excludes;
        if (b > a)
            reach[static_cast<std::size_t>(a)] = reach[static_cast<std::size_t>(b)] =
                std::max(reach[static_cast<std::size_t>(a)], reach[static_cast<std::size_t>(b)]);
    }

    const bool higher = pair_tie_prefers_higher(w, nation);
    for (int n = 0; n < io::dg::node_count; ++n)
    {
        if (held.test(static_cast<std::size_t>(n)) || !node_requirements_met(w, nation, n) || !deed_met(w, nation, n))
            continue;
        plan.clear();
        if (preview_enqueue(w, nation, n, &plan) != enqueue_result::queued || plan.size() != 1)
            continue; // queued already, or a pick-one pair refuses it
        ++pick.candidates;
        const std::int64_t relief_milli =
            relief_to_milli(direct_of(n) + reach[static_cast<std::size_t>(n)], p.research_relief_rp);
        const std::int64_t cost_milli = node_cost_milli(n, rp, price);
        const std::int64_t score      = sat_sub(relief_milli, cost_milli);
        bool take = pick.node < 0 || score > pick.score_milli;
        // A tie with the pair sibling breaks by the nation's seed; any other tie
        // keeps the lower index (the ascending walk).
        if (!take && score == pick.score_milli && dg(n).excludes == pick.node)
            take = higher;
        if (take)
        {
            pick.node         = n;
            pick.relief_milli = relief_milli;
            pick.cost_milli   = cost_milli;
            pick.score_milli  = score;
        }
    }

    // BL-1613: the Early Space tree, once the nation meets the gate into space.
    // The same rule over its own rows and routes: direct, plus each open major's
    // worth shared over its route by cost units. The tree has no pick-one pair
    // and every deed is unread, so a quest is never a candidate or a route. A
    // score must BEAT the best Digitisation node: a tie keeps the earlier tree.
    if (!nation_meets_space_gate(w, nation, rp))
        return pick;
    static const std::bitset<io::es::node_count> k_es_none{};
    const std::bitset<io::es::node_count>& es_held = tit != w.nation_tech.end() ? tit->second.es_held : k_es_none;
    std::array<double, io::es::node_count> es_direct{};
    std::array<bool, io::es::node_count>   es_have{};
    const auto es_direct_of = [&](int n) {
        if (!es_have[static_cast<std::size_t>(n)])
        {
            es_direct[static_cast<std::size_t>(n)] = es_direct_relief(c, n);
            es_have[static_cast<std::size_t>(n)]   = true;
        }
        return es_direct[static_cast<std::size_t>(n)];
    };
    std::array<double, io::es::node_count> es_reach{};
    for (int m = 0; m < io::es::node_count; ++m)
    {
        const io::es::node& md = io::es::nodes[static_cast<std::size_t>(m)];
        if (md.t != io::es::tier::major || md.is_quest || es_held.test(static_cast<std::size_t>(m)))
            continue;
        plan.clear();
        if (preview_enqueue_early_space(w, nation, m, &plan, rp) != enqueue_result::queued || plan.empty())
            continue;
        double units = 0.0;
        for (const std::uint16_t k : plan)
            units += io::es::nodes[k].cost_units;
        const double v = es_direct_of(m);
        if (!(units > 0.0) || !(v > 0.0))
            continue;
        for (const std::uint16_t k : plan)
            if (k != m)
                es_reach[k] += v * io::es::nodes[k].cost_units / units;
    }
    for (int n = 0; n < io::es::node_count; ++n)
    {
        if (io::es::nodes[static_cast<std::size_t>(n)].is_quest || !early_space_node_available(w, nation, n, rp))
            continue;
        plan.clear();
        if (preview_enqueue_early_space(w, nation, n, &plan, rp) != enqueue_result::queued || plan.size() != 1)
            continue; // queued already
        ++pick.candidates;
        const std::int64_t relief_milli =
            relief_to_milli(es_direct_of(n) + es_reach[static_cast<std::size_t>(n)], p.research_relief_rp);
        const std::int64_t cost_milli = early_space_node_cost_milli(n, rp, price);
        const std::int64_t score      = sat_sub(relief_milli, cost_milli);
        if (pick.node < 0 || score > pick.score_milli)
        {
            pick.node         = n;
            pick.early_space  = true;
            pick.relief_milli = relief_milli;
            pick.cost_milli   = cost_milli;
            pick.score_milli  = score;
        }
    }
    return pick;
}

namespace {

/// BL-1613: queue a pick on the tree it names.
bool enqueue_pick(world& w, const recipe_registry& reg, entity_id n, const research_ai_pick& pick)
{
    return (pick.early_space ? enqueue_early_space_node(w, n, pick.node, reg.research())
                             : enqueue_node(w, n, pick.node))
           == enqueue_result::queued;
}

} // namespace

namespace {

std::vector<entity_id> research_ai_nations(const world& w, bool spectating)
{
    std::vector<entity_id> ids;
    // The age opens at the handover: everything researched in the settle is
    // erased (clear_research_at_handover), so a queue filled then would only
    // have the research line spend the treasury on nothing.
    if (!research_age_open(w))
        return ids;
    ids.reserve(w.nations.size());
    // The player's nation is never queued for in a seated session; under
    // spectate nobody is seated and the seat's nation is queued for too (Ben,
    // 2026-10-15, AI_OPPONENT.md § 11).
    for (const auto& kv : w.nations)
        if (!(!spectating && is_seated(w, kv.first)) && !kv.second.ended) // BL-1899: any seat // BL-1562: an ended nation researches nothing
            ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    return ids;
}

} // namespace

int run_nation_research_ai(world& w, const recipe_registry& reg, bool spectating,
                           std::vector<research_ai_pick>* out)
{
    int queued = 0;
    for (const entity_id n : research_ai_nations(w, spectating))
    {
        if (!research_queue_idle(w, n, reg.research()))
            continue;
        research_ai_pick pick = choose_research_node(w, reg, n, reg.nation_ai());
        if (pick.node >= 0)
        {
            pick.queued = enqueue_pick(w, reg, n, pick);
            if (pick.queued)
                ++queued;
        }
        if (out)
            out->push_back(pick);
    }
    return queued;
}

int run_nation_research_repick(world& w, const recipe_registry& reg, bool spectating,
                               std::vector<research_ai_pick>* out)
{
    const nation_ai_params& p = reg.nation_ai();
    int queued = 0;
    // BL-1642: the ruling's bound is per QUARTER (Ben, 2026-10-15); on the monthly tick
    // it is spread over the quarter's three months (8 a quarter: 2, 3, 3), so a quarter
    // still re-picks at most the ruling's count.
    const int repicks = quarter_count_this_tick(p.research_repicks_per_quarter, w.current_econ_tick);
    for (const entity_id n : research_ai_nations(w, spectating))
    {
        // One node queued at a time: re-pick only while the queue is idle and
        // the pool already holds the next pick's whole cost, so it completes
        // now from RP in hand. No treasury is spent here (the line paid only
        // what the queue owed in advance_research).
        for (int k = 0; k < repicks && research_queue_idle(w, n, reg.research()); ++k)
        {
            const auto tit = w.nation_tech.find(n);
            if (tit == w.nation_tech.end())
                break;
            research_ai_pick pick = choose_research_node(w, reg, n, p);
            if (pick.node < 0 || tit->second.pool_milli < pick.cost_milli)
                break;
            pick.queued = enqueue_pick(w, reg, n, pick);
            if (out)
                out->push_back(pick);
            if (!pick.queued)
                break;
            ++queued;
            if (flow_research_queue(w, n, reg.research()) == 0)
                break; // not completed (cannot happen with the pool covering it); stays queued
        }
    }
    return queued;
}

// ---------------------------------------------------------------------------
// BL-1589 — the space pick. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

namespace {

/// The key a fittable module kind needs (stations.cpp's own table, which is
/// file-local there). Truss and out-of-range: none.
std::string_view space_module_key(uint8_t kind)
{
    switch (static_cast<station_module_kind>(kind))
    {
        case station_module_kind::research:             return space_keys::module_research;
        case station_module_kind::defence:              return space_keys::module_defence;
        case station_module_kind::power:                return space_keys::module_power;
        case station_module_kind::dock:                 return space_keys::module_dock;
        case station_module_kind::habitation:           return space_keys::module_habitation;
        case station_module_kind::life_support:         return space_keys::module_life_support;
        case station_module_kind::fuel_depot:           return space_keys::module_fuel_depot;
        case station_module_kind::shipyard:             return space_keys::module_shipyard;
        case station_module_kind::microgravity_factory: return space_keys::module_microgravity_factory;
        case station_module_kind::observatory:          return space_keys::module_observatory;
        case station_module_kind::comms_relay:          return space_keys::module_comms_relay;
        case station_module_kind::cargo_hold:           return space_keys::module_cargo_hold;
        case station_module_kind::market:               return space_keys::module_market;
        case station_module_kind::truss:                break;
    }
    return {};
}

/// The nation's space upkeep a quarter: every own asset not lost, ascending id.
float space_upkeep_of(const world& w, entity_id nation)
{
    float sum = 0.0f;
    for (const auto& [id, a] : w.space_assets)
        if (a.owner == nation && a.state != space_asset_state::lost)
            sum += a.upkeep;
    return sum;
}

/// Does the reserve rule admit spending @p cost on an asset of @p new_upkeep?
bool space_reserve_admits(const world& w, entity_id nation, const nation_ai_params& p,
                          float cost, float new_upkeep)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return false;
    const float upkeep  = space_upkeep_of(w, nation) + new_upkeep;
    const float treasury = nit->second.treasury;
    const float reserve  = std::clamp(p.space_reserve_share, 0.0f, 1.0f) * std::max(0.0f, treasury)
                         + static_cast<float>(std::max(0, p.space_reserve_upkeep_quarters)) * upkeep;
    return std::isfinite(cost) && nit->second.treasury - cost >= reserve;
}

/// The station's covers if every fitted part (in transit or in place, not lost)
/// worked, plus one more module of @p kind: can power, crew room and life
/// support all carry it?
bool station_would_cover(const world& w, const station_params& stp, const space_station& st,
                         float solar, uint8_t kind)
{
    float supply = stp.core_power_supply * solar, draw = 0.0f;
    int   room = stp.core_crew_room, life = stp.core_life_support, crew = stp.core_crew_needed;
    const auto add = [&](uint8_t k) {
        if (k >= station_fittable_kind_count)
            return;
        const station_module_spec& m = stp.modules[k];
        supply += m.power_supply * solar;
        draw   += m.power_draw;
        room   += m.crew_room;
        life   += m.life_support;
        crew   += m.crew_needed;
    };
    for (const entity_id part : st.slots) // slot order: deterministic
    {
        if (part == null_entity || part == st.core)
            continue;
        const auto it = w.space_assets.find(part);
        if (it == w.space_assets.end() || it->second.state == space_asset_state::lost)
            continue;
        add(it->second.module);
    }
    add(kind);
    return supply >= draw && room >= crew && life >= crew;
}

} // namespace

space_ai_pick choose_space_action(const world& w, const recipe_registry& reg, entity_id nation,
                                  const nation_ai_params& p)
{
    space_ai_pick pick;
    pick.nation = nation;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return pick;
    const nation_component& nc = nit->second;
    // The seam's own params: the registry's, with the fair-price ceiling copied
    // in (space_command.cpp does the same), so a quote here is the launch's.
    space_asset_params sp = reg.space_assets();
    sp.reservation_mult   = reg.price_band().reservation_mult;
    const station_params& stp = reg.stations();

    if (!nation_has_mechanic(w, nation, space_keys::dispatch))
    {
        pick.block = space_ai_block::no_rocketry;
        return pick;
    }
    const entity_id home = space_home_body_of(w, nation);
    if (home == null_entity || !space_has_staffed_pad(w, nation, home))
    {
        pick.block = space_ai_block::no_launchpad;
        return pick;
    }
    // What it already holds, ascending id.
    bool      has_comms = false;
    entity_id station   = null_entity;
    for (const auto& [id, a] : w.space_assets)
        if (a.owner == nation && a.state != space_asset_state::lost && a.cls == space_asset_class::satellite
            && a.role == space_satellite_role::comms)
            has_comms = true;
    for (const auto& [id, st] : w.stations)
        if (st.owner == nation)
        {
            station = id;
            break;
        }

    // The first wall a wanted-but-not-taken action met, reported if nothing is taken.
    space_ai_block wall = space_ai_block::nothing_wanted;
    const auto note = [&](space_ai_block b) {
        if (wall == space_ai_block::nothing_wanted)
            wall = b;
    };

    // ---- 1. a comms satellite to the home low orbit -----------------------
    if (!has_comms && nation_has_mechanic(w, nation, space_keys::role_comms))
    {
        const orbital_node node{home, orbital_node_kind::low_orbit};
        const space_launch_quote q =
            quote_space_launch(w, sp, nation, space_asset_class::satellite, node, space_satellite_role::comms);
        const float up = sp.upkeep[static_cast<std::size_t>(space_asset_class::satellite)];
        if (q.result != space_launch_result::launched)
        {
            note(space_ai_block::refused);
            if (pick.quote == space_launch_result::launched)
                pick.quote = q.result; // BL-1615: say which wall
        }
        else if (!space_reserve_admits(w, nation, p, q.cost, up))
            note(space_ai_block::reserve);
        else
        {
            pick.action = space_ai_action::comms_satellite;
            pick.block  = space_ai_block::none;
            pick.node   = node;
            pick.cost   = q.cost;
            return pick;
        }
    }

    // ---- 2. a station core at the cheapest free home node ------------------
    if (station == null_entity && nation_has_mechanic(w, nation, space_keys::station_core))
    {
        static constexpr orbital_node_kind k_kinds[] = {
            orbital_node_kind::low_orbit, orbital_node_kind::high_orbit, orbital_node_kind::l1,
            orbital_node_kind::l2,        orbital_node_kind::l4,         orbital_node_kind::l5,
        };
        bool         found = false, crew_short = false;
        orbital_node best{};
        float        best_cost = 0.0f;
        for (const orbital_node_kind k : k_kinds)
        {
            const orbital_node node{home, k};
            if (!orbital_node_valid(w, node))
                continue;
            const station_op op = quote_found_station(w, sp, stp, nation, node);
            if (op.result == station_result::rejected_no_crew)
            {
                crew_short = true;
                continue;
            }
            if (op.result != station_result::ok)
                continue;
            const space_launch_quote q = quote_space_launch(w, sp, nation, space_asset_class::station_core, node);
            if (q.result != space_launch_result::launched)
            {
                if (pick.quote == space_launch_result::launched)
                    pick.quote = q.result; // BL-1615: say which wall
                continue;
            }
            if (!found || q.cost < best_cost) // ties keep the earlier kind
            {
                found     = true;
                best      = node;
                best_cost = q.cost;
            }
        }
        const float up = sp.upkeep[static_cast<std::size_t>(space_asset_class::station_core)];
        if (!found)
            note(crew_short ? space_ai_block::crew_short : space_ai_block::refused);
        else if (!space_reserve_admits(w, nation, p, best_cost, up))
            note(space_ai_block::reserve);
        else
        {
            pick.action = space_ai_action::station_core;
            pick.block  = space_ai_block::none;
            pick.node   = best;
            pick.cost   = best_cost;
            return pick;
        }
    }

    // ---- 3. the next module toward the target layout ----------------------
    if (station != null_entity)
    {
        const space_station& st = w.stations.at(station);
        int empty = -1;
        for (int i = 0; i < static_cast<int>(st.slots.size()); ++i)
            if (st.slots[static_cast<std::size_t>(i)] == null_entity && i != st.centre())
            {
                empty = i;
                break;
            }
        std::array<int, station_fittable_kind_count> have{};
        for (const entity_id part : st.slots)
        {
            if (part == null_entity || part == st.core)
                continue;
            const auto it = w.space_assets.find(part);
            if (it != w.space_assets.end() && it->second.state != space_asset_state::lost
                && it->second.module < station_fittable_kind_count)
                ++have[it->second.module];
        }
        if (empty >= 0)
        {
            const float solar = evaluate_station_budget(w, stp, station, w.current_econ_tick).solar_factor;
            std::array<int, station_fittable_kind_count> wanted{};
            for (const uint8_t kind : p.space_station_target)
            {
                if (kind >= station_fittable_kind_count)
                    break;
                ++wanted[kind];
                if (have[kind] >= wanted[kind])
                    continue; // this entry is already met
                const station_module_spec& spec = stp.modules[kind];
                if (spec.edge_only && !station_slot_on_edge(st.level, empty))
                    continue;
                if (!nation_has_mechanic(w, nation, space_module_key(kind)))
                    continue;
                if (spec.crew_needed > nc.astronauts)
                {
                    note(space_ai_block::crew_short);
                    continue;
                }
                if (!station_would_cover(w, stp, st, solar, kind))
                    continue;
                const space_launch_quote q =
                    quote_space_launch(w, sp, nation, space_asset_class::station_module, st.node);
                const float up = sp.upkeep[static_cast<std::size_t>(space_asset_class::station_module)];
                if (q.result != space_launch_result::launched)
                {
                    note(space_ai_block::refused);
                    if (pick.quote == space_launch_result::launched)
                        pick.quote = q.result; // BL-1615: say which wall
                    break; // every module launch to this node quotes the same
                }
                if (!space_reserve_admits(w, nation, p, q.cost, up))
                {
                    note(space_ai_block::reserve);
                    break;
                }
                pick.action  = space_ai_action::station_module;
                pick.block   = space_ai_block::none;
                pick.node    = st.node;
                pick.station = station;
                pick.slot    = empty;
                pick.module  = kind;
                pick.cost    = q.cost;
                return pick;
            }
        }
    }

    pick.block = wall;
    return pick;
}

int run_nation_space_ai(world& w, const recipe_registry& reg, std::vector<space_ai_pick>* out)
{
    if (w.nations.empty() || !research_age_open(w))
        return 0;
    const nation_ai_params& p = reg.nation_ai();
    // The player's nation is never acted on, spectated or not (the grant's
    // "Not admitted"). Ascending id.
    int issued = 0;
    for (const entity_id n : sorted_nation_ids(w))
    {
        if (is_seated(w, n)) // BL-1899: any seat
            continue;
        space_ai_pick pick = choose_space_action(w, reg, n, p);
        if (pick.action != space_ai_action::none)
        {
            space_command c;
            c.nation = n;
            if (pick.action != space_ai_action::station_module)
            {
                c.node_body = pick.node.body;
                c.node_kind = static_cast<uint8_t>(pick.node.kind);
            }
            switch (pick.action)
            {
                case space_ai_action::comms_satellite:
                    c.verb = static_cast<uint8_t>(space_verb::launch);
                    c.cls  = static_cast<uint8_t>(space_asset_class::satellite);
                    c.role = static_cast<uint8_t>(space_satellite_role::comms);
                    break;
                case space_ai_action::station_core:
                    c.verb = static_cast<uint8_t>(space_verb::found_station);
                    break;
                case space_ai_action::station_module:
                    c.verb    = static_cast<uint8_t>(space_verb::fit_module);
                    c.subject = pick.station;
                    c.slot    = pick.slot;
                    c.module  = pick.module;
                    break;
                case space_ai_action::none:
                    break;
            }
            pick.result = apply_space_command(w, reg, c).result;
            if (pick.result == space_command_result::applied)
                ++issued;
            else
                pick.block = space_ai_block::refused;
        }
        if (out)
            out->push_back(pick);
    }
    return issued;
}

// ---------------------------------------------------------------------------
// BL-1608 — the far-space pick. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

namespace {

constexpr std::size_t k_far_prop = static_cast<std::size_t>(resource_type::propellant);

/// The fair-price ceiling every far-space draw obeys: the registry's, as the
/// launch seam copies it into its own params (space_command.cpp).
space_unit_params far_space_params(const recipe_registry& reg)
{
    space_unit_params sup = reg.space_units();
    sup.reservation_mult  = reg.price_band().reservation_mult;
    return sup;
}

/// The best item the nation holds the key for in slot @p s of hull @p h: the
/// slot's own figure (drive: exhaust; tanks: capacity; armament: firepower;
/// armour: armour), ties to the lowest catalogue id. `k_no_space_item` if none.
uint8_t best_space_item(const world& w, entity_id nation, space_hull h, space_unit_slot s)
{
    const std::vector<space_item>& cat = space_item_catalogue();
    uint8_t best   = k_no_space_item;
    float   best_v = -1.0f;
    for (std::size_t i = 0; i < cat.size() && i < k_no_space_item; ++i)
    {
        const space_item& it = cat[i];
        if (it.slot != s || (it.hull_mask & (1u << static_cast<unsigned>(h))) == 0)
            continue;
        if (!it.key.empty() && !nation_has_mechanic(w, nation, it.key))
            continue;
        float v = 0.0f;
        switch (s)
        {
            case space_unit_slot::drive:    v = it.exhaust; break;
            case space_unit_slot::tanks:    v = it.tank; break;
            case space_unit_slot::armament: v = it.firepower; break;
            case space_unit_slot::armour:   v = it.armour; break;
            default:                        v = 0.0f; break;
        }
        if (v > best_v)
        {
            best   = static_cast<uint8_t>(i);
            best_v = v;
        }
    }
    return best;
}

/// The best design the nation can hold for @p h. False when the hull is retired or its
/// key, or any slot's item, is not held.
bool best_space_design(const world& w, entity_id nation, space_hull h, space_design& out)
{
    if (space_hull_retired(h)
        || !nation_has_mechanic(w, nation, space_hull_table()[static_cast<std::size_t>(h)].key))
        return false;
    out.fill(k_no_space_item);
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
    {
        const space_unit_slot slot = static_cast<space_unit_slot>(s);
        if (!space_hull_has_slot(h, slot))
            continue;
        const uint8_t it = best_space_item(w, nation, h, slot);
        if (it == k_no_space_item)
            return false;
        out[s] = it;
    }
    return evaluate_space_design(h, out).valid;
}

/// The bodies @p nation holds a base on, ascending.
std::vector<entity_id> own_base_bodies(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    for (const auto& [cid, b] : w.offworld_bases)
    {
        (void)b;
        const entity_id t = offworld_base_tile(w, cid);
        const auto nt = w.tile_to_nation.find(t);
        const auto tt = w.tiles.find(t);
        if (t != null_entity && nt != w.tile_to_nation.end() && nt->second == nation && tt != w.tiles.end())
            out.push_back(tt->second.body);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

/// The raise of @p h at @p nation's staffed pad on @p body, priced as the verb
/// prices it (space_units.cpp raise_at). `ok` with @p cost, or the wall.
far_space_block quote_far_raise(const world& w, const space_unit_params& sup, entity_id nation, space_hull h,
                                entity_id body, float& cost, float& upkeep)
{
    const space_design* d = space_unit_design_of(w, nation, h);
    if (d == nullptr)
        return far_space_block::refused;
    const space_design_stats st = evaluate_space_design(h, *d);
    const entity_id pad = space_staffed_pad_on(w, nation, body);
    if (pad == null_entity)
        return far_space_block::no_pad;
    if (space_blockaded(w, nation, body))
        return far_space_block::blockaded;
    const entity_id market = space_market_on_body(w, w.buildings.at(pad).tile, body);
    // BL-1637: the kit and the tank off the shelf; the climb off the pad's boost.
    std::array<float, resource_count> lot = st.goods;
    lot[k_far_prop] += st.tank;
    if (market == null_entity || !space_quote_lot(w, sup, market, lot, &cost))
        return far_space_block::shelf_short;
    if (!(space_pad_boost(w, pad) >= space_climb_boost(w, sup, body, st.dry_mass + st.tank)))
        return far_space_block::boost_short;
    if (!rocket_pad_has_rocket(w, pad)) // BL-1922: a raise uses one up
        return far_space_block::no_rocket;
    if (w.nations.at(nation).astronauts < st.crew)
        return far_space_block::crew_short;
    upkeep = st.upkeep;
    return far_space_block::none;
}

/// A top-up of @p u over its owner's pad in that body's low orbit, priced.
far_space_block quote_far_refuel(const world& w, const space_unit_params& sup, entity_id nation, const space_unit& u,
                                 float& cost)
{
    if (u.state != space_unit_state::idle || u.node.kind != orbital_node_kind::low_orbit)
        return far_space_block::no_dv;
    const entity_id pad = space_staffed_pad_on(w, nation, u.node.body);
    if (pad == null_entity)
        return far_space_block::no_dv;
    if (space_blockaded(w, nation, u.node.body))
        return far_space_block::blockaded;
    const float need = evaluate_space_design(u.hull, u.design).tank - u.propellant;
    if (!(need > 0.0f))
        return far_space_block::no_dv;
    std::array<float, resource_count> lot{};
    lot[k_far_prop] = need;
    const entity_id market = space_market_on_body(w, w.buildings.at(pad).tile, u.node.body);
    if (market == null_entity || !space_quote_lot(w, sup, market, lot, &cost))
        return far_space_block::shelf_short;
    return far_space_block::none;
}

/// Can @p u pay the move to @p to from where it stands?
bool far_move_paid(const world& w, const space_unit& u, orbital_node to)
{
    const orbital_path_result path = orbital_path(w, orbital_graph_params{}, u.node, to);
    if (!path.ok || !std::isfinite(path.dv))
        return false;
    const float burn = space_unit_burn_for(u, static_cast<float>(path.dv));
    return std::isfinite(burn) && burn <= u.propellant;
}

/// BL-1927: a body a Lander could reach, from the running pad nearest it by thrust cost.
struct base_reach
{
    entity_id body = null_entity;
    entity_id pad  = null_entity;
    float     dv   = 0.0f;
    int       mapped = 0;         ///< Regions the nation has mapped there.
    std::vector<offworld_base_site> sites;
    bool      to_prospect = false; ///< Mapped ground no province of which is prospected yet.
};

/// The thrust cost from @p from's surface to @p to's, or +infinity with no path.
float surface_dv(const world& w, entity_id from, entity_id to)
{
    const orbital_path_result path =
        orbital_path(w, orbital_graph_params{}, orbital_node{from, orbital_node_kind::surface},
                     orbital_node{to, orbital_node_kind::surface});
    return path.ok && std::isfinite(path.dv) ? static_cast<float>(path.dv)
                                             : std::numeric_limits<float>::infinity();
}

/// Where a base could go (nation_ai.hpp, THE BASE): the target, or a null body.
base_reach base_target(const world& w, const recipe_registry& reg, entity_id nation,
                       const std::vector<entity_id>& pads)
{
    const float     range = rocket_stats_of(w, nation, reg.rockets()).range_dv;
    const entity_id home  = space_home_body_of(w, nation);
    std::set<entity_id> bound; // bodies a Lander of its own is flying to
    for (const auto& [id, f] : w.rocket_flights)
        if (f.nation == nation && f.kind == rocket_flight_kind::lander)
            bound.insert(f.to_body);
    std::vector<entity_id> bodies;
    for (const auto& [bid, b] : w.bodies)
        if (bid != home && survey_knowledge_applies(w, bid) && bound.count(bid) == 0
            && offworld_base_capital(w, nation, bid) == null_entity)
            bodies.push_back(bid);
    std::sort(bodies.begin(), bodies.end());

    base_reach best;
    for (const entity_id bid : bodies) // ascending, so a tie keeps the lowest id
    {
        base_reach r;
        r.body = bid;
        for (const entity_id pad : pads) // ascending
        {
            const entity_id from = rocket_pad_body(w, nation, pad);
            if (from == bid)
                continue;
            const float dv = surface_dv(w, from, bid);
            if (dv <= range && (r.pad == null_entity || dv < r.dv))
            {
                r.pad = pad;
                r.dv  = dv;
            }
        }
        if (r.pad == null_entity)
            continue;
        const body_survey_knowledge* k = survey_knowledge_of(w, nation, bid);
        r.mapped = k != nullptr ? k->regions_mapped : 0;
        if (best.body != null_entity
            && (r.mapped != best.mapped ? r.mapped < best.mapped : r.mapped > 0 || !(r.dv < best.dv)))
            continue;
        if (r.mapped > 0)
        {
            r.sites = offworld_base_candidates(w, nation, bid);
            const survey_province_tally t = survey_province_counts(w, nation, bid);
            if (r.sites.empty() && t.total > 0 && t.prospected >= t.total)
                continue; // prospected out, and every site of it taken
            // A body never partitioned is partitioned by its first prospecting.
            r.to_prospect = t.total == 0 || t.mapped > t.prospected;
        }
        best = std::move(r);
    }
    return best;
}

/// The site with the most deposit on its province's free ground; ties keep the lowest
/// province. @p sites ascend by province and are not empty.
entity_id richest_site(const world& w, const std::vector<offworld_base_site>& sites)
{
    entity_id best = null_entity;
    float     best_d = -1.0f;
    for (const offworld_base_site& s : sites)
    {
        float d = 0.0f;
        if (const province* pr = w.provinces.find(s.province))
            for (const entity_id t : pr->tiles)
                if (const auto tit = w.tiles.find(t); tit != w.tiles.end() && w.tile_to_nation.count(t) == 0)
                    for (const float v : tit->second.resource_deposit)
                        d += std::max(0.0f, v);
        if (d > best_d)
        {
            best   = s.tile;
            best_d = d;
        }
    }
    return best;
}

/// Does @p nation have an asset of @p cls (a satellite of role @p role) at @p body, or on
/// its way there? A lost one counts for nothing.
bool asset_serves(const world& w, entity_id nation, space_asset_class cls, space_satellite_role role, entity_id body)
{
    for (const auto& [id, a] : w.space_assets) // any-of
        if (a.owner == nation && a.cls == cls && a.role == role && a.node.body == body
            && a.state != space_asset_state::lost)
            return true;
    return false;
}

/// THE BASE (nation_ai.hpp, step 3): the one thing its target lacks. True with @p pick filled
/// when there is something to launch now; else false, with the wall in @p why.
bool choose_base_step(const world& w, const recipe_registry& reg, entity_id nation, const nation_ai_params& p,
                      far_space_pick& pick, far_space_block& why)
{
    const std::vector<entity_id> pads = launch_pads_of(w, nation);
    if (pads.empty())
    {
        why = far_space_block::no_pad;
        return false;
    }
    const base_reach t = base_target(w, reg, nation, pads);
    if (t.body == null_entity)
    {
        why = far_space_block::no_target;
        return false;
    }
    pick.body = t.body;

    // ---- a. THE MISSION ----
    if (!t.sites.empty())
    {
        const entity_id tile = richest_site(w, t.sites);
        lander_quote best;
        for (const entity_id pad : pads) // ascending: a tie keeps the lowest id
        {
            const lander_quote q = quote_lander(w, reg, nation, pad, tile);
            if (q.ok() ? !best.ok() || q.credits < best.credits : !best.ok() && pad == t.pad)
                best = q; // the cheapest that flies; else what stops the nearest pad
        }
        pick.lander = best.result;
        pick.pad    = best.pad;
        if (!best.ok())
        {
            why = far_space_block::lander_refused;
            return false;
        }
        if (!space_reserve_admits(w, nation, p, best.credits, 0.0f))
        {
            why = far_space_block::reserve;
            return false;
        }
        pick.action = far_space_action::launch_lander;
        pick.tile   = tile;
        pick.to     = orbital_node{t.body, orbital_node_kind::surface};
        pick.cost   = best.credits;
        return true;
    }

    // ---- b. THE ROVER, c. THE SURVEY SATELLITE: one launch, priced as the near pick's are. ----
    const bool rover = t.to_prospect;
    const space_asset_class    cls  = rover ? space_asset_class::rover : space_asset_class::satellite;
    const space_satellite_role role = rover ? space_satellite_role::none : space_satellite_role::survey;
    if (asset_serves(w, nation, cls, role, t.body))
    {
        why = rover ? far_space_block::prospecting : far_space_block::surveying;
        return false;
    }
    if (!rover && !nation_has_mechanic(w, nation, space_keys::role_survey))
    {
        why = far_space_block::no_survey_key;
        return false;
    }
    space_asset_params sp = reg.space_assets();
    sp.reservation_mult   = reg.price_band().reservation_mult;
    const entity_id from  = rocket_pad_body(w, nation, t.pad);
    // A satellite takes the body's low orbit, or its high one when every low slot is held.
    const orbital_node_kind kinds[] = {rover ? orbital_node_kind::surface : orbital_node_kind::low_orbit,
                                       orbital_node_kind::high_orbit};
    pick.pad = t.pad;
    for (std::size_t i = 0; i < (rover ? 1u : 2u); ++i)
    {
        const orbital_node node{t.body, kinds[i]};
        const space_launch_quote q = quote_space_launch(w, sp, nation, cls, node, role, from);
        pick.launch = q.result;
        if (q.result == space_launch_result::rejected_no_slot)
            continue;
        if (q.result != space_launch_result::launched)
            break;
        if (!space_reserve_admits(w, nation, p, q.cost, sp.upkeep[static_cast<std::size_t>(cls)]))
        {
            why = far_space_block::reserve;
            return false;
        }
        pick.action = rover ? far_space_action::launch_rover : far_space_action::launch_survey;
        pick.to     = node;
        pick.cost   = q.cost;
        return true;
    }
    why = far_space_block::launch_refused;
    return false;
}

} // namespace

far_space_pick choose_far_space_action(const world& w, const recipe_registry& reg, entity_id nation,
                                       const nation_ai_params& p)
{
    far_space_pick pick;
    pick.nation = nation;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return pick;
    if (!nation_has_mechanic(w, nation, space_keys::dispatch))
    {
        pick.block = far_space_block::no_rocketry;
        return pick;
    }
    const entity_id home = space_home_body_of(w, nation);
    if (home == null_entity)
    {
        pick.block = far_space_block::nothing_wanted;
        return pick;
    }
    const space_unit_params sup = far_space_params(reg);
    const orbital_node home_low{home, orbital_node_kind::low_orbit};

    far_space_block wall = far_space_block::nothing_wanted;
    const auto note = [&](far_space_block b) {
        if (wall == far_space_block::nothing_wanted)
            wall = b;
    };
    const auto take = [&](far_space_action a) {
        pick.action = a;
        pick.block  = far_space_block::none;
        return pick;
    };

    // What it holds in space, ascending unit id.
    int  armed = 0;
    for (const auto& [id, u] : w.space_units)
    {
        if (u.owner != nation)
            continue;
        if (space_unit_firepower(u) > 0.0f)
            ++armed;
    }
    // BL-1828 (SPACE_FLEETS.md § Raising and launching): a hull still under construction
    // counts as held, as a land hire still mustering counts against the force sizing - so
    // a rival does not order the same hull again every month of its build time.
    for (const auto& [id, o] : w.space_raises)
    {
        const space_unit& u = o.unit;
        if (u.owner != nation)
            continue;
        if (space_unit_firepower(u) > 0.0f)
            ++armed;
    }
    // ---- 1. DESIGN --------------------------------------------------------
    bool any_hull = false;
    for (std::size_t hi = 0; hi < space_hull_count; ++hi)
    {
        const space_hull h = static_cast<space_hull>(hi);
        if (space_hull_retired(h) || !nation_has_mechanic(w, nation, space_hull_table()[hi].key))
            continue;
        any_hull = true;
        space_design best{};
        if (!best_space_design(w, nation, h, best))
            continue;
        const space_design* live = space_unit_design_of(w, nation, h);
        if (live == nullptr || *live != best)
        {
            pick.hull   = static_cast<uint8_t>(h);
            pick.design = best;
            return take(far_space_action::design);
        }
    }
    // BL-1927: a base needs no hull, so a nation with only the base key goes on to step 3.
    const bool wants_base = nation_has_mechanic(w, nation, space_keys::base_founding)
        && offworld_base_count(w, nation) + landers_in_flight(w, nation)
               < std::min(std::max(0, p.far_space_bases_max), offworld_base_limit(w, nation));
    if (!any_hull && !wants_base)
    {
        pick.block = far_space_block::no_hull;
        return pick;
    }

    // ---- 2. WAR -------------------------------------------------------------
    std::vector<entity_id> hostiles;
    for (const entity_id o : sorted_nation_ids(w))
        if (o != nation && space_hostile(w, nation, o))
            hostiles.push_back(o);
    if (!hostiles.empty())
    {
        // a. BOMBARD: an idle missile-armed unit in a low orbit, no standing order.
        if (nation_has_mechanic(w, nation, space_keys::orbital_bombardment))
            for (const auto& [id, u] : w.space_units)
            {
                if (u.owner != nation || u.state != space_unit_state::idle
                    || u.node.kind != orbital_node_kind::low_orbit || !space_unit_can_bombard(u)
                    || w.space_bombard_orders.count(id) != 0)
                    continue;
                entity_id best = null_entity;
                int       best_c = -1;
                for (const auto& [bid, b] : w.buildings) // order-free: max condition, ties lowest id
                {
                    const auto tit = w.tiles.find(b.tile);
                    if (tit == w.tiles.end() || tit->second.body != u.node.body)
                        continue;
                    space_bombard_order o;
                    o.kind   = space_bombard_target::building;
                    o.target = static_cast<uint32_t>(bid);
                    if (space_bombard_pick(w, nation, o) != bid)
                        continue;
                    const int c = b.condition_permille;
                    if (c > best_c || (c == best_c && bid < best))
                    {
                        best   = bid;
                        best_c = c;
                    }
                }
                if (best != null_entity)
                {
                    pick.unit   = id;
                    pick.target = best;
                    pick.from   = u.node;
                    return take(far_space_action::bombard);
                }
            }

        // b. FLEET: the war's node — own ground blockaded, a hostile's base body,
        // a hostile's home body — the first with no armed unit of its own there.
        std::vector<orbital_node> targets;
        {
            std::vector<entity_id> own_bodies = own_base_bodies(w, nation);
            own_bodies.insert(own_bodies.begin(), home);
            for (const entity_id b : own_bodies)
                if (space_blockaded(w, nation, b))
                    targets.push_back({b, orbital_node_kind::low_orbit});
            for (const entity_id h : hostiles)
                for (const entity_id b : own_base_bodies(w, h))
                    targets.push_back({b, orbital_node_kind::low_orbit});
            for (const entity_id h : hostiles)
            {
                const entity_id hb = space_home_body_of(w, h);
                if (hb != null_entity)
                    targets.push_back({hb, orbital_node_kind::low_orbit});
            }
        }
        const auto is_target = [&](orbital_node n) {
            return std::find(targets.begin(), targets.end(), n) != targets.end();
        };
        orbital_node goal{};
        bool have_goal = false;
        for (const orbital_node n : targets)
            if (space_armed_units_at(w, nation, n).empty())
            {
                goal      = n;
                have_goal = true;
                break;
            }
        if (have_goal)
            for (const auto& [id, u] : w.space_units)
            {
                if (u.owner != nation || u.state == space_unit_state::in_transit || u.state == space_unit_state::landed
                    || space_unit_firepower(u) <= 0.0f || is_target(u.node))
                    continue;
                if (!far_move_paid(w, u, goal))
                {
                    float c = 0.0f;
                    const far_space_block r = quote_far_refuel(w, sup, nation, u, c);
                    if (r == far_space_block::none && space_reserve_admits(w, nation, p, c, 0.0f))
                    {
                        pick.unit = id;
                        pick.from = u.node;
                        pick.cost = c;
                        return take(far_space_action::refuel);
                    }
                    note(r == far_space_block::none ? far_space_block::reserve : far_space_block::no_dv);
                    continue;
                }
                // The whole fleet only when every unit standing there is armed: a
                // fleet order moves every unit at the node, Landers included.
                bool all_armed = true;
                int  n_here    = 0;
                for (const auto& [oid, o] : w.space_units)
                    if (o.owner == nation && o.node == u.node && o.state != space_unit_state::in_transit)
                    {
                        ++n_here;
                        all_armed = all_armed && space_unit_firepower(o) > 0.0f && far_move_paid(w, o, goal);
                    }
                pick.unit  = id;
                pick.from  = u.node;
                pick.to    = goal;
                pick.fleet = all_armed && n_here > 1;
                pick.count = pick.fleet ? n_here : 1;
                return take(far_space_action::fleet_move);
            }

        // c. RAISE a warship while short of the war's count.
        const int want = std::min(std::max(0, p.far_space_warships_max),
                                  std::max(0, p.far_space_warships_per_hostile) * static_cast<int>(hostiles.size()));
        if (armed < want && space_unit_design_of(w, nation, space_hull::frigate) != nullptr)
        {
            float c = 0.0f, up = 0.0f;
            const far_space_block r = quote_far_raise(w, sup, nation, space_hull::frigate, home, c, up);
            if (r != far_space_block::none)
                note(r);
            else if (!space_reserve_admits(w, nation, p, c, up))
                note(far_space_block::reserve);
            else
            {
                pick.hull = static_cast<uint8_t>(space_hull::frigate);
                pick.cost = c;
                pick.to   = home_low;
                return take(far_space_action::raise_warship);
            }
        }
    }

    // ---- 3. THE BASE (BL-1927) -----------------------------------------------
    if (wants_base)
    {
        far_space_block why = far_space_block::nothing_wanted;
        if (choose_base_step(w, reg, nation, p, pick, why))
        {
            pick.block = far_space_block::none;
            return pick;
        }
        note(why);
    }
    pick.block = wall;
    return pick;
}

int run_nation_far_space_ai(world& w, const recipe_registry& reg, std::vector<far_space_pick>* out)
{
    if (w.nations.empty() || !research_age_open(w))
        return 0;
    const nation_ai_params& p = reg.nation_ai();
    const space_unit_params sup = far_space_params(reg);
    // The player's nation is never acted on, spectated or not (the grant's "Not
    // admitted"). Ascending id.
    int applied = 0;
    for (const entity_id n : sorted_nation_ids(w))
    {
        if (is_seated(w, n)) // BL-1899: any seat
            continue;
        far_space_pick pick = choose_far_space_action(w, reg, n, p);
        bool ok = false;
        switch (pick.action)
        {
            case far_space_action::none:
                break;
            case far_space_action::design:
            {
                const space_unit_result r = set_space_unit_design(w, n, static_cast<space_hull>(pick.hull), pick.design);
                pick.result = static_cast<uint8_t>(r);
                ok = r == space_unit_result::ok;
                break;
            }
            case far_space_action::bombard:
            {
                const space_unit_result r = order_space_bombard(w, n, pick.unit, space_bombard_target::building,
                                                                static_cast<uint32_t>(pick.target));
                pick.result = static_cast<uint8_t>(r);
                ok = r == space_unit_result::ok;
                break;
            }
            case far_space_action::fleet_move:
            {
                const space_unit_op op = pick.fleet ? order_space_fleet(w, sup, n, pick.from, pick.to)
                                                    : order_space_unit(w, sup, n, pick.unit, pick.to);
                pick.result = static_cast<uint8_t>(op.result);
                ok = op.result == space_unit_result::ok;
                break;
            }
            case far_space_action::raise_warship:
            {
                // BL-1828: the player's raise verb - the hull is under construction for
                // its build days before it joins.
                const space_unit_op op = order_space_raise_at_pad(w, sup, n, static_cast<space_hull>(pick.hull),
                                                                  pick.to.body);
                pick.result = static_cast<uint8_t>(op.result);
                ok = op.result == space_unit_result::ok;
                if (ok)
                {
                    pick.unit = op.unit;
                    pick.cost = op.credits;
                }
                break;
            }
            case far_space_action::refuel:
            {
                const space_unit_op op = refuel_space_unit(w, sup, reg.stations(), n, pick.unit);
                pick.result = static_cast<uint8_t>(op.result);
                ok = op.result == space_unit_result::ok;
                if (ok)
                    pick.cost = op.credits;
                break;
            }
            // BL-1927: the base step's three, through the command seam.
            case far_space_action::launch_lander:
            {
                space_command c;
                c.nation  = n;
                c.verb    = static_cast<uint8_t>(space_verb::launch_lander);
                c.subject = pick.pad;
                c.target  = static_cast<uint32_t>(pick.tile);
                const space_command_outcome o = apply_space_command(w, reg, c);
                pick.lander = o.base;
                pick.result = static_cast<uint8_t>(o.base);
                ok = o.result == space_command_result::applied;
                break;
            }
            case far_space_action::launch_rover:
            case far_space_action::launch_survey:
            {
                const bool rover = pick.action == far_space_action::launch_rover;
                space_command c;
                c.nation    = n;
                c.verb      = static_cast<uint8_t>(space_verb::launch);
                c.cls       = static_cast<uint8_t>(rover ? space_asset_class::rover : space_asset_class::satellite);
                c.role      = static_cast<uint8_t>(rover ? space_satellite_role::none : space_satellite_role::survey);
                c.node_body = pick.to.body;
                c.node_kind = static_cast<uint8_t>(pick.to.kind);
                c.from_body = rocket_pad_body(w, n, pick.pad);
                const space_command_outcome o = apply_space_command(w, reg, c);
                pick.launch = o.launch;
                pick.result = static_cast<uint8_t>(o.launch);
                ok = o.result == space_command_result::applied;
                break;
            }
        }
        if (pick.action != far_space_action::none)
        {
            if (ok)
                ++applied;
            else
                pick.block = far_space_block::refused;
        }
        if (out)
            out->push_back(pick);
    }
    return applied;
}

// ---------------------------------------------------------------------------
// BL-1927 — the pad settings. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

namespace {

/// What a unit of boost costs by method @p m at @p market's posted prices; +infinity when a
/// good it takes carries no price there.
float boost_method_cost(const recipe_registry& reg, const market_component& market, uint8_t m)
{
    const std::array<float, resource_count> basket = pad_intake_basket(reg.space_assets(), m);
    double cost = 0.0;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(basket[r] > 0.0f))
            continue;
        const float price = posted_price(market, r);
        if (!(price > 0.0f) || !std::isfinite(price))
            return std::numeric_limits<float>::infinity();
        cost += static_cast<double>(basket[r]) * price;
    }
    return cost > 0.0 ? static_cast<float>(cost) : std::numeric_limits<float>::infinity();
}

constexpr std::array<resource_type, 2> k_base_supplies{resource_type::water, resource_type::food_rations};

} // namespace

std::vector<pad_setting_pick> choose_pad_settings(const world& w, const recipe_registry& reg,
                                                  entity_id nation, const nation_ai_params& p)
{
    std::vector<pad_setting_pick> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.ended || !nation_has_mechanic(w, nation, space_keys::dispatch))
        return out;
    const std::vector<entity_id> pads = launch_pads_of(w, nation); // ascending
    const entity_id home  = space_home_body_of(w, nation);
    const float     band  = std::clamp(p.far_space_pad_switch_margin, 0.0f, 1.0f);
    const auto market_of = [&](entity_id pad) -> const market_component* {
        const auto mit = w.markets.find(space_market_on_body(w, w.buildings.at(pad).tile, rocket_pad_body(w, nation, pad)));
        return mit != w.markets.end() ? &mit->second : nullptr;
    };
    entity_id home_pad = null_entity;
    for (const entity_id pad : pads)
        if (home_pad == null_entity && rocket_pad_body(w, nation, pad) == home)
            home_pad = pad;

    for (const entity_id pad : pads)
    {
        const building_component& b = w.buildings.at(pad);
        const market_component*   m = market_of(pad);

        // ---- THE BOOST METHOD ----
        if (m != nullptr)
        {
            const uint8_t standing = pad_boost_method(w, nation, b);
            uint8_t best   = standing;
            float   best_c = std::numeric_limits<float>::infinity();
            for (uint8_t i = 0; i < k_boost_method_count; ++i) // ties keep the lower index
            {
                if (!boost_method_open(w, nation, i))
                    continue;
                const float c = boost_method_cost(reg, *m, i);
                if (c < best_c)
                {
                    best   = i;
                    best_c = c;
                }
            }
            const float was = boost_method_cost(reg, *m, standing);
            if (best != standing && best_c < was * (1.0f - band))
                out.push_back({nation, pad, false, best, was, best_c});
        }

        // ---- ARRIVALS ----
        bool  one_way = false;
        float boost_home = 0.0f, back = 0.0f;
        if (pad != home_pad)
        {
            const market_component* hm = home_pad != null_entity ? market_of(home_pad) : nullptr;
            if (m == nullptr || hm == nullptr)
                continue; // nothing to judge by while the home pad is stopped: the setting stands
            const float favour = b.one_way_arrivals ? band : 0.0f; // towards the standing setting
            const std::size_t rk = static_cast<std::size_t>(resource_type::rockets);
            const float there = posted_price(*m, rk), here = posted_price(*hm, rk);
            const rocket_stats rs = rocket_stats_of(w, nation, reg.rockets());
            const entity_id body  = rocket_pad_body(w, nation, pad);
            const float dv_out  = surface_dv(w, home, body);
            const float dv_back = surface_dv(w, body, home);
            if (there > 0.0f && there >= here * (1.0f - favour) && dv_out <= rs.range_dv)
            {
                one_way = !(dv_out + dv_back <= rs.range_dv);
                if (!one_way)
                {
                    // The whole trip's boost leaves the home pad: priced there.
                    boost_home = rocket_leg_boost(reg.rockets(), rs, dv_back, rs.payload)
                               * rocket_boost_price(w, reg, home_pad);
                    back    = rocket_return_load_profit(w, reg, nation, home_pad, pad);
                    one_way = back < boost_home * (1.0f + favour);
                }
            }
            // BL-1929, for a rival's own bases: never on a dropped human's nation, which gets no orders.
            if (!one_way && !holds_seat(w, nation) && dv_out <= rs.range_dv && !(dv_out + dv_back <= rs.range_dv))
            {
                const entity_id mid = space_market_on_body(w, b.tile, body);
                const std::array<float, resource_count> need = offworld_life_support_at(w, nation, mid);
                for (const resource_type g : k_base_supplies)
                    one_way = one_way || need[static_cast<std::size_t>(g)] > 0.0f;
            }
        }
        if (one_way != b.one_way_arrivals)
            out.push_back({nation, pad, true, static_cast<uint8_t>(one_way ? 1 : 0), boost_home, back});
    }
    return out;
}

int run_nation_pad_ai(world& w, const recipe_registry& reg, std::vector<pad_setting_pick>* out)
{
    if (w.nations.empty() || !research_age_open(w))
        return 0;
    int changed = 0;
    for (const entity_id n : sorted_nation_ids(w))
    {
        if (is_seated(w, n)) // any seat; a dropped human's nation is a rival's (BL-1880)
            continue;
        for (pad_setting_pick& k : choose_pad_settings(w, reg, n, reg.nation_ai()))
        {
            space_command c;
            c.nation  = n;
            c.verb    = static_cast<uint8_t>(k.arrivals ? space_verb::set_pad_arrivals : space_verb::set_boost_method);
            c.subject = k.pad;
            c.target  = k.value;
            k.result  = apply_space_command(w, reg, c).result;
            changed  += k.result == space_command_result::applied ? 1 : 0;
            if (out)
                out->push_back(k);
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// BL-1868 — a rival sets its own SHQs' intake. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

std::vector<shq_setting_pick> choose_shq_settings(const world& w, const recipe_registry& reg, entity_id nation)
{
    std::vector<shq_setting_pick> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.ended)
        return out;
    const std::vector<entity_id> mids = shq_markets_of(w, nation);
    if (mids.empty())
        return out;
    const shq_params& p = reg.military().shq;
    const std::array<float, resource_count> monthly = shq_monthly_army_draw(w, reg, nation);
    const entity_id cap_mid = shq_capital_site(w, nation);
    // The treasury's factor on the caps: a year of the army's goods at base prices.
    float month_cost = 0.0f;
    if (const auto cm = w.markets.find(shq_site_market(w, cap_mid)); cm != w.markets.end()) // NR-1445: a capital SHQ's market
        for (const resource_type rt : k_shq_goods)
            month_cost += monthly[static_cast<std::size_t>(rt)] * cm->second.base_price[static_cast<std::size_t>(rt)];
    const float mult  = std::max(1.0f, p.default_cap_mult);
    float factor = 1.0f;
    if (month_cost > 0.0f && std::isfinite(month_cost))
        factor = std::clamp(std::max(0.0f, nit->second.treasury) / (12.0f * month_cost), 1.0f / mult, 1.0f);
    const auto moved = [](float was, float now) {
        if ((was > 0.0f) != (now > 0.0f))
            return true;
        return std::fabs(now - was) > 0.05f * std::max(was, now);
    };
    const int n = static_cast<int>(mids.size());
    for (const entity_id mid : mids)
    {
        const shq_component* s = shq_of(w, mid, nation);
        if (s == nullptr)
            continue;
        std::array<float, resource_count> target{}, cap{};
        shq_default_settings(w, reg, nation, mid, n, mid == cap_mid, monthly, target, cap);
        for (const resource_type rt : k_shq_goods)
        {
            const std::size_t r = static_cast<std::size_t>(rt);
            const float t = std::min(target[r], k_shq_target_max);
            const float c = std::min(cap[r] * factor, k_shq_cap_max);
            if (!moved(s->target[r], t) && !moved(s->cap[r], c))
                continue;
            shq_setting_pick k;
            k.nation = nation;
            k.market = mid;
            k.good   = rt;
            k.target = t;
            k.cap    = c;
            out.push_back(k);
        }
    }
    return out;
}

int run_nation_shq_ai(world& w, const recipe_registry& reg, std::vector<shq_setting_pick>* out)
{
    if (w.nations.empty() || w.shqs.empty())
        return 0;
    int changed = 0;
    for (const entity_id n : sorted_nation_ids(w))
    {
        if (is_seated(w, n)) // any seat; a dropped human's nation is a rival's (BL-1880)
            continue;
        for (shq_setting_pick& k : choose_shq_settings(w, reg, n))
        {
            corp_command c;
            c.corp        = n;
            c.verb        = corp_verb::set_shq_intake;
            c.subject     = k.market;
            c.target      = k.good;
            c.quantity    = k.target;
            c.floor_price = k.cap;
            k.result = apply_corp_command(w, reg, c);
            changed += k.result == corp_command_result::applied ? 1 : 0;
            if (out)
                out->push_back(k);
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// BL-1929 — food and water for a rival's own bases. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

std::vector<base_supply_pick> choose_base_supply_orders(const world& w, const recipe_registry& reg,
                                                        entity_id nation, const nation_ai_params& p)
{
    std::vector<base_supply_pick> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || nit->second.ended)
        return out;

    // ---- What is wanted now, by receiving pad then good.
    struct wanted { entity_id from; float qty; };
    std::map<std::pair<entity_id, std::size_t>, wanted> want;
    if (!w.offworld_bases.empty() && nation_has_mechanic(w, nation, space_keys::dispatch))
    {
        const std::vector<entity_id> pads = launch_pads_of(w, nation); // ascending
        const entity_id    home = space_home_body_of(w, nation);
        const rocket_stats rs   = rocket_stats_of(w, nation, reg.rockets());
        std::vector<entity_id> home_pads; // ascending
        for (const entity_id pad : pads)
            if (rocket_pad_body(w, nation, pad) == home)
                home_pads.push_back(pad);
        std::set<entity_id> served; // two pads on one market: the first serves it
        for (const entity_id pad : pads)
        {
            const entity_id body = rocket_pad_body(w, nation, pad);
            if (home_pads.empty() || body == home)
                continue;
            const entity_id mid = space_market_on_body(w, w.buildings.at(pad).tile, body);
            const auto mit = w.markets.find(mid);
            if (mit == w.markets.end() || !served.insert(mid).second)
                continue;
            const std::array<float, resource_count> need = offworld_life_support_at(w, nation, mid);
            // What the shelf loses a month: every base's life support there, and what the
            // market's other buyers asked for (its households eat too).
            std::array<float, resource_count> drain = offworld_life_support_at(w, null_entity, mid);
            for (const resource_type g : k_base_supplies)
            {
                const std::size_t r = static_cast<std::size_t>(g);
                // Less what rockets took away from here: a launch bids for its cargo, and that
                // is a sale, not something the shelf must go on feeding.
                float asked = std::isfinite(mit->second.demand[r]) ? mit->second.demand[r] : 0.0f;
                for (const auto& [fid, f] : w.rocket_flights) // ascending id
                    if (f.phase == rocket_flight_phase::outbound)
                        for (const rocket_cargo& c : f.cargo)
                            if (c.src_market == mid && c.resource == g)
                                asked -= c.qty;
                drain[r] = need[r] > 0.0f ? drain[r] + std::max(0.0f, asked) : 0.0f;
            }
            const orbital_path_result path = orbital_path(w, orbital_graph_params{}, {home, orbital_node_kind::surface},
                                                          {body, orbital_node_kind::surface});
            if (!path.ok || !std::isfinite(path.days))
                continue;
            const float flight = static_cast<float>(std::ceil(std::max(0.0, path.days) / k_econ_tick_days));
            // The shelf that feeds @p drain a month for @p months, after what rots on it, and what
            // is eaten while a rocket flies. Cargo aboard does not rot, so the flight adds no rot.
            const auto stock_for = [&](std::size_t r, float months) {
                const double keep = 1.0 - std::clamp(static_cast<double>(reg.shelf_spoilage()[r]), 0.0, 0.5);
                double s = 0.0;
                for (int m = 0; m < static_cast<int>(months); ++m)
                    s = s / keep + drain[r];
                return static_cast<float>(s + static_cast<double>(flight) * drain[r]);
            };
            const float low    = static_cast<float>(std::max(0, p.far_space_base_low_months));
            const float fill   = std::max(low, static_cast<float>(p.far_space_base_fill_months));
            // What each short good must find on home's shelf before a rocket is spent on it: the
            // months between the two dials, or a whole rocket of it. 0 = not short.
            std::array<float, k_base_supplies.size()> batch{};
            float weight = 0.0f, month = 0.0f;
            std::array<float, k_base_supplies.size()> lack{};
            for (std::size_t i = 0; i < k_base_supplies.size(); ++i)
            {
                const std::size_t r = static_cast<std::size_t>(k_base_supplies[i]);
                const float held = mit->second.inventory[r] + trade_pending(w, mid, r); // flying, or landed and unsold
                lack[i]  = std::max(0.0f, stock_for(r, fill) - held);
                if (held < stock_for(r, low))
                    batch[i] = std::min({lack[i], std::max(drain[r], stock_for(r, fill) - stock_for(r, low)),
                                         rs.payload / std::max(1.0e-6f, rocket_cargo_weight(r, 1.0f))});
                weight  += rocket_cargo_weight(r, lack[i]);
                month   += rocket_cargo_weight(r, need[r]); // its own base's: never a rocket for another's
            }
            if (!(weight > 0.0f) || !(rs.payload > 0.0f) || !std::isfinite(weight))
                continue;

            // The home pad: the first that can load a batch of a short good, one with a rocket and
            // the boost ready before one without. None can: no order, so no near-empty rocket.
            entity_id from = null_entity;
            bool      from_ready = false;
            for (const entity_id hp : home_pads) // ascending
            {
                const building_component& hb = w.buildings.at(hp);
                const auto hit = w.markets.find(space_market_on_body(w, hb.tile, home));
                if (hit == w.markets.end())
                    continue;
                bool stocked = false;
                for (std::size_t i = 0; i < k_base_supplies.size(); ++i)
                {
                    const std::size_t r = static_cast<std::size_t>(k_base_supplies[i]);
                    const float price   = posted_price(hit->second, r);
                    stocked = stocked || (batch[i] > 0.0f && hit->second.inventory[r] >= batch[i] && price > 0.0f
                                          && std::isfinite(price)
                                          && shelf_admits(hit->second, r, reg.price_band().reservation_mult, true));
                }
                const bool ready = rocket_pad_has_rocket(w, hp)
                                && hb.boost >= rocket_leg_boost(reg.rockets(), rs, path.dv, std::min(weight, rs.payload));
                if (stocked && (from == null_entity || (ready && !from_ready)))
                {
                    from       = hp;
                    from_ready = ready;
                }
            }
            if (from == null_entity)
                continue;
            const float lift  = rs.payload * std::max(1.0f, std::ceil(month / rs.payload));
            const float share = std::min(1.0f, lift / weight);
            for (std::size_t i = 0; i < k_base_supplies.size(); ++i)
                if (lack[i] * share > 0.0f)
                    want[{pad, static_cast<std::size_t>(k_base_supplies[i])}] = {from, lack[i] * share};
        }
    }

    // ---- Against what stands: clear, change, then add.
    for (const auto& [id, o] : w.rocket_orders) // ascending id
    {
        if (o.nation != nation
            || std::find(k_base_supplies.begin(), k_base_supplies.end(), o.resource) == k_base_supplies.end())
            continue;
        const auto it = want.find({o.to_pad, static_cast<std::size_t>(o.resource)});
        const bool keep = it != want.end() && o.from_pad == it->second.from;
        if (!keep)
            out.push_back({nation, o.from_pad, o.to_pad, o.resource, 0.0f, id});
        else
        {
            if (it->second.qty != o.qty)
                out.push_back({nation, o.from_pad, o.to_pad, o.resource, it->second.qty, id});
            want.erase(it);
        }
    }
    for (const auto& [key, v] : want)
        out.push_back({nation, v.from, key.first, static_cast<resource_type>(key.second), v.qty, 0});
    return out;
}

int run_nation_base_supply_ai(world& w, const recipe_registry& reg, std::vector<base_supply_pick>* out)
{
    if (w.nations.empty() || !research_age_open(w) || (w.offworld_bases.empty() && w.rocket_orders.empty()))
        return 0;
    int changed = 0;
    for (const entity_id n : sorted_nation_ids(w))
    {
        if (holds_seat(w, n)) // a dropped human's orders stand as they were left
            continue;
        for (base_supply_pick& k : choose_base_supply_orders(w, reg, n, reg.nation_ai()))
        {
            space_command c;
            c.nation = n;
            if (k.qty > 0.0f)
            {
                c.verb    = static_cast<uint8_t>(space_verb::set_rocket_order);
                c.subject = k.from;
                c.target  = static_cast<uint32_t>(k.to);
                c.slot    = static_cast<int32_t>(k.resource);
                c.amount  = k.qty;
            }
            else
            {
                c.verb   = static_cast<uint8_t>(space_verb::clear_rocket_order);
                c.target = k.order;
            }
            k.result = apply_space_command(w, reg, c).result;
            changed += k.result == space_command_result::applied ? 1 : 0;
            if (out)
                out->push_back(k);
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// BL-1335 — the tax tier scorer. Contract in nation_ai.hpp.
// ---------------------------------------------------------------------------

int choose_tax_tier(int tier, float discontent, bool budget_short, const tax_params& p,
                    int cadence_k)
{
    const int   t     = tax_tier_valid(tier) ? tier : k_default_tax_tier;
    const float k     = static_cast<float>(std::max(1, cadence_k));
    const float limit = p.bite_threshold - p.ai_headroom;
    const auto  proj  = [&](int at) {
        return discontent + p.pressure[tax_tier_index(at)] * k;
    };

    if (proj(t) > limit && t > k_tax_tier_min)
        return t - 1;
    if (budget_short)
        return (t < k_tax_tier_max && proj(t + 1) <= limit) ? t + 1 : t;
    if (t > k_default_tax_tier)
        return t - 1;
    if (t < k_default_tax_tier && proj(t + 1) <= limit)
        return t + 1;
    return t;
}

bool nation_budget_short(const economy_report& report, entity_id nation)
{
    for (const nation_budget_result& r : report.national_budget.nations)
    {
        if (r.nation != nation)
            continue;
        for (const budget_line_result& l : r.lines)
            if (l.rationed && l.demand > 0.0f)
                return true;
    }
    for (const research_accrual& a : report.research)
        if (a.nation == nation && a.line_share > 0.0f && a.line_spend >= a.line_share
            && a.owed_milli > 0)
            return true;
    return false;
}

int run_nation_tax_ai(world& w, const recipe_registry& reg, const economy_report& report,
                      int econ_tick, bool spectating, std::vector<tax_ai_pick>* out)
{
    const std::vector<entity_id> ids = sorted_nation_ids(w);
    const int k = std::max(1, reg.nation_ai().cadence_k);
    // The player's nation is never scored in a seated session; under spectate
    // nobody is seated (AI_OPPONENT.md § 10i) and it is scored like any nation.
    int moved = 0;
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        const entity_id n = ids[index];
        if ((!spectating && is_seated(w, n)) || w.nations.at(n).ended) // BL-1899: any seat // BL-1562: an ended nation sets no rate
            continue;
        if ((econ_tick % k) != (static_cast<int>(index) % k)) // nation_is_due's stagger
            continue;
        const nation_component& nc = w.nations.at(n);
        tax_ai_pick pick;
        pick.nation     = n;
        pick.tier_from  = nc.tax_tier;
        pick.discontent = nc.discontent;
        pick.short_     = nation_budget_short(report, n);
        pick.tier_to    = choose_tax_tier(nc.tax_tier, nc.discontent, pick.short_, reg.tax(), k);
        if (pick.tier_to != pick.tier_from && set_nation_tax_tier(w, n, pick.tier_to))
            ++moved;
        if (out)
            out->push_back(pick);
    }
    return moved;
}

// BL-1552 (MILITARY.md § Force sizing): who borders whom, for the one neighbour read.
std::map<entity_id, std::set<entity_id>> nation_land_borders(const world& w)
{
    std::map<entity_id, std::set<entity_id>> out;
    const raster_map raster = build_raster(w);
    for (const auto& [nation, row] : build_borders(w, raster))
        for (const auto& [other, edges] : row)
            out[nation].insert(other);
    return out;
}
