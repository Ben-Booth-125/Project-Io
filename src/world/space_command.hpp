#pragma once

#include "entity.hpp"
#include "offworld_base.hpp" // BL-1601: offworld_base_result
#include "orbital_node.hpp"
#include "space_assets.hpp"
#include "stations.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct world;
class recipe_registry;

// ---------------------------------------------------------------------------
// The near-space command seam (BL-1588)
// ---------------------------------------------------------------------------
// docs/economy/SPACE_ASSETS.md § Launching, § Satellites, § Space stations,
// § Comms coverage. Every near-space verb a NATION issues, as one record:
// launch, found a station, fit / remove / refit a module, apply / save / delete
// a template, upgrade a station, retask or move a satellite.
//
// WHY ITS OWN SEAM, NOT corp_command. The nation verbs live on `corp_verb` with
// `as_nation`, a fixed-size wire record; a template verb carries a NAME and a
// whole LAYOUT, which that record cannot hold without a string field every
// command pays for. So the space verbs are a sibling record with the same
// discipline, applied by `apply_space_command`. Wiring it onto the --serve /
// MCP transport (a SPACE line beside COMMAND) is a separate change.
//
// AN UNTRUSTED INPUT BOUNDARY (.claude/rules/io-standing-rules.md). Every enum
// field is a RAW uint8 here, range-checked as the value that lands before any
// cast; every entity id is checked to exist and to be the nation's own; every
// slot index is checked against the station's grid; a name against 1..64 bytes;
// a layout against its level's grid. A violation rejects the WHOLE command and
// mutates nothing. Which nation a session may act as is the transport's call.
//
// ORDERS TAKE EFFECT AT ONCE (Ben, 2026-12-02, NR-1284; SPACE_ASSETS.md
// § Comms coverage): signal delay is retired whole. No verb waits for a signal,
// so there is no order queue; coverage gates only reach (space_coverage.hpp).
// ---------------------------------------------------------------------------

/// The verbs. Append-only: the value travels on the wire.
enum class space_verb : uint8_t
{
    launch           = 0,  ///< cls (satellite / rover / crewed_mission), role (satellites), node.
    found_station    = 1,  ///< node.
    fit_module       = 2,  ///< subject = station, slot, module.
    remove_module    = 3,  ///< subject = station, slot.
    refit_module     = 4,  ///< subject = station, slot (from), slot_to.
    apply_template   = 5,  ///< subject = station, name.
    save_template    = 6,  ///< name, layout.
    delete_template  = 7,  ///< name.
    upgrade_station  = 8,  ///< subject = station.
    retask_satellite = 9,  ///< subject = satellite asset, role.
    move_satellite   = 10, ///< subject = satellite asset, node.
    // BL-1601 (NATIONS.md § Off-world bases), appended:
    // RETIRED (BL-1924): a Lander mission founds a base (`launch_lander`). The slots stay,
    // since the value travels on the wire; the verb refuses with `rejected_retired`.
    found_base       = 11, ///< RETIRED, always refused.
    embark_colonists = 12, ///< RETIRED, always refused.
    // ---- BL-1609 (fleet UI): the space-unit verbs (space_units.hpp, space_bombard.hpp),
    // appended.
    set_unit_design  = 13, ///< cls = space_hull, design.
    raise_unit       = 14, ///< cls = space_hull; at a pad: node_body = the body; at a shipyard: subject = station. BL-1828: queues the hull under construction (`order_space_raise_at_*`).
    move_unit        = 15, ///< subject = unit, node = destination.
    move_fleet       = 16, ///< subject = any unit of the fleet (its nation's units at its node), node = destination.
    dock_unit        = 17, ///< subject = unit, target = station.
    undock_unit      = 18, ///< subject = unit.
    refuel_unit      = 19, ///< subject = unit.
    bombard          = 20, ///< subject = unit, target_kind = space_bombard_target, target; clear = lift the order.
    // ---- BL-1819 (space designer tidy), appended:
    set_design_obsolete = 21, ///< cls = space_hull, target = 1 obsolete / 0 live.
    // ---- BL-1920 (TRADE.md § Trade between bodies: rockets), appended:
    set_pad_arrivals   = 22, ///< subject = the nation's Launchpad, target = 1 one way trip / 0 round trip only.
    set_boost_method   = 23, ///< subject = the nation's Launchpad, target = a boost method's index (space_assets.hpp); refused unless the nation's technology opens it.
    set_rocket_order   = 24, ///< subject = from pad, target = to pad, slot = a resource_type, amount = units a month.
    clear_rocket_order = 25, ///< target = the order's id.
    launch_lander      = 26, ///< subject = the Launchpad it leaves from, target = the landing tile.
};
inline constexpr uint8_t space_verb_count = static_cast<uint8_t>(space_verb::launch_lander) + 1;

