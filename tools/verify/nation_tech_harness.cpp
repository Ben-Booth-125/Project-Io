// nation_tech_harness — BL-1273 (every nation holds a tree state, a research
// pool and a queue). docs/economy/RESEARCH.md is the authority; requirement
// group "nation-tech-state" rows R0-R3 (R3's canonical-world half is
// save_roundtrip P5).
//
// The nation research AI (BL-1275, nation_ai.cpp run_nation_research_ai) queues
// for every AI nation whose queue is idle, one frontier node at a time; the
// panel (BL-1276) is the player's verb. R0 still SCRIPTS a queue for every
// nation after the seat, so its pacing rows measure the research arithmetic on
// a fixed path (the AI only acts once that scripted queue has drained).
//
//   R6  (BL-1275) the research AI on a fixture: an AI nation with an empty
//       queue enqueues exactly one frontier node; the player's nation never
//       (and under spectate, nobody is seated, so it is); a live entry stops
//       it; deterministic twice; relief to home industry moves the choice; a
//       whole walk of picks is legal (frontier, unheld, pair rule, no
//       deed-unmet quest).
//
//   R1  accrual: the academic-research line pays min(its share, what the queue
//       still owes) out of the treasury; an empty queue spends nothing.
//       Universities (where they stand), research institutes (by owner's home
//       nation) and the per-nation base add RP at no treasury cost, empty queue
//       or not; under construction or decommissioned counts nothing. The
//       conversion's three terms (base, linear, sqrt) are dials. A world with
//       nothing to research keeps an empty map and an unmoved state_hash.
//       Deterministic twice.
//   R2  the queue: requirements queued ahead (AND over groups, the cheapest
//       member of a choice); a pick-one pair refused, mutating nothing; RP flow
//       to the head and the remainder flows on; a deed-unmet quest is passed
//       over and stays queued.
//   R3  the save seam on a fixture: round trip exact; the loader refuses a
//       duplicate queue entry, a queued node already held, both sides of a
//       pair, and a negative pool.
//   R0  a campaign run over the curated seeds (docs/generation/seed_library.json):
//       STRUCTURAL rows (the band and "nothing held at open" hold by
//       construction — kept as guards, labelled as such); every nation's pool
//       and queue empty at the seat (the settle's handover); then every nation
//       queues the DG-PR-EX-A path and the PACING rows hold the arithmetic to
//       the pacing targets — they may FAIL until the conversion is set, and are
//       reported, never weakened. The run is byte-identical twice. Each seed
//       also prints the launchpads standing and inter-body convoys in flight,
//       seat through live tick 20 (what Rocketry's launch gate touches).
//
// BL-1274, requirement group "tech-effects-wired":
//   T1  (R1) the effect audit: every node carries >= 1 machine effect; every
//       row of the generated table is read or declared unread by
//       nation_tech.cpp (classify_effect) against the live registry; the store's
//       kind agrees; the code's declared-unread systems are exactly the systems
//       the store waits on. (Store == header is gen_tech_tree_table.js --check.)
//   T2  (R2) the lever rows: every read modifier row moves nation_scalar by
//       exactly its value for the holding nation and not another; extraction
//       through extraction_nominal (Farms are the Farm); processing through
//       credit_processing_outputs; research through advance_research;
//       Rocketry's space_dispatch; logistics_cost through price_trade_leg on
//       one generated world (haul only, never port handling).
//   SK  (BL-1592/BL-1607) the space keys (space_tech_keys.hpp): every near-space
//       key on one Digitisation node, closed until held and for that holder only;
//       every far-space key an Early Space node's and closed to all; an unknown
//       key closed under nation_has_mechanic; each Early Space branch keyed by
//       the Digitisation quest that names it.
//
// BL-1324, rising tech prices (RESEARCH.md § Cost, Ben 2026-10-15):
//   R5  fixture rows: the price index (integer, compounded from the age's
//       open; BL-1872 retired it from pricing, Ben 2026-12-10), the flat cost
//       the pass charges, the economy term, and the queue projection matching
//       the passes.
//   R4  (--age Y) the age run: every nation queues every major for Y years;
//       per decade the median nation's interval between majors (standard =
//       price against RP; scripted = what its queue completed) and the richest.
//
// Usage: nation_tech_harness [--seeds N | --seed-list a,b,...] [--quarters Q] [--once]
//                            [--base X] [--lin Y] [--sqrt Z] [--unit U]
//                            [--growth G] [--econ E] [--age Y] [--age-only] [--r0-only]
//   --seeds 0   fixture rows (R1-R3, T1, T2) plus T2-live's one generated world — the ctest invocation.
//   --fixture-only  with --seeds 0: the fixture rows ALONE, skipping T2-live and R5-live
//               (their generated seed-28 settle and leg search run for over half an hour).
//   default     all 16 library seeds, 32 live quarters, each seed built twice,
//               on the registry's research dials (scripts/economy.lua) unless
//               --base/--lin/--sqrt/--unit override them for a measurement.
//
// Build: bash tools/verify/build_lua_harness.sh nation_tech_harness

#include "scripting/lua_state.hpp"
#include "harness_params.hpp"
#include "world/air_combat.hpp"     // BL-1966: wing_strength_permille
#include "world/battle_system.hpp"  // BL-1966: open_tile_battle, run_battles
#include "world/budget_system.hpp"  // BL-1966: apply_budget
#include "world/campaign_settle.hpp"
#include "world/components.hpp"
#include "world/construction.hpp"
#include "world/economy_system.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/logistics.hpp" // invalidate_logistics_caches (T2 live: planted Ports)
#include "world/placement_rules.hpp" // is_coastal (T2 live)
#include "world/nation_ai.hpp"   // BL-1275: run_nation_research_ai, choose_research_node
#include "world/nation_budget.hpp"
#include "world/market_found.hpp"
#include "world/nation_step.hpp"    // BL-1966: nation_discontent
#include "world/military_estimate.hpp"
#include "world/nation_tech.hpp"
#include "world/province.hpp"
#include "world/recipe_registry.hpp"
#include "world/resource_names.hpp"
#include "world/space_tech_keys.hpp" // BL-1592 SK1-SK4
#include "world/corp_command.hpp"    // BL-1613: the Early Space verbs
#include "world/spawn_seat.hpp"
#include "world/sea_combat.hpp"     // BL-1966: ship_strength_permille
#include "world/stance.hpp"
#include "world/supply_system.hpp"
#include "world/rocket_trade.hpp"   // BL-1968: rocket_stats_of
#include "world/space_assets.hpp"   // BL-1968: space_launch_boost
#include "world/space_units.hpp"    // BL-1968: space_climb_boost
#include "world/trade.hpp"          // BL-1966: market_trade_points
#include "world/unit_roster.hpp"
#include "world/workforce.hpp"      // BL-1968: workforce_efficiency
#include "world/world.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <initializer_list>
#include "world/site_quote.hpp"
#include "world/market_clearing.hpp" // price_target, pricing_supply (the running-plant quote rows)

#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool ok, const char* what)
{
    std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++g_failures;
}

int node(const char* id)
{
    const int n = io::dg::find_node(id);
    if (n < 0)
    {
        std::printf("  FAIL  unknown node id %s (store changed?)\n", id);
        ++g_failures;
    }
    return n;
}

std::int64_t milli(double rp) { return static_cast<std::int64_t>(std::llround(rp * 1000.0)); }

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

struct fixture
{
    world     w;
    entity_id body   = null_entity;
    entity_id nation = null_entity;
    entity_id other  = null_entity; // a second nation
    entity_id corp   = null_entity; // homed in `nation`
    entity_id corp2  = null_entity; // homed in `other`
};

entity_id add_tile(world& w, entity_id body, entity_id owner_nation)
{
    const entity_id t = w.create_entity();
    tile_component tc{};
    tc.body = body;
    w.tiles[t] = tc;
    if (owner_nation != null_entity)
    {
        w.tile_to_nation[t] = owner_nation;
        w.nations.at(owner_nation).tiles.push_back(t);
    }
    return t;
}

entity_id add_building(world& w, entity_id corp, entity_id tile, building_type type,
                       int ticks_remaining, bool decommissioned, float workforce = -1.0f)
{
    const entity_id b = w.create_entity();
    building_component bc{};
    bc.tile               = tile;
    bc.type               = type;
    bc.ticks_remaining    = ticks_remaining;
    bc.decommissioned     = decommissioned;
    // Staffed as the build door staffs it (construction_initial_workforce), unless a
    // row deliberately overrides it.
    bc.workforce_assigned = workforce < 0.0f ? construction_initial_workforce(type) : workforce;
    w.buildings[b] = bc;
    w.nations.at(corp).state_assets.push_back(b);
    return b;
}

fixture make_fixture(float treasury = 10000.0f)
{
    fixture f;
    f.body = f.w.create_entity();
    f.w.bodies[f.body] = body_component{};
    f.nation = f.w.create_entity();
    f.other  = f.w.create_entity();
    nation_component n{};
    n.treasury = treasury;
    f.w.nations[f.nation] = n;
    nation_component o{};
    o.treasury = 0.0f;
    f.w.nations[f.other] = o;

    nation_budget nb;
    nb.weights[static_cast<std::size_t>(budget_priority::academic_research)] = 0.1f;
    nb.weights[static_cast<std::size_t>(budget_priority::schooling)]         = 0.9f;
    nb.reserve_fraction = 0.0f;
    f.w.nation_budgets[f.nation] = nb;

    // BL-1407: no corporation — the owner acting on each nation's ground IS the
    // nation, so the two "firms" are the nations themselves.
    f.corp  = f.nation;
    f.corp2 = f.other;
    return f;
}

const research_accrual* row_for(const std::vector<research_accrual>& rows, entity_id n)
{
    for (const research_accrual& r : rows)
        if (r.nation == n) return &r;
    return nullptr;
}

// ---------------------------------------------------------------------------
// R6 — the nation research AI (BL-1275; AI_OPPONENT.md § 11)
// ---------------------------------------------------------------------------

std::string pick_id(int n) { return n >= 0 ? io::dg::nodes[static_cast<std::size_t>(n)].id : "(none)"; }

void rows_r6(const recipe_registry& reg)
{
    std::printf("\nR6 the nation research AI (BL-1275)\n");

    // The fixture: `nation` is AI-run; the seat (corp2) is homed in `other`,
    // so `other` is the player's nation.
    const auto make = [] {
        fixture f = make_fixture();
        f.w.player_entity     = f.corp2;
        f.w.current_econ_tick = k_campaign_settle_ticks; // the first live quarter
        return f;
    };

    {
        fixture f = make();
        f.w.current_econ_tick = k_campaign_settle_ticks - 1;
        check(run_nation_research_ai(f.w, reg, true, nullptr) == 0 && f.w.nation_tech.empty(),
              "R6s in the settle nothing is queued (the handover would erase it; the treasury keeps the share)");
    }

    {
        fixture f = make();
        std::vector<research_ai_pick> picks;
        const int queued = run_nation_research_ai(f.w, reg, /*spectating=*/false, &picks);
        const auto& st = f.w.nation_tech[f.nation];
        std::printf("     AI nation queued %s (relief %lld, cost %lld milli-RP, %d candidates)\n",
                    st.queue.empty() ? "nothing" : pick_id(st.queue[0]).c_str(),
                    picks.empty() ? 0LL : static_cast<long long>(picks[0].relief_milli),
                    picks.empty() ? 0LL : static_cast<long long>(picks[0].cost_milli),
                    picks.empty() ? 0 : picks[0].candidates);
        check(queued == 1 && st.queue.size() == 1,
              "R6a an AI nation with an empty queue enqueues exactly one node");
        const bool other_empty = f.w.nation_tech.find(f.other) == f.w.nation_tech.end()
                              || f.w.nation_tech.at(f.other).queue.empty();
        bool other_picked = false;
        for (const research_ai_pick& p : picks) other_picked |= p.nation == f.other;
        check(other_empty && !other_picked, "R6b the player's nation is never queued for (nor scored)");
        const int n = st.queue.empty() ? -1 : st.queue[0];
        check(n >= 0 && io::dg::nodes[static_cast<std::size_t>(n)].is_root,
              "R6c ...the node is frontier: with nothing held, a root");
        check(run_nation_research_ai(f.w, reg, false, nullptr) == 0 && st.queue.size() == 1,
              "R6d a queue with a live entry is left alone: one node at a time");

        fixture g = make();
        run_nation_research_ai(g.w, reg, false, nullptr);
        check(g.w.nation_tech[g.nation].queue == st.queue && g.w.state_hash(0) == f.w.state_hash(0),
              "R6e the choice is deterministic across two runs (same node, same state_hash)");

        // Under spectate the seat's nation researches too — granted (Ben,
        // 2026-10-15, AI_OPPONENT.md § 11): nobody is seated (§ 10i).
        fixture s = make();
        run_nation_research_ai(s.w, reg, /*spectating=*/true, nullptr);
        check(s.w.nation_tech.count(s.other) && s.w.nation_tech.at(s.other).queue.size() == 1,
              "R6f under spectate nobody is seated: the seat's nation is queued for like any other");
    }

    {
        // Relief moves the choice: home water sites make Desalination (Water
        // extraction +10%) beat Rock Bolting (unread) at equal cost - two ring-3
        // minors of Extraction, one on each arm. (BL-1712: the ring-1 pair this row
        // first used, Drill-Bit Metallurgy and Seismic Survey (Well Logging since 2026-12-28), is one minor now.)
        const int b2 = node("DG-PR-EX-B2"), c2 = node("DG-PR-EX-C2");
        fixture f = make();
        nation_budget nb;
        nb.weights[static_cast<std::size_t>(budget_priority::charters)]     = 0.5f;
        nb.weights[static_cast<std::size_t>(budget_priority::public_works)] = 0.5f;
        f.w.nation_budgets[f.nation] = nb;
        for (const char* id : {"DG-PR-EX-T1", "DG-PR-EX-A1", "DG-PR-EX-A", "DG-PR-EX-T3", "DG-PR-EX-T5"})
            f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node(id)));
        fixture bare = f;
        for (int i = 0; i < 4; ++i)
        {
            const entity_id t = add_tile(f.w, f.body, f.nation);
            const entity_id b = add_building(f.w, f.corp, t, building_type::extraction_site, 0, false);
            f.w.buildings.at(b).target_resource = resource_type::water;
        }
        const research_ai_pick with = choose_research_node(f.w, reg, f.nation, reg.nation_ai());
        const research_ai_pick none = choose_research_node(bare.w, reg, bare.nation, reg.nation_ai());
        std::printf("     with 4 home water sites: %s (relief %lld); with none: %s (relief %lld)\n",
                    pick_id(with.node).c_str(), static_cast<long long>(with.relief_milli),
                    pick_id(none.node).c_str(), static_cast<long long>(none.relief_milli));
        check(with.node == c2 && with.relief_milli > 0 && with.score_milli == with.relief_milli - with.cost_milli,
              "R6g relief to the home industry picks the node that moves it (Desalination over the unread Rock Bolting)");
        // BL-1712: with no home industry Desalination still wins, on its life-support
        // space key, so the trimmed tree has no pair where water sites flip the pick.
        // The row now asserts what the sites do: they add the water term to the relief.
        // The lower-index tie rule is covered by R6r0.
        (void)b2;
        check(none.node == c2 && none.relief_milli < with.relief_milli,
              "R6h ...and with no home industry the water term drops out of Desalination's relief");
    }

    {
        // Legality over a whole walk: hold one side of a pair, then let the AI
        // pick and "complete" node after node until nothing is legal. Every
        // pick is frontier, unheld, unqueued, not a deed-unmet quest, and the
        // held pair side's sibling is never chosen.
        const int ba = node("DG-NE-OR-Ba"), bb = node("DG-NE-OR-Bb");
        fixture f = make();
        nation_tech_state& st = f.w.nation_tech[f.nation];
        st.held.set(static_cast<std::size_t>(bb));
        int  picks = 0, zero_majors = 0, majors = 0;
        bool legal = true, took_ba = false, took_quest = false;
        std::string order;
        for (int i = 0; i < io::dg::node_count + 5; ++i)
        {
            const research_ai_pick p = choose_research_node(f.w, reg, f.nation, reg.nation_ai());
            if (p.node < 0) break;
            const auto& nd = io::dg::nodes[static_cast<std::size_t>(p.node)];
            std::vector<std::uint16_t> plan;
            legal &= !st.held.test(static_cast<std::size_t>(p.node))
                  && node_requirements_met(f.w, f.nation, p.node)
                  && preview_enqueue(f.w, f.nation, p.node, &plan) == enqueue_result::queued
                  && plan.size() == 1
                  && (nd.excludes < 0 || !st.held.test(static_cast<std::size_t>(nd.excludes)));
            took_ba    |= p.node == ba;
            took_quest |= nd.is_quest;
            if (nd.t == io::dg::tier::major)
            {
                ++majors;
                if (p.relief_milli <= 0) ++zero_majors;
                order += " " + std::to_string(picks + 1) + ":" + nd.id;
            }
            if (enqueue_node(f.w, f.nation, p.node) != enqueue_result::queued) { legal = false; break; }
            st.held.set(static_cast<std::size_t>(p.node)); // complete it
            st.queue.clear();
            ++picks;
        }
        std::printf("     walk: %d picks, %zu held at the end of %d\n", picks, st.held.count(), io::dg::node_count);
        check(picks > 20 && legal, "R6i every pick over a whole walk is legal: frontier, unheld, pair rule kept");
        check(!took_ba, "R6j ...the held pair side's sibling is never chosen");
        check(!took_quest, "R6k ...no deed-unmet quest is chosen (a deed is read, never pursued)");
        std::printf("     majors in walk order (pick#:id):%s\n", order.c_str());
        check(majors > 0 && zero_majors == 0,
              "R6l every major picked scores above zero (what it unlocks: recipes, buildings, the space gate, the next cluster)");
    }

    {
        // Pair ties break by the nation's seed: hold everything but the
        // DG-NE-OR-Ba/Bb pair and what needs it, so the two sides are the only
        // candidates and tie; sixteen differently named nations must not all
        // take the same side, and each nation's choice repeats.
        const int ba = node("DG-NE-OR-Ba"), bb = node("DG-NE-OR-Bb");
        int took_a = 0, took_b = 0;
        bool repeat = true;
        for (int k = 0; k < 16; ++k)
        {
            fixture f = make();
            f.w.nations.at(f.nation).name = "Nation " + std::to_string(k * 7 + 3);
            nation_tech_state& st = f.w.nation_tech[f.nation];
            for (int n = 0; n < io::dg::node_count; ++n)
            {
                if (n == ba || n == bb) continue;
                const auto& nd = io::dg::nodes[static_cast<std::size_t>(n)];
                bool needs = nd.is_quest;
                for (int g = 0; g < nd.group_count; ++g)
                    for (const std::int16_t m : nd.groups[static_cast<std::size_t>(g)])
                        needs |= m == ba || m == bb;
                if (!needs) st.held.set(static_cast<std::size_t>(n));
            }
            const research_ai_pick a = choose_research_node(f.w, reg, f.nation, reg.nation_ai());
            const research_ai_pick b = choose_research_node(f.w, reg, f.nation, reg.nation_ai());
            repeat &= a.node == b.node && a.candidates == 2;
            took_a += a.node == ba;
            took_b += a.node == bb;
        }
        std::printf("     pair tie over 16 nations: %d took Ba, %d took Bb\n", took_a, took_b);
        check(repeat && took_a + took_b == 16, "R6m the pair's two sides are the only candidates, and each nation's pick repeats");
        check(took_a > 0 && took_b > 0, "R6n ...a pair tie breaks by the nation's seed: nations diverge");
    }

    {
        // The re-pick within the quarter (Ben, 2026-10-15): a pool covering
        // several nodes takes them one at a time, at most the bound, spending
        // no treasury; an empty pool takes nothing.
        fixture f = make();
        const float treasury = f.w.nations.at(f.nation).treasury;
        f.w.nation_tech[f.nation].pool_milli = milli(1.0e6);
        std::vector<research_ai_pick> picks;
        // BL-1642 (the tick is a month): the bound is per QUARTER, spread over its three
        // months by quarter_count_this_tick - so the quarter's three calls sum to it, and
        // no one month takes the whole bound.
        int n = 0;
        bool month_under_bound = true;
        const int t0 = f.w.current_econ_tick; // the fixture's live tick
        for (int m = 0; m < k_econ_ticks_per_quarter; ++m)
        {
            f.w.current_econ_tick = t0 + m;
            std::vector<research_ai_pick> month;
            const int got = run_nation_research_repick(f.w, reg, false, &month);
            month_under_bound &= got == quarter_count_this_tick(reg.nation_ai().research_repicks_per_quarter, t0 + m);
            n += got;
            picks.insert(picks.end(), month.begin(), month.end());
        }
        const auto& st = f.w.nation_tech[f.nation];
        std::int64_t spent = 0;
        for (const research_ai_pick& p : picks) spent += p.cost_milli;
        std::printf("     a quarter of re-picks: %d (bound %d, months at their share %d), held %d, queue %d\n",
                    n, reg.nation_ai().research_repicks_per_quarter, month_under_bound ? 1 : 0,
                    static_cast<int>(st.held.count()), static_cast<int>(st.queue.size()));
        check(n == reg.nation_ai().research_repicks_per_quarter && month_under_bound
                  && static_cast<int>(st.held.count()) == n && st.queue.empty()
                  && st.pool_milli == milli(1.0e6) - spent
                  && f.w.nations.at(f.nation).treasury == treasury,
              "R6o a covered pool re-picks up to the bound in one quarter: each completes, the pool pays, the treasury does not");
        fixture g = make();
        g.w.nation_tech[g.nation].pool_milli = 0;
        check(run_nation_research_repick(g.w, reg, false, nullptr) == 0 && g.w.nation_tech[g.nation].queue.empty(),
              "R6p ...and a pool that cannot cover the next pick re-picks nothing");
        check(!f.w.nation_tech.count(f.other) || f.w.nation_tech.at(f.other).held.none(),
              "R6q ...never for the player's nation");
    }

    {
        // BL-1486 (Ben, 2026-11-04, AI_OPPONENT.md § 11, "A node that opens kit
        // is worth that kit"): DG-ST-FO-D1 (Assault Rifles: six kit rows since the
        // BL-1712 trim folded Body Armour in, nothing else) against DG-PR-EN-B1 (one
        // unread row) — both minors, 2 units each under BL-1872's flat tiers. Every
        // other node is held, so the two are the only candidates and no open major
        // lends either a route share: what separates them is the kit alone.
        const int kit = node("DG-ST-FO-D1"), plain = node("DG-PR-EN-B1");
        const int kit_major = node("DG-ST-FO-D");
        const nation_ai_params& np = reg.nation_ai();
        const auto rows_of = [](int n, io::dg::effect_kind k) {
            int c = 0;
            const auto& nd = io::dg::nodes[static_cast<std::size_t>(n)];
            for (std::uint16_t i = nd.effect_begin; i < nd.effect_end; ++i)
                c += io::dg::effects[i].kind == k ? 1 : 0;
            return c;
        };
        const auto rows_total = [](int n) {
            const auto& nd = io::dg::nodes[static_cast<std::size_t>(n)];
            return static_cast<int>(nd.effect_end) - static_cast<int>(nd.effect_begin);
        };
        const int kit_items = kit >= 0 ? rows_of(kit, io::dg::effect_kind::unlock_kit) : 0;

        // The world: every node held but those in @p keep; @p groups of the
        // nation's own units at @p men each; the budget @p nb (null = the
        // fixture's: academic 0.1, schooling 0.9, military_research 0). The other
        // nation fields six full groups in every case — not this nation's to count.
        const auto pick_with = [&](std::initializer_list<int> keep, int groups, int men,
                                   const nation_budget* nb) {
            fixture f = make();
            if (nb != nullptr) f.w.nation_budgets[f.nation] = *nb;
            nation_tech_state& st = f.w.nation_tech[f.nation];
            for (int n = 0; n < io::dg::node_count; ++n)
                if (std::find(keep.begin(), keep.end(), n) == keep.end())
                    st.held.set(static_cast<std::size_t>(n));
            const auto field = [&](entity_id owner, int count, int men_each) {
                for (int i = 0; i < count; ++i)
                {
                    unit_component u{};
                    u.position = add_tile(f.w, f.body, owner);
                    u.owner    = owner;
                    u.count    = men_each;
                    f.w.units[f.w.create_entity()] = u;
                }
            };
            field(f.nation, groups, men);
            field(f.other, 6, 100);
            return choose_research_node(f.w, reg, f.nation, np);
        };
        struct kit_case { research_ai_pick both, kit_only, plain_only; };
        const auto run_case = [&](int groups, int men, const nation_budget* nb) {
            return kit_case{ pick_with({ kit, plain }, groups, men, nb), pick_with({ kit }, groups, men, nb),
                             pick_with({ plain }, groups, men, nb) };
        };
        nation_budget funded_nb;
        funded_nb.weights[static_cast<std::size_t>(budget_priority::academic_research)] = 0.1f;
        funded_nb.weights[static_cast<std::size_t>(budget_priority::schooling)]         = 0.9f;
        funded_nb.weights[static_cast<std::size_t>(budget_priority::military_research)] = 0.5f;
        // A typical line: the live dials give military_research base_weight 0.02 +
        // threat_milres 0.6 x threat; at threat 0.25 that is 0.17, and with the nine
        // other lines at 0.17 too it is a tenth of the budget — the average line,
        // which the kit weight reads as M = 1 (share x priority_count).
        nation_budget typical_nb;
        for (std::size_t i = 0; i < priority_count; ++i) typical_nb.weights[i] = 0.17f;

        const kit_case fielding = run_case(/*groups=*/6, /*men=*/100, nullptr);
        const kit_case funded   = run_case(0, 0, &funded_nb);
        const kit_case typical  = run_case(0, 0, &typical_nb);
        const kit_case neither  = run_case(0, 0, nullptr);
        const kit_case empties  = run_case(/*groups=*/6, /*men=*/0, nullptr); // six groups of nobody
        const auto line = [](const char* tag, const kit_case& k) {
            std::printf("     kit worth, %s: picks %s (%d candidates); relief kit %lld vs plain %lld milli-RP (cost %lld each)\n",
                        tag, pick_id(k.both.node).c_str(), k.both.candidates,
                        static_cast<long long>(k.kit_only.relief_milli),
                        static_cast<long long>(k.plain_only.relief_milli), static_cast<long long>(k.kit_only.cost_milli));
        };
        line("6 groups fielded, no military research", fielding);
        line("military research 0.5 of 1.5, nothing fielded", funded);
        line("military research a tenth (typical), nothing fielded", typical);
        line("neither", neither);
        line("6 groups of 0 men, no military research", empties);

        bool plain_zero = true;
        for (const kit_case* k : { &fielding, &funded, &typical, &neither, &empties })
            plain_zero &= k->plain_only.node == plain && k->plain_only.relief_milli == 0;
        check(kit >= 0 && plain >= 0 && plain < kit
                  && io::dg::nodes[static_cast<std::size_t>(kit)].cost_units
                         == io::dg::nodes[static_cast<std::size_t>(plain)].cost_units
                  && kit_items == 6 && rows_total(kit) == kit_items
                  && rows_total(plain) > 0 && rows_of(plain, io::dg::effect_kind::unread) == rows_total(plain)
                  && plain_zero,
              "R6r0 the kit row's pair: equal cost units, the plain node at the lower index (a tie takes it); "
              "DG-ST-FO-D1 carries only unlock_kit rows (6), DG-PR-EN-B1 only unread rows, and its relief is 0 in every case");
        check(fielding.both.candidates == 2 && fielding.both.node == kit
                  && fielding.kit_only.relief_milli > fielding.plain_only.relief_milli
                  && fielding.kit_only.cost_milli == fielding.plain_only.cost_milli,
              "R6r a nation fielding units ranks the kit node above an equal-cost node with no effect");
        check(funded.both.candidates == 2 && funded.both.node == kit
                  && funded.kit_only.relief_milli > funded.plain_only.relief_milli,
              "R6u ...and so does one funding military research with nothing fielded");
        // The average line: kit weight 0.5 x 1 + 0.5 x 0 = 0.5, so the node is worth
        // research_kit_relief x 3 x 0.5 relief units, at research_relief_rp each.
        const double typical_expect = static_cast<double>(np.research_kit_relief) * kit_items * 0.5
                                    * static_cast<double>(np.research_relief_rp) * 1000.0;
        std::printf("     typical line: kit relief %lld, expected %.0f milli-RP (M = 1, nothing fielded)\n",
                    static_cast<long long>(typical.kit_only.relief_milli), typical_expect);
        check(typical.both.candidates == 2 && typical.both.node == kit
                  && std::fabs(static_cast<double>(typical.kit_only.relief_milli) - typical_expect) <= 2.0,
              "R6u2 at a typical tenth of the budget the line weighs 1: the kit node is worth research_kit_relief x 3 x 0.5");
        check(neither.both.candidates == 2 && neither.both.node == plain
                  && neither.kit_only.relief_milli == neither.plain_only.relief_milli,
              "R6v a nation with zero military_research and no units of its own gives kit no worth (the other nation's six groups count for nothing): it does not prefer the kit node");
        check(fielding.kit_only.relief_milli > neither.kit_only.relief_milli
                  && run_case(6, 100, nullptr).kit_only.relief_milli == fielding.kit_only.relief_milli,
              "R6w ...fielded units raise the kit worth over fielding none, and the reading repeats");
        check(empties.both.candidates == 2 && empties.both.node == plain
                  && empties.kit_only.relief_milli == 0,
              "R6x a unit group of 0 men is not fielded: six empty groups give kit no worth");

        // Through reach: hold everything but DG-ST-FO-D1 and its major DG-ST-FO-D
        // (whose other requirement, D2, is held), so D1 is the only candidate and
        // the major's route is [D1, D]. D1's relief is its own kit plus a share of
        // the major's worth — and the major opens kit too (three rows), so the
        // share must grow with the kit weight. Measured as D1's relief with the
        // major OPEN less D1's relief with it HELD, for a fielding nation and for
        // one whose kit weight is 0: the difference is the kit flowing through reach.
        const int major_kit = kit_major >= 0 ? rows_of(kit_major, io::dg::effect_kind::unlock_kit) : 0;
        const research_ai_pick open_f = pick_with({ kit, kit_major }, 6, 100, nullptr);
        const research_ai_pick held_f = pick_with({ kit }, 6, 100, nullptr);
        const research_ai_pick open_n = pick_with({ kit, kit_major }, 0, 0, nullptr);
        const research_ai_pick held_n = pick_with({ kit }, 0, 0, nullptr);
        const std::int64_t share_f = open_f.relief_milli - held_f.relief_milli;
        const std::int64_t share_n = open_n.relief_milli - held_n.relief_milli;
        std::printf("     reach: D1 with DG-ST-FO-D open gains %lld milli-RP fielding 6 groups, %lld fielding none "
                    "(the major opens %d kit items)\n",
                    static_cast<long long>(share_f), static_cast<long long>(share_n), major_kit);
        check(major_kit > 0 && open_f.node == kit && open_f.candidates == 1 && open_n.node == kit
                  && share_n > 0 && share_f > share_n,
              "R6y an OPEN kit major lends its kit worth through reach: the route's trunk node DG-ST-FO-D1 gains more "
              "from it for a nation fielding units than for one with no kit weight");
    }
}

