#include "space_journey.hpp"

#include "presentation.hpp"
#include "text_fit.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace ui {

space_journey_clock space_journey_progress(int depart_tick, int arrival_tick, int econ_tick, int day_in_tick)
{
    constexpr int k_days = k_econ_tick_days;
    space_journey_clock c;
    // `econ_tick` is the last step's tick; the month now running closes as econ_tick + 1,
    // and the step that runs at a tick >= arrival_tick lands it. A zero-length transit
    // still waits for the next close, so the journey is at least one month.
    const int land  = std::max(arrival_tick, depart_tick + 1);
    const int total = (land - depart_tick) * k_days;
    const int day   = std::clamp(day_in_tick, 0, k_days);
    const int done  = std::clamp((econ_tick - depart_tick) * k_days + day, 0, total);
    c.days_left = total - done;
    c.share     = static_cast<float>(done) / static_cast<float>(total);
    return c;
}

std::vector<space_journey_row> space_asset_journeys(const world& w, entity_id owner, space_asset_class cls)
{
    std::vector<space_journey_row> out;
    if (owner == null_entity)
        return out;
    const auto body_name = [&](entity_id b) -> std::string {
        const auto it = w.bodies.find(b);
        return it != w.bodies.end() ? it->second.name : std::string("?");
    };
    for (const auto& [id, a] : w.space_assets) // std::map: ascending id
    {
        if (a.owner != owner || a.cls != cls || a.state != space_asset_state::in_transit)
            continue;
        // A save from before the transit origin drew no origin; the launch is still a
        // journey, from the launch tick, with its origin unnamed.
        const bool has_from = space_asset_has_transit_origin(a);
        const int  depart   = has_from ? a.depart_tick : a.launch_tick;
        const space_journey_clock clk =
            space_journey_progress(depart, a.arrival_tick, w.current_econ_tick, w.construction_quarter_day);
        space_journey_row r;
        r.id        = id;
        r.what      = cls == space_asset_class::rover ? "Rover" : "Space asset";
        r.from      = has_from ? body_name(a.transit_from.body) : std::string("?");
        r.to        = body_name(a.node.body);
        r.share     = clk.share;
        r.days_left = clk.days_left;
        r.cost_paid = a.launch_cost;
        out.push_back(std::move(r));
    }
    std::sort(out.begin(), out.end(), [](const space_journey_row& x, const space_journey_row& y) {
        if (x.days_left != y.days_left) return x.days_left < y.days_left;
        return x.id < y.id;
    });
    return out;
}

void draw_space_journey_row(const space_journey_row& r, float avail, std::string* overlay_out)
{
    ImGui::TextUnformatted(r.what.c_str());
    for (const std::string& c : r.cargo)
        ui::wrap_text(ui::text_box::foldout_column, "convoys.journey_cargo", c.c_str(), avail);

    char route[192];
    std::snprintf(route, sizeof route, "%s -> %s  (Space)", r.from.c_str(), r.to.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ui::wrap_text(ui::text_box::foldout_column, "convoys.journey_route", route, avail);
    ImGui::PopStyleColor();

    char overlay[48];
    if (!r.wait.empty())
        std::snprintf(overlay, sizeof overlay, "waiting");
    else if (r.days_left <= 0)
        std::snprintf(overlay, sizeof overlay, "%.0f%%  lands today", static_cast<double>(r.share) * 100.0);
    else
        std::snprintf(overlay, sizeof overlay, "%.0f%%  %d %s", static_cast<double>(r.share) * 100.0,
                      r.days_left, r.days_left == 1 ? "day" : "days");
    ImGui::ProgressBar(r.share, ImVec2{-1.0f, 0.0f}, overlay);
    if (overlay_out != nullptr)
        *overlay_out = overlay;

    if (!r.wait.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::negative));
        ui::wrap_text(ui::text_box::foldout_column, "convoys.journey_wait", (r.wait + ".").c_str(), avail);
        ImGui::PopStyleColor();
    }
    else if (!r.lands.empty())
        ImGui::TextDisabled("%s", r.lands.c_str());
    if (r.cost_paid >= 0.0f)
        ImGui::TextDisabled("Launch cost paid: %.2f", static_cast<double>(r.cost_paid));
}

} // namespace ui
