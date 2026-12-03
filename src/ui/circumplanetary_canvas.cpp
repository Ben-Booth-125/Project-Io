#include "circumplanetary_canvas.hpp"

#include "circum_assets.hpp"
#include "circum_nodes.hpp"
#include "circum_units.hpp" // BL-1609: fleets, debris
#include "pinned_panel.hpp"   // is_pinned: a pinned body keeps the pinned ring
#include "foldout_column.hpp" // selection_band_height: the bottom strip a diamond keeps clear of
#include "highlight.hpp"
#include "nav_pane.hpp"
#include "presentation.hpp"
#include "space_lenses.hpp" // BL-1796: the space rungs' lens answers
#include "space_camera.hpp" // BL-1809: the one camera
#include "space_globe.hpp"  // BL-1809: bodies drawn rendered

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

namespace ui {

namespace {

/// Visual appearance of a body, before the per-canvas scale factor. Mirrors the
/// solar canvas styles so a body reads the same across rungs.
struct body_style
{
    float base_radius;
    ImU32 colour;
};

body_style style_for(body_type t)
{
    switch (t)
    {
        case body_type::planet:   return { 7.0f, IM_COL32( 80, 120, 180, 255) };
        case body_type::moon:     return { 5.0f, IM_COL32(148, 145, 140, 255) };
        case body_type::asteroid: return { 4.0f, IM_COL32(140, 110,  80, 255) };
        case body_type::station:  return { 4.0f, IM_COL32( 80, 180, 160, 255) };
        case body_type::star:     return { 18.0f, IM_COL32(255, 220,  80, 255) };
        // BL-1822: the giants draw larger than a planet; orbit-only, no ground.
        case body_type::gas_giant: return { 11.0f, IM_COL32(196, 160, 112, 255) };
        case body_type::ice_giant: return { 10.0f, IM_COL32(120, 176, 200, 255) };
        default:                  return { 4.0f, IM_COL32(200, 200, 200, 255) };
    }
}

/// Market lens, Circumplanetary rung (LENSES.md § Market lens): a compact good→price
/// strip for the anchor body's per-body market, the lens-selected good highlighted.
/// Lists every traded good (non-zero base price) with its resolved price; top-left,
/// pure ImDrawList. No-op when the anchor has no market or no traded goods.
void draw_market_price_strip(ImDrawList* dl, const world& w, entity_id anchor,
                             const ui_state& state, ImVec2 origin, ImVec2 size)
{
    const market_component* mk = nullptr;
    for (const auto& [mid, m] : w.markets)
        if (m.body == anchor) { mk = &m; break; }
    if (!mk)
        return;

    std::vector<std::pair<resource_type, float>> rows;
    for (std::size_t i = 0; i < resource_count; ++i)
        if (mk->base_price[i] > 0.0f)
            rows.push_back({ static_cast<resource_type>(i), mk->price[i] });
    if (rows.empty())
        return;

    const float pad    = 8.0f;
    const float line_h = ImGui::GetTextLineHeight();
    const float box_w  = 152.0f;
    const float body_h = pad + line_h + 3.0f +
                         static_cast<float>(rows.size()) * (line_h + 2.0f) + pad;
    // Left edge inset past the nav rail, vertically centred — clear of the Selection
    // panel (top-left), the header (top-centre), and the comms log/minimap (right).
    const ImVec2 p0 = { origin.x + nav_pane_width + pad,
                        origin.y + std::max(pad, (size.y - body_h) * 0.5f) };
    const ImVec2 p1 = { p0.x + box_w, p0.y + body_h };
    dl->AddRectFilled(p0, p1, IM_COL32(18, 18, 24, 210), 4.0f);
    dl->AddRect      (p0, p1, IM_COL32(80, 80, 90, 255), 4.0f);

    const float x = p0.x + pad;
    float       y = p0.y + pad * 0.5f;
    dl->AddText({x, y}, IM_COL32(235, 235, 235, 255), "Market prices"); // fit-exempt: on-canvas label; panel/box sized from measured entries
    y += line_h + 3.0f;

    for (const auto& [r, price] : rows)
    {
        const bool sel = (r == state.lens_resource);
        if (sel)
            dl->AddRectFilled({p0.x + 2.0f, y}, {p1.x - 2.0f, y + line_h}, IM_COL32(60, 70, 90, 255));
        dl->AddRectFilled({x, y + 3.0f}, {x + 8.0f, y + 11.0f}, presentation_of(r).colour);
        dl->AddText({x + 12.0f, y}, sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(210, 210, 215, 255), // fit-exempt: on-canvas label; panel/box sized from measured entries
                    presentation_of(r).abbrev);
        char pbuf[32];
        std::snprintf(pbuf, sizeof(pbuf), "%.1f", static_cast<double>(price));
        const ImVec2 pts = ImGui::CalcTextSize(pbuf);
        dl->AddText({p1.x - pad - pts.x, y}, // fit-exempt: on-canvas label; panel/box sized from measured entries
                    sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 185, 195, 255), pbuf);
        y += line_h + 2.0f;
    }
}

} // namespace

