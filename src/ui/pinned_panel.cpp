#include "pinned_panel.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "entity_summary.hpp" // the shared stat block a watch card carries
#include "diplomacy_ledger.hpp" // open_war: a front pin opens its war
#include "army_group_ui.hpp"    // BL-1737: a pinned army group's card and selection
#include "front_view.hpp"     // fronts_of: the player's land fronts, cached
#include "icons.hpp"
#include "presentation.hpp"
#include "profile_panel.hpp"  // profile_panel_height: the open canvas starts under it
#include "selection.hpp"      // selection_kind_of
#include "shell_metrics.hpp"  // pinned_panel_rect, lens_chrome_this_frame
#include "view_nav.hpp"       // focus_on_entity / focus_on_tile / focus_on_surface

#include "world/army_groups.hpp" // BL-1737: army_group_members
#include "world/fronts.hpp"   // tile_hex_steps
#include "world/province.hpp" // province_kind_of, province_anchor_tile
#include "world/war.hpp"      // war_score, province_owner

#include <SDL3/SDL.h> // a canvas pin's picture is a texture
#include "core/gpu_effects.hpp" // gfx::renderer

#include <algorithm>
#include <climits>
#include <cmath>
#include <map>
#include <cstdio>
#include <string>

namespace ui {

namespace {

/// The kind word a card's header carries, beside its glyph.
const char* kind_word(selection_kind k)
{
    switch (k)
    {
        case selection_kind::body:     return "Body";
        case selection_kind::tile:     return "Tile";
        case selection_kind::building: return "Building";
        case selection_kind::market:   return "Market";
        case selection_kind::unit:     return "Unit";
        case selection_kind::nation:   return "Nation";
        case selection_kind::wing:     return "Wing";
        default:                       return "Pin";
    }
}

/// The kind glyph: the vocabulary's own glyph where one exists (icons.hpp).
void kind_glyph(const world& w, ImDrawList* dl, selection_kind k, entity_id id, ImVec2 c, float r)
{
    const ImU32 col = palette::selection;
    switch (k)
    {
        case selection_kind::body:   dl->AddCircleFilled(c, r * 0.8f, col, 20); break;
        case selection_kind::tile:
        {
            ImVec2 hex[6];
            for (int i = 0; i < 6; ++i)
            {
                const float a = 3.14159265f / 3.0f * static_cast<float>(i) + 3.14159265f / 6.0f;
                hex[i] = { c.x + r * 0.85f * std::cos(a), c.y + r * 0.85f * std::sin(a) };
            }
            dl->AddPolyline(hex, 6, col, ImDrawFlags_Closed, 1.5f);
            break;
        }
        case selection_kind::building:
        {
            const auto it = w.buildings.find(id);
            if (it != w.buildings.end())
                icons::building(dl, c, r, it->second.type, it->second.target_resource, col);
            else
                dl->AddRectFilled({ c.x - r * 0.7f, c.y - r * 0.7f }, { c.x + r * 0.7f, c.y + r * 0.7f }, col, 2.0f);
            break;
        }
        case selection_kind::market: icons::market(dl, c, r, col); break;
        case selection_kind::unit:   icons::helmet(dl, c, r, col); break;
        case selection_kind::nation:
            icons::country(dl, c, r, palette::nation_colour(id));
            break;
        case selection_kind::wing:   icons::aircraft(dl, c, r, col); break;
        default:                     icons::pin(dl, c, r, palette::pinned); break;
    }
}

std::string nation_name(const world& w, entity_id n)
{
    const auto it = w.nations.find(n);
    return it != w.nations.end() && !it->second.name.empty() ? it->second.name : std::string("A nation");
}

/// The pictures of the canvas pins, one texture each, made when first drawn.
std::map<std::uint32_t, SDL_Texture*> g_pictures;
std::uint32_t                         g_next_serial = 1;

SDL_Texture* picture_of(canvas_pin& p)
{
    if (p.rgb.size() != canvas_pin::k_rgb)
        return nullptr; // pinned this frame: its picture is read as the frame is drawn
    if (p.serial == 0)
        p.serial = g_next_serial++;
    if (const auto it = g_pictures.find(p.serial); it != g_pictures.end())
        return it->second;
    SDL_Texture* tex = nullptr;
    if (SDL_Renderer* rr = gfx::renderer(); rr != nullptr)
    {
        tex = SDL_CreateTexture(rr, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STATIC, canvas_pin::k_w, canvas_pin::k_h);
        if (tex != nullptr)
        {
            SDL_UpdateTexture(tex, nullptr, p.rgb.data(), canvas_pin::k_w * 3);
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
        }
    }
    g_pictures[p.serial] = tex;
    return tex;
}

/// Free the pictures of pins that are gone. Called before this frame draws any, so no texture
/// a draw list still names is freed.
void drop_stale_pictures(const std::vector<canvas_pin>& pins)
{
    for (auto it = g_pictures.begin(); it != g_pictures.end();)
    {
        const std::uint32_t s = it->first;
        if (std::any_of(pins.begin(), pins.end(), [s](const canvas_pin& p) { return p.serial == s; }))
        {
            ++it;
            continue;
        }
        if (it->second != nullptr)
            SDL_DestroyTexture(it->second);
        it = g_pictures.erase(it);
    }
}

/// The name a canvas pin goes by: its body, or the system's star.
std::string canvas_pin_name(const world& w, const canvas_pin& p)
{
    const auto it = w.bodies.find(p.level == canvas_level::solar ? w.star_body : p.body);
    return it != w.bodies.end() ? it->second.name : std::string("System");
}

/// The canvas pins, three to a row across the column: a press goes there, the x drops one.
void draw_canvas_pins(const world& w, ui_state& ui, float inner_w, ImVec2 disp)
{
    auto& pins = ui.pinned.canvas;
    if (pins.empty())
        return;
    constexpr int per_row = 3;
    const float gap = px(6.0f);
    const float tw  = std::floor((inner_w - gap * (per_row - 1)) / per_row);
    const float th  = std::floor(tw * canvas_pin::k_h / canvas_pin::k_w);
    const float xs  = px(14.0f);
    const float lh  = ImGui::GetTextLineHeight();
    const int   here = canvas_pin_here(ui, disp);
    ImDrawList* dl  = ImGui::GetWindowDrawList();
    int go = -1, drop = -1;
    for (int i = 0; i < static_cast<int>(pins.size()); ++i)
    {
        canvas_pin& p = pins[static_cast<std::size_t>(i)];
        ImGui::PushID(200000 + i);
        if (i % per_row != 0)
            ImGui::SameLine(0.0f, gap);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b = { a.x + tw, a.y + th };
        const ImVec2 xa = { b.x - xs, a.y }, xb = { b.x, a.y + xs };
        ImGui::InvisibleButton("##view", { tw, th });
        const bool hov  = ImGui::IsItemHovered();
        const bool on_x = hov && ImGui::IsMouseHoveringRect(xa, xb);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            (on_x ? drop : go) = i;

        if (SDL_Texture* tex = picture_of(p))
            dl->AddImage((ImTextureID)(intptr_t)tex, a, b);
        else
            dl->AddRectFilled(a, b, IM_COL32(30, 32, 42, 255));
        const std::string name = canvas_pin_name(w, p);
        dl->AddRectFilled({ a.x, b.y - lh - px(2.0f) }, b, IM_COL32(10, 12, 18, 190));
        dl->PushClipRect(a, { b.x - px(2.0f), b.y }, true);
        dl->AddText({ a.x + px(4.0f), b.y - lh - px(1.0f) }, palette::selection, name.c_str()); // fit-exempt: clipped to the picture, whole on hover
        dl->PopClipRect();
        dl->AddRect(a, b, i == here ? palette::pinned : hov ? palette::selection : IM_COL32(80, 84, 100, 255));
        dl->AddRectFilled(xa, xb, on_x ? IM_COL32(120, 44, 40, 255) : IM_COL32(10, 12, 18, 200));
        const float q = px(4.0f);
        const ImU32 xc = on_x ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 195, 210, 255);
        dl->AddLine({ xa.x + q, xa.y + q }, { xb.x - q, xb.y - q }, xc, px(1.5f));
        dl->AddLine({ xb.x - q, xa.y + q }, { xa.x + q, xb.y - q }, xc, px(1.5f));
        if (on_x)
            ImGui::SetTooltip("Remove this view.");
        else if (hov)
            ImGui::SetTooltip("%s, %s.\nClick: go to this view.", name.c_str(),
                              p.level == canvas_level::solar             ? "the system"
                              : p.level == canvas_level::circumplanetary ? "its orbits"
                                                                         : "its surface");
        ImGui::PopID();
    }
    ImGui::Dummy({ inner_w, px(2.0f) });
    if (go >= 0)
        navigate_to_canvas_pin(w, ui, pins[static_cast<std::size_t>(go)], disp);
    if (drop >= 0)
        pins.erase(pins.begin() + drop);
}

constexpr float k_card_gap  = 6.0f;
constexpr float k_card_pad  = 6.0f;
constexpr float k_glyph_r   = 8.0f;
/// A card's stat block stops here; the rest is clipped (a market's table would
/// otherwise fill the column — a pin is a watch card, the band carries the rest).
constexpr float k_card_max_lines = 6.0f;

/// Begin one card: a framed group whose press selects (single) or navigates
/// (double). Returns the card's top-left so `end_card` can frame and hit-test it.
struct card_frame
{
    ImVec2 p0;
    float  w;
};

card_frame begin_card(float inner_w)
{
    card_frame cf;
    cf.p0 = ImGui::GetCursorScreenPos();
    cf.w  = inner_w;
    ImGui::GetWindowDrawList()->ChannelsSplit(2);
    ImGui::GetWindowDrawList()->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos({ cf.p0.x + k_card_pad, cf.p0.y + k_card_pad });
    ImGui::BeginGroup();
    return cf;
}

/// Close the card; paint its frame under it. Returns 1 on a single click, 2 on a
/// double click, 0 otherwise. Records the drawn rect into @p out.
int end_card(const card_frame& cf, ImU32 edge, pinned_items_state::card& out)
{
    ImGui::EndGroup();
    const ImVec2 gmax = ImGui::GetItemRectMax();
    const ImVec2 p1   = { cf.p0.x + cf.w, gmax.y + k_card_pad };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSetCurrent(0);
    // ChildWindows: a card's stat block is a child window, which would otherwise
    // swallow the hover from the panel it sits in.
    const bool hov = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
                  && ImGui::IsMouseHoveringRect(cf.p0, p1);
    dl->AddRectFilled(cf.p0, p1, hov ? IM_COL32(44, 48, 62, 255) : IM_COL32(30, 32, 42, 255), 4.0f);
    dl->AddRect(cf.p0, p1, edge, 4.0f, 0, 1.0f);
    dl->ChannelsMerge();
    ImGui::SetCursorScreenPos({ cf.p0.x, p1.y });
    ImGui::Dummy({ cf.w, k_card_gap });

    out.x = (cf.p0.x + p1.x) * 0.5f;
    out.y = (cf.p0.y + p1.y) * 0.5f;
    out.w = p1.x - cf.p0.x;
    out.h = p1.y - cf.p0.y;
    if (!hov)
        return 0;
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        return 2;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        return 1;
    return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// Front pins
// ---------------------------------------------------------------------------

std::vector<front_pin> derive_front_pins(const world& w)
{
    std::vector<front_pin> out;
    const entity_id me = viewing_nation(w);
    if (me == null_entity || w.wars.empty())
        return out;

    // The enemies, in war-key order (one war per pair; no alliances).
    std::vector<std::pair<entity_id, const war_record*>> enemies;
    for (const auto& [key, war] : w.wars)
    {
        if (war.declarer == me)
            enemies.push_back({ war.defender, &war });
        else if (war.defender == me)
            enemies.push_back({ war.declarer, &war });
    }
    if (enemies.empty())
        return out;

    const auto& provs = w.provinces.provinces;
    const bool aligned = w.province_holder.size() == provs.size();
    if (!aligned)
        return out;

    // Owners change only with the territory map: cached on its generation stamp.
    static const world*            s_world = nullptr;
    static std::uint64_t           s_gen   = ~std::uint64_t{ 0 };
    static std::vector<entity_id>  s_owner;
    if (s_world != &w || s_gen != w.territory_generation || s_owner.size() != provs.size())
    {
        s_owner.assign(provs.size(), null_entity);
        for (std::size_t i = 0; i < provs.size(); ++i)
            if (province_kind_of(w, provs[i]) == province_kind::land)
                s_owner[i] = province_owner(w, provs[i].id);
        s_world = &w;
        s_gen   = w.territory_generation;
    }

    for (const auto& [enemy, war] : enemies)
    {
        // Per body, in ascending body id: what each side holds.
        std::map<entity_id, front_pin> by_body;
        for (std::size_t i = 0; i < provs.size(); ++i)
        {
            if (province_kind_of(w, provs[i]) != province_kind::land)
                continue;
            const entity_id holder = w.province_holder[i];
            const entity_id owner  = s_owner[i];
            if (holder != me && holder != enemy && owner != me && owner != enemy)
                continue;
            front_pin& f = by_body[provs[i].body];
            f.body  = provs[i].body;
            f.enemy = enemy;
            if (holder == me)                       ++f.mine_held;
            if (holder == enemy)                    ++f.theirs_held;
            if (owner == me && holder == enemy)     ++f.mine_lost;
            if (owner == enemy && holder == me)     ++f.theirs_taken;
        }
        const int score = war_score(w, *war);
        for (auto& [body, f] : by_body)
        {
            if (f.mine_held == 0 || f.theirs_held == 0)
                continue; // no front on this body: one side holds nothing there
            f.war_score = war->declarer == me ? score : -score;

            // Where the double click lands. 1: the player's land front toward the
            // enemy on this body, at the middle of its span.
            for (const front_view& fv : fronts_of(w, me))
                if (fv.f.neighbour == enemy && fv.body == body && !fv.f.span.empty())
                {
                    f.target_tile = fv.f.span[fv.f.span.size() / 2];
                    f.front_key   = fv.f.key;
                    break;
                }
            // 2: a contested province (one side holds the other's ground).
            // 3: the enemy's province nearest the player's own held ground.
            if (f.target_tile == null_entity)
            {
                entity_id mine_anchor = null_entity, contested = null_entity;
                for (std::size_t i = 0; i < provs.size() && contested == null_entity; ++i)
                {
                    if (provs[i].body != body || province_kind_of(w, provs[i]) != province_kind::land)
                        continue;
                    const entity_id holder = w.province_holder[i];
                    const entity_id owner  = s_owner[i];
                    if ((owner == me && holder == enemy) || (owner == enemy && holder == me))
                        contested = province_anchor_tile(w, provs[i]);
                    else if (holder == me && mine_anchor == null_entity)
                        mine_anchor = province_anchor_tile(w, provs[i]);
                }
                f.target_tile = contested;
                // "The player's ground" is measured from its capital when the
                // capital stands on this body; else from its lowest held province.
                if (const auto n = w.nations.find(me); n != w.nations.end())
                    if (const auto t = w.tiles.find(n->second.capital_tile);
                        t != w.tiles.end() && t->second.body == body)
                        mine_anchor = n->second.capital_tile;
                if (f.target_tile == null_entity)
                {
                    int best = INT_MAX;
                    for (std::size_t i = 0; i < provs.size(); ++i)
                    {
                        if (provs[i].body != body || w.province_holder[i] != enemy
                            || province_kind_of(w, provs[i]) != province_kind::land)
                            continue;
                        const entity_id a = province_anchor_tile(w, provs[i]);
                        const int d = mine_anchor != null_entity ? tile_hex_steps(w, mine_anchor, a) : 0;
                        if (d < best)
                        {
                            best = d;
                            f.target_tile = a;
                        }
                    }
                }
            }
            out.push_back(f);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Player pins
// ---------------------------------------------------------------------------

bool is_pinned(const ui_state& ui, entity_id id)
{
    return id != null_entity
        && std::find(ui.pinned.pins.begin(), ui.pinned.pins.end(), id) != ui.pinned.pins.end();
}

void toggle_pin(ui_state& ui, entity_id id)
{
    if (id == null_entity)
        return;
    auto& p = ui.pinned.pins;
    const auto it = std::find(p.begin(), p.end(), id);
    if (it != p.end())
        p.erase(it);
    else
        p.push_back(id);
}

entity_id pin_subject(const world& w, const ui_state& ui)
{
    if (ui.has_front_selection() || ui.has_deposit_selection()
        || ui.has_plate_selection() || ui.selected_convoy != 0)
        return null_entity;
    // BL-1737: the army group card pins its group, not the unit that leads it.
    if (ui.selection_army_group != null_entity && w.army_groups.count(ui.selection_army_group) != 0)
        return ui.selection_army_group;
    const entity_id id = ui.selected_entity;
    switch (selection_kind_of(w, id))
    {
        case selection_kind::body:
        case selection_kind::tile:
        case selection_kind::building:
        case selection_kind::market:
        case selection_kind::unit:
        case selection_kind::nation:
        case selection_kind::wing:
            return id;
        default:
            return null_entity;
    }
}

void navigate_to_pin(const world& w, ui_state& ui, entity_id id)
{
    if (w.army_groups.count(id) != 0) // BL-1737: to the unit that leads it
    {
        const std::vector<entity_id> m = army_group_members(w, id);
        if (!m.empty())
            focus_on_entity(w, ui, m.front());
        return;
    }
    if (w.tiles.count(id))
    {
        focus_on_tile(w, ui, id);
        return;
    }
    if (const auto n = w.nations.find(id); n != w.nations.end())
    {
        if (n->second.capital_tile != null_entity)
            focus_on_tile(w, ui, n->second.capital_tile);
        return;
    }
    focus_on_entity(w, ui, id);
}

void navigate_to_front(const world& w, ui_state& ui, const front_pin& f)
{
    if (f.target_tile != null_entity && w.tiles.count(f.target_tile))
        focus_on_tile(w, ui, f.target_tile);
    else
        focus_on_surface(w, ui, f.body);
}

// ---------------------------------------------------------------------------
// Canvas pins (LAYOUT.md § Canvas pins)
// ---------------------------------------------------------------------------

canvas_pin current_canvas_view(const ui_state& ui, ImVec2 disp)
{
    canvas_pin p;
    p.level = ui.primary_level;
    p.body  = ui.active_body;
    float px_ = 0.0f, py_ = 0.0f;
    switch (p.level)
    {
        case canvas_level::solar:
            p.body = null_entity;
            p.zoom = ui.solar_zoom;     px_ = ui.solar_pan_x;     py_ = ui.solar_pan_y;     break;
        case canvas_level::circumplanetary:
            p.zoom = ui.circum_zoom;    px_ = ui.circum_pan_x;    py_ = ui.circum_pan_y;    break;
        case canvas_level::planetary:
            p.zoom = ui.planetary_zoom; px_ = ui.planetary_pan_x; py_ = ui.planetary_pan_y; break;
    }
    const float h = std::max(1.0f, disp.y);
    p.pan_x = px_ / h;
    p.pan_y = py_ / h;
    return p;
}

int canvas_pin_here(const ui_state& ui, ImVec2 disp)
{
    const canvas_pin v = current_canvas_view(ui, disp);
    for (std::size_t i = 0; i < ui.pinned.canvas.size(); ++i)
    {
        const canvas_pin& p = ui.pinned.canvas[i];
        if (p.level == v.level && p.body == v.body && std::fabs(p.zoom - v.zoom) < 1.0e-3f * v.zoom
            && std::fabs(p.pan_x - v.pan_x) < 2.0e-3f && std::fabs(p.pan_y - v.pan_y) < 2.0e-3f)
            return static_cast<int>(i);
    }
    return -1;
}

void navigate_to_canvas_pin(const world& w, ui_state& ui, const canvas_pin& p, ImVec2 disp)
{
    if (p.level != canvas_level::solar)
    {
        if (w.bodies.count(p.body) == 0)
            return;
        if (p.level == canvas_level::planetary)
            focus_on_surface(w, ui, p.body); // clears a queued centre-on-tile
        else
            focus_on_body(w, ui, p.body);
    }
    ui.primary_level = p.level;
    const float x = p.pan_x * disp.y, y = p.pan_y * disp.y;
    switch (p.level)
    {
        case canvas_level::solar:
            ui.solar_zoom     = p.zoom; ui.solar_pan_x     = x; ui.solar_pan_y     = y; break;
        case canvas_level::circumplanetary:
            ui.circum_zoom    = p.zoom; ui.circum_pan_x    = x; ui.circum_pan_y    = y; break;
        case canvas_level::planetary:
            ui.planetary_zoom = p.zoom; ui.planetary_pan_x = x; ui.planetary_pan_y = y;
            ui.planetary_glide.active = false; // a jump lands at once
            ui.planetary_glide.seen   = false;
            break;
    }
}

canvas_view_rect canvas_pin_view_rect(ImVec2 disp)
{
    // The open canvas between the shell's four sides, cut to the picture's shape.
    const float l = shell_column_width(disp.x), r = right_chrome_left(disp);
    const float t = profile_panel_height, b = selection_band_rect(disp).y;
    constexpr float shape = static_cast<float>(canvas_pin::k_w) / canvas_pin::k_h;
    const float w = std::max(1.0f, std::min(r - l, (b - t) * shape));
    const float h = w / shape;
    return { std::floor((l + r - w) * 0.5f), std::floor((t + b - h) * 0.5f), std::floor(w), std::floor(h) };
}

std::vector<std::uint8_t> canvas_pin_picture(const std::uint8_t* rgba, int w, int h, int pitch)
{
    std::vector<std::uint8_t> out(canvas_pin::k_rgb, 0);
    if (rgba == nullptr || w <= 0 || h <= 0)
        return out;
    for (int y = 0; y < canvas_pin::k_h; ++y)
    {
        const int y0 = y * h / canvas_pin::k_h, y1 = std::max(y0 + 1, (y + 1) * h / canvas_pin::k_h);
        for (int x = 0; x < canvas_pin::k_w; ++x)
        {
            const int x0 = x * w / canvas_pin::k_w, x1 = std::max(x0 + 1, (x + 1) * w / canvas_pin::k_w);
            unsigned sum[3] = {0, 0, 0}, n = 0;
            for (int j = y0; j < y1 && j < h; ++j)
                for (int i = x0; i < x1 && i < w; ++i, ++n)
                    for (int c = 0; c < 3; ++c)
                        sum[c] += rgba[static_cast<std::size_t>(j) * pitch + static_cast<std::size_t>(i) * 4 + c];
            for (int c = 0; c < 3 && n > 0; ++c)
                out[(static_cast<std::size_t>(y) * canvas_pin::k_w + x) * 3 + c] = static_cast<std::uint8_t>(sum[c] / n);
        }
    }
    return out;
}

void draw_canvas_pin_button(ui_state& ui, ImVec2 corner, float size, ImVec2 disp)
{
    ImGui::SetNextWindowPos({ corner.x - size, corner.y }, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ size, size }, ImGuiCond_Always);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
                                     | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings
                                     | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing
                                     | ImGuiWindowFlags_NoBackground;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, { 1.0f, 1.0f });
    if (ImGui::Begin("##canvas_pin", nullptr, flags))
    {
        const int  here = canvas_pin_here(ui, disp);
        const bool full = here < 0 && ui.pinned.canvas.size() >= k_canvas_pin_max;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1 = { p0.x + size, p0.y + size };
        const bool pressed = ImGui::InvisibleButton("##pin", { size, size });
        const bool hov     = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (hov || here >= 0)
            dl->AddRectFilled(p0, p1, here >= 0 ? IM_COL32(70, 58, 30, 255) : IM_COL32(52, 56, 72, 255), 3.0f);
        icons::pin(dl, { (p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f }, size * 0.36f,
                   here >= 0 ? palette::pinned : full ? IM_COL32(95, 100, 112, 255) : IM_COL32(190, 195, 210, 255));
        if (hov)
            ImGui::SetTooltip("%s", here >= 0 ? "Unpin this view."
                                    : full    ? "No room for another view. Remove one first."
                                              : "Pin this view: a picture above the minimap that brings you back here.");
        if (pressed && here >= 0)
            ui.pinned.canvas.erase(ui.pinned.canvas.begin() + here);
        else if (pressed && !full)
            ui.pinned.capture_canvas = true;
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

// ---------------------------------------------------------------------------
// The panel
// ---------------------------------------------------------------------------

void draw_pinned_panel(const world& w, ui_state& ui, ImVec2 disp)
{
    pinned_items_state& ps = ui.pinned;
    ps.drawn.panel = false;
    ps.drawn.cards.clear();

    // A pin outlives nothing it names: a removed entity drops off the list.
    ps.pins.erase(std::remove_if(ps.pins.begin(), ps.pins.end(),
                                 [&](entity_id id) {
                                     // BL-1737: an army group stays while it stands.
                                     if (w.army_groups.count(id) != 0)
                                         return army_group_members(w, id).empty();
                                     const selection_kind k = selection_kind_of(w, id);
                                     return k == selection_kind::none || k == selection_kind::corporation;
                                 }),
                  ps.pins.end());

    const std::vector<front_pin> fronts = derive_front_pins(w);
    drop_stale_pictures(ps.canvas);
    ps.canvas.erase(std::remove_if(ps.canvas.begin(), ps.canvas.end(),
                                   [&](const canvas_pin& p) {
                                       return p.level != canvas_level::solar && w.bodies.count(p.body) == 0;
                                   }),
                    ps.canvas.end());
    if (ps.pins.empty() && fronts.empty() && ps.canvas.empty())
        return;

    shell_rect r = pinned_panel_rect(disp, ui.time_panel_h);
    shell_rect lens{};
    if (lens_chrome_this_frame(lens))
        r.h = std::min(r.h, lens.y - shell_margin - r.y);
    if (r.h < ImGui::GetFrameHeight() * 2.0f)
        return; // a lens key has taken the whole residual

    ImGui::SetNextWindowPos({ r.x, r.y }, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ r.w, r.h }, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.92f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
                                     | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings
                                     | ImGuiWindowFlags_NoFocusOnAppearing
                                     | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 8.0f, 8.0f });
    if (ImGui::Begin("##pinned_items", nullptr, flags))
    {
        ps.drawn.panel = true;
        ps.drawn.x = r.x; ps.drawn.y = r.y; ps.drawn.w = r.w; ps.drawn.h = r.h;
        ImGui::TextDisabled("Pinned");
        ImGui::Separator();

        const float inner_w = ImGui::GetContentRegionAvail().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // --- Front pins: placed by the war, above the player's own ---
        for (std::size_t i = 0; i < fronts.size(); ++i)
        {
            const front_pin& f = fronts[i];
            ImGui::PushID(static_cast<int>(i) + 100000);
            const card_frame cf = begin_card(inner_w);
            const ImVec2 gp = ImGui::GetCursorScreenPos();
            const float  lh = ImGui::GetTextLineHeight();
            icons::battle(dl, { gp.x + k_glyph_r, gp.y + lh * 0.5f }, k_glyph_r, palette::front_hostile);
            ImGui::Dummy({ k_glyph_r * 2.0f + 4.0f, lh });
            ImGui::SameLine();
            const auto b = w.bodies.find(f.body);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::front_hostile), "Front");
            ImGui::SameLine();
            ImGui::TextUnformatted(b != w.bodies.end() ? b->second.name.c_str() : "?");
            ImGui::Text("vs %s", nation_name(w, f.enemy).c_str());
            ImGui::TextDisabled("You hold %d  \xc2\xb7  they hold %d", f.mine_held, f.theirs_held);
            if (f.mine_lost > 0 || f.theirs_taken > 0)
                ImGui::Text("Occupied: %d of yours  \xc2\xb7  %d of theirs", f.mine_lost, f.theirs_taken);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(
                                   f.war_score > 0 ? palette::positive
                                   : f.war_score < 0 ? palette::negative
                                                     : palette::selection),
                               "War score %+d", f.war_score);
            pinned_items_state::card c;
            c.front = true;
            c.id    = f.body;
            c.enemy = f.enemy;
            const int press = end_card(cf, palette::front_hostile, c);
            ps.drawn.cards.push_back(c);
            if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(
                    { c.x - c.w * 0.5f, c.y - c.h * 0.5f }, { c.x + c.w * 0.5f, c.y + c.h * 0.5f }))
                ImGui::SetTooltip("A front of your war with %s. Placed by the war.\nClick: open the war and select the front. Double-click: go to it too.",
                                  nation_name(w, f.enemy).c_str());
            if (press != 0)
            {
                // A single click selects what the front pin names: the player's
                // front toward the enemy on this body (the front card), else the
                // enemy nation, and opens the war in the Diplomacy ledger's Wars tab
                // (Ben, 2026-12-31). A double click does both, then navigates.
                open_war(w, ui, f.enemy);
                ui.clear_convoy_selection();
                ui.clear_lens_region_selection();
                ui.selected_convoy   = 0;
                ui.selected_province = 0;
                if (f.front_key != null_entity)
                {
                    ui.selected_entity       = null_entity;
                    ui.selected_front_nation = viewing_nation(w);
                    ui.selected_front_key    = f.front_key;
                }
                else
                {
                    ui.clear_front_selection();
                    ui.selected_entity = f.enemy;
                }
            }
            if (press == 2)
                navigate_to_front(w, ui, f);
            ImGui::PopID();
        }

        draw_canvas_pins(w, ui, inner_w, disp);

        // --- The player's pins, in pin order ---
        entity_id select = null_entity, go = null_entity;
        for (std::size_t i = 0; i < ps.pins.size(); ++i)
        {
            const entity_id id = ps.pins[i];
            const bool army = w.army_groups.count(id) != 0; // BL-1737
            const selection_kind k = army ? selection_kind::none : selection_kind_of(w, id);
            ImGui::PushID(static_cast<int>(i));
            const card_frame cf = begin_card(inner_w);
            const ImVec2 gp = ImGui::GetCursorScreenPos();
            const float  lh = ImGui::GetTextLineHeight();
            if (army)
                icons::helmet(dl, { gp.x + k_glyph_r, gp.y + lh * 0.5f }, k_glyph_r, palette::selection);
            else
                kind_glyph(w, dl, k, id, { gp.x + k_glyph_r, gp.y + lh * 0.5f }, k_glyph_r);
            ImGui::Dummy({ k_glyph_r * 2.0f + 4.0f, lh });
            ImGui::SameLine();
            ImGui::TextDisabled("%s", army ? "Army group" : kind_word(k));
            ImGui::SameLine(inner_w - k_card_pad * 2.0f - k_glyph_r * 2.0f);
            {
                const ImVec2 pp = ImGui::GetCursorScreenPos();
                icons::pin(dl, { pp.x + k_glyph_r, pp.y + lh * 0.5f }, k_glyph_r * 0.8f, palette::pinned);
                ImGui::Dummy({ k_glyph_r * 2.0f, lh });
            }
            const float max_h = lh * k_card_max_lines + ImGui::GetStyle().ItemSpacing.y * k_card_max_lines;
            ImGui::SetNextWindowSizeConstraints({ 0.0f, 0.0f }, { inner_w - k_card_pad * 2.0f, max_h });
            if (ImGui::BeginChild("##stat", { inner_w - k_card_pad * 2.0f, 0.0f },
                                  ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                                      | ImGuiWindowFlags_NoBackground))
            {
                if (army)
                {
                    // BL-1737: the group's ledger row, as a watch card.
                    const army_group_stats st = army_group_stats_of(w, id);
                    ImGui::TextUnformatted(st.name.c_str());
                    ImGui::TextDisabled("%d unit%s · %d tile%s", st.units, st.units == 1 ? "" : "s",
                                        st.tiles, st.tiles == 1 ? "" : "s");
                    ImGui::TextDisabled("Men %lld / %lld", st.men, st.establishment);
                    if (!st.front.empty())
                        ImGui::TextDisabled("Front: %s", st.front.c_str());
                }
                else
                switch (k)
                {
                    case selection_kind::body:     draw_body_summary(w, ui, id); break;
                    case selection_kind::tile:     draw_tile_summary(w, id);     break;
                    case selection_kind::building: draw_building_summary(w, id); break;
                    case selection_kind::market:   draw_market_summary(w, id);   break;
                    case selection_kind::unit:     draw_unit_summary(w, id);     break;
                    case selection_kind::nation:   draw_nation_summary(w, id);   break;
                    default:                       ImGui::TextDisabled("\xe2\x80\x94"); break;
                }
            }
            ImGui::EndChild();
            pinned_items_state::card c;
            c.id = id;
            const bool  lit  = army ? id == ui.selection_army_group : id == ui.selected_entity;
            const ImU32 edge = lit ? palette::selection : IM_COL32(80, 84, 100, 255);
            const int press2 = end_card(cf, edge, c);
            ps.drawn.cards.push_back(c);
            if (press2 == 1)
                select = id;
            else if (press2 == 2)
                go = id;
            ImGui::PopID();
        }
        // A press on a pin selects it as a canvas press would: the band then has
        // one thing to draw (no battle, front, deposit, plate or convoy beside it).
        const entity_id pick = go != null_entity ? go : select;
        if (pick != null_entity && w.army_groups.count(pick) != 0)
            select_army_group(w, ui, pick); // BL-1737: the group's card
        else if (pick != null_entity)
        {
            ui.clear_convoy_selection();
            ui.clear_front_selection();
            ui.clear_lens_region_selection();
            ui.selected_convoy   = 0;
            ui.selected_entity   = pick;
            ui.selected_province = w.tiles.count(pick) ? w.provinces.province_of(pick) : 0u;
        }
        if (go != null_entity)
            navigate_to_pin(w, ui, go);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

float pin_header_reserve()
{
    // The toggle is one frame-height square, set 4 px left of 'go to' (or of the
    // anchor a header-less card names) — see draw_pin_toggle's placement below.
    return ImGui::GetFrameHeight() + 4.0f + ImGui::GetStyle().ItemSpacing.x;
}

void draw_pin_toggle(const world& w, ui_state& ui, ImVec2 band_origin, ImVec2 band_size)
{
    ui.pinned.drawn.toggle_x = ui.pinned.drawn.toggle_y = -1.0f;
    ui.pinned.drawn.toggle_on = false;
    ui.pinned.drawn.toggle_subject = null_entity;
    // A layout with no header row (the tile element) names its own row end this
    // frame; read and clear it whether or not the toggle draws.
    const float ax = ui.pinned.header_anchor_x, ay = ui.pinned.header_anchor_y;
    ui.pinned.header_anchor_x = ui.pinned.header_anchor_y = -1.0f;
    const entity_id subject = pin_subject(w, ui);
    if (subject == null_entity)
        return;

    // On the header row (the band's 10 px padding down), immediately LEFT of the
    // header's 'go to' button, which every entity layout with a header ends its row
    // with at the band's right edge: one frame-height square plus the band padding
    // and the scrollbar gutter the content leaves. The two never overlap.
    const float  size  = ImGui::GetFrameHeight();
    const float  pad   = 10.0f; // selection_card.cpp kPad
    const float  go_w  = size + ImGui::GetStyle().ScrollbarSize; // the go-to square + gutter
    ImVec2 pos = { band_origin.x + band_size.x - pad - go_w - 4.0f - size, band_origin.y + pad };
    if (ax >= 0.0f)
        pos = { ax - size, ay - 2.0f };
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize({ size, size }, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
                                     | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings
                                     | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoFocusOnAppearing
                                     | ImGuiWindowFlags_NoBackground;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##pin_toggle", nullptr, flags))
    {
        const bool on = is_pinned(ui, subject);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton("##pin", { size, size });
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p1 = { p0.x + size, p0.y + size };
        dl->AddRectFilled(p0, p1, on ? IM_COL32(70, 58, 30, 255) : (hov ? IM_COL32(52, 56, 72, 255)
                                                                         : IM_COL32(34, 36, 48, 255)), 4.0f);
        dl->AddRect(p0, p1, on ? palette::pinned : IM_COL32(90, 95, 110, 255), 4.0f);
        icons::pin(dl, { (p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f }, size * 0.34f,
                   on ? palette::pinned : IM_COL32(170, 175, 190, 255));
        if (hov)
            ImGui::SetTooltip(on ? "Unpin: take this off the watch list."
                                 : "Pin: keep this on the watch list, right of the canvas.");
        if (pressed)
            toggle_pin(ui, subject);
        ui.pinned.drawn.toggle_x = (p0.x + p1.x) * 0.5f;
        ui.pinned.drawn.toggle_y = (p0.y + p1.y) * 0.5f;
        ui.pinned.drawn.toggle_on = is_pinned(ui, subject);
        ui.pinned.drawn.toggle_subject = subject;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace ui
