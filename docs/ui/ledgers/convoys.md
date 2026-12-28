# Convoys — design Q&A

> **Working design doc** for the ledger pass. Ben, 2026-08-29: *"I think we can make convoys into
> a ledger of its own."* · Source: currently `src/ui/market_ledger.cpp` (the Convoys view) ·
> Menu slot: `rail slot 6 "Convoys"`, directly after Market (Ben, 2026-08-29) ·
> Host: shell fold-out column, ~380 px at 1280 and 384 px at 1920 (`shell_column_width`).
> Authority for the mechanism: [`SUPPLY.md`](../../economy/SUPPLY.md). This doc is the surface.

## 0. Why it leaves the Market ledger

It was never a market question. `MARKETS.md` owns clearing, price resolution and the order book;
a convoy is **cargo in transit** and belongs to `SUPPLY.md` — *"Logistics is the road, Supply is
the traffic."* Hosting it as the Market ledger's third tab put a logistics read behind a market
door, and the tab strip was the only thing relating them.

The flattening is what forced the question. Ben's Goods table and Trades rework each want the
column's full height; a third tab answering a different system was the piece with somewhere else
to be.

## 1. Top question
**"What is on its way, and what is it costing me?"** One row per convoy in flight: origin →
destination, the resource and quantity, a progress bar with its ETA in **mo**, and the haul cost
already paid. Held convoys and stalled convoys say so on the bar rather than in a separate list.

## 2. Sub-levels — views & default
**One flat view.** There is no second question here yet. Candidates if it earns one later:
*Routes* (the lanes the player runs, aggregated, with cost per unit delivered) and *History*
(what arrived, when, and what haulage ate) — both wanted, neither backed by a store today.

**A cargo that leaves the list unarrived states why (LOGISTICS.md § 7).** Above the rows, under a
**Lost** heading, each cargo of the player's that was cut, raided or refused stays for a few ticks,
newest first: what it was, and who took it, "an unseen raider" where the owner has not found the ship.

### Space journeys
**Rockets and Landers head the list** (`TRADE.md` § In flight), soonest landing first: what it is (a
round trip coming back reads *Rocket, going home*), a line for each good aboard, *from body → to
body (Space)*, the bar with its days left, and the **day it lands**. One that is held off says
**waiting** on the bar and why beneath it — its escort is fighting, a blockade, the Launchpad it is
bound for gone or not running — and promises no day. Its days are the flight's own, counted hop by hop.

**A rocket or Lander destroyed on its way** is listed under **Lost**: from where, to where, at which
orbital node, with how much aboard. It stays ninety days, the last eight at most, and raises the alert
strip's *Rocket lost* until this ledger has shown it (`../LAYOUT.md` § Alert strip).

