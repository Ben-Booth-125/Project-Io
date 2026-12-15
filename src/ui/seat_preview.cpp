/// @file seat_preview.cpp
/// THE DRAWN NATION'S PREVIEW (BL-1901; STARTUP.md § The seat, Ben 2026-12-11, NR-1375).
///
/// ITS QUESTION: which nation am I? The seat is drawn at random -- "Always random, pick
/// screen retired" (Ben, 2026-12-11) -- and the nation selection screen this file used to
/// draw (BL-1281, BL-1295) is gone. What it kept is the reading: while generation's final
/// steps load, the drawn nation is shown -- its name, its territory lit on a map of the
/// home body, its one origin sentence and its neighbours -- and the settle's figures
/// (treasury, GDP) fill in once the settle lands. Reading, not a choice: there is no
/// reroll, no Confirm and no press anywhere on it.
///
/// Two halves, split at the thread boundary (seat_preview.hpp):
///   * `build_seat_preview` -- the draw and the copy-out, on the worker, over its own world;
///   * `app::draw_seat_preview_window` -- the framed panel, on the main thread, the only
///     place a colour is looked up.

#include "ui/seat_preview.hpp"

#include "core/app.hpp"
#include "ui_scale.hpp" // px

#include <imgui.h>
#include <imgui_internal.h> // ImRect

#include "ui/chrome_frame.hpp"    // frame_current_window (STYLE.md § 2)
#include "ui/fonts.hpp"
#include "ui/history_lapse.hpp"   // lapse_year_label, for the origin sentence (BL-1099)
#include "ui/presentation.hpp"    // nation_colour: resolved on the main thread only
#include "ui/style.hpp"
#include "world/import_rule.hpp"      // import_makers_scope: what each body makes (BL-1921)
#include "world/building_profit.hpp" // estimate_building_profit -- the GDP read (BL-1281)
#include "world/era_timelapse.hpp"   // owner_slice_at / owner_none -- the origin sentence's realm
#include "world/hard_coded_world.hpp" // generation_report
#include "world/polity_identity.hpp" // polity_seat_region -- the origin sentence's seat fallback
#include "world/recipe_registry.hpp"
#include "world/sentiment.hpp"
#include "world/settlement.hpp"      // settlement_state::regions, nearest_region

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

const char* politics_word(ideology v)
{
    switch (v)
    {
    case ideology::authoritarian: return "authoritarian";
    case ideology::technocratic:  return "technocratic";
    case ideology::mercantile:    return "mercantile";
    case ideology::isolationist:  return "isolationist";
    }
    return "unknown";
}

const char* posture_word(expansionism v)
{
    switch (v)
    {
    case expansionism::passive:    return "passive";
    case expansionism::moderate:   return "moderate";
    case expansionism::aggressive: return "aggressive";
    }
    return "unknown";
}

