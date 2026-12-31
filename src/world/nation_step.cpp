#include "nation_step.hpp"

#include "components.hpp"
#include "condition_set.hpp" // BL-573: evaluate_condition, the contract predicate
#include "economy_system.hpp"
#include "hex_neighbors.hpp" // BL-572: border-tile adjacency, mirroring nation_generation.cpp's own
#include "logistics.hpp"     // BL-572: body_tile_grid, for the same
#include "market_clearing.hpp" // BL-1227: market_for_tile, for record_market_wants
#include "nation_ai.hpp"
#include "nation_budget.hpp"
#include "nation_generation.hpp" // BL-572: garrison_strength_in
#include "nation_tech.hpp"       // BL-1273: advance_research
#include "network_upkeep.hpp"    // BL-643: the logistics_maintenance line's consumer
#include "province.hpp"          // BL-572: province_holder_for, province lookup
#include "recipe_registry.hpp"
#include "space_assets.hpp"      // BL-1327: the quarterly space-asset step
#include "stations.hpp"          // BL-1583/BL-1585: the station step, astronaut training
#include "orbital_market.hpp"
#include "space_effects.hpp"     // BL-1584/BL-1586: module and satellite effects
#include "space_units.hpp"       // BL-1594/BL-1595: the space units' quarter
#include "debris.hpp"            // BL-1598: the debris quarter
#include "space_programme.hpp"   // BL-644: the space_programme line's consumer
#include "survey_system.hpp"
#include "unit_roster.hpp" // BL-571: resolve_unit_upkeep, unit_upkeep_params
#include "world.hpp"
#include "recruits.hpp"          // BL-1550: wing_crew
#include "sea_combat.hpp"        // BL-1550: ship_crew

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <vector>

void record_market_wants(world& w, const std::vector<market_want>& wants)
{
    for (const market_want& mw : wants)
    {
        auto mit = w.markets.find(mw.market);
        if (mit == w.markets.end())
        {
            const auto nit = w.nations.find(mw.nation);
            if (nit == w.nations.end() || nit->second.capital_tile == null_entity)
                continue;
            mit = w.markets.find(market_for_tile(w, nit->second.capital_tile));
            if (mit == w.markets.end())
                continue;
        }
        note_unposted_bid(mit->second, static_cast<std::size_t>(mw.resource), mw.quantity,
                          w.current_econ_tick);
    }
}

