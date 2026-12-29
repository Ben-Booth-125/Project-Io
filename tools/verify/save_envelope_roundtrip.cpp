// Headless round-trip harness for the SAVE ENVELOPE (BL-685; NR-708). No SDL,
// no Lua, no renderer -- but it does link ImGui, and that is the whole reason it
// is hand-declared in CMakeLists.txt rather than reached by the generic
// tools/verify glob.
//
// WHY IT LINKS IMGUI, on the font_glyph_harness precedent. The envelope lives in
// src/core/save_game.{hpp,cpp}, which includes ui/ui_state.hpp and so <imgui.h>.
// The headless harness tier links io_world_obj and excludes ImGui BY
// CONSTRUCTION -- which is exactly why the envelope has never been testable from
// it, and why NR-708 records that NO envelope field had round-trip coverage. It
// opens no window and creates no context: it writes a file and reads it back.
//
// `save_roundtrip.cpp` covers the WORLD half (world_save.{hpp,cpp}) and is
// unaffected; this is its missing counterpart on the outer IOSG stream.
//
//   S1  The whole file round-trips: write_save_game -> read_save_game returns a
//       world and an envelope equal to the ones written.
//   S2  The CLOCK survives -- every field distinct, so a field read into its
//       neighbour shows.
//   S3  `world_params` and the generation report survive -- including the
//       per-body settlement record and its BL-766 urban fields.
//   S4  The app-owned histories survive, values and order.
//   S5  The ui_state slice survives -- the two enums and the nine floats, each a
//       distinct non-dyadic value, so a swapped pair cannot pass.
//   S6  BL-685: `world::exchanges` survives THROUGH THE OUTER FILE -- rows, the
//       wrap cursor and the lifetime counter -- including a WRAPPED ring, whose
//       stored order is not its chronological order.
//   S7  A version mismatch is refused WHOLE, and both destinations are left
//       exactly as they were (the atomicity `read_save_game` documents).
//   S9  BL-1278: a v22 stream (v23 minus its tail targets) reads, targets 0.
//   S10 BL-1278: an illegal nation-target pair is refused whole.
//   S11 SAVE_BUILDING_REPORT (v27): the last economy report's read slice and the
//       corp standings round-trip field-exact; the rebuilt indices equal live ones.
//   S12 A v25 stream (no report tail) reads whole and opens with an empty report.
//   S13 The v27 tail is untrusted: a hostile count, a bad enum byte, a non-finite
//       float, a truncated tail are each refused, destination untouched.
//
// Kept outside src/ so the CMake game glob does not pull it into the build.

