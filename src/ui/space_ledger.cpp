#include "space_ledger.hpp"
#include "lander_panel.hpp"

#include "space_journey.hpp" // the in-transit bar
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "space_design_canvas.hpp" // space_unit_refusal_text
#include "circum_nodes.hpp"   // orbital_node_display_name
#include "foldout_column.hpp"
#include "format.hpp"
#include "circum_assets.hpp" // space_asset_title: the incognito satellite's title
#include "construction_panel.hpp" // construction_grid: the factory card's recipe columns
#include "market_ledger.hpp"      // the factory card's good rows open it
#include "text_fit.hpp"
#include "icons.hpp"         // satellite_marker: the incognito satellite
#include "ui_scale.hpp"
#include "presentation.hpp"
#include "chrome_type.hpp" // BL-1781: labels, table headers, figure cells (STYLE.md § 4)
#include "view_nav.hpp"             // BL-1798: the Prospecting map opens its body's surface
#include "hex_render.hpp"           // BL-1836: terrain_colour, the Prospecting map
#include "style.hpp"                // BL-1836: the map's ground and rule

#include "world/nation_tech.hpp"    // nation_has_mechanic — the module, role and upgrade keys
#include "world/orbital_graph.hpp"
#include "world/orbital_market.hpp"
#include "world/space_effects.hpp"  // BL-1815: the prospecting rate, read from the rule's dials
#include "world/space_tech_keys.hpp"
#include "world/stations.hpp"
#include "core/sim_loop.hpp"        // the days in an econ tick: the countdown counts days
#include "world/survey_system.hpp"  // BL-1798: survey_province_counts, the Prospecting view
#include "world/province.hpp"       // BL-1836: province_display_name, the map's hover

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace ui {

namespace {

// ── Names (docs/economy/SPACE_ASSETS.md's words) ────────────────────────────

/// The class picker's order: satellite, station core, rover, Lander (its own order: lander_panel.hpp).
constexpr int k_launch_classes = 4;
constexpr int k_class_lander   = 3;
const char* const k_class_label[k_launch_classes] = {"Satellite", "Station core", "Rover", "Lander"};

space_asset_class launch_class_of(int pick)
{
    switch (pick)
    {
        case 1:  return space_asset_class::station_core;
        case 2:  return space_asset_class::rover;
        default: return space_asset_class::satellite;
    }
}

const char* class_name(space_asset_class c)
{
    switch (c)
    {
        case space_asset_class::satellite:      return "Satellite";
        case space_asset_class::rover:          return "Rover";
        case space_asset_class::crewed_mission: return "Crewed mission";
        case space_asset_class::station_module: return "Station module";
        case space_asset_class::station_core:   return "Station";
    }
    return "?";
}

/// Astronauts a launch of @p cls draws from the pool; 0 for an uncrewed class.
int class_crew(const station_params& stp, space_asset_class cls)
{
    if (cls == space_asset_class::station_core)
        return std::max(0, stp.core_crew_needed);
    return 0;
}

/// "Needs 3 astronauts; 1 ready" - red when the pool is short, greyed "No crew needed" for none.
void draw_crew_need(int need, int ready)
{
    ImGui::PushStyleColor(ImGuiCol_Text, need > ready ? ImGui::ColorConvertU32ToFloat4(palette::negative)
                                                      : ImGui::GetStyleColorVec4(need > 0 ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    if (need <= 0)
        ImGui::TextWrapped("No crew needed.");
    else
        ImGui::TextWrapped("Needs %d astronaut%s; %d ready.", need, need == 1 ? "" : "s", ready);
    ImGui::PopStyleColor();
    if (need > 0 && ImGui::IsItemHovered())
        ImGui::SetTooltip("They leave the pool at launch and stay aboard.\nAstronaut Training Centres train more.");
}

/// What a satellite does, one wrapped line each (SPACE_ASSETS.md § Satellites).
void draw_satellite_jobs()
{
    for (const char* line : {"Shows trade activity in every market you trade with.",
                             "Cuts your logistics cost on its body by 10%.",
                             "Lifts the fog over its body.",
                             "Maps its body, and speeds up each rover's prospecting there.",
                             "Warns you of solar storms."})
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", line);
        ImGui::PopTextWrapPos();
    }
}

const char* module_name(int k)
{
    static const char* const names[station_module_kind_count] = {
        "Research", "Defence", "Power", "Dock", "Habitation", "Life support", "Fuel depot",
        "Shipyard", "Microgravity factory", "Observatory", "Comms relay", "Cargo hold", "Market", "Truss"};
    return (k >= 0 && k < static_cast<int>(station_module_kind_count)) ? names[k] : "?";
}

/// What a module does while it works, in the player's words with the rule's own figures
/// (SPACE_ASSETS.md § The module roster).
std::string module_does(const recipe_registry& reg, int k)
{
    if (k < 0 || k >= static_cast<int>(station_fittable_kind_count))
        return {};
    const space_effects_params sep{};
    const station_module_spec& spec = reg.stations().modules[static_cast<std::size_t>(k)];
    char b[320] = "";
    switch (static_cast<station_module_kind>(k))
    {
        case station_module_kind::defence:
            std::snprintf(b, sizeof b, "Fires on enemy ships that attack the station or the orbit it is in: %.0f damage a day.",
                          static_cast<double>(reg.space_battles().defence_firepower));
            break;
        case station_module_kind::power:
            return "Supplies the power other modules run on. It gives less the further the station is from the star.";
        case station_module_kind::dock:
            std::snprintf(b, sizeof b, "Rockets stop here to refuel, or to trade on this orbit's market. Lets %d of your ships "
                                       "dock for repairs and fuel, from up to %.0f propellant it keeps for them.",
                          reg.space_units().berths_per_dock, static_cast<double>(reg.space_units().depot_stock_per_depot));
            break;
        case station_module_kind::habitation:
            std::snprintf(b, sizeof b, "Room for %d more crew. Other modules need crew to work, and crew need life support too.",
                          spec.crew_room);
            break;
        case station_module_kind::life_support:
            std::snprintf(b, sizeof b, "Keeps %d more crew alive. Buys food rations and water for everyone aboard each month.",
                          spec.life_support);
            break;
        case station_module_kind::shipyard:
            return "Builds the large spacecraft that cannot launch from the ground.";
        case station_module_kind::microgravity_factory:
            std::snprintf(b, sizeof b, "Buys %.1f silicon a month and grows it into %.1f orbital crystals, sold on this "
                                       "orbit's market. They can only be made in orbit.",
                          static_cast<double>(sep.factory_input_lot), static_cast<double>(sep.factory_output_lot));
            break;
        default: break; // the retired kinds: none is fitted (retire_station_modules)
    }
    return b;
}

/// A module's hover: its name, what it does, then what it needs; @p why the refusal, last.
void draw_module_tip(const recipe_registry& reg, int k, const std::string& why)
{
    const station_module_spec& spec = reg.stations().modules[static_cast<std::size_t>(k)];
    ImGui::PushTextWrapPos(ui::px(320.0f));
    ImGui::TextUnformatted(module_name(k));
    ImGui::TextUnformatted(module_does(reg, k).c_str());
    std::string needs;
    const auto  add = [&](const std::string& s) { needs += (needs.empty() ? "Needs " : ", ") + s; };
    if (spec.power_draw > 0.0f)
    {
        char b[32];
        std::snprintf(b, sizeof b, "%.0f power", static_cast<double>(spec.power_draw));
        add(b);
    }
    if (spec.crew_needed > 0)
        add(std::to_string(spec.crew_needed) + (spec.crew_needed == 1 ? " astronaut" : " astronauts"));
    if (spec.edge_only)
        add("a slot on the edge");
    if (!needs.empty())
        ImGui::TextDisabled("%s.", needs.c_str());
    if (!why.empty())
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s", why.c_str());
    ImGui::PopTextWrapPos();
}

/// A retired kind is listed nowhere (Ben, 2026-12-28).
bool module_offered(int k) { return station_module_fittable(static_cast<uint8_t>(k)); }

/// The grid cell's short tag: the slot is ~40-56 px, too narrow for the name.
const char* module_tag(int k)
{
    static const char* const tags[station_module_kind_count] = {
        "Res", "Def", "Pwr", "Dock", "Hab", "LS", "Fuel", "Yard", "Fac", "Obs", "Rly", "Crg", "Mkt", "Tr"};
    return (k >= 0 && k < static_cast<int>(station_module_kind_count)) ? tags[k] : "?";
}

/// The key a fittable module kind needs (the station layer's own table, stations.cpp).
std::string_view module_key(int k)
{
    switch (static_cast<station_module_kind>(k))
    {
        case station_module_kind::defence:              return space_keys::module_defence;
        case station_module_kind::power:                return space_keys::module_power;
        case station_module_kind::dock:                 return space_keys::module_dock;
        case station_module_kind::habitation:           return space_keys::module_habitation;
        case station_module_kind::life_support:         return space_keys::module_life_support;
        case station_module_kind::shipyard:             return space_keys::module_shipyard;
        case station_module_kind::microgravity_factory: return space_keys::module_microgravity_factory;
        default:                                        return {};
    }
}

const char* launch_refusal(space_launch_result r)
{
    switch (r)
    {
        case space_launch_result::launched:                       return "";
        case space_launch_result::rejected_invalid:               return "That launch is not valid.";
        case space_launch_result::rejected_unknown_nation:        return "You hold no nation.";
        case space_launch_result::rejected_unknown_body:          return "Your nation has no home body.";
        case space_launch_result::rejected_illegal_destination:   return "This class cannot go to that node.";
        case space_launch_result::rejected_insufficient_treasury: return "The treasury cannot pay for it.";
        case space_launch_result::rejected_tech_locked:           return "Not researched yet - Rocketry, or this payload's own technology.";
        case space_launch_result::rejected_no_launchpad:          return "No staffed Launchpad of yours on the body it launches from.";
        case space_launch_result::rejected_no_slot:               return "Every slot at that node is held.";
        case space_launch_result::rejected_no_route:              return "No path reaches that node from your home surface.";
        case space_launch_result::rejected_shelf:                 return "The home market's shelf cannot fill the propellant.";
        case space_launch_result::rejected_blockaded:             return "Your home body is blockaded: no launch reaches orbit.";
        case space_launch_result::rejected_boost:                 return "Your launchpad has not banked enough boost for this launch yet; it banks some each day.";
        case space_launch_result::rejected_no_rocket:             return "Your launchpad holds no whole rocket; it buys them off its market as a Rocket Works makes them.";
    }
    return "Refused.";
}

const char* station_refusal(station_result r)
{
    switch (r)
    {
        case station_result::ok:                        return "";
        case station_result::rejected_invalid:          return "That order is not valid.";
        case station_result::rejected_unknown_nation:   return "You hold no nation.";
        case station_result::rejected_unknown_station:  return "That station is gone.";
        case station_result::rejected_not_owner:        return "That station is not yours.";
        case station_result::rejected_slot_occupied:    return "That slot is already filled.";
        case station_result::rejected_slot_empty:       return "Nothing is in that slot.";
        case station_result::rejected_edge_only:        return "Needs an edge slot.";
        case station_result::rejected_no_crew:          return "Not enough astronauts to crew it.";
        case station_result::rejected_launch:           return "The launch was refused.";
        case station_result::rejected_max_level:        return "The grid is at its largest.";
        case station_result::rejected_not_in_place:     return "The module has not arrived.";
        case station_result::rejected_unknown_template: return "No template by that name.";
        case station_result::rejected_template_full:    return "You hold the most templates you may.";
        case station_result::rejected_tech_locked:      return "Not researched yet.";
    }
    return "Refused.";
}

/// Why a Lander mission was refused (offworld_base.hpp).
const char* base_refusal(offworld_base_result r)
{
    switch (r)
    {
        case offworld_base_result::ok:                      return "";
        case offworld_base_result::rejected_invalid:        return "that ground cannot hold a base.";
        case offworld_base_result::rejected_unknown_nation: return "you hold no nation.";
        case offworld_base_result::rejected_tech_locked:    return "your technology opens bases only on your moon.";
        case offworld_base_result::rejected_unmapped:       return "that ground is not mapped.";
        case offworld_base_result::rejected_claimed:        return "that ground or its province is held.";
        case offworld_base_result::rejected_no_pad:         return "that is not a working Launchpad of yours.";
        case offworld_base_result::rejected_no_people:      return "no centre of yours on the pad's body can spare the colonists.";
        case offworld_base_result::rejected_unprospected:   return "that province is not fully prospected."; // BL-1798
        case offworld_base_result::rejected_base_limit:     return "your bases and Landers in flight are as many as your technology allows."; // BL-1817
        case offworld_base_result::rejected_retired:        return "a Lander launched from a pad founds a base.";
        case offworld_base_result::rejected_in_flight:      return "a Lander of yours is already flying there.";
        case offworld_base_result::rejected_same_body:      return "the pad stands on that body.";
        case offworld_base_result::rejected_blockaded:      return "the pad's body is blockaded.";
        case offworld_base_result::rejected_no_route:       return "no route goes there.";
        case offworld_base_result::rejected_range:          return "it is beyond a rocket's range.";
        case offworld_base_result::rejected_no_market:      return "no market on the pad's body sells the goods.";
        case offworld_base_result::rejected_goods_short:    return "the pad's market cannot sell all the goods.";
        case offworld_base_result::rejected_no_rocket:      return "the pad holds no whole rocket.";
        case offworld_base_result::rejected_boost_short:    return "the pad holds too little boost.";
        case offworld_base_result::rejected_treasury:       return "the treasury cannot pay for it.";
        // Retired with the landed kit; no verb returns them.
        case offworld_base_result::rejected_no_colonists:
        case offworld_base_result::rejected_no_kit:
        case offworld_base_result::rejected_unknown_unit:
        case offworld_base_result::rejected_not_owner:
        case offworld_base_result::rejected_not_lander:
        case offworld_base_result::rejected_wrong_node:
        case offworld_base_result::rejected_no_berths:      break;
    }
    return "refused.";
}

/// BL-1925: an answer to a press made on the Launchpad's card or the Rockets tab. Those
/// surfaces say it; this ledger does not repeat it.
bool is_pad_message(const std::string& s)
{
    return s.rfind("Standing order", 0) == 0 || s.rfind("Arriving rockets", 0) == 0
        || s.rfind("Boost method", 0) == 0;
}

const char* verb_name(uint8_t v)
{
    switch (static_cast<space_verb>(v))
    {
        case space_verb::launch:           return "Launch";
        case space_verb::found_station:    return "Found station";
        case space_verb::fit_module:       return "Fit module";
        case space_verb::remove_module:    return "Remove module";
        case space_verb::refit_module:     return "Move module";
        case space_verb::apply_template:   return "Apply template";
        case space_verb::save_template:    return "Save template";
        case space_verb::delete_template:  return "Delete template";
        case space_verb::upgrade_station:  return "Upgrade station";
        case space_verb::retask_satellite: return "Retask satellite";
        case space_verb::move_satellite:   return "Move satellite";
        case space_verb::found_base:       return "Found base";       // BL-1601
        case space_verb::embark_colonists: return "Embark colonists"; // BL-1601
        case space_verb::launch_lander:    return "Launch Lander";    // BL-1924
        case space_verb::set_pad_arrivals:   return "Arriving rockets"; // BL-1925
        case space_verb::set_boost_method:   return "Boost method";
        case space_verb::set_rocket_order:   return "Standing order";
        case space_verb::clear_rocket_order: return "Standing order cleared";
        // BL-1609 / BL-1799 / BL-1800: the space-unit verbs.
        case space_verb::set_unit_design:  return "Save design";
        case space_verb::set_design_obsolete: return "Mark obsolete"; // BL-1819
        case space_verb::raise_unit:       return "Raise";
        case space_verb::move_unit:        return "Move";
        case space_verb::move_fleet:       return "Move fleet";
        case space_verb::dock_unit:        return "Dock";
        case space_verb::undock_unit:      return "Undock";
        case space_verb::refuel_unit:      return "Refuel";
        case space_verb::bombard:          return "Bombard";
    }
    return "Order";
}

// ── Helpers ─────────────────────────────────────────────────────────────────

/// The space-asset dials as the seam prices them: the fair-price ceiling copied in.
space_asset_params seam_params(const recipe_registry& reg)
{
    space_asset_params sp = reg.space_assets();
    sp.reservation_mult = reg.price_band().reservation_mult;
    return sp;
}

// ── Boost (BL-1788; SPACE_ASSETS.md § Boost) ────────────────────────────────

/// The home pad's boost as the readout states it. `run_pad_intake` keeps no record
/// of what a pad actually drew in a tick (its draw is booked into the nation's
/// purchases with every other buy), so a wait is stated at the FULL intake.
struct pad_boost
{
    entity_id pad     = null_entity;
    float     held    = 0.0f;
    float     cap     = 0.0f;
    float     per_day = 0.0f;
    const char* goods = ""; ///< BL-1922: what its boost method buys.
};

/// BL-1807: the boost of @p nation's working pad on @p body (no pad: `pad` null).
pad_boost pad_boost_on(const world& w, const space_asset_params& sp, entity_id nation, entity_id body)
{
    pad_boost b;
    b.pad     = space_launch_pad_of(w, nation, body);
    b.held    = b.pad != null_entity ? space_pad_boost(w, b.pad) : 0.0f;
    b.cap     = std::isfinite(sp.boost_cap) ? std::max(0.0f, sp.boost_cap) : 0.0f;
    uint8_t method = 0; // BL-1922: the pad's own boost method
    if (const auto it = w.buildings.find(b.pad); it != w.buildings.end())
        method = pad_boost_method(w, nation, it->second);
    const boost_method made = boost_method_at(sp, method);
    b.per_day = made.per_day;
    b.goods   = "propellant";
    for (const boost_good& g : made.goods)
        if (g.resource == resource_type::spacecraft_components && g.qty > 0.0f)
            b.goods = "spacecraft components and propellant";
    return b;
}

/// What a launch costs, short: its credits, or for a class with no charge (Ben, 2026-12-24)
/// the rocket it uses up. The boost stands beside it on every surface.
std::string launch_price(const space_launch_quote& q)
{
    if (q.cost > 0.0f)
        return fmt::credits(q.cost);
    return "1 rocket";
}

pad_boost home_pad_boost(const world& w, const space_asset_params& sp, entity_id nation)
{
    return pad_boost_on(w, sp, nation, space_home_body_of(w, nation));
}

/// BL-1807 (pad selector): every body holding a WORKING pad of @p nation's
/// (`space_launch_pad_of`), the home body first, then ascending body id.
std::vector<entity_id> working_pad_bodies(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    const auto nit = w.nations.find(nation);
    if (nit == w.nations.end())
        return out;
    for (const entity_id bid : nit->second.state_assets)
    {
        const auto bit = w.buildings.find(bid);
        if (bit == w.buildings.end() || bit->second.type != building_type::launchpad)
            continue;
        const auto tit = w.tiles.find(bit->second.tile);
        if (tit == w.tiles.end())
            continue;
        const entity_id body = tit->second.body;
        if (std::find(out.begin(), out.end(), body) == out.end() && space_launch_pad_of(w, nation, body) != null_entity)
            out.push_back(body);
    }
    std::sort(out.begin(), out.end());
    const entity_id home = space_home_body_of(w, nation);
    std::stable_partition(out.begin(), out.end(), [home](entity_id b) { return b == home; });
    return out;
}

/// Days until the pad holds @p need at the full intake; -1 when it never will
/// (more than the cap, or no intake). 0 when it holds it now.
int boost_days(const pad_boost& b, float need)
{
    if (!std::isfinite(need) || b.held >= need)
        return 0;
    if (need > b.cap || !(b.per_day > 0.0f))
        return -1;
    return static_cast<int>(std::ceil((need - b.held) / b.per_day));
}

/// The wait for @p need, in words: empty when the pad holds it.
std::string boost_wait(const pad_boost& b, float need)
{
    const int d = boost_days(b, need);
    if (d == 0)
        return {};
    if (d < 0)
        return need > b.cap ? "more than a pad can bank" : "the pad banks none";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "ready in ~%d day%s at full intake", d, d == 1 ? "" : "s");
    return buf;
}

/// The refusal a short pad gives: what it holds, what is needed, and when.
std::string boost_refusal(const pad_boost& b, float need)
{
    char buf[200];
    std::snprintf(buf, sizeof(buf), "The launchpad holds %.1f of the %.1f boost this launch needs: %s.",
                  static_cast<double>(b.held), static_cast<double>(need), boost_wait(b, need).c_str());
    return buf;
}

/// The header line: banked, cap and the daily intake, with what it means on hover.
void draw_boost_header(const pad_boost& b)
{
    if (b.pad == null_entity)
    {
        ImGui::TextDisabled("Boost - no staffed Launchpad on this body.");
        return;
    }
    ImGui::Text("Boost %.1f / %.0f  (up to +%.0f a month)", static_cast<double>(b.held), static_cast<double>(b.cap),
                static_cast<double>(b.per_day) * k_econ_tick_days);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Your Launchpad banks boost each day - %s\n"
                          "bought off its market's shelf - up to its cap. Every launch spends it.\n"
                          "A short shelf or treasury slows the intake below the full rate.", b.goods);
}

/// A station launch's boost line under its press: what it needs against what the
/// pad holds, greyed with the wait when short. Silent when the quote never reached
/// the boost (an earlier refusal: no pad, no route, no slot).
void draw_boost_need(const pad_boost& b, const space_launch_quote& q)
{
    if (b.pad == null_entity || !(q.boost > 0.0f) || !std::isfinite(q.boost))
        return;
    const std::string wait = boost_wait(b, q.boost);
    if (wait.empty())
        ImGui::Text("Needs %.1f boost; %.1f banked", static_cast<double>(q.boost), static_cast<double>(b.held));
    else
        ImGui::TextDisabled("Needs %.1f boost; %.1f banked - %s", static_cast<double>(q.boost),
                            static_cast<double>(b.held), wait.c_str());
}

void centre_of_last_item(float& x, float& y)
{
    x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
}

void hover_reason(const std::string& reason)
{
    if (!reason.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", reason.c_str());
}

/// A press: a button, disabled with its reason on hover when @p enabled is false.
/// Publishes where it landed into @p out. Returns true on a live press. @p tip false: the
/// caller draws its own hover, reason included.
bool press(const char* label, bool enabled, const std::string& reason, space_ledger_state::drawn_press& out,
           bool tip = true)
{
    if (!enabled)
        ImGui::BeginDisabled();
    const bool hit = ImGui::Button(label);
    if (!enabled)
        ImGui::EndDisabled();
    if (tip)
        hover_reason(reason);
    centre_of_last_item(out.x, out.y);
    out.enabled = enabled;
    out.reason  = reason;
    return hit && enabled;
}

/// SameLine, unless the next button (@p label) would run past the column's edge.
void same_line_if_fits(const char* label)
{
    const ImGuiStyle& st = ImGui::GetStyle();
    const float next = ImGui::CalcTextSize(label, nullptr, true).x + st.FramePadding.x * 2.0f;
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + next <= right)
        ImGui::SameLine();
}

/// SameLine, unless @p text would run past the column's edge.
void same_line_if_text_fits(const char* text)
{
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(text).x <= right)
        ImGui::SameLine();
}

