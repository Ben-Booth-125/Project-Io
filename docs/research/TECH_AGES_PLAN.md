# Project Io — Tech Ages Plan (draft, 2026-12-28)

> **Settles:** nothing by itself. This is a proposal for Ben; every line not marked *ruled* is open.
> **Not here:** the grammar of a tree (`../economy/RESEARCH.md`) · what an Era is
> (`../economy/ERAS.md`) · the nodes that exist today (`../economy/tech/`).
> **Confused with:** ERAS.md, RESEARCH.md, tech/DIGITISATION_TREE.md, tech/EARLY_SPACE_TREE.md.

Read against the docs, trees and code of commit `d90b660da`. The rulings below are written into the authority docs
(`ERAS.md`, `RESEARCH.md`, `RESOURCES.md`, `POPULATION.md`, the two tree docs, `CONCEPT.md`); this file keeps the proposals.
The calls still open are NR-1461 in the review queue.

**Ruled by Ben and taken as fixed:**

- Off-World Bases opens the home world's moon alone; every other body opens in a later age.
- The ladder must leave room for more ages, and the trees need much more content.
- Production minors raise throughput, by small steps, and never cut costs or raise yield.
- Station modules sit in one major after Rocketry; the third tree is Military.
- Nodes that only gave a share of national research are gone from Markets & Orbit.
- **Fewer branches, all open** (Ben, 2026-12-28): Digitisation keeps five quests, any four open Space Colonisation, and every
  branch of the next age is open on arrival. This replaces his any-six-of-eleven ruling of the same day.
- **Four ages for now: Digitisation, Space Colonisation, Space Industrialisation, Megastructures** (Ben, 2026-12-28).
- **Dimensional is dropped as an age.** Its shorter space routes and burning antimatter are kept (Ben, 2026-12-28).
- **Artificial intelligence, made in data centres, is a good for domestic production in the second age** (Ben, 2026-12-28).
  **Large cities buy it too**, once a technology opens it to them (Ben, 2026-12-28).

*Space Colonisation* is the age the docs, the store and the code still call Early Space.

---

## 0. The short version

1. **Four ages** *(ruled)*: Digitisation, Space Colonisation, Space Industrialisation, Megastructures.
2. **Any four of five Digitisation quests open Space Colonisation, and all its branches are open** *(ruled)*. With the quests
   at the ends of their branches that is at least 116 cost units, about 23 years at the rate in Ben's save.
3. **Six branches in each later age**, so a tree is small enough to read and to finish.
4. **Artificial intelligence is the second age's home industry** *(ruled)*, beside its moon base.
5. **Shorter routes and antimatter join Megastructures**, as pairs of giant transit rings that nations build.
6. **Fix what is dead first.** 41 of 132 Digitisation nodes do nothing today, and 12 of Ben's 34 are among them.
7. **Rebuild the moon age before anyone holds a node of it.** Its asteroid branch needs ores the moon does not carry.
8. Total content: about 397 nodes, against 220 today, authored one age at a time.

---

## 1. What was measured

Tree sums come from the two JSON stores; the campaign figures come from Ben's March 1980 save.

| Figure | Background said | Checked |
|---|---|---|
| Techs held | 34 of 132 | 34, worth 106 units |
| RP spent | 187,000 | 185,500 on nodes + 1,546 in the pool = 187,046 |
| Rivals' median | 160,000 | 160,024 over 30 nations; Ben is the highest |
| Income | 726 a month | (600 + 2 × 30) × 1.1 = 726 |
| Digitisation | 399 units, 698,250 RP | Confirmed; 80 years at 726 |
| Space Colonisation | 210 units, 367,500 RP | Confirmed; 42 years at 726 |
| Route to Off-World Bases | 48 units, 84,000 RP | Confirmed: 18 + 18 + 12; 9.6 years at 726 |

**Six things the check added:**

- **Ben is nearer than the background said.** He already holds Rocketry and Propellant Synthesis, so
  only 12 units remain: 21,000 RP, about 2.4 years.
- **Nations barely differ.** 600 × 1.1 × 242 months is 159,720 RP, almost exactly the rivals' median.
  Income is the free base plus Packet Networks, and little else.
- **Rocketry can come very early.** Its route is 18 units, 31,500 RP, which is 4.4 years at the bare base.
  The 28 units it cost before this playtest's branch merge took 6.8 years.
- `RESEARCH.md` § Cost aims for a first launch about 1995. That was measured under the older prices, and needs re-measuring.
- **A third of what Ben bought did nothing.** 12 of his 34 techs, 22 of 106 units, move no lever any system reads.
  Civil Nuclear Power and all three Fuel Economy steps are among them.
