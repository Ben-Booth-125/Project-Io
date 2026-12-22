#include "building_profit.hpp"

#include "import_rule.hpp" // shelf_imports: a body imports only what it makes (BL-1921)

#include "terrain_bonus.hpp"     // TILES.md § Terrain as a throughput quantity
#include "budget_system.hpp"    // compute_building_opex, body_mean_habitability
#include "components.hpp"
#include "construction.hpp"     // construction_initial_workforce (BL-1307)
#include "economy_system.hpp"   // extraction_nominal (BL-346 stack-aware estimate)
#include "lp_bill.hpp"          // lp_bill_row: the bill the tick charged (BL-1843)
#include "market_clearing.hpp"  // market_for_tile
#include "placement_rules.hpp"  // stack_members, stack_output_scalar (BL-193)
#include "recipe_registry.hpp"
#include "state_industry.hpp"   // capital_free_source
#include "world.hpp"

#include <algorithm> // std::clamp
#include <vector>

namespace
{
/// BL-1922: @p out's top-up row (TRADE.md § The rocket is a good) - what the month booked
/// this works, never above the loss @p out reads; before the month is booked, what
/// `rocket_works_topup` answers on it. Replaces any row already there.
void charge_topup(building_profit& out, const world& w, const recipe_registry& reg, const economy_report& report,
                  entity_id id, const building_component& b, bool ran)
{
    out.topup = 0.0f;
    if (b.type != building_type::processing_facility)
        return;
    if (report.rocket_topups_booked)
    {
        if (const auto it = report.rocket_topups.find(id); it != report.rocket_topups.end())
            out.topup = std::min(it->second, std::max(0.0f, -out.net()));
        return;
    }
    const recipe* rc = reg.get_recipe(b.recipe);
    if (rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
        if (const auto tit = w.tiles.find(b.tile); tit != w.tiles.end())
            out.topup = rocket_works_topup(w, reg.rockets(), owner_nation_of(w, id), tit->second.body, rc, out.net(), ran);
}
} // namespace

building_profit estimate_building_profit(const world& w, const recipe_registry& reg,
                                         const economy_report& report, entity_id building_id)
{
    building_profit out;

    const auto bit = w.buildings.find(building_id);
    if (bit == w.buildings.end())
        return out;
    const building_component& b = bit->second;

    // Locate this building's report entry (its production this tick) — via the
    // per-tick row index (BL-360), falling back to a scan for a hand-built report
    // that never filled it.
    const building_report* br = nullptr;
    if (const auto rit = report.building_row.find(building_id);
        rit != report.building_row.end() && rit->second < report.buildings.size())
        br = &report.buildings[rit->second];
    else if (report.building_row.empty())
        for (const building_report& r : report.buildings)
            if (r.building == building_id) { br = &r; break; }
    if (br == nullptr)
        return out; // no economy tick has reported this building yet
    out.has_data = true;

    // Maintenance + wages via the shared budget formula, with the same inputs
    // apply_budget uses (contention scalar + body mean habitability), so the numbers
    // match the corp budget exactly.
    const entity_id body = br->body;
    float scalar = 1.0f;
    const auto cit = report.workforce_contention.find(std::make_pair(br->corp, body));
    if (cit != report.workforce_contention.end())
        scalar = cit->second;
    // BL-614: prefer the building's own allocation grant, exactly as
    // apply_budget does, so the estimate matches the wages actually charged.
    if (const auto bl = report.building_labour.find(building_id);
        bl != report.building_labour.end())
        scalar = bl->second;

    const building_opex opex = compute_building_opex(b, reg.economics(b.type), scalar,
                                                     body_mean_habitability(w, body),
                                                     reg.idle_maintenance_floor());
    out.maintenance = opex.maintenance;
    out.wages       = opex.wages;
    // BL-1843: the Logistic Point bill the tick charged it - the bill pass's row, `granted`
    // being the credits charged on what ran (economy_system.cpp). No row, no bill.
    if (const lp_building_row* lr = lp_bill_row(report.logistic_points, building_id); lr != nullptr)
        out.haul = std::max(0.0f, lr->granted);

    // Resolve the tile's market once, then value output/inputs at its prices.
    const market_component* mkt = nullptr;
    {
        const entity_id mid = market_for_tile(w, b.tile);
        if (mid != null_entity)
        {
            const auto mit = w.markets.find(mid);
            if (mit != w.markets.end())
                mkt = &mit->second;
        }
    }
    const auto price = [&](resource_type r) -> float {
        if (mkt == nullptr)
            return 0.0f;
        const std::size_t ri = static_cast<std::size_t>(r);
        return mkt->price[ri] > 0.0f ? mkt->price[ri] : mkt->base_price[ri];
    };

    if (b.type == building_type::extraction_site)
    {
        // Extraction sells its whole output. Its method's inputs (PRODUCTION.md § Extraction
        // methods) are billed as drawn, at the posted price or the import's.
        out.revenue = br->output_quantity * price(br->target_resource);
        if (const recipe* m = reg.extraction_method(b.recipe); m != nullptr && br->method_units > 0.0f)
        {
            out.method_units = br->method_units;
            out.input_cost += br->method_bill; // what the tick drew them at
            for (std::size_t ri = 0; ri < resource_count && !(br->method_bill > 0.0f); ++ri) // a loaded report
                if (m->inputs[ri] > 0.0f)
                    out.input_cost += m->inputs[ri] * br->method_units
                                    * (mkt != nullptr ? method_input_unit_cost(w, reg, *mkt, ri) : 0.0f);
        }
    }
    else if (b.type == building_type::processing_facility)
    {
        // Value the recipe's outputs and inputs at the number of runs implied by the
        // reported output (output_quantity is the summed output units this tick).
        const recipe* rec = reg.get_recipe(b.recipe);
        if (rec != nullptr)
        {
            float total_out = 0.0f;
            for (float o : rec->outputs)
                total_out += o;
            // TILES.md § Terrain as a throughput quantity: the reported output
            // carries the terrain bonus, the inputs drawn do not, so the runs
            // drawn are the output over the bonus.
            const auto  tt      = w.tiles.find(b.tile);
            const float terrain = tt == w.tiles.end() ? 1.0f : terrain_bonus::processing_scalar(tt->second, rec->group, rec->name);
            const float runs = (total_out > 0.0f) ? br->output_quantity / (total_out * terrain) : 0.0f;
            const price_band_params& band = reg.price_band();
            for (std::size_t ri = 0; ri < resource_count; ++ri)
            {
                const float p = price(static_cast<resource_type>(ri));
                out.revenue    += rec->outputs[ri] * runs * terrain * p;
                // MARKETS.md § An empty shelf imports: an input its shelf holds
                // none of was bought at the ceiling, 1.5x the quantity.
                const float pin = (rec->inputs[ri] > 0.0f && mkt != nullptr && shelf_imports(w, reg, *mkt, ri))
                    ? import_price(*mkt, ri, band.import_mult, band.ceil_mult) * k_import_quantity_mult
                    : p;
                out.input_cost += rec->inputs[ri]  * runs * pin;
            }
        }
    }

    // PRODUCTION.md § Power is an input: the power the tick drew (Pass 5c), billed at
    // this market's posted power price, where the bid was placed.
    if (br->power_drawn > 0.0f)
    {
        out.power_qty   = br->power_drawn;
        out.power_cost  = br->power_drawn * price(resource_type::power);
        out.input_cost += out.power_cost;
    }

    charge_topup(out, w, reg, report, building_id, b, br->output_quantity > 0.0f);
    return out;
}

void charge_upkeep_goods(building_profit& out, const world& w, const recipe_registry& reg,
                         entity_id tile, building_type type, float share)
{
    const entity_id mid = market_for_tile(w, tile);
    const auto      mit = (mid != null_entity) ? w.markets.find(mid) : w.markets.end();
    if (mit == w.markets.end())
        return; // no shelf, nothing bought
    const market_component&  m    = mit->second;
    const price_band_params& band = reg.price_band();
    const std::array<float, resource_count> basket =
        building_upkeep_goods(reg.building_upkeep(), type, reg.era());
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        // Power is an input, drawn by production (PRODUCTION.md § Power is an input).
        if (r == static_cast<std::size_t>(resource_type::power) && reg.grid_goods().grid(r))
            continue;
        const float qty = basket[r] * share;
        if (!(qty > 0.0f))
            continue;
        const float unit = shelf_imports(w, reg, m, r)
            ? import_price(m, r, band.import_mult, band.ceil_mult) * k_import_quantity_mult
            : (m.price[r] > 0.0f ? m.price[r] : m.base_price[r]);
        out.upkeep_qty[r] += qty;
        out.upkeep_val[r] += qty * unit;
        out.upkeep_cost   += qty * unit;
    }
}

