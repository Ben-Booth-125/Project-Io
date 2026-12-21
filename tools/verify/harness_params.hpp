// ---------------------------------------------------------------------------
// Shared harness world_params helper
// ---------------------------------------------------------------------------
// Wiring the Era -1 year-tick sim into generation (2026-08-12) added ~23 s to
// EVERY world any caller builds, and most harnesses build two or more. Harnesses
// that audit tiles, roads, corporations, economy arithmetic or determinism do
// not test the pre-epoch era at all, and were paying its whole cost — several
// past their ctest timeouts, which is what stopped the gate being trustworthy.
//
// `no_prehistory()` says, in one greppable word, "this harness does not test the
// era". It is a SCOPE declaration, not a speed hack: the harnesses that DO test
// the era (era_world_harness, history_sim_harness, history_sweep,
// stepped_clock_harness) must not use it.
//
// Determinism is untouched — prehistory_years is part of world_params, so the
// same params still produce the same world.
#pragma once

#include "scripting/lua_state.hpp"
#include "world/hard_coded_world.hpp"
#include "world/world_gen_config.hpp"

/// The caller's params with the pre-epoch year-tick sim switched off.
inline world_params no_prehistory(world_params p = {})
{
    p.prehistory_years = 0;
    return p;
}

// ---------------------------------------------------------------------------
// The two arcs (BL-1044)
// ---------------------------------------------------------------------------
// BL-1044 turned the Industrialisation span and BL-1037's corridor tier ON by
// default, so `world_params{}` is the SHIPPED world: the 1960 close, and the
// charter web the world's own stockpile buys. The world before it — span off,
// tier off — is the LEGACY arc: the world BL-1031's digest pins were taken on,
// kept buildable for the harnesses that still name it as a control. Its digest
// pins in player_seed_sweep retired with the legacy roster (Ben, 2026-10-26,
// BL-1408); they had stood since 2026-09-18.
// A harness names its arc here instead of flipping the two switches itself, so
// "legacy" means one world everywhere.
enum class world_arc
{
    shipped, ///< `world_params{}`'s own: the span and the tier on (BL-1044)
    legacy,  ///< the pre-BL-1044 world: the span off, the tier off
};

inline const char* world_arc_name(world_arc a)
{
    return a == world_arc::legacy ? "legacy" : "shipped";
}

/// @p p (default `world_params{}`) on @p a's arc. The shipped arc changes
/// nothing; the legacy arc switches the span and the tier off.
inline world_params arc_params(world_arc a, world_params p = {})
{
    if (a == world_arc::legacy)
    {
        p.industrialisation_span_enabled  = false;
        p.resume_seeds_corridor_tier = false;
    }
    return p;
}

// ---------------------------------------------------------------------------
// Shared generation-config helper (2026-08-26, NR-686's sibling defect)
// ---------------------------------------------------------------------------
// `make_hard_coded_world`'s `gen_cfg` parameter defaults to the C++ fallback,
// which prices **10 of 47** resources where `scripts/world_gen.lua` authors
// **42**. Markets are seeded from that table, so a harness that omits the
// argument measures a world in which stone, timber, clay, fibre, planks and
// tools are UNPRICED — not cheap, unquoted — and every site working them is
// unsellable at any workforce.
//
// That is not a small divergence and it is invisible: it invalidated a whole
// sprint's spawn-viability numbers, and was found in THREE harnesses on one day
// (spawn_solvency, material_floor's counterfactual, player_seed_sweep). Loading
// world_gen.lua into the Lua state is NOT sufficient — the table must be PARSED
// into a config object and PASSED. One harness made exactly that half-fix.
//
// Use this from any harness whose subject touches PRICES, MARKETS, INCOME or
// PROFITABILITY. A Lua-free logic harness (tile generation, partitioning,
// determinism) legitimately keeps the fallback — prices are not its subject —
// and `world_gen_config::is_fallback` lets it SAY so rather than leave a reader
// guessing which of the two worlds a number came from.
inline world_gen_config parsed_gen_config(lua_state& lua)
{
    world_gen_config cfg{};
    cfg.load_from_lua(lua);
    return cfg;
}

// ---------------------------------------------------------------------------
// The shipped start's economic substrate (BL-979)
// ---------------------------------------------------------------------------
// app::start_new_game_prelude does not spawn the background economy with a bare
// generate_background_firms call any more. Since BL-770 phase 6 it SEARCHES:
// setup_world + load_economy, then `search_landscape` over PLACEMENT alone
// (Ben, 2026-11-12, BL-1646; the roster and road-tier axes are retired), every
// candidate REPLACING the world-gen specialists and chartering its web from the
// budget — then `apply_landscape_candidate(winner)`, then a second
// assign_default_recipes.
//
// Nine instruments kept the bare call after the search landed, so every one of
// them measured the SEED CANDIDATE — the walk's starting point — rather than
// the world the player gets. That is BL-714's "instruments that cannot see
// their subject" recurring, and it is why this helper exists: ONE place that
// mirrors app.cpp's sequence, so a harness cannot quietly drift from the game
// again. Use it from any harness whose subject is the shipped economy.
//
// It MIRRORS; it does not re-implement. The search params are the ones app.cpp
// passes (read them there before changing these) and the search itself is
// src/world/landscape_search.cpp. A single-candidate walk (`search = false`)
// applies the seed candidate unsearched — the specialist roster regenerated at
// the seed's count and placement, plus generate_background_firms(seed) — so an
// instrument that deliberately wants the seed candidate says so with the flag
// rather than by calling generate_background_firms itself.
//
// COST. The search is ~19 evaluations at ~1 s each on a live world (app.cpp's
// 2026-09-07 measurement), so a harness that builds N worlds pays ~20 s x N
// more than it did. That is the price of measuring the subject.

#include "world/campaign_settle.hpp"        // BL-1085: THE tick and THE settle (promoted from here)
#include "world/corporation_generation.hpp" // assign_default_recipes
#include "world/finish_campaign_world.hpp"  // BL-1085: the band, the search params
#include "world/landscape_search.hpp"
#include "world/nation_generation.hpp"    // BL-1474: seed_major_opening_armies
#include "world/sea_combat.hpp"           // BL-1532: seed_major_opening_fleets
#include "world/stockpile_budget.hpp"     // BL-1042: the shipped path's charter budget
#include "world/state_industry.hpp"       // BL-1402: fold_to_ground, fold_report (the probe)
#include "world/world.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <tuple>
#include <vector>

