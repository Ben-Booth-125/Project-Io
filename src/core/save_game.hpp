#pragma once

#include "core/save_names.hpp"
#include "ui/plot_history.hpp"
#include "ui/ui_state.hpp"
#include "world/economy_system.hpp"   // economy_report (part 5)
#include "world/hard_coded_world.hpp" // world_params, generation_report
#include "world/standing.hpp"         // corp_standing (part 5)
#include "world/world.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct military_capability_params; // world/recipe_registry.hpp (BL-1455)

// ---------------------------------------------------------------------------
// Save game -- the world snapshot plus its app-layer envelope (BL-536)
// ---------------------------------------------------------------------------
// `world_save.{hpp,cpp}` writes the WORLD. This writes a SAVE: that snapshot
// embedded whole, followed by the state that lives outside `world` and without
// which a load would open a campaign that is subtly not the one that was saved.
//
// The split is not bureaucratic. `world/*` must stay SDL-, ImGui- and Lua-free
// so the headless harnesses can link it; `ui_state.hpp` pulls in ImGui. Putting
// the envelope here is what keeps `save_roundtrip.cpp` able to exercise the
// world half on its own.
//
// FOUR PARTS, all named by Ben on 2026-08-22 when he took the full-envelope
// option over the narrow one:
//
//   1. The CLOCK -- sim/day/econ ticks, elapsed days, speed. Without it a load
//      resumes at tick 0 and every date on screen is wrong.
//   2. `world_params` -- the descriptor the world was built from, shown as "the
//      seed used", and the only record of what the player asked for.
//   3. The `generation_report` -- IN FULL. It is declared in
//      hard_coded_world.hpp as presentation data that "never enters `world`, so
//      it stays off the serialisation seam". That remains true of the WORLD
//      seam and is why it is here instead. Drop it and a loaded campaign opens
//      with a blank body biography, an empty Generation Ledger and a Continent
//      lens with no plates -- precisely the surfaces a design pass wants to
//      capture, which is what motivated this item.
//   4. The app-owned per-tick HISTORIES and a narrow `ui_state` slice.
//   5. THE LAST ECONOMY REPORT'S READ SLICE and the corp standings (Ben,
//      2026-11-09: "Everything recalculates after the first tick. It would be
//      good to load building profit info into the save"; save_game_version 27).
//      Before it a load opened with every building profit figure, the site
//      finder, the Selection element's profit bar and the ledgers empty until
//      the first econ tick. Saved: the fields a surface reads between a load
//      and that tick -- `buildings` (every `building_report` field, the BL-1543
//      wanted/suppressed arrays included), `budgets`, `workforce_contention`,
//      `building_labour`, `upkeep_unmet` and `logistic_points` (its rows and
//      trade anchors; `fraction` and `supply_share` are rebuilt from the rows)
//      -- and `m_last_corp_standings` whole. `building_row` is REBUILT on load
//      from `buildings`, never stored: an index is derived data.
//      NO WORLD LOGIC reads it across a tick: `run_settle_tick` builds its own
//      report, so the save carries it for the surfaces, and the world snapshot
//      stays the sim's whole state. Everything else on `economy_report` is a
//      within-tick register (wants, purchases, processor/hauler wants, shelf
//      rations, claims, the national budget pass, the scorers' traces) or an
//      event log already voiced when its tick ran (agency events, battle
//      dispatches, earmarks, firm exits, research, taxes, space and network
//      purchases, recruitment/refit/air tallies): no surface reads one between
//      a load and the next tick, so each opens empty, as before.
//
// WHAT IS DELIBERATELY LEFT OUT, and why each is not an oversight:
//   - The rest of `m_last_econ_report` -- see part 5 for which and why.
//   - The BL-198 resource-deposit series, whose own comment in app.hpp says
//     "app-owned, capped, UNSERIALISED... survives the session only". Honouring
//     that beats quietly overturning it in a different item.
//   - Everything else on `ui_state` -- panel open/closed flags, paging indices,
//     drill stacks, hover and chat state. Transient view state has no business
//     surviving a load, and freezing 632 lines of it into a format would make
//     every UI tweak a save-format change.
// ---------------------------------------------------------------------------

/// Leading magic identifying a save game: the bytes 'I','O','S','G'.
/// Distinct from `world_save_magic` ('IOSV') because these are different
/// things: a caller handed the wrong one should be told so, not part-way
/// through reading it.
inline constexpr uint32_t save_game_magic =
    (uint32_t('I')) | (uint32_t('O') << 8) | (uint32_t('S') << 16) | (uint32_t('G') << 24);

