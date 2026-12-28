#include "world/campaign_settle.hpp"

#include "world/budget_system.hpp"     // apply_budget
#include "world/corp_command.hpp"      // run_firm_exits
#include "world/economy_system.hpp"    // run_economy_step
#include "world/hard_coded_world.hpp"  // generation_progress
#include "world/logistics.hpp"         // the network: reach and traversal cost
#include "world/market_clearing.hpp"   // clear_markets
#include "world/nation_generation.hpp" // BL-1452: repost_garrisons_on_cover, at the handoff
#include "world/fronts.hpp" // BL-1504: open_capital_defence, at the handoff
#include "world/nation_ai.hpp"         // run_nation_shq_ai: the SHQs set again after the garrison cut
#include "world/nation_step.hpp"       // run_nation_step
#include "world/shq.hpp"               // shq_handoff_floor (Ben, 2026-12-21)
#include "world/unit_roster.hpp"       // BL-1452: resolve_unit_upkeep - the settle cap keeps the wage back
#include "world/nation_tech.hpp"       // clear_research_at_handover (BL-1273)
#include "world/recipe_registry.hpp"   // logistics_cost, firm_exit
#include "world/standing.hpp"          // compute_corp_standings
#include "world/supply_system.hpp"     // advance / credit / dispatch convoys
#include "world/trade.hpp"             // run_trades (BL-1266)

#include <algorithm> // std::sort (BL-1321 readings)
#include <atomic>
#include <optional>