/// BL-1032 — a charter budget handed to the search, for an instrument that
/// wants one. NULL IS THE SHIPPED PATH (BL-1042): app::start_new_game_prelude
/// builds the world's own stockpile budget (`build_stockpile_budget`, charged at
/// `stockpile_charter_spend`) and passes it to BOTH the search and the winner's
/// apply, and `apply_shipped_landscape` does exactly that when this is null.
/// The Industrialisation span runs by default (BL-1044), so that budget is the
/// world's own; on a world the span did not run on (the legacy arc) it is EMPTY,
/// and an empty budget is the pre-budget world byte for byte. A non-null budget
/// (even an empty one) is an instrument's own, and REPLACES the stockpile.
struct harness_charter_input
{
    const charter_budget* budget = nullptr;
    /// Read only with a non-null `budget`; the shipped path charges the
    /// stockpile at `stockpile_charter_spend(stockpile)`.
    charter_spend_params  spend{};
    /// BL-1043 — THE SHIPPED BUDGET AT THE INSTRUMENT'S PRICES. Read ONLY when
    /// `budget` is null, i.e. on the shipped path, where the budget is still the
    /// one `build_stockpile_budget` built from the world's own stockpile: this
    /// replaces `stockpile_charter_spend(stockpile)` and NOTHING ELSE, so a row
    /// that sets it is measuring the real budget at a price off the matrix, never
    /// a synthetic budget. Null is the shipped spend. With a non-zero
    /// `stockpile_price_divisor` its firm price is REPLACED by the one the
    /// budget derived (a divisor row); at 0 it is taken whole (a FIXED-price row,
    /// BL-1043 stage 1's).
    const charter_spend_params* stockpile_spend = nullptr;
    /// BL-1064 — THE DIVISOR the shipped path's budget derives its firm price by
    /// (`build_stockpile_budget`'s argument). 0 is the shipped constant,
    /// `k_stockpile_price_divisor`. Read ONLY when `budget` is null. A value < 0
    /// is passed through, and the builder rejects it (the budget is then empty:
    /// today's world, and the rejection is on `shipped_landscape::stockpile`).
    std::int64_t stockpile_price_divisor = 0;
    /// Receives the WINNER'S spend report (the search's own evaluations report
    /// nothing) — the instrument's budget's, or on the shipped path the
    /// stockpile's. Untouched when the budget in force is empty.
    charter_spend_report* report = nullptr;
    /// BL-1296 — leave the state-industry handover OUT of the mirror, so an
    /// instrument can read the world just before it (state_industry_harness's
    /// champion row runs `hand_over_state_industry` itself on that world).
    /// False is the shipped sequence.
    bool skip_state_handover = false;
    /// BL-1255: hold back the rail handover (no owners, no stations, so no rail
    /// route exists) -- the BEFORE reading of the haulage shift on one build.
    /// Held back too whenever the state handover is, which it follows.
    bool skip_rail_handover = false;
    /// BL-1402: hold back the fold to ground (corporations keep their buildings) --
    /// for an instrument that reads the world just before it. Held back too whenever
    /// the rail handover is, which it follows. False is the shipped sequence.
    bool skip_fold = false;
    /// BL-1402: when set, the mirror records what the SHIPPED fold saw - the
    /// corporations' holdings and money just before it, every treasury just
    /// after it, and its report - so fold_census checks the sequence that ships.
    struct fold_probe* probe = nullptr;
    /// BL-1473: the major opening kit the mirror lays (finish_campaign_world's, at the
    /// same points: after the ports, the flat treasury after the fold, no cut on a
    /// major). Null lays none. `apply_app_start_landscape` fills it from the PARSED
    /// config's active kit unless `no_opening_kit` holds it back.
    const opening_kit_config* opening_kit = nullptr;
    bool no_opening_kit = false;
};

/// BL-1402 -- what fold_census reads of the shipped fold (see harness_charter_input).
struct fold_probe
{
    bool ran = false;
    std::vector<entity_id> held_before;                     ///< every building a corporation held, sorted
    std::vector<std::pair<entity_id, float>> treasury_before; ///< (nation, treasury), ascending nation
    std::vector<std::tuple<entity_id, entity_id, float>> balances; ///< (corp, home, balance), ascending corp
    std::vector<std::pair<entity_id, float>> treasury_after;  ///< (nation, treasury) right after the fold
    fold_report report;
};

struct shipped_landscape
{
    landscape_search_result search;   ///< the walk; `winner` is what was applied
    /// BACKGROUND firms the applied candidate laid, ascending id. Specialists
    /// are in `specialists`: since BL-977 the candidate replaces that roster
    /// too, and an instrument asking "which are the companies" must not be
    /// handed the corporations as well.
    std::vector<entity_id>  firms;
    std::vector<entity_id>  specialists;  ///< the candidate's specialist roster, ascending id
    bool                    searched = true;  ///< false: the seed candidate was applied unsearched
    /// BL-1042: the shipped path's stockpile budget and the account of every
    /// point, as app.cpp builds it. Built only when the instrument passed no
    /// budget of its own (`stockpile_path`); default (empty) otherwise.
    stockpile_budget        stockpile;
    bool                    stockpile_path = false;
    /// BL-1064: the spend the stockpile was ACTUALLY charged at — its derived
    /// firm price, or the instrument's (`harness_charter_input`). What a row
    /// reports it charged is read from here, never restated. Default (empty)
    /// off the stockpile path.
    charter_spend_params    stockpile_spend{};
    /// BL-1268: the retrofit the mirror ran after the winner's apply.
    marketplace_retrofit_report retrofit;
    /// BL-1296: the state-industry handover the mirror ran after the recipes.
    state_handover_report   state;
    state_reserve_report    reserve; ///< BL-1382 economy follow-up
    rail_handover_report    rail; ///< BL-1255
    lp_seed_report          lp;   ///< BL-1309
    opening_state_cut_report cut; ///< BL-1452: the poor nations' opening state, sized to the chest
    opening_kit_report      kit;  ///< BL-1473: the major opening kit and its logistics cap
    opening_kit_report      minor_kit; ///< the minors' kit, when one is active
};

/// The search params app.cpp passes, keyed from the world seed exactly as it
/// keys them. `regenerate_specialists = true` since BL-977; the start's
/// corporation count is `world_gen_config::corporation_count` (app.cpp:1057
/// reads the PARSED config). The default is that field's own default rather
/// than a restated literal (BL-1030), so a caller with no parsed config gets
/// the same number the config struct does; `build_app_start_world` below
/// passes the parsed value.
inline landscape_search_params shipped_search_params(
    std::uint32_t world_seed,
    int corporation_count = world_gen_config{}.corporation_count)
{
    // BL-1085: the campaign's own params, not a restatement of them.
    return campaign_search_params(world_seed, corporation_count);
}

/// Lay the shipped start's economic substrate onto @p w — a fresh
/// make_hard_coded_world, with @p reg loaded — in app.cpp's order: load_economy's
/// recipe pass, the search, the winner applied, the second recipe pass. Returns
/// the walk and the firms it added, so an instrument can print what it measured.
///
/// @p corporation_count is the search's starting roster (app.cpp:1057,
/// `m_worldgen_cfg.corporation_count`). It defaults to `world_gen_config`'s own
/// default — 8, the value scripts/world_gen.lua also authors — so every caller
/// that omits it gets exactly what it got when this was a hard-coded 8 (BL-1030).
/// BL-1473 (cold review): THE SHIPPED CONFIG, parsed once from scripts/world_gen.lua
/// exactly as the app parses it, so every caller of `apply_shipped_landscape` lays the
/// app's opening kit by default -- not only the ones that go through
/// `apply_app_start_landscape`. A caller opts out with `no_opening_kit`. Read from the
/// working directory (every Lua harness runs from the repo root); a missing script
/// throws, as the app's own load does.
inline const world_gen_config& shipped_world_gen_config()
{
    static const world_gen_config cfg = [] {
        lua_state lua;
        lua.load("scripts/world_gen.lua");
        world_gen_config c{};
        c.load_from_lua(lua);
        return c;
    }();
    return cfg;
}

