#include "battle_viewer.hpp"

#include "core/battle_dispatch_text.hpp" // battle_phase_word - the card's word
#include "player_side.hpp"
#include "presentation.hpp"              // terrain_name, landform_name
#include "selection_panel.hpp"           // unit_roster_display_name
#include "ui_scale.hpp"                  // px
#include "ui_state.hpp"
#include "unit_art.hpp"
#include "world/battle_system.hpp" // active_battle, quote_withdrawal, read_battle_phase, battle_day
#include "world/province.hpp"      // province_display_name
#include "world/unit_designs.hpp"  // unit_land_class
#include "world/unit_roster.hpp"   // unit_element_noun
#include "world/world.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace ui {

namespace {

// The player's side and the other, as the viewer tints them (the readiness curves and
// the side headings). Not identity colours: a fight has exactly two sides, ours and theirs.
constexpr ImU32 k_ours   = IM_COL32(120, 170, 235, 255);
constexpr ImU32 k_theirs = IM_COL32(235, 120,  95, 255);
constexpr ImU32 k_dug_in = IM_COL32(200, 180, 120,  38);

const active_battle* live_battle(const world& w, const battle_viewer_state& v)
{
    for (const active_battle& b : w.battles)
        if (b.tile == v.tile && b.attacker == v.attacker && b.defender == v.defender)
            return &b;
    return nullptr;
}

battle_viewer_state::unit_info* find_unit(battle_viewer_state& v, entity_id id)
{
    for (battle_viewer_state::unit_info& u : v.units)
        if (u.id == id)
            return &u;
    return nullptr;
}

/// The record's units, kept in first-seen order, with what the viewer needs once a unit
/// is gone. Refreshed from the live units while they stand.
void note_units(const world& w, battle_viewer_state& v, const active_battle* b)
{
    // Only the days not yet walked: the record only grows (a concluded copy replaces it
    // whole, and resets the count).
    if (v.units_noted > v.days.size())
        v.units_noted = 0;
    for (std::size_t k = v.units_noted; k < v.days.size(); ++k)
        for (const battle_day_unit& du : v.days[k].units)
        {
            battle_viewer_state::unit_info* ui = find_unit(v, du.unit);
            if (ui == nullptr)
            {
                v.units.push_back({});
                ui       = &v.units.back();
                ui->id   = du.unit;
                ui->side = du.side;
            }
            // What the viewer needs of a unit, read ONCE, the first frame it is seen alive:
            // its class, type and nouns do not change in a fight, and whether it joined from
            // beside is decided by where it stood when it entered (a defender that retreats
            // later stands off the tile, and has not "joined").
            if (ui->type_known)
                continue;
            const auto it = w.units.find(du.unit);
            if (it == w.units.end())
                continue;
            const unit_component& u = it->second;
            ui->type_known = true;
            ui->cls       = static_cast<uint8_t>(unit_land_class(u));
            ui->type      = u.type;
            ui->noun_one  = unit_element_noun(u, 1);
            ui->noun_many = unit_element_noun(u, 2);
            if (b != nullptr)
            {
                // JOINED FROM AN ADJACENT TILE: an attacker not in the stack whose march
                // made the attack, or a defender standing off the defended tile.
                if (du.side == 0)
                    ui->joined = !b->attacking_units.empty()
                              && std::find(b->attacking_units.begin(), b->attacking_units.end(), du.unit)
                                     == b->attacking_units.end();
                else
                    ui->joined = u.position != b->tile;
            }
        }
    v.units_noted = v.days.size();
}

/// How long a hit's smoke lasts, in seconds.
constexpr float k_smoke_life = 1.6f;

/// A hit's smoke (Ben, 2026-11-27): three puffs rising from the tile's bottom-right
/// corner, growing and fading over `k_smoke_life`. @p heavy (men lost, not only
/// readiness) is darker and opens on an ember. @p age < 0 draws nothing.
void draw_smoke(ImDrawList* dl, ImVec2 p, ImVec2 q, float age, bool heavy)
{
    if (age < 0.0f || age >= k_smoke_life)
        return;
    const float w = q.x - p.x;
    const ImVec2 base{ q.x - w * 0.2f, q.y - w * 0.22f };
    if (heavy && age < 0.3f)
    {
        const float f = 1.0f - age / 0.3f;
        dl->AddCircleFilled(base, w * 0.09f * f + 1.0f, IM_COL32(255, 160, 70, static_cast<int>(230 * f)), 12);
    }
    for (int i = 0; i < 3; ++i)
    {
        const float t = (age - 0.2f * static_cast<float>(i)) / (k_smoke_life - 0.4f);
        if (t <= 0.0f || t >= 1.0f)
            continue;
        const float rise  = t * w * 0.42f;
        const float drift = -t * w * 0.1f + static_cast<float>(i - 1) * w * 0.05f;
        const float r     = w * (0.06f + 0.12f * t);
        const int   alpha = static_cast<int>(175.0f * (1.0f - t) * std::min(1.0f, t * 6.0f));
        const int   g     = heavy ? 75 : 160;
        dl->AddCircleFilled({ base.x + drift, base.y - rise }, r, IM_COL32(g, g, g + 6, alpha), 14);
    }
}

/// One sub-unit's tile: its class's image, its readiness bar, and its state - solid in
/// the line, a faded dashed outline pulled outward once fallen back, faded and crossed
/// out once destroyed. Hits are never drawn between the sides; a sub-unit hit on the day
/// shown puffs smoke from its corner (@p smoke_age, < 0 for none).
void draw_sub_tile(ImDrawList* dl, ImVec2 p, ImVec2 sz, const unit_art& art, const sub_unit_state& s,
                   ImU32 side_col, float smoke_age, bool heavy)
{
    const sub_unit_line st = sub_unit_status(s);
    const float alpha = st == sub_unit_line::in_line ? 1.0f : st == sub_unit_line::fallen_back ? 0.45f : 0.28f;
    const auto a = [&](ImU32 c) {
        const int al = static_cast<int>(((c >> IM_COL32_A_SHIFT) & 0xFF) * alpha);
        return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(al) << IM_COL32_A_SHIFT);
    };
    const ImVec2 q{ p.x + sz.x, p.y + sz.y };
    const float bar_h = px(4.0f);
    dl->AddRectFilled(p, q, a(IM_COL32(22, 25, 32, 255)), 2.0f);
    const ImVec2 img_q{ q.x, q.y - bar_h - px(2.0f) };
    if (art.tex != nullptr && art.width > 0 && art.height > 0)
    {
        const float sc = std::min((img_q.x - p.x - 2.0f) / static_cast<float>(art.width),
                                  (img_q.y - p.y - 2.0f) / static_cast<float>(art.height));
        const float iw = static_cast<float>(art.width) * sc, ih = static_cast<float>(art.height) * sc;
        const ImVec2 i0{ p.x + (sz.x - iw) * 0.5f, p.y + ((img_q.y - p.y) - ih) * 0.5f };
        dl->AddImage(reinterpret_cast<ImTextureID>(art.tex), i0, { i0.x + iw, i0.y + ih },
                     { 0, 0 }, { 1, 1 }, a(IM_COL32(255, 255, 255, 255)));
    }
    else
    {
        dl->AddRectFilled({ p.x + sz.x * 0.3f, p.y + sz.y * 0.15f }, { p.x + sz.x * 0.7f, img_q.y - 2.0f },
                          a(IM_COL32(150, 160, 175, 255)), 2.0f);
    }
    // The readiness bar.
    const float r = s.elements > 0 ? std::clamp(sub_unit_readiness(s) / 1000.0f, 0.0f, 1.0f) : 0.0f;
    const ImVec2 b0{ p.x + 2.0f, q.y - bar_h - 1.0f };
    const ImVec2 b1{ q.x - 2.0f, q.y - 1.0f };
    dl->AddRectFilled(b0, b1, a(IM_COL32(50, 52, 60, 255)));
    if (r > 0.0f)
        dl->AddRectFilled(b0, { b0.x + (b1.x - b0.x) * r, b1.y }, a(palette::unit_hp));

