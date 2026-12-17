#include "selection_panel.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px, px_const

#include "core/battle_dispatch_text.hpp" // battle_phase_word — SHARED with BL-468's dispatches
#include "construction_sites.hpp"
#include "missile_panel.hpp" // BL-1431: the unit card's missile section
#include "world/artillery.hpp" // BL-1643: artillery_range_tiles, artillery_traits
#include "world/resource_names.hpp"
#include "world/battle_system.hpp"      // active_battle, read_battle_phase (BL-469)

#include "building_state.hpp" // BL-1239: the one running-state classification (hover card, Production, Status)
#include "charts.hpp"
#include "circum_assets.hpp"   // BL-1590: the satellite/station card
#include "circum_units.hpp"    // BL-1609: the space-unit card
#include "space_ledger.hpp"     // BL-1792: the station element
#include "construction_panel.hpp" // building_group_name - the aim of the open-in-ledger button
#include "diplomacy_ledger.hpp"   // open_declaration - the front card's Answer door
#include "world/war.hpp"          // war_between - the front card's unanswered war; at_war, truce_between
#include "world/fronts.hpp"       // current_fronts - the nation card's fronts
#include "world/sentiment.hpp"    // sentiment_toward - the nation card's reading of the player
#include "world/stance.hpp"       // is_hostile, are_friends - the nation card's stance word

#include "foldout_column.hpp" // shell fold-out column host (shared with the ledgers)
#include "fonts.hpp"          // font_title / font_label — the header's title and kind (BL-1781)
#include "style.hpp"          // the chrome tokens (STYLE.md § 3)
#include "hover_card.hpp"     // glyph_tooltip - the labour bars' hovers (BL-1727)
#include "chrome_type.hpp"    // BL-1781: the cards' titles, labels, table headers (STYLE.md § 4)
#include "format.hpp"         // fmt::credits — the god-view corp readout (BL-408)
#include "hex_render.hpp"      // draw_tile_neighbourhood — the card's zoomed tile view
#include "front_view.hpp"      // BL-1427: the front card, Assign to front
#include "icons.hpp"
#include "market_ledger.hpp"   // market_city_name — a building's market, by city
#include "nav_pane.hpp"        // close_all_panels — the card's doors onto the fold-out column
#include "pinned_panel.hpp"     // pin_header_reserve — BL-1695, header rows keep the pin clear
#include "army_group_ui.hpp"    // BL-1737: select_army_group, sync_army_group_selection
#include "world/army_groups.hpp" // BL-1737: army_group_name, army_groups_of
#include "presentation.hpp"
#include "selection.hpp"
#include "text_fit.hpp"
#include "view_nav.hpp"

#include "world/budget_system.hpp"    // compute_building_opex / body_mean_habitability (BL-162 estimate)
#include "world/import_rule.hpp"      // import_makers_scope: what each body makes (BL-1921)
#include "world/building_profit.hpp" // per-building profitability estimate (BL-074)
#include "world/condition_set.hpp"   // condition_text — the contract card's predicate (BL-577)
#include "world/corp_ai.hpp"         // corp_reserve_floor / corp_should_have_buffer — god-view corp readout (BL-408)
#include "world/economy_system.hpp" // economy_report (workforce cap, BL-069)
#include <optional>
#include <unordered_map>
#include "world/site_quote.hpp"       // BL-1857: the Money column's forecast
#include "haul_bill_view.hpp"        // BL-1843: the bill's cover and a tile's route, shared with the lens
#include "world/lp_bill.hpp"          // BL-1843: lp_bill_status_of, lp_depot_cover_steps
#include "world/market_clearing.hpp"
#include "world/construction.hpp"    // demolish path (the building element's Demolish)
#include "world/logistics.hpp"       // invalidate_logistics_caches (idle/resume flips the anchor set)
#include "world/logistic_points.hpp" // BL-1522: rig_supply_port_tile - a rig's own port in reach
#include "world/placement_rules.hpp" // buildable-type validity + stack capacity
#include "world/population_generation.hpp" // k_population_for_scale (BL-1776: the promotion rows)
#include "world/province.hpp"        // BL-534: province membership + BL-513 building ceiling
#include "world/settlement.hpp"      // BL-785: region_domain_of - the three-domain word for a water tile
#include "world/recipe_registry.hpp" // recipe/economics lookups for the building element
#include "world/survey_system.hpp"
#include "world/space_effects.hpp" // BL-1820: the prospecting rate
#include "lander_panel.hpp"       // BL-1926: Launch Lander on the body element
#include "prospect_view.hpp"      // BL-1610: deposits hidden until prospected
#include "world/trade.hpp"           // building_trade_points — a trade building's method line (BL-1321)
#include "player_side.hpp"          // BL-1406: is_player_side
#include "world/nation_tech.hpp"     // BL-593: recipe_unlocked — the door filters what the gate would refuse
#include "world/corp_command.hpp" // refit_check / refit_credit_cost: the unit card's Refit menu (2026-10-27)
#include "world/market_found.hpp" // BL-1841: found_market_check, found_market_goods - the Found market press
#include "world/unit_roster.hpp"  // corp_stockpile_total - the Found market press's materials line
#include "unit_designer.hpp"     // the unit card's type name opens the designer
#include "stat_grid.hpp"         // BL-1454: the unit and unit group cards' stat grid
#include "unit_art.hpp"          // BL-1454: the unit card's portrait is the class image
#include "world/unit_designs.hpp" // unit_land_class, unit_design_stale
#include "world/unit_roster.hpp" // campaign hire gate + roster table (BL-324); also the Soldier card's Roster page name lookup

#include "rail_tool.hpp" // BL-1255: the Track / Railway Station rows
#include "road_tool.hpp" // BL-1370: the crossings a road row may arm
#include <map> // BL-434: group -> representative-candidate lookup in draw_construction_ledger_body

#include <imgui.h>

#include <algorithm> // std::min/clamp (build rate), std::nth_element (top-decile production)
#include <array>     // tile-metric cache (per-resource p90 slots)
#include <cmath>     // std::ceil (construction ETA), std::pow/log10/floor (nice_ceil axis)
#include <cstddef>   // std::ptrdiff_t (nth_element iterator offset)
#include "wing_card.hpp" // BL-1450: the wing card
#include "ship_card.hpp" // BL-1534: the ship card
#include "rocket_panel.hpp" // BL-1925: the Launchpad's section
#include "station_model.hpp" // BL-1810: the station drawn in the locator
#include "ship_model.hpp"    // BL-1825: a selected ship drawn in the locator
#include <cstdio>    // std::snprintf (tile coord caption + chart labels)
#include <cfloat>    // FLT_MAX (net-profit PlotLines auto-scale)
#include <cstring>   // std::strcmp (header title/kind de-dup)
#include <cctype>    // std::tolower - the Build here search
#include <string>    // ticks_label / construction_status
#include <set>
#include <vector>    // top-decile production sample (top_decile_production)

namespace ui {

namespace {

// The Market ledger's price history, handed in each frame (`set_selection_market_history`):
// the market card's graphs and the building card's good rows read it.
const market_plot_history* g_market_history = nullptr;

// --- Analog construction status (BL-095 task E) ------------------------------
// The mirror of `run_construction`'s rate — `ui::read_construction` and its status
// helpers — lives in construction_panel.hpp and is called from here.
//
// It USED to live here as well, a second private copy beside the Construction
// ledger's, and BL-1342 is what two copies cost: both had drifted off the sim
// (reading the per-tick FLOW where the sim draws the persistent STOCK, with no
// capacity row and no fair-price ceiling), so the card promised "ETA 2 qtr" over
// a build that had not moved in quarters. `construction.md` § "Construction is
// durative and material-gated" names mirroring `run_construction`'s formula as
// the contract, and a contract with two implementations has none.

// Headline label for a selected entity. Bodies carry a name; the other kinds
// have none, so their kind doubles as the title and the stat block supplies the
// distinguishing detail (coordinates, host body, etc.).
const char* selection_title(const world& w, selection_kind kind, entity_id id)
{
    switch (kind)
    {
        case selection_kind::body:        return w.bodies.at(id).name.c_str();
        case selection_kind::building:    return building_type_name(w.buildings.at(id).type);
        case selection_kind::tile:        return "Tile";
        case selection_kind::market:
        {
            // BL-1694: a market titles by its city (market_city_name), the name every
            // other surface gives it. One buffer: the header reads it this frame only.
            static std::string title;
            title = market_city_name(w, id);
            return title.c_str();
        }
        case selection_kind::unit:        return "Unit";
        case selection_kind::nation:      return w.nations.at(id).name.c_str();
        case selection_kind::corporation: return "Corporation"; // BL-1407: never selected
        case selection_kind::none:        return "Nothing";
    }
    return "?";
}

// BL-068 competitor layout: the Selection panel for a *rival* building. Public
// facts only (type, owner, location) plus explicit teaching rows that render the
// withheld channel (production) as a visible 'private' placeholder, so
// the asymmetry is legible rather than a silent omission. The panel never leaks
// more than the hover card's facts; markets remain the sanctioned public channel.
//
// BL-408: under spectator god view (@p god_view) the 'private' row opens into
// the real values — same rows, real numbers — so the lift reads as exactly the
// redaction coming off, not as a different panel. Everything shown is plain world
// state the UI already holds a const ref to; the blackboard export never runs
// through here.
void draw_rival_building_summary(const world& w, const recipe_registry& reg,
                                 entity_id id, bool god_view)
{
    const auto it = w.buildings.find(id);
    if (it == w.buildings.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }
    const building_component& b = it->second;

    // Owner corporation (public) — the building type already heads the panel.
    // BL-1407: the owner is the building's NATION (public).
    if (const auto nit = w.nations.find(owner_nation_of(w, id)); nit != w.nations.end())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                           "Owner: %s%s", nit->second.name.c_str(),
                           b.state_idle ? " \xc2\xb7 idle: treasury short" : "");

    if (god_view)
    {
        // Production: what it runs and at what staffing.
        if (b.type == building_type::extraction_site)
            ImGui::Text("Production:  %s \xc2\xb7 %s workers",
                        resource_name(b.target_resource),
                        fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());
        else if (const recipe* r = reg.get_recipe(b.recipe); r != nullptr)
            ImGui::Text("Production:  %s \xc2\xb7 %s workers",
                        r->display_name.c_str(),
                        fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());
        else
            ImGui::Text("Production:  %s workers",
                        fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());

        // BL-1265: no corporation holds a stockpile — production lands on the
        // shelf of the market whose catchment holds the building and is sold
        // there. The god-view row names that market; the shelf itself is a
        // public read on the Market ledger.
        if (w.tiles.count(b.tile) != 0)
        {
            const entity_id mkt = market_for_tile(w, b.tile);
            if (mkt != null_entity)
                ImGui::Text("Sells into:  %s", market_city_name(w, mkt).c_str());
        }
        ImGui::TextDisabled("Competitor \xe2\x80\x94 god view");
        return;
    }

    // Withheld channels as explicit 'private' teaching rows: the grey value makes
    // the asymmetry legible rather than a silent omission. Markets stay the
    // sanctioned public channel, so the player infers output from price, not here.
    ImGui::TextDisabled("Production:  private");
}

// Survey section for a selected body (BL-067). Keyed on the body's survey phase:
// hidden → how a body is mapped; scanning → mapping and prospecting progress and
// what prospects it now; surveyed → a settled note. It orders nothing: the
// dispatched probe is retired (BL-1639 (retire survey probe)), and mapping then
// prospecting is the one route to a body's ground (DISCOVERY.md).
void draw_survey_section(const world& w, entity_id body_id)
{
    const auto bit = w.bodies.find(body_id);
    if (bit == w.bodies.end() || bit->second.type == body_type::star)
        return;
    const survey_state s = seat_survey_of(w, viewing_seat(w), body_id); // BL-1882: the viewer's own

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Survey");

    switch (s.phase)
    {
        case survey_phase::surveyed:
            ImGui::TextDisabled("Surveyed.");
            break;
        case survey_phase::scanning:
            {
                // BL-1610 (DISCOVERY.md § Mapping, then prospecting): mapped from
                // orbit, prospected on the ground — both steps' progress, and what
                // is prospecting now (BL-1820: a month, its rate; BL-1798: mapping
                // counts regions, prospecting provinces).
                const body_survey_knowledge* k = survey_knowledge_of(w, viewing_nation(w), body_id);
                int mapped = 0, total = s.regions_total;
                if (k != nullptr)
                {
                    mapped = k->regions_mapped;
                    total  = k->regions_total;
                }
                const survey_province_tally pt = survey_province_counts(w, viewing_nation(w), body_id);
                const int prospected = pt.prospected;
                ImGui::Text("Mapped %d/%d from orbit", mapped, total);
                ImGui::Text("Prospected %d/%d on the ground (provinces)", prospected, pt.total);
                // The prospectors space_effects.cpp steps and their rate (BL-1820:
                // the rule's own read, Survey satellites included).
                const space_prospect_rate_info pri = space_prospect_rate(w, viewing_nation(w), body_id);
                const int ground = pri.rovers;
                // A body not yet partitioned (pt.total 0) has nothing prospected and
                // partitions at its first prospect; mapped ground waits on a prospector.
                if (pt.total > 0 && prospected >= pt.mapped)
                    ImGui::TextDisabled("%s", prospected < pt.total ? "Prospecting waits for mapping."
                                                                    : "Every province prospected.");
                else if (mapped == 0)
                    ImGui::TextDisabled("Prospecting waits for mapping.");
                else if (ground > 0)
                    ImGui::TextDisabled("Prospecting: %d on the ground, %d province%s a month.", ground,
                                        pri.rate, pri.rate == 1 ? "" : "s");
                else
                    ImGui::TextDisabled("Land a rover here to prospect.");
                break;
            }
        case survey_phase::hidden:
        {
            // BL-1639: the dispatched probe is retired - a body is mapped from orbit.
            ImGui::TextDisabled("Unmapped.");
            ImGui::TextDisabled("Map it from orbit: a Survey satellite at one of its nodes,");
            ImGui::TextDisabled("or a station Observatory with it in comms coverage.");
            break;
        }
    }
}

// Commercial-activity section for a selected body (BL-089). The activity fog is
// independent of the survey fog: this reads the player's *commercial* reach, keyed
// on body_activity_visibility. Unknown → outside the network; known/visible → a
// coarse public market pulse (no internals — production/stockpiles stay private);
// known_stale → a greyed "gone cold" note.
void draw_activity_section(const world& w, entity_id body_id)
{
    const auto bit = w.bodies.find(body_id);
    if (bit == w.bodies.end() || bit->second.type == body_type::star)
        return;

    const activity_vis av = body_activity_visibility_for(w, viewing_seat(w), body_id, w.current_day_tick);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Commercial activity");

    if (av == activity_vis::unknown)
    {
        ImGui::TextDisabled("Outside your trade network - no market data.");
        return;
    }
    if (av == activity_vis::known_stale)
    {
        ImGui::TextDisabled("Route gone cold - last market read is stale.");
        return;
    }

    // Known / visible: a coarse public market pulse from throughput (supply+demand)
    // across the body's markets. Deliberately imprecise — a strategy read, not a
    // ledger; internals stay private (BL-068).
    float throughput = 0.0f;
    for (const auto& [mid, mk] : w.markets)
    {
        if (mk.body != body_id)
            continue;
        for (std::size_t r = 0; r < resource_count; ++r)
            throughput += mk.supply[r] + mk.demand[r];
    }
    const char* level = (throughput > 400.0f) ? "busy"
                      : (throughput > 120.0f) ? "steady"
                                              : "quiet";
    ImGui::Text("Market pulse: %s", level);
    if (av == activity_vis::visible)
        ImGui::TextDisabled("Live lane / your presence.");
}

} // namespace

// --- The province building-availability table (BL-534) -----------------------
//
// Ben ruled the grain explicitly on 2026-08-22: PER PROVINCE THROUGHOUT, not per
// tile with a province figure in the footer. So every number here is a province
// number, and the selected tile serves only to name which province is meant.
//
// "Maximum buildings" for a resource is the province's PLACEMENT CAPACITY for it:
// summed stack_capacity over the member tiles that would actually accept an
// extraction site targeting it. It is deliberately computed through the same
// can_place_in_world / stack_capacity the placement seam uses, rather than
// re-deriving "a deposit is here so a mine could go here" — the two would drift,
// and a table that disagrees with what the build button will let you do is worse
// than no table.
namespace {

struct province_build_row
{
    resource_type resource;
    int           built = 0;   ///< Extraction sites in the province targeting it.
    int           max   = 0;   ///< Placement slots the province has for it.
    float         deposit = 0.0f; ///< Summed deposit across member tiles (a stock, BL-1312).
};

struct province_build_table
{
    bool  known    = false;    ///< False when the tile has no province at all.
    int   standing = 0;        ///< Buildings of EVERY type standing (BL-513).
    int   ceiling  = -1;       ///< The province total ceiling; -1 is UNKNOWN, not "full".
    std::vector<province_build_row> rows;
};

province_build_table province_builds(const world& w, entity_id tile_id)
{
    province_build_table t;
    const uint32_t pid = w.provinces.province_of(tile_id);
    if (pid == 0) return t;
    const province* pr = w.provinces.find(pid);
    if (pr == nullptr) return t;

    t.known    = true;
    t.standing = province_buildings_standing(w, pid);
    t.ceiling  = province_building_ceiling(w, pid);

    std::array<int, resource_count> built{};
    std::array<int, resource_count> cap{};
    std::array<float, resource_count> dep{};
    built.fill(0);
    cap.fill(0);
    dep.fill(0.0f);

    // What stands. Extraction sites only: this table answers "what can I dig
    // here", and a port or a hub has no target resource to file under.
    for (const auto& [bid, bc] : w.buildings)
    {
        if (bc.type != building_type::extraction_site) continue;
        if (w.provinces.province_of(bc.tile) != pid)    continue;
        const auto ri = static_cast<std::size_t>(bc.target_resource);
        if (ri < resource_count) ++built[ri];
    }

    // What could stand. One pass over the member tiles; a resource with no
    // deposit anywhere in the province never enters the table at all, so the
    // list is the province's own geology rather than the full 38-row roster.
    for (const entity_id tid : pr->tiles)
    {
        const auto it = w.tiles.find(tid);
        if (it == w.tiles.end()) continue;
        const tile_component& tc = it->second;
        const bool readable = tile_deposits_readable(w, tc); // BL-1610: prospected ground only
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (tc.resource_deposit[r] <= 0.0f || !readable) continue;
            dep[r] += tc.resource_deposit[r];
            const auto rt = static_cast<resource_type>(r);
            // placement_result converts to bool by design (BL-071), so the plain
            // negation is the idiomatic call — it carries no `ok` enumerator, only
            // an ok() accessor. Only four resources are extractable at all today,
            // and can_place is what knows that, so this table inherits the roster
            // rather than restating it.
            if (!placement_rules::can_place(tc, building_type::extraction_site, rt))
                continue;
            cap[r] += placement_rules::stack_capacity(tc, building_type::extraction_site, rt);
        }
        // The deposit-agnostic routes (stack cap 1: no richness): a Well on fresh
        // water (BL-1198) and a Fishing Wharf on the coast (BL-168). Without them
        // a standing Well read "water 1/0".
        if (placement_rules::is_well_site(w, tid, resource_type::water)
            && placement_rules::can_place(tc, building_type::extraction_site, resource_type::water))
            cap[static_cast<std::size_t>(resource_type::water)] += 1;
        if (placement_rules::is_wharf_site(w, tid, resource_type::agricultural_produce)
            && placement_rules::can_place(tc, building_type::extraction_site, resource_type::agricultural_produce))
            cap[static_cast<std::size_t>(resource_type::agricultural_produce)] += 1;
    }

    for (std::size_t r = 0; r < resource_count; ++r)
        if (cap[r] > 0 || built[r] > 0)
            t.rows.push_back({ static_cast<resource_type>(r), built[r], cap[r], dep[r] });

    // Richest DEPOSIT first (BL-1312: the table merged the former Deposits
    // section, whose order was this); room left breaks a tie. Stable over the
    // resource-index order the rows were built in, so the order is pinned.
    std::stable_sort(t.rows.begin(), t.rows.end(),
              [](const province_build_row& a, const province_build_row& b)
              {
                  if (a.deposit != b.deposit) return a.deposit > b.deposit;
                  return (a.max - a.built) > (b.max - b.built);
              });
    return t;
}

// BL-1857 (SELECTION.md § The profit row; Ben, 2026-12-10): NEXT month's figures for the
// building card's Money column. Each member of the stack is asked the door's quote as a
// RUNNING plant (`quote_site`, running = the member: its real staffing, supply and
// condition, its own last-month footprint taken out of the market), and the stack's
// figures are summed. Per good, the quantity is the member's recipe at the quoted run
// and the value is what the quote priced it at, so the rows sum to the quote.
struct money_forecast
{
    bool            has = false;
    building_profit p;
    std::array<float, resource_count> out_qty{}, out_val{}, in_qty{}, in_val{};
    bool            starved  = false;                    ///< A member cannot get an input.
    resource_type   short_of = resource_type::iron_ore;  ///< The first such input.
};

/// Add @p b's maintenance goods to the stack's summed reading @p sum.
void add_upkeep_goods(building_profit& sum, const building_profit& b)
{
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        sum.upkeep_qty[r] += b.upkeep_qty[r];
        sum.upkeep_val[r] += b.upkeep_val[r];
    }
    sum.upkeep_cost += b.upkeep_cost;
}

money_forecast quote_stack_forecast(world& w, const recipe_registry& reg, site_quote_context& cx,
                                    const economy_report& report, const std::vector<entity_id>& members)
{
    money_forecast f;
    const import_makers_scope import_scope(w, reg); // one walk for every quote below
    for (const entity_id m : members)
    {
        const auto mit = w.buildings.find(m);
        if (mit == w.buildings.end())
            continue;
        const building_component& mb = mit->second;
        // A member that will not run next month (mothballed, still building) costs
        // next month what it cost this one: its upkeep reading, no output.
        if (mb.decommissioned || mb.ticks_remaining > 0)
        {
            const building_profit lp = estimate_building_reading(w, reg, report, m);
            if (!lp.has_data)
                continue;
            f.has = true;
            f.p.has_data     = true;
            f.p.maintenance += lp.maintenance;
            f.p.wages       += lp.wages;
            f.p.haul        += lp.haul;
            continue;
        }
        const float cover = site_lp_cover(w, mb.tile);
        const site_quote q = quote_site(w, reg, cx, mb.tile, mb.type, mb.target_resource, mb.recipe,
                                        cover, m, &mb);
        if (!q.profit.has_data)
            continue;
        f.has = true;
        f.p.has_data     = true;
        f.p.revenue     += q.profit.revenue;
        f.p.input_cost  += q.profit.input_cost;
        f.p.maintenance += q.profit.maintenance;
        f.p.wages       += q.profit.wages;
        f.p.haul        += q.profit.haul;
        f.p.topup       += q.profit.topup; // BL-1925: a Rocket Works' loss its nation covers
        f.p.power_qty   += q.profit.power_qty;
        f.p.power_cost  += q.profit.power_cost;
        add_upkeep_goods(f.p, q.profit);
        // PRODUCTION.md § Power is an input: its row among the inputs (its cost is
        // already inside the quote's input_cost).
        {
            constexpr std::size_t pw = static_cast<std::size_t>(resource_type::power);
            f.in_qty[pw] += q.profit.power_qty;
            f.in_val[pw] += q.profit.power_cost;
        }
        if (q.starved && !f.starved)
        {
            f.starved  = true;
            f.short_of = q.short_of;
        }

        // The run the quote priced, recovered from its own revenue: the quote's revenue
        // is the run times each output's posted price, times the price share.
        const entity_id mid = market_for_tile(w, mb.tile);
        const auto      kit = w.markets.find(mid);
        if (kit == w.markets.end() || q.price_share <= 0.0f || q.profit.revenue <= 0.0f)
            continue;
        const auto posted = [&](std::size_t r) {
            return kit->second.price[r] > 0.0f ? kit->second.price[r] : kit->second.base_price[r];
        };
        if (mb.type == building_type::extraction_site)
        {
            const std::size_t r = static_cast<std::size_t>(mb.target_resource);
            const float unit = posted(r) * q.price_share;
            if (unit > 0.0f)
            {
                f.out_qty[r] += q.profit.revenue / unit;
                f.out_val[r] += q.profit.revenue;
            }
            // PRODUCTION.md § Extraction methods (BL-1867): its method's inputs.
            if (const recipe* m2 = reg.extraction_method(mb.recipe); m2 != nullptr)
                for (std::size_t i = 0; i < resource_count; ++i)
                    if (m2->inputs[i] > 0.0f)
                    {
                        f.in_qty[i] += m2->inputs[i] * q.profit.method_units;
                        f.in_val[i] += m2->inputs[i] * q.profit.method_units
                                     * method_input_unit_cost(w, reg, kit->second, i);
                    }
        }
        else if (const recipe* rc = reg.get_recipe(mb.recipe);
                 rc != nullptr && mb.type == building_type::processing_facility)
        {
            float per_run = 0.0f;
            for (std::size_t r = 0; r < resource_count; ++r)
                per_run += rc->outputs[r] * posted(r);
            const float run = per_run > 0.0f ? q.profit.revenue / (per_run * q.price_share) : 0.0f;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (rc->outputs[r] > 0.0f)
                {
                    f.out_qty[r] += rc->outputs[r] * run;
                    f.out_val[r] += rc->outputs[r] * run * posted(r) * q.price_share;
                }
                if (rc->inputs[r] > 0.0f)
                {
                    f.in_qty[r] += rc->inputs[r] * run;
                    f.in_val[r] += rc->inputs[r] * run * q.input_unit[r];
                }
            }
        }
    }
    return f;
}

/// The forecast for the stack @p id stands in, cached UI-side: computed once per
/// economy tick (the cache empties when the tick, the report, the building count or
/// the logistics generation moves) and keyed on the building id. Read-only: the only
/// state it writes is its own quote context's memo.
const money_forecast& building_money_forecast(world& w, const recipe_registry& reg,
                                              const economy_report& report, entity_id id,
                                              const std::vector<entity_id>& members)
{
    static struct
    {
        bool                  built = false;
        int                   tick = 0;
        const economy_report* report = nullptr;
        std::size_t           buildings = 0;
        std::uint64_t         generation = 0;
        std::optional<site_quote_context>             cx;
        std::unordered_map<entity_id, money_forecast> by_id;
    } s;
    if (!s.built || s.tick != w.current_econ_tick || s.report != &report
        || s.buildings != w.buildings.size() || s.generation != w.logistics_cache_generation)
    {
        s.built      = true;
        s.tick       = w.current_econ_tick;
        s.report     = &report;
        s.buildings  = w.buildings.size();
        s.generation = w.logistics_cache_generation;
        s.by_id.clear();
        s.cx.reset();
    }
    if (const auto it = s.by_id.find(id); it != s.by_id.end())
        return it->second;
    if (!s.cx.has_value())
        s.cx.emplace(make_site_quote_context(w, reg, &report));
    return s.by_id.emplace(id, quote_stack_forecast(w, reg, *s.cx, report, members)).first->second;
}

} // namespace

// The expanded building card's PROFIT ROW (BL-1312 round 2; SELECTION.md § The
// building element's layout, item 1 — Ben, 2026-10-13). LEFT, a short "Net, 6 mo."
// line chart; RIGHT, the net profit per quarter as one figure coloured by sign,
// with expenses per quarter below it as one figure whose hover splits it into
// input cost / maintenance / wages (NR-248). The revenue-against-stacked-expenses
// column chart retired: one number says what the column pair said, in a fraction
// of the height. A Tick is a quarter (BL-095), so the per-tick estimate IS the
// per-quarter figure. BL-1857 (Ben, 2026-12-10): the column now shows NEXT month's
// forecast (`building_money_forecast`); the realised last-month figures, estimates
// against the pooled market (building_profit.hpp), are in the hovers.
//
// @p net_out / @p exp_out (optional): the two figures as drawn, for the verify readout.
void draw_haul_formula_tooltip(world& w, const recipe_registry& reg, entity_id id); // BL-1852, below

void draw_building_profit(const world& w, const recipe_registry& reg,
                          const economy_report& report, entity_id id,
                          std::string* net_out, std::string* exp_out, ui_state* ui)
{
    // BL-1852 (SELECTION.md § The building element's layout, Ben 2026-12-08): THE MONEY
    // COLUMN, a table. Net / building over Net, each coloured by sign; then one row per
    // good - each output, then each input - with its glyph and name, the month's
    // quantity, the unit price and the total; then wages, maintenance and haul. A good
    // row's hover is that good's row of the Market ledger's Goods table, and a press on
    // it opens the ledger there. Every figure is per month (one economy tick is a month)
    // and the whole stack's. The Haul row's hover is the bill's formula with this
    // building's own terms and its route (`draw_haul_formula_tooltip`).
    //
    // THE WHOLE STACK (Ben, 2026-12-08): every figure is the total across the buildings of
    // this stack - one building's reading understated a stack of several - with "Net /
    // building" over "Net" the one per-building figure. Each member's reading is its own
    // (`estimate_building_reading`), summed. A processing building's stack is its PRODUCT's
    // (one building per product): every processor on a tile shares one building_type, so the
    // type-keyed stack would sum a Food Processor with the tile's other products.
    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    std::vector<entity_id> members;
    const auto sb = w.buildings.find(id);
    if (sb != w.buildings.end())
    {
        const building_component& bb = sb->second;
        const recipe*             rc = bb.type == building_type::processing_facility ? reg.get_recipe(bb.recipe) : nullptr;
        if (rc != nullptr)
            members = product_stack_members(w, reg, bb.tile, rc->group);
        else if (bb.type != building_type::processing_facility)
            members = placement_rules::stack_members(w, bb.tile, bb.type, bb.target_resource);
    }
    if (std::find(members.begin(), members.end(), id) == members.end())
        members = {id};
    building_profit p;
    float made_sum = 0.0f; // the stack's summed output this month
    for (const entity_id m : members)
    {
        const building_profit mp = estimate_building_reading(w, reg, report, m);
        if (!mp.has_data)
            continue;
        p.has_data     = true;
        p.revenue     += mp.revenue;
        p.input_cost  += mp.input_cost;
        p.maintenance += mp.maintenance;
        p.wages       += mp.wages;
        p.haul        += mp.haul;
        p.topup       += mp.topup; // BL-1925
        p.power_qty   += mp.power_qty;
        p.power_cost  += mp.power_cost;
        p.method_units += mp.method_units;
        add_upkeep_goods(p, mp);
        if (const auto rit = report.building_row.find(m);
            rit != report.building_row.end() && rit->second < report.buildings.size())
            made_sum += report.buildings[rit->second].output_quantity;
    }
    const int n_members = static_cast<int>(members.size());
    // BL-1857 (Ben, 2026-12-10): the column shows NEXT month - the stack's forecast,
    // cached once per economy tick - and last month's actuals (`p`) move to the hovers.
    // Before any forecast can be asked the column falls back to last month, said so.
    const money_forecast& fc = building_money_forecast(const_cast<world&>(w), reg, report, id, members);
    if ((!p.has_data && !fc.has) || sb == w.buildings.end())
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Run an economy month to estimate.");
        ImGui::PopTextWrapPos();
        return;
    }
    const building_component& bb = sb->second;
    const bool            forecast = fc.has;
    const building_profit& shown   = forecast ? fc.p : p;
    const float last_exp = p.input_cost + p.maintenance + p.upkeep_cost + p.wages + p.haul;

    const float       net   = shown.net();
    const float       exp   = shown.input_cost + shown.maintenance + shown.upkeep_cost + shown.wages + shown.haul;
    const std::string net_s = fmt::rate(net, "mo");
    const std::string exp_s = fmt::credits(exp) + " / mo";
    // A figure under 10 cr keeps two decimals: a 0.22 cr haul must not read as nothing.
    const auto cost = [](float v) {
        if (std::fabs(v) >= 10.0f)
            return fmt::credits(v);
        char buf[32];
        std::snprintf(buf, sizeof buf, "Cr %.2f", static_cast<double>(v));
        return std::string(buf);
    };

    // THE GOOD ROWS, from the same figures the reading is valued at (`estimate_building_profit`:
    // the stack's reported output split by the recipe, at the posted price of the market the
    // tile clears in; an input its shelf holds none of was bought at the import price, 1.5x
    // the quantity).
    const entity_id mid = market_for_tile(w, bb.tile);
    const auto      mit = w.markets.find(mid);
    const auto price_of = [&](std::size_t r) {
        if (mit == w.markets.end())
            return 0.0f;
        return mit->second.price[r] > 0.0f ? mit->second.price[r] : mit->second.base_price[r];
    };
    struct good_row { resource_type r; float qty; float unit; bool input; bool imported; bool upkeep = false; };
    std::vector<good_row> goods;
    if (bb.type == building_type::extraction_site)
    {
        goods.push_back({bb.target_resource, made_sum, price_of(static_cast<std::size_t>(bb.target_resource)), false, false});
        // Its method's inputs, named even at nothing drawn: a mechanised site its market
        // cannot supply shows the rows it is short of (PRODUCTION.md § Extraction methods).
        if (const recipe* m2 = reg.extraction_method(bb.recipe); m2 != nullptr)
            for (std::size_t r = 0; r < resource_count; ++r)
                if (m2->inputs[r] > 0.0f)
                    goods.push_back({static_cast<resource_type>(r), m2->inputs[r] * p.method_units,
                                     mit != w.markets.end() ? method_input_unit_cost(w, reg, mit->second, r) : 0.0f, true,
                                     mit != w.markets.end() && shelf_imports(w, reg, mit->second, r)});
    }
    else if (const recipe* rec = reg.get_recipe(bb.recipe); rec != nullptr && bb.type == building_type::processing_facility)
    {
        float total = 0.0f;
        for (const float o : rec->outputs)
            total += o;
        const float runs = total > 0.0f ? made_sum / total : 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (rec->outputs[r] > 0.0f)
                goods.push_back({static_cast<resource_type>(r), rec->outputs[r] * runs, price_of(r), false, false});
        const price_band_params& band = reg.price_band();
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (rec->inputs[r] <= 0.0f)
                continue;
            const bool imp = mit != w.markets.end() && shelf_imports(w, reg, mit->second, r);
            const float unit = imp ? import_price(mit->second, r, band.import_mult, band.ceil_mult) * k_import_quantity_mult
                                   : price_of(r);
            goods.push_back({static_cast<resource_type>(r), rec->inputs[r] * runs, unit, true, imp});
        }
    }
    // PRODUCTION.md § Power is an input: the power the stack drew, an input row like any
    // other, at the price it was billed at.
    if (p.power_qty > 0.0f)
        goods.push_back({resource_type::power, p.power_qty, p.power_cost / p.power_qty, true, false});
    // Those rows are LAST month's; they move to each row's hover. The rows drawn are
    // the forecast's: the stack's quoted run per good, at the price the quote put on it.
    std::vector<good_row> last_goods = goods;
    if (forecast)
    {
        goods.clear();
        for (int pass = 0; pass < 2; ++pass) // outputs, then inputs
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                const bool  in  = pass == 1;
                const float qty = in ? fc.in_qty[r] : fc.out_qty[r];
                const float val = in ? fc.in_val[r] : fc.out_val[r];
                // A good the stack's recipes name shows even at a zero run (a starved
                // plant reads its rows at nothing), so the column keeps its shape.
                bool named = qty > 0.0f;
                for (const good_row& lg : last_goods)
                    named = named || (lg.r == static_cast<resource_type>(r) && lg.input == in);
                if (!named)
                    continue;
                goods.push_back({static_cast<resource_type>(r), qty, qty > 0.0f ? val / qty : price_of(r), in, false});
            }
    }

    std::vector<good_row> upkeep_goods;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const bool imp = mit != w.markets.end() && shelf_imports(w, reg, mit->second, r);
        if (p.upkeep_qty[r] > 0.0f)
            last_goods.push_back({static_cast<resource_type>(r), p.upkeep_qty[r],
                                  p.upkeep_val[r] / p.upkeep_qty[r], true, imp, true});
        if (shown.upkeep_qty[r] > 0.0f)
            upkeep_goods.push_back({static_cast<resource_type>(r), shown.upkeep_qty[r],
                                    shown.upkeep_val[r] / shown.upkeep_qty[r], true, imp, true});
    }

    constexpr ImGuiTableFlags tf = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings
                                 | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    // THE TABLE SCROLLS, NEVER THE CARD (Ben, 2026-12-15): it takes the height left in the
    // card and no more, so a stack with many goods scrolls here while the production column
    // stands still. The column heads and the two Net rows stay put above the scroll.
    const float em      = ImGui::GetFontSize();
    const float cell_y  = ImGui::GetStyle().CellPadding.y;
    const float row_h   = em + 2.0f * cell_y;
    const float table_h = std::max(row_h * 5.0f, std::floor(ImGui::GetContentRegionAvail().y - cell_y - 1.0f));
    // The scroll region is a child window: no second coat of the card's own ground.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    const bool table_open = ImGui::BeginTable("##building_money", 4, tf, {0.0f, table_h});
    if (table_open)
        foldout_scroll_child("##building_money");
    ImGui::PopStyleColor();
    if (!table_open)
        return;
    ImGui::TableSetupScrollFreeze(0, 3); // heads, Net / building, Net
    ImGui::TableSetupColumn("Good", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Qty", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Total", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int ci = 0; ci < 4; ++ci)
    {
        ImGui::TableSetColumnIndex(ci);
        ImGui::TextDisabled("%s", ImGui::TableGetColumnName(ci));
    }
    // A figure right-aligned in its cell.
    const auto right = [](const std::string& t, ImU32 col) {
        const float cw = ImGui::GetContentRegionAvail().x;
        const float tw = ImGui::CalcTextSize(t.c_str()).x;
        if (cw > tw)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + cw - tw);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(col), "%s", t.c_str());
    };
    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 mute  = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    // A label row: the label in the Good column, its figure in Total. Returns hovered.
    const auto label_row = [&](const char* label, const std::string& fig, ImU32 col) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("%s", label);
        const bool on_label = ImGui::IsItemHovered();
        ImGui::TableSetColumnIndex(3);
        right(fig, col);
        return on_label || ImGui::IsItemHovered();
    };

    // "Next month" or, before a forecast exists, "Last month" - the word every hover opens on.
    const char* when = forecast ? "Next month" : "Last month";
    // Last month's actual for a label row, one hover line.
    const auto last_line = [&](float v) {
        if (forecast && p.has_data)
            ImGui::TextDisabled("Last month: %s", cost(v).c_str());
    };
    {
        const float per = net / static_cast<float>(std::max(1, n_members));
        if (label_row("Net / building", fmt::rate(per, "mo"), ui::value_colour(static_cast<double>(per))))
        {
            ImGui::BeginTooltip();
            ImGui::Text("%s: the stack's net per month shared across its %d building%s.",
                        when, n_members, n_members == 1 ? "" : "s");
            if (forecast && p.has_data)
                ImGui::TextDisabled("Last month: %s",
                                    fmt::rate(p.net() / static_cast<float>(std::max(1, n_members)), "mo").c_str());
            ImGui::EndTooltip();
        }
    }
    if (label_row("Net", net_s, ui::value_colour(static_cast<double>(net))))
    {
        ImGui::BeginTooltip();
        ImGui::Text("%s: net profit per month across the %d building%s here: revenue %s%s less expenses %s.",
                    when, n_members, n_members == 1 ? "" : "s", fmt::credits(shown.revenue).c_str(),
                    shown.topup > 0.0f ? (" and top-up " + cost(shown.topup)).c_str() : "", fmt::credits(exp).c_str());
        if (forecast)
        {
            ImGui::TextDisabled("The Build door's quote for each running building: its staffing, supply");
            ImGui::TextDisabled("and condition, its own last month taken out of the market.");
            if (fc.starved)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                                   "Short of %s: a building that cannot get it stands idle.",
                                   presentation_of(fc.short_of).name);
        }
        if (forecast && p.has_data)
        {
            ImGui::Separator();
            ImGui::TextDisabled("Last month: net %s - revenue %s,%s inputs %s, wages %s, maintenance %s and its goods %s, haul %s.",
                                fmt::rate(p.net(), "mo").c_str(), fmt::credits(p.revenue).c_str(),
                                p.topup > 0.0f ? (" top-up " + cost(p.topup) + ",").c_str() : "",
                                fmt::credits(p.input_cost).c_str(), fmt::credits(p.wages).c_str(),
                                cost(p.maintenance).c_str(), cost(p.upkeep_cost).c_str(),
                                cost(p.haul).c_str());
            ImGui::TextDisabled("Last month's expenses %s.", fmt::credits(last_exp).c_str());
        }
        ImGui::EndTooltip();
    }

    const auto draw_good_row = [&](const good_row& g) {
        const char* kind = g.upkeep ? "Maintenance good" : g.input ? "Input" : "Output";
        ImGui::TableNextRow();
        ImGui::PushID(static_cast<int>(g.r) * 3 + (g.upkeep ? 2 : g.input ? 1 : 0));
        ImGui::TableSetColumnIndex(0);
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        // The whole row is the door: a selectable spanning the columns, drawn first.
        const bool pressed = ImGui::Selectable("##good_row", false,
            ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, {0.0f, em});
        const bool hovered = ImGui::IsItemHovered();
        ImGui::SetCursorScreenPos(c0);
        const float box = em;
        icons::item(ImGui::GetWindowDrawList(), {c0.x + box * 0.5f, c0.y + box * 0.5f}, box * 0.5f, g.r);
        ImGui::Dummy({box, box});
        ImGui::SameLine();
        const resource_presentation& rp = presentation_of(g.r);
        fit_text(text_box::table_cell, "selection.building.good", rp.name,
                 std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x));
        char buf[48];
        ImGui::TableSetColumnIndex(1);
        // Under one unit keeps two decimals: a building's month of stone is 0.02, not 0.0.
        const auto qty_text = [](float q) {
            char b[32];
            std::snprintf(b, sizeof b, (q > 0.0f && q < 1.0f) ? "%.2f" : "%.1f", static_cast<double>(q));
            return std::string(b);
        };
        right(qty_text(g.qty), mute);
        ImGui::TableSetColumnIndex(2);
        std::snprintf(buf, sizeof buf, "%.2f%s", static_cast<double>(g.unit), g.imported ? "*" : "");
        right(buf, mute);
        ImGui::TableSetColumnIndex(3);
        right(cost(g.input ? -g.qty * g.unit : g.qty * g.unit), plain);
        if (hovered)
        {
            ImGui::BeginTooltip();
            if (forecast)
            {
                if (g.upkeep)
                    ImGui::TextDisabled("%s, bought next month whether or not the building runs", kind);
                else
                    ImGui::TextDisabled("%s, %s next month at the quoted run", kind, g.input ? "bought" : "sold");
                // Last month's actual for this good, when it had one.
                for (const good_row& lg : last_goods)
                    if (lg.r == g.r && lg.input == g.input && lg.upkeep == g.upkeep)
                    {
                        ImGui::TextDisabled("Last month: %s at %.2f%s = %s", qty_text(lg.qty).c_str(),
                                            static_cast<double>(lg.unit), lg.imported ? " (imported)" : "",
                                            cost(lg.input ? -lg.qty * lg.unit : lg.qty * lg.unit).c_str());
                        break;
                    }
            }
            else
                ImGui::TextDisabled("%s, %s last month%s", kind,
                                    g.input ? "bought" : "sold",
                                    g.imported ? " - none on the shelf, so imported at the ceiling price, 1.5x the quantity" : "");
            if (mit != w.markets.end())
                draw_market_good_row_card(w, mid, g.r, g_market_history);
            ImGui::TextDisabled("Press to open the Market ledger at this good.");
            ImGui::EndTooltip();
        }
        if (pressed && ui != nullptr && mit != w.markets.end())
            open_market_ledger_at_good(*ui, mid, g.r);
        ImGui::PopID();
    };
    for (const good_row& g : goods)
        draw_good_row(g);
    if (label_row("Wages", cost(-shown.wages), plain) && forecast && p.has_data)
    {
        ImGui::BeginTooltip();
        last_line(-p.wages);
        ImGui::EndTooltip();
    }
    if (label_row("Maintenance", cost(-shown.maintenance), plain) && forecast && p.has_data)
    {
        ImGui::BeginTooltip();
        last_line(-p.maintenance);
        ImGui::EndTooltip();
    }
    // THE MAINTENANCE GOODS (Ben, 2026-12-15), a row each under the credit half: what the
    // building buys to stay in repair. Under Maintenance rather than among the inputs, so a
    // sawmill's timber reads once as its input and once as its repairs.
    for (const good_row& g : upkeep_goods)
        draw_good_row(g);
    if (label_row("Haul", cost(-shown.haul), plain))
    {
        draw_haul_formula_tooltip(const_cast<world&>(w), reg, id);
        if (forecast && p.has_data)
        {
            ImGui::BeginTooltip(); // appends to the formula's tooltip this frame
            last_line(-p.haul);
            ImGui::EndTooltip();
        }
    }
    // BL-1925 (TRADE.md § The rocket is a good): a Rocket Works' own row, the loss its
    // nation makes good. Drawn at nothing too, so the player learns the rule before it pays.
    const recipe* works = bb.type == building_type::processing_facility ? reg.get_recipe(bb.recipe) : nullptr;
    if ((works != nullptr && works->outputs[static_cast<std::size_t>(resource_type::rockets)] > 0.0f)
        || shown.topup > 0.0f || p.topup > 0.0f)
    {
        if (ui != nullptr)
            ui->tile_card.topup = cost(shown.topup);
        if (label_row("Rocket top-up", cost(shown.topup), plain))
        {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted("While a running Launchpad of yours has room for a rocket,\n"
                                   "your nation covers this works' loss. It stops at break-even.");
            last_line(p.topup);
            ImGui::EndTooltip();
        }
    }
    ImGui::EndTable();

    if (net_out) *net_out = net_s;
    if (exp_out) *exp_out = exp_s;
}

namespace {

// A small kind glyph for the header (BL-093) — a coloured primitive so each
// selection kind reads at a glance in place of the former placeholder portrait
// column. BL-1417 (PROFILE.md § Emblem; Ben, 2026-10-26): no emblem stands in for
// an owner until one is designed, so no shape is keyed off an owner's id. A
// building's square takes its owner's identity COLOUR (ownership is public,
// BL-068) — the colour is the only mark a nation has. @p id is the selected entity.
void draw_selection_icon(const world& w, ImDrawList* dl, selection_kind kind,
                         entity_id id, ImVec2 c, float r)
{
    const ImU32 col = palette::selection;
    switch (kind)
    {
        case selection_kind::body:
            dl->AddCircleFilled(c, r, col, 20);
            break;
        case selection_kind::building:
        {
            // BL-1406: the owner is a NATION (building_owner_of); the player's
            // nation takes the player identity colour, as the canvas does.
            entity_id owner = building_owner_of(w, id).id;
            if (owner != null_entity && owner == viewing_seat(w))
                owner = viewing_seat(w);
            const ImU32 fill = owner != null_entity
                                   ? palette::corp_identity_colour(owner, viewing_seat(w))
                                   : col;
            dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, fill, 2.0f);
            break;
        }
        case selection_kind::tile:
            dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, col, 2.0f, 0, 2.0f);
            break;
        default:
            dl->AddNgonFilled(c, r, col, 5);
            break;
    }
}

// The hero: the ONE primary action for this selection kind (BL-093). Actions are
// the panel's reason to exist, so they lead; reference detail is the ledgers' job.
void draw_selection_action(const world& w, const recipe_registry& reg,
                           ui_state& ui, selection_kind kind)
{
    const entity_id sel = ui.selected_entity;
    switch (kind)
    {
        // NOTE: selection_kind::tile no longer routes here — a selected tile takes
        // the dedicated vertical layout (draw_tile_selection, BL-123), not the
        // action|facts split. The remaining kinds keep the action|facts form until
        // they get their own mockups.
        case selection_kind::body:
        {
            const auto bit = w.bodies.find(sel);
            const bool star = (bit != w.bodies.end() && bit->second.type == body_type::star);
            if (!star && bit != w.bodies.end() &&
                seat_survey_of(w, viewing_seat(w), sel).phase != survey_phase::surveyed) // BL-1882
            {
                draw_survey_section(w, sel);   // the move is to survey it
            }
            else if (!star)
            {
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Surface");
                if (ImGui::Button("Go to surface"))
                    focus_on_entity(w, ui, sel);   // surveyed — the move is to descend
            }
            break;
        }

        // selection_kind::building no longer routes here (this rework) — it takes
        // the tile element with its stack expanded (draw_tile_selection, BL-1312).

        // selection_kind::unit no longer routes here (this rework) — it takes
        // the dedicated 3-column band (draw_unit_selection_body), same shape
        // as the building/tile cards.

        // selection_kind::market no longer routes here (BL-1694) — it takes its
        // own two-column body (draw_market_selection_body).

        // selection_kind::nation no longer routes here — draw_nation_selection_body.
        case selection_kind::corporation:
            ImGui::TextDisabled("Open its ledger via [>].");
            break;

        default:
            break;
    }
}

// --- BL-431: production method selector -------------------------------------
//
// Chain trace and Depth readout are gone (2026-08-15 playtest rework): Chain's
// input-basket content folded into the Profitability page as a chart
// (draw_input_basket_chart above); Depth was cut outright. Method remains the
// one accordion page from the original BL-431 toggle trio.

// "Which way should this building make its output?" — every era-allowed
// recipe for this building side by side with its input basket, so the BL-430
// switch trade-off is legible BEFORE committing, the way the Build door shows
// a credit total before placing. Calls try_switch_recipe (economy_system.hpp)
// exactly as construction_panel.cpp's management dropdown already does —
// never assigns b.recipe / b.active_recipe_index directly, so a refused switch
// (cooldown / funds) leaves the building's state untouched.
//
// Formerly a hide/reveal toggle (BL-431); now one PAGE of the building card's
// accordion (this rework), so the whole comparison list renders unconditionally
// while the page is showing — there is nothing left inside it to fold.
//
// One narrow column (2026-08-15 second playtest pass — supersedes this same
// session's earlier 2-column square-tile grid): each method is a compact row
// ~1.5 button-heights tall (name + expected profit on one line, a smaller
// glyph Switch control at the row's right edge) rather than a big square
// tile. "Same amount of scroll but much more legible" — Ben's call was a
// slimmer strip, not a denser fit.
//
// Cross-group retraction (BL-434 follow-up, same session): the candidate
// list is now filtered to the ACTIVE recipe's own `group` — a cross-group
// recipe is refused outright by try_switch_recipe (economy_system.cpp) as of
// this same pass, so it must never be offered as a choice here either.
//
// tile_icon_button / glyph_swap are defined further down this same anonymous
// namespace (beside the rest of the action-grid glyph vocabulary); forward
// declared here rather than reordering the whole file.
bool tile_icon_button(const char* id, ImVec2 sz, bool enabled, const char* tip,
                      void (*glyph)(ImDrawList*, ImVec2, float, ImU32), ImU32 glyph_col_override = 0);
void glyph_swap(ImDrawList* dl, ImVec2 c, float r, ImU32 col);

} // namespace

// Drawn at namespace scope rather than file-local since Ben's 2026-08-29 ruling that
// the Selection card's centre presents and never operates: this page's whole content
// is a control, so its CALLER is now the Construction ledger's Buildings view
// (construction_panel.cpp) and it needs external linkage. The body is untouched — the
// point of relocating rather than reimplementing is that there stays exactly one
// recipe switcher writing try_switch_recipe. The file-local helpers it calls
// (tile_icon_button, glyph_swap) stay in the anonymous namespace above; unqualified
// lookup still finds them from here.
// The method grid's last refused Switch press (presentation only: which
// building, and the seam's reason). One slot — only one building's grid is
// ever on screen.
static entity_id            s_switch_refused_building = null_entity;
static recipe_switch_result s_switch_refused_result   = recipe_switch_result::applied;

std::vector<int> method_grid_candidates(const world& w, const recipe_registry& reg,
                                        const building_component& b)
{
    // Same-group filter (BL-434 cross-group retraction): a cross-group recipe is
    // no longer a legal switch target at all, so it is never OFFERED. A null
    // active recipe (no resolvable group, e.g. mid-construction) falls back to
    // every era-allowed recipe — the no-group fallback try_switch_recipe uses.
    const recipe* cur = reg.get_recipe(b.recipe);
    const int total_n = reg.play_recipe_count(b.type);
    std::vector<int> candidates;
    candidates.reserve(static_cast<std::size_t>(std::max(total_n, 0)));
    for (int i = 0; i < total_n; ++i)
    {
        const recipe& ri = reg.play_recipe_at(b.type, i);
        // The body's air (Ben, 2026-10-09; BL-593, "the door not showing what the
        // gate would refuse"): a route try_switch_recipe refuses as `wrong_air`
        // is never offered. The ACTIVE recipe is always listed, whatever it is.
        const bool is_active = (cur != nullptr && ri.name == cur->name);
        // ONE BUILDING PER PRODUCT (Ben, 2026-11-11): only the building's own methods,
        // and of those only a legal step from the running one - a variant, or its
        // upgrade - never the way back down (try_switch_recipe's `one_way`).
        const bool a_step = cur == nullptr
            || reg.method_step_between(b.recipe, reg.recipe_id(ri.name)) != method_step::none;
        if ((cur == nullptr || ri.group == cur->group)
            && (is_active || a_step)
            && (is_active
                || (recipe_runs_at_tile(w, ri, b.tile)
                    && recipe_offered(w, reg, viewing_seat(w), reg.recipe_id(ri.name))))) // same actor as the press
            candidates.push_back(i);
    }
    return candidates;
}

// The buildings one method step moves together: a processing building's product stack, or
// (BL-1867; PRODUCTION.md § Extraction methods) the sites working one deposit of the tile.
static std::vector<entity_id> method_stack_members(const world& w, const recipe_registry& reg,
                                                   const building_component& b)
{
    if (b.type == building_type::extraction_site)
        return placement_rules::stack_members(w, b.tile, b.type, b.target_resource);
    const recipe* rc = reg.get_recipe(b.recipe);
    return rc != nullptr ? product_stack_members(w, reg, b.tile, rc->group) : std::vector<entity_id>{};
}

// One method per stack (Ben, 2026-11-11): the stack's retool lock - the longest
// recipe-switch cooldown of any member, @p b included - since try_switch_recipe refuses
// a step while ANY member is still retooling. Zero when none is.
static int stack_switch_cooldown(const world& w, const recipe_registry& reg,
                                 const building_component& b)
{
    int left = b.recipe_switch_cooldown;
    for (const entity_id m : method_stack_members(w, reg, b))
        if (const auto it = w.buildings.find(m); it != w.buildings.end())
            left = std::max(left, it->second.recipe_switch_cooldown);
    return left;
}

// One building per product (Ben, 2026-11-11; PRODUCTION.md § Upgrades and variants):
// what taking method @p to on building @p id's stack is and costs, in the seam's own
// figures (try_switch_recipe: per building of the stack, the variant's switch cost or
// the upgrade's). One function, so the card and the ledger grid say one price.
struct method_step_offer
{
    method_step kind   = method_step::none;
    int         stack  = 1;      ///< Buildings the step moves: the whole product stack.
    float       total  = 0.0f;   ///< What it debits, all of them.
    std::string label;           ///< "Upgrade to <method> - 100 cr (2 buildings)".
};

static method_step_offer method_step_offer_for(const world& w, const recipe_registry& reg,
                                               entity_id id, std::uint16_t to, int stack = 0)
{
    method_step_offer o;
    const auto bit = w.buildings.find(id);
    const recipe* nr = reg.get_recipe(to);
    if (bit == w.buildings.end() || nr == nullptr)
        return o;
    const building_component& b = bit->second;
    o.kind = reg.method_step_between(b.type == building_type::extraction_site
                                         ? reg.extraction_method_id(b.recipe) : b.recipe, to);
    // @p stack: its size where the caller has counted it; 0 counts it here.
    o.stack = std::max<int>(1, stack > 0 ? stack : static_cast<int>(method_stack_members(w, reg, b).size()));
    o.total = reg.method_step_cost(o.kind, to) * static_cast<float>(o.stack);
    if (!(o.total > 0.0f) && o.kind != method_step::upgrade)
    {
        o.label = nr->display_name; // free and both ways (Ben, 2026-12-16): the name is the whole offer
        return o;
    }
    char buf[160];
    const char* verb = (o.kind == method_step::upgrade) ? "Upgrade to" : "Switch to";
    const char* note = (o.kind == method_step::upgrade) ? ", one way" : "";
    if (o.stack > 1)
        std::snprintf(buf, sizeof buf, "%s %s - %.0f cr for the %d buildings here%s", verb,
                      nr->display_name.c_str(), static_cast<double>(o.total), o.stack, note);
    else
        std::snprintf(buf, sizeof buf, "%s %s - %.0f cr%s", verb, nr->display_name.c_str(),
                      static_cast<double>(o.total), note);
    o.label = buf;
    return o;
}

recipe_switch_result method_grid_press(world& w, const recipe_registry& reg, entity_id id,
                                       std::uint16_t recipe)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return recipe_switch_result::invalid;
    // BL-1406: the player acts as its nation once folded (try_switch_recipe
    // takes a nation switching one of its own buildings).
    const recipe_switch_result r = try_switch_recipe(w, reg, viewing_seat(w), bit->second, recipe);
    if (r != recipe_switch_result::applied)
    {
        s_switch_refused_building = id;
        s_switch_refused_result   = r;
    }
    else if (s_switch_refused_building == id)
        s_switch_refused_building = null_entity;
    return r;
}

// The frame's presses, oldest first: the Buildings view's whole-type choice queues one a stack.
static std::vector<std::pair<entity_id, std::uint16_t>> s_pending_switches;

void queue_method_switch(entity_id id, std::uint16_t recipe)
{
    s_switch_refused_building = null_entity; // a verdict for the press before this one
    s_pending_switches.emplace_back(id, recipe);
}

bool take_method_switch(entity_id& id, std::uint16_t& recipe)
{
    if (s_pending_switches.empty())
        return false;
    id     = s_pending_switches.front().first;
    recipe = s_pending_switches.front().second;
    s_pending_switches.erase(s_pending_switches.begin());
    return true;
}

// Which building's grid DREW its status line on the last frame it drew (null when
// it drew none) — the surface reporting what it drew, for the air_gate check.
static entity_id s_status_drawn_for = null_entity;

entity_id method_grid_status_drawn_for() { return s_status_drawn_for; }

const char* method_grid_status(entity_id id)
{
    // The last Switch press on THIS building that the seam refused, said rather
    // than discarded. Cleared by the next press that applies.
    if (s_switch_refused_building != id || id == null_entity)
        return "";
    switch (s_switch_refused_result)
    {
        case recipe_switch_result::insufficient_funds: return "Switch refused: not enough funds for it and its inputs.";
        case recipe_switch_result::tech_locked:        return "Switch refused: not researched yet.";
        case recipe_switch_result::on_cooldown:        return "Switch refused: still locked from the last switch.";
        case recipe_switch_result::wrong_air:          return "Switch refused: that method cannot run on this body's air.";
        case recipe_switch_result::one_way:            return "Switch refused: an upgrade goes one way.";
        case recipe_switch_result::cross_group:        return "Switch refused: that is another building's method.";
        default: break;
    }
    return "Switch refused.";
}

// What @p b would run with method @p to: the same building, its recipe replaced (a site on the
// root stores none).
static building_component on_method(const recipe_registry& reg, const building_component& b, std::uint16_t to)
{
    building_component after = b;
    after.recipe = (b.type == building_type::extraction_site && to == reg.extraction_root_id()) ? no_recipe : to;
    return after;
}

std::uint16_t building_method_id(const recipe_registry& reg, const building_component& b)
{
    return b.type == building_type::extraction_site ? reg.extraction_method_id(b.recipe) : b.recipe;
}

void draw_method_card(const world& w, const recipe_registry& reg, const std::vector<entity_id>& ids,
                      std::uint16_t to, const std::string& note)
{
    const recipe* m = reg.get_recipe(to);
    if (m == nullptr)
        return;
    // A month at full supply, summed over @p ids: a site's hand rate (what its deposit has left
    // counted, as the tick tapers it) times the method's yield; a works' batches as judged.
    // Where none of them is working - being built, mothballed - they are read as if they were,
    // since the card says what the method is.
    const auto working = [](const building_component& b) { return !b.decommissioned && b.ticks_remaining <= 0; };
    const bool any_working = std::any_of(ids.begin(), ids.end(), [&](entity_id id) {
        const auto it = w.buildings.find(id);
        return it != w.buildings.end() && working(it->second);
    });
    std::array<float, resource_count> in{}, out{};
    std::map<std::pair<entity_id, resource_type>, float> dug; // per deposit, at the hand rate
    int counted = 0;
    for (const entity_id id : ids)
    {
        const auto bit = w.buildings.find(id);
        if (bit == w.buildings.end() || (any_working && !working(bit->second)))
            continue;
        ++counted;
        building_component b = on_method(reg, bit->second, to);
        b.decommissioned  = false;
        b.ticks_remaining = 0;
        if (m->extraction && (b.workforce_assigned <= 0.0f || b.workforce_target <= 0))
        {
            b.workforce_assigned = 0.5f; // the staffing a placed building is authored with, as
            b.workforce_target   = 100;  // judged_batches reads an unstaffed works
        }
        in[static_cast<std::size_t>(resource_type::power)] += std::max(0.0f, building_power_need(reg, b, 1.0f));
        if (m->extraction)
        {
            dug[{b.tile, b.target_resource}] += std::max(0.0f, extraction_nominal(w, reg, b, 1.0f, viewing_seat(w)));
            continue;
        }
        const float batches = std::max(0.0f, judged_batches(reg, b));
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            in[r]  += std::max(0.0f, m->inputs[r]) * batches;
            if (m->outputs[r] > 0.0f)
                out[r] += std::max(0.0f, processing_output_at(w, reg, viewing_seat(w), *m, r,
                                                              m->outputs[r] * batches, b.tile));
        }
    }
    for (const auto& [at, hand] : dug)
    {
        const std::size_t g    = static_cast<std::size_t>(at.second);
        const auto        tit  = w.tiles.find(at.first);
        const bool        endless = tit == w.tiles.end()
                                 || placement_rules::is_depositless_site(w, at.first, at.second);
        // The tick's own curve: nothing below the floor.
        const auto taper_at = [&](float rate) {
            if (endless || !(rate > 0.0f))
                return 1.0f;
            const float t = std::clamp(tit->second.resource_remaining[g] / (deposit_taper_ticks * rate), 0.0f, 1.0f);
            return t < deposit_min_taper ? 0.0f : t;
        };
        const float taper = taper_at(hand * m->output_multiplier);
        if (!(taper > 0.0f)) // too nearly spent for the method: dug by hand to its end, buying nothing
        {
            out[g] += hand * taper_at(hand);
            continue;
        }
        out[g] += hand * m->output_multiplier * taper;
        for (std::size_t r = 0; r < resource_count; ++r)
            in[r] += extraction_method_need(*m, r, hand * taper);
    }

    // Beside the window that asked, level with the row: at the pointer it would lie over the
    // list the player is choosing from.
    {
        const ImGuiViewport* vp    = ImGui::GetMainViewport();
        const ImVec2         wp    = ImGui::GetWindowPos();
        const float          beside = wp.x + ImGui::GetWindowWidth() + ui::px(6.0f);
        const bool  left = beside + ui::px(190.0f) > vp->Pos.x + vp->Size.x;
        const bool  up   = ImGui::GetItemRectMin().y > vp->Pos.y + vp->Size.y * 0.7f;
        ImGui::SetNextWindowPos({left ? wp.x - ui::px(6.0f) : beside,
                                 up ? ImGui::GetItemRectMax().y : ImGui::GetItemRectMin().y},
                                ImGuiCond_Always, {left ? 1.0f : 0.0f, up ? 1.0f : 0.0f});
    }
    if (!ImGui::BeginTooltip())
        return;
    const float line = ImGui::GetTextLineHeight();
    const float gap  = ui::px(6.0f);
    const auto  text = [](float v, bool input) {
        char buf[32];
        std::snprintf(buf, sizeof buf, v < 1.0f ? "%s%.2f" : "%s%.1f", input ? "-" : "+", static_cast<double>(v));
        return std::string(buf);
    };
    // One figure column for both lists, so inputs and outputs read down one edge.
    float name_w = 0.0f, fig_w = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
        for (const bool input : {true, false})
            if (const float v = input ? in[r] : out[r]; v > 0.0f)
            {
                name_w = std::max(name_w, ImGui::CalcTextSize(resource_name(static_cast<resource_type>(r))).x);
                fig_w  = std::max(fig_w, ImGui::CalcTextSize(text(v, input).c_str()).x);
            }
    const float right = line + gap + name_w + gap * 2.0f + fig_w;
    const float x0    = ImGui::GetCursorPosX();
    const auto  at_right = [&](const std::string& s) {
        ImGui::SameLine(x0 + right - ImGui::CalcTextSize(s.c_str()).x);
    };
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", m->display_name.c_str());
    if (counted > 1) // the figures are the whole stack's, or the whole type's
    {
        ImGui::SameLine();
        ImGui::TextDisabled("\xc3\x97%d", counted);
    }
    ImGui::Dummy({right, 0.0f});
    bool       unit_said = false;
    const auto list = [&](const char* head, const std::array<float, resource_count>& goods, bool input) {
        bool any = false;
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (!(goods[r] > 0.0f))
                continue;
            if (!any)
            {
                ImGui::TextDisabled("%s", head);
                if (!unit_said) // one unit for both lists
                {
                    at_right("/ mo");
                    ImGui::TextDisabled("/ mo");
                    unit_said = true;
                }
                any = true;
            }
            const ImVec2 p = ImGui::GetCursorScreenPos();
            icons::item(ImGui::GetWindowDrawList(), {p.x + line * 0.5f, p.y + line * 0.5f}, line * 0.46f,
                        static_cast<resource_type>(r));
            ImGui::Dummy({line, line});
            ImGui::SameLine(0.0f, gap);
            ImGui::TextUnformatted(resource_name(static_cast<resource_type>(r)));
            const std::string v = text(goods[r], input);
            at_right(v);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(input ? palette::negative : palette::positive),
                               "%s", v.c_str());
        }
    };
    list("In", in, true);
    list("Out", out, false);
    if (!note.empty())
        ImGui::TextDisabled("%s", note.c_str());
    ImGui::EndTooltip();
}

bool building_has_methods(const world& w, const recipe_registry& reg, const building_component& b)
{
    if (b.ticks_remaining > 0)
        return false; // no method to change until it stands, as the card and the levers have it
    if (b.type == building_type::extraction_site)
        return reg.extraction_methods().size() > 1;
    return b.type == building_type::processing_facility && method_grid_candidates(w, reg, b).size() > 1;
}

// One stack a method dropdown may step: every building of it, and its longest retool lock.
struct method_stack
{
    entity_id              rep = null_entity; ///< The building the choice names it by.
    std::vector<entity_id> members;
    int                    cooldown = 0;
};

// The stacks @p ids stand in, in the order given. One pass over the buildings, however many
// stacks: the whole-type list is open for many frames.
static std::vector<method_stack> method_stacks(const world& w, const recipe_registry& reg,
                                               const std::vector<entity_id>& ids)
{
    using stack_key = std::tuple<entity_id, int, int, std::string>;
    const auto key_of = [&](const building_component& b) {
        const bool    site = b.type == building_type::extraction_site;
        const recipe* rc   = site ? nullptr : reg.get_recipe(b.recipe);
        return stack_key{b.tile, static_cast<int>(b.type), site ? static_cast<int>(b.target_resource) : -1,
                         rc != nullptr ? rc->group : std::string()};
    };
    std::vector<method_stack>        stacks;
    std::map<stack_key, std::size_t> at;
    std::set<entity_id>              tiles;
    for (const entity_id id : ids)
        if (const auto it = w.buildings.find(id); it != w.buildings.end()
            && at.emplace(key_of(it->second), stacks.size()).second)
        {
            stacks.push_back({id, {}, 0});
            tiles.insert(it->second.tile);
        }
    for (const auto& [id, b] : w.buildings)
    {
        if (tiles.count(b.tile) == 0)
            continue;
        const auto it = at.find(key_of(b));
        if (it == at.end())
            continue;
        stacks[it->second].members.push_back(id);
        stacks[it->second].cooldown = std::max(stacks[it->second].cooldown, b.recipe_switch_cooldown);
    }
    return stacks;
}

// One row of a method dropdown's list: a method some stack of the choice runs or may step to.
struct method_option
{
    std::uint16_t          to = no_recipe;
    std::string            label;
    std::string            note;           ///< The hover's closing line: why it is closed; "" when it is not.
    bool                   running = true; ///< Every stack runs it.
    std::vector<entity_id> moves;   ///< One building of each stack the choice would step.
    std::vector<entity_id> subject; ///< What the hover counts: the buildings it would move, or all where it moves none.
};

// The list for @p stacks. One stack keeps its step's own label (method_step_offer_for);
// several say the sum.
static std::vector<method_option> method_options(const world& w, const recipe_registry& reg,
                                                 const std::vector<method_stack>& stacks)
{
    std::vector<std::uint16_t> methods;
    const auto add = [&](std::uint16_t m) {
        if (m != no_recipe && std::find(methods.begin(), methods.end(), m) == methods.end())
            methods.push_back(m);
    };
    for (const method_stack& st : stacks)
    {
        const building_component& b = w.buildings.at(st.rep);
        if (b.type == building_type::extraction_site)
            for (const std::uint16_t m : reg.extraction_methods())
                add(m);
        else if (b.type == building_type::processing_facility)
            for (const int i : method_grid_candidates(w, reg, b))
                add(reg.recipe_id(reg.play_recipe_at(b.type, i).name));
    }

    std::vector<method_option> out;
    for (const std::uint16_t to : methods)
    {
        const recipe& m = *reg.get_recipe(to);
        method_option o;
        o.to = to;
        float total = 0.0f;
        int   buildings = 0;
        bool  one_way = false, offered = true, retooling = false;
        for (const method_stack& st : stacks)
        {
            const building_component& b = w.buildings.at(st.rep);
            if (building_method_id(reg, b) == to)
                continue;
            o.running = false;
            const method_step_offer offer = method_step_offer_for(w, reg, st.rep, to, static_cast<int>(st.members.size()));
            if (offer.kind == method_step::none || (!m.extraction && !recipe_runs_at_tile(w, m, b.tile)))
                continue;
            if (!recipe_offered(w, reg, viewing_seat(w), to))
            {
                offered = false;
                continue;
            }
            if (st.cooldown > 0)
            {
                retooling = true;
                continue;
            }
            o.moves.push_back(st.rep);
            o.subject.insert(o.subject.end(), st.members.begin(), st.members.end());
            o.label = offer.label;
            total     += offer.total;
            buildings += offer.stack;
            one_way    = one_way || offer.kind == method_step::upgrade;
        }
        if (o.moves.empty())
            for (const method_stack& st : stacks)
                o.subject.insert(o.subject.end(), st.members.begin(), st.members.end());
        if (o.moves.empty() || (o.moves.size() > 1 && !(total > 0.0f)))
            o.label = m.display_name;
        else if (o.moves.size() > 1)
        {
            char buf[160];
            std::snprintf(buf, sizeof buf, "%s - %.0f cr for %d buildings%s", m.display_name.c_str(),
                          static_cast<double>(total), buildings, one_way ? ", one way" : "");
            o.label = buf;
        }
        if (!o.running && !offered)
        {
            std::string needs(recipe_unlock_node_name(m.name));
            if (needs.empty())
                needs = "further research";
            o.label += " - needs " + needs;
            o.note   = "Needs: " + needs;
        }
        else if (!o.running && o.moves.empty() && retooling)
            o.note = "Retooling this month.";
        out.push_back(std::move(o));
    }
    return out;
}

void draw_method_combo(const world& w, const recipe_registry& reg, const std::vector<entity_id>& ids,
                       const char* imgui_id, const char* face, float width,
                       std::vector<std::string>* steps_out)
{
    if (ids.empty())
        return;
    const auto bit = w.buildings.find(ids.front());
    if (bit == w.buildings.end())
        return;
    const bool one    = ids.size() == 1;
    // A site is never retooling; a works is while any building of its stack is.
    const bool locked = one && bit->second.type == building_type::processing_facility
                        && stack_switch_cooldown(w, reg, bit->second) > 0;
    bool       closed = locked;
    if (steps_out != nullptr) // the card publishes its steps, list open or shut
    {
        steps_out->clear();
        for (const method_option& o : method_options(w, reg, method_stacks(w, reg, ids)))
            if (!o.running)
                steps_out->push_back(o.label);
        closed = closed || steps_out->empty();
    }
    ImGui::SetNextItemWidth(width);
    ImGui::BeginDisabled(closed);
    const bool open = ImGui::BeginCombo(imgui_id, face, ImGuiComboFlags_HeightLargest);
    if (open)
    {
        for (const method_option& o : method_options(w, reg, method_stacks(w, reg, ids)))
        {
            ImGui::PushID(static_cast<int>(o.to));
            if (ImGui::Selectable(o.label.c_str(), o.running,
                                  o.running || !o.moves.empty() ? ImGuiSelectableFlags_None
                                                                : ImGuiSelectableFlags_Disabled))
                for (const entity_id id : o.moves)
                    queue_method_switch(id, o.to); // BL-1879: applied by app::render
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                draw_method_card(w, reg, o.subject, o.to, o.note);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (!open && one && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        draw_method_card(w, reg, method_stack_members(w, reg, bit->second), building_method_id(reg, bit->second),
                         locked ? "Retooling this month." : "");
}

void draw_production_method_section(world& w, const recipe_registry& reg,
                                     const economy_report& report, entity_id id)
{
    s_status_drawn_for = null_entity;
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return;
    building_component& b = bit->second;
    if (b.type != building_type::processing_facility)
        return;

    const recipe* cur = reg.get_recipe(b.recipe);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Method");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", cur ? cur->display_name.c_str() : "-");

    // Retooling progress bar (Ben's playtest note: a switch that's on cooldown
    // read as simply "not possible", with the ticks-remaining count buried in a
    // hover-only tooltip on the disabled Switch glyph). Visible whenever a
    // cooldown is running, independent of the candidate list below it, since
    // it's informative even with only one same-group method on screen.
    const int cooldown_total = std::max(1, static_cast<int>(reg.recipe_switch().cooldown_ticks));
    const int stack_cooldown = stack_switch_cooldown(w, reg, b); // any member retooling locks the stack
    if (stack_cooldown > 0)
    {
        const float frac = 1.0f - static_cast<float>(stack_cooldown) /
                                   static_cast<float>(cooldown_total);
        char overlay[48];
        std::snprintf(overlay, sizeof overlay, "Retooling - %d tick%s left",
                      stack_cooldown, stack_cooldown == 1 ? "" : "s");
        ImGui::ProgressBar(frac, {ImGui::GetContentRegionAvail().x, 0.0f}, overlay);
    }

    // Same-group filter (BL-434 cross-group retraction, this session): a
    // cross-group recipe is no longer a legal switch target at all, so it
    // must never even be OFFERED as a choice. `cur == nullptr` (no resolvable
    // group, e.g. mid-construction) falls back to every era-allowed recipe —
    // the same no-group fallback try_switch_recipe itself uses.
    const std::vector<int> candidates = method_grid_candidates(w, reg, b);

    if (candidates.size() <= 1)
    {
        ImGui::TextDisabled("Only one method available.");
        // A refused press (e.g. onto a route the body's air can't run, through the
        // seam) is still said here: the one-method grid is exactly the air-gated case.
        if (const char* why = method_grid_status(id); why[0] != '\0')
        {
            ImGui::TextDisabled("%s", why);
            s_status_drawn_for = id;
        }
        return;
    }

    // One narrow column, each row ~1.5 button-heights tall (see the function
    // doc comment above for the rationale).
    ImDrawList* dl      = ImGui::GetWindowDrawList();
    // Full available width, capped (NR-255). This was `avail * 0.62` — an
    // arbitrary factor that left the row 160 px to fit 248 px of content, so the
    // name got 16 px against the 103 px "Food Rations" needs and the profit was
    // painted straight over it. The 2026-08-15 "slimmer strip, not a denser fit"
    // call was about row HEIGHT (1.5 button-heights, against the square tiles it
    // replaced) and explicitly argues AGAINST cramming, so the width had no
    // reason to be held back.
    const float row_w   = std::min(ImGui::GetContentRegionAvail().x, 280.0f);
    const float row_h   = ImGui::GetFrameHeight() * 1.5f;
    const float glyph_w = row_h; // the Switch control's own square, right edge of the row

    // The Method figure is the door's quote, asked for this running plant. Its context
    // is built once per stamp: the per-frame cost is the rows' own lookups.
    static struct
    {
        int           tick = 0;
        std::size_t   buildings = 0;
        std::uint64_t generation = 0;
        const economy_report* report = nullptr;
        std::uint64_t plants = 0;
        std::optional<site_quote_context> cx;
    } s_lever_quote;
    // The reach index describes every building as first asked, and a Switch or a dial
    // writes one at once, inside the tick: a commutative sum, as the map is unordered.
    std::uint64_t plants_now = 0;
    for (const auto& [plant_id, p] : w.buildings)
        plants_now += std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(plant_id) << 32)
                                                 ^ (static_cast<std::uint64_t>(p.recipe) << 16)
                                                 ^ (p.decommissioned ? 0x8000u : 0u)
                                                 ^ static_cast<std::uint64_t>(p.ticks_remaining > 0))
                    + std::hash<float>{}(p.workforce_assigned) * 3u + std::hash<float>{}(static_cast<float>(p.workforce_target)) * 5u
                    + static_cast<std::uint64_t>(p.supply_factor_permille) * 7u
                    + static_cast<std::uint64_t>(p.condition_permille) * 11u;
    if (!s_lever_quote.cx.has_value() || s_lever_quote.tick != w.current_econ_tick
        || s_lever_quote.buildings != w.buildings.size()
        || s_lever_quote.generation != w.logistics_cache_generation
        || s_lever_quote.report != &report)
    {
        s_lever_quote.tick       = w.current_econ_tick;
        s_lever_quote.buildings  = w.buildings.size();
        s_lever_quote.generation = w.logistics_cache_generation;
        s_lever_quote.report     = &report;
        s_lever_quote.plants     = plants_now;
        s_lever_quote.cx.emplace(make_site_quote_context(w, reg, &report));
    }
    else if (s_lever_quote.plants != plants_now)
    {
        s_lever_quote.plants = plants_now;
        input_reach_invalidate(s_lever_quote.cx->reach);
    }
    const float lever_cover = site_lp_cover(w, b.tile);

    for (int idx : candidates)
    {
        const recipe& ri     = reg.play_recipe_at(b.type, idx);
        const bool    active = (cur != nullptr && ri.name == cur->name);
        ImGui::PushID(idx);

        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1 = {p0.x + row_w, p0.y + row_h};
        dl->AddRectFilled(p0, p1, ui::style::well_alt, 3.0f); // BL-1781: chrome tokens (STYLE.md § 5)
        dl->AddRect(p0, p1, active ? palette::selection : ui::style::rule, 3.0f, 0,
                   active ? 2.0f : 1.0f);

        ImGui::BeginChild("##method_row", {row_w, row_h}, false, ImGuiWindowFlags_NoScrollbar);

        // Pip + name + profit share one line, so the PROFIT IS MEASURED FIRST and
        // the name is fitted to whatever is genuinely left (NR-255). Before this
        // the name drew at full length and the right-aligned profit was painted
        // over the top of it — "Food Rations" with "+7.0/tick" printed through it,
        // both of the row's load-bearing values illegible at once.
        const float  pipr         = row_h * 0.24f;
        const float  name_x       = 6.0f + pipr * 2.0f + ui::px(6.0f);
        const float  profit_col_w = row_w - glyph_w - ui::px(6.0f);

        // Expected profit for a recipe switch: the Build door's quote (obtainable
        // inputs, settling output price, the tile's Logistic Point cover), asked for
        // THIS plant - its real staffing, supply and condition, and a market with its
        // own last quarter taken out. A row it cannot feed reads upkeep alone.
        constexpr float profit_scale = 1.1f;
        const building_profit fp = quote_site(w, reg, *s_lever_quote.cx, b.tile, b.type, b.target_resource,
                                              reg.recipe_id(ri.name), lever_cover, id, &b).profit;

        char        profit_buf[32];
        ImU32       profit_col = palette::neutral;
        bool        profit_dim = false;
        if (fp.has_data)
        {
            const float net = fp.net();
            profit_col = (net < 0.0f) ? palette::negative
                       : (net > 0.0f) ? palette::positive
                                      : palette::neutral;
            std::snprintf(profit_buf, sizeof profit_buf, "%+.1f/tick",
                          static_cast<double>(net));
        }
        else
        {
            std::snprintf(profit_buf, sizeof profit_buf, "no market");
            profit_dim = true;
        }

        // Measure at the scale it will actually be drawn at — a width taken at
        // 1.0x would under-reserve and put the overlap straight back.
        ImGui::SetWindowFontScale(profit_scale);
        const float profit_w = ImGui::CalcTextSize(profit_buf).x;
        ImGui::SetWindowFontScale(1.0f);

        // Resource pip, vertically centred.
        ImGui::SetCursorPos({6.0f, row_h * 0.5f - pipr});
        const ImVec2 gp = ImGui::GetCursorScreenPos();
        icons::resource(dl, {gp.x + pipr, gp.y + pipr}, pipr, primary_output_resource(ri));

        // Name — kept at the prior rework's larger scale (1.15x), now elided to
        // the space the profit column leaves rather than overrunning it. Routed
        // through ui::fit_text so a name that does not fit is elided with the
        // full string one hover away AND recorded in BL-215's overflow ledger,
        // instead of silently clipping. Box 9 (table_cell): this row is a fixed
        // single line, so eliding is the sanctioned recovery, not wrapping.
        const float name_gap   = ui::px(8.0f);
        const float     name_max_w = std::max(ui::px(16.0f), profit_col_w - profit_w - name_gap - name_x);

        constexpr float name_scale = 1.15f;
        ImGui::SetWindowFontScale(name_scale);
        ImGui::SetCursorPos({name_x, (row_h - ImGui::GetFontSize()) * 0.5f});
        ImGui::PushStyleColor(ImGuiCol_Text,
                              active ? ImGui::ColorConvertU32ToFloat4(palette::selection)
                                     : ImGui::GetStyle().Colors[ImGuiCol_Text]);
        ui::fit_text(ui::text_box::table_cell, "selection.method.name",
                     ri.display_name.c_str(), name_max_w);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);

        // Profit, right-aligned, ending just before the Switch glyph's column.
        ImGui::SetWindowFontScale(profit_scale);
        ImGui::SetCursorPos({profit_col_w - profit_w, (row_h - ImGui::GetFontSize()) * 0.5f});
        if (profit_dim)
            ImGui::TextDisabled("%s", profit_buf);
        else
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(profit_col), "%s", profit_buf);
        ImGui::SetWindowFontScale(1.0f);

        // The input/wage/rate detail line is gone (2026-08-15 playtest
        // rework): now implied by the Profitability page's Expenses hover
        // instead — a row shows just name + profit + the Switch control.

        if (!active)
        {
            const bool  on_cooldown = stack_cooldown > 0;

            // BL-692: the BL-428 chain-depth lock this row used to show ("Your
            // industry cannot make what this needs yet", drawn greyed) is gone
            // along with the gate behind it. try_switch_recipe no longer refuses
            // on depth, so a greyed row here would be the UI inventing a refusal
            // the seam would not make. try_switch_recipe's other refusals:
            // cross-group and wrong-air recipes are never candidates (the filter
            // above), cooldown disables the control here, and a press the seam
            // still refuses (funds, tech) is said in the status line below — the
            // result is no longer discarded.
            const std::uint16_t row_id = reg.recipe_id(ri.name);

            // Selection tone, a shade darker than palette::hover's accent blue —
            // Ben's playtest call: the Switch glyph should read as an interactive
            // accent, not the same neutral grey every other glyph button uses.
            constexpr ImU32 switch_glyph_col = IM_COL32(90, 150, 210, 255);
            ImGui::SetCursorPos({row_w - glyph_w, 0.0f});
            if (tile_icon_button("##switch", {glyph_w, row_h}, !on_cooldown,
                                 nullptr, glyph_swap, switch_glyph_col)) // the row's method card says what it is
            {
                queue_method_switch(id, row_id); // BL-1879: applied by app::render
            }
        }

        ImGui::EndChild();
        // The hover is the method itself, and under it what the press costs (Ben, 2026-12-16).
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(p0, p1))
        {
            const std::uint16_t row_id = reg.recipe_id(ri.name);
            draw_method_card(w, reg, method_stack_members(w, reg, b), row_id,
                             active               ? std::string()
                             : stack_cooldown > 0 ? std::string("Retooling this month.")
                                                  : method_step_offer_for(w, reg, id, row_id).label);
        }
        ImGui::PopID();
    }

    // The last Switch press on THIS building that the seam refused, said rather
    // than discarded. Cleared by the next press that applies.
    if (const char* why = method_grid_status(id); why[0] != '\0')
    {
        ImGui::TextDisabled("%s", why);
        s_status_drawn_for = id;
    }
}

namespace {

// BL-408 spectator god view: the full internals readout for a selected
// corporation — the readout BL-068 exists to withhold, drawn ONLY when the
// caller has already checked `ui.spectating && ui.god_view`. Cash, the
// solvency reserve floor and Should-Have buffer the scorer actually holds
// itself to, its trade points and manual trades, and each asset's running
// production — all plain reads over world state and the same public helpers
// (corp_reserve_floor / corp_should_have_buffer) the harnesses use. Strictly
// presentational: the blackboard export and the scorer never route through
// here, so what the AI knows is untouched by what the watcher sees.
void draw_corporation_god_facts(const world& w, const recipe_registry& reg,
                                const economy_report& report, entity_id id)
{
    // BL-1407: the actor is a NATION (the corporation is deleted).
    const auto cit = w.nations.find(id);
    if (cit == w.nations.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }
    const nation_component& c = cit->second;

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "God view");

    ImGui::Text("Treasury: %s", fmt::credits(c.treasury).c_str());
    ImGui::Text("Reserve floor: %s", fmt::credits(corp_reserve_floor(w, reg, id)).c_str());
    ImGui::Text("Should-have buffer: %s",
                fmt::credits(corp_should_have_buffer(w, reg, report, id)).c_str());

    // BL-1266: trade, in place of the retired per-market pools (BL-1265 — no
    // corporation holds goods; they sit on the markets' shelves). What its
    // Marketplaces and Ports made, what it reserves for manual trades, and how
    // many it has set.
    {
        int manual = 0;
        for (const standing_trade& t : w.trades)
            if (t.owner == id)
                ++manual;
        if (c.trade_points > 0.0f || manual > 0)
        {
            ImGui::Spacing();
            ImGui::Text("Trade: %.1f pts made \xc2\xb7 %.1f reserved \xc2\xb7 %d manual",
                        static_cast<double>(c.trade_points),
                        static_cast<double>(c.trade_reserve), manual);
        }
    }

    // Running production: one compact row per asset — what it runs, at what
    // staffing, and whether the tick-level agency has idled it.
    bool any_bld = false;
    for (const entity_id bid : c.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (!any_bld)
        {
            ImGui::Spacing();
            ImGui::TextDisabled("Buildings");
            any_bld = true;
        }
        const char* what = "";
        if (b.type == building_type::extraction_site)
            what = resource_name(b.target_resource);
        else if (const recipe* r = reg.get_recipe(b.recipe); r != nullptr)
            what = r->display_name.c_str();
        const char* state = b.ticks_remaining > 0 ? " \xc2\xb7 constructing"
                          : b.decommissioned      ? " \xc2\xb7 idled"
                                                  : "";
        ImGui::Text("%s%s%s \xc2\xb7 wf %.0f%%%s",
                    building_type_name(b.type),
                    *what ? " \xc2\xb7 " : "", what,
                    static_cast<double>(b.workforce_assigned) * 100.0,
                    state);
    }
}

// The facts: only what informs the action (BL-093) — slim and muted. Everything
// encyclopedic (orbit, composition, deposits, prices) lives in the ledgers, one
// 'go to' away.
void draw_selection_facts(world& w, const recipe_registry& reg,
                          const economy_report& report, ui_state& ui, selection_kind kind)
{
    const entity_id sel = ui.selected_entity;
    switch (kind)
    {
        // selection_kind::tile is handled by draw_tile_selection (BL-123), not here.
        case selection_kind::body:
            draw_activity_section(w, sel);          // BL-089: commercial pulse
            break;
        // selection_kind::building no longer routes here — see
        // draw_tile_selection (BL-1312).
        case selection_kind::corporation:
            // BL-408: a corp's facts column is empty today (its detail lives in
            // the ledgers). Under spectator god view it carries the internals
            // readout BL-068 withholds; with the flag off, empty as ever.
            if (ui.spectating && ui.god_view)
                draw_corporation_god_facts(w, reg, report, sel);
            break;
        default:
            break;
    }
}

// --- Action-strip glyphs (tile card + building card) -------------------------
// Compact glyphs for the right-hand icon grids (Ben's 2026-07-23 layout, and
// this rework's building-card grid). Drawn centred at @p c within radius @p r,
// matching the (dl, centre, r, colour) contract the ui::icons vocabulary uses.
// Construct/Manage/History are drawn here; Supply reuses ui::icons::supply.
// Kept local for now; promote to ui::icons if they stick.
constexpr float kTwoPiLocal = 6.2831853f;

void glyph_hammer(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    icons::construct(dl, c, r, col); // the shared Construct hammer, the Site Finder's too
}

void glyph_gear(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    for (int i = 0; i < 8; ++i)
    {
        const float a = kTwoPiLocal * static_cast<float>(i) / 8.0f;
        const ImVec2 d{std::cos(a), std::sin(a)};
        dl->AddLine({c.x + d.x * r * 0.42f, c.y + d.y * r * 0.42f},
                    {c.x + d.x * r * 0.72f, c.y + d.y * r * 0.72f}, col, 2.0f);
    }
    dl->AddCircle(c, r * 0.42f, col, 14, 2.0f);
    dl->AddCircleFilled(c, r * 0.16f, col);
}

void glyph_clock(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddCircle(c, r * 0.72f, col, 18, 2.0f);
    dl->AddLine(c, {c.x, c.y - r * 0.5f}, col, 2.0f);
    dl->AddLine(c, {c.x + r * 0.42f, c.y + r * 0.08f}, col, 2.0f);
}

// A generic humanoid placeholder — the Soldier card's left-column image. No
// unit-type-keyed glyph vocabulary exists yet (unlike buildings' ui::icons::
// building), so this is deliberately honest scaffolding: a filled circle
// "head" over a triangle "body", in the same simple-primitive idiom as
// glyph_hammer/glyph_gear above rather than a second icon system.
void glyph_soldier(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddCircleFilled({c.x, c.y - r * 0.42f}, r * 0.26f, col, 14);
    const ImVec2 top{c.x, c.y - r * 0.05f};
    const ImVec2 bl{c.x - r * 0.48f, c.y + r * 0.72f};
    const ImVec2 br{c.x + r * 0.48f, c.y + r * 0.72f};
    dl->AddTriangleFilled(top, bl, br, col);
}

// A simple right-pointing chevron — the unit card's "Go to" action glyph
// (matches the header's own ">" go-to button in shape, not just meaning).
void glyph_goto(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddLine({c.x - r * 0.35f, c.y - r * 0.55f}, {c.x + r * 0.35f, c.y}, col, 2.4f);
    dl->AddLine({c.x + r * 0.35f, c.y}, {c.x - r * 0.35f, c.y + r * 0.55f}, col, 2.4f);
}

// A faint dot — the neutral "nothing assigned yet" glyph for a reserved slot
// in an action grid (BL-213 follow-up, 2026-07-28; reused unchanged by this
// rework's building-card grid).
void glyph_reserved(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddCircle(c, r * 0.30f, col, 12, 1.5f);
}

// Two opposed arrows — the Method page's big Switch glyph (2026-08-15
// playtest rework), replacing the former small text "Switch" button. Sized to
// be the tile's dominant visual element via tile_icon_button's own sizing.
void glyph_swap(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    const float y1 = c.y - r * 0.32f;
    dl->AddLine({c.x - r * 0.6f, y1}, {c.x + r * 0.55f, y1}, col, 2.4f);
    dl->AddLine({c.x + r * 0.55f, y1}, {c.x + r * 0.2f, y1 - r * 0.3f}, col, 2.4f);
    dl->AddLine({c.x + r * 0.55f, y1}, {c.x + r * 0.2f, y1 + r * 0.3f}, col, 2.4f);

    const float y2 = c.y + r * 0.32f;
    dl->AddLine({c.x + r * 0.6f, y2}, {c.x - r * 0.55f, y2}, col, 2.4f);
    dl->AddLine({c.x - r * 0.55f, y2}, {c.x - r * 0.2f, y2 - r * 0.3f}, col, 2.4f);
    dl->AddLine({c.x - r * 0.55f, y2}, {c.x - r * 0.2f, y2 + r * 0.3f}, col, 2.4f);
}

// A box with a line through it — the building card's Mothball toggle glyph
// (2026-08-15; the Lifecycle page's Close/Reopen moved onto the action grid
// under this name). Deliberately not glyph_reserved's dot: Mothball is a real
// action, not a placeholder.
void glyph_mothball(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddRect({c.x - r * 0.6f, c.y - r * 0.45f}, {c.x + r * 0.6f, c.y + r * 0.45f}, col, 1.5f, 0, 2.0f);
    dl->AddLine({c.x - r * 0.75f, c.y}, {c.x + r * 0.75f, c.y}, col, 2.2f);
}

// The mothballed-state counterpart to glyph_mothball above (2026-08-15,
// distinct glyph for the toggle's two states — a closed box read as "reopen"
// too easily). Same box, but its lid is lifted open (top edge raised and
// tilted) and the line-through is gone — an open crate rather than a
// closed/lined-out one, same honest-primitive idiom as the box's own shape.
void glyph_reopen(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    // Box body (bottom three sides only — the open top is implied by the lid).
    dl->AddLine({c.x - r * 0.6f, c.y - r * 0.15f}, {c.x - r * 0.6f, c.y + r * 0.45f}, col, 2.0f);
    dl->AddLine({c.x + r * 0.6f, c.y - r * 0.15f}, {c.x + r * 0.6f, c.y + r * 0.45f}, col, 2.0f);
    dl->AddLine({c.x - r * 0.6f, c.y + r * 0.45f}, {c.x + r * 0.6f, c.y + r * 0.45f}, col, 2.0f);
    // Lifted lid, hinged at the box's back (left) corner and tilted open.
    dl->AddLine({c.x - r * 0.6f, c.y - r * 0.15f}, {c.x + r * 0.75f, c.y - r * 0.6f}, col, 2.2f);
}

// (glyph_auto, the Auto toggle's circular arrow, retired with player workforce
// control — BL-1322.)

// A simple X — the building card's Dismantle glyph (2026-08-15; the
// Lifecycle page's Dismantle moved onto the action grid under this name).
// BL-575 reuses this UNCHANGED for the unit card's Disband: the two share
// the same meaning ("erase this asset outright, no undo"), so the shape
// stays shared rather than growing a near-identical twin.
void glyph_dismantle(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddLine({c.x - r * 0.55f, c.y - r * 0.55f}, {c.x + r * 0.55f, c.y + r * 0.55f}, col, 2.4f);
    dl->AddLine({c.x + r * 0.55f, c.y - r * 0.55f}, {c.x - r * 0.55f, c.y + r * 0.55f}, col, 2.4f);
}

// A panel outline with one row picked out — the building card's "open this
// building in the Buildings ledger" glyph. Its own silhouette, deliberately: it
// sits inches from Mothball (a boxed line-through), Dismantle (an X) and Auto (an
// arc), and two lit controls sharing a shape is the confusion BL-174 named. Nothing
// else in this vocabulary draws STACKED HORIZONTAL rows, and the longer middle rule
// is the "this one" the button aims at.
void glyph_roster(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddRect({c.x - r * 0.68f, c.y - r * 0.62f}, {c.x + r * 0.68f, c.y + r * 0.62f},
                col, 2.0f, 0, 1.6f);
    dl->AddLine({c.x - r * 0.40f, c.y - r * 0.30f}, {c.x + r * 0.18f, c.y - r * 0.30f}, col, 1.8f);
    dl->AddLine({c.x - r * 0.40f, c.y},             {c.x + r * 0.42f, c.y},             col, 2.6f);
    dl->AddLine({c.x - r * 0.40f, c.y + r * 0.30f}, {c.x + r * 0.18f, c.y + r * 0.30f}, col, 1.8f);
}

// A shafted arrow pointing right — the unit card's March glyph (BL-575).
// Distinct from glyph_goto's bare chevron (which moves the CAMERA to the
// entity, not the entity itself) by carrying a full shaft behind the head —
// the plain "move this" pictogram, reading apart from "look at this".
void glyph_march(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    const float y = c.y;
    dl->AddLine({c.x - r * 0.62f, y}, {c.x + r * 0.30f, y}, col, 2.4f);
    dl->AddLine({c.x + r * 0.62f, y}, {c.x + r * 0.12f, y - r * 0.36f}, col, 2.4f);
    dl->AddLine({c.x + r * 0.62f, y}, {c.x + r * 0.12f, y + r * 0.36f}, col, 2.4f);
}

// Two filled vertical bars — the unit card's Halt glyph (BL-575): the
// universal "pause" pictogram, reading apart from the X (erase) and the
// arrow (move) it sits beside on the same grid.
void glyph_halt(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    const float bw  = r * 0.32f;
    const float bh  = r * 0.62f;
    const float gap = r * 0.20f;
    dl->AddRectFilled({c.x - gap - bw, c.y - bh}, {c.x - gap, c.y + bh}, col);
    dl->AddRectFilled({c.x + gap, c.y - bh}, {c.x + gap + bw, c.y + bh}, col);
}

// An upward chevron over a bar: the unit card's Refit glyph (Ben, 2026-10-27),
// "a newer model", distinct from Go to's right chevron and Halt's two bars.
void glyph_refit(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddLine({c.x - r * 0.5f, c.y + r * 0.05f}, {c.x, c.y - r * 0.45f}, col, 2.4f);
    dl->AddLine({c.x, c.y - r * 0.45f}, {c.x + r * 0.5f, c.y + r * 0.05f}, col, 2.4f);
    dl->AddLine({c.x - r * 0.5f, c.y + r * 0.45f}, {c.x + r * 0.5f, c.y + r * 0.45f}, col, 2.4f);
}

// A square icon button: an ImGui::Button frame with a glyph drawn over it and a
// hover tooltip (Ben's call: icons, text only on hover). Disabled buttons dim the
// glyph and show the reason. Returns true only on an enabled click. Shared by the
// tile card's grid and this rework's building-card grid.
bool tile_icon_button(const char* id, ImVec2 sz, bool enabled, const char* tip,
                      void (*glyph)(ImDrawList*, ImVec2, float, ImU32), ImU32 glyph_col_override)
{
    ImGui::BeginDisabled(!enabled);
    const ImVec2 p       = ImGui::GetCursorScreenPos();
    const bool   clicked = ImGui::Button(id, sz);
    ImGui::EndDisabled();
    // glyph_col_override lets one call site (Method's Switch button, a "selection
    // tone" per Ben's playtest note) tint its glyph without touching every other
    // glyph button's neutral grey — 0 means "use the default", so every existing
    // caller is unaffected.
    const ImU32 gcol = !enabled ? ui::style::faint // BL-1781: chrome tokens (STYLE.md § 5)
                     : (glyph_col_override != 0) ? glyph_col_override
                                                  : ui::style::ink;
    glyph(ImGui::GetWindowDrawList(), {p.x + sz.x * 0.5f, p.y + sz.y * 0.5f},
          std::min(sz.x, sz.y) * 0.5f, gcol);
    // A disabled button says why (Ben, 2026-11-09): ImGui reports no hover on a disabled
    // item unless asked, which silently hid every refusal reason these grids carry.
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && tip)
        ImGui::SetTooltip("%s", tip);
    return clicked && enabled;
}

} // namespace

// --- The expanded building card (BL-1312, tile card split) -----------------
//
// SELECTION.md § The building element's layout (Ben, 2026-10-13): a building is
// NOT a layout of its own. Selecting one draws its host tile's card with that
// building's stack expanded in the tile column, and the action grid retargets to
// it. The pager, its Status / Profitability pages and the full-canvas takeover
// retired with the standalone layout: everything the card says now fits one
// card — a status line, then the Profitability charts — so there is nothing to
// page between.

// The expanded card's STATUS LINE: the running state WITH ITS REASON, never a
// bare "Operating." (BL-1239), or the construction rate and ETA while the
// building is still building. Read from the same classification the hover card
// reads, so the two cannot disagree.
//
// @p open: the viewer may read this building's internals (own, or spectator god
// view). A rival's RUNNING STATE is private (DISCOVERY.md, the operational fog —
// "Idle: input short: Steel" is a recipe and a supply problem), so for a closed
// building only the construction line is drawn; construction itself stands on
// the map. Returns the line as drawn ("" when none) for the verify readout.
static std::string draw_building_status_line(const world& w, const recipe_registry& reg,
                                      const economy_report& report, entity_id id, bool open)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return {};
    const building_component& b = bit->second;
    std::string line;
    ImGui::PushTextWrapPos(0.0f);
    if (b.ticks_remaining > 0)
    {
        const construction_read rd = read_construction(w, reg, b.type, b.target_resource,
                                                       b.recipe, b.tile, b.state_idle,
                                                       construction_days_left(b));
        line = construction_status(rd, construction_days_left(b)); // days (Ben, 2026-10-24)
        ImGui::TextColored(construction_status_colour(rd), "%s", line.c_str());
    }
    else if (open)
    {
        const building_running_state rs = classify_building_running(w, &reg, &report, id, b);
        line = running_state_text(rs);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(running_state_colour(rs.kind)), "%s",
                           line.c_str());
    }
    ImGui::PopTextWrapPos();
    return line;
}

// BL-1852 (SELECTION.md § The building element's layout, Ben 2026-12-08: "formula and route
// only"): the Haul line's hover. The bill's formula (LOGISTICS.md § Logistic Points) with
// this building's own terms filled in - the loading, the rate, the effective distance and
// the weakest link's factor - then the route in one line. No per-good cargo, no depot hint.
// The per-weight figure is the economy's own quote (`haul_route_for`), never recomputed.
void draw_haul_formula_tooltip(world& w, const recipe_registry& reg, entity_id id)
{
    const auto bit = w.buildings.find(id);
    if (bit == w.buildings.end())
        return;
    const building_component& b = bit->second;
    const auto tit = w.tiles.find(b.tile);
    if (tit == w.tiles.end())
        return;
    entity_id who = null_entity;
    if (const auto nit = w.tile_to_nation.find(b.tile); nit != w.tile_to_nation.end())
        who = nit->second;
    const bool rig = placement_rules::is_offshore_rig(tit->second.substrate, b.type, b.target_resource);
    const haul_route_view r = haul_route_for(w, &reg, who, b.tile, rig);
    ImGui::BeginTooltip();
    ImGui::TextUnformatted("Haul bill per month");
    ImGui::Separator();
    ImGui::TextDisabled("quantity x haul weight x (loading + rate x distance x factor)");
    if (!r.reachable)
        ImGui::TextUnformatted(r.no_port ? "No own port in reach: nothing can be hauled."
                                         : "No route to its market: nothing can be hauled.");
    else if (r.at_centre)
        ImGui::Text("Per unit of weight: loading %.2f, no distance = %.2f cr",
                    static_cast<double>(lp_bill_loading), static_cast<double>(r.per_weight));
    else
    {
        ImGui::Text("Loading %.2f + rate %.2f x distance %.0f x factor %.0f%%",
                    static_cast<double>(lp_bill_loading), static_cast<double>(lp_bill_rate),
                    static_cast<double>(r.distance), static_cast<double>(std::lround(r.weakest * 100.0f)));
        if (r.mode != 0)
            ImGui::TextDisabled("plus the %s's transfer at each hub", haul_mode_word(r.mode));
        ImGui::Text("= %.3f cr per unit of haul weight", static_cast<double>(r.per_weight));
    }
    ImGui::Separator();
    ImGui::TextDisabled("%s", haul_route_text(r).c_str());
    ImGui::EndTooltip();
}


// The WORKFORCE ROW, read-only (BL-1322; SELECTION.md § The building element's
// layout; PRODUCTION.md § Workforce target and the auto-solver, Ben 2026-10-13).
// The game sets the player's workforce — one 25 % step a quarter toward the most
// profitable level — so the slider and the Auto control retired with player
// workforce control, and this bar is the only workforce surface: the target as a
// filled bar, the percentage to its RIGHT. Drawn by the expanded building card
// and the Construction ledger's Buildings view. Returns the percentage as drawn.
std::string draw_workforce_bar(const building_component& b)
{
    const int   target = std::clamp(b.workforce_target, 0, workforce_target_max);
    char        pct[16];
    std::snprintf(pct, sizeof pct, "%d%%", target / 2); // shown as target/2: 200 internal = 100% (BL-1322)
    const float pct_w = ImGui::CalcTextSize("100%").x;
    const float bar_w = std::max(ui::px(40.0f), ImGui::GetContentRegionAvail().x - pct_w
                                            - ImGui::GetStyle().ItemSpacing.x);
    ImGui::ProgressBar(static_cast<float>(target) / static_cast<float>(workforce_target_max),
                       {bar_w, ImGui::GetTextLineHeight()}, "");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Workforce target, set by the game: each month it moves one\n"
                          "25%% step toward the most profitable level (100%% = full employment).\n"
                          "It asks for %s workers.",
                          fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());
    ImGui::SameLine();
    ImGui::TextUnformatted(pct);
    return pct;
}

// --- Unit Selection card: 3-column band, same family as building/tile ---
//
// The class image on the left, the unit's STAT GRID in the centre (BL-1454;
// stat_grid.hpp, military.md § The stat grid) headed by its type and owner, the
// action grid on the right. The former Strength and Roster pages fold into the grid.

// unit_component::type indexes unit_roster_table() directly — corp_command.cpp's
// hire_unit sets it from that same table's index (`cmd.unit_type`), so this is
// a real name lookup, not a guess. An out-of-range index (stale save, a unit
// raised before a roster-table edit) falls back to the honest "Type %u" the
// rest of the codebase already uses for opaque indices, rather than a name
// that might not correspond to what the unit actually is.
std::string unit_roster_display_name(std::uint16_t type)
{
    const auto& table = unit_roster_table();
    if (static_cast<std::size_t>(type) < table.size())
        return table[type].name;
    char buf[24];
    std::snprintf(buf, sizeof buf, "Type %u", static_cast<unsigned>(type));
    return buf;
}

// THE STRENGTH AND UPKEEP LINES (BL-1454 fold of the Strength page): under the
// stat grid, the player's own unit only.
//
// Strength is DERIVED — count x the roster row's quality x the unit's supply
// factor, x100 fixed point (BL-459 removed the stored duplicate of `count`) — so
// the line shows the derivation rather than one opaque number. Count is the HP
// cell's numerator, so it is not repeated.
//
// Upkeep (BL-454): the per-tick credit wage and its goods draw, read from the SAME
// resolve_unit_upkeep the budget and the unit pass read, so the card cannot
// disagree with the money. Silent when no rate is authored (the shipped default):
// an all-zero line would be chrome that says nothing.
static void draw_unit_strength_lines(const world& w, const recipe_registry& reg, const unit_component& u)
{
    ImGui::TextDisabled("Strength");
    ImGui::SameLine();
    ImGui::Text("%lld", static_cast<long long>(unit_strength(w, u)));
    ImGui::SameLine();
    ImGui::TextDisabled("= %d x %.2f quality x %.2f supply", u.count,
                        roster_type_quality_permille(u.type) / 1000.0f,
                        u.supply_factor_permille / 1000.0f);

    const unit_upkeep_draw d = resolve_unit_upkeep(u, reg.military().upkeep);
    if (d.credits > 0.0f || d.any_goods)
    {
        std::string line;
        char        part[64];
        if (d.credits > 0.0f)
        {
            std::snprintf(part, sizeof part, "%.1f cr", static_cast<double>(d.credits));
            line += part;
        }
        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (d.goods[r] <= 0.0f)
                continue;
            std::snprintf(part, sizeof part, "%s%.2f %s", line.empty() ? "" : ", ",
                          static_cast<double>(d.goods[r]), resource_name(static_cast<resource_type>(r)));
            line += part;
        }
        ImGui::TextDisabled("Upkeep / tick");
        ImGui::SameLine();
        ImGui::TextWrapped("%s", line.c_str());
    }
}

// BL-1425: the land class a unit fights as (world/unit_designs.hpp's
// `unit_land_class`, the same rule this file once kept a copy of), and its display
// word (MILITARY.md § Land — the classes). Shared by the Roster page and the unit
// group's rows.
static const char* land_class_display_name(land_class cls)
{
    static constexpr const char* k_class_names[land_class_count] = {
        "Infantry", "Motorised infantry", "Mechanised infantry", "Armour",
        "Light armour", "Artillery", "Air defence", "Not a land fighter",
    };
    const int i = static_cast<int>(cls);
    return (i >= 0 && i < static_cast<int>(land_class_count)) ? k_class_names[i] : "\xe2\x80\x94";
}

namespace {

// The unit card body: the 3-column band shape the building card once had —
// left placeholder image, centre paged accordion, right action grid — but
// read-only (a unit is not yet operable), its orders in the action grid
// (matching the tile/building cards' own slot idiom).
// ASSIGN TO FRONT (BL-1427; MILITARY.md § Fronts, SELECTION.md § The front
// element): the popup the unit card and the unit group share. It lists the fronts
// of the units' own nation, each named by neighbour and span (front_view.cpp's
// label, disambiguated where one neighbour has two), plus Unassign; the entry
// every unit already sits on is checked. A press queues one `assign_front` per
// unit (pending_front_assign; app::render sends them). Pressing the checked front
// again UNASSIGNS — the toggle rule, a visible state undone by its own press.
void draw_assign_front_popup(const world& w, ui_state& ui, const char* popup_id,
                             const std::vector<entity_id>& units)
{
    if (!ImGui::BeginPopup(popup_id))
        return;
    entity_id nation = null_entity;
    entity_id shared = null_entity; // the front every unit is on, if they agree
    entity_id body   = null_entity; // BL-1633: the body the lead unit stands on
    bool      agree  = true;
    for (std::size_t i = 0; i < units.size(); ++i)
    {
        const auto it = w.units.find(units[i]);
        if (it == w.units.end())
            continue;
        if (nation == null_entity)
        {
            nation = it->second.owner;
            shared = it->second.front;
            if (const auto pt = w.tiles.find(it->second.position); pt != w.tiles.end())
                body = pt->second.body;
        }
        else if (it->second.front != shared)
            agree = false;
    }
    auto queue = [&](entity_id tile) {
        ui.pending_front_assign.clear();
        for (const entity_id u : units)
            ui.pending_front_assign.emplace_back(u, tile);
        ImGui::CloseCurrentPopup();
    };

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                       units.size() > 1 ? "Assign %d units to front" : "Assign to front",
                       static_cast<int>(units.size()));
    ImGui::Separator();
    // BL-1633 (MILITARY.md § Space): a land unit fights on the body it stands on and
    // an assignment to a front on another body is refused, so only the fronts on the
    // units' own body are offered. A group shares one tile: its lead's body is all of
    // theirs.
    const std::vector<front_view>& fronts = fronts_of(w, nation);
    int offered = 0;
    for (const front_view& fv : fronts)
        if (fv.body == body)
            ++offered;
    if (offered == 0)
        ImGui::TextDisabled("%s", fronts.empty() ? "This nation has no fronts."
                                                 : "This nation has no fronts on this body.");
    for (const front_view& fv : fronts)
    {
        if (fv.body != body)
            continue;
        const bool on = agree && shared == fv.f.key;
        ImGui::PushID(static_cast<int>(fv.f.key));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(
            front_stance_colour(stance_toward(w, nation, fv.f.neighbour))));
        const bool pressed = ImGui::MenuItem(fv.label.c_str(), nullptr, on);
        ImGui::PopStyleColor();
        if (pressed)
            queue(on ? null_entity : fv.f.key); // the key is a tile of its own span
        ImGui::PopID();
    }
    ImGui::Separator();
    const bool none = agree && shared == null_entity;
    ImGui::BeginDisabled(none);
    if (ImGui::MenuItem("Unassign", nullptr, none))
        queue(null_entity);
    ImGui::EndDisabled();
    ImGui::EndPopup();
}

// BL-1504 (MILITARY.md § Defend province): an ability beside a front assignment, for ground
// a front does not cover. True when every unit already defends the province it stands in.
bool units_all_defending(const world& w, const std::vector<entity_id>& units)
{
    bool all = !units.empty();
    for (const entity_id u : units)
    {
        const auto it = w.units.find(u);
        all = all && it != w.units.end() && it->second.defend_province != no_province
           && it->second.defend_province == w.provinces.province_of(it->second.position);
    }
    return all;
}

// The press: each unit defends the province it stands in, or, when they all already do,
// the order clears (the toggle rule). A unit that cannot is refused by the verb.
void queue_defend_province(const world& w, ui_state& ui, const std::vector<entity_id>& units)
{
    const bool clearing = units_all_defending(w, units);
    ui.pending_defend_province.clear();
    for (const entity_id u : units)
        if (const auto it = w.units.find(u); it != w.units.end())
            ui.pending_defend_province.emplace_back(
                u, clearing ? no_province : w.provinces.province_of(it->second.position));
}

// A shield with a post at its centre - the Defend province glyph: "stand here", apart from
// March's arrow and Assign to front's flag.
void glyph_defend(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    const float top = c.y - r * 0.70f, shoulder = c.y + r * 0.10f, tip = c.y + r * 0.80f, half = r * 0.62f;
    const ImVec2 outline[] = {{c.x - half, top}, {c.x + half, top}, {c.x + half, shoulder}, {c.x, tip}, {c.x - half, shoulder}};
    dl->AddPolyline(outline, 5, col, ImDrawFlags_Closed, 2.2f);
    dl->AddLine({c.x, top + r * 0.30f}, {c.x, shoulder + r * 0.20f}, col, 2.2f);
}

// A flag over a staff — the Assign to front glyph (BL-1427): "stand on a line",
// apart from March's arrow (go there) and Halt's bars (stop).
void glyph_front(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddLine({c.x - r * 0.40f, c.y - r * 0.60f}, {c.x - r * 0.40f, c.y + r * 0.60f}, col, 2.2f);
    dl->AddTriangleFilled({c.x - r * 0.40f, c.y - r * 0.60f},
                          {c.x + r * 0.55f, c.y - r * 0.35f},
                          {c.x - r * 0.40f, c.y - r * 0.10f}, col);
    dl->AddLine({c.x - r * 0.70f, c.y + r * 0.60f}, {c.x + r * 0.70f, c.y + r * 0.60f}, col, 2.2f);
}

void draw_unit_selection_body(const world& w, const recipe_registry& reg, ui_state& ui)
{
    const entity_id sel = ui.selected_entity;
    const auto uit = w.units.find(sel);
    if (uit == w.units.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }
    const ImGuiStyle& style   = ImGui::GetStyle();
    ImDrawList*        dl      = ImGui::GetWindowDrawList();
    const float         avail   = ImGui::GetContentRegionAvail().x;
    const float         total_h = ImGui::GetContentRegionAvail().y;
    const float         spacing = style.ItemSpacing.x;
    const float         left_w  = avail * 0.25f;
    const float         right_w = avail * 0.25f;
    const float       center_w  = std::max(ui::px(80.0f), avail - left_w - right_w - 2.0f * spacing);

    // ── Left quarter: the class's image (the designer's, assets/units/<class>.png),
    //    or the placeholder soldier where the class has none ──
    {
        const ImVec2 p  = ImGui::GetCursorScreenPos();
        const ImVec2 mx = {p.x + left_w, p.y + total_h};
        dl->AddRectFilled(p, mx, ui::style::well_alt, 3.0f); // BL-1781: an inset (STYLE.md § 3)
        const unit_art& art = unit_art_for(unit_land_class(uit->second));
        if (art.tex != nullptr && art.width > 0 && art.height > 0)
        {
            const float sc = std::min((left_w - ui::px(8.0f)) / static_cast<float>(art.width),
                                      (total_h - ui::px(8.0f)) / static_cast<float>(art.height));
            const float iw = static_cast<float>(art.width) * sc, ih = static_cast<float>(art.height) * sc;
            const ImVec2 i0 = {p.x + (left_w - iw) * 0.5f, p.y + (total_h - ih) * 0.5f};
            dl->AddImage(reinterpret_cast<ImTextureID>(art.tex), i0, {i0.x + iw, i0.y + ih});
        }
        else
        {
            const ImVec2 gc = {(p.x + mx.x) * 0.5f, (p.y + mx.y) * 0.5f};
            const float  gr = std::min(left_w, total_h) * 0.5f - ui::px(10.0f);
            glyph_soldier(dl, gc, std::max(4.0f, gr), IM_COL32(190, 200, 210, 255));
        }
        dl->AddRect(p, mx, ui::style::rule, 3.0f);
        ImGui::Dummy({left_w, total_h});
    }
    ImGui::SameLine();

    // ── Centre half: type and owner, then the stat grid (BL-1454) ──
    {
        const unit_component& u = uit->second;
        ImGui::BeginChild("##unit_grid", {center_w, total_h}, true, ImGuiWindowFlags_NoSavedSettings);

        // The type name is the designer's second door (military.md § The designer) on
        // the player's own unit: it opens the designer for the unit's class, lit while
        // open, and pressing it again closes it. A rival's unit shows the name only.
        const std::string nm = unit_roster_display_name(u.type);
        if (is_player_side(w, u.owner) && kit_slot_count(unit_land_class(u)) > 0)
        {
            const land_class lc = unit_land_class(u);
            if (ImGui::Selectable((nm + "##unit_type_designer").c_str(), unit_designer_open_on(ui, lc), 0,
                                  {ImGui::CalcTextSize(nm.c_str()).x, 0.0f}))
                toggle_unit_designer(ui, lc);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Open the designer for this class");
            ui.designer.card_type_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
            ui.designer.card_type_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        }
        else
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", nm.c_str());
        ImGui::SameLine();
        const char* owner_name = owner_display_name(w, u.owner); // BL-1406: a nation's unit
        ImGui::TextDisabled("%s \xc2\xb7 %s", land_class_display_name(unit_land_class(u)),
                            owner_name != nullptr ? owner_name : "\xe2\x80\x94");

        draw_stat_grid("unit_card", unit_stat_bands(w, reg, sel), ImGui::GetContentRegionAvail().x);
        // BL-1643 (MILITARY.md § Artillery fires shells): artillery's range, and what its kit
        // adds to it - the batteries' own line, since no missile is carried any longer.
        if (const int range = artillery_range_tiles(reg, u); range > 0)
        {
            const uint8_t tr = artillery_traits(u);
            std::string line = "Range " + std::to_string(range) + (range == 1 ? " tile" : " tiles");
            if (tr & k_art_keeps_pace)      line += " \xc2\xb7 Self-propelled";
            if (tr & k_art_counter_battery) line += " \xc2\xb7 Counter-battery radar";
            if (tr & k_art_precision)       line += " \xc2\xb7 Precision shells";
            ImGui::TextUnformatted(line.c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Each day it stands still, it shells one hostile unit within %d tiles, "
                                  "without entering its province.%s%s%s", range,
                                  (tr & k_art_keeps_pace) ? "\nSelf-propelled: it marches as fast as the force on its front." : "",
                                  (tr & k_art_counter_battery) ? "\nCounter-battery radar: hostile artillery in range first." : "",
                                  (tr & k_art_precision) ? "\nPrecision shells: more of each strike lands." : "");
        }
        draw_missile_section(w, reg, ui, sel); // BL-1431: air defence intercepts (BL-1643: no land unit launches)

        // What the grid does not hold: an older design, a refit in progress, the front.
        if (is_player_side(w, u.owner))
        {
            if (unit_design_stale(w, u) && !unit_refitting(u))
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::research_warning),
                                   "On an older design \xe2\x80\x94 refit to take the live one");
            if (unit_refitting(u))
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                                   "Refitting to %s \xe2\x80\x94 %d d left",
                                   unit_roster_display_name(u.refit_type).c_str(), u.refit_days);
            if (const front_view* fv = front_by_key(w, u.owner, u.front))
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(
                                       front_stance_colour(stance_toward(w, u.owner, fv->f.neighbour))),
                                   "Front: %s", fv->label.c_str());
            // BL-1737 (SELECTION.md § The army group element): the unit's army group, a
            // press back to the group's card.
            if (u.army_group != null_entity && w.army_groups.count(u.army_group) != 0
                && is_player_side(w, u.owner))
            {
                const std::string an = "In the " + army_group_name(w, u.army_group);
                if (ImGui::Selectable((an + "##unit_army").c_str(), false, 0,
                                      {ui::fit_width(an.c_str()) + ImGui::GetStyle().FramePadding.x, 0.0f}))
                    select_army_group(w, ui, u.army_group);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Open this army group's card");
            }
            // Supply (BL-454): an unpaid wage, an unmet draw or standing past the reach
            // field weakens the unit; the grid's stocks do not show it, so say it here.
            if (u.supply_factor_permille < 1000)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                                   "Unsupplied: strength at %.0f%%", u.supply_factor_permille / 10.0f);
            // The Strength page's lines (BL-1454 fix round, cold review): the derived
            // strength with its derivation, and the Upkeep / tick line, so the card
            // cannot disagree with the money.
            draw_unit_strength_lines(w, reg, u);
        }
        ImGui::EndChild();
    }
    ImGui::SameLine();

    // ── Right quarter: 2x3 action grid — Defend province, plus March/Halt/Disband
    // (BL-575, replacing three of the five reserved slots) ──
    {
        ImGui::BeginChild("##unit_actions", {right_w, total_h}, false,
                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
        const float  bw  = (right_w - spacing) / 2.0f;
        const float  bh  = (total_h - 2.0f * spacing) / 3.0f;
        const ImVec2 bsz = {bw, bh};

        // Units carry no corp.assets entry (unlike buildings), so ownership is
        // read straight off unit_component::owner rather than through
        // is_player_owned (which walks corp.assets and would always miss a
        // unit). A rival's unit is intel-only: every press below is disabled.
        const bool owned = is_player_side(w, uit->second.owner); // BL-1406: the nation's unit

        // Defend province (Ben, 2026-11-09: it replaced Go to here): a toggle, lit while the
        // unit defends the province it stands in, as March is lit while armed.
        {
            const std::vector<entity_id> one{ sel };
            const bool  defending = owned && units_all_defending(w, one);
            const char* tip = !owned    ? "Competitor unit - intel only"
                            : defending ? "Defending this province - press to clear the order"
                                        : "Defend province - hold the province this unit stands in";
            if (defending)
            {
                const ImVec2 pmin = ImGui::GetCursorScreenPos();
                dl->AddRect({pmin.x - ui::px(2.0f), pmin.y - ui::px(2.0f)}, {pmin.x + bsz.x + ui::px(2.0f), pmin.y + bsz.y + ui::px(2.0f)},
                           palette::selection, 4.0f, 0, 2.0f);
            }
            if (tile_icon_button("##unit_defend", bsz, owned, tip, glyph_defend) && owned)
                queue_defend_province(w, ui, one);
        }
        ImGui::SameLine();

        // March (BL-575): arms province-picking mode on the Planetary canvas
        // (body_surface_canvas.cpp reads pending_march_unit and, on the next
        // province click, fills pending_march_dest_tile for app::render
        // to dispatch as corp_verb::march_unit). Visible armed state via the
        // same accent-ring "primed" idiom the building card's Auto button
        // uses — and per the project's toggle rule (any control whose active
        // state is visible is a toggle), pressing March again while armed for
        // THIS unit cancels the pick rather than re-arming it.
        {
            const bool  armed = owned && (ui.pending_march_unit == sel);
            const char* tip   = !owned ? "Competitor unit - intel only"
                               : armed ? "March - click a tile to send this unit (click again to cancel)"
                                       : "March - pick a destination tile (or right-click one on the map)";
            if (armed)
            {
                const ImVec2 pmin = ImGui::GetCursorScreenPos();
                dl->AddRect({pmin.x - ui::px(2.0f), pmin.y - ui::px(2.0f)}, {pmin.x + bsz.x + ui::px(2.0f), pmin.y + bsz.y + ui::px(2.0f)},
                           palette::selection, 4.0f, 0, 2.0f);
            }
            if (tile_icon_button("##unit_march", bsz, owned, tip, glyph_march) && owned)
                ui.pending_march_unit = armed ? null_entity : sel;
        }

        // Halt (BL-575): clears the movement order immediately — no
        // destination pick needed, unlike March — deferred through
        // pending_halt_unit for app::render, the same shape as every other
        // world-mutating press on this card (UI surfaces hold only
        // `const world&`).
        {
            const char* tip = owned ? "Halt - clear this unit's movement order"
                                    : "Competitor unit - intel only";
            if (tile_icon_button("##unit_halt", bsz, owned, tip, glyph_halt) && owned)
                ui.pending_halt_unit = sel;
        }
        ImGui::SameLine();

        // Disband (BL-575): permanent, confirm popup — same pattern as the
        // building card's Dismantle (no refund either way, MILITARY.md §
        // Marching; a confirm step is the UI's call, not the seam's).
        {
            const char* tip = owned ? "Disband - permanent. No refund; manpower walks away."
                                    : "Competitor unit - intel only";
            if (tile_icon_button("##unit_disband", bsz, owned, tip, glyph_dismantle) && owned)
                ImGui::OpenPopup("confirm_disband");
        }
        if (ImGui::BeginPopup("confirm_disband"))
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                               "Disband this unit?");
            ImGui::TextDisabled("No refund. This cannot be undone.");
            ImGui::Separator();
            if (ImGui::Button("Disband"))
            {
                ui.pending_disband_unit = sel;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Keep"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        // Refit (Ben, 2026-10-27; MILITARY.md § The muster interface, "Refit to a newer
        // type"): the player's own unit re-equips to a newer model of its class. The
        // menu lists what the nation fields now, live types first, each with its
        // credit price and days; a target the seam would refuse is shown disabled with
        // the reason (`refit_check`, the verb's own checks). The press queues
        // pending_refit_* for app::render, which sends `refit_unit`. While a refit
        // runs the slot shows it instead of the control.
        {
            const unit_component& u = uit->second;
            if (owned && unit_refitting(u))
            {
                char tip[128];
                std::snprintf(tip, sizeof tip, "Refitting to %s \xe2\x80\x94 %d d left",
                              unit_roster_display_name(u.refit_type).c_str(), u.refit_days);
                tile_icon_button("##unit_refit", bsz, /*enabled=*/false, tip, glyph_refit);
            }
            else
            {
                const char* tip = owned ? "Refit - re-equip this unit to a newer type of its class"
                                        : "Competitor unit - intel only";
                if (tile_icon_button("##unit_refit", bsz, owned, tip, glyph_refit) && owned)
                    ImGui::OpenPopup("unit_refit_menu");
            }
        }
        if (ImGui::BeginPopup("unit_refit_menu"))
        {
            const unit_component& u      = uit->second;
            const entity_id       nation = viewing_seat(w);
            std::vector<uint16_t> targets =
                refit_targets(w, nation, u, campaign_roster_band_for(reg.era())); // BL-1434: own row first when its design is stale
            // BL-1447 (4): the live-design entry (the unit's own row) stays FIRST even
            // when that row is obsolete; only the newer rows sink when obsolete.
            std::stable_partition(targets.begin(), targets.end(), [&](uint16_t t) {
                return t == u.type || !roster_row_obsolete(w, nation, t);
            });
            // The goods of each slot the live design changes — bought by EVERY refit,
            // a design refit and a type refit alike (`kit_refit_goods`).
            const land_class lc = unit_land_class(u);
            const std::array<float, resource_count> slot_goods =
                kit_refit_goods(lc, u.kit, design_of(w, nation, lc));
            std::string slot_text;
            for (std::size_t r = 0; r < resource_count; ++r)
                if (slot_goods[r] > 0.0f)
                {
                    char part[64];
                    std::snprintf(part, sizeof part, " + %.0f %s", static_cast<double>(slot_goods[r]),
                                  resource_name(static_cast<resource_type>(r)));
                    slot_text += part;
                }
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Refit to");
            ImGui::Separator();
            if (targets.empty())
                ImGui::TextDisabled("No newer type of this class is fielded now.");
            for (const uint16_t t : targets)
            {
                const corp_command_result why = refit_check(w, reg, nation, sel, t);
                const bool        ok   = (why == corp_command_result::applied);
                const roster_gate& g   = unit_roster_table()[t].gate;
                // BL-1447 (4): a design refit keeps its row, so it buys none of the
                // row's gated goods — "+ kit" names those, and only a type refit pays.
                const bool        kit  = t != u.type && (g.ore_q > 0 || g.farm_q > 0 || g.energy_q > 0);
                char label[256];
                std::snprintf(label, sizeof label, "%s%s%s \xe2\x80\x94 %s%s%s, %d d##refit%u",
                              unit_roster_display_name(t).c_str(),
                              t == u.type ? " (live design)" : "",
                              roster_row_obsolete(w, nation, t) ? " (obsolete)" : "",
                              fmt::credits(refit_credit_cost(reg, u.type, t)).c_str(),
                              kit ? " + kit" : "", slot_text.c_str(), muster_days_for(t),
                              static_cast<unsigned>(t));
                ImGui::BeginDisabled(!ok);
                if (ImGui::Selectable(label) && ok)
                {
                    ui.pending_refit_unit = sel;
                    ui.pending_refit_type = t;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                if (!ok)
                {
                    const char* reason =
                          why == corp_command_result::rejected_state     ? "In a battle"
                        : why == corp_command_result::rejected_placement ? "Not on your own ground"
                        : why == corp_command_result::rejected_funds     ? "Cannot afford it"
                                                                          : "Not fieldable";
                    ImGui::SameLine();
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", reason);
                }
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();

        // Assign to front (BL-1427): the grid's sixth cell, the last reserved slot.
        // The popup lists the unit's nation's fronts; the current one is checked.
        {
            const entity_id cur = uit->second.front;
            const front_view* fv = owned ? front_by_key(w, uit->second.owner, cur) : nullptr;
            std::string tip = !owned ? std::string("Competitor unit - intel only")
                            : fv != nullptr ? "Assign to front - on " + fv->label
                                            : std::string("Assign to front - hold a span of your border");
            if (owned && fv != nullptr)
            {
                // Assigned: the cell wears the primed ring, as March does when armed.
                const ImVec2 pmin = ImGui::GetCursorScreenPos();
                dl->AddRect({pmin.x - ui::px(2.0f), pmin.y - ui::px(2.0f)}, {pmin.x + bsz.x + ui::px(2.0f), pmin.y + bsz.y + ui::px(2.0f)},
                           palette::selection, 4.0f, 0, 2.0f);
            }
            if (tile_icon_button("##unit_front", bsz, owned, tip.c_str(), glyph_front) && owned)
                ImGui::OpenPopup("unit_front_menu");
            draw_assign_front_popup(w, ui, "unit_front_menu", { sel });
        }

        ImGui::EndChild();
    }
}

// THE UNIT GROUP (Ben, 2026-10-27; SELECTION.md § The unit group element): every
// unit of @p unit's owner standing on its tile — exactly what one canvas counter
// draws (body_surface_canvas.cpp groups per (tile, owner), skipping empty units)
// — in ascending id, so the first is the counter's own click target. Derived from
// the selected unit each frame, never stored. Empty for an unknown id.
std::vector<entity_id> unit_group_of(const world& w, entity_id unit)
{
    std::vector<entity_id> out;
    const auto it = w.units.find(unit);
    if (it == w.units.end())
        return out;
    for (const auto& [uid, uc] : w.units)
        if (uc.count > 0 && uc.position == it->second.position && uc.owner == it->second.owner)
            out.push_back(uid);
    std::sort(out.begin(), out.end());
    return out;
}

// One condition bar inside a table cell: a dim track and a filled share, centred
// on the text line, in the canvas counter's colour for the same quantity.
void draw_unit_cell_bar(float share, ImU32 col)
{
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const float  wd = std::max(ui::px(8.0f), ImGui::GetContentRegionAvail().x);
    const float  lh = ImGui::GetTextLineHeight();
    const float  bh = std::max(ui::px(4.0f), lh * 0.40f);
    const float  y0 = p.y + (lh - bh) * 0.5f;
    dl->AddRectFilled({p.x, y0}, {p.x + wd, y0 + bh}, ui::style::rule, 2.0f); // BL-1781: the track
    const float s = std::clamp(share, 0.0f, 1.0f);
    if (s > 0.0f)
        dl->AddRectFilled({p.x, y0}, {p.x + wd * s, y0 + bh}, col, 2.0f);
    ImGui::Dummy({wd, lh});
}

// The unit group element: what a press on a counter of several units opens. A
// header naming the owner, the count and the tile; then the 3-column band's
// shape with the counter itself in the left quarter and one row per unit across
// the rest — a row is the door to that unit's card, whose header carries the way
// back. HP, readiness and morale for the player's own units only (BL-068, the
// counter's own rule): a rival's row says what it is and how many men it has.
//
// BL-1737 (SELECTION.md § The army group element): with @p army a group of the player's,
// the same element names the group and carries Merge, Split off and a tick box a row;
// without one, a stack or dragged group of the player's carries Form group.
void draw_unit_group_selection(const world& w, const recipe_registry& reg, ui_state& ui,
                               const std::vector<entity_id>& group, entity_id army = null_entity)
{
    const unit_component& head = w.units.at(group.front());
    const bool  own     = is_player_side(w, head.owner);
    const float bar_w   = ImGui::GetContentRegionAvail().x;
    const float frame_h = ImGui::GetFrameHeight();
    const int   n       = static_cast<int>(group.size());
    ui.army_drawn.form_x = ui.army_drawn.form_y = -1.0f;
    ui.army_drawn.merge_x = ui.army_drawn.merge_y = -1.0f;
    ui.army_drawn.split_x = ui.army_drawn.split_y = -1.0f;
    ui.army_drawn.split_enabled = false;
    ui.army_drawn.ticks.clear();
    ui.army_drawn.merge_rows.clear();
    // The ticks belong to one group; another group shown starts them empty, and a
    // fallen unit leaves them.
    if (ui.army_ticks_for != army)
    {
        ui.army_ticks_for = army;
        ui.army_ticks.clear();
    }
    ui.army_ticks.erase(std::remove_if(ui.army_ticks.begin(), ui.army_ticks.end(),
                                       [&](entity_id u) {
                                           return std::find(group.begin(), group.end(), u) == group.end();
                                       }),
                        ui.army_ticks.end());
    const auto centre_of_last = [](float& x, float& y) {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        x = (a.x + b.x) * 0.5f;
        y = (a.y + b.y) * 0.5f;
    };

    // ── Header: Owner · N units · tile col, row .................... [>] ──
    {
        const char* owner_name = owner_display_name(w, head.owner);
        if (army != null_entity) // BL-1737: an army group reads by its name
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                               army_group_name(w, army).c_str());
        else
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                               owner_name != nullptr ? owner_name : "\xe2\x80\x94");
        ImGui::SameLine();
        // BL-1508: a dragged group may span tiles, and then names how many.
        std::set<entity_id> group_tiles;
        for (const entity_id uid : group)
            group_tiles.insert(w.units.at(uid).position);
        if (group_tiles.size() > 1)
            ImGui::TextDisabled("%d unit%s \xc2\xb7 %d tiles", n, n == 1 ? "" : "s", static_cast<int>(group_tiles.size()));
        else if (const auto tit = w.tiles.find(head.position); tit != w.tiles.end())
            ImGui::TextDisabled("%d unit%s \xc2\xb7 tile %d, %d", n, n == 1 ? "" : "s",
                                tit->second.grid_x, tit->second.grid_y);
        else
            ImGui::TextDisabled("%d unit%s", n, n == 1 ? "" : "s");
        // Assign to front (BL-1427): every unit of the group, one press — the
        // player's own groups only. Left of 'go to', as the card's "< Group" is.
        if (own)
        {
            const float gap = ImGui::GetStyle().ItemSpacing.x;
            const float pad = ImGui::GetStyle().FramePadding.x * 2.0f;
            const char* lbl = "Assign to front";
            const float bw  = ui::fit_width(lbl) + pad;
            const char* dlb = "Defend";
            const float dw  = ui::fit_width(dlb) + pad;
            // Defend province (Ben, 2026-11-09): the group's own press, as the card's is.
            // BL-1695: both presses stand clear of the pin toggle, left of 'go to'.
            const float right = bar_w - frame_h - pin_header_reserve();
            // BL-1737 (SELECTION.md § The army group element): Merge and Split off on an
            // army group; Form group on a stack or dragged group. Left of Defend.
            float left_of = right - bw - gap - dw;
            if (army != null_entity)
            {
                const char* mlb = "Merge";
                const char* slb = "Split off";
                const float mw  = ui::fit_width(mlb) + pad;
                const float sw  = ui::fit_width(slb) + pad;
                const std::vector<entity_id> others = [&] {
                    std::vector<entity_id> v;
                    for (const entity_id g : army_groups_of(w, head.owner))
                        if (g != army && !army_group_members(w, g).empty())
                            v.push_back(g);
                    return v;
                }();
                ImGui::SameLine(left_of - gap - sw - gap - mw);
                ImGui::BeginDisabled(others.empty());
                if (ImGui::Button("Merge##army_merge", {mw, frame_h}))
                    ImGui::OpenPopup("army_merge_menu");
                ImGui::EndDisabled();
                centre_of_last(ui.army_drawn.merge_x, ui.army_drawn.merge_y);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip(others.empty() ? "You have no other army group to merge into this one"
                                                     : "Take every unit of another of your army groups into this one");
                if (ImGui::BeginPopup("army_merge_menu"))
                {
                    for (const entity_id g : others)
                    {
                        const std::vector<entity_id> gm = army_group_members(w, g);
                        char lbl[96];
                        std::snprintf(lbl, sizeof lbl, "%s  (%d unit%s)##merge%u", army_group_name(w, g).c_str(),
                                      static_cast<int>(gm.size()), gm.size() == 1 ? "" : "s",
                                      static_cast<unsigned>(g));
                        if (ImGui::Selectable(lbl))
                        {
                            ui.pending_army_group.kind   = 2;
                            ui.pending_army_group.target = army;
                            ui.pending_army_group.units  = gm;
                        }
                        float rx = 0.0f, ry = 0.0f;
                        centre_of_last(rx, ry);
                        ui.army_drawn.merge_rows.push_back({ g, { rx, ry } });
                    }
                    ImGui::EndPopup();
                }
                const int ticked = static_cast<int>(ui.army_ticks.size());
                const bool can_split = ticked >= 1 && ticked < n;
                ImGui::SameLine(left_of - gap - sw);
                ImGui::BeginDisabled(!can_split);
                if (ImGui::Button("Split off##army_split", {sw, frame_h}))
                {
                    std::vector<entity_id> picked = ui.army_ticks;
                    std::sort(picked.begin(), picked.end());
                    ui.pending_army_group.kind   = 3;
                    ui.pending_army_group.target = null_entity;
                    ui.pending_army_group.units  = picked;
                    ui.army_ticks.clear();
                }
                ImGui::EndDisabled();
                centre_of_last(ui.army_drawn.split_x, ui.army_drawn.split_y);
                ui.army_drawn.split_enabled = can_split;
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip(can_split ? "Move the ticked units into a new army group"
                                                : "Tick the units to split off, leaving at least one");
                left_of -= gap + sw + gap + mw;
            }
            else if (n >= 2)
            {
                const char* flb = "Form group";
                const float fw  = ui::fit_width(flb) + pad;
                ImGui::SameLine(left_of - gap - fw);
                if (ImGui::Button("Form group##army_form", {fw, frame_h}))
                {
                    ui.pending_army_group.kind   = 1;
                    ui.pending_army_group.target = null_entity;
                    ui.pending_army_group.units  = group;
                }
                centre_of_last(ui.army_drawn.form_x, ui.army_drawn.form_y);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Put every unit shown into a new army group");
                left_of -= gap + fw;
            }
            ImGui::SameLine(right - bw - gap - dw);
            const bool group_defending = units_all_defending(w, group);
            if (group_defending)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button("Defend##unit_group_defend", {dw, frame_h}))
                queue_defend_province(w, ui, group);
            if (group_defending)
                ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(group_defending ? "Defending their provinces - press to clear the orders"
                                                  : "Every unit of this group defends the province it stands in");
            ImGui::SameLine(right - bw);
            if (ImGui::Button("Assign to front##unit_group_front", {bw, frame_h}))
                ImGui::OpenPopup("unit_group_front_menu");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Assign every unit of this group to one front");
            draw_assign_front_popup(w, ui, "unit_group_front_menu", group);
        }
        ImGui::SameLine(bar_w - frame_h);
        if (ImGui::Button(">##unit_group_goto", {frame_h, frame_h}))
            focus_on_entity(w, ui, group.front());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Go to");
    }
    ImGui::Separator();

    const float avail   = ImGui::GetContentRegionAvail().x;
    const float total_h = ImGui::GetContentRegionAvail().y;
    const float left_w  = avail * 0.16f; // narrower than the card's quarter: the grid needs the width (BL-1454)

    // ── Left quarter: the counter, as the canvas draws it ──
    {
        long long men = 0, est = 0, ready_men = 0;
        for (const entity_id uid : group)
        {
            const unit_component& u = w.units.at(uid);
            men       += u.count;
            est       += unit_establishment(u);
            ready_men += static_cast<long long>(u.count) * u.readiness_permille;
        }
        ImDrawList*  dl = ImGui::GetWindowDrawList();
        const ImVec2 p  = ImGui::GetCursorScreenPos();
        const ImVec2 mx = {p.x + left_w, p.y + total_h};
        dl->AddRectFilled(p, mx, ui::style::well_alt, 3.0f); // BL-1781: an inset (STYLE.md § 3)
        const entity_id player_owner = viewing_seat(w);
        const ImU32 fill = palette::corp_identity_colour(
            head.owner == player_owner ? viewing_seat(w) : head.owner, viewing_seat(w));
        const float r = std::max(ui::px(6.0f), std::min(left_w / 2.6f, total_h / 1.9f));
        icons::unit_counter(dl, {(p.x + mx.x) * 0.5f, (p.y + mx.y) * 0.5f}, r, fill, n,
                            est > 0 ? static_cast<float>(men) / static_cast<float>(est) : 0.0f,
                            men > 0 ? static_cast<float>(ready_men) / static_cast<float>(men) / 1000.0f : 0.0f,
                            /*show_bars=*/own);
        dl->AddRect(p, mx, ui::style::rule, 3.0f);
        ImGui::Dummy({left_w, total_h});
    }
    ImGui::SameLine();

    // ── The group's stat grid (BL-1454): each cell the group's mean, its range beneath ──
    {
        const float grid_w = std::max(ui::px(160.0f), (avail - left_w) * 0.52f);
        ImGui::BeginChild("##unit_group_grid", {grid_w, total_h}, false, ImGuiWindowFlags_NoSavedSettings);
        draw_stat_grid("unit_group", unit_group_stat_bands(w, reg, group), ImGui::GetContentRegionAvail().x);
        ImGui::EndChild();
    }
    ImGui::SameLine();

    // ── The rest: one row per unit ──
    const ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY
                             | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
    const bool ticks = army != null_entity; // BL-1737: Split off picks its rows
    if (ImGui::BeginTable("##unit_group_rows", ticks ? 7 : 6, tf, {0.0f, total_h}))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        if (ticks)
            ImGui::TableSetupColumn("##tick", ImGuiTableColumnFlags_WidthFixed, frame_h);
        ImGui::TableSetupColumn("Unit",      ImGuiTableColumnFlags_None, 2.0f);
        ImGui::TableSetupColumn("Fights as", ImGuiTableColumnFlags_None, 1.4f);
        ImGui::TableSetupColumn("Men",       ImGuiTableColumnFlags_None, 1.0f);
        ImGui::TableSetupColumn("HP",        ImGuiTableColumnFlags_None, 1.0f);
        ImGui::TableSetupColumn("Readiness", ImGuiTableColumnFlags_None, 1.3f);
        ImGui::TableSetupColumn("Morale",    ImGuiTableColumnFlags_None, 1.0f);
        chrome::headers_row();

        entity_id open = null_entity;
        for (const entity_id uid : group)
        {
            const unit_component& u = w.units.at(uid);
            ImGui::PushID(static_cast<int>(uid));
            ImGui::TableNextRow();
            const int c0 = ticks ? 1 : 0;

            if (ticks)
            {
                ImGui::TableSetColumnIndex(0);
                const auto at = std::find(ui.army_ticks.begin(), ui.army_ticks.end(), uid);
                bool on = at != ui.army_ticks.end();
                if (ImGui::Checkbox("##tick", &on))
                {
                    if (on)
                        ui.army_ticks.push_back(uid);
                    else
                        ui.army_ticks.erase(std::find(ui.army_ticks.begin(), ui.army_ticks.end(), uid));
                }
                float tx = 0.0f, ty = 0.0f;
                centre_of_last(tx, ty);
                ui.army_drawn.ticks.push_back({ uid, { tx, ty } });
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Tick to split this unit off");
            }

            ImGui::TableSetColumnIndex(c0 + 0);
            if (ImGui::Selectable(unit_roster_display_name(u.type).c_str(), false,
                                  ticks ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_SpanAllColumns))
                open = uid;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Open this unit's card");

            ImGui::TableSetColumnIndex(c0 + 1);
            ImGui::TextUnformatted(land_class_display_name(unit_land_class(u)));

            ImGui::TableSetColumnIndex(c0 + 2);
            const int est = unit_establishment(u);
            // A rival's row shows its condition once SIGHTED (Ben, 2026-11-27): beside one of
            // the player's units, in a battle with them, or revealed by recon (stat_grid.hpp).
            const bool shown = own || unit_seen_by_player(w, uid);
            if (shown)
                ImGui::Text("%d / %d", u.count, est);
            else
                ImGui::Text("%d", u.count);

            ImGui::TableSetColumnIndex(c0 + 3);
            if (shown)
                draw_unit_cell_bar(est > 0 ? static_cast<float>(u.count) / est : 0.0f, palette::unit_hp);
            else
                ImGui::TextDisabled("\xe2\x80\x94");

            ImGui::TableSetColumnIndex(c0 + 4);
            if (shown)
                draw_unit_cell_bar(u.readiness_permille / 1000.0f, palette::unit_readiness);
            else
                ImGui::TextDisabled("\xe2\x80\x94");

            ImGui::TableSetColumnIndex(c0 + 5);
            if (shown)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::unit_morale),
                                   "%.0f%%", u.morale_permille / 10.0f);
            else
                ImGui::TextDisabled("\xe2\x80\x94");

            ImGui::PopID();
        }
        ImGui::EndTable();

        // A row opens that unit's card; the card's header carries the way back.
        if (open != null_entity)
        {
            ui.selected_entity      = open;
            ui.selection_unit_group = false;
            ui.selection_unit_page  = 0;
            ui.selection_army_group = null_entity; // BL-1737: the unit's card names the way back
        }
    }
}

// The action grid RETARGETED to an expanded building (BL-1312; SELECTION.md
// § The building element's layout, item 2). The same 2x3 cell layout as the
// tile's grid, holding the building's four actions — the element's designated
// place to ACT, while the cards present. Lifted out of the retired standalone
// building layout unchanged: same ids, same toggles, same deferral seams.
void draw_building_actions(world& w, const recipe_registry& reg, ui_state& ui, entity_id sel,
                           float right_w, float total_h)
{
    const auto bit = w.buildings.find(sel);
    if (bit == w.buildings.end())
        return;
    building_component& building = bit->second; // mutable: Mothball flips decommissioned directly
    const ImGuiStyle&   style    = ImGui::GetStyle();
    const float         spacing  = style.ItemSpacing.x;

    ImGui::BeginChild("##building_actions", {right_w, total_h}, false,
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    // BL-1852: ONE column of three cells (Mothball, Dismantle, Open in ledger) - the slim
    // rail. The grid's reserved cells are dropped, not drawn.
    (void)spacing;
    const float  bw  = right_w;
    const float  bh  = (total_h - 2.0f * style.ItemSpacing.y) / 3.0f;
    const ImVec2 bsz = {bw, bh};

    // Deliberately NOT lifted by spectator god view (BL-408): god view
    // grants sight, never hands — a rival's Mothball/Dismantle stay
    // disabled under it, so the lift stays strictly presentational.
    const bool owned = is_viewer_owned(w, sel);

    // Mothball — reversible, no output/no wages while closed. Toggle button
    // (Toggle rule, io-standing-rules.md): its own active state
    // (decommissioned) is what re-clicking undoes.
    {
        const bool mothballed = building.decommissioned;
        const char* tip = !owned      ? "Competitor building - intel only"
                         : mothballed ? "Reopen - resumes output and wages"
                                      : "Mothball - stops output and wages. Reversible.";
        // Distinct glyph per state (2026-08-15) — a closed box while active, an
        // open one once mothballed — so re-clicking doesn't look like the same
        // action twice.
        if (tile_icon_button("##bld_mothball", bsz, owned, tip,
                             mothballed ? glyph_reopen : glyph_mothball) && owned)
        {
            // BL-1879: applied by app::render (a press in a networked game), not mid-draw.
            ui.construction.pending_mothball = sel;
        }
    }

    // Dismantle — permanent, confirm popup, deferred through pending_demolish
    // (erasing from w.buildings mid-draw would dangle `building`).
    {
        const char* tip = owned ? "Dismantle - permanent. The tile keeps its deposit."
                                : "Competitor building - intel only";
        if (tile_icon_button("##bld_dismantle", bsz, owned, tip, glyph_dismantle) && owned)
            ImGui::OpenPopup("confirm_dismantle");
    }
    if (ImGui::BeginPopup("confirm_dismantle"))
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                           "Dismantle this %s?", building_type_name(building.type));
        ImGui::TextDisabled("This cannot be undone.");
        ImGui::Separator();
        if (ImGui::Button("Dismantle"))
        {
            ui.construction.pending_demolish = sel;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Open in ledger — opens the Construction ledger's Buildings view AIMED at
    // this building (its type group expanded, the building selected), so the
    // levers that left the centre (Method, Workforce) are on screen in one press.
    // A DOOR, not a toggle: its active state is not visible here. ABSENT on a
    // rival's card — the Buildings view is the player's estate — and its cell
    // falls back to Reserved so the rail keeps its three cells.
    if (owned)
    {
        const ImVec2 p_open = ImGui::GetCursorScreenPos();
        ui.construction_ui.open_ledger_x = p_open.x + bsz.x * 0.5f;
        ui.construction_ui.open_ledger_y = p_open.y + bsz.y * 0.5f;
        if (tile_icon_button("##bld_open_ledger", bsz, true,
                             "Open this building in the Buildings ledger",
                             glyph_roster))
        {
            close_all_panels(ui);
            ui.show_construction_panel = true;
            ui.construction.panel_view = 1; // Buildings
            ui.construction.buildings_expanded = building_group_name(w, reg, building);
            ui.selected_entity = sel; // already true; stated because the aim depends on it
        }
    }
    else
    {
        ui.construction_ui.open_ledger_x = -1.0f;
        ui.construction_ui.open_ledger_y = -1.0f;
        tile_icon_button("##bld_reserved3", bsz, /*enabled=*/false, "Reserved", glyph_reserved);
    }

    ImGui::EndChild();
}

// Name of a tile's road tier, or nullptr when the tile carries no road (BL-184).
// The wording matches the construction ledger's tier affordances below and the
// canvas weight ladder (Track thin/dim -> Highway thick/bright); >3 reads as the
// top tier, exactly as body_surface_canvas.cpp's switch default does.
const char* road_tier_name(std::uint8_t road_level)
{
    switch (road_level)
    {
        case 0:  return nullptr;
        case 1:  return "Track";
        case 2:  return "Road";
        default: return "Highway";
    }
}

// ---------------------------------------------------------------------------
// The battle card (BL-469)
// ---------------------------------------------------------------------------
// The question it answers, from the item's own question-log entry: "How is my
// battle going, and what does leaving cost right now?" The dispatch stream
// (BL-468) is the other half — that one narrates, this one COMMANDS.
//
// It owns its whole layout, header included, the way the tile card does, because
// its top region is a map rather than the shared three-column band.
//
// VISIBILITY (BL-068): the player's own battle shows everything. A rival-vs-rival
// battle shows the participants, the round and who is winning — and NO per-unit
// detail, because that is a rival's internals. The withdraw press is disabled
// with a reason rather than hidden, so the rule reads as a rule instead of as a
// missing button.

/// Resolve the selected battle, or nullptr. Also clears a stale selection — a
/// battle ends and is erased, and a card pointing at one that finished should
/// fall back cleanly rather than draw nothing forever.
/// BL-1241: ask the ground layer for the neighbourhood page around @p tile
/// (baked next frame, so the view shows the canvas's own baked ground).
static void request_neighbourhood_page(const world& w, ui_state& ui, entity_id tile, int radius)
{
    const auto it = w.tiles.find(tile);
    if (it == w.tiles.end())
        return;
    ground_neigh_request& q = ui.ground_neigh_req;
    q.body   = it->second.body;
    q.tile   = tile;
    q.col    = it->second.grid_x;
    q.row    = it->second.grid_y;
    q.radius = radius;
    q.valid  = true;
}

/// The convoy card (BL-1506; SELECTION.md § The convoy element): cargo, owner, route and
/// arrival. Another nation's convoy names its owner and how it travels; its cargo and
/// route stay private (DISCOVERY.md). False when the id has arrived or been cut: the
/// selection clears itself and the element falls through to the ordinary resolution.
bool draw_convoy_selection(const world& w, ui_state& ui)
{
    const convoy_component* cv = nullptr;
    for (const convoy_component& c : w.convoys)
        if (c.id == ui.selected_convoy && !c.arrived) { cv = &c; break; }
    if (cv == nullptr)
    {
        ui.selected_convoy = 0;
        return false;
    }
    const convoy_component& c = *cv;
    const char* mode = c.mode == convoy_mode::sea ? "Sea"
                     : c.mode == convoy_mode::air ? "Air"
                     : c.mode == convoy_mode::space ? "Space" : "Land";
    chrome::card_kind(chrome::card_title("Convoy", palette::selection), mode); // BL-1781
    ImGui::Separator();
    const bool show_all = is_player_side(w, c.corp) || (ui.spectating && ui.god_view);
    {
        const char* owner_name = owner_display_name(w, c.corp);
        ImGui::Text("Owner: %s", owner_name != nullptr ? owner_name : "-");
    }
    if (!show_all)
    {
        ImGui::TextDisabled("Its cargo and route are private.");
        return true;
    }
    const resource_presentation& rp = presentation_of(c.cargo_resource);
    ImGui::TextUnformatted("Cargo:");
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(rp.colour), "%s", rp.name);
    ImGui::SameLine();
    ImGui::Text("x%.1f", static_cast<double>(c.cargo_qty));
    ImGui::Text("Route: %s -> %s", market_city_name(w, c.source_market).c_str(),
                market_city_name(w, c.dest_market).c_str());
    char overlay[48];
    if (c.held)
        std::snprintf(overlay, sizeof overlay, "held");
    else if (!(c.speed > 0.0f))
        std::snprintf(overlay, sizeof overlay, "%.0f%%  (stalled)",
                      static_cast<double>(c.progress) * 100.0);
    else
    {
        const int eta = static_cast<int>(std::ceil(std::max(0.0f, 1.0f - c.progress) / c.speed));
        std::snprintf(overlay, sizeof overlay, "%.0f%%  arrives in %d mo",
                      static_cast<double>(c.progress) * 100.0, eta);
    }
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 320.0f));
    ImGui::ProgressBar(c.progress, ImVec2{std::min(ImGui::GetContentRegionAvail().x, ui::px(320.0f)), 0.0f}, overlay);
    return true;
}

const active_battle* selected_battle(const world& w, ui_state& ui)
{
    if (!ui.has_battle_selection())
        return nullptr;
    for (const active_battle& b : w.battles)
        if (b.province == ui.selected_battle_province
            && b.attacker == ui.selected_battle_attacker
            && b.defender == ui.selected_battle_defender)
            return &b;
    ui.clear_battle_selection(); // the fight ended; stop pointing at it
    return nullptr;
}

// The phase word is SHARED with the dispatch stream, not redefined here — BL-468
// requires that the two surfaces never disagree about what phase a fight is in,
// and a second copy of the vocabulary is exactly how they would come to.
// battle_phase_word lives in core/battle_dispatch_text.hpp.


/// One side's strength bar, with the decomposition the unit card already prints
/// kept intact — count x quality x supply — so an unsupplied unit VISIBLY fights
/// weaker here for the same reason it does there.
void draw_battle_side(const world& w, const char* label, entity_id corp,
                      const std::vector<entity_id>& units, int strength_permille,
                      bool show_units)
{
    const char* side_name = owner_display_name(w, corp); // BL-1406: a nation's side
    chrome::label(label); // BL-1781: a field label
    ImGui::SameLine();
    ImGui::TextUnformatted(side_name != nullptr ? side_name : "Unknown");

    // The aggregate first: it is the number that answers "am I winning".
    ImGui::ProgressBar(std::clamp(strength_permille / 1000.0f, 0.0f, 1.0f),
                       ImVec2(-1.0f, 0.0f));
    ImGui::TextDisabled("%.1f%% readiness", strength_permille / 10.0f); // BL-1421: side readiness

    if (!show_units)
    {
        // BL-068: a rival's internals stay private. Say so rather than leaving a
        // gap — an absent section reads as a bug, a stated rule reads as a rule.
        ImGui::TextDisabled("Composition unknown — a rival's forces are not yours to count.");
        return;
    }

    for (const entity_id uid : units)
    {
        const auto uit = w.units.find(uid);
        if (uit == w.units.end() || uit->second.count <= 0)
            continue;
        const unit_component& u = uit->second;
        ImGui::Text("%d %s", u.count, unit_element_noun(u, u.count)); // BL-1748: men, tanks, guns
        ImGui::SameLine();
        ImGui::TextDisabled("x %.2f quality x %.2f supply = %lld",
                            roster_type_quality_permille(u.type) / 1000.0f,
                            u.supply_factor_permille / 1000.0f,
                            static_cast<long long>(unit_strength(w, u)));
        if (u.supply_factor_permille < 1000)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                               "  unsupplied");
        }
    }
}

void draw_battle_selection(world& w, ui_state& ui)
{
    // The caller has already resolved and validated the pointer — a stale battle
    // selection falls through to the ordinary kind resolution there rather than
    // being rendered as an empty card here.
    const active_battle& b = *selected_battle(w, ui);

    // BL-1406: the player's side is its nation once folded (units re-owned).
    const entity_id player = is_player_side(w, b.attacker) ? b.attacker
                           : is_player_side(w, b.defender) ? b.defender : viewing_seat(w);
    const bool mine = (b.attacker == player || b.defender == player);
    // The spectator god view lifts the redaction in the UI ONLY (BL-408) — the
    // same pair-test every other read-site uses, never a world-side change.
    const bool show_all = mine || (ui.spectating && ui.god_view);

    const campaign_battle_params params{};
    const battle_phase phase =
        read_battle_phase(b, 0, 0, params); // no swing context on a redraw; state alone

    // --- header -----------------------------------------------------------
    const chrome::title_line tl = chrome::card_title("Battle", palette::selection); // BL-1781
    chrome::same_line(tl);
    ImGui::Text("%s", battle_phase_word(phase));
    ImGui::SameLine();
    // The days fought so far, with no denominator: a battle has no maximum duration
    // (Ben, 2026-10-29) - it runs until a side is broken or withdraws.
    // battle_day(): 1-based, the day the next round is fought on (BL-1453 cold review).
    ImGui::TextDisabled("day %d", battle_day(b, params));
    ImGui::Separator();

    // --- the map ----------------------------------------------------------
    // The province's hexes drawn large, with each participating unit a marker on
    // its OWN tile — positions are real, because ruling 1 kept them: the province
    // frames the fight, it does not pool the forces into it.
    //
    // FRAMED ROUND THE GROUND THE FIGHT IS ON (BL-1145): the battle's own
    // `ground_tile`, the defender tile the resolver read its terrain from,
    // stored at open — so the frame is the battle's, and does not wander as the
    // units it was picked from move or die. Falls back (a record with none) to
    // the province anchor (`province_anchor_tile`, itself falling back to the
    // lowest-id tile when no centre stands there) — never the lowest-id tile
    // first, which in a province of a thousand tiles frames empty country.
    if (const province* pv = w.provinces.find(b.province); pv && !pv->tiles.empty())
    {
        entity_id frame = b.ground_tile;
        if (frame == null_entity || w.tiles.find(frame) == w.tiles.end())
            frame = province_anchor_tile(w, *pv);
        const float avail = ImGui::GetContentRegionAvail().x;
        const float h     = std::min(avail * 0.55f, 220.0f);
        ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        request_neighbourhood_page(w, ui, frame, 2);
        draw_tile_neighbourhood(dl, w, frame, origin, ImVec2(avail, h), 2, &ui.ground);
        ImGui::Dummy(ImVec2(avail, h));
    }

    // --- the two sides ----------------------------------------------------
    draw_battle_side(w, "Attacker", b.attacker, b.attacker_units,
                     b.state.attacker_strength_permille,
                     show_all || b.attacker == player);
    ImGui::Spacing();
    draw_battle_side(w, "Defender", b.defender, b.defender_units,
                     b.state.defender_strength_permille,
                     show_all || b.defender == player);

    // --- leaving -------------------------------------------------------------
    // The priced Withdraw press is RETIRED (Ben, 2026-11-27): a unit leaves a battle by
    // marching away, free (MILITARY.md § Battles, "Breaking off").
    if (mine)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("To break off, march your units away.");
    }
}

// --- The PROVINCE readings the tile element folds in (BL-598) ---------------
//
// Ben, 2026-08-24: "Province selection element must be bundled into the tile
// selection element." Bundled in means the province is a set of SECTIONS of the
// one element, so these readers take the selected TILE and resolve its province
// themselves — there is no province selection left to pass in.
//
// Nothing here assumes a province SIZE: the member list is walked and summed
// over, never indexed against a constant, so a repartition changes only how many
// tiles feed the total. Deposits and population stay where they live (tiles and
// population centres respectively); these read over them, they do not move them.

struct province_deposit_row
{
    resource_type resource;
    float         amount = 0.0f;
};

/// Deposits summed across the selected tile's province, richest first.
///
/// Summing is the right reduction because a deposit is a STOCK: for a player
/// deciding whether this locality is worth a mine, several tiles each holding a
/// little iron IS one province holding that much iron. The per-TILE yield is the
/// Resources section's question, and it is charted rather than summed — the two
/// sections ask different things about the same ground, which is why both earn a
/// place in one accordion.
std::vector<province_deposit_row> province_deposits(const world& w, entity_id tile_id)
{
    std::array<float, resource_count> dep{};
    dep.fill(0.0f);

    const uint32_t  pid = w.provinces.province_of(tile_id);
    const province* pr  = (pid != 0) ? w.provinces.find(pid) : nullptr;
    if (pr != nullptr)
    {
        for (const entity_id tid : pr->tiles)
            if (const auto it = w.tiles.find(tid); it != w.tiles.end())
                if (tile_deposits_readable(w, it->second)) // BL-1610: prospected ground only
                    for (std::size_t r = 0; r < resource_count; ++r)
                        dep[r] += it->second.resource_deposit[r];
    }
    else if (const auto it = w.tiles.find(tile_id); it != w.tiles.end())
    {
        // Ocean and otherwise unpartitioned ground has no province, and the
        // section still has to say something TRUE rather than read as "nothing
        // here": fall back to the tile's own deposits. The draw site says which
        // grain it is showing, so the number is never ambiguous.
        if (tile_deposits_readable(w, it->second)) // BL-1610
            for (std::size_t r = 0; r < resource_count; ++r)
                dep[r] += it->second.resource_deposit[r];
    }

    std::vector<province_deposit_row> rows;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (dep[r] > 0.0f)
            rows.push_back({ static_cast<resource_type>(r), dep[r] });
    std::sort(rows.begin(), rows.end(),
              [](const province_deposit_row& a, const province_deposit_row& b)
              { return a.amount > b.amount; });
    return rows;
}

/// The five rungs of the population-centre scale ladder, POPULATION.md
/// § Scale bonus model. Canonical terms, not synonyms (standing rule: GLOSSARY
/// and the owning doc name the words that reach the screen).
const char* population_scale_name(int scale)
{
    switch (scale)
    {
        case 1:  return "Outpost";
        case 2:  return "Settlement";
        case 3:  return "Town";
        case 4:  return "City";
        default: return (scale >= 5) ? "Metropolis" : "Outpost";
    }
}

struct province_pop_row
{
    const char* name         = "";
    int         scale        = 1;
    int         population   = 0;     ///< Absolute headcount in thousands.
    float       habitability = 0.0f;
    bool        here         = false; ///< Stands on the SELECTED tile.
    bool        razed        = false;
    /// POPULATION_GROWTH_RATE: the reading the growth pass applies (read_centre_growth).
    centre_growth_reading growth;
};

struct province_pop_table
{
    bool known = false;               ///< False when the tile has no province.
    int  total = 0;                   ///< Summed headcount, thousands.
    std::vector<province_pop_row> rows;
};

/// The population centres standing in the selected tile's province.
///
/// This section is province-grain because the DATA MODEL is: population lives on
/// population CENTRES, not on arbitrary tiles (POPULATION.md), so there is no
/// per-tile headcount to show and a per-tile section would have to invent one.
/// The centre that stands on the selected tile — if one does — is flagged, so the
/// list reads as "this ground, in its neighbourhood" rather than as a bare roster.
province_pop_table province_population(const world& w, const recipe_registry& reg,
                                       const economy_report& report, entity_id tile_id)
{
    province_pop_table t;
    const uint32_t  pid = w.provinces.province_of(tile_id);
    const province* pr  = (pid != 0) ? w.provinces.find(pid) : nullptr;
    if (pr == nullptr)
        return t;
    t.known = true;

    for (const auto& [cid, pc] : w.population_centres)
    {
        const auto tit = w.population_centre_tile.find(cid);
        if (tit == w.population_centre_tile.end())
            continue;
        if (w.provinces.province_of(tit->second) != pid)
            continue;

        province_pop_row r;
        if (const auto nit = w.population_centre_name.find(cid);
            nit != w.population_centre_name.end())
            r.name = nit->second.c_str();
        r.scale        = pc.scale;
        r.population   = pc.population;
        r.habitability = pc.habitability;
        r.here         = (tit->second == tile_id);
        r.razed        = pc.razed;
        // The pass's own gatherer (read_centre_growth): the last report's body
        // habitability, or, before any report exists, the figure the next pass
        // will compute -- never a stand-in 1.0.
        r.growth       = read_centre_growth(w, reg, cid, &report);
        t.total       += pc.population;
        t.rows.push_back(r);
    }

    // `population_centres` is unordered, so pin the walk: largest first, which is
    // also the order the labour pool and the agglomeration bonus care about.
    std::sort(t.rows.begin(), t.rows.end(),
              [](const province_pop_row& a, const province_pop_row& b)
              {
                  if (a.population != b.population) return a.population > b.population;
                  return a.scale > b.scale;
              });
    return t;
}

// ── The TILE CARD (BL-1312, tile card split) ──────────────────────────────
//
// SELECTION.md § The tile element's layout, item 3 (Ben, 2026-10-13): one
// titled card, the buildings on this tile and nothing else. TILE GRAIN, because
// a building stands on a tile. One button per stack, three across: the type
// glyph with the stack's count, the building's name, and its net profit per
// quarter coloured by sign — a rival's reads "private". Running state is not on
// the button (it is the expanded card's status line, one press away), and the
// market and price rows that followed the stack rows retired with the 2026-10-13
// ruling: what a good fetches is the Market ledger's question.
//
// Pressing a button selects a building of the stack, and the band then draws
// this same tile with that stack EXPANDED in place (§ Multi-building tiles).
namespace {


/// One stack standing on the tile, in stack order (oldest member first).
///
/// KEYED BY (type, what it makes, owner) — not by `placement_rules::
/// stack_members` alone, which groups every non-extraction type by type only:
/// a Steel foundry and a Refinery on one tile would read as one row naming
/// one recipe's good, and a rival's building would fold into the player's row
/// (BL-1239 fix round). What-it-makes is the extraction target or the active
/// recipe — but only where the viewer may know it. A rival's recipe is private
/// (DISCOVERY.md § The operational fog), so a closed row keys on type and owner
/// alone: splitting it by recipe would itself tell the player how many recipes
/// the rival runs here.
struct production_stack
{
    building_type          type  = building_type::none;
    int                    makes = -1;          ///< Target index / recipe id; -1 = not keyed (closed or makes nothing).
    entity_id              owner = null_entity; ///< owner_corp_of the members.
    bool                   open  = false;       ///< Viewer's own, or spectator god view.
    std::vector<entity_id> members;             ///< Ascending id.
};

/// The good a building makes: an extraction site's target, a processing
/// facility's active recipe's primary output. False for a type that makes none.
bool good_made_by(const recipe_registry& reg, const building_component& b, resource_type& out)
{
    if (b.type == building_type::extraction_site)
    {
        out = b.target_resource;
        return true;
    }
    if (b.type == building_type::processing_facility)
        if (const recipe* rc = reg.get_recipe(b.recipe); rc != nullptr)
        {
            out = primary_output_resource(*rc);
            return true;
        }
    return false;
}

/// The stacks on @p tile, keyed as `production_stack` says, in the order of
/// each stack's oldest member — deterministic, never the unordered
/// `world::buildings` iteration order. UI grouping only: the world's own stack
/// rule (`placement_rules::stack_members`, capacity and placement) is untouched.
std::vector<production_stack> tile_stacks(const world& w, entity_id tile, bool god)
{
    std::vector<entity_id> here;
    for (const auto& [id, b] : w.buildings)
        if (b.tile == tile)
            here.push_back(id);
    std::sort(here.begin(), here.end());

    std::vector<production_stack> stacks;
    for (const entity_id id : here) // ascending, so each stack's first member is its oldest
    {
        const building_component& b = w.buildings.at(id);
        production_stack key;
        key.type  = b.type;
        key.owner = building_owner_of(w, id).id; // BL-1406: a nation, once folded
        key.open  = god || is_viewer_owned(w, id);
        if (key.open)
        {
            if (b.type == building_type::extraction_site)
                key.makes = static_cast<int>(b.target_resource);
            else if (b.type == building_type::processing_facility)
                key.makes = (b.recipe == no_recipe) ? -1 : static_cast<int>(b.recipe);
        }
        std::size_t at = stacks.size();
        for (std::size_t k = 0; k < stacks.size(); ++k)
        {
            const production_stack& s = stacks[k];
            if (s.type == key.type && s.makes == key.makes && s.owner == key.owner &&
                s.open == key.open)
            {
                at = k;
                break;
            }
        }
        if (at == stacks.size())
            stacks.push_back(std::move(key));
        stacks[at].members.push_back(id);
    }
    return stacks;
}

/// A stack's third line on its button: net profit per quarter, "private" for a
/// closed (rival) stack, or the construction ETA while no member has finished.
/// A Tick is a quarter (BL-095), so `estimate_building_profit`'s per-tick net IS
/// the per-quarter figure the Profitability charts plot.
struct stack_reading
{
    std::string text;
    /// BL-1365: the SAME figure as `text` where it is a net, abbreviated to the
    /// grid's 38 px column ("+1.2k"); "" while the stack is still building or its
    /// net cannot be priced. The column is the number, the card is the sentence.
    std::string net_short;
    ImU32       colour = palette::text_secondary;
    /// BL-1343: how far through its build the stack's first unfinished member is,
    /// in [0,1] — drawn as a thin bar along the button's bottom edge. Valid only
    /// with `building`.
    float       progress = 0.0f;
    bool        building = false;
    /// BL-1368: the full status line (`construction_status`, and so
    /// `construction_stall_reason`'s one authored clause) while `building`. The
    /// state mark's own explainer draws this, so the mark and the site card's
    /// status line cannot drift. `text` above is the SHORT reading the column had.
    std::string status;
};

stack_reading read_stack(const world& w, const recipe_registry& reg,
                         const economy_report& report, const production_stack& st)
{
    stack_reading out;
    int        complete = 0;
    entity_id  building = null_entity; // the first member still under construction
    for (const entity_id m : st.members)
    {
        const building_component& b = w.buildings.at(m);
        if (b.ticks_remaining <= 0) ++complete;
        else if (building == null_entity) building = m;
    }

    // Under construction: the ETA, in place of profit. Construction stands on
    // the map, so this is public for a rival's stack too.
    if (complete == 0 && building != null_entity)
    {
        const building_component& b  = w.buildings.at(building);
        const construction_read   rd = read_construction(w, reg, b.type, b.target_resource,
                                                         b.recipe, b.tile, b.state_idle,
                                                         construction_days_left(b));
        out.colour   = ImGui::ColorConvertFloat4ToU32(construction_status_colour(rd));
        out.progress = construction_progress_fraction(w, reg, b);
        out.building = true;
        // BL-1342: a stall NAMES the good holding it, in the few words the stack
        // button's third line can carry ("Paused - no Steel"). "Paused" alone was
        // the reading Ben met on a build that had not moved in quarters.
        out.status = construction_status(rd, construction_days_left(b));
        const std::string blocker = construction_blocker_phrase(rd);
        if (rd.paused)
            out.text = blocker.empty() ? "Paused" : "Paused - " + blocker;
        else
        {
            // Days (Ben, 2026-10-24; PRODUCTION.md § Construction is measured in days).
            const int eta = construction_eta_days(rd, construction_days_left(b));
            out.text = "ETA " + days_label(eta);
            if (!blocker.empty())
                out.text += " - " + blocker;
        }
        return out;
    }

    if (!st.open)
    {
        out.text   = "private";
        out.colour = palette::neutral;
        return out;
    }

    float net  = 0.0f;
    bool  data = false;
    for (const entity_id m : st.members)
    {
        if (w.buildings.at(m).ticks_remaining > 0)
            continue;
        const building_profit p = estimate_building_reading(w, reg, report, m);
        if (!p.has_data)
            continue;
        data = true;
        net += p.net();
    }
    if (!data)
    {
        out.text      = "\xe2\x80\x94 / mo";
        out.net_short = "\xe2\x80\x94";
        return out;
    }
    out.text      = fmt::rate(net, "mo");
    out.net_short = fmt::signed_delta(static_cast<double>(net));
    out.colour    = ui::value_colour(static_cast<double>(net));
    return out;
}

/// The tile card's building list: ONE LINE A STACK, in the construction grid
/// (BL-1365; construction.md § "One line a row, and the words live in the hover",
/// § "The line is a grid, not a sentence"). It was three buttons across, each
/// three hand-drawn lines deep, in a ~260 px column — so the reading that said
/// "Paused - Steel priced out" had ~80 px to say it in and the card ran out of
/// height after six stacks.
///
/// The columns are the QUEUE's, deliberately: a stack of this tile and a row of
/// the in-flight queue are the same subject seen from two surfaces, so they read
/// in the same places. The press is unchanged — it selects the stack's oldest
/// member and the card redraws with that stack expanded.
void draw_tile_building_grid(const world& w, const recipe_registry& reg,
                             const economy_report& report, ui_state& ui,
                             const std::vector<production_stack>& stacks)
{
    if (stacks.empty())
    {
        // Stated positively: an empty grid and "Nothing built here" cost the
        // same pixels and only one of them reads as an answer.
        ImGui::TextDisabled("Nothing built here");
        return;
    }

    const ImGuiStyle& style  = ImGui::GetStyle();
    const float       line_h = ImGui::GetTextLineHeight();
    // ONE LINE A ROW here (Ben, 2026-12-03: the tile column has room for a building's
    // name on one line, so a page shows more buildings). The other construction grids
    // keep construction_row_height's two lines; a name too long for this one elides,
    // its full text on the row's card.
    const float       row_h  = line_h + 2.0f * style.CellPadding.y;
    ui.tile_card.row_h       = row_h;
    ui.tile_card.line_h      = line_h;

    // THE TABLE SCROLLS, NOT THE CARD (Ben, 2026-12-03): the title, the logistics
    // icons and the column headers stay put while the rows move under them.
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg
                                    | ImGuiTableFlags_NoPadInnerX
                                    | ImGuiTableFlags_SizingFixedFit
                                    | ImGuiTableFlags_ScrollY;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {construction_grid::pad, style.CellPadding.y});
    // SIX columns (BL-1368 correction): the seventh was declared and never
    // filled, so the state mark sat in the net column and a 12 px column trailed
    // empty off the end of every row — a grid whose last column was a gap.
    if (!ImGui::BeginTable("##tile_stacks", 6, flags, {0.0f, ImGui::GetContentRegionAvail().y}))
    {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    // The TABLE's draw list: it scrolls in a window of its own, so a glyph drawn on
    // the card's list would escape the clip and paint over the headers.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // A HEADED GRID (Ben, 2026-11-24: "rework the existing buildings list to be more of a
    // grid, with number owned in its own column, dropping the 'x'"): the count is its own
    // column, Here, a plain number on every row.
    const float here_w = ImGui::CalcTextSize("Here").x + ui::px(8.0f);
    // A small gap between glyph and name (Ben, 2026-12-03): the glyph draws at the column's
    // left, so the extra width falls between it and the text.
    ImGui::TableSetupColumn("##glyph",  ImGuiTableColumnFlags_WidthFixed, construction_grid::glyph + ui::px(4.0f));
    ImGui::TableSetupColumn("Building", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Here",     ImGuiTableColumnFlags_WidthFixed, here_w);
    ImGui::TableSetupColumn("##makes",  ImGuiTableColumnFlags_WidthFixed, construction_grid::makes);
    ImGui::TableSetupColumn("Net",      ImGuiTableColumnFlags_WidthFixed, construction_grid::bar);
    ImGui::TableSetupColumn("##state",  ImGuiTableColumnFlags_WidthFixed, construction_grid::state);
    chrome::headers_row();

    for (std::size_t si = 0; si < stacks.size(); ++si)
    {
        const production_stack&   st    = stacks[si];
        const entity_id           first = st.members.front();
        const building_component& b0    = w.buildings.at(first);
        const bool                mine  = is_viewer_owned(w, first);
        const int                 count = static_cast<int>(st.members.size());

        // What the stack makes — only for an OPEN stack. A rival's recipe is
        // private (DISCOVERY.md § The operational fog): its good is neither
        // named nor drawn into the glyph.
        resource_type good  = resource_type::iron_ore;
        const bool    makes = st.open && good_made_by(reg, b0, good);

        // Open: the group name ("Steel foundry"), which names the recipe.
        // Closed: the public building TYPE only.
        const std::string name = st.open ? building_group_name(w, reg, b0)
                                         : std::string(building_type_name(b0.type));
        const stack_reading rd = read_stack(w, reg, report, st);

        ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);
        ImGui::PushID(static_cast<int>(si));

        // ── Column 0: the type glyph. A closed stack passes a good neither glyph
        // family keys on (coal), so the glyph says the TYPE and nothing about what
        // it makes.
        // BL-1368: an explainer per column, hit-tested after the row.
        std::vector<grid_explainer> cells;

        ImGui::TableSetColumnIndex(0);
        const ImVec2        gp    = ImGui::GetCursorScreenPos();
        const float         gr    = construction_grid::glyph * 0.5f;
        const resource_type ident = makes ? good : (st.open ? b0.target_resource : resource_type::coal);
        icons::building(dl, {gp.x + gr, gp.y + line_h * 0.5f}, gr, b0.type, ident,
                        mine ? IM_COL32(190, 200, 210, 255) : IM_COL32(150, 154, 166, 255));
        ImGui::Dummy({construction_grid::glyph, line_h});

        // ── Column 1: the name, over a row-wide press that expands the stack ──
        ImGui::TableSetColumnIndex(1);
        const float name_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        const bool pressed = ImGui::Selectable("##stack", ui.selected_entity == first,
                                               ImGuiSelectableFlags_SpanAllColumns);
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, palette::selection);
        // One line here (Ben, 2026-12-03); a name that does not fit elides.
        bool      name_elided = false;
        const int name_lines  = fit_wrapped_text(text_box::table_cell, "selection.tile.stack_name",
                                                 name.c_str(), name_w, 1,
                                                 /*disabled=*/false, &name_elided);
        ImGui::PopStyleColor();
        {
            // Whose it is, and that the row is a press. A rival's name is the
            // public TYPE, which is the fog saying what it withholds.
            std::string t;
            if (!mine)
            {
                const char* on = owner_display_name(w, st.owner); // BL-1406
                t = std::string("Owned by ")
                  + (on != nullptr ? std::string(on) : std::string("another nation"))
                  + ". ";
            }
            cells.push_back(construction_cell(
                "name", gp, construction_grid::glyph + ui::px(4.0f) + construction_grid::pad * 2.0f + name_w,
                t + "Press the row to expand it."));
        }

        // ── Column 2: Here - how many of the stack stand on this tile, on every row ──
        ImGui::TableSetColumnIndex(2);
        const ImVec2 count_p = ImGui::GetCursorScreenPos();
        ImGui::TextDisabled("%d", count);
        {
            char buf[180];
            if (count > 1)
                std::snprintf(buf, sizeof buf,
                              "%d of these stand on this tile, each with its own output.", count);
            else
                std::snprintf(buf, sizeof buf, "One of these stands on this tile.");
            cells.push_back(construction_cell("count", count_p, here_w, buf));
        }

        // ── Column 3: a resource pip for what it makes ──
        ImGui::TableSetColumnIndex(3);
        {
            const ImVec2 pp = ImGui::GetCursorScreenPos();
            if (makes)
                icons::resource(dl, {pp.x + construction_grid::makes * 0.5f, pp.y + line_h * 0.5f},
                                construction_grid::makes * 0.42f, good);
            ImGui::Dummy({construction_grid::makes, line_h});
            cells.push_back(construction_cell(
                "makes", pp, construction_grid::makes,
                makes ? std::string("Makes ") + resource_name(good) + "."
                      : (st.open ? std::string("This one makes no good of its own.")
                                 : std::string("A rival's method is private, so the pip is "
                                               "empty."))));
        }

        // ── Column 4: WHAT IT EARNS ──
        // Abbreviated to the column ("+1.2k"); the card names the period. A rival's
        // is an em dash, which is the `private` reading said in one glyph-width. A
        // stack still building leaves the column empty: it earns nothing yet, and
        // the state mark beside it is what says so.
        ImGui::TableSetColumnIndex(4);
        const ImVec2 net_p = ImGui::GetCursorScreenPos();
        if (!rd.building)
        {
            if (!st.open)
                ImGui::TextDisabled("\xe2\x80\x94");
            else
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(rd.colour), "%s",
                                   rd.net_short.c_str());
        }
        cells.push_back(construction_cell(
            "net", net_p, construction_grid::bar,
            rd.building ? std::string("It earns nothing yet: it is still being built.")
            : !st.open  ? std::string("A rival's books are private, so the column is a dash.")
                        : "Earns " + rd.text + " at today's local prices.",
            rd.building ? 0u : rd.colour));

        // ── Column 5: the state mark ──
        ImGui::TableSetColumnIndex(5);
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            icons::value_mark(dl, {sp.x + construction_grid::state * 0.5f, sp.y + line_h * 0.5f},
                              3.0f, rd.building ? rd.colour : IM_COL32(110, 116, 128, 255));
            ImGui::Dummy({construction_grid::state, line_h});
            // While it builds, the mark NAMES THE GOOD that holds it, in
            // `construction_stall_reason`'s one authored clause, with how far it
            // has got. Standing, it says only that it is standing.
            char buf[260];
            if (rd.building)
                std::snprintf(buf, sizeof buf, "%s - %.0f%% built.", rd.status.c_str(),
                              static_cast<double>(rd.progress * 100.0f));
            else
                std::snprintf(buf, sizeof buf, "Standing and working.");
            cells.push_back(construction_cell("state", sp, construction_grid::state, buf,
                                              rd.building ? rd.colour : 0u));
        }
        ImGui::PopID();

        // ── ONE CARD, FOR THE COLUMN UNDER THE POINTER (BL-1368) ──
        // The reading in full lives on the column it belongs to: the owner and the
        // press on the name, the good on the pip, the net on the net column, the
        // stall's named good and the progress on the state mark.
        {
            const std::string title = name + (count > 1 ? " (" + std::to_string(count) + " here)"
                                                        : std::string());
            // These rows are ONE line (Ben, 2026-12-03), where construction_cell sizes a cell
            // for the grid's two: left at two, a cell reached into the row below, and one
            // pointer drew two rows' cards into the one card window, twice its height.
            for (grid_explainer& c : cells)
                c.mx.y = std::min(c.mx.y, c.mn.y + row_h);
            construction_column_card(title.c_str(), cells);
        }

        // Selects a building OF the stack (its oldest member); the band draws
        // this tile next frame with that stack expanded in place.
        if (pressed)
            ui.selected_entity = first;

        ui_state::tile_card_button readout;
        for (const grid_explainer& e : cells)
            readout.cols.push_back({e.key, e.text, (e.mn.x + e.mx.x) * 0.5f,
                                    (e.mn.y + e.mx.y) * 0.5f});
        readout.label  = name + (count > 1 ? " (" + std::to_string(count) + " here)" : std::string());
        readout.detail = rd.text;
        readout.good   = makes ? resource_name(good) : "";
        readout.open   = st.open;
        readout.count  = count;
        readout.first  = first;
        readout.x      = gp.x + ui::px(24.0f);
        readout.y      = gp.y + line_h * 0.5f;
        readout.name_lines  = name_lines;   // BL-1371
        readout.name_elided = name_elided;
        ui.tile_card.buttons.push_back(std::move(readout));
    }

    ImGui::EndTable();
    ImGui::PopStyleVar();
}

/// What a building DOES, in one line (BL-1321; SELECTION.md § The building
/// element's layout: "Every card shows its method and status line, always").
/// A recipe building names its method; a building with no recipe names what it
/// does instead, from the real fields that decide it — a trade building its
/// trade points this quarter and the market it makes them for, a hub the haul
/// discount it gives. Reads only; never an invented figure.
std::string building_method_line(const world& w, const recipe_registry& reg,
                                 const economy_report& report, entity_id bid,
                                 const building_component& b, std::string* market_out = nullptr)
{
    char buf[160];
    switch (b.type)
    {
        case building_type::extraction_site:
            // The method is its owner's to know, as a processing building's is.
            if (const recipe* m = reg.extraction_method(b.recipe); m != nullptr && is_viewer_owned(w, bid))
                return m->display_name + ": extracting " + resource_name(b.target_resource);
            return std::string("Extracting ") + resource_name(b.target_resource);
        case building_type::processing_facility:
            if (const recipe* rc = reg.get_recipe(b.recipe); rc != nullptr)
                return rc->display_name;
            return "No method set";
        case building_type::port:
        case building_type::planetary_marketplace:
        {
            const entity_id   mid    = market_for_tile(w, b.tile);
            const std::string market = mid != null_entity ? market_city_name(w, mid)
                                                          : std::string("no market");
            if (b.decommissioned)
                return "Mothballed: makes no trade points";
            if (report.upkeep_unmet.count(bid) != 0)
                return "No trade points this month: upkeep unmet";
            // The figure `market_trade_points` sums for this building: its
            // (owner, body) labour scalar this tick, 1 where the tick has none.
            float contention = 1.0f;
            const entity_id corp = building_owner_of(w, bid).id; // BL-1406: a nation owns it once folded
            if (const auto tit = w.tiles.find(b.tile); tit != w.tiles.end())
                if (const auto cit = report.workforce_contention.find({corp, tit->second.body});
                    cit != report.workforce_contention.end())
                    contention = cit->second;
            // The market rides the hover (the card's column fits ~30 characters);
            // the figure is the line.
            const float pts = building_trade_points(reg, b, contention, /*upkeep_met=*/true);
            if (b.type == building_type::port && w.closed_ports.count(b.tile) != 0)
                std::snprintf(buf, sizeof buf, "Blockaded: makes no trade points");
            else if (pts > 0.0f)
                std::snprintf(buf, sizeof buf, "Makes %.1f trade points / mo", static_cast<double>(pts));
            else
                std::snprintf(buf, sizeof buf, "Makes trade points for %s", market.c_str());
            if (market_out != nullptr)
                *market_out = market;
            return buf;
        }
        case building_type::inland_logistics_hub:
            std::snprintf(buf, sizeof buf, "Cuts haul cost %.0f%% on routes through it",
                          static_cast<double>(reg.logistics_nodes().hub_discount * 100.0f));
            return buf;
        case building_type::launchpad:
            return "Launches rockets and spacecraft";
        case building_type::military_base:
            return "Musters units";
        case building_type::airbase:
            return "Bases air wings";
        case building_type::bunker: // BL-1426
            return "Its owner's defenders here gain defence and hardness";
        case building_type::orbital_defence_battery: // BL-1599
            return "Fires each day at hostile ships in this body's low orbit";
        case building_type::missile_silo: // BL-1643
            return "Fires long-range and nuclear missiles 90 tiles";
        case building_type::centre_works: // BL-1776
            return "Raises this tile's settlement one tier when it completes";
        case building_type::research_institute:
            return "Makes research points for its nation";
        case building_type::schooling:
            return "Adds to its nation's qualification score";
        case building_type::university:
            return "Makes research points and adds to its nation's qualification score";
        default:
            return building_type_name(b.type);
    }
}

/// The tile column with one stack EXPANDED (SELECTION.md § The building
/// element's layout, item 1; round 2, Ben 2026-10-13). Top to bottom, laid out to
/// the card's height with no scrollbar:
///   - the header row: an unlabelled back control, the building name, the
///     stack's count (×N);
///   - the production method (the active recipe; an extraction site names its
///     good), then the status line;
///   - the profit row (draw_building_profit): a short net chart beside net and
///     expenses per quarter;
///   - the workforce row: a read-only bar and percentage (draw_workforce_bar,
///     BL-1322 — the game sets it).
///   - the recipe rows (draw_building_recipe_rows): the player's own only;
/// The profit and workforce rows need the player's own COMPLETED building (the
/// profit row also needs a reading — a fresh campaign has the settle's, BL-1321).
/// A rival's card is the header, owner and an explicit `private` row; under
/// spectator god view it opens the method, real rows and profit row (BL-408).
/// The card holds no lever (BL-1322).
/// The recipe the building runs, as rows (Ben, 2026-11-05; SELECTION.md § A selected
/// building): pip | good | per quarter | shelf | short mark. Every per-good figure is
/// an estimate but the report's one binding input, and the heading and each hover say
/// which is which. With no quarter read yet (a loaded game, until its first tick) the
/// heading says so and an output reads a dash: it is not a zero.
void draw_building_recipe_rows(const world& w, const recipe_registry& reg, const economy_report& report,
                               ui_state& ui, entity_id bid, const building_component& b)
{
    const building_recipe_read rd = read_building_recipe(w, reg, &report, bid, b);
    ui.tile_card.recipe_drawn    = !rd.rows.empty();
    ui.tile_card.recipe_reported = rd.reported;
    if (rd.rows.empty())
        return;

    const char* const k_dash = "\xe2\x80\x94";
    const auto figure_text = [&](const building_recipe_row& row) -> std::string {
        if (!row.has_figure)
            return k_dash;
        char buf[32];
        // Under 1 a month it keeps two decimals, as the Money column does: 0.04 engines is a draw.
        std::snprintf(buf, sizeof buf, row.per_qtr > 0.0f && row.per_qtr < 1.0f ? "%s%.2f" : "%s%.1f",
                      row.input ? "-" : "+", static_cast<double>(row.per_qtr));
        return buf;
    };
    const auto shelf_text = [&](const building_recipe_row& row) -> std::string {
        return (!row.input || row.grid_good) ? std::string()
                                             : fmt::abbreviate(static_cast<double>(row.shelf));
    };

    // The columns: each the wider of its heading and its widest figure.
    const char* const k_fig_head   = "Est./mo";
    const char* const k_shelf_head = "Shelf";
    float fig_w = ImGui::CalcTextSize(k_fig_head).x, shelf_w = ImGui::CalcTextSize(k_shelf_head).x;
    for (const building_recipe_row& row : rd.rows)
    {
        fig_w   = std::max(fig_w, ImGui::CalcTextSize(figure_text(row).c_str()).x);
        shelf_w = std::max(shelf_w, ImGui::CalcTextSize(shelf_text(row).c_str()).x);
    }
    const float line_h = ImGui::GetTextLineHeight();
    // THESE ROWS ARE ONE LINE TALL. construction_cell makes a two-line rect for the build
    // grid's rows; left so here, a row's rect covers the row below and one point opens two
    // cards. A card is reported to the readout so a check can say which row answered.
    const auto one_line = [line_h](std::vector<grid_explainer>& cs) {
        for (grid_explainer& e : cs)
            e.mx.y = e.mn.y + line_h;
    };
    const auto note_card = [&ui](int hit, const char* who, const std::vector<grid_explainer>& cs) {
        if (hit < 0)
            return;
        ++ui.tile_card.recipe_hover_cards;
        ui.tile_card.recipe_hover_who  = who;
        ui.tile_card.recipe_hover_text = cs[static_cast<std::size_t>(hit)].text;
    };
    const std::string heading = rd.reported ? "Recipe" : "Recipe, no month yet";
    ui.tile_card.recipe_heading = heading;
    // The empty report is the one thing here that must read whole, and the good column
    // cannot hold it, so it takes the card's width on a line of its own.
    std::vector<grid_explainer> head_cells;
    const char* const k_no_quarter_hover = "No month has been read for this building yet, as after a load. "
                                           "Reported figures wait for the next tick; a dash is not a zero.";
    if (!rd.reported)
    {
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const float  hw = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        fit_text(text_box::table_cell, "selection.building.recipe.head", heading.c_str(), hw);
        ImGui::PopStyleColor();
        head_cells.push_back(construction_cell("heading", hp, hw, std::string(k_no_quarter_hover)));
        head_cells.back().mn.y = hp.y; // read outside the table's cell padding
    }
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_NoPadInnerX | ImGuiTableFlags_SizingFixedFit;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {construction_grid::pad, 0.0f});
    if (!ImGui::BeginTable("##recipe_rows", 5, flags))
    {
        ImGui::PopStyleVar();
        return;
    }
    const float k_recipe_gap = ui::px(3.0f); // the table pads no inner edge, so a column holds its own gap
    ImGui::TableSetupColumn("##pip",   ImGuiTableColumnFlags_WidthFixed, construction_grid::makes + k_recipe_gap);
    ImGui::TableSetupColumn("##good",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("##fig",   ImGuiTableColumnFlags_WidthFixed, std::ceil(fig_w) + k_recipe_gap);
    ImGui::TableSetupColumn("##shelf", ImGuiTableColumnFlags_WidthFixed, std::ceil(shelf_w) + 1.0f);
    ImGui::TableSetupColumn("##mark",  ImGuiTableColumnFlags_WidthFixed, construction_grid::state);

    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(1);
    if (rd.reported)
    {
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const float  hw = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        ImGui::TextDisabled("%s", heading.c_str());
        head_cells.push_back(construction_cell(
            "heading", hp, hw,
            std::string("What this building's recipe takes and makes, per month. The last "
                        "month's report is read.")));
    }
    ImGui::TableSetColumnIndex(2);
    {
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        ImGui::TextDisabled("%s", k_fig_head);
        head_cells.push_back(construction_cell(
            "figure_head", hp, fig_w,
            std::string("An estimate per month. The sim reports one input, the one that held the run; "
                        "the rest are worked out from the recipe.")));
    }
    ImGui::TableSetColumnIndex(3);
    {
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        ImGui::TextDisabled("%s", k_shelf_head);
        head_cells.push_back(construction_cell("shelf_head", hp, shelf_w,
                                               std::string("What this building's market holds on its shelf now.")));
    }
    one_line(head_cells);
    note_card(construction_column_card("Recipe", head_cells), "heading", head_cells);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const building_recipe_row& row : rd.rows)
    {
        const std::string good = resource_name(row.good);
        std::vector<grid_explainer> cells;
        ImGui::TableNextRow();
        ImGui::PushID(static_cast<int>(row.good) * 2 + (row.input ? 1 : 0));

        ImGui::TableSetColumnIndex(0);
        const ImVec2 pp = ImGui::GetCursorScreenPos();
        icons::resource(dl, {pp.x + construction_grid::makes * 0.5f, pp.y + line_h * 0.5f},
                        construction_grid::makes * 0.42f, row.good);
        ImGui::Dummy({construction_grid::makes, line_h});

        ImGui::TableSetColumnIndex(1);
        const float name_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        fit_text(text_box::table_cell, "selection.building.recipe.good", good.c_str(), name_w);
        cells.push_back(construction_cell(
            "good", pp, construction_grid::makes + construction_grid::pad * 2.0f + name_w,
            good + (row.input ? ": an input of this recipe." : ": what it makes.")));

        ImGui::TableSetColumnIndex(2);
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const std::string fig = figure_text(row);
            ImGui::TextUnformatted(fig.c_str());
            char buf[240];
            if (row.input && !row.has_figure)
                std::snprintf(buf, sizeof buf, "%s", rd.no_draw != nullptr ? rd.no_draw : "It draws nothing.");
            else if (row.input)
                std::snprintf(buf, sizeof buf,
                              "About %.1f a month, worked out from the recipe at this building's "
                              "staffing. An estimate, not a report.", static_cast<double>(row.per_qtr));
            else if (row.has_figure && row.estimated)
                std::snprintf(buf, sizeof buf,
                              "About %.1f a month: an estimate. The reported total is %.1f, and this "
                              "share of it is worked out by how rich each deposit on the tile is.",
                              static_cast<double>(row.per_qtr), static_cast<double>(row.total));
            else if (row.has_figure)
                std::snprintf(buf, sizeof buf, "About %.1f a month, from the last month's reported output.",
                              static_cast<double>(row.per_qtr));
            else
                std::snprintf(buf, sizeof buf,
                              "No month has been read for this building yet, so there is no figure. "
                              "It is not a zero.");
            cells.push_back(construction_cell("figure", p, fig_w, buf));
        }

        ImGui::TableSetColumnIndex(3);
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const std::string sh = shelf_text(row);
            ImGui::TextDisabled("%s", sh.c_str());
            if (row.input)
            {
                char buf[200];
                if (row.grid_good)
                    std::snprintf(buf, sizeof buf,
                                  "%s comes off the grid, so one market's shelf is not the reading.", good.c_str());
                else
                    std::snprintf(buf, sizeof buf, "%.1f %s on this market's shelf now.",
                                  static_cast<double>(row.shelf), good.c_str());
                cells.push_back(construction_cell("shelf", p, shelf_w, buf));
            }
        }

        ImGui::TableSetColumnIndex(4);
        std::string mark;
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (row.input)
            {
                const ImU32 red   = IM_COL32(230, 140, 140, 255);
                const ImU32 amber = ImGui::ColorConvertFloat4ToU32(construction_rate_colour(0.5f));
                const char* cause = row.cause == input_short_cause::none_on_shelf ? " None on the shelf."
                                  : row.cause == input_short_cause::over_ceiling  ? " Over the fair-price ceiling."
                                                                                  : "";
                char buf[260];
                ImU32 ink = 0u;
                if (row.binding)
                {
                    mark = "binding";
                    ink  = red;
                    std::snprintf(buf, sizeof buf,
                                  "Short: the last month's report names %s as the input that held the "
                                  "run, at %d%%.%s",
                                  good.c_str(), static_cast<int>(std::lround(rd.run * 100.0f)), cause);
                }
                else if (row.short_mirror)
                {
                    mark = "short";
                    ink  = amber;
                    std::snprintf(buf, sizeof buf,
                                  "Short, by estimate: the shelf would not meet about %.1f a month. Only the "
                                  "one binding input is reported.%s",
                                  static_cast<double>(row.per_qtr), cause);
                }
                else if (rd.no_draw != nullptr)
                    std::snprintf(buf, sizeof buf, "%s", rd.no_draw);
                else
                    std::snprintf(buf, sizeof buf, "Not short, by the shelf and the recipe's estimate.");
                if (ink != 0u)
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ink), "!");
                cells.push_back(construction_cell("mark", p, construction_grid::state, buf, ink));
            }
        }
        one_line(cells);
        note_card(construction_column_card(good.c_str(), cells), good.c_str(), cells);
        ImGui::PopID();

        ui_state::tile_card_recipe_row pub;
        pub.good   = good;
        pub.id     = resource_names::name_of(row.good);
        pub.input  = row.input;
        pub.figure = figure_text(row);
        pub.shelf  = shelf_text(row);
        pub.mark   = mark;
        for (const grid_explainer& e : cells)
            pub.cols.push_back({e.key, e.text, (e.mn.x + e.mx.x) * 0.5f, (e.mn.y + e.mx.y) * 0.5f});
        ui.tile_card.recipe_rows.push_back(std::move(pub));
    }
    ImGui::EndTable();
    ImGui::PopStyleVar();
}

/// THE METHOD CONTROL (Ben, 2026-11-11; PRODUCTION.md § One building per product;
/// SELECTION.md § A selected building): the one control the card carries - since Ben,
/// 2026-12-08, a DROPDOWN above the status line. Its face is the method the stack runs; its
/// list is `draw_method_combo`'s, the same control the Construction ledger draws beside each
/// building (Ben, 2026-12-16), so the two surfaces cannot disagree. A refusal is said beneath.
void draw_card_method_steps(world& w, const recipe_registry& reg, ui_state& ui, entity_id bid,
                            const std::string& method)
{
    ui.tile_card.method_steps.clear();
    if (w.buildings.count(bid) == 0)
        return;
    draw_method_combo(w, reg, {bid}, "##card_method", method.c_str(), -FLT_MIN, &ui.tile_card.method_steps);
    if (!ui.tile_card.method_steps.empty())
        if (const char* why = method_grid_status(bid); why[0] != '\0')
            ImGui::TextDisabled("%s", why);
}

void draw_expanded_building_card(world& w, const recipe_registry& reg,
                                 const economy_report& report, ui_state& ui, entity_id tile_id,
                                 entity_id bid, const std::vector<production_stack>& stacks)
{
    const building_component& b = w.buildings.at(bid); // the card writes nothing (BL-1322)
    const bool          god  = ui.spectating && ui.god_view;
    const bool          mine = is_viewer_owned(w, bid);
    const bool          open = mine || god;

    int count = 1;
    for (const production_stack& st : stacks)
        for (const entity_id m : st.members)
            if (m == bid)
                count = static_cast<int>(st.members.size());
    ui.tile_card.count = count;

    // ── Header row: back, name, ×N ──
    if (ImGui::SmallButton("\xe2\x80\xb9##tile_back"))
        ui.selected_entity = tile_id; // the tile again: the grid returns
    {
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        ui.tile_card.back_x = (mn.x + mx.x) * 0.5f;
        ui.tile_card.back_y = (mn.y + mx.y) * 0.5f;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Back to the buildings on this tile");
    ImGui::SameLine();
    {
        const std::string name = open ? building_group_name(w, reg, b) : std::string(building_type_name(b.type));
        char cnt[16] = "";
        if (count > 1)
            std::snprintf(cnt, sizeof cnt, " \xc3\x97%d", count);
        const float cnt_w = cnt[0] ? ImGui::CalcTextSize(cnt).x : 0.0f;
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::selection));
        fit_text(text_box::table_cell, "selection.building.title", name.c_str(),
                 std::max(ui::px(24.0f), ImGui::GetContentRegionAvail().x - cnt_w
                                         - pin_header_reserve())); // BL-1695: clear of the pin
        ImGui::PopStyleColor();
        if (cnt[0])
        {
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::TextDisabled("%s", cnt);
        }
        ui.tile_card.title = name + cnt;
    }
    ImGui::Separator();

    // ── The production method, then the status line ──
    // Open only: a rival's recipe is private (DISCOVERY.md § The operational fog).
    // BL-1321: drawn always — before the first quarter and for a building with
    // no recipe, which names what it does instead (building_method_line).
    const bool under_construction = (b.ticks_remaining > 0);

    // A SITE under construction is ONE ROW OF THE CONSTRUCTION GRID (BL-1365),
    // in the queue's own columns — glyph | what it makes | how far built |
    // days left | cost left | state mark — because a site on this card and a
    // row in the queue are the same subject seen from two places, and the words
    // they both used to spend four lines on belong to one hover card. The method
    // phrase and the status sentence (BL-1342's named stall, verbatim) are in the
    // card; both are still PUBLISHED, so nothing is lost to nowhere.
    //
    // Drawn before the rival short-circuit: construction stands on the map and is
    // public (the stack reading already says so), while the cost-left column is
    // financial and so is filled only for an `open` building.
    if (under_construction)
    {
        const construction_read rd = read_construction(w, reg, b.type, b.target_resource,
                                                       b.recipe, b.tile, b.state_idle,
                                                       construction_days_left(b));
        const std::string status = construction_status(rd, construction_days_left(b));
        const float       frac   = construction_progress_fraction(w, reg, b);
        const float       capex  = construction_capex(w, reg, b.tile, b.type, b.target_resource,
                                                      b.recipe);
        const float       left   = std::max(0.0f, capex - b.construction_paid);
        std::string       method;
        if (open)
        {
            std::string market;
            method = building_method_line(w, reg, report, bid, b, &market);
            ui.tile_card.method = method;
        }
        ui.tile_card.expanded_player = mine;
        ui.tile_card.status          = status;

        resource_type good   = resource_type::iron_ore;
        const bool    makes  = open && good_made_by(reg, b, good);
        const float   line_h = ImGui::GetTextLineHeight();
        const float   row_h  = construction_row_height();
        ImDrawList*   dl     = ImGui::GetWindowDrawList();

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg
                                        | ImGuiTableFlags_NoPadInnerX
                                        | ImGuiTableFlags_SizingFixedFit;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,
                            {construction_grid::pad, ImGui::GetStyle().CellPadding.y});
        if (ImGui::BeginTable("##site_row", 6, flags))
        {
            ImGui::TableSetupColumn("##glyph", ImGuiTableColumnFlags_WidthFixed, construction_grid::glyph);
            ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("##done",  ImGuiTableColumnFlags_WidthFixed, construction_grid::bar);
            ImGui::TableSetupColumn("##mo",  ImGuiTableColumnFlags_WidthFixed, construction_grid::eta);
            ImGui::TableSetupColumn("##cost",  ImGuiTableColumnFlags_WidthFixed, construction_grid::cost);
            ImGui::TableSetupColumn("##state", ImGuiTableColumnFlags_WidthFixed, construction_grid::state);
            ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);

            ImGui::TableSetColumnIndex(0);
            const ImVec2 gp = ImGui::GetCursorScreenPos();
            if (makes)
                icons::resource(dl, {gp.x + construction_grid::glyph * 0.5f, gp.y + line_h * 0.5f},
                                construction_grid::glyph * 0.42f, good);
            else
                icons::under_construction(dl,
                                          {gp.x + construction_grid::glyph * 0.5f,
                                           gp.y + line_h * 0.5f},
                                          construction_grid::glyph * 0.5f,
                                          IM_COL32(150, 235, 160, 255));
            ImGui::Dummy({construction_grid::glyph, line_h});

            // BL-1368: an explainer per column on this row too.
            std::vector<grid_explainer> cells;

            ImGui::TableSetColumnIndex(1);
            const float label_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
            // BL-1371: through the shared wrapping draw like every other name
            // column, so the budget is stated in one place even where the label
            // is a literal that always fits.
            construction_grid_text("selection.site.label", "Building", label_w,
                                   /*disabled=*/true);
            cells.push_back(construction_cell(
                "name", gp, construction_grid::glyph + construction_grid::pad * 2.0f + label_w,
                method.empty()
                    ? std::string("A site under construction. It has no method or workforce to "
                                  "set until it finishes.")
                    : method + ". It has no levers until it finishes."));

            ImGui::TableSetColumnIndex(2);
            {
                const ImVec2 bp = ImGui::GetCursorScreenPos();
                construction_grid_bar(dl, {bp.x, bp.y + ui::px(3.0f)},
                                      {bp.x + construction_grid::bar, bp.y + line_h - ui::px(3.0f)},
                                      frac, palette::selection);
                ImGui::Dummy({construction_grid::bar, line_h});
                char buf[200];
                std::snprintf(buf, sizeof buf,
                              "%.0f%% built - the days of work done against the days the "
                              "whole build takes.", static_cast<double>(frac * 100.0f));
                cells.push_back(construction_cell("bar", bp, construction_grid::bar, buf));
            }

            ImGui::TableSetColumnIndex(3);
            const ImVec2 ep  = ImGui::GetCursorScreenPos();
            const int    eta = construction_eta_days(rd, construction_days_left(b));
            if (eta < 0)
                ImGui::TextColored(construction_status_colour(rd), "\xe2\x80\x94");
            else
                ImGui::TextColored(construction_status_colour(rd), "%d", eta);
            {
                char buf[220];
                if (eta < 0)
                    std::snprintf(buf, sizeof buf,
                                  "No honest estimate while it is paused, so the column shows a "
                                  "dash.");
                else
                    std::snprintf(buf, sizeof buf,
                                  "About %s left at the rate it is building now.",
                                  days_label(eta).c_str());
                cells.push_back(construction_cell(
                    "eta", ep, construction_grid::eta, buf,
                    ImGui::ColorConvertFloat4ToU32(construction_status_colour(rd))));
            }

            ImGui::TableSetColumnIndex(4);
            const ImVec2 cp = ImGui::GetCursorScreenPos();
            if (open)
                ImGui::TextDisabled("%s", fmt::abbreviate(static_cast<double>(left)).c_str());
            cells.push_back(construction_cell(
                "cost", cp, construction_grid::cost,
                open ? "" + std::to_string(static_cast<int>(left))
                           + " cr still to pay: the materials it has left to buy, at the "
                             "market's posted prices. Its build cost was paid when it was placed."
                     : std::string("A rival's spending is private, so the column is empty.")));

            ImGui::TableSetColumnIndex(5);
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                const ImU32  c  = (rd.rate >= 1.0f)
                                     ? IM_COL32(110, 116, 128, 255)
                                     : ImGui::ColorConvertFloat4ToU32(construction_status_colour(rd));
                icons::value_mark(dl, {sp.x + construction_grid::state * 0.5f, sp.y + line_h * 0.5f},
                                  3.0f, c);
                ImGui::Dummy({construction_grid::state, line_h});
                // The mark carries the status line itself - `construction_status`,
                // and so `construction_stall_reason`'s one authored clause.
                cells.push_back(construction_cell(
                    "state", sp, construction_grid::state, status,
                    ImGui::ColorConvertFloat4ToU32(construction_status_colour(rd))));
            }

            // One card, for the column under the pointer (BL-1368).
            construction_column_card("Under construction", cells);
            ui.tile_card.site_cols.clear();
            for (const grid_explainer& e : cells)
                ui.tile_card.site_cols.push_back({e.key, e.text, (e.mn.x + e.mx.x) * 0.5f,
                                                  (e.mn.y + e.mx.y) * 0.5f});
            ImGui::EndTable();
            ImGui::PopStyleVar();
        }
        else
            ImGui::PopStyleVar();

        if (!mine)
            draw_rival_building_summary(w, reg, bid, god);
        return; // still building: the header and this one row are the card
    }

    ui.tile_card.expanded_player = mine;
    // A closed rival: owner and the explicit `private` row. The short-circuit is the
    // guarantee: nothing below is reached for a closed rival card, so a section added to
    // the player's card cannot leak onto a rival's by forgetting a guard.
    if (!open)
    {
        ui.tile_card.status = draw_building_status_line(w, reg, report, bid, open);
        draw_rival_building_summary(w, reg, bid, god);
        return;
    }

    // BL-1852 (SELECTION.md § The building element's layout, Ben 2026-12-08): TWO
    // COLUMNS under the header - Production (the narrower) and Money, the per-good table
    // - each answering one question. The Route column retired the same day: the route
    // rides on the Haul row's hover.
    constexpr ImGuiTableFlags cols = ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp
                                   | ImGuiTableFlags_NoSavedSettings;
    if (!ImGui::BeginTable("##building_card_cols", 2, cols))
        return;
    // BL-1925 (SELECTION.md § The Launchpad's card): a pad's settings need the width its
    // four money rows do not.
    const bool my_pad = mine && b.type == building_type::launchpad;
    ImGui::TableSetupColumn("##production", ImGuiTableColumnFlags_WidthStretch, my_pad ? 1.35f : 0.85f);
    ImGui::TableSetupColumn("##money", ImGuiTableColumnFlags_WidthStretch, my_pad ? 0.9f : 1.4f);
    ImGui::TableNextRow();

    // ── Production: what does it make, and is it running? ──
    ImGui::TableSetColumnIndex(0);
    {
        std::string       market;
        const std::string method = building_method_line(w, reg, report, bid, b, &market);
        // The method control: the player's own processing stack (Ben, 2026-11-11), a
        // dropdown above the status line (Ben, 2026-12-08). Any other building names its
        // method as text.
        // An extraction site's methods (BL-1867) take the same control.
        if (mine && (b.type == building_type::processing_facility || b.type == building_type::extraction_site))
            draw_card_method_steps(w, reg, ui, bid, method);
        else if (!my_pad) // a pad's section says what it does
        {
            fit_text(text_box::table_cell, "selection.building.method", method.c_str(),
                     std::max(ui::px(24.0f), ImGui::GetContentRegionAvail().x));
            if (!market.empty() && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\nFor the %s market.", method.c_str(), market.c_str());
        }
        ui.tile_card.method = method;
    }
    ui.tile_card.status = draw_building_status_line(w, reg, report, bid, open);
    if (!mine)
        draw_rival_building_summary(w, reg, bid, god); // god view: the rival's rows
    // The recipe rows, then the workforce row: the player's own building only
    // (BL-1322: the game sets the workforce).
    if (my_pad)
    {
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
        ImGui::TextDisabled("Workforce");
        ImGui::SameLine();
        ui.tile_card.workforce = draw_workforce_bar(b);
        draw_pad_card_section(w, reg, ui, bid);
    }
    else if (mine)
    {
        ImGui::Spacing();
        draw_building_recipe_rows(w, reg, report, ui, bid, b);
        // The workforce sits a little below the recipe rows (Ben, 2026-12-08).
        ImGui::Dummy({0.0f, ImGui::GetTextLineHeight() * 0.6f});
        ImGui::TextDisabled("Workforce");
        ImGui::SameLine();
        ui.tile_card.workforce = draw_workforce_bar(b);
        // BL-1643 (MILITARY.md § Missiles): a silo is a launcher - the missile section, its
        // magazine, targets and Fire, sits on its building card.
        if (b.type == building_type::missile_silo)
            draw_missile_section(w, reg, ui, bid);
    }

    // ── Money: does it pay? ── (with data: a fresh campaign has the settle's)
    ImGui::TableSetColumnIndex(1);
    if (const building_profit p = estimate_building_reading(w, reg, report, bid); p.has_data)
        ui.tile_card.charts = true;
    draw_building_profit(w, reg, report, bid, &ui.tile_card.net, &ui.tile_card.expenses, &ui);

    ImGui::EndTable();
}

} // namespace

// ── The WATER variant of the centre column (BL-785) ──────────────────────
//
// A water tile selects exactly as a land tile does, and its centre column
// answers a different question because the ground answers a different one.
// SELECTION.md § A water tile is selectable: owner and domain are the headline
// pair, then the province, then habitability. There is no accordion here —
// Buildings, Deposits, Resources and Population all read the ground, and on
// water there is none.
//
// UNOWNED IS THE ASSERTION, NOT THE ABSENCE OF ONE. Open ocean is unowned
// STRUCTURALLY (PROVINCES.md § Who owns water), so the row says so in words. An
// empty owner row and an owner row reading "Unowned" cost the same pixels and
// mean opposite things: the first looks like the panel failed, the second is
// the model's central claim — which is the whole reason this surface exists.
void draw_water_facts_column(const world& w, entity_id sel, const tile_component& tile,
                             float center_w, float total_h)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::BeginChild("##water_facts", {center_w, total_h}, true,
                      ImGuiWindowFlags_NoSavedSettings);

    const region_domain dom = region_domain_of(tile.substrate);
    const bool open_ocean   = (dom == region_domain::open_ocean);

    entity_id owner = null_entity;
    if (const auto nit = w.tile_to_nation.find(sel); nit != w.tile_to_nation.end())
        owner = nit->second;

    // ── Owner — the headline, and the reason the surface exists ──
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Owner");
    ImGui::SameLine();
    if (owner != null_entity)
    {
        if (const auto nat = w.nations.find(owner); nat != w.nations.end())
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::nation_colour(owner)),
                               "%s", nat->second.name.c_str());
        else
            ImGui::Text("Claimed");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Coastal water belongs to whoever owns the shore.\n"
                              "Title is derived from the shore that claims it,\n"
                              "never from anything built on the water.");
    }
    else
    {
        // Stated, never blank. The two branches are deliberately the same shape,
        // so "Unowned" reads as a VALUE in the row rather than as a gap in it.
        ImGui::TextDisabled("Unowned");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(open_ocean
                                  ? "Open ocean is unowned STRUCTURALLY - it is not a\n"
                                    "territory anyone can hold. It is crossed, not held."
                                  : "This water is claimed by no nation: no shore beside\n"
                                    "it is held either.");
    }

    // ── Domain — what KIND of water, which is what decides ownership ──
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Domain");
    ImGui::SameLine();
    ImGui::Text("%s", open_ocean ? "Open ocean"
                    : (tile.substrate == terrain_substrate::lake) ? "Lake (coastal water)"
                                                                  : "Coastal water");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Land, coastal water and open ocean are the three domains.\n"
                          "Coastal water and lakes can be owned; open ocean cannot.");

    ImGui::Separator();

    // ── Province ──
    const uint32_t prov = w.provinces.province_of(sel);
    ImGui::TextDisabled("Province");
    ImGui::SameLine();
    if (prov != 0u) ImGui::Text("#%u", prov);
    else            ImGui::TextDisabled("none");

    // ── Habitability — the one terrain scalar water still answers ──
    ImGui::TextDisabled("Habitability");
    ImGui::SameLine();
    ImGui::Text("%.2f", static_cast<double>(tile.habitability));

    // ── Deposits — shelf sea can carry oil (BL-1522, offshore drilling) ──
    bool any_deposit = false;
    for (std::size_t r = 0; r < tile.resource_deposit.size(); ++r)
    {
        const float dep = tile.resource_deposit[r];
        if (dep <= 0.0f)
            continue;
        any_deposit = true;
        const char* band = dep < 0.25f ? "trace" : dep < 0.75f ? "moderate" : "rich";
        ImGui::TextDisabled("%s deposit", presentation_of(static_cast<resource_type>(r)).name);
        ImGui::SameLine();
        ImGui::Text("%.2f", static_cast<double>(dep));
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", band);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("An Oil Platform can work this shelf once your nation holds\n"
                              "Offshore Drilling, with one of your ports within 6 water tiles.");
    }

    ImGui::Dummy({1.0f, style.ItemSpacing.y});
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(any_deposit
                            ? "No workforce is read here: water has no settlement."
                            : "No deposits or workforce are read here: this water carries "
                              "no deposit, and has no settlement.");
    ImGui::PopTextWrapPos();

    ImGui::EndChild();
}

// ── The PROVINCE CARD (BL-1312, tile card split) ──────────────────────────
//
// SELECTION.md § The tile element's layout, item 2 (Ben, 2026-10-13): one
// titled card, province grain throughout, the selected tile serving only to
// name which province is meant. No pager — everything the province answers
// fits one card: capacity, one resource table, population. The table replaces
// the former separate Buildings and Deposits sections, which were two readings
// of the same rows.

/// The capacity bar's hover: WHERE the ceiling is granted — the four sustain
/// inputs `province_building_ceiling` computes from, each with its share of the
/// sustain units. Read through `measure_province_sustain`, so the tooltip cannot
/// disagree with the ceiling it explains.
///
/// The shares decompose units = (habitability_area + infrastructure_gain) x
/// population_factor additively: habitability-weighted AREA, the road GAIN,
/// and the population multiplier's lift over both. Area and habitability are one
/// product in the formula (a tile counts by how habitable it is), so they share
/// one figure rather than inventing a split the arithmetic does not make.
void draw_capacity_tooltip(const world& w, entity_id tile_id)
{
    const uint32_t  pid = w.provinces.province_of(tile_id);
    const province* pr  = (pid != 0) ? w.provinces.find(pid) : nullptr;
    if (pr == nullptr)
        return;
    const province_sustain s = measure_province_sustain(w, *pr);

    ImGui::BeginTooltip();
    ImGui::Text("Building ceiling %d - where it is granted", s.ceiling);
    ImGui::Separator();
    const float base  = s.habitability_area + s.infrastructure_gain;
    const float lift  = base * (s.population_factor - 1.0f);
    const float total = std::max(1e-6f, base + lift);
    const float mean_hab = s.land_tiles > 0 ? s.habitability_area / static_cast<float>(s.land_tiles) : 0.0f;
    if (ImGui::BeginTable("##sustain", 3, ImGuiTableFlags_SizingFixedFit))
    {
        const auto row = [](const char* name, const char* value, const char* share) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", name);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(value);
            ImGui::TableSetColumnIndex(2);
            ImGui::TextDisabled("%s", share);
        };
        char v[64], sh[48];
        std::snprintf(v, sizeof v, "%d land tiles", s.land_tiles);
        row("Area", v, "");
        std::snprintf(v, sizeof v, "mean %.2f", static_cast<double>(mean_hab));
        std::snprintf(sh, sizeof sh, "%.0f%% (with area)",
                      static_cast<double>(100.0f * s.habitability_area / total));
        row("Habitability", v, sh);
        std::snprintf(v, sizeof v, "+%.1f from roads", static_cast<double>(s.infrastructure_gain));
        std::snprintf(sh, sizeof sh, "%.0f%%", static_cast<double>(100.0f * s.infrastructure_gain / total));
        row("Infrastructure", v, sh);
        std::snprintf(v, sizeof v, "x%.2f", static_cast<double>(s.population_factor));
        std::snprintf(sh, sizeof sh, "%.0f%%", static_cast<double>(100.0f * lift / total));
        row("Population", v, sh);
        // BL-1733: research lifts the land term; infrastructure adds room of its own.
        std::snprintf(v, sizeof v, "x%.2f", static_cast<double>(s.research_multiplier));
        std::snprintf(sh, sizeof sh, "land room %d", s.land_ceiling);
        row("Research", v, sh);
        std::snprintf(v, sizeof v, "%d building%s", s.infrastructure_buildings,
                      s.infrastructure_buildings == 1 ? "" : "s");
        std::snprintf(sh, sizeof sh, "+%d", s.infrastructure_grant);
        row("Ports, depots, stations", v, sh);
        // BL-1871: each unrazed centre grants room by its scale.
        std::snprintf(v, sizeof v, "scale %d", s.centre_scale);
        std::snprintf(sh, sizeof sh, "+%d", s.centre_grant);
        row("Population centres", v, sh);
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Buildings of every type count against it,\n"
                        "and it moves as the province develops.");
    ImGui::EndTooltip();
}

// The population figure's hover: each population centre in the province by
// name, scale word, headcount and habitability, largest first; the centre on the
// SELECTED tile is marked. Moved off the card into the hover (round 2) so the
// resource table can have the card's height.
void draw_population_tooltip(const province_pop_table& pt)
{
    ImGui::BeginTooltip();
    ImGui::Text("Province population  %d thousand", pt.total);
    ImGui::TextDisabled("Scale drives the agglomeration bonus and the labour pool.");
    ImGui::Separator();
    if (pt.rows.empty())
        ImGui::TextDisabled("Uninhabited.");
    for (const province_pop_row& r : pt.rows)
    {
        if (r.here)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", "\xe2\x80\xa2");
        else
            ImGui::TextUnformatted(" ");
        ImGui::SameLine();
        ImGui::Text("%s", (r.name[0] != '\0') ? r.name : "Unnamed");
        ImGui::SameLine();
        ImGui::TextDisabled("%s \xc2\xb7 %d k \xc2\xb7 hab %.2f",
                            population_scale_name(r.scale), r.population,
                            static_cast<double>(r.habitability));
        // POPULATION_GROWTH_RATE (POPULATION.md § Growth, decline and razing): the
        // annual rate the growth pass applies, and what makes it.
        const centre_growth_reading& g = r.growth;
        ImGui::TextUnformatted("   ");
        ImGui::SameLine();
        if (r.razed)
            ImGui::TextDisabled("razed: re-settles while staples and habitability hold");
        else if (!g.recorded)
            ImGui::TextDisabled("growth: no market reading yet");
        else if (g.grows())
            ImGui::TextDisabled("grows %+.1f%%/yr = base %.1f%% (qualification %.0f%%) + consumer %.1f%% (upper rungs %.0f%% met)",
                                100.0 * g.annual_rate, 100.0 * g.base_rate,
                                100.0 * g.qualification, 100.0 * g.bonus_rate,
                                100.0 * g.upper_fill);
        else
            ImGui::TextColored(ImVec4(0.90f, 0.55f, 0.35f, 1.0f),
                               "declines %.1f%%/yr: %s", 100.0 * g.annual_rate,
                               !g.staples_ok
                                   ? (g.hab_ok ? "staples under half met" : "staples under half met, habitability under 0.5")
                                   : "habitability under 0.5");
        if (!r.razed && g.recorded && !g.staples_ok)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(staples %.0f%%)", 100.0 * g.staples_fill);
        }
    }
    ImGui::EndTooltip();
}

// ── The province card's LABOUR BARS (BL-1727 (labour pool legible); Ben, 2026-11-22) ──
//
// Where a province's labour comes from and where it goes, above the resource table:
// bar 1 "supplied", split by the population centre that supplies it; bar 2
// "allocated", split by building type (the top four, then "other"), with the idle rest
// as the empty track; one line under them naming the most short-staffed building.
// Figures in WORKERS (k_workers_per_labour_unit), never units. No rural segment: the
// model has none (POPULATION.md § The labour pool).
//
// Read off the tick's own report: the pool is `report.province_labour` for (owner
// nation, province); a building's allocation is `report.building_labour[id]` x its
// `workforce_assigned`. The pool is derived each tick and never saved, so right after a
// load the report holds none and the bars draw nothing rather than a guess.

struct labour_bar_seg
{
    std::string label;   ///< Drawn in the segment where it fits; the hover's first line.
    std::string hover;   ///< The hover's text (glyph_tooltip tokens allowed).
    float       units = 0.0f;
    ImU32       colour = 0;
};

std::string labour_workers_text(float units)
{
    const double k = static_cast<double>(units) * k_workers_per_labour_unit / 1000.0;
    char buf[32];
    std::snprintf(buf, sizeof buf, k >= 100.0 ? "%.0fk" : "%.1fk", k);
    return buf;
}

/// One stacked bar, @p total units across @p width; segments in order. Publishes each
/// segment as drawn into @p out; the hovered segment opens its tooltip.
void draw_labour_bar(const char* id, const std::vector<labour_bar_seg>& segs, float total, float width,
                     std::vector<ui_state::tile_card_readout::labour_segment>& out, std::string& hover_out)
{
    const float  h  = ImGui::GetTextLineHeight();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, {std::max(1.0f, width), h});
    const bool   hovered = ImGui::IsItemHovered();
    const float  mx      = ImGui::GetIO().MousePos.x;
    ImDrawList*  dl      = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, {p0.x + width, p0.y + h}, palette::labour_idle);
    float x = p0.x;
    for (const labour_bar_seg& s : segs)
    {
        const float sw = (total > 0.0f) ? width * std::clamp(s.units / total, 0.0f, 1.0f) : 0.0f;
        const float x1 = std::min(p0.x + width, x + sw);
        if (s.colour != palette::labour_idle)
            dl->AddRectFilled({x, p0.y}, {x1, p0.y + h}, s.colour);
        if (x > p0.x)
            dl->AddLine({x, p0.y}, {x, p0.y + h}, ui::style::well); // the part between segments
        const ImVec2 ts = ImGui::CalcTextSize(s.label.c_str());
        if (ts.x + ui::px(4.0f) <= x1 - x)
            dl->AddText({x + ui::px(2.0f), p0.y}, ui::style::ink, s.label.c_str());
        out.push_back({ s.label, labour_workers_text(s.units), (x + x1) * 0.5f, p0.y + h * 0.5f });
        if (hovered && mx >= x && mx < x1 && sw > 0.0f)
        {
            glyph_tooltip("%s", s.hover.c_str());
            hover_out = s.hover;
        }
        x = x1;
    }
    dl->AddRect(p0, {p0.x + width, p0.y + h}, ui::style::rule);
}

void draw_province_labour(const world& w, const recipe_registry& reg, const economy_report& report,
                          ui_state& ui, entity_id tile_id)
{
    auto& card = ui.tile_card;
    const uint32_t pid = w.provinces.province_of(tile_id);
    if (pid == 0 || report.province_labour.empty())
        return; // no province, or no tick since the load: nothing true to draw

    // The pool's owner: the selected tile's nation; on unowned ground in the province,
    // the owner whose pool there is largest (a province is normally one nation's).
    entity_id owner = null_entity;
    if (const auto tn = w.tile_to_nation.find(tile_id); tn != w.tile_to_nation.end())
        owner = tn->second;
    if (owner == null_entity)
    {
        float best = -1.0f;
        for (const auto& [key, row] : report.province_labour)
            if (key.second == pid && row.supply + row.demand > best)
            {
                best  = row.supply + row.demand;
                owner = key.first;
            }
    }
    if (owner == null_entity)
        return;
    const bool mine = is_player_side(w, owner) || (ui.spectating && ui.god_view);

    // Bar 1: the owner's centres standing in the province, by the economy's own
    // centre_labour_units, largest first. A province with centres and no demand has no
    // pool row this tick; its supply is still these centres, all of it idle.
    struct source { std::string name; float units; entity_id id; };
    std::vector<source> sources;
    float supply = 0.0f;
    for (const auto& [cid, pcc] : w.population_centres)
    {
        const auto tit = w.population_centre_tile.find(cid);
        if (tit == w.population_centre_tile.end() || w.provinces.province_of(tit->second) != pid)
            continue;
        const auto tn = w.tile_to_nation.find(tit->second);
        if (tn == w.tile_to_nation.end() || tn->second != owner)
            continue;
        const float u = centre_labour_units(pcc);
        if (u <= 0.0f)
            continue;
        const auto nit = w.population_centre_name.find(cid);
        sources.push_back({ (nit != w.population_centre_name.end() && !nit->second.empty()) ? nit->second
                                                                                             : std::string("Unnamed"),
                            u, cid });
        supply += u;
    }
    std::sort(sources.begin(), sources.end(), [](const source& a, const source& b) {
        if (a.units != b.units) return a.units > b.units;
        return a.id < b.id;
    });

    // Bar 2: the owner's producing buildings in the province the pool cleared this tick.
    struct use { std::string type; float units = 0.0f; float wanted = 0.0f; int count = 0; };
    std::vector<use> uses;
    float     allocated  = 0.0f;
    entity_id short_id   = null_entity;
    float     short_by   = 0.0f;
    for (const auto& [bid, factor] : report.building_labour)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (w.provinces.province_of(b.tile) != pid)
            continue;
        const auto tn = w.tile_to_nation.find(b.tile);
        if (tn == w.tile_to_nation.end() || tn->second != owner)
            continue;
        const float got = std::clamp(factor, 0.0f, 1.0f) * b.workforce_assigned;
        const float gap = b.workforce_assigned - got;
        if (gap > short_by + 1e-4f || (short_id != null_entity && gap > 1e-4f && std::abs(gap - short_by) <= 1e-4f && bid < short_id))
        {
            short_by = gap;
            short_id = bid;
        }
        const std::string type = building_group_name(w, reg, b);
        auto it = std::find_if(uses.begin(), uses.end(), [&](const use& u) { return u.type == type; });
        if (it == uses.end()) { uses.push_back({ type }); it = uses.end() - 1; }
        it->units  += got;
        it->wanted += b.workforce_assigned;
        ++it->count;
        allocated += got;
    }
    if (sources.empty() && uses.empty())
        return; // no labour here and none wanted: the card has nothing to say about it
    std::sort(uses.begin(), uses.end(), [](const use& a, const use& b) {
        if (a.units != b.units) return a.units > b.units;
        return a.type < b.type;
    });

    card.labour_drawn = true;
    const float width = ImGui::GetContentRegionAvail().x;

    char head[96];
    std::snprintf(head, sizeof head, "Labour %s supplied", labour_workers_text(supply).c_str());
    card.labour_headline = head;
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::style::mute), "Labour");
    ImGui::SameLine();
    ImGui::Text("%s supplied", labour_workers_text(supply).c_str());

    std::vector<labour_bar_seg> segs;
    char tip[192];
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        std::snprintf(tip, sizeof tip, "%s\n{lab} %s workers supplied", sources[i].name.c_str(),
                      labour_workers_text(sources[i].units).c_str());
        segs.push_back({ sources[i].name, tip, sources[i].units, palette::labour_source[i % 2] });
    }
    if (segs.empty())
    {
        ImGui::TextDisabled("No centre here supplies labour.");
    }
    else
    {
        draw_labour_bar("##labour_supplied", segs, supply, width, card.labour_supplied, card.labour_hover);
    }

    if (!mine)
    {
        card.labour_private = true;
        ImGui::TextDisabled("Allocation private.");
        return;
    }

    // The scale both bars share is the supply; were the buildings granted more than the
    // centres give (they cannot be, by min(supply, demand)), the bar stretches to fit.
    const float scale = std::max(supply, allocated);
    segs.clear();
    float other = 0.0f, other_wanted = 0.0f;
    int   other_types = 0;
    for (std::size_t i = 0; i < uses.size(); ++i)
    {
        if (i < 4)
        {
            std::snprintf(tip, sizeof tip, "%s x%d\n{lab} %s of %s workers wanted", uses[i].type.c_str(),
                          uses[i].count, labour_workers_text(uses[i].units).c_str(),
                          labour_workers_text(uses[i].wanted).c_str());
            segs.push_back({ uses[i].type, tip, uses[i].units, palette::labour_use[i] });
        }
        else
        {
            other        += uses[i].units;
            other_wanted += uses[i].wanted;
            ++other_types;
        }
    }
    if (other_types > 0)
    {
        std::snprintf(tip, sizeof tip, "Other: %d types\n{lab} %s of %s workers wanted", other_types,
                      labour_workers_text(other).c_str(), labour_workers_text(other_wanted).c_str());
        segs.push_back({ "Other", tip, other, palette::labour_use[4] });
    }
    const float idle = std::max(0.0f, supply - allocated);
    if (idle > 1e-4f)
    {
        std::snprintf(tip, sizeof tip, "Idle\n{lab} %s workers unallocated", labour_workers_text(idle).c_str());
        segs.push_back({ "idle", tip, idle, palette::labour_idle });
    }
    if (segs.empty())
        ImGui::TextDisabled("No labour allocated.");
    else
        draw_labour_bar("##labour_allocated", segs, scale, width, card.labour_allocated, card.labour_hover);

    // The most short-staffed building: the largest gap between what it wants and what
    // it was granted.
    if (short_id != null_entity && short_by * k_workers_per_labour_unit >= 1.0f)
    {
        char line[160];
        std::snprintf(line, sizeof line, "Short: %s -%s", building_place_name(w, reg, short_id).c_str(),
                      labour_workers_text(short_by).c_str());
        card.labour_short = line;
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", line);
    }
    else
    {
        card.labour_short = "No building short-staffed.";
        ImGui::TextDisabled("%s", card.labour_short.c_str());
    }
}

// The province card (round 2, Ben 2026-10-13): ONE header row — title, the
// capacity bar narrowed to share it, the population figure right-aligned — then
// the resource table taking the rest of the height and scrolling INSIDE itself.
// The card's own window never scrolls (NoScrollbar | NoScrollWithMouse), and its
// scroll range is published so a check can hold it to zero.
void draw_province_card(const world& w, const recipe_registry& reg, const economy_report& report,
                        ui_state& ui, entity_id tile_id, float card_w, float total_h)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::BeginChild("##province_card", {card_w, total_h}, true,
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                      ImGuiWindowFlags_NoScrollWithMouse);
    chrome::card_title("Province", palette::selection); // BL-1781 (STYLE.md § 4)

    const province_build_table pb = province_builds(w, tile_id);
    if (!pb.known)
    {
        // Ocean and otherwise unpartitioned ground: say there is no province,
        // then fall back to the tile's OWN deposits so the card still says
        // something true (province_deposits does the fallback).
        ImGui::SameLine();
        ImGui::TextDisabled("none");
        ImGui::Separator();
        ImGui::TextDisabled("No province. This tile's own deposits:");
        const std::vector<province_deposit_row> rows = province_deposits(w, tile_id);
        if (rows.empty())
            ImGui::TextDisabled("none");
        for (const province_deposit_row& r : rows)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(presentation_of(r.resource).colour),
                               "%s  %.1f", resource_name(r.resource), static_cast<double>(r.amount));
        ui.tile_card.province_scroll_max = ImGui::GetScrollMaxY();
        ImGui::EndChild();
        return;
    }

    // ── The header row: title | capacity bar | population ──
    const province_pop_table pt = province_population(w, reg, report, tile_id);
    ui.tile_card.population = pt.total;
    char pop[32];
    std::snprintf(pop, sizeof pop, "%d k", pt.total);
    const float pop_w   = ImGui::CalcTextSize(pop).x;
    const float row_x   = ImGui::GetCursorPosX();     // the line start, under the title
    ImGui::SameLine();
    const float bar_x   = ImGui::GetCursorPosX();
    const float right_x = ImGui::GetWindowContentRegionMax().x;
    // BL-1490: the bar shares the title's row only while it has room to read; a card
    // narrower than that (a larger UI Scale step at its floor) puts the population
    // on the title's row and the bar on a row of its own, so the title, the bar and
    // the figure never draw over one another.
    const float bar_room   = right_x - bar_x - pop_w - style.ItemSpacing.x;
    const bool  bar_on_row = bar_room >= ui::px(48.0f);

    const auto draw_pop = [&] {
        ImGui::TextUnformatted(pop);
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        ui.tile_card.population_x = (mn.x + mx.x) * 0.5f;
        ui.tile_card.population_y = (mn.y + mx.y) * 0.5f;
        if (ImGui::IsItemHovered())
            draw_population_tooltip(pt);
    };

    // Capacity: standing buildings against the province building ceiling. -1 is
    // UNKNOWN by the BL-513 contract and is said, never drawn as room.
    ui.tile_card.province_standing = pb.standing;
    ui.tile_card.province_ceiling  = pb.ceiling;
    const auto draw_capacity = [&](float bar_w) {
        if (pb.ceiling >= 0)
        {
            const bool  full = pb.standing >= pb.ceiling;
            const float frac = pb.ceiling > 0
                                   ? std::clamp(static_cast<float>(pb.standing) / static_cast<float>(pb.ceiling), 0.0f, 1.0f)
                                   : 1.0f;
            char ov[48];
            std::snprintf(ov, sizeof ov, full ? "%d/%d full" : "%d/%d", pb.standing, pb.ceiling);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                  ImGui::ColorConvertU32ToFloat4(full ? palette::negative : palette::positive));
            ImGui::ProgressBar(frac, {bar_w, ImGui::GetTextLineHeight()}, ov);
            ImGui::PopStyleColor();
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            ui.tile_card.capacity_x = (mn.x + mx.x) * 0.5f;
            ui.tile_card.capacity_y = (mn.y + mx.y) * 0.5f;
            if (ImGui::IsItemHovered())
                draw_capacity_tooltip(w, tile_id);
        }
        else
        {
            fit_text(text_box::table_cell, "selection.province.capacity", "capacity unknown", bar_w, true);
        }
    };

    if (bar_on_row)
    {
        draw_capacity(bar_room);
        ImGui::SameLine(right_x - pop_w);
        draw_pop();
    }
    else
    {
        // The figure right-aligned on the title's row when it clears the title,
        // else under it; the bar takes the full width below.
        if (right_x - pop_w >= bar_x)
            ImGui::SameLine(right_x - pop_w);
        else
            ImGui::NewLine();
        draw_pop();
        ImGui::SetCursorPosX(row_x);
        draw_capacity(std::max(ui::px(24.0f), right_x - row_x));
    }
    ImGui::Separator();

    // ── BL-1727: the labour bars, above the resource table ──
    draw_province_labour(w, reg, report, ui, tile_id);
    if (ui.tile_card.labour_drawn)
        ImGui::Separator();

    // ── The resource table: Built / Max / Resource, richest deposit first, ──
    // taking the rest of the card and scrolling inside its own rows.
    if (pb.rows.empty())
    {
        ImGui::TextDisabled("No workable deposits in this province.");
    }
    else if (ImGui::BeginTable("##prov_resources", 4,
                               ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit |
                               ImGuiTableFlags_ScrollY,
                               {0.0f, std::max(ImGui::GetFrameHeight(),
                                               ImGui::GetContentRegionAvail().y)}))
    {
        const float cpad = style.CellPadding.x * 2.0f;
        ImGui::TableSetupScrollFreeze(0, 1);
        // The good is its extraction glyph in its colour, the name on hover (Ben,
        // 2026-11-04, BL-1490): at the 1280x720 floor this card is ~135 px and a
        // name column left the longest names 4 px.
        const float glyph_w = ImGui::GetTextLineHeight();
        ImGui::TableSetupColumn("##good",   ImGuiTableColumnFlags_WidthFixed, glyph_w);
        ImGui::TableSetupColumn("Built",    ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Built").x + cpad);
        ImGui::TableSetupColumn("Max",      ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Max").x + cpad);
        ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Resource").x + cpad);
        chrome::headers_row();
        for (const province_build_row& r : pb.rows)
        {
            const resource_presentation& rp = presentation_of(r.resource);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            {
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                const float  gr = glyph_w * 0.5f;
                icons::building(ImGui::GetWindowDrawList(), {gp.x + gr, gp.y + gr}, gr,
                                building_type::extraction_site, r.resource, rp.colour);
                ImGui::Dummy({glyph_w, glyph_w});
            }
            // Agricultural Produce reads "Farm" here (Ben, 2026-10-14): the row's
            // question is what can be built.
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", (r.resource == resource_type::agricultural_produce) ? "Farm" : rp.name);
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", r.built);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Extraction sites in this province working %s.", rp.name);
            ImGui::TableSetColumnIndex(2);
            if (r.built >= r.max) ImGui::TextDisabled("%d", r.max);
            else                  ImGui::Text("%d", r.max);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Placement slots for %s across this province's tiles.", rp.name);
            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%.1f", static_cast<double>(r.deposit));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s deposited, summed across this province.", rp.name);
            ui.tile_card.province_rows.push_back(rp.name);
        }
        ImGui::EndTable();
    }

    ui.tile_card.province_scroll_max = ImGui::GetScrollMaxY();
    ImGui::EndChild();
}

// BL-1843 (LP cost model): the tile card's two LOGISTICS cells (SELECTION.md § The tile
// element's layout; LOGISTICS.md § Rules a cut keeps, 6: "Surfaced. A bill nobody can see
// is a silent tax"). Logistic Points are a credit BILL, not a pool, so the cells read:
//
//   * CUT - the summed truck-depot bonus on this tile's road (the bill's own cover,
//     `haul_road_bonus`): what every haul through it keeps of its cut. Off the road, none.
//   * BILL - this tick's haul bill of the tile's counted buildings, in credits, read off
//     the tick's own rows (`report.logistic_points.buildings`: need = planned, granted =
//     charged), never re-derived; red when one idled for an unpaid bill or no route.
//
// Each hover carries the detail: the depots and stations behind the cut, and per building
// its bill or its idle cause, with the tile's route to its market centre (road / rail /
// port, distance, the weakest link's cut - `haul_route_for`, the economy's own quote).
//
// THE BILL COUNTS THE PLAYER'S OWN BUILDINGS (god view: all). A rival building's bill is
// its run rate, which the competitor-visibility rule keeps private (DISCOVERY.md), so the
// hover says how many were left out rather than folding them in.
static void draw_tile_logistics(world& w, const recipe_registry& reg, const economy_report& report, ui_state& ui,
                                entity_id tile_id, bool god)
{
    const auto host = w.tiles.find(tile_id);
    const lp_tick& lp = report.logistic_points;
    const bool billed_yet = !lp.buildings.empty();

    float bill = 0.0f, charged = 0.0f;
    int   rivals_hidden = 0, unpaid = 0, no_route = 0;
    std::vector<const lp_building_row*> rows;
    for (const lp_building_row& r : lp.buildings)
    {
        const auto bit = w.buildings.find(r.building);
        if (bit == w.buildings.end() || bit->second.tile != tile_id)
            continue;
        if (!god && !is_viewer_owned(w, r.building))
        {
            ++rivals_hidden;
            continue;
        }
        bill    += r.need;
        charged += r.granted;
        switch (lp_bill_status_of(r))
        {
            case lp_bill_status::unpaid:   ++unpaid; break;
            case lp_bill_status::no_route: ++no_route; break;
            default: break;
        }
        rows.push_back(&r);
    }
    const bool  road  = host != w.tiles.end() && tile_has_road(host->second);
    const float bonus = road ? haul_road_bonus(w, tile_id) : 0.0f;
    const int   stations = haul_station_levels(w, tile_id);

    // The tile's route, as the bill prices it: for the counted building's owner when one
    // stands here (a rig through its own port), else for the nation whose ground it is.
    entity_id owner = null_entity;
    bool      rig   = false;
    if (!rows.empty())
        if (const auto bit = w.buildings.find(rows.front()->building); bit != w.buildings.end())
        {
            owner = rows.front()->owner;
            rig   = host != w.tiles.end()
                 && placement_rules::is_offshore_rig(host->second.substrate, bit->second.type,
                                                     bit->second.target_resource);
        }
    if (owner == null_entity)
        if (const auto nit = w.tile_to_nation.find(tile_id); nit != w.tile_to_nation.end())
            owner = nit->second;
    const haul_route_view route = haul_route_for(w, &reg, owner, tile_id, rig);
    const std::string route_line = haul_route_text(route);

    ui.tile_card.lp_drawn         = true;
    ui.tile_card.lp_cut           = road ? bonus : -1.0f;
    ui.tile_card.lp_bill          = bill;
    ui.tile_card.lp_charged       = charged;
    ui.tile_card.lp_billed        = static_cast<int>(rows.size());
    ui.tile_card.lp_unpaid        = unpaid;
    ui.tile_card.lp_no_route      = no_route;
    ui.tile_card.lp_rivals_hidden = rivals_hidden;
    ui.tile_card.lp_route         = route_line;

    // THE TILE'S FIGURE ROW (Ben, 2026-11-20, the lane E live check: "a grid with glyphs
    // above the list of buildings, capacity can go next to logistics points usage, and we
    // can use tooltips rather than listing it"). One row of glyph cells - Logistic Points
    // made, Logistic Points used of need, buildings against the tile's capacity - and each
    // cell's words live in its hover, not on the card.
    const tile_component* tcp = host != w.tiles.end() ? &host->second : nullptr;
    const bool  water   = tcp != nullptr && is_water(tcp->substrate);
    const int   ne_cap  = tcp != nullptr ? placement_rules::non_extraction_stack_cap(tcp->substrate, tcp->cover) : 0;
    const int   ne_used = placement_rules::non_extraction_buildings_on_tile(w, tile_id);
    ui.tile_card.capacity_used = ne_used;
    ui.tile_card.capacity_cap  = ne_cap;

    ImDrawList* dl     = ImGui::GetWindowDrawList();
    const float line_h = ImGui::GetTextLineHeight();
    const float gr     = line_h * 0.45f;            // glyph half-extent
    // FIVE CELLS, the people given more room (Ben, 2026-11-25: "improve visibility on the
    // population of a tile and allocate more space in the header for it"): Logistic Points
    // made, used, capacity, then the tile's population and its employed workers. The two
    // Logistic Points cells are the narrowest, and Used shows only what was used (Ben,
    // 2026-11-25: "drop the logistics points needed and just display used ... so there's more
    // space for building limit, population size, and workforce"); the need is in its hover.
    // SPREAD ACROSS THE ROW (Ben, 2026-11-25: "space out the buttons on the tile header now so
    // they fill the whole space"): the five figures sit at equal gaps, the first flush left and
    // the last flush right, each hover target running to the next cell's start.
    const float row_w = ImGui::GetContentRegionAvail().x;
    float cell_x[5] = {}, cell_hit[5] = {};
    const ImU32 dim    = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 prim   = ImGui::GetColorU32(ImGuiCol_Text);
    const ImVec2 row0  = ImGui::GetCursorScreenPos();
    // Draws one cell: glyph at the left, the figure after it, an invisible button over
    // the whole cell so its hover is one target. Returns true while hovered.
    auto cell = [&](int i, const char* id, auto&& glyph, const char* figure, ImU32 col) {
        const ImVec2 p = {row0.x + cell_x[i], row0.y};
        ImGui::SetCursorScreenPos(p);
        ImGui::InvisibleButton(id, {std::max(ui::px(8.0f), cell_hit[i] - ui::px(2.0f)), line_h});
        const bool hov = ImGui::IsItemHovered();
        glyph(ImVec2{p.x + gr + ui::px(1.0f), p.y + line_h * 0.5f});
        dl->AddText({p.x + gr * 2.0f + ui::px(5.0f), p.y}, col, figure);
        return hov;
    };

    // CUT: the road's summed depot bonus ("+0%" on a road no depot covers - the weakest
    // link's own reading); a dash off the road. BILL: the tick's planned bill, credits.
    char f_make[32], f_use[48], f_cap[32];
    if (!road) std::snprintf(f_make, sizeof f_make, "\xe2\x80\x94");
    else std::snprintf(f_make, sizeof f_make, "+%.0f%%", static_cast<double>(bonus) * 100.0);
    const bool short_of = unpaid + no_route > 0; // a building idled: the bill reads red
    if (rows.empty()) std::snprintf(f_use, sizeof f_use, "\xe2\x80\x94");
    else if (bill >= 10.0f) std::snprintf(f_use, sizeof f_use, "%.0f", static_cast<double>(bill));
    else std::snprintf(f_use, sizeof f_use, "%.2f", static_cast<double>(bill));
    if (ne_cap <= 0) std::snprintf(f_cap, sizeof f_cap, "\xe2\x80\x94");
    else std::snprintf(f_cap, sizeof f_cap, "%d/%d", ne_used, ne_cap);

    // THE TILE'S WORKFORCE (Ben, 2026-11-22: "show tile population at the top of the tile
    // selection element, next to logistics and building capacity"; the figure is the
    // buildings' workforce, or a dash). Population lives on centres, not tiles
    // (POPULATION.md), so the tile's own headcount is the labour its producing buildings
    // were granted this tick, in labour units: each one's requested share
    // (`workforce_assigned`) times its pool grant (`economy_report.building_labour`).
    // Only buildings whose internals the player may read are counted.
    struct wf_row { entity_id id; float granted; float wanted; };
    std::vector<wf_row> wf_rows;
    int   wf_hidden  = 0;
    float wf_granted = 0.0f, wf_wanted = 0.0f;
    {
        std::vector<entity_id> ids;
        for (const auto& [bid, b] : w.buildings)
            if (b.tile == tile_id && b.ticks_remaining <= 0 &&
                (b.type == building_type::extraction_site || b.type == building_type::processing_facility))
                ids.push_back(bid);
        std::sort(ids.begin(), ids.end());
        for (const entity_id bid : ids)
        {
            if (!god && !is_viewer_owned(w, bid)) { ++wf_hidden; continue; }
            const building_component& b = w.buildings.at(bid);
            const float want  = b.state_idle ? 0.0f : b.workforce_assigned;
            const auto  git   = report.building_labour.find(bid);
            const float grant = (git != report.building_labour.end()) ? git->second : 1.0f;
            wf_rows.push_back({bid, want * grant, want});
            wf_granted += want * grant;
            wf_wanted  += want;
        }
    }
    const bool wf_short = wf_wanted > 0.0f && wf_granted + 0.005f < wf_wanted;
    // People, never units (Ben, 2026-11-25): a labour unit is a thousand workers.
    const auto workers = [](float units) {
        return fmt::abbreviate(static_cast<double>(units) * k_workers_per_labour_unit);
    };

    // THE TILE'S POPULATION: the people of the centre standing on it, or a dash.
    int tile_pop_k = -1;
    for (const auto& [cid, ct] : w.population_centre_tile)
        if (ct == tile_id)
            if (const auto pit = w.population_centres.find(cid); pit != w.population_centres.end())
                tile_pop_k = std::max(0, tile_pop_k) + std::max(0, pit->second.population);
    char f_pop[32];
    if (tile_pop_k < 0) std::snprintf(f_pop, sizeof f_pop, "\xe2\x80\x94");
    else std::snprintf(f_pop, sizeof f_pop, "%s",
                       fmt::abbreviate(static_cast<double>(tile_pop_k) * 1000.0).c_str());
    ui.tile_card.tile_population_k = tile_pop_k;
    const ImU32 pop_col = tile_pop_k < 0 ? dim : prim;
    // THE EMPLOYED: the workers this tile's producing buildings hold this tick.
    char f_wf[32];
    if (wf_rows.empty()) std::snprintf(f_wf, sizeof f_wf, "\xe2\x80\x94");
    else std::snprintf(f_wf, sizeof f_wf, "%s", workers(wf_granted).c_str());
    ui.tile_card.tile_employed = wf_rows.empty() ? -1.0f : wf_granted * k_workers_per_labour_unit;
    const ImU32 wf_col = wf_rows.empty() ? dim : (wf_short ? palette::negative : prim);

    // Every figure is known: measure the five and spread them.
    {
        const char* figs[5] = { f_make, f_use, f_cap, f_pop, f_wf };
        float content[5], total = 0.0f;
        for (int k = 0; k < 5; ++k)
        {
            content[k] = gr * 2.0f + ui::px(5.0f) + ImGui::CalcTextSize(figs[k]).x;
            total += content[k];
        }
        const float gap = std::max(ui::px(6.0f), (row_w - total) / 4.0f);
        float x = 0.0f;
        for (int k = 0; k < 5; ++k) { cell_x[k] = std::floor(x); x += content[k] + gap; }
        for (int k = 0; k < 5; ++k)
            cell_hit[k] = (k < 4 ? cell_x[k + 1] : row_w) - cell_x[k];
    }

    const bool hov_make = cell(0, "##lp_make",
        [&](ImVec2 c) { icons::building(dl, c, gr, building_type::inland_logistics_hub, resource_type::iron_ore,
                                        bonus > 0.0f ? prim : dim); },
        f_make, bonus > 0.0f ? prim : dim);
    const bool hov_use = cell(1, "##lp_use",
        [&](ImVec2 c) { icons::throughput(dl, c, gr, short_of ? palette::negative : dim); },
        f_use, short_of ? palette::negative : (!rows.empty() ? prim : dim));
    const bool full = ne_cap > 0 && ne_used >= ne_cap;
    const bool hov_cap = cell(2, "##tile_cap",
        [&](ImVec2 c) { icons::stat(dl, c, gr, icons::stat_glyph::capacity, full ? palette::negative : dim); },
        f_cap, full ? palette::negative : (ne_cap > 0 ? prim : dim));
    const bool hov_pop = cell(3, "##tile_population",
        [&](ImVec2 c) { icons::population(dl, c, gr, pop_col); }, f_pop, pop_col);
    const bool hov_wf = cell(4, "##tile_workforce",
        [&](ImVec2 c) { icons::industry(dl, c, gr, wf_col); }, f_wf, wf_col);

    if (hov_pop)
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Population on this tile");
        if (tile_pop_k < 0)
            ImGui::TextDisabled("No population centre stands here.");
        else
        {
            ImGui::Text("%s people", fmt::abbreviate(static_cast<double>(tile_pop_k) * 1000.0).c_str());
            ImGui::TextDisabled("A twentieth of them work in industry: %s workers.",
                                fmt::abbreviate(static_cast<double>(tile_pop_k) * 1000.0 * k_labour_share).c_str());
        }
        ImGui::EndTooltip();
    }

    if (hov_wf)
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Employed on this tile");
        if (wf_rows.empty())
            ImGui::TextDisabled("No building here employs anyone.");
        else
        {
            ImGui::Text("%s of %s workers employed", workers(wf_granted).c_str(), workers(wf_wanted).c_str());
            ImGui::Separator();
            for (const wf_row& r : wf_rows)
            {
                const building_component& b = w.buildings.at(r.id);
                const std::string nm   = building_group_name(w, reg, b);
                const char*       name = nm.c_str();
                if (r.granted + 0.005f < r.wanted)
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s  %s of %s",
                                       name, workers(r.granted).c_str(), workers(r.wanted).c_str());
                else
                    ImGui::Text("%s  %s", name, workers(r.granted).c_str());
            }
        }
        if (wf_hidden > 0)
            ImGui::TextDisabled("%d rival building%s not counted.", wf_hidden, wf_hidden == 1 ? "" : "s");
        ImGui::TextDisabled("Workers come from your centres on this body: a twentieth of their people.");
        ImGui::EndTooltip();
    }
    ImGui::SetCursorScreenPos({row0.x, row0.y + line_h + ImGui::GetStyle().ItemSpacing.y});
    ImGui::Dummy({0.0f, 0.0f});

    if (hov_cap)
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Tile capacity");
        if (water || ne_cap <= 0)
            ImGui::TextDisabled("Nothing can be built on this ground.");
        else
        {
            ImGui::Text("%d of %d building slots used", ne_used, ne_cap);
            ImGui::TextDisabled("Every building but an extraction site counts here.");
            if (tcp->cover == terrain_cover::urban)
                ImGui::TextDisabled("Urban ground: the highest ceiling.");
            else
                ImGui::TextDisabled("Filling it turns the tile urban.");
            // Extraction sites stack per deposit, on a cap of their own.
            const bool readable = tile_deposits_readable(w, *tcp);
            bool head = false;
            for (std::size_t r = 0; r < resource_count && readable; ++r)
            {
                if (tcp->resource_deposit[r] <= 0.0f) continue;
                const auto rt = static_cast<resource_type>(r);
                if (!placement_rules::can_place(*tcp, building_type::extraction_site, rt)) continue;
                if (!head) { ImGui::Spacing(); ImGui::TextUnformatted("Extraction sites, per deposit"); head = true; }
                ImGui::Text("%s: %d of %d", resource_name(rt),
                            placement_rules::buildings_on_tile(w, tile_id, building_type::extraction_site, rt),
                            placement_rules::stack_capacity(*tcp, building_type::extraction_site, rt));
            }
        }
        ImGui::EndTooltip();
    }
    if (!hov_make && !hov_use)
        return;

    ImGui::BeginTooltip();
    if (hov_make)
    {
        // THE CUT (LOGISTICS.md § Depots cover roads; the weakest link sets the cut).
        if (!road)
        {
            ImGui::TextUnformatted("Off the road: no depot cut");
            ImGui::TextDisabled("A haul from here walks to the nearest road uncut.");
        }
        else
        {
            const int levels = static_cast<int>(std::lround(bonus / 0.5f));
            if (levels > 0)
                ImGui::Text("Depot cover on this road: +%.0f%%", static_cast<double>(bonus) * 100.0);
            else
                ImGui::TextUnformatted("No truck depot covers this road");
            ImGui::TextDisabled("%d depot level%s within %d road tiles; transport left %.0f%% of base.",
                                levels, levels == 1 ? "" : "s", lp_depot_cover_steps,
                                100.0 / (1.0 + static_cast<double>(bonus)));
            ImGui::TextDisabled("A route keeps the cut of its weakest road tile.");
        }
        if (stations > 0)
            ImGui::Text("Railway station: %d level%s, +%d%% on the rail leg", stations,
                        stations == 1 ? "" : "s", 400 * stations);
    }
    else
    {
        // THE BILL (LOGISTICS.md § The bill: "its card says why").
        if (!billed_yet)
            ImGui::TextUnformatted("Haul bill: not drawn yet - the next economy tick bills it");
        else if (rows.empty())
            ImGui::TextUnformatted("Nothing here pays a haul bill this tick");
        else
            ImGui::Text("Haul bill %.2f cr this tick, charged %.2f", static_cast<double>(bill),
                        static_cast<double>(charged));
        ImGui::Separator();
        for (const lp_building_row* r : rows)
        {
            const auto bit = w.buildings.find(r->building);
            const std::string nm = bit != w.buildings.end() ? building_group_name(w, reg, bit->second)
                                                            : std::string("Building");
            switch (lp_bill_status_of(*r))
            {
                case lp_bill_status::unpaid:
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                                       "%s: idle - the treasury could not pay %.2f cr", nm.c_str(),
                                       static_cast<double>(r->need));
                    break;
                case lp_bill_status::no_route:
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                                       "%s: idle - no haul route to its market", nm.c_str());
                    break;
                default:
                    ImGui::Text("%s: %.2f cr, charged %.2f", nm.c_str(), static_cast<double>(r->need),
                                static_cast<double>(r->granted));
                    break;
            }
        }
        ImGui::TextDisabled("%s.", route_line.c_str());
        if (w.markets.count(route.market) != 0)
            ImGui::TextDisabled("Hauls to the %s market centre.", market_city_name(w, route.market).c_str());
        if (rivals_hidden > 0)
            ImGui::TextDisabled("%d rival building%s not counted: private", rivals_hidden,
                                rivals_hidden == 1 ? "" : "s");
    }
    ImGui::EndTooltip();
}

// The tile element (BL-1312; SELECTION.md § The tile element's layout): four
// columns, left to right — Preview, Province, Tile, Actions — and NO header row:
// the shared `[icon] Tile [x, y] [>]` row spent a line of the band on a name the
// canvas already shows and a 'go to' that is a no-op for a tile.
//
// The same element draws a selected BUILDING: @p expanded names it, and the
// band draws its host tile @p tile_id with that stack expanded in the tile
// column and the action grid retargeted to it (§ Multi-building tiles).
// The preview and the province card never move between the two states.
/// FOUND A MARKET (BL-1841; MARKETS.md § Markets are founded and closed): on a tile
/// carrying a population centre, the Build here column's first press founds a market
/// centred on it. The press is never hidden on such a tile: it dims and its hover card
/// says why, in `found_market_check`'s own order, then the payment legs the seam runs
/// after it (the goods on the shelves, their price bound inside the purse room). The
/// materials line under it reads need against held, a short good in the loss colour.
/// It issues `corp_verb::found_market` through `pending_order_commands`, the path every
/// ledger press takes; nothing here writes the world.
void draw_found_market_press(const world& w, ui_state& ui, entity_id tile_id)
{
    entity_id centre = null_entity; // the lowest id standing on the tile: order-free
    for (const auto& [cid, ct] : w.population_centre_tile)
        if (ct == tile_id && (centre == null_entity || cid < centre))
            centre = cid;
    const auto pit = w.population_centres.find(centre);
    if (centre == null_entity || pit == w.population_centres.end())
        return;

    const entity_id nation = viewing_seat(w); // BL-1407: the seat IS the nation
    const std::array<float, resource_count> goods = found_market_goods();
    std::string why;
    const corp_command_result r = found_market_check(w, nation, centre);
    if (ui.spectating)
        why = "Spectating: you hold no seat.";
    else if (r == corp_command_result::rejected_placement)
    {
        const auto tc = w.tiles.find(tile_id);
        if (tc != w.tiles.end() && w.carve_pricing.body != null_entity && tc->second.body != w.carve_pricing.body)
            why = "A market cannot be founded on this body.";
        else if (pit->second.scale < 2)
            why = std::string("A ") + population_scale_name(pit->second.scale) + " is too small: a market is founded on a "
                + population_scale_name(2) + " or larger.";
        else if (const auto tn = w.tile_to_nation.find(tile_id); tn != w.tile_to_nation.end() && tn->second == nation)
            why = "Occupied ground: a market is founded only on your own rightful ground.";
        else
            why = "Not your ground: a market is founded only on your own.";
    }
    else if (r == corp_command_result::rejected_state)
    {
        bool centred = false;
        for (const auto& [mid, mc] : w.markets)
        {
            (void)mid;
            centred = centred || mc.centre_tile == tile_id;
        }
        why = centred ? "A market is already centred here." : "No market can be priced here.";
    }
    else if (r != corp_command_result::applied)
        why = "No population centre stands here.";
    else if (!kit_goods_on_shelves(w, nation, goods))
        why = "Short of the materials on your shelves.";
    else if (purse_room_of(w, nation) < kit_goods_price_bound(w, nation, goods))
        why = "The treasury cannot cover the materials.";

    bool pending = false;
    for (const corp_command& c : ui.pending_order_commands)
        pending = pending || (c.verb == corp_verb::found_market && c.subject == centre);
    const bool enabled = why.empty() && !pending;

    ImGui::BeginDisabled(!enabled);
    if (ImGui::Button("Found market", {-FLT_MIN, 0.0f}) && enabled)
    {
        corp_command cmd;
        cmd.corp    = viewing_seat(w); // re-pointed to the nation by app::player_command
        cmd.verb    = corp_verb::found_market;
        cmd.subject = centre;
        ui.pending_order_commands.push_back(cmd);
    }
    ImGui::EndDisabled();
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);

    // The materials, need against held: "40 Steel  80 Timber  120 Stone".
    const ImVec4 neg = ImGui::ColorConvertU32ToFloat4(palette::negative);
    bool first = true;
    for (std::size_t g = 0; g < resource_count; ++g)
    {
        if (!(goods[g] > 0.0f))
            continue;
        const resource_type res = static_cast<resource_type>(g);
        const bool short_ = corp_stockpile_total(w, nation, res) < goods[g];
        if (!first)
            ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.5f);
        first = false;
        char b[64];
        std::snprintf(b, sizeof b, "%.0f %s", static_cast<double>(goods[g]), resource_name(res));
        if (short_) ImGui::TextColored(neg, "%s", b);
        else        ImGui::TextDisabled("%s", b);
    }

    if (hovered)
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        ImGui::TextUnformatted(why.empty() ? "Found a market centred here. Its catchment is the ground around it."
                                           : why.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        if (ImGui::BeginTable("##found_takes", 3, ImGuiTableFlags_SizingFixedFit))
        {
            ImGui::TableSetupColumn("Takes");
            ImGui::TableSetupColumn("Needs");
            ImGui::TableSetupColumn("Held");
            chrome::headers_row();
            for (std::size_t g = 0; g < resource_count; ++g)
            {
                if (!(goods[g] > 0.0f))
                    continue;
                const resource_type res  = static_cast<resource_type>(g);
                const float         have = corp_stockpile_total(w, nation, res);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(resource_name(res));
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.0f", static_cast<double>(goods[g]));
                ImGui::TableSetColumnIndex(2);
                if (have < goods[g]) ImGui::TextColored(neg, "%.0f", static_cast<double>(have));
                else                 ImGui::Text("%.0f", static_cast<double>(have));
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Bought off your shelves at their posted prices.");
        ImGui::EndTooltip();
    }
}

/// THE BUILD HERE COLUMN (Ben, 2026-11-24; SELECTION.md § The tile element's layout,
/// item 4): "use the third section for a list of constructible buildings. We should be
/// able to sort this list by profitability, number of owned buildings, and by name." The
/// rows are `tile_build_rows` - the finder's options through the door's gates on this
/// tile, quoted by the finder's quote - so nothing here estimates. A row's hammer is the
/// map press's path, as the finder's cell press is; the heading keeps the ledger's door.
void draw_tile_build_here(world& w, const recipe_registry& reg, ui_state& ui, entity_id tile_id,
                          float col_w, float col_h)
{
    ImGui::BeginChild("##tile_actions", {col_w, col_h}, true, ImGuiWindowFlags_NoSavedSettings
                                                            | ImGuiWindowFlags_NoScrollbar);
    const tile_build_list& list = tile_build_rows(w, reg, ui, tile_id);
    const entity_id actor  = viewing_seat(w);
    const float     line_h = ImGui::GetTextLineHeight();
    ImDrawList*     dl     = ImGui::GetWindowDrawList();

    // ── The heading: the title, then the construction ledger's door at the row's end ──
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Build here");
    {
        bool building_underway = false;
        if (const std::vector<entity_id>* mine = assets_of(w, actor); mine != nullptr)
            for (entity_id bid : *mine)
                if (const auto bit = w.buildings.find(bid);
                    bit != w.buildings.end() && bit->second.ticks_remaining > 0)
                { building_underway = true; break; }
        const bool  any    = !list.rows.empty();
        const bool  primed = any && !building_underway;
        const float door   = line_h + ui::px(4.0f);
        ImGui::SameLine(std::max(0.0f, ImGui::GetWindowContentRegionMax().x - door));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        if (primed)
            dl->AddRect({cp.x - ui::px(1.0f), cp.y - ui::px(1.0f)},
                        {cp.x + door + ui::px(1.0f), cp.y + door + ui::px(1.0f)}, palette::selection, 3.0f, 0, 2.0f);
        // Published for the checks that press the door (construction_controls): the
        // retired Construct press's slot, absent when nothing is placeable here.
        ui.construction_ui.construct_x = any ? cp.x + door * 0.5f : -1.0f;
        ui.construction_ui.construct_y = any ? cp.y + door * 0.5f : -1.0f;
        if (tile_icon_button("##act_construct", {door, door}, /*enabled=*/true,
                             primed ? "Open the construction ledger - nothing under way"
                                    : "Open the construction ledger",
                             icons::ledger))
        {
            // A DOOR onto the one construction element, not a toggle: its active state
            // is not visible on the card.
            close_all_panels(ui);
            ui.show_construction_panel = true;
            ui.construction.panel_view = 0;
        }
    }

    // BUILD A ROAD (Ben, 2026-11-25: "For tiles with no roads, let's add a 'Build a Road'
    // button that opens the construction menu on roads"): on the player's own land with no
    // road, a door onto the ledger "scrolled to the bottom", where the Road fold stands.
    // A road is laid outward from a roaded tile (LOGISTICS.md), so the fold is where the
    // player reads how to reach this tile; the press itself lays nothing.
    if (const auto tit = w.tiles.find(tile_id);
        tit != w.tiles.end() && !is_water(tit->second.substrate) && !tile_has_road(tit->second))
        if (const auto nit = w.tile_to_nation.find(tile_id); nit != w.tile_to_nation.end() && nit->second == actor)
        {
            if (ImGui::Button("Build a Road", {-FLT_MIN, 0.0f}))
            {
                close_all_panels(ui);
                ui.show_construction_panel      = true;
                ui.construction.panel_view      = 0;
                ui.construction.scroll_to_roads = 3;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("No road reaches this tile. Open the construction ledger at its roads.\n"
                                  "A road is laid out from a tile that has one, toward its neighbour.");
        }

    // FOUND A MARKET (BL-1841): on a tile carrying a population centre.
    draw_found_market_press(w, ui, tile_id);

    // THE SEARCH BOX (Ben, 2026-11-25: "let's put a search box at the top"): narrows the
    // rows to names holding the text, any case. It filters the view only.
    char* const search = ui.construction.build_here_search;
    if (!list.rows.empty())
    {
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##build_here_search", "Search buildings", search,
                                 sizeof ui.construction.build_here_search);
    }
    const auto lower = [](std::string t) {
        for (char& ch : t)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return t;
    };
    const std::string needle = lower(search);
    const auto matches = [&](const tile_build_row& r) {
        return needle.empty() || lower(r.option.name).find(needle) != std::string::npos;
    };

    if (list.rows.empty())
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", list.refusal.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        return;
    }

    // ── The rows: glyph, name, Owned, makes, Net, the Construct press ──
    const ImGuiStyle& style = ImGui::GetStyle();
    const float press = line_h + ui::px(2.0f);
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Sortable
                                    | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit
                                    | ImGuiTableFlags_NoPadInnerX | ImGuiTableFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {construction_grid::pad, style.CellPadding.y});
    if (!ImGui::BeginTable("##build_here", 6, flags, {0.0f, ImGui::GetContentRegionAvail().y}))
    {
        ImGui::PopStyleVar();
        ImGui::EndChild();
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    // A small gap between glyph and name (Ben, 2026-12-03), as in the tile table.
    ImGui::TableSetupColumn("##glyph", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort,
                            construction_grid::glyph + ui::px(4.0f));
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f, 0);
    ImGui::TableSetupColumn("Owned", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending,
                            ImGui::CalcTextSize("Owned").x + ui::px(24.0f), 1); // room for the sort arrow
    ImGui::TableSetupColumn("##makes", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort,
                            construction_grid::makes);
    ImGui::TableSetupColumn("Net", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultSort
                                 | ImGuiTableColumnFlags_PreferSortDescending,
                            construction_grid::bar + ui::px(12.0f), 2);
    // "-" and "+" side by side (Ben, 2026-11-25: "let's show a '-' and a '+' side by side,
    // rather than the construct glyph").
    const float pair_gap = ui::px(2.0f);
    ImGui::TableSetupColumn("##press", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort,
                            2.0f * press + pair_gap);
    chrome::headers_row();

    // THE ORDER: the header's sort, ties to the option order. Net puts unpriced rows
    // last whichever way it runs, so a dash never reads as the best (or worst) figure.
    std::vector<int> order;
    order.reserve(list.rows.size());
    for (std::size_t i = 0; i < list.rows.size(); ++i)
        if (matches(list.rows[i]))
            order.push_back(static_cast<int>(i));
    int  sort_col  = 2;
    bool sort_desc = true;
    if (const ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs(); ss != nullptr && ss->SpecsCount > 0)
    {
        sort_col  = static_cast<int>(ss->Specs[0].ColumnUserID);
        sort_desc = ss->Specs[0].SortDirection == ImGuiSortDirection_Descending;
    }
    std::stable_sort(order.begin(), order.end(), [&](int ia, int ib) {
        const tile_build_row& a = list.rows[static_cast<std::size_t>(ia)];
        const tile_build_row& b = list.rows[static_cast<std::size_t>(ib)];
        switch (sort_col)
        {
        case 0:
            return sort_desc ? b.option.name < a.option.name : a.option.name < b.option.name;
        case 1:
            return sort_desc ? a.owned > b.owned : a.owned < b.owned;
        default:
        {
            const bool pa = a.earns && a.priced, pb = b.earns && b.priced;
            if (pa != pb)
                return pa; // a figure before a dash, either way
            if (!pa)
                return false;
            return sort_desc ? a.net > b.net : a.net < b.net;
        }
        }
    });

    const float balance = purse_room_of(w, actor);
    if (order.empty())
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("No building here matches \"%s\".", search);
    }
    for (const int oi : order)
    {
        const tile_build_row& r = list.rows[static_cast<std::size_t>(oi)];
        const site_option&    o = r.option;
        const recipe* rc = (o.type == building_type::processing_facility) ? reg.get_recipe(o.recipe) : nullptr;
        const resource_type ident = rc != nullptr ? primary_output_resource(*rc) : o.target;
        const bool makes = o.type == building_type::extraction_site || rc != nullptr;

        ImGui::TableNextRow(ImGuiTableRowFlags_None, press);
        ImGui::PushID(oi);
        // The TABLE's draw list, not the column's: the table scrolls in a window of its
        // own, and a glyph drawn on the outer list escapes its clip and paints over the
        // search box as the rows scroll up beneath it.
        ImDrawList* const dl = ImGui::GetWindowDrawList();

        ImGui::TableSetColumnIndex(0);
        {
            const ImVec2 gp = ImGui::GetCursorScreenPos();
            const float  gr = construction_grid::glyph * 0.5f;
            icons::building(dl, {gp.x + gr, gp.y + press * 0.5f}, gr, o.type, ident, IM_COL32(190, 200, 210, 255));
            ImGui::Dummy({construction_grid::glyph, press});
        }

        // Text centred on the row, where the glyph and pip sit (Ben, 2026-12-03):
        // AlignTextToFramePadding centred it on a frame taller than the row.
        const auto centre_text = [&] { ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 0.5f * (press - line_h)); };
        ImGui::TableSetColumnIndex(1);
        centre_text();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", o.name.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s - %s", o.name.c_str(), o.category.c_str());

        ImGui::TableSetColumnIndex(2);
        centre_text();
        if (r.owned > 0)
            ImGui::Text("%d", r.owned);
        else
            ImGui::TextDisabled("0");
        if (ImGui::IsItemHovered())
        {
            if (r.owned_building > 0)
                ImGui::SetTooltip("Your nation holds %d of these: %d standing, %d under way.", r.owned,
                                  r.owned - r.owned_building, r.owned_building);
            else
                ImGui::SetTooltip("Your nation holds %d of these.", r.owned);
        }

        ImGui::TableSetColumnIndex(3);
        {
            const ImVec2 pp = ImGui::GetCursorScreenPos();
            if (makes)
                icons::resource(dl, {pp.x + construction_grid::makes * 0.5f, pp.y + press * 0.5f},
                                construction_grid::makes * 0.42f, ident);
            ImGui::Dummy({construction_grid::makes, press});
            if (makes && ImGui::IsItemHovered())
                ImGui::SetTooltip("Makes %s.", resource_name(ident));
        }

        ImGui::TableSetColumnIndex(4);
        centre_text();
        if (r.earns && r.priced)
        {
            const ImU32 ink = r.starved ? palette::site_no_logistics : value_colour(static_cast<double>(r.net));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ink), "%s",
                               fmt::signed_delta(static_cast<double>(r.net)).c_str());
        }
        else
            ImGui::TextDisabled("\xe2\x80\x94");
        if (ImGui::IsItemHovered())
        {
            if (!r.earns)
                ImGui::SetTooltip("It sells no good of its own, so it has no Net.");
            else if (!r.priced)
                ImGui::SetTooltip("No market prices it here yet, so there is no estimate.");
            else if (r.starved)
                ImGui::SetTooltip("Est. net %+d cr / mo is upkeep alone: short of %s, it would likely stand idle.",
                                  static_cast<int>(std::lround(r.net)), resource_name(r.short_of));
            else
                ImGui::SetTooltip("Est. net %+d cr / mo on this tile, at its Logistic Point cover - the "
                                  "Site Finder's figure.", static_cast<int>(std::lround(r.net)));
        }

        // ── The size presses: "-" one fewer of this kind here, "+" one more ──
        // (Ben, 2026-11-25). "-" cancels before it demolishes: the newest queued order,
        // then a site still building, and only then a standing building. "+" builds now,
        // or QUEUES behind the tile's site (PRODUCTION.md § The build queue).
        ImGui::TableSetColumnIndex(5);
        {
            std::string minus_tip;
            if (r.here_queued > 0)
                minus_tip = "Cancel the newest queued order here - its held cost is returned.";
            else if (r.here_building > 0)
                minus_tip = "Cancel the site under construction here.";
            else if (r.here > 0)
                minus_tip = "Demolish one of the " + std::to_string(r.here) + " here.";
            else
                minus_tip = "None of these stands or waits on this tile.";
            ImGui::BeginDisabled(r.here == 0);
            const bool minus = ImGui::Button("-##row_minus", {press, press});
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", minus_tip.c_str());
            if (minus && r.here > 0)
            {
                ui.construction.pending_reduce_tile   = tile_id;
                ui.construction.pending_reduce_type   = o.type;
                ui.construction.pending_reduce_target = o.target;
                ui.construction.pending_reduce_recipe = o.recipe;
                ui.construction.last_message.clear();
            }
            ImGui::SameLine(0.0f, pair_gap);

            const bool can_plus = r.can_add && r.affordable;
            std::string tip;
            if (!r.can_add)
                tip = "No more of these here: " + r.add_refusal;
            else if (r.affordable)
            {
                tip = (list.queueing ? "Queue here: " : "Construct here: ")
                    + fmt::credits(static_cast<double>(r.capex));
                const auto& mats = reg.resource_build_cost_for(o.type, o.target, o.recipe);
                for (std::size_t m = 0; m < resource_count; ++m)
                {
                    if (!(mats[m] > 0.0f))
                        continue;
                    char qty[64];
                    std::snprintf(qty, sizeof qty, "\n%.0f %s", static_cast<double>(mats[m]),
                                  resource_name(static_cast<resource_type>(m)));
                    tip += qty;
                }
                if (list.queueing)
                    tip += "\nA site is building here: this waits, and starts when the tile is free."
                           "\nIts flat cost leaves the treasury now and returns if you cancel.";
            }
            else
                tip = "Can't afford it: it costs " + fmt::credits(static_cast<double>(r.capex))
                    + " and the treasury holds " + fmt::credits(static_cast<double>(balance)) + ".";
            ImGui::BeginDisabled(!can_plus);
            const bool plus = ImGui::Button("+##row_plus", {press, press});
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", tip.c_str());
            if (plus && can_plus)
            {
                // The map press's path: app::render runs construct_or_queue_nation, the
                // Build door with its own treasury test, queueing behind a busy site.
                ui.construction.pending_tile   = tile_id;
                ui.construction.pending_type   = o.type;
                ui.construction.pending_target = o.target;
                ui.construction.pending_recipe = o.recipe;
                ui.construction.pending_keeps_tile = true; // the tile card stays up
                ui.construction.last_message.clear();
            }
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void draw_tile_selection(world& w, const recipe_registry& reg, const economy_report& report,
                         ui_state& ui, entity_id tile_id, entity_id expanded)
{
    const auto tit = w.tiles.find(tile_id);
    if (tit == w.tiles.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }
    if (expanded != null_entity)
    {
        const auto bit = w.buildings.find(expanded);
        if (bit == w.buildings.end() || bit->second.tile != tile_id)
            expanded = null_entity;
    }
    const tile_component& tile  = tit->second;
    // BL-785: water selects through this same element; the province column
    // forks on it (owner / domain), the others are shared.
    const bool            water = is_water(tile.substrate);
    const ImGuiStyle&     style = ImGui::GetStyle();
    ImDrawList*           dl    = ImGui::GetWindowDrawList();
    const float           avail = ImGui::GetContentRegionAvail().x;
    const bool            god   = ui.spectating && ui.god_view;

    // EQUAL THIRDS (Ben, 2026-11-24: "split the width into 3 sections instead of two"):
    // Province, Tile, Build here. The zoomed-ground preview that was the first column is
    // the LOCATOR now, in the bottom-left tile (Ben, 2026-11-20; draw_selection_locator).
    const float total_h  = ImGui::GetContentRegionAvail().y;
    const float spacing  = style.ItemSpacing.x;
    const float left_w   = 0.0f;
    const float third    = std::max(ui::px(120.0f), std::floor((avail - 2.0f * spacing) / 3.0f));
    const float prov_w   = third;
    // BL-1852 (SELECTION.md § The building element's layout, Ben 2026-12-08): an expanded
    // building's actions are a SLIM RAIL of three square-ish cells, and its card takes the
    // width the 2x3 grid held.
    const float rail_w   = std::clamp(std::floor((total_h - 2.0f * style.ItemSpacing.y) / 3.0f),
                                      ui::px(40.0f), ui::px(84.0f));
    const float tile_w   = expanded != null_entity
                               ? std::max(ui::px(120.0f), avail - prov_w - rail_w - 2.0f * spacing)
                               : third;
    const float right_w  = expanded != null_entity
                               ? rail_w
                               : std::max(ui::px(120.0f), avail - prov_w - tile_w - 2.0f * spacing);

    ui.tile_card.drawn    = true;
    ui.tile_card.tile     = tile_id;
    ui.tile_card.expanded = expanded;
    ui.tile_card.preview_w  = left_w;
    ui.tile_card.province_w = prov_w;
    ui.tile_card.tile_w     = tile_w;
    ui.tile_card.actions_w  = right_w;
    ui.tile_card.height     = total_h;

    (void)dl;

    // ── 1. Province ──
    if (water)
        draw_water_facts_column(w, tile_id, tile, prov_w, total_h);
    else
        draw_province_card(w, reg, report, ui, tile_id, prov_w, total_h);
    ImGui::SameLine();

    // ── 3. Tile: its buildings, or one of them expanded ──
    {
        ImGui::BeginChild("##tile_card", {tile_w, total_h}, true, ImGuiWindowFlags_NoSavedSettings);
        // BL-1603: this element has no header row, so the band's pin toggle ends
        // the tile column's heading row instead (pinned_panel.cpp draw_pin_toggle).
        ui.pinned.header_anchor_x = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        // The window's own padding, never GetWindowContentRegionMin: that rect moves with the
        // scroll, so the pin rose as the building list scrolled (Ben's playtest, 2026-11-25).
        ui.pinned.header_anchor_y = ImGui::GetWindowPos().y + ImGui::GetStyle().WindowPadding.y;
        const std::vector<production_stack> stacks = tile_stacks(w, tile_id, god);
        if (expanded != null_entity)
        {
            draw_expanded_building_card(w, reg, report, ui, tile_id, expanded, stacks);
            ui.tile_card.card_scroll_max = ImGui::GetScrollMaxY();
        }
        else
        {
            // The title is the word alone (Ben, 2026-11-22): the grid position was a
            // row the player never reads, and the canvas already marks the tile.
            const chrome::title_line tl = chrome::card_title("Tile", palette::selection); // BL-1781
            // Road tier (BL-184): the canvas draws the three tiers by weight
            // alone, with no key, so the card names the tier at the moment of
            // interest. Moved here from the retired header row.
            // BL-1340: a road is an EDGE, so the card names the best tier meeting at the
            // tile. ONE-LINE ADAPTATION ONLY — the road ladder’s build rows (and a per-side
            // reading of this card) belong to the lane that owns this file.
            if (const char* tier = road_tier_name(max_road_tier(tile)))
            {
                chrome::same_line(tl);
                ImGui::TextDisabled("\xc2\xb7 %s", tier);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Road tier: Track (thin) - Road - Highway (thick, bright).\n"
                                      "A better road moves goods across this tile faster.");
            }
            ImGui::Separator();
            draw_tile_logistics(w, reg, report, ui, tile_id, god);
            ImGui::Separator();
            draw_tile_building_grid(w, reg, report, ui, stacks);
        }
        ImGui::EndChild();
    }
    ImGui::SameLine();

    // ── 4. Actions: the building's while one is expanded, the tile's otherwise ──
    if (expanded != null_entity)
    {
        draw_building_actions(w, reg, ui, expanded, right_w, total_h);
        return;
    }
    draw_tile_build_here(w, reg, ui, tile_id, right_w, total_h);
}





} // namespace

/// The DEPOSIT card (BL-671). The Resource lens's structure is every tile on the
/// body carrying the selected good, so that is what this counts and that is what
/// it is about: not one tile's richness, but the whole showing.
///
/// Deliberately thin, and every figure derived. A deposit has no ledger of its
/// own and no actions — you cannot dig a region, you site a building on one tile
/// of it — so the card's job is to say how much is here and hand the player to
/// the Market ledger, which the press has already opened on Prices.
void draw_deposit_selection(const world& w, ui_state& ui)
{
    const int ri = ui.selected_deposit_resource;
    if (ri < 0 || static_cast<std::size_t>(ri) >= resource_count)
        return;
    const auto rt = static_cast<resource_type>(ri);
    const resource_presentation& rp = presentation_of(rt);

    chrome::card_kind(chrome::card_title(rp.name, rp.colour), "Deposit"); // BL-1781
    ImGui::Separator();

    // Counted over the ACTIVE BODY only, because that is the region the lens drew
    // and the selection grain follows the drawing. A body-spanning total would be
    // a different claim from the one the player just clicked on.
    int   tiles = 0;
    float total = 0.0f;
    float best  = 0.0f;
    // BL-1610: only prospected ground draws a deposit, so only it is counted.
    const prospect_view pv = prospect_view_of(w, ui.active_body, ui.spectating && ui.god_view);
    for (const auto& [id, tile] : w.tiles)
    {
        if (tile.body != ui.active_body || !pv.readable(tile.grid_x, tile.grid_y))
            continue;
        const float d = tile.resource_deposit[static_cast<std::size_t>(ri)];
        if (d <= 0.0f)
            continue;
        ++tiles;
        total += d;
        best = std::max(best, d);
    }

    if (tiles == 0)
    {
        ImGui::TextDisabled("No %s on this body.", rp.name);
        return;
    }

    ImGui::Text("%d tiles", tiles);
    ImGui::SameLine();
    ImGui::TextDisabled("carrying it on this body");
    ImGui::Text("Richest tile  %.2f", best);
    ImGui::Text("Total         %.2f", total);
    ImGui::Spacing();
    ImGui::TextDisabled("Prices for this good are open in the Market ledger.");
}

/// The PLATE card (BL-671, closing NR-697). Before this a plate press set its
/// channel and the band showed the PREVIOUS selection — a card asserting
/// something the player had not clicked, which is the exact failure NR-697
/// recorded.
///
/// Every figure comes from `ui.selected_plate_facts`, cached by the canvas at
/// press time; see that field for why it is a cache and not a lookup.
void draw_plate_selection(ui_state& ui)
{
    const ui_state::plate_summary& f = ui.selected_plate_facts;

    {
        char title[32]; // BL-1781: the card title and its kind (STYLE.md § 4)
        std::snprintf(title, sizeof title, "Plate %d", ui.selected_plate);
        chrome::card_kind(chrome::card_title(title, palette::selection),
                          f.oceanic ? "Oceanic" : "Continental");
    }
    ImGui::Separator();

    if (f.tiles == 0)
    {
        // A stagnant-lid body has one plate owning everything and no boundaries,
        // which is a legitimate answer rather than a degenerate one — but a plate
        // with no tiles means the report and the press disagree, so say that
        // instead of printing zeros as though they were measurements.
        ImGui::TextDisabled("No plate data for this body.");
        return;
    }

    ImGui::Text("%d tiles", f.tiles);
    ImGui::SameLine();
    ImGui::TextDisabled("on this body");

    // The boundary is the point of the lens — a plate interior is just a region,
    // but a boundary is where the mountains and the porphyry copper came from.
    if (f.convergent_tiles > 0 || f.divergent_tiles > 0)
    {
        // Two counts, never summed. A tile at a junction between a closing pair
        // and an opening pair sits on BOTH masks, so a single "boundary" number
        // would double-count it — and the two say different things anyway: a
        // collision is where the mountains and the porphyry copper came from, a
        // rift is where the crust thinned and the basins opened.
        if (f.convergent_tiles > 0)
            ImGui::Text("%d on a collision boundary", f.convergent_tiles);
        if (f.divergent_tiles > 0)
            ImGui::Text("%d on a rift", f.divergent_tiles);
    }
    else
        ImGui::TextDisabled("Interior plate - no classified boundary.");

    ImGui::Text("Drift  %+.2f, %+.2f", f.drift_col, f.drift_row);
    ImGui::SameLine();
    ImGui::TextDisabled("cols, rows per epoch");

    ImGui::Spacing();
    ImGui::TextDisabled("Its tectonic record is open in the History ledger.");
}

// THE FRONT ELEMENT (BL-1427; SELECTION.md § The front element, MILITARY.md
// § Fronts): what a press on a front line opens. A header naming the neighbour in
// the stance colour, the span's length and the stance; then the assigned units —
// a row is the door to that unit's card — and, on the right, the order: Hold and
// Push, the active one lit. Push is open only toward a neighbour the nation is
// hostile to, and says so when it is not. Returns false when the selected key no
// longer names a front (the border moved), having cleared the selection.
bool draw_front_selection(const world& w, ui_state& ui)
{
    const entity_id   nation = ui.selected_front_nation;
    const front_view* fv     = front_by_key(w, nation, ui.selected_front_key);
    if (fv == nullptr)
    {
        ui.clear_front_selection();
        return false;
    }
    const front_view  view   = *fv; // a copy: the cache may be re-filled below
    const bool        own    = is_player_side(w, nation);
    const front_stance st    = stance_toward(w, nation, view.f.neighbour);
    const ImU32       st_col = front_stance_colour(st);
    const ImGuiStyle& style  = ImGui::GetStyle();

    // ── Header: Front · Neighbour ·  N tiles · Stance ──
    {
        const chrome::title_line tl = chrome::card_title("Front", palette::selection); // BL-1781
        chrome::same_line(tl);
        const char* nb = actor_name(w, view.f.neighbour);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(st_col), "%s",
                           (nb != nullptr && nb[0] != '\0') ? nb : "\xe2\x80\x94");
        ImGui::SameLine();
        ImGui::TextDisabled("%d tiles \xc2\xb7 %s", static_cast<int>(view.f.span.size()),
                            front_stance_name(st));
        if (view.label.find('(') != std::string::npos)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("\xc2\xb7 %s", view.label.substr(view.label.find('(')).c_str());
        }
    }
    ImGui::Separator();

    const float avail   = ImGui::GetContentRegionAvail().x;
    const float total_h = ImGui::GetContentRegionAvail().y;
    const float right_w = avail * 0.25f;
    const float left_w  = std::max(ui::px(80.0f), avail - right_w - style.ItemSpacing.x);

    // ── Left: the assigned units, one row each ──
    const std::vector<entity_id> units = front_units(w, nation, view.f.key);
    ImGui::BeginChild("##front_units", {left_w, total_h}, false, ImGuiWindowFlags_NoSavedSettings);
    {
        char head[48]; // BL-1781: a field label
        std::snprintf(head, sizeof head, "Assigned units (%d)", static_cast<int>(units.size()));
        chrome::label(head);
    }
    if (units.empty())
    {
        ImGui::TextDisabled("None. Assign units from a unit's card or a unit group.");
    }
    else
    {
        const ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY
                                 | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
        if (ImGui::BeginTable("##front_unit_rows", 3, tf, {0.0f, 0.0f}))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Unit",      ImGuiTableColumnFlags_None, 2.0f);
            ImGui::TableSetupColumn("Fights as", ImGuiTableColumnFlags_None, 1.4f);
            ImGui::TableSetupColumn("Strength",  ImGuiTableColumnFlags_None, 1.2f);
            chrome::headers_row();
            entity_id open = null_entity;
            for (const entity_id uid : units)
            {
                const unit_component& u = w.units.at(uid);
                ImGui::PushID(static_cast<int>(uid));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                if (ImGui::Selectable(unit_roster_display_name(u.type).c_str(), false,
                                      ImGuiSelectableFlags_SpanAllColumns))
                    open = uid;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Open this unit's card");
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(land_class_display_name(unit_land_class(u)));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d / %d", u.count, unit_establishment(u));
                ImGui::PopID();
            }
            ImGui::EndTable();
            if (open != null_entity)
            {
                ui.clear_front_selection();
                ui.selected_entity      = open;
                ui.selection_unit_group = false;
                ui.selection_unit_page  = 0;
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // ── Right: the order, Hold / Push ──
    ImGui::BeginChild("##front_order", {right_w, total_h}, false,
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
    {
        const front_order cur  = front_order_of(w, nation, view.f.key);
        const bool        open = front_push_open(w, nation, view.f.neighbour);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Order");
        const float bw = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
        const float bh = ImGui::GetFrameHeight() * 1.6f;

        // A toggle pair: the active order is lit. Pressing an active Push undoes
        // it (back to hold, the default); an active Hold has nothing beneath it.
        auto order_button = [&](const char* label, bool active, bool enabled, const char* tip) {
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(st_col));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
            }
            ImGui::BeginDisabled(!enabled);
            const bool pressed = ImGui::Button(label, {bw, bh});
            ImGui::EndDisabled();
            if (active)
                ImGui::PopStyleColor(2);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", tip);
            return pressed && enabled;
        };

        const bool holding = cur == front_order::hold;
        if (order_button("Hold##front_hold", holding, own,
                         holding ? "Holding - the units keep their slots along the span"
                                 : "Hold - stand on the span"))
        {
            if (!holding)
            {
                ui.pending_front_order_tile  = view.f.key;
                ui.pending_front_order_value = 0;
            }
        }
        ImGui::SameLine();
        const bool pushing = cur == front_order::push;
        // A declaration of war makes BOTH sides hostile (Ben, 2026-11-09; RELATIONS.md
        // § 7), so a nation declared on may push at once. Answering adds goals, not the
        // right to fight: an unanswered war still offers the free answer here.
        const war_record* war = own ? war_between(w, nation, view.f.neighbour) : nullptr;
        const bool unanswered = war != nullptr && war->defender == nation && !war->answered;
        if (order_button("Push##front_push", pushing, own && (open || pushing),
                         pushing ? "Pushing - press to hold instead"
                         : open  ? "Push - march into the neighbour's weakest province"
                                 : "Not hostile - a front can only hold toward this neighbour"))
        {
            ui.pending_front_order_tile  = view.f.key;
            ui.pending_front_order_value = pushing ? 0 : 1;
        }
        if (!open && !pushing)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "Not hostile");
        else
        {
            ImGui::TextDisabled(pushing ? "Pushing" : "Holding");
            // BL-1707 (MILITARY.md § Fronts, "A push stops where supply stops"): per unit,
            // never a halt on the front - said once on hover, where the push is ordered.
            if (pushing && ImGui::IsItemHovered())
                ImGui::SetTooltip("Each unit pushes only onto ground it would be fed on; a unit with none ahead holds until you move it.");
        }
        if (unanswered)
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "War unanswered");
            if (ImGui::Button("Answer##front_answer", {ImGui::GetContentRegionAvail().x, 0.0f}))
                open_declaration(w, ui, view.f.neighbour);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Name goals among their provinces. Answering is free; without goals you can win back ground but take none at a peace.");
        }
    }
    ImGui::EndChild();
    return true;
}

// --- The market element (BL-1694; SELECTION.md § The market element) ---------
// Ben's 2026-11-19 playtest: "Selecting a market ... should show more information
// about the market, rather than just having Go to and Trades." Markets are the
// sanctioned public channel, so every figure here is public; the activity fog still
// gates the goods (an unknown body's market shows none).

namespace {

struct market_catchment
{
    int       centres = 0;
    long long people  = 0; ///< Thousands, as population_centre_component counts them.
};

/// The population centres whose tile clears to @p mid (`market_for_tile`), razed
/// centres skipped. Cached against the econ tick: it moves only when the world does.
market_catchment read_market_catchment(const world& w, entity_id mid)
{
    static entity_id        c_mid  = null_entity;
    static int              c_tick = -1;
    static std::size_t      c_n    = 0;
    static market_catchment c{};
    if (mid == c_mid && w.current_econ_tick == c_tick && w.population_centres.size() == c_n)
        return c;
    market_catchment out;
    for (const auto& [cid, pc] : w.population_centres)
    {
        if (pc.razed)
            continue;
        const auto t = w.population_centre_tile.find(cid);
        if (t == w.population_centre_tile.end() || market_for_tile(w, t->second) != mid)
            continue;
        ++out.centres;
        out.people += pc.population;
    }
    c_mid = mid; c_tick = w.current_econ_tick; c_n = w.population_centres.size(); c = out;
    return out;
}

/// A small filled triangle, up or down, or a short dash when flat — the price's move
/// since the previous month. Drawn, not a font glyph, so it never falls back to '?'.
void draw_trend_mark(int dir)
{
    const float  h  = ImGui::GetTextLineHeight();
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const ImVec2 c  = { p.x + h * 0.5f, p.y + h * 0.5f };
    const float  r  = h * 0.28f;
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    if (dir > 0)
        dl->AddTriangleFilled({ c.x, c.y - r }, { c.x + r, c.y + r * 0.8f }, { c.x - r, c.y + r * 0.8f },
                              value_colour(1.0));
    else if (dir < 0)
        dl->AddTriangleFilled({ c.x - r, c.y - r * 0.8f }, { c.x + r, c.y - r * 0.8f }, { c.x, c.y + r },
                              value_colour(-1.0));
    else
        dl->AddLine({ c.x - r, c.y }, { c.x + r, c.y }, IM_COL32(150, 155, 165, 255), 1.5f);
    ImGui::Dummy({ h, h });
}

/// A text-height colour pip, then SameLine (entity_summary.cpp's swatch idiom).
void draw_swatch(ImU32 colour)
{
    const float  sw = ImGui::GetTextLineHeight();
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, { p.x + sw, p.y + sw }, colour);
    ImGui::Dummy({ sw, sw });
    ImGui::SameLine();
}

void draw_market_selection_body(const world& w, ui_state& ui, entity_id mid)
{
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end())
        return;
    const market_component& mk = mit->second;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4 accent = ImGui::ColorConvertU32ToFloat4(palette::selection);

    const float avail   = ImGui::GetContentRegionAvail().x;
    const float goods_w = (avail - style.ItemSpacing.x) * 0.58f;

    // ── Left: the goods it moves, by volume ──
    ImGui::BeginChild("##mkt_goods", { goods_w, 0.0f }, false, ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextColored(accent, "Top goods");
    const activity_vis av = body_activity_visibility_for(w, viewing_seat(w), mk.body, w.current_day_tick);
    if (av == activity_vis::unknown)
        ImGui::TextDisabled("Outside your trade network - no market data.");
    else
    {
        if (av == activity_vis::known_stale)
            ImGui::TextDisabled("Route gone cold - last market read is stale.");
        std::vector<std::size_t> order;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (mk.supply[r] + mk.demand[r] > 0.0f)
                order.push_back(r);
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return mk.supply[a] + mk.demand[a] > mk.supply[b] + mk.demand[b];
        });
        if (order.size() > 6)
            order.resize(6);
        const std::array<resource_plot_series, resource_count>* hist = nullptr;
        if (g_market_history != nullptr)
            if (const auto h = g_market_history->find(mid); h != g_market_history->end())
                hist = &h->second;
        if (order.empty())
            ImGui::TextDisabled("Nothing traded here yet.");
        else if (ImGui::BeginTable("##mkt_goods_tbl", 4,
                                   ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Good",    ImGuiTableColumnFlags_WidthStretch, 2.2f);
            ImGui::TableSetupColumn("Volume",  ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Price",   ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("vs base", ImGuiTableColumnFlags_WidthStretch, 1.3f);
            chrome::headers_row();
            for (const std::size_t r : order)
            {
                const resource_presentation& rp = presentation_of(static_cast<resource_type>(r));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                draw_swatch(rp.colour);
                ImGui::TextUnformatted(rp.name);
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.0f", mk.supply[r] + mk.demand[r]);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Supply %.1f, demand %.1f at the last clear", mk.supply[r], mk.demand[r]);
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%.2f", mk.price[r]);
                ImGui::TableSetColumnIndex(3);
                const float base = mk.base_price[r];
                const float pct  = base > 0.0f ? (mk.price[r] / base - 1.0f) * 100.0f : 0.0f;
                int dir = 0;
                if (hist != nullptr)
                {
                    const std::vector<float>& ps = (*hist)[r].price;
                    if (ps.size() >= 2)
                    {
                        const float prev = ps[ps.size() - 2], now = ps.back();
                        const float tol  = std::max(1e-4f, std::fabs(prev) * 0.005f);
                        dir = now > prev + tol ? 1 : (now < prev - tol ? -1 : 0);
                    }
                }
                draw_trend_mark(dir);
                ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(value_colour(static_cast<double>(pct))),
                                   "%+.0f%%", pct);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Price against its base of %.2f; the mark is its move since last month", base);
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // ── Right: what the market is, whom it serves, and the player's trades ──
    ImGui::BeginChild("##mkt_facts", { 0.0f, 0.0f }, false, ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(accent, "Market");
    {
        const auto bit = w.bodies.find(mk.body);
        const char* body_name = bit != w.bodies.end() ? bit->second.name.c_str() : "\xe2\x80\x94";
        entity_id holder = null_entity;
        if (mk.centre_tile != null_entity && w.tiles.count(mk.centre_tile))
            holder = province_holder_for(w, w.provinces.province_of(mk.centre_tile));
        const auto nit = w.nations.find(holder);
        ImGui::Text("On %s", body_name);
        if (nit != w.nations.end())
        {
            draw_swatch(palette::nation_colour(holder));
            ImGui::Text("Held by %s", nit->second.name.c_str());
        }
        else
            ImGui::TextDisabled("Held by no nation");
    }
    ImGui::Spacing();
    ImGui::TextColored(accent, "Catchment");
    {
        const market_catchment c = read_market_catchment(w, mid);
        if (c.centres == 0)
            ImGui::TextDisabled("No settlement clears here.");
        else
        {
            char people[32];
            if (c.people >= 1000)
                std::snprintf(people, sizeof people, "%.1fM", static_cast<double>(c.people) / 1000.0);
            else
                std::snprintf(people, sizeof people, "%lldk", c.people);
            ImGui::Text("%d %s, %s people", c.centres, c.centres == 1 ? "settlement" : "settlements", people);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The settlements whose goods clear at this market, and their people");
    }
    ImGui::Spacing();
    ImGui::TextColored(accent, "Your trades");
    {
        const entity_id me = viewing_seat(w);
        int n = 0;
        for (const standing_trade& t : w.trades)
            if (t.owner == me && (t.from_market == mid || t.to_market == mid))
                ++n;
        char lbl[48];
        if (n == 0)
            std::snprintf(lbl, sizeof lbl, "None touch it##mkt_trades");
        else
            std::snprintf(lbl, sizeof lbl, "%d %s it##mkt_trades", n, n == 1 ? "touches" : "touch");
        // The door onto the Market ledger's Trades tab, aimed at this market
        // (BL-1269: goods leave a market only by a trade).
        if (ImGui::Button(lbl))
        {
            close_all_panels(ui);
            ui.show_market_ledger  = true;
            ui.market_ledger_view  = 1; // Trades
            ui.market_ledger_focus = mid;
        }
        ImGui::SetItemTooltip("Open this market's trades in the Market ledger.");
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}


/// What the nation card reads off the world that moves only with the territory or
/// the econ tick: its land provinces, its settlements and their people, and the name
/// of its capital. Cached per nation against those two clocks.
struct nation_reading
{
    int         provinces   = 0;
    int         settlements = 0;
    long long   people      = 0; ///< Thousands, as population_centre_component counts them.
    std::string capital;         ///< The largest settlement in the capital's province, or "".
};

const nation_reading& read_nation(const world& w, entity_id nid)
{
    static entity_id     c_nid  = null_entity;
    static int           c_tick = -1;
    static std::uint64_t c_terr = ~std::uint64_t{0};
    static nation_reading c;
    if (nid == c_nid && c_tick == w.current_econ_tick && c_terr == w.territory_generation)
        return c;
    c = nation_reading{};
    c_nid = nid; c_tick = w.current_econ_tick; c_terr = w.territory_generation;

    const auto nit = w.nations.find(nid);
    if (nit == w.nations.end())
        return c;
    for (const province& pr : w.provinces.provinces)
        if (province_kind_of(w, pr.id) == province_kind::land && province_holder_for(w, pr.id) == nid)
            ++c.provinces;

    const uint32_t cap_prov = nit->second.capital_tile != null_entity
                                  ? w.provinces.province_of(nit->second.capital_tile) : 0u;
    entity_id best = null_entity;
    int       best_scale = -1, best_pop = -1;
    for (const auto& [cid, pc] : w.population_centres)
    {
        if (pc.razed)
            continue;
        const auto t = w.population_centre_tile.find(cid);
        if (t == w.population_centre_tile.end())
            continue;
        const auto tn = w.tile_to_nation.find(t->second);
        if (tn == w.tile_to_nation.end() || tn->second != nid)
            continue;
        ++c.settlements;
        c.people += pc.population;
        if (cap_prov != 0u && w.provinces.province_of(t->second) == cap_prov
            && (pc.scale > best_scale || (pc.scale == best_scale && pc.population > best_pop)
                || (pc.scale == best_scale && pc.population == best_pop && cid < best)))
        {
            best = cid; best_scale = pc.scale; best_pop = pc.population;
        }
    }
    if (best != null_entity)
        if (const auto nm = w.population_centre_name.find(best); nm != w.population_centre_name.end())
            c.capital = nm->second;
    return c;
}

/// "23.1M" / "640k" from a count in thousands.
std::string people_text(long long thousands)
{
    char buf[32];
    if (thousands >= 1000)
        std::snprintf(buf, sizeof buf, "%.1fM", static_cast<double>(thousands) / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%lldk", thousands);
    return buf;
}

/// A selected NATION (Ben, 2026-11-20; SELECTION.md § The nation element). Left: what
/// it is — capital, ground, people, GDP, army. Right: where it stands with the player
/// (a rival), or the player's own wars and fronts (the player's nation), and the door
/// onto the Diplomacy ledger. Public figures only for a rival: never its treasury, and
/// its army is not counted (DISCOVERY.md: a rival's internals are not the player's).
void draw_nation_selection_body(const world& w, const recipe_registry& reg, const economy_report& report,
                                ui_state& ui, entity_id nid)
{
    const auto nit = w.nations.find(nid);
    if (nit == w.nations.end())
        return;
    const nation_component& n  = nit->second;
    const entity_id         me = viewing_seat(w);
    const bool              own = (nid == me) || (ui.spectating && ui.god_view);
    const ImVec4            accent = ImGui::ColorConvertU32ToFloat4(palette::selection);
    const ImGuiStyle&       style  = ImGui::GetStyle();
    const float             avail  = ImGui::GetContentRegionAvail().x;
    const float             left_w = std::floor((avail - style.ItemSpacing.x) * 0.58f);
    const nation_reading&   r = read_nation(w, nid);

    refresh_nation_gdp(w, reg, report, ui);
    const auto gdp = ui.diplomacy.gdp_year.find(nid);

    ImGui::BeginChild("##nation_facts", {left_w, 0.0f}, false, ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(accent, "Nation");
    draw_swatch(palette::nation_colour(nid));
    if (!r.capital.empty())
    {
        const auto        ct   = w.tiles.find(n.capital_tile);
        const auto        bt   = ct != w.tiles.end() ? w.bodies.find(ct->second.body) : w.bodies.end();
        const std::string body = bt != w.bodies.end() ? bt->second.name : std::string();
        if (!body.empty())
            ImGui::Text("Capital %s, on %s", r.capital.c_str(), body.c_str());
        else
            ImGui::Text("Capital %s", r.capital.c_str());
    }
    else
        ImGui::TextDisabled("No capital stands.");
    ImGui::Text("%d %s, %d tiles", r.provinces, r.provinces == 1 ? "province" : "provinces",
                static_cast<int>(n.tiles.size()));
    ImGui::Text("%d %s, %s people", r.settlements, r.settlements == 1 ? "settlement" : "settlements",
                people_text(r.people).c_str());
    ImGui::Text("GDP %s a year", gdp == ui.diplomacy.gdp_year.end() ? "-" : fmt::credits(gdp->second).c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Last month's output of every building on its ground, at its market's price, for a year.");
    if (own)
    {
        int units = 0;
        long long men = 0;
        for (const auto& [uid, u] : w.units)
            if (u.owner == nid && u.count > 0) { ++units; men += unit_personnel(u); } // BL-1748: crews count
        ImGui::Text("Army %d %s, %lld men", units, units == 1 ? "unit" : "units", men);
        ImGui::Text("Treasury %s", fmt::credits(n.treasury).c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##nation_side", {0.0f, 0.0f}, false, ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(0.0f);
    if (nid != me)
    {
        ImGui::TextColored(accent, "Toward you");
        const char* stance = at_war(w, me, nid) ? "At war"
                           : truce_between(w, me, nid) ? "Truce"
                           : (is_hostile(w, me, nid) || is_hostile(w, nid, me)) ? "Hostile"
                           : are_friends(w, me, nid) ? "Friends" : "At peace";
        ImGui::TextUnformatted(stance);
        const sentiment_value v = sentiment_toward(w.sentiment, nid, me);
        ImGui::Text("Access %+.1f   Trust %+.1f   Alarm %+.1f",
                    static_cast<double>(v.access), static_cast<double>(v.trust), static_cast<double>(v.alarm));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("How this nation reads you. The Diplomacy ledger names each one's cause.");
        ImGui::Spacing();
        if (ImGui::Button("Open in Diplomacy##nation_dip"))
            navigate_diplomacy_to(w, ui, nid);
    }
    else
    {
        ImGui::TextColored(accent, "Your nation");
        int wars = 0;
        for (const auto& [oid, on] : w.nations)
            if (oid != nid && !on.ended && at_war(w, nid, oid))
                ++wars;
        const int fronts = static_cast<int>(current_fronts(w, nid).size());
        if (wars == 0)
            ImGui::TextUnformatted("At peace");
        else
            ImGui::Text("At war with %d %s", wars, wars == 1 ? "nation" : "nations");
        ImGui::Text("%d %s", fronts, fronts == 1 ? "front" : "fronts");
        ImGui::Spacing();
        if (ImGui::Button("Open Diplomacy##nation_dip"))
        {
            close_all_panels(ui);
            ui.show_diplomacy_ledger = true;
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

} // namespace

void set_selection_market_history(const market_plot_history* history)
{
    g_market_history = history;
}

// The locator (Ben, 2026-11-20; LAYOUT.md § Bottom strip): the zoomed map of the
// ground under the selection, in the bottom-left tile the width of a ledger. An open
// ledger covers it. It was the tile card's first column; it moved out so the band
// is wider and the corner the comms dock left is not empty.
namespace {

/// The tile the selection stands on, for the locator: a tile itself, a building's or
/// a unit's tile, a market's capital, a nation's capital. Null for a selection with no
/// one tile (a convoy, a deposit, a plate, a front).
entity_id locator_tile(const world& w, const ui_state& ui, entity_id sel)
{
    if (ui.selected_convoy != 0 || ui.has_deposit_selection() || ui.has_plate_selection()
        || ui.has_front_selection())
        return null_entity;
    if (sel == null_entity)
        return null_entity;
    if (w.tiles.count(sel))
        return sel;
    if (const auto b = w.buildings.find(sel); b != w.buildings.end())
        return b->second.tile;
    if (const auto u = w.units.find(sel); u != w.units.end())
        return u->second.position;
    if (const auto m = w.markets.find(sel); m != w.markets.end())
    {
        const entity_id pc = market_naming_centre(w, sel);
        if (const auto ct = w.population_centre_tile.find(pc); pc != null_entity && ct != w.population_centre_tile.end())
            return ct->second;
        return m->second.centre_tile;
    }
    if (const auto n = w.nations.find(sel); n != w.nations.end())
        return n->second.capital_tile;
    return null_entity;
}

} // namespace

void draw_selection_locator(world& w, ui_state& ui, ImVec2 origin, ImVec2 size)
{
    // A battle's card draws its own map and has already asked for the ground page;
    // the locator shows that same ground rather than asking for a second.
    entity_id tile = null_entity;
    if (ui.ground_neigh_req.valid)
        tile = ui.ground_neigh_req.tile;
    else
    {
        entity_id sel = ui.selected_entity;
        if (sel == null_entity || selection_kind_of(w, sel) == selection_kind::none)
        {
            const entity_id pn = viewing_nation(w); // the band's resting selection
            sel = pn != null_entity ? pn : viewing_seat(w);
        }
        tile = locator_tile(w, ui, sel);
    }

    ImGui::SetNextWindowPos(origin, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
                                     | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar
                                     | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoInputs
                                     | ImGuiWindowFlags_NoBringToFrontOnFocus
                                     | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::px(6.0f), ui::px(6.0f)});
    if (ImGui::Begin("##selection_locator", nullptr, flags))
    {
        ImDrawList*  dl = ImGui::GetWindowDrawList();
        const ImVec2 p  = ImGui::GetCursorScreenPos();
        const ImVec2 sz = ImGui::GetContentRegionAvail();
        const ImVec2 mx = {p.x + sz.x, p.y + sz.y};
        dl->AddRectFilled(p, mx, ui::style::well_alt, 3.0f); // BL-1781: an inset (STYLE.md § 3)
        if (tile != null_entity && w.tiles.count(tile))
        {
            if (!ui.ground_neigh_req.valid)
                request_neighbourhood_page(w, ui, tile, 2);
            draw_tile_neighbourhood(dl, w, tile, p, sz, /*radius=*/2, &ui.ground);
        }
        else if (!ui.ground_neigh_req.valid && w.stations.count(ui.selected_entity))
        {
            // BL-1810 (station 3D render): a station has no one tile; the locator stands it
            // up as a small turning model (SELECTION.md § The station element). A rival's is
            // the incognito model: outlines only.
            const entity_id me  = viewing_nation(w);
            const bool      own = me != null_entity && w.stations.at(ui.selected_entity).owner == me;
            dl->PushClipRect(p, mx, true);
            station_model_last() = draw_station_model(dl, w, ui.selected_entity, p, sz,
                                                      station_model_turn(ImGui::GetTime()), own);
            dl->PopClipRect();
        }
        else if (!ui.ground_neigh_req.valid && w.space_units.count(ui.selected_entity))
        {
            // BL-1825 (ship 3D models): a ship has no one tile either; the locator stands it
            // up as its model, turning slowly - a fleet as its first three ships in
            // formation, a ship's own card (opened from a fleet row) as that one ship.
            const bool      own_card = ui.fleet.ship_card != null_entity && w.space_units.count(ui.fleet.ship_card);
            const entity_id ship     = own_card ? ui.fleet.ship_card : ui.selected_entity;
            dl->PushClipRect(p, mx, true);
            ship_model_last() = draw_ship_locator_model(dl, w, ship, p, sz, station_model_turn(ImGui::GetTime()),
                                                        /*group=*/!own_card);
            dl->PopClipRect();
        }
        dl->AddRect(p, mx, ui::style::rule, 3.0f);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void draw_selection_content(world& w, const recipe_registry& reg,
                            const economy_report& report, ui_state& ui)
{
    // The building card's open-in-ledger button describes THIS frame. Cleared here,
    // at the dispatcher, so it reads absent for every selection that is not a
    // player-owned building — including the frames where no building card draws at
    // all. A probe left standing after its control is gone is a click into nothing.
    ui.construction_ui.open_ledger_x = -1.0f;
    ui.construction_ui.open_ledger_y = -1.0f;
    ui.construction_ui.construct_x   = -1.0f;
    ui.construction_ui.construct_y   = -1.0f;

    // Same rule for two more per-frame writes. The neighbourhood-page request
    // (BL-1241) is re-raised by the two views that draw the zoomed ground (the
    // tile card, the battle card) every frame they draw; dropped here, so a
    // selection that draws neither stops the ground layer baking a stale
    // region. The tile card's verify readout (BL-1312) is refilled only by a
    // frame that draws the tile element.
    ui.ground_neigh_req.valid = false;
    ui.tile_card = {};
    sync_lander_pick(ui); // BL-1926: the landing-site pick leaves with its body
    ui.rocket.pad = {}; // BL-1925: refilled only by a frame that draws a Launchpad's card

    // BL-598 removed the PROVINCE branch that stood here. BL-511 gave a province
    // its own resolution ahead of `selection_kind_of` — it is not an entity, so
    // the kind resolution cannot see it — and BL-534 gave it its own body. Ben
    // dissolved that on 2026-08-24: the province is now a set of SECTIONS in the
    // tile element's accordion, resolved from the selected tile at the draw site,
    // so this dispatcher has one fewer thing to be. `ui_state::selected_province`
    // survives as a derived mirror the canvas outline reads; nothing here reads
    // it, which is the point — a card can no longer be routed by a stale id.
    //
    // BL-469: a BATTLE resolves before everything else, for the same structural
    // reason a province resolves before selection_kind_of — it is not an entity,
    // so the kind resolution cannot see it — and for one reason of its own: a
    // fight on the ground you are looking at is the most urgent thing that ground
    // has to say. It owns its whole card, so it returns rather than falling
    // through to the shared header.
    // A battle that has CONCLUDED is erased from `world::battles`, so a selection
    // can go stale between frames. `selected_battle` clears it and returns null,
    // and the element falls through to the ordinary resolution — the fallback is
    // a normal selection, never a blank card. Same shape as BL-511's "a province
    // id that no longer resolves clears itself here".
    if (ui.has_battle_selection() && selected_battle(w, ui) != nullptr)
    {
        draw_battle_selection(w, ui);
        return;
    }
    // BL-1506: a CONVOY, the same non-entity shape — its id in its own field. One that
    // has landed clears itself and falls through.
    if (ui.selected_convoy != 0 && draw_convoy_selection(w, ui))
        return;

    // BL-671: the two NON-ENTITY LENS REGIONS resolve next, for the same
    // structural reason the battle and the contract do — a deposit is a resource
    // index and a plate is a raster id, so neither travels in `selected_entity`
    // and `selection_kind_of` cannot see either. Each owns its whole card and
    // returns rather than falling through to the shared header.
    //
    // Both channels were WRITE-ONLY until this landed: the canvas set them and no
    // surface read them, so a press on a deposit or a plate left the band showing
    // whatever was selected before it (NR-697).
    if (ui.has_deposit_selection())
    {
        draw_deposit_selection(w, ui);
        return;
    }
    if (ui.has_plate_selection())
    {
        draw_plate_selection(ui);
        return;
    }
    // BL-1427: a FRONT, the same non-entity shape — (nation, key) in its own
    // fields. A key whose front has gone clears itself and falls through.
    if (ui.has_front_selection() && draw_front_selection(w, ui))
        return;

    const selection_kind kind = selection_kind_of(w, ui.selected_entity);

    // Nothing valid selected - draw nothing. (The band frame never lets this
    // happen: with no valid selection it substitutes the player corporation
    // before calling here, BL-266. This guard covers other callers only.)
    if (kind == selection_kind::none)
        return;

    // A selected TILE and a selected BUILDING are one element (BL-1312,
    // SELECTION.md § Multi-building tiles): a building draws its host tile's card
    // with its stack expanded. Both are dispatched before the shared header,
    // because the tile element draws none — its 'go to' is a no-op and the
    // canvas already shows the name (Ben, 2026-10-13). Every other kind keeps it.
    // BL-1450: an air WING owns its whole card (wing_card.hpp), header included.
    if (kind == selection_kind::wing && draw_wing_selection(w, reg, ui))
        return;
    // BL-1534: so does a SHIP (ship_card.hpp).
    if (kind == selection_kind::ship && draw_ship_selection(w, reg, ui))
        return;
    // BL-1792: a station draws the station element, where it is managed; BL-1793: a
    // rival's station or satellite, its incognito frame.
    if (kind == selection_kind::space_asset && draw_station_selection(w, reg, ui))
        return;
    // BL-1590: the player's own satellite draws the shared space-asset summary.
    if (kind == selection_kind::space_asset && draw_space_asset_selection(w, ui))
        return;
    // BL-1609: a space unit draws the shared space-unit summary and its orders.
    if (kind == selection_kind::space_unit && draw_space_unit_selection(w, ui))
        return;

    if (kind == selection_kind::tile)
    {
        draw_tile_selection(w, reg, report, ui, ui.selected_entity, null_entity);
        return;
    }
    if (kind == selection_kind::building)
    {
        const auto bit = w.buildings.find(ui.selected_entity);
        draw_tile_selection(w, reg, report, ui, bit->second.tile, ui.selected_entity);
        return;
    }

    // A press on a counter of SEVERAL units opens their group (Ben, 2026-10-27;
    // SELECTION.md § The unit group element). It draws its own header; one unit
    // on the tile falls through to that unit's card.
    std::vector<entity_id> unit_group;
    if (kind == selection_kind::unit)
    {
        // BL-1737 (SELECTION.md § The army group element): a shown army group, its
        // members re-derived from the world this frame.
        if (const std::vector<entity_id> army = sync_army_group_selection(w, ui); !army.empty())
        {
            draw_unit_group_selection(w, reg, ui, army, ui.selection_army_group);
            return;
        }
        // BL-1508: the dragged group, across tiles, when this unit is one of it.
        unit_group = std::find(ui.selected_units.begin(), ui.selected_units.end(), ui.selected_entity)
                         != ui.selected_units.end()
                         ? ui.selected_units : unit_group_of(w, ui.selected_entity);
        if (ui.selection_unit_group && unit_group.size() > 1)
        {
            draw_unit_group_selection(w, reg, ui, unit_group);
            return;
        }
    }

    // Frame-agnostic: this draws into whatever window the caller opened (the sticky
    // card, BL-195). Width comes from the live content region, not a fixed column —
    // so the same content renders in a card of any width. The header + per-kind
    // dispatch below is unchanged from the former fold-out Selection panel.
    const float       bar_w   = ImGui::GetContentRegionAvail().x;
    const float       frame_h = ImGui::GetFrameHeight();
    const ImGuiStyle& style   = ImGui::GetStyle();
    ImDrawList*       dl      = ImGui::GetWindowDrawList();

    // The entity the header's icon and 'go to' act on. BL-598 removed the
    // province's anchor-tile borrow here: a province is no longer a thing this
    // element can BE, so the header always acts on the selected entity.
    const entity_id head_id = ui.selected_entity;

    // ── Header: [icon] Name · type ............................. [>] [x] ──
    {
        const ImVec2 hc = ImGui::GetCursorScreenPos();
        const float  ir = frame_h * 0.40f;
        draw_selection_icon(w, dl, kind, head_id,
                            {hc.x + ir, hc.y + frame_h * 0.5f}, ir);
        ImGui::SetCursorScreenPos({hc.x + ir * 2.0f + style.ItemSpacing.x, hc.y});

        const char* title = selection_title(w, kind, ui.selected_entity);
        const char* sub   = selection_kind_name(kind); // the muted trailing KIND
        // BL-1781 (STYLE.md § 4): the title in the panel-title face, the kind in the
        // label face, both in capitals; the kind in `mute`, on the title's baseline.
        auto caps = [](const char* s) {
            std::string out(s);
            for (char& c : out)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        };
        const float title_y = ImGui::GetCursorPosY();
        ImGui::PushFont(font_title());
        const float title_px = ImGui::GetFontSize();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", caps(title).c_str());
        ImGui::PopFont();
        // Suppress the redundant type label when the title is already the kind name
        // (e.g. a tile titles as "Tile"), avoiding "Tile · Tile".
        if (std::strcmp(title, sub) != 0)
        {
            ImGui::SameLine();
            ImGui::PushFont(font_label());
            ImGui::SetCursorPosY(title_y + (title_px - ImGui::GetFontSize()) * 0.8f);
            ImGui::TextColored(ui::style::vec(ui::style::mute), "%s", caps(sub).c_str());
            ImGui::PopFont();
        }

        // Right-align the 'go to' button at the content region's right edge.
        // bar_w is the available content width (padding already excluded), so the
        // offset is measured from the content-left, no WindowPadding term needed.
        // No close button: the band is always open (BL-266).
        const float btn = frame_h;

        // A unit standing with others of its owner carries the way back to its
        // group (Ben, 2026-10-27), left of 'go to'.
        if (kind == selection_kind::unit && unit_group.size() > 1)
        {
            char back[32];
            std::snprintf(back, sizeof back, "< Group (%d)", static_cast<int>(unit_group.size()));
            const float back_w = ImGui::CalcTextSize(back).x + style.FramePadding.x * 2.0f;
            ImGui::SameLine(bar_w - btn - pin_header_reserve() - back_w); // BL-1695: clear of the pin
            if (ImGui::Button(back, {back_w, btn}))
                ui.selection_unit_group = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Back to the group of %d units", static_cast<int>(unit_group.size()));
        }

        ImGui::SameLine(bar_w - btn);
        if (ImGui::Button(">", {btn, btn}))
            focus_on_entity(w, ui, head_id);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Go to");
    }

    ImGui::Separator();

    // A selected unit takes the SAME 3-column band shape (this rework) rather
    // than the generic action|facts split — see draw_unit_selection_body.
    if (kind == selection_kind::unit)
    {
        draw_unit_selection_body(w, reg, ui);
        return;
    }
    // A selected market shows what the market IS (BL-1694; SELECTION.md § The market
    // element), not only its doors.
    if (kind == selection_kind::market)
    {
        draw_market_selection_body(w, ui, ui.selected_entity);
        return;
    }
    // A selected nation shows what it is and where it stands with the player
    // (Ben, 2026-11-20; SELECTION.md § The nation element).
    if (kind == selection_kind::nation)
    {
        draw_nation_selection_body(w, reg, report, ui, ui.selected_entity);
        return;
    }

    // BL-1926 (SELECTION.md § The body element): the survey section, then Launch Lander
    // beside it, then the facts. Unfolded, the order takes the facts' room for its price.
    if (kind == selection_kind::body)
    {
        clear_lander_rows(ui);
        if (lander_offered(w, ui.selected_entity))
        {
            const entity_id body = ui.selected_entity;
            const auto column = [&](const char* id, float width, auto&& draw) {
                ImGui::BeginChild(id, {width, 0.0f}, false, ImGuiWindowFlags_NoSavedSettings);
                ImGui::PushTextWrapPos(0.0f);
                draw();
                ImGui::PopTextWrapPos();
                ImGui::EndChild();
            };
            const float room = bar_w - style.ItemSpacing.x * 2.0f;
            column("##body_survey", room * 0.28f, [&] { draw_selection_action(w, reg, ui, kind); });
            ImGui::SameLine();
            column("##body_lander", room * 0.36f, [&] { draw_lander_orders(w, reg, ui, body); });
            ImGui::SameLine();
            column("##body_right", 0.0f, [&] {
                if (ui.fleet.found_armed)
                    draw_lander_price(w, reg, ui, body);
                else
                    draw_selection_facts(w, reg, report, ui, kind);
            });
            return;
        }
    }

    // ── Action (left, dominant) │ Facts (right, muted) ──
    const float content_w = bar_w;
    const float action_w  = (content_w - style.ItemSpacing.x) * 0.58f;

    // Two fill-height columns: action leads at a fixed split, facts to its right.
    // Container policy (LAYOUT.md): the Selection element wraps text rather than
    // clipping it, with vertical scroll as the overflow behaviour — so each column
    // wraps at its own width (PushTextWrapPos(0.0f) wraps at the current window's
    // right edge) and keeps its scrollbar instead of suppressing it.
    ImGui::BeginChild("##sel_action", {action_w, 0.0f}, false,
                      ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(0.0f);
    draw_selection_action(w, reg, ui, kind);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##sel_facts", {0.0f, 0.0f}, false,
                      ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushTextWrapPos(0.0f);
    draw_selection_facts(w, reg, report, ui, kind);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

namespace {

// --- What a build COSTS and what it GIVES (BL-1344) -------------------------
// Ben, playtest 2026-10-16: "change building tiles in construction to show the
// cost of building it in both resources and credits, and then the output resource
// or effect, rather than just the credits expected. And we should remove the
// 'payback' portion."

/// The MATERIALS a build draws, in the registry's own row — "12 Stone, 4 Timber",
/// "" where the type needs none. The credit figure beside it (`construction_capex`)
/// prices these at the local market on top of the flat build cost: the flat credits
/// leave the treasury at placement, and the materials are bought at the posted
/// price as each tick draws them (Ben, 2026-10-26: costs depend on market prices).
std::string build_material_line(const recipe_registry& reg, building_type type,
                                resource_type target, std::uint16_t recipe)
{
    const auto& row = reg.resource_build_cost_for(type, target, recipe);
    std::string out;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(row[r] > 0.0f))
            continue;
        if (!out.empty())
            out += ", ";
        char qty[24];
        std::snprintf(qty, sizeof qty, "%.0f ", static_cast<double>(row[r]));
        out += qty;
        out += resource_name(static_cast<resource_type>(r));
    }
    return out;
}

/// What the building will DO, in one phrase — the output good for a producer, the
/// effect for infrastructure that has none. The SAME vocabulary the built card's
/// `building_method_line` uses, in the future tense a candidate needs; a second set
/// of words for the same types is how a door and a card come to describe different
/// buildings.
std::string candidate_effect_line(const recipe_registry& reg, building_type type,
                                  resource_type target, std::uint16_t recipe_id)
{
    char buf[160];
    switch (type)
    {
        case building_type::extraction_site:
            return std::string("Makes ") + resource_name(target);
        case building_type::processing_facility:
        {
            const recipe* rc = reg.get_recipe(recipe_id);
            if (rc == nullptr)
                return "No method set";
            std::string outs;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(rc->outputs[r] > 0.0f))
                    continue;
                if (!outs.empty())
                    outs += ", ";
                outs += resource_name(static_cast<resource_type>(r));
            }
            return outs.empty() ? std::string("Makes nothing yet") : "Makes " + outs;
        }
        case building_type::port:
        case building_type::planetary_marketplace:
            return "Makes trade points for this market";
        case building_type::inland_logistics_hub:
            std::snprintf(buf, sizeof buf, "Cuts haul cost %.0f%% on routes through it",
                          static_cast<double>(reg.logistics_nodes().hub_discount * 100.0f));
            return buf;
        case building_type::launchpad:
            return "Launches rockets and spacecraft";
        case building_type::military_base:
            return "Musters units";
        case building_type::airbase:
            return "Bases air wings";
        case building_type::bunker: // BL-1426
            return "Its owner's defenders here gain defence and hardness";
        case building_type::orbital_defence_battery: // BL-1599
            return "Fires each day at hostile ships in this body's low orbit";
        case building_type::missile_silo: // BL-1643
            return "Fires long-range and nuclear missiles 90 tiles";
        case building_type::centre_works: // BL-1776
            return "Raises this tile's settlement one tier when it completes";
        case building_type::research_institute:
            return "Makes research points for its nation";
        case building_type::schooling:
            return "Adds to its nation's qualification score";
        case building_type::university:
            return "Makes research points and adds to its nation's qualification score";
        default:
            return building_type_name(type);
    }
}

/// --- How many of this already stand here, and how many more fit (BL-1341) ---
/// Ben, 2026-10-16: *"For multiple of the same building on one tile, it's not
/// clear how to build the second level."* Nothing refused him — the stack caps
/// permit 2-12 non-extraction buildings per tile and `richness / 50` extraction
/// sites per deposit — so this is an AFFORDANCE defect, not a rule one: the row
/// never said a second was allowed, nor that Build ADDS one rather than upgrading
/// the building already there. The road and rail rows beside it ARE upgrades in
/// place, so the two idioms sit together and must not read alike.
///
/// The numbers are the rules' own (`placement_rules`), never a guess, and the
/// wording keeps the two caps' different shapes: an extraction cap is PER DEPOSIT,
/// a non-extraction cap is AGGREGATE across every non-extraction type, so the room
/// left is shared with every other such row on the tile.
struct stack_room
{
    int  of_type = 0; ///< How many of THIS named thing already stand on the tile.
    int  here    = 0; ///< The occupancy the cap is measured against (aggregate when shared).
    int  cap     = 0; ///< That ceiling.
    bool shared = false; ///< The cap (and so the room left) is aggregate, not per type.
};

stack_room candidate_stack_room(const world& w, const recipe_registry& reg, entity_id tile_id,
                                const tile_component& tile, building_type type,
                                resource_type target, const std::string& row_name)
{
    stack_room out;
    out.shared  = (type != building_type::extraction_site);
    out.of_type = placement_rules::buildings_on_tile(w, tile_id, type, target);
    // A processing row is a RECIPE GROUP, not a type (BL-434), so counting the
    // type would tell an Alloy row that the Bloomery beside it is one of its own.
    // Count what the row actually offers: buildings the player would call by the
    // row's own name, which is what `building_group_name` answers.
    if (type == building_type::processing_facility)
    {
        out.of_type = 0;
        for (const auto& [bid, b] : w.buildings)
        {
            (void)bid;
            if (b.tile == tile_id && b.type == type && building_group_name(w, reg, b) == row_name)
                ++out.of_type;
        }
    }
    out.here    = out.shared ? placement_rules::non_extraction_buildings_on_tile(w, tile_id)
                             : out.of_type;
    out.cap     = placement_rules::stack_capacity(tile, type, target);
    return out;
}

/// The row's stack line. Present on EVERY valid row, because "you may add another"
/// is exactly as much news as "this tile is full".
///
/// The two caps are worded differently ON PURPOSE. An extraction cap is the
/// DEPOSIT's, and it is this type's alone. A non-extraction cap is the GROUND's,
/// and it is shared across every non-extraction building on the tile — so the
/// aggregate is said as slots used of slots available, never as a count of this
/// type, which would promise room that the row beside it can take.
std::string stack_room_line(const stack_room& sr)
{
    const int left = std::max(0, sr.cap - sr.here);
    char buf[200];
    // "Adds another", never "upgrades": a stacked build is one MORE building with
    // its own (decayed) output, not a tier. The road and rail rows below ARE
    // upgrades in place, and the two must not read alike.
    const char* add = (left > 0) ? " - Build adds another" : "";
    if (sr.shared)
    {
        if (sr.of_type > 0)
            std::snprintf(buf, sizeof buf, "%d here%s; %d of %d slots on this tile used",
                          sr.of_type, add, sr.here, sr.cap);
        else
            std::snprintf(buf, sizeof buf, "None here; %d of %d slots on this tile used",
                          sr.here, sr.cap);
        return buf;
    }
    if (sr.of_type > 0)
        std::snprintf(buf, sizeof buf, "%d here%s; this deposit supports %d", sr.of_type, add,
                      sr.cap);
    else
        std::snprintf(buf, sizeof buf, "None here; this deposit supports %d", sr.cap);
    return buf;
}

/// A refusal that NAMES WHAT FILLED THE TILE (BL-1341), where the shared
/// `placement_reason_text` can only say "No build slot free here" — it has no tile
/// and no counts. Everything else keeps the shared message verbatim.
std::string candidate_refusal(const world& w, entity_id tile_id,
                              const placement_rules::placement_result& pr, const stack_room& sr)
{
    char buf[200];
    if (pr.reason == placement_rules::placement_reason::slot_full)
    {
        if (sr.shared)
            std::snprintf(buf, sizeof buf,
                          "Full: this ground takes %d buildings of any kind, and %d stand here",
                          sr.cap, sr.here);
        else
            std::snprintf(buf, sizeof buf,
                          "Full: this deposit supports %d site%s, and %d work%s it",
                          sr.cap, sr.cap == 1 ? "" : "s", sr.here, sr.here == 1 ? "s" : "");
        return buf;
    }
    if (pr.reason == placement_rules::placement_reason::province_full)
    {
        const uint32_t pid = w.provinces.province_of(tile_id);
        const int ceiling  = (pid != 0) ? province_building_ceiling(w, pid) : -1;
        const int standing = (pid != 0) ? province_buildings_standing(w, pid) : -1;
        if (ceiling >= 0)
        {
            std::snprintf(buf, sizeof buf,
                          "The province is full: %d buildings standing of the %d this land "
                          "sustains - improve it, or build elsewhere",
                          standing, ceiling);
            return buf;
        }
    }
    return pr.message();
}

} // namespace

// The tile construction ledger (BL-162): the tile-contextual surface that actually
// lets the player build. Lists every building type placeable on the selected tile —
// each in a bordered container (name + the build cost in materials AND credits +
// what the building gives + an expected-profit magnitude bar + how many of it
// already stand on the tile + a reason-coded validity read + a Build action) — and
// enqueues the chosen build on the tile via the construction.pending_tile seam app
// executes.
// Candidates sort by expected net descending on a ceiling shared across the list, so
// the best options are the ones on screen without scrolling.
void draw_construction_ledger_body(world& w, const recipe_registry& reg, ui_state& ui,
                                   float lp_cover)
{
    const ImGuiStyle& style = ImGui::GetStyle();

    // Measured, not assumed: the build bar is now a SECTION of a host ledger rather
    // than a window of its own, so its width budget is whatever the host gives it.
    // (NR-709: a surface that hard-codes a width loses its name column the first
    // time the column narrows.)
    const float bar_w = ImGui::GetContentRegionAvail().x;

    const entity_id tile_id = ui.selected_entity;
    const auto tit = w.tiles.find(tile_id);
    if (tit == w.tiles.end())
    {
        // Building is a TARGETED act, so with no target there is nothing to price.
        // The list of tiles the player could build on is the SITE LEDGER's, drawn
        // above this bar (construction_sites.cpp): building first, then the tile
        // (Ben, 2026-10-25, overturning the 2026-08-29 line that any ordering of
        // that list is a recommendation; CONCEPT.md). So this stays one line.
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Construct");
        ImGui::Spacing();
        ImGui::TextDisabled("Select a tile");
        return;
    }
    const tile_component& tile = tit->second;

    // ── Header: Construct · <province> ── (BL-1708, Ben 2026-11-20: the place's
    // name, never a grid position)
    // No close 'x': the host ledger's nav rail slot and its tab strip own closing
    // now, and a second closer on a section inside it would close something the
    // player did not point at.
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Construct");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", province_display_name(w, w.provinces.province_of(tile_id)).c_str());

    ImGui::Separator();

    // The player's money — the affordability context for every Build button below.
    // BL-1406: its nation's treasury once folded. The header shows it (HEADER.md § Contents;
    // Ben, 2026-11-09: no second figure here).
    const entity_id actor = viewing_seat(w);
    float balance = 0.0f;
    if (const float* p = purse_of(w, actor); p != nullptr)
        balance = *p;

    // Last construction outcome (set by app after executing a request).
    if (!ui.construction.last_message.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::neutral), "%s",
                           ui.construction.last_message.c_str());

    // The tile's market prices every material cost and every revenue figure below.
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
    const auto price = [&](std::size_t ri) -> float {
        if (mkt == nullptr)
            return 0.0f;
        return mkt->price[ri] > 0.0f ? mkt->price[ri] : mkt->base_price[ri];
    };

    // Candidate placements for this tile: one extraction option per extractable
    // resource actually deposited here, then the fixed processing / port / launchpad
    // types. Validity + reason come from the shared placement_rules seam; the expected
    // per-tick net comes from quote_for_tile (world/site_quote.hpp).
    //
    // Processing expands into ONE ROW PER RECIPE: their margins genuinely diverge, so a
    // single type-level row priced at "steel" would report "processing loses money here"
    // on a tile where food rations clear well. The chosen recipe survives to construction
    // via construction.pending_recipe → construct_building's trailing recipe parameter,
    // so the bar always prices what the Build button would actually build.
    // BL-428: absolute-id group lookup, replacing a browse-position recipe_at.
    // A null id falls back to the same literal "General" recipe_registry.hpp
    // documents as the absent-group default, so a caller never sees an empty key.
    static const auto recipe_group_of = [](const recipe_registry& r,
                                           std::uint16_t id) -> const std::string&
    {
        static const std::string general = "General";
        const recipe* rc = r.get_recipe(id);
        return rc ? rc->group : general;
    };

    struct candidate
    {
        building_type type;
        resource_type target;
        std::string   name;
        /// ABSOLUTE recipe id (the get_recipe / recipe_id space), NOT a browse
        /// position. Load-bearing: this value is handed to construct_building via
        /// ui.construction.pending_recipe, and construct_building indexes it
        /// absolutely. It used to hold the browse index, which is the same number
        /// only while the era mask is the identity — under an ancient campaign it
        /// silently named a different recipe (found wiring BL-428's depth gate).
        std::uint16_t recipe = no_recipe;

        placement_rules::placement_result pr;
        building_profit profit;
        bool            starved  = false; ///< An input cannot be had here: it would stand idle.
        resource_type   short_of = resource_type::iron_ore;
        float           capex    = 0.0f; ///< build_cost + materials at the local market.
        bool            produces = false; ///< Extraction/processing earn directly; infrastructure does not.
        int             group    = 0;    ///< Render band: 0 = ranked/priced, 1 = valid unranked, 2 = invalid.
        std::string     category;        ///< Fold group (BL-326): Extraction / Processing / Infrastructure / Military.
        construction_read crd;           ///< The sim's build rate at this tile (BL-328 pre-commit warning, BL-1342's mirror).
        stack_room      room;            ///< BL-1341: how many stand here, how many more fit.
        std::string     materials;       ///< BL-1344: the build cost in goods.
        std::string     effect;          ///< BL-1344: what the building gives.
        /// BL-1365: the good this row's building would MAKE, for the line's
        /// resource pip — the extraction target, or the recipe's primary output.
        /// False for infrastructure, whose column stays empty and whose effect
        /// phrase is the hover card's.
        bool            makes_good = false;
        resource_type   good       = resource_type::iron_ore;
        /// CENTRE PROMOTION (BL-1776): the tier a Centre Works row raises to, 1-5;
        /// 0 on every other row.
        int             tier       = 0;
        /// BL-1861 (Ben, 2026-12-11): the headcount this tier needs, in thousands
        /// (placement_rules::promotion_threshold, the gate's own figure), drawn on the row.
        int             tier_heads = 0;
    };
    std::vector<candidate> cands;
    // BL-1522: on shelf sea the one extraction row is the Oil Platform, offered whether or
    // not the tile bears oil, so the door shows the rules' own refusal (no oil, not
    // researched) as it shows a land row's.
    const bool shelf_tile = is_coastal_water(tile.substrate);
    if (shelf_tile)
        cands.push_back({building_type::extraction_site, resource_type::petroleum, "Oil Platform"});
    // Whether the rig would be SUPPLIED: its own nation's port in reach (the resolver's rule).
    bool shelf_no_port = false;
    if (shelf_tile)
    {
        const auto own = w.tile_to_nation.find(tile_id);
        shelf_no_port = own == w.tile_to_nation.end()
                     || rig_supply_port_tile(w, own->second, tile_id) == null_entity;
    }
    if (!shelf_tile)
    for (const resource_type er : placement_rules::k_extractable)
        if (tile.resource_deposit[static_cast<std::size_t>(er)] > 0.0f)
            cands.push_back({building_type::extraction_site, er,
                             (er == resource_type::agricultural_produce) ? "Farm"
                                                                          : extraction_building_name(er)});
    // Fishing Wharf (BL-168): agricultural_produce has no terrestrial deposit here,
    // so the loop above skips it — but a coastal tile can still work it. Without this,
    // the ledger never offers the one candidate whose whole point is a zero-deposit tile.
    if (placement_rules::is_wharf_site(w, tile_id, resource_type::agricultural_produce))
        cands.push_back({building_type::extraction_site, resource_type::agricultural_produce,
                         "Fishing Wharf"});
    // Well (BL-1198, NR-971): the same shape for water — no ice deposit here, but
    // a river runs along the tile or a lake lies beside it.
    if (placement_rules::is_well_site(w, tile_id, resource_type::water))
        cands.push_back({building_type::extraction_site, resource_type::water, "Well"});
    // One processing row per recipe (BL-429: its authored display_name, "Bloomery"
    // rather than "Processing: Iron Blooms"), each priced on its own economics.
    for (int ri = 0; ri < reg.play_recipe_count(building_type::processing_facility); ++ri)
    {
        const recipe& browsed = reg.play_recipe_at(building_type::processing_facility, ri);
        cands.push_back({building_type::processing_facility, resource_type::iron_ore,
                         browsed.display_name,
                         reg.recipe_id(browsed.name)}); // browse -> ABSOLUTE, see candidate::recipe
    }
    cands.push_back({building_type::port,                 resource_type::iron_ore, "Port"});
    cands.push_back({building_type::planetary_marketplace, resource_type::iron_ore, "Planetary Marketplace"}); // BL-1269
    cands.push_back({building_type::launchpad,            resource_type::iron_ore, "Launchpad"});
    cands.push_back({building_type::inland_logistics_hub, resource_type::iron_ore, "Truck Depot"}); // BL-149
    cands.push_back({building_type::military_base,        resource_type::iron_ore, "Military Base"});        // BL-325 S1
    cands.push_back({building_type::airbase,              resource_type::iron_ore, "Airbase"});              // BL-1450: the door to every wing
    cands.push_back({building_type::bunker,               resource_type::iron_ore, "Bunker"});               // BL-1426: cover for the units on the tile
    cands.push_back({building_type::orbital_defence_battery, resource_type::iron_ore, "Orbital Defence Battery"}); // BL-1599: fire at hostile ships in low orbit
    cands.push_back({building_type::missile_silo,         resource_type::iron_ore, "Missile Silo"});         // BL-1643: the long-range launcher
    cands.push_back({building_type::research_institute,   resource_type::iron_ore, "Research Institute"});   // BL-332
    cands.push_back({building_type::schooling,            resource_type::iron_ore, "Schooling"});            // Ben, 2026-11-07: any centre (the gate says where)
    cands.push_back({building_type::university,           resource_type::iron_ore, "University"});           // Ben, 2026-11-07: a City or above
    // CENTRE PROMOTION (Ben, 2026-11-25: "add promotion to the construct ledger, with a
    // row for each tier"; POPULATION.md § Promotion is a build). One row per rung; only
    // the tile's next rung presses, and every row names its headcount. A row is named by its
    // tier alone (Ben, 2026-11-26): the fold's heading already says what the rows do, and a
    // verb ran the name past the grid's two-line budget.
    for (int t = 1; t <= 5; ++t)
    {
        candidate pc{building_type::centre_works, resource_type::iron_ore,
                     std::string(population_scale_name(t))};
        pc.tier = t;
        cands.push_back(std::move(pc));
    }

    // BL-433: drop types outside the campaign's era band, so a 0 CE player is never
    // offered a Launchpad. The processing rows above need no filtering — they are
    // built from recipe_count/recipe_at, which are the era-masked browse path.
    // construct_building refuses these anyway (construction_result::era_locked);
    // this is the door not showing what the gate would refuse.
    //
    // BL-428 used to add a second half to the same argument — an ancient recipe
    // deeper than the corp had reached was erased here too. BL-692 removed that
    // clause with the gate behind it: construct_building no longer refuses on
    // depth, so filtering here would hide rows the door would now accept.
    //
    // BL-593 adds the remaining one: a recipe locked by `recipe_unlocked`
    // (BL-588's tech-recipe gate) is dropped the same way, regardless of band.
    // Ben's ruling (2026-08-24, the same shape as the era precedent above, not
    // a new one): filtered out, not shown-and-locked — "the door not showing
    // what the gate would refuse" is the standing argument, unchanged by this
    // item. Wind Power is the one node that locks a recipe today (E0-EC-03's lock
    // on `refined_copper` retired with the per-corp gates, NR-1022).
    cands.erase(std::remove_if(cands.begin(), cands.end(),
                               [&w, &reg, tile_id, actor](const candidate& c)
                               {
                                   if (!reg.building_available(c.type))
                                       return true;
                                   // The body's air (Ben, 2026-10-09): a propellant
                                   // route this tile's body cannot run is dropped the
                                   // same way — construct_building refuses it
                                   // (construction_result::wrong_air).
                                   if (c.type == building_type::processing_facility)
                                       if (const recipe* rc = reg.get_recipe(c.recipe);
                                           rc != nullptr && !recipe_runs_at_tile(w, *rc, tile_id))
                                           return true;
                                   return !recipe_offered(w, reg, actor, c.recipe);
                               }),
                cands.end());

    // Publish the processing rows this door LISTS (the recipe ids behind the
    // folded rows), for the air_gate verify check.
    ui.construction_ui.door_tile = tile_id;
    ui.construction_ui.door_recipes.clear();
    for (const candidate& c : cands)
        if (c.type == building_type::processing_facility)
            ui.construction_ui.door_recipes.push_back(c.recipe);

    // BL-326: fold group by building family — Ben rejected the profit-ranked flat list
    // for named, expandable groups. Assigned by type rather than parsed from the display
    // name, so a future rename of "Extraction: X" can't silently drop a row into the
    // wrong group.
    for (candidate& c : cands)
        c.category = construction_fold_of(reg, c.type, c.recipe); // the finder's own mapping

    for (candidate& c : cands)
    {
        // BL-344: the player's own corp is named, so a tech-gated type reads as
        // "Locked - not researched" in the ledger rather than offering a Build
        // button that construct_building would then refuse.
        c.pr = placement_rules::can_place_in_world(w, tile_id, c.type, c.target,
                                                  ui.max_logistics_reach,
                                                  actor, // BL-1406: own ground + tech
                                                  reg.placement_gate_for(c.type, c.recipe));
        // A promotion row other than the tile's next rung: held already, or a rung ahead.
        if (c.tier > 0)
        {
            c.tier_heads   = placement_rules::promotion_threshold(w, tile_id, c.tier);
            const int next = placement_rules::promotion_tier_at(w, tile_id);
            if (next == 0 || c.tier < next)
                c.pr = placement_rules::placement_reason::centre_tier_held;
            else if (c.tier > next)
                c.pr = placement_rules::placement_reason::centre_tier_ahead;
        }
        // BL-328 pre-commit warning, on BL-1342's corrected mirror: the market's
        // persistent stock, the capacity row and the fair-price ceiling, exactly
        // as run_construction reads them.
        c.crd       = read_construction(w, reg, c.type, c.target, c.recipe, tile_id);
        // The row's own identity: a processing row is its recipe's GROUP (the name
        // the BL-434 collapse gives it below), everything else its own name.
        c.room      = candidate_stack_room(w, reg, tile_id, tile, c.type, c.target,
                                           c.type == building_type::processing_facility
                                               ? recipe_group_of(reg, c.recipe)
                                               : c.name);
        c.materials = build_material_line(reg, c.type, c.target, c.recipe);
        c.effect    = candidate_effect_line(reg, c.type, c.target, c.recipe);
        if (c.tier > 0)
        {
            char eb[200];
            if (c.tier == 1)
                std::snprintf(eb, sizeof eb,
                              "Founds an Outpost here of %dk people, moved from the province's centre, "
                              "which must hold its own rung and %dk more",
                              k_population_for_scale[0], k_population_for_scale[0]);
            else
                std::snprintf(eb, sizeof eb,
                              "Raises this tile's %s to a %s; it needs %dk people first",
                              population_scale_name(c.tier - 1), population_scale_name(c.tier),
                              k_population_for_scale[static_cast<std::size_t>(c.tier - 1)]);
            c.effect = eb;
        }
        // BL-1365: what the row's resource pip draws. Same rule the glyph's
        // identity uses (ICONS.md § 1c) — the target for an extraction site, the
        // recipe's primary output for a processing facility, nothing otherwise.
        if (c.type == building_type::extraction_site)
        {
            c.makes_good = true;
            c.good       = c.target;
        }
        else if (c.type == building_type::processing_facility && c.recipe != no_recipe)
            if (const recipe* rc = reg.get_recipe(c.recipe); rc != nullptr)
            {
                c.makes_good = true;
                c.good       = primary_output_resource(*rc);
            }

        // Capex is the figure construction.cpp actually gates on and charges.
        // BL-1066: the SAME function the gate prices with — the flat cost times this
        // tile's site multiplier, plus the materials at this market's posted price
        // (Ben, 2026-10-26: costs depend on market prices) — so the two cannot disagree.
        c.capex = construction_capex(w, reg, tile_id, c.type, c.target, c.recipe);
        if (c.tier > 0)
        {
            const int next = placement_rules::promotion_tier_at(w, tile_id);
            const int at   = promotion_tier_factor(next > 0 ? next : 5);
            c.capex = c.capex / static_cast<float>(at) * static_cast<float>(promotion_tier_factor(c.tier));
        }

        c.produces = (c.type == building_type::extraction_site ||
                      c.type == building_type::processing_facility);
        // Ben, 2026-10-25: the tile's Logistic Point cover is applied, exactly as
        // the site ledger applies it, so the two surfaces quote one figure.
        const site_quote sq = quote_for_tile(w, reg, tile_id, c.type, c.target, c.recipe, lp_cover);
        c.profit   = sq.profit;
        c.starved  = sq.starved;
        c.short_of = sq.short_of;
        c.group    = !c.pr.ok()                          ? 2
                     : (c.produces && c.profit.has_data) ? 0
                                                         : 1;
    }

    // BL-434: collapse the one-row-per-recipe processing rows above into one row
    // PER GROUP — "Steel Mill" once (its product building), not six steel methods stacked
    // in the Processing fold. The representative recipe is the best-expected-profit
    // one among that group's era-allowed recipes (an invalid/no-data row loses to
    // any priced one; among priced rows, highest net wins; ties keep the first
    // seen, i.e. recipe-authored order, for determinism). Placing the group's
    // candidate seeds the building with THIS recipe (construct_building's trailing
    // recipe param, via pending_recipe below) — the group's own default/best
    // method, not an arbitrary one.
    {
        std::map<std::string, std::size_t> best_idx; // recipe group -> winning index into cands
        for (std::size_t i = 0; i < cands.size(); ++i)
        {
            if (cands[i].type != building_type::processing_facility)
                continue;
            const std::string& grp =
                recipe_group_of(reg, cands[i].recipe);
            // ONE METHOD PER STACK (Ben, 2026-11-11): where the tile already stands
            // this product, a new building runs the stack's method (construct_building
            // seats it there), so that method is the only one this row may quote.
            if (const std::uint16_t sm = product_stack_method(w, reg, tile_id, grp);
                sm != no_recipe && sm != cands[i].recipe)
                continue;
            const auto it = best_idx.find(grp);
            if (it == best_idx.end())
            {
                best_idx.emplace(grp, i);
                continue;
            }
            const candidate& cur   = cands[i];
            const candidate& incum = cands[it->second];
            const bool cur_better =
                (cur.group == 0 && incum.group != 0) ||
                (cur.group == 0 && incum.group == 0 && cur.profit.net() > incum.profit.net());
            if (cur_better)
                it->second = i;
        }
        std::vector<candidate> collapsed;
        collapsed.reserve(cands.size());
        for (candidate& c : cands)
            if (c.type != building_type::processing_facility)
                collapsed.push_back(std::move(c));
        for (auto& [grp, idx] : best_idx)
        {
            candidate winner = cands[idx];
            winner.name      = grp; // the group name IS the row's identity now
            collapsed.push_back(std::move(winner));
        }
        cands = std::move(collapsed);
    }

    // Two-tier alphabetical (BL-326): group name, then row name — Ben's explicit call
    // against the old profit-ranked flat list ("not most profit first"). A refused
    // candidate stays in its group rather than dropping out, so the reason text (the
    // ledger's teaching surface) is still visible under its fold. stable_sort with a
    // declaration-order tie-break keeps ties frame-stable and deterministic.
    std::stable_sort(cands.begin(), cands.end(),
                     [](const candidate& a, const candidate& b) {
                         if (a.category != b.category)
                             return a.category < b.category;
                         if (a.tier > 0 && b.tier > 0) // the promotion rows climb the ladder
                             return a.tier < b.tier;
                         return a.name < b.name;
                     });

    // One ceiling shared across the whole list, so the bars compare directly. Only the
    // ranked candidates set it — an invalid or infrastructure row must not inflate the
    // axis and squash the bars that matter. tight_ceil (not nice_ceil) keeps the tallest
    // bar high in its track.
    float peak = 0.0f;
    for (const candidate& c : cands)
        if (c.group == 0)
            peak = std::max(peak, std::fabs(c.profit.net()));
    const float ceiling = charts::tight_ceil(peak);

    // What the bars mean: the market's response is modelled (site_quote.hpp);
    // staffing and labour remain named assumptions.
    //
    // "before auto-staffing" is doing real work (NR-001): the estimate mirrors
    // construction.cpp's 50% workforce exactly, so it describes the building at the
    // instant it is created — but BL-181 auto-solves a player building's workforce for
    // maximum profit on its FIRST tick, and prospective_profit_harness measured realised
    // extraction at ~2x this figure because of it. Every candidate is understated by the
    // same factor, so the RANKING the chart exists for is unaffected; the magnitude is a
    // floor, not a ceiling, and a player reads a profit bar as a prediction. Three words
    // stop it reading as the most the building will ever earn (Ben's call, 2026-08-01).
    // The caption that said so is gone (Ben, 2026-11-09); the bar column's hover carries
    // the estimate's assumptions.

    // ONE LINE A ROW, AND IT IS A GRID (BL-1365; construction.md § "One line a
    // row, and the words live in the hover", § "The line is a grid, not a
    // sentence"; Ben, 2026-10-17). The previous pass put the right FACTS here and
    // then spent SEVEN reserved lines a row saying them, so four rows filled the
    // panel. Every fact is kept; what changed is WHERE it is read. The line is
    // eight fixed columns of glyphs and figures — the same columns in every row,
    // so a column reads down the list as a column — and every sentence the line
    // dropped is in the shared hover card (TOOLTIP.md), which is the only other
    // place a fact is allowed to go.
    const float row_h = construction_row_height();

    ImGui::BeginChild("##build_list", {0.0f, 0.0f}, false,
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ui::foldout_scroll_child("##build_list"); // verify.scroll_panel("build_list", ...)
    // BL-326: candidates are pre-sorted category-then-name, so each category's rows are
    // contiguous — walk the list opening a TreeNodeEx (this file's existing fold idiom)
    // whenever the category changes, and close it once its rows
    // are drawn. Defaulted open, matching the fold usage elsewhere in the UI.
    // BL-1255 (LOGISTICS.md 4c): rail is built like anything else - its rows
    // join their kin (Ben, 2026-10-15; 2026-11-05): Railroad closes the Road fold
    // below, Railway Station closes the Infrastructure fold beside port and hub.
    // The grid itself. ONE TABLE PER CATEGORY FOLD, all of them declaring the
    // SAME fixed column widths (`construction_grid`), so a column is in the same
    // place in every fold and the stretch name column resolves to the same
    // remainder in each — the folds read as one grid with headings in it, which
    // is what the alignment rule asks for.
    //
    // Eight columns: glyph | name | cost | what it makes | stack | state | profit
    // bar | press. MATERIALS is the ninth and it does not fit at 380 px, so it is
    // the column dropped into the hover card (the lowest-value one: the cost in
    // credits beside it is the flat cost, and the quantities a player can act on
    // were never on the line anyway).
    std::string open_category;
    bool        category_open = false;
    bool        grid_open     = false;
    const auto  close_category = [&]() {
        if (grid_open)
        {
            construction_end_grid();
            grid_open = false;
        }
        if (category_open)
        {
            // BL-1366: the station row is now the SAME grid as the rows above it —
            // its own table, declared by the shared `construction_begin_build_grid`,
            // at the same indent and so in the same columns. It draws after the
            // fold's table rather than inside it because a nested table would
            // re-resolve the stretch column against one cell's width.
            if (open_category == "Infrastructure")
                draw_rail_rows(w, reg, ui, tile_id, row_h, rail_row::station);
            ImGui::TreePop();
            category_open = false;
        }
    };

    ui.construction_ui.door_rows.clear();
    ui.construction_ui.rail_rows.clear(); // BL-1366: both rail rows draw below this loop
    ui.construction_ui.road_rows.clear(); // BL-1370: the road ladder draws below it too
    ui.construction_ui.row_h  = row_h;
    ui.construction_ui.line_h = ImGui::GetTextLineHeight();

    ImDrawList* cdl = ImGui::GetWindowDrawList();
    for (const candidate& c : cands)
    {
        if (c.category != open_category)
        {
            close_category();
            open_category = c.category;
            category_open = ImGui::TreeNodeEx(open_category.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
            if (category_open)
                grid_open = construction_begin_build_grid(("##grid_" + open_category).c_str());
        }
        if (!category_open || !grid_open)
            continue;

        const bool affordable = balance >= c.capex;
        const bool stalls     = c.pr.ok() && c.crd.rate < 1.0f;

        ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);
        ImGui::PushID(c.name.c_str());
        const float line_h = ImGui::GetTextLineHeight();
        // BL-1368: EACH ELEMENT EXPLAINS ITSELF, AND ONLY ITSELF. Every column
        // collects its own cell and its own one-or-two-sentence explainer as the
        // row draws it; the whole set is hit-tested AFTER the row, so at most one
        // card draws and the Build press keeps its click (a rect hit-test, never
        // an item). The row-wide card this replaced said all eight at once and was
        // longer in the hand than the seven lines it had replaced.
        std::vector<grid_explainer> cells;

        // ── Column 0: the building glyph ──
        ImGui::TableSetColumnIndex(0);
        const ImVec2 gp = ImGui::GetCursorScreenPos();
        {
            const float gr = construction_grid::glyph * 0.5f;
            // BL-429: an extraction row carries its target in c.target; a
            // processing row's c.target is the placeholder iron_ore the candidate
            // was built with, so the glyph is computed from the row's own recipe
            // instead, matching its name (Bloomery, Smithy, ...).
            const resource_type icon_identity =
                (c.type == building_type::processing_facility && c.recipe != no_recipe)
                    ? primary_output_resource(*reg.get_recipe(c.recipe))
                    : c.target;
            icons::building(cdl, {gp.x + gr, gp.y + line_h * 0.5f}, gr,
                            c.type, icon_identity, IM_COL32(150, 235, 160, 255));
            ImGui::Dummy({construction_grid::glyph, line_h});
        }

        // ── Column 1: the name, elided to its column ──
        ImGui::TableSetColumnIndex(1);
        const float name_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
        ImGui::PushStyleColor(ImGuiCol_Text, palette::selection);
        // BL-1371: the name WRAPS into the row's second line rather than eliding.
        // This column is the whole reason the row grew: at the fold-out's
        // narrowest it resolves to ~70 px, and most building names did not fit.
        bool      name_elided = false;
        // BL-1861 (Ben, 2026-12-11): a Population Centres row names the headcount its
        // tier needs, "Town (50k)", so the ladder reads without a hover.
        const std::string shown_name =
            c.tier > 0 && c.tier_heads > 0 ? c.name + " (" + fmt::people_k(c.tier_heads) + ")" : c.name;
        const int name_lines  = construction_grid_text("build.row.name", shown_name.c_str(),
                                                       name_w, /*disabled=*/false,
                                                       &name_elided);
        ImGui::PopStyleColor();
        // The glyph and the name are ONE subject, so they share one explainer and
        // one cell: which building this row offers, said in full where the column
        // elided it (the card's title) and which family it belongs to.
        cells.push_back(construction_cell(
            "name", gp, construction_grid::glyph + construction_grid::pad * 2.0f + name_w,
            c.category + " building on this tile."));

        // ── Column 2: THE COST IN CREDITS, abbreviated ──
        // The figure `construction_capex` prices and the gate charges — the flat
        // cost times the site multiplier (Ben, 2026-10-26). Abbreviated ("1.2k") because the
        // column is 34 px; the hover says it in full, in credits, beside the
        // materials it paid for.
        ImGui::TableSetColumnIndex(2);
        const ImVec2 cost_p = ImGui::GetCursorScreenPos();
        ImGui::TextDisabled("%s", fmt::abbreviate(static_cast<double>(c.capex)).c_str());
        {
            // The cost column explains THE COST, which is one fact said two ways:
            // the credits, and the goods those credits buy at this market. The
            // materials were the ninth column the line could not fit.
            char buf[280];
            if (c.materials.empty())
                std::snprintf(buf, sizeof buf,
                              "Costs %d cr, the flat build cost; this one needs no materials.",
                              static_cast<int>(c.capex));
            else
                std::snprintf(buf, sizeof buf,
                              "Costs %d cr - the flat build cost, paid when it is placed, plus its "
                              "materials at this market's posted prices, bought as it builds. "
                              "Materials: %s.",
                              static_cast<int>(c.capex), c.materials.c_str());
            cells.push_back(construction_cell("cost", cost_p, construction_grid::cost, buf));
        }

        // ── Column 3: A RESOURCE PIP for what it makes ──
        // `icons::resource` in the good's own identity colour (ICONS.md § 1), not
        // the word: "Makes Iron Ore" is a sentence and sentences live in the card.
        // Infrastructure that makes no good leaves the column EMPTY rather than
        // closing it up, and its effect phrase is in the card.
        ImGui::TableSetColumnIndex(3);
        {
            const ImVec2 pp = ImGui::GetCursorScreenPos();
            if (c.makes_good)
                icons::resource(cdl, {pp.x + construction_grid::makes * 0.5f, pp.y + line_h * 0.5f},
                                construction_grid::makes * 0.42f, c.good);
            ImGui::Dummy({construction_grid::makes, line_h});
            // The pip says WHAT IT MAKES, and an empty pip still explains itself:
            // infrastructure earns through what it enables, and that phrase is the
            // one the column cannot draw.
            cells.push_back(construction_cell(
                "makes", pp, construction_grid::makes,
                c.makes_good ? c.effect + "."
                             : "Makes no good, so the pip is empty. " + c.effect + "."));
        }

        // ── Column 4: THE STACK, as "2/4" (BL-1341, compacted) ──
        // How many stand here over the ceiling they are measured against. The two
        // caps have different SHAPES — an extraction cap is this deposit's, a
        // non-extraction cap is the ground's and is shared with every other such
        // row — and the figure cannot say which, so the card does, in the sentence
        // the number replaced.
        ImGui::TableSetColumnIndex(4);
        const ImVec2      stack_p    = ImGui::GetCursorScreenPos();
        const std::string stack_line = stack_room_line(c.room);
        if (c.tier > 0) // BL-1776: a promotion is the settlement growing, and takes no room
        {
            ImGui::TextDisabled("-");
            cells.push_back(construction_cell(
                "stack", stack_p, construction_grid::stack,
                "Takes no room here: a promotion is the settlement growing, not a building on the ground."));
        }
        else
        {
        ImGui::TextDisabled("%d/%d", c.room.shared ? c.room.here : c.room.of_type, c.room.cap);
        // WHICH CAP the figure counts against - the half "2/4" cannot say, and the
        // reason this column needs an explainer of its own at all.
        cells.push_back(construction_cell(
            "stack", stack_p, construction_grid::stack,
            stack_line + ". "
                + (c.room.shared
                       ? "The cap is this ground's, shared with every non-extraction building on it."
                       : "The cap is this deposit's own, counting sites of this kind alone.")));
        }

        // The three sentences the marks and the press explain, authored once each:
        // the stall clause is `construction_stall_reason`'s (the SINGLE author, so
        // the state mark and the status line elsewhere cannot drift), the refusal is
        // `candidate_refusal`'s with the rules' own counts.
        const std::string refusal = c.pr.ok() ? std::string()
                                              : candidate_refusal(w, tile_id, c.pr, c.room);
        const std::string stall   = !stalls ? std::string()
                                  : (c.crd.paused ? std::string("Will stall - ")
                                                  : std::string("Will stretch - "))
                                        + construction_stall_reason(c.crd) + ".";

        // ── Column 5: THE STATE MARK ──
        // `icons::value_mark`, the vocabulary's single filled dot: a quiet grey dot
        // when the build will simply proceed, amber when it will stretch, red when
        // it will stall or the tile refuses it outright. One mark in one place,
        // which is what replaced BL-328's reserved warning LINE.
        ImGui::TableSetColumnIndex(5);
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const ImU32  mark = !c.pr.ok()        ? IM_COL32(230, 140, 140, 255)
                              : (!stalls)         ? IM_COL32(110, 116, 128, 255)
                                                  : ImGui::ColorConvertFloat4ToU32(
                                                        construction_status_colour(c.crd));
            icons::value_mark(cdl, {sp.x + construction_grid::state * 0.5f, sp.y + line_h * 0.5f},
                              3.0f, mark);
            ImGui::Dummy({construction_grid::state, line_h});
            // The mark NAMES THE GOOD that would hold the build, in the authored
            // clause; on a refused row it says only what the colour means and
            // leaves the reason to the press, whose fact it is.
            cells.push_back(construction_cell(
                "state", sp, construction_grid::state,
                !c.pr.ok() ? std::string("Red: this tile refuses the building. The Build press "
                                         "says what refused it.")
                : !stall.empty() ? stall
                                 : std::string("Nothing is holding this build back: it would run "
                                               "at full rate from the day it starts."),
                c.pr.ok() && !stall.empty()
                    ? ImGui::ColorConvertFloat4ToU32(construction_status_colour(c.crd))
                    : 0u));
        }

        // ── Column 6: THE PROFIT BAR ──
        // Length is |net| / the ceiling shared across the whole list, colour is
        // the sign. Infrastructure and an unpriceable row leave the column empty:
        // a red bar for "earns through what it enables" would read as a bad
        // investment, and the card carries the upkeep sentence instead.
        ImGui::TableSetColumnIndex(6);
        {
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            if (c.group == 0)
                construction_grid_bar(cdl, {bp.x, bp.y + ui::px(3.0f)},
                                      {bp.x + construction_grid::bar, bp.y + line_h - ui::px(3.0f)},
                                      ceiling > 0.0f ? std::fabs(c.profit.net()) / ceiling : 0.0f,
                                      value_colour(static_cast<double>(c.profit.net())));
            ImGui::Dummy({construction_grid::bar, line_h});
            // The bar explains THE ESTIMATE, caveat included: the figure the bar
            // no longer prints (38 px holds a magnitude or a number, not both),
            // and the staffing assumption the caption above the list carries.
            // ONE WARNING TO A ROW: a starved row already says it would stand idle.
            std::string bar_text;
            if (c.group == 0 && !c.starved)
                bar_text = shelf_runway_text(
                    shelf_runway_for(w, reg, tile_id, c.type, c.recipe, lp_cover));
            // BL-1522: a rig is supplied only through its own nation's port in reach
            // (LOGISTICS.md, "A rig is supplied through its own port"). Without one it
            // places, and stands idle: said here, as the no-LP case the cover implies.
            if (shelf_no_port && c.type == building_type::extraction_site && c.pr.ok())
            {
                char pbuf[160];
                std::snprintf(pbuf, sizeof pbuf,
                              "No own port within %d water tiles supplies it: it would stand "
                              "idle until one is built.", lp_rig_port_reach);
                bar_text = pbuf;
            }
            // THIS ROW QUOTES ONE RECIPE of a group, its best net here, and the site ledger
            // reads whichever recipe was chosen there. Saying which keeps the two honest.
            if (!bar_text.empty())
                if (const recipe* qr = reg.get_recipe(c.recipe);
                    qr != nullptr && qr->display_name != c.name)
                    bar_text = "Quoted for " + qr->display_name + ", this row's best recipe here. " + bar_text;
            char nbuf[260];
            if (c.group == 0 && c.starved)
                std::snprintf(nbuf, sizeof nbuf,
                              "It would likely stand idle: %s. Est. net %+d cr / mo is its upkeep alone. The bar "
                              "is that figure against the best row in this list.",
                              starved_reason(c.short_of).c_str(), static_cast<int>(c.profit.net()));
            else if (c.group == 0)
                std::snprintf(nbuf, sizeof nbuf,
                              "Est. net %+d cr / mo once its output is selling here, at 50%% staffing "
                              "with no labour shortage and %d%% Logistic Point cover. The bar is "
                              "that figure against the best row in this list.",
                              static_cast<int>(c.profit.net()),
                              static_cast<int>(std::lround(lp_cover * 100.0f)));
            else if (c.pr.ok() && !c.produces && c.profit.has_data)
                std::snprintf(nbuf, sizeof nbuf,
                              "No direct revenue - upkeep %d cr / mo. It earns through what it "
                              "enables, so the column stays empty rather than showing a loss.",
                              static_cast<int>(c.profit.maintenance + c.profit.upkeep_cost + c.profit.wages));
            else
                std::snprintf(nbuf, sizeof nbuf,
                              "No estimate for this row yet, so the column is empty.");
            // A warning reads amber on its card, however good the net beneath it is.
            const bool bar_warns = !bar_text.empty();
            bar_text += (bar_text.empty() ? "" : " ");
            bar_text += nbuf;
            cells.push_back(construction_cell(
                "bar", bp, construction_grid::bar, bar_text,
                bar_warns ? ImGui::ColorConvertFloat4ToU32(construction_rate_colour(0.5f))
                : c.group == 0 ? value_colour(static_cast<double>(c.profit.net()))
                               : 0u));
        }

        // ── Column 7: THE PRESS ──
        // Always in the same place, enabled only when the tile and the balance
        // both allow it. A refused or unaffordable row keeps a DISABLED press
        // rather than swapping the column for a sentence, so the grid never
        // shifts; the reason is the card's.
        ImGui::TableSetColumnIndex(7);
        const ImVec2 act_p = ImGui::GetCursorScreenPos();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ui::px(4.0f, 0.0f));
        ImGui::BeginDisabled(!c.pr.ok() || !affordable);
        if (ImGui::Button("Build"))
        {
            ui.construction.pending_tile   = tile_id;
            ui.construction.pending_type   = c.type;
            ui.construction.pending_target = c.target;
            ui.construction.pending_recipe = c.recipe; // the row's recipe, not the default
        }
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        ImGui::PopID();
        {
            // The press explains WHY IT WILL NOT PRESS, which is the only fact a
            // disabled control owes the player: the tile's refusal with the rules'
            // own counts, or the balance. The cell is hit-tested like every other,
            // so the explainer costs the press nothing - `construction_row_hovered`
            // is a rect test, never an item over the button.
            char abuf[300];
            if (!refusal.empty())
                std::snprintf(abuf, sizeof abuf, "%s", refusal.c_str());
            else if (!affordable)
                std::snprintf(abuf, sizeof abuf,
                              "Can't afford it: the press charges %d cr and the balance is short.",
                              static_cast<int>(c.capex));
            else
                std::snprintf(abuf, sizeof abuf,
                              "Starts the build here and charges the %d cr now.",
                              static_cast<int>(c.capex));
            grid_explainer act = construction_cell(
                "act", act_p, construction_grid::act, abuf,
                refusal.empty() ? 0u : IM_COL32(230, 140, 140, 255));
            // The press's cost in credits beside the building's name, in green (Ben,
            // 2026-11-25: "show the cost in credits on the same row as the building name").
            act.title_figure = fmt::credits(c.capex);
            act.title_ink    = palette::positive;
            cells.push_back(std::move(act));
        }

        // ── ONE CARD, FOR THE COLUMN UNDER THE POINTER ──
        // Each column's own explainer, hit-tested in drawn order (BL-1368). What
        // the eight cells say between them is exactly what the row-wide card said
        // - every fact landed on exactly one column, none was dropped - but a
        // player now reads one or two sentences about the thing they pointed at.
        construction_column_card(c.name.c_str(), cells);

        // The surface reporting its own row: a one-line row carries glyphs and
        // abbreviations and its words are now per column, so a capture can prove
        // neither. The check hovers each cell's own centre and asserts that
        // column's explainer; `hover` stays the UNION, which is the one assertion
        // that nothing was lost when the row-wide card was split.
        {
            construction_controls::grid_row pub;
            pub.name  = c.name;
            pub.hover = construction_cells_text(cells);
            pub.x     = gp.x + ui::px(24.0f);
            pub.y     = gp.y + line_h * 0.5f;
            pub.h           = row_h;
            pub.name_lines  = name_lines;
            pub.name_elided = name_elided;
            for (const grid_explainer& e : cells)
                pub.cols.push_back({e.key, e.text, (e.mn.x + e.mx.x) * 0.5f,
                                    (e.mn.y + e.mx.y) * 0.5f});
            pub.fold = c.category;
            ui.construction_ui.door_rows.push_back(std::move(pub));
        }
    }
    close_category();

    // Road placement (BL-147 core, BL-172 tier ladder) — a per-tile mutation, not a building, so
    // it takes its own affordances + the pending_road_tile/tier/side path (place_road). Three
    // tiers: Track (1) / Road (2) / Highway (3); the glyph weight + brightness mirror the
    // on-canvas render, and each shows its own cost.
    //
    // BL-1370: THE PRESS ARMS, IT DOES NOT BUILD (construction.md § "A road is built from a road
    // to a tile, in two presses"). A road is a crossing between two tiles, so the request has to
    // name a SIDE — and until this item nothing did: the press passed `k_road_side_auto` and the
    // rules guessed, which is how a tile the player was building OUT of came back "this tile
    // already has an equal or better road". Each row now asks the real gate once per side
    // (`ui::road_crossing_targets`), arms on the press, and the canvas highlights exactly the
    // neighbours the rules admit.
    //
    // BL-1379: where that set is EMPTY the press is muted and unpressable, and the reason sits
    // on the press's own explainer — not in a row of red text (construction.md § "A tile with
    // nowhere to go mutes the press").
    {
        struct road_tier_affordance
        {
            const char*  name;
            std::uint8_t level;
            float        glyph_thick; // matches the canvas weight ladder
            ImU32        glyph_col;
        };
        static const road_tier_affordance road_tiers[3] = {
            { "Track",   1, 2.0f, IM_COL32(175, 158, 120, 255) },
            { "Road",    2, 3.0f, IM_COL32(205, 188, 140, 255) },
            { "Highway", 3, 4.0f, IM_COL32(225, 205, 150, 255) },
        };
        // BL-1348: whether this tile carries a crossing at all decides WHICH empty-set
        // refusal the press explains — "nowhere left to go" or "nothing here to go from".
        const bool tile_carries_road = [&]() {
            const auto tit = w.tiles.find(tile_id);
            return tit != w.tiles.end() && tile_has_road(tit->second);
        }();

        // THE ROAD FOLD (Ben, 2026-11-05; SELECTION.md § The tile construction ledger):
        // Track, Road, Highway and Railroad, in the shared grid at the shared row height,
        // with smaller glyphs than the building rows. Railroad draws its own table, as
        // the station does, for the reason rail_tool.cpp gives.
        if (ui.construction.scroll_to_roads > 0)
            ImGui::SetNextItemOpen(true); // the Build a Road door (Ben, 2026-11-25)
        const bool road_fold = ImGui::TreeNodeEx("Road", ImGuiTreeNodeFlags_DefaultOpen);
        {
            const ImVec2 fmn = ImGui::GetItemRectMin();
            const ImVec2 fmx = ImGui::GetItemRectMax();
            ui.construction_ui.road_fold_x = fmn.x + ui::px(40.0f);
            ui.construction_ui.road_fold_y = (fmn.y + fmx.y) * 0.5f;
        }
        // Closing the fold hides the press that shows the armed state, and that press is
        // how a player disarms. So the closing press disarms too (the Toggle rule).
        if (!road_fold && ImGui::IsItemToggledOpen() && ui.construction.road_arm_tile == tile_id)
            ui.construction.road_arm_tile = null_entity;
        const bool road_grid = road_fold && construction_begin_build_grid("##grid_Road");
        for (const road_tier_affordance& rt : road_tiers)
        {
            if (!road_grid)
                break;
            ImGui::PushID(static_cast<int>(rt.level)); // unique ImGui ids per tier

            const road_economics& re = reg.road_econ(rt.level);
            // BL-1370: A ROAD NAMES WHICH NEIGHBOUR IT CROSSES TO. The row no
            // longer asks the weak "may this TILE be roaded?" form — that is the
            // question that answered "this tile already has an equal or better
            // road" for a tile the player was trying to build OUT of. It asks the
            // real gate, once per side, and the answer is a SET of neighbours
            // (`ui::road_crossing_targets` -> `placement_rules::can_place_road`).
            // The press arms; the targets highlight; the second press lays one
            // crossing. The refusal is therefore the ABSENCE of a target, which is
            // why there is no refusal sentence in this row any more.
            const std::vector<road_target> targets =
                road_crossing_targets(w, tile_id, rt.level, actor); // BL-1406: as the nation

            // Same affordability defect as the building path: place_road gates on
            // build_cost PLUS materials priced at the local market, so gating on
            // build_cost alone enabled a Build that then failed.
            float road_capex = re.build_cost;
            for (std::size_t i = 0; i < resource_count; ++i)
                if (re.resource_build_cost[i] > 0.0f)
                    road_capex += re.resource_build_cost[i] * price(i);
            const bool affordable = balance >= road_capex;

            const float line_h = ImGui::GetTextLineHeight();
            std::vector<grid_explainer> cells;
            ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);

            // Column 0: a short road segment, weighted by tier (matches the canvas),
            // smaller than a building glyph.
            ImGui::TableSetColumnIndex(0);
            const ImVec2 rgp = ImGui::GetCursorScreenPos();
            {
                const ImVec2 cg = {rgp.x + construction_grid::glyph * 0.5f, rgp.y + line_h * 0.5f};
                const float  gr = construction_grid::glyph * 0.32f;
                cdl->AddLine({cg.x - gr, cg.y + gr * 0.7f}, {cg.x + gr, cg.y - gr * 0.7f}, rt.glyph_col,
                             rt.glyph_thick * 0.75f);
                ImGui::Dummy({construction_grid::glyph, line_h});
            }

            // Column 1: the name.
            ImGui::TableSetColumnIndex(1);
            const float name_w = std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x);
            ImGui::PushStyleColor(ImGuiCol_Text, palette::selection);
            construction_grid_text("build.road.name", rt.name, name_w, /*disabled=*/false);
            ImGui::PopStyleColor();
            cells.push_back(construction_cell(
                "name", rgp, construction_grid::glyph + construction_grid::pad * 2.0f + name_w,
                "Road tier " + std::to_string(static_cast<int>(rt.level))
                    + " of 3. A road is one crossing between two tiles."));

            // Column 2: one credit total, materials priced in - the figure the gate uses.
            ImGui::TableSetColumnIndex(2);
            const ImVec2 rcp = ImGui::GetCursorScreenPos();
            ImGui::TextDisabled("%s", fmt::abbreviate(static_cast<double>(road_capex)).c_str());
            {
                std::string goods;
                for (std::size_t i = 0; i < resource_count; ++i)
                    if (re.resource_build_cost[i] > 0.0f)
                    {
                        char qty[24];
                        std::snprintf(qty, sizeof qty, "%.0f ", static_cast<double>(re.resource_build_cost[i]));
                        goods += (goods.empty() ? std::string() : std::string(", ")) + qty
                                 + resource_name(static_cast<resource_type>(i));
                    }
                cells.push_back(construction_cell(
                    "cost", rcp, construction_grid::cost,
                    "A crossing costs " + std::to_string(static_cast<int>(road_capex)) + " cr"
                        + (goods.empty() ? std::string(".")
                                         : ", materials at this market's posted prices. Materials: "
                                               + goods + ".")));
            }

            // Columns 3 and 4 stay empty, and say why: a road makes no good, and a
            // crossing does not stack.
            ImGui::TableSetColumnIndex(3);
            {
                const ImVec2 pp = ImGui::GetCursorScreenPos();
                ImGui::Dummy({construction_grid::makes, line_h});
                cells.push_back(construction_cell("makes", pp, construction_grid::makes,
                                                  std::string("Makes no good, so the pip is empty.")));
            }
            ImGui::TableSetColumnIndex(4);
            {
                const ImVec2 kp = ImGui::GetCursorScreenPos();
                ImGui::Dummy({construction_grid::stack, line_h});
                cells.push_back(construction_cell(
                    "stack", kp, construction_grid::stack,
                    "A road does not stack. The rules admit "
                        + std::to_string(static_cast<int>(targets.size()))
                        + " crossings from this tile at this tier."));
            }

            // Column 5: the state mark, red when the ground refuses every side.
            ImGui::TableSetColumnIndex(5);
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                const bool   refused = targets.empty();
                const ImU32  mark = refused ? IM_COL32(230, 140, 140, 255) : IM_COL32(110, 116, 128, 255);
                icons::value_mark(cdl, {sp.x + construction_grid::state * 0.5f, sp.y + line_h * 0.5f},
                                  3.0f, mark);
                ImGui::Dummy({construction_grid::state, line_h});
                cells.push_back(construction_cell(
                    "state", sp, construction_grid::state,
                    refused ? std::string("Red: this tile offers no crossing at this tier. The Build "
                                          "press says why.")
                            : std::string("The ground offers a crossing at this tier."),
                    refused ? mark : 0u));
            }

            // Column 6: no bar. A road earns through what it connects.
            ImGui::TableSetColumnIndex(6);
            {
                const ImVec2 bp = ImGui::GetCursorScreenPos();
                ImGui::Dummy({construction_grid::bar, line_h});
                cells.push_back(construction_cell(
                    "bar", bp, construction_grid::bar,
                    std::string("No direct revenue: a road earns through what it connects, so the "
                                "column stays empty.")));
            }

            ImGui::TableSetColumnIndex(7);
            // THE PRESS ARMS. Always the same control in the same place: enabled
            // when the rules admit a crossing and the balance covers it, disabled
            // (never swapped for a sentence) when they do not. Pressing it while
            // this tier is already armed DISARMS it — the armed state is visible
            // on the canvas, so the standing Toggle rule applies to it.
            const bool armed    = (ui.construction.road_arm_tile == tile_id
                                   && ui.construction.road_arm_tier == rt.level);
            // BL-1379: A TILE WITH NOWHERE TO GO MUTES THE PRESS (construction.md
            // § "A tile with nowhere to go mutes the press", Ben 2026-10-18). The
            // first cut left this live on an empty target set, reasoning that
            // arming and lighting nothing said the refusal more quietly than a
            // sentence does; Ben overruled it, and he is right — a press that arms
            // and then does nothing teaches the player nothing about WHY, where a
            // dead control that explains itself does. So the empty set mutes the
            // press by the SAME mechanism affordability already used, and the
            // reason lives in this column's own explainer and nowhere else (never
            // back as a row of red text, which is what the grid moved away from).
            const bool can_arm  = affordable && !targets.empty();
            ImGui::BeginDisabled(!can_arm && !armed);
            const ImVec2 press_p = ImGui::GetCursorScreenPos();
            // "Stop", not "Cancel": the grid's press column is 44 px, and "Cancel" took all
            // of it before the frame's padding, so its last letter was cut.
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ui::px(4.0f, 0.0f));
            const bool road_pressed = ImGui::Button(armed ? "Stop" : "Build");
            ImGui::PopStyleVar();
            if (road_pressed)
            {
                if (armed)
                {
                    ui.construction.road_arm_tile = null_entity;
                }
                else
                {
                    ui.construction.road_arm_tile = tile_id;
                    ui.construction.road_arm_tier = rt.level;
                }
            }
            ImGui::EndDisabled();
            // The press's own rect, read while the button is still the last item.
            const ImVec2 press_sz  = ImGui::GetItemRectSize();
            const float  press_top = ImGui::GetWindowPos().y; // the centre must lie inside the list
            const bool   press_vis = ImGui::IsItemVisible()
                                  && press_p.y + press_sz.y * 0.5f > press_top
                                  && press_p.y + press_sz.y * 0.5f < press_top + ImGui::GetWindowHeight();
            // ONE SHORT EXPLAINER, ON THE PRESS, per construction.md's
            // per-column rule: what the two presses are, or which one thing is
            // missing. THE EXPLAINER IS THE ONLY PLACE THE REASON LIVES — the
            // muted press is silent on its own, so this column has to carry the
            // whole of why, and the three muted cases must not share a phrase:
            // a ground refusal does not read like a money one, and the player can
            // act on each differently.
            std::string why;
            // GROUND BEFORE MONEY. Where both refuse, the one that reads is the
            // one the player cannot fix by waiting: no funding ever opens a side
            // the rules will not cross.
            if (targets.empty() && !tile_carries_road)
                // BL-1348 (LOGISTICS.md § 4): a road is laid FROM a road. This tile carries
                // none, so there is nothing here to build out of -- a different refusal
                // from "nowhere left to go", and one the player can act on by bringing a
                // road to a neighbour first.
                why = "A road is laid from a road: this tile carries none, so there is "
                      "nowhere to cross from. Bring one to a neighbour first.";
            else if (targets.empty())
            {
                // BL-1379: the press is dead, not armed-and-silent, so the sentence says
                // what the ground refuses rather than what a press would show.
                //
                // BL-1385 (Ben, in play 2026-10-18): and it says WHICH ground rule
                // refused, asked of the rules rather than assumed. This sentence used to
                // be one sentence for every case - "every side is either already roaded
                // to this standard or one no crossing may take" - and it was simply not
                // true of the commonest case: a tile ANOTHER NATION holds, which a road
                // may cross into but never be built out of (BL-1357). A player reading it
                // would upgrade the tier, or look for an unroaded side, and neither can
                // ever work there.
                switch (ui::road_crossing_refusal(w, tile_id, rt.level, actor))
                {
                    case placement_rules::placement_reason::foreign_ground:
                        // BL-1406: the rule refuses ground that is not the player's
                        // nation's - ANOTHER nation's, or ground no nation holds
                        // (BL-1399, NATIONS.md § Own ground) - so the sentence says
                        // which, rather than naming a nation that is not there.
                        why = (w.tile_to_nation.count(tile_id) != 0)
                            ? "Another nation holds this tile. A road may cross INTO their "
                              "ground, but never be built out of it - so build from your "
                              "own side of the border."
                            : "No nation holds this tile. A road may cross INTO unowned "
                              "ground, but never be built out of it - so build from your "
                              "own ground.";
                        break;
                    case placement_rules::placement_reason::no_road_to_extend:
                        why = "A road is laid from a road: this tile carries none, so there "
                              "is nowhere to cross from. Bring one to a neighbour first.";
                        break;
                    case placement_rules::placement_reason::ocean:
                        why = "No side of this tile is a crossing: each one either has no "
                              "neighbour or is a side no cost walk can take.";
                        break;
                    default:
                        why = "Nowhere left to cross to from this tile at this tier: every "
                              "crossable side already stands at this standard or better. A "
                              "higher tier would raise them.";
                        break;
                }
            }
            else if (!affordable)
                why = "Can't afford it: the crossing charges "
                    + std::to_string(static_cast<int>(road_capex)) + " cr.";
            else if (armed)
                why = "Armed: press one of the highlighted tiles to lay the crossing to it. "
                      "A press anywhere else cancels.";
            else
                why = "Press, then press a highlighted neighbour - a road crosses between two "
                      "tiles, so it has to name which one.";
            cells.push_back(construction_cell("act", press_p, construction_grid::act, why));
            construction_column_card(rt.name, cells);

            {
                construction_controls::road_row pub;
                pub.fold      = "Road";
                pub.h         = row_h;
                pub.tier      = rt.level;
                pub.name      = rt.name;
                pub.cost      = road_capex;
                pub.enabled   = can_arm;
                pub.targets   = static_cast<int>(targets.size());
                pub.explainer = why;
                if (press_vis)
                {
                    pub.x = press_p.x + press_sz.x * 0.5f;
                    pub.y = press_p.y + press_sz.y * 0.5f;
                }
                ui.construction_ui.road_rows.push_back(std::move(pub));
            }

            ImGui::PopID();
        }
        if (road_grid)
            construction_end_grid();
        // BL-1255: rail track is the fold's state-industry row, which reads Railroad.
        if (road_fold)
        {
            draw_rail_rows(w, reg, ui, tile_id, row_h, rail_row::track);
            ImGui::TreePop();
        }
        // THE BUILD A ROAD DOOR lands here: the ledger scrolled so the Road fold ends at
        // its foot (Ben, 2026-11-25: "open the construction ledger scrolled to the bottom").
        if (ui.construction.scroll_to_roads > 0)
        {
            ImGui::SetScrollHereY(1.0f);
            --ui.construction.scroll_to_roads;
        }
    }


    // Hire (BL-324, moved onto the base by BL-325 S2) — the campaign roster
    // gated on the player corp's OWN stockpile/market access (unit_roster.hpp),
    // not this tile's deposit or placement rules; the tile now ALSO has to
    // carry the corp's own completed military_base (S2: hire is no longer
    // hire-anywhere). Beside Build rather than folded into it: hiring never
    // touches building slots or terrain validity, so it does not belong in the
    // candidate loop above.
    {
        bool has_muster_base = false;
        for (const auto& [bid, bc] : w.buildings)
        {
            if (bc.tile == tile_id && bc.type == building_type::military_base
                && bc.ticks_remaining <= 0 && !bc.decommissioned)
            {
                // BL-1406: the base must be the player ACTOR's (its nation's once
                // folded) — `owner_holds` reads either owner's asset list.
                if (owner_holds(w, viewing_seat(w), bid))
                    has_muster_base = true;
                break;
            }
        }
        const auto& table = unit_roster_table();
        auto avail = has_muster_base
            ? available_rows(w, viewing_seat(w), campaign_roster_band_for(reg.era()))
            : std::vector<const roster_row*>{};
        // BL-1437: the tile card hides obsolete types as the Military ledger's Recruit
        // does (MILITARY.md § Land — the classes).
        avail.erase(std::remove_if(avail.begin(), avail.end(), [&](const roster_row* r) {
                        return roster_row_obsolete(w, viewing_seat(w),
                                                   static_cast<std::uint16_t>(r - table.data()));
                    }),
                    avail.end());
        if (!avail.empty())
        {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Hire");
            ImGui::BeginChild("##hire_list", {0.0f, row_h * std::min<std::size_t>(avail.size(), 3)},
                              false, ImGuiWindowFlags_NoSavedSettings);
            for (const roster_row* row : avail)
            {
                const auto idx = static_cast<std::uint16_t>(row - table.data());
                ImGui::PushID(static_cast<int>(idx));
                ImGui::TextUnformatted(row->name);
                ImGui::SameLine(bar_w - style.WindowPadding.x - ui::px(70.0f));
                if (ImGui::Button("Hire", {ui::px(60.0f), 0.0f}))
                {
                    ui.construction.pending_hire_tile      = tile_id;
                    ui.construction.pending_hire_unit_type = idx;
                    ui.military.raise_row = -1; // the answer is this card's, not a ledger row's
                }
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::Spacing();
        }
    }

    ImGui::EndChild();
}

} // namespace ui
