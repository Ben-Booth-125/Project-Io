#pragma once

#include "components.hpp"
#include "campaign_battle.hpp" // active_battle (BL-467 battle state, below)
#include "corp_command.hpp" // corp_decision_ring (BL-202 strategic decision log)
#include "era_band.hpp"     // era_band (BL-1101: the world's own recipe band, below)
#include "faithful_unordered_map.hpp" // every unordered store below (BL-1034: copies tick as their source)
#include "fronts.hpp"       // front_cache (BL-1427 fronts, below)
#include "law.hpp"          // law (BL-343 enacted-law list, below)
#include "nation_deeds.hpp" // nation_deed_record (BL-1968)
#include "nation_tech.hpp"  // nation_tech_state (BL-1273: the nation holds technology, below)
#include "nation_budget.hpp" // nation_budget (Sprint N3 T2: the persistent weight map, below)
#include "province.hpp"     // province_partition (BL-466 province partition, below)
#include "sentiment.hpp"    // sentiment_table (BL-545 relational substrate, below)
#include "space_assets.hpp" // space_asset (BL-1327: nations' space assets, below)
#include "stations.hpp"     // space_station, station_template (BL-1583, below)
#include "space_command.hpp" // the near-space command seam (BL-1588)
#include "space_units.hpp"  // space_unit, space_design (BL-1594/BL-1595, below)
#include "space_battle.hpp" // space_battle (BL-1597, below)
#include "space_convoy.hpp" // space_haul (BL-1596, below)
#include "rocket_trade.hpp" // rocket_flight, rocket_order (BL-1920, below)
#include "orbital_node.hpp" // orbital_node (BL-1598 space_debris, below)
#include "space_bombard.hpp" // space_bombard_order (BL-1599, below)
#include "offworld_base.hpp" // offworld_base (BL-1601, below)
#include "space_firsts.hpp"  // space_first_record (BL-1606, below)
#include "war.hpp"          // war_record, peace_offer (BL-1459/BL-1428 wars, below)

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

struct settlement_state; // settlement.hpp — held by pointer below, never by value
struct import_makers;    // import_rule.hpp — the goods each body makes (BL-1921)
struct lp_route_shared;  // lp_bill.hpp — the Logistic Point bill's derived route caches (BL-1843)

/// A DERIVED CACHE a world holds that a COPY of the world starts WITHOUT (BL-1843 fix
/// round). Copying a world copies its state; a cache keyed on that state's counters could
/// otherwise be shared by two worlds that then diverge with equal counters. A copy starts
/// empty and rebuilds on first read; a move carries the cache with the state it was built
/// from. Never serialised, never hashed.
struct nation_touch_cache; // war.cpp
template <class T>
struct world_derived_slot
{
    std::shared_ptr<T> p;
    world_derived_slot() = default;
    world_derived_slot(const world_derived_slot&) noexcept {}
    world_derived_slot& operator=(const world_derived_slot&) noexcept { p.reset(); return *this; }
    world_derived_slot(world_derived_slot&&) noexcept = default;
    world_derived_slot& operator=(world_derived_slot&&) noexcept = default;
};

/// The system's single asteroid belt — a band between two orbital radii. The
/// belt is not a body (it owns no entity); it is rendered as a thick, translucent
/// textured ring on the Solar canvas, with notable asteroids sitting within it as
/// separate, selectable body entities drawn over the band. A system with no belt
/// has outer_radius_au <= inner_radius_au.
struct asteroid_belt
{
    float inner_radius_au = 0.0f; ///< Inner edge of the band, AU from the star.
    float outer_radius_au = 0.0f; ///< Outer edge of the band, AU from the star.

    /// Whether the system has a belt to draw.
    /// @return True when the band has positive width.
    bool present() const { return outer_radius_au > inner_radius_au && outer_radius_au > 0.0f; }
};

/// BL-1222 (trade-flow lens) — why the player's surplus of a good did not go to a
/// market short of it: the corporation dispatcher's own rules, worst first, so a
/// larger value is CLOSER to sending (LENSES.md § Trade-flow lens). `sent` is not a
/// refusal: some player source shipped the good there this pass.
enum class trade_refusal : std::uint8_t
{
    /// BL-1418: the destination market's nation embargoes the shipper (RELATIONS.md
    /// § 3). The worst class: no price, route or room would let the cargo land.
    embargoed = 0,
    no_lane,     ///< Another body, and no leg off this one is viable.
    gate,        ///< The destination's price does not clear the margin over the source's.
    no_route,    ///< Same body, and no viable leg reaches it.
    front_closed, ///< BL-1505: same body, and every leg crosses a front the shipper is at war across.
    costly,      ///< Routed, but the haul eats the margin.
    no_propellant, ///< Retired (BL-1923): no trade crosses space here. The slot is kept.
    no_room,     ///< Clears the margin, but cannot absorb more at the landed cost.
    no_funds,    ///< The rule would send, but the corporation cannot pay for the convoy.
    room,        ///< The rule would send; held by one-destination-per-pass or the LP cap.
    sent,        ///< Shipped this pass.
};

/// One player shipment, recorded by `dispatch_convoys` for the Trade-flow lens.
struct trade_flow_shipment
{
    entity_id     source = null_entity; ///< The pool key the cargo left (a market, or a body-level pool).
    entity_id     dest   = null_entity; ///< The destination market.
    std::uint16_t good   = 0;           ///< resource_type index.
    float         units  = 0.0f;        ///< What was actually sent (after any LP trim).
    float         price_d = 0.0f;       ///< The destination price the dispatcher netted against its haul.
    /// THE ROUTE IT WAS PRICED ON (Ben, 2026-10-26: the lens draws a flow over the network
    /// it actually rides). The priced leg's waypoints, exactly as `commit_trade_shipment`
    /// copies them onto the convoy (`convoy_leg`), so `convoy_route_tiles` reads this
    /// shipment's tiles as it reads the convoy's. Write-only for the sim, like the rest.
    convoy_mode   mode        = convoy_mode::land;
    entity_id     origin_tile = null_entity;
    entity_id     port_a      = null_entity;
    entity_id     port_b      = null_entity;
    entity_id     station_a   = null_entity;
    entity_id     station_b   = null_entity;
};

/// One dispatcher pass's player record: shipments, and the best class per
/// (destination market, good) over the player's surplus sources, for markets short
/// of the good (last clear's demand above its supply).
struct trade_flow_pass
{
    /// The corporation this pass was taken for (the player at the time). The lens
    /// draws only passes whose corp is the one the player holds NOW, so a seat
    /// change never shows the corporation left behind (LENSES.md § Trade-flow lens).
    entity_id corp = null_entity;
    std::vector<trade_flow_shipment> shipments;
    std::map<std::pair<entity_id, std::uint16_t>, trade_refusal> best;
};

/// BL-1882 (MP_PER_SEAT_VIEWS; MULTIPLAYER_PRINCIPLES.md § Preserve now 5 and 6): what ONE
/// SEAT PAST THE FIRST has seen - the stores that were one per world and written by every
/// seat. Keyed by the seat's nation in `world::seat_views`. THE FIRST SEAT'S SLOT IS WHERE IT
/// ALWAYS WAS (`body_component::survey`, `world::body_last_glimpse_tick`,
/// `world::ships_found_by_player`, `world::player_trade_flow`), so a one-seat world holds no
/// entry here and hashes, saves and plays exactly as before the seat set. Read and written
/// only through the accessors below (`seat_survey_of`, `seat_glimpse_ticks`,
/// `seat_ships_found`, `seat_trade_flow`), which route the first seat to its old slot.
struct seat_view
{
    /// The seat's geographic fog mirror, body -> state (the first seat's is
    /// `body_component::survey`). An absent body reads as campaign start would seed it
    /// (`seat_survey_default`). SAVED (v114) and HASHED.
    std::map<entity_id, survey_state> survey;
    /// The seat's proximity-glimpse stamps, body -> day tick (the first seat's is
    /// `world::body_last_glimpse_tick`). SAVED (v114) and HASHED.
    std::map<entity_id, int> glimpse_tick;
    /// The other nations' ships the seat's side found on the last sea day (the first
    /// seat's is `world::ships_found_by_player`). UI only, rewritten each sea day: neither
    /// saved nor hashed, exactly as the first seat's.
    std::set<entity_id> ships_found;
    /// The seat's trade-flow window (the first seat's is `world::player_trade_flow`).
    /// Write-only for the sim and transient: neither saved nor hashed, as the first seat's.
    std::vector<trade_flow_pass> trade_flow;
};

/// Result of an intra-body pathfind (BL-077): the terrain-weighted path cost, whether the
/// cheapest path crosses ocean (=> sea mode, else land), and whether the endpoints connect.
/// DIRECTED (BL-1126): a river discounts an edge in one direction, so the cost is the
/// origin -> destination travel cost, read from the destination's flood field and cached under
/// the ORDERED (body, src, dst) key -- never whichever direction a cache happens to hold.
struct logistics_path
{
    float cost          = 0.0f;
    bool  crosses_ocean = false;
    bool  reachable     = false;
    /// The tile sequence of the best path, stored in lo→hi endpoint order — i.e. from
    /// min(src,dst) to max(src,dst) — even though the cost is directed (BL-1126): the
    /// storage order is kept so every reader's orientation step still holds. A caller that
    /// dispatched src→dst reverses this when src != lo. Empty when unreachable; a single tile when src == dst.
    /// Populated by intra_body_path (BL-152, for the convoy vision beam); the cost
    /// fields above stand alone for callers that ignore it.
    std::vector<entity_id> tiles;
};

/// One COMPLETED Dijkstra flood over a body's raster grid, anchored at a single
/// tile: distance, parent index and touched-ocean flag for every cell. The
/// many-to-one layer beneath the per-pair path cache (2026-08-25 warm-start
/// stall): dispatch prices hundreds of origins against the same few destination
/// centres, so one flood per centre answers every pair that touches it at
/// path-reconstruction cost instead of a fresh grid search. A DESTINATION'S
/// field (BL-1126, path cost reads the cache): every edge is priced as the hop
/// TOWARD the anchor, so it answers `intra_body_path(cell, anchor)` for every
/// cell and nothing else — never the reverse route, which a river prices
/// differently. A settled node's parent is final.
struct logistics_flood_field
{
    int                anchor_idx = -1;   ///< Raster index of the anchor tile.
    std::vector<float> dist;              ///< Weighted travel cost cell -> anchor; 1e30f unreached.
    std::vector<int>   came_from;         ///< The cell's next hop toward the anchor, -1 at anchor/unreached.
    std::vector<char>  crossed;           ///< Best path cell -> anchor touches ocean?
    /// Served by the lazy path since it was cached. NOT part of the field's value:
    /// a cache-bookkeeping flag that decides only which fields a cache clear
    /// remembers for rewarm_flood_fields, so a rebuilt field nobody asks for again
    /// drops out rather than being rebuilt after every clear.
    bool               asked = false;
};

/// A body's NEAREST-ANCHOR FIELD (BL-1117, settle tick one): for every cell, the
/// Logistic Point anchor nearest it and that anchor's cost, from ONE multi-source
/// Dijkstra seeded at every anchor in `anchors`. It answers `nearest_lp_anchor`
/// for every tile of the body at once; the per-pair loop it replaces flooded the
/// whole body once per anchor (9,038 floods, ~90 s, on seed 0's first convoy).
///
/// A PURE FUNCTION of the body's tiles and of `anchors`: the edges are the flood
/// field's own (each hop priced toward the anchor, BL-1126), so `cost[i]` is exactly
/// the smallest cell-i -> anchor travel cost, and `nearest[i]` an anchor at that least
/// cost, a fixed choice among exact ties (see logistics.cpp § build_lp_anchor_field).
struct lp_anchor_field
{
    std::vector<entity_id> anchors; ///< The anchor tile set it was built over, ascending.
    std::vector<entity_id> nearest; ///< Per raster cell: the nearest anchor tile; null_entity unreached.
    std::vector<float>     cost;    ///< Per raster cell: that anchor's cost; 1e30f unreached.
};

// ---------------------------------------------------------------------------
// World history log (BL-208) — the append-only, serialised world log
// ---------------------------------------------------------------------------
// A SINGLE INTERLEAVED log, not per-body/per-corp logs: those fail on a corp
// acting on a body (every interesting event) and would need a join with no
// shared ordering. Tagged instead, so it projects into either view by
// filtering. Four sources feed it, all additive to their existing consumers:
//   - genesis    — PLANETOLOGY's per-body dated history_event lines, copied in
//                  once at world setup (see seed_genesis_history, history_log.hpp).
//   - checkpoint — planetology_state::checkpoints, migrated alongside genesis
//                  (BL-217 deliberately shaped checkpoint_record so this is a
//                  move, not a rewrite).
//   - decision   — corp_decision_ring's entries (BL-202), additionally logged
//                  (non-evicting) at their push site in corp_ai.cpp.
//   - agency     — agency_event's emission sites (BL-079 reflex tier in
//                  economy_system.cpp; BL-202 strategic tier in corp_ai.cpp).
//   - trade_route — credit_arrived_convoys in supply_system.cpp, only when a
//                  body-pair lane is FIRST established (never on a repeat
//                  completion, which only bumps the existing trade_route).
// See docs/ai/AI_OPPONENT.md for the settled shape and docs/generation/
// GENERATION_LEDGER.md for why this stays a separate mechanism from the ledger
// (disposable/tuning vs. durable/narrative — same instinct, incompatible
// lifetimes). Serialisation lives in history_log.{hpp,cpp}.

/// What kind of event a `world_history_entry` records. Each topic is a
/// filterable view over the one interleaved log (docs/ai/AI_OPPONENT.md).
enum class history_topic : uint8_t
{
    genesis,     ///< A PLANETOLOGY dated history_event line, copied at world setup.
    checkpoint,  ///< A planetology_state::checkpoints branch decision, migrated alongside genesis.
    decision,    ///< A BL-202 strategic corp_decision (the AI's command + rationale).
    agency,      ///< A BL-079/BL-202 agency_event (reflex or strategic tier).
    trade_route, ///< A trade_route's FIRST establishment (not repeat traffic on an existing lane).
    war,         ///< BL-1480: a declaration or a peace - one entry per party, `corp` = that party's nation.
    space_first, ///< BL-1606: a nation takes a first in space (ERAS.md § Firsts) - one entry, `corp` = that nation.
};

/// One entry in `world::history_log`. `timestamp`'s UNIT DEPENDS ON TOPIC —
/// deliberately, on the same "one field spans two regimes for display reasons"
/// precedent `history_event::years_before_epoch` already establishes (see
/// planetology.hpp): `genesis`/`checkpoint` entries reuse that exact
/// years-before-the-1960-epoch value (positive = the deep/historical past, 0 =
/// epoch) so the genesis chapter merges in on its EXISTING timestamps with no
/// conversion; `decision`/`agency`/`trade_route` entries — which only ever
/// occur DURING the live simulation, strictly after the genesis+checkpoint
/// bulk-insert at world setup — instead carry the sim day tick (a small
/// non-negative int) they were emitted at. A reader must branch on `topic` to
/// know which clock it is reading; nothing in the log itself needs the two
/// clocks to compare numerically, because the vector's append order is
/// already the true chronological order end-to-end (genesis/checkpoint are
/// bulk-inserted once at setup, before any tick runs; everything else is
/// appended strictly in tick order thereafter).
struct world_history_entry
{
    int64_t       timestamp = 0;
    history_topic topic     = history_topic::genesis;
    entity_id     body      = null_entity; ///< Tag; null_entity if not applicable.
    entity_id     corp      = null_entity; ///< Tag; null_entity if not applicable.
    std::string   event;                   ///< Left column — what happened.
    std::string   consequence;              ///< Right column — what it left behind (may be empty).
};

