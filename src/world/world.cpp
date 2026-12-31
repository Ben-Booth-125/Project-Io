#include "world.hpp"

#include "solar_storm.hpp" // BL-1605: the activity-fog twin darkens a struck satellite
#include "survey_system.hpp" // BL-1882: survey_region_count, the per-seat fog default

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

entity_id world::create_entity()
{
    return m_next_id++;
}

// ---------------------------------------------------------------------------
// Tick-boundary state hash (BL-204) — FNV-1a over a canonicalised tick snapshot
// ---------------------------------------------------------------------------
namespace {

constexpr uint64_t fnv_offset_basis = 14695981039346656037ull;
constexpr uint64_t fnv_prime        = 1099511628211ull;

void fnv1a_bytes(uint64_t& h, const void* data, std::size_t n)
{
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < n; ++i)
    {
        h ^= p[i];
        h *= fnv_prime;
    }
}

void fnv1a_i32(uint64_t& h, int32_t v) { fnv1a_bytes(h, &v, sizeof v); }
void fnv1a_u32(uint64_t& h, uint32_t v) { fnv1a_bytes(h, &v, sizeof v); }
void fnv1a_f32(uint64_t& h, float v) { fnv1a_bytes(h, &v, sizeof v); }

} // namespace

uint64_t world::state_hash(int tick) const
{
    uint64_t h = fnv_offset_basis;
    fnv1a_i32(h, tick);

    // THE SEAT IS FOLDED (BL-1082, ruled by Ben 2026-09-24): `player_entity`
    // once, at the head. A pick IS a different campaign, so two picks on one
    // world must hash apart. BL-1407: the corporation block that used to sit
    // here (each corporation's balance, seat flag, refund and trade books) is
    // DELETED with the type; the seat is a nation, and the nation's books are
    // folded below (sparse, so a nation that never traded or refunded hashes as
    // before).
    fnv1a_u32(h, player_entity);
    // BL-1899: the seats past the first, sparse - a one-seat or seatless world
    // folds nothing here and hashes exactly as before the seat set.
    if (!extra_seats.empty())
    {
        fnv1a_u32(h, 0x5EA75u);
        fnv1a_u32(h, static_cast<uint32_t>(extra_seats.size()));
        for (const entity_id s : extra_seats)
            fnv1a_u32(h, s);
    }
    // BL-1882: each seat past the first's own fog mirror and glimpses, sparse - an
    // entry holding neither folds nothing, and a one-seat world holds no entry, so
    // it hashes exactly as before. Ascending seat, then ascending body.
    for (const auto& [seat, v] : seat_views)
    {
        if ((v.survey.empty() && v.glimpse_tick.empty())
            || std::find(extra_seats.begin(), extra_seats.end(), seat) == extra_seats.end()) // as saved
            continue;
        fnv1a_u32(h, 0x5EA7Fu);
        fnv1a_u32(h, seat);
        fnv1a_u32(h, static_cast<uint32_t>(v.survey.size()));
        for (const auto& [body, s] : v.survey)
        {
            fnv1a_u32(h, body);
            fnv1a_u32(h, static_cast<uint32_t>(s.phase));
            fnv1a_i32(h, s.regions_total);
            fnv1a_i32(h, s.regions_done);
            fnv1a_i32(h, s.ticks_remaining);
        }
        fnv1a_u32(h, static_cast<uint32_t>(v.glimpse_tick.size()));
        for (const auto& [body, t] : v.glimpse_tick)
        {
            fnv1a_u32(h, body);
            fnv1a_i32(h, t);
        }
    }
    // BL-1880: the seats held by the rival layer, sparse - a session with no
    // drop folds nothing here and hashes exactly as before.
    if (!rival_held_seats.empty())
    {
        fnv1a_u32(h, 0x41E1Du);
        fnv1a_u32(h, static_cast<uint32_t>(rival_held_seats.size()));
        for (const entity_id s : rival_held_seats)
            fnv1a_u32(h, s);
    }
    // NR-1412: the human queues kept for the held seats, sparse as above. An
    // empty kept queue folds nothing, so a missing entry and an empty one (a v115
    // stream's held seat) hash alike - as the save writes them alike.
    for (const auto& [nation, q] : rival_held_research) // std::map: ordered
        if (!q.queue.empty() || !q.es_queue.empty())
        {
            fnv1a_u32(h, 0x41E1Eu);
            fnv1a_u32(h, nation);
            fnv1a_u32(h, static_cast<uint32_t>(q.queue.size()));
            for (const std::uint16_t n : q.queue)
                fnv1a_u32(h, n);
            fnv1a_u32(h, static_cast<uint32_t>(q.es_queue.size()));
            for (const std::uint16_t n : q.es_queue)
                fnv1a_u32(h, n);
        }
    // Construction days (Ben, 2026-10-24): the one cursor, sparse (0 at every
    // quarter's close, which is where every step-driven hash is taken).
    if (construction_quarter_day != 0)
    {
        fnv1a_u32(h, 0xC0DA7u);
        fnv1a_i32(h, construction_quarter_day);
    }
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : nations)
            if (nc.trade_reserve != 0.0f || nc.trade_points != 0.0f || nc.refund_unbooked != 0.0f)
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const nation_component& nc = nations.at(id);
            fnv1a_u32(h, 0x7AADEu);
            fnv1a_u32(h, id);
            fnv1a_f32(h, nc.trade_reserve);
            fnv1a_f32(h, nc.trade_points);
            fnv1a_f32(h, nc.refund_unbooked);
            fnv1a_f32(h, nc.refund_opening);
        }
    }
    // BL-1539: what the nation step debited that no return has booked yet. An absent
    // row hashes nothing, so a world that never pays either keeps its hash.
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : nations)
        {
            bool booked = nc.research_unbooked != 0.0 || nc.upkeep_unbooked != 0.0;
            for (const quarterly_return& q : nc.returns)
                booked = booked || q.research != 0.0f;
            if (booked)
                ids.push_back(nid);
        }
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const nation_component& nc = nations.at(id);
            fnv1a_u32(h, 0xB00C5u);
            fnv1a_u32(h, id);
            fnv1a_bytes(h, &nc.research_unbooked, sizeof nc.research_unbooked);
            fnv1a_bytes(h, &nc.upkeep_unbooked, sizeof nc.upkeep_unbooked);
            // The rest of a return stays unhashed: that gap is older than this field.
            fnv1a_u32(h, static_cast<uint32_t>(nc.returns.size()));
            for (const quarterly_return& q : nc.returns)
                fnv1a_f32(h, q.research);
        }
    }
    // BL-1802: the space part of the unbooked upkeep - folded only where non-zero, so a
    // world whose nations paid no space charge since their last return keeps its hash.
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : nations)
            if (nc.space_unbooked != 0.0)
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const nation_component& nc = nations.at(id);
            fnv1a_u32(h, 0x5BACEu);
            fnv1a_u32(h, id);
            fnv1a_bytes(h, &nc.space_unbooked, sizeof nc.space_unbooked);
        }
    }

    // Buildings: every field the AI / economy tick may mutate.
    {
        std::vector<entity_id> ids;
        ids.reserve(buildings.size());
        for (const auto& kv : buildings) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const building_component& b = buildings.at(id);
            fnv1a_u32(h, id);
            fnv1a_f32(h, b.workforce_assigned);
            fnv1a_i32(h, b.workforce_target);
            // workforce_auto is a dial the tick reads and the seam writes
            // (set_workforce clears it, set_workforce_auto sets it), so a
            // divergence in it is a real divergence — it was missing here
            // until BL-293 gave the flag a command verb.
            fnv1a_i32(h, b.workforce_auto ? 1 : 0);
            fnv1a_u32(h, b.recipe);
            fnv1a_i32(h, b.decommissioned ? 1 : 0);
            fnv1a_i32(h, b.ticks_remaining);
            fnv1a_f32(h, b.construction_progress);
            // BL-641's supply factor is real state the building-upkeep pass
            // writes, so a divergence in it is a real divergence and it has to
            // be folded. It is folded SPARSELY — only when the building is not
            // fully supplied — and that is a deliberate, complete choice rather
            // than a partial one:
            //
            //   * COMPLETE as a detector. Two worlds that differ in any
            //     building's factor differ here: at least one side is
            //     non-neutral, and the non-neutral side folds (id, value) while
            //     the other folds nothing. Neutral state contributes nothing,
            //     exactly as a pool that was never created contributes nothing
            //     to the `corp_market_pools` walk below.
            //   * WHY IT MATTERS. At the shipped rates every building is
            //     neutral, so a world in which this mechanism has never fired
            //     hashes exactly as it did before the field existed. That is
            //     BL-641's R4 — the shape lands inert and turning the sink on is
            //     a data change — and it is what lets the pinned world-hash
            //     goldens (spectator_determinism) stand unmoved.
            if (b.supply_factor_permille != 1000)
            {
                fnv1a_u32(h, id);
                fnv1a_i32(h, b.supply_factor_permille);
            }
            // BL-1206: what the site has been charged — the seat's refund. Folded
            // sparsely on the supply factor's argument: a building never built
            // under construction holds 0 and contributes nothing.
            if (b.construction_paid != 0.0f)
            {
                fnv1a_u32(h, id);
                fnv1a_f32(h, b.construction_paid);
            }
            // An upgrade's site (Ben, 2026-12-17), sparse on the same argument.
            if (upgrade_site_fields_set(b))
            {
                fnv1a_u32(h, id);
                fnv1a_u32(h, b.replaces);
                fnv1a_i32(h, b.bill_permille);
            }
            // BL-1637: a pad's banked boost, sparse on the same argument (0 on every
            // building that is not a drawing pad).
            if (b.boost != 0.0f)
            {
                fnv1a_u32(h, 0xB0057u);
                fnv1a_u32(h, id);
                fnv1a_f32(h, b.boost);
            }
            // BL-1296: a state building the treasury could not pay for —
            // sparse, so a world with no idled state building hashes as before.
            if (b.state_idle)
            {
                fnv1a_u32(h, 0x57A7E1u);
                fnv1a_u32(h, id);
            }
            // Construction is measured in days (Ben, 2026-10-24): the site's days
            // and this quarter's rate, its sub-day progress, a pending completion
            // day and a prorated output share — sparse, on the supply factor's
            // argument, so a building holding none of them contributes nothing.
            // Folded as READ (`canonical_construction_days`), the shape the save writes.
            if (const construction_day_state cd = canonical_construction_days(b); cd.any())
            {
                fnv1a_u32(h, 0xDA75u);
                fnv1a_u32(h, id);
                fnv1a_i32(h, cd.days);
                fnv1a_i32(h, cd.rate);
                fnv1a_i32(h, cd.paid);
                fnv1a_i32(h, cd.milli);
                fnv1a_i32(h, cd.completion_day);
                fnv1a_i32(h, cd.share);
                fnv1a_i32(h, cd.arrears); // Ben, 2026-10-25: materials owed
                fnv1a_f32(h, cd.credit);  // Ben, 2026-10-25: credits paid at placement
            }
        }
    }

    // BL-1296: state industry ownership — which nation owns which buildings
    // outright, in stored order (the order the funding gate spends in). Folded
    // only for a nation that holds any, ascending nation id, so a world with no
    // state industry hashes exactly as it did before the field existed.
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : nations)
            if (!nc.state_assets.empty())
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        for (const entity_id nid : ids)
        {
            const std::vector<entity_id>& sa = nations.at(nid).state_assets;
            fnv1a_u32(h, 0x57A7E2u);
            fnv1a_u32(h, nid);
            fnv1a_u32(h, static_cast<uint32_t>(sa.size()));
            for (const entity_id bid : sa)
                fnv1a_u32(h, bid);
        }
    }

    // Markets: the resolved price array is the clearing tick's output.
    {
        std::vector<entity_id> ids;
        ids.reserve(markets.size());
        for (const auto& kv : markets) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const market_component& m = markets.at(id);
            fnv1a_u32(h, id);
            for (const float p : m.price) fnv1a_f32(h, p);
            // BL-1196 household channel: the growth gate branches on fill / bid
            // (population_met_ratio) before the next clear rewrites them, and
            // both are saved, so a divergence in either is a real divergence.
            for (const float b : m.household_bid) fnv1a_f32(h, b);
            for (const float f : m.household_fill) fnv1a_f32(h, f);
            // BL-1203: dispatch branches on both (the hauler's room), and both
            // are saved.
            for (const float x : m.household_weight) fnv1a_f32(h, x);
            for (const float x : m.hauler_want) fnv1a_f32(h, x);
            // BL-1227: the unposted bid the scorer's veto reads, and its tick.
            for (const float x : m.unposted_bid) fnv1a_f32(h, x);
            for (const int32_t t : m.unposted_bid_tick) fnv1a_u32(h, static_cast<uint32_t>(t));
            // BL-1217 G1b R2: the background's draw at the last clear — the
            // supply clause branches on it (input_reach.cpp) and it is saved.
            // Folded SPARSELY (good index, value; non-zero slots only), behind
            // a tag so it cannot alias a neighbouring run.
            for (std::size_t r = 0; r < m.background_fill.size(); ++r)
                if (m.background_fill[r] != 0.0f)
                {
                    fnv1a_u32(h, 0xB6F11u);
                    fnv1a_u32(h, static_cast<uint32_t>(r));
                    fnv1a_f32(h, m.background_fill[r]);
                }
        }
    }

    // BL-1125: the fold map routes every tick (market_for_tile) — std::map, ascending.
    for (const auto& [fid, fm] : folded_markets)
    {
        fnv1a_u32(h, fid);
        fnv1a_u32(h, fm.centre_tile);
        fnv1a_u32(h, fm.into);
    }

    // BL-1841: `carve_pricing` is NOT folded, on the partition's footing (world.hpp,
    // NR-401): state_hash folds what a TICK may mutate, and the carve pricing is
    // generation output no tick moves. What it prices lands in the markets, which
    // are folded; its round trip is checked field for field (market_found_harness R4).

    // BL-1255: the rail track field — std::map, ascending tile — and the stations
    // a convoy rides. Folded only when the world carries track, so a world with
    // no rail hashes exactly as it did before the field existed.
    if (!rail_track.empty())
    {
        fnv1a_u32(h, 0x7A11u);
        for (const auto& [tile, owner] : rail_track)
        {
            fnv1a_u32(h, tile);
            fnv1a_u32(h, owner);
        }
        for (const convoy_component& cv : convoys)
            if (cv.station_a != null_entity || cv.station_b != null_entity)
            {
                fnv1a_u32(h, cv.id);
                fnv1a_u32(h, cv.station_a);
                fnv1a_u32(h, cv.station_b);
            }
        for (const entity_id o : rail_idle)
            fnv1a_u32(h, o);
    }

    // BL-1505: where the cargo of a nation at war stands. Sparse: no war, no marker.
    for (const convoy_component& cv : convoys)
        if (cv.lane_head != null_entity)
        {
            fnv1a_u32(h, 0x4C484544u); // "LHED"
            fnv1a_u32(h, cv.id);
            fnv1a_u32(h, cv.lane_head);
        }

    // BL-1309: the Logistic Point share rules a nation has SET — sparse and
    // sorted, so a world where every nation shares mechanically hashes as before.
    {
        std::vector<entity_id> ruled;
        for (const auto& [nid, nc] : nations)
            if (nc.lp_shares.set)
                ruled.push_back(nid);
        std::sort(ruled.begin(), ruled.end());
        for (const entity_id nid : ruled)
        {
            fnv1a_u32(h, 0x1F09u);
            fnv1a_u32(h, nid);
            for (const float f : nations.at(nid).lp_shares.share)
                fnv1a_f32(h, f);
        }
    }

    // BL-1335: taxes and Discontent — sparse and sorted, only the nations whose
    // (tier, Discontent) differs from the opening default, so a world where no
    // tier has moved and no Discontent has built hashes exactly as before.
    {
        std::vector<entity_id> moved;
        for (const auto& [nid, nc] : nations)
            if (nc.tax_tier != k_default_tax_tier || nc.discontent != 0.0f)
                moved.push_back(nid);
        std::sort(moved.begin(), moved.end());
        for (const entity_id nid : moved)
        {
            fnv1a_u32(h, 0x7A8Eu);
            fnv1a_u32(h, nid);
            fnv1a_u32(h, static_cast<uint32_t>(nations.at(nid).tax_tier));
            fnv1a_f32(h, nations.at(nid).discontent);
        }
    }

    // BL-1868 (MARKETS.md § The one held stock): the SHQ stockpiles, a saved stock every
    // tick moves - ascending site id (std::map), only the nonzero goods, so a world with
    // no SHQ hashes exactly as before.
    for (const auto& [mid, s] : shqs)
    {
        fnv1a_u32(h, 0x5A01u);
        fnv1a_u32(h, mid);
        fnv1a_u32(h, s.nation);
        fnv1a_u32(h, s.settled ? 1u : 0u);
        for (std::size_t r = 0; r < resource_count; ++r)
            if (s.stock[r] != 0.0f || s.target[r] != 0.0f || s.cap[r] != 0.0f)
            {
                fnv1a_u32(h, static_cast<uint32_t>(r));
                fnv1a_f32(h, s.stock[r]);
                fnv1a_f32(h, s.target[r]);
                fnv1a_f32(h, s.cap[r]);
            }
        for (std::size_t r = 0; r < resource_count; ++r) // only a limit set: none hashes as before
            if (s.limit[r] >= 0.0f)
            {
                fnv1a_u32(h, 0x5A02u);
                fnv1a_u32(h, static_cast<uint32_t>(r));
                fnv1a_f32(h, s.limit[r]);
            }
    }
    for (const auto& [nid, units] : shq_supply_units)
    {
        fnv1a_u32(h, 0x5A03u);
        fnv1a_u32(h, nid);
        fnv1a_u32(h, units);
    }

    // BL-1885 (qualification ladder): each nation's qualification score, a saved
    // stock the economy step moves — sparse and sorted, only the seeded scores, so
    // a world no economy step has touched hashes exactly as before.
    {
        std::vector<entity_id> seeded;
        for (const auto& [nid, nc] : nations)
            if (nc.qualification_score != k_qualification_score_unseeded)
                seeded.push_back(nid);
        std::sort(seeded.begin(), seeded.end());
        for (const entity_id nid : seeded)
        {
            fnv1a_u32(h, 0x9A11u);
            fnv1a_u32(h, nid);
            fnv1a_f32(h, nations.at(nid).qualification_score);
            fnv1a_f32(h, nations.at(nid).qualification_base);
        }
    }

    // BL-1404: the majors, a saved fact — sparse and sorted, folded only when
    // any nation is one, so a world with no major hashes exactly as before.
    {
        std::vector<entity_id> majors;
        for (const auto& [nid, nc] : nations)
            if (nc.is_major)
                majors.push_back(nid);
        std::sort(majors.begin(), majors.end());
        if (!majors.empty())
        {
            fnv1a_u32(h, 0x3A70u);
            fnv1a_u32(h, static_cast<uint32_t>(majors.size()));
            for (const entity_id nid : majors)
                fnv1a_u32(h, nid);
        }
    }

    // BL-1265: corporations hold no pools — every good is on a market's shelf,
    // folded with the markets above.

    // Tiles: resource_remaining is drawn down by extraction every tick.
    {
        std::vector<entity_id> ids;
        ids.reserve(tiles.size());
        for (const auto& kv : tiles) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const tile_component& t = tiles.at(id);
            fnv1a_u32(h, id);
            for (const float q : t.resource_remaining) fnv1a_f32(h, q);
        }
    }

    // Units: hiring and combat move every field here.
    {
        std::vector<entity_id> ids;
        ids.reserve(units.size());
        for (const auto& kv : units) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const unit_component& u = units.at(id);
            fnv1a_u32(h, id);
            fnv1a_u32(h, u.position);
            fnv1a_u32(h, u.owner);
            fnv1a_i32(h, u.count);
            fnv1a_u32(h, u.type);
            // BL-459 dropped the stored `strength` (a duplicate of `count`, so
            // it fed this hash the same bytes twice). BL-454's supply factor and
            // muster base replace it — both are real state the upkeep pass
            // writes, so BOTH must be hashed. THIS MOVES EVERY WORLD-HASH
            // GOLDEN in a world that holds any unit, and it moves them
            // structurally (new state), not behaviourally.
            fnv1a_i32(h, u.supply_factor_permille);
            fnv1a_u32(h, u.muster_base);
            // BL-470: the march order. `position` above already moves every
            // tick a marching unit steps, but the ORDER ITSELF (dest, the
            // remaining path, how far along it, the banked fractional
            // progress) is real state a replay must reproduce exactly — the
            // whole point of the determinism guard below is to prove two
            // independent runs agree on this, not just on where the unit
            // ends up.
            fnv1a_u32(h, u.order.dest);
            fnv1a_u32(h, static_cast<uint32_t>(u.order.path.size()));
            for (const entity_id t : u.order.path) fnv1a_u32(h, t);
            fnv1a_u32(h, static_cast<uint32_t>(u.order.next_index));
            fnv1a_f32(h, u.order.progress);
            if (u.order.retreat) // off its default only: a world with no retreat hashes as it did
                fnv1a_u32(h, 0x52455452u);
            if (u.order.leaving != null_entity) // the break-off's bar, off its default only
            {
                fnv1a_u32(h, 0x4C454156u);
                fnv1a_u32(h, u.order.leaving);
            }
            // BL-1421: the fight's state, folded ONLY OFF ITS DEFAULTS — the
            // battles precedent below. A unit raised to its count, at full
            // readiness and morale, hashes exactly as it did before this item,
            // so a world that never fights keeps every pinned hash. Off-default,
            // all three are folded behind a marker so (est, 1000, 1000) and a
            // shifted triple cannot collide.
            const bool est_default = (u.establishment == 0 || u.establishment == u.count);
            if (!est_default || u.readiness_permille != 1000 || u.morale_permille != 1000)
            {
                fnv1a_u32(h, 0xC0B7A71Eu);
                fnv1a_i32(h, u.establishment);
                fnv1a_i32(h, u.readiness_permille);
                fnv1a_i32(h, u.morale_permille);
            }
            // BL-1453: the battle carry and the day the unit took its tile, folded only
            // off their defaults behind their own marker, so a world nobody moves keeps
            // every hash.
            if (u.battle_ready_carry != 0 || u.battle_hp_carry != 0 || u.tile_since_day != -1)
            {
                fnv1a_u32(h, 0xCA77B00Eu);
                fnv1a_i32(h, u.battle_ready_carry);
                fnv1a_i32(h, u.battle_hp_carry);
                fnv1a_i32(h, u.tile_since_day); // the day it took its tile (haste)
            }
            // Refit to a newer type (Ben, 2026-10-27): folded only while the unit
            // refits, behind its own marker, so a world nobody refits keeps every hash.
            if (unit_refitting(u))
            {
                fnv1a_u32(h, 0x52454649u); // "REFI"
                fnv1a_u32(h, u.refit_type);
                fnv1a_i32(h, u.refit_days);
            }
            // BL-1427 (fronts): the unit's front assignment, folded only while it
            // has one, behind its own marker, so a world nobody assigns keeps every hash.
            if (u.front != null_entity)
            {
                fnv1a_u32(h, 0x46524E54u); // "FRNT"
                fnv1a_u32(h, u.front);
            }
            // BL-1504 (defend province): the order and its post, folded only while it
            // has one, behind its own marker.
            if (u.defend_province != 0xFFFFFFFFu)
            {
                fnv1a_u32(h, 0x44464E44u); // "DFND"
                fnv1a_u32(h, u.defend_province);
                fnv1a_u32(h, u.defend_post);
            }
            // BL-1452 (carried supplies): the three stocks and the starvation carry,
            // folded only off full, behind their own marker, so a world whose units
            // stay full keeps every hash.
            if (!unit_supplies_full(u))
            {
                fnv1a_u32(h, 0x53555050u); // "SUPP"
                fnv1a_i32(h, u.food_permille);
                fnv1a_i32(h, u.ammo_permille);
                fnv1a_i32(h, u.equipment_permille);
                fnv1a_i32(h, u.starvation_carry);
                fnv1a_i32(h, u.food_remainder);
                fnv1a_i32(h, u.ammo_remainder);
                fnv1a_i32(h, u.equipment_remainder);
                fnv1a_i32(h, u.lp_share_permille);
            }
            // BL-1678 (stocks are bought): the fuel stock and the four bought shares, folded
            // only off their defaults, behind their own marker, so a world whose stocks sit at
            // them keeps every hash.
            if (!unit_stocks_bought_default(u))
            {
                fnv1a_u32(h, 0x46554C42u); // "FULB"
                fnv1a_i32(h, u.fuel_permille);
                fnv1a_i32(h, u.fuel_remainder);
                fnv1a_i32(h, u.food_bought_permille);
                fnv1a_i32(h, u.ammo_bought_permille);
                fnv1a_i32(h, u.equipment_bought_permille);
                fnv1a_i32(h, u.fuel_bought_permille);
                fnv1a_i32(h, u.food_owed);
                fnv1a_i32(h, u.ammo_owed);
                fnv1a_i32(h, u.equipment_owed);
                fnv1a_i32(h, u.fuel_owed);
            }
            // BL-1434 (unit designs): the recorded design and a refit's target design,
            // each folded only when not base kit, behind its own marker, so a world of
            // base-kit units keeps every hash.
            if (!u.kit.is_base())
            {
                fnv1a_u32(h, 0x4B495444u); // "KITD"
                for (const uint8_t v : u.kit.fit) fnv1a_u32(h, v);
            }
            if (!u.refit_kit.is_base())
            {
                fnv1a_u32(h, 0x524B4954u); // "RKIT"
                for (const uint8_t v : u.refit_kit.fit) fnv1a_u32(h, v);
            }
            if (u.landing_ship != null_entity) // BL-1531: only in a contested landing
            {
                fnv1a_u32(h, 0x53555246u); // "SURF"
                fnv1a_u32(h, u.landing_ship);
            }
            if (u.army_group != null_entity) // BL-1737: only while in an army group
            {
                fnv1a_u32(h, 0x41524D59u); // "ARMY"
                fnv1a_u32(h, u.army_group);
            }
            if (u.class_sized) // BL-1748: only a unit counted in its class's elements
                fnv1a_u32(h, 0x53495A45u); // "SIZE"
            if (u.conscript_permille > 0)
            {
                fnv1a_u32(h, 0x4C455659u); // "LEVY"
                fnv1a_i32(h, u.conscript_permille);
            }
            if (!u.sub_units.empty()) // BL-1749: only a unit that has fought
            {
                fnv1a_u32(h, 0x53554255u); // "SUBU"
                fnv1a_u32(h, static_cast<uint32_t>(u.sub_units.size()));
                for (const sub_unit_state& s : u.sub_units)
                {
                    fnv1a_u32(h, s.elements);
                    fnv1a_i32(h, s.pool);
                }
            }
        }
    }

    // BL-1737 (army groups): ascending id, folded only when there are any, so a world
    // nobody groups hashes as it did.
    if (!army_groups.empty())
    {
        fnv1a_u32(h, 0x41475250u); // "AGRP"
        fnv1a_u32(h, static_cast<uint32_t>(army_groups.size()));
        for (const auto& [gid, g] : army_groups)
        {
            fnv1a_u32(h, gid);
            fnv1a_u32(h, g.owner);
            fnv1a_u32(h, g.ordinal);
        }
    }

    // The build queue (Ben, 2026-11-25): issue order, folded only when there is one, so a
    // world nobody queues in hashes as it did.
    if (!build_queue.empty())
    {
        fnv1a_u32(h, 0x42515545u); // "BQUE"
        fnv1a_u32(h, static_cast<uint32_t>(build_queue.size()));
        for (const queued_build& q : build_queue)
        {
            fnv1a_u32(h, q.nation);
            fnv1a_u32(h, q.tile);
            fnv1a_u32(h, static_cast<uint32_t>(q.type));
            fnv1a_u32(h, static_cast<uint32_t>(q.target));
            fnv1a_u32(h, q.recipe);
            uint32_t bits = 0;
            std::memcpy(&bits, &q.escrow, sizeof bits);
            fnv1a_u32(h, bits);
        }
    }

    // The conscripts called up (Ben, 2026-12-31): issue order, folded only when there are any.
    if (!conscript_musters.empty())
    {
        fnv1a_u32(h, 0x43414C4Cu); // "CALL"
        fnv1a_u32(h, static_cast<uint32_t>(conscript_musters.size()));
        for (const conscript_muster& m : conscript_musters)
        {
            fnv1a_u32(h, m.nation);
            fnv1a_u32(h, m.province);
            fnv1a_u32(h, m.tile);
            fnv1a_i32(h, m.units);
            fnv1a_i32(h, m.days);
        }
    }

    // BL-1427 (fronts): the stored front orders (sorted by (nation, key) by
    // contract), folded only when there are any, so a world that never pushes
    // hashes as it did.
    if (!front_orders.empty())
    {
        fnv1a_u32(h, 0x464F5244u); // "FORD"
        fnv1a_u32(h, static_cast<uint32_t>(front_orders.size()));
        for (const front_order_entry& e : front_orders)
        {
            fnv1a_u32(h, e.nation);
            fnv1a_u32(h, e.key);
            fnv1a_u32(h, static_cast<uint32_t>(e.order));
        }
    }

    // BL-1772 (MILITARY.md § Occupation): every occupied tile's rightful owner, ascending
    // tile, folded only when a tile is occupied, so a world at peace hashes as it did.
    if (!tile_rightful_owner.empty())
    {
        fnv1a_u32(h, 0x54524F57u); // "TROW"
        fnv1a_u32(h, static_cast<uint32_t>(tile_rightful_owner.size()));
        for (const auto& [tile, rightful] : tile_rightful_owner)
        {
            fnv1a_u32(h, tile);
            fnv1a_u32(h, rightful);
        }
    }

    // BL-1437: each nation's obsolete-row flips, folded only for a nation that has
    // any (sorted walk; nations is unordered), so a world nobody touched hashes as
    // it did.
    {
        std::vector<entity_id> flipped;
        for (const auto& [nid, nc] : nations)
            if (!nc.roster_obsolete_flips.empty())
                flipped.push_back(nid);
        if (!flipped.empty())
        {
            std::sort(flipped.begin(), flipped.end());
            fnv1a_u32(h, 0x4F42534Cu); // "OBSL"
            for (const entity_id nid : flipped)
            {
                const std::vector<uint16_t>& v = nations.at(nid).roster_obsolete_flips;
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(v.size()));
                for (const uint16_t r : v) fnv1a_u32(h, r);
            }
        }
    }

    // BL-1435: the muster queue, folded only when non-empty (the battles
    // precedent) so a world that never hires hashes as it did.
    if (!musters.empty())
    {
        fnv1a_u32(h, 0x4D555354u); // "MUST"
        fnv1a_u32(h, next_muster_id);
        fnv1a_u32(h, static_cast<uint32_t>(musters.size()));
        for (const muster_order& m : musters)
        {
            fnv1a_u32(h, m.id);
            fnv1a_u32(h, m.base);
            fnv1a_u32(h, m.owner);
            fnv1a_u32(h, m.unit_type);
            fnv1a_i32(h, m.days_total);
            fnv1a_i32(h, m.days_remaining);
            if (!m.kit.is_base()) // BL-1434: only off base kit
            {
                fnv1a_u32(h, 0x4B495444u); // "KITD"
                for (const uint8_t v : m.kit.fit) fnv1a_u32(h, v);
            }
        }
    }

    // BL-1463 (recruits): each nation's two recruit pools, then each population
    // centre's head carry, folded only where non-zero (sorted walks; both maps are
    // unordered), so a world that never recruits hashes as it did.
    {
        std::vector<entity_id> pooled;
        for (const auto& [nid, nc] : nations)
            if (nc.land_recruits != 0 || nc.air_recruits != 0)
                pooled.push_back(nid);
        std::vector<entity_id> carried;
        for (const auto& [cid, pc] : population_centres)
            if (pc.recruit_heads_taken != 0)
                carried.push_back(cid);
        if (!pooled.empty() || !carried.empty())
        {
            std::sort(pooled.begin(), pooled.end());
            std::sort(carried.begin(), carried.end());
            fnv1a_u32(h, 0x52435254u); // "RCRT"
            fnv1a_u32(h, static_cast<uint32_t>(pooled.size()));
            for (const entity_id nid : pooled)
            {
                fnv1a_u32(h, nid);
                fnv1a_i32(h, nations.at(nid).land_recruits);
                fnv1a_i32(h, nations.at(nid).air_recruits);
            }
            fnv1a_u32(h, static_cast<uint32_t>(carried.size()));
            for (const entity_id cid : carried)
            {
                fnv1a_u32(h, cid);
                fnv1a_i32(h, population_centres.at(cid).recruit_heads_taken);
            }
        }
    }

    // POPULATION_GROWTH_RATE (Ben, 2026-11-10): each population centre's growth carry,
    // folded only where non-zero (sorted walk), so a world that never grew at a rate
    // hashes as it did.
    {
        std::vector<entity_id> carried;
        for (const auto& [cid, pc] : population_centres)
            if (pc.growth_carry != 0.0f)
                carried.push_back(cid);
        if (!carried.empty())
        {
            std::sort(carried.begin(), carried.end());
            fnv1a_u32(h, 0x47525443u); // "GRTC"
            fnv1a_u32(h, static_cast<uint32_t>(carried.size()));
            for (const entity_id cid : carried)
            {
                fnv1a_u32(h, cid);
                fnv1a_f32(h, population_centres.at(cid).growth_carry);
            }
        }
    }

    // Ben, 2026-11-02 (ports make sea recruits): each nation's sea pool, folded only
    // where non-zero (sorted walk), so a world without one hashes as it did.
    {
        std::vector<entity_id> sea;
        for (const auto& [nid, nc] : nations)
            if (nc.sea_recruits != 0)
                sea.push_back(nid);
        if (!sea.empty())
        {
            std::sort(sea.begin(), sea.end());
            fnv1a_u32(h, 0x52435253u); // "RCRS"
            fnv1a_u32(h, static_cast<uint32_t>(sea.size()));
            for (const entity_id nid : sea)
            {
                fnv1a_u32(h, nid);
                fnv1a_i32(h, nations.at(nid).sea_recruits);
            }
        }
    }

    // BL-1562 (NATIONS.md § Elimination): every ended nation, folded only where one
    // exists (sorted walk), so a world in which no nation ended hashes as it did.
    {
        std::vector<entity_id> ended;
        for (const auto& [nid, nc] : nations)
            if (nc.ended)
                ended.push_back(nid);
        if (!ended.empty())
        {
            std::sort(ended.begin(), ended.end());
            fnv1a_u32(h, 0x454E4444u); // "ENDD"
            fnv1a_u32(h, static_cast<uint32_t>(ended.size()));
            for (const entity_id nid : ended)
                fnv1a_u32(h, nid);
        }
    }

    // BL-1434 (unit designs): each nation's live designs (its non-base kit ids),
    // folded only for a nation that has any (sorted walk; nations is unordered), so
    // a world where every nation fields base kit hashes as it did.
    {
        std::vector<entity_id> designed;
        for (const auto& [nid, nc] : nations)
            if (!nc.unit_design_kit.empty())
                designed.push_back(nid);
        if (!designed.empty())
        {
            std::sort(designed.begin(), designed.end());
            fnv1a_u32(h, 0x44534749u); // "DSGI"
            for (const entity_id nid : designed)
            {
                const std::vector<uint16_t>& v = nations.at(nid).unit_design_kit;
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(v.size()));
                for (const uint16_t r : v) fnv1a_u32(h, r);
            }
        }
    }

    // BL-1449 (air combat): the wings, the superiority map, the reveal set, the hit
    // bank, the nations' air designs and every building off full condition. Each is
    // folded only when non-empty, so a world with no air hashes exactly as before.
    if (!wings.empty())
    {
        fnv1a_u32(h, 0x57494E47u); // "WING"
        fnv1a_u32(h, static_cast<uint32_t>(wings.size()));
        for (const auto& [wid, wg] : wings) // std::map: ascending id
        {
            fnv1a_u32(h, wid);
            fnv1a_u32(h, wg.owner);
            fnv1a_u32(h, wg.airbase);
            fnv1a_u32(h, wg.type);
            fnv1a_i32(h, wg.hp_ppm);
            fnv1a_i32(h, wg.morale_permille);
            fnv1a_i32(h, wg.supply_factor_permille);
            fnv1a_i32(h, wg.muster_days);
            for (const uint8_t v : wg.kit.fit) fnv1a_u32(h, v);
            fnv1a_u32(h, static_cast<uint32_t>(wg.mission));
            fnv1a_u32(h, static_cast<uint32_t>(wg.provinces.size()));
            for (const uint32_t p : wg.provinces) fnv1a_u32(h, p);
        }
    }
    // BL-1430 (MILITARY.md § Sea): folded only when non-empty, so a world with no ship
    // hashes exactly as before.
    if (!ships.empty())
    {
        fnv1a_u32(h, 0x53484950u); // "SHIP"
        fnv1a_u32(h, static_cast<uint32_t>(ships.size()));
        for (const auto& [sid, s] : ships) // std::map: ascending id
        {
            fnv1a_u32(h, sid);
            fnv1a_u32(h, s.owner);
            fnv1a_u32(h, s.home_port);
            fnv1a_u32(h, s.tile);
            fnv1a_u32(h, s.type);
            fnv1a_i32(h, s.hp_ppm);
            fnv1a_i32(h, s.morale_permille);
            fnv1a_i32(h, s.supply_factor_permille);
            fnv1a_i32(h, s.muster_days);
            fnv1a_u32(h, s.refitting ? 1u : 0u);
            fnv1a_i32(h, s.sail_bank_permille);
            fnv1a_u32(h, s.returning ? 1u : 0u);
            for (const uint8_t v : s.kit.fit) fnv1a_u32(h, v);
            fnv1a_u32(h, static_cast<uint32_t>(s.mission));
            fnv1a_u32(h, static_cast<uint32_t>(s.provinces.size()));
            for (const uint32_t p : s.provinces) fnv1a_u32(h, p);
            fnv1a_u32(h, static_cast<uint32_t>(s.route.size()));
            for (const entity_id t : s.route) fnv1a_u32(h, t);
            if (s.landing_tile != null_entity || !s.aboard.empty()) // BL-1531
            {
                fnv1a_u32(h, 0x4C414E44u); // "LAND"
                fnv1a_u32(h, s.landing_tile);
                fnv1a_i32(h, s.landing_days);
                fnv1a_u32(h, static_cast<uint32_t>(s.aboard.size()));
                for (const auto& [uid, u] : s.aboard)
                {
                    fnv1a_u32(h, uid);
                    fnv1a_u32(h, u.owner);
                    fnv1a_i32(h, u.count);
                    fnv1a_u32(h, u.type);
                    fnv1a_i32(h, u.supply_factor_permille);
                    fnv1a_u32(h, u.muster_base);
                    fnv1a_i32(h, u.establishment);
                    fnv1a_i32(h, u.readiness_permille);
                    fnv1a_i32(h, u.morale_permille);
                    for (const uint8_t v : u.kit.fit) fnv1a_u32(h, v);
                    fnv1a_i32(h, u.food_permille);
                    fnv1a_i32(h, u.ammo_permille);
                    fnv1a_i32(h, u.equipment_permille);
                    fnv1a_i32(h, u.starvation_carry);
                    fnv1a_i32(h, u.food_remainder);
                    fnv1a_i32(h, u.ammo_remainder);
                    fnv1a_i32(h, u.equipment_remainder);
                    fnv1a_i32(h, u.lp_share_permille);
                    // BL-1678 (stocks are bought): the fuel stock and the four bought shares, folded
                    // only off their defaults, behind their own marker, so a world whose stocks sit at
                    // them keeps every hash.
                    if (!unit_stocks_bought_default(u))
                    {
                        fnv1a_u32(h, 0x46554C42u); // "FULB"
                        fnv1a_i32(h, u.fuel_permille);
                        fnv1a_i32(h, u.fuel_remainder);
                        fnv1a_i32(h, u.food_bought_permille);
                        fnv1a_i32(h, u.ammo_bought_permille);
                        fnv1a_i32(h, u.equipment_bought_permille);
                        fnv1a_i32(h, u.fuel_bought_permille);
                        fnv1a_i32(h, u.food_owed);
                        fnv1a_i32(h, u.ammo_owed);
                        fnv1a_i32(h, u.equipment_owed);
                        fnv1a_i32(h, u.fuel_owed);
                    }
                    if (u.class_sized) // BL-1748: aboard as ashore, only when set
                        fnv1a_u32(h, 0x53495A45u); // "SIZE"
                    if (u.conscript_permille > 0)
                    {
                        fnv1a_u32(h, 0x4C455659u); // "LEVY"
                        fnv1a_i32(h, u.conscript_permille);
                    }
                    if (!u.sub_units.empty()) // BL-1749: aboard as ashore
                    {
                        fnv1a_u32(h, 0x53554255u); // "SUBU"
                        fnv1a_u32(h, static_cast<uint32_t>(u.sub_units.size()));
                        for (const sub_unit_state& s : u.sub_units)
                        {
                            fnv1a_u32(h, s.elements);
                            fnv1a_i32(h, s.pool);
                        }
                    }
                }
            }
        }
    }
    if (!closed_ports.empty()) // BL-1530: only when non-empty, as the ships are
    {
        fnv1a_u32(h, 0x43504F52u); // "CPOR"
        for (const entity_id t : closed_ports) // std::set: ascending
            fnv1a_u32(h, t);
    }
    if (!sea_sightings.empty()) // BL-1533: only when non-empty, as the ships are
    {
        fnv1a_u32(h, 0x53534545u); // "SSEE"
        for (const auto& [viewer, ship] : sea_sightings) // std::set: ascending pairs
        {
            fnv1a_u32(h, viewer);
            fnv1a_u32(h, ship);
        }
    }
    if (!air_superiority.empty())
    {
        fnv1a_u32(h, 0x41535550u); // "ASUP"
        for (const auto& [key, v] : air_superiority)
        {
            fnv1a_u32(h, key.first);
            fnv1a_u32(h, key.second);
            fnv1a_i32(h, v);
        }
    }
    if (!air_revealed.empty())
    {
        fnv1a_u32(h, 0x41524556u); // "AREV"
        for (const auto& [viewer, unit] : air_revealed)
        {
            fnv1a_u32(h, viewer);
            fnv1a_u32(h, unit);
        }
    }
    if (!air_hit_bank.empty())
    {
        fnv1a_u32(h, 0x4142414Eu); // "ABAN"
        for (const auto& [uid, bank] : air_hit_bank)
        {
            fnv1a_u32(h, uid);
            fnv1a_i32(h, bank.first);
            fnv1a_i32(h, bank.second);
        }
    }
    if (!missile_magazines.empty()) // BL-1431: only when non-empty, as the air records
    {
        fnv1a_u32(h, 0x4D534C4Du); // "MSLM"
        for (const auto& [nid, mag] : missile_magazines) // std::map: ascending
        {
            fnv1a_u32(h, nid);
            for (const int32_t c : mag) fnv1a_i32(h, c);
        }
    }
    if (!interceptor_stocks.empty()) // BL-1431
    {
        fnv1a_u32(h, 0x4D494E54u); // "MINT"
        for (const auto& [uid, c] : interceptor_stocks) // std::map: ascending
        {
            fnv1a_u32(h, uid);
            fnv1a_i32(h, c);
        }
    }
    {
        std::vector<entity_id> designed;
        for (const auto& [nid, nc] : nations)
            if (!nc.air_design_kit.empty())
                designed.push_back(nid);
        if (!designed.empty())
        {
            std::sort(designed.begin(), designed.end());
            fnv1a_u32(h, 0x41445347u); // "ADSG"
            for (const entity_id nid : designed)
            {
                const std::vector<uint16_t>& v = nations.at(nid).air_design_kit;
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(v.size()));
                for (const uint16_t r : v) fnv1a_u32(h, r);
            }
        }
    }
    {
        // BL-1527: folded only when a nation holds one, as the air designs are.
        std::vector<entity_id> designed;
        for (const auto& [nid, nc] : nations)
            if (!nc.ship_design_kit.empty())
                designed.push_back(nid);
        if (!designed.empty())
        {
            std::sort(designed.begin(), designed.end());
            fnv1a_u32(h, 0x53445347u); // "SDSG"
            for (const entity_id nid : designed)
            {
                const std::vector<uint16_t>& v = nations.at(nid).ship_design_kit;
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(v.size()));
                for (const uint16_t r : v) fnv1a_u32(h, r);
            }
        }
    }
    {
        std::vector<entity_id> damaged;
        for (const auto& [bid, bc] : buildings)
            if (bc.condition_permille != 1000)
                damaged.push_back(bid);
        if (!damaged.empty())
        {
            std::sort(damaged.begin(), damaged.end());
            fnv1a_u32(h, 0x434F4E44u); // "COND"
            for (const entity_id bid : damaged)
            {
                fnv1a_u32(h, bid);
                fnv1a_i32(h, buildings.at(bid).condition_permille);
            }
        }
    }

    // The manual trades (BL-1266). Hashed in STORED order, not sorted: an
    // owner's reserve is spent in placement order, so the sequence is part of
    // the state. `next_trade_id` is folded too, so a world that has set and
    // cleared a trade does not hash equal to one that never set one.
    fnv1a_u32(h, next_trade_id);
    fnv1a_u32(h, static_cast<uint32_t>(trades.size()));
    for (const standing_trade& t : trades)
    {
        fnv1a_u32(h, t.id);
        fnv1a_u32(h, t.owner);
        fnv1a_u32(h, static_cast<uint32_t>(t.resource));
        fnv1a_u32(h, t.from_market);
        fnv1a_u32(h, t.to_market);
        fnv1a_f32(h, t.points);
    }

    // Battles in progress (BL-467). A battle is created, stepped and ended BY a
    // tick, so it is exactly the kind of state this hash exists to catch a
    // divergence in — unlike `provinces`, which is generation output and is
    // deliberately excluded for the mirror-image reason.
    //
    // NOTHING IS FOLDED WHEN THE LIST IS EMPTY, and that is on purpose rather
    // than a happy accident of the loop: a world that never fights must hash
    // exactly as it did before this item, so BL-467 does not silently move every
    // pinned hash in the project on worlds where it does nothing. The size is
    // folded first so an empty list and a list of one zero-valued battle cannot
    // collide.
    //
    // The per-round TRACE is deliberately not folded. It is retained only for the
    // span of the fight (the card and the dispatches read it) and discarded at
    // battle end, so folding it would make the hash depend on a display buffer.
    // What is folded is what a divergence would actually be: who is fighting
    // whom, where, how far in, and how much of each side is left.
    if (!battles.empty())
    {
        fnv1a_u32(h, static_cast<uint32_t>(battles.size()));
        for (const active_battle& b : battles)
        {
            fnv1a_u32(h, b.tile); // the identity: the defended tile (2026-10-27)
            fnv1a_u32(h, b.attacker);
            fnv1a_u32(h, b.defender);
            fnv1a_i32(h, b.state.rounds_fought);
            fnv1a_i32(h, b.state.attacker_strength_permille);
            fnv1a_i32(h, b.state.defender_strength_permille);
            fnv1a_i32(h, static_cast<int>(b.state.end));
            // The stream position, not the stream's history: two battles that
            // have drawn a different number of times must not hash equal.
            fnv1a_u32(h, static_cast<uint32_t>(b.state.rng_state & 0xFFFFFFFFull));
            fnv1a_u32(h, static_cast<uint32_t>(b.state.rng_state >> 32));
            for (const entity_id u : b.attacker_units) fnv1a_u32(h, u);
            for (const entity_id u : b.defender_units) fnv1a_u32(h, u);
            for (const entity_id u : b.attacking_units) fnv1a_u32(h, u);
            fnv1a_i32(h, b.attacker_recon_milli); // BL-1453: the attacker's recon stock
        }
    }

    // NATIONS AS ACTORS (Sprint N3, 2026-08-23). The treasury and the authored
    // weight map are folded ONLY when non-trivial, on the battles precedent
    // above: a world where no nation has ever been credited or scored hashes
    // exactly as it did before nations acted, so every empty-nation fixture's
    // pinned value survives. Sorted walks: `nations` is unordered, so its ids
    // are collected and sorted first; `nation_budgets` is a std::map.
    {
        bool any_treasury = false;
        for (const auto& [nid, nc] : nations)
            if (nc.treasury != 0.0f) { any_treasury = true; break; }
        if (any_treasury)
        {
            std::vector<entity_id> ids;
            ids.reserve(nations.size());
            for (const auto& [nid, nc] : nations) ids.push_back(nid);
            std::sort(ids.begin(), ids.end());
            fnv1a_u32(h, static_cast<uint32_t>(ids.size()));
            for (const entity_id nid : ids)
            {
                fnv1a_u32(h, nid);
                fnv1a_f32(h, nations.at(nid).treasury);
            }
        }
        if (!nation_budgets.empty())
        {
            fnv1a_u32(h, static_cast<uint32_t>(nation_budgets.size()));
            for (const auto& [nid, nb] : nation_budgets)
            {
                fnv1a_u32(h, nid);
                for (const float wgt : nb.weights) fnv1a_f32(h, wgt);
                fnv1a_f32(h, nb.reserve_fraction);
            }
        }
        // BL-1273: each nation's tech state — held set, pool (the head's
        // progress) and queue. Live state the quarterly research pass writes.
        // Folded only when the map is non-empty, on the budgets' precedent. The
        // map IS empty where no nation has anything to hold: the research pass
        // creates an entry only for a nation with RP, a queue or a held node,
        // and the settle's handover clears it — so such a world hashes as it
        // did before this state existed. The pool folds as its int64. A std::map:
        // ascending with no sort; the held set folds as 32-bit words.
        if (!nation_tech.empty())
        {
            fnv1a_u32(h, 0x7EC4u); // tag: cannot alias the budget run above
            fnv1a_u32(h, static_cast<uint32_t>(nation_tech.size()));
            for (const auto& [nid, st] : nation_tech)
            {
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(static_cast<uint64_t>(st.pool_milli) & 0xFFFFFFFFull));
                fnv1a_u32(h, static_cast<uint32_t>(static_cast<uint64_t>(st.pool_milli) >> 32));
                for (int i = 0; i < io::dg::node_count; i += 32)
                {
                    uint32_t word = 0;
                    for (int b = 0; b < 32 && i + b < io::dg::node_count; ++b)
                        if (st.held.test(static_cast<std::size_t>(i + b)))
                            word |= (1u << b);
                    fnv1a_u32(h, word);
                }
                fnv1a_u32(h, static_cast<uint32_t>(st.queue.size()));
                for (const uint16_t n : st.queue)
                    fnv1a_u32(h, n);
            }
            // BL-1612: the Early Space held sets and queues, folded only for a
            // nation that has any, behind their own tag - so a world with no
            // Early Space progress hashes exactly as before the tree opened.
            for (const auto& [nid, st] : nation_tech)
            {
                if (st.es_empty())
                    continue;
                fnv1a_u32(h, 0xE5A7u);
                fnv1a_u32(h, nid);
                for (int i = 0; i < io::es::node_count; i += 32)
                {
                    uint32_t word = 0;
                    for (int b = 0; b < 32 && i + b < io::es::node_count; ++b)
                        if (st.es_held.test(static_cast<std::size_t>(i + b)))
                            word |= (1u << b);
                    fnv1a_u32(h, word);
                }
                fnv1a_u32(h, static_cast<uint32_t>(st.es_queue.size()));
                for (const uint16_t n : st.es_queue)
                    fnv1a_u32(h, n);
            }
        }
        // BL-1968: the deed records, a nation at a time and only where one holds
        // anything, so a world where no run is under way hashes as it did before.
        for (const auto& [nid, d] : nation_deeds)
        {
            if (d.empty())
                continue;
            fnv1a_u32(h, 0xDEEDu);
            fnv1a_u32(h, nid);
            for (const uint16_t m : d.months)
                fnv1a_u32(h, m);
            fnv1a_u32(h, d.marks);
        }
        // BL-1327: the space assets, on the nation_tech precedent — folded only
        // when the store is non-empty, so a world that never launched hashes as
        // it did before. A std::map: ascending id, no sort.
        if (!space_assets.empty())
        {
            fnv1a_u32(h, 0x5ACEu); // tag: cannot alias the tech run above
            fnv1a_u32(h, static_cast<uint32_t>(space_assets.size()));
            for (const auto& [aid, a] : space_assets)
            {
                fnv1a_u32(h, aid);
                fnv1a_u32(h, a.owner);
                fnv1a_u32(h, static_cast<uint32_t>(a.cls));
                fnv1a_u32(h, a.dest.body);
                fnv1a_u32(h, static_cast<uint32_t>(a.dest.slot));
                fnv1a_u32(h, static_cast<uint32_t>(a.state));
                fnv1a_i32(h, a.launch_tick);
                fnv1a_i32(h, a.arrival_tick);
                fnv1a_f32(h, a.upkeep);
                fnv1a_i32(h, a.unpaid_quarters);
                fnv1a_f32(h, a.launch_cost);
                // BL-1581: the node it sits at.
                fnv1a_u32(h, a.node.body);
                fnv1a_u32(h, static_cast<uint32_t>(a.node.kind));
            }
        }
        for (const auto& [aid, a] : space_assets)
            if (a.fit_days > 0) // fitted by the day; silent with nothing under way
            {
                fnv1a_u32(h, 0xF17Du);
                fnv1a_u32(h, aid);
                fnv1a_i32(h, a.fit_days);
            }
        // BL-1583 / BL-1585: the stations, their templates, the station fields on
        // the assets and the astronaut pools — folded only when any is non-empty
        // or non-default, so a world without them hashes as it did before.
        bool any_station_field = false;
        for (const auto& [aid, a] : space_assets)
            if (a.station != null_entity || a.crew != 0 || a.module != k_no_station_module
                || a.station_slot != -1 || a.refit_done_tick != -1)
            {
                any_station_field = true;
                break;
            }
        bool any_astronauts = false;
        for (const auto& [nid, nc] : nations)
            if (nc.astronauts != 0) { any_astronauts = true; break; }
        if (any_station_field || any_astronauts || !stations.empty() || !station_templates.empty())
        {
            fnv1a_u32(h, 0x57A7u); // tag: cannot alias the asset run above
            for (const auto& [aid, a] : space_assets)
                if (a.station != null_entity || a.crew != 0 || a.module != k_no_station_module
                    || a.station_slot != -1 || a.refit_done_tick != -1)
                {
                    fnv1a_u32(h, aid);
                    fnv1a_u32(h, a.station);
                    fnv1a_i32(h, a.station_slot);
                    fnv1a_u32(h, a.module);
                    fnv1a_i32(h, a.crew);
                    fnv1a_i32(h, a.refit_done_tick);
                }
            fnv1a_u32(h, static_cast<uint32_t>(stations.size()));
            for (const auto& [sid, st] : stations)
            {
                fnv1a_u32(h, sid);
                fnv1a_u32(h, st.owner);
                fnv1a_u32(h, st.core);
                fnv1a_u32(h, st.node.body);
                fnv1a_u32(h, static_cast<uint32_t>(st.node.kind));
                fnv1a_u32(h, st.level);
                for (const entity_id s : st.slots)
                    fnv1a_u32(h, s);
            }
            fnv1a_u32(h, static_cast<uint32_t>(station_templates.size()));
            for (const auto& [nid, ts] : station_templates)
            {
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(ts.size()));
                for (const auto& [name, t] : ts)
                {
                    fnv1a_u32(h, static_cast<uint32_t>(name.size()));
                    for (const char c : name)
                        fnv1a_u32(h, static_cast<uint8_t>(c));
                    fnv1a_u32(h, t.level);
                    for (const uint8_t k : t.kinds)
                        fnv1a_u32(h, k);
                }
            }
            for (const auto& [nid, nc] : nations)
                if (nc.astronauts != 0)
                {
                    fnv1a_u32(h, nid);
                    fnv1a_i32(h, nc.astronauts);
                }
        }
        // BL-1594 / BL-1595: the space units, their designs and the depot stocks —
        // folded only when any is non-empty, so a world without them hashes as before.
        if (!space_units.empty() || !space_unit_designs.empty() || !station_depot_stock.empty())
        {
            fnv1a_u32(h, 0x5F17u); // tag: cannot alias the station run above
            fnv1a_u32(h, static_cast<uint32_t>(space_unit_designs.size()));
            for (const auto& [nid, ds] : space_unit_designs)
            {
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(ds.size()));
                for (const auto& [hull, d] : ds)
                {
                    fnv1a_u32(h, hull);
                    for (const uint8_t it : d)
                        fnv1a_u32(h, it);
                }
            }
            fnv1a_u32(h, static_cast<uint32_t>(space_units.size()));
            for (const auto& [uid, u] : space_units)
            {
                fnv1a_u32(h, uid);
                fnv1a_u32(h, u.owner);
                fnv1a_u32(h, static_cast<uint32_t>(u.hull));
                for (const uint8_t it : u.design)
                    fnv1a_u32(h, it);
                fnv1a_u32(h, static_cast<uint32_t>(u.state));
                fnv1a_u32(h, u.node.body);
                fnv1a_u32(h, static_cast<uint32_t>(u.node.kind));
                fnv1a_u32(h, u.dest.body);
                fnv1a_u32(h, static_cast<uint32_t>(u.dest.kind));
                fnv1a_i32(h, u.days_remaining);
                fnv1a_u32(h, u.station);
                fnv1a_f32(h, u.propellant);
                fnv1a_f32(h, u.cargo);
                fnv1a_f32(h, u.hull_points);
                fnv1a_i32(h, u.crew);
                fnv1a_f32(h, u.upkeep);
                fnv1a_i32(h, u.unpaid_quarters);
            }
            fnv1a_u32(h, static_cast<uint32_t>(station_depot_stock.size()));
            for (const auto& [sid, stock] : station_depot_stock)
            {
                fnv1a_u32(h, sid);
                fnv1a_f32(h, stock);
            }
        }
        // Ben, 2026-12-28: the orbital markets, the Docks' month and the sales owed - folded
        // only when any is held, so a world with no station hashes as before.
        if (!orbital_markets.empty() || !station_dock_used.empty() || !orbital_sales.empty())
        {
            fnv1a_u32(h, 0x0B17u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(orbital_markets.size()));
            for (const auto& [body, m] : orbital_markets)
            {
                fnv1a_u32(h, body);
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (m.base_price[r] != 0.0f)
                    {
                        fnv1a_u32(h, static_cast<uint32_t>(r));
                        fnv1a_f32(h, m.base_price[r]);
                        fnv1a_f32(h, m.price[r]);
                        fnv1a_f32(h, m.inventory[r]);
                        fnv1a_f32(h, m.demand[r]);
                        fnv1a_f32(h, m.hauler_want[r]);
                        fnv1a_f32(h, m.supply[r]);
                    }
            }
            fnv1a_u32(h, static_cast<uint32_t>(station_dock_used.size()));
            for (const auto& [sid, v] : station_dock_used)
            {
                fnv1a_u32(h, sid);
                fnv1a_f32(h, v);
            }
            fnv1a_u32(h, static_cast<uint32_t>(orbital_sales.size()));
            for (const auto& [nid, v] : orbital_sales)
            {
                fnv1a_u32(h, nid);
                fnv1a_f32(h, v);
            }
        }
        if (!rocket_holds.empty())
        {
            fnv1a_u32(h, 0x401Du); // tag
            fnv1a_u32(h, static_cast<uint32_t>(rocket_holds.size()));
            for (const auto& [key, held] : rocket_holds)
            {
                fnv1a_u32(h, std::get<0>(key));
                fnv1a_u32(h, std::get<1>(key));
                fnv1a_u32(h, static_cast<uint32_t>(std::get<2>(key)));
                fnv1a_f32(h, held.left);
                fnv1a_f32(h, held.per_month);
                fnv1a_u32(h, held.src_market);
            }
        }
        // BL-1819: the design labels - folded only when non-empty, so a world in
        // which no design was ever named or marked obsolete hashes as before.
        if (!space_design_labels.empty())
        {
            fnv1a_u32(h, 0xDE51u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(space_design_labels.size()));
            for (const auto& [nid, ls] : space_design_labels)
            {
                fnv1a_u32(h, nid);
                fnv1a_u32(h, static_cast<uint32_t>(ls.size()));
                for (const auto& [hull, l] : ls)
                {
                    fnv1a_u32(h, hull);
                    fnv1a_u32(h, l.obsolete ? 1u : 0u);
                    fnv1a_u32(h, static_cast<uint32_t>(l.name.size()));
                    for (const char c : l.name)
                        fnv1a_u32(h, static_cast<uint8_t>(c));
                }
            }
        }
        // BL-1840: the migration carry - folded only where non-zero, so a world in
        // which no centre has accrued a fraction of a migrant hashes as before.
        {
            std::vector<entity_id> cids;
            for (const auto& [cid, pc] : population_centres)
                if (pc.migration_carry_ppb != 0)
                    cids.push_back(cid);
            if (!cids.empty())
            {
                std::sort(cids.begin(), cids.end());
                fnv1a_u32(h, 0x3C1Bu); // tag
                fnv1a_u32(h, static_cast<uint32_t>(cids.size()));
                for (const entity_id cid : cids)
                {
                    fnv1a_u32(h, cid);
                    fnv1a_u32(h, population_centres.at(cid).migration_carry_ppb);
                }
            }
        }
        // BL-1828: the hulls under construction - folded only when non-empty, so a
        // world that never ordered a raise hashes as before.
        if (!space_raises.empty())
        {
            fnv1a_u32(h, 0xB01Du); // tag
            fnv1a_u32(h, static_cast<uint32_t>(space_raises.size()));
            for (const auto& [uid, o] : space_raises)
            {
                const space_unit& u = o.unit;
                fnv1a_u32(h, uid);
                fnv1a_u32(h, u.owner);
                fnv1a_u32(h, static_cast<uint32_t>(u.hull));
                for (const uint8_t it : u.design)
                    fnv1a_u32(h, it);
                fnv1a_u32(h, static_cast<uint32_t>(u.state));
                fnv1a_u32(h, u.node.body);
                fnv1a_u32(h, static_cast<uint32_t>(u.node.kind));
                fnv1a_u32(h, u.station);
                fnv1a_f32(h, u.propellant);
                fnv1a_f32(h, u.hull_points);
                fnv1a_i32(h, u.crew);
                fnv1a_f32(h, u.upkeep);
                fnv1a_u32(h, o.site);
                fnv1a_i32(h, o.days_left);
                fnv1a_i32(h, o.days_total);
            }
        }
        // BL-1597: the space battles and their id counter — folded only when either
        // is non-empty, so a world that never fought in space hashes as before.
        if (!space_battles.empty() || next_space_battle_id != 0)
        {
            fnv1a_u32(h, 0xBA77u); // tag
            fnv1a_u32(h, next_space_battle_id);
            fnv1a_u32(h, static_cast<uint32_t>(space_battles.size()));
            for (const auto& [bid, b] : space_battles)
            {
                fnv1a_u32(h, bid);
                fnv1a_u32(h, b.node.body);
                fnv1a_u32(h, static_cast<uint32_t>(b.node.kind));
                fnv1a_u32(h, static_cast<uint32_t>(b.state));
                fnv1a_i32(h, b.opened_tick);
                fnv1a_i32(h, b.days);
                fnv1a_f32(h, b.mass_destroyed);
                for (const space_battle_side& s : b.sides)
                {
                    fnv1a_u32(h, s.nation);
                    fnv1a_i32(h, s.units_lost);
                    fnv1a_i32(h, s.crew_lost);
                    fnv1a_i32(h, s.modules_lost);
                    fnv1a_i32(h, s.stations_lost);
                    fnv1a_f32(h, s.damage_landed);
                    fnv1a_u32(h, static_cast<uint32_t>(s.end));
                }
                fnv1a_u32(h, static_cast<uint32_t>(b.withdrawing.size()));
                for (const space_battle_withdrawal& e : b.withdrawing)
                {
                    fnv1a_u32(h, e.unit);
                    fnv1a_u32(h, e.dest.body);
                    fnv1a_u32(h, static_cast<uint32_t>(e.dest.kind));
                }
                fnv1a_u32(h, static_cast<uint32_t>(b.module_damage.size()));
                for (const auto& [mid, dmg] : b.module_damage)
                {
                    fnv1a_u32(h, mid);
                    fnv1a_f32(h, dmg);
                }
            }
        }
        // BL-1600: each nation's mapped regions and (BL-1798) prospected provinces
        // off the home world — folded only when non-empty, so a world nobody mapped
        // hashes as before.
        if (!survey_knowledge.empty())
        {
            fnv1a_u32(h, 0x1600u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(survey_knowledge.size()));
            for (const auto& [key, k] : survey_knowledge)
            {
                fnv1a_u32(h, key.first);
                fnv1a_u32(h, key.second);
                fnv1a_i32(h, k.regions_total);
                fnv1a_i32(h, k.regions_mapped);
                fnv1a_u32(h, static_cast<uint32_t>(k.provinces.size()));
                for (const uint32_t pid : k.provinces)
                    fnv1a_u32(h, pid);
            }
        }
        // BL-1920: the pads' rockets and settings, the flights and the orders - folded only
        // when any is held, so a world without them hashes as before.
        {
            std::vector<entity_id> pads;
            for (const auto& [bid, b] : buildings)
                if (rocket_pad_fields_set(b))
                    pads.push_back(bid);
            std::sort(pads.begin(), pads.end()); // `buildings` is unordered
            if (!pads.empty() || !rocket_flights.empty() || !rocket_orders.empty())
            {
                fnv1a_u32(h, 0x1920u); // tag
                fnv1a_u32(h, static_cast<uint32_t>(pads.size()));
                for (const entity_id bid : pads)
                {
                    const building_component& b = buildings.at(bid);
                    fnv1a_u32(h, bid);
                    fnv1a_f32(h, b.rockets);
                    fnv1a_u32(h, b.one_way_arrivals ? 1u : 0u);
                    fnv1a_u32(h, b.boost_method);
                }
                fnv1a_u32(h, next_rocket_id);
                fnv1a_u32(h, static_cast<uint32_t>(rocket_orders.size()));
                for (const auto& [id, o] : rocket_orders)
                {
                    fnv1a_u32(h, id);
                    fnv1a_u32(h, o.nation);
                    fnv1a_u32(h, o.from_pad);
                    fnv1a_u32(h, o.to_pad);
                    fnv1a_u32(h, static_cast<uint32_t>(o.resource));
                    fnv1a_f32(h, o.qty);
                    fnv1a_f32(h, o.sent);
                }
                fnv1a_u32(h, static_cast<uint32_t>(rocket_flights.size()));
                for (const auto& [id, f] : rocket_flights)
                {
                    fnv1a_u32(h, id);
                    fnv1a_u32(h, f.nation);
                    fnv1a_u32(h, static_cast<uint32_t>(f.kind));
                    fnv1a_u32(h, static_cast<uint32_t>(f.phase));
                    fnv1a_u32(h, f.one_way ? 1u : 0u);
                    fnv1a_u32(h, f.from_pad);
                    fnv1a_u32(h, f.to_pad);
                    fnv1a_u32(h, f.from_body);
                    fnv1a_u32(h, f.to_body);
                    fnv1a_u32(h, f.node.body);
                    fnv1a_u32(h, static_cast<uint32_t>(f.node.kind));
                    fnv1a_u32(h, f.next.body);
                    fnv1a_u32(h, static_cast<uint32_t>(f.next.kind));
                    fnv1a_i32(h, f.hop_days);
                    fnv1a_i32(h, f.colonists);
                    fnv1a_u32(h, f.tile);
                    if (f.to_station || f.relayed || f.relay != null_entity)
                    {
                        fnv1a_u32(h, 0x0128u); // tag
                        fnv1a_u32(h, (f.to_station ? 1u : 0u) | (f.relayed ? 2u : 0u));
                        fnv1a_u32(h, f.relay);
                    }
                    fnv1a_u32(h, static_cast<uint32_t>(f.cargo.size()));
                    for (const rocket_cargo& c : f.cargo)
                    {
                        fnv1a_u32(h, static_cast<uint32_t>(c.resource));
                        fnv1a_f32(h, c.qty);
                        fnv1a_u32(h, c.src_market);
                        fnv1a_f32(h, c.cost);
                    }
                }
            }
        }
        // BL-1598: debris per node, each asset's wear, each open battle's quiet days
        // — folded only when any is held, so a world without debris hashes as before.
        {
            std::vector<std::pair<entity_id, float>> wear;
            for (const auto& [aid, a] : space_assets)
                if (a.wear != 0.0f)
                    wear.emplace_back(aid, a.wear);
            std::vector<std::pair<uint32_t, int32_t>> quiet;
            for (const auto& [bid, b] : space_battles)
                if (b.quiet_days != 0)
                    quiet.emplace_back(bid, b.quiet_days);
            if (!space_debris.empty() || !wear.empty() || !quiet.empty())
            {
                fnv1a_u32(h, 0x1598u); // tag
                fnv1a_u32(h, static_cast<uint32_t>(space_debris.size()));
                for (const auto& [node, lv] : space_debris)
                {
                    fnv1a_u32(h, node.body);
                    fnv1a_u32(h, static_cast<uint32_t>(node.kind));
                    fnv1a_f32(h, lv);
                }
                fnv1a_u32(h, static_cast<uint32_t>(wear.size()));
                for (const auto& [aid, wv] : wear)
                {
                    fnv1a_u32(h, aid);
                    fnv1a_f32(h, wv);
                }
                fnv1a_u32(h, static_cast<uint32_t>(quiet.size()));
                for (const auto& [bid, q] : quiet)
                {
                    fnv1a_u32(h, bid);
                    fnv1a_i32(h, q);
                }
            }
        }
        // BL-1599: the standing bombard orders — folded only when any is held, so a
        // world without them hashes as before.
        if (!space_bombard_orders.empty())
        {
            fnv1a_u32(h, 0x1599u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(space_bombard_orders.size()));
            for (const auto& [uid, o] : space_bombard_orders)
            {
                fnv1a_u32(h, uid);
                fnv1a_u32(h, static_cast<uint32_t>(o.kind));
                fnv1a_u32(h, o.target);
            }
        }
        // BL-1601: the off-world bases — folded only when any is held, so a world
        // without one hashes as before.
        if (!offworld_bases.empty())
        {
            fnv1a_u32(h, 0x5F19u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(offworld_bases.size()));
            for (const auto& [cid, b] : offworld_bases)
            {
                fnv1a_u32(h, cid);
                fnv1a_u32(h, static_cast<uint32_t>(b.founded_tick));
                fnv1a_u32(h, static_cast<uint32_t>(b.unfed_quarters));
                fnv1a_u32(h, static_cast<uint32_t>(b.loss_carry_milli)); // BL-1642
            }
            fnv1a_u32(h, 0u); // the colonists once counted aboard units (BL-1924: none): the fold's shape stays
        }
        // BL-1606: the space firsts taken — folded only when any is, so a world
        // where none is taken hashes as before.
        if (!space_firsts.empty())
        {
            fnv1a_u32(h, 0x1606u); // tag
            fnv1a_u32(h, static_cast<uint32_t>(space_firsts.size()));
            for (const auto& [k, f] : space_firsts) // ascending kind
            {
                fnv1a_u32(h, k);
                fnv1a_u32(h, f.nation);
                fnv1a_u32(h, static_cast<uint32_t>(f.day_tick));
            }
        }
        // BL-1614: each in-transit asset's recorded origin and departure tick —
        // folded only when any is recorded, so a world with nothing travelling
        // (or saved before the field) hashes as before.
        {
            uint32_t from_n = 0;
            for (const auto& [aid, a] : space_assets)
                from_n += space_asset_has_transit_origin(a) ? 1u : 0u;
            if (from_n != 0)
            {
                fnv1a_u32(h, 0x1614u); // tag
                fnv1a_u32(h, from_n);
                for (const auto& [aid, a] : space_assets)
                    if (space_asset_has_transit_origin(a))
                    {
                        fnv1a_u32(h, aid);
                        fnv1a_u32(h, a.transit_from.body);
                        fnv1a_u32(h, static_cast<uint32_t>(a.transit_from.kind));
                        fnv1a_i32(h, a.depart_tick);
                    }
            }
        }
    }

    // Province holder (BL-569). UNLIKE `provinces` itself (generation output,
    // never folded), this is live state a decisive battle mutates, so it is
    // folded exactly like tiles/buildings/units above — unconditionally, in
    // its own stored order, which IS ascending province::id (the positional
    // alignment with `provinces.provinces` that `seed_province_holders` and
    // `run_battles` both keep). No sort needed, and no "skip when empty"
    // guard: unlike battles/nation_budgets there is no prior golden to
    // protect, since a generated world always seeds this vector.
    fnv1a_u32(h, static_cast<uint32_t>(province_holder.size()));
    for (const entity_id holder : province_holder)
        fnv1a_u32(h, holder);

    // Wars (BL-1459, BL-1428): tick-mutable state — a declaration, the battles
    // inputs, exhaustion, a truce, a pending offer. Each table is an ordered map,
    // folded in its own order, and contributes NOTHING when empty, so a world that
    // never goes to war hashes exactly as it did before wars existed. The closed
    // history and the cessions are folded below on the same gate.
    if (!wars.empty())
    {
        fnv1a_u32(h, 0x57415253u); // 'WARS'
        fnv1a_u32(h, static_cast<uint32_t>(wars.size()));
        for (const auto& [key, r] : wars)
        {
            fnv1a_u32(h, r.declarer);
            fnv1a_u32(h, r.defender);
            fnv1a_u32(h, r.answered ? 1u : 0u);
            fnv1a_i32(h, r.opened_tick);
            fnv1a_i32(h, r.opened_day);
            fnv1a_f32(h, r.declarer_field_days);
            fnv1a_f32(h, r.defender_field_days);
            fnv1a_bytes(h, &r.declarer_men_lost, sizeof r.declarer_men_lost);
            fnv1a_bytes(h, &r.defender_men_lost, sizeof r.defender_men_lost);
            fnv1a_f32(h, r.declarer_exhaustion);
            fnv1a_f32(h, r.defender_exhaustion);
            fnv1a_u32(h, static_cast<uint32_t>(r.declarer_goals.size()));
            for (const uint32_t g : r.declarer_goals) fnv1a_u32(h, g);
            fnv1a_u32(h, static_cast<uint32_t>(r.defender_goals.size()));
            for (const uint32_t g : r.defender_goals) fnv1a_u32(h, g);
        }
    }
    if (!truces.empty())
    {
        fnv1a_u32(h, 0x54525543u); // 'TRUC'
        for (const auto& [pair, expiry] : truces)
        {
            fnv1a_u32(h, pair.first);
            fnv1a_u32(h, pair.second);
            fnv1a_i32(h, expiry);
        }
    }
    if (!peace_offers.empty())
    {
        fnv1a_u32(h, 0x50454143u); // 'PEAC'
        for (const auto& [key, o] : peace_offers)
        {
            fnv1a_u32(h, key.first);
            fnv1a_u32(h, key.second);
            fnv1a_u32(h, o.offerer);
            fnv1a_i32(h, o.offered_tick);
            fnv1a_u32(h, static_cast<uint32_t>(o.terms.kind));
            fnv1a_u32(h, o.terms.gainer);
            fnv1a_u32(h, static_cast<uint32_t>(o.terms.provinces.size()));
            for (const uint32_t p : o.terms.provinces) fnv1a_u32(h, p);
        }
    }
    if (!peace_refusals.empty())
    {
        fnv1a_u32(h, 0x52454655u); // 'REFU' - BL-1480: the offer cooldowns
        for (const auto& [key, tick] : peace_refusals)
        {
            fnv1a_u32(h, key.first);
            fnv1a_u32(h, key.second);
            fnv1a_i32(h, tick);
        }
    }
    // BL-1706 (wars draw in allies): the sides — joiners, departed losses, join
    // requests and refusals, separate peace offers. Folded only when one exists, so a
    // world whose wars never drew anyone in hashes as before.
    {
        bool any_side = !join_requests.empty() || !join_refusals.empty() || !separate_peace_offers.empty();
        for (const auto& [key, r] : wars)
            any_side = any_side || !r.joiners.empty() || r.departed_men_lost[0] != 0 || r.departed_men_lost[1] != 0;
        if (any_side)
        {
            fnv1a_u32(h, 0x4A4F494Eu); // 'JOIN'
            for (const auto& [key, r] : wars)
            {
                fnv1a_u32(h, key.first);
                fnv1a_u32(h, key.second);
                fnv1a_bytes(h, &r.departed_men_lost[0], sizeof r.departed_men_lost[0]);
                fnv1a_bytes(h, &r.departed_men_lost[1], sizeof r.departed_men_lost[1]);
                fnv1a_u32(h, static_cast<uint32_t>(r.joiners.size()));
                for (const war_member& m : r.joiners)
                {
                    fnv1a_u32(h, m.nation);
                    fnv1a_u32(h, m.side);
                    fnv1a_bytes(h, &m.men_lost, sizeof m.men_lost);
                    fnv1a_f32(h, m.exhaustion);
                    fnv1a_f32(h, m.field_days);
                    fnv1a_i32(h, m.joined_tick);
                    fnv1a_u32(h, static_cast<uint32_t>(m.goals.size()));
                    for (const uint32_t g : m.goals) fnv1a_u32(h, g);
                }
            }
            fnv1a_u32(h, static_cast<uint32_t>(join_requests.size()));
            for (const auto& [k, q] : join_requests)
            {
                fnv1a_u32(h, k.first.first);
                fnv1a_u32(h, k.first.second);
                fnv1a_u32(h, k.second);
                fnv1a_u32(h, q.side);
                fnv1a_i32(h, q.tick);
                fnv1a_u32(h, static_cast<uint32_t>(q.goals.size()));
                for (const uint32_t g : q.goals) fnv1a_u32(h, g);
            }
            fnv1a_u32(h, static_cast<uint32_t>(join_refusals.size()));
            for (const auto& [k, t] : join_refusals)
            {
                fnv1a_u32(h, k.first.first);
                fnv1a_u32(h, k.first.second);
                fnv1a_u32(h, k.second);
                fnv1a_i32(h, t);
            }
            fnv1a_u32(h, static_cast<uint32_t>(separate_peace_offers.size()));
            for (const auto& [k, o] : separate_peace_offers)
            {
                fnv1a_u32(h, k.first);
                fnv1a_u32(h, k.second);
                fnv1a_u32(h, o.offerer);
                fnv1a_i32(h, o.offered_tick);
                fnv1a_u32(h, static_cast<uint32_t>(o.terms.kind));
                fnv1a_u32(h, o.terms.gainer);
                fnv1a_u32(h, static_cast<uint32_t>(o.terms.provinces.size()));
                for (const uint32_t p : o.terms.provinces) fnv1a_u32(h, p);
            }
        }
    }
    // The cessions feed a declaration's price (lost ground) and the history is the
    // record a war closes into: both are state a divergence would show in.
    if (!province_cessions.empty())
    {
        fnv1a_u32(h, 0x43454453u); // 'CEDS'
        fnv1a_u32(h, static_cast<uint32_t>(province_cessions.size()));
        for (const province_cession& c : province_cessions)
        {
            fnv1a_u32(h, c.from);
            fnv1a_u32(h, c.to);
            fnv1a_u32(h, c.province);
            fnv1a_i32(h, c.tick);
        }
    }
    if (!war_history.empty())
    {
        fnv1a_u32(h, 0x48495354u); // 'HIST'
        fnv1a_u32(h, static_cast<uint32_t>(war_history.size()));
        for (const war_history_entry& e : war_history)
        {
            fnv1a_u32(h, e.declarer);
            fnv1a_u32(h, e.defender);
            fnv1a_i32(h, e.opened_tick);
            fnv1a_i32(h, e.closed_tick);
            fnv1a_u32(h, static_cast<uint32_t>(e.end));
            fnv1a_u32(h, e.gainer);
            fnv1a_i32(h, e.final_score);
            fnv1a_u32(h, static_cast<uint32_t>(e.ceded.size()));
            for (const uint32_t p : e.ceded) fnv1a_u32(h, p);
        }
    }
    if (!war_exhaustion_residual.empty())
    {
        fnv1a_u32(h, 0x45584853u); // 'EXHS'
        for (const auto& [n, v] : war_exhaustion_residual)
        {
            fnv1a_u32(h, n);
            fnv1a_f32(h, v);
        }
    }
    // BL-1418: the embargoes (author, embargoed), a std::set walked in order, and
    // folded only when there is one, so a world with no embargo hashes as before.
    if (!nation_embargoes.empty())
    {
        fnv1a_u32(h, 0x454D4247u); // 'EMBG'
        fnv1a_u32(h, static_cast<uint32_t>(nation_embargoes.size()));
        for (const auto& [a, b] : nation_embargoes)
        {
            fnv1a_u32(h, a);
            fnv1a_u32(h, b);
        }
    }

    return h;
}

