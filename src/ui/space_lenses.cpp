#include "space_lenses.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "nav_pane.hpp"     // nav_pane_width: the caption clears the nav rail
#include "presentation.hpp"

#include "world/orbital_graph.hpp"  // the hop a rocket in flight is on
#include "world/survey_system.hpp"  // survey_knowledge: what the player mapped and prospected

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>

namespace ui {

namespace {

/// The caption the last space-lens frame drew ("title | line"), for the verify
/// read. Written by draw_caption, cleared at the top of each draw_space_lens.
std::string g_caption;

// Lens hues (LENSES.md § The space rungs' answers). Not identity colours: a
// lens reads flow or knowledge, never whose.
constexpr ImU32 k_supply      = IM_COL32( 80, 200, 255, 230); ///< The logistics hue the Supply lens has on every rung.
constexpr ImU32 k_supply_soft = IM_COL32( 80, 200, 255,  70);
constexpr ImU32 k_mapped      = IM_COL32( 70, 185, 200, 255); ///< Survey: the mapped share.
constexpr ImU32 k_prospected  = IM_COL32(235, 190,  85, 255); ///< Survey: the prospected share.
constexpr ImU32 k_unknown     = IM_COL32(120, 124, 136, 255); ///< Survey: ground not yet mapped.
constexpr ImU32 k_lane_fresh  = IM_COL32(120, 210, 255, 220);
constexpr ImU32 k_lane_stale  = IM_COL32(150, 152, 162, 150);
constexpr ImU32 k_tag_bg      = IM_COL32( 14,  16,  26, 215);
constexpr ImU32 k_text        = IM_COL32(235, 235, 240, 255);

ImU32 with_alpha(ImU32 c, int a)
{
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(a, 0, 255)) << IM_COL32_A_SHIFT);
}

/// A small boxed tag, its left edge at @p at.x and centred on @p at.y.
void draw_tag(ImDrawList* dl, ImVec2 at, const char* text, ImU32 rim, ImU32 ink)
{
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 p0 = { at.x, at.y - ts.y * 0.5f - 2.0f };
    const ImVec2 p1 = { at.x + ts.x + 8.0f, at.y + ts.y * 0.5f + 2.0f };
    dl->AddRectFilled(p0, p1, k_tag_bg, 3.0f);
    dl->AddRect(p0, p1, rim, 3.0f, 0, 1.5f);
    dl->AddText({ p0.x + 4.0f, p0.y + 2.0f }, ink, text); // fit-exempt: on-canvas tag; its box is sized from the measured text
}

/// The lens's caption at the canvas's left edge, clear of the nav rail: a title
/// and one line saying what the canvas now shows (or that there is nothing).
void draw_caption(ImDrawList* dl, ImVec2 origin, ImVec2 size, const char* title, const std::string& line)
{
    const float  pad = 8.0f;
    const ImVec2 t0  = ImGui::CalcTextSize(title);
    const ImVec2 t1  = ImGui::CalcTextSize(line.c_str());
    const float  w   = std::max(t0.x, t1.x) + 2.0f * pad;
    const float  h   = t0.y + t1.y + 2.0f * pad + 2.0f;
    const ImVec2 p0  = { origin.x + nav_pane_width + pad, origin.y + size.y * 0.12f };
    const ImVec2 p1  = { p0.x + w, p0.y + h };
    dl->AddRectFilled(p0, p1, IM_COL32(18, 18, 24, 215), 4.0f);
    dl->AddRect(p0, p1, IM_COL32(80, 80, 90, 255), 4.0f);
    dl->AddText({ p0.x + pad, p0.y + pad }, k_text, title); // fit-exempt: on-canvas caption; its box is sized from the measured text
    dl->AddText({ p0.x + pad, p0.y + pad + t0.y + 2.0f }, IM_COL32(185, 190, 200, 255), line.c_str()); // fit-exempt: as above
    g_caption = std::string{title} + " | " + line;
}

const char* good_abbrev(resource_type r)
{
    return presentation_of(r).abbrev;
}

