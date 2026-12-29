#include "rocket_panel.hpp"

#include "chrome_type.hpp"
#include "circum_nodes.hpp" // orbital_node_display_name
#include "core/viewer.hpp"
#include "detail_level.hpp"
#include "foldout_column.hpp"
#include "format.hpp"
#include "hover_card.hpp"
#include "market_ledger.hpp" // market_city_name
#include "nav_pane.hpp" // close_all_panels
#include "presentation.hpp"
#include "style.hpp"
#include "text_fit.hpp"
#include "world/early_space_tree_data.hpp" // the node that opens a boost method
#include "world/market_clearing.hpp" // market_for_tile
#include "world/nation_tech.hpp"
#include "world/orbital_market.hpp"
#include "world/space_command.hpp"
#include "world/space_tech_keys.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <map>

namespace ui {

namespace {

constexpr int         k_loss_days_kept = 90;
constexpr std::size_t k_losses_kept    = 8;

ImVec4 ink(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

std::string body_name(const world& w, entity_id b)
{
    const auto it = w.bodies.find(b);
    return it != w.bodies.end() ? it->second.name : std::string("?");
}

std::string good_name(resource_type r) { return presentation_of(r).name; }

/// A quantity that never rounds something to nothing.
std::string qty_text(float q)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, q >= 100.0f ? "%.0f" : q >= 1.0f ? "%.1f" : q > 0.0f ? "%.2f" : "0",
                  static_cast<double>(q));
    return buf;
}

std::string money_text(float v)
{
    if (std::fabs(v) >= 10.0f)
        return fmt::credits(static_cast<double>(v));
    char buf[32];
    std::snprintf(buf, sizeof buf, "Cr %.2f", static_cast<double>(v));
    return buf;
}

/// Where the last item landed, for a check to press.
void publish(ui_state::rocket_press& p, const std::string& label, bool enabled = true,
             const std::string& reason = {}, bool active = false)
{
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    p.label   = label;
    p.x       = (mn.x + mx.x) * 0.5f;
    p.y       = (mn.y + mx.y) * 0.5f;
    p.enabled = enabled;
    p.reason  = reason;
    p.active  = active;
}

/// A hover drawn over a disabled control too: the shut control says why.
void hover(const std::string& text)
{
    if (!text.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", text.c_str());
}

void queue(const world& w, ui_state& ui, space_verb v, uint32_t subject, uint32_t target,
           int slot = -1, float amount = 0.0f)
{
    space_command c;
    c.nation  = viewing_nation(w);
    c.verb    = static_cast<uint8_t>(v);
    c.subject = subject;
    c.target  = target;
    c.slot    = slot;
    c.amount  = amount;
    ui.space.pending.push_back(c);
}

/// One of a setting's choices: amber and bordered while it holds (STYLE.md § 5).
bool choice(const char* label, bool active)
{
    if (active)
    {
        const ImU32 none = style::alpha(style::well_alt, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, none);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, none);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, style::bezel_lo);
        ImGui::PushStyleColor(ImGuiCol_Text, style::amber);
        ImGui::PushStyleColor(ImGuiCol_Border, style::amber);
    }
    const bool hit = ImGui::SmallButton(label);
    if (active)
        ImGui::PopStyleColor(5);
    return hit;
}

std::string method_goods(const boost_method& m)
{
    std::string s;
    for (const boost_good& g : m.goods)
    {
        if (!(g.qty > 0.0f))
            continue;
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s%.3g %s", s.empty() ? "" : " + ", static_cast<double>(g.qty),
                      good_name(g.resource).c_str());
        s += buf;
    }
    return s;
}

/// Method @p i in two lines: the goods of one boost and their price, and the rate.
std::string method_line(const world& w, const recipe_registry& reg, entity_id pad, uint8_t i)
{
    const boost_method m     = boost_method_at(reg.space_assets(), i);
    const float        price = rocket_boost_method_price(w, reg, pad, i);
    char buf[224];
    std::snprintf(buf, sizeof buf, "One boost: %s%s%s\nUp to %.0f boost a month", method_goods(m).c_str(),
                  price > 0.0f ? ", " : "", price > 0.0f ? money_text(price).c_str() : "",
                  static_cast<double>(m.per_day) * k_econ_tick_days);
    return buf;
}

// ── The quotes the tab draws ────────────────────────────────────────────────

