# Project Io — Population and Development

> **Settles:** what a population centre is, how it is placed, and how it grows, declines or is
> razed · what a centre consumes and what its habitability rests on · where labour supply comes
> from and how contention over it resolves · what wages are paid and what development does to a
> region.
> **Not here:** what a building does with the labour it is allocated (PRODUCTION) · what the
> goods a centre consumes cost (MARKETS) · what the wage bill does to the treasury (FINANCE) ·
> the body-level strain and hazard behind habitability (../CLIMATE.md) · the ground the centre
> stands on (TILES).
> **Confused with:** PRODUCTION.md, ../CLIMATE.md, TILES.md.

Population is the human layer of the economy — the source of workforce, the driver of consumer demand, and the reason habitability matters. Development is the act of improving a tile or region in ways that affect population, efficiency, or amenity rather than raw extraction. Population centres produce workforce supply and demand, carry a habitability feedback, and grow; the full model is designed here so each implementation step extends it rather than replacing it.

---

## Population centres

A **population centre** is a cluster of inhabited tiles on a body, characterised by its population level and the type of development present. In the simulation model, a population centre:

- Is attached to one or more tiles on a body.
- Provides workforce to the body's `(nation, body)` labour pools (§ Workforce model).
- Generates demand for food rations, consumer goods, and habitability goods each Tick.
- Has a habitability score that reflects its amenity, infrastructure, and input supply (food, clean water, utilities).

## Generation

Population centres are **placed at campaign start by a deterministic generation pass**,
`generate_population_centres` (`src/world/population_generation.cpp`). It runs **before**
nation generation and drives it: the Era −1 settlement ladder (`docs/lore/HISTORY.md`,
`src/world/settlement.{hpp,cpp}`) counts and grows regions from the centres, and
`generate_nations` reads the result, so the political map is a consequence of where people
settled rather than the other way round.

**The population map is drawn EARLY, and history then grows and destroys it** (Ben, the
eight-phase generation reorder, 2026-09-03; BL-766, population map early). The map is drawn
over the settled regions **before** the Era −1 sim runs, weighted toward ground that farms
easily, and the sim then grows the cities, sacks them and razes them as it goes. Centres are
still the history's **consequence** — the goal BL-610 (centres from demography) set — but now
because history grew and sacked them rather than because they were placed once it had
finished, and the sim no longer runs over a world with no cities in it.

The record is kept at **sim grain**, three integers on the `region` (`centres`,
`centres_razed`, `urban_population`), not as entities: the Era −1 sim has no ECS access by
design, so a city it can grow and sack cannot be a `population_centre_component` while it
runs. `generate_population_centres` materialises the campaign-era entities from that record
once the sim has finished. Three rules govern it, and they are pure integer functions with no
RNG anywhere on the path:

- **The draw.** A region whose ground clears a farming floor receives an opening urban
  headcount — a share of its people that itself rises with how easily the ground farms, so
  easy-farming country towns a larger fraction of itself — and a settlement to stand them in.
  The same rule applies at **every** founding, including the ones the sim makes mid-era, so a
  frontier region settled in year 300 gets its town on the same terms as an ancient core.
- **Centres follow the heads both ways (Ben, 2026-09-25, superseding "growth only
  promotes").** Each simulated year a region's urban headcount converges a fraction of the way
  toward its target; centres are promoted as the heads cross a rung, and **a centre whose share
  falls below a village's worth — the smallest rung — is abandoned**, its people joining the
  region's countryside or the stream that emptied it (the threshold reading is delegated,
  NR-947). This is how the map thins: the Industrialisation span's migration empties villages
  into the towns and cities that industrialise (`../generation/INDUSTRIALISATION.md` § Beat 2),
  and an emptied village stops being a place. It holds in the history; whether play follows is
  NR-947's other half.
- **Growth consolidates (Ben, 2026-09-25; BL-1130, centres consolidate).** As a region's
  urban heads rise, its villages **merge into a town** rather than a new village standing beside
  them, and a region never carries more centres than its ground holds: their urban footprints
  (§ Generation, urban ground) fit inside the region's own cell. So growth deepens a place
  before it widens it — a few cities over many towns over a train of villages — and a region whose
  cell is built out promotes a centre it already has instead of spilling a new one. The streets
  and the markets that follow the centres thin with them.
  **A region deepens into one place (Ben, 2026-09-26, superseding the in-region hierarchy of
  2026-09-25):** it stands **one** centre, whose scale is the rung its urban heads have reached —
  village, town, city, metropolis, megacity — so growth makes a place bigger, never more numerous.
  Pouring people into a city widened it into as many as thirty-two centres under the hierarchy;
  under this rule it becomes one larger city. A region's centre count is therefore one while it
  stands a settlement and zero once it is abandoned. **Points a place earned go with its people
  (Ben, 2026-09-26):** industry points a region earned before losing its ground or its settlement
  pass to the nearest centre of the same realm, never vanish. **A
  region whose cell holds no land carries no centre** (Ben, 2026-09-25): it has no ground to stand
  one on, so nothing spills. "Land" here is ground a centre can stand on — the carve's own
  placement gate — so a cell of land no centre can stand on counts as none (delegated reading,
  NR-951).
  **A place's size is its people, never how many centres they are split into (Ben,
  2026-09-25).** A history reader that asks how big or how valuable a region is — the campaign
  prize, the reach relay — reads its urban heads, so the same people make the same prize however
  the hierarchy divides them into villages and towns. **A settled place is worth at least a
  village (Ben, 2026-09-25):** a region that stands a settlement counts as one however few its
  heads, and its heads count above that.
  **A 1960 world carries what its forces leave, about 850 centres on the curated seeds (Ben,
  2026-10-02, superseding the 2026-09-25 aim of roughly 500):** settle spacing, consolidation,
  one centre a region, the fill crossing the settled line, industrial urbanisation and abandonment
  are what set it, and the count follows each world's land (about 340 to 1,200 a world). It is a
  reading, never a count any rule enforces.
