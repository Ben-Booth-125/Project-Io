#include "space_design_canvas.hpp"

#include "circum_units.hpp"   // space_hull_label
#include "detail_level.hpp"   // expand / fold / fold_overlay_begin — the full-canvas rung
#include "format.hpp"         // fmt::credits
#include "presentation.hpp"   // palette, resource_name
#include "ui_scale.hpp"

#include "world/early_space_tree_data.hpp" // which node opens a module's key
#include "world/nation_tech.hpp"           // nation_has_mechanic
#include "world/space_command.hpp"
#include "world/space_units.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define IO_DV "\xE2\x88\x86v" // U+2206, the glyph the space surfaces print for delta-v

namespace ui {

namespace {

const char* const k_slot_names[space_unit_slot_count] = {"Drive", "Tanks", "Armament", "Armour", "Bay",
                                                         "Debris arm"};

bool key_held(const world& w, entity_id me, std::string_view key)
{
    return key.empty() || (me != null_entity && nation_has_mechanic(w, me, key));
}

/// The slots @p h has, stern to bow: drive, tanks, then the payload.
std::vector<int> hull_slots(space_hull h)
{
    static const int k_order[space_unit_slot_count] = {
        static_cast<int>(space_unit_slot::drive),    static_cast<int>(space_unit_slot::tanks),
        static_cast<int>(space_unit_slot::bay),      static_cast<int>(space_unit_slot::armour),
        static_cast<int>(space_unit_slot::armament), static_cast<int>(space_unit_slot::debris_arm)};
    std::vector<int> out;
    for (const int s : k_order)
        if (space_hull_has_slot(h, static_cast<space_unit_slot>(s)))
            out.push_back(s);
    return out;
}

/// What the canvas shows for @p h: the hull's draft, else the live design, else empty.
space_design shown_design(const world& w, const space_designer_state& d, entity_id me, int h)
{
    space_design out{};
    out.fill(k_no_space_item);
    if (d.drafted[static_cast<std::size_t>(h)])
    {
        for (std::size_t s = 0; s < space_unit_slot_count; ++s)
            out[s] = d.draft[static_cast<std::size_t>(h)][s];
        return out;
    }
    if (me != null_entity)
        if (const space_design* live = space_unit_design_of(w, me, static_cast<space_hull>(h)))
            out = *live;
    return out;
}

/// Laden Δv: a full tank and a full hold. 0 for an invalid design.
float laden_dv(const space_design_stats& st)
{
    if (!st.valid)
        return 0.0f;
    const double dry = static_cast<double>(st.dry_mass) + st.cargo;
    return static_cast<float>(st.exhaust * std::log((dry + st.tank) / dry));
}

/// One module's own figures, the line under its name.
std::string item_figures(const space_item& it)
{
    char buf[160];
    std::string s;
    std::snprintf(buf, sizeof buf, "mass %.0f", static_cast<double>(it.mass));
    s += buf;
    if (it.exhaust > 0.0f) { std::snprintf(buf, sizeof buf, ", exhaust %.0f", static_cast<double>(it.exhaust)); s += buf; }
    if (it.tank > 0.0f)    { std::snprintf(buf, sizeof buf, ", tank %.0f", static_cast<double>(it.tank)); s += buf; }
    if (it.cargo > 0.0f)   { std::snprintf(buf, sizeof buf, ", cargo %.0f", static_cast<double>(it.cargo)); s += buf; }
    if (it.passengers > 0) { std::snprintf(buf, sizeof buf, ", %d berths", it.passengers); s += buf; }
    if (it.firepower > 0.0f) { std::snprintf(buf, sizeof buf, ", firepower %.0f", static_cast<double>(it.firepower)); s += buf; }
    if (it.armour > 0.0f)  { std::snprintf(buf, sizeof buf, ", armour %.0f", static_cast<double>(it.armour)); s += buf; }
    if (it.hull_points > 0.0f) { std::snprintf(buf, sizeof buf, ", hull +%.0f", static_cast<double>(it.hull_points)); s += buf; }
    return s;
}

std::string goods_text(const std::array<float, resource_count>& goods)
{
    std::string s;
    char buf[96];
    for (std::size_t r = 0; r < resource_count; ++r)
        if (goods[r] > 0.0f)
        {
            std::snprintf(buf, sizeof buf, "%s%.0f %s", s.empty() ? "" : ", ", static_cast<double>(goods[r]),
                          resource_name(static_cast<resource_type>(r)));
            s += buf;
        }
    return s.empty() ? std::string("none") : s;
}

std::string item_goods(const space_item& it)
{
    std::array<float, resource_count> g{};
    for (const space_good& gd : it.goods)
        if (gd.qty > 0.0f)
            g[static_cast<std::size_t>(gd.res)] += gd.qty;
    return goods_text(g);
}

} // namespace

std::string space_research_node_for(std::string_view key)
{
    if (key.empty())
        return {};
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic && key == std::string_view(e.target) && e.node >= 0
            && e.node < io::es::node_count)
            return io::es::nodes[static_cast<std::size_t>(e.node)].name;
    return {};
}

