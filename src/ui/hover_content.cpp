#include "hover_content.hpp"
#include "core/viewer.hpp" // BL-1899: the viewing nation (app-side)

#include "hover_card.hpp" // glyph_tooltip / glyph_text (TOOLTIP.md § The symbols)
#include "building_state.hpp" // BL-1239: the one running-state classification

#include "icons.hpp"
#include "presentation.hpp"
#include "prospect_view.hpp"   // BL-1610: deposits hidden until prospected
#include "wing_card.hpp"      // BL-1450: the wing marker's card
#include "ship_card.hpp"      // BL-1534: the ship marker's card
#include "player_side.hpp"    // owner_display_name
#include "world/sea_combat.hpp"
#include "world/air_combat.hpp"
#include "world/components.hpp"
#include "world/economy_system.hpp" // k_workers_per_labour_unit: workers, not units
#include "format.hpp"
#include "world/resource_names.hpp"
#include "world/recipe_registry.hpp" // the processing card names its recipe
#include "world/terrain_bonus.hpp" // TILES.md § Terrain as a throughput quantity
#include "world/logistics.hpp" // landform_logistics_cost — the landform's real cost (BL-232)

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace ui {

namespace {

// Terrain header shared by every tile hover (BL-231/BL-232). Composition names the
// HUE, landform names the GLYPH — and until now no tile hover mentioned landform at
// all, in any variant. That left the on-canvas landform glyphs and relief with no
// label anywhere the player naturally looks: the Selection panel named the landform,
// but reaching it takes a click, and a glyph vocabulary you can only learn by
// selecting each tile in turn is not learnable. Plains is the untouched baseline in
// both channels, so it stays unnamed rather than adding a word that says nothing.
void hover_terrain_header(const tile_component& tile)
{
    if (tile.landform == terrain_landform::plains)
        ImGui::TextUnformatted(terrain_name(tile).c_str());
    else
        ImGui::Text("%s \xc2\xb7 %s", terrain_name(tile).c_str(),
                    landform_name(tile.landform));
}

// --- The STRUCTURE lenses' cards (BL-673, closing NR-701) ------------------------
//
// Ben, 2026-08-28: "we should wire in contextual hover cards. For now leave them as
// placeholders, but for each lens, we need a different hover card."
//
// WHAT THESE FIX. BL-664 made a lens resolve the pointer to its own structure, and
// the card kept describing the TILE — so hovering a rival's plant under the
// Corporation lens said "Scrubby Volcanic, Habitability 11%" while a click there
// selected the corporation. The card answered a question the lens was not asking,
// and it was a LOSS against the old behaviour, where a marker at least gave you the
// building.
//
// THEY READ THE RESOLVER, NOT THE TILE. `ui_state::hovered_structure` and
// `hovered_structure_kind` are what `lens_structure_of_tile` already decided this
// frame, so the card's subject cannot disagree with the click's — which was the
// whole defect. Nothing here re-resolves anything.
//
// DECLARED PLACEHOLDERS, deliberately thin: each names the structure and says what
// the press will open. What they do NOT carry is the reading that would make them
// worth dwelling on — a corporation's holdings and balance, a catchment's clearing
// prices, a plate's collision record. Those are per-lens content designs, and
// guessing at them here would bake in five shapes nobody chose.

// BL-1406: the Corporation / Company owner card retired with those lenses.

// Market / Scarcity: the CATCHMENT, which is what both lenses tint.
void hover_structure_market(const world& w, entity_id market, bool scarcity)
{
    const auto it = w.markets.find(market);
    if (it == w.markets.end())
    {
        ImGui::TextDisabled("Market catchment");
        return;
    }
    const auto bit = w.bodies.find(it->second.body);
    if (bit != w.bodies.end())
        ImGui::Text("%s Market", bit->second.name.c_str());
    else
        ImGui::TextUnformatted("Market");
    ImGui::TextDisabled(scarcity ? "Shortfall catchment" : "Price catchment");
    ImGui::TextDisabled("Click: Market ledger");
}

// Continent: the PLATE. `hovered_structure` carries the synthetic key the resolver
// minted (plate index + 1, so 0 stays "none"), which is why this subtracts one
// rather than treating it as an id.
void hover_structure_plate(entity_id key)
{
    ImGui::Text("Plate %d", static_cast<int>(key) - 1);
    ImGui::TextDisabled("Tectonic plate");
    ImGui::TextDisabled("Click: History ledger");
}

// Logistics lens: THE GROUND, a hover read with no click (BL-1353; Ben, 2026-10-20,
// option A; BL-1843 for what it reads). LENSES.md § Logistics lens: "The hover card over a
// player road names the depots that cover it and their summed bonus, and the transport
// cost left after the cut, as a share of its base". The canvas read it for this tile
// (ui_state::lp_hover_*, off the bill's own cover), so nothing here routes anything. No
// "Click:" line: the press is inert and the card does not promise one.
//
// SHORT BY MEASUREMENT: the card is a fixed 200 px (hover_card.cpp kMaxWidth), about
// 25 characters a line.
void hover_structure_ground(const ui_state& ui)
{
    if (ui.lp_hover_road)
    {
        // A level is +50%, so the summed bonus counts the depot levels covering it.
        const int levels = static_cast<int>(std::lround(ui.lp_hover_bonus / 0.5f));
        if (levels > 0)
        {
            ImGui::Text("Depots: %d level%s", levels, levels == 1 ? "" : "s");
            ImGui::Text("Bonus +%.0f%%", static_cast<double>(ui.lp_hover_bonus) * 100.0);
        }
        else
        {
            ImGui::Text("No depot covers it");
            ImGui::TextDisabled("Hauls through lose their cut");
        }
        const float left = 1.0f / (1.0f + std::max(0.0f, ui.lp_hover_bonus));
        ImGui::Text("Transport: %.0f%% of base", static_cast<double>(left) * 100.0);
    }
    else
    {
        ImGui::Text("Off the road");
        ImGui::TextDisabled("No depot cut here");
    }
    if (ui.lp_hover_stations > 0)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("Station: %d level%s, +%d%%", ui.lp_hover_stations,
                            ui.lp_hover_stations == 1 ? "" : "s", 400 * ui.lp_hover_stations);
    }
    else if (ui.lp_hover_track)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("Rail track");
    }
}

