#include "stat_grid.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "ui_scale.hpp" // BL-1495: px, px_const

#include "player_side.hpp" // is_player_side
#include "presentation.hpp"

#include "world/unit_roster.hpp" // BL-1748: element nouns, personnel
#include "world/air_combat.hpp" // wing_stats, wing_class
#include "world/carried_supplies.hpp" // BL-1679: unit_carries_fuel, unit_out_of_fuel
#include "world/logistics.hpp" // road_edge_neighbour: a sighting is one hex
#include "world/offworld_base.hpp" // space_unit_colonists: a Lander's colonists aboard
#include "world/space_units.hpp" // BL-1794: the space fleet's bands

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace ui {

namespace {

using icons::stat_glyph;

constexpr const char* k_dash = "\xe2\x80\x94";

/// How a stat's raw number prints.
enum class fmt_kind
{
    whole,   ///< An integer as is.
    permille, ///< Per-mille, printed as a whole percentage.
    days,    ///< Days, one decimal where it has one.
    tenths,  ///< One decimal always (a delta-v budget).
};

/// What a stat is: its glyph, its tooltip, how it prints, its bar colour (0 = none).
struct spec
{
    stat_glyph  glyph;
    const char* name;
    const char* what;
    fmt_kind    fmt;
    ImU32       bar;
};

// The land stats (MILITARY.md § Land - the unit's stats; § Carried supplies; § Recon;
// § Marching). One line each on what the number DOES, in the player's words.
const spec k_hp        {stat_glyph::hp, "HP", "Men fit to fight, against the count the unit is raised to. At none the unit is gone.", fmt_kind::whole, palette::unit_hp};
const spec k_readiness {stat_glyph::readiness, "Readiness", "Cohesion in contact. Takes most of the damage landed; at none the unit leaves the fight.", fmt_kind::permille, palette::unit_readiness};
const spec k_morale    {stat_glyph::morale, "Morale", "Will to fight. Scales the unit's attack and caps its readiness.", fmt_kind::permille, palette::unit_morale};
const spec k_food      {stat_glyph::food, "Food", "Carried food. Below full the unit is hungry; at none it starves and loses men.", fmt_kind::permille, palette::unit_food};
const spec k_ammo      {stat_glyph::ammunition, "Ammunition", "Carried ammunition. Scales every combat stat, never below a fifth.", fmt_kind::permille, palette::unit_ammo};
const spec k_equipment {stat_glyph::equipment, "Equipment", "Carried kit fit to use. Scales every combat stat.", fmt_kind::permille, palette::unit_equipment};
const spec k_fuel      {stat_glyph::fuel, "Fuel", "Carried fuel. Scales every combat stat, never below a fifth; at none the unit cannot march.", fmt_kind::permille, palette::unit_fuel};
const spec k_soft      {stat_glyph::soft_attack, "Soft attack", "Hits on the enemy's unarmoured share, per man.", fmt_kind::whole, 0};
const spec k_hard      {stat_glyph::hard_attack, "Hard attack", "Hits on the enemy's armoured share, per man.", fmt_kind::whole, 0};
const spec k_defence   {stat_glyph::defence, "Defence", "Hits absorbed when defending, per man.", fmt_kind::whole, 0};
const spec k_break     {stat_glyph::breakthrough, "Breakthrough", "Hits absorbed when attacking, per man.", fmt_kind::whole, 0};
const spec k_hardness  {stat_glyph::hardness, "Hardness", "The share of the unit that is armoured: hard attack lands on it, soft attack on the rest.", fmt_kind::permille, 0};
const spec k_recon     {stat_glyph::recon, "Recon", "Added to its side's recon each day it attacks: what lets the attack see a stealthy defender.", fmt_kind::whole, 0};
const spec k_stealth   {stat_glyph::stealth, "Stealth", "The recon an attacker needs to land its full hits on this unit.", fmt_kind::whole, 0};
const spec k_speed     {stat_glyph::speed, "Speed", "Days to cross one plains tile. Terrain multiplies them; a road divides them.", fmt_kind::days, 0};

// The air stats (MILITARY.md § Air).
const spec k_air_hp      {stat_glyph::hp, "HP", "The wing's airframes fit to fly. At none the wing is lost.", fmt_kind::whole, palette::unit_hp};
const spec k_air_morale  {stat_glyph::morale, "Morale", "The crews' will to fight. Scales the wing's attack.", fmt_kind::permille, palette::unit_morale};
const spec k_air_supply  {stat_glyph::supply, "Supply", "How well its upkeep is met. Scales the wing's strength.", fmt_kind::permille, palette::unit_supply};
const spec k_air_air     {stat_glyph::air_attack, "Air attack", "Damage a day to hostile wings: what air superiority is fought with.", fmt_kind::whole, 0};
const spec k_air_soft    {stat_glyph::soft_attack, "Soft attack", "Bombing hits a day on a target's unarmoured share.", fmt_kind::whole, 0};
const spec k_air_hard    {stat_glyph::hard_attack, "Hard attack", "Bombing hits a day on a target's armoured share.", fmt_kind::whole, 0};
const spec k_air_strat   {stat_glyph::strategic, "Strategic", "Condition a day off a hostile building whose output its condition scales.", fmt_kind::permille, 0};
const spec k_air_recon   {stat_glyph::recon, "Recon", "Added to its side's hits over the provinces it is assigned.", fmt_kind::whole, 0};
const spec k_air_range   {stat_glyph::range, "Range", "Tiles from its airbase to the farthest province it can be assigned.", fmt_kind::whole, 0};

// The sea stats (MILITARY.md § Sea).
const spec k_sea_hp     {stat_glyph::hp, "HP", "The hull. It mends at the home port, drawing goods. At none the ship is sunk.", fmt_kind::whole, palette::unit_hp};
const spec k_sea_morale {stat_glyph::morale, "Morale", "The crew's will to fight. Scales its attack; below its floor the ship breaks off.", fmt_kind::permille, palette::unit_morale};
const spec k_sea_supply {stat_glyph::supply, "Supply", "How well its upkeep is met at its home port. Scales its strength.", fmt_kind::permille, palette::unit_supply};
const spec k_sea_attack {stat_glyph::soft_attack, "Attack", "Damage a day across the hostile ships its side has found and its class can hit.", fmt_kind::whole, 0};
const spec k_sea_detect {stat_glyph::recon, "Detection", "Added to its side's detection where it is. A ship is engaged only once found.", fmt_kind::whole, 0};
const spec k_sea_stealth{stat_glyph::stealth, "Stealth", "What a hostile side's detection is rolled against to find this ship.", fmt_kind::whole, 0};
const spec k_sea_speed  {stat_glyph::speed, "Speed", "Days to sail one tile.", fmt_kind::days, 0};
const spec k_sea_range  {stat_glyph::range, "Range", "Tiles over water from an own port to the farthest zone it can be given.", fmt_kind::whole, 0};
const spec k_sea_cap    {stat_glyph::capacity, "Capacity", "Land units it carries.", fmt_kind::whole, 0};

// The space-unit stats (SPACE_FLEETS.md § Thrust - the delta-v budget; SELECTION.md
// § The space-unit element). No glyph of their own: each borrows the nearest land or
// sea glyph - delta-v the reach rings, propellant the supply pair, the hold the deck boxes.
const spec k_sp_hull  {stat_glyph::hp, "Hull", "Hull points. At none the unit is lost.", fmt_kind::whole, palette::unit_hp};
const spec k_sp_dv    {stat_glyph::range, "\xE2\x88\x86v budget", "The delta-v the propellant aboard still buys. Every move spends it; a station or a pad restores it.", fmt_kind::tenths, palette::unit_readiness};
const spec k_sp_prop  {stat_glyph::supply, "Propellant", "Propellant aboard, against the tank.", fmt_kind::whole, palette::unit_supply};
const spec k_sp_fire  {stat_glyph::soft_attack, "Firepower", "Damage the unit lands in a space battle.", fmt_kind::whole, 0};
const spec k_sp_armour{stat_glyph::defence, "Armour", "Damage the unit turns aside in a space battle.", fmt_kind::whole, 0};
const spec k_sp_cargo {stat_glyph::capacity, "Cargo", "Cargo aboard, against the hold.", fmt_kind::whole, 0};
const spec k_sp_berths{stat_glyph::capacity, "Colonists", "Colonists aboard, in thousands, a berth each.", fmt_kind::whole, 0};

std::string fmt_value(fmt_kind f, double v)
{
    char buf[32];
    switch (f)
    {
        case fmt_kind::permille: std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v / 10.0))); break;
        case fmt_kind::days:     std::snprintf(buf, sizeof buf, "%.3g d", v); break;
        case fmt_kind::tenths:   std::snprintf(buf, sizeof buf, "%.1f", v); break;
        case fmt_kind::whole:
        default:                 std::snprintf(buf, sizeof buf, "%d", static_cast<int>(std::lround(v))); break;
    }
    return buf;
}

