# Project Io — Space Assets

> **Settles:** what makes an asset a space asset rather than a building · the near-space classes ·
> who launches them · the orbital graph, its nodes, links and thrust cost · orbital slots · how an
> asset is launched, placed and kept · what a satellite does · astronauts · what a
> station is, how its modules are fitted and what each module does · comms
> coverage.
> **Not here:** fixed surface installations and their recipes (PRODUCTION) · when each class and
> module unlocks (RESEARCH, the Digitisation tree) · which resources space makes reachable
> (RESOURCES) · how a nation chooses to launch (`../ai/AI_OPPONENT.md` § 11) · space units, fleets
> and space combat (`../military/SPACE_FLEETS.md`) · how the canvases draw it
> (`../ui/CIRCUMPLANETARY.md`, `../ui/SOLAR.md`).
> **Confused with:** PRODUCTION.md, ERAS.md, SPACE_FLEETS.md.

**Space assets** are a nation's deployable presence beyond the planetary surface — distinct from
**buildings**, which are fixed surface installations on a body's tile grid. A building is placed on
a tile and draws on local terrain, workforce and adjacency. A space asset occupies orbital or
interplanetary space, is launched or constructed off-world, and is defined by the **orbital node**
it sits at rather than by a tile.

## Era 1 near space (Ben, 2026-10-15)

Through Era 1 (1960 → about 2040) nations explore the bodies near their home world. Space assets
are **full assets**: owned objects with a position, a launch, cargo and upkeep, saved with the
world and drawn on the canvases (`../ui/CIRCUMPLANETARY.md`, `../ui/SOLAR.md`).

**Nations launch (Ben, 2026-10-15).** A space asset belongs to a nation and is paid from its
treasury. Its goods are bought off the ordinary market's shelf, from whichever nations' buildings
made them.

The near-space classes:

- **Satellites** — uncrewed orbital instruments; one kind, doing several jobs (§ Satellites).
- **Rovers** — uncrewed surface units landed on another body; they move and **prospect** its mapped
  ground off any nation's tile grid (`../ui/DISCOVERY.md` § Mapping, then prospecting).
- **Station cores** and **station modules** — crewed orbital platforms (§ Space stations).
- **Launch infrastructure** — the ground side: launch sites, tracking stations and the industry that
  makes rockets and propellant. These are buildings (PRODUCTION) that a space asset requires.

**Upkeep** is paid each month, a few credits for a satellite to more for a crewed station (data;
Ben, 2026-12-28: cut to about a quarter); an asset unpaid decays and is lost. It counts inside the nation's
net (`FINANCE.md` § The monthly return; Ben, 2026-11-07).

## The orbital graph (Ben, 2026-11-10)

**Space is a graph of named nodes, not a coordinate field.** An asset sits *at* a node; it never
has an altitude, an inclination or a position between nodes. Travel is a path along the graph's
links, and every link carries a **thrust cost**. The graph is a pure function of the bodies, so it
is never saved — only which node an asset occupies is.

**The nodes.** Every body except the star carries three:

| Node | What it is |
|---|---|
| **Surface** | The body's ground. Not a node an orbital asset may occupy. A gas or ice giant has none: it is orbit-only (`../generation/PLANETOLOGY.md` § The system's size), so nothing lands there. |
| **Low orbit** | Close and cheap to reach from the surface; the most room. |
| **High orbit** | The far, stable orbit — on a home world, where a home satellite wants to be. Scarce. |

Every **planet–moon pair** and every **star–planet pair** adds four **Lagrange points**:

| Point | Where it sits | What it is for |
|---|---|---|
| **L1** | On the line between the pair, inside the smaller body's orbit. | A cheap transfer hub between the two. |
| **L2** | On the same line, beyond the smaller body. | A transfer hub. |
| **L4** | 60° ahead of the smaller body on its orbit. | Stable: a station site. |
| **L5** | 60° behind it. | Stable: a station site. |

L3 is left out: it sits behind the larger body, and nothing wants to go there. A Lagrange point's
position is derived each frame from the pair's live orbital angles, so it moves with them.

**The links and their thrust cost.** Thrust cost is measured in **Δv units**, an abstract measure of
how hard a manoeuvre is. It is derived from the bodies and never authored per link:

- **Surface ↔ low orbit** — the climb out of the gravity well. Its cost grows with the body's mass
  (`mass_earths`) and its atmosphere, so a small, airless body is cheap to leave.