- **The sack destroys.** A conquest costs the taken region's cities a multiple of what it
  costs its countryside, because a sack falls on the walls and not the fields. Centres fall to
  what the surviving heads can stand up, and **a razing is counted in people (Ben, 2026-09-25)**:
  a sack that costs the region a village's worth of urban heads records a razing, whether or not
  the centre count steps down — so a razed city that is later rebuilt still says it was razed,
  and the size hierarchy's coarse steps do not hide a sack. Razing stays **rare**, as
  § Growth, decline and razing requires: an occupier almost always prefers to occupy.

- **A centre stands in the region that grew it.** Each carved centre is **bound to its source
  region** and placed inside that region's own cell of the settlement partition
  (`nearest_region` — the same partition city naming already reads, so a centre's name and its
  ground now agree by construction rather than by luck). A region never wants more centres than
  its cell holds (§ Growth consolidates), so no centre spills into a neighbour's cell.

  Without the binding the causal chain died at its last step: history grew and sacked *specific*
  regions, and an undifferentiated body-wide scatter then threw that away, so a player could not
  find the war behind a ruin. **Measured** (BL-783): centres displaced from their source region
  fall from 56.3% to 17.9%, and every remaining displacement is a region wanting more cities
  than it has ground — not a placement that ignored it.

- **The campaign placement path consumes no randomness.** Within the region it is a pure argmax
  over habitability, tie-broken by lowest raster index — count, scale *and* place are all the
  demography's consequence and nothing else's. The seeded weighted draw survives only on the
  no-settlement fallback, where there is no region record to be a consequence of.

- **The candidate weighting is habitability-gated, clustered, and pulled toward farmland.** A
  candidate tile must pass the placement rules' habitability gate; among candidates, a tile
  adjacent to an existing centre carries 3× weight, multiplied by a 1–5 richness bucket and a
  1–3 **food** bucket on the tile's own agricultural deposit, so centres cluster progressively,
  a rich tile can outweigh a merely adjacent one, and cities stand on ground that feeds them.
  The food bucket is deliberately narrower than richness: it tilts placement toward farmland
  without overturning the deposit pull. It is the tile-grain half of the weighting the early
  urban map applies at region grain.

- **Two later passes are deliberately region-blind**, and it is worth knowing which:
  `ensure_province_anchor_centres` and `ensure_national_population_centres` add coverage seats
  that answer to the province and nation layers, not to the demography. They are not bound and
  should not be — a measurement of the binding has to exclude them or it reads their coverage
  as the carve's failure.
- **Count and scale derive from Era −1 region demography** (Ben, 2026-08-25; BL-610, centres
  from demography). Density is history's consequence: the simulated regions decide how many
  centres a body carries and how large each is, replacing the land-area divisor and the
  authored weighted scale draw. `k_population_for_scale` = 10 / 50 / 200 / 1,000 / 5,000
  thousand heads remains the scale→headcount mapping. The carve is a pure integer function of
  the region record, no RNG: the **count** is the sum of the living regions' own `centres` —
  the settlements the era drew, grew and left standing, so a razed region contributes nothing
  and a sacked one contributes fewer; each region's **scale** is the `k_population_for_scale`
  rung its own urban heads have reached (a region deepens into one place, above; Ben,
  2026-09-26, superseding the body-wide rank-size share-out) — a few cities over many towns over
  a train of villages, because regions differ in how many people they hold, never because a
  ranking was imposed on them. A body whose urban map was never drawn falls back to the flat urban
  share of population the carve used before it, and a body with no settlement record at all
  keeps the land-area fallback.
- **Every province is anchored by a centre** (Ben, 2026-08-25; BL-611, province centre anchor).
  A centre of *any* scale — most are small; towns stand where history earned them. The anchor
  is the province's political decider: the centre's nation is the province's nation, and taking
  the centre takes the province (`docs/generation/PROVINCES.md` § The partition; BL-567,
  province is the conquest unit). This retires the centre-less hinterland province. The
  guarantee is structural: after the partition ships, any land province the centre-seeded fill
  left without one is anchored by **a centre that already stands** (Ben, 2026-09-25; BL-1133):
  since 2026-09-26 a province **is** its centre's ground — the fill covers the land, so no
  centre-less province is left to anchor (`../generation/PROVINCES.md` § The partition). Only
  ground no centre of the nation can reach at all (an uncentred island) receives a **scale-1
  anchor founding** on its
  best ground (`ensure_province_anchor_centres` — argmax of habitability × richness, the placement
  gate preferred and relaxed only where no tile passes it, counted rather than hidden). Founding a
  village for every uncovered province had grown the anchors to a fifth to two fifths of all
  centres.
- **Urban ground is stamped at generation** (Ben, 2026-08-25; BL-612, urban ground stamped).
  A centre arrives with an urban land-use footprint scaled by its tier, so city ground is
  scarce and contested from turn one rather than notionally open (§ Land use). The footprint
  is the centre's own tile plus its most-livable land neighbours — 1/1/2/4/7 tiles by scale
  (`k_urban_footprint_tiles`); a footprint the coast cuts short stays short, and so does one its
  own region's cell edge cuts short (delegated reading, NR-951), and a tile two
  cities share is stamped once. Extraction already standing is grandfathered
  (`docs/economy/TILES.md` § Urban transform).

A centre's tile keeps its full deposit: population and extraction compete for a tile through
§ Land use, not through generation.

## Centre rendering

The presentation layer (BL-083, population rendering) draws the generated centres on the
Planetary canvas (`src/ui/body_surface_canvas.cpp`) as **always-on civic chrome** — not
lens-gated — so the surface reads as inhabited rather than "resources with industry on top":

- **Conurbation clustering** — contiguous `population_centres` are clustered transitively at
  Chebyshev grid distance ≤ 3 (cylinder-wrapped east–west in columns), so the map shows a
  handful of legible cities and towns rather than a dust of villages. Display-only; the
  simulation entities are untouched.
