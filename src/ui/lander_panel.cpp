#include "lander_panel.hpp"

#include "core/viewer.hpp" // the viewing nation (app-side)
#include "format.hpp"
#include "presentation.hpp"
#include "space_ledger.hpp" // lander_refusal_text: the ledger's own words
#include "style.hpp"
#include "text_fit.hpp"
#include "ui_scale.hpp"
#include "ui_state.hpp"
#include "view_nav.hpp"

#include "world/nation_tech.hpp"
#include "world/offworld_base.hpp"
#include "world/province.hpp"
#include "world/rocket_flights.hpp"
#include "world/space_assets.hpp"
#include "world/space_command.hpp"
#include "world/space_tech_keys.hpp"
#include "world/survey_system.hpp"
#include "world/world.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ui {

namespace {

ImVec4 vec(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

/// The last item's centre, screen px.
ImVec2 item_centre()
{
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    return {(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f};
}

void publish(ui_state& ui, const std::string& name, bool enabled, const std::string& reason)
{
    space_fleet_ui_state::press p;
    p.name         = name;
    const ImVec2 c = item_centre();
    p.x            = c.x;
    p.y            = c.y;
    p.enabled      = enabled;
    p.reason       = reason;
    ui.fleet.presses.push_back(std::move(p));
}

void coloured_wrapped(ImU32 col, const std::string& s)
{
    ImGui::PushStyleColor(ImGuiCol_Text, vec(col));
    ImGui::TextWrapped("%s", s.c_str());
    ImGui::PopStyleColor();
}

void muted_wrapped(const std::string& s) { coloured_wrapped(ui::style::mute, s); }

/// A refusal clause as a sentence of its own.
std::string sentence(const char* clause)
{
    std::string s(clause);
    if (!s.empty())
        s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string body_name(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    return it != w.bodies.end() ? it->second.name : std::string("a lost body");
}

/// Where a tile is: its province's name, else its grid position.
std::string place_name(const world& w, entity_id tile)
{
    if (const std::uint32_t pid = w.provinces.province_of(tile); pid != 0)
        return province_display_name(w, pid);
    if (const auto t = w.tiles.find(tile); t != w.tiles.end())
        return "tile " + std::to_string(t->second.grid_x) + "," + std::to_string(t->second.grid_y);
    return "unknown ground";
}

/// A Launchpad by its world body and place.
std::string pad_name(const world& w, entity_id pad)
{
    const auto bit = w.buildings.find(pad);
    if (bit == w.buildings.end())
        return "a lost Launchpad";
    const auto tit = w.tiles.find(bit->second.tile);
    return (tit != w.tiles.end() ? body_name(w, tit->second.body) + ", " : std::string())
         + place_name(w, bit->second.tile);
}

/// The nation's Launchpads on any body but @p body, built or building, ascending id.
std::vector<entity_id> pads_off(const world& w, entity_id nation, entity_id body)
{
    std::vector<entity_id> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return out;
    for (const entity_id b : nit->second.state_assets)
        if (const entity_id on = rocket_pad_body(w, nation, b); on != null_entity && on != body)
            out.push_back(b);
    std::sort(out.begin(), out.end());
    return out;
}

/// The provinces the nation's Landers are already flying to.
std::set<std::uint32_t> bound_provinces(const world& w, entity_id nation)
{
    std::set<std::uint32_t> out;
    for (const auto& [id, f] : w.rocket_flights)
        if (f.kind == rocket_flight_kind::lander && f.nation == nation)
            out.insert(w.provinces.province_of(f.tile));
    return out;
}

/// What stands between the nation and a Lander to @p body, in the order it is met; ""
/// when the press may open. @p pads and @p sites are the two lists it would offer.
std::string lander_missing(const world& w, entity_id nation, entity_id body, const std::vector<entity_id>& pads,
                           const std::vector<offworld_base_site>& sites)
{
    if (!survey_knowledge_applies(w, body))
        return "Nothing can land here: it has no ground.";
    if (!offworld_base_home_moon(w, nation, body))
        return "A later age opens bases here. This age reaches only your moon.";
    if (!nation_has_mechanic(w, nation, space_keys::base_founding))
        return "Needs the Off-World Bases technology.";
    const body_survey_knowledge* k = survey_knowledge_of(w, nation, body);
    if (k == nullptr || k->regions_mapped <= 0)
        return "Needs this body mapped from orbit.";
    if (k->provinces.empty())
        return "Needs a prospected province. A rover here prospects them.";
    if (sites.empty())
        return "Every prospected province here is held or built on. A rover prospects more.";
    if (pads.empty())
        return "Needs a Launchpad of yours on another body.";
    if (!offworld_base_under_limit(w, nation))
    {
        const int   flying = landers_in_flight(w, nation);
        std::string s      = "Base limit reached: " + std::to_string(offworld_base_count(w, nation)) + " held";
        if (flying > 0)
            s += " and " + std::to_string(flying) + " on the way";
        return s + ", of " + std::to_string(offworld_base_limit(w, nation)) + " allowed.";
    }
    return {};
}

/// The tile a quote is asked for: the chosen site, else the first no Lander flies to. A
/// pad's path, price and boost are the same to every site of one body.
entity_id quote_site(const world& w, const ui_state& ui, entity_id nation,
                     const std::vector<offworld_base_site>& sites)
{
    if (ui.fleet.found_tile != null_entity)
        return ui.fleet.found_tile;
    const std::set<std::uint32_t> bound = bound_provinces(w, nation);
    for (const offworld_base_site& s : sites)
        if (bound.count(s.province) == 0)
            return s.tile;
    return sites.empty() ? null_entity : sites.front().tile;
}

/// Why this quote is refused, naming the goods or the pad's own trouble where one is the
/// cause. "" when it is not refused.
std::string refusal_line(const world& w, const lander_quote& q)
{
    if (q.ok())
        return {};
    if (q.result == offworld_base_result::rejected_no_pad)
        if (const auto bit = w.buildings.find(q.pad); bit != w.buildings.end())
        {
            const building_component& b = bit->second;
            if (b.ticks_remaining > 0)
                return "That Launchpad is still being built.";
            if (b.state_idle || b.decommissioned)
                return "That Launchpad is idle.";
            if (!(b.workforce_assigned > 0.0f))
                return "That Launchpad has no workers.";
        }
    if (q.result == offworld_base_result::rejected_goods_short)
    {
        std::string goods;
        for (const lander_quote_good& g : q.goods)
            if (!g.ok)
                goods += std::string(goods.empty() ? "" : ", ") + presentation_of(g.resource).name;
        if (!goods.empty())
            return "The pad's market cannot sell enough " + goods + ".";
    }
    return sentence(lander_refusal_text(q.result));
}

/// The goods in the ground of province @p pid, by name.
std::vector<const char*> province_goods(const world& w, std::uint32_t pid)
{
    std::vector<const char*> out;
    const province*          pr = w.provinces.find(pid);
    if (pr == nullptr)
        return out;
    for (std::size_t r = 0; r < resource_count; ++r)
        for (const entity_id t : pr->tiles)
            if (const auto tit = w.tiles.find(t); tit != w.tiles.end() && tit->second.resource_deposit[r] > 0.0f)
            {
                out.push_back(presentation_of(static_cast<resource_type>(r)).name);
                break;
            }
    return out;
}

/// The landing-site list: one row per candidate province, the most habitable first. A row
/// press picks its site (a toggle) and frames it on the body's surface canvas.
void draw_site_list(const world& w, ui_state& ui, entity_id nation, std::vector<offworld_base_site> sites, float height)
{
    space_fleet_ui_state& f = ui.fleet;
    std::stable_sort(sites.begin(), sites.end(),
                     [](const offworld_base_site& a, const offworld_base_site& b) { return a.hab > b.hab; });
    const std::set<std::uint32_t> bound = bound_provinces(w, nation);

    int chosen_at = -1;
    for (std::size_t i = 0; i < sites.size(); ++i)
        if (sites[i].tile == f.found_tile)
            chosen_at = static_cast<int>(i);
    const bool scroll_to = chosen_at >= 0 && f.lander_row_tile != f.found_tile; // picked on the map
    f.lander_row_tile    = f.found_tile;

    if (!ImGui::BeginChild("##lander_sites", {0.0f, height}, ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        return;
    }
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(sites.size()));
    if (scroll_to)
        clip.IncludeItemByIndex(chosen_at);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i)
        {
            const offworld_base_site&      s     = sites[static_cast<std::size_t>(i)];
            const std::vector<const char*> goods = province_goods(w, s.province);
            std::string                    all, shown;
            for (std::size_t g = 0; g < goods.size(); ++g)
            {
                all += std::string(g > 0 ? ", " : "") + goods[g];
                if (g < 3)
                    shown += std::string(g > 0 ? ", " : "") + goods[g];
            }
            if (goods.size() > 3)
                shown += " +" + std::to_string(goods.size() - 3);
            const std::string name  = province_display_name(w, s.province);
            const bool        taken = bound.count(s.province) != 0;
            char              label[256];
            std::snprintf(label, sizeof label, "%s (%d, %d)  %s", name.c_str(), s.col, s.row,
                          taken           ? "a Lander is flying here"
                          : goods.empty() ? "no deposits"
                                          : shown.c_str());
            const bool        chosen = i == chosen_at;
            const std::string fit    = fitted(label, ImGui::GetContentRegionAvail().x);
            ImGui::PushID(static_cast<int>(s.tile));
            ImGui::BeginDisabled(taken);
            if (ImGui::Selectable(fit.c_str(), chosen))
            {
                f.found_tile      = chosen ? null_entity : s.tile;
                f.lander_row_tile = f.found_tile; // pressed here: no scroll to chase
                if (!chosen)
                    focus_on_tile(w, ui, s.tile);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s (%d, %d)\nHabitability %.2f\nIn the ground: %s%s", name.c_str(), s.col, s.row,
                                  static_cast<double>(s.hab), all.empty() ? "nothing" : all.c_str(),
                                  taken ? "\nA Lander of yours is flying here." : "");
            if (chosen && scroll_to)
                ImGui::SetScrollHereY(0.5f);
            space_fleet_ui_state::site_row r;
            r.name         = label;
            const ImVec2 c = item_centre();
            r.x            = c.x;
            r.y            = c.y;
            r.col          = s.col;
            r.row          = s.row;
            r.chosen       = chosen;
            r.prospected   = true; // a candidate is fully prospected
            f.site_rows.push_back(std::move(r));
            ImGui::PopID();
        }
    ImGui::EndChild();
}

/// The player's Landers on their way to @p body, a line each.
void draw_landers_coming(const world& w, entity_id nation, entity_id body)
{
    for (const auto& [id, f] : w.rocket_flights)
    {
        if (f.kind != rocket_flight_kind::lander || f.nation != nation || f.to_body != body)
            continue;
        const int   days = rocket_flight_days_left(w, f);
        std::string s    = "A Lander is on its way to " + place_name(w, f.tile) + ".";
        if (days >= 0)
        {
            const fmt::calendar_date d = fmt::date_from_day(
                static_cast<std::uint64_t>(std::max(0, w.current_day_tick)) + static_cast<std::uint64_t>(days));
            s += " Due in " + std::to_string(days) + (days == 1 ? " day, " : " days, ") + fmt::ordinal_day(d.day)
               + " " + fmt::month_abbrev(d.month) + " " + std::to_string(d.year) + ".";
        }
        coloured_wrapped(palette::positive, s);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("It lands later if a blockade or a battle holds it.\n"
                              "A hostile armed ship can destroy it on the way.");
    }
}

} // namespace

bool lander_offered(const world& w, entity_id body)
{
    const entity_id me  = viewing_nation(w);
    const auto      bit = w.bodies.find(body);
    return me != null_entity && bit != w.bodies.end() && bit->second.type != body_type::star
        && body != w.home_body && body != space_home_body_of(w, me);
}

const std::vector<offworld_base_site>& lander_sites(const world& w, entity_id nation, entity_id body)
{
    static int       frame = -1;
    static entity_id of_nation = null_entity, of_body = null_entity;
    static std::vector<offworld_base_site> sites;
    const int now = ImGui::GetFrameCount();
    if (now != frame || nation != of_nation || body != of_body)
    {
        frame     = now;
        of_nation = nation;
        of_body   = body;
        sites     = offworld_base_candidates(w, nation, body);
    }
    return sites;
}

void sync_lander_pick(ui_state& ui)
{
    space_fleet_ui_state& f = ui.fleet;
    const bool kept = f.found_in_ledger ? ui.show_space_ledger && ui.space.view == 0 && ui.space.launch_class == 3
                                        : ui.selected_entity == f.found_body;
    if (f.found_armed && !kept)
        f.found_armed = false;
    if (!f.found_armed)
    {
        f.found_tile      = null_entity;
        f.found_in_ledger = false;
    }
    if (f.sat_armed && ui.selected_entity != f.sat_body)
        f.sat_armed = false;
}

void clear_lander_rows(ui_state& ui)
{
    ui.fleet.presses.clear();
    ui.fleet.site_rows.clear();
}

void draw_lander_orders(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body)
{
    space_fleet_ui_state&                 f     = ui.fleet;
    const entity_id                       me    = viewing_nation(w);
    const std::vector<entity_id>          pads  = pads_off(w, me, body);
    const std::vector<offworld_base_site>& sites = lander_sites(w, me, body);
    const std::string missing = ui.spectating ? std::string("Spectating: no orders.")
                                              : lander_missing(w, me, body, pads, sites);
    if (!missing.empty() && !f.found_in_ledger)
        f.found_armed = false;

    const bool lit = f.found_armed && !f.found_in_ledger;
    ImGui::BeginDisabled(!missing.empty());
    if (lit) // STYLE.md § 5, the Active state: amber border and label, no fill
    {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::style::amber);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::style::amber);
    }
    if (ImGui::Button("Launch Lander"))
    {
        f.found_armed     = !lit;
        f.found_in_ledger = false;
        f.found_tile      = null_entity;
        f.found_body      = body;
        if (f.found_armed)
            focus_on_surface(w, ui, body); // where the candidate provinces are washed
    }
    if (lit)
        ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", missing.empty() ? "Send a Lander to found a base here." : missing.c_str());
    publish(ui, "launch_lander", missing.empty(), missing);