bool is_player_owned(const world& w, entity_id building)
{
    // BL-1407 (Ben, 2026-10-23): the player IS its nation, and `player_entity`
    // names it — a building is the player's exactly when its nation owns it.
    const entity_id pn = player_nation(w);
    return pn != null_entity && owner_nation_of(w, building) == pn;
}

building_owner building_owner_of(const world& w, entity_id building)
{
    building_owner out;
    if (building == null_entity)
        return out;
    if (const entity_id nation = owner_nation_of(w, building); nation != null_entity)
    {
        out.kind = owner_kind::nation;
        out.id   = nation;
    }
    return out;
}

entity_id owner_nation_of(const world& w, entity_id building)
{
    if (building == null_entity)
        return null_entity;
    for (const auto& [nid, nc] : w.nations)
        for (const entity_id a : nc.state_assets)
            if (a == building)
                return nid;
    return null_entity;
}

const std::vector<entity_id>* assets_of(const world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.state_assets;
    return nullptr;
}

std::vector<entity_id>* assets_of(world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.state_assets;
    return nullptr;
}

std::vector<entity_id> economic_owner_ids(const world& w)
{
    // BL-1407: every owner is a nation; those holding a building, ascending.
    std::vector<entity_id> ids;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.state_assets.empty())
            ids.push_back(nid);
    std::sort(ids.begin(), ids.end());
    return ids;
}