// ---------------------------------------------------------------------------
// R1 — accrual
// ---------------------------------------------------------------------------

void rows_r1()
{
    std::printf("\nR1 accrual: the research line pays what the queue owes; buildings and base are free\n");
    research_params p{};
    p.base_rp_per_nation = 0.0f;
    p.rp_per_research_credit = 12.0f;
    p.rp_per_research_credit_sqrt = 0.0f;
    p.rp_per_university = 100.0f;
    p.rp_per_institute = 50.0f;
    p.rp_per_cost_unit = 100.0f;

    fixture f = make_fixture(30000.0f);  // BL-1647: a tick spends a third; 30000 keeps the 1000 share
    const entity_id home_tile  = add_tile(f.w, f.body, f.nation);
    const entity_id other_tile = add_tile(f.w, f.body, f.other);
    // A completed University on the nation's ground, owned by the OTHER
    // nation's corp: a University counts where it STANDS.
    add_building(f.w, f.corp2, home_tile, building_type::university, 0, false);
    add_building(f.w, f.corp, home_tile, building_type::university, 3, false);  // under construction
    add_building(f.w, f.corp, home_tile, building_type::university, 0, true);   // decommissioned
    // An institute counts for its OWNER's home nation, wherever it stands.
    add_building(f.w, f.corp, other_tile, building_type::research_institute, 0, false);
    add_building(f.w, f.corp2, other_tile, building_type::research_institute, 0, false);
    add_building(f.w, f.corp2, other_tile, building_type::research_institute, 5, false);
    // BL-1274 GUARD: STAFFED only. No door makes an unstaffed University or institute
    // today (both staff at construction); one with no workforce counts nothing.
    add_building(f.w, f.corp, home_tile, building_type::university, 0, false, 0.0f);
    add_building(f.w, f.corp, other_tile, building_type::research_institute, 0, false, 0.0f);

    // Quarter 1, empty queues: no treasury moves; the buildings still accrue.
    world twin = f.w;
    std::vector<research_accrual> rows;
    advance_research(f.w, p, &rows);
    const research_accrual* a = row_for(rows, f.nation);
    const research_accrual* b = row_for(rows, f.other);
    check(a != nullptr && b != nullptr && rows.size() == 2, "R1a one row per nation");
    if (a == nullptr || b == nullptr) return;
    check(a->line_share > 999.0f && a->line_spend == 0.0f
              && f.w.nations.at(f.nation).treasury == 30000.0f,
          "R1b an EMPTY queue owes nothing: the line spends nothing, the treasury keeps its share");
    check(a->universities == 1 && a->institutes == 1 && b->universities == 0 && b->institutes == 1,
          "R1c STAFFED Universities count where they stand, institutes by owner's nation; building, torn-down or unstaffed count nothing");
    check(f.w.nation_tech.at(f.nation).pool_milli == milli(150.0)
              && f.w.nation_tech.at(f.other).pool_milli == milli(50.0),
          "R1d ...and they accrue RP with an empty queue, at no treasury cost");
    // The building card's figure (Ben, 2026-12-24): each building's own points, which sum to
    // what the accrual paid each nation (150 and 50, with no base here); 0 where one does not run.
    {
        double sum = 0.0;
        int    paying = 0;
        for (const auto& [bid, bc] : f.w.buildings)
        {
            (void)bc;
            const float pts = building_research_points(f.w, p, bid);
            sum += static_cast<double>(pts);
            paying += pts > 0.0f ? 1 : 0;
        }
        check(std::fabs(sum - 200.0) < 1e-3 && paying == 3
                  && research_points_per_building(f.w, p, f.nation, building_type::research_institute) == 50.0f
                  && research_points_per_building(f.w, p, f.nation, building_type::extraction_site) == 0.0f,
              "R1m each building's own points sum to the accrual, and one that is not running makes none");
    }

    // Quarter 2: queue the DG-PR-EX-A path (9 units = 900 RP under BL-1872's flat
    // tiers: T1 travel 1, A1 minor 2, A major 6). Owed 900 - pool 150 - free 150 =
    // 600 RP = 50 credits at 12 RP/credit, well under the 1000-credit share: the
    // line pays the bill, not the share.
    enqueue_node(f.w, f.nation, node("DG-PR-EX-A"));
    rows.clear();
    advance_research(f.w, p, &rows);
    a = row_for(rows, f.nation);
    std::printf("     quarter 2: share %.1f  owed %lld milli  spend %.3f  RP %lld milli  completed %d\n",
                a->line_share, static_cast<long long>(a->owed_milli), a->line_spend,
                static_cast<long long>(a->rp_milli), a->completed);
    check(std::fabs(a->line_spend - 50.0f) < 1e-3f
              && std::fabs(f.w.nations.at(f.nation).treasury - 29950.0f) < 1e-2f,
          "R1e the line pays min(share, what the queue owes): 50 of a 1000 share");
    check(a->completed == 3 && f.w.nation_tech.at(f.nation).pool_milli == 0
              && f.w.nation_tech.at(f.nation).held.test(static_cast<std::size_t>(node("DG-PR-EX-A"))),
          "R1f ...exactly enough: the three-node path completes with nothing left over");

    // A long queue on a poor nation: the share caps the spend.
    {
        fixture g = make_fixture(300.0f);  // a third of it: the 10-credit share
        enqueue_node(g.w, g.nation, node("DG-PR-EX-M"));
        std::vector<research_accrual> r2;
        advance_research(g.w, p, &r2);
        const research_accrual* ga = row_for(r2, g.nation);
        check(ga != nullptr && std::fabs(ga->line_spend - 10.0f) < 1e-4f
                  && ga->rp_milli == milli(120.0) && std::fabs(g.w.nations.at(g.nation).treasury - 290.0f) < 1e-4f,
              "R1g ...and a share smaller than the bill is spent whole (10 credits -> 120 RP)");
    }

    // The conversion's shape is a dial: base + linear + sqrt.
    {
        research_params q = p;
        q.base_rp_per_nation = 5.0f;
        q.rp_per_research_credit = 2.0f;
        q.rp_per_research_credit_sqrt = 30.0f;
        check(line_rp_milli(100.0f, q) == milli(2.0 * 100.0 + 30.0 * 10.0),
              "R1h the line converts credits by linear + sqrt terms");
        check(std::fabs(line_credits_for(milli(500.0), q) - 100.0) < 1e-6,
              "R1i ...and the inverse returns the credits that buy a given RP");
        fixture g = make_fixture(0.0f);
        std::vector<research_accrual> r3;
        advance_research(g.w, q, &r3);
        check(row_for(r3, g.nation)->rp_milli == milli(5.0) && g.w.nation_tech.at(g.nation).pool_milli == milli(5.0),
              "R1j the base accrues to every nation, empty queue and empty treasury alike");
    }

    // Nothing to research: the map stays empty and state_hash does not move.
    {
        fixture g = make_fixture();
        const std::uint64_t before = g.w.state_hash(0);
        advance_research(g.w, p);
        check(g.w.nation_tech.empty() && g.w.state_hash(0) == before
                  && g.w.nations.at(g.nation).treasury == 10000.0f,
              "R1k with no source of RP and no queue, no entry is created and the hash is unmoved");
    }

    // Deterministic: the twin, stepped identically, carries identical bits.
    advance_research(twin, p);
    enqueue_node(twin, f.nation, node("DG-PR-EX-A"));
    advance_research(twin, p);
    check(twin.state_hash(0) == f.w.state_hash(0)
              && twin.nation_tech.at(f.nation).pool_milli == f.w.nation_tech.at(f.nation).pool_milli,
          "R1l the same inputs accrue the same bits");
}

// ---------------------------------------------------------------------------
// R2 — the queue
// ---------------------------------------------------------------------------

std::string queue_ids(const std::vector<std::uint16_t>& q)
{
    std::string s;
    for (const std::uint16_t n : q)
    {
        if (!s.empty()) s += " ";
        s += io::dg::nodes[n].id;
    }
    return s;
}

void rows_r2()
{
    std::printf("\nR2 the queue\n");
    research_params p{};
    p.rp_per_cost_unit = 100.0f;

    {
        fixture f = make_fixture();
        const enqueue_result r = enqueue_node(f.w, f.nation, node("DG-PR-EX-A"));
        const auto& q = f.w.nation_tech[f.nation].queue;
        std::printf("     queue after enqueue(DG-PR-EX-A): %s\n", queue_ids(q).c_str());
        check(r == enqueue_result::queued && queue_ids(q) ==
                  "DG-PR-EX-T1 DG-PR-EX-A1 DG-PR-EX-A",
              "R2a requirements queue ahead, every AND group, in order");
        check(enqueue_node(f.w, f.nation, node("DG-PR-EX-A")) == enqueue_result::already_queued
                  && q.size() == 3,
              "R2b re-queuing a queued node changes nothing");
        check(enqueue_node(f.w, f.nation, node("DG-PR-EX-T3")) == enqueue_result::queued
                  && q.size() == 4 && io::dg::nodes[q.back()].id == std::string("DG-PR-EX-T3"),
              "R2c a requirement already queued is not queued twice");
        check(enqueue_node(f.w, null_entity, node("DG-PR-EX-A")) == enqueue_result::invalid
                  && enqueue_node(f.w, f.nation, io::dg::node_count) == enqueue_result::invalid,
              "R2d an unknown nation or node is refused");
    }

    {
        fixture f = make_fixture();
        const int ba = node("DG-NE-OR-Ba");
        const int bb = node("DG-NE-OR-Bb");
        const int m  = node("DG-NE-OR-M"); // requires [[Ba, Bb]]
        check(enqueue_node(f.w, f.nation, m) == enqueue_result::queued,
              "R2e a node with a choice group queues");
        const auto q = f.w.nation_tech[f.nation].queue;
        const bool has_ba = std::find(q.begin(), q.end(), ba) != q.end();
        const bool has_bb = std::find(q.begin(), q.end(), bb) != q.end();
        check(has_ba && !has_bb, "R2f ...through ONE member of the choice (equal cost: the earlier)");
        const world before = f.w;
        check(enqueue_node(f.w, f.nation, bb) == enqueue_result::refused_pair,
              "R2g a queue holding one side of a pair refuses the other");
        check(f.w.nation_tech[f.nation].queue == before.nation_tech.at(f.nation).queue
                  && f.w.state_hash(0) == before.state_hash(0),
              "R2h ...and the refusal mutates nothing");
        fixture g = make_fixture();
        g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(bb));
        check(enqueue_node(g.w, g.nation, ba) == enqueue_result::refused_pair
                  && g.w.nation_tech[g.nation].queue.empty(),
              "R2i a HELD pair side refuses the other, queue untouched");
        check(enqueue_node(g.w, g.nation, m) == enqueue_result::queued,
              "R2j a choice group satisfied by the held side queues without it");
    }

    {
        fixture f = make_fixture();
        // BL-1712: Travel II is merged into I, so the queue is T1, A1, then a third
        // entry for the remainder to wait on.
        enqueue_node(f.w, f.nation, node("DG-PR-EX-A1")); // T1 A1
        enqueue_node(f.w, f.nation, node("DG-NE-FR-T1"));
        nation_tech_state& st = f.w.nation_tech[f.nation];
        const std::int64_t fr = node_cost_milli(node("DG-NE-FR-T1"), p);
        st.pool_milli = node_cost_milli(node("DG-PR-EX-T1"), p) + node_cost_milli(node("DG-PR-EX-A1"), p)
                      + milli(50.0); // T1 and A1, and 50 over
        const int done = flow_research_queue(f.w, f.nation, p);
        check(done == 2 && st.held.test(static_cast<std::size_t>(node("DG-PR-EX-T1")))
                  && st.held.test(static_cast<std::size_t>(node("DG-PR-EX-A1"))),
              "R2k RP flow to the head; each node completes when its cost is met");
        check(st.pool_milli == milli(50.0) && st.queue.size() == 1 && fr > milli(50.0),
              "R2l the remainder stays with the next entry (Route Planning I waits with 50)");
        st.pool_milli += fr - milli(50.0);
        check(flow_research_queue(f.w, f.nation, p) == 1 && st.pool_milli == 0 && st.queue.empty(),
              "R2m ...and completes it once the remainder plus new RP cover its cost");
        // Small increments are not lost: 10,000 thousandths make ten RP exactly.
        nation_tech_state acc;
        for (int i = 0; i < 10000; ++i) acc.pool_milli += 1;
        check(acc.pool_milli == milli(10.0), "R2n a milli-RP pool loses no small increment");
    }

    {
        fixture f = make_fixture();
        const int q = node("DG-PR-EX-Q"); // requires A
        enqueue_node(f.w, f.nation, q);
        enqueue_node(f.w, f.nation, node("DG-PR-EX-T3"));
        nation_tech_state& st = f.w.nation_tech[f.nation];
        std::int64_t path = 0;
        for (const char* id : {"DG-PR-EX-T1", "DG-PR-EX-A1", "DG-PR-EX-A", "DG-PR-EX-T3"})
            path += node_cost_milli(node(id), p);
        st.pool_milli = path + node_cost_milli(q, p);
        check(!deed_met(f.w, f.nation, q), "R2o a deed with nothing recorded reads unmet");
        const int done = flow_research_queue(f.w, f.nation, p);
        check(done == 4 && st.held.test(static_cast<std::size_t>(node("DG-PR-EX-T3")))
                  && !st.held.test(static_cast<std::size_t>(q)),
              "R2p the deed-unmet quest is passed over: RP flow past it to T3");
        check(st.queue.size() == 1 && st.queue[0] == q && st.pool_milli == node_cost_milli(q, p),
              "R2q ...and it stays queued, its cost waiting in the pool");
    }
}

// ---------------------------------------------------------------------------
// R3 — the save seam on a fixture
// ---------------------------------------------------------------------------

bool round_trip(const world& src, world& dst)
{
    std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
    write_world_snapshot(src, ss);
    return read_world_snapshot(dst, ss);
}

void rows_r3()
{
    std::printf("\nR3 the save seam (fixture; save_roundtrip P5 runs it on a generated world)\n");
    fixture f = make_fixture();
    enqueue_node(f.w, f.nation, node("DG-NE-MK-A"));
    f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-ST-FO-T1")));
    f.w.nation_tech[f.nation].pool_milli = 12375;
    f.w.nation_tech[f.other].pool_milli  = 1; // one thousandth of an RP survives

    world back;
    const bool ok = round_trip(f.w, back);
    check(ok, "R3a a world carrying nation tech state reads back");
    bool same = ok && back.nation_tech.size() == f.w.nation_tech.size();
    if (same)
        for (const auto& [nid, st] : f.w.nation_tech)
        {
            const auto it = back.nation_tech.find(nid);
            same = same && it != back.nation_tech.end() && it->second.held == st.held
                && it->second.pool_milli == st.pool_milli && it->second.queue == st.queue;
        }
    check(same, "R3b held set, pool (milli-RP, the in-progress remainder) and queue, exactly");
    check(world_save_version >= 47u, "R3c at world_save_version 47 or later (48: BL-1296 state industry)");

    auto refused = [&](void (*corrupt)(world&, const fixture&), const char* what) {
        world bad = f.w;
        corrupt(bad, f);
        world dest = f.w;
        const std::uint64_t before = dest.state_hash(0);
        check(!round_trip(bad, dest) && dest.state_hash(0) == before, what);
    };
    refused([](world& w, const fixture& fx) {
                auto& q = w.nation_tech[fx.nation].queue;
                q.push_back(q.front());
            }, "R3d a duplicate queue entry refuses the stream, destination untouched");
    refused([](world& w, const fixture& fx) {
                auto& st = w.nation_tech[fx.nation];
                st.held.set(st.queue.front());
            }, "R3e a queued node already held refuses the stream");
    refused([](world& w, const fixture& fx) {
                auto& st = w.nation_tech[fx.nation];
                st.held.set(static_cast<std::size_t>(io::dg::find_node("DG-NE-OR-Ba")));
                st.queue.push_back(static_cast<std::uint16_t>(io::dg::find_node("DG-NE-OR-Bb")));
            }, "R3f both sides of a pick-one pair (one held, one queued) refuse the stream");
    refused([](world& w, const fixture& fx) { w.nation_tech[fx.other].pool_milli = -1; },
            "R3g a negative pool refuses the stream");
}

// ---------------------------------------------------------------------------
// ES — BL-1612 the Early Space tree is researchable (ERAS.md § Far-space technology)
// ---------------------------------------------------------------------------

/// The index of Early Space branch @p key in io::es::branches, or -1 (FAIL). Looked up by
/// key, so a branch the store adds (BL-1892: Orbital Assembly) shifts no assertion.
int es_branch(const char* key)
{
    for (int b = 0; b < io::es::branch_count; ++b)
        if (std::string_view(io::es::branches[static_cast<std::size_t>(b)].key) == key)
            return b;
    std::printf("  FAIL  unknown Early Space branch %s (store changed?)\n", key);
    ++g_failures;
    return -1;
}

int es_node(const char* id)
{
    const int n = io::es::find_node(id);
    if (n < 0)
    {
        std::printf("  FAIL  unknown Early Space node id %s (store changed?)\n", id);
        ++g_failures;
    }
    return n;
}

/// The gate's ground half on the fixture: a capital tile on the fixture's body, a
/// Launchpad of the nation's there (staffed or not), and a market on the body holding
/// @p propellant. Returns the pad and the market.
struct es_ground { entity_id tile = null_entity, pad = null_entity, market = null_entity; };

es_ground stage_ground(fixture& f, bool staffed, float propellant)
{
    es_ground g;
    g.tile = f.w.create_entity();
    tile_component t{};
    t.body = f.body;
    f.w.tiles[g.tile] = t;
    f.w.nations[f.nation].capital_tile = g.tile;
    g.pad = f.w.create_entity();
    building_component b{};
    b.tile = g.tile;
    b.type = building_type::launchpad;
    b.workforce_assigned = staffed ? 1.0f : 0.0f;
    f.w.buildings[g.pad] = b;
    f.w.nations[f.nation].state_assets.push_back(g.pad);
    g.market = f.w.create_entity();
    market_component m{};
    m.body = f.body;
    m.inventory[static_cast<std::size_t>(resource_type::propellant)] = propellant;
    f.w.markets[g.market] = m;
    return g;
}

