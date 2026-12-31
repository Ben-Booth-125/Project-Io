#pragma once

#include "plot_history.hpp"
#include "ui_state.hpp"
#include "world/economy_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/world.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ui {

/// Per-building profitability readout (BL-074) — the building's estimated net
/// per-tick contribution and the lines that make it up.
///
/// Declared here (it was previously an undeclared file-local definition) so the
/// Corporation dashboard's Production drill can show a building's economics through
/// the SAME builder the Selection band uses, rather than re-deriving the same sums
/// a second time and letting the two answers drift.
void draw_building_profit(const world& w, const recipe_registry& reg,
                          const economy_report& report, entity_id id,
                          std::string* net_out = nullptr, std::string* exp_out = nullptr,
                          ui_state* ui = nullptr);

/// Draw the **Selection content** — the polymorphic detail of the current
/// selection (ui_state::selected_entity), emitted into whatever window the caller
/// has opened. This is **frame-agnostic**: it owns no window and takes no layout
/// parameters, sizing itself from the live content region. Since BL-195 the sole
/// caller is the **Selection band** (selection_card.cpp) — the former fold-out
/// Selection panel is gone, and the shell column is ledgers-only. See
/// docs/ui/SELECTION.md, docs/ui/TOOLTIP.md.
///
/// The content is **polymorphic by selection kind** (selection.hpp): it dispatches
/// on selection_kind_of to the matching per-entity layout — a **tile** takes the
/// four-column tile element (preview, province card, tile card, action grid —
/// BL-1312) and draws NO header row; a **building** takes the same element for
/// its host tile with the building's stack expanded in the tile column; the
/// remaining kinds take their own layouts under a header row: the kind icon +
/// title and a **'go to'** button (routes through ui::focus_on_entity). There is
/// no close button — the Selection band is always open (BL-266).
///
/// The content draws nothing when there is no valid selection. The band frame
/// never lets that happen: with no valid selection it substitutes the player's
/// own corporation (the BL-266 resting state) before calling here.
///
/// For a selected **tile** the layout's "Construct Buildings" button opens the
/// Construction ledger on its Construction view — the contextual, per-tile entry to
/// construction, and the SAME view the nav rail's slot 3 opens, so the two doors
/// cannot show two different build bars.
///
/// @param w        World state (the content source). Mutable because the building
///                 layout operates its building directly — production method,
///                 workforce target, idle — the same way draw_construction_panel
///                 does. Destructive acts still take the deferred pending-request
///                 path (ui_state::construction), since erasing a building mid-draw
///                 would invalidate the iteration that is drawing it.
/// @param reg      Loaded registry — build costs / recipe economics.
/// @param report   Most recent economy step report — the building layout reads its
///                 per-building row for output/rate; the Population facts read its
///                 body_habitability for a population centre's workforce cap.
/// @param ui       UI state; read for the selection, written by 'go to' (focus),
///                 the close button (hide), and the tile "Construct Buildings" button.
void draw_selection_content(world& w, const recipe_registry& reg,
                            const economy_report& report, ui_state& ui);

/// The market history the market element reads its price trend from (BL-1694); the
/// app's own `m_market_history`, set each frame before the band draws. Null: no marks.
void set_selection_market_history(const market_plot_history* history);

/// The LOCATOR (Ben, 2026-11-20; LAYOUT.md § Bottom strip): the zoomed map of the ground
/// under the selection — a tile, a building's or unit's tile, a market's or nation's
/// capital — in the bottom-left tile. Draw it after the band, and only while no ledger
/// holds the column (a ledger covers it). A battle's card has already asked for its
/// ground page, and the locator shows that same ground.
void draw_selection_locator(world& w, ui_state& ui, ImVec2 origin, ImVec2 size);