- Across the stores, 41 Digitisation nodes (96 units) and 16 Space Colonisation nodes are wholly unread.
  Another 21 Digitisation nodes are partly unread.

---

## 2. The ages

### 2.1 The ladder

| # | Age | What it is about | Opens for the nation | New goods and buildings | Politics and war | Ended by (the gate out) |
|---|---|---|---|---|---|---|
| 1 | **Digitisation** | Building the machine that leaves | Home world; home and moon orbits | Computers, batteries, solar; Launchpad, stations | Alarm; the full land, air and sea kit | The existing gate (Rocketry, staffed pad, propellant) **and any 4 of 5 quests** |
| 2 | **Space Colonisation** | Living somewhere else | The home moon's ground | **Artificial intelligence, for home industry and households**; moon ice, propellant and regolith steel | Load (climate); first warships | A moon base fed for 12 months by the moon alone, and any 3 of 6 quests |
| 3 | **Space Industrialisation** | Making it pay | Every other body: the inner and outer rocks and the belt first, then the giants and their moons | Superconductors, helium-3, nanomaterials, quantum processors, fusion cells | Colony autonomy; troops carried between bodies | A Fusion Reactor run for 12 months on helium-3 made off the home world, and any 3 of 6 quests |
| 4 | **Megastructures** | Building at the scale of the system | Nothing new to reach; shorter ways to reach it | Antimatter; transit rings, collector swarm, great habitats | Rings as chokepoints, tolls and treaties; works too large for one nation | None. The ladder can be extended here |

Only the names and the count are ruled. Territory for ages 3 and 4, and every gate but the first, are proposals.

Pressures for ages 3 and 4 are candidates only: *Autonomy*, and *Crowding* of the orbits.
Each must follow the ERAS pattern: watched, raised by attractive techs, never a failure test.

**The far bodies are staged inside one age.** Early landers reach the rocks and the belt; the giants' moons wait on a later major.
So one age holds them all without opening eight bodies on its first day.

### 2.2 System size matters less now

| Preset | Space Colonisation | Space Industrialisation, first | Then, by later major |
|---|---|---|---|
| Compact | 1 body | 2 (inner rock, belt asteroids) | none |
| Standard (default) | 1 body | 6 | 2 moons and 1 giant's orbit |
| Expansive | 1 body | 8 | 6 moons and 3 giants' orbits |

**Every preset can finish all four ages.** Helium-3 comes from regolith, so no gate needs a giant.
On Compact, two majors about giants would have nothing to act on, and should be hidden there.

### 2.3 Conflicts with the authority docs

| Where | What it says today | What it would need |
|---|---|---|
| `ERAS.md` § The ladder and § Era 2 | Space Colonisation's territory is "the whole solar system" | The home moon. **This contradicts Ben's ruling now** |
| `ERAS.md` § Era 2, new resources | Iron-nickel ore and platinum-group metals | Move to Space Industrialisation (§ 2.4) |
| `ERAS.md`, `CONCEPT.md` § Eras | Era 1 Terrestrial, 2 Early Space, 3 Dimensional, 4 Megastructure | Rename to the four ages. **Still four, so nothing renumbers** |
| `ERAS.md` § Era 3; `RESOURCES.md` | Antimatter is Era 3's first good | It becomes Era 4's |
| `EARLY_SPACE_TREE.md` § Quests | Interplanetary Trade: cargo between two bodies, neither home | Impossible with one body open. Needs a new deed |
| `RESEARCH.md` § Quests; `DIGITISATION_TREE.md` | Each quest keys one branch of the next age | A quest counts toward the age and gives its bonus. **Contradicts the ruling now** |
| `ERAS.md` § Gating | Capstones open by deeds | Agrees: the gate is still deeds |
| `NATIONS.md` § Off-world bases | Three Space Colonisation nodes raise the base limit from 2 to 5 | All five would stand on one moon; move two of the raises to age 3 |
| `ROADMAP.md` § The two arcs; `SPACE_ASSETS.md` | Era 1 runs to about 2040 | Still true for finishing the tree; the next age opens sooner |

### 2.4 The moon age's asteroid branch cannot run on the moon

The moon generates as regolith and rocky ground. Iron-nickel ore and platinum-group metals are placed only on
metallic ground, which is what asteroids are made of (`tile_generation.cpp`, read from code, not checked in a world).

So these cannot be made in an age that opens the moon alone: superconductors, and through them quantum processors and
fusion cells; and nanomaterials, through their nickel catalyst. Helium-3 can be dug on the moon, but its one buyer is the fusion cell.

