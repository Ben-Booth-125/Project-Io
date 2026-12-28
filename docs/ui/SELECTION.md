# Project Io — Selection Info Element

> **Settles:** which three pointer states exist and what each one drives · which
> press changes which of them · what this element offers for each kind of thing
> selected, and where its deeper reference lives · what repeat-clicking the same
> ground does · how a stack of things under one pointer resolves to a single one ·
> how an active lens narrows what a press may resolve to and which ledger it
> drives · what this surface deliberately refuses to be.
> **Not here:** the hover card itself (TOOLTIP) · what a lens shows (LENSES) ·
> where the band sits in the shell (LAYOUT) · the ledgers it points at (MENU).
> **Confused with:** TOOLTIP.md, LENSES.md, LAYOUT.md.

The **Selection info element** is a pinned **action surface** that answers one
question about the **current selection** — whatever entity the player last
single-clicked: **"what's my move here?"** It is the opposite of a ledger: a
ledger is exhaustive reference reached deliberately from the rail; this is a
decision prompt that appears when you click. One primary **action** per
selection kind, dominant; a slim line of decision-relevant **facts**; a
**'go to'** for the deep ledger where reference detail actually lives.

It is **not** reachable from the navigation rail — the only way to open it is
to select something — and it is **not** a stat-block encyclopedia (see § Not a
stat block below); full per-entity detail lives in the Tile Ledger, Market
Ledger, Balance Ledger, etc., one 'go to' away.

See also: [LAYOUT.md](LAYOUT.md) (where it sits in the shell), [CANVASES.md](CANVASES.md)
(the click model), [TOOLTIP.md](TOOLTIP.md) (the hover card), and
`src/ui/view_nav.hpp` (`focus_on_entity`, the 'go to' target).

---

## The three interaction states

Three distinct pointer states, independent of one another: an entity can be any
combination of active, focused, and selected at once.

| State | Meaning | Lifetime | Drives | Backing |
|---|---|---|---|---|
| **Active** | The navigation **anchor** — which body/tile the canvas rungs are framed around. | Persists until you navigate. | Which Circumplanetary/Planetary rung renders, and around what. | `ui_state.active_body`. |
| **Focus** | The entity **under the pointer** right now. | Transient, per-frame. | The hover card (see [`TOOLTIP.md`](TOOLTIP.md)). | `ui_state.hovered_entity` + `hover_ticks` (stable-hover detection), plus the `hover_card_*` fields (subject, glance/stuck phase, anchor, last rect). |
| **Selection** | The entity the player **single-clicked** to inspect. | Persists until you select something else (or clear). | The Selection info element's contents and its 'go to' target. | `ui_state.selected_entity`. |

Key consequence: **Selection is distinct from Active.** Selecting a body in the
Solar view fills the panel but does **not** move or re-anchor the canvas. Only
**navigation** (double-click, or the panel's 'go to' button) changes Active.

---

## Click model

Two gestures, applied uniformly across all three canvases:

- **Single-click an entity → select it.** Sets `selected_entity`, opens (or
  re-points) the Selection info element. **No view change** — same rung, same
  pan, same zoom. *On the Planetary canvas, a click that hits no marker selects
  the **tile**, and the tile carries its province — see § The province is a
  section, not a selection.*
- **Double-click an entity → navigate to it.** Routes through
  `ui::focus_on_entity`, which resolves the entity to its most informative view
  (descend a rung, focus a surface/tile, or — for non-spatial entities — open
  the relevant ledger).
- **Single-click empty space → clear the selection.** The band stays open and
  returns to its resting state — the player's own nation (see § Always
  open below).

The 'go to' button on the panel is exactly equivalent to a double-click on the
current selection.

**Clicking is the only opener.** Hovering never opens the Selection band — one
gesture, one meaning (`hover_card.hpp`'s header comment is the code-side record).
Hover drives only the two-phase glance→stick card, TOOLTIP.md. A dwell-to-open
opener is ruled out (Ben, 2026-07-30).

A single click never descends the zoom ladder. The minimap ascend gesture stays
a single click — the minimap has no selection semantics.

**Everything above describes the canvas with NO LENS active.** Under a lens the click model
collapses to one tier and the marker precedence inverts — see § A lens collapses selection to ONE
TIER, which supersedes this section wherever the two differ.

---

## Action + Facts — content by selection type

The panel is **polymorphic by selection kind**, but not as a stat block. The
entity's kind is resolved by probing the `world` maps (the same discrimination
`focus_on_entity` does: `w.tiles`, `w.buildings`, `w.units`, `w.markets`,
`w.bodies` and nations), and the kinds without a dedicated layout
render through the same two-column split:

- **Action** (left, dominant, ~58% of the content width) — the ONE primary
  move for this kind, via `draw_selection_action` (`src/ui/selection_panel.cpp`).
- **Facts** (right, muted) — only what informs that action, via
  `draw_selection_facts`. Everything encyclopedic (orbit, composition,
  deposits, prices) lives in the ledgers.

### The centre may operate (Ben, 2026-12-02)

**The Selection element may hold levers** (Ben, 2026-12-02, NR-1285: the rule that its centre
presents data and never operates is retired). A control that acts on the selected thing may sit on
its card, beside what the card reports. The 2026-08-29 rule had moved such controls to the ledgers;
a ledger still holds what acts on many things at once, and a control that already lives in a ledger
may stay there.

The **menus-are-broad-ledgers** test in `MENU.md` still asks whether a *surface* earns a rail slot.
Where a control lives once the surface exists is now a choice of fit: on the card when it acts on the
one thing selected, in a ledger when it acts across the estate.

Each kind routes its 'go to' to the right place:

