#pragma once

// A BODY IMPORTS ONLY WHAT IT MAKES (BL-1921; docs/economy/MARKETS.md § An empty shelf
// imports, Ben 2026-12-15). An empty shelf's draw may arrive from outside the world only
// while some building on that body, of any nation, is producing the good. Every body but
// the home world keeps the rule; home imports freely (Ben, 2026-12-16), behind the dial
// `price_band_params::imports_need_a_maker_at_home`.
//
// THE ONE ANSWER. `shelf_imports` is the whole rule, and every site that draws, bills,
// quotes or scores an import asks it. The shelf's half alone is `shelf_may_import`
// (components.hpp); nothing outside this file reads that half on its own.
//
// WHAT "PRODUCING" READS: the world's CURRENT STATE - a completed, staffed, not
// mothballed, not state-idled building whose recipe or target makes the good - and
// deliberately NOT last tick's real output. Three reasons:
//   1. DEADLOCK. A maker that ran dry for one month would stop counting, so its own good
//      would stop importing, so the plants its inputs come from could stop in turn, and
//      nothing that stopped could ever start again. Read from the recipe, two plants that
//      feed each other both count while they stand, and the import bridges the gap it
//      exists for. A maker short of an input or of power therefore still counts: it is an
//      industry with a dry shelf, not an absent one.
//   2. The last tick's output is in no saved world field, so a loaded world would answer
//      differently from the one it was saved from. This reads only what the save carries.
//   3. A plant whose recipe was just switched answers for what it will make, not for the
//      good it has left.
// A mine is the exception the rule needs: its reserve is part of its state, so a spent
// deposit is not producing, judged by the tick's own floor (`deposit_min_taper` of the
// stack's combined draw, at a full labour grant).

#include "components.hpp"

#include <array>
#include <cstddef>
#include <map>
#include <memory>

struct world;
class recipe_registry;

/// Every good each body makes, walked once.
struct import_makers
{
    std::map<entity_id, std::array<bool, resource_count>> made; ///< body -> good
    bool makes(entity_id body, std::size_t r) const
    {
        const auto it = made.find(body);
        return it != made.end() && r < resource_count && it->second[r];
    }
};

/// The set over the whole world. Pure.
import_makers find_import_makers(const world& w, const recipe_registry& reg);

/// Is any building on @p body producing @p r? Reads the open `import_makers_scope`'s set
/// where one is open, else the world as it stands.
bool body_makes(const world& w, const recipe_registry& reg, entity_id body, std::size_t r);

/// The whole rule: @p m holds none of @p r, the good may import at all
/// (`shelf_may_import`), and @p m's body makes it. The home world's half of that last
/// clause is asked only while `price_band_params::imports_need_a_maker_at_home` is true.
bool shelf_imports(const world& w, const recipe_registry& reg, const market_component& m,
                   std::size_t r);

/// The same, always off the world as it stands, never an open scope's set: for a write
/// made BETWEEN ticks (a placement's opening rate), whose answer must not depend on who
/// is drawing a frame.
bool shelf_imports_now(const world& w, const recipe_registry& reg, const market_component& m,
                       std::size_t r);

/// Holds the body sets FIXED while it lives, so a pass builds them once and every draw in
/// it reads the same answer: the economy tick, the scorer's pass, a frame's forecasts.
/// Takes the world as it stands when opened, whatever scope is open around it, and puts
/// that one back on close. Never outlives the call that opened it, so nothing about it is
/// state: not saved, not hashed, and a copied world starts without it.
class import_makers_scope
{
public:
    import_makers_scope(const world& w, const recipe_registry& reg);
    ~import_makers_scope();
    import_makers_scope(const import_makers_scope&)            = delete;
    import_makers_scope& operator=(const import_makers_scope&) = delete;

private:
    const world&                   m_world;
    std::shared_ptr<import_makers> m_outer;
};
