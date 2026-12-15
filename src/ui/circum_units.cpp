#include "circum_units.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "space_design_canvas.hpp" // BL-1799: the Design tab's Space rows open it

#include "highlight.hpp"
#include "hover_card.hpp"
#include "icons.hpp"
#include "presentation.hpp"
#include "ship_model.hpp" // BL-1825: close in, a fleet mark draws as its ships' models
#include "stat_grid.hpp"  // BL-1794: the fleet card's stat grid
#include "text_fit.hpp"   // fit_width: the header's back press
#include "ui_scale.hpp"   // px
#include "view_nav.hpp"   // focus_on_body: the card's 'go to'

#include "world/debris.hpp"
#include "world/offworld_base.hpp"  // BL-1610: the base orders (embark, found) and their dials
#include "world/space_assets.hpp"   // space_home_body_of: where colonists board
#include "world/space_convoy.hpp"   // space_haul: the base kit held aboard a landed Lander
#include "world/space_tech_keys.hpp" // space_keys::base_founding
#include "world/survey_system.hpp"  // survey_tile_mapped / _prospected: a site's two survey steps
#include "world/nation_tech.hpp"   // nation_has_mechanic: which items the designer offers
#include "world/province.hpp"      // province_holder_for: whose ground a bombard row strikes
#include "world/orbital_graph.hpp"
#include "world/solar_storm.hpp"
#include "world/space_bombard.hpp"
#include "world/space_command.hpp"
#include "world/space_units.hpp"
#include "world/stations.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace ui {

namespace {

constexpr float k_fleet_r   = k_solar_fleet_mark_r;  ///< A Solar fleet mark's radius, px (constant at any zoom).
/// A Circumplanetary fleet mark's radius, px: the rung's mark floor (Ben, 2026-12-02,
/// space playtest), about twice the Solar mark so its hull glyph reads.
constexpr float k_circum_fleet_r = k_circum_fleet_mark_r;

/// BL-1825: a mark becomes its group's models (the first three hulls, ascending id).
void set_model(const world& w, circum_fleet_mark& m, float model_r)
{
    if (model_r <= 0.0f)
        return;
    const std::vector<int> hulls = space_unit_group_hulls(w, m.lead, 3);
    m.model  = !hulls.empty();
    m.hull_n = static_cast<int>(hulls.size());
    for (int i = 0; i < m.hull_n; ++i)
        m.hulls[i] = hulls[static_cast<std::size_t>(i)];
    m.r = model_r;
}
constexpr float k_gap       = 4.0f;
constexpr float k_hit_pad   = 2.0f;
#define IO_DV "\xE2\x88\x86v" // U+2206, the glyph the space ledger prints for delta-v

const space_unit* find_unit(const world& w, entity_id id)
{
    const auto it = w.space_units.find(id);
    return it != w.space_units.end() ? &it->second : nullptr;
}

const char* state_label(space_unit_state s)
{
    switch (s)
    {
        case space_unit_state::idle:       return "idle in orbit";
        case space_unit_state::docked:     return "docked";
        case space_unit_state::in_transit: return "in transit";
        case space_unit_state::landed:     return "landed";
    }
    return "?";
}

/// The point on a node's orbit where fleets ride (BL-1795, space assets orbit):
/// the low orbit's upper left, the high orbit's upper right, a diamond halo's
/// top, walked along the orbit by @p arc px - and the whole run advanced by the
/// node's date phase, so an idle fleet circles its node as a moon does.
ImVec2 orbit_fleet_point(const circum_node_mark& m, float arc)
{
    constexpr float k_pi = 3.14159265f;
    const bool  ring = m.ring_r > 0.0f;
    const bool  low  = m.node.kind == orbital_node_kind::low_orbit;
    const float th0  = !ring ? k_pi * 1.5f : low ? k_pi * 1.25f : k_pi * 1.75f; // screen angles: up is negative y
    const float dir  = ring && low ? -1.0f : 1.0f;
    return circum_orbit_point(m, th0 + dir * arc / std::max(1.0f, m.orbit_r));
}

const circum_node_mark* mark_of(const std::vector<circum_node_mark>& nodes, orbital_node n)
{
    for (const circum_node_mark& m : nodes)
        if (m.node == n)
            return &m;
    return nullptr;
}

bool on_rung(const std::vector<circum_node_mark>& nodes, orbital_node n)
{
    ImVec2 p{};
    return circum_node_endpoint(nodes, n, {0.0f, 0.0f}, &p);
}

} // namespace

const char* space_hull_label(int hull)
{
    if (hull >= 0 && static_cast<std::size_t>(hull) < space_hull_count)
        return space_hull_table()[static_cast<std::size_t>(hull)].name;
    return "?";
}

float space_unit_transit_share(const world& w, const space_unit& u)
{
    if (u.state != space_unit_state::in_transit)
        return 1.0f;
    const orbital_path_result p = orbital_path(w, orbital_graph_params{}, u.node, u.dest);
    const double days = p.ok && std::isfinite(p.days) ? std::max(1.0, std::ceil(p.days)) : 1.0;
    const double total = std::max(days, static_cast<double>(u.days_remaining));
    return std::clamp(static_cast<float>(1.0 - static_cast<double>(u.days_remaining) / total), 0.0f, 1.0f);
}

bool space_asset_storm_struck(const world& w, const space_asset& a)
{
    if (a.cls == space_asset_class::satellite)
        return solar_storm_satellite_dark(w, a, w.current_econ_tick);
    if (a.cls == space_asset_class::station_core)
        return a.state != space_asset_state::in_transit && a.state != space_asset_state::lost
            && solar_storm_strikes(w, a.node, w.current_econ_tick);
    return false;
}

std::vector<circum_fleet_mark> layout_circum_fleets(const world& w, const std::vector<circum_node_mark>& nodes,
                                                    float model_r)
{
    std::vector<circum_fleet_mark> out;
    if (w.space_units.empty() || nodes.empty())
        return out;

    // At a node: one mark per (node, owner), lead = the lowest id (std::map: ascending).
    std::map<std::pair<orbital_node, entity_id>, circum_fleet_mark> at;
    // In transit: one mark per (owner, origin, destination, days remaining).
    std::map<std::tuple<entity_id, orbital_node, orbital_node, int32_t>, circum_fleet_mark> moving;
    for (const auto& [uid, u] : w.space_units)
    {
        if (u.state == space_unit_state::in_transit)
        {
            auto key = std::make_tuple(u.owner, u.node, u.dest, u.days_remaining);
            auto [it, fresh] = moving.try_emplace(key);
            circum_fleet_mark& m = it->second;
            if (fresh)
            {
                m.lead = uid;
                m.owner = u.owner;
                m.hull = static_cast<int>(u.hull);
                m.in_transit = true;
                m.share = space_unit_transit_share(w, u);
                m.node = orbital_node_display_name(w, u.dest);
            }
            ++m.count;
            continue;
        }
        auto [it, fresh] = at.try_emplace(std::make_pair(u.node, u.owner));
        circum_fleet_mark& m = it->second;
        if (fresh)
        {
            m.lead = uid;
            m.owner = u.owner;
            m.hull = static_cast<int>(u.hull);
            m.landed = u.state == space_unit_state::landed;
            m.node = orbital_node_display_name(w, u.node);
        }
        ++m.count;
    }

    // Place the node fleets, walking each node's row.
    std::map<orbital_node, float> walked;
    for (auto& [key, m] : at)
    {
        const orbital_node n = key.first;
        m.r = k_circum_fleet_r;
        set_model(w, m, model_r);
        ImVec2 p{};
        if (n.kind == orbital_node_kind::surface)
        {
            if (!circum_node_endpoint(nodes, n, {0.0f, 0.0f}, &p))
                continue;
            float& arc = walked[n];
            m.pos = { p.x - 7.5f - m.r - arc, p.y - 10.0f };
            arc += 2.0f * m.r + k_gap;
        }
        else
        {
            const circum_node_mark* nm = mark_of(nodes, n);
            if (nm == nullptr)
                continue;
            float& arc = walked[n];
            m.pos = orbit_fleet_point(*nm, arc);
            arc += 2.0f * m.r + k_gap;
        }
        out.push_back(m);
    }
    // Place the travelling groups on their segments.
    for (auto& [key, m] : moving)
    {
        const orbital_node from = std::get<1>(key), to = std::get<2>(key);
        if (!on_rung(nodes, from) || !on_rung(nodes, to))
            continue;
        ImVec2 a{}, b{}, mid{};
        // Aim each end at the other's centre, then re-aim once at the found ends.
        (void)circum_node_endpoint(nodes, to, {0.0f, 0.0f}, &mid);
        (void)circum_node_endpoint(nodes, from, mid, &a);
        (void)circum_node_endpoint(nodes, to, a, &b);
        m.from = a;
        m.to   = b;
        m.r    = k_circum_fleet_r;
        set_model(w, m, model_r);
        m.pos  = { a.x + (b.x - a.x) * m.share, a.y + (b.y - a.y) * m.share };
        out.push_back(m);
    }
    return out;
}