/// BL-1042 (stockpile to budget) — one CARVED centre's slot: which region grew
/// it, its rank inside that region, and the key the carve sorted it on
/// (`urban_population / rank`). Written by `generate_population_centres`'
/// demography path; see `world::gen_carve_centres`.
struct carve_slot
{
    int     region = -1; ///< Index into `settlement_state::regions` (world::gen_settlement).
    int     rank   = 0;  ///< 1-based rank inside the region.
    int64_t key    = 0;  ///< The carve's sort key; the charter budget's split weight.

    bool operator==(const carve_slot&) const = default;
};

/// Why a carved centre was never founded (BL-1042).
enum class carve_drop_reason : uint8_t
{
    body_built_out = 0, ///< no candidate ground left on the body (or the carve outran the candidates)
    no_tile        = 1, ///< the chosen raster index resolved to no tile (defensive; unreached)
};

/// BL-1268 (TRADE.md § Trade in generation) — ONE CELL OF THE HISTORY'S TRADE
/// RECORD, converted to trade points: what history polity `polity` earned at
/// settlement region `region` (an index into `world::gen_settlement`'s regions)
/// across the Exploration and Industrialisation spans. Generation-time only.
struct gen_trade_cell
{
    std::int32_t polity = -1;
    std::int32_t region = -1;
    std::int64_t points = 0;
    /// The history's own readings the points were converted from, kept so a
    /// reader can say WHY a Marketplace stands where it does (the ledger's
    /// question) and a measurement can re-rate without regenerating.
    std::int64_t flow_volume    = 0;
    std::int64_t relation_years = 0;
};

/// The record the retrofit spends, and the two rates it spends it at
/// (`world_gen.trade_retrofit`). Cells sorted ascending by (polity, region).
struct gen_trade_record
{
    std::vector<gen_trade_cell> cells;
    std::int64_t points_per_marketplace = 0;
    int          max_per_market         = 0;
};

/// A carved centre that was never founded, with the reason.
struct carve_dropped_slot
{
    int               region = -1;
    int               rank   = 0;
    int64_t           key    = 0;
    carve_drop_reason reason = carve_drop_reason::body_built_out;
};

/// ECS registry. Entities are plain integer IDs; components are stored in
/// per-type maps. The registry owns all component data for the lifetime of
/// the simulation.
struct world
{
    // --- entity management ---

    /// Allocate a new entity ID. IDs increment monotonically and are never
    /// reused within a session.
    ///
    /// @return A unique, non-zero entity_id.
    entity_id create_entity();

    // --- well-known entities ---

    /// The player's NATION (BL-1407; CONCEPT.md § Player identity, Ben
    /// 2026-10-23: the player IS its nation). A major nation's id, chosen by the
    /// seat (`repoint_player`, `corp_verb::take_seat`); null with nobody seated.
    /// Every player verb is sent as this nation (`corp == as_nation`).
    ///
    /// BL-1899 (MULTIPLAYER_PRINCIPLES.md § Seats): THE FIRST SEAT of the seat
    /// set. The set is this id followed by `extra_seats`; a simulation reader
    /// asks `is_seated(w, nation)`, never this field. A screen asks which nation
    /// ITS CLIENT looks from (`viewing_nation`, src/core/viewer.hpp), which is
    /// app-side and never world state. Kept as a field because a single-player
    /// world (and every fixture) is exactly one seat; under --spectate it is the
    /// viewpoint anchor only (the `spectating` flag says nobody is seated).
    entity_id player_entity = null_entity;

    /// BL-1899 (MULTIPLAYER_PRINCIPLES.md § Seats): the seats past the first, in
    /// the order they were taken. Up to `k_max_seats - 1`, each a distinct nation
    /// and never `player_entity`; taken through `add_seat` (spawn_seat.hpp).
    /// Empty in single player, so a one-seat world hashes and saves its seat
    /// exactly as before (state_hash folds this only when non-empty; the save
    /// writes a u32 zero, v113). Saved; folded into `state_hash`.
    std::vector<entity_id> extra_seats;

    /// BL-1882 (MP_PER_SEAT_VIEWS): each seat past the first's own views (`seat_view`),
    /// keyed by its nation; std::map for a deterministic walk. Empty in single player:
    /// the first seat's views keep their old stores. Its survey and glimpse halves are
    /// saved (v114, inside the seat set section) and folded into `state_hash` (only
    /// when an entry holds either, so a one-seat world hashes as before).
    std::map<entity_id, seat_view> seat_views;
    /// BL-1880 (MULTIPLAYER_PRINCIPLES.md § A dropped seat; AI_OPPONENT.md § 11,
    /// "A dropped human's nation is run by the rival layer"): the seats whose
    /// human's connection is lost, HELD BY THE RIVAL LAYER until the human
    /// rejoins. Ascending ids, each one of `extra_seats` (never `player_entity`:
    /// the first seat is the host's or single player's, and neither drops).
    /// Written only by `hand_seat_to_rival` / `return_seat_to_human`
    /// (spawn_seat.hpp), which the session stream's unseat / reseat entries call
    /// on a step the host stamps. While a nation is here, `is_seated` answers
    /// false for it, so every simulation reader treats it as a rival major; the
    /// raw membership is `holds_seat`. Empty outside a drop, so a world with no
    /// drop hashes and saves exactly as before (state_hash folds it only when
    /// non-empty; the save writes a u32 zero, v115). Saved; folded into
    /// `state_hash`.
    std::vector<entity_id> rival_held_seats;

    /// NR-1412 (Ben, 2026-12-14: "Clear research too"): for each seat in
    /// `rival_held_seats`, the research queue its human left at the handover
    /// (both halves, `nation_tech_state::queue` and `es_queue`). On rejoin
    /// (`return_seat_to_human`) every queued entry not in it is the layer's and
    /// is dropped. Keyed exactly as `rival_held_seats`; empty outside a drop.
    /// Saved (v116); folded into `state_hash` when non-empty.
    struct held_research
    {
        std::vector<std::uint16_t> queue;
        std::vector<std::uint16_t> es_queue;
    };
    std::map<entity_id, held_research> rival_held_research;

    /// The system's central star (a body entity of type body_type::star). Drawn
    /// at the Solar canvas centre; its name titles the minimap when the Solar
    /// canvas is shown there.
    entity_id star_body = null_entity;

    /// The corporation's home planet. The game opens on this body's surface.
    entity_id home_body = null_entity;

    /// Current sim day tick, mirrored from the sim loop each frame by app. A derived
    /// convenience so read-only UI surfaces can age trade routes for the activity fog
    /// (body_activity_visibility, BL-089) without threading the tick through every
    /// render signature. Not authoritative sim state and not serialised.
    int current_day_tick = 0;

    /// Current ECON tick (the quarter counter), mirrored by every driver before
    /// it steps the economy — app::step_economy, main.cpp's --serve and
    /// --export-blackboard loops, and each harness beside its day-tick write.
    /// Same contract as `current_day_tick`: a derived convenience, not
    /// authoritative, not serialised (zeroed on load, re-seeded by the driver).
    ///
    /// THIS, NOT THE DAY TICK, IS THE CADENCE KEY (BL-568, 2026-08-23). The
    /// corp_ai stagger is `tick % cadence_k == index % cadence_k`; it was keyed
    /// on the day tick, which in the live app is 90n at every quarter boundary,
    /// and 90n mod 4 is only ever 0 or 2 — so rivals at sorted index 1 or 3
    /// (mod 4) NEVER evaluated in a played game, while every harness and
    /// --serve loop (which pass 1..N) rotated all four slots. The econ counter
    /// is what every driver actually advances by one per step.
    int current_econ_tick = 0;

    /// Construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md
    /// § Construction is measured in days): THE ONE CURSOR — the days of the
    /// current quarter construction has already advanced, [0, 90]. The app's day
    /// loop moves it forward day by day (`advance_construction_to`); the economy
    /// step catches it up to 90, closes the quarter and resets it to 0, so a world
    /// stepped quarter by quarter advances the same days. AUTHORITATIVE: serialised
    /// (world_save v57) and folded into state_hash when non-zero.
    int construction_quarter_day = 0;

    /// The system's asteroid belt (a band, not a body). belt.present() is false
    /// when the system has no belt.
    asteroid_belt belt;

    /// BL-1101 — THE CAMPAIGN'S RECIPE BAND, a fact about the history this world
    /// was generated with (docs/economy/PRODUCTION.md § The era band; ERAS.md
    /// § Where the ladder starts). Written ONCE, at the Industrialisation fold
    /// in `make_hard_coded_world`: `industrial` iff any living polity's
    /// materials capacity sits at the Industrial rung at the 1960 close
    /// (`derive_campaign_band`, history_sim.hpp — the same
    /// `roster_band_for_capacity` derivation that dates `industrial_year`),
    /// `ancient` otherwise. A seed whose history never crosses is an
    /// ancient-band campaign; the sim is never reshaped to force the other
    /// answer. The epoch names the calendar only.
    ///
    /// READ, NEVER RE-DERIVED: `app::load_economy` and `app::load_game_from`
    /// both band the registry from this field, and every harness that mirrors
    /// the app bands from it too (`band_registry_from_world`, harness_params.hpp)
    /// — so a save never opens on a band its world did not earn and a harness
    /// never bands differently from the app.
    ///
    /// `any` means the fold never wrote it: a hand-built fixture, or a run whose
    /// Industrialisation span was switched off by a harness knob (the shipped
    /// descriptor always runs it). Such a world applies no mask, exactly as a
    /// registry whose band was never set — the harness default this enum was
    /// built around. SERIALISED (world_save.cpp, world_save_version 26); a byte
    /// outside the enum refuses the whole stream.
    era_band campaign_band = era_band::any;

    // --- component stores ---
    // Every unordered store on `world` is a `faithful_unordered_map`: exactly
    // std::unordered_map, except that a COPY keeps the source's iteration order.
    // A tick reads some of these stores in that order (a float sum over
    // `population_centres` among them), so a world copy that reordered them
    // would tick differently from its original (BL-1034). Add new ones as this type.
    faithful_unordered_map<entity_id, body_component>      bodies;
    faithful_unordered_map<entity_id, tile_component>      tiles;
    faithful_unordered_map<entity_id, building_component>  buildings;
    faithful_unordered_map<entity_id, stockpile_component> stockpiles;
    faithful_unordered_map<entity_id, market_component>    markets;
    /// BL-1125 (markets can die): every market folded away at generation, by
    /// its old id, ascending (`folded_market`). ROUTING STATE, saved: a tile
    /// routes to its nearest original centre and a folded one hands it to its
    /// absorber (`market_for_tile`), so the catchments a world was handed
    /// survive a load. NOTHING WRITES IT NOW (Ben, 2026-12-07: a folded centre
    /// pulls nothing, MARKETS.md § Market centres and seeding); a world built
    /// since holds it empty, and only an older save carries records.
    std::map<entity_id, folded_market>                     folded_markets;
    /// BL-1841 (markets found and close): how generation priced its carve
    /// markets (`market_carve_pricing`), so a market opened after the carve is
    /// priced the same way. Written once, by the carve; SERIALISED (v112). NOT
    /// folded into `state_hash`: generation output no tick moves (the partition's
    /// footing, below).
    market_carve_pricing                                   carve_pricing;
    /// BL-1868 (MARKETS.md § The one held stock): each nation's Strategic
    /// Headquarters, by its capital's tile (`shq_component`; shq.hpp owns every read and write).
    /// SERIALISED (v124), folded into `state_hash`. A nation not holding its capital has none.
    std::map<entity_id, shq_component>                     shqs;
    /// SUPPLY FOR N UNITS (Ben, 2026-12-19; MARKETS.md § The one held stock): what a seated
    /// nation set as the army its SHQ's monthly purse is capped at, by nation id. Absent:
    /// no cap. SERIALISED (v124, with `shqs`), folded into `state_hash`.
    std::map<entity_id, uint32_t>                          shq_supply_units;
    /// BL-1255 (LOGISTICS.md § 4c, railways): RAIL TRACK, a network of its own —
    /// NOT a road rung. Track tile id -> its owner: a major NATION (state
    /// industry) or a CORPORATION (a background firm's, in a minor); null while
    /// generation has laid it but the fold has not yet handed it over. A tile is
    /// track iff it is a key. Goods board and leave only at a railway station
    /// (`building_type::railway_station`). Ascending by tile id, so every walk is
    /// layout-independent. SERIALISED in the v49 rail trailing section.
    std::map<entity_id, entity_id>                         rail_track;
    /// BL-1255 fix round (Ben's state rule, "a losing building idles, never
    /// debt"): the owners whose track upkeep this tick's funding gate could not
    /// fund. Their track is IDLE — no rail route runs over it — until paid.
    /// Written by `plan_state_funding`; SERIALISED in the v49 rail section.
    std::set<entity_id>                                    rail_idle;
    /// BL-1255 fix round: the Industrialisation span's rail links as SEAT TILE
    /// pairs, carried from generation to the fold, where `hand_over_rail` lays
    /// them between the cities holding market centres (markets do not exist when
    /// the span closes). GENERATION-TRANSIENT: emptied by the fold, never
    /// serialised (a world is never saved between generation and the fold).
    std::vector<std::pair<entity_id, entity_id>>           gen_rail_links;
    /// PORTS IN HISTORY (Ben, 2026-10-26; LOGISTICS.md § 4b): every colonial lane end
    /// `stamp_sea_lanes` laid, as (the lane's end sea tile, the seat tile it was taken
    /// from), in walk order, a pair per laid lane end. The fold's `place_colonial_ports`
    /// stands the port history built there. GENERATION-TRANSIENT, as `gen_rail_links`:
    /// emptied by the fold, never serialised.
    std::vector<std::pair<entity_id, entity_id>>           gen_sea_lane_landings;
    faithful_unordered_map<entity_id, unit_component>             units;

    /// BL-1435 (muster queue): hires waiting to become units, in issue order
    /// (`muster_order::id` ascending). Saved (world_save_version 59).
    std::vector<muster_order> musters;
    uint32_t                  next_muster_id = 1; ///< The id the next hire takes.

    /// BL-1449 (air combat; MILITARY.md § Air): every air wing, keyed by its entity
    /// id. ORDERED, so every walk is ascending id. Deliberately NOT in `units`: a
    /// wing never stands on a tile, and no land pass may see it. Saved (v65).
    std::map<entity_id, air_wing> wings;

    /// BL-1737 (MILITARY.md § Army groups): every army group, keyed by its entity id.
    /// ORDERED, so every walk is ascending id. Members are the units naming it
    /// (`unit_component::army_group`). Saved (v101).
    std::map<entity_id, army_group_component> army_groups;

    /// THE BUILD QUEUE (Ben, 2026-11-25; PRODUCTION.md § The build queue): buildings a
    /// nation has ordered on a tile whose one site is still building. In issue order,
    /// which is each tile's start order. The flat build cost left the treasury at the
    /// order and is held here (`escrow`), returned on a cancel. Saved (v102).
    struct queued_build
    {
        entity_id     nation = null_entity;
        entity_id     tile   = null_entity;
        building_type type   = building_type::extraction_site;
        resource_type target = resource_type::iron_ore;
        std::uint16_t recipe = no_recipe;
        float         escrow = 0.0f;
    };
    std::vector<queued_build> build_queue;