// --- Exemplar 1: tile × resource lens -------------------------------------------

void hover_tile_resource(const tile_component& tile, const std::vector<resource_type>& toggled,
                         bool prospected)
{
    // Title: composition terrain name.
    hover_terrain_header(tile);

    // BL-1610: mapped ground the player has not prospected draws its terrain and
    // nothing of its deposits (DISCOVERY.md § Mapping, then prospecting).
    if (!prospected)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("Not yet prospected: deposits unknown");
        return;
    }

    // One stat line per toggled resource this tile carries (Ben, 2026-10-04: the lens
    // shows a toggled set, and a split tile carries several), with a richness band.
    bool any = false;
    for (const resource_type res : toggled)
    {
        const float dep = tile.resource_deposit[static_cast<std::size_t>(res)];
        if (dep <= 0.0f)
            continue;
        any = true;
        const char* band = dep < 0.25f ? "trace" : dep < 0.75f ? "moderate" : "rich";
        ImGui::Text("%s deposit: %.2f", presentation_of(res).name, static_cast<double>(dep));
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", band);
    }
    if (!any)
    {
        ImGui::Spacing();
        ImGui::TextDisabled(toggled.empty() ? "No resources toggled"
                                            : "None of the toggled resources here");
    }
}

// Fallback tile content (plain canvas or non-resource lens). This is the variant the
// player sees when simply looking at the map with no lens up, so it is where the
// landform glyph gets explained rather than merely named.
void hover_tile_default(const tile_component& tile, bool deposits_known)
{
    hover_terrain_header(tile);
    ImGui::Text("Habitability: %.0f%%",
                static_cast<double>(tile.habitability) * 100.0);

    // TILES.md § Terrain as a throughput quantity: what this ground makes run
    // better, so the bonus is learnable where the player looks at ground.
    const std::vector<terrain_bonus::suit> suit = terrain_bonus::suits(tile, deposits_known);
    if (!suit.empty())
    {
        std::string line = "Suits: ";
        for (std::size_t k = 0; k < suit.size(); ++k)
        {
            char part[64];
            std::snprintf(part, sizeof part, "%s%.*s +%.0f%%", k ? ", " : "",
                          static_cast<int>(suit[k].who.size()), suit[k].who.data(),
                          static_cast<double>(suit[k].share) * 100.0);
            line += part;
        }
        ImGui::TextUnformatted(line.c_str());
    }

    // The consequence, not just the name. Movement cost is the landform's real
    // mechanical effect — the multiplier the intra-body A* actually pays
    // (landform_logistics_cost, the canonical table). Deliberately NOT called a build
    // cost: TILES.md lists this same table as a "build cost modifier", but no build
    // path reads it, so saying so here would teach the player something untrue.
    //
    // Latin-1 only in this string. The font is loaded with ImGui's default glyph
    // range, so anything above U+00FF renders as "?" — which is why the 26 existing
    // "\xe2\x80\x94" em-dashes across the UI currently draw as question marks. The
    // middle dot (U+00B7) and multiplication sign (U+00D7) are inside the range and
    // do render.
    if (tile.landform != terrain_landform::plains)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("Convoys pay \xc3\x97%.2f to cross",
                            static_cast<double>(landform_logistics_cost(tile.landform)));
    }
}