/// Real name lookup for a unit's roster type (`unit_component::type` indexes
/// `unit_roster_table()` directly). An out-of-range index falls back to the
/// honest "Type %u" the rest of the codebase uses for opaque indices.
///
/// Declared here (it was previously an undeclared file-local definition) so
/// the Contracts ledger's force picker (BL-576) can name a candidate unit
/// through the SAME lookup the Soldier card's Roster page uses, rather than
/// re-deriving the same name a second time and letting the two drift.
std::string unit_roster_display_name(std::uint16_t type);

/// What one unit is called: its row's name, or "Conscripts".
std::string unit_display_name(const unit_component& u);

/// Draw the **tile construction ledger** — the tile-contextual build bar that actually
/// lets the player build, INLINE into whatever window is current. It is a section of
/// the Construction ledger's Construction view (`construction_panel.cpp`), which is the
/// one place it is drawn: the nav rail's slot 3 and the tile Selection element's
/// Construct button are two doors onto that single view, so neither door can show a
/// build bar the other does not.
///
/// Reads `ui_state::selected_entity` as the target tile. With no tile selected it draws
/// **"Select a tile"** and nothing else: the tiles the player COULD build on are the
/// site ledger's (construction_sites.hpp), drawn above this bar in the same view —
/// building first, then the tile (Ben, 2026-10-25, overturning 2026-08-29's "any
/// ordering of that list is a recommendation"; CONCEPT.md).
///
/// @p lp_cover is the selected tile's Logistic Point cover (`site_lp_cover`), handed to
/// `quote_for_tile` so the door and the site ledger quote one figure.
///
/// Lists every building type placeable on the tile (via placement_rules) with its
/// full construction cost as one credit total (build cost plus materials priced at
/// the local market), an expected net-per-tick magnitude bar drawn on a ceiling
/// shared across the list, the payback that capex implies, a reason-coded validity
/// read, and a Build action that enqueues a construction request on the tile
/// (ui_state::construction.pending_tile) — executed by app against the mutable
/// world, the same seam the placement-mode canvas click uses. Candidates sort by
/// expected net descending (BL-162), so the best options need no scrolling.
///
/// @param w    Read-only world (tile + deposits + player balance).
/// @param reg  Loaded registry — per-type build costs.
/// @param ui   UI state; read for the selected tile, written by the Build action
///             (enqueue).
void draw_construction_ledger_body(world& w, const recipe_registry& reg, ui_state& ui,
                                   float lp_cover = 1.0f);

/// The **Method** line on the levers: the method the building runs, named, with its card on
/// hover. A METHOD IS A BUILDING (Ben, 2026-12-17): nothing here changes it. Draws nothing for
/// a building with no method, so a caller may call it unconditionally.
void draw_production_method_section(world& w, const recipe_registry& reg,
                                     const economy_report& report, entity_id id);

/// The method @p b runs, as a registry id: a hand-dug site's is the root's, though it stores none.
std::uint16_t building_method_id(const recipe_registry& reg, const building_component& b);

/// THE METHOD CARD (Ben, 2026-12-16; TOOLTIP.md § The method card): the hover every method
/// control shares. The method's name, then its inputs and its outputs as item glyph, good and
/// figure a month at full supply, summed over @p ids. @p note is one closing line ("" for none):
/// the technology it waits on, or the price.
void draw_method_card(const world& w, const recipe_registry& reg, const std::vector<entity_id>& ids,
                      std::uint16_t to, const std::string& note);

/// The WORKFORCE ROW, read-only (BL-1322, Ben 2026-10-13: the game sets the
/// player's workforce, one 25 % step a quarter (50 internal); the slider and Auto retired). A
/// filled bar of `workforce_target` over 0-200 (full at 200) with target/2 as the percentage to its right.
/// Drawn by the expanded building card and the Construction ledger's Buildings
/// view; writes nothing. Returns the percentage as drawn ("75%").
/// Under the bar, where last month's labour fell short of what it asks for, the share that came.
std::string draw_workforce_bar(const building_component& b, const economy_report* report, entity_id id);

} // namespace ui
