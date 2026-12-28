#include "nation_generation.hpp" // BL-1617: nation_garrison_params
#include "state_industry.hpp"
#include "recruits.hpp" // refund_muster_recruits

#include "budget_system.hpp"   // compute_building_opex, body_mean_habitability
#include "construction.hpp"    // construct_state_building, construction_founding_capex
#include "economy_system.hpp" // extraction_nominal, extraction_method_need
#include "input_reach.hpp"     // recipe_inputs_supplied (the founding is chain-feasible)
#include "placement_rules.hpp" // is_water_tile
#include "market_clearing.hpp" // market_for_tile
#include "recipe_registry.hpp"
#include "world.hpp"
#include "trade.hpp"           // BL-1402: trade_reserve_of (the fold moves the reserve home)
#include "logistics.hpp"       // BL-1255: tile_touches_track, invalidate_logistics_caches
#include "logistic_points.hpp" // BL-1398: lp_source_network (a network node)
#include "lp_bill.hpp"         // BL-1843: lp_gate_bill - the haul bill inside the gate's bound
#include "unit_roster.hpp"     // BL-1452: resolve_unit_upkeep - the garrison wage in the running bill
#include "hex_neighbors.hpp"   // BL-1420: the open-sea test reads the six hex sides
#include <set>
#include <unordered_set>
#include <functional>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <memory>
#include <string>

const char* strategic_sector_name(strategic_sector s)
{
    switch (s)
    {
        case strategic_sector::none:      return "private";
        case strategic_sector::energy:    return "energy";
        case strategic_sector::steel:     return "steel";
        case strategic_sector::arms:      return "arms";
        case strategic_sector::transport: return "transport";
        case strategic_sector::space:     return "space";
    }
    return "private";
}

strategic_sector strategic_sector_of(const recipe_registry& reg, building_type type,
                                     std::uint16_t recipe)
{
    switch (type)
    {
        case building_type::port:
        case building_type::inland_logistics_hub:
        case building_type::railway_station: // BL-1255: rail is transport infrastructure
            return strategic_sector::transport;
        case building_type::launchpad:
            return strategic_sector::space;
        case building_type::processing_facility:
            break;
        default:
            return strategic_sector::none; // extraction and every passive type are private
    }
    const ::recipe* rc = reg.get_recipe(recipe);
    if (rc == nullptr)
        return strategic_sector::none;
    const auto makes = [rc](resource_type r) {
        return rc->outputs[static_cast<std::size_t>(r)] > 0.0f;
    };
    // Order is a tie-break only (no shipped recipe makes two of these): the
    // first sector named wins.
    // BL-1422: the five kit goods by kind are arms, as ordnance is.
    if (makes(resource_type::ordnance) || makes(resource_type::small_arms)
        || makes(resource_type::armoured_vehicles) || makes(resource_type::artillery_pieces)
        || makes(resource_type::guided_weapons) || makes(resource_type::drones)
        || makes(resource_type::airframes)  // BL-1436: the sixth kit good
        || makes(resource_type::ship_hulls)) // BL-1527: the seventh
        return strategic_sector::arms;
    if (makes(resource_type::spacecraft_components) || makes(resource_type::propellant))
        return strategic_sector::space;
    if (makes(resource_type::steel))
        return strategic_sector::steel;
    if (makes(resource_type::power) || makes(resource_type::refined_fuel))
        return strategic_sector::energy;
    return strategic_sector::none;
}

strategic_sector strategic_sector_of(const recipe_registry& reg, const building_component& b)
{
    return strategic_sector_of(reg, b.type, b.recipe);
}

bool state_runs(const recipe_registry& reg, building_type type, std::uint16_t recipe)
{
    // BL-1255: a railway station is state industry outright (LOGISTICS.md § 4c,
    // NATIONS.md § State industry) — it carries no corporation-only machinery:
    // the router reads every active station, whoever owns it.
    if (type == building_type::railway_station)
        return true;
    return type == building_type::processing_facility
        && strategic_sector_of(reg, type, recipe) != strategic_sector::none;
}

namespace {

/// BL-1420: the sea tiles of one body a lane can leave from, raster order, 1 = OPEN SEA.
/// A convoy sails water to water on the four cardinal steps and a lane is walked on them
/// (logistics.cpp, ocean_currents.cpp), while a port's reach is measured across all six
/// hex sides - so a pocket of sea joined to the rest only across a hex diagonal is "within
/// reach" of ports no lane or convoy can get to. Open sea is the largest four-way piece of
/// each six-way piece of sea (ties all open); a smaller piece is a pocket.
std::vector<std::uint8_t> open_sea_mask(world& w, entity_id body)
{
    std::vector<std::uint8_t> open;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return open;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const std::vector<entity_id>& grid = body_tile_grid(w, body);
    const int n = gw * gh;
    if (gw <= 0 || gh <= 0 || static_cast<int>(grid.size()) < n)
        return open;
    std::vector<std::uint8_t> sea(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i)
        if (const auto it = w.tiles.find(grid[static_cast<std::size_t>(i)]); it != w.tiles.end())
            sea[static_cast<std::size_t>(i)] = is_sea(it->second.substrate) ? 1 : 0;
    // Label pieces by flood, raster order: four-way, then six-way.
    const auto label = [&](bool hex, std::vector<int>& lab) {
        lab.assign(static_cast<std::size_t>(n), -1);
        int next = 0;
        std::vector<int> stack;
        for (int s = 0; s < n; ++s)
        {
            if (!sea[static_cast<std::size_t>(s)] || lab[static_cast<std::size_t>(s)] >= 0)
                continue;
            lab[static_cast<std::size_t>(s)] = next;
            stack.assign(1, s);
            while (!stack.empty())
            {
                const int u = stack.back();
                stack.pop_back();
                const int ux = u % gw, uy = u / gw;
                const int k = hex ? 6 : 4;
                for (int side = 0; side < k; ++side)
                {
                    int vx = 0, vy = 0;
                    if (hex)
                    {
                        const hex_neighbors::coord c = hex_neighbors::neighbour(ux, uy, side);
                        vx = c.gx;
                        vy = c.gy;
                    }
                    else
                    {
                        constexpr int dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
                        vx = ux + dx[side];
                        vy = uy + dy[side];
                    }
                    if (vy < 0 || vy >= gh)
                        continue;
                    const int v = vy * gw + ((vx % gw) + gw) % gw;
                    if (sea[static_cast<std::size_t>(v)] && lab[static_cast<std::size_t>(v)] < 0)
                    {
                        lab[static_cast<std::size_t>(v)] = next;
                        stack.push_back(v);
                    }
                }
            }
            ++next;
        }
        return next;
    };
    std::vector<int> l4, l6;
    const int n4 = label(false, l4);
    const int n6 = label(true, l6);
    std::vector<int> size4(static_cast<std::size_t>(n4), 0), best(static_cast<std::size_t>(n6), 0);
    for (int i = 0; i < n; ++i)
        if (sea[static_cast<std::size_t>(i)])
            ++size4[static_cast<std::size_t>(l4[static_cast<std::size_t>(i)])];
    for (int i = 0; i < n; ++i)
        if (sea[static_cast<std::size_t>(i)])
        {
            int& b = best[static_cast<std::size_t>(l6[static_cast<std::size_t>(i)])];
            b = std::max(b, size4[static_cast<std::size_t>(l4[static_cast<std::size_t>(i)])]);
        }
    open.assign(static_cast<std::size_t>(n), 0);
    for (int i = 0; i < n; ++i)
        if (sea[static_cast<std::size_t>(i)]
            && size4[static_cast<std::size_t>(l4[static_cast<std::size_t>(i)])]
                   == best[static_cast<std::size_t>(l6[static_cast<std::size_t>(i)])])
            open[static_cast<std::size_t>(i)] = 1;
    return open;
}

/// Whether land @p tile has an OPEN SEA tile (`open_sea_mask`) on one of its six hex sides.
bool opens_on_open_sea(world& w, entity_id tile, const std::vector<std::uint8_t>& open)
{
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end() || open.empty())
        return false;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return false;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    for (int side = 0; side < 6; ++side)
    {
        const hex_neighbors::coord c = hex_neighbors::neighbour(tit->second.grid_x, tit->second.grid_y, side);
        if (c.gy < 0 || c.gy >= gh)
            continue;
        const int v = c.gy * gw + ((c.gx % gw) + gw) % gw;
        if (static_cast<std::size_t>(v) < open.size() && open[static_cast<std::size_t>(v)])
            return true;
    }
    return false;
}

} // namespace