/// Quotes walk the orbital graph and every good, so they are kept and refreshed a few
/// times a second, or at once when what they read has moved.
bool trades_between(const world& w, entity_id nation, entity_id a, entity_id b)
{
    if (is_station_of(w, nation, b))
        return true; // a station is a trip's end wherever it is, its own body included
    return rocket_pad_body(w, nation, a) != rocket_pad_body(w, nation, b);
}

/// A pad by its body, and by its market's city too where the nation has two pads there.
std::string pad_name(const world& w, entity_id nation, const std::vector<entity_id>& pads, entity_id pad)
{
    if (is_station_of(w, nation, pad))
    {
        // Two of the nation's at one node are told apart by their order.
        const orbital_node node = w.stations.at(pad).node;
        int nth = 0, there = 0;
        for (const auto& [sid, st] : w.stations) // ascending
            if (st.owner == nation && st.node == node)
            {
                ++there;
                nth += sid <= pad ? 1 : 0;
            }
        return (there > 1 ? "Station " + std::to_string(nth) + ", " : std::string("Station, "))
             + orbital_node_display_name(w, node);
    }
    const entity_id body = rocket_pad_body(w, nation, pad);
    const auto same = std::count_if(pads.begin(), pads.end(),
                                    [&](entity_id p) { return rocket_pad_body(w, nation, p) == body; });
    if (same < 2)
        return body_name(w, body);
    return body_name(w, body) + " (" + market_city_name(w, market_for_tile(w, w.buildings.at(pad).tile)) + ")";
}

struct quote_cache
{
    std::string                    key;
    int                            frame = -1000;
    std::vector<entity_id>         pads;
    std::vector<entity_id>         ends;   ///< The pads, then the nation's stations: where a trip may go.
    std::vector<rocket_trip_quote> quotes; ///< Every pad and end that trade, by `pads` then `ends` order.
};
quote_cache g_quotes;

const quote_cache& quotes_for(const world& w, const recipe_registry& reg, entity_id nation)
{
    const std::vector<entity_id> pads = rocket_trade_pads(w, nation);
    std::string key = std::to_string(nation) + "/" + std::to_string(w.current_day_tick) + "/"
                    + std::to_string(w.current_econ_tick) + "/" + std::to_string(w.rocket_flights.size());
    for (const entity_id p : pads)
    {
        const building_component& b = w.buildings.at(p);
        key += "/" + std::to_string(p) + (b.one_way_arrivals ? "o" : "r") + std::to_string(b.boost_method);
    }
    std::vector<entity_id> ends = pads;
    for (const entity_id sid : rocket_trade_stations(w, nation))
    {
        ends.push_back(sid);
        key += "/s" + std::to_string(sid) + ":" + std::to_string(static_cast<int>(station_dock_left(w, sid)));
    }
    for (const auto& [id, o] : w.rocket_orders)
        if (o.nation == nation)
            key += "/" + std::to_string(id) + ":" + std::to_string(o.qty);
    const int frame = ImGui::GetFrameCount();
    if (key != g_quotes.key || frame < g_quotes.frame || frame - g_quotes.frame >= 30)
    {
        g_quotes.key   = std::move(key);
        g_quotes.frame = frame;
        g_quotes.pads  = pads;
        g_quotes.ends  = ends;
        g_quotes.quotes.clear();
        for (const entity_id a : pads)
            for (const entity_id b : ends)
                if (trades_between(w, nation, a, b))
                    g_quotes.quotes.push_back(quote_rocket_trip(w, reg, nation, a, b));
    }
    return g_quotes;
}

/// The quote reached its load and its boost, so its figures are the trip's.
bool priced(const rocket_trip_quote& q)
{
    return (!q.load.goods.empty() || (q.to_station && q.return_profit > 0.0f)) && std::isfinite(q.boost());
}

std::string verdict_text(const rocket_trip_quote& q)
{
    return q.flies() ? "Flies, " + fmt::signed_delta(static_cast<double>(q.trip_profit())) + " cr"
                     : std::string(rocket_trip_block_text(q.block));
}

std::string trip_text(const world& w, const rocket_trip_quote& q)
{
    const int32_t out = rocket_trip_days(w, q, false);
    if (out < 0)
        return "No way runs there.";
    char buf[96];
    if (q.one_way)
        std::snprintf(buf, sizeof buf, "One way trip, %d days", out);
    else
        std::snprintf(buf, sizeof buf, "Round trip, %d days out, %d back", out,
                      rocket_trip_days(w, q, true));
    return buf;
}

// ── The standing orders ─────────────────────────────────────────────────────

