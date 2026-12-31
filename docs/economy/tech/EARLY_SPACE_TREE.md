# Project Io — The Space Colonisation Tree

> **Settles:** the nodes of the Space Colonisation age's tech tree — its trees, branches, clusters,
> masteries and quests · every node's advantage, ring and
> requirements · the far-space mechanic keys each node unlocks.
> **Not here:** the grammar every age's tree obeys, research points and the queue (../RESEARCH) ·
> what Era 2 is and the gate that opens it (../ERAS) · the near-space unlocks, which are the
> Digitisation tree's (DIGITISATION_TREE) · what a hull, module or building does once unlocked
> (../SPACE_ASSETS, ../../military/SPACE_FLEETS, ../PRODUCTION).
> **Confused with:** DIGITISATION_TREE.md, ../RESEARCH.md, ../ERAS.md.

The Space Colonisation tree is the tech tree of the age after Digitisation (Ben, 2026-12-28, renaming *Early Space*; the store
keeps `early_space` as its key): far space (`../ERAS.md`
§ Far-space technology). It is cut to the grammar in `../RESEARCH.md` § The shape of an age's tree.
Its hulls, drives, the propellant loop's buildings, the orbital defence battery and the station's
last grid upgrade are researched here; the near-space classes, station core,
modules and first grid upgrade are the Digitisation tree's (`DIGITISATION_TREE.md` § Space unlocks).

The store is `early_space_tree.json`, canonical for every node; this document owns the prose and
carries the store's tables, rendered by `node tools/session/tech_tree_store.js early_space`, which
also checks the store against the grammar and against the Digitisation tree's quests (`--check`
fails on a stale table or a broken rule).

**Every advantage, cost and deed here is a placeholder, to be re-priced in play** — the rule the
Digitisation tree carries (Ben, 2026-10-10). The shape is the design; the numbers are where it starts.

---

## Who may research it

**Every branch is open once the age is** (Ben, 2026-12-28; `../RESEARCH.md` § Quests key the next age). No branch waits on
a quest, so every nation that arrives may work toward a moon base.

**The age opens for a nation when it meets the gate into space**
(`../ERAS.md` § Era 1 → Era 2 gate — space access): Rocketry held, a staffed Launchpad on the home
body, propellant on the home shelf, **and any four of the five Digitisation quests** (Ben, 2026-12-28). A nation that has not
met the gate researches none of this tree.

## The shape: three trees, six branches

**Six branches, all open on arrival (Ben, 2026-12-28).** The age has two halves: a colony on the moon, and artificial
intelligence at home. The tree keeps the age's three trees — *Production*, *Network*, *Military*:

| Tree | Branch | Carries |
|---|---|---|
| **Production** | Artificial Intelligence (was *Orbital Assembly*) | the home world's industry: Data Centres, Applied AI across domestic production, and intelligence for large cities |
| **Production** | In-Situ Propellant | prospecting, the Lander that founds a base on the moon, the Ice Extractor, the Electrolysis Plant |
| **Production** | Moon Industry (was *Asteroid Prospecting*) | making things on the moon, regolith steel first |
| **Network** | Interplanetary Convoys | what the nation's rockets can do: payload, range, wear, boost; the Tug hull; drives, tanks, the debris arm; depots and trade from orbit |
| **Network** | Settlement | governing people off-world: more colonists, faster growth, calmer colonies, less Alarm |
| **Military** | Space Force | the Frigate and Cruiser hulls; armament, armour, bombardment, the orbital defence battery, the Shipyard module, the last grid upgrade |

**Settlement takes in what Broad Consensus and Quiet Borders would have keyed.** The branches the other cut quests keyed are not
reserved: no tree holds room for one (`../RESEARCH.md` § No placeholders).

**The late goods chain is the next age's (Ben, 2026-12-28).** *Superconductors*, *Helium-3 Fusion*, *Carbon Nanotubes*,
*Quantum Computing* and the nodes that lead to them belong to Space Industrialisation. They need asteroid ore, directly or
through each other, and this age opens the moon alone (`../ERAS.md` § Era 3 and beyond).