entity_id owner_home_nation(const world& w, entity_id owner)
{
    return w.nations.find(owner) != w.nations.end() ? owner : null_entity;
}

float* purse_of(world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.treasury;
    return nullptr;
}

const float* purse_of(const world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        return &nit->second.treasury;
    return nullptr;
}

float purse_room_ungated_of(const world& w, entity_id owner)
{
    if (const auto nit = w.nations.find(owner); nit != w.nations.end())
    {
        float committed = 0.0f;
        if (const auto lit = w.state_ledger.find(owner); lit != w.state_ledger.end())
            committed = lit->second.committed;
        return std::max(0.0f, nit->second.treasury - committed);
    }
    return 0.0f;
}

float purse_room_of(const world& w, entity_id owner)
{
    // A nation's uncommitted treasury - state_uncommitted_treasury's rule
    // (state_industry.cpp), restated so this file needs no economy header, the
    // settle's surplus cap included (BL-1452: ONE purse gate - a hire, its goods, a
    // wing, a refit, a road and a survey are capped exactly as a build is).
    const auto nit = w.nations.find(owner);
    if (nit == w.nations.end())
        return 0.0f;
    float committed = 0.0f;
    if (const auto lit = w.state_ledger.find(owner); lit != w.state_ledger.end())
        committed = lit->second.committed;
    if (!w.settle_build_gate)
        return std::max(0.0f, nit->second.treasury - committed);
    const auto cit = w.settle_chest.find(owner);
    const float chest = cit != w.settle_chest.end() ? cit->second : nit->second.treasury;
    const auto wit = w.settle_wage.find(owner);
    const float wage = wit != w.settle_wage.end() ? wit->second : 0.0f;
    return std::max(0.0f, nit->second.treasury - committed - wage - chest);
}