    if (!f.found_armed || f.found_in_ledger)
    {
        if (!missing.empty())
            muted_wrapped(missing);
        draw_landers_coming(w, me, body);
        // The seam's answer, when the world moved between the draw and the press.
        if (ui.space.message.rfind("Launch Lander: refused", 0) == 0)
            coloured_wrapped(palette::negative, ui.space.message);
        return;
    }
    draw_lander_pick(w, reg, ui, body);
}

std::string lander_blocked(const world& w, const ui_state& ui, entity_id body)
{
    const entity_id me = viewing_nation(w);
    return ui.spectating ? std::string("Spectating: no orders.")
                         : lander_missing(w, me, body, pads_off(w, me, body), lander_sites(w, me, body));
}

void draw_lander_pick(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body, float sites_h)
{
    space_fleet_ui_state&                 f     = ui.fleet;
    const entity_id                       me    = viewing_nation(w);
    const std::vector<entity_id>          pads  = pads_off(w, me, body);
    const std::vector<offworld_base_site>& sites = lander_sites(w, me, body);
    if (pads.empty() || sites.empty())
        return;

    // The ground may have gone since it was picked.
    if (std::none_of(sites.begin(), sites.end(), [&](const offworld_base_site& s) { return s.tile == f.found_tile; }))
        f.found_tile = null_entity;

    // ── From: every Launchpad, the one that cannot launch with its reason. ──
    const entity_id           at = quote_site(w, ui, me, sites);
    std::vector<lander_quote> quotes;
    for (const entity_id p : pads)
        quotes.push_back(quote_lander(w, reg, me, p, at));
    if (std::find(pads.begin(), pads.end(), f.lander_pad) == pads.end())
    {
        f.lander_pad = pads.front();
        for (std::size_t i = pads.size(); i-- > 0;)
            if (quotes[i].ok())
                f.lander_pad = pads[i]; // the first that can launch
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("From");
    ImGui::SameLine();
    const float combo_w = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(combo_w);
    const std::string chosen_pad = pad_name(w, f.lander_pad);
    const std::string preview    = fitted(chosen_pad.c_str(), combo_w - ImGui::GetFrameHeight()
                                                                  - ImGui::GetStyle().FramePadding.x * 2.0f);
    const bool open = ImGui::BeginCombo("##lander_pad", preview.c_str());
    if (!open)
    {
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The Launchpad it leaves from:\n%s", chosen_pad.c_str());
        publish(ui, "lander_from", true, chosen_pad);
    }
    else
    {
        for (std::size_t i = 0; i < pads.size(); ++i)
        {
            const std::string why = refusal_line(w, quotes[i]);
            ImGui::PushID(static_cast<int>(pads[i]));
            if (ImGui::Selectable(pad_name(w, pads[i]).c_str(), pads[i] == f.lander_pad))
                f.lander_pad = pads[i]; // a selector: the lit row stays lit
            publish(ui, "lander_pad_row", why.empty(), why);
            if (!why.empty())
                ImGui::TextDisabled("   %s", why.c_str());
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    muted_wrapped("Land in: press a row or lit ground on the map.");
    draw_site_list(w, ui, me, sites, sites_h);
}

void draw_lander_price(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body)
{
    space_fleet_ui_state&                 f     = ui.fleet;
    const entity_id                       me    = viewing_nation(w);
    const std::vector<offworld_base_site>& sites = lander_sites(w, me, body);
    const lander_quote q = quote_lander(w, reg, me, f.lander_pad, quote_site(w, ui, me, sites));

    const bool        picked  = f.found_tile != null_entity;
    const std::string refused = refusal_line(w, q);
    const std::string why     = !refused.empty() ? refused
                              : !picked          ? std::string("Pick where it lands.")
                                                 : std::string();
    ImGui::BeginDisabled(!why.empty());
    const bool go = ImGui::Button("Launch");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !why.empty() ? why.c_str()
                                             : "Everything below is spent at launch.\n"
                                               "If its province is taken on the way, it lands in the nearest\n"
                                               "that still qualifies. With none left it is lost.");
    publish(ui, "lander_launch", why.empty(), why);
    if (go)
    {
        space_command c;
        c.nation  = me;
        c.verb    = static_cast<std::uint8_t>(space_verb::launch_lander);
        c.subject = f.lander_pad;
        c.target  = static_cast<std::uint32_t>(f.found_tile);
        ui.space.pending.push_back(c);
        ui.space.message.clear();
        f.found_armed = false; // the order is given: the element folds to the Lander's line
        return;
    }
    {
        // Where to, and the days as the flight counts them from a Lander standing on that pad.
        std::string to = "to " + (picked ? place_name(w, f.found_tile) : body_name(w, body));
        if (q.days > 0.0f)
        {
            rocket_flight fl;
            fl.nation    = me;
            fl.kind      = rocket_flight_kind::lander;
            fl.from_body = q.from_body;
            fl.to_body   = q.to_body;
            fl.node = fl.next = orbital_node{q.from_body, orbital_node_kind::surface};
            if (const int days = rocket_flight_days_left(w, fl); days > 0)
                to += ", " + std::to_string(days) + (days == 1 ? " day" : " days");
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        fit_text(text_box::selection, "selection.lander.to", to.c_str(), ImGui::GetContentRegionAvail().x);
    }
    if (!why.empty())
        coloured_wrapped(refused.empty() ? ui::style::ink : palette::negative, why);

    char line[200];
    std::snprintf(line, sizeof line, "The base opens with %d thousand people, %s and starter supplies.",
                  static_cast<int>(q.colonists), q.stands_pad ? "a Launchpad" : "the parts of a Launchpad");
    muted_wrapped(line);

    constexpr ImGuiTableFlags tf = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings
                                 | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY;
    const float table_h = std::max(ImGui::GetTextLineHeightWithSpacing() * 4.0f, ImGui::GetContentRegionAvail().y);
    if (!ImGui::BeginTable("##lander_price", 3, tf, {0.0f, table_h}))
        return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Cost", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Needs", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Held", ImGuiTableColumnFlags_WidthFixed);
    const auto right = [](const std::string& t, ImU32 col) {
        const float cw = ImGui::GetContentRegionAvail().x, tw = ImGui::CalcTextSize(t.c_str()).x;
        if (cw > tw)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + cw - tw);
        ImGui::TextColored(vec(col), "%s", t.c_str());
    };
    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 mute  = ui::style::mute;
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::TableSetColumnIndex(0);
    ImGui::TextColored(vec(mute), "Cost");
    ImGui::TableSetColumnIndex(1);
    right("Needs", mute);
    ImGui::TableSetColumnIndex(2);
    right("Held", mute);
    // One cost: its held figure red where it falls short. Returns hovered, for its tooltip.
    const auto row = [&](const std::string& what, const std::string& need, const std::string& held, bool ok) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        fit_text(text_box::table_cell, "selection.lander.cost", what.c_str(),
                 std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x));
        bool hov = ImGui::IsItemHovered();
        ImGui::TableSetColumnIndex(1);
        right(need, plain);
        hov = hov || ImGui::IsItemHovered();
        ImGui::TableSetColumnIndex(2);
        right(held, ok ? mute : palette::negative);
        return hov || ImGui::IsItemHovered();
    };
    // A need rounds up and a holding down, so a short row never prints as enough.
    const auto needs = [](float v) {
        char b[32];
        std::snprintf(b, sizeof b, "%.0f", std::ceil(static_cast<double>(v)));
        return std::string(b);
    };
    const auto holds = [](float v, int dp = 0) {
        const double k = dp > 0 ? 10.0 : 1.0;
        char         b[32];
        std::snprintf(b, sizeof b, "%.*f", dp, std::floor(static_cast<double>(v) * k) / k);
        return std::string(b);
    };
    if (row("Credits", fmt::credits(q.credits), fmt::credits(q.treasury), q.treasury >= q.credits))
        ImGui::SetTooltip("%s for the goods at the pad's market,\n%s to build the Launchpad.",
                          fmt::credits(q.goods_credits).c_str(), fmt::credits(q.pad_credits).c_str());
    // The pad's own test is a WHOLE rocket; a part-worn one prints as the share it is.
    if (row("Rockets", "1", holds(q.rockets_held, 1), rocket_pad_has_rocket(w, f.lander_pad)))
        ImGui::SetTooltip("One whole rocket off the pad. It does not come back.");
    if (row("Boost", needs(q.boost), holds(q.boost_held), q.boost_held >= q.boost))
        ImGui::SetTooltip("Off the pad, which makes more each day.");
    {
        const auto        cit  = w.population_centres.find(q.colonist_centre);
        const auto        nm   = w.population_centre_name.find(q.colonist_centre);
        const bool        has  = cit != w.population_centres.end();
        const std::string from = nm != w.population_centre_name.end() ? nm->second : std::string("a city of yours");
        if (row(has ? "People of " + from : "People", std::to_string(q.colonists) + "k",
                has ? std::to_string(cit->second.population) + "k" : "none", has))
            ImGui::SetTooltip("%s", has ? "Colonists leave your largest city on the pad's body."
                                        : "No city of yours on the pad's body can spare them.");
    }
    for (const lander_quote_good& g : q.goods)
        if (row(presentation_of(g.resource).name, needs(g.need), holds(g.held), g.ok))
            ImGui::SetTooltip("Bought off the pad's market at %.2f.%s", static_cast<double>(g.price),
                              !g.ok && g.held >= g.need ? "\nIts price there is too high to buy." : "");
    ImGui::EndTable();
}

} // namespace ui