std::string space_unit_refusal_text(std::uint8_t result)
{
    switch (static_cast<space_unit_result>(result))
    {
        case space_unit_result::ok:                             return "done.";
        case space_unit_result::rejected_invalid:               return "not a valid order.";
        case space_unit_result::rejected_unknown_nation:        return "you hold no nation.";
        case space_unit_result::rejected_unknown_unit:          return "no such unit.";
        case space_unit_result::rejected_not_owner:             return "not yours.";
        case space_unit_result::rejected_tech_locked:           return "the hull or a module is not researched.";
        case space_unit_result::rejected_no_design:             return "this hull has no saved design.";
        case space_unit_result::rejected_not_launchable:        return "this hull is built at a Shipyard only.";
        case space_unit_result::rejected_no_pad:                return "no staffed Launchpad on this body.";
        case space_unit_result::rejected_no_market:             return "no market to buy the kit from.";
        case space_unit_result::rejected_shelf_short:           return "the shelf cannot fill the kit and a full tank.";
        case space_unit_result::rejected_insufficient_treasury: return "the treasury cannot pay.";
        case space_unit_result::rejected_no_crew:               return "too few astronauts for the crew.";
        case space_unit_result::rejected_unknown_station:       return "no such station.";
        case space_unit_result::rejected_no_shipyard:           return "the station has no working Shipyard.";
        case space_unit_result::rejected_no_dock:               return "no free Dock berth.";
        case space_unit_result::rejected_busy:                  return "the unit is busy.";
        case space_unit_result::rejected_wrong_node:            return "not at the right node.";
        case space_unit_result::rejected_no_route:              return "no route there.";
        case space_unit_result::rejected_surface:               return "only a Lander goes to a surface.";
        case space_unit_result::rejected_insufficient_dv:       return "its " IO_DV " cannot pay the move.";
        case space_unit_result::rejected_no_fuel:               return "no propellant to draw.";
        case space_unit_result::rejected_hostile:               return "a hostile armed unit stands there.";
        case space_unit_result::rejected_cargo:                 return "the cargo does not fit the order.";
        case space_unit_result::rejected_blockaded:             return "the body is blockaded.";
        case space_unit_result::rejected_not_armed:             return "the unit carries no orbital missiles.";
        case space_unit_result::rejected_target:                return "nothing there to strike.";
        case space_unit_result::rejected_boost_short:           return "the pad holds too little boost for the climb.";
        case space_unit_result::rejected_tank_full:             return "tank full.";
    }
    return "refused.";
}

int space_designer_open_hull(const ui_state& s)
{
    return s.expanded.surface == detail_surface::space_designer ? s.expanded.key : -1;
}

bool space_designer_open_on(const ui_state& s, int hull)
{
    return is_expanded(s, detail_surface::space_designer, hull);
}