/// A cell of @p s showing @p v; a stored stat's bar at @p share.
stat_cell cell(const spec& s, double v, float share = -1.0f)
{
    stat_cell c;
    c.glyph = s.glyph;
    c.name  = s.name;
    c.what  = s.what;
    c.value = fmt_value(s.fmt, v);
    if (s.bar != 0 && share >= 0.0f)
    {
        c.bar     = std::clamp(share, 0.0f, 1.0f);
        c.bar_col = s.bar;
    }
    return c;
}

/// A hidden cell: the glyph, its tooltip, a dash.
stat_cell hidden(const spec& s, const char* why)
{
    stat_cell c;
    c.glyph  = s.glyph;
    c.name   = s.name;
    c.what   = s.what;
    c.value  = k_dash;
    c.detail = why;
    return c;
}

/// A design cell: @p v with its signed delta against @p live (display units).
stat_cell design_cell(const spec& s, int v, int live)
{
    stat_cell c = cell(s, v);
    const int a = s.fmt == fmt_kind::permille ? static_cast<int>(std::lround(v / 10.0)) : v;
    const int b = s.fmt == fmt_kind::permille ? static_cast<int>(std::lround(live / 10.0)) : live;
    const int d = a - b;
    if (d != 0)
    {
        char buf[24];
        // U+2212 MINUS SIGN for a loss, so the sign reads at the value's weight.
        if (d > 0) std::snprintf(buf, sizeof buf, "+%d%s", d, s.fmt == fmt_kind::permille ? "%" : "");
        else       std::snprintf(buf, sizeof buf, "\xe2\x88\x92%d%s", -d, s.fmt == fmt_kind::permille ? "%" : "");
        c.delta      = buf;
        c.delta_good = d > 0;
    }
    return c;
}