**All of that chain moves to Space Industrialisation (ruled, Ben, 2026-12-28)**, where the asteroids are. That also fits `RESOURCES.md`:
these goods come "once mass production and trade off-world begin".

---

## 3. Pacing

### 3.1 How long an age should be

Four ages make a shorter campaign than six would. At speed III a game year is 7.2 minutes of unpaused play. `CONCEPT.md` aims at about 100 hours a campaign.

| Time between ages | Reaching Megastructures | Campaign, with that tree finished | Unpaused hours at speed III |
|---|---|---|---|
| 30 years | 2050 | 139 years | 17 |
| 45 years | 2095 | 184 years | 22 |
| Each tree finished first (83, 53, 51 years) | 2147 | 236 years | 28 |

**Real time runs two to four times longer than that.** Ben's 20 years took 5 to 10 hours, by his own rough count (2026-12-28),
with stops to give feedback and wait for builds. That is 15 to 30 minutes a game year, and the true figure is probably near the low end.

| Shape | Campaign | At 15 minutes a year | At 30 minutes a year |
|---|---|---|---|
| 30 years an age | 139 years | 35 hours | 70 hours |
| **Later RP units × 1.5** (first age 30 years, then 45 each) | 194 years | 48 hours | 97 hours |
| 45 years an age, later RP units × 1.5 | 209 years | 52 hours | 104 hours |

**So 30 years an age falls short of 100 hours.** The middle row is the recommendation: the first age keeps its pace, and the later ones grow.
Settle the multiplier from a playtest without stops. The first age does not depend on it.

**Digitisation keeps "eighty years" as the time to finish its tree; the later trees take about fifty.**
"About thirty years" is a separate promise, the time to leave an age, and is not written down today.

### 3.2 What opens Space Colonisation

**Ruled (Ben, 2026-12-28): five quests, any four, beside the existing space gate.** The space gate is Rocketry, a staffed
Launchpad and propellant.

| Quest kept | Goal, reworded to be trackable | What the game must remember |
|---|---|---|
| Strategic Reserve | Five Mines or Oil Platforms fully staffed for 12 months | A month count |
| Domestic Chips | A Computer Works fully staffed for 24 months | A month count |
| Propellant at Scale | A Propellant Plant fully staffed for 24 months (as now) | A month count |
| First Cargo to Orbit | One rocket delivers to another body (as now) | A once-only mark |
| Proven Readiness | A war won, or ten land units kept in full supply for 24 months | The war record, or a month count |

**All five can be done at peace, and none needs a national stock ledger.**

**Cut**: Open Markets, Ten Lanes, Broad Consensus, Quiet Borders, Blue Water and Command of the Air. Each keyed a branch
that was never written. Three of them had working bonuses, and all were small.

**Where the quests sit sets the length.** Fewer quests make a shorter route, so each must sit deeper:

| Where the quests sit | Cheapest four | At 726 a month | At 600 | Ben still needs |
|---|---|---|---|---|
| As now | 68 units | 13.7 y | 16.5 y | 21 units, 4.2 y |
| Rim majors | 84 units | 16.9 y | 20.4 y | 21 units, 4.2 y |
| **Branch masteries** (First Cargo stays on Rocketry) | **116 units** | **23.3 y** | **28.2 y** | 41 units, 8.2 y |

**Ruled: masteries (Ben, 2026-12-28).** The 23 years rests on them. The rule reads simply: finish most of the branches you choose.
Changing what a quest requires costs no save compatibility.

**Ruled: every campaign, Ben's own included (Ben, 2026-12-28).** His run goes from about 2.4 years from a base to about 11.
No save has to carry which rule it was started under.

### 3.3 The same rule, age by age

Every later age works alike: six branches, all open on arrival, one quest at the end of each.

| Age | Tree, units | RP to finish | Years to finish at 726 | Quests to leave | Cheapest way out | Years at 726 |
|---|---|---|---|---|---|---|
| 1 Digitisation | 413 | 722,750 | 83.0 | 4 of 5 | 116 | 23.3 |
| 2 Space Colonisation | 266 | 465,500 | 53.4 | 3 of 6 | about 105 | 21.1 |
| 3 Space Industrialisation | 254 | 444,500 | 51.0 | 3 of 6 | about 93 | 18.7 |
| 4 Megastructures | 244 | 427,000 | 49.0 | none | none | none |

- **Three of six, not four.** Later branches cost about the same as today's but there are fewer. Four would be 142 units
  in age 2: 28½ years before any wandering, and over half the tree.