// --- Market --------------------------------------------------------------------

constexpr ImU32 k_market = IM_COL32(40, 200, 110, 255);

/// A band as last drawn, on the flat plane. `hit_r0` is where it starts answering the pointer.
struct market_band
{
    entity_id body = null_entity;
    ImVec2    c {0.0f, 0.0f};
    float     hit_r0 = 0.0f, r1 = 0.0f;
};
std::vector<market_band> g_market_bands;
entity_id                g_market_band_lit = null_entity; ///< under the pointer last frame

/// The caption, and a count of the shaded bodies this rung shows. The bands themselves are
/// `draw_market_bands`, under the bodies.
int draw_market(ImDrawList* dl, const world& w, const std::vector<space_lens_body>& bodies, ImVec2 origin, ImVec2 size)
{
    int n = 0;
    std::string first;
    for (const space_lens_body& b : bodies)
        if (w.orbital_markets.count(b.id) != 0)
        {
            if (n++ == 0)
                if (const auto it = w.bodies.find(b.id); it != w.bodies.end())
                    first = it->second.name;
        }
    const std::string line = n == 0 ? "No orbital market here: a body's first station opens one"
                           : n == 1 ? "Goods trade in orbit round " + first
                                    : "Goods trade in orbit round " + std::to_string(n) + " bodies";
    draw_caption(dl, origin, size, "Orbital markets", line);
    return n;
}

// --- Supply -------------------------------------------------------------------

ImVec2 body_pos(const std::vector<space_lens_body>& bodies, entity_id id, bool* found)
{
    for (const space_lens_body& b : bodies)
        if (b.id == id)
        {
            *found = true;
            return b.pos;
        }
    *found = false;
    return {0.0f, 0.0f};
}

void draw_lane(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c, float thick)
{
    dl->AddLine(a, b, with_alpha(c, 60), thick + 5.0f);
    dl->AddLine(a, b, c, thick);
    // A chevron at the midpoint, pointing from a to b.
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 24.0f)
        return;
    const float  ux = dx / len, uy = dy / len;
    const ImVec2 m  = { a.x + dx * 0.5f, a.y + dy * 0.5f };
    const float  s  = 6.0f;
    dl->AddTriangleFilled({ m.x + ux * s, m.y + uy * s },
                          { m.x - ux * s - uy * s, m.y - uy * s + ux * s },
                          { m.x - ux * s + uy * s, m.y - uy * s - ux * s }, c);
}

std::vector<space_rocket_mark> g_rocket_marks; ///< BL-1925: last drawn.

