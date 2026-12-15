#include "space_command.hpp"

#include "recipe_registry.hpp"
#include "space_bombard.hpp" // BL-1609: order_space_bombard
#include "space_units.hpp"   // BL-1609: the space-unit verbs
#include "world.hpp"

#include <algorithm>
#include <utility>

// BL-1588 / BL-1587 — see space_command.hpp for the design.

namespace {

bool name_ok(const std::string& n)
{
    return !n.empty() && n.size() <= k_station_template_name_max;
}

bool node_ok(const world& w, const space_command& c)
{
    if (c.node_kind >= orbital_node_kind_count)
        return false;
    const auto bit = w.bodies.find(c.node_body);
    return bit != w.bodies.end() && bit->second.type != body_type::star;
}

orbital_node node_of(const space_command& c)
{
    return orbital_node{c.node_body, static_cast<orbital_node_kind>(c.node_kind)};
}

bool layout_ok(const station_template& t)
{
    if (t.level > k_station_max_level)
        return false;
    const int lw = station_grid_width(t.level), lh = station_grid_height(t.level);
    if (t.kinds.size() != static_cast<std::size_t>(lw * lh))
        return false;
    for (const uint8_t k : t.kinds)
        if (k != k_no_station_module && k >= station_fittable_kind_count)
            return false;
    return t.kinds[static_cast<std::size_t>((lh / 2) * lw + lw / 2)] == k_no_station_module;
}

/// The params a command launches with: the registry's, with the world's
/// fair-price ceiling copied in (BL-1172: it governs every goods draw).
space_asset_params launch_params(const recipe_registry& reg)
{
    space_asset_params sp = reg.space_assets();
    sp.reservation_mult = reg.price_band().reservation_mult;
    return sp;
}

space_command_outcome from_station(const station_op& op)
{
    space_command_outcome o;
    o.station    = op.result;
    o.launch     = op.launch;
    o.asset      = op.asset;
    o.station_id = op.station;
    o.result     = op.result == station_result::ok ? space_command_result::applied
                                                   : space_command_result::rejected_refused;
    return o;
}

space_command_outcome from_satellite(const satellite_order& r, entity_id asset)
{
    space_command_outcome o;
    o.satellite = r.result;
    o.launch    = r.launch;
    o.asset     = asset;
    o.result    = r.result == satellite_order_result::ok ? space_command_result::applied
                                                         : space_command_result::rejected_refused;
    return o;
}

/// BL-1609: the unit params a command acts with: the registry's, with the world's
/// fair-price ceiling copied in (as `launch_params`).
space_unit_params unit_params(const recipe_registry& reg)
{
    space_unit_params up = reg.space_units();
    up.reservation_mult = reg.price_band().reservation_mult;
    return up;
}

space_command_outcome from_unit(space_unit_result r, entity_id unit)
{
    space_command_outcome o;
    o.unit    = static_cast<uint8_t>(r);
    o.unit_id = unit;
    o.result  = r == space_unit_result::ok ? space_command_result::applied
                                           : space_command_result::rejected_refused;
    return o;
}

space_command_outcome from_unit_op(const space_unit_op& op, entity_id unit)
{
    space_command_outcome o = from_unit(op.result, op.unit != null_entity ? op.unit : unit);
    o.unit_dv     = op.dv;
    o.unit_days   = op.days;
    o.withdrawing = op.withdrawing;
    return o;
}

/// Apply a VALIDATED command now.
space_command_outcome execute(world& w, const recipe_registry& reg, const space_command& c)
{
    const space_asset_params sp  = launch_params(reg);
    const station_params&    stp = reg.stations();
    switch (static_cast<space_verb>(c.verb))
    {
        case space_verb::launch:
        {
            const space_launch_quote q =
                launch_space_asset(w, sp, c.nation, static_cast<space_asset_class>(c.cls), node_of(c),
                                   static_cast<space_satellite_role>(c.role), c.from_body);
            space_command_outcome o;
            o.launch = q.result;
            o.asset  = q.asset;
            o.result = q.result == space_launch_result::launched ? space_command_result::applied
                                                                 : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::found_station:
            return from_station(found_station(w, sp, stp, c.nation, node_of(c), c.from_body));
        case space_verb::fit_module:
            return from_station(fit_station_module(w, sp, stp, c.nation, c.subject, c.slot,
                                                   static_cast<station_module_kind>(c.module)));
        case space_verb::remove_module:
            return from_station(remove_station_module(w, c.nation, c.subject, c.slot));
        case space_verb::refit_module:
            return from_station(refit_station_module(w, stp, c.nation, c.subject, c.slot, c.slot_to));
        case space_verb::upgrade_station:
            return from_station(upgrade_station(w, sp, c.nation, c.subject));
        case space_verb::apply_template:
        {
            const station_template_report rep = apply_station_template(w, sp, stp, c.nation, c.subject, c.name);
            space_command_outcome o;
            o.station    = rep.result;
            o.station_id = c.subject;
            o.fitted     = static_cast<int>(rep.fitted.size());
            o.skipped    = static_cast<int>(rep.skipped.size());
            o.result     = rep.result == station_result::ok ? space_command_result::applied
                                                            : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::save_template:
        {
            space_command_outcome o;
            o.station = save_station_template(w, c.nation, c.name, c.layout);
            o.result  = o.station == station_result::ok ? space_command_result::applied
                                                        : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::delete_template:
        {
            space_command_outcome o;
            o.station = delete_station_template(w, c.nation, c.name);
            o.result  = o.station == station_result::ok ? space_command_result::applied
                                                        : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::retask_satellite:
            return from_satellite(retask_satellite(w, c.nation, c.subject,
                                                   static_cast<space_satellite_role>(c.role)),
                                  c.subject);
        case space_verb::move_satellite:
            return from_satellite(move_satellite(w, sp, c.nation, c.subject, node_of(c)), c.subject);
        case space_verb::found_base:
        {
            const offworld_base_op op = found_offworld_base(w, reg, offworld_base_params{}, c.nation, c.subject);
            space_command_outcome o;
            o.base        = op.result;
            o.base_centre = op.centre;
            o.result      = op.result == offworld_base_result::ok ? space_command_result::applied
                                                                  : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::embark_colonists:
        {
            space_command_outcome o;
            o.base   = embark_colonists(w, c.nation, c.subject, c.slot);
            o.asset  = c.subject;
            o.result = o.base == offworld_base_result::ok ? space_command_result::applied
                                                          : space_command_result::rejected_refused;
            return o;
        }
        // ---- BL-1609: the space-unit verbs, each the existing verb, refused whole there.
        case space_verb::set_unit_design:
        {
            space_design d{};
            for (std::size_t i = 0; i < d.size(); ++i)
                d[i] = c.design[i];
            // BL-1819: the name rides the Save - set only once the design itself landed,
            // and validated up front, so it cannot refuse after the design was written.
            const space_unit_result r = set_space_unit_design(w, c.nation, static_cast<space_hull>(c.cls), d);
            if (r == space_unit_result::ok)
                set_space_design_name(w, c.nation, static_cast<space_hull>(c.cls), c.name);
            return from_unit(r, null_entity);
        }
        case space_verb::set_design_obsolete:
            return from_unit(set_space_design_obsolete(w, c.nation, static_cast<space_hull>(c.cls), c.target == 1),
                             null_entity);
        case space_verb::raise_unit:
        {
            const space_unit_params up = unit_params(reg);
            const space_hull h = static_cast<space_hull>(c.cls);
            return from_unit_op(c.subject != null_entity
                                    ? order_space_raise_at_shipyard(w, up, stp, c.nation, h, c.subject)
                                    : order_space_raise_at_pad(w, up, c.nation, h, c.node_body),
                                null_entity);
        }
        case space_verb::move_unit:
            return from_unit_op(order_space_unit(w, unit_params(reg), c.nation, c.subject, node_of(c)), c.subject);
        case space_verb::move_fleet:
            return from_unit_op(order_space_fleet(w, unit_params(reg), c.nation, w.space_units.at(c.subject).node,
                                                  node_of(c)),
                                c.subject);
        case space_verb::dock_unit:
            return from_unit(dock_space_unit(w, unit_params(reg), stp, c.nation, c.subject,
                                             static_cast<entity_id>(c.target)),
                             c.subject);
        case space_verb::undock_unit:
            return from_unit(undock_space_unit(w, c.nation, c.subject), c.subject);
        case space_verb::refuel_unit:
            return from_unit_op(refuel_space_unit(w, unit_params(reg), stp, c.nation, c.subject), c.subject);
        case space_verb::bombard:
            return from_unit(order_space_bombard(w, c.nation, c.subject,
                                                 static_cast<space_bombard_target>(c.target_kind), c.target,
                                                 c.clear),
                             c.subject);
        // ---- BL-1920: the Launchpad's rocket verbs.
        case space_verb::set_pad_arrivals:
        {
            space_command_outcome o;
            o.result = set_pad_arrivals(w, c.nation, c.subject, c.target == 1)
                           ? space_command_result::applied : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::set_rocket_order:
        case space_verb::clear_rocket_order:
        {
            const rocket_order_result r = static_cast<space_verb>(c.verb) == space_verb::set_rocket_order
                ? set_rocket_order(w, c.nation, c.subject, static_cast<entity_id>(c.target),
                                   static_cast<resource_type>(c.slot), c.amount)
                : clear_rocket_order(w, c.nation, c.target);
            space_command_outcome o;
            o.rocket = static_cast<uint8_t>(r);
            o.result = r == rocket_order_result::ok ? space_command_result::applied
                                                    : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::set_boost_method: // BL-1922 (SPACE_ASSETS.md § Boost)
        {
            space_command_outcome o;
            o.result = set_pad_boost_method(w, c.nation, c.subject, static_cast<uint8_t>(c.target))
                           ? space_command_result::applied : space_command_result::rejected_refused;
            return o;
        }
        case space_verb::launch_lander: // BL-1924 wires the mission
        {
            space_command_outcome o;
            o.result = space_command_result::rejected_refused;
            return o;
        }
    }
    return {}; // unreachable: validated
}

} // namespace

space_command_result validate_space_command(const world& w, const space_command& c)
{
    if (c.nation == null_entity || w.nations.count(c.nation) == 0)
        return space_command_result::rejected_unknown_nation;
    if (c.verb >= space_verb_count)
        return space_command_result::rejected_invalid;

    // The two subject kinds, existence then ownership.
    const auto station_check = [&]() {
        const auto it = w.stations.find(c.subject);
        if (c.subject == null_entity || it == w.stations.end())
            return space_command_result::rejected_invalid;
        if (it->second.owner != c.nation)
            return space_command_result::rejected_not_owner;
        return space_command_result::applied;
    };
    const auto slot_in = [&](int32_t s) {
        const auto& slots = w.stations.at(c.subject).slots;
        return s >= 0 && static_cast<std::size_t>(s) < slots.size();
    };
    const auto satellite_check = [&]() {
        const auto it = w.space_assets.find(c.subject);
        if (c.subject == null_entity || it == w.space_assets.end()
            || it->second.cls != space_asset_class::satellite)
            return space_command_result::rejected_invalid;
        if (it->second.owner != c.nation)
            return space_command_result::rejected_not_owner;
        return space_command_result::applied;
    };
    // BL-1807: a named launch body must be a body of the world and not the star.
    // Whether the nation holds a pad there is the verb's refusal, not a field breach.
    const auto from_ok = [&]() {
        if (c.from_body == null_entity)
            return true;
        const auto it = w.bodies.find(c.from_body);
        return it != w.bodies.end() && it->second.type != body_type::star;
    };

    switch (static_cast<space_verb>(c.verb))
    {
        case space_verb::launch:
            // Station classes go through found_station / fit_module, never here.
            if (c.cls > static_cast<uint8_t>(space_asset_class::crewed_mission)
                || c.role >= space_satellite_role_count || !node_ok(w, c) || !from_ok())
                return space_command_result::rejected_invalid;
            return space_command_result::applied;
        case space_verb::found_station:
            return node_ok(w, c) && from_ok() ? space_command_result::applied : space_command_result::rejected_invalid;
        case space_verb::fit_module:
        {
            const space_command_result r = station_check();
            if (r != space_command_result::applied)
                return r;
            return slot_in(c.slot) && c.module < station_fittable_kind_count
                       ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::remove_module:
        {
            const space_command_result r = station_check();
            if (r != space_command_result::applied)
                return r;
            return slot_in(c.slot) ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::refit_module:
        {
            const space_command_result r = station_check();
            if (r != space_command_result::applied)
                return r;
            return slot_in(c.slot) && slot_in(c.slot_to) && c.slot != c.slot_to
                       ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::apply_template:
        {
            const space_command_result r = station_check();
            if (r != space_command_result::applied)
                return r;
            return name_ok(c.name) ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::save_template:
            return name_ok(c.name) && layout_ok(c.layout) ? space_command_result::applied
                                                          : space_command_result::rejected_invalid;
        case space_verb::delete_template:
            return name_ok(c.name) ? space_command_result::applied : space_command_result::rejected_invalid;
        case space_verb::upgrade_station:
            return station_check();
        case space_verb::retask_satellite:
        {
            const space_command_result r = satellite_check();
            if (r != space_command_result::applied)
                return r;
            return c.role >= 1 && c.role < space_satellite_role_count ? space_command_result::applied
                                                                      : space_command_result::rejected_invalid;
        }
        case space_verb::move_satellite:
        {
            const space_command_result r = satellite_check();
            if (r != space_command_result::applied)
                return r;
            return node_ok(w, c) ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::found_base:
            // BL-1601: the subject is a tile that exists; the founding's own rules decide the rest.
            return c.subject != null_entity && w.tiles.count(c.subject) != 0 ? space_command_result::applied
                                                                             : space_command_result::rejected_invalid;
        case space_verb::embark_colonists:
        {
            // BL-1601: the subject is a space unit of the nation's; the count a real head count.
            const auto it = w.space_units.find(c.subject);
            if (c.subject == null_entity || it == w.space_units.end())
                return space_command_result::rejected_invalid;
            if (it->second.owner != c.nation)
                return space_command_result::rejected_not_owner;
            return c.slot >= 1 && c.slot <= k_space_colonists_max ? space_command_result::applied
                                                                   : space_command_result::rejected_invalid;
        }
        // ---- BL-1609: the space-unit verbs. Ranges as the value that lands, then the
        // unit's (or station's) existence and ownership; the verb checks the rest.
        case space_verb::set_unit_design:
        {
            if (c.cls >= space_hull_count)
                return space_command_result::rejected_invalid;
            const std::size_t items = space_item_catalogue().size();
            for (const uint8_t id : c.design)
                if (id != k_no_space_item && id >= items)
                    return space_command_result::rejected_invalid;
            if (!space_design_name_ok(c.name)) // BL-1819: the name, as the value that lands
                return space_command_result::rejected_invalid;
            return space_command_result::applied;
        }
        case space_verb::set_design_obsolete: // BL-1819
            return c.cls < space_hull_count && c.target <= 1 ? space_command_result::applied
                                                              : space_command_result::rejected_invalid;
        case space_verb::raise_unit:
        {
            if (c.cls >= space_hull_count)
                return space_command_result::rejected_invalid;
            if (c.subject != null_entity)
                return station_check();
            const auto bit = w.bodies.find(c.node_body);
            return bit != w.bodies.end() && bit->second.type != body_type::star
                       ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::move_unit:
        case space_verb::move_fleet:
        case space_verb::dock_unit:
        case space_verb::undock_unit:
        case space_verb::refuel_unit:
        case space_verb::bombard:
        {
            const auto uit = w.space_units.find(c.subject);
            if (c.subject == null_entity || uit == w.space_units.end())
                return space_command_result::rejected_invalid;
            if (uit->second.owner != c.nation)
                return space_command_result::rejected_not_owner;
            const space_verb v = static_cast<space_verb>(c.verb);
            if (v == space_verb::move_unit || v == space_verb::move_fleet)
                return node_ok(w, c) ? space_command_result::applied : space_command_result::rejected_invalid;
            if (v == space_verb::dock_unit)
                return c.target != 0 && w.stations.count(static_cast<entity_id>(c.target))
                           ? space_command_result::applied : space_command_result::rejected_invalid;
            if (v == space_verb::bombard)
                return c.target_kind <= static_cast<uint8_t>(space_bombard_target::province) && (c.clear || c.target != 0)
                           ? space_command_result::applied : space_command_result::rejected_invalid;
            return space_command_result::applied;
        }
        // ---- BL-1920: a Launchpad that exists and is the nation's, then each field.
        case space_verb::set_pad_arrivals:
        case space_verb::set_boost_method:
        case space_verb::set_rocket_order:
        case space_verb::launch_lander:
        {
            const auto bit = w.buildings.find(c.subject);
            if (c.subject == null_entity || bit == w.buildings.end()
                || bit->second.type != building_type::launchpad)
                return space_command_result::rejected_invalid;
            if (rocket_pad_body(w, c.nation, c.subject) == null_entity)
                return space_command_result::rejected_not_owner;
            const space_verb v = static_cast<space_verb>(c.verb);
            bool ok = false;
            if (v == space_verb::set_pad_arrivals)
                ok = c.target <= 1;
            else if (v == space_verb::set_boost_method)
            {
                ok = c.target < k_boost_method_count; // the table, before the narrowing cast
                if (ok && !boost_method_open(w, c.nation, static_cast<uint8_t>(c.target)))
                    return space_command_result::rejected_refused; // its technology is not held
            }
            else if (v == space_verb::launch_lander)
                ok = c.target != 0 && w.tiles.count(static_cast<entity_id>(c.target)) != 0;
            else
                ok = c.slot >= 0 && static_cast<std::size_t>(c.slot) < resource_count && c.target != 0
                  && w.buildings.count(static_cast<entity_id>(c.target)) != 0
                  && std::isfinite(c.amount) && c.amount > 0.0f && c.amount <= k_rocket_qty_max;
            return ok ? space_command_result::applied : space_command_result::rejected_invalid;
        }
        case space_verb::clear_rocket_order:
        {
            const auto oit = w.rocket_orders.find(c.target);
            if (oit == w.rocket_orders.end())
                return space_command_result::rejected_invalid;
            return oit->second.nation == c.nation ? space_command_result::applied
                                                  : space_command_result::rejected_not_owner;
        }
    }
    return space_command_result::rejected_invalid;
}

space_command_outcome apply_space_command(world& w, const recipe_registry& reg, const space_command& c)
{
    space_command_outcome o;
    o.result = validate_space_command(w, c);
    if (o.result != space_command_result::applied)
        return o;
    // NR-1284: signal delay is retired — every order applies at once.
    return execute(w, reg, c);
}
