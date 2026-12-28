# Project Io — Resources

> **Settles:** what a good is, and which production tier and value track it sits in · what
> put a deposit in the ground and how rare it is · which goods trade at all and what their
> base price is derived from · which roster an era band exposes · what admits a value to
> the roster in the first place.
> **Not here:** the recipe that consumes a good (PRODUCTION) · what a listed good actually
> fetches (MARKETS) · which ground carries which deposit (TILES).
> **Confused with:** PRODUCTION.md, MARKETS.md, TILES.md.

Resources are the goods that flow through the economy: extracted from tiles, refined by processing buildings, assembled into products, and bought and sold through markets. A tradeable resource has a base price derived from rarity; local supply and demand shift the market price each Tick (the clearing model is `docs/economy/MARKETS.md`; which resources carry a base price is § What trades below).

The roster is **40** values of `resource_type` (`src/world/components.hpp`), and every one of them is held to the **admission rule** (`docs/economy/PRODUCTION.md`): a value earns its place by being consumed by an authored recipe or contracted for by a named actor, and nothing else gets in. A base price is not a behaviour — a good that is priced but produced by nothing and consumed by nothing is an orphan, and `tools/verify/chain_depth.cpp`'s R1 row (no orphan resources) and R1b row (producer and consumer reachable in the *same* era band) hold the line.

---

## Resource categories

Resources fall into three **production tiers** and four **value tracks**. The tiers reflect the manufacturing chain; the tracks reflect the purpose of the good.

### Production tiers

| Tier | Description | Examples |
|------|-------------|---------|
| 1 — Raw materials | Extracted directly from tile deposits | Iron ore, petroleum, water |
| 2 — Refined goods | Produced by processing one or more raw inputs | Steel, refined fuel, food rations |
| 3 — Products | Manufactured from refined goods; highest value, widest price divergence | Computers, propellant, spacecraft components |

Price volatility and trade margins increase with tier. Raw materials are abundant and cheap on their source body; products are scarce and expensive wherever supply chains have not yet reached.

### Value tracks

| Track | Purpose | Examples |
|-------|---------|---------|
| Industrial | Inputs to production, trade, and military supply | Iron ore, steel, propellant |
| Ambient | Low-value surface materials; local construction inputs; foundation for every tile having at least one deposit | Stone, timber, sand, clay |
| Habitability | Goods consumed by population for welfare rather than production; indirect economic benefits via workforce efficiency and population growth | Clean water, consumer goods, medical supplies |
| **Mercantile** | **Endemic goods whose value comes from geography rather than utility** — they grow in one region and nowhere else, so their price is a function of distance from where they grow | Tobacco, spices, coffee, furs |

Ambient and habitability resources exist at the edges of the market. They are worth producing and trading, but rarely the primary profit driver. Their value is to ensure every tile is economically meaningful in some way and that population welfare has a supply chain behind it.

### Haul weight (Ben, 2026-12-06)

**Every good carries a haul weight**, the multiplier on its Logistic Point bill per unit moved
(`LOGISTICS.md` § Logistic Points, *The bill*). Bulk goods are heavy — ore, coal, stone and grain
pay the most per tile — and value-dense goods light, so hauling costs what it would in the world
and a high-volume extraction site feels its distance to market. Goods are rebalanced against it.

**The weights are calibrated (Ben, 2026-12-06, sprint 76 form):** set against `market_viability` and `haulage_measure` with
the cost model, and reported; Ben rules on the reading.

| Weight | Goods |
|---|---|
| 10 | rockets: a whole one, the weight it flies at (`TRADE.md` § Weight) |
| 1.0 | iron ore, coal, silica, copper ore, iron-nickel ore, regolith, water, stone, sand, clay, peat, timber |
| 0.8 | petroleum, agricultural produce, dressed stone |
| 0.6 | rare earth ore, fibre, charcoal, planks, clean water |
| 0.5 | steel, refined fuel, iron blooms, hides; any good not listed |
| 0.4 | food rations, propellant, refined copper, ceramics, ship hulls |
| 0.3 | tobacco, coffee, silicon, ordnance, armoured vehicles, artillery pieces, automobiles |
| 0.25 | machinery, engines |
| 0.2 | furs, trade goods, REE alloy, alloys, consumer goods, tools, rigging, leather, cloth |
| 0.15 | small arms, airframes |
| 0.1 | spices, computers, spacecraft components, medical supplies, guided weapons, drones |
| 0.05 | platinum-group metals |
| 0 | power (never cargo), construction capacity (retired) |

The table is mirrored in code at `src/world/lp_bill.cpp` (`k_haul_weight`), beside the bill's
loading, rate and port cut.

### Origin — what put it in the ground

The tiers and tracks above both group resources by **what they are for**. Neither answers the
question generation actually has to ask, which is **where a resource came from**: metals are the
lithosphere's and belong with the body, while coal, petroleum, peat, timber, crops, fibre and
hides are the biosphere's residue and belong with life. Every resource therefore carries an
**origin**, and it is one of exactly three:

| Origin | What it is | Examples |
|---|---|---|
| **Geological** | The lithosphere's. Seeded with the body itself, in the Body phase. | Iron ore, copper ore, silica, stone, sand, clay, water ice, regolith |
| **Biological** | The biosphere's residue — **fossil and living alike**. Placed by the Life phase. | Coal, petroleum, peat; timber, agricultural produce, fibre, tobacco, spices, coffee, furs, hides |
| **Manufactured** | Made by a recipe, never deposited. It has no origin in the ground at all, and asking for one is a category error rather than a missing entry. | Steel, refined fuel, machinery, computers, ordnance |

