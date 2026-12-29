# Market — design Q&A

> **Working design doc** for the ledger-mockup pass (Power BI). Strawman answers — Ben revises.
> Menu slot: `nav rail slot 5 "Market Ledger"` · Source: `src/ui/market_ledger.cpp` · Mock table(s): `markets.csv` · Owning items: `BL-453` (convoys ledger), `BL-1269` (trade UI)
> Host: shell fold-out column — **380 px at 1280, 384 px at 1920** (`shell_column_width` is `0.20 * disp_x` clamped to [380, 460], so it is effectively fixed across the common range; what resolution changes is the column's HEIGHT, and all of it).

## 1. Top question — the one thing this answers at first glance
**"What is each good worth here, and which way is it moving?"** The default lands on the **Goods**
table: one ROW per traded good, with its price, how that price stands against the body and against
its own base, and a mini 8-quarter (two-year) graph inline in the row.

**The stacked-sparkline layout it replaces is retired** (Ben, 2026-08-29). Each good took a name
line plus a 44 px chart — about 72 px of column — so the view showed 3.5 goods at 1280x720 and 9 at
1920x1080 against a roster of 45 (measured). Three things were wrong with it and only one was density:

- **No figures to compare.** Every sparkline was the whole read, so Iron Ore's decay and Coal's
  flat line looked alike with nothing beside them to tell them apart. The row's **v.Base** and
  **2 yr** columns carry that comparison, which is what lets each row's graph keep its own range
  (§ 2).
- **No direction.** `now 0.63` says nothing about which way it is going without reading a curve
  that has no axis.
- **Nothing had ever seen past the fourth good.** The scroll hook aimed at the outer window while
  the sparklines sat in an inner child scroller, so the "foot" capture was byte-identical to the
  head and goods 4–45 had never been looked at by any capture, golden or human (NR-719).

## 2. Sub-levels — views & default

Three `nav_button` views, and **Convoys leaves entirely** for a ledger of its own
([convoys.md](convoys.md)) — it was never a market question; a convoy is cargo in transit and
belongs to `SUPPLY.md`.

| View | Answers (one question) | Content |
|---|---|---|
| **Goods** *(default)* | What is each good worth here, and which way is it moving? | A table, one row per traded good the player knows (`RESOURCES.md` § Era goods: a good not yet unlocked is not listed): **shelf bar · item glyph · name · price · price vs base · supply · demand · 8-quarter graph**, the graph flattened INTO the row rather than stacked under it. The graph's axis is `price / base_price`, and **each row scales to its own range with the 1.0 line kept in view** (Ben, 2026-12-10): the window's min and max, widened to include 1.0 and padded by max(0.05, 10% of the span). A shared axis left most rows a flat line or clipped at the cell edge; comparing goods' magnitudes is the **v.Base** and **2 yr** columns' job. Direction is carried by the line's colour. **`body_average_price` does not fit and is dropped** — see below |
| **Trades** | What am I moving in and out of this market, how much of my trade capacity do I steer, and what could I be moving? | **Five headed sections** in one scroller, the long ones bounded and scrolling inside themselves (`TRADE.md`): **Trade points** (made / manual / auto, the reserve field and **Set reserve**); **My trades** (the player's trades through this market, an `x` per row, the **Add a trade** form folded under it); **Automatic Trades**, the cargo auto trade has in transit to or from this market, gated on the player owning a building on the body; **Potential trades**, the trade pass's own ranking of routes leaving or landing on this market, exports and imports in one list with a direction column, highest profit first, listed whatever trade points the acting nation has, a `+` per row that fills the form and is disabled where it has none here; and **Recent exchanges**, over the exchange record. See § 2b |
| **Rockets** | What would a rocket between my Launchpads carry and earn, and what do I want carried every month? | One row per ordered pair of the player's Launchpads on different bodies. See § 2c |

**Above the tabs, below the selectors: the market's top section** (Ben, 2026-10-13, superseding
the 2026-08-29 chip row). **It is as tall as its content, no taller** (Ben, 2026-11-19, superseding
the fixed 2/7 of the column: *"the market ledger also reserves too much space for information about
the markets, the 'Goods' and 'Trades' tabs should be higher up"*): the taller of the three metric
lines and the nations list, the list showing **at most four rows** and scrolling inside the section
past that. Everything below it goes to the Goods and Trades tabs. It splits left and right:

- **Left 3/5 — the nations in this market, by full name.** A list, one row per nation operating
  here (`nations_in_market`: a nation is present exactly when its ground clears here), each row a
  `nation_colour` swatch and the nation's **full name**, scrolling inside the section if it
  overruns. Full names replace the initials chips: initials asked the player to decode an identity
  the list can simply state. A full name fits because nation names are length-capped at generation
  (`../../generation/NATION_GENERATION.md` § Pass 5 — Naming). Still no flags — `nation_colour`
  is all that exists (`ICONS.md` § 2b).
- **Right 2/5 — market metrics, stacked vertically**, each a **label and its figure on one line**
  (Ben, 2026-10-13: the label-over-figure pairs overran the section at 1280x720), per month. The
  on-screen labels are short — **Sold**, **In**, **Out** — so each figure fits beside its label in
  the 2/5 column (Ben, 2026-10-13):
  **Sold here** — the value of goods sold onto this market's shelf (quantity cleared x clearing
  price, summed over goods); **Traded in** and **Traded out** — the value of goods moved into and
  out of this market by trades to and from other markets, for the last completed month
  (`../../economy/TRADE.md` § The trade value record).
  Values, not quantities, because a ton of ore and a ton of computers do not add.

**Goods carries shelf stock and sorts (Ben, 2026-11-05).** Each row shows the good's stock on this
market's shelf, and the table sorts by every heading: the glyph's heading by name, **Shelf**, **Price**,
**v.Base**, **Supply** and **Demand** by their figures, and **2 yr** (the 8-quarter window) by the
good's change across the graph's window, last sample over first.

**The shelf is a thin bar left of the good, and the row carries supply and demand (Ben,
2026-12-10).** The Shelf column is column 0, left of the glyph and the name: a thin fill bar of the
shelf (`inventory[r]`) against **one month of demand** (`demand[r]`), full at a month's cover or
more. With no demand last month the bar is full while any stock is held and empty when none is.
Hovering the bar gives the exact figure and the months of demand it covers; its heading draws no
label, being narrower than one, and still presses to sort by the shelf. The width the figure gave
up buys two columns, **Supply** and **Demand**: `supply[r]` and `demand[r]`, the market's flow of
the good over the last month (a tick is a month), a zero dimmed. **Every figure reads to at most
three digits and at most two decimal places (Ben, 2026-12-10): `0.01`, `1.01`, `10.1`, `100`; 1000
and above abbreviate the same way** (`1.23k`, `12.3k`, `1.23M`; `fmt::sig3`): Price, Body, v.Base,
Supply and Demand. A non-zero figure under 0.005 reads `<0.01`, never a `0.00` that passes for a zero.
**The good is named on hover, not in a column (Ben, 2026-12-10).** The row carries the good's
glyph and no name column; hovering the glyph names the good. A name column could not hold its
width beside eight figure columns in the folded ledger, and the 2 yr graph needs that width more. The row's hover card (the building card's good
rows) mirrors the table's columns and prints the shelf figure beneath, since a card cannot be
hovered. A press sorts a number high to low first, because the top of the list is the question;
the next press flips it and the third takes the sort off, back to the roster order the table rests in
(the toggle rule, on a control whose active state is the arrow). Ties keep roster order, so equal rows
never swap. The headings stay frozen while the rows scroll, so a sort is one press from anywhere in
the list. Every column is sized from the live font: the wider of its heading and its widest figure,
the sort arrow reserved only on the sorted column, and the 2 yr graph takes what is left.

