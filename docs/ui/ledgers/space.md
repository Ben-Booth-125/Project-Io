# Space ledger — design Q&A

> **Settles:** the Space ledger's five axes · its views and what each answers · what the ledger
> leaves to the canvases and the Selection band.
> **Not here:** the rules it surfaces (`../../economy/SPACE_ASSETS.md`, `../../military/SPACE_FLEETS.md`)
> · managing a station (`../SELECTION.md` § The station element) · mapping and prospecting
> (`../DISCOVERY.md` § Mapping, then prospecting) · the canvases that draw space
> (`../CIRCUMPLANETARY.md`, `../SOLAR.md`) · the column's geometry (`../LAYOUT.md`).
> **Confused with:** military.md, convoys.md.

**Top question.** *What does my nation have in space, and what can it launch next?*

## Views (one question per tab)

| View | Question it answers |
|---|---|
| **Launch** (default) | What can I launch, to where, and what will it cost? The view heads with the launch pad's boost — *Boost b / cap (up to +r a month)*, banked against the cap and the daily intake, and the **rockets** it holds of its storage, since every launch takes a whole one — under the pad selector when the nation holds more than one working pad (§ Choosing the pad). A class picker (satellite, station core, rover, **Lander**), a destination picker listing orbital nodes with their free slots, the boost a launch there needs and the path's thrust cost, and the quote: the boost the launch spends against what the chosen pad has banked, credits, travel days, crew drawn. The astronauts ready stand under the rockets, and the class picked says how many it needs, in red when the pool is short (Ben, 2026-12-28). Refused launches say why. **Lander** lists the bodies one could found a base on, each with what is still missing; pressing one opens that body's surface and the same order its Selection element carries (`../SELECTION.md` § The body element's orders). |
| **Assets** | What do I have up there? One row per satellite, station and mission: class, node, state (in transit / active / decaying; one in transit carries a progress bar and its days left, Ben, 2026-12-28), upkeep, and whether its node is in comms coverage. |
| **Stations** | Which stations do I hold? An inventory: a row selects that station, and the Selection element manages it. |
| **Prospecting** | What have I prospected, and where can I found a base? A body combo and the chosen body's map of its prospected provinces (§ The Prospecting view). (Ben, 2026-12-02; BL-1798 (prospecting rework); Ben, 2026-12-04; BL-1836 (prospecting body map)) |
| **Crew** | How many astronauts do I hold, how fast are they trained, what does each launch take, and where are they? |

**The Stations view selects; it does not manage** (Ben, 2026-12-02; BL-1792 (station selection
element)). The grid, the module list, the budgets and the templates are the Selection element's
(`../SELECTION.md` § The station element).

**A Prospecting tab joins the strip** (Ben, 2026-12-02). Prospecting comes before founding, and the
province is its unit (`../DISCOVERY.md` § Mapping, then prospecting).

## The Prospecting view

**One body at a time, chosen in a dropdown, drawn as a map** (Ben, 2026-12-04; BL-1836
(prospecting body map)). The view heads with a **body combo**: every body that can be prospected -
any body with ground other than the home world, mapped or not (Ben, 2026-12-05) - ascending, each
item reading *<body> - p of n provinces prospected*. An unmapped body draws dark and its lines say
what maps it. It is a selector
(the toggle rule's exemption): it switches the view's target, the choice holds across frames, and a
body the combo no longer offers falls back to the first body with mapped ground, else the first.

- **The map.** Under the combo, the chosen body is drawn flat, fit to the column's width and
  keeping its aspect. Its **prospected provinces** draw in their ground's terrain colours, with the
  province borders over them; **unprospected ground stays dark** - mapped or not, it shows only the
  body's extent. Prospecting is about which provinces are known, so the map shows exactly those.
  Hovering a prospected province names it; a press on the map opens the body's surface canvas (a
  door, not a toggle), where the deposits read.