bool owner_holds(const world& w, entity_id owner, entity_id building)
{
    const std::vector<entity_id>* a = assets_of(w, owner);
    return a != nullptr && std::find(a->begin(), a->end(), building) != a->end();
}

entity_id player_actor(const world& w)
{
    // BL-1407: the player acts as its nation, which `player_entity` names.
    return w.player_entity;
}

bool holds_seat(const world& w, entity_id id)
{
    // BL-1899: raw membership of the seat set (world.hpp).
    if (id == null_entity)
        return false;
    if (id == w.player_entity)
        return true;
    return std::find(w.extra_seats.begin(), w.extra_seats.end(), id) != w.extra_seats.end();
}

bool is_rival_held(const world& w, entity_id id)
{
    // BL-1880: empty outside a drop, so this is one empty-range test in every
    // session that never drops.
    return id != null_entity
        && std::binary_search(w.rival_held_seats.begin(), w.rival_held_seats.end(), id);
}

bool is_seated(const world& w, entity_id id)
{
    // BL-1880: a seat held by the rival layer is a rival's to the simulation.
    return holds_seat(w, id) && !is_rival_held(w, id);
}

std::vector<entity_id> seated_nations(const world& w)
{
    std::vector<entity_id> out;
    out.reserve(1 + w.extra_seats.size());
    if (w.player_entity != null_entity && !is_rival_held(w, w.player_entity))
        out.push_back(w.player_entity);
    for (const entity_id s : w.extra_seats)
        if (!is_rival_held(w, s)) // BL-1880
            out.push_back(s);
    return out;
}

