#pragma once

#include "detail_level.hpp"     // fold_state — the drill-through disclosure target (BL-214)
#include "world/components.hpp"   // building_type / resource_type
#include "world/campaign_battle.hpp" // battle_day_record - the battle viewer's copy (BL-1750)
#include "world/corp_command.hpp" // corp_command — the seam the ledger presses queue onto
#include "world/entity.hpp"
#include "world/sentiment.hpp"    // sentiment_value — the Diplomacy ledger's trend samples
#include "world/space_command.hpp" // space_command — the Space ledger's presses queue onto it

#include <imgui.h>
#include <array>
#include <cstdint>
#include <map>
#include <memory>

namespace ui::ground { struct bake_source; } // ground_bake.hpp (BL-1670: ground_view::src)
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <vector>
#include <vector>

/// Which rung of the canvas zoom ladder currently fills the primary viewport.
/// The minimap shows the rung one step *out* (towards solar) from this.
enum class canvas_level
{
    solar,           ///< The whole system: the star and every body orbiting it.
    circumplanetary, ///< One planet and its moons / local space.
    planetary,       ///< One body's hex tile surface.
};

/// Which data overlay (if any) is drawn on top of the canvases. The minimap
/// mode bar toggles these; overlay_mode::none is the plain canvas. Reserved for
/// the economic/military lenses later layers add — Layer 5 supply routes are the
/// first hard requirement. See CANVASES.md ("What is deferred"), MINIMAP.md
/// (mode bar), and ui/overlay.hpp.
enum class overlay_mode
{
    none = 0,    ///< No overlay; the plain canvas.
    supply,      ///< Supply routes / convoy paths (Layer 5).
    market,      ///< Market / price lens (per-body price wash; see LENSES.md § Market lens).
    // `country` RETIRED (BL-601, Ben 2026-08-24): "National borders should not
    // diffuse together, instead they should borders extending their colour
    // inwards. With this, we can drop the nation lens." The lens dissolved
    // rather than being deleted — its content is always-on chrome now, the
    // national border band in body_surface_canvas.cpp, drawn like roads. The
    // selection route it owned (hovered tile → owning nation → Nation ledger)
    // moved onto the band itself: click the border, get the nation.
    // BL-1406 (Ben, 2026-10-23): the Corporation lens RETIRED with the
    // corporation (LENSES.md § Corporation and Company lenses — retired). The
    // slot is KEPT because the save's view bindings hold the enum's integer:
    // deleting it would re-point every later lens in an old save. A retired
    // slot is never drawn, never on the strip and skipped by the cycle
    // (`overlay_is_retired`); a save that held it loads as `none`.
    retired_corporation_, ///< RETIRED (BL-1406). Never a live lens.
    resource,    ///< Single-resource deposit lens: flat fill over the contiguous deposit. See LENSES.md § Resource lens.
    population,  ///< Per-tile habitability tint (dark → liveable green). See LENSES.md § Population lens.
    // Opportunity and Production were `overlay_mode` values here (BL-604, Ben
    // 2026-08-24: "retire the opportunity lens and the production intensity
    // lens"). Every lens costs a bar slot, a key, three doc rows and a
    // selection-routing rule permanently; these two were per-tile value
    // surfaces whose read the Scarcity lens (and the since-retired Industry
    // lens) already carried between them. The sentinel below is what the cycle counts, so the roster
    // re-numbers itself with no hand-kept constant to follow.
    scarcity,    ///< Per-market supply-shortfall blocks (hot where demand outran supply). See LENSES.md § Scarcity lens.
    // BL-1488 (Ben, 2026-11-04: "we can remove the industry lens, it's not that
    // informative"): the Industry lens RETIRED. Slot kept for the same save
    // reason as BL-1406's — the view bindings hold the enum's integer.
    retired_industry_, ///< RETIRED (BL-1488). Never a live lens.
    // BL-1831 (Ben, 2026-12-03, NR-1300: "Retire them."): the Reach and
    // Supply-routes lenses RETIRED (LENSES.md § Reach and Supply-routes lenses —
    // retired). Both slots are KEPT for the BL-1406 save reason: the view
    // bindings hold the enum's integer, so deleting either would re-point
    // continent, throughput and every lens after them in an old save.
    retired_reach_, ///< RETIRED (BL-1831). Never a live lens.
    continent,   ///< Tectonic plates from the Continents/Drift pass: per-plate tint + boundary emphasis, read from the generation report. BL-226. See LENSES.md § Continent lens.
    retired_supply_routes_, ///< RETIRED (BL-1831). Never a live lens.
    throughput,    ///< Active Logistic Points: the reach envelope (served / beyond reach) plus a per-anchor LP magnitude disc. BL-598. See LENSES.md § Throughput lens.
    // Ben, 2026-08-28: corporation and company are now DIFFERENT WORDS (GLOSSARY.md).
    // A corporation is a named operating firm — the player and its rivals; a company
    // is a BL-365 background firm (`corporation_component::is_background`). The
    // Corporation lens narrowed to the former on the same ruling, so this is the
    // only way to see the latter. Appended at the end rather than beside
    // `corporation` because the value is serialised in the save's view bindings —
    // inserting mid-enum would silently re-point a saved lens.
    // BL-1406: RETIRED with the company, slot kept for the same save reason.
    retired_company_,  ///< RETIRED (BL-1406). Never a live lens.
    trade_flow,    ///< The player's dispatcher: market-to-market shipment arrows + a marker per short market coloured by why the surplus did not go. BL-1222. See LENSES.md § Trade-flow lens.
    // The Nations lens (BL-1323, Ben 2026-10-14) is a NEW value, appended, never
    // a revival of the retired `country` above: the save's view bindings hold
    // the enum's integer, so re-using a slot would re-point a saved lens. It
    // paints each nation's whole territory; the border band stays the plain
    // map's chrome. See LENSES.md § The Nations lens.
    nations,       ///< Each nation-owned tile filled in its nation's identity colour. BL-1323.
    // The Survey lens (BL-1808, Ben 2026-12-03) is a space-rung lens, appended for
    // the same save reason: each body washed by the player's mapped and prospected
    // shares. See LENSES.md § Survey lens.
    survey,        ///< Space rungs: each body's mapped and prospected shares for the player. BL-1808.
    count,         ///< Sentinel — keep last. The lens-cycle wrap (canvas_command.cpp) derives its modulus from this, so a new lens above is reachable without touching a hand-kept count.
};

/// BL-1406 / BL-1488 / BL-1831: true for a lens slot kept only so a saved integer keeps its meaning.
/// A retired slot is never drawn; the cycle steps over it and a load maps it to
/// `overlay_mode::none`.
constexpr bool overlay_is_retired(overlay_mode m)
{
    return m == overlay_mode::retired_corporation_ || m == overlay_mode::retired_company_
        || m == overlay_mode::retired_industry_
        || m == overlay_mode::retired_reach_ || m == overlay_mode::retired_supply_routes_;
}

/// A selectable on-canvas marker registered each frame by the Planetary canvas
/// draw pass. Hit-test priority (highest first): unit > building > tile. (No
/// market-centre kind: its glyph and hit zone retired, Ben 2026-10-10.) Unit outranks building (BL-575) to match the repeat-click cycle's own
/// order (battle, unit, province, building, tile — SELECTION.md), so a unit
/// standing on a built tile is reachable on the FIRST click rather than only
/// after cycling past the building.
/// Cleared and rebuilt every frame by body_surface_canvas. See BL-059, BL-031.
struct marker_hit_zone
{
    entity_id id = null_entity; ///< The entity this marker represents (building, or — for `kind::unit` — the lowest-id unit in the province/owner group the marker draws).
    enum class kind : uint8_t { building, unit } kind = kind::building;
    ImVec2    centre{};         ///< Marker centre in screen pixels (this frame).
    float     radius = 0.0f;   ///< Hit-test radius in screen pixels.
    /// On the 3D ground a counter stands upright, moved whole from its flat point to where
    /// the camera shows its anchor. Such a zone is asked with the SCREEN cursor less
    /// `shift`, not the ground under the cursor - a press on a tall marker's top would
    /// otherwise pick the ground behind it.
    bool      stands = false;
    ImVec2    shift{};
};

/// The grain of a STRUCTURE selection: a region-scale entity the player selects
/// by its BOUNDARY rather than by anything sitting on a tile.
///
/// Deliberately a family and not a nation flag (BL-601, Ben 2026-08-24). The
/// national border band is its first member — the always-on band is what carries
/// a nation on screen now that the Country lens has retired, so the band is what
/// opens it — but nothing about the mechanism is nation-shaped: a plate boundary,
/// a market catchment rim or a corp territory edge is one more value here and one
/// more producer of zones, with the resolver and the click path untouched. BL-603
/// generalises exactly this pattern, which is why it is not a special case.
enum class structure_kind : uint8_t
{
    none,        ///< No structure under the pointer, or the lens has none.
    nation,      ///< A generated nation, selected by its national border band.
    market,      ///< A market and its whole catchment (Market and Scarcity lenses).
    // BL-1406: the corporation and company structures retired with their lenses.
    // The two NON-ENTITY structures (Ben, 2026-08-28, choosing option A). Both
    // are regions the lens already draws and the player could not select: a
    // deposit is every tile carrying the lens's resource, a plate is a Voronoi
    // region of `continent_state::plate_id`. Neither has an entity id, so
    // neither travels in `selected_entity` — they get their own fields below, on
    // the precedent BL-511 set with `selected_province` and BL-469 with the
    // battle triple. `structure_hit_zone::id` carries a SYNTHETIC key for these
    // (resource index / plate index, both +1 so 0 stays "none"), which is safe
    // because every comparison also tests the kind.
    deposit,     ///< A resource deposit — every tile carrying the lens's resource (Resource lens).
    plate,       ///< A tectonic plate (Continent lens).
    // THE GROUND, for a HOVER READ ONLY (Ben, 2026-10-20, BL-1353 option A). The
    // Throughput lens's field is the player nation's per-tile coverage, so the
    // pointer resolves to the tile itself and the card reads why the figure is what
    // it is. The id is the tile. A click on it is INERT, exactly as on ground the
    // lens has no answer for - the click path treats this kind as no answer.
    ground,      ///< The player nation's ground under the Throughput lens (hover only).
};

/// One segment of a structure's boundary, registered by the draw pass so the
/// click and hover paths can hit-test it.
///
/// A segment, not a point, because a boundary is a line — and a line is not
/// clickable at play zoom, so `half_width` gives it a real corridor, independent
/// of how thick the border is drawn. Cleared and rebuilt every frame by
/// body_surface_canvas, alongside `marker_hit_zones`.
struct structure_hit_zone
{
    entity_id      id   = null_entity;          ///< The structure entity (a nation, today).
    structure_kind kind = structure_kind::nation;
    ImVec2    a{};                              ///< Segment start, screen px (this frame).
    ImVec2    b{};                              ///< Segment end, screen px (this frame).
    float     half_width = 0.0f;                ///< Hit corridor half-width, screen px.
};

/// One (province, owner) GROUP of units, built each frame for the Planetary
/// canvas's unit marker (BL-575). Units sharing a province and an owner draw as
/// ONE marker with a count badge rather than one per unit/tile — the province is
/// now a unit's command grain (BL-511's march_unit retarget; corp_command.hpp),
/// exactly as the existing building "+N" stack badge already groups several
/// buildings sharing one tile.
/// One counter marching between two tiles, as this frame drew it (BL-1507;
/// MILITARY.md § Land — on the canvas). Rebuilt every frame by the Planetary canvas;
/// the `ids` are the units walking together on the same hop at the same pace, ascending,
/// so `ids.front()` is the counter's hit-zone id. View state only.
struct unit_glide
{
    std::vector<entity_id> ids;
    entity_id owner = null_entity;
    entity_id from  = null_entity; ///< The tile the march still stands on (the sim's position).
    entity_id to    = null_entity; ///< The next hop.
    float     t     = 0.0f;        ///< March fraction of the hop, 0..1: the bank over the hop's price.
    float     x     = -1.0f;       ///< Where the counter drew (screen, first wrap copy); -1 off screen.
    float     y     = -1.0f;
};

/// BL-1750 (SELECTION.md § The battle element): one battle mark as this frame drew it,
/// at the midpoint of the edge between the attacking stack's tile and the defended tile.
/// `pos` is the mark's FLAT ground point; on the 3D ground the mark stands upright where
/// the camera shows it, so - as a unit counter's zone - a press is asked with the screen
/// cursor less `shift` when `stands`, else with the ground point under the cursor. A press
/// inside `r` selects the battle and toggles the viewer. `screen` is where it is drawn.
struct battle_mark_drawn
{
    ImVec2    pos{};
    ImVec2    screen{};
    bool      stands   = false;
    ImVec2    shift{};
    float     r        = 0.0f;
    entity_id tile     = null_entity;
    entity_id attacker = null_entity;
    entity_id defender = null_entity;
    uint32_t  province = 0;
    bool      mine     = false; ///< The player is a side (the viewer opens only on these).
};

/// BL-1750 (SELECTION.md § The battle viewer): the viewer's view state. Its copy of the
/// battle's day record is refreshed from the live battle every frame and kept, with who
/// held the field, once the battle is erased, until the player closes it.
struct battle_viewer_state
{
    bool      open     = false;
    entity_id tile     = null_entity; ///< The battle's identity: (tile, attacker, defender).
    entity_id attacker = null_entity;
    entity_id defender = null_entity;
    uint32_t  province = 0;
    /// The pressed mark's screen position: the popup opens BESIDE it, never over it, so
    /// the re-press that closes it (the toggle rule) can always reach the mark.
    ImVec2    anchor{};
    bool      place    = false;   ///< Position the window from `anchor` on its next draw.
    bool      concluded     = false;
    entity_id field_held_by = null_entity; ///< Concluded only; null for a break-off or unknown.
    bool      broke_off     = false;
    std::vector<battle_day_record> days;
    /// Every unit the record has named, in first-seen order: what the viewer needs of it
    /// once it is gone (its class's image, its nouns, whether it joined from beside).
    struct unit_info
    {
        entity_id   id = null_entity;
        uint8_t     side = 0;   ///< 0 attacker, 1 defender (the record's tag).
        uint8_t     cls  = 0;   ///< land_class.
        uint16_t    type = 0;   ///< Roster type, for its display name.
        bool        joined = false;
        bool        type_known = false; ///< Read from the live unit once.
        std::string noun_one, noun_many;
    };
    std::vector<unit_info> units;
    std::size_t units_noted = 0; ///< Days of the record already walked for units.
    // Live only (Ben, 2026-11-27): the viewer always shows the latest recorded day; the
    // timeline draws the history behind it, and nothing scrubs or replays it.
    /// The day the smoke last started on, and when (ImGui time): a sub-unit hit on the
    /// day shown puffs smoke once each time that day comes up.
    int    smoke_day = -1;
    double smoke_t0  = 0.0;
};

struct unit_marker_summary
{
    entity_id owner       = null_entity; ///< The corp/nation entity owning this group.
    entity_id sample_unit = null_entity; ///< Lowest-id unit in the group — the marker's click/hover target (marker_hit_zone::id).
    int       count       = 0;           ///< Number of unit ENTITIES in the group (not summed manpower).

    // BL-1425: the counter's two bars, summed over the group's units.
    long long men           = 0; ///< Men standing (HP).
    long long establishment = 0; ///< The count the units are raised to (unit_establishment).
    long long ready_men     = 0; ///< Sum of men x readiness_permille: / men / 1000 is the men-weighted readiness.
    bool      seen          = true; ///< Every unit in the group is SEEN by the player (unit_seen_by_player): a rival's bars draw only then.

    /// Contract-committed stub (BL-575, wave 1). Always false — no writer sets
    /// it true yet. BL-573 (wave 4 of the same batch) adds the real per-unit
    /// committed flag this will fold from; left here now, with the ring already
    /// wired to read it in icons::unit_marker, so BL-576 (the contracts ledger)
    /// needs no further UI plumbing change once that flag exists.
    bool      committed   = false;
};

/// Construction (building-placement) interaction state. When `active`, the
/// Planetary canvas enters placement mode: a ghost marker of `type` follows the
/// cursor, tinted by `placement_rules::can_place`, and the select-on-click is
/// suppressed; a click enqueues a construction request (see `pending_tile`) the
/// app executes against the world (build-cost spend + world mutation, via
/// construction.hpp). The per-tile build entry also lives on the tile Selection
/// element (the build front door, SELECTION.md).
struct construction_state
{
    bool          active = false;                          ///< Whether placement mode is engaged (set by the construction panel's Build section).
    building_type type   = building_type::extraction_site; ///< The building type being placed.
    resource_type target = resource_type::iron_ore;        ///< Extraction target for the placed building; meaningful only for extraction_site.

    /// Pending construction request — set by the build front door (the tile
    /// Selection element, SELECTION.md) or a placement-mode canvas click, and
    /// executed by `app::render` against the mutable world (the UI surfaces hold
    /// only `const world&`, so the mutation is centralised in app). `null_entity`
    /// = nothing pending; `pending_type` / `pending_target` carry the request.
    entity_id     pending_tile   = null_entity;
    building_type pending_type   = building_type::extraction_site;
    resource_type pending_target = resource_type::iron_ore;

    /// Processing recipe the request was priced on (BL-162). The construction ledger
    /// lists one row per recipe, so the recipe the player chose has to survive to
    /// `construct_building`; `no_recipe` (the default, and what a canvas placement
    /// leaves) falls back to the seeded "steel". Cleared with `pending_tile`.
    std::uint16_t pending_recipe = no_recipe;
    /// The request came from the tile card's Build here "+" (Ben, 2026-11-25: "Clicking a +
    /// shouldn't open the building page, it should stay on the same selection element"):
    /// the tile stays selected after the build. Cleared with `pending_tile`.
    bool          pending_keeps_tile = false;

    /// Pending road-placement request (BL-147 core, BL-172 tier) — set by the build front door's
    /// Track/Road/Highway affordances and executed by `app::render` via `place_road` (a road is a
    /// per-tile mutation, not a building, so it takes a distinct path from `pending_tile`).
    /// `null_entity` = nothing pending; `pending_road_tier` carries which tier (1/2/3) to place.
    entity_id     pending_road_tile = null_entity;
    std::uint8_t  pending_road_tier = 1;
    /// BL-1370: the hex SIDE of `pending_road_tile` the crossing runs across —
    /// a road is an edge, so the request names the neighbour (LOGISTICS.md § 4).
    /// `k_road_side_auto` is no longer written by any player surface: the armed
    /// second press resolves a real side, and the auto guess is what made a
    /// roaded tile answer "this tile already has an equal or better road".
    std::uint8_t  pending_road_side = k_road_side_auto;

    /// ARMED ROAD TARGETING (BL-1370; construction.md § "A road is built from a
    /// road to a tile, in two presses"). The road row's Build press arms rather
    /// than builds: it records the tile the crossing starts FROM and the tier,
    /// the Planetary canvas highlights every neighbour
    /// `placement_rules::can_place_road` admits, and the next press on one of
    /// them resolves the side into `pending_road_*` above. A press anywhere else
    /// disarms. `null_entity` = not armed. VIEW state, not serialised.
    entity_id     road_arm_tile = null_entity;
    std::uint8_t  road_arm_tier = 1;

    /// THE BUILD A ROAD DOOR (Ben, 2026-11-25): the tile card's press on a roadless tile
    /// opens the construction ledger "scrolled to the bottom", the Road fold open. Frames
    /// left to hold the scroll: a scroll lands the frame after it is asked, against the
    /// height the ledger laid out the frame before. VIEW state, not serialised.
    int           scroll_to_roads = 0;

    /// The tile card's Build here search (Ben, 2026-11-25: "let's put a search box at the
    /// top"): rows whose name holds this text, any case. Kept across tiles. VIEW state.
    char          build_here_search[64] = {};

    /// BL-1255 (rail construction UI). Rail is built from the per-tile building
    /// list like anything else (LOGISTICS.md 4c). `pending_track_tile` is a Track
    /// row's Build press (one lay_track for the seat nation); `pending_station_tile`
    /// a Railway Station row's (build type 11 for the nation). app::render executes
    /// both through apply_corp_command; `rail_message` words the last outcome.
    entity_id              pending_track_tile   = null_entity;
    entity_id              pending_station_tile = null_entity;
    std::string            rail_message;

    /// Pending hire-unit request (BL-324) — set by the build front door's Hire
    /// affordance (the construction ledger's roster section) and executed by
    /// `app::render` via `apply_corp_command`'s `hire_unit` verb. Same deferred
    /// path as `pending_tile`, for the same reason (const-world UI surfaces).
    /// `null_entity` = nothing pending; `pending_hire_unit_type` is an index
    /// into `unit_roster_table()`.
    entity_id     pending_hire_tile      = null_entity;
    std::uint16_t pending_hire_unit_type = 0;

    /// Pending demolition request — set by the building Selection element's Demolish
    /// control and executed by `app::render` via `demolish_building`. Takes the same
    /// deferred path as `pending_tile` for the same reason (UI surfaces hold only
    /// `const world&`), and additionally because erasing from `w.buildings` while a
    /// draw pass is iterating it would invalidate the iteration.
    entity_id     pending_demolish = null_entity;

    /// THE BUILD HERE "-" (Ben, 2026-11-25): one fewer of this kind on this tile, executed
    /// by `app::render` via `reduce_on_tile` - the newest queued order first, then a site
    /// still building, and only then a standing building. `null_entity` = nothing pending.
    entity_id     pending_reduce_tile   = null_entity;
    building_type pending_reduce_type   = building_type::extraction_site;
    resource_type pending_reduce_target = resource_type::iron_ore;
    std::uint16_t pending_reduce_recipe = no_recipe;