state_handover_report hand_over_state_industry(world& w, const recipe_registry& reg)
{
    state_handover_report out;

    std::vector<entity_id> nation_ids;
    for (const auto& [nid, nc] : w.nations)
    {
        (void)nc;
        if (is_major_nation(w, nid))
            nation_ids.push_back(nid);
    }
    std::sort(nation_ids.begin(), nation_ids.end());
    out.majors = static_cast<int>(nation_ids.size());
    const auto major = [&](entity_id n) {
        return n != null_entity && std::binary_search(nation_ids.begin(), nation_ids.end(), n);
    };

    // BL-1407: every building is already its ground nation's (charters own
    // nothing). A background charter's strategic building on a major's ground
    // is "passed" by leaving the charter's index — it counts as the state's
    // from here on (the foundings below, the order the close keeps) — and by
    // moving to the end of the nation's list, where the old handover put it.
    std::vector<entity_id> corp_ids;
    corp_ids.reserve(w.gen_charters.size());
    for (const auto& kv : w.gen_charters)
        corp_ids.push_back(kv.first);
    std::sort(corp_ids.begin(), corp_ids.end());

    for (const entity_id cid : corp_ids)
    {
        charter_holding& cc = w.gen_charters.at(cid);
        std::vector<entity_id> keep;
        keep.reserve(cc.assets.size());
        bool lost_any = false;
        for (const entity_id bid : cc.assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
            {
                keep.push_back(bid);
                continue;
            }
            const building_component& b = bit->second;
            const auto tn = w.tile_to_nation.find(b.tile);
            const entity_id ground = (tn != w.tile_to_nation.end()) ? tn->second : null_entity;
            const strategic_sector sec = strategic_sector_of(reg, b);
            if (!major(ground) || sec == strategic_sector::none)
            {
                keep.push_back(bid);
                continue;
            }
            if (!cc.is_background)
            {
                ++out.champion_kept; // a champion keeps its own, whatever the sector
                keep.push_back(bid);
                continue;
            }
            if (!state_runs(reg, b.type, b.recipe))
            {
                ++out.held_back; // corporation-only machinery: stays with the firm
                keep.push_back(bid);
                continue;
            }
            {
                std::vector<entity_id>& sa = w.nations.at(ground).state_assets;
                sa.erase(std::remove(sa.begin(), sa.end(), bid), sa.end());
                sa.push_back(bid);
            }
            ++out.passed;
            ++out.by_sector[static_cast<std::size_t>(sec)];
            lost_any = true;
        }
        if (!lost_any)
            continue;
        cc.assets = std::move(keep);
        if (cc.assets.empty())
            ++out.firms_emptied;
        // Re-seat an HQ that passed: the lowest-id building it still holds on
        // the HQ's body, else none (no border, as a corp with no home holdings).
        if (cc.hq_building != null_entity
            && std::find(cc.assets.begin(), cc.assets.end(), cc.hq_building) == cc.assets.end())
        {
            entity_id hq_body = null_entity;
            if (const auto hb = w.buildings.find(cc.hq_building); hb != w.buildings.end())
                if (const auto ht = w.tiles.find(hb->second.tile); ht != w.tiles.end())
                    hq_body = ht->second.body;
            entity_id best = null_entity;
            for (const entity_id bid : cc.assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                const auto tit = w.tiles.find(bit->second.tile);
                if (tit == w.tiles.end() || tit->second.body != hq_body)
                    continue;
                if (best == null_entity || bid < best)
                    best = bid;
            }
            cc.hq_building = best;
            if (best == null_entity)
                cc.influence_range = 0.0f;
        }
    }

    // ---- THE FOUNDING (Ben, 2026-10-14): every major still holding none ----
    {
        static const char* const k_found_recipes[] = {
            "steel", "steel_bessemer", "refined_fuel", "coal_power_plant",
            "oil_power_plant", "ordnance", "propellant_atmospheric"};
        std::vector<std::uint16_t> recipes;
        for (const char* rn : k_found_recipes)
        {
            const std::uint16_t rid = reg.recipe_id(rn);
            if (rid != no_recipe && reg.get_recipe(rid) != nullptr
                && state_runs(reg, building_type::processing_facility, rid))
                recipes.push_back(rid);
        }
        const float batches = reg.economics(building_type::processing_facility).base_rate * 0.5f;
        std::unique_ptr<input_reach> ir; // built on first use: a world fact, shared
        std::unique_ptr<input_reach> ir_local; // the same, reach = its own market only
        std::map<std::pair<entity_id, std::uint16_t>, bool> feasible_at; // (market, recipe)
        std::map<std::pair<entity_id, std::uint16_t>, bool> local_at;    // (market, recipe)
        // BL-1407: "holding none" counts the STATE's buildings — those no
        // charter's index lists (a charter's buildings are the nation's too, but
        // the founding was always for a major the charters left without one).
        std::unordered_set<entity_id> chartered;
        for (const auto& [cid, cc] : w.gen_charters)
            chartered.insert(cc.assets.begin(), cc.assets.end());
        const auto holds_state = [&](entity_id nid) {
            for (const entity_id bid : w.nations.at(nid).state_assets)
                if (chartered.count(bid) == 0)
                    return true;
            return false;
        };
        for (const entity_id nid : nation_ids)
        {
            if (holds_state(nid))
                continue;
            state_founding f;
            f.nation = nid;
            const std::vector<entity_id> tiles = w.nations.at(nid).tiles; // territory order
            // Sprint 53 economy pass (G1b): THREE passes, nearest its feed first
            // -- the charter's own order (CORPORATION_GENERATION.md, "the recipe
            // bends before the building goes": own market, then reach). Pass 0
            // founds only where its OWN market makes every input (no trade route
            // to wait on: a founded plant opens with no stock, and one fed only
            // by trade starved through the haul's lead time and was idled in the
            // settle's first quarters); pass 1 where the chain runs by reach;
            // pass 2 anywhere (unchanged: every major founds one).
            for (int pass = 0; pass < 3 && f.building == null_entity; ++pass)
                for (const std::uint16_t rid : recipes)
                {
                    if (f.building != null_entity) break;
                    const ::recipe& rc = *reg.get_recipe(rid);
                    for (const entity_id tile : tiles)
                    {
                        const auto tit = w.tiles.find(tile);
                        if (tit == w.tiles.end() || placement_rules::is_water_tile(tit->second.substrate))
                            continue;
                        if (!recipe_runs_at_tile(w, rc, tile))
                            continue;
                        bool feasible = false;
                        bool local    = false;
                        if (const entity_id mid = market_for_tile(w, tile); mid != null_entity)
                        {
                            const auto key = std::make_pair(mid, rid);
                            if (pass == 0)
                            {
                                auto lit = local_at.find(key);
                                if (lit == local_at.end())
                                {
                                    if (!ir_local)
                                    {
                                        ir_local = std::make_unique<input_reach>(make_input_reach(w, reg));
                                        ir_local->same_market_only = true;
                                    }
                                    lit = local_at.emplace(key, recipe_inputs_supplied(
                                              w, reg, *ir_local, mid, rc, batches, null_entity)).first;
                                }
                                local = lit->second;
                            }
                            auto fit = feasible_at.find(key);
                            if (fit == feasible_at.end())
                            {
                                if (!ir) ir = std::make_unique<input_reach>(make_input_reach(w, reg));
                                fit = feasible_at.emplace(key, recipe_inputs_supplied(
                                          w, reg, *ir, mid, rc, batches, null_entity)).first;
                            }
                            feasible = fit->second;
                        }
                        if (pass == 0 && !local)
                            continue; // pass 0 founds only where its own market feeds it
                        if (pass == 1 && !feasible)
                            continue; // pass 1 founds only where the chain runs
                        // ONE METHOD PER STACK (BL-1641): where the tile already
                        // stands this product, the build door seats the founding on
                        // the stack's method, so that is the method priced and
                        // recorded - the founding is what actually stands.
                        std::uint16_t seated = rid;
                        if (const std::uint16_t sm = product_stack_method(w, reg, tile, rid);
                            sm != no_recipe)
                            seated = sm;
                        const recipe& seated_rc = reg.get_recipe(seated) != nullptr ? *reg.get_recipe(seated) : rc;
                        const float price = construction_founding_capex(w, reg, tile, building_type::processing_facility,
                                                               resource_type::iron_ore, seated);
                        entity_id built = null_entity;
                        if (construct_state_building(w, reg, nid, tile, rid, built, /*founding=*/true)
                            != construction_result::placed)
                            continue;
                        building_component& b = w.buildings.at(built);
                        b.ticks_remaining       = 0; // founded standing, as every generation holding
                        b.construction_progress = 0.0f;
                        nation_component& nc = w.nations.at(nid);
                        const float paid = std::min(std::max(0.0f, nc.treasury), price);
                        nc.treasury        -= paid;
                        b.construction_paid = paid;
                        f.building = built;
                        f.recipe   = w.buildings.at(built).recipe; // the seated method (== seated)
                        f.chain_feasible = feasible;
                        f.price    = price;
                        f.paid     = paid;
                        if (ir) input_reach_invalidate(*ir);
                        if (ir_local) input_reach_invalidate(*ir_local);
                        local_at.clear(); // the founded plant now draws: ask its market again
                        // Recorded as a state charter (the history log).
                        world_history_entry e;
                        e.timestamp = w.current_day_tick;
                        e.topic     = history_topic::agency;
                        e.body      = tit->second.body;
                        e.corp      = nid; // BL-1407: the nation acts
                        e.event     = "State charter: " + nc.name + " founds a state " + seated_rc.display_name
                                    + " (" + strategic_sector_name(strategic_sector_of(reg, b)) + ")"
                                    + (paid < price ? ", its treasury short of the price" : "");
                        w.history_log.push_back(std::move(e));
                        f.history_index = w.history_log.size() - 1;
                        break;
                    }
                }
            out.founded.push_back(f);
        }
    }

    // ---- THE COASTAL SEAT'S PORT (NATIONS.md § State industry, Ben 2026-10-14) ----
    // A major whose capital stands on the coast holds a port as state industry
    // (transport infrastructure is a strategic sector), and the state carries
    // the trade machinery it needs: its points are the nation's, and the trade
    // pass ships them under the nation's id (trade.cpp). One per such major,
    // unless it already holds one; sited on the coastal tile of its own ground
    // nearest the capital (Chebyshev on the grid, ties to territory order),
    // founded standing and paid like the founding above.
    std::unordered_set<entity_id> chartered_ports; // BL-1407: a charter's port is not the state's
    for (const auto& [cid, cc] : w.gen_charters)
        chartered_ports.insert(cc.assets.begin(), cc.assets.end());
    std::map<entity_id, std::vector<std::uint8_t>> open_sea; // body -> open_sea_mask (BL-1420)
    constexpr int k_pocket_rank = 1 << 20; // ranks every pocket site after every open one
    for (const entity_id nid : nation_ids)
    {
        nation_component& nc = w.nations.at(nid);
        const auto cap = w.tiles.find(nc.capital_tile);
        if (cap == w.tiles.end() || !placement_rules::is_coastal(w, nc.capital_tile))
            continue;
        bool has_port = false;
        for (const entity_id bid : nc.state_assets)
            if (const auto bit = w.buildings.find(bid);
                bit != w.buildings.end() && bit->second.type == building_type::port
                && chartered_ports.count(bid) == 0)
                has_port = true;
        if (has_port)
            continue;
        std::vector<std::pair<int, entity_id>> sites; // (distance, tile), territory order kept by stable sort
        for (const entity_id tile : nc.tiles)
        {
            const auto tit = w.tiles.find(tile);
            if (tit == w.tiles.end() || tit->second.body != cap->second.body
                || placement_rules::is_water_tile(tit->second.substrate)
                || !placement_rules::is_coastal(w, tile))
                continue;
            const int d = std::max(std::abs(tit->second.grid_x - cap->second.grid_x),
                                   std::abs(tit->second.grid_y - cap->second.grid_y));
            sites.emplace_back(d, tile);
        }
        // BL-1420: a site opening on the OPEN SEA first - a port in a pocket only a hex
        // diagonal joins to the sea counts its neighbours within reach and can lay no lane
        // to them. A pocket site is taken only where the nation has no other coast.
        auto oit = open_sea.find(cap->second.body);
        if (oit == open_sea.end())
            oit = open_sea.emplace(cap->second.body, open_sea_mask(w, cap->second.body)).first;
        for (auto& [d, tile] : sites)
            if (!opens_on_open_sea(w, tile, oit->second))
                d += k_pocket_rank;
        std::stable_sort(sites.begin(), sites.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        entity_id built = null_entity;
        state_port_founding pf;
        pf.nation = nid;
        for (const auto& [d, tile] : sites)
        {
            (void)d;
            if (construct_state_port(w, reg, nid, tile, built, /*founding=*/true)
                != construction_result::placed)
                continue;
            building_component& b = w.buildings.at(built);
            b.ticks_remaining       = 0; // founded standing, as every generation holding
            b.construction_progress = 0.0f;
            const float price = construction_founding_capex(w, reg, tile, building_type::port, resource_type::iron_ore);
            const float paid  = std::min(std::max(0.0f, nc.treasury), price);
            nc.treasury        -= paid;
            b.construction_paid = paid;
            invalidate_logistics_caches(w); // a new supply anchor
            world_history_entry e;
            e.timestamp = w.current_day_tick;
            e.topic     = history_topic::agency;
            e.body      = cap->second.body;
            e.corp      = nid; // BL-1407: the nation acts
            e.event     = "State charter: " + nc.name + " founds a state port at its coastal seat"
                        + std::string(paid < price ? ", its treasury short of the price" : "");
            w.history_log.push_back(std::move(e));
            pf.building      = built;
            pf.price         = price;
            pf.paid          = paid;
            pf.history_index = w.history_log.size() - 1;
            break;
        }
        if (built != null_entity) { ++out.ports_founded; out.port_buildings.push_back(built); out.ports.push_back(pf); }
        else ++out.ports_unplaced;
    }

    for (const entity_id nid : nation_ids)
        out.per_nation.emplace_back(nid, static_cast<int>(w.nations.at(nid).state_assets.size()));
    return out;
}

// ---------------------------------------------------------------------------
// THE ONE GATE WALK (BL-1386 review): the funding gate, the first tick's bill
// the foundings' reserve reads, and the gate's idle set the Logistic Point
// coverage reads all walk the same nations in the same order, the same
// buildings in the same order, with the same headroom -- here, once -- so the
// reserve and the LP report can never drift from the gate.
// ---------------------------------------------------------------------------
namespace {

/// A hair of headroom on every bound: the tick's float sums group the same
/// terms differently from the bound's, so an exactly-fitting bound could leave
/// the treasury an ULP below zero after settlement.
constexpr float k_state_gate_headroom = 1.0005f;

/// What the gate commits for one state building.
float gate_bound(const world& w, const recipe_registry& reg, const building_component& b)
{
    return state_building_cost_bound(w, reg, b) * k_state_gate_headroom;
}

/// What the gate commits for a nation's track.
float gate_track_bill(const recipe_registry& reg, int tiles)
{
    return reg.rail().track_upkeep_per_tile * static_cast<float>(tiles) * k_state_gate_headroom;
}

/// Per owner nation, its track tiles.
std::map<entity_id, int> gate_rail_tiles(const world& w)
{
    std::map<entity_id, int> out;
    for (const auto& [tile, owner] : w.rail_track)
    {
        (void)tile;
        if (owner != null_entity && w.nations.count(owner) != 0)
            ++out[owner];
    }
    return out;
}

/// The nations the gate walks: those with state industry or track, ascending.
std::vector<entity_id> gate_nations(const world& w, const std::map<entity_id, int>& rail_tiles)
{
    std::vector<entity_id> ids;
    for (const auto& [nid, nc] : w.nations)
        if (!nc.state_assets.empty() || rail_tiles.count(nid) != 0)
            ids.push_back(nid);
    std::sort(ids.begin(), ids.end());
    return ids;
}

/// One nation's buildings, ONE PASS: the network nodes (@p nodes true) or every other
/// state building, in stored order. A bound that fits comes off what is left, one that
/// does not idles. NETWORK NODES FIRST (Ben, 2026-10-22; NATIONS.md § State industry): the
/// hubs, stations and ports are paid for before the plants that draw them. @p bill_of(bid,
/// building) is the building's Logistic Point bill bound (BL-1843 fix round), added to its
/// running bound under the same headroom. `on(bid, building, bound, fits)` sees each;
/// returns what is left. `W` is `world` or `const world`.
template <class W, class Bill, class On>
float gate_walk_pass(W& w, const recipe_registry& reg, const nation_component& nc, float left, bool nodes,
                     Bill&& bill_of, On&& on)
{
    for (const entity_id bid : nc.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        lp_network net;
        if (lp_source_network(bit->second.type, net) != nodes)
            continue;
        // THE CAPITAL'S SOURCE RUNS FREE (Ben, 2026-10-29; LOGISTICS.md § Every capital
        // holds a source): its bound is 0, so it always fits, the gate never idles it,
        // and `state_first_tick_bill` counts it at 0.
        float bound = capital_free_source(w, bid) ? 0.0f : gate_bound(w, reg, bit->second);
        if (!nodes)
        {
            const float bill = bill_of(bid, bit->second);
            if (bill > 0.0f && std::isfinite(bill))
                bound += bill * k_state_gate_headroom;
        }
        bool fits = std::isfinite(bound) && bound <= left;
        if (fits)
            left -= bound;
        // A SITE NEVER WAITS ON MONEY (Ben, 2026-12-28; FINANCE.md § The money loop): what it
        // draws past the treasury drives the treasury below zero. It takes nothing from what
        // is left, so it idles no other building this tick. The settle keeps the old rule: a
        // nation there builds only from surplus.
        else if (std::isfinite(bound) && bit->second.ticks_remaining > 0 && !w.settle_build_gate)
            fits = true;
        on(bid, bit->second, bound, fits);
    }
    return left;
}

/// One nation's buildings, both passes, nodes first, with no Logistic Point bill: the
/// read-only twins' walk (`state_first_tick_bill`, `state_gate_would_idle`).
template <class W, class On>
float gate_walk_buildings(W& w, const recipe_registry& reg, const nation_component& nc, float left, On&& on)
{
    const auto no_bill = [](entity_id, const building_component&) { return 0.0f; };
    left = gate_walk_pass(w, reg, nc, left, true, no_bill, on);
    return gate_walk_pass(w, reg, nc, left, false, no_bill, on);
}

/// BL-1482 (broke nation spiral; FINANCE.md, "Earners keep running", Ben
/// 2026-11-04): what @p b would earn in one tick if it ran - each good it makes,
/// at its own staffing and supply factor (`building_output`'s nominal reading),
/// at its market's POSTED price, the price its bound bills inputs at. 0 for a
/// building that makes no good (a node, a marketplace's points, a school) or has
/// no shelf.
float gate_run_earnings(const world& w, const recipe_registry& reg, entity_id bid,
                        const building_component& b)
{
    if (b.type != building_type::processing_facility && b.type != building_type::extraction_site)
        return 0.0f;
    const entity_id mid = market_for_tile(w, b.tile);
    if (mid == null_entity)
        return 0.0f;
    const auto mit = w.markets.find(mid);
    if (mit == w.markets.end())
        return 0.0f;
    float earn = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        const float q = building_output(w, reg, bid, b, r, nullptr);
        if (q > 0.0f)
            earn += q * posted_price(mit->second, r);
    }
    return std::isfinite(earn) ? earn : 0.0f;
}

/// EARNERS KEEP RUNNING (BL-1482). For a nation whose treasury is under one
/// credit, of the buildings the gate walk would idle (@p idled: (building,
/// bound), in walk order), the ones that earn more than their bound
/// (`gate_run_earnings` > bound), taken cheapest bound first - ties by building
/// id - and admitted while the admitted set's summed bound stays within its
/// summed earnings. Returns the admitted (building, bound), in admission order.
/// Pure; the gate and its read-only twin both call it, so they cannot drift.
template <class W>
std::vector<std::pair<entity_id, float>> gate_earners_at_zero(
    W& w, const recipe_registry& reg, const nation_component& nc,
    const std::vector<std::pair<entity_id, float>>& idled)
{
    std::vector<std::pair<entity_id, float>> out;
    if (!(nc.treasury < 1.0f))
        return out;
    struct earner { entity_id bid; float bound; float earn; };
    std::vector<earner> cand;
    for (const auto& [bid, bound] : idled)
    {
        if (!std::isfinite(bound))
            continue;
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end())
            continue;
        const building_component& b = bit->second;
        if (b.decommissioned || b.ticks_remaining > 0)
            continue; // not running: nothing to earn with
        const float earn = gate_run_earnings(w, reg, bid, b);
        if (earn > bound)
            cand.push_back({ bid, bound, earn });
    }
    std::sort(cand.begin(), cand.end(), [](const earner& a, const earner& b) {
        return a.bound != b.bound ? a.bound < b.bound : a.bid < b.bid;
    });
    float bill = 0.0f, earned = 0.0f;
    for (const earner& e : cand)
    {
        if (bill + e.bound > earned + e.earn)
            continue;
        bill   += e.bound;
        earned += e.earn;
        out.emplace_back(e.bid, e.bound);
    }
    return out;
}

} // namespace