    /// THE CONSCRIPTS CALLED UP AND NOT YET STANDING (Ben, 2026-12-31; MILITARY.md § Conscripts): one
    /// row per province of each call-up, in issue order. Their men have left the towns and their
    /// goods the SHQ; they stand at `tile` when `days` reaches 0. Saved (v130).
    struct conscript_muster
    {
        entity_id     nation   = null_entity;
        std::uint32_t province = 0;
        entity_id     tile     = null_entity;
        std::int32_t  units    = 0;
        std::int32_t  days     = 0;
    };
    std::vector<conscript_muster> conscript_musters;

    /// BL-1430 (MILITARY.md § Sea): every ship, keyed by its entity id. ORDERED, so every
    /// walk is ascending id. Deliberately NOT in `units`: no land pass may see a ship.
    /// Saved (v80).
    std::map<entity_id, sea_ship> ships;

    /// BL-1530 (MILITARY.md § Sea, Blockade): the tiles of the ports a blockade has closed.
    /// Rewritten at the end of each sea day, and the logistics caches dropped whenever it
    /// changes, on both edges. Derived from the ships, but only with the recipe registry
    /// their kit is read through, which a load does not have: so it is SAVED (v81), or a
    /// loaded world would price routes through a closed port until the next day.
    std::set<entity_id> closed_ports;

    /// BL-1534: the other nations' ships the player's side found on the last sea day, as the
    /// pass rolled them: what the map draws. A READ FOR THE UI ONLY: nothing in the simulation
    /// reads it, so it is neither hashed nor saved, and a loaded world draws none until its
    /// next day. BL-1882: the FIRST seat's; a seat past the first's are its `seat_view`'s
    /// (read every seat's through `seat_ships_found`).
    std::set<entity_id> ships_found_by_player;

    /// BL-1533 (MILITARY.md § Sea, "A side's sightings"; Ben, 2026-11-08): (viewer nation,
    /// ship) for every HOSTILE ship the viewer's side found on the last sea day, rolled or
    /// revealed by held water. Rewritten each sea day; a sunk or dropped ship leaves it at
    /// once. The one read of another nation's ships the rival sea scorer is granted, so
    /// unlike the map's set above it is SIMULATION state: hashed, and saved (v81 tail).
    std::set<std::pair<entity_id, entity_id>> sea_sightings;

    /// BL-1449: each nation's AIR SUPERIORITY power over each province as the last
    /// air day flew it, keyed (province, nation), milli-HP of air attack a day. The
    /// share it gives (`air_share_permille`) scales a side's bombing, slows its
    /// march and reveals its units. Only nonzero entries are kept. Saved (v65).
    std::map<std::pair<uint32_t, entity_id>, int32_t> air_superiority;

    /// BL-1449: the units the last air day REVEALED, as (viewer nation, unit) — a
    /// unit of a nation hostile to the viewer, in a province where the viewer holds
    /// air superiority or flies recon. No unit fog exists to consume it yet, so it
    /// is read by the blackboard and the verify API only. Saved (v65).
    std::set<std::pair<entity_id, entity_id>> air_revealed;

    /// BL-1449: tactical hits banked against a unit between days, as (milli-hits of
    /// HP damage, milli-hits of readiness damage) — a day's hits are often less than
    /// one man, so the remainder carries. Pruned when the unit goes. Saved (v65).
    std::map<entity_id, std::pair<int32_t, int32_t>> air_hit_bank;

    /// BL-1431 (MILITARY.md § Missiles): each nation's MAGAZINE, the missiles it has
    /// stocked and not fired, by kind (`missile_kind`, the first three columns). Keyed by
    /// nation, ORDERED; a nation with none is absent. Saved (v89), hashed when non-empty.
    std::map<entity_id, std::array<int32_t, 3>> missile_magazines;

    /// BL-1431: the interceptors stocked at each air defence unit, keyed by unit id,
    /// ORDERED; a unit with none is absent. Pruned with the unit (`forget_air_unit`):
    /// a unit that boards a ship leaves its stock behind. Saved (v89), hashed when
    /// non-empty.
    std::map<entity_id, int32_t> interceptor_stocks;

    /// BL-1449 fix round: forget unit @p uid in the air records (the reveal set and
    /// the hit bank). Every path that erases a unit calls it, so neither ever names
    /// a unit the world no longer holds (the v65 reader refuses such a stream).
    void forget_air_unit(entity_id uid)
    {
        air_hit_bank.erase(uid);
        interceptor_stocks.erase(uid); // BL-1431: its interceptors go with it
        for (auto it = air_revealed.begin(); it != air_revealed.end();)
            it = (it->second == uid) ? air_revealed.erase(it) : std::next(it);
    }

    /// BL-1427 (fronts): every front order that is not hold, sorted by (nation, key).
    /// Fronts themselves are derived (fronts.hpp), never stored.
    std::vector<front_order_entry> front_orders;

    /// BL-1427 (fronts): bumped by `set_tile_nation`, the one owner setter, so the
    /// front cache below can tell that the territory map moved. Derived, never
    /// serialised, never hashed; 0 on a fresh or loaded world.
    std::uint64_t territory_generation = 0;

    /// BL-1427 (fronts): every nation's fronts as of the last `reanchor_fronts`
    /// (fronts.hpp), stamped with the `territory_generation` they were derived at.
    /// A DERIVED CACHE: a pure function of `tile_to_nation` and the grids, so it is
    /// never serialised and never hashed, and a load drops it (clear_derived_state).
    /// It is kept for one reason beyond speed: when the territory moves, the OLD
    /// fronts are what tell `reanchor_fronts` which neighbour an assignment faced.
    /// `std::map`: ascending nation id.
    front_cache fronts_cache;

    /// Population centre entities keyed by their entity ID. Populated by
    /// generate_population_centres() after tile generation; empty until that
    /// call is made for a body. No AI behaviour in the prototype.
    faithful_unordered_map<entity_id, population_centre_component> population_centres;

    /// Maps a population centre entity ID to the tile entity it occupies.
    /// Written alongside population_centres by generate_population_centres().
    faithful_unordered_map<entity_id, entity_id>                   population_centre_tile;

    /// Procedural city name per population centre — the human-readable identity used
    /// by the market ledger's market/city selector and the CSV export. Assigned by
    /// generate_population_centres() from an INDEPENDENT seeded stream (so it does not
    /// perturb world generation). A market's city name resolves via its centre_tile.
    faithful_unordered_map<entity_id, std::string>                 population_centre_name;

    /// Land-use state per TILE entity, held sparsely: an absent entry is
    /// `undeveloped` (docs/economy/POPULATION.md § Land use). Seeded by
    /// stamp_urban_land_use (BL-612, urban ground stamped) with the urban
    /// footprints under population centres; joins the flat-binary save as its
    /// own store (world_save format v11).
    faithful_unordered_map<entity_id, land_use_component>          land_use;

    /// Nation entities keyed by their entity ID. Populated by generate_nations()
    /// after tile generation; empty until that call is made for a body.
    faithful_unordered_map<entity_id, nation_component>    nations;

    /// What each nation CARES ABOUT -- the persistent weight vector the national
    /// budget pass (BL-537, `run_national_budget`) spends by. Keyed by nation
    /// entity id. Sprint N3 T2 (NR-569a: on `world`, NOT on `nation_component`).
    ///
    /// THE CONTRACT WITH THE SCORER. `score_national_budgets` (BL-542,
    /// nation_ai.hpp) returns weights for ONLY the nations DUE on a tick under
    /// its staggered cadence -- not for every nation. The caller that holds this
    /// map merges that result in by OVERWRITING one slot at a time and leaving
    /// the rest standing, so a nation scored on tick t keeps spending by that
    /// vector on t+1..t+k-1 rather than spending one tick in `cadence_k`. This
    /// is that map; nothing else may hold one.
    ///
    /// EMPTINESS IS THE INERTNESS PROOF. A nation absent here has no budget, and
    /// `run_national_budget` early-outs on an empty map (nation_budget.cpp), so
    /// a world in which no nation has ever been scored spends nothing -- which
    /// is the state every generated world starts in, and why `world_determinism`
    /// is unmoved by this field's existence.
    ///
    /// A `std::map` so the save leg and any hash fold walk it in ascending id
    /// with no sort. SERIALISED (world_save.cpp, beside `nations`; format v3).
    std::map<entity_id, nation_budget> nation_budgets;

    /// Maps a tile entity ID to the nation entity ID that owns it.
    /// Absent entries are unclaimed (ocean tiles and bodies without nation generation).
    /// Written by generate_nations() alongside the nation_component.tiles list.
    faithful_unordered_map<entity_id, entity_id>           tile_to_nation;

    /// Land tiles the colonisation span's diffusion actually reached AND could
    /// farm (BL-849, colonisation seeds the partition). Mirrors `tile_to_nation`'s
    /// shape and rule: absent means "not settled" — an unreached tile, a body
    /// the migration never ran on, or water (colonisation covers land only).
    ///
    /// WRITTEN BEFORE `build_province_partition` RUNS, from
    /// `settlement_state::settled_cells` (`run_settlement`'s colonisation field,
    /// `colonisation_field::farmable` — see `hard_coded_world.cpp`). Nothing
    /// downstream writes it, and it is NOT SERIALISED: like the reverse index
    /// `tile_to_nation` is, it is a generation-time index with no committed
    /// record to rebuild it from — the colonisation field itself is discarded
    /// once this is written.
    ///
    /// NO LONGER A PARTITION INPUT (Ben, 2026-09-27, NR-954 B; BL-1150, a
    /// centre's fill crosses the settled line): BL-849's settlement lock, which
    /// held a province to one side of this line, retired. The record stays the
    /// settled line's one index, read by the instruments that measure it
    /// (province_partition_harness P2d, centre_census C7b).
    ///
    /// A `std::set` so a deterministic walk over it needs no sort of its own.
    std::set<entity_id>                                 tile_settled;

    /// BL-1407: `world::corporations` is DELETED with the type (Ben, 2026-10-23:
    /// the player IS its nation, and every building is its ground nation's). A
    /// pre-v56 save's corporation records are read into a scratch structure and
    /// folded away on load (`fold_legacy_firms`, world_save.cpp).

    /// BL-1407 — THE CHARTERS GENERATION IS REASONING OVER (`charter_holding`,
    /// components.hpp): generation-transient, owning nothing. Generation creates
    /// NO corporation: the walk, the search and the reconciliation keep their
    /// charter bookkeeping here while every building is its ground nation's.
    /// Never saved, never hashed; emptied by `close_charters` at the finish. A
    /// faithful map, as `corporations` was, so a candidate world's copy walks it
    /// in the source's order.
    faithful_unordered_map<entity_id, charter_holding> gen_charters;

    /// The Era -1 settlement record the SPECIALIST roster pass reads (BL-977):
    /// `generate_corporations` derives each corp's focus, ownership class and
    /// home province from `settlement_state::regions` / `charter` /
    /// `median_industrial_year`. World-gen holds the record in a local and
    /// passes a pointer; the landscape search regenerates the roster per
    /// candidate AFTER world-gen has returned, so it needs the same record —
    /// or every searched roster would fall to the national-character fallback
    /// and lose the specialists premise (BL-219, BL-631).
    ///
    /// A GENERATION-TIME INDEX, like `tile_settled` above: written once at the
    /// end of `make_hard_coded_world`, shared (read-only) by every per-candidate
    /// copy of the world, and NOT SERIALISED — the search runs only at new-game,
    /// and a loaded world never regenerates its roster. Null after a load.
    std::shared_ptr<const settlement_state> gen_settlement;

    /// BL-1042 (stockpile to budget; INDUSTRIALISATION.md Part III) — THE CARVE
    /// INDEX: every population centre the demography carve founded, keyed by
    /// centre id, bound to the (region, rank, key) SLOT it materialises. A
    /// region's industry points reach its campaign centres through this index
    /// (`build_stockpile_budget`, stockpile_budget.hpp). Centres founded any
    /// other way — the land-area fallback, the coverage foundings, the province
    /// anchors — are absent, and hold no share. A spilled centre is bound to the
    /// region that GREW it, not the one it stands in (`nearest_region` would
    /// mis-bind it).
    ///
    /// A GENERATION-TIME INDEX on exactly `gen_settlement`'s footing: written
    /// once by `generate_population_centres`, read by the new-game budget, and
    /// NOT SERIALISED (no save field, no `state_hash` or snapshot fold) — the
    /// budget is spent at new-game and a loaded world never rebuilds it. Empty
    /// after a load. A `std::map` so any walk over it is ascending id.
    std::map<entity_id, carve_slot> gen_carve_centres;

    /// BL-1452 (Ben, 2026-10-29; MILITARY.md § Nation garrisons, "A garrison is posted
    /// only where its network covers"): every garrison `seed_nation_garrisons` posted,
    /// with the rule that posted it — so once the network stands, the post can be
    /// re-chosen among the tiles its nation's Logistic Point cover reaches
    /// (`repost_garrisons_on_cover`, which clears it). A GENERATION-TIME INDEX on
    /// `gen_carve_centres`' footing: NOT SERIALISED, not hashed; empty after a load.
    struct generated_garrison
    {
        entity_id unit     = null_entity;
        entity_id nation   = null_entity;
        uint32_t  province = 0;
        entity_id guarded  = null_entity; ///< The neighbour a border post faces; null for the capital's.
    };
    std::vector<generated_garrison> gen_garrisons;

    /// BL-1452 (Ben, 2026-10-29: "the settle builds only from surplus"; AI_OPPONENT.md
    /// § 11): while `settle_build_gate` is up - raised by `run_settle_tick` on the
    /// settle's econ steps 0..11 and lowered on every live one - a nation's spendable
    /// money (`state_uncommitted_treasury`) is capped at what it has GAINED since the
    /// settle began, max(0, treasury - `settle_chest`): its income above its running bill
    /// (garrison wage and state bill), net of what it already built. Never its chest.
    /// TRANSIENT: not serialised, not hashed; a world is never saved mid-settle.
    bool                      settle_build_gate = false;
    std::map<entity_id, float> settle_chest;
    /// The major opening kit's chest at the HANDOFF (NATION_GENERATION.md § Pass 7): set by
    /// the kit's laying, consumed on the settle's last step, where every major's treasury
    /// becomes this figure whatever the settle left it. Negative: no flat figure.
    /// TRANSIENT, as `settle_chest`: not serialised, not hashed, -1 once consumed.
    float handoff_chest = -1.0f;
    /// The same for every MINOR laid a kit (`apply_minor_kit_treasury`); a ceiling when the
    /// kit says so. TRANSIENT, as `handoff_chest`.
    float handoff_chest_minor = -1.0f;
    bool  handoff_minor_ceiling = false;
    /// Every minor opens on its kit's fixed army (Ben, 2026-12-20; MILITARY.md § Nation
    /// garrisons), so the handoff does not size its garrisons to its income. TRANSIENT,
    /// cleared at the handoff.
    bool  minor_army_fixed = false;
    /// This settle step's PENDING garrison wage per nation (the credit half of every
    /// unit's upkeep, resolve_unit_upkeep), taken at the step's start: the scorer acts
    /// before the step's bills are paid, so the cap keeps it back as well as the chest.
    std::map<entity_id, float> settle_wage;

    /// BL-1042 — the carved centres that were NEVER founded, in carve order,
    /// with why. Their slots' share of a region's points is counted unspent
    /// under its own reason rather than spread over the region's founded
    /// centres. Same footing as `gen_carve_centres`: generation-time, NOT
    /// SERIALISED, empty after a load.
    std::vector<carve_dropped_slot> gen_carve_dropped;