void draw_orders(const world& w, const recipe_registry& reg, ui_state& ui, const rocket_trip_quote& q,
                 entity_id from, entity_id to, ui_state::rocket_pair_drawn& out)
{
    const entity_id nation = viewing_nation(w);
    chrome::label("Standing orders");
    hover("Loaded first every month, even at a loss.\nOther goods fill the weight left over.");

    int held = 0;
    for (const auto& [id, o] : w.rocket_orders)
        held += o.nation == nation ? 1 : 0;

    static std::map<uint32_t, float> edits; // the amount being typed, per order
    const float box = ImGui::GetFrameHeight();
    const float num = ui::px(64.0f);
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float row_w = std::min(ImGui::GetContentRegionAvail().x, ui::px(460.0f));
    for (const auto& [id, o] : w.rocket_orders)
    {
        if (o.nation != nation || o.from_pad != from || o.to_pad != to)
            continue;
        ImGui::PushID(static_cast<int>(id));
        const float left = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, ink(presentation_of(o.resource).colour));
        fit_text(text_box::table_cell, "market.rocket.order", good_name(o.resource).c_str(),
                 std::max(ui::px(24.0f), row_w - num - box - 2.0f * gap));
        ImGui::PopStyleColor();
        hover(qty_text(o.sent) + " of " + qty_text(o.qty) + " flown this month.");
        ImGui::SameLine(left + row_w - num - box - gap);
        const auto eit = edits.find(id);
        float      v   = eit != edits.end() ? eit->second : o.qty;
        ImGui::SetNextItemWidth(num);
        if (ImGui::InputFloat("##qty", &v, 0.0f, 0.0f, "%.1f"))
            edits[id] = v;
        ui_state::rocket_order_drawn row;
        row.id   = id;
        row.good = good_name(o.resource);
        row.qty  = o.qty;
        publish(row.edit, "Units a month");
        hover("Units a month. Type another amount.");
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            if (std::isfinite(v) && v > 0.0f && v <= k_rocket_qty_max && v != o.qty)
                queue(w, ui, space_verb::set_rocket_order, from, to, static_cast<int>(o.resource), v);
            edits.erase(id);
        }
        else if (!ImGui::IsItemActive())
            edits.erase(id);
        ImGui::SameLine();
        if (ImGui::Button("x", {box, box}))
            queue(w, ui, space_verb::clear_rocket_order, 0, id);
        publish(row.clear, "Clear order");
        hover("Clear this order.");
        out.orders.push_back(std::move(row));
        ImGui::PopID();
    }

    // Add: a good and its units a month.
    const auto mit     = w.markets.find(q.from_market);
    const auto offered = [&](std::size_t r) {
        return (!is_station_of(w, nation, to) || orbital_good(r)) && rocket_cargo_weight(r, 1.0f) > 0.0f && ui.goods_known.test(r)
            && (mit == w.markets.end() || mit->second.base_price[r] > 0.0f);
    };
    int& good = ui.rocket.form_good;
    if (good < 0 || static_cast<std::size_t>(good) >= resource_count || !offered(static_cast<std::size_t>(good)))
    {
        good = -1;
        for (std::size_t r = 0; r < resource_count && good < 0; ++r)
            if (offered(r))
                good = static_cast<int>(r);
    }
    ImGui::SetNextItemWidth(row_w);
    if (ImGui::BeginCombo("##order_good", good >= 0 ? good_name(static_cast<resource_type>(good)).c_str() : "-"))
    {
        for (std::size_t r = 0; r < resource_count; ++r)
            if (offered(r)
                && ImGui::Selectable(good_name(static_cast<resource_type>(r)).c_str(), good == static_cast<int>(r)))
                good = static_cast<int>(r);
        ImGui::EndCombo();
    }
    publish(out.form_good, "Good");
    if (good >= 0)
    {
        const float unit = rocket_cargo_weight(static_cast<std::size_t>(good), 1.0f);
        if (unit > 0.0f)
            hover("One rocket carries up to " + qty_text(rocket_stats_of(w, nation, reg.rockets()).payload / unit)
                  + " units of it.");
    }
    float&      qty  = ui.rocket.form_qty;
    const float left = ImGui::GetCursorPosX();
    ImGui::SetNextItemWidth(num);
    ImGui::InputFloat("##order_qty", &qty, 0.0f, 0.0f, "%.1f");
    publish(out.form_qty, "Units a month");
    if (!std::isfinite(qty) || qty < 0.0f)
        qty = 0.0f;
    qty = std::min(qty, k_rocket_qty_max);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("units a month");
    const float add_w = ImGui::CalcTextSize("Add").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(left + row_w - add_w);
    std::string why;
    if (good < 0)
        why = "No good to carry.";
    else if (!(qty > 0.0f))
        why = "Set how many units a month.";
    else if (static_cast<std::size_t>(held) >= k_rocket_orders_per_nation)
        why = "You hold the most standing orders allowed.";
    ImGui::BeginDisabled(!why.empty());
    if (ImGui::Button("Add"))
        queue(w, ui, space_verb::set_rocket_order, from, to, good, qty);
    ImGui::EndDisabled();
    publish(out.add, "Add", why.empty(), why);
    hover(!why.empty() ? why : "Carry this every month.\nThe same good again replaces its order.");
}

