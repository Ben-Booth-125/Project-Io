#pragma once

// ---------------------------------------------------------------------------
// input_reach — WITHIN REACH and OBTAINABLE (BL-1187, build only what runs; the
// reach is BL-1185's, chain-feasible placement)
// ---------------------------------------------------------------------------
// A neutral home for "can a processor at market C get good r?". The play-time
// scorer (corp_ai.cpp: build, recipe switch, resume) asks it here. It is written
// to be the one definition generation's placement (corporation_generation.cpp,
// BL-1185) calls too, so the two cannot disagree: placement asks
// `building_produces` and `market_within_reach` with no report (the generation
// form), over the buildings standing when each processor is decided.
//
// WITHIN REACH (the BL-1186 diagnosis, sprint-49-shipment-diagnosis.md § For
// BL-1185): a producer in market P is within reach of a consumer in market C when
//   (a) P == C, or
//   (b) the dispatcher's own market leg `price_market_leg(P, C)` is viable
//       AND the dispatcher's own export gate passes, in one of two forms:
//         * PLAY (a report with rows): price_C - haul > (1 + dispatch_margin) x
//           price_P on each market's current resolved price
//           (`dispatch_market_price`, literally what the dispatcher tests);
//         * GENERATION / hand-built (no report): reservation_mult x base_C -
//           haul > (1 + dispatch_margin) x base_P, each market's own base — the
//           dispatcher ships because the destination is short, and a short
//           market prices up to the ceiling (ceil_mult when the ceiling is OFF).
//           Equal bases and a cheap haul are therefore in reach.
// Both halves are the dispatcher's, CALLED or restated term for term, so a lane
// called in reach is one a convoy would actually run. (The earlier bound —
// haul <= (reservation_mult - 1 - dispatch_margin) x base — was looser than the
// gate: it admitted lanes that never ship.) The fair-price ceiling is NOT part of
// reach; it is the separate landed test below, so reach survives the ceiling
// being OFF. A grid good (BL-708) is never cargo, so for one only (a) holds.
//
// A PRODUCER of r and its OUTPUT of r:
//   * a processing facility whose recipe outputs r, or an extraction site that
//     targets r while its reserve holds (a site mines its target, PRODUCTION.md
//     § A site mines its target).
//   * never one that is decommissioned, under construction, or unlaboured
//     (no workforce assigned, or a zero workforce target).
//   * IN PLAY, given this tick's economy_report with rows (`input_reach::report`),
//     the output is what the building ACTUALLY produced this tick — a starved
//     mill or an idle mine supplies nothing, and a plant that switched recipe
//     since its row supplies nothing of its new good yet. Without a report
//     (generation, a hand-built world) the output is NOMINAL: rate x labour.
//
// SPARE OUTPUT is read over a SET, never per producer market (BL-1233 review): for
// a consumer at market C, the REACH SET is the producer markets within reach of C
// (each landing under the ceiling, below). Its spare is their summed output of r
// less what the standing consumers (live, laboured processors whose recipe takes
// r) can take FROM THE SET: a consumer market Q any of them reaches is charged
// min(Q's NOMINAL draw, the summed output of the set markets that reach Q) —
// each consumer counted ONCE, and never for more than the part of the set that
// can feed it (review round 2: a large producer reaching only C beside a small
// one that also reaches a hungry Q leaves the large one's output spare).
// Counting it once per producer that reaches it was wrong (two producers of 1.0
// each reaching one consumer of 1.5 read -0.5 apiece and summed to nothing,
// where 0.5 is spare); charging Q's whole draw against the whole set was too.
// Each charge is shared among the set markets that reach Q in proportion to
// their output, which gives each producer market its own spare.
//
// EVERY BUYER, NOT ONLY PROCESSORS (BL-1217 G1b R2; AI_OPPONENT.md § 11, "Spare
// supply counts what households and the background take", Ben 2026-10-09). A
// consumer market Q's draw is its standing processors' draw PLUS the household
// and background draw there — the same reach and the same charge, so a market
// whose households empty the shelf leaves nothing spare for a new plant. In
// PLAY (a report with rows) that is the draws those channels MADE at the last
// clear (`market_component::household_fill + background_fill`), an aggregate
// market fact. In GENERATION / a hand-built world (no report, no clear has
// run) it is the GENERATION FORM: the household and background baskets at
// base, `scale x (population demand_scale x basket + background demand_scale x
// basket)`, summed over the centres whose tile the market serves — the reading
// generation's final demand (`body_demand`) already takes, split by market —
// over the buyers the clear would inject: a razed centre and a good the market
// has no base price for bid nothing, as in `inject_population_demand` /
// `inject_background_demand`. No forecast, and nothing per corporation.
//
// OBTAINABLE: an input r of a processor at market C, needing `need` units a tick,
// is obtainable when
//   (1) STOCK: the corp's own (corp, C) pool plus C's shelf — the shelf only where
//       the fair-price ceiling admits it (`shelf_admits`, the production tick's own
//       test) — covers `need` at the idle threshold `t_idle`; or
//   (2) SUPPLY: the spare output of r over C's reach set (producer markets within
//       reach of C, each counted only if its unit LANDS at C at a price the
//       ceiling admits: producer market's posted price + haul <= reservation_mult
//       x base at C) covers `need` at `t_idle`. The asking building's own output
//       and its own standing draw are taken out first, each once.
// Its OBTAINABLE COST per unit is C's posted price when (1) holds; otherwise the
// cheapest landed cost over the set's producer markets that have SPARE (their
// output less their share of the charges, the asker's own taken out).
//
// Deterministic: producers and draws are gathered into per-resource SORTED
// vectors, every scan is ascending by id with strict comparisons, and every memo
// is an ordered map. The leg calls warm the logistics path caches only.