std::vector<circum_fleet_mark> layout_solar_fleets(const world& w,
                                                   const std::map<entity_id, std::pair<ImVec2, float>>& bodies,
                                                   float model_r)
{
    std::vector<circum_fleet_mark> out;
    if (w.space_units.empty())
        return out;
    std::map<std::pair<entity_id, entity_id>, circum_fleet_mark> at; // (body, owner)
    std::map<std::tuple<entity_id, entity_id, entity_id, int32_t>, circum_fleet_mark> moving;
    for (const auto& [uid, u] : w.space_units)
    {
        const bool between = u.state == space_unit_state::in_transit && u.node.body != u.dest.body;
        circum_fleet_mark* m = nullptr;
        bool fresh = false;
        if (between)
        {
            auto r = moving.try_emplace(std::make_tuple(u.owner, u.node.body, u.dest.body, u.days_remaining));
            m = &r.first->second;
            fresh = r.second;
        }
        else
        {
            // At a body (a move within one body's nodes reads as the body here).
            const entity_id b = u.state == space_unit_state::in_transit ? u.dest.body : u.node.body;
            auto r = at.try_emplace(std::make_pair(b, u.owner));
            m = &r.first->second;
            fresh = r.second;
        }
        if (fresh)
        {
            m->lead = uid;
            m->owner = u.owner;
            m->hull = static_cast<int>(u.hull);
            m->in_transit = between;
            m->share = between ? space_unit_transit_share(w, u) : 1.0f;
            m->node = between ? orbital_node_display_name(w, u.dest) : orbital_node_display_name(w, u.node);
        }
        ++m->count;
    }
    std::map<entity_id, float> walked;
    for (auto& [key, m] : at)
    {
        const auto it = bodies.find(key.first);
        if (it == bodies.end())
            continue;
        const ImVec2 c = it->second.first;
        const float  r = it->second.second;
        float& arc = walked[key.first];
        m.r   = k_fleet_r;
        set_model(w, m, model_r);
        m.pos = { c.x - r - 4.0f - m.r - arc, c.y - r - 4.0f - m.r };
        arc += 2.0f * m.r + k_gap;
        out.push_back(m);
    }
    for (auto& [key, m] : moving)
    {
        const auto a = bodies.find(std::get<1>(key));
        const auto b = bodies.find(std::get<2>(key));
        if (a == bodies.end() || b == bodies.end())
            continue;
        m.from = a->second.first;
        m.to   = b->second.first;
        m.r    = k_fleet_r;
        set_model(w, m, model_r);
        m.pos  = { m.from.x + (m.to.x - m.from.x) * m.share, m.from.y + (m.to.y - m.from.y) * m.share };
        out.push_back(m);
    }
    return out;
}

std::vector<circum_debris_mark> layout_circum_debris(const world& w, const std::vector<circum_node_mark>& nodes)
{
    std::vector<circum_debris_mark> out;
    if (w.space_debris.empty())
        return out;
    for (const circum_node_mark& nm : nodes)
    {
        const auto it = w.space_debris.find(nm.node);
        if (it == w.space_debris.end() || !(it->second > k_space_debris_floor))
            continue;
        circum_debris_mark d;
        d.node  = nm.node;
        d.level = it->second;
        d.r     = std::clamp(4.0f + 1.5f * std::log10(1.0f + it->second), 4.0f, 9.0f);
        if (nm.ring_r > 0.0f)
        {
            // The ring's foot, a little off its lowest point, clear of the pips (top),
            // the assets (the equator's sides) and the fleets (the upper side).
            const float th = nm.node.kind == orbital_node_kind::low_orbit ? 1.9f : 1.25f;
            d.pos = { nm.pos.x + std::cos(th) * nm.ring_r, nm.pos.y + std::sin(th) * nm.ring_r };
        }
        else
        {
            d.pos = { nm.pos.x + 5.0f + 3.0f + d.r, nm.pos.y };
        }
        out.push_back(d);
    }
    return out;
}

void draw_circum_debris(ImDrawList* dl, const std::vector<circum_debris_mark>& marks)
{
    for (const circum_debris_mark& d : marks)
        icons::debris(dl, d.pos, d.r, palette::space_debris);
}

void draw_circum_fleets(ImDrawList* dl, const std::vector<circum_fleet_mark>& marks, entity_id hovered,
                        entity_id selected, float elevation_rad)
{
    for (const circum_fleet_mark& m : marks)
        if (m.in_transit)
            draw_space_transit(dl, m.from, m.to, m.share, palette::nation_colour(m.owner));
    for (const circum_fleet_mark& m : marks)
    {
        if (m.model)
        {
            // BL-1825 (ship 3D models): close in, the mark is its ships. Travelling, they
            // head along the run; at a node, along a fixed three-quarter heading.
            const float turn = m.in_transit ? ship_heading_for(m.to.x - m.from.x, m.to.y - m.from.y, elevation_rad)
                                            : -0.6f;
            draw_ship_formation(dl, m.hulls, m.hull_n, m.pos, m.r, turn, elevation_rad,
                                palette::nation_colour(m.owner));
            if (m.count > 1)
            {
                char buf[8];
                std::snprintf(buf, sizeof buf, "%d", std::min(m.count, 99));
                const ImVec2 ts = ImGui::CalcTextSize(buf);
                const ImVec2 p{ m.pos.x + m.r * 0.62f, m.pos.y + m.r * 0.45f };
                dl->AddRectFilled({ p.x - 1.0f, p.y - 1.0f }, { p.x + ts.x + 1.0f, p.y + ts.y }, IM_COL32(18, 20, 26, 230), 2.0f);
                dl->AddText(p, IM_COL32(235, 235, 235, 255), buf); // fit-exempt: mark badge sized from its own text
            }
            draw_body_highlight(dl, m.pos, m.r + 1.5f, resolve_highlight(m.lead == selected, m.lead == hovered, false));
            continue;
        }
        icons::space_fleet_marker(dl, m.pos, m.r, m.hull, palette::nation_colour(m.owner), m.count, m.in_transit);
        draw_body_highlight(dl, m.pos, m.r + 1.5f, resolve_highlight(m.lead == selected, m.lead == hovered, false));
    }
}

int hit_circum_fleet(const std::vector<circum_fleet_mark>& marks, ImVec2 mouse)
{
    int   best   = -1;
    float best_d = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < marks.size(); ++i)
    {
        const float dx = mouse.x - marks[i].pos.x, dy = mouse.y - marks[i].pos.y;
        const float d  = std::sqrt(dx * dx + dy * dy);
        if (d <= marks[i].r + k_hit_pad && d < best_d)
        {
            best   = static_cast<int>(i);
            best_d = d;
        }
    }
    return best;
}

