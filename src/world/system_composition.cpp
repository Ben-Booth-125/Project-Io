#include "system_composition.hpp"

#include <cmath>

// See system_composition.hpp for the contract; PLANETOLOGY.md § The system's
// size owns the design.

namespace {

/// One slot of the full roster. Standard takes the slots marked `standard`;
/// Expansive takes every slot. Order is creation order and naming order, and it
/// is FIXED: a new slot is appended, never inserted, or every later body's
/// entity id and name would move.
struct roster_slot
{
    added_body_kind kind;
    int             parent_slot; ///< -1 = orbits the star.
    uint32_t        sub_seed;    ///< The body's own seed literal (pre-XOR).
    bool            standard;    ///< In Standard as well as Expansive.
    int             moon_index;  ///< 0-based index among its parent's moons.
};

// The sub-seeds share no literal with the prototype set (0xC1D0001, 0xE471001,
// 0x5E1E001, 0x9A11A5), so no added body can replay a reference body's streams.
constexpr roster_slot k_roster[] = {
    // --- Standard: a cold outer rock and its small moon; two more notable
    //     asteroids (three with the reference body); one gas giant, two moons.
    { added_body_kind::outer_rock,    -1, 0x0E7E0101u, true,  0 }, //  0
    { added_body_kind::rock_moon,      0, 0x0E7E0102u, true,  0 }, //  1
    { added_body_kind::belt_asteroid, -1, 0x0E7E0103u, true,  0 }, //  2
    { added_body_kind::belt_asteroid, -1, 0x0E7E0104u, true,  0 }, //  3
    { added_body_kind::gas_giant,     -1, 0x0E7E0105u, true,  0 }, //  4
    { added_body_kind::giant_moon,     4, 0x0E7E0106u, true,  0 }, //  5
    { added_body_kind::giant_moon,     4, 0x0E7E0107u, true,  1 }, //  6
    // --- Expansive adds: two more notable asteroids (five with the reference
    //     body); a second gas giant with three moons; an ice giant with one.
    { added_body_kind::belt_asteroid, -1, 0x0E7E0108u, false, 0 }, //  7
    { added_body_kind::belt_asteroid, -1, 0x0E7E0109u, false, 0 }, //  8
    { added_body_kind::gas_giant,     -1, 0x0E7E010Au, false, 0 }, //  9
    { added_body_kind::giant_moon,     9, 0x0E7E010Bu, false, 0 }, // 10
    { added_body_kind::giant_moon,     9, 0x0E7E010Cu, false, 1 }, // 11
    { added_body_kind::giant_moon,     9, 0x0E7E010Du, false, 2 }, // 12
    { added_body_kind::ice_giant,     -1, 0x0E7E010Eu, false, 0 }, // 13
    { added_body_kind::giant_moon,    13, 0x0E7E010Fu, false, 0 }, // 14
};
constexpr int k_roster_count = static_cast<int>(sizeof(k_roster) / sizeof(k_roster[0]));

/// The reference system (Compact): the star, an inner rock, the homeworld, its
/// moon and the one notable asteroid; four of them landable.
constexpr int k_reference_bodies   = 5;
constexpr int k_reference_landable = 4;

/// The layout stream's tag. The physique rolls on planetology's own tag from
/// the same body seed (`generate_body_physique`), so the two never share draws.
constexpr uint32_t k_tag_layout = 0x5121E0u;

constexpr float k_two_pi = 6.28318530718f;

/// A giant's moons step outward by 1.6x each (the Galilean spacing, roughly).
/// A table rather than pow: the generation path keeps libm transcendentals out
/// (planetology.cpp's determinism note).
constexpr float k_moon_spacing[3] = { 1.0f, 1.6f, 2.56f };

// --- The size caps (PLANETOLOGY.md § The system's size: every new grid smaller
//     than the homeworld's). The homeworld is 261 x 121 = 31,581 tiles.
//     Widths span [min, max] by where the body's rolled radius sits in its
//     kind's band, so a larger body draws the larger ground; the height keeps
//     the homeworld's aspect.
constexpr int k_home_w = 261;
constexpr int k_home_h = 121;
constexpr int k_outer_rock_w_min = 140, k_outer_rock_w_max = 184; // <= 184x85 = 15,640 (~half)
constexpr int k_rock_moon_w_min  = 60,  k_rock_moon_w_max  = 90;  // the reference moon's scale
constexpr int k_giant_moon_w_min = 96,  k_giant_moon_w_max = 150; // <= 150x70 = 10,500 (~a third)
constexpr int k_asteroid_w = 30, k_asteroid_h = 14;               // the belt's, as the reference asteroid

bool in_preset(system_size s, const roster_slot& r)
{
    switch (s)
    {
    case system_size::compact:   return false;
    case system_size::standard:  return r.standard;
    case system_size::expansive: return true;
    }
    return false;
}

float range(checkpoint_rng& r, float lo, float hi) { return lo + (hi - lo) * r.unit(); }

int grid_width_for(float radius, const body_mass_band& band, int w_min, int w_max)
{
    const float span = band.radius_max_earths - band.radius_min_earths;
    float t = span > 0.0f ? (radius - band.radius_min_earths) / span : 0.5f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t); // the radius is drawn inside the band
    int w = w_min + static_cast<int>(std::lround(t * static_cast<float>(w_max - w_min)));
    w &= ~1; // even, as every authored grid is
    return w < w_min ? w_min : w;
}