settle_tick_result run_settle_tick(world& w, const recipe_registry& live_reg, int econ_step,
                                   int day_tick, bool spectating,
                                   const settle_tick_hooks* hooks)
{
    // THE SETTLE IS GENERATION'S (Ben, 2026-11-07: raising prices must not change what a major
    // opens with; PRODUCTION.md § What a building costs and earns). Its ticks build at the
    // authored bills, so the opening position is what it would be with no cost curve at all.
    std::optional<recipe_registry> settle_reg;
    if (econ_step < k_campaign_settle_ticks && live_reg.has_cost_curve())
    {
        settle_reg.emplace(live_reg);
        settle_reg->use_authored_costs();
    }
    const recipe_registry& reg = settle_reg ? *settle_reg : live_reg;

    using clk = std::chrono::steady_clock;
    const auto stamp = [&](int i) {
        if (hooks != nullptr && hooks->lap_clock != nullptr)
            (*hooks->lap_clock)[static_cast<std::size_t>(i)] = clk::now(); // reported only
    };
    const auto lap_done = [&](int lap) {
        stamp(lap + 1);
        if (hooks != nullptr && hooks->after_lap != nullptr)
            hooks->after_lap(w, lap, hooks->ctx);
    };

    settle_tick_result out;
    stamp(0);

    // BL-568: the cadence key. The day tick is 90n at a quarter boundary and
    // rotates only half the corp_ai slots; this counter advances by exactly one
    // per step across the settle, live play and --verify, which is the schedule
    // every harness certifies.
    w.current_econ_tick = econ_step;

    // BL-1452 (Ben, 2026-10-29; AI_OPPONENT.md § 11): THE SETTLE BUILDS ONLY FROM SURPLUS.
    // On the settle's steps (0..11) every nation's spendable money is capped at what it
    // has gained since the settle began (`state_uncommitted_treasury`); the chest each
    // nation opened the settle on is recorded on its first settle step. Lowered, and the
    // record dropped, on every live step.
    w.settle_build_gate = econ_step < k_campaign_settle_ticks;
    w.settle_wage.clear();
    if (w.settle_build_gate)
    {
        for (const auto& [nid, nc] : w.nations)
            w.settle_chest.emplace(nid, nc.treasury); // first sight only: emplace never overwrites
        // This step's pending garrison wage, per nation (ascending unit id).
        std::vector<entity_id> uids;
        for (const auto& kv : w.units) uids.push_back(kv.first);
        std::sort(uids.begin(), uids.end());
        for (const entity_id uid : uids)
        {
            const unit_component& u = w.units.at(uid);
            if (u.count > 0 && w.nations.count(u.owner) != 0)
                w.settle_wage[u.owner] += resolve_unit_upkeep(u, reg.military().upkeep).credits;
        }
    }
    else
        w.settle_chest.clear();

    // BL-597: one shared passive/active Logistic Point pool for this tick --
    // handed to both dispatch_convoys (passive) and run_economy_step's march
    // pass (active) so the two genuinely contend for one anchor's capacity,
    // per LOGISTICS.md's bifold table. Local to this tick; never persisted
    // (LP is a per-tick RATE, ruling on NR-343).
    // BL-1066 / BL-995 (Ben, 2026-09-23): the convoy ORDER within the tick is
    // advance -> credit arrivals -> economy -> DISPATCH -> clearing -> budget
    // (SUPPLY.md § A shipment, "One beat per haul"). A delivery lands
    // BEFORE its destination clears, so it lists and sells there first; the
    // dispatch sits before the clear because auto-surplus sells every unit a
    // pool holds above its reservation, so a seller that has not chosen to
    // haul by the clear has sold at home. Dispatch reads LAST tick's resolved
    // prices and supply/demand (clear_markets rewrites them only below).
    advance_convoys(w);
    // BL-1529: the raid reads this tick's sweep, which the arrivals spend.
    std::vector<interception_record> interceptions = raid_convoys(w, reg, day_tick);
    credit_arrived_convoys(w, day_tick, &interceptions);
    lap_done(0); // convoys: advance + arrivals

    // BL-409 / BL-630: under spectate -- a spectate session, or the settle,
    // through which nobody is seated yet -- the strategic tier evaluates every
    // corp, the player's included: the prohibition the flag lifts has no
    // subject to protect, and every corp files real returns.
    out.report = run_economy_step(w, reg, spectating);
    out.report.interceptions = std::move(interceptions);
    // BL-1266 (TRADE.md): the trade pass, BEFORE the clear -- a trade buys on
    // its source shelf this tick and the clear bills it at the posted price. It
    // draws the same tick's LP pool the march (inside run_economy_step) already
    // drew from: armies claim first (the goods-vs-force priority LOGISTICS.md
    // says must be chosen, not inherited).
    out.trades = run_trades(w, reg, out.report);
    lap_done(1); // economy step (production + corp AI) + trade

    out.flows = clear_markets(w, reg, out.report);
    lap_done(2); // market clearing

    apply_budget(w, reg, out.flows, out.report.workforce_contention,
                 &out.report.budgets,
                 &out.report.buildings,        // BL-343: law enforcement seam
                 &out.report.building_labour); // BL-614: wages on the per-building grant
    // Sprint N3: the nation step -- score the due nations' weights, spend the
    // treasury against this tick's claims, dispatch the earmarked surveys, and
    // (BL-1273) run the quarter's research: RP into each nation's pool and down
    // its queue. After apply_budget so the treasury holds this quarter's levy
    // and tariff.
    run_nation_step(w, reg, out.report, w.current_econ_tick, spectating);
    lap_done(3); // budget + nation step

    // Lap 4 was BL-344's per-corp tech gates, retired with BL-1273 (NR-1022);
    // research now runs inside the nation step above. The lap stays, empty, so
    // every probe's lap indices keep their meaning.
    lap_done(4); // (retired: tech gates)

    // BL-262: this tick's standing profile, for the Corporations panel (a
    // transient cache the app keeps; a harness discards it). Then BL-743: the
    // insolvency wind-up, LAST -- it reads the returns this tick's apply_budget
    // just filed, and everything above already ran against the field as it
    // stood. Inert at unauthored params; the player's corp is exempt inside
    // the pass itself.
    out.standings = compute_corp_standings(w, out.flows);
    // BL-1407: firm exit retired with the corporation (FINANCE.md § Firm exit).

    // BL-1452 (Ben, 2026-10-29; MILITARY.md § Nation garrisons): A GARRISON IS POSTED
    // ONLY WHERE ITS NETWORK COVERS - the cover its nation's network reaches AT THE
    // HANDOFF. So at the end of the settle's last tick, whichever path ran it (the
    // app's `run_settle`, a harness's own loop), each generated garrison still standing
    // on its post is re-chosen on covered ground. Inside the lap, so a digest after it
    // sees the posted world. A no-op on a world with no generation record (a load).
    bool reset_shqs = false;
    if (econ_step == k_campaign_settle_ticks - 1 && !w.gen_garrisons.empty())
    {
        reset_shqs = true;
        if (!w.minor_army_fixed)
            print_garrison_income(size_garrisons_to_income(w, reg)); // BL-1617: its returns are filed
        w.minor_army_fixed = false;
        print_garrison_repost(repost_garrisons_on_cover(w, &reg.military()));
        // BL-1501: THE SHARE THE FIRST QUARTER LIVES ON. The daily pass reads
        // `lp_share_permille` (`stocks_after_day`) for the ninety days before the first live
        // economy tick resolves and writes its own (`run_nation_garrison_upkeep`), so what the
        // handoff leaves there is what every unit eats for a quarter. The last settle tick's
        // shares were read before the repost moved anyone, so every unit is read again here
        // off the supply bill (BL-1843: `preview_supply_bills`, a PREVIEW - the purse is read,
        // not charged), on the same claims and by upkeep's rule: no row asked for nothing,
        // and is whole.
        const lp_tick handoff = preview_supply_bills(w, reg, collect_supply_claims(w, reg));
        for (auto& [uid, u] : w.units) // keyed writes: order-free
        {
            if (w.nations.count(u.owner) == 0)
                continue;
            const auto it = handoff.supply_share.find(uid);
            u.lp_share_permille = it != handoff.supply_share.end() ? std::clamp(it->second, 0, 1000) : 1000;
        }
    }
    // BL-1504 (MILITARY.md § Defend province): a major opens defending its capital
    // province, from the posts just chosen.
    if (econ_step == k_campaign_settle_ticks - 1)
        (void)open_capital_defence(w);
    // THE KIT'S GRANT (Ben, 2026-11-05; NATION_GENERATION.md § Pass 7): every major starts play
    // on the same credits, so the settle's spread does not carry. Whatever the twelve ticks left
    // is replaced by the kit's figure, here, after the last return is filed: the grant stands
    // outside the returns, and the first play return opens on the figure. Stated per major.
    if (econ_step == k_campaign_settle_ticks - 1 && w.handoff_chest >= 0.0f)
    {
        std::vector<entity_id> majors;
        for (const auto& [nid, nc] : w.nations)
            if (nc.is_major)
                majors.push_back(nid);
        std::sort(majors.begin(), majors.end());
        for (const entity_id nid : majors)
        {
            nation_component& nc = w.nations.at(nid);
            out.handoff_grants.push_back({nid, nc.treasury, w.handoff_chest, nc.research_unbooked,
                                          nc.upkeep_unbooked, nc.refund_unbooked});
            std::printf("[opening_kit] handoff grant: major %llu closed the settle on %.1f, starts play on %.1f (grant %+.1f)\n",
                        static_cast<unsigned long long>(nid), static_cast<double>(nc.treasury),
                        static_cast<double>(w.handoff_chest),
                        static_cast<double>(w.handoff_chest) - static_cast<double>(nc.treasury));
            nc.treasury = w.handoff_chest;
            // The settle's last tick paid research and garrison wage (and took any refund) in
            // its nation step, AFTER its return was filed, so `apply_budget` would book them on
            // the first play return against the granted figure, which never held them, and that
            // return's net would not be its treasury less the figure. The grant replaces the
            // balance they moved, so they go with it (recorded on the grant line above).
            nc.research_unbooked = 0.0;
            nc.upkeep_unbooked   = 0.0;
            nc.space_unbooked    = 0.0; // BL-1802: the space part goes with it
            nc.refund_unbooked   = 0.0f;
            nc.refund_opening    = 0.0f;
        }
        w.handoff_chest = -1.0f;
    }
    // A MINOR'S KIT GRANT (Ben, 2026-12-20): the same figure as a major's, set or held to as a
    // ceiling, with the settle's unbooked last-tick money going as a major's does.
    if (econ_step == k_campaign_settle_ticks - 1 && w.handoff_chest_minor >= 0.0f)
    {
        for (auto& [nid, nc] : w.nations) // keyed writes: order-free
        {
            if (nc.is_major || (w.handoff_minor_ceiling && nc.treasury <= w.handoff_chest_minor))
                continue;
            nc.treasury          = w.handoff_chest_minor;
            nc.research_unbooked = 0.0;
            nc.upkeep_unbooked   = 0.0;
            nc.space_unbooked    = 0.0;
            nc.refund_unbooked   = 0.0f;
            nc.refund_opening    = 0.0f;
        }
        w.handoff_chest_minor   = -1.0f;
        w.handoff_minor_ceiling = false;
    }
    // NR-1446: the nation step above set every SHQ for the army before the cut and the treasury
    // before the grants. Set them again for the ones that stand, or the first month buys under a
    // cap priced for men and money now gone.
    if (reset_shqs)
    {
        std::printf("[handoff floor] %d nation(s) topped up\n", shq_handoff_floor(w, reg));
        run_nation_shq_ai(w, reg);
    }
    // The settle ends here: from the handoff every nation spends its whole treasury again.
    if (econ_step == k_campaign_settle_ticks - 1)
    {
        w.settle_build_gate = false;
        w.settle_chest.clear();
        w.settle_wage.clear();
        // THE SHELVES OPEN DEEP (Ben, 2026-12-22; MARKETS.md § The shelf economy). Here, not at
        // generation: the settle eats a deeper stock laid before it.
        for (auto& [mid, m] : w.markets) // each shelf on its own: the walk order cannot matter
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                const float cap = reg.grid_goods().ceiling(r);
                const float deep = m.inventory[r] * reg.price_band().handoff_shelf_mult;
                m.inventory[r] = cap > 0.0f ? std::max(m.inventory[r], std::min(deep, cap)) : deep;
            }
    }
    lap_done(5); // standings + exits (+ the handoff's garrison posts)

    return out;
}