void run_nation_step(world& w, const recipe_registry& reg, economy_report& report,
                     int econ_tick, bool spectating)
{
    // ---- 0. Tax and Discontent (BL-1335, NATIONS.md § Taxes and Discontent):
    // the tax was taken in apply_budget (before the returns were filed), so it
    // is already in the treasury this quarter's budget spends; here it is
    // reported, and Discontent takes the tier's pressure. Not in the settle.
    run_nation_taxes(w, reg.tax(), report);

    // ---- 1. Score: the nations due this tick overwrite their slot -----------
    const nation_ai_params& p = reg.nation_ai();
    const std::map<entity_id, nation_budget> due =
        score_national_budgets(w, p, econ_tick, &report.nation_scores);
    for (const auto& [n, weights] : due)
        w.nation_budgets[n] = weights;

    // ---- 2. Gather: this tick's claims, emitted by corp_ai earlier in the tick
    // `run_national_budget` sorts them into its own walk order; the report's
    // vector is left as emitted so a reader sees the order the scorer produced.
    //
    // ---- 2b. ...plus the state's OWN claims: the space programme (BL-644).
    // The one line whose claimant is the nation itself — the payee is the
    // supplier whose pool holds the launch lot, so the claim/transfer machinery
    // fits it exactly, and the derivation appends its earmarked claims here in
    // the same walk order everything else is pinned to. The returned intents
    // carry what each claim is FOR (good, quantity, pool) and are settled after
    // the spend.
    std::vector<market_want> wants; // BL-1227: the off-book want, filled or not
    std::vector<space_purchase> space = derive_space_programme_claims(
        w, w.nation_budgets, reg.space_programme(), reg.price_band().reservation_mult,
        report.budget_claims, &wants);

    // ---- 2c. ...and network upkeep (BL-643): the logistics_maintenance
    // line's consumer, the same state-purchase shape one claim kind over —
    // UNEARMARKED, so rule 3's pro-rata fill applies and a half-funded network
    // buys half its materials (network_upkeep.hpp says why that is the right
    // shape for a continuous sink where the launch lot's lump is not).
    std::vector<network_purchase> network = derive_network_upkeep_claims(
        w, w.nation_budgets, reg.network_upkeep(), reg.price_band().reservation_mult,
        report.budget_claims, &wants);
    record_market_wants(w, wants);
    const std::vector<budget_claim>& claims = report.budget_claims;

    // ---- 3. Spend: the pure pass -------------------------------------------
    run_national_budget(w, w.nation_budgets, claims, &report.national_budget);

    // ---- 4. Dispatch the earmarks, in transfer order -----------------------
    // A paid public_exploration transfer bought a survey of its subject body.
    // The dispatched survey probe is retired (BL-1639 (retire survey probe)), so
    // no survey can start and the credit always goes back: a corp never keeps an
    // earmark it could not spend (NR-568: earmarked, not fungible). No claimant
    // files one since the survey candidate retired with the probe.
    for (const budget_transfer& t : report.national_budget.transfers)
    {
        if (t.credits <= 0.0f) continue;

        earmark_result er;
        er.corp    = t.corp;
        er.nation  = t.nation;
        er.subject = t.subject;
        er.credits = t.credits;

        if (t.line == budget_priority::public_exploration && t.subject != null_entity)
        {
            er.dispatched = false; // BL-1639: nothing to dispatch; the credit returns
            {
                // Claw back: reverse the transfer in the same two places the
                // pass wrote it, so the tick's books still balance.
                // BL-1402: the payee's purse, owner-generic (`purse_of`): a nation
                // payee gives back what the pass credited to its treasury.
                auto nit = w.nations.find(t.nation);
                if (float* purse = purse_of(w, t.corp)) *purse -= t.credits;
                if (nit != w.nations.end())      nit->second.treasury += t.credits;
            }
            report.earmarks.push_back(er);
            // An earmark leaves the balance where it found it (credit in, cost
            // out, same tick), so it is NOT a subsidy line on the corp's ledger:
            // `net()` must stay "the delta added to the balance this tick". What
            // the nation bought is on `report.earmarks`, which is what BL-555
            // renders — "who is paying me, on what".
            continue;
        }

        // A space_programme transfer (BL-644) is settled BELOW, goods for
        // credit, and folded onto `subsidies` only once the goods actually
        // left the pool — a clawed-back purchase must not appear as income.
        if (t.line == budget_priority::space_programme)
            continue;

        // A logistics_maintenance transfer (BL-643) is likewise settled below
        // (4c), goods for credit, and folded onto `subsidies` only once the
        // materials actually left the pool. No in-process producer other than
        // derive_network_upkeep_claims puts a claim on this line, so nothing
        // that used to reach the generic subsidy fold is re-routed by this.
        if (t.line == budget_priority::logistics_maintenance)
            continue;

        // An unearmarked transfer (no line has one yet — BL-538's other lines
        // will) IS a subsidy: credit that stays on the balance. `net()` carries
        // it so the delta is explained rather than appearing as income from
        // nowhere.
        // BL-1402 / BL-1407: every payee is a NATION, which keeps no subsidy row
        // — its credit landed on its treasury and the transfer record is its
        // account — so no row is minted for it here.
        (void)t;
    }

    // ---- 4b. Settle the space programme (BL-644): each paid claim's lump
    // leaves the supplier's pool and ceases to exist — the terminal sink the
    // State demand channel promises (MARKETS.md § Demand channels). Unlike the
    // survey earmark the credit STAYS on the supplier's balance (it is a
    // sale), so a completed purchase is folded onto `subsidies` — the field is
    // "credits received from a nation this tick", and `net()` must explain the
    // delta. A clawed-back purchase moved nothing net and folds nothing.
    settle_space_purchases(w, space, report.national_budget);
    for (const space_purchase& sp : space)
        if (sp.completed && sp.supplier != null_entity) // BL-742: a market buy pays no corp
            report.budgets[sp.supplier].subsidies += sp.credits;
    report.space_purchases = std::move(space);

    // ---- 4c. Settle network upkeep (BL-643): each funded claim's pro-rata
    // fraction of the material bill leaves the supplier's pool and ceases to
    // exist — the Infrastructure demand channel's terminal sink (MARKETS.md
    // § Demand channels). The credit is a sale exactly as 4b's is, folded
    // onto `subsidies` only when the goods actually moved.
    settle_network_purchases(w, network, report.national_budget);
    for (const network_purchase& np : network)
        if (np.completed && np.supplier != null_entity) // BL-742: a market buy pays no corp
            report.budgets[np.supplier].subsidies += np.paid;
    report.network_purchases = std::move(network);

    // ---- 5. Garrison upkeep (BL-571) — the military_research line's first
    // consumer, and the ONE line this pass debits without going through
    // run_national_budget's claim/transfer machinery. See nation_step.hpp's
    // own comment on run_nation_garrison_upkeep for why.
    run_nation_garrison_upkeep(w, reg, &report.logistic_points);

    // ---- 6. Research (BL-1273, RESEARCH.md) — the academic_research line's
    // consumer, on the garrison-upkeep precedent (no corp claimant: the share is
    // recomputed and spent as a direct expenditure), plus Universities and
    // research institutes, into each nation's pool and down its queue. Once
    // per economy tick (a month, BL-1642).
    //
    // BL-1275 first: an AI nation whose queue is idle queues ONE frontier node
    // (nation_ai.cpp, choose_research_node) through the legal enqueue verb, so
    // the RP flow into it. Never the player's nation in play. Then, after the
    // pass, the bounded re-pick: a nation whose node completed and whose pool
    // already covers the next pick takes it (at most the quarter's bound, spread
    // over its months). BL-1642: the idle-queue pick is ONE a quarter, as ruled -
    // taken on the quarter's last month - so a quarter's picks stay 1 + 8.
    // BL-1968: the deed record first, so a deed met this month completes its quest this month.
    advance_deeds(w, reg, report);
    run_nation_research_ai(w, reg, spectating, &report.research_picks); // Ben, 2026-11-14: monthly
    advance_research(w, reg.research(), &report.research);
    run_nation_research_repick(w, reg, spectating, &report.research_picks);

    // ---- 6a. The space pick (BL-1589, AI_OPPONENT.md § 11, Ben 2026-11-10) —
    // every non-player nation takes at most one near-space action through the
    // command seam, after research (so a key completed this quarter is usable)
    // and before the order queue and the asset step (so a launch is this
    // quarter's). Never the player's nation; nothing in the settle.
    // BL-1642: "at most one a quarter" holds on the monthly tick - the pick runs on
    // the quarter's last month only.
    run_nation_space_ai(w, reg, &report.space_picks); // Ben, 2026-11-14: monthly
    // ---- 6a'. The far-space pick (BL-1608, the same grant) — the sibling faculty:
    // at most one far-space verb per non-player nation (designs, raises, moves,
    // the base programme, bombard), after the near pick so a station core
    // launched this quarter is already the world it reads. Never the player's.
    // BL-1642: one a quarter, on the quarter's last month, as the near pick.
    run_nation_far_space_ai(w, reg, &report.far_space_picks); // Ben, 2026-11-14: monthly
    // ---- 6a''. The pad settings (BL-1927) — each rival pad's boost method and arrivals
    // setting, for the month of rocket trade that follows. Never a seated nation's.
    run_nation_pad_ai(w, reg, &report.pad_setting_picks);
    // ---- 6a'''. The SHQ intake (BL-1868, AI_OPPONENT.md § 11, 2026-12-18) - each rival's own
    // SHQ's targets and caps, re-read from its units' draw and its treasury, for the intake that
    // runs in next month's economy step. Never a seat's, held or not.
    run_nation_shq_ai(w, reg, nullptr, spectating);
    // ---- 6a'''. Food and water for a rival's own bases (BL-1929): standing orders, flown
    // by the next month's rockets. Never a seat's, held or not.
    run_nation_base_supply_ai(w, reg, &report.base_supply_picks);

    // ---- 7. Space assets (BL-1327, SPACE_ASSETS.md) — arrivals, then each
    // placed asset's quarterly upkeep paid whole from its owner's treasury or
    // counted unpaid (decaying, then lost). Ascending asset id; an empty store
    // does nothing, so a world that never launched ticks as before.
    // BL-1598 (SPACE_ASSETS.md § Debris): what stands in orbit before the space
    // steps, so step 7e can leave debris for whatever they lose.
    const space_loss_watch debris_watch = watch_space_losses(w);
    run_space_asset_step(w, reg.space_assets(), econ_tick, &report.space_assets);

    // ---- 7b. Stations and astronauts (BL-1583 / BL-1585, SPACE_ASSETS.md) —
    // after the asset step, so a part lost there is swept here: training centres
    // fill the astronaut pools, a lost core loses its station, a lost module frees
    // its slot, refits complete, and the budgets are counted. No station and no
    // centre does nothing, so a world without them ticks as before.
    run_station_step(w, reg.stations(), econ_tick, &report.stations);

    // ---- 7b'. The orbital markets (Ben, 2026-12-28, SPACE_ASSETS.md § The orbital
    // market) - opened and priced before the stations trade on them.
    run_orbital_markets(w, reg);

    // ---- 7c. Space effects (BL-1584 / BL-1586, SPACE_ASSETS.md) — right after
    // the station step, so the budgets it counted are the ones the modules work
    // by: life support buys its rations and water, factories trade a lot,
    // satellites map regions.
    // No asset and no station does nothing, so such a world ticks as before.
    run_space_effects(w, space_effects_params{}, reg.stations(), reg.price_band().reservation_mult,
                      econ_tick, &report.space_effects);
    // ---- 7c'. Solar storms (BL-1605, EVENTS.md § Solar storms) — a READ of the
    // quarter's storm, derived from seed and tick: who it struck (the effects
    // above already ran dark) and whom a satellite warns of the next. Nothing
    // in space reports nothing.
    run_solar_storm_report(w, reg.stations(), econ_tick, &report.solar_storms);
    // ---- 7d. Space units (BL-1594 / BL-1595, SPACE_FLEETS.md) — after the station
    // step, so a lost station's depot stock is dropped: each unit's upkeep (unpaid
    // counts, lost at the dial), then each station Dock's propellant fill off its owner's
    // home shelf. Empty stores do nothing, so a world without them ticks as before.
    run_space_unit_quarter(w, reg.space_units(), reg.stations(), econ_tick);

    // ---- 7e. Debris (BL-1598, SPACE_ASSETS.md § Debris) — after every space step,
    // so the quarter's losses (upkeep, a fallen station's sweep) leave their debris:
    // then wear on the satellites and station cores (the worn-out add theirs — the
    // cascade), the idle Tugs clear, and drag thins low orbit. An empty store with
    // nothing lost does nothing, so a world without debris ticks as before.
    run_space_debris_quarter(w, reg.space_debris(), debris_watch);
    // ---- 7f. Off-world bases (BL-1601, NATIONS.md § Off-world bases) — after the
    // unit step, so colonists aboard a unit lost there are dropped: each base buys
    // its life support off its own market, or shrinks. No base and no colonist does
    // nothing, so a world without them ticks as before.
    {
        offworld_base_params bp;
        bp.reservation_mult = reg.price_band().reservation_mult;
        run_offworld_base_quarter(w, bp);
    }
    // ---- 7g. Space firsts (BL-1606, ERAS.md § Firsts) — after every space step, so
    // a satellite arriving this quarter is read the quarter it arrives.
    run_space_firsts(w, reg.research());

    // ---- 8. The tax tier (BL-1335) — LAST, so the scorer reads this quarter's
    // whole budget (rationed lines, the research line) and the Discontent the
    // quarter left. The tier it picks taxes from the next quarter. Never the
    // player's nation in a seated session.
    if (research_age_open(w)) // never in the settle: play opens at tier III
        run_nation_tax_ai(w, reg, report, econ_tick, spectating, &report.tax_picks);
}