**Default on open:** **Goods**.
**Cross-cutting selectors (NOT views, toggle-exempt):** the **Body** combo and the **Market**
combo, above the presence row. Both re-point every view.

**A body's orbital market is a market like its others** (Ben, 2026-12-29; `../../economy/SPACE_ASSETS.md`
§ The orbital market): the first row of the **Market** combo, *Orbital*, and a body with none on its ground
is still in the **Body** combo. Goods reads the same columns over its five goods, its Supply and Demand
eased over months. Its top section lists the nations with a station there and counts the stations: the
exchange and trade records are the ground's. It has **Goods** and **Rockets** and no Trades tab, because
trade points move nothing into orbit.

**Row height is condensed to about 2/5 of the 10-row height** (Ben, 2026-10-13, closing the
2026-08-29 8/10/12-row comparison): at a given window a row takes 0.4 x what a ten-rows-to-the-view
row took before the top section was added, floored at one frame height so the name and price
stay legible. The graph shrinks with the row; its per-row `price / base_price` range is unchanged.

**`body_average_price` does not survive, and the expectation was wrong.** The column was
nominated first-to-drop *if* the row would not fit, on the reasoning that the pressure at 384 px
would be on the graph's width rather than the column count. Measured with the Shelf column in the row,
over the real 54-good roster at 16 px type (`scripts/verify/goods_table.lua` prints both layouts on
every run):

