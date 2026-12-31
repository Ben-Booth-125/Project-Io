#include "building_state.hpp"

#include "presentation.hpp"
#include "world/economy_system.hpp"  // economy_report / building_report
#include "world/input_reach.hpp"     // judged_batches - a plant's need at its staffing
#include "world/logistics.hpp"       // grid_good_crosses_markets - power is the grid's
#include "world/logistic_points.hpp" // lp_tick - the bill's rows (BL-1843)
#include "world/lp_bill.hpp"         // lp_bill_status_of - why the bill idled it
#include "world/placement_rules.hpp" // is_depositless_site — an idle Well/Wharf is labour-short (BL-1198/1199)
#include "world/recipe_registry.hpp" // price_band — the fair-price ceiling multiple
#include "world/market_clearing.hpp" // market_for_tile — the tile's market catchment
#include "world/world.hpp"

#include <algorithm>
#include <cstdio>

namespace ui {

namespace {

// The economy tick's own row for this building, via the per-tick index (BL-360),
// falling back to a scan for a hand-built report that never filled it — the
// same lookup estimate_building_profit makes.
const building_report* report_row(const economy_report* report, entity_id id)
{
    if (report == nullptr)
        return nullptr;
    if (const auto rit = report->building_row.find(id);
        rit != report->building_row.end() && rit->second < report->buildings.size())
        return &report->buildings[rit->second];
    if (report->building_row.empty())
        for (const building_report& r : report->buildings)
            if (r.building == id)
                return &r;
    return nullptr;
}

// Why the limiting input is short, from the two facts the production tick tested
// (economy_system.cpp run_processing): the market shelf, and the fair-price
// ceiling over it. A good on the shelf that the ceiling refused is "over the
// ceiling"; an empty shelf is "none on the shelf". "No producer in reach" is NOT
// derived here: it needs the input_reach producer index (a logistics walk), which
// is a pass over every building and too dear to run per frame on a hover.
input_short_cause input_cause_of(const world& w, const recipe_registry* reg,
                                 const building_component& b, resource_type r)
{
    if (grid_good_crosses_markets(static_cast<std::size_t>(r)))
        return input_short_cause::unknown; // power is the grid's: one market's shelf is not why
    const entity_id key = market_for_tile(w, b.tile);
    const auto      mit = w.markets.find(key);
    if (mit == w.markets.end())
        return input_short_cause::unknown; // market-less body: no shelf to read
    const market_component& mc = mit->second;
    const std::size_t       ri = static_cast<std::size_t>(r);
    const float res_mult = (reg != nullptr) ? reg->price_band().reservation_mult : 0.0f;
    if (mc.inventory[ri] > 1e-4f)
    {
        if (reg != nullptr && !shelf_admits(mc, ri, res_mult, /*off_buys=*/true))
            return input_short_cause::over_ceiling;
        return input_short_cause::unknown; // on the shelf and admitted: just not enough
    }
    return input_short_cause::none_on_shelf;
}

// The pre-tick fallback: no row for this building yet, so read its staffing —
// the heuristic `hover_building_detail` always used.
building_running_state classify_unreported(const world& w, const building_component& b)
{
    building_running_state s;
    if (b.workforce_assigned < 0.1f)
    {
        s.kind   = building_run_kind::idle;
        s.reason = building_run_reason::labour_short;
        if (b.type == building_type::extraction_site)
        {
            const auto tile_it = w.tiles.find(b.tile);
            if (tile_it != w.tiles.end())
            {
                const float dep = tile_it->second
                    .resource_deposit[static_cast<std::size_t>(b.target_resource)];
                // BL-1198/BL-1199: a Well or Fishing Wharf draws no deposit, so
                // idle means labour.
                if (dep <= 0.0f &&
                    !placement_rules::is_depositless_site(w, b.tile, b.target_resource))
                    s.reason = building_run_reason::no_deposit;
            }
        }
    }
    else if (b.workforce_assigned < 0.5f)
    {
        s.kind   = building_run_kind::understaffed;
        s.reason = building_run_reason::labour_short;
    }
    return s;
}

} // namespace

building_running_state classify_building_running(const world& w, const recipe_registry* reg,
                                                 const economy_report* report, entity_id id,
                                                 const building_component& b)
{
    building_running_state s;

    // Construction outranks every other state: a site with ticks_remaining > 0
    // has no output to explain yet, whatever its staffing (BL-323 S4).
    if (b.ticks_remaining > 0)
    {
        s.kind      = building_run_kind::under_construction;
        s.eta_ticks = b.ticks_remaining;
        return s;
    }
    if (b.decommissioned)
    {
        s.kind = building_run_kind::mothballed;
        return s;
    }
    // Ports, hubs, launchpads, bases and the passive buildings produce nothing
    // and staff at zero by design (components.hpp, building_type): reading their
    // zero workforce as "labour short" would report a shortage that cannot
    // exist. A finished one that is not mothballed is simply running.
    if (b.type != building_type::extraction_site &&
        b.type != building_type::processing_facility)
        return s;
    if (b.type == building_type::processing_facility &&
        (b.recipe == no_recipe || (reg != nullptr && reg->get_recipe(b.recipe) == nullptr)))
    {
        s.kind   = building_run_kind::idle;
        s.reason = building_run_reason::no_method;
        return s;
    }

    const building_report* row = report_row(report, id);
    if (row == nullptr)
        return classify_unreported(w, b);

    s.reported = true;
    s.output   = row->output_quantity;

    // BL-1843 (LOGISTICS.md § The bill: "its card says why"): an unpaid Logistic Point
    // bill, or no haul route, idles the building - read before labour, because the idle
    // building's labour reads zero for this very reason and would blame the wrong lever.
    if (const lp_building_row* lr = lp_bill_row(report->logistic_points, id); lr != nullptr)
    {
        const lp_bill_status st = lp_bill_status_of(*lr);
        if (st != lp_bill_status::paid)
        {
            s.kind   = building_run_kind::idle;
            s.reason = (st == lp_bill_status::unpaid) ? building_run_reason::haul_unpaid
                                                      : building_run_reason::no_haul_route;
            return s;
        }
    }

    // Labour first: a building nobody staffs is short of labour whatever else is
    // short, and naming an input would send the player to the wrong market.
    const bool unstaffed = row->effective_workforce < 0.1f || b.workforce_target <= 0;

    if (row->idle || !row->active)
    {
        s.kind = building_run_kind::idle;
        if (row->exhausted)
            s.reason = building_run_reason::deposit_spent;
        else if (unstaffed)
            s.reason = building_run_reason::labour_short;
        // A dark mine is short of POWER, which the tick names as its limiting input. Its
        // method's goods never idle it (it falls back to the hand rate).
        else if (row->has_limiting && (b.type == building_type::processing_facility
                                       || row->limiting_input == resource_type::power))
        {
            s.reason      = building_run_reason::input_short;
            s.input       = row->limiting_input;
            s.input_cause = input_cause_of(w, reg, b, row->limiting_input);
        }
        else if (b.type == building_type::extraction_site)
        {
            const auto  tile_it = w.tiles.find(b.tile);
            const float dep     = (tile_it != w.tiles.end())
                ? tile_it->second.resource_deposit[static_cast<std::size_t>(b.target_resource)]
                : 0.0f;
            s.reason = (dep <= 0.0f &&
                        !placement_rules::is_depositless_site(w, b.tile, b.target_resource))
                     ? building_run_reason::no_deposit
                     : building_run_reason::none;
        }
        // Staffed, supplied and still idle: no cause is claimed. It said "labour short" here
        // (Ben, 2026-12-22: marked "no labour" at 100% workforce).
        return s;
    }

    // Producing — but at full rate?
    if (row->effective_workforce < 0.5f)
    {
        s.kind   = building_run_kind::understaffed;
        s.reason = building_run_reason::labour_short;
    }
    else if (b.type == building_type::processing_facility && row->has_limiting &&
             row->run < 0.999f)
    {
        // Running on a part batch: the scarcest input set the run fraction.
        // PARTIAL, never "Understaffed" — the labour is there, and naming it
        // would send the player to the wrong lever. A run of nothing is Idle.
        s.kind        = (row->run <= 1e-4f) ? building_run_kind::idle
                                            : building_run_kind::partial;
        s.reason      = building_run_reason::input_short;
        s.input       = row->limiting_input;
        s.input_cause = input_cause_of(w, reg, b, row->limiting_input);
    }
    return s;
}

building_recipe_read read_building_recipe(const world& w, const recipe_registry& reg,
                                          const economy_report* report, entity_id id,
                                          const building_component& b)
{
    building_recipe_read out;
    const building_report* row = report_row(report, id);
    out.reported = (row != nullptr);
    if (row != nullptr)
        out.run = row->run;

    // PRODUCTION.md § Power is an input (Ben, 2026-12-11): a powered building lists
    // Power among its inputs. The figure is the month's reported want; before a tick
    // reports, its want at full labour. Binding where the grid's fill held the run.
    const auto power_row = [&]() -> bool {
        const float need = (row != nullptr && row->power_need > 0.0f)
                         ? row->power_need
                         : building_power_need(w, reg, b, 1.0f, owner_nation_of(w, id));
        if (!(need > 0.0f) || b.decommissioned || b.state_idle || b.ticks_remaining > 0)
            return false;
        building_recipe_row in;
        in.good       = resource_type::power;
        in.has_figure = true;
        in.per_qtr    = need;
        in.grid_good  = true;
        in.binding    = row != nullptr && row->power_need > 0.0f && row->power_fill < reg.t_full();
        out.rows.push_back(in);
        return true;
    };

    if (b.type == building_type::extraction_site)
    {
        // A SITE MINES ITS TARGET (economy_system.cpp, run_extraction; PRODUCTION.md
        // § A site mines its target): one row, the good it is named for.
        power_row();
        // PRODUCTION.md § Extraction methods (BL-1867): the goods its method draws, at what
        // it drew this month - before a tick reports, at a full supply.
        if (const recipe* m = reg.extraction_method(b.recipe);
            m != nullptr && !b.decommissioned && !b.state_idle && b.ticks_remaining <= 0)
        {
            const auto mit = w.markets.find(market_for_tile(w, b.tile));
            const float units = row != nullptr && row->method_fill > 0.0f
                                    ? row->method_units / row->method_fill // the full want
                                    : extraction_nominal(w, reg, b, 1.0f) * m->output_multiplier;
            for (std::size_t r = 0; r < resource_count; ++r)
            {
                if (!(m->inputs[r] > 0.0f))
                    continue;
                building_recipe_row in;
                in.good       = static_cast<resource_type>(r);
                in.has_figure = true;
                in.per_qtr    = m->inputs[r] * std::max(0.0f, units);
                in.shelf      = mit != w.markets.end() ? std::max(0.0f, mit->second.inventory[r]) : 0.0f;
                in.binding    = row != nullptr && row->method_fill < 0.999f && row->has_limiting
                             && row->limiting_input == in.good;
                if (in.binding)
                    in.cause = input_cause_of(w, &reg, b, in.good);
                out.rows.push_back(in);
            }
        }
        building_recipe_row o;
        o.good       = b.target_resource;
        o.input      = false;
        o.has_figure = out.reported;
        o.estimated  = false;
        o.per_qtr    = out.reported ? row->output_quantity : 0.0f;
        o.total      = out.reported ? row->output_quantity : 0.0f;
        out.rows.push_back(o);
        return out;
    }
    const recipe* rc = (b.type == building_type::processing_facility) ? reg.get_recipe(b.recipe) : nullptr;
    if (rc == nullptr)
        return out;

    const market_component* m = nullptr;
    if (const auto mit = w.markets.find(market_for_tile(w, b.tile)); mit != w.markets.end())
        m = &mit->second;
    const float res_mult = reg.price_band().reservation_mult;
    const float batches  = judged_batches(reg, b);
    // WHERE THE SIM WOULD RUN NO BATCH, THE ROWS SAY SO (run_processing's own gates).
    // judged_batches cannot answer this: it reads an unstaffed building at its authored
    // staffing, never at zero, because that is the question a scorer asks of a new plant.
    if (b.decommissioned)
        out.no_draw = "It is mothballed, so it draws nothing.";
    else if (b.state_idle)
        out.no_draw = "It stands idle, so it draws nothing.";
    else if (rc->retired)
        out.no_draw = "Its recipe is retired, so it draws nothing.";
    else if (m == nullptr)
        out.no_draw = "No market stands under it, so it draws nothing.";
    else if (b.workforce_assigned <= 0.0f || b.workforce_target <= 0)
        out.no_draw = "It has no staff, so it draws nothing.";
    else if (building_supply_scalar(b) <= 0.0f)
        out.no_draw = "It is unsupplied, so it draws nothing.";
    else if (row != nullptr && row->effective_workforce <= 0.0f)
        out.no_draw = "No labour reached it last month, so it drew nothing.";
    const bool  draws    = out.no_draw == nullptr;

    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(rc->inputs[r] > 0.0f))
            continue;
        building_recipe_row in;
        in.good      = static_cast<resource_type>(r);
        in.has_figure = draws;
        in.per_qtr   = draws ? rc->inputs[r] * batches : 0.0f;
        in.grid_good = grid_good_crosses_markets(r);
        in.shelf     = m != nullptr ? std::max(0.0f, m->inventory[r]) : 0.0f;
        in.binding   = draws && row != nullptr && row->has_limiting && row->limiting_input == in.good
                    && row->run < 0.999f;
        if (draws && !in.grid_good)
        {
            const float admitted = (m != nullptr && shelf_admits(*m, r, res_mult, /*off_buys=*/true)) ? in.shelf : 0.0f;
            in.short_mirror = admitted < in.per_qtr;
        }
        // Power comes off the grid: a market's empty shelf is not why it fell short.
        if ((in.binding || in.short_mirror) && !in.grid_good)
            in.cause = input_cause_of(w, &reg, b, in.good);
        out.rows.push_back(in);
    }
    if (draws)
        power_row();
    // The report gives one total a tick: the recipe's split says whose share is whose.
    float out_units = 0.0f;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (rc->outputs[r] > 0.0f)
            out_units += rc->outputs[r];
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (!(rc->outputs[r] > 0.0f))
            continue;
        building_recipe_row o;
        o.good       = static_cast<resource_type>(r);
        o.input      = false;
        o.has_figure = out.reported;
        o.per_qtr    = (out.reported && out_units > 0.0f) ? row->output_quantity * rc->outputs[r] / out_units : 0.0f;
        out.rows.push_back(o);
    }
    return out;
}

