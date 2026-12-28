// Headless harness: construction is measured in DAYS (Ben, 2026-10-24;
// docs/economy/PRODUCTION.md § Construction is measured in days).
//
//   R1  a site's completion day = its first tick + its duration, under full supply
//   R2  a mid-quarter completion's first-quarter output is the prorated share
//   R3  a paused quarter adds no days
//   R4  the headless catch-up (quarters only) and a day-by-day run complete on the
//       same day, and the two worlds hash identically tick for tick
//   R5  the last quarter draws only the days it needs
//   R6  credits up front, materials in arrears (Ben, 2026-10-25, ruling NR-1073): the
//       whole flat cost at placement, one quarter of materials per tick at most, no
//       tick paying credits, and a quarters-only world matching day-by-day
//   R7  a shortfall is carried, drawn first, and claimed ahead of the quarter ahead
//   R8  no over-promise: two sites placed on one shelf in one tick, and two at a tick
//   R9  a site cancelled before completion refunds its credits in full, not materials
//   R10 A DRAW IS A PURCHASE (Ben, 2026-10-26: costs depend on market prices): the
//       materials a tick draws are bought at the shelf's posted price, billed at the
//       clear with a purchase row and recorded on the site, and are the market's demand
//   R11 ONE SITE PER TILE (Ben, 2026-10-26): the door refuses a second site on a tile
//       with one under construction; and the quote is the flat credit the site pays
//       plus its materials at the market's price
//   R12 THE BUILD QUEUE (Ben, 2026-11-25)
//   R13 PROMOTION IS A BUILD (Ben, 2026-11-25; POPULATION.md § Promotion is a build): the
//       headcount gate, the tier's days, one promotion a tile, the centre rising only when
//       the works complete, the works coming down, and an Outpost founded with people
//       moved from the province's centre
//   R14 A NEW SITE NEVER WAITS FOR THE MONTH (Ben, 2026-12-22): a shelf all claimed, or down
//       to a sliver, is empty to it and imports, so it builds from the placement day
//
// BL-1642 (the tick is a month): a "quarter" below is one econ tick, Q = 30 days.
// The fixture type is authored at 6 ticks (180 days), so its day figures are the
// quarter tick's, and its steel is 3 a full tick.
//
// Hand-builds a minimal world (no Lua / SDL / ImGui), the construction_gate_harness
// shape: one nation, one market, one extraction site.

#include "world/components.hpp"
#include "world/construction.hpp"
#include "world/economy_system.hpp"
#include "world/market_clearing.hpp" // clear_markets: R10 bills the tick
#include "world/placement_rules.hpp" // k_richness_per_site: R11
#include "world/population_generation.hpp" // k_population_for_scale: R13
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;
void check(bool ok, const char* label, double got = 0.0, double want = 0.0)
{
    std::printf("  [%s] %s  (got %.4f want %.4f)\n", ok ? "PASS" : "FAIL", label, got, want);
    if (!ok) ++g_failures;
}
std::size_t ri(resource_type r) { return static_cast<std::size_t>(r); }

constexpr int Q = k_construction_quarter_days;

struct scene { world w; entity_id site = null_entity; entity_id market = null_entity; entity_id nation = null_entity; };

// One nation on one tile with an iron deposit, a market there, and an extraction site
// under construction that needs @p days of work (steel 18 over 6 authored ticks).
scene make_scene(float steel_on_shelf, int days)
{
    scene s;
    world& w = s.w;
    const entity_id body = w.create_entity();
    {
        body_component bc{};
        bc.name = "Anvil"; bc.type = body_type::planet; bc.orbital_radius_au = 1.0f;
        bc.grid_width = 4; bc.grid_height = 2; // a real raster: the point routes walk it
        w.bodies[body] = bc;
    }
    entity_id tile = null_entity;
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 4; ++c)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body = body; tc.grid_x = c; tc.grid_y = r;
            tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass; tc.cover_density = 150;
            tc.landform = terrain_landform::plains;
            if (c == 0 && r == 0)
            {
                tc.resource_deposit[ri(resource_type::iron_ore)] = 2.0f;
                tc.resource_remaining[ri(resource_type::iron_ore)] = 1.0e6f; // full rate, no taper
                tile = t;
            }
            w.tiles[t] = tc;
        }
    s.market = w.create_entity();
    {
        market_component mc;
        mc.body = body; mc.centre_tile = tile;
        mc.base_price[ri(resource_type::steel)]    = 8.0f;
        mc.base_price[ri(resource_type::iron_ore)] = 2.5f;
        mc.price = mc.base_price;
        mc.supply[ri(resource_type::steel)]    = steel_on_shelf;
        mc.inventory[ri(resource_type::steel)] = steel_on_shelf;
        w.markets[s.market] = mc;
    }
    s.site = w.create_entity();
    {
        building_component b{};
        b.tile = tile; b.type = building_type::extraction_site;
        b.target_resource = resource_type::iron_ore;
        b.workforce_assigned = 1.0f; b.workforce_target = 100;
        b.ai_cooldown = 1000; // the scorer's anti-thrash hold: the dial is not the subject
        b.days_remaining  = days;
        b.ticks_remaining = (days + Q - 1) / Q;
        w.buildings[s.site] = b;
    }
    s.nation = w.create_entity();
    {
        nation_component nc{};
        nc.name = "Builder"; nc.treasury = 100000.0f;
        nc.state_assets.push_back(s.site);
        for (const auto& [tid, tc] : w.tiles) { (void)tc; nc.tiles.push_back(tid); }
        std::sort(nc.tiles.begin(), nc.tiles.end());
        for (const entity_id tid : nc.tiles) w.tile_to_nation[tid] = s.nation;
        w.nations[s.nation] = nc;
        // Points are not the subject: two running road hubs on the site's tile (lp_fixture's
        // shape) keep the nation's pool well clear of the site's need.
        for (int k = 0; k < 2; ++k)
        {
            const entity_id hub = w.create_entity();
            building_component hb{};
            hb.type = building_type::inland_logistics_hub; hb.tile = tile; hb.ticks_remaining = 0;
            w.buildings[hub] = hb;
            w.nations.at(s.nation).state_assets.push_back(hub);
        }
    }
    return s;
}

