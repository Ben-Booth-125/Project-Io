#include "circum_assets.hpp"

#include "circum_units.hpp" // space_asset_storm_struck (BL-1609)

#include "highlight.hpp"
#include "hover_card.hpp"
#include "icons.hpp"
#include "presentation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ui {

namespace {

// Constant pixel sizes (CIRCUMPLANETARY.md § Orbital nodes): none scale with zoom.
// The mark floor (Ben, 2026-12-02, space playtest): a mark is drawn at least this
// big so its role glyph reads - about twice the size it first had. The hover and
// press target is the drawn radius, so it grows with it.
constexpr float k_sat_r         = 11.0f; ///< A satellite plate's radius (was 5.5).
constexpr float k_station_r0    = 8.5f;  ///< A level-0 station's half-extent...
constexpr float k_station_step  = 2.0f;  ///< ...and what each grid ring adds...
constexpr float k_station_floor = 17.0f; ///< ...never drawn smaller than this.
constexpr float k_gap          = 3.0f;  ///< Between neighbouring marks.
constexpr float k_hit_pad      = 2.0f;

const char* role_name(space_satellite_role r)
{
    switch (r)
    {
        case space_satellite_role::comms:       return "Comms";
        case space_satellite_role::navigation:  return "Navigation";
        case space_satellite_role::observation: return "Observation";
        case space_satellite_role::survey:      return "Survey";
        case space_satellite_role::none:        break;
    }
    return "";
}

/// How wide a mark is along its row: a satellite's wings, a station's panels.
float mark_half_width(const circum_asset_mark& m)
{
    return m.station ? m.r : m.r * 1.55f;
}

const space_asset* find_asset(const world& w, entity_id id)
{
    const auto it = w.space_assets.find(id);
    return it != w.space_assets.end() ? &it->second : nullptr;
}

std::string node_name_or(const world& w, const orbital_node& n)
{
    return orbital_node_display_name(w, n);
}

} // namespace

std::vector<circum_asset_mark> layout_circum_assets(const world& w,
                                                    const std::vector<circum_node_mark>& nodes)
{
    std::vector<circum_asset_mark> out;
    if (w.space_assets.empty())
        return out;

    for (std::size_t ni = 0; ni < nodes.size(); ++ni)
    {
        const circum_node_mark& nm = nodes[ni];
        std::vector<circum_asset_mark> here;

        // Stations first (std::map: ascending id). A station's id is its core's.
        for (const auto& [sid, st] : w.stations)
        {
            if (!(st.node == nm.node))
                continue;
            const space_asset* core = find_asset(w, st.core);
            if (core == nullptr || core->state == space_asset_state::lost)
                continue;
            circum_asset_mark m;
            m.id         = sid;
            m.owner      = st.owner;
            m.station    = true;
            m.in_transit = core->state == space_asset_state::in_transit;
            m.storm      = space_asset_storm_struck(w, *core);
            m.node_index = static_cast<int>(ni);
            m.r          = std::max(k_station_floor,
                                    k_station_r0 + k_station_step * static_cast<float>(st.level));
            here.push_back(m);
        }
        for (const auto& [aid, a] : w.space_assets)
        {
            if (a.cls != space_asset_class::satellite || a.state == space_asset_state::lost
                || !(a.node == nm.node))
                continue;
            circum_asset_mark m;
            m.id         = aid;
            m.owner      = a.owner;
            m.role       = a.role;
            m.in_transit = a.state == space_asset_state::in_transit;
            m.storm      = space_asset_storm_struck(w, a);
            m.node_index = static_cast<int>(ni);
            m.r          = k_sat_r;
            here.push_back(m);
        }
        if (here.empty())
            continue;

        if (nm.ring_r > 0.0f)
        {
            // Down the ring's side from its equator: the low orbit's right, the
            // high orbit's left (the pip rows ride the top, the labels the foot).
            const bool  low  = nm.node.kind == orbital_node_kind::low_orbit;
            const float sgn  = low ? 1.0f : -1.0f;
            float       arc  = 0.0f; // px walked along the ring
            for (std::size_t i = 0; i < here.size(); ++i)
            {
                const float hw = mark_half_width(here[i]);
                if (i > 0)
                    arc += mark_half_width(here[i - 1]) + k_gap + hw;
                const float th = arc / nm.ring_r;
                here[i].pos = { nm.pos.x + sgn * std::cos(th) * nm.ring_r,
                                nm.pos.y + std::sin(th) * nm.ring_r };
            }
        }
        else
        {
            // A row centred below the diamond.
            float total = 0.0f, tallest = 0.0f;
            for (std::size_t i = 0; i < here.size(); ++i)
            {
                total  += 2.0f * mark_half_width(here[i]) + (i > 0 ? k_gap : 0.0f);
                tallest = std::max(tallest, here[i].r);
            }
            float x = nm.pos.x - total * 0.5f;
            const float y = nm.pos.y + 5.0f + 3.0f + tallest;
            for (circum_asset_mark& m : here)
            {
                const float hw = mark_half_width(m);
                m.pos = { x + hw, y };
                x += 2.0f * hw + k_gap;
            }
        }
        out.insert(out.end(), here.begin(), here.end());
    }
    return out;
}