void draw_space_unit_summary(const world& w, entity_id id)
{
    const space_unit* u = find_unit(w, id);
    if (u == nullptr)
        return;
    const space_design_stats st = evaluate_space_design(u->hull, u->design);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", space_hull_label(static_cast<int>(u->hull)));
    const auto nit = w.nations.find(u->owner);
    ImGui::TextUnformatted("Owner:");
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::nation_colour(u->owner)), "%s",
                       nit != w.nations.end() ? nit->second.name.c_str() : "?");
    if (u->state == space_unit_state::in_transit)
    {
        ImGui::Text("Left from: %s", orbital_node_display_name(w, u->node).c_str());
        ImGui::Text("Bound for: %s, %d day%s", orbital_node_display_name(w, u->dest).c_str(), u->days_remaining,
                    u->days_remaining == 1 ? "" : "s");
    }
    else
    {
        ImGui::Text("Node: %s", orbital_node_display_name(w, u->node).c_str());
        if (u->state == space_unit_state::docked)
            ImGui::Text("State: docked at %s", w.stations.count(u->station) ? "its station" : "a station");
        else
            ImGui::Text("State: %s", state_label(u->state));
    }
    ImGui::Text(IO_DV " budget: %.1f of %.1f", static_cast<double>(space_unit_dv_remaining(*u)),
                static_cast<double>(st.dv_capacity));
    ImGui::Text("Propellant: %.0f of %.0f", static_cast<double>(u->propellant), static_cast<double>(st.tank));
    ImGui::Text("Hull: %.0f of %.0f", static_cast<double>(u->hull_points),
                static_cast<double>(space_unit_max_hull_points(*u)));
    if (st.cargo > 0.0f)
        ImGui::Text("Cargo: %.0f of %.0f", static_cast<double>(u->cargo), static_cast<double>(st.cargo));
    if (st.passengers > 0) // BL-1610: a passenger bay's colonists, in thousands
        ImGui::Text("Colonists: %d thousand of %d berths", static_cast<int>(space_unit_colonists(w, id)),
                    static_cast<int>(st.passengers));
    if (st.firepower > 0.0f)
        ImGui::Text("Firepower %.0f, armour %.0f", static_cast<double>(st.firepower), static_cast<double>(st.armour));
    const auto bo = w.space_bombard_orders.find(id);
    if (bo != w.space_bombard_orders.end())
        ImGui::TextUnformatted("Bombarding: a standing order");
}

void draw_circum_fleet_card(const world& w, entity_id unit, ImVec2 mouse)
{
    draw_hover_card(mouse, [&]() { draw_space_unit_summary(w, unit); });
}

namespace {

/// The fleet @p u belongs to, ascending (its lowest id leads): idle, docked or landed,
/// its owner's units at its node not in transit - the set `order_space_fleet` moves;
/// in transit, the group travelling with it, as the rung draws one mark.
std::vector<entity_id> fleet_of(const world& w, entity_id id, const space_unit& u)
{
    std::vector<entity_id> out;
    const bool moving = u.state == space_unit_state::in_transit;
    for (const auto& [oid, o] : w.space_units) // std::map: ascending
    {
        if (o.owner != u.owner)
            continue;
        const bool o_moving = o.state == space_unit_state::in_transit;
        if (moving ? (o_moving && o.node == u.node && o.dest == u.dest && o.days_remaining == u.days_remaining)
                   : (!o_moving && o.node == u.node))
            out.push_back(oid);
    }
    if (out.empty())
        out.push_back(id);
    return out;
}

const char* nation_name_of(const world& w, entity_id owner)
{
    const auto nit = w.nations.find(owner);
    return nit != w.nations.end() ? nit->second.name.c_str() : "?";
}

/// The centre of the last item drawn.
void last_centre(float& x, float& y)
{
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    x = (a.x + b.x) * 0.5f;
    y = (a.y + b.y) * 0.5f;
}

/// Publish the last item as a press of the card (`verify.fleet_card().presses`).
void publish_press(space_fleet_ui_state& f, const char* name, bool enabled, const char* reason)
{
    space_fleet_ui_state::press p;
    p.name    = name;
    last_centre(p.x, p.y);
    p.enabled = enabled;
    p.reason  = reason != nullptr ? reason : "";
    f.presses.push_back(p);
}

/// A ship row's Δv cell: a bar against a full tank with the budget printed over it.
void dv_cell_bar(float left, float capacity)
{
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const float  wd = std::max(ui::px(24.0f), ImGui::GetContentRegionAvail().x);
    const float  lh = ImGui::GetTextLineHeight();
    dl->AddRectFilled({p.x, p.y + 1.0f}, {p.x + wd, p.y + lh - 1.0f}, IM_COL32(60, 64, 74, 255), 2.0f);
    const float s = capacity > 0.0f ? std::clamp(left / capacity, 0.0f, 1.0f) : 0.0f;
    if (s > 0.0f)
        dl->AddRectFilled({p.x, p.y + 1.0f}, {p.x + wd * s, p.y + lh - 1.0f}, palette::unit_readiness, 2.0f);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(left));
    dl->AddText({p.x + ui::px(3.0f), p.y}, IM_COL32(235, 235, 240, 255), buf);
    ImGui::Dummy({wd, lh});
}