void rows_es()
{
    std::printf("\nES the Early Space tree is researchable (BL-1612)\n");
    const research_params rp{};
    const int rocketry = node("DG-NE-MK-D");
    const int quest    = early_space_branch_key_node(0); // In-Situ Propellant's key
    const int major    = quest >= 0 ? io::dg::nodes[static_cast<std::size_t>(quest)].groups[0][0] : -1;
    const int root     = es_node("ES-PR-IP-T1");
    const int a1       = es_node("ES-PR-IP-A1"); // Remote Prospecting: T1 -> T2 -> A1
    const int t2       = es_node("ES-PR-IP-T2");
    std::printf("     PR-IP keyed by %s (requires %s); gate threshold %.1f propellant\n",
                quest >= 0 ? io::dg::nodes[static_cast<std::size_t>(quest)].id : "?",
                major >= 0 ? io::dg::nodes[static_cast<std::size_t>(major)].id : "?",
                static_cast<double>(rp.space_gate_min_propellant));

    // ES1 the gate, piece by piece.
    {
        fixture f = make_fixture();
        const bool none = !nation_meets_space_gate(f.w, f.nation, rp);
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(rocketry));
        const bool rocket_only = !nation_meets_space_gate(f.w, f.nation, rp);
        es_ground g = stage_ground(f, /*staffed=*/false, 5.0f);
        const bool unstaffed = !nation_meets_space_gate(f.w, f.nation, rp);
        f.w.buildings[g.pad].workforce_assigned = 0.5f;
        const bool met = nation_meets_space_gate(f.w, f.nation, rp);
        f.w.markets[g.market].inventory[static_cast<std::size_t>(resource_type::propellant)] = 0.5f;
        const bool dry = !nation_meets_space_gate(f.w, f.nation, rp);
        f.w.markets[g.market].inventory[static_cast<std::size_t>(resource_type::propellant)] = rp.space_gate_min_propellant;
        const bool at = nation_meets_space_gate(f.w, f.nation, rp);
        f.w.buildings[g.pad].ticks_remaining = 3; // under construction
        const bool building = !nation_meets_space_gate(f.w, f.nation, rp);
        f.w.buildings[g.pad].ticks_remaining = 0;
        // The pad on another body does not count.
        const entity_id far = f.w.create_entity();
        f.w.bodies[far] = body_component{};
        f.w.tiles[f.w.buildings[g.pad].tile].body = far;
        const bool off_body = !nation_meets_space_gate(f.w, f.nation, rp);
        check(none && rocket_only && unstaffed && met && dry && at && building && off_body,
              "ES1 the gate: Rocketry AND a completed staffed home Launchpad AND propellant >= the dial on a home market");
        check(!nation_meets_space_gate(f.w, f.other, rp), "ES1b ...and a nation with none of it never meets it");
    }

    // ES2 refused before the gate; ES3 refused with the gate met but the branch unkeyed.
    {
        fixture f = make_fixture();
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(major)); // keyed (stand-in)
        const std::uint64_t before = f.w.state_hash(0);
        const bool pre = enqueue_early_space_node(f.w, f.nation, root, rp) == enqueue_result::refused_locked
                      && f.w.state_hash(0) == before && f.w.nation_tech[f.nation].es_queue.empty()
                      && !early_space_node_available(f.w, f.nation, root, rp);
        check(pre, "ES2 before the gate an Early Space node is refused (refused_locked), nothing mutated, not available");

        fixture g = make_fixture();
        g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(rocketry));
        stage_ground(g, true, 5.0f);
        const bool gate = nation_meets_space_gate(g.w, g.nation, rp);
        const std::uint64_t h = g.w.state_hash(0);
        const bool unkeyed = !early_space_branch_keyed(g.w, g.nation, es_branch("PR-IP"))
                          && enqueue_early_space_node(g.w, g.nation, root, rp) == enqueue_result::refused_locked
                          && g.w.state_hash(0) == h && !early_space_node_available(g.w, g.nation, root, rp);
        check(gate && unkeyed, "ES3 gate met, branch not keyed: refused, nothing mutated");
        // Holding PR-IP's major keys PR-IP. Rocketry is itself First Cargo to Orbit's
        // major, so under the stand-in the gate's own Rocketry keys Interplanetary
        // Convoys (NE-IC); Space Force (ST-SF), keyed through Proven Readiness's
        // major, stays locked.
        g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(major));
        check(early_space_branch_keyed(g.w, g.nation, es_branch("PR-IP"))
                  && early_space_branch_keyed(g.w, g.nation, es_branch("NE-IC"))
                  && !early_space_branch_keyed(g.w, g.nation, es_branch("ST-SF"))
                  && enqueue_early_space_node(g.w, g.nation, es_node("ES-ST-SF-T1"), rp) == enqueue_result::refused_locked,
              "ES3b the stand-in keys a branch by its own quest's major only (Rocketry is NE-IC's); ST-SF stays locked");
    }

    // ES4-ES7 researched after: the gate met and the branch keyed (stand-in).
    {
        fixture f = make_fixture();
        auto& st0 = f.w.nation_tech[f.nation];
        st0.held.set(static_cast<std::size_t>(rocketry));
        st0.held.set(static_cast<std::size_t>(major));
        es_ground g = stage_ground(f, true, 5.0f);
        check(early_space_node_available(f.w, f.nation, root, rp) && !early_space_node_available(f.w, f.nation, a1, rp),
              "ES4 gate met + keyed: the branch root is available; a node with an unheld requirement is not");
        const bool q = enqueue_early_space_node(f.w, f.nation, a1, rp) == enqueue_result::queued;
        const auto& st = f.w.nation_tech[f.nation];
        const bool order = st.es_queue.size() == 3 && st.es_queue[0] == root && st.es_queue[1] == t2 && st.es_queue[2] == a1;
        check(q && order && st.queue.empty(), "ES4b queuing Remote Prospecting queues its requirements ahead, on the Early Space tail");
        check(enqueue_early_space_node(f.w, f.nation, t2, rp) == enqueue_result::already_queued,
              "ES4c a node already on the tail is not queued twice");

        const bool closed = !nation_has_mechanic(f.w, f.nation, space_keys::prospecting);
        // A Digitisation entry waiting on funding stands ahead and holds the pool.
        const int dg_head = node("DG-ST-FO-T1");
        enqueue_node(f.w, f.nation, dg_head);
        const std::int64_t es_cost = early_space_node_cost_milli(root, rp) + early_space_node_cost_milli(t2, rp)
                                   + early_space_node_cost_milli(a1, rp);
        f.w.nation_tech[f.nation].pool_milli = node_cost_milli(dg_head, rp) - 1;
        flow_research_queue(f.w, f.nation, rp);
        check(f.w.nation_tech[f.nation].es_held.none() && f.w.nation_tech[f.nation].es_queue.size() == 3,
              "ES5 one queue: a Digitisation entry waiting on funding holds the pool from the Early Space tail");

        // Gate lapses (the shelf runs dry): the tail is passed over, its RP stay in the pool.
        f.w.nation_tech[f.nation].pool_milli = node_cost_milli(dg_head, rp) + es_cost;
        f.w.markets[g.market].inventory[static_cast<std::size_t>(resource_type::propellant)] = 0.0f;
        flow_research_queue(f.w, f.nation, rp);
        const auto& s1 = f.w.nation_tech[f.nation];
        check(s1.held.test(static_cast<std::size_t>(dg_head)) && s1.es_held.none() && s1.es_queue.size() == 3
                  && s1.pool_milli == es_cost,
              "ES6 the gate lapsed: the Digitisation head completes, the Early Space tail is passed over, RP wait in the pool");

        f.w.markets[g.market].inventory[static_cast<std::size_t>(resource_type::propellant)] = 5.0f;
        const int done = flow_research_queue(f.w, f.nation, rp);
        const auto& s2 = f.w.nation_tech[f.nation];
        check(done == 3 && s2.es_held.test(static_cast<std::size_t>(a1)) && s2.es_queue.empty() && s2.pool_milli == 0,
              "ES7 researched after: the pool pays the tail in order, the remainder flowing on");
        check(closed && nation_has_mechanic(f.w, f.nation, space_keys::prospecting)
                  && !nation_has_mechanic(f.w, f.other, space_keys::prospecting)
                  && !nation_has_mechanic(f.w, f.nation, space_keys::base_founding),
              "ES7b the far-space key opens from the Early Space held set, for the holder and that node only");
        check(nation_holds_early_space(f.w, f.nation, a1) && !nation_holds_early_space(f.w, f.other, a1),
              "ES7c nation_holds_early_space reads the held set");

        // The accrual's line pays for the tail too: owed counts Early Space entries.
        fixture h = make_fixture();
        auto& hs = h.w.nation_tech[h.nation];
        hs.held.set(static_cast<std::size_t>(rocketry));
        hs.held.set(static_cast<std::size_t>(major));
        stage_ground(h, true, 5.0f);
        enqueue_early_space_node(h.w, h.nation, a1, rp);
        std::vector<research_accrual> rows;
        advance_research(h.w, rp, &rows);
        const research_accrual* r = row_for(rows, h.nation);
        check(r != nullptr && r->owed_milli == es_cost, "ES7d what the queue owes includes the Early Space tail");
    }

    // ES8 the save seam: round trip exact; ES9 a tampered tail refused.
    {
        fixture f = make_fixture();
        auto& st = f.w.nation_tech[f.nation];
        st.held.set(static_cast<std::size_t>(rocketry));
        st.es_held.set(static_cast<std::size_t>(root));
        st.es_held.set(static_cast<std::size_t>(io::es::node_count - 1));
        st.es_queue = { static_cast<std::uint16_t>(t2), static_cast<std::uint16_t>(a1) };
        f.w.nation_tech[f.other].pool_milli = 7; // an entry with no Early Space progress

        world back;
        const bool ok = round_trip(f.w, back);
        bool same = ok && back.nation_tech.size() == f.w.nation_tech.size();
        if (same)
            for (const auto& [nid, s] : f.w.nation_tech)
            {
                const auto it = back.nation_tech.find(nid);
                same = same && it != back.nation_tech.end() && it->second.es_held == s.es_held
                    && it->second.es_queue == s.es_queue && it->second.held == s.held;
            }
        check(ok && same && back.state_hash(0) == f.w.state_hash(0),
              "ES8 the Early Space held set and queue round-trip exactly, equal hash");
        std::stringstream b82(std::ios::in | std::ios::out | std::ios::binary);
        write_world_snapshot(f.w, b82);
        const std::string bytes = b82.str();
        std::ostringstream o81(std::ios::binary);
        write_world_snapshot_pre_early_space(f.w, o81);
        const std::string s81 = o81.str();
        world old;
        std::stringstream in81(s81, std::ios::in | std::ios::binary);
        const bool ok81 = read_world_snapshot(old, in81);
        check(world_save_version >= k_world_save_version_space_nodes
                  && s81.size() + world_save_space_tail_bytes_after(k_world_save_version_research_books, f.w) /* the space merge: a v89 stream carries no space section */ + world_save_era_goods_bytes(f.w) /* BL-1891 (v113) */ == bytes.size()
                  && ok81 && old.nation_tech.at(f.nation).es_empty(),
              "ES8b the pre-Early-Space writer (v89 since the space merge) is today less every space section, and reads as no Early Space progress");

        // A world with NO Early Space progress: the section is its 4-byte count only,
        // and the hash is the Digitisation-only fold (no Early Space tag folded).
        fixture e = make_fixture();
        e.w.nation_tech[e.nation].held.set(static_cast<std::size_t>(rocketry));
        const std::uint64_t h0 = e.w.state_hash(0);
        e.w.nation_tech[e.nation].es_held.set(static_cast<std::size_t>(root));
        const std::uint64_t h1 = e.w.state_hash(0);
        e.w.nation_tech[e.nation].es_held.reset();
        check(world_save_early_space_section_bytes(e.w) == 4 && h1 != h0 && e.w.state_hash(0) == h0,
              "ES8c Early Space progress moves the hash; none leaves a 4-byte empty section and the Digitisation-only hash");

        auto refused = [&](void (*corrupt)(world&, const fixture&), const char* what) {
            world bad = f.w;
            corrupt(bad, f);
            world dest = f.w;
            const std::uint64_t before = dest.state_hash(0);
            check(!round_trip(bad, dest) && dest.state_hash(0) == before, what);
        };
        refused([](world& w, const fixture& fx) {
                    auto& q = w.nation_tech[fx.nation].es_queue;
                    q.push_back(q.front());
                }, "ES9a a duplicate Early Space queue entry refuses the stream, destination untouched");
        refused([](world& w, const fixture& fx) {
                    auto& s = w.nation_tech[fx.nation];
                    s.es_held.set(s.es_queue.front());
                }, "ES9b a queued Early Space node already held refuses the stream");
        refused([](world& w, const fixture& fx) {
                    w.nation_tech[fx.nation].es_queue.push_back(static_cast<std::uint16_t>(io::es::node_count));
                }, "ES9c a queued index outside the Early Space tree refuses the stream");

        // Byte tampers on the tail itself. The section: count 0, then record 0 at 4 as
        // (id 4, node count 8, held words 12...).
        const std::size_t sec = bytes.size() - world_save_early_space_section_bytes(f.w) - (world_save_space_node_section_bytes(f.w) + (world_save_space_unit_section_bytes(f.w) + (world_save_space_battle_section_bytes(f.w) + (world_save_prospecting_section_bytes(f.w) + (world_save_space_convoy_section_bytes(f.w) + (world_save_debris_section_bytes(f.w) + (world_save_space_bombard_section_bytes(f.w) + (world_save_offworld_base_section_bytes(f.w) + (world_save_space_firsts_section_bytes(f.w) + world_save_transit_origin_section_bytes(f.w) + world_save_launch_boost_section_bytes(f.w) + world_save_province_names_section_bytes(f.w) /* BL-1708 (v98) */ + world_save_unit_stocks_section_bytes(f.w) /* BL-1678 (v100) */ + (world_save_army_group_section_bytes(f.w) + (world_save_class_sized_section_bytes(f.w) + world_save_sub_unit_section_bytes(f.w) /* BL-1749 (v103) */) /* BL-1748 (v102) */) /* BL-1737 (v101) */ + (world_save_build_queue_section_bytes(f.w) + world_save_space_books_section_bytes(f.w) /* BL-1802 (v107) */ + world_save_province_prospects_section_bytes(f.w) /* BL-1798 (v108) */ + world_save_design_labels_section_bytes(f.w) /* BL-1819 (v109) */ + (world_save_space_raises_section_bytes(f.w) + (world_save_migration_carry_section_bytes(f.w) + (world_save_carve_pricing_section_bytes(f.w) + (world_save_seats_section_bytes(f.w) + (world_save_rival_held_section_bytes(f.w) + world_save_qualification_score_section_bytes(f.w) /* BL-1885 (v121) */ + world_save_rockets_section_bytes(f.w) /* BL-1920 (v122) */) /* BL-1880 (v119) */) /* BL-1899 (v117) */) /* BL-1841 (v112) */) /* BL-1840 (v111) */) /* BL-1828 (v110) */) /* the build queue (v105) */)))))))));
        auto tampered = [&](std::size_t off, std::uint32_t v) {
            std::string tb = bytes;
            std::memcpy(&tb[off], &v, 4);
            std::stringstream ts(tb, std::ios::in | std::ios::binary);
            world vv;
            vv.current_econ_tick = 77;
            return !read_world_snapshot(vv, ts) && vv.current_econ_tick == 77;
        };
        check(tampered(sec + 8, static_cast<std::uint32_t>(io::es::node_count + 1)),
              "ES9d a held set wider than this build's tree refuses the stream");
        check(tampered(sec + 8, 50u), "ES9e a held bit past the written node count refuses the stream");
        check(tampered(sec + 4, 0x7FFFFFF0u), "ES9f a record naming no nation_tech entry refuses the stream");
        check(tampered(sec, 9u), "ES9g a count past the nation_tech map refuses the stream");
    }
}

// ---------------------------------------------------------------------------
// T1/T2 — tech-effects-wired (BL-1274): the effect audit and the lever rows
// ---------------------------------------------------------------------------

const char* reading_name(effect_reading r)
{
    switch (r)
    {
        case effect_reading::read:     return "read";
        case effect_reading::unread:   return "unread";
        case effect_reading::invalid:  return "INVALID";
    }
    return "?";
}

const char* kind_name(io::dg::effect_kind k)
{
    switch (k)
    {
        case io::dg::effect_kind::modifier:         return "modifier";
        case io::dg::effect_kind::unlock_recipe:    return "unlock_recipe";
        case io::dg::effect_kind::unlock_structure: return "unlock_structure";
        case io::dg::effect_kind::mechanic:         return "mechanic";
        case io::dg::effect_kind::unread:           return "unread";
        case io::dg::effect_kind::unlock_kit:       return "unlock_kit"; // BL-1436
    }
    return "?";
}

/// T1 — R1: every node carries >= 1 effect; the store's rows (via the generated
/// header; gen_tech_tree_table.js --check holds store == header) agree with the
/// code's declaration (classify_effect, declared_unread_systems).
void rows_t1(const recipe_registry& reg)
{
    std::printf("\nT1 the effect audit (R1): store == header == the code's declaration\n");
    bool every_node = true, contiguous = true;
    std::uint16_t expect = 0;
    for (const io::dg::node& n : io::dg::nodes)
    {
        every_node = every_node && n.effect_end > n.effect_begin;
        contiguous = contiguous && n.effect_begin == expect;
        expect = n.effect_end;
    }
    contiguous = contiguous && expect == io::dg::effect_count;
    check(every_node, "T1a every node carries at least one machine effect");
    check(contiguous, "T1b the node slices tile the effect table exactly");

    std::map<std::string, int> tally;
    std::map<std::string, int> waits;
    int invalid = 0, kind_mismatch = 0;
    for (const io::dg::effect& e : io::dg::effects)
    {
        const effect_reading r = classify_effect(e, &reg);
        ++tally[std::string(kind_name(e.kind)) + " -> " + reading_name(r)];
        if (r == effect_reading::invalid)
        {
            ++invalid;
            std::printf("     INVALID  %s  %s %s %s %s\n", io::dg::nodes[static_cast<std::size_t>(e.node)].id,
                        kind_name(e.kind), e.subject, e.scope, e.target[0] ? e.target : e.waits_on);
        }
        // The store's KIND must say what the code does: an unread row is
        // unread and every other row is read — two states, no third.
        const bool store_unread = e.kind == io::dg::effect_kind::unread;
        if (r != effect_reading::invalid && store_unread != (r == effect_reading::unread))
            ++kind_mismatch;
        if (store_unread) ++waits[e.waits_on];
    }
    for (const io::dg::node& n : io::dg::nodes)
        if (n.deed_waits_on[0] != '\0') ++waits[n.deed_waits_on];
    for (const io::es::node& n : io::es::nodes) // the next age's deeds wait on systems too (BL-1968)
        if (n.deed_waits_on[0] != '\0') ++waits[n.deed_waits_on];
    for (const auto& [k, c] : tally) std::printf("     %-34s %3d rows\n", k.c_str(), c);
    check(invalid == 0, "T1c every effect row is read or declared unread (none INVALID)");
    check(kind_mismatch == 0, "T1d the store's kind agrees with the code: unread rows unread, the rest read");

    // The declared-unread list and the store's waits_on set are the same set.
    const auto& declared = declared_unread_systems();
    int undeclared = 0, unused = 0;
    for (const auto& [sys, c] : waits)
        if (std::find(declared.begin(), declared.end(), std::string_view(sys)) == declared.end())
        {
            ++undeclared;
            std::printf("     waits_on not declared in code: %s\n", sys.c_str());
        }
    for (const std::string_view d : declared)
        if (waits.find(std::string(d)) == waits.end())
        {
            ++unused;
            std::printf("     declared in code, waited on by nothing: %.*s\n", static_cast<int>(d.size()), d.data());
        }
    check(undeclared == 0 && unused == 0,
          "T1e the code's declared-unread systems are exactly the systems the store waits on");

    // Placeholders and quests.
    bool placeholders = true, quests = true;
    int  quests_n = 0, deeds_open = 0;
    for (std::size_t i = 0; i < io::dg::nodes.size(); ++i)
    {
        const io::dg::node& n = io::dg::nodes[i];
        if (n.is_placeholder)
            placeholders = placeholders && n.effect_end - n.effect_begin == 1
                        && io::dg::effects[n.effect_begin].kind == io::dg::effect_kind::unread
                        && std::string_view(io::dg::effects[n.effect_begin].waits_on) == n.placeholder;
        if (n.is_quest)
        {
            ++quests_n;
            const bool read = !deed_progress_of(world{}, null_entity, static_cast<int>(i)).empty();
            quests = quests && read && n.deed_waits_on[0] == '\0'; // BL-1968: every deed is read
            deeds_open += read ? 1 : 0;
        }
    }
    check(placeholders, "T1f every placeholder carries one unread effect waiting on its system");
    check(quests && quests_n == 5, "T1g the tree carries five quests (Ben, 2026-12-28), and every deed is read off the record (BL-1968)");
    std::printf("     quests whose deed can complete today: %d of %d\n", deeds_open, quests_n);
}

/// A target that a modifier row's scope matches, for the lever rows.
effect_target target_for(const io::dg::effect& e)
{
    effect_target t;
    const std::string_view s = e.scope;
    auto after = [&](std::string_view p) { return s.substr(p.size()); };
    if (s.rfind("resource:", 0) == 0)
    {
        bool ok = false;
        t.resource = static_cast<int>(resource_names::resource_from_name(std::string(after("resource:")), ok));
    }
    else if (s.rfind("group:", 0) == 0) t.group = after("group:");
    else if (s.rfind("recipe:", 0) == 0) t.recipe = after("recipe:");
    else if (s.rfind("site:", 0) == 0) t.site = after("site:");
    else if (s == "building:university") { t.building = building_type::university; t.scoped_only = true; }
    return t;
}