float space_transit_share(int depart_tick, int arrival_tick, int econ_tick, float quarter_frac)
{
    const int span = arrival_tick - depart_tick;
    if (span <= 0)
        return 1.0f;
    const float q = std::clamp(quarter_frac, 0.0f, 1.0f);
    const float done = static_cast<float>(econ_tick - depart_tick) + q;
    return std::clamp(done / static_cast<float>(span), 0.0f, 1.0f);
}

float circum_quarter_fraction(const world& w)
{
    // The live day tick runs k_econ_tick_days a tick (a month since BL-1642, the econ
    // cadence); a harness world whose day tick stands still reads the tick's start.
    constexpr int k_days = k_econ_tick_days;
    const int d = ((w.current_day_tick % k_days) + k_days) % k_days;
    return static_cast<float>(d) / static_cast<float>(k_days);
}

bool circum_node_endpoint(const std::vector<circum_node_mark>& nodes, orbital_node n, ImVec2 toward,
                          ImVec2* out)
{
    for (const circum_node_mark& m : nodes)
    {
        if (n.kind == orbital_node_kind::surface)
        {
            // A body's surface has no mark of its own: its rings' centre is the body.
            if (m.node.body == n.body && m.ring_r > 0.0f)
            {
                *out = m.pos;
                return true;
            }
            continue;
        }
        if (!(m.node == n))
            continue;
        if (m.ring_r > 0.0f)
        {
            const float dx = toward.x - m.pos.x, dy = toward.y - m.pos.y;
            const float len = std::sqrt(dx * dx + dy * dy);
            *out = len > 1e-3f ? ImVec2{m.pos.x + dx / len * m.ring_r, m.pos.y + dy / len * m.ring_r}
                               : ImVec2{m.pos.x + m.ring_r, m.pos.y};
        }
        else
        {
            *out = m.pos;
        }
        return true;
    }
    return false;
}

std::vector<circum_transit_mark> layout_circum_transits(const world& w,
                                                        const std::vector<circum_node_mark>& nodes,
                                                        const std::vector<circum_asset_mark>& marks)
{
    std::vector<circum_transit_mark> out;
    const float qf = circum_quarter_fraction(w);
    for (const circum_asset_mark& m : marks)
    {
        if (!m.in_transit)
            continue;
        const auto sit = w.stations.find(m.id);
        const space_asset* a = find_asset(w, sit != w.stations.end() ? sit->second.core : m.id);
        if (a == nullptr || !space_asset_has_transit_origin(*a))
            continue;
        ImVec2 from{};
        if (!circum_node_endpoint(nodes, a->transit_from, m.pos, &from))
            continue;
        circum_transit_mark s;
        s.id    = m.id;
        s.owner = m.owner;
        s.from  = from;
        s.to    = m.pos;
        s.share = space_transit_share(a->depart_tick, a->arrival_tick, w.current_econ_tick, qf);
        s.marker = {from.x + (m.pos.x - from.x) * s.share, from.y + (m.pos.y - from.y) * s.share};
        out.push_back(s);
    }
    return out;
}

void draw_space_transit(ImDrawList* dl, ImVec2 from, ImVec2 to, float share, ImU32 colour)
{
    constexpr float dash = 5.0f, gap = 4.0f, thick = 1.5f, dot_r = 3.0f;
    const ImU32 faint = (colour & ~IM_COL32_A_MASK) | (static_cast<ImU32>(150) << IM_COL32_A_SHIFT);
    const float dx = to.x - from.x, dy = to.y - from.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 1e-3f)
    {
        const float ux = dx / len, uy = dy / len;
        for (float t = 0.0f; t < len; t += dash + gap)
        {
            const float e = std::min(len, t + dash);
            dl->AddLine({from.x + ux * t, from.y + uy * t}, {from.x + ux * e, from.y + uy * e}, faint, thick);
        }
    }
    const float s = std::clamp(share, 0.0f, 1.0f);
    const ImVec2 at{from.x + dx * s, from.y + dy * s};
    dl->AddCircleFilled(at, dot_r, colour);
    dl->AddCircle(at, dot_r + 0.5f, IM_COL32(10, 12, 22, 255), 0, 1.0f);
}

void draw_circum_transits(ImDrawList* dl, const std::vector<circum_transit_mark>& segs)
{
    for (const circum_transit_mark& s : segs)
        draw_space_transit(dl, s.from, s.to, s.share, palette::nation_colour(s.owner));
}