    if (st == sub_unit_line::in_line)
        dl->AddRect(p, q, side_col, 2.0f, 0, 1.5f);
    else if (st == sub_unit_line::fallen_back)
    {
        // Dashed: six-pixel dashes round the rim.
        const float dash = px(4.0f), gap = px(3.0f);
        const ImVec2 c[5] = { p, { q.x, p.y }, q, { p.x, q.y }, p };
        for (int e = 0; e < 4; ++e)
        {
            const float dx = c[e + 1].x - c[e].x, dy = c[e + 1].y - c[e].y;
            const float len = std::sqrt(dx * dx + dy * dy);
            for (float t = 0.0f; t < len; t += dash + gap)
            {
                const float t1 = std::min(len, t + dash);
                dl->AddLine({ c[e].x + dx * t / len, c[e].y + dy * t / len },
                            { c[e].x + dx * t1 / len, c[e].y + dy * t1 / len }, a(side_col), 1.2f);
            }
        }
    }
    else
    {
        const ImU32 x = IM_COL32(200, 80, 70, 200);
        dl->AddLine({ p.x + 3, p.y + 3 }, { q.x - 3, q.y - 3 }, x, 2.0f);
        dl->AddLine({ q.x - 3, p.y + 3 }, { p.x + 3, q.y - 3 }, x, 2.0f);
    }
    draw_smoke(dl, p, q, smoke_age, heavy);
}

