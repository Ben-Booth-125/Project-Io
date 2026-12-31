# Military — design Q&A

> **Working design doc** for the ledger-mockup pass. Strawman answers — Ben revises.
> Menu slot: **rail slot 7** (Ben, 2026-10-27) · Source: none yet (hire lives on the military base's
> tile card, `selection_panel.cpp` § Hire) · Mock table(s): none yet.
> Host: shell fold-out column, ~380px @1720 (derived — `shell_column_width(disp.x)`, 380–460 by resolution).

Asked for by Ben (2026-10-27): *"We can also design the military ledger on the side menu, this will
need to have two tabs, one for recruiting and another for design."* The force model it serves is
`../../military/MILITARY.md` § The campaign force model.

## 1. Top question — the one thing this answers at first glance

**"What force can I raise, where, at what cost — and what is it raised with?"**

It earns a rail slot under `../MENU.md` § Menus are broad ledgers because both halves are broad:
every base the nation holds, and every unit type it may field. MENU.md used to say Conflict had
no broad ledger — true while hiring was one press on one base's tile card, and not once force is
a system with types, costs and kit.

**What it is NOT.** It does not answer "where are my units and how are they doing" — the canvas
counters and the unit and stack cards answer that, and a list of every unit would be a second
surface for the same question. Fronts (BL-1427) will want their own read when they exist; whether
that is a third tab here or the canvas is open question 4. **The army groups are the one list of
force it keeps** (§ Groups): a group spans tiles, so no one counter shows it, and the ledger is
where the player finds it again.

## 2. Sub-levels — views & default

Four views behind a `nav_button` strip, inside `foldout_begin("Military")`.

| View | Answers (one question) | Content |
|---|---|---|
| **Recruit** *(default)* | "What can I raise, where, and what will it cost?" | A **base picker** — the nation's completed military bases, each with its province and the units standing there. Below it, the **roster**: one row per unit type the nation may field (`available_rows`), each one line: its name, its hire price in credits, and a **Raise** press that hires at the chosen base. The row's numbers are its **card**, the name's hover (§ A row's card). What the hire takes is the Raise press's hover (§ What a Raise takes). A type the nation cannot field yet is listed dimmed, its Raise disabled, and **why** (the missing good, or the technology it waits on) is the Raise press's tooltip, so the roster shows the ladder, not only the rungs in reach. |
| **Design** | "What is each kind of unit raised with?" | **Designs, one per land class to start** (Ben, 2026-10-27): each class's **kit slots** with the researched choice in each — infantry's rifles or anti-tank launchers, artillery's guns with drones or anti-armour alongside — what the kit costs per unit, and what the design gives (its soft, hard and hardness). A slot offers only researched kit; a class with nothing researched for a slot fields its base kit. Saving a design makes it the one Recruit raises; units in the field refit to it as kit arrives (BL-1423). Kit opens by military research. |
| **Groups** | "What are my army groups, and how strong is each?" | One row per army group of the player's (`../../military/MILITARY.md` § Army groups), in ordinal order (§ Groups). |
| **Goods** | "What does my army hold, where, and is it buying enough?" | The player's Strategic Headquarters at its capital (`../../economy/MARKETS.md` § The one held stock): the Auto press and the month's cap, then one row per good (§ Goods). |

**Why Recruit is the default.** It is the act the ledger exists for; Design is set once and
revisited when a technology lands.

### Groups (Ben, 2026-11-22)

**The Groups tab lists the player's army groups, one row each, in ordinal order.** A row reads the
group's name (*1st Army*), its units, its men over establishment, the tiles it spans, and the front
its units hold when they all hold one. **A press on the row selects the group**, so the Selection
band shows its card (`../SELECTION.md` § The army group element), and a double press goes to it.
**The pin is the row's last cell**, a toggle under the shared pin rule: its width is reserved
before the row's other cells lay out, so no text runs under it. A pinned group is watched in the
pinned-items list as any pin is (`../LAYOUT.md` § Pinned items).

With no group, the tab shows its heading alone; how to form one is the heading's tooltip ("Select
two or more of your units and press Form group.").

### Conscripts (Ben, 2026-12-29)