**A rover travelling to another body is in flight, and the ledger shows its journey day by day**
(Ben, 2026-12-03; BL-1830, rover journey progress: *"show the progress of the journey for rovers
day by day … the same as cargo later on"*). Everything the nation launches gets the same row while in transit
(Ben, 2026-12-28: satellites and station parts too), at the head of the list: **what it
is**, then *from body → to body (Space)* on a wrapping route line, a
progress bar at its share of the journey carrying the **days left**, and the launch cost
already paid when it had one. It leaves the list the day it lands. The heading count, *N in flight*, counts it.

The row reads to the day without a field of its own. A space transit is written in econ ticks
([`SPACE_ASSETS.md`](../../economy/SPACE_ASSETS.md) § The orbital graph): it departs at the tick
last stepped and lands at the month's close that reaches its arrival tick, so its journey is
(arrival − departure) months — at least one. The world's day cursor inside the running month
turns that into days:

- **journey** = (arrival tick − departure tick) × days per tick;
- **travelled** = (ticks stepped since departure) × days per tick + days of this month passed;
- **days left** = journey − travelled; the bar's share = travelled ÷ journey.

This is the share the Circumplanetary canvas draws a transit at, counted in days. The day a launch
left within its month is not recorded, so the month counts from its first day: a row may open a few
days along, never behind. Its days left reach zero on the day its last month closes, and the
rover lands at that close; should the row be drawn at zero, the bar reads *lands today*.

**It is a form, not a rover feature.** The row is a *space journey*: what travels, between which
bodies, how far along, how many days remain, what sending it cost. Rovers are its first filler;
space cargo fills the same row from its own store and draws it the same way. It has no press: a
rover in transit has no verb to hold or recall it.

**Cross-cutting selector (NOT a view, toggle-exempt):** none at first. The Market ledger's Body
and Market combos do **not** come with it: a convoy is a route between two places and is not
scoped by the market you are looking at, which is part of why the tab sat oddly there.

## 3. Lens on open
Arm **`trade_flow`** (Ben, 2026-11-22: *"wire the convoys tab to the trade flow lens"*) — the
lens convoys draw under (LENSES.md § Trade-flow lens, "Convoys draw under it") is the map twin
of this list, and the ledger and the canvas then answer the same question in two registers. This
is the pairing the Market ledger could never offer from a tab, since opening it armed the price
wash instead. Closing the
ledger **disarms** it, as the Market ledger's does (Ben, 2026-10-13; LENSES.md § The other direction).

## 4. Data sources
The convoy list (`SUPPLY.md`: cargo, dispatch, cost, arrival), `price_convoy_leg` /
`commit_convoy` for the cost figures, and `LOGISTICS.md` traversal cost for the route. A space
journey row reads the space asset store (`SPACE_ASSETS.md`: transit origin, departure and arrival
ticks, launch cost) and the world's day cursor. All world
state; no new plumbing for the surface itself.

## 5. Close / toggle semantics
Standard rail-slot ledger: the icon toggles it open/closed, and with one view the icon is the
whole toggle. It draws `icons::convoy` — the marker the canvas already uses for cargo in transit,
so slot and canvas share a silhouette (`ICONS.md`). Opening it closes whichever other ledger held
the column.

## Known defects it inherits, both visible in the 2026-08-29 capture
- **Destinations clip.** `Huhaidar -> Kua Sua…` and `Huhaidar -> Sus Kha…` overrun the column
  edge. Same family as NR-709, which has now bitten four surfaces. The route takes its own line
  and **wraps** — the fold-out column is `LAYOUT.md` container 1, whose policy is wrap, so a
  destination name is readable in full rather than elided.
- **`Agricultural Produce x0` is a FORMATTING defect, not a dispatch one — measured, not
  argued** (`tools/verify/convoy_cargo_census.cpp`). It was worth measuring, and the measurement
  overturned the premise this list was written with.

  No convoy is committed empty, by construction: a trade's shipment (`commit_trade_shipment`,
  `../../economy/TRADE.md`) sends nothing unless the quantity it can buy and pass is strictly
  positive. Over the real generated world the census found **1669 dispatches and zero with an
  empty hold**.

  What was wrong was the row. `cargo_qty` is a **float**, and the row printed it with `"x%.0f"` —
  which renders every cargo below 0.5 as `x0`. **4.6% of real convoys are below 0.5** (measured
  minimum 0.0097 against a median of 5.62), so a 0.3-unit convoy and an empty one drew the same
  six pixels. The display was not "reporting what it was given"; it was rounding it away. The
  quantity is now formatted in tiers against that measured distribution, with an explicit
  `<0.01` floor, so a convoy carrying something can never read as carrying nothing.

## Open questions for Ben
- ~~Does it earn a rail slot, and where?~~ **Answered** (Ben, 2026-08-29): *"give convoys a slot,
  put it after market."* Slot **7**, directly after Market, taking the rail to fourteen and
  shifting Corp. Strategy down to 8. That placement keeps the commercial run of the rail together
  — Market, Convoys (Acquisitions, which led it, retired with the buyout, Ben 2026-10-23) — while giving the logistics read its own door and its own
  lens. See `MENU.md` § Scope-widening names.
- ~~**Is `x0` a defect?**~~ **Answered by measurement** (see above): it is a formatting defect in
  the row, not a supply-layer bug. Dispatch cannot commit an empty convoy — 1669 dispatches, zero
  empty holds — and `"%.0f"` was rounding the 4.6% of convoys carrying less than half a unit down
  to `x0`. The invariant is now asserted by `convoy_cargo_census`, so a real empty dispatch would
  fail a check rather than reappear as a display puzzle.
- **Do Routes and History earn views**, and does History need the per-arrival record that
  `MARKETS.md` § Trades notes is also missing for realised trades? The two gaps are the same
  shape — an aggregate loop that retains no per-event row — and might be worth closing together.