/// BL-1099 / R22 -- THE ORIGIN SENTENCE (STARTUP.md § The seat; Ben, 2026-09-24), moved
/// whole from the retired selection screen: "Governed from <city>, in <region>, under
/// <nation>, the realm of <X> since <year>". The region is the settlement record's; the
/// realm is the polity holding that region at the opening year on whichever of the
/// cradle's records spans it, named as the board and the ticker name it (BL-1088), and
/// "since" is the realm's tenure, walked back through the earlier records while the same
/// polity id holds it (NR-939); the realm clause reads "its own realm" when it names the
/// nation's own (NR-941). Reads the world and the report only.
std::string seat_origin_sentence(const world& w, const generation_report& rep,
                                 int32_t origin_region, int32_t founded_year,
                                 const std::string& city, const nation_component* nat)
{
    const settlement_state* ss = w.gen_settlement.get();
    if (ss == nullptr || origin_region < 0
        || static_cast<std::size_t>(origin_region) >= ss->regions.size())
        return {};
    const std::string& region = ss->regions[static_cast<std::size_t>(origin_region)].name;

    const era_timelapse* recs[3] = {nullptr, nullptr, nullptr};
    int                  at      = -1;
    for (const generation_report::body_entry& be : rep.bodies)
    {
        const era_timelapse* order[3] = {&be.industrialisation_timelapse,
                                         &be.exploration_timelapse, &be.prehistory_timelapse};
        for (int j = 0; j < 3; ++j)
        {
            const era_timelapse* t = order[j];
            if (t->changes.empty()) continue;
            if (founded_year >= t->start_year && founded_year <= t->start_year + t->years)
            {
                at = j;
                break;
            }
        }
        if (at >= 0)
        {
            for (int j = 0; j < 3; ++j) recs[j] = order[j];
            break;
        }
    }
    const era_timelapse* rec = at >= 0 ? recs[at] : nullptr;

    const std::size_t origin      = static_cast<std::size_t>(origin_region);
    const auto        taken_since = [origin](const era_timelapse& t, int32_t year) {
        int32_t  since = t.start_year;
        uint16_t prev  = owner_none;
        for (const owner_change& ch : t.changes)
        {
            if (ch.year > year) break; // ascending by year
            if (ch.region != origin) continue;
            if (ch.owner != prev) since = ch.year;
            prev = ch.owner;
        }
        return since;
    };
    std::string realm;
    int32_t     since = 0;
    if (rec != nullptr)
    {
        const std::vector<uint16_t> slice = owner_slice_at(*rec, founded_year);
        const uint16_t              owner = origin < slice.size() ? slice[origin] : owner_none;
        if (owner != owner_none)
        {
            since = taken_since(*rec, founded_year);
            for (int j = at + 1; j < 3; ++j)
            {
                const era_timelapse* earlier = recs[j];
                if (earlier == nullptr || earlier->changes.empty()) break;
                if (since != recs[j - 1]->start_year) break;
                const int32_t               close = earlier->start_year + earlier->years;
                const std::vector<uint16_t> held  = owner_slice_at(*earlier, close);
                if (origin >= held.size() || held[origin] != owner) break;
                since = taken_since(*earlier, close);
            }
            if (owner < rec->polity_name.size() && !rec->polity_name[owner].empty())
                realm = rec->polity_name[owner];
            else
            {
                const std::vector<int32_t> seat = polity_seat_region(*rec, polity_first_region(*rec));
                if (owner < seat.size() && seat[owner] >= 0
                    && static_cast<std::size_t>(seat[owner]) < ss->regions.size())
                    realm = ss->regions[static_cast<std::size_t>(seat[owner])].name;
            }
        }
    }

    std::string s = city.empty() ? "Governed from " + region : "Governed from " + city + ", in " + region;
    if (nat != nullptr) s += ", under " + nat->name;
    if (founded_year != 0 && !realm.empty() && nat != nullptr && realm == nat->name)
        s += ", its own realm since " + ui::lapse_year_label(since);
    else if (founded_year != 0 && !realm.empty())
        s += ", the realm of " + realm + " since " + ui::lapse_year_label(since);
    else if (founded_year != 0)
        s += ", in " + ui::lapse_year_label(founded_year);
    s += ".";
    return s;
}

/// The capital's city name, read off the population centres directly -- the centre
/// standing on the capital tile, else the nearest one on its body. NOT
/// `market_city_name`, whose name cache is the main thread's: this runs on a worker.
std::string capital_city_name(const world& w, entity_id capital_tile)
{
    const auto ct = w.tiles.find(capital_tile);
    if (ct == w.tiles.end())
        return {};
    entity_id best = null_entity;
    long      best_d = 0;
    for (const auto& [pc, tile] : w.population_centre_tile)
    {
        const auto t = w.tiles.find(tile);
        if (t == w.tiles.end() || t->second.body != ct->second.body) continue;
        const long dx = t->second.grid_x - ct->second.grid_x;
        const long dy = t->second.grid_y - ct->second.grid_y;
        const long d  = dx * dx + dy * dy;
        if (best == null_entity || d < best_d || (d == best_d && pc < best))
        {
            best   = pc;
            best_d = d;
        }
    }
    if (best == null_entity)
        return {};
    const auto n = w.population_centre_name.find(best);
    return n != w.population_centre_name.end() ? n->second : std::string{};
}

ImU32 mix(ImU32 a, ImU32 b, float t) { return ui::style::mix(a, b, t); }

} // namespace