bool state_commit_change(world& w, const recipe_registry& reg, entity_id nation,
                         const building_component& before, const building_component& after,
                         float extra_bill, float* extra_committed)
{
    if (extra_committed != nullptr)
        *extra_committed = 0.0f;
    if (before.state_idle)
        return true; // unfunded this tick: it runs nothing whatever changes
    // BL-1452: the capital's free source commits no delta - it is bound at 0 whatever
    // changes. `before` is the stored building (every caller passes it), so it is found
    // by address among the nation's own.
    if (const auto nit = w.nations.find(nation); nit != w.nations.end())
        for (const entity_id bid : nit->second.state_assets)
            if (const auto it = w.buildings.find(bid); it != w.buildings.end() && &it->second == &before)
            {
                if (capital_free_source(w, bid))
                    return true;
                break;
            }
    const float delta = gate_bound(w, reg, after) - gate_bound(w, reg, before); // the gate's own headroom
    // BL-1843 fix round: the change's haul bill increase rides with it, same headroom.
    const float bill  = (extra_bill > 0.0f && std::isfinite(extra_bill)) ? extra_bill * k_state_gate_headroom : 0.0f;
    const float total = std::max(0.0f, delta) + bill;
    if (!(total > 0.0f))
        return true;
    // RUNNING A PLANT IS NOT BUILDING ONE. The settle's "builds only from surplus" (Ben,
    // 2026-10-29) caps builds; read here too, it let a dial switch a plant off and never on:
    // a nation under its opening chest has no surplus, so every raise and resume was refused
    // and its grid stayed dark. A standing plant is staffed out of the treasury itself, what
    // this tick has committed and the garrison's pending wage kept back.
    float room = purse_room_ungated_of(w, nation);
    if (const auto wit = w.settle_wage.find(nation); w.settle_build_gate && wit != w.settle_wage.end())
        room = std::max(0.0f, room - wit->second);
    if (!std::isfinite(total) || total > room)
        return false;
    w.state_ledger[nation].committed += total;
    if (extra_committed != nullptr)
        *extra_committed = bill;
    return true;
}

void print_state_handover(const state_handover_report& r)
{
    std::printf("[state_industry] %d major(s): %d building(s) passed to the state "
                "(energy %d, steel %d, arms %d, transport %d, space %d); %d held back "
                "(corporation-only machinery), %d kept by champions, %d firm(s) left empty;",
                r.majors, r.passed,
                r.by_sector[static_cast<std::size_t>(strategic_sector::energy)],
                r.by_sector[static_cast<std::size_t>(strategic_sector::steel)],
                r.by_sector[static_cast<std::size_t>(strategic_sector::arms)],
                r.by_sector[static_cast<std::size_t>(strategic_sector::transport)],
                r.by_sector[static_cast<std::size_t>(strategic_sector::space)],
                r.held_back, r.champion_kept, r.firms_emptied);
    int founded = 0, unfounded = 0, infeasible = 0;
    float short_by = 0.0f;
    for (const state_founding& f : r.founded)
    {
        if (f.building == null_entity) { ++unfounded; continue; }
        ++founded;
        if (!f.chain_feasible) ++infeasible;
        short_by += f.price - f.paid;
    }
    std::printf(" %d state port(s) at coastal seats (%d with no ground);", r.ports_founded, r.ports_unplaced);
    std::printf(" %d founded (%d not chain-feasible, %d with nowhere to stand; treasuries short %.1f);",
                founded, infeasible, unfounded, static_cast<double>(short_by));

    for (const auto& [nid, n] : r.per_nation)
        std::printf(" nation %u:%d", static_cast<unsigned>(nid), n);
    std::printf("\n");
    std::fflush(stdout);
}

float state_building_cost_bound(const world& w, const recipe_registry& reg,
                                const building_component& b)
{
    const auto tit = w.tiles.find(b.tile);
    const entity_id body = (tit != w.tiles.end()) ? tit->second.body : null_entity;
    const building_economics& e = reg.economics(b.type);

    // Maintenance and wages at a full labour grant: every grant the tick hands
    // out is <= 1 (economy_system.cpp's pools), so this is the most it pays.
    const float hab = (body != null_entity) ? body_mean_habitability(w, body) : 1.0f;
    const building_opex ox = compute_building_opex(b, reg, 1.0f, hab);
    float bound = ox.maintenance + ox.wages;

    const entity_id mid = market_for_tile(w, b.tile);
    const market_component* m = nullptr;
    if (mid != null_entity)
        if (const auto mit = w.markets.find(mid); mit != w.markets.end())
            m = &mit->second;
    if (m == nullptr)
        return bound; // no shelf: nothing can be bought, so nothing is billed

    const auto shelf_cost = [&](const std::array<float, resource_count>& qty) {
        float c = 0.0f;
        for (std::size_t r = 0; r < resource_count; ++r)
            if (qty[r] > 0.0f)
                c += qty[r] * posted_price(*m, r);
        return c;
    };

    if (b.ticks_remaining > 0 || b.build_arrears_milli > 0)
    {
        // CONSTRUCTION'S MONEY THIS TICK (Ben, 2026-10-25; PRODUCTION.md
        // § Construction is measured in days): the flat build cost was paid once, at
        // placement, so no credits fall due here. What this tick's draw bills is
        // the materials OWED in arrears — the days built since the last tick plus
        // any shortfall carried (run_construction's row) — at
        // the shelf's posted price. Exact: the debt is known when the gate runs
        // (the quarter is closed first). The quarter ahead draws nothing now.
        const float duration = e.build_duration_ticks;
        if (duration > 0.0f && b.build_arrears_milli > 0)
        {
            const float share = static_cast<float>(b.build_arrears_milli)
                              / (1000.0f * static_cast<float>(k_construction_quarter_days));
            const auto row = reg.site_build_cost(b);
            std::array<float, resource_count> need{};
            for (std::size_t r = 0; r < resource_count; ++r)
                need[r] = row[r] / duration * share;
            bound += shelf_cost(need);
        }
        if (b.ticks_remaining > 0)
            return bound;
    }
    if (b.decommissioned)
        return bound; // idle floor only: no inputs, no upkeep goods

    // A full run's inputs: run_processing's batch count at a grant of 1 (the
    // same expression as economy_system.cpp's processing_batches_full).
    if (b.type == building_type::processing_facility)
        if (const ::recipe* rc = reg.get_recipe(b.recipe); rc != nullptr)
        {
            const float wt_scalar = std::clamp(b.workforce_target / 100.0f, 0.0f, 2.0f);
            const float batches   = reg.economics(building_type::processing_facility).base_rate
                                  * b.workforce_assigned * 1.0f * wt_scalar * building_supply_scalar(b)
                                  * [&] {
                                        const auto own = w.tile_to_nation.find(b.tile);
                                        return processing_throughput(w, own != w.tile_to_nation.end() ? own->second : null_entity, *rc);
                                    }();
            std::array<float, resource_count> need{};
            for (std::size_t r = 0; r < resource_count; ++r)
                need[r] = rc->inputs[r] * batches;
            bound += shelf_cost(need);
        }

    // A method's inputs at a full fill (PRODUCTION.md § Extraction methods, BL-1867).
    if (b.type == building_type::extraction_site)
        if (const ::recipe* m2 = reg.extraction_method(b.recipe); m2 != nullptr)
        {
            const auto  oit  = w.tile_to_nation.find(b.tile); // its owner's nodes set its rate
            const float root = extraction_nominal(w, reg, b, 1.0f,
                                                  oit != w.tile_to_nation.end() ? oit->second : null_entity);
            bound += extraction_method_input_cost(w, reg, *m, *m2, std::max(0.0f, root), 1.0f); // imports priced
        }

    // The upkeep goods basket (run_building_upkeep), billed at this market.
    bound += shelf_cost(building_upkeep_goods(reg.building_upkeep(), b.type, reg.era()));
    return bound;
}