    /// A Construction ledger queue row's cancel (Ben, 2026-11-25: shown in the construction
    /// queue only): the index into `world::build_queue`, or -1 for none.
    int           pending_cancel_queued = -1;


    // (BL-343's pending_law_toggle lived here until BL-480: enactment is the
    // author nation's act now, so no player surface enqueues a law flip.)

    /// Last construction outcome, set by app after executing a request — a short
    /// human string shown by the build UI ("Built.", "Can't afford it.", …).
    std::string   last_message;

    /// Which bounded sub-view the nav-rail slot-3 **Construction ledger** shows.
    ///
    /// **0 = Construction** — the collapsible build QUEUE ("what is under way, and
    /// what is it costing?") sitting above the tile-selection build bar
    /// (`draw_construction_ledger_body`, selection_panel.cpp). ONE construction
    /// element with TWO DOORS: the rail slot and the tile Selection element's
    /// Construct button both open this view, so there is a single build bar
    /// implementation rather than a panel copy and a card copy.
    /// **1 = Buildings** — the player's estate grouped by building type, one row
    /// per type with a count and a total profit; expanding a row lists that
    /// type's own buildings, and pressing one selects it and draws its levers.
    ///
    /// Defaults to **Buildings**: the queue is empty most of the time, so opening
    /// on it makes the ledger's front door an empty room, while the player always
    /// owns buildings. 0 Construction, 1 Buildings, 2 Site Finder (Ben, 2026-11-09).
    int           panel_view = 1;

    /// Which type group the Buildings view has expanded — the group's display
    /// name, empty for none. Held here rather than left to ImGui's own
    /// `CollapsingHeader` storage so it is one-at-a-time (an accordion), stable
    /// across a re-layout, and drivable/readable by a verify script. Re-pressing
    /// the open header closes it, which is the Toggle rule a header obeys by
    /// construction. VIEW state, not serialised.
    std::string   buildings_expanded;

    /// Whether the Construction view's queue section is expanded. Collapsed by
    /// default and collapsed most of the time, because the queue is usually
    /// empty: closed it costs one line, and the build bar below it is then what
    /// the player meets. VIEW state, not serialised.
    bool          queue_open = false;
};

/// One construction-grid COLUMN as it was drawn this frame (BL-1368): which
/// column it is, the explainer its own hover card carries, and the centre of its
/// cell so a check can hover that column and nothing else.
///
/// A construction row is one line of glyphs and abbreviations and each column
/// explains itself in the hover, so neither half is provable from a capture: the
/// surface reports its own columns instead. VIEW state, not serialised.
struct ui_grid_col
{
    std::string key;         ///< "name", "cost", "makes", "stack", "state", "bar", "act", "eta", "count".
    std::string text;        ///< That column's explainer — one or two short sentences.
    float       x = -1.0f;   ///< The cell's centre, screen px.
    float       y = -1.0f;
};

/// The Military ledger's view state (rail slot 7; docs/ui/ledgers/military.md),
/// plus where its controls landed this frame so a verify script presses the REAL
/// control. VIEW state, not serialised.
struct military_ledger_state
{
    /// 0 = Recruit (default: the act the ledger exists for), 1 = Design.
    int       view = 0;
    /// The chosen base (a `military_base` building id). A target selector, exempt
    /// from the toggle rule; re-validated every frame, falling back to the lowest id.
    entity_id base = null_entity;
    /// Set by a Raise press: the Recruit tab then shows the hire seam's answer
    /// (`construction.last_message`, written by app). Cleared on close.
    bool      raise_pressed = false;
    /// The roster row the last land Raise pressed (-1 = none), and whether the seam
    /// REFUSED it (app writes it). A refusal is not printed in the ledger (Ben,
    /// 2026-10-30): it is the pressed row's Raise tooltip; only a result line shows.
    int       raise_row     = -1;
    bool      raise_refused = false;
    /// The ledger's open state last frame: the open -> closed edge closes the unit
    /// designer (military.md § Toggle / close semantics; Ben, 2026-10-30).
    bool      was_open      = false;

    /// BL-1437: Recruit hides obsolete unit types unless this is on (a view filter,
    /// per session). The Design tab's per-type toggle queues one change here, which
    /// app::render executes through `set_unit_obsolete` — never a second write path.
    bool      show_obsolete          = false;
    int       pending_obsolete_row   = -1;    ///< -1 = nothing pending; else a roster row.
    bool      pending_obsolete_value = false; ///< The state that row should take.

    // Published each frame the ledger draws; x < 0 = absent.
    float     tab_x[2] = {-1.0f, -1.0f}, tab_y[2] = {-1.0f, -1.0f};
    float     no_base_x = -1.0f, no_base_y = -1.0f; ///< "Find a site" press, Recruit's empty state.
    struct drawn_base  { entity_id id = null_entity; float x = -1.0f, y = -1.0f; int units = 0; };
    struct drawn_raise
    {
        std::uint16_t row = 0;       ///< unit_roster_table() index.
        float         x = -1.0f, y = -1.0f;
        bool          fieldable = false; ///< In available_rows for the player.
        bool          enabled   = false; ///< The Raise press is live.
        float         price     = 0.0f;
        std::string   reason;            ///< Why the row is dimmed or Raise is off; empty when live.
        float         name_x = -1.0f, name_y = -1.0f; ///< The name's centre: its hover is the row's card.
    };
    std::vector<drawn_base>  bases;
    std::vector<drawn_raise> raises; ///< One per roster row, drawn order.
    int       queue_rows = 0;        ///< Muster orders drawn.
    /// Design tab: each land class row's press (opens the designer), drawn order.
    struct drawn_class { int cls = 0; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_class> class_rows;

    // ── BL-1450: grouped by theatre (military.md § Grouped by theatre) ──────────
    /// BL-1472 (theatre tabs, Ben 2026-11-02): the theatre each tab shows, per tab
    /// ([0] Recruit, [1] Design): 0 Land, 1 Air, 2 Sea. A theatre tab is a SELECTOR,
    /// not a toggle: re-pressing the active one does nothing.
    int       theatre[2] = {0, 0};
    /// The chosen AIRBASE (Recruit's Air picker), as `base` is the military base's.
    entity_id air_base = null_entity;
    /// An air Raise press queued for app::render, which sends `hire_wing` at the
    /// chosen airbase's tile. `null_entity` = nothing pending.
    entity_id     pending_wing_tile = null_entity;
    std::uint16_t pending_wing_row  = 0;
    std::string   air_message;          ///< The hire seam's answer to the last air Raise (app writes it).
    int           air_raise_row     = -1;    ///< The air row the last air Raise pressed (-1 = none).
    bool          air_raise_refused = false; ///< The seam refused it: its answer is that row's tooltip.

    // Published each frame (x < 0 = absent).
    /// BL-1472: the theatre tabs drawn under Recruit / Design - each one's press, whether
    /// it is the active one, and the count it carries.
    struct drawn_theatre_tab { int tab = 0, theatre = 0; float x = -1.0f, y = -1.0f; bool active = false; int count = 0; };
    std::vector<drawn_theatre_tab> theatre_tabs;
    std::vector<drawn_base>   air_bases;   ///< The Air picker's rows (`units` = wings based there).
    struct drawn_air_raise
    {
        std::uint16_t row = 0;              ///< air_roster_table() index.
        float         x = -1.0f, y = -1.0f;
        bool          fieldable = false, enabled = false;
        float         price = 0.0f;
        std::string   reason;
        float         name_x = -1.0f, name_y = -1.0f; ///< The name's centre: its hover is the row's card.
    };
    std::vector<drawn_air_raise> air_raises;
    struct drawn_wing { entity_id id = null_entity; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_wing> wing_rows;     ///< Recruit's "Your wings" rows: each press selects the wing.
    std::vector<drawn_class> air_class_rows; ///< Design's Air rows (cls = air_class): each opens the designer.

    // The recruit pools moved to the header (BL-1472; HEADER.md § Contents, Recruits):
    // Recruit carries no pool strip, and `ui::header_recruits_drawn()` records them.

    // ── BL-1534: the Sea tab (military.md § Grouped by theatre) ──
    /// The chosen PORT (the Sea picker), a target selector as `base` is.
    entity_id sea_base = null_entity;
    /// A sea Raise press queued for app::render, which sends `hire_ship`.
    entity_id     pending_ship_tile = null_entity;
    std::uint16_t pending_ship_row  = 0;
    std::string   sea_message;              ///< The hire seam's answer (app writes it).
    int           sea_raise_row     = -1;
    bool          sea_raise_refused = false;
    std::vector<drawn_air_raise> sea_raises; ///< The Sea roster's rows.
    struct drawn_ship_row { entity_id id = null_entity; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_ship_row> ship_rows;   ///< Recruit's "Your ships": each press selects it.
    std::vector<drawn_class> sea_class_rows; ///< Design's Sea rows (cls = ship_class).
    std::vector<drawn_base> ports; ///< The Sea picker's rows (`units` unused, 0).

    // ── BL-1800: the Space tab (military.md § Grouped by theatre) ──
    /// The last space Raise press: its site and hull (-1 = none). The press queues a
    /// `raise_unit` on `space.pending`; app writes the answer to `space.message`.
    entity_id space_raise_site = null_entity;
    int       space_raise_hull = -1;
    /// BL-1829 (space recruit table): the raising site the player picked - a Launchpad
    /// building or a station with a Shipyard; the rows raise there. Null = the first.
    entity_id space_site = null_entity;
    /// BL-1829: the site picker's rows as drawn - each press picks that site.
    struct drawn_space_site
    {
        entity_id id = null_entity;
        bool      at_station = false;
        float     x = -1.0f, y = -1.0f;
    };
    std::vector<drawn_space_site> space_site_rows;
    /// Published each frame the Space tab draws: one row per hull at the CHOSEN site
    /// (BL-1829) - the site is a Launchpad building (`at_station` false) or a station
    /// (true); `x`/`y` the Raise press, `name_x`/`name_y` the row's name.
    struct drawn_space_raise
    {
        entity_id   site = null_entity;
        bool        at_station = false;
        int         hull = 0;
        float       x = -1.0f, y = -1.0f, name_x = -1.0f, name_y = -1.0f;
        bool        enabled = false;
        float       price = 0.0f;       ///< Credits for the kit and a full tank; 0 when unpriced.
        float       boost = 0.0f;       ///< A pad: the climb's boost; 0 at a station.
        int         build_days = 0;     ///< BL-1828: the days it is under construction.
        std::string reason;             ///< Why Raise is off; empty when live.
        bool        obsolete = false;   ///< BL-1819: the hull's design is marked obsolete (shown on request).
    };
    std::vector<drawn_space_raise> space_raises;
    /// BL-1828/BL-1829: the player's hulls under construction as drawn ("Under
    /// construction", where land shows its mustering units), ascending unit id.
    struct drawn_space_building
    {
        entity_id unit = null_entity;
        int       hull = 0;
        entity_id site = null_entity;
        int       days_left = 0, days_total = 0;
        bool      waiting = false; ///< Built, held by a blockade of its body.
        float     x = -1.0f, y = -1.0f;
    };
    std::vector<drawn_space_building> space_building;
    /// BL-1819: Recruit Space's "Show obsolete (n)" - shown, how many hulls it hides, where.
    bool  show_obsolete_space = false;
    int   space_obsolete_hidden = 0;
    float space_show_obsolete_x = -1.0f, space_show_obsolete_y = -1.0f;
    int space_sites = 0; ///< Candidates listed (pads plus stations with a Shipyard).
};

/// The Diplomacy ledger's view state (rail slot 8; docs/ui/ledgers/diplomacy.md):
/// the tab, the expanded row, the declaration flow, the peace composer, the queued
/// presses app::render sends through `player_command`, two UI-side ring buffers,
/// and where its controls landed this frame so a verify script presses the REAL
/// control. VIEW state, never serialised.
/// The war notice (Ben, 2026-11-09; LAYOUT.md § War notice). UI only, never saved: `seen`
/// is every war on the map as of the last frame, `open` the player's undismissed notices.
/// `armed` false seeds `seen` from the map without a notice (a new world, a load).
struct war_notice_state
{
    std::set<std::pair<entity_id, entity_id>>    seen;
    std::vector<std::pair<entity_id, entity_id>> open;
    bool armed = false;
    /// BL-1562 (LAYOUT.md § War notice): every nation already ended as of the last
    /// frame, and the undismissed notices of nations whose last war the player fought.
    std::set<entity_id>    ended_seen;
    std::vector<entity_id> ended_open;
    /// The campaign-lost notice's "Return to menu" press, read and cleared by app::render.
    bool request_menu = false;
};

/// The pinned-items watch list (LAYOUT.md § Pinned items — right column, middle;
/// BL-216's pinned slice, BL-1603's front pins). `pins` is the player's own list,
/// in the order pinned; it travels in the save's ui slice (save_game.hpp, LAYOUT
/// 28). Front pins are NOT stored: they are derived from the war state each frame.
/// `drawn` is what the panel and the pin toggle drew last frame, for verify.
struct pinned_items_state
{
    std::vector<entity_id> pins;

    struct card
    {
        bool      front  = false;        ///< A front pin (war-placed) rather than a player pin.
        entity_id id     = null_entity;  ///< The pinned entity; the front's body for a front pin.
        entity_id enemy  = null_entity;  ///< Front pins: the nation across the front.
        float     x = 0.0f, y = 0.0f;    ///< Centre of the card as drawn.
        float     w = 0.0f, h = 0.0f;
    };
    struct drawn_state
    {
        bool              panel    = false;  ///< The panel drew this frame.
        float             x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        std::vector<card> cards;             ///< Front pins first, then the player's, as drawn.
        float             toggle_x = -1.0f, toggle_y = -1.0f; ///< Pin toggle centre; -1 = not drawn.
        bool              toggle_on = false; ///< The toggle's subject is pinned.
        entity_id         toggle_subject = null_entity;
    } drawn;
    /// Where a band layout with NO header row wants the pin toggle this frame: the
    /// right end (screen x) and top (screen y) of the row it should end. The tile
    /// element sets it to its tile column's heading (selection_panel.cpp); the toggle
    /// reads and clears it. -1 = the default, the header row's end.
    float header_anchor_x = -1.0f, header_anchor_y = -1.0f;
};

/// The Space ledger's view state (rail slot 9; docs/ui/ledgers/space.md), plus
/// where its controls landed this frame so a verify script presses the REAL
/// control. VIEW state, not serialised. Every press queues a `space_command` on
/// `pending`, which app::render sends through `apply_space_command` — the one
/// near-space seam an agent's command takes too.
/// BL-1609 (SELECTION.md § The space-unit element): what the space-unit card has
/// armed for the selected unit, and the Military ledger's Space designer draft.
/// Re-set when the selection moves to another unit. Every list below is published
/// each frame the surface draws, for the verify API.
struct space_fleet_ui_state
{
    entity_id unit = null_entity;   ///< The unit the armed state belongs to.
    bool      move_armed    = false; ///< Move is lit: the destination list shows (a toggle).
    // BL-1794 (SELECTION.md § The space-unit element): the fleet card. An order applies
    // to the ticked ships, or to the whole fleet when none is ticked.
    entity_id fleet_lead = null_entity; ///< The fleet the ticks belong to (its lowest id).
    entity_id ship_card  = null_entity; ///< A ship's own card, opened from its fleet row; null = the fleet card.
    std::vector<entity_id> ticks;       ///< The ticked ships, in press order.
    bool      dest_set      = false; ///< A destination row is chosen (a toggle).
    entity_id dest_body     = null_entity;
    int       dest_kind     = 1;
    bool      bombard_armed = false; ///< Bombard is lit: the target list shows (a toggle).
    // BL-1610 (NATIONS.md § Off-world bases): a Lander's two base orders.
    bool      embark_armed  = false; ///< Embark colonists is lit: the count and its confirm show (a toggle).
    int       embark_count  = 1;     ///< Thousands to board, held to the free berths.
    bool      found_armed   = false; ///< Found base is lit: the site list shows (a toggle).
    entity_id found_tile    = null_entity; ///< The site row chosen (a toggle), null none.
    // BL-1813 (SPACE_RIGHT_CLICK_MOVE): a right-click on a space canvas. The last
    // refusal, shown as a tooltip near where it was pressed, and the moves issued.
    std::string rc_refusal;
    float     rc_x = -1.0f, rc_y = -1.0f;
    int       rc_moves = 0;

    // ── Published each frame; empty when the surface did not draw. ──
    struct press { std::string name; float x = -1.0f, y = -1.0f; bool enabled = false; std::string reason; };
    std::vector<press> presses;        ///< move, dock / undock, refuel, bombard, confirm_move.
    std::vector<press> target_rows;    ///< Bombard's targets.
    /// BL-1610: an armed Found base's site rows — one per province of the body with
    /// ground the founding could take; `name` the row's label, `enabled` the chosen
    /// row; `col`/`row` the site tile, `prospected` whether its deposits are read.
    struct site_row
    {
        std::string name;
        float x = -1.0f, y = -1.0f;
        int   col = -1, row = -1;
        bool  chosen = false, prospected = false;
    };
    std::vector<site_row> site_rows;
    /// BL-1797 (moon base siting): what the Planetary canvas drew for an armed Found
    /// base on the Lander's body - the candidate provinces (-1 when it drew none:
    /// not armed, or another body) and the hexes it washed. Counts only.
    int candidate_provinces_drawn = -1;
    int candidate_tiles_drawn     = 0;
    /// BL-1610: what the base orders drew — colonists aboard this unit and its free
    /// berths; colonists and base kit aboard the nation's Landers landed at this body,
    /// against what a founding needs. -1 when the card did not draw the line.
    int   colonists_aboard = -1, free_berths = -1;
    int   colonists_here = -1, colonists_need = -1;
    float kit_here = -1.0f, kit_need = -1.0f;
    struct dest_row
    {
        std::string node;
        float x = -1.0f, y = -1.0f;
        float dv = 0.0f, budget = 0.0f;
        bool  affordable = false, chosen = false;
    };
    std::vector<dest_row> dest_rows;
    /// BL-1794: the fleet card's ship rows as drawn - the unit, its name's centre (the
    /// door to its card), its tick box's centre, whether ticked. Empty on a ship's card.
    struct ship_row
    {
        entity_id unit = null_entity;
        float x = -1.0f, y = -1.0f, tick_x = -1.0f, tick_y = -1.0f;
        bool  ticked = false;
    };
    std::vector<ship_row> ship_rows;
    bool fleet_view = false; ///< The fleet card drew (not a ship's own card).
    int  subjects   = 0;     ///< Ships the orders apply to this frame.
    float preview_dv = -1.0f, preview_budget = -1.0f;
    bool  preview_ok = false;
    std::vector<press> hull_rows;      ///< The Design tab's Space rows; `enabled` = a live design stands.
    std::vector<press> design_presses; ///< BL-1799: the space design canvas's Save and Revert presses.
    /// BL-1819: the Design Space tab's Obsolete designs checkboxes, one per hull with a
    /// saved design (`name` = the hull, `reason` = the design's title, `enabled` = obsolete).
    std::vector<press> obsolete_rows;
};

/// BL-1799 (military.md § The space design canvas): the space design canvas, a
/// full-canvas takeover (`detail_surface::space_designer`, key = space_hull). A pick
/// DRAFTS - one draft per hull, kept while the session lasts - and Save sends
/// `set_unit_design` through `space.pending`. VIEW state, never serialised.
struct space_designer_state
{
    std::array<std::array<uint8_t, 6>, 5> draft{}; ///< Per hull: an item id per slot kind, 0xFF none.
    std::array<bool, 5> drafted{};                 ///< Per hull: a draft stands (else the live design shows).
    int slot_open = -1;                            ///< The slot whose module list shows (a toggle), -1 none.
    int hover_item = -1;                           ///< The module row hovered last frame: the stats preview it.
    bool save_pressed = false;                     ///< Save was pressed: the seam's answer (`space.message`) shows.
    /// BL-1819 (space designer tidy): per hull, the name field's text, and whether the
    /// player edited it (else it shows the saved name each frame). 32 bytes and a NUL.
    std::array<std::array<char, 33>, 5> name_buf{};
    std::array<bool, 5> name_drafted{};

    // ── Published each frame the canvas draws; empty / -1 when it did not. ──
    struct press { std::string name; float x = -1.0f, y = -1.0f; bool enabled = false, active = false; std::string reason; int id = -1; };
    int   drawn_hull = -1;
    std::vector<press> hull_tabs;   ///< BL-1819: retired (the canvas draws no hull picker); always empty.
    std::vector<press> slot_boxes;  ///< The slots drawn on the hull (`id` = space_unit_slot, `name` = fitted module).
    std::vector<press> module_rows; ///< The open slot's modules (`id` = catalogue id, `enabled` = researched, `active` = fitted).
    float back_x = -1.0f, back_y = -1.0f; ///< The return control.
    bool  valid = false;            ///< The drafted design fills every slot.
    int   changed = 0;              ///< Slots that differ from the live design.
    float dv_empty = 0.0f, dv_laden = 0.0f, dry_mass = 0.0f, wet_mass = 0.0f, upkeep = 0.0f; ///< As drawn.
    /// BL-1819: the name field as drawn - its text, the saved name, whether they
    /// differ (a change Save commits), and where the field sits.
    std::string name_shown, name_saved;
    bool  name_changed = false;
    float name_x = -1.0f, name_y = -1.0f;
};

struct space_ledger_state
{
    /// 0 = Launch (default), 1 = Assets, 2 = Stations, 3 = Crew, 4 = Prospecting (BL-1798).
    int view = 0;

