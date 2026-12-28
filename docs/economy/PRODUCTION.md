# Project Io — Production

> **Settles:** what a building is and what a recipe consumes and yields · how extraction and
> processing throughput are shaped · how much labour a building demands and what a shortfall
> does to its output · how construction and power are paid for · what a fresh nation can
> build on day one.
> **Not here:** what a good is and what it is worth (RESOURCES) · where the labour comes from
> and how it is contended for (POPULATION) · what a building costs the treasury each tick
> (FINANCE) · where the output goes to be sold (MARKETS).
> **Confused with:** RESOURCES.md, POPULATION.md, FINANCE.md.

Production converts tile resource deposits into tradeable goods through two stages: **extraction**, which harvests raw materials from tiles, and **processing**, which refines or manufactures higher-tier goods from those inputs. Workforce shapes throughput at both stages.

See **`docs/economy/RESOURCES.md`** for the full resource list, tier definitions, and prototype subset. The market model production sells into — the shelf, clearing, price resolution — is **`docs/economy/MARKETS.md`**; how goods move from one market to another is **`docs/economy/TRADE.md`**. The network goods move over — reach, roads, travel time, throughput — is **`docs/economy/LOGISTICS.md`**.

**The admission rule.** A `resource_type` value earns its place by being consumed by an authored recipe or contracted for by a named actor, and nothing else gets in. A raw with an authored deposit and no price is *minable but unsellable* — a processing building drawing on it stalls forever — so every deposit raw carries a base price, and every priced good has a producer and a consumer reachable in the same era band. `tools/verify/chain_depth.cpp` (rows R1 and R1b) holds the line.

**A consumer is a mechanism, not a noun (BL-648).** The rule above has one loophole and it has
already been walked through: `chain_depth`'s exemption table lets a good pass by *naming* a
consumer — "sold to the market", "mercantile demand" — and a name is not a pass that injects
demand. Ten goods were admitted on a mercantile demand that was never built, which is how the
ancient roster came to terminate in artisan goods nobody buys. The rule is therefore sharpened:
**an exemption must name a pass that actually adds to a market's demand or draws from a shelf**, and
the row fails when it cannot find one. The register of legitimate passes is
[`MARKETS.md`](MARKETS.md) § Demand channels.

---

## Extraction

An extraction building placed on a tile reads the tile's deposit for its authored target resource (`building_component.target_resource`) and lands a fractional quantity on its market's shelf **at each economy tick**, sold to the market for its owner (§ Output and the shelf).

Output rate is the product of three factors:

| Factor | Source | Effect |
|--------|--------|--------|
| Deposit richness | `tile_component.resource_deposit[r]` | Linear multiplier; richer tiles produce proportionally faster. |
| Workforce fraction | `building_component.workforce_assigned` (0–1) | Linear scalar. Zero workforce produces nothing. |
| Hazard penalty | `tile_component.hazard_level` (0–1) | Applied as `(1 − hazard)` multiplier. High-hazard tiles cost more to operate and yield less per worker. |

i.e. `output = base_rate × richness × workforce × (1 − hazard)`, where `base_rate` is a Lua-authored economic constant. A site's place in its tile's stack does not change its output (§ Building stacks).

Deposits **deplete** (BL-079, deposit depletion): `resource_deposit[r]` is the fixed **richness** (the rate multiplier above), while `resource_remaining[r]` is a finite reserve — seeded at generation to richness × a reserve factor — that extraction draws down each tick. As the reserve nears empty the output **tapers**, then the building reports the deposit **exhausted** and stops. Richness sets the rate; the reserve sets how long the tile pays out — the boom-bust arc a resource-dependent economy rides.

### A site mines its target (Ben, 2026-11-27)

An extraction site yields its **target and nothing else**. A tile carrying iron and coal holds two
deposits and offers two sites; an Iron Mine there draws only the iron reserve, a Coal Mine only the
coal. Every reader that prices or counts a site's output — the tick, the building card, the input
reach, the AI's estimate and its glut forecast — reads the one good the site is named for.

Why: a site whose output is split across its tile's deposits is a site nobody can price. Its name
says coal while it mostly makes the iron beside it, so the coal it was built for stays short while
the iron it was not built for gluts, and the mine loses money for a reason its name hides. Every
deposit is offered as its own candidate (`AI_OPPONENT.md` § Selection must be scale-free), so a
good that is rarely a tile's richest is still mined, by a site named for it.

A tile can carry **several** extraction sites on one deposit. What that costs, and what it
buys, is § Building stacks below — every site yields in full, and the depletion taper is
shared across the whole stack rather than computed per site.

### Extraction methods (Ben, 2026-12-11)

**An extraction site has methods, as a processing building does.** The root method digs by hand and
draws nothing. A deeper method draws a bought input and yields **more of the same good with the
same labour**. Ben: extraction should produce more with tools or engines.

| Band | Root | Deeper method | Draws | Output |
|---|---|---|---|---|
| Ancient | Hand | Tooled | tools, per unit of output | ×1.5 the root |
| Industrial | Hand | Mechanised | engines and refined fuel, per unit of output | ×2.0 the root |

* **A mine's method is its building (Ben, 2026-12-17).** A site's method is chosen when it is built
  and never changes after: a Mechanised Iron Mine is a building of its own, with its own row in the
  build list. It is built on bare ground at its tier's price, or over a hand-dug mine on the deposit
  as an upgrade that trades it in (§ Upgrades are buildings). The way back is the same: a hand-dug
  mine built over nothing. No toggle remains, and the rivals' step back to Hand goes with it.
* **A deposit's sites may run different methods.** The deposit's cap and its decay share count every
  site on it, whatever its method; a stack for the card and the map is one method's sites.
* **More output draws more reserve.** A mechanised site extracts twice as fast and drains its
  deposit twice as fast, exactly as a deeper stack does (§ Building stacks). It buys throughput
  now with the tile's life.
* **A short input scales back toward the root, never below it.** With its input part-supplied, a
  site yields between the root rate and the method's rate in proportion (§ A shortfall scales
  output; it never idles). An unsupplied Mechanised site is a hand-dug site, not a stopped one.
* **Labour is the root's.** The workforce a site needs does not change with its method.
* **Mechanised is opened by research (Ben, 2026-12-15).** It is not open from day one: an early
  technology of the Digitisation tree's extraction branch opens it, **Offshore Drilling**
  (`DG-PR-EX-A`, `tech/DIGITISATION_TREE.md`), as Wind Power opens the Wind Turbine. Tooled needs
  no technology. Generation places no site on a method: every world opens with its mines dug by hand.
* **A method's input imports as a processor's does** (`MARKETS.md` § An empty shelf imports), so
  the first Mechanised mine is not stuck waiting for the first engine. Its bid is what the first
  Engine Works answers. One difference: a shelf that opens the month holding too little does not
  import for a site. It scales the site's output back instead.
* **The inputs are sized so an importing mine can still gain.** Fed only by imports, a Mechanised
  mine's inputs cost half of what it adds over a hand-dug one on coal, the cheapest fuel ore, at base prices. Dearer ores gain more, and an
  Engine Works on the same market cuts the bill to about a third.

Why: a mine was the one building no industry sold to. Methods give engines, fuel and tools a
buyer at the bottom of the chain, so an industrial nation's mines are its customers.

### A building needs a road (Ben, 2026-10-16)

**No building may be constructed on a tile with no road.** A tile carries a road when one of its
hex sides carries a roaded edge (`../economy/LOGISTICS.md` § 4) — a road crossing *into* the tile is
a road *on* it, from either side. **Extraction is not exempt:** a remote deposit is worked only once
a road reaches it, which with the lay-from-a-road rule means a chain of crossings built out to the
deposit, one tile at a time. That is the intended cost of reaching far ore, and it is the reason the
richest tile on the body is a decision rather than a lookup.

The generated world obeys the same rule: the road pass lays a crossing to every site it stamps
(`../economy/LOGISTICS.md` § 4, Generation roads every building site).

**The rule is land's (Ben, 2026-11-10).** The offshore Oil Platform stands on shelf sea, where no
road runs; its port is its road (§ Extraction buildings; `LOGISTICS.md` § Logistic Points).

### One site under construction per tile (Ben, 2026-10-26)

**A tile holds at most one building under construction at a time.** Ben's reason: *"To slow the
pace of the game down, we need to add a limit so that tiles can only construct one building at a
time."* While a site on a tile is building, no second building of any type may be placed there; the
tile takes its next building on the day the site completes. A completed building still drawing the
materials it owes is standing, not a site, and does not block the tile.

The rule is asked in the one world-level placement check, so the build door refuses it with its own
reason — *a building is already under construction on this tile* — and the nation scorer never
proposes such a tile. It limits builds only: generation stands every building complete, so no
generated tile holds a site and the generated world is unchanged by it. A player's order on a busy
tile is queued instead (§ The build queue, below).

### The build queue (Ben, 2026-11-25)

**An order given while a tile's site builds waits; it is not refused.** Ben's call: *"when a
building is in progress, let's keep the build here table, and attempting another building would
add it to the queue rather than refuse outright."* The one-site rule above still holds. The order
waits in the nation's build queue and becomes the tile's next site.

- **Paid when queued.** The order's flat build cost leaves the treasury when the order is given
  and is held against it. A cancel returns it in full. The materials are drawn in arrears once the
  site starts, as for any site.
- **It waits when short.** When its tile is free, the held cost goes back and the order starts
  through the build door, paying as any placement does. If the treasury cannot cover the whole
  build, the order keeps its place and its held cost, and tries again the next day.
- **Each tile's orders start in the order given.** An order behind one that waits waits too.
- **Up to the tile's room.** An order takes its place in the tile's stack and the province's
  ceiling from the moment it is queued. The tile takes orders until the standing buildings, the site
  and the orders together fill it. An order the tile no longer takes when its turn comes is dropped,
  its cost returned. This happens when the ground has changed hands or the province is full.
- **Shown in the construction queue.** Each waiting order is listed under the sites in flight,
  with its held cost and a cancel.