void draw_circum_assets(ImDrawList* dl, const std::vector<circum_asset_mark>& marks,
                        entity_id hovered, entity_id selected)
{
    for (const circum_asset_mark& m : marks)
    {
        const ImU32 fill = palette::nation_colour(m.owner);
        if (m.station)
            icons::station_marker(dl, m.pos, m.r, fill, m.in_transit);
        else
            icons::satellite_marker(dl, m.pos, m.r, m.role, fill, m.in_transit);
        const highlight h = resolve_highlight(m.id == selected, m.id == hovered, false);
        draw_body_highlight(dl, m.pos, m.r + 1.0f, h);
        if (m.storm) // BL-1609: the quarter's solar storm darkens it / stops its modules
            icons::storm_bolt(dl, {m.pos.x + m.r * 0.9f, m.pos.y - m.r * 0.9f}, 4.5f, palette::space_storm);
    }
}

int hit_circum_asset(const std::vector<circum_asset_mark>& marks, ImVec2 mouse)
{
    int   best   = -1;
    float best_d = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < marks.size(); ++i)
    {
        const circum_asset_mark& m = marks[i];
        const float dx = mouse.x - m.pos.x, dy = mouse.y - m.pos.y;
        const float d  = std::sqrt(dx * dx + dy * dy);
        if (d <= m.r + k_hit_pad && d < best_d)
        {
            best   = static_cast<int>(i);
            best_d = d;
        }
    }
    return best;
}

std::string space_asset_title(const world& w, entity_id id)
{
    if (w.stations.count(id))
        return "Station";
    const space_asset* a = find_asset(w, id);
    if (a == nullptr || a->cls != space_asset_class::satellite)
        return {};
    const char* role = role_name(a->role);
    return role[0] != '\0' ? std::string(role) + " satellite" : std::string("Satellite");
}

void draw_space_asset_summary(const world& w, entity_id id)
{
    const auto sit = w.stations.find(id);
    const space_station* st = sit != w.stations.end() ? &sit->second : nullptr;
    const space_asset* a = find_asset(w, st ? st->core : id);
    if (a == nullptr)
        return;

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                       space_asset_title(w, id).c_str());

    const auto nit = w.nations.find(a->owner);
    ImGui::TextUnformatted("Owner:");
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::nation_colour(a->owner)), "%s",
                       nit != w.nations.end() ? nit->second.name.c_str() : "?");

    if (st != nullptr)
    {
        int modules = 0, crew = 0;
        for (std::size_t s = 0; s < st->slots.size(); ++s)
        {
            const entity_id part = st->slots[s];
            if (part == null_entity)
                continue;
            if (static_cast<int>(s) != st->centre())
                ++modules;
            if (const space_asset* pa = find_asset(w, part))
                crew += pa->crew;
        }
        const int room = std::max(0, st->width() * st->height() - 1);
        ImGui::Text("Modules: %d of %d (%dx%d grid)", modules, room, st->width(), st->height());
        ImGui::Text("Crew: %d", crew);
    }
    else
    {
        ImGui::Text("Role: %s", role_name(a->role));
    }

    const std::string node = node_name_or(w, a->node);
    switch (a->state)
    {
        case space_asset_state::in_transit:
        {
            const int q = std::max(0, a->arrival_tick - w.current_econ_tick);
            if (space_asset_has_transit_origin(*a)) // BL-1614
                ImGui::Text("Left from: %s", node_name_or(w, a->transit_from).c_str());
            ImGui::Text("Bound for: %s", node.c_str());
            if (q == 0)
                ImGui::TextUnformatted("State: in transit, arrives this month");
            else
                ImGui::Text("State: in transit, arrives in %d month%s", q, q == 1 ? "" : "s");
            break;
        }
        case space_asset_state::active:
            ImGui::Text("Node: %s", node.c_str());
            ImGui::TextUnformatted("State: in place");
            break;
        case space_asset_state::decaying:
            ImGui::Text("Node: %s", node.c_str());
            ImGui::Text("State: decaying, upkeep unpaid %d month%s", a->unpaid_quarters,
                        a->unpaid_quarters == 1 ? "" : "s");
            break;
        case space_asset_state::lost:
            ImGui::TextDisabled("State: lost");
            break;
    }
    // BL-1609: the quarter's solar storm (EVENTS.md § Solar storms).
    if (space_asset_storm_struck(w, *a))
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::space_storm), "%s",
                           st != nullptr ? "Solar storm: every module stopped this month"
                                         : "Solar storm: dark this month");
}

void draw_circum_asset_card(const world& w, entity_id id, ImVec2 mouse)
{
    draw_hover_card(mouse, [&]() { draw_space_asset_summary(w, id); });
}

bool draw_space_asset_selection(const world& w, const ui_state& ui)
{
    const entity_id id = ui.selected_entity;
    if (space_asset_title(w, id).empty())
        return false;
    draw_space_asset_summary(w, id);
    return true;
}

} // namespace ui
