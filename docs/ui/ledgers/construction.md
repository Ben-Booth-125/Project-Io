# Construction — design Q&A

> **Working design doc** for the ledger-mockup pass (Power BI). Strawman answers — Ben revises.
> Menu slot: `rail slot 3 "Construction"` · Source: `src/ui/construction_panel.cpp` · Mock table(s): `buildings.csv`
> Host: shell fold-out column, ~380px @1720 (derived — `shell_column_width(disp.x)`, 380–460 by resolution).

## 1. Top question — the one thing this answers at first glance
**"What do I own, what is each kind of it earning me, and what is on the way?"** — the estate read
first, the in-flight read second. Both are broad, which is what earns the rail slot under the
menus-are-broad-ledgers rule in `MENU.md`.

**The targeted halves live here too, but they are reached rather than listed.** Building is a
*targeted* act, so the build bar prices the **selected tile** — and it is a section of this
ledger's Construction view, not a surface of its own. Per-building configuration is targeted the
same way: the **levers** (production method, workforce) draw for the **selected building**, below
the Buildings view's roster. Neither breaks the rule, because a ledger may be *entered* by a
targeted press without becoming a targeted surface (`SELECTION.md` § The centre may operate; it does
not operate): the roster is the whole estate, and selecting one building is how you aim it.

**One construction element, two doors.** The nav rail's slot 3 and the tile Selection element's
**Construct** button open the *same* Construction view. There is no second build bar and no
second code path — before this they were two different surfaces, so which one a player met
depended on which control they happened to press.

## 2. Sub-levels — views & default

Three views behind a `nav_button` strip (`construction.panel_view`), inside `foldout_begin("Construction")`.