/// The orders column (SELECTION.md § The space-unit element, item 4): Move, Dock or
/// Undock, Refuel, Bombard, and on a Lander Embark colonists and Found base, each
/// applied to @p subjects - the ticked ships, the whole fleet, or a ship's own card's
/// ship. @p whole_fleet: @p subjects is the whole of a fleet of more than one, so a
/// move goes as one fleet move held to the weakest budget. @p card is the selected unit.
void draw_space_orders(const world& w, ui_state& ui, entity_id card, const std::vector<entity_id>& subjects,
                       bool whole_fleet)
{
    space_fleet_ui_state& f = ui.fleet;
    const space_unit& u = w.space_units.at(card);
    const entity_id me = viewing_nation(w);
    f.subjects = static_cast<int>(subjects.size());

    // The room an armed list may take: what the column has left under it, less a
    // preview line and its press.
    const auto list_height = [](int reserve_rows) {
        const float room = ImGui::GetContentRegionAvail().y
                         - static_cast<float>(reserve_rows) * ImGui::GetFrameHeightWithSpacing();
        return std::max(3.0f * ImGui::GetTextLineHeightWithSpacing(), room);
    };
    const auto list_width = []() { return std::max(120.0f, ImGui::GetContentRegionAvail().x); };
    const auto publish = [&](const char* name, bool enabled, const char* reason) {
        publish_press(f, name, enabled, reason);
    };
    const auto queue = [&](entity_id subject, space_verb v, auto&& fill) {
        space_command c;
        c.nation  = me;
        c.verb    = static_cast<uint8_t>(v);
        c.subject = subject;
        fill(c);
        ui.space.pending.push_back(c);
    };
    if (u.state == space_unit_state::in_transit)
    {
        ImGui::TextDisabled("In transit: it cannot be ordered until it arrives.");
        return;
    }
    if (subjects.size() > 1)
        ImGui::TextDisabled(whole_fleet ? "Orders: the whole fleet, %d ships" : "Orders: %d ticked ships",
                            static_cast<int>(subjects.size()));

    // ── Move: a toggle that arms the destination list. ──
    {
        const bool lit = f.move_armed;
        if (lit) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button("Move"))
        {
            f.move_armed = !f.move_armed;
            f.dest_set   = false;
            f.bombard_armed = false;
            f.embark_armed = f.found_armed = false; // BL-1610: one armed list at a time
        }
        if (lit) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Choose a destination.\nIts " IO_DV " cost shows before you confirm.\n"
                              "Or right-click a node on the canvas to send them there.");
        publish("move", true, nullptr);
    }

    // ── Dock / Undock: a station of its own at this node with a Dock. Undock when
    // every subject is docked; else Dock berths those that are not. ──
    bool all_docked = true;
    for (const entity_id s : subjects)
        all_docked = all_docked && w.space_units.at(s).state == space_unit_state::docked;
    if (all_docked)
    {
        ImGui::SameLine();
        if (ImGui::Button("Undock"))
            for (const entity_id s : subjects)
                queue(s, space_verb::undock_unit, [](space_command&) {});
        publish("undock", true, nullptr);
    }
    else
    {
        entity_id dock_at = null_entity;
        for (const auto& [sid, s] : w.stations)
            if (s.owner == me && s.node == u.node)
            {
                dock_at = sid;
                break;
            }
        ImGui::SameLine();
        ImGui::BeginDisabled(dock_at == null_entity);
        if (ImGui::Button("Dock"))
            for (const entity_id s : subjects)
                if (w.space_units.at(s).state != space_unit_state::docked)
                    queue(s, space_verb::dock_unit, [&](space_command& c) { c.target = dock_at; });
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip(dock_at == null_entity ? "No station of yours at this node."
                                                     : "Berth at your station here.\nNeeds: a working Dock, a free berth.");
        publish("dock", dock_at != null_entity, dock_at == null_entity ? "no station of yours here" : nullptr);
    }

    // ── Refuel ──
    {
        ImGui::SameLine();
        if (ImGui::Button("Refuel"))
        {
            // BL-1812: a ship already at a full tank is skipped, and counted, so the
            // press answers with one line for the fleet (app writes it).
            for (const entity_id s : subjects)
            {
                const space_unit& o = w.space_units.at(s);
                if (!(evaluate_space_design(o.hull, o.design).tank - o.propellant > 0.0f))
                    ++ui.space.refuel_full;
                else
                    queue(s, space_verb::refuel_unit, [](space_command&) {});
            }
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Fill the tanks.\nNeeds: a Fuel depot, or your Launchpad below.");
        publish("refuel", true, nullptr);
    }

    // ── Bombard: a toggle that arms the target list (an orbital-missile armament, low
    // orbit). Every subject so armed takes the order; a standing order on any lights it,
    // and the press lifts them. ──
    std::vector<entity_id> bombarders, standing;
    for (const entity_id s : subjects)
    {
        if (space_unit_can_bombard(w.space_units.at(s)))
            bombarders.push_back(s);
        if (w.space_bombard_orders.count(s) != 0)
            standing.push_back(s);
    }
    const bool can_bombard = !bombarders.empty() && u.node.kind == orbital_node_kind::low_orbit;
    const bool has_order   = !standing.empty();
    {
        ImGui::SameLine();
        const bool lit = f.bombard_armed || has_order;
        ImGui::BeginDisabled(!can_bombard && !has_order);
        if (lit) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button("Bombard"))
        {
            if (has_order)
                for (const entity_id s : standing) // the toggle: lifts the order
                    queue(s, space_verb::bombard, [](space_command& c) { c.clear = true; });
            else
                f.bombard_armed = !f.bombard_armed;
            f.move_armed = false;
            f.embark_armed = f.found_armed = false; // BL-1610: one armed list at a time
        }
        if (lit) ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip(has_order ? "Bombarding: press to stop."
                              : can_bombard ? "Choose ground below to strike once a day."
                                            : "Needs: orbital missiles, in low orbit.");
        publish("bombard", can_bombard || has_order,
                can_bombard || has_order ? nullptr : "no orbital-missile armament in low orbit");
    }

    // ── BL-1610 (NATIONS.md § Off-world bases; SELECTION.md § The space-unit element):
    // a Lander's base orders, each a toggle that arms its own list, over the Landers
    // among the subjects. EMBARK COLONISTS boards people from the nation's home centres
    // into passenger berths, a thousand to a berth, at its home body (idle in the low
    // orbit, or landed). FOUND BASE, landed on another body's surface, lists the ground
    // a founding could take there - a Lander lands at the body's surface node, not on a
    // tile, so the player picks the site - and confirms it through the seam, refused
    // with its reason.
    std::vector<entity_id> landers;
    for (const entity_id s : subjects)
        if (w.space_units.at(s).hull == space_hull::lander)
            landers.push_back(s);
    if (!landers.empty())
    {
        const space_unit&  L  = w.space_units.at(landers.front());
        const offworld_base_params bp{};
        int berths = 0, aboard = 0, free = 0;
        std::vector<std::pair<entity_id, int>> free_of; // each Lander's free berths
        for (const entity_id l : landers)
        {
            const space_unit& o = w.space_units.at(l);
            const int b = evaluate_space_design(o.hull, o.design).passengers;
            const int a = static_cast<int>(space_unit_colonists(w, l));
            berths += b;
            aboard += a;
            free   += std::max(0, b - a);
            free_of.emplace_back(l, std::max(0, b - a));
        }
        const entity_id home   = space_home_body_of(w, me);
        const entity_id body   = L.node.body;
        const bool      landed = L.state == space_unit_state::landed && L.node.kind == orbital_node_kind::surface;

        if (berths > 0)
        {
            f.colonists_aboard = aboard;
            f.free_berths      = free;
            const bool at_home = home != null_entity && body == home
                && ((L.state == space_unit_state::idle && L.node.kind == orbital_node_kind::low_orbit) || landed);
            const bool pad = at_home && space_staffed_pad_on(w, me, home) != null_entity;
            const char* why = !at_home  ? "board at your home body: idle in its low orbit, or landed"
                            : !pad      ? "no staffed Launchpad of yours on your home body"
                            : free == 0 ? "every berth is taken"
                                        : nullptr;
            if (why != nullptr)
                f.embark_armed = false; // nothing to confirm: the list cannot stay lit
            const bool lit = f.embark_armed;
            ImGui::BeginDisabled(why != nullptr);
            if (lit) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button("Embark colonists"))
            {
                f.embark_armed = !f.embark_armed;
                f.embark_count = std::max(1, free); // every free berth, the most a founding can use
                f.found_armed = f.move_armed = f.bombard_armed = false;
            }
            if (lit) ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                glyph_tooltip("%s", why != nullptr ? why
                                    : "Board colonists from your largest home centre.\n{lab} 1,000 a berth.");
            publish("embark", why == nullptr, why);
            if (f.embark_armed)
            {
                f.embark_count = std::clamp(f.embark_count, 1, std::max(1, free));
                ImGui::SetNextItemWidth(std::min(160.0f, list_width()));
                ImGui::SliderInt("thousand##embark_n", &f.embark_count, 1, std::max(1, free));
                f.embark_count = std::clamp(f.embark_count, 1, std::max(1, free));
                char lbl[64];
                std::snprintf(lbl, sizeof lbl, "Confirm embark %d thousand", f.embark_count);
                if (ImGui::Button(lbl))
                {
                    // Fill the Landers in ascending id, each to its free berths.
                    int left = f.embark_count;
                    for (const auto& [l, room] : free_of)
                    {
                        const int take = std::min(left, room);
                        if (take <= 0)
                            continue;
                        queue(l, space_verb::embark_colonists, [&](space_command& c) { c.slot = take; });
                        left -= take;
                    }
                    f.embark_armed = false;
                }
                publish("confirm_embark", true, nullptr);
            }
        }

        if (landed && body != home && body != w.home_body)
        {
            // What the nation's Landers landed here carry, as the founding counts it
            // (offworld_base.cpp): every colonist aboard, and the kit good held aboard.
            int   here = 0;
            float kit  = 0.0f;
            for (const auto& [oid, o] : w.space_units)
            {
                if (o.owner != me || o.hull != space_hull::lander || o.state != space_unit_state::landed
                    || o.node.body != body || o.node.kind != orbital_node_kind::surface)
                    continue;
                here += static_cast<int>(space_unit_colonists(w, oid));
                const auto hit = w.space_hauls.find(oid);
                if (hit != w.space_hauls.end() && hit->second.phase == space_haul_phase::held
                    && hit->second.cargo_res == bp.kit_res)
                    kit += std::max(0.0f, o.cargo);
            }
            const int need = std::max<int32_t>(1, bp.min_colonists);
            f.colonists_here = here;
            f.colonists_need = need;
            f.kit_here       = kit;
            f.kit_need       = bp.kit_qty;
            const bool tech = nation_has_mechanic(w, me, space_keys::base_founding);
            // BL-1817 (BASE_LIMIT_BY_TECH): the verb's own limit, greyed with its reason.
            const int  base_count = offworld_base_count(w, me);
            const int  base_limit = offworld_base_limit(w, me, bp);
            const bool room = base_count < base_limit;
            const bool can_found = tech && room;
            if (!can_found)
                f.found_armed = false;
            const bool lit = f.found_armed;
            if (berths > 0)
                ImGui::SameLine();
            ImGui::BeginDisabled(!can_found);
            if (lit) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            if (ImGui::Button("Found base"))
            {
                f.found_armed = !f.found_armed;
                f.found_tile  = null_entity;
                f.embark_armed = f.move_armed = f.bombard_armed = false;
                // BL-1797 (moon base siting): lit, it opens the body's surface canvas,
                // where the candidate sites draw with their deposits readable. The
                // selection stays on this Lander, so the card stays up beside it.
                if (f.found_armed)
                    focus_on_surface(w, ui, body);
            }
            if (lit) ImGui::PopStyleColor();
            ImGui::EndDisabled();
            char limit_why[128];
            std::snprintf(limit_why, sizeof limit_why,
                          "base limit reached: %d of %d bases; later space technology raises it",
                          base_count, base_limit);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                if (!tech)
                    ImGui::SetTooltip("Needs: Off-World Bases researched.");
                else if (!room)
                    ImGui::SetTooltip("Your nation holds %d of %d bases.\nLater space technology raises the limit.",
                                      base_count, base_limit);
                else
                    ImGui::SetTooltip("Choose a fully prospected province for a base.\nIt claims that province.\n"
                                      "Bases held: %d of %d.", base_count, base_limit);
            }
            publish("found_base", can_found,
                    !tech ? "needs Off-World Bases researched" : !room ? limit_why : nullptr);

            if (f.found_armed)
            {
                const ImU32 ok_col  = palette::positive;
                const ImU32 bad_col = palette::negative;
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(here >= need ? ok_col : bad_col),
                                   "Colonists landed here: %d of %d thousand", here, need);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kit >= bp.kit_qty ? ok_col : bad_col),
                                   "Base kit landed here: %.0f of %.0f %s", static_cast<double>(kit),
                                   static_cast<double>(bp.kit_qty), presentation_of(bp.kit_res).name);

                // The CANDIDATES (BL-1797 (moon base siting); NATIONS.md § Off-world
                // bases: "only fully prospected provinces are candidates"): one row per
                // province this nation has fully prospected that no nation holds - the
                // founding claims the whole of it - at its most habitable free tile.
                // The same list the surface canvas draws (offworld_base_candidates).
                std::vector<offworld_base_site> sites = offworld_base_candidates(w, me, body);
                std::stable_sort(sites.begin(), sites.end(),
                                 [](const offworld_base_site& a, const offworld_base_site& b) { return a.hab > b.hab; });
                bool chosen_listed = false;
                for (const offworld_base_site& s : sites)
                    chosen_listed = chosen_listed || s.tile == f.found_tile;
                if (!chosen_listed)
                    f.found_tile = null_entity; // the ground was taken, or the list moved

                // Confirm sits ABOVE the list: a long list (a moon of 148 prospected
                // provinces) pushed it below the card's visible height.
                if (f.found_tile != null_entity)
                {
                    const char* why = here < need ? "too few colonists landed here"
                                    : !(kit >= bp.kit_qty) ? "too little base kit landed here"
                                                           : nullptr;
                    ImGui::BeginDisabled(why != nullptr);
                    bool confirmed = false;
                    if (ImGui::Button("Confirm found base"))
                    {
                        const entity_id tile = f.found_tile;
                        queue(tile, space_verb::found_base, [](space_command&) {}); // subject = the TILE
                        confirmed = true;
                    }
                    ImGui::EndDisabled();
                    if (why != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", why);
                    publish("confirm_found", why == nullptr, why);
                    if (why != nullptr)
                        ImGui::TextDisabled("Refused: %s.", why);
                    if (confirmed)
                    {
                        f.found_armed = false;
                        f.found_tile  = null_entity;
                    }
                }

                ImGui::TextDisabled("Prospected provinces to found on:");
                ImGui::BeginChild("##fleet_found", ImVec2(list_width(), list_height(f.found_tile != null_entity ? 2 : 0)),
                                  ImGuiChildFlags_Borders);
                for (const offworld_base_site& s : sites)
                {
                    // The province names the row, then the site tile and what decides
                    // the pick: its habitability and the goods the province holds (its
                    // deposits are read: it is prospected).
                    std::string goods;
                    int n_goods = 0;
                    if (const province* pr = w.provinces.find(s.province))
                        for (std::size_t r = 0; r < resource_count; ++r)
                        {
                            bool any = false;
                            for (const entity_id t : pr->tiles)
                                if (const auto tit = w.tiles.find(t);
                                    tit != w.tiles.end() && tit->second.resource_deposit[r] > 0.0f)
                                {
                                    any = true;
                                    break;
                                }
                            if (!any)
                                continue;
                            if (n_goods < 3)
                                goods += std::string(n_goods > 0 ? ", " : "") + presentation_of(static_cast<resource_type>(r)).name;
                            ++n_goods;
                        }
                    if (n_goods > 3)
                        goods += " +" + std::to_string(n_goods - 3);
                    char label[200];
                    std::snprintf(label, sizeof label, "%s (%d, %d)  habitability %.2f  %s",
                                  province_display_name(w, s.province).c_str(), s.col, s.row,
                                  static_cast<double>(s.hab), goods.empty() ? "no deposits" : goods.c_str());
                    const bool chosen = s.tile == f.found_tile;
                    ImGui::PushID(static_cast<int>(s.tile));
                    if (ImGui::Selectable(label, chosen))
                    {
                        f.found_tile = chosen ? null_entity : s.tile; // the toggle: a chosen row un-picks
                        if (!chosen)
                            focus_on_tile(w, ui, s.tile); // frame the pick on the surface canvas
                    }
                    ImGui::PopID();
                    space_fleet_ui_state::site_row r;
                    r.name = label;
                    last_centre(r.x, r.y);
                    r.col = s.col;
                    r.row = s.row;
                    r.chosen = chosen;
                    r.prospected = true; // a candidate is fully prospected (BL-1798)
                    f.site_rows.push_back(r);
                }
                if (sites.empty())
                    ImGui::TextDisabled("No fully prospected, unclaimed province here yet.");
                ImGui::EndChild();
            }
        }
    }

    if (f.move_armed)
    {
        // The subjects are held to their weakest budget.
        float budget = std::numeric_limits<float>::max();
        for (const entity_id s : subjects)
            budget = std::min(budget, space_unit_dv_remaining(w.space_units.at(s)));
        ImGui::TextDisabled("Destination (" IO_DV " cost against the budget %.1f):", static_cast<double>(budget));
        // Every node but its own (a surface is a Lander's only) that a route reaches,
        // cheapest burn first: the top of the list is what the budget reaches.
        bool all_landers = true;
        for (const entity_id s : subjects)
            all_landers = all_landers && w.space_units.at(s).hull == space_hull::lander;
        std::vector<std::pair<orbital_node, orbital_path_result>> reach;
        for (const orbital_node n : orbital_nodes(w))
        {
            if (n == u.node || (n.kind == orbital_node_kind::surface && !all_landers))
                continue;
            orbital_path_result p = orbital_path(w, orbital_graph_params{}, u.node, n);
            if (p.ok)
                reach.emplace_back(n, std::move(p));
        }
        std::stable_sort(reach.begin(), reach.end(),
                         [](const auto& a, const auto& b) { return a.second.dv < b.second.dv; });
        ImGui::BeginChild("##fleet_dest", ImVec2(list_width(), list_height(f.dest_set ? 3 : 1)), ImGuiChildFlags_Borders);
        for (const auto& [n, p] : reach)
        {
            bool afford = true;
            for (const entity_id s : subjects)
            {
                const space_unit& o = w.space_units.at(s);
                const float burn = space_unit_burn_for(o, static_cast<float>(p.dv));
                afford = afford && std::isfinite(burn) && burn <= o.propellant;
            }
            const bool chosen = f.dest_set && f.dest_body == n.body && f.dest_kind == static_cast<int>(n.kind);
            char label[160];
            std::snprintf(label, sizeof label, "%s   " IO_DV " %.1f%s   %.0f d", orbital_node_display_name(w, n).c_str(),
                          p.dv, afford ? "" : " (over budget)", std::ceil(p.days));
            ImGui::PushID(static_cast<int>(n.body) * 8 + static_cast<int>(n.kind));
            if (!afford) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if (ImGui::Selectable(label, chosen))
            {
                if (chosen)
                    f.dest_set = false; // the toggle: a chosen row un-picks
                else
                {
                    f.dest_set  = true;
                    f.dest_body = n.body;
                    f.dest_kind = static_cast<int>(n.kind);
                }
            }
            if (!afford) ImGui::PopStyleColor();
            ImGui::PopID();
            space_fleet_ui_state::dest_row r;
            r.node = orbital_node_display_name(w, n);
            last_centre(r.x, r.y);
            r.dv = static_cast<float>(p.dv);
            r.budget = budget;
            r.affordable = afford;
            r.chosen = chosen;
            f.dest_rows.push_back(r);
            if (chosen)
            {
                f.preview_dv = r.dv;
                f.preview_budget = budget;
                f.preview_ok = afford;
            }
        }
        ImGui::EndChild();
        if (f.dest_set && f.preview_dv >= 0.0f)
        {
            ImGui::Text("Move costs " IO_DV " %.1f of %.1f.", static_cast<double>(f.preview_dv),
                        static_cast<double>(f.preview_budget));
            ImGui::BeginDisabled(!f.preview_ok);
            if (ImGui::Button("Confirm move"))
            {
                const orbital_node to{f.dest_body, static_cast<orbital_node_kind>(f.dest_kind)};
                const auto aim = [&](space_command& c) {
                    c.node_body = to.body;
                    c.node_kind = static_cast<uint8_t>(to.kind);
                };
                if (whole_fleet)
                    queue(card, space_verb::move_fleet, aim); // one fleet move: every unit at the node
                else
                    for (const entity_id s : subjects)
                        queue(s, space_verb::move_unit, aim);
                f.move_armed = false;
                f.dest_set   = false;
            }
            ImGui::EndDisabled();
            publish("confirm_move", f.preview_ok, f.preview_ok ? nullptr : "the budget cannot pay this move");
        }
    }

    if (f.bombard_armed && can_bombard)
    {
        ImGui::TextDisabled("Ground below to strike:");
        ImGui::BeginChild("##fleet_bombard", ImVec2(list_width(), list_height(1)), ImGuiChildFlags_Borders);
        int shown = 0;
        for (const province& pr : w.provinces.provinces)
        {
            if (pr.body != u.node.body)
                continue;
            const space_bombard_order o{space_bombard_target::province, pr.id};
            const entity_id hit = space_bombard_pick(w, me, o);
            if (hit == null_entity)
                continue;
            const entity_id holder = province_holder_for(w, pr.id);
            const auto hn = w.nations.find(holder);
            const auto bit = w.buildings.find(hit);
            char label[160];
            std::snprintf(label, sizeof label, "%s ground: %s", hn != w.nations.end() ? hn->second.name.c_str() : "Hostile",
                          bit != w.buildings.end() ? building_type_name(bit->second.type) : "a building");
            ImGui::PushID(static_cast<int>(pr.id));
            if (ImGui::Selectable(label, false))
            {
                for (const entity_id s : bombarders)
                    queue(s, space_verb::bombard, [&](space_command& c) {
                        c.target_kind = static_cast<uint8_t>(space_bombard_target::province);
                        c.target      = pr.id;
                    });
                f.bombard_armed = false;
            }
            ImGui::PopID();
            space_fleet_ui_state::press p;
            p.name = label;
            last_centre(p.x, p.y);
            p.enabled = true;
            f.target_rows.push_back(p);
            if (++shown >= 12)
                break;
        }
        if (shown == 0)
            ImGui::TextDisabled("Nothing hostile below to strike.");
        ImGui::EndChild();
    }
    if (!ui.space.message.empty())
        ImGui::TextWrapped("%s", ui.space.message.c_str()); // wraps at the orders column
}