- **Anchor and tier** — each conurbation is anchored at its highest-scale member and takes
  that member's scale as its tier.
- **Marker** — on the Planetary canvas, a settlement structure baked into the ground whose
  footprint and height step with the tier (`docs/ui/RENDERING.md` § Installations); ownership is
  read off the national border band (`docs/ui/PLANETARY.md` § The national border band), so the
  host nation's tint has no live gate now that the Country lens is retired. Tier is carried by the
  structure's size, keeping colour out of the ownership vocabulary.
- **Labels** — only City-and-above conurbations (tier ≥ 4) are labelled, named
  deterministically from the anchor tile id against a fixed settlement name bank, so labels
  are stable per campaign. Names are sci-fi / fantasy, never Earth-drawn (standing rule).

---

## Scale mechanics

Larger, better-developed population centres confer an agglomeration bonus on production: nearby buildings benefit from a denser labour market, better logistics, and shared infrastructure. This bonus scales with population level.

However, development also imposes a land-use constraint: **a developed tile cannot simultaneously be a resource extraction tile**. Building a housing district on a grassland tile trades away its agricultural produce deposit for population capacity. A factory district displaces what would otherwise be extraction. This creates a hard trade-off between extensive (raw material focus) and intensive (urban, high-value) development:

- **Extensive strategy:** keep extraction tiles undeveloped, maximise raw output, accept lower efficiency per worker.
- **Intensive strategy:** invest in urban development for scale bonuses and advanced product manufacturing, at the cost of reduced raw extraction capacity on those tiles.

The scale bonus and land-use constraint are the primary mechanism preventing a player from simultaneously maximising raw extraction and finished goods production in the same region — a deliberate design constraint, not an oversight.

### Scale bonus model

| Population level | Agglomeration bonus | Notes |
|-----------------|---------------------|-------|
| Outpost | — | No bonus; minimal presence |
| Settlement | +5% processing throughput | Small community |
| Town | +15% processing throughput, +5% extraction yield | Labour market forming |
| City | +30% processing throughput, +10% extraction yield | Full industrial economy |
| Metropolis | +50% processing throughput, +20% extraction yield | Benchmark for late-game Earth bodies |

Exact values are balance targets, not commitments. The tiers and the direction (scale confers advantage) are the design decisions. A centre's labour follows its headcount, not its scale (§ The labour pool); scale sets its logistics-node discount (SUPPLY.md § Logistical cost).

### Strata gate buildings

The scale ladder doubles as the **stratum ladder** (Ben, 2026-08-25; BL-615, stratum placement
gates): certain buildings are only placeable **in** a centre, and some only in a centre of a
minimum stratum. A **university** requires City (4)+; a schooling building any centre; heavy
processors (the steel-mill class) must sit **near** a population centre rather than in open
country. The gate is a placement rule (`placement_rules::can_place` is the seam), not a recipe
property — it is about where the workforce lives, not what the building does.