int draw_supply(ImDrawList* dl, const world& w, canvas_level rung,
                const std::vector<space_lens_body>& bodies, const std::vector<circum_node_mark>& nodes,
                ImVec2 origin, ImVec2 size)
{
    const entity_id me = viewing_seat(w);
    int marks = 0, rockets = 0;
    const auto between = [&](orbital_node from, orbital_node to, ImVec2* a, ImVec2* b) {
        if (rung == canvas_level::solar)
        {
            bool fa = false, fb = false;
            *a = body_pos(bodies, from.body, &fa);
            *b = body_pos(bodies, to.body, &fb);
            return fa && fb && from.body != to.body;
        }
        ImVec2 mid{};
        return circum_node_endpoint(nodes, to, {0.0f, 0.0f}, &mid) && circum_node_endpoint(nodes, from, mid, a)
            && circum_node_endpoint(nodes, to, *a, b);
    };
    std::set<std::pair<orbital_node, orbital_node>> lanes_drawn;
    struct spot { ImVec2 at; int n; std::string tag; };
    std::vector<spot> spots;
    for (const auto& [id, f] : w.rocket_flights)
    {
        if (f.nation != me)
            continue;
        ++rockets;

        // The lane it flies, from low orbit to low orbit.
        const bool         out  = f.phase == rocket_flight_phase::outbound;
        // To a station it is the station's own node.
        orbital_node far{ f.to_body, orbital_node_kind::low_orbit };
        if (f.to_station)
            if (const auto st = w.stations.find(f.to_pad); st != w.stations.end())
                far = st->second.node;
        const orbital_node near_{ f.from_body, orbital_node_kind::low_orbit };
        const orbital_node from = out ? near_ : far, to = out ? far : near_;
        ImVec2 a{}, b{};
        if (lanes_drawn.insert({from, to}).second && between(from, to, &a, &b))
        {
            draw_lane(dl, a, b, out ? k_supply : with_alpha(k_supply, 150), out ? 3.0f : 2.0f);
            ++marks;
        }

        // The rocket on the hop it is making, or standing at its node, with its cargo.
        ImVec2 at{};
        bool   placed = false;
        if (f.hop_days > 0 && between(f.node, f.next, &a, &b))
        {
            const orbital_path_result hop = orbital_path(w, orbital_graph_params{}, f.node, f.next);
            const float days = hop.ok ? std::max(1.0f, static_cast<float>(std::ceil(hop.days))) : 1.0f;
            const float t    = std::clamp(1.0f - static_cast<float>(f.hop_days) / days, 0.0f, 1.0f);
            at     = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
            placed = true;
        }
        else if (rung == canvas_level::solar)
            at = body_pos(bodies, f.node.body, &placed);
        else
            placed = circum_node_endpoint(nodes, f.node, {0.0f, 0.0f}, &at);
        if (!placed)
            continue;
        g_rocket_marks.push_back({ id, at });
        dl->AddCircleFilled(at, 9.0f, k_supply_soft);
        dl->AddCircleFilled(at, 4.0f, k_supply);
        dl->AddCircle(at, 4.5f, IM_COL32(10, 12, 22, 255), 0, 1.0f);
        // One tag to a spot: rockets that left together ride together, so they are counted.
        spot* here = nullptr;
        for (spot& s : spots)
            if (std::fabs(s.at.x - at.x) < 4.0f && std::fabs(s.at.y - at.y) < 4.0f)
                here = &s;
        if (here == nullptr)
        {
            spots.push_back({ at, 0, {} });
            here = &spots.back();
        }
        ++here->n;
        if (!f.cargo.empty())
        {
            const rocket_cargo* top = &f.cargo.front();
            for (const rocket_cargo& g : f.cargo)
                if (g.qty > top->qty)
                    top = &g;
            char buf[48];
            if (f.cargo.size() == 1)
                std::snprintf(buf, sizeof buf, "%s %.0f", good_abbrev(top->resource), static_cast<double>(top->qty));
            else
                std::snprintf(buf, sizeof buf, "%s %.0f +%d", good_abbrev(top->resource), static_cast<double>(top->qty),
                              static_cast<int>(f.cargo.size()) - 1);
            here->tag = buf;
        }
        ++marks;
    }
    for (const spot& s : spots)
    {
        const std::string tag = s.n > 1 ? std::to_string(s.n) + " rockets" : s.tag;
        if (!tag.empty())
            draw_tag(dl, { s.at.x + 12.0f, s.at.y - 13.0f }, tag.c_str(), k_supply, k_text);
    }

    // Solar: the player's standing lanes between bodies (`w.trade_routes`), each
    // weighted by the convoys that carved it (log-scaled, capped), fresh lanes
    // blue, cold ones grey, its convoy count tagged at the midpoint. They draw
    // under this lens only (Ben, 2026-12-03: the lens saves keeping them on).
    int lanes = 0;
    if (rung == canvas_level::solar)
    {
        for (const auto& r : w.trade_routes)
        {
            if (r.corp != me && r.corp != viewing_seat(w))
                continue;
            bool fa = false, fb = false;
            const ImVec2 a = body_pos(bodies, r.body_a, &fa);
            const ImVec2 b = body_pos(bodies, r.body_b, &fb);
            if (!fa || !fb || r.body_a == r.body_b)
                continue;
            const bool  fresh = (w.current_day_tick - r.last_tick) <= route_fresh_ticks_default;
            const float thick = std::min(12.0f, 2.5f + 2.2f * std::log2(1.0f + static_cast<float>(std::max(0, r.convoy_count))));
            const ImU32 c     = fresh ? k_lane_fresh : k_lane_stale;
            dl->AddLine(a, b, with_alpha(c, 50), thick + 6.0f);
            dl->AddLine(a, b, c, thick);
            char buf[32];
            std::snprintf(buf, sizeof buf, "x%d", r.convoy_count);
            draw_tag(dl, { (a.x + b.x) * 0.5f + thick, (a.y + b.y) * 0.5f }, buf, c, k_text);
            ++lanes;
            ++marks;
        }
    }

    char line[128];
    const char* s = rockets == 1 ? "" : "s";
    if (rung == canvas_level::solar)
    {
        if (rockets == 0 && lanes == 0)
            std::snprintf(line, sizeof line, "No rockets in flight and no standing lanes between bodies");
        else
            std::snprintf(line, sizeof line, "%d rocket%s in flight, %d standing lane%s", rockets, s, lanes,
                          lanes == 1 ? "" : "s");
    }
    else if (rockets == 0)
        std::snprintf(line, sizeof line, "No rockets in flight");
    else
        std::snprintf(line, sizeof line, "%d rocket%s in flight", rockets, s);
    draw_caption(dl, origin, size, "Supply routes", line);
    return marks;
}