/// Format version for the ENVELOPE. Independent of `world_save_version`: the
/// two halves change for different reasons, and a UI slice gaining a field
/// should not invalidate saves whose world half is unchanged. A load checks
/// both, so a mismatch in either still rejects the whole file.
///
/// Bumped to 2 when `continent_state` gained its `divergent` raster: the
/// continents record (`w_continents` / `r_continents` in save_game.cpp) gains
/// one byte-vector immediately after `convergent`, ahead of `history`. That is
/// a MID-RECORD gap, so a v1 stream's per-body continents record misreads
/// `history` and every envelope section after it — refused whole on the same
/// strict-equality contract `read_save_game` already applies, rather than
/// part-read into a campaign that looks valid and is not.
///
/// Refusal is the whole compatibility story here, by the format's own design:
/// `read_save_game` compares this constant for equality and rejects on any
/// mismatch. There is no upgrade path to write, and adding one for a single
/// raster would be inventing a scheme this file does not have.
/// Bumped to 4 when `world_params` gained the industrial span's years (BL-747, the
/// two-span prehistory): `w_world_params` gains one int between
/// `prehistory_years` and `body_count`. A MID-RECORD gap again, so a v3
/// stream's world-params record misreads `body_count` and the preferences
/// after it — refused whole on the same strict-equality contract, for the same
/// reason as the v2 bump above.
/// Bumped to 6 by TWO INDEPENDENT REGION GROWTHS THAT LANDED IN ONE WAVE, and
/// the number is 6 rather than 5 precisely because of that. Both wave-1 items
/// bumped 4 -> 5 in isolation, each correctly, in separate worktrees:
///
///   BL-766 (population map drawn early) appended the URBAN RECORD - two ints
///     and an int64 at the END of the region record - and added
///     `urban_map_drawn` to `w_settlement` after `median_industrial_year`.
///   BL-748 (the furnace moves inside the run) inserted `industrial_lag_years`
///     as one int BETWEEN `industrialised` and `nation`.
///
/// Merged, the stream carries BOTH, so it is neither item's v5 and calling it 5
/// would have been the worst possible outcome: two different on-disk layouts
/// sharing one version number, each readable only by the build that wrote it,
/// with the strict-equality check waving both through. A version is a claim
/// about a LAYOUT, not a count of how many times someone edited the file.
///
/// The write and read orders were reconciled and then PROVED by round-trip
/// rather than by inspection - `industrial_lag_years` mid-record, then the three
/// urban fields at the tail, in `w_region` and `r_region` alike.
///
/// A v4 or v5 stream misreads `nation` and everything after it, in a record that
/// repeats hundreds of times per body, so both are refused whole on the same
/// strict-equality contract as the v2 and v4 bumps above.
///
/// LAYOUT 7 = LAYOUT 6 PLUS ONE BYTE AT THE TAIL OF EVERY REGION RECORD.
///
/// BL-777 (the region domain) gives `region` a `region_domain` — the three-way
/// land / coastal_water / open_ocean split the province layer already uses,
/// brought down to the grain the Era -1 sim acts on. It is written by
/// `w_region` as a single enum byte AFTER `urban_population`, which is the last
/// field layout 6 wrote, and read back by `r_region` in the same place with a
/// range check against `region_domain::open_ocean`.
///
/// So layout 7 is layout 6 with exactly one appended byte per region, and
/// nothing moved. That still refuses every v6 stream whole, and correctly: a
/// v6 reader handed a v7 stream would run one byte behind for the whole rest of
/// the file, and a v7 reader handed a v6 stream would consume the NEXT region's
/// `anchor` low byte as this one's domain. Appending is not compatibility; the
/// strict-equality check is the compatibility story, as it has been since v2.
///
/// THIS IS THE ONLY BUMP IN ITS WAVE, deliberately, and the v6 note above says
/// why that matters: two items each bumping "the next number" in separate
/// worktrees produce two on-disk layouts sharing one version, each readable
/// only by the build that wrote it.
///
/// LAYOUT 13 = LAYOUT 12 PLUS ONE VECTOR AT THE TAIL OF EVERY TIME-LAPSE
/// (BL-916, the event layer): `era_timelapse::events`, written after the
/// culture-change list by `w_timelapse` and read back in the same place by
/// `r_timelapse` with a range check on the kind byte. A v12 stream has no
/// length prefix where v13 expects one, so it is refused whole on the same
/// strict-equality contract; there is no "older saves read an empty list" path
/// because there is no partial read at all — an unversioned tail would be read
/// as the NEXT body entry's name length.
/// LAYOUT 14 = LAYOUT 13 PLUS ONE `era_timelapse` PER BODY ENTRY, PLUS FOUR
/// REPORT-LEVEL COUNTERS (BL-946): the Exploration span's own record,
/// `generation_report::body_entry::exploration_timelapse`, written by
/// `w_body_entry` right after `prehistory_timelapse` and read back the same
/// way by `r_body_entry`; and `exploration_years/battles/conquests/foundings`
/// on `generation_report` itself, written by `w_report` right after the
/// prehistory counters. Same strict-equality refusal as every prior bump — a
/// v13 stream has no bytes there at all, so partial-reading it would misparse
/// the next field.
///
/// 15 (BL-969): `handoff_invalid` / `handoff_violation` on `generation_report`,
/// written by `w_report` after the Exploration counters -- the two handoff
/// validators' verdict on the shipped path. Same strict-equality refusal: a
/// v14 stream has no bytes there.
/// Bumped to 16 by BL-961 (the thermal series): `planetology_state` gains
/// `thermal_series` — a float vector, `continent_drift_epochs + 1` long, written
/// by `w_planetology_state` between `core_exposed` and the body profile, in
/// declaration order. A MID-RECORD gap in every body's planetology record (and
/// its `undrawn` twin), so a v15 stream misreads the profile and everything
/// after it — refused whole on the same strict-equality contract as every prior
/// bump. Serialised at all because the Generation Ledger replays a body's tiles
/// from the saved record, and the Life phase's palaeo pre-pass now reads the
/// series; a replay without it would place coal and petroleum from the present.
///
/// LAYOUT 18 = LAYOUT 16 PLUS ONE `era_timelapse` PER BODY ENTRY, PLUS FOUR
/// REPORT-LEVEL COUNTERS (BL-1068, the Industrialisation span's own record):
/// `generation_report::body_entry::industrialisation_timelapse`, written by
/// `w_body_entry` right after `exploration_timelapse`, and
/// `industrialisation_years/battles/conquests/foundings`, written by `w_report`
/// at its tail after the handoff verdict. The BL-946 shape one span later, and
/// the same strict-equality refusal: a v16 stream has no bytes there. 18 and
/// not 17 because an unmerged branch (worktree-agent-a56fcafdff713aafe, BL-841)
/// already carries a v17 layout of its own -- two layouts must never share a
/// number (the v6 note above), so the later claim skips it.
///
/// LAYOUT 19 = LAYOUT 18 MINUS TWO SETTLEMENT FIELDS, WITH A NARROWER RUNG
/// (BL-1074, the superseded arc's narrative passes deleted): `w_settlement` no
/// longer writes `checkpoints` (a vector) or `lacunae` (an int) between the
/// history and `median_industrial_year` -- their only writer was the rupture
/// pass -- and `max_rung` falls from `borders` to `surplus`, the Charter Act
/// and border-accord rungs having gone with their pass. A v18 stream carries
/// bytes this reader no longer consumes, so it is refused whole on the same
/// strict-equality contract as every prior bump.
///
/// LAYOUT 20 = LAYOUT 19 WITH A RE-CUT `world_params` RECORD (BL-1047, the
/// epoch flip): `w_world_params` drops the industrial span's years (the superseded
/// two-span arc's scope, retired) and gains `era_seed` after `seed`, then
/// `empires_start_year`, `empires_stop_year`, `exploration_sim_enabled`,
/// `exploration_stop_year`, `industrialisation_span_enabled`,
/// `industrialisation_stop_year` and `resume_seeds_corridor_tier` after
/// `prehistory_years`. Once the epoch stopped choosing the history, these are
/// what choose it, and a descriptor without them rebuilds a different world.
/// A MID-RECORD re-cut, so a v19 stream misreads everything from `abundance`
/// on -- refused whole on the same strict-equality contract. 20 is this
/// lane's claim; 21 is held by another lane and 17 by BL-841's branch.
///
/// LAYOUT 21 = LAYOUT 20 PLUS ONE INT64 AT THE TAIL OF EVERY POLITY SAMPLE, AND
/// ONE MORE EVENT KIND (BL-1080, the Industrialisation round shows industry):
/// `polity_sample::industry_points`, written by `w_timelapse` after
/// `cap_materials` in all four time-lapse records and read back in the same
/// place by `r_timelapse` (a negative is corrupt); and
/// `lapse_event_kind::furnace_lit`, which moves `lapse_event_kind::count` and so
/// the event-kind range check. A v20 stream is eight bytes short per sample,
/// so it is refused whole on the same strict-equality contract. 21 and not 20
/// because the generation lane holds 20 (the v6 note above: two layouts never
/// share a number).
///
/// LAYOUT 22 = LAYOUT 21 PLUS SPRINT 47's ONE ENVELOPE BUMP, which every
/// sprint-47 lane that needs the envelope shares (claimed once through
/// `next_save_version.js --kind envelope`):
///   - FOUR U32 IN THE DESCRIPTOR, DIRECTLY AFTER `era_seed` (BL-1083, one seed
///     per span): `world_params::span_seed[0..3]`, the per-round reroll counters
///     for the migration, Empires, Exploration and Industrialisation, written by
///     `w_world_params` and read back in the same place by `r_world_params`.
///     They decide WHICH history the descriptor rebuilds exactly as `era_seed`
///     does, so a descriptor without them is a different world. A MID-RECORD
///     insertion, so a v21 stream misreads everything from `abundance` on.
///   - EVENT KINDS appended to `lapse_event_kind` (each moves `count` and so
///     the event-kind range check; no field changes width):
///     `province_bought` (BL-1096, a native bought rather than taken),
///     `sea_lane_opened` (BL-1097, a sea leg's uses crossing the lane tier),
///     `inherited` (BL-1088, a resumed span restating a living realm at its
///     capital, ticker-silent; replaces the `founded` re-emit on the resume
///     path only; kind 20), `works_chartered` (BL-1099, a region's industry
///     points crossing the next multiple of a fraction of the running charter
///     price; kind 21) and `rung_crossed` (BL-1100, a polity's materials
///     capacity reaching the Industrial rung, at its capital; kind 22); later
///     sprint-47 lanes append theirs under this same number.
///   - THE CULTURE ROUND'S OWN RECORD ON EVERY BODY ENTRY (BL-1104):
///     `generation_report::body_entry::migration_timelapse`, a fourth
///     `w_timelapse` record straight after `industrialisation_timelapse` and
///     BEFORE the polity fold's arrays below, folded on every full build so the
///     adopted world keeps its migration past (empty on any body but the
///     cradle). Record-only: read by nothing at world setup.
///   - THE NAME TABLES AT THE TAIL OF EVERY TIME-LAPSE RECORD, in this order,
///     written by `w_timelapse` after the event list in all three records and
///     read back in the same place by `r_timelapse`:
///       1. `era_timelapse::civilisation_name` and `::creed_name` (two string
///          lists, index order) and `::polity_creed` (i32 per polity id, -1 =
///          none; any value under -1 is corrupt) — BL-1106, the ticker names
///          civilisations and creeds. Record-only: read by the ticker, by
///          nothing at world setup.
///       2. `era_timelapse::polity_name` (BL-1088, the realm name table): one
///          string per polity id.
///   - THE POLITY FOLD'S RECORD on every `generation_report::body_entry`
///     (BL-1089): five flat arrays after the four time-lapses — nation ids,
///     each nation's founding realm, and the absorbed-realm ranges — read by
///     the seat card and the per-world nation -> colour table.
///   - ONE MORE EVENT KIND, `cradle` (BL-1091, a cradle people's opening on
///     the migration record; 21 and 22 are held for lane F3's kinds), moving
///     `lapse_event_kind::count` and so the range check; and THE CRADLE
///     RECORDS AT THE TAIL OF EVERY SETTLEMENT RECORD, written by
///     `w_settlement` after `urban_map_drawn` and read back in the same place
///     by `r_settlement`: `settlement_state::cradle_name` (culture id + string
///     per cradle) and `::cradle_package` (culture id + the package's
///     `farm_class_count` u16 affinities and u8 breadth per cradle). Record
///     data the Culture round's ticker reads; nothing at world setup does.
///   - TWO FIELDS AT THE TAIL OF EVERY `polity_sample` (BL-1095, fleets and
///     ties), after `industry_points`: `navy_stock` (i64, the realm's standing
///     navy) and `port_stock_q` (i16, written as i32, the capital's built port
///     on 0-1000), written by `w_timelapse` and read back in the same place by
///     `r_timelapse`, which refuses a negative navy or a port off the scale.
///     Record-only: read by the time-lapse's hull and harbour marks, never at
///     world setup. And the kind `sea_leg_campaign` (24) appended to
///     `lapse_event_kind` — numbered past lane F3's 21/22 and lane F1's 23, so
///     the range check admits those numbers under this version whether or not
///     the lane that writes them has landed.
/// A v21 stream is refused whole on the same strict-equality contract.
///
/// LAYOUT 23 = LAYOUT 22 PLUS TWO INTS AT THE ENVELOPE'S TAIL (BL-1278, nation
/// count targets): `world_params::nation_total_target` then `::major_target`,
/// written by `w_envelope` after `planetary_pan_y` and read back by
/// `r_envelope` into `params`. At the TAIL, not inside `w_world_params`, on
/// purpose: it makes the v22 layout a strict prefix of v23, so this reader
/// accepts a v22 stream too and reads both targets as 0 (unset -- the natural
/// count, which is what a v22 world was built at). THE ONE EXCEPTION to the
/// strict-equality contract, and only for the immediately previous layout;
/// v21 and older are still refused whole. A v23 stream carrying an illegal
/// target pair (`nation_targets_valid`) is corrupt and refused whole.
/// AND TWO EVENT KINDS appended to `lapse_event_kind` under this number
/// (BL-1278 lane B, the closing rounds), each moving `count` and so the
/// event-kind range check; no field changes width: `absorbed_at_close` (25,
/// a closing-round absorption -- the size floor's, or one surplus to the
/// total) and `seceded_at_close` (26, a closing-round secession to the
/// total). A v22 stream carries none of
/// them, so the prefix acceptance above is unchanged.
/// v23 ALSO admits three `lapse_event_kind` values in the Industrialisation
/// record, written by the finish's majors reconciliation (BL-1278 lane C):
/// 27 `champion_chartered`, 28 `state_charter`, 29 `champion_bought_out`. No
/// field moves; a build that predates them refuses such a stream on the kind
/// range check, as it should.
/// v23 ALSO admits two `lapse_event_kind` values in the Empires record (BL-1290,
/// civil war deaths): 30 `civil_war_famine` and 31 `civil_war_flight` (`other`
/// = the destination region). No field moves, so no version bump; a build that
/// predates them refuses such a stream on the kind range check, as above.
/// v23 ALSO admits two more in the Empires record, appended by the rise and
/// fall (BL-1287): 32 `rise_pressed` and 33 `overextended`, each a level the
/// pattern's lean or backstop pressed. So the Empires record's v23 kinds are
/// 30-33 together (civil war 30-31, rise and fall 32-33). No field moves; the
/// kind range check is the only reader that changes, and a build that
/// predates them refuses such a stream on it.
/// v23 ALSO admits two more appended by the late culture (BL-1288): 34
/// `late_culture_chosen` (Empires record, once: `polity` = the culture index,
/// `other` = its remoteness by reach or none) and 35 `isolation_pressed` (the
/// backstop's level, `polity` = the culture index; in the Empires and the
/// Exploration record). No field moves, so no version bump; the range check
/// is the only reader that changes. The detector reads the late culture off
/// kind 34, so a stream written before it carries no late culture.
/// v23 ALSO admits three in the Industrialisation record, written by the world
/// war (BL-1289): 36 `war_joined` (the first in a record is the declaration),
/// 37 `ground_razed` and 38 `war_peace`; a demoted road is a `road_promoted`
/// at the lower tier, so no kind of its own.
/// v23 ALSO admits 39 `revolution` in the Industrialisation record (BL-1294,
/// INDUSTRIALISATION.md sec Revolution: a splinter takes the whole realm --
/// `region` the city it rose in, `other` the new regime). 34-35 are held by
/// another sprint-53 lane (the late culture, BL-1288); the range check admits them under this version
/// whether or not their writers have landed. The takeover's NEW NAME rides
/// the record's existing realm name table (`era_timelapse::polity_name`) and
/// its old name the Exploration record's entry for the same id, so no string
/// and no field is added. No field moves, so no version bump.
/// v23 ALSO admits 40 `late_culture_contact` in the Empires record (BL-1288
/// alignment: the realms in contact BY REACH the late culture's lag was read
/// against at the close; `other` = the walk). No field moves, so no version bump.
/// v23 ALSO admits 41 `rail_laid` in the Industrialisation record (BL-1255,
/// INDUSTRIALISATION.md sec Who lays rail: a realm that leans into works laid
/// a rail link out from its capital -- `region` the end already on its line,
/// `polity` the realm, `other` the region the line now reaches). No field
/// moves, so no version bump; a build that predates it refuses such a stream
/// on the kind range check. (The track itself is world state: world_save v49.)
/// v23 ALSO admits 42 `exclave_ceded` in the Industrialisation record (BL-1310,
/// NATION_GENERATION.md sec Pass 2e: a closing-round cession of ground cut off
/// from its realm's core -- `region` the lowest region whose ground moved,
/// `polity` the cedent, `other` the receiver, either none for unheld ground).
/// No field moves, so no version bump; a build that predates it refuses such
/// a stream on the kind range check.
/// v23 ALSO admits 43 `major_demoted` in the Industrialisation record (BL-1404:
/// the poorest surplus major demoted to a minor). Confirmed by BL-1407 on the
/// `exclave_ceded` precedent: no field moves, so no version bump; a build that
/// predates it refuses such a stream on the kind range check. (The world
/// snapshot inside the envelope carries its own version, world_save v56.)
/// LAYOUT 24 (BL-1422, the kit goods by kind): `resource_count` moved 49 -> 54, so EVERY
/// resource_count-wide array in the envelope is five elements longer: each body's
/// planetology endowment (`planetology_state::endowment`, written in the body record) and
/// the market history's per-market block of one series per resource. v23 and v22 stay
/// readable: the whole envelope read runs under `bio::scoped_array_width`, every such
/// array read 49 wide (`k_resource_count_pre_kit_goods`), the kit goods zero / empty.
/// LAYOUT 25 (BL-1436, the sixth kit good, airframes): `resource_count` moved 54 -> 55,
/// so every resource_count-wide envelope array is one element longer. v24 stays readable
/// with every such array read 54 wide (`k_resource_count_pre_airframes`), airframes empty;
/// v23 and v22 still 49 wide.
///
/// LAYOUT 26 (BL-1527, the seventh kit good, ship hulls; written on the naval branch):
/// `resource_count` moved 55 -> 56, so every resource_count-wide envelope array is one element
/// longer. No report tail. Read with every such array 56 wide.
///
/// LAYOUT 27 (SAVE_BUILDING_REPORT, Ben 2026-11-09) = LAYOUT 25 PLUS ONE RECORD AT THE
/// ENVELOPE'S TAIL, after the nation targets: the last economy report's read slice and
/// the corp standings (part 5 above), written by `w_last_report` / read by
/// `r_last_report`. 55 wide (it was written off v25, beside the naval branch's v26). At the
/// tail so v25 is a strict prefix: a v25 (or v26, or older accepted) stream ends before it
/// and opens with an empty report, exactly as every load did before v27. The rebuilt indices
/// (`building_row`, `logistic_points.fraction` and `.supply_share`) are never on disk.
///
/// LAYOUT 29 (the naval merge; 28 is held by the in-flight space-mechanics branch) = v26's
/// width with v27's tail: every resource_count-wide array 56 wide, and the last report at the
/// tail. The reader takes v25 (55, no report), v26 (56, no report), v27 (55, report) and v29
/// (56, report), each at its own width (`envelope_resource_width`).
///
/// LAYOUT 28 (BL-1603, pinned items; written on the space-mechanics branch off v27) =
/// LAYOUT 27 PLUS ONE ID LIST AT THE ENVELOPE'S TAIL, after the last report: the player's
/// pins (`ui_state::pinned.pins`, in pin order), part of the ui slice below - what the
/// player was WATCHING, beside what it was looking at. 55 wide, as v27. Front pins are
/// derived from the wars every frame and are never on disk.
///
/// LAYOUT 30 (the space-mechanics merge) = v29 PLUS v28's pins tail: every
/// resource_count-wide array 56 wide, the last report, then the pins. The reader takes
/// v25, v26, v27, v28 (55, report, pins), v29 (56, report, no pins) and v30; a stream
/// without the pins tail opens with no pins.
/// BL-1894: v33, the v34 layout with every resource_count-wide array 65 wide.
inline constexpr uint32_t save_game_version_pre_antimatter = 33;
/// // BL-1893: v32's layout, 65 wide
/// BL-1893: v32, the v33 layout with every resource_count-wide array 59 wide.
inline constexpr uint32_t save_game_version_pre_late_chain = 32;
/// // BL-1892: v31's layout, 59 wide
/// BL-1892: v31, the v32 layout with every resource_count-wide array 58 wide.
inline constexpr uint32_t save_game_version_pre_intelligence = 31;
/// // BL-1891: v30's layout, 58 wide (the era goods)
/// BL-1891: v30, the v31 layout with every resource_count-wide array 56 wide.
inline constexpr uint32_t save_game_version_pre_era_goods = 30;
///
/// LAYOUT 35 (BL-1901, the seat drawn at random; STARTUP.md § The seat) = v34 PLUS TWO
/// FIELDS AT THE ENVELOPE'S TAIL, after the pins: the seat's DRAW SEED (u32) and HOW the
/// seat was taken (u8, one of the `seat_draw_*` values below). The session rolls the draw
/// seed at Begin; recording it is what makes a seat reproducible from (world seed, draw
/// seed) without the world seed alone revealing it. At the tail so v34 is a strict prefix:
/// a v34 (or older accepted) stream ends before them and opens with `seat_draw_none`.
/// Why the envelope and not the world snapshot: the draw seed is an INPUT the app rolls,
/// like the descriptor `world_params` the envelope already carries, not simulation state
/// -- no system reads it, and the seat it chose is already in the world's own
/// `player_entity`. Putting it in the world would move every world digest for a value
/// nothing simulates.
///
/// LAYOUT 36 (BL-1920, rockets): `resource_count` moved 66 -> 67, so every resource_count-wide
/// envelope array is one longer. v35 is read with every such array 66 wide.
/// BL-1920: v35, the v36 layout with every resource_count-wide array 66 wide.
inline constexpr uint32_t save_game_version_pre_rockets = 35;
/// LAYOUT 37 (BL-1867, engines and automobiles) = v36 with every resource_count-wide array
/// 69 wide, and each building row of the last report followed by its method fill, scalar and
/// units (3 f32).
/// LAYOUT 38 (canvas pins; Ben, 2026-12-29) = v37 PLUS THE KEPT VIEWS AT THE ENVELOPE'S TAIL, after
/// the seat draw: a u32 count (at most k_canvas_pin_max), then for each its rung (u8), body (u32),
/// zoom and pan (3 f32), whether it has a picture (u8), and the picture (canvas_pin::k_rgb bytes).
/// v37 is a strict prefix: an older stream opens with none.
inline constexpr uint32_t save_game_version = 38;
/// The v38 layout without the canvas pins.
inline constexpr uint32_t save_game_version_pre_canvas_pins = 37;
/// Does an envelope of @p version carry the canvas pins? v38 on.
inline constexpr bool envelope_has_canvas_pins(uint32_t version) { return version >= 38; }
/// The first envelope whose report rows carry an extraction site's method draw.
inline constexpr uint32_t save_game_version_extraction_methods = 37;
/// BL-1920's v36, the v37 layout with every resource_count-wide array 67 wide.
inline constexpr uint32_t save_game_version_pre_engines = 36;
/// BL-1894's v34: 66 wide, report, pins; no seat draw tail.
inline constexpr uint32_t save_game_version_pre_seat_draw = 34;
/// Does an envelope of @p version carry the seat draw tail? v35 on.
inline constexpr bool envelope_has_seat_draw(uint32_t version) { return version >= 35; }
/// How a campaign's seat was taken (save_game_version 35; `save_envelope::seat_draw_kind`).
inline constexpr uint8_t seat_draw_none         = 0; ///< unknown: a save from before v35
inline constexpr uint8_t seat_draw_world_seed   = 1; ///< the autostart draw: the world seed, after the settle
inline constexpr uint8_t seat_draw_session      = 2; ///< the session's draw seed, before the settle (previewed)
inline constexpr uint8_t seat_draw_session_late = 3; ///< the session's draw seed, drawn again after the settle
inline constexpr uint8_t seat_draw_pinned       = 4; ///< named, not drawn: `--seat` or verify.take_seat
inline constexpr uint8_t seat_draw_spectated    = 5; ///< nobody seated (`--spectate`)
inline constexpr uint8_t seat_draw_kind_max     = seat_draw_spectated;
/// The space-mechanics branch's layout (BL-1603): 55 wide, report, pins.
inline constexpr uint32_t save_game_version_space_pins = 28;
/// Does an envelope of @p version carry the pins tail? v28 and v30 on (v29 does not).
inline constexpr bool envelope_has_pins(uint32_t version)
{
    return version == save_game_version_space_pins || version >= 30;
}
/// The first layout carrying the last economy report (part 5); every later layout carries it.
inline constexpr uint32_t save_game_version_econ_report = 27;
/// v25: the v27 layout without the last-report tail.
inline constexpr uint32_t save_game_version_pre_econ_report = 25;
/// BL-1527: the naval branch's layout, market history 56 series wide, no report tail.
inline constexpr uint32_t save_game_version_ship_hulls = 26;
/// BL-1527: v25, the v26 layout with the market history 55 series wide.
inline constexpr uint32_t save_game_version_pre_ship_hulls = 25;
/// The naval merge: the first layout both 56 wide and carrying the report.
inline constexpr uint32_t save_game_version_stacked = 29;
/// BL-1436: the first layout whose market history is 55 series wide.
inline constexpr uint32_t save_game_version_airframes = 25;
/// BL-1436: v24, the v25 layout with the market history 54 series wide.
inline constexpr uint32_t save_game_version_pre_airframes = 24;
/// The first layout whose market history is 54 series wide.
inline constexpr uint32_t save_game_version_kit_goods = 24;
/// v23: the v24 layout with the market history 49 series wide.
inline constexpr uint32_t save_game_version_pre_kit_goods = 23;
/// The earliest layout `read_save_game` still accepts (see LAYOUT 23).
inline constexpr uint32_t save_game_version_prefix_compatible = 22;