namespace ui {

std::shared_ptr<const seat_preview> build_seat_preview(const world& w,
                                                       const generation_report& report,
                                                       const landscape_score& landscape,
                                                       std::uint32_t draw_seed,
                                                       std::int32_t epoch_year)
{
    auto p       = std::make_shared<seat_preview>();
    p->draw_seed = draw_seed;
    // THE DRAW: the ranking and the weighted draw the seat has always used, keyed by the
    // session's draw seed rather than the world seed (STARTUP.md § The seat).
    p->ranking = rank_spawn_candidates(w, landscape);
    p->nation  = draw_spawn_seat(p->ranking, draw_seed);

    const auto nit = w.nations.find(p->nation);
    if (nit == w.nations.end())
        return p; // no major to draw: the preview says so
    const nation_component& nat = nit->second;
    p->name      = nat.name;
    p->character = std::string(nat.politics == ideology::isolationist ? "an " : "a ")
                 + politics_word(nat.politics) + " state, " + posture_word(nat.posture)
                 + " on its borders";
    p->tiles     = static_cast<int>(nat.tiles.size());
    for (const auto& [pc, comp] : w.population_centres)
    {
        if (comp.razed) continue;
        const auto t = w.population_centre_tile.find(pc);
        if (t == w.population_centre_tile.end()) continue;
        const auto n = w.tile_to_nation.find(t->second);
        if (n == w.tile_to_nation.end() || n->second != p->nation) continue;
        p->population += comp.population;
        ++p->centres;
    }

    // The home body: the capital's, else the world's home body.
    const auto ct = w.tiles.find(nat.capital_tile);
    p->body       = ct != w.tiles.end() ? ct->second.body : w.home_body;
    if (const auto bit = w.bodies.find(p->body); bit != w.bodies.end())
    {
        p->gw = bit->second.grid_width;
        p->gh = bit->second.grid_height;
    }
    if (p->gw > 0 && p->gh > 0)
    {
        const std::size_t n = static_cast<std::size_t>(p->gw) * static_cast<std::size_t>(p->gh);
        p->owner.assign(n, null_entity);
        p->water.assign(n, 1);
        for (const auto& [tid, tc] : w.tiles)
        {
            if (tc.body != p->body || tc.grid_x < 0 || tc.grid_y < 0 || tc.grid_x >= p->gw
                || tc.grid_y >= p->gh)
                continue;
            const std::size_t k = static_cast<std::size_t>(tc.grid_y) * p->gw + tc.grid_x;
            p->water[k] = is_water(tc.substrate) ? 1 : 0;
            if (p->water[k]) continue;
            if (const auto o = w.tile_to_nation.find(tid); o != w.tile_to_nation.end())
                p->owner[k] = o->second;
        }
        if (ct != w.tiles.end() && ct->second.body == p->body)
        {
            p->capital_col = ct->second.grid_x;
            p->capital_row = ct->second.grid_y;
        }
        // The neighbours: a land border is two land tiles side by side (east,
        // column-wrapped, and south) held by different nations -- the retired card's rule.
        std::vector<entity_id> ids;
        for (int row = 0; row < p->gh; ++row)
            for (int col = 0; col < p->gw; ++col)
            {
                const entity_id a = p->owner[static_cast<std::size_t>(row) * p->gw + col];
                if (a == null_entity) continue;
                const entity_id e = p->owner[static_cast<std::size_t>(row) * p->gw + (col + 1) % p->gw];
                const entity_id s = row + 1 < p->gh ? p->owner[static_cast<std::size_t>(row + 1) * p->gw + col]
                                                    : null_entity;
                for (const entity_id b : {e, s})
                {
                    if (b == null_entity || a == b) continue;
                    if (a == p->nation) ids.push_back(b);
                    if (b == p->nation) ids.push_back(a);
                }
            }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        for (const entity_id nb : ids)
        {
            const auto o = w.nations.find(nb);
            if (o == w.nations.end()) continue;
            const sentiment_value theirs = sentiment_toward(w.sentiment, nb, p->nation);
            const sentiment_value ours   = sentiment_toward(w.sentiment, p->nation, nb);
            p->neighbours.push_back({nb, o->second.name, is_major_nation(w, nb),
                                     theirs.trust < 0.0f || ours.trust < 0.0f});
        }
    }

    // The origin sentence, at the nation's grain: the region under its capital at the
    // opening year.
    p->capital = capital_city_name(w, nat.capital_tile);
    int32_t origin_region = -1;
    if (const settlement_state* oss = w.gen_settlement.get(); oss != nullptr && ct != w.tiles.end())
        if (const auto ob = w.bodies.find(ct->second.body); ob != w.bodies.end())
            origin_region = nearest_region(*oss, ct->second.grid_x, ct->second.grid_y,
                                           ob->second.grid_width);
    p->origin = seat_origin_sentence(w, report, origin_region, epoch_year, p->capital, &nat);
    return p;
}

std::shared_ptr<const seat_preview> settle_seat_preview(const seat_preview& base, const world& w,
                                                        const recipe_registry& reg,
                                                        const economy_report& last)
{
    auto p     = std::make_shared<seat_preview>(base);
    p->settled = true;
    if (const auto nit = w.nations.find(p->nation); nit != w.nations.end())
        p->treasury = static_cast<double>(nit->second.treasury);
    // GDP is NATIONS.md § GDP's reading, as the retired card read it: the last cleared
    // month's output of every building on the nation's ground, valued at its market's
    // price (`estimate_building_profit`'s revenue), times the months of a year.
    const import_makers_scope import_scope(w, reg); // one walk for every reading below
    for (const auto& [bid, b] : w.buildings)
    {
        const auto n = w.tile_to_nation.find(b.tile);
        if (n == w.tile_to_nation.end() || n->second != p->nation) continue;
        const building_profit bp = estimate_building_profit(w, reg, last, bid);
        if (!bp.has_data) continue;
        p->gdp_read = true;
        p->gdp_year += static_cast<double>(bp.revenue) * static_cast<double>(k_econ_ticks_per_year);
    }
    return p;
}

} // namespace ui