/// T2 — R2: each read effect moves its lever, for the holding nation's corps
/// and not another nation's.
void rows_t2(const recipe_registry& reg)
{
    std::printf("\nT2 the lever rows (R2): holding the node moves its lever for its nation only\n");

    // (a) Every READ modifier row, through nation_scalar, the hook every read
    // site calls: nation A holds the node, nation B does not.
    {
        int rows = 0, moved = 0, leaked = 0, wrong = 0;
        for (std::size_t k = 0; k < io::dg::effects.size(); ++k)
        {
            const io::dg::effect& e = io::dg::effects[k];
            if (e.kind != io::dg::effect_kind::modifier || classify_effect(e, &reg) != effect_reading::read)
                continue;
            modifier_subject subj = modifier_subject::extraction_rate;
            {
                const std::string_view s = e.subject;
                subj = s == "processing_yield" ? modifier_subject::processing_yield
                     : s == "processing_rate" ? modifier_subject::processing_rate
                     : s == "market_pull" ? modifier_subject::market_pull
                     : s == "logistics_cost" ? modifier_subject::logistics_cost
                     : s == "national_research" ? modifier_subject::national_research
                     : s == "alarm_toward" ? modifier_subject::alarm_toward // BL-1432
                     : s == "alarm_tell" ? modifier_subject::alarm_tell
                     : s == "alarm_decay" ? modifier_subject::alarm_decay
                     : s == "province_ceiling" ? modifier_subject::province_ceiling // BL-1733
                     : s == "province_ceiling_infrastructure" ? modifier_subject::province_ceiling_infrastructure
                     : s == "discontent" ? modifier_subject::discontent // BL-1966
                     : s == "unit_strength" ? modifier_subject::unit_strength
                     : s == "land_unit_strength" ? modifier_subject::land_unit_strength
                     : s == "unit_attack_strength" ? modifier_subject::unit_attack_strength
                     : s == "ship_strength" ? modifier_subject::ship_strength
                     : s == "marketplace_trade_points" ? modifier_subject::marketplace_trade_points
                     : s == "power_draw" ? modifier_subject::power_draw
                     : s == "tax_yield" ? modifier_subject::tax_yield
                     : s == "launch_propellant" ? modifier_subject::launch_propellant // BL-1968
                     : s == "muster_time" ? modifier_subject::muster_time
                     : modifier_subject::extraction_rate;
            }
            fixture f = make_fixture();
            f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(e.node));
            const effect_target t = target_for(e);
            const float base = 100.0f;
            // Expected: the node's own rows of this subject that match, in order.
            float expect = base;
            const io::dg::node& n = io::dg::nodes[static_cast<std::size_t>(e.node)];
            for (std::uint16_t j = n.effect_begin; j < n.effect_end; ++j)
            {
                const io::dg::effect& o = io::dg::effects[j];
                if (o.kind != io::dg::effect_kind::modifier || std::string_view(o.subject) != e.subject) continue;
                const bool match = std::string_view(o.scope) == e.scope
                                || (std::string_view(o.scope) == "all" && !t.scoped_only);
                if (!match) continue;
                scalar_modifier m;
                m.op        = o.op == io::dg::effect_op::add ? modifier_op::add : modifier_op::multiply;
                m.magnitude = o.value;
                expect = apply_scalar_modifier(expect, m);
            }
            const float a = nation_scalar(f.w, f.nation, subj, t, base);
            const float b = nation_scalar(f.w, f.other, subj, t, base);
            ++rows;
            if (a != base) ++moved;
            if (b != base) ++leaked;
            if (a != expect)
            {
                ++wrong;
                std::printf("     %s %s %s: %.6f expected %.6f\n", n.id, e.subject, e.scope, a, expect);
            }
        }
        std::printf("     %d read modifier rows: %d moved for the holder, %d leaked to the other nation, %d off\n",
                    rows, moved, leaked, wrong);
        check(rows > 0 && moved == rows && wrong == 0, "T2a every read modifier row moves its scalar by exactly its value for the holder");
        check(leaked == 0, "T2b ...and not for a nation that does not hold it");
    }

    // (b) Extraction through its real read site, extraction_nominal.
    {
        fixture f = make_fixture();
        const entity_id t1 = add_tile(f.w, f.body, f.nation);
        f.w.tiles[t1].resource_deposit[static_cast<std::size_t>(resource_type::petroleum)] = 50.0f;
        building_component site{};
        site.tile               = t1;
        site.type               = building_type::extraction_site;
        site.target_resource    = resource_type::petroleum;
        site.workforce_assigned = 0.5f;
        const float before_a = extraction_nominal(f.w, reg, site, 1.0f, f.corp);
        const float before_b = extraction_nominal(f.w, reg, site, 1.0f, f.corp2);
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-PR-EX-A"))); // Oil Platforms +10% (BL-1712: Drill-Bit Metallurgy merged in)
        const float after_a = extraction_nominal(f.w, reg, site, 1.0f, f.corp);
        const float after_b = extraction_nominal(f.w, reg, site, 1.0f, f.corp2);
        std::printf("     petroleum site: holder %.4f -> %.4f, other nation %.4f -> %.4f\n",
                    before_a, after_a, before_b, after_b);
        check(before_a > 0.0f && after_a == before_a * 1.1f && after_b == before_b,
              "T2c Offshore Drilling: an Oil Platform of the holder's corp draws x1.10; the other nation's draws the same");
        site.target_resource = resource_type::coal;
        f.w.tiles[t1].resource_deposit[static_cast<std::size_t>(resource_type::coal)] = 50.0f;
        check(extraction_nominal(f.w, reg, site, 1.0f, f.corp) == extraction_nominal(f.w, reg, site, 1.0f, f.corp2),
              "T2d ...and a coal Mine, outside its scope, is untouched");
    }

    // (c) Research through advance_research: the national share and the University term.
    {
        research_params p{};
        p.base_rp_per_nation          = 100.0f;
        p.rp_per_research_credit      = 0.0f;
        p.rp_per_research_credit_sqrt = 0.0f;
        p.rp_per_university           = 100.0f;
        fixture f = make_fixture(0.0f);
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-NE-MK-B")));  // national research +10%
        std::vector<research_accrual> rows;
        advance_research(f.w, p, &rows);
        const research_accrual* a = row_for(rows, f.nation);
        const research_accrual* b = row_for(rows, f.other);
        check(a && b && a->multiplier == 1.10f && a->rp_milli == milli(110.0)
                  && b->multiplier == 1.0f && b->rp_milli == milli(100.0),
              "T2e national research: Packet Networks +10% scales the holder's RP x1.10; the other nation's stays x1");

        fixture g = make_fixture(0.0f);
        const entity_id home = add_tile(g.w, g.body, g.nation);
        const entity_id away = add_tile(g.w, g.body, g.other);
        add_building(g.w, g.corp, home, building_type::university, 0, false);
        add_building(g.w, g.corp2, away, building_type::university, 0, false);
        g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(node("DG-NE-MK-B"))); // national research +10%
        rows.clear();
        advance_research(g.w, p, &rows);
        a = row_for(rows, g.nation);
        b = row_for(rows, g.other);
        std::printf("     University term: holder %lld milli, other %lld milli\n",
                    static_cast<long long>(a ? a->rp_milli : -1), static_cast<long long>(b ? b->rp_milli : -1));
        check(a && b && a->rp_milli == milli((100.0 + 100.0) * 1.10) && b->rp_milli == milli(200.0),
              "T2f the national share scales the holder's University term too, x1.10 on the total; the other nation's x1");
    }

    // (d) Farms are the Farm (BL-1274 review #5): Green Revolution moves a Farm's
    // draw, not a Fishing Wharf's, though both draw produce.
    {
        fixture f = make_fixture();
        const entity_id t1 = add_tile(f.w, f.body, f.nation);
        f.w.tiles[t1].resource_deposit[static_cast<std::size_t>(resource_type::agricultural_produce)] = 50.0f;
        building_component farm{};
        farm.tile               = t1;
        farm.type               = building_type::extraction_site;
        farm.target_resource    = resource_type::agricultural_produce;
        farm.workforce_assigned = 0.5f;
        const float before = extraction_nominal(f.w, reg, farm, 1.0f, f.corp);
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-PR-EX-C"))); // Farms +10% (BL-1712: Hybrid Seed merged in)
        const float after = extraction_nominal(f.w, reg, farm, 1.0f, f.corp);
        check(before > 0.0f && after == before * 1.1f
                  && extraction_nominal(f.w, reg, farm, 1.0f, f.corp2) == before,
              "T2g Green Revolution: a Farm (produce from a deposit) of the holder's corp draws x1.10; the other nation's the same");
        effect_target wharf;
        wharf.resource = static_cast<int>(resource_type::agricultural_produce);
        wharf.site     = extraction_site_name(resource_type::agricultural_produce, /*depositless=*/true);
        check(wharf.site == "fishing_wharf"
                  && nation_scalar(f.w, f.nation, modifier_subject::extraction_rate, wharf, 100.0f) == 100.0f,
              "T2h ...and a Fishing Wharf drawing the same good is not a Farm: untouched");
    }

    // (e) Processing through its real read sites, processing_throughput into
    // credit_processing_outputs: a propellant run of the holder's corp credits x1.1 (Propellant Synthesis),
    // the other nation's corp the base, on both routes.
    {
        fixture f = make_fixture();
        bool routes = true, moved = true, other = true;
        for (const char* name : { "propellant_atmospheric", "propellant_electrolysis" })
        {
            const recipe* rc = reg.get_recipe(reg.recipe_id(name));
            if (rc == nullptr) { routes = false; continue; }
            // BL-1265: outputs land on a market's shelf (world::land_goods).
            // Propellant is neither a grid good nor capped, so the market is
            // never looked up — a bare entity id stands for the shelf.
            world w0 = f.w;
            const entity_id mkt = w0.create_entity();
            const float q0 = credit_processing_outputs(w0, reg, f.corp, mkt, *rc, 2.0f * processing_throughput(w0, f.corp, *rc));
            world w1 = f.w;
            w1.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-PR-EN-C")));
            const float q1 = credit_processing_outputs(w1, reg, f.corp, mkt, *rc, 2.0f * processing_throughput(w1, f.corp, *rc));
            const float q2 = credit_processing_outputs(w1, reg, f.corp2, mkt, *rc, 2.0f * processing_throughput(w1, f.corp2, *rc));
            const std::size_t pr = static_cast<std::size_t>(resource_type::propellant);
            const float base = w0.landed(f.corp, mkt, pr);
            const float held = w1.landed(f.corp, mkt, pr);
            const float oth  = w1.landed(f.corp2, mkt, pr);
            std::printf("     %s: base %.4f  holder %.4f  other nation %.4f (propellant landed)\n",
                        name, base, held, oth);
            moved = moved && base > 0.0f && std::fabs(held - base * 1.1f) < 1e-5f && q1 > q0;
            other = other && oth == base && q2 == q0;
        }
        check(routes, "T2i both propellant routes exist in the registry, and stay open to every corp");
        check(moved, "T2j Propellant Synthesis: a run of the holder's corp runs x1.10 the batches, on both routes");
        check(other, "T2k ...and the other nation's corp is credited the base");
        bool open = true;
        for (const char* name : { "propellant_atmospheric", "propellant_electrolysis" })
            open = open && recipe_unlocked(f.w, reg, f.corp, reg.recipe_id(name))
                        && recipe_unlocked(f.w, reg, f.corp2, reg.recipe_id(name));
        bool all_types = true;
        for (std::uint8_t ty = 0; ty < building_type_count; ++ty)
        {
            // BL-1582: the Astronaut Training Centre is gated by a MECHANIC key
            // (SPACE_ASSETS.md § Astronauts), not a structure unlock; checked below.
            if (static_cast<building_type>(ty) == building_type::astronaut_training_centre)
                continue;
            // BL-1599: the Orbital Defence Battery is gated by its mechanic key alike.
            if (static_cast<building_type>(ty) == building_type::orbital_defence_battery)
                continue;
            all_types = all_types && structure_unlocked(f.w, f.corp2, static_cast<building_type>(ty));
        }
        check(open && all_types, "T2l no node names propellant or a structure: propellant and every other building type open to every nation");
        check(structure_unlocked(f.w, f.corp2, building_type::astronaut_training_centre)
                  == nation_has_mechanic(f.w, owner_home_nation(f.w, f.corp2), space_keys::astronaut_training),
              "T2l2 the Astronaut Training Centre opens exactly with its mechanic key");
        check(structure_unlocked(f.w, f.corp2, building_type::orbital_defence_battery)
                  == nation_has_mechanic(f.w, owner_home_nation(f.w, f.corp2), space_keys::orbital_defence_battery),
              "T2l3 the Orbital Defence Battery opens exactly with its mechanic key (BL-1599)");
    }

    // (e2) Wind Power (Ben, 2026-11-05): the one recipe a node opens. Closed to both
    // nations, open to the holder alone once held, and the recipe takes no input.
    {
        fixture f = make_fixture();
        const std::uint16_t wind = reg.recipe_id("wind_turbine");
        const recipe* rc = reg.get_recipe(wind);
        bool no_input = rc != nullptr && rc->outputs[static_cast<std::size_t>(resource_type::power)] > 0.0f;
        if (rc != nullptr)
            for (std::size_t r = 0; r < resource_count; ++r)
                no_input = no_input && rc->inputs[r] == 0.0f;
        check(no_input, "T2w the wind turbine makes power from no input");
        const bool closed = !recipe_unlocked(f.w, reg, f.corp, wind) && !recipe_unlocked(f.w, reg, f.corp2, wind);
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-PR-EN-W")));
        check(closed && recipe_unlocked(f.w, reg, f.corp, wind) && !recipe_unlocked(f.w, reg, f.corp2, wind),
              "T2x Wind Power opens the wind turbine to the nation that holds it, and to no other");
        // The two lists differ by exactly what the tree opens: what the tree names is
        // what recipes.lua authors, so the two cannot drift apart.
        const int generation_n = reg.recipe_count(building_type::processing_facility);
        const int play_n       = reg.play_recipe_count(building_type::processing_facility);
        bool on_generation_list = false;
        for (int i = 0; i < generation_n; ++i)
            on_generation_list = on_generation_list
                || reg.recipe_at(building_type::processing_facility, i).research_opened;
        std::vector<std::string> flagged;
        for (int i = 0; i < play_n; ++i)
        {
            const recipe& rc = reg.play_recipe_at(building_type::processing_facility, i);
            if (rc.research_opened)
                flagged.push_back(rc.name);
        }
        // As SETS (BL-1891): the tree names its unlocks in node order and recipes.lua in
        // authored order, and the claim is which recipes, not in what order.
        std::vector<std::string> named = research_opened_recipes();
        // An extraction method is a site's, never a works' (BL-1867): it is on neither list.
        std::vector<std::string> site_methods;
        std::erase_if(named, [&](const std::string& n) {
            const recipe* rc = reg.get_recipe(reg.recipe_id(n));
            if (rc == nullptr || !rc->extraction)
                return false;
            site_methods.push_back(n);
            return true;
        });
        check(site_methods == std::vector<std::string>{"extraction_mechanised"},
              "T2y2 the tree opens exactly one extraction method, and no works may run it");
        std::sort(named.begin(), named.end());
        std::sort(flagged.begin(), flagged.end());
        check(!on_generation_list && play_n == generation_n + static_cast<int>(flagged.size())
                  && flagged == named,
              "T2y the play list is generation's plus exactly the recipes the tree opens");
    }

    // (e3) GK - the goods a list names (Ben, 2026-12-13: hide goods not yet unlocked).
    {
        fixture f = make_fixture();
        const auto idx = [](resource_type r) { return static_cast<std::size_t>(r); };
        const std::bitset<resource_count> all = goods_known_to(f.w, reg, null_entity);
        std::size_t retired = 0;
        bool        clean   = true;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            retired += is_retired_good(r) ? 1u : 0u;
            clean = clean && all.test(r) != is_retired_good(r);
        }
        check(clean && retired == 11, "GK1 a spectator knows every good but the eleven retired ones");
        const std::bitset<resource_count> start = goods_known_to(f.w, reg, f.corp);
        check(start.test(idx(resource_type::iron_ore)) && start.test(idx(resource_type::batteries))
                  && !start.test(idx(resource_type::intelligence)) && !start.test(idx(resource_type::solar_panels))
                  && !start.test(idx(resource_type::antimatter))
                  && !start.test(idx(resource_type::construction_capacity))
                  && !start.test(idx(resource_type::cloth)) && !start.test(idx(resource_type::tools)),
              "GK2 at the start a nation knows ground goods and lead-acid batteries, not intelligence, solar panels or antimatter");
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-PR-EN-W")));
        check(goods_known_to(f.w, reg, f.corp).test(idx(resource_type::solar_panels))
                  && !goods_known_to(f.w, reg, f.corp2).test(idx(resource_type::solar_panels)),
              "GK3 Wind Power makes solar panels known to its holder, and to no other");
        const entity_id mid = f.w.create_entity();
        market_component mk{};
        mk.inventory[idx(resource_type::intelligence)] = 5.0f;
        f.w.markets[mid] = mk;
        check(goods_known_to(f.w, reg, f.corp2).test(idx(resource_type::intelligence)),
              "GK4 a good some market holds is known to a nation that cannot make it");
        // Ben, 2026-12-24 (RESOURCES.md § Retired goods): off every list and off the market,
        // even with stock on a shelf, and a live good's price is untouched.
        {
            market_component& m = f.w.markets.at(mid);
            m.inventory[idx(resource_type::cloth)] = 5.0f;
            m.base_price.fill(2.0f);
            m.price.fill(3.0f);
            f.w.carve_pricing.base_price.fill(2.0f);
            unprice_retired_goods(f.w);
            bool ok = !goods_known_to(f.w, reg, f.corp2).test(idx(resource_type::cloth));
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                const bool out = is_retired_good(r);
                ok = ok && m.base_price[r] == (out ? 0.0f : 2.0f) && m.price[r] == (out ? 0.0f : 3.0f)
                     && f.w.carve_pricing.base_price[r] == (out ? 0.0f : 2.0f);
            }
            check(ok, "GK5 a retired good is unlisted and unpriced at every market and in the carve's template");
        }
    }

    // (f) Rocketry gates launch: the space_dispatch mechanic.
    {
        fixture f = make_fixture();
        const bool closed = !nation_mechanic(f.w, f.nation, "space_dispatch")
                         && !nation_mechanic(f.w, f.other, "space_dispatch");
        f.w.nation_tech[f.nation].held.set(static_cast<std::size_t>(node("DG-NE-MK-D")));
        const bool holder = nation_mechanic(f.w, f.nation, "space_dispatch");
        const bool other  = !nation_mechanic(f.w, f.other, "space_dispatch");
        check(closed && holder && other,
              "T2m Rocketry: space_dispatch is closed to every nation at the start, open to its holder only");
        check(nation_mechanic(f.w, f.nation, "no_such_mechanic"), "T2n a mechanic no node names is open");
    }

    // (g) BL-1592 / BL-1607: the space keys (space_tech_keys.hpp) through nation_has_mechanic.
    {
        fixture f = make_fixture();
        // Every near-space key: closed at the start, open to the holder of its one node only.
        int near_ok = 0, near_n = 0;
        for (const std::string_view key : space_keys::near_space)
        {
            ++near_n;
            int carrier = -1, carriers = 0;
            for (int i = 0; i < io::dg::node_count; ++i)
                if (node_has_mechanic(i, key)) { carrier = i; ++carriers; }
            if (carriers != 1)
            {
                std::printf("     near-space key %.*s sits on %d nodes\n", static_cast<int>(key.size()), key.data(), carriers);
                continue;
            }
            fixture g = make_fixture();
            const bool closed = !nation_has_mechanic(g.w, g.nation, key) && !nation_has_mechanic(g.w, g.other, key);
            g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(carrier));
            const bool open = nation_has_mechanic(g.w, g.nation, key) && !nation_has_mechanic(g.w, g.other, key);
            near_ok += closed && open ? 1 : 0;
        }
        check(near_n > 0 && near_ok == near_n,
              "SK1 every near-space key sits on one Digitisation node: closed at the start, open to its holder only");
        // Far-space keys are the Early Space tree's: no Digitisation node carries one, and
        // nation_has_mechanic is closed for them even holding the whole Digitisation tree.
        f.w.nation_tech[f.nation].held.set();
        bool far_closed = true;
        for (const std::string_view key : space_keys::far_space)
        {
            bool on_es = false;
            for (const io::es::effect& e : io::es::effects)
                on_es = on_es || (e.kind == io::es::effect_kind::mechanic && key == e.target);
            for (int i = 0; i < io::dg::node_count; ++i)
                far_closed = far_closed && !node_has_mechanic(i, key);
            far_closed = far_closed && on_es && !nation_has_mechanic(f.w, f.nation, key);
        }
        check(far_closed, "SK2 every far-space key is an Early Space node's, and closed to a nation holding all of Digitisation");
        check(!nation_has_mechanic(f.w, f.nation, "no_such_mechanic"),
              "SK3 nation_has_mechanic: a key no node carries is closed (unlike nation_mechanic)");
        // Each Early Space branch is keyed by the Digitisation quest naming it.
        bool keyed = io::es::branch_count == 5; // BL-1892 adds Orbital Assembly, BL-1893 Asteroid Prospecting
        for (int b = 0; b < io::es::branch_count; ++b)
        {
            const int q = early_space_branch_key_node(b);
            keyed = keyed && q >= 0 && io::dg::nodes[static_cast<std::size_t>(q)].is_quest;
            fixture g = make_fixture();
            keyed = keyed && !early_space_branch_keyed(g.w, g.nation, b);
            if (q >= 0) g.w.nation_tech[g.nation].held.set(static_cast<std::size_t>(q));
            keyed = keyed && early_space_branch_keyed(g.w, g.nation, b) && !early_space_branch_keyed(g.w, g.other, b);
        }
        check(keyed && early_space_branch_key_node(-1) == -1 && early_space_branch_key_node(io::es::branch_count) == -1,
              "SK4 each Early Space branch is keyed by the Digitisation quest that names it, for its holder only");
    }
}

/// Q1-Q2 (BL-1543, method lever price): `quote_site` with no running building is the
/// door's quote untouched, and with one it reads the market with exactly what the plant's
/// report row filed taken out. The expectation is worked here from the price law; the
/// market is staged and restored, so the caller's world is unmoved.
void rows_quote_running(world& w, const recipe_registry& reg)
{
    std::printf("\nQ1-Q2 quote_site for a running plant\n");
    entity_id tile = null_entity;
    for (const auto& [mid, m] : w.markets)
        if (m.centre_tile != null_entity && (tile == null_entity || m.centre_tile < tile))
            tile = m.centre_tile;
    const entity_id mid = tile != null_entity ? market_for_tile(w, tile) : null_entity;
    const std::uint16_t ra = reg.recipe_id("refined_copper"), rb = reg.recipe_id("steel");
    const recipe* a = reg.get_recipe(ra);
    const recipe* b = reg.get_recipe(rb);
    if (mid == null_entity || a == nullptr || b == nullptr)
    {
        check(false, "Q0 the fixture has a market and both recipes");
        return;
    }
    const auto only_output = [](const recipe& r) {
        int out = -1, n = 0;
        for (std::size_t i = 0; i < resource_count; ++i)
            if (r.outputs[i] > 0.0f) { out = static_cast<int>(i); ++n; }
        return n == 1 ? out : -1;
    };
    const int oa = only_output(*a), ob = only_output(*b);
    market_component& mc = w.markets.at(mid);
    const market_component saved = mc;
    if (oa < 0 || ob < 0 || oa == ob || !(mc.base_price[oa] > 0.0f) || !(mc.base_price[ob] > 0.0f))
    {
        check(false, "Q0 each recipe makes one distinct priced good");
        return;
    }

    // Inputs ample and at base, so neither recipe starves; the outputs' books are staged.
    for (std::size_t r = 0; r < resource_count; ++r)
        if (a->inputs[r] > 0.0f || b->inputs[r] > 0.0f)
        {
            mc.inventory[r] = 1.0e7f;
            mc.price[r]     = mc.base_price[r];
        }
    for (const int o : {oa, ob})
    {
        mc.price[o]       = mc.base_price[o];
        mc.inventory[o]   = 0.0f;
        mc.supply[o]      = 40.0f;
        mc.demand[o]      = 30.0f;
        mc.hauler_want[o] = 0.0f;
    }

    const auto same = [](const site_quote& x, const site_quote& y) {
        return x.starved == y.starved && x.short_of == y.short_of && x.price_share == y.price_share
            && x.profit.has_data == y.profit.has_data && x.profit.revenue == y.profit.revenue
            && x.profit.input_cost == y.profit.input_cost && x.profit.maintenance == y.profit.maintenance
            && x.profit.wages == y.profit.wages;
    };
    const entity_id self = 0x7FFFFF01u;
    {
        site_quote_context cx = make_site_quote_context(w, reg, nullptr);
        cx.pending.clear();
        const site_quote d  = quote_site(w, reg, cx, tile, building_type::processing_facility, resource_type::iron_ore, ra, 0.8f);
        const site_quote e  = quote_site(w, reg, cx, tile, building_type::processing_facility, resource_type::iron_ore, ra, 0.8f, null_entity, nullptr);
        const site_quote ds = quote_site(w, reg, cx, tile, building_type::processing_facility, resource_type::iron_ore, ra, 0.8f, self);
        const site_quote es = quote_site(w, reg, cx, tile, building_type::processing_facility, resource_type::iron_ore, ra, 0.8f, self, nullptr);
        std::printf("  door quote: share %.6f revenue %.6f\n", d.price_share, d.profit.revenue);
        check(same(d, e) && same(ds, es), "Q1 a null running plant is the defaulted quote, field for field");
    }

    building_component plant{};
    plant.tile = tile;
    plant.type = building_type::processing_facility;
    plant.recipe = ra;
    plant.workforce_assigned = 0.7f;
    plant.workforce_target = 100;
    plant.supply_factor_permille = 800;
    plant.condition_permille = 1000;
    const price_band_params& band = reg.price_band();

    /// The share the price law gives output good @p o, added to the market @p view.
    const auto expected = [&](const market_component& view, int o, const recipe& rc) {
        const float added = rc.outputs[o] * judged_batches(reg, plant) * building_supply_scalar(plant);
        const float supply = pricing_supply(view, o, band.shelf_supply_ticks) + added;
        const float demand = std::max(0.0f, view.demand[o]) + std::max(0.0f, view.hauler_want[o]);
        return price_target(view.base_price[o], supply, demand, band.floor_mult, band.ceil_mult) / view.price[o];
    };
    const auto share = [&](const building_report& row, bool with_row, std::uint16_t recipe) {
        economy_report rep;
        building_report other;
        other.building = self + 1;
        rep.buildings.push_back(other);
        if (with_row)
            rep.buildings.push_back(row);
        site_quote_context cx = make_site_quote_context(w, reg, &rep);
        cx.pending.clear();
        const site_quote q = quote_site(w, reg, cx, tile, building_type::processing_facility,
                                        resource_type::iron_ore, recipe, 1.0f, self, &plant);
        if (q.starved)
            std::printf("  unexpected starve on %s\n", resource_names::name_of(q.short_of));
        return q.price_share;
    };
    const auto near = [](float x, float y) { return std::fabs(x - y) < 1.0e-5f; };
    const float output = 12.0f, bid = 9.0f;

    building_report row;
    row.building = self;
    row.type     = building_type::processing_facility;
    row.recipe   = ra;
    row.active   = true;
    row.output_quantity = output;
    row.wanted[oa] = bid;

    {
        market_component v = mc;
        v.supply[oa] -= output;
        v.demand[oa] -= bid;
        const float got = share(row, true, ra), want = expected(v, oa, *a), plain = expected(mc, oa, *a);
        std::printf("  Q2a same recipe: got %.6f want %.6f unnetted %.6f\n", got, want, plain);
        check(near(got, want) && !near(got, plain), "Q2a a running plant's listing and bid come out of the book");
        check(near(share(row, false, ra), plain), "Q2b no report row: nothing is netted");
    }
    {
        // Switched from A to B: the building says B, the report and the book still say A.
        plant.recipe = rb;
        market_component v = mc;
        v.supply[oa] -= output;
        v.demand[oa] -= bid;
        market_component wrong = mc;
        wrong.supply[ob] -= output;
        const float got_b = share(row, true, rb), want_b = expected(v, ob, *b), bad_b = expected(wrong, ob, *b);
        std::printf("  Q2c switched, new recipe: got %.6f want %.6f wrong-good %.6f\n", got_b, want_b, bad_b);
        check(near(got_b, want_b) && !near(got_b, bad_b),
              "Q2c after a Switch the new recipe's good keeps its book: the row's recipe is what comes out");
        const float got_a = share(row, true, ra), want_a = expected(v, oa, *a);
        std::printf("  Q2d switched, old recipe: got %.6f want %.6f\n", got_a, want_a);
        check(near(got_a, want_a), "Q2d after a Switch the old recipe's good is the one netted");
        plant.recipe = ra;
    }
    {
        // An idle row filed its want and listed nothing.
        building_report idle = row;
        idle.active = false;
        idle.idle   = true;
        idle.output_quantity = 0.0f;
        market_component v = mc;
        v.demand[oa] -= bid;
        const float got = share(idle, true, ra), want = expected(v, oa, *a);
        std::printf("  Q2e idle row: got %.6f want %.6f\n", got, want);
        check(near(got, want), "Q2e an idle plant takes its filed bid out and no listing");
    }
    {
        // The ceiling silenced the bid: it comes off the silenced want, never demand.
        mc.demand[oa]      = 0.0f;
        mc.hauler_want[oa] = bid + 10.0f;
        building_report silenced = row;
        silenced.output_quantity = 0.0f;
        silenced.wanted[oa]      = 0.0f;
        silenced.suppressed[oa]  = bid;
        market_component v = mc;
        v.hauler_want[oa] -= bid;
        const float got = share(silenced, true, ra), want = expected(v, oa, *a), plain = expected(mc, oa, *a);
        std::printf("  Q2f silenced bid: got %.6f want %.6f unnetted %.6f\n", got, want, plain);
        check(near(got, want) && !near(got, plain), "Q2f a silenced bid comes off the silenced want");
    }
    mc = saved;
}

// ---------------------------------------------------------------------------
// T4 — the five levers of BL-1966 (dead techs, first half), each at its real reader:
// Discontent, unit and ship strength, a Marketplace's trade points, power draw, tax yield.
// Every row compares a holder with the same world holding nothing, and with a rival.
// ---------------------------------------------------------------------------

void hold(world& w, entity_id nation, const char* id)
{
    w.nation_tech[nation].held.set(static_cast<std::size_t>(node(id)));
}