// save_game_extension: the one place the CLI, the quick-save binding, the named-save
// rule and the verify API read it, in core/save_names.hpp.

/// Everything a save carries that does not live on `world`.
///
/// A plain aggregate rather than a class: it is a transport record between
/// `app` and the serialiser, and giving it behaviour would put app policy in a
/// file whose job is bytes.
struct save_envelope
{
    // --- the clock ----------------------------------------------------------
    uint64_t sim_tick     = 0;
    uint64_t day_tick     = 0;
    uint64_t econ_tick    = 0;
    double   elapsed_days = 0.0;
    /// Speed index as saved. Restored as-is rather than forced to paused --
    /// see `sim_loop::restore`.
    int      speed        = 0;

    /// The descriptor the live world was built from.
    world_params params{};

    /// Per-body Planetology results, the continents raster, the settlement
    /// pass and the tile-pass inputs the Generation Ledger regenerates from.
    generation_report report{};

    // --- app-owned per-tick histories ---------------------------------------
    std::vector<float>      balance_history;
    std::vector<float>      income_history;
    std::vector<float>      expenditure_history;
    ui::market_plot_history market_history;

    /// The Budget ledger's rank-change column reads a rolling window of
    /// per-building profit ranks. Held as a `std::deque` on `app` (it pushes
    /// one end and drops the other); flattened to a vector on the seam, because
    /// the container choice is an app implementation detail and the FORMAT
    /// should not inherit it. Order is oldest-first, as on `app`.
    std::vector<std::unordered_map<entity_id, int>> building_rank_hist;

