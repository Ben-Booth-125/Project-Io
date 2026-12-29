#include "military_estimate.hpp"

#include "air_combat.hpp"  // wing_strength_permille
#include "nation_tech.hpp" // land_tech_permille
#include "recipe_registry.hpp"
#include "sea_combat.hpp"  // ship_strength_permille, ship_class_of
#include "unit_roster.hpp" // unit_strength
#include "world.hpp"

int64_t public_unit_strength(const world& w, const unit_component& u)
{
    return public_strength_memo{}.of(w, u);
}

int64_t public_strength_memo::of(const world& w, const unit_component& u)
{
    const int64_t s = unit_strength(w, u);
    if (s <= 0)
        return 0;
    const auto [it, fresh] = tech_.try_emplace(u.owner, 1000);
    if (fresh)
        it->second = land_tech_permille(w, u.owner, /*attacking=*/false);
    return s * it->second / 1000;
}

military_estimate nation_military_estimate(const world& w, const recipe_registry& reg, entity_id nation)
{
    military_estimate e;
    public_strength_memo memo;
    const auto land = [&](const unit_component& u) {
        if (u.owner != nation || u.count <= 0)
            return;
        ++e.land_units;
        e.land_strength += memo.of(w, u);
    };
    // Integer sums, so the unordered unit walk cannot reach the result.
    for (const auto& [uid, u] : w.units)
        land(u);
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation && wg.muster_days == 0)
        {
            ++e.wings;
            e.wing_strength_permille += wing_strength_permille(w, reg, wg);
        }
    for (const auto& [sid, s] : w.ships)
    {
        for (const auto& [uid, u] : s.aboard) // out of `w.units` while at sea, still fielded
            land(u);
        if (s.owner != nation || (s.muster_days > 0 && !s.refitting))
            continue;
        ++e.ships;
        if (ship_class_of(s) != ship_class::transport)
            e.ship_strength_permille += ship_strength_permille(w, s);
    }
    return e;
}

int64_t estimate_round(int64_t v)
{
    if (v < 0)
        return -estimate_round(-v);
    int64_t step = 1;
    while (v / step >= 100)
        step *= 10;
    return (v / step + (v % step >= step - step / 2 && step > 1 ? 1 : 0)) * step;
}