/// Mean / lowest / highest of a group's values for one stat.
struct acc
{
    double sum = 0.0, lo = 0.0, hi = 0.0, share = 0.0;
    int    n   = 0;
    void add(double v, double s = 0.0)
    {
        lo = n == 0 ? v : std::min(lo, v);
        hi = n == 0 ? v : std::max(hi, v);
        sum += v;
        share += s;
        ++n;
    }
};

stat_cell group_cell(const spec& s, const acc& a, const char* why_none)
{
    if (a.n == 0)
        return hidden(s, why_none);
    stat_cell c = cell(s, a.sum / a.n, s.bar != 0 ? static_cast<float>(a.share / a.n) : -1.0f);
    // The range in smaller type beneath, bare of its unit ("82-100", not
    // "82%-100%"): the value above names the unit, and the cell is narrow.
    auto bare = [&](double v) {
        char b[24];
        if (s.fmt == fmt_kind::permille) std::snprintf(b, sizeof b, "%d", static_cast<int>(std::lround(v / 10.0)));
        else if (s.fmt == fmt_kind::days) std::snprintf(b, sizeof b, "%.3g", v);
        else if (s.fmt == fmt_kind::tenths) std::snprintf(b, sizeof b, "%.1f", v);
        else std::snprintf(b, sizeof b, "%d", static_cast<int>(std::lround(v)));
        return std::string(b);
    };
    c.range  = bare(a.lo) + "\xe2\x80\x93" + bare(a.hi);
    char buf[64];
    std::snprintf(buf, sizeof buf, "Mean of %d unit%s; lowest to highest beneath.", a.n, a.n == 1 ? "" : "s");
    c.detail = buf;
    return c;
}

float march_days(const recipe_registry& reg, land_class c)
{
    const auto& t = reg.military().march_days_per_land_class;
    const auto  i = static_cast<std::size_t>(c);
    return i < t.size() ? t[i] : 0.0f;
}

float share_of(int permille) { return static_cast<float>(permille) / 1000.0f; }

const char* k_private = "A rival's condition is seen only from a unit beside it, in a battle or by recon.";
const char* k_stocks  = "A rival's stocks are not seen.";
const char* k_unseen  = "Not seen: shown from a unit beside it, once met in a battle, or revealed by recon.";

std::vector<drawn_stat_grid>& record()
{
    static std::vector<drawn_stat_grid> r;
    return r;
}

/// Lay @p cells into @p out as rows of at most three.
int rows_of(const stat_band& b) { return std::max(1, static_cast<int>((b.cells.size() + 2) / 3)); }

bool band_has_bar(const stat_band& b)
{
    for (const stat_cell& c : b.cells)
        if (c.bar >= 0.0f)
            return true;
    return false;
}

bool band_has_range(const stat_band& b)
{
    for (const stat_cell& c : b.cells)
        if (!c.range.empty())
            return true;
    return false;
}

constexpr float k_small   = 0.80f; // a range's type, against the value's
constexpr px_const k_bar_h   {3.0f};
constexpr px_const k_row_gap {3.0f};
constexpr px_const k_pad     {4.0f};

float row_h(const stat_band& b)
{
    const float line = ImGui::GetTextLineHeight();
    float h = line + 2.0f * k_pad;
    if (band_has_bar(b))   h += k_bar_h + ui::px(2.0f);
    if (band_has_range(b)) h += line * k_small;
    return h;
}

} // namespace

// ---- The draw ----------------------------------------------------------------

float stat_grid_height(const stat_bands& bands)
{
    float h = 0.0f;
    for (const stat_band& b : bands)
        h += static_cast<float>(rows_of(b)) * (row_h(b) + k_row_gap);
    return std::max(0.0f, h - k_row_gap);
}

