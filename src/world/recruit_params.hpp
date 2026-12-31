#pragma once

#include <cstdint>

// ---------------------------------------------------------------------------
// BL-1463 — recruits: the authored numbers (MILITARY.md § Recruits, Ben 2026-10-30)
// ---------------------------------------------------------------------------
// Authored in scripts/economy.lua under `economy.military.recruits` and read by
// recipe_registry.cpp into `military_capability_params::recruits`. The C++ defaults
// below EQUAL the Lua values, so a hand-built harness registry recruits what the game
// recruits. Its own header so recipe_registry.hpp can hold it without pulling
// recruits.hpp (and world.hpp) into every TU. The mechanism is recruits.hpp.
// ---------------------------------------------------------------------------

/// The most a theatre's share of the people may be authored at, per thousand.
inline constexpr int k_recruit_share_max_permille = 1000;

/// The most a pool can ever hold: the save reader's ceiling (2^30, world_save.cpp), and
/// what every cap is clamped to, so a pool always reloads and never nears int32.
inline constexpr int32_t k_recruit_pool_max = 1 << 30;

/// The most recruits the loader admits per base per quarter (economy.military.recruits).
inline constexpr int k_recruit_rate_max = 1000;

struct recruit_params
{
    /// Land recruits one completed, running `military_base` makes a quarter. 1000 is one
    /// rifle unit's men (BL-1748, `row_hire_recruits`): a base sustains one new rifle unit
    /// a quarter, the muster queue's own cadence.
    /// BL-1642 (the tick is a month): authored a QUARTER and granted month by month by
    /// `quarter_count_this_tick` (333, 333, 334), so a quarter makes exactly 1000.
    int land_per_base = 1000;
    /// Air recruits one completed, running `airbase` makes a quarter. 20 is a fighter
    /// wing's crew (`air_class_stats::crew`): an airbase sustains about one wing a quarter.
    int air_per_base = 20; // a quarter; granted 6, 7, 7 over its months
    /// Sea recruits one completed, running `port` makes a quarter (Ben, 2026-11-02: ports
    /// make sea recruits). 20 matches an airbase: an in-band choice made before any ship
    /// spends the pool - nothing spends it yet, so it only sets how fast the pool fills.
    int sea_per_port = 20; // a quarter; granted 6, 7, 7 over its months
    /// THE MANPOWER LIMIT (Ben, 2026-12-20; MILITARY.md § Recruits): the most of a nation's
    /// people each theatre may hold, per thousand - the men serving and the recruits waiting
    /// together. Land 20 (2%): 100,000 men of five million. Air and sea keep their own share,
    /// so a large army leaves crews to be found.
    int land_share_permille = 20;
    int air_share_permille  = 1;
    int sea_share_permille  = 1;
    /// Logistic Points one recruit costs when it refills a unit, paid at the unit's
    /// paying road as its supply is (LOGISTICS.md: one point admits one unit of cargo; a
    /// recruit is priced as one unit of it).
    float lp_per_recruit = 1.0f;
    /// CONSCRIPTS (Ben, 2026-12-29; MILITARY.md § Conscripts). A nation at war may raise one unit
    /// for each whole 1000 of this share of its people, at most `conscript_units_max`.
    int conscript_share_permille = 35;
    int conscript_units_max      = 30;
    /// A conscript's combat stats against a regular rifle unit's, and what each training tech adds.
    int conscript_quality_permille = 600;
    int conscript_tech_permille    = 100;
    /// How ready the unit is on the day it is called up; it recovers out of contact as any does.
    int conscript_readiness_permille = 250;
    /// The days from the call-up until its units stand (Ben, 2026-12-31).
    int conscript_muster_days = 30;
    /// The months of supply the SHQ holds for the expected conscripts, beside their first fill.
    int conscript_stock_months = 3;
};

/// The largest figure the loader admits for `conscript_units_max` and `conscript_stock_months`.
inline constexpr int k_conscript_units_limit  = 1000;
inline constexpr int k_conscript_months_limit = 60;