/// The units of one side on day @p k: each a labelled block of its sub-units in rows of
/// five, front sub-units nearest the centre. @p left mirrors the block. A unit the record
/// named on an earlier day and no longer does is drawn as its last sub-units, out of the line.
void draw_side(battle_viewer_state& v, int k, uint8_t side, bool left, ImU32 side_col, bool redacted,
               float smoke_age)
{
    if (redacted)
    {
        ImGui::TextDisabled("Composition unknown — a rival's forces are not yours to count.");
        return;
    }
    // A tile fills the side's width, five to a row (Ben, 2026-11-27: larger sub-units),
    // between 34 and 64 px wide, a little taller than wide.
    const float pad = px(4.0f), pull = px(6.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float tile_w = std::clamp((avail - 4.0f * pad - pull - px(2.0f)) / 5.0f, px(34.0f), px(64.0f));
    const float tile_h = tile_w * 1.18f;
    const float block_w = 5.0f * tile_w + 4.0f * pad + pull;
    int drawn = 0;
    for (const battle_viewer_state::unit_info& ui : v.units)
    {
        if (ui.side != side)
            continue;
        // The unit's sub-units on day k, or its last known ones.
        const std::vector<sub_unit_state>* subs = nullptr;
        bool gone = false;
        for (int d = 0; d <= k && d < static_cast<int>(v.days.size()); ++d)
            for (const battle_day_unit& du : v.days[static_cast<std::size_t>(d)].units)
                if (du.unit == ui.id)
                {
                    subs = &du.subs;
                    gone = (d != k);
                }
        if (subs == nullptr)
            continue; // not in the fight yet on this day
        // A unit the record no longer names left the field (a retreat): its last sub-units,
        // out of the line. One a battle killed already reads destroyed (no elements).
        std::vector<sub_unit_state> shown = *subs;
        if (gone)
            for (sub_unit_state& s : shown) s.pool = 0;
        // The day before's sub-units, for the smoke: one that lost readiness or men today.
        const std::vector<sub_unit_state>* before = nullptr;
        if (!gone && k > 0)
            for (const battle_day_unit& du : v.days[static_cast<std::size_t>(k - 1)].units)
                if (du.unit == ui.id)
                    before = &du.subs;

        ++drawn;
        int elements = 0;
        for (const sub_unit_state& s : shown) elements += s.elements;
        const std::string name = unit_roster_display_name(ui.type);
        const float x0 = ImGui::GetCursorScreenPos().x + (left ? std::max(0.0f, avail - block_w) : 0.0f);
        ImGui::SetCursorScreenPos({ x0, ImGui::GetCursorScreenPos().y });
        ImGui::Text("%s  %d %s", name.c_str(), elements,
                    elements == 1 ? ui.noun_one.c_str() : ui.noun_many.c_str());
        if (ui.joined)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(joined from beside)");
        }
        if (gone && elements > 0)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(left the field)");
        }
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const int n = static_cast<int>(shown.size());
        const int rows = (n + 4) / 5;
        const unit_art& art = unit_art_for(static_cast<land_class>(ui.cls));
        for (int i = 0; i < n; ++i)
        {
            const int col = left ? 4 - (i % 5) : (i % 5);
            const int row = i / 5;
            float x = x0 + (left ? pull : 0.0f) + static_cast<float>(col) * (tile_w + pad);
            const float y = o.y + static_cast<float>(row) * (tile_h + pad);
            if (sub_unit_status(shown[static_cast<std::size_t>(i)]) == sub_unit_line::fallen_back)
                x += left ? -pull : pull; // pulled outward, away from the centre
            const sub_unit_state& now = shown[static_cast<std::size_t>(i)];
            float age = -1.0f;
            bool  heavy = false;
            if (before != nullptr && static_cast<std::size_t>(i) < before->size())
            {
                const sub_unit_state& was = (*before)[static_cast<std::size_t>(i)];
                heavy = now.elements < was.elements;
                if (heavy || now.pool < was.pool)
                    age = smoke_age;
            }
            draw_sub_tile(dl, { x, y }, { tile_w, tile_h }, art, now, side_col, age, heavy);
            if (ImGui::IsMouseHoveringRect({ x, y }, { x + tile_w, y + tile_h }))
            {
                const sub_unit_state& s = shown[static_cast<std::size_t>(i)];
                const sub_unit_line st = sub_unit_status(s);
                ImGui::BeginTooltip();
                ImGui::Text("%s - sub-unit %d of %d", name.c_str(), i + 1, n);
                ImGui::Text("%d %s, readiness %d%%", s.elements,
                            s.elements == 1 ? ui.noun_one.c_str() : ui.noun_many.c_str(),
                            s.elements > 0 ? sub_unit_readiness(s) / 10 : 0);
                ImGui::TextDisabled("%s", st == sub_unit_line::in_line ? "In the line"
                                          : st == sub_unit_line::fallen_back ? "Fallen back"
                                                                             : "Destroyed");
                ImGui::EndTooltip();
            }
        }
        ImGui::Dummy({ block_w, static_cast<float>(rows) * (tile_h + pad) + pad });
    }
    if (drawn == 0)
        ImGui::TextDisabled("No units in the record yet.");
}

} // namespace

