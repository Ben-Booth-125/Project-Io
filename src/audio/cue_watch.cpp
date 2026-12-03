#include "cue_watch.hpp"

#include "mixer.hpp"
#include "ui_cues.hpp"

#include "ui/alerts.hpp"
#include "ui/construction_panel.hpp"
#include "ui/ui_state.hpp"
#include "world/space_assets.hpp"
#include "world/space_units.hpp"

#include <imgui.h>

#include <algorithm>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace audio
{
namespace
{

/// The ledger flags as one mask, so an open or a close is one diff (nav_pane.cpp's
/// close_all_panels lists the same set).
std::uint32_t ledger_mask(const ui_state& ui)
{
    const bool flags[] = {
        ui.show_corporation_panel, ui.show_balance_ledger, ui.show_market_ledger,
        ui.show_convoys_ledger, ui.show_military_ledger, ui.show_diplomacy_ledger,
        ui.show_space_ledger, ui.show_construction_panel, ui.show_tile_ledger,
        ui.show_generation_ledger, ui.show_decision_feed, ui.show_strategy_readout,
        ui.show_tech_tree,
    };
    std::uint32_t m = 0;
    for (std::size_t i = 0; i < std::size(flags); ++i)
        if (flags[i]) m |= 1u << i;
    return m;
}

/// The alert's severity tier (SOUND.md § 3: per tier, not per kind).
const char* alert_cue(ui::alert_kind k)
{
    switch (k)
    {
    case ui::alert_kind::wars:                 return "alert_high";
    // Silent (Ben, 2026-11-25: "remove the 'Runway Nmo' sound ... it's not useful").
    case ui::alert_kind::low_runway:           return nullptr;
    case ui::alert_kind::research_not_set:     return "alert_low";
    default:                                   return "alert_mid";
    }
}

entity_id tile_body(const world& w, entity_id tile)
{
    auto it = w.tiles.find(tile);
    return it == w.tiles.end() ? null_entity : it->second.body;
}

std::size_t tech_held(const world& w, entity_id nation)
{
    auto it = w.nation_tech.find(nation);
    return it == w.nation_tech.end() ? 0 : it->second.held.count() + it->second.es_held.count();
}

} // namespace

bool cue_watch::on_canvas(const world& w, const ui_state& ui, entity_id body) const
{
    if (body == null_entity) return false;
    switch (ui.primary_level)
    {
    case canvas_level::solar: return true;
    case canvas_level::circumplanetary:
    {
        if (body == ui.active_body) return true;
        auto it = w.bodies.find(body);
        return it != w.bodies.end() && it->second.parent == ui.active_body;
    }
    default: return body == ui.active_body;
    }
}

bool cue_watch::generic_press_this_frame()
{
    // A button fires on release: last frame's active item, released this frame while still
    // hovered. Canvas input is not an ImGui item, so the map's own clicks never count.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left)
        && g.ActiveIdPreviousFrame != 0 && g.ActiveId == 0
        && g.HoveredId == g.ActiveIdPreviousFrame;
}

const char* cue_watch::press_down_cue()
{
    // Down, not release (Ben, 2026-11-25): an item made active this frame by a fresh click.
    // A press on a window's empty ground makes its move id active; that is no press.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left) || g.ActiveId == 0 || !g.ActiveIdIsJustActivated)
        return nullptr;
    if (g.ActiveIdWindow != nullptr && g.ActiveId == g.ActiveIdWindow->MoveId)
        return nullptr;
    if (const char* hint = hinted_cue(g.ActiveId)) return hint;
    return "ui_press";
}

bool cue_watch::disabled_click_this_frame()
{
    // A click on a disabled button: ImGui swallows it, but flags the item it discarded.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    return ImGui::IsMouseClicked(ImGuiMouseButton_Left) && g.HoveredIdIsDisabled;
}

void cue_watch::observe(const frame_view& f, mixer& mx, std::uint64_t now_ms)
{
    if (!f.w || !f.ui) return;
    const world&    w  = *f.w;
    const ui_state& ui = *f.ui;
    const entity_id me = player_nation(w);
    std::vector<const char*> cues;
    auto fire = [&](const char* c) { if (m_armed) cues.push_back(c); };

    // ---- UI: ledgers, the overlay toggle, the presses only the UI can name ----------------
    std::vector<std::string> ui_notes;
    ui_notes.swap(ui_cue_notes());
    bool ui_claimed = !ui_notes.empty();

    // THE PRESS SOUNDS ON MOUSE DOWN (Ben, 2026-11-25). The control's own hint names what the
    // press will do; the state change it causes on release is then silent, so one press is one
    // cue. The gesture ends the frame after the release, so a key (Esc, the speed keys) still
    // sounds its change. A refusal still sounds: the sim answers it after the press.
    if (const char* down = press_down_cue())
    {
        fire(down);
        m_gesture = true;
    }
    else if (m_gesture && !ImGui::IsMouseDown(ImGuiMouseButton_Left)
             && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        m_gesture = false;
    const auto state_cue = [&](const char* c) { if (!m_gesture) fire(c); };
    if (m_gesture)
        ui_notes.erase(std::remove_if(ui_notes.begin(), ui_notes.end(),
                                      [](const std::string& n) { return n != "ui_refused"; }),
                       ui_notes.end());
    const std::uint32_t ledgers = ledger_mask(ui);
    if (ledgers != m_ledgers)
    {
        // A switch from one ledger to another is an open; only "none left open" is a close.
        if (ledgers & ~m_ledgers) state_cue("ui_ledger_open");
        else if (ledgers == 0)    state_cue("ui_ledger_close");
        ui_claimed = true;
        m_ledgers = ledgers;
    }
    const int overlay = static_cast<int>(ui.overlay);
    if (overlay != m_overlay)
    {
        state_cue(overlay != 0 ? "ui_toggle_on" : "ui_toggle_off");
        ui_claimed = true;
        m_overlay = overlay;
    }

    // ---- Time ------------------------------------------------------------------------------
    if (f.speed != m_speed)
    {
        if (m_speed == 0)      state_cue("time_resume");
        else if (f.speed == 0) state_cue("time_pause");
        else                   state_cue(f.speed > m_speed ? "time_faster" : "time_slower");
        ui_claimed = true;
        m_speed = f.speed;
    }
    if (m_armed)
        for (const std::string& n : ui_notes) cues.push_back(n.c_str());
    if (!ui_claimed && !m_gesture && disabled_click_this_frame()) fire("ui_refused");
    ui_hints().clear(); // a hint lasts the frame it was drawn in

    // ---- Wars the player is a party to (global) -------------------------------------------
    for (const auto& [key, war] : w.wars)
    {
        if (me == null_entity || (war.declarer != me && war.defender != me)) continue;
        if (m_wars.insert(key).second) fire("war_declared");
    }
    for (auto it = m_wars.begin(); it != m_wars.end();)
        it = w.wars.count(*it) ? std::next(it) : m_wars.erase(it);

    // ---- Battles: continuous gunfire WHILE the battle viewer is open on a live battle with
    //      time running (Ben, 2026-11-27: on the main map it is too dense) - the mixer's
    //      battle layer, not a repeated clip. The viewer opens only on the player's own
    //      battles. Won and lost stay silent (Ben, 2026-11-22).
    bool viewing = false;
    if (me != null_entity && f.speed > 0 && !ui.show_system_menu && ui.battle_viewer.open)
        for (const active_battle& b : w.battles)
            if (b.tile == ui.battle_viewer.tile && b.attacker == ui.battle_viewer.attacker
                && b.defender == ui.battle_viewer.defender)
            {
                viewing = true;
                break;
            }
    mx.set_battle(viewing ? 1.f : 0.f);

    // ---- The engine bed (BL-1814, Ben 2026-12-03): on a space rung with time running, a
    //      quiet looped engine whose level follows the camera's distance to the nearest of the
    //      player's ships in transit, as the rung last drew them; silent when none is near.
    //      The camera stands above the canvas centre at the rung's height (one short edge over
    //      the zoom past the rung's CLOSE zoom - where its ships draw as models; BL-1824), so
    //      the distance is sqrt(lateral^2 + 1) x close / zoom in short edges, the lateral
    //      offset being the ship's screen distance from the centre over the short edge.
    const bool space_rung = ui.primary_level == canvas_level::circumplanetary
                         || ui.primary_level == canvas_level::solar;
    float engine_d = -1.f;
    if (me != null_entity && f.speed > 0 && !ui.show_system_menu && space_rung)
    {
        const bool circ = ui.primary_level == canvas_level::circumplanetary;
        const ui_state::space_view_drawn& v = circ ? ui.circum_view_drawn : ui.solar_view_drawn;
        const std::vector<ui_state::fleet_drawn>& fleets = circ ? ui.circum_fleets_drawn : ui.solar_fleets_drawn;
        if (v.drawn && v.min_dim > 0.f && v.zoom > 0.f && v.close_zoom > 0.f)
            for (const ui_state::fleet_drawn& fd : fleets)
            {
                if (!fd.in_transit || fd.owner != me)
                    continue;
                const float lx = (fd.x - v.cx) / v.min_dim, ly = (fd.y - v.cy) / v.min_dim;
                const float d  = std::sqrt(lx * lx + ly * ly + 1.f) * v.close_zoom / v.zoom;
                if (engine_d < 0.f || d < engine_d)
                    engine_d = d;
            }
    }
    mx.set_engine_distance(engine_d);

    // ---- Once a day: construction, stalls, research, space --------------------------------
    bool stall_fired = false;
    if (w.current_day_tick != m_day)
    {
        m_day = w.current_day_tick;
        std::set<entity_id> building, stalled;
        for (const auto& [id, b] : w.buildings)
        {
            if (!is_player_owned(w, id)) continue;
            if (b.ticks_remaining > 0)
            {
                building.insert(id);
                if (f.reg && ui::read_construction(w, *f.reg, b.type, b.target_resource, b.recipe, b.tile,
                                               b.state_idle, construction_days_left(b)).paused)
                {
                    stalled.insert(id);
                    if (!m_stalled.count(id) && on_canvas(w, ui, tile_body(w, b.tile)))
                    {
                        fire("construction_stalled");
                        stall_fired = true;
                    }
                }
            }
            else if (m_building.count(id) && on_canvas(w, ui, tile_body(w, b.tile)))
                fire("construction_complete");   // was building, still exists, now done
        }
        m_building = std::move(building);
        m_stalled  = std::move(stalled);

        const std::size_t held = tech_held(w, me);
        if (held > m_tech_held) fire("research_complete");
        m_tech_held = held;

        std::map<entity_id, int> assets;
        for (const auto& [id, a] : w.space_assets)
        {
            if (a.owner != me || me == null_entity) continue;
            const int st = static_cast<int>(a.state);
            auto prev = m_assets.find(id);
            if (prev == m_assets.end() && a.state == space_asset_state::in_transit
                && on_canvas(w, ui, a.dest.body))
                fire("space_launch");
            else if (prev != m_assets.end() && prev->second == int(space_asset_state::in_transit)
                     && a.state == space_asset_state::active && on_canvas(w, ui, a.dest.body))
                fire("space_arrival");
            assets[id] = st;
        }
        m_assets = std::move(assets);

        std::map<entity_id, int> units;
        for (const auto& [id, u] : w.space_units)
        {
            if (u.owner != me || me == null_entity) continue;
            auto prev = m_units.find(id);
            // BL-1814: on a space rung the engine bed carries a ship's move, not a
            // launch / arrival pair; the Planetary rung keeps the pair.
            if (space_rung)
            {
                units[id] = u.days_remaining;
                continue;
            }
            if (prev == m_units.end() && u.days_remaining > 0 && on_canvas(w, ui, u.node.body))
                fire("space_launch");
            else if (prev != m_units.end() && prev->second > 0 && u.days_remaining == 0
                     && on_canvas(w, ui, u.dest.body))
                fire("space_arrival");
            units[id] = u.days_remaining;
        }
        m_units = std::move(units);
    }

    // ---- Alerts: a kind first appearing (global) ------------------------------------------
    std::set<int> alerts;
    for (const ui::alert_drawn& a : ui::alerts_drawn()) alerts.insert(static_cast<int>(a.kind));
    for (int k : alerts)
    {
        if (m_alerts.count(k)) continue;
        const auto kind = static_cast<ui::alert_kind>(k);
        // A stall heard on the canvas this frame already speaks for its alert.
        if (kind == ui::alert_kind::construction_stalled && stall_fired) continue;
        if (const char* c = alert_cue(kind)) fire(c);
    }
    m_alerts = std::move(alerts);

    for (const char* c : cues) mx.request(c, now_ms);
    m_armed = true;
}

} // namespace audio
