// Headless save/load round-trip harness (BL-536). No SDL / Lua / ImGui.
//
// Verifies the world-snapshot serialiser against requirement group
// `world-save-snapshot` rows R1-R4 and R6's world half:
//
//   P1  R1  A round trip preserves every serialised field.
//   P2  R1  state_hash agrees across the round trip, at the same tick.
//   P3  R2  A bad magic / bad version / truncated stream is REJECTED, and the
//           destination world is left untouched.
//   P4  R3  Derived caches are cleared on load and rebuild identically.
//   P5  R3  The nation tech state (BL-1273, v47) -- held set, pool, queue --
//           survives exactly; a queue entry outside the tree is refused.
//   P6  R4  A battle round-trips mid-fight and continues on the same RNG stream.
//   P7  R1  Container coverage: every container the canonical world populates is
//           non-empty on the far side, so an omitted section cannot pass vacuously.
//   P8  R1  The containers a fresh world leaves empty, populated by hand.
//   P9      Sprint N3 T2 -- `world::nation_budgets` (format v3): the map
//           round-trips exactly (weights + reserve for two nations, a
//           non-dyadic weight included), an EMPTY map round-trips as empty, and
//           a v2-versioned stream is refused with the destination untouched.
//
// ON THE TWO KINDS OF CHECK IN P1. Byte-equality of a RE-serialisation
// (write -> read -> write, compare the two streams) proves the read and write
// sides agree field for field, and it cannot miss a field the way a hand-written
// comparison walker can. What it CANNOT catch is a container nobody serialises at
// all: omitted from the write, empty after the read, omitted from the re-write,
// bytes equal, bug shipped. P7 is the coverage half that closes that hole, and
// the two are only sound together.
//
// Exits 0 on PASS, non-zero on any failure (naming it). Kept outside src/ so the
// CMake game glob does not pull it into the build.

#include <cmath>
#include "world/campaign_battle.hpp"
#include "world/hard_coded_world.hpp"
#include "world/history_log.hpp"
#include "world/logistics.hpp"
#include "world/market_clearing.hpp"   // BL-1125: market_for_tile across the round trip
#include "world/nation_tech.hpp"     // BL-1273: P5, the nation tech state
#include "world/nation_budget.hpp"
#include "world/space_units.hpp"     // BL-1819: PT, the space design labels
#include "world/spawn_seat.hpp"      // NR-1412: PZ, hand_seat_to_rival / return_seat_to_human
#include "world/survey_system.hpp"   // BL-1882: PX, survey_region_count
#include "world/unit_roster.hpp"   // BL-1748: PK, row_establishment
#include "world/shq.hpp"           // BL-1868: SQ, the SHQ stockpiles
#include "world/world.hpp"
#include "world/orbital_market.hpp"
#include "world/world_save.hpp"
#include "harness_params.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

/// BL-1437 (v60): the obsolete-flips section's bytes — a count, then (id, n, n rows).
std::size_t obsolete_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.roster_obsolete_flips.empty())
            n += 4 + 4 + 2 * nc.roster_obsolete_flips.size();
    return n;
}

/// v61 (refit to a newer type, 2026-10-27): the refit section's bytes — a count, then
/// (id, u16 target, i32 days) for every refitting unit.
std::size_t refit_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        if (unit_refitting(u))
            n += 4 + 2 + 4;
    return n;
}

/// v62 (BL-1427, fronts): the fronts section's bytes — a count and (id, key) for every
/// assigned unit, then a count and (nation, key, u8 order) for every stored order. The
/// stream's last section.
std::size_t fronts_section_bytes(const world& w)
{
    std::size_t n = 4 + 4 + 9 * w.front_orders.size();
    for (const auto& [uid, u] : w.units)
        if (u.front != null_entity)
            n += 4 + 4;
    return n;
}

/// BL-1443 (v63): the attacking-stack section after the fronts — a battle count, then
/// each battle's stack as (count, ids).
std::size_t stack_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const active_battle& b : w.battles)
        n += 4 + 4 * b.attacking_units.size();
    return n;
}

/// BL-1434 (v64): the designs section, the stream's last — three counts, then
/// (id, n, n ids) per designed nation, (id, 3 + 3 variants) per unit off base kit and
/// (id, 3 variants) per muster off base kit.
std::size_t designs_section_bytes(const world& w)
{
    std::size_t n = 12;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.unit_design_kit.empty())
            n += 4 + 4 + 2 * nc.unit_design_kit.size();
    for (const auto& [uid, u] : w.units)
        if (!u.kit.is_base() || !u.refit_kit.is_base())
            n += 4 + 6;
    for (const muster_order& m : w.musters)
        if (!m.kit.is_base())
            n += 4 + 3;
    return n;
}

/// BL-1449 (v65): the air section, the stream's last since — six counts, then a record
/// per wing, superiority entry, reveal, hit-bank entry, air-designed nation and
/// damaged building.
std::size_t air_section_bytes(const world& w)
{
    std::size_t n = 24;
    for (const auto& [wid, wg] : w.wings)
        n += 4 + 4 + 4 + 2 + 16 + 3 + 1 + 4 + 4 * wg.provinces.size();
    n += 12 * w.air_superiority.size() + 8 * w.air_revealed.size() + 12 * w.air_hit_bank.size();
    for (const auto& [nid, nc] : w.nations)
        if (!nc.air_design_kit.empty())
            n += 4 + 4 + 2 * nc.air_design_kit.size();
    for (const auto& [bid, b] : w.buildings)
        if (b.condition_permille != 1000)
            n += 8;
    return n;
}

/// The v66 carried-supplies section (BL-1452): u32 count + 36 bytes a unit off full.
std::size_t supplies_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        if (!unit_supplies_full(u))
            n += 4 + 32;
    return n;
}

int g_failures = 0;

void check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++g_failures;
}

void note(const char* fmt, unsigned long long a)
{
    std::printf("     %s%llu\n", fmt, a);
}

/// Serialise @p w to a string.
std::string to_bytes(const world& w)
{
    std::ostringstream out(std::ios::binary);
    write_world_snapshot(w, out);
    return out.str();
}

/// BL-1340: @p w as a PRE-v53 stream — the tile record before a road was an edge. The
/// base every old-stream row below truncates, since v47-v52 share that record and v53
/// does not.
std::string to_bytes_pre_road_edges(const world& w)
{
    std::ostringstream out(std::ios::binary);
    write_world_snapshot_pre_road_edges(w, out);
    return out.str();
}

/// BL-1407: @p w as a PRE-v56 stream at @p version carrying @p corps as its
/// corporation store — a real v54 / v55 stream for the loader's fold (R2).
std::string to_bytes_legacy(const world& w, const std::map<entity_id, legacy_corp_record>& corps,
                            uint32_t version)
{
    std::ostringstream out(std::ios::binary);
    write_world_snapshot_legacy(w, corps, out, version);
    return out.str();
}

/// The bytes from v125's SHQ section to the end: it, then v128's orbital markets.
std::size_t tail_from_shq(const world& w)
{
    return world_save_shq_section_bytes(w) + world_save_orbital_section_bytes(w) + (world_save_fit_days_section_bytes(w) + world_save_conscript_musters_section_bytes(w)) + world_save_deeds_section_bytes(w); // BL-1968 (v131)
}

/// BL-1920: what a v116..v120 stream lacks of today's - the rockets section and the wider arrays.
std::size_t rocket_bytes(const world& w)
{
    return world_save_rockets_section_bytes(w) + world_save_rocket_width_bytes(w) + world_save_upgrade_sites_section_bytes(w) /* BL-1931 (v124) */ + tail_from_shq(w); // BL-1868: v125 follows
}

/// BL-1868: the rockets section (v122) and every section after it - the upgrade sites (v124) and the SHQ records (v125).
std::size_t tail_from_rockets(const world& w)
{
    return world_save_rockets_section_bytes(w) + world_save_upgrade_sites_section_bytes(w) + tail_from_shq(w);
}

/// Read a snapshot from @p bytes into @p w.
bool from_bytes(const std::string& bytes, world& w)
{
    std::istringstream in(bytes, std::ios::binary);
    return read_world_snapshot(w, in);
}

} // namespace

