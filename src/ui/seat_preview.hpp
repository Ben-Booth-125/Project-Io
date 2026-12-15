#pragma once
/// @file seat_preview.hpp
/// THE DRAWN NATION'S PREVIEW (BL-1901; STARTUP.md § The seat, Ben 2026-12-11, NR-1375).
///
/// ITS QUESTION: which nation am I? The seat is drawn at random (no pick screen); the draw
/// is taken as soon as the majors are fixed -- right before the settle, on the worker that
/// is finishing the world -- and the drawn nation is shown on whatever surface waits on
/// the remaining steps: the loading screen and the texture bake (the cold path), round 6's
/// tail (the wizard path). Reading, not a choice: no reroll, no Confirm, no press.
///
/// THE THREAD BOUNDARY. `build_seat_preview` runs on the worker, over the worker's OWN
/// world, inside `finish_campaign_world`'s before-settle hook -- synchronously, so nothing
/// else touches that world while it reads. It copies out plain data (strings, ids, a tile
/// raster) and reads no UI state: no colour table, no name cache, nothing the main thread
/// writes. Colours are resolved on the main thread when the preview is drawn. The settle's
/// figures (treasury, GDP) are added on the main thread once the world has landed
/// (`settle_seat_preview`), as a fresh copy: a published preview is never written again.

#include "world/spawn_seat.hpp"
#include "world/world.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class recipe_registry;
struct economy_report;
struct generation_report;

namespace ui {

struct seat_preview
{
    /// The drawn major (`null_entity` when the world holds no major to draw).
    entity_id     nation    = null_entity;
    /// The draw seed the session rolled (or `--draw-seed` named).
    std::uint32_t draw_seed = 0;
    /// The ranking the draw walked, taken at the hook (before the settle). Kept so the
    /// draw is re-runnable against exactly what it read: the same ranking and the same
    /// draw seed give the same nation (`draw_spawn_seat`).
    spawn_seat_result ranking;

    std::string name;       ///< The nation's name.
    std::string character;  ///< "a mercantile state, moderate on its borders"
    std::string origin;     ///< The one origin sentence (STARTUP.md § The seat).
    std::string capital;    ///< The capital city's name, or empty.

    int    tiles      = 0;
    int    centres    = 0;
    double population = 0.0; ///< thousands

    struct neighbour
    {
        entity_id   nation = null_entity;
        std::string name;
        bool        major  = false;
        bool        grudge = false; ///< a negative Trust either way (the grudge record's seeding)
    };
    std::vector<neighbour> neighbours; ///< land-border neighbours on the home body, by id

    /// The home body's map: one cell per tile, row-major, `gw * gh`.
    entity_id                 body = null_entity;
    int                       gw = 0, gh = 0;
    std::vector<entity_id>    owner; ///< the holding nation, or null_entity (water or unheld)
    std::vector<std::uint8_t> water; ///< 1 = water
    int                       capital_col = -1, capital_row = -1;

    // --- the settle's figures: filled once the world lands ------------------------------
    bool   settled  = false;
    double treasury = 0.0;
    double gdp_year = 0.0;
    bool   gdp_read = false;
};

/// Draw the seat over @p w with @p draw_seed and build its preview. Pure and const: rank
/// the majors exactly as the seat always has (`rank_spawn_candidates` on @p landscape),
/// take the weighted draw against @p draw_seed (`draw_spawn_seat`), and copy out what the
/// preview shows. Safe on a worker over a world nothing else touches. @p epoch_year dates
/// the origin sentence.
std::shared_ptr<const seat_preview> build_seat_preview(const world& w,
                                                       const generation_report& report,
                                                       const landscape_score& landscape,
                                                       std::uint32_t draw_seed,
                                                       std::int32_t epoch_year);

/// The same preview with the settle's figures filled in, read off the landed world @p w
/// (main thread). @p nation is read from @p base.
std::shared_ptr<const seat_preview> settle_seat_preview(const seat_preview& base, const world& w,
                                                        const recipe_registry& reg,
                                                        const economy_report& last);

} // namespace ui