**The Recruit tab's land view opens on the conscripts**: how many units stand against the most the
nation may have, and **Raise N**, which calls up all N at once (`../../military/MILITARY.md`
§ Conscripts). N is what the Strategic Headquarters holds goods for, and the press is off at peace, when
none are left to raise and when it holds no unit's goods. At peace with conscripts still standing the
press reads **Disband N** instead, and sends them home (Ben, 2026-12-31). While a call-up is under way a line says how many
are coming and the days to the next (Ben, 2026-12-31). The hover gives why it is off, or
the goods held of those needed, the units and provinces, the strength they fight at against a rifle unit, and what they cost. A
conscript unit is named *Conscripts* wherever a unit is named.

### Goods (BL-1868 (MILITARY_STANDING_WANTS))

**The Goods tab shows the player's one Strategic Headquarters, at its capital.** The table has one row
per military good: the good's item glyph (its name on hover),
**stock**, **target**, **cap**, **max** (the month's limit), the market's **price**, and last month's **in/out** as one cell:
what it bought and what units, refits and hires drew off it. Seven narrow columns fit the shell column.

- **Auto** heads the tab (Ben, 2026-12-19): one press sets target, cap and max for every good the army
  draws, through the verbs the boxes send. What it sets is its tooltip; with no army it is off.
- **Cap at N units** sits beside it: the most the month's buying may cost, in units supplied, with the
  credits it comes to. Blank is no cap. An edit issues `set_army_supply`.
- **The player's table opens blank of settings**, and the *Army supplies not set* alert opens this tab.
- **Max is blank for no limit**; a figure is the most it buys of the good in a month. An edit
  issues `set_shq_limit`.
- **Target and cap are the row's inputs.** An edit issues `set_shq_intake` for that good; a
  refusal changes nothing.
- **Target's hover says what it buys over the target for conscripts** (Ben, 2026-12-29).
- **A stock under last month's draws reads in the loss colour**, and a price at or over the cap
  does too, its hover saying it buys none.
- **Only the player's own SHQ is shown.** A rival's stockpile and settings are private and no
  read reaches them.
- How it works (the haul from the capital, the intake's rate, losing the capital) is the heading's tooltip.

### Explanation is a tooltip (Ben, 2026-10-30)

**The ledger shows controls and data only.** Every sentence that explains — why a Raise is off,
what a heading means, what a tab is for — is the hover tooltip of the control or heading it
explains, never wrapped text in the column.

- **A refusal is the Raise press's tooltip.** Why a Raise is disabled ("Needs steel or iron ore on
  the shelf.", "No military base to raise it at.", "The treasury cannot cover it.") shows on hover
  over the disabled press. When the seam refuses a live press ("Can't afford or supply it."), the
  answer is that row's Raise tooltip too.
- **A row whose goods are short is dimmed (Ben, 2026-11-07).** The Raise press checks the hire's
  goods as its verb plans them, after its credits, so a row the press would refuse never looks live.
  Its tooltip names each short good with what is held and what is needed ("Short of steel (0 of 6)
  and machinery (0 of 2)."). Where the goods' price would take the treasury past its room, it says
  "The treasury cannot cover it and its goods."
- **A result stays a line.** The seam's answer to a press that landed ("Unit mustering.",
  "Wing mustering.") is shown above the theatres, where it was.
- **The empty states' explanation** is the tooltip of their heading and of the site-finder press.
- **The Design tab's intro** is the Design tab's tooltip and each class row's ("Open the designer
  for … Kit choices open as military research lands."); the obsolete toggles' explanation is the
  tooltip of the "Unit types" heading and of each toggle.

### What a Raise takes (Ben, 2026-11-07)

**Hovering a Raise press shows what the hire takes against what the nation holds.** It answers
"can I raise this, and what is short?" A small table: credits, then each good the hire takes (its row's goods and its live design's kit; a military good off the
nation's SHQ, any other off the shelves), each with the amount needed and the amount
held, a short one in the loss colour. Above it, when there is one, the reason the press is off or
why its last press was refused. Every theatre's rows carry it, because every hire buys goods.

### A row's card (Ben, 2026-11-07)

**A row's numbers are the card on its name's hover, not a second line of text.** Hovering the name
of a Recruit row, or a Design tab class row, shows the type, what it is (its land class, or the
missions an air or sea class flies), and the stat grid (§ The stat grid) of what the row raises:
its type with its class's live design kit. A Design row adds that its press opens the designer.
The card is a **freezable tooltip** (`../TOOLTIP.md` § The freezable tooltip): two seconds on, it
freezes and takes the pointer, so each cell's glyph can be hovered for its name. The grid is the
unit card's, because a player choosing what to raise compares by the numbers it will fight with.

### Grouped by theatre (Ben, 2026-10-28; tabs, Ben, 2026-11-02)

**Recruit and Design group their rows by theatre** — **Land**, **Air**, **Sea** and **Space** — as a
row of **theatre tabs** under the Recruit / Design tabs, one theatre shown at a time,
each tab carrying the theatre's name and its count. A theatre tab switches what the view lists, so it
is a selector, not a toggle: re-pressing the active one does nothing (the Recruit / Design tabs keep
the toggle rule). The **Sea** tab lists the four ship classes, the sea pool showing in the header as the
other two do. On Recruit the base picker lists military bases under Land, airbases under Air and ports
under Sea, and a row raises at a base of its own theatre only. Design lists the air and ship classes
beside the land ones; each opens the same full-canvas designer with its own slots (airframe, armament,
avionics; hull, armament, sensors).

**Design has a Space tab** (`../../military/SPACE_FLEETS.md` § A space unit is raised to a design): a
row per space hull, each the door to the space design canvas below.

- **A row is one line** (Ben, 2026-12-03; BL-1819 (space designer tidy)): the hull, and the saved
  design's name when it has one — *Frigate: Lancer*. Its figures (Δv, cargo, firepower, armour,
  hull points) are the row's hover, as a land row's numbers are its card; a hull with no saved
  design is dimmed, and why is the hover.
- **Obsolete follows the land idiom.** Under the rows, **Obsolete designs** lists each hull with a
  saved design as a checkbox, its label the design's name; ticking one marks it obsolete. Recruit's
  Space tab hides an obsolete design's rows behind its own **Show obsolete (n)** checkbox, and a
  shown one reads "(obsolete)", dimmed. Obsolete hides; it does not refuse a raise.

**Recruit has a Space tab** (Ben, 2026-12-02; BL-1800 (space recruit tab)). It raises a space unit
at a **Launchpad**, or at a station with a **Shipyard**. The Shipyard is a mid-game module that
takes its material from space (`../../economy/SPACE_ASSETS.md` § Space stations). A raised unit is
ordered from the space-unit card (`../SELECTION.md` § The space-unit element).

**It takes the land, air and sea layout** (Ben, 2026-12-03; BL-1829 (space recruit table)): a site
picker, one option table, then the hulls under construction.

- **The site picker — "Raise at"**, as land picks a military base: every completed Launchpad the
  nation holds (its place and body, and the boost it has banked), then every station of the
  nation's with a Shipyard (its node, and how many of its Shipyards are working). One is chosen; a
  press picks another. It is a target selector, exempt from the toggle rule, as the base pickers
  are. The tab's count is the hulls.
- **The option table: one line per hull**, raising at the chosen site — the hull's name (the saved
  design's when it has one), its **build days**, its cost in credits, and **Raise** at the right
  edge, as a land row reads. **No Design press**: a design is opened from the Design tab. A hull
  the site cannot raise (a Cruiser at a pad) stays listed, greyed with its reason, as a land row
  not fieldable is. The row's figures (Δv, cargo, firepower, armour, hull points) are the name's
  hover.
- **A greyed Raise carries its reason**, in the verb's own order: no saved design, the hull or a
  module not researched (naming the node), the pad not the body's working pad, the body
  blockaded, a good the shelf cannot sell, too little boost banked, the treasury short, too few
  astronauts. Hovering Raise lists the boost the climb spends against the banked, what the raise
  buys off the shelf (at a Shipyard, the home shelf) and the crew it draws. A refusal from the seam
  is the pressed row's tooltip; a raise taken is the tab's result line, which names its build days.
- **Under construction** — where land shows its mustering units: each of the nation's hulls being
  built, its site, and a bar of its days left (`../../military/SPACE_FLEETS.md` § Raising and
  launching). A hull built but held by a blockade reads so.
- **No candidate** → the tab says **"No Launchpad or Shipyard"**, why as its tooltip.

**Space units are designed on a dedicated design canvas** (Ben, 2026-12-02; BL-1799 (space design
canvas)). It opens from the Design Space tab only: a pad and a Shipyard carry no door to it (Ben,
2026-12-06). § The space design canvas below is its design.

**A wing is ordered from the canvas.** With a wing selected, right-clicking a province assigns the
wing there on its current mission; a province out of range is refused with its distance and the
wing's range. The wing card on the Selection band sets the mission and lists the provinces assigned.

### Ships on the map

**A ship is ordered from the canvas, as a wing is, and stands on it, as a wing does not.** It draws where
it is, a diamond on its water tile with its class's silhouette in its owner's colour and a count where
several share the tile. A press selects a ship and a repeat press walks the ships there. Mustering at
its port's mouth, it is already drawn. **Only what the player's side has found is drawn:** its own ships,
and another nation's on a day its detection finds it (`../../military/MILITARY.md` § Sea, the daily pass)
or on water it holds, so a submarine no one has found is not on the map, and a side with no ship and no
recon wing near sees none there.

**The ship card on the Selection band gives its orders.** Three columns, the wing card's shape: the stat
grid and a line saying what it is doing; the missions its class works; its zone. A mission with no zone is
held on the card until a right-click names one, and the lit mission's press recalls the ship. A rival's
ship shows its class and owner, with every cell a dash.

- **A warship's right-click is a zone.** With a warship selected, right-clicking water adds that sea
  province on its current mission; the hover line says so first, or why not. Land does nothing, so the line
  stays silent over it. The card's list carries each province's x, and "held" where its side holds it.
- **A transport's right-click is a landing.** It has no mission. Right-clicking land orders its landing on
  that tile, the line saying so first, or why not, and that on hostile ground it waits off the coast until
  its side holds the water. Water does nothing. The ordered coast is ringed. **Recall** calls it off, until
  its units are in the surf.
- **The transport's card lists who is aboard, and who may board.** Each land unit the seam would take
  now has a **Board** press beside it, so standing a unit at the port and selecting the transport is the
  whole of it. Why no unit is listed is the tooltip of "Ready to board". Units in the surf are listed under
  aboard, marked.
- **Refit is on the card of any ship.** Enabled lying at the home port with no mission, on an older design.
  The goods it buys are its tooltip, and why it is off when it is.

**A closed port is marked on the map** with a no-entry sign on the port's hex, for anyone's port: a
blockade is public, as the port's trade stopping is.

**A port on a lake raises no ship.** A ship needs sea at the port's mouth, so the Sea tab's rows say
"This port opens on no sea." under that port.

### The empty states

- **No military base** → Recruit says **"No military base"** and offers the Construction ledger's
  site finder pre-set to the military base, because the base is the door to every hire
  (`../../military/MILITARY.md` § The muster interface). Why — every unit is raised at a base — is
  the tooltip of the heading and the press. Nothing on the roster is pressable.
- **A base, nothing affordable** → the roster still lists every type; each Raise is disabled, its
  reason (`rejected_funds`, a missing good) the press's tooltip.

### The designer (Ben, 2026-10-28)

Clicking a **unit type** — a row of the Design tab, or the type name on a unit card — opens the
**designer on the full canvas** (`../DRILL_THROUGH.md`, the full-canvas rung). It answers "what is
this kind of unit carrying, and what can it carry instead?"

- **The unit, centred.** An authored image of the class fills the middle of the canvas, scaled to
  it with its aspect kept: one PNG per land class, `assets/units/<class>.png`, a placeholder until
  the art lands (`tools/art/make_unit_placeholders.py` draws the placeholders).
- **One box per changeable piece of equipment**, placed around the image, each joined by a leader
  line to the point on the unit that piece sits. **The boxes are the class's own slots (Ben,
  2026-10-28)**: a tank shows armament, armour and tracks; foot infantry shows weapon and armour
  (`../../military/MILITARY.md` § The kit has the table). Each class's image carries one anchor
  point per slot, in `assets/units/<class>.anchors` beside the image (one line per slot, image-
  relative), so new art moves its anchors without a code change. A box takes the side of the
  image its anchor is nearer, and hovering it lights its anchor. A box shows the slot, the kit
  fitted and its stat change.
- **Opened, a box lists the slot's kit**, base first: each item with its stat change against the
  fitted item and its goods per unit. **Locked kit is listed, not hidden**: it carries a LOCKED
  badge and names the research node that opens it, and its numbers stay readable, because what
  research would buy is half of what the screen is for. A pick the seam refuses is disabled with
  its reason. Pressing the box again closes its list.
- **The stat grid sits at the bottom right (Ben, 2026-10-29)**, in place of a summary line: the
  design's soft attack, hard attack, defence, breakthrough, hardness, recon and stealth, its kit
  goods per unit, and the class's speed, read-only (speed is the class's alone, Ben, 2026-10-28).
  It is the same grid the unit card carries (§ The stat grid). **While editing, each stat shows its
  change against the live design as a signed delta** — `+12` or `−5` beside the value — for the
  draft, and for the hovered item previewed fitted.
