#include "import_rule.hpp"

#include "economy_system.hpp"  // extraction_nominal, the depletion floor
#include "placement_rules.hpp" // is_depositless_site
#include "recipe_registry.hpp"
#include "world.hpp"

#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

/// One mine on a reserve: judged with its stack, once the whole walk is done.
struct deposit_site
{
    entity_id   tile;
    std::size_t target;
    entity_id   building;
    entity_id   body;
    float       nominal;
};

entity_id body_of(const world& w, const building_component& b)
{
    const auto it = w.tiles.find(b.tile);
    return it != w.tiles.end() ? it->second.body : null_entity;
}

/// Complete, kept, funded and staffed: every test the tick's production pass skips a
/// building on, and the labour it runs at.
bool operating(const building_component& b)
{
    return b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle
        && b.workforce_assigned > 0.0f && b.workforce_target > 0;
}

/// THE ONE DEFINITION OF PRODUCING (import_rule.hpp). Walks every owned building - the
/// tick runs no other - handing @p emit each (body, good) it makes; @p emit returning
/// true ends the walk. @p only: the one good asked about, or `resource_count` for all.
/// A mine's answer needs its whole stack's draw, so mines are handed on last.
/// @p wanted: is this body asked about? One that is not costs a lookup and no more.
template <class Wanted, class Emit>
void walk_makers(const world& w, const recipe_registry& reg, std::size_t only, Wanted&& wanted, Emit&& emit)
{
    std::vector<deposit_site> mines;
    for (const entity_id owner : economic_owner_ids(w))
    {
        const std::vector<entity_id>* assets = assets_of(w, owner);
        if (assets == nullptr)
            continue;
        for (const entity_id bid : *assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const building_component& b = bit->second;
            if (b.type == building_type::processing_facility)
            {
                const recipe* rc = reg.get_recipe(b.recipe);
                if (rc == nullptr || rc->retired || !operating(b))
                    continue;
                if (only < resource_count && !(rc->outputs[only] > 0.0f))
                    continue;
                const entity_id body = body_of(w, b);
                if (body == null_entity || !wanted(body))
                    continue;
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (rc->outputs[r] > 0.0f && (only >= resource_count || r == only) && emit(body, r))
                        return;
            }
            else if (b.type == building_type::extraction_site)
            {
                const std::size_t r = static_cast<std::size_t>(b.target_resource);
                if (r >= resource_count || (only < resource_count && r != only) || !operating(b))
                    continue;
                const entity_id body = body_of(w, b);
                if (body == null_entity || !wanted(body))
                    continue;
                // Short of its upkeep or bombed is a slow mine, not an absent one.
                building_component whole      = b;
                whole.supply_factor_permille  = 1000;
                whole.condition_permille      = 1000;
                const float nominal = extraction_nominal(w, reg, whole, 1.0f, owner);
                if (!(nominal > 0.0f))
                    continue; // no such deposit, or ground too hazardous to work
                if (placement_rules::is_depositless_site(w, b.tile, b.target_resource))
                {
                    if (emit(body, r)) // a well or a wharf draws no reserve
                        return;
                }
                else
                    mines.push_back({b.tile, r, bid, body, nominal});
            }
        }
    }

    // Each stack against its shared reserve, its draw summed in ascending building id.
    std::sort(mines.begin(), mines.end(), [](const deposit_site& a, const deposit_site& b) {
        return std::tie(a.tile, a.target, a.building) < std::tie(b.tile, b.target, b.building);
    });
    for (std::size_t i = 0; i < mines.size();)
    {
        std::size_t j        = i;
        float       combined = 0.0f;
        for (; j < mines.size() && mines[j].tile == mines[i].tile && mines[j].target == mines[i].target; ++j)
            combined += mines[j].nominal;
        const float left = w.tiles.at(mines[i].tile).resource_remaining[mines[i].target];
        if (left > 0.0f && left / (deposit_taper_ticks * combined) >= deposit_min_taper
            && emit(mines[i].body, mines[i].target))
            return;
        i = j;
    }
}

/// Is this body held to the rule? Every body but home always is; home by the dial.
bool needs_a_maker(const world& w, const recipe_registry& reg, entity_id body)
{
    return body != w.home_body || reg.price_band().imports_need_a_maker_at_home;
}

/// The world as it stands.
bool body_makes_now(const world& w, const recipe_registry& reg, entity_id body, std::size_t r)
{
    if (body == null_entity || r >= resource_count)
        return false;
    bool found = false;
    walk_makers(w, reg, r, [&](entity_id b) { return b == body; },
                [&](entity_id, std::size_t) { return found = true; });
    return found;
}

} // namespace

namespace
{
template <class Wanted>
import_makers makers_on(const world& w, const recipe_registry& reg, Wanted&& wanted)
{
    import_makers out;
    walk_makers(w, reg, resource_count, wanted, [&](entity_id body, std::size_t r) {
        out.made[body][r] = true; // a first touch value-initialises the row to false
        return false;
    });
    return out;
}
} // namespace

import_makers find_import_makers(const world& w, const recipe_registry& reg)
{
    return makers_on(w, reg, [](entity_id) { return true; });
}

bool body_makes(const world& w, const recipe_registry& reg, entity_id body, std::size_t r)
{
    // A scope leaves out a body the rule does not hold.
    if (w.import_makers_slot.p != nullptr && needs_a_maker(w, reg, body))
        return w.import_makers_slot.p->makes(body, r);
    return body_makes_now(w, reg, body, r);
}

bool shelf_imports(const world& w, const recipe_registry& reg, const market_component& m,
                   std::size_t r)
{
    return shelf_may_import(m, r)
        && (!needs_a_maker(w, reg, m.body) || body_makes(w, reg, m.body, r));
}

bool shelf_imports_now(const world& w, const recipe_registry& reg, const market_component& m,
                       std::size_t r)
{
    return shelf_may_import(m, r)
        && (!needs_a_maker(w, reg, m.body) || body_makes_now(w, reg, m.body, r));
}

import_makers_scope::import_makers_scope(const world& w, const recipe_registry& reg)
    : m_world(w), m_outer(std::move(w.import_makers_slot.p))
{
    w.import_makers_slot.p = std::make_shared<import_makers>(
        makers_on(w, reg, [&](entity_id body) { return needs_a_maker(w, reg, body); }));
}

import_makers_scope::~import_makers_scope()
{
    m_world.import_makers_slot.p = std::move(m_outer);
}