/// A Selectable whose label (up to any ##) wraps to the column.
bool wrapped_selectable(const char* label, bool selected)
{
    const char*  end  = std::strstr(label, "##") ? std::strstr(label, "##") : label + std::strlen(label);
    const float  wide = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 at   = ImGui::GetCursorScreenPos();
    const float  tall = ImGui::CalcTextSize(label, end, false, wide).y;
    ImGui::PushID(label);
    const bool hit = ImGui::Selectable("##row", selected, 0, {0.0f, tall});
    ImGui::PopID();
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, ImGui::GetColorU32(ImGuiCol_Text),
                                        label, end, wide);
    return hit;
}

std::vector<entity_id> player_stations(const world& w, entity_id nation)
{
    std::vector<entity_id> out;
    for (const auto& [id, st] : w.stations) // std::map: ascending
        if (st.owner == nation)
            out.push_back(id);
    return out;
}

/// A Lander from the Launch view (Ben, 2026-12-28: "duplicate landers back into the space
/// header"): the bodies one could go to, then the body element's own order over the chosen one.
void draw_launch_lander(const world& w, const recipe_registry& reg, ui_state& ui)
{
    space_fleet_ui_state& f = ui.fleet;
    std::vector<entity_id> bodies;
    for (const auto& [id, b] : w.bodies)
        if (lander_offered(w, id) && survey_knowledge_applies(w, id))
            bodies.push_back(id);
    std::sort(bodies.begin(), bodies.end());
    const bool lit = f.found_armed && f.found_in_ledger;
    ImGui::TextDisabled("Founds a base on another body.");
    const float row_h = ImGui::GetTextLineHeightWithSpacing();
    if (ImGui::BeginChild("##lander_bodies", {0.0f, row_h * (lit ? 4.5f : 9.5f)}, ImGuiChildFlags_Borders))
        for (const entity_id id : bodies)
        {
            const std::string why    = lander_blocked(w, ui, id);
            const bool        chosen = lit && f.found_body == id;
            ImGui::PushID(static_cast<int>(id));
            ImGui::BeginDisabled(!why.empty());
            // A row is a toggle: pressing the chosen body folds its order.
            if (ImGui::Selectable(w.bodies.at(id).name.c_str(), chosen))
            {
                f.found_armed     = !chosen;
                f.found_in_ledger = !chosen;
                f.found_tile      = null_entity;
                f.found_body      = id;
                f.sat_armed       = false;
                if (!chosen)
                    focus_on_surface(w, ui, id); // where the candidate provinces are washed
            }
            ImGui::EndDisabled();
            hover_reason(why.empty() ? std::string("Send a Lander to found a base here.") : why);
            space_fleet_ui_state::press p;
            p.name = "ledger_lander_body";
            centre_of_last_item(p.x, p.y);
            p.enabled = why.empty();
            p.reason  = why;
            f.presses.push_back(std::move(p));
            if (!why.empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", why.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopID();
        }
    ImGui::EndChild();
    if (!f.found_armed || !f.found_in_ledger)
        return;
    if (const std::string why = lander_blocked(w, ui, f.found_body); !why.empty())
    {
        f.found_armed = false; // the world moved: its row says why
        return;
    }
    draw_lander_pick(w, reg, ui, f.found_body, row_h * 6.5f);
    draw_lander_price(w, reg, ui, f.found_body);
}

// ── Launch ──────────────────────────────────────────────────────────────────

void draw_launch(const world& w, const recipe_registry& reg, entity_id nation, ui_state& ui)
{
    space_ledger_state& m = ui.space;
    const space_asset_params sp = seam_params(reg);
    // BL-1807 (pad selector): the launch rises from the chosen pad's body - the home
    // body's unless another working pad is picked. Its boost line, the destinations,
    // their paths and the quote all follow it, and the press names it.
    const std::vector<entity_id> pads = working_pad_bodies(w, nation);
    if (m.launch_pad_body != null_entity && std::find(pads.begin(), pads.end(), m.launch_pad_body) == pads.end())
        m.launch_pad_body = null_entity; // that pad stopped working: back to the home pad
    // `home` below is the LAUNCH body: the legality table's "home" (its surface is no
    // destination), the nodes listed first, and every path's start.
    const entity_id home = m.launch_pad_body != null_entity ? m.launch_pad_body : space_home_body_of(w, nation);
    m.pad_body = home;
    if (pads.size() >= 2)
    {
        // The selector: a row per working pad, its body and its boost banked / cap. A
        // SELECTOR (it switches the launch's origin): re-pressing the lit row does nothing.
        for (const entity_id body : pads)
        {
            const pad_boost pb = pad_boost_on(w, sp, nation, body);
            const auto bit = w.bodies.find(body);
            space_ledger_state::drawn_pad row;
            row.body      = body;
            row.body_name = bit != w.bodies.end() ? bit->second.name : std::string("?");
            row.held      = pb.held;
            row.cap       = pb.cap;
            row.chosen    = body == home;
            char label[160];
            std::snprintf(label, sizeof label, "%s pad - boost %.1f / %.0f##pad%u", row.body_name.c_str(),
                          static_cast<double>(pb.held), static_cast<double>(pb.cap), static_cast<unsigned>(body));
            if (ImGui::Selectable(label, row.chosen) && !row.chosen)
            {
                m.launch_pad_body = body == space_home_body_of(w, nation) ? null_entity : body;
                m.launch_node_set = false; // a new origin: the destination is chosen afresh
            }
            centre_of_last_item(row.x, row.y);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Launch from the Launchpad on %s: its boost is spent, and paths run from its surface.",
                                  row.body_name.c_str());
            m.pad_rows.push_back(std::move(row));
        }
    }
    const pad_boost boost = pad_boost_on(w, sp, nation, home);
    draw_boost_header(boost); // BL-1788: what the pad holds and how fast it fills
    if (const auto pit = w.buildings.find(boost.pad); pit != w.buildings.end()) // BL-1925
    {
        ImGui::Text("Rockets %.1f / %.0f  (up to +%.3g a month)", static_cast<double>(pit->second.rockets),
                    static_cast<double>(reg.rockets().pad_storage), static_cast<double>(reg.rockets().pad_buys_per_month));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Bought off the pad's market while there is room.\nEach launch takes one whole rocket.");
    }

    const auto crew_it = w.nations.find(nation);
    const int  ready   = crew_it != w.nations.end() ? crew_it->second.astronauts : 0;
    ImGui::Text("Astronauts %d ready", ready);

    // The class picker: a SELECTOR — re-pressing the active class does nothing.
    // The buttons wrap to a second line rather than run off the column.
    for (int c = 0; c < k_launch_classes; ++c)
    {
        char label[48];
        std::snprintf(label, sizeof(label), "%s##cls", k_class_label[c]);
        if (c > 0)
            same_line_if_fits(label);
        const int before = m.launch_class;
        ui::nav_button(label, c, m.launch_class);
        space_ledger_state::drawn_press p;
        centre_of_last_item(p.x, p.y);
        p.enabled = true;
        p.id = c;
        m.class_presses.push_back(p);
        if (m.launch_class != before)
            m.launch_node_set = false; // a different class may not go where the last one could
    }
    if (m.launch_class == k_class_lander)
    {
        draw_launch_lander(w, reg, ui);
        return;
    }
    const space_asset_class cls = launch_class_of(m.launch_class);

    if (cls == space_asset_class::satellite)
    {
        // One satellite does every job (Ben, 2026-12-28), so there is nothing to pick.
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Trade view, logistics, fog and mapping for the body it orbits.");
        ImGui::PopTextWrapPos();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetNextWindowSize({ui::px(300.0f), 0.0f});
            if (ImGui::BeginTooltip())
            {
                draw_satellite_jobs();
                ImGui::EndTooltip();
            }
        }
    }

    draw_crew_need(class_crew(reg.stations(), cls), ready);

    // The destination picker: every node the class may go to, with free slots
    // (a slot-holding class lists only nodes with one free), the path's thrust
    // cost and its days from the home surface.
    std::vector<orbital_node> legal;
    const bool holds_slot = space_class_holds_slot(cls);
    for (const orbital_node& n : orbital_nodes(w))
    {
        if (!space_launch_legal_node(cls, n.kind, n.body == home))
            continue;
        if (holds_slot && orbital_slot_capacity(w, n) - orbital_slots_held(w, n) <= 0)
            continue;
        legal.push_back(n);
    }
    // The home body's nodes first — the nearest and cheapest — then the rest in node order.
    std::stable_partition(legal.begin(), legal.end(), [home](const orbital_node& n) { return n.body == home; });
    const orbital_node chosen{m.launch_body, static_cast<orbital_node_kind>(m.launch_kind)};
    if (m.launch_node_set && std::find(legal.begin(), legal.end(), chosen) == legal.end())
        m.launch_node_set = false;

    // The quote and the press come FIRST, under the pickers, so the act stays on
    // screen in the column's short height; the list it is chosen from follows.
    std::string reason = "Choose a destination first.";
    space_launch_quote q;
    const int crew = class_crew(reg.stations(), cls);
    if (m.launch_node_set)
    {
        q = quote_space_launch(w, sp, nation, cls, chosen, home);
        reason = q.result == space_launch_result::rejected_boost ? boost_refusal(boost, q.boost)
                                                                 : std::string(launch_refusal(q.result));
        if (crew > 0)
        {
            const station_op op = quote_found_station(w, sp, reg.stations(), nation, chosen, home);
            if (op.result != station_result::ok && op.result != station_result::rejected_launch)
                reason = station_refusal(op.result);
        }
    }
    const bool ok = reason.empty();
    if (press("Launch##go", ok, reason, m.launch_press)) // ##go: the tab is "Launch" too
    {
        space_command c;
        c.nation    = nation;
        c.node_body = chosen.body;
        c.node_kind = static_cast<uint8_t>(chosen.kind);
        c.from_body = home; // BL-1807: the chosen pad's body
        if (cls == space_asset_class::station_core)
            c.verb = static_cast<uint8_t>(space_verb::found_station);
        else
        {
            c.verb = static_cast<uint8_t>(space_verb::launch);
            c.cls  = static_cast<uint8_t>(cls);
        }
        m.pending.push_back(c);
    }
    ImGui::SameLine();
    const bool priced = m.launch_node_set
        && (q.result == space_launch_result::launched || q.result == space_launch_result::rejected_insufficient_treasury
            || q.result == space_launch_result::rejected_boost
            || q.result == space_launch_result::rejected_no_rocket || q.cost > 0.0f);
    if (!m.launch_node_set)
        ImGui::TextDisabled("Choose a destination.");
    else if (priced)
    {
        m.launch_cost = q.cost;
        // A class with no launch charge (Ben, 2026-12-24) is priced in what it does spend.
        if (q.cost > 0.0f)
            ImGui::Text("%s to %s", fmt::credits(q.cost).c_str(), orbital_node_display_name(w, chosen).c_str());
        else
            ImGui::Text("1 rocket and %.1f boost to %s", static_cast<double>(q.boost),
                        orbital_node_display_name(w, chosen).c_str());
    }
    else
        ImGui::Text("To %s", orbital_node_display_name(w, chosen).c_str());
    if (m.launch_node_set && !ok)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::negative));
        ImGui::TextWrapped("%s", reason.c_str());
        ImGui::PopStyleColor();
    }
    if (priced)
    {
        // The quote's parts, wrapped to the column: the boost it spends against what
        // the pad holds (BL-1637), the launch and thrust credits, the travel time and
        // the crew drawn.
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        char crew_part[48] = "";
        if (crew > 0)
            std::snprintf(crew_part, sizeof(crew_part), ", %d astronaut%s aboard", crew, crew == 1 ? "" : "s");
        const std::string charge = q.credits > 0.0f ? "launch and thrust " + fmt::credits(q.credits)
                                                    : std::string("no launch charge");
        ImGui::TextWrapped("Boost %.1f of %.1f banked; %s; arrives in %d days%s.",
                           static_cast<double>(q.boost), static_cast<double>(q.boost_held),
                           charge.c_str(),
                           // A station's core counts its own days; the rest land at a month's close (space_journey.hpp).
                           cls == space_asset_class::station_core
                               ? station_fit_days(q.travel_quarters)
                               : std::max(1, std::max(1, q.travel_quarters) * k_econ_tick_days - w.construction_quarter_day),
                           crew_part);
        ImGui::PopStyleColor();
    }

    const orbital_node home_surface{home, orbital_node_kind::surface};
    const float row_h = ImGui::GetTextLineHeightWithSpacing();
    if (legal.empty())
    {
        ImGui::TextDisabled(holds_slot ? "No node this class may go to has a free slot."
                                       : "No node this class may go to.");
        return;
    }
    if (ImGui::BeginChild("##space_nodes", {0.0f, row_h * 6.5f}, ImGuiChildFlags_Borders)
        && ImGui::BeginTable("##space_node_table", 4, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("node", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("slots");
        ImGui::TableSetupColumn("boost");
        ImGui::TableSetupColumn("path");
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(legal.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i)
            {
                const orbital_node& n = legal[static_cast<std::size_t>(i)];
                const bool is_chosen = m.launch_node_set && n == chosen;
                const std::string name = orbital_node_display_name(w, n);
                char label[160];
                std::snprintf(label, sizeof(label), "%s##node%d", name.c_str(), i);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                // The node row is a toggle: pressing the chosen one un-chooses it.
                if (ImGui::Selectable(label, is_chosen, ImGuiSelectableFlags_SpanAllColumns))
                {
                    if (is_chosen)
                        m.launch_node_set = false;
                    else
                    {
                        m.launch_node_set = true;
                        m.launch_body     = n.body;
                        m.launch_kind     = static_cast<int>(n.kind);
                    }
                }
                space_ledger_state::drawn_node d;
                d.x = ImGui::GetItemRectMin().x + 30.0f; // the row's left part: the node's name
                d.y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
                d.body     = n.body;
                d.kind     = static_cast<int>(n.kind);
                d.capacity = orbital_slot_capacity(w, n);
                d.free     = d.capacity - orbital_slots_held(w, n);
                d.chosen   = is_chosen;
                m.node_rows.push_back(d);
                ImGui::TableNextColumn();
                if (holds_slot)
                {
                    ImGui::Text("%d/%d", d.free, d.capacity);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%d of the node's %d slots free.", d.free, d.capacity);
                }
                else
                    ImGui::TextDisabled("-");
                // BL-1788: the boost this launch needs, greyed with its wait when short.
                ImGui::TableNextColumn();
                const orbital_path_result path = orbital_path(w, orbital_graph_params{}, home_surface, n);
                const float need = path.ok ? space_launch_boost(sp, cls, path.dv, launch_propellant_scale(w, nation))
                                           : std::numeric_limits<float>::infinity();
                if (!std::isfinite(need))
                    ImGui::TextDisabled("-");
                else
                {
                    const int days = boost_days(boost, need);
                    if (days == 0)
                        ImGui::Text("%.0f", static_cast<double>(need));
                    else if (days > 0)
                        ImGui::TextDisabled("%.0f ~%dd", static_cast<double>(need), days);
                    else
                        ImGui::TextDisabled("%.0f", static_cast<double>(need));
                    if (ImGui::IsItemHovered())
                    {
                        const std::string wait = boost_wait(boost, need);
                        ImGui::SetTooltip("Needs %.1f boost; the pad holds %.1f%s%s.", static_cast<double>(need),
                                          static_cast<double>(boost.held), wait.empty() ? "" : " - ", wait.c_str());
                    }
                }
                ImGui::TableNextColumn();
                if (path.ok)
                    ImGui::TextDisabled("\xE2\x88\x86v %.1f, %.0f d", path.dv, path.days);
                else
                    ImGui::TextDisabled("no route");
            }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

// ── Assets ──────────────────────────────────────────────────────────────────

void draw_assets(const world& w, entity_id nation, ui_state& s)
{
    space_ledger_state& m = s.space;
    int rows = 0;
    for (const auto& [id, a] : w.space_assets) // std::map: ascending
    {
        if (a.owner != nation || a.state == space_asset_state::lost
            || a.cls == space_asset_class::station_module)
            continue;
        ++rows;
        char label[200];
        const std::string node = orbital_node_display_name(w, a.node);
        std::snprintf(label, sizeof(label), "%s - %s##asset%u", class_name(a.cls), node.c_str(),
                      static_cast<unsigned>(id));
        const bool expanded = m.expanded == id;
        if (wrapped_selectable(label, expanded))
        {
            if (a.cls == space_asset_class::station_core)
            {
                // A station row selects it: the Selection element manages it.
                s.clear_convoy_selection();
                s.clear_front_selection();
                s.clear_lens_region_selection();
                s.selected_entity = id;
            }
            else
                m.expanded = expanded ? null_entity : id; // expand in place, a toggle
        }
        space_ledger_state::drawn_asset d;
        centre_of_last_item(d.x, d.y);
        d.id = id;
        d.cls = static_cast<int>(a.cls);
        d.state = static_cast<int>(a.state);
        m.asset_rows.push_back(d);

        // The row's second line: state, upkeep.
        const char* state = a.state == space_asset_state::in_transit ? "in transit"
                          : a.state == space_asset_state::decaying   ? "decaying"
                                                                     : "active";
        ImGui::Indent();
        if (a.state == space_asset_state::in_transit)
        {
            // Its journey to the day (Ben, 2026-12-28), as the Convoys ledger draws it.
            const ui::space_journey_clock clk = ui::space_asset_clock(w, a);
            ImGui::ProgressBar(clk.share, {-1.0f, 0.0f}, ui::space_journey_overlay(clk.share, clk.days_left).c_str());
            ImGui::TextDisabled("in transit");
        }
        else
            ImGui::TextDisabled("%s", state);
        const std::string upkeep_text = "| " + fmt::credits(a.upkeep) + "/mo";
        same_line_if_text_fits(upkeep_text.c_str());
        ImGui::TextDisabled("%s", upkeep_text.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Upkeep per month, paid from the treasury.");

        if (expanded && a.cls == space_asset_class::satellite)
            draw_satellite_jobs();
        ImGui::Unindent();
    }
    if (rows == 0)
        ImGui::TextDisabled("Nothing in space yet. Launch from the Launch view.");
}

// ── The station element (SELECTION.md § The station element) ───────────────
// A station is managed from the Selection element, not from this ledger: the
// band's height in three columns — templates over the grid / the budgets / the
// module list. A rival's station opens the same frame with no levers: owner,
// class, node and the module outlines only (BL-1793).

const char* slot_state_of(const station_budget& b, entity_id a)
{
    const auto has = [a](const std::vector<entity_id>& v) { return std::find(v.begin(), v.end(), a) != v.end(); };
    if (has(b.working))   return "working";
    if (has(b.stopped))   return "stopped";
    if (has(b.idle_edge)) return "idle_edge";
    if (has(b.refitting)) return "refitting";
    if (has(b.not_ready)) return "not_ready";
    return "";
}

/// A module kind's glyph; false when the kind has none and its short tag is drawn.
bool draw_module_glyph(ImDrawList* dl, ImVec2 c, float r, int k, ImU32 col)
{
    using icons::stat_glyph;
    switch (static_cast<station_module_kind>(k))
    {
        case station_module_kind::defence:              icons::stat(dl, c, r, stat_glyph::defence, col); return true;
        case station_module_kind::power:                icons::stat(dl, c, r, stat_glyph::power, col); return true;
        case station_module_kind::dock:                 icons::anchor(dl, c, r, col); return true;
        case station_module_kind::habitation:           icons::stat(dl, c, r, stat_glyph::crew_room, col); return true;
        case station_module_kind::life_support:         icons::stat(dl, c, r, stat_glyph::life_support, col); return true;
        case station_module_kind::shipyard:             icons::construct(dl, c, r, col); return true;
        case station_module_kind::microgravity_factory: icons::gear(dl, c, r, col); return true;
        default:                                        return false;
    }
}

/// A module-list column headed by a glyph, named on hover.
void glyph_header(int column, icons::stat_glyph which, const char* tip)
{
    if (!ImGui::TableSetColumnIndex(column))
        return;
    const float  h = ImGui::GetTextLineHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy({h * 1.6f, h});
    icons::stat(ImGui::GetWindowDrawList(), {p.x + h * 0.5f, p.y + h * 0.5f}, h * 0.45f, which, style::mute);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tip);
}

/// One budget, supply / demand, red when short. Two sit on a line: the second
/// starts at half the column so the four read as a grid.
void draw_budget_cell(icons::stat_glyph glyph, const char* what, double supply, double demand, bool integral, bool second,
                      const char* tip)
{
    const float gap = ui::px(4.0f);
    const float w   = std::max((ImGui::GetContentRegionMax().x - gap) * 0.5f, ui::px(40.0f));
    if (second)
        ImGui::SameLine(w + gap);
    const bool short_ = supply + 1e-6 < demand;
    const ImVec4 col = ImGui::ColorConvertU32ToFloat4(short_ ? palette::negative : palette::neutral);
    // A tile: the glyph, the figures, and a bar of how much of the supply is used.
    const float  line = ImGui::GetTextLineHeight();
    const float  pad  = ui::px(4.0f);
    const float  bar  = ui::px(3.0f);
    const ImVec2 p0   = ImGui::GetCursorScreenPos();
    const ImVec2 size{w, line + bar + pad * 3.0f};
    ImGui::Dummy(size);
    ImDrawList*  dl  = ImGui::GetWindowDrawList();
    const ImU32  ink = ImGui::ColorConvertFloat4ToU32(col);
    dl->AddRectFilled(p0, {p0.x + size.x, p0.y + size.y}, palette::station_slot, 3.0f);
    if (short_)
        dl->AddRect(p0, {p0.x + size.x, p0.y + size.y}, palette::negative, 3.0f);
    icons::stat(dl, {p0.x + pad + line * 0.5f, p0.y + pad + line * 0.5f}, line * 0.48f, glyph, ink);
    char fig[48];
    std::snprintf(fig, sizeof fig, integral ? "%.0f / %.0f" : "%.1f / %.1f", supply, demand);
    dl->PushClipRect(p0, {p0.x + size.x, p0.y + size.y}, true);
    dl->AddText({p0.x + pad * 2.5f + line, p0.y + pad}, ink, fig); // fit-exempt: clipped to its tile
    dl->PopClipRect();
    const float used = supply > 0.0 ? static_cast<float>(std::clamp(demand / supply, 0.0, 1.0)) : demand > 0.0 ? 1.0f : 0.0f;
    const ImVec2 b0{p0.x + pad, p0.y + pad * 2.0f + line};
    dl->AddRectFilled(b0, {p0.x + size.x - pad, b0.y + bar}, style::rule);
    dl->AddRectFilled(b0, {b0.x + (size.x - pad * 2.0f) * used, b0.y + bar}, ink);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s\n%s", what, tip != nullptr ? tip : "");
}

/// A column of the element: a child the band's height, scrolling on its own.
/// Publishes its visible span so a script can tell a clipped press from a shown one.
struct element_column
{
    bool open = false;
    element_column(const char* id, float& top, float& bottom)
    {
        open = ImGui::BeginChild(id, {0.0f, std::max(ImGui::GetContentRegionAvail().y, ui::px(40.0f))},
                                 ImGuiChildFlags_None, ImGuiWindowFlags_NoSavedSettings);
        top    = ImGui::GetWindowPos().y;
        bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
        ImGui::PushTextWrapPos(0.0f); // every line wraps to the column
    }
    ~element_column()
    {
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }
};

/// The owner, in its identity colour.
void draw_owner_line(const world& w, entity_id owner)
{
    const auto nit = w.nations.find(owner);
    ImGui::TextUnformatted("Owner:");
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::nation_colour(owner)), "%s",
                       nit != w.nations.end() ? nit->second.name.c_str() : "?");
}

/// Left column, the template row: the name field, Save layout, each saved
/// template's Apply and Delete. Levers only.
void draw_template_row(const world& w, entity_id nation, const space_station& st, space_ledger_state& m)
{
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
    ImGui::InputTextWithHint("##tplname", "Template name", m.template_name, sizeof(m.template_name));
    ImGui::SameLine();
    const std::size_t name_len = std::strlen(m.template_name);
    if (press("Save layout", name_len > 0, name_len > 0 ? "" : "Name the template first.", m.save_press))
    {
        space_command c;
        c.nation       = nation;
        c.verb         = static_cast<uint8_t>(space_verb::save_template);
        c.name         = m.template_name;
        c.layout.level = st.level;
        c.layout.kinds.assign(st.slots.size(), k_no_station_module);
        for (std::size_t i = 0; i < st.slots.size(); ++i)
        {
            if (static_cast<int>(i) == st.centre() || st.slots[i] == null_entity)
                continue;
            if (const auto ait = w.space_assets.find(st.slots[i]); ait != w.space_assets.end())
                c.layout.kinds[i] = ait->second.module;
        }
        m.pending.push_back(c);
    }
    const auto tit = w.station_templates.find(nation);
    if (tit == w.station_templates.end() || tit->second.empty())
    {
        ImGui::TextDisabled("No saved templates.");
        return;
    }
    bool first = true;
    for (const auto& [name, t] : tit->second) // std::map: by name
    {
        int filled = 0;
        for (const uint8_t k : t.kinds)
            if (k != k_no_station_module)
                ++filled;
        char label[96];
        std::snprintf(label, sizeof(label), "Apply %s##tpl_%s", name.c_str(), name.c_str());
        if (!first)
            same_line_if_fits(label);
        first = false;
        char tip[160];
        std::snprintf(tip, sizeof(tip), "%dx%d, %d modules. Launches a module into every slot not yet filled to match.",
                      station_grid_width(t.level), station_grid_height(t.level), filled);
        space_ledger_state::drawn_press p;
        if (press(label, true, tip, p))
        {
            space_command c;
            c.nation  = nation;
            c.verb    = static_cast<uint8_t>(space_verb::apply_template);
            c.subject = st.id;
            c.name    = name;
            m.pending.push_back(c);
        }
        p.reason = name;
        m.template_presses.push_back(p);
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        char dl_label[96];
        std::snprintf(dl_label, sizeof(dl_label), "x##tpldel_%s", name.c_str());
        if (ImGui::SmallButton(dl_label))
        {
            space_command c;
            c.nation = nation;
            c.verb   = static_cast<uint8_t>(space_verb::delete_template);
            c.name   = name;
            m.pending.push_back(c);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Delete the template \"%s\".", name.c_str());
    }
}

std::string module_shortage(const station_params& stp, const station_budget& b, uint8_t module); // below

/// Left column, the grid drawn as it is: each slot sized to fit what the column
/// has left, not to scale. @p b is null for a rival's station (incognito: a held
/// slot is an outline, its kind and state unread). @p levers: a press picks a
/// slot (a toggle), or with Move armed refits into an empty one.
void draw_station_grid(const world& w, const recipe_registry* reg, entity_id nation, const space_station& st, const station_budget* b,
                       bool levers, space_ledger_state& m)
{
    const int gw = st.width(), gh = st.height();
    m.grid_w = gw;
    m.grid_h = gh;
    const float  gap   = ui::px(3.0f);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float  fit_w = (avail.x - gap * static_cast<float>(gw - 1)) / static_cast<float>(gw);
    const float  fit_h = (avail.y - gap * static_cast<float>(gh - 1)) / static_cast<float>(gh);
    const float  cell  = std::clamp(std::min(fit_w, fit_h), ui::px(10.0f), ui::px(64.0f));
    ImDrawList*  dl    = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
        {
            const int idx = row * gw + col;
            const ImVec2 p0{origin.x + static_cast<float>(col) * (cell + gap),
                            origin.y + static_cast<float>(row) * (cell + gap)};
            const ImVec2 p1{p0.x + cell, p0.y + cell};
            ImGui::SetCursorScreenPos(p0);
            char id[24];
            std::snprintf(id, sizeof(id), "##slot%d", idx);
            const bool hit = ImGui::InvisibleButton(id, {cell, cell});

            const entity_id a  = st.slots[static_cast<std::size_t>(idx)];
            const bool core    = idx == st.centre();
            const bool edge    = station_slot_on_edge(st.level, idx);
            space_ledger_state::drawn_slot d;
            d.idx  = idx;
            d.core = core;
            d.edge = edge;
            d.held = !core && a != null_entity;
            d.x    = (p0.x + p1.x) * 0.5f;
            d.y    = (p0.y + p1.y) * 0.5f;
            int kind = -1;
            if (b != nullptr && d.held)
                if (const auto ait = w.space_assets.find(a); ait != w.space_assets.end())
                    kind = ait->second.module == k_no_station_module ? -1 : ait->second.module;
            d.kind  = kind;
            d.state = (b == nullptr || !d.held) ? "" : slot_state_of(*b, a);
            // A module on its way, or refitting: the days until it works (Ben, 2026-12-06).
            // In transit it works once it and the core are both in place; a refit at its
            // done tick. A part from an older save lands on an econ step, every econ_tick_days, so
            // the days left are the whole steps to go (the next one at the soonest)
            // less the days the current one has run.
            if (d.state == "not_ready" || d.state == "refitting")
                if (const auto ait = w.space_assets.find(a); ait != w.space_assets.end())
                {
                    const space_asset& ma = ait->second;
                    int ready = -1;
                    if (d.state == "refitting")
                        ready = ma.refit_done_tick;
                    else
                    {
                        const auto cit = w.space_assets.find(st.id);
                        const bool mod_moving  = ma.state == space_asset_state::in_transit;
                        const bool core_moving = cit != w.space_assets.end()
                                              && cit->second.state == space_asset_state::in_transit;
                        if (mod_moving || core_moving)
                            ready = std::max(mod_moving ? ma.arrival_tick : 0,
                                             core_moving ? cit->second.arrival_tick : 0);
                    }
                    int days = d.state == "refitting" || ma.state == space_asset_state::in_transit ? ma.fit_days : 0;
                    if (const auto cit = w.space_assets.find(st.id);
                        cit != w.space_assets.end() && cit->second.state == space_asset_state::in_transit)
                        days = std::max(days, cit->second.fit_days);
                    if (days > 0) // fitted by the day (stations.hpp)
                        d.days_left = days;
                    else if (ready >= 0)
                    {
                        const int steps = ready - w.current_econ_tick;
                        const int into  = std::max(0, w.current_day_tick) % sim_loop::econ_tick_days;
                        d.days_left = std::max(1, std::max(1, steps) * sim_loop::econ_tick_days - into);
                    }
                }
            m.slots.push_back(d);

            // Fill: empty, module, core. A stopped or idle module is outlined in its
            // state's colour. Incognito, a held slot is its outline only.
            if (core)
                dl->AddRectFilled(p0, p1, palette::station_core, 3.0f);
            else if (kind >= 0)
                dl->AddRectFilled(p0, p1, palette::station_module, 3.0f);
            else
            {
                dl->AddRectFilled(p0, p1, palette::station_slot, 3.0f);
                if (d.held) // a rival's module, or one whose kind is unread: the outline
                    dl->AddRect({p0.x + 3.0f, p0.y + 3.0f}, {p1.x - 3.0f, p1.y - 3.0f}, palette::station_module,
                                2.0f, 0, 2.0f);
            }
            if (edge)
                dl->AddRect(p0, p1, palette::station_edge, 3.0f, 0, 1.0f);
            if (d.state == "stopped")
                dl->AddRect(p0, p1, palette::station_stopped, 3.0f, 0, 2.5f);
            else if (d.state == "idle_edge")
                dl->AddRect(p0, p1, palette::station_idle, 3.0f, 0, 2.5f);
            if (levers && idx == m.slot)
                dl->AddRect({p0.x - 2.0f, p0.y - 2.0f}, {p1.x + 2.0f, p1.y + 2.0f}, palette::selection, 3.0f, 0, 2.0f);
            else if (levers && !core && ImGui::IsItemHovered())
                dl->AddRect(p0, p1, palette::hover, 3.0f, 0, 1.5f);
            const bool  dim_slot = d.state == "not_ready" || d.state == "refitting";
            const ImU32 slot_ink = dim_slot ? IM_COL32(140, 146, 160, 255) : IM_COL32(235, 238, 245, 255);
            // The kind's glyph, lifted off centre when a countdown runs along the foot.
            const bool glyphed = !core && kind >= 0
                && draw_module_glyph(dl, {d.x, d.days_left >= 0 ? d.y - cell * 0.16f : d.y},
                                     cell * (d.days_left >= 0 ? 0.24f : 0.30f), kind, slot_ink);
            const char* tag = core ? "Core" : kind >= 0 && !glyphed ? module_tag(kind) : "";
            if (tag[0] != '\0')
            {
                const ImVec2 ts = ImGui::CalcTextSize(tag);
                if (ts.x <= cell - 2.0f && ts.y <= cell)
                {
                    dl->AddText({d.x - ts.x * 0.5f, d.y - ts.y * 0.5f},
                                core ? IM_COL32(20, 24, 32, 255) : slot_ink, tag);
                }
            }
            // The countdown: how long until a module in transit or refitting works,
            // drawn along the foot of its slot.
            if (d.days_left >= 0)
            {
                char eta[16];
                if (d.days_left == 0)
                    std::snprintf(eta, sizeof(eta), "<1 d");
                else
                    std::snprintf(eta, sizeof(eta), "%d d", d.days_left);
                const ImVec2 es = ImGui::CalcTextSize(eta);
                if (es.x <= cell - 2.0f && es.y * 2.0f <= cell)
                    dl->AddText({d.x - es.x * 0.5f, p1.y - es.y - 1.0f}, palette::station_eta, eta); // fit-exempt: checked against the cell above
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                if (core)
                    ImGui::TextUnformatted("The core");
                else if (kind >= 0)
                {
                    if (reg != nullptr)
                        draw_module_tip(*reg, kind, {});
                    else
                        ImGui::TextUnformatted(module_name(kind));
                    if (d.state == "stopped")
                        ImGui::TextUnformatted(("Stopped. " + (reg != nullptr && b != nullptr && kind >= 0
                                                                   ? module_shortage(reg->stations(), *b, static_cast<uint8_t>(kind))
                                                                   : std::string())).c_str());
                    else if (d.state == "idle_edge") ImGui::TextUnformatted("Idle - needs an edge slot.");
                    else if (d.state == "refitting") ImGui::TextUnformatted("Refitting.");
                    else if (d.state == "not_ready") ImGui::TextUnformatted("In transit.");
                    if (d.days_left == 0)
                        ImGui::TextDisabled("Works today.");
                    else if (d.days_left > 0)
                        ImGui::TextDisabled("Works in %d day%s.", d.days_left, d.days_left == 1 ? "" : "s");
                    else if (d.state == "working")   ImGui::TextUnformatted("Working.");
                }
                else if (d.held)
                    ImGui::TextUnformatted("A module");
                else
                    ImGui::TextUnformatted("Empty slot");
                if (edge)
                    ImGui::TextDisabled("Edge slot");
                ImGui::EndTooltip();
            }

            if (levers && hit && !core)
            {
                if (m.moving && m.slot >= 0 && a == null_entity)
                {
                    space_command c;
                    c.nation  = nation;
                    c.verb    = static_cast<uint8_t>(space_verb::refit_module);
                    c.subject = st.id;
                    c.slot    = m.slot;
                    c.slot_to = idx;
                    m.pending.push_back(c);
                    m.moving = false;
                    m.slot   = idx;
                }
                else if (m.slot == idx)
                {
                    m.slot   = -1; // a toggle: the picked slot un-picks
                    m.moving = false;
                }
                else
                {
                    m.slot   = idx;
                    m.moving = false;
                }
            }
        }
    ImGui::SetCursorScreenPos({origin.x, origin.y + static_cast<float>(gh) * (cell + gap)});
    ImGui::Dummy({0.0f, 0.0f});
}

/// What a stopped module of @p module lacks, in words: what it needs against what the working
/// modules leave spare, and the module that supplies it.
std::string module_shortage(const station_params& stp, const station_budget& b, uint8_t module)
{
    if (module >= stp.modules.size())
        return {};
    const station_module_spec& s = stp.modules[module];
    char t[160] = "";
    if (const float spare = b.power_supply - b.power_draw; s.power_draw > spare)
        std::snprintf(t, sizeof t, "Not enough power: it needs %.0f and %.0f is spare. Fit a Power module.",
                      static_cast<double>(s.power_draw), static_cast<double>(std::max(0.0f, spare)));
    else if (b.crew_needed + s.crew_needed > b.crew_aboard)
        std::snprintf(t, sizeof t, "Not enough crew aboard.");
    else if (b.crew_needed + s.crew_needed > b.crew_room)
        std::snprintf(t, sizeof t, "Not enough crew room. Fit a Habitation module.");
    else if (b.crew_needed + s.crew_needed > b.life_support)
        std::snprintf(t, sizeof t, "Not enough life support. Fit a Life support module.");
    return t;
}

/// The Microgravity factory's card (SELECTION.md § The station element): the building card's own
/// layout - a header with the back control, then Production beside Money. The figures are the
/// station's factories together, as a building card's are its stack's.
void draw_factory_card(const world& w, const recipe_registry& reg, entity_id nation, const space_station& st,
                       entity_id asset, const station_budget& b, bool levers, ui_state& ui)
{
    space_ledger_state& m = ui.space;
    const auto ait = w.space_assets.find(asset);
    if (ait == w.space_assets.end())
        return;
    const space_effects_params sep{};
    const station_module_spec& spec = reg.stations().modules[ait->second.module];
    const std::string    state = slot_state_of(b, asset);
    const float          em    = ImGui::GetFontSize();

    int   count = 0, working = 0;
    float upkeep = 0.0f;
    for (const entity_id s : st.slots)
        if (const auto it = w.space_assets.find(s);
            it != w.space_assets.end() && it->second.module == ait->second.module && s != st.slots[static_cast<std::size_t>(st.centre())])
        {
            ++count;
            upkeep += it->second.upkeep;
            if (std::string_view(slot_state_of(b, s)) == "working")
                ++working;
        }
    count = std::max(1, count);

    // Where next month's silicon comes from, in the order the factory buys (station_buy).
    constexpr std::size_t si = static_cast<std::size_t>(resource_type::silicon);
    constexpr std::size_t cr = static_cast<std::size_t>(resource_type::orbital_crystals);
    const entity_id home_id = space_home_market_of(w, st.owner);
    const auto oit = w.orbital_markets.find(st.node.body);
    const auto hit = w.markets.find(home_id);
    const market_component* up   = oit != w.orbital_markets.end() ? &oit->second : nullptr;
    const market_component* home = hit != w.markets.end() ? &hit->second : nullptr;
    const auto lots = [&](const market_component* mk) {
        return mk == nullptr ? 0 : static_cast<int>(std::min(1000.0f, mk->inventory[si] / sep.factory_input_lot));
    };
    const bool in_orbit = lots(up) > 0;
    const bool at_home  = lots(home) > 0;
    const market_component* from = in_orbit || home == nullptr ? up : home;
    const entity_id from_id = from == up ? st.node.body : home_id;
    const float buy  = from != nullptr ? posted_price(*from, si) : 0.0f;
    const float sell = up != nullptr ? posted_price(*up, cr) : 0.0f;
    const float runs = static_cast<float>(std::min(working, lots(up) + lots(home)));

    // ── Header row: back, name, ×N, then the slot's two presses ──
    if (ImGui::SmallButton("\xe2\x80\xb9##factory_back"))
    {
        m.slot   = -1;
        m.moving = false;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Back to the station");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::selection));
    ImGui::TextUnformatted(module_name(ait->second.module));
    ImGui::PopStyleColor();
    if (count > 1)
    {
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::TextDisabled(" \xc3\x97%d", count);
    }
    if (levers)
    {
        ImGui::SameLine();
        // Move is a toggle: armed, the next empty slot pressed takes the module.
        if (press(m.moving ? "Moving - press an empty slot##mv" : "Move##mv", true,
                  "A launch-free refit: it works again 90 days later.", m.move_press))
            m.moving = !m.moving;
        ImGui::SameLine();
        if (press("Remove##slot", true, "Frees the slot; nothing is refunded.", m.remove_press))
        {
            space_command c;
            c.nation  = nation;
            c.verb    = static_cast<uint8_t>(space_verb::remove_module);
            c.subject = st.id;
            c.slot    = m.slot;
            m.pending.push_back(c);
            m.moving = false;
        }
    }
    ImGui::Separator();

    if (!ImGui::BeginTable("##factory_card_cols", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp
                                                         | ImGuiTableFlags_NoSavedSettings))
        return;
    ImGui::TableSetupColumn("##production", ImGuiTableColumnFlags_WidthStretch, 0.85f);
    ImGui::TableSetupColumn("##money", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableNextRow();

    // ── Production: what does it make, and is it running? ──
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted("Orbital crystals");
    std::string line;
    ImU32       col = palette::station_stopped;
    if (state == "working" && !in_orbit && !at_home)
    {
        char t[128];
        std::snprintf(t, sizeof t, "Idle: no market has the %.1f silicon it needs each month.",
                      static_cast<double>(sep.factory_input_lot));
        line = t;
    }
    else if (state == "working")
    {
        line = "Running";
        col  = palette::positive;
    }
    else if (state == "stopped")
        line = "Stopped. " + module_shortage(reg.stations(), b, ait->second.module);
    else if (state == "refitting")
        line = "Being moved: it works again in " + std::to_string(std::max(1, ait->second.fit_days)) + " days.";
    else if (ait->second.state == space_asset_state::in_transit)
        line = "Being fitted" + (ait->second.fit_days > 0 ? ": " + std::to_string(ait->second.fit_days) + " days left." : std::string("."));
    else if (b.storm_struck)
        line = "Stopped by a solar storm this month.";
    else
        line = "Not working: its upkeep went unpaid.";
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col));
    ImGui::TextWrapped("%s", line.c_str());
    ImGui::PopStyleColor();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {construction_grid::pad, 0.0f});
    if (ImGui::BeginTable("##factory_recipe", 4, ImGuiTableFlags_NoPadInnerX | ImGuiTableFlags_SizingFixedFit))
    {
        const float gap = ui::px(3.0f);
        ImGui::TableSetupColumn("##pip", ImGuiTableColumnFlags_WidthFixed, construction_grid::makes + gap);
        ImGui::TableSetupColumn("##good", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("##fig", ImGuiTableColumnFlags_WidthFixed, std::ceil(ImGui::CalcTextSize("Est./mo").x) + gap);
        ImGui::TableSetupColumn("##shelf", ImGuiTableColumnFlags_WidthFixed, std::ceil(ImGui::CalcTextSize("Shelf").x) + gap);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(1);
        ImGui::TextDisabled("Recipe");
        ImGui::TableSetColumnIndex(2);
        ImGui::TextDisabled("Est./mo");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("What one running factory takes and makes in a month.");
        ImGui::TableSetColumnIndex(3);
        ImGui::TextDisabled("Shelf");
        const auto row = [&](resource_type g, float q, const market_component* shelf) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float  h = ImGui::GetTextLineHeight();
            icons::resource(ImGui::GetWindowDrawList(), {p.x + construction_grid::makes * 0.5f, p.y + h * 0.5f},
                            construction_grid::makes * 0.42f, g);
            ImGui::Dummy({construction_grid::makes, h});
            ImGui::TableSetColumnIndex(1);
            fit_text(text_box::table_cell, "selection.station.factory.recipe", presentation_of(g).name,
                     std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x));
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%+.1f", static_cast<double>(q));
            ImGui::TableSetColumnIndex(3);
            if (shelf != nullptr)
                ImGui::TextDisabled("%s", fmt::abbreviate(static_cast<double>(shelf->inventory[static_cast<std::size_t>(g)])).c_str());
        };
        row(resource_type::orbital_crystals, sep.factory_output_lot, nullptr);
        row(resource_type::silicon, -sep.factory_input_lot, from);
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();

    ImGui::Dummy({0.0f, ImGui::GetTextLineHeight() * 0.6f});
    ImGui::TextDisabled("Workforce");
    ImGui::SameLine();
    {
        const bool  on    = state == "working";
        const float pct_w = ImGui::CalcTextSize("100%").x;
        ImGui::ProgressBar(on ? 1.0f : 0.0f,
                           {std::max(ui::px(40.0f), ImGui::GetContentRegionAvail().x - pct_w - ImGui::GetStyle().ItemSpacing.x),
                            ImGui::GetTextLineHeight()}, "");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("It works with %d astronauts aboard, and %.0f of the station's power.", spec.crew_needed,
                              static_cast<double>(spec.power_draw));
        ImGui::SameLine();
        ImGui::TextUnformatted(on ? "100%" : "0%");
    }

    // ── Money: does it pay? ── the building card's table, for next month.
    ImGui::TableSetColumnIndex(1);
    const float in   = buy * sep.factory_input_lot * runs;
    const float out  = sell * sep.factory_output_lot * runs;
    const float net  = out - in - upkeep;
    const float each = sell * sep.factory_output_lot - buy * sep.factory_input_lot - ait->second.upkeep;
    const float cell_y  = ImGui::GetStyle().CellPadding.y;
    const float table_h = std::max((em + 2.0f * cell_y) * 5.0f, std::floor(ImGui::GetContentRegionAvail().y - cell_y - 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    const bool open = ImGui::BeginTable("##factory_money", 4, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings
                                                                  | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                        {0.0f, table_h});
    ImGui::PopStyleColor();
    if (open)
    {
        ImGui::TableSetupScrollFreeze(0, 3); // heads, Net / building, Net
        ImGui::TableSetupColumn("Good", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Qty", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Price", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Total", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int ci = 0; ci < 4; ++ci)
        {
            ImGui::TableSetColumnIndex(ci);
            ImGui::TextDisabled("%s", ImGui::TableGetColumnName(ci));
        }
        const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 mute  = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const auto right = [](const std::string& t, ImU32 c) {
            const float slack = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(t.c_str()).x;
            if (slack > 0.0f)
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + slack);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c), "%s", t.c_str());
        };
        const auto cost = [](float v) {
            if (std::fabs(v) >= 10.0f)
                return std::string(fmt::credits(v));
            char t[32];
            std::snprintf(t, sizeof t, "Cr %.2f", static_cast<double>(v));
            return std::string(t);
        };
        const auto label_row = [&](const char* label, const std::string& fig, ImU32 c) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextDisabled("%s", label);
            const bool over = ImGui::IsItemHovered();
            ImGui::TableSetColumnIndex(3);
            right(fig, c);
            return over || ImGui::IsItemHovered();
        };
        const float per = net / static_cast<float>(count);
        const bool  hov = label_row("Net / building", fmt::rate(per, "mo"), ui::value_colour(static_cast<double>(per)));
        if (label_row("Net", fmt::rate(net, "mo"), ui::value_colour(static_cast<double>(net))) || hov)
            ImGui::SetTooltip("Next month, at today's prices, for the %d factor%s here.\nOne running factory nets %s.\n"
                              "It runs whenever it can buy silicon, at a loss too.",
                              count, count == 1 ? "y" : "ies", fmt::rate(each, "mo").c_str());
        const auto good_row = [&](resource_type g, float q, float unit, bool input, entity_id market) {
            char t[48];
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(g));
            ImGui::TableSetColumnIndex(0);
            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            const bool pressed = ImGui::Selectable("##good_row", false,
                ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap, {0.0f, em});
            const bool hovered = ImGui::IsItemHovered();
            ImGui::SetCursorScreenPos(c0);
            icons::item(ImGui::GetWindowDrawList(), {c0.x + em * 0.5f, c0.y + em * 0.5f}, em * 0.5f, g);
            ImGui::Dummy({em, em});
            ImGui::SameLine();
            fit_text(text_box::table_cell, "selection.station.factory.good", presentation_of(g).name,
                     std::max(ui::px(16.0f), ImGui::GetContentRegionAvail().x));
            ImGui::TableSetColumnIndex(1);
            std::snprintf(t, sizeof t, "%.1f", static_cast<double>(q));
            right(t, mute);
            ImGui::TableSetColumnIndex(2);
            std::snprintf(t, sizeof t, "%.2f", static_cast<double>(unit));
            right(t, mute);
            ImGui::TableSetColumnIndex(3);
            right(cost(input && q > 0.0f ? -q * unit : q * unit), plain);
            if (hovered)
            {
                ImGui::BeginTooltip();
                ImGui::TextDisabled("%s, %s next month", input ? "Input" : "Output", input ? "bought" : "sold");
                draw_market_good_row_card(w, market, g, nullptr);
                ImGui::TextDisabled("Press to open the Market ledger at this good.");
                ImGui::EndTooltip();
            }
            if (pressed)
                open_market_ledger_at_good(ui, market, g);
            ImGui::PopID();
        };
        good_row(resource_type::orbital_crystals, sep.factory_output_lot * runs, sell, false, st.node.body);
        good_row(resource_type::silicon, sep.factory_input_lot * runs, buy, true, from_id);
        label_row("Maintenance", cost(-upkeep), plain);
        ImGui::EndTable();
    }
    ImGui::EndTable();
}

