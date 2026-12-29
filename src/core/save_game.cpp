#include "save_game.hpp"

#include "world/binary_io.hpp"
#include "world/continents.hpp"
#include "world/planetology.hpp"
#include "world/settlement.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <array>
#include <fstream>
#include <utility>
#include <vector>

namespace {

using namespace bio;

// Enum ceilings for the envelope's own types -- same rule as world_save.cpp:
// an unchecked byte cast into an enum is the failure the version guard exists
// to prevent, one field down.
constexpr auto max_abundance   = abundance_level::standard;
constexpr auto max_lean        = lean::high;
constexpr auto max_archetype   = body_archetype::ferrotroph_world;
constexpr auto max_chain_stage = chain_stage::count;
constexpr auto max_life_stage  = life_stage::civilised;
constexpr auto max_rung        = ladder_rung::surplus; // save_game_version 19 (BL-1074)
constexpr auto max_region_cls  = region_class::port;
constexpr auto max_region_dom  = region_domain::open_ocean;
constexpr auto max_temp        = temperature_class::frozen;
constexpr auto max_atmos       = atmosphere_class::thick;
constexpr auto max_hydro       = hydrological_state::liquid;
constexpr auto max_geo         = geological_activity::high;
constexpr auto max_bias        = composition_bias::metallic;
constexpr auto max_resource    = static_cast<resource_type>(resource_count - 1);
constexpr auto max_canvas      = canvas_level::planetary;
// `overlay_mode::count` is a sentinel, not a lens -- the last real value is the
// one before it. Accepting `count` would hand the canvas a lens it cannot draw.
//
// DERIVED, NOT HAND-KEPT, and the bug that forced the change is worth recording:
// this read `overlay_mode::supply_routes` (since retired, BL-1831) while TWO lenses had since been appended
// after it (throughput, then company). A save written with either of them active
// wrote a byte the loader's range check rejected -- and `r_enum` failing fails the
// whole envelope, so the campaign simply would not reopen. Silent, total, and
// reachable by nothing more than picking a lens before saving.
//
// The lens roster is expected to keep growing, so the constant now follows it.
// Every sibling above is a genuine domain bound; this one was only ever "the last
// lens", which is a fact the enum already knows.
constexpr auto max_overlay     = static_cast<overlay_mode>(
                                     static_cast<int>(overlay_mode::count) - 1);

// ---------------------------------------------------------------------------
// world_params / preferences
// ---------------------------------------------------------------------------

void w_prefs(std::ostream& o, const world_preferences& p)
{
    w_enum(o, p.star);
    w_enum(o, p.world_size);
    w_enum(o, p.interior);
    w_enum(o, p.metal);
    w_enum(o, p.ocean);
    w_enum(o, p.oxygen_story);
    w_enum(o, p.coal_basins);
    w_enum(o, p.drawdown);
    w_enum(o, p.history_turbulence); // save_game_version 12 (BL-839) -- keep r_prefs in step.
    for (const uint32_t r : p.roll)
        w_u32(o, r);
}

bool r_prefs(std::istream& i, world_preferences& p)
{
    if (!(r_enum(i, p.star, max_lean) && r_enum(i, p.world_size, max_lean)
          && r_enum(i, p.interior, max_lean) && r_enum(i, p.metal, max_lean)
          && r_enum(i, p.ocean, max_lean) && r_enum(i, p.oxygen_story, max_lean)
          && r_enum(i, p.coal_basins, max_lean) && r_enum(i, p.drawdown, max_lean)
          && r_enum(i, p.history_turbulence, max_lean))) // save_game_version 12 (BL-839)
        return false;
    for (uint32_t& r : p.roll)
        if (!r_u32(i, r))
            return false;
    return true;
}

// save_game_version 20 (BL-1047): the superseded two-span arc's year field is
// gone from the record (the arc is retired), and the descriptor gains the
// fields that decide WHICH history generation plays -- `era_seed`, the span
// switches and the span years -- so the envelope's params rebuild the world
// they describe. Keep r_world_params in step, field for field.
//
// save_game_version 22 (BL-1083): the four per-span reroll counters
// (`world_params::span_seed`) follow `era_seed` -- same reason, one slot per
// lapse round. A descriptor that dropped them would rebuild the unrerolled
// world under a rerolled record.
void w_world_params(std::ostream& o, const world_params& p)
{
    w_u32(o, p.seed);
    w_u32(o, p.era_seed);
    for (const uint32_t s : p.span_seed)
        w_u32(o, s); // save_game_version 22 (BL-1083)
    w_enum(o, p.abundance);
    w_i64(o, p.epoch_year);
    w_int(o, p.prehistory_years);
    w_i64(o, p.empires_start_year);
    w_i64(o, p.empires_stop_year);
    w_bool(o, p.exploration_sim_enabled);
    w_i64(o, p.exploration_stop_year);
    w_bool(o, p.industrialisation_span_enabled);
    w_i64(o, p.industrialisation_stop_year);
    w_bool(o, p.resume_seeds_corridor_tier);
    w_int(o, p.system_size); // BL-1822: the slot `body_count` held, always 0 before
    w_prefs(o, p.preferences);
}

bool r_world_params(std::istream& i, world_params& p)
{
    if (!(r_u32(i, p.seed) && r_u32(i, p.era_seed)))
        return false;
    for (uint32_t& s : p.span_seed) // save_game_version 22 (BL-1083)
        if (!r_u32(i, s))
            return false;
    return r_enum(i, p.abundance, max_abundance) && r_i64(i, p.epoch_year)
        && r_int(i, p.prehistory_years)
        && r_i64(i, p.empires_start_year) && r_i64(i, p.empires_stop_year)
        && r_bool(i, p.exploration_sim_enabled) && r_i64(i, p.exploration_stop_year)
        && r_bool(i, p.industrialisation_span_enabled)
        && r_i64(i, p.industrialisation_stop_year)
        && r_bool(i, p.resume_seeds_corridor_tier)
        && r_int(i, p.system_size)
        && p.system_size >= 0 && p.system_size <= 2 // BL-1822: the three presets; refused whole otherwise
        && r_prefs(i, p.preferences);
}

void w_planetology_params(std::ostream& o, const planetology_params& p)
{
    w_f32(o, p.star_mass);
    w_f32(o, p.system_age_gyr);
    w_f32(o, p.metallicity);
    w_f32(o, p.home_ocean);
    w_f32(o, p.oxygenation);
    w_f32(o, p.drawdown);
    w_f32(o, p.home_mass);
    w_f32(o, p.radiogenic);
    w_f32(o, p.abiogenesis_ease);
    w_f32(o, p.coal_climate);
}

bool r_planetology_params(std::istream& i, planetology_params& p)
{
    return r_f32(i, p.star_mass) && r_f32(i, p.system_age_gyr) && r_f32(i, p.metallicity)
        && r_f32(i, p.home_ocean) && r_f32(i, p.oxygenation) && r_f32(i, p.drawdown)
        && r_f32(i, p.home_mass) && r_f32(i, p.radiogenic) && r_f32(i, p.abiogenesis_ease)
        && r_f32(i, p.coal_climate);
}

// ---------------------------------------------------------------------------
// planetology_state and its parts
// ---------------------------------------------------------------------------

void w_history_event(std::ostream& o, const history_event& h)
{
    w_i64(o, h.years_before_epoch);
    w_enum(o, h.stage);
    w_str(o, h.event);
    w_str(o, h.consequence);
    w_enum(o, h.rung);
}

bool r_history_event(std::istream& i, history_event& h)
{
    return r_i64(i, h.years_before_epoch) && r_enum(i, h.stage, max_chain_stage)
        && r_str(i, h.event) && r_str(i, h.consequence) && r_enum(i, h.rung, max_rung);
}

void w_checkpoint(std::ostream& o, const checkpoint_record& c)
{
    w_enum(o, c.stage_id);
    w_str(o, c.branch_taken);
    w_u32(o, c.seed_used);
    w_bool(o, c.viability_result);
}

bool r_checkpoint(std::istream& i, checkpoint_record& c)
{
    return r_enum(i, c.stage_id, max_chain_stage) && r_str(i, c.branch_taken)
        && r_u32(i, c.seed_used) && r_bool(i, c.viability_result);
}

void w_endemic(std::ostream& o, const endemic_good& e)
{
    w_enum(o, e.good);
    w_f32(o, e.lat_lo);
    w_f32(o, e.lat_hi);
    w_f32(o, e.sector_centre);
    w_f32(o, e.sector_width);
    w_f32(o, e.richness);
}

bool r_endemic(std::istream& i, endemic_good& e)
{
    return r_enum(i, e.good, max_resource) && r_f32(i, e.lat_lo) && r_f32(i, e.lat_hi)
        && r_f32(i, e.sector_centre) && r_f32(i, e.sector_width) && r_f32(i, e.richness);
}

void w_body_profile(std::ostream& o, const body_profile& p)
{
    w_enum(o, p.temperature);
    w_enum(o, p.atmosphere);
    w_enum(o, p.hydrology);
    w_enum(o, p.geology);
    w_f32(o, p.water_fraction);
    w_enum(o, p.bias);
}

bool r_body_profile(std::istream& i, body_profile& p)
{
    return r_enum(i, p.temperature, max_temp) && r_enum(i, p.atmosphere, max_atmos)
        && r_enum(i, p.hydrology, max_hydro) && r_enum(i, p.geology, max_geo)
        && r_f32(i, p.water_fraction) && r_enum(i, p.bias, max_bias);
}

void w_planetology_state(std::ostream& o, const planetology_state& s)
{
    w_enum(o, s.archetype);
    w_enum(o, s.died_at);
    w_enum(o, s.stage);
    w_enum(o, s.peak);
    w_f32(o, s.v_esc_kms);
    w_f32(o, s.instellation);
    w_f32(o, s.shore);
    w_f32(o, s.theta);
    w_f32(o, s.surface_pressure_bar);
    w_f32(o, s.surface_temp_k);
    w_f32(o, s.o2_fraction);
    w_f32(o, s.eclipse_ratio_mean);
    w_f32(o, s.eclipse_ratio_perigee);
    w_f32(o, s.ferruginous_gyr);
    w_f32(o, s.marine_anoxia_gyr);
    w_f32(o, s.land_burial_gyr);
    w_f32(o, s.arable_share);
    w_f32(o, s.drawdown);
    w_f32(o, s.cold_traps);
    w_bool(o, s.mobile_lid);
    w_bool(o, s.core_exposed);
    w_floats(o, s.thermal_series); // save_game_version 16 (BL-961) -- keep r_planetology_state in step.
    w_body_profile(o, s.profile);
    w_f32_array(o, s.endowment);
    w_vec(o, s.endemics, w_endemic);
    w_vec(o, s.history, w_history_event);
    w_vec(o, s.checkpoints, w_checkpoint);
}

bool r_planetology_state(std::istream& i, planetology_state& s)
{
    return r_enum(i, s.archetype, max_archetype) && r_enum(i, s.died_at, max_chain_stage)
        && r_enum(i, s.stage, max_life_stage) && r_enum(i, s.peak, max_life_stage)
        && r_f32(i, s.v_esc_kms) && r_f32(i, s.instellation) && r_f32(i, s.shore)
        && r_f32(i, s.theta) && r_f32(i, s.surface_pressure_bar) && r_f32(i, s.surface_temp_k)
        && r_f32(i, s.o2_fraction) && r_f32(i, s.eclipse_ratio_mean)
        && r_f32(i, s.eclipse_ratio_perigee) && r_f32(i, s.ferruginous_gyr)
        && r_f32(i, s.marine_anoxia_gyr) && r_f32(i, s.land_burial_gyr)
        && r_f32(i, s.arable_share) && r_f32(i, s.drawdown) && r_f32(i, s.cold_traps)
        && r_bool(i, s.mobile_lid) && r_bool(i, s.core_exposed)
        && r_floats(i, s.thermal_series) // save_game_version 16 (BL-961)
        && r_body_profile(i, s.profile)
        && r_f32_array(i, s.endowment) && r_vec(i, s.endemics, r_endemic)
        && r_vec(i, s.history, r_history_event) && r_vec(i, s.checkpoints, r_checkpoint);
}

// ---------------------------------------------------------------------------
// continent_state -- four per-tile rasters, the Continent lens's whole input
// ---------------------------------------------------------------------------

void w_plate(std::ostream& o, const tectonic_plate& p)
{
    w_f32(o, p.seed_col);
    w_f32(o, p.seed_row);
    w_f32(o, p.drift_col);
    w_f32(o, p.drift_row);
    w_bool(o, p.oceanic);
}

bool r_plate(std::istream& i, tectonic_plate& p)
{
    return r_f32(i, p.seed_col) && r_f32(i, p.seed_row) && r_f32(i, p.drift_col)
        && r_f32(i, p.drift_row) && r_bool(i, p.oceanic);
}

void w_continents(std::ostream& o, const continent_state& c)
{
    w_vec(o, c.plates, w_plate);
    w_ints(o, c.plate_id);
    w_floats(o, c.height_bias);
    w_bytes(o, c.convergent);
    w_bytes(o, c.divergent); // save_game_version 2 -- keep r_continents in step.
    // c.history is deliberately empty in a report -- those lines were merged
    // into planetology_state::history at generation, and the struct comment
    // says so. Written anyway, because "empty by convention" and "empty because
    // the format drops it" should not be indistinguishable on the far side.
    w_vec(o, c.history, w_history_event);
}

bool r_continents(std::istream& i, continent_state& c)
{
    return r_vec(i, c.plates, r_plate) && r_ints(i, c.plate_id) && r_floats(i, c.height_bias)
        && r_bytes(i, c.convergent) && r_bytes(i, c.divergent)
        && r_vec(i, c.history, r_history_event);
}

// ---------------------------------------------------------------------------
// settlement_state
// ---------------------------------------------------------------------------

void w_region(std::ostream& o, const region& r)
{
    w_int(o, r.anchor);
    w_int(o, r.col);
    w_int(o, r.row);
    // save_game_version 10 (BL-835, the army pool) -- keep r_region in step.
    //
    // FIXED WIDTH IS WHAT KEEPS THIS SIMPLE. `region::culture` became a
    // distribution, and a length-prefixed list would have made the seam a
    // variable field count in the middle of the record. Three ids, three
    // weights and the tail are seven fixed fields written IN PLACE OF the one
    // int that used to sit here — the layout moved, so the version moved with
    // it and the strict-equality check refuses a v8 stream.
    for (int k = 0; k < culture_share_slots; ++k) w_int(o, static_cast<int>(r.culture.id[k]));
    for (int k = 0; k < culture_share_slots; ++k) w_int(o, static_cast<int>(r.culture.weight_q[k]));
    w_int(o, static_cast<int>(r.culture.other_q));
    w_int(o, r.founding_culture);
    w_bool(o, r.creed_conquered);
    w_str(o, r.name);
    w_int(o, r.settle_score_q);
    w_int(o, r.farm_q);
    w_int(o, r.ore_q);
    w_int(o, r.energy_q);
    w_int(o, r.port_q);
    w_enum(o, r.dominant);
    w_i64(o, r.founded_year);
    w_i64(o, r.industrial_year);
    w_bool(o, r.industrialised);
    w_int(o, r.industrial_lag_years); // save_game_version 6 (BL-748) -- keep r_region in step.
    w_int(o, r.nation);
    w_int(o, r.contest_q);
    w_i64(o, r.population);
    w_i64(o, r.last_demography_year);
    w_i64(o, r.manpower_stock);
    // save_game_version 10 (BL-835, the army pool) -- keep r_region in step.
    // APPENDED IN PLACE, next to the pool it is raised from, because that is
    // where a reader looking for "how many soldiers" will look. Nothing before
    // it moved; the strict-equality version check is what refuses a v9 stream,
    // and there is deliberately no v9 read path -- an army_stock defaulted to
    // zero on load would be a world whose every region is undefended, which is
    // the exact pathology this field exists to remove.
    w_i64(o, r.army_stock);
    w_u32(o, r.works_built);
    w_int(o, r.work_capacity_mod);
    w_int(o, r.work_manpower_mod);
    w_int(o, r.work_reach_mod);
    w_int(o, r.work_defence_mod);
    w_int(o, r.work_industrial_mod);
    // save_game_version 5 (BL-766, the urban record) -- keep r_region in step.
    w_int(o, r.centres);
    w_int(o, r.centres_razed);
    w_i64(o, r.urban_population);
    // save_game_version 7 (BL-777, the region domain) -- keep r_region in step.
    // ONE BYTE, APPENDED. See save_game.hpp's layout-7 note: nothing before it
    // moved, and the strict-equality version check is still what refuses a v6
    // stream rather than any attempt to read one.
    w_enum(o, r.domain);
}

bool r_region(std::istream& i, region& r)
{
    // save_game_version 9 (BL-826) -- keep w_region in step. Read into ints and
    // narrow deliberately: the on-disk field is an int and the in-memory one an
    // int16_t, and an unchecked narrowing read is the failure the version guard
    // exists to make impossible rather than merely unlikely.
    if (!(r_int(i, r.anchor) && r_int(i, r.col) && r_int(i, r.row))) return false;
    {
        int v[culture_share_slots * 2 + 1];
        for (int k = 0; k < culture_share_slots * 2 + 1; ++k)
            if (!r_int(i, v[k])) return false;
        for (int k = 0; k < culture_share_slots; ++k)
        {
            if (v[k] < -1 || v[k] > 0x7FFF) return false;
            if (v[culture_share_slots + k] < 0 || v[culture_share_slots + k] > 1000) return false;
            r.culture.id[k]       = static_cast<int16_t>(v[k]);
            r.culture.weight_q[k] = static_cast<int16_t>(v[culture_share_slots + k]);
        }
        const int tail = v[culture_share_slots * 2];
        if (tail < 0 || tail > 1000) return false;
        r.culture.other_q = static_cast<int16_t>(tail);
        if (r.culture.total_q() != 1000) return false; // The invariant, enforced at the seam.
    }
    return r_int(i, r.founding_culture) && r_bool(i, r.creed_conquered) && r_str(i, r.name)
        && r_int(i, r.settle_score_q) && r_int(i, r.farm_q) && r_int(i, r.ore_q)
        && r_int(i, r.energy_q) && r_int(i, r.port_q) && r_enum(i, r.dominant, max_region_cls)
        && r_i64(i, r.founded_year) && r_i64(i, r.industrial_year) && r_bool(i, r.industrialised)
        && r_int(i, r.industrial_lag_years) // save_game_version 6
        && r_int(i, r.nation) && r_int(i, r.contest_q) && r_i64(i, r.population)
        && r_i64(i, r.last_demography_year) && r_i64(i, r.manpower_stock)
        && r_i64(i, r.army_stock) // save_game_version 10 (BL-835)
        && r_u32(i, r.works_built) && r_int(i, r.work_capacity_mod)
        && r_int(i, r.work_manpower_mod) && r_int(i, r.work_reach_mod)
        && r_int(i, r.work_defence_mod) && r_int(i, r.work_industrial_mod)
        // save_game_version 5 (BL-766) -- keep w_region in step.
        && r_int(i, r.centres) && r_int(i, r.centres_razed)
        && r_i64(i, r.urban_population)
        // save_game_version 7 (BL-777) -- keep w_region in step.
        && r_enum(i, r.domain, max_region_dom);
}

void w_settlement(std::ostream& o, const settlement_state& s)
{
    w_vec(o, s.regions, w_region);
    w_vec(o, s.history, w_history_event);
    // save_game_version 19 (BL-1074): the rupture checkpoints and lacunae
    // count that sat here are gone with the pass that wrote them.
    w_i64(o, s.median_industrial_year);
    w_bool(o, s.urban_map_drawn); // save_game_version 5 (BL-766)
    // --- save_game_version 22 (BL-1091, the cradle records) -- keep
    // r_settlement in step. The two pure-output records the Culture round's
    // ticker names each people from: (culture id, name) and (culture id,
    // package), the package as its affinities then its breadth. Appended at
    // the tail in their own block, so a sibling lane's settlement field
    // merges beside rather than through them. ---
    w_vec(o, s.cradle_name, [](std::ostream& out, const std::pair<int, std::string>& v) {
        w_i32(out, v.first);
        w_str(out, v.second);
    });
    w_vec(o, s.cradle_package, [](std::ostream& out, const std::pair<int, domestication_package>& v) {
        w_i32(out, v.first);
        for (int k = 0; k < farm_class_count; ++k)
            w_u16(out, v.second.affinity[static_cast<std::size_t>(k)]);
        w_u8(out, v.second.breadth);
    });
    // --- end BL-1091 ---
}

bool r_settlement(std::istream& i, settlement_state& s)
{
    if (!(r_vec(i, s.regions, r_region) && r_vec(i, s.history, r_history_event)
        && r_i64(i, s.median_industrial_year) // save_game_version 19 (BL-1074)
        && r_bool(i, s.urban_map_drawn))) // save_game_version 5 (BL-766)
        return false;
    // --- save_game_version 22 (BL-1091) -- keep w_settlement in step. A
    // negative culture id cannot have been written; `r_str` refuses a hostile
    // length prefix before allocating. ---
    if (!r_vec(i, s.cradle_name, [](std::istream& in, std::pair<int, std::string>& v) {
            return r_i32(in, v.first) && v.first >= 0 && r_str(in, v.second);
        }))
        return false;
    if (!r_vec(i, s.cradle_package, [](std::istream& in, std::pair<int, domestication_package>& v) {
            if (!(r_i32(in, v.first) && v.first >= 0)) return false;
            for (int k = 0; k < farm_class_count; ++k)
                if (!r_u16(in, v.second.affinity[static_cast<std::size_t>(k)])) return false;
            return r_u8(in, v.second.breadth);
        }))
        return false;
    // --- end BL-1091 ---
    return true;
}

// ---------------------------------------------------------------------------
// generation_report
// ---------------------------------------------------------------------------

/// NR-733: the recorded Era -1 ownership replay. A plain change list plus the
/// three scalars `owner_slice_at` folds against — no version guard of its own,
/// because it arrived with `save_game_version` 3 and the envelope's whole-file
/// check is what refuses an older stream.
///
/// The reader RANGE-CHECKS `region_stride` against the changes it actually read
/// rather than trusting it: the stride is a slice WIDTH, and a corrupt or
/// hand-edited value would size an allocation this file has no other bound on.
/// Everything else is naturally bounded by its own type.
void w_timelapse(std::ostream& o, const era_timelapse& t)
{
    w_i32(o, t.region_stride);
    w_i32(o, t.start_year);
    w_i32(o, t.years);
    w_vec(o, t.changes, [](std::ostream& s, const owner_change& c) {
        w_i32(s, c.year);
        w_u16(s, c.region);
        w_u16(s, c.owner);
    });
    // save_game_version 11 (BL-817, the playback record) -- keep r_timelapse in
    // step. Three flat arrays: the steps, the per-polity samples they index,
    // and the delta-encoded culture mix. `int16_t` fields go out as i32 rather
    // than as a reinterpreted u16, so the wire form needs no signedness
    // assumption and the reader can range-check before it narrows.
    w_vec(o, t.steps, [](std::ostream& s, const timelapse_step& v) {
        w_i32(s, v.year);
        w_i32(s, v.first_sample);
        w_i32(s, v.sample_count);
    });
    w_vec(o, t.samples, [](std::ostream& s, const polity_sample& v) {
        w_i64(s, v.population);
        w_u16(s, v.polity);
        w_u16(s, v.regions);
        w_u8(s, v.cap_military);
        w_u8(s, v.cap_materials);
        w_i64(s, v.industry_points); // save_game_version 21 (BL-1080)
        // --- save_game_version 22 (BL-1095, fleets and ties) -- keep r_timelapse
        // in step: the navy and the capital's port at the sample's tail. The
        // i16 goes out as i32, as the culture change's do.
        w_i64(s, v.navy_stock);
        w_i32(s, v.port_stock_q);
        // --- end BL-1095 ---
    });
    w_vec(o, t.culture_changes, [](std::ostream& s, const culture_change& v) {
        w_i32(s, v.year);
        w_u16(s, v.region);
        for (int k = 0; k < timelapse_culture_slots; ++k) w_i32(s, v.id[k]);
        for (int k = 0; k < timelapse_culture_slots; ++k) w_i32(s, v.weight_q[k]);
        w_i32(s, v.other_q);
    });
    // save_game_version 13 (BL-916, the event layer) -- keep r_timelapse in
    // step. One flat array appended after the culture list; the kind goes out
    // as its wire byte and is range-checked against `lapse_event_kind::count`
    // on the way back in.
    w_vec(o, t.events, [](std::ostream& s, const lapse_event& v) {
        w_i32(s, v.year);
        w_u8(s, v.kind);
        w_u16(s, v.region);
        w_u16(s, v.polity);
        w_u16(s, v.other);
    });
    // save_game_version 22 (BL-1106, the name table) -- keep r_timelapse in
    // step. Two string lists in index order and one i32 per polity id.
    w_vec(o, t.civilisation_name, [](std::ostream& s, const std::string& v) { w_str(s, v); });
    w_vec(o, t.creed_name,        [](std::ostream& s, const std::string& v) { w_str(s, v); });
    w_vec(o, t.polity_creed,      [](std::ostream& s, int32_t v) { w_i32(s, v); });
    // save_game_version 22 (BL-1088, the realm name table) -- keep r_timelapse
    // in step. One string per polity id, AFTER the BL-1106 tables above.
    w_vec(o, t.polity_name, [](std::ostream& s, const std::string& v) { w_str(s, v); });
}

bool r_timelapse(std::istream& i, era_timelapse& t)
{
    if (!(r_i32(i, t.region_stride) && r_i32(i, t.start_year) && r_i32(i, t.years)))
        return false;
    if (!r_vec(i, t.changes, [](std::istream& s, owner_change& c) {
            return r_i32(s, c.year) && r_u16(s, c.region) && r_u16(s, c.owner);
        }))
        return false;
    // A negative stride, or one that no change could index into, is corrupt
    // rather than odd — the writer above cannot have produced either.
    if (t.region_stride < 0 || t.years < 0)
        return false;
    for (const owner_change& c : t.changes)
        if (c.region >= static_cast<uint16_t>(t.region_stride) && t.region_stride > 0)
            return false;

    // save_game_version 11 (BL-817) -- keep w_timelapse in step.
    if (!r_vec(i, t.steps, [](std::istream& s, timelapse_step& v) {
            return r_i32(s, v.year) && r_i32(s, v.first_sample) && r_i32(s, v.sample_count);
        }))
        return false;
    if (!r_vec(i, t.samples, [](std::istream& s, polity_sample& v) {
            uint8_t cm = 0, cx = 0;
            if (!(r_i64(s, v.population) && r_u16(s, v.polity) && r_u16(s, v.regions)
                  && r_u8(s, cm) && r_u8(s, cx)
                  && r_i64(s, v.industry_points))) // save_game_version 21 (BL-1080)
                return false;
            // A stock is never negative (history_sim.cpp saturates the sum at
            // INT64_MAX and credits nothing below zero): a negative is corrupt.
            if (v.industry_points < 0) return false;
            v.cap_military  = cm;
            v.cap_materials = cx;
            // --- save_game_version 22 (BL-1095, fleets and ties) -- keep
            // w_timelapse in step. WIDE ON THE WIRE, NARROW IN THE STRUCT: the
            // port is range-checked on the i32 that was written before it
            // narrows to the i16 field; a negative navy cannot have been
            // written (history_sim.cpp clamps the stock at 0).
            int32_t port = 0;
            if (!(r_i64(s, v.navy_stock) && r_i32(s, port))) return false;
            if (v.navy_stock < 0 || port < 0 || port > 1000) return false;
            v.port_stock_q = static_cast<int16_t>(port);
            // --- end BL-1095 ---
            return true;
        }))
        return false;
    if (!r_vec(i, t.culture_changes, [](std::istream& s, culture_change& v) {
            if (!(r_i32(s, v.year) && r_u16(s, v.region))) return false;
            // WIDE ON THE WIRE, NARROW IN THE STRUCT -- so the range check runs
            // on the value that was written rather than on a value already
            // wrapped by the cast. A culture index is int16_t and a per-mille
            // weight is 0..1000; anything else is corrupt, not merely odd.
            int32_t tmp = 0;
            for (int k = 0; k < timelapse_culture_slots; ++k)
            {
                if (!r_i32(s, tmp) || tmp < -1 || tmp > 32767) return false;
                v.id[k] = static_cast<int16_t>(tmp);
            }
            for (int k = 0; k < timelapse_culture_slots; ++k)
            {
                if (!r_i32(s, tmp) || tmp < 0 || tmp > 1000) return false;
                v.weight_q[k] = static_cast<int16_t>(tmp);
            }
            if (!r_i32(s, tmp) || tmp < 0 || tmp > 1000) return false;
            v.other_q = static_cast<int16_t>(tmp);
            return true;
        }))
        return false;

    // The step index is the one field a corrupt stream could use to walk off
    // the sample array, so it is checked against what was actually read rather
    // than trusted -- the same argument `region_stride` gets above.
    for (const timelapse_step& st : t.steps)
    {
        if (st.first_sample < 0 || st.sample_count < 0) return false;
        if (static_cast<int64_t>(st.first_sample) + st.sample_count
            > static_cast<int64_t>(t.samples.size()))
            return false;
    }
    for (const culture_change& c : t.culture_changes)
        if (c.region >= static_cast<uint16_t>(t.region_stride) && t.region_stride > 0)
            return false;

    // save_game_version 13 (BL-916) -- keep w_timelapse in step. A kind past
    // the enum is corrupt, not a future kind: the enum is append-only, so a
    // newer writer would have bumped the version and been refused whole.
    if (!r_vec(i, t.events, [](std::istream& s, lapse_event& v) {
            uint8_t kind = 0;
            if (!(r_i32(s, v.year) && r_u8(s, kind) && r_u16(s, v.region)
                  && r_u16(s, v.polity) && r_u16(s, v.other)))
                return false;
            if (kind >= static_cast<uint8_t>(lapse_event_kind::count)) return false;
            v.kind = kind;
            return true;
        }))
        return false;
    for (const lapse_event& e : t.events)
        if (e.region != lapse_event_none && t.region_stride > 0
         && e.region >= static_cast<uint16_t>(t.region_stride))
            return false;

    // save_game_version 22 (BL-1106) -- keep w_timelapse in step. `r_str`
    // refuses a hostile length prefix before allocating; a creed index under
    // -1 cannot have been written. An index PAST the creed list is not
    // refused here: the read side prints a placeholder for it, and refusing a
    // whole save over a name the ticker cannot resolve would be the wrong
    // trade.
    if (!r_vec(i, t.civilisation_name, [](std::istream& s, std::string& v) { return r_str(s, v); }))
        return false;
    if (!r_vec(i, t.creed_name, [](std::istream& s, std::string& v) { return r_str(s, v); }))
        return false;
    if (!r_vec(i, t.polity_creed, [](std::istream& s, int32_t& v) {
            return r_i32(s, v) && v >= -1;
        }))
        return false;
    // save_game_version 22 (BL-1088) -- keep w_timelapse in step: the realm
    // name table comes AFTER the three BL-1106 tables above.
    if (!r_vec(i, t.polity_name, [](std::istream& s, std::string& v) { return r_str(s, v); }))
        return false;
    return true;
}

void w_body_entry(std::ostream& o, const generation_report::body_entry& b)
{
    w_str(o, b.name);
    w_id(o, b.id);
    w_bool(o, b.is_homeworld);
    w_planetology_state(o, b.state);
    w_planetology_state(o, b.undrawn);
    w_continents(o, b.continents);
    w_settlement(o, b.settlement);
    w_bool(o, b.tiles.valid);
    w_u32(o, b.tiles.seed);
    w_f32(o, b.tiles.deposit_scalar);
    w_int(o, b.tiles.gw);
    w_int(o, b.tiles.gh);
    w_bool(o, b.tiles.used_convergent);
    w_timelapse(o, b.prehistory_timelapse); // save_game_version 3 (NR-733)
    w_timelapse(o, b.exploration_timelapse); // save_game_version 14 (BL-946)
    w_timelapse(o, b.industrialisation_timelapse); // save_game_version 18 (BL-1068)
    // save_game_version 22 (BL-1104, the Culture round's own record) -- keep
    // r_body_entry in step. The fourth time-lapse, BEFORE BL-1089's arrays.
    w_timelapse(o, b.migration_timelapse);
    // save_game_version 22 (BL-1089, the polity fold's record) -- keep
    // r_body_entry in step. Five flat arrays after the four time-lapses; the
    // reader checks the flattened absorbed ranges against what it read.
    w_vec(o, b.nation_ids,            [](std::ostream& s, const entity_id& v) { w_id(s, v); });
    w_vec(o, b.nation_polity,         [](std::ostream& s, const int32_t& v)   { w_i32(s, v); });
    w_vec(o, b.nation_absorbed_first, [](std::ostream& s, const int32_t& v)   { w_i32(s, v); });
    w_vec(o, b.nation_absorbed_count, [](std::ostream& s, const int32_t& v)   { w_i32(s, v); });
    w_vec(o, b.nation_absorbed,       [](std::ostream& s, const int32_t& v)   { w_i32(s, v); });
}

bool r_body_entry(std::istream& i, generation_report::body_entry& b)
{
    if (!(r_str(i, b.name) && r_id(i, b.id) && r_bool(i, b.is_homeworld)
        && r_planetology_state(i, b.state) && r_planetology_state(i, b.undrawn)
        && r_continents(i, b.continents) && r_settlement(i, b.settlement)
        && r_bool(i, b.tiles.valid) && r_u32(i, b.tiles.seed)
        && r_f32(i, b.tiles.deposit_scalar) && r_int(i, b.tiles.gw) && r_int(i, b.tiles.gh)
        && r_bool(i, b.tiles.used_convergent)
        && r_timelapse(i, b.prehistory_timelapse) // save_game_version 3 (NR-733)
        && r_timelapse(i, b.exploration_timelapse) // save_game_version 14 (BL-946)
        && r_timelapse(i, b.industrialisation_timelapse) // save_game_version 18 (BL-1068)
        && r_timelapse(i, b.migration_timelapse))) // save_game_version 22 (BL-1104) -- keep w_body_entry in step: the fourth time-lapse, before BL-1089's arrays
        return false;
    // save_game_version 22 (BL-1089) -- keep w_body_entry in step. The four
    // per-nation arrays must agree in length, and every absorbed range must
    // lie inside the flat list: a stream that says otherwise is corrupt, not
    // odd, since the writer builds them from one record.
    if (!(r_vec(i, b.nation_ids,            [](std::istream& s, entity_id& v) { return r_id(s, v); })
       && r_vec(i, b.nation_polity,         [](std::istream& s, int32_t& v)   { return r_i32(s, v); })
       && r_vec(i, b.nation_absorbed_first, [](std::istream& s, int32_t& v)   { return r_i32(s, v); })
       && r_vec(i, b.nation_absorbed_count, [](std::istream& s, int32_t& v)   { return r_i32(s, v); })
       && r_vec(i, b.nation_absorbed,       [](std::istream& s, int32_t& v)   { return r_i32(s, v); })))
        return false;
    const std::size_t n = b.nation_ids.size();
    if (b.nation_polity.size() != n || b.nation_absorbed_first.size() != n
     || b.nation_absorbed_count.size() != n)
        return false;
    for (std::size_t k = 0; k < n; ++k)
    {
        const int64_t first = b.nation_absorbed_first[k], count = b.nation_absorbed_count[k];
        if (first < 0 || count < 0 || first + count > static_cast<int64_t>(b.nation_absorbed.size()))
            return false;
    }
    // BL-1286: the pattern tags are DERIVED from what was just read, never
    // written -- re-derived here so a loaded report carries what generation's did.
    fill_history_pattern_tags(b);
    return true;
}

void w_report(std::ostream& o, const generation_report& g)
{
    w_prefs(o, g.preferences);
    w_planetology_params(o, g.params);
    w_f32(o, g.home_orbit_au);
    w_u32(o, g.attempts);
    w_vec(o, g.bodies, w_body_entry);
    w_vec(o, g.stage_lines, [](std::ostream& s, const std::string& v) { w_str(s, v); });
    w_i64(o, g.prehistory_years);
    w_i64(o, g.prehistory_battles);
    w_i64(o, g.prehistory_conquests);
    w_i64(o, g.prehistory_foundings);
    // save_game_version 8 (BL-768, the ancient road record) -- keep r_report in step.
    w_i64(o, g.prehistory_corridors);
    w_i64(o, g.prehistory_junctions);
    w_i64(o, g.markets_from_trade);
    // save_game_version 14 (BL-946, the Exploration span's own counters) -- keep r_report in step.
    w_i64(o, g.exploration_years);
    w_i64(o, g.exploration_battles);
    w_i64(o, g.exploration_conquests);
    w_i64(o, g.exploration_foundings);
    // save_game_version 15 (BL-969, the handoff validators' verdict) -- keep r_report in step.
    w_bool(o, g.handoff_invalid);
    w_str(o, g.handoff_violation);
    // save_game_version 18 (BL-1068, the Industrialisation span's own counters) -- keep r_report in step.
    w_i64(o, g.industrialisation_years);
    w_i64(o, g.industrialisation_battles);
    w_i64(o, g.industrialisation_conquests);
    w_i64(o, g.industrialisation_foundings);
}

bool r_report(std::istream& i, generation_report& g)
{
    return r_prefs(i, g.preferences) && r_planetology_params(i, g.params)
        && r_f32(i, g.home_orbit_au) && r_u32(i, g.attempts)
        && r_vec(i, g.bodies, r_body_entry)
        && r_vec(i, g.stage_lines, [](std::istream& s, std::string& v) { return r_str(s, v); })
        && r_i64(i, g.prehistory_years) && r_i64(i, g.prehistory_battles)
        && r_i64(i, g.prehistory_conquests) && r_i64(i, g.prehistory_foundings)
        // save_game_version 8 (BL-768) -- keep w_report in step.
        && r_i64(i, g.prehistory_corridors) && r_i64(i, g.prehistory_junctions)
        && r_i64(i, g.markets_from_trade)
        // save_game_version 14 (BL-946) -- keep w_report in step.
        && r_i64(i, g.exploration_years) && r_i64(i, g.exploration_battles)
        && r_i64(i, g.exploration_conquests) && r_i64(i, g.exploration_foundings)
        // save_game_version 15 (BL-969) -- keep w_report in step.
        && r_bool(i, g.handoff_invalid) && r_str(i, g.handoff_violation)
        // save_game_version 18 (BL-1068) -- keep w_report in step.
        && r_i64(i, g.industrialisation_years) && r_i64(i, g.industrialisation_battles)
        && r_i64(i, g.industrialisation_conquests) && r_i64(i, g.industrialisation_foundings);
}

// ---------------------------------------------------------------------------
// App histories
// ---------------------------------------------------------------------------

void w_market_history(std::ostream& o, const ui::market_plot_history& m)
{
    // Ascending market id, for the reason `w_store` sorts: an unordered_map's
    // iteration order is not trusted anywhere else in this project either.
    std::vector<entity_id> ids;
    ids.reserve(m.size());
    for (const auto& kv : m)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    w_count(o, ids.size());
    for (const entity_id id : ids)
    {
        w_id(o, id);
        // BL-1422: one series per resource at the STREAM's width (49 for an envelope
        // before v24, set by the caller's bio::scoped_array_width).
        const auto& series = m.at(id);
        const std::size_t width = stream_array_width<resource_count>();
        for (std::size_t r = 0; r < width; ++r)
        {
            w_floats(o, series[r].price);
            w_floats(o, series[r].supply);
            w_floats(o, series[r].demand);
        }
    }
}

bool r_market_history(std::istream& i, ui::market_plot_history& m)
{
    uint32_t n = 0;
    if (!r_count(i, n))
        return false;
    m.clear();
    m.reserve(n);
    for (uint32_t k = 0; k < n; ++k)
    {
        entity_id id = null_entity;
        if (!r_id(i, id))
            return false;
        std::array<ui::resource_plot_series, resource_count> series;
        // BL-1422: an envelope before v24 carries 49 series a market (the stream width
        // r_envelope sets); the rest stay empty.
        const std::size_t width = stream_array_width<resource_count>();
        for (std::size_t r = 0; r < width; ++r)
        {
            ui::resource_plot_series& s = series[r];
            if (!(r_floats(i, s.price) && r_floats(i, s.supply) && r_floats(i, s.demand)))
                return false;
        }
        m.emplace(id, std::move(series));
    }
    return true;
}

void w_rank_snapshot(std::ostream& o, const std::unordered_map<entity_id, int>& snap)
{
    std::vector<entity_id> ids;
    ids.reserve(snap.size());
    for (const auto& kv : snap)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    w_count(o, ids.size());
    for (const entity_id id : ids)
    {
        w_id(o, id);
        w_int(o, snap.at(id));
    }
}

bool r_rank_snapshot(std::istream& i, std::unordered_map<entity_id, int>& snap)
{
    uint32_t n = 0;
    if (!r_count(i, n))
        return false;
    snap.clear();
    snap.reserve(n);
    for (uint32_t k = 0; k < n; ++k)
    {
        entity_id id = null_entity;
        int       v  = 0;
        if (!r_id(i, id) || !r_int(i, v))
            return false;
        snap.emplace(id, v);
    }
    return true;
}

// ---------------------------------------------------------------------------
// The last economy report (part 5; save_game_version 27)
// ---------------------------------------------------------------------------
// Only the read slice save_game.hpp names. Every float is written as it stands;
// every enum byte is range-checked on the way back, the same rule as above.

constexpr auto max_building_type = static_cast<building_type>(building_type_count - 1);

// HOSTILE-INPUT GUARDS for this tail (cold review of d4d7653b). The shared r_vec
// trusts any count up to bio::max_count (2^26) and resizes before reading, so a
// crafted v27 count could ask for ~32 GB and throw bad_alloc out of the load
// instead of refusing it. Every vector here is read through r_vec_capped, which
// refuses a count whose MINIMUM on-disk size exceeds the bytes left in the
// stream (or a caller cap) BEFORE allocating. Floats must be finite. A breach is
// a refused load; the reader fills a scratch envelope, so nothing is mutated.

/// Bytes left in @p i from the current position; 0 if the stream cannot seek.
std::uint64_t bytes_remaining(std::istream& i)
{
    const auto here = i.tellg();
    if (here < 0)
        return 0;
    i.seekg(0, std::ios::end);
    const auto end = i.tellg();
    i.seekg(here);
    return (end < here || !i) ? 0 : static_cast<std::uint64_t>(end - here);
}

bool r_f32f(std::istream& i, float& v)
{
    return r_f32(i, v) && std::isfinite(v);
}

template <std::size_t N>
bool r_f32f_array(std::istream& i, std::array<float, N>& a)
{
    if (!r_f32_array(i, a))
        return false;
    for (const float v : a)
        if (!std::isfinite(v))
            return false;
    return true;
}

/// r_vec with the count checked against what the stream can still hold: each
/// element is at least @p min_bytes on disk, and at most @p cap of them.
template <class T, class F>
bool r_vec_capped(std::istream& i, std::vector<T>& v, F read_one, std::uint64_t min_bytes,
                  std::uint64_t cap = bio::max_count)
{
    uint32_t n = 0;
    if (!r_count(i, n) || n > cap || static_cast<std::uint64_t>(n) * min_bytes > bytes_remaining(i))
        return false;
    v.clear();
    v.resize(n);
    for (uint32_t k = 0; k < n; ++k)
        if (!read_one(i, v[k]))
            return false;
    return true;
}

// Minimum on-disk record sizes (bytes), from the writers below.
/// Its two per-resource arrays are as wide as the stream being read, so an older, narrower
/// envelope's rows are not over-measured.
std::uint64_t min_building_report()
{
    return 3 * 4 + 2 + 2 + 3 + 2 * 4 + 1 + 1 + 4 + 2 * 4 * bio::stream_array_width<resource_count>();
}
constexpr std::uint64_t k_min_lp_nation_row   = 4 + 3 * 4 + 5 * 4 * lp_network_count + 1 + 4;
constexpr std::uint64_t k_min_lp_source_row   = 3 * 4 + 1 + 4 + 1;
constexpr std::uint64_t k_min_lp_building_row = 3 * 4 + 1 + 4 * 4;
constexpr std::uint64_t k_min_lp_supply_row   = 3 * 4 + 3 * 4 + 4 + 3 * 4;
constexpr std::uint64_t k_min_corp_standing   = 4 + 1 + 4 + 4 + 4 + 1;
constexpr std::uint64_t k_min_id              = 4;
constexpr auto max_lp_class      = static_cast<lp_class>(lp_class_count - 1);
constexpr auto max_lp_network    = static_cast<lp_network>(lp_network_count - 1);

template <std::size_t N>
void w_int_array(std::ostream& o, const std::array<int, N>& a)
{
    for (const int v : a)
        w_int(o, v);
}

template <std::size_t N>
bool r_int_array(std::istream& i, std::array<int, N>& a)
{
    for (int& v : a)
        if (!r_int(i, v))
            return false;
    return true;
}

void w_building_report(std::ostream& o, const building_report& b, bool has_method)
{
    w_id(o, b.building);
    w_id(o, b.corp);
    w_id(o, b.body);
    w_enum(o, b.type);
    w_enum(o, b.target_resource);
    w_u16(o, b.recipe);
    w_bool(o, b.active);
    w_bool(o, b.idle);
    w_bool(o, b.exhausted);
    w_f32(o, b.output_quantity);
    w_f32(o, b.effective_workforce);
    w_bool(o, b.has_limiting);
    w_enum(o, b.limiting_input);
    w_f32(o, b.run);
    w_f32_array(o, b.wanted);     // BL-1543: quote_site nets the running plant's row
    w_f32_array(o, b.suppressed);
    if (!has_method)
        return;                   // the verification writer's old layouts
    w_f32(o, b.method_fill);      // BL-1867 (v36): an extraction site's method inputs, read by its card
    w_f32(o, b.method_scalar);
    w_f32(o, b.method_units);
}

bool r_building_report(std::istream& i, building_report& b, bool has_method)
{
    if (!(r_id(i, b.building) && r_id(i, b.corp) && r_id(i, b.body)
        && r_enum(i, b.type, max_building_type) && r_enum(i, b.target_resource, max_resource)
        && r_u16(i, b.recipe) && r_bool(i, b.active) && r_bool(i, b.idle)
        && r_bool(i, b.exhausted) && r_f32f(i, b.output_quantity)
        && r_f32f(i, b.effective_workforce) && r_bool(i, b.has_limiting)
        && r_enum(i, b.limiting_input, max_resource) && r_f32f(i, b.run)
        && r_f32f_array(i, b.wanted) && r_f32f_array(i, b.suppressed)))
        return false;
    // Before v36 no site ran a method: the defaults are the truth.
    return !has_method
        || (r_f32f(i, b.method_fill) && r_f32f(i, b.method_scalar) && r_f32f(i, b.method_units));
}

void w_corp_budget(std::ostream& o, const corp_budget& b)
{
    w_f32(o, b.income);
    w_f32(o, b.expenditure);
    w_f32(o, b.maintenance);
    w_f32(o, b.wages);
    w_f32(o, b.interest);
    w_f32(o, b.levies);
    w_f32(o, b.upkeep);
    w_int(o, b.force_units);
    w_int(o, b.force_unsupplied);
    w_f32(o, b.subsidies);
    w_f32(o, b.taxes);
}

bool r_corp_budget(std::istream& i, corp_budget& b)
{
    return r_f32f(i, b.income) && r_f32f(i, b.expenditure) && r_f32f(i, b.maintenance)
        && r_f32f(i, b.wages) && r_f32f(i, b.interest) && r_f32f(i, b.levies)
        && r_f32f(i, b.upkeep) && r_int(i, b.force_units) && r_int(i, b.force_unsupplied)
        && r_f32f(i, b.subsidies) && r_f32f(i, b.taxes);
}

void w_id_pair(std::ostream& o, const std::pair<entity_id, entity_id>& k)
{
    w_id(o, k.first);
    w_id(o, k.second);
}

bool r_id_pair(std::istream& i, std::pair<entity_id, entity_id>& k)
{
    return r_id(i, k.first) && r_id(i, k.second);
}

void w_f32v(std::ostream& o, const float& v) { w_f32(o, v); }
bool r_f32v(std::istream& i, float& v) { return r_f32f(i, v); }
void w_idv(std::ostream& o, const entity_id& v) { w_id(o, v); }
bool r_idv(std::istream& i, entity_id& v) { return r_id(i, v); }

void w_lp_nation_row(std::ostream& o, const lp_nation_row& r)
{
    w_id(o, r.nation);
    w_f32(o, r.pool);
    w_f32(o, r.supply_claim);
    w_f32(o, r.supply_granted);
    w_f32_array(o, r.made);
    w_int_array(o, r.sources);
    w_f32_array(o, r.claim);
    w_f32_array(o, r.granted);
    w_bool(o, r.rule_set);
    w_f32_array(o, r.left);
    w_f32(o, r.trade_drawn);
}

bool r_lp_nation_row(std::istream& i, lp_nation_row& r)
{
    return r_id(i, r.nation) && r_f32f(i, r.pool) && r_f32f(i, r.supply_claim)
        && r_f32f(i, r.supply_granted) && r_f32f_array(i, r.made) && r_int_array(i, r.sources)
        && r_f32f_array(i, r.claim) && r_f32f_array(i, r.granted) && r_bool(i, r.rule_set)
        && r_f32f_array(i, r.left) && r_f32f(i, r.trade_drawn);
}

void w_lp_source_row(std::ostream& o, const lp_source_row& r)
{
    w_id(o, r.building);
    w_id(o, r.tile);
    w_id(o, r.nation);
    w_enum(o, r.network);
    w_f32(o, r.made);
    w_bool(o, r.connected);
}

bool r_lp_source_row(std::istream& i, lp_source_row& r)
{
    return r_id(i, r.building) && r_id(i, r.tile) && r_id(i, r.nation)
        && r_enum(i, r.network, max_lp_network) && r_f32f(i, r.made) && r_bool(i, r.connected);
}

void w_lp_building_row(std::ostream& o, const lp_building_row& r)
{
    w_id(o, r.building);
    w_id(o, r.owner);
    w_id(o, r.nation);
    w_enum(o, r.cls);
    w_f32(o, r.need);
    w_f32(o, r.coverage);
    w_f32(o, r.granted);
    w_f32(o, r.fraction);
}

bool r_lp_building_row(std::istream& i, lp_building_row& r)
{
    return r_id(i, r.building) && r_id(i, r.owner) && r_id(i, r.nation)
        && r_enum(i, r.cls, max_lp_class) && r_f32f(i, r.need) && r_f32f(i, r.coverage)
        && r_f32f(i, r.granted) && r_f32f(i, r.fraction);
}

void w_lp_supply_row(std::ostream& o, const lp_supply_row& r)
{
    w_id(o, r.unit);
    w_id(o, r.nation);
    w_id(o, r.tile);
    w_f32(o, r.need);
    w_f32(o, r.cover);
    w_f32(o, r.granted);
    w_id(o, r.paid_tile);
    w_int(o, r.draw_steps);
    w_int(o, r.share_permille);
    w_int(o, r.recruits_delivered);
}

bool r_lp_supply_row(std::istream& i, lp_supply_row& r)
{
    return r_id(i, r.unit) && r_id(i, r.nation) && r_id(i, r.tile) && r_f32f(i, r.need)
        && r_f32f(i, r.cover) && r_f32f(i, r.granted) && r_id(i, r.paid_tile)
        && r_int(i, r.draw_steps) && r_int(i, r.share_permille)
        && r_int(i, r.recruits_delivered);
}

void w_lp_anchor(std::ostream& o, const lp_trade_anchor& a)
{
    w_id(o, a.nation);
    w_f32(o, a.cover);
}

bool r_lp_anchor(std::istream& i, lp_trade_anchor& a)
{
    return r_id(i, a.nation) && r_f32f(i, a.cover);
}

void w_lp_tick(std::ostream& o, const lp_tick& t)
{
    w_vec(o, t.nations, w_lp_nation_row);
    w_vec(o, t.sources, w_lp_source_row);
    w_vec(o, t.buildings, w_lp_building_row);
    w_vec(o, t.supplies, w_lp_supply_row);
    w_map(o, t.trade_anchors, w_idv, w_lp_anchor);
    w_bool(o, t.resolved);
    // `fraction` and `supply_share` are indices over the rows: rebuilt on read.
}

bool r_lp_tick(std::istream& i, lp_tick& t)
{
    return r_vec_capped(i, t.nations, r_lp_nation_row, k_min_lp_nation_row)
        && r_vec_capped(i, t.sources, r_lp_source_row, k_min_lp_source_row)
        && r_vec_capped(i, t.buildings, r_lp_building_row, k_min_lp_building_row)
        && r_vec_capped(i, t.supplies, r_lp_supply_row, k_min_lp_supply_row)
        && r_map(i, t.trade_anchors, r_idv, r_lp_anchor) && r_bool(i, t.resolved);
}

void w_corp_standing(std::ostream& o, const corp_standing& s)
{
    w_id(o, s.corp);
    w_bool(o, s.is_player);
    w_int(o, s.reach_bodies);
    w_f32(o, s.capital_balance);
    w_f32(o, s.market_share);
    w_bool(o, s.capital_disclosed);
}

bool r_corp_standing(std::istream& i, corp_standing& s)
{
    return r_id(i, s.corp) && r_bool(i, s.is_player) && r_int(i, s.reach_bodies)
        && r_f32f(i, s.capital_balance) && r_f32f(i, s.market_share)
        && r_bool(i, s.capital_disclosed);
}

void w_last_report(std::ostream& o, const save_envelope& e, bool has_method)
{
    const economy_report& r = e.last_econ_report;
    w_vec(o, r.buildings, [has_method](std::ostream& os, const building_report& b) {
        w_building_report(os, b, has_method);
    });
    w_map(o, r.budgets, w_idv, w_corp_budget);
    w_map(o, r.workforce_contention, w_id_pair, w_f32v);
    w_map(o, r.building_labour, w_idv, w_f32v);
    w_ids(o, std::vector<entity_id>(r.upkeep_unmet.begin(), r.upkeep_unmet.end())); // sorted
    w_lp_tick(o, r.logistic_points);
    w_vec(o, e.last_corp_standings, w_corp_standing);
}

/// @p entity_cap: the loaded world's `next_entity_id()`. Every report row is a
/// distinct building id the world issued, so a row count past it is corrupt. Not
/// the world's CURRENT building count: the insolvency wind-up runs last in the
/// tick and can erase buildings the production pass already reported.
bool r_last_report(std::istream& i, save_envelope& e, std::uint64_t entity_cap, bool has_method)
{
    const auto read_building = [has_method](std::istream& in, building_report& b) {
        return r_building_report(in, b, has_method);
    };
    economy_report& r = e.last_econ_report;
    std::vector<entity_id> unmet;
    if (!(r_vec_capped(i, r.buildings, read_building, min_building_report(), entity_cap)
          && r_map(i, r.budgets, r_idv, r_corp_budget)
          && r_map(i, r.workforce_contention, r_id_pair, r_f32v)
          && r_map(i, r.building_labour, r_idv, r_f32v)
          && r_vec_capped(i, unmet, r_idv, k_min_id, entity_cap)
          && r_lp_tick(i, r.logistic_points)
          && r_vec_capped(i, e.last_corp_standings, r_corp_standing, k_min_corp_standing,
                          entity_cap)))
        return false;
    r.upkeep_unmet = std::set<entity_id>(unmet.begin(), unmet.end());
    rebuild_report_indices(r);
    return true;
}

// ---------------------------------------------------------------------------
// The envelope
// ---------------------------------------------------------------------------

/// The resource_count-wide array width an envelope of @p version carries: 49 before
/// v24 (BL-1422), 54 at v24 (BL-1436: before airframes), 55 at v25 and v27 (the report
/// layout was written off v25), 56 at v26 (BL-1527) and from v29 (the naval merge).
std::size_t envelope_resource_width(uint32_t version)
{
    // BL-1891: 58 from v31 (the era goods); v26 and v29..v30 are the 56 of before.
    return version < save_game_version_kit_goods    ? k_resource_count_pre_kit_goods
         : version < save_game_version_airframes    ? k_resource_count_pre_airframes
         : version > save_game_version_pre_engines  ? resource_count
         : version > save_game_version_pre_rockets  ? k_resource_count_pre_engines // BL-1867: v36
         : version > save_game_version_pre_antimatter ? k_resource_count_pre_rockets // v34, v35
         : version > save_game_version_pre_late_chain ? k_resource_count_pre_antimatter // BL-1894: v33
         : version > save_game_version_pre_intelligence ? k_resource_count_pre_late_chain // BL-1893: v32
         : version > save_game_version_pre_era_goods ? k_resource_count_pre_intelligence // BL-1892: v31
         : version == save_game_version_ship_hulls || version >= save_game_version_stacked
                                                    ? k_resource_count_pre_era_goods
                                                    : k_resource_count_pre_ship_hulls;
}

void w_envelope(std::ostream& o, const save_envelope& e, uint32_t version = save_game_version)
{
    // BL-1422: an envelope before v24 carries every resource_count-wide array (the body
    // endowments, the market history) 49 wide - the verification writer's old shapes;
    // BL-1436: v24 54 wide.
    const bio::scoped_array_width kit_width(resource_count, envelope_resource_width(version));
    w_u64(o, e.sim_tick);
    w_u64(o, e.day_tick);
    w_u64(o, e.econ_tick);
    w_f64(o, e.elapsed_days);
    w_int(o, e.speed);

    w_world_params(o, e.params);
    w_report(o, e.report);

    w_floats(o, e.balance_history);
    w_floats(o, e.income_history);
    w_floats(o, e.expenditure_history);
    w_market_history(o, e.market_history);
    w_vec(o, e.building_rank_hist, w_rank_snapshot);

    w_enum(o, e.primary_level);
    w_enum(o, e.overlay);
    w_id(o, e.active_body);
    w_id(o, e.selected_entity);
    w_u32(o, e.selected_province);
    w_f32(o, e.solar_zoom);
    w_f32(o, e.solar_pan_x);
    w_f32(o, e.solar_pan_y);
    w_f32(o, e.circum_zoom);
    w_f32(o, e.circum_pan_x);
    w_f32(o, e.circum_pan_y);
    w_f32(o, e.planetary_zoom);
    w_f32(o, e.planetary_pan_x);
    w_f32(o, e.planetary_pan_y);

    // save_game_version 23 (BL-1278): the nation targets, at the TAIL so the
    // v22 layout is a strict prefix (save_game.hpp, LAYOUT 23). They belong to
    // `world_params` but are written here, not in w_world_params, for that
    // reason alone. Keep r_envelope in step. A v22 envelope ends before them.
    if (version > save_game_version_prefix_compatible)
    {
        w_int(o, e.params.nation_total_target);
        w_int(o, e.params.major_target);
    }
    // save_game_version 27 (SAVE_BUILDING_REPORT): the last report, after the
    // targets, so v25 is a strict prefix. Keep r_envelope in step.
    if (version >= save_game_version_econ_report)
        w_last_report(o, e, version >= save_game_version_extraction_methods);
    // save_game_version 28 and 30 (BL-1603): the player's pins, after the report, so v27
    // is a strict prefix. Keep r_envelope in step.
    if (envelope_has_pins(version))
        w_ids(o, e.pins);
    // save_game_version 31 (BL-1901): the seat's draw seed and kind, after the pins, so
    // v30 is a strict prefix. Keep r_envelope in step.
    if (envelope_has_seat_draw(version))
    {
        w_u32(o, e.seat_draw_seed);
        w_u8(o, e.seat_draw_kind);
    }
    // save_game_version 38: the canvas pins, after the seat draw, so v37 is a strict
    // prefix. Keep r_envelope in step.
    if (envelope_has_canvas_pins(version))
    {
        w_u32(o, static_cast<uint32_t>(std::min(e.canvas_pins.size(), k_canvas_pin_max)));
        for (std::size_t i = 0; i < e.canvas_pins.size() && i < k_canvas_pin_max; ++i)
        {
            const canvas_pin& p = e.canvas_pins[i];
            const bool pic = p.rgb.size() == canvas_pin::k_rgb;
            w_enum(o, p.level);
            w_u32(o, p.body);
            w_f32(o, p.zoom);
            w_f32(o, p.pan_x);
            w_f32(o, p.pan_y);
            w_bool(o, pic);
            if (pic)
                o.write(reinterpret_cast<const char*>(p.rgb.data()), static_cast<std::streamsize>(p.rgb.size()));
        }
    }
}

/// Every envelope field a v22 stream carries, in order (defined below).
bool r_envelope_v22(std::istream& i, save_envelope& e);

bool r_envelope(std::istream& i, save_envelope& e, uint32_t version,
                std::uint64_t entity_cap = bio::max_count)
{
    // BL-1422: an envelope before v24 carries EVERY resource_count-wide array - each
    // body's planetology endowment (read twice a body) and the market history's series -
    // 49 wide; the kit goods read as zero. Set for the whole read. BL-1436: v24 54 wide.
    const bio::scoped_array_width kit_width(resource_count, envelope_resource_width(version));
    if (!r_envelope_v22(i, e))
        return false;
    if (version == save_game_version_prefix_compatible)
    {
        // A v22 stream ends here: its world was built at the natural count.
        e.params.nation_total_target = 0;
        e.params.major_target        = 0;
        return true;
    }
    // save_game_version 23 (BL-1278) -- keep w_envelope in step. An illegal
    // pair is corrupt, refused whole rather than clamped.
    if (!(r_int(i, e.params.nation_total_target) && r_int(i, e.params.major_target)
          && nation_targets_valid(e.params)))
        return false;
    // save_game_version 27 -- keep w_envelope in step. An older stream ends here
    // and opens with an empty report, as every load did before v27.
    if (version < save_game_version_econ_report)
        return true;
    if (!r_last_report(i, e, entity_cap, version >= save_game_version_extraction_methods))
        return false;
    // save_game_version 28 (BL-1603) -- keep w_envelope in step. A v27 stream ends
    // here and opens with no pins. Every pin is an id the world issued, so a list
    // longer than that is corrupt; a pin naming a since-removed entity is not, and
    // the panel drops it at draw.
    if (!envelope_has_pins(version))
        return true;
    if (!r_vec_capped(i, e.pins, r_idv, k_min_id, entity_cap))
        return false;
    // save_game_version 31 (BL-1901) -- keep w_envelope in step. A v30 stream ends here
    // and opens with no seat draw recorded. A kind past the last one is corrupt, refused.
    if (!envelope_has_seat_draw(version))
        return true;
    if (!(r_u32(i, e.seat_draw_seed) && r_u8(i, e.seat_draw_kind)
          && e.seat_draw_kind <= seat_draw_kind_max))
        return false;
    // save_game_version 38 -- keep w_envelope in step. A v37 stream ends here and opens
    // with no canvas pins. Too many, or a view no canvas could hold, is corrupt, refused.
    if (!envelope_has_canvas_pins(version))
        return true;
    uint32_t n = 0;
    if (!r_u32(i, n) || n > k_canvas_pin_max)
        return false;
    for (uint32_t k = 0; k < n; ++k)
    {
        canvas_pin p;
        bool pic = false;
        if (!(r_enum(i, p.level, max_canvas) && r_u32(i, p.body) && r_f32(i, p.zoom) && r_f32(i, p.pan_x)
              && r_f32(i, p.pan_y) && r_bool(i, pic))
            || !std::isfinite(p.zoom) || !(p.zoom > 0.0f) || !std::isfinite(p.pan_x) || !std::isfinite(p.pan_y))
            return false;
        if (pic)
        {
            p.rgb.resize(canvas_pin::k_rgb);
            if (!i.read(reinterpret_cast<char*>(p.rgb.data()), static_cast<std::streamsize>(p.rgb.size())))
                return false;
        }
        e.canvas_pins.push_back(std::move(p));
    }
    return true;
}

bool r_envelope_v22(std::istream& i, save_envelope& e)
{
    return r_u64(i, e.sim_tick) && r_u64(i, e.day_tick) && r_u64(i, e.econ_tick)
        && r_f64(i, e.elapsed_days) && r_int(i, e.speed) && r_world_params(i, e.params)
        && r_report(i, e.report) && r_floats(i, e.balance_history)
        && r_floats(i, e.income_history) && r_floats(i, e.expenditure_history)
        && r_market_history(i, e.market_history)
        && r_vec(i, e.building_rank_hist, r_rank_snapshot)
        && r_enum(i, e.primary_level, max_canvas) && r_enum(i, e.overlay, max_overlay)
        && r_id(i, e.active_body) && r_id(i, e.selected_entity)
        && r_u32(i, e.selected_province) && r_f32(i, e.solar_zoom) && r_f32(i, e.solar_pan_x)
        && r_f32(i, e.solar_pan_y) && r_f32(i, e.circum_zoom) && r_f32(i, e.circum_pan_x)
        && r_f32(i, e.circum_pan_y) && r_f32(i, e.planetary_zoom)
        && r_f32(i, e.planetary_pan_x) && r_f32(i, e.planetary_pan_y);
}

} // namespace