    // ── Launch ───────────────────────────────────────────────────────────────
    /// The class picker: 0 satellite, 1 station core, 2 crewed mission, 3 rover.
    /// A SELECTOR (exempt from the toggle rule): it switches the launch's subject.
    int       launch_class = 0;
    /// The satellite's role (a space_satellite_role, 1..4). A selector too.
    int       launch_role  = 1;
    /// The destination node; `launch_node_set` false = none chosen.
    entity_id launch_body = null_entity;
    int       launch_kind = 1;
    bool      launch_node_set = false;
    /// BL-1807 (pad selector): the body whose pad the launch rises from; null = the
    /// home body's pad. A SELECTOR (it switches the launch's origin, exempt from the
    /// toggle rule); it falls back to home when that body holds no working pad.
    entity_id launch_pad_body = null_entity;

    // ── Assets ───────────────────────────────────────────────────────────────
    /// The satellite row expanded in place (its Retask presses); null = none.
    entity_id expanded = null_entity;

    // ── The station element (SELECTION.md § The station element) ───────────
    // A station is managed from the Selection element; the Stations view is its
    // inventory. The element keeps its pick here, beside the ledger's queue.
    /// The station the element last drew; a different one drops the pick.
    entity_id station = null_entity;
    /// The pressed slot (-1 none). Pressing it again un-picks it (a toggle).
    int       slot = -1;
    /// A Move press armed on `slot`: the next empty-slot press refits there.
    bool      moving = false;
    /// The template name being typed for Save.
    char      template_name[65] = "";

    /// Presses queued this frame, sent by app::render through apply_space_command.
    std::vector<space_command> pending;
    /// The seam's answer to the last press (app writes it).
    std::string message;
    /// BL-1812 (refuel fleet message): ships a Refuel press skipped this frame for a
    /// tank already full, so app's one fleet line can count them. Consumed with `pending`.
    int         refuel_full = 0;

    // ── Published each frame the ledger draws; x < 0 = absent. ───────────────
    /// Tabs by VIEW index: 0 Launch, 1 Assets, 2 Stations, 3 Crew, 4 Prospecting
    /// (BL-1798; drawn between Stations and Crew, numbered last so no older index moves).
    static constexpr int k_tab_count = 5;
    float tab_x[k_tab_count] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    float tab_y[k_tab_count] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    /// BL-1798 (prospecting rework): the Prospecting view's rows, one per body the
    /// player has mapped ground on - provinces prospected of the body's total,
    /// regions mapped, the goods its prospected provinces hold, and the candidate
    /// sites a base could take there. A row press opens that body's surface.
    struct drawn_prospect
    {
        entity_id   body = null_entity;
        std::string body_name;
        int   prospected = 0, provinces = 0, mapped = 0, regions = 0, sites = 0;
        std::string goods;
        /// BL-1815 (prospecting tab actions): who prospects there and how to start - the
        /// active rovers and landed Landers on its surface, their combined provinces every
        /// three months, the line naming them (or "Nothing prospects here."), what to send
        /// when none does, and the mapping wait when mapped ground is all prospected.
        int   rovers = 0, landers = 0, rate = 0;
        std::string state_text, action_text, wait_text;
        /// BL-1836 (prospecting body map): the row is the body the combo has chosen -
        /// the one whose map and lines the view draws. `x`/`y` is that body's combo
        /// item while the combo is open (-1 when it is shut).
        bool  chosen = false;
        float x = -1.0f, y = -1.0f;
    };
    /// One entry per body the combo offers (the bodies the nation has mapped ground on),
    /// ascending body id; only the chosen one draws its map and lines.
    std::vector<drawn_prospect> prospect_rows;
    /// BL-1836 (prospecting body map): the body the Prospecting view shows. A SELECTOR
    /// (exempt from the toggle rule): it switches the view's target. null, or a body
    /// the combo no longer offers, falls back to the first body offered.
    entity_id prospect_body = null_entity;
    /// Published each frame the view draws: the combo's press (x < 0 = absent), and the
    /// map as drawn - whether it drew, and the chosen body's prospected and total
    /// provinces it drew. Counts only; no province or tile position.
    float prospect_combo_x = -1.0f, prospect_combo_y = -1.0f;
    bool  prospect_map_drawn = false;
    int   prospect_map_prospected = 0, prospect_map_provinces = 0;
    struct drawn_press { float x = -1.0f, y = -1.0f; bool enabled = false; std::string reason; int id = 0; };
    std::vector<drawn_press> class_presses;  ///< id = class index.
    std::vector<drawn_press> role_presses;   ///< id = role.
    struct drawn_node
    {
        entity_id body = null_entity;
        int   kind = 0;
        float x = -1.0f, y = -1.0f;
        int   free = 0, capacity = 0;
        bool  chosen = false;
    };
    std::vector<drawn_node> node_rows;
    /// BL-1807: the pad selector's rows, one per body holding a working pad of the
    /// nation's (home first, then ascending body id). Drawn only when there are two
    /// or more; `pad_body` is the origin the Launch view quotes from either way.
    struct drawn_pad
    {
        entity_id   body = null_entity;
        std::string body_name;
        float held = 0.0f, cap = 0.0f;
        bool  chosen = false;
        float x = -1.0f, y = -1.0f;
    };
    std::vector<drawn_pad> pad_rows;
    entity_id pad_body = null_entity;
    drawn_press launch_press;               ///< The Launch press; reason = the quote's refusal.
    float       launch_cost = 0.0f;         ///< The quote's whole cost (credits).
    struct drawn_asset
    {
        entity_id id = null_entity;
        int   cls = 0, role = 0, state = 0;
        bool  covered = false;
        float x = -1.0f, y = -1.0f;
    };
    std::vector<drawn_asset> asset_rows;
    std::vector<drawn_press> retask_presses; ///< id = role (the expanded satellite's).
    std::vector<drawn_press> station_rows;   ///< id = station id; a press selects it.
    /// The station element as the Selection band drew it this frame: the station or
    /// satellite it shows (null = not drawn), whether it is a rival's incognito frame
    /// (BL-1793), and each column's visible screen span (left, centre, right).
    entity_id element   = null_entity;
    bool      incognito = false;
    float     col_top[3]    = {-1.0f, -1.0f, -1.0f};
    float     col_bottom[3] = {-1.0f, -1.0f, -1.0f};
    struct drawn_slot
    {
        int   idx = 0;
        int   kind = -1;          ///< A station_module_kind, -1 empty or unread (incognito).
        bool  core = false, edge = false;
        bool  held = false;       ///< A module (not the core) holds the slot.
        std::string state;        ///< "", "working", "stopped", "idle_edge", "refitting", "not_ready".
        float x = -1.0f, y = -1.0f;
    };
    std::vector<drawn_slot>  slots;          ///< The designer grid, slot order.
    int grid_w = 0, grid_h = 0;
    std::vector<drawn_press> module_presses; ///< id = module kind (an empty slot's module list).
    drawn_press remove_press, move_press, save_press, upgrade_press;
    std::vector<drawn_press> template_presses; ///< Apply presses; reason = the template's name.
    struct drawn_budget
    {
        bool  drawn = false;
        float power_supply = 0.0f, power_draw = 0.0f;
        int   crew_room = 0, life_support = 0, crew_aboard = 0, crew_needed = 0;
        int   working = 0, stopped = 0, idle_edge = 0;
    };
    drawn_budget budget;
    struct drawn_crew
    {
        bool drawn = false;
        int  pool = 0, cap = 0, centres = 0, running = 0, rate = 0, needed = 0, aboard = 0;
    };
    drawn_crew crew;
    /// The ledger window's visible screen span this frame, so a script can tell a
    /// press scrolled out of the column from one on screen. < 0 = not drawn.
    float view_top = -1.0f, view_bottom = -1.0f;
};

struct diplomacy_ledger_state
{
    /// 0 = Nations (default), 1 = Wars.
    int       view = 0;
    /// The nation the Nations view has chosen in its selector (BL-1511; diplomacy.md § 1).
    /// Null only until the view first draws, which then takes the selector's first nation.
    entity_id expanded = null_entity;
    /// Whether the Nations view was open last frame: the edge that arms and disarms the
    /// Nations lens (diplomacy.md § 3), on every route that opens or closes it.
    bool      nations_view_was_open = false;
    /// The selector as drawn, for verify: its centre, and each item of its open list.
    float     combo_x = -1.0f, combo_y = -1.0f;
    struct combo_item { entity_id nation = null_entity; float x = 0.0f, y = 0.0f; };
    std::vector<combo_item> combo_items;
    /// One-shot scroll requests: bring a just-expanded row's head, or a just-opened
    /// declaration's head, to the top of the column so its content is not below
    /// the fold. Consumed when drawn.
    bool      scroll_to_row  = false;
    bool      scroll_to_decl = false;

    // ── THE DECLARATION (diplomacy.md § The declaration) ─────────────────────
    /// Non-null while the declaration is open against this nation. The canvas
    /// marks `goal_candidates` and toggles `goals` on a left-click while it is.
    entity_id declare_target = null_entity;
    /// True when the flow names goals for the player's ANSWER to a war declared on
    /// it (the same picker over the declarer's provinces; Answer is free).
    bool      declare_answer = false;
    /// The target's provinces, ascending (every one a possible goal, its capital
    /// included). Refreshed when the territory moves.
    std::vector<uint32_t> goal_candidates;
    std::uint64_t         candidates_generation = ~std::uint64_t{0};
    /// The chosen goals, in pick order, at most `k_war_goals_max`.
    std::vector<uint32_t> goals;
    /// A right-click declare-and-attack opened this flow: the units and tile whose
    /// attack Declare files after the declaration (app's unit-order block).
    std::vector<entity_id> attack_units;
    entity_id              attack_tile = null_entity;

    // ── THE PEACE COMPOSER (Wars tab) ────────────────────────────────────────
    /// The nation the composer is open against (a war the player is party to), or null.
    entity_id             peace_with = null_entity;
    /// Provinces the composer would have ceded: to the player (`peace_gain`) or
    /// by the player (`peace_give`), ascending. One side at a time.
    std::vector<uint32_t> peace_gain;
    std::vector<uint32_t> peace_give;

    // ── JOINED WARS (BL-1706; RELATIONS.md § Joining a war) ──────────────────
    /// Wars (keyed (declarer, defender)) the player is NOT in whose rows are expanded
    /// in the Wars tab (diplomacy.md § Wars — the rows: one line, a press expands it).
    std::set<std::pair<entity_id, entity_id>> wars_open;
    /// The Ask to join composer: the war it is open on (null pair = closed), the side
    /// chosen (-1 none, 0 the declarer's, 1 the defender's), the goals ticked (ascending).
    std::pair<entity_id, entity_id> join_key{null_entity, null_entity};
    int                             join_side = -1;
    std::vector<uint32_t>           join_goals;
    /// The Capitulate confirm: the war it is open on (null pair = closed).
    std::pair<entity_id, entity_id> capitulate_key{null_entity, null_entity};
    /// The separate-peace composer (the player a joiner): the war it is open on (null
    /// pair = closed), and the provinces it would cede to the player (`separate_gain`)
    /// or by it (`separate_give`), ascending. One side at a time.
    std::pair<entity_id, entity_id> separate_key{null_entity, null_entity};
    std::vector<uint32_t> separate_gain;
    std::vector<uint32_t> separate_give;

    /// Presses queued for app::render, which sends each through `player_command`
    /// (declare_war, answer_war, the peace verbs, offer/accept friendship,
    /// return_to_neutral) and words the result in `message`.
    std::vector<corp_command> pending;
    std::string               message;

    // ── UI-SIDE HISTORY (not saved; the world keeps none) ─────────────────────
    /// The econ tick last sampled; -1 = never.
    int       sampled_tick = -1;
    /// Sentiment per directed (observer, subject) pair, one sample per econ tick,
    /// oldest first, at most 5 (now and four ticks back) — the trend arrows.
    std::map<std::pair<entity_id, entity_id>, std::vector<sentiment_value>> trend;
    /// Convoys seen in flight at the last sample: id -> (shipper nation, receiving
    /// nation, value at the destination's price). One that is gone at the next
    /// sample has landed (or was cut), and is counted into `landed`.
    /// `dest` and `due` let a vanished convoy be told from a cut one: only a convoy
    /// that was due to arrive by the next sample (progress + speed >= 1) and whose
    /// destination market still stands on `to`'s ground counts as landed.
    struct convoy_seen
    {
        entity_id from = null_entity, to = null_entity, dest = null_entity;
        float     value = 0.0f;
        bool      due   = false;
    };
    std::map<std::uint32_t, convoy_seen> convoys_seen;
    /// Cargo value landed per directed (shipper, receiver) nation pair, one map per
    /// econ tick, oldest first, at most 4 — the trade-exposure window.
    std::vector<std::map<std::pair<entity_id, entity_id>, float>> landed;

    /// Derived caches keyed on the world's territory generation (never saved).
    std::uint64_t                   owners_generation = ~std::uint64_t{0};
    /// Also keyed on `world::catchment_generation` (process-wide, never repeated
    /// across worlds): `territory_generation` restarts at 0 on every load.
    std::uint64_t                   owners_catchment  = ~std::uint64_t{0};
    std::map<uint32_t, entity_id>   province_owners;  ///< province -> political owner.
    std::map<entity_id, int>        provinces_owned;  ///< nation -> provinces it owns.
    /// BL-1509: the Nation overview's Standing rows as drawn, for verify.
    struct standing_row
    {
        const char* label = "";
        double      value = 0.0, leader = 0.0;
        int         rank = 0, of = 0;
    };
    std::vector<standing_row> standing;
    /// GDP per nation per year, recomputed once per econ tick.
    int                             gdp_tick = -1;
    std::map<entity_id, double>     gdp_year;

    // ── Published each frame the ledger draws (x < 0 = absent) ───────────────
    float tab_x[2] = {-1.0f, -1.0f}, tab_y[2] = {-1.0f, -1.0f};
    struct drawn_row
    {
        entity_id nation = null_entity;
        float x = -1.0f, y = -1.0f;   ///< Retired with the row's expander (BL-1511): always absent.
        bool  expanded = false;
        bool  hostile_out = false, hostile_in = false, friends = false, at_war = false, truce = false;
        float access = 0.0f, trust = 0.0f, alarm = 0.0f; ///< Their sentiment toward the player.
        /// BL-1470: the centre of the Access bar toward the player, and the cause
        /// line its hover shows (largest contributor; the seeded war). Empty = none.
        float access_bar_x = -1.0f, access_bar_y = -1.0f;
        std::string access_cause;
    };
    std::vector<drawn_row> rows;
    /// One press drawn this frame: its kind ("declare_open", "declare", "cancel",
    /// "offer_friendship", "withdraw", "accept_friendship", "embargo", "answer_open",
    /// "answer", "peace_open", "offer_white", "offer_cession", "impose_white",
    /// "impose_cession", "accept_peace", "refuse_peace"), the nation it acts on,
    /// whether it is live, and why not.
    struct drawn_press
    {
        std::string kind;
        entity_id   nation = null_entity;
        float       x = -1.0f, y = -1.0f;
        bool        enabled = false;
        std::string reason;
    };
    std::vector<drawn_press> presses;
    /// The declaration as drawn: goals chosen, candidates marked, the summed price.
    int   decl_goals = 0, decl_candidates = 0;
    bool  decl_valid = false, decl_justified = false;
    float decl_trust = 0.0f, decl_alarm = 0.0f;
    int   decl_observers = 0;
    /// BL-1705: the declaration's "whose opinion turns" rows as drawn — band shifts,
    /// and the May join them / May join you lists.
    int   decl_band_rows = 0, decl_join_them = 0, decl_join_you = 0;
    int   war_rows = 0, truce_rows = 0;  ///< Wars tab rows drawn.
    int   goal_rows = 0;                 ///< BL-1709: goal rows drawn in the Wars tab.
};

/// BL-1450: the wing card (SELECTION.md; military.md § Grouped by theatre) and the
/// canvas's right-click assignment. VIEW state plus the one queued order.
struct wing_ui_state
{
    /// The mission a wing with NO provinces is set to fly next: `assign_air_mission`
    /// refuses a mission with no province, so the card holds the choice until the
    /// first right-click names one. Keyed by wing; dropped once the wing flies it.
    std::map<entity_id, std::uint8_t> intent;

    /// An assignment queued for app::render (`assign_air_mission`).
    entity_id             pending_wing = null_entity;
    std::uint8_t          pending_mission = 0;
    std::vector<uint32_t> pending_provinces;
    std::string           last_message;  ///< The seam's answer (app writes it).

    // Published each frame the card draws.
    struct drawn_mission { int mission = 0; float x = -1.0f, y = -1.0f; bool enabled = false, active = false; std::string reason; };
    std::vector<drawn_mission> missions;
    struct drawn_province { uint32_t province = 0; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_province> removes;  ///< Each assigned province's remove press.
    entity_id drawn_wing = null_entity;   ///< The wing the card drew this frame.

    // Published by the Planetary canvas: what a right-click on the hovered province would do.
    int         hover_kind = 0;          ///< 0 nothing, 1 assign, 2 refused.
    uint32_t    hover_province = 0;
    std::string hover_text;
    int         markers_drawn = 0;       ///< Wing markers drawn this frame.
    struct drawn_marker { entity_id wing = null_entity; float x = -1.0f, y = -1.0f; int count = 0; };
    std::vector<drawn_marker> markers;   ///< Ground-space centres (the press point).
};

/// BL-1534: the ship card and the canvas's right-click order (ship_card.hpp). VIEW state plus
/// the queued orders.
/// BL-1431 (MILITARY.md § Missiles): the missile section a launcher's or an air defence
/// unit's card draws (missile_panel.hpp).
struct missile_ui_state
{
    /// Orders queued for app::render, sent through the seam in order.
    std::vector<corp_command> pending;
    std::string               last_message; ///< The seam's answer (app writes it).
    /// The target index picked per (launcher, kind).
    std::map<std::pair<entity_id, int>, int> target_pick;
    /// The target list per (launcher, kind), recomputed when the day moves, every
    /// `k_missile_target_refresh_frames` frames, or once the section's orders are sent
    /// (app clears it): `missile_targets` walks every unit and building, so not per frame.
    struct target_cache
    {
        int day   = -1;
        int frame = -1;
        std::vector<std::pair<uint32_t, entity_id>> targets; ///< (province, building or null)
    };
    std::map<std::pair<entity_id, int>, target_cache> targets;
};
inline constexpr int k_missile_target_refresh_frames = 30;

struct ship_ui_state
{
    /// The mission a warship with no zone is set to work next, as a wing's.
    std::map<entity_id, std::uint8_t> intent;
    /// Orders queued for app::render, sent through the seam in order.
    std::vector<corp_command> pending;
    std::string               last_message; ///< The seam's answer (app writes it).

    entity_id                 message_ship = null_entity; ///< The ship `last_message` is about.

    // Published each frame the card draws.
    struct drawn_mission { int mission = 0; float x = -1.0f, y = -1.0f; bool enabled = false, active = false; std::string reason; };
    std::vector<drawn_mission> missions;
    struct drawn_province { uint32_t province = 0; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_province> removes;
    struct drawn_board { entity_id unit = null_entity; float x = -1.0f, y = -1.0f; };
    std::vector<drawn_board> boards;   ///< Each unit ready to board: its Board press.
    int         aboard_rows = 0;
    float       refit_x = -1.0f, refit_y = -1.0f;
    bool        refit_enabled = false;
    std::string refit_reason;
    float       recall_x = -1.0f, recall_y = -1.0f;
    entity_id   drawn_ship = null_entity;

    // Published by the Planetary canvas.
    int         hover_kind = 0;        ///< 0 nothing, 1 an order, 2 refused.
    std::string hover_text;
    struct drawn_marker { entity_id ship = null_entity; float x = -1.0f, y = -1.0f; int count = 0; bool mine = false; };
    std::vector<drawn_marker> markers; ///< Ground-space centres (the press point).
    int closed_marks = 0;              ///< Closed-port marks drawn this frame.
    int loss_marks   = 0;              ///< Interception marks drawn this frame.
};

/// BL-1534 (LOGISTICS.md § 7): a cargo the player lost or took, kept a few ticks: the Convoys
/// ledger states its cause and the canvas marks its tile. VIEW state, fed from the economy
/// report; a load drops it, as a report is not saved.
struct convoy_loss
{
    std::string line;       ///< The Field channel's own sentence.
    entity_id   tile = null_entity;
    int         tick = 0;   ///< Econ tick it happened on.
    bool        lost = false; ///< The player's cargo, rather than the player's taking.
};

/// The unit designer (docs/ui/ledgers/military.md § The designer): the full-canvas
/// takeover `detail_surface::unit_designer`, keyed by land class. Which class is
/// open lives in `ui_state::expanded`; this holds the rest of its view state, the
/// draft and its queued Save, and where its controls landed so a verify script presses the
/// REAL control. VIEW state, not serialised.
struct unit_designer_state
{
    int  slot_open = -1;    ///< The slot whose item list is open; -1 = none.
    int  open_cls  = -1;    ///< The class the state above belongs to (a class change resets it).
    detail_surface open_surface = detail_surface::none; ///< BL-1450: the surface `open_cls` belongs to.

    /// THE DRAFT (military.md § The designer, "A pick drafts; Save commits"; Ben,
    /// 2026-10-28, NR-1096). A pick changes only this: one kit catalogue id per slot
    /// for class `draft_cls`, 0xFFFF where the slot keeps the live design's item.
    /// The boxes and summary show the draft; Save sends it; Revert drops it.
    /// Read the drafted design through `unit_designer_draft_design`.
    int                          draft_cls = -1;
    /// BL-1450: which designer the draft belongs to — `unit_designer` (a land class)
    /// or `air_designer` (an air class). One draft at a time, across both.
    detail_surface               draft_surface = detail_surface::unit_designer;
    std::array<std::uint16_t, 3> draft{0xFFFFu, 0xFFFFu, 0xFFFFu}; ///< k_kit_slot_max slots.