    /// BL-1268 (TRADE.md § Trade in generation) — THE HISTORY'S TRADE RECORD in
    /// trade points, built at the end of `make_hard_coded_world` and SPENT by
    /// `retrofit_marketplaces` once the corporations are chartered. Same footing
    /// as `gen_carve_centres`: generation-time, NOT SERIALISED (no save field, no
    /// `state_hash` fold), empty after a load.
    ::gen_trade_record gen_trade_record;

    /// BL-1265 (the shelf economy; MARKETS.md § The shelf economy, Ben 2026-10-10):
    /// CORPORATIONS HOLD NO STOCKPILES. Every good is on a market's shelf
    /// (`market_component::inventory`). This is the one place a corporation's
    /// goods wait, and only during generation: the opening stockpile each
    /// corporation is seeded (`seed_opening_stock`) is held here, per corp,
    /// until the markets stand, then `place_opening_stock` puts every unit on
    /// the shelves of the markets the corporation sits in and empties this
    /// (CORPORATION_GENERATION.md § Pass 4b). GENERATION-TIME ONLY: empty before
    /// the first tick, so it is neither saved nor hashed. A `std::map` so the
    /// placement walks ascending corp id.
    std::map<entity_id, stockpile_component> gen_opening_stock;

    /// GENERATION-TIME ONLY, beside `gen_opening_stock`: where each corporation's
    /// opening stock was PLACED (market, quantities), so generation can take it
    /// back off the shelves when it removes a roster or re-seats a corporation
    /// (`unplace_opening_stock`) — the stock goes with the corporation, as its
    /// pool once did (cold review, 2026-10-10). Cleared at the settle's start;
    /// never saved or hashed.
    std::map<entity_id, std::vector<std::pair<entity_id, std::array<float, resource_count>>>>
        gen_opening_placed;

    /// BL-1217 D6 (Ben, 2026-10-09, the exceptions) — the PRE-AUTHORED
    /// installation's processor, recorded when `make_hard_coded_world` authors
    /// it: the one processor `assign_default_recipes` gives its default whatever
    /// the want. A GENERATION-TIME MARKER, deliberately neither saved nor
    /// hashed: the default pass runs only on a freshly generated world (a saved
    /// world holds no recipe-less processor), so a loaded world's null here
    /// exempts nothing it could ever meet. Copied with the world, like any
    /// member, so a search candidate's copy carries it.
    entity_id authored_processor = null_entity;

    /// Active convoys — goods in transit. Appended by dispatch_convoys, advanced by
    /// advance_convoys, and retired (erased) by credit_arrived_convoys in
    /// supply_system.hpp. A std::vector (not a map) because convoys have no persistent
    /// entity ID. Order is dispatch-time insertion; stable between ticks.
    ///
    /// BL-452: "identified by index while in flight" (as this read until
    /// 2026-08-17) stopped being adequate the moment a convoy became a command
    /// SUBJECT — an arrival erases from the middle of the vector, so an index a
    /// press composed last frame names a different convoy this frame. Each
    /// convoy now carries a `convoy_component::id` from `allocate_convoy_id`
    /// below; the index remains the storage order and nothing else.
    std::vector<convoy_component> convoys;

    /// BL-1265 (MARKETS.md § The shelf economy: "landing is selling") — what
    /// LANDED this tick, per (owner, market): a building's output, a trade's
    /// cargo arriving, a captured cargo. Every landing goes here; the tick's
    /// `clear_markets` lists it as this tick's supply, pays its owner the
    /// quantity at the market's clearing price (the market is the counterparty,
    /// bid or no bid), moves it onto the shelf, and empties this. So goods land
    /// on the shelf in the tick they are made, at that tick's clear.
    ///
    /// TRANSIENT, never saved, never hashed: every writer runs in the tick
    /// before its clear (arrivals, production, capture), and the clear empties
    /// it — saves are taken between ticks, when it is always empty. A
    /// `std::map`: the clear walks it in ascending (owner, market) order.
    std::map<std::pair<entity_id, entity_id>, stockpile_component> landed_this_tick;

    /// The part of `landed_this_tick` a trade's own cargo landed (Ben, 2026-12-24;
    /// FINANCE.md § The monthly return): what the clear pays on it is the owner's trade
    /// sales. A report only, transient and emptied by the clear exactly as that map is.
    std::map<std::pair<entity_id, entity_id>, stockpile_component> trade_landed_this_tick;

    /// Haulage and import tariffs paid outside `apply_budget` this tick, per nation
    /// (Ben, 2026-12-24; FINANCE.md § The monthly return). Each figure is the exact
    /// difference the charge made to the treasury, so the return's net still sums to the
    /// treasury's own movement. TRANSIENT, never saved, never hashed: every writer runs in
    /// the tick before its `apply_budget`, which books it and empties this.
    struct trade_charges
    {
        double haul_buildings = 0.0; ///< moving its buildings' goods (the Logistic Point bill)
        double haul_trades    = 0.0; ///< moving its trades, paid at dispatch
        double haul_units     = 0.0; ///< moving its units' supplies and recruits
        double tariffs_paid   = 0.0; ///< duty its cargo paid on landing abroad
        double tariffs_in     = 0.0; ///< duty foreign cargo paid it
        double haulage() const { return haul_buildings + haul_trades + haul_units; }
    };
    std::map<entity_id, trade_charges> trade_charges_this_tick;

    /// BL-1296 (state industry; NATIONS.md § State industry) — THIS TICK'S STATE
    /// LEDGER per nation holding state industry. `plan_state_funding` opens a
    /// row at the top of the tick (the treasury it found and the cost bound it
    /// COMMITTED to the buildings it funded); `run_construction` adds the flat
    /// construction it debited; `apply_budget` closes it (the market flows and
    /// operating costs it settled, the treasury it left) and zeroes
    /// `committed`. `committed` is what a treasury-paid command this tick may
    /// NOT spend (a state build's commitment gate, a state recipe switch), so a
    /// mid-tick command can never spend money the funded buildings will be
    /// billed. TRANSIENT, like `landed_this_tick`: never saved, never hashed,
    /// emptied on load (clear_derived_state). A `std::map`: ascending nation id.
    struct state_tick_ledger
    {
        float treasury_open  = 0.0f; ///< treasury when the gate ran
        float committed      = 0.0f; ///< summed cost bound of the funded buildings (0 once settled)
        int   funded         = 0;    ///< state buildings the gate funded this tick
        int   idled          = 0;    ///< state buildings the treasury could not pay for
        float construction   = 0.0f; ///< flat construction debited by run_construction
        float income         = 0.0f; ///< sales onto the shelf (clear_markets)
        float expenditure    = 0.0f; ///< inputs, upkeep goods and materials bought off the shelf
        float maintenance    = 0.0f; ///< operating maintenance
        float wages          = 0.0f; ///< wages
        float taxes          = 0.0f; ///< BL-1403: the tier's share of those wages, back to the treasury
        /// BL-1843 (LOGISTICS.md § Logistic Points, rule 6 "Surfaced"): the Logistic Point
        /// bill the nation's treasury PAID this tick - its producing buildings' haul (the
        /// economy step's charge) and its units' supplies and refill recruits' haul
        /// (`bill_unit_supplies`). A sink, paid to nobody; debited inside the economy step,
        /// so that step moves the treasury by construction + retools + this.
        float haul           = 0.0f;
        /// The month's trade lines (Ben, 2026-12-24; FINANCE.md § The monthly return).
        /// The first two are PARTS of `income` and `expenditure`, never added to them; the
        /// rest are charges of their own, copied from `trade_charges_this_tick` as they are booked.
        float trade_sales     = 0.0f;
        float trade_purchases = 0.0f;
        float haul_buildings  = 0.0f;
        float haul_trades     = 0.0f;
        float haul_units      = 0.0f;
        float tariffs_paid    = 0.0f;
        float tariffs_in      = 0.0f;
        /// Ben, 2026-12-08 (NR-1370, NR-917 kept): the units' supply bill the gate held back
        /// BEFORE any producer was funded (part of `committed`), so an army is paid first.
        /// `bill_unit_supplies` pays out of it and the economy step releases what is left.
        float unit_supply_reserved = 0.0f;
        float treasury_settle_from = 0.0f; ///< treasury as apply_budget's state pass found it
        float treasury_close = 0.0f; ///< treasury after apply_budget settled it

    };
    std::map<entity_id, state_tick_ledger> state_ledger;

    /// Land @p qty of good @p r for @p owner on @p market this tick (see
    /// `landed_this_tick`). Non-positive or non-finite quantities are ignored.
    void land_goods(entity_id owner, entity_id market, std::size_t r, float qty)
    {
        if (!(qty > 0.0f) || !std::isfinite(qty) || r >= resource_count || market == null_entity)
            return;
        landed_this_tick[std::make_pair(owner, market)].quantities[r] += qty;
    }

    /// Mark @p qty of a landing as a trade's own cargo (see `trade_landed_this_tick`).
    /// Same screens as `land_goods`, which the caller calls beside it.
    void note_trade_landing(entity_id owner, entity_id market, std::size_t r, float qty)
    {
        if (!(qty > 0.0f) || !std::isfinite(qty) || r >= resource_count || market == null_entity)
            return;
        trade_landed_this_tick[std::make_pair(owner, market)].quantities[r] += qty;
    }

    /// What @p owner has landed on @p market this tick in good @p r (0 if none).
    float landed(entity_id owner, entity_id market, std::size_t r) const
    {
        const auto it = landed_this_tick.find(std::make_pair(owner, market));
        return (it == landed_this_tick.end() || r >= resource_count) ? 0.0f : it->second.quantities[r];
    }

    /// BL-1222 (trade-flow lens) — what the PLAYER corporation's dispatcher did
    /// over its last few passes, for the Trade-flow lens (LENSES.md § Trade-flow
    /// lens). WRITE-ONLY for the simulation: `dispatch_convoys` appends one pass
    /// and nothing in `world/*` reads it. TRANSIENT: never saved, never folded
    /// into a state hash, so a loaded game shows the lens from its first pass on.
    /// Newest pass at the back; at most `trade_flow_window` passes are kept, the
    /// trailing window the lens sizes its arrows over. Each pass carries the corp
    /// it was taken for; nothing clears the window on a seat change, so the lens
    /// filters on `trade_flow_pass::corp == player_entity`. BL-1882: the FIRST seat's
    /// window; a seat past the first's is its `seat_view`'s (`seat_trade_flow`).
    std::vector<trade_flow_pass> player_trade_flow;
    static constexpr std::size_t trade_flow_window = 4;

    /// Next stable convoy handle. Monotonic and never reused, exactly like
    /// `next_order_id`: an arrived convoy's id does not come back, so a command
    /// naming a convoy that has already landed is refused rather than silently
    /// re-aimed at whichever convoy inherited its slot.
    uint32_t next_convoy_id = 1;

    /// Allocate the next stable convoy id. Deterministic (a plain counter, in
    /// dispatch order); the single point convoy ids are minted from.
    ///
    /// @return A fresh, never-before-issued convoy handle (always nonzero).
    uint32_t allocate_convoy_id() { return next_convoy_id++; }

    /// Persistent trade routes — durable body-pair lanes a corporation's commerce
    /// has run (BL-088). Upserted by credit_arrived_convoys when a convoy completes
    /// a lane; never erased (aging to 'stale' is a read-time concern owned by the
    /// commercial-sphere fog, BL-089). A std::vector mirroring `convoys`; insertion
    /// order, stable between ticks. The flat-binary serialisation seam now exists
    /// (`history_log` below, BL-208) but `trade_routes` itself does not join it
    /// directly — only a derived `world_history_entry` (topic=trade_route) is
    /// written, and only when a lane is FIRST established.
    std::vector<trade_route> trade_routes;

    /// The append-only world history log (BL-208) — see the `history_topic` /
    /// `world_history_entry` doc comments above for the four sources and the
    /// per-topic timestamp convention. THIS is the project's first flat-binary
    /// serialisation seam (history_log.{hpp,cpp}); everything else in `world`
    /// remains unserialised. Populated once at world setup with the genesis +
    /// checkpoint chapters (seed_genesis_history), then appended to live as the
    /// simulation runs. Never erased or evicted — unlike `ai_decisions`'s 256-cap
    /// ring, this is meant to grow for the life of a campaign.
    std::vector<world_history_entry> history_log;

    /// The province partition (BL-466) — every body's land tiles carved into
    /// small, contiguous, purely spatial cells. Built once at the end of
    /// `make_hard_coded_world` from the world seed and the finished tile map;
    /// derived, but STORED, because BL-467 folds a province id into a battle's
    /// seed stream and a battle must not be re-identified by a lazy rebuild.
    /// Walk it in ascending `province::id` — that order is the contract, not an
    /// implementation detail (see province.hpp). It joins the flat-binary
    /// serialisation seam as the TRAILING section of the history-log stream, so
    /// a stream written before BL-466 is still a valid prefix.
    /// NOT folded into `state_hash`, and that is deliberate rather than an
    /// oversight (documented here
    /// after NR-401 asked). `state_hash` folds the fields a TICK may mutate, so a
    /// divergence in it means the simulation diverged; the partition is
    /// generation output and never moves once built, so including it would make
    /// every tick hash carry a constant. Its determinism is checked where it
    /// belongs — `determinism_harness` compares the partition field-for-field
    /// across two generations of the same seed, and
    /// `province_partition_harness` P6/P7 recompute it from the stored seed.
    /// This matters more than it reads: BL-467 folds a province id into a
    /// battle seed, so a silent partition regression would move battle
    /// outcomes.
    province_partition provinces;

    /// BL-1708 (Ben, 2026-11-19; PROVINCES.md § A province's name): every province's
    /// NAME, keyed by province id. Written once at generation (`name_provinces`,
    /// city_names.hpp, right after the canonical partition) and saved (world_save
    /// v97). A province holding a centre carries that centre's name; every other one a
    /// name coined in its people's tongue. Never hashed: a name moves nothing the sim
    /// computes. Read it through `province_display_name` (province.hpp), which falls
    /// back for a world named before v97.
    faithful_unordered_map<entity_id, std::string> province_name;

    /// Current holder of each province (BL-569, province holder) — one
    /// entity_id per province, POSITIONALLY ALIGNED with `provinces.provinces`
    /// (ascending `province::id` order, the partition's own contract), NOT
    /// indexed by the raw id, which is a derived tile id and not compact.
    /// `null_entity` for a non-land province and for a land province with no
    /// recorded holder. Use `province_holder_for(w, province_id)`
    /// (province.hpp) rather than indexing this directly.
    ///
    /// Seeded once at generation (`seed_province_holders`, called from
    /// `make_hard_coded_world` right after `build_province_partition`) from
    /// `tile_to_nation`'s plurality over each province's tiles. Moved
    /// thereafter by `run_battles` (battle_system.cpp) when a battle closes
    /// decisively — `province_holder[p]` becomes the winner's
    /// `battle_dispatch::field_held_by` — and left untouched by a stalemate; and by
    /// `settle_province_holder` (war.hpp) when a nation occupies most of it unopposed.
    ///
    /// UNLIKE `provinces` ITSELF, this IS folded into `state_hash`: the
    /// partition is generation output and never moves once built, but the
    /// holder is exactly the kind of tick-mutable state the hash exists to
    /// catch a divergence in (the same distinction battles/provinces already
    /// draw, see the note above). Deliberately narrow: `tile_to_nation` (the
    /// territorial map) does NOT follow the holder in war — only a ceding
    /// peace moves the ground (`cede_provinces`, war.hpp; RELATIONS.md § 7).
    /// See docs/military/MILITARY.md § The field.
    std::vector<entity_id> province_holder;