// ---------------------------------------------------------------------------

void rebuild_report_indices(economy_report& r)
{
    // As run_economy_step fills it (economy_system.cpp, BL-360).
    r.building_row.clear();
    r.building_row.reserve(r.buildings.size());
    for (std::size_t k = 0; k < r.buildings.size(); ++k)
        r.building_row.emplace(r.buildings[k].building, k);
    // As resolve_logistic_points fills them (logistic_points.cpp).
    lp_tick& t = r.logistic_points;
    t.fraction.clear();
    for (const lp_building_row& row : t.buildings)
        t.fraction[row.building] = row.fraction;
    t.supply_share.clear();
    for (const lp_supply_row& sr : t.supplies)
        t.supply_share[sr.unit] = sr.share_permille;
}

bool write_save_game(const std::string& path, const world& w, const save_envelope& env)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;

    w_u32(out, save_game_magic);
    w_u32(out, save_game_version);

    // The world snapshot, embedded whole with its own IOSV header -- the same
    // nesting the world snapshot itself uses for the history log. A file that
    // fails the inner guard fails the whole load, which is the wanted behaviour.
    write_world_snapshot(w, out);
    w_envelope(out, env);

    out.flush();
    return static_cast<bool>(out); // one check for the whole file, not one per field
}

bool write_save_game_at(const std::string& path, const world& w, const save_envelope& env,
                        uint32_t version)
{
    // VERIFICATION ONLY (BL-1422): an envelope at an OLDER layout, its embedded world at
    // the matching shape - for v23/v22, a v73 world snapshot (every per-resource array 49
    // wide) and an envelope whose endowments and market history are 49 wide (and, for
    // v22, no nation targets). The game writes only `write_save_game`.
    if (version != save_game_version && version != save_game_version_pre_canvas_pins
        && version != save_game_version_pre_rockets // BL-1920
        && version != save_game_version_pre_seat_draw
        && version != save_game_version_econ_report
        && version != save_game_version_space_pins && version != save_game_version_stacked
        && version != save_game_version_pre_era_goods // BL-1891
        && version != save_game_version_pre_engines // BL-1867
        && version != save_game_version_pre_antimatter // BL-1894
        && version != save_game_version_pre_late_chain // BL-1893
        && version != save_game_version_pre_intelligence // BL-1892
        && version != save_game_version_ship_hulls
        && version != save_game_version_pre_ship_hulls
        && version != save_game_version_pre_airframes
        && version != save_game_version_pre_kit_goods
        && version != save_game_version_prefix_compatible)
        return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    w_u32(out, save_game_magic);
    w_u32(out, version);
    if (version < save_game_version_kit_goods)
        write_world_snapshot_pre_kit_goods(w, out);
    else if (version < save_game_version_airframes)
        write_world_snapshot_pre_airframes(w, out); // BL-1436: v24 carries a v75 world
    else if (version < save_game_version_ship_hulls)
        write_world_snapshot_pre_ship_kit(w, out); // BL-1527: v25 carries a v80 world
    else if (version == save_game_version_ship_hulls)
        write_world_snapshot_naval_v81(w, out); // the naval merge: v26 carries the branch's v81
    else if (version == save_game_version_econ_report)
        write_world_snapshot_pre_stacked(w, out); // the naval merge: v27 carries a v83 world
    else if (version == save_game_version_space_pins)
        write_world_snapshot_space_v92(w, out); // the space merge: v28 carries the branch's v92
    else if (version == save_game_version_stacked)
        write_world_snapshot_pre_space_merge(w, out); // the space merge: v29 carries a v89 world
    else if (version == save_game_version_pre_intelligence)
        write_world_snapshot_pre_intelligence(w, out); // BL-1892: v31 carries a v113 world
    else if (version == save_game_version_pre_late_chain)
        write_world_snapshot_pre_late_chain(w, out); // BL-1893: v32 carries a v114 world
    else if (version == save_game_version_pre_antimatter)
        write_world_snapshot_pre_antimatter(w, out); // BL-1894: v33 carries a v115 world
    else if (version == save_game_version_pre_era_goods)
        write_world_snapshot_pre_era_goods(w, out); // BL-1891: v30 carries a v112 world
    else if (version == save_game_version_pre_rockets)
        write_world_snapshot_pre_rockets(w, out); // BL-1920: v35 carries a v121 world
    else if (version == save_game_version_pre_engines)
        write_world_snapshot_pre_engines(w, out); // BL-1867: v36 carries a v122 world
    else if (version == save_game_version_pre_seat_draw)
        write_world_snapshot_pre_seats(w, out); // the multiplayer merge: v34 carries a v116 world
    else
        write_world_snapshot(w, out);
    w_envelope(out, env, version);
    out.flush();
    return static_cast<bool>(out);
}