**Every branch is the seventeen-node spine**: Travel I → Travel II → the first cluster's two minors
→ its major → two arms, Travel III and Travel V → Travel IV and Travel VI → each arm's two minors →
each arm's major → the mastery. This is the spine `../RESEARCH.md`'s grammar had before the
Digitisation trim (Ben, 2026-11-19: three travel nodes a branch, a cluster of one minor or two);
whether this tree takes the same cut is BL-1720 (Early Space trim). Space Force carries one kit cluster on its left arm, *Orbital Bombardment*, so its arm runs
Travel III → the cluster → Travel IV → the battery: 20 nodes. No node requires a node of another
branch. The tree has no joints, pairs or placeholders.

**It is drawn on the ring (Ben, 2026-12-10).** The research canvas lays this tree out as it lays
the Digitisation tree: on the one ring, by the same rules, not in columns. Its three branches are
three wedges round the centre, *In-Situ Propellant* at the top and the other two a third of the
ring apart clockwise, each wedge also its tree's sector. Along a branch, depth runs outward: the
two root travel nodes, the first cluster's minors either side of the axis, its major on the axis,
then the two arms splaying either side, each laid by depth so a longer arm (Space Force's kit
cluster) packs its steps closer, and the mastery on the rim. A quest sits beside the node it
requires. The radii are the Digitisation ring's, so each cost ring's nodes stand on the same
terraced plates. A wedge here is a third of the ring where a Digitisation branch has a tenth, so
the arms and clusters splay wider; the shape is the same. Each branch's name heads
the wedge at the rim.

## Travel themes

| Branch | Theme |
|---|---|
| In-Situ Propellant | +1% propellant throughput |
| Interplanetary Convoys | −1% flight boost |
| Space Force | +1% strength for every space unit |
| Artificial Intelligence | +1% intelligence throughput |
| Asteroid Prospecting | +1% platinum-group metal extraction throughput |

## The trap

**Orbital Bombardment** opens striking the ground from low orbit, and every strike raises Alarm as a
missile strike does (`../../military/SPACE_FLEETS.md` § Bombardment and fire at orbit). It sits
before the orbital defence battery on its arm, so the nation that wants the battery buys the
weapon first.

## Quests and the age after

**Its quests count toward the third age, Space Industrialisation** (`../RESEARCH.md` § Quests key the next age). No quest keys a branch.
How many are needed is open, and so are the deeds of the two reshaped branches.

| Branch | Quest |
|---|---|
| In-Situ Propellant | Refuelled Off-World |
| Interplanetary Convoys | Interplanetary Trade |
| Space Force | Orbit Held |
| Artificial Intelligence | Thinking Machines |

**Interplanetary Trade needs a new deed.** It asks for cargo between two bodies, neither the home world, and only one is open.

## Effects

The effect kinds are the Digitisation tree's (`DIGITISATION_TREE.md` § Effects). Every unlock here
is a `mechanic` effect with a stable key, named as a constant in `src/world/space_tech_keys.hpp`;
the system that builds, launches or designs the thing reads the key through the nation's research.