// --- Exemplar 2: building × supply lens (or any lens) ---------------------------

// The operational internals shared by the player card and (BL-408) the god-view
// rival card: target/recipe, workforce, and the status why-line. Factored out of
// hover_building_supply so the god view shows a rival THROUGH the same lines the
// player reads about their own buildings, rather than a second wording that
// could drift.
void hover_building_detail(const world& w, const recipe_registry* reg,
                           const economy_report* report, entity_id eid,
                           const building_component& b)
{
    // Stat line 1: what it produces / targets.
    if (b.type == building_type::extraction_site)
    {
        const std::string line = "{good:" + resource_names::name_of(b.target_resource) + "} "
                               + resource_name(b.target_resource);
        glyph_text(line.c_str()); // TOOLTIP.md § The symbols
    }
    else if (b.type == building_type::processing_facility)
    {
        // What it makes - the title already says it is a processing facility.
        const recipe* rc = reg ? reg->get_recipe(b.recipe) : nullptr;
        if (rc != nullptr)
            ImGui::TextUnformatted(rc->display_name.c_str());
    }
    // Any other type: the title already names it (TOOLTIP.md § The budget).

    // Stat line 2: workforce (proxy for output rate).
    {
        char wf[32];
        // People, not units (Ben, 2026-11-25): a labour unit is a thousand workers.
        std::snprintf(wf, sizeof wf, "{lab} %s",
                      fmt::abbreviate(static_cast<double>(b.workforce_assigned) * k_workers_per_labour_unit).c_str());
        glyph_text(wf);
    }

    // Why-line: the running state and its reason. BL-1239: classified by the ONE
    // function the tile element's Production section and the building card's
    // Status page also read (building_state.hpp), so the three surfaces cannot
    // disagree about whether a building runs or why it does not. Construction
    // still outranks every other state (BL-323 S4); the Selection panel's
    // construction_status gives the fuller rate/stall diagnosis on click.
    ImGui::Spacing();
    const building_running_state rs = classify_building_running(w, reg, report, eid, b);
    ImGui::TextDisabled("%s", running_state_text(rs).c_str());
}

void hover_building_supply(const world& w, const recipe_registry* reg,
                           const economy_report* report, entity_id eid,
                           const building_component& b)
{
    // Title: building type name.
    ImGui::TextUnformatted(building_type_name(b.type));

    hover_building_detail(w, reg, report, eid, b);
}

// --- BL-068: rival building hover — type + owner only ---------------------------
// The competitor information-asymmetry rule: a rival's marker, building type, and
// owning corporation are public; production rate and stockpile are private. The
// hover card therefore shows the two public facts and nothing about throughput.
//
// BL-408: under spectator god view (@p god_view) the private half opens — the
// same detail lines the player card draws — because with no human seat there is
// nobody the asymmetry protects. The owner attribution stays (a spectator
// reading a field of corps needs the WHOSE more, not less), and the why-line
// names god view so the card never passes itself off as normally-public intel.
void hover_building_rival(const world& w, const recipe_registry* reg,
                          const economy_report* report, entity_id eid,
                          const building_component& b, bool god_view = false)
{
    // Title: building type (public).
    ImGui::TextUnformatted(building_type_name(b.type));

    // Owner corporation (public) — the only other channel the card may reveal.
    // A tiny inline corp emblem (BL-090) precedes the name so the rival's identity
    // reads the same shape/colour here as on the canvas marker and in the Selection
    // header. Shape + colour route through the shared palette source of truth.
    // BL-1407: the owner is the building's NATION (public).
    if (const auto nit = w.nations.find(owner_nation_of(w, eid)); nit != w.nations.end())
        ImGui::Text("Owner: %s", nit->second.name.c_str());
    else
        ImGui::TextDisabled("Owner: unknown");

    if (god_view)
    {
        // The internals, through the SAME lines the player card uses.
        hover_building_detail(w, reg, report, eid, b);
        ImGui::TextDisabled("Competitor \xe2\x80\x94 god view");
        return;
    }

    // Why-line: name the asymmetry rather than leak production / stockpile.
    ImGui::Spacing();
    ImGui::TextDisabled("Competitor \xe2\x80\x94 output private");
}

} // namespace