inline shipped_landscape apply_shipped_landscape(
    world& w, const recipe_registry& reg, std::uint32_t world_seed, bool search = true,
    int corporation_count = world_gen_config{}.corporation_count,
    const harness_charter_input& charter = {})
{
    shipped_landscape out;
    out.searched = search;
    // BL-1473: the kit the app lays (the shipped config's active one) unless the
    // caller named its own or opted out.
    const opening_kit_config* const kit =
        charter.opening_kit != nullptr ? charter.opening_kit
        : charter.no_opening_kit       ? nullptr
                                       : shipped_world_gen_config().opening_kit.active_config();
    const opening_kit_config* const minor_kit =
        kit != nullptr ? shipped_world_gen_config().opening_kit.minor_config() : nullptr;

    // load_economy's pass. Idempotent, so a caller that already ran it pays one
    // map walk and nothing else.
    assign_default_recipes(w, reg, "finish: before the search");

    // BL-1407: generation creates no corporation; the roster is its CHARTERS.
    std::vector<entity_id> before;
    before.reserve(w.gen_charters.size());
    for (const auto& kv : w.gen_charters)
        before.push_back(kv.first);
    std::sort(before.begin(), before.end());

    landscape_search_params sp = shipped_search_params(world_seed, corporation_count);
    // BL-1042 — THE BUDGET, as app::start_new_game_prelude builds it: the
    // world's own stockpile (`build_stockpile_budget`) at the stockpile spend,
    // unless an instrument handed in a budget of its own. ONE budget and ONE
    // spend reach BOTH the search and the winner's apply below, and the budget
    // lives in `out` so it outlives the search. With the span off (the legacy
    // arc) the stockpile is empty, the search is the pre-budget one, and the
    // apply's legacy branch runs first; a budget that opens no specialist falls
    // back the same way inside world/* (NR-910).
    const charter_budget* budget = charter.budget;
    charter_spend_params  spend  = charter.spend;
    if (budget == nullptr)
    {
        // BL-1064: the price is derived as the budget is built, by the shipped
        // divisor unless the instrument named another for this row.
        out.stockpile      = build_stockpile_budget(w, charter.stockpile_price_divisor != 0
                                                           ? charter.stockpile_price_divisor
                                                           : k_stockpile_price_divisor);
        out.stockpile_path = true;
        budget             = &out.stockpile.budget;
        // BL-1043: the shipped spend unless the instrument named its own prices
        // for this row. The BUDGET is the shipped builder's either way.
        spend              = charter.stockpile_spend != nullptr ? *charter.stockpile_spend
                                                                : stockpile_charter_spend(out.stockpile);
        if (charter.stockpile_spend != nullptr && charter.stockpile_price_divisor != 0)
            spend.firm_price_points = out.stockpile.firm_price_points;   // a divisor row
        if (charter.stockpile_spend != nullptr && charter.stockpile_price_divisor != 0)
            spend.centre_firm_price = out.stockpile.centre_firm_price;   // BL-1168: its reach prices
        out.stockpile_spend = spend;
    }
    sp.budget = budget;
    sp.spend  = spend;
    if (search)
    {
        out.search = search_landscape(w, reg, sp);
    }
    else
    {
        out.search.seed_candidate = sp.start;
        out.search.winner         = sp.start;
    }
    // app.cpp's winner apply, verbatim: the 7-argument overload with the same
    // budget, spend and a report. An EMPTY budget forwards to the legacy
    // 4-argument call inside world/* before anything else is read.
    apply_landscape_candidate(w, reg, out.search.winner, /*regenerate_specialists=*/true,
                              budget, spend, charter.report);
    // BL-1841: finish_campaign_world's major capital markets, verbatim, after the
    // majors are final and before the retrofit.
    print_major_capital_markets(ensure_major_capital_markets(w));
    // BL-1268: finish_campaign_world's retrofit, verbatim, at the same point.
    out.retrofit = retrofit_marketplaces(w, reg);
    print_marketplace_retrofit(out.retrofit);

    // app.cpp's second pass, and not belt-and-braces: without it every processor
    // a background firm authored keeps `no_recipe` for the whole campaign.
    assign_default_recipes(w, reg, "finish: after the winner");
    // BL-1407: the charters the applied candidate laid, read before the fold
    // closes them (the records do not outlive the finish).
    {
        std::vector<entity_id> after;
        after.reserve(w.gen_charters.size());
        for (const auto& kv : w.gen_charters)
            after.push_back(kv.first);
        std::sort(after.begin(), after.end());
        std::vector<entity_id> added;
        std::set_difference(after.begin(), after.end(), before.begin(), before.end(),
                            std::back_inserter(added));
        for (const entity_id cid : added)
            (w.gen_charters.at(cid).is_background ? out.firms : out.specialists).push_back(cid);
    }
    // BL-1296: finish_campaign_world's state-industry handover, verbatim, at the
    // same point (after the second recipe pass, before any tick).
    if (!charter.skip_state_handover)
    {
        out.state = hand_over_state_industry(w, reg);
        print_state_handover(out.state);
    }
    // BL-1255: finish_campaign_world's rail handover, verbatim, right after it.
    if (!charter.skip_rail_handover && !charter.skip_state_handover) // it follows the state handover
    {
        out.rail = hand_over_rail(w);
        print_rail_handover(out.rail);
    }
    // BL-1309: finish_campaign_world's Logistic Point seeding, verbatim, right
    // after the rail handover (held back with it).
    if (!charter.skip_rail_handover && !charter.skip_state_handover)
    {
        // finish_campaign_world's site roads, verbatim, BEFORE the seeding (Ben,
        // 2026-10-24: the network is the roads and the rail, so the seeding covers only
        // what a road reaches) -- every site joined to its nation's capital network.
        // finish_campaign_world's ports in history, verbatim, before the site roads.
        print_colonial_ports(place_colonial_ports(w));
        // BL-1473: finish_campaign_world's major opening kit, verbatim, after the ports.
        if (kit != nullptr)
        {
            out.kit = lay_major_opening_kits(w, reg, *kit);
            print_opening_kit(out.kit);
            if (minor_kit != nullptr) // after the majors, so theirs are laid on the ground they had
            {
                out.minor_kit = lay_major_opening_kits(w, reg, *minor_kit, /*minors=*/true);
                print_opening_kit(out.minor_kit);
            }
        }
        lay_site_roads_every_body(w);
        out.lp = seed_logistics_sources(w, &reg);
        out.lp.no_route_at_seeding = out.lp.no_route_ids; // BL-1636: finish_campaign_world's, verbatim
        std::vector<entity_id> lp_no_route_after_cap = out.lp.no_route_ids;
        // BL-1473: finish_campaign_world's logistics cap, verbatim, right after the seeding.
        if (kit != nullptr && kit->logistics_capped())
        {
            cap_major_logistics(w, reg, *kit, out.kit);
            print_opening_kit_logistics(out.kit);
            lp_no_route_after_cap = lp_no_route_consumers(w); // BL-1636: finish_campaign_world's, verbatim
        }
        // BL-1402: finish_campaign_world's fold to ground, verbatim, right after it.
        if (!charter.skip_fold)
        {
            if (fold_probe* fp = charter.probe)
            {
                // BL-1407: no corporation holds a building (`held_before` stays
                // empty: the fold folds nothing).
                std::sort(fp->held_before.begin(), fp->held_before.end());
                for (const auto& [nid, nc] : w.nations) fp->treasury_before.emplace_back(nid, nc.treasury);
                std::sort(fp->treasury_before.begin(), fp->treasury_before.end());
                for (const auto& [cid, cc] : w.gen_charters) fp->balances.emplace_back(cid, cc.home_nation, cc.balance); // BL-1407: the charters' capital
                std::sort(fp->balances.begin(), fp->balances.end());
            }
            const fold_report fr = fold_to_ground(w);
            print_fold(fr);
            if (fold_probe* fp = charter.probe)
            {
                fp->report = fr;
                fp->ran = true;
                for (const auto& [nid, nc] : w.nations) fp->treasury_after.emplace_back(nid, nc.treasury);
                std::sort(fp->treasury_after.begin(), fp->treasury_after.end());
            }
        }
        // BL-1473: finish_campaign_world's flat treasury, verbatim, right after the fold.
        // finish_campaign_world has no skip_fold path: it always folds, then flattens. So
        // the flat treasury follows the fold here and is held back with it.
        if (kit != nullptr && !charter.skip_fold)
        {
            for (auto& [nid, nc] : w.nations)
                if (nc.is_major)
                    nc.treasury = kit->treasury;
            w.handoff_chest = kit->handoff_treasury; // finish_campaign_world's, verbatim
            if (minor_kit != nullptr)
                apply_minor_kit_treasury(w, *minor_kit);
            release_kit_foundings(w, out.state); // finish_campaign_world's, verbatim
        }
        // BL-1439: finish_campaign_world's capital military bases, verbatim, right
        // after the fold and before the reserve.
        // BL-1474: finish_campaign_world's major opening army, verbatim, right before it.
        if (kit != nullptr && kit->has_army())
            print_major_armies(seed_major_opening_armies(w, kit->army_capital, kit->army_border,
                                                         kit->army_men, kit->land_recruits));
        if (minor_kit != nullptr && minor_kit->has_army())
            print_major_armies(seed_major_opening_armies(w, minor_kit->army_capital, minor_kit->army_border,
                                                         minor_kit->army_men, minor_kit->land_recruits,
                                                         /*minors=*/true));
        print_capital_bases(seed_capital_military_bases(w));
        // BL-1382 economy follow-up: finish_campaign_world's state reserve and
        // the seeding's reading at the gate, verbatim, right after it.
        out.reserve = reserve_state_first_tick(w, reg, out.state);
        print_state_reserve(out.reserve);
        if (minor_kit == nullptr || minor_kit->treasury_ceiling)
            out.cut = size_opening_state_to_chest(w, reg, /*skip_majors=*/kit != nullptr); // BL-1452 / BL-1473: finish_campaign_world's, verbatim
        print_opening_state_cut(out.cut);
        print_rail_prune(prune_rail_stubs(w)); // BL-1731: finish_campaign_world's, verbatim
        const std::vector<entity_id> lp_no_route_after_cut = lp_no_route_consumers(w); // BL-1636: verbatim
        // BL-1398's firm top-up retired with the fold (finish_campaign_world).
        if (charter.skip_fold)
            print_state_node_fund(fund_state_nodes_from_firms(w, reg));
        lp_seed_read_at_gate(w, reg, out.lp);
        lp_attribute_no_route(out.lp, lp_no_route_after_cap, lp_no_route_after_cut); // BL-1636: verbatim
        print_lp_seed_report(out.lp);
        // ... and its second site-road call, after the seeding (a port it landed).
        lay_site_roads_every_body(w);
        // BL-1532: finish_campaign_world's major opening fleet, verbatim, right after it.
        if (kit != nullptr && kit->has_fleet())
            print_opening_fleets(seed_major_opening_fleets(w, kit->fleet, kit->fleet_per_port, kit->sea_recruits));
        // BL-1551: finish_campaign_world's arms reserve, verbatim, right after it.
        seed_arms_reserve(w, reg);
    }

    return out;
}

