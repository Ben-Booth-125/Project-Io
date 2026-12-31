#include "diplomacy_ledger.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)
#include "conduct_words.hpp"  // conduct_words — the factor kinds, read aloud
#include "ui_scale.hpp" // BL-1495: px

#include "foldout_column.hpp"
#include "format.hpp"       // fmt::credits / fmt::percent
#include "nav_pane.hpp"     // close_all_panels — open_declaration takes the column
#include "player_side.hpp"  // owner_display_name
#include "view_nav.hpp"     // focus_on_tile - a goal row centres the map (BL-1709)
#include "body_surface_canvas.hpp" // planetary_zoom_stepped - a goal press zooms in
#include "presentation.hpp"

#include "world/embargo.hpp"         // embargoes — the Embargo / Lift toggle
#include "world/import_rule.hpp"      // import_makers_scope: what each body makes (BL-1921)
#include "world/building_profit.hpp" // estimate_building_profit — the GDP read (once the retired seat screen's)
#include "world/fronts.hpp"          // current_fronts — front strength
#include "world/military_estimate.hpp" // units and strength, public (Ben, 2026-12-29)
#include "world/nation_ai.hpp"       // nation_land_borders - who may join on motive
#include "world/province.hpp"        // province_holder_for
#include "world/sentiment.hpp"
#include "world/stance.hpp"
#include "world/supply_system.hpp"   // dispatch_market_price — a convoy's value
#include "world/war.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ui {

