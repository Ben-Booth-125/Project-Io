# Project Io — The Digitisation Tree

> **Settles:** the nodes of the Digitisation age's tech tree — its three trees, ten branches,
> clusters, pairs, masteries and quests · every node's advantage, ring and
> requirements · the quests that open the next age · which node unlocks each near-space
> thing · the traps the tree carries for Era 1.
> **Not here:** the grammar every age's tree obeys, research points and the queue (../RESEARCH) ·
> what Era 1 is and what opens the next (../ERAS) · what a recipe or building does once
> unlocked (../PRODUCTION).
> **Confused with:** ../RESEARCH.md, ../../generation/trees/TREES.md (retired),
> ../../research/ERA1_TECH_LANDSCAPE.md.

The Digitisation tree is the tech tree of the age the campaign opens in, 1960 onward (`../ERAS.md`
§ Era 1). Every nation starts holding none of it (`../RESEARCH.md` § Who holds technology). It is the
first tree cut to the grammar in `../RESEARCH.md` § The shape of an age's tree: its nodes lie in three
trees of ten branches, on four rings — each branch's common spine, and the kit nodes that lengthen the
arms of Force and Air & Signals (§ Kit). The generated table below gives the count.

**The tree was trimmed to fewer, heavier nodes (Ben, 2026-11-19, BL-1712 TECH_TREE_TRIM).** Each
branch's six travel nodes became three at double strength; a minor that only repeated its major's
buff at a smaller size was folded into the major; kit minors on one subject became one node; the
joints and the placeholder clusters were cut. Every kit item and every space unlock survived, on
the node that absorbed it. The scored review the cut was taken from is
`../../development/drafts/tech_tree_trim_review.json`.

The store is `digitisation_tree.json`, canonical for every node; this document owns the prose and
carries the store's tables, rendered by `node tools/session/tech_tree_store.js digitisation`, which
also checks the store against the grammar (`--check` fails on a stale table or a broken rule).

**Every advantage, cost and deed here is a placeholder, to be re-priced in play (Ben, 2026-10-10).**
The shape is the design; the numbers are where it starts.

---

## The three trees

| Tree | Thesis | Branches |
|---|---|---|
| **Production** | what the nation can extract and make | Extraction · Processing · Energy |
| **Network** | how the nation moves goods and word, and keeps its people and neighbours calm | Markets & Orbit · Freight · Accord · Order |
| **Military** | what the nation can field, on land, in the air and at sea | Force · Air & Signals · Naval |

Arranged in a ring, the trees sit Production, Network, Military, and each branch's neighbours are the
branches beside it — including the branch across a tree boundary.

**The third tree is the military, and holds every military technology (Ben, 2026-12-28).** *"We should
rework the state part of the tech tree to be military, and move the military techs to there."* Force takes
the armour nodes Processing carried. Radar, sights, drones, air defence, electronic warfare, airframes and
long-range missiles make a branch of their own, **Air & Signals**. Order and Accord, which arm nobody, stand in
Network. A nation that wants industry and space can pass the whole Military tree by.

**Markets and Signal & Orbit are one branch, Markets & Orbit (Ben, 2026-12-28).** *"Let's merge the branches
for Markets and Signal & Orbit, they both have mainly one chain."* Each brought one arm: trade runs down one,
the telephone and the computer down the other, and the way to orbit follows Electronic Settlement. The nodes whose whole advantage was a share of national research were cut with it.

## One branch, node by node

Every branch has the same spine (`../RESEARCH.md` § Links require); the two kit-bearing land and air branches
lengthen its arms with kit clusters (§ Kit):

| Ring | Nodes |
|---|---|
| 1 | Travel I → the first cluster's minors |
| 2 | The first cluster's major (needs its minors) → two arms, each opened by a travel node (II and III) |
| 3 | Each arm's cluster minors |
| 4 | Each arm's major (needs its minors) → the branch's **mastery** (needs both majors) |

A cluster has one minor or two (`../RESEARCH.md` § Links require). A branch's **quest**, where it has one, hangs off
its mastery and costs a quest's base (`../RESEARCH.md` § Cost). A pair cluster has one minor and two
majors, of which a nation may hold one.

**Wind Power is a major (Ben, 2026-11-07), off Energy's spine.** It opens a recipe, so it costs what
any major costs. It has no minors of its own: it needs Fuel Economy II and Fuel Economy III, the
first node of each arm, so the two paths into it are the branch's own. No minor or mastery needs it.

**Offshore Drilling opens Mechanised extraction (Ben, 2026-12-15).** The Mechanised method
(`../PRODUCTION.md` § Extraction methods) waits on an early technology of the Extraction branch, not
on day one. A node that opens a recipe is a major (above), and Offshore Drilling is the branch's
first: three steps in, and on the way to every other node of the branch, so no nation that works at
extraction misses it. It adds no node and no cost.

## Travel themes

A branch's three travel nodes all carry its theme; its mastery carries it at one and a half times
a travel node's strength: nine points of its theme over a branch walked whole. **A theme that raises throughput is
smaller (Ben, 2026-12-28)**: +1% a travel node and +2% at the mastery, since it stacks with the branch's majors.