    /// The close prompt: a close (toggle press, return control, Escape, another
    /// takeover) asked for while the draft differs from the live design. The
    /// designer stays open and asks Save or Discard; `after_*` is where the close
    /// was going, applied once the prompt is answered.
    bool           confirm_close = false;
    detail_surface after_surface = detail_surface::none;
    int            after_key     = 0;

    /// Save's picks, queued for app::render, which sends one `set_unit_design`
    /// per changed slot (the seam is per slot).
    struct pending_pick { int cls = -1; int slot = 0; std::uint16_t item = 0; bool air = false; bool sea = false; }; ///< `air`: an air class, sent as `set_air_design` (BL-1450). `sea`: a ship class, `set_ship_design` (BL-1534).
    std::vector<pending_pick> pending;
    /// The seam's answer to the last Save, written by app::render after sending
    /// `pending`: `save_answered` is set, and `refused` holds the picks it refused.
    /// The next draw puts the refused picks back in the draft, so a refusal is
    /// never lost — and a prompt Save (`close_after_save`) closes only when every
    /// pick landed.
    bool                      save_answered    = false;
    bool                      close_after_save = false;
    std::vector<pending_pick> refused;
    std::string   last_message;      ///< The seam's answer to the last Save (app writes it).

    // Published each frame the designer draws; x < 0 = absent.
    struct drawn_box
    {
        int         slot = 0;
        std::string name, fitted;                 ///< `fitted`: the DRAFT's item, what the box shows.
        std::string live;                         ///< The live design's item in this slot.
        bool        changed = false;              ///< The draft differs from the live design here.
        float       x = -1.0f, y = -1.0f;         ///< The box's centre (its press).
        float       anchor_x = -1.0f, anchor_y = -1.0f;
    };
    struct drawn_item
    {
        std::uint16_t item = 0;
        std::string   name;
        float         x = -1.0f, y = -1.0f;
        bool          fitted = false, enabled = false, locked = false;
        std::string   reason; ///< Why the pick is refused; empty when it is live.
    };
    std::vector<drawn_box>  boxes;
    std::vector<drawn_item> items;    ///< The open slot's list, drawn order.
    float back_x = -1.0f, back_y = -1.0f;
    float save_x = -1.0f, save_y = -1.0f;     ///< The Save press (live only with a changed slot).
    float revert_x = -1.0f, revert_y = -1.0f; ///< The Revert press.
    /// The close prompt's presses; x < 0 when the prompt is not up.
    float prompt_save_x = -1.0f, prompt_save_y = -1.0f;
    float prompt_discard_x = -1.0f, prompt_discard_y = -1.0f;
    float prompt_keep_x = -1.0f, prompt_keep_y = -1.0f;
    int   changed_slots = 0;          ///< Slots whose draft differs from the live design.
    int   stale_units = 0;            ///< Field units of the class on an older design.
    int   drawn_cls   = -1;           ///< The class drawn this frame; -1 = closed.
    bool  drawn_air   = false;        ///< BL-1450: the class drawn is an AIR class (`detail_surface::air_designer`).
    bool  drawn_sea   = false;        ///< BL-1534: the class drawn is a SHIP class (`detail_surface::ship_designer`).

    /// The unit card's type-name press (opens the designer for the unit's class).
    float card_type_x = -1.0f, card_type_y = -1.0f;
};

/// Where the Construction ledger's own controls landed on screen this frame, so a
/// verify script can press the REAL control rather than a computed guess.
///
/// PUBLISHED RATHER THAN RE-DERIVED, for the same reason `planetary_center_screen` is:
/// the surface that drew the thing is the only honest source for where it landed,
/// and a script re-deriving a row's y from `shell_column_width` plus a guessed line
/// count would be asserting against its own arithmetic. Every field is rewritten
/// each frame the surface draws and reset to "absent" (`x < 0`) when it does not.
/// VIEW state, not serialised.
struct construction_controls
{
    float     rail_track_x   = -1.0f; ///< BL-1255: the tile list's Railroad row Build press.
    float     rail_track_y   = -1.0f;
    float     rail_station_x = -1.0f; ///< BL-1255: the Railway Station row's Build press.
    float     rail_station_y = -1.0f;
    float     tab_x[2]      = {-1.0f, -1.0f}; ///< The two tab buttons; index = panel_view (0 Construction, 1 Buildings).
    float     tab_y[2]      = {-1.0f, -1.0f};

    float     group_x       = -1.0f; ///< First type-group header row on the Buildings view.
    float     group_y       = -1.0f;

    float     member_x      = -1.0f; ///< First building row inside the EXPANDED group; absent when nothing is expanded.
    float     member_y      = -1.0f;
    entity_id member        = null_entity; ///< Which building that row selects.

    /// The TILE Selection card's Construct button — door two onto the same
    /// Construction view the rail slot opens. Published so a check can press the
    /// real control and assert that both doors land on one surface, which is the
    /// load-bearing half of the reconciliation. Absent (`x < 0`) when no tile card
    /// draws, or when nothing is placeable on the tile (the button disables).
    float     construct_x   = -1.0f;
    float     construct_y   = -1.0f;

    /// The building Selection card's fourth action-grid button — "open this
    /// building in the Buildings ledger". Absent (`x < 0`) on a rival's card,
    /// which is the property a check asserts as a positive absence.
    float     open_ledger_x = -1.0f;
    float     open_ledger_y = -1.0f;

    /// Which building the Buildings view actually DREW LEVERS FOR this frame,
    /// `null_entity` for none. The surface reporting what it drew, so "the levers
    /// appeared" is an assertion rather than an inference from a capture — the
    /// harness's clipping check is vacuous on this class of surface (NR-663), so a
    /// green picture proves nothing on its own.
    entity_id levers_for = null_entity;

    /// The Build door's processing rows as the door LISTED them this frame: the
    /// ABSOLUTE recipe ids that survived its filters (era, tech, the body's air),
    /// and the tile they were listed for (`null_entity` when the door did not
    /// draw). The door folds rows by building group, so a capture cannot show
    /// which recipe sits behind a folded row; this is the surface reporting its
    /// own list, read by the `air_gate.lua` check. VIEW state, not serialised.
    std::vector<std::uint16_t> door_recipes;
    entity_id                  door_tile = null_entity;

    /// BL-1365: one entry per construction GRID row drawn this frame — the build
    /// list's rows and the queue's. A one-line row carries its figures as glyphs
    /// and abbreviations, so a capture cannot prove the words survived; the
    /// surface publishes its own hover-card text instead, and a check hovers the
    /// REAL row at (`x`, `y`) and asserts the card names the stall's good.
    /// VIEW state, not serialised.
    struct grid_row
    {
        std::string name;        ///< The row's name, unelided.
        std::string hover;       ///< Every column's explainer, newline-joined.
        float       x = -1.0f;   ///< A point inside the row, in screen pixels.
        float       y = -1.0f;
        /// The height this row was DRAWN at (BL-1366): the rail rows are a
        /// different draw site from the build list's, so "they are the same grid"
        /// is only an assertion if each row reports its own metric.
        float       h = 0.0f;
        /// BL-1371: how many lines the NAME column drew (1 or 2), and whether it
        /// still had to elide. The two-line row exists to stop a name losing its
        /// tail, so "it wrapped rather than eliding" is the assertion — and a
        /// capture cannot make it, because the elided and the wrapped row are the
        /// same height by construction.
        int         name_lines  = 0;
        bool        name_elided = false;
        std::string fold;          ///< The fold it drew in ("Infrastructure", "Road", ...).
        /// BL-1368: one entry per COLUMN, in drawn order — the hover is per column
        /// now, so a check hovers each cell's own centre and asserts that column's
        /// own explainer. `hover` above stays the union of these, which is the one
        /// assertion that nothing was lost when the row-wide card was split.
        std::vector<ui_grid_col> cols;
    };
    std::vector<grid_row> queue_rows; ///< The in-flight queue's rows.
    std::vector<grid_row> door_rows;  ///< The build list's rows, in drawn order.
    /// BL-1366: the two RAIL rows (Railroad, Railway Station) as grid rows. Separate
    /// from `door_rows` only because they are drawn by rail_tool.cpp outside the
    /// candidate loop; they are the same grid, the same metric and the same
    /// per-column cards, which is the property the check asserts.
    std::vector<grid_row> rail_rows;
    float row_h  = 0.0f; ///< The grid's row height as drawn (two lines plus padding, BL-1371).
    float line_h = 0.0f; ///< One text line, so a check can assert row_h is N of them.

    /// BL-1370: the road ladder's three rows as they drew this frame — where the
    /// press landed, what it charges, and whether it will arm at all. A press
    /// that ARMS has no visible result of its own (the result is a highlight on
    /// the canvas), so a check has to press the real control and then read the
    /// armed state back; this is where it finds the control.
    struct road_row
    {
        std::uint8_t tier    = 0;     ///< 1=Track, 2=Road, 3=Highway.
        std::string  fold;            ///< The fold it drew in ("Road").
        float        h       = 0.0f;  ///< The row height it drew at.
        std::string  name;            ///< "Track" / "Road" / "Highway".
        float        x       = -1.0f; ///< The Build press's centre, screen px.
        float        y       = -1.0f;
        float        cost    = 0.0f;  ///< Credits the press charges (materials priced in).
        bool         enabled = false; ///< Whether the press will arm (targets + funds).
        int          targets = 0;     ///< How many crossings the rules admit at this tier.
        std::string  explainer;       ///< The press's own one-or-two-sentence card.
    };
    std::vector<road_row> road_rows;
    float road_fold_x = -1.0f, road_fold_y = -1.0f; ///< The Road fold's header, for a check to press.

    /// BL-1370: the armed targeting state as the CANVAS resolved it this frame —
    /// the tile the crossing starts from, the tier, and the grid position of every
    /// tile it highlighted. Resolved from the rules BEFORE the draw loop, so the
    /// set is independent of which tiles happened to be on screen; `drawn` counts
    /// how many of them the loop actually outlined.
    struct road_highlight
    {
        int x = 0, y = 0; ///< The target tile's grid position.
        int side = -1;    ///< The armed tile's hex side the crossing runs across.
    };
    std::vector<road_highlight> road_highlights;
    entity_id    road_arm_tile = null_entity; ///< Armed tile, null when not armed.
    std::uint8_t road_arm_tier = 0;
    /// How many target outlines the draw loop actually emitted - one per visible
    /// WRAP COPY of a target tile, so it is a "the mark was drawn" count rather
    /// than a second copy of `road_highlights.size()`.
    int          road_drawn    = 0;

    /// THE BUILD-PROGRESS CIRCLE (Ben, 2026-10-26; construction.md § The progress
    /// circle): one entry per circle the Planetary canvas drew this frame over a
    /// player site under construction, nearest wrap copy first, in building-id
    /// order. `x`/`y` are SCREEN pixels (after the camera squash), so a check can
    /// hover the real mark. VIEW state, not serialised.
    struct site_mark
    {
        entity_id building = null_entity;
        int   col = 0, row = 0;   ///< The site's tile.
        int   days_done  = 0;     ///< Days of work built.
        int   days_total = 0;     ///< Days the whole build takes at full rate.
        float x = -1.0f, y = -1.0f;
        float r = 0.0f;           ///< Drawn radius, ground px.
    };
    std::vector<site_mark> site_marks;
    /// The site card drawn this frame (the circle's hover or the queue row's),
    /// as text: the building whose card it was and every line it carried, so a
    /// check asserts it names the materials. Empty when no site card drew.
    entity_id   site_card_for = null_entity;
    std::string site_card_text;
    int         site_card_frame = -1; ///< `ImGui::GetFrameCount()` when it drew.
    /// The levers' measured height last frame, so the Buildings roster takes the
    /// whole tab less exactly what the levers below it need (Ben, 2026-10-26).
    float       levers_h = 0.0f;
    /// The roster's drawn height and the tab height it had to fill, this frame.
    float       roster_h = 0.0f;
    float       roster_avail = 0.0f;
    /// The tile under the Buildings roster row the pointer is on, published each
    /// frame the row is hovered; the planet canvas rings it with the hover outline
    /// and clears it (Ben, 2026-11-19; ledgers/construction.md § Idle on top).
    entity_id   row_hover_tile = null_entity;
    /// The tile the canvas ringed for a row hover THIS frame, for a check to read
    /// (both fields are reset by the canvas each frame).
    entity_id   row_hover_drawn = null_entity;
    /// True when, this frame, the canvas drew the selection outline on a selected
    /// BUILDING's tile (Ben, 2026-11-19: a picked row lights its tile). For a check.
    bool        building_ring_drawn = false;
    /// Buildings view, this frame: the Idle section's rows and the provinces the
    /// open type spans (Ben, 2026-11-19). For a check.
    int         idle_rows = 0;
    int         location_headers = 0;      ///< Provinces the open type spans (no headers are drawn).
    std::string first_idle_cause;
};

// --- The SITE FINDER (Ben, 2026-10-25; docs/ui/ledgers/construction.md § The site
// --- ledger; LENSES.md § The placement lens) ----------------------------------
// BUILDING FIRST: the player picks a building in the Construction view, the
// Planetary canvas marks every tile of the player's own ground the Build door would
// accept it on (and flags the ones no Logistic Point source reaches), and a ledger
// lists those tiles sorted by estimated profit. Everything here is VIEW state: the
// choice survives a frame, the rest is recomputed from the world and never saved.

/// One tile the site ledger lists - a tile the Build door accepts the chosen
/// building on, priced exactly as the door prices it.
struct site_row
{
    entity_id     tile     = null_entity;
    int           x = 0, y = 0;    ///< Grid position (framing, and the checks; never on screen).
    /// The row's identity on screen (Ben, 2026-10-26: no x,y column): the named
    /// population centre whose province holds the tile, or the nearest one when
    /// its province has none (`place_near`).
    std::string   place;
    bool          place_near = false;
    bool          priced   = false; ///< The quote's `has_data` (`quote_for_tile`).
    /// The ranking figure (Ben, 2026-11-12): Net a day over the days of three game years it
    /// stands built, less its capex; `build_days` is what the build takes here.
    float         earn3      = 0.0f;
    int           build_days = 0;
    bool          starved  = false; ///< An input cannot be had here, so it would stand idle.
    resource_type short_of = resource_type::iron_ore; ///< The first such input, when starved.
    /// `shelf_runway_for`'s warning, for a row that is not already starved.
    bool          runway_warn = false;
    std::string   runway_text;
    float         profit   = 0.0f;  ///< Est. net / qtr, Logistic Point cover applied.
    float         profit_full_cover = 0.0f; ///< The same estimate at cover 1.
    float         capex    = 0.0f;  ///< `construction_capex` - what the press charges.
    float         flat     = 0.0f;  ///< The flat build cost x the site multiplier (the credits half).
    float         site_mult = 1.0f; ///< `construction_site_multiplier` (landform x reach x stack).
    entity_id     market   = null_entity;
    std::string   market_name;
    float         cover    = 0.0f;  ///< `lp_route_to(...).cover`, [0,1].
    bool          lp_blocked   = false; ///< A source reaches it but has no chain to the capital.
    bool          no_logistics = false; ///< cover == 0: no Logistic Points operate here.
    bool          has_yield = false;
    float         yield     = 0.0f; ///< Units of what it makes per qtr, at this cover.
    float         deposit   = 0.0f; ///< Extraction: the tile's richness of the target.
    float         remaining = 0.0f; ///< Extraction: the tile's reserve left.
    bool          depositless = false; ///< A Well or a Fishing Wharf: no deposit, never tapers.
};

/// One building the finder offers - in the Build door's own vocabulary.
struct site_option
{
    building_type type   = building_type::extraction_site;
    resource_type target = resource_type::iron_ore;
    std::uint16_t recipe = 0xFFFFu; ///< `no_recipe` unless a processing facility.
    std::string   name;             ///< The door's row name ("Iron Mine", "Bloomery", "Port").
    std::string   category;         ///< The door's fold ("Extraction", "Processing", ...).
};

/// One cell of the site finder's building grid (Ben, 2026-11-08): what the table would
/// list for this option, summed up before any option is chosen.
struct site_cell
{
    site_option option;
    int         sites        = 0;   ///< Tiles the table would list.
    int         no_lp        = 0;   ///< Of those, how many have no Logistic Points operating.
    int         unaffordable = 0;   ///< Tiles that would take it but cost more than the treasury.
    float       cheapest_unaffordable = 0.0f; ///< The lowest capex among those.
    bool        has_figure = false; ///< Has an estimated net: it makes something and a site is priced.
    float       best_net   = 0.0f;  ///< The highest Net any listed tile quotes.
    float       best_cover = 0.0f;  ///< That tile's Logistic Point cover.
    bool        best_starved = false; ///< That tile would likely stand idle.
    std::string best_place;         ///< That tile's place name, as the table's row names it.
    bool        best_near  = false;
    std::string refusal;            ///< Why no tile takes it (the commonest refusal); empty if some do.
    /// THE CELL'S CONSTRUCT PRESS builds here (Ben, 2026-11-10): the listed tile with the
    /// highest Net (whole credits; a priced site before an unpriced one), ties to the
    /// highest Logistic Point cover, then the lowest tile id. null_entity with no site.
    entity_id   build_tile  = null_entity;
    bool        build_priced = false;
    long        build_net    = 0;
    float       build_cover  = 0.0f;
};

struct site_finder_state
{
    // The choice (persists across frames; VIEW state, not serialised).
    bool          armed = false;    ///< A building is chosen.
    site_option   choice;

    /// THE SCOPE (Ben, 2026-11-08): the province the finder is restricted to, 0 for the
    /// whole body. Follows the selected tile's province; a press on a table row selects
    /// a tile without narrowing the list it was pressed in (`row_pressed_tile`).
    std::uint32_t scope_province = 0;
    entity_id     row_pressed_tile = null_entity;
    std::string   scope_name;       ///< The centre that names the province ("" if none is near).
    bool          scope_near = false;
    bool          scope_foreign = false; ///< The scoped province holds none of the player's ground.

    /// The building grid, in option order; `cell_order` is the drawn order. Rebuilt on
    /// its key, its options scored in parallel within a per-frame budget
    /// (`step_site_grid`), and replaced only when every option is done.
    std::vector<site_cell> cells;
    std::vector<int>       cell_order;
    bool          searching = false; ///< A pass is running; with no cells, the search line shows.
    int           search_done  = 0;  ///< Options that pass has finished.
    int           search_total = 0;  ///< Options it scores.
    double        grid_ms = 0.0;    ///< Time the last full grid pass spent evaluating (all frames, the warm-up included).
    int           grid_frames = 0;  ///< Frames that pass was spread across.
    double        grid_wall_ms = 0.0; ///< Wall time from that pass's start to its end.
    double        grid_warm_frame_ms = 0.0; ///< That pass's longest warm-up frame (main thread, before any fork).
    double        grid_derive_ms = 0.0; ///< The last split of the shown grid at the treasury (derive_cells).

    /// Sort column (0 place, 1 profit, 2 cost, 3 market, 4 logistics, 5 yield, 6 three-year
    /// earnings) and direction. Default: three-year earnings, descending; every tie broken
    /// by tile id ascending.
    int           sort_col  = 6;
    bool          sort_desc = true;

    // Published by the evaluation, rebuilt only when its key moves.
    bool          live = false;     ///< The lens draws THIS frame (ledger on the Site Finder view, a building chosen).
    entity_id     body = null_entity;
    int           gw = 0, gh = 0;
    /// Per grid cell (y * gw + x): 0 = not a site for this building (dimmed),
    /// 1 = a site with Logistic Points operating, 2 = a site with none (flagged).
    std::vector<std::uint8_t> cls;
    /// Per grid cell: the row's Net / qtr for the canvas to draw over the tile (Ben,
    /// 2026-11-09). NaN where the map carries no figure: not a site, no market prices
    /// it, or an option that makes nothing to sell (the grid's own rule).
    std::vector<float>        cell_net;
    std::vector<site_row>     rows; ///< In the ledger's CURRENT sort order.
    int           own_tiles    = 0; ///< Tiles of the player's own ground on this body.
    int           unaffordable = 0; ///< Tiles that would take it but cost more than the treasury.
    int           no_lp_rows   = 0; ///< Rows flagged no-logistics.
    double        eval_ms      = 0.0; ///< Wall time of the last evaluation.
    int           evaluations  = 0;   ///< How many times the cache rebuilt (proves the cache holds).

    /// THE TIE MEASUREMENT (for Ben's province-price decision): rows whose
    /// displayed profit (whole credits) equals another row's - at full cover, at the
    /// real cover, and with the cost as a second key.
    int           ties_full_cover  = 0;
    int           ties_profit      = 0;
    int           ties_profit_cost = 0;
    int           covered_rows     = 0; ///< Rows with cover > 0.
    int           ties_covered     = 0; ///< Ties on net among those rows alone.