- These are floors for a player who buys nothing else. A real player will wander, so 30 years is the working target.
- Reaching Megastructures takes at least 63 years: about 2023.
- Digitisation's 83 years just breaks the "richest nation finishes inside 80" rule at 2 institutes, and meets it at 4.

### 3.4 What a nation gives up

**Digitisation choices no longer shape the next tree.** Every nation arrives to the same six branches.
What still differs is what it holds: its techs, its industry, and which quest bonuses it earned.

**What it gains.** Everyone who arrives can work toward a moon base, so no nation can lock itself out by accident.

---

## 4. Content

**Sizes.** A *standard branch* is 11 nodes, 31 units and 3 majors, as Extraction is today.
A *wide branch* is 14 nodes, 41 units and 4 majors.

**Marks.** **[E]** the system exists and the node can be read now. **[L]** the system exists but needs a new lever for a nation.
**[N]** needs a new system, designed first.

| Age | Branches | Nodes | Units | Majors |
|---|---|---|---|---|
| 1 Digitisation | 10 | 132 − 6 + 8 = 134 | 399 − 18 + 32 = 413 | 45 |
| 2 Space Colonisation | 6 | 94 | 266 | 24 |
| 3 Space Industrialisation | 6 | 86 | 254 | 25 |
| 4 Megastructures | 6 | 83 | 244 | 24 |
| **All** | | **397** | **1,177** | **118** |

### 4.1 Digitisation: make it work, then add four clusters

**First, wire the dead nodes.** Of the 41, three go with the cut quests (Open Markets, Broad Consensus, Blue Water), leaving 38.
The levers, by how many wholly dead nodes each frees:

| Lever | Dead nodes it frees | Note |
|---|---|---|
| Discontent, for "unrest" | 8 | The store waits on "unrest"; the game carries Discontent. Mostly rewording |
| Unit and ship strength by nation | 8 | One fold in the strength read |
| Marketplace trade capacity | 4 | Three travel nodes and a mastery |
| Building fuel draw | 3 | All of Energy's travel |
| Nuclear Plant (a building) | 3 | A new building; today the major opens nothing |
| Tax yield | 2 | Social Insurance. Broad Consensus goes with the cut quests |
| The rest, one or two each | 13 | Roads, launch cost, pad cost, muster time, tariffs, sentiment, Alarm and others |

**Then four clusters of one minor and one major**, eight nodes and 32 units:

| Branch | Major | What the player gets | |
|---|---|---|---|
| Order | **Public Health** | Medicine shortages raise half the Discontent; gives Order its missing second arm | [L] |
| Freight | **High-Speed Rail** | Rail carries its Logistic Points further from the capital | [L] |
| Energy | **Grid Interconnection** | Neighbouring provinces share power, so one plant covers more ground | [L] |
| Markets & Orbit | **Rover Programme** | Rovers prospect faster and cost less to launch | [L] |

### 4.2 Space Colonisation

**Two halves: a colony on the moon, and artificial intelligence at home.** Six branches, all open on arrival.

| Branch | Tree | Majors | Nodes | Units |
|---|---|---|---|---|
| **Artificial Intelligence** (was Orbital Assembly) | Production | **Data Centres** [E]. **Applied AI** [E]. **AI Services** [L]. **Autonomous Works** [L] | 16 | 45 |
| **In-Situ Propellant** | Production | **Off-World Bases**: the Lander, moon only [E]. **Ice Extraction**: water from moon ice [E]. **Electrolysis Plants**: propellant on the moon [E] | 14 | 37 |
| **Moon Industry** (was Asteroid Prospecting) | Production | **In-Situ Smelting**: steel from regolith, its recipe exists [E]. **Sealed Habitats**: bases need less water and food [L]. **Airless Solar**: solar arrays run faster on airless ground [L] | 14 | 37 |
| **Interplanetary Convoys** | Network | **Cargo Rockets**: +50% payload [E]. **Reusable Boosters**: half the wear [E]. **Orbital Tugs**: clear debris [E]. **Cargo Depots**: the Cargo hold stores and feeds rockets [N]. **Orbital Market**: the station's Market module trades [N] | 18 | 53 |
| **Settlement** (new) | Network | **Founding Charter**: a Lander carries twice the colonists [L]. **Colony Schools**: base centres grow and qualify faster [L]. **Local Assembly**: less Discontent in off-world provinces [L]. **Open Skies**: less Alarm toward you [E] | 13 | 39 |
| **Space Force** | Military | **Frigates** [E]. **Orbital Bombardment** (trap: Alarm) [E]. **Orbital Defence Battery** [E]. **Cruisers** [E]. **Orbital Early Warning**: interceptors hit more missiles [L] | 19 | 55 |