bool set_nation_tax_tier(world& w, entity_id nation, int tier)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end() || !tax_tier_valid(tier))
        return false;
    nit->second.tax_tier = tier;
    return true;
}

void run_nation_taxes(world& w, const tax_params& p, economy_report& report)
{
    // Never in the campaign settle: every nation opens play at tier III with
    // Discontent 0 (the research age's own boundary).
    if (w.nations.empty() || !research_age_open(w))
        return;

    // The tax itself was taken inside apply_budget's state pass (BL-1403: the
    // tier's share of the wages the nation's buildings paid). Here it is only
    // reported, off the state ledger, ascending nation id (std::map).
    // `firms_taxed` now counts the nation itself, 1 when anything was taxed.
    std::map<entity_id, nation_tax_row> rows;
    for (const auto& [nid, led] : w.state_ledger)
    {
        if (!(led.taxes > 0.0f))
            continue;
        nation_tax_row& r = rows[nid];
        r.collected += led.taxes;
        ++r.firms_taxed;
    }

    // Discontent: every nation, ascending id.
    std::vector<entity_id> ids;
    ids.reserve(w.nations.size());
    for (const auto& kv : w.nations)
        if (!kv.second.ended) // BL-1562: an ended nation governs nobody
            ids.push_back(kv.first);
    std::sort(ids.begin(), ids.end());
    for (const entity_id n : ids)
    {
        nation_component& nc = w.nations.at(n);
        nation_tax_row r = rows.count(n) != 0 ? rows.at(n) : nation_tax_row{};
        r.nation          = n;
        r.tier            = nc.tax_tier;
        r.discontent_from = nc.discontent;
        nc.discontent     = discontent_after_quarter(nc.discontent, nc.tax_tier, p);
        r.discontent_to   = nc.discontent;
        report.taxes.push_back(r);
    }
}