/// The Dock's month. The orbital market it trades on is the Market ledger's to show.
void draw_station_dock(const world& w, const space_station& st)
{
    const float limit = station_dock_limit(st.level);
    if (station_dock_working(w, st.id))
        ImGui::Text("Dock: %.0f of %.0f weight this month", static_cast<double>(limit - station_dock_left(w, st.id)),
                    static_cast<double>(limit));
    else
        ImGui::TextDisabled("No working Dock: rockets cannot stop here.");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "The most cargo rockets may bring through here in a month, stopping or trading.\n"
                                "A larger station passes more: 40, then 120, then 240.\n"
                                "Prices are in the Market ledger, under this body's Orbital market.");
}

/// Centre column: the budgets, the node, the upkeep, Upgrade with its quote.
void draw_station_budgets(const world& w, const recipe_registry& reg, entity_id nation, const space_station& st,
                          const station_budget& b, bool levers, space_ledger_state& m)
{
    const space_asset_params sp = seam_params(reg);
    m.budget.drawn        = true;
    m.budget.power_supply = b.power_supply;
    m.budget.power_draw   = b.power_draw;
    m.budget.crew_room    = b.crew_room;
    m.budget.life_support = b.life_support;
    m.budget.crew_aboard  = b.crew_aboard;
    m.budget.crew_needed  = b.crew_needed;
    m.budget.working      = static_cast<int>(b.working.size());
    m.budget.stopped      = static_cast<int>(b.stopped.size());
    m.budget.idle_edge    = static_cast<int>(b.idle_edge.size());

    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Station  %dx%d", st.width(), st.height());
    draw_owner_line(w, st.owner);
    ImGui::Text("Node: %s", orbital_node_display_name(w, st.node).c_str());
    ImGui::Separator();
    char power_tip[96];
    std::snprintf(power_tip, sizeof(power_tip), "Power supplied / drawn. Solar power here is %.0f%% of the home world's.",
                  100.0 * static_cast<double>(b.solar_factor));
    draw_budget_cell(icons::stat_glyph::power, "Power", b.power_supply, b.power_draw, false, false, power_tip);
    draw_budget_cell(icons::stat_glyph::crew_room, "Crew room", b.crew_room, b.crew_aboard, true, true, "Crew room / crew aboard.");
    draw_budget_cell(icons::stat_glyph::life_support, "Life support", b.life_support, b.crew_aboard, true, false, "Life support / crew aboard.");
    draw_budget_cell(icons::stat_glyph::crew, "Crew", b.crew_aboard, b.crew_needed, true, true, "Crew aboard / crew the working modules need.");
    if (!b.stopped.empty())
    {
        std::string why;
        for (const entity_id a : b.stopped) // the first is enough to act on: fixing it re-reads the rest
            if (why.empty())
                if (const auto it = w.space_assets.find(a); it != w.space_assets.end())
                    why = module_shortage(reg.stations(), b, it->second.module);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::station_stopped));
        ImGui::TextWrapped("%d module%s stopped. %s", static_cast<int>(b.stopped.size()),
                           b.stopped.size() == 1 ? "" : "s", why.c_str());
        ImGui::PopStyleColor();
    }
    if (!b.core_in_place)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::station_idle),
                           "The core is in transit: nothing works until it arrives.");

    // The upkeep: the sum of its parts, each an asset paying its own.
    double upkeep = 0.0;
    for (const auto& [aid, a] : w.space_assets)
        if (a.station == st.id && a.state != space_asset_state::lost)
            upkeep += static_cast<double>(a.upkeep);
    ImGui::Text("Upkeep: %s/mo", fmt::credits(upkeep).c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The core and every module, paid monthly from the treasury.");

    // Upgrade: grows the grid one ring, quoted like any launch.
    ImGui::Separator();
    if (st.level >= k_station_max_level)
        ImGui::TextDisabled("The grid is at its largest (%dx%d).", st.width(), st.height());
    else if (levers)
    {
        const std::string_view key = st.level == 0 ? space_keys::grid_7x5 : space_keys::grid_9x7;
        const space_launch_quote q = quote_space_launch(w, sp, nation, space_asset_class::station_module, st.node);
        const pad_boost boost = home_pad_boost(w, sp, nation);
        std::string why;
        if (!nation_has_mechanic(w, nation, key))
            why = st.level == 0 ? "Research Cargo Rockets first." : "Research Transfer Network first.";
        else if (q.result == space_launch_result::rejected_boost)
            why = boost_refusal(boost, q.boost); // BL-1788
        else if (q.result != space_launch_result::launched)
            why = launch_refusal(q.result);
        char label[48];
        std::snprintf(label, sizeof(label), "Upgrade to %dx%d", station_grid_width(st.level + 1),
                      station_grid_height(st.level + 1));
        if (press(label, why.empty(), why, m.upgrade_press))
        {
            space_command c;
            c.nation  = nation;
            c.verb    = static_cast<uint8_t>(space_verb::upgrade_station);
            c.subject = st.id;
            m.pending.push_back(c);
        }
        const std::string truss = "a truss launch, " + launch_price(q);
        same_line_if_text_fits(truss.c_str());
        ImGui::TextDisabled("%s", truss.c_str());
        ImGui::TextDisabled("Its Dock would pass %.0f weight a month.", static_cast<double>(station_dock_limit(st.level + 1)));
        draw_boost_need(boost, q); // BL-1788
    }
    if (levers && !m.message.empty() && !is_pad_message(m.message))
        ImGui::TextWrapped("%s", m.message.c_str());
}