const char* running_state_word(building_run_kind k)
{
    switch (k)
    {
    case building_run_kind::running:            return "Running";
    case building_run_kind::understaffed:       return "Understaffed";
    case building_run_kind::partial:            return "Partial";
    case building_run_kind::idle:               return "Idle";
    case building_run_kind::mothballed:         return "Mothballed";
    case building_run_kind::under_construction: return "Under construction";
    }
    return "Running";
}

std::string running_state_reason(const building_running_state& s)
{
    if (s.kind == building_run_kind::under_construction)
    {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%d tick%s", s.eta_ticks, s.eta_ticks == 1 ? "" : "s");
        return buf;
    }
    switch (s.reason)
    {
    case building_run_reason::none:          return {};
    case building_run_reason::labour_short:  return "labour short";
    case building_run_reason::no_deposit:    return "no deposit on this tile";
    case building_run_reason::deposit_spent: return "deposit spent";
    case building_run_reason::no_method:     return "no method set";
    case building_run_reason::haul_unpaid:   return "the treasury could not pay its haul bill";
    case building_run_reason::no_haul_route: return "no haul route to its market";
    case building_run_reason::input_short:
    {
        std::string out = "input short: ";
        out += resource_name(s.input);
        if (s.input_cause == input_short_cause::none_on_shelf)
            out += ", none on the shelf";
        else if (s.input_cause == input_short_cause::over_ceiling)
            out += ", over the fair-price ceiling";
        return out;
    }
    }
    return {};
}

std::string running_state_text(const building_running_state& s)
{
    std::string out = running_state_word(s.kind);
    const std::string why = running_state_reason(s);
    if (!why.empty())
    {
        out += " \xe2\x80\x94 ";
        out += why;
    }
    return out;
}

ImU32 running_state_colour(building_run_kind k)
{
    switch (k)
    {
    case building_run_kind::running:            return palette::positive;
    case building_run_kind::idle:               return palette::negative;
    case building_run_kind::mothballed:         return palette::neutral;
    case building_run_kind::understaffed:
    case building_run_kind::partial:
    case building_run_kind::under_construction: return IM_COL32(225, 180, 90, 255);
    }
    return palette::neutral;
}

} // namespace ui
