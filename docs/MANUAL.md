# Project Io — User Manual

> **Settles:** what the game asks of a player arriving cold · how to start a campaign · what each
> control does · which doc owns each system.
> **Not here:** why a system is designed the way it is (its authority doc) · how the game should
> feel (CONCEPT) · how a surface is arranged (ui/LAYOUT).
> **Confused with:** CONCEPT.md, SYSTEMS.md, ui/LAYOUT.md.

## Preface

Project Io is a single-player grand strategy game about running a **nation** in a
procedurally generated world that opens in 1960. You govern the state, and you build and run every
building on its ground. You find the ground worth industrialising, you build on it, and you fight for it when
you must.

This manual is for two readers. If you are **playing**, sections 1 through 4 are yours — what the
game is, how to start, and every control. If you are **building** it, section 4 maps each system to
the document that owns it, so you can find the authority rather than guessing from the code.

The project is solo-developed in C++ with Lua scripting. It began as a near-future space game; that
arc was parked on the `era/space` branch and tag `space-arc-parked` (Ben, 2026-08-12, NR-177), and
returns into the product as its next milestones (Ben, 2026-11-10; `docs/development/ROADMAP.md`
§ The industrial arc's milestones).

---

## 1. What the game is about

### 1.1 The premise

The world is generated from first principles: a star, a planet, its chemistry and weather, its
continents, its rivers, its peoples, and the centuries of settlement and war that leave it looking
the way it looks when you arrive. Nothing is hand-authored. Every nation, city and person has a name
coined from its own culture's sound system, and none of them is drawn from Earth.

You arrive at the campaign epoch as a major nation with territory, industry, a force and a
treasury. The world's polities want things from each other that they cannot take alone. That gap is
your business.

### 1.2 The player

You are a **major nation**, chosen from the majors when the campaign begins, and you own every
building on its ground. There are no corporations: every nation owns the industry on its own ground
(Ben, 2026-10-23). Three things follow from that, and they are the design's spine:

- **At home you legislate.** Your budget, your tariffs and your law are levers you pull. Abroad they
  are conditions your trade operates inside: route around them or price them in.
- **You raise your force; you do not manufacture it.** You muster your own units, and their
  equipment is bought off the market's shelf, made by your own works or another nation's.
- **You build to industrialise.** Your buildings extract, refine and sell, and the machinery you
  build is your nation's road to space. You build only on your own ground, and nothing builds there
  for you.

You answer to two parties: other nations and your population.

### 1.3 The loop

> **Buy → sell → build → contest.**

Find ground worth industrialising and build on it. Sell what it produces, and spend the proceeds on
reaching further. Force is bought, not made, and it is how you contest ground that a rival or a
nation will not give up.

### 1.4 The three pillars

Everything in the game is meant to justify itself by feeding one of three things.

**Trade.** A live economy of extraction, refining, transport and price. Markets clear every tick
against real supply and demand; prices diverge by geography and converge along trade routes. You
buy equipment and provisions here, and you sell what your holdings produce.

**Conflict.** Force is expensive, slow to move, and decisive when it arrives. Battles resolve
against unit class, formation doctrine, terrain, supply state and season. Supply lines are the real
constraint: reach far enough and your army arrives too thin to win.

**The world that connects them.** Distance, terrain and politics are not scenery. A mountain costs
roughly twice a plain to cross, a cold border makes a convoy dearer, and a frontier ground down
over decades eventually gives.

### 1.5 Winning, and losing

**There is no win screen and no lose screen.** The game does not end; your position gets better or
worse.

Losing is progressive and it is a spiral rather than an event. Lose ground and your income falls.
With less income you can afford less upkeep and less force, which loses you the next piece of
ground. A nation can bleed out this way without ever losing a battle it could not have won. It is
gone only when it holds no territory at all.

The escape is the same as the trap, run backwards: stop reaching for what you cannot hold, hold what
you have, and rebuild. That is a real strategic choice with a real cost in time.

### 1.6 Time

The simulation advances in **months** — a tick is one month of campaign time, twelve to a year.
Between ticks the game runs in real time, so you can look around, read ledgers and give orders
without the world moving under you.

You control the clock directly: pause with `Space`, and set the speed tier with `1` through `5`.
Pausing is a legitimate way to play; nothing is hidden behind reaction speed.

---

## 2. Getting started

### 2.1 Starting a campaign

From the main menu, **New Game** opens the world's setup. You set *preferences*, not parameters:
how abundant the world's resources are. The one exception is the
nation count: before the world is built you choose how many nations it ends with (up to 40) and how
many are **majors** (up to 6), and the history will arrive at exactly those numbers. The world is then generated
in visible stages — planetology, continents, tiles, rivers, population, history, nations, roads,
charter buildings — each stage a deterministic consequence of the one above it.

The **seed** is an 8-digit hex value. You can roll it, type one in, or copy the current one. The
same seed and the same preferences always produce the same world; this is guaranteed, not
incidental.

Generation then runs the world's history from **2400 BCE to the campaign epoch of 1960**: a
first pass of 3,600 years — the migration, then the empires — and after it the exploration and
industrial ages, simulated on the same engine. It hands you a world with settled peoples, borders
drawn by centuries of war, and cities where the ground actually rewarded building one. The homeworld is a **312 × 145 hex grid — 45,240
tiles**, of which roughly 18,000 are land.

### 2.2 The screen

| Region | What it is |
|---|---|
| **Canvas** | The main view: the planet's hex tile surface. Where you look, select and build. |
| **Icon rail** (left) | One glyph per ledger. Clicking a glyph opens its ledger; clicking it again closes it. |
| **Minimap** (bottom right) | The rung one step out from the main view, and the way back up the zoom ladder. |
| **Lens bar** (under the minimap) | Map overlays. One click applies a lens; clicking the active one clears it. |
| **Selection band** (bottom) | Detail on whatever is currently selected, and the actions available on it. A live battle of yours selects ahead of everything else, as a battle card. |
| **Time column** (top right) | The clock, the pause control and the speed tiers. |

### 2.3 Your first ten minutes

1. **Find your base.** You begin with one military base and one unit on your home province.
2. **Look at the ground.** Cycle lenses with `L`. The Resource and Population lenses tell you what
   is near you and who lives there.
3. **Read the market.** Open the Market Ledger from the icon rail. Prices are local; what is cheap
   at home may be worth carrying.
4. **Take stock of the money.** The Budget Ledger itemises income, expenditure, maintenance, wages
   and interest. Wages are the line that will kill you if you ignore it.
5. **Build where you can reach.** Not the richest ground on the map. The richest ground your roads
   and your money can already serve.

---

## 3. Instructions — the controls

All bindings below are transcribed from the action dictionary (`docs/ai/ACTIONS.json`), which is the
authoritative source and is kept in step with the code. Where this manual and the dictionary
disagree, the dictionary is right.

### 3.1 Camera and view

| Action | Control |
|---|---|
| Pan | Arrow keys, or hold the **middle mouse button** and drag |
| Zoom | Mouse wheel, or `=` / `+` to zoom in and `-` to zoom out |
| Zoom (precise) | Drag the zoom slider |
| Pause / resume | `Space`, or click the pause button |
| Speed tier | `1` – `5`, or click a speed-tier button |

### 3.2 Selection

| Action | Control |
|---|---|
| Select | Single left-click a tile or marker |
| Inspect without selecting | Hover the pointer over it |
| Deselect | Single left-click empty space |
| Close the Selection band | Click the `x` in its header row |
| Go to the selected thing | Click the `>` in its header row |
| Drill into a metric | Click a chart; `<` goes back, `x` closes |
| Page between metrics | The left/right arrows beside the metric title |

**The click model is consistent everywhere: single-click selects, double-click navigates.**

### 3.3 Lenses

Lenses tint the map to show one quantity. The bar shows the lenses that draw something at the
current zoom: on a planet **Resource, Market, Scarcity, Population, Continent, Logistics, Trade
flow, Nations**; in space **Supply routes** and **Survey**. The cycle keys reach every lens.

| Action | Control |
|---|---|
| Apply a lens | Click its glyph in the lens bar |
| Cycle forward / back | `L` / `Shift+L` |
| Clear the lens | `0`, or click the currently-active glyph |
| Choose the good (Resource / Market) | The combo in the lens legend |

### 3.4 Buildings and production

| Action | Control |
|---|---|
| Build | Select a tile → **Construct Buildings** → pick a candidate |
| Build a road | Same panel, the Road fold below the building folds: Track / Road / Highway / Railroad |
| Manage a building | Select it, then the gear icon on the Selection band |
| Build a better method | Its own row in **Construct Buildings**: built over the building it upgrades, it trades that building in at a discount |
| Set workforce | The workforce slider (0–200% of nominal) |
| Auto-solve workforce | The **Auto** checkbox — the slider is disabled while it is on |
| Idle / resume | **Idle** on a running building; **Resume** on an idled one |
| Demolish | **Demolish**, then confirm |

### 3.5 Units

| Action | Control |
|---|---|
| Hire a unit | Select a tile carrying your completed military base → **Hire** on a roster row |
| Follow a battle | Select the battle; the Selection band shows the battle card |

### 3.6 Markets

| Action | Control |
|---|---|
| Open the Market Ledger | The market glyph on the icon rail |
| Switch view | The **Prices** / **Trades** tabs |
| Set, change or clear a trade; reserve trade points from auto | The **Trades** tab (`docs/ai/ACTIONS.md` names each press) |

### 3.7 Ledgers

Each ledger has one glyph on the left icon rail. Clicking an open ledger's glyph closes it.

| Ledger | Glyph | What it answers |
|---|---|---|
| Budget | Ledger | Where the money went, itemised |
| Market | Market | What things cost, and where |
| Construction | Industry | What is being built, and what you own |
| Nation overview | Corporation | Your own nation's position |
| Economy | Workforce | Population and labour |
| History | History | What has happened in the world |

Tax and wage tiers are set in the Budget Ledger with `-` / `+`, or by clicking a Roman numeral
`I`–`V`.

### 3.8 System

| Key | Opens |
|---|---|
| `F1` | Controls cheat-sheet overlay |
| `F5` | Quick save — the whole campaign to `quicksave.iosave` beside the executable |
| `F6` | Quick load |
| `F9` | Tech tree |
| `F10` | Options — resolution, UI scale, fullscreen, VSync |
| `F11` | Frame-budget HUD |
| `F12` | Screen capture |
| `Esc` | Closes the menu, then the ledger, then the selection; with nothing open, the escape menu |

---

## 4. Systems overview

Each entry says what the system does and the document that owns it. The owning document is the
authority; this manual is a summary and defers to it.

### 4.1 World generation

A deterministic chain, each stage consuming the one above. **Planetology** settles atmosphere,
chemistry and the biosphere's history. **Continents** derives tectonic plates and hands a height
bias downward. **Tiles** generates the hex surface on three axes — substrate, cover and landform —
and seeds deposits. **Rivers**, **population centres**, the **institutional history ladder**,
**nations**, **roads** and the **charter buildings** each nation opens with follow in order.

*Authority: `docs/generation/GENERATION_STRATEGY.md`, and the per-stage documents it maps.*

### 4.2 Tiles and terrain

Every tile carries a **substrate** (what the ground is made of), a **cover** (what sits on it, at a
density) and a **landform** (what shape it is). Substrate drives mineral deposits, defence and build cost;
cover drives biotic deposits, defensive cover and forage, and how the tile is drawn; landform drives movement cost, hazard, habitability and mineral
richness. Landform is the reason a mountain costs about twice a plain to cross — in money *and* in
days.

The homeworld is **312 × 145 = 45,240 tiles**, about 18,200 of them land, and a tile is roughly
128 km across.

*Authority: `docs/economy/TILES.md`.*

### 4.3 Resources

Three tiers — raw, refined, product — across four value tracks: industrial, ambient, habitability,
and **mercantile** (endemic goods whose value comes from geography rather than utility, so their
price is a function of distance from where they grow).

Roughly two thirds of the list is pre-industrial: grain, fodder, salt, charcoal, iron blooms,
bullion, stone, timber, clay, peat, furs, spices. The space-sourced entries belong to the space
arc.

*Authority: `docs/economy/RESOURCES.md`.*

### 4.4 Production

Buildings occupy tiles, consume inputs, and emit outputs on a recipe. Placement is validated against
terrain, deposits, slot rules and **logistical reach** — you cannot build at unbounded distance from
a supply anchor, and build time depends on where you build, not only what.

**You may build any building and run any method your research permits.** Two locks govern the
Build door, and both remove a row rather than showing it greyed — the door does not offer what it
would refuse: an **era lock** (a building or recipe belongs to a later technological era and never
appears in this campaign at all) and a **tech lock** (a specific research condition — a good
standing on the shelves of your markets, running a processing facility, a cash surplus — that unlocks one recipe by name once
met). Nothing is locked behind what you have produced before.

So what stops you is not permission. A method you can place may still be a bad idea, or simply
dead: its inputs may not be for sale anywhere you can reach, or its output may have no buyer. That
is the real constraint on early growth, and it is one you read off **prices and supply**, not off a
locked row. Check that a chain's inputs can actually be bought before you build the far end of it.

**Every processing building makes one product** — a Steel Mill makes steel, a Copper Refinery
refined copper — and never switches to another; a different product is a different building, so
dismantle and rebuild. Some products have more than one **method**, and each method is a building
of its own with its own row in the build list; a building never changes its method. A **variant**
draws different raws and costs what its root costs. An **upgrade** is the deeper method that needs
a good the other does not, one **tier** up, and costs half as much again. Build it where its tier
below stands and it **trades that building in**: you pay only a third, it takes no extra room, and
the old building keeps working until the new one opens, then hands over its workers and stock.
Hover a method to see what it takes and makes. The deeper method is not always the better one: it
depends on what its extra input costs where you build.

**A mine has methods too.** A Mechanised mine digs twice as much with the same workers, for engines
and refined fuel, and empties the deposit twice as fast. It is built like an upgrade, over a
hand-dug mine on the deposit.

*Authority: `docs/economy/PRODUCTION.md`.*

### 4.5 Markets and prices

Each market is independent. Base prices come from global rarity; local prices respond to local
supply and demand, smoothed rather than jumping. You hold no stock: everything you make lands on
your market's shelf and is sold there at that month's price, and everything your buildings use
they buy off a shelf at the posted price — your own output included.

Goods move between markets only by **trade**. Your Planetary Marketplaces and Ports make **trade
points**; a trade spends them to buy a good on one market, haul it, and sell it on landing at
another, and you keep the margin less the haul. Points you do not reserve for your own routes are
spent automatically on the best-paying routes; the AI trades the same way.

*Authority: `docs/economy/MARKETS.md`, `docs/economy/TRADE.md`.*

### 4.6 Money

Five flows resolve every tick: income, expenditure, maintenance, wages and interest. Debt accrues
interest. Balances may go negative. Wages and maintenance are separate lines because they fail
differently.

*Authority: `docs/economy/FINANCE.md`.*

### 4.7 Logistics

Roads come in three tiers and are generated as a per-nation lattice; cities are free truck depots.
A trade's convoys carry goods between markets at a cost weighted by terrain, and distance costs both money
and **time**.

A tile is about **128 km across** — derived from the planet's generated mass, not authored. A laden
caravan makes ~25 km/day overland and ~130 km/day by sea, and terrain multiplies that: a mountain
crossing costs about twice a plain. So a regional haul clears in a month or two and a
cross-continental one takes several, which is what makes siting and sea access strategic rather
than cosmetic.

*Authority: `docs/economy/LOGISTICS.md` for the network, `docs/economy/SUPPLY.md` for the traffic.*

### 4.8 Discovery

Two independent fogs. The **geographic fog** hides the tile map and deposits until you pay for a
survey. The **activity fog** is lit by your own trade routes and presence, tiering each body from
Unknown through Known, Stale and Visible. A place can be Known but unsurveyed.

Rival nations' buildings are visible; their production and finances are private. Markets are the public
intelligence channel.

*Authority: `docs/ui/DISCOVERY.md`.*

**Founding a base on another body.** A **Lander** carries people, a Launchpad and starter supplies from
one body to another and founds a base where it comes down. Select the body you want: beside its survey,
**Launch Lander** says the one thing you are still missing. You need the Off-World Bases technology,
the body mapped from orbit, a province there prospected by a rover, and a Launchpad of your own on
another body.

Press it to choose the Launchpad it leaves from and the province it lands in, from the list or on the
map. The price stands beside them: credits, goods off that pad's market, one rocket, boost and people,
each against what you hold. All of it is spent at launch and the rocket does not come back. A hostile
armed ship can destroy a Lander on the way. You may hold only so many bases, and a Lander in flight
counts as one.

*Authority: `docs/politics/NATIONS.md` § Off-world bases.*

### 4.9 Units and combat

Units are hired at a military base from an era-keyed roster. A battle opens whenever hostile units
share a province — declared hostility between nations — and plays out over ticks in seeded
rounds. A side leaves a battle by marching its units away, free.
Each round resolves unit class matchup by formation doctrine, modified by terrain, supply state and
season. Winter costs the attacker attrition and the defender readiness. Your own battles show as a
marker on the map and a battle card.

*Authority: `docs/military/MILITARY.md`; the rival's decisions are `docs/ai/AI_OPPONENT.md`.*

### 4.10 Procurement

How you buy equipment. It comes off a market's shelf like any good, bought on the order book
(Ben, 2026-10-23); the quote from a named supplier corporation retired with the corporations.

*Authority: `docs/economy/CONTRACTS.md`.*

### 4.11 Law and technology

A law is a predicate plus an effect, evaluated against the world, enacted by a nation and scoped to
its territory. The import tariff is enforced and visible as its own line in the budget; enacting
nothing changes nothing, bit for bit. Technologies are gated by the same predicate machinery and
held by each nation, not per world.

At home these are levers you pull. Abroad they are conditions you operate inside: another nation's
law is its own, and it cannot be lobbied (Ben, 2026-10-23).

*Authority: `docs/politics/NATIONS.md` and `docs/META_LAYER.md`.*

### 4.12 The opponent

Rival nations, majors and minors, run a deterministic scored-utility layer over the same command
seam you use: they build, demolish, survey, road, hire and trade, each on its own ground, and they
allocate a budget over priority lines. Nothing acts for your nation strategically, and nothing
builds on your ground for you. There are no hidden AI exceptions — they play by your
rules or a defined subset of them.

Above that sits the direction: a small local model driving the game through its word interface. The
engine ships no HTTP client, no API key and no cloud dependency, and it never will.

*Authority: `docs/ai/AI_OPPONENT.md`.*

### 4.13 The pre-history

Before you arrive, the world runs — **2400 BCE to the 1960 campaign epoch.** A first pass of
3,600 years builds the peoples and their empires; the exploration and industrial ages follow on
the same engine, and nothing on the far side of 1200 is skipped.

**The migration, 2400 BCE → 400 BCE.** An empty world fills: where people started, the routes they
took over land and along coasts, and the cultures those routes produced. It ends when every
habitable landmass carries some culture, and the world then holds still until 400 BCE.

**The empires, 400 BCE → 1200 CE.** What happens once the ground is taken and the question stops
being who arrives. Polities settle, campaign, invest and consolidate; cohesion falls when ground is
lost, so defeat compounds; supply decays with distance and with the breadth of what you hold, so
empires stall on arithmetic rather than on a designer's cap.

**The exploration age, 1200 → 1660.** The same engine asking who can reach across water: capitals
build ports and navies, treaties are struck for a term, and provinces across the sea are bought or
taken — leaving the colonies, the sea lanes and the tastes your map inherits.

**The industrial age, 1660 → 1960.** The question turns to what the ground produces and trades —
who industrialised and when, what was carried where, and how protective each nation had become by
the time you arrive.

**The clock steps.** Decisions come every 100 years in deep prehistory, then 50, 20, 10, 5, and
finally every year approaching the epoch — so the recent centuries that shaped your starting world
are simulated in detail while the distant ones are painted in broad strokes. That is a few hundred
decision rounds rather than four thousand, which is both cheaper and finer where it matters. Population, meanwhile,
grows every real year regardless; only the *decisions* are stepped.

The migration pass being dominated by settling new ground rather than by war is the intended shape,
not an accident — the fighting belongs to the empire pass that follows it.

This is a generator, not a play layer. It produces the world you start in, and its architecture —
not its constants — is what graduates into the campaign.

*Authority: `docs/lore/HISTORY.md`; the simulation is `src/world/history_sim.{hpp,cpp}`.*

### 4.14 Relations

Every nation holds a **sentiment** toward every other it has met, derived
from conduct and decaying with time. On top of it sits **stance**: hostility you declare, friendship
both sides choose. Sentiment informs a declaration and never makes one.

*Authority: `docs/politics/RELATIONS.md`.*

---

*This manual is written by hand and is not authoritative over the documents it cites. When it
disagrees with `docs/ai/ACTIONS.json` about a control, or with a system's owning document about
behaviour, those win.*