#include "core/save_game.hpp"
#include "world/settlement.hpp"
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <limits>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* what)
{
    std::printf("  %s  %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond)
        ++g_failures;
}

std::size_t ri(resource_type r) { return static_cast<std::size_t>(r); }

/// Where the harness writes. A plain relative path in the working directory:
/// %TEMP% is banned as a harness target, and the file is removed on the way out.
const char* k_path = "save_envelope_roundtrip.iosave";

/// A small hand-built world. NOT a generated one -- the world half already has
/// its own round-trip harness, and generating here would spend twenty seconds
/// proving something `save_roundtrip.cpp` proves better.
world make_world()
{
    world w;

    const entity_id body = w.create_entity();
    w.bodies[body] = body_component{};

    const entity_id market = w.create_entity();
    {
        market_component mc;
        mc.body = body;
        mc.base_price[ri(resource_type::iron_ore)] = 4.25f;
        mc.price = mc.base_price;
        w.markets[market] = mc;
    }

    const entity_id corp = w.create_entity();
    {
        nation_component cc{};
        cc.treasury   = 12345.5f;
        w.nations[corp] = cc;
    }
    // BL-1265: corporations hold no pools; the stock is on the market's shelf.
    (void)corp;
    w.markets.at(market).inventory[ri(resource_type::iron_ore)] = 99.5f;
    w.current_econ_tick = 3;

    return w;
}

/// Fill the exchange ring with @p n distinctive rows. Every field differs from
/// every other field of the same row, and from the same field of every other
/// row: a value of 0 round-trips even when it is read into the wrong member,
/// which is the defect a fixture like this exists to catch.
void seed_exchanges(world& w, std::size_t n)
{
    const entity_id market = w.markets.begin()->first;
    for (std::size_t i = 0; i < n; ++i)
    {
        exchange_record e;
        e.tick       = static_cast<int>(1000 + i);
        e.market     = market;
        e.resource   = static_cast<resource_type>(i % resource_count);
        e.quantity   = 3.5f + static_cast<float>(i);
        e.unit_price = 0.25f + static_cast<float>(i) * 2.0f;
        e.seller     = static_cast<entity_id>(500 + i);
        e.buyer      = (i % 3 == 0) ? null_entity : static_cast<entity_id>(900 + i);
        w.exchanges.push(e);
    }
}

bool same_row(const exchange_record& a, const exchange_record& b)
{
    return a.tick == b.tick && a.market == b.market && a.resource == b.resource
        && a.quantity == b.quantity && a.unit_price == b.unit_price && a.seller == b.seller
        && a.buyer == b.buyer;
}

/// Field-wise, and STORED-ORDER-wise. Comparing `oldest_first` alone would pass
/// a reader that dropped the wrap cursor and rotated the ring, because the
/// chronological read would still line up if the rows were re-sorted -- so the
/// raw vector and the cursors are compared too.
bool same_ring(const exchange_record_ring& a, const exchange_record_ring& b)
{
    if (a.entries.size() != b.entries.size() || a.next != b.next || a.total != b.total)
        return false;
    for (std::size_t i = 0; i < a.entries.size(); ++i)
        if (!same_row(a.entries[i], b.entries[i]))
            return false;
    return true;
}

/// An envelope with a DISTINCT value in every field. Nothing here is 0, 1 or
/// equal to its neighbour.
save_envelope make_envelope()
{
    save_envelope e;

    e.sim_tick     = 8123456789ull;
    e.day_tick     = 4242ull;
    e.econ_tick    = 77ull;
    e.elapsed_days = 1234.5;
    e.speed        = 3;

    e.params.seed        = 0xC0FFEEu;
    e.params.abundance   = abundance_level::sparse;
    e.params.epoch_year  = -350;
    // BL-760 (2): a year field must differ from the authored default, or a run
    // that left it there would round-trip clean even if the writer swapped its
    // order — an assertion that cannot fail is not an assertion. 137 is
    // non-default. (Its old twin, the two-span arc's year field, left the
    // record at v20.)
    e.params.prehistory_years = 137;
    e.params.system_size      = 2; // BL-1822: a preset in range (the loader refuses others)
    // BL-1047 (save_game_version 20): the fields that choose the history. Each
    // is non-default and distinct from its same-typed neighbours, so a
    // transposition among the four int64 years or the three bools shows.
    e.params.era_seed                       = 0x5EEDu;
    // BL-1083 (save_game_version 22): the four per-span reroll counters, each
    // distinct from its neighbours AND from era_seed, so a transposition among
    // the five consecutive u32s shows.
    e.params.span_seed[0]                   = 0x5A0Du;
    e.params.span_seed[1]                   = 0x5A1Du;
    e.params.span_seed[2]                   = 0x5A2Du;
    e.params.span_seed[3]                   = 0x5A3Du;
    e.params.empires_start_year             = -777;
    e.params.empires_stop_year              = 1111;
    e.params.exploration_sim_enabled        = false;
    e.params.exploration_stop_year          = 1555;
    e.params.industrialisation_span_enabled = true;
    e.params.industrialisation_stop_year    = 1888;
    e.params.resume_seeds_corridor_tier     = false;
    // preferences is the SEVENTH field and the one most exposed to the defect
    // this row exists for: save_game writes EIGHT consecutive same-typed `lean`
    // enums plus roll[3], all read back under one bound, so any two of them
    // could be transposed and every default-valued round-trip would stay green.
    // Each is therefore given a DISTINCT value, so a swap of any pair shows.
    e.params.preferences.star         = lean::low;
    e.params.preferences.world_size   = lean::mid;
    e.params.preferences.interior     = lean::high;
    e.params.preferences.metal        = lean::low;
    e.params.preferences.ocean        = lean::high;
    e.params.preferences.oxygen_story = lean::mid;
    e.params.preferences.coal_basins  = lean::high;
    e.params.preferences.drawdown     = lean::low;
    // BL-839 (save_game_version 12): the turbulence lean is the NINTH lean and
    // the newest, so it is the one most exposed to a writer/reader drift. Given
    // `high` -- distinct from its neighbour `drawdown` above and from the field
    // default (`mid`), so neither a transposition nor a silently-unread field
    // round-trips clean.
    e.params.preferences.history_turbulence = lean::high;
    e.params.preferences.roll[0]      = 11;
    e.params.preferences.roll[1]      = 22;
    e.params.preferences.roll[2]      = 33;
    // BL-1278 (save_game_version 23): the nation targets at the envelope's
    // tail. Distinct, legal (total >= majors), and neither 0.
    e.params.nation_total_target = 17;
    e.params.major_target        = 4;

    generation_report::body_entry be;
    be.name         = "Vhessari Prime";
    be.id           = 41;
    be.is_homeworld = true;

    // BL-766, the urban record on `region`, and the S3 precedent this file set
    // for BL-747: two ints and an int64 appended to a record whose other ints
    // are also small — so every one of them gets a DISTINCT, non-default value
    // and the population is distinct from the urban population, or a writer
    // that emitted `centres_razed` where `centres` belongs would round-trip
    // clean and this row would assert nothing.
    //
    // Two regions, and the SECOND is the one carrying the razed count, so a
    // reader that dropped a field would desynchronise the vector rather than
    // merely mis-set one member.
    region r0;
    r0.name                 = "Ashen Quarter";
    r0.anchor               = 913;
    r0.farm_q               = 641;
    r0.population           = 84213;
    // BL-748's field, added in the MERGE rather than by its own agent: it could
    // not build this harness from a worktree, so the merged v6 stream carried a
    // field with no round-trip assertion at all. 47 and 213 are distinct from
    // each other and from every other int in the record.
    r0.industrial_lag_years = 47;
    r0.centres              = 3;
    r0.centres_razed        = 0;
    r0.urban_population     = 31775;
    // BL-777's field, at a DISTINCT NON-DEFAULT value on both regions, which is
    // the whole point of setting it here: `region_domain::land` is the struct
    // default and a default round-trips clean even through a writer that
    // transposed the field or dropped it. r0 takes `coastal_water` and r1 takes
    // `open_ocean` — the extreme of the range, so the `r_enum` bound
    // (`max_region_dom`) is exercised at its edge rather than in its middle.
    //
    // That `open_ocean` is a value GENERATION no longer produces is not a
    // contradiction: this harness asserts the SERIALISER carries every value of
    // the type, and the generation-side claim (no region anchors on open ocean)
    // is sim_water_census's to make.
    r0.domain               = region_domain::coastal_water;
    // BL-835's field, and the SECOND time this harness has met the same shape
    // of gap: the comment above records BL-748 arriving through a merge with no
    // assertion because its agent could not build this harness from a worktree.
    // `army_stock` arrived exactly that way. It is written directly beside
    // `manpower_stock`, which is the whole hazard - two adjacent i64s that both
    // default to zero transpose CLEANLY, so a writer that swapped them would
    // pass every other check in this file. Four distinct values, none equal to
    // any other int in the record, is what makes the swap detectable.
    r0.manpower_stock       = 5104;
    r0.army_stock           = 1662;
    region r1;
    r1.name                 = "Torrend Reach";
    r1.anchor               = 274;
    r1.farm_q               = 388;
    r1.population           = 19507;
    r1.industrial_lag_years = 213;
    r1.centres              = 1;
    r1.centres_razed        = 5;
    r1.urban_population     = 12099;
    r1.domain               = region_domain::open_ocean;
    r1.manpower_stock       = 2873;
    r1.army_stock           = 941;
    be.settlement.regions.push_back(r0);
    be.settlement.regions.push_back(r1);
    be.settlement.median_industrial_year = 1843;
    be.settlement.urban_map_drawn        = true;

    // BL-1091 (save_game_version 22): the cradle records at the settlement's
    // tail. Two cradles with DIFFERENT ids, names and packages, so a swapped
    // or dropped field cannot compare equal by accident.
    be.settlement.cradle_name.emplace_back(0, "Vashet");
    be.settlement.cradle_name.emplace_back(4, "Orunai");
    {
        domestication_package p0;
        p0.affinity[0] = 820; p0.affinity[8] = 310; p0.breadth = 2;
        domestication_package p1;
        p1.affinity[1] = 640; p1.affinity[3] = 505; p1.affinity[6] = 190;
        p1.affinity[10] = 75; p1.breadth = 4;
        be.settlement.cradle_package.emplace_back(0, p0);
        be.settlement.cradle_package.emplace_back(4, p1);
    }

    // THE PLAYBACK RECORD, save_game_version 11 (BL-817). Distinct values in
    // every field of every entry, and DIFFERENT BETWEEN the two entries of each
    // array, for the reason the army-pool check above states: a dropped field
    // desynchronises the whole stream and fails everything after it, but a
    // TRANSPOSED pair reads back clean unless the two sides differ.
    be.prehistory_timelapse.region_stride = 2;
    be.prehistory_timelapse.start_year    = -4000;
    be.prehistory_timelapse.years         = 4000;
    be.prehistory_timelapse.changes.push_back(owner_change{-4000, 0, 3});
    be.prehistory_timelapse.changes.push_back(owner_change{-1200, 1, 7});

    be.prehistory_timelapse.steps.push_back(timelapse_step{-4000, 0, 2});
    be.prehistory_timelapse.steps.push_back(timelapse_step{-1200, 2, 1});

    polity_sample ps0; ps0.population = 84213; ps0.polity = 3; ps0.regions = 11;
    ps0.cap_military = 2; ps0.cap_materials = 5;
    polity_sample ps1; ps1.population = 19507; ps1.polity = 7; ps1.regions = 4;
    ps1.cap_military = 6; ps1.cap_materials = 1;
    polity_sample ps2; ps2.population = 550021; ps2.polity = 3; ps2.regions = 29;
    ps2.cap_military = 4; ps2.cap_materials = 3;
    // BL-1080, save_game_version 21 -- the industry points at the sample's
    // tail. Distinct per sample, one of them past 2^32 so a narrowing on either
    // side of the wire is visible, and one zero (the pre-span case).
    ps0.industry_points = 0;
    ps1.industry_points = 7340031;
    ps2.industry_points = 9876543210123LL;
    // BL-1095, save_game_version 22 -- the navy and the capital's port at the
    // sample's tail. One past 2^32 (a narrowing is visible), one at the port
    // scale's top, one zero pair (the Empires case: no fleet, no harbour).
    ps0.navy_stock = 0;             ps0.port_stock_q = 0;
    ps1.navy_stock = 6100000000LL;  ps1.port_stock_q = 1000;
    ps2.navy_stock = 4200;          ps2.port_stock_q = 275;
    be.prehistory_timelapse.samples.push_back(ps0);
    be.prehistory_timelapse.samples.push_back(ps1);
    be.prehistory_timelapse.samples.push_back(ps2);

    culture_change cc0;
    cc0.year = -4000; cc0.region = 0;
    cc0.id[0] = 2; cc0.id[1] = 5; cc0.id[2] = -1;
    cc0.weight_q[0] = 610; cc0.weight_q[1] = 300; cc0.weight_q[2] = 0;
    cc0.other_q = 90;
    culture_change cc1;
    cc1.year = -1200; cc1.region = 1;
    cc1.id[0] = 9; cc1.id[1] = -1; cc1.id[2] = -1;
    cc1.weight_q[0] = 1000; cc1.weight_q[1] = 0; cc1.weight_q[2] = 0;
    cc1.other_q = 0;
    be.prehistory_timelapse.culture_changes.push_back(cc0);
    be.prehistory_timelapse.culture_changes.push_back(cc1);
    // BL-916, save_game_version 13 -- the event layer. Every field distinct
    // from its neighbours so a transposition between the three u16 slots is
    // visible; one entry carries the none sentinel so it survives the range
    // check as the sentinel and not as an out-of-stride index.
    be.prehistory_timelapse.events.push_back(lapse_event{-3900, 0, 0, 3, lapse_event_none});
    be.prehistory_timelapse.events.push_back(lapse_event{-1200, 2, 1, 7, 3});
    be.prehistory_timelapse.events.push_back(lapse_event{-1150, 5, 0, 2, 1});
    // BL-1106, save_game_version 22 -- the name table. Two names per list so
    // an off-by-one between the lists is visible, an empty string in the
    // middle so a zero-length prefix survives, and a polity_creed row with the
    // -1 sentinel beside real indices (the reader's floor is -1).
    be.prehistory_timelapse.civilisation_name = {"Vharenu", "", "Kesh-Tolm"};
    be.prehistory_timelapse.creed_name        = {"Solun", "Irathe"};
    be.prehistory_timelapse.polity_creed      = {-1, 1, -1, 0, 1, -1, -1, 0};

    // BL-1068, save_game_version 18 -- the Industrialisation span's own
    // record, written AFTER exploration_timelapse. Distinct from the
    // prehistory record in every field a misplaced read would land on.
    be.industrialisation_timelapse.region_stride = 2;
    be.industrialisation_timelapse.start_year    = 1660;
    be.industrialisation_timelapse.years         = 300;
    be.industrialisation_timelapse.changes.push_back(owner_change{1661, 1, 4});
    be.industrialisation_timelapse.changes.push_back(owner_change{1873, 0, 9});
    be.industrialisation_timelapse.events.push_back(lapse_event{1914, 1, 1, 9, 6});
    // BL-1080, save_game_version 21 -- a furnace crossing (kind 17, the
    // highest kind: the reader's range check must admit it) and an industry
    // sample on the round the industry belongs to.
    be.industrialisation_timelapse.events.push_back(
        lapse_event{1931, static_cast<uint8_t>(lapse_event_kind::furnace_lit), 0, 4, lapse_event_none});
    be.industrialisation_timelapse.steps.push_back(timelapse_step{1931, 0, 1});
    {
        polity_sample ip; ip.population = 3100000; ip.polity = 4; ip.regions = 2;
        ip.cap_military = 3; ip.cap_materials = 6; ip.industry_points = 41250000;
        ip.navy_stock = 90; ip.port_stock_q = 640; // BL-1095
        be.industrialisation_timelapse.samples.push_back(ip);
    }
    // BL-1099 / BL-1100, save_game_version 22 -- a works note (kind 21, its
    // `other` the focus) and a realm's rung crossing (kind 22, the HIGHEST
    // kind: the reader's range check must admit it), after the crossing above
    // so the list stays ascending by year.
    be.industrialisation_timelapse.events.push_back(
        lapse_event{1940, static_cast<uint8_t>(lapse_event_kind::works_chartered), 1, 9, 2});
    be.industrialisation_timelapse.events.push_back(
        lapse_event{1947, static_cast<uint8_t>(lapse_event_kind::rung_crossed), 0, 4, lapse_event_none});

    // BL-1104, save_game_version 22 -- the Culture round's own record, written
    // AFTER industrialisation_timelapse. Distinct from the prehistory record
    // in every field a misplaced read would land on (a different stride,
    // span, owner, culture id and event kind), so the check below tells the
    // migration record from the prehistory one read into the wrong slot.
    be.migration_timelapse.region_stride = 3;
    be.migration_timelapse.start_year    = -9000;
    be.migration_timelapse.years         = 8600;
    be.migration_timelapse.changes.push_back(owner_change{-8800, 2, 1});
    be.migration_timelapse.changes.push_back(owner_change{-6100, 0, 2});
    {
        culture_change mc;
        mc.year = -6100; mc.region = 2;
        mc.id[0] = 7; mc.id[1] = 3; mc.id[2] = -1;
        mc.weight_q[0] = 700; mc.weight_q[1] = 250; mc.weight_q[2] = 0;
        mc.other_q = 50;
        be.migration_timelapse.culture_changes.push_back(mc);
    }
    be.migration_timelapse.events.push_back(
        lapse_event{-7300, static_cast<uint8_t>(lapse_event_kind::culture_split), 2, 3, 7});

    // BL-1088, save_game_version 22 -- the realm name table, one string per
    // polity id, written after the event layer of EACH record. Distinct
    // strings on the two records, an EMPTY entry in the middle of the first
    // (a tongue that could not coin is a legal empty and must come back empty
    // and in place), and different lengths, so a reader that dropped the table
    // on one record would desynchronise the next.
    be.prehistory_timelapse.polity_name = { "Oru Vethal", "", "Kasra Meen", "Thessa" };
    be.industrialisation_timelapse.polity_name = { "Oru Vethal", "Dunmarr", "Kasra Meen", "Thessa",
                                                   "Ilvane Holt" };

    // BL-1089, save_game_version 22 -- the polity fold's record after the three
    // time-lapses: five flat arrays at DISTINCT values. Two nations; the first
    // is ownerless ground (-1, so the sentinel survives as a sentinel), the
    // second is realm 3 and absorbed realms 1 and 4.
    be.nation_ids            = { 907, 911 };
    be.nation_polity         = { -1, 3 };
    be.nation_absorbed_first = { 0, 0 };
    be.nation_absorbed_count = { 0, 2 };
    be.nation_absorbed       = { 1, 4 };

    e.report.bodies.push_back(be);
    e.report.industrialisation_years     = 300;
    e.report.industrialisation_battles   = 417;
    e.report.industrialisation_conquests = 63;
    e.report.industrialisation_foundings = 29;

    // BL-768's three report counters, at DISTINCT non-default values.
    //
    // ADDED ON MERGE, and that is now a pattern rather than an accident: this is
    // the THIRD save-format change this sprint to land with its fields written
    // and read but never ASSERTED, because no worktree agent can build this
    // harness (it links imgui, so neither headless builder compiles it) and the
    // authoring agent therefore cannot extend it. The field goes in, the version
    // bumps, and the only thing standing between a transposition and a silent
    // corrupt load is that somebody downstream noticed. Whoever owns the builder
    // gap should treat this as its cost.
    e.report.prehistory_corridors = 3187;
    e.report.prehistory_junctions = 124;
    e.report.markets_from_trade   = 41;

    e.balance_history     = { 1.5f, -2.25f, 3.125f };
    e.income_history      = { 10.5f, 11.75f };
    e.expenditure_history = { -4.5f };

    e.market_history[7][ri(resource_type::coal)].price  = { 2.5f, 2.75f };
    e.market_history[7][ri(resource_type::coal)].supply = { 40.5f };
    e.market_history[7][ri(resource_type::coal)].demand = { 12.25f, 13.5f, 14.75f };

    e.building_rank_hist.push_back({ { 5, 2 }, { 6, 1 } });
    e.building_rank_hist.push_back({ { 5, 3 } });

    e.primary_level     = canvas_level::planetary;
    e.overlay           = overlay_mode::none;
    e.active_body       = 17;
    e.selected_entity   = 23;
    e.selected_province = 91;
    e.pins              = { 23, 17, 5 }; // BL-1603: pin order is the list's order, not ascending
    e.seat_draw_seed    = 0xC0FFEE17u;   // BL-1901 (v35): the seat's draw seed, a distinct value
    e.seat_draw_kind    = seat_draw_session;
    {
        canvas_pin a; // v38: a surface view with its picture, and a system view without
        a.level = canvas_level::planetary;
        a.body  = 17;
        a.zoom  = 4.25f; a.pan_x = -0.75f; a.pan_y = 1.5f;
        a.rgb.assign(canvas_pin::k_rgb, 0);
        for (std::size_t i = 0; i < a.rgb.size(); ++i)
            a.rgb[i] = static_cast<std::uint8_t>(i * 7);
        canvas_pin b;
        b.zoom = 0.5f; b.pan_x = 0.125f; b.pan_y = -2.0f;
        e.canvas_pins = { a, b };
    }

    // Nine distinct non-dyadic-ish floats: a reader that swapped pan_x and pan_y,
    // or read a zoom into a pan, cannot pass.
    e.solar_zoom      = 1.3f;  e.solar_pan_x     = -2.7f;  e.solar_pan_y     = 3.1f;
    e.circum_zoom     = 4.9f;  e.circum_pan_x    = -5.3f;  e.circum_pan_y    = 6.7f;
    e.planetary_zoom  = 7.1f;  e.planetary_pan_x = -8.9f;  e.planetary_pan_y = 9.3f;

    return e;
}

bool same_market_history(const ui::market_plot_history& a, const ui::market_plot_history& b)
{
    if (a.size() != b.size())
        return false;
    for (const auto& [mid, series] : a)
    {
        const auto it = b.find(mid);
        if (it == b.end())
            return false;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (series[r].price != it->second[r].price || series[r].supply != it->second[r].supply
                || series[r].demand != it->second[r].demand)
                return false;
    }
    return true;
}

} // namespace