- **A pick drafts; Save commits (Ben, 2026-10-28, NR-1096).** A pick changes the open design's
  **draft** only — the boxes and summary show the draft, and a slot whose draft differs from the
  live design is marked changed. **Save** sends the draft as the class's **one live design**
  (`set_unit_design`, each changed slot); **Revert** drops the draft. Closing with an unsaved draft
  asks to save or discard. The fitted item stays disabled in its list ("Fitted"), since the slot is
  a one-of-n selector. Once saved, new hires are raised with it, and units already in the
  field take it by refit (§ Design above; `../../military/MILITARY.md` § The muster interface,
  "Refit to a newer type"). The summary counts the units in the field still on an older design;
  their unit card offers the refit.
- Closing the designer (the toggle rule — the press that opened it — its return control, or
  Escape) returns to the ledger or card it was opened from, which the takeover never covered.
- **Closing the ledger closes the designer (Ben, 2026-10-30).** However the Military ledger closes —
  its rail icon, the active tab's re-press, another ledger opening — an open designer closes with
  it, through the same close catch: an unsaved draft asks Save or Discard first. A designer opened
  from a unit card while the ledger is shut is not the ledger's, and stays.

### The space design canvas (Ben, 2026-12-02; BL-1799 (space design canvas))

A **full-canvas takeover** (`../DRILL_THROUGH.md`, the full-canvas rung), the rung the designer
above takes, keyed by space hull. It answers "what is this hull carrying, how far will it go, and
what can it carry instead?" It opens from a Design Space row only; the pad card and a Shipyard
station carry no door (Ben, 2026-12-06). The press that
opened it closes it; so do its return control, Escape and the ledger's close.

