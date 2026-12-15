#include "space_lenses.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "nav_pane.hpp"     // nav_pane_width: the caption clears the nav rail
#include "presentation.hpp"

#include "world/space_convoy.hpp"  // space_haul: a space convoy is a Hauler's cargo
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

// --- Supply -------------------------------------------------------------------

/// The fleet mark a unit is drawn in, by the rung's own grouping.
const circum_fleet_mark* fleet_of(const world& w, canvas_level rung, const space_unit& u,
                                  const std::vector<circum_fleet_mark>& fleets)
{
    bool         moving = u.state == space_unit_state::in_transit;
    orbital_node at     = moving ? u.dest : u.node;
    if (rung == canvas_level::solar && moving && u.node.body == u.dest.body)
    {
        moving = false; // a move within one body reads as the body there
        at     = u.node;
    }
    const std::string name = orbital_node_display_name(w, at);
    for (const circum_fleet_mark& f : fleets)
        if (f.owner == u.owner && f.in_transit == moving && f.node == name)
            return &f;
    return nullptr;
}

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

int draw_supply(ImDrawList* dl, const world& w, canvas_level rung,
                const std::vector<space_lens_body>& bodies, const std::vector<circum_node_mark>& nodes,
                const std::vector<circum_fleet_mark>& fleets, ImVec2 origin, ImVec2 size)
{
    const entity_id me = viewing_seat(w);
    int marks = 0, hauls = 0;
    std::set<std::pair<orbital_node, orbital_node>> lanes_drawn;
    for (const auto& [uid, h] : w.space_hauls)
    {
        const auto uit = w.space_units.find(uid);
        if (uit == w.space_units.end() || h.owner != me)
            continue;
        const space_unit& u = uit->second;
        ++hauls;

        // The lane the trade flies: home low orbit <-> the destination's.
        if (h.phase != space_haul_phase::held)
        {
            const orbital_node from = h.phase == space_haul_phase::outbound ? h.home : h.target;
            const orbital_node to   = h.phase == space_haul_phase::outbound ? h.target : h.home;
            if (lanes_drawn.insert({from, to}).second)
            {
                ImVec2 a{}, b{};
                bool   ok = false;
                if (rung == canvas_level::solar)
                {
                    bool fa = false, fb = false;
                    a  = body_pos(bodies, from.body, &fa);
                    b  = body_pos(bodies, to.body, &fb);
                    ok = fa && fb && from.body != to.body;
                }
                else
                {
                    ImVec2 mid{};
                    ok = circum_node_endpoint(nodes, to, {0.0f, 0.0f}, &mid)
                      && circum_node_endpoint(nodes, from, mid, &a)
                      && circum_node_endpoint(nodes, to, a, &b);
                }
                if (ok)
                {
                    draw_lane(dl, a, b, h.phase == space_haul_phase::outbound ? k_supply : with_alpha(k_supply, 150),
                              h.phase == space_haul_phase::outbound ? 3.0f : 2.0f);
                    ++marks;
                }
            }
        }

        // The hull carrying it, ringed, with its cargo.
        if (const circum_fleet_mark* f = fleet_of(w, rung, u, fleets))
        {
            dl->AddCircleFilled(f->pos, f->r + 6.0f, k_supply_soft);
            dl->AddCircle(f->pos, f->r + 6.0f, k_supply, 0, 2.5f);
            if (u.cargo > 0.0f)
            {
                char buf[48];
                std::snprintf(buf, sizeof buf, "%s %.0f", good_abbrev(h.cargo_res), static_cast<double>(u.cargo));
                draw_tag(dl, { f->pos.x + f->r + 9.0f, f->pos.y - f->r - 4.0f }, buf, k_supply, k_text);
            }
            ++marks;
        }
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

    // Solar: the land and sea convoys between bodies (the lens's line on every
    // rung), each with a dot at its share of the way.
    int convoys = 0;
    if (rung == canvas_level::solar)
    {
        for (const auto& cv : w.convoys)
        {
            const auto sm = w.markets.find(cv.source_market);
            const auto dm = w.markets.find(cv.dest_market);
            if (sm == w.markets.end() || dm == w.markets.end() || sm->second.body == dm->second.body)
                continue;
            bool fa = false, fb = false;
            const ImVec2 a = body_pos(bodies, sm->second.body, &fa);
            const ImVec2 b = body_pos(bodies, dm->second.body, &fb);
            if (!fa || !fb)
                continue;
            const float  t = std::clamp(cv.progress, 0.0f, 1.0f);
            const ImVec2 p = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
            dl->AddCircleFilled(p, 4.0f, k_supply);
            dl->AddCircle(p, 4.5f, IM_COL32(10, 12, 22, 255), 0, 1.0f);
            ++convoys;
            ++marks;
        }
    }

    char line[128];
    if (rung == canvas_level::solar)
    {
        if (hauls == 0 && convoys == 0 && lanes == 0)
            std::snprintf(line, sizeof line, "No convoys in flight and no standing lanes between bodies");
        else
            std::snprintf(line, sizeof line, "%d space convoy%s, %d convoy%s between bodies, %d standing lane%s",
                          hauls, hauls == 1 ? "" : "s", convoys, convoys == 1 ? "" : "s", lanes,
                          lanes == 1 ? "" : "s");
    }
    else if (hauls == 0)
        std::snprintf(line, sizeof line, "No space convoys in flight");
    else
        std::snprintf(line, sizeof line, "%d space convoy%s", hauls, hauls == 1 ? "" : "s");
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
        // Supply routes and Survey; Market, Scarcity and Reach left them.
        case canvas_level::circumplanetary:
        case canvas_level::solar:
            return m == overlay_mode::supply || m == overlay_mode::survey;
        default:
            return false;
    }
}

int draw_space_lens(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                    const std::vector<space_lens_body>& bodies,
                    const std::vector<circum_node_mark>& nodes,
                    const std::vector<circum_fleet_mark>& fleets,
                    ImVec2 origin, ImVec2 size)
{
    g_caption.clear();
    if (!space_lens_on_rung(state.overlay, rung))
        return 0;
    switch (state.overlay)
    {
        case overlay_mode::supply: return draw_supply(dl, w, rung, bodies, nodes, fleets, origin, size);
        case overlay_mode::survey: return draw_survey(dl, w, bodies, origin, size);
        default:                   return 0;
    }
}

const std::string& space_lens_caption()
{
    return g_caption;
}

} // namespace ui