/// Right column: the Dock's month with no slot picked, else what the slot offers; then every module research has
/// unlocked, one row each with its power, crew, life support and room, and its
/// boost and credit quote. A module press fits it into the picked empty slot.
void draw_station_modules(const world& w, const recipe_registry& reg, entity_id nation, const space_station& st,
                          space_ledger_state& m)
{
    const station_params&    stp = reg.stations();
    const space_asset_params sp  = seam_params(reg);
    const entity_id picked = m.slot >= 0 ? st.slots[static_cast<std::size_t>(m.slot)] : null_entity;
    const bool pick_empty  = m.slot >= 0 && picked == null_entity;
    const bool edge        = m.slot >= 0 && station_slot_on_edge(st.level, m.slot);

    // The picked slot: an empty one takes a module below; a filled one offers Remove or Move.
    if (m.slot < 0)
    {
        ImGui::TextDisabled("Press a slot to fit, remove or move.");
        draw_station_dock(w, st);
    }
    else if (pick_empty)
        ImGui::Text("Slot %d%s: choose a module", m.slot, edge ? " (edge)" : "");
    else if (m.slot != st.centre())
    {
        int kind = -1;
        if (const auto ait = w.space_assets.find(picked); ait != w.space_assets.end())
            kind = ait->second.module;
        ImGui::Text("%s", module_name(kind));
        if (kind >= 0 && kind < static_cast<int>(station_fittable_kind_count) && ImGui::IsItemHovered() && ImGui::BeginTooltip())
        {
            draw_module_tip(reg, kind, {});
            ImGui::EndTooltip();
        }
        ImGui::SameLine();
        if (press("Remove##slot", true, "Frees the slot; nothing is refunded.", m.remove_press))
        {
            space_command c;
            c.nation  = nation;
            c.verb    = static_cast<uint8_t>(space_verb::remove_module);
            c.subject = st.id;
            c.slot    = m.slot;
            m.pending.push_back(c);
            m.moving = false;
        }
        ImGui::SameLine();
        // Move is a toggle: armed, the next empty slot pressed takes the module.
        const char* mv = m.moving ? "Moving - press an empty slot##mv" : "Move##mv";
        if (press(mv, true, "A launch-free refit: it works again 90 days later.", m.move_press))
            m.moving = !m.moving;
    }

    // One launch price for every module kind (the payload class is the same).
    const int pool = w.nations.count(nation) ? w.nations.at(nation).astronauts : 0;
    const space_launch_quote q = quote_space_launch(w, sp, nation, space_asset_class::station_module, st.node);
    const pad_boost boost = home_pad_boost(w, sp, nation);
    draw_boost_need(boost, q); // BL-1788
    ImGui::Text("Astronauts %d ready", pool);
    ImGui::PushTextWrapPos(-1.0f); // the figures size their own columns
    if (ImGui::BeginTable("##space_modules", 7, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("Module", ImGuiTableColumnFlags_WidthStretch);
        // Headed by glyphs, drawn over the header row below.
        ImGui::TableSetupColumn("Power", ImGuiTableColumnFlags_NoHeaderLabel);
        ImGui::TableSetupColumn("Crew", ImGuiTableColumnFlags_NoHeaderLabel);
        ImGui::TableSetupColumn("Life support", ImGuiTableColumnFlags_NoHeaderLabel);
        ImGui::TableSetupColumn("Crew room", ImGuiTableColumnFlags_NoHeaderLabel);
        ImGui::TableSetupColumn("Boost", ImGuiTableColumnFlags_NoHeaderLabel);
        ImGui::TableSetupColumn("Cost");
        chrome::headers_row(); // BL-1781: the framed header row
        glyph_header(1, icons::stat_glyph::power, "Power: supplied (+) or drawn (-).");
        glyph_header(2, icons::stat_glyph::crew, "Crew: the astronauts it takes at launch.");
        glyph_header(3, icons::stat_glyph::life_support, "Life support: how many more crew it keeps alive.");
        glyph_header(4, icons::stat_glyph::crew_room, "Crew room: how many more crew it houses.");
        glyph_header(5, icons::stat_glyph::boost, "Boost: what launching it uses.");
        for (int k = 0; k < static_cast<int>(station_fittable_kind_count); ++k)
        {
            if (!module_offered(k))
                continue;
            if (!nation_has_mechanic(w, nation, module_key(k)))
                continue; // the list is what research has unlocked
            const station_module_spec& spec = stp.modules[static_cast<std::size_t>(k)];
            std::string why;
            if (!pick_empty)
                why = "Press an empty slot first.";
            else if (spec.edge_only && !edge)
                why = "Needs an edge slot.";
            else if (spec.crew_needed > pool)
                why = station_refusal(station_result::rejected_no_crew);
            else if (q.result == space_launch_result::rejected_boost)
                why = boost_refusal(boost, q.boost);
            else if (q.result != space_launch_result::launched)
                why = launch_refusal(q.result);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            char label[64];
            std::snprintf(label, sizeof(label), "%s%s##fit%d", module_name(k), spec.edge_only ? " (edge)" : "", k);
            space_ledger_state::drawn_press p;
            p.id = k;
            const bool fit = press(label, why.empty(), why, p, false);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && ImGui::BeginTooltip())
            {
                draw_module_tip(reg, k, why);
                ImGui::EndTooltip();
            }
            if (fit)
            {
                space_command c;
                c.nation  = nation;
                c.verb    = static_cast<uint8_t>(space_verb::fit_module);
                c.subject = st.id;
                c.slot    = m.slot;
                c.module  = static_cast<uint8_t>(k);
                m.pending.push_back(c);
            }
            m.module_presses.push_back(p);
            ImGui::TableNextColumn();
            const float pw = spec.power_supply > 0.0f ? spec.power_supply : -spec.power_draw;
            ImGui::TextDisabled("%+.0f", static_cast<double>(pw));
            ImGui::TableNextColumn();
            if (spec.crew_needed > pool)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%d", spec.crew_needed);
            else
                ImGui::TextDisabled("%d", spec.crew_needed);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Astronauts it takes from the pool at launch.");
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", spec.life_support);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%d", spec.crew_room);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%.1f", static_cast<double>(q.boost));
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", launch_price(q).c_str());
        }
        ImGui::EndTable();
    }
    ImGui::PopTextWrapPos();
    if (m.module_presses.empty())
        ImGui::TextDisabled("No module is researched yet.");
}