/// One manifest line per world, so a reading names the landscape it was taken on.
inline void print_shipped_landscape(const shipped_landscape& s)
{
    const landscape_search_result& r = s.search;
    if (!s.searched)
    {
        std::printf("landscape: SEED CANDIDATE, unsearched (corps=%d placement=%08X "
                    "road_tier=%u); %zu background firms\n",
                    r.winner.corporation_count, r.winner.placement_seed,
                    static_cast<unsigned>(r.winner.road_tier), s.firms.size());
        return;
    }
    std::printf("landscape: search WINNER corps=%d placement=%08X road_tier=%u "
                "(seed candidate placement=%08X); composite %.6f -> %.6f; "
                "%d evaluations, %d accepted; %zu background firms\n",
                r.winner.corporation_count, r.winner.placement_seed,
                static_cast<unsigned>(r.winner.road_tier),
                r.seed_candidate.placement_seed,
                r.seed_score.composite, r.winner_score.composite,
                r.evaluations, r.accepted, s.firms.size());
}

// ---------------------------------------------------------------------------
// The campaign start, in app order (BL-1030)
// ---------------------------------------------------------------------------
// `apply_shipped_landscape` mirrors ONE phase of the start. An instrument whose
// subject is the world the player is handed needs the whole sequence, and the
// pieces around the search were each dropped somewhere: player_seed_sweep built
// with no scripts/world_gen.lua config (C++ fallback prices), no scripts/works.lua
// registry (the Era -1 sim ran with works disabled), no `set_era` (the registry
// stayed on the `any` band, so every era's recipes were live), and settled with
// ticks numbered from 1, no firm exits, and a non-zero day tick where the app
// passes 0. Each is a different world wearing the same seed, and nothing failed.
//
// TWO HELPERS, one per app phase, so an instrument can read the world at the
// seam between them (the landscape applied; the validation run closed):
//
//   * `build_app_start_world` — app::begin_new_game (the config and works,
//     then generation) and app::start_new_game_prelude (setup_world's world
//     mutations, load_economy, the search and its winner, the second recipe
//     pass). Everything up to the moment the validation run is armed.
//   * `run_app_validation_settle` — app::poll_worldgen's validation run: the
//     `validation_ticks` calls to app::step_economy, with the tick state the app
//     actually has at that point rather than the state a harness would assume.
//
// Both MIRROR app.cpp and cite it line by line; neither re-implements a system.
// If a cited line moves or changes, this is the other half of that edit. The
// presentation calls step_economy makes after its phase 5 lap (agency comms,
// battle dispatches, persona counsel, history recorders, strategy readout) take
// `const world&` and are not mirrored — they cannot move a byte of the world,
// and they live in src/core or src/ui, outside this build. The standings cache
// (app.cpp:1308) sits INSIDE phase 5 and IS mirrored (BL-1033): it is in
// src/world, reads a const world and the tick's flows, and writes only its
// return value, so a timed phase 5 lines up with the app's lap.
//
// Written for player_seed_sweep; it exists so every instrument measuring the
// shipped start can stop restating the sequence. Other harnesses are NOT
// migrated by the item that added it, and their numbers are unchanged.