#include "entity.hpp"
#include "components.hpp"    // resource_count
#include "supply_system.hpp" // logistics_nodes, price_market_leg
#include "lp_bill.hpp"       // BL-1843: the haul is the Logistic Point bill

#include <array>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

struct world;
struct recipe;
struct economy_report;
class recipe_registry;

/// The reach context one pass shares. The haul memo is valid for as long as the
/// markets and the logistics nodes stand; the producer/draw index and the spare
/// memos describe the buildings when they were first asked for, so a caller
/// whose world changes between questions calls `input_reach_invalidate`.
struct input_reach
{
    logistics_nodes                                  nodes;
    /// Per-unit haul of a market pair (src, dst); < 0 = no viable leg. BL-1843: the
    /// Logistic Point bill per unit of HAUL WEIGHT (`price_market_leg`); a good's haul is
    /// this times its `lp_haul_weight`.
    std::map<std::pair<entity_id, entity_id>, float> haul;
    /// BL-1843: the bill's route fields, built once for this reach's life.
    lp_route_cache lp_routes;
    /// The dispatcher's export margin (`logistics.dispatch_margin`).
    float                                            dispatch_margin = 0.0f;
    /// Fair-price ceiling multiple (`price_band().reservation_mult`).
    float                                            reservation_mult = 0.0f;
    /// Generation-side destination multiple: reservation_mult, or the price
    /// band's ceil_mult when the ceiling is OFF.
    float                                            gen_price_mult = 0.0f;

    /// Optional, play only: this tick's economy report. When it carries rows,
    /// outputs are this tick's ACTUAL production. Null or empty: nominal.
    const economy_report*                            report = nullptr;

    struct producer { entity_id market; entity_id building; float out; };
    /// One producer market of a reach set: its summed output and landed cost.
    struct supply   { entity_id market; float out; float landed; };
    /// A consumer market's REACH SET for one good (see SPARE OUTPUT).
    /// A consumer market the set reaches: its draw and which set markets reach it.
    struct reached_draw
    {
        entity_id        market;
        float            draw;
        std::vector<int> reachers; ///< indices into `markets`, ascending
    };
    struct reach_set
    {
        std::vector<supply>       markets; ///< producer markets, ascending id
        std::vector<reached_draw> draws;   ///< consumer markets any of them reaches, ascending
    };

    /// Sprint 53 economy pass (G1b): when set, reach is the SAME MARKET only --
    /// a lane that needs no trade at all. The state founding asks it first, so a
    /// founded plant stands where its feed is made before it leans on a trade
    /// route (CORPORATION_GENERATION.md: the recipe bends nearest its feed --
    /// own market, then reach). Never set by the play-time scorer.
    bool same_market_only = false;
    /// Set before the index is built: a processor still under construction draws nothing
    /// (site_quote.hpp, a running building's next month). Never set by the scorer.
    bool standing_only = false;
    bool index_built = false;
    /// Per resource: every producer, sorted by (market, building).
    std::array<std::vector<producer>, resource_count>                      producers;
    /// Per resource: (market, summed nominal draw of standing consumers), sorted.
    std::array<std::vector<std::pair<entity_id, float>>, resource_count>   draws;
    /// (consumer market, r) -> its reach set.
    std::map<std::pair<entity_id, std::size_t>, reach_set>                 supply_memo;