The five authored branches take the Digitisation trim, three travel nodes each instead of six (BL-1720 (Early Space trim)).

**Set aside, not lost**: Twin Pads, Orbital Traffic Rules, Deep-Space Telescopes, Signals Intelligence.

#### Artificial intelligence as a home industry

**Most of this exists.** The good is *Intelligence*: a Data Centre makes it from computers and grid power
(BL-1892 (intelligence and Applied AI), `RESOURCES.md` § Era goods). Applied AI then opens a method on fifteen buildings,
from the Steel Mill to the Food Processor, for ×1.3 output.

It is home-bound already. Intelligence is a grid good like power: never cargo, and used only in the market that made it.

**What was wrong is where it sat.** It shared a branch called Orbital Assembly with Quantum Computing, behind a quest.
It now has its own branch, open to all, following the pattern of every era good: a narrow use first, then a spread.

| Step | Major | What it does | |
|---|---|---|---|
| 1 | **Data Centres** | The building, and the good | [E] |
| 2 | **Applied AI** | Fifteen home industries may draw it for more output | [E] |
| 3 | **AI Services** | Large cities buy it, as they buy computers once the Internet is held | [L] |
| 4 | **Autonomous Works** | A building on an Applied AI method needs fewer workers, at home or on the moon | [L] |

- **AI Services gives it a second buyer** *(ruled)*, so a Data Centre is worth building before every factory has been upgraded.
- **Autonomous Works is the political one.** Fewer jobs at home could raise Discontent, which gives the branch a cost. A candidate only.
- **It is the first grid good a household buys.** A city can buy it only where a Data Centre serves its own market.
  `POPULATION.md` leaves household power open, and this ruling does not settle that.
- **One thing to settle when it is designed.** *Intelligence* reads like spying, so the player may be better served by *Artificial Intelligence* on screen.

#### Its six quests

| Quest | Goal | State |
|---|---|---|
| Thinking Machines | Two Data Centres fully staffed for 24 months | Reworded; no stock ledger |
| Refuelled Off-World | As now | A month count or a mark |
| Interplanetary Trade | A rocket of yours brings home cargo mined on the moon | New goal; the old one needs two foreign bodies |
| Orbit Held | As now | A month count |
| Moon Industry's | A Steel Mill on the moon fully staffed for 24 months | New; Fusion Economy moves to age 3 |
| Settlement's | A moon base's Discontent stays below its bite for 24 months | New |

### 4.3 Space Industrialisation

Six branches, all open on arrival.

| Branch | Majors | Nodes | Units |
|---|---|---|---|
| **Landings & Lanes** | **Planetary Landers**: bases on the rocks and in the belt [E]. **Heavy Lifters**: +50% payload [E]. **Waystations**: rockets refuel at a station on the way [N]. **Far Landers**: bases on the giants' moons [E] | 14 | 41 |
| **Fusion Power** | **Helium-3 Fusion**: fusion cells and the reactor [E]. **Fusion Drive**: ships that reach the giants [E]. **Skimmer Stations**: fuel gas from a giant's orbit [N]. **District Reactors**: one reactor powers several provinces [L] | 14 | 41 |
| **Belt Industry** | **Superconductors** [E]. **Carbon Nanotubes** [E]. **Asteroid Smelting**: steel from iron-nickel, its recipe exists [E]. **Deep Drilling**: water and heat from under the ice [L] | 14 | 41 |
| **Machine Industry** | **Quantum Computing**: far more artificial intelligence from each Data Centre [E]. **Autonomous Colonies**: bases run with few people [L]. **Closed-Cycle Industry**: less Load per batch [N]. **Carbon Capture**: a building that removes Load [N] | 14 | 41 |
| **Colonial Rule** | Pair: **Chartered Colonies** (calm, lower yield) or **Direct Rule** (full yield, autonomy rises) [N]. **Colonial Capitals**: a second supply headquarters off-world [L]. **Colony Exchange**: goods move between a nation's own colonies at less cost [L]. **Emissions Accord**: signatories cut Load together [N] | 16 | 49 |
| **Deep Fleets** | **Troop Landers**: land units cross between bodies [N]. **Point Defence**: ships shoot down missiles [L]. **Drone Carriers**: a hull with its own strike craft [L]. **Battleships**: a hull above the Cruiser [L] | 14 | 41 |