namespace {

constexpr std::size_t k_trend_samples = 13; ///< Now and twelve monthly ticks back - the four quarters of diplomacy.md, open question 1 (BL-1642).
constexpr std::size_t k_trade_window  = 12; ///< Ticks (months) of landings the exposure reads - a year, the four quarters (BL-1642).

ImVec4 col4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

const char* name_of(const world& w, entity_id n)
{
    const char* s = owner_display_name(w, n);
    return (s != nullptr && s[0] != '\0') ? s : "Unknown nation";
}

/// The player's nation: the seat once the world is folded (every campaign start),
/// else the actor `player_actor` resolves.
entity_id me_of(const world& w)
{
    return w.nations.count(viewing_seat(w)) != 0 ? viewing_seat(w) : viewing_seat(w);
}

/// The nation whose ground market @p market's centre stands on (the trade
/// emitter's own reading), or null.
entity_id market_nation_of(const world& w, entity_id market)
{
    const auto m = w.markets.find(market);
    if (m == w.markets.end() || m->second.centre_tile == null_entity)
        return null_entity;
    const auto n = w.tile_to_nation.find(m->second.centre_tile);
    return n == w.tile_to_nation.end() ? null_entity : n->second;
}

/// Every nation that still holds ground, ascending id.
std::vector<entity_id> live_nations(const world& w)
{
    std::vector<entity_id> out;
    for (const auto& [id, n] : w.nations)
        if (!n.tiles.empty() && !n.ended) // BL-1562: an ended nation leaves the ledger
            out.push_back(id);
    std::sort(out.begin(), out.end());
    return out;
}

// ── Derived caches ─────────────────────────────────────────────────────────

/// Province -> political owner and nation -> provinces owned, re-derived when the
/// territory moves. Also clears the province name cache.
std::map<uint32_t, std::string> g_province_names;

void refresh_owners(const world& w, diplomacy_ledger_state& d)
{
    if (d.owners_generation == w.territory_generation && d.owners_catchment == w.catchment_generation
        && !d.province_owners.empty())
        return;
    d.owners_generation = w.territory_generation;
    d.owners_catchment  = w.catchment_generation;
    d.province_owners.clear();
    d.provinces_owned.clear();
    g_province_names.clear();
    for (const province& pr : w.provinces.provinces)
    {
        const entity_id o = province_owner(w, pr.id);
        if (o == null_entity)
            continue;
        d.province_owners[pr.id] = o;
        ++d.provinces_owned[o];
    }
    d.candidates_generation = ~std::uint64_t{0}; // the goal candidates follow the territory
}

/// LAND provinces @p n owns, off the owner cache: a peace that cedes every one of them
/// ends the nation (Ben, 2026-11-09; NATIONS.md § Elimination). Water does not count.
int land_provinces_owned(const world& w, const diplomacy_ledger_state& d, entity_id n)
{
    int k = 0;
    for (const auto& [pid, o] : d.province_owners)
        if (o == n && province_kind_of(w, pid) == province_kind::land)
            ++k;
    return k;
}

/// Where a province is, in the glossary's words: the population centre it holds
/// (a province has no name of its own — GLOSSARY.md § Province), "Province N"
/// where none stands in it. The Military ledger's reading.
const std::string& province_label(const world& w, uint32_t pid)
{
    const auto hit = g_province_names.find(pid);
    if (hit != g_province_names.end())
        return hit->second;
    entity_id best = null_entity;
    for (const auto& [cid, ctile] : w.population_centre_tile)
        if (w.provinces.province_of(ctile) == pid && (best == null_entity || cid < best))
            best = cid;
    std::string label;
    if (best != null_entity)
        if (const auto nm = w.population_centre_name.find(best);
            nm != w.population_centre_name.end() && !nm->second.empty())
            label = nm->second;
    if (label.empty())
        label = "Province " + std::to_string(pid);
    return g_province_names.emplace(pid, std::move(label)).first->second;
}

std::vector<uint32_t> provinces_of(const diplomacy_ledger_state& d, entity_id nation)
{
    std::vector<uint32_t> out;
    for (const auto& [pid, o] : d.province_owners)
        if (o == nation)
            out.push_back(pid);
    return out; // ascending: the map's order
}

/// GDP per nation per year — the retired seat screen's reading (NATIONS.md § GDP): the last
/// cleared quarter's output of every building on the nation's ground at its
/// market's price, times four. Once per econ tick, only while the ledger draws.
void refresh_gdp(const world& w, const recipe_registry& reg, const economy_report& rep,
                 diplomacy_ledger_state& d)
{
    if (d.gdp_tick == w.current_econ_tick)
        return;
    d.gdp_tick = w.current_econ_tick;
    d.gdp_year.clear();
    // BL-1885: the qualification ladder is public beside GDP, cached on the same tick.
    d.ladder.clear();
    for (const auto& [nid, row] : rep.qualification_ladder)
    {
        diplomacy_ledger_state::ladder_read lr;
        lr.workforce = row.workforce;
        lr.spare     = row.spare;
        for (int t = 0; t < 3; ++t)
            lr.heads[t] = row.heads[t];
        d.ladder[nid] = lr;
    }
    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    for (const auto& [bid, b] : w.buildings)
    {
        const auto n = w.tile_to_nation.find(b.tile);
        if (n == w.tile_to_nation.end())
            continue;
        const building_profit p = estimate_building_profit(w, reg, rep, bid);
        if (!p.has_data)
            continue;
        d.gdp_year[n->second] += static_cast<double>(p.revenue) * static_cast<double>(k_econ_ticks_per_year); // a tick is a month (BL-1642)
    }
}

// ── The UI-side history (not saved; the world keeps none) ───────────────────

void sample_history(const world& w, diplomacy_ledger_state& d)
{
    const int tick = w.current_econ_tick;
    if (tick == d.sampled_tick)
        return;
    if (tick < d.sampled_tick) // a load or a new world: the window restarts
    {
        d.trend.clear();
        d.convoys_seen.clear();
        d.landed.clear();
    }
    const bool had_sample = d.sampled_tick >= 0 && tick > d.sampled_tick;
    const int  prev_tick  = d.sampled_tick;
    d.sampled_tick = tick;

    const entity_id me = me_of(w);
    for (const entity_id n : live_nations(w))
    {
        if (n == me)
            continue;
        for (const auto& pr : {std::make_pair(n, me), std::make_pair(me, n)})
        {
            std::vector<sentiment_value>& v = d.trend[pr];
            v.push_back(sentiment_toward(w.sentiment, pr.first, pr.second));
            if (v.size() > k_trend_samples)
                v.erase(v.begin());
        }
    }

    // Landings: a convoy seen in flight last sample and gone now has landed — or
    // was cut. The live tick surfaces no cut record to the UI, so a vanished
    // convoy counts as landed only if it was DUE (its progress would reach the end
    // within the ticks since the sample: a cut mid-route was not) and its
    // destination market still stands on the nation recorded (a border that moved
    // mid-flight makes it some other pair's trade, or none).
    const int elapsed = std::max(1, tick - prev_tick);
    std::map<std::uint32_t, diplomacy_ledger_state::convoy_seen> now;
    for (const convoy_component& c : w.convoys)
    {
        const entity_id from = owner_home_nation(w, c.corp);
        const entity_id to   = market_nation_of(w, c.dest_market);
        if (from == null_entity || to == null_entity || from == to)
            continue;
        const auto m = w.markets.find(c.dest_market);
        const float price = m == w.markets.end()
            ? 0.0f : dispatch_market_price(m->second, static_cast<std::size_t>(c.cargo_resource));
        const float v = c.cargo_qty * price;
        if (std::isfinite(v) && v > 0.0f)
            now[c.id] = {from, to, c.dest_market, v, c.progress + c.speed >= 1.0f - 1e-4f};
    }
    if (had_sample)
    {
        std::map<std::pair<entity_id, entity_id>, float> landed;
        for (const auto& [id, seen] : d.convoys_seen)
        {
            if (now.find(id) != now.end())
                continue;
            // `due` is judged one tick ahead; over a longer gap (ticks run faster
            // than frames) any convoy may have arrived, so it is not judged.
            if (!seen.due && elapsed <= 1)
                continue; // gone before it could arrive: cut, not landed
            if (market_nation_of(w, seen.dest) != seen.to)
                continue; // the destination changed nation in flight
            landed[{seen.from, seen.to}] += seen.value;
        }
        d.landed.push_back(std::move(landed));
        if (d.landed.size() > k_trade_window)
            d.landed.erase(d.landed.begin());
    }
    d.convoys_seen = std::move(now);
}

/// The change over the trend window, per dimension; false with no window yet.
bool trend_of(const diplomacy_ledger_state& d, entity_id obs, entity_id subj, sentiment_value& delta)
{
    const auto it = d.trend.find({obs, subj});
    if (it == d.trend.end() || it->second.size() < 2)
        return false;
    const sentiment_value& a = it->second.front();
    const sentiment_value& b = it->second.back();
    delta.access = b.access - a.access;
    delta.trust  = b.trust - a.trust;
    delta.alarm  = b.alarm - a.alarm;
    return true;
}

// ── Drawing primitives ─────────────────────────────────────────────────────

const char* band_word(float v, const sentiment_params& p)
{
    switch (band_of(v, p))
    {
    case sentiment_band::adverse:    return "adverse";
    case sentiment_band::wary:       return "wary";
    case sentiment_band::neutral:    return "neutral";
    case sentiment_band::favourable: return "favourable";
    case sentiment_band::trusted:    return "trusted";
    }
    return "neutral";
}

/// The war context a sentiment row can be read back to: the open war between the
/// pair, else the last one closed. Empty when the pair has none.
std::string war_context(const world& w, entity_id a, entity_id b)
{
    char line[200];
    if (const war_record* war = war_between(w, a, b))
    {
        std::snprintf(line, sizeof line, "At war: %s declared on %s, tick %d.",
                      name_of(w, war->declarer), name_of(w, war->defender), war->opened_tick);
        return line;
    }
    for (auto it = w.war_history.rbegin(); it != w.war_history.rend(); ++it)
        if ((it->declarer == a && it->defender == b) || (it->declarer == b && it->defender == a))
        {
            const char* how = "an imposed cession";
            switch (it->end) // every end named: a ternary chain let a new end fall through
            {
            case war_end::white_peace:     how = "a white peace"; break;
            case war_end::cession:         how = "a cession"; break;
            case war_end::imposed_white:   how = "an imposed white peace"; break;
            case war_end::imposed_cession: how = "an imposed cession"; break;
            case war_end::capitulation:    how = "a capitulation"; break;
            }
            std::snprintf(line, sizeof line, "Last war: %s on %s, ticks %d-%d, ended in %s.",
                          name_of(w, it->declarer), name_of(w, it->defender), it->opened_tick,
                          it->closed_tick, how);
            return line;
        }
    return {};
}

/// BL-1470: the seeded war's cause, in grudge_event_line's words (`grudge_kind`).
const char* grudge_cause_words(uint8_t kind)
{
    switch (kind)
    {
    case 0: return "ground taken";
    case 1: return "the seat sacked";
    case 2: return "the border raided";
    case 3: return "a realm ended";
    case 4: return "a treaty broken";
    case 5: return "a faith sundered";
    }
    return "an old wrong";
}

/// BL-1470: the hover's cause line for one dimension of @p obs -> @p subj — its
/// largest contributing conduct and, on a row still carrying the seeded grudge,
/// the war that seeded it with its region and year. Empty with neither.
std::string cause_line(const world& w, entity_id obs, entity_id subj, sentiment_dimension dim)
{
    std::string out;
    if (const sentiment_contribution* c = sentiment_largest_contributor(w.sentiment, obs, subj, dim))
    {
        const float share = dim == sentiment_dimension::access ? c->access
                          : dim == sentiment_dimension::trust  ? c->trust
                                                               : c->alarm;
        char line[128];
        std::snprintf(line, sizeof line, "Largest cause: %s (%+.1f)", conduct_words(c->kind), share);
        out = line;
    }
    if (sentiment_contribution_of(w.sentiment, obs, subj, sentiment_factor_kind::historical_grudge))
    {
        const auto s = w.sentiment.seeds.find({obs, subj});
        if (s != w.sentiment.seeds.end())
        {
            const sentiment_seed_record& r = s->second;
            char line[256];
            const int  y  = r.year;
            const bool bc = y < 0;
            std::snprintf(line, sizeof line, "Seeded by an old war: %s at %s, %d %s",
                          grudge_cause_words(r.cause_kind),
                          r.region.empty() ? "an unnamed place" : r.region.c_str(),
                          bc ? -y : y, bc ? "BCE" : "CE");
            if (!out.empty())
                out += "\n";
            out += line;
        }
    }
    return out;
}

/// One signed bar: a track over [-limit, limit] with a centre tick, the value's
/// fill from the centre, the figure after it and a trend arrow. @p bad_high says
/// positive is the bad side (Alarm). Hover names the value, band, change, its
/// largest cause (BL-1470) and the war. Returns the bar's centre on screen.
ImVec2 sentiment_bar(const char* label, float v, bool has_trend, float delta, bool bad_high,
                     const sentiment_params& p, const std::string& context,
                     const std::string& cause = std::string())
{
    // One label column wide enough for the longest label, from wherever the row
    // starts (the expanded block is indented), so the bar never runs into it.
    const float lx = ImGui::GetCursorPosX();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine(lx + ImGui::CalcTextSize("Access").x + ui::px(10.0f));
    const float  h  = ImGui::GetTextLineHeight() * 0.62f;
    const float  bw = std::max(ui::px(60.0f), ImGui::GetContentRegionAvail().x - ui::px(74.0f));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float  y0 = p0.y + (ImGui::GetTextLineHeight() - h) * 0.5f;
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const float  cx = p0.x + bw * 0.5f;
    dl->AddRectFilled({p0.x, y0}, {p0.x + bw, y0 + h}, palette::sentiment_track, 2.0f);
    const float lim  = p.limit > 0.0f ? p.limit : 100.0f;
    const float frac = std::clamp(v / lim, -1.0f, 1.0f);
    const bool  good = bad_high ? v < 0.0f : v > 0.0f;
    const ImU32 fill = bad_high ? (v > 0.0f ? palette::sentiment_alarm : palette::positive)
                                : (good ? palette::positive : palette::negative);
    if (frac != 0.0f)
    {
        // A sliver stays visible for any non-zero value, so a small grudge reads.
        float x1 = cx + frac * bw * 0.5f;
        if (std::fabs(x1 - cx) < 2.0f) x1 = cx + (frac > 0.0f ? 2.0f : -2.0f);
        dl->AddRectFilled({std::min(cx, x1), y0}, {std::max(cx, x1), y0 + h}, fill, 1.0f);
    }
    dl->AddLine({cx, y0 - 2.0f}, {cx, y0 + h + 2.0f}, palette::text_secondary, 1.0f);
    ImGui::InvisibleButton(label, {bw, ImGui::GetTextLineHeight()});
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 centre{cx, p0.y + ImGui::GetTextLineHeight() * 0.5f};
    ImGui::SameLine();
    ImGui::Text("%+.1f", v);
    if (has_trend && std::fabs(delta) >= 0.05f)
    {
        ImGui::SameLine();
        const ImVec2 a  = ImGui::GetCursorScreenPos();
        const float  th = ImGui::GetTextLineHeight();
        const float  r  = th * 0.28f;
        const ImVec2 c{a.x + r + 1.0f, a.y + th * 0.5f};
        const bool   up = delta > 0.0f;
        const bool   better = bad_high ? !up : up;
        const ImU32  ac = better ? palette::positive : palette::negative;
        if (up) dl->AddTriangleFilled({c.x - r, c.y + r * 0.7f}, {c.x + r, c.y + r * 0.7f}, {c.x, c.y - r}, ac);
        else    dl->AddTriangleFilled({c.x - r, c.y - r * 0.7f}, {c.x + r, c.y - r * 0.7f}, {c.x, c.y + r}, ac);
        ImGui::Dummy({r * 2.0f + ui::px(2.0f), th});
    }
    if (hovered)
    {
        char head[96];
        std::snprintf(head, sizeof head, "%s %+.1f (%s)", label, v, band_word(v, p));
        std::string tip = head;
        if (has_trend)
        {
            char ch[64];
            std::snprintf(ch, sizeof ch, "\n%+.1f over the last four ticks", delta);
            tip += ch;
        }
        if (!cause.empty())
            tip += "\n" + cause;
        if (!context.empty())
            tip += "\n" + context;
        ImGui::SetTooltip("%s", tip.c_str());
    }
    return centre;
}

/// The three bars @p obs feels toward @p subj. BL-1470: @p access_at / @p
/// access_cause, when given, receive the Access bar's centre and its cause line
/// (the verify API publishes them so a capture can aim the hover).
void sentiment_block(const world& w, const diplomacy_ledger_state& d, const sentiment_params& p,
                     entity_id obs, entity_id subj, const std::string& context,
                     ImVec2* access_at = nullptr, std::string* access_cause = nullptr)
{
    const sentiment_value v = sentiment_toward(w.sentiment, obs, subj);
    sentiment_value dt;
    const bool has = trend_of(d, obs, subj, dt);
    // Two pushes, not one product: an id product overflows a signed int.
    ImGui::PushID(static_cast<int>(obs));
    ImGui::PushID(static_cast<int>(subj));
    // BL-1470: each bar's hover names its largest cause. Built every frame, before
    // the bar knows it is hovered; the read is a few map finds per bar.
    const std::string ac = cause_line(w, obs, subj, sentiment_dimension::access);
    const ImVec2 at = sentiment_bar("Access", v.access, has, dt.access, false, p, context, ac);
    if (access_at != nullptr) *access_at = at;
    if (access_cause != nullptr) *access_cause = ac;
    sentiment_bar("Trust",  v.trust,  has, dt.trust,  false, p, context,
                  cause_line(w, obs, subj, sentiment_dimension::trust));
    sentiment_bar("Alarm",  v.alarm,  has, dt.alarm,  true,  p, context,
                  cause_line(w, obs, subj, sentiment_dimension::alarm));
    ImGui::PopID();
    ImGui::PopID();
}

/// A stance chip: a small framed word.
void chip(const char* text, ImU32 colour)
{
    const ImVec2 ts  = ImGui::CalcTextSize(text);
    const ImVec2 p0  = ImGui::GetCursorScreenPos();
    const float  pad = 3.0f;
    ImDrawList*  dl  = ImGui::GetWindowDrawList();
    dl->AddRect(p0, {p0.x + ts.x + pad * 2.0f, p0.y + ts.y}, colour, 3.0f);
    dl->AddText({p0.x + pad, p0.y}, colour, text); // fit-exempt: the chip is sized to its measured text
    ImGui::Dummy({ts.x + pad * 2.0f, ts.y});
}

/// The row expander (DRILL_THROUGH.md: ⌄ becomes ⌃ while open), right-aligned so
/// every row's control sits in one column. Returns true when pressed.
/// A press that may be disabled; its reason is the tooltip (never ledger text —
/// the Military ledger's rule, Ben 2026-10-30). Publishes it for verify.
bool press(diplomacy_ledger_state& d, const char* label, const char* kind, entity_id nation,
           bool enabled, const std::string& reason, const char* tip = nullptr)
{
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = ImGui::Button(label);
    if (!enabled) ImGui::EndDisabled();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    d.presses.push_back({kind, nation, (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, enabled, reason});
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (!enabled && !reason.empty())     ImGui::SetTooltip("%s", reason.c_str());
        else if (tip != nullptr)             ImGui::SetTooltip("%s", tip);
    }
    return clicked && enabled;
}

corp_command command_for(const world& w, corp_verb verb, entity_id other)
{
    corp_command c;
    c.corp         = viewing_seat(w);
    c.verb         = verb;
    c.counterparty = other;
    c.air_provinces = no_air_provinces();
    return c;
}

void put_provinces(corp_command& c, const std::vector<uint32_t>& provs)
{
    c.air_provinces = no_air_provinces();
    for (std::size_t i = 0; i < provs.size() && i < c.air_provinces.size(); ++i)
        c.air_provinces[i] = provs[i];
}

/// "Kessar, Province 41 (held by you)" — a goal list with each holder.
std::string goals_line(const world& w, const std::vector<uint32_t>& goals, entity_id me)
{
    if (goals.empty())
        return "none named";
    std::string s;
    for (std::size_t i = 0; i < goals.size(); ++i)
    {
        if (i > 0) s += ", ";
        s += province_label(w, goals[i]);
        const entity_id h = province_holder_for(w, goals[i]);
        if (h != null_entity)
            s += std::string(" (") + (h == me ? "you" : name_of(w, h)) + ")";
    }
    return s;
}

// ── The declaration's preview cache ─────────────────────────────────────────

/// `declaration_price` and `war_justifications` walk every tile (the border test,
/// `nations_bordering`), so they run once per change, not every frame. The key is
/// everything they read that can move under an open declaration: the pair and
/// goals, the econ tick (sentiment folds once per tick), the territory and
/// catchment counters, and the sizes of the embargo, war, history and cession
/// tables (a press mid-tick moves those). Never saved; cleared by
/// `reset_diplomacy_ui`.
struct declaration_preview
{
    bool                  set = false;
    entity_id             me = null_entity, target = null_entity;
    std::vector<uint32_t> goals;
    int                   tick = 0;
    std::uint64_t         territory = 0, catchment = 0;
    std::size_t           embargoes = 0, wars = 0, history = 0, cessions = 0;
    std::size_t           hostile = 0, friends = 0;
    war_price             price;
    std::array<bool, k_war_justification_count> just{};
    /// BL-1705 (RELATIONS.md § 7, "The preview says whose opinion turns"): each nation
    /// whose Trust or Alarm band toward the declarer the price would move, and the
    /// nations that may join either side. Read from the same rows `declare_war` charges.
    struct band_shift
    {
        entity_id nation  = null_entity;
        bool      borders = false, target = false;
        float     trust0 = 0.0f, trust1 = 0.0f, alarm0 = 0.0f, alarm1 = 0.0f;
        int       steps = 0; ///< Band steps moved, Trust and Alarm summed.
    };
    std::vector<band_shift> shifts;
    std::vector<entity_id>  join_them, join_you;
};
declaration_preview g_preview;

/// The motive a rival's declaration needs: (adverse Trust + Alarm) / limit at this share,
/// or a justification that holds. MIRRORS `k_war_ai_min_motive` in world/corp_ai.cpp,
/// which is file-local there - the preview names who MAY join, and must read the same
/// edge the scorer does. Change both together.
constexpr float k_preview_motive_share = 0.025f;

/// Alarm reads bad-high: a band word for Alarm is the band of its negation, so a
/// rise reads toward the hostile end as a Trust fall does.
sentiment_band alarm_band(float alarm, const sentiment_params& p) { return band_of(-alarm, p); }

void fill_opinion(const world& w, const sentiment_params& sp, entity_id me, entity_id target,
                  declaration_preview& c)
{
    c.shifts.clear();
    c.join_them.clear();
    c.join_you.clear();
    if (!c.price.valid)
        return;
    const float lim = sp.limit > 0.0f ? sp.limit : 100.0f;
    struct delta { float t = 0.0f, a = 0.0f; bool borders = false, target = false; };
    std::map<entity_id, delta> by;
    for (const war_price_row& r : c.price.rows)
    {
        delta& dl = by[r.observer];
        dl.t += r.trust;
        dl.a += r.alarm;
        dl.borders = dl.borders || r.borders;
        dl.target  = dl.target || r.kind == sentiment_factor_kind::hostility_declared;
    }
    for (const auto& [n, dl] : by)
    {
        const sentiment_value v = sentiment_toward(w.sentiment, n, me);
        declaration_preview::band_shift b;
        b.nation  = n;
        b.borders = dl.borders;
        b.target  = dl.target;
        b.trust0  = v.trust;
        b.trust1  = std::clamp(v.trust + dl.t, -lim, lim);
        b.alarm0  = v.alarm;
        b.alarm1  = std::clamp(v.alarm + dl.a, -lim, lim);
        b.steps   = std::abs(static_cast<int>(band_of(b.trust1, sp)) - static_cast<int>(band_of(b.trust0, sp)))
                  + std::abs(static_cast<int>(alarm_band(b.alarm1, sp)) - static_cast<int>(alarm_band(b.alarm0, sp)));
        if (b.steps > 0)
            c.shifts.push_back(b);
    }
    // Toward the hostile end first (every shift a declaration makes is toward it, so the
    // larger move leads), neighbours first among equals, then the larger Trust fall.
    std::stable_sort(c.shifts.begin(), c.shifts.end(), [](const auto& a, const auto& b) {
        if (a.steps != b.steps) return a.steps > b.steps;
        if (a.borders != b.borders) return a.borders;
        return (a.trust1 - a.trust0) < (b.trust1 - b.trust0);
    });
    // Who may join (RELATIONS.md § Joining a war, "Who asks"): public facts only -
    // stance, wars, and the sentiment toward you the ledger already shows. A motive alone
    // is not enough: the scorer asks to join only across a supplied land front, so a
    // nation that does not border you never asks on motive - the map shows who borders.
    const auto land = nation_land_borders(w);
    const auto mine = land.find(me);
    for (const auto& [n, nat] : w.nations)
    {
        if (n == me || n == target || nat.ended || nat.tiles.empty())
            continue;
        const auto it = by.find(n);
        const float t1 = sentiment_toward(w.sentiment, n, me).trust + (it == by.end() ? 0.0f : it->second.t);
        const float a1 = sentiment_toward(w.sentiment, n, me).alarm + (it == by.end() ? 0.0f : it->second.a);
        const bool borders_me = mine != land.end() && mine->second.count(n) > 0;
        bool motive = borders_me && (std::max(0.0f, -t1) + std::max(0.0f, a1)) / lim >= k_preview_motive_share;
        if (!motive && borders_me)
        {
            const auto j = war_justifications(w, sp, n, me, {});
            motive = std::any_of(j.begin(), j.end(), [](bool x) { return x; });
        }
        if (are_friends(w, n, target) || motive)
            c.join_them.push_back(n);
        if (is_hostile(w, n, target) || at_war(w, n, target))
            c.join_you.push_back(n);
    }
}

/// The expanded row's front strengths, recomputed once a day (draw_expanded).
/// Cleared by `reset_diplomacy_ui`: its key can repeat across worlds.
struct front_read
{
    entity_id me = null_entity, them = null_entity;
    int tick = -1, day = -1;
    std::uint64_t territory = 0;
    std::size_t units = 0;
    bool border_me = false, border_them = false;
    int64_t f_me = 0, f_them = 0;
    military_estimate mil_me, mil_them; ///< both nations' forces, on the same daily key
};
front_read g_fronts;

const declaration_preview& cached_preview(const world& w, const sentiment_params& sp, entity_id me,
                                          entity_id target, const std::vector<uint32_t>& goals)
{
    declaration_preview& c = g_preview;
    if (c.set && c.me == me && c.target == target && c.goals == goals && c.tick == w.current_econ_tick
        && c.territory == w.territory_generation && c.catchment == w.catchment_generation
        && c.embargoes == w.nation_embargoes.size() && c.wars == w.wars.size()
        && c.history == w.war_history.size() && c.cessions == w.province_cessions.size()
        && c.hostile == w.corp_hostile_pairs.size() && c.friends == w.corp_friend_pairs.size())
        return c;
    c.set       = true;
    c.me        = me;
    c.target    = target;
    c.goals     = goals;
    c.tick      = w.current_econ_tick;
    c.territory = w.territory_generation;
    c.catchment = w.catchment_generation;
    c.embargoes = w.nation_embargoes.size();
    c.wars      = w.wars.size();
    c.history   = w.war_history.size();
    c.cessions  = w.province_cessions.size();
    c.price     = declaration_price(w, sp, me, target, goals);
    c.hostile   = w.corp_hostile_pairs.size();
    c.friends   = w.corp_friend_pairs.size();
    c.just      = war_justifications(w, sp, me, target, goals);
    fill_opinion(w, sp, me, target, c);
    return c;
}

// ── The declaration ────────────────────────────────────────────────────────

void refresh_candidates(diplomacy_ledger_state& d)
{
    if (d.declare_target == null_entity)
    {
        d.goal_candidates.clear();
        return;
    }
    if (d.candidates_generation == d.owners_generation && !d.goal_candidates.empty())
        return;
    d.candidates_generation = d.owners_generation;
    d.goal_candidates = provinces_of(d, d.declare_target);
    // A goal whose province is no longer the target's drops out of the pick.
    d.goals.erase(std::remove_if(d.goals.begin(), d.goals.end(), [&](uint32_t g) {
                      return !std::binary_search(d.goal_candidates.begin(), d.goal_candidates.end(), g);
                  }),
                  d.goals.end());
}

void draw_declaration(const world& w, const recipe_registry& reg, ui_state& s, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const entity_id target = d.declare_target;
    const bool answer = d.declare_answer;
    const sentiment_params& sp = reg.sentiment();

    ImGui::Separator();
    if (d.scroll_to_decl)
    {
        ImGui::SetScrollHereY(0.0f); // a just-opened declaration's head to the column top
        d.scroll_to_decl = false;
        d.scroll_to_row  = false;
    }
    ImGui::TextColored(col4(palette::war_goal_chosen), answer ? "Answer %s" : "Declare war on %s",
                       name_of(w, target));
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(answer ? "Name up to three of their provinces as your goals. Answering is free."
                                 : "Click their provinces on the map to choose up to three goals.");

    // Goals.
    ImGui::Text("Goals (%d of %d)", static_cast<int>(d.goals.size()), static_cast<int>(k_war_goals_max));
    if (d.goals.empty())
        ImGui::TextDisabled("  Click one of their provinces on the map.");
    for (std::size_t i = 0; i < d.goals.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        ImGui::Bullet();
        ImGui::SameLine();
        ImGui::TextUnformatted(province_label(w, d.goals[i]).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("x"))
        {
            d.goals.erase(d.goals.begin() + static_cast<long>(i));
            ImGui::PopID();
            break;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Remove this goal (or click the province again).");
        ImGui::PopID();
    }

    std::vector<uint32_t> goals = d.goals;
    std::sort(goals.begin(), goals.end());
    d.decl_goals      = static_cast<int>(goals.size());
    d.decl_candidates = static_cast<int>(d.goal_candidates.size());

    bool        can_send = !goals.empty();
    std::string reason   = goals.empty() ? "Choose at least one goal on the map." : std::string();

    // The decision row. Drawn directly under the summed price (so at the 1280x720
    // floor it is on screen without scrolling past the per-nation table), or at the
    // foot when there is no price to show. Returns true when the flow closed.
    bool decided = false;
    const auto decide = [&]() -> bool {
        decided = true;
        if (press(d, answer ? "Answer" : "Declare", answer ? "answer" : "declare", target, can_send, reason))
        {
            if (!d.attack_units.empty() && d.attack_tile != null_entity)
            {
                // A declare-and-attack: app's unit-order block checks every march first,
                // files the declaration (or the answer) with these goals, then marches.
                s.pending_unit_order_units   = d.attack_units;
                s.pending_unit_order_tile    = d.attack_tile;
                s.pending_unit_order_declare = target;
                s.pending_unit_order_attack  = true;
                s.pending_unit_order_goals   = goals;
            }
            else
            {
                corp_command c = command_for(w, answer ? corp_verb::answer_war : corp_verb::declare_war, target);
                put_provinces(c, goals);
                d.pending.push_back(c);
            }
            close_declaration(s);
            return true;
        }
        ImGui::SameLine();
        if (press(d, "Cancel", "cancel", target, true, {}, "Close the declaration. Nothing is sent (Escape too)."))
        {
            close_declaration(s);
            return true;
        }
        return false;
    };

    if (!answer)
    {
        // Justifications — every opening row, marked holding or not.
        const declaration_preview& pv = cached_preview(w, sp, me, target, goals);
        const auto& just = pv.just;
        ImGui::Text("Justifications");
        for (std::size_t i = 0; i < k_war_justification_count; ++i)
        {
            // The row's authored id ("lost_ground") in words: "Lost ground".
            std::string nm = war_justification_rows()[i].name;
            std::replace(nm.begin(), nm.end(), '_', ' ');
            if (!nm.empty()) nm[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(nm[0])));
            if (just[i]) ImGui::TextColored(col4(palette::positive), "  + %s", nm.c_str());
            else         ImGui::TextDisabled("  - %s", nm.c_str());
        }

        // The price — what declare_war will charge, summed and per neighbour.
        const war_price& price = pv.price;
        d.decl_valid     = price.valid;
        d.decl_justified = price.justified;
        d.decl_trust     = price.sum_trust;
        d.decl_alarm     = price.sum_alarm;
        d.decl_observers = 0;
        ImGui::Text("Price");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The Trust every other nation loses toward you and the Alarm it gains. A "
                              "justification that holds halves it; neighbours watch twice as hard.");
        if (!goals.empty() && !price.valid)
        {
            can_send = false;
            reason   = truce_between(w, me, target) ? "A truce stands."
                     : war_between(w, me, target) != nullptr ? "A war already stands between you."
                                                              : "The declaration would be refused.";
        }
        if (price.valid)
        {
            ImGui::TextColored(col4(palette::negative), "  Trust %+.1f   Alarm %+.1f  (all nations)",
                               price.sum_trust, price.sum_alarm);
            if (price.justified)
                ImGui::TextColored(col4(palette::positive), "  Justified: the price is halved.");
            if (!price.charged)
                ImGui::TextDisabled("  Nothing is charged while the world settles.");
            if (decide())
                return;
            // BL-1705 (diplomacy.md § The declaration, "Whose opinion turns"): one row per
            // nation whose Trust or Alarm band toward you would change, in words; the
            // figures are the row's hover. Then who may join either side.
            d.decl_observers = 0;
            for (const war_price_row& r : price.rows)
                if (r.kind == sentiment_factor_kind::war_declared)
                    ++d.decl_observers;
            const char* arrow = " \xE2\x86\x92 ";
            ImGui::Text("Whose opinion turns");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Each nation whose Trust or Alarm band toward you the price would move. "
                                  "Hover a row for the figures.\n* a neighbour of you or of %s: it watches "
                                  "twice as hard.", name_of(w, target));
            if (pv.shifts.empty())
                ImGui::TextDisabled("  No nation's band would change.");
            for (const declaration_preview::band_shift& b : pv.shifts)
            {
                ++d.decl_band_rows;
                std::string line = std::string("  ") + name_of(w, b.nation) + (b.borders ? " *" : "")
                                 + (b.target ? " (target)" : "") + ": ";
                bool first = true;
                if (band_of(b.trust0, sp) != band_of(b.trust1, sp))
                {
                    line += std::string("Trust ") + band_word(b.trust0, sp) + arrow + band_word(b.trust1, sp);
                    first = false;
                }
                if (alarm_band(b.alarm0, sp) != alarm_band(b.alarm1, sp))
                {
                    if (!first) line += ", ";
                    line += std::string("Alarm ") + band_word(-b.alarm0, sp) + arrow + band_word(-b.alarm1, sp);
                }
                // Wrapped (Ben's 2026-11-19 live click): a long name with both bands spilled
                // off the ledger's edge. Indented under the name so a wrapped row reads as one.
                ImGui::PushStyleColor(ImGuiCol_Text, col4(b.target ? palette::war_goal_chosen : palette::text_secondary));
                ImGui::TextWrapped("%s", line.c_str());
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s toward you\nTrust %+.1f -> %+.1f (%+.1f)\nAlarm %+.1f -> %+.1f (%+.1f)%s",
                                      name_of(w, b.nation), b.trust0, b.trust1, b.trust1 - b.trust0, b.alarm0,
                                      b.alarm1, b.alarm1 - b.alarm0,
                                      b.borders ? "\nA neighbour: it watches twice as hard." : "");
            }
            const auto join_list = [&](const char* head, const char* tip, const std::vector<entity_id>& ns, int& count) {
                ImGui::Text("%s", head);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", tip);
                if (ns.empty())
                    ImGui::TextDisabled("  None.");
                for (const entity_id n : ns)
                {
                    ++count;
                    ImGui::TextDisabled("  %s", name_of(w, n));
                }
            };
            char them_tip[256];
            std::snprintf(them_tip, sizeof them_tip,
                          "Nations that may ask to join %s's side: its friends, and each nation whose opinion "
                          "of you, once the price is charged, would give it a reason to fight you.",
                          name_of(w, target));
            char you_tip[200];
            std::snprintf(you_tip, sizeof you_tip,
                          "Nations that may ask to join your side: each one hostile to %s or already at war with it.",
                          name_of(w, target));
            join_list("May join them", them_tip, pv.join_them, d.decl_join_them);
            join_list("May join you", you_tip, pv.join_you, d.decl_join_you);
        }
    }
    else
    {
        d.decl_valid = true;
        ImGui::TextDisabled("Answering is free.");
    }

    if (!decided)
        decide();
}