    // --- the ui_state slice -------------------------------------------------
    // What the player was LOOKING AT: which rung, at what framing, with what
    // selected and which lens lit. Nothing else.
    canvas_level     primary_level     = canvas_level::solar;
    overlay_mode     overlay           = overlay_mode::none;
    entity_id        active_body       = null_entity;
    entity_id        selected_entity   = null_entity;
    uint32_t         selected_province = 0;
    /// The player's pinned items, in pin order (save_game_version 28, BL-1603).
    std::vector<entity_id> pins;
    /// The player's kept views, in pin order (save_game_version 38).
    std::vector<canvas_pin> canvas_pins;

    float solar_zoom      = 1.0f, solar_pan_x = 0.0f, solar_pan_y = 0.0f;
    float circum_zoom     = 1.0f, circum_pan_x = 0.0f, circum_pan_y = 0.0f;
    float planetary_zoom  = 4.0f / 3.0f, planetary_pan_x = 0.0f, planetary_pan_y = 0.0f;

    // --- the last economy report (part 5; save_game_version 27) ------------
    /// The read slice of `app::m_last_econ_report`: `buildings`, `budgets`,
    /// `workforce_contention`, `building_labour`, `upkeep_unmet`,
    /// `logistic_points`. Every other member is written by nobody and reads back
    /// empty; `building_row` and the lp lookups are rebuilt by the reader. Empty on
    /// a v25-or-older stream.
    economy_report             last_econ_report;
    /// `app::m_last_corp_standings`, whole. Empty on a v25-or-older stream.
    std::vector<corp_standing> last_corp_standings;