**Set aside**: Predictive Markets, Standing Lanes, Buffer Stocks, Orbital Sunshade, Core Sampling, Belt Tracking, Autonomous Rovers.

### 4.4 Megastructures

**What replaces Dimensional: the transit ring.** Two huge accelerator rings, one at each end of a route.
One throws a ship, the other catches it, and every crossing burns antimatter.

There is no folded space in it. It is a building project a nation finances, fuels, defends and can lose.

- **How it plays.** A finished pair adds a cheap, fast link to the orbital graph, which already prices every route.
- **Why it feeds Trade.** The owner may let others through and charge a toll. Antimatter gains the buyer it lacks today.
- **Why it feeds Conflict.** Both ends must be held. A ring is a chokepoint, and shutting a rival's is worth a war.
- **What limits it.** Antimatter is slow to make, and a ring without it is only a station.

**One rule carries every megastructure**: it is built in stages by delivered goods, over years, and each stage works before the next.
`CONCEPT.md` sets the bounds: tools the player wields, capped, with mega-mining in the belts only.

Six branches, all open on arrival. Majors are all [N] unless marked.

| Branch | Majors | Nodes | Units |
|---|---|---|---|
| **Transit Rings** | **First Pair**: one pair between two nodes. **Ring Network**: up to three pairs. **Heavy Rings**: fleets may cross, not only rockets. **Launch Loop**: boost-free launches from home. **Ring Tolls**: charge other nations to cross | 16 | 49 |
| **Antimatter** | **Containment**: opens the Antimatter Works, whose recipe exists [E]. **Antimatter Drives**: the longest-ranged ships [L]. **Antimatter Reactors**: power for a whole body. **Safe Storage**: a lost store does less damage | 14 | 41 |
| **Collector Swarm** | **First Collectors**: power from the star, capped. **Power Beaming**: sends it to any body. **Asteroid Capture**: move one rock to home orbit. **Mass Drivers**: bulk ore without rockets | 14 | 41 |
| **Living Worlds** | **Habitat Segments**: a city built in orbit. **Spin Gravity**: it grows as a ground city does. **Air Works**: habitability on an airless body. **Climate Mastery**: a body's Load set by choice | 14 | 41 |
| **Commonwealth** | **Shared Works**: several nations build one megastructure. **Transit Treaties**: free passage for a friend. Pair: **Union** or **Hegemony** | 14 | 41 |
| **Guardian Works** | **Ring Fortress**: guns on a ring. **Ring Denial**: shut a rival's link; trap, raises Alarm. **Moving Fortress**: a station that travels | 11 | 31 |

**Set aside**: Machine Laboratories, Perfect Logistics, System Mind, Shared Markets, Ocean Works, Habitat Port.

This age is a direction. It should not be authored before Space Industrialisation has been played.

---

## 5. Tracking the quests

**One small system covers all five: a saved deed record for each nation** (`RESEARCH.md` § Quests key the next age).
It holds two kinds of entry:
a count of months in a row, and a mark that something happened once. § 3.2 says which each quest needs.

That was designed before as BL-1285 (quest deed state). Ben dropped it on 2026-10-15 with "reinvent if needed".
Its rule was good and should return: a deed reads a real quantity, never a counter invented to unlock a node.

**The same record serves the later ages.** All six goals in § 4.2 fit it.

**Two kept quests also give a bonus of their own**: First Cargo to Orbit (launch propellant) and Proven Readiness (muster time).
With quests no longer opening branches, that bonus is what the player gets beyond the count.

### Rivals and quests

A rival's research scorer already considers a Digitisation quest once its deed is met, and never sooner.
So a rival leaves home only when ordinary play happens to meet four of these deeds. The staffing goals should come more naturally
than the old ones did, but that is a guess until measured.

**Making rivals pursue deeds would be new AI behaviour, and is not proposed here.** The first step is to count, over the seed library,
how many rivals meet four on their own. `tools/verify/deed_census.cpp` counts it.

**A first reading, 2026-12-29: ten years, two seeds, 73 nations, the player idle.** 49 met Strategic Reserve and
8 met Proven Readiness, all by winning a war: none held ten supplied units. No rocket delivered. **No nation had built a Computer Works or a Propellant Plant**,
so those two quests were out of reach before staffing came into it.

**Why neither plant stands (2026-12-29, fifty years, the same two worlds).** Neither needs a technology. No rival met four quests
by 2010; three was the most, and 12 of 67 held that many.

| Plant | What stops it | First one stands |
|---|---|---|
| Computer Works | Its demand test. Every market wants computers and most sites can get the inputs, but the build is vetoed for want of buyers | 1996-2000 in one world, never in the other |
| Propellant Plant | No spare refined fuel; Launchpads, its buyers, start about 1975 | 1971-1980 |