// ---------------------------------------------------------------------------
// BL-1882 — per-seat views (world.hpp)
// ---------------------------------------------------------------------------

bool is_extra_seat(const world& w, entity_id id)
{
    return id != null_entity && id != w.player_entity
        && std::find(w.extra_seats.begin(), w.extra_seats.end(), id) != w.extra_seats.end();
}

survey_state seat_survey_default(const world& w, entity_id body)
{
    survey_state s;
    const auto it = w.bodies.find(body);
    if (it != w.bodies.end() && (body == w.home_body || body == w.star_body))
    {
        // init_survey_states' always-known seeding, field for field.
        s.phase           = survey_phase::surveyed;
        s.regions_total   = survey_region_count(it->second.grid_width, it->second.grid_height);
        s.regions_done    = s.regions_total;
        s.ticks_remaining = 0;
    }
    return s;
}

survey_state seat_survey_of(const world& w, entity_id seat, entity_id body)
{
    if (is_extra_seat(w, seat))
    {
        if (const auto vit = w.seat_views.find(seat); vit != w.seat_views.end())
            if (const auto sit = vit->second.survey.find(body); sit != vit->second.survey.end())
                return sit->second;
        return seat_survey_default(w, body);
    }
    const auto it = w.bodies.find(body);
    return it == w.bodies.end() ? survey_state{} : it->second.survey;
}