| Layout | Name column | Names that fit |
|---|---|---|
| **with** body average | 18 px | **0 of 54** |
| **without** body average | 72 px | **33 of 54** |

So the column count was the pressure after all — the graph is only ~2.6 em, and dropping one
text column quadruples the name width. At 18 px no name survives, and elided names like `Agricultur...`
that remain at 72 px are carried by the row's own glyph, which is what makes that width livable. It is kept as a one-line
dial (`ui_state::market_goods_show_body`) rather than deleted, so the call is cheap to revisit.

## 2b. Trades — five sections, and why they are five

**The tab is called Trades** — Ben, 2026-08-29, naming it: *"we should call it Trades"*. It read
the order book until the order book retired with corporation pools (`MARKETS.md` § The shelf
economy); it reads **trade** now (`TRADE.md`): the routes that move goods between markets, the
trade points that pay for them, and the reserve that splits those points between the player's own
routes and auto. The question it answers: **"What am I moving in and out of this market, how much
of my trade capacity do I steer, and what could I be moving?"**

| Section | Read | Columns |
|---|---|---|
| **Trade points** | The acting nation's `trade_points` made on the last pass, its `trade_reserve` as used (clamped to what it makes), and the rest — auto. The reserve field and its **Set reserve** press (`set_trade_reserve`); a warning when the reserve exceeds what is made, or the manual trades ask for more than it covers | `Made X pts · manual Y · auto Z` |
| **My trades** | The acting nation's manual trades (`world::trades`) that **leave or land on the selected market**, in placement order — the order the reserve is spent in. A count of its trades elsewhere; the **Add a trade** fold (good, from, to, points → `set_trade`); the seam's answer to the last trade press | Good · Route (`from > to`, by city) · Pts · `x` (`clear_trade`); units a tick on hover |
| **Automatic Trades** | Every nation's auto-trade cargo in transit to or from this market, one row per owner, route and good, largest first (Ben, 2026-11-09) | Good · Holder · Route · Units; convoys on hover |
| **Potential trades** | **Every route leaving or landing on this market, whatever trade points the acting nation has (Ben, 2026-11-09; both directions Ben, 2026-11-19).** The trade pass's own ranking (`rank_trade_routes`) of routes with this market at either end: only goods trade carries, a source shelf that holds the good under the fair-price ceiling, a margin above `dispatch_margin()` of the source price. **One list**, exports and imports merged, ordered by profit, highest first | Good · **Dir** (`Out` an export from here, `In` an import to here) · With (the other market) · Profit · `+` (fills the Add a trade form, disabled without points at the route's source); buy, sell, haul, margin per unit and profit per point on hover, and why a row cannot be taken |
| **Recent exchanges** | The exchange record filtered to this market, newest first | mo · Good · With · **Revenue** |

**A trade lists under both of its markets.** It leaves one and lands on the other, and the
question is asked standing at either. The player's trades elsewhere are counted, not hidden.

**Automatic Trades lists what auto trade is doing here (Ben, 2026-11-09).** Auto trade is chosen
afresh each tick and no record of it stands (`TRADE.md` § Auto and reserved trade), so what can be
read is its shipments: the convoys in transit to or from this market, folded per owner, route and
good. A convoy does not say which half of the pass sent it, so a route with a manual trade standing
on it counts as manual and is not listed here. A row holds no trade points, so the last column is
units in transit.

**The gate on the third read is: the player owns a building on that body** (Ben, 2026-08-29,
over "an order here", "either", and "any discovered market" — taken for the order book and kept
for the trades that replaced it). Shut, the section says so in words — "You hold no building on
*X*" — because a shut gate and an empty list are different answers.

**Potential trades list regardless of points (Ben, 2026-11-09).** Trade points gate *taking* a
route, never *listing* it: a market where the acting nation makes none still shows every route
that leaves it, each row saying why on hover and its `+` disabled, and the section says so in its
own line. A trade spends the points of the market it leaves, so the points that bind a row are
the nation's `market_trade_points` at the route's **source**: this market for an export, the other
market for an import. Zero there is what disables the row, which also keeps `trade_is_valid`'s
source rule, so a live `+` is never an offer the verb refuses. The gate sits in this surface and not
in `rank_trade_routes`, which the trade pass and the AI scorer share. The restrictions that remain
are not about points: the route has the selected market at one end, and the ranking's own
conditions below hold.