/// BL-1968: the deed record and the five Digitisation quests it completes.
void rows_deeds(const recipe_registry& reg)
{
    std::printf("\nDE the deed record completes the five quests (BL-1968)\n");
    const research_params p{};
    std::uint16_t chips = no_recipe, prop = no_recipe;
    for (std::uint16_t r = 0; r < 512; ++r)
        if (const recipe* rc = reg.get_recipe(r))
        {
            if (rc->group == "Computer Works" && chips == no_recipe) chips = r;
            if (rc->group == "Propellant Plant" && prop == no_recipe) prop = r;
        }
    check(chips != no_recipe && prop != no_recipe, "DE0 the registry has a Computer Works and a Propellant Plant method");

    // A staged quest: its requirement held, itself at the head of the queue, its RP in the pool.
    const auto stage = [&](fixture& f, const char* id) {
        const int q = node(id);
        nation_tech_state& st = f.w.nation_tech[f.nation];
        for (const std::int16_t m : io::dg::nodes[static_cast<std::size_t>(q)].groups[0])
            if (m >= 0) st.held.set(static_cast<std::size_t>(m));
        st.queue = { static_cast<std::uint16_t>(q) };
        st.pool_milli = node_cost_milli(q, p, research_price_ppm(f.w, p));
        return q;
    };
    const auto works = [&](fixture& f, economy_report& rep, building_type type, resource_type good, std::uint16_t method) {
        const entity_id b = add_building(f.w, f.nation, add_tile(f.w, f.body, f.nation), type, 0, false, 0.5f);
        building_component& bc = f.w.buildings.at(b);
        bc.target_resource = good;
        bc.recipe = method;
        bc.workforce_target = workforce_target_max;
        rep.building_labour[b] = 1.0f;
        return b;
    };
    // Months until the quest is held, or -1 inside the limit.
    const auto months_to = [&](fixture& f, const economy_report& rep, int q, int limit) {
        for (int m = 1; m <= limit; ++m)
        {
            advance_deeds(f.w, reg, rep);
            (void)flow_research_queue(f.w, f.nation, p);
            if (nation_holds(f.w, f.nation, q)) return m;
        }
        return -1;
    };
    const auto months_of = [](const fixture& f, deed_counter c) -> int {
        const auto it = f.w.nation_deeds.find(f.nation);
        return it == f.w.nation_deeds.end() ? 0 : it->second.months[static_cast<std::size_t>(c)];
    };
    constexpr resource_type k_mines[5] = { resource_type::iron_ore, resource_type::coal, resource_type::copper_ore,
                                           resource_type::rare_earth_ore, resource_type::petroleum };

    {
        fixture f = make_fixture(); economy_report rep;
        const int q = stage(f, "DG-PR-EX-Q");
        std::vector<entity_id> pits;
        for (int i = 0; i < 4; ++i) pits.push_back(works(f, rep, building_type::extraction_site, k_mines[i], no_recipe));
        works(f, rep, building_type::extraction_site, resource_type::stone, no_recipe); // a quarry is no mine
        check(months_to(f, rep, q, 30) == -1 && f.w.nation_deeds.empty(),
              "DE1 four mines and a quarry are not five mines: nothing is recorded");
        const entity_id rig = works(f, rep, building_type::extraction_site, k_mines[4], no_recipe);
        for (int m = 0; m < 11; ++m) advance_deeds(f.w, reg, rep);
        check(months_of(f, deed_counter::mines_staffed) == 11 && !deed_met(f.w, f.nation, q), "DE1b with an oil platform it runs: 11 months, not met");
        rep.building_labour[rig] = 0.9f; // a tenth of its workers did not come
        advance_deeds(f.w, reg, rep);
        check(months_of(f, deed_counter::mines_staffed) == 0, "DE1c one month short of workers and the run starts again");
        rep.building_labour[rig] = 1.0f;
        f.w.buildings.at(rig).workforce_target = 150;
        advance_deeds(f.w, reg, rep);
        check(months_of(f, deed_counter::mines_staffed) == 1, "DE1d a mine the game sets to 75% counts once its workers come (Ben, 2026-12-29)");
        f.w.buildings.at(rig).workforce_target = 0;
        advance_deeds(f.w, reg, rep);
        check(months_of(f, deed_counter::mines_staffed) == 0, "DE1d' a mine asking for no workers does not");
        f.w.buildings.at(rig).workforce_target = workforce_target_max;
        check(months_to(f, rep, q, 40) == 12, "DE1e Strategic Reserve completes on the 12th month in a row");
        rep.building_labour.clear();
        for (int m = 0; m < 3; ++m) advance_deeds(f.w, reg, rep);
        check(deed_met(f.w, f.nation, q) && months_of(f, deed_counter::mines_staffed) == 12
                  && f.w.nation_deeds.size() == 1, "DE1f a done deed stays done, and the other nation's record is empty");
    }
    const auto one_works = [&](const char* id, std::uint16_t method, std::uint16_t wrong, deed_counter c, const char* what) {
        fixture f = make_fixture(); economy_report rep;
        const int q = stage(f, id);
        works(f, rep, building_type::processing_facility, resource_type::iron_ore, wrong);
        const bool none = months_to(f, rep, q, 30) == -1;
        const entity_id b = works(f, rep, building_type::processing_facility, resource_type::iron_ore, method);
        for (int m = 0; m < 23; ++m) advance_deeds(f.w, reg, rep);
        const int at = months_of(f, c);
        f.w.buildings.at(b).decommissioned = true;
        advance_deeds(f.w, reg, rep);
        const int broken = months_of(f, c);
        f.w.buildings.at(b).decommissioned = false;
        check(none && at == 23 && broken == 0 && months_to(f, rep, q, 60) == 24, what);
    };
    one_works("DG-PR-PC-Q", chips, prop, deed_counter::computer_works_staffed,
              "DE2 Domestic Chips: another works never counts, a break at month 23 starts again, done on the 24th in a row");
    one_works("DG-PR-EN-Q", prop, chips, deed_counter::propellant_plants_staffed,
              "DE3 Propellant at Scale: the same for a Propellant Plant");
    {
        fixture f = make_fixture(); const economy_report rep;
        const int q = stage(f, "DG-NE-MK-Q2");
        const bool before = months_to(f, rep, q, 5) == -1;
        mark_deed(f.w, null_entity, deed_mark::rocket_delivered); // no such nation: nothing
        const bool nobody = f.w.nation_deeds.empty();
        mark_deed(f.w, f.nation, deed_mark::rocket_delivered);
        check(before && nobody && months_to(f, rep, q, 5) == 1, "DE4 First Cargo to Orbit completes the month a delivery is marked");
    }
    {
        // The grant is kept after the habitability rescale: on poor air a full crew still counts,
        // read off the report or, after a load, off the body's centres.
        fixture f = make_fixture(); economy_report rep;
        const entity_id b = works(f, rep, building_type::extraction_site, k_mines[0], no_recipe);
        const float eff = workforce_efficiency(0.3f);
        rep.building_labour[b] = eff;
        const bool raw = building_fully_staffed(f.w, rep, b, f.w.buildings.at(b));
        rep.body_habitability[f.body] = 0.3f;
        const bool full = building_fully_staffed(f.w, rep, b, f.w.buildings.at(b));
        rep.building_labour[b] = 0.9f * eff;
        const bool less = building_fully_staffed(f.w, rep, b, f.w.buildings.at(b));
        check(eff < 0.9f && !raw && full && !less, "DE4b a full crew on poor air is fully staffed, a tenth short is not");
    }
    const auto army = [&](fixture& f, int n) {
        std::vector<entity_id> out;
        for (int i = 0; i < n; ++i)
        {
            const entity_id u = f.w.create_entity();
            unit_component uc{};
            uc.owner = f.nation; uc.count = 500; uc.position = f.w.nations.at(f.nation).tiles.empty() ? add_tile(f.w, f.body, f.nation) : f.w.nations.at(f.nation).tiles.front();
            f.w.units[u] = uc;
            out.push_back(u);
        }
        return out;
    };
    {
        fixture f = make_fixture(); const economy_report rep;
        const int q = stage(f, "DG-ST-FO-Q");
        (void)army(f, 9);
        const bool nine = months_to(f, rep, q, 30) == -1;
        const entity_id tenth = army(f, 1).front();
        for (int m = 0; m < 20; ++m) advance_deeds(f.w, reg, rep);
        {
            sea_ship s{};
            s.owner = f.nation;
            s.aboard.push_back({ tenth, f.w.units.at(tenth) });
            f.w.ships[f.w.create_entity()] = s;
            const unit_component ashore = f.w.units.at(tenth);
            f.w.units.erase(tenth);
            advance_deeds(f.w, reg, rep);
            check(months_of(f, deed_counter::land_units_supplied) == 21, "DE5a the tenth unit counts aboard a transport");
            f.w.ships.clear();
            f.w.units[tenth] = ashore;
        }
        const int at = months_of(f, deed_counter::land_units_supplied);
        f.w.units.at(tenth).supply_factor_permille = 990;
        advance_deeds(f.w, reg, rep);
        const int broken = months_of(f, deed_counter::land_units_supplied);
        f.w.units.at(tenth).supply_factor_permille = 1000;
        check(nine && at == 21 && broken == 0 && months_to(f, rep, q, 60) == 24,
              "DE5 Proven Readiness at peace: nine units never count, a short month starts again, done on the 24th");
    }
    {
        fixture f = make_fixture(); const economy_report rep;
        const int q = stage(f, "DG-ST-FO-Q");
        mark_deed(f.w, f.nation, deed_mark::war_won);
        check(months_to(f, rep, q, 5) == 1, "DE5b ...or a war won, with no army at all");
    }
    {
        // The settle counts nothing, and the handover clears what a harness counted.
        fixture f = make_fixture(); const economy_report rep;
        (void)army(f, 10);
        f.w.settle_build_gate = true;
        advance_deeds(f.w, reg, rep);
        const bool none = f.w.nation_deeds.empty();
        f.w.settle_build_gate = false;
        advance_deeds(f.w, reg, rep);
        const bool one = months_of(f, deed_counter::land_units_supplied) == 1;
        clear_research_at_handover(f.w);
        check(none && one && f.w.nation_deeds.empty(), "DE6 no month of the settle counts");
    }
    {
        // The store's rows and the code agree: every measure known, every counter used once.
        std::set<std::string> used;
        bool ok = true;
        for (const io::dg::deed& d : io::dg::deeds)
        {
            deed_counter c{}; deed_mark m{};
            ok = ok && (d.months > 0 ? parse_deed_counter(d.measure, c) : parse_deed_mark(d.measure, m)) && used.insert(d.measure).second;
        }
        check(ok && used.size() == deed_counter_count + deed_mark_count, "DE7 every deed row names a measure the code counts, once");
    }
    {
        // First Cargo to Orbit's bonus at its three read sites, for its holder alone.
        fixture f = make_fixture();
        const rocket_params rp{};
        const space_asset_params sp{};
        const space_unit_params up{};
        const float climb0 = space_climb_boost(f.w, up, f.nation, f.body, 10.0f);
        const float boost0 = rocket_stats_of(f.w, f.nation, rp).boost_per_dv_weight;
        const float sat = space_launch_boost(sp, space_asset_class::satellite, 10.0, launch_propellant_scale(f.w, f.nation));
        hold(f.w, f.nation, "DG-NE-MK-Q2");
        const float scale = launch_propellant_scale(f.w, f.nation);
        const std::size_t si = static_cast<std::size_t>(space_asset_class::satellite);
        const float after = space_launch_boost(sp, space_asset_class::satellite, 10.0, scale);
        check(scale == 0.95f && launch_propellant_scale(f.w, f.other) == 1.0f
                  && std::fabs(rocket_stats_of(f.w, f.nation, rp).boost_per_dv_weight - boost0 * 0.95f) < 1e-7f
                  && rocket_stats_of(f.w, f.other, rp).boost_per_dv_weight == boost0
                  && climb0 > 0.0f && space_climb_boost(f.w, up, f.nation, f.body, 10.0f) < climb0
                  && space_climb_boost(f.w, up, f.other, f.body, 10.0f) == climb0
                  && std::fabs((sat - after) - sp.propellant_per_dv[si] * 10.0f * 0.05f) < 1e-4f,
              "DE8 First Cargo to Orbit: a launch, a hull's climb and a rocket flight burn 5% less propellant, the components untouched");
    }
}

/// One day of a real battle on a 6x6 plain; returns {attacker's, defender's} men x 1000 + readiness.
std::pair<std::int64_t, std::int64_t> battle_day_after(const recipe_registry& reg, const char* attacker_holds,
                                                        const char* defender_holds, int days = 8)
{
    world w;
    const entity_id body = w.create_entity();
    body_component bc{};
    bc.grid_width = bc.grid_height = 6;
    w.bodies[body] = bc;
    std::vector<entity_id> grid;
    for (int r = 0; r < 6; ++r)
        for (int c = 0; c < 6; ++c)
        {
            const entity_id t = w.create_entity();
            tile_component tc{};
            tc.body = body; tc.grid_x = c; tc.grid_y = r;
            tc.substrate = terrain_substrate::sedimentary; tc.cover = terrain_cover::grass;
            tc.cover_density = 150; tc.landform = terrain_landform::plains; tc.habitability = 0.5f;
            w.tiles[t] = tc;
            grid.push_back(t);
        }
    build_province_partition(w, 0xB467u);
    const auto add = [&](const char* name) { const entity_id n = w.create_entity(); nation_component c{}; c.name = name; c.treasury = 10000.0f; w.nations[n] = c; return n; };
    const auto raise = [&](entity_id n, entity_id t) { const entity_id u = w.create_entity(); unit_component c{}; c.owner = n; c.position = t; c.count = 500; c.type = 0; w.units[u] = c; return u; };
    const entity_id a = add("Attacker"), d = add("Defender");
    const entity_id from = grid[2 * 6 + 2], onto = grid[2 * 6 + 3];
    const entity_id ua = raise(a, from), ud = raise(d, onto);
    declare_hostile(w, a, d);
    if (attacker_holds != nullptr) hold(w, a, attacker_holds);
    if (defender_holds != nullptr) hold(w, d, defender_holds);
    if (!open_tile_battle(w, 0, onto, a, d, { ua })) return { -1, -1 };
    for (int day = 1; day <= days; ++day) (void)run_battles(w, reg, day);
    const auto left = [&](entity_id u) -> std::int64_t {
        const auto it = w.units.find(u);
        return it == w.units.end() ? 0 : std::int64_t{it->second.count} * 1000 + it->second.readiness_permille;
    };
    return { left(ua), left(ud) };
}

void rows_t4(const recipe_registry& reg)
{
    std::printf("\nT4 the five levers of BL-1966, each at its real reader\n");

    // --- Discontent ---------------------------------------------------------
    {
        fixture f = make_fixture();
        const entity_id mine = add_tile(f.w, f.body, f.nation), theirs = add_tile(f.w, f.body, f.other);
        f.w.nations.at(f.nation).discontent = f.w.nations.at(f.other).discontent = 1.0f;
        const float bare = discontent_output_scalar(f.w, mine, reg.tax());
        hold(f.w, f.nation, "DG-NE-OR-A"); // Welfare State: -10%
        const float held = discontent_output_scalar(f.w, mine, reg.tax());
        check(nation_discontent(f.w, f.nation) == 0.9f && nation_discontent(f.w, f.other) == 1.0f
                  && held == 1.0f - discontent_penalty(0.9f, reg.tax()) && held > bare
                  && discontent_output_scalar(f.w, theirs, reg.tax()) == bare,
              "T4a Welfare State: full Discontent reads 0.9 on the holder's ground and cuts its output less; the rival's as before");
        check(f.w.nations.at(f.nation).discontent == 1.0f, "T4b ...and the stored figure is untouched");

        std::vector<tax_ai_pick> picks;
        const economy_report rep;
        const int k = std::max(1, reg.nation_ai().cadence_k);
        for (int t = 0; t < k; ++t) (void)run_nation_tax_ai(f.w, reg, rep, t, true, &picks);
        bool saw = false, right = true;
        for (const tax_ai_pick& p : picks)
        {
            if (p.nation == f.nation) { saw = true; right = right && p.discontent == 0.9f; }
            if (p.nation == f.other) right = right && p.discontent == 1.0f;
        }
        check(saw && right, "T4c the tax scorer weighs the Discontent the player sees");

        // Every rung of the branch composes: 0.98^3 x 0.97 x 0.90 x 0.85.
        for (const char* id : { "DG-NE-OR-T1", "DG-NE-OR-T3", "DG-NE-OR-T5", "DG-NE-OR-M", "DG-NE-OR-Ba" }) hold(f.w, f.nation, id);
        const double want = 0.98 * 0.98 * 0.98 * 0.97 * 0.90 * 0.85;
        check(std::fabs(nation_discontent(f.w, f.nation) - want) < 1e-5, "T4d the whole Order branch composes");

        fixture g = make_fixture();
        g.w.nations.at(g.nation).tax_tier = 5;
        g.w.nations.at(g.nation).discontent = 0.1f;
        const float six = 0.1f + 6.0f * reg.tax().pressure[4];
        world calm = g.w;
        hold(calm, g.nation, "DG-NE-OR-A");
        check(std::fabs(nation_discontent_forecast(g.w, g.nation, reg.tax(), 6) - six) < 1e-5f
                  && std::fabs(nation_discontent_forecast(calm, g.nation, reg.tax(), 6) - six * 0.9f) < 1e-5f,
              "T4e the forecast is six months of the tier's pressure, felt through what the nation holds");
        check(!nation_has_mechanic(g.w, g.nation, "discontent_forecast"), "T4f a nation without Opinion Polling is shown no forecast");
        hold(g.w, g.nation, "DG-NE-OR-B1");
        check(nation_has_mechanic(g.w, g.nation, "discontent_forecast") && !nation_has_mechanic(g.w, g.other, "discontent_forecast"),
              "T4g ...and the holder is, alone");
    }

    // --- Unit strength ------------------------------------------------------
    {
        const auto bare = battle_day_after(reg, nullptr, nullptr);
        const auto atk  = battle_day_after(reg, "DG-ST-FO-A", nullptr);  // Mechanised Divisions: land +20%
        const auto def  = battle_day_after(reg, nullptr, "DG-ST-FO-A");
        const auto pm_a = battle_day_after(reg, "DG-ST-FO-B2", nullptr); // Precision Munitions: attacking +10%
        const auto pm_d = battle_day_after(reg, nullptr, "DG-ST-FO-B2");
        const auto trav = battle_day_after(reg, "DG-ST-FO-M", nullptr);  // Combined Arms: every unit +3%
        std::printf("     a battle's 8 days, attacker/defender left: bare %lld/%lld, attacker +20%% %lld/%lld, defender +20%% %lld/%lld,"
                    " attacking +10%% %lld/%lld, +3%% %lld/%lld\n",
                    (long long)bare.first, (long long)bare.second, (long long)atk.first, (long long)atk.second,
                    (long long)def.first, (long long)def.second, (long long)pm_a.first, (long long)pm_a.second,
                    (long long)trav.first, (long long)trav.second);
        check(bare.first > 0 && atk.second < bare.second && atk.first >= bare.first, "T4h Mechanised Divisions: the holder's attack hurts the defender more and itself no more");
        check(def.first < bare.first && def.second >= bare.second, "T4i ...and the same defending");
        check(pm_a.second < bare.second, "T4j Precision Munitions: the attacking side hits harder");
        check(pm_d == bare, "T4k ...and a defender holding it fights exactly as before");
        check(trav.second < bare.second, "T4l Combined Arms: every unit hits harder");

        // The absorb half alone: an army that hits for nothing, out-hit past what it absorbs (within
        // that, absorbed hits land the same share whatever is left over).
        const auto lost = [](int tech) {
            land_combatant a{}, d{};
            a.unit = 1; a.men = 5000; a.readiness = 1000; a.stats = land_class_stats(land_class::infantry);
            d = a; d.unit = 2; d.men = 500; d.stats.soft = d.stats.hard = 0; d.tech = tech;
            std::vector<land_combatant> at{ a }, df{ d };
            campaign_battle_state st = begin_campaign_battle(campaign_battle_identity{}, at, df, terrain_substrate::sedimentary,
                                                             terrain_cover::grass, 150, terrain_landform::plains);
            for (int r = 0; r < 5 && step_campaign_battle(st, at, df); ++r) {}
            return (std::int64_t{500} - df[0].men) * 1000 + 1000 - df[0].readiness;
        };
        std::printf("     absorb alone, 5 rounds: lost %lld at x1.00, %lld at x1.20\n", (long long)lost(1000), (long long)lost(1200));
        check(lost(1200) < lost(1000), "T4w a side that hits for nothing still loses less with stronger units");

        // The PUBLIC estimate (Ben, 2026-12-29): units counted, strength with technology in it.
        {
            fixture g = make_fixture();
            unit_component u{};
            u.owner = g.nation; u.type = 0; u.count = 5000;
            const entity_id id1 = static_cast<entity_id>(990001), id2 = static_cast<entity_id>(990002), id3 = static_cast<entity_id>(990003);
            g.w.units[id1] = u; g.w.units[id2] = u;
            u.count = 0; g.w.units[id3] = u; // an empty unit is no unit
            const military_estimate b0 = nation_military_estimate(g.w, reg, g.nation);
            const std::int64_t raw = unit_strength(g.w, g.w.units[id1]) * 2;
            check(b0.land_units == 2 && raw > 0 && b0.land_strength == raw, "T4y a nation holding nothing is estimated at its units' own strength, empty units left out");
            hold(g.w, g.nation, "DG-ST-FO-A"); // land +20%
            const military_estimate b1 = nation_military_estimate(g.w, reg, g.nation);
            check(b1.land_units == 2 && b1.land_strength == raw * 12 / 10, "T4z ...and one holding Mechanised Divisions at x1.2 of it");
            hold(g.w, g.nation, "DG-ST-FO-B2"); // Precision Munitions: attacking only
            check(nation_military_estimate(g.w, reg, g.nation).land_strength == b1.land_strength, "T4za ...an attack-only technology adds nothing to it");
            check(nation_military_estimate(g.w, reg, g.other).land_units == 0, "T4zb ...and another nation's units are not in it");
            sea_ship ferry{}; ferry.owner = g.nation; ferry.type = 0;
            ferry.aboard.emplace_back(id1, g.w.units[id1]);
            g.w.units.erase(id1);
            g.w.ships[static_cast<entity_id>(990004)] = ferry;
            const military_estimate b2 = nation_military_estimate(g.w, reg, g.nation);
            check(b2.land_units == 2 && b2.land_strength == b1.land_strength && b2.ships == 1, "T4zc a unit aboard ship is still counted, and the ship apart");
            check(estimate_round(0) == 0 && estimate_round(99) == 99 && estimate_round(124) == 120 && estimate_round(125) == 130
                      && estimate_round(996) == 1000 && estimate_round(1249999) == 1200000,
                  "T4zd the estimate rounds to two figures");
        }

        fixture f = make_fixture();
        air_wing wa{}, wb{};
        wa.owner = f.nation; wb.owner = f.other;
        const int base = wing_strength_permille(f.w, reg, wa);
        hold(f.w, f.nation, "DG-ST-FO-A");
        const int land_only = wing_strength_permille(f.w, reg, wa);
        hold(f.w, f.nation, "DG-ST-FO-M");
        check(base > 0 && land_only == base && wing_strength_permille(f.w, reg, wa) == base * 1030 / 1000
                  && wing_strength_permille(f.w, reg, wb) == base,
              "T4m a wing gains the every-unit bonus and not the land one; a rival's gains nothing");
        unit_component u{};
        u.owner = f.nation; u.count = 500;
        const world none{};
        check(unit_strength(f.w, u) == unit_strength(none, u), "T4n the scorers' strength figure does not read what a nation holds");
    }

    // --- Ship strength ------------------------------------------------------
    {
        fixture f = make_fixture();
        sea_ship a{}, b{};
        a.owner = f.nation; b.owner = f.other;
        const int base = ship_strength_permille(f.w, a);
        for (const char* id : { "DG-ST-NV-T1", "DG-ST-NV-T3", "DG-ST-NV-T5", "DG-ST-NV-M" }) hold(f.w, f.nation, id);
        const int held = ship_strength_permille(f.w, a);
        check(base > 0 && held == base * 1093 / 1000 && ship_strength_permille(f.w, b) == base,
              "T4o Seamanship I-III and Sea Power: a ship's strength x1.093 for the holder, unmoved for a rival");
    }

    // --- Marketplace trade points --------------------------------------------
    {
        const auto points = [&](const char* id, building_type type) {
            fixture f = make_fixture();
            const entity_id t = add_tile(f.w, f.body, f.nation);
            const entity_id m = f.w.create_entity();
            market_component mc{};
            mc.body = f.body; mc.centre_tile = t;
            f.w.markets[m] = mc;
            const entity_id bid = add_building(f.w, f.nation, t, type, 0, false, 0.5f);
            f.w.buildings.at(bid).workforce_target = 100;
            if (id != nullptr) hold(f.w, f.nation, id);
            float sum = 0.0f;
            for (const auto& [mid, p] : market_trade_points(f.w, reg, nullptr, f.nation)) sum += p;
            return sum;
        };
        const float mk = points(nullptr, building_type::planetary_marketplace), mk_held = points("DG-NE-MK-B", building_type::planetary_marketplace);
        const float port = points(nullptr, building_type::port), port_held = points("DG-NE-MK-B", building_type::port);
        std::printf("     trade points: Marketplace %.4f -> %.4f, Port %.4f -> %.4f\n", mk, mk_held, port, port_held);
        check(mk > 0.0f && mk_held == mk * 1.3f, "T4p Packet Networks: a Marketplace makes x1.30 trade points");
        check(port > 0.0f && port_held == port, "T4q ...and a Port's are untouched");
    }

    // --- Power draw ----------------------------------------------------------
    {
        recipe_registry band = reg; // the campaign band: a bare registry has none, and nothing draws power
        band.set_era(era_band::industrial);
        fixture f = make_fixture();
        const entity_id t = add_tile(f.w, f.body, f.nation);
        const auto plant = [&](const char* rc) {
            building_component b{};
            b.tile = t; b.type = building_type::processing_facility; b.recipe = reg.recipe_id(rc);
            b.workforce_assigned = 0.5f; b.workforce_target = 100;
            return b;
        };
        const building_component steel = plant("steel"), data = plant("intelligence"), elec = plant("propellant_electrolysis");
        const auto need = [&](const building_component& b, entity_id n) { return building_power_need(f.w, band, b, 1.0f, n); };
        const float s0 = need(steel, f.nation), d0 = need(data, f.nation), e0 = need(elec, f.nation);
        std::printf("     power draw: steel %.4f, Data Centre %.4f, Electrolysis Plant %.4f\n", s0, d0, e0);
        hold(f.w, f.nation, "DG-PR-EN-M"); // Energy Security: -3%
        check(s0 > 0.0f && need(steel, f.nation) == s0 * 0.97f && need(steel, f.other) == s0, "T4r Energy Security: a building draws x0.97 power for the holder alone");
        fixture g = make_fixture();
        const auto es = [&](const char* id) {
            for (int i = 0; i < io::es::node_count; ++i)
                if (std::string_view(io::es::nodes[static_cast<std::size_t>(i)].id) == id)
                    g.w.nation_tech[g.nation].es_held.set(static_cast<std::size_t>(i));
        };
        const auto need_g = [&](const building_component& b) { return building_power_need(g.w, band, b, 1.0f, g.nation); };
        es("ES-PR-OA-A2");
        check(d0 > 0.0f && need_g(data) == d0 * 0.9f && need_g(steel) == s0 && need_g(elec) == e0, "T4s Hyperscale Cooling: a Data Centre draws x0.90, no other building");
        es("ES-PR-IP-C2");
        check(e0 > 0.0f && need_g(elec) == e0 * 0.9f && need_g(steel) == s0, "T4t Solar Electrolysis: an Electrolysis Plant draws x0.90, no other building");
    }

    // --- Tax yield -------------------------------------------------------------
    {
        const auto taxed = [&](const char* id) {
            fixture f = make_fixture();
            f.w.current_econ_tick = k_campaign_settle_ticks + 1;
            for (const entity_id n : { f.nation, f.other })
            {
                f.w.nations.at(n).treasury = 10000.0f;
                (void)add_building(f.w, n, add_tile(f.w, f.body, n), building_type::extraction_site, 0, false, 0.5f);
            }
            if (id != nullptr) hold(f.w, f.nation, id);
            const std::unordered_map<entity_id, corp_cash_flow> flows;
            const std::map<std::pair<entity_id, entity_id>, float> contention;
            apply_budget(f.w, reg, flows, contention);
            return std::pair<float, float>{ f.w.state_ledger[f.nation].taxes, f.w.state_ledger[f.other].taxes };
        };
        const auto bare = taxed(nullptr), held = taxed("DG-NE-OR-A2"); // Social Insurance: +3%
        std::printf("     wage tax: holder %.5f -> %.5f, rival %.5f -> %.5f\n", bare.first, held.first, bare.second, held.second);
        check(bare.first > 0.0f && held.first == bare.first * 1.03f && held.second == bare.second,
              "T4u Social Insurance: the wage tax comes back x1.03 for the holder alone");
    }
}

/// T4 (live) — power through the whole tick: every building of a holder draws x0.98 of what it
/// draws with nothing held, and one no nation holds the node for draws the same.
void rows_t4_live(const world& opened, const recipe_registry& reg)
{
    std::map<entity_id, std::int64_t> count;
    for (const auto& [bid, b] : opened.buildings) ++count[owner_nation_of(opened, bid)];
    entity_id holder = null_entity;
    for (const auto& [n, c] : count)
        if (opened.nations.count(n) != 0 && (holder == null_entity || c > count[holder])) holder = n;
    world bare = opened, held = opened;
    hold(held, holder, "DG-PR-EN-T1"); // Fuel Economy I: -2%
    const economy_report a = run_economy_step(bare, reg), b = run_economy_step(held, reg);
    std::map<entity_id, float> need;
    for (const building_report& r : a.buildings) if (r.power_need > 0.0f) need[r.building] = r.power_need;
    int mine = 0, others = 0, wrong = 0;
    for (const building_report& r : b.buildings)
    {
        const auto it = need.find(r.building);
        if (it == need.end()) continue;
        const bool ours = owner_nation_of(held, r.building) == holder;
        (ours ? mine : others) += 1;
        if (r.power_need != (ours ? it->second * 0.98f : it->second)) ++wrong;
    }
    // The door's quote prices the same draw: a steel mill at every market centre on the holder's ground.
    site_quote_context ca = make_site_quote_context(bare, reg, &a);
    site_quote_context cb = make_site_quote_context(held, reg, &a);
    int quoted = 0, off = 0;
    for (const auto& [t, n] : opened.tile_to_nation)
    {
        if (quoted >= 20) break;
        if (n != holder) continue;
        const site_quote qa = quote_site(bare, reg, ca, t, building_type::extraction_site, resource_type::iron_ore, 0, 1.0f);
        if (!(qa.profit.power_cost > 0.0f)) continue;
        const site_quote qb = quote_site(held, reg, cb, t, building_type::extraction_site, resource_type::iron_ore, 0, 1.0f);
        ++quoted;
        if (std::fabs(qb.profit.power_cost / qa.profit.power_cost - 0.98f) > 0.002f) ++off;
    }
    std::printf("  T4 live: %d quotes with a power bill, %d not x0.98\n", quoted, off);
    check(quoted > 0 && off == 0, "T4x the door's quote bills the holder's power x0.98 too");
    std::printf("  T4 live: %d of the holder's buildings and %d others drew power, %d off\n", mine, others, wrong);
    check(mine > 0 && others > 0 && wrong == 0, "T4v the tick bills the holder's buildings x0.98 power and every other building the same");
}