    // --- the seat (save_game_version 31; BL-1901) ---------------------------
    /// The draw seed the seat was drawn with (the world seed for `seat_draw_world_seed`,
    /// 0 when nothing was drawn). 0 on a v30-or-older stream.
    uint32_t seat_draw_seed = 0;
    /// How the seat was taken: one of the `seat_draw_*` values. `seat_draw_none` on a
    /// v30-or-older stream; a value past `seat_draw_kind_max` is corrupt and refused.
    uint8_t  seat_draw_kind = seat_draw_none;
};

/// Rebuild the derived indices of a report whose rows were restored from a save:
/// `building_row` from `buildings`, and `logistic_points.fraction` / `.supply_share`
/// from the lp rows -- the same maps run_economy_step and resolve_logistic_points
/// fill. Exposed so a harness can prove a rebuilt index equals a live one.
void rebuild_report_indices(economy_report& r);

/// Write @p w and @p env to @p path as a complete save game.
///
/// Creates or truncates the file. Writes the IOSG header, then the embedded
/// world snapshot, then the envelope sections.
///
/// @param path Destination file path.
/// @param w    World to snapshot.
/// @param env  Envelope to write alongside it.
/// @return     True if the file was opened and written without a stream error.
bool write_save_game(const std::string& path, const world& w, const save_envelope& env);