| Key | Node |
|---|---|
| `prospecting` | Remote Prospecting |
| `base_founding` | Off-World Bases (the home world's moon) |
| `ice_extractor` | Ice Extraction |
| `electrolysis_plant` | Electrolysis Plants |
| `space_tanks_standard` | Storable Propellants |
| `space_drive_chemical` | Restartable Engines |
| `space_tanks_extended` | Extended Tankage |
| `space_debris_arm` | Rendezvous and Capture |
| `space_drive_nuclear_thermal` | Nuclear Thermal Rockets |
| `space_hull_tug` | Orbital Tugs |
| `space_armament_kinetic` | Kinetic Interceptors |
| `space_armour_whipple` | Whipple Shielding |
| `space_hull_frigate` | Frigates |
| `space_armament_missile` | Orbital Missiles |
| `space_armour_composite` | Composite Hull Armour |
| `orbital_bombardment` | Orbital Bombardment |
| `orbital_defence_battery` | Orbital Defence Battery |
| `space_module_shipyard` | Orbital Shipyards |
| `space_grid_7x5` | Cargo Rockets |
| `space_grid_9x7` | Transfer Network |
| `space_hull_cruiser` | Cruisers |
| `space_boost_dense` | Storable Propellants |
| `space_boost_propellant_only` | Electrolysis Plants |
| `space_boost_reusable` | Reusable Boosters |
| `space_drive_fusion` | Helium-3 Fusion |

The goods branches carry no keys but the fusion drive's: they open their buildings and methods by
`unlock_recipe`, one node naming as many recipes as it opens (`../PRODUCTION.md` § Era goods'
buildings and methods).

## Rockets upgrade by technology (Ben, 2026-12-15)

Trade between bodies flies by rocket (`../TRADE.md` § Trade between bodies: rockets), so the
*Interplanetary Convoys* branch raises what a nation's rockets can do, by four modifiers:

| Subject | What it moves | Nodes |
|---|---|---|
| `rocket_payload` | the weight one rocket lifts | Cargo Rockets +50% |
| `rocket_range` | the Δv one fuelling covers | Storable Propellants +5%, Restartable Engines +5%, Extended Tankage +10%, Nuclear Thermal Rockets +10% |
| `rocket_wear` | the share of a rocket a flight wears out | Precision Landing −20%, Reusable Boosters −50% |
| `flight_boost` | the boost a flight costs | each Transfer Orbits −1%, Rendezvous and Capture −5%, Transfer Network −3%, Interplanetary Trade −5% |

**The range is set against the distances.** A first rocket makes a near moon out and back and a near
planet or asteroid one way. The four range nodes together make the near planets and asteroids a
round trip.

**Three nodes open a boost method** (`../SPACE_ASSETS.md` § Boost): dense propellants, propellant
alone, and reusable stages.

**Off-World Bases opens the Lander**, straight after *Remote Prospecting*: a mission launched from a
pad, not a hull.

## The goods branches (Ben, 2026-12-12)

**Artificial Intelligence carries the second age's home industry (Ben, 2026-12-28).** Its third step opens intelligence to large
cities (`../POPULATION.md` § The stratum ladder). Its first major, *Data Centres*, opens the Data Centre.
Its left arm ends in *Applied AI*, which opens an intelligence-drawing method on most production
buildings at once. Its right arm ends in *Quantum Computing*: the Quantum Foundry and the Quantum
Data Centre. Orbital crystals need no node: a station's Microgravity factory grows them.

**The late chain off the homeworld** was authored on Asteroid Prospecting and belongs to Space Industrialisation (above). Its first major,
*Superconductors*, opens the Superconductor Works. Its left arm runs *Regolith Volatiles* (the
Helium-3 Plant) to *Helium-3 Fusion*: the Fusion Cell Works, the Fusion Reactor and the fusion
drive. Its right arm runs *Solid-State Electrolytes* (solid-state cells and the Storage Solar
Array) to *Carbon Nanotubes*: the Nanotube Works and Nanocomposite Assembly. These nodes sit at
rings 3 and 4, late in the age, after colonies exist to feed them.

## Every node

<!-- BEGIN GENERATED NODES (tools/session/tech_tree_store.js) -->

**88 nodes** — 35 travel (0 joints, 5 masteries), 32 minor, 16 major, 5 quest; 0 placeholder nodes. Whole age: 210 cost units.

### Production — what the nation can extract and make off-world

#### In-Situ Propellant (`PR-IP`) — keyed by *Propellant at Scale* (`DG-PR-EN-Q`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `ES-PR-IP-T1` | Cryogenics I | travel | 1 | +1% propellant throughput | — (open) |
| `ES-PR-IP-T2` | Cryogenics II | travel | 1 | +1% propellant throughput | Cryogenics I |
| `ES-PR-IP-A1` | Remote Prospecting | minor | 1 | a surveyed body may be prospected for its deposits | Cryogenics II |
| `ES-PR-IP-A2` | Habitat Shielding | minor | 1 | off-world base upkeep -10% | Cryogenics II |
| `ES-PR-IP-A` | Off-World Bases | major | 2 | unlocks the Lander: a mission that founds a base on the moon; province building ceiling +50% | Remote Prospecting + Habitat Shielding |
| `ES-PR-IP-T3` | Cryogenics III | travel | 2 | +1% propellant throughput | Off-World Bases |
| `ES-PR-IP-T4` | Cryogenics IV | travel | 3 | +1% propellant throughput | Cryogenics III |
| `ES-PR-IP-T5` | Cryogenics V | travel | 2 | +1% propellant throughput | Off-World Bases |
| `ES-PR-IP-T6` | Cryogenics VI | travel | 3 | +1% propellant throughput | Cryogenics V |
| `ES-PR-IP-B1` | Regolith Drilling | minor | 3 | off-world extraction throughput +5% | Cryogenics IV |
| `ES-PR-IP-B2` | Thermal Ice Mining | minor | 3 | Ice Extractor throughput +5% | Cryogenics IV |
| `ES-PR-IP-B` | Ice Extraction | major | 4 | unlocks the Ice Extractor: water from an icy body | Regolith Drilling + Thermal Ice Mining |
| `ES-PR-IP-C1` | Cryogenic Transfer | minor | 3 | off-world propellant holding losses -25% | Cryogenics VI |
| `ES-PR-IP-C2` | Solar Electrolysis | minor | 3 | Electrolysis Plant power draw -10% | Cryogenics VI |
| `ES-PR-IP-C` | Electrolysis Plants | major | 4 | unlocks the Electrolysis Plant: water and power into propellant on its body’s market; opens the propellant-only boost method | Cryogenic Transfer + Solar Electrolysis |
| `ES-PR-IP-M` | Closed Propellant Loop | mastery | 4 | +2% propellant throughput | Ice Extraction + Electrolysis Plants |
| `ES-PR-IP-Q` | Refuelled Off-World | quest | 4 | propellant throughput +5%; off-world base limit +1. **Deed:** a space unit of yours refuels on propellant made off your home world. **Keys next age:** Outer-System Propellant | Electrolysis Plants |

#### Orbital Assembly (`PR-OA`) — keyed by *Domestic Chips* (`DG-PR-PC-Q`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `ES-PR-OA-T1` | Server Farms I | travel | 1 | +1% intelligence throughput | — (open) |
| `ES-PR-OA-T2` | Server Farms II | travel | 1 | +1% intelligence throughput | Server Farms I |
| `ES-PR-OA-A1` | Machine Learning | minor | 1 | Computer Works +3% throughput | Server Farms II |
| `ES-PR-OA-A2` | Hyperscale Cooling | minor | 1 | Data Centre power draw -10% | Server Farms II |
| `ES-PR-OA-A` | Data Centres | major | 2 | the Data Centre may be built: intelligence from computers and grid power | Machine Learning + Hyperscale Cooling |
| `ES-PR-OA-T3` | Server Farms III | travel | 2 | +1% intelligence throughput | Data Centres |
| `ES-PR-OA-T4` | Server Farms IV | travel | 3 | +1% intelligence throughput | Server Farms III |
| `ES-PR-OA-T5` | Server Farms V | travel | 2 | +1% intelligence throughput | Data Centres |
| `ES-PR-OA-T6` | Server Farms VI | travel | 3 | +1% intelligence throughput | Server Farms V |
| `ES-PR-OA-B1` | Neural Networks | minor | 3 | +3% intelligence throughput | Server Farms IV |
| `ES-PR-OA-B2` | Robotic Process Automation | minor | 3 | +1% throughput at every processing building | Server Farms IV |
| `ES-PR-OA-B` | Applied AI | major | 4 | fifteen buildings may run a method that draws intelligence for more output | Neural Networks + Robotic Process Automation |
| `ES-PR-OA-C1` | Superconducting Qubits | minor | 3 | +3% quantum processor throughput | Server Farms VI |
| `ES-PR-OA-C2` | Error Correction | minor | 3 | Data Centres +3% throughput | Server Farms VI |
| `ES-PR-OA-C` | Quantum Computing | major | 4 | the Quantum Foundry may be built, and Data Centres may run the Quantum Data Centre method | Superconducting Qubits + Error Correction |
| `ES-PR-OA-M` | Synthetic Cognition | mastery | 4 | +2% intelligence throughput | Applied AI + Quantum Computing |
| `ES-PR-OA-Q` | Thinking Machines | quest | 4 | +5% intelligence throughput. **Deed:** your intelligence output covers your own intelligence demand for 12 months. **Keys next age:** Artificial Minds | Quantum Computing |

#### Asteroid Prospecting (`PR-AP`) — keyed by *Strategic Reserve* (`DG-PR-EX-Q`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `ES-PR-AP-T1` | Belt Survey I | travel | 1 | +1% platinum-group metal extraction throughput | — (open) |
| `ES-PR-AP-T2` | Belt Survey II | travel | 1 | +1% platinum-group metal extraction throughput | Belt Survey I |
| `ES-PR-AP-A1` | Spectral Assay | minor | 1 | +3% platinum-group metal extraction throughput | Belt Survey II |
| `ES-PR-AP-A2` | Rare Earth Separation | minor | 1 | Rare Earth Refineries +3% throughput | Belt Survey II |
| `ES-PR-AP-A` | Superconductors | major | 2 | the Superconductor Works may be built: superconductors from REE alloy and platinum-group metals | Spectral Assay + Rare Earth Separation |
| `ES-PR-AP-T3` | Belt Survey III | travel | 2 | +1% platinum-group metal extraction throughput | Superconductors |
| `ES-PR-AP-T4` | Belt Survey IV | travel | 3 | +1% platinum-group metal extraction throughput | Belt Survey III |
| `ES-PR-AP-T5` | Belt Survey V | travel | 2 | +1% platinum-group metal extraction throughput | Superconductors |
| `ES-PR-AP-T6` | Belt Survey VI | travel | 3 | +1% platinum-group metal extraction throughput | Belt Survey V |
| `ES-PR-AP-B1` | Regolith Volatiles | minor | 3 | the Helium-3 Plant may be built: helium-3 from regolith, with steel as a by-product | Belt Survey IV |
| `ES-PR-AP-B2` | Magnetic Confinement | minor | 3 | +3% superconductor throughput | Belt Survey IV |
| `ES-PR-AP-B` | Helium-3 Fusion | major | 4 | the Fusion Cell Works and the Fusion Reactor may be built; the fusion drive for a space hull | Regolith Volatiles + Magnetic Confinement |
| `ES-PR-AP-C1` | Catalytic Growth | minor | 3 | +3% nanomaterial throughput | Belt Survey VI |
| `ES-PR-AP-C2` | Solid-State Electrolytes | minor | 3 | Battery Works may make solid-state cells, and Power Plants may run the Storage Solar Array | Belt Survey VI |
| `ES-PR-AP-C` | Carbon Nanotubes | major | 4 | the Nanotube Works may be built, and Spacecraft Assembly Plants may run Nanocomposite Assembly | Catalytic Growth + Solid-State Electrolytes |
| `ES-PR-AP-M` | Belt Industry | mastery | 4 | +2% platinum-group metal extraction throughput | Helium-3 Fusion + Carbon Nanotubes |
| `ES-PR-AP-Q` | Fusion Economy | quest | 4 | +5% fusion cell throughput. **Deed:** a Fusion Reactor of yours fully staffed for 12 months. **Keys next age:** Outer-System Industry | Helium-3 Fusion |

### Network — how far and fast the nation moves goods between bodies

#### Interplanetary Convoys (`NE-IC`) — keyed by *First Cargo to Orbit* (`DG-NE-MK-Q2`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `ES-NE-IC-T1` | Transfer Orbits I | travel | 1 | -1% flight boost | — (open) |
| `ES-NE-IC-T2` | Transfer Orbits II | travel | 1 | -1% flight boost | Transfer Orbits I |
| `ES-NE-IC-A1` | Storable Propellants | minor | 1 | opens the dense propellant boost method; +5% rocket range; opens standard propellant tanks (space hull tanks) | Transfer Orbits II |
| `ES-NE-IC-A2` | Restartable Engines | minor | 1 | +5% rocket range; opens the chemical drive (space hull drive) | Transfer Orbits II |
| `ES-NE-IC-A` | Cargo Rockets | major | 2 | +50% rocket payload; station grids may be upgraded to 7 x 5 | Storable Propellants + Restartable Engines |
| `ES-NE-IC-T3` | Transfer Orbits III | travel | 2 | -1% flight boost | Cargo Rockets |
| `ES-NE-IC-T4` | Transfer Orbits IV | travel | 3 | -1% flight boost | Transfer Orbits III |
| `ES-NE-IC-T5` | Transfer Orbits V | travel | 2 | -1% flight boost | Cargo Rockets |
| `ES-NE-IC-T6` | Transfer Orbits VI | travel | 3 | -1% flight boost | Transfer Orbits V |
| `ES-NE-IC-B1` | Extended Tankage | minor | 3 | +10% rocket range; opens extended propellant tanks (space hull tanks) | Transfer Orbits IV |
| `ES-NE-IC-B2` | Precision Landing | minor | 3 | -20% rocket wear a flight | Transfer Orbits IV |
| `ES-NE-IC-B` | Reusable Boosters | major | 4 | -50% rocket wear a flight; opens the reusable stages boost method | Extended Tankage + Precision Landing |
| `ES-NE-IC-C1` | Rendezvous and Capture | minor | 3 | -5% flight boost; opens the debris arm (Tug payload) | Transfer Orbits VI |
| `ES-NE-IC-C2` | Nuclear Thermal Rockets | minor | 3 | +10% rocket range; opens the nuclear thermal drive (space hull drive) | Transfer Orbits VI |
| `ES-NE-IC-C` | Orbital Tugs | major | 4 | opens the Tug hull: clears debris, moves an unpowered asset | Rendezvous and Capture + Nuclear Thermal Rockets |
| `ES-NE-IC-M` | Transfer Network | mastery | 4 | -3% flight boost; infrastructure buildings raise the province building ceiling +100%; off-world base limit +1; station grids may be upgraded to 9 x 7 | Reusable Boosters + Orbital Tugs |
| `ES-NE-IC-Q` | Interplanetary Trade | quest | 2 | flight boost -5%. **Deed:** a rocket of yours delivers cargo between two bodies, neither your home world. **Keys next age:** Deep-Space Convoys | Cargo Rockets |

### Military — what the nation can field and hold in space

#### Space Force (`ST-SF`) — keyed by *Proven Readiness* (`DG-ST-FO-Q`)

| Id | Node | Tier | Ring | Advantage | Requires |
|---|---|---|---|---|---|
| `ES-ST-SF-T1` | Orbital Drill I | travel | 1 | +1% strength for every space unit | — (open) |
| `ES-ST-SF-T2` | Orbital Drill II | travel | 1 | +1% strength for every space unit | Orbital Drill I |
| `ES-ST-SF-A1` | Kinetic Interceptors | minor | 1 | opens kinetic armament (warship armament) | Orbital Drill II |
| `ES-ST-SF-A2` | Whipple Shielding | minor | 1 | opens Whipple shielding (warship armour) | Orbital Drill II |
| `ES-ST-SF-A` | Frigates | major | 2 | opens the Frigate hull: escort and interception | Kinetic Interceptors + Whipple Shielding |
| `ES-ST-SF-T3` | Orbital Drill III | travel | 2 | +1% strength for every space unit | Frigates |
| `ES-ST-SF-K1` | Orbital Missiles | minor | 2 | opens orbital missiles (warship armament) | Orbital Drill III |
| `ES-ST-SF-K2` | Composite Hull Armour | minor | 2 | opens composite hull armour (warship armour) | Orbital Drill III |
| `ES-ST-SF-K` | Orbital Bombardment | major | 3 | an armed unit in low orbit may bombard a province or a building below. Trap: every strike raises Alarm as a missile strike does | Orbital Missiles + Composite Hull Armour |
| `ES-ST-SF-T4` | Orbital Drill IV | travel | 3 | +1% strength for every space unit | Orbital Bombardment |
| `ES-ST-SF-T5` | Orbital Drill V | travel | 2 | +1% strength for every space unit | Frigates |
| `ES-ST-SF-T6` | Orbital Drill VI | travel | 3 | +1% strength for every space unit | Orbital Drill V |
| `ES-ST-SF-B1` | Space Surveillance | minor | 3 | hostile space units seen at every body your satellites orbit | Orbital Drill IV |
| `ES-ST-SF-B2` | Ground-Launched Interceptors | minor | 3 | orbital defence battery fire +10% | Orbital Drill IV |
| `ES-ST-SF-B` | Orbital Defence Battery | major | 4 | unlocks the orbital defence battery: the ground fires at hostile units in low orbit; off-world base limit +1 | Space Surveillance + Ground-Launched Interceptors |
| `ES-ST-SF-C1` | Orbital Shipyards | minor | 3 | station Shipyard modules may be fitted | Orbital Drill VI |
| `ES-ST-SF-C2` | Heavy Truss | minor | 3 | +10% rocket payload | Orbital Drill VI |
| `ES-ST-SF-C` | Cruisers | major | 4 | opens the Cruiser hull: the capital ship, built at a Shipyard only | Orbital Shipyards + Heavy Truss |
| `ES-ST-SF-M` | Space Superiority | mastery | 4 | +3% strength for every space unit | Orbital Defence Battery + Cruisers |
| `ES-ST-SF-Q` | Orbit Held | quest | 2 | space unit upkeep -5%. **Deed:** an armed fleet of yours holds your home world’s low orbit for 12 months. **Keys next age:** Deep-Space Fleets | Frigates |


<!-- END GENERATED NODES -->