**Fossil and living are ONE origin, deliberately.** Coal and timber differ in *when* their life
existed, not in whether it did, and planetology already encodes that difference in which scalar
it gates on — a fossil resource keys off the biosphere's **peak**, a living one off its **current
stage**, which is exactly why a dead world keeps its coal and loses its forests. Splitting the
origin three ways would put that same distinction in a second place, and a second copy of a
distinction is a copy that drifts.

**The classification is total and enforced at compile time.** Every resource in the roster carries
an origin or the build fails, naming the resource — a runtime check would let an unclassified
resource ship and be discovered by its absence from the map. This is the single source of the
split: nothing re-derives it from an inline gate.

**What origin buys the generator.** The two phases are separate *destinations*, decided by the
table rather than by which line of the deposit pass happens to write them, so the Body phase's
output is free of biological deposits by construction rather than by inspection. The Life phase
writes through that seam: it derives the biosphere's residue from a body's own past
(`docs/generation/CONTINENTS.md` § The Lagrangian frame is what makes that past askable), placing
coal where the ancient swamps were and oil where the ancient seas were, while the living
resources stay where the forest stands now (`docs/generation/TILE_GENERATION.md` § The Life
phase).

### Deposit rarity & scarcity

Deposit authoring covers the full raw-material set, driven by a **per-resource rarity scalar** — a
**seeded decimal in `[0, 1]`** (0 = effectively absent / trace, 1 = near-universal ambient). The
design is BL-040 (full-set deposit authoring). Rules:

- **Raw-tier (Tier 1) resources only carry a rarity scalar.** Refined and product resources are
  *made, not mined* — they receive no tile deposits, so scarcity does not apply to them.
- The scalar **modulates deposit frequency and magnitude** on top of the terrain affinity: a low
  scalar (e.g. platinum-group metals ≈ rare) keeps deposits sparse and small even on affine
  terrain; a high scalar (ambient stone/sand) approaches the every-tile ambient floor.
- **The FOSSIL resources take the magnitude half only.** Coal and petroleum are placed by the
  Life phase from the palaeo record, and their presence is a consequence of a body's own history
  rather than a draw — so the scalar scales what a bearing tile carries and does not decide
  whether the tile bears at all. Ordering is preserved; frequency is a fact about the world.
- The scalar is **seeded**, so a campaign's exact distribution varies but the rarity *ordering*
  (rare goods rare, ambient goods abundant) is stable, matching each resource's base-price
  rarity in the Tier 1 tables.

**Implementation (`src/world/tile_generation.cpp`).** `build_rarity_profile()` builds the per-body
scalar field: the seven-resource prototype subset is pinned at `1.0` (the ambient-floor end — its
hand-calibrated authoring and the economy tuned on it stay bit-for-bit fixed), and the full-set
additions (silica, coal, iron-nickel ore, copper ore, rare-earth ore, platinum-group metals) carry
fixed base rarities ordered by base price plus a small seeded jitter that varies the campaign
without disturbing the ordering. The additions are drawn on an **independent rng stream** so they
cannot perturb the calibrated subset or the derived environment — preserving determinism. The
distribution is guarded by the `world_audit` headless harness (all additions authored; PGM
strictly rarer than copper). Metallic-only goods (iron-nickel, PGM) appear only where metallic
terrain exists — in Era 1 that is the asteroid belt, so they read as scarce until space access
opens.

---

## Tier 1 — Raw materials

Raw materials are extracted by buildings placed on tiles with matching deposits.

> **Which terrain axis a deposit follows.** Tiles carry three axes — `terrain_substrate` (what
> the ground is made of), `terrain_cover` (what sits on it, graded by `cover_density`) and
> `terrain_landform` (its shape). **Ore follows the substrate; timber and produce follow the
> cover.** Because the two are separate slots, a forested metallic mountain carries timber *and*
> ore, never one at the expense of the other. The "Terrain affinity" columns below name the axis
> they mean; `docs/economy/TILES.md` is the authority for the axes themselves (BL-519,
> substrate/cover split).

### Earth-sourced

Available in Era 1 and all subsequent eras. Found predominantly on habitable or rocky planets.