    /// Battles in progress (BL-467) — the record that makes a fight a thing in
    /// the world rather than an answer someone computed. Until this existed both
    /// resolvers were compiled, harnessed and CALLED BY NOTHING.
    ///
    /// KEPT SORTED by (tile, attacker, defender) — `battle_order_less`. That
    /// is the contract, not an implementation detail, and it is load-bearing for
    /// exactly the reason the province partition's ascending-id walk is: the
    /// containers battles are DISCOVERED from (`units`, `corporations`) are
    /// unordered, so the sorted record is where order-independence is recovered.
    ///
    /// FOLDED INTO `state_hash`, unlike `provinces` — and the two decisions are
    /// the same rule applied to different things, not an inconsistency. The rule
    /// is "state_hash folds the fields a TICK may mutate". The partition is
    /// generation output and never moves once built, so folding it would make
    /// every tick hash carry a constant; a battle is created, stepped and ended
    /// BY ticks, so a divergence in it is exactly the kind of divergence the hash
    /// exists to catch. The fold contributes nothing when the list is empty, so a
    /// world that never fights hashes as it always did.
    ///
    /// SAVED (world_save.cpp `w_battle`; BL-536), the attacking stacks in v63's
    /// trailing section.
    std::vector<active_battle> battles;

    /// Proximity-glimpse stamps (BL-099) — the sim day tick at which a player convoy
    /// last passed within `glimpse_radius_au_default` (AU) of this body while completing
    /// an inter-body lane. Sampled once at the discrete completion tick by
    /// record_proximity_glimpses (orbits have already advanced for that frame), so no
    /// past position is ever reconstructed — the fog reads the stamp, never recomputes
    /// geometry. Held off `body_component` (the `corp_market_pools` rationale) to keep the
    /// body's future flat-binary layout untouched. std::map for deterministic iteration.
    /// BL-1882: the FIRST seat's stamps; a seat past the first's are its `seat_view`'s
    /// (read every seat's through `seat_glimpse_ticks`).
    std::map<entity_id, int> body_last_glimpse_tick;

    /// Lazily-built per-body raster index (grid_y*grid_width + grid_x -> tile entity, or
    /// null_entity for an absent cell), for O(1) neighbour lookup in intra-body pathfinding
    /// (BL-077). A derived cache, not authored state: built on first use by body_tile_grid(),
    /// a pure function of the body's tiles (independent of tiles-map iteration order).
    faithful_unordered_map<entity_id, std::vector<entity_id>> body_tile_index;

    /// Route-cost cache for intra-body A* (BL-077), keyed by the ORDERED (body, src, dst) --
    /// a path is directed (BL-1126). A derived cache; invalidated
    /// when road_level changes (road placement, BL-147). Keeps per-Tick per-lane A* off the
    /// dispatch hot path.
    std::map<std::tuple<entity_id, entity_id, entity_id>, logistics_path> astar_cost_cache;

    /// Completed flood fields for intra-body pathfinding, keyed (body, anchor tile) —
    /// see logistics_flood_field. A derived cache with the SAME invalidation contract
    /// as astar_cost_cache (cleared together by invalidate_logistics_caches and on
    /// load); rebuilt lazily by intra_body_path on a pair-cache miss. ~410 KB per
    /// anchor on the 312x145 grid, bounded by the distinct destination centres queried
    /// between invalidations — deliberately spending memory to keep rival road
    /// placement (BL-599) from turning every tick into hundreds of grid searches.
    std::map<std::pair<entity_id, entity_id>, logistics_flood_field> logistics_flood_fields;

    /// BL-1186 (goods cross markets): the LEG-confined siblings of the two caches above —
    /// a land leg never enters water, a sea leg runs port -> water -> port (SUPPLY.md
    /// § Logistical cost: mode is a property of the leg). Flood fields keyed (body, anchor
    /// tile, leg_domain), pair paths keyed by the ORDERED (body, src, dst, leg_domain).
    /// Derived caches with the SAME invalidation contract (invalidate_logistics_caches,
    /// clear_derived_state); kept apart so the unconfined counts the warm-start probes read
    /// stay theirs. Pure functions of the body's tiles.
    std::map<std::tuple<entity_id, entity_id, std::uint8_t>, logistics_flood_field> leg_flood_fields;
    std::map<std::tuple<entity_id, entity_id, entity_id, std::uint8_t>, logistics_path> leg_path_cache;

    /// The keys of the two flood caches above as they stood at the last
    /// invalidate_logistics_caches, so rewarm_flood_fields can rebuild them at once on
    /// worker threads. Derived, never saved or hashed; a key list, not a field.
    std::vector<std::pair<entity_id, entity_id>>                flood_rewarm_keys;
    std::vector<std::tuple<entity_id, entity_id, std::uint8_t>> leg_flood_rewarm_keys;

    /// BL-1505 (SUPPLY.md § A lane does not cross a warring front): the lanes a nation at
    /// war may fly, keyed (party, body, src, dst, kind), and the closed floods behind the
    /// detours, keyed (party, body, anchor, kind). Derived caches, on the logistics caches'
    /// contract, and also stale when a front or a war moves (the two stamps below).
    /// Pure functions of the tiles, the fronts and the wars; never saved, never hashed.
    std::map<std::tuple<entity_id, entity_id, entity_id, entity_id, std::uint8_t>, logistics_path> lane_path_cache;
    std::map<std::tuple<entity_id, entity_id, entity_id, std::uint8_t>, logistics_flood_field> lane_flood_fields;
    std::uint64_t lane_cache_territory = 0;
    std::vector<std::pair<entity_id, entity_id>> lane_cache_wars;

    /// BL-1186: per body, the tiles carrying a BUILT, ACTIVE Port, ascending and unique —
    /// the candidate ends of a sea leg. Derived; cleared with the logistics caches, whose
    /// contract already covers a port completing, idling or being demolished
    /// (building_affects_logistics).
    std::map<entity_id, std::vector<entity_id>> body_port_tiles;

    /// BL-1255: per body, the RAIL NETWORK as the router reads it — the built,
    /// active stations touching live track (ascending tile id), and the track
    /// steps between every pair of them over track no hostile unit cuts (-1 =
    /// not joined). Derived; cleared with the logistics caches; rebuilt when the
    /// cut set it was built under (`cut`, ascending) no longer matches.
    struct rail_network
    {
        std::vector<entity_id>        stations;
        std::vector<std::vector<int>> steps;
        std::vector<entity_id>        cut;
    };
    std::map<entity_id, rail_network> rail_networks;

    /// BL-1843 fix round: THE LOGISTIC POINT BILL'S ROUTE CACHES (lp_bill.hpp
    /// `lp_route_shared`): each body's step table (keyed on `catchment_generation`) and the
    /// tick's route fields, shared by the funding gate, the bill pass, the trade pass and
    /// the AI's trade pricing within a tick. Derived, never saved, never hashed; a copy of
    /// the world starts without it (`world_derived_slot`); emptied by clear_derived_state.
    mutable world_derived_slot<lp_route_shared> lp_route_slot;

    /// Who each nation touches (war.cpp `nations_bordering`), read once per nation and held
    /// until ground changes hands. On the same footing as the slot above.
    mutable world_derived_slot<nation_touch_cache> nation_touch_slot;

    /// BL-1921: the goods each body makes, held fixed while an `import_makers_scope`
    /// (import_rule.hpp) is open, empty otherwise. Never outlives the call that opened it,
    /// so no save, load or command between ticks ever meets one.
    mutable world_derived_slot<import_makers> import_makers_slot;

    /// Per-body LOGISTICS REACH FIELD (BL-323 S2): raster-indexed weighted cost from each
    /// tile to its nearest supply anchor — a city, a port, or an inland logistics hub.
    /// Infinity where no anchor is reachable. A derived cache like the two above, built on
    /// first use by `body_reach_field()` and invalidated wherever `astar_cost_cache` is
    /// (road placement, building placement/demolition), because the same mutations move it.
    ///
    /// One multi-source Dijkstra per body rather than an A* per candidate tile: placement
    /// asks this question for every tile under the cursor, and the armed-build tint asks it
    /// for the whole visible grid at once, so a per-query search would be the wrong shape.
    faithful_unordered_map<entity_id, std::vector<float>> body_reach_cost;

    /// BL-1230 (power crosses markets) — THE POWER GRID, province grain
    /// (LOGISTICS.md § 3a, "The province is the grid's cell"). Wired province id
    /// -> its grid id (the LOWEST wired province id in the grid). A province with
    /// no road tile is dark and absent. A derived cache on the same footing as the
    /// reach field: built lazily by `province_power_grid()`, cleared by
    /// invalidate_logistics_caches (every road write calls it) and by
    /// clear_derived_state, never serialised. `power_grid_built` distinguishes
    /// "not built" from "built, every province dark"; `power_grid_stamp` is the
    /// partition's province count at build, so a partition redrawn under the
    /// cache rebuilds it rather than being read stale.
    std::map<std::uint32_t, std::uint32_t> power_grid_of_province;
    bool        power_grid_built = false;
    std::size_t power_grid_stamp = 0;

    /// BL-1195: the LOGISTICS CACHE GENERATION — a stamp that changes every time the
    /// logistics caches above are dropped (invalidate_logistics_caches,
    /// clear_derived_state). VIEW-ONLY: read by the UI's per-convoy lane cache to know
    /// a re-route happened, and by the simulation only as a staleness stamp
    /// (`lp_route_shared::land_groups`), never as a value. Never serialised, never
    /// hashed, never compared across worlds. Drawn from one process-wide counter
    /// (bump_logistics_cache_generation), so two worlds — a freshly loaded save and
    /// the one it replaced — never share a value.
    std::uint64_t logistics_cache_generation = 0;

    /// BL-1346: THE CATCHMENT GENERATION - a stamp that changes when something the
    /// market ATTRACTION FIELD reads moves: a road laid, cut or migrated, a tile
    /// changing nation (the same-nation fifth is a property of the pair), and later a
    /// centre's pull (BL-1349, BL-1350). `market_for_tile` folds it into the catchment
    /// raster's signature, which is how MARKETS.md's "recompute on change, never on a
    /// clock" is kept.
    ///
    /// IT IS NOT `logistics_cache_generation`, and the distinction cost a cold review to
    /// find: that counter is bumped by every `invalidate_logistics_caches` call site,
    /// several of which sit inside per-building loops that themselves read
    /// `market_for_tile` - a port idling, a state station flipping - so folding it in
    /// made a tick rebuild the field once per such building. A rebuild is a Dijkstra per
    /// centre over the body; the catchment must rebuild when the CATCHMENT's inputs move
    /// and not when a cache was dropped for an unrelated reason.
    ///
    /// Derived, never serialised, never hashed. Drawn from the same process-wide counter
    /// idea as above, so a freshly loaded save never shares a value with the world it
    /// replaced.
    std::uint64_t catchment_generation = 0;

    /// BL-1346: THE ONE WAY TO SET A TILE'S OWNER. `tile_to_nation` is read by the market
    /// attraction field (the same-nation fifth is a property of the tile-centre PAIR), so
    /// a write that forgets `catchment_generation` leaves a stale catchment behind it.
    /// Writing through here makes that impossible to forget; a direct write to the map is
    /// a bug waiting for the next reader of ownership.
    void set_tile_nation(entity_id tile, entity_id nation)
    {
        tile_to_nation[tile] = nation;
        ++catchment_generation;
        ++territory_generation; // BL-1427: the front cache reads it
    }

    /// BL-1772 (MILITARY.md § Occupation; Ben, 2026-11-28): the RIGHTFUL OWNER of every
    /// occupied tile, by tile, ascending. Taken ground belongs to its occupier for the war:
    /// `tile_to_nation` names the occupier (`transfer_tiles`, war.hpp), and only this record
    /// tells occupied ground from owned ground. Every entry names a rightful owner other than
    /// the tile's owner and at war with it (`occupy_on_entry`, `clear_occupation_at_peace`;
    /// the snapshot reader refuses anything else). Saved (v104), hashed when non-empty.
    std::map<entity_id, entity_id> tile_rightful_owner;

    /// The tile's holder - its owner, which an occupier now is - else null_entity: the
    /// map a front reads.
    entity_id tile_controller(entity_id tile) const
    {
        const auto it = tile_to_nation.find(tile);
        return it != tile_to_nation.end() ? it->second : null_entity;
    }

    /// The nation a tile goes home to at peace: its rightful owner if it is occupied,
    /// else its owner. What a war asks about ground (a goal, being abroad) reads this.
    entity_id tile_legal_owner(entity_id tile) const
    {
        if (!tile_rightful_owner.empty())
            if (const auto it = tile_rightful_owner.find(tile); it != tile_rightful_owner.end())
                return it->second;
        return tile_controller(tile);
    }

    /// Is this tile held against its rightful owner (MILITARY.md § Occupation)?
    bool tile_occupied(entity_id tile) const
    {
        return !tile_rightful_owner.empty() && tile_rightful_owner.find(tile) != tile_rightful_owner.end();
    }

    /// Per-body NEAREST LOGISTIC POINT ANCHOR (BL-1117) — see lp_anchor_field. A
    /// derived cache on the same footing as the three above: built lazily by
    /// `nearest_lp_anchor`, cleared by invalidate_logistics_caches and by
    /// clear_derived_state, never serialised. Rebuilt in place when a caller's
    /// anchor pool names a different anchor set than the one it was built over,
    /// so no answer ever depends on what was cached. std::map: ordered, so a copy
    /// or a load cannot reorder it (and it is never iterated by the sim).
    std::map<entity_id, lp_anchor_field> lp_anchor_fields;
    /// BL-1396: a port's sea field, by port TILE - along the lanes since Ben's 2026-10-25
    /// ruling (lp_lane_walk). It reads which tiles carry a lane and which hold a standing
    /// port, and both move only on events that clear it (a lane laid; a port completing,
    /// idling or demolished: building_affects_logistics), so it outlives a tick: without
    /// it every port's flood -
    /// up to ~15,000 tiles at a reach of 100 - was rebuilt every economy tick and every
    /// Throughput-lens frame (cold review). A derived cache like the fields above:
    /// cleared with them by invalidate_logistics_caches and on load, never serialised.
    /// The inner maps are LOOKUP-ONLY (find/count by tile, never iterated on a path
    /// that decides anything), which is why they need not be faithful_unordered_map:
    /// a copy's iteration order cannot reach a result (BL-1034's concern).
    std::map<entity_id, std::unordered_map<entity_id, float>> lp_sea_fields;

    /// Each nation's tech state (BL-1273; RESEARCH.md § Who holds technology):
    /// the held set over the Digitisation tree, the RP pool and the queue —
    /// nation_tech.hpp. The NATION holds technology; a corporation reaches it
    /// through its home nation (`corp_nation_holds`). Keyed by nation entity id,
    /// beside `nation_budgets` and for its reasons: a `std::map` walks ascending
    /// with no sort, and an ABSENT entry is a nation holding nothing with an
    /// empty pool — every nation's state on a fresh world. Written once a
    /// quarter by `advance_research` (the nation step). SERIALISED
    /// (world_save.cpp, format v47) and folded into `state_hash` when non-empty.
    ///
    /// Replaces the per-corporation `earned_techs` / `corp_modifiers` pair and
    /// the four hand-authored tech gates (NR-1022): what they gated is open to
    /// every nation.
    std::map<entity_id, nation_tech_state> nation_tech;