// ── One pair, opened ────────────────────────────────────────────────────────

void draw_pair_detail(const world& w, const recipe_registry& reg, ui_state& ui, const rocket_trip_quote& q,
                      entity_id from, entity_id to, ui_state::rocket_pair_drawn& out)
{
    const float avail = ImGui::GetContentRegionAvail().x;
    const auto  line  = [&](const std::string& s, ImU32 col) {
        ImGui::PushStyleColor(ImGuiCol_Text, ink(col));
        wrap_text(text_box::foldout_column, "market.rocket.line", s.c_str(), avail);
        ImGui::PopStyleColor();
    };
    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);

    if (q.from_body != null_entity && q.to_body != null_entity)
    {
        out.trip = trip_text(w, q);
        line(out.trip, plain);
        hover(q.to_station ? "The rocket trades at the Dock, refuels and flies home."
              : q.one_way ? "Set on the receiving Launchpad's card.\nThe rocket stays there."
                        : "Set on the receiving Launchpad's card.\nThe rocket loads there and flies home.");
    }
    if (q.relay != null_entity)
    {
        line("Refuels at your station, " + orbital_node_display_name(w, w.stations.at(q.relay).node), plain);
        hover("One fuelling does not cover the trip.\nIts cargo counts against that Dock's month.");
    }
    if (q.block == rocket_trip_block::out_of_range && q.range > 0.0f && std::isfinite(q.dv_out + q.dv_back))
    {
        char buf[96];
        std::snprintf(buf, sizeof buf, "The trip takes %.0f%% of what one fuelling covers.",
                      100.0 * static_cast<double>((q.dv_out + q.dv_back) / q.range));
        line(buf, palette::negative);
        line("A station with a working Dock on the way would let it refuel.", palette::neutral);
    }

    int flying = 0;
    for (const auto& [id, f] : w.rocket_flights)
        flying += f.nation == q.nation && f.from_pad == from && f.to_pad == to ? 1 : 0;
    if (flying > 0)
        line(std::to_string(flying) + (flying == 1 ? " rocket is on this trip now." : " rockets are on this trip now."),
             plain);

    if (!q.load.goods.empty())
    {
        constexpr ImGuiTableFlags tf = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings
                                     | ImGuiTableFlags_RowBg;
        if (ImGui::BeginTable("##load", 4, tf, {std::min(avail, ui::px(460.0f)), 0.0f}))
        {
            ImGui::TableSetupColumn("Load", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Units", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("Weight", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthFixed);
            chrome::headers_row();
            const auto right = [](const std::string& s) {
                const float cw = ImGui::GetContentRegionAvail().x, tw = ImGui::CalcTextSize(s.c_str()).x;
                if (cw > tw)
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + cw - tw);
                ImGui::TextUnformatted(s.c_str());
            };
            for (const rocket_cargo& g : q.load.goods)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::PushStyleColor(ImGuiCol_Text, ink(presentation_of(g.resource).colour));
                fit_text(text_box::table_cell, "market.rocket.load", good_name(g.resource).c_str(),
                         std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x));
                ImGui::PopStyleColor();
                const std::string wt = qty_text(rocket_cargo_weight(static_cast<std::size_t>(g.resource), g.qty));
                ImGui::TableSetColumnIndex(1);
                right(qty_text(g.qty));
                ImGui::TableSetColumnIndex(2);
                right(wt);
                ImGui::TableSetColumnIndex(3);
                right(fmt::abbreviate(static_cast<double>(g.cost)));
                out.load.push_back(good_name(g.resource) + " " + qty_text(g.qty) + " / " + wt);
            }
            ImGui::EndTable();
        }
        out.weight = "Weight " + qty_text(q.load.weight) + " of " + qty_text(q.payload);
        line(out.weight, plain);
        hover("The most weight one rocket lifts.");
    }
    else if (priced(q))
        line("Flies up empty, for what it brings down.", plain);
    if (priced(q) && q.boost() > 0.0f)
    {
        out.boost = "Boost " + qty_text(q.boost()) + " of " + qty_text(q.boost_held) + " held";
        line(out.boost, q.boost() > q.boost_held ? palette::negative : plain);
        hover(q.one_way ? "The whole trip's boost leaves the pad at launch."
                        : "Boost for both ways leaves the pad at launch.");
    }
    if (priced(q))
    {
        out.profit = "Profit " + money_text(q.trip_profit());
        line(out.profit, q.trip_profit() > 0.0f ? palette::positive : palette::negative);
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Cargo out: %s", money_text(q.load.profit()).c_str());
            if (!q.one_way)
                ImGui::Text("Return load: %s", money_text(q.return_profit).c_str());
            ImGui::Text("Boost: %s", money_text(-q.boost() * q.boost_price).c_str());
            ImGui::Text("Rocket wear: %s", money_text(-q.wear * q.rocket_price).c_str());
            ImGui::TextDisabled("At today's prices. A landed load is sold over up to %d months.", k_rocket_unload_months);
            ImGui::EndTooltip();
        }
    }
    out.reason = q.flies() ? std::string("Launches when the month closes.")
                           : std::string(rocket_trip_block_text(q.block)) + ".";
    line(out.reason, q.flies() ? palette::neutral : palette::negative);
    ImGui::Spacing();
    draw_orders(w, reg, ui, q, from, to, out);
}

} // namespace