| View | Answers (one question) | Content |
|---|---|---|
| **Buildings** *(default)* | "What do I own, and how much is each kind of it making me?" | One row per building **type** the player owns at least one of — the type's display name, its **count**, and the **summed per-month net** of its members, sign-coloured. The list takes the **whole height of the tab**, less exactly what the levers below it need, scrolling only past that (Ben, 2026-10-26). **Expanding a row** lists that type's own buildings, grouped by province, one line each carrying the building's **name** (§ Idle on top, location below) and that building's own net, visibly summing to the header's total; **pressing one selects it**, its tile takes the selection outline on the map, and its **levers** draw below the roster. One group open at a time (an accordion). Above the types, an **Idle** section lists every idle building (§ Idle on top, location below). |
| **Construction** | "What's in flight, what is it costing, and what could I put on this tile?" | A **collapsible** queue header carrying **N cr / mo** (`estimated_quarterly_construction_cost`, a month's figure under its kept name — `compute_building_opex` maintenance + wages summed over every player building with `ticks_remaining > 0`, the same formula the budget loop uses), then, when expanded, one row per in-progress build with a progress cell colour-coded dim (<25 %) / mid (25–75 %) / high (>75 %). Below it the **tile build bar** (`draw_construction_ledger_body`, `selection_panel.cpp`): manual construction on the selected tile, with no caption of its own and no treasury figure, the header carrying the treasury and each column's hover its explanation (Ben, 2026-11-09). |
| **Site Finder** | "What would earn most on my ground, and where would it go?" | The **site finder** — a grid of buildings with their estimated returns and, with a building chosen, the **site ledger** (§ The site ledger, `construction_sites.cpp`). It has its own tab so it does not hide manual construction (Ben, 2026-11-09). |

**Why Buildings is the default.** The queue is empty most of the time and the player always owns
buildings, so opening on the queue makes the ledger's front door an empty room.

**Why the queue collapses.** Same fact, applied to the queue's own space: closed it costs one line
and the build bar below it is what a player meets; open it says when things land. A
`CollapsingHeader` is a toggle by construction, so the standing Toggle rule needs no second control.

### The two empty states differ, deliberately

- **Construction, no tile selected** → the build bar says **"Select a tile"**, and nothing else.
  The tiles the player *could* build on are the **site ledger's**, on the Site Finder tab: building
  first, then the tile (Ben, 2026-10-25). The build bar stays a targeted surface — it prices one
  tile — and the site ledger is how a tile is found.
- **Buildings, a type row expanded** → the type's **own buildings**, each pressable. It lists what
  the player already owns, in a group whose count has already asserted they exist — navigation. It
  also removes a dead end: the buildings behind a count are the set the ledger has in hand.

### Population Centres — one row per tier (Ben, 2026-11-25)

Ben: *"we can add promotion to the construct ledger, with a row for each tier."* The tile build
bar carries a **Population Centres** fold of five rows: *Outpost*, *Settlement*, *Town*, *City*
and *Metropolis*, each named by its tier alone (Ben, 2026-11-26: the fold's heading says what the
rows do, and a verb overran the name column). Each is a **Centre Works** build
(`../../economy/POPULATION.md` § Promotion is a build), on the same grid as every other row.

- **Only the tile's next tier presses.** A tier the centre holds reads "already reached"; a tier
  beyond the next reads "one tier at a time". Either way the press is disabled and its hover says
  so.
- **Every row names its threshold** in its pip's hover: the headcount the centre must reach, or
  for an Outpost the people the province's centre must spare.
- **The cost column quotes each tier's own price**, so a player sees what a City will cost
  before the Town is built.

### Idle on top, location below (Ben, 2026-11-19)

*"In the buildings tab, let's reserve space at the top for idle buildings, since it's currently hard
to find them."* · *"We should group buildings in the buildings tab by their type, with subgroups for
location."* · *"When selecting a building from the buildings list, we should also highlight the tile
it's placed on."*

- **Idle is "produced nothing last month".** A finished building is idle when the economy report
  marks it so (`building_report::idle`): no workforce, a spent deposit, no input, an unfunded state
  building, or one switched off. A building still under construction is not idle; it is in the
  queue. One section, **Idle (N)**, heads the roster, drawn only when N > 0, open by default and a
  toggle like every header. Each row carries the building's type, its name and the **cause** in one
  short word (*no labour*, *spent*, *no input*, *no power*, *unfunded*, *off*, else *idle*). An idle building
  **also stays in its type group**, so a group's total stays the visible sum of its members.
- **Upgradeable stands under Idle** (Ben, 2026-12-28). One section, **Upgradeable (N)**, counts the
  finished buildings a better building could replace today: its method is researched, the tile's
  placement rules take it, and no site or queued order already claims the building. It folds by
  the better building (*To Bessemer Converter (4)*); each row carries the building's name and the
  upgrade's cost after the trade-in, and its hover what it makes now against what the upgrade
  would. Pressing a row selects the building, whose tile offers the upgrade. Drawn only when N > 0.
- **Location is the province, and a building is named by it, never placed by coordinates** (Ben,
  2026-11-19: *"We're still seeing coordinate pairs. Instead we should just show the province
  (city) name and I, II, III, IV, and so on."*). The name is the province's, with a numeral where
  two would read the same (`../../generation/PROVINCES.md` § A province's name). Inside an
  expanded type the rows stand together by province, each province's in the group's net order;
  there are **no sub-headers**, since every row's name already says where it is. The same name
  stands wherever the roster names a building: the type rows, the Idle section and the levers'
  heading.
- **A pressed row lights its tile.** Selecting a building — from a row here, the Idle section, or
  anywhere else — draws the map's **selection outline** on the building's tile for as long as the
  building stays selected. **Hovering** a row draws the hover outline on its tile, the same one the
  cursor draws on the map. The camera does not move.

### The site ledger — building first (Ben, 2026-10-25)

*"Currently, choosing a building to construct requires looking at the land, choosing a tile, then
placing a building. It's not clear which places would be most profitable. When the construction
tab is open, we should use a lens to show which tiles are valid, and open a ledger to compare
tiles, sortable by profit. This should take into account logistics points also, and flag tiles
which do not currently have logistics operating."*

This overturns the 2026-08-29 line that any ordering of the buildable tiles is a recommendation
(`../../CONCEPT.md` § Player identity now holds the rule that stands: the interface may rank and
compare; it never acts for the player). The ledger orders; the player still picks the tile and
presses it.

**1. Top question.** *"What would earn most on my ground, and where would it go?"* (Ben, 2026-11-08:
*"redesign the construction helper element which asks the user to select a building type first. We
should list building types in a grid, showing estimated returns without having to select a building
type. If a province is clicked, it should restrict the search space to just buildings placed on that
province."*)

**2. Sub-levels.** None — one table under one grid. The **building grid** ("Find a site") holds one
cell for every building the Build door offers, in the door's vocabulary: one per extractable good
("Farm" covers the coastal Fishing Wharf, the water option covers the Well), one **per processing
recipe** (the profit turns on the recipe, so the finder prices a recipe, where the door folds recipes
under their group and picks the best per tile), then the infrastructure and military types. The door's
era, tech and recipe-unlock filters apply; the body's-air filter is applied per tile. Power Generation
recipes count as Infrastructure, as they do in the door (`../SELECTION.md` § The tile construction
ledger).

**A cell** draws the building's glyph, its name whole (the column count is the most at which every name
wraps inside its cell, and the cell is as tall as the tallest name needs), the **best estimated Net / mo** among the tiles the table would list for it, and
**how many such sites exist** (Ben, 2026-11-08). The figure is the table's own: every cell asks the
table's gates and the table's quote (`quote_site`, which `quote_for_tile` caches) at each tile's own Logistic Point cover, so a cell's count is its
table's row count and its figure is that table's top Net.

**The lower line is halved, and its right half builds (Ben, 2026-11-10: *"truncate the lower
portions (credits and site number) to half the width, add Cr prefix to the credits, and use the
other half for a construct button. This will automatically pick the most profitable (or highest
spare logistic points on ties), and start construction there."*).** The left half carries the best
Net as **"Cr <figure>"** and the site count; the right half is a **Construct** press, drawn as the
`construct` hammer alone - the Selection element's own Construct glyph - its hover the build's cost
(Ben, 2026-11-22: "the construct button in the site finder should just be a symbol rather than the
full text"; "a hammer the same as the construction button in the selection element"). It builds the
cell's building at its **best site**: the listed tile with the highest Net in whole credits (a priced
site before an unpriced one), ties to the highest Logistic Point cover, then the lowest tile id - one
answer, whatever the order the tiles were priced in. It goes through the map press's own path (the
pending construction `construct_nation` runs, with its own treasury test), so it can never build
where the map press would not. Under the province scope it builds inside that province. It is
disabled where no listed tile takes it; its hover then says
why (the treasury, or the commonest refusal). **Live, its hover is the cost (Ben, 2026-11-19:
*"the construct tooltip should show the cost of construction rather than explaining its effect"*):**
the build cost at the best site, money first, then each material and its quantity, and the tile it
will build on; no sentence about what the press does. It is a
door, not a toggle: nothing about it stays lit.

**A tile whose site still builds is offered as a queued order (Ben, 2026-12-10).** The finder gates
a tile holding a site under construction, or orders already waiting, as an order is
(`../../economy/PRODUCTION.md` § The build queue), exactly as the tile's Build here list does. Its row
carries the quiet word **"queues"**, and its hover and the map's hover on that tile say the press joins
the tile's build queue.

**A building that makes nothing to sell has no figure.** Infrastructure and military types, whose
quote would be upkeep alone, show the count and no Net: a fake loss reads worse than no figure.

**The order.** Priced options by best Net, descending; then options with sites and no figure; then
options with **no site at all**, dimmed, each explaining why on its hover — the treasury and the
cheapest cost, or the commonest refusal among its tiles. Every tie falls to the door's option order.

**The grid is searched in parallel and shown once, sorted** (Ben, 2026-11-11: *"check all different
options in parallel, rather than sequentially, then display the full list at the end, rather than
displaying an unsorted list meanwhile"*). Pricing every option on every tile of the scope is far more
work than the one chosen building, so the options are priced concurrently, each on its own worker,
within a fixed budget a frame, and never in one long frame. Each option's tiles are priced in tile
order and the cells are merged in option order, so the grid is the one a single thread would build,
whatever thread priced which option. While the first pass, or a pass for a new province, body or
option set, runs, **the grid shows no cells**: a **search line** in its place reads *"Searching... N
of M buildings"* with a bar, and the whole grid appears, in its order, when the last option is done.
No part-grid stands meanwhile, because cells that fill and re-sort as they go read as an answer before
they are one. A re-pass (the prices, the ground or the roads moved) leaves the last complete grid
standing until the fresh set swaps in whole, so a running game's grid does not flicker. Under
`--verify` the pass runs on one thread and completes in the frame it starts, so no capture rests on
the clock. **The treasury is not part of a pass.** A pass judges each tile by its air and the
placement rules and keeps the site's cost; which sites the treasury can pay for is drawn against
the treasury as it stands, by the Build door's own rule (a site dearer than the treasury is too
costly). The treasury read is the part a build may spend: its uncommitted part, the figure
`construct_nation` pays from, so a site the finder offers is never refused for funds. It is redrawn every time the grid is drawn after the treasury moves. So spending never restarts a pass,
the grid and the table read the same treasury in the same frame, and in debt every site is too
costly. **The grid and the table read one Net.** While the grid stands at the moment it was
published - the same prices, ground, roads, wars and markets - the table's row for a tile shows the
grid's own quote as its Net, so a cell and its row never disagree. Publishing a grid, and any move
of the ownership, the wars or the market set, drops the Build door's quotes, so a pressed tile and a
row's full-cover figure (which a row short of full Logistic Point cover still asks the door for)
are priced again from then on. While a re-pass runs, the grid still standing reads each site's
placement and cost from the moment it was priced, so it can lag the world until the fresh grid
swaps in; **the Build door's gate is final**, and a Construct press re-checks its tile against the
body, the player's ground and the province scope it is pressed in. A grid stands only for its own
body, province and buildings, so a new view shows the search line however often its pass restarts,
and a pass that fails leaves the last grid standing only on that same view. A new game or a load
forgets the grid entirely.

**The province scope** (Ben, 2026-11-08). **A selected tile restricts the finder to its province's own
ground**: the grid's figures and counts, the table's rows and the placement lens. A province is not a
kind of selection (`../SELECTION.md` § The province is a section, not a selection): selecting a tile
*is* selecting its province, so the scope follows the selected tile. A selected building or unit
carries no province and does not restrict. A line above the grid says what the search covers — the
province, by the centre that names it, or all the player's ground on the body — and a **Clear** press
clears the selected tile, returning the whole body. Pressing a row of the table selects its tile
without narrowing the list it was pressed in, because that press means "take me there", not "search
here". A province holding none of the player's ground says so, and every cell reads no site.

**The shelf runway warning (Ben, 2026-11-05).** A site can look profitable today and starve soon, so
the Build door row's hover and the site ledger's row warn when a building's recipe input has only a few
months left on that market's shelf, naming the good and the months. One reading serves both
(`shelf_runway_for`, `construction_sites.cpp`): for each input, the **shelf** over the **monthly
use this building would add**, at the staffing and Logistic Point cover the quote judges it at, plus the
**market's net drain where the shelf is already falling**. The warning fires under
`k_shelf_runway_warn_quarters`, **12 months** (a year; the name is kept). It covers recipe inputs only: construction materials
already have the state mark's stall reading. In the ledger the row's Net figure also carries an amber
mark, and the sentence opens that column's hover; in the door it opens the bar column's hover. A row
already reading *would likely stand idle* carries no second warning, and a tile with no Logistic Point
cover carries none either: at no cover the plant would not run, so it draws nothing down. The hover
reads amber while it warns, however good the net beneath it. A door row folds a group to its best recipe
and the ledger reads the recipe chosen there, so the two can differ on one tile; the door's sentence
names the recipe it quotes. A shelf that is rising earns no credit
against the plant's own use.

**The net drain's source.** No market flow field nets to the shelf: `demand` is what was bid, not what
was drawn. So the drain is measured on the shelf itself: the economy tick samples `inventory` into the
market history's `shelf` series, and the drain is the fall over the last four months at most, per
month. The series is a view record and is not saved, so a loaded game, or a campaign's first month,
has no trail. An unread trail is unknown, not flat: the reading is the plant's own use alone, and the sentence says it knows only that. A hover whose own use leaves the shelf past the threshold stays silent, since the warning fires on what is known and an unread fall is not known. Power
comes off the grid, so one market's shelf is not its reading and it takes no warning.

**The table.** One row per tile of the player's **own ground** on the active body that the **Build
door accepts** the chosen building on — `placement_rules::can_place_in_world` with the player's
actor named (own ground, tech, the road a building needs, stacks, the province ceiling), the
recipe's air, and the treasury against `construction_capex`, exactly the door's enabled-press
test. Tiles that fit but cost more than the treasury are counted on a line above the table, not listed.
Seven columns, **every one sortable** by its header, and **every header legible at every supported width** (Ben, 2026-10-26: no "Yi…" elision) — each fixed column is sized to the wider of its widest figure and its header, the two named columns share the rest in proportion to their headers, and the sort arrow's width is reserved only on the column the rows are sorted by — the one place the arrow draws — so a header never loses its tail to it:

| Column | Figure |
|---|---|
| **Place** | The row's identity: the **name of the province that holds the tile** (`../../generation/PROVINCES.md` § A province's name). There is no grid-position column (Ben, 2026-10-26): an x,y is an address only the map can read, and a place name is one the player already knows. A province holding a centre carries the centre's name (the lower id where it holds two), so the row reads the city the player knows; every other province carries a coined name of its own (Ben, 2026-11-19). The row's press: it **selects the tile and frames it** on the map; a press on the tile places the building. The press is the whole row. Sorted by name, ties by tile id. |
| **3 yr** | **The ranking figure** (Ben, 2026-11-12: *"Instead of scoring by profit, we should score by projected earnings in 3 years. This helps by incorporating build cost and time into the estimate."*): the **projected earnings over three years** of placing the building here — the **Net a day** (the Net a tick over the days in a tick) times the days of the three years it stands built (three years less the days it takes to build here, `construction_build_days`, never below zero), less its **Cost** (the column's own figure: the credits and the build's goods at their posted prices, what the door charges). It is reckoned in **calendar days**, three years of the game's calendar (twelve 30-day months), never in economy ticks, so it reads the same whatever an economy tick's length. A build longer than three years scores **minus its cost**. Sign-coloured; the hover gives the days to build, the days it runs, the Net and the cost. **The default sort, descending**, an unpriced row last, every tie by tile id. |
| **Net** | Est. net / mo — `quote_site`, the door's own figure with the same assumptions (§ What the quote asks; 50 % staffing, no labour shortage), **with the tile's Logistic Point cover applied** (below). Sign-coloured. Sorts descending; it is no longer the ranking, which is **3 yr**. **Net keeps its own column where the table has room** (Ben, 2026-11-12): where seven columns would elide a header, Net steps out first and the 3 yr cell's hover still gives it. |
| **Cost** | `construction_capex` — the flat cost times the site multiplier, paid once at placement, plus the materials at the local market's posted price, bought in arrears as each tick draws them (Ben, 2026-10-26: costs depend on market prices; PRODUCTION.md § Construction is measured in days). The hover splits the two halves and names the multiplier. |
| **Market** | The market the tile clears in, by its city's name (`market_city_name`). |
| **LP** | The tile's Logistic Point cover, 0–100 % (`lp_route_to(...).cover`). **Zero is the no-logistics flag** (`icons::no_logistics`, a struck truck, in amber), drawn in place of the figure — the flag is the zero, and the width a "0%" beside it took was the width the headers needed (Ben, 2026-10-26): no source both reaches the tile and is tied to the capital, so a building there would stand and not run. The hover says which — no source reaches it, or one does and has no chain to the capital. |
| **Yield** | Extraction: units of the good per month, the estimate's own revenue at the price it valued it at; the hover gives the deposit's richness and what is left in the ground, or names a Well or Wharf as depositless. Empty for a building whose output does not turn on the ground. |

**Every tie is broken by tile id, ascending**, in every column and either direction, so the order is
total and reproducible; an unpriced row (no market resolves) sorts last on Net. The rows are one
line each — this is a sortable table with headers, not the build list's two-line glyph grid — and
each column explains itself on the shared hover card, one or two sentences, the § "Each element
explains itself" rule.

**Logistic Points are in the profit** (Ben, 2026-10-25: *"This should take into account logistics
points also"*). A producing building is granted only its cover's share of its run, and the
economy step folds that share into its labour, so output and the inputs that output takes fall with
it while maintenance and wages do not. The quote takes the cover as an argument
and applies exactly that; the site ledger and the Build door both pass the tile's real cover, so a
row and the door quote one figure. The estimate assumes the nation's pool itself is not short —
that is the one part of the grant that is not a property of the tile. **Labour is not in the
estimate** (it assumes no labour shortage, as the door always has), so the ledger carries no labour
column.

### What the quote asks

The player's search is rewarded only if the figure is true, so the quote asks what the building
would meet, not what the market posts today (`world/site_quote.hpp`; Ben, 2026-11-05: he kept the
finder open, which rests the whole reward for searching on these figures).

- **Output sells at the price it settles at.** Revenue is valued at `price_target`, the law clearing
  itself aims at, with this building's output and the plants already under construction added to
  the market's supply, against demand and the want the ceiling silenced. A good priced high because
  nobody makes it stops reading as a fortune, and does not read as worthless either.
- **Inputs are what the tile can get.** An input must be obtainable, and priced at its landed cost
  where a producer lands it. **Obtainable is local evidence (Ben, 2026-11-09):** the plant's own
  market shelf holds the good, or supply in reach is left over after that market's own demand for
  it. Supply in reach that local buyers already take does not count, because the plant draws from
  its own shelf and that shelf would stay empty. The plant's own shelf
  must offer it at a price a plant pays, and the plant's own bid must not take it over that price.
  This is what a plant would do, not the stricter test a rival builds by: a plant bids goods away
  from other buyers, so a good with no spare output can still feed it.
- **Power is asked as the tick asks it (Ben, 2026-12-15).** A building that draws power is
  measured against its province grid: the power on the grid's market shelves over what every running
  building on it asks, this one included. A grid that covers less than the idle threshold, or a
  province with no grid, is a shortage of power like any other input's; between the two thresholds
  the run, and the power it buys, scale with the share covered (`../../economy/PRODUCTION.md` § Power
  is an input).
- **A plant that fails that test would likely stand idle** (`../../economy/MARKETS.md` § Settled: every draw BUYS). It quotes its upkeep alone, and the
  hover names the good it is short of.

The question is the door's, the finder's and the Method lever's. The lever asks it of a plant already
running (Ben, 2026-11-09): the plant's real staffing, supply factor and condition, against a market
with what it listed and bid last month taken out, so its own goods and bids are not counted twice.
The rival scorer keeps its own glut forecast.

**3. Lens.** Choosing a building arms the **placement lens** (`../LENSES.md` § The placement lens):
the same tiles the table lists are marked on the map — green, amber with the struck truck where no
Logistic Points operate — and every other tile is dimmed. It is a mode of the build flow, not an
`overlay_mode`: it composites over whatever lens is up and no saved view binding holds it.

**The selected site keeps its wash** (Ben, 2026-10-26). Pressing a row selects its tile, and the
placement lens keeps that tile green (or amber) with the selection mark drawn over it — dropping the
colour from the one tile the player just chose read as the site being withdrawn (`../LENSES.md`
§ The placement lens).

**A press on a marked tile builds there** (Ben, 2026-11-09): *"Clicking on a tile with the building selected
should construct there rather than cycling through selection."* While a building is chosen, a left press
on the Planetary canvas is a construction gesture, not a selection: a tile the lens marks is built on
through the same request and the same `construct_nation` as the Build door, on the same recipe, target
and treasury test. The selection is untouched, so the province scope and the table hold while the player
places several. **The choice stays armed**: a second press on the chosen cell or Esc disarms
(`../SELECTION.md` § Esc: the armed-tool rung). A press on a tile the lens does not mark places nothing
and leaves the selection alone; it reports why on the line above the table, in the door's own
sentence — the gate's refusal, the recipe's air, the treasury, or the province scope. The struck-truck
tile is a marked tile: it builds, and the flag says it will not run.

**The return over the tile** (Ben, 2026-11-09): *"We can also render the expected return over each tile in
green."* Each site carries its table Net / mo over the tile, in the table's abbreviation, in green on
a dark backing, upper-centre on the hex; it stays upright on the tilted rungs. A figure draws only where
it fits the hex (roughly 22 px radius and up for a four-character figure), so zoomed out the wash
alone reads. A negative figure is **green text with its sign**, not sign-coloured: green says "the
quote", the sign says which way, and only this map figure breaks the table's sign colouring. An option
that makes nothing to sell has no map figure, the grid's rule for a fake loss.

**No descriptive sentences** (Ben, 2026-11-09): *"we don't need the text descriptions of what each does, or the
text / treasury figure in construction below it."* The finder carries a state line and counts, not
instructions: the scope line reads what the search covers and the instruction to narrow it is its
hover; the no-Logistic-Point and over-treasury counts stay as figures; the empty-state line stays because
it is what is true of the table, and the estimate's assumptions are the Net header's hover.

**4. Data sources.** `site_options` and the evaluation in `construction_sites.cpp`, over
`body_tile_grid` filtered to `tile_to_nation == player_actor`. Rebuilt only when its key moves — the
chosen building, the active body, the province scope, the treasury, the reach budget, and the frame stamp (the economy tick,
the building count, the ground's owners, the logistics generation) — so a still frame pays a
comparison. The Logistic Point cover is cached on the same stamp with one routing memo
(`site_lp_cover`), which the Build door reads too.

**5. Close / toggle.** The grid is a **selector**: pressing a cell aims the finder at it, and pressing
the **chosen** cell again clears it, so its visible state is a toggle.
The lens is live only while the Construction view draws (switching to Buildings leaves the map
plain), and **closing the ledger clears the choice**, the disarm-on-close every ledger-lens pair
takes. A row press is a door, not a toggle: it selects and frames.

### A method is a row of its own (Ben, 2026-12-17)

*"Let's make variants different buildings"*: each method is a building of its own
(`../../economy/PRODUCTION.md` § A method is a building), so the Buildings view lists a Steel Mill and
a Bessemer Converter as two types, and no row carries a method control. The Construction view's
build list gives every method a row: the variant beside its root, the upgrade at its tier's price,
the deeper mine ("Mechanised Iron Mine") beside the hand-dug one. Where the row's upgrade would trade
in a building of the tier below on the tile, its price is the trade-in price, the row passes a full
tile, and its hover says what it trades in and that the old building works on until it is built.
The 2026-12-16 method column and its "All" row are retired with the switch.

### The levers

**Method** (`draw_production_method_section`, which names the method and changes nothing) and **Workforce** (`draw_building_workforce_page`)
draw below the roster for `ui_state::selected_entity`, when that is a player-owned building.
They live here because they act across the estate as well as on one building (`SELECTION.md`
§ The centre may operate). **The same function
bodies** the card's accordion used to host are called from here — never a second set of controls
writing `workforce_target`, because two sets of controls on one field is how two surfaces come to
disagree. A building still under construction shows "Under construction." instead.

**The two selectors compose.** Selecting a building on the map and pressing its row here both set
the same `selected_entity`, so both reach the same levers. The building Selection card's action
grid carries a fourth button that opens this view **aimed** at the selected building — its type
group expanded, the building selected — which is how a map selection reaches its levers in one
press.

**Construction is durative and material-gated.** A building under construction advances each economy tick by a rate in [0,1] set by how much of its per-tick material need (`resource_build_cost[r] / build_duration_ticks`) the local market (`market_for_tile`) can actually give it; below `1 / max_stretch` the build is **paused**. **What "can give it" means is the whole defect this surface once had (Ben, 2026-10-16 playtest):** the sim draws the market's **persistent `inventory`**, adds the `capacity_per_build_tick` row, and counts a good priced above `reservation_mult × base` as absent (`shelf_admits`). The panel's own mirror read `supply` — the per-tick flow, reset every tick — carried no capacity row and ignored the price ceiling, so it reported "ETA ~2 qtrs" while the sim held the same build at the `1 / max_stretch` floor for twenty. **One shared read now serves both**, and the mirror matching `run_construction`'s `site_rate` is the contract its declaration cites. A stall also **names the good** that holds it, in the status line, the stack reading, the queue row and the build door. Construction is measured in **days** (PRODUCTION.md § Construction is measured in days, Ben 2026-10-24): the site carries the days of work it has left, a month's supply rate sets how many of them it makes over the month, and it completes on a day. Every construction readout — the queue's **Days** column, the status line, the stack button and the site card — counts days left at the current rate, never months or ticks. **Payment timing (Ben, 2026-10-25):** the whole flat build cost is paid when the site is placed, and its materials are drawn in arrears at each economy tick (PRODUCTION.md § Construction is measured in days). **Progress is days, not credits (Ben, 2026-10-26).** Every progress reading — the queue's Done bar, the site card's bar and the map's progress circle — is the days of work built over the days the whole build takes (`construction_progress_fraction`). A credit fraction opened at the flat cost's share the day a site was placed and re-priced with every price move, so it never said how much of the work was done.

### The progress circle and the site card (Ben, 2026-10-26)

*"Over every building under construction's tile, draw a circle showing build progress (days done /
total). Hovering that circle, or the site's row in the Construction queue, shows the materials
needed to build."*

**The circle.** On the Planetary canvas, over each of the player's own sites under construction, a
ring fills clockwise from twelve o'clock with the **days built over the days the build takes**
(`construction_build_days` at the tile's live site multiplier, less `construction_days_left`). Its
ink is the month's rate — green on schedule, amber stretched, red paused
(`construction_status_colour`) — so a stalled site reads without a hover. It draws under any lens,
because it is the site's own mark rather than a lens, wherever a tile is drawn at 5 px or more.
Rivals' sites carry none: what a rival's build still needs is its own affair. **Units stand over it
(Ben, 2026-11-22):** a unit counter on the site's tile draws over the circle, and where the two
overlap the pointer reads the unit and a press selects it; the circle's site card opens from the part
of the ring the counter leaves clear.

**The site card.** Pointing at the circle — at once, with no dwell — or at a queue row's name or Done
bar opens one card, the same function on both surfaces (`construction_site_card`), so the map and
the ledger cannot tell one site two stories:

- the building's name and **Day D of T built**;
- the status line (`construction_status`), which names the good holding a stall;
- **Still to draw:** every material the site has yet to take off the shelf, each with the site
  market's **posted price now** — what the draw pays for it, in arrears at the tick (Ben,
  2026-10-26: costs depend on market prices; the flat credits were paid once at placement). The
  amount is `run_construction`'s own row (`resource_build_cost_for` over the duration in months)
  for the days left **plus** the days built and not
  yet drawn (`build_arrears_milli`);
- an **"!"** beside any good the market is short of, by **the construction draw's own test**: the
  shelf holds less than this month's draw needs (`construction_read::short_of`, set where
  `site_rate`'s coverage of that good is below 1). No second shortage test exists.
- **Queued on this tile** (Ben, 2026-11-25: "when hovering a progress bar for building a
  building, we should see the queue as well"): the orders waiting behind this site, in the
  order they will start (`../../economy/PRODUCTION.md` § The build queue), each with the
  credits it holds, or "Nothing queued on this tile". The player's own sites only.

The entity glance card does not open over the ring; the site card owns that moment. The other queue
columns keep their own one-fact explainers.

**The Build press's card prices the press on its title line (Ben, 2026-11-25: "when hovering a
build button from the construction ledger, we should show the cost in credits on the same row as
the building name, in green").** The card the press opens carries the row's flat cost in credits
beside the building's name, in the positive ink, so the charge is read before the explainer.

**On a tile whose site still builds, the Build press queues (Ben, 2026-12-28).** Each row is gated as
an order is (`../../economy/PRODUCTION.md` § The build queue), exactly as the tile card's list and the
Site Finder gate it, so the press stays live and its card says the order waits. It is refused only when
the standing buildings, the site and the orders already queued fill the tile or its province.

**Hovering a building's name shows its recipe** (Ben, 2026-12-28): a table of what it takes and what it
makes, in units a month at full staffing (Ben, 2026-12-28), power included. A building with no
recipe keeps its plain hover.

**A row is two lines tall, and text wraps rather than truncating (Ben, 2026-10-17).** The grid's
columns are right and its one-line row was too tight: *"we are going to have to use two row spaces
for each building, this is so that text can wrap to the second row. Many rows truncate the text,
and it will look better with text wrap taking up more space."* So each row reserves **two line
heights**, and a column whose text does not fit **wraps into the second** instead of eliding. The
columns, their order and their widths are unchanged — this buys back the words a 70 px name column
was cutting, and a row that needs only one line still occupies two so the grid stays a grid.

**The tile card's stacks are the exception: one line a row (Ben, 2026-12-03).** The Selection
band's tile column is wide enough for a building's name on one line, so its stack rows take one
line height and a page shows more buildings; a name too long for it elides, its full text on the
row's card. The rows scroll inside the table under fixed column headers, and the card's title and
logistics icons stay put above them. Text in a row sits centred on the row, level with its glyph —
in the tile card and in the Build here list beside it.

**A road is built from a road to a tile, in two presses (Ben, 2026-10-17).** Selecting a tile and
pressing Build asked the wrong question — it tried to road the tile you had already selected, which
is why a roaded tile answered *"this tile already has an equal or better road."* A road is a
crossing between two tiles (`../../economy/LOGISTICS.md` § 4), so the press must name **which
neighbour**: select a tile that carries a road, press Build on the road row, and the tiles it could
legally cross to **highlight** — exactly the sides a crossing may legally carry, so never a side no
walk can cross, never a water-to-water span, and never one already holding an equal or better
road. Pressing a highlighted tile lays that crossing and charges it.

**A tile with nowhere to go mutes the press (Ben, 2026-10-18).** Where no neighbour admits a
crossing the Build press is **muted and unpressable**, and its explainer says why. The first cut
left it live, on the reasoning that arming and lighting nothing says the refusal more quietly than a
sentence does; Ben overruled that, and he is right that a press which arms and then does nothing
teaches the player nothing about *why*. A dead control that explains itself is the honest one. The
explainer is the only place the reason lives — it does not come back as a row of red text.

**One line a row, and the words live in the hover (Ben, 2026-10-17; the row is two lines tall since
the same day — see above).** *"We should move a lot of the
text on each construction panel to tooltips, and favour using icons where possible. We really need
to compact this."* Every row on this ledger — the build list, the queue, the tile card's stack
buttons, the expanded site card — is **one line**, and it reads in glyphs: the building glyph
(`../ICONS.md`), the cost, the materials, a **resource pip** for what it makes, the stack as `2/4`,
a state mark, the progress bar, the press. A word appears only where no glyph carries the meaning.

**The line is a grid, not a sentence (Ben, 2026-10-17).** Each thing it carries sits in its **own
column**, the same column in every row, so a column reads down the list as a column: every cost
under every cost, every stack under every stack. A row of chips flowing left to right at whatever
width its text happens to need would compact the surface and still refuse to be scanned — the
alignment *is* the compaction. A row whose figure is absent leaves its column empty rather than
closing the gap.

**Each element explains itself, and only itself (Ben, 2026-10-17).** The hover is **per column**, not
per row: hovering the cost explains the cost, the pip says what the building makes, the stack figure
says which cap it is counting against, the state mark names the good that stalls it. A card that
answered every column at once was the first cut, and it was long enough that reading it cost more
than the seven lines it replaced — *"I would expect the tooltip to be shorter, and give each element
in the row a different explainer."* A column's explainer is **one or two short sentences**; if it
needs more, the column is carrying two facts and should be two columns or one fact.

**What the line drops belongs to those explainers** (`../TOOLTIP.md`), not to a second line and
not to nothing: the sentence a chip replaced, the stall's named good, what the building makes in
words, and what filled a tile when it is full. The rule this enforces is that **a scan and a read
are different acts** — the row serves the scan, the card serves the read — and the surface failed it
when one row grew to seven lines and four rows filled the panel.

**Default view on open:** Buildings.
**Cross-cutting selectors that are NOT views (toggle-exempt):** none. The Buildings view's method
grid and workforce slider are levers on the selected building, not sub-views; the type-group
headers are an accordion, and a `CollapsingHeader` is already a toggle.

## 3. Lens on open
**None on open; the placement lens while a building is chosen** (Ben, 2026-10-25). The Site Finder
view arms the placement lens the moment its site finder has a building chosen, and it disarms when
the choice clears, the view changes or the ledger closes (§ The site ledger). The Buildings view arms
nothing. The 2026-08 proposal to arm the retired `opportunity` / `production` lenses is withdrawn:
both lenses retired (BL-604), and the placement lens is keyed to a building the player chose rather
than a best-of-everything field.

## 4. Data sources
- **Queue** — `world::buildings` filtered to `is_player_owned` and `ticks_remaining > 0`, nearest done first; rate from the shared `read_construction` (the market's **inventory**, the capacity row and the fair-price ceiling, against `recipe_registry::economics(type).resource_build_cost` and `build_duration_ticks`, `reg.construction().max_stretch`). Under the sites, **the queued orders** (Ben, 2026-11-25; `../../economy/PRODUCTION.md` § The build queue): `world::build_queue` filtered to the player's nation, in start order, each row a cancel (x) and the building's name, its hover the province and the held cost. The queue is shown here only (Ben: "Construction queue only").
- **Estimated cost** — `compute_building_opex` (`budget_system.hpp`) over the same set, with `body_mean_habitability` feeding the workforce term.
- **Build cost, arming, placement** — `recipe_registry::economics()` (`build_cost`, `resource_build_cost[]`) and `placement_rules::k_extractable`, read by the tile Selection card rather than here.
- **Roster** — `player_building_groups` (`construction_panel.cpp`): every `is_player_owned` building, keyed by `building_group_name` (the Build door's own vocabulary — `extraction_building_name` for an extraction site, the active recipe's `group` for a processing facility, `building_type_name` otherwise). The per-building net is `estimate_building_profit(...).net()`, the SAME figure `rank_player_buildings_by_profit` ranks the Balance ledger on, so the two surfaces cannot report different profits for one building. A building the report cannot yet price contributes **zero** to its group's total, never a guess. Groups are walked in name order and members by net descending then entity id, so an unordered `world::buildings` cannot vary what a player or a check sees.
- **Shelf runway** — `shelf_runway_for` (§ The site ledger): `market_component::inventory`, the recipe's `inputs` at `judged_batches`, and the `shelf` series of `market_plot_history`.
- **Site ledger and building grid** — `construction_sites.cpp` (§ The site ledger; one gate and one quote serve both): `provinces.province_of` for the scope, `can_place_in_world`, `construction_capex`, `construction_site_multiplier`, `quote_for_tile` (`world/site_quote.hpp`) with the tile's `lp_route_to` cover, `market_for_tile` / `market_city_name`, the tile's deposit and reserve, and the row's place from `population_centre_tile` / `population_centre_name` through `provinces.province_of`.
- **Progress circle and site card** — `read_construction_site` (`construction_panel.cpp`): `construction_build_days`, `construction_days_left`, `build_arrears_milli`, `resource_build_cost_for`, and `read_construction`'s per-good `short_of`.
- **Per-building configuration** — `building_component::workforce_target`, written through the workforce verbs from this ledger's levers; `recipe` is read, set only when the building is built (Ben, 2026-12-17). `decommissioned` is written from the building Selection card's action grid.

**Maps to mock `buildings.csv`:** `type`, `output`, `active`, `exhausted`, `corp` / `body` — enough to mock a built-inventory roster (filter to the player's owner id, 30310 in the pre-2026-10-23 mock). The CSV rows are the *built* estate, not a queue; it carries no `workforce_target` / `recipe` / `decommissioned` / `maintenance` column and no progress or ticks-left, so neither the live queue nor a Buildings roster can be reproduced from it without extending the exporter. There is no per-tile margin or output export for an `opportunity` / `production` mock either.

## 5. Close / toggle semantics
Rail slot 3 icon toggles the whole Construction ledger open/closed. Re-clicking the
**currently-active tab closes the ledger entirely** (releases the column), per the universal
toggle rule — not "collapse to Buildings". Switching to another tab just changes view.

The queue header and the type-group headers are `CollapsingHeader`s, so each is already a toggle
in its own right; the levers (method grid, workforce slider) are exempt, being controls on a
selected building rather than expressions of an active state.

The tile Selection element's **Construct** button and the building card's **Open in ledger**
button are **doors, not toggles**: neither carries a visible active state, so a second press must
not close what it opened. Both route through `close_all_panels` first, so opening the Construction
ledger releases whichever other ledger held the column, exactly as a rail press does. The Selection
band is independent of the column and stays where it is.

## Open questions for Ben
- ~~Sort order of the type rows.~~ **Answered** (Ben, 2026-08-29): *"I'm fine with alphabetical, we will probably reconsider it for a later version anyhow."* Alphabetical stands — a neutral, deterministic order that asserts nothing. The case for ranking by total profit is recorded rather than lost: since Ben's 2026-10-25 ruling (`CONCEPT.md` § Player identity) a ranking is information, and the site ledger ranks build sites by projected three-year earnings, so nothing stands in its way. Revisit with the version that reconsiders it.
- **Should the roster narrow to the SELECTION?** The design says "group all selected buildings, or
  all of them if none". Selection is single-entity today, so grouping over it collapses the roster
  to one row — and collapses it *under the press that selected the building*, destroying the
  navigation the view exists for. Built as: always the whole estate, with the selection driving
  which group is expanded and which row is highlighted. Confirm, or say what a multi-building
  selection would be.
- ~~**Queue table shape.**~~ **Answered in build (2026-10-17, superseding the previous day's
  four):** six columns — glyph, building (selects it), done (a bar), months left, cost left, and
  the state mark — the shape the grid ruling gives every construction row, so the queue, the build
  list, the tile card's stacks and the expanded site card all read in the same places. The build
  list and the rail rows take **eight** (glyph, name, cost, output pip, stack, state, bar, press);
  the queue, the tile card's stacks and the expanded site card take **six**, the site card
  borrowing the queue's own set so one site reads identically on both. Body, tile
  and every stall sentence moved onto the hover card, and the stall lines that printed under the
  table are gone. The 25 / 75 % colour bands were kept. Progress is the days of work done over the
  site's whole days (§ Construction is durative); the total is recomputed live, so the bar can move
  as the site multiplier does; the drift-free alternative is storing the original total on the
  building, which is a save-format change and is not taken.
- ~~**Lens: follow-the-view or fixed?**~~ **Answered** (Ben, 2026-10-25): the Construction view arms the
  placement lens while a building is chosen; the Buildings view arms none (§ 3).