    /// BL-1968 — each nation's deed record (nation_deeds.hpp): months in a row and
    /// things done once, as the quests read them. Written once a month by
    /// `advance_deeds` (the nation step), and by the two events that leave a mark. An
    /// ABSENT entry is an empty record. SERIALISED (world_save.cpp, format v128) and
    /// folded into `state_hash` where a record holds anything.
    std::map<entity_id, nation_deed_record> nation_deeds;

    /// BL-1327 — every space asset, keyed by its entity id (SPACE_ASSETS.md;
    /// space_assets.hpp). A NATION owns each one. A `std::map` so the quarterly
    /// step (`run_space_asset_step`, inside the nation step) walks ascending id
    /// with no sort. Lost assets stay as records. SERIALISED (world_save.cpp, the
    /// v51 trailing section) and folded into `state_hash` when non-empty, so a
    /// world that never launched hashes as it did before this store existed.
    std::map<entity_id, space_asset> space_assets;

    /// BL-1583 — every live station, keyed by its id (== its core asset's id;
    /// stations.hpp). A station whose core is lost is erased by the station step.
    /// SERIALISED (world_save.cpp, v81 station section) and folded into
    /// `state_hash` when non-empty.
    std::map<entity_id, space_station> stations;

    /// BL-1583 — each nation's named station templates, nation then name ascending.
    /// No empty inner map is kept. SERIALISED (v81) and hashed when non-empty.
    std::map<entity_id, std::map<std::string, station_template>> station_templates;

    /// BL-1594 / BL-1595 — every live space unit, keyed by its id (space_units.hpp;
    /// SPACE_FLEETS.md). A lost unit is erased. SERIALISED (v84) and hashed when non-empty.
    std::map<entity_id, space_unit> space_units;

    /// BL-1594 — each nation's live space-unit design per hull (`space_hull` value),
    /// nation then hull ascending; no empty inner map. SERIALISED (v84), hashed when non-empty.
    std::map<entity_id, std::map<uint8_t, space_design>> space_unit_designs;

    /// BL-1819 — each nation's labels on its space designs (a name, obsolete), nation
    /// then hull ascending; only labels off their default, only for a hull with a
    /// saved design; no empty inner map. SERIALISED (v109), hashed when non-empty.
    std::map<entity_id, std::map<uint8_t, space_design_label>> space_design_labels;

    /// BL-1828 — every space hull under construction, keyed by the id it will join
    /// under (space_units.hpp `space_raise_order`; SPACE_FLEETS.md § Raising and
    /// launching). SERIALISED (v110), hashed when non-empty.
    std::map<entity_id, space_raise_order> space_raises;

    /// BL-1595 — each station Dock's propellant stock (good units), ascending
    /// station id; only stations holding stock > 0. SERIALISED (v84), hashed when non-empty.
    std::map<entity_id, float> station_depot_stock;

    /// Ben, 2026-12-28 (orbital_market.hpp; SPACE_ASSETS.md § The orbital market): each body's
    /// orbital market, keyed by the BODY's id; only bodies with a station. SERIALISED (v128),
    /// hashed when non-empty.
    std::map<entity_id, market_component> orbital_markets;
    /// Haul weight each station's Dock has passed since the month's launches began.
    /// SERIALISED (v128), hashed when non-empty.
    std::map<entity_id, float> station_dock_used;
    /// Credits each nation is owed for goods sold in orbit, paid at the next clear with its
    /// trade sales. SERIALISED (v128), hashed when non-empty.
    std::map<entity_id, float> orbital_sales;

    /// Ben, 2026-12-29 (rocket_trade.hpp; TRADE.md § Unloading): landed rocket cargo still to
    /// reach a shelf, keyed (nation, market or orbital market's body, good). SERIALISED (v128),
    /// hashed when non-empty.
    std::map<std::tuple<entity_id, entity_id, resource_type>, rocket_hold> rocket_holds;

    /// BL-1597 — every open space battle and the newest closed ones (the battle
    /// reports), keyed by id (space_battle.hpp; SPACE_FLEETS.md § Battles).
    /// SERIALISED (the trailing section after the space units); hashed when non-empty.
    std::map<uint32_t, space_battle> space_battles;
    /// BL-1597 — the next battle id. SERIALISED; hashed with the battles when non-zero.
    uint32_t next_space_battle_id = 0;
    /// BL-1600 — each nation's mapped and prospected regions of each body off the
    /// home world, keyed (nation, body) ascending (components.hpp
    /// `body_survey_knowledge`; survey_system.hpp § Mapping, then prospecting).
    /// SERIALISED (world_save.cpp, the BL-1600 section) and hashed when non-empty.
    std::map<std::pair<entity_id, entity_id>, body_survey_knowledge> survey_knowledge;
    /// The retired Hauler's cargo store (BL-1923; space_convoy.hpp), kept so a check can
    /// write an old stream. NOTHING IN THE GAME READS OR WRITES IT. Neither saved nor hashed: an old
    /// stream's records are dropped as they are read (world_save.hpp, the v87 paragraph).
    std::map<entity_id, space_haul> space_hauls;
    /// BL-1920 - every rocket in flight and every standing rocket order, keyed by an id
    /// drawn from `next_rocket_id` (rocket_trade.hpp; TRADE.md § Trade between bodies:
    /// rockets). SERIALISED (v122), hashed when non-empty.
    std::map<uint32_t, rocket_flight> rocket_flights;
    std::map<uint32_t, rocket_order>  rocket_orders;
    /// BL-1926 - how each Lander's flight ended, oldest first (rocket_trade.hpp
    /// `lander_report`), for the player's notice. TRANSIENT: never saved, never hashed,
    /// and nothing in `world/*` reads it.
    std::vector<lander_report> lander_reports;
    /// The next id for either; nonzero and never reused. SERIALISED with them.
    uint32_t next_rocket_id = 1;
    /// BL-1598 — the debris level at each orbital node holding any (debris.hpp;
    /// SPACE_ASSETS.md § Debris), node order; only levels above `k_space_debris_floor`.
    /// SERIALISED (world_save.hpp's BL-1598 block, with each asset's wear and each
    /// open battle's quiet days); hashed when any is non-empty.
    std::map<orbital_node, float> space_debris;
    /// BL-1599 — each space unit's standing bombard order, keyed by the unit's id
    /// (space_bombard.hpp; SPACE_FLEETS.md § Bombardment and fire at orbit).
    /// SERIALISED (world_save.hpp's BL-1599 block), hashed when non-empty.
    std::map<entity_id, space_bombard_order> space_bombard_orders;
    /// BL-1601 — every off-world base, keyed by its population centre's id
    /// (offworld_base.hpp; NATIONS.md § Off-world bases). The centre names its tile,
    /// the tile its body and owner. SERIALISED (world_save.hpp's BL-1601 block),
    /// hashed when non-empty.
    std::map<entity_id, offworld_base> offworld_bases;
    /// BL-1606 — the space firsts taken, keyed by `space_first_kind` (space_firsts.hpp;
    /// ERAS.md § Firsts): who took each and when. A first is never taken twice.
    /// SERIALISED (world_save.hpp's BL-1606 block), hashed when non-empty.
    std::map<uint8_t, space_first_record> space_firsts;

    /// Enacted and un-enacted laws (BL-343). A world-level list rather than a
    /// per-corp one: a law is enacted over the world and charged to whoever it
    /// applies to, which is what makes it a governing-body instrument rather
    /// than a corporate setting (BL-094). A `std::vector` in authored order;
    /// evaluation order is therefore fixed and the money loop is deterministic.
    std::vector<law> laws;

    /// Per-body market index (BL-356): body -> its markets in ascending id order.
    /// A derived cache like body_tile_index, serving market_for_tile / clear_markets
    /// (market_clearing.cpp) so the hot read path stops rebuilding the grouping per
    /// call. Rebuilt when the stamp below stops matching the market set — markets
    /// are created at runtime but never destroyed, and every market is an entity,
    /// so count + the allocator cursor catches every mutation in O(1) (BL-1079:
    /// the stamp was count + max id, and the max id cost a walk of every market
    /// per call). Mutable so the const read path (market_for_tile) can refresh it.
    mutable faithful_unordered_map<entity_id, std::vector<entity_id>> body_market_index;
    mutable std::size_t   body_market_index_count  = 0; ///< markets.size() at build.
    mutable std::uint32_t body_market_index_cursor = 0; ///< next_entity_id() at build.
    /// BL-1125: body -> its FOLDED markets' ids, ascending; rebuilt with
    /// `body_market_index` (same stamp; `fold_market_into` resets it).
    mutable faithful_unordered_map<entity_id, std::vector<entity_id>> body_folded_index;
    /// BL-1125: body -> a digest of what routing reads on it (its standing
    /// markets' ids and centres, its folded markets' ids, centres and
    /// absorbers), recomputed with `body_market_index`. The route raster below
    /// rebuilds only when this moves, so an unrelated entity creation (which
    /// restamps the index) costs O(markets), never a re-route of every tile.
    mutable faithful_unordered_map<entity_id, std::uint64_t> body_market_sig;
    /// BL-1125: body -> its catchment raster (`body_route_cache`), so
    /// `market_for_tile` is O(1) in play. Derived, never saved; cleared by
    /// clear_derived_state.
    mutable faithful_unordered_map<entity_id, body_route_cache> body_route_index;

    /// Per-body population-centre index (BL-1050): body -> its centres in
    /// ASCENDING ID ORDER. The same derived cache as `body_market_index` above
    /// and for the same reason, one rung sharper: `body_mean_habitability`
    /// (budget_system.cpp) is called per building per tick and per build
    /// candidate, and without this each call walks EVERY centre in the world and
    /// hashes twice per centre to find the handful on one body. That cost is
    /// older than the index — budget_system's own `hab_cache` exists to blunt it
    /// at one call site — and BL-1050's sorted walk sits on top of it.
    ///
    /// The ascending order is the point, not a convenience: the mean is a float
    /// sum, so the summation order must be a property of the ids and never of
    /// `population_centres`' layout, which a load rebuilds and another standard
    /// library lays out differently again.
    ///
    /// THE STAMP IS O(1), unlike the market index's: the count plus the entity
    /// allocator's cursor, never a walk for a max id — a per-call walk of 5417
    /// centres is the cost this index exists to remove. Population centres are
    /// written once by `generate_population_centres` and never created, erased or
    /// moved between bodies afterwards (a razed centre keeps its entry and its
    /// tile), so the count alone would already catch every mutation today; the
    /// cursor is what closes an erase paired with an insert, since no insert can
    /// happen without moving it. `population_centre_tile` is written alongside
    /// `population_centres` and shares that lifetime. Mutable so the const read
    /// path can refresh it.
    mutable faithful_unordered_map<entity_id, std::vector<entity_id>> body_centre_index;
    mutable std::size_t   body_centre_index_count  = 0; ///< population_centres.size() at build.
    mutable std::uint32_t body_centre_index_cursor = 0; ///< next_entity_id() at build.

    // THE ORDER BOOK RETIRED (BL-1265; MARKETS.md § The shelf economy, Ben
    // 2026-10-10): no standing buy or sell orders — everyone buys at the posted
    // price, under the fair-price ceiling, and production is sold on landing.
    // Procurement (below) is not the order book and stays.

    /// BL-1266 (TRADE.md § A trade) — every MANUAL trade, world-wide, in the
    /// order it was set: the order each owner's reserved points are spent in.
    /// Written only through the `set_trade` / `clear_trade` corp verbs; read by
    /// `run_trades` every tick. Auto trade is not stored: it is chosen afresh
    /// each tick from prices. A `std::vector`, insertion-ordered like
    /// `convoys`; erasure is by `id`, so a removal never renumbers a survivor.
    std::vector<standing_trade> trades;

    /// Next stable trade handle. Save-format state: a load followed by a new
    /// trade must not mint an id a live trade already holds. Monotonic.
    uint32_t next_trade_id = 1;

    /// Allocate the next stable trade id (always nonzero). Deterministic: a
    /// plain counter, in command-application order.
    uint32_t allocate_trade_id() { return next_trade_id++; }

    /// Live procurement quotes (BL-350) — the answer to `request_quote`,
    /// before `accept_quote` converts one into a `procurement_contract`. A
    /// parallel object to the order book, not an entry in it (that item's
    /// Q4) — see procurement_quote's own comment.
    std::vector<procurement_quote> procurement_quotes;

    /// Accepted procurement contracts, paced like a BL-095 build: a deposit
    /// debited at accept_quote, the remainder drawn across `lead_time_ticks`,
    /// delivered to the buyer's pool on completion. See procurement_contract.
    std::vector<procurement_contract> procurement_contracts;

    /// Next stable procurement handle (quotes and contracts share one
    /// namespace — the same "stable across erase, unlike a vector index"
    /// contract as `next_order_id`).
    uint32_t next_procurement_id = 1;
    uint32_t allocate_procurement_id() { return next_procurement_id++; }

    /// BL-1418 (RELATIONS.md § 3 Embargo): every embargo in force, as the pair
    /// (author nation, embargoed nation). Presence means the author refuses the
    /// embargoed nation's cargo landing in any market on the author's ground
    /// (`embargo.hpp`); one-way, so (B, A) is B's own embargo. Written only by
    /// `set_embargo` (the `set_embargo` verb). Replaced the corp-keyed
    /// `corp_embargo_conditions` predicate store, which nothing authored and which
    /// retired with the corporations; a pre-v70 stream's entries are dropped.
    /// Serialised (v70 trailing section); a `std::set`, so ascending as held.
    std::set<std::pair<entity_id, entity_id>> nation_embargoes;

    /// THE RELATIONAL SUBSTRATE (BL-545): one directed, continuous, DERIVED
    /// value from an observer to a subject, on two dimensions (Access, Trust),
    /// at every grain — corp->corp, nation->corp, nation->nation alike.
    /// `sentiment.hpp` owns the meaning; this field is the ONLY join between
    /// that translation unit and the world, and it is one-directional on
    /// purpose: sentiment.cpp is never handed a `world&`, so it cannot reach a
    /// stance table (THE INVARIANT — sentiment informs a declaration, it never
    /// makes one).
    ///
    /// BL-546 (2026-08-23) folded `corp_reputation` into it. There is no
    /// second store: procurement reputation is the TRUST dimension at
    /// (buyer, supplier) grain, read through `procurement_reputation` below
    /// and written through `note_conduct`. A `std::map` inside, so every walk
    /// is a sorted walk over ids (BL-158).
    sentiment_table sentiment;

    /// BL-1458 (RELATIONS.md § Who emits each factor): conduct observed since
    /// the last fold, gathered by every emitter (`sentiment_emitters.hpp`) and
    /// folded ONCE a tick, as one canonicalised batch, at the end of
    /// `run_economy_step`. Conduct between ticks (a battle day, an accepted
    /// friendship) waits here for that fold, so the queue crosses the save seam
    /// (world_save_version 68). Gather order is never observable: the fold
    /// sorts the batch before it folds it.
    std::vector<sentiment_event> sentiment_pending;

    /// BL-1458: the value of cargo landed this tick per (shipper nation,
    /// receiving nation) — a convoy's owner nation and its destination
    /// market's nation, foreign pairs only. Turned into one `trade_conducted`
    /// per party per pair at the fold, then cleared. Saved (v68).
    std::map<std::pair<entity_id, entity_id>, float> sentiment_trade_landed;