    /// Where the ledger's controls landed this frame (absent: x < 0).
    float         picker_x = -1.0f, picker_y = -1.0f;
    /// The Site Finder TAB's press point in the construction ledger, as drawn this frame
    /// (absent: x < 0), so a check opens the view through the real tab (Ben, 2026-11-09).
    float         tab_x = -1.0f, tab_y = -1.0f;
    /// The Net figures the canvas drew over map tiles this frame, their text only - no
    /// position (Ben, 2026-11-09, the tenth verify grant).
    std::vector<std::string> net_labels;
    /// The building grid's cells as drawn this frame, in drawn order: the glyph's
    /// half-extent, the name's widest wrapped line against its room, and where the
    /// cell's press is.
    struct picker_row { std::string name, category; float glyph_r = 0.0f, need = 0.0f, have = 0.0f, x = -1.0f, y = -1.0f; };
    std::vector<picker_row> picker_rows;
    struct drawn_row { entity_id tile = null_entity; float x = -1.0f, y = -1.0f; std::string net_text; };
    std::vector<drawn_row> drawn;   ///< Visible rows, in drawn order.
    int           map_marks = 0;    ///< No-logistics marks the canvas drew this frame.
    /// The class the canvas WASHED the selected tile with this frame (-1: it is
    /// not on the active body or the lens is down). A selected site keeps its
    /// "build here" wash under the selection mark (Ben, 2026-10-26).
    int           selected_wash = -1;
    /// Each header as drawn: its label, the width it needs unelided (text plus
    /// the sort arrow) and the width the column gave it. Every header must fit.
    struct header_fit { std::string label; float need = 0.0f, have = 0.0f; };
    std::vector<header_fit> headers;
};

// --- Baked ground view (BL-732, docs/ui/RENDERING.md) ----------------------
// The frame contract between the SDL-side chunk cache (core/ground_layer) and
// the Planetary canvas. app fills `ui_state::ground` each frame from the cache;
// the canvas draws the listed textures under everything and writes
// `ui_state::ground_request` (the canonical-space rect it can see) for the
// cache to bake against NEXT frame. Plain types only — no SDL in this header;
// `tex` is the ImTextureID the SDLRenderer3 backend takes (an SDL_Texture*).

/// One baked chunk, ready to draw: canonical-space rect + its texture.
struct ground_chunk_view
{
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0; ///< Canonical units (hex circumradius = 1).
    void* tex = nullptr;
};

/// Everything the canvas needs to draw the baked ground for one body: the far
/// page under everything, plus the drawn LEVEL's chunks over it — one level of
/// the body's one master (RENDERING.md § Level of detail, BL-1246).
struct ground_view
{
    entity_id body = null_entity;    ///< Body the bake describes; canvas ignores a mismatch.
    double    level_ppr = 0.0;       ///< Drawn level's px per hex circumradius (0 = far page only).
    std::vector<ground_chunk_view> chunks; ///< The drawn level's chunks on the GPU, in view.
    ground_chunk_view far;           ///< Low-res whole-body page (tex null until baked).
    bool far_ready = false;
    /// BL-1241: the Selection band's neighbourhood view, baked as its own small
    /// page around `neigh_tile` (tex null until baked) — so the zoomed view shows
    /// the same baked ground, structures included, as the canvas.
    ground_chunk_view neigh;
    entity_id neigh_tile = null_entity;
    /// BL-1659 (live grade shader): the land-lift level the canvas applies at draw
    /// (the ground shader); 0 when the bake carries the lift, or it is off.
    int draw_lift = 0;
    /// BL-1670 (procedural 3D buildings): the source snapshot the active body's bake was
    /// taken from, whose installations the 3D ground stands up as geometry. Null until set.
    std::shared_ptr<const ui::ground::bake_source> src;
};

/// The Selection band's neighbourhood-page request (BL-1241): the tile the
/// view centres on and its ring radius. Written by the panel each frame it
/// draws the view; read by ground_layer next frame.
struct ground_neigh_request
{
    entity_id body = null_entity;
    entity_id tile = null_entity;
    int col = 0, row = 0, radius = 2;
    bool valid = false;
};

/// The canvas's bake request: the canonical-space rect visible this frame plus
/// the drawn hex radius (which picks the level). Read by ground_layer next
/// frame — one frame of latency, covered by the far page / vector fallback.
/// No tilt field: the camera has one angle (RENDERING.md § One angle).
struct ground_request
{
    entity_id body = null_entity;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float draw_r = 0;                ///< Drawn hex circumradius, screen px.
    bool  valid = false;
};

/// Shared selection and view state for the three primary canvases.
///
/// Held by app and passed by reference to the canvas drawing functions. The
/// canvases read it to know what is selected and which rung is foregrounded,
/// and write to it in response to body clicks (descend), tile clicks, and
/// minimap clicks (ascend).
struct ui_state
{
    // --- baked ground (BL-732) ---
    ground_view    ground;          ///< Filled by app each frame from core/ground_layer.
    ground_request ground_req;      ///< Written by the Planetary canvas each frame.
    ground_neigh_request ground_neigh_req; ///< BL-1241: written by the Selection band's neighbourhood view.
    /// Verify-only: suppress the national border band so a ground-judgement
    /// capture shows the bake bare (BL-732 R1; the band's weight over painterly
    /// ground is BL-734's open call). No player control sets this.
    bool dbg_hide_border_band = false;
    /// Verify-only: a multiplier on the Planetary canvas's road and sea-lane
    /// stroke widths (the named per-tier constants, RENDERING.md § Roads and
    /// sea lanes), so one capture run can frame a width pick side by side
    /// (2026-10-03, roads as thinner curves). 1 is the shipped width. No
    /// player control sets this.
    float dbg_route_width_scale = 1.0f;
    /// Wheel accumulator for the stepped Planetary zoom: precision wheels and
    /// trackpads deliver fractional deltas per event, and each must NOT fire a
    /// full x2 rung — deltas accumulate here and a step fires per whole notch.
    float planetary_wheel_accum = 0.0f;
    /// BL-1653 (animated zoom step), RENDERING.md § Level of detail, "A step glides".
    /// `planetary_zoom` / `planetary_pan_*` stay the STATE (the rung, what is saved and
    /// what every reader sees); this is only the zoom DRAWN on the way to it. View
    /// state, render-side real time, never serialised; inert under `fixed_frame_clock`.
    struct planetary_glide_t
    {
        bool  active   = false;
        float z0 = 1.0f, z1 = 1.0f; ///< drawn zoom at the step, and the rung it goes to
        float t        = 0.0f;      ///< seconds into the glide
        bool  anchored = false;     ///< a wheel step: hold the world point under the cursor
        float wx = 0.0f, wy = 0.0f; ///< that world point (local, unzoomed)
        float ax = 0.0f, agy = 0.0f;///< where it stays: screen x, and ground-space y
        bool  seen = false;         ///< last frame's values below are valid
        float last_zoom = 0.0f, last_pan_x = 0.0f, last_pan_y = 0.0f; ///< state at last frame's end
        float last_drawn = 0.0f;    ///< the zoom drawn last frame
    } planetary_glide;

    entity_id    active_body   = null_entity;         ///< Navigation anchor: drives the lower rungs (circumplanetary anchor and surface). Changed by *navigation* (double-click / focus), not by selection. null_entity = no anchor.
    entity_id    selected_entity = null_entity;       ///< The entity the player single-clicked to inspect — drives the Selection info element. Distinct from the active_* anchors: selecting never moves the canvas. null_entity = nothing selected. See SELECTION.md, ui/selection.hpp.
    canvas_level primary_level = canvas_level::solar; ///< Which canvas rung fills the window.
    overlay_mode overlay       = overlay_mode::none; ///< Active canvas overlay lens; toggled by the bottom overlay control strip. Defaults to none — the plain canvas — at campaign start (reverses BL-013's Corporation-default): a click never re-skins the canvas, so it opens unskinned. Single-select with a null state (re-clicking clears to none).

    // --- lens-local selector state (Resource / Market / Scarcity lenses) ---
    // One shared "which resource" selection drives the Resource lens's contiguous
    // deposit fill, the Market lens's price surface, and the Scarcity lens's
    // shortfall surface (LENSES.md says the selectors share a form). Only the
    // active lens reads it. The Resource lens is always single-resource (BL-019),
    // so it carries no highest-value toggle.
    resource_type lens_resource = resource_type::iron_ore; ///< Selected good for the Market price surface and the Scarcity shortfall surface.
    /// The Resource lens's OWN selection (Ben, 2026-10-04): a toggled SET of
    /// extractable resources, in toggle order, at most k_lens_resource_cap — one per
    /// hex edge, since a tile carrying several splits into that many pie wedges. It
    /// is separate from `lens_resource` because Market and Scarcity stay single-good.
    static constexpr int k_lens_resource_cap = 6;
    std::vector<resource_type> lens_resources{ resource_type::iron_ore };
    /// The Resource lens legend's search box text (filters its goods checklist).
    char lens_resource_filter[32] = {};
    // BL-1406: the owner multi-select (BL-1240) retired with the Corporation and
    // Company lenses it served (LENSES.md § Corporation and Company lenses — retired).
    /// Is the lens legend expanded? BL-533 (Ben, 2026-08-22) re-homed every
    /// legend into the right chrome column above the minimap and made it a
    /// dropdown that is COLLAPSED BY DEFAULT — so a lens switch no longer
    /// throws a forty-row list over the map. Only the header shows until the
    /// player opens it. One flag serves every legend: they are mutually
    /// exclusive by construction (a lens draws at most one).
    bool lens_key_open = false;
    /// BL-1222: what the Trade-flow lens drew last frame — its arrows, its refusal
    /// markers, and how many dispatcher passes of the HELD corporation it read.
    /// Written by the Planetary canvas every frame (zero under any other lens);
    /// read only by the verify API, so a script can assert a seat change shows
    /// nothing of the corporation left behind.
    int trade_flow_arrows  = 0;
    int trade_flow_markers = 0;
    int trade_flow_passes  = 0;
    /// What the Trade-flow lens's ROUTED paths drew last frame (Ben, 2026-10-26): the
    /// flows drawn along a network route, and those with no route known (drawn as
    /// the straight arrow, the fallback).
    int trade_flow_routed   = 0;
    /// THE ROUTE EACH FLOW RIDES (Ben, 2026-10-26; LENSES.md § Trade-flow lens): per
    /// (source market, destination market, good) of the window, the tiles of the newest
    /// shipment's priced route (`convoy_route_tiles` over its recorded waypoints), source
    /// to destination. Rebuilt by `update_trade_flow_routes` (it needs a mutable world for
    /// the path cache); empty off the lens. Sorted by (src, dest, good). View state only.
    struct trade_flow_route
    {
        entity_id              src  = null_entity;
        entity_id              dest = null_entity;
        std::uint16_t          good = 0;
        std::vector<entity_id> tiles;
    };
    std::vector<trade_flow_route> tf_routes;
    int trade_flow_unrouted = 0;
    /// WHERE EACH ROUTED HEAD LANDED last frame (Ben, 2026-10-26: "arrowheads end on
    /// ordinary tiles"), as counts for the verify hook: routed heads drawn; of them, the
    /// ones whose tip AND base lie inside the destination market centre's hex; the routes
    /// whose last tile IS that centre; and the worst tip's distance from the centre in
    /// hex radii.
    int   tf_heads_drawn       = 0;
    int   tf_heads_in_dest_hex = 0;
    int   tf_routes_end_at_centre = 0;
    float tf_head_worst_r      = 0.0f;
    /// Lane-to-port joins on the active body the Planetary canvas draws (a lane tile's
    /// curve running on into a standing port's tile centre; Ben, 2026-10-26).
    int lane_port_joins = 0;
    /// The time panel's measured height, published each frame by time_panel so
    /// the rest of the right chrome column knows where its own ceiling is.
    /// It is computed from font metrics inside time_panel and was previously
    /// visible nowhere else — which is why shell_metrics::pinned_panel_rect,
    /// the one function that needs it, has never had a caller. BL-533 needs the
    /// same number: an expanded legend grows upward out of the minimap and must
    /// stop below the time panel rather than drawing over it.
    float time_panel_h = 0.0f;

    // --- navigation pane state ---
    // Policy: all ledgers start closed. The player opens them deliberately from
    // the navigation pane; none are shown on a fresh session.
    bool show_tile_ledger = false; ///< Whether the Tile Ledger window is open. Toggled by the nav pane tab and the window's close button.
    /// Whether the nav-rail slot-3 **Construction ledger** is open. Toggled by the
    /// rail slot, and opened by the tile Selection element's Construct button —
    /// which aims it at `construction.panel_view == 0`, the build bar's own view.
    /// There is no separate `show_build_ledger`: the tile-contextual build bar is
    /// a SECTION of this ledger's Construction view, not a second column tenant,
    /// so the two doors cannot show two different build bars.
    bool show_construction_panel = false;
    bool show_market_ledger = false; ///< Whether the Market Ledger is open.
    /// Last frame's open state of each lens-paired ledger (Market, Convoys, History),
    /// so the nav pane sees the CLOSE edge whatever closed it (rail re-click, another
    /// slot, Esc, the ledger's own close) and disarms the lens the ledger armed.
    bool market_ledger_was_open  = false;
    bool convoys_ledger_was_open = false;
    bool tile_ledger_was_open    = false;

    /// Whether the Convoys ledger is open (BL-689). Nav-rail slot 6, directly
    /// after Market. It was the Market ledger's third tab until the Goods
    /// flattening deleted that strip, and it left rather than being re-homed
    /// because it was never a market question: a convoy is cargo in transit and
    /// belongs to `SUPPLY.md`, not to the doc that owns clearing and the order
    /// book. Its own slot also lets it arm `trade_flow` on open (BL-1729) — the
    /// lens where convoys draw, and a tab strip could never give it that, since
    /// opening the Market ledger armed the price wash.
    bool show_convoys_ledger = false;

    /// Whether the Military ledger is open — nav-rail slot 7 (Ben, 2026-10-27),
    /// where the reserved Corp. Strategy stood. Recruit and Design tabs.
    bool show_military_ledger = false;

    /// Whether the Diplomacy ledger is open — nav-rail slot 8 (Ben, 2026-10-30;
    /// docs/ui/ledgers/diplomacy.md). Nations and Wars tabs.
    bool show_diplomacy_ledger = false;

    /// Whether the Space ledger is open — nav-rail slot 9 (docs/ui/ledgers/space.md).
    /// Launch, Assets, Stations and Crew tabs.
    bool show_space_ledger = false;

    // BL-1406: the Company ledger, its firm payload and the corporations table's
    // aimed row retired with the company and the corporation (Ben, 2026-10-23).
    bool show_balance_ledger = false; ///< Whether the Balance Ledger is open.

    // BL-1406: the Acquisitions ledger (rail slot 5, itself retired 2026-10-24) and every flag that drove it
    // retired with the buyout (docs/ui/ledgers/acquisitions.md). None of it was
    // ever serialised, so removing it does not move the save envelope.

    /// Where the Construction ledger's tabs, type-group headers, building rows and
    /// the building card's open-in-ledger button landed this frame. Same reasoning
    /// as `planetary_center_screen`: the surface that drew it is the honest source.
    construction_controls construction_ui;

    /// The site finder (Ben, 2026-10-25): the building chosen first, the tiles that
    /// take it, and the ledger's sort. See `site_finder_state`.
    site_finder_state site_finder;

    /// The Military ledger (rail slot 7, Ben 2026-10-27; docs/ui/ledgers/military.md).
    /// See `military_ledger_state`.
    military_ledger_state military;
    diplomacy_ledger_state diplomacy; ///< The Diplomacy ledger (rail slot 8; ledgers/diplomacy.md).
    space_ledger_state     space;     ///< The Space ledger (rail slot 9; ledgers/space.md).
    unit_designer_state   designer; ///< The full-canvas unit designer (military.md § The designer).
    wing_ui_state         wing;         ///< BL-1450: the wing card and the canvas right-click assignment.
    ship_ui_state         ship;         ///< BL-1534: the ship card and the canvas right-click order.
    missile_ui_state      missile;      ///< BL-1431: the missile section of a launcher's or an air defence unit's card.
    std::vector<convoy_loss> convoy_losses; ///< BL-1534: cargo lost or taken lately, newest last.
    int                      convoy_loss_rows = 0; ///< BL-1534: "Lost" rows the Convoys ledger drew this frame.
    /// BL-1830 (rover journey progress): the space journey rows the Convoys ledger drew
    /// this frame, as drawn — the verify read's source. Cleared each draw.
    struct convoy_journey_drawn
    {
        std::string what, from, to, overlay;
        float       share     = 0.0f;
        int         days_left = 0;
    };
    std::vector<convoy_journey_drawn> convoy_journeys;


    // THE CONTRACTS LEDGER'S VIEW STATE IS GONE (BL-693). The mercenary
    // contract — the SELL side of CONTRACTS.md — is retired, so the ledger, its
    // rail slot and every flag that drove them are deleted rather than left
    // dormant: view state has no reason to outlive the surface it described, and
    // none of it was ever serialised (save_game.hpp's ui_state slice is the
    // canvas rung, the selection and the pan/zoom, nothing else), so removing it
    // does not move the save envelope.
    //
    // The WORLD-side record is a different matter and is still here — see
    // `selected_contract_id` below, and `mercenary_offer` in components.hpp.
    // Procurement, the BUY side, never had view state on `ui_state` at all.

    /// Whether the Generation Ledger is open (BL-303). A DEVELOPER TUNING surface,
    /// not shipped chrome — it explains why a tile generated as it did — so like
    /// every other ledger it starts closed and nothing opens it but a deliberate
    /// press. See ui/generation_ledger.hpp, docs/generation/GENERATION_LEDGER.md.
    bool show_generation_ledger = false;

    /// Generation Ledger section disclosure. The ledger is ONE flat panel of
    /// stacked sections (the Balance ledger's shape) rather than a tab strip: the
    /// Tile view was retired 2026-08-30 and there is no second view left to name.
    ///
    /// Held here rather than in ImGui's own storage for the construction_panel
    /// reason - the state is then stable across a rebuild and drivable by a verify
    /// script, which ImGui's internal id storage is not. A `CollapsingHeader` is a
    /// toggle by construction, so the standing Toggle rule needs no second control.
    ///
    /// Profile and Thresholds open by default: they are short, and they are what
    /// the other four sections are read AGAINST - a histogram that surprises is
    /// traced back to the profile that asked for it.
    bool gen_profile_open   = true;
    bool gen_thresholds_open = true;
    bool gen_bands_open     = false;
    bool gen_substrate_open = false;
    bool gen_cover_open     = false;
    bool gen_landform_open  = false;

    // --- AI decision feed (BL-407) ---
    // A reader over stores that have always been populated and never surfaced:
    // world::ai_decisions (the 256-entry strategic ring, with scores) and
    // world::history_log's `decision` topic (permanent, prose, no scores).
    // The `agency` topic is deliberately NOT read — it re-narrates the same
    // decisions one-for-one and would double every row (NR-227).
    // Like every ledger it starts closed. See ui/decision_feed.hpp.

    bool show_decision_feed = false; ///< Whether the AI decision feed is open.

    /// Corp filter: null_entity = every corporation. Set by the feed's own
    /// selector, not by canvas selection — a spectator reading one corp's run
    /// should not lose their filter by clicking a tile.
    entity_id decision_feed_corp = null_entity;

    /// Reason filter: -1 = every reason, otherwise a `corp_decision_reason`
    /// value. Held as int so "all" has a home the enum does not have to invent.
    int decision_feed_reason = -1;

    // --- Strategy readout (BL-411) ---
    // The aggregate companion to the feed above: verb mix, spend split across
    // the priority buckets, and reason tally per corp over a rolling window.
    // Score/margin fields are deliberately absent from it (NR-226 fence).
    // Like every ledger it starts closed. See ui/strategy_readout.hpp.

    bool show_strategy_readout = false; ///< Whether the Strategy readout is open.

    /// Corp selector: null_entity = the all-corporations comparison view,
    /// otherwise one corp's full profile. Same persistence rationale as
    /// decision_feed_corp — canvas selection never clears it.
    entity_id strategy_readout_corp = null_entity;


    /// Retired pager index: the unit card is one page since its stat grid (BL-1454). Kept
    /// only so `verify.unit_card_page` and the resets that zero it stay harmless.
    int selection_unit_page = 0;

    /// Show the selected unit's GROUP — every unit of its owner on its tile — rather
    /// than its own card (Ben, 2026-10-27; SELECTION.md § The unit group element).
    /// Set by a canvas press on a counter, cleared when a group row opens one unit
    /// or any other surface selects. The group is derived from `selected_entity`
    /// each frame, never stored, so it cannot go stale; with one unit on the tile
    /// the band draws that unit's card whatever this says.
    bool selection_unit_group = false;

    /// THE DRAGGED GROUP (BL-1508; SELECTION.md § The dragged group): the player's own
    /// units a left drag gathered, ascending, across tiles; at least two, or empty for
    /// none. `selected_entity` stays one of them, so every reader of the selection still
    /// has its entity, and the band, a right-click and Assign to front read this list.
    /// Pruned each frame of the fallen, and retired by any other selection.
    std::vector<entity_id> selected_units;
    /// BL-1737 (SELECTION.md § The army group element): the army group the band shows, or
    /// null. Set by `select_army_group` (army_group_ui.hpp) with `selected_entity` its
    /// lowest-id unit and `selected_units` its units, so every order path reads it as the
    /// dragged group; re-derived from the world each frame (`sync_army_group_selection`),
    /// and cleared by any other selection. VIEW state, not serialised.
    entity_id selection_army_group = null_entity;
    /// The army group card's ticked rows (Split off) and the group they belong to; a
    /// different group shown clears them. VIEW state.
    entity_id              army_ticks_for = null_entity;
    std::vector<entity_id> army_ticks;
    /// A press that reshapes army groups, queued by the card and sent by app::render as
    /// `set_army_group` once per unit (MILITARY.md § Army groups). `kind` 0 none, 1 form
    /// (the units into a new group), 2 merge (the units into `target`), 3 split (the units
    /// into a new group). The band then shows the group the units went to.
    struct army_group_op
    {
        int                    kind   = 0;
        entity_id              target = null_entity;
        std::vector<entity_id> units;
    };
    army_group_op pending_army_group;
    /// What the army group surfaces drew last frame, for verify: the presses' centres
    /// (-1 = not drawn) and the Groups tab's rows (group id, row centre, pin centre).
    struct army_group_drawn_state
    {
        float form_x = -1.0f, form_y = -1.0f;
        float merge_x = -1.0f, merge_y = -1.0f;
        float split_x = -1.0f, split_y = -1.0f;
        bool  split_enabled = false;
        std::vector<std::pair<entity_id, std::pair<float, float>>> ticks;     ///< (unit, tick box centre)
        std::vector<std::pair<entity_id, std::pair<float, float>>> merge_rows; ///< (group, row centre), while the list is open
        struct row { entity_id group = null_entity; float x = 0, y = 0, pin_x = 0, pin_y = 0; bool pinned = false; };
        std::vector<row> ledger_rows;
        float groups_tab_x = -1.0f, groups_tab_y = -1.0f;
    } army_drawn;
    /// The left press that may become that drag: where it went down (screen), whether
    /// Shift held at the press, and whether it has moved far enough to be a band.
    struct unit_drag_gesture
    {
        bool  pressed = false;
        bool  shift   = false;
        bool  band    = false;
        float x0 = 0.0f, y0 = 0.0f;
    };
    unit_drag_gesture unit_drag;