// ── Nations ─────────────────────────────────────────────────────────────────

struct nation_row
{
    entity_id id = null_entity;
    bool hostile_out = false, hostile_in = false, friends = false, offer_out = false, offer_in = false;
    bool at_war = false, truce = false;
    sentiment_value toward_me;
};

/// Summed public strength (technology included) of @p nation's units standing on its fronts toward @p other;
/// false when the pair shares no front.
bool front_strength(const world& w, entity_id nation, entity_id other, int64_t& out)
{
    out = 0;
    std::set<entity_id> span;
    for (const front& f : current_fronts(w, nation))
        if (f.neighbour == other)
            span.insert(f.span.begin(), f.span.end());
    if (span.empty())
        return false;
    for (const auto& [uid, u] : w.units)
        if (u.owner == nation && span.count(u.position) != 0)
            out += public_unit_strength(w, u);
    return true;
}

void draw_expanded(const world& w, const recipe_registry& reg, const std::vector<corp_standing>& standings,
                   ui_state& s, const nation_row& r, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const sentiment_params& sp = reg.sentiment();
    const entity_id them = r.id;
    ImGui::Indent(ui::px(8.0f));

    // Your sentiment toward them.
    ImGui::TextDisabled("You toward them");
    sentiment_block(w, d, sp, me, them, war_context(w, me, them));

    // Power — public figures only (reach, market share, GDP); never a treasury.
    ImGui::TextDisabled("Power  (them / you)");
    const corp_standing* st_them = nullptr;
    const corp_standing* st_me   = nullptr;
    for (const corp_standing& c : standings)
    {
        if (c.corp == them) st_them = &c;
        if (c.corp == me)   st_me   = &c;
    }
    ImGui::Text("  Reach %d / %d bodies", st_them ? st_them->reach_bodies : 0, st_me ? st_me->reach_bodies : 0);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Bodies with at least one of the nation's buildings.");
    ImGui::Text("  Market share %s / %s", fmt::percent(st_them ? st_them->market_share : 0.0).c_str(),
                fmt::percent(st_me ? st_me->market_share : 0.0).c_str());
    const auto g_them = d.gdp_year.find(them), g_me = d.gdp_year.find(me);
    ImGui::Text("  GDP %s / %s a year",
                g_them == d.gdp_year.end() ? "-" : fmt::credits(g_them->second).c_str(),
                g_me == d.gdp_year.end() ? "-" : fmt::credits(g_me->second).c_str());
    // BL-1885 (qualification ladder): the share of each workforce employed qualified,
    // public as GDP is; the hover splits it by tier.
    {
        const auto l_them = d.ladder.find(them), l_me = d.ladder.find(me);
        const auto employed = [](const diplomacy_ledger_state::ladder_read& l) {
            return l.workforce > 0.0f ? (l.heads[0] + l.heads[1] + l.heads[2]) / l.workforce : 0.0f;
        };
        ImGui::Text("  Qualified %s / %s of the workforce",
                    l_them == d.ladder.end() ? "-" : fmt::percent(employed(l_them->second), 1).c_str(),
                    l_me == d.ladder.end() ? "-" : fmt::percent(employed(l_me->second), 1).c_str());
        if (ImGui::IsItemHovered())
        {
            std::string tip = "Workers employed at each qualified tier, them / you.";
            const char* names[3] = {"Technical", "Advanced", "Expert"};
            for (int t = 0; t < 3; ++t)
            {
                tip += "\n";
                tip += names[t];
                tip += "  ";
                tip += l_them == d.ladder.end() ? std::string("-") : fmt::abbreviate(1000.0 * l_them->second.heads[t]);
                tip += " / ";
                tip += l_me == d.ladder.end() ? std::string("-") : fmt::abbreviate(1000.0 * l_me->second.heads[t]);
            }
            ImGui::SetTooltip("%s", tip.c_str());
        }
    }
    // Fronts and unit positions move at most once a day: recompute per day, per
    // row, not per frame (`current_fronts` re-derives when its cache is stale).
    front_read& fr = g_fronts;
    if (fr.me != me || fr.them != them || fr.tick != w.current_econ_tick
        || fr.day != w.construction_quarter_day || fr.territory != w.territory_generation
        || fr.units != w.units.size())
    {
        fr.me = me; fr.them = them; fr.tick = w.current_econ_tick; fr.day = w.construction_quarter_day;
        fr.territory = w.territory_generation; fr.units = w.units.size();
        fr.border_me   = front_strength(w, me, them, fr.f_me);
        fr.border_them = front_strength(w, them, me, fr.f_them);
        fr.mil_me   = nation_military_estimate(w, reg, me);
        fr.mil_them = nation_military_estimate(w, reg, them);
    }
    // Forces: public, technology included (Ben, 2026-12-29). An estimate, so two figures.
    {
        const military_estimate &t = fr.mil_them, &m = fr.mil_me;
        const auto about = [](int64_t v) {
            if (v <= 0)
                return std::string("0");
            std::string t = "~" + fmt::abbreviate(static_cast<double>(estimate_round(v)));
            if (const std::size_t dot = t.find(".0"); dot != std::string::npos)
                t.erase(dot, 2); // "~96k", not "~96.0k": two figures, no more
            return t;
        };
        const auto worth = [](int64_t permille) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%.1f", static_cast<double>(permille) / 1000.0);
            return std::string(buf);
        };
        ImGui::Text("  Land units %d / %d", t.land_units, m.land_units);
        ImGui::Text("  Military strength %s / %s", about(t.land_strength).c_str(), about(m.land_strength).c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("An estimate of what each side's land units are worth:\n"
                              "their men, kit, supplies and technology.");
        if (t.wings > 0 || m.wings > 0)
        {
            ImGui::Text("  Air wings %d / %d", t.wings, m.wings);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Worth about %s / %s wings at full strength, technology included.",
                                  worth(t.wing_strength_permille).c_str(), worth(m.wing_strength_permille).c_str());
        }
        if (t.ships > 0 || m.ships > 0)
        {
            ImGui::Text("  Ships %d / %d", t.ships, m.ships);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The fighting ships are worth about %s / %s at full strength, technology included.",
                                  worth(t.ship_strength_permille).c_str(), worth(m.ship_strength_permille).c_str());
        }
    }
    const int64_t f_me = fr.f_me, f_them = fr.f_them;
    const bool border_me = fr.border_me, border_them = fr.border_them;
    if (border_me || border_them)
        ImGui::Text("  Front strength %lld / %lld", static_cast<long long>(f_them), static_cast<long long>(f_me));
    else
        ImGui::Text("  Front strength: no border");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The summed strength, technology included, of the units each side\nstands on the fronts you share.");

    // Trade exposure — what a war would cut (hostile cargo is intercepted).
    double imp_all = 0.0, imp_them = 0.0, exp_all = 0.0, exp_them = 0.0;
    for (const auto& tick : d.landed)
        for (const auto& [pr, v] : tick)
        {
            if (pr.second == me) { imp_all += v; if (pr.first == them)  imp_them += v; }
            if (pr.first == me)  { exp_all += v; if (pr.second == them) exp_them += v; }
        }
    ImGui::TextDisabled("Trade exposure");
    if (d.landed.empty())
        ImGui::Text("  No ticks watched yet.");
    else
    {
        ImGui::Text("  Imports from them %s", imp_all > 0.0 ? fmt::percent(imp_them / imp_all).c_str() : "-");
        ImGui::Text("  Exports to them %s", exp_all > 0.0 ? fmt::percent(exp_them / exp_all).c_str() : "-");
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Shares of the cargo landed between nations over the last %d months this "
                          "session has watched. A war cuts it: hostile cargo is intercepted.",
                          static_cast<int>(k_trade_window));

    // Friendship — offer, withdraw, accept.
    ImGui::Spacing();
    if (r.offer_in)
    {
        if (press(d, "Accept friendship", "accept_friendship", them, true, {}, "They offered friendship."))
            d.pending.push_back(command_for(w, corp_verb::accept_friendship, them));
    }
    else if (r.friends || r.offer_out)
    {
        if (press(d, "Withdraw", "withdraw", them, !r.at_war, "At war: only peace ends a war.",
                  r.friends ? "End the friendship." : "Withdraw your friendship offer."))
            d.pending.push_back(command_for(w, corp_verb::return_to_neutral, them));
    }
    else
    {
        const std::string why = r.at_war ? "At war: only peace ends a war."
                              : r.hostile_out ? "You are hostile toward them."
                                              : std::string();
        if (press(d, "Offer friendship", "offer_friendship", them, why.empty(), why))
            d.pending.push_back(command_for(w, corp_verb::offer_friendship, them));
    }
    ImGui::SameLine();
    // Embargo / Lift — a TOGGLE (diplomacy.md § 5): its state is visible (the
    // press reads "Lift" in the active colour while the embargo stands), and
    // pressing it while active repeals. Both go through `set_embargo`.
    {
        const bool on = embargoes(w, me, them);
        if (on)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool hit = press(d, on ? "Lift" : "Embargo", on ? "lift" : "embargo", them, true, {},
                               on ? "Your embargo stands: none of their cargo lands in your markets. Press to lift it."
                                  : "Embargo them: none of their cargo lands in your markets.");
        if (on)
            ImGui::PopStyleColor();
        if (hit)
        {
            corp_command c = command_for(w, corp_verb::set_embargo, them);
            c.order = on ? 0u : 1u;
            d.pending.push_back(c);
        }
    }

    // Declare war / the war's score and Offer peace.
    if (r.at_war)
    {
        const war_record* war = war_between(w, me, them);
        const int sc = war ? war_score(w, *war) : 0;
        const int mine = (war && war_side(*war, me) == 0) ? sc : -sc; // per side (BL-1706)
        ImGui::Text("War score %+d", mine);
        ImGui::SameLine();
        if (press(d, "Offer peace", "peace_open", them, true, {}, "Open the war in the Wars tab."))
        {
            d.view       = 1;
            d.peace_with = them;
            d.peace_gain.clear();
            d.peace_give.clear();
        }
    }
    else if (d.declare_target != them)
    {
        int left = 0;
        if (const auto t = w.truces.find(canonical_pair(me, them)); t != w.truces.end())
            left = t->second - w.current_econ_tick;
        const std::string why = r.truce ? "A truce stands for " + std::to_string(left) + " more ticks." : std::string();
        if (press(d, "Declare war", "declare_open", them, why.empty(), why,
                  "Choose goals on the map; the price shows before anything is sent."))
            open_declaration(w, s, them);
    }

    if (d.declare_target == them && !d.declare_answer)
        draw_declaration(w, reg, s, me);
    ImGui::Unindent(ui::px(8.0f));
}