survey_state* seat_survey_slot(world& w, entity_id seat, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end())
        return nullptr;
    if (!is_extra_seat(w, seat))
        return &it->second.survey;
    auto& m = w.seat_views[seat].survey;
    auto sit = m.find(body);
    if (sit == m.end())
        sit = m.emplace(body, seat_survey_default(w, body)).first;
    return &sit->second;
}

namespace {
const seat_view* view_of(const world& w, entity_id seat)
{
    if (!is_extra_seat(w, seat))
        return nullptr;
    const auto it = w.seat_views.find(seat);
    return it == w.seat_views.end() ? nullptr : &it->second;
}
const seat_view k_empty_seat_view{};
} // namespace

const std::map<entity_id, int>& seat_glimpse_ticks(const world& w, entity_id seat)
{
    if (!is_extra_seat(w, seat))
        return w.body_last_glimpse_tick;
    const seat_view* v = view_of(w, seat);
    return v ? v->glimpse_tick : k_empty_seat_view.glimpse_tick;
}

const std::set<entity_id>& seat_ships_found(const world& w, entity_id seat)
{
    if (!is_extra_seat(w, seat))
        return w.ships_found_by_player;
    const seat_view* v = view_of(w, seat);
    return v ? v->ships_found : k_empty_seat_view.ships_found;
}