The gate is **authored data on the building definition**, never a building-name switch: a
`placement_gate` of three fields — `requires_centre` (must stand on a centre's tile),
`min_centre_scale` (the hosting centre's minimum stratum, 1–5), `centre_proximity_radius` (must
stand within this grid distance of some centre; the heavy-processor field, carried per recipe
since a recipe is the named-building identity for processing). Each axis refuses with its own
reason code (`needs_centre` / `centre_too_small` / `far_from_centre`), so the build door can
teach which condition is unmet rather than greying the row. The proximity radius is a balance
target, not a commitment; the ladder positions (university at City+) are the design decision.

### Growth, decline and razing

A centre **promotes up the ladder by a build** (below), once its population has reached the
next tier's threshold. Since centres anchor provinces, promotion changes the political map's
value during play.

#### Promotion is a build (Ben, 2026-11-25)

Ben's call: *"Another feature we should have is promoting tiles to larger population centres,
the tile in question should have to reach a population threshold, and we can add promotion to
the construct ledger, with a row for each tier."* A centre no longer rises a tier on its own.
Its nation raises it, with a **Centre Works** on its tile.

- **Headcount alone.** A centre may be promoted once its population reaches the next tier's
  rung (§ Generation's ladder: 50k a Settlement, 200k a Town, 1,000k a City, 5,000k a
  Metropolis). No supply streak and no rung of the stratum ladder is asked. A Metropolis has
  no tier above it.
- **A build like any site.** The works cost credits, goods and days, and pass the build door
  as any building does: the nation's own ground, a road, one site to a tile. They take no
  room in the tile's stack or the province's ceiling: they are the settlement growing, not a
  building standing. The authored figures are an Outpost's founding; a Settlement costs the
  same, a Town twice, a City four times, a Metropolis eight times, in days and so in credits
  and goods. The day the works complete the centre rises one tier, and the works come down
  once the goods their last days owed are drawn.
- **One tier at a time.** One promotion stands on a tile at a time, built or queued.
- **Founding an Outpost.** The same works on a land tile with no centre found an Outpost there.
  Ben's call: *"The province's centre has heads to spare: it seeds the village."* The
  province's centre must hold its own rung and an Outpost's worth more. On completion that
  many people move from it to the new centre, so no head is conjured. The new centre is
  named in its body's own voice.
- **Every nation promotes this way.** Ben chose that all nations' centres promote by the
  build. A rival nation's scorer proposes the works as it does a building
  (`../ai/AI_OPPONENT.md` § 11). The player's nation is never promoted for it.
- **In the construct ledger.** The Construction view lists one row per tier under
  *Population Centres*. Only the tile's next tier presses; every row names its threshold.
- **The rows carry the ladder (Ben, 2026-12-11).** Each tier's row reads its threshold beside
  its name, *"Town (50k)"*, so the climb reads without a hover. The map labels and the province
  card name a centre bare.

Demotion, abandonment and the razed re-settle below are unchanged: a ruin re-settles of its
own accord, and a centre below its own rung still drops a tier.

**SETTLED (Ben, 2026-10-03): a centre grows on its people's own supply, judged at its market.** The
supply that lets a centre grow, or makes it shrink, is a household basket — food, water and consumer
goods — read against the people's own demand, not against every want on the body, and judged per
market rather than once for the whole body. So a shortage is local and a player can see and answer it
where it is, and one market's shortage never shrinks every centre on the world at once.

**The growth basket IS the household basket (settled 2026-10-04, on Ben's delegation; BL-1163,
play villages decline).** There is no second list. The goods, and their weights, are exactly the
basket the centre bids into its market (§ Population demand): the shared tranche (food rations,
agricultural produce, water) plus its era band's tranche — clean water, consumer goods and
medical supplies in the industrial band; cloth, ceramics, leather, dressed stone, the fuels and
the woods in the ancient. A centre's **met ratio** is the weight-averaged share of its own
population bid that its market filled (`MARKETS.md` § Want and fill records the bid), each good
capped at 1, read from the market's last clear. **Filled means received:** the households draw
their bid off the market's shelf at the end of each clear, and the fill is what they took
(`MARKETS.md` § The clearing tick, step 9). A shelf that stands full feeds them whether or not
anything was listed that tick. Steel, ore, fuel and every other industrial want
are out: they are industry's wants, and a city does not shrink because a mill is short. The
basket splits in two for growth (Ben, 2026-11-10): the staples' fill is the floor, at one half,
and the upper rungs' fill is the bonus (below). A good the band does not make is never in the basket, because
the basket is era-masked as the bid is.

**Growth is a rate, anchored on Earth's history (Ben, 2026-11-10).** A centre's heads grow by a
natural increase each month, a twelfth of an annual rate, with fractional heads carried so a
small village still grows. The rate has two parts:

- **A base that falls with development.** The base is 3.0 % a year for a nation with no qualified
  workforce, falling in a straight line to 0.3 % for a fully qualified one (§ Qualification). This
  is the demographic transition, read from a quantity the nation already carries: educated
  nations have fewer children. The anchors are Earth's: about 2 % a year pooled in the 1960s,
  under 1 % in the nations that industrialised first, near 3 % in the ones that had not.
- **A bonus for consumer needs met.** The base is multiplied by one plus half the fill of the
  centre's rungs above the staples (§ The stratum ladder): clean water, medical supplies,
  consumer goods and the rungs above. A centre whose every upper rung is met grows half as fast
  again; one whose upper rungs are bare grows at the base.

The staples and habitability stay the floor. A centre grows only while its staples are at least
half met and its habitability at least one half; below either, it declines at 1.6 % a year, the
pace of the old step. Promotion's threshold, demotion, abandonment and razing read the headcount.
The rate and both its parts are shown on the centre's card, so the player can see what is
raising or lowering it. This rule is play's; the Era −1 history keeps its own growth.

Decline is asymmetric by design: **passive failure only shrinks a centre — it never destroys
one.** Outright destruction is a deliberate agent action (razing, in occupation), and it should
be rare because the occupier almost always prefers to occupy. **This rule is play's.** In the
history the centre follows its heads both ways and is abandoned below a village's worth (Ben,
2026-09-25; § Generation), and **play follows it too (Ben, 2026-09-25, NR-947; BL-1139,
centres abandoned in play)**: a centre whose population falls below a village's worth is
abandoned. **In play an abandoned centre is deleted, and its province merges into a neighbour
(Ben, 2026-09-26, NR-948):** it joins the adjacent province of its own nation whose centre is
nearest, the same join generation makes for a centre-less province (§ Generation), so the merged
province's centre is its capture anchor. **No ruin is kept (Ben, 2026-09-27, NR-952):** a province
with no such neighbour loses its centre and stands without one, held by its recorded holder and
taken as any province is, by a battle decided on it. That holds because a province's id is recorded
rather than derived from its tiles (`PROVINCES.md` § Two contracts), so neither the merge nor a
lost centre renumbers what a battle, a march order or a save holds. Abandonment is not razing:
razing stays a deliberate act and stays a tier.

**A razed settlement is a TIER, not an erasure** (Ben, 2026-08-25; BL-624, razed settlement
tier). Razing demotes the centre to the **razed** state: population zeroed, no labour, no
demand, no agglomeration — but the entity, its name, its tile, and its urban ground all
persist. Two consequences are the point: the province **keeps its capture anchor** (a ruin can
still be taken, so razing never deletes a conquest handle), and **rebuilding there is cheap** — the urban ground and the entity already
exist, so the ordinary growth pass re-settles a razed centre at a reduced gate rather than
anyone founding from nothing. A shrunk or razed centre reads as historied, not deleted. Razing
is a `corp_verb` under the ordinary command seam; no rival-AI grant covers it, so only a human
presses it today.

---

## Population demand

Each Tick, a population centre consumes a basket of goods drawn from the local market. The basket size scales with population level; the composition is:

| Good | Role |
|------|------|
| Food rations | Basic subsistence; shortage reduces population growth rate |
| Clean water | Sanitation input; shortage reduces habitability |
| Consumer goods | Discretionary welfare; shortage reduces workforce efficiency |
| Habitability goods | Amenity and services; shortage caps population growth |

Demand is supplied from the centre's catchment market. If demand exceeds local supply, the deficit is met by imports (via convoys, `SUPPLY.md`). Persistent unmet demand reduces habitability, which reduces workforce efficiency, which propagates as a production penalty — the first indirect feedback loop in the economy.

**The whole basket is one per-centre signal.** Each centre bids its basket into its catchment
market every tick, price-elastically (`inject_population_demand`, `MARKETS.md` § The clearing
tick). Clean water, consumer goods and medical supplies are tradeable `resource_type` values
(`RESOURCES.md` § Habitability goods); no nation-level substrate basket stands beside it.