float discontent_output_scalar(const world& w, entity_id tile, const tax_params& p)
{
    const auto tn = w.tile_to_nation.find(tile);
    if (tn == w.tile_to_nation.end())
        return 1.0f;
    const auto nit = w.nations.find(tn->second);
    if (nit == w.nations.end())
        return 1.0f;
    return 1.0f - discontent_penalty(discontent_reading(w, nit->first, nit->second.discontent), p);
}

float discontent_reading(const world& w, entity_id nation, float held)
{
    return std::clamp(nation_scalar(w, nation, modifier_subject::discontent, effect_target{}, held), 0.0f, 1.0f);
}

float nation_discontent(const world& w, entity_id nation)
{
    const auto it = w.nations.find(nation);
    return it == w.nations.end() ? 0.0f : discontent_reading(w, nation, it->second.discontent);
}

float nation_discontent_forecast(const world& w, entity_id nation, const tax_params& p, int months)
{
    const auto it = w.nations.find(nation);
    if (it == w.nations.end())
        return 0.0f;
    float d = it->second.discontent;
    for (int m = 0; m < months; ++m)
        d = discontent_after_quarter(d, it->second.tax_tier, p); // one econ tick: a month
    return discontent_reading(w, nation, d);
}


float nation_crew_wage_bill(const world& w, const recipe_registry& reg, entity_id nation)
{
    // The same wage per head as a soldier (Ben, 2026-11-08), for what stands: a wing or
    // ship still mustering has drawn no pay yet. Ascending by the containers' own order;
    // the sum of per-hull terms is the only thing read.
    const float per_head = reg.military().upkeep.credits_per_head;
    float bill = 0.0f;
    for (const auto& [wid, wg] : w.wings)
        if (wg.owner == nation && wg.muster_days <= 0)
            bill += per_head * static_cast<float>(wing_crew(reg, wg.type));
    for (const auto& [sid, s] : w.ships)
        if (s.owner == nation && s.muster_days <= 0)
            bill += per_head * static_cast<float>(ship_crew(reg, s.type));
    return bill;
}