namespace {

/// The world stream at @p in's position: does it predate one building per product
/// (world v94)? Reads its magic and version and puts the position back. False for a
/// stream too short to say (the read that follows refuses it on its own terms).
bool save_world_predates_product_split(std::istream& in)
{
    const std::streampos at = in.tellg();
    uint32_t magic = 0, version = 0;
    const bool read = r_u32(in, magic) && r_u32(in, version);
    in.clear();
    in.seekg(at);
    return read && magic == world_save_magic && version < k_world_save_version_one_product;
}

/// BL-1642: does the world stream at @p in's position predate the monthly tick (world
/// v95)? Its econ ticks count quarters. Puts the position back, as above.
bool save_world_predates_monthly_tick(std::istream& in)
{
    const std::streampos at = in.tellg();
    uint32_t magic = 0, version = 0;
    const bool read = r_u32(in, magic) && r_u32(in, version);
    in.clear();
    in.seekg(at);
    return read && magic == world_save_magic && version < k_world_save_version_monthly;
}

/// BL-1712: does the world stream at @p in's position predate the trimmed tech tree
/// (world v99)? Its research names the untrimmed store's node indices. Puts the
/// position back, as above.
bool save_world_predates_tree_trim(std::istream& in)
{
    const std::streampos at = in.tellg();
    uint32_t magic = 0, version = 0;
    const bool read = r_u32(in, magic) && r_u32(in, version);
    in.clear();
    in.seekg(at);
    return read && magic == world_save_magic && version < k_world_save_version_tree_trim;
}

} // namespace

