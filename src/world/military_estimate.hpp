#pragma once
// The PUBLIC estimate of a nation's forces (Ben, 2026-12-29; MILITARY.md § Technology and
// strength): how many units it fields and what they are worth, technology included. Every
// nation may read every other's. What a rival has RESEARCHED stays private; the strength its
// forces show for it does not.

#include "components.hpp"

#include <cstdint>
#include <map>

struct world;
class recipe_registry;

/// `unit_strength` (unit_roster.hpp) scaled by what the unit's owner holds
/// (`land_tech_permille`, not attacking): the strength a rival weighs a war on and every
/// surface shows. Exactly `unit_strength` for an owner holding no strength technology.
int64_t public_unit_strength(const world& w, const unit_component& u);

/// The same, for a caller that walks many units: each owner's technology is folded once.
/// The world's held technology must not move while one is alive.
class public_strength_memo
{
public:
    int64_t of(const world& w, const unit_component& u);

private:
    std::map<entity_id, int> tech_; ///< owner -> `land_tech_permille`, not attacking
};

/// One nation's forces. Air wings and ships are counted apart: neither shares a scale with a
/// land unit, so their strength is in full wings and full ships, per-mille.
struct military_estimate
{
    int     land_units = 0;            ///< Land units with men in them.
    int64_t land_strength = 0;         ///< Their summed `public_unit_strength`.
    int     wings = 0;                 ///< Air wings past muster.
    int64_t wing_strength_permille = 0;
    int     ships = 0;                 ///< Ships past muster, transports included.
    int64_t ship_strength_permille = 0; ///< Fighting ships only: a transport has no attack.
};
military_estimate nation_military_estimate(const world& w, const recipe_registry& reg, entity_id nation);

/// @p v to two significant figures, half away from zero: an estimate, not a count.
int64_t estimate_round(int64_t v);
