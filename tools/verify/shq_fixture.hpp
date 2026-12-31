#pragma once

// ---------------------------------------------------------------------------
// shq_fixture.hpp - stand a nation's Strategic Headquarters in a hand-built world.
// MARKETS.md § The one held stock: a military good (`shq_good`: refined fuel, rations,
// ordnance and the kit goods) is read and drawn from the nation's SHQ at its capital,
// never from a market shelf. A fixture that hires must therefore stage those goods here.
// ---------------------------------------------------------------------------

#include "world/shq.hpp"
#include "world/world.hpp"

/// @p nation's capital is @p tile, which it holds, with an SHQ there. The stock is the caller's.
inline shq_component& stand_shq(world& w, entity_id nation, entity_id tile)
{
    w.set_tile_nation(tile, nation);
    w.nations.at(nation).capital_tile = tile;
    shq_component& s = w.shqs[tile];
    s.nation = nation;
    return s;
}

/// Stocks @p s with @p qty of every military good in @p goods; any other good is a shelf's.
template <typename Goods>
void stock_shq(shq_component& s, const Goods& goods, float qty)
{
    for (const resource_type g : goods)
        if (shq_good(g))
            s.stock[static_cast<std::size_t>(g)] = qty;
}