int grid_height_for(int w)
{
    return static_cast<int>(std::lround(static_cast<float>(w) * k_home_h / k_home_w));
}

} // namespace

system_size system_size_from_int(int v)
{
    return (v == 1) ? system_size::standard : (v == 2) ? system_size::expansive : system_size::compact;
}

const char* system_size_name(system_size s)
{
    switch (s)
    {
    case system_size::compact:   return "Compact";
    case system_size::standard:  return "Standard";
    case system_size::expansive: return "Expansive";
    }
    return "Compact";
}

bool added_body_is_giant(added_body_kind k)
{
    return k == added_body_kind::gas_giant || k == added_body_kind::ice_giant;
}

int system_size_body_count(system_size s)
{
    int n = k_reference_bodies;
    for (const roster_slot& r : k_roster)
        if (in_preset(s, r)) ++n;
    return n;
}

int system_size_landable_count(system_size s)
{
    int n = k_reference_landable;
    for (const roster_slot& r : k_roster)
        if (in_preset(s, r) && !added_body_is_giant(r.kind)) ++n;
    return n;
}

std::vector<added_body> plan_added_bodies(system_size size, uint32_t world_seed,
                                          const planetology_params& params, float home_orbit_au,
                                          float belt_inner_au, float belt_outer_au)
{
    std::vector<added_body> out;
    if (size == system_size::compact)
        return out;

    // S0: the ice line at ~2.71 sqrt(L) AU, L ~ M^3.5 (the chain's own pair).
    const float m          = params.star_mass;
    const float luminosity = m * m * m * std::sqrt(m);
    const float ice_line   = 2.71f * std::sqrt(luminosity);

    int slot_to_index[k_roster_count];
    for (int& v : slot_to_index) v = -1;

    // The previous giant's orbit, so each giant sits beyond the last. Walked in
    // roster order, which is why a giant slot is never inserted before another.
    float last_giant_au = 0.0f;

    for (int si = 0; si < k_roster_count; ++si)
    {
        const roster_slot& rs = k_roster[si];
        if (!in_preset(size, rs))
            continue;

        const uint32_t body_seed = world_seed ^ rs.sub_seed;
        checkpoint_rng  r(body_seed, k_tag_layout);

        added_body b;
        b.kind     = rs.kind;
        b.slot     = si;
        b.sub_seed = rs.sub_seed;
        b.parent   = rs.parent_slot >= 0 ? slot_to_index[rs.parent_slot] : -1;
        b.angle_rad = range(r, 0.0f, k_two_pi);

        const added_body* parent = b.parent >= 0 ? &out[static_cast<std::size_t>(b.parent)] : nullptr;

        switch (rs.kind)
        {
        case added_body_kind::outer_rock:
        {
            // Beyond the homeworld and inside both the belt and the ice line.
            const float lo   = home_orbit_au * 1.25f;
            float       hi   = std::fmin(belt_inner_au, ice_line) * 0.95f;
            if (hi < lo * 1.10f) hi = lo * 1.10f; // a bright star's homeworld already sits near the belt
            b.orbit_au = range(r, lo, hi);
            body_inputs in{};
            in.mass_kind = body_mass_kind::planet;
            in.orbit_au  = b.orbit_au;
            in.eccentricity = range(r, 0.01f, 0.12f);
            b.in = generate_body_physique(in, body_seed);
            b.mass_earths = b.in.mass_earths;
            b.grid_width  = grid_width_for(b.in.radius_earths, k_body_mass_bands.planet,
                                           k_outer_rock_w_min, k_outer_rock_w_max);
            b.grid_height = grid_height_for(b.grid_width);
            break;
        }
        case added_body_kind::belt_asteroid:
        {
            b.orbit_au = range(r, belt_inner_au + 0.10f, belt_outer_au - 0.10f);
            body_inputs in{};
            // A stripped core one time in three, as the reference asteroid is;
            // otherwise an undifferentiated body.
            const bool fragment = r.index(3) == 0;
            in.core_fragment = fragment;
            in.mass_kind     = fragment ? body_mass_kind::core_fragment : body_mass_kind::asteroid;
            in.orbit_au      = b.orbit_au;
            b.in = generate_body_physique(in, body_seed);
            b.mass_earths = b.in.mass_earths;
            b.grid_width  = k_asteroid_w;
            b.grid_height = k_asteroid_h;
            break;
        }
        case added_body_kind::gas_giant:
        case added_body_kind::ice_giant:
        {
            // Beyond the ice line and the belt; each giant beyond the last.
            const float base = last_giant_au > 0.0f ? last_giant_au * range(r, 1.55f, 1.90f)
                                                    : std::fmax(ice_line, belt_outer_au) * range(r, 1.45f, 1.75f);
            b.orbit_au     = base;
            last_giant_au  = base;
            b.mass_earths  = rs.kind == added_body_kind::gas_giant ? range(r, 60.0f, 320.0f)
                                                                   : range(r, 12.0f, 18.0f);
            b.grid_width   = 0;
            b.grid_height  = 0;
            break;
        }
        case added_body_kind::rock_moon:
        case added_body_kind::giant_moon:
        {
            const bool  of_giant  = rs.kind == added_body_kind::giant_moon;
            const float parent_au = parent != nullptr ? parent->orbit_au : home_orbit_au;
            // The DISPLAY orbit from the parent (the reference moon draws at
            // 0.30), stepped outward per moon; inner moons turn faster.
            b.orbit_au = (of_giant ? 0.24f + 0.14f * static_cast<float>(rs.moon_index) : 0.22f)
                       * range(r, 0.95f, 1.05f);
            b.angular_velocity_rad_per_day = 0.34f / (1.0f + 0.7f * static_cast<float>(rs.moon_index));
            body_inputs in{};
            in.mass_kind          = body_mass_kind::moon;
            in.orbit_au           = parent_au; // a moon shares its planet's instellation
            in.parent_mass_earths = parent != nullptr ? parent->mass_earths : 1.0f;
            // The physical distance from the primary drives the tidal term.
            in.parent_orbit_au    = of_giant
                ? 0.0028f * k_moon_spacing[rs.moon_index < 3 ? rs.moon_index : 2] * range(r, 0.9f, 1.1f)
                : range(r, 0.0015f, 0.0030f);
            in.eccentricity       = of_giant ? range(r, 0.002f, 0.012f) : range(r, 0.02f, 0.06f);
            b.in = generate_body_physique(in, body_seed);
            b.mass_earths = b.in.mass_earths;
            b.grid_width  = of_giant ? grid_width_for(b.in.radius_earths, k_body_mass_bands.moon,
                                                      k_giant_moon_w_min, k_giant_moon_w_max)
                                     : grid_width_for(b.in.radius_earths, k_body_mass_bands.moon,
                                                      k_rock_moon_w_min, k_rock_moon_w_max);
            b.grid_height = grid_height_for(b.grid_width);
            break;
        }
        }

        slot_to_index[si] = static_cast<int>(out.size());
        out.push_back(b);
    }
    return out;
}