    /// BL-1217 G1b R2: per resource, (market, household + background draw
    /// there), sorted by market — the final buyers' draw (see EVERY BUYER).
    /// Built lazily on the first spare question; forgotten by
    /// `input_reach_invalidate`, never by a refresh (buildings do not move it).
    bool final_built = false;
    std::array<std::vector<std::pair<entity_id, float>>, resource_count>   final_draws;

    // ---- refresh mode (`input_reach_refresh`, generation's placement) ----
    /// What a building was indexed as: the fields its output and draw read.
    struct building_sig
    {
        building_type type;
        std::uint16_t recipe;
        entity_id     tile;
        resource_type target;
        float         assigned, supply;
        int           wt, ticks;
        bool          decom;
        int           rank = 1; ///< its place in its tile's extraction stack (BL-193)
        bool operator==(const building_sig& o) const
        {
            return type == o.type && recipe == o.recipe && tile == o.tile && target == o.target
                && assigned == o.assigned && supply == o.supply && wt == o.wt
                && ticks == o.ticks && decom == o.decom && rank == o.rank;
        }
    };
    struct indexed_building
    {
        building_sig sig;
        entity_id    market = null_entity;
        std::vector<std::pair<std::size_t, float>> out;  ///< (r, output)
        std::vector<std::pair<std::size_t, float>> draw; ///< (r, draw)
    };
    /// BL-1641 (one building per product): every processing building by tile, ids
    /// ascending - the index generation's one-method-per-stack test reads instead of
    /// walking every building per recipe asked (`chain_recipe_tier`). Self-validating:
    /// rebuilt whenever the world's building count or next entity id moves (a build or
    /// a demolition), never by a recipe change, which it does not hold (the test reads
    /// each member's recipe live).
    std::map<entity_id, std::vector<entity_id>> processors_by_tile;
    std::size_t                                 processors_sig_count = static_cast<std::size_t>(-1);
    std::uint32_t                               processors_sig_next  = 0;

    bool refresh_mode = false;
    /// Every processor / extraction site the refresh index holds, by id.
    std::unordered_map<entity_id, indexed_building>                        seen;
    /// Per resource: market -> building -> draw, so a market's sum is re-added in
    /// ascending building id exactly as a full build adds it.
    std::array<std::map<entity_id, std::map<entity_id, float>>, resource_count> draw_parts;
};

/// Read the node set and the dispatch margin. The producer index is built lazily.
input_reach make_input_reach(const world& w, const recipe_registry& reg);

/// Forget the producer/draw index and the spare memos (the haul memo stays):
/// call when buildings have changed since the context was first asked.
void input_reach_invalidate(input_reach& ir);

/// Bring the producer/draw index up to the buildings standing NOW, touching only
/// the processors and extraction sites added, removed or changed (type, recipe,
/// tile, target, labour, supply, construction, decommission) since the last
/// refresh — the index it leaves is the one a full build would make, entry for
/// entry and sum for sum (each market's draw re-added in ascending building
/// id). The reach-set memo is dropped only when something changed. For a pass
/// that decides buildings one by one against what stands (BL-1233, generation's
/// sized placement), where a rebuild per decision cost the landscape search ~5x.
/// Reads deposits and modifiers as a full build does, but does not watch them:
/// a pass that changes a reserve or a modifier calls `input_reach_invalidate`.
void input_reach_refresh(const world& w, const recipe_registry& reg, input_reach& ir);

/// Output of resource @p r by building @p b per tick (see PRODUCER): actual when
/// @p report carries rows, nominal otherwise; 0 for a non-producer. A NOMINAL
/// extraction reading is diminished by the site's rank in its tile's stack,
/// @p stack_rank (BL-193, `placement_rules::stack_output_scalar`) — the rank the
/// economy runs it at; 1, the default, is a lone site and changes nothing.
float building_output(const world& w, const recipe_registry& reg, entity_id bid,
                      const building_component& b, std::size_t r,
                      const economy_report* report, int stack_rank = 1);

/// True when @p b yields resource @p r at its nominal rate (the generation
/// reading: no report).
bool building_produces(const world& w, const recipe_registry& reg,
                       const building_component& b, std::size_t r);

/// Nominal per-tick draw of resource @p r by a standing consumer @p b; 0 when it
/// is decommissioned, under construction, unlaboured, or does not take @p r.
float building_draw(const recipe_registry& reg, const building_component& b, std::size_t r);

/// Per-unit haul from market @p src to market @p dst (memoised), per unit of HAUL WEIGHT (BL-1843:
/// the Logistic Point bill); 0 when they are the same market; < 0 when no viable leg exists.
float input_reach_haul(world& w, const recipe_registry& reg, input_reach& ir,
                       entity_id src_market, entity_id dst_market);