**Demand ladders with scale** (Ben, 2026-08-25). The basket's *composition*, not only its size,
follows the stratum: higher strata consume up the value chain — a city pulls consumer goods, a
metropolis computers — so big centres are demand **endpoints** that give goods value from day
one, and the markets worth reaching.

### The stratum ladder — size, rungs, wealth, promotion (Ben, 2026-09-15)

Four rulings, taken on one form, make the direction above a mechanism.

**1. A centre's appetite follows its HEADCOUNT, renormalised.** A metropolis of five million is
not five villages. Basket volume is `heads × basket[r] × elasticity`, divided by one derived
constant — **heads per demand unit** — so the world's total household demand at generation equals
what the tier index produced. The rank-size rungs (10k / 50k / 200k / 1M / 5M) then give a
metropolis 500× a village's appetite instead of 5×, and big cities become the markets worth a long
haul. The constant is **derived, not picked**: the mean heads per scale point over the generated
centre distribution (on the generation weights 40/30/20/8/2 that is 239k heads over 2.02 scale
points, about 118k heads a unit), recorded with its derivation and re-derived whenever the rungs
or the distribution move. It is held fixed in play, so a growing city grows its market.

**2. The rungs are CUMULATIVE.** Each stratum keeps everything below it and adds a rung; nothing is
substituted away. Industrial band:

| Stratum | Adds |
|---|---|
| 1 | Staples — food rations, agricultural produce, water; automobiles (Ben, 2026-12-28) |
| 2 | Clean water, medical supplies; tobacco, spices, coffee (Ben, 2026-12-24) |
| 3 | Consumer goods; furs (Ben, 2026-12-24) |
| 4 | Refined fuel (Ben, 2026-12-11) |
| 5 | — (computers join at rung 2 once the Internet is held: below) |

**Computers join the rungs with the Internet (Ben, 2026-12-12).** No household buys computers until
its nation holds the Internet (Packet Networks, `tech/DIGITISATION_TREE.md`). From then they join
**rung 2** (Ben, 2026-12-28), so every centre of stratum 2 and up buys them, and the cumulative rungs
carry them up. Ben: *"Internet consumer demand should affect cities below stratum 5 also."* The basket row
names the key it waits on (`mechanic`) and the least centre scale it reaches (`min_scale`); a
centre of a nation without the key bids nothing for that row.

**Large cities buy artificial intelligence (Ben, 2026-12-28).** No household buys intelligence until its nation holds the
Space Colonisation technology that opens it to them; from then the large cities do. It is the first **grid good** a
household buys, so a city buys it only off its own market, where a Data Centre serves it (`RESOURCES.md` § Era goods).
The least centre scale it reaches, and its volume, are set when it is priced.

**Every settlement buys cars (Ben, 2026-12-28).** Most of a nation's settlements are villages, so a good
that waits for a town has almost no buyer. Automobiles join at rung 1 from the start of the campaign, by
headcount, enough that one Automobile Works selling at home pays back in about six years. They are a
gated row and never count toward a centre's growth.

**Luxuries are an everyday want (Ben, 2026-12-24).** Tobacco, spices, coffee and furs join the rungs by
headcount, beside the wealth-scaled craving (`MARKETS.md` § Demand channels, *Endemic trade*). Each grows
in one region only, so they are gated rows and never count toward a centre's growth: a town far from
where tobacco grows is not held back for want of it.

Rung volumes are measured against the recipe-margin anchor, not authored to taste. The ancient
band composes the same way over its own terminal goods (PROPOSED: charcoal and timber at 2, cloth
and ceramics at 3, planks and leather at 4, dressed stone at 5). Era decides the chain; stratum
decides how far up it a centre reaches.

**3. Qualification scales the UPPER rungs.** A nation's qualification fraction (§ Qualification) —
already seeded from how early it industrialised — multiplies the volume of rungs 4 and 5,
normalised to the world mean at generation. A qualified nation's cities buy more fuel and
computers than an equally large city in a nation that industrialised late. Staples and welfare
goods do not scale with it: a head eats whatever the nation's history. This is the campaign's half
of *wealthier nations leverage their wealth into production* (`../generation/INDUSTRIALISATION.md` § 2),
read from a slow, seeded quantity rather than from balances that swing every tick.

**4. The top rung raises the growth rate, and gates no promotion.** Promotion is a build
reached by headcount alone (Ben, 2026-11-25; § Promotion is a build). A met top rung raises the
rate the heads grow at (§ Growth, decline and razing), so supplying a city's top rung is still
how it reaches the next threshold sooner. Lower rungs keep their habitability effects
(`RESOURCES.md` § Habitability goods).

**Cultural weight composes on top** (`MARKETS.md` § Three properties the set has to hold, property
5 as amended): stratum decides which goods and how much; the culture of the heads weights each.

