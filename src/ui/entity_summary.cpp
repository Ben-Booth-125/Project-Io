#include "entity_summary.hpp"
#include "ui_scale.hpp" // BL-1495: px

#include "presentation.hpp"
#include "prospect_view.hpp" // BL-1610: deposits hidden until prospected

#include "format.hpp"
#include "player_side.hpp" // BL-1966
#include "world/economy_system.hpp" // k_workers_per_labour_unit: workers, not units
#include "world/nation_tech.hpp" // BL-1966: land_tech_permille
#include "world/unit_roster.hpp" // BL-459: unit_strength (strength is derived, not stored)

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace ui {

namespace {

/// Draw the shared resource identity swatch followed by the resource's name on
/// the same line — the pip idiom used by the Tile Ledger market table and the
/// surface-canvas tooltip, factored here so every summary reads identically.
///
/// @param rp Presentation metadata for the resource (name + identity colour).
void draw_resource_swatch(const resource_presentation& rp)
{
    const float  sw  = ImGui::GetTextLineHeight();
    const ImVec2 swp = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(swp, {swp.x + sw, swp.y + sw}, rp.colour);
    ImGui::Dummy({sw, sw});
    ImGui::SameLine();
}

/// Draw a solid colour swatch followed by SameLine — the same pip idiom as
/// draw_resource_swatch but taking an arbitrary colour, so a nation's identity
/// colour can prefix its name the way a resource colour prefixes a deposit.
///
/// @param colour The swatch fill colour.
void draw_colour_swatch(ImU32 colour)
{
    const float  sw  = ImGui::GetTextLineHeight();
    const ImVec2 swp = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(swp, {swp.x + sw, swp.y + sw}, colour);
    ImGui::Dummy({sw, sw});
    ImGui::SameLine();
}

/// Display name for a nation's political ideology.
///
/// @param v Ideology to name.
/// @return  Null-terminated display name.
const char* ideology_name(::ideology v)
{
    switch (v)
    {
    case ::ideology::authoritarian: return "Authoritarian";
    case ::ideology::technocratic:  return "Technocratic";
    case ::ideology::mercantile:    return "Mercantile";
    case ::ideology::isolationist:  return "Isolationist";
    }
    return "Unknown";
}

/// Display name for a nation's territorial posture.
///
/// @param v Expansionism to name.
/// @return  Null-terminated display name.
const char* expansionism_name(::expansionism v)
{
    switch (v)
    {
    case ::expansionism::passive:    return "Passive";
    case ::expansionism::moderate:   return "Moderate";
    case ::expansionism::aggressive: return "Aggressive";
    }
    return "Unknown";
}

/// Display name for a nation's dominant economic activity.
///
/// @param v Economic focus to name.
/// @return  Null-terminated display name.
const char* economic_focus_name(::economic_focus v)
{
    switch (v)
    {
    case ::economic_focus::extraction: return "Extraction";
    case ::economic_focus::processing: return "Processing";
    case ::economic_focus::trade:      return "Trade";
    }
    return "Unknown";
}

} // namespace

void draw_body_summary(const world& w, entity_id id)
{
    auto it = w.bodies.find(id);
    if (it == w.bodies.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94"); // em-dash: stale/missing selection
        return;
    }

    const body_component& b = it->second;

    // Title line: name in the selection colour, then the body type.
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", b.name.c_str());
    ImGui::TextDisabled("%s", body_type_name(b.type));

    ImGui::Text("Orbit: %.2f AU", b.orbital_radius_au);

    // Parent body, when this one orbits another (a moon around its planet).
    if (b.parent != null_entity)
    {
        auto parent_it = w.bodies.find(b.parent);
        if (parent_it != w.bodies.end())
            ImGui::Text("Orbits: %s", parent_it->second.name.c_str());
    }

    ImGui::Text("Grid: %dx%d tiles", b.grid_width, b.grid_height);
}

void draw_tile_summary(const world& w, entity_id id)
{
    auto it = w.tiles.find(id);
    if (it == w.tiles.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const tile_component& tile = it->second;

    // Coordinate + terrain header, mirroring the surface-canvas hover tooltip.
    ImGui::Text("[%d, %d]", tile.grid_x, tile.grid_y);
    ImGui::Text("%s \xc2\xb7 %s", terrain_name(tile).c_str(),
                                  landform_name(tile.landform));
    ImGui::Text("Hazard: %.2f", tile.hazard_level);
    ImGui::Text("Habitability: %.2f", tile.habitability);

    // Non-zero deposits, each with its identity swatch. BL-1610: mapped ground the
    // player has not prospected names none (DISCOVERY.md § Mapping, then prospecting).
    if (!tile_deposits_readable(w, tile))
    {
        ImGui::TextDisabled("Not yet prospected: deposits unknown");
        return;
    }
    bool any_deposit = false;
    for (std::size_t r = 0; r < resource_count; ++r)
    {
        if (tile.resource_deposit[r] > 0.0f)
        {
            const resource_presentation& rp = presentation_of(static_cast<resource_type>(r));
            draw_resource_swatch(rp);
            ImGui::Text("%s: %.1f", rp.name, tile.resource_deposit[r]);
            any_deposit = true;
        }
    }
    if (!any_deposit)
        ImGui::TextDisabled("No deposits");
}

void draw_building_summary(const world& w, entity_id id)
{
    auto it = w.buildings.find(id);
    if (it == w.buildings.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const building_component& b = it->second;

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                       "%s", building_type_name(b.type));

    // Target resource (extraction) or active recipe (processing).
    if (b.type == building_type::extraction_site)
        ImGui::Text("Target: %s", resource_name(b.target_resource));
    else if (b.type == building_type::processing_facility && b.recipe != null_entity)
        ImGui::Text("Recipe: %u", static_cast<unsigned>(b.recipe));

    // Host tile name, resolved through the building's tile reference.
    auto tile_it = w.tiles.find(b.tile);
    if (tile_it != w.tiles.end())
    {
        const tile_component& t = tile_it->second;
        ImGui::Text("Tile [%d, %d]  %s", t.grid_x, t.grid_y,
                    terrain_name(t).c_str());
    }

    // Read-only workforce display (BL-031).
    // People, not units (Ben, 2026-11-25): a labour unit is a thousand workers.
    ImGui::Text("Workforce: %s workers",
                fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());
}

void draw_market_summary(const world& w, entity_id id)
{
    auto it = w.markets.find(id);
    if (it == w.markets.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const market_component& mkt = it->second;

    // Host body name, when resolvable.
    auto body_it = w.bodies.find(mkt.body);
    if (body_it != w.bodies.end())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                           "%s Market", body_it->second.name.c_str());
    else
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Market");

    // Compact per-resource supply / demand / price table — a trimmed version of
    // the full Tile Ledger market table (base price omitted to keep it readable
    // as a summary). Only resources with any supply or demand are listed.
    if (ImGui::BeginTable("market_summary", 4,
        ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersInnerV |
        ImGuiTableFlags_RowBg        | ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthFixed, ui::px(100.0f));
        ImGui::TableSetupColumn("Supply",   ImGuiTableColumnFlags_WidthFixed,  ui::px(70.0f));
        ImGui::TableSetupColumn("Demand",   ImGuiTableColumnFlags_WidthFixed,  ui::px(70.0f));
        ImGui::TableSetupColumn("Price",    ImGuiTableColumnFlags_WidthFixed,  ui::px(60.0f));
        ImGui::TableHeadersRow();

        for (std::size_t r = 0; r < resource_count; ++r)
        {
            if (mkt.supply[r] <= 0.0f && mkt.demand[r] <= 0.0f)
                continue;

            const resource_presentation& rp = presentation_of(static_cast<resource_type>(r));
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            draw_resource_swatch(rp);
            ImGui::TextUnformatted(rp.name);

            ImGui::TableSetColumnIndex(1); ImGui::Text("%.1f", mkt.supply[r]);
            ImGui::TableSetColumnIndex(2); ImGui::Text("%.1f", mkt.demand[r]);

            // Price coloured by its move against the base price, as in the ledger.
            ImGui::TableSetColumnIndex(3);
            const float move = mkt.price[r] - mkt.base_price[r];
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(value_colour(move)),
                               "%.2f", mkt.price[r]);
        }
        ImGui::EndTable();
    }
}

void draw_unit_summary(const world& w, entity_id id)
{
    auto it = w.units.find(id);
    if (it == w.units.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const unit_component& u = it->second;

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection),
                       "Unit group");
    ImGui::Text("Count: %d", u.count);
    // BL-459: strength is DERIVED (count x roster quality x supply factor,
    // x100 fixed point) — it used to be a stored field every writer set equal
    // to `count`, so this line and the Count line above printed the same
    // number twice. The hover card stays a two-line summary; the derivation and
    // the BL-454 upkeep breakdown live on the Selection card's Strength page.
    // BL-1966: the player's own unit counts its technology, as its Selection card does; a
    // rival's is left at the figure anyone may weigh.
    const int tech = is_player_side(w, u.owner) ? land_tech_permille(w, u.owner, /*attacking=*/false) : 1000;
    ImGui::Text("Strength: %lld", static_cast<long long>(unit_strength(w, u) * tech / 1000));
    if (u.supply_factor_permille < 1000)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative),
                           "Supply: %.0f%%", u.supply_factor_permille / 10.0f);

    // Location: position is a tile id (BL-157/BL-324) — resolve the tile, then
    // name the body it belongs to.
    auto tile_it = w.tiles.find(u.position);
    if (tile_it != w.tiles.end())
    {
        auto body_it = w.bodies.find(tile_it->second.body);
        if (body_it != w.bodies.end())
            ImGui::Text("Location: %s", body_it->second.name.c_str());
    }
}