/// T2 (live) — logistics_cost through its real read site, price_trade_leg, on
/// a generated world (a hand fixture cannot route a leg). The corp's home nation
/// holds Freight Practice I (-1% logistics cost): an overland leg costs x0.99;
/// a ported leg discounts its haul and not its port handling; a node held by
/// another nation moves nothing.
bool rows_t2_live(std::uint32_t seed, bool overland_rows)
{
    std::printf("\nT2 (live, seed %u) logistics_cost through price_trade_leg\n", seed);
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, wp, *start); }
    catch (const std::exception& e) { std::printf("  FAIL  world build threw: %s\n", e.what()); ++g_failures; return false; }
    world& w = start->w;
    const recipe_registry& reg = start->reg;
    run_app_validation_settle(w, start->reg);
    if (overland_rows)
    {
        // What the door quotes for wind: no input, so never starved and nothing to buy.
        // Power prices on a grid wider than the market, so it keeps its post.
        entity_id quoted_tile = null_entity;
        for (const auto& [mid, m] : w.markets)
            if (m.centre_tile != null_entity && (quoted_tile == null_entity || m.centre_tile < quoted_tile))
                quoted_tile = m.centre_tile;
        bool quoted = quoted_tile != null_entity;
        if (quoted)
        {
            site_quote_context cx = make_site_quote_context(w, reg, nullptr);
            const site_quote q = quote_site(w, reg, cx, quoted_tile, building_type::processing_facility,
                                            resource_type::iron_ore, reg.recipe_id("wind_turbine"), 1.0f);
            std::printf("  wind quote: starved %d share %.3f revenue %.3f inputs %.3f\n", q.starved ? 1 : 0,
                        q.price_share, q.profit.revenue, q.profit.input_cost);
            quoted = !q.starved && q.profit.input_cost == 0.0f && q.price_share == 1.0f && q.profit.revenue > 0.0f;
        }
        check(quoted, "T2z the door quotes the wind turbine as running, buying nothing, selling at the post");
        rows_quote_running(w, reg);
        rows_t4_live(w, reg); // BL-1966
    }

    const logistics_nodes nodes = collect_logistics_nodes(w);
    const std::size_t ri = static_cast<std::size_t>(resource_type::steel);
    const float qty = 10.0f;

    std::vector<entity_id> mids;
    for (const auto& kv : w.markets) mids.push_back(kv.first);
    std::sort(mids.begin(), mids.end());

    struct found_leg { entity_id corp = null_entity, src = null_entity, dest = null_entity; convoy_leg leg; };
    found_leg overland, ported;
    // BL-1265: a trade is shelf to shelf, so any homed corp can price any
    // same-body market pair. Ascending corp id, then market ids: a fixed order.
    std::vector<entity_id> cids;
    for (const auto& kv : w.nations)
        cids.push_back(kv.first); // BL-1407: every owner is a nation
    std::sort(cids.begin(), cids.end());
    if (cids.empty()) return false;
    const auto search = [&]() {
        for (const entity_id c : cids)
        {
            if (overland.corp != null_entity && ported.corp != null_entity) break;
            for (const entity_id s : mids)
            {
                if (overland.corp != null_entity && ported.corp != null_entity) break;
                for (const entity_id d : mids)
                {
                    if (d == s || w.markets.at(d).body != w.markets.at(s).body) continue;
                    const convoy_leg l = price_trade_leg(w, reg, nodes, c, s, d, ri, qty);
                    if (!l.viable || !(l.cost > 0.0f)) continue;
                    found_leg& slot = l.port_a != null_entity ? ported : overland;
                    if (slot.corp == null_entity) slot = { c, s, d, l };
                }
            }
        }
    };
    search();
    if (overland_rows)
        check(overland.corp != null_entity, "T2o the seed carries a viable overland leg to measure");
    if (overland.corp == null_entity) return false;

    auto reprice = [&](const found_leg& f) {
        return price_trade_leg(w, reg, nodes, f.corp, f.src, f.dest, ri, qty);
    };
    const entity_id home = overland.corp; // BL-1407: the owner is its own nation
    entity_id elsewhere = null_entity;
    for (const auto& kv : w.nations)
        if (kv.first != home && (elsewhere == null_entity || kv.first < elsewhere)) elsewhere = kv.first;
    const int fr = node("DG-NE-FR-T1");

    world saved = w;
    if (overland_rows)
    {
    if (elsewhere != null_entity)
        w.nation_tech[elsewhere].held.set(static_cast<std::size_t>(fr));
    const float other_cost = reprice(overland).cost;
    w = saved;
    w.nation_tech[home].held.set(static_cast<std::size_t>(fr));
    const float held_cost = reprice(overland).cost;
    std::printf("     overland leg: base %.4f  holder %.4f  (node held elsewhere: %.4f)\n",
                overland.leg.cost, held_cost, other_cost);
    check(held_cost == overland.leg.cost * 0.98f, "T2p Route Planning I (-2% since the BL-1712 trim): the holder's corp prices an overland leg x0.98");
    check(other_cost == overland.leg.cost, "T2q ...and the node held by another nation moves the leg nothing");
    }

    w = saved;
    if (ported.corp == null_entity)
    {
        // The generated seat carries few Ports (0-3 a world on the curated
        // seeds), so no market pair need route by sea. The row measures the
        // haul/handling SPLIT, not the port census: stand a finished Port on
        // every coastal market centre (owned by the lowest-id homed corp; port
        // routing reads no owner) and look again. Printed, so a reader sees the
        // leg was made, not found.
        std::size_t planted = 0;
        for (const entity_id m : mids)
        {
            const entity_id t = w.markets.at(m).centre_tile;
            if (t == null_entity || !placement_rules::is_coastal(w, t)) continue;
            add_building(w, cids.front(), t, building_type::port, 0, false);
            ++planted;
        }
        invalidate_logistics_caches(w);
        search();
        std::printf("     no generated pair routes by sea; planted %zu Ports at coastal market centres -> %s\n",
                    planted, ported.corp != null_entity ? "a ported leg" : "still none");
        if (ported.corp == null_entity) return false;
        saved = w;
    }
    w.nation_tech[ported.corp].held.set(static_cast<std::size_t>(fr));
    const float p_after = reprice(ported).cost;
    const double handling = static_cast<double>(reg.port_handling()) * 2.0 * qty; // two ports
    const double expect   = (static_cast<double>(ported.leg.cost) - handling) * 0.98 + handling;
    std::printf("     ported leg: base %.4f  holder %.4f  expected haul-only %.4f (handling %.4f)\n",
                ported.leg.cost, p_after, expect, handling);
    check(std::fabs(static_cast<double>(p_after) - expect) <= 1e-4 * std::max(1.0, expect),
          "T2r ...and a ported leg discounts its haul, never its port handling");
    return true;
}

// ---------------------------------------------------------------------------
// R5 — rising prices and the economy term (BL-1324; RESEARCH.md § Cost)
// ---------------------------------------------------------------------------

void rows_r5()
{
    std::printf("\nR5 prices rise through the age; RP grow with the economy (BL-1324)\n");
    research_params g{};
    g.price_growth_per_year = 0.04f;
    research_params flat = g;
    flat.price_growth_per_year = 0.0f;
    check(research_price_ppm_at(0, g) == 1'000'000 && research_price_ppm_at(-5, g) == 1'000'000
              && research_price_ppm_at(320, flat) == 1'000'000,
          "R5a the index opens at 1 (ppm 1'000'000) and a zero growth dial holds it flat");
    check(research_price_ppm_at(1, g) == 1'003'333 && research_price_ppm_at(12, g) == 1'040'737,
          "R5b 4% a year compounds monthly in integers: 1.003333 after a month, 1.040737 after a year (BL-1642)");
    bool mono = true;
    for (int q = 1; q <= 400; ++q)
        if (research_price_ppm_at(q, g) <= research_price_ppm_at(q - 1, g)) mono = false;
    check(mono, "R5c ...and rises every month of a long age");

    const int n = node("DG-PR-EX-A");
    // BL-1872 (Ben, 2026-12-10): a node costs its tier base x the RP unit; the
    // index still computes but no longer prices a node.
    check(node_cost_milli(n, g, 1'000'000) == node_cost_milli(n, g)
              && node_cost_milli(n, g, 2'000'000) == node_cost_milli(n, g)
              && node_cost_milli(n, g, 1'500'000) == node_cost_milli(n, g),
          "R5d a node's cost is its tier base x the RP unit, whatever the index reads (BL-1872)");

    {
        fixture f = make_fixture(0.0f);
        f.w.current_econ_tick = k_campaign_settle_ticks - 1;
        const bool settle_flat = research_age_quarter(f.w) == 0 && research_price_ppm(f.w, g) == 1'000'000;
        f.w.current_econ_tick = k_campaign_settle_ticks + 4;
        check(settle_flat && research_age_quarter(f.w) == 4
                  && research_price_ppm(f.w, g) == research_price_ppm_at(4, g),
              "R5e the world's age quarter counts live quarters from the campaign's open (the settle charges the opening price)");
    }

    // BL-1872: the pass charges the flat cost even under a steep growth dial - a
    // root that costs 100 RP is held after one pass of 100 RP.
    {
        research_params p{};
        p.base_rp_per_nation = 100.0f;
        p.rp_per_research_credit_sqrt = 0.0f;
        p.rp_per_cost_unit = 100.0f;
        p.price_growth_per_year = 4.0f; // BL-1642: +33.3% a month, an index of 4/3 after one month
        fixture f = make_fixture(0.0f);
        const int root = node("DG-PR-EX-T1");
        enqueue_node(f.w, f.nation, root);
        f.w.current_econ_tick = k_campaign_settle_ticks + 1;
        std::vector<research_accrual> rows;
        advance_research(f.w, p, &rows);
        check(nation_holds(f.w, f.nation, root) && node_cost_milli(root, p, 1'333'333) == 100'000
                  && f.w.nation_tech.at(f.nation).pool_milli == 100'000 - node_cost_milli(root, p),
              "R5f the monthly pass charges the flat cost (100 RP at any index: one pass of 100) (BL-1872)");
    }

    // The economy term (BL-1407 re-point): RP per credit of the nation's own
    // buildings' sales, the state ledger's `income` (the corporation's
    // previous-return term retired with the type). A loss counts as nothing; a
    // nation holding no building has no economy.
    {
        research_params p{};
        p.base_rp_per_nation = 0.0f;
        p.rp_per_research_credit_sqrt = 0.0f;
        p.rp_per_economy_unit = 0.2f;
        fixture f = make_fixture(0.0f);
        const entity_id hb = f.w.create_entity();
        f.w.buildings[hb] = building_component{};
        f.w.nations.at(f.nation).state_assets.push_back(hb);
        const entity_id ob = f.w.create_entity();
        f.w.buildings[ob] = building_component{};
        f.w.nations.at(f.other).state_assets.push_back(ob);
        f.w.state_ledger[f.nation].income = 500.0f;
        f.w.state_ledger[f.other].income  = -300.0f;
        std::vector<research_accrual> rows;
        advance_research(f.w, p, &rows);
        const research_accrual* a = row_for(rows, f.nation);
        const research_accrual* b = row_for(rows, f.other);
        check(a != nullptr && b != nullptr && a->economy == 500.0 && a->rp_milli == milli(100.0)
                  && b->economy == 0.0 && b->rp_milli == 0
                  && nation_economy_milli(f.w, f.nation) == milli(500.0),
              "R5g RP grow with the economy: 0.2 RP per credit of the nation's buildings' sales (500 -> 100 RP); a loss adds none");
        f.w.nations.at(f.nation).state_assets.clear();
        check(nation_economy_milli(f.w, f.nation) == 0,
              "R5g2 ...and a nation holding no building contributes nothing");
    }

    // Saturation (review): no finite input reaches a signed overflow.
    {
        research_params huge{};
        huge.rp_per_cost_unit = 1.0e30f;
        const std::int64_t c_cap  = node_cost_milli(n, huge, 1'000'000'000'000LL);
        const std::int64_t c_frac = node_cost_milli(n, huge, 1'500'000);
        fixture f = make_fixture(0.0f);
        // BL-1407: the nation's own ledger at the float ceiling.
        const entity_id hb = f.w.create_entity();
        f.w.buildings[hb] = building_component{};
        f.w.nations.at(f.nation).state_assets.push_back(hb);
        f.w.state_ledger[f.nation].income = 3.0e38f;
        const std::int64_t e = nation_economy_milli(f.w, f.nation);
        research_params p{};
        p.rp_per_economy_unit = 1.0e6f;
        std::vector<research_accrual> rows;
        advance_research(f.w, p, &rows);
        advance_research(f.w, p, &rows);
        const std::int64_t pool = f.w.nation_tech.at(f.nation).pool_milli;
        std::printf("     saturated: cost %lld / %lld, economy %lld, pool %lld\n", static_cast<long long>(c_cap),
                    static_cast<long long>(c_frac), static_cast<long long>(e), static_cast<long long>(pool));
        check(c_cap > 0 && c_frac > 0 && e > 0 && pool > 0 && c_cap <= 4'000'000'000'000'000'000LL
                  && e <= 4'000'000'000'000'000'000LL && pool <= 4'000'000'000'000'000'000LL,
              "R5i costs, the economy sum and the pool saturate (positive, capped) rather than overflow");
    }

    // The projection prices every future quarter as the passes will: stepping
    // the real pass quarter by quarter completes the queue in the quarter the
    // panel projected.
    {
        research_params p{};
        p.base_rp_per_nation = 100.0f;
        p.rp_per_research_credit_sqrt = 0.0f;
        p.rp_per_cost_unit = 100.0f;
        p.price_growth_per_year = 0.02f;
        fixture f = make_fixture(0.0f);
        f.w.current_econ_tick = k_campaign_settle_ticks + 7;
        enqueue_node(f.w, f.nation, n);
        const std::vector<int> proj = project_queue_arrivals(f.w, f.nation, p);
        research_params pf = p;
        pf.price_growth_per_year = 0.0f;
        const std::vector<int> proj_flat = project_queue_arrivals(f.w, f.nation, pf);
        const std::vector<std::uint16_t> q = f.w.nation_tech.at(f.nation).queue;
        std::vector<int> real(q.size(), -1);
        for (int k = 1; k <= 200; ++k)
        {
            ++f.w.current_econ_tick;
            advance_research(f.w, p);
            for (std::size_t i = 0; i < q.size(); ++i)
                if (real[i] < 0 && nation_holds(f.w, f.nation, q[i])) real[i] = k;
        }
        std::printf("     2%%/yr: projected last entry q%d, flat q%d, stepped q%d\n",
                    proj.empty() ? -1 : proj.back(), proj_flat.empty() ? -1 : proj_flat.back(),
                    real.empty() ? -1 : real.back());
        check(!proj.empty() && proj == real && proj == proj_flat,
              "R5h the queue's arrival projection matches stepping, and a growth dial no longer moves it (BL-1872)");
    }
}

// R5 live (review): on a real campaign the projection's quarter 1 is the pass
// the sim will run next, straight after the settle and straight after a load.
// RP are base-only here (no line, no buildings, no economy term) so the
// projection's held-constant inputs are exactly constant, and growth is steep
// (10% a year) so an off-by-one quarter shows in the charged price.
void rows_r5_live(std::uint32_t seed)
{
    std::printf("\nR5 live (seed %u): the projection opens at the pass the sim runs next\n", seed);
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, wp, *start); }
    catch (const std::exception& e) { std::printf("  FAIL  world build threw: %s\n", e.what()); ++g_failures; return; }
    world& w = start->w;
    recipe_registry& reg = start->reg;
    research_params p = reg.research();
    p.base_rp_per_nation          = 2000.0f;
    p.rp_per_research_credit      = 0.0f;
    p.rp_per_research_credit_sqrt = 0.0f;
    p.rp_per_university           = 0.0f;
    p.rp_per_institute            = 0.0f;
    p.rp_per_economy_unit         = 0.0f;
    p.rp_per_cost_unit            = 300.0f;
    p.price_growth_per_year       = 0.1f;
    reg.set_research(p);
    run_app_validation_settle(w, reg);
    if (seat_player_corporation(w, seed, start->land.search.winner_score).seated == null_entity)
    { std::printf("  FAIL  no corporation seated\n"); ++g_failures; return; }
    // The seat's nation: in a seated session the research AI (BL-1275) never
    // queues for it, so the queue this row projects is exactly the one it set.
    entity_id nid = player_nation(w);
    check(nid != null_entity, "R5j0 the seated corp has a home nation (the projection's subject)");
    if (nid == null_entity) return;
    const int major = node("DG-PR-EX-A");
    int day = 0;
    int live = 0;
    const auto step = [&] {
        ++live;
        day += 90;
        advance_orbits(w, 90.0);
        w.current_day_tick = day;
        return run_settle_tick(w, reg, k_app_validation_ticks + (live - 1), day, /*spectating=*/false);
    };
    // Projects on @p from, steps `w` (whose state equals it) and compares.
    const auto compare = [&](const world& from, const char* label) {
        const std::int64_t next_price = research_price_ppm_at(research_next_age_quarter(from), p);
        const std::vector<int> proj = project_queue_arrivals(from, nid, p);
        const std::vector<std::uint16_t> q = from.nation_tech.at(nid).queue;
        std::vector<int> real(q.size(), -1);
        std::int64_t charged = -1;
        for (int k = 1; k <= 20; ++k)
        {
            const settle_tick_result r = step();
            for (const research_accrual& a : r.report.research)
                if (a.nation == nid && k == 1) charged = a.price_ppm;
            for (std::size_t i = 0; i < q.size(); ++i)
                if (real[i] < 0 && nation_holds(w, nid, q[i])) real[i] = k;
        }
        std::printf("     %s: next price %lld charged %lld | projected last q%d, stepped q%d\n", label,
                    static_cast<long long>(next_price), static_cast<long long>(charged),
                    proj.empty() ? -1 : proj.back(), real.empty() ? -1 : real.back());
        return !proj.empty() && proj == real && charged == next_price;
    };

    // (a) straight after the settle and the seat.
    enqueue_node(w, nid, major);
    check(w.current_econ_tick == econ_tick_after_live_steps(0) && compare(w, "fresh"),
          "R5j fresh: the counter reads the settle's last step and the projection's quarter 1 is the price the next pass charges; arrivals match stepping");

    // (b) straight after a load: the app seeds the counter with
    // econ_tick_after_live_steps(live) — it must read what the unsaved world reads.
    clear_research_queue(w, nid);
    w.nation_tech.at(nid).pool_milli = 0; // a fresh bill, so the arrival is not quarter 1 by leftovers
    enqueue_node(w, nid, node("DG-PR-PC-A"));
    world loaded;
    const bool ok = round_trip(w, loaded);
    loaded.current_econ_tick = econ_tick_after_live_steps(live); // app::load_game_from
    check(ok && loaded.current_econ_tick == w.current_econ_tick && compare(loaded, "loaded"),
          "R5k loaded: the seeded counter equals the unsaved world's, and the projection from the loaded world matches stepping");
}

// ---------------------------------------------------------------------------
// R0 — the campaign run
// ---------------------------------------------------------------------------

std::vector<std::uint32_t> library_seeds(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<std::uint32_t> out;
    std::size_t pos = text.find("\"seeds\"");
    if (pos == std::string::npos) return out;
    const std::string key = "\"seed\"";
    while ((pos = text.find(key, pos)) != std::string::npos)
    {
        pos += key.size();
        std::size_t q = pos;
        while (q < text.size() && (text[q] == ' ' || text[q] == ':' || text[q] == '\t')) ++q;
        if (q < text.size() && text[q] >= '0' && text[q] <= '9')
            out.push_back(static_cast<std::uint32_t>(std::strtoul(text.c_str() + q, nullptr, 10)));
    }
    return out;
}

std::vector<std::uint32_t> parse_list(const std::string& s)
{
    std::vector<std::uint32_t> out;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ','))
        if (!tok.empty()) out.push_back(static_cast<std::uint32_t>(std::strtoul(tok.c_str(), nullptr, 10)));
    return out;
}

struct dial_override
{
    bool  set_base = false, set_lin = false, set_sqrt = false, set_unit = false;
    float base = 0.0f, lin = 0.0f, sqrt_k = 0.0f, unit = 0.0f;
    bool  set_growth = false, set_econ = false; // BL-1324
    float growth = 0.0f, econ = 0.0f;
};

struct nation_row
{
    entity_id nation          = null_entity;
    int       quarters_to_maj = -1;   ///< Live quarters until DG-PR-EX-A is held; -1 never.
    bool      source          = false;///< Some RP source at the seat (line share, building, base).
    double    rp_live         = 0.0;  ///< RP accrued over the live window.
    double    spend_live      = 0.0;  ///< Credits the research line spent over the window.
    double    full_rp         = 0.0;  ///< RP it WOULD convert over the window spending its whole share every quarter.
    int       held_end        = 0;
};

struct seed_run
{
    std::string             fail;
    bool                    band_industrial = false;
    bool                    none_held_open  = false;
    bool                    empty_at_seat   = false;
    int                     nations         = 0;
    int                     launchpads      = 0; ///< Most launchpads standing, seat through live tick 20.
    int                     space_convoys   = 0; ///< Most inter-body convoys in flight, seat through live tick 20.
    std::vector<nation_row> rows;
    std::uint64_t           digest          = 0;
    double                  secs            = 0.0;
    research_params         params{};
};

seed_run run_seed(std::uint32_t seed, int quarters, const dial_override& ov)
{
    seed_run out;
    const auto t0 = std::chrono::steady_clock::now();
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, wp, *start); }
    catch (const std::exception& e) { out.fail = std::string("world build threw: ") + e.what(); return out; }
    world& w = start->w;
    recipe_registry& reg = start->reg;
    {
        research_params rp = reg.research();
        if (ov.set_base) rp.base_rp_per_nation = ov.base;
        if (ov.set_lin)  rp.rp_per_research_credit = ov.lin;
        if (ov.set_sqrt) rp.rp_per_research_credit_sqrt = ov.sqrt_k;
        if (ov.set_unit) rp.rp_per_cost_unit = ov.unit;
        if (ov.set_growth) rp.price_growth_per_year = ov.growth;
        if (ov.set_econ)   rp.rp_per_economy_unit = ov.econ;
        reg.set_research(rp);
        out.params = rp;
    }
    const research_params& p = reg.research();

    out.band_industrial = campaign_band_from_world(w) == era_band::industrial
                       && reg.era() == era_band::industrial;
    out.nations = static_cast<int>(w.nations.size());
    out.none_held_open = true;
    for (const auto& [nid, st] : w.nation_tech)
        if (st.held.any() || !st.queue.empty()) out.none_held_open = false;

    run_app_validation_settle(w, reg); // ends with the handover (clear_research_at_handover)
    const spawn_seat_result seat = seat_player_corporation(w, seed, start->land.search.winner_score);
    if (seat.seated == null_entity) { out.fail = "no corporation seated"; return out; }

    // Every nation's pool and queue empty at the seat (RESEARCH.md: no nation
    // opens ahead in technology).
    out.empty_at_seat = true;
    for (const auto& [nid, st] : w.nation_tech)
        if (!st.empty()) out.empty_at_seat = false;

    // BL-1274: what Rocketry's launch gate (space_dispatch) touches — launchpads
    // standing and inter-body convoys in flight, at the seat and over the first
    // 20 live ticks (counted in the loop below).
    const auto count_space = [&](int& pads, int& convoys) {
        int p_now = 0, c_now = 0;
        for (const auto& [bid, b] : w.buildings)
            if (b.type == building_type::launchpad && !b.decommissioned) ++p_now;
        for (const convoy_component& c : w.convoys)
            if (c.mode == convoy_mode::space) ++c_now;
        pads    = std::max(pads, p_now);
        convoys = std::max(convoys, c_now);
    };
    count_space(out.launchpads, out.space_convoys);

    std::vector<entity_id> nids;
    for (const auto& kv : w.nations) nids.push_back(kv.first);
    std::sort(nids.begin(), nids.end());
    std::map<entity_id, int> bldgs; // advance_research's own counting rule
    for (const auto& [cid, cc] : w.nations)
        for (const entity_id bid : cc.state_assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end() || bit->second.ticks_remaining > 0 || bit->second.decommissioned
                || !(bit->second.workforce_assigned > 0.0f))
                continue;
            if (bit->second.type == building_type::university)
            {
                if (const auto tn = w.tile_to_nation.find(bit->second.tile); tn != w.tile_to_nation.end())
                    ++bldgs[tn->second];
            }
            else if (bit->second.type == building_type::research_institute)
                ++bldgs[cid]; // BL-1407: its owner nation
        }

    // The scripted queue (BL-1275 will be the real caller): every nation,
    // ascending, queues the DG-PR-EX-A path.
    const int major = io::dg::find_node("DG-PR-EX-A");
    std::map<entity_id, nation_row> rows;
    for (const entity_id nid : nids)
    {
        nation_row r;
        r.nation = nid;
        bool share = false;
        if (const auto bit = w.nation_budgets.find(nid); bit != w.nation_budgets.end())
            share = bit->second.weights[static_cast<std::size_t>(budget_priority::academic_research)] > 0.0f
                 && bit->second.reserve_fraction < 1.0f;
        r.source = (share && w.nations.at(nid).treasury > 0.0f) || bldgs.count(nid) > 0
                || p.base_rp_per_nation > 0.0f;
        rows[nid] = r;
        enqueue_node(w, nid, major);
    }

    const int first = k_app_validation_ticks;
    constexpr int k_econ_tick_days = ::k_econ_tick_days; // BL-1642: 30, a month; // sim_loop::econ_tick_days
    for (int qtr = 1; qtr <= quarters; ++qtr)
    {
        // run_app_live_window's body, one quarter at a time so the tech state
        // can be read between quarters (its own loop numbers days from 1).
        const int day = qtr * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = day;
        const settle_tick_result res = run_settle_tick(w, reg, first + (qtr - 1), day, /*spectating=*/false);
        if (qtr <= 20)
            count_space(out.launchpads, out.space_convoys);
        for (const research_accrual& a : res.report.research)
        {
            nation_row& r = rows[a.nation];
            r.rp_live    += static_cast<double>(a.rp_milli) / 1000.0;
            r.spend_live += a.line_spend;
            {   // the whole-tree rate: the base, the economy term (BL-1324) and the line
                // spending its WHOLE share
                const double sh = std::max(0.0, static_cast<double>(a.line_share));
                r.full_rp += p.base_rp_per_nation + p.rp_per_research_credit * sh
                           + p.rp_per_research_credit_sqrt * std::sqrt(sh)
                           + p.rp_per_economy_unit * a.economy;
            }
        }
        for (const entity_id nid : nids)
        {
            const auto it = w.nation_tech.find(nid);
            if (it == w.nation_tech.end()) continue;
            nation_row& r = rows[nid];
            if (r.quarters_to_maj < 0 && it->second.held.test(static_cast<std::size_t>(major)))
                r.quarters_to_maj = qtr;
            r.held_end = static_cast<int>(it->second.held.count());
        }
    }

    for (const auto& kv : rows) out.rows.push_back(kv.second);
    out.digest = w.state_hash(w.current_day_tick);
    for (const auto& [nid, st] : w.nation_tech)
    {
        out.digest = out.digest * 1099511628211ull ^ (static_cast<std::uint64_t>(nid) << 32)
                   ^ static_cast<std::uint64_t>(st.pool_milli);
        out.digest = out.digest * 1099511628211ull ^ static_cast<std::uint64_t>(st.held.count());
        for (const std::uint16_t n : st.queue)
            out.digest = out.digest * 1099511628211ull ^ n;
    }
    out.secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