#include "world/budget_system.hpp"     // apply_budget
#include "world/corp_ai.hpp"           // corp_strategic_eval_due (live-window due COUNT)
#include "world/corp_command.hpp"      // run_firm_exits
#include "world/orbital_system.hpp"    // advance_orbits (live window)
#include "world/economy_system.hpp"    // run_economy_step, economy_report
#include "world/history_log.hpp"       // seed_genesis_history
#include "world/market_clearing.hpp"   // clear_markets
#include "world/nation_step.hpp"       // run_nation_step
#include "world/recipe_registry.hpp"   // recipe_registry, era_band
#include "world/standing.hpp"          // compute_corp_standings (phase 5, as app.cpp:1308)
#include "world/supply_system.hpp"     // dispatch/advance/credit convoys
#include "world/survey_system.hpp"     // init_survey_states
#include "world/works_roster.hpp"      // works_registry

#include <chrono>                      // app_tick_timing (diagnostic wall time only)

/// `app::validation_ticks` (app.hpp:746), restated because app.hpp brings SDL.
/// If the app's number moves, this one moves with it.
inline constexpr int k_app_validation_ticks = k_campaign_settle_ticks; // world/campaign_settle.hpp

/// BL-1101 — app::load_economy's band line, for every harness that mirrors the
/// app: the registry is banded from the WORLD's own verdict
/// (`world::campaign_band`, derived at the Industrialisation fold from the
/// history's industry state), AFTER the world exists and before anything
/// browses recipes. Never from an epoch, never from a probe descriptor, so a
/// harness cannot band differently from the app. The band is also returned,
/// for the banner or manifest that names it — a world that never ran the fold
/// (a `no_prehistory()` fixture) is `any` and masks nothing, which the caller
/// should say rather than imply.
inline era_band band_registry_from_world(recipe_registry& reg, const world& w)
{
    reg.set_era(campaign_band_from_world(w)); // the app's one band body (finish_campaign_world)
    return w.campaign_band;
}

/// Everything the app holds for one campaign start that the world was built
/// from. Owned by the caller, so two starts (a reproduction check) never share
/// a registry or a config.
struct app_start_world
{
    world_params      params{};   ///< app::m_active_world_params
    world_gen_config  cfg{};      ///< app::m_worldgen_cfg
    works_registry    works;      ///< app::m_works
    recipe_registry   reg;        ///< app::m_registry
    generation_report report{};   ///< app::m_generation_report
    world             w;          ///< app::m_world
    /// The search. `land.search.winner_score` is app::m_landscape_winner_score
    /// (app.cpp:1074), the score the seat reads.
    shipped_landscape land;
};

/// BL-1084 — app::begin_new_game's two generation inputs, and nothing else: the
/// world-gen config PARSED from scripts/world_gen.lua and the works table, exactly
/// as `build_app_base_world` hands them to generation (it calls this). For an
/// instrument that drives generation's stage functions itself
/// (world/generation_cursor.hpp) rather than through make_hard_coded_world, so it
/// still builds the app's world.
inline void load_app_generation_inputs(lua_state& lua, world_gen_config& cfg,
                                       works_registry& works)
{
    // app.cpp:504-506 — the world-gen config is PARSED and passed, not merely loaded.
    lua.load("scripts/world_gen.lua");
    cfg = world_gen_config{};
    cfg.load_from_lua(lua);
    // app.cpp:546 -> app::ensure_works_loaded (app.cpp:1140-1148), loaded once.
    if (works.size() == 0)
    {
        lua.load("scripts/works.lua");
        works.load_from_lua(lua);
    }
}

/// The first half of `build_app_start_world`: everything up to the landscape
/// search — app::begin_new_game and app::start_new_game_prelude as far as
/// load_economy's recipe pass (app.cpp:1193). Split out (BL-1033) so an
/// instrument can time the landscape phase on its own; `build_app_start_world`
/// is exactly this followed by `apply_app_start_landscape` ON THE SAME OBJECT,
/// so the two paths are one sequence and the BL-1031 digest pins check both.
///
/// COPYING THE RESULT WAS UNSAFE UNTIL BL-1034. MEASURED 2026-09-17 on seed 28:
/// a copied base matched the pins at D_search and D_land and DIFFERED at
/// D_settle and D_seat — a COPIED `world` settled to D_settle 18F78EB9B2B20F29
/// against the pin's 265C48A23E313B1A whether it was copied before the landscape
/// or after it, while the original settled with a COPIED `recipe_registry`
/// matched. The cause was the copy's iteration order (MSVC reverses every shared
/// bucket of an unordered_map it copies) meeting an order-dependent float sum in
/// the tick; world's stores now copy in order (faithful_unordered_map.hpp), and
/// tools/verify/world_copy_determinism.cpp is the check that a copy settles as
/// its original. A SAVE ROUND TRIP is not a copy and still reorders them.
inline void build_app_base_world(lua_state& lua, const world_params& params,
                                 app_start_world& out)
{
    out.params = params;

    // --- app::begin_new_game (app.cpp:502-557) -----------------------------
    load_app_generation_inputs(lua, out.cfg, out.works);
    // app.cpp:553-554 — the worker: report, config and works all passed. The
    // progress sink is atomics the loading screen reads, never an input.
    out.report = generation_report{};
    out.w = make_hard_coded_world(params, &out.report, out.cfg, /*progress=*/nullptr,
                                  &out.works);

    // --- app::start_new_game_prelude (app.cpp:980-1108) --------------------
    // app.cpp:1014 -> app::setup_world (app.cpp:1364-1519). Its world is already
    // built (the app.cpp:1390 branch is not taken on this path); of the rest,
    // only two calls write the world — the others frame the camera and the chat.
    seed_genesis_history(out.w, out.report);   // app.cpp:1405
    init_survey_states(out.w);                 // app.cpp:1517

    // app.cpp:1016 -> app::load_economy (app.cpp:1150-1237).
    lua.load("scripts/recipes.lua");           // app.cpp:1153
    lua.load("scripts/economy.lua");           // app.cpp:1154
    out.reg.load_from_lua(lua);                // app.cpp:1155
    // BL-1085 + BL-1101: the ONE band function the round-6 worker, load_economy,
    // load_game_from and this mirror share (`campaign_band_from_world`).
    band_registry_from_world(out.reg, out.w);
    // app.cpp:1176 ensure_works_loaded: already loaded above. app.cpp:1180-1181
    // (tech_tree.lua) and 1220-1228 (persona bench) write no world state, and
    // app.cpp:1209-1221 only reads it.
    assign_default_recipes(out.w, out.reg, "load_economy"); // app.cpp:1193
}