float nation_wage_bill(const world& w, const recipe_registry& reg, entity_id nation)
{
    const unit_upkeep_params& up = reg.military().upkeep;
    float bill = nation_crew_wage_bill(w, reg, nation);
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && u.count > 0)
            bill += resolve_unit_upkeep(u, up).credits;
    for (const auto& [sid, s] : w.ships)
        for (const auto& [uid, u] : s.aboard)
            if (u.owner == nation)
                bill += resolve_unit_upkeep(u, up).credits;
    return bill;
}

bool nation_wages_short(const world& w, const recipe_registry& reg, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    return nit != w.nations.end() && std::max(0.0f, nit->second.treasury) < nation_wage_bill(w, reg, nation);
}

void run_nation_garrison_upkeep(world& w, const recipe_registry& reg, const lp_tick* lp)
{
    if ((w.units.empty() && w.ships.empty() && w.wings.empty()) || w.nations.empty())
        return;

    const unit_upkeep_params& up = reg.military().upkeep;

    // Nation-owned units, bucketed by owner, both levels ascending: `std::map`
    // for the nation walk, and the unit ids within each bucket pushed in the
    // ascending order they were visited (w.units' own ids, pre-sorted).
    std::map<entity_id, std::vector<entity_id>> by_nation;
    {
        std::vector<entity_id> ids;
        ids.reserve(w.units.size());
        for (const auto& kv : w.units)
            ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        for (const entity_id id : ids)
        {
            const unit_component& u = w.units.at(id);
            if (u.count <= 0)
                continue;
            if (w.nations.find(u.owner) == w.nations.end())
                continue; // a corp-owned unit — economy_system.cpp's own pass
            by_nation[u.owner].push_back(id);
        }
    }
    // BL-1531 (MILITARY.md § Sea, landings): a unit aboard a transport draws nothing, but its
    // wage is still the nation's, so a fleet of transports is no way off the payroll.
    std::map<entity_id, float> aboard_bill;
    for (const auto& [sid, s] : w.ships)
        for (const auto& [uid, u] : s.aboard)
            if (w.nations.find(u.owner) != w.nations.end())
            {
                aboard_bill[u.owner] += resolve_unit_upkeep(u, up).credits;
                by_nation[u.owner]; // a nation with its whole army afloat still pays
            }
    // BL-1550: crews are on the same bill, and a nation with only hulls still owes it.
    std::map<entity_id, float> crew_bill;
    for (const auto& [wid, wg] : w.wings)
        if (w.nations.find(wg.owner) != w.nations.end())
            crew_bill.emplace(wg.owner, 0.0f);
    for (const auto& [sid, s] : w.ships)
        if (w.nations.find(s.owner) != w.nations.end())
            crew_bill.emplace(s.owner, 0.0f);
    for (auto& [nation, b] : crew_bill)
    {
        b = nation_crew_wage_bill(w, reg, nation);
        by_nation[nation];
    }
    if (by_nation.empty())
        return;

    for (const auto& [nation_id, unit_ids] : by_nation) // std::map: ascending
    {
        nation_component& nc = w.nations.at(nation_id);

        // The bill: the SAME credit-half formula a corp unit's wage uses
        // (budget_system.cpp's own `force_upkeep` accumulation), summed over
        // this nation's garrison alone.
        float bill = 0.0f;
        for (const entity_id uid : unit_ids)
            bill += resolve_unit_upkeep(w.units.at(uid), up).credits;
        if (const auto ab = aboard_bill.find(nation_id); ab != aboard_bill.end())
            bill += ab->second;

        if (const auto cb = crew_bill.find(nation_id); cb != crew_bill.end())
            bill += cb->second;

        // BL-1550 (Ben, 2026-11-08; MILITARY.md § What a force costs): A FLAT BILL. It is owed
        // whatever the budget weights say and is no line's share; the treasury pays what it holds.
        const float paid = std::min(std::max(0.0f, nc.treasury), bill);

        if (paid > 0.0f)
        {
            // A direct expenditure — see the credit-wage precedent in this function's
            // own doc comment. BL-1539: booked on the next quarterly return as its
            // `upkeep`, inside its net (a standing cost, the same leak as research).
            const float before = nc.treasury;
            nc.treasury -= paid;
            nc.upkeep_unbooked += static_cast<double>(before) - static_cast<double>(nc.treasury);
        }

        // Shortfall reads exactly like run_unit_upkeep's own decay rule, ONE
        // bill for the whole garrison rather than a per-unit draw: bill <= 0
        // means `paid == bill == 0`, so `unmet` is false and every unit
        // recovers — inert at the shipped (all-zero) rates, matching the corp
        // path.
        //
        // BL-1445: the unit's Logistic Point share is the rule's third trigger - the
        // target is the lesser of the bill's and the share, and the factor steps
        // toward it (see the header). A full share leaves the bill's rule exactly.
        const bool unmet = paid < bill;
        const bool lp_known = lp != nullptr && lp->resolved;
        for (const entity_id uid : unit_ids)
        {
            unit_component& u = w.units.at(uid);
            int target = unmet ? 0 : 1000;
            if (lp_known)
            {
                // BL-1452: the road share resupplies the carried stocks, with the shelf's
                // bought share beside it (BL-1678: the lower of the two) — stored as granted,
                // never stepped, and never lowered by the bill. A unit the resolver holds no
                // row for asked for nothing, and is whole.
                int share = 1000;
                if (const auto it = lp->supply_share.find(uid); it != lp->supply_share.end())
                    share = std::clamp(it->second, 0, 1000);
                u.lp_share_permille = share;
                target = std::min(target, share);
            }
            if (u.supply_factor_permille > target)
                u.supply_factor_permille =
                    std::max(target, u.supply_factor_permille - up.supply_decay_permille);
            else
                u.supply_factor_permille =
                    std::min(target, u.supply_factor_permille + up.supply_recovery_permille);
        }
    }
}