    /// The province the CURRENT SELECTION stands in, or 0 when the selection is
    /// not a tile. A DERIVED MIRROR, not a selection channel (BL-598).
    ///
    /// It was a selection channel: a click on bare ground selected the province
    /// and left `selected_entity` null, and the two fields were mutually
    /// exclusive. The province is now a SECTION of the tile element rather than
    /// a kind of its own, so there is no longer any gesture that selects a
    /// province without also selecting a tile, and the exclusivity is gone —
    /// both are set together, or neither is.
    ///
    /// What it is still FOR is the canvas: the province outline traces the cell
    /// the selected tile belongs to, which is the affordance that says "the
    /// Deposits / Buildings / Population sections you are reading are about
    /// THIS ground". Province ids are derived, never allocated
    /// (world/province.hpp), so this is a plain id, not an entity.
    ///
    /// It has exactly two writers, both in body_surface_canvas.cpp: the click
    /// handler, and the reconciliation arm that catches a selection some OTHER
    /// surface made (a ledger row, a just-built building). No surface reads it
    /// to decide WHAT to draw — the Selection element derives the province from
    /// `selected_entity` itself, so a stale mirror can never mis-route a card.
    /// See SELECTION.md § The tile element's accordion.
    uint32_t selected_province = 0;

    /// The province under the cursor this frame, or 0. Written by the Planetary
    /// canvas draw pass from the hovered tile; drives the province hover outline.
    uint32_t hovered_province = 0;

    /// The nation under the cursor this frame while the far map is past half faded
    /// in, or null. Zoomed out a press selects the NATION, so the hover outline lights
    /// the whole nation rather than a province (Ben, 2026-11-20; SELECTION.md).
    entity_id hovered_far_nation = null_entity;


    // --- The selected battle (BL-469) ------------------------------------
    // Keyed by (province, attacker, defender), exactly as `active_battle` is,
    // because a battle HAS NO ENTITY ID to select. `selected_province` is the
    // precedent: BL-511 established that a selection whose subject is not an
    // entity lives in its own fields rather than being forced through
    // `selected_entity`.
    //
    // All three are needed, not just the province: a corp can be in more than one
    // battle in one province, since a third corp arriving opens its OWN battles
    // against each participant rather than joining theirs. Keying on the province
    // alone would silently select whichever sorted lowest.
    //
    // MUTUALLY EXCLUSIVE with `selected_entity` — and the Selection element
    // dispatches on the battle FIRST, because a fight on ground you are
    // looking at is the most urgent thing that ground has to say. (It is NOT
    // exclusive with `selected_province`, which since BL-598 is a derived
    // mirror of the selection's ground rather than a selection of its own.)
    uint32_t  selected_battle_province = 0;
    entity_id selected_battle_attacker = null_entity;
    entity_id selected_battle_defender = null_entity;

    /// True iff a battle is currently selected — all three key fields set.
    bool has_battle_selection() const
    {
        return selected_battle_province != 0
            && selected_battle_attacker != null_entity
            && selected_battle_defender != null_entity;
    }

    /// BL-1506 (SELECTION.md § The convoy element): the selected convoy's id, 0 for none.
    /// A convoy is not an entity; it is transient, and its id is the stable handle
    /// (`convoy_component::id`), never reused. An id that has arrived clears itself.
    std::uint32_t selected_convoy = 0;

    /// Clear the battle selection, and the convoy with it: both are non-entity channels
    /// the same paths retire. Called by every other selection path, so the Selection
    /// element never has two things to draw.
    void clear_battle_selection()
    {
        selected_battle_province = 0;
        selected_battle_attacker = null_entity;
        selected_battle_defender = null_entity;
        selected_convoy          = 0;
    }

    /// BL-1750: the battle marks this frame drew (the canvas rebuilds them every frame).
    std::vector<battle_mark_drawn> battle_marks;
    /// BL-1750: the battle viewer popup. Independent of the selection: it stays open on a
    /// concluded fight after the battle (and so the card) is gone.
    battle_viewer_state battle_viewer;

    // --- The selected front (BL-1427; SELECTION.md § The front element) ----
    // A front has NO ENTITY ID: it is derived from the territory map
    // (world/fronts.hpp) and named by its KEY, the lowest tile id in its span. So,
    // like the battle triple above, it travels in its own fields as (nation, key)
    // rather than in `selected_entity`. MUTUALLY EXCLUSIVE with every other
    // selection channel: the canvas press that sets it clears the others, and
    // every other press clears it. A key no longer naming a front of the nation
    // (the border moved) clears itself in the Selection element.
    entity_id selected_front_nation = null_entity;
    entity_id selected_front_key    = null_entity;

    bool has_front_selection() const
    {
        return selected_front_nation != null_entity && selected_front_key != null_entity;
    }
    void clear_front_selection()
    {
        selected_front_nation = null_entity;
        selected_front_key    = null_entity;
    }

    /// The key of the player's front line under the pointer this frame, or null.
    /// Written by the Planetary canvas's front pass; read by its own hover label,
    /// the click path and the verify seam. No lens is active when it is non-null.
    entity_id hovered_front_key = null_entity;

    /// How many front lines the canvas drew this frame (verify readout).
    int fronts_drawn = 0;

    /// Set by the front card's Hold / Push (BL-1427): a tile of the front's span
    /// and the order to set (0 hold, 1 push). `null_entity` = nothing pending.
    /// app::render sends `set_front_order` through player_command and clears it.
    entity_id     pending_front_order_tile  = null_entity;
    std::uint8_t  pending_front_order_value = 0;

    /// Set by Assign to front on the unit card and the unit group (BL-1427): each
    /// pair is (unit, a tile of the chosen front's span — or null_entity to
    /// unassign). app::render sends one `assign_front` per pair and clears it.
    std::vector<std::pair<entity_id, entity_id>> pending_front_assign;
    /// BL-1504: the unit card's and unit group's Defend province press: (unit, province or
    /// `no_province` to clear). app::render sends one `defend_province` per pair and clears it.
    std::vector<std::pair<entity_id, uint32_t>> pending_defend_province;
    war_notice_state war_notices; ///< The war notice's bookkeeping (Ben, 2026-11-09).
    pinned_items_state pinned;    ///< The pinned-items watch list and its front pins (BL-1603).

    // --- The selected deposit and plate (BL-659 / BL-660) -----------------
    // Ben, 2026-08-28, choosing option A: follow the battle precedent rather
    // than give deposits and plates entity ids in world/. Both are regions the
    // lens DRAWS and the player could not previously select, and
    // `lens_structure_of_tile` recorded why — "a structure must be an ENTITY
    // here, because that is what a selection is ... highlighting a region the
    // player then cannot select would promise a pivot that does not arrive."
    // These two fields are what make the pivot arrive.
    //
    // A deposit is keyed by its RESOURCE, not by a region id, because that is
    // what the lens draws: the Resource lens fills every tile whose deposit of
    // the selected resource is non-zero, contiguous or not. Keying it any finer
    // than the drawing would break the rule the routing table is built on — the
    // selection grain follows the drawing.
    int selected_deposit_resource = -1; ///< resource_type index, -1 = none.
    int selected_plate            = -1; ///< continent_state::plate_id index, -1 = none.

    /// What the Selection element says about the selected PLATE, cached by the
    /// canvas at press time (BL-671).
    ///
    /// CACHED RATHER THAN LOOKED UP, which is the interesting half. A plate lives
    /// in the GENERATION REPORT, not in `world` — the band's draw signature takes
    /// a world and does not have the report, and threading one through four call
    /// sites to read five numbers would put a presentation-only dependency into
    /// every selection card. The canvas already holds the report's
    /// `continent_state` for the lens it is drawing, so it fills this once, on the
    /// press that made the selection.
    ///
    /// Safe to cache because plates DO NOT CHANGE after generation: the drift pass
    /// runs once and its output is retained, so there is no later state for this
    /// to go stale against. That is the property that makes the shortcut honest,
    /// and it is the thing to re-check if plates ever become dynamic.
    struct plate_summary
    {
        int   tiles            = 0;     ///< Tiles this plate owns on the body.
        int   convergent_tiles = 0;     ///< Of those, tiles on a collision boundary.
        int   divergent_tiles  = 0;     ///< Of those, tiles on a rift boundary. NOT
                                        ///< exclusive with the above: a tile at a
                                        ///< junction sits on both, and the height
                                        ///< bias has always taken both terms there.
        bool  oceanic          = false; ///< Oceanic plates bias the height field down.
        float drift_col        = 0.0f;  ///< Per-epoch drift, grid columns.
        float drift_row        = 0.0f;  ///< Per-epoch drift, grid rows.
    };
    plate_summary selected_plate_facts;

    /// Clear both non-entity lens selections. Called by every other selection
    /// path for the same reason `clear_battle_selection` is: the Selection
    /// element must never have two things to draw.
    void clear_lens_region_selection()
    {
        selected_deposit_resource = -1;
        selected_plate            = -1;
    }

    /// Is a deposit / a plate the thing the Selection element should draw?
    /// The battle and contract predicates' shape, and for the same reason: these
    /// are not entities, so `selection_kind_of` cannot see them and the band's
    /// dispatcher has to be told before it asks.
    bool has_deposit_selection() const { return selected_deposit_resource >= 0; }
    bool has_plate_selection()   const { return selected_plate >= 0; }

    // --- The selected mercenary contract (BL-577) ------------------------
    // A `mercenary_contract` has no entity id — it lives in
    // `world::mercenary_contracts`, keyed by its own stable `id` — so, exactly
    // like the battle triple above, it cannot travel in `selected_entity` and
    // gets its own field. A single scalar suffices here (unlike the battle's
    // three-part key): a contract id is already globally unique, with no
    // second axis like "which of a province's several fights" to disambiguate.
    //
    // MUTUALLY EXCLUSIVE with `selected_entity` and the battle triple, on the
    // same "whichever is set last clears the others" rule.
    //
    /// The value of `selected_entity` the Planetary canvas last wrote, so the
    /// canvas can tell its OWN selection from one some other surface made — a
    /// ledger row, a corp list, a just-built building. On a mismatch the canvas
    /// re-derives `selected_province` from the new selection and drops any stale
    /// battle selection; see body_surface_canvas.cpp.
    entity_id province_sync_entity = null_entity;

    // --- Tile repeat-click selection cycle ------------------------------
    // Which tile the loop is currently anchored to, and which of the four fixed
    // stages the selection currently sits on. A click on hovered_tile ==
    // selection_cycle_tile advances the stage (skipping stages with nothing
    // there); a click elsewhere reseeds both. Uses a per-selection reset
    // idiom rather than adding a separate "is this a repeat
    // click" flag.
    ///
    /// Stage numbering: **0 = battle, 1 = unit, 2 = building, 3 = tile.**
    ///
    /// BL-598 (Ben, 2026-08-24) DISSOLVED the province rung. It sat between unit
    /// and building and expressed itself as `null_entity` plus a province id;
    /// the province is now a SECTION of the tile element, so the tile rung
    /// reaches it and a rung of its own would select the same ground twice.
    /// Rungs 1..3 are entities again, so a null check IS their liveness test;
    /// the `stage_live[]` table stays only because rung 0 (the battle) is still
    /// not an entity and cannot be tested that way.
    ///
    /// CONSEQUENCE, stated rather than discovered: on bare ground with no unit,
    /// no building and no battle, exactly ONE rung is live, so a repeat click
    /// re-selects the same tile. That is the honest reading — there is nothing
    /// else on that ground to cycle to.
    ///
    /// This is the CYCLE order only; the canvas hit-test still resolves
    /// most-specific-first, so a first click on a building selects the building
    /// rather than the tile under it.
    entity_id selection_cycle_tile  = null_entity;
    int       selection_cycle_stage = 0;

    // --- Unit march / halt / disband (BL-575) ---------------------------
    // The unit card's three presses. Halt and Disband act on the unit ALREADY
    // selected and take effect next frame (deferred like every other world
    // mutation — UI surfaces hold only `const world&`; app::render applies
    // them and clears the field). March is two-step: the press below only
    // ARMS the destination pick, it does not move anything by itself.

    /// Set by the unit card's March press. Non-null means the Planetary canvas
    /// is in province-picking mode for THIS unit: the next left-click on a
    /// province consumes the click (suppressing ordinary selection, exactly as
    /// `construction.active` suppresses it for build placement) and fills
    /// `pending_march_dest_tile` instead. app::render dispatches
    /// `corp_verb::march_unit {subject: pending_march_unit, tile:
    /// pending_march_dest_tile}` once both are set, then clears both (every
    /// march goes to a tile, 2026-10-27).
    entity_id pending_march_unit         = null_entity;
    /// The DESTINATION TILE the March pick named (BL-1443, tile contact orders:
    /// every march goes to a tile — MILITARY.md § Marching), or null while nothing
    /// has been picked. Kept distinct from the selection: picking a destination
    /// must NOT also change what the Selection element is showing.
    entity_id pending_march_dest_tile = null_entity;

    // --- Right-click orders (BL-1443; SELECTION.md § Right-click orders) ----
    // With the player's own unit or group selected, a right-click on land marches
    // every unit of it there; on another nation's stack it is the attack (a march
    // onto its tile), and toward a nation the player is not hostile to it first
    // asks to declare hostility. The canvas only fills these; app::render sends
    // them through player_command and clears them.

    /// The units to order, ascending id. Empty = nothing pending.
    std::vector<entity_id> pending_unit_order_units;
    /// The tile they march to.
    entity_id pending_unit_order_tile     = null_entity;
    /// A nation to declare hostility toward BEFORE the march (the confirm popup's
    /// "Declare and attack"), or null_entity.
    entity_id pending_unit_order_declare  = null_entity;
    /// True when the order is an attack (another nation's stack on the tile):
    /// only the status line's wording reads it.
    bool      pending_unit_order_attack   = false;
    /// The war goals a declare-and-attack names (diplomacy.md § The declaration:
    /// the right-click opens the declaration with the attacked province chosen,
    /// and Declare files these). Empty = the attacked tile's province alone.
    std::vector<uint32_t> pending_unit_order_goals;

    // The declare-hostility confirm RETIRED: a right-click attack on a nation the
    // player is not hostile to opens the Diplomacy ledger's declaration instead
    // (`diplomacy_ledger_state::attack_units` / `attack_tile` carry the attack).

    /// What a right-click on the hovered tile would do this frame — written by the
    /// canvas every frame, read by the verify API. 0 none, 1 move, 2 attack,
    /// 3 declare hostility and attack.
    int unit_order_hover = 0;

    /// Set by the unit card's Halt press — the unit to clear the movement
    /// order of. `null_entity` = nothing pending.
    entity_id pending_halt_unit    = null_entity;
    /// Set by the unit card's Disband press — the unit to erase outright.
    /// `null_entity` = nothing pending. No confirm step here; the seam gives
    /// no refund either way (MILITARY.md § Marching), so a confirm popup, if
    /// ever wanted, is the unit card's call, not this field's.
    entity_id pending_disband_unit = null_entity;
    /// Set by the unit card's Refit menu (Ben, 2026-10-27): the unit to refit and
    /// the newer roster row to refit it to. `null_entity` = nothing pending.
    /// app::render executes it through `refit_unit` (player_command) — never a
    /// second write path — and clears it.
    entity_id     pending_refit_unit = null_entity;
    std::uint16_t pending_refit_type = 0;

    /// Spectator mode (BL-409): no human seat. Presentation-side flag only —
    /// `world/*` never reads it; the sim's copy travels as corp_ai_params
    /// .spectating through run_economy_step's defaulted argument.
    bool spectating = false;

    /// Spectator god view (BL-408): lift the survey mask and the BL-068
    /// rival-internals redaction — in the UI layer ONLY. The flag is read at
    /// the draw call, never at the source: `world/*`, `survey_tile_visible`,
    /// the activity-fog store and `export_corp_blackboard` never see it, so
    /// the AI stays exactly as visibility-honest while the watcher does not.
    /// Meaningful only under `spectating` — every read-site tests the PAIR
    /// (`spectating && god_view`), and the toggle (system menu, time_panel.cpp)
    /// only renders while spectating, so a played session cannot reach it.
    /// Defaults false: with it off, every gated surface renders byte-identical
    /// to the pre-BL-408 build.
    bool god_view = false;

    // --- Budget ledger policy levers (BL-171 UI) ---
    // Taxes is the player's NATION's tax tier (BL-1335): the control reads
    // `nation_component::tax_tier` and a press is a set_tax_tier command, so it
    // holds no state here. The Wages lever retired with BL-155 (Ben, 2026-11-20).
    bool show_corporation_panel = false; ///< Whether the Corporation Overview Dashboard is open.

    // BL-1406: the corporation stance table (rail slot 8 now, Diplomacy) retired with
    // the corporation (docs/ui/ledgers/corporation.md § Slot 8, retired).

    /// F9 mock tech-tree viewer (BL-087), also reachable from nav rail slot 4
    /// (BL-310, 2026-08-06 — the slot was a hard-disabled placeholder before).
    /// Moved here from app.hpp's m_show_tech_tree so nav_pane.cpp can toggle it
    /// the same way as every other panel flag.
    bool show_tech_tree = false;

    // --- one-question-per-view nav selectors (BL-117 sweep) ---
    // Each fold-out ledger with more than one question splits its content into
    // button-strip views (ui::nav_button_strip); this is the selected view per panel,
    // persisted so a panel reopens where the player left it. See the Construction
    // panel's construction.panel_view for the template.
    /// Market Ledger: 0=Goods (BL-686 — one row per traded good, the 8-quarter
    /// graph flattened into the row), 1=Sell Orders (BL-159 — sell-order
    /// management relocated here from the Construction/Building panel).
    ///
    /// There is no view 2. Convoys held it (BL-453) until BL-689 gave it rail
    /// slot 6 (7 until 2026-10-24) and its own ledger; the draw clamps a stale 2 back to 0 so a save
    /// or a verify hook carrying the old index lands on Goods rather than on
    /// nothing. View 1 becomes TRADES in a later slice (BL-687), which waits on
    /// an exchange record the world does not keep yet.
    int  market_ledger_view = 0;

    /// Whether the Goods table draws the `body average price` column.
    ///
    /// DEFAULTS OFF ON A MEASUREMENT, not a preference. The design nominated this
    /// as the FIRST COLUMN TO DROP if the row will not fit, and required the fit
    /// be measured rather than assumed — expecting the pressure at 384 px to be
    /// on the graph's width rather than the column count. Measured with the Shelf
    /// column in the row over the real 54-good roster at 16 px type
    /// (`scripts/verify/goods_table.lua`, which prints both):
    ///
    ///     with the column:     name column 18 px, 0 of 54 names fit
    ///     without the column:  name column 72 px, 33 of 54 names fit
    ///
    /// So the expectation was wrong and the design's own rule applies: dropping
    /// one text column quadruples the name width, because the graph is only ~2.6em
    /// to begin with. At 18 px no name survives, which defeats the one thing a price
    /// board is for.
    /// Kept as a dial so the call is one line to revert, and the script reports
    /// both numbers on every run.
    bool market_goods_show_body = false;

    /// The Goods table's sort (ledgers/market.md § 2): which heading, or 0 for the
    /// roster order at rest, and which way. Written from the table's own sort specs;
    /// a press on the active heading walks it down, up, and back to rest.
    int  market_goods_sort_col  = 0;
    bool market_goods_sort_desc = false;

    /// Verify only (`verify.item_glyph_sheet`): draw the item-glyph contact sheet
    /// over the window while the Market ledger is open (BL-1518). No control sets it.
    bool verify_item_glyph_sheet = false;

    // --- BL-1239 (tile production section): the Market ledger's AIM ---------
    // A drill-through door (DRILL_THROUGH.md) from the tile element's
    // Production section: a good row opens the Market ledger aimed at the
    // market whose catchment holds the tile, and at that good. The ledger
    // already follows a selected MARKET entity (BL-159), but the door must not
    // replace the tile selection it was pressed from, so it aims through these
    // instead. `market_ledger_aim_market` is ONE-SHOT: the ledger consumes it
    // (jumps its body/market combos) and clears it, so the player can browse
    // away afterwards. `market_ledger_aim_resource` is the good the Goods view
    // highlights; it persists while the ledger shows that market, and
    // `market_ledger_aim_scroll` is the one-shot request to scroll it into view.
    entity_id market_ledger_aim_market   = null_entity;
    int       market_ledger_aim_resource = -1;   ///< resource_type index, -1 = none.
    bool      market_ledger_aim_scroll   = false;
    /// The market the ledger last consumed an aim for — PERSISTENT, unlike
    /// `market_ledger_aim_market`. The aimed good highlights only on this
    /// market, and the Production row reads "aimed" (and so toggles the ledger
    /// shut on a second press) only when its own market is this one.
    entity_id market_ledger_aimed_market = null_entity;