/// VERIFICATION ONLY (BL-1422): write @p env and @p w at an older envelope layout
/// (`save_game_version_pre_kit_goods` or `save_game_version_prefix_compatible`): the
/// world as a v73 snapshot and every resource_count-wide envelope array 49 wide, so the
/// narrowed reader has a genuine producer. BL-1436: `save_game_version_pre_airframes`
/// writes a v75 world and 54-wide arrays. `save_game_version_pre_econ_report` (v25)
/// writes today's world and arrays with no last-report tail. False for any other version.
bool write_save_game_at(const std::string& path, const world& w, const save_envelope& env,
                        uint32_t version);

/// Read a save game from @p path into @p w and @p env.
///
/// ATOMIC ON FAILURE, on both halves: `read_world_snapshot` already builds into
/// a scratch world, and the envelope is read into a scratch `save_envelope` and
/// moved out only on full success. A rejected load leaves BOTH arguments
/// exactly as they were, so a caller can offer the failure to the player
/// without having lost the campaign already in memory.
///
/// @param path Source file path.
/// @param w    Destination world, untouched unless the whole read succeeds.
/// @param env  Destination envelope, same guarantee.
/// @return     True if the save was read whole; false on any rejection.
/// @p mil (BL-1455): the class terrain rows, threaded to `read_world_snapshot` so a
/// legacy stream's load-time step-off never lands a unit on a class wall.
/// @p base_price (BL-1422): the authored market base prices (world_gen.lua's
/// `kepler_market.base_price`, the table generation prices markets from), threaded to
/// `read_world_snapshot` so a pre-v74 world's markets get the five kit goods priced.
///
/// ONE BUILDING PER PRODUCT (Ben, 2026-11-11): the GAME refuses a save whose world
/// predates world v94 before it calls here - see `save_game_refusal_reason`.
/// THE MONTHLY TICK (BL-1642, Ben 2026-11-11): this reader itself refuses, whole, any
/// save whose world predates world v95 (its econ ticks count quarters); the world
/// reader (`read_world_snapshot`) still decodes the older layouts for the harnesses.
bool read_save_game(const std::string& path, world& w, save_envelope& env,
                    const military_capability_params* mil = nullptr,
                    const std::array<float, resource_count>* base_price = nullptr);

/// Why the game refuses to open @p path, in words a player reads: a save whose world
/// predates the monthly tick (world v95, BL-1642), or, older still, one whose
/// world predates one building per product (world v94; Ben, 2026-11-11 - such a save
/// is refused whole, not migrated: its stacks may mix methods and its buildings may run
/// another product's recipe). Empty for a file that is not refused for that reason -
/// including one it cannot classify (missing, corrupt, another format), which the read
/// itself then refuses on its own terms. `app::load_game_from` asks this first.
std::string save_game_refusal_reason(const std::string& path);