- **No hull picker** (Ben, 2026-12-03; BL-1819 (space designer tidy)): the Design Space rows
  already list the hulls, so the canvas carries one header — its title, naming the hull — and the
  hull is switched from the ledger. A hull not researched still opens, its node named under the
  drawing.
- **The hull, drawn, with its slots on it.** The hull is a schematic across the left of the canvas
  — engine bell at the stern, body, nose. Its slots sit on it stern to bow: drive, tanks, then the
  payload — armour and armament on a frigate or cruiser; a debris arm
  on a tug. Each slot is a box naming the module fitted, or "(empty)"; a box whose draft differs
  from the saved design is marked changed. The hull's own mass, hull points and crew, and whether
  it launches from a surface, sit under it.
- **A box press opens its module list** at the right, a toggle: the lit box folds it. Each module
  fitting that slot and hull is a row: its figures (mass, and the exhaust, tank, cargo, berths,
  firepower, armour or hull points it adds), its Δv change against the fitted module, and its kit
  goods. **A module research has not opened is listed, greyed, with the node that opens it.** The
  slot is a one-of-n selector: the fitted row is lit and re-pressing it does nothing.
- **The stats, live**, in a strip under the hull: **Δv empty** (a full tank, an empty hold) and
  **Δv laden** (a full tank and a full hold), **mass** dry and with a full tank, **upkeep** a
  month; then tank, cargo, berths, crew, firepower, armour, hull points, and the kit goods one
  unit is raised with. Hovering a module row previews the design with it fitted.