**Imports and exports are one list (Ben, 2026-11-19: *"Trades should show potential imports and
exports. Both from and to this market."*).** Both directions answer the same question — what could
move through here — and sort on the same key, so they merge, highest profit first, and a **Dir**
column (`Out`, `In`) says which end this market is. Two lists would split one ranking in two and
leave the player to compare the heads by eye.

**Profit is the ranking's own figure (Ben, 2026-11-09): margin per trade point**, per-unit margin
× the good's capacity, what one point earns on the route. The column a player reads is the key the
rows sort by. It is an estimate at posted prices, and it is not a realised profit (§ the history
column).

**Potential trades are the trade pass's own ranking, not a second model.** Each row is an offer
from `rank_trade_routes` (`TRADE.md` § Auto and reserved trade) — the ranking auto trade spends by —
asked one destination at a time and kept where this market is the source (an export) or the
destination (an import). So the buy is the
source's **posted** price, the haul is `trade_haul_per_unit`'s, a shelf that holds none of the good
produces no row, and a route whose margin does not clear
`dispatch_margin()` of the source price produces none either: a row is a route the pass itself would
consider. The order is the pass's own — margin per trade point (per-unit margin × the good's
capacity). The read is cached against the econ tick, the player's asset count and the seat, because
pricing runs an A\* on a cache miss.

**The `+` fills the form; it does not trade.** A ranked row becomes a trade only when the player
sets its points and presses Add — points auto would otherwise spend — so the ranking stays one
input among several (`CONCEPT.md` § Player identity).

**The market Selection card is a door onto this tab.** Its **Trades** press opens the ledger
aimed at the selected market, on Trades — the place the retired Dispatch convoy form used to be.

**The history column is REVENUE and the limit is structural.** `stockpile_component` is
`quantities[]` and nothing else, so no cost basis exists anywhere in the model and a margin is
not derivable from a sale. An absent counterparty is **the market**, not "unknown"; the cell
names the side that varies (`to Corix`, `from Marur`) and the hover labels both.

**No item glyph on these tables, unlike the Goods board — measured.** With the glyph reserved,
five columns left the Good and Holder names ~77 px and ~64 px, drawing `Petrol...` and `Far...`:
two goods or two firms sharing a prefix become one string, which is the defect the Goods table's
name column was rebuilt to fix. A glyph does not earn that cost here, where the Goods
board has the room and the name column is the only thing telling two rows apart. The good keeps its
identity **colour** on its name.

**Each long section is bounded and scrolls inside itself.** Measured on the shipped fixture: the
book runs to 24 rows and the exchange read to 120, so laid out end to end the first fills the
column and the other three reads are below the fold on open — and a tab whose headline question
is *what could I be doing?* cannot open on a list of rival orders with the answer three screens
down. Caps are 5 / 5 / 7 / 6 rows against a ~595 px content height, which totals a little over,
so the outer scroller still has somewhere to go.

**Ranking is permitted here**, and this is the one surface where that has been ruled on
explicitly — `CONCEPT.md` § Player identity and Ben's qualification of it the same day.

## 2c. Rockets — trade between the player's own Launchpads

The rule is [`TRADE.md`](../../economy/TRADE.md) § Trade between bodies: rockets; this is its surface.
It sits here because this ledger is where the player manages trade between markets. Unlike the other
two tabs it reads the **whole nation**: a pair of pads is not a question about the market picked above,
so the Body and Market selectors do not filter it.

**One row for each way round between two bodies**, one pad standing for each body (the running one,
else the oldest). Folded, a row is two lines: *from > to*, then **Flies, +N cr** or the one reason none
flies. It opens in place, or on the canvas (`../DRILL_THROUGH.md`), onto:

- **the trip** — round or one way, which the receiving pad's card sets, and the days each way;
- **the load** — each good's units, weight and cost, then the weight against what one rocket lifts;
- **the boost** it needs against the boost the pad holds, red when short;
- **the profit**, its hover splitting cargo, return load, boost and rocket wear;
- **when it launches, or why it does not**;
- **the standing orders** for this pair: each good and its units a month, edited in its row and cleared
  by its `x`, then a good, an amount and **Add**. The same good again replaces its order.

A refused trip shows the figures its quote reached and no others. Every figure is the simulation's own
quote (`quote_rocket_trip`), the one the month's launch executes: the tab works out nothing.

**A station is a row too** (Ben, 2026-12-28): *body > Station, node*, one for each running pad's body and
each of the nation's stations with an orbital market; two at one node are numbered. Its trip is always
round, so there is no way back to list. A trip that stops at a Dock on its way names the station it
refuels at.