    /// Verify-only readout of the tile element AS DRAWN last frame (BL-1312,
    /// tile card split). Reset by the Selection dispatcher every frame, so
    /// `drawn` is false whenever the tile element did not draw. Exists so a script
    /// can press the tile card's building buttons and back control at their real
    /// positions, and assert what a RIVAL button and card withhold (DISCOVERY.md,
    /// the operational fog) — an absence a capture cannot prove. No player
    /// surface reads it.
    struct tile_card_button
    {
        std::string label;                 ///< Name as drawn, with " ×N" for a stack above one.
        std::string detail;                ///< The third line: profit / "private" / ETA.
        std::string good;                  ///< The good the stack makes, "" when not shown.
        bool        open  = false;         ///< Internals shown (own, or god view).
        int         count = 1;
        entity_id   first = null_entity;   ///< The member a press selects.
        float       x = -1.0f, y = -1.0f;  ///< Button centre, screen px.
        /// BL-1371: how many lines the NAME column drew, and whether it elided
        /// anyway — the two-line row's own assertion (see `grid_row`).
        int         name_lines  = 0;
        bool        name_elided = false;
        /// BL-1368: the stack row's per-COLUMN explainers, in drawn order.
        std::vector<ui_grid_col> cols;
    };
    /// One row of the expanded card's recipe rows, as drawn.
    struct tile_card_recipe_row
    {
        std::string good;    ///< As drawn: the good's display name.
        std::string id;      ///< The good's id, which the verify staging calls take.
        bool        input = true;
        std::string figure;  ///< As drawn: "-12.0", "+8.0", or a dash for no quarter read.
        std::string shelf;   ///< As drawn; "" on an output or a grid good.
        std::string mark;    ///< "binding" (reported), "short" (estimated) or "".
        std::vector<ui_grid_col> cols; ///< The per-column explainers.
    };
    struct tile_card_readout
    {
        bool        drawn    = false;
        entity_id   tile     = null_entity;
        entity_id   expanded = null_entity; ///< The expanded building, null when the grid shows.
        bool        expanded_player = false;
        bool        charts   = false;       ///< The profit row drew.
        std::string workforce;              ///< The read-only workforce row as drawn ("75%"), "" when not drawn (BL-1322).
        int         count    = 1;           ///< The expanded stack's member count.
        std::string title;                  ///< The expanded header's name + " ×N" as drawn.
        std::string method;                 ///< The production method line, "" when none.
        /// One building per product (Ben, 2026-11-11): the method control's presses as
        /// drawn - each legal step from the stack's method, "Upgrade to ... - N cr" -
        /// empty when the building has only its one method or is not the player's.
        std::vector<std::string> method_steps;
        /// BL-1365: the stack LIST's row height and one text line, as drawn —
        /// so a check can assert the construction grid's "one line a row" rule
        /// on this surface too rather than inferring it from a capture.
        float       row_h  = 0.0f;
        float       line_h = 0.0f;
        std::string net;                    ///< Net per quarter as drawn, "" when not drawn.
        std::string expenses;               ///< Expenses per quarter as drawn.
        int         population = 0;         ///< The province card's header figure, thousands.
        float       province_scroll_max = 0.0f; ///< The province card's OWN window scroll range (must be 0).
        std::string status;                 ///< The expanded card's status line, "" when none.
        bool        recipe_drawn    = false; ///< The recipe rows drew (the player's own, with a recipe or a target).
        bool        recipe_reported = false; ///< They read a quarter's report.
        std::string recipe_heading;          ///< The heading as drawn.
        int         recipe_hover_cards = 0;  ///< Recipe-row cards opened this frame: one, or a row bled.
        std::string recipe_hover_who;        ///< The row (or "heading") whose card opened.
        std::string recipe_hover_text;       ///< That card's text.
        std::vector<tile_card_recipe_row> recipe_rows;
        float       card_scroll_max = 0.0f;  ///< The expanded card's scroll range (the card is laid out to fit).
        /// BL-1368: the EXPANDED site row's per-column explainers (the under-
        /// construction card is one grid row), in drawn order. Empty on a card
        /// whose building is finished, which has no grid row at all.
        std::vector<ui_grid_col> site_cols;
        float       back_x = -1.0f, back_y = -1.0f;         ///< The back control's centre.
        int         province_standing = 0;
        int         province_ceiling  = -1;
        float       capacity_x = -1.0f, capacity_y = -1.0f; ///< The capacity bar's centre.
        float       population_x = -1.0f, population_y = -1.0f; ///< The population figure's centre.
        std::vector<std::string> province_rows;             ///< Resource names, table order.
        /// BL-1727 (labour pool legible): the province card's two labour bars as drawn -
        /// the headline, each segment's label, figure and centre, and the short-staffed
        /// line. `labour_drawn` is false when no pool reading exists (just after a load).
        struct labour_segment
        {
            std::string label;
            std::string figure;   ///< Workers, as drawn ("7.1k").
            float       x = -1.0f, y = -1.0f;
        };
        bool        labour_drawn = false;
        bool        labour_private = false;              ///< A rival's allocation was withheld.
        std::string labour_headline;                     ///< "Labour 12.4k supplied".
        std::vector<labour_segment> labour_supplied;     ///< Bar 1, by population centre.
        std::vector<labour_segment> labour_allocated;    ///< Bar 2, by building type, then idle.
        std::string labour_short;                        ///< The short-staffed line, "" when not drawn.
        std::string labour_hover;                        ///< The hovered segment's tooltip text, "" when none.
        std::vector<tile_card_button> buttons;
        float       preview_w = 0.0f, province_w = 0.0f, tile_w = 0.0f, actions_w = 0.0f, height = 0.0f;
        /// BL-1354: the Logistics section's figures as drawn - what a source here makes,
        /// what this tile's (counted) buildings are granted and need, and how many rival
        /// buildings were left out of the count for visibility. `lp_drawn` is false when
        /// the section did not draw (a building expanded, or no resolve yet).
        bool        lp_drawn         = false;
        float       lp_makes         = 0.0f;
        float       lp_uses          = 0.0f;
        float       lp_need          = 0.0f;
        int         lp_rivals_hidden = 0;
        /// The figure row's capacity cell (Ben, 2026-11-20): non-extraction buildings
        /// standing on the tile, against `non_extraction_stack_cap`.
        int         capacity_used    = 0;
        int         capacity_cap     = 0;
        /// The people cells (Ben, 2026-11-25): the tile's centre's population in
        /// thousands (-1, no centre) and the workers its buildings employ (-1, none).
        int         tile_population_k = -1;
        float       tile_employed     = -1.0f;
    };
    tile_card_readout tile_card;

    /// History ledger: 0=Story (the body's biography), 1=Chain (the generation
    /// charts), 2=Ages (the Era -1 political time-lapse, BL-277), 3=Tectonics
    /// (the plate view, BL-660). BL-211. The names are `history_view_id` in
    /// ui/tile_inspector.hpp — this comment is the mirror, not the source, and
    /// it read "2=Tiles, 3=Ages" against a Tiles view that no longer exists
    /// until 2026-08-30 (NR-713).
    int  history_view = 0;

    /// Ages view: the year currently scrubbed to, and whether playback is
    /// running. VIEW state — not serialised; where the scrubber was parked is a
    /// display detail, not part of the campaign.
    int  ages_year    = 0;
    bool ages_playing = false;
    /// BL-1295: the Ages view FILTERED TO ONE NATION -- set by the nation
    /// selection card's history link (STARTUP.md § The seat). Regions held by
    /// the nation's lineage (ui::nation_lineage) stay lit, every other realm's
    /// dims. null_entity = no filter. VIEW state, not serialised.
    entity_id history_nation_filter = null_entity;

    /// UNREAD. The research panel has no views: hover reads a node and SHIFT +
    /// left click queues it (Ben, 2026-10-10, retiring BL-1276's Inspect/Plan
    /// strip). Kept so `verify.panel_view("tech_tree", n)` in older scripts
    /// stays a harmless write.
    int  tech_tree_view = 0;

    /// The ring's camera: pan offset of the ring's centre from the canvas
    /// centre (screen px) and scroll-wheel zoom, the planetary_pan_x /
    /// planetary_zoom idiom (body_surface_canvas.cpp). View state, not saved.
    float tech_tree_pan_x = 0.0f;
    float tech_tree_pan_y = 0.0f;
    float tech_tree_zoom  = 1.0f;

    /// The node under the cursor and the shared hover card's glance-then-stick
    /// state for it (TOOLTIP.md § The model). -1 = none. View state only.
    int   tech_tree_hover_node  = -1;
    float tech_tree_hover_secs  = 0.0f;
    bool  tech_tree_hover_stuck = false;
    float tech_tree_card_anchor_x = 0.0f, tech_tree_card_anchor_y = 0.0f;
    float tech_tree_card_min_x = 0.0f, tech_tree_card_min_y = 0.0f;
    float tech_tree_card_max_x = 0.0f, tech_tree_card_max_y = 0.0f;

    /// Each node's screen centre as last drawn, (x, y) per `io::dg` index;
    /// empty when the ring is not on screen. Published for the verify API
    /// (`verify.tech_tree_node`), which aims its hover and press at a node by
    /// id rather than re-deriving the ring's layout in Lua.
    std::vector<float> tech_tree_node_screen;

    /// BL-1613: which age's tree the research canvas shows - 0 the Digitisation
    /// ring, 1 the Early Space tree (RESEARCH.md: Quests key the next age). The
    /// switch's two tabs sit top-right of the canvas. The toggle rule holds: a
    /// press on the tab already shown closes the research panel, as re-clicking
    /// an active sub-view tab closes its ledger. View state, not saved.
    int tech_tree_age = 0;
    /// The two tabs' centres as last drawn (x, y per age), for the verify API to
    /// press one through the real hit-test. Empty when the canvas is not on screen.
    std::vector<float> tech_tree_age_tab_screen;
    /// Each Early Space node's screen centre as last drawn, (x, y) per `io::es`
    /// index; empty unless the Early Space tree is on screen.
    std::vector<float> tech_tree_es_node_screen;
    /// Whether the Early Space tree was drawn LOCKED (the gate into space unmet)
    /// on the last frame, and the reason line it showed. For the verify API.
    bool        tech_tree_es_locked = false;
    std::string tech_tree_es_lock_reason;

    /// BL-1590: the Circumplanetary rung's orbital nodes as drawn this frame
    /// (primary view only), and the one hovered — what the screen shows, for
    /// `verify.circum_nodes()` to aim a hover at a node by name.
    struct circum_node_drawn
    {
        std::string name;        ///< "Vother L4", "Rivekhaik high orbit".
        float       x = 0.0f, y = 0.0f; ///< Diamond centre; for a ring, its body's centre.
        float       ring_r = 0.0f;      ///< 0 for a diamond.
        int         capacity = 0;
        int         free     = 0;
        bool        clamped  = false;   ///< A diamond held above the bottom strip.
        /// BL-1809: a ring's drawn lowest point through the camera (a diamond: its centre).
        float       foot_x = 0.0f, foot_y = 0.0f;
        float       head_x = 0.0f, head_y = 0.0f; ///< ... and its highest point
    };
    std::vector<circum_node_drawn> circum_nodes_drawn;
    std::string                    circum_node_hovered; ///< Empty when none.

    /// BL-1590 part 2: each satellite and station as the rung drew it this frame
    /// (primary view only) — what the screen shows, for `verify.circum_assets()`.
    struct circum_asset_drawn
    {
        entity_id   id      = null_entity; ///< A station's is its core's.
        entity_id   owner   = null_entity;
        bool        station = false;
        bool        in_transit = false;
        float       x = 0.0f, y = 0.0f, r = 0.0f;
        std::string node;                  ///< The node it is drawn at.
        bool        storm = false;         ///< BL-1609: the quarter's solar storm strikes it (the bolt draws).
    };
    std::vector<circum_asset_drawn> circum_assets_drawn;
    entity_id                       circum_asset_hovered = null_entity;

    /// BL-1614: each transit segment as the rung drew it this frame (primary view
    /// only) — its asset, both ends and the marker's share, for
    /// `verify.circum_transits()`. What the screen shows; nothing else.
    struct circum_transit_drawn
    {
        entity_id id = null_entity;
        float     x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        float     share = 0.0f;
    };
    std::vector<circum_transit_drawn> circum_transits_drawn;

    /// BL-1609: each fleet mark as the Circumplanetary (and Solar) rung drew it
    /// this frame, primary view only — for `verify.circum_fleets()` /
    /// `verify.solar_fleets()`. What the screen shows; nothing else.
    struct fleet_drawn
    {
        entity_id   lead  = null_entity;
        entity_id   owner = null_entity;
        int         hull  = 0;
        int         count = 0;
        bool        in_transit = false;
        float       x = 0.0f, y = 0.0f, r = 0.0f;
        std::string node;
        float       share = 0.0f;
        int         models = 0; ///< BL-1825: ships drawn as models (0: the glyph mark).
    };
    std::vector<fleet_drawn> circum_fleets_drawn;
    std::vector<fleet_drawn> solar_fleets_drawn;
    entity_id                circum_fleet_hovered = null_entity; ///< The hovered fleet's lead (either rung).

    /// BL-1796 (space lenses rework): how many marks the active lens drew on the
    /// space rung last frame (primary view only; 0 when the lens has no answer
    /// there). A count, for `verify.space_lens()`; nothing else.
    int                      space_lens_marks = 0;

    /// BL-1809 (space views depth): a space rung's camera and bodies as it LAST DREW
    /// them (primary view only) - the camera's tilt at the zoom it drew at, the canvas
    /// centre and short edge, and each body's screen centre, drawn radius, the
    /// player's prospected share and the brightness drawn from it. For
    /// `verify.space_view()` and the engine bed (SOUND.md § The engine bed); only
    /// what the canvas draws.
    struct space_body_drawn
    {
        entity_id   id = null_entity;
        std::string name;
        float       x = 0.0f, y = 0.0f, r = 0.0f;
        float       share = 0.0f;
        float       brightness = 1.0f;
    };
    struct space_view_drawn
    {
        bool  drawn = false;     ///< Drawn as the primary view last frame.
        float zoom = 1.0f, tilt_deg = 0.0f;
        float cx = 0.0f, cy = 0.0f, min_dim = 1.0f;
        /// BL-1823: the rung's zoom ceiling, and the zoom past which it is close (ships
        /// draw as models, BL-1825; the engine bed is heard, BL-1824).
        float zoom_max = 1.0f, close_zoom = 1.0f;
        float cam_dist = 1000.0f; ///< The camera's eye distance (a verify centring rebuilds it).
        std::vector<space_body_drawn> bodies;
    };
    space_view_drawn solar_view_drawn;
    space_view_drawn circum_view_drawn;

    /// BL-1609: each node's debris mark as drawn (`verify.circum_debris()`).
    struct debris_drawn
    {
        std::string node;
        float       level = 0.0f;
        float       x = 0.0f, y = 0.0f;
    };
    std::vector<debris_drawn> circum_debris_drawn;

    /// BL-1609: the space-unit card and the Design tab's Space theatre.
    space_fleet_ui_state fleet;
    /// BL-1799: the space design canvas.
    space_designer_state space_designer;

    /// BL-1610: the two-step survey mask as the Planetary canvas LAST DREW it —
    /// how many tiles took the mapped-not-prospected wash this frame, and how many
    /// goods the Resource lens's key offered (-1 before it first drew). Published
    /// for the verify API; nothing reads it back.
    struct prospect_drawn_state
    {
        int washed   = 0;
        int key_rows = -1;
    };
    prospect_drawn_state prospect_drawn;

    /// Research-queue presses from the panel (queue a node, remove the last,
    /// clear), applied by `app::render` through `apply_corp_command` — the
    /// panel holds a const world. Drained in order each frame.
    std::vector<corp_command> pending_research_commands;

    /// The last research press's outcome, shown under the queue: the refusal
    /// reason when a press was refused ("Mass Surveillance is closed: its pair,
    /// Mass Television, is queued"), or what a press queued.
    std::string research_message;

    // --- drill-through disclosure (BL-214, revised BL-265) ---
    // The one idiom every dense surface obeys. BL-214's model was BINARY — folded, or
    // a full-WINDOW overlay — and this comment used to reason from it: because expanded
    // IS an overlay, only one thing can be expanded, so a single target suffices.
    //
    // BL-265 split that into TWO controls and the reasoning no longer holds as one rule:
    //   * the TAKEOVER is still single-target, and for the original reason — it owns one
    //     rectangle (now the CANVAS, not the window), so opening a second replaces the
    //     first. That is what this member tracks.
    //   * IN-PLACE expansion is a SET, not a target (fold_state::in_place). A surface
    //     that grows where it sits does not displace its siblings, and a single-target
    //     in-place expander would make an accordion unbuildable.
    // A canvas-bounded takeover may therefore coexist with an open ledger column, which
    // is intended rather than a leak.
    //
    // VIEW state — not serialised, and deliberately not remembered: which card was last
    // open is a display preference, not something to restore. See ui/detail_level.hpp.
    fold_state expanded{};

    /// One-shot latch: has the building-management view seeded its default open
    /// section yet (BL-229)? Production rests OPEN, which is the answer to variant C's
    /// own objection — the control a player touches constantly should not start behind
    /// a click. It is a LATCH rather than a per-frame default so that folding Production
    /// away STAYS folded; re-defaulting every frame would make the section unclosable.
    /// VIEW state, not serialised, like everything else here.
    bool building_section_seeded = false;

    /// Which row of the expanded Corporation-dashboard roll-up is drilled into
    /// (BL-248); -1 = the roll-up itself. One index is enough because only one card
    /// can be expanded at a time, and a drill can only be reached from inside an
    /// expanded card. Cleared whenever a card folds.
    int        corp_rollup_drill = -1;


    /// Within the History ledger's Chain view, which chain round's stages are
    /// listed (0..chain_round_count-1). Held here rather than as a function-local
    /// static so a verify script can park the ledger on a given round.
    int  history_round = 0;

    // --- application / escape menu (BL-070, BL-1519) ---
    // The full-canvas session menu: Save, Options, Exit to Menu, Exit Game. Opened by
    // the gear in the time panel and by Esc; confirm_exit_pending arms the unsaved
    // progress warning before either exit acts. Drawn in app::render, which owns the
    // quit flag, the sim pause and the session teardown. See docs/ui/MENU.md
    // § Application / system menu.
    bool show_system_menu     = false; ///< Whether the escape menu is open.
    bool confirm_exit_pending = false; ///< The unsaved-progress warning is up.
    bool confirm_exit_to_menu = false; ///< ...for Exit to Menu (true) or Exit Game (false).

    /// The menu's presses as drawn this frame, so a check presses the real control
    /// through verify.click. Verify-only reader; x < 0 means not drawn this frame.
    enum escape_press { esc_save, esc_options, esc_exit_menu, esc_exit_game,
                        esc_warn_confirm, esc_warn_cancel, esc_gear, esc_main_load,
                        esc_main_quick_start, esc_press_count };
    struct { float x = -1.0f, y = -1.0f; } escape_drawn[esc_press_count];
    float escape_gear_w = 0.0f, escape_gear_h = 0.0f; ///< The time panel's gear, which the menu redraws in place.
    // Naming a save on the escape menu (Ben, 2026-11-09; MENU.md). A press of Save
    // opens the form; its Save and overwrite presses read esc_save and esc_warn_*.
    bool save_form_open          = false;
    bool save_form_focus         = false; ///< Put the keyboard in the name field this frame.
    bool save_overwrite_pending  = false; ///< The typed name exists: asking first.
    bool save_failed             = false; ///< The last write did not land.
    char save_name[65]           = {};    ///< Holds save_name_max_len and its terminator.

    // --- frame-budget HUD (BL-249) ---
    // The v0.1.0 quality audit's frame-time instrument, toggled by F11 (app.cpp
    // handle_key_down) and by its own close button. An AUDIT INSTRUMENT, not shipped
    // chrome: it starts closed, so every golden capture renders without it. Lives
    // here rather than as an app member so the toggle sits with the other show_*
    // flags — and so a verify script can park it open. See ui/frame_stats.hpp.
    bool show_frame_hud = false; ///< Whether the frame-budget HUD is drawn.

    /// Per-frame list of on-canvas markers (buildings, market centres). Cleared at
    /// the top of body_surface_canvas each frame and rebuilt during the draw pass
    /// so click/hover handling can hit-test in priority order. See marker_hit_zone.
    std::vector<marker_hit_zone> marker_hit_zones;
    std::vector<unit_glide> unit_glides; ///< BL-1507: this frame's marching counters.
    float view_sy = 1.0f; ///< the 3D camera's vertical scale at the view centre (screen px per flat px), for verify aiming

    /// Per-frame list of on-canvas STRUCTURE boundaries (national borders today).
    /// Cleared and rebuilt with `marker_hit_zones`, and hit-tested after it: a
    /// marker is a specific thing the player aimed at, a boundary is a region.
    /// See structure_hit_zone.
    std::vector<structure_hit_zone> structure_hit_zones;

    /// BL-603 — the STRUCTURE under the pointer, as the active lens defines it.
    ///
    /// Ben, 2026-08-24: "When a lens reveals any large structure, the selection
    /// should pivot to the entire structure, and no longer provinces. So for the
    /// market lens, the entire market gets highlighted on mouse over, and clicking
    /// opens up our market ledger for that market."
    ///
    /// This is the AREA counterpart to `structure_hit_zones`, which resolves a
    /// structure by its BOUNDARY (the national border band). A catchment has no
    /// boundary the player aims at — they aim at ground inside it — so the lens
    /// answers "which structure is this tile part of?" instead.
    ///
    /// Written by the canvas AFTER its tile loop, so the highlight it feeds is one
    /// frame behind, exactly as `hovered_province` already is and for the same
    /// reason: the loop must know the answer before it has drawn the tile that
    /// produces it. Invisible at any frame rate the canvas runs at.
    entity_id      hovered_structure      = null_entity;
    structure_kind hovered_structure_kind = structure_kind::none;