/// The second half of `build_app_start_world`: the landscape phase, on the world
/// `build_app_base_world` left in the same @p out (the app's own sequence; see above
/// for what copying it cost before BL-1034).
inline void apply_app_start_landscape(app_start_world& out,
                                      const harness_charter_input& charter = {})
{
    // app.cpp:1052-1081 — the search, the winner applied — and app.cpp:1092, the
    // second recipe pass: apply_shipped_landscape is that block, given the
    // PARSED config's roster count (app.cpp:1057).
    // BL-1042: with no budget handed in, the mirror builds the world's own
    // stockpile budget and passes it to the search and the apply, as the app
    // does; an instrument's budget replaces it.
    // BL-1473: the app lays the parsed config's active opening kit (finish_campaign_world).
    harness_charter_input in = charter;
    if (in.opening_kit == nullptr && !in.no_opening_kit)
        in.opening_kit = out.cfg.opening_kit.active_config();
    out.land = apply_shipped_landscape(out.w, out.reg, out.params.seed, /*search=*/true,
                                       out.cfg.corporation_count, in);
}

/// Build @p out as the app builds a campaign start from @p params, stopping
/// where the app arms the validation run (app.cpp:653-655). @p lua plays
/// app::m_lua: one long-lived state the scripts are (re)loaded into.
inline void build_app_start_world(lua_state& lua, const world_params& params,
                                  app_start_world& out,
                                  const harness_charter_input& charter = {})
{
    build_app_base_world(lua, params, out);
    apply_app_start_landscape(out, charter);
}

/// Wall-clock cost of a run of economy ticks — BL-1033. A DIAGNOSTIC read from
/// the steady clock around calls that are made anyway: nothing in the world
/// reads it, so a timed run and an untimed one step the same bytes.
///
/// The phases follow app::step_economy's own laps 0-5 (app.cpp:1239-1315), so a
/// reading here lines up with the app's `[validation phases]` print. Phase 5 is
/// the app's "standings + convoy credit + exits" lap (app.cpp:1315):
/// compute_corp_standings, credit_arrived_convoys and run_firm_exits.
///
/// A LOWER BOUND, NOT THE APP'S TICK. The app's laps 6-8 (app.cpp:1317-1354) —
/// agency comms, battle dispatches, persona counsel, the history recorders and
/// the strategy readout — are NOT run and NOT timed here: they live in src/core
/// and src/ui, outside this build. So a tick's figure is a lower bound on the
/// app's step_economy, and the gap WIDENS WITH DENSITY: the comms and the
/// recorders walk corporations, buildings and markets, which a denser web grows.
inline constexpr int k_app_tick_phase_count = k_campaign_settle_lap_count;
inline constexpr const char* const* k_app_tick_phase_names = k_campaign_settle_lap_names;

struct app_tick_timing
{
    /// Per tick, the economy step's laps 0-5 only, milliseconds — a LOWER BOUND
    /// on the app's step_economy (see above).
    std::vector<double> tick_ms;
    /// Each phase summed over every tick, milliseconds.
    double phase_ms[k_app_tick_phase_count] = {};
    /// LIVE WINDOW ONLY: the frame loop's world writes between boundaries
    /// (orbits, surveys), summed. Not part of any tick's figure.
    double between_ms = 0.0;
    /// LIVE WINDOW ONLY, per tick: how many corporations `corp_strategic_eval_due`
    /// names at the day tick app::step_economy hands post_persona_counsel
    /// (app.cpp:1323,1338). A COUNT, NOT A COST DRIVER: post_persona_counsel
    /// evaluates at most the one open-channel corporation per tick (BL-398,
    /// session_history.cpp:206-220), so the blackboard export and the pack
    /// evaluation — counsel's expensive half — are bounded whatever the density.
    /// The id sort and one channel per due corp still walk the corporation set,
    /// so a small O(N log N) residue does follow density. Counsel is not
    /// mirrored and not timed here, residue included.
    std::vector<int> strategic_evals_due;
};

namespace harness_timing_detail {
using clk = std::chrono::steady_clock;
inline double ms_between(clk::time_point a, clk::time_point b)
{
    return std::chrono::duration<double, std::milli>(b - a).count();
}
} // namespace harness_timing_detail

/// Run the validation run on @p w exactly as app::poll_worldgen does
/// (app.cpp:575-606): `ticks` calls to app::step_economy (app.cpp:1239-1355),
/// under the tick state the app has at that moment. Does NOT seat — the app
/// seats after the run closes (app.cpp:603), and the caller does the same with
/// `seat_player_corporation`.
///
/// THE TICK STATE, and why each value is what it is:
///   * econ tick 0..ticks-1. app.cpp:655 sets m_econ_steps = 0 when the run is
///     armed, and step_economy stamps `current_econ_tick = m_econ_steps++`
///     (app.cpp:1258) — so the first validation tick is 0, not 1.
///   * day tick 0, for every tick. The sim loop is rebuilt at app.cpp:1010 and
///     only `sim_loop::tick()` advances its day counter; the frame loop skips
///     that call on every screen but `in_game` (app.cpp:320-324), and the
///     validation run happens on the `building` screen. So
///     `m_sim_loop.day_tick()` (app.cpp:1309) is 0 throughout.
///   * `world::current_day_tick` is NOT written. The app mirrors it only inside
///     the in_game frame loop (app.cpp:401); through the validation run it keeps
///     the value generation left, and this helper leaves it alone likewise.
///
///   * phase 5 runs compute_corp_standings (app.cpp:1308) and discards the
///     result, as the app's UI cache is nothing a world reads. Its signature is
///     `const world&` plus the tick's flows by const reference, so it writes
///     nothing any digest reads; it is here so the timed phase is the app's lap.
///
/// @p timing, when non-null, receives each tick's wall time and the per-phase
/// sums (BL-1033). The clock reads sit between calls the loop makes anyway.
/// NOT TIMED, AND NOT RUN: step_economy's laps 6-8 (app.cpp:1317-1354). Through
/// the validation run the app suppresses battle dispatches and persona counsel
/// itself (app.cpp:1329,1337), but it still runs the agency comms, the history
/// recorders and the strategy readout, so a val ms per tick here is a LOWER
/// BOUND on the app's validation tick that widens with density.
/// ONE validation tick, econ step @p econ_step — the body `run_app_validation_settle`
/// loops, split out (BL-1034) so an instrument can step two worlds in lockstep and
/// read each between laps. Everything above about the tick state holds here.
///
/// @p after_lap, when set, is called after each lap with its index into
/// `k_app_tick_phase_names`. It is a READ hook (world_copy_determinism digests the
/// world there) and must not write the world. A hooked tick's @p timing would
/// count the hook inside the next lap, so an instrument times OR hooks, not both.
///
/// BL-1085: NO LONGER A RESTATEMENT. The tick body is `run_settle_tick`
/// (world/campaign_settle.hpp), the one function the app's `step_economy`,
/// the round-6 worker's settle and every harness call; this is that call
/// with the settle's tick state (day tick 0, spectating) and the timing and
/// hook plumbing an instrument wants.
inline void run_app_validation_tick(world& w, const recipe_registry& reg, int econ_step,
                                    app_tick_timing* timing = nullptr,
                                    void (*after_lap)(const world&, int lap, void* ctx) = nullptr,
                                    void* after_lap_ctx = nullptr)
{
    using harness_timing_detail::ms_between;
    std::array<std::chrono::steady_clock::time_point, k_campaign_settle_lap_count + 1> clock{};
    settle_tick_hooks hooks;
    hooks.after_lap = after_lap;
    hooks.ctx       = after_lap_ctx;
    hooks.lap_clock = &clock;
    (void)run_settle_tick(w, reg, econ_step, /*day_tick=*/0, /*spectating=*/true, &hooks);
    // The app's laps 6-8 (agency comms, the history recorders, the strategy
    // readout) are presentation over a const world, NOT run here -- so tick_ms
    // is a lower bound on the app's live tick. (The settle itself never runs
    // them anywhere: it is the same call inside the generation worker.)
    if (timing != nullptr)
    {
        timing->tick_ms.push_back(ms_between(clock[0], clock[k_campaign_settle_lap_count]));
        for (int i = 0; i < k_campaign_settle_lap_count; ++i)
            timing->phase_ms[i] += ms_between(clock[static_cast<std::size_t>(i)],
                                              clock[static_cast<std::size_t>(i + 1)]);
    }
}