/// A ship's own card (BL-1811, BL-1818): the modules it is fitted with, one line a
/// slot, each with the kit a raise buys for it - so an armament names its ordnance -
/// and a standing bombard order.
void draw_space_unit_fit(const world& w, entity_id id)
{
    static const char* const k_slot[space_unit_slot_count] = {"Drive", "Tanks", "Armament", "Armour", "Bay",
                                                               "Debris arm"};
    const space_unit& u = w.space_units.at(id);
    const auto& cat = space_item_catalogue();
    ImGui::TextDisabled("Fitted (the kit each is raised from):");
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
    {
        if (u.design[s] == k_no_space_item || u.design[s] >= cat.size())
            continue;
        const space_item& it = cat[u.design[s]];
        std::string kit;
        char buf[96];
        for (const space_good& gd : it.goods)
            if (gd.qty > 0.0f)
            {
                std::snprintf(buf, sizeof buf, "%s%.0f %s", kit.empty() ? "" : ", ", static_cast<double>(gd.qty),
                              resource_name(gd.res));
                kit += buf;
            }
        ImGui::TextWrapped("%s: %s (%s)", k_slot[s], it.name, kit.empty() ? "no kit" : kit.c_str());
    }
    if (w.space_bombard_orders.count(id) != 0)
        ImGui::TextUnformatted("Bombarding: a standing order");
}

} // namespace