void draw_stat_grid(const char* id, const stat_bands& bands, float width)
{
    drawn_stat_grid rec;
    rec.id    = id;
    rec.frame = ImGui::GetFrameCount();

    ImDrawList*  dl    = ImGui::GetWindowDrawList();
    ImFont*      font  = ImGui::GetFont();
    const float  fs    = ImGui::GetFontSize();
    const float  line  = ImGui::GetTextLineHeight();
    const ImVec2 o     = ImGui::GetCursorScreenPos();
    const float  gap   = 4.0f;

    float label_w = 0.0f;
    for (const stat_band& b : bands)
        label_w = std::max(label_w, ImGui::CalcTextSize(b.name).x);
    label_w += ui::px(8.0f);
    const float cell_w = std::max(ui::px(30.0f), (width - label_w - 2.0f * gap) / 3.0f);

    ImGui::PushID(id);
    float y = o.y;
    int   idx = 0;
    for (const stat_band& b : bands)
    {
        const float rh = row_h(b);
        // The band's name at its left, level with its first row.
        dl->AddText({o.x, y + k_pad}, palette::text_secondary, b.name);
        for (std::size_t i = 0; i < b.cells.size(); ++i)
        {
            const stat_cell& c   = b.cells[i];
            const int        row = static_cast<int>(i / 3), col = static_cast<int>(i % 3);
            const ImVec2 p0 = {o.x + label_w + static_cast<float>(col) * (cell_w + gap),
                               y + static_cast<float>(row) * (rh + k_row_gap)};
            const ImVec2 p1 = {p0.x + cell_w, p0.y + rh};

            ImGui::SetCursorScreenPos(p0);
            ImGui::PushID(idx++);
            ImGui::InvisibleButton("##cell", {cell_w, rh});
            const bool hot = ImGui::IsItemHovered();
            ImGui::PopID();

            dl->AddRectFilled(p0, p1, hot ? IM_COL32(40, 44, 56, 255) : IM_COL32(26, 28, 36, 255), 3.0f);
            dl->PushClipRect(p0, p1, true); // a value never bleeds into its neighbour
            const bool  dash = c.value == k_dash;
            const ImU32 ink  = dash ? palette::neutral : palette::selection;
            const float gr   = line * 0.42f;
            icons::stat(dl, {p0.x + k_pad + gr, p0.y + k_pad + line * 0.5f}, gr, c.glyph,
                        dash ? palette::neutral : palette::text_secondary);

            // The value right-aligned; a delta right of it, in its direction's colour.
            float right = p1.x - k_pad;
            const float icon_right = p0.x + k_pad + 2.0f * gr + ui::px(2.0f); // the value stops at the glyph
            if (!c.delta.empty())
            {
                const float dw = ImGui::CalcTextSize(c.delta.c_str()).x;
                dl->AddText({right - dw, p0.y + k_pad}, c.delta_good ? palette::positive : palette::negative,
                            c.delta.c_str());
                right -= dw + ui::px(4.0f);
            }
            const float vw = ImGui::CalcTextSize(c.value.c_str()).x;
            dl->AddText({std::max(right - vw, icon_right), p0.y + k_pad}, ink, c.value.c_str());

            float ty = p0.y + k_pad + line;
            if (c.bar >= 0.0f)
            {
                ty += 1.0f;
                const float x0 = p0.x + k_pad, x1 = p1.x - k_pad;
                dl->AddRectFilled({x0, ty}, {x1, ty + k_bar_h}, IM_COL32(60, 64, 74, 255), 1.0f);
                if (c.bar > 0.0f)
                    dl->AddRectFilled({x0, ty}, {x0 + (x1 - x0) * c.bar, ty + k_bar_h}, c.bar_col, 1.0f);
                ty += k_bar_h + 1.0f;
            }
            else if (band_has_bar(b))
                ty += k_bar_h + ui::px(2.0f);
            if (!c.range.empty())
            {
                const float  sz = fs * k_small;
                const ImVec2 rs = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, c.range.c_str());
                dl->AddText(font, sz, {p1.x - k_pad - rs.x, ty}, palette::text_secondary, c.range.c_str());
            }
            dl->PopClipRect();

            if (hot)
            {
                ImGui::BeginTooltip();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::selection), "%s", c.name);
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22.0f);
                ImGui::TextUnformatted(c.what);
                if (!c.detail.empty())
                    ImGui::TextDisabled("%s", c.detail.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }

            drawn_stat_cell dc;
            dc.band  = b.name;
            dc.stat  = c.name;
            dc.value = c.value;
            dc.range = c.range;
            dc.delta = c.delta;
            dc.bar   = c.bar >= 0.0f;
            dc.x     = (p0.x + p1.x) * 0.5f;
            dc.y     = (p0.y + p1.y) * 0.5f;
            rec.cells.push_back(std::move(dc));
        }
        y += static_cast<float>(rows_of(b)) * (rh + k_row_gap);
    }
    ImGui::PopID();

    // Advance the layout past the whole grid.
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy({width, std::max(1.0f, y - o.y - k_row_gap)});

    auto& r = record();
    for (drawn_stat_grid& g : r)
        if (g.id == rec.id)
        {
            g = std::move(rec);
            return;
        }
    r.push_back(std::move(rec));
}

const std::vector<drawn_stat_grid>& stat_grids_drawn() { return record(); }

// ---- The builders ------------------------------------------------------------