void draw_nations(const world& w, const recipe_registry& reg, const std::vector<corp_standing>& standings,
                  ui_state& s, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const sentiment_params& sp = reg.sentiment();

    std::vector<nation_row> rows;
    for (const entity_id n : live_nations(w))
    {
        if (n == me)
            continue;
        nation_row r;
        r.id          = n;
        r.hostile_out = is_hostile(w, me, n);
        r.hostile_in  = is_hostile(w, n, me);
        r.friends     = are_friends(w, me, n);
        r.offer_out   = has_pending_friendship_offer(w, me, n);
        r.offer_in    = has_pending_friendship_offer(w, n, me);
        r.at_war      = at_war(w, me, n);
        r.truce       = truce_between(w, me, n);
        r.toward_me   = sentiment_toward(w.sentiment, n, me);
        rows.push_back(r);
    }
    // Hostile first, then by Alarm toward you, highest first; id breaks ties.
    std::stable_sort(rows.begin(), rows.end(), [](const nation_row& a, const nation_row& b) {
        const bool ha = a.hostile_out || a.hostile_in || a.at_war;
        const bool hb = b.hostile_out || b.hostile_in || b.at_war;
        if (ha != hb) return ha;
        if (a.toward_me.alarm != b.toward_me.alarm) return a.toward_me.alarm > b.toward_me.alarm;
        return a.id < b.id;
    });

    if (rows.empty())
    {
        ImGui::TextDisabled("No other nation holds ground.");
        return;
    }

    // Every nation publishes its sentiment for verify; the chosen one draws.
    const auto chosen = std::find_if(rows.begin(), rows.end(),
                                     [&](const nation_row& r) { return r.id == d.expanded; });
    if (chosen == rows.end())
        d.expanded = rows.front().id;
    const nation_row& cur = chosen == rows.end() ? rows.front() : *chosen;

    // THE SELECTOR (BL-1511; diplomacy.md § 1): a cross-cutting selector, so exempt from the
    // toggle rule. It switches its target and has nothing to undo. Lists hostile first,
    // then by Alarm toward you (above); each entry names its stance.
    const auto stance_word = [](const nation_row& r) -> const char* {
        return r.at_war ? "At war" : r.truce ? "Truce"
             : (r.hostile_out || r.hostile_in) ? "Hostile"
             : r.friends ? "Friend" : "";
    };
    if (d.scroll_to_row)
    {
        ImGui::SetScrollHereY(0.0f);
        d.scroll_to_row = false;
    }
    d.combo_items.clear();
    ImGui::SetNextItemWidth(-1.0f);
    const bool combo_open = ImGui::BeginCombo("##diplomacy_nation", name_of(w, cur.id));
    d.combo_x = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    d.combo_y = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Choose a nation, or press one on the map under the Nations lens.");
    if (combo_open)
    {
        for (const nation_row& r : rows)
        {
            ImGui::PushID(static_cast<int>(r.id));
            const ImVec2 sw = ImGui::GetCursorScreenPos();
            const float  th = ImGui::GetTextLineHeight();
            char label[96];
            const char* word = stance_word(r);
            std::snprintf(label, sizeof label, word[0] != '\0' ? "   %s  (%s)" : "   %s", name_of(w, r.id), word);
            if (ImGui::Selectable(label, r.id == cur.id))
            {
                d.expanded = r.id;
                d.scroll_to_row = true;
            }
            d.combo_items.push_back({r.id,
                                     (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
                                     (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f});
            ImGui::GetWindowDrawList()->AddRectFilled({sw.x, sw.y + ui::px(2.0f)}, {sw.x + ui::px(6.0f), sw.y + th - ui::px(2.0f)},
                                                      palette::nation_colour(r.id));
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    // The chosen nation: its swatch and chips, its sentiment toward you, then its detail.
    ImGui::PushID(static_cast<int>(cur.id));
    {
        const nation_row& r = cur;
        const ImVec2 sw = ImGui::GetCursorScreenPos();
        const float  th = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddRectFilled({sw.x, sw.y + ui::px(2.0f)}, {sw.x + ui::px(4.0f), sw.y + th - ui::px(2.0f)},
                                                  palette::nation_colour(r.id));
        ImGui::Dummy({6.0f, th});
        ImGui::SameLine();
        if (r.at_war)             { chip("At war", palette::front_hostile); ImGui::SameLine(); }
        else if (r.truce)         { chip("Truce", palette::front_neutral); ImGui::SameLine(); }
        ImGui::TextDisabled("you:");
        ImGui::SameLine();
        if (r.hostile_out)        chip("Hostile", palette::front_hostile);
        else if (r.friends)       chip("Friend", palette::front_friendly);
        else if (r.offer_out)     chip("Offer sent", palette::front_friendly);
        else                      chip("Neutral", palette::neutral);
        ImGui::SameLine();
        ImGui::TextDisabled("them:");
        ImGui::SameLine();
        if (r.hostile_in)         chip("Hostile", palette::front_hostile);
        else if (r.friends)       chip("Friend", palette::front_friendly);
        else if (r.offer_in)      chip("Offer pending", palette::front_friendly);
        else                      chip("Neutral", palette::neutral);

        // Their sentiment toward you.
        ImVec2      access_at{-1.0f, -1.0f};
        std::string access_cause;
        sentiment_block(w, d, sp, r.id, me, war_context(w, r.id, me), &access_at, &access_cause);

        for (const nation_row& each : rows)
        {
            const bool is_cur = each.id == r.id;
            d.rows.push_back({each.id, -1.0f, -1.0f, is_cur, each.hostile_out, each.hostile_in, each.friends,
                              each.at_war, each.truce, each.toward_me.access, each.toward_me.trust,
                              each.toward_me.alarm, is_cur ? access_at.x : -1.0f, is_cur ? access_at.y : -1.0f,
                              is_cur ? access_cause : std::string{}});
        }

        draw_expanded(w, reg, standings, s, r, me);
    }
    ImGui::PopID();
}

// ── Wars ────────────────────────────────────────────────────────────────────

/// The war score as a centred bar, positive to the side it is read from. True while the
/// bar or its figure is hovered (BL-1709: the hover carries exhaustion and days).
bool score_bar(int score)
{
    const float  h  = ImGui::GetTextLineHeight() * 0.62f;
    const float  bw = std::max(ui::px(60.0f), ImGui::GetContentRegionAvail().x - ui::px(50.0f));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float  y0 = p0.y + (ImGui::GetTextLineHeight() - h) * 0.5f;
    const float  cx = p0.x + bw * 0.5f;
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({p0.x, y0}, {p0.x + bw, y0 + h}, palette::sentiment_track, 2.0f);
    const float x1 = cx + std::clamp(score / 100.0f, -1.0f, 1.0f) * bw * 0.5f;
    if (score != 0)
        dl->AddRectFilled({std::min(cx, x1), y0}, {std::max(cx, x1), y0 + h},
                          score > 0 ? palette::positive : palette::negative, 1.0f);
    dl->AddLine({cx, y0 - 2.0f}, {cx, y0 + h + 2.0f}, palette::text_secondary, 1.0f);
    ImGui::Dummy({bw, ImGui::GetTextLineHeight()});
    bool hovered = ImGui::IsItemHovered();
    ImGui::SameLine();
    ImGui::Text("%+d", score);
    return hovered || ImGui::IsItemHovered();
}

std::string terms_line(const world& w, const peace_terms& t)
{
    if (t.kind == peace_kind::white)
        return "white peace";
    return std::string("cession to ") + name_of(w, t.gainer) + ": " + goals_line(w, t.provinces, null_entity);
}

/// The peace composer on a war the player is party to.
void draw_peace(const world& w, ui_state& s, const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const entity_id other = war.declarer == me ? war.defender : war.declarer;
    const int sc = war_score(w, war);
    const int mine = war.declarer == me ? sc : -sc;
    const bool impose = mine >= 100;

    // A pending offer on this war.
    if (const auto o = w.peace_offers.find({war.declarer, war.defender}); o != w.peace_offers.end())
    {
        if (o->second.offerer == other)
        {
            ImGui::TextWrapped("%s offers %s.", name_of(w, other), terms_line(w, o->second.terms).c_str());
            // Terms that take every province the loser owns end its nation (Ben, 2026-11-09).
            if (o->second.terms.kind == peace_kind::cession)
            {
                const entity_id loser = o->second.terms.gainer == me ? other : me;
                if (land_provinces_owned(w, d, loser) <= static_cast<int>(o->second.terms.provinces.size()))
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::negative), "%s",
                                       loser == me ? "Accepting cedes your last province: your nation ends."
                                                   : "These terms end their nation.");
            }
            if (press(d, "Accept", "accept_peace", other, true, {}, "Conclude the peace on their terms."))
                d.pending.push_back(command_for(w, corp_verb::accept_peace, other));
            ImGui::SameLine();
            if (press(d, "Refuse", "refuse_peace", other, true, {}, "Refuse their offer; the war goes on."))
                d.pending.push_back(command_for(w, corp_verb::refuse_peace, other));
            return;
        }
        ImGui::TextDisabled("Your offer stands: %s.", terms_line(w, o->second.terms).c_str());
        return;
    }

    // A refused offer may not be repeated for four quarters (RELATIONS.md § 7, NR-1120).
    std::string cooling;
    if (!impose && peace_offer_cooling(w, me, other))
    {
        const auto rit = w.peace_refusals.find({ me, other });
        const int left = rit == w.peace_refusals.end() ? 0
                       : rit->second + k_war_offer_cooldown_ticks - w.current_econ_tick;
        cooling = "Your last offer was refused: you may offer again in " + std::to_string(left)
                + (left == 1 ? " month." : " months.");
    }
    if (d.peace_with != other)
    {
        if (press(d, impose ? "Impose peace" : "Offer peace", "peace_open", other, cooling.empty(), cooling,
                  impose ? "The score stands at 100 in your favour: name the terms, no acceptance needed."
                         : "White peace, or a cession of goals the receiving side holds."))
        {
            d.peace_with = other;
            d.peace_gain.clear();
            d.peace_give.clear();
            d.capitulate_key = {null_entity, null_entity}; // one composer at a time
            d.join_key       = {null_entity, null_entity};
        }
        return;
    }

    // The composer. Goals they would cede to you (yours, held by you, still theirs),
    // or goals you would cede (theirs, held by them, still yours). One side at a time.
    // BL-1706 (RELATIONS.md § Joining a war): the leaders' peace is per SIDE — goals any
    // member of the winning side named, held by any of its members, on the ground of any
    // member of the losing side (`check_peace_terms`).
    const int my_side = war_side(war, me);
    const std::vector<uint32_t> my_goals    = war_side_goals(war, my_side);
    const std::vector<uint32_t> their_goals = war_side_goals(war, 1 - my_side);
    const std::vector<entity_id> my_members    = war_side_members(war, my_side);
    const std::vector<entity_id> their_members = war_side_members(war, 1 - my_side);
    const auto member_of = [](const std::vector<entity_id>& v, entity_id n) {
        return n != null_entity && std::find(v.begin(), v.end(), n) != v.end();
    };
    // Land provinces each side owns: a peace that cedes all of the loser's ends its
    // nation (Ben, 2026-11-09; NATIONS.md § Elimination). Water does not count.
    const auto owned = [&](entity_id n) { return land_provinces_owned(w, d, n); };
    const auto pick_list = [&](const char* head, const std::vector<uint32_t>& goals, entity_id gainer,
                               entity_id loser, std::vector<uint32_t>& chosen, std::vector<uint32_t>& other_side) {
        const std::vector<entity_id>& winners = gainer == me ? my_members : their_members;
        const std::vector<entity_id>& losers  = gainer == me ? their_members : my_members;
        const auto qualifies = [&](uint32_t pid) {
            return member_of(winners, province_holder_for(w, pid)) && member_of(losers, province_owner(w, pid));
        };
        // A ticked province that no longer qualifies (retaken, or no longer the
        // loser's) drops out, so the offer is never stuck disabled on a box the
        // list no longer draws.
        chosen.erase(std::remove_if(chosen.begin(), chosen.end(), [&](uint32_t pid) {
                         return std::find(goals.begin(), goals.end(), pid) == goals.end() || !qualifies(pid);
                     }),
                     chosen.end());
        bool any = false;
        for (const uint32_t pid : goals)
        {
            if (!qualifies(pid))
                continue;
            if (!any) { ImGui::TextDisabled("%s", head); any = true; }
            const bool on = std::binary_search(chosen.begin(), chosen.end(), pid);
            // A last province may be ceded (Ben, 2026-11-09): the box stays live and says
            // what ticking it would do.
            const bool last = !on && owned(loser) <= static_cast<int>(chosen.size()) + 1;
            const bool full = !on && chosen.size() >= k_war_goals_max;
            ImGui::PushID(static_cast<int>(pid));
            bool v = on;
            if (full) ImGui::BeginDisabled();
            if (ImGui::Checkbox(province_label(w, pid).c_str(), &v))
            {
                other_side.clear();
                if (v) chosen.push_back(pid);
                else   chosen.erase(std::find(chosen.begin(), chosen.end(), pid));
                std::sort(chosen.begin(), chosen.end());
            }
            if (full) ImGui::EndDisabled();
            if ((last || full) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(full ? "At most three provinces."
                                       : "The loser's last province: ceding it ends %s.", name_of(w, loser));
            ImGui::PopID();
        }
        return any;
    };
    const bool any_gain = pick_list("They cede to you", my_goals, me, other, d.peace_gain, d.peace_give);
    const bool any_give = pick_list("You cede to them", their_goals, other, me, d.peace_give, d.peace_gain);
    if (!any_gain && !any_give)
        ImGui::TextDisabled("No goal is held: only a white peace.");
    // What imposing takes (Ben, 2026-11-09): every goal held is 50 of the score, and the
    // rest is the battles.
    if (!impose)
        ImGui::TextDisabled("Imposing terms takes a score of 100 (now %+d).", mine);
    // Terms that take every province the loser owns end its nation (Ben, 2026-11-09;
    // NATIONS.md § Elimination): the composer marks it before the press.
    {
        const bool gain_side = !d.peace_gain.empty();
        const std::vector<uint32_t>& ticked = gain_side ? d.peace_gain : d.peace_give;
        const entity_id loser = gain_side ? other : me;
        if (!ticked.empty() && owned(loser) <= static_cast<int>(ticked.size()))
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::negative));
            if (loser == me)
                ImGui::TextWrapped("These terms cede your last province: your nation ends and the campaign is lost.");
            else
                ImGui::TextWrapped("These terms cede %s's last province: its nation ends.", name_of(w, loser));
            ImGui::PopStyleColor();
        }
    }

    const corp_verb verb = impose ? corp_verb::impose_peace : corp_verb::offer_peace;
    if (press(d, impose ? "Impose white peace" : "Offer white peace", impose ? "impose_white" : "offer_white",
              other, true, {}))
    {
        corp_command c = command_for(w, verb, other);
        c.order = 0;
        d.pending.push_back(c);
        d.peace_with = null_entity;
    }
    const bool gain = !d.peace_gain.empty();
    const std::vector<uint32_t>& provs = gain ? d.peace_gain : d.peace_give;
    std::string why;
    if (provs.empty())
        why = "Tick the provinces to be ceded.";
    else
    {
        peace_terms t;
        t.kind      = peace_kind::cession;
        t.gainer    = gain ? me : other;
        t.provinces = provs;
        if (check_peace_terms(w, war, t) != war_result::applied)
            why = "Those terms are not legal now.";
    }
    ImGui::SameLine();
    if (press(d, impose ? "Impose cession" : "Offer cession", impose ? "impose_cession" : "offer_cession", other,
              why.empty(), why))
    {
        corp_command c = command_for(w, verb, other);
        c.order = gain ? 1 : 2;
        put_provinces(c, provs);
        d.pending.push_back(c);
        d.peace_with = null_entity;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Close"))
        d.peace_with = null_entity;
}

// ── Joined wars (BL-1706; RELATIONS.md § Joining a war) ─────────────────────

using war_pair = std::pair<entity_id, entity_id>;
const war_pair k_no_war{null_entity, null_entity};

/// One composer open at a time: opening any of them closes the others.
void close_composers(diplomacy_ledger_state& d)
{
    d.peace_with     = null_entity;
    d.peace_gain.clear();
    d.peace_give.clear();
    d.join_key       = k_no_war;
    d.join_side      = -1;
    d.join_goals.clear();
    d.capitulate_key = k_no_war;
    d.separate_key   = k_no_war;
    d.separate_gain.clear();
    d.separate_give.clear();
}

/// The members of one side, by name: "Arn, Bel".
std::string side_names(const world& w, const war_record& war, int side)
{
    std::string out;
    for (const entity_id m : war_side_members(war, side))
    {
        if (!out.empty()) out += ", ";
        out += name_of(w, m);
    }
    return out;
}

/// Months left on a cooldown that started at @p tick.
int months_left(const world& w, int32_t tick)
{
    return std::max(1, tick + k_war_offer_cooldown_ticks - w.current_econ_tick);
}

std::string months_words(int n)
{
    return std::to_string(n) + (n == 1 ? " month" : " months");
}

/// `join_price` walks the border test, so it runs once per change, not every frame;
/// the key is everything it reads that can move under an open composer. Never saved;
/// cleared by `reset_diplomacy_ui`.
struct join_preview
{
    bool                  set = false;
    war_pair              key{null_entity, null_entity};
    int                   side = -1;
    std::vector<uint32_t> goals;
    int                   tick = 0;
    std::uint64_t         territory = 0, catchment = 0;
    std::size_t           wars = 0, requests = 0, refusals = 0, truces = 0;
    war_result            check = war_result::rejected_state;
    war_price             price;
};
join_preview g_join;

const join_preview& cached_join(const world& w, const sentiment_params& sp, const war_pair& key, int side,
                                entity_id me, const std::vector<uint32_t>& goals)
{
    join_preview& c = g_join;
    if (c.set && c.key == key && c.side == side && c.goals == goals && c.tick == w.current_econ_tick
        && c.territory == w.territory_generation && c.catchment == w.catchment_generation
        && c.wars == w.wars.size() && c.requests == w.join_requests.size()
        && c.refusals == w.join_refusals.size() && c.truces == w.truces.size())
        return c;
    c.set       = true;
    c.key       = key;
    c.side      = side;
    c.goals     = goals;
    c.tick      = w.current_econ_tick;
    c.territory = w.territory_generation;
    c.catchment = w.catchment_generation;
    c.wars      = w.wars.size();
    c.requests  = w.join_requests.size();
    c.refusals  = w.join_refusals.size();
    c.truces    = w.truces.size();
    c.check     = check_join(w, key, me, static_cast<uint8_t>(side), goals);
    c.price     = join_price(w, sp, key, me, static_cast<uint8_t>(side), goals);
    return c;
}

/// Why `check_join` would refuse the player joining @p side, in words.
std::string join_refusal(const world& w, const war_record& war, int side, entity_id me)
{
    for (const entity_id x : war_side_members(war, 1 - side))
    {
        if (at_war(w, me, x))
            return std::string("You are already at war with ") + name_of(w, x) + ".";
        if (truce_between(w, me, x))
            return std::string("A truce stands with ") + name_of(w, x) + ".";
    }
    for (const entity_id y : war_side_members(war, side))
        if (at_war(w, me, y))
            return std::string("You are at war with ") + name_of(w, y) + ", on that side.";
    return "The request would be refused.";
}

/// "Ask to join" on a war the player is not in: a side, one to three goals among the
/// provinces of the other side's members, and the join's price before it is sent.
void draw_join(const world& w, const recipe_registry& reg, ui_state& s, const war_pair& key,
               const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const entity_id lead0 = war_leader(war, 0), lead1 = war_leader(war, 1);
    if (const auto rq = w.join_requests.find({key, me}); rq != w.join_requests.end())
    {
        ImGui::TextDisabled("Your request to join %s's side waits on its answer.",
                            name_of(w, war_leader(war, rq->second.side)));
        return;
    }
    std::string cooling;
    if (join_cooling(w, key, me))
    {
        const auto r = w.join_refusals.find({key, me});
        cooling = "Your last request was refused: you may ask again in "
                + months_words(r == w.join_refusals.end() ? 1 : months_left(w, r->second)) + ".";
    }
    if (d.join_key != key)
    {
        if (press(d, "Ask to join", "join_open", lead0, cooling.empty(), cooling,
                  "Ask a side's leader to take you in. You name your goals and see the price first."))
        {
            close_composers(d);
            d.join_key = key;
        }
        return;
    }

    // The composer.
    ImGui::TextColored(col4(palette::war_goal_chosen), "Ask to join");
    // The side: a choice whose active state is visible, so a toggle - pressing the
    // chosen side again clears it.
    for (int side = 0; side < 2; ++side)
    {
        if (side == 1) ImGui::SameLine();
        const bool on = d.join_side == side;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        char label[128];
        std::snprintf(label, sizeof label, "%s's side##side%d", name_of(w, side == 0 ? lead0 : lead1), side);
        const bool hit = press(d, label, side == 0 ? "join_side0" : "join_side1", side == 0 ? lead0 : lead1, true, {},
                               on ? "Press again to clear the side." : "Join this side: you go to war with the other.");
        if (on) ImGui::PopStyleColor();
        if (hit)
        {
            d.join_side = on ? -1 : side;
            d.join_goals.clear();
        }
    }
    if (d.join_side < 0)
        ImGui::TextDisabled("  Choose a side.");
    else
    {
        const int side = d.join_side;
        const std::vector<entity_id> across = war_side_members(war, 1 - side);
        // The candidates: land provinces of members across that this side has not named.
        std::vector<uint32_t> cands;
        for (const auto& [pid, o] : d.province_owners)
            if (std::find(across.begin(), across.end(), o) != across.end()
                && province_kind_of(w, pid) == province_kind::land && war_goal_namer(war, side, pid) == null_entity)
                cands.push_back(pid);
        d.join_goals.erase(std::remove_if(d.join_goals.begin(), d.join_goals.end(), [&](uint32_t g) {
                               return !std::binary_search(cands.begin(), cands.end(), g);
                           }),
                           d.join_goals.end());
        ImGui::Text("Goals (%d of %d)", static_cast<int>(d.join_goals.size()), static_cast<int>(k_war_goals_max));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Provinces of %s, not already named by your side.", side_names(w, war, 1 - side).c_str());
        if (cands.empty())
            ImGui::TextDisabled("  No province is left to name.");
        else
        {
            const float rows_h = std::min(static_cast<float>(cands.size()), 6.0f) * ImGui::GetFrameHeightWithSpacing();
            if (ImGui::BeginChild("##join_goals", {0.0f, rows_h}, false))
            {
                for (const uint32_t pid : cands)
                {
                    const bool on   = std::binary_search(d.join_goals.begin(), d.join_goals.end(), pid);
                    const bool full = !on && d.join_goals.size() >= k_war_goals_max;
                    ImGui::PushID(static_cast<int>(pid));
                    bool v = on;
                    if (full) ImGui::BeginDisabled();
                    char label[160];
                    std::snprintf(label, sizeof label, "%s (%s)", province_label(w, pid).c_str(),
                                  name_of(w, province_owner(w, pid)));
                    if (ImGui::Checkbox(label, &v))
                    {
                        if (v) d.join_goals.push_back(pid);
                        else   d.join_goals.erase(std::find(d.join_goals.begin(), d.join_goals.end(), pid));
                        std::sort(d.join_goals.begin(), d.join_goals.end());
                    }
                    if (full) ImGui::EndDisabled();
                    if (full && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("At most three goals.");
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
        }
    }

    // The price: what accepting would charge you, as a declaration's.
    std::string why;
    if (d.join_side < 0)
        why = "Choose a side.";
    else if (d.join_goals.empty())
        why = "Tick at least one goal.";
    if (why.empty())
    {
        const join_preview& pv = cached_join(w, reg.sentiment(), key, d.join_side, me, d.join_goals);
        if (pv.check != war_result::applied || !pv.price.valid)
            why = join_refusal(w, war, d.join_side, me);
        else
        {
            ImGui::Text("Price");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Charged when the leader accepts, as a declaration's: every member across "
                                  "turns hostile, and every other nation's Trust falls and Alarm rises.");
            ImGui::TextColored(col4(palette::negative), "  Trust %+.1f   Alarm %+.1f  (all nations)",
                               pv.price.sum_trust, pv.price.sum_alarm);
            if (pv.price.justified)
                ImGui::TextColored(col4(palette::positive), "  Justified: the price is halved.");
            if (!pv.price.charged)
                ImGui::TextDisabled("  Nothing is charged while the world settles.");
        }
    }
    if (press(d, "Ask", "join_send", lead0, why.empty(), why,
              "Send the request. The side's leader accepts or refuses."))
    {
        corp_command c = command_for(w, corp_verb::request_join_war, war_leader(war, d.join_side));
        c.subject = war_leader(war, 1 - d.join_side);
        put_provinces(c, d.join_goals);
        d.pending.push_back(c);
        close_composers(d);
        return;
    }
    ImGui::SameLine();
    if (press(d, "Cancel", "join_cancel", lead0, true, {}, "Close the request. Nothing is sent."))
        close_composers(d);
}

/// Requests to join the player's side, which the player leads: Accept or Refuse.
void draw_join_requests(const world& w, ui_state& s, const war_pair& key, const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const int side = war_side(war, me);
    if (war_leader(war, side) != me)
        return;
    for (const auto& [jk, req] : w.join_requests)
    {
        if (jk.first != key || req.side != side)
            continue;
        const entity_id asker = jk.second;
        ImGui::PushID(static_cast<int>(asker));
        ImGui::TextWrapped("%s asks to join your side, naming %s.", name_of(w, asker),
                           goals_line(w, req.goals, me).c_str());
        if (press(d, "Accept", "accept_join", asker, true, {},
                  "Take them in: they go to war with every member across, and pay a declaration's price."))
            d.pending.push_back(command_for(w, corp_verb::accept_join, asker));
        ImGui::SameLine();
        if (press(d, "Refuse", "refuse_join", asker, true, {},
                  "Turn them away. They may not ask again in this war for a year."))
            d.pending.push_back(command_for(w, corp_verb::refuse_join, asker));
        ImGui::PopID();
    }
}

/// Separate peace offers made to the player, as a side's leader, by joiners across.
void draw_separate_offers_in(const world& w, ui_state& s, const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const int side = war_side(war, me);
    if (war_leader(war, side) != me)
        return;
    for (const entity_id j : war_side_members(war, 1 - side))
    {
        if (j == war_leader(war, 1 - side))
            continue;
        const auto o = w.separate_peace_offers.find({j, me});
        if (o == w.separate_peace_offers.end() || o->second.offerer != j)
            continue;
        ImGui::PushID(static_cast<int>(j));
        ImGui::TextWrapped("%s offers a separate peace: %s.", name_of(w, j), terms_line(w, o->second.terms).c_str());
        if (press(d, "Accept", "accept_separate", j, true, {}, "They leave the war on these terms; it goes on without them."))
            d.pending.push_back(command_for(w, corp_verb::accept_peace, j));
        ImGui::SameLine();
        if (press(d, "Refuse", "refuse_separate", j, true, {}, "Refuse; they stay in the war."))
            d.pending.push_back(command_for(w, corp_verb::refuse_peace, j));
        ImGui::PopID();
    }
}

/// A separate peace, the player a joiner: with the other side's leader, white or a
/// cession of goals one of the two named on the other's ground that its side holds.
void draw_separate_peace(const world& w, ui_state& s, const war_pair& key, const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const int side = war_side(war, me);
    const entity_id lead = war_leader(war, 1 - side);
    if (const auto o = w.separate_peace_offers.find({me, lead}); o != w.separate_peace_offers.end())
    {
        if (o->second.offerer == lead)
        {
            ImGui::TextWrapped("%s offers you a separate peace: %s.", name_of(w, lead),
                               terms_line(w, o->second.terms).c_str());
            if (press(d, "Accept", "accept_separate", lead, true, {}, "Leave the war on their terms."))
                d.pending.push_back(command_for(w, corp_verb::accept_peace, lead));
            ImGui::SameLine();
            if (press(d, "Refuse", "refuse_separate", lead, true, {}, "Refuse; you stay in the war."))
                d.pending.push_back(command_for(w, corp_verb::refuse_peace, lead));
        }
        else
            ImGui::TextDisabled("Your separate peace offer stands: %s.", terms_line(w, o->second.terms).c_str());
        return;
    }
    std::string cooling;
    if (peace_offer_cooling(w, me, lead))
    {
        const auto r = w.peace_refusals.find({me, lead});
        cooling = "Your last offer was refused: you may offer again in "
                + months_words(r == w.peace_refusals.end() ? 1 : months_left(w, r->second)) + ".";
    }
    if (d.separate_key != key)
    {
        char tip[160];
        std::snprintf(tip, sizeof tip, "Leave this war alone, by a peace with %s. The war goes on without you.",
                      name_of(w, lead));
        if (press(d, "Separate peace", "separate_open", lead, cooling.empty(), cooling, tip))
        {
            close_composers(d);
            d.separate_key = key;
        }
        return;
    }

    const std::vector<entity_id> mine_side = war_side_members(war, side), their_side = war_side_members(war, 1 - side);
    const auto in = [](const std::vector<entity_id>& v, entity_id n) {
        return n != null_entity && std::find(v.begin(), v.end(), n) != v.end();
    };
    const auto pick = [&](const char* head, entity_id gainer, std::vector<uint32_t>& chosen, std::vector<uint32_t>& other) {
        const entity_id loser = gainer == me ? lead : me;
        const std::vector<uint32_t>* goals = war_member_goals(war, gainer);
        const std::vector<entity_id>& holders = gainer == me ? mine_side : their_side;
        const auto ok = [&](uint32_t pid) {
            return in(holders, province_holder_for(w, pid)) && province_owner(w, pid) == loser
                && goals != nullptr && std::binary_search(goals->begin(), goals->end(), pid);
        };
        chosen.erase(std::remove_if(chosen.begin(), chosen.end(), [&](uint32_t pid) { return !ok(pid); }), chosen.end());
        bool any = false;
        if (goals == nullptr)
            return false;
        for (const uint32_t pid : *goals)
        {
            if (!ok(pid))
                continue;
            if (!any) { ImGui::TextDisabled("%s", head); any = true; }
            const bool on   = std::binary_search(chosen.begin(), chosen.end(), pid);
            const bool full = !on && chosen.size() >= k_war_goals_max;
            ImGui::PushID(static_cast<int>(pid));
            bool v = on;
            if (full) ImGui::BeginDisabled();
            if (ImGui::Checkbox(province_label(w, pid).c_str(), &v))
            {
                other.clear();
                if (v) chosen.push_back(pid);
                else   chosen.erase(std::find(chosen.begin(), chosen.end(), pid));
                std::sort(chosen.begin(), chosen.end());
            }
            if (full) ImGui::EndDisabled();
            ImGui::PopID();
        }
        return any;
    };
    const bool g = pick("They cede to you", me, d.separate_gain, d.separate_give);
    const bool v = pick("You cede to them", lead, d.separate_give, d.separate_gain);
    if (!g && !v)
        ImGui::TextDisabled("No goal of yours or theirs is held: only a white peace.");
    if (press(d, "Offer white peace", "separate_white", lead, true, {}, "Leave the war; nothing changes hands."))
    {
        corp_command c = command_for(w, corp_verb::offer_peace, lead);
        c.order = 0;
        d.pending.push_back(c);
        close_composers(d);
        return;
    }
    const bool gain = !d.separate_gain.empty();
    const std::vector<uint32_t>& provs = gain ? d.separate_gain : d.separate_give;
    ImGui::SameLine();
    if (press(d, "Offer cession", "separate_cession", lead, !provs.empty(), "Tick the provinces to be ceded."))
    {
        corp_command c = command_for(w, corp_verb::offer_peace, lead);
        c.order = gain ? 1 : 2;
        put_provinces(c, provs);
        d.pending.push_back(c);
        close_composers(d);
        return;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Close"))
        close_composers(d);
}

/// Capitulate: the confirm lists every goal the other side named on the player's
/// ground, held or not, and who takes each (RELATIONS.md § 7, Capitulation).
void draw_capitulate(const world& w, ui_state& s, const war_pair& key, const war_record& war, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const int side = war_side(war, me);
    const entity_id lead_across = war_leader(war, 1 - side);
    const bool leader = war_leader(war, side) == me;
    if (d.capitulate_key != key)
    {
        if (press(d, "Capitulate", "capitulate_open", lead_across, true, {},
                  leader ? "Give up every goal named on your ground and end the war at once."
                         : "Give up every goal named on your ground and leave the war at once."))
        {
            close_composers(d);
            d.capitulate_key = key;
        }
        return;
    }
    ImGui::TextColored(col4(palette::negative), "Capitulate");
    std::vector<uint32_t> ceded;
    for (const uint32_t g : war_side_goals(war, 1 - side))
        if (province_owner(w, g) == me)
            ceded.push_back(g);
    if (ceded.empty())
        ImGui::TextDisabled("  No goal is named on your ground: nothing is ceded.");
    else
    {
        ImGui::TextDisabled("You cede, held or not:");
        for (const uint32_t g : ceded)
        {
            const entity_id to = war_goal_namer(war, 1 - side, g);
            const entity_id h  = province_holder_for(w, g);
            ImGui::BulletText("%s to %s%s", province_label(w, g).c_str(), name_of(w, to),
                              (h != null_entity && war_side(war, h) == 1 - side) ? " (held by them)" : "");
        }
    }
    int land = 0;
    for (const uint32_t g : ceded)
        if (province_kind_of(w, g) == province_kind::land)
            ++land;
    if (land > 0 && land_provinces_owned(w, d, me) <= land)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, col4(palette::negative));
        ImGui::TextWrapped("This cedes your last province: your nation ends and the campaign is lost.");
        ImGui::PopStyleColor();
    }
    ImGui::TextWrapped("%s", leader ? "The war ends. Your side's members leave it with a white peace."
                                    : "You alone leave the war; it goes on without you.");
    if (press(d, "Capitulate##confirm", "capitulate", lead_across, true, {}, "No acceptance is needed."))
    {
        d.pending.push_back(command_for(w, corp_verb::capitulate, lead_across));
        close_composers(d);
        return;
    }
    ImGui::SameLine();
    if (press(d, "Cancel##capitulate", "capitulate_cancel", lead_across, true, {}, "Close. Nothing is sent."))
        close_composers(d);
}

/// A composer whose war has closed, or that the player has since joined or left, goes.
void drop_stale_composers(const world& w, diplomacy_ledger_state& d, entity_id me)
{
    const auto gone = [&](const war_pair& k, bool want_member) {
        if (k == k_no_war)
            return false;
        const auto it = w.wars.find(k);
        return it == w.wars.end() || (war_side(it->second, me) >= 0) != want_member;
    };
    if (gone(d.join_key, false) || gone(d.capitulate_key, true) || gone(d.separate_key, true))
        close_composers(d);
}

/// BL-1709 (diplomacy.md § Wars — the rows, "Goals are rows, one each"): a goal's
/// province, its state word and a bar of the share of its tiles the side that named it
/// controls (`tile_controller`: the occupier, else the owner). Held when that side holds
/// the province (`province_holder`, the war score's own read), Contested when it controls
/// some of its tiles, Not held otherwise. Pressing the row centres the map on it.
void goal_row(const world& w, ui_state& s, const war_record& war, int side, uint32_t g, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    const province* pr = w.provinces.find(g);
    int total = 0, held_tiles = 0;
    if (pr != nullptr)
        for (const entity_id t : pr->tiles)
        {
            ++total;
            const entity_id c = w.tile_controller(t);
            if (c != null_entity && war_side(war, c) == side)
                ++held_tiles;
        }
    const entity_id holder = province_holder_for(w, g);
    const bool  held  = holder != null_entity && war_side(war, holder) == side;
    const float share = total > 0 ? static_cast<float>(held_tiles) / static_cast<float>(total) : 0.0f;
    const char* word  = held ? "Held" : held_tiles > 0 ? "Contested" : "Not held";
    const ImU32 wc    = held ? palette::positive : held_tiles > 0 ? palette::front_neutral : palette::neutral;
    const entity_id namer = war_goal_namer(war, side, g);
    ++d.goal_rows;

    ImGui::PushID(static_cast<int>(g));
    const float x0     = ImGui::GetCursorPosX();
    const float avail  = ImGui::GetContentRegionAvail().x;
    const float name_w = std::max(ui::px(70.0f), avail * 0.42f);
    const float word_w = ImGui::CalcTextSize("Contested").x + ui::px(8.0f);
    if (ImGui::Selectable(province_label(w, g).c_str(), false, 0, {name_w, 0.0f}) && pr != nullptr)
    {
        const entity_id anchor = province_anchor_tile(w, *pr);
        if (anchor != null_entity)
        {
            const float was = s.planetary_zoom; // focus_on_surface resets it to the default
            focus_on_tile(w, s, anchor);
            // Zoom in on it (Ben's 2026-11-19 live click): focus_on_tile frames the body at
            // its default zoom, where a province is a few pixels. Two rungs in (x4.28) frames
            // a province and its neighbours; a view already closer keeps its own zoom.
            const float close = planetary_zoom_stepped(planetary_zoom_stepped(s.planetary_zoom, +1), +1);
            s.planetary_zoom = std::max(was, close);
        }
    }
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    d.presses.push_back({"goal", namer, (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, pr != nullptr, {}});
    if (ImGui::IsItemHovered())
    {
        const entity_id owner = province_owner(w, g);
        ImGui::SetTooltip("%s\nNamed by %s, on %s's ground.\n%d of %d tiles held by that side.\n"
                          "Press to centre the map on it.",
                          province_label(w, g).c_str(), namer == me ? "you" : name_of(w, namer),
                          owner == me ? "your" : name_of(w, owner), held_tiles, total);
    }
    ImGui::SameLine(x0 + name_w + ui::px(6.0f));
    ImGui::TextColored(col4(wc), "%s", word);
    ImGui::SameLine(x0 + name_w + ui::px(6.0f) + word_w);
    // The progress bar: the share of the province's tiles the naming side controls.
    const float  bw = std::max(ui::px(30.0f), ImGui::GetContentRegionAvail().x - ui::px(40.0f));
    const float  h  = ImGui::GetTextLineHeight() * 0.62f;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float  y0 = p0.y + (ImGui::GetTextLineHeight() - h) * 0.5f;
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled({p0.x, y0}, {p0.x + bw, y0 + h}, palette::sentiment_track, 2.0f);
    if (share > 0.0f)
        dl->AddRectFilled({p0.x, y0}, {p0.x + std::max(2.0f, bw * share), y0 + h}, wc, 1.0f);
    ImGui::Dummy({bw, ImGui::GetTextLineHeight()});
    ImGui::SameLine();
    ImGui::Text("%d%%", static_cast<int>(std::lround(share * 100.0f)));
    ImGui::PopID();
}

void draw_wars(const world& w, const recipe_registry& reg, ui_state& s, entity_id me)
{
    diplomacy_ledger_state& d = s.diplomacy;
    std::vector<std::pair<war_pair, const war_record*>> wars;
    for (const auto& [key, war] : w.wars)
        wars.push_back({key, &war});
    // The player's first (a member of either side); then the map's own key order.
    std::stable_sort(wars.begin(), wars.end(), [me](const auto& a, const auto& b) {
        return war_side(*a.second, me) >= 0 && war_side(*b.second, me) < 0;
    });
    if (wars.empty())
        ImGui::TextDisabled("No war is being fought.");
    drop_stale_composers(w, d, me);
    for (auto it = d.wars_open.begin(); it != d.wars_open.end();) // a closed war's fold goes with it
        it = w.wars.count(*it) == 0 ? d.wars_open.erase(it) : std::next(it);

    for (const auto& [key, wp] : wars)
    {
        const war_record& war = *wp;
        ImGui::PushID(static_cast<int>(war.declarer)); // two pushes: no signed-overflow product
        ImGui::PushID(static_cast<int>(war.defender));
        ++d.war_rows;
        const int  my_side = war_side(war, me);
        const bool mine    = my_side >= 0;
        const bool leader  = mine && war_leader(war, my_side) == me;
        // BL-1709 (diplomacy.md § Wars — the rows): the player's war is drawn whole; any
        // other war is one line, its sides and its score bar, and a press expands it.
        bool open_row = mine || d.wars_open.count(key) != 0;
        const std::string sides = side_names(w, war, 0) + "  vs  " + side_names(w, war, 1);
        if (key == d.war_focus)
        {
            constexpr double k_lit = 2.5; // seconds the heading stays lit
            if (d.scroll_to_war)
            {
                ImGui::SetScrollHereY(0.0f);
                d.scroll_to_war = false;
                d.war_focus_at  = ImGui::GetTime();
            }
            const double age = ImGui::GetTime() - d.war_focus_at;
            if (age < k_lit)
            {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ImVec4 c = col4(palette::selection);
                c.w = 0.30f * static_cast<float>(1.0 - age / k_lit);
                ImGui::GetWindowDrawList()->AddRectFilled(
                    p, {p.x + ImGui::GetContentRegionAvail().x, p.y + ImGui::GetTextLineHeightWithSpacing()},
                    ImGui::ColorConvertFloat4ToU32(c), 2.0f);
            }
        }
        if (mine)
        {
            ImGui::TextColored(col4(palette::selection), "%s", sides.c_str());
        }
        else
        {
            // The fold: its open state is visible (the row's goals below it), so it is a
            // toggle - pressing an open row folds it.
            const float name_w = std::max(ui::px(80.0f), ImGui::GetContentRegionAvail().x * 0.5f);
            if (ImGui::Selectable((sides + "##fold").c_str(), open_row, 0, {name_w, 0.0f}))
            {
                if (open_row)
                {
                    d.wars_open.erase(key);
                    if (d.join_key == key)
                        close_composers(d);
                }
                else
                    d.wars_open.insert(key);
                open_row = !open_row;
            }
            const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
            d.presses.push_back({"war_expand", war.declarer, (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, true, {}});
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s\n%s", sides.c_str(), open_row ? "Press to fold." : "Press for its goals.");
            ImGui::SameLine();
        }

        // The score bar: from the player's side on its own war, else the declarer's.
        // Each member's exhaustion and the days since it opened are its hover.
        const int sc       = war_score(w, war);
        const int view     = mine ? my_side : 0;
        const int shown_sc = view == 0 ? sc : -sc;
        if (score_bar(shown_sc))
        {
            const int days = (w.current_econ_tick - war.opened_tick) * k_construction_quarter_days
                           + (w.construction_quarter_day - war.opened_day);
            std::string tip;
            char line[200];
            std::snprintf(line, sizeof line,
                          "War score %+d, from %s side: half occupation of its goals, half battles.\n"
                          "%d days since it opened.\nExhaustion",
                          shown_sc, mine ? "your" : (std::string(name_of(w, war.declarer)) + "'s").c_str(),
                          std::max(0, days));
            tip = line;
            for (int side = 0; side < 2; ++side)
            {
                if (side == 1) tip += "\n  against";
                for (const entity_id m : war_side_members(war, side))
                {
                    float e = 0.0f;
                    if (m == war.declarer)      e = war.declarer_exhaustion;
                    else if (m == war.defender) e = war.defender_exhaustion;
                    else
                        for (const war_member& j : war.joiners)
                            if (j.nation == m) e = j.exhaustion;
                    std::snprintf(line, sizeof line, "\n  %s %.0f", m == me ? "You" : name_of(w, m), e);
                    tip += line;
                }
            }
            ImGui::SetTooltip("%s", tip.c_str());
        }

        if (open_row)
        {
            ImGui::Indent(ui::px(8.0f));
            const auto group = [&](const char* head, int side) {
                ImGui::TextDisabled("%s", head);
                const std::vector<uint32_t> goals = war_side_goals(war, side);
                if (goals.empty())
                    ImGui::TextDisabled("  %s", (side == 1 && !war.answered) ? "Not yet answered." : "No goal named.");
                for (const uint32_t g : goals)
                    goal_row(w, s, war, side, g, me);
            };
            if (mine)
            {
                group("Taking", my_side);
                group("Defending", 1 - my_side);
            }
            else
            {
                const std::string h0 = std::string(name_of(w, war.declarer)) + "'s side";
                const std::string h1 = std::string(name_of(w, war.defender)) + "'s side";
                group(h0.c_str(), 0);
                group(h1.c_str(), 1);
            }
            ImGui::Unindent(ui::px(8.0f));
        }

        if (mine)
        {
            const bool answering = d.declare_target == war.declarer && d.declare_answer;
            if (war.defender == me && !war.answered)
            {
                if (answering)
                    draw_declaration(w, reg, s, me);
                else if (press(d, "Answer", "answer_open", war.declarer, true, {},
                               "Name up to three of their provinces as your goals. Answering is free."))
                    open_declaration(w, s, war.declarer);
            }
            if (!answering)
            {
                if (leader)
                {
                    draw_join_requests(w, s, key, war, me);
                    draw_separate_offers_in(w, s, war, me);
                    draw_peace(w, s, war, me);
                }
                else
                    draw_separate_peace(w, s, key, war, me);
                // Capitulate stands beside the peace presses, not inside an open composer.
                if (d.peace_with == null_entity && d.separate_key == k_no_war)
                    draw_capitulate(w, s, key, war, me);
            }
        }
        else if (open_row)
            draw_join(w, reg, s, key, war, me);
        ImGui::Separator();
        ImGui::PopID();
        ImGui::PopID();
    }

    // Truces, with their time left.
    bool head = false;
    for (const auto& [pr, expiry] : w.truces)
    {
        if (w.current_econ_tick >= expiry)
            continue;
        if (!head) { ImGui::Spacing(); ImGui::TextDisabled("Truces"); head = true; }
        ++d.truce_rows;
        ImGui::Text("  %s and %s: %d ticks left", name_of(w, pr.first), name_of(w, pr.second),
                    expiry - w.current_econ_tick);
    }
}

/// A declaration the player can no longer SEE must not keep the canvas: while
/// `declare_target` is set the canvas suppresses right-click orders and turns
/// left-clicks into goal toggles. So it closes the moment its host goes — the
/// tab it lives on is left (a tab press, Offer peace's jump to Wars), another row
/// is expanded, or the war an answer was for is answered or gone.
void drop_orphan_declaration(const world& w, ui_state& s)
{
    diplomacy_ledger_state& d = s.diplomacy;
    if (d.declare_target == null_entity)
        return;
    bool orphan = d.view != (d.declare_answer ? 1 : 0);
    if (!d.declare_answer)
        orphan = orphan || d.expanded != d.declare_target;
    else
    {
        const war_record* war = war_between(w, me_of(w), d.declare_target);
        orphan = orphan || war == nullptr || war->answered || war->declarer != d.declare_target;
    }
    if (orphan)
        close_declaration(s);
}

} // namespace

void refresh_nation_gdp(const world& w, const recipe_registry& reg, const economy_report& rep,
                        ui_state& s)
{
    refresh_gdp(w, reg, rep, s.diplomacy);
}

void navigate_diplomacy_to(const world& w, ui_state& s, entity_id nation)
{
    if (nation == me_of(w) || w.nations.count(nation) == 0 || w.nations.at(nation).ended
        || s.diplomacy.declare_target != null_entity)
        return;
    if (!s.show_diplomacy_ledger)
    {
        close_all_panels(s);
        s.show_diplomacy_ledger = true;
    }
    s.diplomacy.view          = 0;
    s.diplomacy.expanded      = nation;
    s.diplomacy.scroll_to_row = true;
}

void open_war(const world& w, ui_state& s, entity_id enemy)
{
    const war_record* war = war_between(w, me_of(w), enemy);
    if (war == nullptr || s.diplomacy.declare_target != null_entity) // an open declaration keeps the ledger
        return;
    if (!s.show_diplomacy_ledger)
    {
        close_all_panels(s);
        s.show_diplomacy_ledger = true;
    }
    diplomacy_ledger_state& d = s.diplomacy;
    d.view          = 1; // Wars
    d.war_focus     = {war->declarer, war->defender};
    d.scroll_to_war = true;
}

void reset_diplomacy_ui(ui_state& s)
{
    s.diplomacy = diplomacy_ledger_state{};
    s.pending_unit_order_goals.clear();
    g_preview = declaration_preview{};
    g_join    = join_preview{};
    g_fronts  = front_read{};
    g_province_names.clear();
}

void close_declaration(ui_state& s)
{
    diplomacy_ledger_state& d = s.diplomacy;
    d.declare_target = null_entity;
    d.declare_answer = false;
    d.goals.clear();
    d.goal_candidates.clear();
    d.candidates_generation = ~std::uint64_t{0};
    d.attack_units.clear();
    d.attack_tile = null_entity;
    // The declaration was scrolled to the column top; with it gone the row's own
    // presses would sit above the fold, so bring the row back into view.
    d.scroll_to_row = true;
}

void open_declaration(const world& w, ui_state& s, entity_id target, entity_id attack_tile,
                      const std::vector<entity_id>& units)
{
    if (!s.show_diplomacy_ledger)
    {
        close_all_panels(s);
        s.show_diplomacy_ledger = true;
    }
    diplomacy_ledger_state& d = s.diplomacy;
    close_declaration(s);
    const entity_id me = me_of(w);
    const war_record* war = war_between(w, me, target);
    d.declare_answer = war != nullptr && war->defender == me && war->declarer == target && !war->answered;
    d.declare_target = target;
    d.view           = d.declare_answer ? 1 : 0;
    d.expanded       = target;
    d.peace_with     = null_entity;
    d.attack_units   = units;
    d.attack_tile    = attack_tile;
    d.scroll_to_row  = false; // the declaration's own scroll wins (close_declaration set this)
    d.scroll_to_decl = true;
    if (attack_tile != null_entity)
        if (const uint32_t g = attack_goal_province(w, target, attack_tile); g != 0)
            d.goals.push_back(g);
}

void draw_diplomacy_ledger(const world& w, const recipe_registry& reg, const economy_report& rep,
                           const std::vector<corp_standing>& standings, ui_state& s, bool& open)
{
    diplomacy_ledger_state& d = s.diplomacy;
    sample_history(w, d); // every frame, open or not: the window fills before it is read
    d.tab_x[0] = d.tab_x[1] = d.tab_y[0] = d.tab_y[1] = -1.0f;
    d.combo_x = d.combo_y = -1.0f;
    d.rows.clear();
    // THE PAIRED LENS (BL-1511; diplomacy.md § 3): the Nations view arms the Nations lens
    // when it opens, and disarms it when it closes, by the ledger or by the Wars tab. On
    // the edge, so every route is covered and a lens the player picks meanwhile stands.
    {
        const bool nations_open = open && d.view == 0;
        if (nations_open != d.nations_view_was_open)
        {
            if (nations_open)
                s.overlay = overlay_mode::nations;
            else if (s.overlay == overlay_mode::nations)
                s.overlay = overlay_mode::none;
            d.nations_view_was_open = nations_open;
        }
    }
    d.presses.clear();
    d.decl_goals = d.decl_candidates = d.decl_observers = 0;
    d.decl_band_rows = d.decl_join_them = d.decl_join_you = 0;
    d.goal_rows = 0;
    d.decl_valid = d.decl_justified = false;
    d.decl_trust = d.decl_alarm = 0.0f;
    d.war_rows = d.truce_rows = 0;

    if (!open)
    {
        // Closing the ledger by any path leaves no trace of an open declaration.
        if (d.declare_target != null_entity)
            close_declaration(s);
        d.peace_with = null_entity;
        return;
    }

    drop_orphan_declaration(w, s);
    refresh_owners(w, d);
    refresh_candidates(d);

    if (!ui::foldout_begin("Diplomacy"))
    {
        ui::foldout_end();
        return;
    }

    // The tab strip; `nav_button` carries the toggle rule — re-clicking the active
    // tab closes the ledger, the other tab is an ordinary view change.
    ui::nav_button("Nations", 0, d.view, &open);
    d.tab_x[0] = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    d.tab_y[0] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("How each nation stands with you, and what a war with it would cost.");
    ImGui::SameLine();
    ui::nav_button("Wars", 1, d.view, &open);
    d.tab_x[1] = (ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f;
    d.tab_y[1] = (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Who is fighting whom, and how each war is going.");
    if (d.view < 0 || d.view > 1)
        d.view = 0;
    ImGui::Separator();

    if (!d.message.empty())
        ImGui::TextColored(col4(palette::selection), "%s", d.message.c_str());

    if (open)
    {
        // The body scrolls in its own child so the tab strip and the result line
        // stay put: a tab scrolled out of reach is a toggle the player cannot press.
        // `verify.scroll_panel("diplomacy", f)` reaches it through this key.
        if (ImGui::BeginChild("##diplomacy_body", {0.0f, 0.0f}, false))
        {
            foldout_scroll_child("##diplomacy_body");
            const entity_id me = me_of(w);
            if (d.view == 0)
            {
                refresh_gdp(w, reg, rep, d);
                draw_nations(w, reg, standings, s, me);
            }
            else
                draw_wars(w, reg, s, me);
        }
        ImGui::EndChild();
        drop_orphan_declaration(w, s); // a tab or row press this frame left it unseen
    }
    if (!open)
    {
        close_declaration(s);
        d.peace_with = null_entity;
    }
    ui::foldout_end();
}

} // namespace ui