std::string boost_method_technology(const boost_method& m)
{
    if (m.mechanic.empty())
        return {};
    for (const io::es::effect& e : io::es::effects)
        if (e.node >= 0 && e.target != nullptr && m.mechanic == e.target)
            return io::es::nodes[static_cast<std::size_t>(e.node)].name;
    return "a technology you do not hold";
}

void open_rocket_trade(ui_state& ui)
{
    const bool there = ui.show_market_ledger && ui.market_ledger_view == 2;
    close_all_panels(ui);
    if (there)
        return;
    ui.show_market_ledger = true;
    ui.market_ledger_view = 2;
    ui.overlay            = overlay_mode::market; // the lens the rail slot arms (market.md § 3)
}

void draw_pad_card_section(const world& w, const recipe_registry& reg, const economy_report& report,
                           ui_state& ui, entity_id pad)
{
    const auto bit = w.buildings.find(pad);
    if (bit == w.buildings.end())
        return;
    const building_component& b      = bit->second;
    const entity_id           nation = viewing_nation(w);
    auto&                     out    = ui.rocket.pad;
    out     = {};
    out.pad = pad;

    // A refused press on this card is said here: no other surface repeats it.
    if (const std::string& msg = ui.space.message;
        (msg.rfind("Arriving rockets", 0) == 0 || msg.rfind("Boost method", 0) == 0)
        && msg.find("refused") != std::string::npos)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ink(palette::negative));
        wrap_text(text_box::foldout_column, "selection.pad.refused", msg.c_str(), ImGui::GetContentRegionAvail().x);
        ImGui::PopStyleColor();
    }

    char buf[128];
    // Both lines are a month's most (Ben, 2026-12-28), as the table beside them is.
    std::snprintf(buf, sizeof buf, "Rockets %.1f / %.0f, up to +%.3g a month", static_cast<double>(b.rockets),
                  static_cast<double>(reg.rockets().pad_storage), static_cast<double>(reg.rockets().pad_buys_per_month));
    out.rockets = buf;
    {
        const char* label = "Rocket trade";
        const float bw    = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        fit_text(text_box::table_cell, "selection.pad.rockets", buf,
                 ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x);
        hover("Bought off this market while there is room.\nEach launch takes one whole rocket.");
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - bw));
        const bool there = ui.show_market_ledger && ui.market_ledger_view == 2;
        if (choice(label, there))
            open_rocket_trade(ui);
        publish(out.door, label, true, {}, there);
        hover("Trips between your Launchpads,\nand your standing orders.");
    }

    const uint8_t      now = pad_boost_method(w, nation, b);
    const boost_method m   = boost_method_at(reg.space_assets(), now);
    std::snprintf(buf, sizeof buf, "Boost %.1f / %.0f, up to +%.0f a month", static_cast<double>(b.boost),
                  static_cast<double>(reg.space_assets().boost_cap), static_cast<double>(m.per_day) * k_econ_tick_days);
    out.boost = buf;
    fit_text(text_box::table_cell, "selection.pad.boost", buf, ImGui::GetContentRegionAvail().x);
    hover("Made from goods off this market's shelf.\nEvery launch spends it.");

    // What it paid for them last month (Ben, 2026-12-24): the bill the clear booked, or the goods it lacked.
    {
        std::string line, tip;
        const auto  row = report.pad_goods.find(pad);
        if (row != report.pad_goods.end() && row->second.cost > 0.0f)
        {
            line = "Paid " + money_text(row->second.cost) + " for goods last month";
            for (std::size_t r = 0; r < resource_count; ++r)
                if (row->second.goods[r] > 0.0f)
                    tip += (tip.empty() ? "" : "\n") + qty_text(row->second.goods[r]) + " "
                         + good_name(static_cast<resource_type>(r));
        }
        else if (b.boost < reg.space_assets().boost_cap)
        {
            line = "Bought no goods last month";
            if (const auto mk = w.markets.find(market_for_tile(w, b.tile)); mk != w.markets.end())
                for (const boost_good& g : m.goods)
                    if (g.qty > 0.0f && !(mk->second.inventory[static_cast<std::size_t>(g.resource)] > 0.0f))
                        tip += (tip.empty() ? "" : "\n") + std::string("None on this market: ") + good_name(g.resource);
        }
        out.bought = line;
        if (!line.empty())
        {
            fit_text(text_box::table_cell, "selection.pad.bought", line.c_str(), ImGui::GetContentRegionAvail().x);
            if (!tip.empty())
                hover(tip.c_str());
        }
    }

    // What a rocket landing HERE does. Pressing the lit "One way trip" goes back to a round trip.
    ImGui::TextDisabled("Rockets landing here");
    const auto arrivals = [&](int i, const char* label, bool one_way, const char* tip) {
        const bool on = b.one_way_arrivals == one_way;
        if (choice(label, on) && (!on || one_way))
            queue(w, ui, space_verb::set_pad_arrivals, pad, !on && one_way ? 1u : 0u);
        publish(out.arrivals[i], label, true, {}, on);
        hover(tip);
    };
    arrivals(0, "Round trip only", false, "They load here and fly home.\nLaunching one spends boost for both ways.");
    ImGui::SameLine();
    arrivals(1, "One way trip", true, "They stay, sold to this market.\nLaunching one spends boost one way only.");

    // How the pad makes its boost: each method's goods, cost and rate; a shut one names its technology.
    ImGui::SetNextItemWidth(-FLT_MIN);
    const std::string face = "Boost: " + std::string(m.name);
    if (ImGui::BeginCombo("##boost_method", face.c_str(), ImGuiComboFlags_HeightLargest))
    {
        for (uint8_t i = 0; i < k_boost_method_count; ++i)
        {
            const boost_method mi   = boost_method_at(reg.space_assets(), i);
            const bool         can  = boost_method_open(w, nation, i);
            const std::string  need = can ? std::string() : "Needs " + boost_method_technology(mi);
            const std::string  text = std::string(mi.name) + (can ? std::string() : " - " + need) + "\n"
                                    + method_line(w, reg, pad, i);
            if (ImGui::Selectable((text + "##m" + std::to_string(i)).c_str(), i == now,
                                  can ? 0 : ImGuiSelectableFlags_Disabled)
                && i != now)
                queue(w, ui, space_verb::set_boost_method, pad, i);
            ui_state::rocket_press p;
            publish(p, text, can, need, i == now);
            out.methods.push_back(std::move(p));
            if (i + 1 < k_boost_method_count)
                ImGui::Separator();
        }
        ImGui::EndCombo();
        out.method.label = face;
    }
    else
    {
        publish(out.method, face);
        hover(method_line(w, reg, pad, now));
    }
}

