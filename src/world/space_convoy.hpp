#pragma once

#include "components.hpp" // resource_type
#include "entity.hpp"
#include "orbital_node.hpp"

#include <cstddef>
#include <cstdint>

struct world;

// ---------------------------------------------------------------------------
// The meeting at a node (docs/military/SPACE_FLEETS.md § Space convoys), and the
// retired Hauler's cargo record.
// ---------------------------------------------------------------------------
// A SPACE CONVOY IS A ROCKET IN FLIGHT (BL-1923): rocket_flights.{hpp,cpp} holds what
// launches, flies, is met and lands. The Hauler that carried trade here (BL-1596) is
// gone, with its quote, its launch, the hand cargo verbs and its day.
//
// `space_haul` STAYS FOR TWO READERS: the save's reader, which takes an old stream's
// records and drops them (world_save.hpp, the v87 paragraph), and the founding by a
// landed Lander (offworld_base.cpp), which reads a held record as its kit until the
// Lander flies as a rocket. Nothing in the game writes one, and none is saved or hashed.
// ---------------------------------------------------------------------------

enum class space_haul_phase : uint8_t
{
    held      = 0, ///< Hand-loaded cargo.
    outbound  = 1, ///< Old streams only: a trade's Hauler carrying its convoy out.
    returning = 2, ///< Old streams only: a trade's Hauler flying home empty.
};

/// Cargo aboard one space unit (see the header).
struct space_haul
{
    entity_id        owner       = null_entity;
    space_haul_phase phase       = space_haul_phase::held;
    resource_type    cargo_res   = resource_type::iron_ore;
    entity_id        src_market  = null_entity; ///< Where the cargo was bought.
    uint32_t         convoy      = 0;           ///< Outbound: the riding convoy's id. Otherwise 0.
    entity_id        dest_market = null_entity; ///< Outbound / returning: the trade's destination. Held: null.
    orbital_node     target{};
    orbital_node     home{};
};

/// Is an armed unit of a nation at war with @p nation at @p node (not in transit)?
bool space_node_hostile(const world& w, entity_id nation, orbital_node node);

/// Ceiling the save reader holds an old stream to.
inline constexpr std::size_t k_space_hauls_max = 1u << 20;