entity_id circumplanetary_anchor(const world& w, entity_id active_body)
{
    auto it = w.bodies.find(active_body);
    if (it == w.bodies.end())
        return null_entity;

    // A moon's local view centres on its parent planet; anything orbiting the
    // star directly is its own anchor.
    const body_component& b = it->second;
    if (b.parent != null_entity && w.bodies.count(b.parent))
        return b.parent;
    return active_body;
}

void draw_circumplanetary_canvas(const world& w, ui_state& state, ImVec2 origin, ImVec2 size, bool input_enabled, bool is_minimap)
{
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Background fill — a touch warmer than the solar canvas.
    dl->AddRectFilled(origin, origin + size, IM_COL32(10, 12, 22, 255));

    const ImVec2 centre  = origin + size * 0.5f;
    const float  min_dim = std::min(size.x, size.y);

    const float element_scale = min_dim / 720.0f;
    const bool  draw_labels    = min_dim > 320.0f;

    const entity_id anchor = circumplanetary_anchor(w, state.active_body);
    if (anchor == null_entity)
    {
        if (draw_labels)
        {
            const char* msg = "No body selected";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(origin + (size - ts) * 0.5f, IM_COL32(150, 150, 150, 255), msg); // fit-exempt: on-canvas label; panel/box sized from measured entries
        }
        if (input_enabled && is_minimap && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            state.primary_level = canvas_level::circumplanetary;
        return;
    }

    // Moons of the anchor, in a stable id order for deterministic overlap.
    std::vector<entity_id> moons;
    for (const auto& [id, body] : w.bodies)
        if (body.parent == anchor)
            moons.push_back(id);
    std::sort(moons.begin(), moons.end());

    // Fit the outermost moon orbit with a margin. A moonless anchor still has a
    // valid (empty) local view; the floor keeps the scale finite.
    float max_moon_au = 0.0f;
    for (entity_id id : moons)
        max_moon_au = std::max(max_moon_au, w.bodies.at(id).orbital_radius_au);
    if (max_moon_au <= 0.0f)
        max_moon_au = 0.5f;
    const float scale = (min_dim * 0.40f) / max_moon_au;

    // Zoom bounds shared by the scale/zoom slider and the scroll-wheel handler.
    // The deepest zoom is capped so the most zoomed-in framing spans ~0.3 AU
    // across: at zoom z the visible half-extent is max_moon_au / z AU, so the full
    // visible width is 2 * max_moon_au / z; setting that to 0.3 AU gives
    // z = max_moon_au / 0.15. Derived from the per-anchor scale rather than a flat
    // constant so the cap tracks each anchor's local extent. A moonless anchor
    // uses the 0.5 AU floor above, giving a finite (~3.3) cap.
    constexpr float zoom_min = 0.2f;
    const float     zoom_max = max_moon_au / 0.15f;

    // View transform — pan/zoom only when primary; the minimap shows the default
    // framing. Element sizes do not scale with zoom.
    const bool   apply_view  = !is_minimap;
    const float  zoom        = apply_view ? std::max(0.05f, state.circum_zoom) : 1.0f;
    const ImVec2 view_origin = apply_view
        ? ImVec2{ centre.x + state.circum_pan_x, centre.y + state.circum_pan_y }
        : centre;
    auto to_screen = [&](ImVec2 wp) -> ImVec2 {
        return { view_origin.x + wp.x * zoom, view_origin.y + wp.y * zoom };
    };

    // World-space position of a body in the local view. The anchor sits at the
    // centre; moons orbit it. y is negated so angle 0 points right (CCW), as on
    // the solar canvas.
    auto local_pos = [&](entity_id id, bool is_anchor) -> ImVec2 {
        if (is_anchor)
            return {0.0f, 0.0f};
        const body_component& b = w.bodies.at(id);
        return {
             std::cos(b.orbital_angle_rad) * b.orbital_radius_au * scale,
            -std::sin(b.orbital_angle_rad) * b.orbital_radius_au * scale,
        };
    };

    // BL-1809 (space views depth): THE ONE CAMERA. Everything below is laid out on the
    // flat plane `to_screen` maps to, then drawn and picked through this camera, its tilt
    // following zoom. The minimap inset looks straight down.
    const space_camera cam = make_space_camera(origin, size, zoom, !apply_view);
    // A rendered body grows a little as the view closes on it (the square root of the
    // zoom, up to 2.5x), so the closest zooms show a world, not a dot.
    const float grow = apply_view ? std::clamp(std::sqrt(zoom), 1.0f, 2.5f) : 1.0f;

    auto body_radius = [&](entity_id id, bool is_anchor) -> float {
        const body_style s = style_for(w.bodies.at(id).type);
        // The anchor is enlarged so the local view reads as "zoomed in".
        const float mult  = is_anchor ? 2.0f : 1.0f;
        const float floor = is_anchor ? 6.0f : 2.0f;
        return std::max(floor, s.base_radius * element_scale * mult) * grow;
    };
    // A body's flat point, its screen point through the camera, and its drawn radius there.
    auto flat_of = [&](entity_id id, bool is_anchor) -> ImVec2 { return to_screen(local_pos(id, is_anchor)); };
    auto screen_of = [&](entity_id id, bool is_anchor) -> ImVec2 { return cam.to_screen(flat_of(id, is_anchor)); };
    auto drawn_radius = [&](entity_id id, bool is_anchor) -> float {
        return body_radius(id, is_anchor) * cam.scale_at(flat_of(id, is_anchor));
    };

    const ImVec2 mouse = state.mouse.active
                         ? ImVec2{state.mouse.x, state.mouse.y}
                         : ImVec2{-1.0f, -1.0f};

    // Orbital nodes (CIRCUMPLANETARY.md § Orbital nodes and what sits at them):
    // laid out from the live angles, on the moons' own visible-offset frame.
    // Primary view only — the minimap is too small for a legible pip row.
    std::vector<circum_node_mark>  node_marks;
    std::vector<circum_asset_mark> asset_marks;
    std::vector<circum_transit_mark> transit_marks; // BL-1614
    std::vector<circum_fleet_mark>   fleet_marks;   // BL-1609
    std::vector<circum_debris_mark>  debris_marks;  // BL-1609
    if (apply_view)
    {
        std::vector<float> radii;
        radii.reserve(moons.size() + 1);
        radii.push_back(body_radius(anchor, true));
        for (entity_id id : moons)
            radii.push_back(body_radius(id, false));
        // Diamonds keep above the bottom strip (the Selection band) with room
        // for a row of assets under them.
        circum_frame f{view_origin, zoom, scale};
        f.safe_bottom = origin.y + size.y - selection_band_height(size.x, size.y) - 28.0f;
        // BL-1795 (space assets orbit): satellites, stations and idle fleets ride
        // their node's orbit at a phase that is a pure function of the sim date:
        // the world's day tick, plus the fraction of today the continuous sim clock
        // has run (the app mirrors both each frame; a harness that steps days moves
        // the tick alone, and its clock reads no fraction). No frame-time state.
        const double day  = static_cast<double>(w.current_day_tick);
        const double frac = state.sim_now_days - day;
        f.days = day + ((frac >= 0.0 && frac <= 1.0) ? frac : 0.0);
        node_marks  = layout_circum_nodes(w, anchor, moons, radii, f);
        asset_marks = layout_circum_assets(w, node_marks);
        transit_marks = layout_circum_transits(w, node_marks, asset_marks);
        // BL-1609: fleets at and between the nodes, and the debris beside them.
        fleet_marks  = layout_circum_fleets(w, node_marks);
        debris_marks = layout_circum_debris(w, node_marks);

        // BL-1809: everything was laid out on the flat plane (orbit points are plane
        // maths); now through the camera, so what is drawn and pressed below agree.
        project_circum_nodes(node_marks, cam);
        for (circum_asset_mark& m : asset_marks)
            m.pos = cam.to_screen(m.pos);
        for (circum_transit_mark& s : transit_marks)
        {
            s.from   = cam.to_screen(s.from);
            s.to     = cam.to_screen(s.to);
            s.marker = cam.to_screen(s.marker);
        }
        for (circum_fleet_mark& fm : fleet_marks)
        {
            fm.pos  = cam.to_screen(fm.pos);
            fm.from = cam.to_screen(fm.from);
            fm.to   = cam.to_screen(fm.to);
        }
        for (circum_debris_mark& d : debris_marks)
            d.pos = cam.to_screen(d.pos);

        state.circum_nodes_drawn.clear();
        for (const circum_node_mark& m : node_marks)
        {
            const ImVec2 foot = circum_node_foot(m, &cam);
            const ImVec2 head = m.flat_ring_r > 0.0f
                                    ? cam.to_screen({ m.flat_pos.x, m.flat_pos.y - m.flat_ring_r })
                                    : m.pos;
            state.circum_nodes_drawn.push_back({ orbital_node_display_name(w, m.node), m.pos.x,
                                                 m.pos.y, m.ring_r, m.capacity,
                                                 m.capacity - m.held, m.clamped, foot.x, foot.y,
                                                 head.x, head.y });
        }
        state.circum_assets_drawn.clear();
        for (const circum_asset_mark& m : asset_marks)
            state.circum_assets_drawn.push_back({ m.id, m.owner, m.station, m.in_transit,
                                                  m.pos.x, m.pos.y, m.r,
                                                  orbital_node_display_name(
                                                      w, node_marks[static_cast<std::size_t>(m.node_index)].node),
                                                  m.storm });
        state.circum_transits_drawn.clear();
        for (const circum_transit_mark& s : transit_marks)
            state.circum_transits_drawn.push_back({ s.id, s.from.x, s.from.y, s.to.x, s.to.y, s.share });
        state.circum_fleets_drawn.clear();
        for (const circum_fleet_mark& f : fleet_marks)
            state.circum_fleets_drawn.push_back({ f.lead, f.owner, f.hull, f.count, f.in_transit,
                                                  f.pos.x, f.pos.y, f.r, f.node, f.share });
        state.circum_debris_drawn.clear();
        for (const circum_debris_mark& d : debris_marks)
            state.circum_debris_drawn.push_back({ orbital_node_display_name(w, d.node), d.level, d.pos.x, d.pos.y });
        state.circum_node_hovered.clear();
        state.circum_asset_hovered = null_entity;
        state.circum_fleet_hovered = null_entity;
    }

    // BL-1609: a fleet under the pointer wins over everything: it draws on top.
    int hovered_fleet = -1;
    if (input_enabled && !fleet_marks.empty())
        hovered_fleet = hit_circum_fleet(fleet_marks, mouse);
    const entity_id hovered_fleet_id =
        hovered_fleet >= 0 ? fleet_marks[static_cast<std::size_t>(hovered_fleet)].lead : null_entity;

    // A satellite or station under the pointer wins over a body and a node: it
    // draws on top of both.
    int hovered_asset = -1;
    if (input_enabled && !asset_marks.empty() && hovered_fleet < 0)
        hovered_asset = hit_circum_asset(asset_marks, mouse);
    const entity_id hovered_asset_id =
        hovered_asset >= 0 ? asset_marks[static_cast<std::size_t>(hovered_asset)].id : null_entity;

    // Moon orbital rings, centred on the anchor.
    for (entity_id id : moons)
    {
        const float r = w.bodies.at(id).orbital_radius_au * scale * zoom;
        draw_space_ring(dl, cam, to_screen({0.0f, 0.0f}), r, IM_COL32(38, 42, 52, 255), 1.0f);
    }
    // Low and high orbit rings: under the bodies.
    draw_circum_node_rings(dl, node_marks, &cam);

    // Draw the anchor first, then the moons on top. Each entry is (id, is_anchor).
    std::vector<std::pair<entity_id, bool>> draw_list;
    draw_list.reserve(moons.size() + 1);
    draw_list.push_back({anchor, true});
    for (entity_id id : moons)
        draw_list.push_back({id, false});

    // Resolve the single hovered body up front so a moon overlapping the anchor
    // settles on one stable choice rather than both drawing a ring (see the
    // highlight tie convention in highlight.hpp). Nearest centre to the cursor
    // wins; the strict `<` keeps an exact tie on the first entry (the anchor).
    entity_id hovered_body = null_entity;
    if (input_enabled && hovered_asset < 0 && hovered_fleet < 0)
    {
        float best_d2 = std::numeric_limits<float>::max();
        for (const auto& [id, is_anchor] : draw_list)
        {
            const float  radius = drawn_radius(id, is_anchor);
            const ImVec2 pos    = screen_of(id, is_anchor);
            const float  dx = mouse.x - pos.x;
            const float  dy = mouse.y - pos.y;
            const float  d2 = dx * dx + dy * dy;
            const float  hit = radius + 3.0f;
            if (d2 <= hit * hit && d2 < best_d2)
            {
                best_d2 = d2;
                hovered_body = id;
            }
        }
    }

    // BL-1809: the bodies drawn rendered - a lit globe each, turning once a game day, its
    // brightness the player's prospected share (space_globe.hpp) - farthest first, so a moon
    // passing in front of the anchor covers it. The light comes from the star.
    globe_look look;
    {
        const double day  = static_cast<double>(w.current_day_tick);
        const double frac = state.sim_now_days - day;
        look.days = day + ((frac >= 0.0 && frac <= 1.0) ? frac : 0.0);
        const body_component& ab = w.bodies.at(anchor);
        look.light_x = -std::cos(ab.orbital_angle_rad);
        look.light_y =  std::sin(ab.orbital_angle_rad);
        if (ab.type == body_type::star || ab.orbital_radius_au <= 0.0f)
            look.light_x = look.light_y = 0.0f;
        look.tilt = cam.tilt;
    }
    std::vector<std::pair<entity_id, bool>> depth_order = draw_list;
    std::stable_sort(depth_order.begin(), depth_order.end(), [&](const auto& a, const auto& b) {
        return screen_of(a.first, a.second).y < screen_of(b.first, b.second).y;
    });
    if (apply_view)
    {
        state.circum_view_drawn = {};
        state.circum_view_drawn.drawn    = true;
        state.circum_view_drawn.zoom     = zoom;
        state.circum_view_drawn.tilt_deg = cam.tilt_deg();
        state.circum_view_drawn.cx       = cam.pivot.x;
        state.circum_view_drawn.cy       = cam.pivot.y;
        state.circum_view_drawn.min_dim  = min_dim;
    }

    for (const auto& [id, is_anchor] : depth_order)
    {
        const body_component& body = w.bodies.at(id);
        const float      radius = drawn_radius(id, is_anchor);
        const ImVec2     pos    = screen_of(id, is_anchor);

        const bool this_hovered = (id == hovered_body);

        look.brightness = body_prospect_brightness(w, id);
        draw_space_globe(dl, w, id, pos, radius, look);
        if (apply_view)
            state.circum_view_drawn.bodies.push_back({ id, body.name, pos.x, pos.y, radius,
                                                       body_prospected_share(w, id), look.brightness });

        // Shared selection / hover / pinned ring (pinned: the watch list, BL-1603).
        draw_body_highlight(dl, pos, radius,
            resolve_highlight(id == state.selected_entity, this_hovered, is_pinned(state, id)));
    }

    // Diamonds and slot pips: over the rings and bodies, under the labels.
    draw_circum_node_marks(dl, node_marks);
    // BL-1614: transit segments, under the asset marks (the ghost caps the run).
    draw_circum_transits(dl, transit_marks);
    // BL-1609: debris beside its nodes, under the assets.
    draw_circum_debris(dl, debris_marks);
    // Satellites and stations at their nodes: over the node marks.
    draw_circum_assets(dl, asset_marks, hovered_asset_id, state.selected_entity);
    // BL-1796 (space lenses rework): the active lens's answer on this rung, over
    // the bodies and node marks, under the fleets. Primary view only.
    if (apply_view)
    {
        std::vector<space_lens_body> lens_bodies;
        lens_bodies.reserve(draw_list.size());
        for (const auto& [id, is_anchor] : draw_list)
            lens_bodies.push_back({ id, screen_of(id, is_anchor), drawn_radius(id, is_anchor) });
        state.space_lens_marks = draw_space_lens(dl, w, state, canvas_level::circumplanetary, lens_bodies,
                                                 node_marks, fleet_marks, origin, size);
    }
    // BL-1609: fleets and their transit segments, over everything at a node.
    draw_circum_fleets(dl, fleet_marks, hovered_fleet_id, state.selected_entity);

    if (draw_labels)
    {
        for (const auto& [id, is_anchor] : draw_list)
        {
            const body_component& body = w.bodies.at(id);
            const float  radius = drawn_radius(id, is_anchor);
            const ImVec2 pos    = screen_of(id, is_anchor);
            const ImVec2 ts = ImGui::CalcTextSize(body.name.c_str());
            dl->AddText({pos.x - ts.x * 0.5f, pos.y + radius + 2.0f}, // fit-exempt: on-canvas label; panel/box sized from measured entries
                        IM_COL32(255, 255, 255, 255), body.name.c_str());
        }
    }

    // Market lens: the per-body price strip for the anchor's market (top-left).
    // Primary view only — the minimap is too small for a legible strip.
    if (apply_view && state.overlay == overlay_mode::market)
        draw_market_price_strip(dl, w, anchor, state, origin, size);

    // Supply lens: draw a convoy count badge next to each body's label.
    // w.convoys is populated by dispatch_convoys (supply_system.cpp) each tick.
    // Primary view only — the minimap is too small.
    if (apply_view && state.overlay == overlay_mode::supply)
    {
        constexpr ImU32 badge_col  = IM_COL32(80, 200, 255, 200);
        constexpr ImU32 badge_bg   = IM_COL32(18, 18, 24, 200);
        for (const auto& [id, is_anchor_body] : draw_list)
        {
            // Count convoys whose source or destination body matches this body.
            int count = 0;
            for (const auto& cv : w.convoys)
            {
                entity_id src_body = null_entity;
                entity_id dst_body = null_entity;
                const auto smk = w.markets.find(cv.source_market);
                const auto dmk = w.markets.find(cv.dest_market);
                if (smk != w.markets.end()) src_body = smk->second.body;
                if (dmk != w.markets.end()) dst_body = dmk->second.body;
                if (src_body == id || dst_body == id)
                    ++count;
            }
            if (count == 0)
                continue;

            const float  radius = drawn_radius(id, is_anchor_body);
            const ImVec2 pos    = screen_of(id, is_anchor_body);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%d", count);
            const ImVec2 ts  = ImGui::CalcTextSize(buf);
            const ImVec2 bp  = { pos.x + radius + 4.0f, pos.y - ts.y * 0.5f };
            dl->AddRectFilled({ bp.x - 2.0f, bp.y - 1.0f },
                              { bp.x + ts.x + 2.0f, bp.y + ts.y + 1.0f },
                              badge_bg, 2.0f);
            dl->AddText(bp, badge_col, buf); // fit-exempt: on-canvas label; panel/box sized from measured entries
        }
    }

    if (!input_enabled)
        return;

    if (hovered_body != null_entity)
    {
        const body_component& body = w.bodies.at(hovered_body);
        ImGui::SetTooltip("%s \xc2\xb7 %s\n%.2f AU",
            body.name.c_str(), body_type_name(body.type), body.orbital_radius_au);
    }

    if (hovered_fleet_id != null_entity)
    {
        state.circum_fleet_hovered = hovered_fleet_id;
        draw_circum_fleet_card(w, hovered_fleet_id, mouse);
    }
    // A node answers hover only where no body does: body hover and selection win.
    if (hovered_asset_id != null_entity)
    {
        state.circum_asset_hovered = hovered_asset_id;
        draw_circum_asset_card(w, hovered_asset_id, mouse);
    }

    int hovered_node = -1;
    if (hovered_body == null_entity && hovered_asset < 0 && hovered_fleet < 0 && !node_marks.empty())
        hovered_node = hit_circum_node(node_marks, mouse, &cam);
    if (hovered_node >= 0)
    {
        const circum_node_mark& m = node_marks[static_cast<std::size_t>(hovered_node)];
        state.circum_node_hovered = orbital_node_display_name(w, m.node);
        draw_circum_node_card(w, m, mouse);
    }

    // Click handling. Single-click selects (no view change); double-click
    // navigates (descend to the body's surface). On the minimap a single click
    // ascends. See SELECTION.md / CANVASES.md.
    if (is_minimap)
    {
        // Circumplanetary is the minimap (Planetary is primary): ascend.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            state.primary_level = canvas_level::circumplanetary;
    }
    else
    {
        // A node is not a selectable entity: a press on one changes nothing.
        // A satellite or station is: a press selects it (SELECTION.md).
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered_fleet_id != null_entity)
        {
            state.selected_entity = hovered_fleet_id; // BL-1609: the fleet's lead unit
        }
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered_asset_id != null_entity)
        {
            state.selected_entity = hovered_asset_id;
        }
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hovered_node < 0)
        {
            state.selected_entity = hovered_body;
        }

        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
            hovered_body != null_entity &&
            !body_type_is_giant(w.bodies.at(hovered_body).type)) // BL-1822: no ground to open
        {
            // Descend: open the clicked body's surface.
            state.active_body   = hovered_body;
            state.primary_level = canvas_level::planetary;
        }

        // BL-1813: a right-click on a node (or a body: its low orbit, a Lander's
        // surface) sends the selected own ships there, as the card's list does.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            if (hovered_node >= 0)
                space_right_click_move(w, state, node_marks[static_cast<std::size_t>(hovered_node)].node, mouse);
            else if (hovered_body != null_entity)
                space_right_click_move(w, state, space_right_click_body_node(w, state, hovered_body), mouse);
        }
        draw_space_right_click_refusal(state, mouse);
    }

    // Pan and zoom — primary view only.
    if (apply_view)
    {
        ImGuiIO& io = ImGui::GetIO();

        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
        {
            // BL-1809: the drag moves the plane under the cursor with it, through the camera.
            ImVec2 a, b;
            const ImVec2 prev = { mouse.x - io.MouseDelta.x, mouse.y - io.MouseDelta.y };
            if (cam.unproject(mouse, a) && cam.unproject(prev, b))
            {
                state.circum_pan_x += a.x - b.x;
                state.circum_pan_y += a.y - b.y;
            }
        }

        if (io.MouseWheel != 0.0f)
        {
            const float new_zoom = std::clamp(zoom * std::pow(1.1f, io.MouseWheel), zoom_min, zoom_max);
            // World point under the cursor, kept under it across the zoom change - and
            // across the tilt the new zoom brings (the camera does not depend on the pan).
            ImVec2 flat_now;
            if (!cam.unproject(mouse, flat_now))
                flat_now = mouse;
            const ImVec2 wp = { (flat_now.x - view_origin.x) / zoom,
                                (flat_now.y - view_origin.y) / zoom };
            const space_camera next = make_space_camera(origin, size, new_zoom, false);
            ImVec2 flat_next;
            if (!next.unproject(mouse, flat_next))
                flat_next = flat_now;
            state.circum_pan_x = flat_next.x - wp.x * new_zoom - centre.x;
            state.circum_pan_y = flat_next.y - wp.y * new_zoom - centre.y;
            state.circum_zoom  = new_zoom;
        }
    }
}

} // namespace ui
