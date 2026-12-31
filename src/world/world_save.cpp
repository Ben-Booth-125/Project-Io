#include "world_save.hpp"
#include "logistic_points.hpp" // BL-1309: lp_share_rule_valid

#include "battle_system.hpp" // BL-1443: resolve_shared_tiles - a pre-v63 stream's shared tiles
#include "binary_io.hpp"
#include "logistics.hpp"        // BL-1340: road_edges_mirrored — the mirror is checked on load
#include "river_generation.hpp"  // BL-1340: hex_side_for_offset — the pre-v53 migration
#include "history_log.hpp" // write_history_log / read_history_log -- the embedded section
#include "state_industry.hpp"
#include "unit_designs.hpp" // BL-1434: the designs section's range checks
#include "air_combat.hpp"   // BL-1449: air_roster_table — the air section's range checks
#include "sea_combat.hpp"   // BL-1430: ship_roster_table, the ship section's bound
#include "carried_supplies.hpp" // BL-1452: k_starvation_days — the stocks section's range check
#include "war.hpp"         // BL-1459: the war section
#include "missile_params.hpp" // BL-1431: the missile section's caps
#include "hex_neighbors.hpp" // BL-1502: a front key across the line
#include "debris.hpp"        // BL-1598: the debris section's ceilings
#include "survey_system.hpp" // BL-1600: survey_knowledge_applies, survey_region_count - the v85 checks
#include "army_groups.hpp"   // BL-1737: k_army_groups_max - the v101 section's cap
#include "orbital_market.hpp" // k_orbital_goods - the v128 section
#include "recruit_params.hpp" // k_conscript_units_limit - the v130 section
#include "shq.hpp"           // BL-1868: shq_good and the setting caps - the v124 section's checks
#include "unit_roster.hpp" // BL-1437: unit_roster_table — the obsolete flips' range check // BL-1407: fold_legacy_firms -- a pre-v56 stream's corporations

#include <sstream>
#include <algorithm>
#include <array>
#include <cassert> // BL-1632: world_save_tail_bytes_after's version floor
#include <cmath> // std::isfinite -- the sentiment record's own rejection (BL-546)
#include <istream>
#include <limits>
#include <ostream>
#include <map>
#include <tuple>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace bio;

// ---------------------------------------------------------------------------
// Enum ceilings
// ---------------------------------------------------------------------------
// Every enum in the stream is read through `r_enum`, which needs the largest
// valid enumerator so an out-of-range byte is REJECTED rather than cast into a
// value no switch handles. Naming them here rather than inline keeps the ceiling
// next to nothing but other ceilings, which is where a reader looks after adding
// an enumerator and wondering what else to touch. (Answer: this list, and
// `world_save_version`.)
constexpr auto max_resource   = static_cast<resource_type>(resource_count - 1);
constexpr auto max_substrate  = terrain_substrate::coast;
constexpr auto max_cover      = terrain_cover::urban;
constexpr auto max_landform   = terrain_landform::rift;
constexpr auto max_body_type  = body_type::ice_giant; // BL-1822: the giants
constexpr auto max_atmosphere = atmosphere_class::thick;
constexpr auto max_building   = building_type::centre_works; // BL-1776 (no bump: a widened gate, as BL-1643);// BL-1643 (no bump: a widened gate, as BL-1426); BL-1599 (v88); BL-1585 (v81); BL-1426 (no bump: an older reader refuses the new type at this gate); BL-1449 (v65); BL-1255 (v49); BL-1266 (v46); BL-615 before it.
                                                           // A WIDENED range gate, not a format
                                                           // change: no serialised array is sized
                                                           // by building_type (unlike resource_
                                                           // count), so every older stream still
                                                           // reads — its values 0..7 sit inside
                                                           // the new ceiling. No version bump.
constexpr auto max_survey     = survey_phase::surveyed;
constexpr auto max_convoy     = convoy_mode::space;
constexpr auto max_focus      = industrial_focus::trade;
constexpr auto max_ideology   = ideology::isolationist;
constexpr auto max_posture    = expansionism::aggressive;
constexpr auto max_econ_focus = economic_focus::trade;
constexpr auto max_law_effect = law_effect_kind::import_tariff;
constexpr auto max_cond_subj  = condition_subject::produced; // NR-1015 appended after province_held (BL-570); science removed by BL-1273 (v47)
constexpr auto max_cond_cmp   = condition_comparator::less_than;
constexpr auto max_unit_class = unit_class::naval;
constexpr auto max_stance     = siege_stance::invest;
constexpr auto max_season     = season::winter;
constexpr auto max_battle_res = battle_result::defender_victory;
constexpr auto max_battle_end = campaign_battle_end::stalemate;
constexpr auto max_withdraw   = withdrawing_side::defender;

// ---------------------------------------------------------------------------
// Component writers / readers
// ---------------------------------------------------------------------------
// One pair per struct, fields in declaration order. Declaration order is not
// required by anything -- the stream only needs the two sides to agree -- but
// keeping it makes a field addition a two-line diff in one obvious place
// instead of a hunt.

/// BL-1340: the tile record at @p version. v53 writes the SIX-SIDE road mask (u16); every
/// older version wrote one road tier a tile (u8), and `write_world_snapshot_pre_road_edges`
/// still produces that — the one producer of an old stream, so the migration path below has
/// something to be verified against.
void w_tile_v(std::ostream& o, const tile_component& t, uint32_t version)
{
    w_id(o, t.body);
    w_int(o, t.grid_x);
    w_int(o, t.grid_y);
    w_enum(o, t.substrate);
    w_enum(o, t.cover);
    w_u8(o, t.cover_density);
    w_enum(o, t.landform);
    w_f32_array(o, t.resource_deposit);
    w_f32_array(o, t.resource_remaining);
    w_f32(o, t.hazard_level);
    w_f32(o, t.habitability);
    w_f32(o, t.substrate_density);
    if (version > k_world_save_version_pre_road_edges) // BL-1404: v53 and later
        w_u16(o, t.road_edges); // BL-1340 (v53): a tier per hex side, two bits each
    else
        w_u8(o, max_road_tier(t)); // the pre-v53 shape: one tier a tile
    w_u8(o, t.river_edges);
    w_u8(o, t.river_downstream);
    w_f32(o, t.height);
    w_u8(o, t.lane_level); // BL-1098 (v28): the sea-lane tier, at the record's tail
}

/// BL-1340: the tile record at @p version. On a pre-v53 stream the one road byte is read
/// into @p legacy_road (keyed by the tile's own body and grid cell, which the record
/// carries) rather than into the component — a tier a tile is not expressible any more,
/// and `migrate_legacy_roads` turns the whole field into edges once every tile is in.
bool r_tile_v(std::istream& i, tile_component& t, uint32_t version,
              std::map<std::tuple<entity_id, int, int>, std::uint8_t>* legacy_road)
{
    if (!(r_id(i, t.body) && r_int(i, t.grid_x) && r_int(i, t.grid_y)
          && r_enum(i, t.substrate, max_substrate) && r_enum(i, t.cover, max_cover)
          && r_u8(i, t.cover_density) && r_enum(i, t.landform, max_landform)
          && r_f32_array(i, t.resource_deposit) && r_f32_array(i, t.resource_remaining)
          && r_f32(i, t.hazard_level) && r_f32(i, t.habitability)
          && r_f32(i, t.substrate_density)))
        return false;
    if (version > k_world_save_version_pre_road_edges) // BL-1404: v53 and later
    {
        if (!r_u16(i, t.road_edges)) // BL-1340 (v53)
            return false;
        // Two bits a side can only hold 0-3, so no tier is out of range by construction;
        // what IS checkable is the mirror, and read_world_snapshot checks it on the whole
        // field once every tile is present.
    }
    else
    {
        std::uint8_t legacy = 0;
        if (!r_u8(i, legacy))
            return false;
        if (legacy > 3)
            return false; // a tier outside the ladder: the stream is corrupt, not old
        t.road_edges = 0;
        if (legacy_road != nullptr)
            legacy_road->emplace(std::make_tuple(t.body, t.grid_y, t.grid_x), legacy);
    }
    return r_u8(i, t.river_edges) && r_u8(i, t.river_downstream) && r_f32(i, t.height)
        && r_u8(i, t.lane_level); // BL-1098 (v28)
}

/// BL-1340 — THE PRE-v53 MIGRATION (LOGISTICS.md § 4, "Older saves"). A save written
/// before the field existed carried one tier a tile. Between each pair of 4-cardinal
/// neighbours that BOTH carried a road, lay an edge at the LOWER of their two tiers — a
/// road crosses only where both ends were roaded. Deterministic (a std::map walk over the
/// legacy field, both halves of every edge written with the same value, so no visit order
/// can reach the answer) and it reconstructs the network the generated lattice meant
/// rather than inventing crossings at its frontier.
void migrate_legacy_roads(world& s,
                          const std::map<std::tuple<entity_id, int, int>, std::uint8_t>& legacy)
{
    if (legacy.empty())
        return;
    // (body, row, col) -> tile, over the same key the legacy field is held on.
    std::map<std::tuple<entity_id, int, int>, entity_id> cell;
    for (const auto& [tid, tc] : s.tiles)
        cell.emplace(std::make_tuple(tc.body, tc.grid_y, tc.grid_x), tid);

    constexpr int dc[4] = {  0,  0, -1,  1 }; // N, S, W, E — the 4-cardinal walk A* makes
    constexpr int dr[4] = { -1,  1,  0,  0 };
    for (const auto& [key, lvl] : legacy)
    {
        if (lvl == 0)
            continue;
        const auto [body, row, col] = key;
        const auto bit = s.bodies.find(body);
        const int gw = bit != s.bodies.end() ? bit->second.grid_width  : 0;
        const int gh = bit != s.bodies.end() ? bit->second.grid_height : 0;
        const auto tit = cell.find(key);
        if (tit == cell.end())
            continue;
        const auto self = s.tiles.find(tit->second);
        if (self == s.tiles.end())
            continue;
        // Water is no bar either end (BL-1340, Ben 2026-10-17): a pre-v53 field could
        // carry a road on a water tile — a bridge — and its crossings migrate like any
        // other pair. (A stream written before the bridge ruling simply has none.)
        for (int k = 0; k < 4; ++k)
        {
            int nx = col + dc[k];
            const int ny = row + dr[k];
            if (ny < 0 || (gh > 0 && ny >= gh))
                continue; // the grid does not wrap north-south
            if (gw > 0)
                nx = ((nx % gw) + gw) % gw; // the east-west cylinder wrap
            const auto nlvl = legacy.find(std::make_tuple(body, ny, nx));
            if (nlvl == legacy.end() || nlvl->second == 0)
                continue; // the neighbour carried no road: no crossing between them
            const auto ncell = cell.find(std::make_tuple(body, ny, nx));
            if (ncell == cell.end())
                continue;
            const auto other = s.tiles.find(ncell->second);
            if (other == s.tiles.end())
                continue;
            // The side is read from the UNWRAPPED step (dc/dr), never the wrapped column
            // difference, which at the seam would be +-(gw-1) and name no neighbour.
            const int s_side = hex_side_for_offset(dc[k], dr[k], (row & 1) != 0);
            if (s_side < 0)
                continue;
            const std::uint8_t tier = std::min(lvl, nlvl->second); // THE LOWER OF THE TWO
            if (road_tier_on_side(self->second, s_side) >= tier)
                continue;
            set_road_tier_on_side(self->second, s_side, tier);
            set_road_tier_on_side(other->second, opposite_hex_side(s_side), tier);
        }
    }
}

void w_body(std::ostream& o, const body_component& b)
{
    w_str(o, b.name);
    w_enum(o, b.type);
    w_id(o, b.parent);
    w_f32(o, b.orbital_radius_au);
    w_f32(o, b.orbital_angle_rad);
    w_f32(o, b.orbital_angular_velocity_rad_per_day);
    w_f32(o, b.orbital_epoch_angle_rad);
    w_int(o, b.grid_width);
    w_int(o, b.grid_height);
    w_f32(o, b.mass_earths);
    w_enum(o, b.atmosphere); // world_save_version 41 (propellant routes follow the air)
    w_enum(o, b.survey.phase);
    w_int(o, b.survey.regions_total);
    w_int(o, b.survey.regions_done);
    w_int(o, b.survey.ticks_remaining);
}

// BL-1639 (retire survey probe): the dispatched probe is retired, and nothing
// steps a probe's schedule. A stream written before it may hold a probe EN ROUTE
// (phase byte 1, the retired `in_transit`), which reads as `hidden` - the probe is
// recalled, nothing was revealed - or a probe SCANNING (`scanning` with a
// schedule), which hands the body to the player's mapping mirror with what it had
// revealed so far. No version bump: every stream this build writes is
// byte-for-byte what it wrote before; only an older probe's state is read anew.
void retire_survey_probe(survey_state& s)
{
    if (static_cast<uint8_t>(s.phase) == 1)
        s = survey_state{};
    else if (s.phase == survey_phase::scanning)
        s.ticks_remaining = k_survey_ticks_orbit_mapped;
    else if (s.phase == survey_phase::hidden || s.phase == survey_phase::surveyed)
        s.ticks_remaining = 0;
}

bool r_body(std::istream& i, body_component& b)
{
    return r_str(i, b.name) && r_enum(i, b.type, max_body_type) && r_id(i, b.parent)
        && r_f32(i, b.orbital_radius_au) && r_f32(i, b.orbital_angle_rad)
        && r_f32(i, b.orbital_angular_velocity_rad_per_day)
        && r_f32(i, b.orbital_epoch_angle_rad) && r_int(i, b.grid_width)
        && r_int(i, b.grid_height) && r_f32(i, b.mass_earths)
        && r_enum(i, b.atmosphere, max_atmosphere) // world_save_version 41
        && r_enum(i, b.survey.phase, max_survey) && r_int(i, b.survey.regions_total)
        && r_int(i, b.survey.regions_done) && r_int(i, b.survey.ticks_remaining)
        && (retire_survey_probe(b.survey), true);
}

void w_building(std::ostream& o, const building_component& b)
{
    w_id(o, b.tile);
    w_enum(o, b.type);
    w_f32(o, b.workforce_assigned);
    w_enum(o, b.target_resource);
    w_u16(o, b.recipe);
    w_int(o, b.workforce_target);
    w_bool(o, b.workforce_auto);
    w_bool(o, b.decommissioned);
    w_int(o, b.active_recipe_index);
    w_int(o, b.ticks_remaining);
    w_f32(o, b.construction_progress);
    w_int(o, b.loss_streak);
    w_int(o, b.ai_cooldown);
    w_f32(o, b.wage_bid); // BL-614: world_save_version 14 (v12 pre-renumber)
    w_int(o, b.supply_factor_permille); // BL-641: world_save_version 18
    w_int(o, b.recipe_switch_cooldown);
    w_f32(o, b.construction_paid); // BL-1206: world_save_version 37
}

bool r_building(std::istream& i, building_component& b)
{
    if (!(r_id(i, b.tile) && r_enum(i, b.type, max_building)
        && r_f32(i, b.workforce_assigned) && r_enum(i, b.target_resource, max_resource)
        && r_u16(i, b.recipe) && r_int(i, b.workforce_target)
        && r_bool(i, b.workforce_auto) && r_bool(i, b.decommissioned)
        && r_int(i, b.active_recipe_index) && r_int(i, b.ticks_remaining)
        && r_f32(i, b.construction_progress) && r_int(i, b.loss_streak)
        && r_int(i, b.ai_cooldown) && r_f32(i, b.wage_bid)
        && r_int(i, b.supply_factor_permille)
        && r_int(i, b.recipe_switch_cooldown)
        && r_f32(i, b.construction_paid)))
        return false;
    // BL-1206: what a site has been charged is a non-negative running sum.
    if (!(std::isfinite(b.construction_paid) && b.construction_paid >= 0.0f))
        return false;
    // BL-614: `wage_bid` is non-negative by contract (a bid raises, never
    // undercuts, in this cut). The writer cannot have produced a NaN or a
    // negative, so a stream carrying one is corrupt — refuse whole, never
    // clamp (the r_nation qualification precedent one record up).
    //
    // BL-641: `supply_factor_permille` is a per-mille of a 0..1000 factor, and
    // the pass that writes it clamps into exactly that range at both ends — so a
    // stream carrying anything outside it is corrupt on the same reasoning.
    // Refused whole, never clamped: a clamp here would silently repair a
    // divergence the save exists to reveal.
    return std::isfinite(b.wage_bid) && b.wage_bid >= 0.0f
        && b.supply_factor_permille >= 0 && b.supply_factor_permille <= 1000;
}

void w_stockpile(std::ostream& o, const stockpile_component& s) { w_f32_array(o, s.quantities); }
bool r_stockpile(std::istream& i, stockpile_component& s) { return r_f32_array(i, s.quantities); }

void w_market(std::ostream& o, const market_component& m)
{
    w_id(o, m.body);
    w_id(o, m.centre_tile);
    w_f32_array(o, m.supply);
    w_f32_array(o, m.demand);
    w_f32_array(o, m.price);
    w_f32_array(o, m.base_price);
    w_f32_array(o, m.inventory);
    w_f32_array(o, m.household_bid);  // BL-1196: world_save_version 35 (first claimed as 32)
    w_f32_array(o, m.household_fill); // BL-1196: world_save_version 35 (first claimed as 32)
    w_f32_array(o, m.household_weight); // BL-1203: world_save_version 36
    w_f32_array(o, m.hauler_want);      // BL-1203: world_save_version 36
    w_f32_array(o, m.unposted_bid);     // BL-1227: world_save_version 38
    for (std::size_t k = 0; k < stream_array_width<resource_count>(); ++k) // BL-1422: the stream's width
        w_i32(o, m.unposted_bid_tick[k]); // BL-1227: world_save_version 38
    // BL-1265 (v46): the dial's pool-draw register (v40) retired with the pool.
    w_f32_array(o, m.background_fill); // BL-1217 G1b R2: world_save_version 43
    w_f32(o, m.trade_lp_spare);        // world_save_version 46
}

bool r_i32_array(std::istream& i, std::array<int32_t, resource_count>& a)
{
    const std::size_t n = stream_array_width<resource_count>(); // BL-1422: an older stream's width
    for (std::size_t k = 0; k < n; ++k)
        if (!r_i32(i, a[k]))
            return false;
    for (std::size_t k = n; k < resource_count; ++k)
        a[k] = 0;
    return true;
}

bool r_market(std::istream& i, market_component& m)
{
    return r_id(i, m.body) && r_id(i, m.centre_tile) && r_f32_array(i, m.supply)
        && r_f32_array(i, m.demand) && r_f32_array(i, m.price)
        && r_f32_array(i, m.base_price) && r_f32_array(i, m.inventory)
        && r_f32_array(i, m.household_bid) && r_f32_array(i, m.household_fill)
        && r_f32_array(i, m.household_weight) && r_f32_array(i, m.hauler_want)
        && r_f32_array(i, m.unposted_bid) && r_i32_array(i, m.unposted_bid_tick)
        && r_f32_array(i, m.background_fill) // BL-1217 G1b R2: v45
        && r_f32(i, m.trade_lp_spare)         // v46: finite, never negative
        && std::isfinite(m.trade_lp_spare) && m.trade_lp_spare >= 0.0f;
}

/// The unit record's retired march-province slot (2026-10-27) carries one mark since the
/// walked retreat (Ben, 2026-11-27): this value when the order is a retreat, else 0. No
/// province id is ever this value, so a pre-v63 stream's province still reads as no retreat.
constexpr uint32_t k_order_retreat_mark = 0xFFFFFFFEu;
/// The same slot since the break-off (Ben, 2026-11-27): a unit that marched out of a battle
/// carries that battle's tile there, with this bit set. A pre-v63 province id never has it.
constexpr uint32_t k_order_leaving_bit = 0x80000000u;

void w_unit(std::ostream& o, const unit_component& u)
{
    w_id(o, u.position);
    w_id(o, u.owner);
    w_int(o, u.count);
    w_u16(o, u.type);
    w_id(o, u.order.dest);
    w_u32(o, u.order.retreat ? k_order_retreat_mark
             : (u.order.leaving != null_entity && u.order.leaving < k_order_leaving_bit)
                 ? (k_order_leaving_bit | u.order.leaving)
                 : 0u); // the retired march-province slot
    w_ids(o, u.order.path);
    w_count(o, u.order.next_index);
    w_f32(o, u.order.progress);
    w_i32(o, u.supply_factor_permille);
    w_id(o, u.muster_base);
}

bool r_unit(std::istream& i, unit_component& u)
{
    uint32_t next_index = 0;
    // The u32 after `dest` is the retired march province (2026-10-27). Read past: a
    // pre-v63 order that named a province walks on to its tile, `dest`, the member
    // tile it was solved to — every march now ends on its tile.
    uint32_t retired_province = 0;
    if (!(r_id(i, u.position) && r_id(i, u.owner) && r_int(i, u.count) && r_u16(i, u.type)
          && r_id(i, u.order.dest) && r_u32(i, retired_province) && r_ids(i, u.order.path)
          && r_count(i, next_index) && r_f32(i, u.order.progress)
          && r_i32(i, u.supply_factor_permille) && r_id(i, u.muster_base)))
        return false;
    u.order.next_index = static_cast<std::size_t>(next_index);
    u.order.retreat    = retired_province == k_order_retreat_mark && u.order.dest != null_entity;
    u.order.leaving    = retired_province != k_order_retreat_mark && (retired_province & k_order_leaving_bit) != 0
                           ? static_cast<entity_id>(retired_province & ~k_order_leaving_bit)
                           : null_entity;
    return true;
}

void w_popcentre(std::ostream& o, const population_centre_component& p)
{
    w_int(o, p.scale);
    w_int(o, p.population);
    w_f32(o, p.habitability);
    w_int(o, p.growth_accumulator);
    // BL-611 (format v12): the anchor-founding marker — a rebuild of the
    // partition must not seed from a centre the partition itself caused.
    w_int(o, p.province_anchor ? 1 : 0);
    // BL-624 (format v15): the razed tier — a demoted centre must reload as
    // the ruin it is, not as a live village.
    w_int(o, p.razed ? 1 : 0);
}

bool r_popcentre(std::istream& i, population_centre_component& p)
{
    int anchor = 0;
    int razed  = 0;
    if (!(r_int(i, p.scale) && r_int(i, p.population) && r_f32(i, p.habitability)
          && r_int(i, p.growth_accumulator) && r_int(i, anchor) && r_int(i, razed)))
        return false;
    if (anchor != 0 && anchor != 1)
        return false; // not a value the writer above can produce — corrupt stream
    if (razed != 0 && razed != 1)
        return false; // same contract for the BL-624 flag
    p.province_anchor = (anchor == 1);
    p.razed           = (razed == 1);
    return true;
}

void w_nation(std::ostream& o, const nation_component& n)
{
    w_str(o, n.name);
    w_ids(o, n.tiles);
    w_f32_array(o, n.resource_abundance);
    w_enum(o, n.politics);
    w_enum(o, n.posture);
    w_enum(o, n.focus);
    w_f32(o, n.treasury);
    w_id(o, n.capital_tile);     // BL-571: world_save_version 5
    w_f32(o, n.qualification);   // BL-613: world_save_version 13 (v11 pre-renumber)
}

bool r_nation(std::istream& i, nation_component& n)
{
    if (!(r_str(i, n.name) && r_ids(i, n.tiles) && r_f32_array(i, n.resource_abundance)
        && r_enum(i, n.politics, max_ideology) && r_enum(i, n.posture, max_posture)
        && r_enum(i, n.focus, max_econ_focus) && r_f32(i, n.treasury)
        && r_id(i, n.capital_tile) && r_f32(i, n.qualification)))
        return false;
    // BL-613: `qualification` is a fraction by contract. The writer cannot have
    // produced a NaN or a value outside [0, 1], so a stream carrying one is
    // corrupt rather than odd — refuse whole, never clamp (the same grounds as
    // r_nation_budget's own rejection).
    return std::isfinite(n.qualification)
        && n.qualification >= 0.0f && n.qualification <= 1.0f;
}

/// Sprint N3 T2: one nation's budget -- the ten line weights in authored enum
/// order, then the reserve fraction. Fixed-width (`w_f32_array` writes no
/// count), so `priority_count` is part of the format: appending a line to
/// `budget_priority` widens every record and is a version bump (v23 was
/// exactly that: BL-644's `space_programme` took the count 9 -> 10).
void w_nation_budget(std::ostream& o, const nation_budget& b)
{
    w_f32_array(o, b.weights);
    w_f32(o, b.reserve_fraction);
}

/// Rejects a non-finite weight or reserve on the same grounds the sentiment
/// record does: the writer above cannot have produced one, so the stream is
/// corrupt rather than odd -- and a NaN weight would otherwise normalise the
/// whole vector into a spend nobody could replay.
bool r_nation_budget(std::istream& i, nation_budget& b)
{
    if (!(r_f32_array(i, b.weights) && r_f32(i, b.reserve_fraction)))
        return false;
    for (const float w : b.weights)
        if (!std::isfinite(w))
            return false;
    return std::isfinite(b.reserve_fraction);
}

// BL-626: one filed quarterly return. Eleven fixed-width fields, declaration
// order, no strings and no nested containers — so the whole history is a plain
// count-prefixed run of identical records. Retention is bounded at
// `k_quarterly_return_retention` by the writer, which is why the reader can
// refuse a longer run outright rather than truncating it.
void w_return(std::ostream& o, const quarterly_return& q)
{
    w_f32(o, q.income);
    w_f32(o, q.expenditure);
    w_f32(o, q.maintenance);
    w_f32(o, q.wages);
    w_f32(o, q.interest);
    w_f32(o, q.levies);
    w_f32(o, q.upkeep);
    // BL-1337: `net` is a double; its f32 slot keeps v52 a strict prefix, and
    // the exact figure follows in the v54 trailing exact-net section.
    w_f32(o, static_cast<float>(q.net));
    w_f32(o, q.balance);
    w_u32(o, q.holdings);
    w_f32(o, q.book_value);
    w_f32(o, q.refunds); // BL-1206: world_save_version 37
}

bool r_return(std::istream& i, quarterly_return& q)
{
    float net32 = 0.0f; // BL-1337: the f32 slot; a v54 stream refines it below
    if (!(r_f32(i, q.income) && r_f32(i, q.expenditure) && r_f32(i, q.maintenance)
          && r_f32(i, q.wages) && r_f32(i, q.interest) && r_f32(i, q.levies)
          && r_f32(i, q.upkeep) && r_f32(i, net32) && r_f32(i, q.balance)
          && r_u32(i, q.holdings) && r_f32(i, q.book_value) && r_f32(i, q.refunds)))
        return false;
    q.net = static_cast<double>(net32);
    // BL-1206: a refund is a credit, never negative; the writer cannot produce
    // one, so a negative or non-finite figure is a corrupt stream.
    if (!(std::isfinite(q.refunds) && q.refunds >= 0.0f))
        return false;
    // The writer cannot have produced a non-finite figure — the money loop that
    // fills the record is finite by construction — so one here means the stream
    // is corrupt rather than merely odd. Same rejection shape as the sentiment
    // record's (BL-546).
    return std::isfinite(q.income) && std::isfinite(q.expenditure)
        && std::isfinite(q.maintenance) && std::isfinite(q.wages)
        && std::isfinite(q.interest) && std::isfinite(q.levies)
        && std::isfinite(q.upkeep) && std::isfinite(net32) && std::isfinite(q.balance)
        && std::isfinite(q.book_value);
}

// BL-1407: the PRE-v56 corporation record — read into scratch and folded away
// (`legacy_corp_record`, world_save.hpp); written only by the verification
// writer. The field order is the retired `corporation_component`'s.
/// BL-1539: a nation carries v78 research-books state worth writing.
/// The build days went x2/3 at v80 (BL-1499; PRODUCTION.md § Construction is measured in
/// days), and a site's material rate reads the new duration, so a site in flight keeps
/// its days on the old scale and draws half as much again unless they move with it.
/// Same rounding as a new site's days: nearest day, floored at one, the quarters they
/// span. Materials owed in arrears are milli-days at the same rate, so they move too.
void rescale_site_days_to_research_books(world& w)
{
    const int q = k_construction_quarter_days;
    for (auto& [bid, b] : w.buildings) // each site alone: order cannot reach it
    {
        if (b.ticks_remaining > 0)
        {
            const int days = std::max(1, static_cast<int>(std::lround(construction_days_left(b) * 2.0 / 3.0)));
            b.days_remaining        = days;
            b.ticks_remaining       = (days + q - 1) / q;
            b.construction_progress = 0.0f;
        }
        if (b.build_arrears_milli > 0)
            b.build_arrears_milli = static_cast<int>(std::lround(b.build_arrears_milli * 2.0 / 3.0));
    }
}

bool nation_has_research_books(const nation_component& nc)
{
    if (nc.research_unbooked != 0.0 || nc.upkeep_unbooked != 0.0)
        return true;
    for (const quarterly_return& q : nc.returns)
        if (q.research != 0.0f)
            return true;
    return false;
}

/// BL-1583: an asset whose station fields are worth writing (any off its default).
bool asset_has_station_fields(const space_asset& a)
{
    return a.station != null_entity || a.station_slot != -1 || a.module != k_no_station_module
        || a.crew != 0 || a.refit_done_tick != -1;
}

/// BL-1407: a nation carries v56 book state worth writing.
bool nation_has_books(const nation_component& nc)
{
    return nc.trade_reserve != 0.0f || nc.trade_points != 0.0f || nc.refund_unbooked != 0.0f
        || !nc.returns.empty();
}

/// v57 (Ben, 2026-10-24): a building carries construction-day state worth writing.
bool building_has_construction_days(const building_component& b)
{
    return canonical_construction_days(b).any();
}

void w_corp(std::ostream& o, const legacy_corp_record& c)
{
    w_str(o, c.name);
    w_id(o, c.home_nation);
    w_enum(o, c.focus);
    w_u8(o, c.ownership); // BL-631: the retired class byte.
    w_f32(o, c.starting_capital);
    w_f32(o, c.balance);
    w_bool(o, c.is_player);
    w_bool(o, c.is_background);
    w_ids(o, c.assets);
    w_id(o, c.hq_building);
    w_f32(o, c.influence_range);
    w_bool_array(o, c.produced_ever);
    w_vec(o, c.returns, w_return); // BL-626: world_save_version 16
    w_i32(o, c.founded_year);      // BL-1099: world_save_version 27
    w_i32(o, c.origin_region);     // BL-1099: world_save_version 27
    w_f32(o, c.refund_unbooked);   // BL-1206: world_save_version 37
    w_f32(o, c.refund_opening);    // BL-1206 review: world_save_version 37
    w_f32(o, c.trade_reserve);     // BL-1266: world_save_version 46
    w_f32(o, c.trade_points);      // BL-1266: world_save_version 46
}

bool r_corp(std::istream& i, legacy_corp_record& c)
{
    // Field order is the declaration order, and BOTH of Sprint 20 wave 1's
    // additions sit in it: `ownership_class` (BL-631) immediately after `focus`,
    // `returns` (BL-626) after `produced_ever`; BL-1099's origin pair
    // (`founded_year`, `origin_region`) last, after `returns`. The write side
    // above must match this exactly.
    if (!(r_str(i, c.name) && r_id(i, c.home_nation) && r_enum(i, c.focus, max_focus)
          && r_u8(i, c.ownership) && c.ownership <= 2 // the retired class, 0..2
          && r_f32(i, c.starting_capital) && r_f32(i, c.balance) && r_bool(i, c.is_player)
          && r_bool(i, c.is_background) && r_ids(i, c.assets) && r_id(i, c.hq_building)
          && r_f32(i, c.influence_range)
          && r_bool_array(i, c.produced_ever) && r_vec(i, c.returns, r_return)
          && r_i32(i, c.founded_year) && r_i32(i, c.origin_region)
          && r_f32(i, c.refund_unbooked) && r_f32(i, c.refund_opening)
          && r_f32(i, c.trade_reserve) && r_f32(i, c.trade_points))) // BL-1266: v46
        return false;
    // BL-1266: a reserve and a points figure are finite and never negative —
    // the only values the seam and the trade pass write. Refused, never clamped.
    if (!(std::isfinite(c.trade_reserve) && c.trade_reserve >= 0.0f
          && std::isfinite(c.trade_points) && c.trade_points >= 0.0f))
        return false;
    // BL-1206: an unbooked refund is a credit awaiting its return — finite and
    // never negative; the balance it was credited onto is finite. Refused,
    // never clamped.
    if (!(std::isfinite(c.refund_unbooked) && c.refund_unbooked >= 0.0f
          && std::isfinite(c.refund_opening)))
        return false;
    // BL-626: retention is bounded by the writer, so a longer run is a corrupt
    // stream, not a longer history. Refused rather than trimmed — trimming would
    // silently pick which quarters to believe.
    // BL-1099: an origin is a region index or -1 (no origin); anything below
    // -1 is not a value the writer produces. Refused, never clamped.
    return c.returns.size() <= k_quarterly_return_retention && c.origin_region >= -1;
}

void w_convoy(std::ostream& o, const convoy_component& c)
{
    w_id(o, c.source_market);
    w_id(o, c.dest_market);
    w_enum(o, c.mode);
    w_enum(o, c.cargo_resource);
    w_f32(o, c.cargo_qty);
    w_f32(o, c.progress);
    w_f32(o, c.speed);
    w_id(o, c.corp);
    w_bool(o, c.arrived);
    w_u32(o, c.id);
    w_bool(o, c.held);
    w_f32(o, c.cost_paid);
    w_id(o, c.origin_tile); // BL-1195: world_save_version 42 (the lane follows the legs)
    w_id(o, c.port_a);      // BL-1195: world_save_version 42
    w_id(o, c.port_b);      // BL-1195: world_save_version 42
}

bool r_convoy(std::istream& i, convoy_component& c)
{
    return r_id(i, c.source_market) && r_id(i, c.dest_market) && r_enum(i, c.mode, max_convoy)
        && r_enum(i, c.cargo_resource, max_resource) && r_f32(i, c.cargo_qty)
        && r_f32(i, c.progress) && r_f32(i, c.speed) && r_id(i, c.corp) && r_bool(i, c.arrived)
        && r_u32(i, c.id) && r_bool(i, c.held) && r_f32(i, c.cost_paid)
        && r_id(i, c.origin_tile) && r_id(i, c.port_a) && r_id(i, c.port_b); // BL-1195: v42
}

void w_route(std::ostream& o, const trade_route& t)
{
    w_id(o, t.body_a);
    w_id(o, t.body_b);
    w_id(o, t.corp);
    w_int(o, t.last_tick);
    w_int(o, t.convoy_count);
}

bool r_route(std::istream& i, trade_route& t)
{
    return r_id(i, t.body_a) && r_id(i, t.body_b) && r_id(i, t.corp) && r_int(i, t.last_tick)
        && r_int(i, t.convoy_count);
}

// --- manual trades (BL-1266, world_save_version 46) -------------------------
// One record in `standing_trade`'s declaration order. The reader refuses what
// the writer cannot produce: a zero id, a non-finite or non-positive points
// figure. Cross-references (owner, markets) are checked once the whole world
// has been read, in `read_world_snapshot`.
void w_trade(std::ostream& o, const standing_trade& t)
{
    w_u32(o, t.id);
    w_id(o, t.owner);
    w_enum(o, t.resource);
    w_id(o, t.from_market);
    w_id(o, t.to_market);
    w_f32(o, t.points);
}

bool r_trade(std::istream& i, standing_trade& t)
{
    return r_u32(i, t.id) && r_id(i, t.owner) && r_enum(i, t.resource, max_resource)
        && r_id(i, t.from_market) && r_id(i, t.to_market) && r_f32(i, t.points)
        && t.id != 0 && std::isfinite(t.points) && t.points > 0.0f
        && t.points <= 1.0e6f; // corp_command.hpp's max_trade_points: the seam's own bound
}

// --- the exchange record (BL-685) ------------------------------------------
// One row, in the declaration order of `exchange_record` (components.hpp). The
// two counterparty ids are written as plain ids because `null_entity` is a
// LEGAL value on either side here and means the market itself, not an absent
// field — the reader must not treat it as a defect.
void w_exchange(std::ostream& o, const exchange_record& e)
{
    w_int(o, e.tick);
    w_id(o, e.market);
    w_enum(o, e.resource);
    w_f32(o, e.quantity);
    w_f32(o, e.unit_price);
    w_id(o, e.seller);
    w_id(o, e.buyer);
    w_u8(o, e.side);     // NR-1021: world_save_version 46
    w_u16(o, e.parties); // NR-1021: world_save_version 46
}

bool r_exchange(std::istream& i, exchange_record& e)
{
    return r_int(i, e.tick) && r_id(i, e.market) && r_enum(i, e.resource, max_resource)
        && r_f32(i, e.quantity) && r_f32(i, e.unit_price) && r_id(i, e.seller)
        && r_id(i, e.buyer) && r_u8(i, e.side) && r_u16(i, e.parties)
        && e.side <= 1 && e.parties >= 1;
}

void w_quote(std::ostream& o, const procurement_quote& q)
{
    w_u32(o, q.id);
    w_id(o, q.buyer);
    w_id(o, q.supplier);
    w_id(o, q.body);
    w_id(o, q.delivery_body);
    w_enum(o, q.resource);
    w_f32(o, q.quantity);
    w_f32(o, q.unit_price);
    w_i32(o, q.lead_time_ticks);
    w_f32(o, q.freight_cost);
}

bool r_quote(std::istream& i, procurement_quote& q)
{
    return r_u32(i, q.id) && r_id(i, q.buyer) && r_id(i, q.supplier) && r_id(i, q.body)
        && r_id(i, q.delivery_body) && r_enum(i, q.resource, max_resource)
        && r_f32(i, q.quantity) && r_f32(i, q.unit_price) && r_i32(i, q.lead_time_ticks)
        && r_f32(i, q.freight_cost);
}

void w_contract(std::ostream& o, const procurement_contract& c)
{
    w_u32(o, c.id);
    w_id(o, c.buyer);
    w_id(o, c.supplier);
    w_id(o, c.body);
    w_enum(o, c.resource);
    w_id(o, c.delivery_body);
    w_f32(o, c.quantity);
    w_f32(o, c.unit_price);
    w_i32(o, c.lead_time_ticks);
    w_i32(o, c.ticks_elapsed);
    w_f32(o, c.deposit_paid);
    w_f32(o, c.freight_cost);
}

bool r_contract(std::istream& i, procurement_contract& c)
{
    return r_u32(i, c.id) && r_id(i, c.buyer) && r_id(i, c.supplier) && r_id(i, c.body)
        && r_enum(i, c.resource, max_resource) && r_id(i, c.delivery_body)
        && r_f32(i, c.quantity) && r_f32(i, c.unit_price) && r_i32(i, c.lead_time_ticks)
        && r_i32(i, c.ticks_elapsed) && r_f32(i, c.deposit_paid) && r_f32(i, c.freight_cost);
}

void w_condition(std::ostream& o, const condition& c)
{
    w_enum(o, c.subject);
    w_enum(o, c.comparator);
    w_f32(o, c.operand);
    w_enum(o, c.resource);
    w_enum(o, c.structure);
    w_str(o, c.key);
    w_u32(o, c.province); // BL-570 (format v5): province_held's qualifier
}

bool r_condition(std::istream& i, condition& c)
{
    return r_enum(i, c.subject, max_cond_subj) && r_enum(i, c.comparator, max_cond_cmp)
        && r_f32(i, c.operand) && r_enum(i, c.resource, max_resource)
        && r_enum(i, c.structure, max_building) && r_str(i, c.key)
        && r_u32(i, c.province); // BL-570 (format v5): not range-gated here, exactly
                                 // like c.resource/c.structure are gated but a raw
                                 // province id is not — province_holder_for (province.cpp)
                                 // is already the authoritative existence check, and it is
                                 // safe over every uint32 including no_province and a stale
                                 // id from a partition that has since been regenerated.
}

void w_condition_set(std::ostream& o, const condition_set& cs) { w_vec(o, cs.all, w_condition); }
bool r_condition_set(std::istream& i, condition_set& cs) { return r_vec(i, cs.all, r_condition); }

void w_law(std::ostream& o, const law& l)
{
    w_str(o, l.id);
    w_str(o, l.name);
    w_condition_set(o, l.conditions);
    w_enum(o, l.effect);
    w_bool(o, l.enacted);
    w_id(o, l.enacting_nation);
    w_f32(o, l.rate);
    w_int(o, l.scope_resource);
}

bool r_law(std::istream& i, law& l)
{
    return r_str(i, l.id) && r_str(i, l.name) && r_condition_set(i, l.conditions)
        && r_enum(i, l.effect, max_law_effect) && r_bool(i, l.enacted)
        && r_id(i, l.enacting_nation) && r_f32(i, l.rate) && r_int(i, l.scope_resource);
}

// --- Nation tech state (BL-1273, format v47) ---------------------------------
//
// One record per nation: the pool (milli-RP, int64), the held set and the
// queue. The held set is written as the node count it was written under, then
// that many bits packed into 32-bit words, so a store that APPENDS nodes (the
// store is append-only: gen_tech_tree_table.js) still reads an older bitset —
// the new tail reads unheld. A store that REMOVES nodes re-points every index and
// bumps the version instead (BL-1712, v99: the game refuses an older save). Refused whole, never repaired: a count past this
// build's tree, a set bit past the count, a negative pool, a queue entry
// outside the tree, a duplicate queue entry, a queued node already held, and
// both sides of a pick-one pair held or queued together — every one of them a
// state `enqueue_node` and `flow_research_queue` can never produce.
//
// THE LAYOUT (Ben, 2026-12-28: Signal & Orbit merged into Markets): the count's high half
// names the order the indices were written under. Layout 0 is the tree before the merge;
// its six removed research nodes are dropped and every index after them moves down, so an
// older save keeps the technologies it still has. Layout 1 is the tree before the quest
// trim (Ben, 2026-12-28: five quests), and its six cut quests go the same way.
// The conscript techs were appended to it (its count is the most it ever held).
constexpr uint32_t k_tech_layout = 2;
/// Each older layout, by number: its node count, and the indices the NEXT layout dropped.
struct tech_layout_step
{
    uint32_t count;
    std::array<uint32_t, 6> gone;
};
constexpr tech_layout_step k_tech_layouts[k_tech_layout] = {
    {138, {34, 35, 36, 37, 38, 41}},
    {135, {45, 56, 76, 89, 125, 131}},
};
// Removing nodes again needs another step here.
static_assert(io::dg::node_count == 129, "the tree changed size: appended nodes need only this figure, removed ones a layout step");

/// The node count an index written under @p layout may run to.
int tech_layout_limit(uint32_t layout)
{
    return layout < k_tech_layout ? static_cast<int>(k_tech_layouts[layout].count) : io::dg::node_count;
}

/// This build's index of @p layout's node @p n, or -1 for a removed one.
int from_tech_layout(uint32_t layout, uint32_t n)
{
    for (; layout < k_tech_layout; ++layout)
    {
        uint32_t down = 0;
        for (const uint32_t g : k_tech_layouts[layout].gone)
        {
            if (g == n)
                return -1;
            down += g < n ? 1 : 0;
        }
        n -= down;
    }
    return static_cast<int>(n);
}

/// An older layout's queue in this build's indices: removed nodes go, and so does an entry whose
/// requirements are now neither held nor queued ahead of it.
void requeue_from_layout(uint32_t layout, const std::bitset<io::dg::node_count>& held, std::vector<uint16_t>& queue)
{
    std::bitset<io::dg::node_count> have = held;
    std::vector<uint16_t> kept;
    for (const uint16_t old : queue)
    {
        const int n = from_tech_layout(layout, old);
        if (n < 0 || n >= io::dg::node_count)
            continue;
        const io::dg::node& nd = io::dg::nodes[static_cast<std::size_t>(n)];
        bool met = true;
        for (int g = 0; g < nd.group_count && met; ++g)
        {
            bool any = false;
            for (const std::int16_t m : nd.groups[static_cast<std::size_t>(g)])
                any = any || (m >= 0 && have.test(static_cast<std::size_t>(m)));
            met = any;
        }
        if (!met)
            continue;
        have.set(static_cast<std::size_t>(n));
        kept.push_back(static_cast<uint16_t>(n));
    }
    queue = std::move(kept);
}

void w_nation_tech(std::ostream& o, const nation_tech_state& t)
{
    w_i64(o, t.pool_milli);
    const uint32_t count = static_cast<uint32_t>(io::dg::node_count);
    w_u32(o, count | (k_tech_layout << 16));
    for (uint32_t i = 0; i < count; i += 32)
    {
        uint32_t word = 0;
        for (uint32_t b = 0; b < 32 && i + b < count; ++b)
            if (t.held.test(i + b))
                word |= (1u << b);
        w_u32(o, word);
    }
    w_vec(o, t.queue, [](std::ostream& s, const uint16_t& n) { w_u16(s, n); });
}

bool r_nation_tech(std::istream& i, nation_tech_state& t, uint32_t& layout)
{
    uint32_t count = 0;
    if (!(r_i64(i, t.pool_milli) && r_u32(i, count)))
        return false;
    if (t.pool_milli < 0)
        return false;
    layout = count >> 16;
    count &= 0xFFFFu;
    if (layout > k_tech_layout)
        return false;
    const uint32_t limit = static_cast<uint32_t>(tech_layout_limit(layout));
    if (count > limit)
        return false;
    t.held.reset();
    for (uint32_t base = 0; base < count; base += 32)
    {
        uint32_t word = 0;
        if (!r_u32(i, word))
            return false;
        for (uint32_t b = 0; b < 32; ++b)
        {
            if ((word & (1u << b)) == 0)
                continue;
            if (base + b >= count)
                return false; // a bit past the written count: corrupt
            const int n = from_tech_layout(layout, base + b);
            if (n >= 0)
                t.held.set(static_cast<std::size_t>(n));
        }
    }
    if (!r_vec(i, t.queue, [](std::istream& s, uint16_t& n) { return r_u16(s, n); }))
        return false;
    if (layout != k_tech_layout)
    {
        for (const uint16_t n : t.queue)
            if (n >= limit)
                return false;
        requeue_from_layout(layout, t.held, t.queue);
    }
    std::bitset<io::dg::node_count> queued;
    for (const uint16_t n : t.queue)
    {
        if (n >= static_cast<uint16_t>(io::dg::node_count))
            return false; // outside the tree
        if (queued.test(n) || t.held.test(n))
            return false; // queued twice, or queued while already held
        queued.set(n);
    }
    for (int n = 0; n < io::dg::node_count; ++n)
    {
        const int ex = io::dg::nodes[static_cast<std::size_t>(n)].excludes;
        if (ex < 0)
            continue;
        const bool a = t.held.test(static_cast<std::size_t>(n)) || queued.test(static_cast<std::size_t>(n));
        const bool b = t.held.test(static_cast<std::size_t>(ex)) || queued.test(static_cast<std::size_t>(ex));
        if (a && b)
            return false; // both sides of a pick-one pair
    }
    return true;
}

// --- Battles (BL-536 reverses world.hpp's "NOT SERIALISED, deliberately") ----
//
// `rng_state` and `stream_seed` are the fields that make this worth doing at
// all: restored, a battle CONTINUES on the stream it was fighting on; dropped,
// a load would silently re-roll the fight. Ben's 2026-08-22 call.

void w_stack_entry(std::ostream& o, const army_stack_entry& e)
{
    w_u16(o, e.type_id);
    w_enum(o, e.cls);
    w_int(o, e.count);
    w_int(o, e.type_power_mod);
}

bool r_stack_entry(std::istream& i, army_stack_entry& e)
{
    return r_u16(i, e.type_id) && r_enum(i, e.cls, max_unit_class) && r_int(i, e.count)
        && r_int(i, e.type_power_mod);
}

void w_doctrine(std::ostream& o, const doctrine_row& d)
{
    w_int(o, d.frontal_bonus);
    w_int(o, d.flank_fragility);
    w_int(o, d.mountain_penalty);
    w_enum(o, d.stance);
}

bool r_doctrine(std::istream& i, doctrine_row& d)
{
    return r_int(i, d.frontal_bonus) && r_int(i, d.flank_fragility)
        && r_int(i, d.mountain_penalty) && r_enum(i, d.stance, max_stance);
}

void w_battle_round(std::ostream& o, const campaign_battle_round& r)
{
    w_int(o, r.round);
    w_int(o, r.attacker_power);
    w_int(o, r.defender_power);
    w_enum(o, r.round_winner);
    w_int(o, r.attacker_strength_permille);
    w_int(o, r.defender_strength_permille);
}

bool r_battle_round(std::istream& i, campaign_battle_round& r)
{
    return r_int(i, r.round) && r_int(i, r.attacker_power) && r_int(i, r.defender_power)
        && r_enum(i, r.round_winner, max_battle_res)
        && r_int(i, r.attacker_strength_permille) && r_int(i, r.defender_strength_permille);
}

void w_battle_state(std::ostream& o, const campaign_battle_state& s)
{
    w_vec(o, s.attacker, w_stack_entry);
    w_vec(o, s.defender, w_stack_entry);
    w_doctrine(o, s.attacker_doctrine);
    w_doctrine(o, s.defender_doctrine);
    w_enum(o, s.terrain_sub);
    w_enum(o, s.terrain_cov);
    w_u8(o, s.terrain_density);
    w_enum(o, s.terrain_lf);
    w_enum(o, s.battle_season);
    w_int(o, s.attacker_supply);
    w_int(o, s.defender_supply);
    w_int(o, s.attacker_strength_permille);
    w_int(o, s.defender_strength_permille);
    w_u64(o, s.rng_state);
    w_u64(o, s.stream_seed);
    w_int(o, s.rounds_fought);
    w_enum(o, s.end);
    w_vec(o, s.rounds, w_battle_round);
}

bool r_battle_state(std::istream& i, campaign_battle_state& s)
{
    return r_vec(i, s.attacker, r_stack_entry) && r_vec(i, s.defender, r_stack_entry)
        && r_doctrine(i, s.attacker_doctrine) && r_doctrine(i, s.defender_doctrine)
        && r_enum(i, s.terrain_sub, max_substrate) && r_enum(i, s.terrain_cov, max_cover)
        && r_u8(i, s.terrain_density) && r_enum(i, s.terrain_lf, max_landform)
        && r_enum(i, s.battle_season, max_season) && r_int(i, s.attacker_supply)
        && r_int(i, s.defender_supply) && r_int(i, s.attacker_strength_permille)
        && r_int(i, s.defender_strength_permille) && r_u64(i, s.rng_state)
        && r_u64(i, s.stream_seed) && r_int(i, s.rounds_fought)
        && r_enum(i, s.end, max_battle_end) && r_vec(i, s.rounds, r_battle_round);
}

void w_battle(std::ostream& o, const active_battle& b)
{
    w_u32(o, b.province);
    w_id(o, b.attacker);
    w_id(o, b.defender);
    w_ids(o, b.attacker_units);
    w_ids(o, b.defender_units);
    w_battle_state(o, b.state);
    w_enum(o, b.withdraw_requested);
    // BL-1145 review: world_save_version 30. Since v63 the slot carries the battle's
    // identity, the defended tile, which is also its ground.
    w_id(o, b.tile);
}

bool r_battle(std::istream& i, active_battle& b)
{
    if (!(r_u32(i, b.province) && r_id(i, b.attacker) && r_id(i, b.defender)
          && r_ids(i, b.attacker_units) && r_ids(i, b.defender_units)
          && r_battle_state(i, b.state) && r_enum(i, b.withdraw_requested, max_withdraw)
          && r_id(i, b.ground_tile)))
        return false;
    // The identity tile (v63). A pre-v63 battle, keyed by province, converts to its
    // ground tile; one with none to its province id, the province's lowest member
    // tile (BL-515). The ground and the identity are one tile from here on.
    b.tile = (b.ground_tile != null_entity) ? b.ground_tile : static_cast<entity_id>(b.province);
    b.ground_tile = b.tile;
    // The priced withdrawal is RETIRED (Ben, 2026-11-27): a request pending in an older
    // save is dropped; nothing honours it.
    b.withdraw_requested = withdrawing_side::none;
    return true;
}

// ---------------------------------------------------------------------------
// Entity-keyed component stores
// ---------------------------------------------------------------------------
// Written as a count then (id, value) pairs, IN ASCENDING ID ORDER. The stores
// are `unordered_map`s whose iteration order is not itself trusted anywhere in
// the project (see world::state_hash, which sorts for the same reason), so the
// sort is what makes two snapshots of structurally-identical worlds byte-equal.
// It costs one vector of ids per store and buys a diffable file.

template <class V, class F>
void w_store(std::ostream& o, const std::unordered_map<entity_id, V>& m, F write_val)
{
    std::vector<entity_id> ids;
    ids.reserve(m.size());
    for (const auto& kv : m)
        ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());

    w_count(o, ids.size());
    for (const entity_id id : ids)
    {
        w_id(o, id);
        write_val(o, m.at(id));
    }
}

template <class V, class F>
bool r_store(std::istream& i, std::unordered_map<entity_id, V>& m, F read_val)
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
        V v{};
        if (!read_val(i, v))
            return false;
        m.emplace(id, std::move(v));
    }
    return true;
}

/// An `unordered_map<entity_id, entity_id>` -- `tile_to_nation`,
/// `population_centre_tile`. Same ascending-id rule as `w_store`.
void w_id_store(std::ostream& o, const std::unordered_map<entity_id, entity_id>& m)
{
    w_store(o, m, [](std::ostream& s, const entity_id& v) { w_id(s, v); });
}

bool r_id_store(std::istream& i, std::unordered_map<entity_id, entity_id>& m)
{
    return r_store(i, m, [](std::istream& s, entity_id& v) { return r_id(s, v); });
}

// --- Pair-keyed maps --------------------------------------------------------
// `std::map`, so already in sorted order: `w_map` writes them as stored.

void w_id_pair(std::ostream& o, const std::pair<entity_id, entity_id>& k)
{
    w_id(o, k.first);
    w_id(o, k.second);
}

bool r_id_pair(std::istream& i, std::pair<entity_id, entity_id>& k)
{
    return r_id(i, k.first) && r_id(i, k.second);
}

/// BL-1533: the sightings the stream carries: a nation's, of a ship the stream writes (one
/// whose owner is a nation). Ascending, as the set is.
std::vector<std::pair<entity_id, entity_id>> saved_sightings(const world& w)
{
    std::vector<std::pair<entity_id, entity_id>> v;
    for (const auto& k : w.sea_sightings)
    {
        const auto sit = w.ships.find(k.second);
        if (w.nations.count(k.first) != 0 && sit != w.ships.end() && w.nations.count(sit->second.owner) != 0)
            v.push_back(k);
    }
    return v;
}

/// BL-1431: the magazines the stream carries: a live nation's, not all zero, each count in
/// range. Ascending, as the map is. No live path leaves an entry this drops: `stock_missiles`
/// proves a live nation and the 64 cap, a strike erases an all-zero magazine, and
/// `eliminate_nation` erases an ended nation's. The filter stays as a guard.
std::vector<entity_id> saved_missile_magazines(const world& w)
{
    std::vector<entity_id> v;
    for (const auto& [nid, mag] : w.missile_magazines)
    {
        const auto nit = w.nations.find(nid);
        if (nit == w.nations.end() || nit->second.ended)
            continue;
        bool any = false, ok = true;
        for (const int32_t c : mag)
        {
            any = any || c > 0;
            ok  = ok && c >= 0 && c <= k_missile_magazine_cap;
        }
        if (any && ok)
            v.push_back(nid);
    }
    return v;
}

/// BL-1431: the interceptor stocks the stream carries: a nation's air defence unit's, in range.
///
/// NO LIVE PATH LEAVES AN ENTRY THIS FILTER DROPS, so a save never silently changes
/// state_hash (BL-1431 review). A stock is only ever written by `stock_interceptors`, whose
/// check proves an owned, manned air defence unit and a count within 1..24; a strike erases
/// it at zero. Every site that erases a unit calls `forget_air_unit` (which erases the stock)
/// or is `disband_orphaned_units`, which erases it too; embarking goes through `forget_air_unit`.
/// A refit keeps the land class (`refit_check`), and an owner that stops being a nation
/// orphans the unit, which the same disband removes. The filter stays as a guard.
std::vector<entity_id> saved_interceptor_stocks(const world& w)
{
    std::vector<entity_id> v;
    for (const auto& [uid, c] : w.interceptor_stocks)
    {
        const auto uit = w.units.find(uid);
        if (uit != w.units.end() && w.nations.count(uit->second.owner) != 0
            && unit_land_class(uit->second) == land_class::air_defence && c >= 1 && c <= k_interceptor_cap)
            v.push_back(uid);
    }
    return v;
}

// BL-1706 (v97): a war's own join requests, join refusals and separate peace
// offers, each in its table's key order.
std::vector<std::pair<entity_id, const join_request*>> war_join_requests_of(const world& w, const war_key_t& key)
{
    std::vector<std::pair<entity_id, const join_request*>> out;
    for (const auto& [k, q] : w.join_requests)
        if (k.first == key)
            out.emplace_back(k.second, &q);
    return out;
}

std::vector<std::pair<entity_id, int32_t>> war_join_refusals_of(const world& w, const war_key_t& key)
{
    std::vector<std::pair<entity_id, int32_t>> out;
    for (const auto& [k, t] : w.join_refusals)
        if (k.first == key)
            out.emplace_back(k.second, t);
    return out;
}

std::vector<std::pair<entity_id, const peace_offer*>> war_separate_offers_of(const world& w, const war_record& r)
{
    std::vector<std::pair<entity_id, const peace_offer*>> out;
    for (const auto& [k, o] : w.separate_peace_offers)
    {
        const int s = war_side(r, k.first);
        if (s >= 0 && k.first != r.declarer && k.first != r.defender && k.second == war_leader(r, 1 - s))
            out.emplace_back(k.first, &o);
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------

void clear_derived_state(world& w)
{
    // Pure caches. Each is a function of what the snapshot DOES carry, so the
    // stream stays free of anything two sides could disagree about.
    w.body_tile_index.clear();
    w.nation_touch_slot.p.reset(); // who touches whom: read off the owners just loaded
    w.astar_cost_cache.clear();
    w.logistics_flood_fields.clear();
    w.leg_flood_fields.clear(); // BL-1186: the leg-confined floods, same footing
    w.flood_rewarm_keys.clear();     // the rewarm lists, same footing
    w.leg_flood_rewarm_keys.clear();
    w.leg_path_cache.clear();
    w.lane_path_cache.clear();   // BL-1505: the warring lanes, same footing
    w.lane_flood_fields.clear();
    w.lane_cache_wars.clear();
    w.body_port_tiles.clear();
    w.rail_networks.clear(); // BL-1255: the rail network, same footing
    w.lp_route_slot.p.reset(); // BL-1843: the bill's step tables and tick routes, same footing
    w.body_reach_cost.clear();
    w.lp_anchor_fields.clear(); // BL-1117: the nearest-anchor field, same footing
    w.lp_sea_fields.clear();    // BL-1396: a port's sea field, same footing
    w.power_grid_of_province.clear(); // BL-1230: the power grid, same footing
    w.power_grid_built = false;
    w.fronts_cache = front_cache{}; // BL-1427: rebuilt from the territory on the next re-anchor
    bump_logistics_cache_generation(w); // BL-1195: view-only stamp, never serialised

    // The market index carries its own staleness stamps; zeroing them is what
    // makes the next `market_for_tile` rebuild rather than trust an empty index.
    w.body_market_index.clear();
    w.body_folded_index.clear(); // BL-1125: rebuilt with the market index
    w.body_market_sig.clear();   // BL-1125: likewise
    w.body_route_index.clear();  // BL-1125: the catchment raster, rebuilt on first read
    w.body_market_index_count  = 0;
    w.body_market_index_cursor = 0; // not an id: the allocator cursor at build (BL-1079)

    // BL-1050's per-body centre index, on the same terms: a pure function of
    // `population_centres` + `population_centre_tile`, both of which the
    // snapshot DOES carry, so it is rebuilt rather than written.
    w.body_centre_index.clear();
    w.body_centre_index_count  = 0;
    w.body_centre_index_cursor = 0; // not an id: the allocator cursor at build

    // Observability, not state: the chat feed and the harness read this ring.
    // A loaded campaign starts with an empty decision log rather than a
    // resurrected one, which is honest -- those decisions were taken in a
    // session that has ended.
    w.ai_decisions.entries.clear();
    w.ai_decisions.next  = 0;
    w.ai_decisions.total = 0;

    // BL-1296: this tick's state ledger is transient (world.hpp): a loaded
    // campaign opens with none, and the next tick's funding gate writes it.
    w.state_ledger.clear();
    w.trade_landed_this_tick.clear();
    w.trade_charges_this_tick.clear();

    // Mirrored from the sim loop each frame by app; the envelope carries the
    // authoritative tick.
    w.current_day_tick  = 0;
    w.current_econ_tick = 0;
}

/// The one writer body. @p version is the stream's version word AND the tile record's
/// shape (BL-1340): `world_save_version` for a real save,
/// `k_world_save_version_pre_road_edges` for the verification-only producer of a pre-edge
/// stream. Nothing else differs — v52 is today's stream with yesterday's tile record.
void write_world_snapshot_at(const world& w, std::ostream& out, uint32_t version,
                             const std::map<entity_id, legacy_corp_record>* corps = nullptr)
{
    w_u32(out, world_save_magic);
    w_u32(out, version);
    // BL-1422: a stream before the kit goods carries every per-resource array 49 wide;
    // BL-1436: a v74/v75 stream, before airframes, 54 wide.
    const bio::scoped_array_width kit_width(resource_count, world_stream_resource_width(version));

    // --- well-known entities, the belt, and the allocator cursor -------------
    w_id(out, w.player_entity);
    w_id(out, w.star_body);
    w_id(out, w.home_body);
    w_f32(out, w.belt.inner_radius_au);
    w_f32(out, w.belt.outer_radius_au);
    w_u32(out, w.next_entity_id());
    w_u32(out, w.next_convoy_id);
    w_u32(out, w.next_trade_id); // BL-1266 (v46): the retired order book's id slot
    w_u32(out, w.next_procurement_id);
    // BL-1101 (format v26): the world's own recipe band, one byte. Written
    // here with the other top-level scalars because it is one — a verdict the
    // Industrialisation fold reached once, not live tick state — and read back
    // by `app::load_game_from` so a save opens on the band its history earned.
    w_enum(out, w.campaign_band);

    // --- component stores ---------------------------------------------------
    w_store(out, w.bodies, w_body);
    w_store(out, w.tiles, [version](std::ostream& o, const tile_component& t) {
        w_tile_v(o, t, version);
    });
    w_store(out, w.buildings, w_building);
    w_store(out, w.stockpiles, w_stockpile);
    w_store(out, w.markets, w_market);
    w_store(out, w.units, w_unit);
    w_store(out, w.population_centres, w_popcentre);
    w_id_store(out, w.population_centre_tile);
    w_store(out, w.population_centre_name,
            [](std::ostream& s, const std::string& v) { w_str(s, v); });
    // BL-612 (format v11): sparse per-tile land use — the urban footprints
    // generation stamps under population centres, plus whatever play mutates.
    w_store(out, w.land_use, [](std::ostream& s, const land_use_component& v) {
        w_int(s, static_cast<int>(v.use));
    });
    w_store(out, w.nations, w_nation);
    // Sprint N3 T2 (format v3): the persistent weight map, directly after the
    // nations it keys on. A `std::map`, so `w_map` writes it ascending as held.
    w_map(out, w.nation_budgets, [](std::ostream& s, const entity_id& k) { w_id(s, k); },
          w_nation_budget);
    w_id_store(out, w.tile_to_nation);
    // BL-1407 (v56): no corporation store. A PRE-v56 stream (the verification
    // writers only) carries the given records, ascending id, or an empty store.
    if (version <= k_world_save_version_pre_books)
    {
        w_count(out, corps != nullptr ? corps->size() : 0);
        if (corps != nullptr)
            for (const auto& [cid, c] : *corps)
            {
                w_id(out, cid);
                w_corp(out, c);
            }
    }

    // --- pair-keyed economy tables ------------------------------------------
    // BL-1265 (v46): the corporation pools (BL-1003) retired — every good is
    // on a market's shelf, written with the markets above.
    w_map(out, w.workforce_supply_overrides, w_id_pair,
          [](std::ostream& s, const float& v) { w_f32(s, v); });
    // BL-546: `corp_reputation` (one float per pair) became `sentiment` (two,
    // Access and Trust). The map is written in the same place and the same
    // shape — a pair key, then its value — so the only layout change is the
    // second float, and world_save_version 2 is what refuses to read a v1
    // snapshot's single-float records as this.
    // BL-1432 (v68): Alarm rides a trailing section, so this record keeps its shape.
    // A v67-or-older stream has no form for an Alarm-only row (Access and Trust both
    // zero would read as a stored neutral row), so an old-version write leaves those
    // rows out; from v68 every row is written here and its Alarm follows at the end.
    if (version >= k_world_save_version_alarm)
        w_map(out, w.sentiment.pairs, w_id_pair,
              [](std::ostream& s, const sentiment_value& v) { w_f32(s, v.access); w_f32(s, v.trust); });
    else
    {
        std::map<std::pair<entity_id, entity_id>, sentiment_value> old_rows;
        for (const auto& [k, v] : w.sentiment.pairs)
            if (v.access != 0.0f || v.trust != 0.0f)
                old_rows.emplace(k, v);
        w_map(out, old_rows, w_id_pair,
              [](std::ostream& s, const sentiment_value& v) { w_f32(s, v.access); w_f32(s, v.trust); });
    }

    // --- logistics ----------------------------------------------------------
    w_vec(out, w.convoys, w_convoy);
    w_vec(out, w.trade_routes, w_route);
    w_map(out, w.body_last_glimpse_tick, [](std::ostream& s, const entity_id& k) { w_id(s, k); },
          [](std::ostream& s, const int& v) { w_int(s, v); });

    // --- manual trades and procurement --------------------------------------
    // BL-1265 (v46): the order book retired; its slot carries the manual trades.
    w_vec(out, w.trades, w_trade);
    w_vec(out, w.procurement_quotes, w_quote);
    w_vec(out, w.procurement_contracts, w_contract);
    // BL-1418 (v70): the retired corp-keyed embargo store keeps its slot as an
    // empty store; the embargoes themselves ride the trailing section.
    w_count(out, 0);

    // --- stance (BL-448) ----------------------------------------------------
    // Written in the sets' own sorted order, which is why they need no re-sort
    // on the way back in.
    w_id_pair_set(out, w.corp_hostile_pairs);
    w_id_pair_set(out, w.corp_friend_pairs);
    w_id_pair_set(out, w.corp_friend_offers);

    // --- research and law ---------------------------------------------------
    // BL-1273 (v47): each nation's tech state, ascending as held (std::map). It
    // replaces the per-corp `earned_techs` set and the order-bearing
    // `corp_modifiers` list (NR-1022), both retired with the four tech gates.
    w_map(out, w.nation_tech, [](std::ostream& s, const entity_id& k) { w_id(s, k); },
          w_nation_tech);
    w_vec(out, w.laws, w_law);

    // --- battles ------------------------------------------------------------
    // In `world::battles`' own order, which is kept sorted by
    // (province, attacker, defender). Preserving it is the point: that ordering
    // is where order-independence is recovered from the unordered containers
    // battles are discovered from.
    w_vec(out, w.battles, w_battle);

    // --- the history log + province partition, as one embedded stream --------
    // `write_history_log` already writes both (BL-466 appended provinces as its
    // trailing section). Calling it nests a complete IOHL stream inside this one,
    // magic and all, rather than defining those bytes a second time (NR-512).
    write_history_log(w, out);

    // --- the province holder (BL-569), APPENDED after the embedded stream ----
    // NOT part of the province partition's own section (province.hpp's
    // write_province_section / read_province_section): the partition is
    // generation output and stays fixed, while the holder is live state, so
    // it gets its own trailing section, gated by world_save_version alone,
    // rather than riding inside the partition's own magic-guarded format.
    // Placed AFTER write_history_log so read_province_section (called once,
    // at a fixed point inside read_history_log) still reads exactly its own
    // magic-prefixed section and returns before ever reaching these bytes —
    // it only reads a "clean end of stream" as the pre-BL-466 case, and there
    // is a well-formed section here, so that path is not the one taken.
    w_ids(out, w.province_holder);

    // --- the exchange record (BL-685), the v19 trailing section --------------
    // Same shape as the two sections above: live tick state, its own section.
    //
    // The RING'S CURSORS travel with the rows and are not derivable from them.
    // `entries` is the raw ring, so once it has wrapped its vector order is no
    // longer chronological — `next` is the only thing that says where the oldest
    // row sits, and a load that reset it to 0 would hand every reader the
    // history rotated. `total` is the lifetime count, which the retained rows
    // cannot reconstruct once the ring has dropped its first row.
    //
    // Written in the ring's STORED sequence, not re-ordered oldest-first, for
    // the reason the order book is written as stored: the stored sequence is
    // itself the state, and canonicalising it here would make write(read(x))
    // differ from x for a wrapped ring.
    w_vec(out, w.exchanges.entries, w_exchange);
    w_u32(out, static_cast<uint32_t>(w.exchanges.next));
    w_u64(out, static_cast<uint64_t>(w.exchanges.total));

    // BL-1125 (world_save_version 29): the fold map -- every market folded at
    // generation, by old id, with its body, centre and absorber. ROUTING STATE:
    // `market_for_tile` reads it every tick, and it cannot be derived from the
    // standing markets. A `std::map`, written ascending as held.
    w_map(out, w.folded_markets, [](std::ostream& s, const entity_id& k) { w_id(s, k); },
          [](std::ostream& s, const folded_market& f) {
              w_id(s, f.body);
              w_id(s, f.centre_tile);
              w_id(s, f.into);
          });

    // BL-1265 (v46): the held opening stock (BL-1217 D5, v39) retired — the
    // opening stock is on the shelves before the first tick.

    // BL-1296 (world_save_version 48): STATE INDUSTRY, its own trailing section.
    // Each nation holding state buildings, ascending id, with its
    // `state_assets` in STORED order (the order the funding gate spends in, so
    // the sequence is state); then every building the gate idled this tick,
    // ascending id. A trailing section rather than a field in the nation and
    // building records, so a v47 stream — which ends before it — still reads,
    // as a world with no state industry (read_world_snapshot).
    {
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.state_assets.empty())
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            w_id(out, nid);
            w_ids(out, w.nations.at(nid).state_assets);
        }
        std::vector<entity_id> idle;
        for (const auto& [bid, b] : w.buildings)
            if (b.state_idle)
                idle.push_back(bid);
        std::sort(idle.begin(), idle.end());
        w_ids(out, idle);
    }

    // BL-1255 (world_save_version 49): RAILWAYS, their own trailing section after
    // state industry. The track field — (tile, owner) ascending by tile, as the
    // std::map holds it — then every convoy riding a rail route, in `w.convoys`
    // order, as (id, boarding station, alighting station); then the owners whose
    // track the funding gate idled this tick (`rail_idle`), ascending. A trailing section, so
    // a v48 (and v47) stream — which ends before it — still reads, as a world with
    // no rail. The stations themselves are ordinary buildings in the building store.
    {
        w_u32(out, static_cast<uint32_t>(w.rail_track.size()));
        for (const auto& [tile, owner] : w.rail_track)
        {
            w_id(out, tile);
            w_id(out, owner);
        }
        uint32_t riding = 0;
        for (const convoy_component& cv : w.convoys)
            if (cv.station_a != null_entity || cv.station_b != null_entity)
                ++riding;
        w_u32(out, riding);
        for (const convoy_component& cv : w.convoys)
        {
            if (cv.station_a == null_entity && cv.station_b == null_entity)
                continue;
            w_u32(out, cv.id);
            w_id(out, cv.station_a);
            w_id(out, cv.station_b);
        }
        // The fix round: the owners whose track is idle (unfunded upkeep), ascending.
        w_ids(out, std::vector<entity_id>(w.rail_idle.begin(), w.rail_idle.end()));
    }

    // BL-1309 (world_save_version 50): THE LOGISTIC POINT SHARE RULES, a trailing
    // section after rail -- every nation that has SET one, ascending id, as (id,
    // state, champion, other). A nation with no rule shares by the mechanical
    // default and writes nothing. A v49 (and older) stream ends before it.
    {
        std::vector<entity_id> ruled;
        for (const auto& [nid, nc] : w.nations)
            if (nc.lp_shares.set)
                ruled.push_back(nid);
        std::sort(ruled.begin(), ruled.end());
        w_u32(out, static_cast<uint32_t>(ruled.size()));
        for (const entity_id nid : ruled)
        {
            w_id(out, nid);
            for (const float f : w.nations.at(nid).lp_shares.share)
                w_f32(out, f);
        }
    }

    // BL-1327 (world_save_version 51): SPACE ASSETS, a trailing section after
    // the share rules -- every asset, ascending id as the std::map holds it,
    // field by field. A world that never launched writes one empty count. A v50
    // (and older) stream ends before it.
    {
        w_u32(out, static_cast<uint32_t>(w.space_assets.size()));
        for (const auto& [aid, a] : w.space_assets)
        {
            w_id(out, aid);
            w_id(out, a.owner);
            w_enum(out, a.cls);
            w_id(out, a.dest.body);
            w_enum(out, a.dest.slot);
            w_enum(out, a.state);
            w_i32(out, a.launch_tick);
            w_i32(out, a.arrival_tick);
            w_f32(out, a.upkeep);
            w_i32(out, a.unpaid_quarters);
            w_f32(out, a.launch_cost);
        }
    }

    // BL-1335 (world_save_version 52): TAXES AND DISCONTENT, a trailing section
    // after the space assets -- every nation whose (tier, Discontent) differs
    // from the opening default, ascending id, as (id, u8 tier, f32 discontent).
    // A world where no nation has moved writes one empty count. A v51 (and
    // older) stream ends before it.
    {
        std::vector<entity_id> moved;
        for (const auto& [nid, nc] : w.nations)
            if (nc.tax_tier != k_default_tax_tier || nc.discontent != 0.0f)
                moved.push_back(nid);
        std::sort(moved.begin(), moved.end());
        w_u32(out, static_cast<uint32_t>(moved.size()));
        for (const entity_id nid : moved)
        {
            const nation_component& nc = w.nations.at(nid);
            w_id(out, nid);
            w_u8(out, static_cast<uint8_t>(nc.tax_tier));
            w_f32(out, nc.discontent);
        }
    }

    // BL-1335 review (v52, same layout — unreleased): the TAX each filed
    // quarterly return booked, so a reloaded firm's returns still telescope.
    // Kept out of the return record so v51 stays a strict prefix: every
    // corporation with any taxed return, ascending id, as (id, u32 n = its
    // return count, n x f32 in filed order). Nobody taxed: one empty count.
    // BL-1407: a corporation half, so PRE-v56 only (v56 keeps a nation's taxes
    // in its books, below).
    if (version <= k_world_save_version_pre_books)
    {
        static const std::map<entity_id, legacy_corp_record> no_corps;
        const std::map<entity_id, legacy_corp_record>& cs = corps != nullptr ? *corps : no_corps;
        std::vector<entity_id> taxed;
        for (const auto& [cid, cc] : cs)
            for (const quarterly_return& q : cc.returns)
                if (q.taxes != 0.0f) { taxed.push_back(cid); break; }
        w_u32(out, static_cast<uint32_t>(taxed.size()));
        for (const entity_id cid : taxed)
        {
            const std::vector<quarterly_return>& rs = cs.at(cid).returns;
            w_id(out, cid);
            w_u32(out, static_cast<uint32_t>(rs.size()));
            for (const quarterly_return& q : rs)
                w_f32(out, q.taxes);
        }
    }

    // BL-1337 (world_save_version 54): the EXACT NETS. `quarterly_return::net`
    // is a double; the record's f32 slot carries it rounded, which is exact on
    // almost every row and short by up to an ULP of the larger balance where a
    // balance crossed zero. Every corporation with any such row, ascending id,
    // as (id, u32 n = its return count, n x f64 in filed order). None: one
    // empty count. A v52 (and older) stream ends before it.
    //
    // GATED ON THE VERSION BEING WRITTEN (integration of sprints 55 and 56): the
    // reader consumes this section only at `world_save_version`, so a stream written
    // AT AN OLDER VERSION - which `write_world_snapshot_pre_road_edges` does, to give
    // BL-1340's migration a real v52 stream to read - must end before it, exactly as
    // the comment above says. Unconditional, it appended bytes no reader would eat.
    // BL-1404: v54 and later (the majors' v55 section follows it).
    // BL-1407: a corporation section, so v54 and v55 only.
    if (version > k_world_save_version_pre_net && version <= k_world_save_version_pre_books)
    {
        static const std::map<entity_id, legacy_corp_record> no_corps;
        const std::map<entity_id, legacy_corp_record>& cs = corps != nullptr ? *corps : no_corps;
        std::vector<entity_id> inexact;
        for (const auto& [cid, cc] : cs)
            for (const quarterly_return& q : cc.returns)
                if (static_cast<double>(static_cast<float>(q.net)) != q.net)
                {
                    inexact.push_back(cid);
                    break;
                }
        w_u32(out, static_cast<uint32_t>(inexact.size()));
        for (const entity_id cid : inexact)
        {
            const std::vector<quarterly_return>& rs = cs.at(cid).returns;
            w_id(out, cid);
            w_u32(out, static_cast<uint32_t>(rs.size()));
            for (const quarterly_return& q : rs)
                w_f64(out, q.net);
        }
    }

    // BL-1404 (world_save_version 55): THE MAJORS, a saved fact. Every nation
    // whose `is_major` is set, ascending id, as (u32 count, count x id). A world
    // with no major writes one empty count. A v54 (and older) stream ends before
    // it, and is read with the majors derived from its champions.
    if (version >= k_world_save_version_pre_books) // v55 and v56
    {
        std::vector<entity_id> majors;
        for (const auto& [nid, nc] : w.nations)
            if (nc.is_major)
                majors.push_back(nid);
        std::sort(majors.begin(), majors.end());
        w_u32(out, static_cast<uint32_t>(majors.size()));
        for (const entity_id nid : majors)
            w_id(out, nid);
    }

    // BL-1407 (world_save_version 56): THE NATION BOOKS, the last section. Every
    // nation with any book state, ascending id, as (id, f32 trade_reserve, f32
    // trade_points, f32 refund_unbooked, f32 refund_opening, u32 n, then n rows
    // of `w_return`, then n x f32 taxes, then n x f64 exact nets, filed order).
    if (version >= k_world_save_version_pre_days)
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : w.nations)
            if (nation_has_books(nc))
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id nid : ids)
        {
            const nation_component& nc = w.nations.at(nid);
            w_id(out, nid);
            w_f32(out, nc.trade_reserve);
            w_f32(out, nc.trade_points);
            w_f32(out, nc.refund_unbooked);
            w_f32(out, nc.refund_opening);
            w_vec(out, nc.returns, w_return);
            for (const quarterly_return& q : nc.returns)
                w_f32(out, q.taxes);
            for (const quarterly_return& q : nc.returns)
                w_f64(out, q.net);
        }
    }

    // world_save_version 57 (Ben, 2026-10-24; PRODUCTION.md § Construction is
    // measured in days): THE CONSTRUCTION DAYS, the last section. The world's one
    // cursor, then every building holding any construction-day state, ascending
    // id, as (id, days_remaining, build_rate_permille, build_paid_days,
    // build_day_milli, completion_day, output_share_permille, milli-days of
    // materials owed, credits paid at placement (f32) — Ben, 2026-10-25). A v56 stream ends
    // before it and is read with its days derived from its ticks.
    if (version >= k_world_save_version_pre_combat)
    {
        w_i32(out, w.construction_quarter_day);
        std::vector<entity_id> ids;
        for (const auto& [bid, b] : w.buildings)
            if (building_has_construction_days(b))
                ids.push_back(bid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id bid : ids)
        {
            // The state AS READ (`canonical_construction_days`) — a writer that set
            // a site's ticks only has its days derived, a complete building carries
            // no site state — so the reader's span check always holds and the
            // loaded world hashes as this one does.
            const construction_day_state cd = canonical_construction_days(w.buildings.at(bid));
            w_id(out, bid);
            w_i32(out, cd.days);
            w_i32(out, cd.rate);
            w_i32(out, cd.paid);
            w_i32(out, cd.milli);
            w_i32(out, cd.completion_day);
            w_i32(out, cd.share);
            w_i32(out, cd.arrears); // Ben, 2026-10-25: milli-days of materials owed
            w_f32(out, cd.credit);  // Ben, 2026-10-25: credits paid at placement
        }
    }

    // world_save_version 58 (BL-1421): THE UNIT COMBAT STATE. Every unit, ascending
    // id, as (id, establishment, readiness, morale). A v57 stream ends before it and is
    // read with full readiness and morale.
    if (version >= k_world_save_version_pre_muster)
    {
        std::vector<entity_id> ids;
        ids.reserve(w.units.size());
        for (const auto& [uid, u] : w.units)
            ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
        {
            const unit_component& u = w.units.at(uid);
            w_id(out, uid);
            w_i32(out, u.establishment);
            w_i32(out, u.readiness_permille);
            w_i32(out, u.morale_permille);
        }
    }

    // world_save_version 59 (BL-1435): THE MUSTER QUEUE — next_muster_id, then every
    // order in issue order.
    if (version >= k_world_save_version_pre_obsolete)
    {
        w_u32(out, w.next_muster_id);
        w_u32(out, static_cast<uint32_t>(w.musters.size()));
        for (const muster_order& m : w.musters)
        {
            w_u32(out, m.id);
            w_id(out, m.base);
            w_id(out, m.owner);
            w_u16(out, m.unit_type);
            w_i32(out, m.days_total);
            w_i32(out, m.days_remaining);
        }
    }

    // world_save_version 60 (BL-1437): THE OBSOLETE-ROW FLIPS — every nation holding
    // any, ascending id, as (id, count, rows).
    if (version >= k_world_save_version_pre_refit)
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.roster_obsolete_flips.empty())
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id nid : ids)
        {
            const std::vector<uint16_t>& v = w.nations.at(nid).roster_obsolete_flips;
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(v.size()));
            for (const uint16_t r : v) w_u16(out, r);
        }
    }

    // world_save_version 61 (Ben, 2026-10-27): THE REFITS — every refitting unit,
    // ascending id, as (id, target row, days left).
    if (version >= k_world_save_version_pre_fronts)
    {
        std::vector<entity_id> ids;
        for (const auto& [uid, u] : w.units)
            if (unit_refitting(u))
                ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
        {
            const unit_component& u = w.units.at(uid);
            w_id(out, uid);
            w_u16(out, u.refit_type);
            w_i32(out, u.refit_days);
        }
    }

    // world_save_version 62 (BL-1427, fronts): THE FRONTS — every unit with a front,
    // ascending id, as (id, key); then every stored front order in its (nation, key)
    // order, as (nation, key, u8 order).
    if (version >= k_world_save_version_pre_tile)
    {
        std::vector<entity_id> ids;
        for (const auto& [uid, u] : w.units)
            if (u.front != null_entity)
                ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
        {
            w_id(out, uid);
            w_id(out, w.units.at(uid).front);
        }
        w_u32(out, static_cast<uint32_t>(w.front_orders.size()));
        for (const front_order_entry& e : w.front_orders)
        {
            w_id(out, e.nation);
            w_id(out, e.key);
            w_u8(out, static_cast<uint8_t>(e.order));
        }
    }

    // world_save_version 63 (BL-1443, tile contact): THE ATTACKING STACKS — each
    // battle's, in battle order, as (count, ids ascending).
    if (version >= k_world_save_version_pre_designs)
    {
        w_u32(out, static_cast<uint32_t>(w.battles.size()));
        for (const active_battle& b : w.battles)
            w_ids(out, b.attacking_units);
    }

    // world_save_version 64 (BL-1434, unit designs): THE DESIGNS, the last section —
    // nations with a non-base design (id, n, n ids); units off base kit (id, kit,
    // refit kit); muster orders off base kit (order id, kit). Only deviations.
    if (version >= k_world_save_version_pre_air)
    {
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.unit_design_kit.empty())
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            const std::vector<uint16_t>& v = w.nations.at(nid).unit_design_kit;
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(v.size()));
            for (const uint16_t id : v) w_u16(out, id);
        }

        std::vector<entity_id> uids;
        for (const auto& [uid, u] : w.units)
            if (!u.kit.is_base() || !u.refit_kit.is_base())
                uids.push_back(uid);
        std::sort(uids.begin(), uids.end());
        w_u32(out, static_cast<uint32_t>(uids.size()));
        for (const entity_id uid : uids)
        {
            const unit_component& u = w.units.at(uid);
            w_id(out, uid);
            for (const uint8_t v : u.kit.fit) w_u8(out, v);
            for (const uint8_t v : u.refit_kit.fit) w_u8(out, v);
        }

        uint32_t musters = 0;
        for (const muster_order& m : w.musters)
            musters += m.kit.is_base() ? 0u : 1u;
        w_u32(out, musters);
        for (const muster_order& m : w.musters)
        {
            if (m.kit.is_base())
                continue;
            w_u32(out, m.id);
            for (const uint8_t v : m.kit.fit) w_u8(out, v);
        }
    }

    // world_save_version 65 (BL-1449, air combat): THE AIR, the last section — the
    // wings, the superiority map, the reveal set, the hit bank, the air designs and
    // every building off full condition. Every container is ordered or sorted here.
    // PRUNED ON WRITE (BL-1449 fix round): a record naming a unit, nation or building
    // the world no longer holds is never written — every erase path forgets its air
    // records too (world::forget_air_unit), and this is the second guard, so a save
    // taken between an erase and the next tick still loads under the strict reader.
    if (version > k_world_save_version_pre_air) // v65 on (was `== world_save_version`; BL-1453)
    {
        const auto wing_ok = [&](const air_wing& wg) {
            return w.nations.count(wg.owner) != 0 && w.buildings.count(wg.airbase) != 0;
        };
        uint32_t live_wings = 0;
        for (const auto& [wid, wg] : w.wings)
            live_wings += wing_ok(wg) ? 1u : 0u;
        w_u32(out, live_wings);
        for (const auto& [wid, wg] : w.wings)
        {
            if (!wing_ok(wg))
                continue;
            w_id(out, wid);
            w_id(out, wg.owner);
            w_id(out, wg.airbase);
            w_u16(out, wg.type);
            w_i32(out, wg.hp_ppm);
            w_i32(out, wg.morale_permille);
            w_i32(out, wg.supply_factor_permille);
            w_i32(out, wg.muster_days);
            for (const uint8_t v : wg.kit.fit) w_u8(out, v);
            w_u8(out, static_cast<uint8_t>(wg.mission));
            w_u32(out, static_cast<uint32_t>(wg.provinces.size()));
            for (const uint32_t p : wg.provinces) w_u32(out, p);
        }

        uint32_t n_sup = 0;
        for (const auto& [key, v] : w.air_superiority)
            n_sup += (v > 0 && w.nations.count(key.second) != 0) ? 1u : 0u;
        w_u32(out, n_sup);
        for (const auto& [key, v] : w.air_superiority)
        {
            if (!(v > 0 && w.nations.count(key.second) != 0))
                continue;
            w_u32(out, key.first);
            w_id(out, key.second);
            w_i32(out, v);
        }

        uint32_t n_rev = 0;
        for (const auto& [viewer, unit] : w.air_revealed)
            n_rev += (w.nations.count(viewer) != 0 && w.units.count(unit) != 0) ? 1u : 0u;
        w_u32(out, n_rev);
        for (const auto& [viewer, unit] : w.air_revealed)
        {
            if (!(w.nations.count(viewer) != 0 && w.units.count(unit) != 0))
                continue;
            w_id(out, viewer);
            w_id(out, unit);
        }

        uint32_t n_bank = 0;
        for (const auto& [uid, bank] : w.air_hit_bank)
            n_bank += w.units.count(uid) != 0 ? 1u : 0u;
        w_u32(out, n_bank);
        for (const auto& [uid, bank] : w.air_hit_bank)
        {
            if (w.units.count(uid) == 0)
                continue;
            w_id(out, uid);
            w_i32(out, bank.first);
            w_i32(out, bank.second);
        }

        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.air_design_kit.empty())
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            const std::vector<uint16_t>& v = w.nations.at(nid).air_design_kit;
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(v.size()));
            for (const uint16_t id : v) w_u16(out, id);
        }

        std::vector<entity_id> bids;
        for (const auto& [bid, bc] : w.buildings)
            if (bc.condition_permille != 1000)
                bids.push_back(bid);
        std::sort(bids.begin(), bids.end());
        w_u32(out, static_cast<uint32_t>(bids.size()));
        for (const entity_id bid : bids)
        {
            w_id(out, bid);
            w_i32(out, w.buildings.at(bid).condition_permille);
        }
    }

    // world_save_version 66 (BL-1452, carried supplies): THE STOCKS, after the air —
    // every unit off full (or with a starvation carry), ascending id, as (id, food,
    // ammunition, equipment, carry). Only deviations.
    if (version > k_world_save_version_pre_supplies) // v66 on
    {
        std::vector<entity_id> uids;
        for (const auto& [uid, u] : w.units)
            if (!unit_supplies_full(u))
                uids.push_back(uid);
        std::sort(uids.begin(), uids.end());
        w_u32(out, static_cast<uint32_t>(uids.size()));
        for (const entity_id uid : uids)
        {
            const unit_component& u = w.units.at(uid);
            w_id(out, uid);
            w_i32(out, u.food_permille);
            w_i32(out, u.ammo_permille);
            w_i32(out, u.equipment_permille);
            w_i32(out, u.starvation_carry);
            w_i32(out, u.food_remainder);
            w_i32(out, u.ammo_remainder);
            w_i32(out, u.equipment_remainder);
            w_i32(out, u.lp_share_permille);
        }
    }

    // world_save_version 67 (BL-1453): THE BATTLE STATE OF LAND RECON AND THE CARRY,
    // the last section, after the stocks. First every unit off
    // its defaults, ascending id, as (id, readiness carry, men carry, tile_since_day);
    // then a u32 battle count and, per battle in `w.battles` order, the attacker's recon
    // stock (i32 milli-points).
    if (version >= k_world_save_version_battle_carry)
    {
        std::vector<entity_id> ids;
        for (const auto& [uid, u] : w.units)
            if (u.battle_ready_carry != 0 || u.battle_hp_carry != 0 || u.tile_since_day != -1)
                ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
        {
            const unit_component& u = w.units.at(uid);
            w_id(out, uid);
            w_i32(out, u.battle_ready_carry);
            w_i32(out, u.battle_hp_carry);
            w_i32(out, u.tile_since_day);
        }
        w_u32(out, static_cast<uint32_t>(w.battles.size()));
        for (const active_battle& b : w.battles)
            w_i32(out, b.attacker_recon_milli);
    }

    // world_save_version 68 (BL-1432 / BL-1458): ALARM AND THE EMITTERS' GATHERED
    // CONDUCT, the last section, after the battle carry. Alarm only where it is not
    // zero, in the sentiment map's own (sorted) order; then the pending queue in queue
    // order, the trade landed since the last fold and the last fold's trading pairs.
    if (version >= k_world_save_version_alarm)
    {
        uint32_t alarmed = 0;
        for (const auto& [k, v] : w.sentiment.pairs)
            if (v.alarm != 0.0f)
                ++alarmed;
        w_u32(out, alarmed);
        for (const auto& [k, v] : w.sentiment.pairs)
            if (v.alarm != 0.0f)
            {
                w_id(out, k.first);
                w_id(out, k.second);
                w_f32(out, v.alarm);
            }
        w_u32(out, static_cast<uint32_t>(w.sentiment_pending.size()));
        for (const sentiment_event& e : w.sentiment_pending)
        {
            w_id(out, e.observer);
            w_id(out, e.subject);
            w_u8(out, static_cast<uint8_t>(e.kind));
            w_f32(out, e.magnitude); // the alarm scale is not saved: the fold restamps it
        }
        w_u32(out, static_cast<uint32_t>(w.sentiment_trade_landed.size()));
        for (const auto& [k, v] : w.sentiment_trade_landed)
        {
            w_id(out, k.first);
            w_id(out, k.second);
            w_f32(out, v);
        }
        w_u32(out, static_cast<uint32_t>(w.sentiment_trade_streaks.size()));
        for (const auto& [k, st] : w.sentiment_trade_streaks)
        {
            w_id(out, k.first);
            w_id(out, k.second);
            w_u8(out, st.traded);
            w_u8(out, st.idle);
            w_u8(out, st.armed ? 1u : 0u);
        }
    }

    // world_save_version 69 (BL-1459, BL-1428): THE WARS, the last section. Every
    // table is an ordered map or an append-ordered vector, so the stream is in a
    // fixed order without a sort here.
    if (version >= k_world_save_version_war)
    {
        const auto w_provs = [&out](const std::vector<uint32_t>& v) {
            w_u32(out, static_cast<uint32_t>(v.size()));
            for (const uint32_t p : v)
                w_u32(out, p);
        };
        w_u32(out, static_cast<uint32_t>(w.wars.size()));
        for (const auto& [key, r] : w.wars)
        {
            w_id(out, r.declarer);
            w_id(out, r.defender);
            w_u8(out, r.answered ? 1u : 0u);
            w_i32(out, r.opened_tick);
            w_i32(out, r.opened_day);
            w_i64(out, r.declarer_men_lost);
            w_i64(out, r.defender_men_lost);
            w_f32(out, r.declarer_exhaustion);
            w_f32(out, r.defender_exhaustion);
            w_f32(out, r.declarer_field_days);
            w_f32(out, r.defender_field_days);
            w_provs(r.declarer_goals);
            w_provs(r.defender_goals);
            if (world_stream_has_war_joiners(version)) // BL-1706 (v97): the sides
            {
                w_i64(out, r.departed_men_lost[0]);
                w_i64(out, r.departed_men_lost[1]);
                w_u32(out, static_cast<uint32_t>(r.joiners.size()));
                for (const war_member& m : r.joiners)
                {
                    w_id(out, m.nation);
                    w_u8(out, m.side);
                    w_provs(m.goals);
                    w_i64(out, m.men_lost);
                    w_f32(out, m.exhaustion);
                    w_f32(out, m.field_days);
                    w_i32(out, m.joined_tick);
                }
                const auto reqs = war_join_requests_of(w, key);
                w_u32(out, static_cast<uint32_t>(reqs.size()));
                for (const auto& [asker, q] : reqs)
                {
                    w_id(out, asker);
                    w_u8(out, q->side);
                    w_provs(q->goals);
                    w_i32(out, q->tick);
                }
                const auto refs = war_join_refusals_of(w, key);
                w_u32(out, static_cast<uint32_t>(refs.size()));
                for (const auto& [asker, tick] : refs)
                {
                    w_id(out, asker);
                    w_i32(out, tick);
                }
                const auto seps = war_separate_offers_of(w, r);
                w_u32(out, static_cast<uint32_t>(seps.size()));
                for (const auto& [joiner, o] : seps)
                {
                    w_id(out, joiner);
                    w_id(out, o->offerer);
                    w_i32(out, o->offered_tick);
                    w_u8(out, static_cast<uint8_t>(o->terms.kind));
                    w_id(out, o->terms.gainer);
                    w_provs(o->terms.provinces);
                }
            }
        }
        w_u32(out, static_cast<uint32_t>(w.truces.size()));
        for (const auto& [pair, expiry] : w.truces)
        {
            w_id(out, pair.first);
            w_id(out, pair.second);
            w_i32(out, expiry);
        }
        w_u32(out, static_cast<uint32_t>(w.peace_offers.size()));
        for (const auto& [key, o] : w.peace_offers)
        {
            w_id(out, key.first);
            w_id(out, key.second);
            w_id(out, o.offerer);
            w_i32(out, o.offered_tick);
            w_u8(out, static_cast<uint8_t>(o.terms.kind));
            w_id(out, o.terms.gainer);
            w_provs(o.terms.provinces);
        }
        w_u32(out, static_cast<uint32_t>(w.war_history.size()));
        for (const war_history_entry& h : w.war_history)
        {
            w_id(out, h.declarer);
            w_id(out, h.defender);
            w_i32(out, h.opened_tick);
            w_i32(out, h.closed_tick);
            w_u8(out, static_cast<uint8_t>(h.end));
            w_id(out, h.gainer);
            w_i32(out, h.final_score);
            w_provs(h.ceded);
        }
        w_u32(out, static_cast<uint32_t>(w.province_cessions.size()));
        for (const province_cession& c : w.province_cessions)
        {
            w_id(out, c.from);
            w_id(out, c.to);
            w_u32(out, c.province);
            w_i32(out, c.tick);
        }
        w_u32(out, static_cast<uint32_t>(w.war_exhaustion_residual.size()));
        for (const auto& [nation, v] : w.war_exhaustion_residual)
        {
            w_id(out, nation);
            w_f32(out, v);
        }
    }

    // world_save_version 70 (BL-1418): THE EMBARGOES, the last section — every
    // (author, embargoed) pair, ascending as the set holds them.
    if (version >= k_world_save_version_embargo)
        w_id_pair_set(out, w.nation_embargoes);

    // world_save_version 71 (BL-1460): THE GENERATION CAPITALS, the last section —
    // every nation, ascending id, as (nation, generation capital tile).
    if (version >= k_world_save_version_gen_capital)
    {
        std::vector<entity_id> nids;
        nids.reserve(w.nations.size());
        for (const auto& [nid, nc] : w.nations) { (void)nc; nids.push_back(nid); }
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            w_id(out, nid);
            w_id(out, w.nations.at(nid).generation_capital_tile);
        }
    }

    // world_save_version 72 (BL-1463, recruits): THE RECRUIT POOLS AND THE HEAD CARRY,
    // the last section, after the generation capitals (v71). Every nation holding
    // recruits, ascending id, as (id, land pool, air pool); then every population centre
    // carrying heads, ascending id, as (id, carry). Only deviations.
    if (version >= k_world_save_version_recruits)
    {
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (nc.land_recruits != 0 || nc.air_recruits != 0)
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            const nation_component& nc = w.nations.at(nid);
            w_id(out, nid);
            w_i32(out, nc.land_recruits);
            w_i32(out, nc.air_recruits);
        }
        std::vector<entity_id> cids;
        for (const auto& [cid, pc] : w.population_centres)
            if (pc.recruit_heads_taken != 0)
                cids.push_back(cid);
        std::sort(cids.begin(), cids.end());
        w_u32(out, static_cast<uint32_t>(cids.size()));
        for (const entity_id cid : cids)
        {
            w_id(out, cid);
            w_i32(out, w.population_centres.at(cid).recruit_heads_taken);
        }
    }

    // world_save_version 73 (Ben, 2026-11-02, ports make sea recruits): THE SEA POOLS,
    // the last section, after the recruits (v72). Every nation holding sea recruits,
    // ascending id, as (id, sea pool). Only deviations.
    if (version >= k_world_save_version_sea_recruits)
    {
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (nc.sea_recruits != 0)
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            w_id(out, nid);
            w_i32(out, w.nations.at(nid).sea_recruits);
        }
    }

    // world_save_version 75 (BL-1480, NR-1120): THE PEACE REFUSALS, the last section,
    // after the sea pools (v73). Every refused offer still on record, ascending
    // (offerer, receiver), as (offerer, receiver, refusal tick).
    if (version >= k_world_save_version_refusals)
    {
        w_u32(out, static_cast<uint32_t>(w.peace_refusals.size()));
        for (const auto& [key, tick] : w.peace_refusals)
        {
            w_id(out, key.first);
            w_id(out, key.second);
            w_i32(out, tick);
        }
    }

    // world_save_version 77 (BL-1470): THE SENTIMENT PROVENANCE, the last section,
    // after the refusals (v75) - each row's live shares, then the grudge seed records,
    // in the sentiment substrate's own layout so the two seams cannot drift.
    if (version >= k_world_save_version_contributors)
        write_sentiment_provenance(w.sentiment, out);

    // world_save_version 78 (BL-1502): THE OCCUPATION LAYER, after the
    // provenance. Every occupied tile ascending, as (tile, occupier).
    if (version >= k_world_save_version_occupation)
    {
        // BL-1772 (v104): the pair is (tile, rightful owner); the owner is the occupier.
        // An older stream named the occupier over the rightful owner's ground: only
        // `write_world_snapshot_pre_occupier_owns` writes one, from a world it shaped so.
        w_u32(out, static_cast<uint32_t>(w.tile_rightful_owner.size()));
        for (const auto& [tile, value] : w.tile_rightful_owner)
        {
            w_id(out, tile);
            w_id(out, value);
        }
    }

    // world_save_version 79 (BL-1504): THE DEFEND ORDERS. Every defending
    // unit ascending id, as (unit, province, post).
    if (version >= k_world_save_version_defend)
    {
        std::vector<entity_id> ids;
        for (const auto& [uid, u] : w.units)
            if (u.defend_province != no_province)
                ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
        {
            w_id(out, uid);
            w_u32(out, w.units.at(uid).defend_province);
            w_id(out, w.units.at(uid).defend_post);
        }
        // BL-1505, the same version: where each convoy of a nation at war stands, in the
        // convoys' own order, as (convoy id, tile).
        uint32_t heads = 0;
        for (const convoy_component& c : w.convoys)
            heads += c.lane_head != null_entity ? 1u : 0u;
        w_u32(out, heads);
        for (const convoy_component& c : w.convoys)
            if (c.lane_head != null_entity)
            {
                w_u32(out, c.id);
                w_id(out, c.lane_head);
            }
    }

    // world_save_version 80 (BL-1539): THE RESEARCH BOOKS (not in the naval branch's v81). What the
    // nation step debited that no return has booked, and each return's booked research.
    if (world_stream_has_research_books(version))
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : w.nations)
            if (nation_has_research_books(nc))
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id nid : ids)
        {
            const nation_component& nc = w.nations.at(nid);
            w_id(out, nid);
            w_f64(out, nc.research_unbooked);
            w_f64(out, nc.upkeep_unbooked);
            w_u32(out, static_cast<uint32_t>(nc.returns.size()));
            for (const quarterly_return& q : nc.returns)
                w_f32(out, q.research);
        }
    }

    // world_save_version 81 (BL-1430, MILITARY.md § Sea): THE SHIPS, in v81 and v88 on; after
    // the research books in a v88 stream. Every ship ascending id. NOT pruned on a lost home port, unlike a wing: a wing with no base
    // is disbanded anyway, but the upkeep pass re-homes a ship or refunds its hire, so a
    // prune here would change the game between an erase and the next quarter.
    if (world_stream_has_naval(version))
    {
        const auto ship_ok = [&](const sea_ship& s) { return w.nations.count(s.owner) != 0; };
        uint32_t live = 0;
        for (const auto& [sid, s] : w.ships)
            live += ship_ok(s) ? 1u : 0u;
        w_u32(out, live);
        for (const auto& [sid, s] : w.ships)
        {
            if (!ship_ok(s))
                continue;
            w_id(out, sid);
            w_id(out, s.owner);
            w_id(out, s.home_port);
            w_id(out, s.tile);
            w_u16(out, s.type);
            w_i32(out, s.hp_ppm);
            w_i32(out, s.morale_permille);
            w_i32(out, s.supply_factor_permille);
            w_i32(out, s.muster_days);
            w_i32(out, s.sail_bank_permille);
            w_u8(out, s.returning ? 1 : 0);
            // BL-1527: a stream from before ship designs holds base kit, whatever the ship has.
            for (const uint8_t v : s.kit.fit) w_u8(out, version >= k_world_save_version_ship_kit ? v : uint8_t{0});
            w_u8(out, static_cast<uint8_t>(s.mission));
            w_u32(out, static_cast<uint32_t>(s.provinces.size()));
            for (const uint32_t p : s.provinces) w_u32(out, p);
            w_u32(out, static_cast<uint32_t>(s.route.size()));
            for (const entity_id t : s.route) w_id(out, t);
            if (version >= k_world_save_version_ship_kit) // BL-1527
                w_u8(out, s.refitting ? 1 : 0);
            if (version >= k_world_save_version_ship_kit) // BL-1531: the landing, and who is aboard
            {
                w_id(out, s.landing_tile);
                w_i32(out, s.landing_days);
                w_u32(out, static_cast<uint32_t>(s.aboard.size()));
                // Embarking cleared the order, front, post, refit and battle carries, and a
                // unit aboard has no tile, so none of those is written.
                for (const auto& [uid, u] : s.aboard)
                {
                    w_id(out, uid);
                    w_i32(out, u.count);
                    w_u16(out, u.type);
                    w_i32(out, u.supply_factor_permille);
                    w_id(out, u.muster_base);
                    w_i32(out, u.establishment);
                    w_i32(out, u.readiness_permille);
                    w_i32(out, u.morale_permille);
                    for (const uint8_t v : u.kit.fit) w_u8(out, v);
                    w_i32(out, u.food_permille);
                    w_i32(out, u.ammo_permille);
                    w_i32(out, u.equipment_permille);
                    w_i32(out, u.starvation_carry);
                    w_i32(out, u.food_remainder);
                    w_i32(out, u.ammo_remainder);
                    w_i32(out, u.equipment_remainder);
                    w_i32(out, u.lp_share_permille);
                }
            }
        }
    }

    // world_save_version 81 (BL-1527, MILITARY.md § Sea): the live ship designs, then the closed
    // ports (BL-1530), the surf and the sightings; the growth carry follows in a v88 stream. Each designed nation ascending id; the default (base kit) is stored as nothing.
    if (world_stream_has_naval(version))
    {
        std::vector<entity_id> nids;
        for (const auto& [nid, nc] : w.nations)
            if (!nc.ship_design_kit.empty())
                nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            const std::vector<uint16_t>& v = w.nations.at(nid).ship_design_kit;
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(v.size()));
            for (const uint16_t id : v) w_u16(out, id);
        }
        // BL-1530: the ports a blockade has closed, ascending tile ids.
        w_u32(out, static_cast<uint32_t>(w.closed_ports.size()));
        for (const entity_id t : w.closed_ports) w_id(out, t);
        // BL-1531: the units in the surf, ascending id, each with its transport.
        std::vector<entity_id> surf;
        for (const auto& [uid, u] : w.units)
            if (u.landing_ship != null_entity)
                surf.push_back(uid);
        std::sort(surf.begin(), surf.end());
        w_u32(out, static_cast<uint32_t>(surf.size()));
        for (const entity_id uid : surf)
        {
            w_id(out, uid);
            w_id(out, w.units.at(uid).landing_ship);
        }
        // BL-1533: the sides' sightings, ascending (viewer, ship), closing the section.
        const std::vector<std::pair<entity_id, entity_id>> seen = saved_sightings(w);
        w_u32(out, static_cast<uint32_t>(seen.size()));
        for (const auto& [viewer, ship] : seen)
        {
            w_id(out, viewer);
            w_id(out, ship);
        }
    }

    // world_save_version 82 (POPULATION_GROWTH_RATE): THE GROWTH CARRY, after the naval
    // sections in a v88 stream. Each centre's fractional thousand heads, only where non-zero.
    if (world_stream_has_growth_carry(version))
    {
        std::vector<entity_id> cids;
        for (const auto& [cid, pc] : w.population_centres)
            if (pc.growth_carry != 0.0f)
                cids.push_back(cid);
        std::sort(cids.begin(), cids.end());
        w_u32(out, static_cast<uint32_t>(cids.size()));
        for (const entity_id cid : cids)
        {
            w_id(out, cid);
            w_f32(out, w.population_centres.at(cid).growth_carry);
        }
    }

    // world_save_version 83 (BL-1562): THE ENDED NATIONS, the last section, after the
    // v82 carry. Every ended nation, ascending id.
    if (world_stream_has_ended(version))
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : w.nations)
            if (nc.ended)
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id nid : ids)
            w_id(out, nid);
    }

    // world_save_version 89 (BL-1431, MILITARY.md § Missiles): THE MISSILES, the last
    // section, after the ended nations. The magazines, then the interceptor stocks,
    // each ascending id, only the entries the reader accepts (`saved_missile_*`).
    if (world_stream_has_missiles(version))
    {
        const auto mags = saved_missile_magazines(w);
        w_u32(out, static_cast<uint32_t>(mags.size()));
        for (const entity_id nid : mags)
        {
            w_id(out, nid);
            for (const int32_t c : w.missile_magazines.at(nid))
                w_i32(out, c);
        }
        const auto ints = saved_interceptor_stocks(w);
        w_u32(out, static_cast<uint32_t>(ints.size()));
        for (const entity_id uid : ints)
        {
            w_id(out, uid);
            w_i32(out, w.interceptor_stocks.at(uid));
        }
    }
    // The space merge (world_save_version 93): the space line's sections follow the
    // missiles, in the space line's own order. Each is gated by its predicate, so a
    // verification writer can still produce a readable space-line stream (v84..v87,
    // v90..v92) or this line's v89.
    // world_save_version 81 (BL-1583, BL-1585): THE STATIONS, the last section — the
    // station store, the assets' station fields, the templates and the astronaut pools.
    if (world_stream_has_stations(version))
    {
        w_u32(out, static_cast<uint32_t>(w.stations.size()));
        for (const auto& [sid, st] : w.stations)
        {
            w_id(out, sid);
            w_id(out, st.owner);
            w_id(out, st.core);
            w_id(out, st.node.body);
            w_enum(out, st.node.kind);
            w_u8(out, st.level);
            w_ids(out, st.slots);
        }
        uint32_t fielded = 0;
        for (const auto& [aid, a] : w.space_assets)
            fielded += asset_has_station_fields(a) ? 1u : 0u;
        w_u32(out, fielded);
        for (const auto& [aid, a] : w.space_assets)
        {
            if (!asset_has_station_fields(a))
                continue;
            w_id(out, aid);
            w_id(out, a.station);
            w_i32(out, a.station_slot);
            w_u8(out, a.module);
            w_i32(out, a.crew);
            w_i32(out, a.refit_done_tick);
        }
        w_u32(out, static_cast<uint32_t>(w.station_templates.size()));
        for (const auto& [nid, ts] : w.station_templates)
        {
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(ts.size()));
            for (const auto& [name, t] : ts)
            {
                w_str(out, name);
                w_u8(out, t.level);
                w_bytes(out, t.kinds);
            }
        }
        uint32_t crewed = 0;
        for (const auto& [nid, nc] : w.nations)
            crewed += nc.astronauts != 0 ? 1u : 0u;
        w_u32(out, crewed);
        for (const auto& [nid, nc] : w.nations) // std::map: ascending
            if (nc.astronauts != 0)
            {
                w_id(out, nid);
                w_i32(out, nc.astronauts);
            }
    }

    // world_save_version 82 (BL-1612): THE EARLY SPACE TREE, the last section - every
    // nation with Early Space progress, ascending (nation_tech is a std::map).
    if (world_stream_has_early_space(version))
    {
        uint32_t n = 0;
        for (const auto& [nid, st] : w.nation_tech)
            n += st.es_empty() ? 0u : 1u;
        w_u32(out, n);
        for (const auto& [nid, st] : w.nation_tech)
        {
            if (st.es_empty())
                continue;
            w_id(out, nid);
            const uint32_t count = static_cast<uint32_t>(io::es::node_count);
            w_u32(out, count);
            for (uint32_t i = 0; i < count; i += 32)
            {
                uint32_t word = 0;
                for (uint32_t b = 0; b < 32 && i + b < count; ++b)
                    if (st.es_held.test(i + b))
                        word |= (1u << b);
                w_u32(out, word);
            }
            w_vec(out, st.es_queue, [](std::ostream& s, const uint16_t& q) { w_u16(s, q); });
        }
    }

    // world_save_version 83 (BL-1581, BL-1586, BL-1587): THE SPACE NODES AND THE
    // PENDING ORDERS, the last section — every asset's node and role, then the
    // signal-delay queue's two words. BL-1801 (v106): signal delay is retired, so
    // the queue is gone and both words are written zero at every version.
    if (world_stream_has_space_nodes(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_assets.size()));
        for (const auto& [aid, a] : w.space_assets) // std::map: ascending
        {
            w_id(out, aid);
            w_id(out, a.node.body);
            w_enum(out, a.node.kind);
            w_u8(out, 0); // the retired satellite role (Ben, 2026-12-28)
        }
        w_u32(out, 0u); // the retired next_space_order_id
        w_u32(out, 0u); // the retired queue's count
    }
    // ===== BEGIN BL-1594 / BL-1595 (v84): THE SPACE UNITS, the last section =====
    // The designs (nation, then hull, ascending), the units (ascending id) and the
    // Fuel-depot stocks (ascending station id). All three stores are std::maps.
    if (world_stream_has_space_units(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_unit_designs.size()));
        for (const auto& [nid, ds] : w.space_unit_designs)
        {
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(ds.size()));
            for (const auto& [hull, d] : ds)
            {
                w_u8(out, hull);
                for (const uint8_t it : d)
                    w_u8(out, it);
            }
        }
        w_u32(out, static_cast<uint32_t>(w.space_units.size()));
        for (const auto& [uid, u] : w.space_units)
        {
            w_id(out, uid);
            w_id(out, u.owner);
            w_enum(out, u.hull);
            for (const uint8_t it : u.design)
                w_u8(out, it);
            w_enum(out, u.state);
            w_id(out, u.node.body);
            w_enum(out, u.node.kind);
            w_id(out, u.dest.body);
            w_enum(out, u.dest.kind);
            w_i32(out, u.days_remaining);
            w_id(out, u.station);
            w_f32(out, u.propellant);
            w_f32(out, u.cargo);
            w_f32(out, u.hull_points);
            w_i32(out, u.crew);
            w_f32(out, u.upkeep);
            w_i32(out, u.unpaid_quarters);
        }
        w_u32(out, static_cast<uint32_t>(w.station_depot_stock.size()));
        for (const auto& [sid, stock] : w.station_depot_stock)
        {
            w_id(out, sid);
            w_f32(out, stock);
        }
    }
    // ===== END BL-1594 / BL-1595 =====
    // ===== BEGIN BL-1597 (v85): THE SPACE BATTLES, the last section =====
    if (world_stream_has_space_battles(version))
    {
        w_u32(out, w.next_space_battle_id);
        w_u32(out, static_cast<uint32_t>(w.space_battles.size()));
        for (const auto& [bid, b] : w.space_battles) // std::map: ascending
        {
            w_u32(out, bid);
            w_id(out, b.node.body);
            w_enum(out, b.node.kind);
            w_enum(out, b.state);
            w_i32(out, b.opened_tick);
            w_i32(out, b.days);
            w_f32(out, b.mass_destroyed);
            for (const space_battle_side& s : b.sides)
            {
                w_id(out, s.nation);
                w_i32(out, s.units_lost);
                w_i32(out, s.crew_lost);
                w_i32(out, s.modules_lost);
                w_i32(out, s.stations_lost);
                w_f32(out, s.damage_landed);
                w_enum(out, s.end);
            }
            w_u32(out, static_cast<uint32_t>(b.withdrawing.size()));
            for (const space_battle_withdrawal& e : b.withdrawing)
            {
                w_id(out, e.unit);
                w_id(out, e.dest.body);
                w_enum(out, e.dest.kind);
            }
            w_u32(out, static_cast<uint32_t>(b.module_damage.size()));
            for (const auto& [mid, dmg] : b.module_damage)
            {
                w_id(out, mid);
                w_f32(out, dmg);
            }
        }
    }
    // ===== END BL-1597 =====
    // ===== BEGIN BL-1600 (v86): SURVEY KNOWLEDGE, the last section =====
    // Each (nation, body) record ascending: (nation, body, i32 regions_total,
    // i32 regions_mapped, regions_total x u8 prospected). BL-1798: prospecting is by
    // province now, so the region bytes are DERIVED - a mapped region reads prospected
    // when every tile of it lies in a prospected province - and the provinces
    // themselves are the v108 section's.
    if (world_stream_has_prospecting(version))
    {
        w_u32(out, static_cast<uint32_t>(w.survey_knowledge.size()));
        for (const auto& [key, k] : w.survey_knowledge)
        {
            w_id(out, key.first);
            w_id(out, key.second);
            w_i32(out, k.regions_total);
            w_i32(out, k.regions_mapped);
            const std::size_t nr = static_cast<std::size_t>(std::max(0, k.regions_total));
            std::vector<uint8_t> seen(nr, 0), all(nr, 1);
            if (const auto bit = w.bodies.find(key.second); bit != w.bodies.end() && !k.provinces.empty())
                for (const auto& [tid, tc] : w.tiles) // order-free: a per-region AND
                {
                    if (tc.body != key.second)
                        continue;
                    const int r = survey_region_of(bit->second.grid_width, bit->second.grid_height, tc.grid_x, tc.grid_y);
                    if (r < 0 || static_cast<std::size_t>(r) >= nr)
                        continue;
                    seen[static_cast<std::size_t>(r)] = 1;
                    const uint32_t pid = w.provinces.province_of(tid);
                    if (pid == 0 || !std::binary_search(k.provinces.begin(), k.provinces.end(), pid))
                        all[static_cast<std::size_t>(r)] = 0;
                }
            for (std::size_t r = 0; r < nr; ++r)
                w_u8(out, (!k.provinces.empty() && static_cast<int>(r) < k.regions_mapped && seen[r] != 0 && all[r] != 0)
                              ? uint8_t{1} : uint8_t{0});
        }
    }
    // ===== END BL-1600 =====
    // ===== BEGIN BL-1596 (v87): THE CARGO ABOARD, the last section =====
    // From v122 always empty (BL-1923: the Hauler's cargo store is retired). An older
    // stream shape, written only for verification, still carries what a harness staged.
    if (world_stream_has_space_convoys(version) && world_stream_has_rockets(version))
        w_u32(out, 0);
    else if (world_stream_has_space_convoys(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_hauls.size()));
        for (const auto& [uid, h] : w.space_hauls) // ascending
        {
            w_id(out, uid);
            w_id(out, h.owner);
            w_enum(out, h.phase);
            w_enum(out, h.cargo_res);
            w_id(out, h.src_market);
            w_u32(out, h.convoy);
            w_id(out, h.dest_market);
            w_id(out, h.target.body);
            w_enum(out, h.target.kind);
            w_id(out, h.home.body);
            w_enum(out, h.home.kind);
        }
    }
    // ===== END BL-1596 =====
    // ===== BEGIN BL-1598 (v88): DEBRIS AND THE STALL, the last section =====
    // The levels (body, u8 kind, f32), the worn assets (id, f32), the quiet battles
    // (u32 id, i32), each ascending after a u32 count.
    if (world_stream_has_debris(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_debris.size()));
        for (const auto& [node, lv] : w.space_debris) // std::map: ascending
        {
            w_id(out, node.body);
            w_enum(out, node.kind);
            w_f32(out, lv);
        }
        uint32_t worn = 0;
        for (const auto& [aid, a] : w.space_assets)
            worn += a.wear != 0.0f ? 1u : 0u;
        w_u32(out, worn);
        for (const auto& [aid, a] : w.space_assets)
            if (a.wear != 0.0f)
            {
                w_id(out, aid);
                w_f32(out, a.wear);
            }
        uint32_t quiet = 0;
        for (const auto& [bid, b] : w.space_battles)
            quiet += b.quiet_days != 0 ? 1u : 0u;
        w_u32(out, quiet);
        for (const auto& [bid, b] : w.space_battles)
            if (b.quiet_days != 0)
            {
                w_u32(out, bid);
                w_i32(out, b.quiet_days);
            }
    }
    // ===== END BL-1598 =====
    // ===== BEGIN BL-1599 (v89): THE STANDING BOMBARD ORDERS, the last section =====
    if (world_stream_has_space_bombard(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_bombard_orders.size()));
        for (const auto& [uid, o] : w.space_bombard_orders) // ascending
        {
            w_id(out, uid);
            w_enum(out, o.kind);
            w_u32(out, o.target);
        }
    }
    // ===== END BL-1599 =====
    // ===== BEGIN BL-1601 (v90): OFF-WORLD BASES AND COLONISTS, the last section =====
    if (world_stream_has_offworld_bases(version))
    {
        w_u32(out, static_cast<uint32_t>(w.offworld_bases.size()));
        for (const auto& [cid, b] : w.offworld_bases) // ascending
        {
            w_id(out, cid);
            w_i32(out, b.founded_tick);
            w_i32(out, b.unfed_quarters);
            if (world_stream_has_offworld_loss_carry(version))
                w_i32(out, b.loss_carry_milli); // BL-1642 (v95)
        }
        w_u32(out, 0); // BL-1924: the colonists aboard units, a retired store; the count stays in the shape
    }
    // ===== END BL-1601 =====
    // ===== BEGIN BL-1606 (v91): THE SPACE FIRSTS TAKEN, the last section =====
    if (world_stream_has_space_firsts(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_firsts.size()));
        for (const auto& [k, f] : w.space_firsts) // ascending kind
        {
            w_u8(out, k);
            w_id(out, f.nation);
            w_i32(out, f.day_tick);
        }
    }
    // ===== END BL-1606 =====
    // ===== BEGIN BL-1614 (v92): WHERE EACH TRANSIT LEFT FROM, the last section =====
    if (world_stream_has_transit_origin(version))
    {
        uint32_t n = 0;
        for (const auto& [aid, a] : w.space_assets)
            n += space_asset_has_transit_origin(a) ? 1u : 0u;
        w_u32(out, n);
        for (const auto& [aid, a] : w.space_assets) // ascending
            if (space_asset_has_transit_origin(a))
            {
                w_id(out, aid);
                w_id(out, a.transit_from.body);
                w_enum(out, a.transit_from.kind);
                w_i32(out, a.depart_tick);
            }
    }
    // ===== END BL-1614 =====
    // ===== BEGIN BL-1637 (v96): A PAD'S BANKED BOOST, the last section =====
    if (world_stream_has_launch_boost(version))
    {
        std::vector<entity_id> ids;
        for (const auto& [bid, b] : w.buildings)
            if (b.boost != 0.0f)
                ids.push_back(bid);
        std::sort(ids.begin(), ids.end()); // `buildings` is unordered
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id bid : ids)
        {
            w_id(out, bid);
            w_f32(out, w.buildings.at(bid).boost);
        }
    }
    // ===== END BL-1637 =====
    // ===== BEGIN BL-1708 (v98): PROVINCE NAMES, the last section =====
    if (world_stream_has_province_names(version))
    {
        std::vector<entity_id> ids;
        ids.reserve(w.province_name.size());
        for (const auto& [pid, name] : w.province_name)
            ids.push_back(pid);
        std::sort(ids.begin(), ids.end()); // `province_name` is unordered
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id pid : ids)
        {
            w_id(out, pid);
            w_str(out, w.province_name.at(pid));
        }
    }
    // ===== END BL-1708 =====
    // ===== BEGIN BL-1678 (v100): THE UNIT STOCKS, the last section =====
    if (world_stream_has_unit_stocks(version))
    {
        std::vector<std::pair<entity_id, const unit_component*>> rows;
        for (const auto& [uid, u] : w.units)
            if (!unit_stocks_bought_default(u))
                rows.emplace_back(uid, &u);
        for (const auto& [sid, sh] : w.ships)
            for (const auto& [uid, u] : sh.aboard)
                if (!unit_stocks_bought_default(u))
                    rows.emplace_back(uid, &u);
        std::sort(rows.begin(), rows.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        w_u32(out, static_cast<uint32_t>(rows.size()));
        for (const auto& [uid, up] : rows)
        {
            w_id(out, uid);
            w_i32(out, up->fuel_permille);
            w_i32(out, up->fuel_remainder);
            w_i32(out, up->food_bought_permille);
            w_i32(out, up->ammo_bought_permille);
            w_i32(out, up->equipment_bought_permille);
            w_i32(out, up->fuel_bought_permille);
            w_i32(out, up->food_owed);
            w_i32(out, up->ammo_owed);
            w_i32(out, up->equipment_owed);
            w_i32(out, up->fuel_owed);
        }
    }
    // ===== END BL-1678 =====
    // ===== BEGIN BL-1737 (v101): THE ARMY GROUPS, the last section =====
    if (world_stream_has_army_groups(version))
    {
        std::map<entity_id, std::vector<entity_id>> members; // ordered: ascending group id
        for (const auto& [uid, u] : w.units)
            if (u.army_group != null_entity && w.army_groups.count(u.army_group) != 0)
                members[u.army_group].push_back(uid);
        for (const auto& [sid, sh] : w.ships)
            for (const auto& [uid, u] : sh.aboard)
                if (u.army_group != null_entity && w.army_groups.count(u.army_group) != 0)
                    members[u.army_group].push_back(uid);
        w_u32(out, static_cast<uint32_t>(members.size()));
        for (auto& [gid, ids] : members)
        {
            std::sort(ids.begin(), ids.end());
            const army_group_component& g = w.army_groups.at(gid);
            w_id(out, gid);
            w_id(out, g.owner);
            w_u32(out, g.ordinal);
            w_u32(out, static_cast<uint32_t>(ids.size()));
            for (const entity_id uid : ids)
                w_id(out, uid);
        }
    }
    // ===== END BL-1737 =====
    // ===== BEGIN BL-1748 (v102): THE CLASS-SIZED UNITS, the last section =====
    if (world_stream_has_class_sized(version))
    {
        std::vector<entity_id> ids;
        for (const auto& [uid, u] : w.units)
            if (u.class_sized)
                ids.push_back(uid);
        for (const auto& [sid, sh] : w.ships)
            for (const auto& [uid, u] : sh.aboard)
                if (u.class_sized)
                    ids.push_back(uid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id uid : ids)
            w_id(out, uid);
    }
    // ===== END BL-1748 =====
    // ===== BEGIN BL-1749 (v103): THE SUB-UNITS AND THE DAY RECORDS, the last section =====
    if (world_stream_has_sub_units(version))
    {
        const auto w_subs = [&out](const std::vector<sub_unit_state>& v) {
            w_u8(out, static_cast<uint8_t>(v.size()));
            for (const sub_unit_state& s : v)
            {
                w_u16(out, s.elements);
                w_i32(out, s.pool);
            }
        };
        std::vector<std::pair<entity_id, const unit_component*>> held;
        for (const auto& [uid, u] : w.units)
            if (!u.sub_units.empty())
                held.emplace_back(uid, &u);
        for (const auto& [sid, sh] : w.ships)
            for (const auto& [uid, u] : sh.aboard)
                if (!u.sub_units.empty())
                    held.emplace_back(uid, &u);
        std::sort(held.begin(), held.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        w_u32(out, static_cast<uint32_t>(held.size()));
        for (const auto& [uid, u] : held)
        {
            w_id(out, uid);
            w_subs(u->sub_units);
        }
        w_u32(out, static_cast<uint32_t>(w.battles.size()));
        for (const active_battle& b : w.battles)
        {
            w_u32(out, static_cast<uint32_t>(b.days.size()));
            for (const battle_day_record& d : b.days)
            {
                w_i32(out, d.attacker_readiness);
                w_i32(out, d.defender_readiness);
                w_u8(out, d.entrenched);     // BL-1750
                w_i32(out, d.attacker_lost); // BL-1750
                w_i32(out, d.defender_lost);
                w_u32(out, static_cast<uint32_t>(d.units.size()));
                for (const battle_day_unit& du : d.units)
                {
                    w_id(out, du.unit);
                    w_u8(out, du.side);
                    w_subs(du.subs);
                }
            }
        }
    }
    // ===== END BL-1749 =====
    // ===== BEGIN THE BUILD QUEUE (v105; Ben, 2026-11-25): the last section =====
    if (world_stream_has_build_queue(version))
    {
        w_u32(out, static_cast<uint32_t>(w.build_queue.size()));
        for (const world::queued_build& q : w.build_queue)
        {
            w_id(out, q.nation);
            w_id(out, q.tile);
            w_u8(out, static_cast<uint8_t>(q.type));
            w_u8(out, static_cast<uint8_t>(q.target));
            w_u16(out, q.recipe);
            w_f32(out, q.escrow);
        }
    }
    // ===== END THE BUILD QUEUE =====

    // ===== BEGIN BL-1802 (v107): THE SPACE BOOKS, the last section =====
    // Every nation with a non-zero space part of its unbooked upkeep, ascending id.
    if (world_stream_has_space_books(version))
    {
        std::vector<entity_id> ids;
        for (const auto& [nid, nc] : w.nations)
            if (nc.space_unbooked != 0.0)
                ids.push_back(nid);
        std::sort(ids.begin(), ids.end());
        w_u32(out, static_cast<uint32_t>(ids.size()));
        for (const entity_id nid : ids)
        {
            w_id(out, nid);
            w_f64(out, w.nations.at(nid).space_unbooked);
        }
    }
    // ===== END BL-1802 =====

    // ===== BEGIN BL-1798 (v108): PROSPECTED PROVINCES, the last section =====
    // One record per survey knowledge record, in the v86 section's order:
    // (nation, body, u32 n, n x u32 province id ascending).
    if (world_stream_has_province_prospects(version))
    {
        w_u32(out, static_cast<uint32_t>(w.survey_knowledge.size()));
        for (const auto& [key, k] : w.survey_knowledge)
        {
            w_id(out, key.first);
            w_id(out, key.second);
            w_u32(out, static_cast<uint32_t>(k.provinces.size()));
            for (const uint32_t pid : k.provinces)
                w_u32(out, pid);
        }
    }
    // ===== END BL-1798 =====

    // ===== BEGIN BL-1819 (v109): SPACE DESIGN LABELS, the last section =====
    // Every nation holding a label, ascending id: (id, u32 m, m x (u8 hull, u8 obsolete, str name)).
    if (world_stream_has_design_labels(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_design_labels.size()));
        for (const auto& [nid, ls] : w.space_design_labels)
        {
            w_id(out, nid);
            w_u32(out, static_cast<uint32_t>(ls.size()));
            for (const auto& [hull, l] : ls)
            {
                w_u8(out, hull);
                w_u8(out, l.obsolete ? 1 : 0);
                w_str(out, l.name);
            }
        }
    }
    // ===== END BL-1819 =====

    // ===== BEGIN BL-1828 (v110): SPACE HULLS UNDER CONSTRUCTION, the last section =====
    if (world_stream_has_space_raises(version))
    {
        w_u32(out, static_cast<uint32_t>(w.space_raises.size()));
        for (const auto& [uid, o] : w.space_raises)
        {
            const space_unit& u = o.unit;
            w_id(out, uid);
            w_id(out, u.owner);
            w_enum(out, u.hull);
            for (const uint8_t it : u.design)
                w_u8(out, it);
            w_enum(out, u.state);
            w_id(out, u.node.body);
            w_enum(out, u.node.kind);
            w_id(out, u.station);
            w_f32(out, u.propellant);
            w_f32(out, u.hull_points);
            w_i32(out, u.crew);
            w_f32(out, u.upkeep);
            w_id(out, o.site);
            w_i32(out, o.days_left);
            w_i32(out, o.days_total);
        }
    }
    // ===== END BL-1828 =====

    // ===== BEGIN BL-1840 (v111): THE MIGRATION CARRY, the last section =====
    if (world_stream_has_migration_carry(version))
    {
        std::vector<entity_id> cids;
        for (const auto& [cid, pc] : w.population_centres)
            if (pc.migration_carry_ppb != 0)
                cids.push_back(cid);
        std::sort(cids.begin(), cids.end());
        w_u32(out, static_cast<uint32_t>(cids.size()));
        for (const entity_id cid : cids)
        {
            w_id(out, cid);
            w_u32(out, w.population_centres.at(cid).migration_carry_ppb);
        }
    }
    // ===== END BL-1840 =====

    // ===== BEGIN BL-1841 (v112): THE CARVE PRICING, the last section =====
    if (world_stream_has_carve_pricing(version))
    {
        const market_carve_pricing& cp = w.carve_pricing;
        w_id(out, cp.body);
        if (cp.body != null_entity)
        {
            // BL-1891: the stream's width, as every per-resource array (v113 widened it).
            const std::size_t width = world_stream_resource_width(version);
            w_u32(out, static_cast<uint32_t>(width));
            for (std::size_t k = 0; k < width; ++k)
                w_f32(out, cp.base_price[k]);
            w_u32(out, static_cast<uint32_t>(cp.endemics.size()));
            for (const uint8_t g : cp.endemics)
                w_u8(out, g);
            w_f32(out, cp.endemic_source_price);
            w_f32(out, cp.endemic_distance_gain);
        }
    }
    // ===== END BL-1841 =====

    // ===== BEGIN BL-1899 (v117): THE SEAT SET past the first, the last section =====
    if (world_stream_has_seats(version))
    {
        w_u32(out, static_cast<uint32_t>(w.extra_seats.size()));
        for (const entity_id s : w.extra_seats)
            w_id(out, s);
        // BL-1882 (v118): each seat past the first's own views, in seat order.
        if (world_stream_has_seat_views(version))
            for (const entity_id s : w.extra_seats)
            {
                const auto vit = w.seat_views.find(s);
                const seat_view* v = vit == w.seat_views.end() ? nullptr : &vit->second;
                w_u32(out, v ? static_cast<uint32_t>(v->survey.size()) : 0u);
                if (v)
                    for (const auto& [body, st] : v->survey)
                    {
                        w_id(out, body);
                        w_enum(out, st.phase);
                        w_int(out, st.regions_total);
                        w_int(out, st.regions_done);
                        w_int(out, st.ticks_remaining);
                    }
                w_u32(out, v ? static_cast<uint32_t>(v->glimpse_tick.size()) : 0u);
                if (v)
                    for (const auto& [body, t] : v->glimpse_tick)
                    {
                        w_id(out, body);
                        w_int(out, t);
                    }
            }
    }
    // ===== END BL-1899 =====

    // ===== BEGIN BL-1880 (v119): THE SEATS HELD BY THE RIVAL LAYER, the last section =====
    if (world_stream_has_rival_held(version))
    {
        w_u32(out, static_cast<uint32_t>(w.rival_held_seats.size()));
        for (const entity_id s : w.rival_held_seats)
            w_id(out, s);
    }
    // ===== END BL-1880 =====

    // ===== BEGIN NR-1412 (v120): THE HELD SEATS' RESEARCH QUEUES =====
    if (world_stream_has_held_research(version))
        for (const entity_id s : w.rival_held_seats)
        {
            const auto it = w.rival_held_research.find(s);
            const world::held_research empty{};
            const world::held_research& q = it != w.rival_held_research.end() ? it->second : empty;
            w_u32(out, static_cast<uint32_t>(q.queue.size()));
            for (const std::uint16_t n : q.queue)
                w_u16(out, n);
            w_u32(out, static_cast<uint32_t>(q.es_queue.size()));
            for (const std::uint16_t n : q.es_queue)
                w_u16(out, n);
        }
    // ===== END NR-1412 =====

    // ===== BEGIN BL-1885 (v121): THE QUALIFICATION SCORE =====
    if (world_stream_has_qualification_score(version))
    {
        std::vector<entity_id> nids;
        nids.reserve(w.nations.size());
        for (const auto& [nid, nc] : w.nations)
            nids.push_back(nid);
        std::sort(nids.begin(), nids.end());
        w_u32(out, static_cast<uint32_t>(nids.size()));
        for (const entity_id nid : nids)
        {
            w_id(out, nid);
            w_f32(out, w.nations.at(nid).qualification_score);
            w_f32(out, w.nations.at(nid).qualification_base);
        }
    }
    // ===== END BL-1885 =====
    // ===== BEGIN BL-1920 (v122): ROCKETS, the last section =====
    if (world_stream_has_rockets(version))
    {
        std::vector<entity_id> pads;
        for (const auto& [bid, b] : w.buildings)
            if (rocket_pad_fields_set(b))
                pads.push_back(bid);
        std::sort(pads.begin(), pads.end()); // `buildings` is unordered
        w_u32(out, static_cast<uint32_t>(pads.size()));
        for (const entity_id bid : pads)
        {
            const building_component& b = w.buildings.at(bid);
            w_id(out, bid);
            w_f32(out, b.rockets);
            w_u8(out, b.one_way_arrivals ? 1 : 0);
            w_u8(out, b.boost_method);
        }
        w_u32(out, w.next_rocket_id);
        w_u32(out, static_cast<uint32_t>(w.rocket_orders.size()));
        for (const auto& [id, o] : w.rocket_orders)
        {
            w_u32(out, id);
            w_id(out, o.nation);
            w_id(out, o.from_pad);
            w_id(out, o.to_pad);
            w_u8(out, static_cast<uint8_t>(o.resource));
            w_f32(out, o.qty);
            w_f32(out, o.sent);
        }
        w_u32(out, static_cast<uint32_t>(w.rocket_flights.size()));
        for (const auto& [id, f] : w.rocket_flights)
        {
            w_u32(out, id);
            w_id(out, f.nation);
            w_u8(out, static_cast<uint8_t>(f.kind));
            w_u8(out, static_cast<uint8_t>(f.phase));
            w_u8(out, f.one_way ? 1 : 0);
            w_id(out, f.from_pad);
            w_id(out, f.to_pad);
            w_id(out, f.from_body);
            w_id(out, f.to_body);
            w_id(out, f.node.body);
            w_u8(out, static_cast<uint8_t>(f.node.kind));
            w_id(out, f.next.body);
            w_u8(out, static_cast<uint8_t>(f.next.kind));
            w_i32(out, f.hop_days);
            w_i32(out, f.colonists);
            w_id(out, f.tile);
            w_u32(out, static_cast<uint32_t>(f.cargo.size()));
            for (const rocket_cargo& g : f.cargo)
            {
                w_u8(out, static_cast<uint8_t>(g.resource));
                w_f32(out, g.qty);
                w_id(out, g.src_market);
                w_f32(out, g.cost);
            }
        }
    }
    // ===== END BL-1920 =====
    // ===== BEGIN BL-1931 (v124): UPGRADE SITES, the last section =====
    if (world_stream_has_upgrade_sites(version))
    {
        std::vector<entity_id> sites;
        for (const auto& [bid, b] : w.buildings)
            if (upgrade_site_fields_set(b))
                sites.push_back(bid);
        std::sort(sites.begin(), sites.end()); // `buildings` is unordered
        w_u32(out, static_cast<uint32_t>(sites.size()));
        for (const entity_id bid : sites)
        {
            w_id(out, bid);
            w_id(out, w.buildings.at(bid).replaces);
            w_i32(out, w.buildings.at(bid).bill_permille);
        }
    }
    // ===== END BL-1931 =====
    // ===== BEGIN BL-1868 (v125): THE SHQ STOCKPILES, the last section =====
    if (world_stream_has_shq(version))
    {
        w_u32(out, static_cast<uint32_t>(w.shqs.size()));
        for (const auto& [mid, s] : w.shqs) // std::map: ascending site
        {
            w_id(out, mid);
            w_id(out, s.nation);
            w_u8(out, s.settled ? 1 : 0);
            std::vector<uint8_t> goods;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (s.stock[r] != 0.0f || s.target[r] != 0.0f || s.cap[r] != 0.0f || s.intake[r] != 0.0f
                    || s.drawn[r] != 0.0f || s.drawn_last[r] != 0.0f || s.limit[r] >= 0.0f)
                    goods.push_back(static_cast<uint8_t>(r));
            w_u8(out, static_cast<uint8_t>(goods.size()));
            for (const uint8_t r : goods)
            {
                w_u8(out, r);
                w_f32(out, s.stock[r]);
                w_f32(out, s.target[r]);
                w_f32(out, s.cap[r]);
                w_f32(out, s.intake[r]);
                w_f32(out, s.drawn[r]);
                w_f32(out, s.drawn_last[r]);
                w_f32(out, s.limit[r]);
            }
        }
        w_u32(out, static_cast<uint32_t>(w.shq_supply_units.size())); // BL-1940
        for (const auto& [nid, units] : w.shq_supply_units)
        {
            w_id(out, nid);
            w_u32(out, units);
        }
    }
    // ===== END BL-1868 =====
    // ===== BEGIN v128: THE ORBITAL MARKETS, the last section (Ben, 2026-12-28) =====
    if (world_stream_has_orbital(version))
    {
        w_u32(out, static_cast<uint32_t>(w.orbital_markets.size()));
        for (const auto& [body, m] : w.orbital_markets) // std::map: ascending
        {
            w_id(out, body);
            for (const resource_type g : k_orbital_goods)
            {
                const std::size_t r = static_cast<std::size_t>(g);
                for (const float v : {m.base_price[r], m.price[r], m.inventory[r], m.demand[r], m.hauler_want[r],
                                      m.supply[r]})
                    w_f32(out, v);
            }
        }
        for (const std::map<entity_id, float>* rows : {&w.station_dock_used, &w.orbital_sales})
        {
            w_u32(out, static_cast<uint32_t>(rows->size()));
            for (const auto& [id, v] : *rows)
            {
                w_id(out, id);
                w_f32(out, v);
            }
        }
        uint32_t stops = 0;
        for (const auto& [id, f] : w.rocket_flights)
            stops += rocket_flight_has_station(f) ? 1u : 0u;
        w_u32(out, stops);
        for (const auto& [id, f] : w.rocket_flights) // ascending
            if (rocket_flight_has_station(f))
            {
                w_u32(out, id);
                w_u8(out, static_cast<uint8_t>((f.to_station ? 1 : 0) | (f.relayed ? 2 : 0)));
                w_id(out, f.relay);
            }
        w_u32(out, static_cast<uint32_t>(w.rocket_holds.size()));
        for (const auto& [key, held] : w.rocket_holds) // ascending
        {
            w_id(out, std::get<0>(key));
            w_id(out, std::get<1>(key));
            w_u32(out, static_cast<uint32_t>(std::get<2>(key)));
            w_f32(out, held.left);
            w_f32(out, held.per_month);
            w_id(out, held.src_market);
        }
    }
    // ===== END v128 =====
    // ===== BEGIN v129: STATION PARTS FITTED BY THE DAY, the last section (Ben, 2026-12-29) =====
    if (world_stream_has_fit_days(version))
    {
        uint32_t n = 0;
        for (const auto& [id, a] : w.space_assets)
            n += a.fit_days > 0 ? 1u : 0u;
        w_u32(out, n);
        for (const auto& [id, a] : w.space_assets) // ascending
            if (a.fit_days > 0)
            {
                w_id(out, id);
                w_i32(out, a.fit_days);
            }
        // The conscripts, ashore and aboard, ascending: each its share of a regular's strength.
        std::map<entity_id, int32_t> levy;
        for (const auto& [uid, u] : w.units)
            if (u.conscript_permille > 0)
                levy.emplace(uid, u.conscript_permille);
        for (const auto& [sid, sh] : w.ships)
            for (const auto& [uid, u] : sh.aboard)
                if (u.conscript_permille > 0)
                    levy.emplace(uid, u.conscript_permille);
        w_u32(out, static_cast<uint32_t>(levy.size()));
        for (const auto& [uid, q] : levy)
        {
            w_id(out, uid);
            w_i32(out, q);
        }
    }
    // ===== END v129 =====
    // ===== BEGIN v130: CONSCRIPTS CALLED UP, the last section (Ben, 2026-12-31) =====
    if (world_stream_has_conscript_musters(version))
    {
        w_u32(out, static_cast<uint32_t>(w.conscript_musters.size()));
        for (const world::conscript_muster& m : w.conscript_musters) // issue order
        {
            w_id(out, m.nation);
            w_u32(out, m.province);
            w_id(out, m.tile);
            w_i32(out, m.units);
            w_i32(out, m.days);
        }
    }
    // ===== END v130 =====
    // ===== BEGIN BL-1968 (v131): THE DEED RECORD, the last section =====
    if (world_stream_has_deeds(version))
    {
        uint32_t n = 0;
        for (const auto& [nid, d] : w.nation_deeds)
            n += d.empty() ? 0 : 1;
        w_u32(out, n);
        for (const auto& [nid, d] : w.nation_deeds) // std::map: ascending nation
        {
            if (d.empty())
                continue;
            w_id(out, nid);
            w_u8(out, static_cast<uint8_t>(deed_counter_count));
            for (const uint16_t m : d.months)
                w_u16(out, m);
            w_u32(out, d.marks);
        }
    }
    // ===== END BL-1968 =====
}

void write_world_snapshot_pre_space_books(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1802): the v106 stream shape - no space-books section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_books);
}

std::size_t world_save_space_books_section_bytes(const world& w)
{
    std::size_t n = 0;
    for (const auto& [nid, nc] : w.nations)
        if (nc.space_unbooked != 0.0)
            ++n;
    return 4 + 12 * n;
}

void write_world_snapshot_pre_missiles(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1431): the v88 stream shape - no missile section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_missiles);
}

std::size_t world_save_missile_section_bytes(const world& w)
{
    return 4 + 16 * saved_missile_magazines(w).size() + 4 + 8 * saved_interceptor_stocks(w).size();
}

void write_world_snapshot_pre_growth_carry(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (POPULATION_GROWTH_RATE): the v80 stream shape - no carry section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_growth_carry);
}

std::size_t world_save_growth_carry_section_bytes(const world& w)
{
    std::size_t n = 0;
    for (const auto& [cid, pc] : w.population_centres)
        if (pc.growth_carry != 0.0f)
            ++n;
    return 4 + 8 * n;
}

void write_world_snapshot_pre_ended(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1562): the v82 stream shape - no ended-nations section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_ended);
}

std::size_t world_save_ended_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.ended)
            n += 4;
    return n;
}

void write_world_snapshot_pre_ship_kit(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1527): the v80 stream shape - arrays 55 wide, no naval section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_ship_kit);
}

void write_world_snapshot_naval_v81(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (the naval merge): the naval branch's v81 shape - 56 wide, the naval
    // sections after v79's, no research books, growth carry or ended nations.
    write_world_snapshot_at(w, out, k_world_save_version_ship_kit);
}

void write_world_snapshot_pre_stacked(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (the naval merge): the v83 shape - 55 wide, no naval section.
    write_world_snapshot_at(w, out, k_world_save_version_ended);
}

std::size_t world_save_space_line_gap_bytes(const world& w)
{
    return world_save_ship_hulls_bytes(w) + world_save_ships_section_bytes(w)
         + world_save_growth_carry_section_bytes(w) + world_save_ended_section_bytes(w)
         + world_save_missile_section_bytes(w); // BL-1891: ship_hulls_bytes carries v113's columns
}

void write_world_snapshot_pre_space_merge(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (the space merge): the v89 shape - no space-line section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

void write_world_snapshot_space_v92(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (the space merge): the space line's v92 shape - 55 wide, the
    // research books then every space-line section, no naval, carry, ended or missiles.
    write_world_snapshot_at(w, out, k_world_save_version_transit_origin);
}

namespace {
/// BL-1531: what a ship's record carries for its landing, in the v81 stream.
std::size_t ship_landing_bytes(const sea_ship& s)
{
    return 4 + 4 + 4 + s.aboard.size() * (4 + 4 + 2 + 4 + 4 + 4 + 4 + 4 + k_kit_slot_max + 4 * 8);
}

/// BL-1531: the surf list, which closes the v81 section.
std::size_t surf_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        n += u.landing_ship != null_entity ? 8u : 0u;
    return n;
}

/// BL-1533: the sightings section, which closes the v81 tail.
std::size_t sightings_section_bytes(const world& w)
{
    return 4 + 8 * saved_sightings(w).size();
}

std::size_t ship_design_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.ship_design_kit.empty())
            n += 4 + 4 + 2 * nc.ship_design_kit.size();
    return n;
}
} // namespace

std::size_t world_save_ship_hulls_bytes(const world& w)
{
    // The v83 stream (55 wide, no naval section) against today's v88: they differ by the
    // column and the naval sections, nothing else.
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot(w, wide);
    write_world_snapshot_pre_stacked(w, narrow);
    // BL-1431: and v89's missile section, which v83 lacks too.
    return wide.str().size() - narrow.str().size() - world_save_ships_section_bytes(w)
         - world_save_missile_section_bytes(w)
         - world_save_space_tail_bytes_after(80, w); // the space merge: and every space section
    // BL-1891: today's stream is wider than v83 by v113's two columns too (they are not a
    // section), so this figure is every column since v83, as kit_goods_bytes is since v73.
    // BL-1706: v97's war sides (world_save_war_sides_bytes) are NOT subtracted - the figure
    // carries them, so a sum of later sections that omits the war section stays exact.
}

void write_world_snapshot_pre_ships(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1430): the v79 stream shape - no ship section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_ships);
}

// BL-1527: the naval sections whole, from the ship count to the sightings.
std::size_t world_save_ships_section_bytes(const world& w)
{
    std::size_t n = 4 + ship_design_section_bytes(w) + 4 + 4 * w.closed_ports.size() + surf_section_bytes(w)
                  + sightings_section_bytes(w);
    for (const auto& [sid, s] : w.ships)
    {
        if (w.nations.count(s.owner) == 0)
            continue;
        n += 4 * 3 + 2 + 4 * 5 + 1 + sizeof(s.kit.fit) + 1
             + 4 + 4 * s.provinces.size() + 4 + 4 * s.route.size() + 4 + 1 + ship_landing_bytes(s);
    }
    return n;
}

void write_world_snapshot_pre_space_battles(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1597): the v84 stream shape - no space-battle section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_battles);
}

std::size_t world_save_space_battle_section_bytes(const world& w)
{
    std::size_t n = 8;
    for (const auto& [bid, b] : w.space_battles)
        n += 80 + 9 * b.withdrawing.size() + 8 * b.module_damage.size();
    return n;
}

void write_world_snapshot_pre_prospecting(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1600): the v85 stream shape - no survey-knowledge section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_prospecting);
}

std::size_t world_save_prospecting_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [key, k] : w.survey_knowledge)
        n += 16 + static_cast<std::size_t>(std::max(0, k.regions_total));
    return n;
}

void write_world_snapshot_pre_space_bombard(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1599): the v87 stream shape - no bombard-order section.
    // THE SPACE MERGE: the space line's v88 collides with this line's v88, so that
    // shape is no longer a stream any build reads. The nearest readable stream without the
    // section is v89 - this line's last, with NO space-line section at all.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

std::size_t world_save_space_bombard_section_bytes(const world& w)
{
    return 4 + 9 * w.space_bombard_orders.size();
}

void write_world_snapshot_pre_launch_boost(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1637): the v95 stream shape - no pad-boost section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_launch_boost);
}

void write_world_snapshot_pre_province_names(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1708): the v96 stream shape - no province-name section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_province_names);
}

std::size_t world_save_province_names_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [pid, name] : w.province_name)
        n += 4 + 4 + name.size();
    return n;
}

void write_world_snapshot_pre_unit_stocks(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1678): the v99 stream shape - no unit stocks section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_unit_stocks);
}

void write_world_snapshot_pre_build_queue(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (the build queue): the v101 stream shape - no build queue section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_build_queue);
}

std::size_t world_save_build_queue_section_bytes(const world& w)
{
    return 4 + 16 * w.build_queue.size();
}

void write_world_snapshot_pre_province_prospects(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1798): the v107 stream shape - no prospected provinces section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_province_prospects);
}

std::size_t world_save_province_prospects_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [key, k] : w.survey_knowledge)
        n += 12 + 4 * k.provinces.size();
    return n;
}

void write_world_snapshot_pre_design_labels(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1819): the v108 stream shape - no space design labels section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_design_labels);
}

void write_world_snapshot_pre_space_raises(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1828): the v109 stream shape - no space raise queue section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_raises);
}

std::size_t world_save_space_raises_section_bytes(const world& w)
{
    return 4 + 53 * w.space_raises.size();
}

void write_world_snapshot_pre_migration_carry(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1840): the v110 stream shape - no migration carry section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_migration_carry);
}

void write_world_snapshot_pre_intelligence(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1892): the v113 stream shape - arrays 58 wide, nothing else.
    write_world_snapshot_at(w, out, k_world_save_version_pre_intelligence);
}

void write_world_snapshot_pre_late_chain(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1893): the v114 stream shape - arrays 59 wide, nothing else.
    write_world_snapshot_at(w, out, k_world_save_version_pre_late_chain);
}

void write_world_snapshot_pre_shq(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1868): the v124 stream shape - no SHQ section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_shq);
}

void write_world_snapshot_pre_orbital(const world& w, std::ostream& out)
{
    write_world_snapshot_at(w, out, k_world_save_version_pre_orbital);
}

void write_world_snapshot_pre_fit_days(const world& w, std::ostream& out)
{
    write_world_snapshot_at(w, out, k_world_save_version_orbital);
}

void write_world_snapshot_pre_conscript_musters(const world& w, std::ostream& out)
{
    write_world_snapshot_at(w, out, k_world_save_version_fit_days);
}

std::size_t world_save_conscript_musters_section_bytes(const world& w)
{
    return 4 + 20 * w.conscript_musters.size();
}

std::size_t world_save_fit_days_section_bytes(const world& w)
{
    std::size_t n = 8;
    for (const auto& [id, a] : w.space_assets)
        n += a.fit_days > 0 ? 8 : 0;
    for (const auto& [uid, u] : w.units)
        n += u.conscript_permille > 0 ? 8 : 0;
    for (const auto& [sid, sh] : w.ships)
        for (const auto& [uid, u] : sh.aboard)
            n += u.conscript_permille > 0 ? 8 : 0;
    return n;
}

std::size_t world_save_orbital_section_bytes(const world& w)
{
    std::size_t n = 20 + 24 * w.rocket_holds.size() + w.orbital_markets.size() * (4 + 24 * k_orbital_good_count)
                  + 8 * w.station_dock_used.size() + 8 * w.orbital_sales.size();
    for (const auto& [id, f] : w.rocket_flights)
        if (rocket_flight_has_station(f))
            n += 9;
    return n;
}

void write_world_snapshot_pre_deeds(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1968): the v130 stream shape - no deed record.
    write_world_snapshot_at(w, out, k_world_save_version_pre_deeds);
}

std::size_t world_save_deeds_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, d] : w.nation_deeds)
        n += d.empty() ? 0 : 4 + 1 + 2 * deed_counter_count + 4;
    return n;
}

std::size_t world_save_shq_section_bytes(const world& w)
{
    std::size_t n = 8 + 8 * w.shq_supply_units.size(); // BL-1940
    for (const auto& [mid, s] : w.shqs)
    {
        n += 10;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (s.stock[r] != 0.0f || s.target[r] != 0.0f || s.cap[r] != 0.0f || s.intake[r] != 0.0f
                || s.drawn[r] != 0.0f || s.drawn_last[r] != 0.0f || s.limit[r] >= 0.0f)
                n += 29;
    }
    return n;
}

void write_world_snapshot_pre_engines(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1867): the v122 stream shape - arrays 67 wide, nothing else.
    write_world_snapshot_at(w, out, k_world_save_version_pre_engines);
}

void write_world_snapshot_pre_antimatter(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1894): the v115 stream shape - arrays 65 wide, nothing else.
    write_world_snapshot_at(w, out, k_world_save_version_pre_antimatter);
}

void write_world_snapshot_pre_era_goods(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1891): the v112 stream shape - arrays 56 wide, nothing else.
    write_world_snapshot_at(w, out, k_world_save_version_pre_era_goods);
}

void write_world_snapshot_pre_carve_pricing(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1841): the v111 stream shape - no carve pricing section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_carve_pricing);
}

void write_world_snapshot_pre_qualification_score(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1885): the v120 stream shape - no qualification score section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_qualification_score);
}

std::size_t world_save_qualification_score_section_bytes(const world& w)
{
    return 4 + 12 * w.nations.size();
}

void write_world_snapshot_pre_seats(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1899): the v116 stream shape - no seat set section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_seats);
}

void write_world_snapshot_pre_seat_views(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1882): the v117 stream shape - the seat set with no views.
    write_world_snapshot_at(w, out, k_world_save_version_pre_seat_views);
}

std::size_t world_save_seats_section_bytes(const world& w)
{
    std::size_t n = 4 + 4 * w.extra_seats.size();
    for (const entity_id s : w.extra_seats) // BL-1882 (v118): each seat's views
    {
        n += 8;
        if (const auto vit = w.seat_views.find(s); vit != w.seat_views.end())
            n += 17 * vit->second.survey.size() + 8 * vit->second.glimpse_tick.size();
    }
    return n;
}

void write_world_snapshot_pre_rival_held(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1880): the v118 stream shape - no rival-held seats section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_rival_held);
}

std::size_t world_save_rival_held_section_bytes(const world& w)
{
    return 4 + 4 * w.rival_held_seats.size();
}

void write_world_snapshot_pre_held_research(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (NR-1412): the v119 stream shape - no held seats' research queues.
    write_world_snapshot_at(w, out, k_world_save_version_pre_held_research);
}

std::size_t world_save_held_research_section_bytes(const world& w)
{
    std::size_t n = 0;
    for (const entity_id s : w.rival_held_seats)
    {
        n += 8;
        if (const auto it = w.rival_held_research.find(s); it != w.rival_held_research.end())
            n += 2 * (it->second.queue.size() + it->second.es_queue.size());
    }
    return n;
}

std::size_t world_save_engines_bytes(const world& w)
{
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot(w, wide);
    write_world_snapshot_pre_engines(w, narrow);
    return wide.str().size() - narrow.str().size() - world_save_upgrade_sites_section_bytes(w)
         - world_save_shq_section_bytes(w) // BL-1868 (v125)
         - world_save_orbital_section_bytes(w) // v128
         - world_save_fit_days_section_bytes(w) // v129
         - world_save_conscript_musters_section_bytes(w) // v130
         - world_save_deeds_section_bytes(w); // BL-1968 (v131)
}

void write_world_snapshot_pre_upgrade_sites(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1931): the v123 stream shape - no upgrade sites.
    write_world_snapshot_at(w, out, k_world_save_version_pre_upgrade_sites);
}

std::size_t world_save_upgrade_sites_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [bid, b] : w.buildings)
        n += upgrade_site_fields_set(b) ? 12 : 0;
    return n;
}

void write_world_snapshot_pre_rockets(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1920): the v121 stream shape - 66 wide, no rockets section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_rockets);
}

std::size_t world_save_rockets_section_bytes(const world& w)
{
    std::size_t n = 4 + 4 + 4 + 4;
    for (const auto& [bid, b] : w.buildings)
        n += rocket_pad_fields_set(b) ? 10 : 0;
    n += 25 * w.rocket_orders.size();
    for (const auto& [id, f] : w.rocket_flights)
        n += 4 + 4 + 3 + 16 + 5 + 5 + 4 + 4 + 4 + 4 + 13 * f.cargo.size();
    return n;
}

std::size_t world_save_rocket_width_bytes(const world& w)
{
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot(w, wide);
    write_world_snapshot_pre_rockets(w, narrow);
    return wide.str().size() - narrow.str().size() - world_save_rockets_section_bytes(w)
         - world_save_upgrade_sites_section_bytes(w)
         - world_save_shq_section_bytes(w) // BL-1868 (v125)
         - world_save_orbital_section_bytes(w) // v128
         - world_save_fit_days_section_bytes(w) // v129
         - world_save_conscript_musters_section_bytes(w) // v130
         - world_save_deeds_section_bytes(w); // BL-1968 (v131)
}

std::size_t world_save_era_goods_bytes(const world& w)
{
    // BL-1891: v113 against v112, less the carve pricing's own two prices (counted by
    // world_save_carve_pricing_section_bytes at today's width): the two new columns alone.
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot(w, wide);
    write_world_snapshot_pre_era_goods(w, narrow);
    const std::size_t carve = w.carve_pricing.body == null_entity
        ? 0 : 4 * (resource_count - k_resource_count_pre_era_goods);
    // The v117..v120 seat sections are in the wide stream and not the narrow one;
    // they are counted by their own helpers, so they are taken out here.
    return wide.str().size() - narrow.str().size() - carve - world_save_seats_section_bytes(w)
         - world_save_rival_held_section_bytes(w) - world_save_held_research_section_bytes(w)
         - world_save_qualification_score_section_bytes(w) // BL-1885 (v121)
         - world_save_rockets_section_bytes(w) // BL-1920 (v122)
         - world_save_upgrade_sites_section_bytes(w) // BL-1931 (v124)
         - world_save_shq_section_bytes(w)    // BL-1868 (v125)
         - world_save_orbital_section_bytes(w) // v128
         - world_save_fit_days_section_bytes(w) // v129
         - world_save_conscript_musters_section_bytes(w) // v130
         - world_save_deeds_section_bytes(w); // BL-1968 (v131)
}

std::size_t world_save_carve_pricing_section_bytes(const world& w)
{
    const market_carve_pricing& cp = w.carve_pricing;
    if (cp.body == null_entity)
        return 4;
    return 4 + 4 + 4 * resource_count + 4 + cp.endemics.size() + 8;
}

std::size_t world_save_migration_carry_section_bytes(const world& w)
{
    std::size_t n = 0;
    for (const auto& [cid, pc] : w.population_centres)
        if (pc.migration_carry_ppb != 0)
            ++n;
    return 4 + 8 * n;
}

std::size_t world_save_design_labels_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, ls] : w.space_design_labels)
    {
        n += 8;
        for (const auto& [hull, l] : ls)
            n += 6 + l.name.size();
    }
    return n;
}

void write_world_snapshot_pre_army_groups(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1737): the v100 stream shape - no army groups section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_army_groups);
}

std::size_t world_save_class_sized_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        n += u.class_sized ? 4 : 0;
    for (const auto& [sid, sh] : w.ships)
        for (const auto& [uid, u] : sh.aboard)
            n += u.class_sized ? 4 : 0;
    return n;
}

void write_world_snapshot_pre_land_establishment(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1748): the v101 stream shape - no class-sized section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_land_establishment);
}

std::size_t world_save_sub_unit_section_bytes(const world& w)
{
    std::size_t n = 8; // the two counts
    const auto subs = [](const std::vector<sub_unit_state>& v) { return 1 + 6 * v.size(); };
    for (const auto& [uid, u] : w.units)
        n += u.sub_units.empty() ? 0 : 4 + subs(u.sub_units);
    for (const auto& [sid, sh] : w.ships)
        for (const auto& [uid, u] : sh.aboard)
            n += u.sub_units.empty() ? 0 : 4 + subs(u.sub_units);
    for (const active_battle& b : w.battles)
    {
        n += 4;
        for (const battle_day_record& d : b.days)
        {
            n += 21; // two readinesses, BL-1750's flag and two losses, the unit count
            for (const battle_day_unit& du : d.units)
                n += 5 + subs(du.subs);
        }
    }
    return n;
}

void write_world_snapshot_pre_sub_units(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1749): the v102 stream shape - no sub-unit section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_sub_units);
}

std::size_t world_save_army_group_section_bytes(const world& w)
{
    // Mirrors the writer: a group counts only with a member naming it.
    std::map<entity_id, std::size_t> n_of;
    for (const auto& [uid, u] : w.units)
        if (u.army_group != null_entity && w.army_groups.count(u.army_group) != 0)
            ++n_of[u.army_group];
    for (const auto& [sid, sh] : w.ships)
        for (const auto& [uid, u] : sh.aboard)
            if (u.army_group != null_entity && w.army_groups.count(u.army_group) != 0)
                ++n_of[u.army_group];
    std::size_t n = 4;
    for (const auto& [gid, k] : n_of)
        n += 16 + 4 * k;
    return n;
}

std::size_t world_save_unit_stocks_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        n += unit_stocks_bought_default(u) ? 0 : 44;
    for (const auto& [sid, sh] : w.ships)
        for (const auto& [uid, u] : sh.aboard)
            n += unit_stocks_bought_default(u) ? 0 : 44;
    return n;
}

std::size_t world_save_launch_boost_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [bid, b] : w.buildings)
        n += b.boost != 0.0f ? 8 : 0;
    return n;
}

void write_world_snapshot_pre_transit_origin(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1614): the v89 stream shape - no transit-origin section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_transit_origin);
}

std::size_t world_save_transit_origin_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [aid, a] : w.space_assets)
        n += space_asset_has_transit_origin(a) ? 13 : 0;
    return n;
}

void write_world_snapshot_pre_space_convoys(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1596): the v86 stream shape - no space-convoy section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_convoys);
}

std::size_t world_save_space_convoy_section_bytes(const world& w)
{
    (void)w;
    return 4; // BL-1923: a count of nothing
}

void write_world_snapshot_pre_debris(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1598): the v87 stream shape - no debris section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_debris);
}

std::size_t world_save_debris_section_bytes(const world& w)
{
    std::size_t n = 12 + 9 * w.space_debris.size();
    for (const auto& [aid, a] : w.space_assets)
        n += a.wear != 0.0f ? 8 : 0;
    for (const auto& [bid, b] : w.space_battles)
        n += b.quiet_days != 0 ? 8 : 0;
    return n;
}

void write_world_snapshot_pre_offworld_bases(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1601): the v89 stream shape - no off-world base section.
    // THE SPACE MERGE: the space line's v89 collides with this line's v89, so that
    // shape is no longer a stream any build reads. The nearest readable stream without the
    // section is v89 - this line's last, with NO space-line section at all.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

void write_world_snapshot_pre_space_firsts(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1606): the v90 stream shape - no space-firsts section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_firsts);
}

std::size_t world_save_space_firsts_section_bytes(const world& w)
{
    return 4 + 9 * w.space_firsts.size();
}

std::size_t world_save_offworld_base_section_bytes(const world& w, uint32_t version)
{
    // BL-1642: from v95 a base record carries its loss carry (16 bytes); before, 12.
    const std::size_t rec = world_stream_has_offworld_loss_carry(version) ? 16 : 12;
    return 8 + rec * w.offworld_bases.size();
}

std::size_t world_save_offworld_base_section_bytes(const world& w)
{
    return world_save_offworld_base_section_bytes(w, world_save_version);
}

void write_world_snapshot_pre_space_units(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1594): the v82 stream shape - no space-unit section.
    // THE SPACE MERGE: the space line's v83 collides with this line's v83, so that
    // shape is no longer a stream any build reads. The nearest readable stream without the
    // section is v89 - this line's last, with NO space-line section at all.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

std::size_t world_save_space_unit_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, ds] : w.space_unit_designs)
        n += 8 + 7 * ds.size();
    n += 4 + 58 * w.space_units.size();
    n += 4 + 8 * w.station_depot_stock.size();
    return n;
}

void write_world_snapshot_pre_early_space(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1612): the v81 stream shape - no Early Space section.
    // THE SPACE MERGE: the space line's v81 collides with this line's v81, so that
    // shape is no longer a stream any build reads. The nearest readable stream without the
    // section is v89 - this line's last, with NO space-line section at all.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

std::size_t world_save_early_space_section_bytes(const world& w)
{
    const std::size_t words = (static_cast<std::size_t>(io::es::node_count) + 31) / 32;
    std::size_t n = 4;
    for (const auto& [nid, st] : w.nation_tech)
        if (!st.es_empty())
            n += 4 + 4 + 4 * words + 4 + 2 * st.es_queue.size();
    return n;
}

void write_world_snapshot_pre_space_nodes(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1581): the v82 stream shape - no space-node section.
    // THE SPACE MERGE: the space line's v82 collides with this line's v82, so that
    // shape is no longer a stream any build reads. The nearest readable stream without the
    // section is v89 - this line's last, with NO space-line section at all.
    write_world_snapshot_at(w, out, k_world_save_version_pre_space_merge);
}

std::size_t world_save_space_node_section_bytes(const world& w)
{
    std::size_t n = 4 + w.space_assets.size() * (4 + 4 + 1 + 1);
    n += 4 + 4; // BL-1801: the retired order queue's two words, always zero
    return n;
}

void write_world_snapshot_pre_stations(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1583): the v80 stream shape - no station section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_stations);
}

std::size_t world_save_station_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [sid, st] : w.stations)
        n += 4 + 4 + 4 + 4 + 1 + 1 + 4 + 4 * st.slots.size();
    n += 4;
    for (const auto& [aid, a] : w.space_assets)
        if (asset_has_station_fields(a))
            n += 4 + 4 + 4 + 1 + 4 + 4;
    n += 4;
    for (const auto& [nid, ts] : w.station_templates)
    {
        n += 4 + 4;
        for (const auto& [name, t] : ts)
            n += 4 + name.size() + 1 + 4 + t.kinds.size();
    }
    n += 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.astronauts != 0)
            n += 8;
    return n;
}

void write_world_snapshot_pre_defend(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1504): the v78 stream shape - no defend-order section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_defend);
}

std::size_t world_save_defend_section_bytes(const world& w)
{
    std::size_t n = 0;
    for (const auto& [uid, u] : w.units)
        if (u.defend_province != no_province)
            ++n;
    std::size_t heads = 0; // BL-1505: the lane heads share the section (v79)
    for (const convoy_component& c : w.convoys)
        if (c.lane_head != null_entity)
            ++heads;
    return 4 + 12 * n + 4 + 8 * heads;
}

void write_world_snapshot_pre_occupier_owns(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1772): the v103 stream shape. Every occupied tile is handed
    // back to its rightful owner in a copy, buildings and all, and its pair names the
    // occupier - the world as v103 held it.
    world c = w;
    std::map<entity_id, entity_id> occupier;
    std::map<std::pair<entity_id, entity_id>, std::vector<entity_id>> home;
    for (const auto& [tile, rightful] : c.tile_rightful_owner)
    {
        occupier[tile] = c.tile_controller(tile);
        home[{ c.tile_controller(tile), rightful }].push_back(tile);
    }
    c.tile_rightful_owner.clear();
    for (const auto& [pair, tiles] : home) // keys stay as v103 held them: on this same map
        transfer_tiles(c, pair.first, pair.second, tiles, /*reanchor_first=*/false);
    c.tile_rightful_owner = occupier;
    write_world_snapshot_at(c, out, k_world_save_version_pre_occupier_owns);
}

void write_world_snapshot_pre_occupation(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1502): the v77 stream shape - no occupation section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_occupation);
}

std::size_t world_save_occupation_section_bytes(const world& w)
{
    return 4 + 8 * w.tile_rightful_owner.size();
}

void write_world_snapshot_pre_research_books(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1539): the v79 stream shape - no research-books section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_research_books);
}

std::size_t world_save_research_books_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nation_has_research_books(nc))
            n += 4 + 8 + 8 + 4 + 4 * nc.returns.size();
    return n;
}

void write_world_snapshot_pre_contributors(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1470): the v76 stream shape - no provenance section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_contributors);
}

std::size_t world_save_contributors_section_bytes(const world& w)
{
    std::size_t n = 4 + 4;
    for (const auto& [key, shares] : w.sentiment.contributions)
        if (!shares.empty() && w.sentiment.pairs.count(key) != 0)
            n += 12 + 13 * shares.size();
    for (const auto& [key, s] : w.sentiment.seeds)
        n += 21 + std::min<std::size_t>(s.region.size(), sentiment_seed_region_max);
    return n;
}

void write_world_snapshot_pre_refusals(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1480): the v74 stream shape - no peace-refusals section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_refusals);
}

std::size_t world_save_refusals_section_bytes(const world& w)
{
    return 4 + 12 * w.peace_refusals.size();
}

void write_world_snapshot_pre_sea_recruits(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (Ben, 2026-11-02): the v72 stream shape — no sea-recruits section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_sea_recruits);
}

std::size_t world_save_sea_recruits_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.sea_recruits != 0)
            n += 8;
    return n;
}

void write_world_snapshot_pre_recruits(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1463): the v71 stream shape — no recruits section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_recruits);
}

std::size_t world_save_recruits_section_bytes(const world& w)
{
    std::size_t n = 4 + 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.land_recruits != 0 || nc.air_recruits != 0)
            n += 12;
    for (const auto& [cid, pc] : w.population_centres)
        if (pc.recruit_heads_taken != 0)
            n += 8;
    return n;
}

void write_world_snapshot_pre_gen_capital(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1460): the v70 stream shape — no generation-capital section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_gen_capital);
}

std::size_t world_save_gen_capital_section_bytes(const world& w)
{
    return 4 + 8 * w.nations.size();
}

std::size_t world_save_kit_goods_bytes(const world& w)
{
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot_pre_refusals(w, wide); // BL-1480: v74 against v73, nothing else between
    write_world_snapshot_pre_kit_goods(w, narrow);
    // BL-1436: plus airframes' column, BL-1527: plus ship hulls', so the figure is the whole
    // widening 49 -> today.
    return wide.str().size() - narrow.str().size() + world_save_airframes_bytes(w)
         + world_save_ship_hulls_bytes(w);
}

std::size_t world_save_airframes_bytes(const world& w)
{
    std::ostringstream wide(std::ios::binary), narrow(std::ios::binary);
    write_world_snapshot_pre_contributors(w, wide); // v76 (BL-1470: less v77's provenance)
    write_world_snapshot_pre_airframes(w, narrow); // v75: one column narrower, nothing else
    return wide.str().size() - narrow.str().size();
}

void write_world_snapshot_pre_airframes(const world& w, std::ostream& out)
{
    // BL-1436, VERIFICATION ONLY: the v75 shape - arrays 54 wide. The game never writes
    // an old version.
    write_world_snapshot_at(w, out, k_world_save_version_pre_airframes);
}

void write_world_snapshot_pre_embargo(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1418): the v69 stream shape — no embargo section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_embargo);
}

std::size_t world_save_embargo_section_bytes(const world& w)
{
    return 4 + 8 * w.nation_embargoes.size();
}

void write_world_snapshot_pre_war(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1459): the v67 stream shape — no war section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_war);
}

std::size_t world_save_war_sides_bytes(const world& w)
{
    // BL-1706 (v97): every war record's sides block, which v69..v96 records lack.
    std::size_t n = 0;
    for (const auto& [key, r] : w.wars)
    {
        n += 8 + 8 + 4 + 4 + 4 + 4;
        for (const war_member& m : r.joiners)
            n += 4 + 1 + 4 + 4 * m.goals.size() + 8 + 4 + 4 + 4;
        for (const auto& [asker, q] : war_join_requests_of(w, key))
            n += 4 + 1 + 4 + 4 * q->goals.size() + 4;
        n += 8 * war_join_refusals_of(w, key).size();
        for (const auto& [joiner, o] : war_separate_offers_of(w, r))
            n += 4 + 4 + 4 + 1 + 4 + 4 + 4 * o->terms.provinces.size();
    }
    return n;
}

std::size_t world_save_war_section_bytes(const world& w)
{
    std::size_t n = 6 * 4 + world_save_war_sides_bytes(w); // BL-1706 (v97): plus the sides
    for (const auto& [key, r] : w.wars)
        n += 4 + 4 + 1 + 4 + 4 + 8 + 8 + 4 + 4 + 4 + 4 + 4 + 4 * r.declarer_goals.size() + 4
           + 4 * r.defender_goals.size();
    n += 12 * w.truces.size();
    for (const auto& [key, o] : w.peace_offers)
        n += 4 + 4 + 4 + 4 + 1 + 4 + 4 + 4 * o.terms.provinces.size();
    for (const war_history_entry& h : w.war_history)
        n += 4 + 4 + 4 + 4 + 1 + 4 + 4 + 4 + 4 * h.ceded.size();
    n += 16 * w.province_cessions.size();
    n += 8 * w.war_exhaustion_residual.size();
    return n;
}

void write_world_snapshot_pre_air(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1449): the v64 stream shape — no air section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_air);
}

void write_world_snapshot_pre_alarm(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1432): the v67 stream shape - no Alarm section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_alarm);
}

void write_world_snapshot_pre_battle_carry(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1453): the v66 stream shape — no battle-carry section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_battle_carry);
}

int32_t legacy_battle_recon_milli(const world& w, const active_battle& b)
{
    int64_t stealth = 0;
    for (const entity_id uid : b.defender_units)
        if (const auto it = w.units.find(uid); it != w.units.end())
            stealth = std::max<int64_t>(stealth, unit_land_stats(it->second).stealth);
    return static_cast<int32_t>(std::min<int64_t>(stealth * 2000, 1 << 30));
}

void write_world_snapshot_pre_supplies(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1452): the v65 stream shape — no carried-supplies section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_supplies);
}

void write_world_snapshot_pre_designs(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1434): the v63 stream shape — no designs section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_designs);
}

void write_world_snapshot_pre_tile(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1443): the v62 stream shape — no attacking-stack section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_tile);
}

void write_world_snapshot_pre_fronts(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1427): the v61 stream shape — no fronts section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_fronts);
}

void write_world_snapshot_pre_refit(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (refit, 2026-10-27): the v60 stream shape — no refit section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_refit);
}

void write_world_snapshot_pre_obsolete(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1437): the v59 stream shape — no obsolete-flips section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_obsolete);
}

void write_world_snapshot_pre_muster(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1435): the v58 stream shape — no muster section.
    write_world_snapshot_at(w, out, k_world_save_version_pre_muster);
}

void write_world_snapshot_pre_combat(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (BL-1421): the v57 stream shape — no unit combat-state
    // section — so the v57 reader has a producer. The game never writes an old version.
    write_world_snapshot_at(w, out, k_world_save_version_pre_combat);
}

void write_world_snapshot_pre_days(const world& w, std::ostream& out)
{
    // VERIFICATION ONLY (Ben, 2026-10-24): the v56 stream shape — no construction-days
    // section — so the v56 reader has a producer. The game never writes an old version.
    write_world_snapshot_at(w, out, k_world_save_version_pre_days);
}

std::size_t world_save_battle_carry_section_bytes(const world& w)
{
    std::size_t n = 4 + 4 + 4 * w.battles.size();
    for (const auto& [uid, u] : w.units)
        if (u.battle_ready_carry != 0 || u.battle_hp_carry != 0 || u.tile_since_day != -1)
            n += 16;
    return n;
}

std::size_t world_save_alarm_section_bytes(const world& w)
{
    std::size_t n = 4 * 4;
    for (const auto& [k, v] : w.sentiment.pairs)
        if (v.alarm != 0.0f)
            n += 12;
    n += 13 * w.sentiment_pending.size() + 12 * w.sentiment_trade_landed.size()
       + 11 * w.sentiment_trade_streaks.size();
    return n;
}

std::size_t world_save_books_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nation_has_books(nc))
            n += 4 + 4 * 4 + 4 + nc.returns.size() * (12 * 4 + 4 + 8);
    return n;
}

std::size_t world_save_major_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.is_major)
            n += 4;
    return n;
}

std::size_t world_save_net_section_bytes(const world& w)
{
    // BL-1407: a corporation section (v54/v55); a world holds no corporation,
    // so the verification writer writes it as one empty count.
    (void)w;
    return 4;
}

std::size_t world_save_tax_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (nc.tax_tier != k_default_tax_tier || nc.discontent != 0.0f)
            n += 4 + 1 + 4;
    n += 4; // BL-1407: the corporation half, an empty count (pre-v56 layout)
    return n;
}

// ===== BEGIN BL-1632 (stale tail harnesses): the v57..v66 sizes and the whole tail =====
// Each mirrors its block in `write_world_snapshot_at` field for field. VERIFICATION ONLY.

std::size_t world_save_days_section_bytes(const world& w)
{
    std::size_t n = 4 + 4; // the quarter-day cursor, the count
    for (const auto& [bid, b] : w.buildings)
        if (building_has_construction_days(b))
            n += 4 + 7 * 4 + 4; // id, seven i32 day fields, the f32 credit
    return n;
}

std::size_t world_save_combat_section_bytes(const world& w)
{
    return 4 + 16 * w.units.size(); // id, establishment, readiness, morale
}

std::size_t world_save_muster_section_bytes(const world& w)
{
    // next id, count; per order id, base, owner, u16 type, days total, days remaining
    return 4 + 4 + (4 + 4 + 4 + 2 + 4 + 4) * w.musters.size();
}

std::size_t world_save_obsolete_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.roster_obsolete_flips.empty())
            n += 4 + 4 + 2 * nc.roster_obsolete_flips.size();
    return n;
}

std::size_t world_save_refit_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        if (unit_refitting(u))
            n += 4 + 2 + 4; // id, u16 target row, days left
    return n;
}

std::size_t world_save_fronts_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        if (u.front != null_entity)
            n += 4 + 4;
    return n + 4 + (4 + 4 + 1) * w.front_orders.size();
}

std::size_t world_save_stacks_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const active_battle& b : w.battles)
        n += 4 + 4 * b.attacking_units.size();
    return n;
}

std::size_t world_save_designs_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.unit_design_kit.empty())
            n += 4 + 4 + 2 * nc.unit_design_kit.size();
    n += 4;
    for (const auto& [uid, u] : w.units)
        if (!u.kit.is_base() || !u.refit_kit.is_base())
            n += 4 + u.kit.fit.size() + u.refit_kit.fit.size();
    n += 4;
    for (const muster_order& m : w.musters)
        if (!m.kit.is_base())
            n += 4 + m.kit.fit.size();
    return n;
}

std::size_t world_save_air_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [wid, wg] : w.wings)
        if (w.nations.count(wg.owner) != 0 && w.buildings.count(wg.airbase) != 0)
            n += 4 + 4 + 4 + 2 + 4 + 4 + 4 + 4 + wg.kit.fit.size() + 1 + 4 + 4 * wg.provinces.size();
    n += 4;
    for (const auto& [key, v] : w.air_superiority)
        if (v > 0 && w.nations.count(key.second) != 0)
            n += 12;
    n += 4;
    for (const auto& [viewer, unit] : w.air_revealed)
        if (w.nations.count(viewer) != 0 && w.units.count(unit) != 0)
            n += 8;
    n += 4;
    for (const auto& [uid, bank] : w.air_hit_bank)
        if (w.units.count(uid) != 0)
            n += 12;
    n += 4;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.air_design_kit.empty())
            n += 4 + 4 + 2 * nc.air_design_kit.size();
    n += 4;
    for (const auto& [bid, bc] : w.buildings)
        if (bc.condition_permille != 1000)
            n += 8;
    return n;
}

std::size_t world_save_supplies_section_bytes(const world& w)
{
    std::size_t n = 4;
    for (const auto& [uid, u] : w.units)
        if (!unit_supplies_full(u))
            n += 4 + 8 * 4; // id, food, ammo, equipment, carry, three remainders, share
    return n;
}

namespace
{
// Today's stream writes only the tax section's NATION rows; its corporation half (the
// helper's trailing 4) is pre-v56.
std::size_t tax_rows_today(const world& w) { return world_save_tax_section_bytes(w) - 4; }
} // namespace

namespace
{
// The space merge: the space line's sections are keyed at k_space_key + their space-line
// version, so the table stays ascending in today's writer order - this line's sections
// (v52..v89), then the space line's (its v81..v92).
constexpr int k_space_key = 1000;

std::size_t tail_bytes_after_key(int version, const world& w)
{
    // Every trailing section today's writer appends, IN WRITER ORDER, keyed by the version
    // that introduced it. v53 (road edges, inside the tile record), v54 (the corporations'
    // exact nets, written at v54..v55 only), v74 and v76 (wider resource arrays) add no
    // trailing section to today's stream.
    using bytes_fn = std::size_t (*)(const world&);
    struct tail_section { int version; bytes_fn bytes; };
    static const tail_section k_tail[] = {
        { k_world_save_version_pre_tax + 1,          tax_rows_today },                              // v52
        { k_world_save_version_pre_books,            world_save_major_section_bytes },              // v55
        { k_world_save_version_pre_days,             world_save_books_section_bytes },              // v56
        { k_world_save_version_pre_combat,           world_save_days_section_bytes },               // v57
        { k_world_save_version_pre_muster,           world_save_combat_section_bytes },             // v58
        { k_world_save_version_pre_obsolete,         world_save_muster_section_bytes },             // v59
        { k_world_save_version_pre_refit,            world_save_obsolete_section_bytes },           // v60
        { k_world_save_version_pre_fronts,           world_save_refit_section_bytes },              // v61
        { k_world_save_version_pre_tile,             world_save_fronts_section_bytes },             // v62
        { k_world_save_version_pre_designs,          world_save_stacks_section_bytes },             // v63
        { k_world_save_version_pre_air,              world_save_designs_section_bytes },            // v64
        { k_world_save_version_pre_air + 1,          world_save_air_section_bytes },                // v65
        { k_world_save_version_pre_supplies + 1,     world_save_supplies_section_bytes },           // v66
        { k_world_save_version_battle_carry,         world_save_battle_carry_section_bytes },       // v67
        { k_world_save_version_alarm,                world_save_alarm_section_bytes },              // v68
        { k_world_save_version_war,                  world_save_war_section_bytes },                // v69
        { k_world_save_version_embargo,              world_save_embargo_section_bytes },            // v70
        { k_world_save_version_gen_capital,          world_save_gen_capital_section_bytes },        // v71
        { k_world_save_version_recruits,             world_save_recruits_section_bytes },           // v72
        { k_world_save_version_sea_recruits,         world_save_sea_recruits_section_bytes },       // v73
        { k_world_save_version_refusals,             world_save_refusals_section_bytes },           // v75
        { k_world_save_version_contributors,         world_save_contributors_section_bytes },       // v77
        { k_world_save_version_occupation,           world_save_occupation_section_bytes },         // v78
        { k_world_save_version_defend,               world_save_defend_section_bytes },             // v79
        { k_world_save_version_research_books,       world_save_research_books_section_bytes },     // v80
        { k_world_save_version_ship_kit,             world_save_ships_section_bytes },              // v81 (naval)
        { k_world_save_version_growth_carry,         world_save_growth_carry_section_bytes },       // v82
        { k_world_save_version_ended,                world_save_ended_section_bytes },              // v83
        { k_world_save_version_missiles,             world_save_missile_section_bytes },            // v89
        { k_space_key + k_world_save_version_stations, world_save_station_section_bytes },            // v81
        { k_space_key + k_world_save_version_early_space, world_save_early_space_section_bytes },        // v82
        { k_space_key + k_world_save_version_space_nodes, world_save_space_node_section_bytes },         // v83
        { k_space_key + k_world_save_version_space_units, world_save_space_unit_section_bytes },         // v84
        { k_space_key + k_world_save_version_space_battles, world_save_space_battle_section_bytes },       // v85
        { k_space_key + k_world_save_version_prospecting, world_save_prospecting_section_bytes },        // v86
        { k_space_key + k_world_save_version_space_convoys, world_save_space_convoy_section_bytes },       // v87
        { k_space_key + k_world_save_version_debris, world_save_debris_section_bytes },             // v88
        { k_space_key + k_world_save_version_space_bombard, world_save_space_bombard_section_bytes },      // v89
        { k_space_key + k_world_save_version_offworld_bases, world_save_offworld_base_section_bytes },      // v90
        { k_space_key + k_world_save_version_space_firsts, world_save_space_firsts_section_bytes },       // v91
        { k_space_key + k_world_save_version_transit_origin, world_save_transit_origin_section_bytes },     // v92
        // BL-1637: after every space-line section in writer order, so keyed past them all.
        { 2 * k_space_key + k_world_save_version_launch_boost, world_save_launch_boost_section_bytes },     // v96
        // BL-1708: after the pad boost in writer order, so keyed past it.
        { 2 * k_space_key + k_world_save_version_province_names, world_save_province_names_section_bytes }, // v98
        // BL-1678: after the province names in writer order.
        { 2 * k_space_key + k_world_save_version_unit_stocks,  world_save_unit_stocks_section_bytes },      // v100
        // BL-1737: after the unit stocks in writer order.
        { 2 * k_space_key + k_world_save_version_army_groups,  world_save_army_group_section_bytes },       // v101
        // BL-1748: after the army groups in writer order.
        { 2 * k_space_key + k_world_save_version_land_establishment, world_save_class_sized_section_bytes }, // v102
        // BL-1749: after the class-sized units in writer order.
        { 2 * k_space_key + k_world_save_version_sub_units, world_save_sub_unit_section_bytes },            // v103
        // The build queue: after the sub-units in writer order.
        { 2 * k_space_key + k_world_save_version_build_queue,  world_save_build_queue_section_bytes },      // v105
        // BL-1802: after the build queue in writer order.
        { 2 * k_space_key + k_world_save_version_space_books,  world_save_space_books_section_bytes },      // v107
        // BL-1798: after the space books in writer order.
        { 2 * k_space_key + k_world_save_version_province_prospects, world_save_province_prospects_section_bytes }, // v108
        // BL-1819: after the prospected provinces in writer order.
        { 2 * k_space_key + k_world_save_version_design_labels, world_save_design_labels_section_bytes },  // v109
        // BL-1828: after the design labels in writer order.
        { 2 * k_space_key + k_world_save_version_space_raises, world_save_space_raises_section_bytes },    // v110
        // BL-1840: after the raise queue in writer order.
        { 2 * k_space_key + k_world_save_version_migration_carry, world_save_migration_carry_section_bytes }, // v111
        // BL-1841: after the migration carry in writer order.
        { 2 * k_space_key + k_world_save_version_carve_pricing, world_save_carve_pricing_section_bytes }, // v112
        // BL-1899: after the carve pricing in writer order.
        { 2 * k_space_key + k_world_save_version_seats, world_save_seats_section_bytes }, // v113
        // BL-1880: after the seat set in writer order.
        { 2 * k_space_key + k_world_save_version_rival_held, world_save_rival_held_section_bytes }, // v115
        // NR-1412: after the rival-held seats in writer order.
        { 2 * k_space_key + k_world_save_version_held_research, world_save_held_research_section_bytes }, // v120
        // BL-1885: after the held seats' research queues in writer order.
        { 2 * k_space_key + k_world_save_version_qualification_score, world_save_qualification_score_section_bytes }, // v121
        // BL-1920: after the qualification score in writer order.
        { 2 * k_space_key + k_world_save_version_rockets, world_save_rockets_section_bytes }, // v122
        // BL-1931: after the rockets in writer order.
        { 2 * k_space_key + k_world_save_version_upgrade_sites, world_save_upgrade_sites_section_bytes }, // v124
        // BL-1868: after the rockets in writer order.
        { 2 * k_space_key + k_world_save_version_shq, world_save_shq_section_bytes }, // v125
        { 2 * k_space_key + k_world_save_version_orbital, world_save_orbital_section_bytes }, // v128
        { 2 * k_space_key + k_world_save_version_fit_days, world_save_fit_days_section_bytes }, // v129
        { 2 * k_space_key + k_world_save_version_conscript_musters, world_save_conscript_musters_section_bytes }, // v130
        // BL-1968: after the call-ups in writer order.
        { 2 * k_space_key + k_world_save_version_deeds, world_save_deeds_section_bytes }, // v131
    };
    // BL-1891: v113 adds no section either (it widens the arrays: world_save_era_goods_bytes).
    // BL-1641: v94 (one building per product) adds no section, nor does v95 (BL-1642, the
    // monthly tick), so the table ends at v92's. v95 does GROW one record: each off-world
    // base carries its loss carry (16 bytes, was 12) - the v90 row above counts today's
    // stream, which is what a tail "after" an older version is measured in.
    // BL-1706: v97 adds no trailing section (its sides grow the v69 war records, counted in
    // world_save_war_section_bytes). BL-1708: v98 appends the province names.
    // BL-1712: v99 (the trimmed tree) adds no section. BL-1678: v100 appends the unit stocks.
    // BL-1737: v101 appends the army groups. BL-1748: v102 appends the class-sized units.
    // BL-1749: v103 appends the sub-units and the day records.
    // BL-1772: v104 adds no section (v78's occupation section changes meaning).
    // The build queue (Ben, 2026-11-25): v105 appends the queue.
    // BL-1801: v106 adds no section (v83's order-queue words are written zero).
    // BL-1802: v107 appends the space books. BL-1798: v108 appends the prospected provinces.
    // BL-1819: v109 appends the space design labels. BL-1828: v110 the space raise queue.
    // BL-1840: v111 the migration carry. BL-1841: v112 the carve pricing.
    // BL-1891: v113 widens the arrays and adds no section.
    // BL-1892: v114 widens them again (the era goods, intelligence), no section.
    // BL-1893: v115 widens them again (the late Early Space chain), no section.
    // BL-1894: v116 widens them again (antimatter), no section.
    // BL-1899: v117 the seat set. BL-1882: v118 adds no section (the seat set grows each
    // seat's views, counted in world_save_seats_section_bytes). BL-1880: v119 the seats
    // held by the rival layer. NR-1412: v120 the held seats' research queues.
    // BL-1885: v121 the qualification score.
    // BL-1920: v122 the rockets, and widens the arrays (world_save_rocket_width_bytes).
    // BL-1867: v123 widens the arrays (engines, automobiles), no section.
    // BL-1931: v124 the upgrade sites.
    // BL-1868: v125 the SHQ stockpiles.
    // v128 the orbital markets (126 and 127 are another branch's).
    // v129 the station parts' fitting days.
    // v130 the conscripts called up.
    // BL-1968: v131 the deed record.
    static_assert(world_save_version == k_world_save_version_deeds
                      && k_world_save_version_deeds == k_world_save_version_conscript_musters + 1
                      && k_world_save_version_pre_deeds == k_world_save_version_conscript_musters
                      && k_world_save_version_conscript_musters == k_world_save_version_fit_days + 1
                      && k_world_save_version_fit_days == k_world_save_version_orbital + 1
                      && k_world_save_version_pre_orbital == k_world_save_version_shq
                      && k_world_save_version_shq == k_world_save_version_upgrade_sites + 1
                      && k_world_save_version_upgrade_sites == k_world_save_version_engines + 1
                      && k_world_save_version_engines == k_world_save_version_rockets + 1
                      && k_world_save_version_rockets == k_world_save_version_qualification_score + 1
                      && k_world_save_version_qualification_score == k_world_save_version_held_research + 1
                      && k_world_save_version_held_research == k_world_save_version_rival_held + 1
                      && k_world_save_version_rival_held == k_world_save_version_seat_views + 1
                      && k_world_save_version_seat_views == k_world_save_version_seats + 1
                      && k_world_save_version_seats == k_world_save_version_antimatter + 1
                      && k_world_save_version_antimatter == k_world_save_version_late_chain + 1
                      && k_world_save_version_late_chain == k_world_save_version_intelligence + 1
                      && k_world_save_version_intelligence == k_world_save_version_era_goods + 1
                      && k_world_save_version_era_goods == k_world_save_version_carve_pricing + 1
                      && k_world_save_version_carve_pricing == k_world_save_version_migration_carry + 1
                      && k_world_save_version_migration_carry == k_world_save_version_space_raises + 1
                      && k_world_save_version_space_raises == k_world_save_version_design_labels + 1
                      && k_world_save_version_design_labels == k_world_save_version_province_prospects + 1
                      && k_world_save_version_province_prospects == k_world_save_version_space_books + 1
                      && k_world_save_version_space_books == k_world_save_version_signal_retired + 1
                      && k_world_save_version_signal_retired == k_world_save_version_build_queue + 1
                      && k_world_save_version_build_queue == k_world_save_version_occupier_owns + 1
                      && k_world_save_version_occupier_owns == k_world_save_version_sub_units + 1
                      && k_world_save_version_sub_units == k_world_save_version_land_establishment + 1
                      && k_world_save_version_land_establishment == k_world_save_version_army_groups + 1
                      && k_world_save_version_army_groups == k_world_save_version_unit_stocks + 1
                      && k_world_save_version_unit_stocks == k_world_save_version_tree_trim + 1
                      && k_world_save_version_tree_trim == k_world_save_version_province_names + 1,
                  "BL-1632: a new trailing section joins world_save_tail_bytes_after's table");
    assert(version >= static_cast<int>(k_world_save_version_pre_tax)); // older tails are not today's
    std::size_t n = 0;
    for (const tail_section& s : k_tail)
        if (static_cast<int>(s.version) > version)
            n += s.bytes(w);
    return n;
}
} // namespace

std::size_t world_save_tail_bytes_after(int version, const world& w)
{
    assert(version < k_space_key); // this line's numbering
    return tail_bytes_after_key(version, w);
}

std::size_t world_save_space_tail_bytes_after(int space_version, const world& w)
{
    // The space merge: the space line's own numbering (80 = before its first section).
    assert(space_version >= static_cast<int>(k_world_save_version_research_books)
           && space_version <= static_cast<int>(k_world_save_version_transit_origin));
    return tail_bytes_after_key(k_space_key + space_version, w);
}
// ===== END BL-1632 =====

void write_world_snapshot(const world& w, std::ostream& out)
{
    write_world_snapshot_at(w, out, world_save_version);
}

void write_world_snapshot_legacy(const world& w,
                                 const std::map<entity_id, legacy_corp_record>& corps,
                                 std::ostream& out, uint32_t version)
{
    // BL-1407, VERIFICATION ONLY: a real pre-v56 stream for the loader's fold.
    write_world_snapshot_at(w, out, version, &corps);
}

void write_world_snapshot_pre_kit_goods(const world& w, std::ostream& out)
{
    // BL-1422, VERIFICATION ONLY: the v73 shape - arrays 49 wide. The game never
    // writes an old version.
    write_world_snapshot_at(w, out, k_world_save_version_pre_kit_goods);
}

void write_world_snapshot_pre_road_edges(const world& w, std::ostream& out)
{
    // BL-1340, VERIFICATION ONLY (road_edges harness): the v52 stream shape — one road
    // tier a tile, the max over its sides — so the migration path has a producer. The
    // game never writes an old version; `write_world_snapshot` is the only save path.
    write_world_snapshot_at(w, out, k_world_save_version_pre_road_edges);
}

void reauthor_kit_goods_prices(world& w, const std::array<float, resource_count>& base_price)
{
    for (auto& [mid, mc] : w.markets) // each market reads only itself: walk order is moot
        for (const resource_type g : k_kit_goods)
        {
            const std::size_t r = static_cast<std::size_t>(g);
            if (!(mc.base_price[r] > 0.0f) && base_price[r] > 0.0f)
            {
                mc.base_price[r] = base_price[r];
                if (!(mc.price[r] > 0.0f))
                    mc.price[r] = base_price[r];
            }
        }
    // BL-1891: the era goods, appended past the kit goods, are repriced the same way.
    for (auto& [mid, mc] : w.markets)
        for (std::size_t r = k_resource_count_pre_era_goods; r < resource_count; ++r)
            if (!(mc.base_price[r] > 0.0f) && base_price[r] > 0.0f)
            {
                mc.base_price[r] = base_price[r];
                if (!(mc.price[r] > 0.0f))
                    mc.price[r] = base_price[r];
            }
}

bool read_world_snapshot(world& w, std::istream& in, const military_capability_params* mil,
                         const std::array<float, resource_count>* base_price)
{
    uint32_t magic = 0;
    if (!r_u32(in, magic) || magic != world_save_magic)
        return false; // not a world snapshot at all

    uint32_t version = 0;
    // BL-1296: v47 is the one older stream still read — it predates state
    // industry, which lives wholly in v48's trailing section, so a v47 world
    // loads byte-for-byte as before with no state buildings (no nation owns a
    // building outright; every major's strategic plants stay with the firms
    // that held them when it was saved). Every other version is refused whole.
    // BL-1255: v48 (pre-rail) is read too -- the rail section is v49's trailing
    // addition and nothing else moved, so v48 is a strict prefix of v49 as v47 is
    // of v48.
    if (!r_u32(in, version)
        || (version != world_save_version && version != k_world_save_version_pre_lp
            && version != k_world_save_version_pre_war_joiners // BL-1706: v96, no war has a joiner
            && version != k_world_save_version_pre_province_names // BL-1708: v97, no province names
            && version != k_world_save_version_province_names // BL-1712: v98, v99's layout, the untrimmed tree
            && version != k_world_save_version_pre_unit_stocks // BL-1678: v99, no unit stocks
            && version != k_world_save_version_pre_army_groups // BL-1737: v100, no army groups
            && version != k_world_save_version_pre_land_establishment // BL-1748: v101, the old establishment
            && version != k_world_save_version_pre_sub_units // BL-1749: v102, no unit has fought in sub-units
            && version != k_world_save_version_pre_occupier_owns // BL-1772: v103, the occupier over the owner's ground
            && version != k_world_save_version_pre_build_queue // v104, no build queue (Ben, 2026-11-25)
            && version != k_world_save_version_pre_signal_retired // BL-1801: v105, its order queue may hold orders
            && version != k_world_save_version_pre_space_books // BL-1802: v106, no space part split out
            && version != k_world_save_version_pre_province_prospects // BL-1798: v107, prospecting by region
            && version != k_world_save_version_pre_design_labels // BL-1819: v108, no design labels
            && version != k_world_save_version_pre_space_raises // BL-1828: v109, nothing under construction
            && version != k_world_save_version_pre_migration_carry // BL-1840: v110, every migration carry 0
            && version != k_world_save_version_pre_carve_pricing // BL-1841: v111, no carve pricing
            && version != k_world_save_version_pre_qualification_score // BL-1885: v120, every score unseeded
            && version != k_world_save_version_pre_era_goods // BL-1891: v112, arrays 56 wide
            && version != k_world_save_version_pre_upgrade_sites // BL-1931: v123, no upgrade site
            && version != k_world_save_version_pre_engines // BL-1867: v122, arrays 67 wide
            && version != k_world_save_version_pre_antimatter // BL-1894: v115, arrays 65 wide
            && version != k_world_save_version_pre_late_chain // BL-1893: v114, arrays 59 wide
            && version != k_world_save_version_pre_intelligence // BL-1892: v113, arrays 58 wide
            && version != k_world_save_version_pre_seats // BL-1899: v116, one seat or none
            && version != k_world_save_version_pre_seat_views // BL-1882: v117, no seat's own views
            && version != k_world_save_version_pre_rival_held // BL-1880: v118, no seat held by the rival layer
            && version != k_world_save_version_pre_deeds // BL-1968: v130, every deed record empty
            && version != k_world_save_version_fit_days // v129, no call-ups under way
            && version != k_world_save_version_orbital // v128, no fitting days
            && version != k_world_save_version_pre_orbital // v125, no orbital market
            && version != k_world_save_version_pre_shq // BL-1868: v124, no SHQ record
            && version != k_world_save_version_pre_rockets // BL-1920: v121, 66 wide, no rocket
            && version != k_world_save_version_pre_held_research // NR-1412: v119, no held seat's research queue
            && version != k_world_save_version_pre_launch_boost // BL-1637: v95, no pad boost
            && version != k_world_save_version_one_product // v94: v95's layout, the quarter tick (BL-1642)
            && version != k_world_save_version_space_merge // BL-1641: v93, the same layout as v94
            && version != k_world_save_version_pre_rail
            && version != k_world_save_version_pre_state
            && version != k_world_save_version_pre_space
            && version != k_world_save_version_pre_tax
            && version != k_world_save_version_pre_road_edges // BL-1340: v52, migrated
            && version != k_world_save_version_pre_net        // BL-1337: v53, nets as f32
            && version != k_world_save_version_pre_major      // BL-1404: v54, majors derived
            && version != k_world_save_version_pre_books      // BL-1407: v55, corporations folded
            && version != k_world_save_version_pre_days       // v56: days derived from ticks (Ben, 2026-10-24)
            && version != k_world_save_version_pre_combat     // BL-1421: v57, full readiness and morale
            && version != k_world_save_version_pre_muster     // BL-1435: v58, an empty muster queue
            && version != k_world_save_version_pre_obsolete   // BL-1437: v59, every nation on the defaults
            && version != k_world_save_version_pre_refit      // 2026-10-27: v60, no unit refitting
            && version != k_world_save_version_pre_fronts     // BL-1427: v61, no fronts
            && version != k_world_save_version_pre_tile       // BL-1443: v62, battles keyed by province
            && version != k_world_save_version_pre_designs    // BL-1434: v63, every design base kit
            && version != k_world_save_version_pre_air        // BL-1449: v64, no air
            && version != k_world_save_version_pre_supplies     // BL-1452: v65, every unit's stocks full
            && version != k_world_save_version_pre_battle_carry // BL-1453: v66, no battle carry
            && version != k_world_save_version_pre_alarm      // BL-1432: v67, every Alarm 0
            && version != k_world_save_version_pre_war         // BL-1459: v68, no wars
            && version != k_world_save_version_pre_embargo     // BL-1418: v69, no embargoes
            && version != k_world_save_version_pre_gen_capital  // BL-1460: v70, generation capital = capital
            && version != k_world_save_version_pre_recruits     // BL-1463: v71, no recruits
            && version != k_world_save_version_pre_sea_recruits // 2026-11-02: v72, no sea pools
            && version != k_world_save_version_pre_kit_goods    // BL-1422: v73, arrays 49 wide
            && version != k_world_save_version_pre_refusals     // BL-1480: v74, no peace refusals
            && version != k_world_save_version_pre_airframes    // BL-1436: v75, arrays 54 wide
            && version != k_world_save_version_pre_contributors // BL-1470: v76, no provenance
            && version != k_world_save_version_pre_occupation // BL-1502: v77, nothing occupied
            && version != k_world_save_version_pre_defend     // BL-1504: v78, no defend orders
            && version != k_world_save_version_pre_research_books // BL-1539: v79, nothing booked
            && version != k_world_save_version_pre_growth_carry // v80: every growth carry 0, no naval
            && version != k_world_save_version_ship_kit         // BL-1527: v81, the naval branch's (no books)
            && version != k_world_save_version_pre_ended        // BL-1562: v82, no nation ended
            && version != k_world_save_version_ended            // the naval merge: v83, 55 wide, no naval
            && version != k_world_save_version_pre_missiles     // BL-1431: v88, nothing stocked
            && version != k_world_save_version_pre_space_merge  // the space merge: v89, no space-line section
            && !world_stream_is_space_line(version)))         // the space line's v84..v87, v90..v92 (55 wide)
        return false; // mismatched version -- refuse rather than misread

    // BL-1422: a stream before the kit goods carries every per-resource array 49 wide;
    // the five kit goods read as zero. BL-1436: a v74/v75 stream 54 wide, airframes zero.
    const bio::scoped_array_width kit_width(resource_count, world_stream_resource_width(version));

    // BL-1407: a PRE-v56 stream's corporation records, read into SCRATCH (never
    // world state) and folded away once every section has been read.
    std::unordered_map<entity_id, legacy_corp_record> legacy;

    // Everything below builds into `s`, and `w` is not touched until the last
    // read has succeeded. That is what makes a failed load leave the caller's
    // world exactly as it was, rather than half-replaced.
    world s;

    entity_id player = null_entity, star = null_entity, home = null_entity;
    uint32_t  next_entity = 1, next_convoy = 1, next_trade = 1, next_proc = 1;

    if (!(r_id(in, player) && r_id(in, star) && r_id(in, home)))
        return false;
    if (!(r_f32(in, s.belt.inner_radius_au) && r_f32(in, s.belt.outer_radius_au)))
        return false;
    if (!(r_u32(in, next_entity) && r_u32(in, next_convoy) && r_u32(in, next_trade)
          && r_u32(in, next_proc)))
        return false;

    s.player_entity = player;
    s.star_body     = star;
    s.home_body     = home;
    s.set_next_entity_id(next_entity);
    s.next_convoy_id      = next_convoy;
    s.next_trade_id       = next_trade; // BL-1266 (v46)
    s.next_procurement_id = next_proc;

    // BL-1101 (format v26). A byte past `industrial` cannot have been written
    // by the writer above, so the stream is corrupt rather than odd and is
    // refused whole (the standing rejection contract; `s` is scratch, so the
    // caller's world is untouched).
    if (!r_enum(in, s.campaign_band, era_band::industrial))
        return false;

    if (!r_store(in, s.bodies, r_body))
        return false;
    // BL-1340: a pre-v53 stream's one road byte a tile lands here, keyed by the cell it
    // was read on, and becomes edges below once every tile is in.
    std::map<std::tuple<entity_id, int, int>, std::uint8_t> legacy_road;
    if (!r_store(in, s.tiles, [&](std::istream& i, tile_component& t) {
            return r_tile_v(i, t, version, &legacy_road);
        }))
        return false;
    if (version <= k_world_save_version_pre_road_edges) // BL-1404: v52 and older
        migrate_legacy_roads(s, legacy_road);
    // THE MIRROR INVARIANT, ON LOAD (LOGISTICS.md § 4). Two bits a side can only hold
    // 0-3, so a tier is in range by construction; what a stream can still carry is two
    // halves of one crossing that disagree. A world that fails it is not a world, so the
    // whole stream is refused and nothing is mutated — `s` is scratch until the tail.
    if (!road_edges_mirrored(s))
        return false;
    if (!r_store(in, s.buildings, r_building))
        return false;
    if (!r_store(in, s.stockpiles, r_stockpile))
        return false;
    if (!r_store(in, s.markets, r_market))
        return false;
    if (!r_store(in, s.units, r_unit))
        return false;
    if (!r_store(in, s.population_centres, r_popcentre))
        return false;
    if (!r_id_store(in, s.population_centre_tile))
        return false;
    if (!r_store(in, s.population_centre_name,
                 [](std::istream& st, std::string& v) { return r_str(st, v); }))
        return false;
    // BL-612 (format v11). A value outside the five authored states cannot
    // have been written by the writer above, so the stream is corrupt rather
    // than odd and is refused whole (the standing rejection contract).
    if (!r_store(in, s.land_use, [](std::istream& st, land_use_component& v) {
            int raw = 0;
            if (!r_int(st, raw) || raw < 0
                || raw > static_cast<int>(land_use_component::type::infrastructure))
                return false;
            v.use = static_cast<land_use_component::type>(raw);
            return true;
        }))
        return false;
    if (!r_store(in, s.nations, r_nation))
        return false;
    // Sprint N3 T2 (format v3). A null key cannot have been written -- a nation
    // entity is never `null_entity` -- so one is a corruption and rejects the
    // stream whole, like every other rejection here.
    if (!r_map(in, s.nation_budgets,
               [](std::istream& st, entity_id& k) { return r_id(st, k) && k != null_entity; },
               r_nation_budget))
        return false;
    if (!r_id_store(in, s.tile_to_nation))
        return false;
    if (version <= k_world_save_version_pre_books && !r_store(in, legacy, r_corp))
        return false;

    if (!r_map(in, s.workforce_supply_overrides, r_id_pair,
               [](std::istream& st, float& v) { return r_f32(st, v); }))
        return false;
    // BL-546: the relational substrate, in `corp_reputation`'s old slot. A row
    // is rejected on the same grounds `read_sentiment` rejects one — a null id,
    // a self pair, a non-finite value or a stored NEUTRAL row cannot have been
    // written by the writer above, so the stream is corrupt rather than odd.
    // (`r_map` parses into a local and commits on success, so a rejection here
    // leaves the destination world untouched.)
    // BL-1432: from v68 a row here may carry Access and Trust both zero (its Alarm,
    // which follows in the trailing section, is not); the stored-neutral rejection
    // then runs once the Alarm is in. Before v68 a (0, 0) row is still corruption.
    const bool alarm_section = version >= k_world_save_version_alarm;
    if (!r_map(in, s.sentiment.pairs,
               [](std::istream& st, std::pair<entity_id, entity_id>& k) {
                   return r_id_pair(st, k) && k.first != null_entity &&
                          k.second != null_entity && k.first != k.second;
               },
               [alarm_section](std::istream& st, sentiment_value& v) {
                   return r_f32(st, v.access) && r_f32(st, v.trust) &&
                          std::isfinite(v.access) && std::isfinite(v.trust) &&
                          (alarm_section || !v.neutral());
               }))
        return false;

    if (!r_vec(in, s.convoys, r_convoy))
        return false;
    if (!r_vec(in, s.trade_routes, r_route))
        return false;
    if (!r_map(in, s.body_last_glimpse_tick,
               [](std::istream& st, entity_id& k) { return r_id(st, k); },
               [](std::istream& st, int& v) { return r_int(st, v); }))
        return false;

    if (!r_vec(in, s.trades, r_trade)) // BL-1266 (v46)
        return false;
    if (!r_vec(in, s.procurement_quotes, r_quote))
        return false;
    if (!r_vec(in, s.procurement_contracts, r_contract))
        return false;
    // BL-1418 (v70): the retired corp-keyed embargo store. Read whole (a bad record
    // still refuses the stream) and DROPPED: it was keyed by a supplier corporation,
    // and corporations are retired. A v70 stream writes it empty.
    {
        faithful_unordered_map<entity_id, condition_set> retired_embargo_conditions;
        if (!r_store(in, retired_embargo_conditions, r_condition_set))
            return false;
    }

    if (!r_id_pair_set(in, s.corp_hostile_pairs))
        return false;
    if (!r_id_pair_set(in, s.corp_friend_pairs))
        return false;
    if (!r_id_pair_set(in, s.corp_friend_offers))
        return false;

    // BL-1273 (v47): the nation tech map, where the per-corp earned set and
    // corp_modifiers used to sit. An entry whose nation is not in the stream's
    // nation store is refused: the map is keyed by nation, never by anything else.
    uint32_t tech_layout = k_tech_layout; // the order the stream's tech indices are in, for the held queues below
    if (!r_map(in, s.nation_tech, [](std::istream& st, entity_id& k) { return r_id(st, k); },
               [&tech_layout](std::istream& st, nation_tech_state& t) { return r_nation_tech(st, t, tech_layout); }))
        return false;
    for (const auto& [nid, st] : s.nation_tech)
        if (s.nations.find(nid) == s.nations.end())
            return false;
    if (!r_vec(in, s.laws, r_law))
        return false;
    if (!r_vec(in, s.battles, r_battle))
        return false;
    // A battle's identity tile must be a tile of this stream (the tiles are read
    // above). Untrusted: a battle over a tile that does not exist is refused whole,
    // the reader's usual way, rather than dropped - a dropped battle would silently
    // free its units from a fight the stream says they are in.
    for (const active_battle& b : s.battles)
        if (s.tiles.find(b.tile) == s.tiles.end())
            return false;
    // A pre-v63 stream was sorted by province; re-keyed by tile, it is re-sorted so
    // `battle_order_less` holds (a v63 stream is already in this order).
    std::sort(s.battles.begin(), s.battles.end(), battle_order_less);

    // The embedded IOHL stream -- fills s.history_log AND s.provinces.
    if (!read_history_log(s, in))
        return false;

    // BL-569: the province holder, the trailing section written after the
    // embedded stream above. Sized independently of s.provinces here -- a
    // stream that disagrees with the partition it was written against
    // (a hand-corrupted file, never a real write path) is not this reader's
    // job to reconcile; province_holder_for's own bounds check is what stays
    // safe against that.
    if (!r_ids(in, s.province_holder))
        return false;

    // BL-685: the exchange record, format v19's trailing section. The two range
    // checks are not defensive noise — `exchange_record_ring::oldest_first`
    // indexes with `next` and would run off the end of a shorter `entries` on a
    // corrupt or hand-edited stream, and this stream reaches an AI-facing seam
    // (a save handed to `--serve`), so it is an untrusted input boundary. The
    // writer cannot produce either violation: `push` never grows past `capacity`
    // and keeps `next` in [0, capacity). Refuse whole, destination untouched.
    {
        uint32_t next_slot = 0;
        uint64_t total     = 0;
        if (!r_vec(in, s.exchanges.entries, r_exchange))
            return false;
        if (s.exchanges.entries.size() > exchange_record_ring::capacity)
            return false;
        if (!(r_u32(in, next_slot) && r_u64(in, total)))
            return false;
        if (next_slot >= exchange_record_ring::capacity)
            return false;
        s.exchanges.next  = static_cast<std::size_t>(next_slot);
        s.exchanges.total = static_cast<std::size_t>(total);
    }

    // BL-1125 (v29): the fold map. Untrusted on the same footing as the ring
    // above: a record must name a body, a tile on that body, and an absorber
    // that is a STANDING market on that body, and its own id must not be a
    // standing market -- the writer can produce none of those violations, and
    // a record that broke one would route tiles to a market that is not there.
    if (!r_map(in, s.folded_markets,
               [](std::istream& st, entity_id& k) { return r_id(st, k) && k != null_entity; },
               [](std::istream& st, folded_market& f) {
                   return r_id(st, f.body) && r_id(st, f.centre_tile) && r_id(st, f.into);
               }))
        return false;
    for (const auto& [fid, fm] : s.folded_markets)
    {
        if (s.markets.count(fid) != 0) return false;
        const auto into = s.markets.find(fm.into);
        if (into == s.markets.end() || into->second.body != fm.body) return false;
        const auto tile = s.tiles.find(fm.centre_tile);
        if (tile == s.tiles.end() || tile->second.body != fm.body) return false;
    }

    // BL-1296 (v48): the state-industry section. Untrusted on the ring's
    // footing: every entry must name a nation in the stream and a building in
    // the stream that no corporation and no other nation owns, at most once —
    // the only state the handover and the state build door can write — and an
    // idled building must be a state building. Refused whole otherwise. A v47
    // stream ends before this section: no state industry.
    if (version >= k_world_save_version_pre_rail) // v48 and v49 carry it
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        std::set<entity_id> owned;
        for (const auto& [cid, cc] : legacy)
            for (const entity_id bid : cc.assets)
                owned.insert(bid);
        std::set<entity_id> state_owned;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid) || nid <= prev)
                return false; // ascending, distinct, never null
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            std::vector<entity_id> assets;
            if (!r_ids(in, assets) || assets.empty())
                return false;
            for (const entity_id bid : assets)
            {
                if (s.buildings.count(bid) == 0 || owned.count(bid) != 0
                    || !state_owned.insert(bid).second)
                    return false;
            }
            nit->second.state_assets = std::move(assets);
        }
        std::vector<entity_id> idle;
        if (!r_ids(in, idle))
            return false;
        for (const entity_id bid : idle)
        {
            if (state_owned.count(bid) == 0)
                return false;
            s.buildings.at(bid).state_idle = true;
        }
    }

    // BL-1255 (v49): the rail section. Untrusted: every track tile exists in the
    // stream, strictly ascending, and its owner is null (laid, not yet handed over)
    // or a nation or corporation in the stream; every riding convoy names a convoy
    // in the stream once, and two distinct tiles in the stream as its stations.
    // Refused whole otherwise. A v48 / v47 stream ends before it: no rail.
    if (version >= k_world_save_version_pre_lp) // v49 and v50 carry it
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.tiles.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id tile = null_entity, owner = null_entity;
            if (!r_id(in, tile) || !r_id(in, owner))
                return false;
            if (tile == null_entity || (k > 0 && tile <= prev) || s.tiles.count(tile) == 0)
                return false;
            prev = tile;
            if (owner != null_entity && s.nations.count(owner) == 0
                && legacy.count(owner) == 0)
                return false;
            s.rail_track.emplace_hint(s.rail_track.end(), tile, owner);
        }
        uint32_t riding = 0;
        if (!r_u32(in, riding) || riding > s.convoys.size())
            return false;
        std::set<uint32_t> seen;
        for (uint32_t k = 0; k < riding; ++k)
        {
            uint32_t id = 0;
            entity_id a = null_entity, b = null_entity;
            if (!r_u32(in, id) || !r_id(in, a) || !r_id(in, b))
                return false;
            if (!seen.insert(id).second || a == null_entity || b == null_entity || a == b
                || s.tiles.count(a) == 0 || s.tiles.count(b) == 0)
                return false;
            convoy_component* hit = nullptr;
            for (convoy_component& cv : s.convoys)
                if (cv.id == id) { hit = &cv; break; }
            if (hit == nullptr)
                return false;
            hit->station_a = a;
            hit->station_b = b;
        }
        // Idle track owners: ascending, distinct, each an owner of track in the stream.
        std::vector<entity_id> idle;
        if (!r_ids(in, idle))
            return false;
        entity_id last = null_entity;
        for (std::size_t k = 0; k < idle.size(); ++k)
        {
            const entity_id o = idle[k];
            if (o == null_entity || (k > 0 && o <= last))
                return false;
            last = o;
            bool owns = false;
            for (const auto& [t, own] : s.rail_track)
                if (own == o) { owns = true; break; }
            if (!owns)
                return false;
            s.rail_idle.insert(o);
        }
    }

    // BL-1309 (v50): the share rules. Untrusted: each names a nation in the
    // stream, strictly ascending, with three finite shares in [0,1] summing to 1
    // (the seam's own rule, `lp_share_rule_valid`). Refused whole otherwise.
    if (version >= k_world_save_version_pre_space) // v50 and v51 carry it
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            std::array<float, 3> sh{};
            if (!r_id(in, nid) || !r_f32(in, sh[0]) || !r_f32(in, sh[1]) || !r_f32(in, sh[2]))
                return false;
            if (nid == null_entity || (k > 0 && nid <= prev) || s.nations.count(nid) == 0
                || !lp_share_rule_valid(sh))
                return false;
            prev = nid;
            s.nations.at(nid).lp_shares.set   = true;
            s.nations.at(nid).lp_shares.share = sh;
        }
    }

    // BL-1327 (v51): the space assets. Untrusted: ids strictly ascending, never
    // null, below the allocator cursor and naming no nation or body; the owner a
    // nation in the stream; the destination a body in the stream; every enum in
    // range; arrival at or after launch; upkeep finite and non-negative; the
    // unpaid count non-negative. Refused whole otherwise. A v50 (and older)
    // stream ends before it: a world with no space assets.
    if (version >= k_world_save_version_pre_tax) // v51 and v52 carry it
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > max_count)
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            space_asset a;
            entity_id   aid = null_entity;
            if (!r_id(in, aid) || !r_id(in, a.owner)
                || !r_enum(in, a.cls, world_stream_has_stations(version)
                                          ? space_asset_class::station_core // BL-1583: v81 on
                                          : space_asset_class::station_module)
                || !r_id(in, a.dest.body)
                || !r_enum(in, a.dest.slot, space_slot::surface)
                || !r_enum(in, a.state, space_asset_state::lost)
                || !r_i32(in, a.launch_tick) || !r_i32(in, a.arrival_tick)
                || !r_f32(in, a.upkeep) || !r_i32(in, a.unpaid_quarters)
                || !r_f32(in, a.launch_cost))
                return false;
            // The id: ascending, live in the allocator, and owned by NO other
            // entity kind (every store whose key is an entity's own id).
            if (aid == null_entity || (k > 0 && aid <= prev) || aid >= next_entity
                || s.nations.count(aid) != 0 || s.bodies.count(aid) != 0
                || s.tiles.count(aid) != 0 || s.buildings.count(aid) != 0
                || s.markets.count(aid) != 0 || s.units.count(aid) != 0
                || s.population_centres.count(aid) != 0 || legacy.count(aid) != 0)
                return false;
            prev = aid;
            // Owner and destination: a nation; a body with a slot (never the star),
            // in a slot the class can EVER occupy (the home-independent half of
            // space_launch_legal — the home half needs the owner's capital, which
            // a legal launch already checked and nothing later moves).
            const auto dbit = s.bodies.find(a.dest.body);
            if (s.nations.count(a.owner) == 0 || dbit == s.bodies.end()
                || dbit->second.type == body_type::star || !space_slot_legal(a.cls, a.dest.slot))
                return false;
            if (a.arrival_tick < a.launch_tick || !std::isfinite(a.upkeep) || a.upkeep < 0.0f
                || !std::isfinite(a.launch_cost) || a.launch_cost < 0.0f)
                return false;
            // State and unpaid count agree: the step writes 0 for in-transit and
            // active, 1..loss-1 for decaying, and the loss count (<= the ceiling)
            // for lost. The reader cannot see the registry's dial, so it holds the
            // count to the dial's hard ceiling.
            const int32_t u = a.unpaid_quarters;
            const int32_t cap = k_space_quarters_to_loss_ceiling;
            bool state_ok = false;
            switch (a.state)
            {
                case space_asset_state::in_transit: state_ok = (u == 0); break;
                case space_asset_state::active:     state_ok = (u == 0); break;
                case space_asset_state::decaying:   state_ok = (u >= 1 && u <= cap - 1); break;
                case space_asset_state::lost:       state_ok = (u >= 1 && u <= cap); break;
            }
            if (!state_ok)
                return false;
            a.id = aid;
            s.space_assets.emplace_hint(s.space_assets.end(), aid, a);
        }
    }

    // BL-1335 (v52): taxes and Discontent. Untrusted: each names a nation in
    // the stream, strictly ascending, with a tier in 1..5 and a Discontent
    // finite in [0, 1]. Refused whole otherwise. A v51 (and older) stream ends
    // before it: every nation at tier III with no Discontent (the defaults).
    // BL-1407: v52 CARRIES THIS SECTION — the old `>= pre_net` gate skipped a v52
    // stream's tiers (the BL-1404 lane's defect), and is fixed here.
    if (version > k_world_save_version_pre_tax) // v52 and later carry it
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid  = null_entity;
            uint8_t   tier = 0;
            float     d    = 0.0f;
            if (!r_id(in, nid) || !r_u8(in, tier) || !r_f32(in, d))
                return false;
            if (nid == null_entity || (k > 0 && nid <= prev) || s.nations.count(nid) == 0
                || !tax_tier_valid(static_cast<int>(tier)) || !discontent_valid(d))
                return false;
            prev = nid;
            s.nations.at(nid).tax_tier   = static_cast<int>(tier);
            s.nations.at(nid).discontent = d;
        }

        // The returns' taxes. Untrusted: each names a corporation in the stream,
        // strictly ascending, with exactly its return count of finite,
        // non-negative figures. Refused whole otherwise. BL-1407: pre-v56 only.
        uint32_t ccount = 0;
        if (version <= k_world_save_version_pre_books
            && (!r_u32(in, ccount) || ccount > legacy.size()))
            return false;
        entity_id cprev = null_entity;
        for (uint32_t k = 0; k < ccount; ++k)
        {
            entity_id cid = null_entity;
            uint32_t  n   = 0;
            if (!r_id(in, cid) || !r_u32(in, n))
                return false;
            const auto cit = legacy.find(cid);
            if (cid == null_entity || (k > 0 && cid <= cprev) || cit == legacy.end()
                || n != cit->second.returns.size())
                return false;
            cprev = cid;
            for (quarterly_return& q : cit->second.returns)
            {
                float t = 0.0f;
                if (!r_f32(in, t) || !std::isfinite(t) || t < 0.0f)
                    return false;
                q.taxes = t;
            }
        }
    }

    // BL-1337 (v54): the exact nets. Untrusted: each names a corporation in the
    // stream, strictly ascending, with exactly its return count of finite
    // figures, each of which rounds to the f32 slot its record already carried
    // (the writer wrote that slot from this very double). Refused whole
    // otherwise. A v52 (and older) stream ends before it: every net is its slot.
    if (version > k_world_save_version_pre_net && version <= k_world_save_version_pre_books) // v54, v55
    {
        uint32_t ccount = 0;
        if (!r_u32(in, ccount) || ccount > legacy.size())
            return false;
        entity_id cprev = null_entity;
        for (uint32_t k = 0; k < ccount; ++k)
        {
            entity_id cid = null_entity;
            uint32_t  n   = 0;
            if (!r_id(in, cid) || !r_u32(in, n))
                return false;
            const auto cit = legacy.find(cid);
            if (cid == null_entity || (k > 0 && cid <= cprev) || cit == legacy.end()
                || n != cit->second.returns.size())
                return false;
            cprev = cid;
            for (quarterly_return& q : cit->second.returns)
            {
                double v = 0.0;
                // Range-checked before the narrowing cast: a finite double can
                // be an infinite float (io-standing-rules, the seam rule).
                if (!r_f64(in, v) || !std::isfinite(v)
                    || std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max())
                    || static_cast<double>(static_cast<float>(v)) != q.net)
                    return false;
                q.net = v;
            }
        }
    }

    // BL-1404 (v55): the majors. Untrusted: each names a nation in the stream,
    // strictly ascending, never null. Refused whole otherwise. A v54 (and older)
    // stream ends before it and predates the saved fact: its majors are DERIVED
    // from its champions, the rule `is_major_nation` read before this version.
    if (version >= k_world_save_version_pre_books) // v55 and v56
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid))
                return false;
            if (nid == null_entity || (k > 0 && nid <= prev) || s.nations.count(nid) == 0)
                return false;
            prev = nid;
            s.nations.at(nid).is_major = true;
        }
    }
    else
    {
        // v54 and older: a major is a nation home to a SPECIALIST (a non-background
        // corporation) of the stream — the champion rule the saved fact replaced.
        // Keyed writes: order-free.
        for (const auto& [cid, cc] : legacy)
            if (!cc.is_background)
                if (const auto nit = s.nations.find(cc.home_nation); nit != s.nations.end())
                    nit->second.is_major = true;
    }

    // BL-1407 (v56): the nation books. Untrusted: each names a nation in the
    // stream, strictly ascending, never null; reserve and points finite and never
    // negative; the unbooked refund finite and never negative, its opening
    // finite; at most `k_quarterly_return_retention` returns, each read as
    // `r_return` reads one, its taxes finite and never negative, its exact net
    // finite, inside float range, and rounding to the row's f32 slot. Refused
    // whole otherwise.
    if (version >= k_world_save_version_pre_days)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev))
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nation_component& nc = nit->second;
            if (!(r_f32(in, nc.trade_reserve) && r_f32(in, nc.trade_points)
                  && r_f32(in, nc.refund_unbooked) && r_f32(in, nc.refund_opening)
                  && r_vec(in, nc.returns, r_return)))
                return false;
            if (!(std::isfinite(nc.trade_reserve) && nc.trade_reserve >= 0.0f
                  && std::isfinite(nc.trade_points) && nc.trade_points >= 0.0f
                  && std::isfinite(nc.refund_unbooked) && nc.refund_unbooked >= 0.0f
                  && std::isfinite(nc.refund_opening)
                  && nc.returns.size() <= k_quarterly_return_retention))
                return false;
            for (quarterly_return& q : nc.returns)
            {
                float t = 0.0f;
                if (!r_f32(in, t) || !std::isfinite(t) || t < 0.0f)
                    return false;
                q.taxes = t;
            }
            for (quarterly_return& q : nc.returns)
            {
                double v = 0.0;
                if (!r_f64(in, v) || !std::isfinite(v)
                    || std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max())
                    || static_cast<double>(static_cast<float>(v)) != q.net)
                    return false;
                q.net = v;
            }
        }
    }

    // v57 (Ben, 2026-10-24): the construction days. Untrusted: the cursor in
    // [0, 90]; each row names a building in the stream, strictly ascending, never
    // null; days non-negative and bounded, a site's days spanning exactly its
    // ticks_remaining quarters (a complete building holds none); rate in
    // [0, 1000]; paid days in [0, 90]; sub-day progress in [0, 1000); completion
    // day in [0, 90]; share in [0, 1000]. Refused whole otherwise. A v56 (and
    // older) stream ends before it: its cursor is 0 and each site's days are
    // DERIVED from its ticks (`sync_construction_days`, x 90).
    if (version >= k_world_save_version_pre_combat)
    {
        const int qd = k_construction_quarter_days;
        int32_t cursor = 0;
        uint32_t count = 0;
        if (!r_i32(in, cursor) || cursor < 0 || cursor > qd
            || !r_u32(in, count) || count > s.buildings.size())
            return false;
        s.construction_quarter_day = cursor;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id bid = null_entity;
            if (!r_id(in, bid) || bid == null_entity || (k > 0 && bid <= prev))
                return false;
            prev = bid;
            const auto bit = s.buildings.find(bid);
            if (bit == s.buildings.end())
                return false;
            building_component& b = bit->second;
            int32_t days = 0, rate = 0, paid = 0, milli = 0, cday = 0, share = 0, owed = 0;
            float credit = 0.0f;
            if (!(r_i32(in, days) && r_i32(in, rate) && r_i32(in, paid) && r_i32(in, milli)
                  && r_i32(in, cday) && r_i32(in, share) && r_i32(in, owed) && r_f32(in, credit)))
                return false;
            // Ben, 2026-10-25: materials owed are non-negative and bounded; credits
            // paid at placement are finite, non-negative, and held by a site only.
            // BL-1900: the bound was `4 * qd` milli-days, written as "a year" when
            // qd was a 90-day quarter; BL-1642 made qd a 30-day month and it fell
            // to 120 days, which a starved site reaches in play (lockstep_twin,
            // seed 0, a rival site owing 144822 at the ninth played tick) - the
            // game wrote saves its own reader refused. A site owes at most the
            // days it has built, so its build duration: the authored days times
            // the site multiplier (landform up to 2, reach up to 1 + the Lua
            // reach scale, promotion up to 8 - construction.cpp), today at worst
            // a tier-5 centre works on a mountain at the reach edge, 90 x 8 x 2 x
            // 2 = 2880 days. The bound is not tied to those caps, which live in
            // data, so it is a century of days: a sanity bound against a hostile
            // snapshot with an order of magnitude over today's worst site, in
            // days, not in ticks. Raise it if a multiplier ever nears it.
            constexpr int k_owed_bound_milli = 36500 * 1000;
            if (owed < 0 || owed > k_owed_bound_milli || !std::isfinite(credit) || credit < 0.0f
                || (credit > 0.0f && b.ticks_remaining <= 0))
                return false;
            const bool site_ok = (b.ticks_remaining > 0)
                // ceil(days / qd) == ticks_remaining implies days <= ticks * qd;
                // no multiply, so an unchecked ticks_remaining from a hostile
                // snapshot cannot overflow here.
                ? (days > 0 && (days + qd - 1) / qd == b.ticks_remaining)
                : (days == 0);
            if (!site_ok || rate < 0 || rate > 1000 || paid < 0 || paid > qd
                || milli < 0 || milli >= 1000 || cday < 0 || cday > qd || share < 0 || share > 1000)
                return false;
            b.days_remaining        = days;
            b.build_rate_permille   = rate;
            b.build_paid_days       = paid;
            b.build_day_milli       = milli;
            b.completion_day        = cday;
            b.output_share_permille = share;
            b.build_arrears_milli   = owed;
            b.build_credit_paid     = credit;
        }
    }
    else
    {
        // v56 and older: no day state was saved. Keyed writes: order-free.
        for (auto& [bid, b] : s.buildings)
            if (b.ticks_remaining > 0)
                sync_construction_days(b);
    }

    // v58 (BL-1421): the unit combat state. Untrusted: exactly one row per unit in
    // the stream, strictly ascending, never null; establishment in [0, 10^7];
    // readiness and morale in [0, 1000]. Refused whole otherwise. A v57 (and older)
    // stream ends before it: its units keep the struct defaults — no establishment
    // recorded (`unit_establishment` reads the count), full readiness and morale.
    // Read from EVERY stream that carries it (v58 on), as the writer writes it: the
    // gate was `== world_save_version`, which left a v58/v59/v60 stream's unit rows
    // unread and misread the sections after them (fixed with v61).
    if (version >= k_world_save_version_pre_muster)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count != s.units.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev))
                return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            if (uit == s.units.end())
                return false;
            int32_t est = 0, ready = 0, morale = 0;
            if (!(r_i32(in, est) && r_i32(in, ready) && r_i32(in, morale)))
                return false;
            if (est < 0 || est > 10'000'000 || ready < 0 || ready > 1000 || morale < 0 || morale > 1000)
                return false;
            uit->second.establishment      = est;
            uit->second.readiness_permille = ready;
            uit->second.morale_permille    = morale;
        }
    }

    // v59 (BL-1435): the muster queue. Untrusted: ids strictly ascending, each below
    // next_muster_id; base and owner real (the base a building, the owner a nation);
    // days_total in [1, 3650], days_remaining in [-90, days_total]. Refused whole
    // otherwise. A v58 (and older) stream ends before it: the queue is empty.
    if (version >= k_world_save_version_pre_obsolete)
    {
        uint32_t next = 0, count = 0;
        if (!r_u32(in, next) || next == 0 || !r_u32(in, count) || count > 100000)
            return false;
        s.next_muster_id = next;
        s.musters.reserve(count);
        uint32_t prev = 0;
        for (uint32_t k = 0; k < count; ++k)
        {
            muster_order m;
            if (!(r_u32(in, m.id) && r_id(in, m.base) && r_id(in, m.owner) && r_u16(in, m.unit_type)
                  && r_i32(in, m.days_total) && r_i32(in, m.days_remaining)))
                return false;
            if (m.id == 0 || m.id <= prev || m.id >= next
                || s.buildings.find(m.base) == s.buildings.end()
                || s.nations.find(m.owner) == s.nations.end()
                || m.days_total < 1 || m.days_total > 3650
                || m.days_remaining < -90 || m.days_remaining > m.days_total)
                return false;
            prev = m.id;
            s.musters.push_back(m);
        }
    }

    // v60 (BL-1437): the obsolete-row flips. Untrusted: nations strictly ascending,
    // each in the stream, each with 1..roster-size rows strictly ascending and every
    // row a real roster index. Refused whole otherwise. A v59 (and older) stream ends
    // before it: every nation reads the defaults.
    if (version >= k_world_save_version_pre_refit)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        const std::size_t rows = unit_roster_table().size();
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t n = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, n)
                || n == 0 || n > rows)
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            std::vector<uint16_t> v(n);
            for (uint32_t i = 0; i < n; ++i)
                if (!r_u16(in, v[i]) || v[i] >= rows || (i > 0 && v[i] <= v[i - 1]))
                    return false;
            nit->second.roster_obsolete_flips = std::move(v);
        }
    }

    // v61 (refit to a newer type, Ben 2026-10-27): the refits. Untrusted: units strictly
    // ascending, each in the stream; the target a real roster row other than the unit's
    // own; days left in [1, 3650]. Refused whole otherwise. A v60 (and older) stream
    // ends before it: no unit refits.
    if (version >= k_world_save_version_pre_fronts)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        const std::size_t rows = unit_roster_table().size();
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            uint16_t target = 0;
            int32_t days = 0;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev)
                || !r_u16(in, target) || !r_i32(in, days))
                return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            // BL-1434: from v64 a DESIGN refit keeps its row (checked against its refit
            // design once the designs section is read); before v64 a refit always
            // changed the row.
            if (uit == s.units.end() || target >= rows
                || (target == uit->second.type && version < k_world_save_version_pre_air)
                || days < 1 || days > 3650)
                return false;
            uit->second.refit_type = target;
            uit->second.refit_days = days;
        }
    }

    // v62 (BL-1427, fronts): the assignments, then the orders. Untrusted: units strictly
    // ascending, each in the stream, each key a tile the unit's own nation holds; orders
    // strictly ascending by (nation, key), each nation in the stream, each key a tile it
    // holds, each order push (hold is never stored). Refused whole otherwise. A v61 (and
    // older) stream ends before it: no unit is assigned and every front holds.
    // BL-1502: a front key is a tile of the nation's OWN SIDE of the line, which since v78
    // can be ground it occupies, or (a span wholly claimed, fronts.hpp) a tile across it.
    // The occupation section reads last, so a v78 key its nation does not own is held
    // back and judged once the layer is in (below).
    std::vector<std::pair<entity_id, entity_id>> front_keys_to_judge; // (tile, nation)
    if (version >= k_world_save_version_pre_tile)
    {
        const auto held_by = [&](entity_id tile, entity_id nation) {
            const auto it = s.tile_to_nation.find(tile);
            if (nation == null_entity || s.tiles.count(tile) == 0)
                return false;
            if (it != s.tile_to_nation.end() && it->second == nation)
                return true;
            if (version < k_world_save_version_occupation)
                return false;
            front_keys_to_judge.emplace_back(tile, nation);
            return true;
        };
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity, key = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_id(in, key))
                return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            if (uit == s.units.end() || !held_by(key, uit->second.owner))
                return false;
            uit->second.front = key;
        }
        uint32_t orders = 0;
        if (!r_u32(in, orders) || orders > s.tiles.size())
            return false;
        std::vector<front_order_entry> v;
        v.reserve(orders);
        for (uint32_t k = 0; k < orders; ++k)
        {
            front_order_entry e;
            uint8_t o = 0;
            if (!r_id(in, e.nation) || !r_id(in, e.key) || !r_u8(in, o))
                return false;
            if (o != static_cast<uint8_t>(front_order::push) || s.nations.count(e.nation) == 0
                || !held_by(e.key, e.nation))
                return false;
            if (!v.empty() && (e.nation < v.back().nation
                               || (e.nation == v.back().nation && e.key <= v.back().key)))
                return false;
            e.order = front_order::push;
            v.push_back(e);
        }
        s.front_orders = std::move(v);
    }

    // v63 (BL-1443, tile contact): each battle's attacking stack. Untrusted: one entry
    // per battle, each strictly ascending and a subset of that battle's attacker units.
    // Refused whole otherwise. A v62 (and older) stream ends before it: no battle has
    // an attacking stack, so none advances.
    if (version >= k_world_save_version_pre_designs)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count != s.battles.size())
            return false;
        for (active_battle& b : s.battles)
        {
            std::vector<entity_id> v;
            if (!r_ids(in, v))
                return false;
            for (std::size_t k = 0; k < v.size(); ++k)
                if ((k > 0 && v[k] <= v[k - 1])
                    || std::find(b.attacker_units.begin(), b.attacker_units.end(), v[k])
                           == b.attacker_units.end())
                    return false;
            b.attacking_units = std::move(v);
        }
    }

    // v64 (BL-1434, unit designs): nations' designs, units' kit, musters' kit.
    // Untrusted: nations strictly ascending and in the stream, each with 1..catalogue
    // ids strictly ascending, every id a NON-BASE catalogue item, at most one per
    // (class, slot); units strictly ascending and in the stream, each off base kit,
    // its kit a design its class can hold and its refit design one only while it
    // refits; muster orders in issue order, each a real order, off base kit, holding
    // a design its row's class can hold. Refused whole otherwise. A v63 (and older)
    // stream ends before it: every nation and unit fields base kit.
    if (version >= k_world_save_version_pre_air)
    {
        const std::vector<kit_item>& cat = kit_catalogue();
        const std::vector<roster_row>& table = unit_roster_table();
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t n = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, n)
                || n == 0 || n > cat.size())
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            std::vector<uint16_t> v(n);
            std::set<std::pair<int, int>> slots;
            for (uint32_t i = 0; i < n; ++i)
            {
                if (!r_u16(in, v[i]) || v[i] >= cat.size() || (i > 0 && v[i] <= v[i - 1])
                    || kit_variant_of(v[i]) == 0
                    || !slots.insert({static_cast<int>(cat[v[i]].cls), cat[v[i]].slot}).second)
                    return false;
            }
            nit->second.unit_design_kit = std::move(v);
        }

        if (!r_u32(in, count) || count > s.units.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            unit_design kit, refit;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev))
                return false;
            for (uint8_t& v : kit.fit) if (!r_u8(in, v)) return false;
            for (uint8_t& v : refit.fit) if (!r_u8(in, v)) return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            if (uit == s.units.end() || (kit.is_base() && refit.is_base()))
                return false;
            unit_component& u = uit->second;
            if (u.type >= table.size() || !design_valid(land_class_for(table[u.type]), kit))
                return false;
            if (!refit.is_base()
                && (!unit_refitting(u) || u.refit_type >= table.size()
                    || !design_valid(land_class_for(table[u.refit_type]), refit)))
                return false;
            u.kit       = kit;
            u.refit_kit = refit;
        }
        // A refit that keeps its row must change the design, or it changes nothing.
        for (const auto& [uid, u] : s.units)
            if (unit_refitting(u) && u.refit_type == u.type && u.refit_kit == u.kit)
                return false;

        if (!r_u32(in, count) || count > s.musters.size())
            return false;
        std::size_t at = 0; // musters are matched in issue order
        for (uint32_t k = 0; k < count; ++k)
        {
            uint32_t id = 0;
            unit_design kit;
            if (!r_u32(in, id))
                return false;
            for (uint8_t& v : kit.fit) if (!r_u8(in, v)) return false;
            while (at < s.musters.size() && s.musters[at].id != id)
                ++at;
            if (at == s.musters.size() || kit.is_base())
                return false;
            muster_order& m = s.musters[at++];
            if (m.unit_type >= table.size() || !design_valid(land_class_for(table[m.unit_type]), kit))
                return false;
            m.kit = kit;
        }
    }

    // v65 (BL-1449, air combat): the wings, the superiority map, the reveal set, the
    // hit bank, the air designs, the damaged buildings. Untrusted: every list strictly
    // ascending in its key; a wing's owner a nation in the stream, its row a real air
    // row, its HP / morale / supply / muster days inside their domains, its kit a design
    // its class can hold, its mission real, with 1..8 provinces strictly ascending iff
    // it has one; superiority entries positive, for nations in the stream; reveals and
    // banks name units in the stream; an air design holds only non-base air items, at
    // most one per (class, slot); a condition is a real building's, in [0, 999].
    // Refused whole otherwise. A v64 (and older) stream ends before it: no air, every
    // building whole.
    if (version > k_world_save_version_pre_air) // v65 on (was `== world_save_version`; BL-1453)
    {
        constexpr uint32_t k_max = 1u << 22;
        uint32_t count = 0;
        if (!r_u32(in, count) || count > k_max)
            return false;
        const std::size_t air_rows = air_roster_table().size();
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id wid = null_entity;
            air_wing wg;
            uint8_t mission = 0;
            uint32_t n = 0;
            if (!r_id(in, wid) || wid == null_entity || (k > 0 && wid <= prev)
                || !r_id(in, wg.owner) || !r_id(in, wg.airbase) || !r_u16(in, wg.type)
                || !r_i32(in, wg.hp_ppm) || !r_i32(in, wg.morale_permille)
                || !r_i32(in, wg.supply_factor_permille) || !r_i32(in, wg.muster_days))
                return false;
            for (uint8_t& v : wg.kit.fit) if (!r_u8(in, v)) return false;
            if (!r_u8(in, mission) || !r_u32(in, n))
                return false;
            prev = wid;
            // BL-1449 fix round: the id is one the world handed out and no other
            // entity holds; the airbase is a building in the stream.
            if (wid >= next_entity || s.units.count(wid) != 0 || s.buildings.count(wid) != 0
                || s.nations.count(wid) != 0 || s.tiles.count(wid) != 0 || s.markets.count(wid) != 0
                || s.bodies.count(wid) != 0)
                return false;
            if (s.nations.count(wg.owner) == 0 || s.buildings.count(wg.airbase) == 0 || wg.type >= air_rows
                || wg.hp_ppm < 0 || wg.hp_ppm > k_wing_hp_full
                || wg.morale_permille < 0 || wg.morale_permille > 1000
                || wg.supply_factor_permille < 0 || wg.supply_factor_permille > 1000
                || wg.muster_days < 0 || wg.muster_days > 3650
                || !air_design_valid(air_roster_table()[wg.type].cls, wg.kit)
                || mission >= static_cast<uint8_t>(air_mission_count)
                || n > k_air_mission_provinces_max
                || ((mission == 0) != (n == 0)))
                return false;
            wg.mission = static_cast<air_mission>(mission);
            wg.provinces.resize(n);
            for (uint32_t i = 0; i < n; ++i)
                if (!r_u32(in, wg.provinces[i]) || wg.provinces[i] == 0 || wg.provinces[i] == no_province
                    || (i > 0 && wg.provinces[i] <= wg.provinces[i - 1]))
                    return false;
            s.wings.emplace(wid, std::move(wg));
        }

        if (!r_u32(in, count) || count > k_max)
            return false;
        for (uint32_t k = 0; k < count; ++k)
        {
            uint32_t prov = 0;
            entity_id nid = null_entity;
            int32_t v = 0;
            if (!r_u32(in, prov) || !r_id(in, nid) || !r_i32(in, v) || v <= 0
                || s.nations.count(nid) == 0)
                return false;
            const std::pair<uint32_t, entity_id> key{prov, nid};
            if (!s.air_superiority.empty() && !(s.air_superiority.rbegin()->first < key))
                return false;
            s.air_superiority.emplace(key, v);
        }

        if (!r_u32(in, count) || count > k_max)
            return false;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id viewer = null_entity, unit = null_entity;
            if (!r_id(in, viewer) || !r_id(in, unit) || s.nations.count(viewer) == 0
                || s.units.count(unit) == 0)
                return false;
            const std::pair<entity_id, entity_id> key{viewer, unit};
            if (!s.air_revealed.empty() && !(*s.air_revealed.rbegin() < key))
                return false;
            s.air_revealed.insert(key);
        }

        if (!r_u32(in, count) || count > k_max)
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            int32_t a = 0, b = 0;
            if (!r_id(in, uid) || (k > 0 && uid <= prev) || !r_i32(in, a) || !r_i32(in, b)
                || s.units.count(uid) == 0 || a < 0 || b < 0)
                return false;
            prev = uid;
            s.air_hit_bank.emplace(uid, std::make_pair(a, b));
        }

        const std::vector<air_kit_item>& acat = air_kit_catalogue();
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t n = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, n)
                || n == 0 || n > acat.size())
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            std::vector<uint16_t> v(n);
            std::set<std::pair<int, int>> slots;
            for (uint32_t i = 0; i < n; ++i)
                if (!r_u16(in, v[i]) || v[i] >= acat.size() || (i > 0 && v[i] <= v[i - 1])
                    || air_kit_variant_of(v[i]) == 0
                    || !slots.insert({static_cast<int>(acat[v[i]].cls), acat[v[i]].slot}).second)
                    return false;
            nit->second.air_design_kit = std::move(v);
        }

        if (!r_u32(in, count) || count > s.buildings.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id bid = null_entity;
            int32_t c = 0;
            if (!r_id(in, bid) || (k > 0 && bid <= prev) || !r_i32(in, c) || c < 0 || c > 999)
                return false;
            prev = bid;
            const auto bit = s.buildings.find(bid);
            if (bit == s.buildings.end())
                return false;
            bit->second.condition_permille = c;
        }
    }

    // v66 (BL-1452, carried supplies): every unit off full. Untrusted: units strictly
    // ascending and in the stream, each actually off full, stocks in [0, 1000], carry in
    // [0, 180) and non-zero only on a starving unit (food 0) — the only records the
    // writer and the supply day can produce. Refused whole otherwise. A v65 (and older)
    // stream ends before it: every unit's stocks are full.
    if (version > k_world_save_version_pre_supplies) // v66 on
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            int32_t food = 0, ammo = 0, equip = 0, carry = 0, rf = 0, ra = 0, re = 0, share = 0;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev)
                || !r_i32(in, food) || !r_i32(in, ammo) || !r_i32(in, equip) || !r_i32(in, carry)
                || !r_i32(in, rf) || !r_i32(in, ra) || !r_i32(in, re) || !r_i32(in, share))
                return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            const auto in_pm = [](int32_t v) { return v >= 0 && v <= 1000; };
            // A remainder is below one per-mille, and a full stock carries none (the
            // step clamps it away), so a remainder on a full stock is not a record the
            // writer can produce.
            const auto rem_ok = [](int32_t stock, int32_t rem) {
                return rem >= 0 && rem < k_supply_remainder_unit && (stock < 1000 || rem == 0);
            };
            if (uit == s.units.end() || !in_pm(food) || !in_pm(ammo) || !in_pm(equip)
                || carry < 0 || carry >= k_starvation_days || (carry != 0 && food != 0)
                || !rem_ok(food, rf) || !rem_ok(ammo, ra) || !rem_ok(equip, re) || !in_pm(share))
                return false;
            unit_component& u = uit->second;
            u.food_permille       = food;
            u.ammo_permille       = ammo;
            u.equipment_permille  = equip;
            u.starvation_carry    = carry;
            u.food_remainder      = rf;
            u.ammo_remainder      = ra;
            u.equipment_remainder = re;
            u.lp_share_permille   = share;
            if (unit_supplies_full(u))
                return false; // only units off full are written
        }
    }

    // v67 (BL-1453): land recon's battle state and the carry. Untrusted: unit rows
    // strictly ascending, each a unit in the stream, carries in [0, 2^30], the tile day
    // >= -1, not all at their defaults; exactly one recon stock per battle, in
    // [0, 2^30]. Refused whole
    // otherwise. A v66 (and older) stream ends before it: every remainder 0, every unit
    // on its tile since before any stamp, every live battle's recon stock at full sight
    // (`legacy_battle_recon_milli`).
    if (version >= k_world_save_version_battle_carry)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            int32_t rc = 0, hc = 0, since = -1;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev)
                || !r_i32(in, rc) || !r_i32(in, hc) || !r_i32(in, since))
                return false;
            prev = uid;
            if (rc < 0 || hc < 0 || rc > (1 << 30) || hc > (1 << 30) || since < -1
                || (rc == 0 && hc == 0 && since == -1))
                return false;
            const auto uit = s.units.find(uid);
            if (uit == s.units.end())
                return false;
            uit->second.battle_ready_carry = rc;
            uit->second.battle_hp_carry    = hc;
            uit->second.tile_since_day     = since;
        }
        uint32_t nb = 0;
        if (!r_u32(in, nb) || nb != s.battles.size())
            return false;
        for (active_battle& b : s.battles)
        {
            int32_t v = 0;
            if (!r_i32(in, v) || v < 0 || v > (1 << 30))
                return false;
            b.attacker_recon_milli = v;
        }
    }
    else
    {
        // A pre-v67 stream carries no recon stock: a battle already in progress loads
        // SEEN, never blinded by the load (cold review).
        for (active_battle& b : s.battles)
            b.attacker_recon_milli = legacy_battle_recon_milli(s, b);
    }

    // v68 (BL-1432 / BL-1458): Alarm and the emitters' gathered conduct. Untrusted:
    // Alarm rows strictly ascending, each a row the sentiment map holds, finite and
    // non-zero; then no row may be wholly neutral. Pending events between two
    // distinct nations of the stream, with an in-range kind and a finite magnitude,
    // at most `sentiment_max_records`; trade pairs strictly ascending, non-null and
    // distinct, landed values finite and positive, streak counts within the window. Refused
    // whole otherwise. A v67 (and older) stream ends before it: every Alarm 0, nothing
    // pending.
    if (alarm_section)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.sentiment.pairs.size())
            return false;
        std::pair<entity_id, entity_id> prev{ null_entity, null_entity };
        for (uint32_t k = 0; k < count; ++k)
        {
            std::pair<entity_id, entity_id> key{ null_entity, null_entity };
            float a = 0.0f;
            if (!r_id(in, key.first) || !r_id(in, key.second) || !r_f32(in, a)
                || (k > 0 && !(prev < key)) || !std::isfinite(a) || a == 0.0f)
                return false;
            prev = key;
            const auto it = s.sentiment.pairs.find(key);
            if (it == s.sentiment.pairs.end())
                return false;
            it->second.alarm = a;
        }
        for (const auto& [key, v] : s.sentiment.pairs)
            if (v.neutral())
                return false; // a stored neutral row cannot have been written

        uint32_t pending = 0;
        if (!r_u32(in, pending) || pending > sentiment_max_records)
            return false;
        s.sentiment_pending.reserve(pending);
        for (uint32_t k = 0; k < pending; ++k)
        {
            sentiment_event e;
            uint8_t kind = 0;
            if (!r_id(in, e.observer) || !r_id(in, e.subject) || !r_u8(in, kind)
                || !r_f32(in, e.magnitude)
                || kind >= world_stream_sentiment_kinds(version) || !std::isfinite(e.magnitude)
                || e.observer == e.subject
                || s.nations.count(e.observer) == 0 || s.nations.count(e.subject) == 0)
                return false; // only nations are queued (sentiment_emitters.cpp)
            e.kind = static_cast<sentiment_factor_kind>(kind);
            s.sentiment_pending.push_back(e);
        }

        uint32_t landed = 0;
        if (!r_u32(in, landed) || landed > sentiment_max_records)
            return false;
        prev = { null_entity, null_entity };
        for (uint32_t k = 0; k < landed; ++k)
        {
            std::pair<entity_id, entity_id> key{ null_entity, null_entity };
            float v = 0.0f;
            if (!r_id(in, key.first) || !r_id(in, key.second) || !r_f32(in, v)
                || key.first == null_entity || key.second == null_entity || key.first == key.second
                || (k > 0 && !(prev < key)) || !std::isfinite(v) || !(v > 0.0f))
                return false;
            prev = key;
            s.sentiment_trade_landed.emplace(key, v);
        }

        uint32_t streaks = 0;
        if (!r_u32(in, streaks) || streaks > sentiment_max_records)
            return false;
        prev = { null_entity, null_entity };
        for (uint32_t k = 0; k < streaks; ++k)
        {
            std::pair<entity_id, entity_id> key{ null_entity, null_entity };
            uint8_t traded = 0, idle = 0, armed = 0;
            if (!r_id(in, key.first) || !r_id(in, key.second)
                || !r_u8(in, traded) || !r_u8(in, idle) || !r_u8(in, armed)
                || key.first == null_entity || key.second == null_entity || key.first == key.second
                || (k > 0 && !(prev < key)) || traded > sentiment_trade_window
                || idle > sentiment_trade_window || armed > 1
                || (armed == 0 && traded == 0)) // the fold erases such a pair
                return false;
            prev = key;
            s.sentiment_trade_streaks.emplace(key, sentiment_trade_streak{ traded, idle, armed != 0 });
        }
    }

    // v69 (BL-1459, BL-1428): THE WARS. Untrusted: every party a nation in the
    // stream and the two distinct; war keys strictly ascending (one war per pair,
    // never both directions); goals 1..3 (the defender's 0..3, non-empty exactly
    // when answered), strictly ascending, never 0 or no_province (a goal may name a
    // province an in-play merge has since removed, so existence is not required);
    // losses >= 0; exhaustion finite in [0, 100]; truces keyed canonically and
    // ascending; one offer per open war, from one of its parties, with legal-shaped
    // terms; history ends in range; residual finite in (0, 100], nations ascending.
    // Refused whole otherwise. A v67 stream ends before it: a world with no wars.
    if (version >= k_world_save_version_war)
    {
        const auto nation_ok = [&s](entity_id n) {
            return n != null_entity && s.nations.find(n) != s.nations.end();
        };
        const auto r_provs = [&in](std::vector<uint32_t>& v, std::size_t lo, std::size_t hi) {
            uint32_t n = 0;
            if (!r_u32(in, n) || n < lo || n > hi)
                return false;
            v.clear();
            for (uint32_t k = 0; k < n; ++k)
            {
                uint32_t p = 0;
                if (!r_u32(in, p) || p == 0 || p == no_province || (k > 0 && p <= v.back()))
                    return false;
                v.push_back(p);
            }
            return true;
        };
        const auto exh_ok = [](float v) { return std::isfinite(v) && v >= 0.0f && v <= 100.0f; };
        // A quarter's field days are at most its days (share <= 1 a day).
        const auto days_ok = [](float v) {
            return std::isfinite(v) && v >= 0.0f && v <= static_cast<float>(k_construction_quarter_days);
        };
        const std::size_t pairs_max = s.nations.size() * s.nations.size();

        uint32_t nw = 0;
        if (!r_u32(in, nw) || nw > pairs_max)
            return false;
        const bool sides = world_stream_has_war_joiners(version); // BL-1706 (v97)
        for (uint32_t k = 0; k < nw; ++k)
        {
            war_record r;
            uint8_t answered = 0;
            if (!r_id(in, r.declarer) || !r_id(in, r.defender) || !r_u8(in, answered)
                || !r_i32(in, r.opened_tick) || !r_i32(in, r.opened_day)
                || !r_i64(in, r.declarer_men_lost) || !r_i64(in, r.defender_men_lost)
                || !r_f32(in, r.declarer_exhaustion) || !r_f32(in, r.defender_exhaustion)
                || !r_f32(in, r.declarer_field_days) || !r_f32(in, r.defender_field_days)
                || !r_provs(r.declarer_goals, sides ? 0 : 1, k_war_goals_max)
                || !r_provs(r.defender_goals, 0, k_war_goals_max))
                return false;
            // BL-1706 (v97): the sides. Untrusted: a joiner is a nation of the stream,
            // not a leader, once, side 0 or 1, goals 0..3 strictly ascending, losses >= 0,
            // exhaustion and field days in range, joined ticks non-decreasing; a request's
            // asker is no member, side 0 or 1, goals 1..3, askers strictly ascending; a
            // refusal's asker no member, strictly ascending, tick >= 0; a separate offer's
            // joiner a joiner of THIS war, strictly ascending, offered by it or the other
            // side's leader, its terms legal-shaped; every pair across hostile both ways.
            if (sides)
            {
                if (!r_i64(in, r.departed_men_lost[0]) || !r_i64(in, r.departed_men_lost[1])
                    || r.departed_men_lost[0] < 0 || r.departed_men_lost[1] < 0)
                    return false;
                uint32_t nj = 0;
                if (!r_u32(in, nj) || nj > s.nations.size())
                    return false;
                for (uint32_t j = 0; j < nj; ++j)
                {
                    war_member m;
                    if (!r_id(in, m.nation) || !r_u8(in, m.side) || !r_provs(m.goals, 0, k_war_goals_max)
                        || !r_i64(in, m.men_lost) || !r_f32(in, m.exhaustion) || !r_f32(in, m.field_days)
                        || !r_i32(in, m.joined_tick))
                        return false;
                    if (!nation_ok(m.nation) || m.side > 1 || war_side(r, m.nation) >= 0 || m.men_lost < 0
                        || !exh_ok(m.exhaustion) || !days_ok(m.field_days)
                        || (!r.joiners.empty() && m.joined_tick < r.joiners.back().joined_tick))
                        return false;
                    r.joiners.push_back(std::move(m));
                }
                const std::pair<entity_id, entity_id> wkey{ r.declarer, r.defender };
                uint32_t nq = 0;
                if (!r_u32(in, nq) || nq > s.nations.size())
                    return false;
                entity_id prev = null_entity;
                for (uint32_t j = 0; j < nq; ++j)
                {
                    entity_id asker = null_entity;
                    join_request q;
                    if (!r_id(in, asker) || !r_u8(in, q.side) || !r_provs(q.goals, 1, k_war_goals_max)
                        || !r_i32(in, q.tick))
                        return false;
                    if (!nation_ok(asker) || q.side > 1 || war_side(r, asker) >= 0 || (j > 0 && asker <= prev))
                        return false;
                    prev = asker;
                    s.join_requests.emplace(war_join_key_t{ wkey, asker }, std::move(q));
                }
                uint32_t nf = 0;
                if (!r_u32(in, nf) || nf > s.nations.size())
                    return false;
                for (uint32_t j = 0; j < nf; ++j)
                {
                    entity_id asker = null_entity;
                    int32_t tick = 0;
                    if (!r_id(in, asker) || !r_i32(in, tick) || !nation_ok(asker) || tick < 0
                        || war_side(r, asker) >= 0 || (j > 0 && asker <= prev))
                        return false;
                    prev = asker;
                    s.join_refusals.emplace(war_join_key_t{ wkey, asker }, tick);
                }
                uint32_t ns = 0;
                if (!r_u32(in, ns) || ns > r.joiners.size())
                    return false;
                for (uint32_t j = 0; j < ns; ++j)
                {
                    entity_id joiner = null_entity;
                    peace_offer o;
                    uint8_t kind = 0;
                    if (!r_id(in, joiner) || !r_id(in, o.offerer) || !r_i32(in, o.offered_tick)
                        || !r_u8(in, kind) || !r_id(in, o.terms.gainer)
                        || !r_provs(o.terms.provinces, 0, k_war_goals_max))
                        return false;
                    const int js = war_side(r, joiner);
                    if (js < 0 || joiner == r.declarer || joiner == r.defender || kind > peace_kind_max
                        || (j > 0 && joiner <= prev))
                        return false;
                    prev = joiner;
                    const entity_id leader = war_leader(r, 1 - js);
                    o.terms.kind = static_cast<peace_kind>(kind);
                    const bool shape_ok = o.terms.kind == peace_kind::white
                        ? (o.terms.gainer == null_entity && o.terms.provinces.empty())
                        : ((o.terms.gainer == joiner || o.terms.gainer == leader) && !o.terms.provinces.empty());
                    if (!shape_ok || (o.offerer != joiner && o.offerer != leader))
                        return false;
                    s.separate_peace_offers.emplace(std::make_pair(joiner, leader), std::move(o));
                }
                for (const war_member& m : r.joiners)
                    for (const entity_id x : war_side_members(r, 1 - m.side))
                        if (s.corp_hostile_pairs.count({ m.nation, x }) == 0
                            || s.corp_hostile_pairs.count({ x, m.nation }) == 0)
                            return false;
            }
            if (answered > 1 || !nation_ok(r.declarer) || !nation_ok(r.defender)
                || r.declarer == r.defender || r.declarer_men_lost < 0 || r.defender_men_lost < 0
                || !exh_ok(r.declarer_exhaustion) || !exh_ok(r.defender_exhaustion)
                || !days_ok(r.declarer_field_days) || !days_ok(r.defender_field_days)
                || (sides ? (answered == 0 && !r.defender_goals.empty())
                          : ((answered == 1) != !r.defender_goals.empty())))
                return false;
            // A war's hostility is its gate (RELATIONS.md § 7): the declarer's row
            // toward the defender always stands, and the defender's once it answered.
            if (s.corp_hostile_pairs.count({ r.declarer, r.defender }) == 0
                || (answered == 1 && s.corp_hostile_pairs.count({ r.defender, r.declarer }) == 0))
                return false;
            // BL-1562 (RELATIONS.md § 7, Ben 2026-11-09): a declaration of war makes BOTH
            // sides hostile, so the defender's row stands whether or not it answered. A
            // stream of that format must carry it: one without is refused. A stream
            // written before that ruling carries an unanswered war with one row; it loads
            // with both, and the defender's row is written as `write_hostility` writes it:
            // a standing friendship offer between the pair drops either way. (The
            // friendship itself the declarer's row already excludes.)
            if (world_stream_has_ended(version)) // not the space line, written before the ruling
            {
                if (s.corp_hostile_pairs.count({ r.defender, r.declarer }) == 0)
                    return false;
            }
            else if (s.corp_hostile_pairs.insert({ r.defender, r.declarer }).second)
            {
                s.corp_friend_offers.erase({ r.defender, r.declarer });
                s.corp_friend_offers.erase({ r.declarer, r.defender });
            }
            r.answered = answered == 1;
            const std::pair<entity_id, entity_id> key{r.declarer, r.defender};
            if (!s.wars.empty() && !(s.wars.rbegin()->first < key))
                return false;
            s.wars.emplace(key, std::move(r));
        }
        // One war per pair: never both directions (a reversed twin may arrive on
        // either side of it in ascending order, so this is checked once all are in).
        for (const auto& [key, r] : s.wars)
            if (s.wars.count({key.second, key.first}) != 0)
                return false;
        // BL-1706: a pair stands across in at most one war.
        {
            std::set<std::pair<entity_id, entity_id>> across;
            for (const auto& [key, r] : s.wars)
                for (const entity_id a : war_side_members(r, 0))
                    for (const entity_id b : war_side_members(r, 1))
                        if (!across.insert({ std::min(a, b), std::max(a, b) }).second)
                            return false;
        }

        uint32_t nt = 0;
        if (!r_u32(in, nt) || nt > pairs_max)
            return false;
        for (uint32_t k = 0; k < nt; ++k)
        {
            entity_id a = null_entity, b = null_entity;
            int32_t expiry = 0;
            if (!r_id(in, a) || !r_id(in, b) || !r_i32(in, expiry))
                return false;
            if (!nation_ok(a) || !nation_ok(b) || !(a < b))
                return false;
            const std::pair<entity_id, entity_id> key{a, b};
            if (!s.truces.empty() && !(s.truces.rbegin()->first < key))
                return false;
            s.truces.emplace(key, expiry);
        }

        uint32_t no = 0;
        if (!r_u32(in, no) || no > s.wars.size())
            return false;
        for (uint32_t k = 0; k < no; ++k)
        {
            entity_id dec = null_entity, def = null_entity;
            peace_offer o;
            uint8_t kind = 0;
            if (!r_id(in, dec) || !r_id(in, def) || !r_id(in, o.offerer)
                || !r_i32(in, o.offered_tick) || !r_u8(in, kind) || !r_id(in, o.terms.gainer)
                || !r_provs(o.terms.provinces, 0, k_war_goals_max))
                return false;
            const std::pair<entity_id, entity_id> key{dec, def};
            if (kind > peace_kind_max || s.wars.count(key) == 0
                || (o.offerer != dec && o.offerer != def)
                || (!s.peace_offers.empty() && !(s.peace_offers.rbegin()->first < key)))
                return false;
            o.terms.kind = static_cast<peace_kind>(kind);
            const bool shape_ok = o.terms.kind == peace_kind::white
                ? (o.terms.gainer == null_entity && o.terms.provinces.empty())
                : ((o.terms.gainer == dec || o.terms.gainer == def) && !o.terms.provinces.empty());
            if (!shape_ok)
                return false;
            s.peace_offers.emplace(key, std::move(o));
        }

        uint32_t nh = 0;
        if (!r_u32(in, nh) || nh > (1u << 20))
            return false;
        for (uint32_t k = 0; k < nh; ++k)
        {
            war_history_entry h;
            uint8_t end = 0;
            if (!r_id(in, h.declarer) || !r_id(in, h.defender) || !r_i32(in, h.opened_tick)
                || !r_i32(in, h.closed_tick) || !r_u8(in, end) || !r_id(in, h.gainer)
                || !r_i32(in, h.final_score)
                || !r_provs(h.ceded, 0, sides ? std::size_t{ 1 } << 16 : k_war_goals_max)) // BL-1706: a capitulation may hand more
                return false;
            if (end > war_end_max || !nation_ok(h.declarer) || !nation_ok(h.defender)
                || h.declarer == h.defender || h.final_score < -100 || h.final_score > 100)
                return false;
            h.end = static_cast<war_end>(end);
            s.war_history.push_back(std::move(h));
        }

        uint32_t nc = 0;
        if (!r_u32(in, nc) || nc > (1u << 20))
            return false;
        for (uint32_t k = 0; k < nc; ++k)
        {
            province_cession c;
            if (!r_id(in, c.from) || !r_id(in, c.to) || !r_u32(in, c.province) || !r_i32(in, c.tick))
                return false;
            if (!nation_ok(c.from) || !nation_ok(c.to) || c.from == c.to || c.province == 0
                || c.province == no_province)
                return false;
            s.province_cessions.push_back(c);
        }

        uint32_t nr = 0;
        if (!r_u32(in, nr) || nr > s.nations.size())
            return false;
        for (uint32_t k = 0; k < nr; ++k)
        {
            entity_id n = null_entity;
            float v = 0.0f;
            if (!r_id(in, n) || !r_f32(in, v))
                return false;
            if (!nation_ok(n) || !std::isfinite(v) || v <= 0.0f || v > 100.0f
                || (!s.war_exhaustion_residual.empty()
                    && !(s.war_exhaustion_residual.rbegin()->first < n)))
                return false;
            s.war_exhaustion_residual.emplace(n, v);
        }
    }

    // world_save_version 70 (BL-1418): THE EMBARGOES. Each pair names two distinct
    // standing nations, strictly ascending (the writer's set order), at most one
    // per ordered pair. Refused whole otherwise. A v69 stream ends before it: a
    // world with no embargo.
    if (version >= k_world_save_version_embargo)
    {
        uint32_t ne = 0;
        if (!r_count(in, ne) || ne > s.nations.size() * s.nations.size())
            return false;
        for (uint32_t k = 0; k < ne; ++k)
        {
            entity_id a = null_entity, b = null_entity;
            if (!r_id(in, a) || !r_id(in, b))
                return false;
            const std::pair<entity_id, entity_id> key{ a, b };
            if (a == null_entity || b == null_entity || a == b || s.nations.count(a) == 0
                || s.nations.count(b) == 0
                || (!s.nation_embargoes.empty() && !(*s.nation_embargoes.rbegin() < key)))
                return false;
            s.nation_embargoes.insert(key);
        }
    }

    // world_save_version 71 (BL-1460): THE GENERATION CAPITALS. One record per nation
    // of the stream, strictly ascending, each tile null or a tile of the stream.
    // Refused whole otherwise. A v70 (or older) stream ends before it: each nation's
    // generation capital is its capital (no cession could stand before v69).
    if (version >= k_world_save_version_gen_capital)
    {
        uint32_t nn = 0;
        if (!r_count(in, nn) || nn != s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < nn; ++k)
        {
            entity_id nid = null_entity, tile = null_entity;
            if (!r_id(in, nid) || !r_id(in, tile))
                return false;
            const auto nit = s.nations.find(nid);
            if (nid == null_entity || (k > 0 && nid <= prev) || nit == s.nations.end()
                || (tile != null_entity && s.tiles.count(tile) == 0))
                return false;
            prev = nid;
            nit->second.generation_capital_tile = tile;
        }
    }
    else
        for (auto& [nid, nc] : s.nations)
            nc.generation_capital_tile = nc.capital_tile;

    // v72 (BL-1463, recruits; MILITARY.md § Recruits): the recruit pools and the centres'
    // head carry. Untrusted: nation rows strictly ascending, each a nation in the stream,
    // both pools in [0, 2^30] and not both 0; centre rows strictly ascending, each a
    // centre in the stream, the carry in [1, 999]. Refused whole otherwise. A v71 (and
    // older) stream ends before it: every pool empty, every carry 0.
    if (version >= k_world_save_version_recruits)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            int32_t land = 0, air = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev)
                || !r_i32(in, land) || !r_i32(in, air))
                return false;
            prev = nid;
            if (land < 0 || air < 0 || land > (1 << 30) || air > (1 << 30) || (land == 0 && air == 0))
                return false;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nit->second.land_recruits = land;
            nit->second.air_recruits  = air;
        }
        uint32_t nc = 0;
        if (!r_u32(in, nc) || nc > s.population_centres.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < nc; ++k)
        {
            entity_id cid = null_entity;
            int32_t carry = 0;
            if (!r_id(in, cid) || cid == null_entity || (k > 0 && cid <= prev) || !r_i32(in, carry))
                return false;
            prev = cid;
            if (carry < 1 || carry > 999)
                return false;
            const auto cit = s.population_centres.find(cid);
            if (cit == s.population_centres.end())
                return false;
            cit->second.recruit_heads_taken = carry;
        }
    }

    // v73 (Ben, 2026-11-02, ports make sea recruits): the sea pools. Untrusted: rows
    // strictly ascending, each a nation in the stream, the pool in [1, 2^30]. Refused
    // whole otherwise. A v72 (and older) stream ends before it: every sea pool empty.
    if (version >= k_world_save_version_sea_recruits)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            int32_t sea = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_i32(in, sea))
                return false;
            prev = nid;
            if (sea < 1 || sea > (1 << 30))
                return false;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nit->second.sea_recruits = sea;
        }
    }

    // v75 (BL-1480, NR-1120): the peace refusals. Untrusted: rows strictly ascending
    // (offerer, receiver), two distinct nations of the stream with an open war between
    // them, the tick >= 0. Refused whole otherwise. A v74 (and older) stream ends before
    // it: no refusals.
    if (version >= k_world_save_version_refusals)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > 2 * s.nations.size() * s.nations.size()) // BL-1706: pairs across
            return false;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id a = null_entity, b = null_entity;
            int32_t tick = 0;
            if (!r_id(in, a) || !r_id(in, b) || !r_i32(in, tick))
                return false;
            const std::pair<entity_id, entity_id> key{ a, b };
            if (a == null_entity || b == null_entity || a == b || tick < 0
                || s.nations.count(a) == 0 || s.nations.count(b) == 0
                || !at_war(s, a, b) // BL-1706: across in a war, leaders or joiners
                || (!s.peace_refusals.empty() && !(s.peace_refusals.rbegin()->first < key)))
                return false;
            s.peace_refusals.emplace(key, tick);
        }
    }

    // v77 (BL-1470): the sentiment provenance. Untrusted, validated against the rows
    // already read (`read_sentiment_provenance`); refused whole otherwise. A v76 (and
    // older) stream ends before it: no row names a contributor or a seeded war.
    if (version >= k_world_save_version_contributors
        && !read_sentiment_provenance(s.sentiment, in, s.sentiment.contributions, s.sentiment.seeds,
                                      world_stream_sentiment_kinds(version)))
        return false;

    // v78 (BL-1502): the occupation layer. Untrusted: tiles strictly ascending, each with
    // an owner in the stream, its occupier a different nation of the stream with an open
    // war against that owner. Refused whole otherwise. A v77 (and older) stream ends
    // before it: nothing is occupied.
    if (version >= k_world_save_version_occupation)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.tiles.size())
            return false;
        // BL-1772: from v104 the pair is (tile, rightful owner) over the occupier's ground;
        // before it, (tile, occupier) over the rightful owner's, moved below.
        const bool owns = version >= k_world_save_version_occupier_owns;
        std::map<std::pair<entity_id, entity_id>, std::vector<entity_id>> legacy; // (owner, occupier)
        entity_id last = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id tile = null_entity, other = null_entity;
            if (!r_id(in, tile) || !r_id(in, other))
                return false;
            const auto own = s.tile_to_nation.find(tile);
            const auto occupied_tile = s.tiles.find(tile); // water is taken only where a road crosses it
            if (occupied_tile == s.tiles.end()
                || (is_water(occupied_tile->second.substrate) && !tile_has_road(occupied_tile->second))
                || own == s.tile_to_nation.end() || own->second == other
                || s.nations.count(other) == 0
                || !at_war(s, other, own->second) // BL-1706: across in a war
                || (k > 0 && !(last < tile)))
                return false;
            last = tile;
            if (owns)
                s.tile_rightful_owner.emplace(tile, other);
            else
                legacy[{ own->second, other }].push_back(tile);
        }
        for (const auto& [pair, tiles] : legacy) // ascending (owner, occupier), tiles ascending
        {
            for (const entity_id tile : tiles)
                s.tile_rightful_owner.emplace(tile, pair.first);
            // No re-anchor: a v103 front key already sat on the map as it now stands
            // (owner or occupier), so the stored keys and orders carry over untouched.
            transfer_tiles(s, pair.first, pair.second, tiles, /*reanchor_first=*/false);
        }

        // The front keys held back above: each is a tile its nation holds, or one with a
        // hex side onto ground it holds. Refused whole otherwise.
        if (!front_keys_to_judge.empty())
        {
            std::map<std::tuple<entity_id, int, int>, entity_id> at;
            for (const auto& [tid, tc] : s.tiles) // one writer per cell: order cannot reach it
                at[std::make_tuple(tc.body, tc.grid_x, tc.grid_y)] = tid;
            for (const auto& [tile, nation] : front_keys_to_judge)
            {
                bool ok = s.tile_controller(tile) == nation;
                const tile_component& tc = s.tiles.at(tile);
                const auto bit = s.bodies.find(tc.body);
                const int gw = bit != s.bodies.end() ? bit->second.grid_width : 0;
                for (int side = 0; side < 6 && !ok && gw > 0; ++side)
                {
                    hex_neighbors::coord c = hex_neighbors::neighbour(tc.grid_x, tc.grid_y, side);
                    c.gx = ((c.gx % gw) + gw) % gw;
                    const auto n = at.find(std::make_tuple(tc.body, c.gx, c.gy));
                    ok = n != at.end() && s.tile_controller(n->second) == nation;
                }
                if (!ok)
                    return false;
            }
        }
    }

    // v79 (BL-1504): the defend orders. Untrusted: units strictly ascending, each in the
    // stream, each province in the stream, each post a tile of it. Refused whole otherwise.
    // A v78 (and older) stream ends before it: no unit defends.
    if (version >= k_world_save_version_defend)
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity, post = null_entity;
            uint32_t prov = 0;
            if (!r_id(in, uid) || !r_u32(in, prov) || !r_id(in, post))
                return false;
            const auto uit = s.units.find(uid);
            const province* pr = s.provinces.find(prov);
            if (uit == s.units.end() || (k > 0 && uid <= prev) || pr == nullptr
                || std::find(pr->tiles.begin(), pr->tiles.end(), post) == pr->tiles.end())
                return false;
            // What the verb refuses (corp_verb::defend_province, defend_post_for): a row that
            // holds no land post, a unit on a front, a post on no ground of its nation's, or
            // on water with no road. A cession ends the order with the ground (war.cpp).
            const auto& rows = unit_roster_table();
            const auto post_tile = s.tiles.find(post);
            const auto post_own  = s.tile_to_nation.find(post);
            // BL-1772: a post its nation holds, or one it is the rightful owner of (an enemy
            // occupies it) - `end_lost_defend_posts`' own test.
            if (uit->second.type >= rows.size()
                || (rows[uit->second.type].domains & domain_bit(traversal_domain::land)) == 0
                || uit->second.front != null_entity
                || post_tile == s.tiles.end() || post_own == s.tile_to_nation.end()
                || (post_own->second != uit->second.owner && s.tile_legal_owner(post) != uit->second.owner)
                || (is_water(post_tile->second.substrate) && !tile_has_road(post_tile->second)))
                return false;
            prev = uid;
            uit->second.defend_province = prov;
            uit->second.defend_post     = post;
        }
        // BL-1505: the lane heads. Each names a convoy of the stream, in the stream's order,
        // and a tile on the body the stream holds. Refused whole otherwise.
        uint32_t heads = 0;
        if (!r_u32(in, heads) || heads > s.convoys.size())
            return false;
        std::size_t cursor = 0;
        for (uint32_t k = 0; k < heads; ++k)
        {
            uint32_t id = 0;
            entity_id head = null_entity;
            if (!r_u32(in, id) || !r_id(in, head) || head == null_entity || s.tiles.count(head) == 0)
                return false;
            while (cursor < s.convoys.size() && s.convoys[cursor].id != id)
                ++cursor;
            if (cursor == s.convoys.size())
                return false;
            s.convoys[cursor++].lane_head = head;
        }
    }

    // v80 (BL-1539): the research books. Untrusted: each row names a nation in the
    // stream, strictly ascending, never null; its unbooked debits and booked research
    // finite, never negative, inside float range; its count exactly the returns the
    // stream gave that nation. Refused whole otherwise. A v79 (and older) stream ends
    // before it, and the naval branch's v81 never held it: nothing unbooked, and no
    // return booked research.
    if (world_stream_has_research_books(version))
    {
        const auto debit_ok = [](double v) {
            return std::isfinite(v) && v >= 0.0
                && v <= static_cast<double>(std::numeric_limits<float>::max());
        };
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev))
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nation_component& nc = nit->second;
            uint32_t n = 0;
            if (!(r_f64(in, nc.research_unbooked) && r_f64(in, nc.upkeep_unbooked) && r_u32(in, n))
                || !debit_ok(nc.research_unbooked) || !debit_ok(nc.upkeep_unbooked)
                || n != nc.returns.size())
                return false;
            for (quarterly_return& q : nc.returns)
                if (!r_f32(in, q.research) || !std::isfinite(q.research) || q.research < 0.0f)
                    return false;
        }
    }
    else
    {
        rescale_site_days_to_research_books(s);
    }

    // v81 and v88 on (BL-1430): the ships, after the research books in v88. Untrusted: ids strictly ascending and no other entity's; the
    // owner a nation; the home a port of the stream, or an id it no longer holds (torn down
    // since, for the upkeep pass to resolve) but never another kind of building; the tile
    // sea; the route a contiguous sea path from it; the zone non-land provinces ascending;
    // the mission one the class works; every number in its domain. Refused whole otherwise.
    // A stream without the naval sections (v80, v82, v83 and older): no ship.
    if (world_stream_has_naval(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > 1000000u)
            return false;
        entity_id prev = null_entity;
        const auto water = [&](entity_id t) {
            const auto it = s.tiles.find(t);
            return it != s.tiles.end() && is_sea(it->second.substrate);
        };
        const auto adjacent = [&](entity_id from, entity_id to) {
            const tile_component& a = s.tiles.at(from);
            const tile_component& b = s.tiles.at(to);
            const auto bit = s.bodies.find(a.body);
            if (a.body != b.body || bit == s.bodies.end())
                return false;
            const int gw = bit->second.grid_width;
            if (gw <= 0)
                return false;
            for (int side = 0; side < 6; ++side)
            {
                const hex_neighbors::coord n = hex_neighbors::neighbour(a.grid_x, a.grid_y, side);
                if (n.gy == b.grid_y && ((n.gx % gw) + gw) % gw == b.grid_x)
                    return true;
            }
            return false;
        };
        const sea_params ship_rules = mil != nullptr ? mil->sea : default_sea_params();
        std::set<entity_id> aboard_seen; // BL-1531: no unit is aboard two ships
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id sid = null_entity;
            sea_ship sh;
            uint8_t returning = 0, mission = 0;
            uint32_t n = 0, steps = 0;
            if (!r_id(in, sid) || (k > 0 && sid <= prev)
                || !r_id(in, sh.owner) || !r_id(in, sh.home_port) || !r_id(in, sh.tile)
                || !r_u16(in, sh.type) || !r_i32(in, sh.hp_ppm) || !r_i32(in, sh.morale_permille)
                || !r_i32(in, sh.supply_factor_permille) || !r_i32(in, sh.muster_days)
                || !r_i32(in, sh.sail_bank_permille) || !r_u8(in, returning))
                return false;
            for (uint8_t& v : sh.kit.fit)
                if (!r_u8(in, v))
                    return false;
            // BL-1527: the design must be one its class can hold, and v80 held base kit only.
            if (sh.type >= ship_roster_table().size()
                || !ship_design_valid(ship_roster_table()[sh.type].cls, sh.kit))
                return false;
            if (version < k_world_save_version_ship_kit)
                for (const uint8_t v : sh.kit.fit)
                    if (v != 0)
                        return false;
            if (!r_u8(in, mission) || !r_u32(in, n))
                return false;
            prev = sid;
            const auto port = s.buildings.find(sh.home_port);
            if (sid == null_entity || sid >= next_entity || s.units.count(sid) != 0 || s.buildings.count(sid) != 0
                || s.nations.count(sid) != 0 || s.tiles.count(sid) != 0 || s.markets.count(sid) != 0
                || s.bodies.count(sid) != 0 || s.wings.count(sid) != 0
                || s.nations.count(sh.owner) == 0
                || sh.home_port == null_entity || sh.home_port >= next_entity
                || (port != s.buildings.end() && port->second.type != building_type::port)
                || !water(sh.tile)
                || sh.type >= ship_roster_table().size()
                || sh.hp_ppm <= 0 || sh.hp_ppm > k_ship_hp_full
                || sh.morale_permille < 0 || sh.morale_permille > 1000
                || sh.supply_factor_permille < 0 || sh.supply_factor_permille > 1000
                || sh.muster_days < 0 || sh.muster_days > 3650
                || sh.sail_bank_permille < 0 || sh.sail_bank_permille > 100000
                || returning > 1 || mission >= static_cast<uint8_t>(sea_mission_count)
                || n > k_sea_mission_provinces_max || ((mission == 0) != (n == 0)))
                return false;
            if (mission != 0
                && (ship_rules.cls[static_cast<std::size_t>(ship_roster_table()[sh.type].cls)].missions
                    & sea_mission_bit(static_cast<sea_mission>(mission))) == 0)
                return false;
            sh.returning = returning != 0;
            sh.mission   = static_cast<sea_mission>(mission);
            sh.provinces.resize(n);
            for (uint32_t i = 0; i < n; ++i)
                if (!r_u32(in, sh.provinces[i]) || s.provinces.find(sh.provinces[i]) == nullptr
                    || province_kind_of(s, sh.provinces[i]) == province_kind::land
                    || (i > 0 && sh.provinces[i] <= sh.provinces[i - 1]))
                    return false;
            if (!r_u32(in, steps) || steps > s.tiles.size())
                return false;
            sh.route.resize(steps);
            for (uint32_t i = 0; i < steps; ++i)
                if (!r_id(in, sh.route[i]) || !water(sh.route[i])
                    || !adjacent(i == 0 ? sh.tile : sh.route[i - 1], sh.route[i]))
                    return false;
            if (version >= k_world_save_version_ship_kit) // BL-1527: a refit is a muster with no mission
            {
                uint8_t refitting = 0;
                if (!r_u8(in, refitting) || refitting > 1
                    || (refitting != 0 && (sh.muster_days <= 0 || mission != 0)))
                    return false;
                sh.refitting = refitting != 0;
                // BL-1531: a transport's landing and its passengers, each no other entity's and
                // a land row with every number in its domain. Refused whole otherwise.
                uint32_t carried = 0;
                if (!r_id(in, sh.landing_tile) || !r_i32(in, sh.landing_days) || !r_u32(in, carried)
                    || sh.landing_days < 0 || sh.landing_days > 3650 || carried > 1000u)
                    return false;
                const bool is_transport = ship_roster_table()[sh.type].cls == ship_class::transport;
                if (sh.landing_tile != null_entity)
                {
                    const auto lt = s.tiles.find(sh.landing_tile);
                    if (!is_transport || lt == s.tiles.end() || is_water(lt->second.substrate))
                        return false;
                }
                if (carried != 0 && !is_transport)
                    return false;
                const auto per_mille = [](int32_t v) { return v >= 0 && v <= 1000; };
                entity_id prev_aboard = null_entity;
                for (uint32_t c = 0; c < carried; ++c)
                {
                    entity_id uid = null_entity;
                    unit_component u;
                    u.owner = sh.owner;
                    u.position = null_entity;
                    if (!r_id(in, uid) || !r_i32(in, u.count) || !r_u16(in, u.type)
                        || !r_i32(in, u.supply_factor_permille) || !r_id(in, u.muster_base)
                        || !r_i32(in, u.establishment) || !r_i32(in, u.readiness_permille)
                        || !r_i32(in, u.morale_permille))
                        return false;
                    for (uint8_t& v : u.kit.fit)
                        if (!r_u8(in, v))
                            return false;
                    if (!r_i32(in, u.food_permille) || !r_i32(in, u.ammo_permille)
                        || !r_i32(in, u.equipment_permille) || !r_i32(in, u.starvation_carry)
                        || !r_i32(in, u.food_remainder) || !r_i32(in, u.ammo_remainder)
                        || !r_i32(in, u.equipment_remainder) || !r_i32(in, u.lp_share_permille))
                        return false;
                    const auto& land_rows = unit_roster_table();
                    if (uid == null_entity || uid >= next_entity || (c > 0 && uid <= prev_aboard)
                        || s.units.count(uid) != 0 || s.buildings.count(uid) != 0 || s.ships.count(uid) != 0
                        || uid == sid || !aboard_seen.insert(uid).second
                        || u.count <= 0 || u.type >= land_rows.size()
                        || (land_rows[u.type].domains & domain_bit(traversal_domain::land)) == 0
                        || !design_valid(land_class_for(land_rows[u.type]), u.kit)
                        || u.muster_base >= next_entity || u.establishment < 0
                        || !per_mille(u.supply_factor_permille) || !per_mille(u.readiness_permille)
                        || !per_mille(u.morale_permille) || !per_mille(u.food_permille)
                        || !per_mille(u.ammo_permille) || !per_mille(u.equipment_permille)
                        || !per_mille(u.lp_share_permille) || u.starvation_carry < 0
                        || u.food_remainder < 0 || u.ammo_remainder < 0 || u.equipment_remainder < 0)
                        return false;
                    prev_aboard = uid;
                    sh.aboard.emplace_back(uid, std::move(u));
                }
            }
            s.ships.emplace(sid, std::move(sh));
        }
    }

    // v81 (BL-1527): the live ship designs. Untrusted: nations ascending and of the stream;
    // ids ascending, non-base, at most one per (class, slot). A stream without the naval sections has none.
    if (world_stream_has_naval(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        const std::vector<ship_kit_item>& scat = ship_kit_catalogue();
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t n = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, n)
                || n == 0 || n > scat.size())
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            std::vector<uint16_t> v(n);
            std::set<std::pair<int, int>> slots;
            for (uint32_t i = 0; i < n; ++i)
                if (!r_u16(in, v[i]) || v[i] >= scat.size() || (i > 0 && v[i] <= v[i - 1])
                    || ship_kit_variant_of(v[i]) == 0
                    || !slots.insert({static_cast<int>(scat[v[i]].cls), scat[v[i]].slot}).second)
                    return false;
            nit->second.ship_design_kit = std::move(v);
        }
        // BL-1530. Untrusted: ascending, each a tile of the stream. Not refused for holding no
        // standing port: one idled or torn down since the last sea day is a legal state, the
        // set is read per port and re-derived that next day.
        uint32_t closed = 0;
        if (!r_u32(in, closed) || closed > s.tiles.size())
            return false;
        s.closed_ports.clear();
        entity_id prev_tile = null_entity;
        for (uint32_t k = 0; k < closed; ++k)
        {
            entity_id t = null_entity;
            if (!r_id(in, t) || (k > 0 && t <= prev_tile) || s.tiles.count(t) == 0)
                return false;
            prev_tile = t;
            s.closed_ports.insert(t);
        }
        // BL-1531: the surf. A transport the writer dropped leaves its name here for the sea day
        // to read as gone.
        uint32_t surf = 0;
        if (!r_u32(in, surf) || surf > s.units.size())
            return false;
        entity_id prev_surf = null_entity;
        for (uint32_t k = 0; k < surf; ++k)
        {
            entity_id uid = null_entity, ship = null_entity;
            if (!r_id(in, uid) || !r_id(in, ship) || (k > 0 && uid <= prev_surf)
                || ship == null_entity || ship >= next_entity)
                return false;
            const auto it = s.units.find(uid);
            if (it == s.units.end())
                return false;
            prev_surf = uid;
            it->second.landing_ship = ship;
        }
        // BL-1533: the sightings. Untrusted: strictly ascending pairs, each a nation of the
        // stream and a ship of the stream that is not its own.
        uint32_t sightings = 0;
        if (!r_u32(in, sightings) || sightings > s.nations.size() * std::max<std::size_t>(1, s.ships.size()))
            return false;
        s.sea_sightings.clear();
        std::pair<entity_id, entity_id> prev_seen{null_entity, null_entity};
        for (uint32_t k = 0; k < sightings; ++k)
        {
            std::pair<entity_id, entity_id> p{null_entity, null_entity};
            if (!r_id_pair(in, p) || (k > 0 && p <= prev_seen) || s.nations.count(p.first) == 0)
                return false;
            const auto sit = s.ships.find(p.second);
            if (sit == s.ships.end() || sit->second.owner == p.first)
                return false;
            prev_seen = p;
            s.sea_sightings.insert(p);
        }
    }

    // v82 (POPULATION_GROWTH_RATE): the growth carry, after the naval sections in v88. Untrusted: rows strictly
    // ascending, each a centre of the stream, the carry finite and in (0, 1).
    // Refused whole otherwise. A v80 or v81 (and older) stream lacks it: every
    // carry 0, which is what a centre that never grew at a rate holds.
    if (world_stream_has_growth_carry(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.population_centres.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id cid = null_entity;
            float carry = 0.0f;
            if (!r_id(in, cid) || cid == null_entity || (k > 0 && cid <= prev) || !r_f32(in, carry))
                return false;
            prev = cid;
            if (!std::isfinite(carry) || !(carry > 0.0f) || !(carry < 1.0f))
                return false;
            const auto cit = s.population_centres.find(cid);
            if (cit == s.population_centres.end())
                return false;
            cit->second.growth_carry = carry;
        }
    }

    // v83 (BL-1562), after the v82 carry: the ended nations. Untrusted: each names a nation of the stream,
    // strictly ascending, never null, that owns no tile, fields no unit and is party to
    // no open war - what elimination leaves - and (fix round, cold review) that keeps
    // nothing else elimination clears: no hostility, friendship, friendship-offer,
    // embargo or peace-offer row and no sentiment row naming it; no law it enacted, no
    // trade, convoy, wing, muster or front order of its own; no building or space asset;
    // no positive treasury; no live capital. Refused whole otherwise (the scratch world
    // is dropped, so nothing lands). A v82 (or v80, and older) stream ends before it: no
    // nation has ended.
    if (world_stream_has_ended(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev))
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end() || !nit->second.tiles.empty())
                return false;
            for (const auto& [tile, owner] : s.tile_to_nation)
                if (owner == nid)
                    return false;
            for (const auto& [uid, u] : s.units)
                if (u.owner == nid)
                    return false;
            for (const auto& [key, war] : s.wars)
                if (war_side(war, nid) >= 0) // BL-1706: a joiner too
                    return false;
            for (const auto& [k, q] : s.join_requests)
                if (k.second == nid)
                    return false;
            for (const auto& [k, t] : s.join_refusals)
                if (k.second == nid)
                    return false;
            const auto names = [nid](const std::pair<entity_id, entity_id>& k) {
                return k.first == nid || k.second == nid;
            };
            for (const auto* table : { &s.corp_hostile_pairs, &s.corp_friend_pairs, &s.corp_friend_offers,
                                       &s.nation_embargoes })
                for (const auto& k : *table)
                    if (names(k))
                        return false;
            for (const auto& [k, o] : s.peace_offers)
                if (names(k))
                    return false;
            for (const auto& [k, o] : s.separate_peace_offers)
                if (names(k))
                    return false;
            for (const auto& [k, v] : s.sentiment.pairs)
                if (names(k))
                    return false;
            for (const auto& [k, v] : s.sentiment.contributions)
                if (names(k))
                    return false;
            for (const law& l : s.laws)
                if (l.enacting_nation == nid)
                    return false;
            for (const standing_trade& t : s.trades)
                if (t.owner == nid)
                    return false;
            for (const convoy_component& c : s.convoys)
                if (c.corp == nid)
                    return false;
            for (const auto& [wid, wg] : s.wings)
                if (wg.owner == nid)
                    return false;
            for (const muster_order& m : s.musters)
                if (m.owner == nid)
                    return false;
            for (const front_order_entry& f : s.front_orders)
                if (f.nation == nid)
                    return false;
            for (const auto& [aid, a] : s.space_assets)
                if (a.owner == nid)
                    return false;
            // The naval merge: no ship, sighting or ship design of its own (the naval
            // sections precede this one in a v88 stream).
            for (const auto& [sid, sh] : s.ships)
                if (sh.owner == nid)
                    return false;
            for (const auto& seen : s.sea_sightings)
                if (seen.first == nid)
                    return false;
            const nation_component& enc = nit->second;
            if (!enc.state_assets.empty() || enc.treasury > 0.0f || enc.capital_tile != null_entity
                || !enc.ship_design_kit.empty())
                return false;
            nit->second.ended = true;
        }
    }

    // v89 (BL-1431), after the ended nations: the missiles. Untrusted: magazines of live
    // nations of the stream, ascending, each count in [0, 64] and not all zero; then
    // interceptor stocks of the stream's air defence units owned by a nation, ascending,
    // each in [1, 24]. Refused whole otherwise. A v88 stream ends before it: nothing stocked.
    if (world_stream_has_missiles(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev))
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end() || nit->second.ended)
                return false;
            std::array<int32_t, 3> mag{};
            bool any = false;
            for (int32_t& c : mag)
            {
                if (!r_i32(in, c) || c < 0 || c > k_missile_magazine_cap)
                    return false;
                any = any || c > 0;
            }
            if (!any)
                return false;
            s.missile_magazines.emplace(nid, mag);
        }
        if (!r_u32(in, count) || count > s.units.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            int32_t c = 0;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_i32(in, c)
                || c < 1 || c > k_interceptor_cap)
                return false;
            prev = uid;
            const auto uit = s.units.find(uid);
            if (uit == s.units.end() || s.nations.count(uit->second.owner) == 0
                || unit_land_class(uit->second) != land_class::air_defence)
                return false;
            s.interceptor_stocks.emplace(uid, c);
        }
    }

    // The space merge (v93): the space line's sections follow the missiles, in its own
    // order; a readable space-line stream (v84..v87, v90..v92) carries those up to its
    // version, and every other stream before v93 none of them.

    // v81 (BL-1583, BL-1585): the stations. Untrusted, and cross-checked whole once all
    // four parts are read: every id ascending and never null; a station's owner a
    // nation, its node an orbital node of a non-star body, its level in range and its
    // slot count its grid's; its core its own id, a station_core asset of the same owner
    // at the node's body, in the centre slot and nowhere else; every other slot null or
    // a station_module asset of the station, of a fittable kind, not lost, at that index,
    // and in one slot only; a truss names its station (or a lost one) and no slot; a live
    // module or truss names a live station; crew in [0, pool max]; a refit -1 or >= 0; a
    // template's nation a nation, its names 1..64 bytes strictly ascending, at most 64,
    // each a level in range, one fittable-or-empty kind per slot and the centre empty;
    // a pool in [1, max]. Refused whole otherwise. A v80 (and older) stream ends before it.
    if (world_stream_has_stations(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.space_assets.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            space_station st;
            entity_id sid = null_entity;
            if (!r_id(in, sid) || !r_id(in, st.owner) || !r_id(in, st.core) || !r_id(in, st.node.body)
                || !r_enum(in, st.node.kind, orbital_node_kind::l5) || !r_u8(in, st.level)
                || !r_ids(in, st.slots))
                return false;
            if (sid == null_entity || (k > 0 && sid <= prev) || st.core != sid
                || s.nations.count(st.owner) == 0 || !orbital_node_is_orbital(st.node.kind)
                || st.level > k_station_max_level
                || st.slots.size() != static_cast<std::size_t>(st.width() * st.height()))
                return false;
            const auto bit = s.bodies.find(st.node.body);
            if (bit == s.bodies.end() || bit->second.type == body_type::star)
                return false;
            prev  = sid;
            st.id = sid;
            s.stations.emplace_hint(s.stations.end(), sid, std::move(st));
        }

        if (!r_u32(in, count) || count > s.space_assets.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id aid = null_entity, station = null_entity;
            int32_t slot = 0, crew = 0, refit = 0;
            uint8_t module = 0;
            if (!r_id(in, aid) || !r_id(in, station) || !r_i32(in, slot) || !r_u8(in, module)
                || !r_i32(in, crew) || !r_i32(in, refit))
                return false;
            const auto ait = s.space_assets.find(aid);
            if (aid == null_entity || (k > 0 && aid <= prev) || ait == s.space_assets.end()
                || slot < -1 || slot > std::numeric_limits<int16_t>::max()
                || crew < 0 || crew > k_astronaut_pool_max || refit < -1)
                return false;
            prev = aid;
            space_asset& a = ait->second;
            a.station = station;
            a.station_slot = static_cast<int16_t>(slot);
            a.module = module;
            a.crew = crew;
            a.refit_done_tick = refit;
            if (!asset_has_station_fields(a)) // a record of all defaults is never written
                return false;
        }

        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t  m = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev)
                || s.nations.count(nid) == 0 || !r_u32(in, m) || m == 0
                || m > k_station_templates_per_nation)
                return false;
            prev = nid;
            auto& mine = s.station_templates[nid];
            std::string last;
            for (uint32_t j = 0; j < m; ++j)
            {
                std::string name;
                station_template t;
                if (!r_str(in, name) || !r_u8(in, t.level) || !r_bytes(in, t.kinds))
                    return false;
                if (name.empty() || name.size() > k_station_template_name_max
                    || (j > 0 && !(last < name)) || t.level > k_station_max_level)
                    return false;
                const int lw = station_grid_width(t.level), lh = station_grid_height(t.level);
                if (t.kinds.size() != static_cast<std::size_t>(lw * lh)
                    || t.kinds[static_cast<std::size_t>((lh / 2) * lw + lw / 2)] != k_no_station_module)
                    return false;
                for (const uint8_t kd : t.kinds)
                    if (kd != k_no_station_module && kd >= station_fittable_kind_count)
                        return false;
                last = name;
                mine.emplace_hint(mine.end(), std::move(name), std::move(t));
            }
        }

        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            int32_t   n = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_i32(in, n)
                || n < 1 || n > k_astronaut_pool_max)
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nit->second.astronauts = n;
        }

        // The cross-check. Each station's slots, then each asset's own claim.
        std::set<entity_id> slotted;
        for (const auto& [sid, st] : s.stations)
        {
            const auto cit = s.space_assets.find(sid);
            if (cit == s.space_assets.end() || cit->second.cls != space_asset_class::station_core
                || cit->second.owner != st.owner || cit->second.dest.body != st.node.body
                || cit->second.state == space_asset_state::lost || cit->second.station != sid
                || cit->second.station_slot != st.centre())
                return false;
            for (int i = 0; i < static_cast<int>(st.slots.size()); ++i)
            {
                const entity_id e = st.slots[static_cast<std::size_t>(i)];
                if (i == st.centre())
                {
                    if (e != sid)
                        return false;
                    continue;
                }
                if (e == null_entity)
                    continue;
                const auto mit = s.space_assets.find(e);
                if (mit == s.space_assets.end() || !slotted.insert(e).second)
                    return false;
                const space_asset& a = mit->second;
                if (a.cls != space_asset_class::station_module || a.station != sid || a.owner != st.owner
                    || a.dest.body != st.node.body || a.station_slot != i
                    || a.module >= station_fittable_kind_count || a.state == space_asset_state::lost)
                    return false;
            }
        }
        for (const auto& [aid, a] : s.space_assets)
        {
            const bool station_class = a.cls == space_asset_class::station_core
                                    || a.cls == space_asset_class::station_module;
            if (!station_class)
            {
                // Only a station's parts carry station fields (crew included, for now).
                if (asset_has_station_fields(a))
                    return false;
                continue;
            }
            if (a.refit_done_tick >= 0 && (a.cls != space_asset_class::station_module
                                           || a.station_slot < 0))
                return false;
            const bool lost = a.state == space_asset_state::lost;
            if (a.cls == space_asset_class::station_core)
            {
                // A live core is its station's (checked above); a lost one has none.
                if (a.module != k_no_station_module || a.station != aid
                    || (!lost && s.stations.count(aid) == 0) || (lost && s.stations.count(aid) != 0))
                    return false;
                continue;
            }
            // A station_module: a module, a truss, or (a pre-station record) neither.
            if (a.station == null_entity)
            {
                if (a.module != k_no_station_module || a.station_slot != -1)
                    return false;
                continue;
            }
            if (a.module == static_cast<uint8_t>(station_module_kind::truss))
            {
                if (a.station_slot != -1 || (!lost && s.stations.count(a.station) == 0))
                    return false;
                continue;
            }
            if (a.module >= station_fittable_kind_count)
                return false;
            // A live module sits in its station's slot (checked above); a lost one in none.
            if (!lost && slotted.count(aid) == 0)
                return false;
            if (lost && slotted.count(aid) != 0)
                return false;
        }
    }

    // v82 (BL-1612): the Early Space tree. Untrusted: ids ascending, each a nation
    // with a nation_tech entry (the v47 map above); the held set no wider than this
    // build's tree and no bit past its written count; every queued node in the tree,
    // queued once and not already held; never an empty record (the writer skips
    // those). Refused whole otherwise. A v81 (and older) stream ends before it.
    if (world_stream_has_early_space(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nation_tech.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t  nodes = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, nodes)
                || nodes > static_cast<uint32_t>(io::es::node_count))
                return false;
            prev = nid;
            const auto tit = s.nation_tech.find(nid);
            if (tit == s.nation_tech.end())
                return false;
            nation_tech_state& st = tit->second;
            st.es_held.reset();
            for (uint32_t base = 0; base < nodes; base += 32)
            {
                uint32_t word = 0;
                if (!r_u32(in, word))
                    return false;
                for (uint32_t b = 0; b < 32; ++b)
                {
                    if ((word & (1u << b)) == 0)
                        continue;
                    if (base + b >= nodes)
                        return false; // a bit past the written count
                    st.es_held.set(base + b);
                }
            }
            if (!r_vec(in, st.es_queue, [](std::istream& is, uint16_t& q) { return r_u16(is, q); }))
                return false;
            std::bitset<io::es::node_count> queued;
            for (const uint16_t q : st.es_queue)
            {
                if (q >= static_cast<uint16_t>(io::es::node_count) || queued.test(q) || st.es_held.test(q))
                    return false; // outside the tree, queued twice, or queued while held
                queued.set(q);
            }
            if (st.es_empty())
                return false; // the writer never writes an empty record
        }
    }

    // v83 (BL-1581, BL-1586, BL-1587): the space nodes and the pending orders.
    // Untrusted, cross-checked whole (see world_save.hpp's v83 entry). A v82 (and
    // older) stream ends before it: its nodes are DERIVED from what it does carry.
    if (world_stream_has_space_nodes(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count != s.space_assets.size())
            return false;
        auto ait = s.space_assets.begin(); // the store is ascending; so is the section
        for (uint32_t k = 0; k < count; ++k, ++ait)
        {
            entity_id aid = null_entity;
            space_asset& a = ait->second;
            uint8_t role = 0; // retired (Ben, 2026-12-28): 1..4 in an older stream; checked and dropped
            if (!r_id(in, aid) || aid != ait->first || !r_id(in, a.node.body)
                || !r_enum(in, a.node.kind, orbital_node_kind::l5)
                || !r_u8(in, role) || role > 4)
                return false;
            if (a.node.body != a.dest.body || space_slot_of(a.node.kind) != a.dest.slot
                || (a.cls != space_asset_class::satellite && role != 0))
                return false;
            // A live station part sits at its station's node.
            if (a.station != null_entity && a.state != space_asset_state::lost)
            {
                const auto sit = s.stations.find(a.station);
                if (sit != s.stations.end() && sit->second.node != a.node)
                    return false;
            }
        }

        // BL-1801 (v106): signal delay is retired and the queue with it. A v106 stream
        // writes both words zero; an older stream's pending orders are validated as they
        // always were, then DROPPED (an order waiting for a signal is not applied on load).
        uint32_t next_order_id = 0;
        if (!r_u32(in, next_order_id) || !r_u32(in, count))
            return false;
        if (world_stream_signal_retired(version) && (next_order_id != 0 || count != 0))
            return false;
        constexpr uint32_t k_legacy_space_orders_max = 4096;
        if (count > k_legacy_space_orders_max)
            return false;
        // The verbs the retired rule delayed: an older stream queued none other.
        const auto legacy_delayed = [](uint8_t verb) {
            switch (static_cast<space_verb>(verb))
            {
                case space_verb::fit_module:
                case space_verb::remove_module:
                case space_verb::refit_module:
                case space_verb::apply_template:
                case space_verb::upgrade_station:
                case space_verb::retask_satellite:
                case space_verb::move_satellite:
                    return true;
                default:
                    return false;
            }
        };
        uint32_t last_id = 0;
        for (uint32_t k = 0; k < count; ++k)
        {
            uint32_t      id       = 0;
            int32_t       due_tick = 0;
            uint8_t       role = 0; // the retired satellite role
            space_command c;
            if (!r_u32(in, id) || !r_i32(in, due_tick) || !r_id(in, c.nation) || !r_u8(in, c.verb)
                || !r_u8(in, c.cls) || !r_u8(in, role) || !r_id(in, c.node_body)
                || !r_u8(in, c.node_kind) || !r_id(in, c.subject) || !r_i32(in, c.slot)
                || !r_i32(in, c.slot_to) || !r_u8(in, c.module) || !r_str(in, c.name)
                || !r_u8(in, c.layout.level) || !r_bytes(in, c.layout.kinds))
                return false;
            if ((k > 0 && id <= last_id) || id >= next_order_id
                || due_tick < 0 || s.nations.count(c.nation) == 0 || c.verb >= space_verb_count
                || !legacy_delayed(c.verb)
                || c.cls >= space_asset_class_count || role > 4
                || c.node_kind >= orbital_node_kind_count
                || (c.module != k_no_station_module && c.module >= station_fittable_kind_count)
                || c.name.size() > k_station_template_name_max || c.layout.level > k_station_max_level
                || c.layout.kinds.size() > static_cast<std::size_t>(station_grid_width(k_station_max_level)
                                                                    * station_grid_height(k_station_max_level)))
                return false;
            last_id = id; // validated, then dropped
        }
    }
    else
    {
        // The pre-v83 derivation: a live station part at its station's node; a
        // surface asset at its body's surface; any other at its body's low orbit.
        for (auto& [aid, a] : s.space_assets)
        {
            a.node = orbital_node{a.dest.body, a.dest.slot == space_slot::surface
                                                   ? orbital_node_kind::surface
                                                   : orbital_node_kind::low_orbit};
            if (a.station != null_entity)
                if (const auto sit = s.stations.find(a.station); sit != s.stations.end())
                    a.node = sit->second.node;
        }
    }
    // ===== BEGIN BL-1594 / BL-1595 (v84): the space units. Untrusted, refused whole
    // on any breach of the rules world_save.hpp's v84 paragraph lists. A v83 (and
    // older) stream ends before it: no designs, no units, empty depots. =====
    if (world_stream_has_space_units(version))
    {
        const auto body_ok = [&s](entity_id b) {
            const auto bit = s.bodies.find(b);
            return bit != s.bodies.end() && bit->second.type != body_type::star;
        };
        const auto kind_ok = [](orbital_node_kind k) {
            return static_cast<uint8_t>(k) < static_cast<uint8_t>(orbital_node_kind_count);
        };
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t  m = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, m)
                || m == 0 || m > space_hull_count || s.nations.count(nid) == 0)
                return false;
            prev = nid;
            auto& mine = s.space_unit_designs[nid];
            int last = -1;
            for (uint32_t j = 0; j < m; ++j)
            {
                uint8_t hull = 0;
                space_design d{};
                if (!r_u8(in, hull) || hull >= space_hull_count || static_cast<int>(hull) <= last)
                    return false;
                for (uint8_t& it : d)
                    if (!r_u8(in, it))
                        return false;
                if (!evaluate_space_design(static_cast<space_hull>(hull), d).valid)
                    return false;
                last = hull;
                mine.emplace_hint(mine.end(), hull, d);
            }
        }

        if (!r_u32(in, count) || count > (1u << 24))
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            space_unit u;
            entity_id  uid = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_id(in, u.owner)
                || !r_enum(in, u.hull, space_hull::cruiser))
                return false;
            prev = uid;
            for (uint8_t& it : u.design)
                if (!r_u8(in, it))
                    return false;
            if (!r_enum(in, u.state, space_unit_state::landed)
                || !r_id(in, u.node.body) || !r_enum(in, u.node.kind, orbital_node_kind::l5)
                || !r_id(in, u.dest.body) || !r_enum(in, u.dest.kind, orbital_node_kind::l5)
                || !r_i32(in, u.days_remaining) || !r_id(in, u.station) || !r_f32(in, u.propellant)
                || !r_f32(in, u.cargo) || !r_f32(in, u.hull_points) || !r_i32(in, u.crew)
                || !r_f32(in, u.upkeep) || !r_i32(in, u.unpaid_quarters))
                return false;
            u.id = uid;
            const space_design_stats st = evaluate_space_design(u.hull, u.design);
            if (!st.valid || s.nations.count(u.owner) == 0 || !body_ok(u.node.body) || !kind_ok(u.node.kind))
                return false;
            const auto fin = [](float v) { return std::isfinite(v); };
            if (!fin(u.propellant) || u.propellant < 0.0f || u.propellant > st.tank
                || !fin(u.cargo) || u.cargo < 0.0f || u.cargo > st.cargo
                || !fin(u.hull_points) || !(u.hull_points > 0.0f) || u.hull_points > st.hull_points
                || u.crew < 0 || u.crew > k_astronaut_pool_max
                || !fin(u.upkeep) || u.upkeep < 0.0f
                || u.unpaid_quarters < 0 || u.unpaid_quarters >= k_space_quarters_to_loss_ceiling)
                return false;
            if (u.state == space_unit_state::in_transit)
            {
                if (u.days_remaining < 1 || !body_ok(u.dest.body) || !kind_ok(u.dest.kind) || u.dest == u.node
                    || u.station != null_entity)
                    return false;
                if (u.dest.kind == orbital_node_kind::surface && u.hull != space_hull::lander)
                    return false;
            }
            else
            {
                if (u.days_remaining != 0 || u.dest != u.node)
                    return false;
                if (u.state == space_unit_state::docked)
                {
                    const auto sit = s.stations.find(u.station);
                    if (sit == s.stations.end() || sit->second.owner != u.owner || sit->second.node != u.node)
                        return false;
                }
                else if (u.station != null_entity)
                    return false;
                const bool surface = u.node.kind == orbital_node_kind::surface;
                if (u.state == space_unit_state::landed ? (!surface || u.hull != space_hull::lander) : surface)
                    return false;
            }
            s.space_units.emplace_hint(s.space_units.end(), uid, u);
        }

        if (!r_u32(in, count) || count > s.stations.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id sid = null_entity;
            float     stock = 0.0f;
            if (!r_id(in, sid) || sid == null_entity || (k > 0 && sid <= prev) || !r_f32(in, stock)
                || s.stations.count(sid) == 0 || !std::isfinite(stock) || !(stock > 0.0f)
                || stock > k_space_depot_stock_max)
                return false;
            prev = sid;
            s.station_depot_stock.emplace_hint(s.station_depot_stock.end(), sid, stock);
        }
    }
    // ===== END BL-1594 / BL-1595 =====
    // ===== BEGIN BL-1597 (v85): the space battles. Untrusted, refused whole on any
    // breach of the rules world_save.hpp's v85 paragraph lists. A v84 (and older)
    // stream ends before it: no battles. =====
    if (world_stream_has_space_battles(version))
    {
        const auto body_ok = [&s](entity_id b) {
            const auto bit = s.bodies.find(b);
            return bit != s.bodies.end() && bit->second.type != body_type::star;
        };
        const auto fin0 = [](float v) { return std::isfinite(v) && v >= 0.0f; };
        uint32_t next_id = 0, count = 0;
        if (!r_u32(in, next_id) || !r_u32(in, count) || count > k_space_battles_max || count > next_id)
            return false;
        std::set<std::tuple<entity_id, uint8_t, entity_id, entity_id>> open_keys;
        uint32_t prev = 0;
        for (uint32_t k = 0; k < count; ++k)
        {
            space_battle b;
            if (!r_u32(in, b.id) || (k > 0 && b.id <= prev) || b.id >= next_id
                || !r_id(in, b.node.body) || !r_enum(in, b.node.kind, orbital_node_kind::l5)
                || !r_enum(in, b.state, world_stream_has_debris(version) ? space_battle_state::standoff // BL-1598
                                                                              : space_battle_state::peace)
                || !r_i32(in, b.opened_tick)
                || !r_i32(in, b.days) || !r_f32(in, b.mass_destroyed))
                return false;
            prev = b.id;
            if (!body_ok(b.node.body) || b.opened_tick < 0 || b.days < 0 || !fin0(b.mass_destroyed))
                return false;
            for (space_battle_side& sd : b.sides)
            {
                if (!r_id(in, sd.nation) || !r_i32(in, sd.units_lost) || !r_i32(in, sd.crew_lost)
                    || !r_i32(in, sd.modules_lost) || !r_i32(in, sd.stations_lost)
                    || !r_f32(in, sd.damage_landed) || !r_enum(in, sd.end, space_battle_end::withdrew))
                    return false;
                if (s.nations.count(sd.nation) == 0 || sd.units_lost < 0 || sd.crew_lost < 0
                    || sd.modules_lost < 0 || sd.stations_lost < 0 || !fin0(sd.damage_landed))
                    return false;
            }
            const entity_id n0 = b.sides[0].nation, n1 = b.sides[1].nation;
            if (!(n0 < n1))
                return false;
            const bool held0 = b.sides[0].end == space_battle_end::holding;
            const bool held1 = b.sides[1].end == space_battle_end::holding;
            const bool open  = b.state == space_battle_state::open;
            if (b.state == space_battle_state::decided ? (held0 && held1) : !(held0 && held1))
                return false;
            if (open && !open_keys.emplace(b.node.body, static_cast<uint8_t>(b.node.kind), n0, n1).second)
                return false;

            uint32_t n = 0;
            if (!r_u32(in, n) || n > k_space_battle_list_max || (!open && n != 0))
                return false;
            b.withdrawing.reserve(n);
            for (uint32_t j = 0; j < n; ++j)
            {
                space_battle_withdrawal e;
                if (!r_id(in, e.unit) || !r_id(in, e.dest.body) || !r_enum(in, e.dest.kind, orbital_node_kind::l5))
                    return false;
                if (e.unit == null_entity || (j > 0 && e.unit <= b.withdrawing.back().unit)
                    || !body_ok(e.dest.body) || e.dest == b.node)
                    return false;
                // A unit lost since the order (its upkeep) is skipped at departure; a
                // live one is a side's, at the node, not in transit.
                const auto uit = s.space_units.find(e.unit);
                if (uit != s.space_units.end()
                    && ((uit->second.owner != n0 && uit->second.owner != n1) || uit->second.node != b.node
                        || uit->second.state == space_unit_state::in_transit
                        || (e.dest.kind == orbital_node_kind::surface && uit->second.hull != space_hull::lander)))
                    return false;
                b.withdrawing.push_back(e);
            }
            uint32_t m = 0;
            if (!r_u32(in, m) || m > k_space_battle_list_max || (!open && m != 0))
                return false;
            b.module_damage.reserve(m);
            for (uint32_t j = 0; j < m; ++j)
            {
                entity_id mid = null_entity;
                float     dmg = 0.0f;
                if (!r_id(in, mid) || !r_f32(in, dmg))
                    return false;
                if (mid == null_entity || (j > 0 && mid <= b.module_damage.back().first) || !std::isfinite(dmg)
                    || !(dmg > 0.0f) || dmg > 1.0e9f)
                    return false;
                // A module removed or lost since is pruned on the next battle day; a
                // live one is a Defence module of a side's station at the node.
                const auto ait = s.space_assets.find(mid);
                if (ait != s.space_assets.end() && ait->second.state != space_asset_state::lost)
                {
                    if (ait->second.module != static_cast<uint8_t>(station_module_kind::defence))
                        return false;
                    const auto sit = s.stations.find(ait->second.station);
                    if (sit == s.stations.end() || (sit->second.owner != n0 && sit->second.owner != n1)
                        || sit->second.node != b.node)
                        return false;
                }
                b.module_damage.emplace_back(mid, dmg);
            }
            const uint32_t id = b.id;
            s.space_battles.emplace_hint(s.space_battles.end(), id, std::move(b));
        }
        s.next_space_battle_id = next_id;
    }
    // ===== END BL-1597 =====
    // ===== BEGIN BL-1600 (v86): survey knowledge. Untrusted, refused whole on any
    // breach of world_save.hpp's v86 paragraph. A v85 (and older) stream ends
    // before it: nothing mapped off the home world. BL-1798: the region bytes are
    // kept aside; a v108 stream's provinces replace them, an older stream's convert
    // (the v108 block below). =====
    std::map<std::pair<entity_id, entity_id>, std::vector<uint8_t>> legacy_prospected_regions;
    if (world_stream_has_prospecting(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > (1u << 20))
            return false;
        std::pair<entity_id, entity_id> prev{null_entity, null_entity};
        for (uint32_t k = 0; k < count; ++k)
        {
            std::pair<entity_id, entity_id> key{null_entity, null_entity};
            body_survey_knowledge kn;
            if (!r_id(in, key.first) || !r_id(in, key.second) || !r_i32(in, kn.regions_total)
                || !r_i32(in, kn.regions_mapped))
                return false;
            if ((k > 0 && !(prev < key)) || s.nations.count(key.first) == 0
                || !survey_knowledge_applies(s, key.second))
                return false;
            prev = key;
            const body_component& bc = s.bodies.at(key.second);
            if (kn.regions_total != survey_region_count(bc.grid_width, bc.grid_height)
                || kn.regions_mapped < 1 || kn.regions_mapped > kn.regions_total)
                return false;
            std::vector<uint8_t> bytes(static_cast<std::size_t>(kn.regions_total), 0);
            for (int r = 0; r < kn.regions_total; ++r)
            {
                uint8_t b = 0;
                if (!r_u8(in, b) || b > 1 || (b == 1 && r >= kn.regions_mapped))
                    return false;
                bytes[static_cast<std::size_t>(r)] = b;
            }
            legacy_prospected_regions.emplace(key, std::move(bytes));
            s.survey_knowledge.emplace_hint(s.survey_knowledge.end(), key, std::move(kn));
        }
    }
    // ===== END BL-1600 =====
    // ===== BEGIN BL-1596 (v87): the cargo aboard. Untrusted, refused whole on any
    // breach of world_save.hpp's v87 paragraph. A v86 (and older) stream ends before
    // it: nothing aboard.
    // BL-1923: READ AND DROPPED. The Hauler's trade is retired, so a riding convoy lands
    // at its destination now (the next tick sells it), hand-loaded cargo goes back to the shelf
    // it was bought from, and a hull keeps nothing aboard. =====
    if (world_stream_has_space_convoys(version))
    {
        const auto node_ok = [&s](const orbital_node& n) {
            const auto bit = s.bodies.find(n.body);
            return bit != s.bodies.end() && bit->second.type != body_type::star
                && static_cast<uint8_t>(n.kind) < static_cast<uint8_t>(orbital_node_kind_count);
        };
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.space_units.size() || count > k_space_hauls_max)
            return false;
        entity_id prev = null_entity;
        std::set<uint32_t> riding;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id  uid = null_entity;
            space_haul h;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_id(in, h.owner)
                || !r_enum(in, h.phase, space_haul_phase::returning) || !r_enum(in, h.cargo_res, max_resource)
                || !r_id(in, h.src_market) || !r_u32(in, h.convoy) || !r_id(in, h.dest_market)
                || !r_id(in, h.target.body) || !r_enum(in, h.target.kind, orbital_node_kind::l5)
                || !r_id(in, h.home.body) || !r_enum(in, h.home.kind, orbital_node_kind::l5))
                return false;
            prev = uid;
            const auto uit = s.space_units.find(uid);
            if (uit == s.space_units.end() || uit->second.owner != h.owner || s.nations.count(h.owner) == 0
                || (uit->second.hull != space_hull::hauler && uit->second.hull != space_hull::lander)
                || s.markets.count(h.src_market) == 0 || !node_ok(h.target) || !node_ok(h.home))
                return false;
            const float cargo = uit->second.cargo;
            if (h.phase == space_haul_phase::held)
            {
                if (!(cargo > 0.0f) || h.convoy != 0 || h.dest_market != null_entity)
                    return false;
            }
            else
            {
                if (uit->second.hull != space_hull::hauler || s.markets.count(h.dest_market) == 0
                    || h.home.kind != orbital_node_kind::low_orbit || h.target.kind != orbital_node_kind::low_orbit)
                    return false;
                if (h.phase == space_haul_phase::outbound)
                {
                    if (!(cargo > 0.0f) || h.convoy == 0 || !riding.insert(h.convoy).second)
                        return false;
                    const auto cit = std::find_if(s.convoys.begin(), s.convoys.end(),
                                                  [&](const convoy_component& c) { return c.id == h.convoy; });
                    if (cit == s.convoys.end() || cit->mode != convoy_mode::space || cit->arrived
                        || cit->speed != 0.0f || cit->corp != h.owner || cit->cargo_resource != h.cargo_res
                        || cit->cargo_qty != cargo || cit->dest_market != h.dest_market)
                        return false;
                }
                else if (cargo != 0.0f || h.convoy != 0 || !(h.target == h.home))
                    return false;
            }
            if (h.phase == space_haul_phase::outbound)
                for (convoy_component& c : s.convoys)
                    if (c.id == h.convoy)
                    {
                        c.arrived  = true;
                        c.progress = 1.0f;
                    }
            if (h.phase == space_haul_phase::held)
                s.markets.at(h.src_market).inventory[static_cast<std::size_t>(h.cargo_res)] += cargo;
            uit->second.cargo = 0.0f;
        }
    }
    // ===== END BL-1596 =====
    // ===== BEGIN BL-1598 (v88): debris and the stall. Untrusted, refused whole on any
    // breach of world_save.hpp's v88 paragraph. A v87 (and older) stream ends before
    // it: no debris, no wear, no quiet days. =====
    if (world_stream_has_debris(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > k_space_debris_nodes_max)
            return false;
        for (uint32_t k = 0; k < count; ++k)
        {
            orbital_node node{};
            float        lv = 0.0f;
            if (!r_id(in, node.body) || !r_enum(in, node.kind, orbital_node_kind::l5) || !r_f32(in, lv))
                return false;
            const auto bit = s.bodies.find(node.body);
            if (bit == s.bodies.end() || bit->second.type == body_type::star || !orbital_node_is_orbital(node.kind)
                || !std::isfinite(lv) || !(lv > k_space_debris_floor) || lv > k_space_debris_max
                || (k > 0 && !(std::prev(s.space_debris.end())->first < node)))
                return false;
            s.space_debris.emplace_hint(s.space_debris.end(), node, lv);
        }
        if (!r_u32(in, count) || count > s.space_assets.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id aid = null_entity;
            float     wv  = 0.0f;
            if (!r_id(in, aid) || !r_f32(in, wv) || (k > 0 && aid <= prev))
                return false;
            prev = aid;
            const auto ait = s.space_assets.find(aid);
            if (ait == s.space_assets.end()
                || (ait->second.cls != space_asset_class::satellite && ait->second.cls != space_asset_class::station_core)
                || !std::isfinite(wv) || !(wv > 0.0f) || !(wv < 1.0f))
                return false;
            ait->second.wear = wv;
        }
        if (!r_u32(in, count) || count > s.space_battles.size())
            return false;
        uint32_t prev_b = 0;
        for (uint32_t k = 0; k < count; ++k)
        {
            uint32_t bid = 0;
            int32_t  q   = 0;
            if (!r_u32(in, bid) || !r_i32(in, q) || (k > 0 && bid <= prev_b))
                return false;
            prev_b = bid;
            const auto bit = s.space_battles.find(bid);
            if (bit == s.space_battles.end() || bit->second.state != space_battle_state::open || q < 1
                || q > k_space_battle_stall_max)
                return false;
            bit->second.quiet_days = q;
        }
    }
    // ===== END BL-1598 =====
    // ===== BEGIN BL-1599 (v89): the standing bombard orders. Untrusted, refused whole
    // on any breach of world_save.hpp's v89 paragraph. A v88 (and older) stream ends
    // before it: no orders. =====
    if (world_stream_has_space_bombard(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.space_units.size() || count > k_space_bombard_orders_max)
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id           uid = null_entity;
            space_bombard_order o;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev)
                || !r_enum(in, o.kind, space_bombard_target::province) || !r_u32(in, o.target) || o.target == 0)
                return false;
            prev = uid;
            const auto uit = s.space_units.find(uid);
            if (uit == s.space_units.end() || s.nations.count(uit->second.owner) == 0)
                return false;
            s.space_bombard_orders.emplace_hint(s.space_bombard_orders.end(), uid, o);
        }
    }
    // ===== END BL-1599 =====
    // ===== BEGIN BL-1601 (v90): off-world bases and colonists. Untrusted, refused
    // whole on any breach of world_save.hpp's v90 paragraph. A v89 (and older)
    // stream ends before it: no base, nobody aboard. BL-1924: the colonists aboard are kept
    // aside and put home at the end (`retire_carrier_hulls`); from v122 nobody is aboard. =====
    std::map<entity_id, int32_t> legacy_colonists;
    if (world_stream_has_offworld_bases(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.population_centres.size() || count > k_offworld_bases_max)
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id     cid = null_entity;
            offworld_base b;
            if (!r_id(in, cid) || cid == null_entity || (k > 0 && cid <= prev) || !r_i32(in, b.founded_tick)
                || !r_i32(in, b.unfed_quarters) || b.founded_tick < 0 || b.unfed_quarters < 0
                || b.unfed_quarters > k_offworld_unfed_max)
                return false;
            if (world_stream_has_offworld_loss_carry(version) // BL-1642 (v95)
                && (!r_i32(in, b.loss_carry_milli) || b.loss_carry_milli < 0
                    || b.loss_carry_milli >= k_offworld_loss_carry_max))
                return false;
            prev = cid;
            const auto ct = s.population_centre_tile.find(cid);
            if (s.population_centres.count(cid) == 0 || ct == s.population_centre_tile.end())
                return false;
            const auto tit = s.tiles.find(ct->second);
            if (tit == s.tiles.end())
                return false;
            const auto bit = s.bodies.find(tit->second.body);
            if (bit == s.bodies.end() || bit->second.type == body_type::star || tit->second.body == s.home_body)
                return false;
            s.offworld_bases.emplace_hint(s.offworld_bases.end(), cid, b);
        }
        if (!r_u32(in, count) || count > s.space_units.size() || (world_stream_has_rockets(version) && count != 0))
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            int32_t   n   = 0;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_i32(in, n) || n < 1)
                return false;
            prev = uid;
            const auto uit = s.space_units.find(uid);
            if (uit == s.space_units.end() || uit->second.hull != space_hull::lander
                || n > evaluate_space_design(uit->second.hull, uit->second.design).passengers)
                return false;
            legacy_colonists.emplace_hint(legacy_colonists.end(), uid, n);
        }
    }
    // ===== END BL-1601 =====
    // ===== BEGIN BL-1606 (v91): the space firsts taken. Untrusted, refused whole on
    // any breach of world_save.hpp's v91 paragraph. A v90 (and older) stream ends
    // before it: no first taken. =====
    if (world_stream_has_space_firsts(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > space_first_kind_count)
            return false;
        int prev = -1;
        for (uint32_t k = 0; k < count; ++k)
        {
            uint8_t            kind = 0;
            space_first_record f;
            if (!r_u8(in, kind) || kind >= space_first_kind_count || static_cast<int>(kind) <= prev
                || !r_id(in, f.nation) || f.nation == null_entity || s.nations.count(f.nation) == 0
                || !r_i32(in, f.day_tick) || f.day_tick < 0)
                return false;
            prev = kind;
            s.space_firsts.emplace_hint(s.space_firsts.end(), kind, f);
        }
    }
    // ===== END BL-1606 =====
    // ===== BEGIN BL-1614 (v92): where each transit left from. Untrusted, refused whole
    // on any breach of world_save.hpp's v92 paragraph. A v91 (and older) stream ends
    // before it: no origin recorded. Read into scratch, applied only when all pass. =====
    if (world_stream_has_transit_origin(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.space_assets.size())
            return false;
        struct origin_rec { entity_id aid; orbital_node from; int32_t tick; };
        std::vector<origin_rec> recs;
        recs.reserve(count);
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            origin_rec r{};
            if (!r_id(in, r.aid) || r.aid == null_entity || (k > 0 && r.aid <= prev)
                || !r_id(in, r.from.body) || !r_enum(in, r.from.kind, orbital_node_kind::l5)
                || !r_i32(in, r.tick))
                return false;
            prev = r.aid;
            const auto ait = s.space_assets.find(r.aid);
            const auto bit = s.bodies.find(r.from.body);
            if (ait == s.space_assets.end() || ait->second.state != space_asset_state::in_transit
                || bit == s.bodies.end() || bit->second.type == body_type::star
                || r.from == ait->second.node
                || r.tick < ait->second.launch_tick || r.tick > ait->second.arrival_tick)
                return false;
            recs.push_back(r);
        }
        for (const origin_rec& r : recs)
        {
            space_asset& a = s.space_assets.at(r.aid);
            a.transit_from = r.from;
            a.depart_tick  = r.tick;
        }
    }
    // ===== END BL-1614 =====
    // ===== BEGIN BL-1637 (v96): a pad's banked boost. Untrusted, refused whole on any
    // breach of world_save.hpp's v96 paragraph. A v95 (and older) stream ends before
    // it: every pad holds none. Read into scratch, applied only when all pass. =====
    if (world_stream_has_launch_boost(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.buildings.size())
            return false;
        std::vector<std::pair<entity_id, float>> recs;
        recs.reserve(count);
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id bid   = null_entity;
            float     boost = 0.0f;
            if (!r_id(in, bid) || bid == null_entity || (k > 0 && bid <= prev) || !r_f32(in, boost)
                || !std::isfinite(boost) || !(boost > 0.0f) || boost > k_pad_boost_max)
                return false;
            prev = bid;
            const auto bit = s.buildings.find(bid);
            if (bit == s.buildings.end() || bit->second.type != building_type::launchpad)
                return false;
            recs.emplace_back(bid, boost);
        }
        for (const auto& [bid, boost] : recs)
            s.buildings.at(bid).boost = boost;
    }
    // ===== END BL-1637 =====
    // ===== BEGIN BL-1708 (v98): province names. Untrusted, refused whole on any breach
    // of world_save.hpp's v98 paragraph. A v97 (and older) stream ends before it: no
    // names are stored, and `province_display_name` reads each centre's. =====
    if (world_stream_has_province_names(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.provinces.provinces.size())
            return false;
        decltype(s.province_name) names;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id   pid = null_entity;
            std::string name;
            if (!r_id(in, pid) || pid == null_entity || (k > 0 && pid <= prev) || !r_str(in, name)
                || name.empty() || name.size() > k_province_name_max_bytes)
                return false;
            prev = pid;
            const auto& pv = s.provinces.provinces;
            const auto  pit = std::lower_bound(pv.begin(), pv.end(), pid,
                                               [](const province& p, entity_id id) { return p.id < id; });
            if (pit == pv.end() || pit->id != pid)
                return false; // not a province of this stream's partition
            names.emplace(pid, std::move(name));
        }
        s.province_name = std::move(names);
    }
    // ===== END BL-1708 =====
    // ===== BEGIN BL-1678 (v100): the unit stocks. Untrusted, refused whole on any breach of
    // world_save.hpp's v100 paragraph. A v99 (and older) stream ends before it: every unit
    // holds full fuel and bought every stock in full. Read into scratch, applied only when
    // all pass. =====
    if (world_stream_has_unit_stocks(version))
    {
        std::map<entity_id, unit_component*> live;
        for (auto& [uid, u] : s.units)
            live.emplace(uid, &u);
        for (auto& [sid, sh] : s.ships)
            for (auto& [uid, u] : sh.aboard)
                live.emplace(uid, &u);
        uint32_t count = 0;
        if (!r_u32(in, count) || count > live.size())
            return false;
        struct stock_rec { entity_id uid; int32_t fuel, rem, food_b, ammo_b, equip_b, fuel_b, food_o, ammo_o, equip_o, fuel_o; };
        std::vector<stock_rec> recs;
        recs.reserve(count);
        entity_id prev = null_entity;
        const auto in_pm = [](int32_t v) { return v >= 0 && v <= 1000; };
        for (uint32_t k = 0; k < count; ++k)
        {
            stock_rec r{};
            if (!r_id(in, r.uid) || r.uid == null_entity || (k > 0 && r.uid <= prev)
                || !r_i32(in, r.fuel) || !r_i32(in, r.rem) || !r_i32(in, r.food_b)
                || !r_i32(in, r.ammo_b) || !r_i32(in, r.equip_b) || !r_i32(in, r.fuel_b)
                || !r_i32(in, r.food_o) || !r_i32(in, r.ammo_o) || !r_i32(in, r.equip_o) || !r_i32(in, r.fuel_o))
                return false;
            prev = r.uid;
            if (live.find(r.uid) == live.end() || !in_pm(r.fuel) || !in_pm(r.food_b)
                || !in_pm(r.ammo_b) || !in_pm(r.equip_b) || !in_pm(r.fuel_b)
                || r.rem < 0 || r.rem >= k_supply_remainder_unit || (r.fuel >= 1000 && r.rem != 0))
                return false;
            // An account is a month's deliveries at most: bounded well inside +-10^8 thousandths.
            const auto owed_ok = [](int32_t v) { return v >= -100000000 && v <= 100000000; };
            if (!owed_ok(r.food_o) || !owed_ok(r.ammo_o) || !owed_ok(r.equip_o) || !owed_ok(r.fuel_o))
                return false;
            if (r.fuel == 1000 && r.rem == 0 && r.food_b == 1000 && r.ammo_b == 1000
                && r.equip_b == 1000 && r.fuel_b == 1000 && r.food_o == 0 && r.ammo_o == 0
                && r.equip_o == 0 && r.fuel_o == 0)
                return false; // only units off the defaults are written
            recs.push_back(r);
        }
        for (const stock_rec& r : recs)
        {
            unit_component& u = *live.at(r.uid);
            u.fuel_permille             = r.fuel;
            u.fuel_remainder            = r.rem;
            u.food_bought_permille      = r.food_b;
            u.ammo_bought_permille      = r.ammo_b;
            u.equipment_bought_permille = r.equip_b;
            u.fuel_bought_permille      = r.fuel_b;
            u.food_owed                 = r.food_o;
            u.ammo_owed                 = r.ammo_o;
            u.equipment_owed            = r.equip_o;
            u.fuel_owed                 = r.fuel_o;
        }
    }
    // ===== END BL-1678 =====
    // ===== BEGIN BL-1737 (v101): the army groups. Untrusted, refused whole on any breach of
    // world_save.hpp's v101 paragraph. A v100 (and older) stream ends before it: no unit is in
    // a group. Read into scratch, applied only when all pass. =====
    if (world_stream_has_army_groups(version))
    {
        std::map<entity_id, unit_component*> live;
        for (auto& [uid, u] : s.units)
            live.emplace(uid, &u);
        for (auto& [sid, sh] : s.ships)
            for (auto& [uid, u] : sh.aboard)
                live.emplace(uid, &u);
        uint32_t count = 0;
        if (!r_u32(in, count) || count > live.size())
            return false;
        struct group_rec { entity_id gid = null_entity, owner = null_entity; uint32_t ordinal = 0; std::vector<entity_id> ids; };
        std::vector<group_rec> recs;
        recs.reserve(count);
        std::set<entity_id> taken;
        std::set<std::pair<entity_id, uint32_t>> ordinals;
        std::map<entity_id, std::size_t> per_owner;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            group_rec r{};
            uint32_t n = 0;
            if (!r_id(in, r.gid) || r.gid == null_entity || (k > 0 && r.gid <= prev)
                || !r_id(in, r.owner) || !r_u32(in, r.ordinal) || !r_u32(in, n))
                return false;
            prev = r.gid;
            if (live.count(r.gid) != 0 || s.nations.count(r.owner) == 0
                || r.ordinal < 1 || r.ordinal > k_army_groups_max
                || !ordinals.emplace(r.owner, r.ordinal).second
                || ++per_owner[r.owner] > k_army_groups_max
                || n < 1 || n > live.size())
                return false;
            r.ids.reserve(n);
            entity_id prev_u = null_entity;
            for (uint32_t m = 0; m < n; ++m)
            {
                entity_id uid = null_entity;
                if (!r_id(in, uid) || uid == null_entity || (m > 0 && uid <= prev_u))
                    return false;
                prev_u = uid;
                const auto lit = live.find(uid);
                if (lit == live.end() || lit->second->owner != r.owner || !taken.insert(uid).second)
                    return false;
                r.ids.push_back(uid);
            }
            recs.push_back(std::move(r));
        }
        std::map<entity_id, army_group_component> groups;
        for (const group_rec& r : recs)
        {
            army_group_component g;
            g.owner   = r.owner;
            g.ordinal = r.ordinal;
            groups.emplace(r.gid, g);
            for (const entity_id uid : r.ids)
                live.at(uid)->army_group = r.gid;
        }
        s.army_groups = std::move(groups);
    }
    // ===== END BL-1737 =====
    // ===== BEGIN BL-1748 (v102): the class-sized units. Untrusted, refused whole on any
    // breach of world_save.hpp's v102 paragraph. A v101 (and older) stream ends before it:
    // every unit counts reference men. Read into scratch, applied only when all pass. =====
    if (world_stream_has_class_sized(version))
    {
        std::map<entity_id, unit_component*> live;
        for (auto& [uid, u] : s.units)
            live.emplace(uid, &u);
        for (auto& [sid, sh] : s.ships)
            for (auto& [uid, u] : sh.aboard)
                live.emplace(uid, &u);
        uint32_t count = 0;
        if (!r_u32(in, count) || count > live.size())
            return false;
        std::vector<unit_component*> sized;
        sized.reserve(count);
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev))
                return false;
            prev = uid;
            const auto lit = live.find(uid);
            if (lit == live.end() || lit->second->establishment <= 0)
                return false; // a class-sized unit records its establishment
            sized.push_back(lit->second);
        }
        for (unit_component* u : sized)
            u->class_sized = true;
    }
    // ===== END BL-1748 =====
    // ===== BEGIN BL-1749 (v103): the sub-units and the battles' day records. Untrusted,
    // refused whole on any breach of world_save.hpp's v103 paragraph. A v102 (and older)
    // stream ends before it: no unit has fought in sub-units, no battle has a record. =====
    if (world_stream_has_sub_units(version))
    {
        const auto r_subs = [&in](std::vector<sub_unit_state>& v) {
            uint8_t n = 0;
            if (!r_u8(in, n) || n == 0 || n > k_max_sub_units)
                return false;
            v.assign(n, sub_unit_state{});
            for (sub_unit_state& s : v)
                if (!r_u16(in, s.elements) || !r_i32(in, s.pool) || s.pool < 0
                    || int64_t{s.pool} > int64_t{1000} * s.elements)
                    return false;
            return true;
        };
        std::map<entity_id, unit_component*> live;
        for (auto& [uid, u] : s.units)
            live.emplace(uid, &u);
        for (auto& [sid, sh] : s.ships)
            for (auto& [uid, u] : sh.aboard)
                live.emplace(uid, &u);
        uint32_t count = 0;
        if (!r_u32(in, count) || count > live.size())
            return false;
        std::vector<std::pair<unit_component*, std::vector<sub_unit_state>>> held;
        held.reserve(count);
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id uid = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev))
                return false;
            prev = uid;
            const auto lit = live.find(uid);
            if (lit == live.end())
                return false;
            std::vector<sub_unit_state> v;
            if (!r_subs(v))
                return false;
            held.emplace_back(lit->second, std::move(v));
        }
        uint32_t nb = 0;
        if (!r_u32(in, nb) || nb != s.battles.size())
            return false;
        std::vector<std::vector<battle_day_record>> records(nb);
        constexpr uint32_t k_max_days  = static_cast<uint32_t>(k_battle_day_max_days);
        constexpr uint32_t k_max_units = static_cast<uint32_t>(k_battle_day_max_units);
        for (uint32_t bi = 0; bi < nb; ++bi)
        {
            uint32_t nd = 0;
            if (!r_u32(in, nd) || nd > k_max_days)
                return false;
            records[bi].resize(nd);
            for (battle_day_record& d : records[bi])
            {
                uint32_t nu = 0;
                if (!r_i32(in, d.attacker_readiness) || !r_i32(in, d.defender_readiness)
                    || d.attacker_readiness < 0 || d.attacker_readiness > 1000
                    || d.defender_readiness < 0 || d.defender_readiness > 1000
                    || !r_u8(in, d.entrenched) || d.entrenched > 1 // BL-1750
                    || !r_i32(in, d.attacker_lost) || !r_i32(in, d.defender_lost)
                    || d.attacker_lost < 0 || d.defender_lost < 0
                    || !r_u32(in, nu) || nu > k_max_units)
                    return false;
                d.units.resize(nu);
                for (battle_day_unit& du : d.units)
                    if (!r_id(in, du.unit) || du.unit == null_entity || !r_u8(in, du.side) || du.side > 1
                        || !r_subs(du.subs))
                        return false;
            }
        }
        for (auto& [u, v] : held)
            u->sub_units = std::move(v);
        for (uint32_t bi = 0; bi < nb; ++bi)
            s.battles[bi].days = std::move(records[bi]);
    }
    // ===== END BL-1749 =====
    // ===== BEGIN THE BUILD QUEUE (v105; Ben, 2026-11-25). Untrusted, refused whole on any
    // breach of world_save.hpp's v105 paragraph. A v104 (and older) stream ends before it: no
    // order is queued. =====
    if (world_stream_has_build_queue(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > k_build_queue_max)
            return false;
        std::vector<world::queued_build> queue;
        queue.reserve(count);
        for (uint32_t k = 0; k < count; ++k)
        {
            world::queued_build q;
            uint8_t type = 0, target = 0;
            if (!r_id(in, q.nation) || !r_id(in, q.tile) || !r_u8(in, type) || !r_u8(in, target)
                || !r_u16(in, q.recipe) || !r_f32(in, q.escrow))
                return false;
            if (s.nations.count(q.nation) == 0 || s.tiles.count(q.tile) == 0
                || type == static_cast<uint8_t>(building_type::none)
                || type > static_cast<uint8_t>(max_building)
                || target >= static_cast<uint8_t>(resource_count)
                || !std::isfinite(q.escrow) || q.escrow < 0.0f)
                return false;
            q.type   = static_cast<building_type>(type);
            q.target = static_cast<resource_type>(target);
            queue.push_back(q);
        }
        s.build_queue = std::move(queue);
    }
    // ===== END THE BUILD QUEUE =====
    // ===== BEGIN BL-1802 (v107): THE SPACE BOOKS. Untrusted, refused whole on any breach of
    // world_save.hpp's v107 paragraph. A v106 (and older) stream ends before it: no space part
    // is split out of the unbooked upkeep. =====
    if (world_stream_has_space_books(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            double    v   = 0.0;
            if (!r_id(in, nid) || !r_f64(in, v) || nid == null_entity || (k > 0 && nid <= prev))
                return false;
            prev = nid;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end() || !std::isfinite(v) || !(v > 0.0) || v > nit->second.upkeep_unbooked)
                return false;
            nit->second.space_unbooked = v;
        }
    }
    // ===== END BL-1802 =====
    // ===== BEGIN BL-1798 (v108): prospected provinces. Untrusted, refused whole on any
    // breach of world_save.hpp's v108 paragraph. A v107 (and older) stream ends before
    // it: its v86 region bytes convert - a province reads prospected when every tile of
    // it lay in a prospected region. =====
    if (world_stream_has_province_prospects(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count != s.survey_knowledge.size())
            return false;
        auto it = s.survey_knowledge.begin();
        for (uint32_t k = 0; k < count; ++k, ++it)
        {
            std::pair<entity_id, entity_id> key{null_entity, null_entity};
            uint32_t n = 0;
            if (!r_id(in, key.first) || !r_id(in, key.second) || !r_u32(in, n) || key != it->first
                || n > s.tiles.size())
                return false;
            std::vector<uint32_t> ids;
            ids.reserve(n);
            uint32_t prev = 0;
            for (uint32_t i = 0; i < n; ++i)
            {
                uint32_t pid = 0;
                if (!r_u32(in, pid) || (i > 0 && pid <= prev))
                    return false;
                prev = pid;
                const auto tit = s.tiles.find(static_cast<entity_id>(pid));
                if (tit == s.tiles.end() || tit->second.body != key.second)
                    return false;
                // BL-1821: a prospected id that names no province of the stream's
                // own partition is DROPPED, not refused. The partition travels in
                // the same stream, so a v108 save's ids match it; this is the floor
                // for one that does not (the off-world partition re-cut its
                // provinces larger, and a stored id means something only against
                // the cut it was taken on). The province reads unprospected, and
                // can be prospected again; nothing is left holding a dangling id.
                const province* pr = s.provinces.find(pid);
                if (pr == nullptr || pr->body != key.second)
                    continue;
                ids.push_back(pid);
            }
            it->second.provinces = std::move(ids);
        }
    }
    else
    {
        for (auto& [key, kn] : s.survey_knowledge)
        {
            const auto lit = legacy_prospected_regions.find(key);
            const auto bit = s.bodies.find(key.second);
            if (lit == legacy_prospected_regions.end() || bit == s.bodies.end())
                continue;
            const std::vector<uint8_t>& bytes = lit->second;
            for (const province& pr : s.provinces.provinces) // ascending id
            {
                if (pr.body != key.second || pr.tiles.empty())
                    continue;
                bool all = true;
                for (const entity_id t : pr.tiles)
                {
                    const auto tit = s.tiles.find(t);
                    const int r = tit == s.tiles.end() ? -1
                        : survey_region_of(bit->second.grid_width, bit->second.grid_height,
                                           tit->second.grid_x, tit->second.grid_y);
                    if (r < 0 || static_cast<std::size_t>(r) >= bytes.size() || bytes[static_cast<std::size_t>(r)] == 0)
                    {
                        all = false;
                        break;
                    }
                }
                if (all)
                    kn.provinces.push_back(pr.id);
            }
        }
    }
    // ===== END BL-1798 =====
    // ===== BEGIN BL-1819 (v109): space design labels. Untrusted, refused whole on any
    // breach of world_save.hpp's v109 paragraph. A v108 (and older) stream ends before
    // it: no design is named or obsolete. =====
    if (world_stream_has_design_labels(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id nid = null_entity;
            uint32_t  m   = 0;
            if (!r_id(in, nid) || nid == null_entity || (k > 0 && nid <= prev) || !r_u32(in, m) || m == 0
                || m > space_hull_count || s.nations.count(nid) == 0)
                return false;
            prev = nid;
            const auto dit = s.space_unit_designs.find(nid);
            if (dit == s.space_unit_designs.end())
                return false;
            auto& mine = s.space_design_labels[nid];
            int last = -1;
            for (uint32_t j = 0; j < m; ++j)
            {
                uint8_t hull = 0, obsolete = 0;
                space_design_label l;
                if (!r_u8(in, hull) || !r_u8(in, obsolete) || !r_str(in, l.name) || hull >= space_hull_count
                    || static_cast<int>(hull) <= last || obsolete > 1 || dit->second.count(hull) == 0
                    || !space_design_name_ok(l.name))
                    return false;
                l.obsolete = obsolete == 1;
                if (l == space_design_label{})
                    return false;
                last = hull;
                mine.emplace_hint(mine.end(), hull, std::move(l));
            }
        }
    }
    // ===== END BL-1819 =====
    // ===== BEGIN BL-1828 (v110): the space hulls under construction. Untrusted, refused
    // whole on any breach of world_save.hpp's v110 paragraph. A v109 (and older) stream
    // ends before it: nothing under construction. =====
    if (world_stream_has_space_raises(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > (1u << 24))
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            space_raise_order o;
            space_unit&       u   = o.unit;
            entity_id         uid = null_entity;
            if (!r_id(in, uid) || uid == null_entity || (k > 0 && uid <= prev) || !r_id(in, u.owner)
                || !r_enum(in, u.hull, space_hull::cruiser))
                return false;
            prev = uid;
            for (uint8_t& it : u.design)
                if (!r_u8(in, it))
                    return false;
            if (!r_enum(in, u.state, space_unit_state::landed) || !r_id(in, u.node.body)
                || !r_enum(in, u.node.kind, orbital_node_kind::l5) || !r_id(in, u.station)
                || !r_f32(in, u.propellant) || !r_f32(in, u.hull_points) || !r_i32(in, u.crew)
                || !r_f32(in, u.upkeep) || !r_id(in, o.site) || !r_i32(in, o.days_left)
                || !r_i32(in, o.days_total))
                return false;
            u.id   = uid;
            u.dest = u.node;
            const space_design_stats st = evaluate_space_design(u.hull, u.design);
            const auto fin = [](float v) { return std::isfinite(v); };
            if (!st.valid || s.nations.count(u.owner) == 0 || s.space_units.count(uid) != 0
                || s.bodies.count(u.node.body) == 0
                || !fin(u.propellant) || u.propellant < 0.0f || u.propellant > st.tank
                || !fin(u.hull_points) || !(u.hull_points > 0.0f) || u.hull_points > st.hull_points
                || u.crew < 0 || u.crew > k_astronaut_pool_max || !fin(u.upkeep) || u.upkeep < 0.0f
                || o.days_total < 1 || o.days_total > 3650 || o.days_left < 0 || o.days_left > o.days_total)
                return false;
            if (u.state == space_unit_state::docked)
            {
                const auto sit = s.stations.find(u.station);
                if (sit == s.stations.end() || sit->second.owner != u.owner || sit->second.node != u.node
                    || o.site != u.station)
                    return false;
            }
            else if (u.state != space_unit_state::idle || u.node.kind != orbital_node_kind::low_orbit
                     || u.station != null_entity || o.site == null_entity)
                return false;
            s.space_raises.emplace_hint(s.space_raises.end(), uid, o);
        }
    }
    // ===== END BL-1828 =====
    // ===== BEGIN BL-1840 (v111): the migration carry. Untrusted, refused whole on any
    // breach of world_save.hpp's v111 paragraph. A v110 (and older) stream ends before it:
    // every carry 0. =====
    if (world_stream_has_migration_carry(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.population_centres.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id cid   = null_entity;
            uint32_t  carry = 0;
            if (!r_id(in, cid) || cid == null_entity || (k > 0 && cid <= prev) || !r_u32(in, carry))
                return false;
            prev = cid;
            if (carry == 0 || carry >= 1000000000u)
                return false;
            const auto cit = s.population_centres.find(cid);
            if (cit == s.population_centres.end())
                return false;
            cit->second.migration_carry_ppb = carry;
        }
    }
    // ===== END BL-1840 =====
    // ===== BEGIN BL-1841 (v112): the carve pricing. Untrusted, refused whole on any breach
    // of world_save.hpp's v112 paragraph. A v111 (and older) stream ends before it: no carve
    // pricing, so nothing is priced like a carve market and found_market refuses. =====
    if (world_stream_has_carve_pricing(version))
    {
        market_carve_pricing cp;
        if (!r_id(in, cp.body))
            return false;
        if (cp.body != null_entity)
        {
            // BL-1891: the count is the stream's width; a narrower stream's new goods read 0.
            const std::size_t width = world_stream_resource_width(version);
            uint32_t rc = 0;
            if (s.bodies.count(cp.body) == 0 || !r_u32(in, rc) || rc != width)
                return false;
            cp.base_price.fill(0.0f);
            for (std::size_t k = 0; k < width; ++k)
                if (!r_f32(in, cp.base_price[k]) || !std::isfinite(cp.base_price[k]) || cp.base_price[k] < 0.0f)
                    return false;
            uint32_t n = 0;
            if (!r_u32(in, n) || n > width)
                return false;
            for (uint32_t k = 0; k < n; ++k)
            {
                uint8_t g = 0;
                if (!r_u8(in, g) || g >= width || (k > 0 && g <= cp.endemics.back()))
                    return false;
                cp.endemics.push_back(g);
            }
            if (!r_f32(in, cp.endemic_source_price) || !std::isfinite(cp.endemic_source_price)
                || cp.endemic_source_price < 0.0f || !r_f32(in, cp.endemic_distance_gain)
                || !std::isfinite(cp.endemic_distance_gain) || cp.endemic_distance_gain < 0.0f)
                return false;
        }
        s.carve_pricing = std::move(cp);
    }
    // ===== END BL-1841 =====
    // ===== BEGIN BL-1899 (v117): the seat set past the first. Untrusted, refused whole on
    // any breach of world_save.hpp's v113 paragraph. A v112 (and older) stream ends before
    // it: one seat or none. =====
    if (world_stream_has_seats(version))
    {
        uint32_t n = 0;
        // Cold review (sprint 79): only the states add_seat can produce - extra
        // seats need a first seat, and every seat is a MAJOR nation.
        if (!r_u32(in, n) || n > k_max_seats - 1 || (n > 0 && s.player_entity == null_entity))
            return false;
        std::vector<entity_id> seats;
        seats.reserve(n);
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id id = null_entity;
            if (!r_id(in, id) || id == null_entity || id == s.player_entity || !is_major_nation(s, id)
                || std::find(seats.begin(), seats.end(), id) != seats.end())
                return false;
            seats.push_back(id);
        }
        s.extra_seats = std::move(seats);
        // BL-1882 (v118): each seat past the first's own views, refused whole on any breach
        // of world_save.hpp's v114 paragraph. A v113 stream ends before them: no seat past the
        // first has a view of its own, and the first seat's live in the old stores.
        s.seat_views.clear();
        if (world_stream_has_seat_views(version))
            for (const entity_id seat : s.extra_seats)
            {
                seat_view v;
                uint32_t ns = 0;
                if (!r_u32(in, ns) || ns > s.bodies.size())
                    return false;
                entity_id prev = null_entity;
                for (uint32_t k = 0; k < ns; ++k)
                {
                    entity_id body = null_entity;
                    survey_state st;
                    if (!r_id(in, body) || !r_enum(in, st.phase, max_survey) || !r_int(in, st.regions_total)
                        || !r_int(in, st.regions_done) || !r_int(in, st.ticks_remaining))
                        return false;
                    const auto bit = s.bodies.find(body);
                    // Review fix: never the home world or the star - the mirror never writes them.
                    if (bit == s.bodies.end() || (k > 0 && body <= prev) || static_cast<uint8_t>(st.phase) == 1
                        || body == s.home_body || body == s.star_body)
                        return false;
                    const int regions = survey_region_count(bit->second.grid_width, bit->second.grid_height);
                    if (st.regions_done < 0 || st.regions_done > st.regions_total || st.regions_total > regions)
                        return false;
                    const int want_ticks = st.phase == survey_phase::scanning ? k_survey_ticks_orbit_mapped : 0;
                    if (st.ticks_remaining != want_ticks
                        || (st.phase == survey_phase::surveyed && st.regions_done != st.regions_total))
                        return false;
                    v.survey.emplace_hint(v.survey.end(), body, st);
                    prev = body;
                }
                uint32_t ng = 0;
                if (!r_u32(in, ng) || ng > s.bodies.size())
                    return false;
                prev = null_entity;
                for (uint32_t k = 0; k < ng; ++k)
                {
                    entity_id body = null_entity;
                    int t = 0;
                    // Review fix: a day tick is never negative (a reader subtracts it from today).
                    if (!r_id(in, body) || !r_int(in, t) || s.bodies.count(body) == 0 || (k > 0 && body <= prev)
                        || t < 0)
                        return false;
                    v.glimpse_tick.emplace_hint(v.glimpse_tick.end(), body, t);
                    prev = body;
                }
                if (!v.survey.empty() || !v.glimpse_tick.empty())
                    s.seat_views.emplace(seat, std::move(v));
            }
    }
    // ===== END BL-1899 =====
    // ===== BEGIN BL-1880 (v119): the seats held by the rival layer. Untrusted, refused
    // whole on any breach of world_save.hpp's v115 paragraph. A v114 (and older) stream
    // ends before it: no seat is held. =====
    if (world_stream_has_rival_held(version))
    {
        uint32_t n = 0;
        // Only the states hand_seat_to_rival can produce: each held seat an extra
        // seat of this stream, ascending.
        if (!r_u32(in, n) || n > k_max_seats - 1 || n > s.extra_seats.size())
            return false;
        std::vector<entity_id> held;
        held.reserve(n);
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id id = null_entity;
            if (!r_id(in, id) || id == null_entity
                || std::find(s.extra_seats.begin(), s.extra_seats.end(), id) == s.extra_seats.end()
                || (!held.empty() && id <= held.back()))
                return false;
            held.push_back(id);
        }
        s.rival_held_seats = std::move(held);
    }
    // ===== END BL-1880 =====
    // ===== BEGIN NR-1412 (v120): the held seats' research queues, one per held seat in
    // order. Untrusted, refused whole on any breach of world_save.hpp's v116 paragraph. A
    // v115 stream ends before it: each held seat keeps an empty queue. =====
    if (world_stream_has_held_research(version))
    {
        std::map<entity_id, world::held_research> kept;
        const auto read_queue = [&in](std::vector<std::uint16_t>& q, int limit)
        {
            uint32_t n = 0;
            if (!r_u32(in, n) || n > static_cast<uint32_t>(limit))
                return false;
            q.resize(n);
            for (std::uint16_t& e : q)
                if (!r_u16(in, e) || e >= limit)
                    return false;
            return true;
        };
        for (const entity_id seat : s.rival_held_seats)
        {
            world::held_research q;
            if (!read_queue(q.queue, tech_layout_limit(tech_layout))
                || !read_queue(q.es_queue, io::es::node_count))
                return false;
            if (tech_layout != k_tech_layout)
            {
                const auto tit = s.nation_tech.find(seat);
                requeue_from_layout(tech_layout, tit != s.nation_tech.end() ? tit->second.held : std::bitset<io::dg::node_count>{}, q.queue);
            }
            kept.emplace(seat, std::move(q));
        }
        s.rival_held_research = std::move(kept);
    }
    else
        for (const entity_id seat : s.rival_held_seats)
            s.rival_held_research.emplace(seat, world::held_research{});
    // ===== END NR-1412 =====
    // ===== BEGIN BL-1885 (v121): the qualification score. Untrusted, refused whole on any
    // breach of world_save.hpp's v121 paragraph. A v120 (and older) stream ends before it:
    // every score stays unseeded, and the next economy step seeds it. =====
    if (world_stream_has_qualification_score(version))
    {
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id nid = null_entity;
            float     score = 0.0f;
            float     base  = 0.0f;
            if (!r_id(in, nid) || !r_f32(in, score) || !r_f32(in, base))
                return false;
            if ((k > 0 && nid <= prev) || !std::isfinite(score)
                || !(score >= 0.0f || score == k_qualification_score_unseeded)
                || !std::isfinite(base) || base < 0.0f)
                return false;
            const auto nit = s.nations.find(nid);
            if (nit == s.nations.end())
                return false;
            nit->second.qualification_score = score;
            nit->second.qualification_base  = base;
            prev = nid;
        }
    }
    // ===== END BL-1885 =====
    // ===== BEGIN BL-1920 (v122): rockets. Untrusted, refused whole on any breach of
    // world_save.hpp's v122 paragraph. A v121 (and older) stream ends before it: no pad
    // holds a rocket, nothing is ordered and nothing flies. =====
    if (world_stream_has_rockets(version))
    {
        const auto r_flag = [&in](bool& v) {
            uint8_t b = 0;
            if (!r_u8(in, b) || b > 1) return false;
            v = b == 1;
            return true;
        };
        const auto r_good = [&in](resource_type& r) {
            uint8_t b = 0;
            if (!r_u8(in, b) || b >= resource_count) return false;
            r = static_cast<resource_type>(b);
            return true;
        };
        const auto r_qty = [&in](float& q) {
            return r_f32(in, q) && std::isfinite(q) && q > 0.0f && q <= k_rocket_qty_max;
        };
        const auto r_node = [&in, &s](orbital_node& n) {
            uint8_t k = 0;
            if (!r_id(in, n.body) || !r_u8(in, k) || k >= orbital_node_kind_count || s.bodies.count(n.body) == 0)
                return false;
            n.kind = static_cast<orbital_node_kind>(k);
            return true;
        };
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.buildings.size())
            return false;
        entity_id prev_pad = null_entity;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id bid = null_entity;
            float     rockets = 0.0f;
            bool      one_way = false;
            uint8_t   method  = 0;
            if (!r_id(in, bid) || bid == null_entity || (k > 0 && bid <= prev_pad) || !r_f32(in, rockets)
                || !std::isfinite(rockets) || rockets < 0.0f || rockets > k_pad_rockets_max
                || !r_flag(one_way) || !r_u8(in, method) || method > k_boost_method_max)
                return false;
            prev_pad = bid;
            const auto bit = s.buildings.find(bid);
            if (bit == s.buildings.end() || bit->second.type != building_type::launchpad)
                return false;
            building_component& b = bit->second; // `s` is scratch until the whole stream passes
            b.rockets          = rockets;
            b.one_way_arrivals = one_way;
            b.boost_method     = method;
            if (!rocket_pad_fields_set(b))
                return false; // only pads off the defaults are written
        }
        if (!r_u32(in, s.next_rocket_id) || s.next_rocket_id == 0)
            return false;
        if (!r_u32(in, count) || count > k_rocket_orders_max)
            return false;
        uint32_t prev = 0;
        std::map<entity_id, std::size_t> per_nation;
        for (uint32_t k = 0; k < count; ++k)
        {
            rocket_order o;
            if (!r_u32(in, o.id) || o.id <= prev || o.id >= s.next_rocket_id || !r_id(in, o.nation)
                || s.nations.count(o.nation) == 0 || !r_id(in, o.from_pad) || o.from_pad == null_entity
                || !r_id(in, o.to_pad) || o.to_pad == null_entity || o.to_pad == o.from_pad
                || !r_good(o.resource) || !r_qty(o.qty)
                || !r_f32(in, o.sent) || !std::isfinite(o.sent) || o.sent < 0.0f || o.sent > k_rocket_qty_max
                || ++per_nation[o.nation] > k_rocket_orders_per_nation)
                return false;
            prev = o.id;
            s.rocket_orders.emplace(o.id, o);
        }
        if (!r_u32(in, count) || count > k_rocket_flights_max)
            return false;
        prev = 0;
        for (uint32_t k = 0; k < count; ++k)
        {
            rocket_flight f;
            uint32_t id = 0, goods = 0;
            uint8_t  kind = 0, phase = 0;
            if (!r_u32(in, id) || id <= prev || id >= s.next_rocket_id || s.rocket_orders.count(id) != 0
                || !r_id(in, f.nation) || s.nations.count(f.nation) == 0
                || !r_u8(in, kind) || kind > static_cast<uint8_t>(rocket_flight_kind::lander)
                || !r_u8(in, phase) || phase > static_cast<uint8_t>(rocket_flight_phase::returning)
                || !r_flag(f.one_way) || !r_id(in, f.from_pad) || f.from_pad == null_entity
                || !r_id(in, f.to_pad) || !r_id(in, f.from_body) || s.bodies.count(f.from_body) == 0
                || !r_id(in, f.to_body) || s.bodies.count(f.to_body) == 0
                || (f.to_body == f.from_body && !world_stream_has_orbital(version)) // else judged in v128
                || !r_node(f.node) || !r_node(f.next)
                || !r_i32(in, f.hop_days) || f.hop_days < 0 || f.hop_days > k_rocket_hop_days_max
                || (f.hop_days == 0 && f.next != f.node)
                || !r_i32(in, f.colonists) || f.colonists < 0 || f.colonists > k_rocket_colonists_max
                || !r_id(in, f.tile) || !r_u32(in, goods) || goods > resource_count)
                return false;
            prev    = id;
            f.kind  = static_cast<rocket_flight_kind>(kind);
            f.phase = static_cast<rocket_flight_phase>(phase);
            const bool lander = f.kind == rocket_flight_kind::lander;
            if (lander ? (!f.one_way || f.to_pad != null_entity || s.tiles.count(f.tile) == 0
                          || f.phase != rocket_flight_phase::outbound)
                       : (f.to_pad == null_entity || f.colonists != 0 || f.tile != null_entity
                          || (f.one_way && f.phase == rocket_flight_phase::returning)))
                return false;
            std::array<bool, resource_count> seen{};
            f.cargo.reserve(goods);
            for (uint32_t g = 0; g < goods; ++g)
            {
                rocket_cargo c;
                if (!r_good(c.resource) || seen[static_cast<std::size_t>(c.resource)] || !r_qty(c.qty)
                    || !r_id(in, c.src_market) || c.src_market == null_entity || !r_f32(in, c.cost)
                    || !std::isfinite(c.cost) || c.cost < 0.0f)
                    return false;
                seen[static_cast<std::size_t>(c.resource)] = true;
                f.cargo.push_back(c);
            }
            s.rocket_flights.emplace(id, std::move(f));
        }
    }
    // ===== END BL-1920 =====
    // ===== BEGIN BL-1931 (v124): UPGRADE SITES =====
    if (world_stream_has_upgrade_sites(version))
    {
        uint32_t count = 0;
        if (!r_u32(in, count) || count > s.buildings.size())
            return false;
        entity_id prev = null_entity;
        std::set<entity_id> claimed;
        for (uint32_t k = 0; k < count; ++k)
        {
            entity_id bid = null_entity, old = null_entity;
            int32_t   share = 0;
            if (!r_id(in, bid) || bid == null_entity || (k > 0 && bid <= prev) || !r_id(in, old)
                || !r_i32(in, share) || share < 1 || share > 1000)
                return false;
            prev = bid;
            const auto bit = s.buildings.find(bid);
            if (bit == s.buildings.end() || (bit->second.type != building_type::processing_facility
                                             && bit->second.type != building_type::extraction_site))
                return false;
            building_component& b = bit->second; // `s` is scratch until the whole stream passes
            if (old != null_entity)
            {
                // A replaced building may have been taken down since; one that stands is
                // another works on this tile, replaced by this site alone. The site may
                // have completed: the trade waits for the quarter's production.
                const auto oit = s.buildings.find(old);
                if (old == bid || !claimed.insert(old).second
                    || (oit != s.buildings.end()
                        && (oit->second.tile != b.tile || oit->second.type != b.type)))
                    return false;
            }
            b.replaces      = old;
            b.bill_permille = share;
            if (!upgrade_site_fields_set(b))
                return false; // only sites off the defaults are written
        }
    }
    // ===== END BL-1931 =====
    // ===== BEGIN BL-1868 (v125): the SHQ stockpiles. Untrusted, refused whole on any breach
    // of world_save.hpp's v124 paragraph. A v123 (and older) stream ends before it: no record,
    // and the next sync_shqs stands an empty SHQ at every capital. =====
    if (world_stream_has_shq(version))
    {
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.tiles.size()) // each at a tile: a capital, or a base on another world (NR-1452)
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id mid = null_entity, nation = null_entity;
            uint8_t goods = 0, settled = 0;
            if (!r_id(in, mid) || !r_id(in, nation) || !r_u8(in, settled) || settled > 1 || !r_u8(in, goods))
                return false;
            // A site is a tile, its nation's capital or its base on another world. Structure only: a peace verb can move or
            // clear a capital between syncs, and a record whose holder has changed is screened
            // out by `shq_holder` and dropped by `sync_shqs` - never a reason to refuse the save.
            if ((k > 0 && mid <= prev) || s.tiles.find(mid) == s.tiles.end()
                || s.nations.find(nation) == s.nations.end() || goods > resource_count)
                return false;
            shq_component rec;
            rec.nation  = nation;
            rec.settled = settled != 0;
            int last = -1;
            for (uint8_t g = 0; g < goods; ++g)
            {
                uint8_t rb = 0;
                float f[6] = {};
                if (!r_u8(in, rb) || static_cast<int>(rb) <= last || !shq_good(static_cast<std::size_t>(rb)))
                    return false;
                for (float& x : f)
                    if (!r_f32(in, x) || !std::isfinite(x) || x < 0.0f)
                        return false;
                float lim = 0.0f;
                if (f[1] > k_shq_target_max || f[2] > k_shq_cap_max || !r_f32(in, lim)
                    || !(lim == k_shq_no_limit || (lim >= 0.0f && lim <= k_shq_limit_max)))
                    return false;
                const std::size_t r = rb;
                rec.stock[r]      = f[0];
                rec.target[r]     = f[1];
                rec.cap[r]        = f[2];
                rec.intake[r]     = f[3];
                rec.drawn[r]      = f[4];
                rec.drawn_last[r] = f[5];
                rec.limit[r]      = lim;
                last = rb;
            }
            s.shqs.emplace(mid, rec);
            prev = mid;
        }
        uint32_t sn = 0; // BL-1940
        if (!r_u32(in, sn) || sn > s.nations.size())
            return false;
        for (uint32_t k = 0; k < sn; ++k)
        {
            entity_id nid = null_entity;
            uint32_t units = 0;
            if (!r_id(in, nid) || !r_u32(in, units) || s.nations.find(nid) == s.nations.end() || units > k_shq_supply_units_max
                || (!s.shq_supply_units.empty() && nid <= s.shq_supply_units.rbegin()->first))
                return false;
            s.shq_supply_units.emplace(nid, units);
        }
    }
    // ===== END BL-1868 =====
    // ===== BEGIN v128: the orbital markets. Untrusted, refused whole on any breach of
    // world_save.hpp's v128 paragraph. An older stream ends before it: none is open. =====
    if (world_stream_has_orbital(version))
    {
        const auto r_fig = [&in](float& v) { return r_f32(in, v) && std::isfinite(v) && v >= 0.0f; };
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.bodies.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id body = null_entity;
            if (!r_id(in, body) || (k > 0 && body <= prev) || s.bodies.count(body) == 0 || s.markets.count(body) != 0)
                return false;
            prev = body;
            market_component m{};
            m.body = body;
            for (const resource_type g : k_orbital_goods)
            {
                const std::size_t r = static_cast<std::size_t>(g);
                if (!r_fig(m.base_price[r]) || !r_fig(m.price[r]) || !r_fig(m.inventory[r]) || !r_fig(m.demand[r])
                    || !r_fig(m.hauler_want[r]) || !r_fig(m.supply[r]))
                    return false;
            }
            s.orbital_markets.emplace(body, m);
        }
        for (const bool docks : {true, false})
        {
            if (!r_u32(in, n) || n > (docks ? s.space_assets.size() + 1 : s.nations.size()))
                return false;
            prev = null_entity;
            std::map<entity_id, float>& rows = docks ? s.station_dock_used : s.orbital_sales;
            for (uint32_t k = 0; k < n; ++k)
            {
                entity_id id = null_entity;
                float     v  = 0.0f;
                if (!r_id(in, id) || id == null_entity || (k > 0 && id <= prev) || !r_fig(v)
                    || (!docks && s.nations.count(id) == 0))
                    return false;
                prev = id;
                rows.emplace(id, v);
            }
        }
        if (!r_u32(in, n) || n > s.rocket_flights.size())
            return false;
        uint32_t last = 0;
        for (uint32_t k = 0; k < n; ++k)
        {
            uint32_t id    = 0;
            uint8_t  flags = 0;
            entity_id relay = null_entity;
            if (!r_u32(in, id) || id <= last || !r_u8(in, flags) || flags > 3 || !r_id(in, relay))
                return false;
            last = id;
            const auto fit = s.rocket_flights.find(id);
            if (fit == s.rocket_flights.end() || fit->second.kind == rocket_flight_kind::lander)
                return false;
            fit->second.to_station = (flags & 1) != 0;
            fit->second.relayed    = (flags & 2) != 0;
            fit->second.relay      = relay;
            if (!rocket_flight_has_station(fit->second) || (fit->second.to_station && fit->second.one_way))
                return false;
        }
        for (const auto& [id, f] : s.rocket_flights)
            if (f.to_body == f.from_body && !f.to_station)
                return false; // only a station is a trip's end on its own body
        if (!r_u32(in, n) || n > s.nations.size() * (s.markets.size() + s.orbital_markets.size()) * resource_count)
            return false;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id   nation = null_entity, market = null_entity;
            uint32_t    good   = 0;
            rocket_hold held;
            if (!r_id(in, nation) || !r_id(in, market) || !r_u32(in, good) || good >= resource_count
                || !r_fig(held.left) || !r_fig(held.per_month) || !r_id(in, held.src_market)
                || !(held.left > 0.0f) || !(held.per_month > 0.0f) || s.nations.count(nation) == 0
                || (s.markets.count(market) == 0 && s.orbital_markets.count(market) == 0))
                return false;
            const auto key = std::make_tuple(nation, market, static_cast<resource_type>(good));
            if (!s.rocket_holds.empty() && !(s.rocket_holds.rbegin()->first < key))
                return false;
            s.rocket_holds.emplace_hint(s.rocket_holds.end(), key, held);
        }
    }
    // ===== END v128 =====
    // ===== BEGIN v129: the fitting days. Untrusted, refused whole (world_save.hpp's v129 paragraph). =====
    if (world_stream_has_fit_days(version))
    {
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.space_assets.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id id   = null_entity;
            int32_t   days = 0;
            if (!r_id(in, id) || (k > 0 && id <= prev) || !r_i32(in, days) || days < 1 || days > k_station_fit_days_max)
                return false;
            prev = id;
            const auto it = s.space_assets.find(id);
            if (it == s.space_assets.end() || it->second.station == null_entity
                || it->second.state == space_asset_state::lost
                || (it->second.state != space_asset_state::in_transit && it->second.refit_done_tick < 0))
                return false;
            it->second.fit_days = days;
        }
        std::map<entity_id, unit_component*> live;
        for (auto& [uid, u] : s.units)
            live.emplace(uid, &u);
        for (auto& [sid, sh] : s.ships)
            for (auto& [uid, u] : sh.aboard)
                live.emplace(uid, &u);
        if (!r_u32(in, n) || n > live.size())
            return false;
        prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id uid = null_entity;
            int32_t   q   = 0;
            if (!r_id(in, uid) || (k > 0 && uid <= prev) || !r_i32(in, q) || q < 1 || q > 1000)
                return false;
            prev = uid;
            const auto it = live.find(uid);
            if (it == live.end() || !it->second->class_sized)
                return false;
            it->second->conscript_permille = q;
        }
    }
    // ===== END v129 =====
    // ===== BEGIN v130: the call-ups. Untrusted, refused whole (world_save.hpp's v130 paragraph). =====
    if (world_stream_has_conscript_musters(version))
    {
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.tiles.size())
            return false;
        for (uint32_t k = 0; k < n; ++k)
        {
            world::conscript_muster m;
            if (!r_id(in, m.nation) || !r_u32(in, m.province) || !r_id(in, m.tile) || !r_i32(in, m.units)
                || !r_i32(in, m.days))
                return false;
            if (s.nations.count(m.nation) == 0 || s.tiles.count(m.tile) == 0 || m.units < 1
                || m.units > k_conscript_units_limit || m.days < 1 || m.days > k_conscript_units_limit)
                return false;
            s.conscript_musters.push_back(m);
        }
    }
    // ===== END v130 =====
    // ===== BEGIN BL-1968 (v131): the deed record. Untrusted, refused whole on any breach of
    // world_save.hpp's v131 paragraph. An older stream ends before it: every run starts at 0. =====
    if (world_stream_has_deeds(version))
    {
        uint32_t n = 0;
        if (!r_u32(in, n) || n > s.nations.size())
            return false;
        entity_id prev = null_entity;
        for (uint32_t k = 0; k < n; ++k)
        {
            entity_id nid = null_entity;
            uint8_t counters = 0;
            if (!r_id(in, nid) || !r_u8(in, counters) || (k > 0 && nid <= prev)
                || s.nations.find(nid) == s.nations.end() || counters > deed_counter_count)
                return false;
            nation_deed_record rec;
            for (uint8_t c = 0; c < counters; ++c)
                if (!r_u16(in, rec.months[c]) || rec.months[c] > k_deed_months_max)
                    return false;
            if (!r_u32(in, rec.marks) || (rec.marks >> deed_mark_count) != 0 || rec.empty())
                return false;
            s.nation_deeds.emplace(nid, rec);
            prev = nid;
        }
    }
    // ===== END BL-1968 =====

    // BL-1266 (v46): every manual trade names a live owner and two distinct
    // standing markets, and holds an id below the next one to be issued, all
    // ids distinct — the only trades the seam can write. Refused whole.

    {
        std::set<uint32_t> ids;
        std::map<entity_id, std::size_t> per_owner;
        for (const standing_trade& t : s.trades)
        {
            if (++per_owner[t.owner] > 64) return false; // max_trades_per_corp
            // BL-1402 / BL-1407: a trade's owner is a nation, or a pre-v56 stream's
            // corporation (re-owned by the fold below).
            if (legacy.count(t.owner) == 0 && s.nations.count(t.owner) == 0) return false;
            if (t.from_market == t.to_market) return false;
            if (s.markets.count(t.from_market) == 0 || s.markets.count(t.to_market) == 0) return false;
            if (t.id >= s.next_trade_id || !ids.insert(t.id).second) return false;
        }
    }

    // BL-1407 — THE PRE-v56 FOLD (R2): the stream's corporations pass to the
    // nations — buildings to their ground, money and reserves home, units, track,
    // trades, convoys and routes with them, the seat to its nation — and the
    // records are discarded. Ascending firm id.
    if (version <= k_world_save_version_pre_books)
    {
        std::map<entity_id, legacy_firm> firms;
        for (const auto& [cid, cc] : legacy)
        {
            legacy_firm f;
            f.home_nation   = cc.home_nation;
            f.balance       = cc.balance;
            f.trade_reserve = cc.trade_reserve;
            f.is_background = cc.is_background;
            f.assets        = cc.assets;
            firms.emplace(cid, std::move(f));
        }
        (void)fold_legacy_firms(s, firms);
    }

    // BL-1923 (TRADE.md § Trade between bodies: rockets): A MANUAL TRADE BETWEEN BODIES is
    // refused at the door now, so one an old stream holds is dropped here, after the fold has
    // given it its nation, and its points go back from that nation's reserve to auto.
    s.trades.erase(std::remove_if(s.trades.begin(), s.trades.end(),
                                  [&s](const standing_trade& t) {
                                      if (s.markets.at(t.from_market).body == s.markets.at(t.to_market).body)
                                          return false;
                                      if (const auto nit = s.nations.find(t.owner); nit != s.nations.end())
                                          nit->second.trade_reserve = std::max(0.0f, nit->second.trade_reserve - t.points);
                                      return true;
                                  }),
                   s.trades.end());

    // BL-1443 — ONE NATION PER TILE on an old stream. Pre-v63 rules let two nations'
    // units share a tile; v63 forbids it, and nothing downstream expects it. Resolved
    // here, after the fold has re-owned any corporation's units, deterministically:
    // the lowest-id unit's nation keeps each shared tile, every other nation's units
    // step off by the retreat rule, and a unit with nowhere to go is disbanded
    // (`resolve_shared_tiles`). A v63 stream keeps the rule already and is not touched,
    // so save -> load -> save of the fixed world is byte-stable.
    if (version <= k_world_save_version_pre_tile)
        (void)resolve_shared_tiles(s, mil); // BL-1455: never onto a class wall

    // BL-1924: the Hauler and Lander hulls are retired. An older stream's colonists go home,
    // its carriers' crews rejoin the pool, and their designs, units and raise orders drop.
    if (!world_stream_has_rockets(version))
        retire_carrier_hulls(s, legacy_colonists);

    // Ben, 2026-12-28: the retired station modules. A stream holding none is untouched.
    retire_station_modules(s);

    // BL-1422: a stream before v74 predates the kit goods - its markets hold them at base
    // price 0 (unbuyable). Priced from the authored table, as generation prices them.
    // BL-1436: a v74/v75 stream lacks airframes alike; BL-1527: a 55-wide stream (v76..v80, v82,
    // v83) lacks ship hulls alike. The reauthor touches only a 0 price.
    if (world_stream_resource_width(version) < resource_count && base_price != nullptr)
        reauthor_kit_goods_prices(s, *base_price);

    clear_derived_state(s);
    w = std::move(s); // replace only on full success
    return true;
}