void run_settle(world& w, const recipe_registry& reg, int ticks,
                const settle_tick_hooks* hooks, generation_progress* progress,
                settle_readings* readings)
{
    // BL-1265 (CORPORATION_GENERATION.md § Pass 4b): every opening stock still
    // held — a roster regenerated after the base world placed its own — goes on
    // the shelves before the first tick. Idempotent: a no-op when none is held.
    place_opening_stock(w);
    w.gen_opening_placed.clear(); // generation is over: nothing is unplaced after this
    // Every settle tick is spectating (nobody is seated: the seat is drawn from
    // what these ticks produce) at day tick 0 (the sim loop is rebuilt at Begin
    // and never advanced on the building screen). Econ steps 0..ticks-1: live
    // play continues the counter from `ticks`.
    //
    // THE INNER BAR COUNTS LAPS, NOT TICKS (Ben, 2026-09-25, NR-932). One tick
    // can cost 30-40x the others (tick 1: 44-62 s of a 69-114 s settle), so a
    // per-tick count held the round-6 bar still for most of the wait -- the
    // "a wait never looks stopped" rule failing by construction. The caller's
    // hooks are chained, not replaced, and the report is write-only, so the
    // tap cannot move a world. Why tick 1 costs what it does is BL-1117's.
    constexpr int laps = k_campaign_settle_lap_count;
    struct lap_tap
    {
        const settle_tick_hooks* inner;
        generation_progress*     progress;
        int                      step;
        int                      total;
    } tap{hooks, progress, 0, ticks * laps};
    settle_tick_hooks chained;
    if (hooks != nullptr) chained = *hooks;
    if (progress != nullptr)
    {
        chained.ctx       = &tap;
        chained.after_lap = [](const world& cw, int lap, void* ctx) {
            auto* t = static_cast<lap_tap*>(ctx);
            if (t->inner != nullptr && t->inner->after_lap != nullptr)
                t->inner->after_lap(cw, lap, t->inner->ctx);
            t->progress->report_sub(t->step * k_campaign_settle_lap_count + lap + 1, t->total);
        };
    }
    const settle_tick_hooks* use = (progress != nullptr) ? &chained : hooks;

    if (progress != nullptr) progress->report_sub(0, tap.total);
    for (int econ_step = 0; econ_step < ticks; ++econ_step)
    {
        tap.step = econ_step;
        settle_tick_result tick =
            run_settle_tick(w, reg, econ_step, /*day_tick=*/0, /*spectating=*/true, use);
        // BL-1321: the readings are COPIES off the tick's result and a const
        // read of the world after it -- write-only, so keeping them moves
        // nothing. Markets in ascending id (the world's map is unordered).
        if (readings != nullptr)
        {
            std::vector<entity_id> mids;
            mids.reserve(w.markets.size());
            for (const auto& kv : w.markets)
                mids.push_back(kv.first);
            std::sort(mids.begin(), mids.end());
            std::vector<settle_market_sample> row;
            row.reserve(mids.size());
            for (const entity_id mid : mids)
            {
                const market_component& mc = w.markets.at(mid);
                row.push_back({mid, mc.price, mc.supply, mc.demand});
            }
            readings->market_ticks.push_back(std::move(row));
            readings->last   = std::move(tick);
            readings->filled = true;
        }
    }
    // THE HANDOVER (BL-1273; RESEARCH.md: no nation opens ahead in technology).
    // The settle ran the nation step like any tick, so the base and any
    // University or institute accrued RP into pools; none of it carries into
    // play. Nothing queues during the settle — the nation research AI (BL-1275)
    // waits for `research_age_open`, and an empty queue spends no treasury — so
    // the clear drops only RP that cost the treasury nothing.
    clear_research_at_handover(w);
    if (progress != nullptr) progress->report_sub(0, 0);
}