**The demand test is on the wrong scale.** It sets a plant's output over its build time against one tick's demand. In quarters that
was three quarters of output against a quarter's demand. When the tick became a month it became seven months against one month,
2.3 times stricter. A works makes 2.7 computers a month, and was refused by every market wanting under about 9; the best wanted under 8.

**Trial, not kept:** with the old scale back, rivals hold 2 and 7 Computer Works by 1970, and by 1995 10 and 15 rivals have met
Domestic Chips. One rival of 70 holds four quests by 1995. Two warnings: silicon was overbuilt (about 170 and 150 plants, with full shelves), and
Propellant Plants came later in one world.

**Built, with saving (2026-12-29).** The corrected test does open Computer Works, but rivals then spend the money their
Launchpads need: a rival builds one only with twice its cost in hand.

| By 1995, seeds 0 / 46 | Before | Corrected | Corrected, and rivals save |
|---|---|---|---|
| Rivals meeting Domestic Chips | 0 / 0 | 13 / 12 | 10 / 11 |
| Rivals meeting Propellant at Scale | 10 / 9 | 0 / 3 | 11 / 9 |
| Launchpads | 13 / 12 | 2 / 2 | 14 / 19 |
| Rivals with four quests | 0 / 0 | 0 / 1 | 3 / 3 |
| Plants running at month 50, sixteen worlds (target 80.1%) | 80.5% | 77.7% | 77.7% |

Capping a market at 1.25 or 1.5 times what it wants did not help: 79.6% and 78.1%, with 1 to 3 Launchpads by 1990. The strict test
had been leaving the space money unspent by accident. **Ruled: a rival may save for its Launchpad (Ben, 2026-12-29)**;
the rule is in `../ai/AI_OPPONENT.md` § 11.

**Two things to know.** Month 50 is still missed: rivals build more plants early, more of them run, but a smaller share.
No rival is saving that early, so saving does not help it (NR-1468). And some saves are long. Across both
worlds, 22 of 57 ran past 36 months, 10 of those ending in a Launchpad; the longest was 90. A nation spending on its army is the likely cause.
 Turning on startups (`../politics/NATIONS.md` § 3) did not help.

**Why more plants idle at month 50 (2026-12-29, sixteen worlds).** It is food. Food plants are 197 of the 244 extra idle plants, and
140 of the 156 extra ones closed after running. Their owners closed them after a year of losses. In six worlds the closures sat in 26 of 157 markets.

| Those markets, median | Month 3 | Month 20 | Month 30 | Month 40 |
|---|---|---|---|---|
| Food made, against demand | 0.65 | 1.42 | 1.66 | 1.22 |
| Farm produce, against demand | 2.02 | 0.83 | 0.86 | 1.65 |
| Food price, against base | 1.28 | 0.64 | 0.62 | 0.74 |
| Produce price, against base | 0.57 | 0.74 | 1.05 | 0.73 |

These markets began short of food, with produce to spare. Rivals rushed in, food fell below two thirds of its base price, the plants
outbid each other for produce, and the weakest closed. A rival prices a new plant at the day's prices, not at the prices its own rush will leave.
The strict old test had held the rush back by accident.

**Two stricter checks, tried and not kept:** counting every buyer of the input, households included, reads 78.3%. That and stopping at
what the market wants reads 76.6%, with fewer plants.

**Pricing a new plant at the prices it will leave (2026-12-29).** It counts the plants under
construction and in the build queue. Each row is one setting; the quest columns are seeds 0 / 46 by 1995.

| Setting | Month 50 | Running of built | Domestic Chips | Four quests |
|---|---|---|---|---|
| Today's prices | 77.7% | 3,201 of 4,122 | 10 / 11 | 3 / 3 |
| Forecast, buyers' demand held still, 35% margin | 81.1% | 3,191 of 3,934 | 0 / 0 | 0 / 0 |
| Forecast, buyers answer the price, 35% margin | 79.8% | 3,154 of 3,951 | 0 / 3 | 0 / 0 |
| The same, 15% margin | 78.7% | 3,174 of 4,031 | 3 / 3 | 1 / 1 |
| The same, no margin | 78.7% | 3,207 of 4,073 | 8 / 7 | 3 / 2 |