**And it ladders by ERA as well as by stratum (BL-640).** The basket is masked by era band exactly
as recipes are (BL-433's `era` field), and the omission was load-bearing: a basket authored in
industrial goods left an ancient campaign wanting three things, because the other half of it names
goods nothing in that band can produce. **An ancient household wants ceramics, cloth, leather and
dressed stone; an industrial one wants clean water, consumer goods and medical supplies.** The two
ladders compose — era decides *which* value chain, stratum decides *how far up it* — and together
they are what makes the household channel the sink for terminal artisan goods, which is what those
goods were authored to be. See [`MARKETS.md`](MARKETS.md) § Demand channels for the register this
belongs to.

What remains deliberately **unquantified**: the cost of living — how much it costs a head to live,
and which goods each stratum consumes in what proportion (§ Open items).

### Housing — a centre keeps its dwellings standing (Ben, 2026-09-24)

**A population centre holds a housing stock, and keeping it standing costs goods.** The stock is
sized to the centre's population; it wears at an authored rate every tick, and making good that
wear is an **upkeep draw of building materials** the centre bids for in its catchment market. A
centre that grows must also add stock, so growth itself is a construction demand. This is the
consumer MARKETS.md § The eight channels names in the Construction row — "centres as they grow" —
given a mechanism: a centre is a builder that never finishes.

**The basket is era-banded**, as the household basket is: the ancient band maintains its houses in
timber, stone, clay and planks; the industrial band in steel, dressed stone and ceramics beside
them. It is authored in data per band, so a band's basket names only goods that band makes. Steel
is the reason this exists: an industrial world whose iron ore and steel had almost no genuine buyer
(MARKETS.md § Three properties, the industrial census) gains a terminal sink that scales with how
many people live there.

**It bids, and it scales with the world** (MARKETS.md properties 1, 3 and 4). The want is
registered on the catchment market's demand whether or not the shelf can meet it, so an unmet
housing need prices its materials and calls forth the makers — a draw that could not do that
would only shut the economy down. It scales with population, so housing demand grows as the world
does rather than decaying into a fixed basket.

**Unmet upkeep shows, and only shrinks** (§ Growth, decline and razing; the systemic-force rule).
A centre whose housing is not kept up carries a visible **housing condition** below full; that
condition caps the centre's growth and lowers its habitability, and it recovers as supply returns.
It never destroys a centre and never zeroes it — passive failure only shrinks. A shortage has a
cause the player can see, read and answer by supplying the market; it is never a hidden term.

---

## Land use

Each tile has a **land use state**: undeveloped, extraction, urban, amenity, or infrastructure (`land_use_component`, `components.hpp`).

| Land use | Description | Effect |
|----------|-------------|--------|
| Undeveloped | No buildings; tile deposit present but unharvested | Ambient amenity value from habitable ground |
| Extraction | An extraction building occupies the tile | Deposit harvested; amenity reduced |
| Urban | Population development on the tile | Contributes to population centre size; deposit inaccessible |
| Amenity | Park, recreation, or green space designation | Habitability bonus; no extraction |
| Infrastructure | Port, launchpad, warehouse, etc. | Logistical function; no extraction |

Changing land use from undeveloped to urban or amenity permanently sacrifices the tile's extraction potential. Changing from extraction to urban requires the building to be demolished first. These transitions are deliberate and costly — there is no "undo for free."

The urban **cover** transform (TILES.md § Urban transform) is the tile-axis expression of the same rule: a tile whose non-extraction stack fills its cap is built over and takes no new extraction, while extraction already standing is grandfathered.

---

## Habitability and workforce efficiency

Habitability is a tile property (a float on `tile_component`, derived at generation — TILES.md § Data model). At the population level, habitability becomes a body-level aggregate: the scale-weighted mean habitability over the centres' tiles.

Body habitability affects:
- **Population growth rate** — higher habitability → population grows faster.
- **Workforce efficiency** — a body with high habitability produces more effective workforce per head.
- **Recruitment** — military units drawn from a high-habitability body are cheaper to maintain.

Habitability is raised by:
- Urban development on naturally high-habitability ground (grass, forest cover on sedimentary).
- Amenity buildings (parks, healthcare, services).
- Supply of habitability goods (food rations, clean water, consumer goods).
- Research unlocks.

Habitability is reduced by:
- High-hazard extraction tiles in the vicinity.
- Undersupply of food, water, or consumer goods.
- Active conflict.

**The feedback is live in `run_economy_step`** (`src/world/economy_system.cpp`): the scale-weighted body habitability mean drives a workforce-efficiency multiplier (BL-069, habitability efficiency), and centre growth is gated on met supply (BL-048B / BL-078, population growth).

---

## Qualification

**Workforce has a skill axis** (Ben, 2026-08-25; BL-613, qualification fraction). It is a
**ladder** (Ben, 2026-12-12): ordinary labour, then three qualified tiers — **technical**,
**advanced** and **expert**. Nation-grain deliberately: it reads as a national development level,
feeds road generation, and avoids per-centre bookkeeping the prototype does not need.

**One national score** (Ben, 2026-12-12). Each nation holds a **qualification score**: its stock
of trained people, counted in technical-worker equivalents. Every qualified head a building employs
occupies part of it, weighted by tier:

- **Tier weights.** A technical head occupies 1, an advanced head 2, an expert head 3.
- **A stock that a job holds, not spends** (Ben, 2026-12-13). Employing a qualified worker does not
  use the qualification up: the job occupies that part of the score while it runs, and the part
  frees again when the job stops. The score never drains by work.
- **A qualification lasts a working life** (Ben, 2026-12-13). Each month 1/480 of the score
  expires — a 40-year working life — as the trained retire. Expiry is the
  only thing that lowers the score.
- **The ceiling is the top tier times the workforce.** The score never exceeds 3 × the nation's
  workforce (its centres' labour, § The labour pool): every worker trained to expert.
- **A higher tier fills a lower job.** The score is one pool, so it does not know which tier a
  point was trained for; a tier is only the weight a job occupies at. A nation that schools hard can
  staff any depth its score covers.

**Held by the people, raised by schooling buildings and universities** (Ben, 2026-12-12; the
people's share settled 2026-12-13). Each month a nation's people train **replacements** for what
expires: the score gains 1/480 of its **opening score** (below), the level it seeded at. With no
building the score therefore holds its opening level for good; a nation that loses score above
that level drifts back down to it over a working life. On top of that, each completed schooling building adds a fixed score each month, and each
**university** (City+ only, § Strata gate buildings) adds more *and* produces research points (RP —
`docs/economy/RESEARCH.md`). Buildings are how a nation climbs above its history, and each one's
score persists, expiring like any other. The people are what keeps a nation without them where
history left it. The building rates are tuning dials
(`k_score_per_school_month`, `k_score_per_university_month` in `economy_system.cpp`).

**Occupied by complicated methods.** A recipe names, per tier, the fraction of its labour that
must be qualified at that tier (`qualified_workforce` for technical, `advanced_workforce`,
`expert_workforce`; together at most 1). A building's claim on the score is its labour request
times the tier-weighted sum of those fractions. Claims clear by the wage rule (§ Contention),
before the ordinary pool: a claim the score cannot cover runs partial, and the building's labour
grant is the product of the two. A recipe may mix tiers: precision work takes advanced workers
beside technical ones. The ladder follows chain depth (Ben, 2026-12-12): the opening's mid-chain
processors (steel, copper, silicon, the refineries, power plants) want a technical share; the
deep-chain fabricators want more; computers and spacecraft assembly add an advanced share; the
expert tier is for the later ages' goods.

**Seeded from history.** Era −1 industrialisation timing sets the nation's opening **qualification
fraction** (below): early industrialisers open qualified, late ones raw. **On a generated world the
timing read is the polity's own industrial crossing year (Ben, 2026-10-03)**, the one the sim
records: the earliest crossing among the polities holding the nation's regions sets the base, and
the share of its regions held by a polity that crossed adds breadth; a polity that never crossed
reads as never industrialised. The regional furnace flags are never lit on a generated world, so
reading them would tie every nation at the floor and no Highway would ever qualify. **The opening
score scales with history** (Ben, 2026-12-13; floor lowered 2026-12-14): a twentieth of the
ceiling, plus 0.6 of the ceiling times the history fraction — 0.05 + 0.6 × fraction of 3 × the
workforce. A nation that never industrialised opens low, at a twentieth of the ceiling, so it grows near
the raw birth rate (§ Growth, decline and razing); one that crossed early opens at up to 0.65. The two constants are tuning dials (`k_qualification_open_floor`,
`k_qualification_open_history` in `economy_system.hpp`).
**The retired corporation focus read a different scalar** (Ben, 2026-10-23, retiring the
corporation; `docs/generation/CORPORATION_GENERATION.md` § Pass 2): a region's own furnace year
against the world median of those years — on a generated world that median is 0, so focus takes
its never-industrialised rung while qualification reads the polity crossing.

**The qualification fraction is the share of the workforce that is qualified** (Ben, 2026-12-12:
"technical-and-above share"). It is the heads the score employs at any tier, plus the unoccupied
score counted as technical heads, over the nation's workforce, at most 1. It is what population growth's base reads (§ Growth, decline and
razing), what scales the upper rungs (§ The stratum ladder), and what road generation ranks
(`docs/economy/LOGISTICS.md` § Roads).

**The ladder is public** (Ben, 2026-12-12). Each nation's qualified heads by tier — the heads the
score employs at technical, advanced and expert, as counts and as fractions of the
workforce — and its spare score are public, as GDP is (`docs/politics/NATIONS.md` § GDP). GDP says
how much a nation makes; the ladder says how complex what it makes is.

- **Scales generated infrastructure.** A low-qualification nation generates fewer, lower-tier
  roads (`docs/economy/LOGISTICS.md` § Roads; BL-618, roads scale with qualification).
- **Stays with the nation.** Migration never crosses a border (§ Migration), so a nation's score
  moves only by its own schooling and use.
- **Learning by doing is not a source** (Ben, 2026-12-12). Workers gain no tier by working; the
  ladder is measured and tuned first.

## Migration

**Population moves between a nation's own centres** (Ben, 2026-08-25; BL-617, population
migration; **narrowed to the nation, Ben, 2026-12-06**). Growth is not purely local: each month a
deterministic flow moves people from a nation's less attractive centres toward its more attractive
ones on the same body, attractiveness read from habitability and the clearing wage of the centre's
own province (§ The labour pool). **Migration never crosses a nation's border**, at any stance:
people do not leave one nation for another. It is how labour reaches a short-staffed province —
labour itself does not cross a province border (§ The labour pool), but a province that pays more
draws people into its centres over the months.

**Migration runs every month** (Ben, 2026-12-06: the quarterly pass was an error). People move
whole; a centre's monthly share below one person is carried to the next month, never dropped, so
a small centre migrates at the same calendar rate as a large one.

Qualification is a nation-grain score (§ Qualification), so migration inside one nation
leaves it unchanged; there is no brain drain between nations.

The strategic consequence, stated once: money stops being the only scarce input to growth.
Qualified labour, habitability, and province-anchoring centres are each a **non-purchasable
constraint**; migration moves people between a nation's own provinces, and a new centre is
founded by a build (§ Promotion is a build).

## Workforce model

What labour a body's population centres yield, how it is shared between nations, who wins it
when it is scarce, and what it is paid.

### The labour pool

**The pool's grain is the province (Ben, 2026-11-22).** A province's labour is supplied by the
centres standing in it and drawn by the producing buildings standing in it, so the Selection
band can say where a province's labour comes from and where it goes. The rule below — a pool per
`(nation, body)`, shared between nations by building count — is the model this ruling replaces.
There is no rural labour: every unit of supply comes from a centre. The pool's rules (Ben,
2026-12-06, BL-1745 (labour per province)):

- **Labour does not cross a province border.** A province's buildings are staffed only by its
  own centres; labour reaches a short-staffed province by people migrating into its centres
  (§ Migration).
- **A province's pool is its owner nation's.** Its centres' labour goes to that nation's buildings
  in the province; the building-count share between nations retires.
- **A province with buildings and no centre has no labour.** Its buildings stand idle until a
  centre is founded there (§ Promotion is a build).
- **The qualified pool stays national** (§ Qualification): a nation's qualified share is drawn
  across its provinces, not held per province.
- **The clearing wage is per province**, and it is the wage migration reads.
- **The border's cost is accepted** (Ben, 2026-12-06, NR-1351: "Accept, re-pin"). Fewer
  processors run when labour cannot cross a province border, and that drop is the honest cost of
  the border. No siting rule compensates: placers do not weigh a province's spare labour.

Workforce is a **pool**, not a per-building free parameter. The pool is held **per `(nation,
body)`** (Ben, 2026-10-23, re-subjected from the corporation) because labour does not cross
bodies without transport, and a nation's contention is local to where its buildings
sit. (An owner-wide pool was considered and rejected: it would let a labour surplus on
one body silently staff buildings on another, which the spatial economy must not allow.)
Each pool has:

- a **supply** — the total effective workforce available to that nation on that body,
  and
- a **demand** — the sum of the labour its buildings on that body want this Tick.

**Supply** derives from the body's population centres (BL-042, workforce supply derivation).
**Labour follows the people (Ben, 2026-11-25: "workforce units ... should just be a flat number
of people").** A fixed share of a centre's people works in industry — a twentieth
(`k_labour_share` = 0.05) — so a centre's supply rises and falls with its own headcount, not its
tier. A labour unit is **1,000 workers** (`k_workers_per_labour_unit`), and every player-facing
figure is written in workers, never units. A razed or empty centre supplies nothing. The share is
set so the world's labour total matches the scale table it replaced (1 / 3 / 10 / 30 / 100 units
for scale 1–5), about 0.05 units per thousand people over the opening's centres. A nation's share of that body supply is its share of the building count there; a body
with no centres falls back to the authored `world::workforce_supply` figure (default 3.0).

### Contention

**Contention** clears by **wage competition** (Ben, 2026-08-25; BL-614, wage competition). Uncontended
(`demand ≤ supply`), every building is staffed at request. Contended, scarce labour allocates **per building** — offered wage
descending, building id ascending on a tie, each building granted up to its demand until the
pool is spent — so the marginal building runs partial and those below it idle, superseding the
old uniform proportional scalar. The offered wage is `base_wage × (1 + wage_bid)`
(`building_component.wage_bid`, a per-building premium fraction — the first-cut dial, data-only,
no UI yet; NR-629 flags the shape for overturn). The pool aggregate `min(1, supply/demand)`
survives in `economy_report.workforce_contention` as the report figure; the per-building grant
is `economy_report.building_labour`. A recipe's **qualified** requirement (§ Qualification,
BL-613) clears against its national pool by the same rule, before the ordinary pool; a building's factor is the product of the two grants. Every grant is then multiplied by
`workforce_efficiency(hab)` (`src/world/workforce.hpp`, BL-069 workforce efficiency): full
labour at habitability ≥ 0.6, ramping linearly to 0.5× at 0. Effective workforce =
`workforce_assigned × grant`. A nation that over-builds relative to its labour force must
outbid itself and its neighbours, so labour scarcity is priced instead of silently averaged. The
player never hand-assigns headcount; they express intent and the pool resolves it.

