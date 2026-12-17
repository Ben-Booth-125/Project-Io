#pragma once

#include "economy_system.hpp" // economy_report
#include "entity.hpp"

#include <array>
#include <cstdint>

struct world;
class recipe_registry;

/// Estimated per-tick unit economics for a single building (BL-074). Revenue and
/// input cost are ESTIMATES: the pooled (body, resource) market commingles every
/// building's output, so an exact per-building sale is not recoverable — instead we
/// value this tick's reported output (and, for a processor, the inputs its runs
/// consumed) at the current market price. `maintenance` and `wages` come from the
/// shared budget formula (compute_building_opex), so they match the corp budget
/// exactly. All figures are last-tick (realised, not smoothed).
struct building_profit
{
    bool  has_data    = false; ///< false when no economy tick has reported this building yet.
    float revenue     = 0.0f;  ///< output this tick × current market price.
    float input_cost  = 0.0f;  ///< recipe inputs consumed × current market price, power included.
    float maintenance = 0.0f;
    float wages       = 0.0f;
    /// BL-1843 (LOGISTICS.md § Logistic Points): the Logistic Point BILL - the credits its
    /// production cargo pays to move between its tile and its market centre. Realised
    /// (`estimate_building_profit`): what the tick charged. Quoted (`quote_site`): the bill
    /// on its route at the quoted run. 0 where nothing is modelled (`estimate_prospective_profit`
    /// alone, which the rival scorer reads, does not price it).
    float haul        = 0.0f;
    /// PRODUCTION.md § Power is an input (Ben, 2026-12-11): the power it drew and what that
    /// cost, at its own market's posted power price. The cost is PART OF `input_cost`, not
    /// beside it - power is an input like any other good - and is kept apart only so the
    /// card can draw its row. Realised: the tick's `power_drawn`. Prospective: its
    /// `building_power_need` at the run priced.
    float power_qty   = 0.0f;
    float power_cost  = 0.0f;
    /// PRODUCTION.md § Extraction methods (BL-1867): the units of output an extraction site's
    /// method inputs were for; it draws `inputs[r] * method_units` of each. Their cost is part
    /// of `input_cost`. 0 for a hand-dug site and every other building.
    float method_units = 0.0f;
    /// FINANCE.md § Upkeep is credits AND goods (Ben, 2026-12-15): the maintenance GOODS it
    /// draws a month - the timber and stone of its repairs, a Port's or Marketplace's coal -
    /// and what each costs at its own market. Beside `maintenance`, the credit half, never
    /// inside it. Filled for SURFACES ONLY (`charge_upkeep_goods`: `estimate_building_reading`
    /// and `quote_site`); zero from the two estimators the rival scorer reads.
    std::array<float, resource_count> upkeep_qty{};
    std::array<float, resource_count> upkeep_val{};
    float upkeep_cost = 0.0f; ///< The sum of `upkeep_val`.
    /// BL-1922 (TRADE.md § The rocket is a good): what its nation pays a Rocket Works that
    /// ran at a loss while a pad of the nation had room for rockets - the loss, so `net()`
    /// comes to nothing and no more. Realised: the month's booked payment. Forecast:
    /// `rocket_works_topup` on the forecast. 0 on every other building.
    float topup = 0.0f;

    /// Estimated net per-tick contribution: revenue less every outflow.
    float net() const { return revenue - input_cost - maintenance - upkeep_cost - wages - haul + topup; }
};

/// Charge @p out the month's maintenance goods of a @p type building on @p tile: the basket
/// `run_building_upkeep` draws (`building_upkeep_goods`, power excepted - it is an input),
/// times @p share (a building complete for part of the month draws that part), at the posted
/// price of the tile's market, or at the import price and 1.5x the quantity where the shelf
/// holds none. Valued at the FULL draw: the tick reports no per-building fill, so a draw a
/// short shelf met in part reads a little high. The caller decides whether it draws at all.
void charge_upkeep_goods(building_profit& out, const world& w, const recipe_registry& reg,
                         entity_id tile, building_type type, float share = 1.0f);

/// Estimate a building's per-tick unit economics from the latest economy report, its
/// recipe, and its body-market prices. Returns `has_data == false` when the building
/// or its report entry is absent (e.g. before the first tick).
building_profit estimate_building_profit(const world& w, const recipe_registry& reg,
                                         const economy_report& report, entity_id building_id);

/// THE PRESENTATION READING of a built building's unit economics (BL-1321;
/// SELECTION.md § The building element's layout: "A building with no output
/// still has costs: its profit row reads its net (negative) and expenses").
///
/// `estimate_building_profit` when it has data. Otherwise, when the building is
/// COMPLETED and the report is a real tick's — `apply_budget` filed a budget for
/// the building's owner in it — the building ran that tick and produced nothing
/// the production pass reports (a Port, a hub, any building with no recipe, a
/// mothballed site): revenue and input cost are zero and its maintenance and
/// wages come from the same shared formula, at the same scalar, apply_budget
/// charged. Reads only; no simulated value moves.
///
/// FOR SURFACES ONLY. The scorer and the reflex keep `estimate_building_profit`,
/// whose `has_data == false` they read as "nothing to judge" — widening it there
/// would change what the AI does, and so the world.
building_profit estimate_building_reading(const world& w, const recipe_registry& reg,
                                          const economy_report& report, entity_id building_id);