- **Low orbit ↔ high orbit** — a fixed fraction of the climb.
- **High orbit ↔ a pair's L-points** — the parent's high orbit reaches the L-points of every pair
  it is the larger member of; the smaller body's high orbit reaches its own pair's L1 and L2.
- **L-point ↔ L-point** within a pair — cheap.
- **Star–planet L1/L2 ↔ another planet's star–planet L1/L2** — the interplanetary transfer, its cost
  growing with the difference in orbital radius. This is far space's link.

**A path's cost is the sum of its links' costs**, found by the cheapest path through the graph. A
launch from the home surface pays its whole path; a later move pays from where the asset sits.

**Travel time** follows the path too: each link adds its own days, and a longer link adds more.

**Why a graph.** It keeps space legible and deterministic: the player reads *where* something is
by name, and *what it costs* as a sum of a few visible steps. It is the space analogue of the
province graph, not of the tile grid.

## Orbital slots (Ben, 2026-11-10)

**Every orbital node holds a fixed number of slots.** A satellite or a station core takes one; a
station's modules ride inside its core's slot. When a node is full, a launch to it is refused.

| Node | Slots |
|---|---|
| Low orbit | 8, plus 4 per Earth mass of the body, rounded down; a giant counts at most 4 Earth masses (24 slots), so slots stay scarce around a hundred-Earth-mass world |
| High orbit | 4 on a planet or a giant, 2 on a moon or an asteroid |
| L4, L5 | 3 each |
| L1, L2 | 2 each |

**First come, first held.** A slot is held by the asset in it and by nothing else: no claim, no
lease. A lost asset frees its slot at once. The high orbit of a crowded home world is the first
place two nations compete for room in space — a Trade question before it is a Conflict one.

## Launching (Ben, 2026-11-10)

**A launch needs a staffed Launchpad of the nation's** (the home body's, unless another is named),
and the nation must hold the **Rocketry** technology (`RESEARCH.md`; the Digitisation tree's `DG-NE-MK-D`).

**A launch may rise from any working pad of the nation's** (Ben, 2026-12-03; BL-1807 (pad
selector)). The home pad is the default; a launch named to another body's pad spends that pad's
boost, pays the path from that body's surface, is refused while that body is blockaded, and may
not go to that body's own surface. The player chooses the pad on the Space ledger's Launch view
(`../ui/ledgers/space.md` § Choosing the pad).

**One Launchpad per nation per body.** Every nation may stand its own pad on a body, and none a
second there; another nation's pad does not stand in its way. The refusal reads *"Your nation
already has a launchpad on this body"*.