**Soldiers come from the nation's people, not the labour pool (Ben, 2026-10-30, 2026-12-20).** A
base makes recruits by taking heads from every town the nation holds, in proportion to its people,
up to a share of the whole (`../military/MILITARY.md` § Recruits), so a mobilised nation's labour
shrinks a little everywhere. Building counts
lean on available land (§ Land use, the province ceiling), not on the pool alone.

### Wages

Wages are paid from the pool's **effective** (allocated) workforce, not the requested
target — a throttled building pays for the labour it actually used — and **at the offered
rate** (BL-614, wage competition): a building that outbid its siblings for scarce labour pays
the premium it offered. The expression itself is [`FINANCE.md`](FINANCE.md) § Building
operating cost. `wage_bid` is the first-cut wage dial — a per-building premium fraction (`building_component.wage_bid`, default 0, data-only, no UI;
NR-629 flags the shape for overturn). `base_wage` is an authored constant; wage *level*
tracks body habitability and population pressure (higher demand for scarce labour raises
the clearing wage), and the unit wage reference that anchors it is BL-544 (unit wage
reference).

The data the pool model reuses, and must not retrofit: the `workforce_assigned` field,
`market_component.demand`, and `tile_component.habitability`.

---

## Region demography

Above the centre, the Era −1 ladder carries **region-level demography** (BL-273, region
demography): `src/world/settlement.{hpp,cpp}`'s `region` struct carries `population`,
`last_demography_year` and `manpower_stock`, driven by `advance_region_demography`
(integer-fixed-point logistic growth toward `region_carrying_capacity(farm_q)`, plus
war-pressure drawdown), `resolve_plague_event` (a checkpoint-eligibility draw reusing
`resolve_checkpoint` from `planetology.hpp`, per BL-217's reuse rule — severity uses a
grid-proximity connectivity proxy rather than the full logistics/trade graph, a noted
simplification), and the manpower budget triple (`manpower_ceiling` / `replenish_manpower` /
`raise_manpower` — a bounded fraction of population that depletes, self-limiting rather than
capped by fiat). Every rate is a `_q` thousandths quantity — no floats in a gate path.
Verified by `tools/verify/demography_harness.cpp`.