int main()
{
    // One generation, reused by every phase below -- make_hard_coded_world is
    // the expensive thing in this file by two orders of magnitude, and none of
    // the phases need a second, differently-seeded world.
    generation_report report;
    world w = make_hard_coded_world(no_prehistory(), &report);
    seed_genesis_history(w, report);
    // BL-1407: generation creates no corporation and the v56 stream carries none.
    // The fixture world's CHARTERS (never saved) are what a pre-v56 corporation
    // store is built from for the legacy-stream rows below.
    std::map<entity_id, legacy_corp_record> legacy_corps;
    for (const auto& [cid, ch] : w.gen_charters)
    {
        legacy_corp_record lc;
        lc.name             = ch.name;
        lc.home_nation      = ch.home_nation;
        lc.focus            = ch.focus;
        lc.starting_capital = ch.starting_capital;
        lc.is_background    = ch.is_background;
        legacy_corps[cid]   = lc;
    }

    std::printf("Generated world: %llu tiles, %llu bodies, %llu corps, %llu history entries\n\n",
                (unsigned long long)w.tiles.size(), (unsigned long long)w.bodies.size(),
                (unsigned long long)legacy_corps.size(),
                (unsigned long long)w.history_log.size());

    // BL-613: make the nation record's newest field non-trivial before the round
    // trip, so P1's byte-equality cannot pass over it on an all-zero default (a
    // `no_prehistory()` world may seed every nation's qualification at the
    // floor). Lowest nation id, so the choice cannot ride the unordered layout.
    entity_id qual_nation = null_entity;
    for (const auto& [nid, nc] : w.nations)
        if (qual_nation == null_entity || nid < qual_nation)
            qual_nation = nid;
    if (qual_nation != null_entity)
        w.nations.at(qual_nation).qualification = 0.375f;

    // BL-1101: the world's own recipe band (format v26). A `no_prehistory()`
    // world never runs the Industrialisation fold, so it leaves the field at
    // `any` (byte 0) and P1's byte-equality would pass over a reader that
    // dropped it. Pin it to the value the fold writes on a crossed history.
    w.campaign_band = era_band::industrial;

    // BL-1196 (households consume): the market record's two new arrays, the
    // household bid and fill the growth gate reads before the next clear. A
    // freshly generated world has never cleared, so both are zero everywhere
    // and P1's byte-equality would pass over a reader that dropped them. Pin
    // the lowest market's food slot to distinctive values (bid 12.5, fill 7.25).
    entity_id hh_market = null_entity;
    for (const auto& [mid, mc] : w.markets)
        if (hh_market == null_entity || mid < hh_market)
            hh_market = mid;
    const std::size_t hh_food = static_cast<std::size_t>(resource_type::food_rations);
    if (hh_market != null_entity)
    {
        w.markets.at(hh_market).household_bid[hh_food]  = 12.5f;
        w.markets.at(hh_market).household_fill[hh_food] = 7.25f;
        // BL-1203: the hauler's room fields (world_save_version 36).
        w.markets.at(hh_market).household_weight[hh_food] = 3.375f;
        w.markets.at(hh_market).hauler_want[hh_food]      = 9.625f;
        w.markets.at(hh_market).unposted_bid[hh_food]      = 4.875f; // BL-1227
        w.markets.at(hh_market).unposted_bid_tick[hh_food] = 1234;   // BL-1227

        w.markets.at(hh_market).background_fill[hh_food]     = 5.875f; // BL-1217 G1b R2
        w.markets.at(hh_market).trade_lp_spare               = 6.125f; // v46: rival Marketplace estimate
    }

    // BL-1266 (world_save_version 46): a MANUAL TRADE and a corporation's trade
    // reserve and points, pinned at distinctive values so the round trip is
    // checked by VALUE. The trade names a live corporation and two standing
    // markets (the reader rejects anything else).
    // BL-1407: the trade's owner is a NATION (the lowest id).
    entity_id trade_corp = null_entity, trade_m1 = null_entity, trade_m2 = null_entity;
    for (const auto& [cid, cc] : w.nations)
        if (trade_corp == null_entity || cid < trade_corp)
            trade_corp = cid;
    {
        std::vector<entity_id> mids;
        for (const auto& [mid, mc] : w.markets)
            mids.push_back(mid);
        std::sort(mids.begin(), mids.end());
        if (mids.size() >= 2)
        {
            trade_m1 = mids[0];
            trade_m2 = mids[1];
        }
    }
    if (trade_corp != null_entity && trade_m2 != null_entity)
    {
        w.trades.push_back({ w.allocate_trade_id(), trade_corp, resource_type::steel,
                             trade_m1, trade_m2, 2.625f });
        w.nations.at(trade_corp).trade_reserve = 1.75f; // BL-1407: the v56 nation books
        w.nations.at(trade_corp).trade_points  = 3.125f;
    }

    // BL-614: same treatment for the building record's newest field — the
    // default is 0 everywhere (nothing sets a wage bid yet), so give one
    // building a distinctive bid before the round trip. Lowest building id.
    entity_id bid_building = null_entity;
    for (const auto& [bid, bc] : w.buildings)
        if (bid_building == null_entity || bid < bid_building)
            bid_building = bid;
    if (bid_building != null_entity)
        w.buildings.at(bid_building).wage_bid = 0.4375f;

    // BL-641: `supply_factor_permille` is the OTHER new persistent field in the
    // building record, and it defaults to 1000 on every building in a world whose
    // upkeep rates ship at zero — a uniform column P1's byte-equality would pass
    // over without noticing a misread. Pin the same building to a distinctive
    // value, for the same reason and by the same discipline as the wage bid above.
    if (bid_building != null_entity)
        w.buildings.at(bid_building).supply_factor_permille = 637;

    // BL-631: `ownership_class` is a NEW persistent field in the corp record.
    // A `no_prehistory()` world reaches it through the national-character
    // fallback, which can class a whole world alike — so pin one corp to a
    // distinctive value before the trip, or P1's byte-equality could pass over a
    // uniform column. Lowest corp id, same discipline as the fixtures around it.
    // BL-1407: the ownership class retired with the corporation record.

    // BL-616: decline rides `growth_accumulator` as a NEGATIVE consecutive-
    // failure streak (no new persistent field, no version bump) — so make one
    // centre's accumulator negative before the round trip: a reader that
    // rejected or zero-clamped a negative streak would break byte-equality
    // here. Lowest centre id, same discipline as the two fixtures above.
    entity_id neg_centre = null_entity;
    for (const auto& [cid, pcc] : w.population_centres)
        if (neg_centre == null_entity || cid < neg_centre)
            neg_centre = cid;
    if (neg_centre != null_entity)
        w.population_centres.at(neg_centre).growth_accumulator = -37;

    // BL-624: the razed tier is a NEW persistent field (format v15), default
    // false everywhere at generation — so demote one centre to the razed
    // state before the round trip, in the shape raze_centre leaves it
    // (population 0, scale 1, razed set). Highest centre id, so it never
    // collides with the negative-streak fixture above.
    entity_id razed_centre = null_entity;
    for (const auto& [cid, pcc] : w.population_centres)
        if (razed_centre == null_entity || cid > razed_centre)
            razed_centre = cid;
    if (razed_centre != null_entity && razed_centre != neg_centre)
    {
        auto& pcc      = w.population_centres.at(razed_centre);
        pcc.razed      = true;
        pcc.population = 0;
        pcc.scale      = 1;
    }
    else
        razed_centre = null_entity; // a one-centre world: skip the fixture

    // BL-626: `corporation_component::returns` is a NEW persistent container
    // (format v16), empty at generation because it is apply_budget that fills
    // it -- and this harness never runs the economy. So hand-file a short
    // history on the lowest-id corp, with every field distinct, before the
    // round trip: an empty vector would let P1's byte-equality pass over the
    // whole record. The full behavioural coverage is
    // tools/verify/quarterly_return.cpp; what is owed HERE is the seam.
    // BL-1407: the returns are a NATION's (v56 nation books); the lowest id files.
    entity_id filing_corp = null_entity;
    for (const auto& [cid, cc] : w.nations)
        if (filing_corp == null_entity || cid < filing_corp)
            filing_corp = cid;
    if (filing_corp != null_entity)
    {
        std::vector<quarterly_return>& hist = w.nations.at(filing_corp).returns;
        for (int q = 0; q < 3; ++q)
        {
            const float k = static_cast<float>(q + 1);
            quarterly_return r;
            r.income      = 100.0f * k;
            r.expenditure =  11.0f * k;
            r.maintenance =  12.0f * k;
            r.wages       =  13.0f * k;
            r.interest    =  14.0f * k;
            r.levies      =  15.0f * k;
            r.upkeep      =  16.0f * k;
            r.net         = -19.0f * k;   // signed, so a sign-losing read fails
            r.balance     = 5000.0f - 19.0f * k;
            r.holdings    = static_cast<uint32_t>(q + 2);
            r.book_value  = 250.0f * k;
            r.taxes       = 2.5f * k;              // BL-1407: carried in the v56 books
            r.net        += (q == 1) ? 1.0e-9 : 0.0; // an exact net its f32 slot cannot hold
            hist.push_back(r);
        }
        w.nations.at(filing_corp).refund_unbooked = 12.25f;
        w.nations.at(filing_corp).refund_opening  = 48.5f;
        // BL-1099 (format v27): the firm's origin pair, two int32 at the
        // record's tail after `returns`. Generation stamps them only through
        // the charter walk, which this harness's fixture world never runs, so
        // hand-stamp distinct non-default values on the same corp: the
        // defaults (0 / -1) would let a dropped pair pass P1 unnoticed.
    }

    // world_save_version 41 (propellant routes follow the body's air, Ben
    // 2026-10-09): `body_component::atmosphere`, copied from each body's
    // generated profile. Census first: the generated world must carry BOTH an
    // airless body and one with air, or the copy never ran (every body would
    // sit at the `moderate` default) and P1's byte-equality would pass over a
    // dropped byte on a uniform column.
    int atmos_by_class[4] = {0, 0, 0, 0};
    int airless_bodies = 0, aired_bodies = 0;
    for (const auto& [bid, bc] : w.bodies)
    {
        if (bc.type == body_type::star)
            continue; // no surface, never generated
        ++atmos_by_class[static_cast<int>(bc.atmosphere) & 3];
        if (atmosphere_is_airless(bc.atmosphere)) ++airless_bodies; else ++aired_bodies;
    }
    std::printf("     bodies by atmosphere (star excluded): none %d  thin %d  moderate %d  thick %d"
                "  -> airless %d, with air %d\n",
                atmos_by_class[0], atmos_by_class[1], atmos_by_class[2], atmos_by_class[3],
                airless_bodies, aired_bodies);
    check(airless_bodies > 0 && aired_bodies > 0,
          "P1 v41: the generated world copies each body's atmosphere (an airless body AND one with air)");

    // BL-1404 (v55): MAJORS ARE A SAVED FACT. The legacy roster marks every
    // nation home to a specialist a major; DEMOTE the lowest such nation (its
    // specialist stays, as `reconcile_majors`' TOO MANY leaves it), so the saved
    // fact and the champion derivation DISAGREE on one nation and P1 cannot pass
    // over a reader that re-derived instead of reading.
    entity_id demoted_nation = null_entity;
    int majors_saved = 0;
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major && (demoted_nation == null_entity || nid < demoted_nation))
            demoted_nation = nid;
    if (demoted_nation != null_entity)
        w.nations.at(demoted_nation).is_major = false;
    for (const auto& [nid, nc] : w.nations)
        majors_saved += nc.is_major ? 1 : 0;
    check(demoted_nation != null_entity && majors_saved > 0,
          "P21 the fixture holds a demoted nation with a specialist and at least one major (not vacuous)");

    // -----------------------------------------------------------------------
    // P1 (R1) -- a round trip preserves every serialised field
    // -----------------------------------------------------------------------
    const std::string bytes_once = to_bytes(w);
    note("snapshot bytes: ", (unsigned long long)bytes_once.size());

    world loaded;
    const bool read_ok = from_bytes(bytes_once, loaded);
    check(read_ok, "P1 a freshly written snapshot reads back without rejection");

    const std::string bytes_twice = read_ok ? to_bytes(loaded) : std::string();
    check(read_ok && bytes_once == bytes_twice,
          "P1 re-serialising the loaded world reproduces the snapshot byte for byte");

    // v41: every body's atmosphere survives by VALUE.
    {
        bool same = read_ok && loaded.bodies.size() == w.bodies.size();
        for (const auto& [bid, bc] : w.bodies)
        {
            const auto lit = loaded.bodies.find(bid);
            same = same && lit != loaded.bodies.end() && lit->second.atmosphere == bc.atmosphere;
        }
        check(same, "P1 v41: body_component::atmosphere round-trips by value on every body");
    }

    // BL-613: the qualification fraction survives by VALUE, not just by byte
    // agreement of the two writes.
    if (qual_nation != null_entity)
    {
        const auto nit = loaded.nations.find(qual_nation);
        check(read_ok && nit != loaded.nations.end()
                  && nit->second.qualification == 0.375f,
              "P1 nation qualification (BL-613) round-trips at its written value");
    }

    // BL-1404 (v55): the majors survive by VALUE — the demoted nation stays a
    // minor though it still holds its specialist, and every other major stays one.
    {
        bool same = read_ok && loaded.nations.size() == w.nations.size();
        for (const auto& [nid, nc] : w.nations)
        {
            const auto lit = loaded.nations.find(nid);
            same = same && lit != loaded.nations.end() && lit->second.is_major == nc.is_major
                && is_major_nation(loaded, nid) == nc.is_major;
        }
        check(same && demoted_nation != null_entity && !is_major_nation(loaded, demoted_nation),
              "P21 is_major (BL-1404, v55) round-trips by value; a demoted nation stays a minor");
        check(read_ok && loaded.state_hash(0) == w.state_hash(0),
              "P21 the reloaded world's state_hash (which folds the majors) equals the saved one");
        world flipped = w;
        if (demoted_nation != null_entity)
            flipped.nations.at(demoted_nation).is_major = true;
        check(flipped.state_hash(0) != w.state_hash(0),
              "P21 state_hash sees a major change (the sparse majors fold)");
    }
    // BL-1404: a v54 stream (this one less its majors' section, stamped 54)
    // reads, with the majors DERIVED from the champions — the demoted nation
    // holds a specialist, so it reads back a major, as every v54 world did.
    {
        // BL-1407: a REAL v54 stream (the legacy writer), its corporation store
        // built from the fixture's charters; the loader derives its majors from
        // those specialists before it folds them away.
        const std::string v54 = to_bytes_legacy(w, legacy_corps, k_world_save_version_pre_major);
        world old;
        bool ok = from_bytes(v54, old);
        for (const auto& [nid, nc] : old.nations)
        {
            bool home = false;
            for (const auto& [cid, cc] : legacy_corps)
                home = home || (!cc.is_background && cc.home_nation == nid);
            ok = ok && nc.is_major == home;
        }
        check(ok && demoted_nation != null_entity && is_major_nation(old, demoted_nation),
              "P21 a v54 stream (the v55 prefix) reads, its majors derived from its champions");
        // A v55 stream naming a nation that is not in it is refused whole.
        // A v55 stream (the legacy writer: the majors are its LAST section).
        std::string bad = to_bytes_legacy(w, legacy_corps, k_world_save_version_pre_books);
        if (world_save_major_section_bytes(w) > 4)
        {
            const entity_id ghost = 0x7FFFFFF0u;
            std::memcpy(&bad[bad.size() - sizeof ghost], &ghost, sizeof ghost);
        }
        world sentinel;
        check(world_save_major_section_bytes(w) > 4 && !from_bytes(bad, sentinel) && sentinel.nations.empty(),
              "P21 a majors' section naming no nation in the stream is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // P23 (Ben, 2026-10-24; PRODUCTION.md § Construction is measured in days) --
    // the v57 construction-days section round-trips by value, and a v56 stream
    // reads with each site's days DERIVED from its ticks (x 90).
    {
        world wd = w;
        std::vector<entity_id> bids;
        for (const auto& [bid, b] : wd.buildings) bids.push_back(bid);
        std::sort(bids.begin(), bids.end());
        bool have = bids.size() >= 2;
        if (have)
        {
            building_component& site = wd.buildings.at(bids[0]);
            site.ticks_remaining = 5; site.days_remaining = 150; /* BL-1642: 30-day ticks */ site.build_rate_permille = 600;
            site.build_paid_days = 20; site.build_day_milli = 321; site.construction_progress = 0.0f;
            site.build_credit_paid = 1234.5f; site.build_arrears_milli = 12345; // Ben, 2026-10-25
            building_component& done = wd.buildings.at(bids[1]);
            done.ticks_remaining = 0; done.days_remaining = 0; done.completion_day = 12;
            done.output_share_permille = 500;
            done.build_arrears_milli = 700; // completed owing materials: still owed
            wd.construction_quarter_day = 17;
        }
        const std::string b57 = to_bytes(wd);
        world back;
        bool ok = have && from_bytes(b57, back) && back.construction_quarter_day == 17;
        if (ok)
        {
            const building_component& s2 = back.buildings.at(bids[0]);
            const building_component& d2 = back.buildings.at(bids[1]);
            ok = s2.ticks_remaining == 5 && s2.days_remaining == 150 && s2.build_rate_permille == 600
              && s2.build_paid_days == 20 && s2.build_day_milli == 321
              && d2.completion_day == 12 && d2.output_share_permille == 500
              && s2.build_credit_paid == 1234.5f && s2.build_arrears_milli == 12345 && d2.build_arrears_milli == 700
              && back.state_hash(7) == wd.state_hash(7) && to_bytes(back) == b57;
        }
        check(ok, "P23 v57: a site's days, rate, paid days, sub-day progress, a completion day, "
                  "an output share, credits paid at placement, materials owed and the day cursor round-trip by value (hash and bytes equal)");

        // A v56 stream: the same world less the section. Days derived from ticks.
        world w56 = wd;
        if (have)
        {
            building_component& site = w56.buildings.at(bids[0]);
            site.ticks_remaining = 2; /* BL-1642: two monthly ticks */ site.days_remaining = 0; site.build_rate_permille = 0; site.build_paid_days = 0;
            site.build_day_milli = 0; site.construction_progress = 0.25f; // a quarter of a quarter done
            site.build_credit_paid = 0.0f; site.build_arrears_milli = 0;
            building_component& done = w56.buildings.at(bids[1]);
            done.completion_day = 0; done.output_share_permille = 1000; done.build_arrears_milli = 0;
            w56.construction_quarter_day = 0;
        }
        std::string b56;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_days(w56, o);
            b56 = o.str();
        }
        uint32_t stamped = 0;
        std::memcpy(&stamped, &b56[4], sizeof stamped);
        world old;
        bool ok56 = have && stamped == k_world_save_version_pre_days && from_bytes(b56, old);
        if (ok56)
        {
            const building_component& s3 = old.buildings.at(bids[0]);
            ok56 = s3.ticks_remaining == 2 && s3.days_remaining == 35
                && old.construction_quarter_day == 0;
            for (const auto& [bid, b] : old.buildings)
                ok56 = ok56 && (b.ticks_remaining > 0
                                    ? (b.days_remaining + 29) / 30 == b.ticks_remaining
                                    : b.days_remaining == 0);
        }
        check(ok56, "P23 a v56 stream reads, each site's days derived from its ticks (2 months less "
                    "a quarter of one = 53 days, x2/3 for the v80 build days = 35; BL-1642 30-day ticks), the cursor 0");
        std::size_t rows = 0; // the buildings the v57 section carries
        for (const auto& [bid, b] : wd.buildings)
            rows += canonical_construction_days(b).any() ? 1 : 0;
        // BL-1421 (v58): today's stream carries the unit combat-state section AFTER
        // the days, 4 bytes + 16 a unit, so the days section ends that far from the tail.
        // BL-1435 (v59): the muster section follows it — next id and count, 8 bytes, 22 a row.
        const std::size_t unit_section = 4 + 16 * wd.units.size() + 8 + 22 * wd.musters.size()
                                       + obsolete_section_bytes(wd)  // BL-1437 (v60)
                                       + refit_section_bytes(wd)     // v61
                                       + fronts_section_bytes(wd)    // BL-1427 (v62)
                                       + stack_section_bytes(wd)     // BL-1443 (v63)
                                       + designs_section_bytes(wd)   // BL-1434 (v64)
                                       + air_section_bytes(wd)       // BL-1449 (v65)
                                       + supplies_section_bytes(wd)  // BL-1452 (v66)
                                       + world_save_battle_carry_section_bytes(wd) // BL-1453 (v67)
                                       + world_save_alarm_section_bytes(wd)       // BL-1432 (v68), last
                                       + world_save_war_section_bytes(wd)          // BL-1459 (v69)
                                       + world_save_embargo_section_bytes(wd) + world_save_gen_capital_section_bytes(wd)     // BL-1418 (v70)
                                       + world_save_recruits_section_bytes(wd) + world_save_sea_recruits_section_bytes(wd) + world_save_refusals_section_bytes(wd) /* BL-1480 (v75) */ + world_save_contributors_section_bytes(wd) /* BL-1470 (v77) */ + world_save_occupation_section_bytes(wd) + world_save_defend_section_bytes(wd) + world_save_research_books_section_bytes(wd) + world_save_ships_section_bytes(wd) + world_save_growth_carry_section_bytes(wd) + world_save_ended_section_bytes(wd) + world_save_missile_section_bytes(wd) + world_save_space_tail_bytes_after(80, wd) /* the space merge */ /* BL-1431 (v89) */ /* BL-1502 (v78), last */;    // BL-1463 (v72), last
        check(have && b57.size() == b56.size() + 8 + 36 * rows + unit_section + world_save_kit_goods_bytes(wd) && rows >= 2,
              "P23 v56 is today's stream less the days section (8 bytes + 36 a row) and the unit section");

        // Untrusted: a cursor past the quarter is refused whole.
        std::string bad = b57;
        if (have && b57.size() >= 8 + 36 * rows + unit_section)
        {
            const int32_t past = 91;
            std::memcpy(&bad[b57.size() - unit_section - 8 - 36 * rows], &past, sizeof past);
        }
        world sentinel;
        check(have && !from_bytes(bad, sentinel) && sentinel.buildings.empty(),
              "P23 a cursor past day 30 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // P24 (BL-1421, requirement R6) -- the v58 unit combat state round-trips by
    // value, a v57 stream reads with full readiness and morale, and a value out
    // of range is refused whole.
    // -----------------------------------------------------------------------
    {
        world wu = w;
        std::vector<entity_id> uids;
        for (const auto& [uid, u] : wu.units) uids.push_back(uid);
        std::sort(uids.begin(), uids.end());
        const bool have = !uids.empty();
        if (have)
        {
            unit_component& u = wu.units.at(uids[0]);
            u.establishment      = u.count + 17;
            u.readiness_permille = 333;
            u.morale_permille    = 777;
        }
        const std::string b58 = to_bytes(wu);
        world back;
        bool ok = have && from_bytes(b58, back);
        if (ok)
        {
            const unit_component& r = back.units.at(uids[0]);
            ok = r.establishment == wu.units.at(uids[0]).establishment
              && r.readiness_permille == 333 && r.morale_permille == 777
              && back.state_hash(3) == wu.state_hash(3) && to_bytes(back) == b58;
        }
        check(ok, "P24 a unit's establishment, readiness and morale round-trip by value (hash and bytes equal)");

        std::string b57;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_combat(wu, o);
            b57 = o.str();
        }
        uint32_t stamped = 0;
        std::memcpy(&stamped, &b57[4], sizeof stamped);
        world old;
        bool ok57 = have && stamped == k_world_save_version_pre_combat && from_bytes(b57, old);
        if (ok57)
            for (const auto& [uid, u] : old.units)
                ok57 = ok57 && u.establishment == 0 && u.readiness_permille == 1000
                    && u.morale_permille == 1000;
        check(ok57, "P24 a v57 stream reads, its units with no establishment and full readiness and morale");
        const std::size_t muster_section = 8 + 22 * wu.musters.size() // BL-1435 (v59), after the units
                                         + obsolete_section_bytes(wu)  // BL-1437 (v60)
                                         + refit_section_bytes(wu)     // v61
                                         + fronts_section_bytes(wu)    // BL-1427 (v62)
                                         + stack_section_bytes(wu)     // BL-1443 (v63)
                                         + designs_section_bytes(wu)   // BL-1434 (v64)
                                         + air_section_bytes(wu)       // BL-1449 (v65)
                                         + supplies_section_bytes(wu)  // BL-1452 (v66)
                                         + world_save_battle_carry_section_bytes(wu) // BL-1453 (v67)
                                         + world_save_alarm_section_bytes(wu)       // BL-1432 (v68), last
                                         + world_save_war_section_bytes(wu)          // BL-1459 (v69)
                                         + world_save_embargo_section_bytes(wu) + world_save_gen_capital_section_bytes(wu)     // BL-1418 (v70)
                                         + world_save_recruits_section_bytes(wu) + world_save_sea_recruits_section_bytes(wu) + world_save_refusals_section_bytes(wu) /* BL-1480 (v75) */ + world_save_contributors_section_bytes(wu) /* BL-1470 (v77) */ + world_save_occupation_section_bytes(wu) + world_save_defend_section_bytes(wu) + world_save_research_books_section_bytes(wu) + world_save_ships_section_bytes(wu) + world_save_growth_carry_section_bytes(wu) + world_save_ended_section_bytes(wu) + world_save_missile_section_bytes(wu) + world_save_space_tail_bytes_after(80, wu) /* the space merge */ /* BL-1431 (v89) */ /* BL-1502 (v78), last */;    // BL-1463 (v72), last
        check(have && b58.size() == b57.size() + 4 + 16 * wu.units.size() + muster_section + world_save_kit_goods_bytes(wu),
              "P24 v57 is v58 less its section (4 bytes + 16 a unit)");

        // Untrusted: readiness past 1000 is refused whole. The first row's
        // readiness sits 8 bytes into it (after the id and the establishment).
        std::string bad = b58;
        const std::size_t row0 = b58.size() - muster_section - 16 * wu.units.size();
        if (have)
        {
            const int32_t over = 1001;
            std::memcpy(&bad[row0 + 8], &over, sizeof over);
        }
        world sentinel;
        check(have && !from_bytes(bad, sentinel) && sentinel.units.empty(),
              "P24 a readiness past 1000 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // P22 (BL-1407, requirement R2) -- A REAL v54 STREAM LOADS INTO THE
    // NATION-OWNED WORLD. The legacy writer produces a v54 stream whose
    // corporation store holds firms that OWN buildings, money, a reserve, a unit,
    // a trade and the seat; the loader folds them on read and discards them.
    // -----------------------------------------------------------------------
    {
        // Two nations: the firm's HOME, and the nation whose ground its building
        // stands on (the same nation when the fixture has only one with ground).
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.state_assets.empty())
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        bool built = nids.size() >= 1;
        world legacy_w = w;
        std::map<entity_id, legacy_corp_record> firms;
        entity_id firm_id = null_entity, moved = null_entity, home = null_entity, ground = null_entity;
        entity_id unit_id = null_entity;
        float home_before = 0.0f, home_reserve_before = 0.0f;
        if (built)
        {
            ground = nids.front();
            home   = nids.back();
            // Take the ground nation's first building out of its list: in a v54
            // world a firm, not the nation, held it.
            std::vector<entity_id>& sa = legacy_w.nations.at(ground).state_assets;
            moved = sa.front();
            sa.erase(sa.begin());
            firm_id = legacy_w.create_entity();
            legacy_corp_record lc;
            lc.name          = "Legacy Holdings";
            lc.home_nation   = home;
            lc.balance       = 321.5f;
            lc.trade_reserve = 4.25f;
            lc.is_player     = true;
            lc.assets.push_back(moved);
            firms[firm_id] = lc;
            legacy_w.player_entity = firm_id; // a v54 seat named its corporation
            // A unit the firm raised, with no muster base: it goes home.
            unit_id = legacy_w.create_entity();
            unit_component u{};
            u.owner = firm_id;
            u.count = 7;
            u.position = legacy_w.buildings.at(moved).tile;
            legacy_w.units[unit_id] = u;
            // The firm's trade.
            if (trade_m2 != null_entity)
                legacy_w.trades.push_back({ legacy_w.allocate_trade_id(), firm_id, resource_type::steel,
                                            trade_m1, trade_m2, 1.5f });
            // The returns' books do not exist at v54: clear the nation books the
            // fixture set, so the v54 world is one a v54 build could have written.
            for (auto& [nid, nc] : legacy_w.nations)
            {
                nc.trade_reserve = nc.trade_points = 0.0f;
                nc.refund_unbooked = nc.refund_opening = 0.0f;
                nc.returns.clear();
            }
            home_before         = legacy_w.nations.at(home).treasury;
            home_reserve_before = legacy_w.nations.at(home).trade_reserve;
        }
        const std::string v54 = built ? to_bytes_legacy(legacy_w, firms, k_world_save_version_pre_major)
                                      : std::string();
        world got;
        const bool ok = built && from_bytes(v54, got);
        check(ok, "P22 a real v54 stream with a building-holding corporation reads (BL-1407 R2)");
        if (ok)
        {
            const entity_id ground_now = owner_nation_of(got, moved);
            check(ground_now == ground,
                  "P22 the firm's building joined the nation whose ground it stands on");
            check(got.nations.at(home).treasury == home_before + 321.5f
                      && got.nations.at(home).trade_reserve == home_reserve_before + 4.25f,
                  "P22 the firm's balance and trade reserve went to its home treasury, exactly");
            check(got.units.count(unit_id) == 1 && got.units.at(unit_id).owner == home,
                  "P22 the firm's unit is its home nation's");
            bool trade_ok = true;
            for (const standing_trade& t : got.trades)
                trade_ok = trade_ok && got.nations.count(t.owner) != 0;
            check(trade_ok, "P22 every standing trade is a nation's after the load");
            check(got.player_entity == home,
                  "P22 the v54 seat (a corporation) loads as its home NATION");
            check(is_major_nation(got, home),
                  "P22 the v54 majors are derived from the stream's specialists");
            // A v56 re-save carries none of it: the stream re-reads equal.
            world again;
            check(from_bytes(to_bytes(got), again) && to_bytes(again) == to_bytes(got),
                  "P22 the folded world writes a v56 stream that re-reads byte for byte");
        }
    }

    // BL-1101: the band survives by VALUE — a save opens on the band its world
    // earned, which is the whole reason the field is persisted.
    check(read_ok && loaded.campaign_band == era_band::industrial,
          "P1 world campaign_band (BL-1101) round-trips at its written value");

    // BL-1196: the household bid and fill survive by VALUE (world_save_version 35; first claimed as 32).
    if (hh_market != null_entity)
    {
        const auto mit = loaded.markets.find(hh_market);
        check(read_ok && mit != loaded.markets.end()
                  && mit->second.household_bid[hh_food] == 12.5f
                  && mit->second.household_fill[hh_food] == 7.25f,
              "P1 market household_bid / household_fill (BL-1196) round-trip at their written values");
    }
    if (hh_market != null_entity)
    {
        const auto mit = loaded.markets.find(hh_market);
        check(read_ok && mit != loaded.markets.end()
                  && mit->second.household_weight[hh_food] == 3.375f
                  && mit->second.hauler_want[hh_food] == 9.625f,
              "P1 market household_weight / hauler_want (BL-1203) round-trip at their written values");
    }
    if (hh_market != null_entity)
    {
        const auto mit = loaded.markets.find(hh_market);
        check(read_ok && mit != loaded.markets.end()
                  && mit->second.unposted_bid[hh_food] == 4.875f
                  && mit->second.unposted_bid_tick[hh_food] == 1234,
              "P1 market unposted_bid / unposted_bid_tick (BL-1227, world_save_version 38) round-trip at their written values");
    }
    check(trade_m2 != null_entity && !w.trades.empty(),
          "P1 the fixture holds a manual trade, so the trade rows below are not vacuous (BL-1266)");
    if (trade_m2 != null_entity && !w.trades.empty())
    {
        check(read_ok && loaded.trades.size() == w.trades.size()
                  && loaded.trades.back().id == w.trades.back().id
                  && loaded.trades.back().owner == trade_corp
                  && loaded.trades.back().resource == resource_type::steel
                  && loaded.trades.back().from_market == trade_m1
                  && loaded.trades.back().to_market == trade_m2
                  && loaded.trades.back().points == 2.625f
                  && loaded.next_trade_id == w.next_trade_id,
              "P1 a manual trade (BL-1266, world_save_version 46) round-trips at its written values");
        check(read_ok && loaded.nations.at(trade_corp).trade_reserve == 1.75f
                  && loaded.nations.at(trade_corp).trade_points == 3.125f,
              "P1 a nation's trade_reserve / trade_points (BL-1407, v56 books) round-trip at their written values");

        // A trade naming a market that does not stand cannot have been written
        // (the seam refuses it): the reader refuses the stream whole.
        world orphan = w;
        orphan.trades.back().to_market = entity_id{0x7FFFFFF0u};
        world sink;
        check(!from_bytes(to_bytes(orphan), sink),
              "P1 a manual trade naming no standing market is rejected (BL-1266)");
        world orphan2 = w;
        orphan2.trades.back().owner = entity_id{0x7FFFFFF1u};
        check(!from_bytes(to_bytes(orphan2), sink),
              "P1 a manual trade whose owner is not a nation is rejected (BL-1266 / BL-1407)");
    }
    {
        const auto mit = loaded.markets.find(hh_market);
        check(read_ok && hh_market != null_entity && mit != loaded.markets.end()
                  && mit->second.background_fill[hh_food] == 5.875f,
              "P1 market background_fill (BL-1217 G1b R2, world_save_version 43) round-trips at its written value");
    }

    // BL-614: likewise for the wage bid.
    if (bid_building != null_entity)
    {
        const auto bit = loaded.buildings.find(bid_building);
        check(read_ok && bit != loaded.buildings.end()
                  && bit->second.wage_bid == 0.4375f,
              "P1 building wage_bid (BL-614) round-trips at its written value");
    }

    // BL-641: likewise for the building supply factor.
    if (bid_building != null_entity)
    {
        const auto bit = loaded.buildings.find(bid_building);
        check(read_ok && bit != loaded.buildings.end()
                  && bit->second.supply_factor_permille == 637,
              "P1 building supply_factor_permille (BL-641) round-trips at its written value");
    }

    // BL-626: the filed quarterly returns survive by VALUE, in order, with the
    // signed `net` intact — the field a sign-losing or reordering read would
    // get wrong while still producing an equal-length record.
    if (filing_corp != null_entity)
    {
        const auto cit = loaded.nations.find(filing_corp);
        bool ok = read_ok && cit != loaded.nations.end()
               && cit->second.returns.size() == w.nations.at(filing_corp).returns.size();
        if (ok)
        {
            const auto& want = w.nations.at(filing_corp).returns;
            const auto& got  = cit->second.returns;
            for (std::size_t i = 0; i < want.size() && ok; ++i)
                ok = got[i].income == want[i].income
                  && got[i].expenditure == want[i].expenditure
                  && got[i].maintenance == want[i].maintenance
                  && got[i].wages == want[i].wages && got[i].interest == want[i].interest
                  && got[i].levies == want[i].levies && got[i].upkeep == want[i].upkeep
                  && got[i].net == want[i].net && got[i].balance == want[i].balance
                  && got[i].holdings == want[i].holdings
                  && got[i].book_value == want[i].book_value
                  && got[i].taxes == want[i].taxes;
        }
        check(ok, "P1 a nation's filed quarterly returns (BL-626 / BL-1407, v56 books) round-trip "
                  "by value, in order, the exact double net and the taxes included");
        check(read_ok && cit != loaded.nations.end() && cit->second.refund_unbooked == 12.25f
                  && cit->second.refund_opening == 48.5f,
              "P1 a nation's unbooked refund and its opening (BL-1206 / BL-1407) round-trip");
    }

    // BL-624: the razed centre reloads as the ruin it is — flag, zeroed
    // population and floored scale all by VALUE, and the entity/name/tile
    // records all still present (demotion, not erasure).
    if (razed_centre != null_entity)
    {
        const auto cit = loaded.population_centres.find(razed_centre);
        check(read_ok && cit != loaded.population_centres.end()
                  && cit->second.razed && cit->second.population == 0
                  && cit->second.scale == 1
                  && loaded.population_centre_tile.count(razed_centre) == 1
                  && loaded.population_centre_name.count(razed_centre) == 1,
              "P1 a razed centre (BL-624) round-trips as razed, with entity/name/tile kept");
    }

    // -----------------------------------------------------------------------
    // P2 (R1) -- state_hash agrees, at the same tick
    // -----------------------------------------------------------------------
    // Corroboration, not the assertion: state_hash folds only the fields a TICK
    // may mutate, so on its own it would pass over a dropped body name or a lost
    // province partition. P1 is the assertion; this catches the narrower class of
    // bug where a value round-trips structurally but changes numerically.
    {
        const int tick = 4242;
        const uint64_t before = w.state_hash(tick);
        const uint64_t after  = loaded.state_hash(tick);
        check(before == after, "P2 state_hash agrees across the round trip at the same tick");
        if (before != after)
            std::printf("     before=%016llX after=%016llX\n",
                        (unsigned long long)before, (unsigned long long)after);
    }

    // -----------------------------------------------------------------------
    // P3 (R2) -- a bad stream is rejected AND mutates nothing
    // -----------------------------------------------------------------------
    // The second half is the one worth having. A loader that rejects cleanly but
    // has already half-replaced the caller's world has not rejected at all.
    {
        // A sentinel world the rejected loads are aimed at. If any of them writes
        // through, these fields move.
        world victim;
        victim.player_entity = 12345;
        victim.home_body     = 999;
        victim.next_trade_id = 77;
        const entity_id keep_player = victim.player_entity;
        const entity_id keep_home   = victim.home_body;
        const uint32_t  keep_order  = victim.next_trade_id;

        {
            std::string bad = bytes_once;
            bad[0] = 'X'; // corrupt the magic
            check(!from_bytes(bad, victim), "P3 a wrong magic is rejected");
        }
        {
            std::string bad = bytes_once;
            // The version is the second uint32; bump it past what we accept.
            const uint32_t wrong = world_save_version + 1;
            std::memcpy(&bad[4], &wrong, sizeof wrong);
            check(!from_bytes(bad, victim), "P3 a mismatched version is rejected");
        }
        {
            // BL-1101 (format v26): the band byte sits directly after the
            // allocator cursors — magic (4) + version (4) + three ids (12) +
            // the belt's two floats (8) + four cursors (16) = offset 44. A
            // value past `industrial` cannot have been written, so the reader
            // refuses the whole stream rather than banding the world on a
            // roster nobody authored.
            std::string bad = bytes_once;
            bad[44] = static_cast<char>(static_cast<uint8_t>(era_band::industrial) + 1);
            check(!from_bytes(bad, victim), "P3 an out-of-range campaign_band byte (BL-1101) is rejected");
        }
        {
            // Sprint 16, BL-570: A v4 stream's `condition` records are one
            // field short (no `province`), so a reader that accepted it would
            // misread whatever bytes follow the first law's/embargo's condition
            // as that condition's province id, and every field after it in the
            // same record would shift with it. The whole stream is refused
            // instead -- a v4 save is not migrated, it is rejected, and the
            // destination is not touched.
            // P9..P19 name v4..v14 as refused predecessors; P20 names the
            // immediately-prior format symbolically. DELIBERATELY NOT PINNED TO A
            // LITERAL: two slices each claimed a version in one wave from separate
            // worktrees, so a literal here breaks whichever lands second and would
            // be re-blessed rather than read. What must hold is the property the
            // rows actually rest on -- every literal below is a PAST format, never
            // the current one.
            static_assert(world_save_version > 14,
                          "P9..P19 name v4..v14 as refused predecessors; "
                          "re-read these rows on a bump");
            std::string bad = bytes_once;
            const uint32_t v4 = 4;
            std::memcpy(&bad[4], &v4, sizeof v4);
            check(!from_bytes(bad, victim), "P9 a v4-versioned stream is refused");
        }
        {
            // Sprint 16, BL-571: the IMMEDIATE previous format (BL-570's v5,
            // the version this batch actually released before BL-571 bumped
            // again). A v5 stream's nation record is one w_id short (no
            // capital_tile) -- not a trailing gap but a MID-RECORD one, so a
            // reader that accepted it would misread every field of every
            // nation after the first and everything serialised after
            // `nations` besides. Refused whole, same contract as every prior
            // bump.
            std::string bad = bytes_once;
            const uint32_t v5 = 5;
            std::memcpy(&bad[4], &v5, sizeof v5);
            check(!from_bytes(bad, victim), "P10 a v5-versioned stream is refused");
        }
        {
            // Sprint 16, BL-572: the IMMEDIATE previous format (BL-571's v6,
            // the version this batch released before BL-572 bumped again). A
            // v6 stream simply ENDED where BL-572's trailing section began --
            // not a mid-record misalignment like P10's, but the read still
            // must not accept a stream shorter than the reader expects.
            // Refused whole, same contract as every prior bump. (BL-572's
            // payload was later torn out by cc88997c; this row asserts the
            // VERSION contract, which is unaffected.)
            std::string bad = bytes_once;
            const uint32_t v6 = 6;
            std::memcpy(&bad[4], &v6, sizeof v6);
            check(!from_bytes(bad, victim), "P11 a v6-versioned stream is refused");
        }
        {
            // Sprint 16, BL-573: the IMMEDIATE previous format (BL-572's v7,
            // the version this batch released before BL-573 bumped again). A
            // v7 stream simply ENDED where BL-573's trailing section began --
            // same shape as P11 one bump up. Refused whole, same contract as
            // every prior bump. Torn out by cc88997c, same note as P11.
            std::string bad = bytes_once;
            const uint32_t v7 = 7;
            std::memcpy(&bad[4], &v7, sizeof v7);
            check(!from_bytes(bad, victim), "P12 a v7-versioned stream is refused");
        }
        {
            // BL-585: the IMMEDIATE previous format (Sprint 16's v8, the
            // version this batch released before BL-585 bumped again). A v8
            // stream's per-resource arrays are `resource_count`=38 long; a v9
            // reader expects 42 -- not a trailing gap or a mid-record shift
            // like the rows above, but every per-resource array in the WHOLE
            // stream reading four fields short of what follows. Refused
            // whole, same contract as every prior bump.
            std::string bad = bytes_once;
            const uint32_t v8 = 8;
            std::memcpy(&bad[4], &v8, sizeof v8);
            check(!from_bytes(bad, victim), "P13 a v8-versioned stream is refused");
        }
        {
            // BL-586 slice 2: the IMMEDIATE previous format (BL-585's v9, the
            // version this batch released before this slice bumped again). A
            // v9 stream's per-resource arrays are `resource_count`=42 long; a
            // v10 reader expects 47 -- the same structural class of move as
            // P13's v8/v9 gap, not a trailing gap or a mid-record shift.
            // Refused whole, same contract as every prior bump.
            std::string bad = bytes_once;
            const uint32_t v9 = 9;
            std::memcpy(&bad[4], &v9, sizeof v9);
            check(!from_bytes(bad, victim), "P14 a v9-versioned stream is refused");
        }
        {
            // v10 (BL-586 slice 2) is refused twice over after this wave: it has
            // no `land_use` section (BL-612 -- the bytes where v11+ expects it
            // read as the nation store's count) AND its nation record is one
            // w_f32 short of `qualification` (BL-613). Either alone misaligns
            // everything downstream. Refused whole, same contract as every
            // prior bump.
            std::string bad = bytes_once;
            const uint32_t v10 = 10;
            std::memcpy(&bad[4], &v10, sizeof v10);
            check(!from_bytes(bad, victim), "P15 a v10-versioned stream is refused");
        }
        {
            // v11 (BL-612's intermediate shape, this wave) still lacks the
            // province_anchor centre field (BL-611), the nation qualification
            // (BL-613) and the building wage_bid (BL-614) -- mid-record gaps
            // all three. Refused whole, same contract as every prior bump.
            // Refused whole, same contract as every prior bump.
            std::string bad = bytes_once;
            const uint32_t v11 = 11;
            std::memcpy(&bad[4], &v11, sizeof v11);
            check(!from_bytes(bad, victim), "P16 a v11-versioned stream is refused");
        }
        {
            // v12 (BL-611's intermediate shape, this wave) predates BL-613's
            // nation qualification and BL-614's building wage_bid -- both
            // mid-record gaps. Refused whole. (BL-613/BL-614 were numbered
            // 11/12 on their own branch; renumbered to 13/14 at integration.)
            std::string bad = bytes_once;
            const uint32_t v12 = 12;
            std::memcpy(&bad[4], &v12, sizeof v12);
            check(!from_bytes(bad, victim), "P17 a v12-versioned stream is refused");
        }
        {
            // v13 (BL-613's renumbered intermediate) still lacks wage_bid in
            // the building record -- one w_f32 short, mid-record. Refused
            // whole, same contract as every prior bump.
            std::string bad = bytes_once;
            const uint32_t v13 = 13;
            std::memcpy(&bad[4], &v13, sizeof v13);
            check(!from_bytes(bad, victim), "P18 a v13-versioned stream is refused");
        }
        {
            // v14 (the pre-BL-624 release format) still lacks the razed flag
            // in the population-centre record -- one w_int short, mid-record.
            // Refused whole, same contract as every prior bump.
            std::string bad = bytes_once;
            const uint32_t v14 = 14;
            std::memcpy(&bad[4], &v14, sizeof v14);
            check(!from_bytes(bad, victim), "P19 a v14-versioned stream is refused");
        }
        {
            // P19b -- v15, the last ACTUALLY RELEASED format, and the coverage
            // hole Sprint 20 wave 1's version stack opened: P19 pins 14 and P20
            // names `world_save_version - 1` (16 after the stack), so without
            // this row nothing asserts the one format real saves on disk carry.
            // A v15 corp record lacks BOTH of wave 1's additions -- no
            // `ownership_class` byte after `focus`, no `returns` run after
            // `produced_ever`. Refused whole.
            std::string bad = bytes_once;
            const uint32_t v15 = 15;
            std::memcpy(&bad[4], &v15, sizeof v15);
            check(!from_bytes(bad, victim), "P19b a v15-versioned stream is refused");
        }
        {
            // P20 (R5) -- the IMMEDIATELY PRIOR format, named through the constant
            // rather than by number. Sprint 20 wave 1 put TWO changes in the corp
            // record and this one row covers both:
            //   BL-631: `ownership_class`, one enum byte after `focus` -- a
            //     MID-RECORD gap, so a reader that accepted an older stream would
            //     misread starting_capital / balance / is_player / is_background in
            //     every corp, and everything serialised after `corporations` besides.
            //   BL-626: `returns`, a count-prefixed run after `produced_ever` -- an
            //     older corp record simply ENDS there, so every container written
            //     after the corporations reads misaligned from the first one onward.
            // Refused whole, same strict-equality contract as every prior bump.
            //
            // SYMBOLIC ON PURPOSE. Two slices claimed a version from separate
            // worktrees in one wave; a literal here would have had to be re-pinned
            // at the integration merge, which makes the check the thing that gets
            // re-blessed. `world_save_version - 1` is true of whatever number the
            // stack settles on -- and it is why this merge cost no assertion.
            //
            // BL-1296 (v48): v47 is a STRICT PREFIX of v48 — state industry is
            // v48's trailing section and nothing else moved — so v47 is the one
            // predecessor still read (`k_world_save_version_pre_state`; the
            // envelope's prefix-compatible precedent). The newest REFUSED prior
            // format is therefore the one before it; P20b reads the v47 prefix.
            std::string bad = bytes_once;
            const uint32_t prev = k_world_save_version_pre_state - 1u;
            std::memcpy(&bad[4], &prev, sizeof prev);
            check(!from_bytes(bad, victim),
                  "P20 a stream at the newest unread prior version is refused");
        }
        // BL-1340 (v53) -- THE BASE OF EVERY OLD-STREAM ROW BELOW. Until v53 every
        // bump was a trailing section, so an older stream was the current one truncated
        // and relabelled. v53 widened the TILE RECORD (one road tier a tile became a
        // six-side mask), so a relabelled v53 stream is not a v47 stream at all: its tile
        // records are two bytes wider than a v47 reader expects. The pre-edge writer
        // (`write_world_snapshot_pre_road_edges`, verification-only) produces the v52
        // shape, which IS the shape v47-v52 share, and the trailing-section truncation
        // then works exactly as it always did off that base.
        const std::string pre_edge_once = to_bytes_pre_road_edges(w);
        {
            // P20b (BL-1296) -- the v47 stream: this v48 stream less its
            // state-industry section (a world with none writes two empty
            // counts, 8 bytes), stamped 47. It reads, as a world with no state
            // industry. Its own destination, so P3's untouched victim stays so.
            // BL-1255 (v49): the rail section follows it (a world with no rail
            // writes three empty counts, 12 more bytes), so the v47 prefix is 20 short.
            // BL-1309 (v50) and BL-1327 (v51) each add one more empty count after
            // it (share rules, space assets): 28 bytes in all. The reader ignores
            // trailing bytes, so a stale count here still "passed" -- it is exact now.
            // BL-1335 (v52): plus the tax section (count + 9 bytes a moved nation).
            // INTEGRATION (sprints 55 + 56): sliced off the PRE-EDGE stream, and with no
            // exact-net tail subtracted - that writer writes at v52 and the net section is
            // written only at `world_save_version`, so this stream ends before it.
            // BL-1407: every generated building is its nation's, so the v47 row
            // writes a copy whose nations hold none (a v47 world had no state
            // industry), keeping the 8-byte empty section the slice assumes.
            world stateless = w;
            for (auto& [nid, nc] : stateless.nations)
                nc.state_assets.clear();
            const std::string stateless_pre_edge = to_bytes_pre_road_edges(stateless);
            std::string v47 = stateless_pre_edge.substr(0, stateless_pre_edge.size() - 7 * sizeof(uint32_t)
                                                          - (world_save_tax_section_bytes(stateless)));
            const uint32_t pre = k_world_save_version_pre_state;
            std::memcpy(&v47[4], &pre, sizeof pre);
            world old;
            bool none = true;
            for (const auto& [nid, nc] : stateless.nations) // the copy holds none (8-byte section)
                none = none && nc.state_assets.empty();
            none = none && from_bytes(v47, old);
            for (const auto& [nid, nc] : old.nations)
                none = none && nc.state_assets.empty();
            check(none, "P20b a v47 stream (the v48 prefix) reads, with no state industry");
        }
        {
            // P20c (BL-1255) -- the v48 stream: this v49 stream less its rail
            // section (a world with no rail writes three empty counts, 12 bytes),
            // stamped 48. It reads, as a world with no rail. (+2 empty counts:
            // the v50 share rules and the v51 space assets.)
            // INTEGRATION (sprints 55 + 56): sliced off the PRE-EDGE stream, and with no
            // exact-net tail subtracted - that writer writes at v52 and the net section is
            // written only at `world_save_version`, so this stream ends before it.
            std::string v48 = pre_edge_once.substr(0, pre_edge_once.size() - 5 * sizeof(uint32_t)
                                                          - (world_save_tax_section_bytes(w))); // + BL-1335's v52 tax section
            const uint32_t pre = k_world_save_version_pre_rail;
            std::memcpy(&v48[4], &pre, sizeof pre);
            world old;
            const bool ok48 = w.rail_track.empty() && from_bytes(v48, old) && old.rail_track.empty();
            check(ok48, "P20c a v48 stream (the v49 prefix) reads, with no rail");
        }
        {
            // Truncated mid-way through the tile store -- far enough in that a
            // naive reader would already have replaced several containers.
            const std::string bad = bytes_once.substr(0, bytes_once.size() / 2);
            check(!from_bytes(bad, victim), "P3 a truncated stream is rejected");
        }
        {
            check(!from_bytes(std::string(), victim), "P3 an empty stream is rejected");
        }

        check(victim.player_entity == keep_player && victim.home_body == keep_home
                  && victim.next_trade_id == keep_order && victim.tiles.empty()
                  && victim.bodies.empty(),
              "P3 every rejected load left the destination world untouched");
        check(victim.nations.empty() && victim.nation_budgets.empty()
                  && victim.province_holder.empty(),
              "P9 the v4 refusal left nations, nation_budgets and province_holder untouched");
    }

    // -----------------------------------------------------------------------
    // P4 (R3) -- derived caches are cleared on load and rebuild identically
    // -----------------------------------------------------------------------
    {
        check(loaded.body_tile_index.empty() && loaded.astar_cost_cache.empty()
                  && loaded.body_reach_cost.empty() && loaded.body_market_index.empty()
                  && loaded.body_market_index_count == 0
                  && loaded.body_market_index_cursor == 0,
              "P4 the loaded world starts with every derived cache cleared");

        check(loaded.ai_decisions.entries.empty() && loaded.ai_decisions.total == 0,
              "P4 the AI decision ring is not resurrected across a load");

        // Rebuild the two expensive ones on both sides and compare. `w`'s caches
        // may already be warm from generation, so clear it the same way a load
        // does -- otherwise this would compare a warm cache against a cold one
        // and prove nothing about the rebuild.
        world fresh_side = w;
        clear_derived_state(fresh_side);

        const entity_id home = loaded.home_body;
        const std::vector<entity_id>& grid_a = body_tile_grid(fresh_side, home);
        const std::vector<entity_id>& grid_b = body_tile_grid(loaded, home);
        check(grid_a == grid_b, "P4 body_tile_index rebuilds to identical contents");

        const std::vector<float>& reach_a = body_reach_field(fresh_side, home);
        const std::vector<float>& reach_b = body_reach_field(loaded, home);
        check(reach_a == reach_b, "P4 body_reach_cost rebuilds to identical contents");
        note("home reach field cells: ", (unsigned long long)reach_b.size());
    }

    // -----------------------------------------------------------------------
    // P5 (R3) -- the nation tech state round-trips (BL-1273, format v47)
    // -----------------------------------------------------------------------
    // Replaces the BL-536 corp_modifiers ORDER row: corp_modifiers and the
    // per-corp earned set retired with the four tech gates (NR-1022). Built
    // rather than found: a freshly generated world has researched nothing.
    // Two nations, each with a held set, a pool (the head's in-progress
    // remainder) and a queue filled through `enqueue_node` itself; a third
    // nation left absent must stay absent.
    {
        world m = w;
        std::vector<entity_id> nids;
        for (const auto& kv : m.nations)
            nids.push_back(kv.first);
        std::sort(nids.begin(), nids.end());
        check(nids.size() >= 2, "P5 the canonical world has two nations to carry tech state");
        if (nids.size() >= 2)
        {
            const entity_id a = nids[0];
            const entity_id b = nids[1];
            nation_tech_state& sa = m.nation_tech[a];
            // BL-1712: the trim left the Extraction major three nodes from the root
            // (T1, A1, A), so A holds two Energy nodes and queues that whole path.
            sa.held.set(static_cast<std::size_t>(io::dg::find_node("DG-PR-EN-T1")));
            sa.held.set(static_cast<std::size_t>(io::dg::find_node("DG-PR-EN-A1")));
            sa.pool_milli = 137250;
            enqueue_node(m, a, io::dg::find_node("DG-PR-EX-A"));
            enqueue_node(m, b, io::dg::find_node("DG-NE-AC-C"));
            m.nation_tech[b].pool_milli = 333; // a third of an RP, held exactly

            world back;
            const bool ok = from_bytes(to_bytes(m), back);
            check(ok, "P5 a world carrying nation tech state round-trips");
            bool same = ok && back.nation_tech.size() == m.nation_tech.size();
            if (same)
                for (const auto& [nid, st] : m.nation_tech)
                {
                    const auto it = back.nation_tech.find(nid);
                    same = same && it != back.nation_tech.end() && it->second.held == st.held
                        && it->second.pool_milli == st.pool_milli && it->second.queue == st.queue;
                }
            check(same, "P5 held set, pool and queue survive the load exactly, per nation");
            check(ok && !back.nation_tech.at(b).queue.empty()
                      && back.nation_tech.at(a).queue.size() == 3,
                  "P5 the queues are not vacuous (T1, A1, then the major; B's path)");
            std::printf("     nation %u: held %zu, pool %lld milli-RP, queue %zu | nation %u: queue %zu\n",
                        (unsigned)a, m.nation_tech.at(a).held.count(), static_cast<long long>(m.nation_tech.at(a).pool_milli),
                        m.nation_tech.at(a).queue.size(), (unsigned)b,
                        m.nation_tech.at(b).queue.size());

            // THE QUEST TRIM (Ben, 2026-12-28): a save written while the tree held 135 nodes (132, then this line's three conscript techs)
            // loads with every technology it still has, its cut quests dropped. The stream is
            // today's with each tech record rewritten as that build wrote it (layout 1).
            {
                constexpr uint16_t gone[] = {45, 56, 76, 89, 125, 131};
                const auto old_index = [&](uint16_t n) {
                    for (const uint16_t g : gone) n = static_cast<uint16_t>(n + (g <= n ? 1 : 0));
                    return n;
                };
                const auto record = [](const nation_tech_state& st, uint32_t count, uint32_t layout,
                                       const std::vector<uint16_t>& held, const std::vector<uint16_t>& queue) {
                    std::string o;
                    const auto put = [&o](const auto& v) { o.append(reinterpret_cast<const char*>(&v), sizeof v); };
                    put(static_cast<int64_t>(st.pool_milli));
                    put(static_cast<uint32_t>(count | (layout << 16)));
                    std::vector<uint32_t> words((count + 31) / 32, 0u);
                    for (const uint16_t h : held) words[h / 32] |= 1u << (h % 32);
                    for (const uint32_t v : words) put(v);
                    put(static_cast<uint32_t>(queue.size()));
                    for (const uint16_t q : queue) put(q);
                    return o;
                };
                world full = m;
                // Every node after the last cut index must move, so A also holds the tree's last one.
                full.nation_tech[a].held.set(static_cast<std::size_t>(io::dg::node_count - 1));
                std::string bytes = to_bytes(full);
                int rewritten = 0;
                for (const auto& [nid, st] : full.nation_tech)
                {
                    std::vector<uint16_t> held, held_old, queue_old;
                    for (uint16_t n = 0; n < io::dg::node_count; ++n)
                        if (st.held.test(n)) { held.push_back(n); held_old.push_back(old_index(n)); }
                    for (const uint16_t q : st.queue) queue_old.push_back(old_index(q));
                    if (nid == a)
                    {
                        held_old.push_back(76);                         // a cut quest held
                        queue_old.insert(queue_old.begin(), uint16_t{56}); // and one queued at the head
                    }
                    const std::string now = record(st, static_cast<uint32_t>(io::dg::node_count), 2, held, st.queue);
                    const std::string was = record(st, 135, 1, held_old, queue_old);
                    const std::size_t at = bytes.find(now);
                    if (at == std::string::npos || bytes.find(now, at + 1) != std::string::npos) continue;
                    bytes.replace(at, now.size(), was);
                    ++rewritten;
                }
                world older;
                const bool read = rewritten == static_cast<int>(full.nation_tech.size()) && from_bytes(bytes, older);
                bool kept = read && older.nation_tech.size() == full.nation_tech.size();
                if (kept)
                    for (const auto& [nid, st] : full.nation_tech)
                        kept = kept && older.nation_tech.at(nid).held == st.held && older.nation_tech.at(nid).queue == st.queue
                            && older.nation_tech.at(nid).pool_milli == st.pool_milli;
                std::printf("     quest trim: %d of %zu tech records rewritten as the 135-node build's\n",
                            rewritten, full.nation_tech.size());
                check(read, "P5b a save from before the quest trim loads");
                check(kept, "P5b ...with its technologies, queue and pool intact, and the cut quests gone");
            }

            // A corrupt queue entry (an index past the tree) refuses the stream
            // whole and leaves the destination untouched.
            world bad = m;
            bad.nation_tech[a].queue.push_back(static_cast<uint16_t>(io::dg::node_count));
            world dest = w;
            const uint64_t before = dest.state_hash(0);
            check(!from_bytes(to_bytes(bad), dest) && dest.state_hash(0) == before,
                  "P5 a queue entry outside the tree refuses the stream, destination untouched");
        }
    }

    // -----------------------------------------------------------------------
    // P6 (R4) -- a battle round-trips mid-fight and continues on the same stream
    // -----------------------------------------------------------------------
    // world.hpp said of `battles`: "NOT SERIALISED, deliberately... a save taken
    // mid-battle therefore drops the fight - acceptable while nothing can save
    // mid-tick, and the thing to revisit first if that changes." It changed
    // (Ben, 2026-08-22). This is the row that proves the revisit landed.
    {
        world b = w;

        campaign_battle_identity id;
        id.attacker   = 11;
        id.defender   = 22;
        id.tile       = 777; // the defended tile (BL-1443)
        id.tick       = 900;
        id.world_seed = 4242;

        // BL-1421: the round fights combatants built from units each tick; the
        // saved battle carries the stream and the strength reading, and these
        // vectors stand in for the units on both sides of the load.
        auto combatant = [](entity_id u, land_class c, int men) {
            land_combatant x; x.unit = u; x.men = men; x.stats = land_class_stats(c); return x;
        };
        std::vector<land_combatant> att = { combatant(101, land_class::infantry, 400),
                                            combatant(102, land_class::light_armour, 120) };
        std::vector<land_combatant> def = { combatant(201, land_class::infantry, 350) };

        active_battle ab;
        ab.tile           = id.tile; // the identity: the defended tile (world_save_version 63)
        ab.province       = 7;       // derived at open; carried in the record's province slot
        ab.attacker       = id.attacker;
        ab.defender       = id.defender;
        ab.attacker_units = { 101, 102 };
        ab.defender_units = { 201 };
        ab.ground_tile    = 777; // BL-1145 review (world_save_version 30): the ground, stored at open
        ab.attacking_units = { 101 }; // BL-1443 (v63): the stack whose march made the attack
        ab.state = begin_campaign_battle(id, att, def, terrain_substrate::sedimentary,
                                         terrain_cover::grass, 150u, terrain_landform::plains);

        // Fight a round or two so the save is taken MID-fight, with the stream
        // already advanced -- a battle saved before its first round would not
        // test the thing this row is about.
        step_campaign_battle(ab.state, att, def);
        check(ab.state.end == campaign_battle_end::in_progress,
              "P6 the test battle is still in progress when the snapshot is taken");
        note("rng_state at save: ", (unsigned long long)ab.state.rng_state);

        b.battles.push_back(ab);

        world after;
        const bool ok = from_bytes(to_bytes(b), after);
        check(ok, "P6 a world carrying an in-progress battle round-trips");
        check(ok && after.battles.size() == 1, "P6 the battle survives the load");

        if (ok && after.battles.size() == 1)
        {
            const active_battle& r = after.battles[0];
            check(r.tile == ab.tile && r.province == ab.province && r.attacker == ab.attacker
                      && r.defender == ab.defender && r.attacker_units == ab.attacker_units
                      && r.defender_units == ab.defender_units,
                  "P6 the battle's identity and unit membership survive");
            check(r.ground_tile == ab.ground_tile,
                  "P6 the battle's ground tile survives (BL-1145 review, world_save_version 30)");
            check(r.attacking_units == ab.attacking_units,
                  "P6 the battle's attacking stack survives (BL-1443, world_save_version 63)");
            check(r.state.rng_state == ab.state.rng_state
                      && r.state.stream_seed == ab.state.stream_seed
                      && r.state.rounds_fought == ab.state.rounds_fought,
                  "P6 the RNG stream position and round count survive");

            // Continue both to conclusion. If the stream really was restored,
            // the two fights end identically -- same rounds, same losses.
            campaign_battle_state live  = ab.state;
            campaign_battle_state saved = after.battles[0].state;
            std::vector<land_combatant> la = att, ld = def, sa = att, sd = def;
            while (step_campaign_battle(live, la, ld)) {}
            while (step_campaign_battle(saved, sa, sd)) {}

            const campaign_battle_outcome ol = campaign_battle_result(live);
            const campaign_battle_outcome os = campaign_battle_result(saved);
            check(ol.end == os.end && ol.result == os.result
                      && ol.rounds_fought == os.rounds_fought
                      && ol.attacker_losses_permille == os.attacker_losses_permille
                      && ol.defender_losses_permille == os.defender_losses_permille,
                  "P6 continuing the LOADED battle produces the same outcome as continuing the live one");
            std::printf("     both fights: %d rounds, attacker -%d permille, defender -%d permille\n",
                        os.rounds_fought, os.attacker_losses_permille, os.defender_losses_permille);
        }
    }

    // -----------------------------------------------------------------------
    // P7 (R1) -- container coverage, so P1 cannot pass vacuously
    // -----------------------------------------------------------------------
    // Every container the CANONICAL world actually populates must be non-empty on
    // the far side. A container this world leaves empty is reported rather than
    // asserted -- an honest "not covered here" beats a check that always passes.
    {
        struct row { const char* name; std::size_t before; std::size_t after; };
        const std::vector<row> rows = {
            { "bodies", w.bodies.size(), loaded.bodies.size() },
            { "tiles", w.tiles.size(), loaded.tiles.size() },
            { "buildings", w.buildings.size(), loaded.buildings.size() },
            { "stockpiles", w.stockpiles.size(), loaded.stockpiles.size() },
            { "markets", w.markets.size(), loaded.markets.size() },
            { "units", w.units.size(), loaded.units.size() },
            { "population_centres", w.population_centres.size(), loaded.population_centres.size() },
            { "population_centre_tile", w.population_centre_tile.size(), loaded.population_centre_tile.size() },
            { "population_centre_name", w.population_centre_name.size(), loaded.population_centre_name.size() },
            { "land_use", w.land_use.size(), loaded.land_use.size() },
            { "nations", w.nations.size(), loaded.nations.size() },
            { "nation_budgets", w.nation_budgets.size(), loaded.nation_budgets.size() },
            { "tile_to_nation", w.tile_to_nation.size(), loaded.tile_to_nation.size() },
            // BL-1407: `corporations` is deleted with the type; nothing to cover.

            { "workforce_supply_overrides", w.workforce_supply_overrides.size(), loaded.workforce_supply_overrides.size() },
            { "sentiment", w.sentiment.pairs.size(), loaded.sentiment.pairs.size() },
            { "convoys", w.convoys.size(), loaded.convoys.size() },
            { "trade_routes", w.trade_routes.size(), loaded.trade_routes.size() },
            { "body_last_glimpse_tick", w.body_last_glimpse_tick.size(), loaded.body_last_glimpse_tick.size() },
            { "trades", w.trades.size(), loaded.trades.size() },
            { "procurement_quotes", w.procurement_quotes.size(), loaded.procurement_quotes.size() },
            { "procurement_contracts", w.procurement_contracts.size(), loaded.procurement_contracts.size() },
            { "nation_embargoes", w.nation_embargoes.size(), loaded.nation_embargoes.size() }, // BL-1418
            { "corp_hostile_pairs", w.corp_hostile_pairs.size(), loaded.corp_hostile_pairs.size() },
            { "corp_friend_pairs", w.corp_friend_pairs.size(), loaded.corp_friend_pairs.size() },
            { "corp_friend_offers", w.corp_friend_offers.size(), loaded.corp_friend_offers.size() },
            { "nation_tech", w.nation_tech.size(), loaded.nation_tech.size() }, // BL-1273
            { "laws", w.laws.size(), loaded.laws.size() },
            { "battles", w.battles.size(), loaded.battles.size() },
            { "history_log", w.history_log.size(), loaded.history_log.size() },
            { "provinces", w.provinces.provinces.size(), loaded.provinces.provinces.size() },
            { "provinces.tile_province", w.provinces.tile_province.size(), loaded.provinces.tile_province.size() },
            { "exchanges", w.exchanges.size(), loaded.exchanges.size() },
            { "folded_markets", w.folded_markets.size(), loaded.folded_markets.size() }, // BL-1125
        };

        bool all_match = true;
        int  covered = 0, vacuous = 0;
        std::printf("\n  container                      generated     loaded\n");
        for (const row& r : rows)
        {
            const bool same = r.before == r.after;
            all_match = all_match && same;
            if (r.before == 0)
                ++vacuous;
            else
                ++covered;
            std::printf("  %-28s %10llu %10llu%s%s\n", r.name,
                        (unsigned long long)r.before, (unsigned long long)r.after,
                        same ? "" : "   <-- MISMATCH", r.before == 0 ? "   (empty here)" : "");
        }
        std::printf("\n");
        check(all_match, "P7 every container has the same element count after the round trip");
        std::printf("     %d container(s) genuinely covered, %d empty in this world\n",
                    covered, vacuous);

        // The well-known entities and the id counters are single fields rather
        // than containers, and a snapshot that lost one would still pass P7's
        // table -- so they are named here explicitly.
        check(loaded.player_entity == w.player_entity && loaded.star_body == w.star_body
                  && loaded.home_body == w.home_body,
              "P7 the well-known entities survive");

        // BL-1125: the fold map is routing state, so the round trip must route
        // every tile to the same market it routed to before the save.
        {
            std::size_t tiles = 0, differ = 0;
            for (const auto& [tid, tc] : w.tiles)
            {
                ++tiles;
                if (market_for_tile(w, tid) != market_for_tile(loaded, tid)) ++differ;
            }
            std::printf("     fold map: %zu folded market(s); %zu of %zu tiles route differently after the load\n",
                        w.folded_markets.size(), differ, tiles);
            // BL-1847 (Ben, 2026-12-07): a fold writes no record, so a world built
            // now holds none; an older save's records are round-tripped by
            // market_fold_fixture F9. The routing row below still checks every tile.
            check(w.folded_markets.empty(),
                  "P7 a world built now holds no fold records (a folded centre pulls nothing)");
            check(differ == 0 && loaded.folded_markets.size() == w.folded_markets.size()
                      && loaded.folded_markets == w.folded_markets,
                  "P7 every tile routes to the same market after the round trip (the fold map survives)");
        }
        check(loaded.next_entity_id() == w.next_entity_id()
                  && loaded.next_convoy_id == w.next_convoy_id
                  && loaded.next_trade_id == w.next_trade_id
                  && loaded.next_procurement_id == w.next_procurement_id,
              "P7 every id counter survives, allocator cursor included");
        check(loaded.belt.inner_radius_au == w.belt.inner_radius_au
                  && loaded.belt.outer_radius_au == w.belt.outer_radius_au,
              "P7 the asteroid belt survives");
        note("next entity id: ", (unsigned long long)loaded.next_entity_id());

        // Sprint N3 T2: the EMPTINESS of this map is the inertness proof for
        // the national budget pass (world.hpp). A generated world has never
        // scored a nation, so the map must be empty on both sides -- and P7's
        // table would report it "(empty here)" without asserting it, which is
        // why it is named here.
        check(w.nation_budgets.empty() && loaded.nation_budgets.empty(),
              "P9 an EMPTY nation_budgets map round-trips as empty (the inertness state)");

        // BL-685: same inertness proof one line over -- generation never clears
        // a market, so a freshly generated world has never recorded an exchange
        // and this ring must be empty on both sides. The populated case is
        // P13 below and, through the outer IOSG file, save_envelope_roundtrip.
        check(w.exchanges.entries.empty() && loaded.exchanges.entries.empty()
                  && loaded.exchanges.next == 0 && loaded.exchanges.total == 0,
              "P12 an EMPTY exchange record round-trips as empty (the inertness state)");
    }

    // -----------------------------------------------------------------------
    // P13 (BL-685) -- the exchange record, POPULATED and WRAPPED
    // -----------------------------------------------------------------------
    // The ring's stored order stops being its chronological order once it wraps,
    // so `next` is state and not a derivable index. A reader that dropped it
    // would still pass every check above (an unwrapped ring has next == 0) and
    // would hand every consumer the retained history rotated at the wrap point.
    {
        world f = w;
        const std::size_t cap  = exchange_record_ring::capacity;
        const std::size_t over = cap + 9;
        for (std::size_t i = 0; i < over; ++i)
        {
            // Every field distinct from its neighbours and from the same field
            // one row over: a value of 0 round-trips even read into the wrong
            // member, which is exactly what this fixture exists to catch.
            exchange_record e;
            e.tick       = static_cast<int>(2000 + i);
            e.market     = static_cast<entity_id>(300 + i);
            e.resource   = static_cast<resource_type>(i % resource_count);
            e.quantity   = 1.25f + static_cast<float>(i);
            e.unit_price = 0.75f + static_cast<float>(i) * 3.0f;
            e.seller     = static_cast<entity_id>(700 + i);
            // null_entity is a LEGAL counterparty here (it means the market
            // itself), so the fixture carries both cases.
            e.buyer      = (i % 4 == 0) ? null_entity : static_cast<entity_id>(800 + i);
            f.exchanges.push(e);
        }

        std::stringstream s;
        write_world_snapshot(f, s);
        world back;
        check(read_world_snapshot(back, s), "P13 a world with a wrapped exchange record reads back");

        check(back.exchanges.entries.size() == cap && back.exchanges.next == over - cap
                  && back.exchanges.total == over,
              "P13 the ring's rows, wrap cursor and lifetime counter all survive");

        bool rows_match = true;
        for (std::size_t i = 0; i < f.exchanges.entries.size(); ++i)
        {
            const exchange_record& a = f.exchanges.entries[i];
            const exchange_record& b = back.exchanges.entries[i];
            rows_match = rows_match && a.tick == b.tick && a.market == b.market
                && a.resource == b.resource && a.quantity == b.quantity
                && a.unit_price == b.unit_price && a.seller == b.seller && a.buyer == b.buyer;
        }
        check(rows_match, "P13 every field of every row survives in STORED order");

        bool chronological = true;
        for (std::size_t i = 1; i < back.exchanges.size(); ++i)
            chronological = chronological
                && back.exchanges.oldest_first(i).tick
                       == back.exchanges.oldest_first(i - 1).tick + 1;
        check(chronological, "P13 the loaded ring reads chronologically across the wrap");
    }

    // -----------------------------------------------------------------------
    // P8 (R1) -- the containers a FRESH world leaves empty
    // -----------------------------------------------------------------------
    // P7 reports that roughly half the containers on `world` are empty in the
    // canonical world, which means P1 proved nothing about them. Those are also
    // the ones most likely to carry a bug, because they hold the intricate
    // records -- a nested set of strings, a condition_set inside a map, three
    // pair-keyed sets. So they are POPULATED here with deliberately distinctive
    // values and round-tripped on their own.
    //
    // Distinctive matters: a field written in the wrong order or read into the
    // wrong member still round-trips if every value is 0. Nothing below is 0.
    {
        world f = w;
        const entity_id c1 = 11, c2 = 22, c3 = 33, b1 = 44, b2 = 55;

        f.workforce_supply_overrides[{ c1, b1 }] = 7.25f;
        f.workforce_supply_overrides[{ c2, b2 }] = 1.5f;
        // BL-546: reputation is the TRUST dimension of the substrate now, and
        // the record carries a second float. Access and Trust are given
        // DIFFERENT values on purpose — equal ones round-trip even if the two
        // are read into each other, which is the defect this fixture exists to
        // catch.
        f.sentiment.pairs[{ c1, c2 }] = sentiment_value{ 2.25f, -0.75f };
        f.sentiment.pairs[{ c2, c1 }] = sentiment_value{ -6.5f, 3.5f };
        // BL-1432 (v68): Alarm, the third float, DISTINCT from the other two; and
        // an Alarm-ONLY row (Access and Trust both zero), which v67 had no form for.
        f.sentiment.pairs[{ c1, c2 }].alarm = 4.125f;
        f.sentiment.pairs[{ c1, c3 }] = sentiment_value{ 0.0f, 0.0f, -1.75f };
        // BL-1458 (v68): the emitters' gathered conduct, pending its fold. A
        // pending event names two NATIONS of the stream (the loader refuses any
        // other), so the queue is built from the world's own two lowest nations.
        std::vector<entity_id> pend_n;
        for (const auto& kv : f.nations) pend_n.push_back(kv.first);
        std::sort(pend_n.begin(), pend_n.end());
        const entity_id pn1 = pend_n.size() > 1 ? pend_n[0] : null_entity;
        const entity_id pn2 = pend_n.size() > 1 ? pend_n[1] : null_entity;
        if (pn1 != null_entity)
        {
            // The alarm scale is set off 1 on purpose: it is not saved (the fold
            // restamps it), so it must read back as 1.
            f.sentiment_pending.push_back(sentiment_event{ pn2, pn1, sentiment_factor_kind::force_used, 250.0f, 0.99f });
            f.sentiment_pending.push_back(sentiment_event{ pn1, pn2, sentiment_factor_kind::friendship_accepted, 1.0f, 1.0f });
        }
        f.sentiment_trade_landed[{ c1, c3 }] = 37.5f;
        f.sentiment_trade_streaks[{ c2, c1 }] = sentiment_trade_streak{ 0, 1, true };
        f.sentiment_trade_streaks[{ c3, c1 }] = sentiment_trade_streak{ 1, 0, false };

        // Sprint N3 T2: two nations' weight vectors. Every weight is DISTINCT
        // and one (0.3f) is non-dyadic on purpose -- a reader that widened or
        // re-rounded a float would move it, and a reader that swapped two
        // lines would be caught by the distinct values. The two reserves differ
        // from every weight so a reserve read into a weight slot shows.
        const entity_id n1 = 66, n2 = 67;
        nation_budget   nb1;
        for (std::size_t i = 0; i < priority_count; ++i)
            nb1.weights[i] = 0.05f * static_cast<float>(i + 1);
        nb1.weights[static_cast<std::size_t>(budget_priority::public_exploration)] = 0.3f;
        nb1.reserve_fraction = 0.125f;
        nation_budget nb2;
        nb2.weights[static_cast<std::size_t>(budget_priority::contracted_force)] = 0.7f;
        nb2.weights[static_cast<std::size_t>(budget_priority::charters)]         = 0.3f;
        nb2.reserve_fraction = 0.875f;
        f.nation_budgets[n1] = nb1;
        f.nation_budgets[n2] = nb2;

        convoy_component cv;
        cv.source_market = 101; cv.dest_market = 202; cv.mode = convoy_mode::sea;
        cv.cargo_resource = resource_type::ordnance; cv.cargo_qty = 12.5f;
        cv.progress = 0.375f; cv.speed = 2.25f; cv.corp = c1; cv.arrived = false;
        cv.id = 9; cv.held = true; cv.cost_paid = 44.5f;
        cv.origin_tile = 301; cv.port_a = 302; cv.port_b = 303; // BL-1195 (v42)
        f.convoys.push_back(cv);
        cv.mode = convoy_mode::space; cv.id = 10; cv.held = false; cv.arrived = true;
        // Distinct from convoy 0's, and port_a left null while port_b is set, so a
        // reader that swapped or dropped a field breaks the by-hand check below.
        cv.origin_tile = 401; cv.port_a = null_entity; cv.port_b = 403;
        f.convoys.push_back(cv);

        f.trade_routes.push_back({ b1, b2, c1, 1234, 7 });
        f.body_last_glimpse_tick[b1] = 555;
        f.body_last_glimpse_tick[b2] = -3; // negative on purpose: signedness bugs hide in ticks

        // BL-1266 (v46): a second manual trade, every field distinct from P1's.
        if (trade_m2 != null_entity)
            f.trades.push_back({ f.allocate_trade_id(), trade_corp, resource_type::propellant,
                                 trade_m2, trade_m1, 0.375f });

        f.procurement_quotes.push_back({ 3, c1, c2, b1, b2, resource_type::alloys,
                                         15.0f, 3.25f, 6, 12.5f });
        f.procurement_contracts.push_back({ 4, c2, c1, b2, resource_type::computers, b1,
                                            20.0f, 7.5f, 8, 3, 25.0f, 6.25f });

        condition_set embargo;
        embargo.all.push_back({ condition_subject::military_strength, condition_comparator::greater_than,
                                42.5f, resource_type::coffee, building_type::launchpad,
                                "embargo-key" }); // province defaults to no_province — untouched
        // BL-570: the 7th positional field (province) round-trips too — a
        // real, non-default id, so byte-equality below is not just proving the
        // pre-existing 6 fields survive while a defaulted 7th rides along free.
        embargo.all.push_back({ condition_subject::province_held, condition_comparator::at_least,
                                1.0f, resource_type::furs, building_type::military_base, "",
                                4242u });
        // BL-1418 (v70): two embargoes between the world's two lowest nations, one
        // each way, so a swapped pair would read back as a different set.
        if (pn1 != null_entity)
        {
            f.nation_embargoes.insert({ pn1, pn2 });
            f.nation_embargoes.insert({ pn2, pn1 });
        }

        f.corp_hostile_pairs.insert({ c1, c2 });
        f.corp_hostile_pairs.insert({ c3, c1 });
        f.corp_friend_pairs.insert({ c1, c3 });
        f.corp_friend_offers.insert({ c2, c3 });

        law l;
        l.id = "levy-test"; l.name = "Test Levy"; l.conditions = embargo;
        l.effect = law_effect_kind::import_tariff; l.enacted = true;
        l.enacting_nation = 66; l.rate = 0.135f;
        l.scope_resource = static_cast<int>(resource_type::timber);
        f.laws.push_back(l);

        world back;
        const bool ok = from_bytes(to_bytes(f), back);
        check(ok, "P8 a world with every container populated round-trips");

        // Byte-equality of the re-serialisation is the fidelity proof, exactly as
        // in P1 -- but now over records P1 never reached.
        check(ok && to_bytes(f) == to_bytes(back),
              "P8 re-serialising reproduces the populated snapshot byte for byte");

        if (ok)
        {
            // A handful of values read back by hand, because byte-equality would
            // also hold if a pair of same-typed fields were consistently swapped
            // on both sides.
            check(back.convoys.size() == 2 && back.convoys[0].mode == convoy_mode::sea
                      && back.convoys[0].held && back.convoys[0].cargo_qty == 12.5f
                      && back.convoys[1].arrived && back.convoys[1].mode == convoy_mode::space
                      && back.convoys[0].origin_tile == 301 && back.convoys[0].port_a == 302
                      && back.convoys[0].port_b == 303 && back.convoys[1].port_a == null_entity
                      && back.convoys[1].origin_tile == 401
                      && back.convoys[1].port_b == 403,
                  "P8 convoy fields land in the right members (BL-1195: the route's waypoints)");
            check(back.body_last_glimpse_tick.at(b2) == -3,
                  "P8 a negative glimpse tick survives (no unsigned round trip)");
            check(trade_m2 == null_entity
                      || (back.trades.size() == f.trades.size()
                          && back.trades.back().resource == resource_type::propellant
                          && back.trades.back().from_market == trade_m2
                          && back.trades.back().points == 0.375f),
                  "P8 a second manual trade keeps its fields in the right members (BL-1266)");
            check(back.procurement_contracts.size() == 1
                      && back.procurement_contracts[0].delivery_body == b1
                      && back.procurement_contracts[0].ticks_elapsed == 3,
                  "P8 a procurement contract keeps delivery body and elapsed ticks");
            // BL-1418: the condition_set rides the law below now (the corp-keyed
            // embargo store that also carried one retired).
            const auto& e = back.laws.back().conditions;
            check(e.all.size() == 2 && e.all[0].key == "embargo-key"
                      && e.all[0].subject == condition_subject::military_strength
                      && e.all[1].structure == building_type::military_base,
                  "P8 a condition_set nested in a law survives, strings included");
            check(e.all[0].province == no_province && e.all[1].province == 4242u,
                  "P8 BL-570: condition::province round-trips (default AND a real id)");
            check(pn1 == null_entity
                      || (back.nation_embargoes.size() == 2 && back.nation_embargoes.count({ pn1, pn2 }) == 1
                          && back.nation_embargoes.count({ pn2, pn1 }) == 1),
                  "P8 BL-1418: the embargo pairs round-trip with their directions (v70)");
            check(back.corp_hostile_pairs.size() == 2 && back.corp_friend_pairs.size() == 1
                      && back.corp_friend_offers.count({ c2, c3 }) == 1
                      && back.corp_hostile_pairs.count({ c1, c2 }) == 1,
                  "P8 the three stance tables stay distinct and keep their directions");
            const law& lb = back.laws.back();
            check(lb.id == "levy-test" && lb.enacted && lb.rate == 0.135f
                      && lb.effect == law_effect_kind::import_tariff
                      && lb.conditions.all.size() == 2,
                  "P8 a law survives with its conditions and effect");
            check(back.workforce_supply_overrides.at({ c1, b1 }) == 7.25f
                      && back.sentiment.pairs.at({ c2, c1 }).trust == 3.5f
                      && back.sentiment.pairs.at({ c2, c1 }).access == -6.5f
                      && back.sentiment.pairs.at({ c1, c2 }).access == 2.25f,
                  "P8 the pair-keyed float tables keep key orientation, and "
                  "sentiment keeps Access and Trust distinct (BL-546)");
            check(back.sentiment.pairs.at({ c1, c2 }).alarm == 4.125f
                      && back.sentiment.pairs.at({ c1, c2 }).access == 2.25f
                      && back.sentiment.pairs.at({ c2, c1 }).alarm == 0.0f
                      && back.sentiment.pairs.count({ c1, c3 }) == 1
                      && back.sentiment.pairs.at({ c1, c3 }) == sentiment_value{ 0.0f, 0.0f, -1.75f },
                  "P8 BL-1432: Alarm round-trips distinct from Access and Trust, an "
                  "Alarm-only row included (save v68)");
            check(pn1 != null_entity && back.sentiment_pending.size() == 2
                      && back.sentiment_pending[0].observer == pn2
                      && back.sentiment_pending[0].subject == pn1
                      && back.sentiment_pending[0].kind == sentiment_factor_kind::force_used
                      && back.sentiment_pending[0].magnitude == 250.0f
                      && back.sentiment_pending[0].alarm_scale == 1.0f
                      && back.sentiment_pending[1].kind == sentiment_factor_kind::friendship_accepted
                      && back.sentiment_trade_landed.size() == 1
                      && back.sentiment_trade_landed.at({ c1, c3 }) == 37.5f
                      && back.sentiment_trade_streaks.size() == 2
                      && back.sentiment_trade_streaks.at({ c2, c1 }) == sentiment_trade_streak{ 0, 1, true }
                      && back.sentiment_trade_streaks.at({ c3, c1 }) == sentiment_trade_streak{ 1, 0, false },
                  "P8 BL-1458: the pending conduct queue (alarm scale unsaved, read back 1), the "
                  "trade accumulator and the trade streaks round-trip in order (save v68)");
            // A pending event naming something that is not a nation is refused whole.
            {
                world g = f;
                g.sentiment_pending.push_back(sentiment_event{ c1, c2, sentiment_factor_kind::force_used, 1.0f });
                world sentinel;
                check(!from_bytes(to_bytes(g), sentinel) && sentinel.nations.empty(),
                      "P8 BL-1458: a pending event between non-nations is REFUSED, destination untouched");
            }
            // v67, the strict prefix: no Alarm section. It loads with every Alarm 0,
            // nothing pending, and the Alarm-only row (which has no v67 form) absent.
            {
                std::ostringstream o67(std::ios::binary);
                write_world_snapshot_pre_alarm(f, o67);
                const std::string b67 = o67.str();
                std::istringstream i67(b67, std::ios::binary);
                world w67;
                const bool ok67 = read_world_snapshot(w67, i67);
                uint32_t stamped = 0;
                if (b67.size() >= 8)
                    std::memcpy(&stamped, b67.data() + 4, sizeof stamped);
                check(ok67 && stamped == k_world_save_version_pre_alarm
                          && b67.size() < to_bytes(f).size()
                          && w67.sentiment.pairs.size() == 2
                          && w67.sentiment.pairs.at({ c1, c2 }) == sentiment_value{ 2.25f, -0.75f, 0.0f }
                          && w67.sentiment.pairs.count({ c1, c3 }) == 0
                          && w67.sentiment_pending.empty() && w67.sentiment_trade_landed.empty()
                          && w67.sentiment_trade_streaks.empty(),
                      "P8 BL-1432: a v67 stream loads with Alarm 0 and nothing pending");
            }

            // Sprint N3 T2: the weight map, slot by slot. Exact float equality
            // is the point -- the scorer's output must survive a save unchanged
            // or a loaded campaign spends by a vector nobody computed.
            bool budgets_exact = back.nation_budgets.size() == 2
                              && back.nation_budgets.count(n1) == 1
                              && back.nation_budgets.count(n2) == 1;
            if (budgets_exact)
            {
                const nation_budget& r1 = back.nation_budgets.at(n1);
                const nation_budget& r2 = back.nation_budgets.at(n2);
                for (std::size_t i = 0; i < priority_count; ++i)
                    budgets_exact = budgets_exact && r1.weights[i] == nb1.weights[i]
                                                  && r2.weights[i] == nb2.weights[i];
                budgets_exact = budgets_exact && r1.reserve_fraction == 0.125f
                                              && r2.reserve_fraction == 0.875f
                                              && r1.weights[4] == 0.3f
                                              && r2.weights[8] == 0.3f;
            }
            check(budgets_exact,
                  "P9 nation_budgets round-trips exactly: all priority_count weights "
                  "(ten since BL-644) + reserve for two nations, the non-dyadic 0.3f "
                  "included");
        }
    }

    // -----------------------------------------------------------------------
    // PK (BL-1422, the kit goods by kind) -- v74 widens every per-resource array
    // 49 -> 54. The five goods round-trip by value; a v73 stream (every array 49
    // wide) still reads, the five goods zero and everything else as written.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_kit_goods == 74 && world_save_version >= k_world_save_version_kit_goods,
                      "PK pins v74 as the kit goods' version (BL-1480's v75 follows it)");
        // BL-1436 (Ben, 2026-11-03, kit tree form ruling 6): a sixth kit good, airframes,
        // follows the five at v76 - the five stay five values past 49, airframes one more.
        static_assert(k_resource_count_pre_airframes == k_resource_count_pre_kit_goods + 5
                          && k_resource_count_pre_ship_hulls == k_resource_count_pre_airframes + 1
                          && k_resource_count_pre_era_goods == k_resource_count_pre_ship_hulls + 1 && k_resource_count_pre_intelligence == k_resource_count_pre_era_goods + 2 && k_resource_count_pre_late_chain == k_resource_count_pre_intelligence + 1 && k_resource_count_pre_antimatter == k_resource_count_pre_late_chain + 6 && k_resource_count_pre_rockets == k_resource_count_pre_antimatter + 1 && k_resource_count_pre_engines == k_resource_count_pre_rockets + 1 && resource_count == k_resource_count_pre_engines + 2,
                      "PK: the kit goods are five appended values, then airframes (BL-1436), then ship hulls (BL-1527)");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets)
            if (mid == null_entity || id < mid)
                mid = id;
        entity_id tid = null_entity;
        for (const auto& [id, t] : k.tiles)
            if (tid == null_entity || id < tid)
                tid = id;
        const std::size_t sa = static_cast<std::size_t>(resource_type::small_arms);
        const std::size_t dr = static_cast<std::size_t>(resource_type::drones);
        const std::size_t st = static_cast<std::size_t>(resource_type::steel);
        if (mid != null_entity)
        {
            k.markets.at(mid).inventory[sa] = 12.5f;
            k.markets.at(mid).price[dr]     = 171.25f;
            k.markets.at(mid).unposted_bid_tick[dr] = 9;
        }
        if (tid != null_entity)
            k.tiles.at(tid).resource_deposit[dr] = 0.5f;
        const std::string b72 = to_bytes(k);
        world back;
        bool ok = mid != null_entity && tid != null_entity && from_bytes(b72, back)
               && back.markets.at(mid).inventory[sa] == 12.5f
               && back.markets.at(mid).price[dr] == 171.25f
               && back.markets.at(mid).unposted_bid_tick[dr] == 9
               && back.tiles.at(tid).resource_deposit[dr] == 0.5f
               && to_bytes(back) == b72;
        check(ok, "PK v74: the kit goods' market, shelf and tile slots round-trip by value (bytes equal)");

        std::string b71;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_kit_goods(k, o);
            b71 = o.str();
        }
        uint32_t stamped = 0;
        if (b71.size() >= 8)
            std::memcpy(&stamped, b71.data() + 4, sizeof stamped);
        world old;
        bool ok71 = stamped == k_world_save_version_pre_kit_goods && from_bytes(b71, old)
                 && mid != null_entity && tid != null_entity;
        if (ok71)
        {
            const market_component& m0 = old.markets.at(mid);
            const market_component& mk = k.markets.at(mid);
            ok71 = m0.inventory[sa] == 0.0f && m0.price[dr] == 0.0f && m0.unposted_bid_tick[dr] == 0
                && old.tiles.at(tid).resource_deposit[dr] == 0.0f
                && m0.price[st] == mk.price[st] && m0.inventory[st] == mk.inventory[st]
                && old.tiles.size() == k.tiles.size() && old.markets.size() == k.markets.size();
            // Every narrowed array lost exactly five elements: 4 bytes a float, 1 a bool.
            // BL-1480: today's v75 stream also carries the refusals section past v74.
            ok71 = ok71 && b72.size() > b71.size()
                && b72.size() - b71.size() == world_save_kit_goods_bytes(k) + world_save_refusals_section_bytes(k) + world_save_contributors_section_bytes(k) + world_save_occupation_section_bytes(k) + world_save_defend_section_bytes(k) + world_save_research_books_section_bytes(k) + world_save_ships_section_bytes(k) + world_save_growth_carry_section_bytes(k) + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */;
        }
        check(ok71, "PK a v73 stream (arrays 49 wide) reads, the kit goods zero and the rest as written");

        // A v73 stream re-stamped v74 is short by the widening and is REFUSED whole.
        std::string bad = b71;
        if (bad.size() >= 8)
        {
            const uint32_t v72 = k_world_save_version_kit_goods;
            std::memcpy(&bad[4], &v72, sizeof v72);
        }
        world sentinel;
        check(!from_bytes(bad, sentinel) && sentinel.tiles.empty(),
              "PK a 49-wide stream stamped v74 is REFUSED, destination untouched");

        // A v72 world loaded WITH the authored base prices has its kit goods priced on
        // every market - and a nation can buy one off a stocked shelf. Without the table
        // they stay at base 0, unbuyable (the gap this re-author closes).
        std::array<float, resource_count> table{};
        table[sa] = 94.8f;
        table[static_cast<std::size_t>(resource_type::armoured_vehicles)] = 358.0f;
        table[static_cast<std::size_t>(resource_type::artillery_pieces)]  = 188.0f;
        table[static_cast<std::size_t>(resource_type::guided_weapons)]    = 240.6f;
        table[dr] = 169.8f;
        table[static_cast<std::size_t>(resource_type::airframes)] = 274.2f; // BL-1436: the sixth
        table[static_cast<std::size_t>(resource_type::ship_hulls)] = 179.8f; // BL-1527: the seventh
        world priced;
        bool priced_ok = false;
        {
            std::istringstream in(b71, std::ios::binary);
            priced_ok = read_world_snapshot(priced, in, nullptr, &table);
        }
        bool all_priced = priced_ok && !priced.markets.empty();
        for (const auto& [id, m] : priced.markets)
            for (const resource_type g : k_kit_goods)
                all_priced = all_priced && m.base_price[static_cast<std::size_t>(g)] == table[static_cast<std::size_t>(g)]
                                        && posted_price(m, static_cast<std::size_t>(g)) > 0.0f;
        check(all_priced, "PK a v73 world loaded with the authored table prices all five kit goods on every market");
        bool unpriced = old.markets.size() == k.markets.size();
        for (const auto& [id, m] : old.markets)
            unpriced = unpriced && m.base_price[sa] == 0.0f;
        check(unpriced, "PK ...and loaded without it they stay at base 0 (the stream as written)");
        // Buy one small arms as a nation that trades on a market.
        entity_id buyer = null_entity, bmk = null_entity;
        if (priced_ok)
            for (const auto& [nid, nc] : priced.nations)
            {
                (void)nc;
                const std::vector<entity_id> mids = corp_markets(priced, nid);
                if (!mids.empty() && (buyer == null_entity || nid < buyer))
                {
                    buyer = nid;
                    bmk   = mids.front();
                }
            }
        float bought = 0.0f;
        if (buyer != null_entity)
        {
            priced.markets.at(bmk).inventory[sa] = 5.0f;
            priced.nations.at(buyer).treasury    = 1.0e6f;
            bought = buy_from_corp_shelves(priced, buyer, sa, 1.0f, 0.0f);
        }
        check(buyer != null_entity && bought > 0.99f,
              "PK and a nation on that world can buy a small arms off a stocked shelf");
    }

    // -----------------------------------------------------------------------
    // PA (BL-1436, airframes, the sixth kit good) -- v76 widens every per-resource
    // array 54 -> 55. Airframes round-trips by value; a v75 stream (54 wide) still
    // reads, airframes zero and everything else as written; restamped v76 it is refused.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_airframes == 76 && world_save_version >= k_world_save_version_airframes,
                      "PA pins v76 as airframes' version");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets)
            if (mid == null_entity || id < mid)
                mid = id;
        const std::size_t af = static_cast<std::size_t>(resource_type::airframes);
        const std::size_t st = static_cast<std::size_t>(resource_type::steel);
        if (mid != null_entity)
        {
            k.markets.at(mid).inventory[af] = 7.5f;
            k.markets.at(mid).price[af]     = 280.5f;
        }
        const std::string b76 = to_bytes(k);
        world back;
        check(mid != null_entity && from_bytes(b76, back) && back.markets.at(mid).inventory[af] == 7.5f
                  && back.markets.at(mid).price[af] == 280.5f && to_bytes(back) == b76,
              "PA v76: airframes' market and shelf slots round-trip by value (bytes equal)");
        std::string b75;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_airframes(k, o);
            b75 = o.str();
        }
        uint32_t stamped = 0;
        if (b75.size() >= 8)
            std::memcpy(&stamped, b75.data() + 4, sizeof stamped);
        world old;
        bool ok75 = stamped == k_world_save_version_pre_airframes && from_bytes(b75, old) && mid != null_entity;
        if (ok75)
        {
            const market_component& m0 = old.markets.at(mid);
            const market_component& mk = k.markets.at(mid);
            ok75 = m0.inventory[af] == 0.0f && m0.price[af] == 0.0f
                && m0.price[st] == mk.price[st] && m0.inventory[st] == mk.inventory[st]
                && old.tiles.size() == k.tiles.size() && b76.size() > b75.size()
                && b76.size() - b75.size() == world_save_airframes_bytes(k) + world_save_ship_hulls_bytes(k) + world_save_contributors_section_bytes(k) + world_save_occupation_section_bytes(k) + world_save_defend_section_bytes(k) + world_save_research_books_section_bytes(k) + world_save_ships_section_bytes(k) + world_save_growth_carry_section_bytes(k) + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */;
        }
        check(ok75, "PA a v75 stream (arrays 54 wide) reads, airframes zero and the rest as written");
        std::string bad = b75;
        if (bad.size() >= 8)
        {
            const uint32_t v76 = k_world_save_version_airframes;
            std::memcpy(&bad[4], &v76, sizeof v76);
        }
        world sentinel;
        check(!from_bytes(bad, sentinel) && sentinel.tiles.empty(),
              "PA a 54-wide stream stamped v76 is REFUSED, destination untouched");
        std::array<float, resource_count> table{};
        table[af] = 274.2f;
        world priced;
        bool priced_ok = false;
        {
            std::istringstream in(b75, std::ios::binary);
            priced_ok = read_world_snapshot(priced, in, nullptr, &table);
        }
        bool all_priced = priced_ok && !priced.markets.empty();
        for (const auto& [id, m] : priced.markets)
            all_priced = all_priced && m.base_price[af] == 274.2f && posted_price(m, af) > 0.0f;
        check(all_priced, "PA a v75 world loaded with the authored table prices airframes on every market");
    }

    // -----------------------------------------------------------------------
    // PC (BL-1470, sentiment contributors) -- v77 appends the sentiment table's
    // provenance: each row's decayed shares by kind and the grudge seed records.
    // They round-trip by value; a v76 stream reads with none; a share naming a row
    // the stream does not hold is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_contributors == 77
                          && world_save_version >= k_world_save_version_contributors,
                      "PC pins v77 as the provenance version");
        world k = w;
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : k.nations)
            nids.push_back(nid);
        bool ok = nids.size() >= 2;
        if (ok)
        {
            sentiment_params p;
            p.factors[static_cast<std::size_t>(sentiment_factor_kind::trade_conducted)]   = {0.0f, 3.0f, -1.0f};
            p.factors[static_cast<std::size_t>(sentiment_factor_kind::historical_grudge)] = {-60.0f, -25.0f, 0.0f};
            sentiment_event g{ nids[0], nids[1], sentiment_factor_kind::historical_grudge, 0.25f };
            sentiment_event t{ nids[0], nids[1], sentiment_factor_kind::trade_conducted, 2.0f };
            apply_sentiment_events(k.sentiment, p, { g, t });
            sentiment_seed_record rec;
            rec.year = 1196; rec.cause_kind = 1; rec.region = "Keitath Keima"; rec.score = 2500;
            k.sentiment.seeds[{ nids[0], nids[1] }] = rec;
        }
        const std::string b77 = to_bytes(k);
        world back;
        ok = ok && from_bytes(b77, back) && to_bytes(back) == b77
          && back.sentiment.contributions == k.sentiment.contributions
          && back.sentiment.seeds == k.sentiment.seeds && !back.sentiment.contributions.empty();
        check(ok, "PC v77: each row's shares and the grudge seed records round-trip by value (bytes equal)");

        std::string b76;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_contributors(k, o);
            b76 = o.str();
        }
        uint32_t stamped = 0;
        if (b76.size() >= 8)
            std::memcpy(&stamped, b76.data() + 4, sizeof stamped);
        world old;
        const bool ok76 = stamped == k_world_save_version_pre_contributors && from_bytes(b76, old)
            && old.sentiment.pairs == k.sentiment.pairs && old.sentiment.contributions.empty()
            && old.sentiment.seeds.empty()
            && b77.size() - b76.size() == world_save_ship_hulls_bytes(k) + world_save_contributors_section_bytes(k) + world_save_occupation_section_bytes(k) + world_save_defend_section_bytes(k) + world_save_research_books_section_bytes(k) + world_save_ships_section_bytes(k) + world_save_growth_carry_section_bytes(k) + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */;
        check(ok76, "PC a v76 stream reads, its rows whole and no provenance; v77 is v76 plus the section");

        // A share naming no row: splice the tail -- change the first share row's
        // subject to an id no row holds. The row block starts 8 bytes into the
        // section (count, then observer); the subject is the next u32.
        std::string bad = b77;
        const std::size_t section = world_save_contributors_section_bytes(k);
        if (ok && bad.size() > section)
        {
            const std::size_t subj_at = bad.size() - world_save_occupation_section_bytes(k) - world_save_defend_section_bytes(k) - world_save_research_books_section_bytes(k) - world_save_ships_section_bytes(k) - world_save_growth_carry_section_bytes(k) - world_save_ended_section_bytes(k) - world_save_missile_section_bytes(k) - world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */ - section + 4 + 4;
            const uint32_t nobody = 0x7FFFFFF0u;
            std::memcpy(&bad[subj_at], &nobody, sizeof nobody);
        }
        world sentinel;
        check(ok && !from_bytes(bad, sentinel) && sentinel.tiles.empty(),
              "PC a share naming a row the stream does not hold is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // PD (BL-1539, research in the return) -- v80 appends the debits the nation step
    // took that no return has booked, and each return's booked research. They round-trip
    // by value; a v77 stream reads with none; a corrupt figure is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_research_books == 80
                          && world_save_version >= k_world_save_version_research_books,
                      "PD pins v80 as the research-books version");
        world k = w;
        nation_component* subject = nullptr;
        entity_id subject_id = null_entity;
        for (auto& [nid, nc] : k.nations)
            if (!nc.returns.empty()) { subject = &nc; subject_id = nid; break; }
        bool ok = subject != nullptr;
        if (ok)
        {
            subject->research_unbooked = 1234.5;
            subject->upkeep_unbooked   = 67.25 + 1.0e-9; // an exact figure no float holds
            subject->returns.back().research = 321.5f;
        }
        const std::string b80 = to_bytes(k);
        world back;
        const auto bit = back.nations.end();
        (void)bit;
        ok = ok && from_bytes(b80, back) && to_bytes(back) == b80;
        ok = ok && back.nations.at(subject_id).research_unbooked == 1234.5
                && back.nations.at(subject_id).upkeep_unbooked == 67.25 + 1.0e-9
                && back.nations.at(subject_id).returns.back().research == 321.5f;
        check(ok, "PD v80: unbooked research and upkeep and each return's research round-trip by value (bytes equal)");

        std::string b79;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_research_books(k, o);
            b79 = o.str();
        }
        uint32_t stamped = 0;
        if (b79.size() >= 8)
            std::memcpy(&stamped, b79.data() + 4, sizeof stamped);
        world old;
        const bool ok79 = ok && stamped == k_world_save_version_pre_research_books && from_bytes(b79, old)
            && old.nations.at(subject_id).research_unbooked == 0.0
            && old.nations.at(subject_id).upkeep_unbooked == 0.0
            && old.nations.at(subject_id).returns.back().research == 0.0f
            && b80.size() - b79.size() == world_save_research_books_section_bytes(k) + world_save_ship_hulls_bytes(k) + world_save_ships_section_bytes(k) /* the naval merge (v88) */ + world_save_growth_carry_section_bytes(k) + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */ /* BL-1562 (v83) */;
        check(ok79, "PD a v79 stream reads with nothing unbooked and no research booked; v80 is v79 plus the section");

        // A site in flight on an old stream: its days move with the build days (x2/3),
        // or the material rate, which reads the new duration, overcharges it by half.
        {
            world sites = k;
            std::vector<entity_id> ids;
            for (const auto& [bid, b] : sites.buildings)
                ids.push_back(bid);
            std::sort(ids.begin(), ids.end());
            bool have_two = ids.size() >= 2;
            if (have_two)
            {
                building_component& whole = sites.buildings.at(ids[0]);
                whole.ticks_remaining = 6; // BL-1642: 180 days span six 30-day ticks
                whole.days_remaining = 180;
                whole.build_arrears_milli = 3000;
                building_component& last_day = sites.buildings.at(ids[1]);
                last_day.ticks_remaining = 1;
                last_day.days_remaining = 1;
            }
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_research_books(sites, o);
            world old_sites, new_sites;
            const bool read_old = have_two && from_bytes(o.str(), old_sites);
            const bool read_new = have_two && from_bytes(to_bytes(sites), new_sites);
            check(read_old && old_sites.buildings.at(ids[0]).days_remaining == 120
                      && old_sites.buildings.at(ids[0]).ticks_remaining == 4
                      && old_sites.buildings.at(ids[0]).build_arrears_milli == 2000
                      && old_sites.buildings.at(ids[1]).days_remaining == 1
                      && old_sites.buildings.at(ids[1]).ticks_remaining == 1,
                  "PD a v79 site's 180 days read as 120 and its 3000 milli-days owed as 2000; a last day stays one");
            check(read_new && new_sites.buildings.at(ids[0]).days_remaining == 180
                      && new_sites.buildings.at(ids[0]).build_arrears_milli == 3000,
                  "PD a v80 site's days are already on the new scale and read unchanged");
        }

        // A negative unbooked figure: the section's first row is (count, id, f64 ...).
        std::string bad = b80;
        const std::size_t section = world_save_research_books_section_bytes(k) + world_save_ships_section_bytes(k) /* the naval merge (v88) */ + world_save_growth_carry_section_bytes(k);
        if (ok && bad.size() > section)
        {
            const double negative = -1.0;
            std::memcpy(&bad[bad.size() - world_save_ended_section_bytes(k) - world_save_missile_section_bytes(k) - world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */ /* BL-1562 (v83) */ - section + 4 + 4], &negative, sizeof negative);
        }
        world sentinel;
        check(ok && !from_bytes(bad, sentinel) && sentinel.tiles.empty(),
              "PD a negative unbooked debit is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // PE (POPULATION_GROWTH_RATE) -- v82 appends each population centre's growth
    // carry, the fractional thousand heads the growth rate has accrued. It round-trips
    // by value; a v80 stream reads with every carry 0; a carry outside (0, 1) is refused.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_growth_carry == 82
                          && world_save_version >= k_world_save_version_growth_carry,
                      "PE pins v82 as the growth-carry version");
        world k = w;
        std::vector<entity_id> cids;
        for (const auto& [cid, pc] : k.population_centres)
            cids.push_back(cid);
        std::sort(cids.begin(), cids.end());
        bool ok = cids.size() >= 2;
        if (ok)
        {
            for (const entity_id cid : cids)
                k.population_centres.at(cid).growth_carry = 0.0f;
            k.population_centres.at(cids[0]).growth_carry = 0.375f;
            k.population_centres.at(cids[1]).growth_carry = 0.9990234375f;
        }
        const std::string b82 = to_bytes(k);
        world back;
        ok = ok && from_bytes(b82, back) && to_bytes(back) == b82
                && back.population_centres.at(cids[0]).growth_carry == 0.375f
                && back.population_centres.at(cids[1]).growth_carry == 0.9990234375f
                && world_save_growth_carry_section_bytes(k) == 4 + 2 * 8;
        check(ok, "PE v82: each centre's growth carry round-trips by value (bytes equal), only non-zero rows written");

        std::string b80;
        {
            std::ostringstream o(std::ios::binary);
            write_world_snapshot_pre_growth_carry(k, o);
            b80 = o.str();
        }
        uint32_t stamped = 0;
        if (b80.size() >= 8)
            std::memcpy(&stamped, b80.data() + 4, sizeof stamped);
        world old;
        const bool ok80 = ok && stamped == k_world_save_version_pre_growth_carry && from_bytes(b80, old)
            && old.population_centres.at(cids[0]).growth_carry == 0.0f
            && old.population_centres.at(cids[1]).growth_carry == 0.0f
            && b82.size() - b80.size() == world_save_ship_hulls_bytes(k) + world_save_ships_section_bytes(k) /* the naval merge (v88) */ + world_save_growth_carry_section_bytes(k) + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */ /* BL-1562 (v83) */;
        check(ok80, "PE a v80 stream reads with every growth carry 0; v82 is v80 plus the section");

        // A carry of 1.0 (a whole head the pass should have added) is refused whole.
        std::string bad = b82;
        if (ok && bad.size() >= 4)
        {
            const float one = 1.0f;
            std::memcpy(&bad[bad.size() - world_save_ended_section_bytes(k) - world_save_missile_section_bytes(k) - world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */ /* BL-1562 (v83) */ - 4], &one, sizeof one); // the last row's carry
        }
        world sentinel;
        check(ok && !from_bytes(bad, sentinel) && sentinel.tiles.empty(),
              "PE a growth carry of 1.0 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // PF (BL-1562, NATIONS.md § Elimination) -- v83 appends the ended nations after the
    // v82 growth carry. The flag round-trips by value on a nation with no ground; a v82
    // stream reads every nation as not ended; an ended nation that still owns a tile is
    // refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_ended == 83 && world_save_version >= k_world_save_version_ended
                          && k_world_save_version_pre_ended == 82,
                      "PF pins v83 as the ended-nations version, after v82");
        world k = w;
        // A groundless nation with nothing to its name, as elimination leaves one.
        const entity_id gone = k.create_entity();
        nation_component nc{};
        nc.name  = "Ended";
        nc.ended = true;
        k.nations[gone] = nc;
        const std::string b83 = to_bytes(k);
        world back;
        bool ok = from_bytes(b83, back) && to_bytes(back) == b83 && back.nations.at(gone).ended
               && back.state_hash(0) == k.state_hash(0);
        check(ok, "PF v83: the ended flag round-trips by value (bytes and hash equal)");
        std::ostringstream o(std::ios::binary);
        write_world_snapshot_pre_ended(k, o);
        const std::string b82 = o.str();
        uint32_t stamped = 0;
        if (b82.size() >= 8)
            std::memcpy(&stamped, b82.data() + 4, sizeof stamped);
        world old;
        check(stamped == k_world_save_version_pre_ended && from_bytes(b82, old) && !old.nations.at(gone).ended
                  && b83.size() - b82.size() == world_save_ship_hulls_bytes(k) + world_save_ships_section_bytes(k) /* the naval merge (v88) */ + world_save_ended_section_bytes(k) + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */ /* BL-1431 (v89) */,
              "PF a v82 stream reads every nation as not ended; v83 is v82 plus the section");
        world landed = k;
        for (auto& [nid, n] : landed.nations)
            if (!n.tiles.empty()) { n.ended = true; break; }
        world sentinel;
        check(!from_bytes(to_bytes(landed), sentinel) && sentinel.tiles.empty(),
              "PF an ended nation that still owns ground is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // PG (the naval merge, world save v88) -- v88 stacks v80's research books, v81's naval
    // sections, v82's growth carry and v83's ended nations, 56 wide. Every stream either
    // line wrote still loads: the naval branch's v81 (naval only, no books), main's v83
    // (55 wide, carry and ended, no naval) and today's v88; each section a stream lacks
    // reads as empty, and each re-saves as today's stream.
    // -----------------------------------------------------------------------
    {
        // BL-1431: v89 appends the missile section after the stack, so today's stream is v89
        // and v88 is read as its strict prefix; every PG size below adds that section.
        // The space merge: today is v93 (every space section after the missiles); v89 is read
        // as its prefix less the space sections.
        static_assert(world_save_version == k_world_save_version_deeds /* BL-1968 (v131) the deed record */ && k_world_save_version_deeds == k_world_save_version_conscript_musters + 1 && k_world_save_version_pre_deeds == k_world_save_version_conscript_musters /* v130 the call-ups */ && k_world_save_version_conscript_musters == k_world_save_version_fit_days + 1 /* v129 the fitting days */ && k_world_save_version_fit_days == k_world_save_version_orbital + 1 /* v128 the orbital markets */ && k_world_save_version_pre_orbital == k_world_save_version_shq /* BL-1868 (v125) the SHQ stockpiles */ && k_world_save_version_shq == k_world_save_version_upgrade_sites + 1 && k_world_save_version_upgrade_sites == k_world_save_version_pre_shq /* BL-1931 (v124) the upgrade sites */ && k_world_save_version_upgrade_sites == k_world_save_version_engines + 1 && k_world_save_version_engines == k_world_save_version_rockets + 1 && k_world_save_version_rockets == k_world_save_version_qualification_score + 1 /* BL-1885 (v121) the qualification score */ && k_world_save_version_qualification_score == k_world_save_version_held_research + 1 /* NR-1412 (v120) the held seats' research queues */ && k_world_save_version_held_research == k_world_save_version_rival_held + 1 /* BL-1880 (v119) the seats held by the rival layer */ && k_world_save_version_rival_held == k_world_save_version_seat_views + 1 /* BL-1882 (v118) the seat views, no section */ && k_world_save_version_seat_views == k_world_save_version_seats + 1 /* BL-1899 (v117) the seat set */ && k_world_save_version_seats == k_world_save_version_antimatter + 1 /* BL-1899 (v117) over BL-1894 (v116) antimatter, no section */ && k_world_save_version_antimatter == k_world_save_version_late_chain + 1 && k_world_save_version_late_chain == k_world_save_version_intelligence + 1 && k_world_save_version_intelligence == k_world_save_version_era_goods + 1 && k_world_save_version_era_goods == k_world_save_version_carve_pricing + 1 && k_world_save_version_carve_pricing == k_world_save_version_pre_era_goods /* BL-1841 (v112) the carve pricing */ && k_world_save_version_carve_pricing == k_world_save_version_migration_carry + 1 && k_world_save_version_migration_carry == 111 /* BL-1840 (v111) the migration carry */ && k_world_save_version_migration_carry == k_world_save_version_space_raises + 1 /* BL-1828 (v110) the space raise queue */ && k_world_save_version_space_raises == k_world_save_version_design_labels + 1 /* BL-1819 (v109) the design labels */ && k_world_save_version_design_labels == k_world_save_version_province_prospects + 1 && k_world_save_version_province_prospects == k_world_save_version_space_books + 1 && k_world_save_version_space_books == k_world_save_version_signal_retired + 1 /* BL-1801 (v106), no section */ && k_world_save_version_signal_retired == k_world_save_version_build_queue + 1 && k_world_save_version_build_queue == 105 // the build queue (Ben, 2026-11-25), after the sub-units
                          && k_world_save_version_occupier_owns == 104 // BL-1772: the occupier owns taken ground, no section
                          && k_world_save_version_sub_units == 103 // BL-1749: the sub-units and day records
                          && k_world_save_version_land_establishment == 102 // BL-1748: the class-sized units
                          && k_world_save_version_army_groups == 101 // BL-1737: the army groups, after the stocks
                          && k_world_save_version_unit_stocks == 100 // BL-1678: the unit stocks, after the names
                          && k_world_save_version_tree_trim == 99 // BL-1712: the trimmed tree, v98's layout
                          && k_world_save_version_province_names == 98 // BL-1708: the province-name tail
                          && k_world_save_version_war_joiners == 97 // BL-1706: v97 grows the war records, no section
                          && k_world_save_version_launch_boost == 96 // BL-1637: the pad-boost tail
                          && k_world_save_version_monthly == 95
                          && k_world_save_version_one_product == 94
                          && k_world_save_version_space_merge == 93 && k_world_save_version_stacked == 88
                          && k_world_save_version_ship_kit == 81 && k_world_save_version_ended == 83
                          && k_world_save_version_missiles == 89,
                      "PG pins v88 as the stacked version over v81 and v83, v89 the missiles after it");
        static_assert(world_stream_has_research_books(80) && !world_stream_has_research_books(81)
                          && world_stream_has_research_books(83) && world_stream_has_research_books(88)
                          && world_stream_has_naval(81) && !world_stream_has_naval(82)
                          && !world_stream_has_naval(83) && world_stream_has_naval(88)
                          && !world_stream_has_growth_carry(81) && world_stream_has_growth_carry(88)
                          && !world_stream_has_ended(82) && world_stream_has_ended(88)
                          && world_stream_resource_width(81) == k_resource_count_pre_era_goods
                          && world_stream_resource_width(83) == k_resource_count_pre_ship_hulls
                          && world_stream_resource_width(88) == k_resource_count_pre_era_goods
                          && !world_stream_has_missiles(88) && world_stream_has_missiles(89)
                          && world_stream_resource_width(89) == k_resource_count_pre_era_goods,
                      "PG the section predicates say which stream holds what");
        world k = w;
        // Something in every stacked section: a booked figure, a carry and an ended nation.
        entity_id booked = null_entity;
        for (auto& [nid, n] : k.nations)
            if (!n.returns.empty()) { booked = nid; break; }
        if (booked != null_entity)
            k.nations.at(booked).research_unbooked = 12.5;
        entity_id carried = null_entity;
        for (auto& [cid, pc] : k.population_centres) { carried = cid; break; }
        if (carried != null_entity)
            k.population_centres.at(carried).growth_carry = 0.25f;
        const entity_id gone = k.create_entity();
        nation_component nc{};
        nc.name = "Ended";
        nc.ended = true;
        k.nations[gone] = nc;

        const std::string b88 = to_bytes(k);
        uint32_t stamped = 0;
        if (b88.size() >= 8)
            std::memcpy(&stamped, b88.data() + 4, sizeof stamped);
        world back;
        const bool ok88 = stamped == world_save_version && from_bytes(b88, back) && to_bytes(back) == b88
            && back.state_hash(0) == k.state_hash(0) && back.nations.at(gone).ended
            && (booked == null_entity || back.nations.at(booked).research_unbooked == 12.5)
            && (carried == null_entity || back.population_centres.at(carried).growth_carry == 0.25f);
        check(ok88, "PG today's stream (v93) loads every stacked section by value (bytes and hash equal)");
        {
            std::ostringstream o88(std::ios::binary);
            write_world_snapshot_pre_missiles(k, o88);
            const std::string p88 = o88.str();
            uint32_t s88 = 0;
            if (p88.size() >= 8)
                std::memcpy(&s88, p88.data() + 4, sizeof s88);
            world w88;
            check(s88 == 88 && from_bytes(p88, w88) && w88.missile_magazines.empty()
                      && w88.nations.at(gone).ended
                      && b88.size() - p88.size() == world_save_missile_section_bytes(k)
                                                    + world_save_space_tail_bytes_after(80, k) /* the space merge */
                                                    + world_save_era_goods_bytes(k) /* BL-1891 (v113) */,
                  "PG a v88 stream (BL-1431: before the missiles) loads every stacked section; v89 is v88 plus the missile section");
        }

        std::ostringstream o81(std::ios::binary);
        write_world_snapshot_naval_v81(k, o81);
        const std::string b81 = o81.str();
        uint32_t s81 = 0;
        if (b81.size() >= 8)
            std::memcpy(&s81, b81.data() + 4, sizeof s81);
        world w81;
        const bool ok81 = s81 == 81 && from_bytes(b81, w81) && !w81.nations.at(gone).ended
            && (booked == null_entity || w81.nations.at(booked).research_unbooked == 0.0)
            && (carried == null_entity || w81.population_centres.at(carried).growth_carry == 0.0f)
            && b88.size() - b81.size() == world_save_research_books_section_bytes(k)
                                          + world_save_growth_carry_section_bytes(k)
                                          + world_save_ended_section_bytes(k)
                                          + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */
                                          + world_save_era_goods_bytes(k) /* BL-1891 (v113): v81 is 56 wide */; // BL-1431
        check(ok81, "PG a v81 stream (the naval branch's) loads: 56 wide, no books, carry or ended; v88 is v81 plus those three");
        world again81;
        check(ok81 && from_bytes(to_bytes(w81), again81) && to_bytes(again81) == to_bytes(w81),
              "PG a loaded v81 world re-saves as a stable v88 stream");

        std::ostringstream o83(std::ios::binary);
        write_world_snapshot_pre_stacked(k, o83);
        const std::string b83 = o83.str();
        uint32_t s83 = 0;
        if (b83.size() >= 8)
            std::memcpy(&s83, b83.data() + 4, sizeof s83);
        world w83;
        const bool ok83 = s83 == 83 && from_bytes(b83, w83) && w83.nations.at(gone).ended
            && (booked == null_entity || w83.nations.at(booked).research_unbooked == 12.5)
            && (carried == null_entity || w83.population_centres.at(carried).growth_carry == 0.25f)
            && w83.ships.empty()
            && b88.size() - b83.size() == world_save_ship_hulls_bytes(k) + world_save_ships_section_bytes(k)
                                          + world_save_missile_section_bytes(k) + world_save_space_tail_bytes_after(80, k) /* the space merge */; // BL-1431
        check(ok83, "PG a v83 stream loads: 55 wide, books, carry and ended, no naval section; v88 is v83 plus the column and the naval sections");

        // The space merge gave v84..v87 and v90..v92 the space line's layouts, so no version
        // in 81..93 is unclaimed any more; a stream stamped past today is refused.
        // Computed from today's version, not hand-listed: a hand list (106, 107) went stale the
        // moment v106..v108 were claimed (sprint 70) and then tested a stream that is legal today.
        for (const uint32_t v : {world_save_version + 1u, world_save_version + 2u}) // history: v105 is today (Ben, 2026-11-25); BL-1772: v104 (the occupier owns taken ground); BL-1749: v103 the sub-units (the sub-units); BL-1748: v102 is today (class-sized units); BL-1737: v101 is today (the army groups); BL-1678: v100 is today (the stocks are bought); BL-1712: v99 the tree trim; BL-1708: v98 the names; BL-1706: v97 the sides
        {
            std::string other = b88;
            std::memcpy(&other[4], &v, sizeof v);
            world sentinel;
            check(!from_bytes(other, sentinel) && sentinel.tiles.empty(),
                  "PG a stream stamped past today (world_save_version + 1, + 2) is REFUSED");
        }
    }

    // -----------------------------------------------------------------------
    // PH (the space merge, world save v93) -- v93 is main's v89 followed by every space
    // section in the space line's order. The space line's v84..v87 and v90..v92 still load
    // (55 wide, books, no naval, carry, ended or missile section); its v81..v83, v88 and v89
    // collide with this line's numbers and read as this line's.
    // -----------------------------------------------------------------------
    {
        // BL-1641: v94 (one building per product) adds no section, nor does v95 (BL-1642, the
        // monthly tick), so today's stream is v93's layout.
        static_assert(world_save_version == 131 /* BL-1968: v131 the deed record; BL-1868: v125 the SHQ stockpiles; BL-1931: v124 the upgrade sites; BL-1867: v123 engines and automobiles, no section; BL-1920: v122 rockets; BL-1885: v121 the qualification score; NR-1412: v120 the held seats' research queues; BL-1880: v119 the seats held by the rival layer; BL-1882: v118 the seat views, no section; BL-1899: v117 the seat set; BL-1894: v116 antimatter, no section; BL-1893: v115 the late Early Space chain: orbital crystals, superconductors, helium-3, nanomaterials, quantum processors and fusion cells, no section; BL-1892: v114 the era goods, intelligence, no section; BL-1891: v113 the era goods, no section; BL-1841: v112 the carve pricing; BL-1840: v111 the migration carry; BL-1828: v110 the space raise queue; BL-1819: v109 the design labels; BL-1798: v108 the prospected provinces; BL-1802: v107 the space books; BL-1801: v106 signal delay retired, no section; v105 the build queue (Ben, 2026-11-25); BL-1772: v104 the occupier owns taken ground, no section; BL-1749: v103 the sub-units; BL-1748: v102 the class-sized units; BL-1737: v101 the army groups; BL-1637: v96 appends the pad-boost tail; BL-1706: v97 the sides, no section; BL-1708: v98 the province names; BL-1712: v99 is v98's layout, the trimmed tree; BL-1678: v100 the unit stocks */ && k_world_save_version_space_merge == 93
                          && k_world_save_version_pre_space_merge == 89,
                      "PH pins v93 as the space merge over main's v89");
        static_assert(world_stream_is_space_line(84) && world_stream_is_space_line(87)
                          && !world_stream_is_space_line(88) && !world_stream_is_space_line(89)
                          && world_stream_is_space_line(90) && world_stream_is_space_line(92)
                          && !world_stream_is_space_line(93) && !world_stream_is_space_line(83)
                          && world_stream_resource_width(92) == k_resource_count_pre_ship_hulls
                          && world_stream_resource_width(93) == k_resource_count_pre_era_goods && world_stream_resource_width(world_save_version) == resource_count
                          && !world_stream_has_missiles(92) && world_stream_has_missiles(93)
                          && world_stream_has_transit_origin(92) && world_stream_has_transit_origin(93)
                          && !world_stream_has_stations(89) && world_stream_has_stations(84),
                      "PH the predicates say which line a stream is on");
        world k = w;
        const entity_id gone = k.create_entity();
        nation_component nc{};
        nc.name = "Ended";
        nc.ended = true;
        k.nations[gone] = nc;
        const std::string b93 = to_bytes(k);

        std::ostringstream o92(std::ios::binary);
        write_world_snapshot_space_v92(k, o92);
        const std::string b92 = o92.str();
        uint32_t s92 = 0;
        if (b92.size() >= 8)
            std::memcpy(&s92, b92.data() + 4, sizeof s92);
        world w92;
        const bool ok92 = s92 == 92 && from_bytes(b92, w92) && !w92.nations.at(gone).ended
            && w92.ships.empty() && w92.missile_magazines.empty()
            && b93.size() - b92.size() == world_save_space_line_gap_bytes(k) + world_save_launch_boost_section_bytes(k) + world_save_province_names_section_bytes(k) /* BL-1708 (v98) */ + world_save_unit_stocks_section_bytes(k) /* BL-1678 (v100) */ + world_save_army_group_section_bytes(k) /* BL-1737 (v101) */ + (world_save_class_sized_section_bytes(k) + world_save_sub_unit_section_bytes(k) /* BL-1749 (v103) */) /* BL-1748 (v102) */ + (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */; // BL-1637 (v96)
        check(ok92, "PH a space-line v92 stream loads: 55 wide, no naval, carry, ended or missile section; v93 is v92 plus those");
        world again92;
        check(ok92 && from_bytes(to_bytes(w92), again92) && to_bytes(again92) == to_bytes(w92),
              "PH a loaded space-line v92 world re-saves as a stable v93 stream");

        std::ostringstream o89(std::ios::binary);
        write_world_snapshot_pre_space_merge(k, o89);
        const std::string b89 = o89.str();
        uint32_t s89 = 0;
        if (b89.size() >= 8)
            std::memcpy(&s89, b89.data() + 4, sizeof s89);
        world w89;
        check(s89 == 89 && from_bytes(b89, w89) && w89.nations.at(gone).ended
                  && b93.size() - b89.size() == world_save_space_tail_bytes_after(80, k) + world_save_era_goods_bytes(k) /* BL-1891 (v113) */,
              "PH main's v89 stream loads; v93 is v89 plus every space section");
    }

    // -----------------------------------------------------------------------
    // PJ (BL-1737, MILITARY.md § Army groups) -- v101 appends the army groups after v100's
    // unit stocks. A group round-trips with its owner, ordinal and members; v100 is the
    // strict prefix and reads as a world with no group; a malformed section is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_army_groups == 101
                          && k_world_save_version_pre_army_groups == 100
                          && world_stream_has_army_groups(101) && !world_stream_has_army_groups(100),
                      "PJ pins v101 as the army groups over v100");
        world k = w;
        // Three units of one owner: two in the 1st Army, one in the 3rd.
        std::map<entity_id, std::vector<entity_id>> by_owner;
        for (const auto& [uid, u] : k.units)
            by_owner[u.owner].push_back(uid);
        entity_id owner = null_entity;
        for (auto& [oid, ids] : by_owner)
            if (ids.size() >= 3 && k.nations.count(oid) != 0) { owner = oid; std::sort(ids.begin(), ids.end()); break; }
        check(owner != null_entity, "PJ the world has a nation with three units to group");
        if (owner != null_entity)
        {
            const std::vector<entity_id>& ids = by_owner.at(owner);
            const entity_id g1 = k.create_entity();
            const entity_id g3 = k.create_entity();
            k.army_groups[g1] = army_group_component{ owner, 1 };
            k.army_groups[g3] = army_group_component{ owner, 3 };
            k.units.at(ids[0]).army_group = g1;
            k.units.at(ids[1]).army_group = g1;
            k.units.at(ids[2]).army_group = g3;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1)
                      && back.army_groups.size() == 2 && back.army_groups.at(g1).ordinal == 1
                      && back.army_groups.at(g3).ordinal == 3 && back.army_groups.at(g1).owner == owner
                      && back.units.at(ids[0]).army_group == g1 && back.units.at(ids[1]).army_group == g1
                      && back.units.at(ids[2]).army_group == g3
                      && world_save_army_group_section_bytes(k) == 4 + (16 + 8) + (16 + 4),
                  "PJ the v101 section round-trips each group's owner, ordinal and members (bytes and hash equal)");
            check(k.state_hash(1) != w.state_hash(1), "PJ a grouped world hashes apart from the ungrouped one");

            std::ostringstream o100(std::ios::binary);
            write_world_snapshot_pre_army_groups(k, o100);
            world w100;
            const bool ok100 = from_bytes(o100.str(), w100);
            check(ok100 && w100.army_groups.empty() && w100.units.at(ids[0]).army_group == null_entity
                      && o100.str().size() + world_save_army_group_section_bytes(k) + (world_save_class_sized_section_bytes(k) + world_save_sub_unit_section_bytes(k) /* BL-1749 (v103) */) /* BL-1748 (v102) */
                             + (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */ == b.size(),
                  "PJ a v100 stream (the strict prefix) reads as a world with no army group");

            // Refusals: the section's last group record starts 16 + 4 bytes from the end
            // (g3, one member). Owner, ordinal and member are each corrupted in turn.
            const std::size_t at = b.size() - (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) - world_save_class_sized_section_bytes(k) - world_save_sub_unit_section_bytes(k) - (16 + 4); // BL-1748, BL-1749 and the build queue: the sections after it
            const auto refused = [&](std::size_t off, uint32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], &v, sizeof v);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused(8, 1u), "PJ a second group with the same owner and ordinal is REFUSED whole");
            check(refused(8, 0u) && refused(8, 100u), "PJ an ordinal outside [1, 99] is REFUSED whole");
            check(refused(16, static_cast<uint32_t>(ids[0])), "PJ a unit in two groups is REFUSED whole");
            check(refused(0, static_cast<uint32_t>(ids[2])), "PJ a group id that is a unit's is REFUSED whole");
            check(refused(12, 0u), "PJ a group with no member is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PK (BL-1748; MILITARY.md § The unit model) - a land unit is sized by its class. v102
    // appends the ids of the units counted in their class's elements. A unit raised now
    // round-trips its flag; v101 is the strict prefix and reads with no unit flagged - each
    // counting reference men, so fighting and costing exactly as it did.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_land_establishment == 102
                          && k_world_save_version_pre_land_establishment == 101
                          && world_stream_has_class_sized(102) && !world_stream_has_class_sized(101),
                      "PK pins v102 as the class-sized units over v101");
        world k = w;
        entity_id big = null_entity;
        for (auto& [uid, u] : k.units)
            if (row_establishment(u.type) != k_reference_men) { big = uid; break; }
        check(big != null_entity, "PK the world has a land unit whose class is not 50 elements");
        if (big != null_entity)
        {
            unit_component& u = k.units.at(big);
            const int est   = row_establishment(u.type);
            u.class_sized   = false;
            u.count         = 30;
            u.establishment = 50;
            const float legacy_ref = unit_reference_men(u);
            u.class_sized   = true;
            u.count         = 30 * est / k_reference_men;
            u.establishment = est;
            check(legacy_ref == 30.0f && unit_reference_men(u) == 30.0f,
                  "PK 30 of 50 reference men and 30/50 of the class's elements are the same 30 reference men");
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1)
                      && back.units.at(big).class_sized && back.units.at(big).count == u.count,
                  "PK a class-sized unit round-trips its flag (bytes and hash equal)");
            world unflagged = k;
            for (auto& [uid, x] : unflagged.units) x.class_sized = false;
            for (auto& [sid, sh] : unflagged.ships) for (auto& [uid, x] : sh.aboard) x.class_sized = false;
            check(unflagged.state_hash(1) != k.state_hash(1), "PK the flag moves state_hash");
            std::ostringstream o101(std::ios::binary);
            write_world_snapshot_pre_land_establishment(k, o101);
            world w101;
            const bool ok101 = from_bytes(o101.str(), w101);
            check(ok101 && o101.str().size() + world_save_class_sized_section_bytes(k)
                               + world_save_sub_unit_section_bytes(k) /* BL-1749 (v103) */
                               + (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */ == b.size()
                      && w101.state_hash(1) == unflagged.state_hash(1),
                  "PK a v101 stream (the strict prefix) reads as a world with no unit class-sized");
            const std::size_t at = b.size() - (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) - world_save_sub_unit_section_bytes(k) - 4; // the last id in the section
            const auto refused = [&](uint32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at], &v, sizeof v);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(world_save_class_sized_section_bytes(k) < 8 || refused(0u),
                  "PK a null or repeated id in the section is REFUSED whole");
            check(refused(0x7FFFFFF0u), "PK an id naming no unit is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PL (BL-1749; MILITARY.md § Battles, "Sub-units") - v103 appends each unit's sub-units
    // and each battle's day records. They round-trip by value; v102 is the strict prefix
    // and reads with neither; a malformed record refuses the stream whole.
    // -----------------------------------------------------------------------
    {
        static_assert(world_save_version == k_world_save_version_deeds /* BL-1968 (v131) the deed record */ && k_world_save_version_deeds == k_world_save_version_conscript_musters + 1 && k_world_save_version_pre_deeds == k_world_save_version_conscript_musters /* v130 the call-ups */ && k_world_save_version_conscript_musters == k_world_save_version_fit_days + 1 /* v129 the fitting days */ && k_world_save_version_fit_days == k_world_save_version_orbital + 1 /* v128 the orbital markets */ && k_world_save_version_pre_orbital == k_world_save_version_shq /* BL-1868 (v125) the SHQ stockpiles */ && k_world_save_version_shq == k_world_save_version_upgrade_sites + 1 && k_world_save_version_upgrade_sites == k_world_save_version_pre_shq /* BL-1931 (v124) the upgrade sites */ && k_world_save_version_upgrade_sites == k_world_save_version_engines + 1 && k_world_save_version_engines == k_world_save_version_rockets + 1 && k_world_save_version_rockets == k_world_save_version_qualification_score + 1 /* BL-1885 (v121) the qualification score */ && k_world_save_version_qualification_score == k_world_save_version_held_research + 1 /* NR-1412 (v120) the held seats' research queues */ && k_world_save_version_held_research == k_world_save_version_rival_held + 1 /* BL-1880 (v119) the seats held by the rival layer */ && k_world_save_version_rival_held == k_world_save_version_seat_views + 1 /* BL-1882 (v118) the seat views, no section */ && k_world_save_version_seat_views == k_world_save_version_seats + 1 /* BL-1899 (v117) the seat set */ && k_world_save_version_seats == k_world_save_version_antimatter + 1 /* BL-1899 (v117) over BL-1894 (v116) antimatter, no section */ && k_world_save_version_antimatter == k_world_save_version_late_chain + 1 && k_world_save_version_late_chain == k_world_save_version_intelligence + 1 && k_world_save_version_intelligence == k_world_save_version_era_goods + 1 && k_world_save_version_era_goods == k_world_save_version_carve_pricing + 1 && k_world_save_version_carve_pricing == k_world_save_version_pre_era_goods /* BL-1841 (v112) the carve pricing */ && k_world_save_version_carve_pricing == k_world_save_version_migration_carry + 1 && k_world_save_version_migration_carry == 111 /* BL-1840 (v111) the migration carry */ && k_world_save_version_migration_carry == k_world_save_version_space_raises + 1 /* BL-1828 (v110) the space raise queue */ && k_world_save_version_space_raises == k_world_save_version_design_labels + 1 /* BL-1819 (v109) the design labels */ && k_world_save_version_design_labels == k_world_save_version_province_prospects + 1 && k_world_save_version_province_prospects == k_world_save_version_space_books + 1 && k_world_save_version_space_books == k_world_save_version_signal_retired + 1 /* BL-1801 (v106), no section */ && k_world_save_version_signal_retired == k_world_save_version_build_queue + 1 /* the build queue (v105) */ && k_world_save_version_sub_units == 103
                          && k_world_save_version_pre_sub_units == 102
                          && world_stream_has_sub_units(103) && !world_stream_has_sub_units(102),
                      "PL pins v103 as the sub-units over v102");
        world k = w;
        check(!k.units.empty() && k.tiles.count(777) != 0, "PL anchor: the fixture has a land unit and tile 777");
        if (!k.units.empty() && k.tiles.count(777) != 0)
        {
            const entity_id uid = k.units.begin()->first;
            k.units.at(uid).sub_units = { { 7, 3500 }, { 5, 0 }, { 0, 0 } };
            active_battle ab;
            ab.tile = ab.ground_tile = 777;
            ab.attacker = 11;
            ab.defender = 22;
            battle_day_record d1;
            d1.attacker_readiness = 640;
            d1.defender_readiness = 910;
            d1.entrenched         = 1;  // BL-1750: the dug-in flag and the losses ride too
            d1.attacker_lost      = 37;
            d1.defender_lost      = 12;
            d1.units = { { uid, 0, { { 7, 3500 }, { 5, 0 } } } };
            ab.days = { d1 };
            k.battles = { ab };
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1)
                      && back.units.at(uid).sub_units == k.units.at(uid).sub_units
                      && back.battles.size() == 1 && back.battles[0].days == ab.days,
                  "PL a unit's sub-units and a battle's day record round-trip by value (bytes and hash equal)");
            world bare = k;
            bare.units.at(uid).sub_units.clear();
            check(bare.state_hash(1) != k.state_hash(1), "PL a unit's sub-units move state_hash");
            world nodays = k;
            nodays.battles[0].days.clear();
            check(nodays.state_hash(1) == k.state_hash(1), "PL the day record does not (a display buffer)");
            std::ostringstream o102(std::ios::binary);
            write_world_snapshot_pre_sub_units(k, o102);
            world w102;
            const bool ok102 = from_bytes(o102.str(), w102);
            check(ok102 && o102.str().size() + world_save_sub_unit_section_bytes(k) + (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */) == b.size()
                      && w102.units.at(uid).sub_units.empty() && w102.battles.size() == 1
                      && w102.battles[0].days.empty(),
                  "PL a v102 stream (the strict prefix) reads with no sub-units and no day record");
            // The tail: nb(4), nd(4), the day (21: two readinesses, BL-1750's flag and two
            // losses, the unit count), its unit: id(4) side(1) n(1) 2 x (u16, i32).
            const auto refused_at = [&](std::size_t from_end, const void* v, std::size_t len) {
                std::string bad = b;
                std::memcpy(&bad[b.size() - (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) - from_end], v, len); // the build queue (v105) follows
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const int32_t big = 5001;  // 5 elements hold at most 5000
            const uint8_t side2 = 2, n0 = 0;
            const uint32_t nb2 = 2;
            const int32_t r1001 = 1001;
            check(refused_at(4, &big, 4), "PL a pool above 1000 x its elements is REFUSED whole");
            check(refused_at(14, &side2, 1), "PL a side other than 0 or 1 is REFUSED whole");
            check(refused_at(13, &n0, 1), "PL a unit with no sub-units in a record is REFUSED whole");
            check(refused_at(47, &nb2, 4), "PL a battle count unlike the stream's is REFUSED whole");
            check(refused_at(39, &r1001, 4), "PL a side readiness above 1000 is REFUSED whole");
            const uint8_t ent2 = 2;
            const int32_t neg = -1;
            check(refused_at(31, &ent2, 1), "PL a dug-in flag other than 0 or 1 is REFUSED whole (BL-1750)");
            check(refused_at(30, &neg, 4), "PL a negative loss is REFUSED whole (BL-1750)");
        }
    }

    // -----------------------------------------------------------------------
    // PQ (the build queue; Ben, 2026-11-25; PRODUCTION.md § The build queue) -- v105 appends
    // the queued orders after v103's sub-units (v104 adds no section). An order round-trips in issue order with its
    // held cost; v104 is the strict prefix and reads as a world with nothing queued; a
    // malformed section is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(world_save_version == k_world_save_version_deeds /* BL-1968 (v131) the deed record */ && k_world_save_version_deeds == k_world_save_version_conscript_musters + 1 && k_world_save_version_pre_deeds == k_world_save_version_conscript_musters /* v130 the call-ups */ && k_world_save_version_conscript_musters == k_world_save_version_fit_days + 1 /* v129 the fitting days */ && k_world_save_version_fit_days == k_world_save_version_orbital + 1 /* v128 the orbital markets */ && k_world_save_version_pre_orbital == k_world_save_version_shq /* BL-1868 (v125) the SHQ stockpiles */ && k_world_save_version_shq == k_world_save_version_upgrade_sites + 1 && k_world_save_version_upgrade_sites == k_world_save_version_pre_shq /* BL-1931 (v124) the upgrade sites */ && k_world_save_version_upgrade_sites == k_world_save_version_engines + 1 && k_world_save_version_engines == k_world_save_version_rockets + 1 && k_world_save_version_rockets == k_world_save_version_qualification_score + 1 /* BL-1885 (v121) the qualification score */ && k_world_save_version_qualification_score == k_world_save_version_held_research + 1 /* NR-1412 (v120) the held seats' research queues */ && k_world_save_version_held_research == k_world_save_version_rival_held + 1 /* BL-1880 (v119) the seats held by the rival layer */ && k_world_save_version_rival_held == k_world_save_version_seat_views + 1 /* BL-1882 (v118) the seat views, no section */ && k_world_save_version_seat_views == k_world_save_version_seats + 1 /* BL-1899 (v117) the seat set */ && k_world_save_version_seats == k_world_save_version_antimatter + 1 /* BL-1899 (v117) over BL-1894 (v116) antimatter, no section */ && k_world_save_version_antimatter == k_world_save_version_late_chain + 1 && k_world_save_version_late_chain == k_world_save_version_intelligence + 1 && k_world_save_version_intelligence == k_world_save_version_era_goods + 1 && k_world_save_version_era_goods == k_world_save_version_carve_pricing + 1 && k_world_save_version_carve_pricing == k_world_save_version_pre_era_goods /* BL-1841 (v112) the carve pricing */ && k_world_save_version_carve_pricing == k_world_save_version_migration_carry + 1 && k_world_save_version_migration_carry == 111 /* BL-1840 (v111) the migration carry */ && k_world_save_version_migration_carry == k_world_save_version_space_raises + 1 /* BL-1828 (v110) the space raise queue */ && k_world_save_version_space_raises == k_world_save_version_design_labels + 1 /* BL-1819 (v109) the design labels */ && k_world_save_version_design_labels == k_world_save_version_province_prospects + 1 && k_world_save_version_province_prospects == k_world_save_version_space_books + 1 && k_world_save_version_space_books == k_world_save_version_signal_retired + 1 /* BL-1801 (v106), no section */ && k_world_save_version_signal_retired == k_world_save_version_build_queue + 1
                          && k_world_save_version_pre_build_queue == 104
                          && world_stream_has_build_queue(105) && !world_stream_has_build_queue(104),
                      "PQ pins v105 as the build queue over v104");
        world k = w;
        entity_id nation = null_entity, tile = null_entity;
        for (const auto& [nid, n] : k.nations) { (void)n; nation = nid; break; }
        for (const auto& [tid, t] : k.tiles) { (void)t; tile = tid; break; }
        check(nation != null_entity && tile != null_entity, "PQ the world has a nation and a tile");
        if (nation != null_entity && tile != null_entity)
        {
            world::queued_build a, c;
            a.nation = nation; a.tile = tile; a.type = building_type::extraction_site;
            a.target = resource_type::iron_ore; a.escrow = 1250.5f;
            c.nation = nation; c.tile = tile; c.type = building_type::processing_facility;
            c.recipe = 3; c.escrow = 0.0f;
            k.build_queue = { a, c };
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1)
                      && back.build_queue.size() == 2
                      && back.build_queue[0].type == building_type::extraction_site
                      && back.build_queue[0].escrow == 1250.5f
                      && back.build_queue[1].type == building_type::processing_facility
                      && back.build_queue[1].recipe == 3 && back.build_queue[1].tile == tile
                      && world_save_build_queue_section_bytes(k) == 4 + 2 * 16,
                  "PQ the v105 section round-trips each order in issue order (bytes and hash equal)");
            check(k.state_hash(1) != w.state_hash(1), "PQ a world with an order hashes apart from one without");

            std::ostringstream o101(std::ios::binary);
            write_world_snapshot_pre_build_queue(k, o101);
            world w101;
            const bool ok101 = from_bytes(o101.str(), w101);
            check(ok101 && w101.build_queue.empty()
                      && o101.str().size() + (world_save_build_queue_section_bytes(k) + world_save_space_books_section_bytes(k) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */) == b.size(),
                  "PQ a v104 stream (the strict prefix) reads as a world with nothing queued");

            // Refusals: the last order starts 16 bytes before the v107 space books (BL-1802).
            const std::size_t at = b.size() - world_save_space_books_section_bytes(k) - world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ - world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ - (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */ - 16;
            const auto refused = [&](std::size_t off, const void* v, std::size_t n) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, n);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const uint32_t no_id = 0x7FFFFFF0u;
            const uint8_t  none_type = 0, bad_good = 0xFF;
            const float    neg = -1.0f, nan = std::numeric_limits<float>::quiet_NaN();
            check(refused(0, &no_id, 4), "PQ an order naming no nation is REFUSED whole");
            check(refused(4, &no_id, 4), "PQ an order naming no tile is REFUSED whole");
            check(refused(8, &none_type, 1), "PQ an order of no building type is REFUSED whole");
            check(refused(9, &bad_good, 1), "PQ an order naming no good is REFUSED whole");
            check(refused(12, &neg, 4) && refused(12, &nan, 4), "PQ a negative or NaN held cost is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PS (BL-1802; FINANCE.md § The monthly return) -- v107 appends the space books: the
    // space part of each nation's unbooked upkeep. It round-trips; v106 is the strict prefix
    // and reads with no space part; a part above the upkeep it belongs to is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_space_books == 107 && k_world_save_version_pre_space_books == 106
                          && world_stream_has_space_books(107) && !world_stream_has_space_books(106),
                      "PS pins v107 as the space books over v106");
        world k = w;
        entity_id nation = null_entity;
        for (const auto& [nid, n] : k.nations) { (void)n; if (nation == null_entity || nid < nation) nation = nid; }
        check(nation != null_entity, "PS the world has a nation");
        if (nation != null_entity)
        {
            nation_component& nc = k.nations.at(nation);
            nc.upkeep_unbooked = 120.25;
            nc.space_unbooked  = 80.5;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.nations.at(nation).space_unbooked == 80.5 && back.nations.at(nation).upkeep_unbooked == 120.25
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && world_save_space_books_section_bytes(k) == 4 + 12,
                  "PS the v107 section round-trips the space part (bytes and hash equal)");
            std::ostringstream o106(std::ios::binary);
            write_world_snapshot_pre_space_books(k, o106);
            world w106;
            const bool ok106 = from_bytes(o106.str(), w106);
            check(ok106 && w106.nations.at(nation).space_unbooked == 0.0
                      && w106.nations.at(nation).upkeep_unbooked == 120.25
                      && o106.str().size() + world_save_space_books_section_bytes(k) + world_save_province_prospects_section_bytes(k) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */ == b.size(),
                  "PS a v106 stream (the strict prefix) reads with no space part split out");
            const auto refused = [&](double v) {
                std::string bad = b;
                std::memcpy(&bad[b.size() - world_save_province_prospects_section_bytes(k) /* BL-1798: v108 follows */ - world_save_design_labels_section_bytes(k) /* BL-1819 (v109) */ - (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */ - 8], &v, 8);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused(120.5) && refused(-1.0) && refused(std::numeric_limits<double>::quiet_NaN()),
                  "PS a space part above its upkeep, negative or NaN is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PT (BL-1819; SPACE_FLEETS.md § A space unit is raised to a design) -- v109 appends the
    // space design labels: a saved design's name and obsolete mark. They round-trip; v108 is
    // the strict prefix and reads with no label; a label on a hull with no saved design, an
    // obsolete byte past 1 or an illegal name is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_design_labels == 109 && k_world_save_version_pre_design_labels == 108
                          && world_stream_has_design_labels(109) && !world_stream_has_design_labels(108),
                      "PT pins v109 as the design labels over v108");
        world k = w;
        entity_id nation = null_entity;
        for (const auto& [nid, n] : k.nations) { (void)n; if (nation == null_entity || nid < nation) nation = nid; }
        check(nation != null_entity, "PT the world has a nation");
        // A valid Frigate design: the first catalogue item each slot admits.
        space_design d{};
        d.fill(k_no_space_item);
        const auto& cat = space_item_catalogue();
        for (std::size_t sl = 0; sl < space_unit_slot_count; ++sl)
        {
            if (!space_hull_has_slot(space_hull::frigate, static_cast<space_unit_slot>(sl)))
                continue;
            for (std::size_t i = 0; i < cat.size(); ++i)
                if (static_cast<std::size_t>(cat[i].slot) == sl
                    && (cat[i].hull_mask & (1u << static_cast<unsigned>(space_hull::frigate))) != 0)
                {
                    d[sl] = static_cast<uint8_t>(i);
                    break;
                }
        }
        check(evaluate_space_design(space_hull::frigate, d).valid, "PT a valid Frigate design is staged");
        if (nation != null_entity)
        {
            k.space_unit_designs[nation][static_cast<uint8_t>(space_hull::frigate)] = d;
            const std::size_t bare = world_save_design_labels_section_bytes(k);
            check(set_space_design_name(k, nation, space_hull::frigate, "Lancer") == space_unit_result::ok
                      && set_space_design_obsolete(k, nation, space_hull::frigate, true) == space_unit_result::ok
                      && set_space_design_name(k, nation, space_hull::lander, "X") != space_unit_result::ok,
                  "PT a design takes a name and an obsolete mark; a hull with no design takes neither");
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            const space_design_label* l = ok ? space_design_label_of(back, nation, space_hull::frigate) : nullptr;
            check(ok && l != nullptr && l->name == "Lancer" && l->obsolete
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && bare == 4 && world_save_design_labels_section_bytes(k) == 4 + 8 + (1 + 1 + 4 + 6),
                  "PT the v109 section round-trips a name and an obsolete mark (bytes and hash equal)");
            std::ostringstream o108(std::ios::binary);
            write_world_snapshot_pre_design_labels(k, o108);
            world w108;
            const bool ok108 = from_bytes(o108.str(), w108);
            check(ok108 && w108.space_design_labels.empty()
                      && o108.str().size() + world_save_design_labels_section_bytes(k)
                                 + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) /* BL-1828 (v110) */ == b.size(),
                  "PT a v108 stream (the strict prefix) reads with no design named or obsolete");
            // The label's bytes, from the end of the v109 section: u8 hull, u8 obsolete, u32
            // len, "Lancer" (BL-1828: the v110 section follows).
            const std::size_t at = b.size() - (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) - (1 + 1 + 4 + 6);
            const auto refused = [&](std::size_t off, uint8_t v) {
                std::string bad = b;
                bad[at + off] = static_cast<char>(v);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused(0, static_cast<uint8_t>(space_hull::lander)) && refused(1, 2) && refused(6, 0x07),
                  "PT a label on a hull with no design, an obsolete byte past 1 or a control byte in the name is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PU (BL-1828; SPACE_FLEETS.md § Raising and launching) -- v110 appends the space hulls
    // under construction. A queued hull round-trips; v109 is the strict prefix and reads with
    // nothing under construction; days left past days total, no build days, or a docked or
    // travelling hull is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_space_raises == 110 && k_world_save_version_pre_space_raises == 109
                          && world_stream_has_space_raises(110) && !world_stream_has_space_raises(109),
                      "PU pins v110 as the space raise queue over v109");
        world k = w;
        entity_id nation = null_entity, body = null_entity, site = null_entity;
        for (const auto& [nid, n] : k.nations) { (void)n; if (nation == null_entity || nid < nation) nation = nid; }
        for (const auto& [bid, b] : k.bodies)
            if (b.type != body_type::star) { body = bid; break; }
        for (const auto& [bid, b] : k.buildings) { (void)b; site = bid; break; }
        check(nation != null_entity && body != null_entity && site != null_entity,
              "PU the world has a nation, a body and a building");
        space_design d{};
        d.fill(k_no_space_item);
        const auto& cat = space_item_catalogue();
        for (std::size_t sl = 0; sl < space_unit_slot_count; ++sl)
        {
            if (!space_hull_has_slot(space_hull::hauler, static_cast<space_unit_slot>(sl)))
                continue;
            for (std::size_t i = 0; i < cat.size(); ++i)
                if (static_cast<std::size_t>(cat[i].slot) == sl
                    && (cat[i].hull_mask & (1u << static_cast<unsigned>(space_hull::hauler))) != 0)
                {
                    d[sl] = static_cast<uint8_t>(i);
                    break;
                }
        }
        const space_design_stats st = evaluate_space_design(space_hull::hauler, d);
        check(st.valid, "PU a valid Hauler design is staged");
        if (nation != null_entity && body != null_entity && site != null_entity && st.valid)
        {
            const std::size_t bare = world_save_space_raises_section_bytes(k);
            space_raise_order o;
            o.unit.id          = k.create_entity();
            o.unit.owner       = nation;
            o.unit.hull        = space_hull::hauler;
            o.unit.design      = d;
            o.unit.state       = space_unit_state::idle;
            o.unit.node        = {body, orbital_node_kind::low_orbit};
            o.unit.dest        = o.unit.node;
            o.unit.propellant  = st.tank;
            o.unit.hull_points = st.hull_points;
            o.unit.crew        = st.crew;
            o.unit.upkeep      = st.upkeep;
            o.site       = site;
            o.days_total = space_hull_build_days(space_hull::hauler);
            o.days_left  = o.days_total - 7;
            k.space_raises.emplace(o.unit.id, o);
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            const auto it = ok ? back.space_raises.find(o.unit.id) : back.space_raises.end();
            check(ok && it != back.space_raises.end() && it->second.days_left == o.days_left
                      && it->second.days_total == o.days_total && it->second.site == site
                      && it->second.unit.crew == st.crew && back.space_units.count(o.unit.id) == 0
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && bare == 4 && world_save_space_raises_section_bytes(k) == 4 + 53,
                  "PU the v110 section round-trips a hull under construction (bytes and hash equal)");
            std::ostringstream o109(std::ios::binary);
            write_world_snapshot_pre_space_raises(k, o109);
            world w109;
            const bool ok109 = from_bytes(o109.str(), w109);
            check(ok109 && w109.space_raises.empty()
                      && o109.str().size() + (world_save_space_raises_section_bytes(k) + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) /* BL-1840 (v111) */) == b.size(),
                  "PU a v109 stream (the strict prefix) reads with nothing under construction");
            // The record is the last 53 bytes: id 4, owner 4, hull 1, design 6, state 1 (at 15),
            // ..., days left (at 45), days total (at 49).
            const std::size_t at = b.size() - (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840: v111 follows */ - 53;
            const auto refused_i32 = [&](std::size_t off, int32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], &v, 4);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const auto refused_u8 = [&](std::size_t off, uint8_t v) {
                std::string bad = b;
                bad[at + off] = static_cast<char>(v);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused_i32(45, o.days_total + 1) && refused_i32(49, 0)
                      && refused_u8(15, static_cast<uint8_t>(space_unit_state::docked))
                      && refused_u8(15, static_cast<uint8_t>(space_unit_state::in_transit)),
                  "PU days left past days total, no build days, or a docked or travelling hull is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PV (BL-1840 (migration own nation monthly); POPULATION.md § Migration) -- v111 appends
    // the migration carry. A carry round-trips; v110 is the strict prefix and reads with every
    // carry 0; a zero carry or one of a whole head or more is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_migration_carry == 111 && k_world_save_version_pre_migration_carry == 110
                          && world_stream_has_migration_carry(111) && !world_stream_has_migration_carry(110),
                      "PV pins v111 as the migration carry over v110");
        world k = w;
        entity_id cid = null_entity;
        for (const auto& [id, pc] : k.population_centres) { (void)pc; if (cid == null_entity || id < cid) cid = id; }
        check(cid != null_entity, "PV the world has a population centre");
        if (cid != null_entity)
        {
            const std::size_t bare = world_save_migration_carry_section_bytes(k);
            k.population_centres.at(cid).migration_carry_ppb = 123456789u;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.population_centres.count(cid) != 0
                      && back.population_centres.at(cid).migration_carry_ppb == 123456789u
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && bare == 4 && world_save_migration_carry_section_bytes(k) == 4 + 8,
                  "PV the v111 section round-trips a migration carry (bytes and hash equal)");
            world zero = k;
            zero.population_centres.at(cid).migration_carry_ppb = 0;
            check(zero.state_hash(1) != k.state_hash(1),
                  "PV a non-zero carry is folded into the state hash");
            std::ostringstream o110(std::ios::binary);
            write_world_snapshot_pre_migration_carry(k, o110);
            world w110;
            const bool ok110 = from_bytes(o110.str(), w110);
            check(ok110 && w110.population_centres.at(cid).migration_carry_ppb == 0
                      && o110.str().size() + (world_save_migration_carry_section_bytes(k) + (world_save_carve_pricing_section_bytes(k) /* BL-1841 (v112) */ + world_save_era_goods_bytes(k) /* BL-1891 (v113) */ + world_save_seats_section_bytes(k) /* BL-1899 (v117) */ + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */)) == b.size(),
                  "PV a v110 stream (the strict prefix) reads with every carry 0");
            // The record is the last 8 bytes before BL-1841's v112 section: id 4, carry 4 (at 4).
            const std::size_t at = b.size() - (world_save_carve_pricing_section_bytes(k) + (world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) - 8;
            const auto refused_u32 = [&](std::size_t off, uint32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], &v, 4);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused_u32(4, 0) && refused_u32(4, 1000000000u) && refused_u32(0, 0),
                  "PV a zero carry, a carry of a whole head or a null centre is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PW (BL-1891; RESOURCES.md § Era goods) -- v113 appends batteries and solar panels to
    // resource_type, widening every per-resource array 56 -> 58; no section is added. The new
    // goods round-trip by value, the carve pricing's count is the stream's width, and a v112
    // stream reads 56 wide, the new goods zero - and priced from the authored table when the
    // loader is handed one, as the kit goods are.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_era_goods == 113 && k_world_save_version_pre_era_goods == 112
                          && world_stream_resource_width(112) == k_resource_count_pre_era_goods
                          && world_stream_resource_width(113) == k_resource_count_pre_intelligence
                          && k_resource_count_pre_era_goods == 56 && k_resource_count_pre_intelligence == 58,
                      "PW pins v113 as the era goods' widening over v112");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets) { (void)m; if (mid == null_entity || id < mid) mid = id; }
        entity_id bid = null_entity;
        for (const auto& [id, b] : k.bodies) { (void)b; if (bid == null_entity || id < bid) bid = id; }
        check(mid != null_entity && bid != null_entity, "PW the world has a market and a body");
        if (mid != null_entity && bid != null_entity)
        {
            const std::size_t ba = static_cast<std::size_t>(resource_type::batteries);
            const std::size_t sp = static_cast<std::size_t>(resource_type::solar_panels);
            k.markets.at(mid).base_price[ba] = 10.4f;
            k.markets.at(mid).base_price[sp] = 16.5f;
            k.markets.at(mid).price[ba]      = 11.25f;
            k.carve_pricing.body = bid;
            k.carve_pricing.base_price.fill(1.5f);
            k.carve_pricing.base_price[ba] = 10.4f;
            k.carve_pricing.base_price[sp] = 16.5f;
            k.carve_pricing.endemics = { 3, 7 };
            k.carve_pricing.endemic_source_price  = 2.0f;
            k.carve_pricing.endemic_distance_gain = 0.5f;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.markets.at(mid).base_price[ba] == 10.4f
                      && back.markets.at(mid).base_price[sp] == 16.5f
                      && back.markets.at(mid).price[ba] == 11.25f
                      && back.carve_pricing == k.carve_pricing
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "PW the era goods and a 58-wide carve pricing round-trip (bytes and hash equal)");

            std::ostringstream o112(std::ios::binary);
            write_world_snapshot_pre_era_goods(k, o112);
            world w112;
            const bool ok112 = from_bytes(o112.str(), w112);
            check(ok112 && w112.markets.at(mid).base_price[ba] == 0.0f
                      && w112.markets.at(mid).base_price[sp] == 0.0f
                      && w112.carve_pricing.base_price[ba] == 0.0f
                      && w112.carve_pricing.base_price[sp] == 0.0f
                      && w112.carve_pricing.base_price[0] == 1.5f
                      && w112.carve_pricing.endemics == k.carve_pricing.endemics
                      && o112.str().size() + world_save_era_goods_bytes(k) + 4 * (resource_count - k_resource_count_pre_era_goods) + world_save_seats_section_bytes(k) + (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) + world_save_held_research_section_bytes(k) /* the multiplayer merge: v117..v120 follow */ == b.size()
                      && world_save_era_goods_bytes(k) > 0,
                  "PW a v112 stream reads 56 wide: the era goods zero, everything else as written");

            std::array<float, resource_count> table{};
            table[ba] = 10.4f;
            table[sp] = 16.5f;
            world priced;
            std::istringstream in(o112.str(), std::ios::binary);
            const bool okp = read_world_snapshot(priced, in, nullptr, &table);
            check(okp && priced.markets.at(mid).base_price[ba] == 10.4f
                      && priced.markets.at(mid).base_price[sp] == 16.5f
                      && priced.markets.at(mid).price[ba] == 10.4f,
                  "PW with the authored table a v112 world's markets price the era goods");

            // The carve pricing's count is the stream's width: a 56 in a v113 stream is refused.
            const std::size_t at = b.size() - world_save_carve_pricing_section_bytes(k) + 4 - world_save_seats_section_bytes(k) - (world_save_rival_held_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + tail_from_rockets(k) /* BL-1920 (v122) */) - world_save_held_research_section_bytes(k) /* the multiplayer merge: v117..v120 follow */;
            std::string bad = b;
            const uint32_t narrow = static_cast<uint32_t>(k_resource_count_pre_era_goods);
            std::memcpy(&bad[at], &narrow, 4);
            world sentinel;
            check(!from_bytes(bad, sentinel) && sentinel.tiles.empty(),
                  "PW a carve pricing count other than the stream's width is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // PX (BL-1892; RESOURCES.md § Era goods) -- v114 appends intelligence, widening every
    // per-resource array 58 -> 59; no section is added. A v113 stream reads 58 wide, the new
    // good zero, everything else as written.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_intelligence == 114 && k_world_save_version_pre_intelligence == 113
                          && world_stream_resource_width(113) == k_resource_count_pre_intelligence
                          && k_resource_count_pre_intelligence == 58,
                      "PX pins v114 as intelligence's widening over v113");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets) { (void)m; if (mid == null_entity || id < mid) mid = id; }
        check(mid != null_entity, "PX the world has a market");
        if (mid != null_entity)
        {
            const std::size_t in = static_cast<std::size_t>(resource_type::intelligence);
            const std::size_t ba = static_cast<std::size_t>(resource_type::batteries);
            k.markets.at(mid).base_price[in] = 11.3f;
            k.markets.at(mid).base_price[ba] = 10.4f;
            const std::string b = to_bytes(k);
            world back;
            check(from_bytes(b, back) && back.markets.at(mid).base_price[in] == 11.3f
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "PX intelligence round-trips (bytes and hash equal)");
            std::ostringstream o113(std::ios::binary);
            write_world_snapshot_pre_intelligence(k, o113);
            world w113;
            check(from_bytes(o113.str(), w113) && w113.markets.at(mid).base_price[in] == 0.0f
                      && w113.markets.at(mid).base_price[ba] == 10.4f,
                  "PX a v113 stream reads 58 wide: intelligence zero, batteries as written");
        }
    }


    // -----------------------------------------------------------------------
    // PY (BL-1893; RESOURCES.md § Era goods) -- v115 appends the late Early Space chain, widening every
    // per-resource array 59 -> 65; no section is added. A v114 stream reads 59 wide, the six
    // new goods zero, everything else as written.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_late_chain == 115 && k_world_save_version_pre_late_chain == 114
                          && world_stream_resource_width(114) == k_resource_count_pre_late_chain
                          && k_resource_count_pre_late_chain == 59,
                      "PY pins v115 as the late chain's widening over v114");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets) { (void)m; if (mid == null_entity || id < mid) mid = id; }
        check(mid != null_entity, "PY the world has a market");
        if (mid != null_entity)
        {
            const std::size_t in = static_cast<std::size_t>(resource_type::fusion_cells);
            const std::size_t ba = static_cast<std::size_t>(resource_type::intelligence);
            k.markets.at(mid).base_price[in] = 40.0f;
            k.markets.at(mid).base_price[ba] = 11.3f;
            const std::string b = to_bytes(k);
            world back;
            check(from_bytes(b, back) && back.markets.at(mid).base_price[in] == 40.0f
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "PY fusion cells round-trip (bytes and hash equal)");
            std::ostringstream o114(std::ios::binary);
            write_world_snapshot_pre_late_chain(k, o114);
            world w114;
            check(from_bytes(o114.str(), w114) && w114.markets.at(mid).base_price[in] == 0.0f
                      && w114.markets.at(mid).base_price[ba] == 11.3f,
                  "PY a v114 stream reads 59 wide: fusion cells zero, intelligence as written");
        }
    }

    // -----------------------------------------------------------------------
    // PZ (BL-1894; RESOURCES.md § Era goods) -- v116 appends antimatter, widening every
    // per-resource array 65 -> 66; no section is added. A v115 stream reads 65 wide, the
    // new good zero, everything else as written.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_antimatter == 116 && k_world_save_version_pre_antimatter == 115
                          && world_stream_resource_width(115) == k_resource_count_pre_antimatter
                          && k_resource_count_pre_antimatter == 65,
                      "PZ pins v116 as antimatter's widening over v115");
        world k = w;
        entity_id mid = null_entity;
        for (const auto& [id, m] : k.markets) { (void)m; if (mid == null_entity || id < mid) mid = id; }
        check(mid != null_entity, "PZ the world has a market");
        if (mid != null_entity)
        {
            const std::size_t in = static_cast<std::size_t>(resource_type::antimatter);
            const std::size_t ba = static_cast<std::size_t>(resource_type::fusion_cells);
            k.markets.at(mid).base_price[in] = 900.0f;
            k.markets.at(mid).base_price[ba] = 40.0f;
            const std::string b = to_bytes(k);
            world back;
            check(from_bytes(b, back) && back.markets.at(mid).base_price[in] == 900.0f
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "PZ antimatter round-trips (bytes and hash equal)");
            std::ostringstream o115(std::ios::binary);
            write_world_snapshot_pre_antimatter(k, o115);
            world w115;
            check(from_bytes(o115.str(), w115) && w115.markets.at(mid).base_price[in] == 0.0f
                      && w115.markets.at(mid).base_price[ba] == 40.0f,
                  "PZ a v115 stream reads 65 wide: antimatter zero, fusion cells as written");
        }
    }

    // -----------------------------------------------------------------------
    // QA (BL-1899 (N seats); MULTIPLAYER_PRINCIPLES.md § Seats) -- v117 appends the seat set
    // past the first. A one-seat world writes a u32 zero and hashes exactly as it did before
    // the set; two extra seats round-trip and hash apart; v116 is the strict prefix and reads
    // as one seat; a count past five, a null, a repeat, the first seat again or an id that is
    // no nation is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_seats == 117 && k_world_save_version_pre_seats == 116
                          && world_stream_has_seats(117) && !world_stream_has_seats(116),
                      "QA pins v117 as the seat set over v116");
        world k = w;
        std::vector<entity_id> others;
        // Seats are majors only: the v117 reader refuses a minor nation as a seat.
        entity_id minor = null_entity;
        for (const auto& [nid, nc] : k.nations)
        {
            (void)nc;
            if (nid == k.player_entity) continue;
            if (is_major_nation(k, nid)) others.push_back(nid);
            else if (minor == null_entity || nid < minor) minor = nid;
        }
        std::sort(others.begin(), others.end());
        check(k.extra_seats.empty() && world_save_seats_section_bytes(k) == 4,
              "QA a one-seat world carries no extra seat (a 4-byte section)");
        check(others.size() >= 2, "QA the world has two major nations past the first seat");
        if (others.size() >= 2)
        {
            const uint64_t h1 = k.state_hash(1);
            world two = k;
            two.extra_seats = {others[1], others[0]}; // seat order, not id order
            const std::string b = to_bytes(two);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.extra_seats == two.extra_seats && back.state_hash(1) == two.state_hash(1)
                      && to_bytes(back) == b && world_save_seats_section_bytes(two) == 4 + 8 + 2 * 8 /* BL-1882: two empty views */,
                  "QA two extra seats round-trip in seat order (bytes and hash equal)");
            check(two.state_hash(1) != h1, "QA the seat set is folded into the state hash");
            world swapped = two;
            swapped.extra_seats = {others[0], others[1]};
            check(swapped.state_hash(1) != two.state_hash(1), "QA seat order is folded too");
            world emptied = two;
            emptied.extra_seats.clear();
            check(emptied.state_hash(1) == h1, "QA an emptied set hashes as the one-seat world");
            std::ostringstream o112(std::ios::binary);
            write_world_snapshot_pre_seats(two, o112);
            world w112;
            const bool ok112 = from_bytes(o112.str(), w112);
            check(ok112 && w112.extra_seats.empty() && w112.player_entity == two.player_entity
                      && o112.str().size() + world_save_seats_section_bytes(two)
                             + world_save_rival_held_section_bytes(two)
                             + world_save_qualification_score_section_bytes(two) /* BL-1885 (v121) */ + rocket_bytes(two) == b.size(), // BL-1880: v119, BL-1885: v121 and BL-1920: v122 follow
                  "QA a v116 stream (the strict prefix) reads as one seat");
            // The section: count 4, two ids, then each extra seat's views (BL-1882), before v119's (BL-1880).
            const std::size_t at = b.size() - world_save_seats_section_bytes(two)
                                 - world_save_rival_held_section_bytes(two) - world_save_qualification_score_section_bytes(two) /* BL-1885 (v121) */ - tail_from_rockets(two);
            const auto refused_u32 = [&](std::size_t off, uint32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], &v, 4);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            entity_id not_nation = 1;
            while (k.nations.count(not_nation) != 0) ++not_nation;
            check(refused_u32(0, 6) && refused_u32(4, 0) && refused_u32(8, others[1])
                      && refused_u32(4, static_cast<uint32_t>(two.player_entity))
                      && refused_u32(4, static_cast<uint32_t>(not_nation)),
                  "QA a count past five, a null, a repeat, the first seat or a non-nation is REFUSED whole");
            if (minor != null_entity)
                check(refused_u32(4, static_cast<uint32_t>(minor)), "QA a minor nation as a seat is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // QB (BL-1882 (per-seat views); MULTIPLAYER_PRINCIPLES.md § Preserve now 5 and 6) --
    // v118 grows the seat set section by each seat past the first's own views. A one-seat
    // world writes nothing more (the section stays 4 bytes) and hashes as before; a seat's
    // fog mirror and glimpses round-trip and are folded into the hash; v117 is the strict
    // prefix and reads with no seat's own views; a probe's retired phase byte, a mirror past
    // its regions, a wrong schedule word or a body that is no body is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_seat_views == 118 && k_world_save_version_pre_seat_views == 117
                          && world_stream_has_seat_views(118) && !world_stream_has_seat_views(117),
                      "QB pins v118 as the seat views over v117");
        world k = w;
        check(k.extra_seats.empty() && k.seat_views.empty() && world_save_seats_section_bytes(k) == 4,
              "QB a one-seat world holds no seat view (the section stays 4 bytes)");
        entity_id seat = null_entity;
        for (const auto& [nid, nc] : k.nations)
        {
            (void)nc;
            if (nid != k.player_entity && is_major_nation(k, nid) && (seat == null_entity || nid < seat))
                seat = nid;
        }
        entity_id body = null_entity;
        for (const auto& [bid, bc] : k.bodies)
            if (bid != k.home_body && bid != k.star_body && survey_region_count(bc.grid_width, bc.grid_height) > 1
                && (body == null_entity || bid < body))
                body = bid;
        check(seat != null_entity && body != null_entity, "QB the world has a major past the first seat and a gridded body");
        if (seat != null_entity && body != null_entity)
        {
            world two = k;
            two.extra_seats = {seat};
            const uint64_t h_bare = two.state_hash(1);
            const std::string b_bare = to_bytes(two);
            const int total = survey_region_count(two.bodies.at(body).grid_width, two.bodies.at(body).grid_height);
            survey_state st;
            st.phase           = survey_phase::scanning;
            st.regions_total   = total;
            st.regions_done    = 1;
            st.ticks_remaining = k_survey_ticks_orbit_mapped;
            two.seat_views[seat].survey[body]       = st;
            two.seat_views[seat].glimpse_tick[body] = 42;
            const survey_state first_before = two.bodies.at(body).survey;
            check(seat_survey_of(two, seat, body).regions_done == 1
                      && seat_survey_of(two, two.player_entity, body).regions_done == first_before.regions_done
                      && seat_glimpse_ticks(two, two.player_entity).count(body) == two.body_last_glimpse_tick.count(body),
                  "QB the seat's view is its own; the first seat still reads its old slots");
            const std::string b = to_bytes(two);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == two.state_hash(1)
                      && back.seat_views.count(seat) == 1
                      && back.seat_views.at(seat).survey.at(body).regions_done == 1
                      && back.seat_views.at(seat).glimpse_tick.at(body) == 42
                      && world_save_seats_section_bytes(two) == 4 + 4 + 4 + 17 + 4 + 8
                      && b.size() == b_bare.size() + 17 + 8,
                  "QB a seat's fog mirror and glimpse round-trip (bytes, hash, 25 bytes more)");
            check(two.state_hash(1) != h_bare, "QB a seat's views are folded into the state hash");
            std::ostringstream o113(std::ios::binary);
            write_world_snapshot_pre_seat_views(two, o113);
            world w113;
            const bool ok113 = from_bytes(o113.str(), w113);
            check(ok113 && w113.seat_views.empty() && w113.extra_seats == two.extra_seats
                      && w113.state_hash(1) == h_bare
                      && o113.str().size() + 4 + 17 + 4 + 8 + world_save_rival_held_section_bytes(two) + world_save_qualification_score_section_bytes(two) /* BL-1885 (v121) */ + rocket_bytes(two) == b.size(),
                  "QB a v117 stream (the strict prefix) reads with no seat's own views");
            // The view is the 33 bytes before v119's held seats (BL-1880): u32 1, body, phase,
            // total, done, ticks, u32 1, body, tick.
            const std::size_t at = b.size() - (4 + 17 + 4 + 8) - world_save_rival_held_section_bytes(two) - world_save_qualification_score_section_bytes(two) /* BL-1885 (v121) */ - tail_from_rockets(two);
            const auto refused = [&](std::size_t off, const void* v, std::size_t n) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, n);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const uint8_t  probe     = 1;
            const int32_t  past      = total + 1;
            const int32_t  no_sched  = 0;
            entity_id      not_body  = 1;
            while (two.bodies.count(not_body) != 0) ++not_body;
            const uint32_t nb32      = static_cast<uint32_t>(not_body);
            check(refused(8, &probe, 1) && refused(13, &past, 4) && refused(17, &no_sched, 4)
                      && refused(4, &nb32, 4) && refused(25, &nb32, 4),
                  "QB a probe's phase byte, a mirror past its regions, a wrong schedule word or a non-body is REFUSED whole");
        }
    }

    // QC (BL-1880 (dropped-seat AI); MULTIPLAYER_PRINCIPLES.md § A dropped seat) -- v119 appends
    // the seats held by the rival layer. A world with no drop writes a u32 zero and hashes
    // exactly as before; a held seat round-trips and hashes apart; v118 is the strict prefix
    // and reads as no seat held; a count past the extra seats, a null, an id that is no extra
    // seat, the first seat or a descending pair is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_rival_held == 119 && k_world_save_version_pre_rival_held == 118
                          && world_stream_has_rival_held(119) && !world_stream_has_rival_held(118),
                      "QC pins v119 as the rival-held seats over v118");
        world k = w;
        std::vector<entity_id> others;
        for (const auto& [nid, nc] : k.nations)
        {
            (void)nc;
            if (nid != k.player_entity && is_major_nation(k, nid)) others.push_back(nid);
        }
        std::sort(others.begin(), others.end());
        check(k.rival_held_seats.empty() && world_save_rival_held_section_bytes(k) == 4,
              "QC a world with no drop holds no seat for the rival layer (a 4-byte section)");
        if (others.size() >= 2)
        {
            world two = k;
            two.extra_seats = {others[1], others[0]};
            const uint64_t h_seated = two.state_hash(1);
            world held = two;
            held.rival_held_seats = {others[0], others[1]};
            const std::string b = to_bytes(held);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.rival_held_seats == held.rival_held_seats && back.state_hash(1) == held.state_hash(1)
                      && to_bytes(back) == b && world_save_rival_held_section_bytes(held) == 4 + 8,
                  "QC two held seats round-trip (bytes and hash equal)");
            check(held.state_hash(1) != h_seated, "QC the held set is folded into the state hash");
            world released = held;
            released.rival_held_seats.clear();
            check(released.state_hash(1) == h_seated
                      && to_bytes(released).size() + 8 + world_save_held_research_section_bytes(held) == b.size(),
                  "QC an emptied held set hashes and sizes as a world with no drop");
            check(!is_seated(held, others[0]) && holds_seat(held, others[0]) && is_seated(two, others[0])
                      && seated_nations(held).size() == 1 && seated_nations(two).size() == 3,
                  "QC a held seat is not seated to the simulation, and still holds its seat");
            std::ostringstream o113(std::ios::binary);
            write_world_snapshot_pre_rival_held(held, o113);
            const std::size_t v116_bytes = world_save_held_research_section_bytes(held) // NR-1412
                                         + world_save_qualification_score_section_bytes(held) /* BL-1885 (v121) */ + tail_from_rockets(held); // BL-1920
            world w113;
            const bool ok113 = from_bytes(o113.str(), w113);
            check(ok113 && w113.rival_held_seats.empty() && w113.extra_seats == held.extra_seats
                      && o113.str().size() + world_save_rival_held_section_bytes(held) + v116_bytes + world_save_rocket_width_bytes(held) == b.size(),
                  "QC a v118 stream (the strict prefix) reads as no seat held");
            const std::size_t at = b.size() - world_save_rival_held_section_bytes(held) - v116_bytes;
            const auto refused_u32 = [&](std::size_t off, uint32_t v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], &v, 4);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            check(refused_u32(0, 3) && refused_u32(4, 0) && refused_u32(4, others[1])
                      && refused_u32(4, static_cast<uint32_t>(held.player_entity))
                      && (others.size() < 3 || refused_u32(8, static_cast<uint32_t>(others[2]))),
                  "QC a count past the extra seats, a null, a repeat, the first seat or a non-seat is REFUSED whole");
        }
    }

    // QD (NR-1412, Ben 2026-12-14: "Clear research too") -- v120 appends, per held seat, the
    // research queue its human left at the handover. A handover keeps the queue; the rejoin
    // drops every entry the layer added and keeps the human's in order; the kept queues
    // round-trip and hash; v119 is the strict prefix and reads as empty kept queues; an
    // index past its tree or a count past the tree is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_held_research == 120 && k_world_save_version_pre_held_research == 119
                          && world_stream_has_held_research(120) && !world_stream_has_held_research(119),
                      "QD pins v120 as the held seats' research queues over v119");
        world k = w;
        std::vector<entity_id> others;
        for (const auto& [nid, nc] : k.nations)
        {
            (void)nc;
            if (nid != k.player_entity && is_major_nation(k, nid)) others.push_back(nid);
        }
        std::sort(others.begin(), others.end());
        check(world_save_held_research_section_bytes(k) == 0, "QD a world with no drop writes no v120 bytes");
        if (!others.empty())
        {
            const entity_id seat = others[0];
            k.extra_seats = {seat};
            k.nation_tech[seat].queue = {5, 9};
            k.nation_tech[seat].es_queue = {2};
            const bool handed = hand_seat_to_rival(k, seat);
            const auto kept = k.rival_held_research.find(seat);
            check(handed && kept != k.rival_held_research.end()
                      && kept->second.queue == std::vector<uint16_t>{5, 9}
                      && kept->second.es_queue == std::vector<uint16_t>{2},
                  "QD the handover keeps the human's queue, both halves");
            // The layer's work while held: the human's head researched and gone, three of
            // its own queued (one a prerequisite placed ahead of the human's 9), a tail entry.
            k.nation_tech[seat].queue = {7, 9, 11, 12};
            k.nation_tech[seat].es_queue = {2, 4};
            k.nation_tech[seat].pool_milli = 1234;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.rival_held_research.size() == 1
                      && back.rival_held_research.at(seat).queue == kept->second.queue
                      && back.rival_held_research.at(seat).es_queue == kept->second.es_queue
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && world_save_held_research_section_bytes(k) == 8 + 2 * 3,
                  "QD the kept queue round-trips (bytes and hash equal)");
            world unkept = k;
            unkept.rival_held_research.at(seat) = {};
            check(unkept.state_hash(1) != k.state_hash(1), "QD the kept queue is folded into the state hash");
            std::ostringstream o115(std::ios::binary);
            write_world_snapshot_pre_held_research(k, o115);
            world w115;
            const bool ok115 = from_bytes(o115.str(), w115);
            check(ok115 && w115.rival_held_seats == k.rival_held_seats && w115.rival_held_research.size() == 1
                      && w115.rival_held_research.at(seat).queue.empty()
                      && o115.str().size() + world_save_held_research_section_bytes(k) + world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ + rocket_bytes(k) == b.size()
                      && w115.state_hash(1) == unkept.state_hash(1),
                  "QD a v119 stream (the strict prefix) reads as an empty kept queue");
            const std::size_t at = b.size() - world_save_held_research_section_bytes(k) - world_save_qualification_score_section_bytes(k) /* BL-1885 (v121) */ - tail_from_rockets(k);
            const auto refused = [&](std::size_t off, const void* v, std::size_t n) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, n);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const uint32_t big = static_cast<uint32_t>(io::dg::node_count) + 1;
            const uint16_t past = static_cast<uint16_t>(io::dg::node_count);
            const uint16_t es_past = static_cast<uint16_t>(io::es::node_count);
            check(refused(0, &big, 4) && refused(4, &past, 2) && refused(4 + 2 * 2 + 4, &es_past, 2),
                  "QD a count past the tree or an index past it is REFUSED whole");
            const bool back_home = return_seat_to_human(k, seat);
            check(back_home && k.nation_tech[seat].queue == std::vector<uint16_t>{9}
                      && k.nation_tech[seat].es_queue == std::vector<uint16_t>{2}
                      && k.nation_tech[seat].pool_milli == 1234 && k.rival_held_research.empty(),
                  "QD the rejoin drops what the layer queued, keeps the human's in order and the pool");
            world r = k;
            hand_seat_to_rival(r, seat);
            release_extra_seats(r);
            check(r.rival_held_research.empty() && r.rival_held_seats.empty(),
                  "QD releasing the seats lets go the kept queues");
        }
    }

    // SQ (BL-1868; MARKETS.md § The one held stock) -- v125 appends the SHQ records
    // after the upgrade sites. A record round-trips with its six figures per good; a v124
    // stream reads as a world with no SHQ record, and the next sync stands empty ones.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_shq == 125 && k_world_save_version_pre_shq == 124,
                      "SQ pins v125 as the SHQ section over v124");
        world k = w;
        sync_shqs(k);
        check(!k.shqs.empty(), "SQ the world stands at least one SHQ at a capital");
        if (!k.shqs.empty())
        {
            const entity_id mid = k.shqs.begin()->first;
            const std::size_t ra = static_cast<std::size_t>(resource_type::food_rations);
            const std::size_t ro = static_cast<std::size_t>(resource_type::ordnance);
            shq_component& q = k.shqs.at(mid);
            q.stock[ra] = 123.5f; q.target[ra] = 400.0f; q.cap[ra] = 7.25f;
            q.intake[ra] = 3.5f; q.drawn[ra] = 1.25f; q.drawn_last[ra] = 9.0f;
            q.stock[ro] = 40.0f; q.target[ro] = 80.0f; q.cap[ro] = 30.0f;
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back) && back.shqs.count(mid) == 1;
            check(ok && back.shqs.at(mid).stock[ra] == 123.5f && back.shqs.at(mid).target[ra] == 400.0f
                      && back.shqs.at(mid).cap[ra] == 7.25f && back.shqs.at(mid).intake[ra] == 3.5f
                      && back.shqs.at(mid).drawn[ra] == 1.25f && back.shqs.at(mid).drawn_last[ra] == 9.0f
                      && back.shqs.at(mid).stock[ro] == 40.0f && back.shqs.at(mid).nation == q.nation
                      && back.shqs.size() == k.shqs.size(),
                  "SQ an SHQ record round-trips every figure");
            check(ok && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "SQ the round trip is byte- and hash-identical");
            world un = k;
            un.shqs.at(mid).stock[ra] = 0.0f;
            check(un.state_hash(1) != k.state_hash(1), "SQ an SHQ's stock is in the state hash");
            std::ostringstream o123(std::ios::binary);
            write_world_snapshot_pre_shq(k, o123);
            world w123;
            check(from_bytes(o123.str(), w123) && w123.shqs.empty(),
                  "SQ a v124 stream reads with no SHQ record");
            check(tail_from_shq(k) == b.size() - o123.str().size(),
                  "SQ the section's byte count is the v124 - v123 difference");
        }
    }

    // OB (Ben, 2026-12-28; SPACE_ASSETS.md § The orbital market) -- v128 appends the orbital
    // markets, each Dock's month, the sales owed and the flights with a station on their way.
    // -----------------------------------------------------------------------
    {
        world k = w;
        check(world_save_orbital_section_bytes(k) == 20, "OB a world with no station writes an empty section");
        const entity_id body = k.home_body;
        market_component m{};
        m.body = body;
        for (const resource_type g : k_orbital_goods)
        {
            const std::size_t r = static_cast<std::size_t>(g);
            m.base_price[r] = 10.0f; m.price[r] = 12.0f; m.inventory[r] = 3.0f; m.demand[r] = 1.5f; m.hauler_want[r] = 0.5f; m.supply[r] = 0.75f;
        }
        k.orbital_markets.emplace(body, m);
        entity_id nat = null_entity;
        for (const auto& [id, n] : k.nations) { (void)n; if (nat == null_entity || id < nat) nat = id; }
        k.orbital_sales[nat] = 77.5f;
        k.rocket_holds[{nat, body, resource_type::water}] = {6.0f, 1.5f, null_entity};
        const std::string b = to_bytes(k);
        world back;
        const bool ok = from_bytes(b, back) && back.orbital_markets.count(body) == 1;
        const std::size_t cr = static_cast<std::size_t>(resource_type::orbital_crystals);
        check(ok && back.orbital_markets.at(body).price[cr] == 12.0f && back.orbital_markets.at(body).hauler_want[cr] == 0.5f
                  && back.orbital_markets.at(body).supply[cr] == 0.75f
                  && back.rocket_holds.size() == 1 && back.rocket_holds.begin()->second.left == 6.0f
                  && back.orbital_sales.at(nat) == 77.5f && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1),
              "OB the section round-trips (bytes and hash equal)");
        check(k.state_hash(1) != w.state_hash(1), "OB an open orbital market is in the state hash");
        std::ostringstream o125(std::ios::binary);
        write_world_snapshot_pre_orbital(k, o125);
        world w125;
        check(from_bytes(o125.str(), w125) && w125.orbital_markets.empty() && w125.orbital_sales.empty()
                  && w125.state_hash(1) == w.state_hash(1)
                  && o125.str().size() + world_save_orbital_section_bytes(k) + (world_save_fit_days_section_bytes(k) + world_save_conscript_musters_section_bytes(k) + world_save_deeds_section_bytes(k)) == b.size(),
              "OB a v125 stream (the strict prefix) reads with no orbital market");
        const std::size_t at = b.size() - world_save_orbital_section_bytes(k) - (world_save_fit_days_section_bytes(k) + world_save_conscript_musters_section_bytes(k) + world_save_deeds_section_bytes(k));
        std::string bad = b;
        const uint32_t ghost = 0xFFFFFFF0u;
        std::memcpy(&bad[at + 4], &ghost, 4);
        world x;
        check(!from_bytes(bad, x), "OB a market of no body is REFUSED whole");
        bad = b;
        const float neg = -1.0f;
        std::memcpy(&bad[at + 8], &neg, 4);
        check(!from_bytes(bad, x), "OB a negative price is REFUSED whole");
    }

    // DR (BL-1968; RESEARCH.md § Quests key the next age) -- v131 appends the deed record
    // after the call-ups. Counters and marks round-trip; a v130 stream reads with every run
    // at 0; the hash folds a record that holds anything; each bad figure refuses the save whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_deeds == 131 && k_world_save_version_pre_deeds == 130,
                      "DR pins v131 as the deed record over v130");
        world k = w;
        k.nation_deeds.clear();
        const std::uint64_t h_none = k.state_hash(1);
        std::vector<entity_id> ids;
        for (const auto& [id, nc] : k.nations) ids.push_back(id);
        std::sort(ids.begin(), ids.end());
        check(ids.size() >= 3, "DR the world has three nations");
        if (ids.size() >= 3)
        {
            k.nation_deeds[ids[1]].months = { 7, 0, 23, 24 };
            k.nation_deeds[ids[2]].marks  = 3u;
            k.nation_deeds[ids[0]]; // empty: never written, never hashed
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.nation_deeds.size() == 2 && back.nation_deeds.at(ids[1]).months == k.nation_deeds.at(ids[1]).months
                      && back.nation_deeds.at(ids[1]).marks == 0 && back.nation_deeds.at(ids[2]).marks == 3u
                      && back.nation_deeds.at(ids[2]).has(deed_mark::war_won),
                  "DR month counts and marks round-trip, and an empty record is not written");
            check(ok && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "DR the round trip is byte- and hash-identical");
            world un = k;
            un.nation_deeds.at(ids[1]).months[0] = 8;
            world um = k;
            um.nation_deeds.at(ids[2]).marks = 1u;
            world ue = k;
            ue.nation_deeds.clear();
            ue.nation_deeds[ids[0]];
            check(un.state_hash(1) != k.state_hash(1) && um.state_hash(1) != k.state_hash(1) && ue.state_hash(1) == h_none,
                  "DR a month and a mark are in the state hash, and an empty record is not");
            std::ostringstream o130(std::ios::binary);
            write_world_snapshot_pre_deeds(k, o130);
            world w130;
            check(from_bytes(o130.str(), w130) && w130.nation_deeds.empty() && w130.state_hash(1) == h_none
                      && o130.str().size() + world_save_deeds_section_bytes(k) == b.size(),
                  "DR a v130 stream reads with every run at 0, and the section is the whole difference");
            // The section: count, then (nation, u8 counters, u16 x 4, u32 marks), twice.
            const std::size_t at = b.size() - world_save_deeds_section_bytes(k);
            const std::size_t first = at + 4, rec = 4 + 1 + 2 * deed_counter_count + 4;
            const auto refused = [&](std::size_t off, std::uint32_t v, std::size_t width) {
                std::string bad = b;
                std::memcpy(&bad[off], &v, width);
                world t;
                return !from_bytes(bad, t);
            };
            check(refused(first, 0xFFFFFFF0u, 4) && refused(first + rec, ids[1], 4) && refused(first + 4, 5, 1)
                      && refused(first + 5, k_deed_months_max + 1u, 2) && refused(first + rec * 2 - 4, 4u, 4)
                      && refused(first + rec * 2 - 4, 0u, 4) && refused(at, 0xFFFFFFFFu, 4),
                  "DR an unknown nation, a repeat, an extra counter, an over-long run, an unknown mark, an empty record and a wild count are each refused");
        }
    }

    // EA (BL-1867; PRODUCTION.md § Extraction methods) -- v123 appends engines and
    // automobiles, widening every per-resource array 67 -> 69; no section is added. A v122
    // stream reads 67 wide, the new goods zero; a site's method rides its record in both.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_engines == 123 && k_world_save_version_pre_engines == 122
                          && world_stream_resource_width(122) == k_resource_count_pre_engines
                          && k_resource_count_pre_engines == 67 && resource_count == 69,
                      "EA pins v123 as the engines' widening over v122");
        world k = w;
        entity_id mid = null_entity, site = null_entity;
        for (const auto& [id, m] : k.markets) { (void)m; if (mid == null_entity || id < mid) mid = id; }
        for (const auto& [id, b] : k.buildings)
            if (b.type == building_type::extraction_site && (site == null_entity || id < site)) site = id;
        check(mid != null_entity && site != null_entity, "EA the world has a market and an extraction site");
        if (mid != null_entity && site != null_entity)
        {
            const std::size_t en = static_cast<std::size_t>(resource_type::engines);
            const std::size_t au = static_cast<std::size_t>(resource_type::automobiles);
            const std::size_t am = static_cast<std::size_t>(resource_type::antimatter);
            k.markets.at(mid).base_price[en] = 35.0f;
            k.markets.at(mid).base_price[au] = 55.0f;
            k.markets.at(mid).base_price[am] = 900.0f;
            k.buildings.at(site).recipe = 98; // an extraction method's id
            const std::string b = to_bytes(k);
            world back;
            check(from_bytes(b, back) && back.markets.at(mid).base_price[en] == 35.0f
                      && back.markets.at(mid).base_price[au] == 55.0f && back.buildings.at(site).recipe == 98
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b,
                  "EA the two goods and a site's method round-trip (bytes and hash equal)");
            world un = k;
            un.buildings.at(site).recipe = no_recipe;
            check(un.state_hash(1) != k.state_hash(1), "EA a site's method is in the state hash");
            std::ostringstream o122(std::ios::binary);
            write_world_snapshot_pre_engines(k, o122);
            world w122;
            check(from_bytes(o122.str(), w122) && w122.markets.at(mid).base_price[en] == 0.0f
                      && w122.markets.at(mid).base_price[au] == 0.0f
                      && w122.markets.at(mid).base_price[am] == 900.0f
                      && w122.buildings.at(site).recipe == 98
                      && w122.nations.size() == k.nations.size()
                      && o122.str().size() + world_save_engines_bytes(k) + world_save_upgrade_sites_section_bytes(k) /* BL-1931 (v124) */ + tail_from_shq(k) /* BL-1868 (v125) */ == b.size(),
                  "EA a v122 stream reads 67 wide: the new goods zero, the rest as written");
        }
    }

    // ── BL-1885 (v121): THE QUALIFICATION SCORE (POPULATION.md § Qualification). Every
    // nation's score rides its section by value (v122's rockets follow); a v120 stream (the strict prefix)
    // reads with every score unseeded; a negative score other than the sentinel, a NaN
    // and an unknown nation are refused whole; a seeded score is folded into the hash.
    {
        world k = w;
        entity_id nid = null_entity;
        for (const auto& [id, nc] : k.nations) { (void)nc; if (nid == null_entity || id < nid) nid = id; }
        check(nid != null_entity, "PZ the world has a nation");
        if (nid != null_entity)
        {
            world unseeded = k;
            unseeded.nations.at(nid).qualification_score = k_qualification_score_unseeded;
            k.nations.at(nid).qualification_score = 12.625f;
            k.nations.at(nid).qualification_base  = 9.375f;
            check(unseeded.state_hash(1) != k.state_hash(1), "PZ a seeded score is folded into the state hash");
            {
                world other_base = k;
                other_base.nations.at(nid).qualification_base = 4.25f;
                check(other_base.state_hash(1) != k.state_hash(1), "PZ a seeded nation's opening score is folded into the state hash");
            }
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && back.nations.at(nid).qualification_score == 12.625f
                      && back.nations.at(nid).qualification_base == 9.375f
                      && back.state_hash(1) == k.state_hash(1) && to_bytes(back) == b
                      && world_save_qualification_score_section_bytes(k) == 4 + 12 * k.nations.size(),
                  "PZ the v121 section round-trips a score and its opening score (bytes and hash equal)");
            std::ostringstream o120(std::ios::binary);
            write_world_snapshot_pre_qualification_score(k, o120);
            world w120;
            const bool ok120 = from_bytes(o120.str(), w120);
            bool all_unseeded = ok120;
            if (ok120)
                for (const auto& [id, nc] : w120.nations)
                    all_unseeded = all_unseeded && nc.qualification_score == k_qualification_score_unseeded;
            check(all_unseeded && o120.str().size() + world_save_qualification_score_section_bytes(k) + rocket_bytes(k) == b.size(),
                  "PZ a v120 stream (the strict prefix) reads with every score unseeded");
            // The lowest nation's record opens the section: count 4, then id 4, score 4, opening 4.
            const std::size_t at = b.size() - tail_from_rockets(k) - world_save_qualification_score_section_bytes(k) + 4;
            const auto refused = [&](std::size_t off, const void* v) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, 4);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const float neg = -0.5f, nan = std::nanf(""), inf = std::numeric_limits<float>::infinity();
            const uint32_t no_nation = 0;
            check(refused(4, &neg) && refused(4, &nan) && refused(0, &no_nation),
                  "PZ a negative score, a NaN score or an unknown nation is REFUSED whole");
            check(refused(8, &neg) && refused(8, &nan) && refused(8, &inf),
                  "PZ a negative, NaN or infinite opening score is REFUSED whole");
        }
    }

    // -----------------------------------------------------------------------
    // QE (BL-1920; TRADE.md § Trade between bodies: rockets) -- v122 appends rockets to the
    // roster (66 -> 67 wide) and, last, the pads' rocket fields, the standing orders and the
    // flights. An empty world writes 16 bytes and hashes as before; each store round-trips and
    // is hashed; v121 reads with none; every field out of its domain is refused whole.
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_rockets == 122 && k_world_save_version_pre_rockets == 121
                          && world_stream_has_rockets(122) && !world_stream_has_rockets(121)
                          && world_stream_resource_width(121) == k_resource_count_pre_rockets
                          && k_resource_count_pre_rockets == 66,
                      "QE pins v122 as the rockets over v121");
        world k = w;
        check(k.rocket_flights.empty() && k.rocket_orders.empty() && world_save_rockets_section_bytes(k) == 16,
              "QE a world with no rocket writes an empty section");
        const uint64_t h0 = k.state_hash(1);
        const std::string b0 = to_bytes(k);
        entity_id nid = null_entity, bid = null_entity;
        for (const auto& [id, n] : k.nations) { (void)n; if (nid == null_entity || id < nid) nid = id; }
        for (const auto& [id, b] : k.buildings) { (void)b; if (bid == null_entity || id < bid) bid = id; }
        std::vector<entity_id> bodies;
        for (const auto& [id, b] : k.bodies) { (void)b; bodies.push_back(id); }
        std::sort(bodies.begin(), bodies.end());
        check(nid != null_entity && bid != null_entity && bodies.size() >= 2, "QE the world has a nation, a building and two bodies");
        if (nid != null_entity && bid != null_entity && bodies.size() >= 2)
        {
            k.buildings.at(bid).type = building_type::launchpad;
            const uint64_t h_pad = k.state_hash(1);
            building_component& pad = k.buildings.at(bid);
            pad.rockets          = 2.75f;
            pad.one_way_arrivals = true;
            pad.boost_method     = 3;
            check(k.state_hash(1) != h_pad, "QE a pad's rocket fields are folded into the state hash");
            const uint64_t h_set = k.state_hash(1);
            k.next_rocket_id = 12;
            rocket_order o;
            o.id = 4; o.nation = nid; o.from_pad = bid; o.to_pad = bid + 1;
            o.resource = resource_type::machinery; o.qty = 6.5f;
            o.sent = 2.5f; // BL-1923: the units of it already flown this month
            k.rocket_orders.emplace(o.id, o);
            rocket_flight f;
            f.nation = nid; f.from_pad = bid; f.to_pad = bid + 1;
            f.from_body = bodies[0]; f.to_body = bodies[1];
            f.node = { bodies[0], orbital_node_kind::low_orbit };
            f.next = { bodies[0], orbital_node_kind::high_orbit };
            f.hop_days = 3;
            f.cargo = { { resource_type::machinery, 12.0f, 77, 300.0f }, { resource_type::computers, 4.0f, 77, 90.0f } };
            k.rocket_flights.emplace(7, f);
            const std::string b = to_bytes(k);
            world back;
            const bool ok = from_bytes(b, back);
            check(ok && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1) && k.state_hash(1) != h_set
                      && back.next_rocket_id == 12 && back.rocket_orders.at(4).qty == 6.5f && back.rocket_orders.at(4).sent == 2.5f
                      && back.rocket_flights.at(7).cargo.size() == 2 && back.rocket_flights.at(7).cargo[1].cost == 90.0f
                      && back.rocket_flights.at(7).next == f.next && back.buildings.at(bid).rockets == 2.75f
                      && back.buildings.at(bid).one_way_arrivals && back.buildings.at(bid).boost_method == 3
                      && world_save_rockets_section_bytes(k) == 16 + 10 + 25 + 53 + 2 * 13, // BL-1923: an order is 25 bytes
                  "QE pads, an order and a flight round-trip (bytes and hash equal)");
            std::ostringstream o121(std::ios::binary);
            write_world_snapshot_pre_rockets(k, o121);
            world w121;
            check(from_bytes(o121.str(), w121) && w121.rocket_flights.empty() && w121.rocket_orders.empty()
                      && w121.next_rocket_id == 1 && !rocket_pad_fields_set(w121.buildings.at(bid))
                      && w121.state_hash(1) == h_pad && o121.str().size() + rocket_bytes(k) == b.size(),
                  "QE a v121 stream reads 66 wide with no rocket");
            // count, pad (id, f32, u8, u8), next id, count, order (25), count, flight.
            const std::size_t at = b.size() - tail_from_rockets(k);
            const auto refused = [&](std::size_t off, const void* v, std::size_t n) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, n);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const float    nanf = std::numeric_limits<float>::quiet_NaN(), neg = -1.0f, over = k_pad_rockets_max * 2.0f;
            const uint8_t  two8 = 2, good = static_cast<uint8_t>(resource_count), method = k_boost_method_max + 1;
            const uint32_t zero = 0, low = 4, many = 0xFFFFFFFFu;
            const std::size_t ord = 4 + 10 + 4 + 4, fl = ord + 25 + 4;
            check(refused(8, &nanf, 4) && refused(8, &neg, 4) && refused(8, &over, 4) && refused(12, &two8, 1)
                      && refused(13, &method, 1) && refused(14, &zero, 4) && refused(14, &low, 4),
                  "QE a bad rocket count, setting, method or next id is REFUSED whole");
            check(refused(ord, &zero, 4) && refused(ord + 16, &good, 1) && refused(ord + 17, &nanf, 4)
                      && refused(ord + 17, &neg, 4) && refused(ord - 4, &many, 4)
                      && refused(ord + 21, &nanf, 4) && refused(ord + 21, &neg, 4),
                  "QE an order's null id, unknown good, bad quantity, bad units flown or a count past the ceiling is REFUSED whole");
            const std::size_t cargo0 = fl + 53;
            const uint8_t same_good = static_cast<uint8_t>(resource_type::machinery);
            check(refused(fl, &low, 4) && refused(fl + 8, &two8, 1) && refused(fl + 10, &two8, 1)
                      && refused(fl + 23, &zero, 4) && refused(fl - 4, &many, 4) && refused(fl + 49, &many, 4)
                      && refused(cargo0 + 1, &nanf, 4) && refused(cargo0 + 13, &same_good, 1)
                      && refused(cargo0 + 5, &zero, 4) && refused(cargo0 + 9, &neg, 4),
                  "QE a flight's repeated id, unknown kind, bad body, or bad cargo is REFUSED whole");
        }
        check(w.state_hash(1) == h0 && to_bytes(w) == b0, "QE the empty stores leave the hash alone");
    }

    // QF (BL-1931; PRODUCTION.md § Upgrades are buildings) -- v124 appends the upgrade sites: per
    // site off the defaults its id, the building it replaces and its bill share, 12 bytes. A v123
    // stream (the strict prefix) reads every building at the defaults; a bad share, a site that
    // replaces itself or another tile's building, a finished site, a building claimed twice or a
    // record at the defaults is REFUSED whole.
    // -----------------------------------------------------------------------
    {
        static_assert(world_save_version == 131 && k_world_save_version_upgrade_sites == 124
                          && k_world_save_version_pre_upgrade_sites == 123,
                      "QF pins v124 as the upgrade sites over v123");
        world k = w;
        check(world_save_upgrade_sites_section_bytes(k) == 4, "QF a world with no upgrade site writes an empty section");
        entity_id old = null_entity;
        for (const auto& [id, b] : k.buildings)
            if (b.type == building_type::processing_facility && (old == null_entity || id < old)) old = id;
        check(old != null_entity, "QF the world has a works");
        if (old != null_entity)
        {
            const entity_id tile = k.buildings.at(old).tile;
            const auto add_works = [&](int ticks) {
                const entity_id id = k.create_entity();
                building_component b{};
                b.tile = tile; b.type = building_type::processing_facility; b.recipe = k.buildings.at(old).recipe;
                b.ticks_remaining = ticks; b.days_remaining = ticks * 90;
                k.buildings[id] = b;
                return id;
            };
            const entity_id site = add_works(2), other = add_works(2);
            const uint64_t h_plain = k.state_hash(1);
            k.buildings.at(site).replaces      = old;
            k.buildings.at(site).bill_permille = 333;
            check(k.state_hash(1) != h_plain, "QF an upgrade site is folded into the state hash");
            const std::string b = to_bytes(k);
            world back;
            check(from_bytes(b, back) && to_bytes(back) == b && back.state_hash(1) == k.state_hash(1)
                      && back.buildings.at(site).replaces == old && back.buildings.at(site).bill_permille == 333
                      && back.buildings.at(other).replaces == null_entity && back.buildings.at(other).bill_permille == 1000
                      && world_save_upgrade_sites_section_bytes(k) == 4 + 12,
                  "QF an upgrade site round-trips (bytes and hash equal)");
            std::ostringstream o123(std::ios::binary);
            write_world_snapshot_pre_upgrade_sites(k, o123);
            world w123;
            check(from_bytes(o123.str(), w123) && !upgrade_site_fields_set(w123.buildings.at(site))
                      && w123.state_hash(1) == h_plain && o123.str().size() + 16 + tail_from_shq(k) == b.size(),
                  "QF a v123 stream reads every building at the defaults");
            const std::size_t at = b.size() - 16 - tail_from_shq(k); // count, then id, replaces, share (BL-1868: v125 follows)
            const auto refused = [&](std::size_t off, const void* v, std::size_t n) {
                std::string bad = b;
                std::memcpy(&bad[at + off], v, n);
                world sentinel;
                return !from_bytes(bad, sentinel) && sentinel.tiles.empty();
            };
            const int32_t zero = 0, over = 1001, full = 1000;
            const uint32_t self = static_cast<uint32_t>(site), two = 2;
            check(refused(12, &zero, 4) && refused(12, &over, 4) && refused(8, &self, 4) && refused(0, &two, 4),
                  "QF a share outside 1..1000, a site that replaces itself or a count past the records is REFUSED whole");
            world dummy;
            {
                std::string bad = b;
                const uint32_t none = 0;
                std::memcpy(&bad[at + 8], &none, 4);
                std::memcpy(&bad[at + 12], &full, 4);
                check(!from_bytes(bad, dummy), "QF a record at the defaults is REFUSED whole");
            }
            world fin = k;
            fin.buildings.at(site).ticks_remaining = 0;
            fin.buildings.at(site).days_remaining  = 0;
            {
                // A completed upgrade waits for the quarter's production to take down what it
                // replaced (complete_pending_trade_ins): a save between those two days holds it.
                world back;
                check(from_bytes(to_bytes(fin), back) && back.buildings.at(site).replaces == fin.buildings.at(site).replaces
                          && back.state_hash(1) == fin.state_hash(1),
                      "QF a finished site still awaiting its trade-in round-trips");
            }
            world twice = k;
            twice.buildings.at(other).replaces = old;
            check(!from_bytes(to_bytes(twice), dummy), "QF one building replaced by two sites is REFUSED whole");
            world far = k;
            far.buildings.at(old).tile = far.buildings.at(old).tile + 1;
            check(!from_bytes(to_bytes(far), dummy), "QF a replaced building on another tile is REFUSED whole");
            world gone = k;
            gone.buildings.erase(old);
            world gone_back;
            check(from_bytes(to_bytes(gone), gone_back) && gone_back.buildings.at(site).replaces == old,
                  "QF a site whose replaced building is gone still loads");
        }
    }

    std::printf("\n");
    if (g_failures == 0)
        std::printf("SAVE ROUND TRIP OK - a snapshot restores the world it was taken from.\n");
    else
        std::printf("SAVE ROUND TRIP FAIL - %d failure(s).\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