| Resource | Terrain affinity | Notes |
|----------|-----------------|-------|
| Iron ore | **Substrate**: barren, rocky, volcanic, metallic; also sedimentary under scrub (surface iron) | Most common structural mineral; the backbone of early industry. |
| Coal | **Substrate**: barren. Ore-field siting additionally wants low, wet, **vegetated** ground — a **cover** test (grass, forest or marsh; scrub is excluded, sparse woody cover is not the swamp that lays down a seam) | Carbon-rich energy source; consumed as fuel and reagent in smelting. |
| Petroleum | **Substrate**: barren (marine legacy — ore-field siting wants ground that sat low) | Liquid hydrocarbon; chemical feedstock and fuel precursor. |
| Silica | **Substrate**: barren, rocky | Silicon dioxide; raw input for semiconductor-grade silicon and bulk construction. |
| Copper ore | **Substrate**: rocky, volcanic | Primary conductive metal ore. |
| Rare earth ore | **Substrate**: volcanic, rocky | Suite of critical minerals used in computers and high-performance magnets. Low deposit concentration; high base price. |
| Agricultural produce | **Cover**: grass, forest or marsh — scaled by `cover_density` — on **substrate** sedimentary | Food crop output. Only viable on planets with substantial surface water and habitability above a settlement threshold. Three producers: the Farm (terrain deposit), the Hydroponics Bay (a processing_facility recipe, only where the Farm's deposit was NOT seeded), and the Fishing Wharf (an extraction_site gated on coastal adjacency instead of a deposit) — see `docs/economy/PRODUCTION.md` § Extraction / § Processing. |

### Space-sourced

Found predominantly on moons, asteroids, and outer bodies; reachable in Era 1 and beyond.

> **Water is not Era-gated.** It trades on the home-body markets from tick 0 — an authored base
> price (1.5) in the Kepler market template — and sits in the substrate demand basket (weight
> 0.40). The "space-sourced" framing describes where its *deposits* concentrate (icy terrain),
> not when it enters the economy.

| Resource | Terrain affinity | Notes |
|----------|-----------------|-------|
| Water | **Substrate**: icy; **or** fresh-water adjacency | Deposits on icy ground, extracted as liquid water by the Ice Extractor; on a habitable world also drawn by the **Well** from any land tile on a river or beside a lake, with no deposit (Ben, 2026-10-05, NR-971; `PRODUCTION.md` § Extraction buildings). Also the baseline life-support input for off-world populations. Trades terrestrially from tick 0 — see note above. |
| Iron-nickel ore | Rocky (metallic asteroid) | Found in metallic asteroids; feeds the same smelting chain as iron ore and eliminates dependence on Earth-side steel once accessible. |
| Platinum group metals | Rocky, volcanic (asteroid) | Ultra-rare catalytic and industrial metals. Very low deposit concentration; extremely high base price (13.33). The primary high-value trade good of the asteroid belt — a good to be *sold*. It also has one consumer, `computers_contact_grade`, a contact-grade/catalytic route to computers at 0.5 PGM per unit: at base price 13.33 a premium alternative rather than a cheap bypass, so the belt export remains the obvious use. |
| Regolith | All terrain (airless bodies) | Loose surface dust and broken rock, present on every tile of every airless body at deposits of 20–50. Its purpose is **in-situ construction** — the route for building where you already are, not a trade good. |

**Regolith pricing and its one consumer are one decision (Ben, 2026-08-16, NR-257).** Regolith
carries a `base_price` of **1.0** — the stone/sand bulk floor, which is what "high mass, low unit
value" means for something on every airless tile. It is priced because it is consumed:
`steel_from_regolith` "In-Situ Smelter" (`scripts/recipes.lua`) reduces regolith to steel at a
deliberately poor **8.5:1**, and a recipe input pulls the good into market demand at the tiles that
run one — an unpriced input stalls the building forever. The ratio and the price are coupled:
cheapen the one or cut the other and the deliberately poor route becomes the most profitable steel
in the game. At 8.5:1 it clears 5.1 per unit against the Smelter's 6.6 and the iron-nickel route's
7.6 — the worst of the three industrial steel routes, which is the authored intent.

### Ambient raw materials

Ambient resources are present at low deposit values on almost every eligible tile type. They ensure that every tile has at least one resource that can be extracted, even if it is not economically compelling to do so. They feed local construction and low-value production chains.

| Resource | Found on | Extraction building | Base price | Notes |
|----------|----------|---------------------|-----------|-------|
| Stone | **Substrate**: everything except ocean and icy | Quarry | 0.33 | Universal construction aggregate. |
| Timber | **Cover**: forest or marsh, scaled by `cover_density` — on ANY substrate, so a forested crag yields timber without giving up its ore | Lumber Camp | 0.50 | Construction material and fuel. |
| Sand | Barren plains, barren canyon | Quarry | 0.33 | Glass precursor; construction aggregate. |
| Clay | **Cover**: marsh; or the valley **landform** on any ground | Quarry | 0.40 | Ceramics and construction. |
| Peat | **Pair**: scrub cover on sedimentary substrate, plains or valley | Mine (surface layer) | 0.40 | Fuel; pre-industrial energy source. |

Ambient goods are priced as bulk commons: cheap, heavy, worth something only in volume or after
work. Stone and timber sit below iron ore (2.5) because they are everywhere; peat below both,
being the poor fuel. They feed the **ancient chain** (`docs/economy/PRODUCTION.md` § The ancient
chain) and the habitability-track producers.

### Ancient intermediates

Three Tier 2 goods belong to the ancient (pre-coal) chain rather than the industrial one. Each has a producer and a consumer on the ancient roster; see `docs/economy/PRODUCTION.md` § The ancient chain.

| Resource | Tier | Base price | Produced by | Notes |
|----------|------|-----------|-------------|-------|
| Charcoal | 2 (refined) | 2.17 | Charcoal Burner / Peat Kiln / Coking Kiln | Refined fuel-wood; pre-coal smelting/heating input. Dearer than the timber it comes from — a burn takes days and loses mass. All three are methods of the Charcoal Works: the Peat Kiln a variant of the Burner, the Coking Kiln (BL-587) its upgrade — see PRODUCTION.md § Upgrades and variants. |
| Iron blooms | 2 (refined) | 8.20 | Bloomery | Bloomery-refined iron intermediate — distinct from raw iron ore / iron-nickel ore. Carries the charcoal plus the ore. |
| Trade goods (misc) | 1 (endemic, placeholder) | 2.67 | Potter & Weaver, Glassworks | Generic endemic-luxury-class placeholder, priced as a modest trade good, not a treasure. A specific luxury name is a separate design step. |

**Adding a resource is an append at the END of the enum, with its behaviour filed in the same
change** — never an insertion at an interior position, which would repoint every id after it.

### Ancient roster, slice 1 (BL-585/BL-586, 2026-08-24)

Four more processing outputs, all on **existing** raws — no new tile deposit, no new extraction
target. `hides` and its two consumers (`leather`, `cloth`) are a deferred later slice: they need
a new extractable raw with real tile-generation deposits, deliberately not attempted here.

| Resource | Tier | Base price | Produced by | Notes |
|----------|------|-----------|-------------|-------|
| Ceramics | 2 (refined) | 2.17 | Potter's Kiln | Clay's second consumer, alongside Potter & Weaver's `trade_goods_misc`. Terminal — sold, not reprocessed. |
| Dressed stone | 2 (refined) | 2.03 | Stonemason | Stone's second consumer, alongside the Miller. Terminal — sold, not reprocessed. |
| Planks | 2 (refined) | 2.53 | Sawmill | Timber's third consumer. NOT terminal — feeds the Toolmaker below. |
| Tools | 2 (refined) | 30.2 | Toolmaker (blooms + planks) | Required depth 2 (both inputs' depth), so `depth(tools) = 3` — tied with the existing ancient ceiling, not past it. Terminal for now; BL-590 (per-building materials) gives it a real construction-material consumer. |

Every price above is what the good's cheapest route needs under `docs/economy/PRODUCTION.md`
§ The recipe margin anchor, not picked.

### Ancient roster, slice 2 (BL-586, 2026-08-24)

The three chains slice 1 deliberately deferred: `hides` is the roster's first **endemic** raw —
lat/sector-restricted, richness-scored, rarer and regional, like tobacco/spices/coffee/furs above
(Ben's ruling) — not the plain cover-based ambient mechanic `fibre` uses. `fibre` is the ordinary
case: a grass/marsh crop, generated by the SAME cover-based ambient/biotic mechanic
`agricultural_produce` uses, additively.

| Resource | Tier | Base price | Produced by | Notes |
|----------|------|-----------|-------------|-------|
| Hides | 1 (endemic) | 0.83 | Endemic (temperate/subtropical grassland) | Dearer than the ambient bulk floor for being endemic — rarer, regional. Consumed by the Tannery. |
| Fibre | 1 (ambient) | 0.43 | Ambient (grassland, wetland), alongside Agricultural Produce | Same tier as Clay/Peat. Consumed by the Weaver. |
| Leather | 2 (refined) | 3.87 | Tannery (hides) | Terminal — sold, not reprocessed. |
| Cloth | 2 (refined) | 2.27 | Weaver (fibre) | NOT terminal — feeds the Shipwright below, alongside Planks. |
| Rigging | 2 (refined) | 12.7 | Shipwright (planks + cloth) | Required depth 1 (both inputs' depth), so `depth(rigging) = 2` — past the flat depth-1 ceiling every other slice-2 chain sits at. The roster's chosen name for the "terminal trade good" the design table calls for: ropework/cordage/tackle, in the same generic-material-noun register as Ceramics/Dressed Stone/Tools. Terminal — sold, not reprocessed. |

Every price above is set the same way as slice 1's: raws priced as bulk commons (hides a little
dearer for being endemic), refined goods at what their cheapest route needs under
`docs/economy/PRODUCTION.md` § The recipe margin anchor.

---

## Retired goods

**A good nothing in the campaign's band can make is not in the game (Ben, 2026-12-24).** Charcoal, iron
blooms, trade goods (misc), ceramics, dressed stone, planks, tools, leather, cloth and rigging are made
only by ancient-band recipes, and every nation opens on the industrial band (`PRODUCTION.md` § The era
band). They join construction capacity as **retired**: no goods list names one, and no market prices,
imports or trades one. The slots stay in the enum, because saves store goods by position and the masked
ancient recipes still name them; the ancient tables above are that roster's record. A save that priced
them has them unpriced when it is loaded. Orbital crystals are **not** retired: no recipe makes them, but
a station's Microgravity factory does.

---

## Mercantile — endemic trade goods

Tier 1 raws like any other, but on a different **value track**: an industrial good is worth
something because it is *useful*; an endemic good is worth something because it only grows
**there**. The design is BL-191 (endemic trade goods).

That distinction is the whole mechanic. It is also real history — nutmeg, cinchona and tobacco were
worth crossing oceans for not because they were useful like iron, but because you could not grow them
at home.

**Generated by the biosphere, in the C → D stage** (`docs/generation/PLANETOLOGY.md`). Each good
carries an **origin**: a latitude band (the climate it evolved in) *and* a longitude sector (the
region it actually arose in). The sector is what makes it endemic rather than merely climatic — two
worlds can both have temperate grassland and only one of them grow tobacco.

| Resource | Climate band | Terrain affinity | Notes |
|---|---|---|---|
| Tobacco | Temperate / subtropical | **Cover**: grass | Cured leaf crop; the archetypal colonial cash crop. |
| Spices | Tropical | **Cover**: marsh or forest | Aromatics; the highest value-to-mass good in the set. |
| Coffee | Subtropical | **Cover**: forest (highland-favouring) | Stimulant bean; typically the scarcest, and so the widest-margin. |
| Furs | Subpolar / polar | **Cover**: scrub — the ground the trapping happens on | Pelts; the one good that comes from the cold end of the map. |

**A world only carries the ones its own biosphere produced** — roughly 2–3 of the four, rolled per
world. A world with no land biosphere carries none at all, because the C → D stage sits downstream of
B → C: no forests, no cash crops.

### Pricing by distance

**No change to the clearing engine.** `market_component::base_price` is per-market and authored at
world creation, so an endemic good is simply cheap at its origin and dear far from it; supply and
demand then push around that base exactly as for any other resource. The constants are
`endemic_pricing_params` (`src/world/world_gen_config.hpp`, authored under
`world_gen.kepler_market.endemic`).

```
base_price = 1.5 x (1 + 7.0 x normalised_distance_to_nearest_source)
```

Measured on a generated world, before every price was cut to about 0.35 (Ben, 2026-12-24): tobacco 2.45 → 8.19 (×3.34), spices 3.72 → 7.56 (×2.03), coffee
1.84 → 8.59 (**×4.67**). At the far end these beat planks (7.6) and clean water (7.7) — a distant
market pays more for coffee than for worked timber, which is the point.

**The scarcest good commands the widest margin, and that is emergent rather than authored:** coffee
had 30 source tiles against tobacco's 179, so it is further from more markets. Nobody tuned that.

**Distance is physical.** "Geopolitical" earns its meaning through diplomacy and AI behaviour
(Ben, 2026-07-22) — the multiplier gains a political term there rather than being replaced.

### Why this exists

If every market traded the same industrial goods there would be no structural reason to trade
*between* markets — only local shortage. Endemic goods create trade that exists because of **where
things are**.

And the premium does not stop at the coastline. An endemic good is by construction the thing that can
never be produced off-world, so it is the highest-margin cargo in the system — an Era 1 trade game
that becomes the reason early off-world runs pay for themselves, before the industrial chain reaches
out there.

### Taste is a fact of history

**Which nation wants which endemic good is decided by who reached it (Ben, 2026-09-09).** The
endemic trade channel (`MARKETS.md` § Demand channels) injects a wealth-scaled, character-flavoured
want; its per-nation weights come from the colonial era rather than from national character alone.
A polity **discovers** a good when its network first reaches a region carrying that good's source —
by purchase, by conquest, or by supply reach — and the nation that inherits it carries the taste.
**The colony grows it; the metropole wants it.** A nation whose history reached no cash crop wants
none, which is a fact the player can read rather than a penalty.
The derivation is the exploration age's (`docs/generation/EXPLORATION.md` § A good acquires a
cultural preference — taste is a fact of history); this section owns what the good is worth once
it is wanted.

---

## Tier 2 — Refined goods

Refined goods are the primary goods in inter-body trade during the early game.

| Resource | Primary inputs | Processing building | Base price |
|----------|---------------|---------------------|-----------|
| Steel | Iron ore or iron-nickel ore (+ coal as reagent) | Smelter; also the **Bloomery Furnace** on the ancient roster | 1.93 |
| Refined fuel | Petroleum | Refinery | 1.72 |
| Silicon | Silica | Refinery | 1.11 |
| Refined copper | Copper ore | Smelter | 1.57 |
| REE alloy | Rare earth ore | Refinery | 2.41 |
| Food rations | Agricultural produce | Food Processor | 1.57 |

**Liquid oxygen has no enum value of its own.** It is folded into the Chemical Plant's two
propellant recipes — separated cryogenically from the local air on the Era 1 route, electrolysed
from water on the Era 1 route — because nothing outside the plant would ever hold it
(`docs/economy/PRODUCTION.md` § Propellant Plant).

---

## Tier 3 — Products

Products are the highest-value goods and the primary driver of market price divergence. Most require multiple refined-good inputs.

| Resource | Primary inputs | Processing building | Base price |
|----------|---------------|---------------------|-----------|
| Machinery | Steel + refined copper | Fabricator | 6.74 |
| Computers | Silicon + refined copper + REE alloy | Computer Works | 5.31 |
| Propellant | Refined fuel + liquid oxygen | Chemical Plant | 6.68 |
| Alloys | Steel + REE alloy | Fabricator | 7.58 |
| Spacecraft components | Alloys + computers | Assembly Plant | 20.0 |
| Rockets | Spacecraft components + alloys + machinery + computers | Rocket Works | 184.6 |
| **Ordnance** | **Steel + machinery** | **Fabricator**; also the **Smithy** on the ancient roster | 21.9 |
| Small arms | Steel + machinery | Arms Works | 18.6 |
| Armoured vehicles | Steel + machinery + alloys | Arms Works | 31.4 |
| Artillery pieces | Steel + machinery | Arms Works | 23.8 |
| Guided weapons | Computers + ordnance | Arms Works | 29.5 |
| Drones | Computers + alloys | Arms Works | 22.4 |
| Airframes | Alloys + machinery + computers | Arms Works | 26.9 |
| Ship hulls | Steel + alloys + machinery | Arms Works | 22.3 |
| **Engines** | **Steel + machinery + refined copper** | **Engine Works** | 13.5 |
| **Automobiles** | **Engines + steel + computers** | **Automobile Works** | 21.3 |

**Engines and automobiles (Ben, 2026-12-11).** An engine is the industrial band's machine good: the
Mechanised extraction method draws it (`PRODUCTION.md` § Extraction methods) and the Automobile
Works builds it into a car. Automobiles are a household good, bought from stratum 2 up (Ben, 2026-12-28;
`POPULATION.md` § The stratum ladder). Both base prices come from the recipe margin
anchor, as every manufactured good's does (`PRODUCTION.md` § The recipe margin anchor).

The margin ladder widens up the tiers — spacecraft components sits about 69× iron ore — which is the
value gradient the space-equipment premise rests on. Propellant and spacecraft components are the
key outputs enabling space access. Propellant is the operating cost of any launch; spacecraft
components are consumed by infrastructure construction in orbit and on remote bodies.

**Rockets are the one good counted in whole things** (Ben, 2026-12-15; `TRADE.md` § The rocket is a
good). Launchpads are their only buyer: each pad stores a few and bids for the room it has left. The
price is the building price rule's, as a heavy works' good (`PRODUCTION.md` § What a building costs and
earns). A part-made rocket sits on a shelf or a pad as a fraction, and only a whole one launches.

### The two terminal goods

The tier ends in **two** places rather than one, and the pair is the point.

**Spacecraft components** is the *space* terminal — the object procurement contracts buy
(BL-350, procurement), with deliberately no background demand so the militia is its only buyer.
**Ordnance** is the *military* terminal, drawn per tick by unit upkeep (BL-454) rather than bought
as a lump. The player's trade is *"coloured directly with military use, and space equipment"*
(NR-120), and the roster carries one object for each half of that sentence. Ordnance is BL-457
(ordnance).

**One value, not three.** Ben's words were "supplies, rations, weapons". `food_rations` covers
rations; `medical_supplies` is a habitability good a population centre competes for, so borrowing
it would put an army and a city on one price. A distinct field ration or medical draw is an
**append with its behaviour filed in the same change** — never an interior insertion.

**Its price is derived, not picked.** Ordnance is priced at what its cheapest route needs under
`docs/economy/PRODUCTION.md` § The recipe margin anchor — the Fabricator's route, which is the larger of the two bands'
needs, so the one value serves both.
Re-derive if either input's price or the recipe quantities move.

**It has a producer in every era band.** The Fabricator recipe carries `era = "industrial"`, and
unit upkeep draws ordnance every tick regardless of band, so the ancient roster
(`docs/economy/PRODUCTION.md` § The era band — which roster a campaign sees; every campaign nation
opens on the industrial band, `docs/economy/ERAS.md` § Where the ladder starts) carries a producer
too: the
Smithy — the same building that turns
`iron_blooms + charcoal` into steel — carries an alternate recipe to `ordnance` at the identical
basket (`docs/economy/PRODUCTION.md` § The ancient chain). `chain_depth`'s R1b row (producer and
consumer reachable in the *same* concrete era band) is the check that a good admitted on its
consumer can also be made wherever it is drawn.

### The kit goods

A unit's equipment is goods on the shelf, **by kind, not by generation** (Ben, 2026-10-27;
`docs/military/MILITARY.md` § Land — equipment, refit and manpower): **small arms, armoured
vehicles, artillery pieces, guided weapons, drones, airframes and ship hulls**, with the existing
computers (airframes, Ben, 2026-11-03: every manned aircraft's hull; a drone's airframe is drones'.
Ship hulls, Ben, 2026-11-05: every ship's hull, `docs/military/MILITARY.md` § Sea). A kit
item names how many of each it takes; a later item takes more and adds computers, so the
economy feels each generation without a good for every rung. A hire, a refit and a wounded
unit's refill buy them off the shelf. They are terminal: no recipe takes them in.

Each is made in an **Arms Works** (`scripts/recipes.lua`, industrial band, the ordnance depth
tier) and priced by `docs/economy/PRODUCTION.md` § The recipe margin anchor off its one route.
Nothing asks for one until a nation holds a kit item that draws it, so generation charters no
Arms Works on its own; like ordnance they are the arms sector of state industry.

---

## Era goods (Ben, 2026-12-12)

**Each age unlocks goods that were not mass-produced before it.** Ben's pattern, from his two
examples (computers in the Digitisation age, artificial intelligence in Space Colonisation): a good first
becomes buildable for a **narrow use**, and a later technology **spreads** it — its demand and its
production methods across many buildings. The spreading is done by **authored production methods,
bulk-unlocked by a technology** (Ben, 2026-12-12): one node opens a method on each of a range of
buildings, each method an ordinary upgrade (`PRODUCTION.md` § Era goods' buildings and methods). A
later method is the more profitable one, so researching the spread pays.

Every era good is **Manufactured** (§ Origin) and held to the admission rule: a producer and a
consumer in the same band. Every base price comes from the recipe margin anchor
(`PRODUCTION.md` § The recipe margin anchor); none is picked. Each is an **append** to
`resource_type`, never an insertion.

**A good is listed only once the player knows it (Ben, 2026-12-13).** A goods list — the market's
Goods table, the Add a trade form, the lens's good picker — names a good once the player's nation
can run a recipe that makes it (holding the recipe's mechanic key, where it names one), once the
ground yields it, or once some market holds it on its shelf, since a good a rival sells is one the
player can see and buy. Until then an era good stays off every list. A retired slot (construction
capacity) is never listed. A spectator's god view lists every live good. One function answers it,
`goods_known_to` (`nation_tech.hpp`).

| Good | Age | Opened by | Made by | Consumed by |
|---|---|---|---|---|
| **Computers** | Digitisation, open | — | Computer Works | spacecraft components, the kit goods, data centres; households once the Internet is held |
| **Batteries** | Digitisation, open | — | Battery Works | the Appliance Line; the Solar Array; Battery-Electric Drones |
| **Solar panels** | Digitisation | Wind Power | Solar Panel Works | the Solar Array (power with no fuel chain) |
| **Intelligence** | Space Colonisation | Data Centres | Data Centre | the Applied AI methods on most buildings; large cities, once a technology opens it to them |
| **Orbital crystals** | from a station | the Microgravity factory module | a station's Microgravity factory | Crystal-Wafer computers; quantum processors |
| **Superconductors** | a later step; which age is open (below) | Superconductors | Superconductor Works | quantum processors, fusion cells |
| **Helium-3** | a later step; which age is open (below) | Regolith Volatiles | Helium-3 Plant, from regolith | fusion cells |
| **Nanomaterials** | a later step; which age is open (below) | Carbon Nanotubes | Nanotube Works | Nanocomposite Assembly; Solid-State Cells |
| **Quantum processors** | a later step; which age is open (below) | Quantum Computing | Quantum Foundry | the Quantum Data Centre |
| **Fusion cells** | a later step; which age is open (below) | Helium-3 Fusion | Fusion Cell Works | the Fusion Reactor; the fusion drive (`../military/SPACE_FLEETS.md`) |
| **Antimatter** | Megastructures (Era 4) | an Era 4 key no tree yet carries | Antimatter Works | none yet — exempted (below) |

**Computers replace the name electronics (Ben, 2026-12-12).** The rename is total: enum, recipes, building,
prose. Computers are an important spacecraft component from the start. Households buy none until
their nation holds the Internet (`POPULATION.md` § The stratum ladder).

**Batteries climb in three methods.** Lead-acid cells are open in 1960 and feed one narrow use, the
Consumer Goods Factory's Appliance Line. Lithium-ion cells (Energy Security, Digitisation) and
solid-state cells (Solid-State Electrolytes, Space Colonisation) are upgrades of the Battery Works, each
more output per input, and each opens a better battery use: the Solar Array's storage and
Battery-Electric Drones. Ben: *"better use cases for advanced batteries and higher profit from
these later tech unlocks."*

**Intelligence is a grid good, like power (Ben, 2026-12-12).** It is never cargo, it reaches only
a tile its network reaches, and its store has a ceiling (`economy.grid_goods`). A Data Centre runs
on grid power and computers, and an Applied AI method buys its intelligence from its own market.
Compute is made where the power is and used close by.

**Intelligence is artificial intelligence, and it is domestic production's good (Ben, 2026-12-28).** It is the home world's
industry in the second age, beside the moon base, with a branch of its own. **Large cities buy it too (Ben,
2026-12-28)**, once a technology of that age opens it to them, as the Internet opens computers
(`POPULATION.md` § The stratum ladder). So a Data Centre has a buyer before the factories are upgraded.

**The late goods are one chain off the homeworld.** Each link pulls a different off-world raw:
regolith (helium-3), platinum-group metals (superconductors), iron-nickel ore (nanomaterials,
as the catalyst), rare earths (superconductors) and silicon grown in orbit (orbital crystals).
They come once mass production and trade off-world begin. Superconductors and nanomaterials need asteroid ore, which the
moon does not carry, so which age's tree holds the chain is open (`ERAS.md` § The age's goods). They double as the preparation for far
space. Helium-3 is a **by-product of regolith processing**, not a new deposit layer.

**Orbital crystals are made only on a station (Ben, 2026-12-12).** A station's Microgravity factory
module always grows orbital crystals from silicon bought off the home shelf, and sells them onto
the home market (`SPACE_ASSETS.md` § Space stations). They need no other research.

**Antimatter enters now, as a placeholder (Ben, 2026-12-12).** It has an enum value and one
recipe, the Antimatter Works (fusion cells into a trace of antimatter). That recipe names a
mechanic key that no tree carries until Era 4 has one (`ERAS.md` § Era 3 and beyond), so nobody
can build it. With no consumer it would fail the admission rule; it is named in `chain_depth`'s
exemption table as a placeholder instead.

**Qualification.** Each era good's recipe carries a skill need (`qualified_workforce`, PRODUCTION.md
§ Labour demand and the shortfall): computers, batteries and solar panels at the precision tier; data centres,
superconductors and nanomaterials above it; orbital-crystal computers, quantum processors, fusion
cells and antimatter at the top.

---

## Habitability goods

Habitability goods are consumed by population centres for welfare rather than production. They do not feed industrial chains, but their supply raises local habitability, which raises workforce efficiency, which indirectly raises production throughput. Their profit margins are lower than industrial products, but they are load-bearing for any body that hosts a significant population.

Three habitability goods are tradeable `resource_type` values — the three population centres
consume as goods (BL-368, habitability tranche). **Building materials and Utilities are
deliberately not resources**: Building materials feeds construction cost, a different consumption
path (`docs/economy/PRODUCTION.md`'s concern, not population demand); Utilities is an abstracted
budget cost with no resource identity of its own.

| Resource | Primary inputs | Building | Base price | Effect if undersupplied |
|----------|---------------|----------|-----------|------------------------|
| Clean water | Water | Water Treatment Plant | 2.57 | Reduces habitability; suppresses population growth |
| Consumer goods | Food rations + steel | Consumer Goods Factory | 17.7 | Reduces workforce efficiency |
| Medical supplies | Water + agricultural produce | Pharmaceutical Lab | 4.67 | Reduces habitability; raises mortality (long-term) |

The three carry recipes (`scripts/recipes.lua` ids 14–16, all on the generic
`processing_facility` — no dedicated `building_type` enum values) and are priced modestly above
their primary inputs — welfare goods, not high-margin industrial products. Their demand comes
from population centres directly (`inject_population_demand`, `docs/economy/MARKETS.md`
§ Population demand), not from the nation-substrate model. The undersupply effects belong to the
habitability feedback model in `docs/economy/POPULATION.md`.

---

## Prototype subset

A representative subset of **seven resources** is the hand-calibrated core the economy is tuned on:

| Resource | Tier | Extraction building | Processing step |
|----------|------|---------------------|-----------------|
| Iron ore | 1 | Mine | → Steel (Smelter) |
| Petroleum | 1 | Oil Platform | → Refined fuel (Refinery) |
| Water | 1 | Ice Extractor; Well (fresh-water adjacent) | — |
| Agricultural produce | 1 | Farm | → Food rations (Food Processor) |
| Steel | 2 | — | from Iron ore |
| Refined fuel | 2 | — | from Petroleum |
| Food rations | 2 | — | from Agricultural produce |

The `resource_type` enum holds **38 values**: 7 Earth-sourced raws, 4 space-sourced raws, 5
ambient raws, 4 endemic goods, 3 prototype refined goods, 3 ancient intermediates, propellant,
7 processing-chain goods, 3 habitability goods, and ordnance — and, appended since, the ancient
roster's slices, power, the retired construction-capacity slot and the six kit goods. Adding a resource changes
`resource_count` and with it the width of every serialised `std::array<float, resource_count>` —
tile deposits and reserves, market supply/demand/price/base-price and shelf inventory, nation abundance
and substrate capacity. **Extending the enum IS a save-format retrofit**, but every one of those
arrays is sized off `resource_count` rather than a hardcoded width, so an extension needs no
per-array edit — only the enum value plus base-price and recipe authoring.

---

## What trades

The load-bearing fact for any market work: only a value with a non-zero `base_price` is
tradeable, and `resolve_price` / the clearing pass ignore everything else
(`docs/economy/MARKETS.md`). Base prices are authored in `scripts/world_gen.lua` under
`kepler_market.base_price` (the Kepler market template, loaded into `kepler_base_price` in
`src/world/world_gen_config.hpp`). The tradeable set is:

- **The prototype seven**: iron ore 2.5, petroleum 3.5, water 1.5, agricultural produce 3.0,
  steel 16.1, refined fuel 15.6, food rations 13.6.
- **The remaining industrial raws**: coal 2.0, silica 2.0, copper ore 3.0, rare earth ore 6.0,
  iron-nickel ore 3.0, platinum-group metals 40.0. A raw with an authored deposit and no price is
  minable-but-unsellable, and a processing building drawing on it stalls forever; every deposit
  raw is therefore priced (BL-340, processing roster).
- **The ambient raws and regolith**: stone 1.0, timber 1.5, sand 1.0, clay 1.2, peat 1.2,
  regolith 1.0 — the same rule applied to the ancient chain (BL-429, ancient chain).
- **The ancient intermediates**: charcoal 6.5, iron blooms 24.6, trade goods (misc) 8.0.
- **Endemic goods** (tobacco, spices, coffee, furs) with **distance-derived** per-market base
  prices: `1.5 × (1 + 7.0 × normalised distance to the nearest source)` (§ Mercantile). Only
  the 2–3 goods the world's biosphere actually evolved get priced.
- **The processing-chain goods**: silicon 9.6, refined copper 13.6, REE alloy 25.6, machinery
  61.0, alloys 85.0, computers 41.6, spacecraft components 310.0.
- **The habitability tranche**: clean water 7.7, consumer goods 61.0, medical supplies 14.0.
- **Ordnance** 140.8 (ancient 113.0).
- **Propellant** 64.0 — derived below.
- **Power** 2.6 — the grid good (`docs/economy/PRODUCTION.md`).
- **Construction capacity** 6.6 — a **retired slot** (Ben, 2026-10-27): the enumerator keeps saved
  per-resource arrays aligned, but nothing produces or consumes it (`docs/economy/PRODUCTION.md`
  § Construction as a rate). The price stands only so an old save's leftover stock reads finite.

**Propellant has a base price (Ben, 2026-10-08; BL-1217, inputs reach processors).** It is made in a Chemical Plant and
bought off the source shelf for every launch a trade makes; the nation's space programme buys it — so
it trades, and a plant that makes it can be judged by what it earns. Unpriced, every propellant
plant forecast zero revenue and was idled the moment it stood (102 of them across the 16 curated
seeds). Its base price is derived from its inputs as every Tier 3 product's is (`PRODUCTION.md` §
The recipe margin anchor), on the route a body with an atmosphere runs — `propellant_atmospheric`,
refined fuel ×2 — since the airless route runs only on airless bodies (Ben, 2026-10-09): marginal
cost 31.95, so **64.0**. Launch fuel is held nowhere but a Launchpad's boost: the pad draws its
propellant off the shelf it stands on, a little each tick (`SPACE_ASSETS.md` § Boost).

Water is in this tradeable set from tick 0: it carries an authored base price on the home-body
markets and sits in the substrate demand basket (`scripts/economy.lua`, weight 0.40).