**A rival lays its own groundwork** (`../ai/AI_OPPONENT.md` § 11, "Rival nations go to space as
the player does"). Once it holds Rocketry and has no pad on its home body, it builds one on its own
ground, on the admitted tile nearest its capital. Once it also holds the astronaut-training
technology and that pad is complete, it builds one Astronaut Training Centre the same way. One such
build at a time, paid from the treasury, and only while the uncommitted treasury holds twice the
build's cost. While it saves for that pad it may hold its new plants back (§ 11, "A rival saves for
its Launchpad"). Never for the player's nation.

### Boost (Ben, 2026-11-10)

**A staffed Launchpad makes boost.** Boost is the launch capacity a pad has banked: the goods of a
launch, already bought and readied. The pad is a processor (PRODUCTION): each day it buys
`spacecraft_components` and `propellant` off **its own market's shelf**, at the market's price,
paid from its nation's treasury, and turns them into boost. They are bought a little every day, not
a whole lot at once. **A pad makes little boost and a launch spends little** (Ben, 2026-12-28: boost and
launch costs both cut ten times): at full rate the first method makes 15 boost a month from 10
propellant and 5 spacecraft components, and a satellite's launch to low orbit spends about 9.

**The draw is steady and visible.** The pad's intake is a daily input like any processor's, so
its market sees a standing want and prices it (`MARKETS.md` § Demand channels), and plants are
called forth to meet it. A shelf that holds less than a day's intake is drawn as far as it goes;
nothing waits for a whole lot to stockpile. Over the fair-price ceiling a good is not drawn, as
every draw obeys. The intake rate is data.

**Boost stays where it is made.** It is held on the pad's market, by the pad's nation, and is never
traded, hauled or sold. It is not a pool: a pad's boost serves launches from that pad only. **No
launch draws from a pool of markets** (Ben, 2026-11-10): goods reach the pad's shelf by trade, or
the boost waits. A good held on another market of the same body is that market's, not the pad's.

**A pad banks up to a cap**, enough for its largest launch (data). A full pad stops drawing, so a
pad that is not launching does not drain its market.

**A launch spends boost by distance.** The boost a launch needs scales with the payload's class
and the path's thrust cost to its node: a further node spends more. A space unit raised at a pad
climbs as a launch does, and its climb spends boost the same way; its hull's kit and its tank are
goods, bought off the shelf as the unit is raised (`../military/SPACE_FLEETS.md`). Once a unit
is in space it burns the propellant aboard it
(`../military/SPACE_FLEETS.md`), not boost.

**Research cuts the propellant share.** A *launch propellant* bonus (*First Cargo to Orbit*) lowers what every climb
burns: a launch, a hull's climb, a rocket's flight. The components in a launch's boost are not touched.

**Every climb through a pad spends boost** (Ben, 2026-11-14). A rocket's whole trip is fuelled at the
pad it leaves (`TRADE.md` § Trade between bodies: rockets; Ben, 2026-12-15), and every other launch
spends boost and uses one rocket up.

**A pad makes boost by a production method** (Ben, 2026-12-15). A method names the goods a unit of
boost takes and how many units a staffed pad banks a day, and the player picks one per pad as a
processor's recipe is picked. The first burns spacecraft components and propellant; later ones are
opened by the Space Colonisation tree, and one burns propellant alone, for a base that makes its own.

| Method | A unit of boost takes | Boost a day | Opened by |
|---|---|---|---|
| Expendable stages | 0.333 spacecraft components + 0.667 propellant | 0.5 | Rocketry |
| Dense propellants | 0.25 spacecraft components + 0.75 propellant | 0.6 | Storable Propellants |
| Propellant only | 1.25 propellant | 0.5 | Electrolysis Plants |
| Reusable stages | 0.10 spacecraft components + 0.70 propellant | 0.8 | Reusable Boosters |

Each later one costs fewer credits a unit than the first. **A pad whose owner does not hold a method's
technology runs the first**, so a pad taken in war falls back to it.

**Boost is the space programme's launch buyer.** No lump of launch goods is bought at a launch;
the pad's intake bought them as it banked them. What a unit carries into space — its kit, its
tank, a refuel — is bought off the shelf when it is wanted. The pad draws for
every nation alike, the player's included: it is a
building's input, not a decision.

**A satellite, a rover, a station core and a station module launch free of credits**
(Ben, 2026-12-24: the rocket and the boost already pay for the launch). Their upkeep stands, and a crew
still comes out of the astronaut pool.

**A launch is refused whole** — the world is not touched — when the nation has no staffed pad, lacks
the technology, the pad holds too little boost for the path or no whole
rocket (`TRADE.md` § The rocket is a good), the class may not go to that node, or the node has no free slot.

## Satellites (Ben, 2026-11-10)

**A satellite holds the orbit it is launched to** (Ben, 2026-12-02). It stays at its node until
it is lost; a satellite is never moved. Where it serves is chosen once, at launch, and a nation
that wants a satellite elsewhere launches another.

**There is one satellite, and it does every job** (Ben, 2026-12-28: "merge them all including survey").
Nothing is chosen at launch but the orbit, and nothing is retasked. **Rocketry unlocks it**: a nation
cannot launch without that technology, so no second one gates the satellite.

| Job | What an active satellite does for its owner |
|---|---|
| **Comms** | Lifts the activity fog on every market its owner trades with. |
| **Navigation** | Cuts its owner's logistics cost on the body it orbits. A second satellite there cuts no more. |
| **Observation** | Lifts the vision fog over the body it orbits. |
| **Survey** | **Maps** the body it orbits: four regions every three months, in raster order (`../ui/DISCOVERY.md` § Mapping, then prospecting), and quickens its owner's rovers there. Several satellites add up. |
| **Storm watch** | Warns its owner of a solar storm a calendar quarter ahead (`../EVENTS.md`; Ben, 2026-12-28). A satellite the storm has darkened warns of nothing. |

**It works from where the satellite sits.** A satellite's body is the body whose node it
occupies; an L-point satellite serves the pair's smaller body.

## Astronauts (Ben, 2026-11-10)

**An astronaut is a trained labour pool, not a person.** A nation holds a count of astronauts, as it
holds a count of workforce. `../PEOPLE.md` makes a person only where a role gates something, and
one astronaut among a hundred gates nothing.

**Astronauts are trained on the ground** by an **Astronaut Training Centre**, a building
(PRODUCTION) that turns its staffed workforce into astronauts at a fixed rate per month, up to a
pool cap. The Network tree's *Rocketry* opens it, and both build lists then offer it (Ben,
2026-12-28).