// --- Survey -------------------------------------------------------------------

/// Fill the pie sector of @p r round @p c from 12 o'clock, clockwise, over
/// @p share of the turn - in quarter-turn pieces so each stays convex.
void fill_sector(ImDrawList* dl, ImVec2 c, float r, float share, ImU32 col)
{
    share = std::clamp(share, 0.0f, 1.0f);
    if (share <= 0.0f)
        return;
    if (share >= 0.999f)
    {
        dl->AddCircleFilled(c, r, col);
        return;
    }
    constexpr float k_two_pi = 6.28318530718f;
    const float a0 = -k_two_pi * 0.25f;
    const float a1 = a0 + k_two_pi * share;
    for (float s0 = a0; s0 < a1; s0 += k_two_pi * 0.25f)
    {
        const float s1 = std::min(a1, s0 + k_two_pi * 0.25f);
        dl->PathLineTo(c);
        dl->PathArcTo(c, r, s0, s1, 10);
        dl->PathFillConvex(col);
    }
}

/// One body's survey, as the player's nation holds it.
struct survey_read
{
    bool  home       = false; ///< The home world: known whole to every nation.
    float mapped     = 0.0f;  ///< Share of its regions mapped.
    int   prospected = 0;     ///< Provinces prospected.
    int   provinces  = 0;     ///< Provinces on the body.
};

/// The player's survey of @p body; false where the body has no ground to survey
/// (the star, a giant, a body with no grid).
bool read_survey(const world& w, entity_id body, survey_read* out)
{
    const entity_id nation = viewing_nation(w);
    if (body == w.home_body)
    {
        const survey_province_tally t = survey_province_counts(w, nation, body);
        out->home       = true;
        out->mapped     = 1.0f;
        out->prospected = t.total;
        out->provinces  = t.total;
        return true;
    }
    if (!survey_knowledge_applies(w, body))
        return false;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end())
        return false;
    const survey_province_tally t = survey_province_counts(w, nation, body);
    out->provinces = t.total;
    if (seat_survey_of(w, viewing_seat(w), body).phase == survey_phase::surveyed) // BL-1882
    {
        // Every region mapped and every province prospected, or a dispatched
        // probe finished it: known whole.
        out->mapped     = 1.0f;
        out->prospected = t.total;
        return true;
    }
    if (const body_survey_knowledge* k = survey_knowledge_of(w, nation, body); k != nullptr && k->regions_total > 0)
        out->mapped = static_cast<float>(k->regions_mapped) / static_cast<float>(k->regions_total);
    out->prospected = t.prospected;
    return true;
}

