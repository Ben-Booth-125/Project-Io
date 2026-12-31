#include "military_ledger.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "construction_sites.hpp" // site_options — the no-base door onto the site finder
#include "detail_level.hpp"       // fold — closing the ledger closes the designer
#include "foldout_column.hpp"
#include "hover_card.hpp"         // freezable_tooltip: a row's card freezes for its cells
#include "format.hpp"             // fmt::credits
#include "nav_pane.hpp"           // close_all_panels — the no-base door takes the column
#include "presentation.hpp"
#include "chrome_type.hpp"        // BL-1781: labels, table headers (STYLE.md § 4)
#include "unit_designer.hpp"      // the Design tab's class rows open it
#include "army_group_ui.hpp"      // BL-1737: the Groups tab's rows
#include "view_nav.hpp"           // BL-1737: focus_on_entity, a double press on a group row
#include "icons.hpp"              // BL-1737: the row's pin glyph
#include "pinned_panel.hpp"       // BL-1737: is_pinned, toggle_pin
#include "world/army_groups.hpp"  // BL-1737: army_groups_of
#include "circum_units.hpp"       // BL-1609: the Design tab's Space theatre
#include "circum_nodes.hpp"       // BL-1800: orbital_node_display_name, a station's place
#include "space_design_canvas.hpp" // BL-1799 / BL-1800: the space design canvas, its door, refusals
#include "world/space_assets.hpp"  // BL-1800: space_launch_pad_of, space_pad_boost
#include "world/space_bombard.hpp" // BL-1800: space_blockaded
#include "world/space_effects.hpp" // BL-1800: space_home_market_of
#include "world/space_units.hpp"   // BL-1800: the raise's reading
#include "world/stations.hpp"      // BL-1800: evaluate_station_budget, a working Shipyard
#include "wing_card.hpp"          // BL-1450: air class / mission names
#include "ship_card.hpp" // BL-1534: the Sea tab's labels and rows
#include "stat_grid.hpp" // a row's name opens its card on hover
#include "world/corp_command.hpp" // read_*_hire_goods: the Raise's goods leg
#include "world/sea_combat.hpp"