**A crewed asset takes its astronauts with it.** A station core or a crewed module
draws its crew from the pool at launch, and is refused when the pool is short. Crew on a lost
asset are lost with it. A station core takes one. Every surface that launches
something shows what it takes beside how many are ready (Ben, 2026-12-28).

**There are no crewed missions (Ben, 2026-12-28).** They did nothing but earn two one-off research
grants, so the class and both grants are retired. Crews go up in stations and space units.

## Space stations (Ben, 2026-11-10)

**A station is not a body.** It has no tile grid, terrain or population centre, and nothing
generates on it. It is fitted the way a unit is designed (`../military/MILITARY.md` § Land — the
classes; `../ui/ledgers/military.md` § The designer): the player picks which module goes in which
slot.

**The core comes first.** Launching a **station core** places it at an orbital node, in one of that
node's slots, and opens a grid of **5 × 3 slots**. The core takes the centre slot, leaving 14 empty
for modules. The core itself supplies a little power, room for two crew and life support for two.

**A module is launched into a slot.** Fitting a module launches it from the home surface to the
station's node; it occupies its grid slot when it arrives. An occupied slot refuses a second
module; removing a module frees its slot and returns nothing.

**Fitting is counted in days (Ben, 2026-12-29).** A module's fitting and a move both run down a day at
a time, and the module works from the day it is done, not from the next month.

**Templates are saved layouts.** A **template** is a named layout: a module for each slot of a grid
size. Applying a template to a station queues a launch for every slot the station has not yet
filled to match it. A template is the nation's own, like a unit design.

**Upgrades grow the grid outward.** Each upgrade adds a ring of slots around the grid: 5 × 3 →
7 × 5 → 9 × 7. An upgrade is a launch (a truss segment). The core stays at the centre; existing
modules keep their place. A larger station also passes more trade (§ The Dock). The upgrades come
late (Ben, 2026-12-28): *Cargo Rockets* opens 7 × 5 and *Transfer Network* 9 × 7, both in the Early
Space tree.

**Edge modules.** A **Dock** and a **Shipyard** must sit on an **edge slot** — a slot on the grid's
outer ring — because ships come and go from them. Every other module may sit anywhere. When an
upgrade grows the grid, an edge module that is no longer on the edge **stops working** until it is
moved to an edge slot; moving a module is a launch-free refit that takes 90 days.

**Power and crew are budgets.** Each module draws power and needs crew. The station's power is what
its Power modules and its core supply; its crew room is what its Habitation modules and core hold;
its life support covers a number of crew. **A module works only when the station's power, crew
room, life support and crew all cover it**; when they fall short, modules stop in reverse order of
fitting, so the newest stops first. **Solar power falls with distance from the star** — by the
square of the body's orbital radius relative to the home world's — so the same Power module
yields less further out.

**The module roster (Ben, 2026-12-28).** Unlocked by research:

| Module | What it does while working |
|---|---|
| **Defence** | Protects the station and its node in space combat (`../military/SPACE_FLEETS.md`). |
| **Power** | Supplies power. |
| **Dock** | Berths and refuels space units (`../military/SPACE_FLEETS.md`), and lets rockets stop to trade and refuel (§ The Dock). Edge only. |
| **Habitation** | Adds crew room. |
| **Life support** | Adds life support; buys food rations and water each month. |
| **Shipyard** | Builds space units too large to launch from a surface. A mid-game module that takes its material from space (Ben, 2026-12-02). Edge only. |
| **Microgravity factory** | Grows **orbital crystals** from silicon and sells them on the orbital market (Ben, 2026-12-28; `RESOURCES.md` § Era goods). Orbit is the only place they are made. It runs whenever it can buy silicon, at a profit or not (Ben, 2026-12-29); a shortfall of power or crew still stops it. |

**Six modules are retired (Ben, 2026-12-28):** Research, Observatory, Comms relay, Cargo hold and
Market have no job a satellite, the orbital market or the Dock does not do, and the Fuel depot is part
of the Dock. An old save's Fuel depot becomes a Dock; the others leave their slots empty and their crew
goes home.

**A station's upkeep is the sum of its parts**: the core's and each fitted module's.

