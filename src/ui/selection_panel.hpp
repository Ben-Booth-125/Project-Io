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

/// The **Method** lever — the tiled recipe grid whose Switch buttons call
/// `try_switch_recipe`. Only meaningful for a `processing_facility`; draws nothing
/// for any other type, so a caller may call it unconditionally.
///
/// Lived on the building Selection card's accordion until Ben's 2026-08-29 ruling that
/// the card's centre presents and never operates. Declared here so the Construction
/// ledger's Buildings view can call THE SAME BODY rather than grow a second recipe
/// switcher: two sets of controls writing the same field is how two surfaces come to
/// disagree.
void draw_production_method_section(world& w, const recipe_registry& reg,
                                     const economy_report& report, entity_id id);

/// The method grid's OFFER for building @p b: the browse indices (recipe_at) of
/// the rows the grid lists — same group as the active recipe, and runnable on
/// the building's body's air (the active recipe always listed). The one list
/// `draw_production_method_section` draws from; exposed so a verify check reads
/// what the grid offers rather than re-deriving it.
std::vector<int> method_grid_candidates(const world& w, const recipe_registry& reg,
                                        const building_component& b);

/// The method grid's Switch press onto ABSOLUTE recipe id @p recipe for building
/// @p id: `try_switch_recipe` for the player, and the refusal recorded for the
/// status line under the grid. The one body the grid's own button runs.
recipe_switch_result method_grid_press(world& w, const recipe_registry& reg, entity_id id,
                                       std::uint16_t recipe);

/// BL-1879 (review 2): a Switch press from the grid or a method dropdown is QUEUED here,
/// not applied in the draw; app::render takes each (`take_method_switch`, until it answers
/// false) and sends it through the session in a networked game (`corp_verb::set_recipe`),
/// or runs `method_grid_press` in single player. A whole-type choice queues one a stack.
void queue_method_switch(entity_id id, std::uint16_t recipe);
bool take_method_switch(entity_id& id, std::uint16_t& recipe);

/// The method @p b runs, as a registry id: a hand-dug site's is the root's, though it stores none.
std::uint16_t building_method_id(const recipe_registry& reg, const building_component& b);

/// Whether @p b has a method to choose: more than one its era authors (a site), or more than
/// one the grid would list (a works).
bool building_has_methods(const world& w, const recipe_registry& reg, const building_component& b);

/// THE METHOD CARD (Ben, 2026-12-16; TOOLTIP.md § The method card): the hover every method
/// control shares. The method's name, then its inputs and its outputs as item glyph, good and
/// figure a month at full supply, summed over @p ids. @p note is one closing line ("" for none):
/// the technology it waits on, or the price.
void draw_method_card(const world& w, const recipe_registry& reg, const std::vector<entity_id>& ids,
                      std::uint16_t to, const std::string& note);

/// THE METHOD DROPDOWN (Ben, 2026-12-16), one function for the building card, a building's row
/// in the Construction ledger and that ledger's whole-type row: the methods of the stacks
/// @p ids stand in, a choice queued (`queue_method_switch`) once for each stack that would
/// step, a locked method listed with its technology. @p steps_out, when given, receives the
/// labels of the methods not running.
void draw_method_combo(const world& w, const recipe_registry& reg, const std::vector<entity_id>& ids,
                       const char* imgui_id, const char* face, float width,
                       std::vector<std::string>* steps_out = nullptr);

/// The status line the grid draws under building @p id's rows after a refused
/// press, or "" when there is none.
const char* method_grid_status(entity_id id);

/// The building whose grid actually DREW that status line on the grid's last
/// drawn frame, `null_entity` when it drew none. Read by the air_gate check.
entity_id method_grid_status_drawn_for();

/// The WORKFORCE ROW, read-only (BL-1322, Ben 2026-10-13: the game sets the
/// player's workforce, one 25 % step a quarter (50 internal); the slider and Auto retired). A
/// filled bar of `workforce_target` over 0-200 (full at 200) with target/2 as the percentage to its right.
/// Drawn by the expanded building card and the Construction ledger's Buildings
/// view; writes nothing. Returns the percentage as drawn ("75%").
std::string draw_workforce_bar(const building_component& b);

} // namespace ui