void plan_state_funding(world& w, const recipe_registry& reg, std::map<entity_id, float>* bill_reserved,
                        std::shared_ptr<lp_route_cache>* routes_out,
                        const std::function<std::map<entity_id, float>(lp_route_cache&)>& unit_bills)
{
    w.state_ledger.clear();
    if (bill_reserved != nullptr)
        bill_reserved->clear();
    // BL-1255 fix round (review 6): OWNERSHIP FOLLOWS TERRITORY. Track on ground
    // that changed hands passes to the new holder's state (or a minor's firm) —
    // and ownerless track to the owner nearest along the line — before the gate
    // reads who owes its upkeep. A no-op on a world with no rail.
    assign_rail_owners(w);
    // BL-1255: per owner, its track tiles (for the gate below).
    const std::map<entity_id, int> rail_tiles_of = gate_rail_tiles(w);
    const std::set<entity_id> rail_idle_before = w.rail_idle;
    w.rail_idle.clear();
    bool station_flipped = false;
    const std::vector<entity_id> nation_ids = gate_nations(w, rail_tiles_of);

    // Per nation: what is left of its treasury, and the buildings it idled (BL-1482).
    std::map<entity_id, float> left_of;
    std::map<entity_id, std::vector<std::pair<entity_id, float>>> idled_of;
    const auto on_for = [&](entity_id nid) {
        return [&w, &station_flipped, &idled_of, nid](entity_id bid, building_component& b, float bound, bool fits) {
            world::state_tick_ledger& led = w.state_ledger[nid];
            const bool was_idle = b.state_idle;
            if (fits)
            {
                led.committed += bound;
                b.state_idle   = false;
                ++led.funded;
            }
            else
            {
                b.state_idle = true;
                ++led.idled;
                idled_of[nid].emplace_back(bid, bound);
            }
            // BL-1255 (review 3): an idle station carries nothing, so its
            // flip stales the rail network.
            if (b.type == building_type::railway_station && b.state_idle != was_idle)
                station_flipped = true;
        };
    };
    const auto no_bill = [](entity_id, const building_component&) { return 0.0f; };

    // 1. EVERY NATION'S NETWORK NODES (THE ONE GATE WALK's first pass, gate_walk_pass).
    // Each nation spends only its own treasury, so walking every nation's nodes before
    // any nation's plants funds exactly what the per-nation order funded; it is done so
    // that the depot cover and the rail network the bills below are quoted under are the
    // ones this tick runs (BL-1843 fix round).
    for (const entity_id nid : nation_ids)
    {
        const nation_component& nc = w.nations.at(nid);
        w.state_ledger[nid].treasury_open = nc.treasury;
        left_of[nid] = gate_walk_pass(w, reg, nc, std::max(0.0f, nc.treasury), /*nodes=*/true, no_bill, on_for(nid));
    }
    if (station_flipped)
    {
        w.rail_networks.clear();
        bump_logistics_cache_generation(w);
    }

    // 2. EVERY NATION'S OTHER BUILDINGS, each bound carrying its LOGISTIC POINT BILL
    // (BL-1843 fix round; LOGISTICS.md § The bill): a building is funded with its bill
    // or not at all, so the same rule decides who runs. The tick's shared route cache is
    // opened FRESH here, on the nodes just decided, at the first bill asked.
    std::shared_ptr<lp_route_cache> routes;

    // 1b. THE UNITS ARE PAID FIRST (Ben, 2026-12-08, NR-1370; NR-917 kept; LOGISTICS.md § A
    // unit pays its haul from the nearest road): before any producer is funded, each
    // nation's units' supply bill - previewed on the tick's routes, the nodes just decided -
    // is held back out of what the nodes left, committed like any funded cost. The bill
    // pass pays out of it and the economy step releases the rest.
    if (unit_bills)
    {
        routes = lp_tick_routes(w, &reg, /*fresh=*/true);
        const std::map<entity_id, float> bills = unit_bills(*routes);
        for (const entity_id nid : nation_ids)
        {
            const auto bit = bills.find(nid);
            if (bit == bills.end() || !(bit->second > 0.0f) || !std::isfinite(bit->second))
                continue;
            const float held = std::min(bit->second, std::max(0.0f, left_of[nid]));
            if (!(held > 0.0f))
                continue;
            world::state_tick_ledger& led = w.state_ledger[nid];
            led.unit_supply_reserved = held;
            led.committed           += held;
            left_of[nid]            -= held;
        }
    }
    for (const entity_id nid : nation_ids)
    {
        const nation_component& nc = w.nations.at(nid);
        const auto bill_of = [&](entity_id bid, const building_component& b) {
            if ((b.type != building_type::extraction_site && b.type != building_type::processing_facility)
                || b.ticks_remaining > 0 || b.decommissioned)
                return 0.0f;
            if (routes == nullptr)
                routes = lp_tick_routes(w, &reg, /*fresh=*/true);
            const float bill = lp_gate_bill(w, reg, *routes, b, nid);
            if (bill_reserved != nullptr && bill > 0.0f)
                (*bill_reserved)[bid] = bill * k_state_gate_headroom;
            return bill;
        };
        left_of[nid] = gate_walk_pass(w, reg, nc, left_of[nid], /*nodes=*/false, bill_of, on_for(nid));
        world::state_tick_ledger& led = w.state_ledger[nid];
        // BL-1482 (FINANCE.md, "Earners keep running", Ben 2026-11-04): at a
        // treasury under one credit, the buildings that pay for themselves run
        // anyway, so income restarts. Committed like any funded building - its bill
        // included (BL-1843 fix round) - the uncommitted treasury then reads 0, so
        // nothing else spends against it. Only goods-makers are admitted, so no
        // station flips here.
        std::set<entity_id> admitted;
        for (const auto& [bid, bound] : gate_earners_at_zero(w, reg, nc, idled_of[nid]))
        {
            building_component& b = w.buildings.at(bid);
            b.state_idle   = false;
            led.committed += bound;
            ++led.funded;
            --led.idled;
            admitted.insert(bid);
        }
        // A building that idles was committed nothing, its bill included: no reservation.
        if (bill_reserved != nullptr)
            for (const auto& [bid, bound] : idled_of[nid])
            {
                (void)bound;
                if (admitted.count(bid) == 0)
                    bill_reserved->erase(bid);
            }
        // BL-1255 fix round (review 2; Ben's state rule "a losing building idles,
        // never debt"): THE TRACK'S UPKEEP IS FUNDED HERE, after the nation's
        // buildings. Funded: committed, and apply_budget charges it. Not: the
        // nation's track IDLES for the tick (`world::rail_idle`) — no rail route
        // runs over it — and pays nothing.
        if (const auto rt = rail_tiles_of.find(nid); rt != rail_tiles_of.end())
        {
            const float bill = gate_track_bill(reg, rt->second);
            if (std::isfinite(bill) && bill <= left_of[nid])
            {
                left_of[nid]  -= bill;
                led.committed += bill;
            }
            else
                w.rail_idle.insert(nid);
        }
    }
    if (w.rail_idle != rail_idle_before)
    {
        w.rail_networks.clear();
        bump_logistics_cache_generation(w);
    }
    if (routes_out != nullptr)
        *routes_out = routes;
}

float state_uncommitted_treasury(const world& w, entity_id nation)
{
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0.0f;
    float committed = 0.0f;
    if (const auto lit = w.state_ledger.find(nation); lit != w.state_ledger.end())
        committed = lit->second.committed;
    // BL-1452 (Ben, 2026-10-29): IN THE SETTLE A NATION BUILDS ONLY FROM SURPLUS - what
    // it has gained since the settle began, never the chest it opened on. The scorer
    // acts before this step's bills are paid, so what is already committed AND this
    // step's pending garrison wage are kept back too: max(0, treasury - committed -
    // wage - chest). The same reading as `purse_room_of` (world.cpp).
    (void)committed;
    return purse_room_of(w, nation);
}

namespace {

/// A source that may hold the free status: the capital's GENERATED type (an inland
/// logistics hub), complete and not decommissioned. A costlier node rebuilt on the
/// capital buys no free upgrade, and a dead hub holds nothing.
bool free_source_candidate(const building_component& b)
{
    return b.type == building_type::inland_logistics_hub && b.ticks_remaining <= 0
        && !b.decommissioned;
}

} // namespace

bool capital_free_source(const world& w, entity_id building)
{
    // THE ONE SOURCE STANDING ON ITS NATION'S CAPITAL: the lowest-id running inland
    // logistics hub its nation holds on the capital tile. None standing: nothing is free.
    const auto bit = w.buildings.find(building);
    if (bit == w.buildings.end() || !free_source_candidate(bit->second))
        return false;
    const auto own = w.tile_to_nation.find(bit->second.tile);
    if (own == w.tile_to_nation.end())
        return false;
    const auto nit = w.nations.find(own->second);
    if (nit == w.nations.end())
        return false;
    // BL-1601 (NATIONS.md § Off-world bases): a base is its nation's capital on its
    // body, so the one source on it runs free as the home capital's does.
    if (nit->second.capital_tile != bit->second.tile)
    {
        if (w.offworld_bases.empty())
            return false;
        const auto bt = w.tiles.find(bit->second.tile);
        if (bt == w.tiles.end()
            || offworld_base_capital(w, own->second, bt->second.body) != bit->second.tile)
            return false;
    }
    entity_id lowest = null_entity;
    bool held = false;
    for (const entity_id bid : nit->second.state_assets)
    {
        held = held || bid == building;
        const auto it = w.buildings.find(bid);
        if (it == w.buildings.end() || it->second.tile != bit->second.tile
            || !free_source_candidate(it->second))
            continue;
        if (lowest == null_entity || bid < lowest)
            lowest = bid;
    }
    return held && lowest == building;
}

// ---------------------------------------------------------------------------
// BL-1382 economy follow-up -- the state bill and the founding's year of it
// (Ben, 2026-10-19; see the header)
// ---------------------------------------------------------------------------
float state_first_tick_bill(const world& w, const recipe_registry& reg, entity_id nation)
{
    // The gate's own bounds and headroom (gate_bound / gate_track_bill), for
    // the WHOLE of the nation's state industry: every building as if it fit.
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return 0.0f;
    float bill = 0.0f;
    (void)gate_walk_buildings(w, reg, nit->second, std::numeric_limits<float>::infinity(),
        [&](entity_id, const building_component&, float bound, bool) {
            if (std::isfinite(bound))
                bill += bound;
        });
    const std::map<entity_id, int> track = gate_rail_tiles(w);
    if (const auto t = track.find(nation); t != track.end())
        bill += gate_track_bill(reg, t->second);
    return bill;
}

std::vector<entity_id> state_gate_would_idle(const world& w, const recipe_registry& reg)
{
    // plan_state_funding's walk, read-only (gate_nations, gate_walk_buildings):
    // the same nations in the same order, the same buildings, the same bounds.
    // The track is funded after a nation's buildings, so it idles none of them.
    std::vector<entity_id> idled;
    for (const entity_id nid : gate_nations(w, gate_rail_tiles(w)))
    {
        const nation_component& nc = w.nations.at(nid);
        std::vector<std::pair<entity_id, float>> walk_idled;
        (void)gate_walk_buildings(w, reg, nc, std::max(0.0f, nc.treasury),
            [&](entity_id bid, const building_component&, float bound, bool fits) {
                if (!fits)
                    walk_idled.emplace_back(bid, bound);
            });
        // BL-1482: the earners the empty treasury still runs are not idled.
        std::set<entity_id> runs;
        for (const auto& [bid, bound] : gate_earners_at_zero(w, reg, nc, walk_idled))
        {
            (void)bound;
            runs.insert(bid);
        }
        for (const auto& [bid, bound] : walk_idled)
        {
            (void)bound;
            if (runs.count(bid) == 0)
                idled.push_back(bid);
        }
    }
    std::sort(idled.begin(), idled.end());
    return idled;
}