/// Which ships the card's orders take for selected unit @p id (BL-1794, BL-1813):
/// a ship's own card (or a fleet of one) its one ship; the fleet card the ticked
/// ships, else the whole fleet. `whole`: every ship of a fleet of more than one, so
/// a move goes as one fleet move.
space_order_subjects space_order_subjects_of(const world& w, const ui_state& ui, entity_id id)
{
    space_order_subjects out;
    const space_unit* u = find_unit(w, id);
    if (u == nullptr)
        return out;
    const std::vector<entity_id> fleet = fleet_of(w, id, *u);
    const space_fleet_ui_state& f = ui.fleet;
    if (fleet.size() <= 1 || f.ship_card == id)
    {
        out.subjects = {id};
        return out;
    }
    if (f.unit == id && f.fleet_lead == fleet.front()) // the ticks are this fleet's
        for (const entity_id s : fleet) // ascending, whatever the press order
            if (std::find(f.ticks.begin(), f.ticks.end(), s) != f.ticks.end())
                out.subjects.push_back(s);
    out.whole = out.subjects.empty() || out.subjects.size() == fleet.size();
    if (out.subjects.empty())
        out.subjects = fleet;
    return out;
}

bool space_right_click_move(const world& w, ui_state& ui, orbital_node target, ImVec2 mouse)
{
    const entity_id id = ui.selected_entity;
    const space_unit* u = find_unit(w, id);
    const entity_id me = viewing_nation(w);
    if (u == nullptr || me == null_entity || u->owner != me || ui.spectating)
        return false; // no own ship selected: a right-click is no order
    space_fleet_ui_state& f = ui.fleet;
    f.rc_refusal.clear();
    f.rc_x = mouse.x;
    f.rc_y = mouse.y;
    const auto refuse = [&](const char* why) {
        f.rc_refusal = why;
        return true;
    };
    if (u->state == space_unit_state::in_transit)
        return refuse("In transit: it cannot be ordered until it arrives.");
    const space_order_subjects os = space_order_subjects_of(w, ui, id);
    if (target == u->node)
        return refuse("Already there.");
    bool all_landers = true;
    for (const entity_id s : os.subjects)
        all_landers = all_landers && w.space_units.at(s).hull == space_hull::lander;
    if (target.kind == orbital_node_kind::surface && !all_landers)
        return refuse("Only a Lander goes to a surface.");
    const orbital_path_result p = orbital_path(w, orbital_graph_params{}, u->node, target);
    if (!p.ok)
        return refuse("No route there.");
    // The destination list's test: every ship can pay the burn, held to the weakest budget.
    bool  afford = true;
    float budget = std::numeric_limits<float>::max();
    for (const entity_id s : os.subjects)
    {
        const space_unit& o = w.space_units.at(s);
        const float burn = space_unit_burn_for(o, static_cast<float>(p.dv));
        afford = afford && std::isfinite(burn) && burn <= o.propellant;
        budget = std::min(budget, space_unit_dv_remaining(o));
    }
    if (!afford)
    {
        char why[160];
        std::snprintf(why, sizeof why, "Over budget: the move costs " IO_DV " %.1f of %.1f.", p.dv,
                      static_cast<double>(budget));
        f.rc_refusal = why;
        return true;
    }
    const auto queue = [&](entity_id subject, space_verb v) {
        space_command c;
        c.nation    = me;
        c.verb      = static_cast<uint8_t>(v);
        c.subject   = subject;
        c.node_body = target.body;
        c.node_kind = static_cast<uint8_t>(target.kind);
        ui.space.pending.push_back(c);
    };
    if (os.whole && os.subjects.size() > 1)
        queue(id, space_verb::move_fleet); // one fleet move: every unit at the node
    else
        for (const entity_id s : os.subjects)
            queue(s, space_verb::move_unit);
    f.move_armed = false; // the card's armed list has been answered
    f.dest_set   = false;
    ++f.rc_moves;
    return true;
}

orbital_node space_right_click_body_node(const world& w, const ui_state& ui, entity_id body)
{
    bool all_landers = false;
    if (find_unit(w, ui.selected_entity) != nullptr)
    {
        all_landers = true;
        for (const entity_id s : space_order_subjects_of(w, ui, ui.selected_entity).subjects)
            all_landers = all_landers && w.space_units.at(s).hull == space_hull::lander;
    }
    return {body, all_landers ? orbital_node_kind::surface : orbital_node_kind::low_orbit};
}