Two pads on one body trade with no pad between them, and each is then named by its market's city too.
A pad a standing order names is listed even while it stands idle, so the order can be cleared.

**With Launchpads on fewer than two bodies** there is no pair, and the tab says what is needed: the
technology, the first pad, or a base on another body.

## 3. Lens on open
Arm **`market`** — the per-body price wash keyed to the selected resource — **fixed** across every view, and **disarm it when the ledger closes** (Ben, 2026-10-13; LENSES.md § The other direction). Goods and Trades are both single-market reads that the price wash reinforces, so there is nothing for the lens to follow. The Convoys view that would have wanted a convoy lens has left for its own ledger, which is where that pairing now lives (`trade_flow`, [convoys.md](convoys.md) § 3) — one of the quieter arguments for the split, since a tab strip cannot arm two lenses and the old third tab always got the wrong one.

## 4. Data sources
Most of it is in `w.markets` (`market_component`: `supply[]`, `demand[]`, `price[]`, `base_price[]`, `body`, `centre_tile`) and `market_plot_history` for the 8-quarter series (Ben, 2026-08-29: *8 quarters, not six months* - a short window is too few points to read a direction from). `record_histories` samples once per econ tick and a tick is a month, so the window is 24 samples, 24 of the 192 retained. `price vs base` is `price[r] / base_price[r]`, already to hand. **`body_average_price` is the one new derivation** — mean `price[r]` across the markets on the selected body, which is a walk the surface can do itself.

**Where Trades reads from.** `w.trades` is world state and carries both the player's trades and everyone else's, so My trades is a filter over it. Automatic Trades reads `w.convoys`, less the routes `w.trades` holds. Potential trades is `rank_trade_routes`' own ranking (§ Potential trades are the trade pass's own ranking, above). The history half reads `w.exchanges`, and **through `oldest_first(i)`**: the raw ring's vector order stops being chronological the moment it wraps at 8192 rows, so a reader walking `entries` directly shows history shuffled at the wrap point. What the record does **not** carry is a realised margin — clearing resolves a price and moves quantity without any cost basis to net it against — so the column is **revenue** (`MARKETS.md` § The exchange record), and a profit must not be invented to fill it.

The nation presence row reads `nation_colour(entity_id)` and the set of nations with activity in the market. No convoy data — that left with the view.

`markets.csv` leads with `market_id, market_label, body_id, …`, so each market row is distinct and a Power BI join on body does not fan out. Read the fixture for its row and market counts rather than pasting a figure (see `_critic_notes.md` for why a pasted fixture figure is a liability). `stockpiles.csv` is near-empty by design — the economy drains pools to market each tick — so it is not a market-ledger input, just noted so it isn't mistaken for one.

## 5. Close / toggle semantics
Nav-rail slot-5 icon toggles the ledger open/closed. Re-clicking the **currently-active sub-view tab** (Goods / Trades / Rockets) **closes the ledger** — `nav_button` takes `&open`; it does not collapse to an overview. Switching *between* tabs just changes view. The Body / Market selectors are cross-cutting and **never** trigger the close (toggle-exempt); Remove and the add form are in-view presses. **Close market** (BL-1841 (markets found and close); `MARKETS.md` § Closing a market) sits under the top section on a market centred on the player's ground, and nowhere else: it dims with the refusal on its hover card (a major's capital market, the body's last market, a market a space haul names, ground only occupied). Closing destroys the shelf's stock and the market's trades, so the press expands in place (`DRILL_THROUGH.md`) into what is lost and Confirm / Cancel; while the confirm is open the press is a toggle and folds it. Opening the ledger closes whichever other ledger held the column (accordion, `close_all_panels`).

## Open questions for Ben
- **Default market when none picked.** The ledger falls back to `home_body`'s **first market by ascending entity id**. On a multi-market body, is "first market" the right default landing, or should Prices open on the **highest-turnover** market (more informative first glance)?
- **Lens-follows-view vs fixed.** I have Markets flip the lens to `scarcity` and the other views hold `market`. Confirm you want the lens to *follow the sub-view* here rather than a single fixed lens for the whole ledger.
- **Sparklines or board as the Prices default?** Prices leads on movement (one sparkline per good); the proposed Board leads on per-good **Net** (supply − demand) and the proposed Markets on **Turnover**. Is movement the right first glance, or should the scarcity board come first with the sparklines behind it?
- **Body selector granularity.** Should the Body combo list only bodies with markets (its behaviour), or show all discovered bodies and grey the market-less ones for map-consistency?