#include "world/air_combat.hpp"   // BL-1450: the air roster, hire_wing_check
#include "world/recruits.hpp"     // BL-1463: the recruit pools a Raise spends
#include "world/unit_designs.hpp" // design_stats — a class row shows its live design
#include "world/unit_roster.hpp"
#include "world/shq.hpp"          // BL-1868: the Goods tab's stockpiles
#include "market_ledger.hpp"      // BL-1868: market_city_name, an SHQ's place

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace ui {

namespace {

/// The land classes' display names, in `land_class` order (MILITARY.md § Land —
/// the classes). The seven fighting classes, then `none`.
const char* land_class_label(land_class c)
{
    static const char* const k_names[land_class_count] = {
        "Infantry", "Motorised infantry", "Mechanised infantry", "Armour",
        "Light armour", "Artillery", "Air defence", "Not a land fighter",
    };
    const int i = static_cast<int>(c);
    return (i >= 0 && i < land_class_count) ? k_names[i] : "Unknown";
}

/// A goods quantity as the shelves count it: whole where it is whole.
std::string goods_amount(float v)
{
    char b[32];
    if (std::fabs(v - std::round(v)) < 0.05f) std::snprintf(b, sizeof b, "%.0f", v);
    else                                       std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}

/// Why a hire's goods leg refuses, naming what is short: "Short of steel (0 of 6)
/// and machinery (0 of 2)." The seam's quantity gate is `g.goods_ok`.
std::string goods_short_text(const hire_goods_reading& g)
{
    std::vector<std::string> parts;
    for (const hire_goods_line& l : g.lines)
        if (l.have < l.need)
            parts.push_back(std::string(resource_name(l.res)) + " (" + goods_amount(l.have) + " of "
                            + goods_amount(l.need) + ")");
    if (parts.empty())
        return "The shelves cannot supply its goods.";
    std::string out = "Short of ";
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        if (i > 0) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out + ".";
}

/// The credit and goods legs a Raise checks, after its placement and recruit checks:
/// the seam's own order (`hire_unit` / `hire_wing` / `hire_ship`), so the row cannot
/// disagree with the press. Empty when both pass.
std::string payment_reason(float price, float room, const hire_goods_reading& g)
{
    if (price > room)
        return "The treasury cannot cover it.";
    if (!g.goods_ok)
        return goods_short_text(g);
    if (price + g.price_bound > room)
        return "The treasury cannot cover it and its goods.";
    return {};
}

/// The Raise button's tooltip: why it is off, or why its last press was refused (@p why),
/// then what the hire takes against what the nation holds - credits, then each good,
/// a short one in the loss colour.
void raise_tooltip(const std::string& why, float price, float room, const hire_goods_reading& g)
{
    ImGui::BeginTooltip();
    if (!why.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
        ImGui::TextUnformatted(why.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
    }
    if (ImGui::BeginTable("##raise_takes", 3, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("Takes");
        ImGui::TableSetupColumn("Needs");
        ImGui::TableSetupColumn("Held");
        chrome::headers_row();
        const auto row = [](const char* name, const std::string& need, const std::string& have, bool short_) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(name);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(need.c_str());
            ImGui::TableSetColumnIndex(2);
            if (short_) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", have.c_str());
            else        ImGui::TextUnformatted(have.c_str());
        };
        row("Credits", fmt::credits(price), fmt::credits(room), price > room);
        for (const hire_goods_line& l : g.lines)
            row(resource_name(l.res), goods_amount(l.need), goods_amount(l.have), l.have < l.need);
        ImGui::EndTable();
    }
    ImGui::EndTooltip();
}

/// The frame's dwell step for a freezable tooltip: the fixed verify step under `--verify`,
/// else the frame's time, capped so a stall cannot freeze a card at once (hover_card.hpp).
float dwell_step(const ui_state& s)
{
    return s.fixed_frame_clock ? kVerifyFrameSeconds
                               : std::min(ImGui::GetIO().DeltaTime, kHoverMaxFrameSeconds);
}

/// A row's card, on hovering its name: the type, what it is, and the stat grid the unit
/// card and the designer draw (stat_grid.hpp), so a row reads as the thing it raises.
/// A freezable tooltip: 2 s on, it freezes and each grid cell names its stat on hover.
/// @p door, when named, is a last dim line saying what the press does.
void row_card_tooltip(const ui_state& s, const char* grid_id, const char* name, const std::string& what,
                      const stat_bands& bands, const char* door = nullptr)
{
    freezable_tooltip("##row_card", dwell_step(s), [&]() {
        ImGui::TextUnformatted(name);
        ImGui::TextDisabled("%s", what.c_str());
        ImGui::Spacing();
        draw_stat_grid(grid_id, bands, ImGui::GetFontSize() * 20.0f);
        if (door != nullptr)
        {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 20.0f);
            ImGui::TextDisabled("%s", door);
            ImGui::PopTextWrapPos();
        }
    });
}

/// Where a tile is: its province's name (BL-1708; PROVINCES.md § A province's
/// name) - the centre's name where the province holds one, as the site finder
/// names a row.
std::string place_of(const world& w, entity_id tile)
{
    const std::uint32_t pid = w.provinces.province_of(tile);
    if (pid != 0)
        return province_display_name(w, pid);
    if (const auto t = w.tiles.find(tile); t != w.tiles.end())
        return "Tile " + std::to_string(t->second.grid_x) + "," + std::to_string(t->second.grid_y);
    return "Unknown ground";
}

/// Why the nation cannot field @p r: the gate axes it lacks, in the shelf's words
/// (the hire-axis table's candidates; `port_q` is a building). Empty when every
/// gated axis is met.
std::string missing_gate(const roster_row& r, const campaign_roster_gate_input& in)
{
    std::vector<const char*> lacks;
    if (r.gate.ore_q    > in.ore_q)    lacks.push_back("steel or iron ore");
    if (r.gate.farm_q   > in.farm_q)   lacks.push_back("food");
    if (r.gate.energy_q > in.energy_q) lacks.push_back("refined fuel");
    if (r.gate.port_q   > in.port_q)   lacks.push_back("a port");
    if (lacks.empty())
        return {};
    std::string s = "Needs ";
    for (std::size_t i = 0; i < lacks.size(); ++i)
    {
        if (i > 0)
            s += (i + 1 == lacks.size()) ? " and " : ", ";
        s += lacks[i];
    }
    return s + " on a shelf or at an SHQ."; // BL-1868: rations and fuel are held at an SHQ
}

/// The gate axes an AIR row lacks, in the shelf's words (the land rows' binary gate).
std::string missing_air_gate(const roster_gate& g, const campaign_roster_gate_input& in)
{
    roster_row probe{};
    probe.gate = g;
    return missing_gate(probe, in);
}

/// The theatre tabs under Recruit / Design (military.md § Grouped by theatre; Ben,
/// 2026-11-02): Land, Air, Sea, each its name and count. A theatre tab switches what
/// the view lists, so it is a SELECTOR, not a toggle: `nav_button` without a close
/// target leaves a re-press of the active tab a no-op (the Recruit / Design tabs keep
/// the toggle rule). @p tab is 0 Recruit, 1 Design.
/// BL-1609: Design carries a fourth theatre, Space (the space hulls); BL-1800: so does Recruit.
template <int N>
void theatre_tabs(military_ledger_state& m, int tab, const int (&counts)[N])
{
    static_assert(N >= 3 && N <= 4, "Land, Air, Sea and Space");
    static const char* const k_names[4] = {"Land", "Air", "Sea", "Space"};
    if (m.theatre[tab] < 0 || m.theatre[tab] > N - 1)
        m.theatre[tab] = 0;
    for (int t = 0; t < N; ++t)
    {
        if (t > 0)
            ImGui::SameLine();
        char label[64];
        std::snprintf(label, sizeof label, "%s  %d###theatre_%d_%d", k_names[t], counts[t], tab, t);
        ui::nav_button(label, t, m.theatre[tab]); // no close target: a selector
        m.theatre_tabs.push_back({tab, t, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                  (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f,
                                  m.theatre[tab] == t, counts[t]});
    }
    ImGui::Spacing();
}

/// The nation's completed ports, ascending id: the Sea tab's picker.
std::vector<entity_id> player_ports(const world& w, entity_id actor)
{
    std::vector<entity_id> out;
    for (const auto& [bid, bc] : w.buildings)
        if (bc.type == building_type::port && bc.ticks_remaining <= 0 && !bc.decommissioned
            && owner_holds(w, actor, bid))
            out.push_back(bid);
    std::sort(out.begin(), out.end());
    return out;
}

/// An air design's numbers: the class's plus its live kit's, as the air designer totals them.
air_combat_stats air_design_totals(const recipe_registry& reg, air_class c, const unit_design& d)
{
    const air_class_stats& cs = reg.military().air.cls[static_cast<std::size_t>(c)];
    const air_combat_stats k  = air_kit_delta(c, d);
    air_combat_stats t;
    t.hp = cs.hp + k.hp;  t.air = cs.air + k.air;  t.soft = cs.soft + k.soft;  t.hard = cs.hard + k.hard;
    t.strategic = cs.strategic + k.strategic;  t.recon = cs.recon + k.recon;  t.range = cs.range + k.range;
    return t;
}

/// The missions class @p c flies, in words: "Tactical bombing, Recon".
std::string missions_of(const recipe_registry& reg, air_class c)
{
    std::string out;
    for (int mi = 1; mi < air_mission_count; ++mi)
        if (air_class_flies(reg, c, static_cast<air_mission>(mi)))
        {
            if (!out.empty()) out += ", ";
            out += air_mission_label(static_cast<air_mission>(mi));
        }
    return out;
}

/// The "Find a site for ..." door: the Construction ledger's site finder pre-set
/// to @p type — the same two fields its picker writes.
void open_site_finder_for(const world& w, const recipe_registry& reg, ui_state& s, building_type type)
{
    close_all_panels(s);
    s.show_construction_panel = true;
    s.construction.panel_view = 2; // Site Finder: the grid and the table
    for (const site_option& o : site_options(w, reg))
        if (o.type == type)
        {
            s.site_finder.armed  = true;
            s.site_finder.choice = o;
            break;
        }
}

struct base_row
{
    entity_id id   = null_entity;
    entity_id tile = null_entity;
    int       units = 0;
};

void draw_recruit_air(const world& w, const recipe_registry& reg, ui_state& s);
void draw_recruit_sea(const world& w, const recipe_registry& reg, ui_state& s);
void draw_design_sea(const world& w, const recipe_registry& reg, ui_state& s);
void draw_recruit_space(const world& w, const recipe_registry& reg, ui_state& s); // BL-1800

void draw_recruit(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id actor = viewing_seat(w);
    const auto mine = [&](entity_id owner) { return owner == actor || owner == viewing_seat(w); };

    // The hire seam's RESULT for the last Raise press (app writes it), above both
    // theatres: the press that asked may sit in either. A REFUSAL is not printed
    // here (Ben, 2026-10-30): it is the pressed row's Raise tooltip.
    if (m.raise_pressed && !m.raise_refused && !s.construction.last_message.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                           s.construction.last_message.c_str());
    if (m.raise_pressed && !m.air_raise_refused && !m.air_message.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", m.air_message.c_str());
    const float room = purse_room_of(w, actor);
    ImGui::TextDisabled("Treasury room %s", fmt::credits(room).c_str());

    // ── LAND ────────────────────────────────────────────────────────────────
    const std::vector<roster_row>& table = unit_roster_table();
    const roster_band band = campaign_roster_band_for(reg.era());
    std::vector<std::uint16_t> order;
    for (std::size_t i = 0; i < table.size(); ++i)
        if (campaign_unit_type(table[i], band)) // BL-1941: no pre-modern type
            order.push_back(static_cast<std::uint16_t>(i));
    int land_rows = 0;
    for (const std::uint16_t idx : order)
        if (m.show_obsolete || !roster_row_obsolete(w, actor, idx))
            ++land_rows;
    {
        // BL-1800: Space counts the hulls (the rows a site lists are hulls).
        const int counts[4] = {land_rows, static_cast<int>(air_roster_table().size()),
                               static_cast<int>(ship_roster_table().size()), static_cast<int>(space_hulls_buildable)};
        theatre_tabs(m, 0, counts);
    }
    if (m.theatre[0] == 3)
    {
        draw_recruit_space(w, reg, s);
        return;
    }
    if (m.theatre[0] == 1)
    {
        draw_recruit_air(w, reg, s);
        return;
    }
    if (m.theatre[0] == 2)
    {
        draw_recruit_sea(w, reg, s);
        return;
    }

    // ── Conscripts (Ben, 2026-12-29; MILITARY.md § Conscripts) ────────────────
    {
        const int  serving = conscripts_serving(w, actor);
        const int  mustering = conscripts_mustering(w, actor);
        const int  limit   = conscript_limit(w, reg, actor);
        const bool war     = nation_at_war(w, actor);
        int raise = 0, provinces = 0;
        for (const conscript_share& c : conscript_plan(w, reg, actor))
        {
            raise += c.units;
            ++provinces;
        }
        const int quality = conscript_quality_permille(w, reg, actor);
        chrome::label("Conscripts");
        ImGui::Text("%d of %d units standing", serving, limit);
        if (mustering > 0)
        {
            int soonest = 0; // the next to stand
            for (const world::conscript_muster& m : w.conscript_musters)
                if (m.nation == actor && (soonest == 0 || m.days < soonest))
                    soonest = m.days;
            ImGui::Text("%d called up, the next in %d day%s", mustering, soonest, soonest == 1 ? "" : "s");
        }
        char label[48];
        // At peace with some still standing the press sends them home (Ben, 2026-12-31).
        int ashore = 0;
        for (const auto& [uid, u] : w.units)
            ashore += u.owner == actor && u.conscript_permille > 0 && u.count > 0 ? 1 : 0;
        const bool disband = !war && serving > 0;
        if (disband)
            std::snprintf(label, sizeof label, "Disband %d###conscripts_home", ashore);
        else
            std::snprintf(label, sizeof label, "Raise %d###conscripts", raise);
        if (mustering == 0)
            ImGui::SameLine();
        ImGui::BeginDisabled(disband ? ashore == 0 : (!war || raise == 0));
        if (disband)
        {
            if (ImGui::Button(label))
            {
                corp_command cmd;
                cmd.corp = viewing_seat(w); // re-pointed to the nation by app::player_command
                cmd.verb = corp_verb::disband_conscripts;
                s.pending_order_commands.push_back(cmd);
            }
        }
        else if (ImGui::Button(label))
        {
            corp_command cmd;
            cmd.corp = viewing_seat(w); // re-pointed to the nation by app::player_command
            cmd.verb = corp_verb::raise_conscripts;
            s.pending_order_commands.push_back(cmd);
        }
        ImGui::EndDisabled();
        if (disband && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextUnformatted("The war is over. Sends every conscript unit home: its soldiers go back to work in your towns. "
                                   "Until then they draw supply and upkeep as any unit does.");
            if (ashore < serving)
                ImGui::Text("%d aboard ship must land first.", serving - ashore);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        else if (!disband && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            if (!war)
                ImGui::TextUnformatted("You can raise them once you are at war.");
            else if (serving + mustering >= limit)
                ImGui::TextUnformatted("Every conscript your people can give is called up.");
            else if (raise == 0 && conscripts_supplied(w, reg, actor) > 0)
                ImGui::TextUnformatted("No province can give more conscripts now.");
            else if (raise == 0)
                ImGui::TextUnformatted("Your Strategic Headquarters does not hold the goods for one unit.");
            else
                ImGui::Text("Calls up %d unit%s from %d province%s, by population. They stand at each province's largest town "
                            "after %d days.",
                            raise, raise == 1 ? "" : "s", provinces, provinces == 1 ? "" : "s",
                            reg.military().recruits.conscript_muster_days);
            ImGui::Text("Each fights at %d%% of a rifle unit's strength. Research raises it.", quality / 10);
            if (const int missing = limit - serving - mustering; missing > 0)
            {
                const std::array<float, resource_count> per = conscript_fill_goods(w, reg, actor);
                ImGui::Text("Goods for all %d, held of needed:", missing);
                for (std::size_t r = 0; r < resource_count; ++r)
                    if (per[r] > 0.0f)
                    {
                        const float need = per[r] * static_cast<float>(missing), have = shq_nation_stock(w, actor, r);
                        ImGui::TextColored(have + 1e-3f * per[r] < need ? ImGui::ColorConvertU32ToFloat4(palette::negative) : ImGui::GetStyleColorVec4(ImGuiCol_Text),
                                           "  %s: %s of %s", resource_name(static_cast<resource_type>(r)),
                                           goods_amount(have).c_str(), goods_amount(need).c_str());
                    }
            }
            ImGui::TextDisabled("They cost no credits to raise, only these goods from your Strategic Headquarters, then supply "
                                "and upkeep. They stand until you disband them after the war.");
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::Separator();
    }

    // ── Bases ───────────────────────────────────────────────────────────────
    std::vector<base_row> bases;
    for (const auto& [bid, bc] : w.buildings)
        if (bc.type == building_type::military_base && bc.ticks_remaining <= 0
            && !bc.decommissioned && owner_holds(w, actor, bid))
            bases.push_back({bid, bc.tile, 0});
    std::sort(bases.begin(), bases.end(),
              [](const base_row& a, const base_row& b) { return a.id < b.id; });
    for (base_row& b : bases)
        for (const auto& [uid, u] : w.units)
            if (u.position == b.tile && mine(u.owner))
                ++b.units;

    if (bases.empty())
    {
        m.base = null_entity;
        // The explanation is the heading's and the press's tooltip, not ledger text
        // (Ben, 2026-10-30): the ledger shows controls and data only.
        static const char* const k_no_base_why =
            "Every unit is raised at a base. Build one on your own ground first.";
        ImGui::TextUnformatted("No military base");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", k_no_base_why);
        ImGui::Spacing();
        if (ImGui::Button("Find a site for a base"))
            // The Construction ledger's site finder, pre-set to the military base
            // (military.md § The empty states).
            open_site_finder_for(w, reg, s, building_type::military_base);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", k_no_base_why);
        m.no_base_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
        m.no_base_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        ImGui::Separator();
    }
    else
    {
        if (std::none_of(bases.begin(), bases.end(),
                         [&](const base_row& b) { return b.id == m.base; }))
            m.base = bases.front().id;

        chrome::label("Raise at"); // BL-1781: a field label
        for (const base_row& b : bases)
        {
            ImGui::PushID(static_cast<int>(b.id));
            char label[160];
            std::snprintf(label, sizeof label, "%s  -  %d unit%s standing", place_of(w, b.tile).c_str(),
                          b.units, b.units == 1 ? "" : "s");
            // A target selector (exempt from the toggle rule, as the body and market
            // combos are): pressing the chosen base keeps it chosen.
            if (ImGui::Selectable(label, m.base == b.id))
                m.base = b.id;
            m.bases.push_back({b.id, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f, b.units});
            ImGui::PopID();
        }
        ImGui::Separator();
    }

    entity_id base_tile = null_entity;
    for (const base_row& b : bases)
        if (b.id == m.base)
            base_tile = b.tile;

    // ── Roster ──────────────────────────────────────────────────────────────
    const auto avail = available_rows(w, actor, band);
    const campaign_roster_gate_input gate_in = campaign_gate_input(w, actor);
    const military_capability_params& mil = reg.military();

    // Newest band first (one band only in a modern campaign, BL-1941).
    std::stable_sort(order.begin(), order.end(), [&](std::uint16_t a, std::uint16_t b) {
        return static_cast<int>(table[a].band) > static_cast<int>(table[b].band);
    });

    // BL-1437: obsolete unit types are hidden unless the player asks to see them
    // (MILITARY.md § Land — the classes). With none marked there is nothing to show.
    int hidden = 0;
    for (const std::uint16_t idx : order)
        if (roster_row_obsolete(w, actor, idx))
            ++hidden;
    if (hidden > 0)
    {
        char label[64];
        std::snprintf(label, sizeof label, "Show obsolete (%d)", hidden);
        ImGui::Checkbox(label, &m.show_obsolete);
    }

    const float btn_w = ImGui::CalcTextSize("Raise").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    for (const std::uint16_t idx : order)
    {
        const roster_row& row = table[idx];
        const bool obsolete = roster_row_obsolete(w, actor, idx);
        if (obsolete && !m.show_obsolete)
            continue;
        ImGui::PushID(static_cast<int>(idx));

        const bool fieldable = std::find(avail.begin(), avail.end(), &row) != avail.end();
        const float price = mil.hire_base_cost + mil.hire_cost_per_power * static_cast<float>(row.power_mod);

        std::string reason;
        if (!fieldable)
        {
            reason = missing_gate(row, gate_in);
            if (reason.empty())
                reason = "Not fieldable in this age.";
        }
        else if (base_tile == null_entity)
            reason = "No military base to raise it at.";
        else if (recruit_pool(w, actor, recruit_theatre::land) < hire_unit_recruits(idx))
            // BL-1463 (MILITARY.md § Recruits): the seam's own refusal, in its words.
            reason = recruit_shortfall_text(hire_unit_recruits(idx),
                                            recruit_pool(w, actor, recruit_theatre::land)) + ".";
        const hire_goods_reading goods = read_land_hire_goods(w, actor, idx);
        if (reason.empty())
            reason = payment_reason(price, room, goods);
        const bool enabled = reason.empty();

        // One line: the name (its card on hover), then price and Raise at the right edge.
        const float line_x = ImGui::GetCursorPosX();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        if (fieldable && !obsolete) ImGui::TextUnformatted(row.name);
        else if (obsolete)          ImGui::TextDisabled("%s (obsolete)", row.name);
        else                        ImGui::TextDisabled("%s", row.name);
        const ImVec2 name_c = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
        {
            // The unit this row raises: its type with its class's live design kit.
            unit_component probe{};
            probe.type = idx;
            probe.kit  = design_of(w, actor, land_class_for(row));
            const land_combat_stats st = unit_land_stats(probe);
            row_card_tooltip(s, "raise_card", row.name, land_class_label(land_class_for(row)),
                             land_design_stat_bands(reg, land_class_for(row), st, st));
        }
        const std::string price_s = fmt::credits(price);
        const float price_w = ImGui::CalcTextSize(price_s.c_str()).x;
        ImGui::SameLine(line_x + avail_w - btn_w - price_w - ImGui::GetStyle().ItemSpacing.x);
        if (enabled && price <= room) ImGui::TextUnformatted(price_s.c_str());
        else                          ImGui::TextDisabled("%s", price_s.c_str());
        ImGui::SameLine(line_x + avail_w - btn_w);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button("Raise", {btn_w, 0.0f}) && enabled)
        {
            // The ledger is a door onto the hire verb, never a second hire path:
            // app::render executes this request through `hire_unit`.
            s.construction.pending_hire_tile      = base_tile;
            s.construction.pending_hire_unit_type = idx;
            s.construction.last_message.clear();
            m.raise_pressed = true;
            m.raise_row     = static_cast<int>(idx);
            m.raise_refused = false;
            m.air_raise_row = -1;
        }
        ImGui::EndDisabled();
        // Why Raise is off, or why the seam refused this row's last press, is the
        // button's tooltip - never ledger text (Ben, 2026-10-30).
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            std::string why = reason;
            if (enabled && m.raise_pressed && m.raise_refused && m.raise_row == static_cast<int>(idx))
                why = s.construction.last_message;
            raise_tooltip(why, price, room, goods);
        }
        m.raises.push_back({idx, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                            (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f,
                            fieldable, enabled, price, reason, name_c.x, name_c.y});
        ImGui::Spacing();
        ImGui::PopID();
    }

    // ── Muster queue ────────────────────────────────────────────────────────
    ImGui::Separator();
    chrome::label("Mustering"); // BL-1781: a field label
    std::vector<const muster_order*> queue;
    for (const muster_order& o : w.musters)
        if (mine(o.owner))
            queue.push_back(&o);
    std::sort(queue.begin(), queue.end(),
              [](const muster_order* a, const muster_order* b) { return a->id < b->id; });
    if (queue.empty())
        ImGui::TextDisabled("Nothing mustering.");
    for (const muster_order* o : queue)
    {
        ImGui::PushID(static_cast<int>(o->id));
        const char* name = o->unit_type < table.size() ? table[o->unit_type].name : "Unknown unit";
        const auto bit = w.buildings.find(o->base);
        const std::string where = bit != w.buildings.end() ? place_of(w, bit->second.tile) : "a lost base";
        ImGui::Text("%s", name);
        ImGui::SameLine();
        ImGui::TextDisabled("at %s", where.c_str());
        const int   total = std::max(1, static_cast<int>(o->days_total));
        const int   left  = std::max(0, static_cast<int>(o->days_remaining));
        const float frac  = std::clamp(static_cast<float>(total - left) / static_cast<float>(total), 0.0f, 1.0f);
        char overlay[48];
        std::snprintf(overlay, sizeof overlay, "%d d left", left);
        ImGui::ProgressBar(frac, ImVec2{-1.0f, 0.0f}, overlay);
        ++m.queue_rows;
        ImGui::PopID();
    }
}

/// Recruit's AIR theatre (military.md § Grouped by theatre; MILITARY.md § Air): the
/// airbase picker, one row per air class raising a wing through `hire_wing`, and
/// the player's wings, each a press that selects it.
void draw_recruit_air(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id actor = viewing_seat(w);
    const std::vector<air_roster_row>& table = air_roster_table();

    // ── Airbases ── the one door a wing is hired at (a military base hosts none).
    std::vector<base_row> bases;
    for (const auto& [bid, bc] : w.buildings)
        if (bc.type == building_type::airbase && bc.ticks_remaining <= 0
            && !bc.decommissioned && owner_holds(w, actor, bid))
            bases.push_back({bid, bc.tile, 0});
    std::sort(bases.begin(), bases.end(),
              [](const base_row& a, const base_row& b) { return a.id < b.id; });
    for (base_row& b : bases)
        for (const auto& [wid, wg] : w.wings)
            if (wg.airbase == b.id)
                ++b.units;

    if (bases.empty())
    {
        m.air_base = null_entity;
        static const char* const k_no_airbase_why =
            "Every wing is raised at an airbase. A military base hosts none.";
        ImGui::TextUnformatted("No airbase");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", k_no_airbase_why);
        if (ImGui::Button("Find a site for an airbase"))
            open_site_finder_for(w, reg, s, building_type::airbase);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", k_no_airbase_why);
        ImGui::Separator();
    }
    else
    {
        if (std::none_of(bases.begin(), bases.end(),
                         [&](const base_row& b) { return b.id == m.air_base; }))
            m.air_base = bases.front().id;
        chrome::label("Raise at"); // BL-1781: a field label
        for (const base_row& b : bases)
        {
            ImGui::PushID(static_cast<int>(b.id) + 0x30000);
            char label[160];
            std::snprintf(label, sizeof label, "%s  -  %d wing%s based", place_of(w, b.tile).c_str(),
                          b.units, b.units == 1 ? "" : "s");
            // A target selector, exempt from the toggle rule, as the land picker is.
            if (ImGui::Selectable(label, m.air_base == b.id))
                m.air_base = b.id;
            m.air_bases.push_back({b.id, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f, b.units});
            ImGui::PopID();
        }
        ImGui::Separator();
    }
    entity_id base_tile = null_entity;
    for (const base_row& b : bases)
        if (b.id == m.air_base)
            base_tile = b.tile;

    // ── Air roster ──
    const float room  = purse_room_of(w, actor);
    const auto  avail = available_air_rows(w, actor);
    const campaign_roster_gate_input gate_in = campaign_gate_input(w, actor);
    const entity_id nation = viewing_nation(w);
    const float btn_w = ImGui::CalcTextSize("Raise").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const air_roster_row&  row = table[i];
        const std::uint16_t    idx = static_cast<std::uint16_t>(i);
        const air_class_stats& cs  = reg.military().air.cls[static_cast<std::size_t>(row.cls)];
        const bool  fieldable = std::find(avail.begin(), avail.end(), idx) != avail.end();
        const float price     = cs.hire_cost;
        ImGui::PushID(static_cast<int>(idx) + 0x40000);

        // The seam's own placement and fielding checks (`hire_wing_check`), then the
        // credit leg; the goods leg is the seam's answer on the press.
        std::string reason;
        if (!fieldable)
        {
            reason = missing_air_gate(row.gate, gate_in);
            if (reason.empty())
                reason = "Not fieldable now.";
        }
        else if (base_tile == null_entity)
            reason = "No airbase to raise it at.";
        else if (const corp_command_result hc = hire_wing_check(w, reg, actor, base_tile, idx);
                 hc == corp_command_result::rejected_no_recruits)
            // BL-1463 (MILITARY.md § Recruits): the crew the air pool cannot fill.
            reason = recruit_shortfall_text(wing_crew(reg, idx),
                                            recruit_pool(w, actor, recruit_theatre::air)) + ".";
        else if (hc != corp_command_result::applied)
            reason = "Cannot be raised at this airbase.";
        const hire_goods_reading goods = read_air_hire_goods(w, reg, actor, idx);
        if (reason.empty())
            reason = payment_reason(price, room, goods);
        const bool enabled = reason.empty();

        const float line_x  = ImGui::GetCursorPosX();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        if (fieldable) ImGui::TextUnformatted(row.name);
        else           ImGui::TextDisabled("%s", row.name);
        const ImVec2 name_c = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
        {
            const air_combat_stats st = air_design_totals(reg, row.cls, air_design_of(w, nation, row.cls));
            row_card_tooltip(s, "raise_card", row.name,
                             std::string(air_class_label(row.cls)) + " - " + missions_of(reg, row.cls),
                             air_design_stat_bands(st, st));
        }
        const std::string price_s = fmt::credits(price);
        const float price_w = ImGui::CalcTextSize(price_s.c_str()).x;
        const float gap_x   = ImGui::GetStyle().ItemSpacing.x;
        // A long name ("Airborne Early Warning Wing") would run under the price at
        // the column's narrow width: the price then moves to the class line below.
        const bool price_inline =
            ImGui::CalcTextSize(row.name).x + 2.0f * gap_x + price_w + btn_w <= avail_w;
        if (price_inline)
        {
            ImGui::SameLine(line_x + avail_w - btn_w - price_w - gap_x);
            if (price <= room) ImGui::TextUnformatted(price_s.c_str());
            else               ImGui::TextDisabled("%s", price_s.c_str());
        }
        ImGui::SameLine(line_x + avail_w - btn_w);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button("Raise", {btn_w, 0.0f}) && enabled)
        {
            // A door onto the hire verb: app::render sends `hire_wing`.
            m.pending_wing_tile = base_tile;
            m.pending_wing_row  = idx;
            m.air_message.clear();
            s.construction.last_message.clear();
            m.raise_pressed     = true;
            m.air_raise_row     = static_cast<int>(idx);
            m.air_raise_refused = false;
            m.raise_row         = -1;
        }
        ImGui::EndDisabled();
        // As the land rows: a refusal is the Raise tooltip, never ledger text.
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            std::string why = reason;
            if (enabled && m.raise_pressed && m.air_raise_refused && m.air_raise_row == static_cast<int>(idx))
                why = m.air_message;
            raise_tooltip(why, price, room, goods);
        }
        m.air_raises.push_back({idx, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f,
                                fieldable, enabled, price, reason, name_c.x, name_c.y});

        // A long name pushes the price under it; the numbers are the name's card.
        if (!price_inline)
            ImGui::TextDisabled("%s", price_s.c_str());
        ImGui::Spacing();
        ImGui::PopID();
    }

    // ── Your wings ── each a press that selects it (its card sets the mission).
    ImGui::Separator();
    chrome::label("Your wings"); // BL-1781: a field label
    int shown = 0;
    for (const auto& [wid, wg] : w.wings)
    {
        if (!(wg.owner == actor || wg.owner == viewing_seat(w)))
            continue;
        ++shown;
        ImGui::PushID(static_cast<int>(wid) + 0x50000);
        char label[200];
        const entity_id tile = wing_base_tile(w, wg);
        if (wg.muster_days > 0)
            std::snprintf(label, sizeof label, "%s  -  mustering, %d d left", wing_display_name(w, wid),
                          wg.muster_days);
        else if (wg.mission == air_mission::none)
            std::snprintf(label, sizeof label, "%s  -  no mission", wing_display_name(w, wid));
        else
            std::snprintf(label, sizeof label, "%s  -  %s over %d province%s", wing_display_name(w, wid),
                          air_mission_label(wg.mission), static_cast<int>(wg.provinces.size()),
                          wg.provinces.size() == 1 ? "" : "s");
        if (ImGui::Selectable(label, s.selected_entity == wid))
        {
            s.clear_convoy_selection();
            s.clear_front_selection();
            s.clear_lens_region_selection();
            s.selected_entity      = wid;
            s.selection_unit_group = false;
            s.selected_province    = 0;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Select this wing (based at %s)",
                              tile != null_entity ? place_of(w, tile).c_str() : "a lost airbase");
        m.wing_rows.push_back({wid, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
        ImGui::PopID();
    }
    if (shown == 0)
        ImGui::TextDisabled("No wings yet.");
}

/// A ship design's card bands: the class's numbers plus its live kit's, as the ship
/// designer totals them.
stat_bands ship_row_bands(const recipe_registry& reg, ship_class c, const unit_design& d)
{
    sea_ship probe;
    probe.type = static_cast<std::uint16_t>(c); // the sea rows are one per class, in class order
    probe.kit  = d;
    const ship_live_stats st = ship_stats(reg, probe);
    return ship_design_stat_bands(st, st, reg.military().sea.cls[static_cast<std::size_t>(c)].range);
}

/// What class @p c does, in words: "Patrol, Escort, Raid, Blockade"; a transport carries.
std::string sea_missions_of(const recipe_registry& reg, ship_class c)
{
    std::string out;
    for (int mi = 1; mi < sea_mission_count; ++mi)
        if (ship_class_works(reg, c, static_cast<sea_mission>(mi)))
        {
            if (!out.empty()) out += ", ";
            out += sea_mission_label(static_cast<sea_mission>(mi));
        }
    return out.empty() ? std::string("Carries land units") : out;
}

/// The SEA theatre of Recruit (military.md § Grouped by theatre): the nation's ports under a
/// picker, the four ship rows raising at the chosen one, and its ships, each a press that
/// selects it. As the Air theatre, with the sea pool in the header.
void draw_recruit_sea(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id actor = viewing_seat(w);
    const std::vector<ship_roster_row>& table = ship_roster_table();

    if (m.raise_pressed && m.raise_row < 0 && m.air_raise_row < 0 && !m.sea_raise_refused
        && !m.sea_message.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", m.sea_message.c_str());

    // ── Ports ──
    const std::vector<entity_id> ports = player_ports(w, actor);
    if (ports.empty())
    {
        m.sea_base = null_entity;
        ImGui::TextUnformatted("No port");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Every ship is raised at a port, and a port makes sea recruits.");
    }
    else
    {
        if (std::find(ports.begin(), ports.end(), m.sea_base) == ports.end())
            m.sea_base = ports.front();
        chrome::label("Ports"); // BL-1781: a field label
        for (const entity_id pid : ports)
        {
            ImGui::PushID(static_cast<int>(pid) + 0x70000);
            const auto bit = w.buildings.find(pid);
            int homed = 0;
            for (const auto& [sid, sh] : w.ships)
                if (sh.home_port == pid)
                    ++homed;
            char label[200];
            std::snprintf(label, sizeof label, "%s  -  %d ship%s",
                          bit != w.buildings.end() ? place_of(w, bit->second.tile).c_str() : "Unknown ground",
                          homed, homed == 1 ? "" : "s");
            // A target selector, exempt from the toggle rule, as the base pickers are.
            if (ImGui::Selectable(label, m.sea_base == pid))
                m.sea_base = pid;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Raise ships here. This port makes sea recruits every month.");
            m.ports.push_back({pid, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f, homed});
            ImGui::PopID();
        }
        ImGui::Separator();
    }
    entity_id port_tile = null_entity;
    if (const auto bit = w.buildings.find(m.sea_base); bit != w.buildings.end())
        port_tile = bit->second.tile;

    // ── The sea roster ──
    const float room  = purse_room_of(w, actor);
    const auto  avail = available_ship_rows(w, actor);
    const campaign_roster_gate_input gate_in = campaign_gate_input(w, actor);
    const entity_id nation = viewing_nation(w);
    const float btn_w = ImGui::CalcTextSize("Raise").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        const ship_roster_row&  row = table[i];
        const std::uint16_t     idx = static_cast<std::uint16_t>(i);
        const ship_class_stats& cs  = reg.military().sea.cls[static_cast<std::size_t>(row.cls)];
        const bool  fieldable = std::find(avail.begin(), avail.end(), idx) != avail.end();
        const float price     = cs.hire_cost;
        ImGui::PushID(static_cast<int>(idx) + 0x80000);

        // The seam's own checks (`hire_ship_check`), then the credit leg; the goods leg is
        // the seam's answer on the press.
        std::string reason;
        if (!fieldable)
        {
            reason = missing_air_gate(row.gate, gate_in);
            if (reason.empty())
                reason = "Not fieldable now.";
        }
        else if (port_tile == null_entity)
            reason = "No port to raise it at.";
        else if (const corp_command_result hc = hire_ship_check(w, reg, actor, port_tile, idx);
                 hc == corp_command_result::rejected_no_recruits)
            reason = recruit_shortfall_text(ship_crew(reg, idx), recruit_pool(w, actor, recruit_theatre::sea)) + ".";
        else if (hc == corp_command_result::rejected_placement)
            reason = "This port opens on no sea."; // a lake's shore: a mouth is sea water
        else if (hc != corp_command_result::applied)
            reason = "Cannot be raised at this port.";
        const hire_goods_reading goods = read_ship_hire_goods(w, reg, actor, idx);
        if (reason.empty())
            reason = payment_reason(price, room, goods);
        const bool enabled = reason.empty();

        const float line_x  = ImGui::GetCursorPosX();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        if (fieldable) ImGui::TextUnformatted(row.name);
        else           ImGui::TextDisabled("%s", row.name);
        const ImVec2 name_c = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
        row_card_tooltip(s, "raise_card", row.name,
                         std::string(ship_class_label(row.cls)) + " - " + sea_missions_of(reg, row.cls),
                         ship_row_bands(reg, row.cls, ship_design_of(w, nation, row.cls)));
        const std::string price_s = fmt::credits(price);
        const float price_w = ImGui::CalcTextSize(price_s.c_str()).x;
        const float gap_x   = ImGui::GetStyle().ItemSpacing.x;
        const bool price_inline = ImGui::CalcTextSize(row.name).x + 2.0f * gap_x + price_w + btn_w <= avail_w;
        if (price_inline)
        {
            ImGui::SameLine(line_x + avail_w - btn_w - price_w - gap_x);
            if (price <= room) ImGui::TextUnformatted(price_s.c_str());
            else               ImGui::TextDisabled("%s", price_s.c_str());
        }
        ImGui::SameLine(line_x + avail_w - btn_w);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button("Raise", {btn_w, 0.0f}) && enabled)
        {
            m.pending_ship_tile = port_tile;
            m.pending_ship_row  = idx;
            m.sea_message.clear();
            s.construction.last_message.clear();
            m.air_message.clear();
            m.raise_pressed     = true;
            m.sea_raise_row     = static_cast<int>(idx);
            m.sea_raise_refused = false;
            m.raise_row         = -1;
            m.air_raise_row     = -1;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            std::string why = reason;
            if (enabled && m.raise_pressed && m.sea_raise_refused && m.sea_raise_row == static_cast<int>(idx))
                why = m.sea_message;
            raise_tooltip(why, price, room, goods);
        }
        m.sea_raises.push_back({idx, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f,
                                fieldable, enabled, price, reason, name_c.x, name_c.y});

        // A long name pushes the price under it; the numbers are the name's card.
        if (!price_inline)
            ImGui::TextDisabled("%s", price_s.c_str());
        ImGui::Spacing();
        ImGui::PopID();
    }

    // ── Your ships ── each a press that selects it (its card gives its orders).
    ImGui::Separator();
    chrome::label("Your ships"); // BL-1781: a field label
    int shown = 0;
    for (const auto& [sid, sh] : w.ships)
    {
        if (!(sh.owner == actor || sh.owner == viewing_seat(w)))
            continue;
        ++shown;
        ImGui::PushID(static_cast<int>(sid) + 0x90000);
        char label[240];
        std::snprintf(label, sizeof label, "%s  -  %s", ship_display_name(w, sid), ship_status_text(w, reg, sid).c_str());
        if (ImGui::Selectable(label, s.selected_entity == sid))
        {
            s.clear_convoy_selection();
            s.clear_front_selection();
            s.clear_lens_region_selection();
            s.selected_entity      = sid;
            s.selection_unit_group = false;
            s.selected_province    = 0;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Select this ship");
        m.ship_rows.push_back({sid, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                               (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
        ImGui::PopID();
    }
    if (shown == 0)
        ImGui::TextDisabled("No ships yet.");
}

/// BL-1800 (military.md § Grouped by theatre; SPACE_FLEETS.md § Raising and launching):
/// what one space Raise would take at one site, read off the same stores the verb
/// reads (`raise_space_unit_at_pad` / `_at_shipyard`) and in the verb's order, so a
/// live press is one the seam takes. `reason` empty = the press is live.
struct space_raise_reading
{
    float       price  = 0.0f; ///< Credits for the kit and a full tank; 0 when unpriced.
    float       boost  = 0.0f; ///< A pad: the climb's boost.
    float       banked = 0.0f; ///< A pad: the boost it holds.
    float       tank   = 0.0f;
    int         crew   = 0;
    std::array<float, resource_count> goods{};
    std::string reason;
};

space_raise_reading read_space_raise(const world& w, const recipe_registry& reg, entity_id nation, space_hull h,
                                     entity_id pad, int working_yards)
{
    space_raise_reading r;
    space_unit_params up = reg.space_units();
    up.reservation_mult  = reg.price_band().reservation_mult; // as the seam prices it
    const space_unit_result gate = space_raise_ready(w, nation, h);
    if (gate == space_unit_result::rejected_no_design)
    {
        r.reason = "No saved design: open the design canvas.";
        return r;
    }
    if (gate == space_unit_result::rejected_tech_locked)
    {
        const std::string node = space_research_node_for(space_hull_table()[static_cast<std::size_t>(h)].key);
        r.reason = "Not researched: " + (node.empty() ? std::string("the hull or a module") : node) + ".";
        return r;
    }
    if (gate != space_unit_result::ok)
    {
        r.reason = "Cannot be raised: " + space_unit_refusal_text(static_cast<std::uint8_t>(gate));
        return r;
    }
    const space_design_stats st = evaluate_space_design(h, *space_unit_design_of(w, nation, h));
    r.tank  = st.tank;
    r.crew  = st.crew;
    r.goods = st.goods;
    entity_id market = null_entity;
    if (pad != null_entity)
    {
        const building_component& b = w.buildings.at(pad);
        const auto tit = w.tiles.find(b.tile);
        const entity_id body = tit != w.tiles.end() ? tit->second.body : null_entity;
        if (!space_hull_table()[static_cast<std::size_t>(h)].surface_launch)
            r.reason = "Built at a Shipyard only.";
        else if (space_launch_pad_of(w, nation, body) != pad)
            r.reason = b.state_idle ? "This pad is idled."
                     : !(b.workforce_assigned > 0.0f) ? "This pad has no workers."
                                                      : "Another of your pads on this body launches.";
        else if (space_blockaded(w, nation, body))
            r.reason = "The body is blockaded: no launch reaches orbit.";
        if (!r.reason.empty())
            return r;
        r.boost  = space_climb_boost(w, up, nation, body, st.dry_mass + st.tank);
        r.banked = space_pad_boost(w, pad);
        market   = space_market_on_body(w, b.tile, body);
    }
    else
    {
        if (working_yards <= 0)
        {
            r.reason = "The station's Shipyard is not working.";
            return r;
        }
        market = space_home_market_of(w, nation); // a yard buys off the home shelf
    }
    if (market == null_entity)
    {
        r.reason = "No market to buy the kit from.";
        return r;
    }
    std::array<float, resource_count> lot = st.goods;
    lot[static_cast<std::size_t>(resource_type::propellant)] += st.tank;
    float credits = 0.0f;
    if (!space_quote_lot(w, up, market, lot, &credits, nation))
    {
        // Name the good the shelf is short of: the first whose own lot fails.
        for (std::size_t g = 0; g < resource_count; ++g)
        {
            if (!(lot[g] > 0.0f))
                continue;
            std::array<float, resource_count> one{};
            one[g] = lot[g];
            float c = 0.0f;
            if (!space_quote_lot(w, up, market, one, &c, nation))
            {
                char buf[160];
                std::snprintf(buf, sizeof buf,
                              shq_good(g) ? "Your SHQ on this body holds less than %.0f %s."
                                          : "The shelf cannot sell %.0f %s.", static_cast<double>(lot[g]),
                              resource_name(static_cast<resource_type>(g)));
                r.reason = buf;
                return r;
            }
        }
        r.reason = "The shelf cannot fill the kit and a full tank.";
        return r;
    }
    r.price = credits;
    const nation_component& nc = w.nations.at(nation);
    if (pad != null_entity && !std::isfinite(r.boost))
        r.reason = "The climb from this body cannot be paid.";
    else if (pad != null_entity && r.boost > 0.0f && !(r.banked >= r.boost))
    {
        char buf[160];
        std::snprintf(buf, sizeof buf, "The pad holds %.1f of the %.1f boost the climb needs; it banks some each day.",
                      static_cast<double>(r.banked), static_cast<double>(r.boost));
        r.reason = buf;
    }
    else if (pad != null_entity && !rocket_pad_has_rocket(w, pad)) // BL-1922
        r.reason = "The pad holds no whole rocket; it buys them off its market as a Rocket Works makes them.";
    else if (!(nc.treasury >= credits))
        r.reason = "The treasury cannot pay " + fmt::credits(credits) + ".";
    else if (nc.astronauts < st.crew)
        r.reason = "Needs " + std::to_string(st.crew) + " astronauts; the pool holds "
                 + std::to_string(nc.astronauts) + ".";
    return r;
}

/// Recruit's SPACE theatre (BL-1800; BL-1829, space recruit table): laid out as the land,
/// air and sea theatres are - the raising-site picker first (each of the nation's
/// Launchpads, and each of its stations with a Shipyard, as land picks a military base),
/// then one row per hull raising at the chosen site (its name, build days and cost, and a
/// Raise press greyed with its reason in the tooltip), then the hulls under construction
/// with their days left (BL-1828), where land shows its mustering units.
void draw_recruit_space(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id nation = viewing_nation(w);
    const auto& hulls = space_hull_table();

    // The seam's answer to the last space Raise: a result line; a refusal is the
    // pressed row's Raise tooltip instead (as the land rows, Ben 2026-10-30).
    const bool answered = m.space_raise_hull >= 0 && !s.space.message.empty();
    const bool refused  = answered && s.space.message.find("refused") != std::string::npos;
    if (answered && !refused)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", s.space.message.c_str());

    if (nation == null_entity || w.nations.find(nation) == w.nations.end())
    {
        ImGui::TextDisabled("You hold no nation.");
        return;
    }
    ImGui::Text("Astronauts %d ready", w.nations.at(nation).astronauts);

    // ── Sites ── (as land's "Raise at" base picker)
    struct site { entity_id id = null_entity; bool station = false; int yards = 0, working = 0; };
    std::vector<site> sites;
    for (const auto& [bid, bc] : w.buildings) // ascending
        if (bc.type == building_type::launchpad && bc.ticks_remaining <= 0 && !bc.decommissioned
            && owner_holds(w, nation, bid))
            sites.push_back({bid, false, 0, 0});
    for (const auto& [sid, stn] : w.stations) // ascending
    {
        if (stn.owner != nation)
            continue;
        int yards = 0;
        for (const entity_id a : stn.slots)
        {
            const auto ait = w.space_assets.find(a);
            if (a != null_entity && ait != w.space_assets.end()
                && ait->second.module == static_cast<uint8_t>(station_module_kind::shipyard))
                ++yards;
        }
        if (yards == 0)
            continue;
        int working = 0;
        const station_budget sb = evaluate_station_budget(w, reg.stations(), sid, w.current_econ_tick);
        for (const entity_id e : sb.working)
        {
            const auto ait = w.space_assets.find(e);
            if (ait != w.space_assets.end() && ait->second.module == static_cast<uint8_t>(station_module_kind::shipyard))
                ++working;
        }
        sites.push_back({sid, true, yards, working});
    }
    m.space_sites = static_cast<int>(sites.size());
    const auto site_name = [&](entity_id id) -> std::string {
        if (const auto bit = w.buildings.find(id); bit != w.buildings.end())
        {
            std::string n = "Launchpad - " + place_of(w, bit->second.tile);
            if (const auto tit = w.tiles.find(bit->second.tile); tit != w.tiles.end())
                if (const auto bod = w.bodies.find(tit->second.body); bod != w.bodies.end())
                    n += ", " + bod->second.name;
            return n;
        }
        if (const auto sit = w.stations.find(id); sit != w.stations.end())
            return "Station - " + orbital_node_display_name(w, sit->second.node);
        return "a lost site";
    };
    if (sites.empty())
    {
        m.space_site = null_entity;
        ImGui::TextUnformatted("No Launchpad or Shipyard");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A space unit is raised at a Launchpad, or at a station with a Shipyard.");
        ImGui::Separator();
    }
    else
    {
        if (std::none_of(sites.begin(), sites.end(), [&](const site& st) { return st.id == m.space_site; }))
            m.space_site = sites.front().id;
        chrome::label("Raise at"); // as land's base picker
        for (const site& st : sites)
        {
            ImGui::PushID(static_cast<int>(st.id) + 0xA0000);
            char label[240];
            if (!st.station)
                std::snprintf(label, sizeof label, "%s  -  boost %.1f banked", site_name(st.id).c_str(),
                              static_cast<double>(space_pad_boost(w, st.id)));
            else
                std::snprintf(label, sizeof label, "%s  -  Shipyard %d of %d working", site_name(st.id).c_str(),
                              st.working, st.yards);
            // A target selector (exempt from the toggle rule, as the base pickers are).
            if (ImGui::Selectable(label, m.space_site == st.id))
                m.space_site = st.id;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", st.station ? "A Shipyard raises any hull, docked here; no climb to pay."
                                                   : "A pad raises a hull that launches from a surface, into this "
                                                     "body's low orbit; the climb spends the pad's boost.");
            m.space_site_rows.push_back({st.id, st.station,
                                         (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                         (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
            ImGui::PopID();
        }
        ImGui::Separator();
    }

    // ── The hulls ── one line each, as the land roster: name, build days, cost, Raise.
    const site* chosen = nullptr;
    for (const site& st : sites)
        if (st.id == m.space_site)
            chosen = &st;
    if (chosen != nullptr)
    {
        // BL-1819 (space designer tidy): obsolete designs are hidden unless the player
        // asks to see them - the land roster's idiom (BL-1437).
        {
            int hidden = 0;
            for (std::size_t hi = 0; hi < space_hull_count; ++hi)
                if (const space_design_label* l = space_design_label_of(w, nation, static_cast<space_hull>(hi));
                    !space_hull_retired(static_cast<space_hull>(hi)) && l != nullptr && l->obsolete)
                    ++hidden;
            m.space_obsolete_hidden = hidden;
            char label[64];
            std::snprintf(label, sizeof label, "Show obsolete (%d)##space", hidden);
            ImGui::Checkbox(label, &m.show_obsolete_space);
            m.space_show_obsolete_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
            m.space_show_obsolete_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
        }
        entity_id body = null_entity;
        if (!chosen->station)
            if (const auto tit = w.tiles.find(w.buildings.at(chosen->id).tile); tit != w.tiles.end())
                body = tit->second.body;
        const float btn_w = ImGui::CalcTextSize("Raise").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float gap_x = ImGui::GetStyle().ItemSpacing.x;
        for (std::size_t hi = 0; hi < space_hull_count; ++hi)
        {
            const space_hull h = static_cast<space_hull>(hi);
            if (space_hull_retired(h)) // BL-1924
                continue;
            const space_design_label* lab = space_design_label_of(w, nation, h);
            const bool obsolete = lab != nullptr && lab->obsolete; // BL-1819
            if (obsolete && !m.show_obsolete_space)
                continue;
            ImGui::PushID(static_cast<int>(hi));
            const space_raise_reading rr = read_space_raise(w, reg, nation, h, chosen->station ? null_entity : chosen->id,
                                                            chosen->working);
            const bool  enabled = rr.reason.empty() && !s.spectating;
            const int   days    = space_hull_build_days(h);
            const float line_x  = ImGui::GetCursorPosX();
            const float avail_w = ImGui::GetContentRegionAvail().x;

            const std::string title = space_design_title(w, nation, static_cast<int>(hi));
            if (obsolete)                    ImGui::TextDisabled("%s (obsolete)", title.c_str());
            else if (rr.reason.empty())      ImGui::TextUnformatted(title.c_str());
            else                             ImGui::TextDisabled("%s", title.c_str());
            const ImVec2 name_c = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                   (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
            if (ImGui::IsItemHovered())
            {
                const space_design* d = space_unit_design_of(w, nation, h);
                ImGui::BeginTooltip();
                ImGui::Text("%s", hulls[hi].name);
                if (d != nullptr)
                {
                    const space_design_stats ds = evaluate_space_design(h, *d);
                    ImGui::TextDisabled("Delta-v %.1f, cargo %.0f, firepower %.0f, armour %.0f, hull %.0f",
                                        static_cast<double>(ds.dv_capacity), static_cast<double>(ds.cargo),
                                        static_cast<double>(ds.firepower), static_cast<double>(ds.armour),
                                        static_cast<double>(ds.hull_points));
                }
                ImGui::TextDisabled("Under construction %d days before it joins.", days);
                ImGui::EndTooltip();
            }
            // The right edge, as the land row: the build days and the cost, then Raise.
            char days_s[48];
            std::snprintf(days_s, sizeof days_s, "%d crew, %d d", rr.crew, days);
            const std::string price_s = rr.price > 0.0f ? fmt::credits(rr.price) : std::string("-");
            const float days_w  = ImGui::CalcTextSize(days_s).x;
            const float price_w = ImGui::CalcTextSize(price_s.c_str()).x;
            const float price_x = line_x + avail_w - btn_w - price_w - gap_x;
            const float days_x  = price_x - days_w - 2.0f * gap_x;
            const bool  inline_figs = ImGui::CalcTextSize(title.c_str()).x + gap_x <= days_x - line_x;
            if (inline_figs)
            {
                ImGui::SameLine(days_x);
                ImGui::TextDisabled("%s", days_s);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Takes %d astronaut%s; %d ready.\nUnder construction %d days at the site before it joins.",
                                      rr.crew, rr.crew == 1 ? "" : "s", w.nations.at(nation).astronauts, days);
                ImGui::SameLine(price_x);
                if (enabled) ImGui::TextUnformatted(price_s.c_str());
                else         ImGui::TextDisabled("%s", price_s.c_str());
            }
            ImGui::SameLine(line_x + avail_w - btn_w);
            ImGui::BeginDisabled(!enabled);
            if (ImGui::Button("Raise", {btn_w, 0.0f}) && enabled)
            {
                space_command c;
                c.nation = nation;
                c.verb   = static_cast<uint8_t>(space_verb::raise_unit);
                c.cls    = static_cast<uint8_t>(hi);
                if (chosen->station)
                    c.subject = chosen->id;
                else
                    c.node_body = body;
                s.space.pending.push_back(c);
                s.space.message.clear();
                m.space_raise_site = chosen->id;
                m.space_raise_hull = static_cast<int>(hi);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ImGui::BeginTooltip();
                if (refused && m.space_raise_site == chosen->id && m.space_raise_hull == static_cast<int>(hi))
                    ImGui::TextUnformatted(s.space.message.c_str());
                if (!rr.reason.empty())
                    ImGui::TextUnformatted(rr.reason.c_str());
                else if (s.spectating)
                    ImGui::TextUnformatted("A spectator issues nothing.");
                else
                    ImGui::Text("Raise a %s here for %s; it joins after %d days.", hulls[hi].name,
                                fmt::credits(rr.price).c_str(), days);
                if (!chosen->station && rr.price > 0.0f)
                    ImGui::TextDisabled("The climb spends %.1f boost of the %.1f banked.",
                                        static_cast<double>(rr.boost), static_cast<double>(rr.banked));
                bool any = rr.tank > 0.0f;
                for (std::size_t g = 0; g < resource_count; ++g)
                    any = any || rr.goods[g] > 0.0f;
                if (any)
                {
                    ImGui::Separator();
                    ImGui::TextDisabled(chosen->station ? "Bought off the home shelf:" : "Bought off the shelf:");
                    for (std::size_t g = 0; g < resource_count; ++g)
                        if (rr.goods[g] > 0.0f)
                            ImGui::Text("  %.0f %s", static_cast<double>(rr.goods[g]),
                                        resource_name(static_cast<resource_type>(g)));
                    ImGui::Text("  %.0f %s (a full tank)", static_cast<double>(rr.tank),
                                resource_name(resource_type::propellant));
                    if (rr.crew > 0)
                        ImGui::Text("  %d astronaut%s", rr.crew, rr.crew == 1 ? "" : "s");
                }
                ImGui::EndTooltip();
            }
            military_ledger_state::drawn_space_raise dr;
            dr.site       = chosen->id;
            dr.at_station = chosen->station;
            dr.hull       = static_cast<int>(hi);
            dr.x          = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
            dr.y          = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
            dr.name_x     = name_c.x;
            dr.name_y     = name_c.y;
            dr.enabled    = enabled;
            dr.price      = rr.price;
            dr.boost      = rr.boost;
            dr.build_days = days;
            dr.reason     = rr.reason;
            dr.obsolete   = obsolete;
            m.space_raises.push_back(dr);
            // A long name pushes the figures under it, as the sea rows do.
            if (!inline_figs)
                ImGui::TextDisabled("%s, %s", days_s, price_s.c_str());
            ImGui::Spacing();
            ImGui::PopID();
        }
    }

    // ── Under construction ── (BL-1828: as land's "Mustering" queue)
    ImGui::Separator();
    chrome::label("Under construction");
    int shown = 0;
    for (const auto& [uid, o] : w.space_raises) // ascending unit id
    {
        if (o.unit.owner != nation)
            continue;
        ++shown;
        ImGui::PushID(static_cast<int>(uid) + 0xB0000);
        ImGui::Text("%s", space_design_title(w, nation, static_cast<int>(o.unit.hull)).c_str());
        const ImVec2 c = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                          (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
        ImGui::SameLine();
        ImGui::TextDisabled("at %s", site_name(o.site).c_str());
        const int   total = std::max(1, static_cast<int>(o.days_total));
        const int   left  = std::max(0, static_cast<int>(o.days_left));
        const float frac  = std::clamp(static_cast<float>(total - left) / static_cast<float>(total), 0.0f, 1.0f);
        const bool  waiting = left == 0; // built: the day step holds it only for a blockade
        char overlay[64];
        if (waiting) std::snprintf(overlay, sizeof overlay, "built - the orbit is blockaded");
        else         std::snprintf(overlay, sizeof overlay, "%d d left", left);
        ImGui::ProgressBar(frac, ImVec2{-1.0f, 0.0f}, overlay);
        m.space_building.push_back({uid, static_cast<int>(o.unit.hull), o.site, left, total, waiting, c.x, c.y});
        ImGui::PopID();
    }
    if (shown == 0)
        ImGui::TextDisabled("Nothing under construction.");
}

/// The SEA theatre of Design: the four ship classes, each opening the designer on its own
/// slots (hull, armament, sensors; a transport has no armament).
void draw_design_sea(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id nation = viewing_nation(w);
    for (int c = 0; c < ship_class_count; ++c)
    {
        const ship_class sc = static_cast<ship_class>(c);
        ImGui::PushID(c + 0xA0000);
        if (ImGui::Selectable(ship_class_label(sc), ship_designer_open_on(s, sc)))
            toggle_ship_designer(s, sc);
        row_card_tooltip(s, "design_card", ship_class_label(sc), sea_missions_of(reg, sc),
                         ship_row_bands(reg, sc, ship_design_of(w, nation, sc)),
                         "Press to open the designer. Kit choices open as Naval research lands.");
        m.sea_class_rows.push_back({c, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                    (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
        ImGui::PopID();
    }
}

void draw_design(const world& w, const recipe_registry& reg, ui_state& s)
{
    // The tab's intro copy is the class rows' tooltip and the Design tab's
    // (Ben, 2026-10-30): the ledger shows controls and data only.
    const entity_id nation = viewing_nation(w);
    military_ledger_state& m = s.military;
    {
        // every land class but `none`; the ship classes; BL-1609: the space hulls a nation may design
        const int counts[4] = {land_class_count - 1, air_class_count, ship_class_count,
                               static_cast<int>(space_hulls_buildable)};
        theatre_tabs(m, 1, counts);
    }
    if (m.theatre[1] == 3)
    {
        draw_space_hull_designs(w, s); // BL-1609 (circum_units.hpp)
        return;
    }
    if (m.theatre[1] == 2)
    {
        draw_design_sea(w, reg, s);
        return;
    }
    if (m.theatre[1] == 0)
    {
        for (int c = 0; c < land_class_count; ++c)
        {
            const land_class lc = static_cast<land_class>(c);
            if (lc == land_class::none)
                continue;
            // The designer's door (military.md § The designer). Lit while the designer
            // is open on this class, and a toggle: pressing the lit row closes it. Its
            // card - the class's plus its live kit's numbers (BL-1434) - is its hover.
            ImGui::PushID(c + 0x20000);
            if (ImGui::Selectable(land_class_label(lc), unit_designer_open_on(s, lc)))
                toggle_unit_designer(s, lc);
            {
                const land_combat_stats st = design_stats(w, nation, lc);
                row_card_tooltip(s, "design_card", land_class_label(lc), "Land class - its live design",
                                 land_design_stat_bands(reg, lc, st, st),
                                 "Press to open the designer. Kit choices open as military research lands.");
            }
            s.military.class_rows.push_back({c, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                             (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
            ImGui::PopID();
        }

        // BL-1437: UNIT TYPES — which the nation still raises. A ticked type is
        // obsolete and hidden from Recruit; every type listed starts live (BL-1941).
        // The press queues `set_unit_obsolete`, which app executes.
        ImGui::Separator();
        static const char* const k_obsolete_why =
            "Tick a type to mark it obsolete: Recruit hides it and it is no longer raised.";
        ImGui::TextUnformatted("Unit types");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", k_obsolete_why);
        const entity_id actor = viewing_seat(w);
        const std::vector<roster_row>& table = unit_roster_table();
        const roster_band band = campaign_roster_band_for(reg.era());
        std::vector<std::uint16_t> order;
        for (std::size_t i = 0; i < table.size(); ++i)
            if (campaign_unit_type(table[i], band)) // BL-1941: no pre-modern type
                order.push_back(static_cast<std::uint16_t>(i));
        std::stable_sort(order.begin(), order.end(), [&](std::uint16_t a, std::uint16_t b) {
            return static_cast<int>(table[a].band) > static_cast<int>(table[b].band);
        });
        for (const std::uint16_t idx : order)
        {
            ImGui::PushID(static_cast<int>(idx) + 0x10000);
            bool obsolete = roster_row_obsolete(w, actor, idx);
            if (m.pending_obsolete_row == static_cast<int>(idx))
                obsolete = m.pending_obsolete_value; // shows the press before the tick applies it
            if (ImGui::Checkbox(table[idx].name, &obsolete))
            {
                m.pending_obsolete_row   = static_cast<int>(idx);
                m.pending_obsolete_value = obsolete;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", k_obsolete_why);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", land_class_label(land_class_for(table[idx])));
            ImGui::PopID();
        }
        return;
    }

    // ── AIR (BL-1450): the six air classes beside the land ones, each opening the
    //    same full-canvas designer on its own slots (airframe, armament, avionics).
    {
        for (int c = 0; c < air_class_count; ++c)
        {
            const air_class ac = static_cast<air_class>(c);
            ImGui::PushID(c + 0x60000);
            if (ImGui::Selectable(air_class_label(ac), air_designer_open_on(s, ac)))
                toggle_air_designer(s, ac);
            {
                const air_combat_stats st = air_design_totals(reg, ac, air_design_of(w, nation, ac));
                row_card_tooltip(s, "design_card", air_class_label(ac), missions_of(reg, ac),
                                 air_design_stat_bands(st, st),
                                 "Press to open the designer. Kit choices open as military research lands.");
            }
            m.air_class_rows.push_back({c, (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                        (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
            ImGui::PopID();
        }
    }
}

/// The ledger's close closes the unit designer (Ben, 2026-10-30): on the open ->
/// closed edge, whatever path closed it (the rail toggle, the active tab's re-press,
/// another ledger opening), a designer that is the open takeover is folded. The fold
/// goes through the designer's close catch, so an unsaved draft still asks first.
/// Edge, not level: a designer opened from a unit card with the ledger shut stays.
void close_designer_on_ledger_close(ui_state& s, bool open)
{
    military_ledger_state& m = s.military;
    if (m.was_open && !open
        && (s.expanded.surface == detail_surface::unit_designer
            || s.expanded.surface == detail_surface::air_designer
            || s.expanded.surface == detail_surface::ship_designer
            || s.expanded.surface == detail_surface::space_designer)) // BL-1799
        fold(s);
    m.was_open = open;
}

} // namespace


/// BL-1737 (military.md § Groups; MILITARY.md § Army groups): the player's army groups, one
/// row each in ordinal order. A press selects the group (the band shows its card), a double
/// press goes to it; the pin is the row's last cell, its width reserved first.
void draw_groups(const world& w, ui_state& s)
{
    s.army_drawn.ledger_rows.clear();
    const entity_id nation = viewing_nation(w);
    std::vector<entity_id> groups;
    for (const entity_id g : army_groups_of(w, nation))
        if (!army_group_members(w, g).empty())
            groups.push_back(g);
    {
        char head[48]; // BL-1781: a field label
        std::snprintf(head, sizeof head, "Army groups (%d)", static_cast<int>(groups.size()));
        chrome::label(head);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(groups.empty() ? "Select two or more of your units and press Form group."
                                         : "Press a group to show its card; double-press to go to it. "
                                           "Form more from any selection of two or more of your units.");
    if (groups.empty())
        return;
    const float frame_h = ImGui::GetFrameHeight();
    const float gap     = ImGui::GetStyle().ItemSpacing.x;
    const float row_w   = ImGui::GetContentRegionAvail().x;
    const float pin_w   = frame_h; // BL-1695: reserved before the row's text lays out
    const float text_w  = row_w - pin_w - gap;
    for (const entity_id g : groups)
    {
        const army_group_stats st = army_group_stats_of(w, g);
        ImGui::PushID(static_cast<int>(g));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float  lh = ImGui::GetTextLineHeight();
        const float  rh = lh * 2.0f + ImGui::GetStyle().ItemSpacing.y;
        const bool   lit = s.selection_army_group == g;
        if (ImGui::Selectable("##group_row", lit, ImGuiSelectableFlags_AllowDoubleClick, {text_w, rh}))
        {
            select_army_group(w, s, g);
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                const std::vector<entity_id> m = army_group_members(w, g);
                if (!m.empty())
                    focus_on_entity(w, s, m.front());
            }
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Show this army group's card; double-press to go to it");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(p0, {p0.x + text_w, p0.y + rh}, true);
        dl->AddText({p0.x + 2.0f, p0.y}, ImGui::GetColorU32(ImGuiCol_Text), st.name.c_str());
        char line[160];
        std::snprintf(line, sizeof line, "%d unit%s · %lld / %lld men · %d tile%s%s%s",
                      st.units, st.units == 1 ? "" : "s", st.men, st.establishment, st.tiles,
                      st.tiles == 1 ? "" : "s", st.front.empty() ? "" : " · ", st.front.c_str());
        dl->AddText({p0.x + 2.0f, p0.y + lh + ImGui::GetStyle().ItemSpacing.y},
                    ImGui::GetColorU32(ImGuiCol_TextDisabled), line);
        ImGui::PopClipRect();
        ui_state::army_group_drawn_state::row r;
        r.group = g;
        r.x = p0.x + text_w * 0.5f;
        r.y = p0.y + rh * 0.5f;
        // The pin: a toggle, the row's last cell.
        ImGui::SameLine(row_w - pin_w);
        const bool on = is_pinned(s, g);
        const ImVec2 q0 = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##group_pin", {pin_w, pin_w}))
            toggle_pin(s, g);
        const bool hov = ImGui::IsItemHovered();
        const ImVec2 q1 = {q0.x + pin_w, q0.y + pin_w};
        // BL-1781 (STYLE.md § 5): idle well_alt plate on a rule border, hover lifts the
        // fill and brightens the border; on keeps the pinned identity colour.
        dl->AddRectFilled(q0, q1, hov ? style::mix(style::well_alt, style::ink, style::hover_lift)
                                      : style::well_alt, 4.0f);
        dl->AddRect(q0, q1, on ? palette::pinned : (hov ? style::bezel_hi : style::rule), 4.0f);
        icons::pin(dl, {(q0.x + q1.x) * 0.5f, (q0.y + q1.y) * 0.5f}, pin_w * 0.34f,
                   on ? palette::pinned : style::ink);
        if (hov)
            ImGui::SetTooltip(on ? "Unpin: take this group off the watch list."
                                 : "Pin: keep this group on the watch list, right of the canvas.");
        r.pin_x  = (q0.x + q1.x) * 0.5f;
        r.pin_y  = (q0.y + q1.y) * 0.5f;
        r.pinned = is_pinned(s, g);
        s.army_drawn.ledger_rows.push_back(r);
        ImGui::PopID();
    }
}

/// A whole-number input that may be BLANK (BL-1940): @p value < 0 draws empty over @p hint. True
/// when an edit ended this frame, @p value then the figure typed to the nearest whole, or -1
/// for a box cleared or typed below 0. Text that is no number sends nothing. The callers clamp
/// it to the seam's range.
bool blank_number_input(const char* id, float width, float& value, const char* hint)
{
    char buf[16] = "";
    if (value >= 0.0f)
        std::snprintf(buf, sizeof buf, value < 10.0f && value != std::round(value) ? "%.1f" : "%.0f", static_cast<double>(value));
    ImGui::SetNextItemWidth(width);
    ImGui::InputTextWithHint(id, hint, buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll);
    if (!ImGui::IsItemDeactivatedAfterEdit())
        return false;
    char* end = nullptr;
    const float v = std::strtof(buf, &end);
    if (end == buf)
    {
        value = -1.0f;
        return buf[0] == '\0';
    }
    value = !(v >= 0.0f) ? -1.0f : v < 10.0f ? std::round(v * 10.0f) / 10.0f : std::round(v); // as shown
    return true;
}

/// BL-1868 (military.md § Goods; MARKETS.md § The one held stock): the viewing nation's own
/// Strategic Headquarters, at its capital - never another nation's, so no rival stockpile is
/// readable. The Auto press, the month's purse, then per military good: stock, target, price
/// cap, monthly limit, the market's price, last month's intake and draws.
void draw_goods(const world& w, const recipe_registry& reg, ui_state& s)
{
    military_ledger_state& m = s.military;
    const entity_id nation = viewing_nation(w);
    // ONE SHQ PER WORLD (Ben, 2026-12-21, NR-1452): its capital's, and one at each base it holds
    // on another world. With more than one, a row of presses picks which this tab shows.
    std::vector<entity_id> sites;
    for (const auto& [at, rec] : w.shqs) // ascending site
        if (rec.nation == nation && shq_of(w, at, nation) != nullptr)
            sites.push_back(at);
    if (std::find(sites.begin(), sites.end(), m.shq_site) == sites.end())
        m.shq_site = shq_capital_site(w, nation);
    const entity_id site = m.shq_site;
    m.shq_count = static_cast<int>(sites.size());
    if (sites.size() > 1)
    {
        int view = static_cast<int>(std::find(sites.begin(), sites.end(), site) - sites.begin());
        for (std::size_t i = 0; i < sites.size(); ++i)
        {
            const std::string name = market_city_name(w, shq_site_market(w, sites[i]));
            if (i > 0)
                ImGui::SameLine();
            const std::string label = (name.empty() ? std::string("Base") : name) + "###shq_site_" + std::to_string(i);
            ui::nav_button(label.c_str(), static_cast<int>(i), view); // no close target: a selector
        }
        m.shq_site = sites[static_cast<std::size_t>(std::clamp(view, 0, static_cast<int>(sites.size()) - 1))];
    }
    {
        const std::string place = site != null_entity ? market_city_name(w, shq_site_market(w, site)) : std::string();
        chrome::label(place.empty() ? "Strategic Headquarters" : ("Strategic Headquarters, " + place).c_str());
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(site == null_entity
            ? "Your capital stands a Strategic Headquarters, holding your army's goods. You hold no capital."
            : site != shq_capital_site(w, nation)
            ? "Your units on this world draw their rations, ordnance, fuel and kit off this stock, at your "
              "base, and pay the haul from it. It buys off this world's market, so its goods come by "
              "rocket or from works here. Losing the base loses the stock."
            : "Every unit on your home world draws its rations, ordnance, fuel and kit off this stock, at "
              "your capital, and pays the haul from it: roads and railroads cut it. It buys toward each "
              "target, faster the further the price is under the cap. Losing your capital loses the stock.");
    const shq_component* q = shq_of(w, site, nation);
    const auto mit = w.markets.find(shq_site_market(w, site));
    if (q == nullptr || mit == w.markets.end())
        return;

    // AUTO (Ben, 2026-12-19): the army's goods set at one press, through the same verbs the boxes send.
    {
        const std::vector<shq_auto_setting> set = shq_auto_settings(w, reg, nation, site);
        ImGui::BeginDisabled(set.empty());
        const bool pressed = ImGui::Button("Auto");
        ImGui::EndDisabled();
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        m.auto_x = (a.x + b.x) * 0.5f;
        m.auto_y = (a.y + b.y) * 0.5f;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            const shq_params& p = reg.military().shq;
            if (set.empty())
                ImGui::SetTooltip("You have no army to supply.");
            else
                ImGui::SetTooltip("Set every good your army draws: hold %.0f months of it, buy at most %.0f "
                                  "months' worth a month, and pay at most %.0fx its usual price.",
                                  p.auto_months, p.auto_buy_months, std::max(p.auto_cap_mult, p.auto_cap_mult_rations));
        }
        if (pressed)
            for (const shq_auto_setting& x : set)
            {
                corp_command cmd;
                cmd.corp        = viewing_seat(w); // re-pointed to the nation by app::player_command
                cmd.verb        = corp_verb::set_shq_intake;
                cmd.subject     = site;
                cmd.target      = x.good;
                cmd.quantity    = x.target;
                cmd.floor_price = x.cap;
                s.pending_order_commands.push_back(cmd);
                m.sent[static_cast<int>(x.good)] = {x.target, x.cap, ImGui::GetTime()};
                cmd.verb        = corp_verb::set_shq_limit;
                cmd.order       = 1;
                cmd.quantity    = x.limit;
                cmd.floor_price = 0.0f;
                s.pending_order_commands.push_back(cmd);
            }
    }

    // BL-1940: THE MONTH'S PURSE, in units - one figure over every good, and what it comes to.
    {
        const auto     set    = w.shq_supply_units.find(nation);
        const bool     capped = set != w.shq_supply_units.end();
        float          figure = capped ? static_cast<float>(set->second) : -1.0f;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Cap at");
        ImGui::SameLine();
        const bool sent = blank_number_input("##supply_units",
            ImGui::CalcTextSize("0000").x + ImGui::GetStyle().FramePadding.x * 2.0f, figure, "-");
        const bool hovered = ImGui::IsItemHovered();
        ImGui::SameLine();
        if (capped)
            ImGui::Text("units: Cr %s", fmt::sig3(shq_supply_cost(w, reg, nation, set->second)).c_str());
        else
            ImGui::TextUnformatted("units");
        if (hovered || ImGui::IsItemHovered())
            ImGui::SetTooltip("The most it spends in a month: what a month of supply for this many of your "
                              "units costs. Blank sets no cap. Your %u now cost Cr %s a month.",
                              shq_force_units(w, nation),
                              fmt::sig3(shq_supply_cost(w, reg, nation, shq_force_units(w, nation))).c_str());
        if (sent)
        {
            corp_command cmd;
            cmd.corp  = viewing_seat(w); // re-pointed to the nation by app::player_command
            cmd.verb  = corp_verb::set_army_supply;
            cmd.order = figure < 0.0f ? k_shq_supply_no_cap
                                      : static_cast<uint32_t>(std::min(figure, static_cast<float>(k_shq_supply_units_max)));
            s.pending_order_commands.push_back(cmd);
        }
    }
    ImGui::Spacing();

    // SEVEN NARROW COLUMNS (the shell column is ~235 px at 1280 wide): the good is its item glyph
    // with its name on hover (ICONS.md § 2b), and last month's intake and draws share one cell.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {2.0f, ImGui::GetStyle().FramePadding.y}); // BL-1940: room for Max
    const float in_w  = ImGui::CalcTextSize("0000").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float glyph = ImGui::GetTextLineHeight();
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {2.0f, ImGui::GetStyle().CellPadding.y});
    if (!ImGui::BeginTable("##shq_goods", 7, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg
                                                 | ImGuiTableFlags_NoPadOuterX))
    {
        ImGui::PopStyleVar(2);
        return;
    }
    ImGui::TableSetupColumn("Good", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoHeaderLabel, glyph);
    ImGui::TableSetupColumn("Stock");
    ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthFixed, in_w);
    ImGui::TableSetupColumn("Cap", ImGuiTableColumnFlags_WidthFixed, in_w);
    ImGui::TableSetupColumn("Max", ImGuiTableColumnFlags_WidthFixed, in_w);
    ImGui::TableSetupColumn("Price");
    ImGui::TableSetupColumn("In/out", ImGuiTableColumnFlags_WidthStretch);
    chrome::headers_row();
    static const char* const k_head_tips[7] = {
        "The military goods it holds.",
        "What it holds now.",
        "The stock it buys toward. Edit to set it.",
        "The highest price it pays; it buys faster the further the price is under it, and nothing at or over it. Edit to set it.",
        "The most it buys in a month. Blank sets no limit; 0 buys none.",
        "The market's price this month.",
        "Last month: what it bought, and what units, refits and hires drew off it.",
    };
    // What it holds over each target for the conscripts it may call up (run_shq_intake's own reading).
    const std::array<float, resource_count> levy =
        site == shq_capital_site(w, nation) ? conscript_reserve_goods(w, reg, nation) : std::array<float, resource_count>{};
    int rows = 0;
    for (const resource_type rt : k_shq_goods)
    {
        const std::size_t r = static_cast<std::size_t>(rt);
        ImGui::PushID(static_cast<int>(r));
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        {
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::Dummy({glyph, glyph});
            icons::item(ImGui::GetWindowDrawList(), {p0.x + glyph * 0.5f, p0.y + glyph * 0.5f}, glyph * 0.5f, rt);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", resource_name(rt));
        }
        ImGui::TableSetColumnIndex(1);
        const bool short_ = q->stock[r] + 1e-3f < q->drawn_last[r];
        if (short_)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", fmt::sig3(q->stock[r]).c_str());
        else
            ImGui::TextUnformatted(fmt::sig3(q->stock[r]).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s: %s held.%s", resource_name(rt), fmt::sig3(q->stock[r]).c_str(),
                              short_ ? " Less than last month's draws." : "");
        float target = q->target[r], cap = q->cap[r];
        constexpr double k_sent_s = 1.5; // longer than a command takes to land
        if (const auto it = m.sent.find(static_cast<int>(r));
            it != m.sent.end() && ImGui::GetTime() - it->second.at < k_sent_s)
        {
            target = it->second.target;
            cap    = it->second.cap;
        }
        ImGui::TableSetColumnIndex(2);
        ImGui::SetNextItemWidth(in_w);
        ImGui::InputFloat("##target", &target, 0.0f, 0.0f, "%.0f");
        bool send = ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered())
        {
            if (levy[r] > 0.0f)
                ImGui::SetTooltip("%s\nIt buys %s more for conscripts%s.", k_head_tips[2], fmt::sig3(levy[r]).c_str(),
                                  q->target[r] > 0.0f ? "" : ", once a target is set");
            else
                ImGui::SetTooltip("%s", k_head_tips[2]);
        }
        ImGui::TableSetColumnIndex(3);
        ImGui::SetNextItemWidth(in_w);
        ImGui::InputFloat("##cap", &cap, 0.0f, 0.0f, "%.0f");
        send = send || ImGui::IsItemDeactivatedAfterEdit();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", k_head_tips[3]);
        if (send)
        {
            corp_command cmd;
            cmd.corp        = viewing_seat(w); // re-pointed to the nation by app::player_command
            cmd.verb        = corp_verb::set_shq_intake;
            cmd.subject     = site;
            cmd.target      = rt;
            cmd.quantity    = target;
            cmd.floor_price = cap;
            s.pending_order_commands.push_back(cmd);
            m.sent[static_cast<int>(r)] = {target, cap, ImGui::GetTime()};
        }
        ImGui::TableSetColumnIndex(4);
        {
            float limit = q->limit[r];
            const bool limit_set = blank_number_input("##limit", in_w, limit, "-");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", k_head_tips[4]);
            if (limit_set)
            {
                corp_command cmd;
                cmd.corp     = viewing_seat(w);
                cmd.verb     = corp_verb::set_shq_limit;
                cmd.subject  = site;
                cmd.target   = rt;
                cmd.order    = limit < 0.0f ? 0u : 1u;
                cmd.quantity = std::clamp(limit, 0.0f, k_shq_limit_max);
                s.pending_order_commands.push_back(cmd);
            }
        }
        ImGui::TableSetColumnIndex(5);
        const float price = posted_price(mit->second, r);
        const bool  over  = q->cap[r] > 0.0f && price >= q->cap[r];
        if (over)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", fmt::sig3(price).c_str());
        else
            ImGui::TextUnformatted(fmt::sig3(price).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s: Cr %s.%s", k_head_tips[5], fmt::sig3(price).c_str(),
                              over ? " At or over the cap: it buys none." : "");
        ImGui::TableSetColumnIndex(6);
        ImGui::Text("+%s -%s", fmt::sig3(q->intake[r]).c_str(), fmt::sig3(q->drawn_last[r]).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Last month: bought %s, drawn %s.", fmt::sig3(q->intake[r]).c_str(),
                              fmt::sig3(q->drawn_last[r]).c_str());
        ImGui::PopID();
        ++rows;
    }
    ImGui::EndTable();
    ImGui::PopStyleVar(2);
    m.goods_rows = rows;
}

void draw_military_ledger(const world& w, const recipe_registry& reg, ui_state& s, bool& open)
{
    military_ledger_state& m = s.military;
    m.tab_x[0] = m.tab_x[1] = m.tab_y[0] = m.tab_y[1] = -1.0f;
    m.no_base_x = m.no_base_y = -1.0f;
    m.auto_x = m.auto_y = -1.0f;
    m.bases.clear();
    m.raises.clear();
    m.class_rows.clear();
    m.theatre_tabs.clear();
    m.ports.clear();
    m.air_bases.clear();
    m.air_raises.clear();
    m.wing_rows.clear();
    m.air_class_rows.clear();
    m.sea_raises.clear();
    m.ship_rows.clear();
    m.sea_class_rows.clear();
    m.space_raises.clear(); // BL-1800
    m.space_site_rows.clear(); // BL-1829
    m.space_building.clear();  // BL-1828
    m.space_sites = 0;
    m.queue_rows = 0;
    m.tab_goods_x = m.tab_goods_y = -1.0f; // BL-1868
    m.shq_count = m.goods_rows = 0;

    if (!open)
    {
        m.raise_pressed = false;
        m.space_raise_hull = -1; // BL-1800: the last space Raise's answer is not kept across a close
        m.space_raise_site = null_entity;
        close_designer_on_ledger_close(s, open);
        return;
    }

    if (!ui::foldout_begin("Military"))
    {
        ui::foldout_end();
        close_designer_on_ledger_close(s, open);
        return;
    }

    // The tab strip; `nav_button` carries the toggle rule — re-clicking the active
    // tab closes the ledger, the other tab is an ordinary view change.
    ui::nav_button("Recruit", 0, m.view, &open);
    m.tab_x[0] = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    m.tab_y[0] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    ImGui::SameLine();
    ui::nav_button("Design", 1, m.view, &open);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Each class's design. Press a class to open its designer; kit choices open as "
                          "military research lands.");
    m.tab_x[1] = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    m.tab_y[1] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    ImGui::SameLine();
    ui::nav_button("Groups", 2, m.view, &open); // BL-1737 (military.md § Groups)
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Your army groups: each one's units, men and the ground it spans.");
    s.army_drawn.groups_tab_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    s.army_drawn.groups_tab_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    ImGui::SameLine();
    ui::nav_button("Goods", 3, m.view, &open); // BL-1868 (military.md § Goods)
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Your Strategic Headquarters: the army's goods each holds, what it buys and what draws on it.");
    m.tab_goods_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    m.tab_goods_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    if (m.view < 0 || m.view > 3)
        m.view = 0;
    ImGui::Separator();
    ImGui::Spacing();

    if (open)
    {
        if (m.view == 0)      draw_recruit(w, reg, s);
        else if (m.view == 1) draw_design(w, reg, s);
        else if (m.view == 2) draw_groups(w, s); // BL-1737
        else                  draw_goods(w, reg, s);  // BL-1868
    }
    else
        m.raise_pressed = false;

    ui::foldout_end();
    close_designer_on_ledger_close(s, open);
}

} // namespace ui