void toggle_battle_viewer(ui_state& ui, entity_id tile, entity_id attacker, entity_id defender,
                          ImVec2 anchor)
{
    battle_viewer_state& v = ui.battle_viewer;
    // A viewer still open on a CONCLUDED fight is not this mark's: a new battle with the same
    // key opens fresh rather than closing the old one.
    if (v.open && !v.concluded && v.tile == tile && v.attacker == attacker && v.defender == defender)
    {
        v.open = false;
        return;
    }
    v = battle_viewer_state{};
    v.open     = true;
    v.tile     = tile;
    v.attacker = attacker;
    v.defender = defender;
    v.anchor   = anchor;
    v.place    = true;
}

void battle_viewer_note_dispatches(ui_state& ui, const std::vector<battle_dispatch>& dispatches)
{
    battle_viewer_state& v = ui.battle_viewer;
    if (!v.open || v.concluded)
        return;
    for (const battle_dispatch& d : dispatches)
    {
        if (d.tile != v.tile || d.attacker != v.attacker || d.defender != v.defender
            || d.end == campaign_battle_end::in_progress)
            continue;
        v.concluded     = true;
        v.field_held_by = d.field_held_by;
        v.broke_off     = d.phase == battle_phase::broke_off;
        if (!d.days.empty())
        {
            v.days = d.days;
            v.units_noted = 0;
        }
        return;
    }
}