    /// BL-1432: each (shipper, receiver) pair's trade streak across folds, so a
    /// pair whose trade STOPPED can be told from one whose convoys merely missed
    /// a tick (`trade_severed`'s window, `sentiment_trade_streak`). Only pairs
    /// with something to remember are held. Saved (v68).
    std::map<std::pair<entity_id, entity_id>, sentiment_trade_streak> sentiment_trade_streaks;

    /// BL-350's Q3 counterparty reputation, as a VIEW rather than a store
    /// (BL-546). Reputation IS sentiment's Trust dimension from the BUYER
    /// toward the SUPPLIER — directed, keyed exactly as `corp_reputation` was,
    /// and neutral (0) for a pair that has never dealt.
    ///
    /// The single read point. `request_quote`'s floor test reads this, and
    /// nothing else reads the axis today; because the row DECAYS toward
    /// neutral, "below the floor" is a temporary state and no consumer may
    /// treat it as terminal (BL-391, dissolved rather than special-cased).
    ///
    /// @param buyer    The corp forming the opinion (the observer).
    /// @param supplier The corp it is about (the subject).
    /// @return         Trust, or 0 for an absent row.
    float procurement_reputation(entity_id buyer, entity_id supplier) const
    {
        return sentiment_toward(sentiment, buyer, supplier).trust;
    }

    /// Record ONE occurrence of observable conduct against the substrate, at
    /// the moment it happens. The single write point, so the two procurement
    /// writers cannot drift from one another or from the authored weights.
    ///
    /// Applied immediately rather than queued: the pre-BL-546 reputation
    /// writers mutated in place, and a queue would have delayed a cancellation
    /// by a tick — a behaviour change this migration is required not to make.
    /// The tick's own decay half runs at the head of `run_economy_step`, so
    /// "decay first, then this tick's conduct" still holds.
    ///
    /// @param p         Authored factor weights (recipe_registry::sentiment()).
    /// @param observer  Who forms the opinion.
    /// @param subject   Who it is about.
    /// @param kind      Which authored row of conduct this is.
    /// @param magnitude Occurrence count / natural size; 1.0 is "once".
    void note_conduct(const sentiment_params& p, entity_id observer, entity_id subject,
                      sentiment_factor_kind kind, float magnitude = 1.0f)
    {
        apply_sentiment_events(sentiment, p,
                               { sentiment_event{ observer, subject, kind, magnitude } });
    }

    /// Corp stance (BL-448): the directed hostility map, keyed (from, to) —
    /// presence means `from` has declared hostile toward `to`; absence means
    /// no such declaration, NOT "not hostile" in the other direction. Not
    /// `standing.{hpp,cpp}` (BL-262's coarse power read — a different axis).
    /// std::set, not a bool-valued map — presence alone is the fact; there is
    /// nothing else to store per entry. See src/world/stance.hpp for the
    /// verbs and the two-table HYBRID rationale (Ben, 2026-08-17, NR-302).
    std::set<std::pair<entity_id, entity_id>> corp_hostile_pairs;

    /// Corp stance (BL-448): the symmetric, ACCEPTED friendship table, keyed
    /// canonical (min id, max id) — order-independent by construction. A row
    /// here is always evidence both corps chose it (reached only via
    /// offer_friendship + accept_friendship). Declaring hostility between the
    /// pair dissolves the row atomically — see stance.hpp's declare_hostile.
    std::set<std::pair<entity_id, entity_id>> corp_friend_pairs;

    /// Corp stance (BL-448): PENDING friendship offers, keyed directed
    /// (offerer, target). Deliberately a separate table from
    /// `corp_friend_pairs` (invariant 1 in stance.hpp) — an unaccepted offer
    /// must never be readable as a friendship by any consumer that only
    /// checks the friendship table.
    std::set<std::pair<entity_id, entity_id>> corp_friend_offers;

    /// WARS (BL-1459, BL-1428; RELATIONS.md § 7). war.hpp owns the meaning. One
    /// open war per pair, keyed (declarer, defender); `war_between` looks it up in
    /// either direction. A `std::map`, so every walk is ascending (declarer, defender).
    /// Saved (world_save_version 69) and folded into `state_hash` when non-empty.
    std::map<std::pair<entity_id, entity_id>, war_record> wars;

    /// Truces, keyed canonical (min id, max id) -> the econ tick the truce
    /// expires: it stands while `current_econ_tick < expiry`. A truce bars either
    /// party declaring on the other. Saved (v69).
    std::map<std::pair<entity_id, entity_id>, int32_t> truces;

    /// The one pending peace offer a war may carry, keyed by the war's key
    /// (declarer, defender). A pending offer is not a peace (the friendship-offer
    /// precedent, § 1). Saved (v69).
    std::map<std::pair<entity_id, entity_id>, peace_offer> peace_offers;

    /// BL-1480 (Ben, 2026-11-03, NR-1120): the last REFUSED peace offer per
    /// (offerer, receiver) of an open war -> the econ tick it was refused. The
    /// offerer may not offer again in that war while `current_econ_tick - tick <
    /// k_war_offer_cooldown_ticks`. Erased when the war closes. Saved (v75).
    std::map<std::pair<entity_id, entity_id>, int32_t> peace_refusals;

    /// BL-1706 (wars draw in allies; RELATIONS.md § Joining a war): pending requests
    /// to join a war, keyed (war key, asker); refused requests' ticks, keyed the same
    /// (cooldown `k_war_offer_cooldown_ticks`); and pending SEPARATE peace offers
    /// between a joiner and the other side's leader, keyed (joiner, leader). Each
    /// erased when its war closes or its joiner leaves. Saved (world_save_version 97).
    std::map<war_join_key_t, join_request> join_requests;
    std::map<war_join_key_t, int32_t> join_refusals;
    std::map<std::pair<entity_id, entity_id>, peace_offer> separate_peace_offers;

    /// Closed wars, in close order — the record a peace closes into. Saved (v69).
    std::vector<war_history_entry> war_history;

    /// Provinces ceded at a peace, in cession order — what the LOST GROUND
    /// justification reads. Saved (v69).
    std::vector<province_cession> province_cessions;

    /// A nation's exhaustion carried out of its closed wars, decaying while it is
    /// in no open war (war.hpp § nation_war_exhaustion). Absent = 0. Saved (v69).
    std::map<entity_id, float> war_exhaustion_residual;

    /// Strategic AI decision log (BL-202): a fixed 256-entry ring of the most
    /// recent corp commands + score rationale, in deterministic application
    /// order. Derived observability (the chat feed / harness read it), not
    /// save-format state — it does not join the serialisation seam.
    corp_decision_ring ai_decisions;

    /// The exchange record (BL-685): a ring of the most recent realised
    /// exchanges, appended one row per exchange by `clear_markets` in its own
    /// deterministic clearing order. Authority: docs/economy/MARKETS.md
    /// § The exchange record.
    ///
    /// The opposite call to `ai_decisions` one line above, and the contrast is
    /// the point: a decision is observability, an exchange is a thing that
    /// HAPPENED to the player's balance and their stock. So this IS save-format
    /// state and travels in the world snapshot — a loaded campaign opens with
    /// its trade history intact rather than a blank ledger.
    ///
    /// It carries REVENUE and no margin, structurally — see `exchange_record`
    /// in components.hpp for why a profit column cannot be derived here.
    ///
    /// DELIBERATELY NOT IN `state_hash` (below). The hash canonicalises the
    /// state a divergence would show up IN — balances, dials, resolved prices,
    /// pools, the order book — and this ring is a pure downstream observation of
    /// exactly those: an exchange that differed between two runs differed
    /// because a price, a pool or an order did, and the hash already sees that.
    /// Folding it in would add no detection and would move every golden hash
    /// (`tools/verify/spectator_determinism.cpp` among them) for a quantity that
    /// is a consequence rather than a cause. `exchange_record_harness` asserts
    /// the ring's own run-to-run identity directly instead.
    exchange_record_ring exchanges;

    /// Authored effective workforce supply per (corp, body) — Layer 4 step 1 of the
    /// labour-pool model (docs/economy/POPULATION.md § Workforce model). Absent
    /// entries fall back to `default_workforce_supply`; population centres replace
    /// this authored value with a population-derived figure in step 2. Held off the
    /// component structs (the `corp_market_pools` rationale) so the economy stays on
    /// disjoint files.
    static constexpr float default_workforce_supply = 3.0f;
    std::map<std::pair<entity_id, entity_id>, float> workforce_supply_overrides;

    /// Effective workforce available to `corp` on `body` this tick. The labour the
    /// corporation's buildings on that body contend for under the pool model.
    ///
    /// @param corp Corporation entity id.
    /// @param body Body entity id.
    /// @return     Authored supply if present, else `default_workforce_supply`.
    float workforce_supply(entity_id corp, entity_id body) const
    {
        const auto it = workforce_supply_overrides.find(std::make_pair(corp, body));
        return (it != workforce_supply_overrides.end()) ? it->second : default_workforce_supply;
    }

    /// Tick-boundary state hash (BL-204): an FNV-1a checksum over a deterministic
    /// canonicalisation of the econ-tick snapshot — every corporation's balance
    /// and `is_player` flag with `player_entity` (the seat), every building's dial
    /// state (workforce target/assigned/auto, recipe, decommissioned,
    /// ticks_remaining), every market's resolved price array, every corp/body
    /// stockpile pool, and the order book. Sorted by entity id
    /// (map/unordered_map iteration order is not itself trusted) so two
    /// structurally-identical worlds hash identically regardless of container
    /// internals — with the deliberate exception of the order book, whose *stored*
    /// sequence is itself state (price-time priority), so it is hashed as stored.
    ///
    /// Two roles, one function: (1) today, a same-seed-two-runs regression primitive
    /// for the AI skill harness (BL-204) — a divergence flags a determinism leak in
    /// the corp-AI seam; (2) later, the lockstep desync detector floated in
    /// MULTIPLAYER_PRINCIPLES.md — a remote peer's hash mismatch at a tick boundary
    /// is the desync signal. `tick` is folded in so a hash is tick-scoped (comparing
    /// hashes across different ticks is meaningless by construction).
    ///
    /// THE SEAT IS THE ONE FOLDED FIELD A TICK NEVER MOVES (BL-1082, Ben's ruling
    /// of 2026-09-24). The rule this header states elsewhere — "state_hash folds
    /// the fields a TICK may mutate" — stands for everything else; the seat is
    /// folded because a different pick on the same world is a different campaign,
    /// and a hash that could not tell two seats apart could not say that (seed,
    /// pick) reproduces the seat (`tools/verify/seat_pick_check.js`,
    /// `scripts/verify/seat_pick.lua` S5). Two picks on one world hash apart;
    /// the same pick, or the draw and a pick of the drawn firm, hash alike.
    /// BL-1899: the seats past the first (`extra_seats`) are folded after it
    /// ONLY WHEN THERE ARE ANY (a tag, the count, the ids in seat order), so a
    /// one-seat or seatless world hashes exactly as it did before the set.
    ///
    /// @param tick The sim day tick this snapshot is taken at (folded into the hash).
    /// @return An FNV-1a 64-bit checksum of the canonicalised snapshot.
    uint64_t state_hash(int tick) const;

    // --- Save-format access to the id counter (BL-536) -----------------------
    //
    // The allocator's cursor is SAVE STATE, for the same reason `next_order_id`
    // and `next_convoy_id` are and say so: a load that restarted allocation at 1
    // would hand out ids that live entities already hold, and the collision would
    // surface as one entity silently becoming another. It stays private, with a
    // reader and a restorer either side of the seam rather than a public field —
    // nothing but the serialiser has any business setting it.

    /// The next id `create_entity` will hand out. For the serialiser only.
    /// @return The allocator's current cursor.
    uint32_t next_entity_id() const { return m_next_id; }

    /// Restore the allocator's cursor on load. For the serialiser only.
    ///
    /// Clamped up to 1 rather than trusting the stream: a zero would make the
    /// next `create_entity` return `null_entity`, which every consumer reads as
    /// "no entity". A corrupt stream should fail its own guards long before
    /// this, and if one gets here it must not produce a world that looks valid.
    ///
    /// @param next Cursor read from the snapshot.
    void set_next_entity_id(uint32_t next) { m_next_id = (next < 1u) ? 1u : next; }

private:
    uint32_t m_next_id = 1; ///< Zero is null_entity; live IDs start at 1.
};