/// The validation run itself (documented above): econ steps 0..ticks-1, each one
/// `run_app_validation_tick`.
inline void run_app_validation_settle(world& w, const recipe_registry& reg,
                                      int ticks = k_app_validation_ticks,
                                      app_tick_timing* timing = nullptr)
{
    for (int econ_step = 0; econ_step < ticks; ++econ_step)  // app.cpp:655, 579-583
        run_app_validation_tick(w, reg, econ_step, timing);
    clear_research_at_handover(w); // run_settle's handover (BL-1273): play opens with no research state
}

/// A LIVE WINDOW after the seat — BL-1033. @p ticks economy ticks as the app
/// runs them once play has begun (app::run's in_game frame loop, app.cpp:380-423,
/// into app::step_economy, app.cpp:1239-1320), on a world that has been settled
/// by `run_app_validation_settle` and SEATED by `seat_player_corporation`.
///
/// THE TICK STATE, and what differs from the validation run:
///   * NOT SPECTATING. app.cpp:1282 passes `m_ui.spectating || m_validation_run`;
///     app.cpp:590 cleared m_validation_run before the seat, and a played
///     session's `ui_state::spectating` is false (ui_state.hpp:877). So the
///     seated corp is excluded from the scorer, as a human's is.
///   * econ tick continues from the validation run: m_econ_steps was reset to 0
///     when the run was armed (app.cpp:655) and the run stepped it
///     `validation_ticks` times, so live tick k (1-based) stamps
///     `validation_ticks + k - 1` (app.cpp:1258). @p first_econ_step is that
///     first value.
///   * day tick 90k. finish_new_game rebuilds the sim loop at day 0
///     (app.cpp:1131); econ tick k fires as the day counter reaches
///     k x `econ_tick_days` (sim_loop.cpp on_sim_step), the frame mirrors that
///     day onto the world first (app.cpp:401), and credit_arrived_convoys reads
///     it (app.cpp:1309).
///   * BETWEEN BOUNDARIES the frame loop writes the world once: advance_orbits
///     (app.cpp:385; the survey probe's clock retired with it, BL-1639). The app
///     spreads it over the month's frames; here it takes the month's days in one
///     call before the step. The orbit angle is a float sum and may differ in its last bits from any
///     given frame split — which the app's own frame rate already varies.
///   * PHASE 5 IS THE APP'S LAP 5 (app.cpp:1315): compute_corp_standings
///     (app.cpp:1308, a const world and the tick's flows in, the UI cache out —
///     discarded here, as no world reads it), credit_arrived_convoys and
///     run_firm_exits.
///   * NOT MIRRORED AND NOT TIMED: the agent seam's drain (app.cpp:417-419; no
///     agent attached) and step_economy's laps 6-8 (app.cpp:1317-1354) — agency
///     comms, battle dispatches, persona counsel, the history recorders and the
///     strategy readout. They read a const world and live in src/core and src/ui,
///     outside this harness's build. So a live ms per tick here is a LOWER BOUND
///     on the app's step_economy, and the gap widens with density (the comms and
///     recorders walk corporations, buildings and markets).
///   * PERSONA COUNSEL'S EXPENSIVE HALF IS BOUNDED, ITS WALK IS NOT.
///     post_persona_counsel evaluates at most the one open-channel corporation
///     per tick (BL-398, session_history.cpp:206-220), so the blackboard export
///     and the pack evaluation do not scale with corporation count; the id sort
///     and one channel per due corp still walk the set, a small O(N log N)
///     residue that does follow density. @p timing's `strategic_evals_due` is a
///     COUNT of corporations due at the day tick, for reference only, and none
///     of counsel is timed here.
inline void run_app_live_window(world& w, const recipe_registry& reg, int first_econ_step,
                                int ticks, app_tick_timing* timing = nullptr)
{
    using harness_timing_detail::clk;
    using harness_timing_detail::ms_between;
    constexpr int k_econ_tick_days = ::k_econ_tick_days; // BL-1642: 30, a month;   // sim_loop::econ_tick_days (sim_loop.hpp:28)
    for (int k = 1; k <= ticks; ++k)
    {
        const int day = k * k_econ_tick_days;
        const clk::time_point b0 = clk::now();
        advance_orbits(w, static_cast<double>(k_econ_tick_days));        // app.cpp:385
        w.current_day_tick = day;                                         // app.cpp:401
        // app.cpp's in_game frame loop -> app::step_economy's world half, which
        // IS `run_settle_tick` (BL-1085): the live tick state is the day tick and
        // spectating = false (the seated corp is excluded from the scorer).
        std::array<std::chrono::steady_clock::time_point, k_campaign_settle_lap_count + 1> lc{};
        settle_tick_hooks hooks;
        hooks.lap_clock = &lc;
        (void)run_settle_tick(w, reg, first_econ_step + (k - 1), day, /*spectating=*/false,
                              &hooks);
        // The app's laps 6-8: NOT mirrored, NOT timed (see above).

        if (timing != nullptr)
        {
            timing->between_ms += ms_between(b0, lc[0]);
            timing->tick_ms.push_back(ms_between(lc[0], lc[k_campaign_settle_lap_count]));
            for (int i = 0; i < k_campaign_settle_lap_count; ++i)
                timing->phase_ms[i] += ms_between(lc[static_cast<std::size_t>(i)],
                                                  lc[static_cast<std::size_t>(i + 1)]);
            // app.cpp:1323,1338 — counsel is handed the DAY tick. A COUNT, not a
            // cost: BL-398 bounds the export and the evaluation to the one
            // open-channel corp; only the sort and the channels walk the set.
            int due = 0;
            for (const auto& kv : w.nations) // BL-1407: the actors are the nations
                if (corp_strategic_eval_due(w, kv.first, day))
                    ++due;
            timing->strategic_evals_due.push_back(due);
        }
    }
}