## The orbital market (Ben, 2026-12-28)

**Each body's orbits share one small market.** It opens with the first station in place at any of the
body's nodes, closes with the last, and serves every nation with a station there. It is what prices the
goods made in microgravity.

**It trades five goods:** orbital crystals, silicon, propellant, food rations and water. Nothing else
is priced in orbit.

**A station buys there first.** Its factories' silicon, its crew's rations and water and its Dock's
propellant come off the orbital market of its body, and off its owner's home shelf when orbit has none.
A station that finds no rations on either starves (its crewed modules stop); one short of water does not.

**Its price follows its shelf.** Six months of what is bought there, in stock, sells at the base price;
an empty shelf climbs and a glut falls, within the same price band as any market. The use is eased over
months, because a rocket buys in lumps. A market opens at the base prices of its first station's home.

**It reads as a market, not as a part of a station** (Ben, 2026-12-29): it is listed as *Orbital* beside
its body's own markets (`../ui/ledgers/market.md` § 2), and the Market lens shades the band between the
body's low and high orbits (`../ui/LENSES.md` § The space rungs' answers).

**Rocket loads reach its shelf over months**, and its price counts those still flying (`TRADE.md`
§ Unloading).

**Nobody lives there**, so a good nobody in orbit uses falls to its floor until a rocket carries it down
(`TRADE.md` § Stations). Sales in orbit are paid with the nation's other trade.

## The Dock (Ben, 2026-12-28)

**The Dock is the station's one door.** It berths two space units, refuels them, and is where a rocket
stops.

- **Fuel.** It keeps a stock of propellant for docked space units, and only when its owner has any.
  A rocket's own boost is all spent at the pad, so a rocket takes none of it.
- **Trade.** A rocket may trade at its nation's own station, and may stop at one to reach further
  (`TRADE.md` § Stations).
- **A monthly limit.** A station passes so much haul weight a month, by its size: **40** at 5 × 3,
  **120** at 7 × 5, **240** at 9 × 7. Everything counts, up or down, sold there or only passing through.
  A second Dock berths more ships and passes no more.

**A far station needs more Power.** Solar power falls with distance, so a Dock at a far body stands idle
until enough Power modules feed it.

## Orders and distance (Ben, 2026-12-02)

**Orders and data reach space at once** (Ben, 2026-12-02, NR-1284: signal delay is retired whole).
No order waits for a signal, and a satellite does its jobs wherever it is.

**There is no comms coverage (Ben, 2026-12-28).** The Observatory was its one reader, so it goes with
that module: no node is in or out of anyone's reach.

## Debris (Ben, 2026-11-10)

**Debris is its own hazard**, held per orbital node as a debris level. It is not part of the climate
commons (`../CLIMATE.md`), though it behaves like one: every nation's wreckage fouls the same node.

**What makes debris.** A destroyed space unit, a lost satellite or a lost station leaves debris at
its node, in proportion to its mass.

**What debris does.** Each month, every satellite and station core at a node gains **wear** in
proportion to the node's debris level; at full wear it is lost — and leaves debris of its own, which
is how a crowded orbit can cascade. A space unit that passes through or sits at a node takes hull
damage in proportion to the debris there. All of it is arithmetic on the level: no roll.

**How debris clears.** Low orbit clears slowly by itself, as drag pulls fragments down; high orbit
and the Lagrange points never clear by themselves. A **Tug** with a debris arm at a node removes a
fixed amount each month (`../military/SPACE_FLEETS.md`).

**The rules in full** (BL-1598 (debris), first cut, 2026-11-10):

- **The level** is a mass, held per orbital node; a surface holds none. A loss adds its mass: a
  unit's dry mass and cargo, a fixed mass per satellite, station core and module. Losses count
  whatever their cause — a battle, wear, debris damage, or unpaid upkeep — since the wreck stays in
  orbit either way. A module its owner removes is taken away, not lost, and leaves nothing.
- **Wear** is read each month off the level as it stood at the month's start. What it destroys
  adds its debris after the pass, so a cascade grows month on month, never within one.
- **Hull damage** is daily: a unit idle or docked at a node takes damage in proportion to the level,
  and a unit that arrives takes one day's damage at each node its path passed through. A docked
  unit's repair still runs, so a Dock can hold a fouled node.
- **A Tug clears where it is parked**, idle at a node: moving it there is the order, so clearing has
  no verb of its own. Each month runs wear, then the Tugs, then drag; a level that falls to nearly
  nothing is gone.