- **A pick drafts; Save commits.** A pick changes that hull's draft only. **Save** makes the draft
  the hull's one saved design (`set_unit_design`); **Revert** drops the draft. Save is disabled,
  with its reason, until every slot holds a module and every module is researched. One draft is
  kept per hull for the session, so leaving the canvas loses nothing and asks nothing; units
  already raised keep the design they were raised to.
- **A design has a name, given at Save** (BL-1819). A name field sits beside Save, holding the
  saved name; editing it is a change Save commits with the slots, and Revert drops it. A blank
  name leaves the design reading as its hull. At most 32 characters. The name is the nation's,
  saved with its designs.

### The stat grid (Ben, 2026-10-29)

**Every stat a land unit fights with, in one grid.** It answers "what is this unit, in numbers?"
and is the one grid the unit card and the designer share, so the two cannot disagree.

- **Cells.** HP, readiness, morale; food, ammunition, equipment and, for a fuelled vehicle, fuel
  (the carried stocks); soft attack, hard attack, defence, breakthrough, hardness; recon, stealth;
  speed.
- **Layout (Ben, 2026-10-30): labelled bands, at most three cells a row.** Four bands, each named
  at its left: **Condition** (HP, readiness, morale), **Supply** (food, ammunition, equipment,
  and fuel for a unit that carries it — a fourth cell on a second row; none for one that carries
  none),
  **Combat** (soft attack, hard attack, defence, breakthrough, hardness) and **Field** (recon,
  stealth, speed). A band holds at most three cells a row, so Combat wraps to two rows. A cell is
  the stat's **icon on the left and its value on the right** (glyphs in `../ICONS.md`); the stored
  stats carry a thin bar beneath in the canvas counter's colours.