Region demography is self-contained at the region level, and carries the **urban record**
alongside it (§ Generation): the cities a region holds, the heads living in them, and the
count history has destroyed there. On graduation to the campaign era that record is the source
both the centre **count** and the **scale distribution** draw from (§ Generation; BL-610,
centres from demography; BL-766, population map early) — density is a consequence of the
simulated history, not a divisor or a weighted draw. It also aggregates into each nation's opening qualification
fraction (§ Qualification).

---

## Open items

- **The wage a head needs is unquantified** (Ben, 2026-08-25). § The stratum ladder settles which
  goods each stratum consumes and how volume scales; the rung volumes are measured, and what a
  head must earn to afford its basket stays open, coupled to BL-544 (unit wage reference).
- **Whether households buy power.** Power is a bought good for buildings (`PRODUCTION.md`
  § Power); a household rung for it is natural and unasked. Large cities buying intelligence, the other
  grid good, does not settle it.
- **Wage-clearing detail.** BL-614 (wage competition)'s first cut answers both of its own
  questions provisionally, flagged for overturn (NR-629): the dial is **per building**
  (`wage_bid`, § Wages), and the qualified pool clears **by the same wage rule, before** the
  ordinary pool, a building's factor being the product of the two grants. Whether the dial
  should instead be per body, or a derived clearing wage, stays open on the item.