The one setting that passes month 50 does it on a wrong forecast. Where nobody makes a good it sits at the price ceiling and few buy;
holding those few still makes every first Computer Works look like a loss. No setting reaches 80.1% and keeps the quests.
**Ruled: use the forecast with no margin, and lower the month-50 target to 78% (Ben, 2026-12-31, NR-1468).** On sixteen
unseen worlds it reads 80.9%, against 79.2% without it. The rule is in `../ai/AI_OPPONENT.md` § 2B.
Forecasting mines' prices as well was worse, 77.8%.

**First Cargo to Orbit cannot be met before the gate, by anyone.** A cargo rocket flies between two Launchpads of your own on two bodies.
A pad off home needs a base, a base needs *Off-World Bases*, and that is a Space Colonisation technology behind the gate.
So "any four of five" would mean the other four, all of them.

If too few still reach four, Ben chooses between a lower number and a new grant.

---

## 6. Build order

Sizes: **S** one or two files, **M** one system, **L** several systems or a save-format change.

| # | Slice | Size | Needs | Delivers |
|---|---|---|---|---|
| 1 | **Dead nodes, cheap half**: Discontent, strength, trade capacity, fuel draw, tax yield | M | — | Most of the 38 dead nodes work |
| 2 | **Space Colonisation around the moon**: trim, move the asteroid chain and Quantum Computing out, cut the six quests, give artificial intelligence its branch | M | Decision 4 | No impossible quest and no dead branch |
| 3 | **Deed record**, and the five quests | M | — | Quests can be finished |
| 4 | **The quest gate**: move four quests to their masteries, count four, open every branch, show progress on the research panel | S | 2, 3 | The short path closes |
| 5 | **Measure**: rivals' deeds met, first launch, first base, over the seed library | S | 4 | The gate number is tested, not guessed |
| 6 | **Dead nodes, the rest**, with the Nuclear Plant | L | 1 | No dead node left |
| 7 | **AI Services and Autonomous Works** | M | 2 | Artificial intelligence reaches households and labour |
| 8 | **Space Colonisation's other new majors** | L | 2, 3 | The moon age is full. The [N] majors need design first |
| 9 | **Digitisation's four clusters** | M | 6 | 134 nodes |
| 10 | **Trees for any number of ages** | L | — | See below. Needed before age 3 |
| 11 | **Space Industrialisation**, designed then built | L | 8, 10 | Every other body opens |
| 12 | **Megastructures**: transit rings and antimatter first | L | 11, played | Shorter routes, and a buyer for antimatter |

**Ruled: dead techs before new ones (Ben, 2026-12-28).** So slices 1 and 6 come before any slice that adds a major.

**Slice 2 adds nothing new, and can run beside slice 1.** It is cheap now and dearer later. Held techs are saved by position, so removing nodes needs a save conversion, in both trees. No nation can hold a quest today.
Ben holds no Space Colonisation node yet, but he is about 2.4 years from being able to.

**Adding nodes is safe if they go at the end of the store.** An older save has fewer positions and still loads.
Only inserting or removing in the middle needs a conversion, and the code already has one for the last trim.

**Slice 2 has a trap.** A recipe is locked only while some node names it, so removing the node would open superconductors to everyone.
The moved recipes need a key no tree carries yet, as the Antimatter Works has today.

**Slice 10 exists because the code knows exactly two trees.** Digitisation and Space Colonisation each have their own fields, queue and functions.
A third written the same way would copy all of it again, in the save, the panel, the rival scorer and the verify calls.

**How this meets the roadmap.** Discontent by province and climate belong to v0.6.0, and other bodies to v0.8.0.
Slices 1 to 7 need neither; Settlement waits on v0.6.0, and so does the Emissions Accord.

---

## 7. Decisions for Ben

| # | Decision | State or recommendation | The main cost of it |
|---|---|---|---|
| 1 | How many ages, and their names | **Ruled: four**, as named above | A shorter campaign |
| 2 | What opens Space Colonisation? | **Ruled: any 4 of 5 quests, all branches open.** Quests at the ends of their branches. Every campaign, his own included | Needs the deed record first; rivals may lag |
| 3 | Do all other bodies open in Space Industrialisation, near ones first? | Yes | A crowded age, staged by its landers |
| 4 | Move superconductors, fusion, quantum and nanotubes into it? | **Ruled: yes** | The moon age has fewer goods; artificial intelligence fills part of the gap |
| 5 | Do households buy artificial intelligence? | **Ruled: yes, large cities** | The first grid good a household buys |
| 6 | How long between ages? | 30 years for the first, about 45 for each later one, by a dearer RP unit | Slower later ages; the multiplier waits on a playtest without stops |
| 7 | What comes first: dead nodes, or new ones? | **Ruled: dead nodes** | New ages arrive later |
