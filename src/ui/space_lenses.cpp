#include "space_lenses.hpp"

#include "nav_pane.hpp"     // nav_pane_width: the caption clears the nav rail
#include "presentation.hpp"

#include "world/space_convoy.hpp"  // space_haul: a space convoy is a Hauler's cargo
#include "world/space_coverage.hpp" // space_coverage: the comms reach

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>

namespace ui {

namespace {

// Lens hues (LENSES.md § The space rungs' answers). Not identity colours: a
// lens reads flow, price or reach, never whose.
constexpr ImU32 k_supply      = IM_COL32( 80, 200, 255, 230); ///< The logistics hue the Supply lens has on every rung.
constexpr ImU32 k_supply_soft = IM_COL32( 80, 200, 255,  70);
constexpr ImU32 k_cheap       = IM_COL32( 95, 205, 125, 255);
constexpr ImU32 k_dear        = IM_COL32(235, 115,  80, 255);
constexpr ImU32 k_par         = IM_COL32(205, 205, 215, 255);
constexpr ImU32 k_hot         = IM_COL32(220,  70,  55, 255); ///< The Scarcity lens's hot hue, as on the Planetary rung.
constexpr ImU32 k_met         = IM_COL32(125, 175, 145, 200);
constexpr ImU32 k_covered     = IM_COL32( 90, 225, 150, 255);
constexpr ImU32 k_covered_glow= IM_COL32( 90, 225, 150,  55);
constexpr ImU32 k_uncovered   = IM_COL32(180,  95,  85, 170);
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
}

/// One body's markets, read for one good.
struct body_read
{
    int   markets   = 0;     ///< Markets on the body trading the good (base price > 0).
    float lo        = 0.0f;  ///< Lowest resolved price among them.
    float hi        = 0.0f;  ///< Highest.
    float ratio_sum = 0.0f;  ///< Sum of price / base price, for the cheap / dear read.
    float shortfall = 0.0f;  ///< Sum of max(0, demand - supply) over them.
};

std::map<entity_id, body_read> read_bodies(const world& w, resource_type good)
{
    std::map<entity_id, body_read> out;
    const std::size_t g = static_cast<std::size_t>(good);
    if (g >= resource_count)
        return out;
    for (const auto& [mid, m] : w.markets)
    {
        if (m.body == null_entity || m.base_price[g] <= 0.0f)
            continue;
        body_read& b = out[m.body];
        const float p = m.price[g];
        b.lo = b.markets == 0 ? p : std::min(b.lo, p);
        b.hi = b.markets == 0 ? p : std::max(b.hi, p);
        b.ratio_sum += p / m.base_price[g];
        b.shortfall += std::max(0.0f, m.demand[g] - m.supply[g]);
        ++b.markets;
    }
    return out;
}

const char* good_abbrev(resource_type r)
{
    return presentation_of(r).abbrev;
}

// --- Market -------------------------------------------------------------------

int draw_market(ImDrawList* dl, const world& w, const ui_state& state, canvas_level rung,
                const std::vector<space_lens_body>& bodies, ImVec2 origin, ImVec2 size)
{
    const resource_type good = state.lens_resource;
    const auto reads = read_bodies(w, good);
    int marks = 0;
    for (const space_lens_body& b : bodies)
    {
        const auto it = reads.find(b.id);
        if (it == reads.end())
            continue;
        const body_read& r = it->second;
        const float ratio = r.ratio_sum / static_cast<float>(r.markets);
        const ImU32 c = ratio < 0.9f ? k_cheap : ratio > 1.1f ? k_dear : k_par;
        dl->AddCircle(b.pos, b.r + 4.0f, c, 0, 2.5f);
        char buf[64];
        if (r.markets > 1 && r.hi - r.lo >= 0.05f)
            std::snprintf(buf, sizeof buf, "%s %.1f-%.1f", good_abbrev(good), static_cast<double>(r.lo),
                          static_cast<double>(r.hi));
        else
            std::snprintf(buf, sizeof buf, "%s %.1f", good_abbrev(good), static_cast<double>(r.lo));
        draw_tag(dl, { b.pos.x + b.r + 8.0f, b.pos.y }, buf, c, k_text);
        ++marks;
    }
    // The Circumplanetary rung keeps its anchor's price strip at the left edge,
    // which carries its own heading; the caption would sit on it.
    if (rung == canvas_level::solar)
    {
        char line[96];
        if (marks == 0)
            std::snprintf(line, sizeof line, "No market on this view trades %s", resource_name(good));
        else
            std::snprintf(line, sizeof line, "%s on %d bod%s (green cheap, red dear)", resource_name(good),
                          marks, marks == 1 ? "y" : "ies");
        draw_caption(dl, origin, size, "Market prices", line);
    }
    return marks;
}

// --- Scarcity -----------------------------------------------------------------

int draw_scarcity(ImDrawList* dl, const world& w, const ui_state& state,
                  const std::vector<space_lens_body>& bodies, ImVec2 origin, ImVec2 size)
{
    const resource_type good = state.lens_resource;
    const auto reads = read_bodies(w, good);
    float worst = 0.0f;
    for (const space_lens_body& b : bodies)
        if (const auto it = reads.find(b.id); it != reads.end())
            worst = std::max(worst, it->second.shortfall);

    int marks = 0, short_n = 0;
    for (const space_lens_body& b : bodies)
    {
        const auto it = reads.find(b.id);
        if (it == reads.end())
            continue;
        const float sf = it->second.shortfall;
        char buf[64];
        if (sf > 0.0f && worst > 0.0f)
        {
            const float s = sf / worst;
            dl->AddCircleFilled(b.pos, b.r + 6.0f + 16.0f * s, with_alpha(k_hot, 45 + static_cast<int>(110.0f * s)));
            dl->AddCircle(b.pos, b.r + 6.0f + 16.0f * s, k_hot, 0, 2.0f);
            std::snprintf(buf, sizeof buf, "%s short %.1f", good_abbrev(good), static_cast<double>(sf));
            draw_tag(dl, { b.pos.x + b.r + 24.0f, b.pos.y }, buf, k_hot, k_text);
            ++short_n;
        }
        else
        {
            dl->AddCircle(b.pos, b.r + 5.0f, k_met, 0, 1.5f);
            std::snprintf(buf, sizeof buf, "%s met", good_abbrev(good));
            draw_tag(dl, { b.pos.x + b.r + 9.0f, b.pos.y }, buf, k_met, IM_COL32(190, 200, 195, 255));
        }
        ++marks;
    }
    char line[96];
    if (marks == 0)
        std::snprintf(line, sizeof line, "No market on this view trades %s", resource_name(good));
    else
        std::snprintf(line, sizeof line, "%s: %d of %d bod%s short", resource_name(good), short_n, marks,
                      marks == 1 ? "y" : "ies");
    draw_caption(dl, origin, size, "Market scarcity", line);
    return marks;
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
    const entity_id me = player_actor(w);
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

    char line[96];
    if (hauls == 0 && convoys == 0)
        std::snprintf(line, sizeof line, "No space convoys in flight");
    else if (rung == canvas_level::solar)
        std::snprintf(line, sizeof line, "%d space convoy%s, %d convoy%s between bodies", hauls,
                      hauls == 1 ? "" : "s", convoys, convoys == 1 ? "" : "s");
    else
        std::snprintf(line, sizeof line, "%d space convoy%s", hauls, hauls == 1 ? "" : "s");
    draw_caption(dl, origin, size, "Supply", line);
    return marks;
}

// --- Reach --------------------------------------------------------------------

int draw_reach(ImDrawList* dl, const world& w, canvas_level rung,
               const std::vector<space_lens_body>& bodies, const std::vector<circum_node_mark>& nodes,
               ImVec2 origin, ImVec2 size)
{
    const std::set<orbital_node> cover = space_coverage(w, player_actor(w));
    int marks = 0, lit = 0;
    char line[96];
    if (rung == canvas_level::circumplanetary)
    {
        for (const circum_node_mark& m : nodes)
        {
            const bool in = cover.count(m.node) > 0;
            if (m.ring_r > 0.0f)
            {
                if (in)
                {
                    dl->AddCircle(m.pos, m.ring_r, k_covered_glow, 0, 8.0f);
                    dl->AddCircle(m.pos, m.ring_r, k_covered, 0, 3.0f);
                }
                else
                    dl->AddCircle(m.pos, m.ring_r, k_uncovered, 0, 1.5f);
            }
            else if (in)
            {
                dl->AddCircleFilled(m.pos, 10.0f, k_covered_glow);
                dl->AddCircle(m.pos, 10.0f, k_covered, 0, 2.5f);
            }
            else
                dl->AddCircle(m.pos, 8.0f, k_uncovered, 0, 1.5f);
            lit += in ? 1 : 0;
            ++marks;
        }
        std::snprintf(line, sizeof line, "%d of %d nodes here in your reach", lit, marks);
    }
    else
    {
        std::map<entity_id, int> per_body;
        for (const orbital_node& n : cover)
            ++per_body[n.body];
        for (const space_lens_body& b : bodies)
        {
            const auto it = per_body.find(b.id);
            if (it == per_body.end())
                continue;
            dl->AddCircleFilled(b.pos, b.r + 9.0f, k_covered_glow);
            dl->AddCircle(b.pos, b.r + 9.0f, k_covered, 0, 2.5f);
            char buf[32];
            std::snprintf(buf, sizeof buf, "%d node%s", it->second, it->second == 1 ? "" : "s");
            draw_tag(dl, { b.pos.x + b.r + 13.0f, b.pos.y - b.r - 8.0f }, buf, k_covered, k_text);
            ++lit;
            ++marks;
        }
        std::snprintf(line, sizeof line, "%d bod%s in your reach, %d node%s", lit, lit == 1 ? "y" : "ies",
                      static_cast<int>(cover.size()), cover.size() == 1 ? "" : "s");
    }
    draw_caption(dl, origin, size, "Reach (comms coverage)", line);
    return marks;
}

// --- Supply routes ------------------------------------------------------------

int draw_supply_routes(ImDrawList* dl, const world& w, const std::vector<space_lens_body>& bodies,
                       ImVec2 origin, ImVec2 size)
{
    const entity_id me = player_actor(w);
    int marks = 0;
    for (const auto& r : w.trade_routes)
    {
        if (r.corp != me && r.corp != w.player_entity)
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
        ++marks;
    }
    char line[96];
    if (marks == 0)
        std::snprintf(line, sizeof line, "No standing lanes between bodies yet");
    else
        std::snprintf(line, sizeof line, "%d standing lane%s, weighted by convoys", marks, marks == 1 ? "" : "s");
    draw_caption(dl, origin, size, "Supply routes", line);
    return marks;
}

} // namespace

bool space_lens_on_rung(overlay_mode m, canvas_level rung)
{
    switch (rung)
    {
        case canvas_level::circumplanetary:
            return m == overlay_mode::market || m == overlay_mode::scarcity || m == overlay_mode::supply
                || m == overlay_mode::reach;
        case canvas_level::solar:
            return m == overlay_mode::market || m == overlay_mode::scarcity || m == overlay_mode::supply
                || m == overlay_mode::reach || m == overlay_mode::supply_routes;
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
    if (!space_lens_on_rung(state.overlay, rung))
        return 0;
    switch (state.overlay)
    {
        case overlay_mode::market:        return draw_market(dl, w, state, rung, bodies, origin, size);
        case overlay_mode::scarcity:      return draw_scarcity(dl, w, state, bodies, origin, size);
        case overlay_mode::supply:        return draw_supply(dl, w, rung, bodies, nodes, fleets, origin, size);
        case overlay_mode::reach:         return draw_reach(dl, w, rung, bodies, nodes, origin, size);
        case overlay_mode::supply_routes: return draw_supply_routes(dl, w, bodies, origin, size);
        default:                          return 0;
    }
}

} // namespace ui