- **Under the map, the body's lines:** *p of n provinces prospected*, the regions mapped from
  orbit, the goods its prospected provinces hold, the prospectors line below, and the provinces open
  to a base.

## Prospecting: how, and who

**The chosen body says what is prospecting there, and how to start** (Ben, 2026-12-03; BL-1815
(prospecting tab actions)). Under its map, the chosen body answers "how do I prospect here?":

- **Its prospectors, named.** The nation's active rovers on the body's surface,
  by count — *Prospecting: 2 rovers* — and the rate the nation prospects at there,
  *n provinces a month*, the satellites' share included and named when there is one. The rate
  is read from the prospecting rule, never written into the view, so it follows the rule when the
  rule moves.
- **None there: what to send, and where it comes from.** A rover is launched from this ledger's
  Launch view (class Rover, the body's surface as its destination). The view says so.
- **Ground left, but not mapped.** When every mapped province is prospected, the view says
  prospecting waits for mapping and names what maps: a satellite at one of the body's nodes,
  or an Observatory with the body in coverage. Its prospectors are still named.
- **Done.** A body with every province prospected says so, and names no action.

**Boost is read where it is spent.** A module fit and an upgrade are launches, so each shows the
boost it needs against what the home pad holds, greyed with its wait when short.

## Choosing the pad

**Every working pad is a launch site** (Ben, 2026-12-03; BL-1807 (pad selector)). A nation may hold
Launchpads on several bodies, and boost is banked per pad, so one figure read from the home pad
does not say what the nation can reach. The Launch view answers "which pad do I launch from?"
with a **pad selector** at its head: one row per body holding a working pad of the nation's
(completed, staffed, not idle), the home pad first, each naming its body and its boost banked /
cap. One working pad needs no choice, so a lone pad draws no selector, only its boost line.

- **The boost line, the destinations and the quote follow the chosen pad.** Its body's surface is
  where every path starts, so the destination rows' boost, Δv and days are measured from it; its
  own surface is no destination, as the home surface is not from the home pad; its moons read as
  moons, and so does the body it circles.
- **The Launch press launches from the chosen pad.** Its boost is spent, its body's blockade
  refuses, and the launch leaves its surface (`../../economy/SPACE_ASSETS.md` § Launching). The
  treasury pays as from any pad.
- **The selector is a selector** (the toggle rule's exemption): it switches the launch's origin,
  so re-pressing the lit pad does nothing. Picking another pad clears the chosen destination. The
  home pad is the default, and a chosen pad that stops working falls back to it.
- **A module fit and an upgrade stay with the home pad.** They are the station's launches, quoted
  on the station element, not chosen here.

## Reading the boost

A Launchpad banks boost a little each day (`../../economy/SPACE_ASSETS.md` § Boost), so a launch the
pad cannot yet afford is a wait, not a wall. Every place the ledger quotes a launch — a destination
row, the Launch press, a module fit, an upgrade — shows the boost it needs; a short one is greyed
and says when it will be ready, *ready in ~n days at full intake*. The refusal says the same:
what the pad holds, what the launch needs, and the wait. The wait is stated **at the full intake**:
the pad's draw is booked with the nation's other buys and not kept apart, so a shelf or treasury
that slows the intake is not read back as a figure; the header's hover says a short shelf or
treasury slows it.

## The five axes

- **Sub-levels + default.** Launch / Assets / Stations / Prospecting / Crew; opens on Launch.
- **Lens on open.** None. Space has no map field; the Circumplanetary canvas already draws the nodes.
- **Data sources.** The space-asset store, the station store, the nation's astronaut pool, its
  mapping and prospecting record, the orbital graph (paths, slots), the nation's comms coverage,
  each working pad's banked boost.
- **Toggle / close.** The rail icon toggles the ledger; re-clicking the active tab closes it.
- **What it leaves elsewhere.** A picked satellite or station's own card is the Selection band's
  (`../SELECTION.md`), and a station is managed there; the ledger is the list, not a second card.