    /// Building-placement interaction state (Layer 4 UI groundwork scaffold). See construction_state.
    construction_state construction;

    /// Pending survey dispatch (BL-067). The Selection-panel Survey button sets this
    /// to the body to survey; app::render executes dispatch_survey() and clears it,
    /// mirroring the construction request seam. Keeps the survey mutation in app while
    /// the UI surfaces hold a const world. null_entity = nothing pending.
    entity_id pending_survey_dispatch = null_entity;

    /// Pending ledger commands (BL-293; the trade presses since BL-1269 —
    /// `set_trade`, `clear_trade`, `set_trade_reserve`). What lives here is the
    /// REQUEST, for the reason `pending_survey_dispatch` above lives here — the
    /// ledgers do not mutate the world, so they enqueue and `app::render` applies.
    ///
    /// Applied through `apply_corp_command`, the same seam the rival-corp AI
    /// drives, so the player's press and the AI's command are the same code path
    /// by construction rather than by two implementations agreeing. A queue rather
    /// than a single slot because a frame can carry more than one press (add an
    /// order, remove another); drained in order each frame.
    std::vector<corp_command> pending_order_commands;

    /// BL-1269: the seam's answer to the last TRADE press (`set_trade`,
    /// `clear_trade`, `set_trade_reserve`), written by `app::render` when it drains
    /// `pending_order_commands` and shown under the Trades tab's form. A refusal
    /// mutates nothing, so the player is told why. Empty = nothing to say.
    std::string trade_message;

    /// BL-1269: an explicit request to aim the Market ledger at this market (the
    /// market Selection card's Trades door). Consumed by the ledger's next draw;
    /// unlike following `selected_entity`, it fires even when the selection has
    /// not changed since the ledger last looked. null_entity = no request.
    entity_id market_ledger_focus = null_entity;

    /// BL-323 S2b: the logistics-reach budget the UI must filter on, mirrored here
    /// from `recipe_registry::construction().max_logistics_reach` at load time.
    ///
    /// Carried on ui_state rather than threaded through every draw signature for a
    /// specific reason: the placement surfaces disagree about what they hold — the
    /// canvas and the construction ledger take a `const world&` plus a registry,
    /// while `draw_tile_selection` takes a mutable world and no registry. One
    /// mirrored float lets all of them apply the SAME rule the authoritative gate
    /// applies, which is the point: a tile offered and then refused at commit reads
    /// as a broken build rather than a rule. Negative disables, as everywhere else.
    float max_logistics_reach = -1.0f;

    // --- solar system canvas view (primary only; the minimap always shows the
    // default framing) ---
    float solar_zoom  = 1.0f; ///< Scroll-wheel zoom factor. 1.0 = default auto-fit framing.
    float solar_pan_x = 0.0f; ///< Pan offset of the system centre from the canvas centre, screen px.
    float solar_pan_y = 0.0f; ///< Pan offset of the system centre from the canvas centre, screen px.

    // --- circumplanetary canvas view (primary only; the minimap always shows
    // the default framing) ---
    float circum_zoom  = 1.0f; ///< Scroll-wheel zoom factor. 1.0 = default auto-fit framing.
    float circum_pan_x = 0.0f; ///< Pan offset of the anchor centre from the canvas centre, screen px.
    float circum_pan_y = 0.0f; ///< Pan offset of the anchor centre from the canvas centre, screen px.

    // --- planetary canvas view (primary only; the minimap always shows the
    // default framing) ---
    float planetary_zoom  = 4.0f / 3.0f; ///< Scroll-wheel zoom factor. 4/3 shows 3/4 of the grid height on load.
    float planetary_pan_x = 0.0f; ///< Pan offset of the grid centre from the canvas centre, screen px.
    float planetary_pan_y = 0.0f; ///< Pan offset of the grid centre from the canvas centre, screen px.

    // --- intra-body vision model (BL-151/152/154) ---
    // The Planetary canvas reads three vision layers, all derived VIEW state — never
    // serialised, never fed back into the simulation, so world/* stays deterministic.
    // Refreshed each frame by ui::update_body_vision for the active body.

    /// Permanently-lit tiles: radius-2 pockets around the player's own building tiles
    /// (your installations are always visible) + 3-wide corridors from the corp centre
    /// of operation to each market centre the player operates in. Rendered at full
    /// vision (no fade).
    std::unordered_set<entity_id> permanent_vision;

    /// A live player intra-body convoy, for the render-time moving beam. The path is
    /// the convoy's tile route in travel order (src→dst); progress/speed drive a head
    /// that interpolates smoothly along it between econ steps, with a tail that lags
    /// and dims one econ tick's travel behind the head.
    struct convoy_beam { std::vector<entity_id> path; float progress = 0.0f; float speed = 0.0f;
                         std::vector<float> at; /* BL-1195: the lane's clock (convoy_route::at) */ };
    std::vector<convoy_beam> convoy_beams;

    /// THE CONVOYS THE CANVAS DRAWS (BL-1506; SELECTION.md § The convoy element). Every
    /// convoy with a lane on the active body, rebuilt beside `convoy_beams`, because the
    /// lane read needs the mutable world's path cache and the const draw has neither. The
    /// draw pass decides which of a rival's the fog shows. View state only.
    struct convoy_marker
    {
        std::uint32_t          id    = 0;
        entity_id              owner = null_entity;
        bool                   mine  = false;
        float                  progress = 0.0f;
        float                  speed    = 0.0f; ///< 0 while held: a held convoy stands still.
        std::vector<entity_id> path;
        std::vector<float>     at;              ///< The lane's clock (convoy_route::at).
    };
    std::vector<convoy_marker> convoy_markers;
    /// One marker as last drawn: the convoy a press on it selects (a repeat press walks to
    /// the next on that tile), the ground-space hit circle, its screen point, and how many
    /// share the tile.
    struct convoy_zone
    {
        std::uint32_t id = 0;
        ImVec2        centre{};
        float         radius = 0.0f;
        float         x = 0.0f, y = 0.0f;
        int           count = 1;
        bool          mine  = false;
        ImVec2        box_min{}, box_max{}; ///< The box holding glyph and count; empty with no count drawn.
        bool          stands = false;       ///< Upright on the 3D ground: asked as marker_hit_zone::stands.
        ImVec2        shift{};
    };
    std::vector<convoy_zone> convoy_zones;
    std::uint32_t hovered_convoy = 0; ///< The convoy the pointer's marker names; 0 none.

    // --- Throughput lens: this frame's active-LP anchor pools (BL-598) ---
    // LOGISTICS.md § Logistic Points: LP is a per-tick RATE, never a stock. These
    // three fields are DERIVED VIEW STATE with exactly the same standing as
    // permanent_vision above — recomputed from scratch every frame by
    // ui::update_body_throughput (which needs a non-const world, so the const draw
    // cannot do it), never serialised, never entering state_hash, never read back
    // by the simulation. Nothing here crosses a tick boundary as game state: it is
    // a photograph of this tick's rate, retaken each frame.
    //
    /// The active body's supply anchors and their active LP for this tick, SORTED
    /// ASCENDING BY TILE ID. Sorted rather than hashed for two reasons: the draw
    /// does a lower_bound per visible tile, and the reductions below are float
    /// sums, which are order-dependent — an unordered_map's iteration order would
    /// make the number in the legend depend on the hash layout.
    struct lp_anchor { entity_id tile = null_entity; float lp = 0.0f; };
    std::vector<lp_anchor> lp_anchors;
    float lp_anchor_total = 0.0f; ///< Σ lp over lp_anchors, summed in tile-id order.
    float lp_anchor_max   = 0.0f; ///< Largest single anchor's lp; the anchor-mark ramp's ceiling.

    /// Largest FINITE reach cost on the active body — the denominator the lens's
    /// field ramp normalises against, so the shading is body-relative rather than
    /// calibrated to an absolute cost nobody can read. 0 when no field exists.
    float lp_reach_max = 0.0f;

    /// The 90th percentile of the same field, and the ramp's actual denominator
    /// (`throughput_field_census`, 2026-08-28). `lp_reach_max` stays because the
    /// legend still reports the body's true worst case — but normalising the
    /// COLOUR against it spends half the ramp on the far decile, which holds a
    /// tenth of the tiles. Zero when the field is absent; the ramp falls back to
    /// the max, which is the pre-2026-08-28 behaviour rather than a blank map.
    float lp_reach_p90 = 0.0f;

    // --- BL-1353: the lens shows the POINTS, for the player's own nation ---------
    // Ben, 2026-10-16: "give a number to each tile, so we can see exactly how many
    // points we have. The lens should also be player facing, so we can see only the
    // player's home nation's road network and points."
    //
    // LENSES.md argued a per-tile points figure could not vary, because every anchor
    // made the same authored rate and every tile had a finite reach cost. BL-1309
    // overtook that: points are made by hubs, stations and ports, they fade with
    // distance along their own network. ABSOLUTE POINTS, NOT A SHARE (Ben,
    // 2026-10-24: "the logistics lens should show absolute numbers rather than a
    // percentage. It should also show both the amount generated, and the amount
    // consumed"). So the field below is the LOGISTIC POINTS REACHING each tile from
    // its nation's qualifying sources (`lp_points_reaching`), and the number drawn on
    // a tile is that figure in LP/tick.
    //
    /// LP/tick reaching each cell of the active body, row-major (y * gw + x), for the
    /// PLAYER'S OWN NATION's ground only; -1 means "not this nation's" and is drawn as
    /// bare ground. Empty when the lens is off. Derived view state on the same footing
    /// as the anchors above: rebuilt from the tick's own resolve, never serialised,
    /// never in state_hash, never read back by the simulation.
    std::vector<float> lp_reaching;
    int lp_reaching_gw = 0, lp_reaching_gh = 0;
    /// BL-1732 (Ben, 2026-11-22): the Logistics lens's NETWORK VIEW, the toggle in its key.
    /// 0 Both (the view every arming opens on), 1 Rail - rail legs and stations, 2 Road -
    /// roads and depots. Sea legs and ports show in all three. Each view's links carry
    /// that network's OWN figures, not the summed tile. View state only.
    std::uint8_t lp_network_view = 0;
    bool         lp_view_was_armed = false; ///< Last frame's lens state: arming resets the view.
    ImVec2       lp_view_press[3] = {};     ///< Each segment's press centre, screen px (verify read).

    // --- The Logistics lens's TWO NUMBERS per tile (Ben, 2026-10-24) -------------
    // Same raster and footing as `lp_reaching` (-1 = not the player nation's ground).
    // SUPPLIED over REQUESTED, both LP/tick. On a ROAD tile they are the routed flow
    // through it (`lp_route_flow`: what the chain could deliver there - each source
    // whose walk crosses the road, once, its points x its reach - over every request
    // whose route to the capital crosses it) and the pair colours the road;
    // on any other tile they are the points reaching it and its own buildings' need.
    std::vector<float> lp_supplied;
    std::vector<float> lp_requested;
    /// What LINK of the player's chain the cell is (Ben, 2026-10-25: "a lens that shows
    /// each chain link"): 0 none, 1 the player's ROAD tile, 2 a RAIL leg's track, 3 a
    /// SEA leg's water (LENSES.md § Logistics lens, "Every link of the chain").
    std::vector<std::uint8_t> lp_on_road;
    std::vector<float> lp_granted; ///< on a link: what its routed requests were granted (-1 elsewhere)
    /// REACH, KEPT APART FROM TRAFFIC (Ben, 2026-10-25): per cell, 0 = off the chain (no
    /// connected source reaches it - `lp_route_to`'s `reached`), 1 = CONNECTED, IDLE (on
    /// the chain, no routed request crosses it), 2 = carrying a routed request. Read
    /// only where `lp_on_road` names a link.
    std::vector<std::uint8_t> lp_chain;
    /// Every rail-track cell of the active body (1), so the lens can draw the line the
    /// bake no longer paints under it (RENDERING.md § Roads and sea lanes).
    std::vector<std::uint8_t> lp_track;
    /// One rail or sea LEG of the player's chain, as raster cells, for the lens's stroke
    /// along it (the per-cell figures above carry its numbers). Plain fields so this
    /// header does not pull in the resolver.
    struct lp_leg_view
    {
        std::uint8_t     network = 1;  ///< 1 rail, 2 sea (lp_network as an int)
        std::uint8_t     chain   = 1;  ///< 1 connected idle, 2 carrying
        std::vector<int> cells;        ///< raster indices, end to end
        float            requested = 0.0f, granted = 0.0f, available = 0.0f;
    };
    std::vector<lp_leg_view> lp_legs;
    /// Which NETWORKS a link cell carries, as bits (1 road, 2 rail leg, 4 sea leg). A
    /// cell with more than one is ONE tile of the lens all the same (Ben, 2026-10-26:
    /// "one colour per tile, showing both networks added together"): its supplied and
    /// requested above are the networks' sum, and it is drawn in the one colour.
    std::vector<std::uint8_t> lp_links;
    /// The census of those combined cells for the verify hook (counts and totals only):
    /// how many, their figures, and the road's and the legs' parts of them.
    int    lp_both_cells = 0, lp_both_added = 0;
    double lp_both_supplied = 0.0, lp_both_requested = 0.0;
    double lp_both_road_supplied = 0.0, lp_both_road_requested = 0.0;
    double lp_both_leg_supplied = 0.0, lp_both_leg_requested = 0.0;
    /// What the leg pass drew last frame: the cells it stroked, each in its tile's colour.
    int    lp_leg_cells_drawn = 0;
    int    lp_leg_pieces_drawn = 0; ///< BL-1730: route pieces the leg pass stroked along the paint (a count)
    /// BL-1456 (Ben, 2026-10-29; LENSES.md § Logistics lens, "A unit off the road is
    /// joined to it by a dashed line"): one dash per player unit standing off its
    /// network - raster cells of the road tile its supply is paid at (or, past its 8
    /// tiles, the nearest road its network reaches within a 32-step display search) and
    /// of the unit; `t` its granted share, LINEARLY (Ben, 2026-10-29: 1 green, 0.5
    /// yellow, 0 red); `red` past its roads, drawn in the short PAST-ITS-ROADS rhythm.
    /// `forecast`: the unit has moved off the road its last resolve paid at, so `t` is
    /// the cover at the road it would be paid at now. A photograph, never fed back.
    struct lp_dash_view
    {
        entity_id unit      = null_entity;
        int       road_cell = -1;
        int       unit_cell = -1;
        float     t         = 1.0f;
        bool      red       = false;
        bool      forecast  = false;
        int       drawn     = 0; ///< wrap copies the canvas stroked last frame
    };
    std::vector<lp_dash_view> lp_dashes;
    /// What the dash pass stroked last frame (one per visible wrap copy), and of them red.
    int    lp_dashes_drawn = 0, lp_dashes_red_drawn = 0;

    /// THE CAPITAL STAR (Ben, 2026-10-25): how many stars the Planetary canvas drew
    /// last frame (one per visible wrap copy), and whether the player's own was among
    /// them - "the mark was drawn", for the verify hook, not a second copy of the list.
    int  capital_stars_drawn  = 0;
    bool capital_star_player  = false;

    /// The player nation's own figures for the key, all in LP/tick: what its connected
    /// sources GENERATED (the pool), how many sources made it, and what its buildings
    /// CONSUMED - production's grants, the units' supply grants and what shipments drew -
    /// beside what production asked for. The numbers a player can act on - everything
    /// else on the body is somebody else's business.
    float lp_player_pool     = 0.0f; ///< generated this tick
    float lp_player_claim    = 0.0f; ///< production's claim (need x cover)
    float lp_player_need     = 0.0f; ///< production's need at its run, cover aside
    float lp_player_prod     = 0.0f; ///< consumed by production (granted)
    float lp_player_supply   = 0.0f; ///< consumed by units' supply (granted, BL-1445)
    float lp_player_shipping = 0.0f; ///< consumed by shipments (drawn)
    int   lp_player_sources  = 0;
    bool  lp_player_known    = false; ///< false when the player has no nation to show

    /// BL-1353: the WHY behind the hovered tile's figure, for the Throughput ground
    /// card (SELECTION.md: Throughput takes a hover read, and still no selection).
    /// Computed each frame by update_body_throughput off its own coverage memo - the
    /// card cannot, since it holds a const world - and cleared off the lens.
    /// `lp_hover_network` is an lp_network as an int (0 road, 1 rail, 2 sea), kept
    /// plain so this header does not pull in the resolver.
    entity_id lp_hover_tile     = null_entity;
    float     lp_hover_reaching = 0.0f; ///< LP/tick reaching the tile (lp_points_reaching)
    int       lp_hover_sources  = 0;    ///< how many sources that came from
    float     lp_hover_consumed = 0.0f; ///< LP/tick the tile's buildings were granted
    float     lp_hover_need     = 0.0f; ///< LP/tick those buildings need at their run
    int       lp_hover_consumers = 0;   ///< producing buildings on the tile
    bool      lp_hover_reached  = false;
    int       lp_hover_network  = 0;
    float     lp_hover_distance = 0.0f;
    int       lp_hover_used     = 0;     ///< BL-1356: sources the cover was topped up from
    bool      lp_hover_blocked  = false; ///< BL-1356: a source reaches here but has no chain to the capital
    bool      lp_hover_no_port  = false; ///< BL-1522: a shelf tile with no own port in reach (lp_coverage_why::no_port)
    float     lp_hover_supplied  = 0.0f;  ///< the tile's SUPPLIED figure (lp_supplied's cell)
    float     lp_hover_requested = 0.0f;  ///< the tile's REQUESTED figure (lp_requested's cell)
    bool      lp_hover_road      = false; ///< the pair is a link's routed flow, not the tile's own
    float     lp_hover_granted   = 0.0f;  ///< on a link: what the routed requests were granted
    int       lp_hover_link      = 0;     ///< lp_on_road's kind under the pointer (0 none, 1 road, 2 rail, 3 sea)
    int       lp_hover_links     = 0;     ///< lp_links's bits under the pointer (1 road, 2 rail, 4 sea)
    int       lp_hover_chain     = 0;     ///< lp_chain's state under the pointer (0 off, 1 idle, 2 carrying)

    double sim_now_days = 0.0; ///< Latest continuous sim time (elapsed days); the beam-motion clock.

    // --- hover-card state (BL-060) ---
    entity_id hovered_entity = null_entity; ///< Entity the cursor rested on last frame; used to detect stable hover.
    float     hover_seconds  = 0.0f;        ///< Seconds of stable hover over hovered_entity; resets on entity change. Governs the transient glance (draw_hover_card).

    /// Advance hover (and any future dwell clock) by a fixed 1/60 s per frame
    /// instead of the wall-clock delta. Set only by `--verify`, whose golden
    /// captures step whole presentation frames: real deltas there carry vsync
    /// jitter, which would make a seconds-based threshold land nondeterministically.
    bool fixed_frame_clock = false;

    // --- hover card (BL-228/230, retires BL-200 dwell-to-open) ---
    // Hovering no longer OPENS anything. The card has two phases: a GLANCE that
    // appears after kHoverAppearDelaySec and still tracks the live cursor, then a
    // STUCK freeze after kHoverStickDelaySec that stops following the pointer and
    // stays put until the cursor leaves its bounds — so the player can read a
    // long line to its end without the card sliding away. Opening the
    // Selection band is the click's job alone — one gesture, one meaning.
    entity_id hover_card_entity = null_entity;   ///< Subject of the card (glance or stuck); null_entity = no card up.
    bool      hover_card_stuck  = false;         ///< false = glance (tracks cursor); true = frozen (dismiss-by-leaving-rect).
    ImVec2    hover_card_anchor { -1.0f, -1.0f }; ///< Draw position: live cursor while glancing, frozen once stuck.
    ImVec2    hover_card_min    { 0.0f, 0.0f };   ///< Last drawn card rect (screen px) — hit-tested next frame to decide dismissal.
    ImVec2    hover_card_max    { 0.0f, 0.0f };


    // --- application-driven mouse (BL-061) ---
    // Canvases read this instead of ImGui::GetIO().MousePos so the cursor
    // position can be suppressed or overridden by the verify harness.
    // In the live app, render() copies the real OS cursor each frame (active=true).
    // In --verify, active defaults to false (hover suppressed); a script opts in
    // with verify.mouse(x,y) or verify.hover_tile(col,row).
    struct { float x = 0.f; float y = 0.f; bool active = false; } mouse;

    // --- pending centre request (verify harness) ---
    // verify.center_tile() sets these; the Planetary canvas consumes them on its
    // next draw, where the exact grid transform is known, and computes the pan that
    // centres the tile. This keeps the pan-centring math in one place (the canvas)
    // rather than replicated in Lua. See body_surface_canvas.cpp.
    bool planetary_center_pending = false; ///< True when a centre-on-tile request is waiting to be consumed.
    int  planetary_center_col     = 0;     ///< Grid column to centre; valid only while planetary_center_pending.
    int  planetary_center_row     = 0;     ///< Grid row to centre; valid only while planetary_center_pending.

    /// Screen position (px) the last CONSUMED centre-on-tile request placed that
    /// tile's centre at — written by the Planetary canvas at the moment it applies
    /// the pan, read by the verify harness's click injection (BL-521) so a scripted
    /// click can land on a KNOWN tile without re-deriving the canvas transform in
    /// Lua. Presentation-only feedback, never serialised. {-1,-1} = never resolved.
    ImVec2 planetary_center_screen { -1.0f, -1.0f };
};