const std::vector<trade_flow_pass>& seat_trade_flow(const world& w, entity_id seat)
{
    if (!is_extra_seat(w, seat))
        return w.player_trade_flow;
    const seat_view* v = view_of(w, seat);
    return v ? v->trade_flow : k_empty_seat_view.trade_flow;
}

entity_id champion_of(const world& w, entity_id nation)
{
    if (nation == null_entity)
        return null_entity;
    // The lowest-id SPECIALIST CHARTER at home (BL-1407: generation's record;
    // no corporation exists, and once the charters close no nation has one).
    entity_id best = null_entity;
    for (const auto& [cid, cc] : w.gen_charters)
        if (!cc.is_background && cc.home_nation == nation && (best == null_entity || cid < best))
            best = cid;
    return best;
}

bool is_major_nation(const world& w, entity_id nation)
{
    // BL-1404: majors are a saved fact.
    const auto it = w.nations.find(nation);
    return it != w.nations.end() && it->second.is_major;
}

void mark_majors_from_champions(world& w)
{
    // BL-1404: a pure function of the roster; the per-nation write is keyed, so
    // the unordered walks cannot reach the result.
    std::unordered_set<entity_id> homes;
    for (const auto& [cid, cc] : w.gen_charters) // BL-1407: the specialist charters
        if (!cc.is_background && cc.home_nation != null_entity)
            homes.insert(cc.home_nation);
    for (auto& [nid, nc] : w.nations)
        nc.is_major = homes.count(nid) != 0;
}