int draw_survey(ImDrawList* dl, const world& w, const std::vector<space_lens_body>& bodies,
                ImVec2 origin, ImVec2 size)
{
    int marks = 0, mapped_n = 0, prospected_n = 0, ground_n = 0;
    for (const space_lens_body& b : bodies)
    {
        survey_read s;
        if (!read_survey(w, b.id, &s))
            continue;
        const float pro = s.provinces > 0 ? static_cast<float>(s.prospected) / static_cast<float>(s.provinces)
                                          : 0.0f;
        // The wash: the body's disc and a margin round it, the unmapped part grey,
        // the mapped share teal, the prospected share gold over it (prospected
        // ground is always mapped ground, so the gold never outruns the teal).
        const float R = b.r + 7.0f;
        dl->AddCircleFilled(b.pos, R, with_alpha(k_unknown, 70));
        fill_sector(dl, b.pos, R, s.mapped, with_alpha(k_mapped, 140));
        fill_sector(dl, b.pos, R, pro, with_alpha(k_prospected, 170));
        dl->AddCircle(b.pos, R, s.mapped > 0.0f ? k_mapped : k_unknown, 0, 1.5f);

        char buf[64];
        if (s.home)
            std::snprintf(buf, sizeof buf, "home world, known");
        else if (s.provinces > 0)
            std::snprintf(buf, sizeof buf, "%d%% mapped, %d/%d prospected",
                          static_cast<int>(std::lround(s.mapped * 100.0f)), s.prospected, s.provinces);
        else
            std::snprintf(buf, sizeof buf, "%d%% mapped", static_cast<int>(std::lround(s.mapped * 100.0f)));
        draw_tag(dl, { b.pos.x + R + 5.0f, b.pos.y - R * 0.5f }, buf,
                 s.prospected > 0 ? k_prospected : s.mapped > 0.0f ? k_mapped : k_unknown, k_text);
        ++marks;
        if (!s.home)
        {
            ++ground_n;
            mapped_n     += s.mapped > 0.0f ? 1 : 0;
            prospected_n += s.prospected > 0 ? 1 : 0;
        }
    }
    char line[128];
    if (ground_n == 0)
        std::snprintf(line, sizeof line, "No ground off the home world on this view");
    else if (mapped_n == 0)
        std::snprintf(line, sizeof line, "None of %d bod%s off the home world mapped yet", ground_n,
                      ground_n == 1 ? "y" : "ies");
    else
        std::snprintf(line, sizeof line, "%d of %d bod%s mapped in part, %d prospected (teal mapped, gold prospected)",
                      mapped_n, ground_n, ground_n == 1 ? "y" : "ies", prospected_n);
    draw_caption(dl, origin, size, "Survey", line);
    return marks;
}

} // namespace

bool space_lens_on_rung(overlay_mode m, canvas_level rung)
{
    switch (rung)
    {
        // Ben, 2026-12-03 (BL-1808, space lens roster): the space rungs carry
        // Supply routes and Survey; Scarcity and Reach left them. Market came back for
        // the orbital markets (Ben, 2026-12-29).
        case canvas_level::circumplanetary:
        case canvas_level::solar:
            return m == overlay_mode::supply || m == overlay_mode::market || m == overlay_mode::survey;
        default:
            return false;
    }
}

int draw_space_lens(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                    const std::vector<space_lens_body>& bodies,
                    const std::vector<circum_node_mark>& nodes,
                    const std::vector<circum_fleet_mark>& /*fleets*/,
                    ImVec2 origin, ImVec2 size)
{
    g_caption.clear();
    g_rocket_marks.clear();
    if (!space_lens_on_rung(state.overlay, rung))
        return 0;
    switch (state.overlay)
    {
        case overlay_mode::supply: return draw_supply(dl, w, rung, bodies, nodes, origin, size);
        case overlay_mode::market: return draw_market(dl, w, bodies, origin, size);
        case overlay_mode::survey: return draw_survey(dl, w, bodies, origin, size);
        default:                   return 0;
    }
}