bool unit_seen_by_player(const world& w, entity_id unit)
{
    const auto it = w.units.find(unit);
    if (it == w.units.end())
        return false;
    if (is_player_side(w, it->second.owner))
        return true;
    // Revealed by recon: the last air day's reveal set (world::air_revealed, BL-1449) -
    // the player's air superiority or a recon wing over the unit's province.
    if (const entity_id me = viewing_nation(w); me != null_entity && w.air_revealed.count({me, unit}) != 0)
        return true;
    // SIGHTED (Ben, 2026-11-27): one of the player's units stands on a tile beside it - the
    // six hexes a march crosses, the battle's own "adjacent".
    if (const entity_id at = it->second.position; at != null_entity)
    {
        entity_id beside[6];
        int       n = 0;
        for (int side = 0; side < 6; ++side)
            if (const entity_id t = road_edge_neighbour(w, at, side); t != null_entity && t != at)
                beside[n++] = t;
        for (const auto& [oid, o] : w.units)
            if (o.count > 0 && o.position != null_entity && is_player_side(w, o.owner)
                && std::find(beside, beside + n, o.position) != beside + n)
                return true;
    }
    for (const active_battle& b : w.battles)
    {
        const bool att = std::binary_search(b.attacker_units.begin(), b.attacker_units.end(), unit);
        const bool def = std::binary_search(b.defender_units.begin(), b.defender_units.end(), unit);
        if ((att && is_player_side(w, b.defender)) || (def && is_player_side(w, b.attacker)))
            return true;
    }
    return false;
}

stat_bands unit_stat_bands(const world& w, const recipe_registry& reg, entity_id unit)
{
    return unit_group_stat_bands(w, reg, {unit});
}

