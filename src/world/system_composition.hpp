#pragma once

// ---------------------------------------------------------------------------
// The system's size (BL-1822; PLANETOLOGY.md § The system's size — three
// presets, the composition from the seed).
//
// The player picks a preset at New Game; the seed picks what is in it. The
// preset fixes the COUNT of each body class; this file rolls each added body's
// orbit, size and physique from that body's OWN sub-seed, so:
//
//   * Compact adds nothing — Compact at a seed IS the reference world, and
//     every existing save, harness and golden reads as Compact (preset 0);
//   * the homeworld, its moon, the inner rock and the belt are byte-identical
//     in every preset, because nothing here draws from their streams;
//   * Standard's bodies are the first slots of Expansive's roster, each on its
//     own sub-seed, so an Expansive world holds Standard's bodies unchanged.
//
// Gas and ice giants are ORBIT-ONLY: they carry orbits, slots and moons, and no
// tile grid. Their moons are the landable ground. Every added grid is smaller
// than the homeworld's (a rock beyond it at most ~half, a giant's moon at most
// ~a third, an asteroid the belt's size).
//
// Pure: a function of (preset, world seed, the resolved system parameters).
// No wall clock, no container-order reads.
// ---------------------------------------------------------------------------

#include "planetology.hpp" // body_inputs, planetology_params

#include <cstdint>
#include <vector>

/// The three presets. The value is what `world_params::system_size` stores and
/// what the save carries; 0 is Compact so a params record from before the knob
/// existed (where the slot was a reserved zero) reads as the reference world.
enum class system_size : uint8_t
{
    compact   = 0,
    standard  = 1,
    expansive = 2,
};
inline constexpr int system_size_count = 3;

/// The asteroid belt's bounds, AU from the star. The world build lays the belt
/// here and passes these bounds to `plan_added_bodies`; the New Game screen's
/// preview passes the same two, so the drawing and the world cannot disagree.
inline constexpr float k_belt_inner_au = 2.10f;
inline constexpr float k_belt_outer_au = 3.30f;

/// A stored int as a preset. Out of range reads as Compact; the save loader
/// refuses an out-of-range value before it gets here.
system_size system_size_from_int(int v);
const char* system_size_name(system_size s);

/// The bodies a preset holds, the star included, and how many of them carry a
/// tile grid. Counted off the roster below, never authored beside it, so the
/// menu's hover cannot disagree with the world.
int system_size_body_count(system_size s);
int system_size_landable_count(system_size s);

/// What an added body is. Decides its register (name shape), its body_type,
/// whether it has a grid, and the band its size rolls in.
enum class added_body_kind : uint8_t
{
    outer_rock,    ///< A cold rock beyond the homeworld, inside the ice line.
    rock_moon,     ///< The outer rock's small moon.
    belt_asteroid, ///< A notable asteroid in the belt.
    gas_giant,     ///< Orbit-only: no grid.
    ice_giant,     ///< Orbit-only: no grid.
    giant_moon,    ///< A landable moon of a gas or ice giant.
};

bool added_body_is_giant(added_body_kind k);

/// One added body, fully rolled.
struct added_body
{
    added_body_kind kind = added_body_kind::outer_rock;
    int      slot        = 0;   ///< Its index in the full roster (stable across presets).
    int      parent      = -1;  ///< Index into the returned list; -1 = orbits the star.
    uint32_t sub_seed    = 0;   ///< Pre-XOR seed literal; body seed = world seed ^ this.
    float    orbit_au    = 0.0f; ///< From the star, or the DISPLAY radius from its parent for a moon.
    float    angle_rad   = 0.0f;
    float    angular_velocity_rad_per_day = 0.0f; ///< Moons only; star-orbiters derive theirs.
    int      grid_width  = 0;   ///< 0 for a giant.
    int      grid_height = 0;
    float    mass_earths = 0.0f; ///< The giant's rolled mass, or the chain input's generated mass.
    /// The chain's inputs (landable bodies only). `name` is left empty; the
    /// world build points it at the coined name before the chain runs.
    body_inputs in{};
};

/// Roll the bodies @p size adds to the reference system. @p params and
/// @p home_orbit_au are the resolved system (`resolve_preferences`): the star's
/// luminosity places the ice line, and the homeworld's orbit the outer rock.
/// The belt's bounds are passed in, not assumed, so the belt stays the world
/// build's own. Returns an empty list for Compact.
std::vector<added_body> plan_added_bodies(system_size size, uint32_t world_seed,
                                          const planetology_params& params, float home_orbit_au,
                                          float belt_inner_au, float belt_outer_au);