- **Fewer is the reverse.** The tile card's "−" removes one of a kind from the tile in this order:
  the newest queued order first, then a site still building, and only then a standing building
  (`docs/ui/SELECTION.md` § The tile element's layout). A cancelled site refunds its flat cost in
  full, as any site cancelled before it completes does; the materials it drew are spent. Ben's reason: *"when reaching the building cap, it may
  be more profitable to decrease the size of some buildings and invest elsewhere."*

The queue is the player's: only the player's presses give orders. The nation scorer never
proposes a busy tile (above), so it never queues.

### Building stacks

A tile is not a single build slot: several extraction sites may work the same deposit. The design
is BL-193 (building stacks, Ben's ruling of 2026-07-26).

**Every site yields in full.** Each site of a stack produces exactly what it would alone, so a
stack of *k* sites makes *k*× a lone site: 1 + 1 + 1. There is no per-site diminishing factor
(Ben, 2026-10-26: "There's already depletion") — the brake on a stack is the deposit, below.

**Honest shared depletion.** Every site draws **real reserve** for exactly what it extracts, so a
stack of *k* drains the deposit *k* times as fast as one site: five sites take 5× the goods while
removing 5× the reserve, on a taper band sized for one. The depletion taper is
therefore computed against the stack's **combined nominal draw**, not each site's own — every
member sees the same taper and reports `exhausted` on the **same tick**, instead of the stack
desynchronising and dribbling out of a spent tile one site at a time.

This makes stack-vs-spread a genuine trade-off rather than a dominant strategy: stacking buys
throughput now at the cost of the tile's life; spreading buys life at the cost of
transport and land.

**Rank is build order.** A site's *k* is its position among the tile's sites of that type and
target, ascending entity id — creation order. Decommissioned and still-building sites hold
their rank (they are the same population the placement ceiling counts) but contribute nothing to
the combined draw. The ordered walk is `placement_rules::stack_members`; reading rank off
`world::buildings`' own unordered iteration would make the stack walk non-deterministic.

**Capacity is `2 × max(1, richness / 50)`** — the 0–250 generation band maps to 2–10 sites
(`k_richness_per_site`, and `k_tile_capacity_multiplier`, `placement_rules.hpp`). **Every tile
holds twice what it did (Ben, 2026-11-19):** *"We should raise the tile capacity for buildings to
2x."* The doubling is one multiplier over both tile caps — this one and the non-extraction cap
below — so a tile's two limits keep their ratio and the multiplier says the ruling in one place. With shared depletion carrying the economics, the
ceiling is a **legibility** bound — how many markers a tile can host and a player can reason
about — not the balance lever.

**Non-extraction stacking** (BL-366, multi-building tiles) is bounded in **aggregate** — every
non-extraction type on one tile combined, not per type — by a per-composition cap table
(`non_extraction_stack_cap`, `placement_rules.cpp`; the table and rationale live in
`docs/economy/TILES.md` § Urban transform), doubled like the extraction cap. Filling the cap fires
a one-way transform to the `urban` terrain composition, which raises the cap further (44; Ben, 2026-11-25, twenty more) and
blocks new extraction/ambient placement on that tile. Extraction stacking (`k_richness_per_site`, above) is a separate,
richness-bound axis.

**Generation obeys the cap with no exemptions (Ben, 2026-11-05).** Every building generation stands
counts toward its tile's cap. Depots, stations, ports and the capital's source count like any other
building. A building with a choice of ground goes next door; one that may stand only where it is
asked for (a station in the city it serves) is not placed, and the fold counts it. No count is
clamped after the fact, and `tools/verify/province_capacity_probe.cpp` reads tiles past their cap
as a failure. The capital's source may stand nowhere else, so every placer that runs before the
seeding (a charter, a founding, the opening force's base, a retrofit marketplace, a kit, a station,
a harbour) leaves a capital that slot until a depot stands there.

Implementation: the constants and the rank helpers live in
`src/world/placement_rules.{hpp,cpp}` (`stack_output_scalar`, which is 1 at every rank,
`stack_members`, `stack_rank`); the combined-nominal taper is a per-tile **stack pre-pass** in
`run_economy_step` (`src/world/economy_system.cpp`), sized before any site draws so the sites
that run first do not taper the sites that run after them. The Selection panel's "On this tile"
block reports the count, the ceiling, this site's rank and its share. Extraction stacking is
verified by `tools/verify/stack_capacity_harness.cpp`; the non-extraction cap and urban
transform by `tools/verify/multi_building_tile_harness.cpp`.

### The province building ceiling

A **second, independent limit**, at province grain (BL-513, province building ceiling). It does
not replace the stack caps above — both must pass — because the two answer different questions:

| Limit | Grain | Asks | Answers from |
|---|---|---|---|
| Stack capacity (§ above) | tile | may this **deposit** support another site? | deposit richness |
| **Province ceiling** | **province** | how much can this **land** sustain? | area + infrastructure + habitability + population |

**It is type-agnostic, by ruling.** Ben, 2026-08-21: *"Building limits do not determine between
different types of building. So it does not matter if you can build 60 buildings, whether they are
5 of one type and 5 of another, or 10 of one type."* It bounds the **total** standing in the
province — extraction sites included, since they occupy land like anything else — and says nothing
about the mix. That is what makes it a statement about land rather than a balance dial on
building types.

**The shape**, with each of the four inputs in its natural role:

```
sustain_units = pop_factor × Σ over the province's land tiles of
                                habitability_t × (1 + road_level_t / 3)

land room     = max(20, round(k × sustain_units × research)),   k = 12.6468 / 30
ceiling       = land room + round(10 × infrastructure buildings × infrastructure research)
                          + 5 × Σ(scale of each unrazed population centre in the province)
```

* **Area** is the number of terms in the sum — a bigger province sustains more by being bigger.
* **Habitability** is each tile's weight. Land nobody can live on sustains nothing.
* **Infrastructure** is the per-tile road multiplier, spanning exactly `[1, 2]` across the road
  ladder's **own** domain (0 = none … 3 = Highway). Structural, not tuned.
* **Population** is the province-level multiplier, `1 + Σ(centre scale) / 5`, again over the
  scale's own domain (1 = village … 5 = metropolis).

Every band is read off a domain the codebase already defines, which leaves exactly **one** free
coefficient — `k` — and it is **pinned by measurement**. It is set so the ceiling's world total
matches the capacity the world already grants under the pooled per-tile cap: the ceiling is a
*redistribution* of existing capacity onto the four sustaining inputs, not a tighter or looser
regime. Across 8 seeds, `pooled per-tile cap ÷ sustain units` measured **11.4694 … 15.2588,
aggregate 12.6468** (spread 28.36% of the mean) under the single tile caps; `k` is that aggregate.

**The ceiling is cut by thirty, and research and infrastructure raise it (Ben, 2026-11-22).**
Ben: *"29000 seems an unreachable ceiling so it's useless."* Offered `k` / 100 and `k` / 30, he took
thirty. The measured `k` below stays the anchor and the divisor is his ruling. At the handoff the
major capitals read about 40 to 1,100.

* **Research.** The province's owner (the plurality of its claimed tiles, ties to the lower nation
  id) lends its held `province_ceiling` nodes to the land room: Deep-Shaft Mining ×1.5 in the
  Digitisation tree, Off-World Bases ×1.5 in the Space Colonisation tree. An unowned province reads none.
* **Infrastructure buildings.** Each complete port, Truck Depot or railway station standing in the
  province adds ten buildings of room. The owner's `province_ceiling_infrastructure` nodes scale
  that grant: Motorway Grid ×1.5, Transfer Network ×2. An infrastructure building brings its own
  room, so a full province can always take the depot that opens it up: it is admitted while the
  province stands under its ceiling plus the base grant.

* **Every land province holds at least twenty buildings (Ben, 2026-12-22):** *"increase the building cap
  to 20, and increase the amount gained from settlements."* The least room was one, so a rural province
  filled at once.
* **Population centres (Ben, 2026-12-10; raised 2026-12-22).** Each population centre in the province grants a flat
  **5 × its scale**: a village adds 5, a scale-5 centre 25. The grant sits on top of the land room,
  outside the cut of thirty and the research multiplier, which both stand. A razed centre adds
  nothing. A town is where a province's buildings gather, so its tier buys room directly.

The ceiling stays type-agnostic: research, infrastructure and centres add room, never room for a kind.

**`k` did not move when the tile caps doubled (Ben, 2026-11-19).** Offered the choice of doubling
`k` with them, he kept the ceiling where it stands. The partition's later moves had lifted the
ceilings to **428.71%** of the pooled per-tile capacity at the same `k`
(`province_capacity_probe 8`, seeds 0-7); with the tiles granting twice as much they total
**214.34%** of it. The ceiling still sits above what the tiles sum to, so in aggregate the tile
cap binds first and the ceiling caps only a province whose tiles fill unevenly.
`province_capacity_probe` re-derives the ratio on every run.

**Since the cut it binds at the opening.** A province can open over its ceiling. The history, the
charter walk and the kit's extraction slots do not read it; the kit's processors, civic buildings
and Marketplaces are laid under it, through the build door's own check. So a rural province the
history filled stands full until a depot or research opens it. The ceiling refuses new buildings only, never standing ones. It is the ceiling that makes
"pack more productivity into a smaller space" a real trade-off, and the place infrastructure and
research pay off into.

**It is computed on demand, never cached, and adds no persistent field** — the flat-binary
save/load path is untouched by it. Because roads are built during play, this ceiling **moves
during play** — the one placement bound in the game that is not fixed at generation. Whether
that dynamism is intended is an open question for Ben (NR-406); computing on demand keeps either
answer cheap.

Implementation: `measure_province_sustain` / `province_building_ceiling` /
`province_buildings_standing` in `src/world/province.{hpp,cpp}` (the constants and the pinning
evidence live beside them in the header); the gate is the last check in
`placement_rules::can_place_in_world`, refusing with `placement_reason::province_full`.
Generation does not go through that entry point — it uses `can_place` directly — so generation
output is unaffected by it. Measured by `tools/verify/province_capacity_probe.cpp`, which prints
the ceiling alongside the capacity and re-derives the pin on every run.

### Extraction buildings

> **Design vocabulary, not enum values.** The named building types below are **not** in the
> `building_type` enum (`src/world/components.hpp`), which has eight values: `none`,
> `extraction_site`, `processing_facility`, `port`, `launchpad`, `inland_logistics_hub`,
> `military_base`, `research_institute`. There is one **generic** extraction building: what an
> `extraction_site` *does* is its `building_component.target_resource` field, authored at
> placement — a "Mine" and an "Oil Platform" are the same type pointed at different deposits. The
> table is the design vocabulary the named types would carve out of that generic building.

Each building type targets a specific class of resource. Placement is valid only on tiles with a non-zero deposit of the target type, or on terrain where that deposit type can occur.

| Building | Target resources | Valid terrain | Era |
|----------|-----------------|---------------|-----|
| Mine | Iron ore, coal, silica, copper ore, rare earth ore, peat | Barren, rocky, volcanic substrates; scrub-on-sedimentary for peat | 0 |
| Oil Platform | Petroleum | Barren (geological deposit); **shelf sea** (coast water), with Offshore Drilling | 0 |
| Quarry | Stone, sand, clay | All non-water compositions | 0 |
| Lumber Camp | Timber | Forest or marsh cover | 0 |
| Farm | Agricultural produce | Grass, marsh or forest cover on sedimentary substrate | 0 |
| Ice Extractor | Water (from ice deposits) | Icy | 1 |
| Surface Extractor | Regolith, iron-nickel ore, platinum group metals | Regolith, metallic | 1 |
| Fishing Wharf | Agricultural produce | Coastal (any composition adjacent to ocean) | 0 |
| Well | Water | Fresh-water adjacent (a land tile on a river or beside a lake) | 0 |

**Fishing Wharf** (BL-168, fishing wharf). The extraction_site's target resource is again
`agricultural_produce`, but the placement gate is coastal adjacency rather than a deposit: valid on
any land tile with a sea neighbour, deposit-agnostic. The Wharf stands on the shore, never in the
water — a coastal water tile is not a Wharf site; the only building on water is the offshore Oil Platform (below). A tile can satisfy Farm's deposit rule, the
Fishing Wharf's coastal rule, both, or neither — they are two independent ways the same generic
extraction_site can reach agricultural_produce, not two building types (`placement_rules.cpp`
`can_place` / `can_place_in_world`, mirroring the Port coastal check via `is_coastal`).

**Well (Ben, 2026-10-05, NR-971; BL-1198, water where people live).** The extraction_site's target
resource is `water`, and the placement gate is **fresh-water adjacency** rather than a deposit: valid
on any land tile a river runs through or that borders a lake, deposit-agnostic — the Fishing Wharf's
rule with fresh water in place of ocean. It is how a habitable world drinks: ice deposits sit at the
poles, far from the people who bid for water, while the rivers and lakes generation already lays run
where people settled. So water is cheap where the river runs, and a river city has an advantage a
dry one must buy. The Ice Extractor stays the route on icy ground and off-world; a tile can satisfy
either rule, both, or neither. Where it satisfies both, the deposit wins: a tile carrying any ice
deposit takes the Ice Extractor route — even once that deposit is spent — and never offers a Well.
**Off the builder's home body the Ice Extractor is far space's (ERAS.md § The propellant loop):** there
it needs the Space Colonisation tree's Ice Extraction, and the build door refuses it as locked technology
without. On the home body it needs no key.

**The deposit-agnostic yield (BL-1198, BL-1199).** A Well and a Fishing Wharf have no deposit, so
neither has a richness to set its rate nor a reserve to draw. Each runs at the rate a **typical**
deposit earns — a richness→rate scalar of 1.0, the median deposit's (§ Extraction) — so output is
`base_rate × 1.0 × labour × supply × (1 − hazard)`. The river keeps running and the sea keeps
fishing: there is no taper and no exhaustion, and the site yields its target, as every site does. A tile carrying any deposit of the target is the deposit route instead — a Farm, an Ice
Extractor — even once that reserve is spent. The tick, the workforce solver, the Build door's profit
estimate and the input-reach reading all price the site by this one formula.

**The offshore Oil Platform (Ben, 2026-11-10).** An Oil Platform may also stand on **shelf sea** —
a `coast` water tile — where the tile carries petroleum (`TILES.md` § Water kinds, § Shelf
petroleum). It is the same generic extraction site pointed at petroleum, and the one building that
stands on water: never open ocean, never a lake. It needs **Offshore Drilling** (DG-PR-EX-A) held by
the builder's nation, and stands only on that nation's own water. Its yield, depletion, staffing
and market are the land site's: it draws its workforce and clears in the market of the coast it
lies off, its own tile's market, never through the port. It needs no road, because it is supplied through its
own nation's port (`LOGISTICS.md` § Logistic Points, "A rig is supplied through its own port"). A
rig with no own port in reach places, and produces nothing until a port is built in reach — the
same as a land site on a road no source covers.

The Mine covers all terrestrial hard-mineral deposits and adjusts its output to whatever the tile holds: the same building type on one volcanic tile yields rare earth ore and on another yields copper ore. The distinction between deposit types is in the tile data, not the building type. Off-world metallic deposits (iron-nickel ore, platinum group metals) are harvested by the Surface Extractor, the Era 1 airless-body counterpart to the Mine; both feed the same smelting chain, so the distinction is one of era and deployment environment, not of downstream product.

The Quarry and Lumber Camp exist specifically to harvest ambient resources (stone, timber, sand, clay) that are present at low levels on most tiles. They ensure every tile can be productive in some capacity, even if only as a local construction material source. They share the same workforce and hazard scalar model as other extraction buildings.

---

## Processing

A processing building holds a **recipe** (`building_component.recipe`, indexing the Lua recipe registry): a set of input resources consumed and a set of outputs produced per economy tick, with a fixed conversion rate authored in Lua. Recipes support multiple inputs and outputs and reagents (e.g. coal in the steel recipe is an input that yields no separate product).

Processing buildings buy every input off their own market's shelf and land their outputs on it (§ Output and the shelf; MARKETS.md § Real market inventory). They use the same workforce scalar as extraction buildings.

When the inputs available cannot cover a full conversion, the building does **not** simply halt: it follows a **two-threshold partial run**. If the limiting input covers at least `T_full` of one conversion, the building runs at full rate; between `T_idle` and `T_full` it scales its output down to what the limiting input allows; below `T_idle` it idles. The two thresholds are tunable economic constants.

**The thresholds govern every body uniformly.** A market's stock is real and finite
(`market_component.inventory`, MARKETS.md), and it is the only stock there is: coverage =
`market inventory / need` per input, full rate at/above `T_full`, scaled between
`T_idle`/`T_full`, idle below `T_idle`. A short shelf is shared pro-rata among the processors that
draw on it (MARKETS.md § Price resolution). An input whose posted price stands over the fair-price
ceiling is not bought, and counts as no cover. There is one model, not a market special case.

### Recipes by building

Every recipe runs on the one generic `processing_facility`, and every processing building makes
**one product** (§ One building per product): the headings below are the product buildings, and
the recipes are authored in `scripts/recipes.lua`. Where a building has more than one method, the
methods are its upgrades and variants (§ Upgrades are buildings), each a building of its own: the
method is chosen when it is built and never changes. One stack runs one method.

#### Steel Mill

| Inputs | Output | Era |
|--------|--------|-----|
| Iron ore ×2 + coal ×1 (reagent) | Steel | 0 |
| Iron-nickel ore ×2 | Steel | 1 |

Coal is consumed as a process fuel and reagent but does not appear as a separate intermediate product. The iron-nickel recipe requires no carbon addition because metallic asteroids are already reduced. The two are variants of one another; the Bessemer Converter is the Smelter's upgrade and the In-Situ Smelter a further variant (§ In-situ and premium routes).

#### Fuel Refinery, Silicon Works, Copper Refinery, Rare Earth Refinery

Four buildings, one refining step each.

| Building | Inputs | Output | Era |
|----------|--------|--------|-----|
| Fuel Refinery | Petroleum | Refined fuel | 0 |
| Silicon Works | Silica | Silicon | 0 |
| Copper Refinery | Copper ore | Refined copper | 0 |
| Rare Earth Refinery | Rare earth ore | REE alloy | 0 |

#### Propellant Plant

| Inputs | Output | Era |
|--------|--------|-----|
| Refined fuel ×2 (oxidiser separated from the local air — no stockpiled input) | Propellant | 0 |
| Water ×3 + refined fuel ×1 (oxidiser by electrolysis) | Propellant | 1 |

The two routes are `propellant_atmospheric` and `propellant_electrolysis` (BL-308, propellant).
Liquid oxygen has no `resource_type`: it is folded into each recipe, because nothing outside the
Propellant Plant would ever hold it.

On a body with an atmosphere, liquid oxygen is produced in Era 1 by cryogenic air separation — the Propellant Plant draws oxygen from the local atmosphere and consumes no stockpiled input (energy cost only, abstracted into the recipe rate). Propellant is therefore an Era 1 capability anywhere refined fuel is available. On airless bodies there is no atmosphere to separate, so the water-electrolysis recipe is the only liquid-oxygen route off-world. **And it runs only
there (Ben, 2026-10-09):** `propellant_electrolysis` may be set only on an airless body, and
`propellant_atmospheric` only on a body with an atmosphere — each route is the one its body's
air allows, never a cheaper choice beside the other. "Airless" is planetology's own reading: an
atmosphere class of `none` or `thin` (a trace atmosphere at zero surface pressure), the same
bodies planetology routes to the airless tables (`atmosphere_class`, `src/world/components.hpp`;
Ben's ruling 2026-10-09 applied with the existing definition). Closing the in-situ propellant loop there (water → liquid oxygen, refined fuel shipped or synthesised) is the defining Era 2 logistical problem.

**The airless route is the Electrolysis Plant (ERAS.md § The propellant loop).** A Propellant Plant on
`propellant_electrolysis` is what the Space Colonisation tree calls the Electrolysis Plant, and it runs only on
the ground of a nation holding Electrolysis Plants. A recipe names that key as data (`mechanic` in
`scripts/recipes.lua`), and every door that asks whether a recipe may run at a tile asks it with the
body's air: the build door and the retool door refuse it as locked technology without.

#### Computer Works

| Inputs | Output | Era |
|--------|--------|-----|
| Silicon + refined copper + REE alloy ×0.5 | Computers | 0 |

#### Machine Works, Alloy Works, Ordnance Works

| Building | Inputs | Output | Era |
|----------|--------|--------|-----|
| Machine Works | Steel + refined copper | Machinery | 0 |
| Alloy Works | Steel + REE alloy | Alloys | 0 |
| Ordnance Works | Steel + machinery | **Ordnance** | 0 |

The ordnance route is the roster's **military terminal good** (BL-457, ordnance) — see
`RESOURCES.md` § The two terminal goods for why the tier ends in two places. Three notes that
belong here rather than there:

- It sits at the **same depth as alloys**, one step below the Spacecraft Assembly Plant, deliberately. That
  is a statement about the roster's shape, not a lock: depth does not gate, so what keeps ordnance
  off a starting nation's tick-one menu is the availability of its inputs, not a refusal.
- It is `machinery`'s **second** consumer, after the heavy spacecraft route below. A single
  consumer is one revert away from orphaning a good.
- Its `base_price` (49.8) is **derived**, not authored — what its cheapest route needs under
  § The recipe margin anchor, the larger of the two bands' needs — and it should be
  re-derived rather than re-guessed if either input's price moves.

There is **no industrial ancient-arc shortcut here** — the deliberate omission stands. The
ancient arc reaches ordnance through the Ordnance Works' **Smithy** method (§ The ancient chain), because unit upkeep
draws ordnance every tick in either arc, and the ancient roster carries a route to the one good an
army needs.

#### Spacecraft Assembly Plant

| Inputs | Output | Era |
|--------|--------|-----|
| Alloys ×3 + computers ×2 | Spacecraft components ×2 | 1 |
| Machinery ×4 + steel ×4 | Spacecraft components ×2 | 1 |

**Both routes clear a margin** (Ben, 2026-12-09, NR-1342). The components price is the
building price rule's cut off the heavy route (§ What a building costs and earns), and the
alloys route is authored to earn at that price rather than to set it. At four alloys a batch it
sat at its own break-even, the rule floored the price there, and the route never ran.

The second route is the **heavy** one (NR-257): more structural mass and worked machinery, none
of the refined-computers chain. It is a **variant** of the alloys and computers route
(§ Upgrades are buildings): the two draw different goods at the same required depth (2), so neither
is the deeper route, and each is built at the root's price. Their inputs are disjoint, so the no-dominance
guard reads them as a supply route rather than compares their prices. It is also `machinery`'s
first consumer.

#### Rocket Works

| Inputs | Output | Era |
|--------|--------|-----|
| Spacecraft components ×0.35 + alloys ×0.35 + machinery ×0.175 + computers ×0.175 | Rockets ×0.1 | 1, with Rocketry |

A batch is a tenth of a rocket, so a whole one takes 3.5 components, 3.5 alloys, 1.75 machinery and
1.75 computers. One works finishes about one rocket every two months (Ben, 2026-12-25). Its buyers are the Launchpads, and it earns only
what they pay (`TRADE.md` § The rocket is a good): a works that loses is a loser like any other.

#### In-situ and premium routes

Two further routes exist to give `regolith` and `platinum_group_metals` consumers (NR-257). Both
are deliberately **poor value per unit** — they are about reaching a *place*, not about
efficiency.

At authored prices the three industrial steel routes clear over inputs, per unit of steel:
iron-nickel **7.6**, Smelter **6.6**, in-situ **5.1**. That ordering is the design, and it is why
the regolith ratio and regolith's `base_price` (1.0) cannot be tuned independently of each other —
see the note on the recipe in `scripts/recipes.lua`.

| Inputs | Output | Era | Why it exists |
|--------|--------|-----|---------------|
| Regolith ×8.5 | Steel | 1 | The Steel Mill's In-Situ Smelter, a variant. In-situ reduction on an airless body. Eight and a half regolith per steel against the Smelter's two iron ore: regolith is on every tile of every airless body, so the point is that you can build **from where you are**. |
| Platinum group metals ×0.5 | Computers | 1 | The Computer Works's Contact-Grade root, which the silicon chain upgrades. Contact-grade/catalytic route. At base price 40 this is a premium alternative to the silicon + copper + REE chain, not a cheap bypass of it. |

#### Food Processor

| Inputs | Output | Era |
|--------|--------|-----|
| Agricultural produce ×2 | Food rations | any |

#### Hydroponics Bay

| Inputs | Output | Era |
|--------|--------|-----|
| Water ×1.5 + steel ×0.5 | Agricultural produce ×5 | 0 |

A product building of its own (`hydroponics_bay`, BL-166) that produces `agricultural_produce`
from refined inputs instead of a terrain deposit — no "energy" resource exists in the roster, so
water (irrigation) and steel (the bay's own structure) stand in for it. Feeds the same Food
Processor → Food rations chain the Farm feeds; no new market good. It is its own building, not a method of the Food Processor: it makes produce, not rations. **Placement is terrain-gated
the opposite way from the Farm:** only valid where the terrestrial Farm deposit was NOT seeded
(`resource_deposit[agricultural_produce] == 0`), keyed off the processing_facility's target
resource in `placement_rules::can_place` (mirror image of the extraction deposit check;
`deposit_present` is the rejection reason on Farm-viable terrain).

---

## The recipe margin anchor (Ben, 2026-09-02)

**Every recipe pays at base price.** Ben's sentence: *"the simplest way to do this is to ensure
that all recipes (at base price) make a greater profit than marginal costs."* A recipe that cannot
clear its own marginal cost at base price is unprofitable **by authoring** — no demand channel,
band or scorer can rescue it — so this is the anchor every other economy lever sits on. It is a
statement about the three authored tables (`scripts/recipes.lua`, `scripts/economy.lua`,
`scripts/world_gen.lua`'s `base_price`), checked at **authoring time** and never against live
resolved prices, which is BL-740's (maintenance floor anchor) discipline applied to the whole roster.

**Two halves, because base is the middle of a band and not the price.** Resolved prices run from
`floor_mult` to `ceil_mult` of base (`MARKETS.md` § Price resolution), so a recipe positive at base
can still lose under glut.

- **M1 — marginal, at base.** Per batch (per unit for extraction):
  `revenue − marginal_cost ≥ k × marginal_cost`, where `marginal_cost` = inputs at base + wage per
  batch, and wage per batch = `base_wage / base_rate` (output and wages both scale linearly with the
  assigned workforce, so the per-batch figure is staffing-independent at habitability 1). `k` is
  `economy.recipe_margin_anchor.profit_over_marginal`; `k = 1.0` is the sentence verbatim — profit at
  least equal to marginal cost, revenue at least twice it.
- **M2 — fixed cost at the floor.** Per tick at `typical_workforce` (the staffing generation seeds a
  building with): `(revenue − inputs) × floor_mult × batches − wages − maintenance − goods upkeep ≥ 0`.
  Inputs and outputs both at the floor, since a glut market has everything cheap. Maintenance is the
  authored constant at workforce target 100; goods upkeep is the band's per-type basket valued at
  base. This is BL-740's anchor stated once for extraction and processing alike.

**The building rule sets the price (Ben, 2026-12-24).** Every good is priced so its anchor route pays
its building back on time (§ What a building costs and earns), and never below the break-even of
another route to it. Where that is less than `k = 1` asks, as it is for the advanced and heavy goods,
the anchor route clears `alternate_profit_over_marginal` instead; those goods are listed in
`recipe_margin_anchor.rule_priced`. The derivation is `tools/session/building_price_rule.lua`, and
`tools/verify/recipe_margin` is the check.

**The anchor route.** A good with several in-band routes is priced off its **cheapest** — the
lowest marginal cost per unit of primary output — and that route must clear `profit_over_marginal`.
Every other route clears `alternate_profit_over_marginal` instead (`0` = profitable at base), and
the floor half regardless. A recipe whose primary output is an extractable raw is always an
alternate: extraction is that good's cheapest route. The anchor is chosen among the routes a
**home body can run**, since the base-price table prices home-body markets: a route that runs only
on an airless body (§ Propellant Plant, "And it runs only there") is always an alternate (Ben,
2026-10-09) — so propellant anchors on `propellant_atmospheric`. A method research opens on top of
another, drawing inputs, does not price its good either: the opening route does, so the later method earns the
better margin on the same price (Ben, 2026-12-12: *"higher profit from these later tech unlocks"*).
Batteries are priced on lead-acid, not lithium-ion. The check (`recipe_margin`) still holds such a
method to the anchor's bar where it is the cheapest route, which the opening route's price clears.

**One price table for both bands.** A good's price is the larger of the two bands' anchor-route
needs, and the bands are kept compatible by keeping their routes to a shared good at comparable
depth: the ancient chain reaches steel in one step (the Bloomery Furnace, ore and timber), so its
anchor sits beside the Smelter's rather than three doubling stages above it. A per-band price
table was considered and rejected (Ben, 2026-09-02).

**What is exempt, and says so.** A recipe whose every output is unpriced has no market margin to
anchor and is listed, not failed — no recipe in the roster qualifies, since propellant carries a
base price (`RESOURCES.md`, Ben 2026-10-08). An **unpriced input** is a defect, not an exemption:
the good cannot be bought at any price.

**Retune order.** Green is reached from costs and rates first (the per-batch wage and maintenance
share move every row at once), then input quantities where a recipe is authored at zero or negative
value-add, and base prices **last** — each tier's price is the next tier's input cost, so lifting
prices compounds up the chain, widens the ladder `RESOURCES.md` rests on, and moves the derived
`ceil_mult` (re-derive it with `haulage_measure` after any change to the cheapest base price). Each
band carries its own price table; a retune must clear both.

**What the anchor does not claim.** It is necessary, not sufficient. A roster that pays at base can
still lose collectively when the money entering the field is less than what leaves it (`FINANCE.md`
owns the loop); the anchor is the precondition for that measurement meaning anything. The check is
`tools/verify/recipe_margin`; the owner is BL-744 (recipe margin anchor).

---

## Amenity and habitability buildings

Amenity and habitability buildings do not produce tradeable industrial goods — they produce conditions. Their output is a change in the local habitability score or population growth rate, which feeds into workforce efficiency and long-term productive capacity. The feedback model is `docs/economy/POPULATION.md`.

### Amenity buildings

| Building | Input | Effect | Land use set |
|----------|-------|--------|-------------|
| Park | — (no input; tile locked to amenity use) | Habitability bonus in vicinity | Amenity |
| Recreation Facility | Consumer goods (small ongoing consumption) | Habitability bonus; population satisfaction | Amenity |
| Cultural Centre | Consumer goods + luxury goods | Larger habitability bonus; reduces unrest | Amenity |

Amenity buildings are placed on tiles and lock them to amenity land use — no extraction is possible on that tile. High-habitability compositions (forest, grassland) give a larger base amenity value, so placing a Park on a forest tile is more valuable than on a barren tile. Leaving a habitable tile undeveloped has a smaller inherent amenity contribution without consuming the tile's potential.

### Habitability production buildings

These produce habitability goods (see `docs/economy/RESOURCES.md`) consumed by population centres. They use processing building mechanics (recipe, workforce scalar, the shelf) and differ from industrial processing buildings only in that their outputs feed population demand rather than further industrial chains. They are three product buildings of `processing_facility`, one welfare good each (BL-368, habitability tranche):

| Building (recipe) | Inputs | Output | Era |
|---|---|---|---|
| Water Treatment Plant (`clean_water`) | Water ×2 | Clean water | 0 |
| Consumer Goods Factory (`consumer_goods`) | Food rations ×1 + steel ×1 | Consumer goods | 0 |
| Pharmaceutical Lab (`medical_supplies`) | Water ×1 + agricultural produce ×1 | Medical supplies | 0 |

Steel stands in as the Consumer Goods Factory's refined industrial input, and water as the
Pharmaceutical Lab's process input — no standalone chemical `resource_type` exists, mirroring the
Hydroponics Bay's water-as-process-input precedent. **Building materials and Utilities are not
resources** (RESOURCES.md § Habitability goods): Building materials feeds construction cost,
which is a different consumption path, and Utilities is an abstracted budget cost — so there is
no Construction Yard and no Power Plant recipe. Verified by
`tools/verify/habitability_tranche_harness.cpp`.

---

## Infrastructure buildings

**The railway station (Ben, 2026-10-13).** A tile building on a city tile touching a rail line,
like the port on land: zero staff, a build cost and upkeep. It is where goods board and leave the
rail network (`LOGISTICS.md` § 4c); track is laid tile to tile beside it. Both are the nation's,
like every building on its ground (Ben, 2026-10-23).

Infrastructure buildings affect logistical or economic capacity rather than extraction or processing directly.

| Building | Function | Era |
|----------|----------|-----|
| Port | A sea-lane node for shipments on the body, and a maker of **trade points** for its owner (`TRADE.md` § The Marketplace); coastal placement (`is_coastal`) | 0 |
| Marketplace | Makes **trade points** for its owner each tick at its staffed rate — the capacity a trade spends to move goods between markets (`building_type::planetary_marketplace`; `TRADE.md` owns the rule). Cost and maintenance in `economy.buildings.planetary_marketplace`. | any |
| Launchpad | The door to space: where goods leave a body and arrive on it (`TRADE.md` § Trade between bodies: rockets). Banks **boost** by a production method and stores **rockets** (`SPACE_ASSETS.md` § Boost) | 0 (built), 1 (operational) |
| Truck Depot | Land-mode logistics node (`building_type::inland_logistics_hub`, BL-149): its tile joins the population-centre set that discounts the A\* haul cost of any intra-body convoy routed through it (LOGISTICS.md). The player-placeable counterpart to a city's free-hub discount — extends the cheap land network out to remote sites. Produces nothing (0 workforce); cost in `economy.buildings.inland_logistics_hub`. | 0 |
| Military Base | Unit muster building (`building_type::military_base`, BL-325). Produces nothing, staffs at zero, and is deliberately **not** a supply anchor — military reach IS the economic reach field. `docs/military/MILITARY.md`. | any |
| Bunker | Concrete on a tile (`building_type::bunker`). Produces nothing, staffs at zero, one to a tile on any land tile of the builder's own ground; its owner's units defending the tile gain defence and hardness by its condition (`docs/military/MILITARY.md` § Fortifications). Cost in `economy.buildings.bunker`. | any |
| Research Institute | The "how does tech get done" building (`building_type::research_institute`, BL-332). Passive: it adds research points each month to its owner's nation's research pool (`RESEARCH.md` § Research points), and only while staffed; like the University it is staffed at construction (Ben, 2026-10-10). RP are not a resource and never reach a market. | any |
| Schooling | Education building any settlement can host (`building_type::schooling`, BL-615 — stratum placement gates). Passive like the Research Institute; its qualification-raising effect belongs to POPULATION.md § Qualification. Placement is what defines it: it must stand **in** a population centre, of any stratum (POPULATION.md § Strata gate buildings). The Build door and the site finder offer it (Ben, 2026-11-07). | any |
| University | The Schooling building's City-tier sibling (`building_type::university`, BL-615). Passive; must stand in a centre of stratum **City (4) or above** — "you can't build a university in a town" (Ben, 2026-08-25). The Build door and the site finder offer it (Ben, 2026-11-07). | any |

**Stratum placement gates are authored data, not code** (BL-615, stratum placement gates;
POPULATION.md § Strata gate buildings owns the design). A building definition carries a
`placement_gate` — `requires_centre`, `min_centre_scale`, `centre_proximity_radius` — authored
per type in `economy.lua` and, for processing, per recipe in `recipes.lua`: the heavy
processor class (the steel-mill recipes) carries a small proximity radius, so a mill must sit
near a settlement's workforce while a miller need not. `placement_rules::can_place_in_world`
reads the gate generically and refuses with a distinct reason per axis (`needs_centre`,
`centre_too_small`, `far_from_centre`).

Storage capacity and per-node
throughput are **Logistic Points** — `docs/economy/LOGISTICS.md` § Logistic Points (BL-464):
a per-tick rate not a stock, a cap not a price, the node half only. There is no Warehouse or
Storage Depot building; a shelf holds unbounded quantities, and the constraint on moving goods is
the network.

**Trade buildings carry upkeep in goods (Ben, 2026-10-10).** A Marketplace and a Port
each buy **fuel and building materials** off their own market's shelf every tick, as any building
upkeep is bought — charcoal, timber and stone in the ancient band, refined fuel, timber and stone
in the industrial (`economy.building_upkeep.goods`). A trade building whose upkeep goes unmet
makes no trade points that tick (`TRADE.md` § The Marketplace).

**The Launchpad is the physical gate to space.** Every launch, and every rocket that arrives, passes
through one. A staffed pad is a processor whose product is **boost**, made by the production method
its owner picks and banked up to a cap (`SPACE_ASSETS.md` § Boost); it also stores **rockets** and bids
for more up to its storage cap (`TRADE.md` § The rocket is a good). See **`docs/economy/ERAS.md`** for
the Era 1→2 transition.

**The Rocket Works makes rockets** (Ben, 2026-12-15) from spacecraft components, alloys, machinery and
computers. It opens with Rocketry, and lives on the rockets it sells (`TRADE.md` § The rocket is a good).

*Save-format note.* Appending a `resource_type` value renumbers nothing but changes the length of
every per-resource array; every such array is sized off `resource_count`, so the append costs a
version bump and no per-array edit (BL-107, save-format header).

---

## Labour demand and the shortfall

The pool this demand draws on — how much labour a body's centres yield, who wins it when it is
scarce, and what it is paid — is [`POPULATION.md`](POPULATION.md) § Workforce model.

**Demand** is the sum of `workforce_assigned` over the nation's producing buildings on the body
(extraction and processing only; ports and depots demand no labour), capped by the body's
habitability cap `min(1, mean_hab / 0.6)` (BL-041, habitability gates workforce).

What a building's labour and maintenance cost the treasury each tick is
[`FINANCE.md`](FINANCE.md) § Building operating cost.

`workforce_assigned` itself is an authored constant set at placement (0.5 for producing types,
0 for passive infrastructure) and is never player-edited. The **player lever is
`workforce_target`** (0–100 %), set by the game (below).

**Infrastructure staffs to full and stays there (Ben, 2026-10-26).** Every building that is not
a producer — port, truck depot, railway station, Marketplace, launchpad, military
base, research institute, schooling, university — is authored at full employment, the internal
maximum 200 (shown 100 %), by generation and by construction alike (`default_workforce_target`).
No solver or dial moves it: the auto-solver steps producers only, and a rival's `set_workforce`
is refused on infrastructure. Labour contention still applies where the building draws labour —
a short body scales a marketplace's points down — but no default holds it at half. Full staffing
pays full labour maintenance (`FINANCE.md` § Building operating cost scales its labour portion
with the target). A port's trade points and every network node's Logistic Points are flat per
building, so staffing moves neither; a marketplace's trade points do scale with it.

### Workforce target and the auto-solver

On top of the assigned fraction sits a **workforce target** (`building_component.workforce_target`, 0–200 internally, default 100). **The player reads it as 0–100 % of full employment** (Ben, 2026-10-13: *"100% is just the label for fully employed"*): the shown percentage is the internal target ÷ 2, so a building at the internal maximum reads 100 % and the economy is unchanged by the label — a scalar on both output and the labour portion of wages/maintenance, applied identically in `economy_system` and `budget_system`. The design is BL-181 (workforce auto-solver).

**The game sets the player's workforce, and it moves one step a quarter** (Ben, 2026-10-13: *"let the game auto set the workforce, approaching a more profitable value every quarter"*). Every third economy tick (once a quarter; a tick is a month), `solve_workforce_target` (economy_system.cpp) finds the target that maximises the building's estimated net profit on the grid **0, 25, 50, 75, 100 %** shown (0, 50, 100, 150, 200 internal), and the building's target moves **one 25 % step toward it** — never further in one quarter. A building already at the best target stays. The step is the game's answer to a solver that would otherwise jump: staffing follows the market, it does not snap to it. Because the model is otherwise *linear* in the target (output, wages, and the labour part of maintenance all scale with it), a fixed-price optimum would be degenerate bang-bang (0 % or max) — the **interior optimum comes from the local market price response**: more output raises local supply, which lowers the clearing price (`base · √(demand/supply)`, `docs/economy/MARKETS.md`). The solver reprices each candidate tier against that response — inside the same authored price band the market clears in (`wf_target_price`, MARKETS.md § Where the band lives) — and takes the best net. It is deterministic (reads last tick's market state), **the player's nation only**, and applies only to producing types (extraction / processing).

**The player has no workforce control** (Ben, 2026-10-13): the slider, the **Auto** control and the player's `set_workforce` verb are retired, and the building card shows the target read-only. This REVERSES the BL-181 opt-out (a manual tier pinned the value; Auto handed it back). It is still the sole sanctioned auto-action on the player's nation, now without the opt-out — `../ai/AI_OPPONENT.md` § 11 records the change. Rival nations keep their own `set_workforce` verb under their grant (carried over from the corporation, Ben, 2026-10-23), within the same internal 0–200 range.

*Fidelity:* labour contention is held at its current value, input-price response is ignored (inputs valued at the current price), and the tier search is coarse (25 % steps) — so the target can hunt by ±one step between two tiers of near-equal net.

**An input is priced at what the draw pays (Ben, 2026-10-08; BL-1232, power plants per grid).**
The solver values each input at its market's **posted price** — the price the draw is billed at
(`FINANCE.md` § the ceiling: a draw reads and pays the posted price) — never at a forecast from
this tick's listings alone, which reads a stocked shelf with little listed as a good at the 5×
cap. Measured: a power plant paying about 3.2 a unit for petroleum, with 500–660 units on its
market's shelf, was forecast at the cap and zeroed while it netted +13 to +17 a tick. **Power is
read on its grid:** for a building that makes or uses power, the solver reads power's supply and
demand pooled over the building's grid (`LOGISTICS.md` § 3a), the same pooled figures the market
prices power on — never its own market's alone.

---

## Output and the shelf

**A nation holds no stock; its buildings' output lands on a market's shelf and is sold there (Ben,
2026-10-10).** Its one held stock is an SHQ's military stockpile, which buys off the shelf
(`MARKETS.md` § The one held stock). `MARKETS.md` § The shelf economy owns the rule; this section is production's side
of it.

**A building clears in its own tile's market.** Its output lands on the shelf of the market whose
catchment holds the building's tile (`market_for_tile`), and its inputs and upkeep are bought off
that same shelf (Ben, 2026-09-15: the market, not the body, is the unit). A nation with works
in two catchments on one body sells into and buys from two markets, and moving goods between them
is a trade (`TRADE.md`).

**A plant is fed only through its own shelf, at its own shelf's price.** The fair-price ceiling is retired (Ben, 2026-12-11; `MARKETS.md` § Settled: every draw BUYS), so every price passes the check this names. A processor draws an
input only where its own market's posted price for it is at or under the fair-price ceiling
(`MARKETS.md`); output standing in another market reaches it only by landing on that shelf. So a
nation does not start a new processor whose input is already priced over the ceiling on the
plant's own market. That market is short of the input past what a plant pays, and the new plant
would only starve beside the plants already there (`../ai/AI_OPPONENT.md` § Build only what runs).

**Landing is selling.** At the tick's clear the owner is paid the quantity landed at that tick's
clearing price, the market the counterparty whether or not anyone bids, and the goods move onto
the shelf (`MARKETS.md` § The clearing tick). A glut drives that price to the floor, and the maker
feels it: that is the signal to make less or ship elsewhere.

**Vertical integration is a location, not a free transfer.** A smelter beside its owner's mine
buys the ore off the shelf the mine sold it onto, at the posted price — the same as a rival's smelter would. What the owner gains by placing the two together is the
haul it does not pay, not goods it does not buy.

**Output lands at the clear, not when it is made.** A processor cannot draw a sibling's output from
the same tick; the goods reach the shelf at the clear, for the next tick's draws.

**What it costs, stated.** A nation whose works straddle a catchment line does not feed a processor
from a mine in the neighbouring catchment by moving goods between its own buildings; it trades, or
its processor buys what its own market holds. The landscape search must score a straddling
placement as the logistics problem it is. Labour pools stay per `(owner, body)`
(`POPULATION.md` § The labour pool) — people commute within a body; goods do not teleport within
one.

**A producer with no market under it makes nothing.** With no shelf to land on, there is nowhere
for its output to go; a body's first completed building spawns its market
(`MARKETS.md` § Spontaneous market emergence). A grid good (power) made at a market off the grid
is likewise not made (§ Power).

**The opening stock is on the shelves.** Generation's opening stock is placed on the shelves of the
markets each nation's buildings sit in, split by how many of its buildings each market's catchment
holds (its capital's market if none), and no money moves for it (`../generation/CORPORATION_GENERATION.md`
§ Pass 4b).

At the economy tick boundary:

1. **Supply** is everything that landed on the market this tick — buildings' output, trades'
   cargo, captured cargo, procurement deliveries — plus the shelf's share of the stock already
   standing there (`MARKETS.md` § Price resolution).
2. **Demand** is what processing buildings, construction sites, upkeep and trades set out to buy
   this tick (the *want*, the whole need — MARKETS.md § Want and fill), plus population and
   background demand.
3. **Transactions clear at the market.** A landing is paid at the tick's clearing price, and a
   draw off the shelf is billed at the posted price it was drawn at, against the owning nation's
   treasury. The price is resolved each Tick from the supply/demand ratio as
   `base × √(demand/supply)`, clamped to the `[0.25×, 5×]` band and EMA-smoothed. Demand and
   supply come from real actors: population centres and the offstage economy on the demand side,
   every nation's real buildings on the supply side. See `docs/economy/MARKETS.md` for the clearing model.

---

## A shortfall scales output; it never idles (Ben, 2026-08-31)

**Any upkeep draw a building cannot meet reduces what that building produces. It does not switch the
building off.** This holds for every goods draw — materials, power, whatever a later channel adds —
and it is a rule about the *economy*, not about any one channel.

The reason is a loop, and it is why the rule is absolute rather than a default. A building idled for
want of an input stops buying that input. It was a **buyer**, and the price it was willing to pay is
the signal that would have called forth the supply. Idle it and the signal disappears, so the supply
is never built, so the draw stays unmet, so the next building idles too. A new universal draw is
unmet everywhere at once on the tick it is introduced, which turns that loop into a cliff rather
than a slope — and halving the rate only delays it, because the cause is structural rather than one
of magnitude.

A building on reduced output keeps bidding. That is the whole difference: it stays a participant in
the market that has to supply it.

**Dim, never dark (Ben, 2026-09-02).** The reduction has a floor: an unmet draw decays a building's
supply factor by the authored step per tick down to `supply_floor_permille` and no further, so the
worst-supplied building still runs at that fraction of nominal. A decay without a floor is an idle
with a delay — every building whose draw is never met goes dark exactly `1000 / decay` ticks in,
together, which is the cliff this rule exists to prevent. **And no wire, no draw:** a grid good
(`LOGISTICS.md` § 3a) is drawn only where the road network reaches the building's tile. Where it
does not, the good cannot arrive, so the building neither draws it nor weakens for want of it; the
ordinary goods in its basket still draw and still bind. Owner: BL-746 (upkeep starvation cliff).

**And no price, no draw (Ben, 2026-09-06).** A building draws a grid good only once its **catchment
market has priced it** — that is, only once the market this building clears against has ever
resolved a real price for that good, rather than carrying the untouched authored default. Before
that moment the good has no supplier the building could have bought from, so a draw against it is
not scarcity being expressed, it is a bill for a market that does not exist yet.

This is the third rung of the same rule, and it exists for the same reason as the other two: it is
what lets a supply industry **come into being at all**. A universal draw switched on at tick 0
prices out the generation buildings that would have met it — a generator short of power throttles
itself — so the draw suppresses its own supply and the shortfall is structural rather than
transient. Gating on the priced market makes the draw arrive *behind* the industry instead of ahead
of it.

**The failure mode is that this silences the scarcity rather than resolving it**, and it is not
distinguishable from success by the supply factor alone. A grid good that is never priced anywhere
is never drawn anywhere, and the field then reads healthy for the reason a field with no economy
reads healthy. So the pair is read together: the **supply factor** and the **price of the grid
good**. A supply factor climbing while the good stays unpriced is the fix hiding the problem; a
supply factor climbing while the good carries a real, moving price is the industry having been
allowed to form.

**The corollary for authoring:** a channel's rates may ship at zero while its shape ships complete.
A draw for a good the world does not yet make is not a channel that needs tuning down — it is a
channel whose supply has not been induced yet, and the honest response is to ship it inert and turn
it on when the good exists.

---

## Power (Ben, 2026-08-31)

**Power is not a traded good and not a per-body pool. It is a grid.** Ben's ruling:

> *"Power travels via road infrastructure, although it is different from a convoy, it has a 1 mo
> travel time or weight. So if there is a connection from a power source to the player's HQ, they
> will be able to use the power on the next tick. Power can be stockpiled, but not infinitely."*

### What it is

A **generation building** converts fuel into power. Every building that needs power **buys** it, and
the purchase is **an input of its recipe** (Ben, 2026-12-11, below). Ben, 2026-08-31, settling this:

> *"I believe we need to distribute power across all industry. This means that it has to be a bought
> good when it is taken as upkeep. Therefore corporations can buy power from each other, and
> background companies can produce power with a profit."*

The buyers and producers are nations' buildings (Ben, 2026-10-23); the ruling that power is bought
and made at a profit stands.

So power is:

- **A bought good.** It has a price, it clears on the market, and a short building **bids for it** —
  exactly the shape § Settled: every draw BUYS gives every goods draw. Power upkeep is the first
  channel built on that rule rather than an exception to it.
- **Never cargo.** It has a price but no convoy: transmission is the road network itself
  (`docs/economy/LOGISTICS.md` § 3a), so it is the first good whose **movement and market are
  separate questions**.
- **Connection-gated.** A buyer can only match a seller its network reaches. That is what keeps
  power a *regional* price rather than a world one, and it is the whole reason a road matters twice.
- **Stored, with a ceiling.** Unlike every other good, its store is capped: the ceiling is read
  against the market's shelf plus what lands there this tick. A generator running
  into a full store is producing nothing anyone will ever buy — a real decision rather than an
  accounting detail.

**Generation is sized per grid, not per body (Ben, 2026-10-07; BL-1232, power plants per grid).**
Power moves only within a grid (`LOGISTICS.md` § 3a), so the world's generation is measured where
it can be used: a body's power gap is the sum over its wired grids of `max(0, need − output)`,
and a power plant is placed in a short grid's provinces. **A nation reads its own buildings live
and every other building nominally (Ben, 2026-11-04; BL-1485, power grid measure).** Its own
buildings count as the grid runs them: the need is their actual draw — upkeep at their output
share, none for a building its funding gate idled or for the capital's free depot — and the output
is each of its generators at its own staffing and supply factor, one under construction at the
staffing construction gives it. Every other nation's buildings on the grid count only as what is
public of them — that they exist, their type and their recipe: a type's upkeep once complete, a
recipe's output at the nominal run, built or building. Where no nation is measuring — generation
sizing its walk — every building is read nominally. A surplus on the core grid never cancels a
deficit on another. A grid needing less than half of one plant's output is left to a road that
joins it to a bigger one rather than given a plant of its own, so long as some generator already
feeds it. **A dark grid is always short (Ben, 2026-12-11):** a grid that draws power and that no
generator feeds counts short however small its need, because power is a hard input and every
building on a dark grid runs at nothing. **Unpowered grids first (Ben,
2026-10-08):** the body's power plants — a capped number — go first to short grids with no
generation at all, and only then to grids that already have some, so a core grid's shortfall
cannot take every plant and leave a secondary grid dark for the campaign. The scorer's power-plant estimate
reads the same per-grid gap, and counts plants already under construction on that grid as supply
(`../ai/AI_OPPONENT.md`). Measured before: generation put every plant on the body's core grid on
four of five seeds, and the settle then started 11–13 plants on a grid needing one.

**Generation is a business, not a cost centre.** Nations build power plants and run them at
a profit, which is the point: it gives the plant a reason to exist, and it means
power supply is induced by price the way every other good's is.

### Power is an input (Ben, 2026-12-11)

**A building that needs power takes it as an input, beside its other inputs.** Ben: *"show power draw
as an input for the recipe for buildings that require power. We should also treat this as an input
demand in the market. This clarifies the mechanic."* And: *"Retire the 'unpowered' mechanic and treat
it like any other input good."*

- **Who draws it.** In the industrial band, every Extraction Site and every Processing Facility whose
  recipe does not itself make power. A power plant draws none.
- **How much.** The authored monthly power of the building's type (`economy.lua`, the industrial row
  of `building_upkeep.goods`) is what it draws running at its default staffing. It draws in
  proportion to how hard it runs: staffing, labour contention, its workforce target and its share of
  the month built. A processor's power per batch is that rate over its default batches.
- **Technology cuts it (Ben, 2026-12-28).** The Energy branch takes a little off the power every building
  of the nation draws; a technology may name one building alone, as Hyperscale Cooling names the Data
  Centre and Solar Electrolysis the Electrolysis Plant. The bid, the bill and every quote read the
  reduced draw. The fuel a power plant burns is its recipe's input and is not cut.
- **Where it shows.** The building card lists Power among the recipe's input rows, with the month's
  need. The market counts the draw as **input demand**, beside the processors' other inputs, not as
  upkeep.
- **What it costs (Ben, 2026-12-14).** Every profit reckoning charges the power as an input cost, at
  the building's own market's posted power price: last month's reading (the power it drew), which
  the card and the rivals' loss-streak idle read; and the forecast and prospective estimate (its
  need at the run priced), which the Build door, the card and the rival scorer read. The card's money column carries a Power input
  row. A profit that left power out would show a building earning what its owner is not paid.
- **A forecast short of power says so (Ben, 2026-12-15).** The Build door, the Site Finder, the Method
  lever and the card's forecast ask whether the grid can power the building, under the same two
  thresholds as the tick, and quote upkeep alone, short of Power, where it cannot
  (`../ui/ledgers/construction.md` § What the quote asks). The rival scorer does not ask.
- **How it fills.** As before: the bid is placed on the building's own market, and the grid fills it
  from every shelf on the province grid, pro rata when the grid is short (`LOGISTICS.md` § 3a). A
  building in a province with no grid has no power to buy.
- **Short of power.** It runs short exactly as it does on any input: the scarcest input, power
  included, sets the run, under the same two thresholds (`t_full`, `t_idle`). An extraction site,
  which has no other input, scales its output by its power fill under the same thresholds. There is
  no separate decay and no "Unpowered" state: a short month costs that month's output, and the next
  month's fill sets the next.

Power leaves the upkeep basket's live draw. Repair goods (timber, stone) stay upkeep, and their
shortfall rule is unchanged.

### Wind (Ben, 2026-11-05)

**A wind turbine is a power building that burns no fuel.** It stands on land and feeds the grid as a
plant does, and it pays its way by its site, not its fuel bill. Water takes no turbine
(`TILES.md`: the offshore Oil Platform is the one building on water). It is a Power Generation
recipe with no input and a smaller output than either fuel route, so it earns between them at base
prices. A nation opens it by researching Wind Power, in the Energy branch (`tech/DIGITISATION_TREE.md`).
Generation founds none: no nation holds a node before play, and a recipe research opens is out of what
the campaign build walks.

### Solar and fusion (Ben, 2026-12-12)

**Two more power methods burn no fuel chain.** The Solar Array, opened beside the Wind Turbine by
Wind Power, draws solar panels as they wear and batteries as its night storage; Solid-State
Electrolytes opens a Storage Solar Array that draws more batteries for twice the output. The
Fusion Reactor, which Space Industrialisation opens (Ben, 2026-12-28), draws fusion cells. Each is a Power Plant method
(§ Era goods' buildings and methods).

### Why this closes the fuel chain at BOTH ends

`coal` and `petroleum` are on the census's *extractable, no market sink* list — petroleum produced
6169.9 against demand **0.000** in the industrial band. Power gives them an endpoint, and because
power is bought rather than self-supplied, **both links of the chain bid on the market**:

    fuel  --(bought by the generator)-->  power  --(bought by every building)-->  consumed

The generator's fuel purchase is an ordinary processing input. The building's power purchase is
one too (§ Power is an input). Both bid, so neither severs the chain — which is MARKETS.md property 3
satisfied twice over, and property 4's *derived demand propagates through links that bid* working
exactly as designed.

**An earlier draft of this section had power NOT traded** — generated by an owner for its own connected
buildings. Ben overturned it the same day, and the reason is the one that matters: as private
infrastructure, power demand is bounded by each owner's own generation, which is a small closed loop.
As a bought good, **every building on the map is a buyer**, which is the economy-scaled sink the
census says is missing. It also fixes the harsher consequence of the private reading, where an owner
with no fuel access was simply stuck; now it buys power from someone who has fuel, which is trade.

### It trades internationally, and that is not a detail

**Power crosses borders** (Ben, 2026-08-31). The road network does not stop at a national boundary,
so neither does the grid: a generator in one nation sells to a building in another wherever the
network connects them.

**The machinery already exists.** MARKETS.md § Tariffs resolves a market to a jurisdiction through
`market_component::centre_tile` and `world::tile_to_nation`, and charges the enacted import duty on
any matched trade whose buyer is domiciled outside it. Cross-border power is an ordinary
cross-border sale. Nothing new is needed to make a nation earn from the power flowing through it.

**And it reaches Alarm, which is the strongest thing about it.**
`docs/economy/ERAS.md` § The point of an Era makes **Alarm** Era 1's defining pressure, and its
danger table names the answer in the economic dimension: *"keep
cross-border routes live; trade interdependence is the cheapest Alarm suppressant in the game"* —
with **Autarkic Substitution** listed as the herring that looks like resilience and cuts the ties
holding Alarm down.

International power is that interdependence in its most legible form. A nation whose lights depend
on a neighbour's generation is a nation with a reason not to escalate, and severing that tie — by
autarky, by tariff, or by interdiction (`LOGISTICS.md` § 7) — is a visible, causal step toward
war. That is a system feeding **Trade and Conflict at once**, which is the test
`docs/SYSTEMS.md` sets every system, and very few pass on both.

### Power is what makes the Industry channel viable

MARKETS.md's Industry channel ships its rates at **zero**, because the goods it drew — tools, planks
— are *produced 0.0* in band, so every draw went unmet and the operating firms of the time collapsed 227 → 19.
Power is the first entry in that basket the world will actually make, because making it is
profitable. Turning Industry on for power is therefore a different proposition from turning it on for
tools, and this is the order to do it in.

### The shortfall rule, and the lesson it inherits

A building short of power **runs short as on any input** (§ Power is an input). The BL-641 lesson
still binds: an idled building that stops bidding kills the buyer that would induce the supply, and
the measured result was operating firms collapsing **227 → 19**. An input draw keeps that lesson by
construction: a building short of power still posts its whole want, so the price rises and the
generation that answers it gets built.

### Band

**Industrial band only** (Ben, 2026-08-31). The ancient band gets no power analogue: `charcoal`
already carries real household demand there and is not an orphan, so a second design against a band
the prototype does not open on would be work without a reading behind it.

---

## Construction as a rate (retired, Ben 2026-10-27)

**Construction has no sector and no capacity.** A build site progresses on its **materials and its
days alone**: the material-supply rate and the stretch/pause rule below set its pace, and nothing
else does. There is no construction building, no construction production method, and no
construction-capacity good drawn by a site, by building upkeep, or seeded by generation.

Ben's ruling, retiring the 2026-08-31 design:

> *"I've had a look at the construction capacity mechanic... We are going to retire that system,
> and it will hopefully make building smoother."*

**What it was, so the retirement reads.** The 2026-08-31 ruling made construction a sector: a
construction yard ran one of five era-banded production methods (timber frame, stone and brick,
iron frame, steel frame, reinforced concrete), drew that method's goods, and produced construction
capacity; every site drew capacity beside its materials, and generation seeded yards so the
methods' inputs had demand from tick 0. Its aim was a continuous, economy-scaled construction
channel (MARKETS.md property 1) in place of an episodic one.

**Why it goes.** It made building rough rather than smooth: a second scarce input every site waited
on, a yard every market had to stand before anything could build there, and a provisioning step
generation had to run and reserve room for. Its own measurements recorded the cost — a capacity
draw folded into the build rate collapsed operating firms, so capacity was made to stretch and never
pause; a maintenance draw collapsed them on a cold start, so it shipped at zero; and the seeder had
to be bounded by a count of yards because yards that could not run never raised production. The
channel it was meant to make continuous is still served: every site bids its materials on the
shelf, a stalled site registers its want, and that want is visible to the price signal.

**What stays, as slots.** `construction_capacity` stays in the resource enumeration and the five
methods stay in the recipe table, because both index saved data — a resource indexes every saved
per-resource array, and a recipe's id is stored in each processing building. They are retired in
name and comment: nothing produces or consumes the good, and no door, scorer or seeder lists the
methods. A yard an old save still holds is idle: it draws nothing and makes nothing. Its leftover
shelf stock spoils away. The two dials that tuned the system (`capacity_per_build_tick`,
`seed_capacity_per_building`) are refused by name if authored.

**NR-592's point survives the retirement.** The scorer must still price `resource_build_cost` when
scoring a build. A candidate that scores on cash alone proposes builds the shelf cannot serve
(`corp_ai.cpp`'s construction-materials gate).

Construction is a **market-gated** process, not an instant purchase (BL-095, construction pacing).
Placing a building gates on affordability (the nation's treasury must afford the whole build to
commit to it) and pays the whole flat `build_cost` then; the materials follow as the site builds
(§ Construction is measured in days). Each economy tick a building under construction:

- draws its materials for the days it built since the last tick — `resource_build_cost` over the
  build's duration in months, per month of work — as **real market demand** (competing with
  population and other builds, bidding the local price up) and buys them at the shelf's posted
  price (Ben, 2026-10-26: costs depend on market prices);
- progresses at a **rate set by how much of that per-tick material need the local market can
  supply** — read from, and drained from, the real stock of the market whose catchment holds the
  site (`market_component.inventory`, MARKETS.md § Real market inventory) — the only stock there
  is, the owner's own output included, which reached the shelf by landing and is bought like
  anyone's. Market supplies the full need → full speed; supplies part
  → **stretched** (up to `max_stretch ≈ 10×` the base duration); supplies less than
  `1/max_stretch` → **paused** until supply recovers.

A site never waits on money: what its materials cost past the treasury drives it negative (Ben,
2026-12-28; `FINANCE.md` § The money loop).

So a build in a thin market slows or stalls rather than completing instantly, and its materials
are paid for across the build. The front door shows the analog rate/ETA/paused status rather than a
binary reject. Tunables live in `scripts/economy.lua` § `construction`. A build stalled for want
of an input registers that want as demand, so the stall is visible to the price signal.

### What a building costs and earns (Ben, 2026-11-25)

**A building pays back in six years, at base prices (Ben, 2026-12-24):** *"let's change that target to
pays back in 6 years rather than 2-3"*. Build costs are the given, and prices are set so that a
building's net returns its whole cost in 72 months. A mine varies by good: iron ore six years, the
richer goods (farm produce, petroleum, copper and rare earth ores) five, the bulk ones (coal, water,
silica) eight. This replaces the rule of 2026-11-25, twice the cost over three to six years. Net here
is at base prices and **full staffing**: output less inputs, wages and maintenance. A building opens
below full staffing, so its first months read slower than the rule, and that is true. Different
markets hold different supply, so a live site earns more or less than the rule; the rule sets the
default. A method research opens is not what prices its good, so it pays back sooner.

**A nation's other monthly bills moved with prices (Ben, 2026-12-24).** Wages, maintenance, the
haulage bill, units' pay and space upkeep are 0.35 of what they were, about what prices fell by. Cutting
prices alone sent every nation broke. One-off credits - build costs, hiring, launches and opening
treasuries - are unchanged, so everything a nation buys takes longer to afford.

**Credits are counted so a building costs hundreds (Ben, 2026-11-25).** The whole currency is
scaled to it: prices, wages, upkeep and treasuries together, so goods volumes are what they were. An extraction site costs **265 credits** at base
prices. Every family has a band:

| Family | Cost at base prices | Payback |
|---|---|---|
| Camps: stone, timber, sand, clay, peat, hides, fibre | 105-190 | 6 years |
| Extraction: ores, coal, petroleum, water, farms, crops | 265 | 5-8 years, varying by good |
| Basic processing: steel, fuel, copper, food, silicon, water, power | 195-600 | 6 years |
| Advanced processing: machinery, alloys, computers, consumer goods, medical, rare earth alloy, propellant | 450-1,200 | 6 years |
| Heavy works: arms, vehicles, artillery, drones, airframes, hulls, ordnance, spacecraft, rockets | 2,500 | 6 years |

**An industry needs several mines (Ben, 2026-12-28).** *"We should tweak extraction buildings so that
we have to build more of them. I have only two iron mines, but I'm able to supply four steel mills
comfortably."* A hand-dug site on a median deposit makes about 6.7 of its good a month at full
staffing, half of what it did, and costs a quarter more in credits. A fully staffed Steel Mill burns about 10.7
iron ore a month, or 8 once upgraded, so a mill wants a mine or more of its own. Raw prices rise until the mine still pays back in
its time, and every good made from them rises with its inputs. The ore a batch of steel takes stands:
cutting it would have undone the change.

**Processing costs more and earns more per month**, and it does not run out, where a mine's deposit
does. So a nation that climbs the chain out-earns one that only digs.

**Heavy works turn a profit on volume (Ben, 2026-11-25).** A nation buys heavy goods to raise its own
forces, and a works that only broke even would not be built. So a heavy works makes a **large surplus
of goods** for its cost, and that volume is what turns its profit. A heavy works' batch makes twice
the goods of a processor's, from twice the inputs. The arms works are the
exception, below.

**An arms works is small and dear (Ben, 2026-12-22).** *"Let's reduce the output of arms factories."*
An army wears out a unit or two of each arm a month, so a works making ten could not live on one. The
Ordnance Works and the seven kit works run a **quarter** of the heavy batch, inputs and outputs alike:
about 2.7 goods a month at full staffing. Each good's base price is set so the works still pays back
in six years. Spacecraft and rockets keep the heavy batch.

**Buildings that earn nothing are priced by role:**

| Building | Cost | Building | Cost |
|---|---|---|---|
| Depot | 150 | University | 800 |
| Bunker | 200 | Research Institute | 800 |
| Marketplace | 300 | Airbase | 1,000 |
| Railway station | 300 | Astronaut training centre | 1,200 |
| Schooling | 300 | Launchpad | 2,500 |
| Port | 600 | Missile silo | 3,000 |
| Military base | 600 | Orbital defence battery | 4,000 |

Their upkeep is about 0.3-0.8% of their cost a month.

**The opening wait is measured, not targeted.** Every major opens on 1,000 credits (`../generation/
NATION_GENERATION.md` § Pass 7). How long a major's kit takes to afford its first construction on
top of that is a reading of the playtest (`tools/session/playtest_run.sh`), not a figure the prices
are tuned to. This replaces the twelve-month wait (Ben, 2026-11-22), which priced a mine at about a
year of a major's net and stopped reinvestment compounding.

**One bill for every build.** A live build, a founding and every site the settle places pay the same
authored bill: the building's own credits plus its materials at the tile market's price. There is no
price curve on top of it, so the majors' and minors' kits and the opening position read the prices the
player builds at.

**The cost lives partly in materials.** Materials are bought off the shelf at the tile market's
price, so a nation that planned a steel chain has a real edge over one that did not, and a nation
building hard moves the price it pays. A mine's steel is about a fifth of its bill; a camp is built of
cheap timber and stone, so its bill is mostly its own credits.

**Construction steel is a third of what it was (Ben, 2026-12-22).** A mine takes 7 steel and a processing
building 8, every other type's steel cut alike, and the building's own credits rise by what the steel
cost, so the whole bill stays the family's figure above. Roads, camps and upkeep are unchanged.

**Searching is rewarded by the sites themselves.** A good site pays back in years and a poor one
barely. The site finder stays open from the start (`../ui/ledgers/construction.md` § The site ledger;
Ben declined gating it behind research), so what rewards searching and planning is the spread between
sites, not access to the list.

### Construction is measured in days (Ben, 2026-10-24)

**A build's time is a number of days, so a building can finish between months.** Each type's
duration is authored in days (`build_duration_days`, `scripts/economy.lua`), times the placement's
site multiplier (§ Construction site time), rounded to a whole day.

**Durations scale together (Ben, 2026-11-05).** Every type's days scale by the same factor, anchored
so an extraction site takes **120 days** (a ×2/3 scale), and the differences between types stand. Time
is not the opening's brake; money and materials are (§ What a building costs and earns).

- **Construction starts on the placement day (Ben, 2026-10-25).** A site begins building the day it
  is placed. A 120-day build placed on day 10 of a month completes on day 130.
- **Credits are paid up front, once (Ben, 2026-10-25).** The whole flat build cost — `build_cost`
  times the site multiplier, the credit part of the capex — leaves the builder's treasury when the
  site is placed. No economy tick pays construction credits after that. The build door admits a site
  only when the treasury's uncommitted part covers the whole capex, so the payment never overdraws
  it; a site the treasury cannot afford is refused, never placed in debt. A founding site, which
  generation stands complete, is priced by generation instead.
- **Materials are drawn in arrears, at the tick (Ben, 2026-10-25).** Each day built is owed its
  materials. Each economy tick draws, off the market's shelf, the
  materials for the days built since the last tick, and buys them from the market then, at the
  shelf's posted price — a build's cost depends on market prices (Ben, 2026-10-26). A tick draws
  at most one month's materials plus any shortfall carried from before. Whatever part the shelf
  cannot cover stays owed and is drawn first at the next tick. A building that completes still owing
  materials pays them at the ticks after.
- **The rate for the month ahead is a claim on the shelf.** At each tick, after the draw, a site's
  supply rate — full, stretched or paused — is set from the shelf that is left, less the materials
  still owed by every site there. That rate times the month's days is the progress it makes: a
  paused month adds no days, and in its last month a site needing fewer than 90 days claims only
  them. The rate **claims** its share of the shelf; nothing is drawn until the next tick. Sites claim
  in ascending building id, a short shelf shared pro-rata as every shelf draw is (MARKETS.md § Price
  resolution). A site placed between ticks builds for the rest of the month at the rate the shelf
  allows less every claim already on it, so a later site reads what earlier ones left. A month's
  claims on one shelf never exceed what it held when they were made, save as below.
- **A new site never waits for the month to turn (Ben, 2026-12-22: "they should build over daily
  ticks").** Where a shelf's stock of a material is all claimed, or what is left is too little to
  serve the site even at the slowest rate, the shelf is empty to that site and imports as an empty
  one does (MARKETS.md § An empty shelf imports). It builds from the placement day, and the days
  built are owed at the tick like any others. Only a material that cannot be imported holds it.
- **A site that owes materials waits for them.** A debt is carried only when the shelf ran short of
  it, and the month ahead reads the shelf less every debt. So a site carrying a debt in a material
  builds nothing ahead on that material until the debt is paid; it resumes at the tick that pays it.
  The debt comes first because it is work already done.
- **A cancelled site is refunded its credits in full (Ben, 2026-10-25).** A site demolished or
  cancelled before it completes returns the whole credit cost it paid at placement to the payer — a
  nation's treasury, booked on its monthly return as a refund. The materials it drew are not
  returned: they were spent on the site. Any it still owed are cleared, not drawn. A standing
  building refunds nothing. The seat's clean slate of construction cancels its sites under this same rule,
  with no exception for the materials (Ben, 2026-10-26, NR-1075).
- **The state's funding gate prices this money.** A state site costs nothing in credits at the tick.
  Its bill at a tick is the materials it owes, at the shelf's posted price, which the gate knows
  exactly when it runs (NATIONS.md § What a nation owns, "A losing building idles").
- **Progress is daily, and a site completes on a day.** Between clearings a site advances day by
  day, as surveys do. Completion fires that day: the building is operational, and a port or
  truck depot joins the network then.
- **The first month is prorated.** A building finishing mid-month produces for the rest of
  that month. At the next economy tick its output, operating costs, wages, inputs, upkeep goods
  and Logistic Point need are scaled by the share of the month it stood complete. From then on
  it runs whole months.
- **Every path counts the same days.** A path that steps whole months with no day loop (the
  settle, a headless run) catches up the month's unadvanced days at the clearing, from one
  cursor, so it completes each site on the same day the live day loop would. A site placed on
  such a path starts on the cursor's day, as it would in the live loop.

### Construction site time — a hard site costs more, and the price says so (Ben, 2026-09-23)

A build's duration depends on **where**, not only **what**. Three multipliers, each 1.0 in the
cheapest case, are fixed at placement: **landform** (the per-landform cost a convoy pays to cross it,
plains 1.0 up to mountain 2.0 — `LOGISTICS.md`), **reach** (linear in the tile's distance from its
nearest supply anchor, up to `1 + site_time_reach_scale` at the reach budget's edge), and **stack**
(an established site builds faster — one discount step per building of the same type already on
the tile, floored at `site_time_stack_min`).

**The multiplier stretches materials and cash as well as time.** The draw is the build's materials
over the *authored* duration per month of work, and a hard site simply draws it for more days, so a
site at ×1.5 consumes one and a half times the authored basket; its flat cost, paid at placement, is
the authored `build_cost` times the same multiplier. That is the ruling, not
an accident of arithmetic: a mountain build hauls more stone and keeps a crew longer.

**So it is priced at placement.** Every reader of a build's cost — the affordability gate, the
Build door's capex preview and the rival scorer — prices `cost × site multiplier`, never the
authored cost alone. A commitment gate that priced less than the build will draw admits a build
the nation or the market cannot finish — a 35-steel base on a market holding 36.5 steel, at a site
that draws 43. Owner: BL-1066 (the player cannot build).

### Construction materials are per-named-building, not per-type (BL-590, 2026-08-24)

**Ruling (Ben, 2026-08-23): materials vary per named building.** `resource_build_cost`
(`building_economics`) still names the DEFAULT for a `building_type` — before this item every
building in the game, ancient or industrial, was made of `steel` and nothing else, the same
anachronism the launchpad's era tag (BL-433) exists to fix for the launchpad specifically.

**The override.** `recipe_registry::resource_build_cost_for(type, target, recipe)` is the single
lookup every material-cost call site now goes through — the Build door's capex preview, the
management view's rate, the real per-tick draw (`construction.cpp`, `economy_system.cpp`) — so a
preview can never disagree with what the tick actually charges, the same argument BL-436 makes
about richness. `extraction_site` is keyed by its `target_resource`; `processing_facility` by its
recipe. No `building_type` is needed in either key: only extraction carries a target and only
processing carries a recipe, so the dispatch is unambiguous. Authored in `economy.lua` as an
optional `material_overrides` table nested beside the type's own `resource_costs` — absent means
the type default, so nothing that does not opt in changes.

**First-cut coverage: the whole ancient roster, nothing else.** Five extraction targets (`stone`,
`timber`, `sand`, `clay`, `peat`) and all thirteen ancient processing recipes get a
timber-and-stone basket instead of steel; every industrial and space-sourced entry is untouched —
an industrial mine or smelter genuinely does need steel reinforcement, and the anachronism this
item fixes is specifically the ancient arc's. The Smithy's two recipes (`steel_from_blooms`,
`ordnance_from_blooms`) share the same basket, since `recipes.lua`'s own comment names them as the
same physical building. See `scripts/economy.lua`'s `buildings.extraction_site.material_overrides`
/ `buildings.processing_facility.material_overrides` for the authored table.

**A second sink for the shallow goods**, beyond flavour: timber, stone, clay and the BL-585
goods now cost something to a nation that is *building*, not only something a recipe consumes — the
demand that makes an early quarry worth owning even before its output has a processor waiting.

**A watch this item does NOT resolve**, recorded rather than silently assumed:
`corp_ai.cpp`'s build-candidate scoring prices only the flat `build_cost` (`ex.build_cost` /
`pe.build_cost`), never `resource_build_cost` — a pre-existing simplification, unchanged by this
item, that predates the override. A rival can therefore still propose a candidate whose *materials*
it cannot actually reach even though its *cash* is sufficient; `construct_building`'s own
affordability gate refuses it cleanly (no mutation), so this is a missed opportunity for the
scorer, not a correctness bug. Widening the scorer's estimate is real planner scope, not part of
"materials vary per building" — a decision recorded here rather than a gap papered over.

Guard: `tools/verify/construction_harness.cpp`'s R9 asserts the lookup directly — an overridden
target/recipe reads its override, an unoverridden one falls back to the type default, and a
non-extraction/non-processing type (which carries neither a target nor a recipe in the sense
these overrides key on) ignores both maps regardless of what happens to be passed.

## The ancient chain

The ancient arc's production chains, authored in `scripts/recipes.lua` with `era = "ancient"`
(BL-429, ancient chain). **No `resource_type` values belong to it alone.** Every input is a raw
with authored deposits and extraction rules — `stone`, `timber`, `sand`, `clay`, `peat` — and
every one of them is priced and consumed, per the admission rule.

| Recipe | Inputs → output | Depth |
|---|---|---|
| Charcoal Burner | 1.5 timber → 1 charcoal | 1 |
| Peat Kiln | 2 peat → 1 charcoal | 1 |
| Coking Kiln | 0.8 timber + 0.05 iron blooms → 1 charcoal | 3\* |
| Bloomery | 2 iron ore + 1 charcoal → 1 iron blooms | 2 |
| Bloomery Furnace | 2 iron ore + 1.5 timber → 1 steel | 1 |
| Smithy | 0.4 iron blooms + 0.2 charcoal → 1 steel | 3 |
| Smithy | 2 iron blooms + 1 charcoal → 1 **ordnance** | 3 |
| Potter & Weaver | 2 clay + 1 timber → 1 trade goods | 1 |
| Glassworks | 2 sand → 1 trade goods | 1 |
| Miller | 2 agricultural produce + 1 stone → 1 food rations | 1 |
| Potter's Kiln | 2 clay → 1 ceramics | 1 |
| Stonemason | 2 stone → 1 dressed stone | 1 |
| Sawmill | 2 timber → 1 planks | 1 |
| Toolmaker | 1.5 iron blooms + 1 planks → 1 tools | 3 |
| Tannery | 2 hides → 1 leather | 1 |
| Weaver | 2 fibre → 1 cloth | 1 |
| Shipwright | 1.5 planks + 1 cloth → 1 rigging | 2 |

\* The Coking Kiln's own required depth, not `charcoal`'s overall depth — the Burner keeps that at
1, since chain depth is a **min across recipes** (§ Chain depth below). The Kiln is BL-587's
upgrade of the Charcoal Burner: unreachable until a nation has already smelted blooms, cheaper by the guard's
reference prices once it is. See § Upgrades are buildings.

**Rows five through eight are BL-585/BL-586's first slice of the wide ancient roster** (2026-08-24)
— named buildings on existing raws, no new deposit or extraction target. The Toolmaker is that
slice's deepest chain, needing both a smelted good and a milled one at once (required depth 2 from
`max(depth(blooms)=2, depth(planks)=1)`, so `depth(tools) = 3`), tied with the existing ceiling
rather than past it.

**The last three rows are BL-586's second slice** (2026-08-24), authoring the chains slice 1
deliberately deferred: `hides` (endemic — lat/sector-restricted, richness-scored, like the four
endemic goods above, not the plain cover-based ambient mechanic `fibre` uses) and `fibre` (the
ordinary case, grown by the same cover-based ambient/biotic mechanic `agricultural_produce`
uses) are both new extractable raws (`placement_rules::k_extractable`), with real tile-generation
deposits. The Shipwright is the roster's first chain to clear depth 2 (`max(depth(planks)=1,
depth(cloth)=1) + 1 = 2`) — past the flat depth-1 ceiling every other named building outside the
Toolmaker sits at, and the design's own "every chain should reach depth 2 or better" bar. `rigging`
is the roster's chosen name for the design table's "terminal trade good": ropework, cordage and
tackle — a genuine ancient-craft good a shipyard plausibly makes — in the same generic-material-
noun register as `ceramics`/`dressed_stone`/`tools`.

**The Smithy's ordnance recipe is the ancient arc's route to `ordnance`** (BL-460, ancient
ordnance). It is the Ordnance Works' ancient method, not a switch of the Steel Mill's Smithy:
under one building per product a building that makes steel never turns to ordnance (§ One
building per product). The two Smithy methods share a name and a basket's raws, and stand as two
buildings. Unit upkeep draws ordnance every tick in either arc, so the ancient roster (§ The era
band) carries a route to it. See § Machine Works, Alloy Works, Ordnance Works above and
`RESOURCES.md` § The two terminal goods.

**The load-bearing authoring is the tag on the coal-fired `steel` recipe, not the additions.**
That recipe is `industrial`, so the ancient arc reaches steel only through timber → charcoal →
blooms → steel. Were the shallow route available (coal is a raw), min-across-recipes would
correctly collapse steel back to depth 1 — the chain would exist and mean nothing. Ancient max
depth is **3** on exactly that tag.

Food is deliberately **not** gated behind an industry: the Miller is depth 1, because an ancient
start that cannot feed itself until it has built a smelting chain is not a start.

**A trap, and how it is closed.** A call site that defaults an unconfigured processing facility
to a named recipe such as `recipe_id("steel")` still *resolves* in an ancient campaign — the
storage path is band-independent by design — so it would silently seed processors with an
industrial recipe, and nothing would refuse it, since the era gates browsing and placement rather
than execution. Every such site calls `recipe_registry::default_recipe_id()`, which returns the
first recipe the current band allows. **Ask for a sensible default; do not name a recipe and
hope.**

The extraction/processing buildings that would give these chains named identities (quarry,
woodcutter, kiln, smithy) with their own placement rules and glyphs are design vocabulary on the
generic types, as for the industrial roster.

---

## Chain depth — the growth track

**The growth spine is chain depth** (Ben's ruling, chosen over building tiers, the ancient tech
ladder and settlement scale; BL-428, chain depth). How far down the production graph a nation can
reach is what gates its next building, so progress is a *consequence of the economy it has built*
rather than a parallel unlock system laid over it. The decisive argument: every alternative is a
second system that must be kept in agreement with the economy, and depth is read off the recipe
graph that has to exist anyway.

Depth is **computed, never authored** (`recipe_registry::depth_of`):

```
depth(raw)  = 0                       -- a good no allowed recipe produces
depth(good) = min over producing recipes of ( 1 + max over that recipe's inputs of depth(input) )
```

The two composition rules differ deliberately. **Max within a recipe**: you cannot run it until your
deepest input exists, so its difficulty is its hardest input. **Min across recipes**: if two routes
make the same good, you have reached it as soon as the *easier* route is open. That asymmetry is
what makes alternate production methods (below) compose with the ladder — it is settled here
rather than discovered there.

Depth is computed over the **era-allowed** recipes only: a route the campaign's band masks out
does not exist for that campaign, so it must not shorten anything. Masking can only ever *raise*
depth or make a good unreachable, never lower it.

**`-1` means unreachable** — no sequence of allowed recipes bottoms out in raws. That covers a cycle
and an orphaned input with one code, because from the player's side they are the same fact: you
cannot get there. Implemented as a bounded fixed point rather than a graph walk, so it terminates by
construction, needs no recursion, and does not depend on traversal or container order — an
unordered container must never decide a number the economy reads.

Measured on the authored recipes: **industrial max depth 4, ancient max depth 3**.

### What depth does not do — it is a readout, not a gate

Depth is a **measurement of the economy a nation has built**, and it is only that. It does not gate
a building, a recipe, or a retool, and no seam refuses anything on it.

**Tech is the only lock on a method** (Ben, 2026-08-29): *"most direct unlocks should be a
consequence of research, not just economy... allow both corporations and companies to build any
building, or use any method surfaced with current tech."* A nation may place any building (on its
own ground) and run any recipe its **tech** permits, whatever it has or has not produced before.

The reasoning is that a second progression axis has to earn its keep against the one already there.
Research is the axis the design wants unlocks to hang from, and depth-as-a-gate duplicated it from
the other side — the economy re-deriving a lock the tech tree is meant to own. Depth as a *number*
costs nothing and says something true, so it stays; depth as a *refusal* was the part that had to go.

What survives, and where it is still read:

- **`recipe_registry::depth_of`** — the computed depth of every good (above). Still the roster's
  layering measure, and a load-bearing **dominance axis** in `chain_depth.cpp`'s R2 row, which asks
  whether one production method strictly dominates an interchangeable sibling.
- **`recipe_registry::recipe_required_depth`** — a recipe's deepest input's depth. Derived in the
  same fixed point as `depth_of`, so the two cannot drift.
- **`corp_reached_depth`** over **`corporation_component::produced_ever`** — the deepest good an owner
  has ever made, set by `run_extraction` / `run_processing` at the moment a good is actually
  produced. Produced-once-ever and never cleared.

`produced_ever` is **written and never read** by the simulation. It is retained because it is pinned
by the flat-binary save format (`world_save.cpp`, field order for `world_save_version` 16): dropping
the field would invalidate every existing save. Both the field and `mark_produced` carry an explicit
note saying so, because a write with no read is otherwise indistinguishable from a defect.

Guard: `tools/verify/chain_depth.cpp` — D1–D6 for the metric, G1 and G4 for required depth, G5 for
the tick-0 opening. Measured on the authored recipes, the ancient ladder reaches **depth 3**.

**`tech_locked` reaches a recipe as well as a building type** (BL-588). `unlock_recipe` is a node
effect arm beside the structure unlock: a node names a `recipe::name`, and
`recipe_unlocked(w, reg, corp, recipe_id)` (`src/world/nation_tech.hpp`) resolves the id to that
name and asks whether the owning nation holds the node at `construct_building` (returning the
SAME `construction_result::tech_locked` the structure-level check already used). The build door is
the one door: no building changes its method (§ No building changes its method), so there is no
retool to bypass it. **`tech_locked` is the only recipe-level lock**; the era band decides which roster a
campaign sees, and within that roster tech decides what a nation may run.
A recipe no node unlocks is open to every nation. The Toolmaker (BL-586), the Bessemer Converter
(BL-587) and `refined_copper` (BL-589) are open to every nation from the start — NR-1022 (old gates
open, Ben, 2026-10-10).

**The Build door filters a tech-locked recipe out, the same way it does an era-locked one**
(BL-593, 2026-08-24). The door's candidate filter (`selection_panel.cpp`) carries two clauses —
`building_available` for era and `recipe_unlocked` for tech — both resting on the same argument,
stated in the code's own comment: *"the door not showing what the gate would refuse."* Filtered was the ruled choice over
shown-and-locked (Ben, 2026-08-24, same elicitation form as the opening ruling) — the alternative
would have needed a new lock-reason string and a UI affordance the door doesn't have yet; the
existing precedent already answers the question the same way. The clause removes a recipe only
where a node unlocks it and the nation does not hold that node.

**Depth has no player-facing readout.** It is an internal measure of the recipe graph and of what
a nation has produced; no surface displays a reached-depth number, and none needs to, because the
number no longer decides anything the player can act on. A nation is told what it may build by
the Build door's own contents, which is filtered by era and tech alone.

---

## The start gate — what a fresh nation actually sees (BL-589, 2026-08-24)

Ben's steer authoring Sprint 17: *"most building types, and most recipes are not buildable on
game start."* The opposite is now the design (Ben, 2026-08-29): a nation may run **any method its
tech permits**, so the start gate is a **tech** question and nothing else.

A fresh ancient nation — holding no node, no buildings, no treasury — sees the ancient
band's processing recipes open on tick one:

| Buildings | Open at tick 0 | Why |
|---|---|---|
| Charcoal Works | Charcoal Burner, Peat Kiln, Coking Kiln | The Burner and the Peat Kiln are variants (disjoint raws — R2's supply-route class). The Coking Kiln is the Burner's upgrade; it is open, and what limits it is whether its reagent can be bought, not a lock. |
| Food Processor | Food Rations, Miller | The any-band/ancient variant pair, both open. |
| Trade Goods Workshop, Tannery, Weaver | Potter & Weaver, Glassworks, Tannery, Weaver | An early nation may sell trade goods without earning anything first. |
| Potter's Kiln, Stonemason, Sawmill | Potter's Kiln, Stonemason, Sawmill | BL-586's slice-1 buildings — foundational, not earned content. |
| Steel Mill, Bloomery, Ordnance Works | Bloomery Furnace (ore + timber → steel, the band's depth-one route) and its Smithy upgrade, the Bloomery, and the Ordnance Works' Smithy | Open. The Furnace needs only raws; the bloom chain is limited by charcoal supply and by whether blooms find a buyer — a market fact, not a refusal. |
| Shipwright | Shipwright | Open, and shut in practice by its own inputs: it draws `planks` and `cloth`, and the shipped ancient world produces no planks. |
| Toolmaker | Toolmaker | Open to every nation from the start — NR-1022 (old gates open). |

**No ancient recipe is closed at tick 0 by tech.** That is the whole shape of the start gate.
`refined_copper` is absent from the ancient band entirely — it carries an `industrial` era tag, so
the band never lists it.


**An open method is not a viable one, and the difference matters.** Most of what opened is limited
by supply rather than permission: the Shipwright needs planks nothing makes, and the Bloomery's
output has no measured buyer. The design's position is that an economy should say *no buyer* or
*no input* — prices a player can read and act on — rather than *not permitted*.

Guard: `tools/verify/chain_depth.cpp`'s **G5** row asserts this opening exactly — every recipe
matches its stated open/closed state, and the one closure genuinely resolves (not a permanent
orphan) once its own authored predicate is met.

---

## The era band — which roster a campaign sees

Every authored building type and recipe carries an optional **era band**: `any` (the default,
shared by both arcs), `ancient`, or `industrial` (BL-433, era band). Authored as `era = "..."` in
`scripts/economy.lua` and `scripts/recipes.lua`; an unknown string is a **load-time error**, not a
silent fallback, because a typo would quietly re-admit a space-era entry to the ancient roster.

**The campaign's band is `industrial` for every nation (Ben, 2026-10-10, overturning NR-929's band
per nation):** every nation is playable and starts at the same tech level, so no nation's buildings are
held to the ancient roster. The band is fixed — not derived from the history, not from the epoch —
and reads the same on a new game (`app::load_economy`) and on a loaded save (`load_game_from`). The
Launchpad, the petroleum and propellant chains and the spacecraft chain are open to every nation,
gated only by tech and placement. `ERAS.md` § Where the ladder starts owns the rule. Epoch 0
is retired (NR-920).

**The band masks; it never removes.** A recipe's id is its index in the authored list and that id
is *stored* in `building_component.recipe`, so a filter that compacted the list would silently
repoint every building whose recipe sat after a filtered one. The registry therefore keeps two
paths, and the distinction matters to anyone adding a caller:

| Path | Functions | Behaviour |
|---|---|---|
| **Storage** | `get_recipe(id)`, `recipe_id(name)` | Absolute and band-independent. A stored id means the same recipe in every band. |
| **Browse** | `recipe_count(bt)`, `recipe_at(bt, i)` | Era-masked. Walking `[0, recipe_count)` walks *this campaign's* recipes. |

Every caller of the browse path means "the recipes available to me". `construct_building` is the
authoritative gate (refusing with `construction_result::era_locked`, distinct from `tech_locked`
because no research reaches it), and the Selection panel's build door filters on
`building_available` so the door does not offer what the gate would refuse. Guard:
`tools/verify/era_roster.cpp`.

The band is **not** ERAS.md's Era 1 / Era 2 — that axis is per-nation progression *within* the
industrial arc, gated on space access. The untagged (`any`) processing recipes shared by both
arcs are `food_rations` and `refined_copper`; everything else is banded.

---

## One building per product (Ben, 2026-11-11)

**Every processing product has its own building.** A Steel Mill makes steel, a Refined Copper works
makes refined copper; a building's type names what it makes, and its marker on the map says so. A
**method** is a way the one building makes its one product, never a way to make a different one, so
no method can ever make a building produce something else. Arms Works splits the same way: one
building per kit good. *Why:* a building that could switch to another product hid what was built
where, and the method control had no clear place on the building's own card.

**A method is a building (Ben, 2026-12-17).** *"Let's make variants different buildings"*, and
*"upgrades generally should require building a new (more expensive) building, which is discounted
if the previous level is present on the tile."* Each method of a product is a building of its own,
chosen when it is built, with its own row in the build list. **No building changes its method.**
A variant is built beside its root at the root's price; an upgrade is built over the tier below
(§ Upgrades are buildings). This overturns the 2026-11-11 rule that an upgrade is paid in place.

**A tile may hold several products; a stack holds one method.** Buildings of one method on one tile
are a stack. A Steel Mill and a Bessemer Converter on one tile are two stacks. Different buildings
share a tile under the non-extraction cap.

**The card names the method; it changes nothing.** The Selection element and the Construction
ledger say which method a building runs, its goods on hover (§ The method line).

A save from before the split is refused with a clear message, not migrated.

### What a product building is

Every processing building is the one generic `processing_facility`; what it **is** is the product
its recipes make. `recipe::group` (`scripts/recipes.lua`) names that product, and the research
scope `group:Steel Mill` reads it. Each method's building is named
(`recipe_registry::building_name`) by the method's authored name ("Bessemer Converter"), and a
product's unnamed plain method by the product ("Steel Mill"). That name is the Build door's row,
the card's title and the Buildings view's group; the stack key is the method. The recipe
loader refuses a building whose methods make two different goods. A new product is a new building
name, never a new `building_type` value: the type axis already says *processing*, and the product is
the one fact that distinguishes one processor from another.

### The product buildings

| Building | Product | Methods (recipe, band) |
|---|---|---|
| Steel Mill | steel | **Industrial:** Smelter `steel` (root); `steel_from_iron_nickel` and In-Situ Smelter `steel_from_regolith` (variants); Bessemer Converter `steel_bessemer` (upgrade of the Smelter), then the Computerised Mill and the AI-Run Mill, each an upgrade of the one before: one path (Ben, 2026-12-28). **Ancient:** Bloomery Furnace `steel_bloomery` (root); Smithy `steel_from_blooms` (upgrade of the Bloomery Furnace). |
| Copper Refinery | refined copper | `refined_copper` |
| Bloomery | iron blooms | `iron_blooms` (ancient) |
| Toolmaker | tools | `toolmaker` (ancient) |
| Fuel Refinery | refined fuel | `refined_fuel` |
| Propellant Plant | propellant | `propellant_atmospheric` (atmosphere) and `propellant_electrolysis` (airless; the Electrolysis Plant) — a precondition pair, never a choice: each body's air allows exactly one (§ Propellant Plant). |
| Silicon Works | silicon | `silicon` |
| Rare Earth Refinery | REE alloy | `ree_alloy` |
| Computer Works | computers | Contact-Grade `computers_contact_grade` (root); `computers` (upgrade: the silicon, copper and REE chain is the deeper route); Crystal-Wafer and the Applied AI method (upgrades, § Era goods' buildings and methods). |
| Battery Works, Solar Panel Works, Data Centre, Superconductor Works, Helium-3 Plant, Nanotube Works, Quantum Foundry, Fusion Cell Works, Antimatter Works | the era goods | § Era goods' buildings and methods |
| Machine Works | machinery | `machinery` |
| Engine Works | engines | `engines` |
| Automobile Works | automobiles | `automobiles` |
| Alloy Works | alloys | `alloys` |
| Ordnance Works | ordnance | `ordnance` (industrial); Smithy `ordnance_from_blooms` (ancient). The two never share a band. |
| Spacecraft Assembly Plant | spacecraft components | `spacecraft_components` (root); Heavy Assembly `spacecraft_components_heavy` (variant: machinery and steel against alloys and computers, both at required depth 2); Nanocomposite Assembly `spacecraft_components_nano` (variant opened by research, § Era goods' buildings and methods). |
| Rocket Works | rockets | `rockets`, opened by Rocketry (§ Rocket Works) |
| Water Treatment Plant | clean water | `clean_water` |
| Consumer Goods Factory | consumer goods | `consumer_goods` |
| Pharmaceutical Lab | medical supplies | `medical_supplies` |
| Food Processor | food rations | `food_rations` (any band, root); Miller `food_rations_milled` (ancient, variant). |
| Hydroponics Bay | agricultural produce | `hydroponics_bay` |
| Charcoal Works | charcoal | Charcoal Burner `charcoal` (root); Peat Kiln `peat_charcoal` (variant); Coking Kiln `charcoal_from_kiln` (upgrade of the Burner). |
| Trade Goods Workshop | trade goods | Potter & Weaver `trade_goods` (root); Glassworks `glass` (variant). |
| Potter's Kiln, Stonemason, Sawmill, Tannery, Weaver, Shipwright | ceramics, dressed stone, planks, leather, cloth, rigging | one ancient method each |
| Power Plant | power | Oil-Fired `oil_power_plant` (root); Coal-Fired `coal_power_plant` and Wind Turbine `wind_turbine` (variants; the turbine is opened by research); Solar Array, Storage Solar Array and Fusion Reactor (upgrades opened by research, § Era goods' buildings and methods). |
| Small Arms Works, Armoured Vehicle Works, Artillery Works, Guided Weapons Works, Drone Works, Airframe Works, Hull Works | the seven kit goods | one method each |
| Construction | — | five retired slots (§ Construction as a rate); nothing browses them |

### Upgrades are buildings (Ben, 2026-12-17)

Each method of a building that a nation could run beside another — their bands overlap and their
airs do not exclude each other — is tagged in `scripts/recipes.lua`: `variant_of = "<method>"` or
`upgrade_of = "<method>"`. At most one method of such a pair is the untagged **root**, and the loader
refuses two untagged methods of one building that could stand side by side. The test the tags
follow is mechanical (`tools/verify/chain_depth.cpp`): an upgrade's required chain depth is greater than
its base's, **or it draws all its base draws and one good more, for more of the product** (Ben, 2026-12-28).
Variants share a required depth and draw other raws. The second half is what lets a CNC Machine Shop take a
Machine Works' place on a full tile: *"If a building is an upgrade, we should allow it to be built even when
our buildings are at max capacity."*

- **A tier.** A product's root and its variants are its first tier. Each upgrade is one tier above
  the method it names (`recipe_registry::building_tier`).
- **A variant** is a building of its own on the root's tier, built at the root's price. It trades
  nothing in, and nothing trades it in but an upgrade.
- **An upgrade costs 1.5× the tier below** (`economy.recipe_switch.upgrade_build_mult`), credits
  and materials alike, so a third-tier building costs 2.25× its root.
- **Built over the tier below, it trades that building in.** Where the builder's own building of
  the tier below — the method the upgrade names, or a variant of it — stands on the tile, the
  upgrade's site takes the oldest one. The trade-in's full cost comes off: a third of the upgrade's
  bill is left to pay (Steel Mill to Bessemer Converter: about 728 cr on bare ground, about 243 cr
  over a Smelter). Built where none stands, it pays in full and takes a slot of its own.
- **The old building works until the new one is built.** It runs, earns and draws through the
  site's whole span, and in the quarter the new one opens it makes its days before that one. Once
  that quarter is produced the old building goes: its workforce dial and its shelf stock pass to
  the new one. A trade-in site takes no room, so a full tile can still upgrade.
- **One building at a time.** Each upgrade replaces one building, and the tile's one-site rule still
  holds: a stack of three upgrades one by one.
- **A cancelled upgrade keeps the old building.** Its credits are refunded as any cancelled site's.
- **An extraction method is a tier too.** Tooled and Mechanised are each an upgrade of Hand, built
  over a hand-dug mine on the same deposit (§ Extraction methods).

The rivals build the same upgrades at the same price, under the same trade-in
(`../ai/AI_OPPONENT.md` § 11, Ben 2026-12-17).

### Era goods' buildings and methods (Ben, 2026-12-12)

The goods each age unlocks (`RESOURCES.md` § Era goods) are made in new product buildings, and a
later technology **spreads** them by opening authored methods on many existing buildings at once
(Ben, 2026-12-12: *"authored production methods, bulk unlocked with tech"*). Each such method is an
**upgrade** of the building's deepest method so far: it adds the era good as an input and makes
more of the product per batch, so it earns more at base prices. Like every upgrade it is paid in
place and one way. A method that adds the era good to its base's own inputs upgrades that base, however shallow the good;
one that swaps its base's inputs for others is a variant unless it is deeper (§ Upgrades are buildings). A good made off-recipe — orbital crystals grow in a station — reads as a raw to
that test.

**How a method is opened.** A node of either tree opens a method by `unlock_recipe`, as Wind Power
opens the Wind Turbine. One node may name many recipes, which is how one node spreads a good across
many buildings.
Every research-opened method is `research_opened`, so generation never places one. Quantities
below are first cuts, set so each later method clears the margin anchor; the anchor check decides.

**New product buildings.**

| Building | Method (recipe) | Inputs → output | Opened by |
|---|---|---|---|
| Computer Works | Contact-Grade `computers_contact_grade` (root) | PGM ×0.5 → computers | open |
| | `computers` (upgrade) | silicon + refined copper + REE alloy ×0.5 → computers | open |
| | Crystal-Wafer `computers_crystal_wafer` (upgrade of `computers_contact_grade`) | orbital crystals ×0.25 + silicon ×0.5 + refined copper + REE alloy ×0.5 → computers ×2 | Industrial Robotics, the node that fits the Microgravity factory growing the crystals |
| Battery Works | Lead-Acid `batteries` (root) | refined copper ×0.5 + steel ×0.5 → batteries | open |
| | Lithium-Ion `batteries_lithium` (variant) | REE alloy ×0.5 + refined copper ×0.5 + refined fuel ×0.25 → batteries ×2.5 | Energy Security |
| | Solid-State `batteries_solid_state` (upgrade of Lithium-Ion) | nanomaterials ×0.1 + REE alloy ×0.5 + refined copper ×0.5 → batteries ×5 | Solid-State Electrolytes |
| Solar Panel Works | `solar_panels` | silicon ×2 + refined copper ×0.5 → solar panels | Wind Power |
| Data Centre | `intelligence` (root) | computers ×0.25 → intelligence; draws grid power as every processor does | Data Centres |
| | Quantum Data Centre `intelligence_quantum` (upgrade) | quantum processors ×0.05 + computers ×0.1 → intelligence ×3 | Quantum Computing |
| Superconductor Works | `superconductors` | REE alloy + PGM ×0.25 → superconductors | Superconductors |
| Helium-3 Plant | `helium_3` | regolith ×20 → helium-3, steel ×0.5 as a by-product | Regolith Volatiles |
| Nanotube Works | `nanomaterials` | refined fuel + iron-nickel ore ×0.5 (catalyst) → nanomaterials | Carbon Nanotubes |
| Quantum Foundry | `quantum_processors` | orbital crystals + superconductors ×0.5 + computers ×0.5 → quantum processors | Quantum Computing |
| Fusion Cell Works | `fusion_cells` | helium-3 ×0.5 + superconductors ×0.5 → fusion cells | Helium-3 Fusion |
| Antimatter Works | `antimatter` (placeholder) | fusion cells ×4 → antimatter ×0.05 | `antimatter_containment`, an Era 4 key no tree carries |

**Methods opened on existing buildings.** Each is an upgrade where it adds a good to its base's own inputs or draws a deeper one, and a variant where it swaps them at the same depth (`chain_depth` R8).

| Building | Method (recipe, the method it is built on) | Adds | Output | Opened by |
|---|---|---|---|---|
| Consumer Goods Factory | Appliance Line `consumer_goods_appliances` (`consumer_goods`) | batteries ×0.25, food rations to ×0.75 | ×1.1 | open — lead-acid's narrow use; no more, so it never undercuts the root route that prices consumer goods |
| Power Plant | Solar Array `solar_array` (`wind_turbine`) | solar panels ×0.05 + batteries ×0.1, no fuel | power ×3 | Wind Power |
| Power Plant | Storage Solar Array `solar_array_storage` (`wind_turbine`) | solar panels ×0.05 + batteries ×0.3 | power ×6 | Solid-State Electrolytes |
| Power Plant | Fusion Reactor `fusion_reactor` (`coal_power_plant`) | fusion cells ×0.05, no fuel chain | power ×12 | Helium-3 Fusion |
| Drone Works | Battery-Electric Drones `drones_battery_electric` (`drones`) | batteries ×1, alloys ×0.5 | drones ×3 | Energy Security |
| Spacecraft Assembly Plant | Nanocomposite Assembly `spacecraft_components_nano` (variant of `spacecraft_components`) | nanomaterials ×0.5, alloys ×1, computers ×2 | components ×3 | Carbon Nanotubes |
| **The Internet** (Packet Networks) | | **computers** | | |
| Steel Mill | Computerised Mill `steel_computerised` (`steel_bessemer`) | computers ×0.02 | ×1.25 | Packet Networks |
| Fuel Refinery | Process-Controlled Refinery `refined_fuel_process_control` (`refined_fuel`) | computers ×0.03 | ×1.25 | Packet Networks |
| Machine Works | CNC Machine Shop `machinery_cnc` (`machinery`) | computers ×0.1 | ×1.3 | Packet Networks |
| Alloy Works | Computer-Aided Alloying `alloys_computer_aided` (`alloys`) | computers ×0.1 | ×1.3 | Packet Networks |
| Consumer Goods Factory | Consumer Computers Line `consumer_goods_computers` (`consumer_goods_appliances`) | computers ×0.15 | ×1.5 | Packet Networks |
| Pharmaceutical Lab | Computational Pharmacy `medical_supplies_computational` (`medical_supplies`) | computers ×0.02 | ×1.3 | Packet Networks |
| **Applied AI** | | **intelligence** | | |
| Fuel Refinery, Machine Works, Alloy Works | `<product>_ai` (the building's Internet method) | intelligence ×0.1 | ×1.3 over its base | Applied AI |
| Steel Mill | `steel_ai` (`steel_computerised`) | intelligence ×0.1 | ×1.3 over the Computerised Mill | Applied AI |
| Consumer Goods Factory, Pharmaceutical Lab | `<product>_ai` (the Internet method) | intelligence ×0.1 | ×1.3 over its base | Applied AI |
| Silicon Works, Copper Refinery, Rare Earth Refinery, Water Treatment Plant, Computer Works | `<product>_ai` (the building's deepest open method) | intelligence ×0.1 | ×1.3 over its base | Applied AI |
| Food Processor, Ordnance Works, Spacecraft Assembly Plant | `<product>_ai` (the building's deepest open method) | intelligence ×0.1 | ×1.3 over its base | Applied AI |
| Battery Works | `batteries_ai` (Lithium-Ion) | intelligence ×0.1 | ×1.3 over its base | Applied AI |

**An Applied AI method needs a Data Centre on its own market.** Intelligence is a grid good: never
cargo, network-gated, its store capped (`RESOURCES.md` § Era goods). A building whose market has no
intelligence on its shelf runs that method short, as on any input.

**The Microgravity factory is a station module, not a recipe.** It grows orbital crystals from
silicon (`SPACE_ASSETS.md` § Space stations). `chain_depth` names it as the crystals' producer.

### One method per stack

A processing stack is every building of one method on one tile (`product_stack_members`, ascending
id, every stage counted as the placement caps count it):

- **Building a method joins its stack.** The build door seats a new building on the method its row
  names; a tile may stand a Steel Mill stack and a Bessemer Converter stack side by side.
- **Generation never leaves a mixed product.** Its chain walks refuse a method that would stand a
  second building of one product beside another method's (`chain_recipe_tier`), and after the fold
  `unify_product_stack_methods` sets any member a pass wrote outside both to its stack's oldest
  member's method.

### The method line

The building's card, and its levers in the Construction ledger, **name** the method the building
runs; its hover is the method's goods in and out (`../ui/TOOLTIP.md` § The method card). Nothing
offers a step: a better method is a row of its own in the build list, its hover saying what it
trades in.

## No building changes its method (Ben, 2026-12-17)

**The way to a different method is to build it.** A works' upgrade or a deeper mine is built over the
tier below (§ Upgrades are buildings); a variant is built beside. `corp_command`'s `set_recipe` verb
remains only to refuse a method change whole, mutating nothing, so a wire order naming it is
refused rather than unknown. The retool cost, its cooldown and `try_switch_recipe` are retired.

**Another building is dismantle and rebuild.** Ben's ruling of 2026-08-16 stands: *"the only way to
access a different building type is fully dismantling the building, then using the tile selector to
reselect and build a new building."*

**No reflex rescue.** A rival's building whose output has floored is no longer switched to a variant
for free; it idles by its loss streak (the BL-079 reflex in `economy_system.cpp`), and the rival
may build the better method in its place.

**The no-dominance guard.** `tools/verify/chain_depth.cpp`'s `R2` buckets every same-output sibling
pair as a **supply route** (disjoint raws — which one a nation runs is decided by deposit access,
not price), a named **precondition pair** (the propellant routes' air), or an **interchangeable
method**, and compares only the third, on input-basket cost under two reference-price snapshots
(`fuel_cheap`, `fuel_dear`) against the chain depth of its deepest input. A pair dominated on both
axes under both snapshots is dead content.

BL-587 authored the roster's first two interchangeable methods, both trading the depth axis — a
deeper route that needs a good not yet reached, for a cheaper basket once it is. Both are
**upgrades** under the 2026-11-11 tags:

| Building | Base method | Upgrade (needs) |
|---|---|---|
| Charcoal Works (ancient) | Charcoal Burner — `timber` only, required depth 0 | Coking Kiln — `timber` + a reagent quantity of `iron_blooms`, required depth 2 |
| Steel Mill (industrial) | Smelter — `iron_ore` + `coal`, required depth 0 | Bessemer Converter — `iron_ore` + `coal` + a reagent quantity of `machinery`, required depth 2 |

Neither is a free win: its reference cost is lower only because the guard's snapshot does not price
the reagent's own chain, and a market where the reagent is scarce can still make the base the
better-run method (Ben, 2026-08-23: *"it's not always clear that a more advanced method is better,
depending on which market it builds to"*).

**AI scoring.** `corp_ai.cpp` prices every method as the building it is: a build candidate per
method, ranked by its net over its tier's price. An upgrade over the rival's own building is a
candidate of its own: proposed by the building it would trade in, scored on the net it adds over
that building against the third of the bill left to pay, and asked the same glut, materials, supply
and power questions as any build (`../ai/AI_OPPONENT.md` § 11).

## Building levels (Ben, 2026-12-10 and 2026-12-11)

**A building has a numeric level, and a level is a building's worth of capacity that takes no
room.** A level-*L* building counts as **one** building against its tile's cap and its province's
ceiling, and works as *L* buildings. A level is distinct from a method step: a method changes how a
building makes its product, a level changes how much of it the building is.

* **What a level does.** Output, labour demand and upkeep each scale × *L*, exactly as *L*
  buildings would. An extraction site of level *L* draws its reserve × *L*, so a level cannot dodge
  depletion any more than a stack can.
* **What it costs, and higher levels cost more (Ben, 2026-12-11).** Level *L* → *L* + 1 costs the
  building's own build cost × (1 + 0.5 × *L*): the second level 1.5×, the third 2×, the fourth
  2.5×. It takes the building's own build time (§ What a building costs and earns, § Construction
  is measured in days). The rising premium is the price of room saved: a level beats a second
  building only where room is scarce.
* **It builds as a construction.** A level is queued as a construction on the building's tile and
  counts as that tile's one site under construction (§ One site under construction per tile). The
  building keeps running at its current level while the next one builds.
* **One building at a time (Ben, 2026-12-11).** A level belongs to one building, not to its stack,
  so members of one stack may stand at different levels; the method stays the stack's. A press on
  the stack's card levels its lowest-level member, ties to the lowest id, so the press is
  deterministic.
* **Research sets the cap (Ben, 2026-12-11).** Every building may reach level 2. Each held node
  carrying a `building_level_cap` effect raises the cap by one, for the holder's buildings. The cap
  refuses new levels only, never standing ones.
* **The save carries it.** `building_component.level`, one byte, defaulting to 1.

**Where the player meets it** (Ben, 2026-12-10). The Construction ledger lists a building's next
level beside its method. An alert names the player's buildings that can level. The building
list gains an **Upgradable** group between Idle and the rest. The building card carries an up-arrow
beside its method line, and each press queues one level.

Why: the province ceiling made room scarce on purpose, and a player with a full province had no
way to grow it but research and depots. A level is the third way, paid for in credits rather than
land, and gated by research so it opens as a nation advances.

---

## The prototype core

The hand-calibrated core the economy is tuned on:

- Extraction for the seven prototype resources (RESOURCES.md § Prototype subset) through the generic `extraction_site`.
- Processing for iron ore → steel, petroleum → refined fuel, and agricultural produce → food rations.
- Workforce scalar applied to both extraction and processing output.
- Output landing on the market's shelf each economy tick, sold to the market at the clearing price.
- Per-market supply/demand aggregation with live price resolution — `base × √(demand/supply)`, banded and EMA-smoothed (`src/world/market_clearing.cpp`; the full model is `docs/economy/MARKETS.md`).
- A running per-nation treasury: sales income less input purchases, maintenance, and wages (`docs/economy/FINANCE.md`).
- The economy panel making all of the above observable.

Introducing a named building type is an enum extension on `building_type`, not an authoring pass; the named vocabulary in this document is design intent carried by the generic types, their `target_resource`, and — for processing — the product building each recipe names (`recipe::group`, § What a product building is).
