# Nation overview (slot 1; formerly Corporation) — design Q&A

> **Two surfaces shared the word "Corporation"; one survives, re-subjected to the nation.**
>
> - **Slot 1** is the ledger `src/ui/corporation_dashboard.cpp` draws. It asks **"How well am
>   I doing?"** and holds **the Balance card and a Standing section**. Balance is a verdict line ("±X/mo, treasury Y") over
>   horizontal bars — the month's earnings against its expenses stacked by flow — with the
>   month's net beneath it. It is about the **player's own nation's** money, not the rival
>   field (re-subjected, Ben, 2026-10-23: the corporation is retired and a building's money is
>   its nation's treasury's — `docs/politics/NATIONS.md` § What a nation owns). Owned by
>   `BL-248` (corporation dashboard roll-ups) and `BL-691` (corp: how am I doing). See § Slot 1.
> - **Slot 8** (Diplomacy) hosted a **corporation stance ledger** (`src/ui/corporation_panel.cpp`).
>   It **retires** with the corporation (Ben, 2026-10-23) — see § Slot 8, retired.

> **Working design doc** for the ledger-mockup pass (Power BI). Strawman answers — Ben revises.
> Menu slot: `nav rail slot 1` · Source: `src/ui/corporation_dashboard.cpp` · Mock table(s): `cashflow.csv`
> Host: shell fold-out column, ~380px @1720.

## Slot 1 — the Nation overview

> Source: `src/ui/corporation_dashboard.cpp` · Host: shell fold-out column.

**Top question: "How well am I doing?"** — and that question is why the surface holds **one
card**. It carried four roll-ups, and three of them were answered better somewhere else:
Production and Workforce by the Construction ledger's Buildings tab, which holds the estate
*and* the per-building levers; Trade by the Market and Convoys ledgers. What is left that only
this surface can answer is how well the player's nation is doing, and the honest answer to that
is **money** (Ben, 2026-08-29).

**The card is Balance**, and it is a **sub-header inside the ledger**, not a competing surface
name (Ben, 2026-08-29). It shows its content **at rest**: a verdict line (`±X/mo, treasury Y`)
carrying the full-canvas control alone — there is nothing to expand in place when the card
already draws its chart — then the chart, then the month's net, and a force line when the
nation fields units.

**The chart is two horizontal bars sharing a left edge (Ben, 2026-11-05).** Earnings on top — what the nation's
buildings sold, plus the tariff and the tax that return to the treasury (`NATIONS.md` § 2); every
outflow of the nation's monthly return stacked on the bar below — **Inputs, Military goods, Launch goods, Trade
losses, Haulage, Maintenance, Wages, Upkeep, Space** — each segment its own shade, naming itself and its figure on hover. **Military
goods** is what the nation's Strategic Headquarters bought this month (Ben, 2026-12-23), drawn out of Inputs. **Launch goods**
is what its Launchpads bought for boost and rockets (Ben, 2026-12-24), drawn out of Inputs likewise. **Trade is
one figure (Ben, 2026-12-28)**: what its trades' goods sold for where they landed, less what its trades bought to
ship, their haulage and the tariffs its cargo paid abroad. It draws as **Trade profit** on the earnings bar when
trade made money that month and as **Trade losses** on the expenses bar when it lost money, never both, and its
hover lists the four parts. **Tariffs** on the earnings bar is what foreign cargo paid the nation.
**Haulage** is moving the buildings' goods and the army's supplies, and its hover splits it between the two. **Upkeep** is the
garrison's pay (Ben, 2026-11-07). It keeps its own segment rather than folding into Wages because a
standing cost buried inside Wages is a term nobody can tune against: the player cuts it by disbanding
a unit, not by the labour dial. **Space** is every space charge — the upkeep of satellites, rovers,
stations and space units, and the rations and depot propellant stations buy — drawn out
of the return's `upkeep` for the same reason (BL-1790, space upkeep
line; `FINANCE.md` § Surfaces): the player cuts it by letting an asset go. Its hover lists each
class's monthly sum. The former
**Interest**, **Levies** and **Subsidies** segments have no subject (Ben, 2026-10-23): a nation
never runs into debt, the extraction levy retired, and no nation pays another's industry.

**A zero flow is absent from the stack, not drawn flat.** That rule lives in the **shared
drawer** (`ui::charts::draw_stacked_columns`) rather than in a fork of it — the building card's
Revenue / Expenses graph is the same arithmetic over `building_profit`, whichever way it is drawn:
two surfaces that cannot come to disagree.

**Standing (Ben, 2026-11-05).** Under Balance, the nation's rank among nations on **GDP, market share,
reach and total force**, so the card can say how strong the nation is relative to the rest. A rival's
treasury stays private (`../../economy/FINANCE.md` § Disclosure).

**Vertical budget.** The chart takes the host's own remaining height, less the lines that
follow it. That is the point of the card: the resting column used to be four verdict lines over
roughly 700 px of empty column at 1920×1080, and the space is now the answer rather than the
complaint. The column is ~380 px at 1280 and 384 px at 1920 (`shell_column_width`) — the
difference between the two resolutions is all vertical, so no extent here is a literal.

**The overlap with the Budget ledger is explicitly ACCEPTED** (Ben, 2026-08-29): *"This is
called the 'Corporation' ledger, it just has that 'Balance' sub-header. If the data is in both
places, that's fine. We can revisit the 'Budget' ledger later."* That is a deliberate relaxation
of this doc set's one-question-one-home line, taken for these two surfaces and dated — not a
general licence to duplicate, and not an oversight for a later sweep to clean up. With both
surfaces now reading the one treasury, the overlap is wider than when it was accepted.

**Deferred by name, not forgotten:** research points, score and other heuristics —
*"we will revisit this once core gameplay is established"* (Ben, 2026-08-29). Several have no
store behind them at all: there is no score in the model, and research points are
the nation's (`docs/economy/RESEARCH.md` § Who holds technology).

**Toggle semantics.** The rail's slot-1 icon toggles the ledger. The card's one control is the
full-canvas `›`; the takeover's return control folds it back, as does Esc. There are no
sub-view tabs, so the toggle rule's tab clause has no subject here.

## Slot 8 — the corporation stance ledger, retired

**Retired (Ben, 2026-10-23).** It asked *"who am I standing with, and against?"* over the named
field of corporations: Friends / Hostile / Neutral groups, each row a firm's name and disclosed
capital, with an action strip of corp-to-corp stance presses, and it proposed arming the
Corporation lens. With no corporations there is no field to stand toward, no capital to disclose
and no lens to arm (`docs/GLOSSARY.md` § Corporation; `../LENSES.md` § Corporation and Company
lenses — retired).

**Whether slot 8 hosts a nation-grain diplomacy surface is open**, as it was before the
retirement; this doc does not design one. `docs/politics/RELATIONS.md` owns which relations
exist between nations.