/// The three columns as one table, each column a child the band's height.
template <typename Left, typename Centre, typename Right>
void draw_element_columns(space_ledger_state& m, Left&& left, Centre&& centre, Right&& right)
{
    if (!ImGui::BeginTable("##station_element", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings
                                                   | ImGuiTableFlags_BordersInnerV))
        return;
    ImGui::TableSetupColumn("grid", ImGuiTableColumnFlags_WidthStretch, 0.32f);
    ImGui::TableSetupColumn("budgets", ImGuiTableColumnFlags_WidthStretch, 0.28f);
    ImGui::TableSetupColumn("modules", ImGuiTableColumnFlags_WidthStretch, 0.40f);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    {
        element_column c("##stn_left", m.col_top[0], m.col_bottom[0]);
        if (c.open) left();
    }
    ImGui::TableSetColumnIndex(1);
    {
        element_column c("##stn_centre", m.col_top[1], m.col_bottom[1]);
        if (c.open) centre();
    }
    ImGui::TableSetColumnIndex(2);
    {
        element_column c("##stn_right", m.col_top[2], m.col_bottom[2]);
        if (c.open) right();
    }
    ImGui::EndTable();
}

/// The element with a factory picked: the grid, then the factory's card over the other two columns.
template <typename Left, typename Card>
void draw_element_with_card(space_ledger_state& m, Left&& left, Card&& card)
{
    if (!ImGui::BeginTable("##station_element_card", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings
                                                        | ImGuiTableFlags_BordersInnerV))
        return;
    ImGui::TableSetupColumn("grid", ImGuiTableColumnFlags_WidthStretch, 0.32f);
    ImGui::TableSetupColumn("card", ImGuiTableColumnFlags_WidthStretch, 0.68f);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    {
        element_column c("##stn_left", m.col_top[0], m.col_bottom[0]);
        if (c.open) left();
    }
    ImGui::TableSetColumnIndex(1);
    {
        element_column c("##stn_card", m.col_top[1], m.col_bottom[1]);
        if (c.open) card();
    }
    ImGui::EndTable();
}

