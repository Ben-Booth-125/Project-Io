#include "solar_system_canvas.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "circum_units.hpp" // BL-1609: the fleet marks
#include "highlight.hpp"
#include "icons.hpp"
#include "presentation.hpp"
#include "space_lenses.hpp" // BL-1796: the space rungs' lens answers
#include "space_camera.hpp" // BL-1809: the one camera
#include "space_globe.hpp"  // BL-1809: bodies drawn rendered

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <random>
#include <vector>

namespace ui {

namespace {

/// Visual appearance of a body, before applying the per-canvas scale factor.
struct body_style
{
    float base_radius; ///< Radius in pixels at full canvas size.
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
        case body_type::star:     return { 18.0f, IM_COL32(255, 220,  80, 255) }; // 1.5x the planet reference
        // BL-1822: the giants draw larger than a planet; orbit-only, no ground.
        case body_type::gas_giant: return { 11.0f, IM_COL32(196, 160, 112, 255) };
        case body_type::ice_giant: return { 10.0f, IM_COL32(120, 176, 200, 255) };
        default:                  return { 4.0f, IM_COL32(200, 200, 200, 255) };
    }
}

} // namespace

void draw_solar_system_canvas(const world& w, ui_state& state, ImVec2 origin, ImVec2 size, bool input_enabled, bool is_minimap)
{
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Background fill.
    dl->AddRectFilled(origin, origin + size, IM_COL32(8, 10, 20, 255));

    const ImVec2 centre = origin + size * 0.5f;
    const float  min_dim = std::min(size.x, size.y);

    // Element sizes scale with the region so the same code reads well at both
    // primary and minimap dimensions. 720 is the nominal full-canvas short edge.
    const float element_scale = min_dim / 720.0f;
    const bool  draw_labels    = min_dim > 320.0f; // suppress label clutter on the minimap

    // Find the outermost orbit so all bodies fit with a margin. The asteroid
    // belt's outer edge is included so the whole band fits the auto-fit framing.
    float max_radius_au = 0.0f;
    for (const auto& [id, body] : w.bodies)
        max_radius_au = std::max(max_radius_au, body.orbital_radius_au);
    if (w.belt.present())
        max_radius_au = std::max(max_radius_au, w.belt.outer_radius_au);
    if (max_radius_au <= 0.0f)
        max_radius_au = 1.0f; // guard against an empty or degenerate world

    // AU-to-pixel scale for the auto-fit framing (zoom 1). The view transform
    // below applies pan and zoom on top of this.
    const float scale = (min_dim * 0.45f) / max_radius_au;

    // Zoom bounds for the scroll-wheel handler. The minimum frames at most 50 AU.
    // BL-1823 (space zoom closer; Ben, 2026-12-03): the maximum frames 0.1 AU across
    // the short edge (at least the old 20x), and past CLOSE (1 AU across) a body grows
    // with the square root of the zoom over close, up to 3x (space_camera.hpp).
    const float zoom_min   = std::max(0.2f, max_radius_au / 50.0f);
    const float zoom_max   = solar_zoom_max(max_radius_au);
    const float close_zoom = solar_close_zoom(max_radius_au);

    // --- View transform: pan and zoom -------------------------------------
    // Applied only when this canvas is the primary view; the minimap always
    // shows the default auto-fit framing. Positions scale with zoom; element
    // sizes (body/star radii, labels, outlines) do not — bodies keep the same
    // pixel footprint as the player zooms. `world` coordinates are AU-pixels
    // relative to the system centre at zoom 1; `to_screen` maps them to pixels.
    const bool   apply_view  = !is_minimap;
    const float  zoom        = apply_view ? std::max(0.05f, state.solar_zoom) : 1.0f;
    const ImVec2 view_origin = apply_view
        ? ImVec2{ centre.x + state.solar_pan_x, centre.y + state.solar_pan_y }
        : centre;
    auto to_screen = [&](ImVec2 wp) -> ImVec2 {
        return { view_origin.x + wp.x * zoom, view_origin.y + wp.y * zoom };
    };

    // Resolve a body's position in world (AU-pixel) space, before the view
    // transform. A body orbits the system centre unless it has a parent, in
    // which case it orbits the parent's position — so moons track their planet
    // as the planet sweeps its own orbit. Recurses one level for the prototype
    // (moon -> planet); deeper chains resolve too. y is negated so angle 0
    // points right and angle increases CCW.
    auto body_world = [&](entity_id id, auto&& self) -> ImVec2 {
        const body_component& b = w.bodies.at(id);
        const ImVec2 anchor = (b.parent != null_entity && w.bodies.count(b.parent))
                            ? self(b.parent, self)
                            : ImVec2{0.0f, 0.0f};
        return {
            anchor.x + std::cos(b.orbital_angle_rad) * b.orbital_radius_au * scale,
            anchor.y - std::sin(b.orbital_angle_rad) * b.orbital_radius_au * scale,
        };
    };

    // BL-1809 (space views depth): THE ONE CAMERA. The layout above is the flat orbital
    // plane; every position is drawn and picked through this camera, its tilt following
    // zoom. The minimap inset looks straight down.
    const space_camera cam = make_space_camera(origin, size, zoom, !apply_view);
    auto flat_of   = [&](entity_id id) -> ImVec2 { return to_screen(body_world(id, body_world)); };
    auto screen_of = [&](entity_id id) -> ImVec2 { return cam.to_screen(flat_of(id)); };
    const float grow = apply_view ? std::clamp(std::sqrt(zoom / close_zoom), 1.0f, k_solar_grow_max) : 1.0f;
    auto drawn_r   = [&](entity_id id) -> float {
        const float base = std::max(2.0f, style_for(w.bodies.at(id).type).base_radius * element_scale);
        return base * grow * cam.scale_at(flat_of(id));
    };

    // Orbital rings first, so bodies and labels draw on top of them. Star-orbit
    // bodies ring the centre; moons ring their parent's current position. The
    // star itself has no orbit, so it contributes no ring.
    for (const auto& [id, body] : w.bodies)
    {
        if (body.orbital_radius_au <= 0.0f)
            continue;
        const ImVec2 ring_world_centre =
            (body.parent != null_entity && w.bodies.count(body.parent))
                ? body_world(body.parent, body_world)
                : ImVec2{0.0f, 0.0f};
        draw_space_ring(dl, cam, to_screen(ring_world_centre), body.orbital_radius_au * scale * zoom,
                        IM_COL32(38, 42, 52, 255), 1.0f);
    }

    // Asteroid belt — a thick, translucent textured band between two orbital
    // radii (not a body). Drawn over the orbital rings and under the bodies, so
    // the notable asteroids within it render on top of the band. The annulus is
    // approximated by a thick circle stroke; a deterministic scatter of dusty
    // specks gives it texture and holds still frame-to-frame (a fixed seed, with
    // positions in AU space so they pan and zoom with the view).
    if (w.belt.present())
    {
        const ImVec2 bc       = to_screen({0.0f, 0.0f}); // system centre
        const float  inner_px = w.belt.inner_radius_au * scale * zoom;
        const float  outer_px = w.belt.outer_radius_au * scale * zoom;
        // Translucent band fill: the annulus as quads on the plane, through the camera
        // (BL-1809), so it tilts with the orbits.
        {
            constexpr int n = 128;
            for (int i = 0; i < n; ++i)
            {
                const float a0 = 6.2831853f * static_cast<float>(i) / n;
                const float a1 = 6.2831853f * static_cast<float>(i + 1) / n;
                ImVec2 q[4];
                const ImVec2 fl[4] = { { bc.x + std::cos(a0) * inner_px, bc.y - std::sin(a0) * inner_px },
                                       { bc.x + std::cos(a0) * outer_px, bc.y - std::sin(a0) * outer_px },
                                       { bc.x + std::cos(a1) * outer_px, bc.y - std::sin(a1) * outer_px },
                                       { bc.x + std::cos(a1) * inner_px, bc.y - std::sin(a1) * inner_px } };
                bool ok = true;
                for (int k = 0; k < 4 && ok; ++k)
                    ok = cam.project(fl[k], q[k]);
                if (ok)
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], IM_COL32(150, 130, 95, 38));
            }
        }

        std::mt19937 rng(0xA57E0u);
        std::uniform_real_distribution<float> ang(0.0f, 6.2831853f);
        std::uniform_real_distribution<float> rad(w.belt.inner_radius_au, w.belt.outer_radius_au);
        std::uniform_real_distribution<float> bright(0.0f, 1.0f);
        constexpr int speck_count = 420;
        for (int i = 0; i < speck_count; ++i)
        {
            const float  a  = ang(rng);
            const float  rr = rad(rng) * scale * zoom;
            const ImVec2 p  = cam.to_screen({ bc.x + std::cos(a) * rr, bc.y - std::sin(a) * rr });
            const int    alpha = 70 + static_cast<int>(bright(rng) * 110.0f);
            dl->AddCircleFilled(p, 1.0f, IM_COL32(180, 160, 120, alpha), 4);
        }
    }

    // The star is drawn in the body pass below (body_type::star, at the centre),
    // so it needs no dedicated draw here.

    const ImVec2 mouse = state.mouse.active
                         ? ImVec2{state.mouse.x, state.mouse.y}
                         : ImVec2{-1.0f, -1.0f};

    // Iterate bodies in a stable id order for deterministic overlap behaviour.
    std::vector<entity_id> body_ids;
    body_ids.reserve(w.bodies.size());
    for (const auto& [id, _] : w.bodies)
        body_ids.push_back(id);
    std::sort(body_ids.begin(), body_ids.end());

    // Resolve the single hovered body up front so overlapping markers settle on
    // one stable choice rather than each drawing its own ring (see the highlight
    // tie convention in highlight.hpp). The body whose centre is nearest the
    // cursor wins; the strict `<` over id-sorted bodies keeps an exact-distance
    // tie on the lowest id, which is arbitrary but stable frame-to-frame.
    // BL-1609 (SOLAR.md § Space fleets): fleets per nation per body, and moves
    // between bodies on their segments. Primary view only. A fleet wins the
    // pointer over a body.
    std::vector<circum_fleet_mark> fleet_marks;
    if (apply_view)
    {
        std::map<entity_id, std::pair<ImVec2, float>> placed;
        for (entity_id id : body_ids)
        {
            const body_component& body = w.bodies.at(id);
            if (body.type == body_type::star)
                continue;
            placed[id] = { screen_of(id),
                           drawn_r(id) };
        }
        // BL-1825 (ship 3D models): past close, a fleet mark gives way to its ships' models.
        const float model_r = zoom >= close_zoom
            ? k_solar_fleet_model_r * std::clamp(std::sqrt(zoom / close_zoom), 1.0f, 2.0f)
            : 0.0f;
        fleet_marks = layout_solar_fleets(w, placed, model_r);
        state.solar_fleets_drawn.clear();
        for (const circum_fleet_mark& f : fleet_marks)
            state.solar_fleets_drawn.push_back({ f.lead, f.owner, f.hull, f.count, f.in_transit,
                                                 f.pos.x, f.pos.y, f.r, f.node, f.share,
                                                 f.model ? f.hull_n : 0 });
    }
    int hovered_fleet = -1;
    if (input_enabled && !fleet_marks.empty())
        hovered_fleet = hit_circum_fleet(fleet_marks, mouse);
    const entity_id hovered_fleet_id =
        hovered_fleet >= 0 ? fleet_marks[static_cast<std::size_t>(hovered_fleet)].lead : null_entity;
    if (apply_view)
        state.circum_fleet_hovered = hovered_fleet_id;

    entity_id hovered_body = null_entity;
    if (input_enabled && hovered_fleet < 0)
    {
        float best_d2 = std::numeric_limits<float>::max();
        for (entity_id id : body_ids)
        {
            const float radius = drawn_r(id);
            const ImVec2 pos = screen_of(id);
            const float dx = mouse.x - pos.x;
            const float dy = mouse.y - pos.y;
            const float d2 = dx * dx + dy * dy;
            const float hit = radius + 3.0f; // small tolerance keeps minimap dots clickable
            if (d2 <= hit * hit && d2 < best_d2)
            {
                best_d2 = d2;
                hovered_body = id;
            }
        }
    }

    // BL-1809: bodies drawn rendered, farthest first (a nearer body covers a farther one).
    // The star lights each from the system centre; the globes turn once a game day.
    globe_look look;
    {
        const double day  = static_cast<double>(w.current_day_tick);
        const double frac = state.sim_now_days - day;
        look.days = day + ((frac >= 0.0 && frac <= 1.0) ? frac : 0.0);
        look.tilt = cam.tilt;
    }
    std::vector<entity_id> depth_order = body_ids;
    std::stable_sort(depth_order.begin(), depth_order.end(),
                     [&](entity_id a, entity_id b) { return screen_of(a).y < screen_of(b).y; });
    const ImVec2 sun_flat = to_screen({ 0.0f, 0.0f });
    if (apply_view)
    {
        state.solar_view_drawn = {};
        state.solar_view_drawn.drawn    = true;
        state.solar_view_drawn.zoom     = zoom;
        state.solar_view_drawn.tilt_deg = cam.tilt_deg();
        state.solar_view_drawn.cx       = cam.pivot.x;
        state.solar_view_drawn.cy       = cam.pivot.y;
        state.solar_view_drawn.min_dim  = min_dim;
        state.solar_view_drawn.zoom_max = zoom_max;
        state.solar_view_drawn.cam_dist = cam.dist;
        state.solar_view_drawn.close_zoom = close_zoom;
    }

    for (entity_id id : depth_order)
    {
        const body_component& body = w.bodies.at(id);
        const float radius = drawn_r(id);

        const ImVec2 pos = screen_of(id);

        const bool this_hovered = (id == hovered_body);

        // Activity fog as a dim shadow (BL-150): classify the body's commercial-
        // activity tier once (home is always full-bright), then dim its body + label
        // brightness and cast a translucent dark wash over the dimmer tiers, so a
        // body outside the player's commercial network reads as *fogged* and
        // brightens as commerce reaches it. Derived read only — no sim state. The
        // same `av` feeds the fine-grained lower-left pulse badge below.
        const bool is_home = (id == w.home_body && w.home_body != null_entity);
        const activity_vis av = is_home
                                    ? activity_vis::visible
                                    : body_activity_visibility_for(w, viewing_seat(w), id, w.current_day_tick);
        const int   av_i       = static_cast<int>(av);
        const float fog_bright = is_home ? 1.0f : palette::activity_fog_brightness[av_i];
        const int   fog_shadow = is_home ? 0    : palette::activity_fog_shadow_alpha[av_i];

        // Home-body halo (BL-085): an always-on "you are here" ring around the
        // player's home world, drawn behind the body so it reads as identity chrome
        // distinct from the survey badge and the selection/hover highlight. Player
        // identity colour (corp slot 0), with a soft glow so it carries at a glance.
        if (id == w.home_body && w.home_body != null_entity)
        {
            const float hr = radius + std::max(3.0f, 4.0f * element_scale);
            dl->AddCircleFilled(pos, hr, IM_COL32(80, 150, 230, 45));
            dl->AddCircle(pos, hr, palette::corp_colour(0), 0, 2.0f);
        }

        // BL-1809: the body rendered, its brightness the player's prospected share of its
        // provinces (Ben, 2026-12-03) - that rule, not the activity fog, sets how bright
        // the body draws; the fog keeps its badge and dims the label. Lit from the star.
        {
            const ImVec2 fp = flat_of(id);
            look.light_x    = sun_flat.x - fp.x;
            look.light_y    = sun_flat.y - fp.y;
            look.brightness = body_prospect_brightness(w, id);
            draw_space_globe(dl, w, id, pos, radius, look);
            if (apply_view)
                state.solar_view_drawn.bodies.push_back({ id, body.name, pos.x, pos.y, radius,
                                                          body_prospected_share(w, id), look.brightness });
        }
        (void)fog_shadow;

        // Shared selection / hover / pinned ring. Pinning is not yet wired, so
        // pinned is always false here.
        draw_body_highlight(dl, pos, radius,
            resolve_highlight(id == state.selected_entity, this_hovered, /*pinned=*/false));

        // Survey badge (BL-067): mark each body's survey status at its upper-right.
        // hidden → dimmed "?"; scanning → magnifying glass + k∕N mapped-region
        // count; surveyed (home, star, completed) → no badge. The badge tracks the
        // live body position every frame.
        const survey_state fog = seat_survey_of(w, viewing_seat(w), id); // BL-1882: the viewer's own
        if (fog.phase != survey_phase::surveyed)
        {
            const float  br = std::max(4.0f, 6.0f * element_scale);
            const ImVec2 badge_pos{ pos.x + radius * 0.9f + br, pos.y - radius * 0.9f - br };
            if (fog.phase == survey_phase::hidden)
            {
                icons::unknown(dl, badge_pos, br, IM_COL32(190, 190, 200, 150));
            }
            else // scanning (mapped from orbit)
            {
                icons::survey_badge(dl, badge_pos, br, IM_COL32(120, 215, 255, 230));
                char prog[24];
                if (fog.phase == survey_phase::scanning && fog.regions_total > 0)
                    std::snprintf(prog, sizeof prog, "%d/%d", fog.regions_done, fog.regions_total);
                else
                    std::snprintf(prog, sizeof prog, "...");
                dl->AddText({ badge_pos.x + br + 2.0f, badge_pos.y - 6.0f }, // fit-exempt: on-canvas marker label, no containing box
                            IM_COL32(120, 215, 255, 230), prog);
            }
        }

        // Commercial-activity badge (BL-089): the player's trade network lit up.
        // Drawn at the body's lower-LEFT so it never collides with the survey badge
        // (upper-right) — the two fogs (geographic vs activity) read apart. The home
        // body carries its own halo, and unknown bodies stay a plain dot, so a badge
        // shows only for known / stale / visible non-home bodies.
        if (id != w.home_body)
        {
            if (av != activity_vis::unknown)
            {
                const float  ar = std::max(4.0f, 6.0f * element_scale);
                const ImVec2 ap{ pos.x - radius * 0.9f - ar, pos.y + radius * 0.9f + ar };
                const ImU32  ac = (av == activity_vis::visible)     ? palette::activity_visible
                                : (av == activity_vis::known)       ? palette::activity_known
                                                                    : palette::activity_stale;
                icons::activity(dl, ap, ar, ac);
            }
        }

        // Labelling: planets (and other notable bodies) carry a permanent
        // label; moons are labelled only while hovered, to keep the inner
        // system uncluttered.
        if (draw_labels)
        {
            const bool show_label = (body.type != body_type::moon) || this_hovered;
            if (show_label)
            {
                // The label tracks the live body position every frame.
                const ImVec2 text_size = ImGui::CalcTextSize(body.name.c_str());
                const ImVec2 label_pos = {
                    pos.x - text_size.x * 0.5f,
                    pos.y + radius + 2.0f,
                };
                // Dim the label to match the body's activity-fog brightness (BL-150),
                // so an un-networked body's name recedes with it rather than reading
                // full-bright over a shadowed dot.
                dl->AddText(label_pos, palette::dim_rgb(IM_COL32(255, 255, 255, 255), fog_bright), // fit-exempt: on-canvas marker label, no containing box
                            body.name.c_str());
            }
        }
    }

    // Commercial-sphere corridors (BL-089): the player's persistent trade routes
    // drawn as lit lanes so commercial reach is felt on the map — fresh routes glow,
    // stale routes fade to grey. Primary view only, and under the Supply routes lens
    // only (Ben, 2026-12-03; BL-1808, space lens roster): the lens is what saves
    // keeping the lanes on, and it weights each one by its convoys over this line.
    if (apply_view && state.overlay == overlay_mode::supply)
    {
        const entity_id me = viewing_seat(w); // BL-1406: routes re-owned to the nation
        for (const auto& r : w.trade_routes)
        {
            if (r.corp != me && r.corp != viewing_seat(w))
                continue;
            if (w.bodies.find(r.body_a) == w.bodies.end() ||
                w.bodies.find(r.body_b) == w.bodies.end())
                continue;
            const ImVec2 pa = screen_of(r.body_a);
            const ImVec2 pb = screen_of(r.body_b);
            const bool fresh = (w.current_day_tick - r.last_tick) <= route_fresh_ticks_default;
            const ImU32 col  = fresh ? palette::activity_corridor : IM_COL32(140, 142, 150, 80);
            dl->AddLine(pa, pb, col, fresh ? 2.0f : 1.5f);
        }
    }

    // Supply lens: draw a line between the two bodies for each inter-body convoy.
    // w.convoys is populated by dispatch_convoys (supply_system.cpp) each tick.
    // Primary view only — the minimap is too small.
    if (apply_view && state.overlay == overlay_mode::supply)
    {
        constexpr ImU32 supply_col = IM_COL32(80, 200, 255, 160);
        for (const auto& cv : w.convoys)
        {
            // Resolve the source and destination bodies via their markets.
            entity_id src_body = null_entity;
            entity_id dst_body = null_entity;
            const auto src_mk = w.markets.find(cv.source_market);
            const auto dst_mk = w.markets.find(cv.dest_market);
            if (src_mk != w.markets.end()) src_body = src_mk->second.body;
            if (dst_mk != w.markets.end()) dst_body = dst_mk->second.body;
            if (src_body == null_entity || dst_body == null_entity || src_body == dst_body)
                continue;
            const auto sb = w.bodies.find(src_body);
            const auto db = w.bodies.find(dst_body);
            if (sb == w.bodies.end() || db == w.bodies.end())
                continue;
            const ImVec2 pos_a = screen_of(src_body);
            const ImVec2 pos_b = screen_of(dst_body);
            dl->AddLine(pos_a, pos_b, supply_col, 2.0f);
        }
    }

    // BL-1796 (space lenses rework): the active lens's answer on this rung, over
    // the bodies and lanes, under the fleets. Primary view only.
    if (apply_view)
    {
        std::vector<space_lens_body> lens_bodies;
        lens_bodies.reserve(body_ids.size());
        for (entity_id id : body_ids)
        {
            const body_component& body = w.bodies.at(id);
            if (body.type == body_type::star)
                continue;
            lens_bodies.push_back({ id, screen_of(id),
                                    drawn_r(id) });
        }
        state.space_lens_marks = draw_space_lens(dl, w, state, canvas_level::solar, lens_bodies, {},
                                                 fleet_marks, origin, size);
    }
    // BL-1609: the fleets, over the bodies and lanes.
    draw_circum_fleets(dl, fleet_marks, hovered_fleet_id, state.selected_entity, 1.5707963f - cam.tilt);

    if (!input_enabled)
        return;

    if (hovered_fleet_id != null_entity)
        draw_circum_fleet_card(w, hovered_fleet_id, mouse); // BL-1609

    // Hover tooltip for the resolved body.
    if (hovered_body != null_entity)
    {
        const body_component& body = w.bodies.at(hovered_body);

        // Activity line (BL-089): a short commercial-sphere read mirroring the
        // Selection panel's draw_activity_section. Stars carry no commerce, so
        // they get no activity line (the panel early-returns for stars).
        const char* activity_line = nullptr;
        if (body.type != body_type::star)
        {
            switch (body_activity_visibility_for(w, viewing_seat(w), hovered_body, w.current_day_tick))
            {
                case activity_vis::unknown:     activity_line = "Outside your trade network"; break;
                case activity_vis::known_stale: activity_line = "Commerce: gone cold (stale)"; break;
                case activity_vis::known:       activity_line = "Commerce: market pulse"; break;
                case activity_vis::visible:     activity_line = "Commerce: live lane / your presence"; break;
            }
        }

        char tip[256];
        std::snprintf(tip, sizeof(tip), "%s\n%s\n%.2f AU%s%s",
            body.name.c_str(), body_type_name(body.type), body.orbital_radius_au,
            activity_line ? "\n" : "", activity_line ? activity_line : "");
        ImGui::SetTooltip("%s", tip);
    }

    // Click handling. Single-click selects (fills the Selection info element, no
    // view change); double-click navigates (descend). On the minimap a single
    // click ascends. See SELECTION.md and CANVASES.md (the zoom ladder).
    if (is_minimap)
    {
        // Solar is the minimap (Circumplanetary is primary): any click ascends
        // back to the Solar view. The minimap has no selection semantics.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            state.primary_level = canvas_level::solar;
    }
    else
    {
        // A single left-click selects whatever is hovered (null clears the
        // selection on empty space) without moving the view.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            // BL-1609: a fleet mark selects its lead unit.
            state.selected_entity = hovered_fleet_id != null_entity ? hovered_fleet_id : hovered_body;
        }

        // A double-click on a body navigates: descend into its circumplanetary
        // view. A moon resolves to its parent planet's view; the star has no
        // view of its own, so it is excluded.
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
            hovered_body != null_entity &&
            w.bodies.at(hovered_body).type != body_type::star)
        {
            state.active_body   = hovered_body;
            state.primary_level = canvas_level::circumplanetary;
        }

        // BL-1813: a right-click on a body sends the selected own ships to its low
        // orbit (a Lander's: its surface), as the card's destination list does.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hovered_body != null_entity
            && w.bodies.at(hovered_body).type != body_type::star)
            space_right_click_move(w, state, space_right_click_body_node(w, state, hovered_body), mouse);
        draw_space_right_click_refusal(state, mouse);
    }

    // Pan and zoom — primary view only. Pan with the middle mouse button; zoom
    // with the scroll wheel, anchored at the cursor so the point under the
    // mouse stays put. Element sizes are unaffected; only the framing changes.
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
                state.solar_pan_x += a.x - b.x;
                state.solar_pan_y += a.y - b.y;
            }
        }

        if (io.MouseWheel != 0.0f)
        {
            // Min frames 50 AU; max frames 0.1 AU across (BL-1823).
            const float new_zoom = std::clamp(zoom * std::pow(1.1f, io.MouseWheel), zoom_min, zoom_max);
            // World point under the cursor, kept under it across the zoom change and the
            // tilt the new zoom brings (the camera does not depend on the pan).
            ImVec2 flat_now;
            if (!cam.unproject(mouse, flat_now))
                flat_now = mouse;
            const ImVec2 wp = { (flat_now.x - view_origin.x) / zoom,
                                (flat_now.y - view_origin.y) / zoom };
            const space_camera next = make_space_camera(origin, size, new_zoom, false);
            ImVec2 flat_next;
            if (!next.unproject(mouse, flat_next))
                flat_next = flat_now;
            state.solar_pan_x = flat_next.x - wp.x * new_zoom - centre.x;
            state.solar_pan_y = flat_next.y - wp.y * new_zoom - centre.y;
            state.solar_zoom  = new_zoom;
        }
    }
}

} // namespace ui