void toggle_space_designer(ui_state& s, int hull)
{
    if (hull < 0 || hull >= static_cast<int>(space_hull_count))
        return;
    if (space_designer_open_on(s, hull))
        fold(s);
    else
    {
        expand(s, detail_surface::space_designer, hull);
        s.space_designer.slot_open  = -1;
        s.space_designer.hover_item = -1;
    }
}

void draw_space_design_door(ui_state& s, bool at_pad)
{
    int first = -1;
    for (std::size_t hi = 0; hi < space_hull_count; ++hi)
        if (!at_pad || space_hull_table()[hi].surface_launch)
        {
            first = static_cast<int>(hi);
            break;
        }
    if (first < 0)
        return;
    const bool open = space_designer_open_hull(s) >= 0;
    if (ImGui::Selectable("Design space units", open))
    {
        if (open)
            fold(s);
        else
            toggle_space_designer(s, first);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", open ? "Close the space design canvas."
                                : at_pad ? "Open the space design canvas on a hull this Launchpad can raise. "
                                           "Switch hulls from the Military ledger's Design Space tab."
                                         : "Open the space design canvas. A Shipyard raises any hull; "
                                           "switch hulls from the Military ledger's Design Space tab.");
}

void draw_space_design_canvas(const world& w, const recipe_registry& reg, ui_state& s)
{
    (void)reg;
    space_designer_state& d = s.space_designer;
    d.drawn_hull = -1;
    d.hull_tabs.clear();
    d.slot_boxes.clear();
    d.module_rows.clear();
    d.back_x = d.back_y = -1.0f;
    d.valid   = false;
    d.changed = 0;
    d.dv_empty = d.dv_laden = d.dry_mass = d.wet_mass = d.upkeep = 0.0f;
    s.fleet.design_presses.clear();

    const int h = space_designer_open_hull(s);
    if (h < 0)
    {
        d.slot_open  = -1;
        d.hover_item = -1;
        d.save_pressed = false;
        return;
    }
    if (h >= static_cast<int>(space_hull_count))
    {
        fold(s);
        return;
    }
    const space_hull hull = static_cast<space_hull>(h);
    const auto&      hulls = space_hull_table();
    const auto&      cat   = space_item_catalogue();
    const entity_id  me    = player_nation(w);

    char title[96];
    std::snprintf(title, sizeof title, "Space design \xe2\x80\x94 %s", hulls[static_cast<std::size_t>(h)].name);
    if (!fold_overlay_begin(s, detail_surface::space_designer, h, title))
        return;
    {
        // The return control `‹` fold_overlay_begin drew (as the unit designer reads it).
        const ImVec2 wp = ImGui::GetWindowPos();
        const float  fh = ImGui::GetFrameHeight();
        d.back_x = wp.x + ui::px(36.0f) + fh * 0.5f;
        d.back_y = wp.y + ui::px(28.0f) + fh * 0.5f;
    }
    d.drawn_hull = h;

    // BL-1819 (space designer tidy): no hull picker - the Design Space rows list the
    // hulls, so the title is the canvas's one header and the hull is switched there.

    const space_design  shown = shown_design(w, d, me, h);
    const space_design* live  = me != null_entity ? space_unit_design_of(w, me, hull) : nullptr;
    for (std::size_t sl = 0; sl < space_unit_slot_count; ++sl)
        if (live != nullptr ? (*live)[sl] != shown[sl] : shown[sl] != k_no_space_item)
            ++d.changed;
    const std::vector<int> slots = hull_slots(hull);
    if (d.slot_open >= 0 && std::find(slots.begin(), slots.end(), d.slot_open) == slots.end())
        d.slot_open = -1;

    // ── Layout: the hull at the left, the open slot's module list at the right,
    //    the stats strip under both. ─────────────────────────────────────────
    const float line    = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 avail  = ImGui::GetContentRegionAvail();
    const float strip_h = line * 6.0f + ImGui::GetFrameHeightWithSpacing() * 2.0f;
    const float top_h   = std::max(ui::px(180.0f), avail.y - strip_h);
    const float list_w  = std::clamp(avail.x * 0.36f, ui::px(240.0f), ui::px(420.0f));
    const float hull_w  = std::max(ui::px(240.0f), avail.x - list_w - ImGui::GetStyle().ItemSpacing.x);

    int hovered_item = -1;
    ImGui::BeginChild("##space_hull_view", {hull_w, top_h}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        ImDrawList*  dl = ImGui::GetWindowDrawList();
        const ImVec2 o  = ImGui::GetCursorScreenPos();
        const float  W = hull_w, H = top_h;
        const float  cy = o.y + H * 0.5f;
        const float  body_h = std::min(H * 0.42f, ui::px(150.0f)) * (hull == space_hull::cruiser ? 1.15f : 1.0f);
        const float  x_bell = o.x + W * 0.04f, x_stern = o.x + W * 0.12f;
        const float  x_bow  = o.x + W * 0.86f, x_nose = o.x + W * 0.97f;
        const ImU32  line_c = palette::text_secondary;
        const ImU32  fill_c = IM_COL32(40, 46, 58, 255);
        // The engine bell, the hull body, the nose.
        dl->AddQuadFilled({x_bell, cy - body_h * 0.42f}, {x_stern, cy - body_h * 0.22f},
                          {x_stern, cy + body_h * 0.22f}, {x_bell, cy + body_h * 0.42f}, fill_c);
        dl->AddQuad({x_bell, cy - body_h * 0.42f}, {x_stern, cy - body_h * 0.22f},
                    {x_stern, cy + body_h * 0.22f}, {x_bell, cy + body_h * 0.42f}, line_c, 1.5f);
        dl->AddRectFilled({x_stern, cy - body_h * 0.5f}, {x_bow, cy + body_h * 0.5f}, fill_c, ui::px(6.0f));
        dl->AddRect({x_stern, cy - body_h * 0.5f}, {x_bow, cy + body_h * 0.5f}, line_c, ui::px(6.0f), 0, 1.5f);
        dl->AddTriangleFilled({x_bow, cy - body_h * 0.5f}, {x_nose, cy}, {x_bow, cy + body_h * 0.5f}, fill_c);
        dl->AddTriangle({x_bow, cy - body_h * 0.5f}, {x_nose, cy}, {x_bow, cy + body_h * 0.5f}, line_c, 1.5f);

        // The slots ON the hull, stern to bow; the drive box sits over the bell.
        const int   n    = static_cast<int>(slots.size());
        const float span = (x_bow - x_stern) / static_cast<float>(std::max(1, n));
        const float bw   = std::min(span * 0.9f, ui::px(170.0f));
        const float bh   = std::min(body_h * 0.8f, line * 2.6f);
        for (int i = 0; i < n; ++i)
        {
            const int   sl  = slots[static_cast<std::size_t>(i)];
            const float cx  = x_stern + span * (static_cast<float>(i) + 0.5f);
            const ImVec2 b0 = {cx - bw * 0.5f, cy - bh * 0.5f}, b1 = {cx + bw * 0.5f, cy + bh * 0.5f};
            ImGui::SetCursorScreenPos(b0);
            ImGui::PushID(sl);
            const bool pressed = ImGui::InvisibleButton("##slot_box", {bw, bh});
            const bool hov     = ImGui::IsItemHovered();
            ImGui::PopID();
            if (pressed) // a toggle: the lit box folds its list
                d.slot_open = d.slot_open == sl ? -1 : sl;
            const bool lit     = d.slot_open == sl;
            const uint8_t fit  = shown[static_cast<std::size_t>(sl)];
            const bool   has   = fit < cat.size();
            const bool   chg   = live != nullptr ? (*live)[static_cast<std::size_t>(sl)] != fit : has;
            dl->AddRectFilled(b0, b1, IM_COL32(24, 28, 36, 235), ui::px(4.0f));
            dl->AddRect(b0, b1, lit || hov ? palette::hover : chg ? palette::pinned : line_c, ui::px(4.0f), 0,
                        lit ? 2.5f : 1.5f);
            const float pad = ui::px(6.0f);
            dl->PushClipRect(b0, b1, true);
            dl->AddText({b0.x + pad, b0.y + pad * 0.5f}, palette::text_secondary, k_slot_names[sl]);
            dl->AddText({b0.x + pad, b0.y + pad * 0.5f + ImGui::GetTextLineHeight()},
                        has ? palette::selection : palette::negative, has ? cat[fit].name : "(empty)");
            dl->PopClipRect();
            if (chg)
                dl->AddCircleFilled({b1.x - pad, b0.y + pad}, ui::px(3.0f), palette::pinned);
            if (hov)
                ImGui::SetTooltip("%s: %s.\nPress to %s its modules.", k_slot_names[sl],
                                  has ? cat[fit].name : "nothing fitted", lit ? "close" : "choose");
            space_designer_state::press p;
            p.name    = has ? cat[fit].name : "";
            p.id      = sl;
            p.x       = cx;
            p.y       = cy;
            p.enabled = true;
            p.active  = lit;
            d.slot_boxes.push_back(p);
        }
        // The hull's own figures, under the drawing.
        const space_hull_spec& hs = hulls[static_cast<std::size_t>(h)];
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s hull: mass %.0f, hull %.0f, crew %d%s", hs.name,
                      static_cast<double>(hs.mass), static_cast<double>(hs.hull_points), hs.crew,
                      hs.surface_launch ? ", launches from a surface" : ", built at a Shipyard only");
        if (!key_held(w, me, hs.key)) // BL-1819: the picker's tooltip said this; the drawing says it now
        {
            const std::string node = space_research_node_for(hs.key);
            const std::size_t used = std::strlen(buf);
            std::snprintf(buf + used, sizeof buf - used, " - not researched: %s",
                          node.empty() ? "far-space research" : node.c_str());
        }
        dl->AddText({o.x + W * 0.04f, cy + body_h * 0.5f + ui::px(12.0f)}, palette::text_secondary, buf);
        ImGui::SetCursorScreenPos({o.x, o.y + H - 1.0f});
        ImGui::Dummy({1.0f, 1.0f});
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##space_module_list", {0.0f, top_h}, ImGuiChildFlags_Borders);
    if (d.slot_open < 0)
    {
        ImGui::TextDisabled("Press a slot on the hull to choose its module.");
    }
    else
    {
        const int sl = d.slot_open;
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s \xe2\x80\x94 choose a module",
                           k_slot_names[sl]);
        ImGui::Separator();
        const space_design_stats cur = evaluate_space_design(hull, shown);
        for (std::size_t i = 0; i < cat.size(); ++i)
        {
            const space_item& it = cat[i];
            if (static_cast<int>(it.slot) != sl || (it.hull_mask & (1u << static_cast<unsigned>(h))) == 0)
                continue;
            const bool held   = key_held(w, me, it.key);
            const bool fitted = shown[static_cast<std::size_t>(sl)] == i;
            ImGui::PushID(static_cast<int>(i));
            ImGui::BeginDisabled(!held || s.spectating);
            if (ImGui::Selectable(it.name, fitted) && !fitted) // a selector: fills the slot
            {
                auto& dr = d.draft[static_cast<std::size_t>(h)];
                for (std::size_t k = 0; k < space_unit_slot_count; ++k)
                    dr[k] = shown[k];
                dr[static_cast<std::size_t>(sl)] = static_cast<uint8_t>(i);
                d.drafted[static_cast<std::size_t>(h)] = true;
            }
            ImGui::EndDisabled();
            const bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            space_designer_state::press p;
            p.name    = it.name;
            p.id      = static_cast<int>(i);
            p.x       = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
            p.y       = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
            p.enabled = held;
            p.active  = fitted;
            if (hov && held)
                hovered_item = static_cast<int>(i);
            ImGui::Indent();
            ImGui::TextDisabled("%s", item_figures(it).c_str());
            // Its effect on the design's empty Δv, against what is fitted now.
            space_design alt = shown;
            alt[static_cast<std::size_t>(sl)] = static_cast<uint8_t>(i);
            const space_design_stats as = evaluate_space_design(hull, alt);
            if (as.valid && cur.valid && !fitted)
                ImGui::TextDisabled(IO_DV " %+.1f against the fitted module",
                                    static_cast<double>(as.dv_capacity - cur.dv_capacity));
            ImGui::TextDisabled("Kit: %s", item_goods(it).c_str());
            if (!held)
            {
                const std::string node = space_research_node_for(it.key);
                p.reason = "Needs " + (node.empty() ? std::string("far-space research") : node);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", p.reason.c_str());
            }
            ImGui::Unindent();
            ImGui::Spacing();
            d.module_rows.push_back(p);
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    // ── The stats strip: the drafted design, or the hovered module's preview. ─
    space_design view = shown;
    const bool preview = d.hover_item >= 0 && d.slot_open >= 0
                      && static_cast<std::size_t>(d.hover_item) < cat.size()
                      && static_cast<int>(cat[static_cast<std::size_t>(d.hover_item)].slot) == d.slot_open;
    if (preview)
        view[static_cast<std::size_t>(d.slot_open)] = static_cast<uint8_t>(d.hover_item);
    d.hover_item = hovered_item;
    const space_design_stats st  = evaluate_space_design(hull, shown);
    const space_design_stats vst = evaluate_space_design(hull, view);
    d.valid    = st.valid;
    d.dv_empty = st.dv_capacity;
    d.dv_laden = laden_dv(st);
    d.dry_mass = st.dry_mass;
    d.wet_mass = st.dry_mass + st.tank;
    d.upkeep   = st.upkeep;

    ImGui::Separator();
    if (preview)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::hover), "With %s:",
                           cat[static_cast<std::size_t>(view[static_cast<std::size_t>(d.slot_open)])].name);
    if (vst.valid)
    {
        ImGui::Text(IO_DV " empty %.1f   " IO_DV " laden %.1f   Mass %.0f dry, %.0f with a full tank   Upkeep %s a month",
                    static_cast<double>(vst.dv_capacity), static_cast<double>(laden_dv(vst)),
                    static_cast<double>(vst.dry_mass), static_cast<double>(vst.dry_mass + vst.tank),
                    fmt::credits(vst.upkeep).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(IO_DV " empty: a full tank, an empty hold.\n" IO_DV
                              " laden: a full tank and a full hold; cargo is mass, so it goes less far.");
        ImGui::TextDisabled("Tank %.0f   Cargo %.0f   Berths %d   Crew %d   Firepower %.0f   Armour %.0f   Hull %.0f",
                            static_cast<double>(vst.tank), static_cast<double>(vst.cargo), vst.passengers,
                            vst.crew, static_cast<double>(vst.firepower), static_cast<double>(vst.armour),
                            static_cast<double>(vst.hull_points));
        ImGui::TextDisabled("Kit per unit raised: %s, and a full tank of propellant", goods_text(vst.goods).c_str());
    }
    else
    {
        ImGui::TextDisabled("Fit a module in every slot to read the design's " IO_DV ", mass and upkeep.");
        ImGui::TextDisabled(" ");
        ImGui::TextDisabled(" ");
    }

    // ── Name, Save / Revert ─────────────────────────────────────────────────
    // BL-1819: the design's name, given at Save. The field shows the saved name until
    // the player edits it; an edited name is a change Save commits and Revert drops.
    const space_design_label* saved_label = me != null_entity ? space_design_label_of(w, me, hull) : nullptr;
    const std::string saved_name = saved_label != nullptr ? saved_label->name : std::string();
    auto& name_buf = d.name_buf[static_cast<std::size_t>(h)];
    if (!d.name_drafted[static_cast<std::size_t>(h)])
        std::snprintf(name_buf.data(), name_buf.size(), "%s", saved_name.c_str());
    ImGui::SetNextItemWidth(ui::px(200.0f));
    ImGui::BeginDisabled(s.spectating || me == null_entity);
    if (ImGui::InputTextWithHint("##space_design_name", hulls[static_cast<std::size_t>(h)].name, name_buf.data(),
                                 name_buf.size()))
        d.name_drafted[static_cast<std::size_t>(h)] = true;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("The design's name, given at Save. A blank name reads as the hull.");
    d.name_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    d.name_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    ImGui::SameLine();
    const std::string name_now = name_buf.data();
    const bool name_changed = name_now != saved_name && space_design_name_ok(name_now);
    d.name_shown   = name_now;
    d.name_saved   = saved_name;
    d.name_changed = name_changed;

    bool keys_ok = key_held(w, me, hulls[static_cast<std::size_t>(h)].key);
    std::string locked_by;
    if (!keys_ok)
        locked_by = space_research_node_for(hulls[static_cast<std::size_t>(h)].key);
    for (std::size_t sl = 0; sl < space_unit_slot_count && keys_ok; ++sl)
        if (shown[sl] < cat.size() && !key_held(w, me, cat[shown[sl]].key))
        {
            keys_ok   = false;
            locked_by = space_research_node_for(cat[shown[sl]].key);
        }
    const bool        any_change = d.changed > 0 || name_changed;
    const bool        can_save = st.valid && keys_ok && any_change && !s.spectating && me != null_entity;
    const std::string why = s.spectating ? "A spectator issues nothing."
                          : !st.valid    ? "Every slot must hold a module."
                          : !keys_ok     ? "Not researched: " + (locked_by.empty() ? std::string("far-space research") : locked_by) + "."
                          : !any_change  ? "Nothing changed from the saved design."
                                           : std::string();
    ImGui::BeginDisabled(!can_save);
    if (ImGui::Button("Save design"))
    {
        space_command c;
        c.nation = me;
        c.verb   = static_cast<uint8_t>(space_verb::set_unit_design);
        c.cls    = static_cast<uint8_t>(h);
        for (std::size_t sl = 0; sl < space_unit_slot_count; ++sl)
            c.design[sl] = shown[sl];
        c.name = name_now; // BL-1819: the name rides the Save
        s.space.pending.push_back(c);
        d.save_pressed = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", can_save ? "Make this the hull's design: every unit raised from now is built to it."
                                         : why.c_str());
    {
        space_fleet_ui_state::press p;
        p.name    = "save";
        p.x       = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
        p.y       = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        p.enabled = can_save;
        p.reason  = why;
        s.fleet.design_presses.push_back(p);
    }
    ImGui::SameLine();
    const bool can_revert = (d.drafted[static_cast<std::size_t>(h)] && d.changed > 0) || name_changed;
    ImGui::BeginDisabled(!can_revert);
    if (ImGui::Button("Revert"))
    {
        d.drafted[static_cast<std::size_t>(h)]      = false;
        d.name_drafted[static_cast<std::size_t>(h)] = false; // BL-1819: the saved name again
        d.slot_open = -1;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", can_revert ? "Drop the changes and show the saved design." : "Nothing to revert.");
    {
        space_fleet_ui_state::press p;
        p.name    = "revert";
        p.x       = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
        p.y       = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        p.enabled = can_revert;
        s.fleet.design_presses.push_back(p);
    }
    ImGui::SameLine();
    if (d.changed > 0)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::pinned), "%d slot%s changed, not saved.",
                           d.changed, d.changed == 1 ? "" : "s");
    else if (name_changed)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::pinned), "Name changed, not saved.");
    else if (live == nullptr)
        ImGui::TextDisabled("No saved design: this hull cannot be raised yet.");
    else
        ImGui::TextDisabled("The saved design.");
    if (d.save_pressed && !s.space.message.empty())
        ImGui::TextWrapped("%s", s.space.message.c_str());

    fold_overlay_end(s);
}

} // namespace ui