entity_id player_nation(const world& w)
{
    // BL-1407 (CONCEPT.md § Player identity): `player_entity` IS the player's
    // nation. Null with no player, or when it names nothing that is a nation.
    return w.nations.find(w.player_entity) != w.nations.end() ? w.player_entity : null_entity;
}

const char* actor_name(const world& w, entity_id id)
{
    const auto nit = w.nations.find(id);
    return nit != w.nations.end() ? nit->second.name.c_str() : nullptr;
}

entity_id body_of_market(const world& w, entity_id market)
{
    if (market == null_entity)
        return null_entity;
    const auto it = w.markets.find(market);
    return it != w.markets.end() ? it->second.body : null_entity;
}

namespace {

/// BL-1899: @p viewer as a nation, the way `player_nation` reads the first seat.
entity_id viewer_nation_of(const world& w, entity_id viewer)
{
    return w.nations.find(viewer) != w.nations.end() ? viewer : null_entity;
}

/// True if the viewer's nation owns a building on `body` (BL-1407: the player
/// IS its nation; BL-1899: whichever seat the client looks from).
bool player_present_on(const world& w, entity_id viewer, entity_id body)
{
    const auto nit = w.nations.find(viewer_nation_of(w, viewer));
    if (nit == w.nations.end())
        return false;
    for (const entity_id bld : nit->second.state_assets)
    {
        const auto bit = w.buildings.find(bld);
        if (bit == w.buildings.end())
            continue;
        const auto tit = w.tiles.find(bit->second.tile);
        if (tit != w.tiles.end() && tit->second.body == body)
            return true;
    }
    return false;
}

/// True if a live player convoy is in transit on a lane touching `body`.
bool player_lane_active_on(const world& w, entity_id viewer, entity_id body)
{
    for (const auto& cv : w.convoys)
    {
        if (cv.corp != viewer) // BL-1407: the player's nation's convoys (BL-1899: the viewer's)
            continue;
        if (body_of_market(w, cv.source_market) == body ||
            body_of_market(w, cv.dest_market) == body)
            return true;
    }
    return false;
}

/// Flat orbital-plane position (AU) of a body — the same projection the supply system
/// uses for lane distance (r*cos(theta), r*sin(theta)); not recursed through parents.
std::pair<float, float> body_pos(const world& w, entity_id id)
{
    const auto it = w.bodies.find(id);
    if (it == w.bodies.end())
        return {0.0f, 0.0f};
    const body_component& bc = it->second;
    return { bc.orbital_radius_au * std::cos(bc.orbital_angle_rad),
             bc.orbital_radius_au * std::sin(bc.orbital_angle_rad) };
}

} // namespace

namespace {

/// BL-1586: the header-only twin of `space_comms_lifts_activity_fog`
/// (space_effects.hpp) for the player's nation. world.cpp links alone in several
/// hand-declared harness targets, so it cannot call into space_effects.cpp; this walks
/// the same asset store.
/// space_effects_harness holds the two equal.
bool player_comms_lift(const world& w, entity_id viewer)
{
    if (w.space_assets.empty())
        return false;
    const entity_id n = viewer_nation_of(w, viewer);
    if (n == null_entity)
        return false;
    for (const auto& [id, a] : w.space_assets)
    {
        (void)id;
        if (a.owner == n && a.cls == space_asset_class::satellite && a.state == space_asset_state::active
            && !solar_storm_satellite_dark(w, a, w.current_econ_tick)) // BL-1605
            return true;
    }
    return false;
}

} // namespace

activity_vis body_activity_visibility(const world& w, entity_id body, int now_tick,
                                      int route_fresh_ticks, int glimpse_fresh_ticks)
{
    // BL-1899: the first seat's view, exactly as before the seat set.
    return body_activity_visibility_for(w, w.player_entity, body, now_tick, route_fresh_ticks,
                                        glimpse_fresh_ticks);
}

activity_vis body_activity_visibility_for(const world& w, entity_id viewer, entity_id body, int now_tick,
                                          int route_fresh_ticks, int glimpse_fresh_ticks)
{
    if (body == null_entity)
        return activity_vis::unknown;

    // Visible: the player's own presence or a live lane — the current, direct feed.
    if (body == w.home_body || player_present_on(w, viewer, body) || player_lane_active_on(w, viewer, body))
        return activity_vis::visible;

    // Otherwise the freshest player route touching this body decides known vs stale.
    bool  have_route = false;
    int   freshest   = 0;
    for (const auto& r : w.trade_routes)
    {
        if (r.corp != viewer)
            continue;
        if (r.body_a != body && r.body_b != body)
            continue;
        if (!have_route || r.last_tick > freshest)
            freshest = r.last_tick;
        have_route = true;
    }

    if (!have_route)
    {
        // No route of its own — but a proximity glimpse (BL-099) may light it faintly. A
        // glimpse never rises above known_stale (a peek, not a data feed) and decays once
        // its freshness window passes.
        // BL-1882: the VIEWER's own glimpses (the first seat's are the old store).
        const std::map<entity_id, int>& glimpses = seat_glimpse_ticks(w, viewer);
        const auto git = glimpses.find(body);
        if (git != glimpses.end() && now_tick - git->second <= glimpse_fresh_ticks)
            return activity_vis::known_stale;
        return activity_vis::unknown;
    }

    // BL-1586 (SPACE_ASSETS.md § Satellites):
    // with an ACTIVE satellite, the activity fog lifts on
    // every market the player trades with — a body its routes reach reads as the
    // live feed, fresh or cold.
    if (player_comms_lift(w, viewer))
        return activity_vis::visible;
    return (now_tick - freshest <= route_fresh_ticks) ? activity_vis::known
                                                      : activity_vis::known_stale;
}

float body_closest_approach_au(const world& w, entity_id body, entity_id lane_a, entity_id lane_b)
{
    constexpr float far_away = std::numeric_limits<float>::max();
    if (body == null_entity || body == lane_a || body == lane_b)
        return far_away;
    if (w.bodies.find(body)   == w.bodies.end() ||
        w.bodies.find(lane_a) == w.bodies.end() ||
        w.bodies.find(lane_b) == w.bodies.end())
        return far_away;

    const auto [px, py] = body_pos(w, body);
    const auto [ax, ay] = body_pos(w, lane_a);
    const auto [bx, by] = body_pos(w, lane_b);

    const float abx  = bx - ax;
    const float aby  = by - ay;
    const float len2 = abx * abx + aby * aby;

    // Project the body onto the segment, clamped to its endpoints; a degenerate segment
    // (coincident endpoints) collapses to the point distance.
    float t = 0.0f;
    if (len2 > 0.0f)
    {
        t = ((px - ax) * abx + (py - ay) * aby) / len2;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const float cx = ax + t * abx;
    const float cy = ay + t * aby;
    const float dx = px - cx;
    const float dy = py - cy;
    return std::sqrt(dx * dx + dy * dy);
}

void record_proximity_glimpses(world& w, entity_id lane_a, entity_id lane_b, int tick, float radius_au)
{
    record_proximity_glimpses_for(w, w.player_entity, lane_a, lane_b, tick, radius_au);
}

void record_proximity_glimpses_for(world& w, entity_id seat, entity_id lane_a, entity_id lane_b, int tick,
                                   float radius_au)
{
    if (lane_a == null_entity || lane_b == null_entity || lane_a == lane_b)
        return;
    // BL-1882: the seat's own store - the first seat's is the old one.
    std::map<entity_id, int>& stamps =
        is_extra_seat(w, seat) ? w.seat_views[seat].glimpse_tick : w.body_last_glimpse_tick;

    for (const auto& entry : w.bodies)
    {
        const entity_id id = entry.first;
        if (id == lane_a || id == lane_b || id == w.star_body)
            continue;
        if (body_closest_approach_au(w, id, lane_a, lane_b) <= radius_au)
            stamps[id] = tick; // latest glimpse wins; tick is monotonic
    }
}