void draw_space_right_click_refusal(ui_state& ui, ImVec2 mouse)
{
    space_fleet_ui_state& f = ui.fleet;
    if (f.rc_refusal.empty())
        return;
    const float dx = mouse.x - f.rc_x, dy = mouse.y - f.rc_y;
    if (dx * dx + dy * dy > ui::px(24.0f) * ui::px(24.0f))
    {
        f.rc_refusal.clear(); // the pointer moved on: the answer has been read
        return;
    }
    ImGui::SetTooltip("Move refused: %s", f.rc_refusal.c_str());
}

bool draw_space_unit_selection(const world& w, ui_state& ui)
{
    const entity_id id = ui.selected_entity;
    const space_unit* u = find_unit(w, id);
    if (u == nullptr)
        return false;
    const std::vector<entity_id> fleet = fleet_of(w, id, *u);
    const entity_id lead = fleet.front();
    space_fleet_ui_state& f = ui.fleet;
    if (f.unit != id)
    {
        // A new selection drops what was armed for the last one. A ship's own card
        // opened from its fleet row stays one, and the fleet's ticks survive a visit
        // to one of its ships and back.
        const entity_id keep_card = f.ship_card == id ? id : null_entity;
        std::vector<entity_id> keep_ticks;
        if (f.fleet_lead == lead)
            keep_ticks = std::move(f.ticks);
        f = space_fleet_ui_state{};
        f.unit      = id;
        f.ship_card = keep_card;
        f.ticks     = std::move(keep_ticks);
    }
    if (f.fleet_lead != lead)
    {
        f.fleet_lead = lead;
        f.ticks.clear();
    }
    // A ship that left the fleet leaves the ticks.
    f.ticks.erase(std::remove_if(f.ticks.begin(), f.ticks.end(),
                                 [&](entity_id t) { return std::find(fleet.begin(), fleet.end(), t) == fleet.end(); }),
                  f.ticks.end());
    f.presses.clear();
    f.dest_rows.clear();
    f.target_rows.clear();
    f.site_rows.clear();
    f.ship_rows.clear();
    f.subjects = 0;
    f.preview_dv = f.preview_budget = -1.0f;
    f.colonists_aboard = f.free_berths = f.colonists_here = f.colonists_need = -1;
    f.kit_here = f.kit_need = -1.0f;

    const entity_id me      = viewing_nation(w);
    const bool      orders  = me != null_entity && u->owner == me && !ui.spectating;
    const bool      moving  = u->state == space_unit_state::in_transit;
    const bool      fleet_v = fleet.size() > 1 && f.ship_card != id;
    f.fleet_view = fleet_v;
    const float bar_w   = ImGui::GetContentRegionAvail().x;
    const float frame_h = ImGui::GetFrameHeight();
    const float gap     = ImGui::GetStyle().ItemSpacing.x;
    const float pad     = ImGui::GetStyle().FramePadding.x * 2.0f;

    // ── Header: Hull · Owner · N ships · node .......... [< Fleet] [>] ──
    // (SELECTION.md § The space-unit element, item 1.) Merge and Split off are not
    // drawn: a fleet is its owner's units at one node, derived and never stored, so
    // the space seam has no verb that merges or splits one.
    {
        const space_unit& head = fleet_v ? w.space_units.at(lead) : *u;
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                           space_hull_label(static_cast<int>(head.hull)));
        ImGui::SameLine();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::nation_colour(u->owner)), "%s",
                           nation_name_of(w, u->owner));
        ImGui::SameLine();
        char where[160];
        if (moving)
            std::snprintf(where, sizeof where, "bound for %s, %d day%s", orbital_node_display_name(w, u->dest).c_str(),
                          u->days_remaining, u->days_remaining == 1 ? "" : "s");
        else if (!fleet_v) // BL-1811: a ship's own card names its state beside its node
            std::snprintf(where, sizeof where, "%s \xc2\xb7 %s", orbital_node_display_name(w, u->node).c_str(),
                          state_label(u->state));
        else
            std::snprintf(where, sizeof where, "%s", orbital_node_display_name(w, u->node).c_str());
        if (fleet_v)
            ImGui::TextDisabled("%d ships \xc2\xb7 %s", static_cast<int>(fleet.size()), where);
        else
            ImGui::TextDisabled("%s", where);

        float right = bar_w - frame_h;
        if (!fleet_v && fleet.size() > 1)
        {
            // A ship's own card: the way back to its fleet, left of 'go to'.
            const char* blb = "< Fleet";
            const float bw  = ui::fit_width(blb) + pad;
            ImGui::SameLine(right - gap - bw);
            if (ImGui::Button("< Fleet##space_fleet_back", {bw, frame_h}))
            {
                f.ship_card = null_entity;
                ui.selected_entity = lead;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Back to its fleet");
            publish_press(f, "fleet_back", true, nullptr);
        }
        ImGui::SameLine(right);
        if (ImGui::Button(">##space_unit_goto", {frame_h, frame_h}))
            focus_on_body(w, ui, moving ? u->dest.body : u->node.body);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Go to");
        publish_press(f, "goto", true, nullptr);
    }
    ImGui::Separator();

    // ── The card: the army group element's frame with an orders column (BL-1794). A
    // ship's own card, or a fleet of one, takes the same frame over its one ship
    // (BL-1811; SELECTION.md § The space-unit element): its mark, its stat grid, its
    // row and what it is fitted with, and the orders beside them. ──
    const std::vector<entity_id> shown = fleet_v ? fleet : std::vector<entity_id>{id};
    const float avail    = ImGui::GetContentRegionAvail().x;
    const float total_h  = ImGui::GetContentRegionAvail().y;
    const float left_w   = avail * 0.12f;
    const float orders_w = orders ? std::max(ui::px(220.0f), avail * 0.30f) : 0.0f;
    const float grid_w   = std::max(ui::px(150.0f), (avail - left_w - orders_w) * 0.40f);
    const float rows_w   = std::max(ui::px(120.0f), avail - left_w - grid_w - orders_w - gap * (orders ? 3.0f : 2.0f));

    // ── Item 2a: the counter column - the fleet mark drawn large. ──
    {
        ImDrawList*  dl = ImGui::GetWindowDrawList();
        const ImVec2 p  = ImGui::GetCursorScreenPos();
        const ImVec2 mx = {p.x + left_w, p.y + total_h};
        dl->AddRectFilled(p, mx, IM_COL32(16, 18, 24, 255), 3.0f);
        const float r = std::max(ui::px(6.0f), std::min(left_w / 2.6f, total_h / 2.4f));
        icons::space_fleet_marker(dl, {(p.x + mx.x) * 0.5f, (p.y + mx.y) * 0.5f}, r,
                                  static_cast<int>(w.space_units.at(shown.front()).hull),
                                  palette::nation_colour(u->owner), static_cast<int>(shown.size()), moving);
        dl->AddRect(p, mx, IM_COL32(90, 90, 100, 255), 3.0f);
        ImGui::Dummy({left_w, total_h});
    }
    ImGui::SameLine();

    // ── Item 2b: the stat grid - each stat the fleet's mean, its range beneath (on a
    // ship's own card, its own figures). ──
    {
        ImGui::BeginChild("##space_fleet_grid", {grid_w, total_h}, false, ImGuiWindowFlags_NoSavedSettings);
        stat_bands bands = space_fleet_stat_bands(w, shown);
        if (!fleet_v) // one ship: no range to read beneath its own figure
            for (stat_band& band : bands)
                for (stat_cell& c : band.cells)
                    c.range.clear();
        draw_stat_grid(fleet_v ? "space_fleet" : "space_ship", bands, ImGui::GetContentRegionAvail().x);
        ImGui::EndChild();
    }
    ImGui::SameLine();

    // ── Item 3: one row per ship, each with a tick box. A row's name is the door to
    // that ship's card. Ticks only where an order could take them, and only on the
    // fleet card: a ship's own card orders its one ship. ──
    const bool ticks = fleet_v && orders && !moving;
    entity_id open = null_entity;
    const auto draw_rows = [&](ImGuiTableFlags extra, ImVec2 size) {
        const ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp
                                 | ImGuiTableFlags_BordersInnerV | extra;
        if (!ImGui::BeginTable("##space_fleet_rows", ticks ? 6 : 5, tf, size))
            return;
        ImGui::TableSetupScrollFreeze(0, 1);
        if (ticks)
            ImGui::TableSetupColumn("##tick", ImGuiTableColumnFlags_WidthFixed, frame_h);
        ImGui::TableSetupColumn("Ship",       ImGuiTableColumnFlags_None, 1.6f);
        ImGui::TableSetupColumn(IO_DV,        ImGuiTableColumnFlags_None, 1.4f);
        ImGui::TableSetupColumn("Propellant", ImGuiTableColumnFlags_None, 1.2f);
        ImGui::TableSetupColumn("Hull",       ImGuiTableColumnFlags_None, 1.0f);
        ImGui::TableSetupColumn("Cargo",      ImGuiTableColumnFlags_None, 1.0f);
        ImGui::TableHeadersRow();
        for (const entity_id sid : shown)
        {
            const space_unit& o = w.space_units.at(sid);
            const space_design_stats st = evaluate_space_design(o.hull, o.design);
            space_fleet_ui_state::ship_row row;
            row.unit = sid;
            ImGui::PushID(static_cast<int>(sid));
            ImGui::TableNextRow();
            const int c0 = ticks ? 1 : 0;
            if (ticks)
            {
                ImGui::TableSetColumnIndex(0);
                bool on = std::find(f.ticks.begin(), f.ticks.end(), sid) != f.ticks.end();
                if (ImGui::Checkbox("##tick", &on))
                {
                    if (on)
                        f.ticks.push_back(sid);
                    else
                        f.ticks.erase(std::find(f.ticks.begin(), f.ticks.end(), sid));
                }
                last_centre(row.tick_x, row.tick_y);
                row.ticked = on;
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Tick to order this ship; none ticked orders the whole fleet");
            }
            ImGui::TableSetColumnIndex(c0 + 0);
            if (ImGui::Selectable(space_hull_label(static_cast<int>(o.hull)), sid == id,
                                  ticks ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_SpanAllColumns)
                && fleet_v)
                open = sid;
            last_centre(row.x, row.y);
            if (fleet_v && ImGui::IsItemHovered())
                ImGui::SetTooltip("Open this ship's card");
            ImGui::TableSetColumnIndex(c0 + 1);
            dv_cell_bar(space_unit_dv_remaining(o), st.dv_capacity);
            ImGui::TableSetColumnIndex(c0 + 2);
            ImGui::Text("%.0f / %.0f", static_cast<double>(o.propellant), static_cast<double>(st.tank));
            ImGui::TableSetColumnIndex(c0 + 3);
            ImGui::Text("%.0f / %.0f", static_cast<double>(o.hull_points),
                        static_cast<double>(space_unit_max_hull_points(o)));
            ImGui::TableSetColumnIndex(c0 + 4);
            if (st.cargo > 0.0f)
                ImGui::Text("%.0f / %.0f", static_cast<double>(o.cargo), static_cast<double>(st.cargo));
            else
                ImGui::TextDisabled("\xe2\x80\x94");
            ImGui::PopID();
            f.ship_rows.push_back(row);
        }
        ImGui::EndTable();
    };
    if (fleet_v)
        draw_rows(ImGuiTableFlags_ScrollY, {rows_w, total_h});
    else
    {
        // A ship's own card: its row, then where it is and what it is fitted with.
        ImGui::BeginChild("##space_ship_rows", {rows_w, total_h}, false, ImGuiWindowFlags_NoSavedSettings);
        draw_rows(ImGuiTableFlags_None, {0.0f, 0.0f});
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        draw_space_unit_fit(w, id);
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }
    if (open != null_entity)
    {
        // A row opens that ship's card; its header carries the way back.
        f.ship_card        = open;
        ui.selected_entity = open;
    }
    if (!orders)
        return true;

    // ── Item 4: the orders column, on the ticked ships, the whole fleet, or a ship's
    // own card's one ship. ──
    ImGui::SameLine();
    ImGui::BeginChild("##space_fleet_orders", {0.0f, total_h}, false, ImGuiWindowFlags_NoSavedSettings);
    const space_order_subjects os = space_order_subjects_of(w, ui, id);
    draw_space_orders(w, ui, id, os.subjects, os.whole);
    ImGui::EndChild();
    return true;
}