/// Whether a producer standing in @p src_market is WITHIN REACH of a consumer
/// in @p dst_market for good @p r. Writes the per-unit haul when it is.
bool market_within_reach(world& w, const recipe_registry& reg, input_reach& ir,
                         entity_id src_market, entity_id dst_market, std::size_t r,
                         float* out_haul = nullptr);

/// Reachable spare supply of @p r at @p consumer_market (see SUPPLY), with the
/// asking building @p self's own output and draw taken out (null_entity: none).
struct reachable_spare
{
    float spare  = 0.0f;  ///< summed spare over producer markets within reach
    float landed = -1.0f; ///< cheapest landed unit over those with spare; < 0 none
};
reachable_spare reachable_supply(world& w, const recipe_registry& reg, input_reach& ir,
                                 entity_id consumer_market, std::size_t r, entity_id self);

/// AN EMPTY SHELF IMPORTS (MARKETS.md § An empty shelf imports): true when
/// @p market's shelf holds none of @p r and its body makes it, so a processor input or a construction
/// material drawn there arrives from outside the world (`shelf_imports`).
bool input_imports(const world& w, const recipe_registry& reg, entity_id market, std::size_t r);
/// What one unit of effect costs on import: the ceiling price times the 1.5x
/// quantity the draw needs.
float import_unit_cost(const world& w, const recipe_registry& reg, entity_id market, std::size_t r);

/// One input's answer at a consumer market.
struct input_access
{
    bool  obtainable = false;
    float unit_cost  = 0.0f; ///< what a unit would cost the processor (see OBTAINABLE)
};

/// True when building @p bid MAKES resource @p r by what it is — a processor
/// whose recipe outputs r, or an extraction site targeting r — whether or not it is running. The STOCK clause of
/// `input_obtainable` does not count the asker's own good as its own cover
/// (BL-1206): its pool and shelf hold what it made, which stops arriving when it
/// switches. The SUPPLY clause then decides, with the asker's output taken out.
bool building_makes(const world& w, const recipe_registry& reg, entity_id bid, std::size_t r);

/// The batches a processor decision judges a building's inputs at (BL-1206):
/// `base_rate x labour` — labour as this file's producer test reads it,
/// assigned x the workforce target scalar, which is what run_processing draws
/// at. An UNSTAFFED building (labour 0) is judged at the staffing a placed
/// building is authored with (half assigned, target 100 %), never at zero — a
/// zero need passes every input and would admit any recipe.
float judged_batches(const recipe_registry& reg, const building_component& b);

/// The SUPPLY clause of `input_obtainable`, alone: the reachable spare of @p r
/// at @p consumer_market (`reachable_supply`, @p self taken out) covers @p need
/// at `t_idle`, with some producer landing a unit there. Writes the cheapest
/// landed unit cost when given. A non-positive @p need is covered.
bool input_supply_covers(world& w, const recipe_registry& reg, input_reach& ir,
                         entity_id consumer_market, std::size_t r, float need, entity_id self,
                         float* out_landed = nullptr);

/// Every input of recipe @p rc by the SUPPLY clause alone (no stock): the test
/// generation's placement asks (BL-1233, a processor needs SPARE reachable
/// supply) — a new plant's draw is judged against the standing producers and
/// consumers, never against an opening shelf it would eat through.
bool recipe_inputs_supplied(world& w, const recipe_registry& reg, input_reach& ir,
                            entity_id consumer_market, const recipe& rc, float batches,
                            entity_id self);

/// Is input @p r obtainable at @p consumer_market for a run needing @p need units?
/// @p pool is the corp's (corp, market) pool, may be null. @p allow_supply false
/// asks the STOCK clause alone; @p allow_stock false asks the SUPPLY clause
/// alone (a recipe switch, Ben 2026-10-09: it adds a draw, as a build does), and
/// then prices an obtainable input at the landed cost the supply clause found.
input_access input_obtainable(world& w, const recipe_registry& reg, input_reach& ir,
                              entity_id consumer_market, const stockpile_component* pool,
                              std::size_t r, float need, entity_id self,
                              bool allow_supply = true, bool allow_stock = true);

/// Every input of recipe @p rc at once: true when each is obtainable; fills
/// @p unit_cost[r] for each input with its obtainable cost (the posted price for
/// one that is not). @p batches sizes the run.
bool recipe_inputs_obtainable(world& w, const recipe_registry& reg, input_reach& ir,
                              entity_id consumer_market, const stockpile_component* pool,
                              const recipe& rc, float batches, entity_id self,
                              std::array<float, resource_count>& unit_cost,
                              bool allow_supply = true, bool allow_stock = true);