// ---------------------------------------------------------------------------
// BL-572 — derive_contract_offers. See nation_step.hpp's own comment for the
// design and the four moves; this is the arithmetic.
// ---------------------------------------------------------------------------

namespace {

/// The hex neighbour of `tile` on `side` (0..5), or null_entity when the step
/// leaves the grid. Columns WRAP, rows do not — the same rule every other
/// tile-adjacency helper in this project walks (nation_ai.cpp's own
/// `neighbour_tile`, nation_generation.cpp's `garrison_neighbour_tile`).
/// A THIRD, file-scoped copy rather than a shared one: nation_ai.cpp's is
/// built over a pure, const raster for its own purity contract, and
/// nation_generation.cpp's is private to that translation unit — reusing
/// either from here would mean exporting machinery neither file's own scope
/// calls for. `w` is non-const only because `body_tile_grid` memoises.
entity_id offer_neighbour_tile(world& w, entity_id tile, int side)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return null_entity;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return null_entity;
    const int gw = bit->second.grid_width;
    const int gh = bit->second.grid_height;
    if (gw <= 0 || gh <= 0)
        return null_entity;

    const hex_neighbors::coord c =
        hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, side);
    if (c.gy < 0 || c.gy >= gh)
        return null_entity;
    int nx = c.gx % gw;
    if (nx < 0)
        nx += gw;

    const std::vector<entity_id>& grid = body_tile_grid(w, tit->second.body);
    const std::size_t idx = static_cast<std::size_t>(c.gy) * static_cast<std::size_t>(gw)
                           + static_cast<std::size_t>(nx);
    return idx < grid.size() ? grid[idx] : null_entity;
}