void draw_battle_viewer(const world& w, const recipe_registry& reg, ui_state& ui)
{
    (void)reg;
    battle_viewer_state& v = ui.battle_viewer;
    if (!v.open)
        return;

    const active_battle* b = v.concluded ? nullptr : live_battle(w, v);
    if (b != nullptr)
    {
        v.province = b->province;
        if (v.days.size() != b->days.size() || (!b->days.empty() && !(v.days.back() == b->days.back())))
        {
            if (b->days.size() < v.days.size())
                v.units_noted = 0;
            v.days = b->days;
        }
    }
    else if (!v.concluded)
        v.concluded = true; // gone with no dispatch seen (a load, a skipped hook): its last copy stands
    note_units(w, v, b);

    const bool player_attacks = is_player_side(w, v.attacker);
    const bool mine = player_attacks || is_player_side(w, v.defender);
    const bool show_all = mine || (ui.spectating && ui.god_view);
    // Ours on the left: the player's side, or the attacker when watching a rival fight.
    const uint8_t left_side = (mine && !player_attacks) ? 1 : 0;

    if (v.place)
    {
        // Open BESIDE the mark, never over it: the re-press that closes the viewer must reach
        // the mark. Take the side with more room; shrink to fit it rather than cover the mark.
        v.place = false;
        const ImGuiViewport* mv  = ImGui::GetMainViewport();
        const ImVec2 lo{ mv->WorkPos.x, mv->WorkPos.y };
        const ImVec2 hi{ mv->WorkPos.x + mv->WorkSize.x, mv->WorkPos.y + mv->WorkSize.y };
        const float  gap   = px(28.0f);
        const float  want_w = px(900.0f), want_h = px(640.0f);
        const float  min_w  = px(440.0f), min_h  = px(300.0f);
        const float  room_r = hi.x - (v.anchor.x + gap), room_l = (v.anchor.x - gap) - lo.x;
        const float  room_d = hi.y - (v.anchor.y + gap), room_u = (v.anchor.y - gap) - lo.y;
        const float  h = std::min(want_h, hi.y - lo.y);
        const float  w = std::min(want_w, hi.x - lo.x);
        ImVec2 pos, size;
        if (std::max(room_r, room_l) >= min_w)
        {
            const bool right = room_r >= room_l;
            size = { std::min(want_w, right ? room_r : room_l), h };
            pos.x = right ? v.anchor.x + gap : v.anchor.x - gap - size.x;
            pos.y = std::clamp(v.anchor.y - size.y * 0.5f, lo.y, std::max(lo.y, hi.y - size.y));
        }
        else
        {
            const bool down = room_d >= room_u;
            size = { w, std::max(min_h, std::min(want_h, down ? room_d : room_u)) };
            pos.y = down ? v.anchor.y + gap : v.anchor.y - gap - size.y;
            pos.x = std::clamp(v.anchor.x - size.x * 0.5f, lo.x, std::max(lo.x, hi.x - size.x));
        }
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    }
    else
    {
        ImGui::SetNextWindowSize({ px(900.0f), px(640.0f) }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver,
                                { 0.5f, 0.5f });
    }
    bool open = true;
    if (!ImGui::Begin("Battle###battle_viewer", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        v.open = open;
        return;
    }

    const int n_days = static_cast<int>(v.days.size());
    if (v.shown >= n_days) v.shown = n_days - 1;
    // PLAY: one or five days a second; at the live end it follows today.
    if (v.playing && n_days > 0)
    {
        v.play_carry += static_cast<double>(ImGui::GetIO().DeltaTime) * v.speed;
        int k = v.shown < 0 ? n_days - 1 : v.shown;
        while (v.play_carry >= 1.0)
        {
            v.play_carry -= 1.0;
            ++k;
        }
        if (k >= n_days - 1)
        {
            k = n_days - 1;
            v.playing = false;
            v.shown = -1;
        }
        else
            v.shown = k;
    }
    const int k = v.shown < 0 ? n_days - 1 : v.shown;
    // The smoke restarts whenever the day shown changes (a new day at the live end, a step,
    // a scrub, play).
    if (k != v.smoke_day)
    {
        v.smoke_day = k;
        v.smoke_t0  = ImGui::GetTime();
    }
    const float smoke_age = static_cast<float>(ImGui::GetTime() - v.smoke_t0);

    // --- the header -------------------------------------------------------
    const auto tt = w.tiles.find(v.tile);
    const std::string where = v.province != 0 ? province_display_name(w, v.province) : std::string("—");
    std::string ground = "—";
    if (tt != w.tiles.end())
        ground = std::string(landform_name(tt->second.landform)) + ", " + terrain_name(tt->second);
    ImGui::Text("%s", where.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ground.c_str());
    if (mine)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("· You %s", player_attacks ? "attack" : "defend");
    }
    ImGui::SameLine();
    const campaign_battle_params params{};
    if (b != nullptr)
        ImGui::Text("· %s", battle_phase_word(read_battle_phase(*b, 0, 0, params)));
    else
        ImGui::Text("· %s", battle_phase_word(v.broke_off ? battle_phase::broke_off : battle_phase::concluded));
    ImGui::SameLine();
    ImGui::TextDisabled("· day %d of %d", k + 1, std::max(1, n_days));
    if (v.concluded)
    {
        const char* who = v.field_held_by != null_entity ? owner_display_name(w, v.field_held_by) : nullptr;
        if (v.field_held_by != null_entity && is_player_side(w, v.field_held_by))
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(k_ours), "Ended: you hold the field.");
        else if (who != nullptr)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(k_theirs), "Ended: %s holds the field.", who);
        else
            ImGui::TextDisabled("Ended.");
    }
    ImGui::Separator();

    // --- the two sides ----------------------------------------------------
    const float side_h = std::max(px(120.0f), ImGui::GetContentRegionAvail().y - px(170.0f));
    const float half = ImGui::GetContentRegionAvail().x * 0.5f - px(4.0f);
    const auto side_name = [&](uint8_t side) {
        const entity_id who = side == 0 ? v.attacker : v.defender;
        if (is_player_side(w, who)) return std::string("Your forces");
        const char* n = owner_display_name(w, who);
        return std::string(n != nullptr ? n : "Them");
    };
    for (int s = 0; s < 2; ++s)
    {
        const uint8_t side = s == 0 ? left_side : static_cast<uint8_t>(1 - left_side);
        const bool ours = mine ? is_player_side(w, side == 0 ? v.attacker : v.defender) : side == 0;
        if (s == 1) ImGui::SameLine();
        ImGui::BeginChild(s == 0 ? "left_side" : "right_side", { half, side_h }, ImGuiChildFlags_Borders);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ours ? k_ours : k_theirs), "%s",
                           side_name(side).c_str());
        if (n_days > 0)
            draw_side(v, k, side, s == 0, ours ? k_ours : k_theirs, !show_all && !ours, smoke_age);
        else
            ImGui::TextDisabled("The first day is still to be fought.");
        ImGui::EndChild();
    }

    // --- the timeline -------------------------------------------------------
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float wd = ImGui::GetContentRegionAvail().x, ht = px(64.0f);
        const ImVec2 q{ p.x + wd, p.y + ht };
        dl->AddRectFilled(p, q, IM_COL32(18, 20, 26, 255), 3.0f);
        if (n_days > 0)
        {
            const float step = n_days > 1 ? wd / static_cast<float>(n_days - 1) : 0.0f;
            const auto xat = [&](int d) { return n_days > 1 ? p.x + step * static_cast<float>(d) : p.x + wd * 0.5f; };
            for (int d = 0; d < n_days; ++d) // the dug-in days, shaded
                if (v.days[static_cast<std::size_t>(d)].entrenched != 0)
                {
                    const float x = xat(d), hw = std::max(1.0f, step * 0.5f);
                    dl->AddRectFilled({ x - hw, p.y }, { x + hw, q.y }, k_dug_in);
                }
            for (int s = 0; s < 2; ++s)
            {
                const bool atk = s == 0;
                const bool ours = mine ? is_player_side(w, atk ? v.attacker : v.defender) : atk;
                ImVec2 prev{};
                for (int d = 0; d < n_days; ++d)
                {
                    const battle_day_record& r = v.days[static_cast<std::size_t>(d)];
                    const float val = (atk ? r.attacker_readiness : r.defender_readiness) / 1000.0f;
                    const ImVec2 pt{ xat(d), q.y - 3.0f - (ht - 6.0f) * std::clamp(val, 0.0f, 1.0f) };
                    if (d > 0)
                        dl->AddLine(prev, pt, ours ? k_ours : k_theirs, 2.0f);
                    prev = pt;
                }
            }
            const float cx = xat(k);
            dl->AddLine({ cx, p.y }, { cx, q.y }, IM_COL32(255, 255, 255, 180), 1.0f);
        }
        ImGui::InvisibleButton("##battle_timeline", { wd, ht });
        if (ImGui::IsItemActive() && n_days > 1)
        {
            const float f = std::clamp((ImGui::GetIO().MousePos.x - p.x) / wd, 0.0f, 1.0f);
            const int d = static_cast<int>(std::lround(f * static_cast<float>(n_days - 1)));
            v.shown = (d >= n_days - 1 && !v.concluded) ? -1 : d;
            v.playing = false;
        }
    }
    {
        ImGui::BeginDisabled(n_days < 2);
        if (ImGui::ArrowButton("##day_back", ImGuiDir_Left) && k > 0)
        {
            v.shown = k - 1;
            v.playing = false;
        }
        ImGui::SameLine();
        if (ImGui::Button(v.playing ? "Pause" : "Play"))
        {
            v.playing = !v.playing;
            if (v.playing && k >= n_days - 1)
                v.shown = 0; // play from the first day when at the end
            v.play_carry = 0.0;
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("##day_fwd", ImGuiDir_Right) && k < n_days - 1)
        {
            v.shown = (k + 1 >= n_days - 1) ? -1 : k + 1;
            v.playing = false;
        }
        ImGui::SameLine();
        if (ImGui::Button(v.speed == 1 ? "1 day/s" : "5 days/s"))
            v.speed = v.speed == 1 ? 5 : 1;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (v.shown < 0 && !v.concluded)
            ImGui::TextDisabled("Following today");
        else if (ImGui::SmallButton(v.concluded ? "Last day" : "Today"))
        {
            v.shown = -1;
            v.playing = false;
        }
    }

    // --- the figures --------------------------------------------------------
    if (n_days > 0)
    {
        const battle_day_record& r = v.days[static_cast<std::size_t>(k)];
        const bool ours_atk = mine ? player_attacks : true;
        const int our_r   = ours_atk ? r.attacker_readiness : r.defender_readiness;
        const int their_r = ours_atk ? r.defender_readiness : r.attacker_readiness;
        const int our_l   = ours_atk ? r.attacker_lost : r.defender_lost;
        const int their_l = ours_atk ? r.defender_lost : r.attacker_lost;
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(k_ours), "%s readiness %d%%, %d men lost",
                           mine ? "Yours:" : "Attacker:", our_r / 10, our_l);
        ImGui::SameLine();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(k_theirs), "   %s readiness %d%%, %d men lost",
                           mine ? "Theirs:" : "Defender:", their_r / 10, their_l);
    }
    if (b != nullptr && mine)
    {
        // The card's own number (quote_withdrawal), never recomputed: the Withdraw press
        // stays on the card, the one place that spends men.
        const withdrawal_price q = quote_withdrawal(
            *b, player_attacks ? withdrawing_side::attacker : withdrawing_side::defender, params);
        ImGui::TextDisabled("Withdrawing now costs %.1f%% of your force (base %.1f + %d days %.1f + pursuit %.1f)",
                            q.total / 10.0f, q.base / 10.0f, b->state.rounds_fought, q.per_round / 10.0f,
                            q.pursuit / 10.0f);
    }

    ImGui::End();
    v.open = open;
}

} // namespace ui