double pct(std::vector<double> v, double q)
{
    if (v.empty()) return -1.0;
    std::sort(v.begin(), v.end());
    const std::size_t i = std::min(v.size() - 1, static_cast<std::size_t>(q * static_cast<double>(v.size())));
    return v[i];
}

double median_of(std::vector<double> v)
{
    if (v.empty()) return -1.0;
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

void rows_r0(const std::vector<std::uint32_t>& seeds, int quarters, bool twice, const dial_override& ov)
{
    std::printf("\nR0 the campaign run: %zu seeds, %d live quarters, %s\n", seeds.size(), quarters,
                twice ? "each built twice" : "once");
    bool all_band = true, all_open = true, all_seat = true, all_same = true, any_complete = false;
    int  fails = 0;
    std::vector<double> q_src;  // quarters-to-major, nations with a source (never = quarters+1)
    std::vector<double> rp_src, spend_src;
    double best_full = 0.0; // the richest nation's whole-share RP per quarter
    int src_n = 0, src_done = 0, total = 0;
    research_params used{};
    for (const std::uint32_t s : seeds)
    {
        const seed_run a = run_seed(s, quarters, ov);
        if (!a.fail.empty()) { std::printf("  seed %u FAIL %s\n", s, a.fail.c_str()); ++fails; continue; }
        used = a.params;
        bool same = true;
        if (twice)
        {
            const seed_run b = run_seed(s, quarters, ov);
            same = b.fail.empty() && b.digest == a.digest;
            all_same = all_same && same;
        }
        all_band = all_band && a.band_industrial;
        all_open = all_open && a.none_held_open;
        all_seat = all_seat && a.empty_at_seat;
        int s_src = 0, s_done = 0;
        std::vector<double> qs;
        for (const nation_row& r : a.rows)
        {
            ++total;
            if (r.held_end > 0) any_complete = true;
            if (!r.source) continue;
            ++s_src;
            const bool done = r.quarters_to_maj > 0;
            if (done) ++s_done;
            const double q = done ? r.quarters_to_maj : quarters + 1;
            // BL-1561: one line per nation, so seed shards run in parallel can be
            // pooled (tools/verify/nation_tech_pool.js) into the PACING percentiles.
            std::printf("  NATQ seed %u nation %llu q %.0f held %d\n", s,
                        static_cast<unsigned long long>(r.nation), q, r.held_end);
            qs.push_back(q);
            q_src.push_back(q);
            rp_src.push_back(r.rp_live / quarters);
            spend_src.push_back(r.spend_live / quarters);
            best_full = std::max(best_full, r.full_rp / quarters);
        }
        src_n += s_src;
        src_done += s_done;
        std::printf("  seed %-10u nations %2d  with a source %2d  reached DG-PR-EX-A %2d  median q %5.1f"
                    "  seat..t20: %d launchpads, %d space convoys"
                    "  digest %016llx %s (%.0f s)\n",
                    s, a.nations, s_src, s_done, median_of(qs), a.launchpads, a.space_convoys,
                    static_cast<unsigned long long>(a.digest), twice ? (same ? "twice-equal" : "DIFFERS") : "",
                    a.secs);
    }
    std::printf("  dials: base %.3g  linear %.4g RP/credit  sqrt %.4g RP/sqrt(credit)  unit %.4g RP"
                "  price growth %.4g/yr  economy %.4g RP/credit\n",
                used.base_rp_per_nation, used.rp_per_research_credit, used.rp_per_research_credit_sqrt,
                used.rp_per_cost_unit, used.price_growth_per_year, used.rp_per_economy_unit);

    check(fails == 0, "R0a every seed builds, settles and seats");
    check(all_band, "R0b STRUCTURAL: every seed opens on the industrial band (campaign_band_from_world is a constant)");
    check(all_open, "R0c STRUCTURAL: no nation holds a node at generation (nothing writes nation_tech before play)");
    check(all_seat, "R0d every nation's pool and queue are empty at the seat (the settle's handover)");
    check(any_complete, "R0e the scripted queue completes nodes");
    if (twice) check(all_same, "R0f the whole run is byte-identical twice, per seed");

    // PACING (RESEARCH.md § Cost; the targets the conversion is tuned to). May
    // FAIL until the conversion is set; reported, never weakened.
    const double frac   = src_n > 0 ? static_cast<double>(src_done) / src_n : 0.0;
    const double med_q  = median_of(q_src);
    const double fast_q = pct(q_src, 0.10); // the p90-fastest nation
    std::printf("\n  PACING over %d nations with a source (%d without): %d of %d (%.1f%%) reach DG-PR-EX-A\n"
                "  within %d quarters; median quarters %.1f; the fastest decile (p10) %.0f.\n",
                src_n, total - src_n, src_done, src_n, 100.0 * frac, quarters, med_q, fast_q);
    std::printf("  quarters-to-major (never = %d): p10 %.0f  p25 %.0f  p50 %.0f  p75 %.0f  p90 %.0f\n",
                quarters + 1, pct(q_src, 0.1), pct(q_src, 0.25), pct(q_src, 0.5), pct(q_src, 0.75),
                pct(q_src, 0.9));
    std::printf("  live RP/quarter: p10 %.1f  p50 %.1f  p90 %.1f  max %.1f | line spend/quarter: p50 %.2f  p90 %.2f\n",
                pct(rp_src, 0.1), pct(rp_src, 0.5), pct(rp_src, 0.9), pct(rp_src, 1.0),
                pct(spend_src, 0.5), pct(spend_src, 0.9));
    constexpr double k_min_reach = 0.90;
    // The targets scale with the RP unit: set at 100 RP a unit (16 quarters, median 8-12, p10 >= 4),
    // and Ben's 200 (an age is ~80 years) doubles them. --quarters should be 16 x the scale.
    // RE-PINNED (Ben, 2026-11-10, NR-1214): median 6-10 and p10 >= 2.5 x scale. Cause: nations
    // owning their ground (the 2026-10-24 wave, chiefly the fold, f1d05dfc) brought the first major
    // forward; pooled over the 16 library seeds the median read 15-19 and p10 5-7 at scale 2 from
    // 2026-10-25 on, against the old 16-24 and 8.
    // RE-PINNED (Ben, 2026-11-13, BL-1650 free research): median 16-21 x scale (96-126 months at
    // scale 6). Cause: the free 100 RP base replaced the credit line; pooled over the 16 library
    // seeds the median read 112 months and p10 102, every nation reaching it, against 124 and 50.
    // RE-PINNED (Ben, 2026-12-02, BL-1778 research base 600): median 2.5-3.5 x scale (15-21 months
    // at scale 6), p10 >= 2 x scale. Cause: the base rose 100 -> 600 RP a month; pooled over the 16
    // library seeds the median read 16 months and p10 14, every nation reaching it, against 112 and 102.
    const double sc = used.rp_per_cost_unit / 100.0;
    double tree_units = 0.0;
    for (int n = 0; n < io::dg::node_count; ++n) tree_units += io::dg::nodes[static_cast<std::size_t>(n)].cost_units;
    const double tree_q = best_full > 0.0 ? tree_units * used.rp_per_cost_unit / best_full : -1.0;
    std::printf("  the richest nation, spending its whole research share every quarter, converts %.1f RP a quarter:\n"
                "  the whole tree (%.0f units, %.0f RP at the opening price; R4 runs the rising one) in %.0f quarters (%.1f years).\n",
                best_full, tree_units, tree_units * used.rp_per_cost_unit, tree_q, tree_q / static_cast<double>(k_econ_ticks_per_year));
    std::printf("  thresholds: >= %.0f%% reach it in %d; median in [%.0f, %.0f]; p10 >= %.0f\n",
                100.0 * k_min_reach, static_cast<int>(16 * sc), 2.5 * sc, 3.5 * sc, 2.0 * sc);
    check(quarters >= static_cast<int>(16 * sc) && frac >= k_min_reach,
          "R0g PACING: >= 90% of nations with a source reach their first ring-2 major in 16 x scale quarters");
    check(med_q >= 2.5 * sc && med_q <= 3.5 * sc, "R0h PACING: the median nation reaches it in 2.5-3.5 x scale quarters");
    check(fast_q >= 2.0 * sc, "R0i PACING: the fastest decile takes no fewer than ~2 x scale quarters");
}

// ---------------------------------------------------------------------------
// R4 — the age run (BL-1324, rising tech prices; RESEARCH.md § Cost, Ben
// 2026-10-15): prices rise through the age and RP grow with the economy, so the
// MEDIAN nation's interval between majors stays roughly level 1960 -> 2040.
// Every nation queues EVERY major, cheapest first (cost, then store index), so
// it researches without pause and meets the ring-4 costs only once the ring-2
// majors are held. Per decade: each nation's interval = the mean gap between
// its consecutive majors over those COMPLETED that decade (none = never,
// sorted last); the median over every nation of every seed; the richest (the
// nation with the largest economy measure that decade, per seed) beside it.
// Run: nation_tech_harness --age 80 --age-only [--seed-list ...] [--growth G] [--econ E]
// ---------------------------------------------------------------------------

struct age_nation
{
    std::vector<int>    major_q;  ///< The live quarter each major completed in, ascending.
    std::vector<double> economy;  ///< Per decade: mean economy measure (research_accrual::economy).
    std::vector<double> rp;       ///< Per decade: mean RP a quarter.
    std::vector<double> pop;      ///< Per decade: mean population (thousands) in the nation's centres.
    std::vector<double> bld;      ///< Per decade: mean staffed buildings standing on its ground (workforce-weighted).
    std::vector<double> treasury; ///< Per decade: mean treasury.
};

struct age_run
{
    std::string                     fail;
    std::map<entity_id, age_nation> nations;
    std::vector<double>             price;      ///< Per decade: the price index the decade's last quarter charged.
    std::vector<double>             price_mean; ///< Per decade: the mean index its quarters charged.
    std::uint64_t                   digest = 0;
    double                          secs   = 0.0;
    research_params                 params{};
};

age_run run_age(std::uint32_t seed, int years, const dial_override& ov)
{
    age_run out;
    const auto t0 = std::chrono::steady_clock::now();
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, wp, *start); }
    catch (const std::exception& e) { out.fail = std::string("world build threw: ") + e.what(); return out; }
    world& w = start->w;
    recipe_registry& reg = start->reg;
    {
        research_params rp = reg.research();
        if (ov.set_base) rp.base_rp_per_nation = ov.base;
        if (ov.set_lin)  rp.rp_per_research_credit = ov.lin;
        if (ov.set_sqrt) rp.rp_per_research_credit_sqrt = ov.sqrt_k;
        if (ov.set_unit) rp.rp_per_cost_unit = ov.unit;
        if (ov.set_growth) rp.price_growth_per_year = ov.growth;
        if (ov.set_econ)   rp.rp_per_economy_unit = ov.econ;
        reg.set_research(rp);
        out.params = rp;
    }
    run_app_validation_settle(w, reg);
    const spawn_seat_result seat = seat_player_corporation(w, seed, start->land.search.winner_score);
    if (seat.seated == null_entity) { out.fail = "no corporation seated"; return out; }

    // Every major, cheapest first (cost units, then store index).
    std::vector<int> majors;
    for (int n = 0; n < io::dg::node_count; ++n)
        if (io::dg::nodes[static_cast<std::size_t>(n)].t == io::dg::tier::major) majors.push_back(n);
    std::stable_sort(majors.begin(), majors.end(), [](int a, int b) {
        return io::dg::nodes[static_cast<std::size_t>(a)].cost_units
             < io::dg::nodes[static_cast<std::size_t>(b)].cost_units;
    });
    std::vector<entity_id> nids;
    for (const auto& kv : w.nations) nids.push_back(kv.first);
    std::sort(nids.begin(), nids.end());
    const std::size_t decades = static_cast<std::size_t>((years + 9) / 10);
    for (const entity_id nid : nids)
    {
        for (const int m : majors) enqueue_node(w, nid, m);
        age_nation& a = out.nations[nid];
        a.economy.assign(decades, 0.0);
        a.rp.assign(decades, 0.0);
        a.pop.assign(decades, 0.0);
        a.bld.assign(decades, 0.0);
        a.treasury.assign(decades, 0.0);
    }
    out.price.assign(decades, 1.0);
    out.price_mean.assign(decades, 0.0);
    std::map<entity_id, int> held_majors;

    const int first = k_app_validation_ticks;
    constexpr int k_econ_tick_days = ::k_econ_tick_days; // BL-1642: 30, a month;
    const int quarters = years * k_econ_ticks_per_year;
    for (int qtr = 1; qtr <= quarters; ++qtr)
    {
        const std::size_t d   = static_cast<std::size_t>((qtr - 1) / (10 * k_econ_ticks_per_year));
        const double      per = 1.0 / std::min(40, quarters - static_cast<int>(d) * 40);
        const int day = qtr * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = day;
        const settle_tick_result res = run_settle_tick(w, reg, first + (qtr - 1), day, /*spectating=*/false);
        out.price_mean[d] += static_cast<double>(research_price_ppm(w, reg.research())) / 1.0e6 * per;
        for (const research_accrual& r : res.report.research)
        {
            age_nation& a = out.nations[r.nation];
            a.rp[d]       += static_cast<double>(r.rp_milli) / 1000.0 * per;
            a.economy[d]  += r.economy * per;
            a.treasury[d] += static_cast<double>(w.nations.at(r.nation).treasury) * per;
            out.price[d]   = static_cast<double>(r.price_ppm) / 1.0e6;
        }
        std::map<entity_id, double> pop, bld;
        for (const auto& [cid, pc] : w.population_centres)
        {
            if (pc.razed) continue;
            const auto t = w.population_centre_tile.find(cid);
            if (t == w.population_centre_tile.end()) continue;
            const auto tn = w.tile_to_nation.find(t->second);
            if (tn != w.tile_to_nation.end()) pop[tn->second] += pc.population;
        }
        for (const auto& [bid, b] : w.buildings)
        {
            if (b.ticks_remaining > 0 || b.decommissioned || !(b.workforce_assigned > 0.0f)) continue;
            const auto tn = w.tile_to_nation.find(b.tile);
            if (tn != w.tile_to_nation.end()) bld[tn->second] += std::min(1.0f, b.workforce_assigned);
        }
        for (const entity_id nid : nids)
        {
            age_nation& a = out.nations[nid];
            a.pop[d] += pop[nid] * per;
            a.bld[d] += bld[nid] * per;
            int held = 0;
            if (const auto it = w.nation_tech.find(nid); it != w.nation_tech.end())
                for (const int m : majors) held += it->second.held.test(static_cast<std::size_t>(m)) ? 1 : 0;
            for (int k = held_majors[nid]; k < held; ++k) a.major_q.push_back(qtr);
            held_majors[nid] = held;
        }
    }
    out.digest = w.state_hash(w.current_day_tick);
    for (const auto& [nid, st] : w.nation_tech)
        out.digest = (out.digest * 1099511628211ull) ^ static_cast<std::uint64_t>(st.pool_milli)
                   ^ (static_cast<std::uint64_t>(st.held.count()) << 48);
    out.secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

void rows_r4(const std::vector<std::uint32_t>& seeds, int years, const dial_override& ov)
{
    std::printf("\nR4 the age run: %zu seeds, %d years; every nation queues every major, cheapest first\n",
                seeds.size(), years);
    const std::size_t decades = static_cast<std::size_t>((years + 9) / 10);
    constexpr double k_never = 1.0e9;
    // THE STANDARD MAJOR. The tree's whole cost over its majors: every node is
    // bought on the way to some major, so this is what a major costs on average,
    // its route included. A nation's STANDARD interval in a decade is that cost
    // at the decade's mean price over its mean RP a year: the price-against-RP
    // balance the ruling governs, free of which majors its queue happens to
    // reach that decade (the ring-4 turn, the queue order).
    double tree_units = 0.0;
    int    major_n    = 0;
    for (int n = 0; n < io::dg::node_count; ++n)
    {
        tree_units += io::dg::nodes[static_cast<std::size_t>(n)].cost_units;
        if (io::dg::nodes[static_cast<std::size_t>(n)].t == io::dg::tier::major) ++major_n;
    }
    const double std_units = tree_units / std::max(1, major_n);
    // The SCRIPTED interval: the mean gap (years) between a nation's consecutive
    // majors over those COMPLETED in the decade (the first from the age's open);
    // none completed = never (sorted last).
    std::vector<std::vector<double>> iv(decades), iv_rich(decades), sd(decades), sd_rich(decades),
                                     econ(decades), econ_rich(decades), rp(decades), rp_rich(decades),
                                     pop(decades), bld(decades), tre(decades);
    std::vector<double> price(decades, 1.0), price_mean(decades, 1.0);
    std::vector<double> total_majors;
    int fails = 0;
    research_params used{};
    for (const std::uint32_t s : seeds)
    {
        const age_run a = run_age(s, years, ov);
        if (!a.fail.empty()) { std::printf("  seed %u FAIL %s\n", s, a.fail.c_str()); ++fails; continue; }
        price      = a.price;
        price_mean = a.price_mean;
        used       = a.params;
        std::vector<double> seed_med(decades), seed_sd(decades);
        for (std::size_t d = 0; d < decades; ++d)
        {
            std::vector<double> this_seed, this_sd;
            double best_e = -1.0, best_iv = k_never, best_sd = k_never, best_rp = 0.0;
            for (const auto& [nid, n] : a.nations)
            {
                double sum = 0.0;
                int    cnt = 0;
                int    prev = 0;
                for (const int q : n.major_q)
                {
                    if (static_cast<std::size_t>((q - 1) / (10 * k_econ_ticks_per_year)) == d) { sum += (q - prev) / static_cast<double>(k_econ_ticks_per_year); ++cnt; }
                    prev = q;
                }
                const double v = cnt > 0 ? sum / cnt : k_never;
                const double s_iv = n.rp[d] > 0.0
                    ? std_units * used.rp_per_cost_unit * a.price_mean[d] / (4.0 * n.rp[d]) : k_never;
                iv[d].push_back(v);
                sd[d].push_back(s_iv);
                this_seed.push_back(v);
                this_sd.push_back(s_iv);
                econ[d].push_back(n.economy[d]);
                rp[d].push_back(n.rp[d]);
                pop[d].push_back(n.pop[d]);
                bld[d].push_back(n.bld[d]);
                tre[d].push_back(n.treasury[d]);
                if (n.economy[d] > best_e) { best_e = n.economy[d]; best_iv = v; best_sd = s_iv; best_rp = n.rp[d]; }
            }
            iv_rich[d].push_back(best_iv);
            sd_rich[d].push_back(best_sd);
            econ_rich[d].push_back(best_e);
            rp_rich[d].push_back(best_rp);
            seed_med[d] = pct(this_seed, 0.5);
            seed_sd[d]  = pct(this_sd, 0.5);
        }
        for (const auto& [nid, n] : a.nations) total_majors.push_back(static_cast<double>(n.major_q.size()));
        std::printf("  seed %-10u nations %2zu  digest %016llx (%.0f s)\n    median standard interval by decade:",
                    s, a.nations.size(), static_cast<unsigned long long>(a.digest), a.secs);
        for (const double v : seed_sd)
            v >= k_never ? std::printf("  never") : std::printf(" %5.1f", v);
        std::printf("\n    median scripted interval by decade:");
        for (const double v : seed_med)
            v >= k_never ? std::printf("  never") : std::printf(" %5.1f", v);
        std::printf("\n");
    }
    std::printf("  dials: base %.4g  sqrt %.4g  unit %.4g  price growth %.4g/yr  economy %.4g RP/credit\n",
                used.base_rp_per_nation, used.rp_per_research_credit_sqrt, used.rp_per_cost_unit,
                used.price_growth_per_year, used.rp_per_economy_unit);
    const auto fiv = [](double v) {
        char b[16];
        // >= half: median_of averages a "never" with a finite middle value.
        if (v >= k_never / 2) std::snprintf(b, sizeof b, " never");
        else              std::snprintf(b, sizeof b, "%6.2f", v);
        return std::string(b);
    };
    std::printf("\n  years between majors, every nation of every seed pooled. STANDARD = a tree-average major (%.1f units)\n"
                "  at the decade's mean price over the nation's RP; SCRIPTED = the gaps its cheapest-first queue\n"
                "  actually completed. Richest = the nation with the largest economy measure, median over seeds.\n",
                std_units);
    std::printf("  decade     price | std med  std rich | scr med  scr p25  scr rich | econ med  econ rich | RP/q med  RP/q rich | pop(k) med  bld med  treasury med\n");
    std::vector<double> med(decades, k_never), smed(decades, k_never);
    for (std::size_t d = 0; d < decades; ++d)
    {
        med[d]  = pct(iv[d], 0.5);
        smed[d] = pct(sd[d], 0.5);
        std::printf("  %4zu-%4zu  %5.2f | %s   %s | %s  %s   %s | %8.0f  %9.0f | %8.1f  %9.1f | %10.0f  %7.1f  %12.0f\n",
                    1960 + 10 * d, 1970 + 10 * d, price[d], fiv(smed[d]).c_str(), fiv(median_of(sd_rich[d])).c_str(),
                    fiv(med[d]).c_str(), fiv(pct(iv[d], 0.25)).c_str(), fiv(median_of(iv_rich[d])).c_str(),
                    median_of(econ[d]), median_of(econ_rich[d]), median_of(rp[d]), median_of(rp_rich[d]),
                    median_of(pop[d]), median_of(bld[d]), median_of(tre[d]));
    }
    std::printf("  majors held at the close: p10 %.0f  p50 %.0f  p90 %.0f  max %.0f (of %d)\n",
                pct(total_majors, 0.1), pct(total_majors, 0.5), pct(total_majors, 0.9), pct(total_majors, 1.0),
                major_n);
    const auto flat = [&](const std::vector<double>& m) {
        for (std::size_t d = 1; d < m.size(); ++d)
            if (!(m[d] < k_never && m[d - 1] < k_never) || m[d] > m[d - 1] * 1.25 || m[d] < m[d - 1] * 0.75)
                return false;
        return true;
    };
    check(fails == 0, "R4a every seed builds, settles, seats and runs the age");
    check(flat(smed), "R4b PACING: the median nation's STANDARD interval (price against RP) moves within +/-25% decade to decade");
    // Reported, never weakened: the scripted interval also carries the tree's
    // ring-4 turn and the opening treasury's drawdown, which no price dial moves.
    check(flat(med), "R4c PACING (scripted queue): the median nation's completed-major interval moves within +/-25% decade to decade");
}

// ---------------------------------------------------------------------------
// R7 — the AI age run (BL-1275 review, Ben 2026-10-15): no script — every
// nation's queue is filled by the research AI (spectated, so the seat's nation
// too) for Y years. Measures what RESEARCH.md § Cost asks of the scorer: the
// median nation's first ring-2 major in about five years, majors at roughly
// steady intervals; and how the pick-one pairs split across nations.
// Run: nation_tech_harness --ai Y --age-only [--seed-list ...]
//      [--relief K] [--unlock U] [--cluster C] [--majorw M]   (scorer dials)
// ---------------------------------------------------------------------------

struct ai_dials
{
    bool  set_relief = false, set_unlock = false, set_cluster = false, set_major = false;
    float relief = 0.0f, unlock = 0.0f, cluster = 0.0f, major = 0.0f;
};

struct ai_nation
{
    std::vector<int>  major_q; ///< Live quarter each major completed in.
    std::vector<int>  held_d;  ///< Nodes held at each decade's close.
    std::vector<bool> side;    ///< Per pair: true = the higher-index side held.
    std::vector<bool> any;     ///< Per pair: either side held.
};

struct ai_run
{
    std::string                    fail;
    std::map<entity_id, ai_nation> nations;
    std::uint64_t                  digest = 0;
    double                         secs   = 0.0;
};

ai_run run_ai_age(std::uint32_t seed, int years, const dial_override& ov, const ai_dials& ad,
                  const std::vector<std::pair<int, int>>& pairs)
{
    ai_run out;
    const auto t0 = std::chrono::steady_clock::now();
    lua_state lua;
    world_params wp;
    wp.seed = seed;
    auto start = std::make_unique<app_start_world>();
    try { build_app_start_world(lua, wp, *start); }
    catch (const std::exception& e) { out.fail = std::string("world build threw: ") + e.what(); return out; }
    world& w = start->w;
    recipe_registry& reg = start->reg;
    {
        research_params rp = reg.research();
        if (ov.set_base) rp.base_rp_per_nation = ov.base;
        if (ov.set_sqrt) rp.rp_per_research_credit_sqrt = ov.sqrt_k;
        if (ov.set_unit) rp.rp_per_cost_unit = ov.unit;
        if (ov.set_growth) rp.price_growth_per_year = ov.growth;
        if (ov.set_econ)   rp.rp_per_economy_unit = ov.econ;
        reg.set_research(rp);
        nation_ai_params np = reg.nation_ai();
        if (ad.set_relief)  np.research_relief_rp      = ad.relief;
        if (ad.set_unlock)  np.research_unlock_relief  = ad.unlock;
        if (ad.set_cluster) np.research_cluster_relief = ad.cluster;
        if (ad.set_major)   np.research_major_relief   = ad.major;
        reg.set_nation_ai(np);
    }
    run_app_validation_settle(w, reg);
    const spawn_seat_result seat = seat_player_corporation(w, seed, start->land.search.winner_score);
    if (seat.seated == null_entity) { out.fail = "no corporation seated"; return out; }

    std::vector<entity_id> nids;
    for (const auto& kv : w.nations) nids.push_back(kv.first);
    std::sort(nids.begin(), nids.end());
    std::vector<int> majors;
    for (int n = 0; n < io::dg::node_count; ++n)
        if (io::dg::nodes[static_cast<std::size_t>(n)].t == io::dg::tier::major) majors.push_back(n);
    std::map<entity_id, int> held_majors;

    const int first = k_app_validation_ticks;
    constexpr int k_econ_tick_days = ::k_econ_tick_days; // BL-1642: 30, a month;
    for (int qtr = 1; qtr <= years * k_econ_ticks_per_year; ++qtr)
    {
        const int day = qtr * k_econ_tick_days;
        advance_orbits(w, static_cast<double>(k_econ_tick_days));
        w.current_day_tick = day;
        run_settle_tick(w, reg, first + (qtr - 1), day, /*spectating=*/true);
        for (const entity_id nid : nids)
        {
            ai_nation& a = out.nations[nid];
            const auto it = w.nation_tech.find(nid);
            int held = 0;
            if (it != w.nation_tech.end())
                for (const int m : majors) held += it->second.held.test(static_cast<std::size_t>(m)) ? 1 : 0;
            for (int k = held_majors[nid]; k < held; ++k) a.major_q.push_back(qtr);
            held_majors[nid] = held;
            if (qtr % (10 * k_econ_ticks_per_year) == 0 || qtr == years * k_econ_ticks_per_year)
                a.held_d.push_back(it != w.nation_tech.end() ? static_cast<int>(it->second.held.count()) : 0);
        }
    }
    for (const entity_id nid : nids)
    {
        ai_nation& a = out.nations[nid];
        const auto it = w.nation_tech.find(nid);
        for (const auto& [lo, hi] : pairs)
        {
            const bool l = it != w.nation_tech.end() && it->second.held.test(static_cast<std::size_t>(lo));
            const bool h = it != w.nation_tech.end() && it->second.held.test(static_cast<std::size_t>(hi));
            a.any.push_back(l || h);
            a.side.push_back(h);
        }
    }
    out.digest = w.state_hash(w.current_day_tick);
    for (const auto& [nid, st] : w.nation_tech)
        out.digest = (out.digest * 1099511628211ull) ^ static_cast<std::uint64_t>(st.pool_milli)
                   ^ (static_cast<std::uint64_t>(st.held.count()) << 48);
    out.secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return out;
}

