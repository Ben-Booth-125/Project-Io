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
| **Launch** (default) | What can I launch, to where, and what will it cost? A class picker (satellite with its role, station core, crewed mission, rover), a destination picker listing orbital nodes with their free slots and the path's thrust cost, and the quote: the boost the launch spends against what the home pad has banked, credits, travel days, crew drawn. Refused launches say why. |
| **Assets** | What do I have up there? One row per satellite, station and mission: class, role, node, state (in transit / active / decaying), upkeep, and whether its node is in comms coverage. Orders waiting on a signal show as *pending — no signal*. |
| **Stations** | Which stations do I hold? An inventory: a row selects that station, and the Selection element manages it. |
| **Prospecting** | What have I prospected, and where can I found a base? (Ben, 2026-12-02; BL-1798 (prospecting rework)) |
| **Crew** | How many astronauts do I hold, how fast are they trained, and where are they? |

**The Stations view selects; it does not manage** (Ben, 2026-12-02; BL-1792 (station selection
element)). The grid, the module list, the budgets and the templates are the Selection element's
(`../SELECTION.md` § The station element).

**A Prospecting tab joins the strip** (Ben, 2026-12-02). Prospecting comes before founding, and the
province is its unit (`../DISCOVERY.md` § Mapping, then prospecting). What its rows carry is open
as a design question.

## The five axes

- **Sub-levels + default.** Launch / Assets / Stations / Prospecting / Crew; opens on Launch.
- **Lens on open.** None. Space has no map field; the Circumplanetary canvas already draws the nodes.
- **Data sources.** The space-asset store, the station store, the nation's astronaut pool, its
  mapping and prospecting record, the orbital graph (paths, slots), the nation's comms coverage,
  the home pad's banked boost.
- **Toggle / close.** The rail icon toggles the ledger; re-clicking the active tab closes it.
- **What it leaves elsewhere.** A picked satellite or station's own card is the Selection band's
  (`../SELECTION.md`), and a station is managed there; the ledger is the list, not a second card.