- **Names live in the tooltip (Ben, 2026-10-30).** A cell carries no text label. Hovering it shows
  the stat's name and one line on what it does (`../TOOLTIP.md`).
- **A stack shows its averages (Ben, 2026-10-30).** With a unit group selected (`../SELECTION.md`
  § The unit group element), each cell shows the group's mean, with its lowest-to-highest range in
  smaller type beneath.
- **On the unit card** the grid takes the width beside the unit's portrait on the Selection band
  (`../SELECTION.md`) — the class image on the left, the grid filling the rest.
- **In the designer** it sits at the bottom right, design stats only (a design has no HP or stocks),
  with the signed deltas of § The designer.
- **A rival's unit (Ben, 2026-10-29)** shows nothing until it is **seen**: in a battle with one of
  the player's units, revealed by recon, or **sighted** — one of the player's units stands on a
  tile beside it, the six hexes a march crosses (Ben, 2026-11-27). Seen, it shows its design stats
  and its **condition** — HP, readiness and morale (Ben, 2026-11-27). Its stocks stay hidden
  (BL-068); unseen, every cell reads "—".
- **What the cells read (reading, BL-1454).** HP is the unit's men, its bar men over establishment;
  readiness, morale and the three stocks are percentages of full, each barred. Combat and recon
  and stealth are the unit's own numbers (`unit_land_stats`: its class plus the kit it recorded,
  attacks and absorbs scaled by its type's quality), so a card can read above the designer's
  unscaled numbers for the same class. Hardness is a percentage. Speed is the class's **days to
  cross one plains tile** (`march_days_per_tile`), so fewer is faster; it carries no delta. The
  stored stats' bars use the counter's colours for HP and readiness, the card's blue for morale,
  and one colour per stock (`palette::unit_food`, `unit_ammo`, `unit_equipment`, `unit_fuel`).
- **The bought share and the empty tank (BL-1679, fuel on the stat grid).** Each stock's hover
  names its **bought share** — the share of its goods its SHQ supplied last month, a group's mean
  (`../../military/MILITARY.md` § Carried supplies); a cell is too narrow for a second figure. A
  fuel cell at none says the tank is empty and the unit cannot march until fuel arrives, and a
  march refused for it says so on the status line.
- **Seen, as read today (reading, BL-1454).** A rival's unit is seen while it stands in a live
  battle opposite one of the player's units, or while the last air day revealed it to the player's
  nation (`world::air_revealed` — the player's air superiority or a recon wing over its province;
  `../../military/MILITARY.md` § Air). Both are the present, not a memory: once the battle closes
  or the air moves on, it reads unseen again (open question 6).
- **On the unit group card** the grid sits between the counter and the unit rows, the group's
  means with the range beneath. A rival group's internals read "—"; its design stats are the
  means of the units seen.
- **Air wings (reading, BL-1454)** use the same grid with the wing's own numbers, in three bands:
  **Condition** (HP, morale, supply — a wing carries no stocks, so its upkeep share stands in
  Condition, and a drone's morale reads "—"), **Combat** (air attack, soft attack, hard attack,
  strategic — four cells, so it wraps) and **Field** (recon, range). HP is the wing's points now,
  barred against full; strategic is a percentage of a building's condition a day. The wing card
  carries it in its left column. A rival's wing shows the grid with every cell "—". **The air
  designer** shows HP at full under Condition (the airframe changes it), then Combat and Field,
  each with its delta.

## 3. Lens on open

**None by default.** A strawman worth weighing: with Recruit open and a base chosen, the canvas
highlights **that base's tile** and the reach field it can supply (`../../economy/LOGISTICS.md`
§ The reach field) — where a unit raised here can stand and stay supplied. It is a mode of the
recruit flow, as the placement lens is of the build flow, not an `overlay_mode`.