void draw_rocket_trade_tab(const world& w, const recipe_registry& reg, ui_state& ui)
{
    auto& out = ui.rocket.trade;
    out.drawn = true;
    const entity_id    nation = viewing_nation(w);
    const quote_cache& c      = quotes_for(w, reg, nation);

    if (ImGui::BeginChild("##rockets_scroll", {0.0f, 0.0f}, false))
    {
        ui::foldout_scroll_child("##rockets_scroll");
        const float avail = ImGui::GetContentRegionAvail().x;
        if (c.quotes.empty())
        {
            const std::string have = c.pads.empty()
                ? std::string("You hold none.")
                : "You hold one, on " + body_name(w, rocket_pad_body(w, nation, c.pads.front())) + ".";
            const std::string need = "Rockets trade between your Launchpads on two bodies, or with your stations. " + have;
            const std::string next = !nation_has_mechanic(w, nation, space_keys::dispatch)
                ? "Research Rocketry first."
                : c.pads.empty() ? "Build a Launchpad."
                                 : "Launch a station core and fit it with a Dock, or found a base on another body with a Lander.";
            out.empty = need + " " + next;
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            wrap_text(text_box::foldout_column, "market.rocket.empty", need.c_str(), avail);
            ImGui::Spacing();
            wrap_text(text_box::foldout_column, "market.rocket.empty", next.c_str(), avail);
            ImGui::PopStyleColor();
        }
        std::size_t n = 0;
        for (std::size_t i = 0; i < c.pads.size(); ++i)
            for (std::size_t j = 0; j < c.ends.size(); ++j)
            {
                if (!trades_between(w, nation, c.pads[i], c.ends[j]))
                    continue;
                const rocket_trip_quote& q = c.quotes[n++];
                const entity_id from = c.pads[i], to = c.ends[j];
                const int       key  = static_cast<int>(i * 32u + j);
                ui_state::rocket_pair_drawn row;
                row.from    = from;
                row.to      = to;
                row.head    = pad_name(w, nation, c.pads, from) + " > " + pad_name(w, nation, c.pads, to);
                row.flies   = q.flies();
                row.verdict = verdict_text(q);
                ImGui::PushID(key);
                const float right = ImGui::GetCursorScreenPos().x + avail;
                ImGui::AlignTextToFramePadding();
                gutter_text(ImGui::GetColorU32(ImGuiCol_Text), row.head.c_str());
                disclosure_controls(ui, detail_surface::rocket_trip, key);
                {
                    const float half = (ImGui::GetItemRectMax().x - ImGui::GetItemRectMin().x) * 0.5f;
                    publish(row.full, "Full canvas");
                    row.fold       = row.full;
                    row.fold.label = "Expand here";
                    row.fold.x     = right - disclosure_gutter_width() + half;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, ink(q.flies() ? palette::positive : palette::neutral));
                wrap_text(text_box::foldout_column, "market.rocket.verdict", row.verdict.c_str(), avail);
                ImGui::PopStyleColor();
                row.open = is_open_in_place(ui, detail_surface::rocket_trip, key);
                if (row.open)
                    draw_pair_detail(w, reg, ui, q, from, to, row);
                ImGui::Separator();
                // Open on the canvas too, its presses are the ones published.
                if (fold_overlay_begin(ui, detail_surface::rocket_trip, key, row.head.c_str()))
                {
                    ui_state::rocket_pair_drawn big = row;
                    big.load.clear();
                    big.orders.clear();
                    big.open = true;
                    draw_pair_detail(w, reg, ui, q, from, to, big);
                    fold_overlay_end(ui);
                    row = std::move(big);
                }
                ImGui::PopID();
                out.pairs.push_back(std::move(row));
            }
        // The seam's answer to the last press made here.
        const std::string& msg = ui.space.message;
        if (msg.rfind("Standing order", 0) == 0)
        {
            out.message = msg;
            ImGui::PushStyleColor(ImGuiCol_Text, ink(palette::neutral));
            wrap_text(text_box::foldout_column, "market.rocket.message", msg.c_str(), avail);
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
}

// ── In flight ───────────────────────────────────────────────────────────────

space_journey_row rocket_journey(const world& w, uint32_t id)
{
    space_journey_row r;
    const auto it = w.rocket_flights.find(id);
    if (it == w.rocket_flights.end())
        return r;
    const rocket_flight& f    = it->second;
    const bool           home = f.phase == rocket_flight_phase::returning;
    r.id        = id;
    r.what      = f.kind == rocket_flight_kind::lander ? "Lander" : home ? "Rocket, going home" : "Rocket";
    const std::string far = f.to_station ? "station, " + body_name(w, f.to_body) : body_name(w, f.to_body);
    r.from      = home ? far : body_name(w, f.from_body);
    r.to        = home ? body_name(w, f.from_body) : far;
    r.cost_paid = -1.0f;
    for (const rocket_cargo& g : f.cargo)
        r.cargo.push_back(good_name(g.resource) + " x" + qty_text(g.qty));
    if (f.colonists > 0)
        r.cargo.push_back(std::to_string(f.colonists) + "k colonists");
    if (r.cargo.empty())
        r.cargo.push_back("No cargo");
    const int32_t left = rocket_flight_days_left(w, f);
    const int32_t all  = std::max(1, rocket_flight_days_total(w, f));
    r.wait      = rocket_flight_wait_text(rocket_flight_waiting(w, f));
    r.days_left = std::max(0, static_cast<int>(left));
    r.share     = left < 0 ? 0.0f : std::clamp(1.0f - static_cast<float>(left) / static_cast<float>(all), 0.0f, 1.0f);
    if (r.wait.empty() && left >= 0)
    {
        const fmt::calendar_date d =
            fmt::date_from_day(static_cast<uint64_t>(std::max(0, w.current_day_tick)) + static_cast<uint64_t>(left));
        r.lands = "Lands " + std::string(fmt::month_abbrev(d.month)) + " " + fmt::ordinal_day(d.day) + ", "
                + std::to_string(d.year);
    }
    return r;
}

std::vector<space_journey_row> rocket_journeys(const world& w, entity_id nation)
{
    // Each row walks the orbital graph hop by hop, so the rows are kept as the quotes are.
    static std::string key;
    static int         drawn = -1000;
    static std::vector<space_journey_row> out;
    if (nation == null_entity)
        return {};
    std::string now = std::to_string(nation) + "/" + std::to_string(w.current_day_tick);
    for (const auto& [id, f] : w.rocket_flights)
        if (f.nation == nation)
            now += "/" + std::to_string(id) + ":" + std::to_string(f.hop_days);
    const int frame = ImGui::GetFrameCount();
    if (now == key && frame >= drawn && frame - drawn < 30)
        return out;
    key   = std::move(now);
    drawn = frame;
    out.clear();
    for (const auto& [id, f] : w.rocket_flights)
        if (f.nation == nation)
            out.push_back(rocket_journey(w, id));
    std::stable_sort(out.begin(), out.end(), [](const space_journey_row& x, const space_journey_row& y) {
        return x.days_left < y.days_left;
    });
    return out;
}

std::string draw_rocket_flight_card(const world& w, uint32_t id, int others, ImVec2 mouse)
{
    const space_journey_row r = rocket_journey(w, id);
    if (r.what.empty())
        return {};
    std::string said = r.what + " | " + r.from + " > " + r.to;
    for (const std::string& c : r.cargo)
        said += " | " + c;
    if (!r.wait.empty())
        said += " | Waiting: " + r.wait;
    else if (!r.lands.empty())
        said += " | " + r.lands;
    draw_hover_card(mouse, [&] {
        chrome::title(r.what.c_str(), palette::selection);
        ImGui::TextWrapped("%s > %s", r.from.c_str(), r.to.c_str());
        for (const std::string& c : r.cargo)
            ImGui::TextWrapped("%s", c.c_str());
        if (!r.wait.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ink(palette::negative));
            ImGui::TextWrapped("Waiting: %s", r.wait.c_str());
            ImGui::PopStyleColor();
        }
        else if (!r.lands.empty())
            ImGui::TextDisabled("%s", r.lands.c_str());
        if (others > 0)
            ImGui::TextDisabled("%d more here", others);
    });
    return said;
}

void note_rocket_losses(const world& w, const std::vector<rocket_loss>& losses, ui_state& ui)
{
    auto&     kept  = ui.rocket.losses;
    const int today = w.current_day_tick;
    kept.erase(std::remove_if(kept.begin(), kept.end(),
                              [&](const ui_state::rocket_loss_note& n) { return today - n.day > k_loss_days_kept; }),
               kept.end());
    const entity_id me = viewing_nation(w);
    for (const rocket_loss& l : losses)
    {
        if (me == null_entity || l.nation != me)
            continue;
        const bool  home   = l.phase == rocket_flight_phase::returning;
        const bool  lander = l.kind == rocket_flight_kind::lander;
        std::string s = std::string(lander ? "Lander" : "Rocket") + " from "
                      + body_name(w, home ? l.to_body : l.from_body) + " to "
                      + body_name(w, home ? l.from_body : l.to_body) + " destroyed at "
                      + orbital_node_display_name(w, l.node);
        if (l.cargo > 0.0f)
            s += ", with " + qty_text(l.cargo) + " units of cargo";
        if (l.colonists > 0)
            s += (l.cargo > 0.0f ? " and " : ", with ") + std::to_string(l.colonists) + "k colonists";
        // A lost Lander has its own notice (lander_panel.cpp), so the strip does not say it twice.
        kept.push_back({s + ".", today, lander, !lander});
    }
    if (kept.size() > k_losses_kept)
        kept.erase(kept.begin(), kept.end() - static_cast<std::ptrdiff_t>(k_losses_kept));
}

} // namespace ui