| Selection kind | Action (hero) | Facts (muted) | 'Go to' target |
|---|---|---|---|
| **Tile** | Dedicated four-column band, no header row — § The tile element's layout. | | None on the band (no header row). A double-click or a pin's go-to centres the canvas on the tile (`focus_on_tile`). |
| **Body** (planet/moon/asteroid/station/star) | Unsurveyed → its **Survey section** (how it is mapped, then mapping and prospecting progress; no press). Surveyed → **Go to surface** (descends via `focus_on_entity`). Beside either, **Launch Satellite** on any body, and **Launch Lander** on any but the home world (§ The body element's orders). The star carries none of them. | **Commercial activity** pulse (activity fog) — see below. | Canvas: `focus_on_surface` — descend to the body's **Planetary tile surface**, the most informative rung. (Not `focus_on_body` / the orbital framing: landing on a sparse circumplanetary view reads as "nothing happened".) |
| **Building** (any) | The host tile's card with this stack expanded in place, no header row — § The building element's layout. Player-owned and rival buildings alike. | | None: the tile element draws no go-to. |
| **Unit** | Dedicated three-column band — § The unit element's layout. | | Canvas: entity's position. |
| **Front** (non-entity) | Its own card — § The front element. | | None: a front is selected from its line on the canvas. |
| **Market** | § The market element. | | Canvas: `focus_on_tile` on the market's **capital** — the population centre it is named for (Ben, 2026-11-20), not its clearing `centre_tile`, which is a trade site near the city. A market no centre names lands on its centre tile; an unanchored one frames its body's surface. |
| **Nation** | § The nation element. | | Canvas: `focus_on_tile` on the nation's **capital** (`nation_component::capital_tile`; Ben, 2026-11-20). |
| **Space asset** (a satellite or a station) | The player's own station: § The station element, where it is managed. A rival's station or satellite: that element's incognito version. | The player's own satellite: the shared space-asset summary, the same the hover card draws: owner, node, state. | None: it is pressed on the Circumplanetary rung it is drawn on. A station is selected by its core's id; its modules are not selectable on their own. |
| **Space unit** (a ship; its fleet) | The player's own: **Move**, **Dock** / **Undock**, **Refuel**, **Bombard** — § The space-unit element. A rival's: none. | The fleet card's frame, for a fleet or for one ship: hull, owner, node or transit, the stat grid (hull points, Δv budget, propellant, firepower, armour, cargo), the ship rows, and on a ship's own card its fitted modules. The hover card draws the shared space-unit summary. | None: it is pressed on the Circumplanetary or Solar rung it is drawn on. |

So 'go to' is itself polymorphic over the canvas rung: most kinds land on a tile, a body
frames its surface.

### The tile element's layout

A selected **Tile** takes a dedicated layout (`draw_tile_selection`,
`src/ui/selection_panel.cpp`) running **left to right** across the band in three columns
(Ben, 2026-10-13, the sprint 54 tile pass; it supersedes the 2026-07-28 three-column layout
and the 2026-08-24 six-section nav). The preview that was its first column is the **locator**
in the bottom-left tile (Ben, 2026-11-20; `LAYOUT.md` § The locator), so the province and tile
cards take its width. **The three columns take equal thirds of the band** (Ben, 2026-11-24:
"split the width into 3 sections instead of two"):

> **Province → Tile → Build here** (the preview, below, draws in the locator)

**The tile element draws no header row.** The shared `[icon] Tile [x, y] · type  [>]` row
spent a line of the band on a name the canvas already shows and a 'go to' that is a no-op for
a tile (§ Action + Facts). The whole band height goes to the four columns. Kinds that are not
a tile keep the shared header (§ Layout & chrome).

1. **Preview — the zoomed hex neighbourhood, drawn in the locator.** A bordered render of the selected tile and its
   immediate ring (`draw_tile_neighbourhood`, radius 2), the selected tile picked out, drawn
   from the **baked neighbourhood page** — the same ground and grade the canvas draws. The
   canvas stands its buildings as 3D geometry, which a flat page cannot hold, so the view draws
   the **same standing parts seen from above** over the page: each roof, tank and stack in its
   own colours, lit from the north-west, its shadow cast south-east (Ben, 2026-11-20). A plan of
   the 3D buildings, never a bare pad where a building stands. **Until that page is ready for this tile, the box shows a loading bar**, not flat
   per-hex colour fills. The fills read as a second, strategic-looking map of the same ground,
   which is a claim about what the tile looks like that the bake then contradicts a moment
   later. A bar says the true thing: the picture is coming.
2. **Province — one titled card**, province grain throughout, the selected tile serving only
   to name which province is meant. No pager: everything the province answers fits one card,
   and **the card itself never scrolls** — only the resource table does, inside its own rows
   (Ben, 2026-10-13, round 2). Top to bottom:
   - **The header row** — the title, then the **capacity bar, narrowed** to share the row, then
     the **population count right-aligned** at the row's end. Where the card is too narrow for the
     bar to read beside them (a larger UI Scale step at its floor), the title and the population
     keep the row and the bar takes a row of its own beneath, full width: the three never draw
     over one another.
   - **Capacity** — the province's building count against its **province building ceiling**
     (`../economy/PRODUCTION.md` § The province building ceiling), drawn as a **bar**. Hovering
     the bar opens a tooltip naming **where the capacity is granted** — the ceiling's four
     sustain inputs (area, infrastructure, habitability, population), each with its share, the
     same terms `province_building_ceiling` computes from. A ceiling of `-1` is UNKNOWN and the
     bar says so rather than drawing room.
   - **The resource table** — one row per workable resource in the province, three columns:
     **Built** (extraction sites in the province targeting it), **Max** (the province's placement
     capacity for it — summed `stack_capacity` over member tiles that would accept an extraction
     site, through the same `can_place_in_world` the placement seam uses, so the table cannot
     disagree with the build button) and **Resource** (the province's deposit of it, **summed**
     across member tiles — a deposit is a stock, so several tiles each holding a little iron *is*
     one province holding that much). Richest deposit first. Each row names its resource by
     **glyph, not text**: the extraction-site glyph keyed to that resource, in its colour, with
     the name on hover (Ben, 2026-11-04) — at the 1280×720 floor the card was about 135 px, and a
     name column left the longest names 4 px. The glyph stays at the 12 px default UI
     (`LAYOUT.md` § UI scale; re-read 2026-11-11): the card is about 180 px at 1280×720 and the
     glyph, Built, Max and Resource columns take about 145 of it, while a name column would need
     about 80 px for the longest name (Rare Earth Ore) where the glyph takes about 20, so names
     would still clip the Resource column at the right edge. Agricultural Produce's hover name is **Farm**
     (Ben, 2026-10-14) — the name of what is built on it. This one table replaces the former
     separate Buildings and Deposits sections: they were two readings of the same rows.
     It takes the rest of the card's height and **scrolls inside itself**.
   - **Population** — the province total in thousands, **top right of the header row**.
     Hovering it lists each population centre by name with its scale word (Outpost /
     Settlement / Town / City / Metropolis, POPULATION.md § Scale bonus model), headcount and
     habitability, largest first; a centre standing on the *selected tile itself* is marked.
     Under each centre a line gives its **growth**: the annual rate and its two parts, the
     base from its nation's qualification and the consumer bonus from its upper rungs' fill
     — or, below a floor, the decline and which floor failed (staples under half met,
     habitability under one half), as POPULATION.md § Growth, decline and razing rules it.
     The list moved into the hover so the table can have the card's height. Province grain
     because the data model is.

   On unpartitioned ground (ocean) the card says there is no province and falls back to the
   tile's own deposits.
3. **Tile — one titled card: the buildings on this tile.** Tile grain, because a building
   stands on a tile. **Buildings only** — no market or price rows; what the tile's goods fetch
   is the Market ledger's question. **The title is the word "Tile" alone**, with the road tier
   beside it where one meets the tile — no grid coordinates (Ben, 2026-11-22): the canvas marks
   which tile is selected, and a coordinate pair answers no question the player asks.
   - **A figure row, between the title and the grid** — five glyph cells across, each a
     figure with its words in its hover, never a labelled list (Ben, 2026-11-20: "a grid with
     glyphs above the list of buildings, capacity can go next to logistics points usage, and we
     can use tooltips rather than listing it"). The two Logistics cells answer Ben's 2026-10-16
     ask (BL-1354, tile logistics section) in the bill's terms: Logistic Points are a credit
     bill, not a pool (`LOGISTICS.md` § Logistic Points), and the bill is **surfaced** (§ Rules a
     cut keeps, 6), read off the tick's own bill rows, never re-derived:
     - **Cut** (the truck-depot glyph) — the summed truck-depot bonus on this tile's road,
       "+0%" on a road no depot covers; a dash off the road.
     - **Bill** (the Logistics lens's truck) — this tick's haul bill of the tile's producing
       buildings, in credits; glyph and figure turn the warning colour when one of them idled
       because the bill went unpaid or it has no haul route.
     The five cells spread across the whole row at equal gaps, the first flush left and the last
     flush right (Ben, 2026-11-25: "space out the buttons on the tile header now so they fill the
     whole space"); each hover runs to the next cell's start.
     - **Capacity** (the capacity glyph) — the tile's non-extraction buildings over its
       `non_extraction_stack_cap` (`../economy/PRODUCTION.md`), warning-coloured when full. Its
       hover names what counts, that filling it turns the tile urban, and each readable
       deposit's extraction sites over its own `stack_capacity`.
     The two people cells take the wider share of the row (Ben, 2026-11-25: "improve visibility
     on the population of a tile and allocate more space in the header for it"), and both are
     written in people, never labour units (`../economy/POPULATION.md` § The labour pool):
     - **Population** (the population glyph) — the people of the centre standing on this tile,
       abbreviated ("84k"); a dash where no centre stands. Its hover gives the headcount and the
       twentieth of it that works in industry.
     - **Employed** (the industry glyph) — the workers this tile's producing buildings were granted
       this tick: each building's requested share (`workforce_assigned`) times its pool grant
       (`economy_report.building_labour`), in workers; a dash where no building here employs
       anyone. Warning-coloured when any building is granted less than it wants. Its hover lists
       each building's workers against its want. Like **Used**, it counts the player's own
       buildings only, and names how many rival buildings it left out.
     Hovering **Cut** names the depot levels behind it, the transport left after the cut as a
     share of its base, and a station's levels and rail cut where one stands. Hovering **Bill**
     gives the bill planned and charged, one line per building — its bill, or its idle cause in
     the loss colour ("the treasury could not pay", "no haul route to its market") — and the
     tile's **route** to its market centre as the bill prices it: by road, rail or port, the
     effective distance, and what the weakest link leaves of the transport (meaningful on an
     empty tile too). The expanded building card carries the same bill and route in its Haul
     line and its route column (§ The building element's layout).
     **The bill counts the player's own buildings only**: a rival building's bill is its run rate,
     which the competitor-visibility rule keeps private (DISCOVERY.md), so the detail names how
     many rival buildings were left out rather than folding them into the figure. Spectator god
     view counts every building, as it opens every rival card.
   - **A grid of the tile's buildings, one row per stack** (grouped by type, what it makes, an
     extraction site's method, and owner — `placement_rules::stack_members`; a rival's stacks group by type and owner only, since
     splitting them by recipe would itself reveal the recipes). **It is a grid with a header row**
     (Ben, 2026-11-24: "rework the existing buildings list to be more of a grid, with number owned in
     its own column, dropping the 'x'"): the **type glyph** (`icons::building`), the **building
     name**, **Here** — how many of the stack stand on this tile, a plain number on every row, never
     a ×N mark — what it **makes** (a resource pip), its **Net** per month
     (coloured by sign: the stack's **Net** exactly as its card's Money column shows it, next
     month's forecast over the same buildings, Ben, 2026-12-22) and
     the **state mark**. A **rival's** row shows glyph, name and count, its pip empty and its Net a
     dash (DISCOVERY.md, the competitor-visibility rule). A stack still under construction leaves
     Net empty, and its state mark names the good that holds it.
   - **Building, Here and Net sort the grid** (Ben, 2026-12-28): one press sorts, a second reverses, a
     third returns the tile's own order. A row with no figure goes last either way.
   - Running state (Understaffed, Idle and its reason) is **not** in the row. It is read on
     the building's own Status page, one press away, and in the building hover card.
   - **An unbuilt tile states *Nothing built here* positively.**
   - **Pressing a button expands that building in place** — § The building element's layout.
     The province card and the preview stay where they are; only the tile card and the action
     grid change.
4. **Build here — the buildings this tile takes, one row each** (Ben, 2026-11-24: "use the third
   section for a list of constructible buildings. We should be able to sort this list by
   profitability, number of owned buildings, and by name"). It replaced the 2×3 action grid,
   whose only live cell was Construct. **An alternate door, not a replacement**: the
   construction ledger keeps its own route, and the column's heading carries the ledger glyph that
   opens it, with the primed accent ring when something is placeable and nothing is under way.
   - **The rows** are the Site Finder's options (`site_options`) that pass the **Build door's own
     gates on this tile** — the body's air, then `placement_rules::can_place_in_world` with the
     player's actor named — so the list never offers what the press would refuse. A building
     that passes but costs more than the treasury holds stays listed, its "+" disabled, its
     hover the cost against the purse. **While a site builds on the tile the list stays**, gated
     as a queued order is (Ben, 2026-11-25: "keep the build here table"): the one-site rule is
     passed and the orders already waiting take their room (`../economy/PRODUCTION.md` § The build
     queue). **A kind already on the tile keeps its row** though the tile takes no more of it, its
     "+" disabled and its hover the rule's words, so its "−" stays in reach at the cap.
   - **The columns**: the type glyph, the **name**, **Owned** — how many the player's nation holds
     of that building **nationwide**, standing and under way (Ben, 2026-11-24: "nationwide for
     this"), keyed as the finder keys a building (an extraction site by its good, a processing
     facility by its recipe, anything else by type) — what it **makes**, the **Net** a new one
     would earn **on this tile** (`quote_for_tile` at the tile's Logistic Point cover: the
     Site Finder's figure, so the two surfaces can never quote one building two ways; a dash
     where the building sells nothing, as the finder's grid has no figure for it), and on the
     row's end **"−" and "+" side by side** (Ben, 2026-11-25: "let's show a '-' and a '+' side by
     side, rather than the construct glyph"). **"+"** adds one: its hover is the cost, and its
     press is the map press's own path (`construction.pending_*`), as the finder's cell press is.
     On a tile whose site still builds, the press **queues** the building, and the hover says it
     waits and that its flat cost is held now. **"−"** removes one of that kind from this tile:
     the newest queued order first, its cost returned; then a site still building; and only then
     a standing building, demolished (Ben: "If a building is queued or in progress, decreasing the
     size cancels the build order rather than demolishing an existing building"). Its hover names
     which of the three it will do; it is disabled where none of the kind stands or waits here.
     Owned counts a queued order too, as one more under way.
   - **Sort** by **Net**, **Owned** or **Name**, by pressing the header. Pressing the active
     header flips its order; the list opens on Net, highest first, with unpriced rows last. Ties
     fall to the option order.
   - **A search box heads the list** (Ben, 2026-11-25: "let's put a search box at the top"): it keeps the
     rows whose name holds the typed text, in any case, and says so when none does. It narrows the view
     only, and keeps its text from tile to tile.
   - **The list scrolls inside its own rows**; the heading stays.
   - **Build a Road** (Ben, 2026-11-25: "For tiles with no roads, let's add a 'Build a Road' button
     that opens the construction menu on roads"): on the player's own land where no road meets the
     tile, a full-width press under the heading opens the construction ledger **scrolled to the
     bottom**, its Road fold open. A road is laid outward from a tile that carries one
     (`../economy/LOGISTICS.md`), so the press lays nothing itself: it takes the player to where
     roads are built.
   - **Found market** (BL-1841 (markets found and close); `../economy/MARKETS.md` § Markets are
     founded and closed): on a tile carrying a population centre, a press at the right of the
     heading, beside the ledger glyph, founds a market centred on it (`found_market`). Its costs stand
     on its hover card alone, so the rows keep the height (Ben, 2026-12-28). It is never hidden on such a tile: an Outpost, foreign or
     occupied ground, a centre already holding a market, or short materials dim it, and its hover
     card names the refusal, then each material against what the nation holds, a short one in the loss
     colour.
   - **No row** says why in the placement rules' own words: the tile's shared gate where one
     refused every building (not your nation's ground, a site already under way, no road reaches
     it, the province full, out of logistics reach), else the first building's refusal.
   - History and Supply, the two disabled cells of the retired grid, had no surface; they leave
     with it. **While a building is expanded, the column holds that building's action grid**
     (§ The building element's layout).
   **Every press carries a hover tooltip, enabled or not** (Ben, 2026-11-09): an enabled one
   says what it does; a disabled one says why it is disabled. The same holds on the building and
   unit grids.

**What retired, and why** (Ben, 2026-10-13):

- **The Resources section** (a per-deposit chart of this tile's yield against the top decile)
  and **the Terrain section** (habitability and hazard against the body average). Neither
  changed what the player does next, and both are reachable elsewhere — the hover card reads
  terrain and habitability, and the lenses read the field. The Resources charts were the
  only door to the resource history drill (BL-196), which retired with them (Ben, 2026-10-14).
- **"What it fetches here"** — the market and per-good price rows under Production. **This
  REVERSES the 2026-10-08 ruling** (the sprint 51 visibility pass) that added them as the
  initial-market-conditions read; newest-dated wins. The reading itself survives in the Market
  ledger.
- **The six-section nav** (Production → Buildings → Deposits → Resources → Population →
  Terrain). With two sections retired and Buildings, Deposits and Population merged into one
  province card, each side holds one page, and a pager over one page is chrome with nothing to
  page.

### A water tile is selectable, and its selection answers ownership (Ben, 2026-09-06)

**Water tiles are selectable.** Clicking water resolved to nothing at all until 2026-09-06 — the
Selection panel did not update, which was defensible while water was a wall and indefensible once
it became territory. A water tile selects exactly as a land tile does, through the same
`focus_on_entity` path and into the same three-column band.

**The reason it must be selectable is that it is the ONLY surface that can answer the water
model's central claim.** Coastal water and lakes carry an owner, derived from the shore that
claims them; open ocean structurally does not (`docs/generation/PROVINCES.md` § Who owns water).
That is the load-bearing shape of the model, and it was invisible on every surface the game
had — the hover card reported terrain and habitability and said nothing about title, and no lens
colours ground by owning nation. A claim nobody can look at is one that can only be trusted, which
is not the standard this project holds a generated world to.

**What the band presents for water**, against the land layout above:

| Column | Water tile |
|---|---|
| Left — hex neighbourhood | Unchanged. The ring reads a shoreline usefully; it is where the coast/ocean boundary is legible at all |
| Centre — facts | **Owner** and **domain** are the headline pair — the nation holding it, or *unowned* stated **positively** for open ocean rather than left blank. Then the province, habitability, and any deposit the water carries (shelf oil), each with its richness band |
| Right — actions | **Construct** is live only for a **port**, and for an **Oil Platform** on owned shelf oil once the nation holds Offshore Drilling and owns a port within 6 water tiles (`../economy/PRODUCTION.md`); everything else is disabled, as on ground that refuses the type |

**Unowned must READ as a fact, not as missing data.** An empty owner row and an owner row saying
"unowned" are the same pixels' worth of effort and opposite in meaning: the first looks like the
panel failed, the second is the design. Open ocean is unowned *structurally* — it is the assertion,
not the absence of one.

**What is deliberately not here.** The centre column does not gain a workforce or resource page
for water — water has no settlement. A deposit is the one exception: shelf sea can carry oil, and
the column lists it, because the tile is where a player decides whether to drill it. And selecting water does not
substitute for a territory lens: the panel answers *who holds this tile*, one tile at a time,
where a lens would answer *who holds this region* at a glance. The lens stays unbuilt and
unpromised.

### Multi-building tiles

A tile can carry a heterogeneous set — several extraction stacks against different deposits,
several processors, plus infrastructure (only extraction carries a capacity rule). Three
consequences (settled 2026-08-11; the drill and click model re-ruled Ben, 2026-10-13):

- **Grouped by stack, not a flat list.** `placement_rules::stack_members` groups a tile's
  buildings by `(type, target)`; the tile card's building grid and the management surface
  (`draw_selected_section`, `src/ui/construction_panel.cpp`) both read that grouping, one
  button or row per stack.
- **A canvas press selects the tile, and the tile opens on its building grid** (Ben,
  2026-10-13, round 2: *"default tile selection to the list of buildings rather than any
  individual building"*). This REVERSES the 2026-07-22 rule that a press on a single-building
  hex lands on the installation: the grid is one press from any building on it, and a hex
  that opened on a building hid that it was a tile with a province at all.
- **Selecting a building IS selecting its tile, with that building expanded.** There is no
  separate building element. The routes that select a building — a press on its button in the
  grid, the repeat-click cycle's Building rung, a ledger row — set `selected_entity` to the
  building, and the band draws the **host tile's** card with that building's stack expanded in
  the tile column. An unlabelled **‹** back control on the expanded card selects the tile again
  and returns to the grid.
- **On the canvas: one structure, no marker.** A built tile draws no glyph and no count badge; it
  stands one structure, its leading building's, or its town alone
  (RENDERING.md § Installations). The count is read on the stack's button in the tile card.

### The tile construction ledger

**Construct Buildings** opens the **tile construction ledger** (BL-162, tile construction
panel; `draw_construction_ledger`): a fold-out-column list of every building type placeable
on the selected tile, folded by family (Extraction / Processing / Military Equipment / Infrastructure / Military —
Ben rejected a profit-ranked flat list) — each row its type glyph (`icons::building`), full
cost (budget + materials), a reason-coded validity read (e.g. *"A port must sit on the
coast"*), an **expected-profit** bar (`quote_site`, `ledgers/construction.md` § What the quote asks, one ceiling shared across
the list so the bars compare directly), and a **Build** action that enqueues the construction
on the tile (the `construction.pending_tile` seam `app::render` executes). A processing row
stands for its product building, showing the best-expected-profit method (PRODUCTION.md § One
building per product); on a tile that already stands the product, the row quotes the stack's own
method, the one a new building there runs. This is the deliberate choice that **building on one tile is a
targeted action reached through the tile Selection element**, not a reserved menu — the
nav-rail construction surface stays a broad overview (`docs/ui/MENU.md`). The equivalent
placement-mode canvas click enqueues the same request.

**Two folds were re-cut (Ben, 2026-11-05).** The **Power Plant** sits in **Infrastructure**. A **Road**
fold holds **Track, Road, Highway and Railroad**, with smaller glyphs than the building rows, in the
same grid and at the same row height. **Railroad** is the rail track row, in Ben's word: *Track* is the
first road tier, and the two share the fold. The **Railway Station** stays in Infrastructure. The door
and the finder read one mapping (`construction_fold_of`), so they cannot file a building twice.
**Schooling** and **University** sit in Infrastructure (Ben, 2026-11-07: both are offered, and their stratum
gate refuses a tile with its reason, as any row does). **Military Equipment** is cut from Processing (Ben,
2026-11-25: "A lot of the buildings in processing can be put into the header 'Military Equipment'"): the
seven Arms Works that make the kit goods (Small Arms, Armoured Vehicle, Artillery, Guided Weapons, Drone,
Airframe and Hull Works) and the **Ordnance Works**, which makes every unit's ammunition. Processing keeps
the goods an economy runs on, the Spacecraft Assembly Plant and Propellant Plant among them.

Placeability is gated by `placement_rules::can_place`, and a type's cost is **budget *and*
materials** (e.g. `100 cr · 20 Steel`, from the registry `build_cost` + `resource_build_cost`).
Affordability is gated on both: the player nation's treasury *and* its material pool on
that body (`corp_body_pools`) — `construct_building` returns `insufficient_materials` when the
resources are absent, so the requirement is surfaced up front rather than only on a failed
click.

**Rejection is reason-coded, not silent** — for a row the ledger actually shows. A DIFFERENT
class of refusal never becomes a row at all: `construction_result::era_locked` and (since
BL-593) `tech_locked` are filtered out of the candidate list before it renders, on one repeated
argument stated in the filter's own code comment — *"the door not showing what the gate would
refuse."* The two lock kinds resolve differently (never available in this campaign at all /
held by the owning nation through research, PRODUCTION.md § Chain depth) but share the same
door-side treatment: not a reason string, an absent row. The tech clause removes a recipe only
where a node unlocks it and the owning nation does not hold that node. Filtered was the ruled choice over

shown-and-locked (Ben, 2026-08-24) — extending the existing era precedent rather than adding a
new lock-reason string and UI affordance.

**Chain depth locks nothing** (Ben, 2026-08-29). The door once carried a third clause erasing a
recipe deeper than the owner had reached, and the Method Switch row once greyed itself with *"Your
industry cannot make what this needs yet."* Neither exists: tech is the only method lock, so the
Switch control is disabled by its cooldown alone.

`placement_rules::can_place[_in_world]` return a `placement_result` — a `placement_reason`
enum plus human string, implicitly convertible to `bool` — so an invalid type that DOES survive
the filter shows *why* (`Cannot build on water`, `No extractable deposit here`, `A port must
sit on the coast`, …). The same reason string follows the cursor as a **"why not here"** label
under the armed placement ghost on the Planetary canvas, and the placement-suitability surface
(LENSES.md § Placement-suitability surface) reads the same `placement_rules` seam. One
vocabulary, three surfaces — for the buildings the door was willing to name at all.

**Placement-time coexistence with the Construction panel.** These readouts are read *while a
build is armed* — exactly when the Construction panel is open. The Selection element occupies
the bottom band and the Construction panel keeps its fold-out column, so both stay visible at
the placement moment; the reason string is never folded into the Construction panel, which
would rescue only the reason line.

### The building element's layout

A building is **not a layout of its own** (Ben, 2026-10-13): it is the tile card with one
stack **expanded in place** (§ Multi-building tiles). Player-owned and rival buildings alike.
The preview and the province card do not move; two columns change.

**Two columns and a slim action rail (Ben, 2026-12-08).** The building card took one narrow
column while the action grid beside it stood half empty — three of its six cells reserved. So a
selected building's action grid shrinks to a **slim rail** (item 2) and the card takes the width
it frees, laid out as **two columns**, each answering one question:

- **Production — what does it make, and is it running?** The narrower column: the header row,
  the production method (a dropdown on the player's processing building), the status line, the
  recipe rows, and the workforce row set a little below them.
- **Money — does it pay?** A table, and every figure in it the **whole stack's**: the total
  across the buildings of the selected building's product on its tile, never the tile's other
  products (one building's reading understated a stack). **Net / building** (the net shared
  across the stack) over **Net** (the stack's net per month), both coloured by sign; then **one
  row per good**, each output and then each input: its glyph and name, the month's quantity,
  the unit price at the market its tile clears in (an input its shelf holds none of is marked
  as imported at the ceiling price) and the total, an input's negative; then **wages,
  maintenance and haul**. A good row's hover is **that good's row of the Market ledger's Goods
  table** (the shelf bar, price, body average, against base, supply, demand, the two-year
  line, and the shelf figure beneath; `ledgers/market.md` § 2), and a press on it
  opens the Market ledger there, aimed at that market and good — a toggle, as every door is.
  No net-over-time chart (it was a placeholder curve, NR-249).

**An Upgrade press stands beside the building's name (Ben, 2026-12-28).** It shows on the player's own
finished building that has a next tier (`../economy/PRODUCTION.md` § Upgrades are buildings), and orders
that tier here by the Build door's own path, the building traded in. Its hover gives the new building,
what is left to pay and the goods; where the order would be refused the press is greyed and the hover says
why (the technology it needs, the money, an upgrade already ordered). A building with several next tiers
opens a short list. In a stack the oldest is traded in.

**The table scrolls, never the card (Ben, 2026-12-15).** When it has more rows than the card has
height, the table scrolls within its own column, under its fixed column heads and the two Net
rows; the production column, the province card and the action rail stand still.

There is no Route column (Ben, 2026-12-08): the route to the market centre rides on the Haul
row's hover, below.

**The Haul row's hover explains the bill (Ben, 2026-12-08: "formula and route only").** It gives
the bill's formula, `quantity × haul weight × (loading + rate × effective distance × transport
factor)` (`../economy/LOGISTICS.md` § Logistic Points), with this building's own terms filled
in — the loading, the rate, the effective distance and the weakest link's factor — then the
route in one line. It lists no per-good cargo. The figure is per month, as every money figure on
the card is.

The columns below keep their content; only their place on the card moves. A rival's card stays
the header, owner name and the `private` row, in the first column alone.

1. **The tile column becomes the building's card** — one card, no pager, laid out to the
   card's height with no scrollbar (Ben, 2026-10-13, round 2). In its two columns:
   - **The header row** — an unlabelled **‹** back control, the building name, and the
     **number of buildings** in the stack (*Steel Mill ×3*).
   - **The production method** — the stack's active recipe by name (an extraction site names
     the good it extracts), then the status line: the **running state with its reason**
     (*Running*; *Idle — input short: Steel, none on the shelf*), or the construction
     rate and ETA while it is still building — never a bare "Operating.". A powered building lists
     **Power** among its recipe's input rows (Ben, 2026-12-11; `../economy/PRODUCTION.md` § Power is
     an input): there is no separate Unpowered line.
   - **The profit row** — the Money column, every figure the whole stack's total:
     **Net / building** over **Net** (the stack's net profit per month), coloured by sign,
     then one row per output and input good (quantity, price, total), then wages,
     maintenance and haul (NR-248's split, drawn rather than hovered).
     **Maintenance goods are goods rows (Ben, 2026-12-15).** Directly under the Maintenance row,
     which is the credit half, stands one row per good the building buys to stay in repair
     (timber, stone; a Port's or Marketplace's coal), with its quantity, price and total as any
     good's (`../economy/FINANCE.md` § Upkeep is credits AND goods). Net counts them. A quantity
     under one unit shows two decimals, so a small draw never reads as 0.0.
     **The column shows next month (Ben, 2026-12-10).** Every figure is a forecast: the Build
     door's quote asked for each running building of the stack (`quote_site` with the building
     as `running`: its real staffing, supply and condition, its own last month taken out of
     the market), summed. Each good row is the recipe at the quoted run, at the price the
     quote set. The forecast is asked once per economy month and held until the next.
     **A site still under construction is not in it (Ben, 2026-12-22):** it neither sells nor buys in
     that month's market, and Net / building is shared across the standing buildings alone. The
     Build door's own quote does count it, because a new plant opens into the market it leaves.
     **Last month's actuals are in the hovers**: the Net hover gives the whole breakdown, each
     good, wage, maintenance and haul row its own figure. A building that will not run next
     month (mothballed, still building) forecasts its upkeep alone. Before any forecast exists
     the column falls back to last month and says so.
     The net-over-time line chart is retired (Ben, 2026-12-08). The column chart of
     revenue against stacked expenses and the Inputs bar chart are retired: one number says
     what the column pair said, in a fraction of the height.
   - **The recipe (Ben, 2026-11-05)** — the recipe the building runs, as rows: its **inputs and
     outputs**, each input flagged when it is short. Owner only, under the recipe-disclosure rule
     above. The figures are **per month**. The economy report names **one** input, the one that
     held the run, so that flag is a report and every other per-good figure is a mirror of the
     recipe at the building's staffing, and the surface says so: the column reads *Est./mo*, an
     input short by the shelf carries an amber mark whose hover says *by estimate*, and the
     reported one a red mark whose hover cites the report. An output's figure is the report's
     total split by the recipe. An extraction site has no recipe and shows one output row: its target, the one good it mines (PRODUCTION.md § A site mines its target), at the report's figure.
     **No month read is not zero.** Until a building has a report row, as after a load, the
     heading says *no month yet* and an output reads a dash. Where the sim would run no batch (mothballed, standing idle, a retired recipe, no market, no staff, unsupplied, no labour reached it) an input reads a dash and no shortage, and its hover says why. Power comes off the grid, so its row
     shows no shelf figure and no estimated flag.
   - **The workforce row** — the building's workforce target as a **read-only bar** with the
     percentage of full employment to its right (0–100 %, the internal target ÷ 2). The game sets it, one 25 % step a month toward the
     most profitable level (`../economy/PRODUCTION.md` § Workforce target and the auto-solver);
     the slider and the Auto control are retired (Ben, 2026-10-13). The bar is what the building
     asks for; where fewer workers came last month, a line under it gives the share that did, so a
     building marked *no labour* never shows only a full bar (Ben, 2026-12-22).

   **Every card shows its method and status line, always** — before the first month, and for
   a building with no recipe. A building with no recipe names what it does instead (a Port: the
   trade points it makes; a depot: the haul it discounts; a Research Institute or
   University: the research points it makes a month, Ben, 2026-12-24). The profit and workforce rows are drawn
   for the player's own completed building; **a fresh campaign opens with them filled**, from the
   settle's months (`STARTUP.md` § Handoff, Ben 2026-10-13: *"the first few ticks in
   generation … pass their data to the live game"*). A building with no output still has costs:
   its profit row reads its net (negative) and expenses. A building still under construction
   shows the header, method and status. A **rival's** card
   is the header, owner name and an explicit `private` row for production (DISCOVERY.md, the
   competitor-visibility rule) — it short-circuits rather than testing each guard against data
   it must not show.

   The card **names** the building's method as text and holds no method control: a method is a
   building of its own (Ben, 2026-12-17; `../economy/PRODUCTION.md` § A method is a building),
   chosen when it is built, and a better one is a row of the build list
   (`ledgers/construction.md` § A method is a row of its own). A deeper mine's inputs join the
   Money column's rows. The method dropdown the card carried from 2026-12-08 is retired with the
   switch. The workforce slider the card briefly carried (2026-10-13, round 2) stays retired with
   player workforce control.

2. **The action grid retargets to the building as a slim rail** (Ben, 2026-12-08) — one column
   of three cells, holding the three building-level actions, in place of the 2×3 grid that took
   the tile's third column (its Build-here list) while a building was expanded. The reserved
   cells that grid carried are dropped, not drawn; the card takes the rest of the column. This is the element's designated place to ACT; the cards are
   where it presents. The back control (or any selection elsewhere) returns the grid to the
   tile's actions.
   - **Mothball** (`glyph_mothball`, a box with a line through it) — flips `decommissioned`
     (reversible — no output, no wages while closed) and invalidates the logistics anchor
     cache. A **toggle button** per the standing Toggle rule — its own active state
     (`decommissioned`) is what re-clicking undoes; the tooltip reads "Mothball..." /
     "Un-mothball..." by state.
   - **Dismantle** (`glyph_dismantle`, a simple X) — permanent, asks once via a confirm popup,
     then defers through `ui_state::construction.pending_demolish` for `app::render` to execute
     (`demolish_building`) — erasing mid-draw would dangle the `building_component&` the grid
     is reading.
   - **Open in ledger** (`glyph_roster`, a panel outline with one row picked out), the rail's third cell —
     opens the Construction ledger's **Buildings** view **aimed** at this building: its type
     group expanded and the building selected, so the levers that left the centre are on screen
     in one press. It exists because the lever move would otherwise leave a building selected on
     the MAP with no route to its own controls at all. It is a **door, not a toggle** — its
     active state is not visible on the card, so a second press must not close what it opened —
     and it takes its own glyph rather than sharing a silhouette with the lit controls inches
     away (BL-174).
   Mothball and Dismantle are both disabled with "Competitor building - intel only" for a
   rival. **Open in ledger is ABSENT on a rival's card**, not merely disabled: the Buildings view
   is the player's estate, so a rival building has no row for the button to aim at. Its cell
   falls back to `glyph_reserved`, so the rail keeps its three cells and nothing reflows.

### The Launchpad's card

The player's own Launchpad is the building card with its left column given to the pad, and wider
than another building's. Its money table has a row for each good its boost method buys and for the
rockets it buys, forecast for next month like any input, with last month's in the hover (Ben, 2026-12-24).
The rockets row is always there; at none, its hover says why: a full pad, an empty shelf, or a treasury
that cannot pay (Ben, 2026-12-25).
The status and the workforce share the first line; then:

- **Rockets** held of what the pad stores, the most it buys a month (Ben, 2026-12-28), and the **Rocket trade** door, which opens the Market
  ledger on its Rockets tab (`ledgers/market.md` § 2c) and closes it again;
- **Boost** held of its cap, and the most it makes a month (Ben, 2026-12-28);
- **what it paid for goods last month** (Ben, 2026-12-24), its hover listing them; when it bought none,
  the hover names what its market has none of;
- **Rockets landing here** — **Round trip only** or **One way trip** (`../economy/TRADE.md` § The
  receiving pad's setting). The lit one holds; pressing a lit *One way trip* undoes it, back to the
  resting setting. Each hover says what happens to the rocket and what boost its launch spends;
- **the boost method**, a list: each method's goods for one boost and their price at this market, and
  its most boost a month. One whose technology is not held is shut and names it
  (`../economy/SPACE_ASSETS.md` § Boost).

A rival's Launchpad shows none of it.

### The unit element's layout

A selected **Unit** (`selection_kind::unit`) takes the **same 3-column band shape** as the
building/tile elements (`draw_unit_selection_body`, `src/ui/selection_panel.cpp`) — the
card's shape is built ahead of units carrying much in the live economy (Ben's direction).

1. **Left month — the class's portrait**: the designer's authored image of the land class the
   unit fights as (`assets/units/<class>.png`, `unit_art.hpp`), scaled with its aspect kept; the
   humanoid placeholder glyph (`glyph_soldier`) where a class has no image.
2. **Centre half — the unit's type and owner over its stat grid** (`ledgers/military.md` § The
   stat grid; `stat_grid.hpp`, the one grid the designer also draws): the roster type's name
   (`unit_roster_display_name`; on the player's own unit, the designer's door), the land class it
   fights as and the owner; then the four bands of numbers; then a line each for what the grid
   does not hold — an older design, a refit in progress, the front it holds, a supply shortfall.
3. **Right month — a 2×3 action grid**: **Defend province** (Ben, 2026-11-09: a toggle, lit
   while the unit defends the province it stands in; `../military/MILITARY.md` § Defend province),
   **March**, **Halt**, **Disband**, **Refit** and **Assign to front** (§ The front element),
   matching the tile/building cards' pattern. Going to a unit is the unit group's and stack's
   **go to** press; it centres the canvas on the unit's own tile (`focus_on_entity`).

**The stat grid takes the centre (Ben, 2026-10-29).** Every stat the unit fights with is in one
grid, so the card has no pages: the Strength and Roster pages that held them fold into it. A
rival's unit shows design stats only once seen, internals never.

A unit standing with others of its owner on its tile carries a **`< Group (N)`** press in the
card's header, left of 'go to', which returns the band to that group (§ The unit group element).

### The ship element

A ship owns its whole card, as a wing does. `ledgers/military.md` § Ships on the map owns what it holds and
how a ship is ordered from the canvas.

### The unit group element

A canvas counter draws **every unit of one owner on one tile** (ICONS.md § Unit; MILITARY.md
§ Land — on the canvas). **A press on a counter of several units opens their group, not one
unit's card** (Ben, 2026-10-27: *"We will need to add a unit group selection panel for when
multiple stacked units are selected."*). A counter of one unit opens that unit's card directly.

The group is **not a selection kind of its own**. `selected_entity` holds one unit of the group
(the counter's lowest-id unit, its click target), and `ui_state::selection_unit_group` says the
band shows the group that unit stands in. The group itself is derived every frame from that unit
— same owner, same tile, ascending id, empty units skipped, exactly the canvas's grouping — so it
cannot go stale. The canvas sets the flag on a press on a counter (and on the repeat-click cycle's
unit rung); any selection made elsewhere clears it.

1. **Header** — the owner, `N units`, and the tile's grid position; 'go to' on the right. A group
   of the player's own units carries **Assign to front** left of 'go to', assigning every unit of
   the group in one press (§ The front element).
2. **A narrow left column** — the counter itself, drawn large: band, count, and the summed bars.
3. **The group's stat grid** (`ledgers/military.md` § The stat grid) — the unit card's grid, each
   cell the group's mean with its lowest-to-highest range in smaller type beneath (Ben,
   2026-10-30).
4. **The rest — one row per unit**: roster type, the land class it fights as, men over
   establishment, an HP bar and a readiness bar in the counter's colours, and morale.
   **A row is the door to that unit's card** (DRILL_THROUGH.md), whose `< Group (N)` press
   comes back.

A rival's rows name each unit, its class and its men, and **nothing of its condition** until the
unit is seen — beside one of the player's units, in a battle with them, or revealed by recon (Ben,
2026-11-27; `ledgers/military.md` § The stat grid). A seen row reads its establishment, HP,
readiness and morale as the player's own do.

A counter stands below its hex centre and can overhang the hex beneath. A press on it takes the
counter, never a repeat-click step on the ground under the pointer.

### The dragged group (Ben, 2026-11-05)

**Dragging over units selects them as a group.** A left drag on the canvas draws a box, and every own
unit inside it joins the group, across tiles. **Shift adds** to the group. Right-click orders and
front assignment apply to every unit in it. Own units only: a rival's units are not gathered.

**Form group (Ben, 2026-11-22).** A stack or dragged group of two or more of the player's units
carries **Form group** in its header. It puts every unit shown into a new army group
(`../military/MILITARY.md` § Army groups), and the band then shows that group's card.

### The army group element (Ben, 2026-11-22)

**An army group's card is the unit group element's, named and lasting.** It opens from a Groups row
of the Military ledger (`ledgers/military.md` § Groups) or a press on its pin. As the dragged group,
`selected_entity` holds its lowest-id unit and `selected_units` its units, so right-click orders,
Assign to front and Defend reach every unit; `ui_state::selection_army_group` names the group. The
members are derived from the world each frame, so a fallen unit drops off the card.

1. **Header** — the group's name (*1st Army*), `N units · K tiles`, then **Merge**, **Split off**,
   Assign to front, Defend and 'go to'. The pin's width is reserved at the header's end first.
2. **The counter column and the group's stat grid**, as the unit group element's.
3. **One row per unit**, as there, each with a **tick box** at its start. A row's name is still
   the door to that unit's card.

- **Merge** opens a list of the player's other groups. Picking one moves its units into this
  group; the other ends.
- **Split off** is enabled with at least one row ticked and at least one left unticked. It moves
  the ticked units into a new group, and the band shows the new group.
- A unit's card names its group, if it has one, and that line is a press back to the group's card.

### Right-click orders

**With the player's own unit or group selected, a right-click on a tile is an order** (Ben,
2026-10-27; `../military/MILITARY.md` § Marching — every march goes to a tile, one nation per tile).
The subject is what the band shows: the unit's card orders that unit, the unit group element orders
every unit of the group, one command each in ascending id.

| Right-clicked tile | Order |
|---|---|
| Land, empty or holding the player's own units | **Move** — `march_unit` to the tile. |
| Another nation's stack, toward which the player is hostile | **Attack** — the same march onto that tile; contact opens the battle (MILITARY.md § Battles). There is no attack verb. |
| Another nation's stack, toward which the player is not hostile | **Declare and attack** — the Diplomacy ledger's **declaration** opens (`ledgers/diplomacy.md` § The declaration) against that nation, with the attacked province already chosen as a goal. **Declare** there sends `declare_war` with the chosen goals (or `answer_war`, when that nation declared on the player and the player has not answered), then the march. |
| The units' own water, when every unit of the selection is in the surf of a landing | **Back aboard** — `march_unit` onto that tile: the units break off, free, and go back aboard (MILITARY.md § Sea, landings). |
| Water, or the tile the units already stand on | Nothing. |

**A unit assigned to a front is unassigned and obeys**: `assign_front` with a null tile goes first,
then the march (§ The front element). A right-click with nothing of the player's selected does
nothing; nor does one while placement mode, an armed road, an armed March pick or a chosen site-finder
building owns the canvas.

**The hover says which before the press.** While the order would apply, the hovered hex is outlined
in the order's colour — green for a move (`palette::order_move`, the March pick's green), red with
the battle glyph for an attack, orange for a declare — and a line at the cursor names it:
*Right-click: move*, *Right-click: break off, back aboard* (green), *Right-click: attack ‹nation›*, *Right-click: declare hostility and attack
‹nation›*. The preview and the press read one resolver, so they cannot disagree.

**One status line reports the stack**: *3 marching*, *2 marching, 1 refused*, *2 attacking*. A
refusal is the verb's own (`march_unit`'s preconditions) and mutates nothing for that unit.

The declaration closes on **Cancel** or **Escape** and sends nothing; while it is open a click on
one of the target's provinces toggles it as a goal. It earns the second press because a war is a
stance every other surface reads and carries a price with every other nation, not just a position —
the player sees the goals, the justifications and the price before anything is sent.

The unit card's **March** cell remains the two-step route: the press arms the pick, the next
left-click on a land tile names the destination, with the same green outline.

### The convoy element (Ben, 2026-11-05)

**Convoys are drawn on the map as they move, and a press selects one** — under the Trade Flow and
Supply lenses, the only two the markers draw under (Ben, 2026-11-22; LENSES.md § Trade-flow lens,
"Convoys draw under it"); there the marker's press comes before the lens's. The Selection band then shows
that convoy: its cargo, owner, route and arrival. A convoy is not an entity and its id is what the
selection holds. What the player may see of another nation's convoy follows the visibility rules
(`DISCOVERY.md`).

**The marker's scale and count (Ben, 2026-11-09).** A convoy marker is a zoomed size: it grows with
the map, at a quarter of the hex radius, with a floor so it stays legible zoomed out. **One
rectangle holds the convoy glyph and the count of convoys on the tile** (Ben, 2026-11-09: *"make
them larger so they cover the convoy icon as well"*), a lone convoy's reading **1** (Ben,
2026-11-10: *"render lone convoys the same as stacks"*), sized from the glyph and its own number
and scaling with the marker. The press answers on the whole rectangle.

**The marker never jumps (Ben, 2026-11-10: *"the box tracks the furthest back convoy in that tile,
so when a convoy merges or splits the box jumps"*).** A shared marker is drawn at one ANCHOR
convoy: the selected one; else the one it was drawn at while that one stays on the tile; else the
player's own before a rival's, so a shared marker wears the player's colour; then the most advanced
along its lane, the lowest id on a tie. When the anchor changes, or a convoy joins
or leaves, the marker slides to its new point over a few frames rather than snapping, and a
convoy leaving a shared marker sets out from where the marker was drawn.

### The station element (Ben, 2026-12-02)

**A station is managed from the Selection element, not from the Space ledger** (Ben, 2026-12-02:
*"move satellite management to the selection element"*). BL-1792 (station selection element) owns
it. The Space ledger's Stations view is an inventory whose rows select a station here
(`ledgers/space.md`).

**The element takes the band's height in three columns** (Ben, 2026-12-02, NR-1281):

1. **Left — templates over the grid.** The template row (name field, Save layout, each saved
   template's Apply and Delete) sits top left; the station's grid fills the column below it, each
   slot sized to fit the column, not drawn to scale.
2. **Centre — the budgets.** Power, crew room, life support and crew as supply against demand, each a
   tile of its glyph, its figures and a bar of the share used (Ben, 2026-12-28; `ICONS.md` § 2c), the
   node, the upkeep, and Upgrade with its quote.
3. **Right — the module list.** Every module research has unlocked, one row each with its power, crew
   and life support, and its boost and credit quote.

- **Each module's slot shows its kind's glyph** (Ben, 2026-12-28), and the module list's figure columns
  are headed by glyphs, named on hover.
- **The grid is drawn as it is**: 5 × 3 at first, the core in the centre slot, every other slot
  empty or holding a module. **Edge slots are marked**; a Dock or Shipyard offered for an inner slot
  is greyed with the reason. An enclosed edge module shows *idle — needs an edge slot*. **A module
  on its way carries a countdown** (Ben, 2026-12-06): a module in transit, or refitting, reads the
  days until it works along the foot of its slot (*42 d*, *<1 d* on its last day), and its hover
  says *Works in 42 days*. In transit it works once it and the core are both in place.
- **The module list** holds every module research has unlocked, each with its power, crew and life
  support. Choosing one for an empty slot quotes and launches it; a filled slot offers remove or
  move.
- **The budgets** — power, crew room, life support, crew — read as supply against demand; a module
  stopped by a shortfall is marked so.
- **Templates** save the current layout under a name, or apply a saved one, queuing a launch per
  unfilled slot with its total quoted first. **Upgrade** grows the grid when research allows,
  quoted like any launch.

**A rival's station or satellite opens an incognito version** (Ben, 2026-12-02; BL-1793 (rival
station incognito)). It is the same frame with the levers gone: owner, class, node and the visible
module outlines only. Crew, stock and output are never shown.

**The station stands in 3D in the locator** (Ben, 2026-12-03: *"We aren't using the bottom left
map space, perhaps we could use this space for a 3D render of the space station?"*; BL-1810
(station 3D render)). A station has no one tile, so the bottom-left tile (`LAYOUT.md` § The
locator) draws the selected station as a small model instead of ground: its grid as low-poly
models on their slots — the core an octagonal tower in the centre slot, its top in the owner's
colour, a mast above; each fitted module its kind's own model; an empty slot a faint plate —
struts joining neighbouring blocks, and a solar wing of panel cells off each end of the core's row. It is seen from above at an angle and
**turns slowly**, once a minute, flat-shaded under one light, the nearer faces covering the
farther. A **rival's** station draws the same model with its modules as plain outlined blocks of
one height — the module outlines the incognito element already shows, and nothing more. It is a
view: it takes no input, and the grid in the element's left column stays where a slot is pressed.

**Each module kind has a model of its own** (Ben, 2026-12-03: *"We also need to improve the art on
the 3D space station, with specific models for each module."*; BL-1826 (station module models)).
Each is hull metal with one **accent** in its kind's colour (`presentation.hpp`), the part that
names it at a glance:

| Kind | Model |
|---|---|
| Research | A lab block under a stepped violet dome. |
| Defence | An armoured plinth, a red turret and its barrel. |
| Power | A reactor stack, amber-capped, between two radiator fins. |
| Dock | A berth tube out to space, a cyan port ring at its mouth. |
| Habitation | A drum on its side with a lit window band round its middle. |
| Life support | A low plant deck with two green tanks. |
| Fuel depot | Three tall tanks, each with an orange band. |
| Shipyard | An open yellow gantry — four posts and a top frame — a keel inside. |
| Microgravity factory | Stepped works and a stack. |
| Observatory | A pier under a flared white telescope tube. |
| Comms relay | A mast topped by a wide white dish. |
| Cargo hold | Stacked brown containers. |
| Market | A square hall under a teal pyramid canopy. |

A dock's port and a shipyard's bay face **outward**, toward the grid's nearer long edge, since both
sit on the edge. A rival's station keeps the plain outlined blocks: a module's kind is not shown.

### The space-unit element

A press on a fleet mark (`../military/SPACE_FLEETS.md`: one nation's units at one node) selects its
**lead unit**, the lowest id. A fleet of more than one opens the fleet card, below; a press on one of
its rows selects that unit instead and opens **that ship's own card**. The hover card stays the shared
space-unit summary.

**The ship stands in 3D in the locator** (Ben, 2026-12-03: *"we should also render ships in 3D when
very close, or when selected in the bottom left panel"*; BL-1825 (ship 3D models)), as a station does:
a ship has no one tile, so the bottom-left tile draws its **hull's model** (RENDERING.md § The space
rungs in 3D), turning slowly, once a minute. A fleet draws its first three ships, ascending id, in a
small formation, the lead at the head; a ship's own card, opened from a fleet row, draws that one
ship. A rival's ship draws the same: its hull is already on its mark. It is a view and takes no input.

**The fleet card is the army group element's frame with an orders column** (Ben, 2026-12-02,
NR-1282; BL-1794 (fleet selection element)). § The army group element is its model:

1. **Header** — the lead unit's hull and the fleet's owner, `N ships`, the node or the transit, then
   'go to'. A space fleet is one owner's units at one node, not a stored group, so it has no Merge
   or Split off: ships at a node are one fleet, and moving the ticked ships splits them off.
2. **The counter column and the fleet's stat grid** — the fleet mark drawn large, then each stat as
   the fleet's mean with its range beneath.
3. **One row per ship**, each with a tick box, its hull, its Δv budget as a bar against a full tank,
   its propellant, hull points and cargo. A row's name is the door to that ship's card.
4. **The orders column** on the right — Move, Dock or Undock, Refuel, Bombard. An order applies to the ticked ships, or to the whole fleet when
   none is ticked.

**A single ship's card takes the same frame** (Ben, 2026-12-03, BL-1811 (ship card like fleet)), so
a ship reads like the fleet it came from. A ship opened from its fleet's row, or a fleet of one:

1. **Header** — its hull, its owner, the node and its state (idle in orbit, docked) or the
   transit, then 'go to'; a ship opened from a fleet carries **'< Fleet'** back to it.
2. **The counter column and its stat grid** — its mark drawn large, then its own figures.
3. **Its row** — the fleet card's columns for its one ship, with no tick box: it is the only ship
   the orders take. Beneath it, **what it is fitted with**: one line a slot, the module and the kit a
   raise buys for it, so an armament names its ordnance; and a standing bombard order.
4. **The orders column** on the right, on that ship alone.

For the player's own unit, not in transit, the card carries its **orders**, the way a land unit's
right-click carries its march: a ship is ordered from where it is drawn, and the Space ledger is the
inventory, not the helm. The orders stand in a column beside the rows, so an armed list takes the
band's height rather than what the rows leave below it.

- **Move** is a toggle. Lit, it lists every node the unit can be sent to with the path's Δv and
  days, cheapest burn first, greyed where the budget cannot pay. Picking a row (a toggle again) shows **"Move costs Δv
  x of y"** against the budget before **Confirm move** sends it. With no ship ticked it sends every
  unit of the fleet, held to the weakest budget; ticked ships are held to the weakest of theirs.
- **Dock** berths it at the player's station at its node; **Undock** releases it.
- **Refuel** fills the tanks where SPACE_FLEETS.md § Thrust allows. It skips a ship whose tank is
  already full, and answers with one line for every ship it took: how many filled, refused and
  already full (Ben, 2026-12-03).
- **Bombard** is a toggle, open only to a unit with an orbital-missile armament in a low orbit. Lit,
  it lists the hostile ground below; a row sets the standing order. While an order stands the
  button stays lit, and pressing it lifts the order.

A refused order answers on the card's message line with the seam's reason.

### The front element

A **front** (`../military/MILITARY.md` § Fronts) is one contiguous span of a nation's border with
one neighbour, **derived** from the territory map and never stored. It has no entity id, so — like
the battle and the deposit — it is a **non-entity selection**: `ui_state::selected_front_nation`
and `selected_front_key` hold *(nation, key)*, where the key is the span's lowest tile id, the name
`fronts.hpp` gives a front. The channel is mutually exclusive with every other: the press that sets
it clears the rest, and every other press or selection clears it. A key that no longer names a
front of its nation — the border moved — clears itself in the Selection element, and the band
falls through to its resting card.

**On the canvas** the player nation's fronts draw as a line along every shared hex edge between a
span tile and the neighbour's ground, in the colour of the player's stance toward that neighbour
(hostile, neutral, friendly; `presentation.hpp`'s `front_*`), with the number of units assigned on
a small plate at the span's middle edge. Plain canvas only, as the border band is: under a lens
the lens owns the pointer. Hovering a line lights it and names the front at the cursor before the
press commits. **A press on the line selects the front.** A unit counter outranks it; the line
owns the corridor's first 0.09 r either side of the edge (3 px floor) and the border band's inset
rule keeps the rest, so the nation is still reached a little inside each side.

**The card** (`draw_front_selection`, `src/ui/selection_panel.cpp`):

1. **Header** — *Front*, the neighbour's name in the stance colour, the span's length in tiles
   and the stance (with the label's disambiguator where one neighbour has two fronts).
2. **Left — the assigned units**, one row each: roster type, the land class it fights as, men over
   establishment. **A row is the door to that unit's card** (DRILL_THROUGH.md).
3. **Right — the order**: **Hold** and **Push**, a toggle pair with the active order lit. Pressing
   an active Push returns the front to hold; an active Hold has nothing beneath it. **Push is
   disabled toward a neighbour the nation is not hostile to**, and the card says *Not hostile*
   beneath the pair. **Declared on and not yet answered, it says *War unanswered* instead and
   offers the free **Answer** (Ben, 2026-11-09; `../politics/RELATIONS.md` § 7)**: a defender has
   no hostility of its own until it answers. A push is never shown halted: each unit pushes only
   onto ground it would be fed on, and the *Pushing* line's hover says so (Ben, 2026-11-19;
   `../military/MILITARY.md` § Fronts). A press sends `set_front_order` through the player's seat.

**Assign to front** is on the unit card (the action grid's sixth cell) and on the header of a
group of the player's own units. It opens a menu of the units' own nation's fronts **on the body
the units stand on** — a land unit fights on its own body, and an assignment to a front on another
is refused (`../military/MILITARY.md` § Space) — each named by
neighbour and span — *Varneth — 14 tiles*, with *(north)*/*(south)*, *(west)*/*(east)* or
*(n of m)* where one neighbour has more than one — plus **Unassign**. The front every unit is
already on is checked, and picking it again unassigns (the toggle rule). A pick sends one
`assign_front` per unit. The unit card's cell wears the primed ring while the unit is assigned,
and its Strength page names the front.

### The province is a section, not a selection

**The province is reached through the tile element, not beside it** (Ben, 2026-08-24):

> *"Province selection element must be bundled into the tile selection element. By this I mean,
> we just use a longer accordion."*

A province is **not** a kind the Selection element can be. Selecting a tile *is* selecting its
province: the tile element's **Province card** carries the province readings — capacity, the
Built / Max / Resource table and population — resolved from the selected tile at the draw site.
The province card and the tile card sit side by side in **one** element because they are
answers about **one piece of ground** (the side-by-side split is Ben, 2026-10-13),
and splitting them across two elements made the player choose which grain to ask at before
knowing what they wanted to know.

**Two things this dissolves:**

- **The province's own Buildings page is gone.** It rolled up what already stands in the
  province, which is the same question the Buildings section's **Built** column answers, at a
  grain the player does not build at. Placement is tile-grain; the roll-up was reference, and
  reference lives in the ledgers.
- **The province's member-tile list is gone.** Its job was to *give the tile back* — to undo a
  selection that had taken the tile away. With the tile selected in the first place there is
  nothing to give back, and a list of tiles a single canvas click already reaches is a list
  worth no space.

**The consequence, stated rather than discovered.** After this, **no gesture selects a province
without also selecting a tile.** The province is still the render unit, and the march is
unaffected: a march goes to a tile (MILITARY.md § Marching), its destination travels in its own
field (`ui_state::pending_march_dest_tile`, deliberately kept distinct so that picking a
destination does not change what the Selection element shows), and the canvas resolves it from
the *hovered* tile, never from the selection.

| Field | Meaning |
|---|---|
| `ui_state::selected_province` | The province the **current selection stands in**, or `0` when the selection is not a tile. A **derived mirror**, not a selection channel. |
| `ui_state::hovered_province` | The province under the cursor, driving the hover outline. |
| `ui_state::province_sync_entity` | The `selected_entity` value the canvas last wrote. |

`selected_province` was a selection channel — mutually exclusive with `selected_entity`,
whichever was set last clearing the other — and is not one any more: **both are set together, or
neither is.** What it is still *for* is the canvas. The province outline traces the cell the
selected tile belongs to, which is the affordance that says *"the Deposits, Buildings and
Population sections you are reading are about this ground"*. It has exactly two writers, both on
the Planetary canvas: the click handler, and the reconciliation arm that catches a selection some
*other* surface made (a ledger row, a just-built building) and re-derives the mirror from it —
which is what lets a tile selected from anywhere at all still get its outline, without adding a
set-the-mirror duty to every selecting surface. **No surface reads it to decide what to draw**:
the element derives the province from `selected_entity` itself, so a stale mirror can never
mis-route a card.

An ocean or otherwise unpartitioned tile has no province. It still selects as a tile, with the
province-grain sections saying so and falling back to the tile's own figures where one exists.

#### The province card's labour bars (Ben, 2026-11-22; BL-1727 (labour pool legible))

Above the province's resource table, the card answers *where does this province's labour come
from, and where does it go?* — the pool being the province, its owner nation's (POPULATION.md
§ The labour pool). Two stacked bars and one line:

- **Supplied** — the owner's labour in the province, split by the population centre it comes from.
  There is no rural segment: the model has no rural labour.
- **Allocated** — what the province's buildings draw, by building type: the top four and *other*,
  with an **idle** segment for supply nobody draws.
- **Short:** the most short-staffed building and its shortfall.

Figures are in workers (`12.4k`), never labour units. Hovering a segment names it and gives its
figure (TOOLTIP.md). A rival's province shows its supplied bar only, with *Allocation private*:
what a rival's buildings draw is commercial activity, behind the activity fog (DISCOVERY.md).
No tile-card version: the province bars beside the tile card answer it.
### The battle element

**A live battle selects ahead of everything else** (BL-469, battle card). `draw_battle_selection`
is dispatched **first** — before the province resolution, before `selection_kind_of` — because a
battle is the only selection in the game whose subject is *spending an asset the player cannot
re-buy this tick* while they watch. Everything else answers a standing question about a thing that
will still be there next tick; this answers a decision that expires.

Like a province, a battle is not an entity, so it travels in its own fields:

| Field | Meaning |
|---|---|
| `ui_state::selected_battle_province` | The province the selected fight stands in, or `0` for none. |
| `ui_state::selected_battle_attacker` / `_defender` | The two sides, which *name* the fight — a province can hold several. |

`has_battle_selection()` / `clear_battle_selection()` are the accessors; the canvas reconciles a
stale battle selection on the same arm it reconciles a stale province one, and the battle sits at
**rung 0** of the repeat-click cycle (see below).

**A battle is keyed by the tile it defends** (MILITARY.md § Battles: identity is *(tile, attacker,
defender)*). **Its glyph draws on the edge between the attacking stack's tile and the defended tile
(Ben, 2026-11-25)**, at the edge's midpoint: an attack never sets out (MILITARY.md § Marching), so
both stacks stand at their own tile centres and the edge between them is free for the fight's press.
Stacks that joined from other adjacent tiles add no glyph of their own. **More than one battle can
stand on one tile**: a third nation attacking it opens its **own** battle rather than joining. Its
attacker stands on a different tile, so its glyph is on a different edge, and a press on a glyph
names one fight. A press on the defended tile itself still has to choose. It is made deliberately: **the player's own fight first**, then
sorted `(tile, attacker, defender)` order when none of them is the player's — the fight you are in
is the one you need the card for (NR-468).

#### What the card carries, and why each part earns its place

- **The phase word** — `battle_phase_word(read_battle_phase(…))`. Rounds are mechanically uniform;
  the phase is a *reading* of one. It is derived **once, in the world layer**, so every surface
  that names a fight's phase reads the same word.
- **Per-unit strength bars, both sides.** "I am at 60%" does not say whether that is one broken
  formation or five even ones, which is the difference between staying and leaving.
- **No press (Ben, 2026-11-27).** The priced Withdraw is retired: a player leaves a battle by
  marching units away, free (MILITARY.md § Battles, "Breaking off"). On the player's own fight the
  card says so in one disabled line, so the way out reads as a rule rather than a missing button.

**Rival-vs-rival redaction.** A fight that is not the player's shows the phase, the round and each
side's *aggregate* strength, but each side's composition reads *"Composition unknown — a rival's
forces are not yours to count"*. Spectator god view lifts the
redaction in the UI only, on the spectator pair-test. Whether the *aggregate* should be redacted too
is open (NR-469) — and it is the opposite call to the one the dispatch stream makes, which skips
rival fights entirely (NR-470). One question, two surfaces.

### The battle viewer (Ben, 2026-11-25)

**What it answers: how is this fight going, sub-unit by sub-unit, and how did it get here?** The
card answers whether to stay. The viewer shows the fight that decision rests on: which formations
still hold the line, which have fallen back, which are gone, and how both sides wore down day by day.

**It opens from the battle glyph.** A press on the glyph on the edge selects the battle (the card)
and opens the viewer as a popup over the canvas. A second press on the same glyph closes it (the
toggle rule), as does its close box. The game does not pause for it. It opens only for a fight the
player is in. A rival-vs-rival glyph opens the card alone, under the card's redaction; the spectator
god view lifts that, as it does on the card.

**The layout.**

- **The header**: the defended tile's province and ground, whether the player attacks or defends,
  the phase word (`battle_phase_word`, the card's), and the day of the fight.
- **The two sides**: the player's units on the left and the opponent's on the right, each unit a
  labelled block of its **sub-units** (ten for a rifle unit, five for a tank unit; MILITARY.md
  § The unit model) in rows of five, front sub-units nearest the centre.
  Each sub-unit is a tile showing its class's image (ICONS.md) and its readiness bar. A unit that
  joined from an adjacent tile carries a mark saying so.
- **Three states**: *in line* (solid), *fallen back* (dashed outline, faded, pulled outward from the
  centre), *destroyed* (crossed out, faded). A hover names the unit, the sub-unit, its elements (men, tanks, guns) and its
  readiness.
- **Hits are implied, never drawn.** No line or arc goes from one side to the other. A day's change
  shows on the sub-units that took it: a bar drops, a tile slides out as it falls back, a cross
  lands as it is destroyed, and smoke puffs from the tile's bottom-right corner (Ben, 2026-11-27) —
  pale where only readiness was lost, dark with an ember where men were. The smoke plays once as
  each new day is fought.
- **The tiles fill the side.** A sub-unit tile is a fifth of its side's width (34 to 64 px), a little
  taller than wide (Ben, 2026-11-27: larger sub-units).
- **The timeline**: both sides' readiness curves over the whole fight, under the sides, with the
  dug-in days shaded and a mark at today. It is the history; it does not scrub.
- **Live only (Ben, 2026-11-27).** The viewer shows the fight as it stands today and redraws as each
  day is fought. There is no scrub, step or play: the history is the timeline's curves.
- **The figures**: each side's readiness and each side's men lost.

**It reads a record; it never simulates.** The day shown is the battle's own latest day record
(MILITARY.md § Battles, "Sub-units"), and the curves are the earlier ones, so the viewer cannot
disagree with the fight. **A concluded fight stays open on its last day**, showing the end and who holds the field,
until the player closes it. The record goes with the battle.

### The contract element

**A mercenary contract is the battle card's sibling** (BL-577, contract card): like a battle, a
`mercenary_contract` is not an entity — it lives in `world::mercenary_contracts`, keyed by its
own stable `id` rather than an entity id — so it cannot travel in `selected_entity` and is
resolved **before** `selection_kind_of`, owning its whole layout rather than the shared
action|facts split. Unlike a battle it is **not time-critical**: nothing on the card expires
between frames the way a fight's strength does, so it resolves after the battle check but still
ahead of the kind resolution.

| Field | Meaning |
|---|---|
| `ui_state::selected_contract_id` | The selected contract's own `id`, or `0` for none. A single scalar suffices — unlike the battle triple, a contract id is already globally unique. |

`has_contract_selection()` / `clear_contract_selection()` are the accessors, mirroring the battle
pair. There is no canvas marker for a contract to select from yet (CONTRACTS.md's "a ledger and
the map" puts a contract's *province* on the map, not the contract record itself) — the setter is
the Contracts ledger's row press (BL-576), which must clear the other selection fields the same
way every other selecting surface already does.

**What the card carries, and why:**

- **Client and contractor**, named — the two counterparties a contract's whole existence is about.
- **The predicate**, via `condition_text` over the template's predicate bound to the contract's own
  province — the same bind `run_mercenary_contract_tick` performs before judging it, so the card's
  wording of the terms cannot drift from the terms actually evaluated. The same reader the Balance
  ledger's laws listing already uses, so a contract's terms and a law's conditions share one
  vocabulary.
- **The committed force** — CONTRACTS.md Q1's "the player chooses the force, the contract never
  does" is the whole shape of the mercenary company's skill; the card is where that choice reads
  back.
- **The deadline**, the econ tick the tick-evaluation pass judges the contract against.
- **The fee split** — deposit already paid versus the remainder still owed on completion, not just
  the total. "The fee is 400cr" hides the one number that matters mid-contract: how much is still
  at stake if the job goes wrong.

### The market element (Ben, 2026-11-19)

A selected **market** shows what the market *is*, not only its doors. The header titles it by its
city (`market_city_name`, the name every surface gives it) and its `[>]` lands on the market's
centre tile. Below, two columns:

- **Top goods** (left, the wider). The six goods with the most volume (supply plus demand at the
  last clear), each with its price, the price against its base as a percentage, and a **trend
  mark**: a small triangle up or down for the price's move since last month, a dash when flat
  (within half a percent). The move reads the app's market history; with fewer than two months of
  it (a fresh load) the mark is a dash. The **activity fog** gates this column as it gates the body
  card's pulse: an `unknown` body's market shows "Outside your trade network - no market data.",
  and a `known_stale` one shows its last read under the stale note.
- **Facts** (right). *Market* — the body it stands on, and the nation holding its centre tile's
  province, with that nation's colour. *Catchment* — how many settlements clear here
  (`market_for_tile` of each centre's tile, razed centres skipped) and their people. *Your
  trades* — how many of the player's trades start or end here; the count is a press that opens the
  Market ledger's Trades tab aimed at this market, the door the retired Trades button was.

Markets are the public channel, so nothing here is private. The card does not rank or recommend:
the goods are ordered by volume, a fact, not by what the player should do.


### The nation element (Ben, 2026-11-20)

A selected **nation** — pressed on the far map, or the band at rest on the player's own — shows
what the nation *is* and where it stands with the player, under the shared header (its name,
its `[>]` to its capital). Two columns:

- **Left, the nation.** Its colour swatch; its **capital** (the largest settlement in the
  capital's province) and the body it stands on; its **land provinces and tiles**; its
  **settlements and people**; its **GDP a year** (the public figure the Diplomacy ledger reads).
  The player's own nation adds its **army** (units and men) and its **treasury**. A rival's
  treasury and army are not shown: they are its internals (`DISCOVERY.md`), and the Diplomacy
  ledger's power comparison names only public figures.
- **Right, the relation.** A rival: **"Toward you"** — the stance word (At war, Truce, Hostile,
  Friends, At peace) and its **Access, Trust and Alarm** toward the player — then **Open in
  Diplomacy**, which navigates that ledger to it. The player's own: **"Your nation"** — at peace
  or at war with how many, and how many fronts it holds — then **Open Diplomacy**.
### Tile repeat-click selection cycle

**A no-lens gesture.** The cycle walks the stack of things standing on one piece of ground, and a
lens removes that stack (§ A lens collapses selection to ONE TIER, rule 1). Everything in this
section applies to the plain canvas only.

`body_surface_canvas.cpp`'s click handler cycles **Battle → Soldier → Building → Tile → Battle**
on a **repeat** click at the same tile the selection already sits on, skipping any stage with
nothing there (no unit on the tile skips straight to Building; no building skips to Tile).
`ui_state::selection_cycle_tile` / `selection_cycle_stage` track the anchor tile and current stage.

**Four rungs, not five.** The province rung sat between Soldier and Building and is **dissolved**
(Ben, 2026-08-24): the province is a set of sections in the tile element, so the Tile rung reaches
it and a rung of its own selected the same ground twice.

The battle rung leads because a live battle is the time-limited reading of that ground; the other
rungs are standing facts about it. It is live only when `first_battle_in()` finds a fight in the
tile's province, so on peaceful ground the cycle runs Soldier → Building → Tile.

Rungs 1–3 are entities, so a null check *is* their liveness test. Rung 0 is not — a battle has no
entity id — so the handler keeps an explicit `stage_live[]` alongside the entity table for that
one rung.

**On bare ground with no unit, no building and no battle exactly one rung is live**, so a repeat
click re-selects the same tile. That is the honest reading: there is nothing else on that ground
to cycle to.

A click on a **different** tile (or the first click anywhere) goes through the marker-hit precedence
(`resolve_marker_hit`: unit > building, nearest-wins within a kind) and only
additionally seeds the cycle anchor so a follow-up repeat click knows where to advance from. A
building hit lands on its **tile**, never the building (§ Multi-building tiles, round 2), so the
first click seeds the Tile rung and the Building rung is reached by the repeat click. Unit
was raised above building by BL-575 (unit marker and march UI) to match this section's own cycle
order, where Soldier already precedes Building — a unit standing on a built tile is reachable on
the first click, not only after cycling past the building.

### The body element's action is the survey front door (then go-to-surface)

An unsurveyed **Body**'s hero action is its **Survey section** (the survey system, BL-067),
keyed on the body's survey phase (`draw_survey_section`, called from `draw_selection_action`).
See [DISCOVERY.md](DISCOVERY.md) for the model authority (the geographic fog this section reads).

- **`hidden`** — `Unmapped.`, and how a body is mapped: a satellite at one of its nodes,
  or a station Observatory with it in comms coverage. No press: nothing is bought
  (DISCOVERY.md § Geographic fog).
- **`scanning`** — the player's nation maps it from orbit and prospects it on the ground
  (DISCOVERY.md § Mapping, then prospecting); it reads the two steps:
  `Mapped <k>/<N> from orbit`, `Prospected <p>/<N> on the ground` (provinces), then what prospects
  it — the player's active rovers there — or that prospecting
  waits for mapping, or that nothing on the ground is prospecting yet.
- **`surveyed`** — the hero action switches to **"Go to surface"**, which descends via
  `focus_on_entity` — surveying is done, the move now is to look.

The star carries neither the survey action nor the go-to-surface action.

### The body element's orders: Launch Satellite and Launch Lander (Ben, 2026-12-15 and 2026-12-28)

**Launch Satellite** stands beside the Survey section on every body but the star, the home world included. It is
the Space ledger's own order over this one body, and both places keep it. Off, one line says what is missing:
Rocketry, or a working Launchpad. Folded, it says how many satellites of the player's orbit here or are on the
way. Pressed, it unfolds (a toggle) into the body's nodes, each with its free slots and the boost a launch there
takes; a press picks one, and **Launch** beside the list gives the price, the days, or the one reason it is
refused. It rises from the pad the Space ledger has chosen, else the home pad. One order unfolds at a time.

Beside the Survey section, any body but the star and the home world offers **Launch Lander**, the
mission that founds a base (`../politics/NATIONS.md` § Off-world bases, which owns its rules and its
price). The element draws the simulation's own quote and its own candidate list, and decides nothing.

**While it cannot be used the press is off and one plain line says what is missing**, the first of:
the Off-World Bases technology; a body this age opens (only the home world's moon); this body mapped from orbit; a province prospected here, and that a
rover does that; a Launchpad of the player's on another body; the base limit, with the count held and
the Landers on the way. A body with no ground says only that.

**Pressed, it unfolds in place** (a toggle: a second press folds it) and opens the body's surface
canvas. The order takes the room of the Commercial activity fact until it is folded:

- **From** — a dropdown of every Launchpad of the player's on another body, by body and place. A
  selector, so the lit row stays lit. A pad that cannot launch stays listed with its reason under it.
- **Land in** — a row for each province a base could stand in, the most habitable first: its name, its
  landing tile, and the goods in its ground (three by name, the rest counted; the row's hover lists
  them all with the habitability). A press picks the province and frames it on the map; pressing the
  chosen row un-picks it. A press on the washed ground picks it too (`PLANETARY.md`, Base candidate
  sites), and the list scrolls to it. A province a Lander is already flying to is listed, greyed.
- **Launch** — off with the quote's one reason until everything is held and a site is picked. Beside it,
  where the Lander goes and the days it flies; under it, one sentence says what the base opens with.
  The price follows, each cost against what is held and the short ones red: credits, one rocket, the
  boost, the people and the city they leave, and each good on that pad's market.

Before a site is picked the price is already shown: it does not depend on which province is chosen.

**Launched, the order folds**, and a line says a Lander is on its way, to which province, and the day
it is due. Its landing and its loss each raise a notice (`LAYOUT.md` § War notice). Esc folds the order,
as it disarms any armed map press, and so does selecting anything else.

### The body element's fact is its commercial activity pulse

A selected **Body**'s (not the star's) Facts column carries a **Commercial activity**
section (`draw_activity_section`) keyed on `body_activity_visibility` (the activity fog,
BL-089) — independent of survey phase, so it can be populated on an unsurveyed body and empty
on a surveyed one. See [DISCOVERY.md](DISCOVERY.md) for the model authority (`activity_vis`,
the tier derivation).

- **`unknown`** — "Outside your trade network - no market data." No further content.
- **`known` / `visible`** — a coarse **market pulse** (`busy` / `steady` / `quiet`, derived from
  the body's aggregate market throughput); `visible` additionally notes "Live lane / your
  presence." No per-building production or stockpiles — competitor internals stay private.
- **`known_stale`** — greyed: "Route gone cold - last market read is stale."

---

## Not a stat block

The panel is not an encyclopedic per-kind stat block beside a lens supplement that re-renders
overlay-keyed market price / production rate / population rows — that shape duplicates the
Market / Production / Population ledgers, gives facts and actions equal weight, and reads as
"an amalgamation of all the menu ledgers" (Ben's playtest finding, 2026-07-04). Reference
detail — orbit, parent, composition, deposits, prices — lives in the ledgers, one `go to`
away; the header identity line (name · type) is the only trace of it in the panel itself.

The shared per-entity content builders in `entity_summary.hpp` (`draw_body_summary`,
`draw_tile_summary`, `draw_building_summary`, …) are the Tile Ledger's content; the Selection
element does not call them.

---

## Layout & chrome

**The Selection band.** The element lives in a **fixed band at the bottom of the screen**. Its
left neighbour is the **fold-out column**, which runs to the screen's bottom (Ben, 2026-11-19:
the comms dock that sat there retired); its right neighbour is the right chrome column (time
panel + minimap). Band and minimap share one top edge, so the screen's bottom row reads as a
single solid strip. Ben's
ruling (2026-07-28): *"menus that are to do with doing/building need space at the bottom of
the screen, rather than floating with the cursor."* The band is:

- **Fixed, not click-anchored.** Always the same rect — left edge at the **shell column's right
  edge** (`shell_column_width`), right edge at the right chrome column, bottom-anchored at
  `selection_band_height` tall (`app.cpp`'s band block; the frame is
  `src/ui/selection_card.{hpp,cpp}`) — regardless of where the selecting click landed. The
  player's eye never has to re-find it.
- **Not mutually exclusive with the ledgers.** Because it does not share the shell column,
  selecting an entity **leaves whatever fold-out ledger is open untouched** — both are visible
  at once.
- **Height is display-derived, not a constant.** `selection_band_height(disp_x, disp_y)` =
  minimap height + `chrome_margin` (`src/ui/foldout_column.{hpp,cpp}`), so the band's top edge
  lands exactly on the minimap's and the bottom row reads as one band. A flat height overhangs
  the minimap — "discordant", Ben's word — with the main canvas practically blocked.
- **One dispatcher.** `draw_selection_content` (selection_panel.cpp) is the shared per-kind
  dispatcher; the container frames it.
- **Header row** (every kind but the tile, which draws none — § The tile element's layout):
  a small coloured **kind icon** (`draw_selection_icon` — circle for body,
  square for building, outlined square for tile, pentagon otherwise), then the title line
  (name · type), then a right-aligned **`[>]`** ('go to') button. There is no close button
  (see § Always open).
- **The pin's space is reserved (Ben, 2026-11-19).** The pin toggle stands immediately left of
  `[>]` on every pinnable kind. Every header row reserves its width (`pin_header_reserve`, the pin
  square plus its gap) *before* laying out any other right-hand control, so a press like **Assign
  to front** or **< Group** sits left of the pin and can never spill under it. A card with no
  header row (the tile, an expanded building) reserves the same width at the right end of the row
  the pin is anchored to.
- **Every spatial 'go to' lands on its tile, at the player's zoom.** A building, a unit, a market (its capital)
  and a nation (its capital) centre the Planetary canvas on their own tile (`focus_on_tile`); a
  body frames its surface. None of them frames the grid's middle and leaves the player to find
  the thing. A go-to moves the view and never its zoom (Ben, 2026-11-20): on a surface, the
  zoom the player chose carries over; arriving from space, the surface opens at its default
  framing.
- **Always open.** The band never hides: there is no `[x]` button, no Esc hide rung (Esc clears
  the selection, and the band rests on the player's nation), and no hidden state. With the shell filling the perimeter, a hidden band reads as a hole in the
  frame (Ben, NR-017).

  Being selection-driven with no rail slot, the element is **not** governed by the universal
  toggle rule: that rule toggles the rail's ledgers, not this element.
- **Resting state — the player's own nation.** With nothing selected (fresh session, or
  after clicking empty space) the band rests on the player's nation (re-subjected from the
  retired player corporation, Ben, 2026-10-23), through the same builder a nation selection
  uses. Deselecting means "stop looking at that, back to looking at yourself".

  `selected_entity` stays null while resting, so deselect remains representable; the band
  substitutes the player's nation at draw time and never renders `selection_kind::none`. The
  player's nation exists before the first frame, so there is no bootstrap gap.
- **Esc ends at the escape menu (Ben, 2026-11-05).** Esc closes **Menu, then Ledger, then
  Selection**. Its ladder is: the save form's overwrite prompt → the save's name form → exit warning → close the escape menu → back out of a declaration → pop
  a drill level → fold overlay → disarm an armed tool → close the ledger → clear the Selection to the resting nation → open
  the escape menu. The escape menu is the pause screen (`MENU.md`).

**Click-through.** The band draws as an ordinary ImGui window over the canvas; ImGui's
`WantCaptureMouse` flag (how every other chrome window — nav rail, header, minimap — prevents
the canvas from receiving clicks underneath it) covers the band the same way, so no
special-case hit-testing is needed.

**The lens bar is not here.** The overlay-lens control strip (`ui::draw_overlay_controls`,
`src/ui/overlay.cpp`) lives on the **minimap**, leaving the Selection element the full height it
needs; the Resource/Market/Scarcity good selector lives in the lens legend. Full detail:
[LENSES.md](LENSES.md), [MINIMAP.md](MINIMAP.md).

---

## Lens-driven hover & selection resolution (settled 2026-06-15, [F4])

Owned by BL-372 (lens-keyed selection). A single pointer position overlaps a **stack** of entities — a building sits *on* a tile sits *on*
a body. Both Focus (hover) and Selection (click) resolve that stack to exactly one entity. The
rule has two parts: a fixed stack order, and a lens-evaluated validity filter over it.

**The kind stack (most-specific → least).** At a pointer position the candidate entities are
ordered:

```
unit → building  →  tile  →  body
```

(the marker kinds first, then the tile they occupy, then the body that hosts it). **A market is
not in the stack** (Ben, 2026-10-10: "We should remove the HQ glyph and market center glyphs"): its centre glyph and hit zone retired from the
Planetary canvas, so a market is selected from the map through the **Market lens** — a press on its
catchment, by the rule in the next section — or from the Market ledger. With no lens, a press on a
market's centre tile resolves as any other tile or building press. "Lowest" means
**most-specific** — earliest in that order.

**The stack is the NO-LENS rule.** With no lens active every drawn kind is valid, so resolution
returns the literal lowest entity (a building over a tile resolves to the building; bare terrain
resolves to the tile, whose element carries its province), and a repeat click walks the four rungs
below (§ Tile repeat-click selection cycle). Under a lens the stack does not apply at all — see
the next section, which supersedes it.

**Zoomed out, a press selects the nation (Ben, 2026-11-20).** Once the far map is the main read
(its fade more than half in — `RENDERING.md` § the farthest rung), a press on ground that no
counter answers selects the **nation** holding that ground, not the tile: the map at that zoom
answers *whose*, so the press does too. A counter is still aimed at, and unclaimed ground still
selects its tile. Zooming back in restores the stack above. The **hover** follows the press: at
that zoom, with no lens up, the hover outline traces the whole hovered nation's border in place of
the province's, and the hovered tile takes no ring of its own (Ben, 2026-11-20).

**Two resolvers, and which wins.**

| Resolver | Answers | Used by |
|---|---|---|
| **Boundary** (`resolve_structure_hit`) | "am I on this structure's edge?" | The national border band — plain-canvas chrome, not a lens, and suppressed with its hit corridor while any lens is up |
| **Area** (`lens_structure_of_tile`) | "which structure is this ground part of?" | The active lens |

**With no lens active, a marker outranks both, and a boundary outranks an area.** The order is not
arbitrary: a marker and a border are things the player *aimed at*, while a catchment is ground they
happen to be over.

### A lens collapses selection to ONE TIER (Ben, 2026-08-28)

Owned by BL-664 (one tier under a lens). The pivot it sharpens is Ben's earlier ruling,
2026-08-24: *"When a lens reveals any large structure, the selection should pivot to the entire
structure, and no longer provinces. So for the market lens, the entire market gets highlighted on
mouse over, and clicking opens up our market ledger for that market."* Three rules, and they hold
for every lens without exception:

1. **The lens's structure is the only thing under the pointer.** Resolution asks the active lens
   what structure this ground belongs to and answers with that, or with nothing. It does not walk
   a stack, because under a lens there is no stack — there is the lens's subject and there is
   everything the lens is not about.
2. **Markers do not outrank lenses.** A building glyph is not a shortcut past the lens's question.
   Under the Market lens a click on a plant gives the catchment; under Resource it gives the
   deposit; under Nations it gives the nation. This inverts the no-lens precedence deliberately:
   *outside* a lens a marker is the specific thing the player aimed at, but *inside* one the lens
   is the question they are asking and the marker is only ground that happens to be built on.
3. **A lens with no answer here is inert.** Where the lens resolves to nothing — a tile carrying
   none of the selected resource, ground in no catchment, a lens with no structure grain at all —
   **no hover card appears and a click does nothing to the canvas**. It does not fall through to
   the tile, and it does not fall through to a marker. A lens that has nothing to say about this
   ground says nothing.

**One hover mark, not three (Ben, 2026-08-28: "we want to stop dual hover").** A pointer position
could light three things at once — the tile's own ring, its province edge, and the lens structure's
wash — so hovering a market lit the catchment *and* the tile inside it. Under a lens the structure
is the only thing that lights, because it is the only thing the pointer resolves to; the tile ring
and the province edge are **no-lens marks**. Selection is a different question and keeps its
outlines under every lens.

**A click on inert ground clears the band to resting.** The Selection band returns to the player's
own nation (§ Always open), exactly as a click on empty space does. Leaving the previous
selection standing is the worse of the two readings: it makes the band assert something the player
did not just click and has no way to connect to the pointer (the failure NR-697 names).

**A lens region does not outlive its lens (Ben, 2026-12-10, BL-1864 (deposit card sticks)).** A
deposit is selected only under the Resource lens and a plate only under the Continent lens; when
that lens turns off, by any route, the region selection clears, and a no-lens ground press always
reaches the tile card.

**The repeat-click cycle is a no-lens gesture.** Battle → Soldier → Building → Tile requires a
stack to walk, and rule 1 removes it. Under a lens a repeat click on the same ground re-resolves to
the same structure, which is the honest reading: there is one tier, and it does not move.

**Consequence — a lens with no structure grain is a pure read.** Population
draws a per-tile *value field* rather than a region: its subject is a number spread
across the map, not a thing on it. Under rule 3 it is entirely non-interactive — no hover card,
no selection, anywhere on the body (Ben, 2026-08-28: "for lenses which return none, just don't
surface a hover, and clicks will do nothing"). This is a deliberate category, not a gap: a value
field is something you *read*, and giving it a fake selectable grain would promise a pivot it has
no destination for.

**Logistics takes a hover read, and a press selects the tile (Ben, 2026-10-20, choosing option A
for BL-1353, the throughput lens rework; the lens was renamed Logistics, Ben, 2026-10-24; the
press, Ben, 2026-10-26).** Its
subject is the player nation's own per-tile supplied and requested points, figures that differs tile to tile and has a cause worth naming — so the pointer
resolves to **the ground**, `structure_kind::ground`, and the hover card reads it. The card is
the *why* behind the drawn numbers: the tile's supplied over requested (on a road, the routed
flow through it — LENSES.md § Logistics lens), the network whose reach is best there, its
traversal cost to that network's nearest source, and whether that is inside full reach or on the
fade. It names a network, not a building: coverage is read off one distance field per network
seeded by all of them, so no single source is "the" one.
It is also the only read at a rung too far out for the per-tile numbers to draw. Ground the lens
leaves bare — another nation's — resolves to nothing and shows no card.

**A press under Logistics selects the TILE** (Ben, 2026-10-26: *"allow tile selection there, as
other lenses do"*). The press used to be inert, and an inert press clears the band to resting —
which is the player's own nation (§ Always open) — so in play a click on the map read as *"a click
selects the nation"*. Now a press anywhere on the body selects the tile under the pointer, the
player's or not, and the band opens on the tile card exactly as the no-lens fallback opens it. It
is still **one tier**: markers do not outrank it, and a repeat press re-selects the same tile
rather than walking the repeat-click cycle. No border band is drawn under a lens, so no press is
taken by one. Population is unchanged: still a pure read, no hover, no selection
(Ben, 2026-10-20: "Throughput only" — the lens now named Logistics).

### The lens names the ledger the selection drives

Resolving the entity and choosing its 'go to' ledger are the *same* decision — the lens that
validates the structure also routes it.

| Active lens | Resolves to | Routes to |
|---|---|---|
| **none** (terrain) | the lowest drawn entity, then the four-rung cycle | Tile Ledger |
| **Resource** | the **deposit** — every tile carrying the selected resource | Market Ledger, aimed at that resource |
| **Market** / **Scarcity** | the **market catchment** under the pointer | Market Ledger |
| **Continent** | the **plate** | History ledger, at its tectonic record |
| **Nations** | the **nation** whose territory is under the pointer | wherever a press on its border band goes — the same `structure_kind::nation` selection |
| **Population** | nothing — inert | — |
| **Logistics** | **the ground** for the hover card; a press selects **the tile** | the Selection band's tile card |
| **Supply** | body-to-body; no Planetary structure | — |

**A tile group was the owner lenses' structure.** Under the retired Corporation and Company lenses,
hovering one tile of an owner's holdings lit all of them at once and a click opened that owner's
ledger (Ben, 2026-08-28). Both retired with the firms (Ben, 2026-10-23); the Nations lens's
territory is the structure that answers ownership now.

**Check:** `scripts/verify/lens_structure_pivot.lua`.

### A deposit and a plate are cards, not just channels

The two non-entity structures get Selection-band content of their own, dispatched ahead of the
kind resolution exactly as the battle and the contract are — none of the four is an entity, so
`selection_kind_of` cannot see any of them. Owned by BL-671 (the two region cards).

- **Deposit** — the good's showing across the **active body**: how many tiles carry it, the richest,
  the total. Not one tile's richness: the lens draws every tile carrying the good, and the selection
  grain follows the drawing. It has no actions — you cannot dig a region, you site a building on one
  tile of it — so the card hands the player to the Market ledger, already open on Prices.
- **Plate** — its kind (oceanic or continental), its tile count, its drift, and its boundary tiles
  counted **separately as collisions and rifts**. Never summed: a tile at a junction between a
  closing pair and an opening pair sits on both, and the two say different things — a collision is
  where the mountains came from, a rift is where the crust thinned.

**Why the band showed the wrong subject before this.** The band substitutes the player's own
nation whenever `selected_entity` is null (§ Always open), and both region presses deliberately
null it. So a plate press did not leave the band blank — it confidently showed a *different*
subject, which is the worse failure and the harder one to notice.

**The Corporation and Company lenses retired (Ben, 2026-10-23)**, and with them their owner
ledger routes (BL-666, owner ledger destinations). Who owns a building is its ground's nation, read
under the Nations lens. Ground held by nobody is inert under it, by rule 3.

## Open questions

- **Selection persistence across navigation.** A selection survives canvas
  navigation (it is independent of Active). Whether a stale selection (entity
  destroyed) auto-clears is an implementation detail — treat a missing id as
  "no selection".