recipe_registry make_reg()
{
    recipe_registry reg;
    building_economics ex;
    ex.base_rate = 10.0f; ex.maintenance = 0.0f; ex.base_wage = 0.0f;
    ex.build_cost = 180.0f;
    ex.build_duration_ticks = 6.0f; // 180 days (BL-1642: six monthly ticks)
    ex.resource_build_cost[ri(resource_type::steel)] = 18.0f; // 3 a full tick
    reg.set_economics(building_type::extraction_site, ex);
    construction_params cp; cp.max_stretch = 10.0f; reg.set_construction(cp);
    return reg;
}

float output_of(const economy_report& rep, entity_id b)
{
    for (const building_report& r : rep.buildings)
        if (r.building == b)
            return r.output_quantity;
    return 0.0f;
}

/// Step one tick. @p daily: advance the day loop 1..Q first, as the app does;
/// otherwise the economy step's own catch-up advances the quarter. Returns (daily
/// only) the absolute day the site completed on, -1 if not this quarter, counting
/// @p quarter quarters already elapsed since the first clearing.
int step_quarter(scene& s, const recipe_registry& reg, bool daily, int quarter, economy_report* out = nullptr)
{
    int done_day = -1;
    const bool open = s.w.buildings.at(s.site).ticks_remaining > 0;
    if (daily)
        for (int d = 1; d <= Q; ++d)
        {
            advance_construction_to(s.w, reg, d);
            if (open && done_day < 0 && s.w.buildings.at(s.site).ticks_remaining == 0)
                done_day = quarter * Q + d;
        }
    economy_report rep = run_economy_step(s.w, reg);
    if (out) *out = rep;
    return done_day;
}

} // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const recipe_registry reg = make_reg();
    std::printf("Construction is measured in days (Ben, 2026-10-24)\n");

    // R1 + R2: a 140-day site under full supply, day by day. Its first clearing is
    // tick 0's step; it then advances 30 days a tick and completes on day 20 of its
    // fifth tick — absolute day 140 after the first clearing (BL-1642: the quarter
    // tick's 150-day site completed mid-quarter; 150 is a whole number of months).
    constexpr int D = 140;
    float prorated = 0.0f;
    int   share_pm = -1;
    {
        scene s = make_scene(/*steel=*/1000.0f, /*days=*/D);
        run_economy_step(s.w, reg); // the first clearing: rate set, nothing advanced yet
        check(s.w.buildings.at(s.site).days_remaining == D,
              "R1 a clearing sets the tick's rate and advances no day itself",
              s.w.buildings.at(s.site).days_remaining, D);
        check(s.w.buildings.at(s.site).build_rate_permille == 1000,
              "R1 full supply sets the full rate", s.w.buildings.at(s.site).build_rate_permille, 1000);
        int done = -1;
        for (int q = 0; q < 8 && done < 0; ++q)
            done = step_quarter(s, reg, /*daily=*/true, q);
        check(done == D, "R1 completion day = first clearing + 140 days", done, D);
        // The step that closed the completion tick set the share: 10 of 30 days.
        share_pm = s.w.buildings.at(s.site).output_share_permille;
        check(share_pm == (Q - D % Q) * 1000 / Q, "R2 the share is the 10 of 30 days it stood complete",
              share_pm, (Q - D % Q) * 1000 / Q);
    }
    // R2: that step's OUTPUT against a control world whose site stood complete all quarter.
    {
        scene s = make_scene(1000.0f, D);
        run_economy_step(s.w, reg);
        economy_report rep;
        for (int q = 0; q < D / Q; ++q)
            step_quarter(s, reg, true, q);
        step_quarter(s, reg, true, D / Q, &rep); // the clearing that closes the completion tick
        prorated = output_of(rep, s.site);

        scene c = make_scene(1000.0f, 0);
        c.w.buildings.at(c.site).ticks_remaining = 0;
        const economy_report crep = run_economy_step(c.w, reg);
        const float whole = output_of(crep, c.site);
        std::printf("     whole-quarter output %.4f, completion-quarter output %.4f\n",
                    static_cast<double>(whole), static_cast<double>(prorated));
        check(whole > 0.0f, "R2 control: a whole-quarter site produces", whole, 1.0);
        check(prorated > 0.0f && prorated < whole, "R2 the completion quarter produces, and less than whole",
              prorated, whole);
        const float want = whole * static_cast<float>(share_pm) / 1000.0f;
        check(std::fabs(prorated - want) < 1e-3f * std::max(1.0f, whole),
              "R2 the completion quarter's output is the prorated share of a whole quarter's",
              prorated, want);
        economy_report rep2;
        step_quarter(s, reg, true, D / Q + 1, &rep2);
        check(std::fabs(output_of(rep2, s.site) - whole) < 1e-3f * std::max(1.0f, whole),
              "R2 from then on it runs whole quarters", output_of(rep2, s.site), whole);
    }

    // R3: a paused quarter (no steel on the shelf) adds no days.
    {
        scene s = make_scene(/*steel=*/0.0f, D);
        run_economy_step(s.w, reg);
        step_quarter(s, reg, true, 0);
        check(s.w.buildings.at(s.site).days_remaining == D && s.w.buildings.at(s.site).build_rate_permille == 0,
              "R3 a paused tick adds no days", s.w.buildings.at(s.site).days_remaining, D);
    }
    // R3b: a stretched quarter (half the steel) adds half its days.
    {
        scene s = make_scene(/*steel=*/1.5f, D); // half of a tick's 3
        run_economy_step(s.w, reg);
        step_quarter(s, reg, true, 0);
        check(s.w.buildings.at(s.site).days_remaining == D - Q / 2,
              "R3 a half-supplied tick adds 15 days", s.w.buildings.at(s.site).days_remaining, D - Q / 2);
    }

    // R4: headless (quarters only, the economy step's catch-up) against day by day.
    {
        scene a = make_scene(1000.0f, D);
        scene b = make_scene(1000.0f, D);
        run_economy_step(a.w, reg);
        run_economy_step(b.w, reg);
        bool same = true;
        int  done_q_a = -1, done_q_b = -1, done_b = -1, share_a = -1, share_b = -1;
        for (int q = 0; q < 7; ++q)
        {
            const bool open_a = a.w.buildings.at(a.site).ticks_remaining > 0;
            step_quarter(a, reg, /*daily=*/false, q);
            if (open_a && a.w.buildings.at(a.site).ticks_remaining == 0)
            { done_q_a = q; share_a = a.w.buildings.at(a.site).output_share_permille; }
            const int d = step_quarter(b, reg, /*daily=*/true, q);
            if (d >= 0) { done_b = d; done_q_b = q; share_b = b.w.buildings.at(b.site).output_share_permille; }
            same = same && a.w.state_hash(q) == b.w.state_hash(q);
        }
        // Same quarter and the same share of it stood complete = the same day.
        check(done_b == D && done_q_a == done_q_b && share_a == share_b && share_a >= 0,
              "R4 headless catch-up completes on the day-by-day day (same quarter, same share)",
              share_a, share_b);
        check(same, "R4 the two worlds hash identically after every quarter", same ? 1 : 0, 1);
    }

    // R6 (Ben, 2026-10-25, ruling NR-1073): CREDITS UP FRONT, MATERIALS IN ARREARS.
    // A 180-day site placed on day 10 of a quarter pays its WHOLE flat build cost at
    // placement (180 = build_cost x 180 / 180), builds from that day, and completes on
    // day 190. Each tick draws the materials for the days built since the last one —
    // 20 days (2 steel), then five ticks of 30 (3 each), then 10 (1): never more than
    // a tick, 18 in all — and pays no credits (BL-1642: 30-day ticks). A quarters-only world placing on the same day
    // completes it on the same day and hashes identically.
    {
        scene a = make_scene(1000.0f, 180); // day by day
        scene h = make_scene(1000.0f, 180); // headless: quarters only
        const float t0 = a.w.nations.at(a.nation).treasury;
        for (scene* sc : {&a, &h})
        {
            building_component& b = sc->w.buildings.at(sc->site);
            b.build_rate_permille = 0; b.build_paid_days = 0;
            advance_construction_to(sc->w, reg, 10);                                  // today is day 10
            begin_construction_on_placement(sc->w, reg, sc->nation, b, /*founding=*/false); // placed today
        }
        const building_component& pb = a.w.buildings.at(a.site);
        check(pb.build_rate_permille == 1000 && pb.build_paid_days == Q - 10 && pb.build_arrears_milli == 0,
              "R6 a placed site builds at once, for the 20 days left in its tick, owing nothing yet",
              pb.build_paid_days, Q - 10);
        const float credit = t0 - a.w.nations.at(a.nation).treasury;
        check(std::fabs(credit - 180.0f) < 1e-3f && std::fabs(pb.build_credit_paid - 180.0f) < 1e-3f
                  && std::fabs(pb.construction_paid - 180.0f) < 1e-3f,
              "R6 placement pays the WHOLE flat build cost from the treasury, once", credit, 180.0);
        int done = -1;
        float steel = 0.0f, tick_credits = 0.0f;
        float per_tick[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        bool same = true;
        for (int q = 0; q < 8; ++q)
        {
            const bool open = a.w.buildings.at(a.site).ticks_remaining > 0;
            for (int d = (q == 0 ? 11 : 1); d <= Q; ++d)
            {
                advance_construction_to(a.w, reg, d);
                if (open && done < 0 && a.w.buildings.at(a.site).ticks_remaining == 0)
                    done = q * Q + d;
            }
            const economy_report rep = run_economy_step(a.w, reg);
            if (const auto it = rep.purchases.find({a.nation, a.market}); it != rep.purchases.end())
                per_tick[q] = it->second[ri(resource_type::steel)];
            steel += per_tick[q];
            if (const auto lit = a.w.state_ledger.find(a.nation); lit != a.w.state_ledger.end())
                tick_credits += lit->second.construction;
            run_economy_step(h.w, reg);
            same = same && a.w.state_hash(q) == h.w.state_hash(q);
        }
        std::printf("     steel drawn per tick:");
        for (float x : per_tick) std::printf(" %.3f", x);
        std::printf("\n");
        check(done == 190, "R6 placed on day 10, a 180-day site completes on day 190 (placement + duration)",
              done, 190);
        bool arrears = std::fabs(per_tick[0] - 2.0f) < 1e-3f && std::fabs(per_tick[6] - 1.0f) < 1e-3f
                    && per_tick[7] == 0.0f;
        for (int q = 1; q <= 5; ++q) arrears = arrears && std::fabs(per_tick[q] - 3.0f) < 1e-3f;
        check(arrears,
              "R6 each tick draws the days built since the last, in arrears (2, 3 x5, 1 steel)", per_tick[0], 2.0);
        bool one_quarter = true;
        for (float x : per_tick) one_quarter = one_quarter && x <= 3.0f + 1e-3f;
        check(one_quarter && std::fabs(steel - 18.0f) < 1e-3f,
              "R6 no tick draws more than one tick of materials; 18 steel in all", steel, 18.0);
        check(tick_credits == 0.0f, "R6 no economy tick pays construction credits", tick_credits, 0.0);
        check(same && h.w.buildings.at(h.site).ticks_remaining == 0
                  && h.w.buildings.at(h.site).output_share_permille == a.w.buildings.at(a.site).output_share_permille,
              "R6 a quarters-only world completes it on the same day and hashes identically", same ? 1 : 0, 1);
    }

    // R7: A SHORTFALL IS CARRIED AND DRAWN FIRST. Placed on day 0 at full rate, the
    // site builds 30 days (3 steel owed); the shelf then falls to 1. The tick draws 1,
    // and 2 stay owed — claimed ahead of the tick ahead, so it pauses (the shelf
    // left is short of its own debt). Restocked to 3, the next tick draws the 2 owed
    // FIRST and sets the tick ahead from the 1 left: rate 1/3.
    {
        scene s = make_scene(1000.0f, 180);
        building_component& b = s.w.buildings.at(s.site);
        b.build_rate_permille = 0; b.build_paid_days = 0;
        begin_construction_on_placement(s.w, reg, s.nation, b, false);
        const std::size_t st = ri(resource_type::steel);
        s.w.markets.at(s.market).inventory[st] = 1.0f;
        economy_report r1 = run_economy_step(s.w, reg);
        const float d1 = r1.purchases[{s.nation, s.market}][st];
        const building_component& b1 = s.w.buildings.at(s.site);
        check(std::fabs(d1 - 1.0f) < 1e-3f && b1.build_arrears_milli == 20000 && b1.build_rate_permille == 0,
              "R7 a short shelf: 1 of 3 drawn, 20 days' materials (2 steel) stay owed, the tick ahead pauses",
              b1.build_arrears_milli, 20000);
        s.w.markets.at(s.market).inventory[st] = 3.0f;
        economy_report r2 = run_economy_step(s.w, reg);
        const float d2 = r2.purchases[{s.nation, s.market}][st];
        const building_component& b2 = s.w.buildings.at(s.site);
        check(std::fabs(d2 - 2.0f) < 1e-3f && b2.build_arrears_milli == 0,
              "R7 the next tick draws the 2 owed first", d2, 2.0);
        check(b2.build_rate_permille == 333,
              "R7 ...and sets the tick ahead from what is left after it (1 of 3 = 333 per mille)",
              b2.build_rate_permille, 333);
    }

    // R8: NO OVER-PROMISE. Two sites placed in one tick on a shelf of 4.5 steel (a
    // tick of one is 3): the first claims 3, the second reads what is left (1.5) and
    // builds at half rate — the claims never exceed the shelf, and the tick draws
    // exactly what was claimed, with nothing short. At a tick, two sites on a short
    // shelf share it pro-rata (BL-1209), again claiming no more than it holds.
    {
        scene s = make_scene(4.5f, 180);
        const entity_id site2 = s.w.create_entity();
        {
            building_component b2 = s.w.buildings.at(s.site);
            s.w.buildings[site2] = b2;
            s.w.nations.at(s.nation).state_assets.push_back(site2);
        }
        for (const entity_id id : {s.site, site2})
        {
            building_component& b = s.w.buildings.at(id);
            b.build_rate_permille = 0; b.build_paid_days = 0;
            begin_construction_on_placement(s.w, reg, s.nation, b, false);
        }
        const std::size_t st = ri(resource_type::steel);
        const int r1 = s.w.buildings.at(s.site).build_rate_permille;
        const int r2 = s.w.buildings.at(site2).build_rate_permille;
        const float claimed = construction_claims_on(s.w, reg, s.market)[st];
        check(r1 == 1000 && r2 == 500, "R8 placement: the second site reads what the first left (1000, 500)", r2, 500);
        check(claimed <= 4.5f + 1e-3f, "R8 a tick's claims on one shelf never exceed it", claimed, 4.5);
        const economy_report rep = run_economy_step(s.w, reg);
        const auto pit = rep.purchases.find({s.nation, s.market});
        const float drawn = pit != rep.purchases.end() ? pit->second[st] : 0.0f;
        check(std::fabs(drawn - 4.5f) < 1e-3f && s.w.buildings.at(s.site).build_arrears_milli == 0
                  && s.w.buildings.at(site2).build_arrears_milli == 0,
              "R8 the tick draws what was claimed, and nothing is short", drawn, 4.5);
        // The shelf is now empty; restock to 4.5 and let the NEXT tick set both rates.
        s.w.markets.at(s.market).inventory[st] = 4.5f;
        // (no days are built in between: a quarters-only step closes the quarter first)
        const economy_report rep2 = run_economy_step(s.w, reg);
        (void)rep2;
        const int t1 = s.w.buildings.at(s.site).build_rate_permille;
        const int t2 = s.w.buildings.at(site2).build_rate_permille;
        const float claimed2 = construction_claims_on(s.w, reg, s.market)[st];
        const float left2    = s.w.markets.at(s.market).inventory[st];
        std::printf("     tick rates %d %d, claimed %.3f against a shelf of %.3f\n", t1, t2, claimed2, left2);
        check(claimed2 <= left2 + 1e-3f && t1 > 0 && t2 > 0,
              "R8 at a tick, two sites share a short shelf and claim no more than it holds", claimed2, left2);
    }

    // R14 (Ben, 2026-12-22): two sites placed on a shelf of exactly one month's steel. The
    // first claims all 3; the second used to pause until the tick. It builds from today, and
    // so does a lone site on a shelf holding a sliver. Its days are owed, not free.
    for (const float shelf : {3.0f, 0.1f})
    {
        scene s = make_scene(shelf, 180);
        s.w.home_body = s.w.markets.at(s.market).body; // home: an empty shelf imports
        entity_id last = s.site;
        if (shelf > 1.0f)
        {
            last = s.w.create_entity();
            const building_component copy = s.w.buildings.at(s.site);
            s.w.buildings[last] = copy;
            s.w.nations.at(s.nation).state_assets.push_back(last);
        }
        for (const entity_id id : {s.site, last})
        {
            building_component& b = s.w.buildings.at(id);
            b.build_rate_permille = 0; b.build_paid_days = 0;
            begin_construction_on_placement(s.w, reg, s.nation, b, false);
            if (id == last) break;
        }
        advance_construction_to(s.w, reg, 5);
        const building_component& b = s.w.buildings.at(last);
        check(b.days_remaining == 175 && b.build_arrears_milli == 5000,
              shelf > 1.0f ? "R14 a site on a fully claimed shelf builds 5 days in its first 5, and owes them"
                           : "R14 a site on a shelf down to a sliver builds 5 days in its first 5, and owes them",
              b.days_remaining, 175);
    }

    // R9 (Ben, 2026-10-25): A SITE CANCELLED BEFORE IT COMPLETES REFUNDS ITS CREDITS IN
    // FULL to the treasury (booked as a refund); the materials it drew are not
    // returned, and what it still owed is cleared, not drawn. A standing building
    // refunds nothing.
    {
        scene s = make_scene(1000.0f, 180);
        building_component& b = s.w.buildings.at(s.site);
        b.build_rate_permille = 0; b.build_paid_days = 0;
        begin_construction_on_placement(s.w, reg, s.nation, b, false);
        run_economy_step(s.w, reg); // 30 days built: 3 steel drawn and billed
        const float paid = s.w.buildings.at(s.site).construction_paid;
        const float before = s.w.nations.at(s.nation).treasury;
        const float inv_before = s.w.markets.at(s.market).inventory[ri(resource_type::steel)];
        const bool gone = demolish_building(s.w, s.nation, s.site);
        const float back = s.w.nations.at(s.nation).treasury - before;
        check(gone && std::fabs(back - 180.0f) < 1e-3f
                  && std::fabs(s.w.nations.at(s.nation).refund_unbooked - 180.0f) < 1e-3f,
              "R9 a cancelled site refunds the whole 180 credits paid at placement, booked as a refund", back, 180.0);
        check(paid > 180.0f + 1e-3f && s.w.markets.at(s.market).inventory[ri(resource_type::steel)] == inv_before,
              "R9 the materials it drew are not returned (paid more than its credits; the shelf unchanged)", paid, 180.0);

        scene c = make_scene(1000.0f, 0);
        c.w.buildings.at(c.site).ticks_remaining = 0;
        const float cb = c.w.nations.at(c.nation).treasury;
        demolish_building(c.w, c.nation, c.site);
        check(c.w.nations.at(c.nation).treasury == cb, "R9 a standing building refunds nothing",
              c.w.nations.at(c.nation).treasury - cb, 0.0);
    }

    // R5: the last tick draws only the days it needs. 140 days at full supply:
    // four full ticks (3 steel each), then 20 days (2 steel) — 14 = 18 x 140 / 180.
    {
        scene s = make_scene(1000.0f, D);
        float steel = 0.0f;
        for (int q = 0; q < 8; ++q)
        {
            const economy_report rep = run_economy_step(s.w, reg);
            if (const auto it = rep.purchases.find({s.nation, s.market}); it != rep.purchases.end())
                steel += it->second[ri(resource_type::steel)];
        }
        check(std::fabs(steel - 14.0f) < 1e-3f, "R5 the whole build draws 18 x 140 / 180 steel", steel, 14.0);
        // And construction_capex prices the same days.
        const entity_id tile = s.w.buildings.at(s.site).tile;
        check(construction_build_days(s.w, reg, tile, building_type::extraction_site, resource_type::iron_ore) >= 1,
              "R5 a durationed type takes at least one day", 1, 1);
    }

    // R10 (Ben, 2026-10-26: "it's better with costs depending on market prices"). A
    // DRAW IS A PURCHASE. A site placed on day 0 builds 30 days; the next tick draws
    // their 3 steel off the shelf AS A PURCHASE: the register holds them, the clear
    // bills the nation the steel at the shelf's posted price and writes the purchase
    // row at it, the site's record adds the same credits, and the 3 steel are the
    // market's demand, so the price stands above a control world's with no site.
    {
        scene s = make_scene(1000.0f, 180);
        building_component& b = s.w.buildings.at(s.site);
        b.build_rate_permille = 0; b.build_paid_days = 0;
        begin_construction_on_placement(s.w, reg, s.nation, b, false);
        const std::size_t st = ri(resource_type::steel);
        const float paid0  = s.w.buildings.at(s.site).construction_paid;
        const float shelf0 = s.w.markets.at(s.market).inventory[st];
        economy_report rep = run_economy_step(s.w, reg);
        const float drawn = shelf0 - s.w.markets.at(s.market).inventory[st];
        const auto pit = rep.purchases.find({s.nation, s.market});
        const float bought = pit != rep.purchases.end() ? pit->second[st] : 0.0f;
        const float px = posted_price(s.w.markets.at(s.market), st);
        const float recorded = s.w.buildings.at(s.site).construction_paid - paid0;
        const auto flows = clear_markets(s.w, reg, rep);
        const auto fit = flows.find(s.nation);
        const float spent = fit != flows.end() ? fit->second.expenditure : 0.0f;
        bool purchase_row = false;
        for (const exchange_record& e : s.w.exchanges.entries)
            if (e.side == 1 && e.resource == resource_type::steel
                && std::fabs(e.quantity - 3.0f) < 1e-3f && e.unit_price == px)
                purchase_row = true;
        std::printf("     drew %.4f, bought %.4f at posted %.4f; billed %.4f, recorded %.4f\n",
                    drawn, bought, px, spent, recorded);
        check(std::fabs(drawn - 3.0f) < 1e-3f && bought == drawn,
              "R10 the tick drew the 30 days' 3 steel off the shelf, every unit a purchase", bought, 3.0);
        check(px > 0.0f && spent == bought * px,
              "R10 the clear bills the draw at the shelf's posted price, exactly", spent, bought * px);
        check(purchase_row, "R10 ...and writes the purchase row at that price", purchase_row ? 1 : 0, 1);
        check(std::fabs(recorded - spent) < 1e-3f,
              "R10 the site's record adds what the draw was billed", recorded, spent);
        const float demand = s.w.markets.at(s.market).demand[st];
        check(demand >= 3.0f - 1e-3f, "R10 the draw is the market's demand (the clearing sees it)", demand, 3.0);

        scene c = make_scene(1000.0f, 0); // control: the same world with the site standing
        c.w.buildings.at(c.site).ticks_remaining = 0;
        economy_report crep = run_economy_step(c.w, reg);
        clear_markets(c.w, reg, crep);
        const float p_site = s.w.markets.at(s.market).price[st];
        const float p_ctrl = c.w.markets.at(c.market).price[st];
        std::printf("     steel demand %.3f (control %.3f); price %.4f (control %.4f)\n", demand,
                    c.w.markets.at(c.market).demand[st], p_site, p_ctrl);
        check(c.w.markets.at(c.market).demand[st] == 0.0f && p_site > p_ctrl,
              "R10 ...and the price answers it: above the control world's, which has no site", p_site, p_ctrl);
    }

    // R11 (Ben, 2026-10-26): ONE SITE PER TILE, through the build door. "To slow the pace
    // of the game down, we need to add a limit so that tiles can only construct one
    // building at a time." A roaded tile of the nation's own ground holds a site under
    // construction: a second building of ANY type is refused site_busy and nothing
    // moves. Once the site completes the tile takes its next site; placement takes the
    // flat credit, and the door's quote is that credit plus the materials at the
    // market's price (costs depend on market prices, Ben, 2026-10-26).
    {
        scene s = make_scene(1000.0f, 180);
        const entity_id tile = s.w.buildings.at(s.site).tile;
        s.w.tiles.at(tile).road_edges = road_edges_on_every_side(1); // a building needs a road
        // A deposit rich enough for a stack of sites, so the stack cap is not the refusal.
        s.w.tiles.at(tile).resource_deposit[ri(resource_type::iron_ore)] = 4.0f * placement_rules::k_richness_per_site;
        const float t0 = s.w.nations.at(s.nation).treasury;
        const std::size_t n0 = s.w.buildings.size();
        entity_id built = null_entity;
        const construction_result r_same = construct_nation(s.w, reg, s.nation, tile,
            building_type::extraction_site, resource_type::iron_ore, no_recipe, built);
        const construction_result r_other = construct_nation(s.w, reg, s.nation, tile,
            building_type::processing_facility, resource_type::iron_ore, no_recipe, built);
        check(r_same == construction_result::site_busy && r_other == construction_result::site_busy,
              "R11 a second site on a tile with one under construction is refused site_busy, whatever its type",
              static_cast<double>(r_other), static_cast<double>(construction_result::site_busy));
        check(built == null_entity && s.w.buildings.size() == n0 && s.w.nations.at(s.nation).treasury == t0,
              "R11 the refusal mutates nothing", s.w.nations.at(s.nation).treasury, t0);

        building_component& b = s.w.buildings.at(s.site);
        b.ticks_remaining = 0; b.days_remaining = 0; // the site completes
        const float quote = construction_capex(s.w, reg, tile, building_type::extraction_site,
                                               resource_type::iron_ore);
        const float t1 = s.w.nations.at(s.nation).treasury;
        const construction_result r_next = construct_nation(s.w, reg, s.nation, tile,
            building_type::extraction_site, resource_type::iron_ore, no_recipe, built);
        const float paid = t1 - s.w.nations.at(s.nation).treasury;
        std::printf("     quoted %.4f, paid at placement %.4f\n", quote, paid);
        check(r_next == construction_result::placed && built != null_entity,
              "R11 once the site completes, the tile takes its next site", static_cast<double>(r_next), 0.0);
        if (built != null_entity)
        {
            const building_component& nb = s.w.buildings.at(built);
            const float days = static_cast<float>(nb.days_remaining);
            const float flat = 180.0f * days / 180.0f;
            const float mats = 18.0f * days / 180.0f * 8.0f; // steel at the market's price, 8
            check(paid == nb.build_credit_paid && paid == construction_credit_cost(reg, nb)
                      && std::fabs(paid - flat) < 1e-3f,
                  "R11 placement takes the flat credit, build_cost x the site's days / 180", paid, flat);
            check(std::fabs(quote - (flat + mats)) < 1e-3f && quote > paid,
                  "R11 the quote is that credit plus the materials at the market's price", quote, flat + mats);
        }
        entity_id third = null_entity;
        check(construct_nation(s.w, reg, s.nation, tile, building_type::extraction_site,
                               resource_type::iron_ore, no_recipe, third) == construction_result::site_busy,
              "R11 ...and that new site blocks the tile in turn", 0.0, 0.0);
    }

    // R12 (Ben, 2026-11-25; PRODUCTION.md § The build queue): THE BUILD QUEUE. "When a
    // building is in progress ... attempting another building would add it to the queue
    // rather than refuse outright." Calls: paid when queued, waits when short, any number up
    // to the tile's room, cancelled from the queue, and the "-" cancels before it demolishes.
    {
        scene s = make_scene(1000.0f, 180);
        const entity_id tile = s.w.buildings.at(s.site).tile;
        s.w.tiles.at(tile).road_edges = road_edges_on_every_side(1);
        s.w.tiles.at(tile).resource_deposit[ri(resource_type::iron_ore)] = 2.0f * placement_rules::k_richness_per_site;
        const int room = placement_rules::stack_capacity(s.w.tiles.at(tile), building_type::extraction_site,
                                                         resource_type::iron_ore);
        const float t0 = s.w.nations.at(s.nation).treasury;
        const float credit = construction_capex(s.w, reg, tile, building_type::extraction_site, resource_type::iron_ore);
        entity_id built = null_entity;
        const construction_result r1 = construct_or_queue_nation(s.w, reg, s.nation, tile,
            building_type::extraction_site, resource_type::iron_ore, no_recipe, built);
        check(r1 == construction_result::queued && built == null_entity && s.w.build_queue.size() == 1,
              "R12 a press on a tile whose site builds QUEUES the order", static_cast<double>(r1),
              static_cast<double>(construction_result::queued));
        const float held = s.w.build_queue.empty() ? -1.0f : s.w.build_queue[0].escrow;
        check(held > 0.0f && std::fabs((t0 - s.w.nations.at(s.nation).treasury) - held) < 1e-3f && held < credit,
              "R12 its flat cost leaves the treasury at the order and is held", t0 - s.w.nations.at(s.nation).treasury, held);

        // Any number up to the tile's room: the standing site plus the orders fill it.
        int queued = 1;
        while (queue_nation_build(s.w, reg, s.nation, tile, building_type::extraction_site,
                                  resource_type::iron_ore, no_recipe) == construction_result::queued)
            ++queued;
        check(1 + queued == room, "R12 orders queue up to the tile's room, the site included",
              1 + queued, room);
        const construction_result r_full = queue_nation_build(s.w, reg, s.nation, tile,
            building_type::extraction_site, resource_type::iron_ore, no_recipe);
        check(r_full == construction_result::invalid_tile || r_full == construction_result::slot_occupied
                  || r_full != construction_result::queued,
              "R12 ...and one past it is refused", static_cast<double>(r_full), 0.0);

        // Cancel the newest: its held cost returns, nothing else moves.
        const float tc0 = s.w.nations.at(s.nation).treasury;
        const float last = s.w.build_queue.back().escrow;
        const tile_reduce_result rr = reduce_on_tile(s.w, reg, s.nation, tile, building_type::extraction_site,
                                                     resource_type::iron_ore, no_recipe);
        check(rr == tile_reduce_result::order_cancelled
                  && std::fabs(s.w.nations.at(s.nation).treasury - tc0 - last) < 1e-3f
                  && s.w.buildings.count(s.site) == 1,
              "R12 \"-\" cancels the newest order first, its cost returned, the site untouched",
              s.w.nations.at(s.nation).treasury - tc0, last);
        while (s.w.build_queue.size() > 1)
            cancel_queued_build(s.w, s.w.build_queue.size() - 1);

        // Nothing starts while the site builds.
        check(start_queued_builds(s.w, reg).started == 0 && s.w.build_queue.size() == 1,
              "R12 an order waits while the tile's site still builds", 0.0, 0.0);

        // IT WAITS when short: the site completes, the treasury cannot cover the whole build.
        building_component& b = s.w.buildings.at(s.site);
        b.ticks_remaining = 0; b.days_remaining = 0;
        const float keep = s.w.nations.at(s.nation).treasury;
        s.w.nations.at(s.nation).treasury = 0.0f;
        const queued_start_report short_r = start_queued_builds(s.w, reg);
        check(short_r.started == 0 && short_r.waiting == 1 && s.w.build_queue.size() == 1
                  && s.w.nations.at(s.nation).treasury == 0.0f,
              "R12 short of the whole build, the order keeps its place and its held cost", short_r.waiting, 1);

        // Funded, it starts: the held cost returns and the door pays from the treasury.
        s.w.nations.at(s.nation).treasury = keep;
        const std::size_t n0 = s.w.buildings.size();
        const queued_start_report go = start_queued_builds(s.w, reg);
        check(go.started == 1 && s.w.build_queue.empty() && s.w.buildings.size() == n0 + 1
                  && placement_rules::tile_has_site_under_construction(s.w, tile),
              "R12 once the tile is free and funded, the order starts as a site", go.started, 1);
        entity_id fresh = null_entity;
        for (const auto& [bid, bb] : s.w.buildings)
            if (bb.tile == tile && bb.ticks_remaining > 0) fresh = bid;
        if (fresh != null_entity)
            check(std::fabs(s.w.buildings.at(fresh).build_credit_paid - held) < 1e-2f
                      && std::fabs(keep - s.w.nations.at(s.nation).treasury) < 1e-2f,
                  "R12 ...its flat cost paid once: the held cost is the site's credit, the start moves no more money",
                  s.w.buildings.at(fresh).build_credit_paid, held);

        // "-" with no order cancels the site before any standing building.
        const tile_reduce_result rs = reduce_on_tile(s.w, reg, s.nation, tile, building_type::extraction_site,
                                                     resource_type::iron_ore, no_recipe);
        check(rs == tile_reduce_result::site_cancelled && s.w.buildings.count(s.site) == 1
                  && !placement_rules::tile_has_site_under_construction(s.w, tile),
              "R12 \"-\" then cancels the site still building, not the standing building", 0.0, 0.0);
        const tile_reduce_result rd = reduce_on_tile(s.w, reg, s.nation, tile, building_type::extraction_site,
                                                     resource_type::iron_ore, no_recipe);
        check(rd == tile_reduce_result::demolished && s.w.buildings.count(s.site) == 0,
              "R12 ...and only then demolishes a standing one", 0.0, 0.0);
    }

    // R13 PROMOTION IS A BUILD.
    {
        recipe_registry preg = make_reg();
        building_economics cw;
        cw.base_rate = 0.0f; cw.maintenance = 0.0f; cw.base_wage = 0.0f;
        cw.build_cost = 150.0f;
        cw.build_duration_ticks = 3.0f; // 90 days: an Outpost's founding
        cw.resource_build_cost[ri(resource_type::steel)] = 3.0f;
        preg.set_economics(building_type::centre_works, cw);

        scene s = make_scene(1000.0f, 180);
        world& w = s.w;
        std::vector<entity_id> tiles;
        for (const auto& [tid, tc] : w.tiles) { (void)tc; tiles.push_back(tid); }
        std::sort(tiles.begin(), tiles.end());
        for (const entity_id t : tiles) w.tiles.at(t).road_edges = road_edges_on_every_side(1);
        province pr;
        pr.body = w.tiles.at(tiles[0]).body;
        pr.tiles = tiles;
        pr.id = static_cast<std::uint32_t>(tiles.front());
        w.provinces.provinces = { pr };
        for (const entity_id t : tiles) w.provinces.tile_province[t] = pr.id;

        // tiles[2] is the rival scorer's pick (best habitability, lowest id); the row's
        // own founding uses tiles[3], so the two never share a tile.
        const entity_id town_tile = tiles[1], empty_tile = tiles[3];
        const entity_id centre = w.create_entity();
        {
            population_centre_component pcc;
            pcc.scale = 2; pcc.population = 100; pcc.habitability = 1.0f;
            pcc.growth_accumulator = 100000; // the old window long passed: a self-promotion would fire
            w.population_centres[centre] = pcc;
            w.population_centre_tile[centre] = town_tile;
        }
        using placement_rules::placement_reason;
        const auto gate = [&](entity_id t) {
            return placement_rules::can_place_in_world(w, t, building_type::centre_works,
                                                       resource_type::iron_ore, -1.0f, s.nation).reason;
        };
        check(placement_rules::promotion_tier_at(w, town_tile) == 3 && gate(town_tile) == placement_reason::centre_short_of_heads,
              "R13 a Settlement of 100k cannot be promoted: a Town needs 200k", static_cast<double>(gate(town_tile)),
              static_cast<double>(placement_reason::centre_short_of_heads));
        w.population_centres.at(centre).population = k_population_for_scale[2] + 100; // 300k
        check(gate(town_tile) == placement_reason::ok, "R13 ...at 300k the works are admitted, by headcount alone",
              static_cast<double>(gate(town_tile)), 0.0);
        entity_id works = null_entity;
        const construction_result rp = construct_nation(w, preg, s.nation, town_tile, building_type::centre_works,
                                                        resource_type::iron_ore, no_recipe, works);
        check(rp == construction_result::placed && works != null_entity
                  && w.buildings.at(works).days_remaining == 2 * 90,
              "R13 the works are placed, and a Town takes twice an Outpost's 90 days",
              works != null_entity ? w.buildings.at(works).days_remaining : -1, 180);
        check(gate(town_tile) == placement_reason::promotion_under_way,
              "R13 one promotion to a tile at a time", static_cast<double>(gate(town_tile)),
              static_cast<double>(placement_reason::promotion_under_way));

        // Walk days and steps until the works complete; the centre must not rise before.
        int  ticks = 0;
        bool early = false, risen = false, down = false;
        for (; ticks < 12 && !down; ++ticks)
        {
            for (int d = 1; d <= Q; ++d)
            {
                const bool was_site = w.buildings.count(works) != 0 && w.buildings.at(works).ticks_remaining > 0;
                advance_construction_to(w, preg, d);
                if (w.population_centres.at(centre).scale != 2 && was_site
                    && w.buildings.at(works).ticks_remaining > 0)
                    early = true;
            }
            risen = w.population_centres.at(centre).scale == 3;
            run_economy_step(w, preg);
            down = w.buildings.count(works) == 0;
        }
        check(!early, "R13 the centre never rises while the works still build (no self-promotion)", early ? 1 : 0, 0);
        check(risen && w.population_centres.at(centre).scale == 3,
              "R13 the day the works complete the Settlement becomes a Town", w.population_centres.at(centre).scale, 3);
        check(down, "R13 ...and the works come down at the next economy step", down ? 1 : 0, 1);

        // THE GRANT (AI_OPPONENT.md § 11, Ben 2026-11-25): this nation is no player's, so
        // its scorer founds an Outpost by the same works once the Town has heads to spare.
        bool scored = false;
        for (const auto& [bid, b] : w.buildings)
            if (b.type == building_type::centre_works && b.tile == tiles[2]) scored = true;
        check(scored, "R13 a rival nation's scorer proposes the works itself, on its best tile", scored ? 1 : 0, 1);

        // FOUNDING: no centre on the tile, the province's Town has people to spare.
        check(placement_rules::promotion_tier_at(w, empty_tile) == 1 && gate(empty_tile) == placement_reason::ok,
              "R13 a tile with no centre takes the works to found an Outpost", static_cast<double>(gate(empty_tile)), 0.0);
        entity_id fw = null_entity;
        (void)construct_nation(w, preg, s.nation, empty_tile, building_type::centre_works,
                               resource_type::iron_ore, no_recipe, fw);
        const int seed_before = w.population_centres.at(centre).population;
        const auto centre_on = [&](entity_id t) {
            for (const auto& [cid, ct] : w.population_centre_tile)
                if (ct == t) return true;
            return false;
        };
        const auto heads = [&]() {
            long long n = 0;
            for (const auto& [cid, pc] : w.population_centres) n += pc.population;
            return n;
        };
        long long conjured = -1;
        for (int t = 0; t < 8 && !centre_on(empty_tile); ++t)
        {
            for (int d = 1; d <= Q; ++d)
            {
                const long long pre = heads();
                advance_construction_to(w, preg, d);
                if (centre_on(empty_tile) && conjured < 0)
                    conjured = heads() - pre; // the founding day moves people, it makes none
            }
            run_economy_step(w, preg);
        }
        entity_id outpost = null_entity;
        for (const auto& [cid, ct] : w.population_centre_tile)
            if (ct == empty_tile) outpost = cid;
        const bool founded = outpost != null_entity;
        check(founded && w.population_centres.at(outpost).scale == 1
                  && w.population_centres.at(outpost).population == k_population_for_scale[0],
              "R13 the works found an Outpost of a village's 10k",
              founded ? w.population_centres.at(outpost).population : -1, k_population_for_scale[0]);
        check(conjured == 0 && w.population_centres.at(centre).population < seed_before,
              "R13 ...moved from the province's centre, so no head is conjured", static_cast<double>(conjured), 0.0);
        check(founded && !w.population_centre_name[outpost].empty(), "R13 ...and it is named", 0.0, 0.0);
        (void)seed_before;
    }

    std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "ALL PASS" : "FAILURES",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