std::string save_game_refusal_reason(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    uint32_t magic = 0, version = 0;
    if (!in || !r_u32(in, magic) || magic != save_game_magic || !r_u32(in, version))
        return {};
    if (save_world_predates_product_split(in))
        return "this save is from before one building per product (every processing building "
               "now makes one product) and cannot be opened; start a new game";
    if (save_world_predates_monthly_tick(in))
        return "this save is from before the monthly tick (a turn is now a month, not a "
               "quarter) and cannot be opened; start a new game";
    if (save_world_predates_tree_trim(in))
        return "this save is from before the tech tree was trimmed (its research names "
               "nodes that moved or no longer exist) and cannot be opened; start a new game";
    return {};
}

bool read_save_game(const std::string& path, world& w, save_envelope& env,
                    const military_capability_params* mil,
                    const std::array<float, resource_count>* base_price)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;

    uint32_t magic = 0;
    if (!r_u32(in, magic) || magic != save_game_magic)
        return false; // not a save game -- possibly a bare world snapshot

    uint32_t version = 0;
    if (!r_u32(in, version)
        || (version != save_game_version && version != save_game_version_pre_canvas_pins // v37
            && version != save_game_version_pre_rockets // BL-1920: v35, 66 wide
            && version != save_game_version_pre_seat_draw
        && version != save_game_version_econ_report
        && version != save_game_version_space_pins && version != save_game_version_stacked
            && version != save_game_version_pre_era_goods // BL-1891: v30, 56 wide
            && version != save_game_version_pre_engines // BL-1867: v36, 67 wide
            && version != save_game_version_pre_antimatter // BL-1894: v33, 65 wide
            && version != save_game_version_pre_late_chain // BL-1893: v32, 59 wide
            && version != save_game_version_pre_intelligence // BL-1892: v31, 58 wide
            && version != save_game_version_ship_hulls
            && version != save_game_version_pre_ship_hulls
            && version != save_game_version_pre_airframes
            && version != save_game_version_pre_kit_goods
            && version != save_game_version_prefix_compatible))
        return false; // LAYOUT 31: v30 has no seat draw tail; LAYOUT 30: v29 has no pins tail, v28 is 55 wide; LAYOUT 29: v27 is 55 wide, v26 has no report tail, v25 neither; v24 reads 54 wide (BL-1436); v23 and v22 49 wide (BL-1422)

    // Both halves build into scratch. `read_world_snapshot` already guarantees
    // this for the world; doing the same for the envelope is what lets a caller
    // report a failed load without having already lost the live campaign.
    world         scratch_world;
    save_envelope scratch_env;

    // BL-1642 (the tick is a month; Ben, 2026-11-11): a save whose world stream predates
    // the monthly tick counts its econ ticks in QUARTERS, so it is refused whole, never
    // migrated. The world reader still decodes v93 and older (its layout harness rows
    // need it); this door is where an old CAMPAIGN is turned away.
    {
        const std::streampos at = in.tellg();
        uint32_t world_magic = 0, world_version = 0;
        if (!r_u32(in, world_magic) || !r_u32(in, world_version))
            return false;
        if (world_version < k_world_save_version_monthly)
        {
            std::fprintf(stderr, "[save] %s: saved under the quarter tick (world v%u); a save from "
                                 "before the monthly tick (v%u) cannot be loaded\n",
                         path.c_str(), static_cast<unsigned>(world_version),
                         static_cast<unsigned>(k_world_save_version_monthly));
            return false;
        }
        // BL-1712: a stream before the trimmed tree names research by the old node
        // indices; refused whole, as above.
        if (world_version < k_world_save_version_tree_trim)
        {
            std::fprintf(stderr, "[save] %s: saved under the untrimmed tech tree (world v%u); a "
                                 "save from before the trim (v%u) cannot be loaded\n",
                         path.c_str(), static_cast<unsigned>(world_version),
                         static_cast<unsigned>(k_world_save_version_tree_trim));
            return false;
        }
        in.seekg(at);
    }

    if (!read_world_snapshot(scratch_world, in, mil, base_price))
        return false;
    if (!r_envelope(in, scratch_env, version, scratch_world.next_entity_id()))
        return false;

    w   = std::move(scratch_world);
    env = std::move(scratch_env);
    return true;
}