stat_bands unit_group_stat_bands(const world& w, const recipe_registry& reg,
                                 const std::vector<entity_id>& group)
{
    acc hp, ready, morale, food, ammo, equip, fuel, soft, hard, def, brk, hardness, recon, stealth, speed;
    long long est_sum = 0, men_sum = 0; // BL-1748: elements for one unit, personnel for a group
    const char* noun = "men";
    bool own = false, sighted = false;
    bool any_fuel = false; // BL-1679: a fuel cell only where a unit carries a tank
    // BL-1679: the bought shares (MILITARY.md § Carried supplies, "the stocks are bought"),
    // summed over the player's own units: food, ammunition, equipment, fuel.
    long long bought[4] = {0, 0, 0, 0};
    int       bought_n = 0, fuel_bought_n = 0, empty_tanks = 0;
    // BL-1865 (Ben, 2026-12-10: "I can't see why my units are losing food"): the road share
    // beside the bought share, and which half binds per stock - a stock refills at the
    // LOWER of the two (carried_supplies.cpp, stocks_after_day). binds[stock][k]: k = 0 the
    // road binds, 1 the purchase binds, 2 both bind alike, 3 full cover (neither binds).
    long long road_sum = 0, fuel_road_sum = 0;
    int       binds[4][4] = {};
    // The food forecast, on the cover the stock stands on today: the soonest own unit to
    // empty its food (and its last man's day), and how many already starve.
    const carried_supply_params& supply_p = reg.military().supplies;
    int food_empty_days = -1, food_death_days = -1, starving_now = 0;
    const auto note_bind = [&binds](int stock, int road_pm, int bought_pm) {
        const int r = std::clamp(road_pm, 0, 1000), b = std::clamp(bought_pm, 0, 1000);
        if (std::min(r, b) >= 1000) ++binds[stock][3];
        else if (r < b)             ++binds[stock][0];
        else if (b < r)             ++binds[stock][1];
        else                        ++binds[stock][2];
    };
    for (const entity_id uid : group)
    {
        const auto it = w.units.find(uid);
        if (it == w.units.end())
            continue;
        const unit_component& u = it->second;
        const bool mine = is_player_side(w, u.owner);
        const bool seen = unit_seen_by_player(w, uid);
        // CONDITION - HP, readiness, morale - is seen on the player's own units and on a
        // rival's the player has SEEN (Ben, 2026-11-27): beside one of its units, in a battle
        // with it, or revealed by recon. Stocks stay the owner's alone.
        if (mine || seen)
        {
            own = own || mine;
            sighted = true;
            const int est = unit_establishment(u);
            hp.add(u.count, est > 0 ? static_cast<double>(u.count) / est : 0.0);
            if (group.size() == 1)
            {
                men_sum += u.count;
                est_sum += est;
                noun = unit_element_noun(u, est);
            }
            else
            {
                men_sum += unit_personnel(u);
                est_sum += unit_personnel_full(u);
            }
            ready.add(u.readiness_permille, share_of(u.readiness_permille));
            morale.add(u.morale_permille, share_of(u.morale_permille));
        }
        if (mine)
        {
            food.add(u.food_permille, share_of(u.food_permille));
            ammo.add(u.ammo_permille, share_of(u.ammo_permille));
            equip.add(u.equipment_permille, share_of(u.equipment_permille));
            bought[0] += u.food_bought_permille;
            bought[1] += u.ammo_bought_permille;
            bought[2] += u.equipment_bought_permille;
            ++bought_n;
            road_sum += u.lp_share_permille;
            note_bind(0, u.lp_share_permille, u.food_bought_permille);
            note_bind(1, u.lp_share_permille, u.ammo_bought_permille);
            note_bind(2, u.lp_share_permille, u.equipment_bought_permille);
            if (u.food_permille <= 0)
                ++starving_now;
            else
            {
                // Food is spent every day at the ration, so its forecast is exact on a
                // steady cover: carried_days_to_death is the day's own arithmetic read ahead.
                const int cover = std::min(std::clamp(u.lp_share_permille, 0, 1000),
                                           std::clamp(u.food_bought_permille, 0, 1000));
                const int death = carried_days_to_death(supply_p, u.food_permille, cover);
                if (death >= 0 && (food_death_days < 0 || death < food_death_days))
                {
                    food_death_days = death;
                    food_empty_days = death - k_starvation_days + 1; // the day it ends empty
                }
            }
            if (unit_carries_fuel(u))
            {
                fuel.add(u.fuel_permille, share_of(u.fuel_permille));
                bought[3] += u.fuel_bought_permille;
                ++fuel_bought_n;
                note_bind(3, u.lp_share_permille, u.fuel_bought_permille);
                fuel_road_sum += u.lp_share_permille;
                empty_tanks += unit_out_of_fuel(u) ? 1 : 0;
            }
        }
        any_fuel = any_fuel || unit_carries_fuel(u);
        if (!seen)
            continue;
        const land_combat_stats st = unit_land_stats(u);
        soft.add(st.soft);
        hard.add(st.hard);
        def.add(st.defence);
        brk.add(st.breakthrough);
        hardness.add(st.hardness);
        recon.add(st.recon);
        stealth.add(st.stealth);
        speed.add(march_days(reg, unit_land_class(u)));
    }
    const bool  single = group.size() == 1;
    const char* none   = sighted ? "" : k_private;
    const char* stocks = own ? "" : k_stocks;
    auto pick = [&](const spec& s, const acc& a, const char* why) {
        if (a.n == 0)
            return hidden(s, why);
        if (single)
        {
            stat_cell c = cell(s, a.sum, s.bar != 0 ? static_cast<float>(a.share) : -1.0f);
            return c;
        }
        return group_cell(s, a, why);
    };
    const char* unseen = k_unseen;

    stat_bands out;
    stat_band cond{"Condition", {pick(k_hp, hp, none), pick(k_readiness, ready, none), pick(k_morale, morale, none)}};
    if (sighted)
    {
        char buf[48];
        if (single) std::snprintf(buf, sizeof buf, "%lld of %lld %s", men_sum, est_sum, noun);
        else        std::snprintf(buf, sizeof buf, "%lld of %lld men in all", men_sum, est_sum);
        cond.cells[0].detail = buf + (single ? std::string() : std::string(". ") + cond.cells[0].detail);
    }
    out.push_back(std::move(cond));
    stat_band supply{"Supply", {pick(k_food, food, stocks), pick(k_ammo, ammo, stocks), pick(k_equipment, equip, stocks)}};
    // BL-1679: the fuel stock, beside the three, for a unit that carries a tank; no cell for
    // one that carries none. A rival's tank is seen to exist (its class is), not its level.
    if (any_fuel)
        supply.cells.push_back(pick(k_fuel, fuel, stocks));
    // The road share and the bought share - what the shelf sold of the stock's goods last
    // month - go in each stock's tooltip: a cell is too narrow for a second figure. A stock
    // refills at the lower of the two, so the tooltip names the half that binds (BL-1865).
    const auto pct = [](long long sum, int n) {
        return static_cast<int>(std::lround(static_cast<double>(sum) / n / 10.0));
    };
    auto note_refill = [&](stat_cell& c, int stock, long long road, long long sum, int n) {
        if (n <= 0 || c.value == k_dash)
            return;
        const char* mean = n > 1 ? " (mean)" : "";
        char buf[160];
        std::snprintf(buf, sizeof buf, "Road share: %d%%%s. Bought last month: %d%% of its goods%s.",
                      pct(road, n), mean, pct(sum, n), mean);
        std::string text = buf;
        const int* b = binds[stock];
        const int kinds = (b[0] > 0) + (b[1] > 0) + (b[2] > 0) + (b[3] > 0);
        if (kinds == 1)
        {
            if (b[3] > 0)      text += " Both are full: the stock refills at full cover.";
            else if (b[0] > 0) text += " The road share binds: the stock refills at it.";
            else if (b[1] > 0) text += " The bought share binds: the stock refills at it.";
            else               text += " Both bind alike: the stock refills at that share.";
        }
        else if (kinds > 1)
        {
            std::snprintf(buf, sizeof buf,
                          " It refills at the lower: the road share binds for %d, the bought share for %d.",
                          b[0], b[1]);
            text += buf;
        }
        c.detail = c.detail.empty() ? text : c.detail + " " + text;
    };
    for (int i = 0; i < 3; ++i)
        note_refill(supply.cells[static_cast<std::size_t>(i)], i, road_sum, bought[i], bought_n);
    // Food's days, on the cover each unit stands on today: when it empties, and when the
    // last man is gone after it does (MILITARY.md § Carried supplies: 180 days starving).
    if (bought_n > 0 && supply.cells[0].value != k_dash)
    {
        stat_cell& food_c = supply.cells[0];
        char buf[160];
        buf[0] = '\0';
        if (starving_now > 0)
        {
            if (single) std::snprintf(buf, sizeof buf, "It is starving now: it loses men every day.");
            else        std::snprintf(buf, sizeof buf, "%d unit%s starving now.", starving_now,
                                      starving_now == 1 ? " is" : "s are");
        }
        else if (food_empty_days > 0)
            std::snprintf(buf, sizeof buf, "%sEmpties in %d day%s; starves in %d days (its last man gone).",
                          single ? "" : "Soonest: ", food_empty_days, food_empty_days == 1 ? "" : "s",
                          food_death_days);
        else
            std::snprintf(buf, sizeof buf, "At this cover the food does not run out.");
        food_c.detail += std::string(food_c.detail.empty() ? "" : " ") + buf;
    }
    if (any_fuel)
    {
        stat_cell& fc = supply.cells.back();
        note_refill(fc, 3, fuel_road_sum, bought[3], fuel_bought_n);
        if (empty_tanks > 0)
        {
            char buf[96];
            if (single) std::snprintf(buf, sizeof buf, "The tank is empty: it cannot march until fuel arrives.");
            else        std::snprintf(buf, sizeof buf, "%d tank%s empty: %s cannot march until fuel arrives.",
                                      empty_tanks, empty_tanks == 1 ? "" : "s",
                                      empty_tanks == 1 ? "that unit" : "those units");
            fc.detail = std::string(buf) + (fc.detail.empty() ? std::string() : " " + fc.detail);
        }
    }
    out.push_back(std::move(supply));
    out.push_back({"Combat", {pick(k_soft, soft, unseen), pick(k_hard, hard, unseen), pick(k_defence, def, unseen),
                              pick(k_break, brk, unseen), pick(k_hardness, hardness, unseen)}});
    out.push_back({"Field", {pick(k_recon, recon, unseen), pick(k_stealth, stealth, unseen), pick(k_speed, speed, unseen)}});
    return out;
}