int main()
{
    std::printf("Save ENVELOPE round-trip (BL-685 / NR-708) harness\n");

    // -----------------------------------------------------------------------
    // S1-S6 -- the whole file, with a ring that has NOT wrapped
    // -----------------------------------------------------------------------
    {
        world w = make_world();
        seed_exchanges(w, 12);
        const save_envelope env = make_envelope();

        check(write_save_game(k_path, w, env), "S1 write_save_game wrote the file");

        world         lw;
        save_envelope le;
        check(read_save_game(k_path, lw, le), "S1 read_save_game read it back whole");

        check(le.sim_tick == env.sim_tick && le.day_tick == env.day_tick
                  && le.econ_tick == env.econ_tick && le.elapsed_days == env.elapsed_days
                  && le.speed == env.speed,
              "S2 the clock survives (five distinct fields)");

        // EVERY field, not three of six. prehistory_years and (until v20) the
        // two-span arc's year field were both unasserted on a record whose version was just bumped to 4,
        // and both default to 400 — so an order swap in the writer round-tripped
        // clean and the comment guarding it was the only check (BL-760 (2)).
        check(le.params.seed == env.params.seed && le.params.abundance == env.params.abundance
                  && le.params.epoch_year == env.params.epoch_year
                  && le.params.prehistory_years == env.params.prehistory_years
                  && le.params.system_size == env.params.system_size,
              "S3 world_params survives (the five original scalar fields)");
        const world_preferences& lp = le.params.preferences;
        const world_preferences& ep = env.params.preferences;
        check(lp.star == ep.star && lp.world_size == ep.world_size
                  && lp.interior == ep.interior && lp.metal == ep.metal
                  && lp.ocean == ep.ocean && lp.oxygen_story == ep.oxygen_story
                  && lp.coal_basins == ep.coal_basins && lp.drawdown == ep.drawdown
                  && lp.history_turbulence == ep.history_turbulence
                  && lp.roll[0] == ep.roll[0] && lp.roll[1] == ep.roll[1]
                  && lp.roll[2] == ep.roll[2],
              "S3 world_params.preferences survives (9 leans + roll[3], each distinct)");
        // Pinned to a LITERAL, not compared to the original: a writer and
        // reader that both omitted the field would compare equal at the default
        // and say nothing. BL-839's field default is `mid`, so `high` here can
        // only have arrived through the seam.
        check(lp.history_turbulence == lean::high,
              "S3 the BL-839 turbulence lean survives (high, not the mid default)");
        // The differential the requirement actually asks for: the two year
        // fields must come back DISTINCT and in the right slots. Comparing
        // round-tripped-to-original cannot catch a swap if the writer and reader
        // swap symmetrically, so this pins them to their literal values.
        check(le.params.prehistory_years == 137 && le.params.epoch_year == -350,
              "S3 the epoch and prehistory fields land in the RIGHT slots (-350/137)");
        // BL-1047, pinned to literals for the same reason.
        check(le.params.era_seed == 0x5EEDu
                  && le.params.empires_start_year == -777
                  && le.params.empires_stop_year == 1111
                  && le.params.exploration_stop_year == 1555
                  && le.params.industrialisation_stop_year == 1888,
              "S3 era_seed and the four span years survive in their slots (BL-1047, v20)");
        // BL-1083, pinned to literals: five consecutive u32s (era_seed then the
        // four span seeds) are exactly the shape a symmetric transposition survives.
        check(le.params.span_seed[0] == 0x5A0Du && le.params.span_seed[1] == 0x5A1Du
                  && le.params.span_seed[2] == 0x5A2Du && le.params.span_seed[3] == 0x5A3Du,
              "S3 the four per-span seeds survive in their slots (BL-1083, v22)");
        check(!le.params.exploration_sim_enabled
                  && le.params.industrialisation_span_enabled
                  && !le.params.resume_seeds_corridor_tier,
              "S3 the three span switches survive in their slots (false/true/false, BL-1047)");
        // BL-1278, pinned to literals: two consecutive ints at the tail.
        check(le.params.nation_total_target == 17 && le.params.major_target == 4,
              "S3 the nation targets survive in their slots (17 / 4, BL-1278, v23)");
        // Pinned to literals, not compared to the original: three consecutive
        // int64s of the same type are exactly the shape a symmetric writer/reader
        // transposition survives.
        check(le.report.prehistory_corridors == 3187
                  && le.report.prehistory_junctions == 124
                  && le.report.markets_from_trade == 41,
              "S3 the BL-768 report counters survive (corridors / junctions / markets, each distinct)");
        check(le.report.bodies.size() == 1 && le.report.bodies[0].name == "Vhessari Prime"
                  && le.report.bodies[0].id == 41 && le.report.bodies[0].is_homeworld,
              "S3 the generation report's body entry survives (name, id, homeworld flag)");
        // BL-1088, save_game_version 22 -- the realm name table on each record,
        // pinned to literals: the empty entry must come back empty and in
        // place, and the two records' tables must not swap or truncate.
        check(le.report.bodies.size() == 1
                  && le.report.bodies[0].prehistory_timelapse.polity_name
                         == std::vector<std::string>{ "Oru Vethal", "", "Kasra Meen", "Thessa" }
                  && le.report.bodies[0].industrialisation_timelapse.polity_name
                         == std::vector<std::string>{ "Oru Vethal", "Dunmarr", "Kasra Meen", "Thessa",
                                                      "Ilvane Holt" },
              "S3 the realm name table survives on each record, an empty entry in place (BL-1088, v22)");
        // BL-1089, save_game_version 22 -- the polity fold's record, pinned to
        // literals: the ownerless sentinel, the absorbed range on the second
        // nation and the flat list, each in its own slot.
        check(le.report.bodies.size() == 1
                  && le.report.bodies[0].nation_ids == std::vector<entity_id>{ 907, 911 }
                  && le.report.bodies[0].nation_polity == std::vector<int32_t>{ -1, 3 }
                  && le.report.bodies[0].nation_absorbed_first == std::vector<int32_t>{ 0, 0 }
                  && le.report.bodies[0].nation_absorbed_count == std::vector<int32_t>{ 0, 2 }
                  && le.report.bodies[0].nation_absorbed == std::vector<int32_t>{ 1, 4 },
              "S3 the polity fold's record survives in its slots (BL-1089, v22)");

        // BL-766: the urban record. Pinned to LITERALS rather than compared
        // field-to-field, for the reason the year-slot row above gives — a
        // writer and reader that swap symmetrically compare equal to each other
        // and are still wrong.
        const bool settlement_ok =
            le.report.bodies.size() == 1
            && le.report.bodies[0].settlement.regions.size() == 2
            && le.report.bodies[0].settlement.regions[0].name == "Ashen Quarter"
            && le.report.bodies[0].settlement.regions[0].population == 84213
            && le.report.bodies[0].settlement.regions[0].industrial_lag_years == 47
            && le.report.bodies[0].settlement.regions[1].industrial_lag_years == 213
            && le.report.bodies[0].settlement.regions[0].centres == 3
            && le.report.bodies[0].settlement.regions[0].centres_razed == 0
            && le.report.bodies[0].settlement.regions[0].urban_population == 31775
            && le.report.bodies[0].settlement.regions[1].name == "Torrend Reach"
            && le.report.bodies[0].settlement.regions[1].population == 19507
            && le.report.bodies[0].settlement.regions[1].centres == 1
            && le.report.bodies[0].settlement.regions[1].centres_razed == 5
            && le.report.bodies[0].settlement.regions[1].urban_population == 12099
            // BL-777, save_game_version 7: the appended domain byte, distinct
            // and non-default on BOTH regions and different BETWEEN them.
            && le.report.bodies[0].settlement.regions[0].domain
                   == region_domain::coastal_water
            && le.report.bodies[0].settlement.regions[1].domain
                   == region_domain::open_ocean;
        check(settlement_ok,
              "S3 the region urban record and domain survive (centres / razed / urban heads "
              "/ domain, "
              "each distinct, both regions)");
        // BL-835, save_game_version 10. Asserted as a PAIR against its
        // neighbour: the failure this catches is not a dropped field (which
        // would desynchronise the whole stream and break every check below it)
        // but a TRANSPOSED one, and only distinct values on both sides can
        // tell those apart.
        check(le.report.bodies.size() == 1
                  && le.report.bodies[0].settlement.regions.size() == 2
                  && le.report.bodies[0].settlement.regions[0].manpower_stock == 5104
                  && le.report.bodies[0].settlement.regions[0].army_stock == 1662
                  && le.report.bodies[0].settlement.regions[1].manpower_stock == 2873
                  && le.report.bodies[0].settlement.regions[1].army_stock == 941,
              "S3 the army pool survives BESIDE the manpower pool it is raised "
              "from, unswapped (BL-835, both regions)");
        // BL-1091, save_game_version 22 -- the cradle records at the
        // settlement's tail. Pinned to the fixture's literals: two cradles,
        // distinct ids, names, affinities and breadths, so a transposed
        // affinity slot or a dropped breadth byte cannot compare equal.
        {
            const settlement_state& s = le.report.bodies.empty()
                                      ? env.report.bodies[0].settlement
                                      : le.report.bodies[0].settlement;
            const bool cradle_ok = le.report.bodies.size() == 1
                && s.cradle_name.size() == 2
                && s.cradle_name[0].first == 0 && s.cradle_name[0].second == "Vashet"
                && s.cradle_name[1].first == 4 && s.cradle_name[1].second == "Orunai"
                && s.cradle_package.size() == 2
                && s.cradle_package[0].first == 0
                && s.cradle_package[0].second.affinity[0] == 820
                && s.cradle_package[0].second.affinity[8] == 310
                && s.cradle_package[0].second.affinity[1] == 0
                && s.cradle_package[0].second.breadth == 2
                && s.cradle_package[1].first == 4
                && s.cradle_package[1].second.affinity[1] == 640
                && s.cradle_package[1].second.affinity[3] == 505
                && s.cradle_package[1].second.affinity[6] == 190
                && s.cradle_package[1].second.affinity[10] == 75
                && s.cradle_package[1].second.affinity[0] == 0
                && s.cradle_package[1].second.breadth == 4;
            check(cradle_ok,
                  "S3 the cradle names and packages survive at the settlement's tail "
                  "(BL-1091, save_game_version 22: two cradles, distinct ids, names, "
                  "affinities and breadths)");
        }
        // BL-817, save_game_version 11 -- the playback record. Written as one
        // predicate over every field of every entry, because the failure worth
        // catching here is a transposition inside a fixed-size array (the three
        // culture slots) and only distinct values on both sides can see it.
        {
            const era_timelapse& t = le.report.bodies.empty()
                                   ? env.report.bodies[0].prehistory_timelapse
                                   : le.report.bodies[0].prehistory_timelapse;
            const era_timelapse& o = env.report.bodies[0].prehistory_timelapse;
            bool play_ok = le.report.bodies.size() == 1
                        && t.steps.size() == o.steps.size()
                        && t.samples.size() == o.samples.size()
                        && t.culture_changes.size() == o.culture_changes.size();
            for (std::size_t i = 0; play_ok && i < o.steps.size(); ++i)
                play_ok = t.steps[i].year == o.steps[i].year
                       && t.steps[i].first_sample == o.steps[i].first_sample
                       && t.steps[i].sample_count == o.steps[i].sample_count;
            for (std::size_t i = 0; play_ok && i < o.samples.size(); ++i)
                play_ok = t.samples[i].population == o.samples[i].population
                       && t.samples[i].polity == o.samples[i].polity
                       && t.samples[i].regions == o.samples[i].regions
                       && t.samples[i].cap_military == o.samples[i].cap_military
                       && t.samples[i].cap_materials == o.samples[i].cap_materials
                       && t.samples[i].industry_points == o.samples[i].industry_points
                       && t.samples[i].navy_stock == o.samples[i].navy_stock       // BL-1095
                       && t.samples[i].port_stock_q == o.samples[i].port_stock_q;  // BL-1095
            for (std::size_t i = 0; play_ok && i < o.culture_changes.size(); ++i)
            {
                play_ok = t.culture_changes[i].year == o.culture_changes[i].year
                       && t.culture_changes[i].region == o.culture_changes[i].region
                       && t.culture_changes[i].other_q == o.culture_changes[i].other_q;
                for (int k = 0; play_ok && k < timelapse_culture_slots; ++k)
                    play_ok = t.culture_changes[i].id[k] == o.culture_changes[i].id[k]
                           && t.culture_changes[i].weight_q[k]
                                  == o.culture_changes[i].weight_q[k];
            }
            check(play_ok,
                  "S3 the playback record survives whole -- steps, per-polity samples and "
                  "the culture-share change list, slot for slot (BL-817)");
            bool ev_ok = t.events.size() == o.events.size();
            for (std::size_t i = 0; ev_ok && i < o.events.size(); ++i)
                ev_ok = t.events[i].year   == o.events[i].year
                     && t.events[i].kind   == o.events[i].kind
                     && t.events[i].region == o.events[i].region
                     && t.events[i].polity == o.events[i].polity
                     && t.events[i].other  == o.events[i].other;
            check(ev_ok && o.events.size() == 3,
                  "S3 the event layer survives whole, field for field, sentinel included (BL-916)");
            // BL-1106, save_game_version 22 -- the name table, list for list
            // and slot for slot, the empty name and the -1 sentinel included.
            check(t.civilisation_name == o.civilisation_name
                      && t.creed_name == o.creed_name
                      && t.polity_creed == o.polity_creed
                      && o.civilisation_name.size() == 3 && o.creed_name.size() == 2
                      && o.polity_creed.size() == 8,
                  "S3 the name table survives whole -- civilisation and creed names in "
                  "index order, the empty name, and polity_creed with its -1 sentinel "
                  "(BL-1106)");
        }
        // BL-1068, save_game_version 18 -- the Industrialisation span's own
        // record and counters, field for field, and NOT the prehistory
        // record read into the wrong slot.
        {
            bool ind_ok = le.report.bodies.size() == 1;
            if (ind_ok)
            {
                const era_timelapse& t = le.report.bodies[0].industrialisation_timelapse;
                const era_timelapse& o = env.report.bodies[0].industrialisation_timelapse;
                ind_ok = t.region_stride == 2 && t.start_year == 1660 && t.years == 300
                      && t.changes.size() == o.changes.size()
                      && t.events.size() == 4 && t.events[0].year == 1914
                      && t.events[0].region == 1 && t.events[0].polity == 9
                      && t.events[0].other == 6
                      // BL-1080: the furnace crossing and the industry sample.
                      && t.events[1].year == 1931
                      && t.events[1].kind == static_cast<uint8_t>(lapse_event_kind::furnace_lit)
                      && t.events[1].region == 0 && t.events[1].polity == 4
                      && t.events[1].other == lapse_event_none
                      // BL-1099 / BL-1100 (save_game_version 22): the works
                      // note and the rung crossing, kinds 21 and 22, admitted
                      // by the range check and read back field for field.
                      && t.events[2].year == 1940
                      && t.events[2].kind == static_cast<uint8_t>(lapse_event_kind::works_chartered)
                      && t.events[2].region == 1 && t.events[2].polity == 9
                      && t.events[2].other == 2
                      && t.events[3].year == 1947
                      && t.events[3].kind == static_cast<uint8_t>(lapse_event_kind::rung_crossed)
                      && t.events[3].region == 0 && t.events[3].polity == 4
                      && t.events[3].other == lapse_event_none
                      && t.samples.size() == 1 && t.samples[0].industry_points == 41250000
                      && t.samples[0].cap_materials == 6
                      && t.samples[0].navy_stock == 90 && t.samples[0].port_stock_q == 640; // BL-1095
                for (std::size_t i = 0; ind_ok && i < o.changes.size(); ++i)
                    ind_ok = t.changes[i].year == o.changes[i].year
                          && t.changes[i].region == o.changes[i].region
                          && t.changes[i].owner == o.changes[i].owner;
            }
            check(ind_ok && le.report.industrialisation_years == 300
                      && le.report.industrialisation_battles == 417
                      && le.report.industrialisation_conquests == 63
                      && le.report.industrialisation_foundings == 29,
                  "S3 the Industrialisation span's record and its four counters survive "
                  "whole (BL-1068)");
        }
        // BL-1104, save_game_version 22 -- the Culture round's own record,
        // field for field, and NOT the prehistory record (stride 2, -4000)
        // or the Industrialisation one read into the wrong slot: every
        // scalar here is distinct from both.
        {
            bool mig_ok = le.report.bodies.size() == 1;
            if (mig_ok)
            {
                const era_timelapse& t = le.report.bodies[0].migration_timelapse;
                const era_timelapse& o = env.report.bodies[0].migration_timelapse;
                mig_ok = t.region_stride == 3 && t.start_year == -9000 && t.years == 8600
                      && t.changes.size() == 2 && o.changes.size() == 2
                      && t.changes[0].year == -8800 && t.changes[0].region == 2
                      && t.changes[0].owner == 1
                      && t.changes[1].year == -6100 && t.changes[1].region == 0
                      && t.changes[1].owner == 2
                      && t.culture_changes.size() == 1
                      && t.culture_changes[0].year == -6100
                      && t.culture_changes[0].region == 2
                      && t.culture_changes[0].id[0] == 7 && t.culture_changes[0].id[1] == 3
                      && t.culture_changes[0].id[2] == -1
                      && t.culture_changes[0].weight_q[0] == 700
                      && t.culture_changes[0].weight_q[1] == 250
                      && t.culture_changes[0].other_q == 50
                      && t.events.size() == 1 && t.events[0].year == -7300
                      && t.events[0].kind == static_cast<uint8_t>(lapse_event_kind::culture_split)
                      && t.events[0].region == 2 && t.events[0].polity == 3
                      && t.events[0].other == 7
                      && t.steps.empty() && t.samples.empty();
            }
            check(mig_ok,
                  "S3 the Culture round's own record survives whole after the "
                  "Industrialisation one -- span, owners, the culture change and its "
                  "event, none of it the prehistory record misplaced (BL-1104)");
        }
        check(le.report.bodies.size() == 1
                  && le.report.bodies[0].settlement.median_industrial_year == 1843
                  && le.report.bodies[0].settlement.urban_map_drawn,
              "S3 settlement_state's own scalars survive, urban_map_drawn included");

        check(le.balance_history == env.balance_history
                  && le.income_history == env.income_history
                  && le.expenditure_history == env.expenditure_history,
              "S4 the three app histories survive, values and order");
        check(same_market_history(le.market_history, env.market_history),
              "S4 the per-market price/supply/demand series survive");
        check(le.building_rank_hist == env.building_rank_hist,
              "S4 the building rank window survives");

        check(le.primary_level == env.primary_level && le.overlay == env.overlay
                  && le.active_body == env.active_body
                  && le.selected_entity == env.selected_entity
                  && le.selected_province == env.selected_province,
              "S5 the ui_state slice's rung, lens and selection survive");
        check(le.pins == env.pins, "S5 the player's pins survive, in pin order (v28, BL-1603)");
        const auto same_views = [](const std::vector<canvas_pin>& a, const std::vector<canvas_pin>& b) {
            return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const canvas_pin& x, const canvas_pin& y) {
                return x.level == y.level && x.body == y.body && x.zoom == y.zoom && x.pan_x == y.pan_x
                    && x.pan_y == y.pan_y && x.rgb == y.rgb;
            });
        };
        check(le.canvas_pins.size() == 2 && same_views(le.canvas_pins, env.canvas_pins),
              "S5 the canvas pins survive, pictures too (v38)");
        {
            world         vw37;
            save_envelope ve;
            const std::string p37 = std::string(k_path) + ".v37";
            check(write_save_game_at(p37, w, env, save_game_version_pre_canvas_pins)
                      && read_save_game(p37, vw37, ve) && ve.canvas_pins.empty() && ve.pins == env.pins
                      && ve.seat_draw_seed == env.seat_draw_seed,
                  "S5 a v37 save opens whole, with no canvas pins");
            std::remove(p37.c_str());
        }
        check(le.seat_draw_seed == env.seat_draw_seed && le.seat_draw_kind == env.seat_draw_kind,
              "S5 the seat's draw seed and kind survive (v35, BL-1901)");
        check(le.solar_zoom == env.solar_zoom && le.solar_pan_x == env.solar_pan_x
                  && le.solar_pan_y == env.solar_pan_y && le.circum_zoom == env.circum_zoom
                  && le.circum_pan_x == env.circum_pan_x && le.circum_pan_y == env.circum_pan_y
                  && le.planetary_zoom == env.planetary_zoom
                  && le.planetary_pan_x == env.planetary_pan_x
                  && le.planetary_pan_y == env.planetary_pan_y,
              "S5 all nine camera floats survive, unswapped");

        check(same_ring(lw.exchanges, w.exchanges),
              "S6 the exchange record survives the whole file (12 rows, cursors included)");
        check(lw.exchanges.size() == 12 && lw.exchanges.total == 12,
              "S6 and it is not vacuously empty on either side");
    }

    // -----------------------------------------------------------------------
    // S6 -- a WRAPPED ring, whose stored order is not its chronological order
    // -----------------------------------------------------------------------
    // The case the cursors exist for. A reader that dropped `next` would still
    // pass the check above (an unwrapped ring has next == 0) and would hand every
    // consumer the history rotated at the wrap point.
    {
        world w = make_world();
        seed_exchanges(w, exchange_record_ring::capacity + 5);
        const save_envelope env = make_envelope();

        check(w.exchanges.next == 5, "S6 the fixture ring really has wrapped");

        world         lw;
        save_envelope le;
        check(write_save_game(k_path, w, env) && read_save_game(k_path, lw, le),
              "S6 a wrapped ring writes and reads");
        check(same_ring(lw.exchanges, w.exchanges),
              "S6 a WRAPPED ring survives with its wrap cursor and lifetime count");

        bool chronological = true;
        for (std::size_t i = 1; i < lw.exchanges.size(); ++i)
            chronological = chronological
                && lw.exchanges.oldest_first(i).tick
                       == lw.exchanges.oldest_first(i - 1).tick + 1;
        check(chronological,
              "S6 the loaded ring still reads chronologically across the wrap");
    }

    // -----------------------------------------------------------------------
    // S7 -- a version mismatch is refused whole, destinations untouched
    // -----------------------------------------------------------------------
    {
        world w = make_world();
        seed_exchanges(w, 4);
        write_save_game(k_path, w, make_envelope());

        // The envelope version is the second uint32 of the file, immediately
        // after the IOSG magic. Bump it past what this build accepts.
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t bad = save_game_version + 1;
            f.write(reinterpret_cast<const char*>(&bad), sizeof(bad));
        }

        world         lw = make_world();
        save_envelope le;
        le.speed        = 99;
        le.selected_entity = 4242;
        seed_exchanges(lw, 2);
        const std::size_t rows_before  = lw.exchanges.size();
        const uint64_t    total_before = static_cast<uint64_t>(lw.exchanges.total);

        check(!read_save_game(k_path, lw, le), "S7 a bumped envelope version is REFUSED");
        check(le.speed == 99 && le.selected_entity == 4242,
              "S7 the destination envelope is untouched by the refusal");
        check(lw.exchanges.size() == rows_before
                  && static_cast<uint64_t>(lw.exchanges.total) == total_before,
              "S7 the destination world is untouched by the refusal");

        // And a bad magic, one field earlier.
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(0, std::ios::beg);
            const uint32_t bad = 0xDEADBEEFu;
            f.write(reinterpret_cast<const char*>(&bad), sizeof(bad));
        }
        check(!read_save_game(k_path, lw, le), "S7 a bad magic is refused too");

        // BL-916, save_game_version 13: the IMMEDIATE previous format, PINNED
        // TO A LITERAL. A v12 stream has no event-list length where v13 expects
        // one, so a reader that accepted it would take the next body entry's
        // name length as an event count. Refused whole. The literal is a PAST
        // format, which is the only kind this file pins (save_roundtrip.cpp's
        // rule): it can never be broken by a later bump, only made older.
        static_assert(save_game_version >= 13,
                      "BL-916 released layout 13; S8 names v12 as a refused predecessor");
        {
            write_save_game(k_path, w, make_envelope());
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v12 = 12;
            f.write(reinterpret_cast<const char*>(&v12), sizeof(v12));
        }
        le.speed = 99;
        check(!read_save_game(k_path, lw, le) && le.speed == 99,
              "S8 a v12-versioned stream (pre event layer) is refused with the destination untouched");
    }

    // -----------------------------------------------------------------------
    // S9 -- BL-1278: a v22 stream is the v23 stream minus its last eight bytes
    // (the two nation targets at the tail), and it still reads -- both targets
    // unset, everything else whole. The one accepted predecessor, pinned to a
    // literal (a past format: a later bump can only make it older).
    // -----------------------------------------------------------------------
    static_assert(save_game_version_prefix_compatible == 22,
                  "BL-1278 accepts exactly layout 22 as a strict prefix of 23");
    {
        world w = make_world();
        seed_exchanges(w, 4);
        const save_envelope env = make_envelope();
        // BL-1422: a GENUINE v22 file - its world and every resource_count-wide envelope
        // array 49 wide, no target tail - from the verification writer, not today's
        // bytes truncated (today's arrays are 55 wide since save_game_version 25).
        write_save_game_at(k_path, w, env, save_game_version_prefix_compatible);
        world         lw;
        save_envelope le;
        le.params.nation_total_target = 33; // must be overwritten with 0
        le.params.major_target        = 5;
        // BL-1642 (the tick is a month): every envelope before v30-with-world-v94 carries a
        // world written under the quarter tick, and read_save_game refuses it cleanly. The
        // genuine old file is still written; the row now pins its REFUSAL, destination untouched.
        check(!read_save_game(k_path, lw, le) && le.params.nation_total_target == 33 && le.params.major_target == 5,
              "S9 a v22 stream is REFUSED: its world predates the monthly tick (world v94, BL-1642)");

        // v21 is still refused: the exception is one layout wide.
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v21 = 21;
            f.write(reinterpret_cast<const char*>(&v21), sizeof(v21));
        }
        le.speed = 99;
        check(!read_save_game(k_path, lw, le) && le.speed == 99,
              "S9 a v21-versioned stream is still refused, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S9p -- BL-1641 (one building per product, world v94): the game refuses a save
    // whose world predates the split, and says why; today's save carries no reason.
    // The reader itself still reads the older layouts (the rows around this one).
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_one_product == 94 && world_save_version >= 94,
                      "S9p pins v94 as the first world after one building per product");
        world w = make_world();
        const save_envelope env = make_envelope();
        check(write_save_game_at(k_path, w, env, save_game_version_stacked)
                  && !save_game_refusal_reason(k_path).empty(),
              "S9p a v29 save (its world v89, before the split) carries the game's refusal reason");
        check(write_save_game(k_path, w, env) && save_game_refusal_reason(k_path).empty(),
              "S9p today's save carries none");
        check(save_game_refusal_reason(std::string(k_path) + ".missing").empty(),
              "S9p a missing file carries none (the read refuses it on its own terms)");
    }

    // -----------------------------------------------------------------------
    // S9q -- BL-1712 (the tech tree trim, world v99): v99's layout is v98's, but a
    // node index names a different node, so the game refuses a v98 world and says why.
    // Today's save is stamped down to v98 in place (envelope magic, envelope version,
    // world magic, then the world version at byte 12).
    // -----------------------------------------------------------------------
    {
        static_assert(k_world_save_version_tree_trim == 99 && world_save_version >= 99,
                      "S9q pins v99 as the first world of the trimmed tree");
        world w = make_world();
        const save_envelope env = make_envelope();
        check(write_save_game(k_path, w, env), "S9q today's save writes");
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(12, std::ios::beg);
            const uint32_t v98 = 98;
            f.write(reinterpret_cast<const char*>(&v98), sizeof(v98));
        }
        world lw;
        save_envelope le;
        check(!save_game_refusal_reason(k_path).empty() && !read_save_game(k_path, lw, le),
              "S9q a world stamped v98 (the untrimmed tree) carries the refusal reason and is refused");
    }

    // -----------------------------------------------------------------------
    // S9b -- BL-1422 (save_game_version 24): a GENUINELY NARROW v23 envelope, its
    // bodies' planetology endowments and its market history 49 wide, reads whole: the
    // first 49 slots as written, the five kit goods 0 / empty, and every field after
    // the bodies (the market history, the view floats, the targets) intact.
    // -----------------------------------------------------------------------
    {
        world w = make_world();
        save_envelope env = make_envelope();
        check(!env.report.bodies.empty(), "S9b anchor: the fixture envelope carries a body");
        if (!env.report.bodies.empty())
        {
            auto& st = env.report.bodies[0].state.endowment;
            for (std::size_t r = 0; r < resource_count; ++r)
                st[r] = 1.0f + 0.125f * static_cast<float>(r);
            env.report.bodies[0].undrawn.endowment = st;
        }
        check(write_save_game_at(k_path, w, env, save_game_version_pre_kit_goods),
              "S9b the verification writer wrote a v23 file");
        world         lw;
        save_envelope le;
        // BL-1642 (the tick is a month): every envelope before v30-with-world-v94 carries a
        // world written under the quarter tick, and read_save_game refuses it cleanly. The
        // genuine old file is still written; the row now pins its REFUSAL, destination untouched.
        const bool ok = read_save_game(k_path, lw, le);
        check(!ok && le.report.bodies.empty(), "S9b a narrow v23 file with bodies is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        // The same narrow bytes stamped v24 misread and are REFUSED (the width matters).
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v24 = save_game_version_kit_goods;
            f.write(reinterpret_cast<const char*>(&v24), sizeof(v24));
        }
        world         bw;
        save_envelope be;
        be.speed = 77;
        check(!read_save_game(k_path, bw, be) && be.speed == 77,
              "S9b a narrow file stamped v24 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S9c -- BL-1436 (save_game_version 25): a v24 envelope, its arrays 54 wide and its
    // world a v75 snapshot, reads whole: the first 54 slots as written, airframes 0.
    // -----------------------------------------------------------------------
    {
        static_assert(save_game_version_airframes == 25 && save_game_version_pre_airframes == 24,
                      "S9c pins v25 as airframes' envelope layout");
        world w = make_world();
        save_envelope env = make_envelope();
        if (!env.report.bodies.empty())
        {
            auto& st = env.report.bodies[0].state.endowment;
            for (std::size_t r = 0; r < resource_count; ++r)
                st[r] = 1.0f + 0.125f * static_cast<float>(r);
            env.report.bodies[0].undrawn.endowment = st;
        }
        check(write_save_game_at(k_path, w, env, save_game_version_pre_airframes),
              "S9c the verification writer wrote a v24 file");
        world         lw;
        save_envelope le;
        // BL-1642 (the tick is a month): a v24 envelope carries a world written under the
        // quarter tick, and read_save_game refuses it cleanly; the row pins the REFUSAL.
        const bool ok = read_save_game(k_path, lw, le);
        check(!ok && le.report.bodies.empty(),
              "S9c a v24 file is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v25 = save_game_version_airframes;
            f.write(reinterpret_cast<const char*>(&v25), sizeof(v25));
        }
        world         bw;
        save_envelope be;
        be.speed = 77;
        check(!read_save_game(k_path, bw, be) && be.speed == 77,
              "S9c a 54-wide file stamped v25 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S9d -- BL-1527 (save_game_version 26): a v25 envelope, its arrays 55 wide and its
    // world a v80 snapshot, reads whole: the first 55 slots as written, ship hulls 0.
    // -----------------------------------------------------------------------
    {
        static_assert(save_game_version_ship_hulls == 26 && save_game_version_pre_ship_hulls == 25,
                      "S9d pins v26 as ship hulls' envelope layout");
        world w = make_world();
        save_envelope env = make_envelope();
        if (!env.report.bodies.empty())
        {
            auto& st = env.report.bodies[0].state.endowment;
            for (std::size_t r = 0; r < resource_count; ++r)
                st[r] = 1.0f + 0.125f * static_cast<float>(r);
            env.report.bodies[0].undrawn.endowment = st;
        }
        check(write_save_game_at(k_path, w, env, save_game_version_pre_ship_hulls),
              "S9d the verification writer wrote a v25 file");
        world         lw;
        save_envelope le;
        // BL-1642 (the tick is a month): every envelope before v30-with-world-v94 carries a
        // world written under the quarter tick, and read_save_game refuses it cleanly. The
        // genuine old file is still written; the row now pins its REFUSAL, destination untouched.
        const bool ok = read_save_game(k_path, lw, le);
        check(!ok && le.report.bodies.empty(), "S9d a v25 file is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v26 = save_game_version_ship_hulls;
            f.write(reinterpret_cast<const char*>(&v26), sizeof(v26));
        }
        world         bw;
        save_envelope be;
        be.speed = 77;
        check(!read_save_game(k_path, bw, be) && be.speed == 77,
              "S9d a 55-wide file stamped v26 is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S11 -- SAVE_BUILDING_REPORT (save_game_version 27): the last economy
    // report's read slice and the corp standings round-trip FIELD-EXACT, and
    // the indices the reader rebuilds equal the ones a live report holds.
    // S12 -- a v25 stream (no tail) still reads whole and opens with an EMPTY
    // report, as every load did before v27.
    // -----------------------------------------------------------------------
    static_assert(save_game_version == 38 && save_game_version_econ_report == 27
                      && save_game_version_pre_econ_report == 25,
                  "S11/S12 pin v27 as the first last-report layout over a v25 prefix (v37 today)");
    {
        world w = make_world();
        save_envelope env = make_envelope();
        economy_report& r = env.last_econ_report;
        // The fixture's ids run to 9000: a report row count is capped by the ids the
        // world has issued (S13), so the hand-built world must have issued them.
        w.set_next_entity_id(9000);
        // Every field a distinct non-dyadic value, so a field read into its
        // neighbour shows.
        for (int k = 0; k < 3; ++k)
        {
            building_report b;
            b.building = 7001 + k;
            b.corp     = 61 + k;
            b.body     = 3;
            b.type     = k == 0 ? building_type::extraction_site : building_type::processing_facility;
            b.target_resource = resource_type::copper_ore;
            b.recipe   = static_cast<uint16_t>(11 + k);
            b.active   = k != 1;
            b.idle     = k == 1;
            b.exhausted = k == 2;
            b.output_quantity     = 3.3f + k;
            b.effective_workforce = 0.7f + 0.1f * k;
            b.has_limiting   = k == 2;
            b.limiting_input = resource_type::coal;
            b.method_fill    = 0.21f + 0.1f * k; // BL-1867 (v36)
            b.method_scalar  = 1.21f + 0.1f * k;
            b.method_units   = 5.7f + k;
            b.run            = 0.45f + 0.1f * k;
            for (std::size_t g = 0; g < resource_count; ++g)
            {
                b.wanted[g]     = 0.3f * static_cast<float>(g + 1) + 0.01f * k;
                b.suppressed[g] = 0.7f * static_cast<float>(g + 2) - 0.03f * k;
            }
            r.buildings.push_back(b);
        }
        corp_budget cb;
        cb.income = 101.1f; cb.expenditure = 22.3f; cb.maintenance = 3.7f; cb.wages = 9.9f;
        cb.interest = 0.3f; cb.levies = 1.1f; cb.upkeep = 2.9f; cb.force_units = 5;
        cb.force_unsupplied = 2; cb.subsidies = 4.1f; cb.taxes = 6.7f;
        r.budgets[61] = cb;
        cb.income = -7.7f;
        r.budgets[62] = cb;
        r.workforce_contention[{61, 3}] = 0.83f;
        r.workforce_contention[{62, 3}] = 0.37f;
        r.building_labour[7001] = 0.91f;
        r.building_labour[7003] = 0.13f;
        r.upkeep_unmet = {7002, 7003};
        lp_tick& lp = r.logistic_points;
        {
            lp_nation_row n;
            n.nation = 61; n.pool = 77.7f; n.supply_claim = 5.3f; n.supply_granted = 4.9f;
            n.made = {1.1f, 2.2f, 3.3f}; n.sources = {4, 5, 6}; n.claim = {0.1f, 0.2f, 0.3f};
            n.granted = {0.4f, 0.5f, 0.6f}; n.rule_set = true; n.left = {7.1f, 7.2f, 7.3f};
            n.trade_drawn = 8.9f;
            lp.nations.push_back(n);
            lp_source_row s;
            s.building = 7100; s.tile = 900; s.nation = 61; s.network = lp_network::sea;
            s.made = 12.5f; s.connected = false;
            lp.sources.push_back(s);
            lp_building_row br;
            br.building = 7001; br.owner = 61; br.nation = 61; br.cls = lp_class::champion;
            br.need = 10.3f; br.coverage = 0.77f; br.granted = 7.1f; br.fraction = 0.69f;
            lp.buildings.push_back(br);
            br.building = 7003; br.cls = lp_class::other; br.fraction = 0.21f;
            lp.buildings.push_back(br);
            lp_supply_row su;
            su.unit = 8001; su.nation = 61; su.tile = 901; su.need = 3.3f; su.cover = 0.6f;
            su.granted = 1.9f; su.paid_tile = 902; su.draw_steps = 3; su.share_permille = 575;
            su.recruits_delivered = 4;
            lp.supplies.push_back(su);
            lp.trade_anchors[40] = lp_trade_anchor{61, 0.55f};
            lp.trade_anchors[41] = lp_trade_anchor{null_entity, 0.0f};
            lp.resolved = true;
        }
        env.last_corp_standings.push_back(corp_standing{61, true, 2, 1234.5f, 0.375f, true});
        env.last_corp_standings.push_back(corp_standing{62, false, 1, -55.25f, 0.125f, false});
        // The live indices, as run_economy_step / resolve_logistic_points leave them.
        rebuild_report_indices(r);

        check(write_save_game(k_path, w, env), "S11 a v27 file with a last report was written");
        world         lw;
        save_envelope le;
        const bool ok = read_save_game(k_path, lw, le);
        check(ok, "S11 the v27 file reads back whole");
        const economy_report& g = le.last_econ_report;

        bool rows = ok && g.buildings.size() == r.buildings.size();
        for (std::size_t k = 0; rows && k < r.buildings.size(); ++k)
        {
            const building_report& a = r.buildings[k];
            const building_report& b = g.buildings[k];
            rows = a.building == b.building && a.corp == b.corp && a.body == b.body
                && a.type == b.type && a.target_resource == b.target_resource
                && a.recipe == b.recipe && a.active == b.active && a.idle == b.idle
                && a.exhausted == b.exhausted && a.output_quantity == b.output_quantity
                && a.effective_workforce == b.effective_workforce
                && a.has_limiting == b.has_limiting && a.limiting_input == b.limiting_input
                && a.run == b.run && a.wanted == b.wanted && a.suppressed == b.suppressed
                && a.method_fill == b.method_fill && a.method_scalar == b.method_scalar
                && a.method_units == b.method_units;
        }
        check(rows, "S11 every building_report field round-trips, BL-1543 wanted/suppressed included");
        check(ok && g.building_row == r.building_row && g.building_row.size() == 3
                  && g.building_row.at(7002) == 1,
              "S11 building_row is REBUILT on load and equals the live index");

        bool budgets = ok && g.budgets.size() == r.budgets.size();
        for (const auto& [id, a] : r.budgets)
        {
            const auto it = g.budgets.find(id);
            budgets = budgets && it != g.budgets.end() && it->second.income == a.income
                   && it->second.expenditure == a.expenditure
                   && it->second.maintenance == a.maintenance && it->second.wages == a.wages
                   && it->second.interest == a.interest && it->second.levies == a.levies
                   && it->second.upkeep == a.upkeep && it->second.force_units == a.force_units
                   && it->second.force_unsupplied == a.force_unsupplied
                   && it->second.subsidies == a.subsidies && it->second.taxes == a.taxes;
        }
        check(budgets, "S11 budgets round-trip, all eleven fields per corp");
        check(ok && g.workforce_contention == r.workforce_contention
                  && g.building_labour == r.building_labour && g.upkeep_unmet == r.upkeep_unmet,
              "S11 workforce_contention, building_labour and upkeep_unmet round-trip");

        const lp_tick& gl = g.logistic_points;
        bool lpok = ok && gl.nations.size() == 1 && gl.sources.size() == 1
                 && gl.buildings.size() == 2 && gl.supplies.size() == 1 && gl.resolved;
        if (lpok)
        {
            const lp_nation_row& a = lp.nations[0];
            const lp_nation_row& b = gl.nations[0];
            lpok = a.nation == b.nation && a.pool == b.pool && a.supply_claim == b.supply_claim
                && a.supply_granted == b.supply_granted && a.made == b.made
                && a.sources == b.sources && a.claim == b.claim && a.granted == b.granted
                && a.rule_set == b.rule_set && a.left == b.left && a.trade_drawn == b.trade_drawn;
            const lp_source_row& sa = lp.sources[0];
            const lp_source_row& sb = gl.sources[0];
            lpok = lpok && sa.building == sb.building && sa.tile == sb.tile
                && sa.nation == sb.nation && sa.network == sb.network && sa.made == sb.made
                && sa.connected == sb.connected;
            for (std::size_t k = 0; k < 2; ++k)
            {
                const lp_building_row& ba = lp.buildings[k];
                const lp_building_row& bb = gl.buildings[k];
                lpok = lpok && ba.building == bb.building && ba.owner == bb.owner
                    && ba.nation == bb.nation && ba.cls == bb.cls && ba.need == bb.need
                    && ba.coverage == bb.coverage && ba.granted == bb.granted
                    && ba.fraction == bb.fraction;
            }
            const lp_supply_row& ua = lp.supplies[0];
            const lp_supply_row& ub = gl.supplies[0];
            lpok = lpok && ua.unit == ub.unit && ua.nation == ub.nation && ua.tile == ub.tile
                && ua.need == ub.need && ua.cover == ub.cover && ua.granted == ub.granted
                && ua.paid_tile == ub.paid_tile && ua.draw_steps == ub.draw_steps
                && ua.share_permille == ub.share_permille
                && ua.recruits_delivered == ub.recruits_delivered;
            lpok = lpok && gl.trade_anchors.size() == 2
                && gl.trade_anchors.at(40).nation == 61 && gl.trade_anchors.at(40).cover == 0.55f
                && gl.trade_anchors.at(41).nation == null_entity;
        }
        check(lpok, "S11 logistic_points rows (nations, sources, buildings, supplies, anchors) round-trip");
        check(ok && gl.fraction == lp.fraction && gl.fraction.at(7003) == 0.21f
                  && gl.supply_share == lp.supply_share && gl.supply_share.at(8001) == 575,
              "S11 lp fraction and supply_share are REBUILT and equal the live lookups");

        bool st = ok && le.last_corp_standings.size() == 2;
        for (std::size_t k = 0; st && k < 2; ++k)
        {
            const corp_standing& a = env.last_corp_standings[k];
            const corp_standing& b = le.last_corp_standings[k];
            st = a.corp == b.corp && a.is_player == b.is_player
              && a.reach_bodies == b.reach_bodies && a.capital_balance == b.capital_balance
              && a.market_share == b.market_share && a.capital_disclosed == b.capital_disclosed;
        }
        check(st, "S11 the corp standings round-trip, order and every field");
        check(ok && g.agency_events.empty() && g.wants.empty() && g.purchases.empty()
                  && g.national_budget.transfers.empty() && g.research.empty(),
              "S11 the members outside the read slice read back empty");
        check(ok && le.planetary_pan_y == env.planetary_pan_y
                  && le.params.major_target == env.params.major_target,
              "S11 the fields before the tail are untouched by it");

        // A byte-identical re-save: the write is a pure function of what it holds.
        const std::string p2 = std::string(k_path) + ".2";
        write_save_game(p2.c_str(), lw, le);
        auto slurp = [](const std::string& p) {
            std::ifstream f(p, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(f), {});
        };
        check(ok && slurp(k_path) == slurp(p2), "S11 a loaded save re-saves byte-identical");
        std::remove(p2.c_str());

        // S12: the same envelope written at v25 has no tail and opens EMPTY.
        check(write_save_game_at(k_path, w, env, save_game_version_pre_econ_report),
              "S12 the verification writer wrote a v25 file");
        world         vw;
        save_envelope ve;
        ve.last_econ_report.buildings.push_back(building_report{}); // must be replaced
        ve.last_corp_standings.push_back(corp_standing{});
        // BL-1642 (the tick is a month): every envelope before v30-with-world-v94 carries a
        // world written under the quarter tick, and read_save_game refuses it cleanly. The
        // genuine old file is still written; the row now pins its REFUSAL, destination untouched.
        const bool vok = read_save_game(k_path, vw, ve);
        check(!vok && ve.last_econ_report.buildings.size() == 1 && ve.last_corp_standings.size() == 1,
              "S12 a v25 stream is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        // The naval merge: v26 (BL-1527, 56 wide, no tail) reads like v25 - an EMPTY report.
        check(write_save_game_at(k_path, w, env, save_game_version_ship_hulls),
              "S12 the verification writer wrote a v26 file");
        save_envelope ne;
        ne.last_corp_standings.push_back(corp_standing{});
        const bool nok = read_save_game(k_path, vw, ne);
        check(!nok && ne.last_corp_standings.size() == 1,
              "S12 a v26 stream is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        // The naval merge: v27 (55 wide, with the tail) still reads its report.
        check(write_save_game_at(k_path, w, env, save_game_version_econ_report),
              "S12 the verification writer wrote a v27 file");
        save_envelope te;
        const bool tok = read_save_game(k_path, vw, te);
        check(!tok && te.last_corp_standings.empty(), "S12 a v27 stream is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        // S14 (BL-1603; the space merge): the pins ride at the tail of v28 (the space
        // branch's layout, 55 wide) and v30; v27 and v29 carry none and open with none.
        // Every one reads its report whole.
        static_assert(save_game_version == 38 && save_game_version_space_pins == 28
                          && envelope_has_pins(28) && envelope_has_pins(30) && !envelope_has_pins(29)
                          && !envelope_has_pins(27),
                      "S14 pins v28 and v30 as the pins layouts");
        for (const uint32_t pv : { save_game_version_econ_report, save_game_version_space_pins,
                                   save_game_version_stacked })
        {
            check(write_save_game_at(k_path, w, env, pv), "S14 the verification writer wrote a v27/v28/v29 file");
            world         pw;
            save_envelope pe;
            pe.pins = { 99 }; // must be replaced
            const bool pok = read_save_game(k_path, pw, pe);
            check(!pok && pe.pins == std::vector<uint32_t>{ 99 },
                  "S14 a v27, v28 or v29 stream is REFUSED: its world predates the monthly tick (world v94, BL-1642)");
        }
        // BL-1891 (the era goods): v30, today's layout 56 wide carrying a v112 world, still
        // reads whole - its report and pins too - and the two new goods open at zero.
        static_assert(save_game_version_pre_era_goods == 30 && envelope_has_pins(30),
                      "S14b pins v30 as the 56-wide layout before the era goods");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_era_goods),
                  "S14b the verification writer wrote a v30 file");
            world         ew;
            save_envelope ee;
            const bool eok = read_save_game(k_path, ew, ee);
            check(eok && ee.pins == env.pins
                      && ee.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14b a v30 stream (56 wide, v112 world) reads whole, its report and pins too");
        }
        // BL-1892 (intelligence): v31, today's layout 58 wide carrying a v113 world, reads whole.
        static_assert(save_game_version_pre_intelligence == 31 && envelope_has_pins(31),
                      "S14c pins v31 as the 58-wide layout before intelligence");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_intelligence),
                  "S14c the verification writer wrote a v31 file");
            world         ew;
            save_envelope ee;
            const bool eok = read_save_game(k_path, ew, ee);
            check(eok && ee.pins == env.pins
                      && ee.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14c a v31 stream (58 wide, v113 world) reads whole, its report and pins too");
        }
        // BL-1893 (the late chain): v32, today's layout 59 wide carrying a v114 world, reads whole.
        static_assert(save_game_version_pre_late_chain == 32 && envelope_has_pins(32),
                      "S14d pins v32 as the 59-wide layout before the late chain");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_late_chain),
                  "S14d the verification writer wrote a v32 file");
            world         ew;
            save_envelope ee;
            const bool eok = read_save_game(k_path, ew, ee);
            check(eok && ee.pins == env.pins
                      && ee.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14d a v32 stream (59 wide, v114 world) reads whole, its report and pins too");
        }
        // BL-1894 (antimatter): v33, today's layout 65 wide carrying a v115 world, reads whole.
        static_assert(save_game_version_pre_antimatter == 33 && envelope_has_pins(33),
                      "S14e pins v33 as the 65-wide layout before antimatter");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_antimatter),
                  "S14e the verification writer wrote a v33 file");
            world         ew;
            save_envelope ee;
            const bool eok = read_save_game(k_path, ew, ee);
            check(eok && ee.pins == env.pins
                      && ee.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14e a v33 stream (65 wide, v115 world) reads whole, its report and pins too");
        }
        // BL-1920 (rockets): v35, today's layout 66 wide carrying a v121 world, reads whole.
        static_assert(save_game_version_pre_rockets == 35 && envelope_has_pins(35) && envelope_has_seat_draw(35),
                      "S14f pins v35 as the 66-wide layout before rockets");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_rockets),
                  "S14f the verification writer wrote a v35 file");
            world         ew;
            save_envelope ee;
            const bool eok = read_save_game(k_path, ew, ee);
            check(eok && ee.pins == env.pins && ee.seat_draw_seed == env.seat_draw_seed
                      && ee.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14f a v35 stream (66 wide, v121 world) reads whole, its report, pins and seat draw too");
        }
        // BL-1867 (engines and automobiles): v36, today's layout 67 wide carrying a v122 world.
        static_assert(save_game_version_pre_engines == 36 && envelope_has_pins(36) && envelope_has_seat_draw(36),
                      "S14g pins v36 as the 67-wide layout before engines");
        {
            check(write_save_game_at(k_path, w, env, save_game_version_pre_engines),
                  "S14g the verification writer wrote a v36 file");
            world         fw;
            save_envelope fe;
            const bool fok = read_save_game(k_path, fw, fe);
            check(fok && fe.pins == env.pins
                      && fe.last_corp_standings.size() == env.last_corp_standings.size(),
                  "S14g a v36 stream (67 wide, v122 world) reads whole, its report and pins too");
        }
        // A version no build has written is refused.
        write_save_game(k_path, w, env);
        {
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(4, std::ios::beg);
            const uint32_t v32 = save_game_version + 1;
            f.write(reinterpret_cast<const char*>(&v32), sizeof(v32));
        }
        save_envelope be;
        be.speed = 55;
        check(!read_save_game(k_path, vw, be) && be.speed == 55,
              "S12 a stream stamped v32 (no layout yet) is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S13 -- the v27 tail is an untrusted input (cold review of d4d7653b): a
    // hostile count, an out-of-range enum byte, a non-finite float and a
    // truncated tail are each REFUSED before anything is allocated or moved,
    // and the destination world and envelope are left exactly as they were.
    // The tail's offset is the size of the same envelope written at v26 (56 wide, no tail),
    // plus the world sections a v93 snapshot carries and the v26 file's v81 world does not.
    // -----------------------------------------------------------------------
    {
        auto file_size = [](const char* p) {
            return static_cast<std::uint64_t>(std::filesystem::file_size(p));
        };
        auto poke = [](const char* p, std::uint64_t at, const void* bytes, std::size_t n) {
            std::fstream f(p, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(static_cast<std::streamoff>(at), std::ios::beg);
            f.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(n));
        };
        auto refused_untouched = [&](const char* what) {
            world         lw = make_world();
            seed_exchanges(lw, 3);
            save_envelope le;
            le.speed = 99;
            le.last_corp_standings.push_back(corp_standing{4242, false, 0, 0.0f, 0.0f, false});
            const bool ok = read_save_game(k_path, lw, le);
            check(!ok && le.speed == 99 && le.last_corp_standings.size() == 1
                      && le.last_corp_standings[0].corp == 4242 && lw.exchanges.size() == 3,
                  what);
        };

        // (a)/(c): the S11-shaped report, one building row first in the tail.
        world w = make_world();
        w.set_next_entity_id(9000);
        save_envelope env = make_envelope();
        building_report b;
        b.building = 7001;
        b.type     = building_type::processing_facility;
        env.last_econ_report.buildings.push_back(b);
        write_save_game_at(k_path, w, env, save_game_version_ship_hulls);
        const std::uint64_t tail = file_size(k_path) + world_save_research_books_section_bytes(w)
                                 + world_save_growth_carry_section_bytes(w)
                                 + world_save_ended_section_bytes(w)
                                 + world_save_missile_section_bytes(w) // BL-1431: v89 carries the missiles
                                 + world_save_space_tail_bytes_after(80, w); // the space merge: v30 carries v93
        write_save_game(k_path, w, env);
        const std::uint64_t full = file_size(k_path);
        check(full > tail, "S13 anchor: the v29 file is longer than its tail offset (the tail is there)");
        {
            world lw; save_envelope le;
            check(read_save_game(k_path, lw, le) && le.last_econ_report.buildings.size() == 1,
                  "S13 anchor: the unpoked file reads");
        }

        // (a) a count of 2^26 - 1 rows: ~32 GB if allocated. Refused, not thrown.
        const uint32_t huge = (1u << 26) - 1u;
        poke(k_path, tail, &huge, sizeof huge);
        refused_untouched("S13a a 67M-row buildings count is REFUSED before allocating, destination untouched");
        // ... and a count past the ids the world issued, though the bytes might hold it.
        write_save_game(k_path, w, env);
        const uint32_t over_ids = 9001u;
        poke(k_path, tail, &over_ids, sizeof over_ids);
        refused_untouched("S13a a row count past the world's issued ids is REFUSED, destination untouched");
        // ... and one inside the id cap whose rows the bytes left cannot hold.
        write_save_game(k_path, w, env);
        const uint32_t over_bytes = 5000u; // 5000 x 473 bytes > the whole file
        poke(k_path, tail, &over_bytes, sizeof over_bytes);
        refused_untouched("S13a a row count the remaining bytes cannot hold is REFUSED, destination untouched");

        // (b) building_type byte out of range: count(4) + three ids(12).
        write_save_game(k_path, w, env);
        const uint8_t bad_type = 200;
        poke(k_path, tail + 4 + 12, &bad_type, 1);
        refused_untouched("S13b an out-of-range building_type byte is REFUSED, destination untouched");

        // (c) a truncated tail.
        write_save_game(k_path, w, env);
        std::filesystem::resize_file(k_path, full - 7);
        refused_untouched("S13c a truncated tail is REFUSED, destination untouched");

        // (b) lp_class out of range, and (d) a NaN, on a report holding ONE lp
        // building row and nothing else: eight empty counts (buildings, budgets,
        // contention, labour, unmet, lp nations, lp sources) then the lp
        // buildings count, then the row's three ids, then its class byte.
        save_envelope lpenv = make_envelope();
        lp_building_row row;
        row.building = 7001;
        row.cls      = lp_class::other;
        row.need     = 1.5f;
        lpenv.last_econ_report.logistic_points.buildings.push_back(row);
        write_save_game(k_path, w, lpenv);
        {
            world lw; save_envelope le;
            check(read_save_game(k_path, lw, le)
                      && le.last_econ_report.logistic_points.buildings.size() == 1
                      && le.last_econ_report.logistic_points.buildings[0].need == 1.5f,
                  "S13 anchor: the one-lp-row file reads");
        }
        const std::uint64_t cls_at = tail + 8 * 4 + 12;
        const uint8_t bad_cls = 9;
        poke(k_path, cls_at, &bad_cls, 1);
        refused_untouched("S13b an out-of-range lp_class byte is REFUSED, destination untouched");
        write_save_game(k_path, w, lpenv);
        const float nan = std::numeric_limits<float>::quiet_NaN();
        poke(k_path, cls_at + 1, &nan, sizeof nan); // the row's `need`
        refused_untouched("S13d a NaN in the tail is REFUSED, destination untouched");
        const float inf = std::numeric_limits<float>::infinity();
        write_save_game(k_path, w, lpenv);
        poke(k_path, cls_at + 1, &inf, sizeof inf);
        refused_untouched("S13d an infinity in the tail is REFUSED, destination untouched");
    }

    // -----------------------------------------------------------------------
    // S10 -- BL-1278: an illegal target pair in a v23 stream is corrupt and
    // refused whole (nation_targets_valid), never clamped.
    // -----------------------------------------------------------------------
    {
        world w = make_world();
        save_envelope bad = make_envelope();
        bad.params.nation_total_target = 3;
        bad.params.major_target        = 5; // total < majors
        check(!nation_targets_valid(bad.params), "S10 total < majors is invalid");
        write_save_game(k_path, w, bad);
        world         lw;
        save_envelope le;
        le.speed = 99;
        check(!read_save_game(k_path, lw, le) && le.speed == 99,
              "S10 a stream with total < majors is refused, destination untouched");
        bad.params.nation_total_target = 41;
        bad.params.major_target        = 0;
        write_save_game(k_path, w, bad);
        check(!read_save_game(k_path, lw, le) && le.speed == 99,
              "S10 a stream with total 41 (> 40) is refused");
        bad.params.nation_total_target = 0;
        bad.params.major_target        = 7;
        write_save_game(k_path, w, bad);
        check(!read_save_game(k_path, lw, le) && le.speed == 99,
              "S10 a stream with majors 7 (> 6) is refused");
        world_params ok{};
        check(nation_targets_valid(ok), "S10 {0, 0} (unset) is valid");
        ok.nation_total_target = 40; ok.major_target = 6;
        check(nation_targets_valid(ok), "S10 {40, 6} is valid");
        ok.nation_total_target = 6; ok.major_target = 6;
        check(nation_targets_valid(ok), "S10 {6, 6} is valid");
        ok.nation_total_target = -1; ok.major_target = 0;
        check(!nation_targets_valid(ok), "S10 a negative total is invalid");
    }

    // -----------------------------------------------------------------------
    // S15 -- BL-1901 (save_game_version 31): the seat's draw seed and kind ride at
    // the tail after the pins. A v30 stream (the strict prefix) reads WHOLE and
    // opens with no seat draw recorded; a kind byte past the last kind is corrupt
    // and REFUSED with the destination untouched.
    // -----------------------------------------------------------------------
    {
        static_assert(save_game_version == 38 && save_game_version_pre_seat_draw == 34
                          && envelope_has_seat_draw(35) && !envelope_has_seat_draw(34),
                      "S15 pins v35 as the seat-draw layout over a v34 prefix");
        world w = make_world();
        w.set_next_entity_id(9000);
        save_envelope env = make_envelope();
        check(write_save_game_at(k_path, w, env, save_game_version_pre_seat_draw),
              "S15 the verification writer wrote a v34 file");
        world         vw;
        save_envelope ve;
        ve.seat_draw_seed = 7;
        ve.seat_draw_kind = seat_draw_pinned;
        const bool vok = read_save_game(k_path, vw, ve);
        check(vok && ve.pins == env.pins && ve.seat_draw_seed == 0 && ve.seat_draw_kind == seat_draw_none,
              "S15 a v34 stream reads whole and opens with no seat draw recorded");

        write_save_game(k_path, w, env);
        {
            // The kind is the file's LAST byte.
            const auto size = static_cast<std::uint64_t>(std::filesystem::file_size(k_path));
            std::fstream f(k_path, std::ios::binary | std::ios::in | std::ios::out);
            f.seekp(static_cast<std::streamoff>(size - 1), std::ios::beg);
            const uint8_t bad = static_cast<uint8_t>(seat_draw_kind_max + 1);
            f.write(reinterpret_cast<const char*>(&bad), 1);
        }
        world         bw = make_world();
        save_envelope be;
        be.speed = 77;
        check(!read_save_game(k_path, bw, be) && be.speed == 77,
              "S15 a seat draw kind past the last kind is REFUSED, destination untouched");
    }

    std::remove(k_path);

    std::printf("\n%s (%d failure(s))\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