/// True iff any tile of @p pr is hex-adjacent to a tile @p nid holds — the
/// same border test `seed_nation_garrisons` (nation_generation.cpp) applies
/// with the roles reversed (there: a province of THIS nation touching the
/// neighbour; here: a province of the NEIGHBOUR touching this nation).
bool province_touches_nation(world& w, const province& pr, entity_id nid)
{
    for (const entity_id tile : pr.tiles)
        for (int side = 0; side < 6; ++side)
        {
            const entity_id nb = offer_neighbour_tile(w, tile, side);
            if (nb == null_entity)
                continue;
            const auto tnit = w.tile_to_nation.find(nb);
            if (tnit != w.tile_to_nation.end() && tnit->second == nid)
                return true;
        }
    return false;
}

/// This tick's spendable share of the `contracted_force` line for @p nid — the
/// SAME formula `run_nation_garrison_upkeep` computes inline for
/// `military_research` (spendable = treasury x (1 - reserve); share =
/// spendable x weight / sum(weights)), factored out here rather than shared
/// with that function so each line's consumer stays a self-contained read of
/// `w.nation_budgets`, exactly as BL-538's other line consumers will be.
/// Zero — inertly — for a nation with no treasury, no authored budget, or no
/// weight on this line.
float contracted_force_share(const world& w, entity_id nid)
{
    const auto ncit = w.nations.find(nid);
    if (ncit == w.nations.end() || !(ncit->second.treasury > 0.0f))
        return 0.0f;

    const auto bit = w.nation_budgets.find(nid);
    if (bit == w.nation_budgets.end())
        return 0.0f;

    const nation_budget& bud     = bit->second;
    const float          reserve = std::clamp(bud.reserve_fraction, 0.0f, 1.0f);
    const float          spendable = budget_tick_spendable(ncit->second.treasury, reserve);
    if (!(spendable > 0.0f))
        return 0.0f;

    float weight_total = 0.0f;
    for (std::size_t i = 0; i < priority_count; ++i)
        if (std::isfinite(bud.weights[i]) && bud.weights[i] > 0.0f)
            weight_total += bud.weights[i];
    if (!(weight_total > 0.0f))
        return 0.0f;

    const std::size_t li = static_cast<std::size_t>(budget_priority::contracted_force);
    if (!(bud.weights[li] > 0.0f))
        return 0.0f;

    return spendable * (bud.weights[li] / weight_total);
}

} // namespace