// ── Stations: the inventory ─────────────────────────────────────────────────

/// One row per station the player holds; a row SELECTS the station, and the
/// Selection element manages it (ledgers/space.md § The Stations view selects).
void draw_stations(const world& w, entity_id nation, ui_state& s)
{
    space_ledger_state& m = s.space;
    const std::vector<entity_id> mine = player_stations(w, nation);
    if (mine.empty())
    {
        ImGui::TextDisabled("No stations. Launch a station core from the Launch view.");
        return;
    }
    ImGui::TextDisabled("Press a station to manage it in the Selection band.");
    for (const entity_id id : mine)
    {
        const space_station& st = w.stations.at(id);
        int modules = 0;
        for (std::size_t i = 0; i < st.slots.size(); ++i)
            if (static_cast<int>(i) != st.centre() && st.slots[i] != null_entity)
                ++modules;
        char label[192];
        std::snprintf(label, sizeof(label), "Station - %s (%dx%d, %d module%s)##stn%u",
                      orbital_node_display_name(w, st.node).c_str(), st.width(), st.height(), modules,
                      modules == 1 ? "" : "s", static_cast<unsigned>(id));
        // A selector, like every row that selects (the Selection element is exempt
        // from the toggle rule): re-pressing the selected row keeps it selected.
        if (wrapped_selectable(label, s.selected_entity == id))
        {
            s.clear_convoy_selection();
            s.clear_front_selection();
            s.clear_lens_region_selection();
            s.selected_entity = id;
        }
        space_ledger_state::drawn_press p;
        centre_of_last_item(p.x, p.y);
        p.enabled = true;
        p.id = static_cast<int>(id);
        m.station_rows.push_back(p);
    }
}

// ── Crew ────────────────────────────────────────────────────────────────────

void draw_crew(const world& w, const recipe_registry& reg, entity_id nation, space_ledger_state& m)
{
    const station_params& stp = reg.stations();
    const auto nit = w.nations.find(nation);
    m.crew.drawn = true;
    m.crew.pool  = nit != w.nations.end() ? nit->second.astronauts : 0;
    m.crew.cap   = astronaut_cap(w, stp, nation);
    int centres = 0;
    if (nit != w.nations.end())
        for (const entity_id bid : nit->second.state_assets)
            if (const auto bit = w.buildings.find(bid);
                bit != w.buildings.end() && bit->second.type == building_type::astronaut_training_centre)
                ++centres;
    m.crew.centres = centres;
    m.crew.running = stp.astronaut_cap_per_centre > 0 ? m.crew.cap / stp.astronaut_cap_per_centre : 0;
    m.crew.rate    = m.crew.pool >= m.crew.cap ? 0 : m.crew.running * std::max(0, stp.astronauts_per_centre);

    ImGui::Text("Astronauts: %d", m.crew.pool);
    ImGui::TextDisabled("Pool cap %d (%d per running centre)", m.crew.cap, stp.astronaut_cap_per_centre);
    ImGui::Text("Training centres: %d (%d running)", m.crew.centres, m.crew.running);
    if (m.crew.running > 0 && m.crew.rate == 0)
        ImGui::TextDisabled("Trained every three months: 0 - the pool is at its cap");
    else
        ImGui::TextDisabled("Trained every three months: %d", m.crew.rate);
    if (m.crew.centres == 0)
        ImGui::TextDisabled("Build an Astronaut Training Centre to train crew.");

    // What each launch takes, so the pool can be read against it.
    ImGui::Separator();
    chrome::label("Needed to launch");
    if (ImGui::BeginTable("##crew_needs", 2, ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("crew");
        const auto row = [&](const char* what, int need) {
            if (need <= 0)
                return;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(what);
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(need > m.crew.pool ? palette::negative
                                                                                                   : palette::neutral));
            ImGui::Text("%d", need);
            ImGui::PopStyleColor();
        };
        row("Station core", class_crew(stp, space_asset_class::station_core));
        for (int k = 0; k < static_cast<int>(station_fittable_kind_count); ++k)
        {
            if (!module_offered(k))
                continue;
            char what[64];
            std::snprintf(what, sizeof what, "%s module", module_name(k));
            row(what, stp.modules[static_cast<std::size_t>(k)].crew_needed);
        }
        for (std::size_t h = 0; h < space_hull_count; ++h)
            if (!space_hull_retired(static_cast<space_hull>(h)))
                row(space_hull_table()[h].name, space_hull_table()[h].crew);
        ImGui::EndTable();
    }

    // Need against supply: crew aboard every station against what its working set needs.
    ImGui::Separator();
    chrome::label("Where they are"); // BL-1781: a field label
    int needed = 0, aboard = 0;
    for (const entity_id id : player_stations(w, nation))
    {
        const station_budget b = evaluate_station_budget(w, stp, id, w.current_econ_tick);
        needed += b.crew_needed;
        aboard += b.crew_aboard;
        const bool short_ = b.crew_aboard < b.crew_needed;
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(short_ ? palette::negative : palette::neutral));
        ImGui::TextWrapped("Station - %s: %d aboard, %d needed",
                           orbital_node_display_name(w, w.stations.at(id).node).c_str(), b.crew_aboard,
                           b.crew_needed);
        ImGui::PopStyleColor();
    }
    m.crew.needed = needed;
    m.crew.aboard = aboard;
    ImGui::TextWrapped("In space: %d aboard, %d needed; %d on the ground", aboard, needed, m.crew.pool);
}

/// BL-1836 (prospecting body map; ledgers/space.md § The Prospecting view): the chosen
/// body's flat map, built from the province partition and the nation's prospected
/// set. A UI-side cache of a pure read: rebuilt when the body, its province total or
/// its prospected count changes (the prospected set only grows, so the count keys it).
struct prospect_map_cache
{
    entity_id body = null_entity;
    entity_id nation = null_entity;
    int prospected = -1, total = -1;
    int gw = 0, gh = 0;
    std::vector<ImU32>    colour; ///< Per cell, raster order: the terrain colour where prospected, 0 elsewhere.
    std::vector<uint32_t> pid;    ///< Per cell: the province, 0 for none.
    /// Province borders touching prospected ground, in cell units: (x0, y0, x1, y1).
    std::vector<ImVec4>   borders;
    int drawn_prospected = 0, drawn_total = 0;
};

const prospect_map_cache& prospect_map_for(const world& w, entity_id nation, entity_id body,
                                           const survey_province_tally& pt)
{
    static prospect_map_cache c;
    if (c.body == body && c.nation == nation && c.prospected == pt.prospected && c.total == pt.total)
        return c;
    c = prospect_map_cache{};
    c.body = body;
    c.nation = nation;
    c.prospected = pt.prospected;
    c.total = pt.total;
    const auto bit = w.bodies.find(body);
    if (bit == w.bodies.end() || bit->second.grid_width <= 0 || bit->second.grid_height <= 0)
        return c;
    c.gw = bit->second.grid_width;
    c.gh = bit->second.grid_height;
    const std::size_t cells = static_cast<std::size_t>(c.gw) * static_cast<std::size_t>(c.gh);
    c.colour.assign(cells, 0u);
    c.pid.assign(cells, 0u);
    for (const province& pr : w.provinces.provinces)
    {
        if (pr.body != body)
            continue;
        ++c.drawn_total;
        const bool known = survey_province_prospected(w, nation, body, pr.id);
        if (known)
            ++c.drawn_prospected;
        for (const entity_id t : pr.tiles)
        {
            const auto tit = w.tiles.find(t);
            if (tit == w.tiles.end())
                continue;
            const tile_component& tc = tit->second;
            if (tc.grid_x < 0 || tc.grid_y < 0 || tc.grid_x >= c.gw || tc.grid_y >= c.gh)
                continue;
            const std::size_t i = static_cast<std::size_t>(tc.grid_y) * c.gw + tc.grid_x;
            c.pid[i] = pr.id;
            if (known)
                c.colour[i] = terrain_colour(tc.substrate, tc.cover, tc.cover_density);
        }
    }
    for (int y = 0; y < c.gh; ++y)
        for (int x = 0; x < c.gw; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * c.gw + x;
            if (x + 1 < c.gw)
            {
                const std::size_t j = i + 1;
                if (c.pid[i] != c.pid[j] && (c.colour[i] != 0u || c.colour[j] != 0u))
                    c.borders.push_back({static_cast<float>(x + 1), static_cast<float>(y),
                                         static_cast<float>(x + 1), static_cast<float>(y + 1)});
            }
            if (y + 1 < c.gh)
            {
                const std::size_t j = i + static_cast<std::size_t>(c.gw);
                if (c.pid[i] != c.pid[j] && (c.colour[i] != 0u || c.colour[j] != 0u))
                    c.borders.push_back({static_cast<float>(x), static_cast<float>(y + 1),
                                         static_cast<float>(x + 1), static_cast<float>(y + 1)});
            }
        }
    return c;
}