// ---------------------------------------------------------------------------
// The panel (main thread)
// ---------------------------------------------------------------------------

void app::draw_seat_preview_window(float top_y, bool corner)
{
    const ui::seat_preview* p = m_seat_preview.get();
    if (p == nullptr)
        return;

    // Bake the map runs once per published preview: the colour lookups happen here, on
    // the main thread, where the nation colour table lives.
    if (m_preview_bake.of != p)
    {
        m_preview_bake.of = p;
        m_preview_bake.base.clear();
        m_preview_bake.territory.clear();
        const int gw = p->gw, gh = p->gh;
        if (gw > 0 && gh > 0 && p->owner.size() == static_cast<std::size_t>(gw) * gh)
        {
            for (int row = 0; row < gh; ++row)
            {
                int   c0  = 0;
                ImU32 cur = 0;
                int   t0  = -1;
                for (int col = 0; col <= gw; ++col)
                {
                    ImU32 colour = 0;
                    bool  mine   = false;
                    if (col < gw)
                    {
                        const std::size_t k = static_cast<std::size_t>(row) * gw + col;
                        if (p->water[k])
                            colour = IM_COL32(22, 30, 44, 255);
                        else
                        {
                            // Every other nation's ground only faintly tinted, so the
                            // drawn nation's territory is the one thing lit on the map.
                            colour = IM_COL32(52, 56, 52, 255);
                            if (p->owner[k] != null_entity)
                                colour = mix(colour, ui::palette::nation_colour(p->owner[k]), 0.14f);
                            mine = p->owner[k] == p->nation;
                        }
                    }
                    if (mine && t0 < 0) t0 = col;
                    if (!mine && t0 >= 0)
                    {
                        m_preview_bake.territory.push_back({row, t0, col, 0});
                        t0 = -1;
                    }
                    if (col == 0) { cur = colour; continue; }
                    if (col < gw && colour == cur) continue;
                    m_preview_bake.base.push_back({row, c0, col, cur});
                    c0  = col;
                    cur = colour;
                }
            }
        }
    }

    const ImVec2 disp  = ImGui::GetIO().DisplaySize;
    const float  w     = std::min(ui::px(corner ? 520.0f : 760.0f), disp.x - ui::px(40.0f));
    const float  avail = corner ? disp.y * 0.6f : std::max(ui::px(200.0f), disp.y - top_y - ui::px(24.0f));
    if (corner)
        ImGui::SetNextWindowPos({disp.x - ui::px(16.0f), disp.y - ui::px(16.0f)}, ImGuiCond_Always, {1.0f, 1.0f});
    else
        ImGui::SetNextWindowPos({disp.x * 0.5f, top_y}, ImGuiCond_Always, {0.5f, 0.0f});
    ImGui::SetNextWindowSizeConstraints({w, 0.0f}, {w, avail});
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ui::px(18.0f, 16.0f));
    const bool open = ImGui::Begin("##seat_preview", nullptr, flags);
    ImGui::PopStyleVar(2);
    if (open)
    {
        ui::frame_current_window(ImGui::GetID("seat_preview")); // STYLE.md § 1: the panel frame
        const float inner = w - ui::px(36.0f);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner);

        ImGui::PushFont(ui::font_label());
        ImGui::PushStyleColor(ImGuiCol_Text, ui::style::mute);
        ImGui::TextUnformatted("YOUR NATION"); // Ben, 2026-12-12: drop "drawn at random"
        ImGui::PopStyleColor();
        ImGui::PopFont();

        if (p->nation == null_entity || p->name.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::style::ink);
            ImGui::TextUnformatted("This world holds no major nation to seat.");
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::PushFont(ui::font_title());
            ImGui::PushStyleColor(ImGuiCol_Text, ui::style::ink);
            ImGui::TextUnformatted(p->name.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::PushStyleColor(ImGuiCol_Text, ui::style::mute);
            ImGui::Text("A major nation: %s.", p->character.c_str());
            ImGui::PopStyleColor();
            ImGui::Dummy(ui::px(1.0f, 4.0f));

            // THE MAP: the home body, its nations tinted, the drawn nation lit in its own colour.
            if (p->gw > 0 && p->gh > 0)
            {
                const float  cell  = std::min(inner / static_cast<float>(p->gw),
                                              ui::px(corner ? 150.0f : 230.0f) / static_cast<float>(p->gh));
                const float  map_w = cell * static_cast<float>(p->gw);
                const float  map_h = cell * static_cast<float>(p->gh);
                const ImVec2 tl    = ImGui::GetCursorScreenPos();
                ImGui::Dummy({map_w, map_h}); // takes no input
                m_preview_map_rect[0] = tl.x;
                m_preview_map_rect[1] = tl.y;
                m_preview_map_rect[2] = map_w;
                m_preview_map_rect[3] = map_h;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const auto run_rect = [&](const preview_bake::run& r, ImU32 colour) {
                    dl->AddRectFilled({std::floor(tl.x + r.c0 * cell), std::floor(tl.y + r.row * cell)},
                                      {std::floor(tl.x + r.c1 * cell), std::floor(tl.y + (r.row + 1) * cell)},
                                      colour);
                };
                for (const auto& r : m_preview_bake.base)
                    run_rect(r, r.colour);
                const ImU32 lit = mix(ui::palette::nation_colour(p->nation), IM_COL32(255, 255, 255, 255), 0.40f);
                for (const auto& r : m_preview_bake.territory)
                    run_rect(r, lit);
                if (p->capital_col >= 0)
                {
                    const ImVec2 c{tl.x + (p->capital_col + 0.5f) * cell, tl.y + (p->capital_row + 0.5f) * cell};
                    const float  rr = std::max(ui::px(3.0f), cell * 1.4f);
                    dl->AddCircleFilled(c, rr + 1.5f, IM_COL32(10, 12, 18, 255), 12);
                    dl->AddCircleFilled(c, rr, ui::style::amber, 12);
                }
                dl->AddRect(tl, {tl.x + map_w, tl.y + map_h}, ui::style::rule);
            }
            ImGui::Dummy(ui::px(1.0f, 4.0f));

            ImGui::PushStyleColor(ImGuiCol_Text, ui::style::ink);
            if (!p->origin.empty())
                ImGui::TextUnformatted(p->origin.c_str());
            ImGui::Text("%d tiles, lit on the map. Population %.2f million in %d centres.", p->tiles,
                        p->population / 1000.0, p->centres);
            ImGui::PopStyleColor();

            // The neighbours, named: the retired card's land-border rule.
            std::string nbs;
            for (const ui::seat_preview::neighbour& n : p->neighbours)
            {
                if (!nbs.empty()) nbs += ", ";
                nbs += n.name + (n.major ? " (major" : " (minor") + (n.grudge ? ", a grudge)" : ")");
            }
            ImGui::PushStyleColor(ImGuiCol_Text, ui::style::ink);
            if (nbs.empty())
                ImGui::TextUnformatted("Neighbours: no nation shares a land border with it.");
            else
                ImGui::Text("Neighbours: %s.", nbs.c_str());
            ImGui::PopStyleColor();

            // The settle's figures, once the settle has landed.
            if (p->settled)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ui::style::ink);
                if (p->gdp_read)
                    ImGui::Text("Treasury %.0f cr. GDP %.0f cr a year.", p->treasury, p->gdp_year);
                else
                    ImGui::Text("Treasury %.0f cr. GDP: no month has cleared yet.", p->treasury);
                ImGui::PopStyleColor();
            }
            else
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ui::style::faint);
                ImGui::TextUnformatted("Treasury and GDP: once the settle lands.");
                ImGui::PopStyleColor();
            }
        }
        ImGui::Dummy(ui::px(1.0f, 2.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::style::faint);
        ImGui::Text("Draw seed %u. Play opens on this nation when the world is ready.", p->draw_seed);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}