/// BL-1922 (TRADE.md § The rocket is a good): BOOK THE MONTH'S TOP-UPS. Every Rocket Works,
/// ascending id, is read as its card reads it (`estimate_building_reading`, its maintenance
/// goods included); what `rocket_works_topup` answers goes into `report.rocket_topups` and
/// its nation's `budgets` row. Called once a tick at the head of the nation step, after the
/// clear and the budget. A nation and its works share one treasury, so no credit moves.
void book_rocket_topups(const world& w, const recipe_registry& reg, economy_report& report);

/// Expected per-tick unit economics of a building that does NOT yet exist, on `tile_id`
/// (BL-162). Pure read of `world` + `registry` — no economy_report, no RNG, no caches.
///
/// The sibling of `estimate_building_profit`, which cannot serve a hypothetical: that one
/// requires both a live `building_component` and a matching `economy_report` row, and its
/// revenue is the REALISED `output_quantity`. This models the same `building_profit`
/// struct from world state alone, so a candidate's number reads identically to the built
/// building's Net once it exists.
///
/// Fixed, deliberate assumptions — stated in the construction ledger's caption rather
/// than hidden:
///   * `workforce_assigned` 0.5 (0.0 for port / inland_logistics_hub) and
///     `workforce_target` 100, exactly what `construct_building` authors;
///   * contention scalar 1.0 — there is no economy_report in hand and the new building
///     has not joined the labour pool yet, so assume no shortage and say so;
///   * today's local prices, flat. No supply-response elasticity. Do not "improve"
///     these silently.
///
/// The depletion taper IS applied: `resource_remaining` is the TILE's reserve, drawn down
/// by every site that ever worked it, so a tile can be spent before this candidate exists.
///
/// Deposit sharing IS modelled (BL-346). Under BL-193's stack rule a candidate on a tile
/// that already works this deposit joins that stack as its NEWEST member: its own yield
/// carries `stack_output_scalar(rank)` (1 at every rank since Ben, 2026-10-26), and the taper is sized against the stack's
/// COMBINED draw rather than its own. This estimator once assumed every site drew the
/// full richness off an untouched reserve — true before BL-193, and an over-statement of
/// both revenue and remaining life for every rank above 1 after it.
///
/// `has_data == false` when the tile is missing or no market resolves — a chart of zeros
/// is a lie.
///
/// @param recipe_id Processing recipe to price (ignored for other types); `no_recipe`
///                  prices nothing and yields zero revenue.
///
/// @param existing  Optional. Names a building that ALREADY EXISTS and is the
///                  subject of the estimate — the "what would this earn if it
///                  ran again" case, as opposed to the "what would a new one
///                  earn" case the defaults model. Two things change when it is
///                  supplied, and both are wrong without it:
///
///                  * **Staffing comes from the real building**, not from the
///                    0.5-assigned / 100-target pair `construct_building`
///                    authors. A site the scorer has dialled to 200 (or to 0)
///                    would otherwise be priced at a staffing level it will not
///                    come back at, so the estimate answers a question nobody
///                    asked.
///                  * **It is not counted as an ADDITIONAL member of its own
///                    stack.** `stack_members` filters on tile/type/target only
///                    — it does not exclude a subject and does not skip
///                    decommissioned members — so an existing building is
///                    already in that list, and the default `size() + 1` rank
///                    charges it one extra step of BL-193 decay against itself
///                    (0.8x for a lone site, 0.512x at rank 3).
///
///                  Pass `nullptr` (the default) for a genuinely hypothetical
///                  building; that is the construction ledger's case and its
///                  numbers are unchanged.
///
/// @param input_unit_cost Optional (BL-1187, build only what runs). Per-unit cost
///                  of each recipe INPUT, overriding the posted price at the
///                  tile's market — the OBTAINABLE cost `input_reach.hpp`
///                  answers (the posted price where the stock is at hand, the
///                  landed cost from a producer within reach otherwise). Outputs
///                  are still valued at the posted price. Pass `nullptr` (the
///                  default) to price inputs at the posted price, as the
///                  construction ledger does.
///
/// @param lp_cover  Optional (Ben, 2026-10-25; LOGISTICS.md § Logistic Points, "half
///                  the points, half the output"). The share of the building's point
///                  need its tile's routed cover lets the pool grant (`lp_route_to(...)
///                  .cover`, in [0,1]). The economy step folds the granted fraction into
///                  the building's labour, so its OUTPUT and the inputs that output
///                  takes fall with it while maintenance and wages do not; this applies
///                  exactly that to the run term. Infrastructure (no run) is unaffected.
///                  It assumes the pool itself is not short, which is the only per-tile
///                  part of the grant. The default 1 is "not modelled" and leaves every
///                  existing caller - the rival scorer above all, whose LP read is a
///                  separate gate - byte-identical; the Build door and the site ledger
///                  pass the tile's real cover, so the two surfaces quote one figure.
building_profit estimate_prospective_profit(const world& w, const recipe_registry& reg,
                                            entity_id tile_id, building_type type,
                                            resource_type target,
                                            std::uint16_t recipe_id = no_recipe,
                                            const building_component* existing = nullptr,
                                            const std::array<float, resource_count>* input_unit_cost = nullptr,
                                            float lp_cover = 1.0f);