| Branch | Each travel node | Mastery |
|---|---|---|
| Extraction | +1% throughput at every extraction building | Resource Base, +2% |
| Processing | +1% throughput at every processing building | Industrial Depth, +2% |
| Energy | −2% power draw at every building | Energy Security, −3% |
| Markets & Orbit | +2% trade capacity at every Marketplace | Market Depth, +3% |
| Freight | −2% logistics cost | Logistics Backbone, −3% |
| Force | +2% strength for every land unit and air wing | Combined Arms, +3% |
| Air & Signals | Airframe Works and Drone Works +1% throughput | Air Power, +2% |
| Naval | +2% strength for every ship | Sea Power, +3% |
| Order | −2% Discontent in every province | Civic Trust, −3% |
| Accord | −2% Alarm toward you | Diplomatic Standing, −3% |

**No joints.** Nothing sits between two branches (`../RESEARCH.md` § Links require).

## The traps

The tree carries Era 1's red herrings — technologies whose cost is the Alarm they raise
(`../ERAS.md` § Mistakes compound):

| Trap | Where |
|---|---|
| **Escalator** — real defence, and every rival's Alarm rises | *Strategic Deterrent*, paired with *Survivable Forces* (Accord) |
| **Inverse herring** — looks aggressive, stabilises | *Survivable Forces* |
| **Legibility trap** — the capability is fine; being seen to hold it is the cost | *Civil Nuclear Power* (Energy), softened by *Reactor Safety* |
| **Interdependence severer** — autarky that cuts the ties holding Alarm down | *Import Substitution*, paired with *Free-Trade Accords* (Accord) |
| **Domestic destabiliser** — order now, Discontent later | *Mass Surveillance*, paired with *Mass Television* (Order) |

## No placeholders

The tree reserves no room for espionage or politics (`../RESEARCH.md` § No placeholders). When either
system lands it brings its cluster: espionage on Force, politics on Markets & Orbit and Order.

## Quests and the next age

**Five quests, and any four open the next age** (Ben, 2026-12-28; `../RESEARCH.md` § Quests key the next age), beside
reaching space (`../ERAS.md` § Era 1 → Era 2 gate). Holding four opens every branch of the Space Colonisation tree
(`EARLY_SPACE_TREE.md`) at once. No quest keys a branch of its own, and all five can be done at peace.

**Four sit at the ends of their branches (Ben, 2026-12-28).** Each needs its branch's mastery; First Cargo to Orbit needs
Rocketry, which the gate asks for anyway. The cheapest four with Rocketry cost 116 units, about 23 years at 726 RP a month.

| Branch | Quest | Needs | Deed |
|---|---|---|---|
| Extraction | Strategic Reserve | Resource Base | Five Mines or Oil Platforms fully staffed for 12 months |
| Processing | Domestic Chips | Industrial Depth | A Computer Works fully staffed for 24 months |
| Energy | Propellant at Scale | Energy Security | A Propellant Plant fully staffed for 24 months |
| Markets & Orbit | First Cargo to Orbit | Rocketry | One rocket delivers to another body |
| Force | Proven Readiness | Combined Arms | A war won, or ten land units kept in full supply for 24 months |

**Six quests are cut**: Open Markets, Ten Lanes, Broad Consensus, Quiet Borders, Blue Water and Command of the Air. Each
keyed a branch the next age never held. Freight, Order, Accord, Air & Signals and Naval carry no quest.

## Kit

**Military kit is researched here (Ben, 2026-10-27), one node per technology (Ben, 2026-11-03).**
A kit node opens its technology's item in every class it fits — the assault rifle for infantry,
motorised and mechanised alike — so 30 nodes open the catalogue's 90 later land and air items
(`../../military/MILITARY.md` § The kit). Twenty-four are kit nodes of their own; six existing
nodes also open kit beside their own advantage: *Armoured Carriers*, *Early Warning Radar*,
*Mechanised Divisions*, *Precision Munitions* and *Airmobile Forces* in Force, *Numerical Control*
in Processing.

**Kit lives by subject in the Military tree** (Ben, 2026-12-28): small arms, anti-tank missiles, guns,
armour and vehicles in **Force**; airframes, sensors, fire control, drones, networked kit and long-range
missiles in **Air & Signals**; every ship's kit in **Naval**. One item, composite tracks, rides
*Numerical Control* in Processing. No kit node requires a
node of another branch (Ben, 2026-11-03); the tie between them is the goods — later kit draws
computers off the shelf.

## Naval