building_profit estimate_building_reading(const world& w, const recipe_registry& reg,
                                          const economy_report& report, entity_id building_id)
{
    building_profit out = estimate_building_profit(w, reg, report, building_id);
    const auto bit = w.buildings.find(building_id);
    // The maintenance goods, for exactly the buildings `run_building_upkeep` bills.
    const auto charge_goods = [&](const building_component& b) {
        if (b.ticks_remaining <= 0 && !b.decommissioned && !b.state_idle
            && !capital_free_source(w, building_id))
            charge_upkeep_goods(out, w, reg, b.tile, b.type, building_output_share(b));
    };
    if (out.has_data)
    {
        if (bit != w.buildings.end())
        {
            charge_goods(bit->second);
            // BL-1922: again, now the maintenance goods are in the loss. It ran if it sold.
            charge_topup(out, w, reg, report, building_id, bit->second, out.revenue > 0.0f);
        }
        return out;
    }

    if (bit == w.buildings.end())
        return out;
    const building_component& b = bit->second;
    if (b.ticks_remaining > 0)
        return out; // still building: the card shows its ETA, not a profit row

    // Unfunded by its treasury this tick (`state_idle`): it ran nothing and was
    // charged NOTHING, not even the idle floor (apply_budget; FINANCE.md, never
    // debt). Its reading is a zero, not the costs a funded idle building pays.
    if (b.state_idle)
    {
        out.has_data = true;
        return out;
    }

    // A real tick's report: apply_budget filed this owner's budget in it. A
    // hand-built or empty report (before any tick) has none, and stays "no data".
    const entity_id corp = owner_nation_of(w, building_id); // BL-1407: the owner is a nation
    if (corp == null_entity || report.budgets.find(corp) == report.budgets.end())
        return out;

    entity_id body = null_entity;
    if (const auto tit = w.tiles.find(b.tile); tit != w.tiles.end())
        body = tit->second.body;
    // The scalar apply_budget charged: the (corp, body) contention, overridden
    // by the building's own grant where the tick recorded one (BL-614).
    float scalar = 1.0f;
    if (const auto cit = report.workforce_contention.find(std::make_pair(corp, body));
        cit != report.workforce_contention.end())
        scalar = cit->second;
    if (const auto bl = report.building_labour.find(building_id); bl != report.building_labour.end())
        scalar = bl->second;

    const building_opex opex = compute_building_opex(b, reg.economics(b.type), scalar,
                                                     body_mean_habitability(w, body),
                                                     reg.idle_maintenance_floor());
    out.has_data    = true;
    out.maintenance = opex.maintenance;
    out.wages       = opex.wages;
    charge_goods(b);
    return out; // revenue and input cost stay zero: it produced nothing to sell
}