void draw_nation_summary(const world& w, entity_id id)
{
    auto it = w.nations.find(id);
    if (it == w.nations.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const nation_component& n = it->second;

    // Title line: identity swatch, then the nation name in the selection colour.
    draw_colour_swatch(palette::nation_colour(id));
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", n.name.c_str());

    ImGui::Text("Tiles: %zu", n.tiles.size());
    ImGui::Text("Ideology: %s", ideology_name(n.politics));
    ImGui::Text("Expansionism: %s", expansionism_name(n.posture));
    ImGui::Text("Economic focus: %s", economic_focus_name(n.focus));

    // Top resources by abundance: collect non-zero entries, sort descending,
    // and show the leading three with their identity swatches.
    std::vector<std::pair<std::size_t, float>> ranked;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (n.resource_abundance[r] > 0.0f)
            ranked.emplace_back(r, n.resource_abundance[r]);

    if (ranked.empty())
    {
        ImGui::TextDisabled("No notable resources");
    }
    else
    {
        const std::size_t top = std::min<std::size_t>(3, ranked.size());
        std::partial_sort(ranked.begin(), ranked.begin() + top, ranked.end(),
                          [](const auto& a, const auto& b) { return a.second > b.second; });
        for (std::size_t i = 0; i < top; ++i)
        {
            const resource_presentation& rp =
                presentation_of(static_cast<resource_type>(ranked[i].first));
            draw_resource_swatch(rp);
            ImGui::Text("%s: %.0f", rp.name, ranked[i].second);
        }
    }
}

void draw_body_summary(const world& w, const ui_state& s, entity_id id)
{
    auto it = w.bodies.find(id);
    if (it == w.bodies.end())
    {
        ImGui::TextDisabled("\xe2\x80\x94");
        return;
    }

    const body_component& b = it->second;

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", b.name.c_str());
    ImGui::TextDisabled("%s", body_type_name(b.type));

    // Rung-relative distance: on Solar the reference is the star (body_type::star);
    // on Circumplanetary the reference is the active parent body (s.active_body).
    if (s.primary_level == canvas_level::circumplanetary && s.active_body != null_entity)
    {
        auto ref_it = w.bodies.find(s.active_body);
        if (ref_it != w.bodies.end() && ref_it->first != id)
        {
            const float dist = std::abs(b.orbital_radius_au - ref_it->second.orbital_radius_au);
            ImGui::Text("Dist from %s: %.2f AU", ref_it->second.name.c_str(), dist);
        }
        else
        {
            ImGui::Text("Orbit: %.2f AU", b.orbital_radius_au);
        }
    }
    else
    {
        // Solar rung or unset: show orbital radius from the star.
        ImGui::Text("Orbit: %.2f AU", b.orbital_radius_au);
    }

    if (b.parent != null_entity)
    {
        auto parent_it = w.bodies.find(b.parent);
        if (parent_it != w.bodies.end())
            ImGui::Text("Orbits: %s", parent_it->second.name.c_str());
    }

    ImGui::Text("Grid: %dx%d tiles", b.grid_width, b.grid_height);
}

void draw_corporation_summary(const world& w, entity_id id)
{
    // BL-1407: the corporation is deleted; nothing is a corporation to summarise.
    (void)w;
    (void)id;
    ImGui::TextDisabled("\xe2\x80\x94");
}

} // namespace ui