## 4. Data sources

| Read | Source |
|---|---|
| Bases | the nation's `military_base` buildings, completed (`ticks_remaining <= 0`), not decommissioned |
| Roster rows | `available_rows(world, nation, campaign_roster_band_for(era))`, plus the full table for dimmed rows |
| A row's numbers | `unit_land_stats` / `land_class_stats` (`src/world/unit_roster.hpp`) |
| Hire price | `hire_base_cost + hire_cost_per_power x power_mod` (`scripts/economy.lua` § military), plus the shelf draw per gated axis |
| Raise | the existing `hire_unit` verb — the ledger is a door onto it, never a second hire path |
| Goods | the viewing nation's own `world::shqs` (`shq_markets_of`, `shq_of`; `src/world/shq.hpp`) and the market's posted price; an edit is the `set_shq_intake` or `set_shq_limit` verb; the purse is `shq_supply_units` / `shq_supply_cost`, set by `set_army_supply` |
| Groups | `world::army_groups` and each unit's `army_group` (`src/world/army_groups.hpp`); members derived, ascending id |
| Design rows | the player nation's live design per class — `design_of` / `design_stats`, the kit catalogue and its lock (`src/world/unit_designs.hpp`); a pick's refusal is `unit_design_check` |

## 5. Toggle / close semantics

Standard: the rail icon toggles the ledger; re-clicking the active tab closes it; switching tabs is
a view change. Any close of the ledger also closes the unit designer (§ The designer). The base picker is a target selector (exempt from the toggle rule, like the body
and market combos). **Raise is a press, not a toggle** — it has no active state.

## Settled (Ben, 2026-10-27)

- **Slot 7**, where the reserved Corp. Strategy stood; Corp. Strategy retires.
- **Design is kit per class, made from researched kit.** *"Design will be more useful as military
  tech is researched, i.e. better weapons, munitions and armour divisions need to have their kit
  researched and units designed before deployment. We can also swap things like rifles / RPGs, and
  artillery units can field drones / anti-armour alongside artillery."* Reading A, extended with
  swappable slots — not templates (B) and not a free designer (C).
- **Raising takes time**: a muster queue at the base, shown on Recruit like Construction's queue.
- **Fronts live on the canvas**, not in this ledger.
- **Manpower shows in the header** (Ben, 2026-11-02; on Recruit before, Ben, 2026-10-30): the
  header's top right reads each theatre's recruit pool (`../HEADER.md`), so Recruit carries no pool
  strip of its own; a Raise the pool cannot fill still says why in its tooltip
  (`../../military/MILITARY.md` § Recruits).

## The questions as they were put

1. **Which rail slot?** Slots 7 (Corp. Strategy) and 8 (Diplomacy) are reserved and disabled.
   Strawman: **Military takes slot 7**, after Convoys — force follows supply in the curated order —
   and Corp. Strategy, whose subject retired with the corporations, leaves the rail.
2. **What does "design" mean?** Three readings:
   - **A — kit per class (strawman).** Each land class chooses its equipment generation; the class
     fixes the role. Small, legible, and what MILITARY.md § Land — the classes currently says
     ("a class × equipment generation, never a free design") — but that line was my recommendation
     (research note § 11), not your ruling.
   - **B — templates.** A unit is a named mix of classes (say, two infantry, one armour, one
     artillery) that is raised and fights as one counter. Closer to a division designer; it needs the
     resolver to fight a mixed unit, which it already can (a counter is a group of combatants).
   - **C — a free designer.** Choose chassis, weapon and armour, and the stats follow. The deepest,
     and the one the research note flagged as a skill wall in comparable games.
3. **Is hiring instant?** Today a hire places a unit at once. A muster time (the Force branch's
   quest *Proven Readiness* already promises "muster time -20%") would give
   Recruit a queue like Construction's.
4. **Where do fronts live** once BL-1427 exists — a third tab here, or the canvas only?
5. **Manpower.** Answered (Ben, 2026-10-30): Recruit heads each theatre with its recruit pool; moved to the header (Ben, 2026-11-02).
6. **Does a sighting last?** (BL-1454.) The stat grid reads a rival's design stats while its unit
   fights one of the player's in a live battle or the player's air reveals it, and "—" again once
   neither holds. Should a sighting be remembered — per nation, per unit or per design? That needs
   a saved per-nation record.