/// BL-1195: stamp @p w with a fresh logistics cache generation (see
/// world::logistics_cache_generation). The counter is process-wide and only ever
/// grows, so no two invalidations — on any world — share a value. View-only: the
/// simulation never reads it, so it cannot touch determinism.
inline void bump_logistics_cache_generation(world& w)
{
    static std::atomic<std::uint64_t> s_next{1};
    w.logistics_cache_generation = s_next.fetch_add(1, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Ownership accessors (BL-068 — competitor information asymmetry)
// ---------------------------------------------------------------------------
// Ownership lives in `nation_component::state_assets` (BL-1407: the forward list
// of owned buildings); there is no reverse index, so these scan the nations.
// Read-side only — no stored backing, no tick, no determinism impact. A reverse
// `building_to_corp` map is the natural O(1) backing if profiling ever warrants;
// the accessor is the stable seam either way.

// ---------------------------------------------------------------------------
// Shelf helpers (BL-1265 — the shelf economy). Defined in market_clearing.cpp,
// beside `market_for_tile`, whose catchment partition they resolve through.
// ---------------------------------------------------------------------------

/// The lowest-id market on @p body, or `null_entity` when the body has none —
/// for a caller that genuinely names no tile.
entity_id market_on_body(const world& w, entity_id body);

/// The body a market sits on, or `null_entity` for an unknown market.
entity_id market_body(const world& w, entity_id market);

/// A corporation's HOME market on @p body — the shelf it buys from and lands
/// on when nothing names a tile (a hire, a procurement delivery): the market
/// of its HQ tile if the HQ is on @p body, else of its lowest-id building
/// there, else `market_on_body`. `null_entity` when the body has no market.
entity_id corp_home_market(const world& w, entity_id corp, entity_id body);

/// The corporation's home market on its own HQ's body (`corp_home_market`
/// there), or `null_entity` for a corp with no HQ on a body with a market.
entity_id corp_hq_market(const world& w, entity_id corp);

/// The markets @p corp SITS IN: every market whose catchment holds one of its
/// buildings, ascending id, each once. The shelves "the corporation's stock" is
/// read from now corporations hold none (MARKETS.md § The shelf economy).
std::vector<entity_id> corp_markets(const world& w, entity_id corp);

/// The stock of good @p r on the shelves of the markets @p corp sits in
/// (`corp_markets`), summed ascending. What a reading of "what the corporation
/// holds" means under the shelf economy: what it can buy where it stands.
float corp_shelf_stock(const world& w, entity_id corp, std::size_t r);

/// BUY @p qty of good @p r off the shelves of the markets @p corp sits in,
/// lowest market id first, at each shelf's POSTED price, debiting the buyer's
/// balance now (a purchase outside the economy step, such as a hire). Buys only
/// where the fair-price ceiling admits the shelf (@p reservation_mult; 0 = the
/// ceiling is off). Returns the units bought (at most @p qty); the caller
/// checks `corp_shelf_stock` first when it needs all-or-nothing.
float buy_from_corp_shelves(world& w, entity_id corp, std::size_t r, float qty,
                            float reservation_mult);

/// GENERATION ONLY (CORPORATION_GENERATION.md § Pass 4b): add @p stock to
/// @p corp's opening stockpile, held in `world::gen_opening_stock` until
/// `place_opening_stock` puts it on the shelves. Generation's one door for an
/// opening stockpile; every generation site that seeds one calls it.
void seed_opening_stock(world& w, entity_id corp, const std::array<float, resource_count>& stock);

/// GENERATION ONLY: place every corporation's held opening stock on the
/// shelves of the markets it sits in, split over them by how many of its
/// buildings each market's catchment holds (ascending market id; the HQ market
/// alone when it has no building on a market), and empty
/// `world::gen_opening_stock`. No money moves: the stock is the market's from
/// then on (MARKETS.md § The shelf economy). A corporation with no market at
/// all places nothing. Idempotent; called once the markets stand, and again
/// (as a no-op, or for a roster regenerated since) before the first tick.
void place_opening_stock(world& w);

/// GENERATION ONLY: take @p corp's placed opening stock back OFF the shelves it
/// was placed on (`world::gen_opening_placed`) into `world::gen_opening_stock`,
/// so a later `place_opening_stock` places it where the corporation then
/// stands — or a roster removal erases it with the corporation. Before any
/// tick the shelves still hold exactly what was placed; the take is clamped at
/// the shelf regardless. A no-op for a corporation with nothing placed.
void unplace_opening_stock(world& w, entity_id corp);

/// True iff @p building is owned by the player's NATION (BL-1407: the player IS
/// its nation). The single branch point for the visibility rule (BL-068):
/// everything not player-owned is treated uniformly as a rival.
///
/// @param w        Read-only world state.
/// @param building Building entity id to test.
/// @return         Whether the player's nation lists it in `state_assets`.
bool is_player_owned(const world& w, entity_id building);

// ---------------------------------------------------------------------------
// BL-1407 — every building is a NATION's (NATIONS.md § What a nation owns)
// ---------------------------------------------------------------------------
// A building is owned outright by the nation whose ground it stands on and is
// listed in that nation's `state_assets`; the corporation (private industry)
// is deleted. Every economy flow keyed by "owner" (landings, purchases, wants,
// labour pools, cash flows) takes a nation id; money lands on its `treasury`.
// The helpers below keep their owner-generic names so a call site reads the
// same; their only owner kind is the nation.

/// Which kind of actor owns a building. BL-1407: only a nation (the value 1,
/// the retired corporation's, is not reused).
enum class owner_kind : std::uint8_t
{
    none        = 0, ///< Unowned (or the building does not exist).
    nation      = 2, ///< In a nation's `state_assets`.
};

/// A building's owner, as kind + id.
struct building_owner
{
    owner_kind kind = owner_kind::none;
    entity_id  id   = null_entity;
};

/// Resolve @p building's owner. Linear in the nations' asset lists.
building_owner building_owner_of(const world& w, entity_id building);

/// The nation that owns @p building, or null when nobody does.
entity_id owner_nation_of(const world& w, entity_id building);

/// The asset list of NATION @p owner (`state_assets`), or null for anything else.
const std::vector<entity_id>* assets_of(const world& w, entity_id owner);
std::vector<entity_id>*       assets_of(world& w, entity_id owner); ///< BL-1402: the writable twin

/// Every economic owner in one ascending-id list: every nation holding a
/// building. The visit order of every per-owner walk in the economy step.
std::vector<entity_id> economic_owner_ids(const world& w);

/// The nation an owner's buildings answer to for national effects (the tech
/// tree's modifiers, the qualified pool): the nation itself; null otherwise.
entity_id owner_home_nation(const world& w, entity_id owner);

/// The money an owner pays from — a nation's `treasury`; null otherwise. A
/// caller must respect "the nation never runs into debt": read `purse_room_of`.
float*       purse_of(world& w, entity_id owner);
const float* purse_of(const world& w, entity_id owner);

/// What @p owner may commit now: a nation's UNCOMMITTED treasury
/// (state_industry.hpp), never below zero. 0 for anything else.
float purse_room_of(const world& w, entity_id owner);

/// BL-1452: the same room WITHOUT the settle's surplus cap - for a RUNNING cost a
/// nation owes whatever its surplus (the active-LP credit its units' supply draws).
/// Every spend a scorer or a command chooses reads `purse_room_of`.
float purse_room_ungated_of(const world& w, entity_id owner);

/// True when nation @p owner holds @p building (`state_assets`).
bool owner_holds(const world& w, entity_id owner, entity_id building);

/// BL-1402 / BL-1407: the entity the player ACTS as - its nation, which
/// `world::player_entity` names (Ben, 2026-10-23: the player is its nation).
entity_id player_actor(const world& w);

// ---------------------------------------------------------------------------
// BL-1899 — the seat set (MULTIPLAYER_PRINCIPLES.md § Seats, § Preserve now 5)
// ---------------------------------------------------------------------------
// Up to six humans sit in one world, one major each. The set is
// `world::player_entity` (the first seat) followed by `world::extra_seats`. A
// SIMULATION reader — the AI prohibition, a seat-only verb, the seat's dial,
// anything that writes state — asks membership; a VIEW reader asks the app-side
// viewing nation (src/core/viewer.hpp), never the world.

/// The most seats one world holds (six humans, one major each).
inline constexpr std::size_t k_max_seats = 6;

/// True iff @p id holds a seat: it is not null and is `player_entity` or one of
/// `extra_seats`. Raw membership, like the `id == w.player_entity` test it
/// replaces: under --spectate the anchor still answers true, and the callers
/// that must see nobody seated there consult their `spectating` flag first, as
/// they did before the set existed.
///
/// BL-1880: a seat HELD BY THE RIVAL LAYER (`world::rival_held_seats`, its human
/// dropped) answers false: while held, the nation is a rival major to every
/// simulation reader - the scorer's actor set, the reflexes, the seat-only
/// verbs. `holds_seat` is the raw membership a dropped seat keeps.
bool is_seated(const world& w, entity_id id);

/// BL-1880: raw membership of the seat set, held by the rival layer or not -
/// for what the seat itself owns while its human is away: the seat count, the
/// seat's view stores (survey mirror, glimpses, its exchange rows).
bool holds_seat(const world& w, entity_id id);

/// BL-1880: true iff @p id is in `world::rival_held_seats`.
bool is_rival_held(const world& w, entity_id id);

/// The seat set in seat order: `player_entity` when not null, then every extra
/// seat. Empty with nobody seated. BL-1880: a seat held by the rival layer is
/// left out (see `is_seated`).
std::vector<entity_id> seated_nations(const world& w);

// ---------------------------------------------------------------------------
// BL-1882 — per-seat views (MULTIPLAYER_PRINCIPLES.md § Preserve now 5 and 6)
// ---------------------------------------------------------------------------
// The geographic fog mirror, the proximity glimpses, the sea map's sightings and
// the trade-flow window are one per SEAT. The first seat's live where they always
// did; a seat past the first's live in `world::seat_views`. A SIMULATION writer
// passes the seat that owns the event (the convoy's nation, the mapping nation);
// a SCREEN reader passes the nation its client looks from (`viewing_seat`,
// src/core/viewer.hpp). Any id that is not a seat past the first - the first
// seat, null, a rival - reads the first seat's slot, exactly the read every
// caller made before the seat set (so --spectate's anchor reads as before).

/// True iff @p id is a seat PAST THE FIRST (`world::extra_seats`), so its views
/// live in `world::seat_views` rather than the first seat's slots.
bool is_extra_seat(const world& w, entity_id id);

/// What campaign start seeds a body's fog mirror to (`init_survey_states`): the
/// home world and the star `surveyed` whole, every other body `hidden`.
survey_state seat_survey_default(const world& w, entity_id body);

/// The fog mirror @p seat sees for @p body: `body_component::survey` for the
/// first seat (and any id that is not a seat past the first), the seat's own
/// entry otherwise (`seat_survey_default` while it has none). A copy, so an
/// absent entry needs no storage.
survey_state seat_survey_of(const world& w, entity_id seat, entity_id body);

/// The writable fog mirror of @p seat for @p body, created at its default on
/// first write for a seat past the first; null for an unknown body.
survey_state* seat_survey_slot(world& w, entity_id seat, entity_id body);

/// The proximity-glimpse stamps @p seat reads (`world::body_last_glimpse_tick`
/// for the first seat).
const std::map<entity_id, int>& seat_glimpse_ticks(const world& w, entity_id seat);

/// The other nations' ships @p seat's side found on the last sea day
/// (`world::ships_found_by_player` for the first seat).
const std::set<entity_id>& seat_ships_found(const world& w, entity_id seat);

/// @p seat's trade-flow window (`world::player_trade_flow` for the first seat).
const std::vector<trade_flow_pass>& seat_trade_flow(const world& w, entity_id seat);

/// GENERATION ONLY (BL-1407): a nation's lowest-id SPECIALIST CHARTER
/// (`world::gen_charters`), the record the charter walk and the reconciliation
/// reason over; null for a minor and always null once the charters close.
entity_id champion_of(const world& w, entity_id nation);

/// True iff @p nation is a MAJOR nation — BL-1404: the saved fact
/// `nation_component::is_major`.
bool is_major_nation(const world& w, entity_id nation);

/// BL-1404 / BL-1407: sets every nation's `is_major` to whether it is home to a
/// SPECIALIST CHARTER (`world::gen_charters`). Run where a roster is chartered
/// (the charter walk, the legacy roster); never after `reconcile_majors`, whose
/// demotions it would undo. (A v54 load derives its majors from the stream's
/// own specialists, `fold_legacy_firms`.)
void mark_majors_from_champions(world& w);

/// The player's nation: `world::player_entity` when it names a nation (BL-1407:
/// the player IS its nation). Null with no player.
entity_id player_nation(const world& w);

/// BL-1407: the display name of actor @p id — a nation's name (every actor is a
/// nation), or null when @p id names no nation. One place, for the surfaces
/// that used to read a corporation's name.
const char* actor_name(const world& w, entity_id id);

/// Resolve the body a market entity sits on. Collapses market-level identity to
/// body-level for the trade-route / fog systems (a body may host several markets;
/// all share one lane for visibility). Sibling of `owner_corp_of`.
///
/// @param w      Read-only world state.
/// @param market Market entity id to resolve.
/// @return       Owning body id, or `null_entity` if the market is unknown.
entity_id body_of_market(const world& w, entity_id market);

// ---------------------------------------------------------------------------
// Commercial-sphere activity fog (BL-089)
// ---------------------------------------------------------------------------
// The player's trade network is their intelligence network: where their goods
// flow, the world lights up. A body-level *activity* fog, independent of the
// geographic survey fog (BL-067) — a body can be Known (a route reaches it) yet
// unsurveyed. Derived on demand from trade_routes (BL-088) + live convoys +
// ownership + the current tick; nothing new is stored or serialised.

/// Activity visibility tier of a body, from the player's commercial reach.
enum class activity_vis : uint8_t
{
    unknown,      ///< Outside the player's network: a public astronomy dot only.
    known_stale,  ///< A player route once reached it, but traffic has gone cold.
    known,        ///< A fresh player route reaches it: a coarse market pulse reads.
    visible,      ///< A live player lane touches it, or the player owns a building there.
};

/// Freshness window in sim day ticks: a route whose last completion is within this
/// many ticks of "now" reads as `known`; older reads as `known_stale`. One quarter
/// (90 days) by default — a calibration constant (headless-tuned).
inline constexpr int route_fresh_ticks_default = 90;

/// Proximity-glimpse corridor half-width in AU (BL-099): a body whose closest approach
/// to a completed player lane's endpoint->endpoint segment is within this distance gets a
/// faint glimpse. A calibration constant (headless-tuned) — set so a frontier body one
/// hop off a major lane glimpses while distant bodies do not.
inline constexpr float glimpse_radius_au_default = 0.25f;

/// Freshness window in sim day ticks for a proximity glimpse (BL-099): a body glimpsed
/// within this many ticks of "now" reads as `known_stale`; older decays back to
/// `unknown`. A glimpse is fainter than a route, so it never rises to `known`/`visible`.
inline constexpr int glimpse_fresh_ticks_default = 90;

/// Body-level activity visibility for the player, derived from routes + live convoys
/// + ownership + the current tick. Pure and deterministic; no stored state.
/// `home_body` and any body the player owns a building on are always `visible`.
/// Independent of survey phase (a surveyed-but-unrouted body is still `unknown` for
/// activity; an unsurveyed-but-routed body is `known`).
///
/// @param w                 Read-only world state.
/// @param body              Body to classify.
/// @param now_tick          Current sim day tick (for route freshness).
/// @param route_fresh_ticks Freshness window; defaults to route_fresh_ticks_default.
/// @return                  The body's activity tier for the player.
activity_vis body_activity_visibility(const world& w, entity_id body, int now_tick,
                                      int route_fresh_ticks   = route_fresh_ticks_default,
                                      int glimpse_fresh_ticks = glimpse_fresh_ticks_default);

/// BL-1899: the same tier as seen BY @p viewer (raw: the nation a client looks
/// from, `viewing_seat` in src/core/viewer.hpp) — its buildings, convoys, routes
/// and comms satellites. `body_activity_visibility` is this with the first seat
/// (`world::player_entity`), which the corp AI's blackboard and single player
/// read. The glimpses read are the viewer's own (`seat_glimpse_ticks`, BL-1882).
activity_vis body_activity_visibility_for(const world& w, entity_id viewer, entity_id body, int now_tick,
                                          int route_fresh_ticks   = route_fresh_ticks_default,
                                          int glimpse_fresh_ticks = glimpse_fresh_ticks_default);

// ---------------------------------------------------------------------------
// Proximity-glimpse peek (BL-099)
// ---------------------------------------------------------------------------
// The third illumination geometry over the activity fog (after endpoints + corridors):
// a body a player convoy merely passes NEAR (not an endpoint) on a completed lane gets a
// faint, decaying glimpse. Deterministic by sample-and-store — the live orbital_angle_rad
// is render-only state (advanced per frame from wall-clock time; the econ money loop
// instead reads the tick-pure orbital_angle_at_tick, orbital_system.hpp — BL-354), so
// live positions cannot be reconstructed at a later read; instead the closest-approach
// set is sampled once at the discrete completion tick and the glimpse tick is stored.
// No per-frame proximity test, no orbital-drift flicker, no RNG.

/// Closest approach (AU) of `body`'s current position to the lane's endpoint->endpoint
/// line segment, using the flat orbital-plane projection the sim uses (r*cos(theta),
/// r*sin(theta)). Pure read; factored out so the headless harness can assert the geometry
/// directly. Returns a large sentinel if `body` is an endpoint or any id is unknown.
float body_closest_approach_au(const world& w, entity_id body, entity_id lane_a, entity_id lane_b);

/// Sample every body's closest approach to the just-completed player lane (lane_a, lane_b)
/// and stamp a proximity glimpse (body_last_glimpse_tick[body] = tick) on any body within
/// `radius_au` that is neither an endpoint nor the star. Called from credit_arrived_convoys
/// at the discrete completion tick, when orbits have already advanced for the frame — so the
/// sampled positions ARE the completion-tick positions.
void record_proximity_glimpses(world& w, entity_id lane_a, entity_id lane_b, int tick,
                               float radius_au = glimpse_radius_au_default);

/// BL-1882: the same, stamped into @p seat's own glimpse store (`seat_glimpse_ticks`);
/// the overload above is this with the first seat.
void record_proximity_glimpses_for(world& w, entity_id seat, entity_id lane_a, entity_id lane_b, int tick,
                                   float radius_au = glimpse_radius_au_default);