/// BL-1609: is @p v one of the space-unit verbs?
inline bool space_verb_is_unit(space_verb v)
{
    return static_cast<uint8_t>(v) >= static_cast<uint8_t>(space_verb::set_unit_design)
        && static_cast<uint8_t>(v) <= static_cast<uint8_t>(space_verb::set_design_obsolete);
}

/// One command. Unused fields stay at their defaults. Enums are RAW bytes
/// (validated before any cast).
struct space_command
{
    entity_id nation    = null_entity;
    uint8_t   verb      = 0;
    uint8_t   cls       = 0;                     ///< launch: a space_asset_class.
    uint8_t   role      = 0;                     ///< launch (satellites) / retask: a space_satellite_role.
    entity_id node_body = null_entity;           ///< launch / found_station / move_satellite.
    uint8_t   node_kind = 0;                     ///< an orbital_node_kind.
    entity_id subject   = null_entity;           ///< A station or a satellite asset.
    int32_t   slot      = -1;                    ///< fit / remove / refit (from).
    int32_t   slot_to   = -1;                    ///< refit (to).
    uint8_t   module    = k_no_station_module;   ///< fit: a station_module_kind.
    std::string      name;                       ///< apply / save / delete template; set_unit_design: the design's name (BL-1819).
    station_template layout;                     ///< save_template.
    // ---- BL-1609: the space-unit verbs' fields.
    std::array<uint8_t, 6> design{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}; ///< set_unit_design: an item id per slot kind, 0xFF none.
    uint32_t  target      = 0;                   ///< dock: a station; bombard: a building or province id.
    uint8_t   target_kind = 0;                   ///< bombard: a space_bombard_target.
    bool      clear       = false;               ///< bombard: lift the unit's standing order.
    // ---- BL-1807 (pad selector): the body whose pad a launch / found_station rises
    // from (its boost spent, its surface the path's start). null = the home body.
    entity_id from_body   = null_entity;
    float     amount      = 0.0f;                ///< BL-1920: set_rocket_order: units a month.
};

/// What a command did.
enum class space_command_result : uint8_t
{
    applied = 0,
    rejected_invalid,        ///< A field out of its domain (see the file comment).
    rejected_unknown_nation,
    rejected_not_owner,      ///< The station or satellite is another nation's.
    rejected_refused,        ///< The verb itself refused (see `launch` / `station` / `satellite`).
};

struct space_command_outcome
{
    space_command_result   result    = space_command_result::rejected_invalid;
    space_launch_result    launch    = space_launch_result::rejected_invalid;  ///< launch / move / a station launch.
    station_result         station   = station_result::rejected_invalid;       ///< station verbs.
    satellite_order_result satellite = satellite_order_result::rejected_invalid; ///< retask / move.
    entity_id              asset     = null_entity; ///< The asset launched / moved / retasked.
    entity_id              station_id = null_entity; ///< The station acted on or founded.
    int                    fitted    = 0;           ///< apply_template: slots launched into.
    int                    skipped   = 0;           ///< apply_template: slots skipped.
    offworld_base_result   base      = offworld_base_result::rejected_invalid; ///< launch_lander: its `lander_quote::result`; the retired found_base / embark_colonists: rejected_retired.
    entity_id              base_centre = null_entity; ///< Always null: a base is founded when its Lander lands.
    // ---- BL-1609: a space-unit verb's answer (space_units.hpp).
    uint8_t                unit      = 0xFF;        ///< A space_unit_result; 0xFF when no unit verb ran.
    entity_id              unit_id   = null_entity; ///< The unit raised or ordered.
    float                  unit_dv   = 0.0f;        ///< A move: the path's Δv.
    int32_t                unit_days = 0;           ///< A move: transit days. BL-1828: a raise: build days.
    bool                   withdrawing = false;     ///< A move recorded as a battle withdrawal.
    uint8_t                rocket    = 0xFF;        ///< BL-1920: set / clear_rocket_order: a rocket_order_result.
};

/// PURE. Validate @p c field by field as the value that lands (see the file
/// comment). Returns `applied` when every field is in its domain — not whether
/// the verb itself would succeed.
space_command_result validate_space_command(const world& w, const space_command& c);

/// THE SEAM. Validate @p c, then apply it now. Rejected whole otherwise.
space_command_outcome apply_space_command(world& w, const recipe_registry& reg, const space_command& c);