/// Draw the chosen body's map at the cursor, fit to the column width and keeping
/// the body's aspect; a press opens the body's surface (a door, not a toggle).
void draw_prospect_map(const world& w, ui_state& s, entity_id body, const std::string& body_name,
                       const prospect_map_cache& c)
{
    space_ledger_state& m = s.space;
    if (c.gw <= 0 || c.gh <= 0)
        return;
    const float avail = std::max(ImGui::GetContentRegionAvail().x, ui::px(60.0f));
    float mw = avail;
    float mh = mw * static_cast<float>(c.gh) / static_cast<float>(c.gw);
    const float cap = ui::px(260.0f);
    if (mh > cap)
    {
        mw *= cap / mh;
        mh = cap;
    }
    const ImVec2 cur = ImGui::GetCursorScreenPos();
    const ImVec2 o{std::floor(cur.x + (avail - mw) * 0.5f), std::floor(cur.y)};
    ImGui::SetCursorScreenPos(o);
    const bool pressed = ImGui::InvisibleButton("##prospect_map", {mw, mh});
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cw = mw / static_cast<float>(c.gw);
    const float ch = mh / static_cast<float>(c.gh);
    // Unprospected ground stays dark: only the body's extent reads.
    dl->AddRectFilled(o, {o.x + mw, o.y + mh}, style::bezel_lo);
    for (int y = 0; y < c.gh; ++y)
    {
        int x = 0;
        while (x < c.gw)
        {
            const ImU32 col = c.colour[static_cast<std::size_t>(y) * c.gw + x];
            int end = x + 1;
            while (end < c.gw && c.colour[static_cast<std::size_t>(y) * c.gw + end] == col)
                ++end;
            if (col != 0u)
                dl->AddRectFilled({o.x + x * cw, o.y + y * ch}, {o.x + end * cw, o.y + (y + 1) * ch}, col);
            x = end;
        }
    }
    // Borders soft enough that a small body's many provinces still read as ground.
    const ImU32 border = IM_COL32(10, 10, 14, 130);
    for (const ImVec4& b : c.borders)
        dl->AddLine({o.x + b.x * cw, o.y + b.y * ch}, {o.x + b.z * cw, o.y + b.w * ch}, border, 1.0f);
    dl->AddRect(o, {o.x + mw, o.y + mh}, style::rule);
    if (c.drawn_prospected == 0)
    {
        // An empty map says why it is empty, rather than reading as a failed draw.
        const char* note = "Nothing prospected yet";
        const ImVec2 ts = ImGui::CalcTextSize(note);
        dl->AddText({o.x + (mw - ts.x) * 0.5f, o.y + (mh - ts.y) * 0.5f}, style::faint, note);
    }
    m.prospect_map_drawn = true;
    m.prospect_map_prospected = c.drawn_prospected;
    m.prospect_map_provinces = c.drawn_total;
    if (hovered)
    {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const int cx = std::clamp(static_cast<int>((mp.x - o.x) / cw), 0, c.gw - 1);
        const int cy = std::clamp(static_cast<int>((mp.y - o.y) / ch), 0, c.gh - 1);
        const std::size_t i = static_cast<std::size_t>(cy) * c.gw + cx;
        if (c.colour[i] != 0u && c.pid[i] != 0u)
            ImGui::SetTooltip("%s\nPress to open %s's surface.",
                              province_display_name(w, c.pid[i]).c_str(), body_name.c_str());
        else
            ImGui::SetTooltip("Not prospected.\nPress to open %s's surface.", body_name.c_str());
    }
    if (pressed)
        focus_on_surface(w, s, body);
}

/// BL-1798 (prospecting rework) and BL-1836 (prospecting body map; ledgers/space.md,
/// the Prospecting view; DISCOVERY.md § Mapping, then prospecting): "What have I
/// prospected, and where can I found a base?" A combo of every body prospecting
/// applies to, mapped or not (Ben, 2026-12-05), ascending body id - a SELECTOR, exempt from the
/// toggle rule - then the chosen body's flat map, its prospected provinces in their
/// terrain colours and the rest dark, and under it the body's lines: provinces
/// prospected of the total, the regions mapped, the goods its prospected provinces
/// hold, what prospects there now, and how many candidate sites a base could take
/// (offworld_base_candidates). A press on the map opens that body's surface canvas.
void draw_prospecting(const world& w, entity_id nation, ui_state& s)
{
    space_ledger_state& m = s.space;
    // Every body offered, with its read (the combo labels print the counts).
    struct body_read
    {
        survey_province_tally pt;
        body_survey_knowledge k; // a copy: an unmapped body has no stored entry
        int rovers = 0, satellites = 0, rate = 0;
    };
    std::vector<body_read> reads;
    const space_effects_params sep{};
    const int per_prospector = std::max(0, sep.prospect_provinces_per_month);
    const int per_sat = std::max(0, sep.prospect_per_survey_satellite);
    // Every body prospecting applies to (survey_knowledge_applies: not the home world,
    // not the star, a surface), mapped or not, ascending body id (Ben, 2026-12-05).
    std::vector<entity_id> offered;
    for (const auto& [id, b] : w.bodies)
        if (survey_knowledge_applies(w, id))
            offered.push_back(id);
    std::sort(offered.begin(), offered.end());
    for (const entity_id body : offered)
    {
        const auto bit = w.bodies.find(body);
        body_read br;
        br.pt = survey_province_counts(w, nation, body);
        if (const body_survey_knowledge* stored = survey_knowledge_of(w, nation, body))
            br.k = *stored;
        else
            br.k.regions_total = survey_region_count(bit->second.grid_width, bit->second.grid_height);
        const body_survey_knowledge& k = br.k;
        // What prospects there now: the nation's active rovers - the
        // prospectors run_space_effects walks (space_effects.cpp, step 6).
        // BL-1815 / BL-1820: the count and the rate are the rule's own read
        // (space_prospect_rate: prospectors plus the body's satellites, a month),
        // never a number written into the row.
        const space_prospect_rate_info pri = space_prospect_rate(w, nation, body, sep);
        br.rovers = pri.rovers;
        br.satellites = pri.satellites;
        br.rate = pri.rate;

        space_ledger_state::drawn_prospect row;
        row.body       = body;
        row.body_name  = bit->second.name;
        row.prospected = br.pt.prospected;
        row.provinces  = br.pt.total;
        row.mapped     = k.regions_mapped;
        row.regions    = k.regions_total;
        row.rovers     = br.rovers;
        row.rate       = br.rate;
        m.prospect_rows.push_back(std::move(row));
        reads.push_back(br);
    }
    if (m.prospect_rows.empty())
    {
        ImGui::TextDisabled("No body off the home world has ground to prospect.");
        return;
    }

    // The chosen body: the last choice while the combo still offers it, else the first
    // body with mapped ground, else the first.
    std::size_t ci = 0;
    bool kept = false;
    for (std::size_t i = 0; i < m.prospect_rows.size(); ++i)
        if (m.prospect_rows[i].body == m.prospect_body)
        { ci = i; kept = true; }
    if (!kept)
        for (std::size_t i = 0; i < m.prospect_rows.size(); ++i)
            if (m.prospect_rows[i].mapped > 0)
            { ci = i; break; }
    m.prospect_body = m.prospect_rows[ci].body;

    ImGui::SetNextItemWidth(-1.0f);
    const bool combo_open = ImGui::BeginCombo("##prospect_body", m.prospect_rows[ci].body_name.c_str());
    centre_of_last_item(m.prospect_combo_x, m.prospect_combo_y);
    if (ImGui::IsItemHovered() && !combo_open)
        ImGui::SetTooltip("Choose a body to see what is prospected there.");
    if (combo_open)
    {
        for (std::size_t i = 0; i < m.prospect_rows.size(); ++i)
        {
            auto& r = m.prospect_rows[i];
            char label[160];
            if (r.provinces > 0)
                std::snprintf(label, sizeof label, "%s - %d of %d provinces prospected##prospect_%u",
                              r.body_name.c_str(), r.prospected, r.provinces, static_cast<unsigned>(r.body));
            else
                std::snprintf(label, sizeof label, "%s - nothing prospected yet##prospect_%u",
                              r.body_name.c_str(), static_cast<unsigned>(r.body));
            if (ImGui::Selectable(label, i == ci))
                m.prospect_body = r.body; // a selector: the lit row stays lit
            centre_of_last_item(r.x, r.y);
        }
        ImGui::EndCombo();
    }
    // A pick this frame draws from the next; the read below follows the one drawn.
    space_ledger_state::drawn_prospect& row = m.prospect_rows[ci];
    const body_read& br = reads[ci];
    row.chosen = true;
    const entity_id body = row.body;
    const survey_province_tally& pt = br.pt;
    const body_survey_knowledge& k = br.k;

    ImGui::Spacing();
    draw_prospect_map(w, s, body, row.body_name, prospect_map_for(w, nation, body, pt));
    ImGui::Spacing();

    // The goods the prospected provinces hold, in resource order.
    std::vector<bool> found(resource_count, false);
    for (const uint32_t pid : k.provinces)
        if (const province* pr = w.provinces.find(pid); pr != nullptr && pr->body == body)
            for (const entity_id t : pr->tiles)
                if (const auto tit = w.tiles.find(t); tit != w.tiles.end())
                    for (std::size_t r = 0; r < resource_count; ++r)
                        if (tit->second.resource_deposit[r] > 0.0f)
                            found[r] = true;
    std::string goods;
    for (std::size_t r = 0; r < resource_count; ++r)
        if (found[r])
            goods += std::string(goods.empty() ? "" : ", ") + presentation_of(static_cast<resource_type>(r)).name;
    const int rovers = br.rovers;
    const int rate = br.rate;
    const int sites = static_cast<int>(offworld_base_candidates(w, nation, body).size());
    row.goods = goods;
    row.sites = sites;

    if (pt.total > 0)
        ImGui::Text("%d of %d provinces prospected", pt.prospected, pt.total);
    else
        ImGui::Text("Nothing prospected yet");
    ImGui::TextDisabled("Mapped %d / %d regions from orbit", k.regions_mapped, k.regions_total);
    ImGui::TextWrapped("Found: %s", goods.empty() ? (pt.prospected > 0 ? "no deposits" : "-") : goods.c_str());
    // BL-1815 (ledgers/space.md § Prospecting: how, and who): who prospects here and
    // at what rate; with none, what to send and where it comes from.
    const bool done = pt.total > 0 && pt.prospected >= pt.total;
    if (done)
        row.state_text = "Every province prospected.";
    else
    {
        if (rovers > 0)
        {
            char who[200];
            const std::string sats = br.satellites > 0 && per_sat > 0
                ? std::string(", ") + std::to_string(br.satellites)
                      + (br.satellites == 1 ? " satellite" : " satellites")
                : std::string();
            std::snprintf(who, sizeof who, "Prospecting: %s%s - %d province%s a month",
                          (std::to_string(rovers) + (rovers == 1 ? " rover" : " rovers")).c_str(),
                          sats.c_str(), rate, rate == 1 ? "" : "s");
            row.state_text = who;
        }
        else
        {
            row.state_text = "Nothing prospects here.";
            row.action_text = "Send a rover: Launch view, class Rover, to this body's surface.";
        }
        if (pt.total > 0 && pt.prospected >= pt.mapped)
            row.wait_text = "Prospecting waits for mapping: a satellite at this body maps more.";
    }
    // Wrapped: the ledger is narrow, and the rate is the half of the line that matters.
    ImGui::PushStyleColor(ImGuiCol_Text, (done || rovers > 0)
        ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)
        : ImGui::ColorConvertU32ToFloat4(palette::station_idle));
    ImGui::TextWrapped("%s", row.state_text.c_str());
    ImGui::PopStyleColor();
    if (rovers > 0 && ImGui::IsItemHovered())
        ImGui::SetTooltip("Each active rover prospects %d province%s a month;\n"
                          "each satellite at this body adds %d a month while one is on the ground.\n"
                          "Each province is drawn at random from the mapped ground.",
                          per_prospector, per_prospector == 1 ? "" : "s", per_sat);
    if (!row.action_text.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", row.action_text.c_str());
        ImGui::PopStyleColor();
    }
    if (!row.wait_text.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", row.wait_text.c_str());
        ImGui::PopStyleColor();
    }
    if (sites > 0)
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::positive),
                           "%d province%s open to a base", sites, sites == 1 ? "" : "s");
    else
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("No fully prospected, unclaimed province yet.");
        ImGui::PopStyleColor();
    }
}

} // namespace

const char* lander_refusal_text(offworld_base_result r) { return base_refusal(r); }

std::string space_outcome_text(const space_command& c, const space_command_outcome& o)
{
    const char* what = verb_name(c.verb);
    switch (o.result)
    {
        case space_command_result::applied:
            if (static_cast<space_verb>(c.verb) == space_verb::apply_template)
                return std::string(what) + ": " + std::to_string(o.fitted) + " launched, "
                     + std::to_string(o.skipped) + " skipped.";
            if (static_cast<space_verb>(c.verb) == space_verb::raise_unit && o.unit_days > 0) // BL-1828
                return std::string(what) + ": under construction, joins in " + std::to_string(o.unit_days)
                     + " days.";
            return std::string(what) + ": done.";
        case space_command_result::rejected_not_owner:
            return std::string(what) + ": refused - not yours.";
        case space_command_result::rejected_unknown_nation:
            return std::string(what) + ": refused - you hold no nation.";
        case space_command_result::rejected_invalid:
            return std::string(what) + ": refused - not a valid order.";
        case space_command_result::rejected_refused:
            break;
    }
    const space_verb v = static_cast<space_verb>(c.verb);
    if (v == space_verb::launch && o.station != station_result::rejected_no_crew)
        return std::string(what) + ": refused - " + launch_refusal(o.launch);
    if (v == space_verb::move_satellite && o.satellite == satellite_order_result::rejected_fixed_orbit) // BL-1787
        return std::string(what) + ": refused - a satellite holds the orbit it was launched to.";
    if (v == space_verb::retask_satellite || v == space_verb::move_satellite)
        return std::string(what) + ": refused.";
    if (space_verb_is_unit(v) && o.unit != 0xFF) // BL-1800: a space-unit verb's own refusal
        return std::string(what) + ": refused - " + space_unit_refusal_text(o.unit);
    if (v == space_verb::found_base || v == space_verb::embark_colonists || v == space_verb::launch_lander)
        return std::string(what) + ": refused - " + base_refusal(o.base);
    if (v == space_verb::set_pad_arrivals)
        return std::string(what) + ": refused.";
    if (v == space_verb::set_boost_method)
        return std::string(what) + ": refused - its technology is not held.";
    if (v == space_verb::set_rocket_order || v == space_verb::clear_rocket_order)
    {
        const char* why = "";
        switch (static_cast<rocket_order_result>(o.rocket))
        {
            case rocket_order_result::rejected_invalid: why = " - that good or amount cannot fly"; break;
            case rocket_order_result::rejected_pad:     why = " - it needs your Launchpads on two bodies"; break;
            case rocket_order_result::rejected_limit:   why = " - you hold the most orders allowed"; break;
            case rocket_order_result::rejected_unknown: why = " - that order is gone"; break;
            default: break;
        }
        return std::string(what) + ": refused" + why + ".";
    }
    if (o.station == station_result::rejected_launch)
        return std::string(what) + ": refused - " + launch_refusal(o.launch);
    return std::string(what) + ": refused - " + station_refusal(o.station);
}

std::string space_refuel_fleet_text(const std::vector<std::pair<space_command, space_command_outcome>>& outcomes,
                                    int full)
{
    int filled = 0, refused = 0;
    std::string why; // the first refusal's reason, as space_outcome_text words it
    for (const auto& [c, o] : outcomes)
    {
        if (o.result == space_command_result::applied)
        {
            ++filled;
            continue;
        }
        ++refused;
        if (why.empty())
        {
            const std::string line = space_outcome_text(c, o);
            const std::string::size_type at = line.find("refused - ");
            why = at == std::string::npos ? std::string("refused.") : line.substr(at + 10);
        }
    }
    if (filled == 0 && refused == 0)
        return full == 1 ? "Refuel: tank full." : "Refuel: every tank is full.";
    std::string s = "Refuel: ";
    const auto plural = [](int n, const char* one, const char* many) {
        return std::to_string(n) + " " + (n == 1 ? one : many);
    };
    if (filled > 0)
        s += plural(filled, "ship", "ships") + " filled";
    if (refused > 0)
        s += std::string(filled > 0 ? "; " : "") + plural(refused, "ship", "ships") + " refused - "
           + (why.empty() || why.back() != '.' ? why : why.substr(0, why.size() - 1));
    if (full > 0)
        s += "; " + plural(full, "tank", "tanks") + " already full";
    return s + ".";
}