stat_bands land_design_stat_bands(const recipe_registry& reg, land_class c,
                                  const land_combat_stats& shown, const land_combat_stats& live)
{
    stat_bands out;
    out.push_back({"Combat", {design_cell(k_soft, shown.soft, live.soft), design_cell(k_hard, shown.hard, live.hard),
                              design_cell(k_defence, shown.defence, live.defence),
                              design_cell(k_break, shown.breakthrough, live.breakthrough),
                              design_cell(k_hardness, shown.hardness, live.hardness)}});
    stat_cell spd = cell(k_speed, march_days(reg, c));
    spd.detail = "The class's own: kit does not change it.";
    out.push_back({"Field", {design_cell(k_recon, shown.recon, live.recon),
                             design_cell(k_stealth, shown.stealth, live.stealth), std::move(spd)}});
    return out;
}

stat_bands wing_stat_bands(const world& w, const recipe_registry& reg, entity_id wing)
{
    stat_bands out;
    const auto it = w.wings.find(wing);
    const bool mine = it != w.wings.end() && is_player_side(w, it->second.owner);
    if (!mine)
    {
        // A rival's wing (BL-068): nothing of its condition; no mechanism sees its
        // design yet, so every cell reads as unseen.
        out.push_back({"Condition", {hidden(k_air_hp, k_private), hidden(k_air_morale, k_private),
                                     hidden(k_air_supply, k_private)}});
        out.push_back({"Combat", {hidden(k_air_air, k_unseen), hidden(k_air_soft, k_unseen),
                                  hidden(k_air_hard, k_unseen), hidden(k_air_strat, k_unseen)}});
        out.push_back({"Field", {hidden(k_air_recon, k_unseen), hidden(k_air_range, k_unseen)}});
        return out;
    }
    const air_wing&      wg = it->second;
    const air_wing_stats st = wing_stats(reg, wg);
    const float hp_share = static_cast<float>(wg.hp_ppm) / static_cast<float>(k_wing_hp_full);
    stat_cell hp = cell(k_air_hp, static_cast<double>(st.hp) * hp_share, hp_share);
    {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%d of %d at full", static_cast<int>(std::lround(st.hp * hp_share)), st.hp);
        hp.detail = buf;
    }
    stat_cell morale = st.has_morale ? cell(k_air_morale, wg.morale_permille, share_of(wg.morale_permille))
                                     : hidden(k_air_morale, "No pilot: a drone has no morale.");
    out.push_back({"Condition", {std::move(hp), std::move(morale),
                                 cell(k_air_supply, wg.supply_factor_permille, share_of(wg.supply_factor_permille))}});
    out.push_back({"Combat", {cell(k_air_air, st.air), cell(k_air_soft, st.soft), cell(k_air_hard, st.hard),
                              cell(k_air_strat, st.strategic)}});
    out.push_back({"Field", {cell(k_air_recon, st.recon), cell(k_air_range, st.range)}});
    return out;
}

