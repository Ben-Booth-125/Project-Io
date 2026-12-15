#include "space_convoy.hpp"

#include "space_units.hpp" // space_unit_firepower
#include "war.hpp"         // at_war
#include "world.hpp"

bool space_node_hostile(const world& w, entity_id nation, orbital_node node)
{
    for (const auto& [id, u] : w.space_units) // ascending
        if (u.owner != nation && u.node == node && u.state != space_unit_state::in_transit
            && space_unit_firepower(u) > 0.0f && at_war(w, nation, u.owner))
            return true;
    return false;
}
