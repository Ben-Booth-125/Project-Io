#pragma once

#include "world/survey_system.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include <algorithm>
#include <cstdint>
#include <vector>
#include "world/world.hpp"

// ---------------------------------------------------------------------------
// The player's DEPOSIT knowledge of one body (BL-1610) — docs/ui/DISCOVERY.md
// § Mapping, then prospecting; docs/ui/PLANETARY.md § Survey mask.
// ---------------------------------------------------------------------------
// Off the home world ground is first MAPPED (its terrain drawn), region by
// region, and only then PROSPECTED (its deposit bands drawn), province by
// province (BL-1798 (prospecting rework)). The canvases already draw the mapped
// half from the per-body mirror (`body_component::survey`, survey_tile_visible).
// This answers the second half: may a surface draw this tile's DEPOSITS for the
// player? Every surface that draws a deposit — the Resource lens and its key,
// the hover card, the tile summary, the province's deposit table — asks it, so
// none of them can show a band the player's nation has not prospected.
//
// Readable when ANY of:
//   - the body is the home world or the star (`survey_knowledge_applies` false),
//     or its mirror reads `surveyed` (every region mapped and every province
//     prospected), or the god view is up;
//   - the player nation's own record prospected the tile's province (a per-tile
//     MASK built once per view from those provinces' tiles, so a per-tile loop
//     is one array read).
// (The dispatched survey probe, which revealed terrain and deposits together,
// is retired: BL-1639 (retire survey probe).)
// Pure reads of the live world; nothing kept between frames.
// ---------------------------------------------------------------------------

namespace ui {

struct prospect_view
{
    entity_id                    body  = null_entity;
    bool                         all   = true;    ///< Every tile's deposits are readable.
    const body_survey_knowledge* k     = nullptr; ///< The player nation's record, or null.
    survey_state                 s     = {};      ///< The viewing seat's mirror of the body (BL-1882).
    int                          gw = 1, gh = 1;
    /// BL-1798: gw*gh, 1 = the tile lies in a province the player has prospected
    /// (built once per view from those provinces' tiles); empty = none.
    std::vector<uint8_t>         mask;

    /// May tile (col, row) of `body` draw its deposits for the player?
    bool readable(int col, int row) const
    {
        if (all)
            return true;
        if (col < 0 || row < 0 || col >= gw || row >= gh)
            return false;
        const std::size_t i = static_cast<std::size_t>(row) * static_cast<std::size_t>(gw)
                            + static_cast<std::size_t>(col);
        return i < mask.size() && mask[i] != 0;
    }
};

/// The player's deposit knowledge of @p body. @p god_view lifts it (the spectator
/// god view, BL-408), as it lifts the survey mask: at the draw call only.
inline prospect_view prospect_view_of(const world& w, entity_id body, bool god_view = false)
{
    prospect_view v;
    v.body = body;
    const auto bit = w.bodies.find(body);
    if (god_view || bit == w.bodies.end() || !survey_knowledge_applies(w, body)
        || seat_survey_of(w, viewing_seat(w), body).phase == survey_phase::surveyed) // BL-1882
        return v; // all
    v.all   = false;
    v.gw    = std::max(1, bit->second.grid_width);
    v.gh    = std::max(1, bit->second.grid_height);
    v.s     = seat_survey_of(w, viewing_seat(w), body);
    v.k     = survey_knowledge_of(w, viewing_nation(w), body);
    if (v.k != nullptr && !v.k->provinces.empty())
    {
        v.mask.assign(static_cast<std::size_t>(v.gw) * static_cast<std::size_t>(v.gh), 0);
        for (const uint32_t pid : v.k->provinces)
        {
            const province* pr = w.provinces.find(pid);
            if (pr == nullptr || pr->body != body)
                continue; // an id an in-play merge retired: no province now
            for (const entity_id t : pr->tiles)
            {
                const auto tit = w.tiles.find(t);
                if (tit == w.tiles.end())
                    continue;
                const int c = tit->second.grid_x, r = tit->second.grid_y;
                if (c >= 0 && r >= 0 && c < v.gw && r < v.gh)
                    v.mask[static_cast<std::size_t>(r) * static_cast<std::size_t>(v.gw)
                           + static_cast<std::size_t>(c)] = 1;
            }
        }
    }
    return v;
}

/// One tile, uncached: for a surface that asks about a handful of tiles (a card,
/// a province's members). A per-tile loop builds one `prospect_view` instead.
inline bool tile_deposits_readable(const world& w, const tile_component& t, bool god_view = false)
{
    return prospect_view_of(w, t.body, god_view).readable(t.grid_x, t.grid_y);
}

} // namespace ui