bool draw_station_selection(const world& w, const recipe_registry& reg, ui_state& ui)
{
    const entity_id   id = ui.selected_entity;
    const entity_id   me = viewing_nation(w);
    space_ledger_state& m = ui.space;
    const char* const k_hidden = "Not yours: its crew, stock and output are not shown.";

    if (const auto sit = w.stations.find(id); sit != w.stations.end())
    {
        const space_station& st = sit->second;
        if (m.station != id)
        {
            // A new station drops what was picked on the last one.
            m.station = id;
            m.slot    = -1;
            m.moving  = false;
        }
        if (m.slot >= static_cast<int>(st.slots.size()))
        {
            m.slot   = -1;
            m.moving = false;
        }
        m.element = id;
        const bool own = me != null_entity && st.owner == me;
        m.incognito = !own;
        if (!own)
        {
            // BL-1793 (rival station incognito): the same frame, the levers gone.
            m.slot   = -1;
            m.moving = false;
            draw_element_columns(
                m, [&] { draw_station_grid(w, nullptr, me, st, nullptr, false, m); },
                [&] {
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "Station  %dx%d", st.width(),
                                       st.height());
                    draw_owner_line(w, st.owner);
                    ImGui::Text("Node: %s", orbital_node_display_name(w, st.node).c_str());
                },
                [&] { ImGui::TextDisabled("%s", k_hidden); });
            return true;
        }
        const bool levers = !ui.spectating;
        if (!levers)
        {
            m.slot   = -1;
            m.moving = false;
        }
        const station_budget b = evaluate_station_budget(w, reg.stations(), st.id, w.current_econ_tick);
        const auto grid = [&] {
            if (levers)
            {
                draw_template_row(w, me, st, m);
                ImGui::Spacing();
            }
            draw_station_grid(w, &reg, me, st, &b, levers, m);
        };
        const entity_id picked = m.slot >= 0 && m.slot != st.centre() ? st.slots[static_cast<std::size_t>(m.slot)] : null_entity;
        if (const auto pit = w.space_assets.find(picked);
            pit != w.space_assets.end() && pit->second.module == static_cast<uint8_t>(station_module_kind::microgravity_factory))
        {
            draw_element_with_card(m, grid, [&] { draw_factory_card(w, reg, me, st, picked, b, levers, ui); });
            return true;
        }
        draw_element_columns(
            m,
            grid,
            [&] { draw_station_budgets(w, reg, me, st, b, levers, m); },
            [&] {
                if (levers)
                    draw_station_modules(w, reg, me, st, m);
                else
                    ImGui::TextDisabled("Spectating: no orders.");
            });
        return true;
    }

    // A rival's satellite: the same frame, incognito. The player's own satellite
    // takes the shared space-asset summary (SELECTION.md's table).
    const auto ait = w.space_assets.find(id);
    if (ait == w.space_assets.end() || ait->second.cls != space_asset_class::satellite)
        return false;
    const space_asset& a = ait->second;
    if (me != null_entity && a.owner == me)
        return false;
    m.element   = id;
    m.incognito = true;
    draw_element_columns(
        m,
        [&] {
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            const float  r     = std::clamp(std::min(avail.x, avail.y) * 0.3f, ui::px(12.0f), ui::px(40.0f));
            const ImVec2 p     = ImGui::GetCursorScreenPos();
            icons::satellite_marker(ImGui::GetWindowDrawList(), {p.x + avail.x * 0.5f, p.y + r * 1.4f}, r,
                                    palette::nation_colour(a.owner), a.state == space_asset_state::in_transit);
            ImGui::Dummy({avail.x, r * 2.8f});
        },
        [&] {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s",
                               space_asset_title(w, id).c_str());
            draw_owner_line(w, a.owner);
            const std::string node = orbital_node_display_name(w, a.node);
            if (a.state == space_asset_state::in_transit)
                ImGui::Text("Bound for: %s", node.c_str());
            else
                ImGui::Text("Node: %s", node.c_str());
        },
        [&] { ImGui::TextDisabled("%s", k_hidden); });
    return true;
}

// ── Launch Satellite on the body element (Ben, 2026-12-28) ──────────────────

namespace {

/// The body a launch rises from: the Launch view's chosen pad while it works, else home.
entity_id launch_origin(const world& w, entity_id nation, const space_ledger_state& m)
{
    const std::vector<entity_id> pads = working_pad_bodies(w, nation);
    if (m.launch_pad_body != null_entity && std::find(pads.begin(), pads.end(), m.launch_pad_body) != pads.end())
        return m.launch_pad_body;
    return space_home_body_of(w, nation);
}

std::vector<orbital_node> satellite_nodes(const world& w, entity_id body, bool from_here)
{
    std::vector<orbital_node> out;
    for (const orbital_node& n : orbital_nodes(w))
        if (n.body == body && space_launch_legal_node(space_asset_class::satellite, n.kind, from_here))
            out.push_back(n);
    return out;
}

void publish_press(ui_state& ui, const char* name, bool enabled, const std::string& why)
{
    space_fleet_ui_state::press p;
    p.name = name;
    centre_of_last_item(p.x, p.y);
    p.enabled = enabled;
    p.reason  = why;
    ui.fleet.presses.push_back(std::move(p));
}

} // namespace

bool satellite_offered(const world& w, entity_id body)
{
    const auto it = w.bodies.find(body);
    return viewing_nation(w) != null_entity && it != w.bodies.end() && it->second.type != body_type::star
        && !satellite_nodes(w, body, false).empty();
}

void draw_satellite_orders(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body)
{
    space_fleet_ui_state&    f    = ui.fleet;
    const entity_id          me   = viewing_nation(w);
    const entity_id          from = launch_origin(w, me, ui.space);
    const space_asset_params sp   = seam_params(reg);
    const std::vector<orbital_node> nodes = satellite_nodes(w, body, from == body);

    std::string missing;
    if (ui.spectating)
        missing = "Spectating: no orders.";
    else if (!nation_has_mechanic(w, me, space_keys::dispatch))
        missing = "Needs the Rocketry technology.";
    else if (space_launch_pad_of(w, me, from) == null_entity)
        missing = "Needs a working Launchpad.";
    if (!missing.empty())
        f.sat_armed = false;

    const bool lit = f.sat_armed;
    ImGui::BeginDisabled(!missing.empty());
    if (lit) // STYLE.md § 5, the Active state
    {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::style::amber);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::style::amber);
    }
    if (ImGui::Button("Launch Satellite"))
    {
        f.sat_armed   = !lit;
        f.sat_body    = body;
        f.sat_kind    = -1;
        f.found_armed = false;
    }
    if (lit)
        ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetNextWindowSize({ui::px(300.0f), 0.0f});
        if (ImGui::BeginTooltip())
        {
            if (!missing.empty())
                ImGui::TextWrapped("%s", missing.c_str());
            draw_satellite_jobs();
            ImGui::EndTooltip();
        }
    }
    publish_press(ui, "launch_satellite", missing.empty(), missing);

    int up = 0, coming = 0;
    for (const auto& [id, a] : w.space_assets)
        if (a.owner == me && a.cls == space_asset_class::satellite && a.state != space_asset_state::lost
            && (a.state == space_asset_state::in_transit ? a.dest.body : a.node.body) == body)
            ++(a.state == space_asset_state::in_transit ? coming : up);
    if (!lit)
    {
        if (!missing.empty())
            ImGui::TextDisabled("%s", missing.c_str());
        if (up > 0 || coming > 0)
        {
            std::string s = std::to_string(up) + " in orbit";
            if (coming > 0)
                s += ", " + std::to_string(coming) + " on the way";
            ImGui::TextWrapped("%s.", s.c_str());
        }
        return;
    }

    const orbital_node start{from, orbital_node_kind::surface};
    for (const orbital_node& n : nodes)
    {
        const int  cap = orbital_slot_capacity(w, n), free = std::max(0, cap - orbital_slots_held(w, n));
        const bool chosen = f.sat_kind == static_cast<int>(n.kind);
        const orbital_path_result path = orbital_path(w, orbital_graph_params{}, start, n);
        char label[200];
        if (path.ok)
            std::snprintf(label, sizeof label, "%s: %d of %d free, %.1f boost##sat%d",
                          orbital_node_display_name(w, n).c_str(), free, cap,
                          static_cast<double>(space_launch_boost(sp, space_asset_class::satellite, path.dv,
                                                                 launch_propellant_scale(w, me))),
                          static_cast<int>(n.kind));
        else
            std::snprintf(label, sizeof label, "%s: no route##sat%d", orbital_node_display_name(w, n).c_str(),
                          static_cast<int>(n.kind));
        ImGui::BeginDisabled(free <= 0 || !path.ok);
        if (wrapped_selectable(label, chosen)) // a toggle
            f.sat_kind = chosen ? -1 : static_cast<int>(n.kind);
        ImGui::EndDisabled();
        publish_press(ui, "satellite_node", free > 0 && path.ok, free > 0 ? "" : "No free slot.");
    }
}

void draw_satellite_price(const world& w, const recipe_registry& reg, ui_state& ui, entity_id body)
{
    space_fleet_ui_state&    f    = ui.fleet;
    const entity_id          me   = viewing_nation(w);
    const entity_id          from = launch_origin(w, me, ui.space);
    const space_asset_params sp   = seam_params(reg);
    const orbital_node       to{body, static_cast<orbital_node_kind>(std::max(0, f.sat_kind))};

    std::string        why = "Pick where it orbits.";
    space_launch_quote q;
    if (f.sat_kind >= 0)
    {
        q   = quote_space_launch(w, sp, me, space_asset_class::satellite, to, from);
        why = q.result == space_launch_result::rejected_boost ? boost_refusal(pad_boost_on(w, sp, me, from), q.boost)
                                                              : std::string(launch_refusal(q.result));
    }
    ImGui::BeginDisabled(!why.empty());
    const bool go = ImGui::Button("Launch##satellite");
    ImGui::EndDisabled();
    hover_reason(why);
    publish_press(ui, "satellite_launch", why.empty(), why);
    if (go)
    {
        space_command c;
        c.nation    = me;
        c.verb      = static_cast<uint8_t>(space_verb::launch);
        c.cls       = static_cast<uint8_t>(space_asset_class::satellite);
        c.node_body = to.body;
        c.node_kind = static_cast<uint8_t>(to.kind);
        c.from_body = from;
        ui.space.pending.push_back(c);
        ui.space.message.clear();
        f.sat_kind = -1; // stays open for the next one
        return;
    }
    if (!why.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, f.sat_kind < 0 ? ImGui::GetStyleColorVec4(ImGuiCol_Text)
                                                            : ImGui::ColorConvertU32ToFloat4(palette::negative));
        ImGui::TextWrapped("%s", why.c_str());
        ImGui::PopStyleColor();
    }
    if (f.sat_kind >= 0 && q.boost > 0.0f && std::isfinite(q.boost))
        ImGui::TextWrapped("%s and %.1f boost of %.1f banked; arrives in %d days.", launch_price(q).c_str(),
                           static_cast<double>(q.boost), static_cast<double>(q.boost_held),
                           std::max(1, std::max(1, q.travel_quarters) * k_econ_tick_days - w.construction_quarter_day));
    if (!ui.space.message.empty() && ui.space.message.rfind("Launch", 0) == 0
        && ui.space.message.rfind("Launch Lander", 0) != 0)
        ImGui::TextWrapped("%s", ui.space.message.c_str());
}

void draw_space_ledger(const world& w, const recipe_registry& reg, ui_state& s, bool& open)
{
    space_ledger_state& m = s.space;
    for (int i = 0; i < space_ledger_state::k_tab_count; ++i)
        m.tab_x[i] = m.tab_y[i] = -1.0f;
    m.prospect_rows.clear(); // BL-1798
    m.prospect_combo_x = m.prospect_combo_y = -1.0f; // BL-1836
    m.prospect_map_drawn = false;
    m.prospect_map_prospected = m.prospect_map_provinces = 0;
    m.class_presses.clear();
    m.node_rows.clear();
    m.pad_rows.clear(); // BL-1807
    m.pad_body = null_entity;
    m.launch_press = {};
    m.launch_cost  = 0.0f;
    m.asset_rows.clear();
    m.station_rows.clear();
    m.slots.clear();
    m.grid_w = m.grid_h = 0;
    m.module_presses.clear();
    m.remove_press = m.move_press = m.save_press = m.upgrade_press = {};
    m.template_presses.clear();
    m.budget = {};
    m.crew   = {};
    // The station element (drawn by the Selection band, after this) republishes
    // these. Not drawn last frame: the selection moved off it, so a pick lapses.
    if (m.element == null_entity)
    {
        m.slot   = -1;
        m.moving = false;
    }
    m.element   = null_entity;
    m.incognito = false;
    for (int i = 0; i < 3; ++i)
        m.col_top[i] = m.col_bottom[i] = -1.0f;
    m.view_top = m.view_bottom = -1.0f;

    if (!open)
        return;
    if (m.view == 0 && m.launch_class == k_class_lander)
        clear_lander_rows(s); // the Lander order drawn here publishes the body element's rows
    if (!ui::foldout_begin("Space"))
    {
        ui::foldout_end();
        return;
    }
    m.view_top    = ImGui::GetWindowPos().y;
    m.view_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;

    // The tab strip; `nav_button` carries the toggle rule — re-clicking the active
    // tab closes the ledger, another tab is an ordinary view change.
    // BL-1798: Prospecting is drawn between Stations and Crew (ledgers/space.md) and
    // numbered 4, so no older view index moves.
    static const char* const k_tabs[space_ledger_state::k_tab_count] = {"Launch", "Assets", "Stations", "Crew",
                                                                         "Prospecting"};
    static const int k_tab_order[space_ledger_state::k_tab_count] = {0, 1, 2, 4, 3};
    for (int o = 0; o < space_ledger_state::k_tab_count; ++o)
    {
        const int i = k_tab_order[o];
        // Five tabs overflow the ledger's width: a tab that would cross the edge
        // starts a new row rather than being clipped.
        if (o > 0)
        {
            const ImGuiStyle& sty = ImGui::GetStyle();
            const float tab_w = ImGui::CalcTextSize(k_tabs[i]).x + sty.FramePadding.x * 2.0f;
            const float right = ImGui::GetItemRectMax().x + sty.ItemSpacing.x + tab_w;
            if (right <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x)
                ImGui::SameLine();
        }
        ui::nav_button(k_tabs[i], i, m.view, &open);
        centre_of_last_item(m.tab_x[i], m.tab_y[i]);
    }
    if (m.view < 0 || m.view >= space_ledger_state::k_tab_count)
        m.view = 0;

    ImGui::PushTextWrapPos(0.0f); // every line below wraps to the ledger's width (Ben, 2026-12-28)
    const entity_id nation = viewing_nation(w);
    if (!m.message.empty() && !is_pad_message(m.message))
        ImGui::TextWrapped("%s", m.message.c_str());
    ImGui::Separator();
    ImGui::Spacing();

    if (open)
    {
        if (nation == null_entity)
            ImGui::TextDisabled("You hold no nation.");
        else if (m.view == 0) draw_launch(w, reg, nation, s);
        else if (m.view == 1) draw_assets(w, nation, s);
        else if (m.view == 2) draw_stations(w, nation, s);
        else if (m.view == 4) draw_prospecting(w, nation, s); // BL-1798
        else                  draw_crew(w, reg, nation, m);
    }
    ImGui::PopTextWrapPos();
    ui::foldout_end();
}

} // namespace ui