std::string space_design_title(const world& w, entity_id nation, int hull)
{
    const auto& hulls = space_hull_table();
    if (hull < 0 || hull >= static_cast<int>(space_hull_count))
        return {};
    std::string t = hulls[static_cast<std::size_t>(hull)].name;
    if (nation != null_entity)
        if (const space_design_label* l = space_design_label_of(w, nation, static_cast<space_hull>(hull));
            l != nullptr && !l->name.empty())
            t += ": " + l->name;
    return t;
}

void draw_space_hull_designs(const world& w, ui_state& ui)
{
    space_fleet_ui_state& f = ui.fleet;
    f.hull_rows.clear();
    f.obsolete_rows.clear();
    const entity_id me = viewing_nation(w);
    const auto& hulls = space_hull_table();
    int with_design = 0;
    for (std::size_t hi = 0; hi < space_hull_count; ++hi)
    {
        const space_hull h = static_cast<space_hull>(hi);
        const space_design* live = me != null_entity ? space_unit_design_of(w, me, h) : nullptr;
        with_design += live != nullptr ? 1 : 0;
        const std::string title = space_design_title(w, me, static_cast<int>(hi));
        ImGui::PushID(static_cast<int>(hi) + 0x70000);
        // BL-1799: the row is the door onto the space design canvas, a toggle - the
        // press that opened the canvas on this hull closes it. BL-1819: one line - the
        // hull and its design's name; its figures are the hover, and a hull with no
        // saved design is dimmed with why on the hover.
        if (live == nullptr)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(title.c_str(), space_designer_open_on(ui, static_cast<int>(hi))))
            toggle_space_designer(ui, static_cast<int>(hi));
        if (live == nullptr)
            ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Open the %s on the space design canvas: its slots on the hull, a module per slot.",
                        hulls[hi].name);
            if (live != nullptr)
            {
                const space_design_stats st = evaluate_space_design(h, *live);
                ImGui::TextDisabled(IO_DV " %.1f, cargo %.0f, firepower %.0f, armour %.0f, hull %.0f",
                                    static_cast<double>(st.dv_capacity), static_cast<double>(st.cargo),
                                    static_cast<double>(st.firepower), static_cast<double>(st.armour),
                                    static_cast<double>(st.hull_points));
            }
            else
                ImGui::TextDisabled("No saved design%s", hulls[hi].surface_launch ? "" : " - built at a Shipyard only");
            ImGui::EndTooltip();
        }
        space_fleet_ui_state::press row;
        row.name = hulls[hi].name;
        row.reason = title;
        row.x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
        row.y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        row.enabled = live != nullptr; // "has a live design"
        f.hull_rows.push_back(row);
        ImGui::PopID();
    }

    // BL-1819: OBSOLETE DESIGNS, the land idiom (military.md § The designer's Unit
    // types): a checkbox per hull with a saved design; a ticked one is obsolete and
    // Recruit's Space tab hides it. The press queues set_design_obsolete.
    if (me == null_entity || with_design == 0)
        return;
    ImGui::Separator();
    static const char* const k_obsolete_why =
        "Tick a design to mark it obsolete: Recruit hides it. It can still be raised when shown.";
    ImGui::TextUnformatted("Obsolete designs");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", k_obsolete_why);
    for (std::size_t hi = 0; hi < space_hull_count; ++hi)
    {
        const space_hull h = static_cast<space_hull>(hi);
        if (space_unit_design_of(w, me, h) == nullptr)
            continue;
        const space_design_label* l = space_design_label_of(w, me, h);
        bool obsolete = l != nullptr && l->obsolete;
        const bool was = obsolete;
        const std::string title = space_design_title(w, me, static_cast<int>(hi));
        ImGui::PushID(static_cast<int>(hi) + 0x71000);
        ImGui::BeginDisabled(ui.spectating);
        if (ImGui::Checkbox(title.c_str(), &obsolete) && !ui.spectating)
        {
            space_command c;
            c.nation = me;
            c.verb   = static_cast<uint8_t>(space_verb::set_design_obsolete);
            c.cls    = static_cast<uint8_t>(hi);
            c.target = obsolete ? 1u : 0u;
            ui.space.pending.push_back(c);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", ui.spectating ? "A spectator issues nothing." : k_obsolete_why);
        space_fleet_ui_state::press p;
        p.name    = hulls[hi].name;
        p.reason  = title;
        p.x       = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
        p.y       = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        p.enabled = was;
        f.obsolete_rows.push_back(p);
        ImGui::PopID();
    }
}

} // namespace ui