void book_rocket_topups(const world& w, const recipe_registry& reg, economy_report& report)
{
    report.rocket_topups.clear();
    report.rocket_topups_booked = false; // the readings below ask the top-up live
    std::vector<entity_id> works;
    for (const auto& [id, b] : w.buildings)
        if (b.type == building_type::processing_facility)
            if (const recipe* rc = reg.get_recipe(b.recipe);
                rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
                works.push_back(id);
    std::sort(works.begin(), works.end());
    for (const entity_id id : works)
    {
        const float paid = estimate_building_reading(w, reg, report, id).topup;
        if (!(paid > 0.0f))
            continue;
        report.rocket_topups.emplace(id, paid);
        if (const auto bit = report.budgets.find(owner_nation_of(w, id)); bit != report.budgets.end())
            bit->second.rocket_topup += paid;
    }
    report.rocket_topups_booked = true;
}

// --- Prospective (pre-build) estimate (BL-162) -------------------------------
// Lives here, beside the realised estimator, rather than in the construction ledger's
// UI translation unit: this is world-layer economics, it is the figure that ranks the
// player's build recommendations, and only from src/world/ can a tools/verify harness
// link it (tools/verify/prospective_profit_harness.cpp).
//
// corp_ai.cpp's build scorer keeps its own cruder inline duplicate (it omits
// habitability-scaled wages). Switching it would change AI build scoring, hence world
// evolution, hence every blessed golden — a known, accepted divergence, not an oversight.
building_profit estimate_prospective_profit(const world& w, const recipe_registry& reg,
                                            entity_id tile_id, building_type type,
                                            resource_type target,
                                            std::uint16_t recipe_id,
                                            const building_component* existing,
                                            const std::array<float, resource_count>* input_unit_cost,
                                            float lp_cover)
{
    building_profit out;

    const auto tit = w.tiles.find(tile_id);
    if (tit == w.tiles.end())
        return out;
    const tile_component& tc = tit->second;

    // The tile's market sets every price. Without one there is nothing honest to
    // report, so has_data stays false — a chart of zeros is a lie.
    const market_component* mkt = nullptr;
    {
        const entity_id mid = market_for_tile(w, tile_id);
        if (mid != null_entity)
        {
            const auto mit = w.markets.find(mid);
            if (mit != w.markets.end())
                mkt = &mit->second;
        }
    }
    if (mkt == nullptr)
        return out;
    const auto price = [&](resource_type r) -> float {
        const std::size_t ri = static_cast<std::size_t>(r);
        return mkt->price[ri] > 0.0f ? mkt->price[ri] : mkt->base_price[ri];
    };

    // The building construct_building would actually author for this candidate —
    // unless the caller named a real one, in which case its own staffing is what
    // it would come back at, and modelling the authored defaults instead would
    // price a question nobody asked.
    building_component bc{};
    bc.tile               = tile_id;
    bc.type               = type;
    // BL-1307: the construction door's own staffing rule, never a copy of it
    // (the copy priced a military_base's staff at 0.5 where it opens at 0).
    bc.workforce_assigned = construction_initial_workforce(type);
    bc.workforce_target   = default_workforce_target(type); // as construct_building authors it
    bc.target_resource    = target;
    bc.recipe             = recipe_id;
    if (existing)
    {
        bc.workforce_assigned = existing->workforce_assigned;
        bc.workforce_target   = existing->workforce_target;
        // BL-641: carry the REAL supply factor. A hypothetical building is fully
        // supplied by construction (the field's default), which is the honest
        // assumption for one that does not exist yet; a real one is priced at
        // what it is actually running at, or the Build door would quote a
        // starved factory at its nominal.
        bc.supply_factor_permille = existing->supply_factor_permille;
        // BL-1449: and its real CONDITION — a bombed factory is priced at the rate
        // building_supply_scalar gives it, as the tick runs it.
        bc.condition_permille = existing->condition_permille;
    }
    // `wt_scalar` is workforce_target/100 inside compute_building_opex, and the
    // revenue terms below assume target 100 scales to 1. Carry the real scalar
    // so revenue and wages move together rather than only the wages half.
    const float wt_scalar =
        std::clamp(bc.workforce_target / 100.0f, 0.0f, 2.0f); // a real one's, else the authored default

    out.has_data = true;

    // Opex through the shared budget formula, so the estimate and apply_budget agree
    // exactly — the pre-build number and the post-build Net must be the same quantity.
    const building_economics& econ = reg.economics(type);
    const building_opex opex =
        compute_building_opex(bc, econ, 1.0f, body_mean_habitability(w, tc.body),
                              reg.idle_maintenance_floor());
    out.maintenance = opex.maintenance;
    out.wages       = opex.wages;

    // Contention 1.0 scales to 1; the labour terms left are the assigned fraction
    // and the target scalar (economy_system.cpp § run_extraction). For the
    // default hypothetical, wt_scalar is 1 and this reduces to the old `wf`.
    // Logistic Point cover (Ben, 2026-10-25): the economy step multiplies a producing
    // building's labour by the share of its point need the pool granted
    // (economy_system.cpp `labour_for`), so the run - output and the inputs it takes -
    // scales by the cover while the opex above does not. 1 (the default) is the
    // unmodelled case every pre-existing caller still gets.
    const float cover = std::clamp(lp_cover, 0.0f, 1.0f);
    const float wf = bc.workforce_assigned * wt_scalar * cover;

    if (type == building_type::extraction_site)
    {
        const std::size_t ri = static_cast<std::size_t>(target);

        // BL-346: the candidate joins whatever stack already works this deposit, and
        // BOTH halves of the BL-193 stack rule bear on its number.
        //
        //   * It is the NEWEST site, rank = (sites already here) + 1, and yields
        //     in full (the per-site decay was retired, Ben 2026-10-26).
        //   * The taper is SHARED and sized against the whole stack's combined draw,
        //     this candidate included, so a stacked deposit's remaining life is
        //     shorter than the same reserve would give one site.
        //
        // Without both, the ledger priced a fourth site on a half-worked deposit as
        // though it were the first site on a fresh one — over-stating its revenue and
        // its remaining life at once, which is the ranking the player builds off.
        const std::vector<entity_id> members = placement_rules::stack_members(
            w, tile_id, building_type::extraction_site, target);
        // An existing subject is ALREADY in `members` (stack_members filters on
        // tile/type/target only). Ranking it at size()+1 would charge it a step of
        // BL-193 decay against itself, so it takes the rank it actually holds and
        // is removed from the combined-draw loop below, which adds `nominal`
        // separately.
        // `members` is left INTACT so every other member keeps the rank its
        // index implies; the subject is identified by id and skipped in the
        // combined-draw loop below instead of being erased, because erasing it
        // would silently renumber everyone after it.
        entity_id self_id = null_entity;
        int       rank    = static_cast<int>(members.size()) + 1;
        if (existing)
        {
            for (std::size_t k = 0; k < members.size(); ++k)
            {
                const auto it = w.buildings.find(members[k]);
                if (it != w.buildings.end() && &it->second == existing)
                {
                    self_id = members[k];
                    rank    = static_cast<int>(k) + 1;
                    break;
                }
            }
        }

        // BL-436: convert richness to a rate multiplier exactly as the tick
        // does — this figure is shown to the player on the Build door.
        // BL-1198/BL-1199: a Well or Wharf prices at the typical-deposit rate
        // and never tapers.
        const bool  well    = placement_rules::is_depositless_site(w, tile_id, target);
        const float nominal = econ.base_rate
                              * (well ? placement_rules::depositless_rate_scalar(target)
                                      : richness_rate_scalar(econ, tc.resource_deposit[ri])) * wf
                              * building_supply_scalar(bc)
                              * (1.0f - tc.hazard_level)
                              * terrain_bonus::extraction_scalar(tc, target, well)
                              * placement_rules::stack_output_scalar(rank);

        // Combined draw of the stack this candidate would join, itself included and at
        // its own rank. Members are priced through `extraction_nominal`, the same
        // figure run_extraction draws, at the contention 1.0 this estimator assumes
        // throughout — re-deriving it here is how the two drift apart.
        // PRODUCTION.md § Extraction methods (BL-1867): the site's method - its own, or for a
        // candidate the one it is built on (@p recipe_id; none is the hand) - at the fill the
        // shelf could supply now.
        std::uint16_t method_id = existing != nullptr && reg.extraction_method(recipe_id) == nullptr
                                      ? existing->recipe : recipe_id;
        const recipe* method = reg.extraction_method(method_id);

        float combined = nominal;
        for (std::size_t k = 0; k < members.size(); ++k)
        {
            if (members[k] == self_id)
                continue; // already counted as `nominal` above
            const auto mit = w.buildings.find(members[k]);
            if (mit == w.buildings.end())
                continue;
            const building_component& mb = mit->second;
            if (mb.decommissioned || mb.ticks_remaining > 0)
                continue; // holds its rank, contributes nothing to the draw
            const float n = extraction_nominal(w, reg, mb, 1.0f)
                          * placement_rules::stack_output_scalar(static_cast<int>(k) + 1);
            if (n > 0.0f)
                combined += n;
        }

        // Apply run_extraction's depletion taper (economy_system.cpp § run_extraction).
        // resource_deposit is RICHNESS — a fixed property of the tile — while
        // resource_remaining is the reserve, drained by any extraction site that has
        // ever worked this tile. Pricing off richness alone valued a spent tile as
        // though it were untouched: demolish a worked-out mine, reselect the tile, and
        // the ledger ranked that resource FIRST with the tallest bar, for a building
        // that returns `exhausted` on its first tick and earns nothing ever.
        //
        // The estimate is per-tile because the reserve is per-tile. This is the one
        // place the "a building that does not exist has extracted nothing" reasoning
        // does not hold.
        const auto taper_at = [&](float draw) {
            const float band = deposit_taper_ticks * draw;
            const float t = band > 0.0f ? std::clamp(tc.resource_remaining[ri] / band, 0.0f, 1.0f) : 0.0f;
            return t < deposit_min_taper ? 0.0f : t;
        };
        float m_scalar = 1.0f;
        if (method != nullptr && nominal > 0.0f)
        {
            // Needs read the taper at the method's full rate, as the tick's Pass 4d does.
            // The whole stack draws on the shelf, so the shelf is sized against all of it.
            const float t    = well ? 1.0f : taper_at(combined * method->output_multiplier);
            const float root = nominal * t;
            const float fill = root > 0.0f ? extraction_method_shelf_fill(w, reg, *mkt, *method, combined * t) : 0.0f;
            m_scalar         = extraction_method_scalar(*method, fill);
            out.method_units = root * method->output_multiplier * fill;
            out.input_cost  += extraction_method_input_cost(w, reg, *mkt, *method, root, fill);
            combined        *= m_scalar;
        }
        const float taper_band = deposit_taper_ticks * combined;
        const float taper      = well ? 1.0f // BL-1198: the river keeps running
            : taper_band > 0.0f
            ? std::clamp(tc.resource_remaining[ri] / taper_band, 0.0f, 1.0f)
            : 0.0f;

        // Below the floor run_extraction reports `exhausted` and yields nothing. No
        // special flag is needed to say so: revenue 0 against maintenance and wages
        // that still fall due gives a NEGATIVE net, so the candidate draws a red bar
        // and sorts last — which is exactly the truth about building there.
        out.revenue = (nominal > 0.0f && taper < deposit_min_taper)
            ? 0.0f
            : nominal * m_scalar * taper * price(target);
    }
    else if (type == building_type::processing_facility)
    {
        if (const recipe* rcp = reg.get_recipe(recipe_id))
        {
            const float batches = econ.base_rate * wf * building_supply_scalar(bc);
            // TILES.md § Terrain as a throughput quantity: more output from the
            // same inputs, so the bonus lifts revenue and leaves input cost.
            const float terrain = terrain_bonus::processing_scalar(tc, rcp->group, rcp->name);
            for (std::size_t ri = 0; ri < resource_count; ++ri)
            {
                const float p = price(static_cast<resource_type>(ri));
                // BL-1187: an input is priced at what the processor would pay for
                // it (the caller's obtainable cost) when one is handed in.
                // An empty shelf's input is priced as its import (MARKETS.md).
                const float pin = input_unit_cost ? (*input_unit_cost)[ri]
                    : (rcp->inputs[ri] > 0.0f && shelf_imports(w, reg, *mkt, ri))
                        ? import_price(*mkt, ri, reg.price_band().import_mult, reg.price_band().ceil_mult)
                              * k_import_quantity_mult
                        : p;
                out.revenue    += rcp->outputs[ri] * batches * terrain * p;
                out.input_cost += rcp->inputs[ri]  * batches * pin;
            }
        }
    }
    // Port / Launchpad / Inland Logistics Hub produce nothing directly: revenue and
    // input cost stay zero, so net() is exactly their upkeep, negative by construction.

    // PRODUCTION.md § Power is an input: a running building draws its power need at the
    // staffing priced (the Logistic Point cover scales it, as `labour_for` scales the
    // draw the tick bills), at this market's posted power price. An exhausted site runs
    // nothing and draws none.
    if (type == building_type::processing_facility
        || (type == building_type::extraction_site && out.revenue > 0.0f))
    {
        const float need = building_power_need(reg, bc, cover);
        if (need > 0.0f)
        {
            out.power_qty   = need;
            out.power_cost  = need * price(resource_type::power);
            out.input_cost += out.power_cost;
        }
    }

    // BL-1922: a Rocket Works forecast at a loss is topped up by the ground's nation.
    if (type == building_type::processing_facility)
        if (const auto nit = w.tile_to_nation.find(tile_id); nit != w.tile_to_nation.end())
            out.topup = rocket_works_topup(w, reg.rockets(), nit->second, w.tiles.at(tile_id).body, reg.get_recipe(recipe_id), out.net(),
                                           out.revenue > 0.0f);
    return out;
}