void rows_r7(const std::vector<std::uint32_t>& seeds, int years, const dial_override& ov, const ai_dials& ad)
{
    const nation_ai_params np{};
    std::printf("\nR7 the AI age run: %zu seeds, %d years, every nation's queue filled by the research AI (spectated)\n"
                "  scorer dials: relief %.0f RP/unit  unlock %.3g  cluster %.3g  major %.3g  (defaults %.0f %.3g %.3g %.3g)\n",
                seeds.size(), years,
                ad.set_relief ? ad.relief : np.research_relief_rp, ad.set_unlock ? ad.unlock : np.research_unlock_relief,
                ad.set_cluster ? ad.cluster : np.research_cluster_relief, ad.set_major ? ad.major : np.research_major_relief,
                np.research_relief_rp, np.research_unlock_relief, np.research_cluster_relief, np.research_major_relief);
    std::vector<std::pair<int, int>> pairs;
    for (int n = 0; n < io::dg::node_count; ++n)
    {
        const int ex = io::dg::nodes[static_cast<std::size_t>(n)].excludes;
        if (ex > n) pairs.push_back({n, ex});
    }
    const double k_never = 1.0e9;
    std::vector<double> first_y, gap_y;
    const std::size_t decades = static_cast<std::size_t>((years + 9) / 10);
    std::vector<std::vector<double>> majors_in(decades), held_at(decades);
    std::vector<int> side_hi(pairs.size(), 0), side_any(pairs.size(), 0);
    int fails = 0;
    bool det = true;
    for (const std::uint32_t s : seeds)
    {
        const ai_run a = run_ai_age(s, years, ov, ad, pairs);
        if (!a.fail.empty()) { std::printf("  seed %u FAIL %s\n", s, a.fail.c_str()); ++fails; continue; }
        std::vector<double> sf;
        for (const auto& [nid, n] : a.nations)
        {
            const double f = n.major_q.empty() ? k_never : n.major_q.front() / static_cast<double>(k_econ_ticks_per_year);
            first_y.push_back(f);
            sf.push_back(f);
            for (std::size_t i = 1; i < n.major_q.size(); ++i) gap_y.push_back((n.major_q[i] - n.major_q[i - 1]) / static_cast<double>(k_econ_ticks_per_year));
            for (std::size_t d = 0; d < decades; ++d)
            {
                int c = 0;
                for (const int q : n.major_q) c += static_cast<std::size_t>((q - 1) / (10 * k_econ_ticks_per_year)) == d ? 1 : 0;
                majors_in[d].push_back(c);
                if (d < n.held_d.size()) held_at[d].push_back(n.held_d[d]);
            }
            for (std::size_t p = 0; p < pairs.size(); ++p)
            {
                side_any[p] += n.any[p] ? 1 : 0;
                side_hi[p]  += n.side[p] ? 1 : 0;
            }
        }
        std::printf("  seed %-10u nations %2zu  median first major %5.2f y  digest %016llx (%.0f s)\n",
                    s, a.nations.size(), median_of(sf), static_cast<unsigned long long>(a.digest), a.secs);
        if (s == seeds.front())
        {
            const ai_run b = run_ai_age(s, years, ov, ad, pairs);
            det = b.fail.empty() && b.digest == a.digest;
        }
    }
    const double med_first = median_of(first_y);
    std::printf("  first ring-2... major (years after the open): p10 %.2f  p25 %.2f  MEDIAN %.2f  p75 %.2f  p90 %.2f\n",
                pct(first_y, 0.1), pct(first_y, 0.25), med_first, pct(first_y, 0.75), pct(first_y, 0.9));
    std::printf("  years between consecutive majors: p25 %.2f  median %.2f  p75 %.2f\n",
                pct(gap_y, 0.25), median_of(gap_y), pct(gap_y, 0.75));
    std::printf("  per decade (median nation): majors completed | nodes held at the close\n");
    for (std::size_t d = 0; d < decades; ++d)
        std::printf("    %4zu-%4zu  %4.1f (p90 %4.1f) | %5.1f\n", 1960 + 10 * d, 1970 + 10 * d,
                    median_of(majors_in[d]), pct(majors_in[d], 0.9), median_of(held_at[d]));
    int split = 0, taken_pairs = 0;
    for (std::size_t p = 0; p < pairs.size(); ++p)
    {
        const auto& lo = io::dg::nodes[static_cast<std::size_t>(pairs[p].first)];
        const auto& hi = io::dg::nodes[static_cast<std::size_t>(pairs[p].second)];
        const int n_hi = side_hi[p], n_lo = side_any[p] - side_hi[p];
        std::printf("  pair %-12s / %-12s  %3d took %s, %3d took %s\n", lo.id, hi.id, n_lo, lo.id, n_hi, hi.id);
        if (side_any[p] > 0) ++taken_pairs;
        if (n_hi > 0 && n_lo > 0) ++split;
    }
    check(fails == 0, "R7a every seed builds, settles, seats and runs the age with the AI");
    check(det, "R7b the AI age run is byte-identical twice (first seed)");
    // BL-1486 cold review: no pair taken by the horizon is a FAILURE, not a pass —
    // "nations diverge" cannot be read off pairs nobody reached. The message says which.
    std::printf("  pick-one pairs: %d of %zu taken by the horizon, %d taken both ways\n",
                taken_pairs, pairs.size(), split);
    check(taken_pairs > 0 && split > 0,
          taken_pairs == 0 ? "R7c nations diverge on the pick-one pairs (none diverge: NO pair was taken by the horizon)"
          : split == 0     ? "R7c nations diverge on the pick-one pairs (none diverge: every pair taken went one way)"
                           : "R7c nations diverge on the pick-one pairs (some pair taken both ways)");
    // RESEARCH.md § Cost: the median nation's first ring-2 major in about five
    // years. Reported against a 4-6 year band; never weakened.
    check(med_first >= 4.0 && med_first <= 6.0, "R7d PACING: the median nation's first major lands in about five years (4-6)");
}

// ---------------------------------------------------------------------------
// ESS — BL-1613 the Early Space tree's surfaces: the verb, the queue edits and
// the projection over the tail, the modifier fold, the rival picker
// ---------------------------------------------------------------------------

corp_command es_cmd(entity_id actor, corp_verb verb, std::uint32_t order)
{
    corp_command c;
    c.corp  = actor;
    c.verb  = verb;
    c.order = order;
    return c;
}

void rows_es_surfaces(const recipe_registry& reg)
{
    std::printf("\nESS the Early Space tree's surfaces (BL-1613)\n");
    const research_params& rp = reg.research();
    const int rocketry = node("DG-NE-MK-D");
    const int quest    = early_space_branch_key_node(0);
    const int major    = quest >= 0 ? io::dg::nodes[static_cast<std::size_t>(quest)].groups[0][0] : -1;
    const int root     = es_node("ES-PR-IP-T1");
    const int t2       = es_node("ES-PR-IP-T2");
    const int a1       = es_node("ES-PR-IP-A1");

    // The seat's nation, past the gate and keyed for In-Situ Propellant.
    const auto seated = [&](bool gate) {
        fixture f = make_fixture();
        f.w.player_entity = f.nation; // BL-1407: the player IS its nation
        f.w.current_econ_tick = k_campaign_settle_ticks;
        auto& st = f.w.nation_tech[f.nation];
        st.held.set(static_cast<std::size_t>(rocketry));
        st.held.set(static_cast<std::size_t>(major));
        if (gate)
            stage_ground(f, true, 5.0f);
        return f;
    };

    // ESS1 the verb, validated as untrusted: every refusal mutates nothing.
    {
        fixture g = seated(false);
        const std::uint64_t h = g.w.state_hash(0);
        const corp_command_result locked =
            apply_corp_command(g.w, reg, es_cmd(g.nation, corp_verb::queue_space_research, static_cast<std::uint32_t>(root)));
        check(locked == corp_command_result::rejected_state && g.w.state_hash(0) == h
                  && g.w.nation_tech[g.nation].es_queue.empty(),
              "ESS1 before the gate the verb is refused (rejected_state), nothing mutated");

        fixture f = seated(true);
        const std::uint64_t hf = f.w.state_hash(0);
        const bool bad_order =
            apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research,
                                                static_cast<std::uint32_t>(io::es::node_count))) == corp_command_result::rejected_invalid
            && apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research, 0xFFFFFFFFu)) == corp_command_result::rejected_invalid
            && apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::unqueue_space_research,
                                                   static_cast<std::uint32_t>(io::es::node_count))) == corp_command_result::rejected_invalid;
        check(bad_order && f.w.state_hash(0) == hf, "ESS1b an out-of-tree order is rejected_invalid, whole, nothing mutated");
        const bool not_seat =
            apply_corp_command(f.w, reg, es_cmd(f.other, corp_verb::queue_space_research, static_cast<std::uint32_t>(root)))
            == corp_command_result::rejected_state;
        check(not_seat && f.w.state_hash(0) == hf, "ESS1c a nation that is not the seat may not queue through the verb");
        const bool unkeyed =
            apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research,
                                                static_cast<std::uint32_t>(es_node("ES-ST-SF-T1"))))
            == corp_command_result::rejected_state;
        check(unkeyed && f.w.state_hash(0) == hf, "ESS1d an unkeyed branch's node is refused past the gate, nothing mutated");
    }

    // ESS2-ESS4 the verb queues; unqueue, remove-last and clear cover the tail.
    {
        fixture f = seated(true);
        std::vector<std::uint16_t> plan;
        const enqueue_result pre = preview_enqueue_early_space(f.w, f.nation, a1, &plan, rp);
        const std::uint64_t h = f.w.state_hash(0);
        check(pre == enqueue_result::queued && plan.size() == 3 && f.w.state_hash(0) == h,
              "ESS2 the preview plans Remote Prospecting with two requirements ahead, mutating nothing");
        const corp_command_result q =
            apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research, static_cast<std::uint32_t>(a1)));
        const auto& st = f.w.nation_tech[f.nation];
        check(q == corp_command_result::applied && st.es_queue == plan && st.queue.empty(),
              "ESS2b the verb queues exactly the previewed plan on the Early Space tail");
        check(apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research, static_cast<std::uint32_t>(t2)))
                  == corp_command_result::rejected_state,
              "ESS2c a node already queued is refused (rejected_state)");

        const std::vector<std::uint16_t> deps = queued_early_space_dependents(f.w, f.nation, t2);
        const corp_command_result u =
            apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::unqueue_space_research, static_cast<std::uint32_t>(t2)));
        check(deps.size() == 2 && u == corp_command_result::applied && st.es_queue.size() == 1 && st.es_queue[0] == root,
              "ESS3 unqueue takes Cryogenics II off with Remote Prospecting, which needs it; Cryogenics I stays");
        const std::uint64_t h3 = f.w.state_hash(0);
        check(apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::unqueue_space_research, static_cast<std::uint32_t>(a1)))
                      == corp_command_result::rejected_state
                  && f.w.state_hash(0) == h3,
              "ESS3b unqueue of a node not queued is refused, nothing mutated");

        // One logical queue: a Digitisation entry, then the tail.
        enqueue_node(f.w, f.nation, node("DG-ST-FO-T1"));
        apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::queue_space_research, static_cast<std::uint32_t>(t2)));
        const std::vector<int> arr = project_queue_arrivals(f.w, f.nation, rp);
        bool ordered = arr.size() == st.queue.size() + st.es_queue.size() && arr.size() == 3;
        for (std::size_t i = 0; ordered && i < arr.size(); ++i)
            ordered = arr[i] > 0 && (i == 0 || arr[i] >= arr[i - 1]);
        std::printf("     arrivals (quarters): %d %d %d\n", arr.size() > 0 ? arr[0] : -9,
                    arr.size() > 1 ? arr[1] : -9, arr.size() > 2 ? arr[2] : -9);
        check(ordered, "ESS4 the projection covers the tail: one arrival per entry, Digitisation first, all finite, in order");

        apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::unqueue_research, unqueue_last));
        check(st.queue.size() == 1 && st.es_queue.size() == 1 && st.es_queue[0] == root,
              "ESS4b Remove last drops the tail's last entry first (the last of the one queue)");
        check(apply_corp_command(f.w, reg, es_cmd(f.nation, corp_verb::clear_research, 0)) == corp_command_result::applied
                  && st.queue.empty() && st.es_queue.empty(),
              "ESS4c Clear empties both halves");
        fixture e = seated(true);
        enqueue_early_space_node(e.w, e.nation, root, rp);
        check(apply_corp_command(e.w, reg, es_cmd(e.nation, corp_verb::clear_research, 0)) == corp_command_result::applied
                  && e.w.nation_tech[e.nation].es_queue.empty(),
              "ESS4d Clear applies to a queue holding only an Early Space entry");
    }

    // ESS5 the modifier fold: Early Space rows reach nation_scalar.
    {
        fixture f = seated(true);
        effect_target prop;
        prop.resource = static_cast<int>(resource_type::propellant);
        effect_target steel;
        steel.resource = static_cast<int>(resource_type::steel);
        const float before = nation_scalar(f.w, f.nation, modifier_subject::processing_rate, prop, 1.0f);
        auto& st = f.w.nation_tech[f.nation];
        st.es_held.set(static_cast<std::size_t>(root));
        st.es_held.set(static_cast<std::size_t>(t2));
        const float after = nation_scalar(f.w, f.nation, modifier_subject::processing_rate, prop, 1.0f);
        const float other = nation_scalar(f.w, f.nation, modifier_subject::processing_rate, steel, 1.0f);
        const float node_only = early_space_node_scalar_at(root, modifier_subject::processing_rate, prop);
        std::printf("     propellant throughput %.6f -> %.6f; one node %.6f\n", static_cast<double>(before),
                    static_cast<double>(after), static_cast<double>(node_only));
        // `before` carries the fixture's held Digitisation rows (its major's propellant
        // throughput); the Early Space rows fold after them, multiplying.
        check(std::fabs(after - before * 1.01f * 1.01f) < 1e-5f && other == 1.0f
                  && std::fabs(node_only - 1.01f) < 1e-6f,
              "ESS5 held Cryogenics I+II fold +1% propellant throughput each into nation_scalar; other goods untouched");
        fixture bare = make_fixture();
        bare.w.nation_tech[bare.nation].es_held.set(static_cast<std::size_t>(root));
        check(std::fabs(nation_scalar(bare.w, bare.nation, modifier_subject::processing_rate, prop, 1.0f) - 1.01f) < 1e-6f,
              "ESS5b a nation holding ONLY Early Space nodes still folds them (no Digitisation short-circuit)");
    }

    // ESS6 the rival picker weighs Early Space nodes once the gate is met.
    {
        const auto rival = [&](bool gate, bool all_dg) {
            fixture f = make_fixture();
            f.w.player_entity = f.other; // `nation` is AI-run
            f.w.current_econ_tick = k_campaign_settle_ticks;
            auto& st = f.w.nation_tech[f.nation];
            if (all_dg)
                st.held.set();
            st.held.set(static_cast<std::size_t>(rocketry));
            st.held.set(static_cast<std::size_t>(major));
            if (gate)
                stage_ground(f, true, 5.0f);
            return f;
        };
        fixture f = rival(true, true);
        const research_ai_pick pk = choose_research_node(f.w, reg, f.nation, reg.nation_ai());
        std::printf("     every Digitisation node held, gate met: pick %s (early_space %d, %d candidates, score %lld)\n",
                    pk.node < 0 ? "(none)" : (pk.early_space ? io::es::nodes[static_cast<std::size_t>(pk.node)].id
                                                             : io::dg::nodes[static_cast<std::size_t>(pk.node)].id),
                    pk.early_space ? 1 : 0, pk.candidates, static_cast<long long>(pk.score_milli));
        check(pk.node >= 0 && pk.early_space && io::es::nodes[static_cast<std::size_t>(pk.node)].is_root,
              "ESS6 with the Digitisation tree done and the gate met, the rival picks an Early Space root");
        std::vector<research_ai_pick> picks;
        const int queued = run_nation_research_ai(f.w, reg, false, &picks);
        const auto& st = f.w.nation_tech[f.nation];
        check(queued == 1 && st.queue.empty() && st.es_queue.size() == 1 && static_cast<int>(st.es_queue[0]) == pk.node,
              "ESS6b the quarterly pass queues it on the Early Space tail");
        check(!research_queue_idle(f.w, f.nation, rp) && run_nation_research_ai(f.w, reg, false, nullptr) == 0,
              "ESS6c a live Early Space entry keeps the queue busy: one node at a time");
        fixture f2 = rival(true, true);
        run_nation_research_ai(f2.w, reg, false, nullptr);
        check(f2.w.state_hash(0) == f.w.state_hash(0), "ESS6d the Early Space pick is deterministic (same state_hash)");

        fixture g = rival(false, true);
        const research_ai_pick none = choose_research_node(g.w, reg, g.nation, reg.nation_ai());
        check(none.node < 0 && !none.early_space, "ESS6e gate unmet and the Digitisation tree done: nothing to pick");
        fixture h = rival(true, false);
        const std::uint64_t hb = h.w.state_hash(0);
        const research_ai_pick mixed = choose_research_node(h.w, reg, h.nation, reg.nation_ai());
        fixture hn = rival(false, false);
        const research_ai_pick dg_only = choose_research_node(hn.w, reg, hn.nation, reg.nation_ai());
        std::printf("     early tree, gate met: %d candidates (gate unmet: %d)\n", mixed.candidates, dg_only.candidates);
        check(mixed.candidates > dg_only.candidates && h.w.state_hash(0) == hb,
              "ESS6f with the gate met the Early Space roots join the candidates; the pick writes nothing");

        // A lapsed gate leaves a tail-only queue idle, so the nation keeps picking.
        fixture l = rival(true, true);
        run_nation_research_ai(l.w, reg, false, nullptr);
        for (auto& [mid, m] : l.w.markets)
            m.inventory[static_cast<std::size_t>(resource_type::propellant)] = 0.0f;
        check(research_queue_idle(l.w, l.nation, rp), "ESS6g a tail locked by a lapsed gate reads idle");
    }
}

} // namespace

int main(int argc, char** argv)
{
    int  seed_count = 16;
    int  age_years  = 0;     // BL-1324: --age Y runs R4 over Y years (80 = the age)
    bool age_only   = false; // --age-only: skip the fixture rows and R0
    bool r0_only    = false; // --r0-only (BL-1561): skip the fixture and live rows, run R0 alone
    int  quarters   = 96; // 16 x the RP-unit scale (600 / 100; BL-1642: was 32 at 200)
    bool twice      = true;
    dial_override ov;
    ai_dials ad;
    int ai_years = 0; // BL-1275: --ai Y runs R7 over Y years
    std::vector<std::uint32_t> seeds;
    bool fixture_only = false; // --fixture-only: R1-R3, R5, T1-T3, R6 and nothing generated
    bool quote_running = false; // --quote-running: only the running-plant quote rows, seed 1
    for (int i = 1; i < argc; ++i)
    {
        const bool more = i + 1 < argc;
        if (!std::strcmp(argv[i], "--seeds") && more) seed_count = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--fixture-only")) fixture_only = true; // BL-1432 review
        else if (!std::strcmp(argv[i], "--quote-running")) quote_running = true;
        else if (!std::strcmp(argv[i], "--seed-list") && more) seeds = parse_list(argv[++i]);
        else if (!std::strcmp(argv[i], "--quarters") && more) quarters = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--once")) twice = false;
        else if (!std::strcmp(argv[i], "--base") && more) { ov.set_base = true; ov.base = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--lin") && more)  { ov.set_lin = true; ov.lin = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--sqrt") && more) { ov.set_sqrt = true; ov.sqrt_k = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--unit") && more) { ov.set_unit = true; ov.unit = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--growth") && more) { ov.set_growth = true; ov.growth = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--econ") && more)   { ov.set_econ = true; ov.econ = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--age") && more)    age_years = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--age-only"))       age_only = true;
        else if (!std::strcmp(argv[i], "--r0-only"))        r0_only = true;
        else if (!std::strcmp(argv[i], "--ai") && more)     ai_years = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--relief") && more)  { ad.set_relief = true;  ad.relief  = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--unlock") && more)  { ad.set_unlock = true;  ad.unlock  = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--cluster") && more) { ad.set_cluster = true; ad.cluster = static_cast<float>(std::atof(argv[++i])); }
        else if (!std::strcmp(argv[i], "--majorw") && more)  { ad.set_major = true;   ad.major   = static_cast<float>(std::atof(argv[++i])); }
        else
        {
            std::fprintf(stderr, "usage: nation_tech_harness [--seeds N | --seed-list a,b] [--quarters Q] [--once]"
                                 " [--base X] [--lin Y] [--sqrt Z] [--unit U] [--growth G] [--econ E]"
                                 " [--age Y] [--age-only] [--ai Y] [--relief K] [--unlock U] [--cluster C] [--majorw M]\n");
            return 2;
        }
    }

    if (quote_running)
    {
        lua_state lua;
        world_params wp;
        wp.seed = 1;
        auto start = std::make_unique<app_start_world>();
        build_app_start_world(lua, wp, *start);
        run_app_validation_settle(start->w, start->reg);
        rows_quote_running(start->w, start->reg);

        // Q3: what a row carries is what the tick filed, on real ticks.
        double rows = 0.0, filed = 0.0;
        int plants = 0;
        for (int tick = 0; tick < 2; ++tick)
        {
            const economy_report rep = run_economy_step(start->w, start->reg);
            for (const building_report& br : rep.buildings)
            {
                if (br.type != building_type::processing_facility)
                    continue;
                ++plants;
                for (std::size_t r = 0; r < resource_count; ++r)
                    rows += static_cast<double>(br.wanted[r]) + br.suppressed[r];
            }
            for (const auto& [key, wants] : rep.processor_wants)
                for (const float v : wants)
                    filed += static_cast<double>(v);
        }
        std::printf("  Q3 %d plant rows over 2 ticks: rows carry %.6f, processor_wants %.6f\n", plants, rows, filed);
        check(plants > 0 && filed > 0.0 && std::fabs(rows - filed) < 1.0e-3 * filed,
              "Q3 the rows' filed wants sum to the tick's processor_wants");
        std::printf("\n%d failure(s)\n", g_failures);
        return g_failures == 0 ? 0 : 1;
    }

    std::printf("nation_tech_harness (BL-1273): %d nodes in the Digitisation tree\n", io::dg::node_count);
    if (!age_only && !r0_only)
    {
    rows_r1();
    rows_r2();
    rows_r3();
    rows_es(); // BL-1612
    rows_r5();
    {
        // The real data layer, as app::load_economy loads it: the audit checks
        // unlock and scope names against the registry the game runs on.
        lua_state lua;
        lua.load("scripts/recipes.lua");
        lua.load("scripts/economy.lua");
        lua.load("scripts/world_gen.lua");
        recipe_registry reg;
        reg.load_from_lua(lua);
        rows_t1(reg);
        rows_t2(reg);
        rows_t4(reg); // BL-1966
        rows_deeds(reg); // BL-1968
        rows_r6(reg);
        rows_es_surfaces(reg); // BL-1613
        // BL-1432 review: Alarm's capability factors are authored as the level
        // they SETTLE AT, and the loader derives the per-tick weight as level x
        // alarm_decay_per_tick, so a decay retune keeps the authored level.
        {
            const sentiment_params& sp = reg.sentiment();
            const auto w_of = [&sp](sentiment_factor_kind k) {
                return sp.factors[static_cast<std::size_t>(k)].alarm;
            };
            const float r = sp.alarm_decay_per_tick;
            std::printf("\nT3 the Alarm capability weights (economy.sentiment): decay %.6f; "
                        "tell %.9f, facility %.9f, border %.9f per tick\n", r,
                        w_of(sentiment_factor_kind::technology_visible),
                        w_of(sentiment_factor_kind::facility_visible),
                        w_of(sentiment_factor_kind::border_force));
            check(r > 0.0f
                      && w_of(sentiment_factor_kind::technology_visible) == static_cast<float>(1.0 * r)
                      && w_of(sentiment_factor_kind::facility_visible) == static_cast<float>(2.0 * static_cast<double>(r))
                      && w_of(sentiment_factor_kind::border_force) == static_cast<float>(1.0 * r),
                  "T3a each capability factor's per-tick weight is its authored settled level "
                  "(tell 1/point, facility 2, border 1/1000 men) x alarm_decay_per_tick");
        }
    }
    if (!fixture_only)
    {
        // Curated seeds for the rows a hand fixture cannot route: the overland
        // rows on the first (28, the fastest build), then seeds in turn until
        // one carries a ported leg for the handling split (found, or made by
        // planting Ports at coastal market centres — rows_t2_live).
        bool ported = false;
        bool first_live = true;
        for (const std::uint32_t s : { 28u, 40u, 12u, 9u, 43u })
        {
            ported = rows_t2_live(s, first_live);
            first_live = false;
            if (ported) break;
        }
        check(ported, "T2s a ported leg was priced on a curated seed, found or planted (the handling split was measured)");
    }
    if (!fixture_only && (seed_count > 0 || !seeds.empty()))
        rows_r5_live(28); // BL-1324 review: fresh-settle and just-loaded projection rows
    } // !age_only

    if (seeds.empty() && seed_count > 0)
    {
        seeds = library_seeds("docs/generation/seed_library.json");
        if (static_cast<int>(seeds.size()) > seed_count) seeds.resize(static_cast<std::size_t>(seed_count));
        if (seeds.empty()) { std::printf("  FAIL  no library seeds found\n"); ++g_failures; }
    }
    if (!seeds.empty() && !age_only)
        rows_r0(seeds, quarters, twice, ov);
    if (!seeds.empty() && age_years > 0)
        rows_r4(seeds, age_years, ov);
    if (!seeds.empty() && ai_years > 0)
        rows_r7(seeds, ai_years, ov, ad);

    std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "PASS" : "FAIL", g_failures,
                g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