**Naval is a branch of its own (Ben, 2026-11-05).** It opens ships' hulls, armament and sensors in the
three slots of `../../military/MILITARY.md` § Sea, for the four classes. It obeys the grammar every branch
does (`../RESEARCH.md` § The shape of an age's tree): travel nodes with one stacking buff, clusters of
one or two minors feeding a major, a mastery, and one quest keying the next age's branch.
No Naval kit node requires a node of another branch.

It closes the Military tree on the ring. Its clusters follow the slots: the first opens hulls, the
second armament, the third sensors, each with one minor opening the slot's first items for the
surface classes and the submarine alike, and a major for the later rung of every class. Six nodes
open the ships' 22 later items. Its travel nodes carry one
stacking buff to every ship, and its quest's deed is keeping a sea zone through a war.

**Kit clusters lengthen the existing arms (Ben, 2026-11-03).** Each is one or two minors feeding a
major, laid in line along an arm: its minors hang off the arm node before them, and the arm's next
node hangs off its major, so the arm's rim cluster sits later. No cluster is a pair. Minors open
gen-1 and gen-2 items; a cluster's surge item sits on its major, and so does a single item that
would otherwise be a minor of its own (Ben, 2026-11-19).

| Branch | Left arm (to its rim major) | Right arm (to its rim major) | Nodes |
|---|---|---|---|
| Force | Travel II → *Anti-Tank Missiles* → *Fire-and-Forget Missiles* → *Airmobile Forces* | Travel III → *Reactive Armour* → *Rocket Artillery* → *Active Protection* | 21 |
| Air & Signals | Travel II → *Low-Observable Airframes* → *Long-Range Precision Strike* | Travel III → *Integrated Air Defence* → *Networked Warfare* → *Loitering Munitions* | 18 |

**Artillery's kit rides the clusters it belongs to.** Self-propelled guns are *Tracked Chassis*'s and
*Active Protection*'s chassis, precision shells are *Precision Munitions*' guided shells, and
counter-battery radar rides *Rocket Artillery* (BL-1643, missile silos; a lone minor until the trim).

Each of the two branches' masteries waits on its left arm alone; the right arm's rim major is no
requirement of the mastery. The space gate, *Rocketry*, has no kit before it.

**An item may open before the earlier rung of its slot**: a slot offers whatever is researched
(`../../military/MILITARY.md` § The lock rule), so a slot's order is not a research order.

**The link lives in two places.** A kit node's store entry carries an `unlock_kit` effect naming
its catalogue items, for display; the catalogue's `research_node` (`src/world/unit_designs.cpp`) is
what the lock rule reads. `tools/session/tech_tree_store.js --check` holds the two equal both ways.

**The age runs slower with its kit (Ben, 2026-11-03).** The kit raises the whole age from 1087 to
1423 cost units, about 31% more, and the RP unit is not re-tuned to absorb it. Naval raises it again to
1536, about 8%, on the same rule (Ben, 2026-11-05). The trim (Ben, 2026-11-19) takes it to 1160, about
24% less; the RP unit is not re-tuned for that either, and the first-major interval is re-measured
against the trimmed tree (`../RESEARCH.md` § Cost).

## Space unlocks

**Near space is researched here** (`../SPACE_ASSETS.md`): the launch and the satellite, the
Astronaut Training Centre, the station core, all but one of the station modules, and the first grid
upgrade. Far space — hulls, drives, the propellant loop's buildings, the Shipyard module and the
last grid upgrade — is the next age's (`EARLY_SPACE_TREE.md`). Each unlock is a `mechanic` effect
whose key is a constant in `src/world/space_tech_keys.hpp`, and each key sits on one node.

**Space is one short run (Ben, 2026-12-28).** *"It also follows nicely to have space stations be workable
right after rocketry, with all the modules in one place."* On Markets & Orbit, *Electronic Settlement* leads through *Trade Desk III* and *Pad Ground Support*
to **Rocketry**, and Rocketry leads straight to **Orbital Stations**.
Rocketry opens the launch, the satellite, the station core and the Astronaut Training Centre. Orbital Stations opens every module but the
Shipyard, and the first grid upgrade. It is a major with no minors of its own: Rocketry is its one way in.

| Key | Unlocks | Node | Branch |
|---|---|---|---|
| `space_dispatch` | Launch; the satellite; convoys to other bodies | Rocketry | Markets & Orbit |
| `astronaut_training` | The Astronaut Training Centre | Rocketry | Markets & Orbit |
| `space_station_core` | The station core | Rocketry | Markets & Orbit |
| `space_module_research` | The Research module | Orbital Stations | Markets & Orbit |
| `space_module_defence` | The Defence module | Orbital Stations | Markets & Orbit |
| `space_module_observatory` | The Observatory module | Orbital Stations | Markets & Orbit |
| `space_module_power` | The Power module | Orbital Stations | Markets & Orbit |
| `space_module_habitation` | The Habitation module | Orbital Stations | Markets & Orbit |
| `space_module_life_support` | The Life support module | Orbital Stations | Markets & Orbit |
| `space_module_fuel_depot` | The Fuel depot module | Orbital Stations | Markets & Orbit |
| `space_module_dock` | The Dock module | Orbital Stations | Markets & Orbit |
| `space_module_cargo_hold` | The Cargo hold module | Orbital Stations | Markets & Orbit |
| `space_module_microgravity_factory` | The Microgravity factory module | Orbital Stations | Markets & Orbit |
| `space_module_comms_relay` | The Comms relay module | Orbital Stations | Markets & Orbit |
| `space_module_market` | The Market module | Orbital Stations | Markets & Orbit |
| `space_grid_7x5` | The 5 × 3 → 7 × 5 station upgrade | Orbital Stations | Markets & Orbit |

**The core opens a tech before the modules.** A nation may put up a bare station on Rocketry alone, and
fits it once it holds Orbital Stations.

## Effects

A node's **advantage** is the player-facing prose; its **effects** in the store are the same
advantage in machine form, one entry per lever (`../RESEARCH.md` § Effects no system reads yet):

| Kind | Fields | Moves |
|---|---|---|
| `modifier` | `subject`, `scope`, `op`, `value` | A named scalar (`modifier_subject`) where the scope matches: `all`, `resource:<good>`, `group:<recipe group>`, `recipe:<recipe>`, `building:<type>` or `site:<named extraction site>` (`site:farm` is the Farm, not a Fishing Wharf drawing the same good). A list of scopes is one modifier per member. `+5%` is `multiply 1.05`; a *+N% national research* share is `add 0.0N`, summed |
| `unlock_recipe` | `recipe` | Closes a registry recipe until the nation holds the node |
| `unlock_structure` | `structure` | The same, for a building type |
| `mechanic` | `key` | A named rule a system switches on |
| `unlock_kit` | `items` | The kit catalogue items the node opens (§ Kit); the catalogue reads the node |
| `unread` | `what`, `waits_on` | Nothing: the lever is a system the game does not carry; `waits_on` names it |

An effect has two states and no third: a system reads it, or it is `unread`. A modifier's sign and
size match its advantage's prose. A quest's **deed** has the same pair: a machine form, or a `deed_effect` of kind `unread`
naming the system it waits on.
Held effects fold in node order. `tools/session/tech_tree_store.js --check` holds the store's
shape; `nation_tech_harness` holds the store to what the code reads.

## Every node

<!-- BEGIN GENERATED NODES (tools/session/tech_tree_store.js) -->

**132 nodes** — 40 travel (0 joints, 10 masteries), 40 minor, 41 major, 11 quest; 0 placeholder nodes. Whole age: 399 cost units.

### Production — what the nation can extract and make

#### Extraction (`PR-EX`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-PR-EX-T1` | Field Practice I | travel | 1 | +1% throughput at every extraction building | — (open) |
| `DG-PR-EX-A1` | Well Logging | minor | 1 | Mines and Oil Platforms +3% throughput | Field Practice I |
| `DG-PR-EX-A` | Offshore Drilling | major | 2 | Extraction sites may run the Mechanised method; Oil Platforms may be placed on shelf sea; Oil Platforms +10% throughput | Well Logging |
| `DG-PR-EX-T3` | Field Practice II | travel | 2 | +1% throughput at every extraction building | Offshore Drilling |
| `DG-PR-EX-T5` | Field Practice III | travel | 2 | +1% throughput at every extraction building | Offshore Drilling |
| `DG-PR-EX-B2` | Rock Bolting | minor | 3 | Mine maintenance -10% | Field Practice II |
| `DG-PR-EX-B` | Deep-Shaft Mining | major | 4 | province building ceiling +50%; Mines +5% throughput | Rock Bolting |
| `DG-PR-EX-C2` | Desalination | minor | 3 | coastal Water extraction sites; Water extraction throughput +5% | Field Practice III |
| `DG-PR-EX-C` | Green Revolution | major | 4 | Farms +10% throughput; Chemical Plants unlock the fertiliser recipe | Desalination |
| `DG-PR-EX-M` | Resource Base | mastery | 4 | +2% throughput at every extraction building | Deep-Shaft Mining + Green Revolution |
| `DG-PR-EX-Q` | Strategic Reserve | quest | 2 | Mines and Oil Platforms +3% throughput. **Deed:** your own stock of crude oil and iron ore covers 12 months of your demand. **Keys next age:** Asteroid Prospecting | Offshore Drilling |

#### Processing (`PR-PC`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-PR-PC-T1` | Shop-Floor Practice I | travel | 1 | +1% throughput at every processing building | — (open) |
| `DG-PR-PC-A2` | Polymer Chemistry | minor | 1 | plastics recipe throughput +5%; Consumer Goods Factories +3% throughput | Shop-Floor Practice I |
| `DG-PR-PC-A` | Bulk Petrochemicals | major | 2 | Chemical Plants unlock the plastics recipe; Fuel Refineries +10% throughput | Polymer Chemistry |
| `DG-PR-PC-T3` | Shop-Floor Practice II | travel | 2 | +1% throughput at every processing building | Bulk Petrochemicals |
| `DG-PR-PC-T5` | Shop-Floor Practice III | travel | 2 | +1% throughput at every processing building | Bulk Petrochemicals |
| `DG-PR-PC-B2` | Photolithography | minor | 3 | Silicon Works +3%, Rare Earth Refineries +3% and Computer Works +3% throughput | Shop-Floor Practice II |
| `DG-PR-PC-B` | Semiconductor Foundry | major | 4 | Computer Works unlock the microchip recipe; Silicon Works +5%, Rare Earth Refineries +5% and Computer Works +5% throughput | Photolithography |
| `DG-PR-PC-C1` | Numerical Control | minor | 3 | Machine Works +3%, Alloy Works +3%, Ordnance Works +3% and Spacecraft Assembly Plants +3% throughput; opens lightweight composite tracks (armour) | Shop-Floor Practice III |
| `DG-PR-PC-C` | Industrial Robotics | major | 4 | every processing building +5% throughput and wages -10%; Computer Works may run Crystal-Wafer computers on the crystals they grow | Numerical Control |
| `DG-PR-PC-M` | Industrial Depth | mastery | 4 | +2% throughput at every processing building | Semiconductor Foundry + Industrial Robotics |
| `DG-PR-PC-Q` | Domestic Chips | quest | 4 | Silicon Works +5%, Rare Earth Refineries +5% and Computer Works +5% throughput. **Deed:** your microchip output covers your own computers demand for 12 months. **Keys next age:** Orbital Assembly | Semiconductor Foundry |

#### Energy (`PR-EN`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-PR-EN-T1` | Fuel Economy I | travel | 1 | -2% power draw at every building | — (open) |
| `DG-PR-EN-A1` | Pipeline Networks | minor | 1 | fuel logistics cost -10% | Fuel Economy I |
| `DG-PR-EN-A` | Catalytic Cracking | major | 2 | Fuel Refineries +10% throughput | Pipeline Networks |
| `DG-PR-EN-T3` | Fuel Economy II | travel | 2 | -2% power draw at every building | Catalytic Cracking |
| `DG-PR-EN-T5` | Fuel Economy III | travel | 2 | -2% power draw at every building | Catalytic Cracking |
| `DG-PR-EN-B1` | Reactor Safety | minor | 3 | each Nuclear Plant raises rivals’ Alarm by 1 instead of 2 | Fuel Economy II |
| `DG-PR-EN-B2` | Uranium Enrichment | minor | 3 | Nuclear Plant throughput +25% | Fuel Economy II |
| `DG-PR-EN-B` | Civil Nuclear Power | major | 4 | unlocks the Nuclear Plant: powers 4 province buildings with no fuel draw. Trap: each one raises every rival’s Alarm toward you by 2 | Reactor Safety + Uranium Enrichment |
| `DG-PR-EN-C1` | Cryogenic Storage | minor | 3 | propellant holding losses -50%; Propellant Plants +3% throughput | Fuel Economy III |
| `DG-PR-EN-C` | Propellant Synthesis | major | 4 | propellant throughput +10% | Cryogenic Storage |
| `DG-PR-EN-M` | Energy Security | mastery | 4 | -3% power draw at every building; Battery Works may make lithium-ion cells; Drone Works may make battery-electric drones | Civil Nuclear Power + Propellant Synthesis |
| `DG-PR-EN-Q` | Propellant at Scale | quest | 4 | propellant throughput +5%. **Deed:** a propellant plant fully staffed for 24 months. **Keys next age:** In-Situ Propellant | Propellant Synthesis |
| `DG-PR-EN-W` | Wind Power | major | 2 | unlocks the Wind Turbine: land power with no fuel; unlocks the Solar Panel Works and the Solar Array: power from panels and batteries, with no fuel chain | Fuel Economy II + Fuel Economy III |

### Network — how the nation moves goods and word, and keeps its people and neighbours calm

#### Markets & Orbit (`NE-MK`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-NE-MK-D1` | Pad Ground Support | minor | 3 | Launchpad build cost -25% | Trade Desk III |
| `DG-NE-MK-D` | Rocketry | major | 3 | the Launchpad may operate (with the staffed pad and propellant reserve); convoys may dispatch to other bodies; satellites and station cores may be launched; the Astronaut Training Centre may be built | Pad Ground Support |
| `DG-NE-MK-Q2` | First Cargo to Orbit | quest | 4 | launch propellant -5%. **Deed:** one convoy completed to another body. **Keys next age:** Interplanetary Convoys | Rocketry |
| `DG-NE-MK-T1` | Trade Desk I | travel | 1 | +2% trade capacity at every Marketplace | — (open) |
| `DG-NE-MK-A2` | Consumer Credit | minor | 1 | household demand in your markets +3% | Trade Desk I |
| `DG-NE-MK-A` | Electronic Settlement | major | 2 | trades settle the tick they clear; Ports earn +25% trade points; your markets pull +5% harder | Consumer Credit |
| `DG-NE-MK-T3` | Trade Desk II | travel | 2 | +2% trade capacity at every Marketplace | Electronic Settlement |
| `DG-NE-MK-T5` | Trade Desk III | travel | 2 | +2% trade capacity at every Marketplace | Electronic Settlement |
| `DG-NE-MK-B1` | Trunk Dialling | minor | 3 | your markets pull +5% harder: they win ground at the edges | Trade Desk II |
| `DG-NE-MK-B` | Packet Networks | major | 4 | trade capacity +30% at every Marketplace; national research +10%; stock holding cost and spoilage -20%; the Internet: households of stratum 2 and up buy computers, and six buildings may run a computer-using method | Trunk Dialling |
| `DG-NE-MK-M` | Market Depth | mastery | 4 | +3% trade capacity at every Marketplace | Packet Networks |
| `DG-NE-MK-Q` | Open Markets | quest | 2 | trade points +5%. **Deed:** trade with the markets of 3 other nations in three months. **Keys next age:** Off-World Exchange | Electronic Settlement |
| `DG-NE-MK-E` | Orbital Stations | major | 4 | station modules may be fitted: Power, Habitation, Life support, Research, Observatory, Comms relay, Dock, Fuel depot, Microgravity factory and Defence; station grids may be upgraded to 7 x 5 | Rocketry |

#### Freight (`NE-FR`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-NE-FR-T1` | Route Planning I | travel | 1 | -2% logistics cost | — (open) |
| `DG-NE-FR-A2` | Gantry Cranes | minor | 1 | Port throughput +10%; -2% logistics cost | Route Planning I |
| `DG-NE-FR-A` | Container Shipping | major | 2 | convoys carry +50% cargo per dispatch; Ports upgrade to Container Ports; -5% logistics cost | Gantry Cranes |
| `DG-NE-FR-T3` | Route Planning II | travel | 2 | -2% logistics cost | Container Shipping |
| `DG-NE-FR-T5` | Route Planning III | travel | 2 | -2% logistics cost | Container Shipping |
| `DG-NE-FR-B1` | Asphalt Paving | minor | 3 | road maintenance -10% | Route Planning II |
| `DG-NE-FR-B` | Motorway Grid | major | 4 | road-tier upgrades cost -30%; road travel time -15%; infrastructure buildings raise the province building ceiling +50% | Asphalt Paving |
| `DG-NE-FR-C2` | Air Traffic Control | minor | 3 | -4% logistics cost | Route Planning III |
| `DG-NE-FR-C` | Jet Freight | major | 4 | perishables and computers travel time -40% | Air Traffic Control |
| `DG-NE-FR-M` | Logistics Backbone | mastery | 4 | -3% logistics cost | Motorway Grid + Jet Freight |
| `DG-NE-FR-Q` | Ten Lanes | quest | 4 | logistics cost -5%. **Deed:** 10 convoy routes served every month for 12 months. **Keys next age:** Orbital Port & Depots | Motorway Grid |

#### Accord (`NE-AC`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-NE-AC-T1` | Diplomatic Corps I | travel | 1 | -2% Alarm toward you | — (open) |
| `DG-NE-AC-A1` | Trade Missions | minor | 1 | sentiment +5 with every nation you trade with | Diplomatic Corps I |
| `DG-NE-AC-Aa` | Free-Trade Accords | major (pair) | 2 | tariffs with accord partners fall to 0; their Alarm toward you -10 | Trade Missions |
| `DG-NE-AC-Ab` | Import Substitution | major (pair) | 2 | tariffs +20%; processing throughput +5%. Severer: rivals’ Alarm +5, export routes thin | Trade Missions |
| `DG-NE-AC-T3` | Diplomatic Corps II | travel | 2 | -2% Alarm toward you | Free-Trade Accords or Import Substitution |
| `DG-NE-AC-T5` | Diplomatic Corps III | travel | 2 | -2% Alarm toward you | Free-Trade Accords or Import Substitution |
| `DG-NE-AC-B1` | Hotline | minor | 3 | Alarm spikes decay 20% faster | Diplomatic Corps II |
| `DG-NE-AC-Ba` | Strategic Deterrent | major (pair) | 4 | attackers’ odds -50% on your home provinces. Escalator: every rival’s Alarm toward you +10 | Hotline |
| `DG-NE-AC-Bb` | Survivable Forces | major (pair) | 4 | units +25% defence; Alarm toward you drifts -5% a year. Looks aggressive, stabilises | Hotline |
| `DG-NE-AC-C2` | Confidence Measures | minor | 3 | Alarm toward you -5% | Diplomatic Corps III |
| `DG-NE-AC-C` | Arms Control Verification | major | 4 | every nation’s Alarm toward you -25%; every nation’s Alarm toward every other decays 10% faster | Confidence Measures |
| `DG-NE-AC-M` | Diplomatic Standing | mastery | 4 | -3% Alarm toward you | Strategic Deterrent or Survivable Forces + Arms Control Verification |
| `DG-NE-AC-Q` | Quiet Borders | quest | 2 | Alarm toward you decays 10% faster. **Deed:** no nation’s Alarm toward you rises for 24 months. **Keys next age:** Planetary Accords | Free-Trade Accords or Import Substitution |

#### Order (`NE-OR`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-NE-OR-T1` | Civil Service I | travel | 1 | -2% Discontent in every province | — (open) |
| `DG-NE-OR-A2` | Social Insurance | minor | 1 | tax yield +3% | Civil Service I |
| `DG-NE-OR-A` | Welfare State | major | 2 | Discontent -10% in every province; wage floor +5% (a cost) | Social Insurance |
| `DG-NE-OR-T3` | Civil Service II | travel | 2 | -2% Discontent in every province | Welfare State |
| `DG-NE-OR-T5` | Civil Service III | travel | 2 | -2% Discontent in every province | Welfare State |
| `DG-NE-OR-B1` | Opinion Polling | minor | 3 | Discontent forecast 6 months ahead | Civil Service II |
| `DG-NE-OR-Ba` | Mass Television | major (pair) | 4 | tax yield +10%; Discontent -15%; assimilation +20% | Opinion Polling |
| `DG-NE-OR-Bb` | Mass Surveillance | major (pair) | 4 | Discontent -30% now, but its floor rises 5 points a year. Destabiliser | Opinion Polling |
| `DG-NE-OR-M` | Civic Trust | mastery | 4 | -3% Discontent in every province | Mass Television or Mass Surveillance |
| `DG-NE-OR-Q` | Broad Consensus | quest | 4 | tax yield +5%. **Deed:** unrest below the floor in every province for 24 months. **Keys next age:** Settlement Charters | Mass Television or Mass Surveillance |

### Military — what the nation can field, on land, in the air and at sea

#### Force (`ST-FO`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-ST-FO-T1` | Drill & Training I | travel | 1 | +2% strength for every land unit and air wing | — (open) |
| `DG-ST-FO-A1` | Armoured Carriers | minor | 1 | land unit upkeep -5%; opens protected trucks, the truck-mounted air-defence carrier and spaced light armour | Drill & Training I |
| `DG-ST-FO-A2` | Early Warning Radar | minor | 1 | home-province defence +10%; opens search radar (air-defence fire control) | Drill & Training I |
| `DG-ST-FO-A` | Mechanised Divisions | major | 2 | unlocks mechanised infantry; every land unit +20% strength; opens the autocannon fighting vehicle and the light-armour autocannon | Armoured Carriers + Early Warning Radar |
| `DG-ST-FO-T3` | Drill & Training II | travel | 2 | +2% strength for every land unit and air wing | Mechanised Divisions |
| `DG-ST-FO-T5` | Drill & Training III | travel | 2 | +2% strength for every land unit and air wing | Mechanised Divisions |
| `DG-ST-FO-B2` | Precision Munitions | minor | 3 | land units +10% strength when attacking; opens guided shells, laser-guided and guided bombs, and drone guided missiles; opens the radar-laid howitzer (artillery gun): counter-battery radar finds hostile artillery in range and answers it first | Fire-and-Forget Missiles |
| `DG-ST-FO-B` | Airmobile Forces | major | 4 | unit movement +50% along reach; opens the dedicated attack helicopter (helicopter airframe) | Precision Munitions |
| `DG-ST-FO-M` | Combined Arms | mastery | 4 | +3% strength for every land unit and air wing | Airmobile Forces |
| `DG-ST-FO-Q` | Proven Readiness | quest | 2 | muster time -20%. **Deed:** every home province held through a war, or a war won. **Keys next age:** Space Force | Mechanised Divisions |
| `DG-ST-FO-D1` | Assault Rifles | minor | 2 | opens the assault rifle (infantry, motorised and mechanised weapon); opens the flak vest (infantry, motorised and mechanised armour) | Drill & Training II |
| `DG-ST-FO-D` | Anti-Tank Missiles | major | 2 | opens the wire-guided anti-tank missile (infantry and motorised weapon, helicopter armament) | Assault Rifles |
| `DG-ST-FO-E2` | Short-Range Missiles | minor | 2 | opens short-range missiles (air defence launcher, fighter radar-guided armament, recon self-defence) | Anti-Tank Missiles |
| `DG-ST-FO-E` | Fire-and-Forget Missiles | major | 3 | opens the fire-and-forget anti-tank missile (infantry and mechanised weapon, the missile IFV, the light-armour mount, helicopter armament) | Short-Range Missiles |
| `DG-ST-FO-G1` | Modern Gun Barrels | minor | 3 | opens the smoothbore tank gun and the long-barrel howitzer; opens the light mortar (infantry weapon) | Reactive Armour |
| `DG-ST-FO-P2` | Tracked Chassis | minor | 2 | opens tracked chassis (self-propelled artillery, the air-defence carrier, the tracked scout, hydropneumatic suspension) | Drill & Training III |
| `DG-ST-FO-G` | Rocket Artillery | major | 3 | opens the multiple rocket launcher (artillery gun) | Modern Gun Barrels |
| `DG-ST-FO-H1` | Wheeled Carriers | minor | 4 | opens wheeled carriers (motorised vehicle, the run-flat six-wheeler) | Rocket Artillery |
| `DG-ST-FO-H` | Active Protection | major | 4 | opens active protection (armour, the heavy fighting vehicle); opens the armoured self-propelled chassis (artillery tow) | Wheeled Carriers |
| `DG-ST-FO-P1` | Composite Armour | minor | 2 | opens composite armour (armour, the light-armour applique); opens the ceramic plate carrier (infantry, motorised and mechanised armour) | Drill & Training III |
| `DG-ST-FO-P` | Reactive Armour | major | 3 | opens reactive armour (armour) | Composite Armour + Tracked Chassis |

#### Air & Signals (`ST-AS`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-ST-AS-F1` | Medium-Range Missiles | minor | 3 | opens medium-range missiles (air defence launcher, fighter beyond-visual-range armament) | Low-Observable Airframes |
| `DG-ST-AS-F` | Long-Range Precision Strike | major | 4 | opens guided long-range rockets, precision stand-off weapons and air-launched cruise missiles; opens anti-armour submunitions (artillery munitions) | Medium-Range Missiles |
| `DG-ST-AS-B1` | Jet Airframes | minor | 3 | opens jet airframes (the twin-engine fighter, the multirole, the supersonic bomber, the high-altitude recon aircraft); opens the armoured tandem-seat helicopter (helicopter airframe) | Flight Hours II |
| `DG-ST-AS-B` | Low-Observable Airframes | major | 3 | opens low-observable airframes (fighter, strike, bomber) | Jet Airframes |
| `DG-ST-AS-A1` | Airborne Radar | minor | 1 | opens airborne radar (pulse-doppler, terrain-following, side-looking) | Flight Hours I |
| `DG-ST-AS-A2` | Long-Endurance Drones | minor | 1 | opens the long-endurance drone and its satellite datalink | Flight Hours I |
| `DG-ST-AS-A` | Thermal Imaging | major | 2 | opens thermal sights (armour and light-armour armament, helicopter night vision, the targeting pod) | Airborne Radar + Long-Endurance Drones |
| `DG-ST-AS-C1` | Scanned-Array Radar | minor | 2 | opens scanned-array radar (fighter, multirole sensor fusion, helicopter mast radar) | Flight Hours III |
| `DG-ST-AS-C` | Integrated Air Defence | major | 3 | opens the integrated air-defence network and the airborne early-warning aircraft; opens the jet-powered combat drone (drone airframe) | Scanned-Array Radar |
| `DG-ST-AS-D1` | Electronic Warfare | minor | 3 | opens electronic warfare (air-defence fire control, bomber countermeasures, towed decoys, the signals-intelligence suite) | Integrated Air Defence |
| `DG-ST-AS-D` | Networked Warfare | major | 4 | opens networked soldier kit and gun-launched missiles with networked fire control; opens autonomous targeting (drone avionics) | Electronic Warfare |
| `DG-ST-AS-E1` | FPV Drones | minor | 4 | opens FPV attack drones (motorised and mechanised weapon) | Networked Warfare |
| `DG-ST-AS-E` | Loitering Munitions | major | 4 | opens loitering drones (artillery munitions, drone armament); opens layered defence with counter-drone (air defence launcher) | FPV Drones |
| `DG-ST-AS-T1` | Flight Hours I | travel | 1 | Airframe Works +1% and Drone Works +1% throughput | — (open) |
| `DG-ST-AS-T3` | Flight Hours II | travel | 2 | Airframe Works +1% and Drone Works +1% throughput | Thermal Imaging |
| `DG-ST-AS-T5` | Flight Hours III | travel | 2 | Airframe Works +1% and Drone Works +1% throughput | Thermal Imaging |
| `DG-ST-AS-M` | Air Power | mastery | 4 | Airframe Works +2% and Drone Works +2% throughput | Long-Range Precision Strike |
| `DG-ST-AS-Q` | Command of the Air | quest | 2 | Airframe Works +3% throughput. **Deed:** an enemy air wing destroyed in a war. **Keys next age:** Orbital Reconnaissance | Thermal Imaging |

#### Naval (`ST-NV`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `DG-ST-NV-T1` | Seamanship I | travel | 1 | +2% strength for every ship | — (open) |
| `DG-ST-NV-A1` | Gas-Turbine Propulsion | minor | 1 | opens gas-turbine hull, compartmented hull, roll-on assault hull; opens streamlined snorkel hull | Seamanship I |
| `DG-ST-NV-A` | Reactor Propulsion | major | 2 | opens reactor pressure hull, quieted composite hull, reactor capital hull, fast sealift hull | Gas-Turbine Propulsion |
| `DG-ST-NV-T3` | Seamanship II | travel | 2 | +2% strength for every ship | Reactor Propulsion |
| `DG-ST-NV-T5` | Seamanship III | travel | 2 | +2% strength for every ship | Reactor Propulsion |
| `DG-ST-NV-B1` | Naval Fire Control | minor | 3 | opens anti-submarine rockets, radar-laid main battery; opens homing torpedoes | Seamanship II |
| `DG-ST-NV-B` | Anti-Ship Missiles | major | 4 | opens wire-guided hunter torpedoes, anti-ship missiles, vertical-launch missile cells | Naval Fire Control |
| `DG-ST-NV-C1` | Search Radar | minor | 3 | opens variable-depth sonar, surface search radar, warning radar; opens passive sonar array | Seamanship III |
| `DG-ST-NV-C` | Fleet Data Link | major | 4 | opens towed sonar array, towed array and data link, phased-array radar, convoy data link | Search Radar |
| `DG-ST-NV-M` | Sea Power | mastery | 4 | +3% strength for every ship | Anti-Ship Missiles + Fleet Data Link |
| `DG-ST-NV-Q` | Blue Water | quest | 2 | ship muster time -20%. **Deed:** a fleet keeps a sea zone through a war. **Keys next age:** Orbital Fleet | Reactor Propulsion |


<!-- END GENERATED NODES -->