// ---------------------------------------------------------------------------
// SYNTHETIC TEST INPUT — a charter budget for the BL-1032 seam (tools/verify only)
// ---------------------------------------------------------------------------
// NOT A BUDGET SOURCE, AND NOTHING SHIPPED MAY READ IT. The budget has one source
// by design — a centre's unspent industry-point stockpile at 1960 (INDUSTRIALISATION.md
// § 1), built by `build_stockpile_budget` (BL-1042) — and "no stand-in derived
// from urban population fills it" (Ben, 2026-09-17). This builder exists only so the seam can be shown to DO something
// (BL-1032 R4): its weights are SEEDED DRAWS, never population, so a reading taken
// on it proves the plumbing and cannot be mistaken for a density result.
//
// 1x is the number of corporations the LEGACY landscape charters on the same seed
// (specialists + background firms), which the caller measures on a legacy build in
// the same process and passes in. Prices: firm 1 point, specialist 4 firm charters
// (so 4 points) — the digest modes' spend. player_seed_sweep --charter-cost sets
// the specialist's firm charters per row from its --specialist-prices ladder and
// prints the price it ran on every row.

#include "world/planetology.hpp"  // checkpoint_rng

#include <cmath>
#include <limits>
#include <map>

/// Salt for the synthetic weights. Harness-only, and collides with no generation salt.
inline constexpr std::uint32_t k_synthetic_charter_salt = 0x5C0FFA7Bu;

/// BL-1039: the budget path's caps have no shipped default any more (they were
/// restated from Pass 6 inside corporation_generation.cpp until then). These are
/// the values every BL-1032/BL-1033 reading was taken at — Pass 6's own numbers,
/// the per-good cap 8 and the 200-per-body guard — so the legacy synthetic rows
/// reproduce. Harness input, like every number in this section.
inline constexpr std::int32_t k_synthetic_per_resource_firm_cap = 8;
inline constexpr std::int32_t k_synthetic_max_firms_per_body    = 200;

/// The synthetic spend: firm 1 point, specialist 4 firm charters, window 4,
/// province cap on, the per-good cap FIXED at 8 under the 200-per-body guard
/// (BL-1033's "cap kept"), no density ceiling. A specialist's capital is always
/// today's draw (Ben, 2026-09-18); the spend carries no capital parameter.
inline charter_spend_params synthetic_charter_spend()
{
    charter_spend_params s;
    s.firm_price_points        = 1;
    s.specialist_firm_charters = 4;
    s.window_radius            = 4;
    s.province_cap             = true;
    s.resource_cap_rule        = charter_cap_rule::fixed;
    s.per_resource_firm_cap    = k_synthetic_per_resource_firm_cap;
    s.max_firms_per_body       = k_synthetic_max_firms_per_body;
    s.density_ceiling          = 0;
    return s;
}

/// SYNTHETIC TEST INPUT. round(@p scale x @p legacy_corporations) points spread
/// over @p w's NON-RAZED population centres by seeded integer weights,
/// apportioned by LARGEST REMAINDER — integer throughout, ties to the lower
/// centre id — so the total is exact.
///
/// THE WEIGHTS ARE A SEEDED RANK LAW, and still pure draws: every centre gets a
/// keyed 64-bit draw, the draws order the centres (ties to the lower id), and the
/// centre at rank r weighs 1e9 / r. MEASURED 2026-09-17 on seed 0: 1x is 87
/// points against a centre count far larger, so a per-centre uniform weight left
/// 87 centres at one point each, and a per-centre 1/k tail left the richest at
/// two — no centre reached the specialist price (4), and the seam's specialist
/// half went unexercised. A rank law gives the richest centre about 1x / ln(N)
/// whatever N is. It is NOT a claim about where capital sits: the order is a
/// shuffle, and no centre's size, scale or population is read.
inline charter_budget synthetic_charter_budget(const world& w, std::uint32_t world_seed,
                                               std::int64_t legacy_corporations, double scale)
{
    std::vector<entity_id> centres;
    for (const auto& [cid, pc] : w.population_centres)
        if (!pc.razed)
            centres.push_back(cid);
    std::sort(centres.begin(), centres.end());
    if (centres.empty())
        return charter_budget{};

    const std::int64_t total = std::llround(static_cast<double>(legacy_corporations) * scale);
    if (total <= 0)
        return charter_budget{};

    // The seeded shuffle: a keyed draw per centre, one splitmix64 step past its key.
    std::vector<std::pair<std::uint64_t, entity_id>> keyed(centres.size());
    for (std::size_t i = 0; i < centres.size(); ++i)
    {
        checkpoint_rng key(world_seed ^ k_synthetic_charter_salt, centres[i]);
        key.unit();
        keyed[i] = { key.s, centres[i] };
    }
    std::sort(keyed.begin(), keyed.end());
    centres.clear();
    for (const auto& kv : keyed)
        centres.push_back(kv.second);   // now in rank order, rank 1 first

    std::vector<std::int64_t> weight(centres.size());
    std::int64_t weight_sum = 0;
    for (std::size_t i = 0; i < centres.size(); ++i)
    {
        weight[i] = 1000000000LL / static_cast<std::int64_t>(i + 1);
        weight_sum += weight[i];
    }

    std::vector<std::int64_t> share(centres.size());
    std::vector<std::int64_t> rem(centres.size());
    std::int64_t assigned = 0;
    for (std::size_t i = 0; i < centres.size(); ++i)
    {
        share[i] = total * weight[i] / weight_sum;
        rem[i]   = total * weight[i] % weight_sum;
        assigned += share[i];
    }
    std::vector<std::size_t> by_rem(centres.size());
    for (std::size_t i = 0; i < by_rem.size(); ++i)
        by_rem[i] = i;
    std::sort(by_rem.begin(), by_rem.end(), [&](std::size_t a, std::size_t b) {
        if (rem[a] != rem[b]) return rem[a] > rem[b];
        return centres[a] < centres[b];
    });
    for (std::int64_t k = 0; k < total - assigned; ++k)
        ++share[by_rem[static_cast<std::size_t>(k)]];

    std::map<entity_id, std::int32_t> points;
    for (std::size_t i = 0; i < centres.size(); ++i)
        points[centres[i]] = static_cast<std::int32_t>(share[i]);
    return charter_budget(points);   // a zero share is dropped here, as any budget's is
}

/// SYNTHETIC TEST INPUT, BL-1033's forced province-cap case under
/// `--forced-pick richest`: @p b's WHOLE total on its richest centre (most
/// points; ties to the lower centre id) and nowhere else. MEASURED 2026-09-17 on
/// seed 28, it does NOT make the province cap bind: the provinces around that
/// centre are smaller than the firms' footprint, so the window's tiles run out
/// first (window_exhausted 80 at radius 1, 62 at radius 4). The default pick
/// (player_seed_sweep.cpp `pick_sparse_province_centre`) reads the ground
/// instead. Not a density reading, for the same reason the source is not.
inline charter_budget concentrated_charter_budget(const charter_budget& b)
{
    entity_id    richest = null_entity;
    std::int32_t most    = 0;
    for (const auto& [centre, pts] : b.points())   // ascending id: a tie keeps the lower
        if (pts > most)
        {
            most    = pts;
            richest = centre;
        }
    if (richest == null_entity)
        return charter_budget{};
    const std::int64_t total = b.total();
    std::map<entity_id, std::int32_t> points;
    points[richest] = static_cast<std::int32_t>(
        std::min<std::int64_t>(total, std::numeric_limits<std::int32_t>::max()));
    return charter_budget(points);
}