void draw_market_bands(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                       const space_camera& cam, const std::vector<circum_node_mark>& nodes,
                       const std::vector<space_lens_body>& flat_bodies)
{
    g_market_bands.clear();
    const entity_id lit = g_market_band_lit;
    g_market_band_lit   = null_entity; // set again while the pointer stays
    if (state.overlay != overlay_mode::market || !space_lens_on_rung(state.overlay, rung))
        return;
    const auto band = [&](entity_id body, ImVec2 c, float r0, float r1, float hit_r0) {
        const bool on = body == lit;
        fill_space_band(dl, cam, c, r0, r1, with_alpha(k_market, on ? 130 : 80));
        draw_space_ring(dl, cam, c, r0, with_alpha(k_market, on ? 255 : 190), on ? 2.0f : 1.0f);
        draw_space_ring(dl, cam, c, r1, with_alpha(k_market, on ? 255 : 190), on ? 2.0f : 1.0f);
        g_market_bands.push_back({ body, c, hit_r0, r1 });
    };
    if (rung == canvas_level::circumplanetary)
    {
        for (const circum_node_mark& lo : nodes)
            if (lo.node.kind == orbital_node_kind::low_orbit && w.orbital_markets.count(lo.node.body) != 0)
                for (const circum_node_mark& hi : nodes)
                    if (hi.node.kind == orbital_node_kind::high_orbit && hi.node.body == lo.node.body)
                        band(lo.node.body, lo.flat_pos, lo.flat_ring_r, hi.flat_ring_r, lo.flat_ring_r);
        return;
    }
    for (const space_lens_body& b : flat_bodies)
        if (w.orbital_markets.count(b.id) != 0)
        {
            const float s = std::max(0.01f, cam.scale_at(b.pos)); // screen px to flat px
            band(b.id, b.pos, (b.r * 1.5f + 3.0f) / s, (b.r * 2.4f + 7.0f) / s, 0.0f);
        }
}

entity_id hit_market_band(const space_camera& cam, ImVec2 mouse)
{
    ImVec2 m;
    if (g_market_bands.empty() || !cam.unproject(mouse, m))
        return null_entity;
    entity_id best = null_entity;
    float     best_d = 0.0f;
    for (const market_band& b : g_market_bands)
    {
        const float dx = m.x - b.c.x, dy = m.y - b.c.y, d = std::sqrt(dx * dx + dy * dy);
        if (d >= b.hit_r0 && d <= b.r1 && (best == null_entity || d < best_d))
        {
            best   = b.body;
            best_d = d;
        }
    }
    return best;
}

bool market_band_input(const world& w, ui_state& state, entity_id body)
{
    const auto it = w.bodies.find(body);
    if (it == w.bodies.end() || w.orbital_markets.count(body) == 0)
        return false;
    g_market_band_lit = body;
    ImGui::SetTooltip("%s orbital market\nClick: open it in the Market ledger.", it->second.name.c_str());
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        close_all_panels(state);
        state.show_market_ledger  = true;
        state.market_ledger_focus = body; // the orbital market goes by its body's id
        state.selected_entity     = body;
    }
    return true;
}

const std::string& space_lens_caption()
{
    return g_caption;
}

const std::vector<space_rocket_mark>& space_rocket_marks() { return g_rocket_marks; }

uint32_t hit_space_rocket(ImVec2 mouse, int* others)
{
    constexpr float k_reach = 10.0f; // the mark's own soft disc
    uint32_t best = 0;
    float    near_d = k_reach * k_reach;
    int      n = 0;
    for (const space_rocket_mark& m : g_rocket_marks)
    {
        const float dx = m.at.x - mouse.x, dy = m.at.y - mouse.y, d = dx * dx + dy * dy;
        if (d > k_reach * k_reach)
            continue;
        ++n;
        if (best == 0 || d < near_d)
        {
            best   = m.id;
            near_d = d;
        }
    }
    if (others != nullptr)
        *others = n > 0 ? n - 1 : 0;
    return best;
}

} // namespace ui