// --- Public entry point ---------------------------------------------------------

void draw_hover_content(const world& w, const ui_state& ui, entity_id eid,
                        const recipe_registry* reg, const economy_report* report)
{
    if (eid == null_entity)
        return;

    // THE STRUCTURE THE LENS RESOLVED comes first, ahead of every kind branch
    // (BL-673). Under a lens the pointer resolves to a structure or to nothing, and
    // the card must describe the same thing the click will select — a card keyed on
    // the entity kind cannot, because the entity here is only the ground the
    // structure happens to cover.
    //
    // The Resource lens is the exception that proves the rule: its structure IS the
    // deposit on this tile, so the tile card already answers the lens's question and
    // is left alone below.
    switch (ui.hovered_structure_kind)
    {
    case structure_kind::market:
        hover_structure_market(w, ui.hovered_structure,
                               ui.overlay == overlay_mode::scarcity);
        return;
    case structure_kind::plate:
        hover_structure_plate(ui.hovered_structure);
        return;
    case structure_kind::ground:
        hover_structure_ground(ui);
        return;
    default:
        break; // deposit, nation, none — fall through to the kind dispatch
    }

    // Dispatch: tile
    if (const auto tile_it = w.tiles.find(eid); tile_it != w.tiles.end())
    {
        const tile_component& tile = tile_it->second;
        // No Population variant: that lens is a pure read with no hover at all
        // (SELECTION.md rule 3), so the canvas never routes a tile here under it.
        if (ui.overlay == overlay_mode::resource)
            hover_tile_resource(tile, ui.lens_resources,
                                tile_deposits_readable(w, tile, ui.spectating && ui.god_view));
        else
            hover_tile_default(tile, tile_deposits_readable(w, tile, ui.spectating && ui.god_view));
        return;
    }

    // Dispatch: building. Player-owned buildings show full operational detail;
    // rivals show type + owner only (BL-068 visibility rule) — unless spectator
    // god view is on (BL-408), where the rival card opens its detail too. The
    // rival path is kept (not switched to the player card) so the owner
    // attribution and the god-view tell stay on the card.
    if (const auto bld_it = w.buildings.find(eid); bld_it != w.buildings.end())
    {
        if (is_viewer_owned(w, eid))
            hover_building_supply(w, reg, report, eid, bld_it->second);
        else
            hover_building_rival(w, reg, report, eid, bld_it->second,
                                 ui.spectating && ui.god_view);
        return;
    }

    // No market dispatch: the Planetary canvas's market-centre marker and its
    // hover target retired (Ben, 2026-10-10), so a market never reaches here —
    // under the Market lens the card's subject is the tile (BL-664).

    // BL-1534: a ship's marker. What it is and what it does; a rival's ship names its class
    // and owner only (BL-068).
    if (const auto sit = w.ships.find(eid); sit != w.ships.end())
    {
        ImGui::TextUnformatted(ship_display_name(w, eid));
        ImGui::TextDisabled("%s", ship_class_label(ship_class_of(sit->second)));
        if (ship_is_players(w, eid))
        {
            if (reg != nullptr)
                ImGui::TextDisabled("%s", ship_status_text(w, *reg, eid).c_str());
            ImGui::TextDisabled("Press to select the ship");
        }
        else if (const char* who = owner_display_name(w, sit->second.owner))
            ImGui::TextDisabled("%s", who);
        return;
    }

    // BL-1450: an air wing's marker at its airbase. What it is and what it flies;
    // a rival's wing names its class only (BL-068: internals stay private).
    if (const auto wit = w.wings.find(eid); wit != w.wings.end())
    {
        ImGui::TextUnformatted(wing_display_name(w, eid));
        ImGui::TextDisabled("%s", air_class_label(wing_class(wit->second)));
        if (wing_is_players(w, eid))
        {
            if (wit->second.mission == air_mission::none)
                ImGui::TextDisabled("No mission");
            else
                ImGui::TextDisabled("%s over %d province%s", air_mission_label(wit->second.mission),
                                    static_cast<int>(wit->second.provinces.size()),
                                    wit->second.provinces.size() == 1 ? "" : "s");
            ImGui::TextDisabled("Press to select the wing");
        }
        return;
    }

    // Fallback: unknown entity kind — show nothing rather than crashing.
    ImGui::TextDisabled("Entity %u", static_cast<unsigned>(eid));
}

} // namespace ui