state_reserve_report reserve_state_first_tick(world& w, const recipe_registry& reg,
                                              state_handover_report& handover)
{
    state_reserve_report rep;
    // Per nation, ascending: its founded port and its founded plant, the
    // port first (it was paid last).
    std::map<entity_id, std::pair<state_port_founding*, state_founding*>> paid_by;
    for (state_founding& f : handover.founded)
        if (f.building != null_entity && f.paid > 0.0f)
            paid_by[f.nation].second = &f;
    for (state_port_founding& p : handover.ports)
        if (p.building != null_entity && p.paid > 0.0f)
            paid_by[p.nation].first = &p;

    const char* const k_short = ", its treasury short of the price";
    const auto mark_short = [&](std::size_t idx) {
        if (idx >= w.history_log.size())
            return;
        std::string& ev = w.history_log[idx].event;
        if (ev.find(k_short) == std::string::npos)
            ev += k_short;
    };

    for (auto& [nid, pf] : paid_by)
    {
        const auto nit = w.nations.find(nid);
        if (nit == w.nations.end())
            continue;
        nation_component& nc = nit->second;
        const float bill = state_first_tick_bill(w, reg, nid)
                         * static_cast<float>(k_state_founding_reserve_ticks);
        // The chest as it stood before the foundings: what is held now plus
        // what they took. The reserve never lifts the treasury past it (the
        // check below; a harness asserts `minted` is 0).
        const float chest_before = nc.treasury + (pf.first != nullptr ? pf.first->paid : 0.0f)
                                 + (pf.second != nullptr ? pf.second->paid : 0.0f);
        float need = bill - std::max(0.0f, nc.treasury);
        if (!(need > 0.0f))
            continue;
        float back_total = 0.0f;
        const auto give_back = [&](float& paid, entity_id building, std::size_t history_index) {
            if (!(need > 0.0f) || !(paid > 0.0f))
                return;
            const float back = std::min(need, paid);
            paid       -= back;
            need       -= back;
            back_total += back;
            nc.treasury += back;
            if (const auto bit = w.buildings.find(building); bit != w.buildings.end())
                bit->second.construction_paid = paid;
            mark_short(history_index);
        };
        if (pf.first != nullptr)
            give_back(pf.first->paid, pf.first->building, pf.first->history_index);
        if (pf.second != nullptr)
            give_back(pf.second->paid, pf.second->building, pf.second->history_index);
        if (back_total > 0.0f)
        {
            ++rep.nations_reserved;
            rep.returned += back_total;
            if (need > 0.0f)
                ++rep.nations_short;
        }
        // NEVER A MINT (BL-1386 review): a hair of float slack, no more.
        if (nc.treasury > chest_before * 1.000001f + 1e-3f)
            ++rep.minted;
    }
    return rep;
}

namespace {

/// BASES ARE CUT AT THE OPENING AS THEY WERE (Ben, 2026-11-01; MILITARY.md § Recruits).
/// A military base or airbase carries no upkeep in play, so its running bound is 0 and
/// the opening cut would never prune one. The cut prices it at the upkeep a base carried
/// before that ruling instead - the cut alone, never the running gate - so a nation the
/// chest cannot sustain still opens with fewer bases. The price is the running bound
/// (`state_building_cost_bound`'s maintenance and wages at a full grant) computed on the
/// OLD economics, so the cut prunes exactly the bases it did: maintenance 15 and wage 10
/// for a military base, 20 and 10 for an airbase. 0 for every other type.
float opening_cut_base_bill(const world& w, const recipe_registry& reg, const building_component& b)
{
    building_economics e = reg.economics(b.type);
    if (b.type == building_type::military_base)    { e.maintenance = 5.0f; e.base_wage = 10.0f / 3.0f; }
    else if (b.type == building_type::airbase)     { e.maintenance = 20.0f / 3.0f; e.base_wage = 10.0f / 3.0f; }
    else                                           return 0.0f;
    const auto tit = w.tiles.find(b.tile);
    const float hab = (tit != w.tiles.end()) ? body_mean_habitability(w, tit->second.body) : 1.0f;
    const building_opex ox = compute_building_opex(b, e, 1.0f, hab, reg.idle_maintenance_floor());
    return (ox.maintenance + ox.wages) * k_state_gate_headroom;
}

} // namespace

opening_state_cut_report size_opening_state_to_chest(world& w, const recipe_registry& reg,
                                                     bool skip_majors)
{
    opening_state_cut_report rep;
    const unit_upkeep_params& up = reg.military().upkeep;
    std::map<entity_id, float> wage;
    std::map<entity_id, int>   men;
    {
        std::vector<entity_id> uids;
        for (const auto& [uid, u] : w.units) uids.push_back(uid);
        std::sort(uids.begin(), uids.end());
        for (const entity_id uid : uids)
        {
            const unit_component& u = w.units.at(uid);
            if (u.count > 0 && w.nations.count(u.owner) != 0)
            {
                wage[u.owner] += resolve_unit_upkeep(u, up).credits;
                men[u.owner]  += static_cast<int>(unit_reference_men_milli(u) / 1000); // BL-1748
            }
        }
    }
    // BL-1617 (MILITARY.md § Nation garrisons): a minor's garrisons are sized to its income
    // at the handoff, so the chest need only carry the one token garrison until then.
    if (skip_majors)
        for (auto& [nid, pay] : wage)
            if (const auto n = w.nations.find(nid); n != w.nations.end() && !n->second.is_major)
            {
                const int token = nation_garrison_params{}.min_count;
                pay = pay * std::min(1.0f, static_cast<float>(token) / static_cast<float>(std::max(1, men[nid])));
            }
    for (const entity_id nid : gate_nations(w, gate_rail_tiles(w)))
    {
        const nation_component& nc = w.nations.at(nid);
        if (skip_majors && nc.is_major)
            continue; // BL-1473: a kit major is not cut
        const float chest = std::max(0.0f, nc.treasury);
        const float pay   = wage.count(nid) ? wage.at(nid) : 0.0f;
        // The running bill, plus each standing base priced at its old upkeep (above).
        float bill = state_first_tick_bill(w, reg, nid);
        for (const entity_id a : nc.state_assets)
            if (const auto ai = w.buildings.find(a); ai != w.buildings.end() && !capital_free_source(w, a))
                bill += opening_cut_base_bill(w, reg, ai->second);
        const float ticks = static_cast<float>(k_state_founding_reserve_ticks);
        if (!(chest < ticks * (pay + bill)))
            continue;
        ++rep.nations_short;

        // A tick's allowance once the army is paid. The capital's source stands first and
        // runs free (capital_free_source), so it reserves nothing.
        float left = chest / ticks - pay;
        std::vector<entity_id> cut;
        (void)gate_walk_buildings(w, reg, nc, std::numeric_limits<float>::infinity(),
            [&](entity_id bid, const building_component& b, float bound, bool) {
                if (capital_free_source(w, bid))
                    return;
                bound += opening_cut_base_bill(w, reg, b); // a base at its old upkeep
                if (std::isfinite(bound) && bound <= left)
                {
                    left -= bound;
                    return;
                }
                cut.push_back(bid);
                lp_network net;
                if (lp_source_network(b.type, net)) ++rep.unbuilt_nodes;
                if (std::isfinite(bound)) rep.bill_cut += bound;
            });
        if (cut.empty())
            continue;
        ++rep.nations_cut;
        // The refund a cut site owes (its paid flat cost, as any cancelled site's), so
        // the no-mint check below can tell a refund from a mint.
        float owed_refund = 0.0f;
        for (const entity_id bid : cut)
            if (const auto bit = w.buildings.find(bid);
                bit != w.buildings.end() && bit->second.ticks_remaining > 0)
                owed_refund += std::max(0.0f, bit->second.build_credit_paid);
        const float treasury_before = w.nations.at(nid).treasury;
        for (const entity_id bid : cut)
        {
            const bool base = w.buildings.at(bid).type == building_type::military_base;
            const entity_id base_tile = w.buildings.at(bid).tile;
            if (!demolish_building(w, nid, bid))
                continue;
            ++rep.unbuilt;
            ++rep.per_nation[nid];
            if (!base)
                continue;
            // A BASE LEFT UNBUILT TAKES NO ARMY WITH IT: the garrison it would have kept
            // stands on its post with no base recorded (`muster_base` null is never
            // orphaned, § Upkeep), and an opening hire queued there is dropped unraised,
            // as any muster whose base is gone (`advance_musters`).
            ++rep.bases_unbuilt;
            rep.bases_cut.push_back({ nid, bid, base_tile });
            for (auto& [uid, u] : w.units)
                if (u.muster_base == bid)
                {
                    u.muster_base = null_entity;
                    ++rep.garrisons_unbased;
                }
            const std::size_t before = w.musters.size();
            for (const muster_order& m : w.musters) // Ben, 2026-10-31: a dropped muster refunds its men
                if (m.base == bid)
                    (void)refund_muster_recruits(w, m);
            w.musters.erase(std::remove_if(w.musters.begin(), w.musters.end(),
                                           [&](const muster_order& m) { return m.base == bid; }),
                            w.musters.end());
            rep.musters_dropped += static_cast<int>(before - w.musters.size());
        }
        // NOTHING IS MINTED, AND THE SIZING HOLDS: the treasury rose by no more than the
        // refunds, and what is kept (bar the track, which the cut does not touch) runs
        // for 48 ticks on the chest - or nothing but the free source is left.
        const float rise = w.nations.at(nid).treasury - treasury_before;
        rep.refunded += std::max(0.0f, rise);
        if (rise > owed_refund + 1.0e-3f)
            ++rep.minted;
        float track = 0.0f;
        const std::map<entity_id, int> rail = gate_rail_tiles(w);
        if (const auto t = rail.find(nid); t != rail.end())
            track = gate_track_bill(reg, t->second);
        const float kept = state_first_tick_bill(w, reg, nid) - track;
        if (kept > 1.0e-3f && chest + 1.0e-3f < ticks * (pay + kept))
            ++rep.still_short;
    }
    if (rep.unbuilt > 0)
        invalidate_logistics_caches(w);
    return rep;
}

void print_opening_state_cut(const opening_state_cut_report& r)
{
    std::printf("[state_cut] %d nation(s) short of %d ticks of their running bill; %d opened "
                "smaller: %d state building(s) left unbuilt (%d network nodes), %.1f a tick of "
                "bill removed;",
                r.nations_short, k_state_founding_reserve_ticks, r.nations_cut, r.unbuilt,
                r.unbuilt_nodes, static_cast<double>(r.bill_cut));
    std::printf(" %d military base(s) among them (%d garrison(s) left with no base, %d opening "
                "muster(s) dropped); refunded %.1f, minted %d, still short %d;",
                r.bases_unbuilt, r.garrisons_unbased, r.musters_dropped,
                static_cast<double>(r.refunded), r.minted, r.still_short);
    for (const auto& [nid, n] : r.per_nation)
        std::printf(" nation %u:%d", static_cast<unsigned>(nid), n);
    std::printf("\n");
    std::fflush(stdout);
}