stat_bands ship_stat_bands(const world& w, const recipe_registry& reg, entity_id ship)
{
    stat_bands out;
    const auto it = w.ships.find(ship);
    const bool mine = it != w.ships.end() && is_player_side(w, it->second.owner);
    if (!mine)
    {
        // A rival's ship (BL-068): nothing of its condition, and no mechanism reads its design.
        out.push_back({"Condition", {hidden(k_sea_hp, k_private), hidden(k_sea_morale, k_private),
                                     hidden(k_sea_supply, k_private)}});
        out.push_back({"Combat", {hidden(k_sea_attack, k_unseen), hidden(k_sea_detect, k_unseen),
                                  hidden(k_sea_stealth, k_unseen)}});
        out.push_back({"Field", {hidden(k_sea_speed, k_unseen), hidden(k_sea_range, k_unseen)}});
        return out;
    }
    const sea_ship&       s  = it->second;
    const ship_live_stats st = ship_stats(reg, s);
    const float hp_share = static_cast<float>(s.hp_ppm) / static_cast<float>(k_ship_hp_full);
    stat_cell hp = cell(k_sea_hp, static_cast<double>(st.hp) * hp_share, hp_share);
    {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%d of %d at full", static_cast<int>(std::lround(st.hp * hp_share)), st.hp);
        hp.detail = buf;
    }
    out.push_back({"Condition", {std::move(hp), cell(k_sea_morale, s.morale_permille, share_of(s.morale_permille)),
                                 cell(k_sea_supply, s.supply_factor_permille, share_of(s.supply_factor_permille))}});
    out.push_back({"Combat", {cell(k_sea_attack, st.attack), cell(k_sea_detect, st.detection), cell(k_sea_stealth, st.stealth)}});
    const ship_class cls = ship_class_of(s);
    std::vector<stat_cell> field{cell(k_sea_speed, st.days_per_tile_permille / 1000.0),
                                 cell(k_sea_range, reg.military().sea.cls[static_cast<std::size_t>(cls)].range)};
    if (cls == ship_class::transport)
        field.push_back(cell(k_sea_cap, st.capacity));
    out.push_back({"Field", std::move(field)});
    return out;
}

stat_bands ship_design_stat_bands(const ship_live_stats& shown, const ship_live_stats& live, int range)
{
    stat_bands out;
    stat_cell hp = design_cell(k_sea_hp, shown.hp, live.hp);
    hp.detail = "At full strength.";
    out.push_back({"Condition", {std::move(hp)}});
    out.push_back({"Combat", {design_cell(k_sea_attack, shown.attack, live.attack),
                              design_cell(k_sea_detect, shown.detection, live.detection),
                              design_cell(k_sea_stealth, shown.stealth, live.stealth)}});
    stat_cell spd = cell(k_sea_speed, shown.days_per_tile_permille / 1000.0);
    std::vector<stat_cell> field{std::move(spd), cell(k_sea_range, range)};
    if (shown.capacity > 0 || live.capacity > 0)
        field.push_back(design_cell(k_sea_cap, shown.capacity, live.capacity));
    out.push_back({"Field", std::move(field)});
    return out;
}

stat_bands air_design_stat_bands(const air_combat_stats& shown, const air_combat_stats& live)
{
    stat_bands out;
    stat_cell hp = design_cell(k_air_hp, shown.hp, live.hp);
    hp.detail = "At full strength.";
    out.push_back({"Condition", {std::move(hp)}});
    out.push_back({"Combat", {design_cell(k_air_air, shown.air, live.air), design_cell(k_air_soft, shown.soft, live.soft),
                              design_cell(k_air_hard, shown.hard, live.hard),
                              design_cell(k_air_strat, shown.strategic, live.strategic)}});
    out.push_back({"Field", {design_cell(k_air_recon, shown.recon, live.recon),
                             design_cell(k_air_range, shown.range, live.range)}});
    return out;
}

stat_bands space_fleet_stat_bands(const world& w, const std::vector<entity_id>& fleet)
{
    // A space unit's numbers are shown for every owner, as its hover card shows them
    // (SELECTION.md § The space-unit element: the shared space-unit summary).
    acc hull, dv, prop, fire, armour, cargo, berths;
    for (const entity_id id : fleet)
    {
        const auto it = w.space_units.find(id);
        if (it == w.space_units.end())
            continue;
        const space_unit& u = it->second;
        const space_design_stats st = evaluate_space_design(u.hull, u.design);
        const float max_hp = space_unit_max_hull_points(u);
        hull.add(u.hull_points, max_hp > 0.0f ? u.hull_points / max_hp : 0.0);
        const float left = space_unit_dv_remaining(u);
        dv.add(left, st.dv_capacity > 0.0f ? left / st.dv_capacity : 0.0);
        prop.add(u.propellant, st.tank > 0.0f ? u.propellant / st.tank : 0.0);
        if (st.firepower > 0.0f || st.armour > 0.0f)
        {
            fire.add(st.firepower);
            armour.add(st.armour);
        }
        if (st.cargo > 0.0f)
            cargo.add(u.cargo);
        if (st.passengers > 0)
            berths.add(static_cast<double>(space_unit_colonists(w, id)));
    }
    stat_bands out;
    out.push_back({"Condition", {group_cell(k_sp_hull, hull, k_dash), group_cell(k_sp_dv, dv, k_dash),
                                 group_cell(k_sp_prop, prop, k_dash)}});
    if (fire.n > 0)
        out.push_back({"Combat", {group_cell(k_sp_fire, fire, k_dash), group_cell(k_sp_armour, armour, k_dash)}});
    std::vector<stat_cell> hold;
    if (cargo.n > 0)
        hold.push_back(group_cell(k_sp_cargo, cargo, k_dash));
    if (berths.n > 0)
        hold.push_back(group_cell(k_sp_berths, berths, k_dash));
    if (!hold.empty())
        out.push_back({"Hold", std::move(hold)});
    return out;
}

} // namespace ui