void print_state_reserve(const state_reserve_report& r)
{
    std::printf("[state_reserve] %d major(s) kept the settle and a year of the state bill (%d ticks) from the "
                "foundings (%.1f credits of payment left short; %d still under the bill; %d minted)\n",
                r.nations_reserved, k_state_founding_reserve_ticks, static_cast<double>(r.returned),
                r.nations_short, r.minted);
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// BL-1398 -- the firms on a nation's ground fund its opening node bill
// (Ben, 2026-10-22; see the header)
// ---------------------------------------------------------------------------
state_node_fund_report fund_state_nodes_from_firms(world& w, const recipe_registry& reg)
{
    state_node_fund_report rep;
    // Every building a corporation holds, by the nation whose ground it stands on:
    // the payers, ascending corp id, each with how many it holds there.
    std::map<entity_id, std::map<entity_id, int>> held_on; // nation -> corp -> buildings
    for (const auto& [cid, cc] : w.gen_charters)
        for (const entity_id bid : cc.assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const auto tn = w.tile_to_nation.find(bit->second.tile);
            if (tn != w.tile_to_nation.end() && tn->second != null_entity)
                ++held_on[tn->second][cid];
        }

    std::vector<entity_id> nids;
    for (const auto& [nid, nc] : w.nations)
    {
        (void)nc;
        nids.push_back(nid);
    }
    std::sort(nids.begin(), nids.end());
    for (const entity_id nid : nids)
    {
        nation_component& nc = w.nations.at(nid);
        // The node share of the bill: the gate's own bound for each network node
        // the state holds (a hub, a station, a port), as if all fit.
        float node_bill = 0.0f;
        (void)gate_walk_buildings(w, reg, nc, std::numeric_limits<float>::infinity(),
            [&](entity_id, const building_component& b, float bound, bool) {
                lp_network net;
                if (std::isfinite(bound) && lp_source_network(b.type, net))
                    node_bill += bound;
            });
        if (!(node_bill > 0.0f))
            continue;
        // The gate pays network nodes first, so a nation is short of its node bill
        // exactly when its chest is under the reserve's ticks of the nodes' share.
        const float reserve = static_cast<float>(k_state_founding_reserve_ticks);
        float need = reserve * node_bill - std::max(0.0f, nc.treasury);
        if (!(need > 0.0f))
            continue;
        ++rep.nations_short;
        const auto hit = held_on.find(nid);
        if (hit == held_on.end())
        {
            ++rep.nations_without_firms;
            continue;
        }
        // Each firm's share by the buildings it holds on this ground; a firm pays
        // what it holds and no more. What a firm could not pay is asked again of
        // the others, ascending id, each up to what it still holds.
        int total = 0;
        for (const auto& [cid, n] : hit->second)
            total += n;
        const float asked = need;
        float paid = 0.0f;
        for (int round = 0; round < 2 && need > 1e-4f; ++round)
        {
            const float base = need;
            for (const auto& [cid, n] : hit->second)
            {
                float& bal = w.gen_charters.at(cid).balance;
                const float share = (round == 0) ? base * static_cast<float>(n) / static_cast<float>(total)
                                                 : need;
                const float pay = std::min({share, std::max(0.0f, bal), need});
                if (!(pay > 0.0f))
                    continue;
                const double before = static_cast<double>(bal) + static_cast<double>(nc.treasury);
                bal         -= pay;
                nc.treasury += pay;
                need        -= pay;
                paid        += pay;
                // NEVER A MINT: what the treasury gains the balance loses, to float slack.
                const double after = static_cast<double>(bal) + static_cast<double>(nc.treasury);
                if (after > before * (1.0 + 1e-6) + 1e-3)
                    ++rep.minted;
            }
        }
        rep.paid += paid;
        if (paid > 0.0f)
            ++rep.nations_funded;
        if (need > 1e-3f * std::max(1.0f, asked))
            ++rep.nations_still_short;
    }
    return rep;
}

void print_state_node_fund(const state_node_fund_report& r)
{
    std::printf("[node_fund] %d nation(s) short of the opening node bill: %d funded by the firms on "
                "their ground (%.1f credits), %d still short, %d with no firm there; %d minted\n",
                r.nations_short, r.nations_funded, static_cast<double>(r.paid), r.nations_still_short,
                r.nations_without_firms, r.minted);
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// BL-1255 -- rail ownership and the rail handover (see the header)
// ---------------------------------------------------------------------------
namespace {

/// A minor that a background charter served — the minors whose ground names an
/// owner for track (BL-1407: the minor ITSELF, every building being its
/// nation's; the old owner was its lowest-id background firm).
std::map<entity_id, entity_id> rail_firm_of(const world& w)
{
    std::map<entity_id, entity_id> firm_of;
    for (const auto& [cid, cc] : w.gen_charters)
        if (cc.is_background && w.nations.count(cc.home_nation) != 0)
            firm_of.emplace(cc.home_nation, cc.home_nation);
    return firm_of;
}

/// The owner the GROUND names for track on @p tile: a major's state, or a
/// minor's background firm; null for ground no nation holds or a minor with
/// no background firm.
entity_id rail_ground_owner(const world& w, const std::map<entity_id, entity_id>& firm_of,
                            entity_id tile)
{
    const auto tn = w.tile_to_nation.find(tile);
    if (tn == w.tile_to_nation.end() || tn->second == null_entity)
        return null_entity;
    if (is_major_nation(w, tn->second))
        return tn->second;
    const auto f = firm_of.find(tn->second);
    return f != firm_of.end() ? f->second : null_entity;
}

/// The four cardinal neighbour tiles of @p tile (N, E, S, W; columns wrap);
/// null for a step off the grid.
std::array<entity_id, 4> rail_tile_neighbours(world& w, entity_id tile)
{
    std::array<entity_id, 4> out{null_entity, null_entity, null_entity, null_entity};
    const auto tit = w.tiles.find(tile);
    if (tit == w.tiles.end())
        return out;
    const auto bit = w.bodies.find(tit->second.body);
    if (bit == w.bodies.end())
        return out;
    const int gw = bit->second.grid_width, gh = bit->second.grid_height;
    const int x = tit->second.grid_x, y = tit->second.grid_y;
    const std::vector<entity_id>& grid = body_tile_grid(w, tit->second.body);
    const int c[4] = {y > 0 ? (y - 1) * gw + x : -1, y * gw + (x + 1) % gw,
                      y + 1 < gh ? (y + 1) * gw + x : -1, y * gw + (x + gw - 1) % gw};
    for (int k = 0; k < 4; ++k)
        if (c[k] >= 0 && static_cast<std::size_t>(c[k]) < grid.size())
            out[static_cast<std::size_t>(k)] = grid[static_cast<std::size_t>(c[k])];
    return out;
}

} // namespace

rail_prune_report prune_rail_stubs(world& w)
{
    rail_prune_report r;
    if (w.rail_track.empty())
        return r;
    std::set<entity_id> stations;
    for (const auto& [bid, b] : w.buildings)
    {
        (void)bid;
        if (b.type == building_type::railway_station)
            stations.insert(b.tile);
    }
    const auto served = [&](entity_id t) {
        if (stations.count(t))
            return true;
        for (const entity_id n : rail_tile_neighbours(w, t))
            if (n != null_entity && stations.count(n))
                return true;
        return false;
    };
    // 1. Whole lines no station touches (a loop with no end would survive the trim).
    {
        std::set<entity_id> seen;
        std::vector<entity_id> drop;
        for (const auto& [t, owner] : w.rail_track)
        {
            (void)owner;
            if (seen.count(t))
                continue;
            std::vector<entity_id> comp{t};
            seen.insert(t);
            bool any = false;
            for (std::size_t h = 0; h < comp.size(); ++h)
            {
                any = any || served(comp[h]);
                for (const entity_id n : rail_tile_neighbours(w, comp[h]))
                    if (n != null_entity && w.rail_track.count(n) && seen.insert(n).second)
                        comp.push_back(n);
            }
            if (!any)
            {
                ++r.lines_dropped;
                drop.insert(drop.end(), comp.begin(), comp.end());
            }
        }
        std::sort(drop.begin(), drop.end());
        for (const entity_id t : drop)
            w.rail_track.erase(t);
        r.line_tiles = static_cast<int>(drop.size());
    }
    // 2. Unserved ends, trimmed one layer at a time until every end is served.
    for (;;)
    {
        std::vector<entity_id> drop;
        for (const auto& [t, owner] : w.rail_track)
        {
            (void)owner;
            int nb = 0;
            for (const entity_id n : rail_tile_neighbours(w, t))
                if (n != null_entity && w.rail_track.count(n))
                    ++nb;
            if (nb <= 1 && !served(t))
                drop.push_back(t);
        }
        if (drop.empty())
            break;
        for (const entity_id t : drop)
            w.rail_track.erase(t);
        r.stub_tiles += static_cast<int>(drop.size());
    }
    if (r.line_tiles + r.stub_tiles > 0)
        invalidate_logistics_caches(w);
    return r;
}

void print_rail_prune(const rail_prune_report& r)
{
    std::printf("[rail] prune: %d line(s) with no station taken up (%d tile(s)), %d stub tile(s) trimmed\n",
                r.lines_dropped, r.line_tiles, r.stub_tiles);
    std::fflush(stdout);
}

int assign_rail_owners(world& w)
{
    if (w.rail_track.empty())
        return 0;
    const std::map<entity_id, entity_id> firm_of = rail_firm_of(w);

    // 1. What the ground names, tile by tile (ascending tile id).
    std::map<entity_id, entity_id> want;
    for (const auto& [tile, owner] : w.rail_track)
    {
        (void)owner;
        want[tile] = rail_ground_owner(w, firm_of, tile);
    }

    // 2. NO TRACK IS OWNERLESS (Ben, 2026-10-14): a tile the ground names no
    //    owner for passes to the owner NEAREST ALONG THE LINE — a breadth-first
    //    walk over track from every named tile at once, seeded in ascending tile
    //    id, FIFO, neighbours N/E/S/W: the first to reach a tile owns it.
    std::vector<entity_id> frontier;
    for (const auto& [tile, o] : want)
        if (o != null_entity)
            frontier.push_back(tile);
    for (std::size_t head = 0; head < frontier.size(); ++head)
    {
        const entity_id t = frontier[head];
        const entity_id o = want.at(t);
        for (const entity_id n : rail_tile_neighbours(w, t))
        {
            const auto it = want.find(n);
            if (it == want.end() || it->second != null_entity)
                continue;
            it->second = o;
            frontier.push_back(n);
        }
    }

    // 3. A line touching no owned ground at all (an island of track): the owner
    //    whose ground lies nearest to its lowest tile, wrapped Chebyshev on the
    //    body, ties to the lower ground tile id — then along the line as above.
    bool any_left = false;
    for (const auto& [tile, o] : want)
        any_left = any_left || o == null_entity;
    if (any_left)
    {
        std::vector<entity_id> ground;
        for (const auto& [t, n] : w.tile_to_nation)
            if (rail_ground_owner(w, firm_of, t) != null_entity)
                ground.push_back(t);
        std::sort(ground.begin(), ground.end());
        for (auto& [tile, o] : want)
        {
            if (o != null_entity)
                continue;
            const tile_component& tc = w.tiles.at(tile);
            const int gw = w.bodies.at(tc.body).grid_width;
            entity_id best = null_entity;
            int best_d = 0;
            for (const entity_id g : ground)
            {
                const tile_component& gt = w.tiles.at(g);
                if (gt.body != tc.body)
                    continue;
                int dx = std::abs(gt.grid_x - tc.grid_x);
                dx = std::min(dx, gw - dx);
                const int d = std::max(dx, std::abs(gt.grid_y - tc.grid_y));
                if (best == null_entity || d < best_d)
                {
                    best = g;
                    best_d = d;
                }
            }
            if (best == null_entity)
                continue; // no owner on the body at all: left unowned
            o = rail_ground_owner(w, firm_of, best);
            // The rest of this island takes it along the line.
            std::vector<entity_id> f{tile};
            for (std::size_t h = 0; h < f.size(); ++h)
                for (const entity_id n : rail_tile_neighbours(w, f[h]))
                {
                    const auto it = want.find(n);
                    if (it == want.end() || it->second != null_entity)
                        continue;
                    it->second = o;
                    f.push_back(n);
                }
        }
    }

    // 4. Apply. The rail network reads the owner (its operator for the cut, its
    //    funding for idle track), so a change stales it.
    int changed = 0;
    for (auto& [tile, owner] : w.rail_track)
    {
        const entity_id o = want.at(tile);
        if (o != owner)
        {
            owner = o;
            ++changed;
        }
    }
    if (changed > 0)
    {
        w.rail_networks.clear();
        bump_logistics_cache_generation(w);
    }
    return changed;
}

rail_handover_report hand_over_rail(world& w)
{
    rail_handover_report out;

    // 1. LAY THE GENERATED LINKS BETWEEN THE CITIES HOLDING MARKET CENTRES (the
    //    BL-1255 fix round: "a rail must reach markets"). Each end of a link —
    //    a region's seat tile — is snapped to the MARKET that serves it
    //    (`market_for_tile`, the catchment every tile already routes to), then to
    //    the CITY holding that market's centre: the population centre nearest the
    //    centre tile within kMarketCity cells (wrapped Chebyshev), ties to the
    //    larger scale, then the lower tile id; the centre tile itself when no
    //    city stands that near. The track follows the cheapest land path between
    //    the two cities. A link whose ends snap to one market, or a pair already
    //    laid, adds nothing; a pair with no land path between them (a strait) is
    //    LEFT BROKEN and counted — the line stops at the water.
    constexpr int kMarketCity = 4;
    const auto city_for = [&](entity_id seat) -> entity_id {
        const entity_id mid = market_for_tile(w, seat);
        const auto mit = w.markets.find(mid);
        if (mit == w.markets.end() || mit->second.centre_tile == null_entity)
            return null_entity;
        const entity_id ct = mit->second.centre_tile;
        const tile_component& tc = w.tiles.at(ct);
        const int gw = w.bodies.at(tc.body).grid_width;
        entity_id best = null_entity;
        int best_d = 0, best_s = 0;
        for (const auto& [cid, ctile] : w.population_centre_tile)
        {
            const auto tit = w.tiles.find(ctile);
            const auto pit = w.population_centres.find(cid);
            if (tit == w.tiles.end() || pit == w.population_centres.end() || tit->second.body != tc.body)
                continue;
            int dx = std::abs(tit->second.grid_x - tc.grid_x);
            dx = std::min(dx, gw - dx);
            const int d = std::max(dx, std::abs(tit->second.grid_y - tc.grid_y));
            if (d > kMarketCity)
                continue;
            const int s = pit->second.scale;
            if (best == null_entity || d < best_d || (d == best_d && (s > best_s || (s == best_s && ctile < best))))
            {
                best = ctile;
                best_d = d;
                best_s = s;
            }
        }
        return best != null_entity ? best : ct;
    };

    // The realm's LINE is what the span built: links joined end to end (a
    // union over seat tiles, in record order). Each line's seats snap to the
    // market cities serving them; the line is laid as the minimum spanning tree
    // of those cities by land path cost (Prim from the lowest city tile, ties
    // to the lower tile pair) — so a line that spans two markets JOINS them. A
    // line inside one market's catchment adds no track.
    std::map<entity_id, entity_id> parent;
    const std::function<entity_id(entity_id)> find = [&](entity_id x) -> entity_id {
        auto it = parent.find(x);
        if (it == parent.end()) { parent[x] = x; return x; }
        if (it->second == x) return x;
        const entity_id r = find(it->second);
        parent[x] = r;
        return r;
    };
    for (const auto& [sa, sb] : w.gen_rail_links)
    {
        ++out.links;
        const entity_id ra = find(sa), rb = find(sb);
        if (ra != rb)
            parent[std::max(ra, rb)] = std::min(ra, rb);
    }
    std::map<entity_id, std::set<entity_id>> line_cities;
    for (const auto& [seat, pr] : parent)
    {
        (void)pr;
        const entity_id c = city_for(seat);
        if (c != null_entity)
            line_cities[find(seat)].insert(c);
    }
    for (const auto& [root, cityset] : line_cities)
    {
        (void)root;
        if (cityset.size() < 2)
        {
            ++out.links_merged;
            continue;
        }
        const std::vector<entity_id> cities(cityset.begin(), cityset.end());
        const entity_id body = w.tiles.at(cities.front()).body;
        std::vector<char> in(cities.size(), 0);
        in[0] = 1;
        for (std::size_t added = 1; added < cities.size(); ++added)
        {
            std::size_t bi = cities.size(), bj = cities.size();
            float bc = 0.0f;
            for (std::size_t i = 0; i < cities.size(); ++i)
            {
                if (!in[i]) continue;
                for (std::size_t j = 0; j < cities.size(); ++j)
                {
                    if (in[j]) continue;
                    const logistics_path& lp = intra_body_leg_path(w, body, cities[i], cities[j], leg_domain::land);
                    if (!lp.reachable) continue;
                    if (bi == cities.size() || lp.cost < bc)
                    {
                        bi = i; bj = j; bc = lp.cost;
                    }
                }
            }
            if (bi == cities.size())
            {
                // The rest of the line's cities lie across water from the tree: the
                // line is LEFT BROKEN at the strait (counted per city stranded).
                for (std::size_t j = 0; j < cities.size(); ++j)
                    if (!in[j]) ++out.links_broken;
                break;
            }
            in[bj] = 1;
            const logistics_path lp = intra_body_leg_path(w, body, cities[bi], cities[bj], leg_domain::land); // copied
            for (const entity_id t : lp.tiles)
            {
                const auto tit = w.tiles.find(t);
                if (tit != w.tiles.end() && !is_water(tit->second.substrate))
                    w.rail_track.emplace(t, null_entity);
            }
            ++out.links_laid;
        }
    }
    w.gen_rail_links.clear();
    if (w.rail_track.empty())
        return out;
    invalidate_logistics_caches(w);

    // 2. OWNERS: the ground's, else nearest along the line (assign_rail_owners).
    assign_rail_owners(w);
    std::map<entity_id, int> per_owner;
    const std::map<entity_id, entity_id> firm_of = rail_firm_of(w);
    for (const auto& [tile, owner] : w.rail_track)
    {
        ++out.track_tiles;
        if (owner == null_entity)
        {
            ++out.unowned;
            continue;
        }
        ++per_owner[owner];
        // BL-1407: every owner is a nation; "to minors' firms" now counts the
        // minors themselves (the ground the retired background firm stood for).
        if (is_major_nation(w, owner)) ++out.to_nations; else ++out.to_firms;
        if (rail_ground_owner(w, firm_of, tile) != owner)
            ++out.along_the_line;
    }
    out.per_owner_tiles.assign(per_owner.begin(), per_owner.end());

    // 3. STATIONS: every city tile touching track, ascending tile id, owned by
    //    the track it touches (the tile's own, else its first track neighbour
    //    N/E/S/W) — so every station has the owner its line has.
    std::vector<entity_id> cities;
    for (const auto& [centre, ctile] : w.population_centre_tile)
    {
        (void)centre;
        cities.push_back(ctile);
    }
    std::sort(cities.begin(), cities.end());
    cities.erase(std::unique(cities.begin(), cities.end()), cities.end());
    std::set<entity_id> has_station;
    for (const auto& [bid, b] : w.buildings)
        if (b.type == building_type::railway_station)
            has_station.insert(b.tile);
    std::set<entity_id> market_cities;
    for (const auto& [mid, mc] : w.markets)
        market_cities.insert(mc.centre_tile);
    for (const entity_id tile : cities)
    {
        if (has_station.count(tile) != 0 || !tile_touches_track(w, tile))
            continue;
        entity_id owner = null_entity;
        if (const auto rt = w.rail_track.find(tile); rt != w.rail_track.end())
            owner = rt->second;
        for (const entity_id n : rail_tile_neighbours(w, tile))
        {
            if (owner != null_entity)
                break;
            if (const auto rt = w.rail_track.find(n); rt != w.rail_track.end())
                owner = rt->second;
        }
        if (owner == null_entity)
            continue;
        // BL-1500 (PRODUCTION.md, Ben 2026-11-05: generation obeys the cap with no
        // exemptions): a station counts toward its tile's cap like any building. It may
        // stand only in the city it serves (`can_place`'s rule), so a city with no room
        // has no elsewhere to send it: it opens without a station, and is counted. A capital's
        // source holds its slot (seed 25: a one-tile capital of cap 1, its slot taken by a
        // station, opened with no source at all).
        {
            const tile_component& ctc = w.tiles.at(tile);
            if (placement_rules::non_extraction_buildings_on_tile(w, tile)
                    + placement_rules::capital_source_slot_held(w, tile)
                >= placement_rules::non_extraction_stack_cap(ctc.substrate, ctc.cover))
            {
                ++out.stations_refused_cap;
                continue;
            }
        }
        // BL-1404 -- A STATION FOLLOWS ITS GROUND (NATIONS.md § Own ground): it
        // stands in a city, and the city is the nation's whose ground it is on,
        // whoever owns the track that reaches it (station 73709 on seed 0 stood
        // on one nation's ground, its line another's). Unclaimed ground keeps the
        // track's owner, as before.
        if (const auto tn = w.tile_to_nation.find(tile);
            tn != w.tile_to_nation.end() && w.nations.count(tn->second) != 0)
            owner = tn->second;
        const entity_id bid = w.create_entity();
        building_component bc;
        bc.tile               = tile;
        bc.type               = building_type::railway_station;
        bc.workforce_assigned = 0.0f; // zero staff, the port's shape
        bc.workforce_target   = default_workforce_target(bc.type); // full (Ben, 2026-10-26)
        bc.ticks_remaining    = 0;    // stands complete, as every generation holding does
        w.buildings[bid]  = bc;
        w.stockpiles[bid] = stockpile_component{};
        if (const auto nit = w.nations.find(owner); nit != w.nations.end())
        {
            nit->second.state_assets.push_back(bid);
            ++out.station_nations;
        }
        ++out.stations;
    }
    invalidate_logistics_caches(w);
    return out;
}

void print_rail_handover(const rail_handover_report& r)
{
    std::printf("[rail] handover: %d links laid between market cities of %d (%d merged into one, "
                "%d broken at water); %d track tiles (%d to majors, %d to minors' firms, %d of them "
                "along the line, %d unowned), %d stations (%d a nation's; %d refused by the stack cap)\n",
                r.links_laid, r.links, r.links_merged, r.links_broken, r.track_tiles, r.to_nations,
                r.to_firms, r.along_the_line, r.unowned, r.stations, r.station_nations,
                r.stations_refused_cap);
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// BL-1402 -- THE FOLD TO GROUND (Ben, 2026-10-23; see the header)
// ---------------------------------------------------------------------------
namespace {
void erase_unowned_building(world& w, entity_id bid); // below
} // namespace

fold_report fold_to_ground(world& w)
{
    fold_report out;

    // THE OPENING STOCK GOES ON THE SHELVES FIRST (CORPORATION_GENERATION.md
    // § Pass 4b). place_opening_stock splits each charter's stock over the
    // markets its buildings stand in, and reads the charter to do it; the fold
    // closes the charters below, after which the settle's own call places
    // nothing. Without this the opening stock was silently lost at every
    // campaign start, Marketplaces and Ports never met their upkeep goods, and
    // no trade point was made (haulage_measure read 0 convoys, 2026-10-24).
    // Idempotent: a no-op when nothing is held.
    place_opening_stock(w);

    // BL-1407 -- THE CHARTERS CLOSE. Generation creates no corporation: every
    // building a charter placed is already its ground nation's. What is left of
    // the old fold is (1) a charter building on ground no nation owns is
    // demolished; (2) each nation's list is put in the order the old fold left
    // it -- its own (state) buildings in stored order, then every charter's
    // buildings by charter id, each in the charter's index order -- so the
    // funding gate spends in the order it always did; (3) each charter's
    // positive capital is credited to its home treasury (a transfer; a negative
    // one is forgiven, none is minted); and the records are dropped. Sorted
    // walks only.
    if (!w.gen_charters.empty())
    {
        std::vector<entity_id> charter_ids;
        charter_ids.reserve(w.gen_charters.size());
        for (const auto& kv : w.gen_charters)
            charter_ids.push_back(kv.first);
        std::sort(charter_ids.begin(), charter_ids.end());
        out.charters_closed = static_cast<int>(charter_ids.size());

        bool touched = false;
        std::unordered_set<entity_id> chartered;
        for (const entity_id cid : charter_ids)
        {
            charter_holding& ch = w.gen_charters.at(cid);
            std::vector<entity_id> kept;
            kept.reserve(ch.assets.size());
            for (const entity_id bid : ch.assets)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                if (owner_nation_of(w, bid) == null_entity)
                {
                    // Ground no nation owns (NATIONS.md § Own ground): demolished.
                    if (building_affects_logistics(bit->second.type))
                        touched = true;
                    std::vector<entity_id> gone_units;
                    for (const auto& [uid, u] : w.units)
                        if (u.muster_base == bid)
                            gone_units.push_back(uid);
                    std::sort(gone_units.begin(), gone_units.end());
                    for (const entity_id uid : gone_units)
                    {
                        w.units.erase(uid);
                        w.forget_air_unit(uid); // BL-1449
                    }
                    w.buildings.erase(bit);
                    w.stockpiles.erase(bid);
                    ++out.on_unowned;
                    ++out.charter_unowned;
                    continue;
                }
                kept.push_back(bid);
                chartered.insert(bid);
            }
            ch.assets = std::move(kept);
        }

        std::vector<entity_id> nation_ids;
        for (const auto& kv : w.nations)
            nation_ids.push_back(kv.first);
        std::sort(nation_ids.begin(), nation_ids.end());
        for (const entity_id nid : nation_ids)
        {
            std::vector<entity_id>& sa = w.nations.at(nid).state_assets;
            std::vector<entity_id> ordered;
            ordered.reserve(sa.size());
            std::unordered_set<entity_id> mine;
            for (const entity_id bid : sa)
            {
                if (chartered.count(bid) == 0)
                    ordered.push_back(bid);
                else
                    mine.insert(bid);
            }
            if (mine.empty())
                continue;
            for (const entity_id cid : charter_ids)
                for (const entity_id bid : w.gen_charters.at(cid).assets)
                    if (mine.count(bid) != 0)
                        ordered.push_back(bid);
            sa = std::move(ordered);
        }

        for (const entity_id cid : charter_ids)
        {
            const charter_holding& ch = w.gen_charters.at(cid);
            const bool has_home = w.nations.count(ch.home_nation) != 0;
            if (ch.balance > 0.0f)
            {
                if (has_home)
                {
                    w.nations.at(ch.home_nation).treasury += ch.balance;
                    out.balance_moved += ch.balance;
                }
                else
                    out.balance_stranded += ch.balance;
            }
            else if (ch.balance < 0.0f)
                out.debt_forgiven -= ch.balance;
        }
        w.gen_charters.clear();
        if (touched)
            invalidate_logistics_caches(w);
    }

    // BL-1442 (post-capacity starvation; NATIONS.md § What a nation owns, § Own
    // ground): A BUILDING NO NATION LISTS IS ITS GROUND NATION'S. The world builder
    // authors its installations (`make_hard_coded_world`'s extraction site and
    // processor, `world::authored_processor`) with no owner, and no charter holds
    // them, so the close above never reached them: they stood into play unowned,
    // listed by no economic owner, and never ran a tick (16 library seeds, tick
    // 50, 2026-11-03: 13 such steel plants among the processors, every one with
    // no report row since the build). The one rule every other building
    // generation places obeys applies to them too: the nation whose ground it
    // stands on owns it, appended to that nation's list; on ground no nation
    // owns it is demolished. Ascending building id; a no-op when every building
    // is listed.
    {
        std::unordered_set<entity_id> listed;
        for (const auto& [nid, nc] : w.nations)
        {
            (void)nid;
            for (const entity_id bid : nc.state_assets)
                listed.insert(bid);
        }
        std::vector<entity_id> unlisted;
        for (const auto& [bid, b] : w.buildings)
        {
            (void)b;
            if (listed.count(bid) == 0)
                unlisted.push_back(bid);
        }
        std::sort(unlisted.begin(), unlisted.end());
        bool touched = false;
        for (const entity_id bid : unlisted)
        {
            const building_component& b = w.buildings.at(bid);
            const auto tn = w.tile_to_nation.find(b.tile);
            if (tn != w.tile_to_nation.end() && w.nations.count(tn->second) != 0)
            {
                w.nations.at(tn->second).state_assets.push_back(bid);
                ++out.unlisted_owned;
                continue;
            }
            if (building_affects_logistics(b.type))
                touched = true;
            erase_unowned_building(w, bid);
            ++out.on_unowned;
            ++out.unlisted_unowned;
        }
        if (touched)
            invalidate_logistics_caches(w);
    }

    // BL-1407: no corporation exists in play; the firm fold below runs only for a
    // pre-v56 stream's firms (`fold_legacy_firms`). Here it folds none, and its
    // ground and procurement rules still run over the nations.
    const std::map<entity_id, legacy_firm> none;
    fold_firms(w, none, out);
    return out;
}

namespace {

/// A building on ground no nation owns is demolished outright, with every unit
/// mustered at it (the unit cannot outlive its base: BL-454).
void erase_unowned_building(world& w, entity_id bid)
{
    std::vector<entity_id> gone_units;
    for (const auto& [uid, u] : w.units)
        if (u.muster_base == bid)
            gone_units.push_back(uid);
    std::sort(gone_units.begin(), gone_units.end());
    for (const entity_id uid : gone_units)
    {
        w.units.erase(uid);
        w.forget_air_unit(uid); // BL-1449
    }
    w.buildings.erase(bid);
    w.stockpiles.erase(bid);
}

} // namespace

void fold_firms(world& w, const std::map<entity_id, legacy_firm>& firms, fold_report& out)
{
    out.corporations = static_cast<int>(firms.size());

    const auto ground_of = [&w](entity_id tile) -> entity_id {
        const auto tn = w.tile_to_nation.find(tile);
        return tn != w.tile_to_nation.end() ? tn->second : null_entity;
    };
    const auto home_of = [&w, &firms](entity_id firm) -> entity_id {
        const auto fit = firms.find(firm);
        if (fit == firms.end())
            return null_entity;
        return w.nations.count(fit->second.home_nation) != 0 ? fit->second.home_nation : null_entity;
    };

    bool touched_logistics = false;
    for (const auto& [cid, cc] : firms) // std::map: ascending firm id
    {
        // The buildings, in the firm's own asset order: each to the nation whose
        // ground it stands on. Ground no nation owns keeps nothing.
        for (const entity_id bid : cc.assets)
        {
            const auto bit = w.buildings.find(bid);
            if (bit == w.buildings.end())
                continue;
            const entity_id ground = ground_of(bit->second.tile);
            if (ground == null_entity || w.nations.count(ground) == 0)
            {
                if (building_affects_logistics(bit->second.type))
                    touched_logistics = true;
                erase_unowned_building(w, bid);
                ++out.on_unowned;
                ++out.firm_on_unowned;
                continue;
            }
            w.nations.at(ground).state_assets.push_back(bid);
            ++out.buildings_folded;
            ++out.firm_folded;
        }

        // The money: a positive balance moves home, the trade reserve with it
        // (BL-1407: a nation's reserve is saved now, so it is carried).
        const entity_id home = home_of(cid);
        if (cc.balance > 0.0f)
        {
            if (home != null_entity)
            {
                w.nations.at(home).treasury += cc.balance;
                out.balance_moved += cc.balance;
            }
            else
                out.balance_stranded += cc.balance;
        }
        else if (cc.balance < 0.0f)
            out.debt_forgiven -= cc.balance;
        if (cc.trade_reserve != 0.0f)
        {
            if (home != null_entity)
                w.nations.at(home).trade_reserve += cc.trade_reserve;
            else
                out.reserve_dropped += cc.trade_reserve;
        }
    }

    // GROUND CARRIES ITS BUILDINGS (NATIONS.md § Own ground): a building a NATION
    // already held off its own ground (the rail handover gave stations by who owns
    // the track) passes to the nation whose ground it stands on, or is demolished on
    // ground no nation holds. Nations ascending, each list in stored order.
    {
        std::vector<entity_id> nation_ids;
        for (const auto& kv : w.nations)
            nation_ids.push_back(kv.first);
        std::sort(nation_ids.begin(), nation_ids.end());
        for (const entity_id nid : nation_ids)
        {
            const std::vector<entity_id> held = w.nations.at(nid).state_assets; // copy: edited below
            for (const entity_id bid : held)
            {
                const auto bit = w.buildings.find(bid);
                if (bit == w.buildings.end())
                    continue;
                const entity_id ground = ground_of(bit->second.tile);
                if (ground == nid)
                    continue;
                if (building_affects_logistics(bit->second.type))
                    touched_logistics = true;
                if (ground == null_entity)
                {
                    if (demolish_building(w, nid, bid))
                        ++out.on_unowned;
                    continue;
                }
                std::vector<entity_id>& from = w.nations.at(nid).state_assets;
                from.erase(std::find(from.begin(), from.end(), bid));
                w.nations.at(ground).state_assets.push_back(bid);
                ++out.rehomed;
            }
        }
    }

    // Everything else a firm owned passes to its home nation, walked in a fixed
    // order (units by id; the vectors in their stored order).
    if (!firms.empty())
    {
        std::vector<entity_id> unit_ids;
        for (const auto& [uid, u] : w.units)
            if (firms.count(u.owner) != 0)
                unit_ids.push_back(uid);
        std::sort(unit_ids.begin(), unit_ids.end());
        for (const entity_id uid : unit_ids)
        {
            unit_component& u = w.units.at(uid);
            // A unit follows its muster base (which went to ITS ground's nation),
            // else its firm's home nation, so a unit never points at another
            // nation's base.
            entity_id to = home_of(u.owner);
            if (u.muster_base != null_entity)
                if (const entity_id base_owner = owner_nation_of(w, u.muster_base); base_owner != null_entity)
                    to = base_owner;
            if (to == null_entity)
                continue;
            u.owner = to;
            ++out.units_reowned;
        }
        for (auto& [tile, owner] : w.rail_track) // std::map: ascending tile
        {
            if (firms.count(owner) == 0)
                continue;
            const entity_id ground = ground_of(tile);
            owner = ground != null_entity ? ground : home_of(owner);
            ++out.rail_reowned;
            touched_logistics = true;
        }
        {
            std::set<entity_id> idle;
            for (const entity_id o : w.rail_idle)
            {
                const entity_id to = firms.count(o) != 0 ? home_of(o) : o;
                if (to != null_entity)
                    idle.insert(to);
            }
            w.rail_idle = std::move(idle);
        }
        for (standing_trade& t : w.trades)
            if (firms.count(t.owner) != 0)
                if (const entity_id home = home_of(t.owner); home != null_entity)
                {
                    t.owner = home;
                    ++out.trades_reowned;
                }
        for (convoy_component& c : w.convoys)
            if (firms.count(c.corp) != 0)
                if (const entity_id home = home_of(c.corp); home != null_entity)
                {
                    c.corp = home;
                    ++out.convoys_reowned;
                }
        for (trade_route& r : w.trade_routes)
            if (firms.count(r.corp) != 0)
                if (const entity_id home = home_of(r.corp); home != null_entity)
                {
                    r.corp = home;
                    ++out.routes_reowned;
                }
    }
    // Two firms of one nation may each have run the same body pair: one route per
    // (pair, owner), the counts summed and the latest traffic kept, in the vector's
    // stored order.
    {
        std::vector<trade_route> merged;
        for (const trade_route& r : w.trade_routes)
        {
            const auto same = [&](const trade_route& m) {
                return m.corp == r.corp && ((m.body_a == r.body_a && m.body_b == r.body_b)
                                            || (m.body_a == r.body_b && m.body_b == r.body_a));
            };
            const auto it = std::find_if(merged.begin(), merged.end(), same);
            if (it == merged.end())
            {
                merged.push_back(r);
                continue;
            }
            it->convoy_count += r.convoy_count;
            it->last_tick = std::max(it->last_tick, r.last_tick);
            ++out.routes_merged;
        }
        w.trade_routes = std::move(merged);
    }
    out.contracts_cleared = static_cast<int>(w.procurement_quotes.size() + w.procurement_contracts.size());
    w.procurement_quotes.clear();
    w.procurement_contracts.clear();

    if (touched_logistics || out.buildings_folded > 0)
        invalidate_logistics_caches(w);
}

fold_report fold_legacy_firms(world& w, const std::map<entity_id, legacy_firm>& firms)
{
    fold_report out;
    fold_firms(w, firms, out);
    // The seat: a pre-v56 stream named the player's CORPORATION; the player IS
    // its nation (CONCEPT.md § Player identity).
    if (const auto fit = firms.find(w.player_entity); fit != firms.end())
        w.player_entity = w.nations.count(fit->second.home_nation) != 0 ? fit->second.home_nation
                                                                        : null_entity;
    // Every store still keyed by a firm id names an actor that no longer exists:
    // the stance pairs, the embargo pairs and the workforce overrides
    // (hostility, friendship and an override are a nation's now), and any
    // sentiment pair naming a firm. Dropped, in their own sorted orders.
    const auto is_firm = [&firms](entity_id id) { return firms.count(id) != 0; };
    for (auto* pairs : { &w.corp_hostile_pairs, &w.corp_friend_pairs, &w.corp_friend_offers,
                         &w.nation_embargoes })
        for (auto it = pairs->begin(); it != pairs->end();)
            it = (is_firm(it->first) || is_firm(it->second)) ? pairs->erase(it) : std::next(it);
    for (auto it = w.workforce_supply_overrides.begin(); it != w.workforce_supply_overrides.end();)
        it = is_firm(it->first.first) ? w.workforce_supply_overrides.erase(it) : std::next(it);
    for (auto it = w.sentiment.pairs.begin(); it != w.sentiment.pairs.end();)
        it = (is_firm(it->first.first) || is_firm(it->first.second)) ? w.sentiment.pairs.erase(it)
                                                                      : std::next(it);
    prune_sentiment_contributions(w.sentiment); // BL-1470: the shares go with their rows
    return out;
}

void print_fold(const fold_report& r)
{
    std::printf("[fold] %d charters closed, %d corporations: %d buildings to their ground nation, %d re-homed to their ground, %d on unowned ground "
                "demolished; %.1f moved to treasuries, %.1f debt forgiven, %.1f stranded; units %d, "
                "track %d, trades %d, convoys %d, routes %d re-owned; %d procurement records cleared; "
                "%d unlisted to their ground nation, %d unlisted demolished\n",
                r.charters_closed, r.corporations, r.buildings_folded, r.rehomed, r.on_unowned, static_cast<double>(r.balance_moved),
                static_cast<double>(r.debt_forgiven), static_cast<double>(r.balance_stranded),
                r.units_reowned, r.rail_reowned, r.trades_reowned, r.convoys_reowned, r.routes_reowned,
                r.contracts_cleared, r.unlisted_owned, r.unlisted_unowned);
    std::fflush(stdout);
}
