# Project Io — Generation Strategy

> **Settles:** which generation doc owns which question, and in what order the passes
> compose · what each pass hands the next · what economic premise the campaign start is
> derived from · what a world descriptor carries · which passes the player may watch ·
> where real history may be borrowed from, and where a name may not.
> **Not here:** what any single pass computes — each subject doc settles its own ·
> what the world does once generation ends.
> **Confused with:** TILE_GENERATION.md, PLANETOLOGY.md, ../lore/HISTORY.md.
> *Start here when the question spans more than one generation doc.*

This document is the **map of the generation layer** — the strategy that ties the
per-subject generation docs together — and the home of the **economic premise** the whole
campaign setup derives from. Each subject below has its own authoritative doc; this one
summarises how they relate and records the cross-doc decisions that no single one owns.

The subject docs:

- **`PLANETOLOGY.md`** — the body-level history pass: generated atmosphere/chemistry and a
  simulated abiogenesis/evolution history, ahead of tile generation, in the spirit of Shadow
  Empire's Planetology phase. It *derives* each `body_profile` rather than hand-authoring it.
- **`CONTINENTS.md`** — the plate-drift pass: plates derived from Planetology's Engine output,
  feeding a height bias into the tile pipeline's Pass 1.
- **`TILE_GENERATION.md`** — the procedural tile pipeline (terrain, ocean, deposits) per body.
- **`COLONISATION.md`** — the opening span of the ancient pass: how people spread out of the
  cradles into empty ground, what gates them, and which culture arrives where. A diffusion with
  no actor and no infrastructure; `MILITARY_HISTORY.md` is its violent sibling.
- **`PROVINCES.md`** — the partition of every body's tiles into small spatial cells, the grain a
  battle, a unit position and a building ceiling are measured in.
- **`NATION_GENERATION.md`** — Voronoi territory placement and nation profiles over the tile map,
  driven by the pre-national history ladder.
- **`../lore/HISTORY.md`** — the institutional history ladder: *why* the campaign world is
  market-based and non-hegemonic. **The campaign epoch is 1960 (Ben, 2026-09-08), and `epoch_year`
  names a calendar and nothing else — never a history (Ben, 2026-09-18; `INDUSTRIALISATION.md`),
  and not the recipe band either (Ben, 2026-09-24, superseding the 2026-09-18 reading in which the
  epoch named the band): generation reads no epoch, the band is derived from the history's own
  industry state at the 1960 fold (§ The world descriptor, `epoch_year`), and 0 CE is the same
  world dated 0 CE** — § Pass 2 is the economy
  pass owns the calendar, and the clock rebases at the handoff (`../economy/ERAS.md`) — and
  generation runs a stepped pre-campaign history whose span § Pass 2 is the economy pass states
  (3,600 years, 2400 BCE → 1200 CE, divided at 400 BCE — Ben, 2026-09-09), followed by the
  Exploration span, 1200 → 1660 (`EXPLORATION.md`). Stages 5–6 (the energy transition and
  saturation) fall *past* the epoch entirely and are DLC-era material (BL-223, averted rupture,
  owns their reshaping).
- **`CORPORATION_GENERATION.md`** — industry generation: what a nation's ground opens with — charters, placement, focus and opening stock (the corporation it once covered is retired, Ben, 2026-10-23).
- **`GENERATION_LEDGER.md`** — the tuning surface that explains *why* a tile generated as it did.

Generation runs, in `make_hard_coded_world` (`src/world/hard_coded_world.cpp`), in this order:

```
body names → planetology → continents                   (every body, up front)
tiles                                                    (Cinder)
tiles → rivers                                           (Kepler, the homeworld — homeworld only
                                                          from here to the province line)
  → history ladder → creeds → settlement → migration time-lapse
  → history sim, Empires span (2400 BCE → 1200 CE)       (one call)
  → history sim, Exploration span (1200 → 1660)          (whenever Empires ran)
  → history sim, Industrialisation span (1660 → 1960)    (whenever Exploration ran)
  → markets standing at the close (one per `region::has_market`)
  → population centres → nations → national character
  → grudge sentiment → national tariffs → national coverage centres
  → centre naming → urban land use
  → history merge → provinces → anchor centres → roads
  → industry (the charter walk) → market carving → endemic demand
tiles                                                    (Selene, then the asteroids)
laws → provinces (every other body) → province holders → garrisons
```

The order is one cursor's, and the wizard's rounds cut it at its joints — the Life gate, then
each span's close — so a round's worker resumes the previous round's close rather than rebuilding
from the seed (§ What crosses each handoff).

**The search and the settle are the ladder's last act, not the app's (Ben, 2026-09-24, superseding
the 2026-09-15 reading in which the app ran them after the worker returned).** When
`make_hard_coded_world` returns inside the Industrialisation round's worker, the same worker runs
**phase 6 — the landscape search** (`search_landscape`; the winning candidate's buildings
*are* the opening economy, each owned by its ground nation) and then the **settle**, phase 6's single validation run of the
winner (`../economy/ERAS.md`; BL-978, warm start retired, owns the settle). Both live in one
`world/*` function, `finish_campaign_world`, which holds everything that finishes a world for play:
the world halves of setup (the genesis history, the survey states), the recipe band read from the
history (§ The world descriptor, `epoch_year`), the default recipes, the stockpile budget, the
search, the winner applied, the recipe pass and the twelve-tick settle — whose tick body is the
one function every harness runs too. The recipe registry it bands is a copy loaded from Lua on the
main thread before the round launches; Begin adopts the banded copy with the world. Begin's cold
path — the menu's Begin with no wizard, or `--autostart` — makes the same call in the same order
after the same build, so an adopted world and a cold build open on one state hash, and Begin
pressed while the round's worker is still running **waits on it** rather than building a second
world. What stays at Begin is presentation and the seat: the epoch formatter, the
zoom and frame, the tech tree and persona bench, the balance series from filed returns,
`take_seat` and the clock rebase (`../ui/STARTUP.md` § Handoff). The round's record lands at the
1960 close and plays back while the worker builds this tail behind it, captioned by the step under
way — "Placing buildings", "Settling industry" — never a blank wait (`../ui/STARTUP.md`
§ The wait, then the lapse). The settle keeps its meaning from
`../economy/ERAS.md`: thirty-six monthly ticks with no calendar meaning, and the clock rebased at
Begin. The serve path adopts the searched and settled world; the verify path opens on the
unsearched seed-candidate world, so a golden reads generation alone.

### The world budget (Ben, 2026-11-12)

**A world reaches play in under 60 seconds, from seed to seat, on the cold path** — the menu's
Begin with no wizard, which hides none of the work behind rounds the player watches. The budget
covers the whole ladder above and `finish_campaign_world`'s tail, and it is read on the largest
curated worlds, not the median one: a seed that opens slowly is the one a player remembers. It is
spent by measurement, step by step (`tools/verify/gen_step_costs.cpp` reads each captioned step);
a step that cannot say what it costs cannot be cut. The wizard's own waits (`../ui/STARTUP.md`
§ Round 6) stay as they are and sit inside this budget.

The three simulated passes — two polity spans and one economic settle — are § Three passes of
simulated history; `../lore/HISTORY.md` owns the polity spans.

A body's atmosphere/history precedes its plates; plates precede its terrain; deposits exist
before territory is drawn over them. On the homeworld, population centres are placed **after the
Era −1 sim and before nations** — after, because the sim has grown, warred and plagued the
regions' populations, so the centre count and scale distribution are the history's *consequence*
rather than a land-area divisor and an authored draw (BL-610, centres from demography); before,
so the substrate-density pass can read them. The history ladder runs **before**
`generate_nations` because it *drives* the seed budget, and Stages 1–2 of the institutional
history are recorded **after** — they name and count nations that did not exist a moment
earlier. On the homeworld the **province partition runs before roads** (Ben, 2026-08-25;
BL-623, provinces before roads — overturning the 2026-08-21 roads-bind-provinces input): the
partition reads rivers and urban transforms but **not** roads, every settlement-less province
is then given its settlement, and only then are roads stamped — over the *complete* settlement
set, so every anchor founding joins the lattice like any village. Industry is placed after
roads and before markets, so placement reach reads the real network and the market carve can
read what stands where. On every other body the partition still runs last. Each pass sits
under its own seed offset so it perturbs nothing above it. All passes are **deterministic**
from the campaign seed.
Within the tile-generation layer, the six-pass core stays fixed and every extension lands as a
**sibling pass** reading the shared `generation_record` rather than growing the core pipeline
(settled 2026-07-21, BL-051, generation-record sibling passes).

---

## The economic premise

The campaign opens on a **saturated, earth-like economy**. The home world's broad industrial
base — the bulk of ordinary extraction, processing, and manufacture — is **owned and run by the
nations whose ground it stands on** (Ben, 2026-10-23: *"We can remove the corp/company layer
entirely. Just have nations building their own buildings"*). There are no background corporations
and no companies; every building is its ground nation's, in every sector
(`../politics/NATIONS.md` § What a nation owns).

**Real buildings, not an injected substrate.** Every building generation places produces and
consumes through the ordinary economy tick. There is no per-capita demand basket or abstract
nation-level supply capacity injected into market arrays; every unit of supply and demand has a
building behind it. Generation is **calibrated, not authored**: the landscape search spends each
centre's charter budget (`INDUSTRIALISATION.md` § 1), so density follows where capital accumulated
rather than a count picked per world. Every non-player nation, major and minor, runs its buildings
through one scored-utility build layer (Ben, 2026-10-23; `../ai/AI_OPPONENT.md` § 11). The markets
they feed are **resource-carved** (BL-096, resource-carved markets): a nation's territory fractures
into more markets where its tradeable-resource concentration is high and folds into a neighbour
where it is barren. That keeps the premise — a saturated base the player builds into — while
making it a legible opportunity surface rather than an inert price floor.

**The player is a major nation that builds its own buildings** (`../CONCEPT.md` § Player identity).
Its economy grows only by its own builds, and only on its own ground; nothing builds there for it.
The specialist premise — a player competing as one focused slice of the chain, beside a background
it does not own — retired with the corporation (Ben, 2026-10-23). The opening industry on the
player's ground is placed exactly as a rival's is (`CORPORATION_GENERATION.md` § Pass 3).

**Market co-generation** (BL-132, market co-generation). Three rules on top of the nation-carved
market model, each reading the previous rather than replacing it: (1) population centres weight
their placement toward nearby extractable-deposit richness, not adjacency to an existing centre
alone — population spawns near rich resources. (2) A market's site is a static
resource↔population **trade-flow proxy**: since live trade routes do not exist at generation
time, each market centres on the strongest nearby pull toward a rich deposit within a bounded
radius of its anchoring population tile, rather than sitting exactly on that tile.
(3) **Industry generates before markets.** As ruled, the nation-carving gate's concentration term
factored how many distinct corporations held an asset in a territory, so a commercially contested
territory fractured into more markets. With every building its ground nation's (Ben, 2026-10-23),
a territory has one owner and that term has no subject; what, if anything, replaces *who is
competing there* as the second signal is open. Nations remain the carving actor.

---

## Asymmetry is the deliverable (Ben, 2026-08-31)

> *"There is no reason that every start needs to be equally good and fair… If we send some of this
> work into generation, we should be making rules that encourage a level of asymmetry."*

`docs/economy/MARKETS.md` § Three properties, 4 and 5, settle the demand side: every resource needs
a path to a terminal sink, terminal demand follows population and is therefore universal, and
supply is regional. What that leaves to generation is the **shape of the supply asymmetry**, and it
is a deliverable rather than a side effect.

**The enemy is UNIFORMITY, not self-sufficiency.** Two failure modes, and they look opposite while
being the same defect:

- Every region can close its own chains → no region needs another → trade has no reason to exist.
- No region can close any chain → every region is dependent in the same way → the dependency
  carries no information, and one trade route is as good as any other.

Both are *flat*. A world is interesting when regions differ in **what** they can close and **how
much** of it — one rich in ore and starved of food, one that can feed itself and make nothing, one
that happens to hold a whole chain and is therefore worth taking.

**The measurable is CHAIN COMPLETENESS, and the target is its SPREAD.** For a market or region, the
fraction of the chains terminating there that can be sourced within reach. Generation is answerable
for the *distribution* of that number across the world — wide, with real tails at both ends — and
answerable for nothing at all about any individual region's value. No start is clamped up to
viability or down to fairness.

**One exception: a nation's plant, chest and army (Ben, 2026-11-02; minors Ben, 2026-12-20).** Every
major opens on the same kit, treasury and army, and every minor on one smaller kit with the same
treasury and army (`CORPORATION_GENERATION.md` § A major's opening kit, § A minor's opening kit). A major's start is
asymmetric through its land, its population and the strength of the nations bordering it. The supply
asymmetry this section asks for is untouched: deposits stay regional, and each kit's slots
substitute to what the ground holds.

That is the same discipline the rest of this document runs on: a stage is a **deterministic
consequence of upstream scalars, not a roll**. The machinery to produce the spread already exists
and is not yet being read as an economic instrument —

- `planetology_state::endowment`, the per-resource deposit multiplier per body, where **0.0 means
  the body cannot carry that resource at all** (`PLANETOLOGY.md`);
- the endemic goods' **latitude band × longitude sector**, which already makes a cash crop a fact
  about one region rather than about a world;
- the six-pass tile pipeline's terrain and deposit passes (`TILE_GENERATION.md`), which decide what
  ground is where.

What is missing is not a mechanism but a **read**: nothing currently measures chain completeness,
so nothing can say whether a generated world is flat or varied. Until something does, asymmetry is
an intention rather than a property, and a tuning change to any upstream pass can quietly flatten
the map without a single check going red.

**A note on fairness, so it is not re-litigated.** An unequal start is not an unfair one here. The
player is one major nation among several in a world none of them chose, and the campaign's shape —
`docs/CONCEPT.md` § Stagnation as loss — already treats falling behind as progressive rather than
terminal. A generator that made every start equivalent would be answering a multiplayer-ladder
question this game does not ask.

### The asymmetry is POLITICAL as well as economic (Ben, 2026-09-10)

> *"Really I want to see polities be eliminated and empires to form, before collapsing back
> into those smaller polities - with some surviving as larger kingdoms."*

Everything above this line is about the **supply** asymmetry — what ground holds, and how
unevenly. This ruling extends the same claim to the **political** map the Era −1 pass hands
forward, and it is the same argument: a world of equal polities carries no information, so one
trade route, one border and one rival is as good as any other.

**The stated arc has four moments, and they are ONE claim, not four dials.**

1. Polities are **eliminated** — a defeat can be terminal.
2. **Empires form** — some polity grows materially beyond an even share.
3. They **collapse back** — an empire is a phase, not an end state.
4. Some fragments **survive as larger kingdoms** — the wreck is uneven, not a reset.

**Conquest that does not COMPOUND satisfies none of them, however much of it happens.** That is
the distinction this ruling turns on, and it is not a volume question: a world can run hundreds
of conquests per era and still end the shape it started, because each transfer is independent of
the last. What the arc requires is that holding ground makes the next conquest EASIER — so that
success accumulates into an empire, and the loss of it accumulates into a collapse.

**The measurables already exist and are reported by `history_sweep`** — eliminations, largest
share, peak share, and BL-767's rise/peak/fall shape. As with chain completeness above,
generation is answerable for the **distribution** across a spread of worlds and for nothing at
all about any single world. **A peaceable world is a legitimate outcome** (Ben, 2026-09-10) —
what is illegitimate is a spread in which the arc never appears anywhere.

No target number is set here, deliberately. A threshold picked before the spread is measured is
the fixture-fitting this section exists to prevent.

---


**The first sanctioned exception: the two nation counts (Ben, 2026-10-10).** The player sets how many
nations a world ends with and how many of them are majors, and both are always hit
(`NATION_GENERATION.md` § The nation count is a target). The exception is narrow by design. It names
two counts, not a shape: which nations they are, where they lie, how rich, how armed and how unequal
stays the world's. And a count is hit by events the history already knows — conquest, release, a
minor raised to a major, a major folded into another with its ground and buildings — never by deleting or relabelling a nation, so
even the exception tunes forces and records a cause.

### History patterns — three targets, two leans (Ben, 2026-10-10)

**The second sanctioned exception.** Five patterns are written into the history on purpose, because a
history worth reading has them. Real history is the mechanism reference and never the name source:
the patterns are named for what they do.

| Pattern | Round | Strength | What it is |
|---|---|---|---|
| **The rise and fall** | Empires | **always** | Early in Empires one realm grows to the largest share of its world through successive victories, then breaks down within a set window — through breakdown and secession, never by fiat (`CIVILISATION.md` § How an empire actually falls) |
| **The late culture** | Culture → Exploration | **always** | One distant culture develops slower, held back by its isolation, and is colonised in Exploration (`EXPLORATION.md` § A colony is a subject) |
| **The world war** | Industrialisation | **always** | A war that costs population, industry, roads and ports, and treasuries, so the world redevelops before 1960 (`INDUSTRIALISATION.md` § A world war in every world) |
| **Civil war** | Empires | lean | A realm splits and its halves fight; soldiers die, and a famine and displacement mechanism of its own takes civilians (`MILITARY_HISTORY.md` § Armies are distinct from population) |
| **Revolution** | Industrialisation | lean | Disparity read after Exploration; a splinter takes a whole nation (`INDUSTRIALISATION.md` § Revolution) |

**They are fixed by design, not player-set (Ben, 2026-10-10).** Every world carries the three targets
and the two leans; the setup round carries only the nation counts. A target is hit as the counts
are: a lean conditions the passes, then reconciliation closes any gap with the history's own verbs,
each recorded with a cause. **The backstop escalates the lean in-world (Ben, 2026-10-12):** where a
target pattern's lean misses, it is pressed harder in bounded steps until the pattern's detector
passes, each step a recorded cause. A lean makes a pattern likely and promises nothing.

**Every pattern is tracked (Ben, 2026-10-10).** Each pattern has a **detector** — a predicate over the
history record that proves the target was hit and names the polities it touched. The detector is
both the gate and the record: the polities it names carry a **pattern tag** into the nation they
fold into — **a realm that ends passes its tags to whoever ended it, and a successor carries its
parent line's (Ben, 2026-10-12)**, so a pattern reaches the nation even when its realms died before
1960 — and the nation selection card shows those tags, a short timeline of the nation's key
events, and a link into the History ledger filtered to that nation (`../ui/STARTUP.md` § The seat).
A world's history is told, as the Empires round's causes already are; it is never narrated over.
## The world descriptor — seed + generation parameters

Generation is driven by a small **world descriptor** (BL-114, world descriptor) — a master
**seed** plus a `world_params` struct — chosen on the wizard's setup round (`../ui/STARTUP.md` § Rounds) and threaded
through `make_hard_coded_world(world_params)`. Same descriptor → identical world on a given
binary; this is the reproducible key the setup screen surfaces (with a dice-randomise and a
copyable readout). The descriptor lives in the app, **not** the `world` struct, so it stays off
the world's serialisation seam; the save file records it so a load rebuilds the same world.

**`world_params` fields and how each maps onto the generators:**

| Field | Maps to | Cost |
|---|---|---|
| `seed` (`uint32_t`) | XOR-folded into each **per-body seed literal** (`params.seed ^ 0xC1D0001u`, …). Seed `0` yields the bare literals, so the **default descriptor is the reference world**. | cheap |
| `abundance` (`sparse`/`lean`/`standard`) | A **deposit-density scalar** applied as a pure post-multiply in `generate_body_tiles` Pass 6 (`0.40` / `0.65` / `1.00`). Consumes no RNG, so `standard` (1.0) is bit-identical to the unscaled surface. | cheap, isolated |
| `epoch_year` (`int64_t`) | The campaign epoch, 1960 by default: the calendar the clock rebases to at the handoff, applied after generation, and nothing else. Generation reads none of it, so every epoch builds the same world — the arc that once keyed on it is retired (Ben, 2026-09-18). It does **not** name the recipe band: every nation opens on the industrial band and at the same tech level, whatever the history (Ben, 2026-10-10, overturning NR-929; `../economy/ERAS.md` § Where the ladder starts). Epoch 0 is retired (Ben, 2026-09-25, NR-920). | cheap |
| `prehistory_years` (`int`) | The era's **scope knob, not a tuning dial**: any positive value runs the year-tick history sim, `0` skips it, which is how harnesses that do not test the era avoid paying for it. Not a span length — the spans are the fixed years below. Part of the params, so determinism is untouched. | the most expensive pass |
| `empires_start_year`, `empires_stop_year`, `exploration_stop_year`, `industrialisation_stop_year` (`int64_t`) | The spans' own calendar: 400 BCE → 1200 CE → 1660 → 1960 (`CIVILISATION.md`, `EXPLORATION.md`, `INDUSTRIALISATION.md`). Fixed years, never derived from the epoch; a harness binds a shorter span by moving one. | — |
| `exploration_sim_enabled`, `industrialisation_span_enabled`, `resume_seeds_corridor_tier` (`bool`) | Which spans run and how a resumed span reopens its corridors — on by default; off builds the legacy arcs instruments pin. With the history seeds, these choose the history, so the save records them. | — |
| `era_seed`, `span_seed[4]` (`uint32_t`) | The history's own seeds, beneath `seed`, so the same ground can be played through twice and come out differently without redrawing the star or the surface (Ben, 2026-09-09). One seed per span — the migration, Empires, Exploration, Industrialisation — each folded additively into its own span's seed, so all-zero is the reference history and `era_seed` stays as the legacy term beneath them (Ben, 2026-09-24). A reroll of a wizard round moves that round's seed and nothing else, which is what lets the round resume from its predecessor's close (§ What crosses each handoff). Part of the params, so the save and the seed library record them. | cheap |
| `body_count` (`int`) | **Reserved.** The body set is hand-authored prototype *profiles* (hot inner planet / homeworld / moon / metallic asteroid — their **names** are generated per seed, BL-257, body naming); a true count knob needs the generator to synthesise variable body profiles. The field exists so the descriptor is forward-shaped. | heaviest |
| `preferences` (`world_preferences`) | The New World wizard's input: eight **leans** (`any`/`low`/`mid`/`high`), resolved against the seed by `resolve_preferences` with reject-and-reroll until the homeworld clears the strict Earth-like floor. Preferences, not parameters — see `PLANETOLOGY.md` § Preferences, not parameters. | cheap |

**The nation counts are targets the setup round sets (Ben, 2026-10-10).**
The player chooses a total and a major target before the Life round; both are always hit, by a lean
on the passes and then reconciliation through the history's own verbs (`NATION_GENERATION.md`
§ The nation count is a target). Beneath the lean the mechanism is unchanged: seeds scale with
habitable land area, every nation below a minimum viable territory is absorbed
(`NATION_GENERATION.md` § Pass 1 / Pass 2c), and the seed budget is driven by the history ladder's
`fragmentation_q` (`nation_params_from_ladder`, `history_ladder.cpp`). This overturns the
2026-07-30 rule that the count is a consequence only and the screen carries no nations slider.

**Abundance honours the resource ceiling.** `standard` **is** the earth-like ceiling (1.0×); the
other tiers step *down* (`lean` 0.65, `sparse` 0.40) — there is no tier above Earth. Determinism
is verified headlessly by `tools/verify/world_determinism.cpp` (same seed → identical world;
different seed → different; `sparse < lean < standard`). The descriptor is also the natural
input to the Generation Ledger as a tuning surface.

---

## How the layers compose

- **Tiles** establish the physical reality: terrain, hazard, habitability, and resource
  deposits. Nothing downstream contradicts tile data — nations and their buildings are *placed
  onto* it.
- **Provinces** partition the tiles into the cells force and ceilings are measured in. The
  partition is grown from settlement and stopped by terrain and by national borders — no
  province holds tiles of two nations — and versions with generation (`PROVINCES.md`).
- **Nations** draw territory over the tiles. A nation owns every building on its ground and
  carves its resource-carved markets.
- **Industry** is placed on each nation's own ground: the landscape search spends every centre's
  charter budget as lean, focus-coherent sets of buildings owned by the centre's nation
  (`CORPORATION_GENERATION.md` § Pass 3, § Pass 6). The legacy corporation roster, the specialists
  and the background firms are retired (Ben, 2026-10-23).

---

## Visibility — which passes the player can watch

The **nation carve** and **corporate seeding** have a live surface on the loading screen
(`app_screen::building`, `app::draw_building_carve` in `src/core/app.cpp`), fed by the
atomics-only `generation_progress` sink (BL-305, loading-screen carve). The obvious follow-on
question — *which of the other passes happen invisibly?* — is answered here, walking the pass
map in run order.

Three verdicts are used. **Watched** — the player can see it happen, or can inspect its output
in-game. **Owed** — it produces something a player would want to see and there is no surface for
it; a real gap. **Invisible by design** — showing it would be noise, and its effect is legible
through what it produced.

| # | Pass | Surface | Verdict |
|---|---|---|---|
| 1 | Body naming | Every label in the game | Invisible by design — the output *is* the surface |
| 2 | Planetology, per body | Wizard stage folds + charts; History ledger | Watched |
| 3 | Continents / drift | Continent lens; biography lines | Watched |
| 4 | Tile generation, six passes | The planetary canvas; the wizard globe samples the real surface | Watched (outcome) / Owed (derivation — the Generation Ledger) |
| 5 | Rivers | River edges on the planetary canvas | Watched |
| 6 | Population centres | Population lens | Watched |
| 7 | History ladder, Stages 0–2 | Dated lines in the body biography | Watched (as text) |
| 8 | Creeds / pantheons | Biography lines; culture on regions | Watched (as text) |
| 9 | Settlement & industrialisation | `generation_report.settlement`; History ledger | **Owed** — regions are the anchors the carve grows from and have no map surface of their own |
| 10 | **Nation carve (Voronoi BFS)** | **Loading screen, live**; the national border band in play (`../ui/LENSES.md` § The Country lens has retired — national borders are chrome) | Watched |
| 11 | National character derivation | Nation detail in the Selection band | Watched |
| 12 | Exploration | Biography lines | Watched (as text) |
| 13 | Roads | Road tiers on the planetary canvas | Watched |
| 14 | Pre-authored homeworld installations | On-canvas buildings | Invisible by design — two authored stubs, not a generated fact |
| 15 | **Industry (placement)** | **Loading screen, live** — map markers + charter ledger | Watched |
| 17 | Market carving | Market lens; market ledger | Watched (outcome) / **Owed** (*why* a nation fractured into N markets is nowhere) |
| 18 | Prototype laws | Law panel | Watched |
| 19 | The opening industry | The Industrialisation round's close — the search that places it runs inside that round's worker (§ The eight phases), and the round closes on the winner's buildings | Watched (outcome) — the ranking itself is not a spectacle, § The two watched passes |
| 20 | The settle — twelve ticks on the winner | The Industrialisation round's caption ("Settling industry"), and the cold Begin path's bar | Partly watched — the caption is honest, but what the ticks prove is not shown |

Three owed items, none of them blocking: the tile-derivation ledger (designed in
`GENERATION_LEDGER.md`), a region surface and a market-carving explanation. Recorded here rather
than filed as items so the map stays in one place; promote from this table when one is picked up.

### The two watched passes (Ben, 2026-09-08)

The table above is honest about a structural gap: **everything after planetology is a bar.** The
wizard is the one generation surface that works — the player sets a lean, watches a globe resolve,
and understands what they chose — and it stops at phase 1. Phases 4 and 6 produce the two things a
player would most want to have watched, and neither has a surface.

They get one, in the wizard's own idiom (`../ui/STARTUP.md` § Rounds):

| Round | Phase | The moving object |
|---|---|---|
| **4** | **4 — The History** | A **2D map** in the globe's place, running a **time-lapse of 400 BCE → 1200 CE** (Ben, 2026-09-09) — the empire half of pass 1's 3,600 years; the migration half (2400 BCE → 400 BCE) is round 3's. Polity colour spreads, stalls, fractures. A **leaderboard** on the left ranks people share, land share, population and might (NR-876, 2026-09-15); the industry column joins on round 6 only (`../ui/STARTUP.md` § Rounds). |
| **6** | **6 — The economic substrate** | A time-lapse of 1660 → 1960 showing **cities industrialising**, **mass migration** and **decolonisation**, closing on **building markers and their charters** and the **market carve with its price field** (Ben, 2026-09-15; `INDUSTRIALISATION.md` § Part II). |

**Each round takes leans, per pass.** A lean names a *force*, is resolved against the seed like
any `world_preference`, and targets no outcome — the tune-the-forces-never-the-outcome rule of
§ Asymmetry is the deliverable is not relaxed for being player-facing. The setup round's two nation
counts are the player-set exception to it, and they are not leans; a major's opening kit is the
other (Ben, 2026-11-02), and the player does not set it. The wizard's standing
premise carries over unchanged: **you set conditions, you do not steer.**

**Round 6 shows the selected landscape, not the search.** Phase 6 scores candidates statically in
milliseconds and the ranking is not a spectacle; what the player watches is the winner being drawn.

**The search is Industrialisation's last act, spending its budgets (Ben, 2026-09-15).** Industrialisation
decides how much corporate capital each city holds and where; phase 6 decides which roster and
placement spends each city's charter budget viably, on the five terms below. Neither decides the
other's question (`INDUSTRIALISATION.md` § This phase sets budgets; the search spends them). And it
runs where the budgets were set: inside the Industrialisation round's worker, after the span closes
(Ben, 2026-09-24; § The eight phases).

**And the wait becomes the round.** The planetology rounds preview by re-running a cheap pure
chain per control move; the history sim cannot be previewed that way at any budget. So the history
rounds run the real pass *inside the round*, drawing as they compute. Ben, 2026-09-08: *a watched
wait needs no budget.* The obligation that replaces the budget is sharper, not looser — a watched
wait must be **worth watching**, and a round that shows a still globe for ninety seconds is worse
than the bar it replaced.

### Round 4's arc, and the levers that keep it multipolar (Ben, 2026-09-08)

**The shape the time-lapse must produce**, and it is an acceptance criterion rather than a
description: *origin → communication → conquest or diplomatic union → a stable dark age.* Reaching
1200 CE with plausible numbers and none of that shape is a failure of the pass, not of the surface
drawing it. **Asymmetry is completely fine and expected.**

**And it must be RAPID.** That pulls directly against a 4000-year span — `prehistory_years`
defaults to 400 today — so the span is a cost question answered by measurement before it is a
design question. If 4000 years cannot be had at watchable speed, the honest answers are a coarser
step or a cheaper step, never a shorter history quietly relabelled.

**The levers against a total hegemon.** BL-224's non-hegemony invariant is what these serve, and
each is a **force with a visible cause on the map** — never a term inside an actor, and never a
penalty that scales with a polity's rank (`../../.claude/rules/io-standing-rules.md`; Ben's
standing preference for systemic forces over agent handicaps):

| Lever | The force | State today |
|---|---|---|
| **Cultures in a region** | Ground of a foreign culture costs cohesion to hold and assimilates slowly, so conquest buys unrest rather than strength. | Partly built — `w_cult` and a per-region culture index exist in `history_sim.hpp`. |
| **Simple logistics** | Reach falls with distance from the seat along real terrain, so a campaign past reach cannot be sustained. This is what makes a strait or a mountain stall a frontier without special-casing either. | Owed. |
| **Communication** | Before a communication rung is reached, a polity cannot act on ground it cannot hear from — which bounds early growth by geography rather than by a cap. | Owed; it is also the second rung of Ben's own arc. |
| **Succession** | A large polity fractures on a leadership transition, weighted by cohesion. This is the dark-age rung, and `CIVILISATION.md` § How an empire actually falls owns the fall as network failure. | Owned by CIVILISATION.md. |
| **Strain** | Growth raises strain and strain caps growth; the accumulators already cross the pass 1 → pass 2 handoff. | Built. |
| **Balancing coalitions** | Neighbours' stance moves against the largest polity. | Owed, and the most dangerous of the six — it is one step from an agent handicap. It is admissible only as a **stance the player can read on the map** (`../politics/RELATIONS.md`), never as a hidden coefficient on the leader. |

**What pass 1 hands back (Ben, 2026-09-08).** *"The important part is that we take back
something useful."* Three things, and they are the reason the pass is worth 4000 years at all:

- **Grudges** — a directed, decaying ledger of who did what to whom, raised by named events with a
  place and a date. Directed because resentment is not symmetric; decaying because a 4000-year run
  would otherwise reach the epoch with every pair maximally aggrieved, which carries no information.
  It is an **input to sentiment** at world setup, not a fifth quantity beside the four
  `../politics/RELATIONS.md` already distinguishes.
- **Cultural mixes** — a region holds *shares* of several cultures, not one index. This is both the
  take-back and § Round 4's lever 1 made real: holding foreign ground shifts the shares slowly, so a
  conquest is digested over centuries and a fast conqueror is fragile rather than compounding.
- **The provinces each polity holds** — already the loop's output; the sim writes region ownership as
  it goes. What was missing was the *intermediate* states, which is what a time-lapse is.

**4000 years is NOT free, and the cost is one call site (measured 2026-09-08).** The span was
expected to be near-linear — the sim works on the region graph, the O(N²) neighbour build sits
outside the year loop, and the stepped decision clock already amortises decisions. It is not.
Per-year cost at 4000 years is **6–9× its cost at 400**, so ten times the years costs seventy to
eighty times the time.

**Reach is the whole of it**, at 66–86% of the run. `rebuild_reach` is a heapless O(N²) Dijkstra
from a polity's capital, cached — and the cache is a *single* shared slot. Every polity in a round
evicts the previous one's, so a cache written to survive until a capital moves does not survive one
iteration, and the run pays a full Dijkstra per polity per round. The region count then grows
*inside* the run as polities found new ground, so each later rebuild is more expensive than the
last. Both facts compound; neither is the span's fault.

`step_years` is the clean lever, at a true 1/step: it halves the cost and it also halves the
battles, so it trades fidelity, not waste. It is the fallback, not the fix.

### The scorer asks two more questions (Ben, 2026-09-08)

The campaign scorer today asks *can I take this region?* — and on empty ground the answer is
always yes, which is how one dead region came to be four thousand years of war. Two further
questions make the answer holistic rather than local:

**A. Can I keep it?** Not "can I reach it once", but can it be *held* — supplied, garrisoned,
governed at that distance. This is why **simple logistics and ancient roads are load-bearing rather
than flavour**: without a reach cost that falls off with distance over real terrain, holding is free
and the only limit on an empire is how fast it can walk. A road is then the thing that makes a
frontier *stay* where it is.

**B. Will others attack me for it?** A polity that advances rapidly, and especially one that empties
ground and resettles it, teaches its neighbours what losing to it means. They move against it out of
**fear of being next**.

**This is what makes the balancing-coalition lever admissible**, and the distinction is the whole
point. § Round 4's levers marked it the dangerous one, because a term that reads a polity's *rank*
and pushes back is an agent handicap wearing a diplomacy costume. Fear of annihilation reads a
**behaviour** instead — what this polity has actually done, to whom, on ground the player can point
at. It is an in-world cause with a visible history, which is exactly the bar the standing rule sets.
The grudge ledger is already the record it reads.

### Population is civilian, and armies are distinct from it (Ben, 2026-09-08)

**Stage 4 does not simulate total warfare.** Population is a **civilian** quantity — it grows and
thins on demography, habitability, famine and plague — and an **army is a distinct pool**, raised
from that population at a cost and tracked apart from it. Battles destroy armies. They do not
annihilate the people living on the ground.

**This dissolves the dead-region loop at its root rather than patching it.** The pathology in
§ Round 4's levers came from an *owned region with zero population*: no population meant no
manpower, no manpower meant no defence, and a permanently undefendable region outscored every real
objective forever. Under a civilian population that war does not consume, war stops producing empty
regions at all. A conquered region keeps its people.

**A region's defence reads the army standing on it**, not its population directly. So an undefended
region is a normal and *temporary* state — an army marched away, a levy not yet raised — rather
than a permanent property of dead ground. Walking into it is cheap exactly once, and the ground is
worth holding afterwards because the people are still there.

**And conquest transfers people, which is what culture shares are for.** The population that changes
hands is the population that must then be digested — so § Round 4's lever 1 gets its subject back.
An emptied region had nobody to assimilate, which is precisely why conquest had become free.

**Repopulation-by-settle survives, narrowed.** Ground can still be genuinely empty from plague,
famine or demographic collapse, and the existing `sim_verb::settle` resettling it — paid out of the
settler's own population, never minted — is the right answer there. What is gone is the *war* route
to emptiness, and with it the massacre-and-resettle fast path around slow assimilation. That worry
does not need a counterweight; it needs the model above, which is Ben's.

**What this asks of the scorer** is question A in a sharper form: an army is a thing you must
**raise, pay for and move**, so *can I keep this region?* becomes *can I keep an army there?* That
is what makes logistics and ancient roads load-bearing rather than decorative — reach is the limit
on where force can be sustained, and it is the honest brake on an empire's size.

### Turbulence is the parameter, and it is round 4's lean (Ben, 2026-09-08)

**What the player rolls for is historical turbulence** — worlds that arrive at the epoch with fewer
countries, or with more. That is the axis round 4's lean sets (`../ui/STARTUP.md` § Leans per pass),
and it is the clearest one the wizard could offer, because the player can *watch* it resolve on the
map they are being shown.

It **tunes forces and never clamps a count.** A turbulence lean moves the spread of culture
aggression, how sharply neighbours coalesce against a riser, and how fast reach decays with
distance. It does not target a number of nations: the setup round's targets do that, by reconciliation after
the leans have run (`NATION_GENERATION.md` § The nation count is a target; Ben, 2026-10-10,
overturning the 2026-07-30 emergent-nation-count ruling). BL-224's non-hegemony invariant survives
intact: inside the counts, a world that comes out fragmented or consolidated is an outcome.

**Culture aggression is where the tuning lands.** `polity::aggression_q` already exists, derived
from the culture's own `aggression_q`. Two archetypes are worth having and they are not the same
shape: one that **expands and incorporates** — absorbing the conquered into itself, growing large
and durable — and one that **cycles**, unifying, stabilising, fragmenting and re-unifying on a
rhythm. Those produce different turbulence signatures from the same engine, which is what makes a
spread of aggression profiles worth more than a single dial.

**A note the standing rules make necessary.** Both archetypes above are drawn from real history as
*mechanisms*, exactly as `../lore/HISTORY.md`'s ladder is. **What transfers is the mechanism; a
proper noun never does.** Nothing in the generated world is named after an Earth polity, and a
future session reading this section must not turn either archetype into a name bank — see § Real
history in, invented names out, which is not softened here.

**Research is not part of generation (Ben, 2026-10-10).** The history runs no technology tree,
earns no research and unlocks nothing, and every nation starts the campaign at the same tech level
(`trees/TREES.md`; `../economy/RESEARCH.md` § Who holds technology).

So the leaderboard ranks no research — its columns are people share, land share, population and
might (§ The two watched passes), with industry joining on round 6 only (`../ui/STARTUP.md`
§ Rounds).

**Two of the three owed items above are paid by this.** The region surface is round 4's globe;
the market-carving explanation is round 6's carve. The opening industry stopped being owed the same
way: the search that places it runs inside the Industrialisation round's worker and the round
closes on it, so the "runs after the worker" objection went with the worker split it named.

---

## Real history in, invented names out (Ben, 2026-08-03)

A standing constraint on every generation pass, stated here because it cuts across all of them.

**The design leans on real history deliberately, and should keep doing so.** The institutional
ladder (`docs/lore/HISTORY.md`) derives fragmentation, nation count and industrialisation timing
from a real causal sequence; the Era −1 sim (BL-271, Era −1 sandbox) was filed off "use Rome as a
sandbox"; the mil-sim (BL-272, unit/doctrine combat model) takes real constants. That is the
cheapest source of mechanisms that are known to work, and abandoning it would mean inventing
social physics from nothing.

**What transfers is the mechanism. What never transfers is a proper noun.**

| Transfers | Does not |
|---|---|
| How a charter makes a promise enforceable | "The Hanseatic League" |
| How a growth front stalls at a strait and leaves an exclave | "Sicily" |
| How an inland sea concentrates littoral power | "The Mediterranean" |
| Plausible hegemony-formation speed, campaign-season length, supply radii | "Rome" |

Every generated proper name — nation, region, population centre, body, person —
is **sci-fi / fantasy**, produced by the seeded template banks and phoneme tables described in
the per-subject naming passes (`NATION_GENERATION.md` § Pass 5, `generate_city_name`; corporation naming retired with the corporation, `CORPORATION_GENERATION.md` § Pass 5). Two consequences worth stating because they are easy to get
wrong:

1. **"Culture-flavoured" must not mean "Earth-culture-flavoured."** The template banks are
   flavoured by *generated* cultural character — the phoneme tables should not read as
   recognisably Latin, Han, Norse or anything else an Earth reader can place. A name that makes
   a player think "that's the Roman one" has failed, however good the mechanism underneath it.
2. **Analogy language in docs is for the reader, not the generator.** When a design doc says
   "its VOC moment" or "Rome as a sandbox", it is orienting a human. Nothing downstream should
   read those words as content, and no name pool should be seeded from them.

The one exception lives outside Io: **Project-Rival** plays an actual RTS with actual
civilisations, because rehearsing the method needed an arena that exists today. It returns
numbers and doctrine to Io — never names.

---

## One continuous simulated history

**Settled direction (Ben, 2026-07-28):** generation is **one continuous simulated history**
rather than four separate mechanisms, extending Planetology's S0–S9 chain forward and backward:

```
S0 System → S1–S4 Continents (simulated plate drift/collision/rift) → S5–S8 Biosphere
  (the Planetology chain) → Settlement → Industrialisation → the campaign epoch
```

The pieces and who owns them:

| Slice | Owner |
|---|---|
| Continents/Drift — plates from Engine output, height bias into tile Pass 1; the Continent lens | `CONTINENTS.md`; BL-226 (Continent lens) |
| Settlement Stages 0–2 — cradles and fragmentation; the ladder drives the nation seed budget | BL-221 (pre-national ladder); `../lore/HISTORY.md` § Implementation |
| Full S1–S4 continents simulation, replacing the remaining noise machinery | BL-210 (oral-history pivot) |
| Industrialisation / later ladder stages | BL-222 (industrial ladder), BL-223 (averted rupture) |
| Branch checkpoints (historical-extinction analogues) + lean × branch sweep | BL-210 (oral-history pivot) |

The planetology state flows into settlement and nations: `run_history_ladder` consumes it and
`nation_params_from_ladder` feeds its fragmentation into nation seeding. The industry half of
that connection — planetology and ladder outcomes shaping what industry exists and where — is
BL-210's to close. **Full architecture, rationale, and the per-doc open questions live in
BL-210** (`backlog.json`).

---

## The eight phases (Ben, 2026-09-03)

The pass map above is the *call order*. This section is the **phase structure** it serves — the
reorder Ben set out on 2026-09-03, with the five open calls taken on an elicitation form the same
day. Where a phase's aim and its current implementation disagree, the phase wins and the gap is
work.

| # | Phase | Its aim | Owns |
|---|---|---|---|
| 1 | **The Body** | The world as geology: atmosphere, chemistry, plates, terrain — and **geological deposits**, metals among them. | BL-762 (resource origin split) |
| 2 | **Life** | The biosphere's residue as resources — coal where the ancient swamps were, oil where the ancient seas were, timber where the forest still stands. | BL-763 (continent time axis), BL-764 (Lagrangian tiles), BL-765 (paleo deposits) |
| 3 | **The People** | Where people are, weighted toward ground that farms easily — drawn **before** history and evolved by it. | BL-766 (population map early) |
| 4 | **The History** | Empires that form, grow and collapse; the roads that supplied them; the markets that emerged from their trade. | BL-767 (empires reliably form), BL-768 (roads and markets from history) |
| 5 | **The map of consequence** | **Finalise** what the history produced, rather than invent it: the anchors of one polity fold into one nation, city states survive the size floor, and the tariff posture is enacted. City states and pseudo-national borders belong to phase 4. | BL-769 (consequence folds into history), BL-750 (tariff posture) |
| 6 | **The economic substrate** | Search for a corporate landscape that is **viable but uneven**. A **static** search with no clock and therefore no span — see § Phase 6 is a STATIC SEARCH below. | BL-770 (Era 0 candidate search) |
| 7 | **The rest** | The other bodies, the laws, the partitions. Expands as core systems land. | — |
| 8 | ~~Warm start~~ | **Retired.** Its burden moves to phase 6. | BL-772 (retire warm start) |

**Five calls, taken on the form rather than assumed** (the NR-517 precedent — read a silence as a
decision and you set the quiet precedent this project files items to avoid):

1. **Empires are tuned for, never clamped.** "Force outcomes where empires form" means *tune the
   forces until empires are a common outcome across the seed spread*, not guarantee one per world
   and not impose one post-hoc. A world with no empire stays a legitimate outcome, which is what
   keeps § Asymmetry is the deliverable, the 2026-07-30 emergent-nation-count ruling and BL-224's
   non-hegemony invariant all intact.
2. **The population map is drawn early and evolved.** This overturns BL-610's ordering while
   keeping its goal: centres are still history's consequence, but now because history *grew and
   sacked them* rather than because they were placed afterwards. It also stops the sim running
   over a world with no cities in it.
3. **The candidate search varies placements — not worlds** (narrowed from rosters, placements and
   road tiers, Ben, 2026-11-12: § How a candidate is PRODUCED). So generation
   runs once and only the economic sim repeats, which is the whole reason the budget closes.
   PROPOSED (listed to Ben 2026-09-17, not overturned): where a charter budget sets the roster
   (`INDUSTRIALISATION.md` § 1), the roster axis has nothing to choose and is skipped rather than scored;
   the axis count and the order of every other draw are unchanged.
4. **The search optimises for viable-but-uneven, not maximum profit.** Maximising profit would
   flatten exactly the spread this document asks generation to produce.
5. **Life samples the real drift history**, rather than proxying ancient climate from the present
   landform. That is the expensive answer and it was taken deliberately; BL-764 is the largest item
   in the reorder because of it.

**Phase 6 is a STATIC SEARCH, not a simulation (Ben, 2026-09-03).** He put the goal narrowly:
*"we are not looking for a 100% accurate series of trades… and neither what makes the most profit
per tile. We want to find, given a planet with markets and national borders — how can we saturate
all the resources in said market, so that each part makes some profit?"*

**That is not a simulation question.** A tick answers *who traded what, at which price, this
month*. Saturation — every resource has a supplier and a buyer, every chain reaches a terminal
sink, every participant clears its costs — is a **static property of a candidate roster against a
fixed world**. Roads, borders, markets, deposits and population are all settled by the end of
phase 4, and none of them moves during phase 6, so there is nothing to step.

**Both measures already exist**, which is the part worth knowing before anyone writes a simulator:
`measure_completeness` returns terminals-closed over terminals-total per market from a static world
and a recipe registry, and the recipe-margin computation returns revenue minus marginal cost
(inputs at base plus the wage per batch) from the registry alone. Between them they answer both
halves of that sentence. They sit inside harness anonymous namespaces today, so generation cannot
link them — BL-775's to fix, and worth fixing regardless, because two callers sharing one
implementation is the discipline that stops a check measuring something different from the code.

So the method is **evaluate statically, validate dynamically, once**: score every candidate as a
coverage-and-margin problem in milliseconds, pick the winner by a deterministic argmax over a total
order with an explicit tie-break, then run **one** short tick simulation on the winner alone to
confirm it holds up live. That dissolves the span question — there is no span, because there is no
clock — and it turns the candidate count from a budget question into a design one.

**Where it runs (Ben, 2026-09-24).** Phase 6 and its validation run are the last act of the
Industrialisation round's worker, called on the world that worker has just closed — not a pass the
app runs after the worker returns, and the same call Begin's cold path makes when no wizard ran
(the pass map above; `INDUSTRIALISATION.md` § This phase sets budgets; the search spends them). It
is static all the same: the world it scores is the one the span closed, and nothing in it moves
while the candidates are ranked.

**The one thing a static check cannot see is price feedback**, and it is the failure that actually
killed the industrial field: processors buying inputs at the ceiling and being idled as
loss-making. The cheap proxy is a per-resource supply-to-demand **ratio** per market — the ratio is
static, and it is what drives a price to the ceiling in the first place. The validation run is what
confirms the proxy was good enough.

**What the objective is made of (Ben, 2026-09-06; the fifth term, Ben, 2026-09-08).** **Five
terms.** Term 5 stays scored under the placement-only search: a placement lays its own ports,
depots and site roads, so the reach a market's catchment is crossed at still differs between
candidates. The third is what makes it an *asymmetry* objective rather than a coverage one, and the
fourth and fifth are the ones that can see a candidate at all:

1. **Chain completeness** — terminals closed over terminals total, per market. Does a chain reach a
   sink here at all.
2. **The supply-to-demand ratio**, per resource per market — the static price-feedback proxy above.
   A market whose ratio pins a good at the band edge is not saturated, it is broken, and only this
   term can tell the difference.
3. **The spread of the first two across markets, explicitly rewarded for unevenness.** Not tolerated
   as a side effect — *scored for*. A candidate landscape in which every market is equally complete
   scores worse than one with rich and poor markets at the same mean, because an even map is the
   outcome § Asymmetry is the deliverable exists to prevent, and a search that is merely neutral
   about evenness will drift toward it.
4. **Realisation — actual closure over potential closure.** Of the terminals a market *could*
   close, how many are closed by a building that actually exists in its catchment. A landscape
   with rich ground and no buildings scores near 0; one whose buildings close every chain the ground
   allows scores 1.
5. **Reach quality — at what traversal cost a market's catchment is actually crossed.** Not
   *whether* a resource is reachable, which terms 1 and 4 already read as a boolean, but how
   dearly. This is the only term a **road tier** can move, and it is read per market so that its
   spread feeds term 3 like the others.

**Why the fifth term exists, and why roads are invisible without it (Ben, 2026-09-08: “roads
should be visible in phase 6 too”).** A road tier scales traversal **cost** — a continuous
quantity. Terms 1 and 4 read reach through a **per-resource coverage boolean**: is there any
reachable deposit of resource R in this catchment. That boolean saturates. Once a catchment
already covers every resource it is ever going to cover, pulling more ground inside the reach
budget introduces no pair that was not already covered, and the score cannot move however much
cheaper the ground became. So an objective built only of terms 1–4 ranks every road tier
identically while the world underneath it genuinely changes — and the search then spends a third
of every round proposing a change it cannot score, looking like it explores three axes when it
explores two.

This is the **same shape** as the fourth term's own reason for existing, one level down: an axis
the objective is asked to choose along, and cannot see. The fix is the same — a term that reads
the axis in the currency the axis moves in.

**The constraint that makes it hard, and it must not be dodged.** Cheaper traversal everywhere is
trivially “better”, so a reach-quality term entered as a flat viability bonus would reward a
uniformly well-connected map — which is precisely the evenness § Asymmetry is the deliverable
and term 3 exist to prevent. A landscape where every market is equally cheap to cross must not
beat one with a well-served core and an expensive frontier at the same mean. The term is
therefore a **per-market reading whose spread is scored**, exactly like terms 1 and 2, never a
single global number added to the composite.

**What the term reads was settled by measurement, not by argument (BL-977, search axes live and
reach term).** Two candidates answered the axis — the mean traversal cost from a market to the
tiles in its catchment, and the in-reach tile **count** — and the test was the one § The first
slice is the scorer states: score candidates that differ only in road tier and ask whether the
reading **discriminates between them at all**. The mean cost does, monotonically across three
tiers; the count does not (two tiers apart by parts in a billion), so the term reads the **mean
reach cost per market**, and its spread across markets is what the composite scores, as an equal
third spread beside completeness and balance. The level never enters the composite.

**Why the fourth term is not optional, and why the first three could not do its job.** Terms 1–3
are computed from tiles, markets and population — none of which a candidate changes. Phase 6
chooses among **rosters**, so an objective made only of those three is blind to the choice it is
being asked to make; scored over candidates that differ by charter count and placement seed,
every term comes back identical to the last digit. Realisation is what turns a measure of the
*world's* saturation potential into a measure of **this roster's** use of it.

Term 1 is kept rather than replaced, because it is the denominator: realisation without potential
alongside it cannot distinguish a roster that closed everything available on poor ground from one
that closed half of what rich ground offered. The pair is the reading; either alone is not.

**Recipe margin is deliberately NOT a term.** It exists (the registry computes revenue minus inputs
at base plus the wage per batch) and it stays the *authoring* check that every recipe can pay — but
it is a property of the roster, not of the landscape, and it is near-identical across candidates
that differ only in placement and road tier. Scoring it would add a constant to every candidate and
pull the objective back toward "most profitable", which is the reading point 4 above rejects.

**The first slice is the scorer, and its job is to fail informatively.** Before any search is built,
score a handful of hand-made candidate rosters and ask whether these terms **discriminate between
them at all**. If completeness is flat across every candidate, the search has nothing to search on
and everything downstream of it is wasted — that is a result worth having in an afternoon rather
than after the parallel harness is written.

**How a candidate is PRODUCED — greedy refinement (Ben, 2026-09-06).** The objective says how to
rank a landscape; this says where landscapes come from, and it was the half nothing owned.

The search **starts from one seed candidate, scores it, perturbs the winner along one axis,
re-scores, and keeps the better** — for a **fixed number of rounds**, never until convergence. The
one axis is starting **placement** (Ben, 2026-11-12, below; charter rosters and road tiers were axes
until then). A round proposes a perturbation, scores it, and the argmax over {incumbent, proposal}
becomes the next incumbent.

**Fixed rounds, not convergence, and that is a determinism requirement rather than a budget one.**
A convergence test makes the amount of work depend on the landscape, so two worlds do the same
search for different lengths and a threshold becomes a hidden tuning knob. A fixed round count
makes the search a pure function of (world, seed, round count) with a cost known before it starts.

**The search walks placement alone, over fewer rounds (Ben, 2026-11-12, superseding the axis
list above and the six rounds below).** The roster axis already has nothing to choose where a
charter budget sets the roster, and the road-tier axis rarely wins a round while costing a third of
each one. So a candidate differs from the incumbent by its **placement** only, and the round count
is cut to what the placement curve earns within the world budget (§ The world budget). All five
terms stay scored: the generation road tier no longer varies, but each placement lays its own
ports, depots and site roads, so reach still differs between candidates. A world with no charter
budget places nothing a placement can move, so its search is the seed candidate alone. The
determinism clauses below are unchanged. **The count is three rounds (Ben, 2026-11-13):** the
placement curve has no knee (each round is one more redraw), and three rounds keep about
seven-tenths of the six-round gain while the slowest curated world stays well inside the budget.

**The round count is kept at six, and a round's proposals are scored in parallel (Ben,
2026-09-26; BL-1136; its count superseded 2026-11-12, above).** The measured curve had no knee — every count below six gave up real gain —
so the wait is met by scoring each round's proposals on two threads, which the determinism clauses
above already allow (proposals scored independently, never in completion order), and the count is
re-read once the market folds have left a world its tens of markets. The earlier ruling that
follows asked for fewer evaluations; it is superseded by this one.

**The round count is cut to fit round 6's wait (Ben, 2026-09-25; BL-1136, fewer search
evaluations; superseded 2026-09-26, above).** The search runs inside round 6's tail, which lands within 35 s of the round's
arrival (`../ui/STARTUP.md` § Round 6); thirteen evaluations cost about 17 s of it on seed 0 and
about 31 s on the curated worlds with the most markets (scoring is most of an evaluation, and it
grows with the market count). The count stays fixed and stays one number for every world, but it is chosen
from a measured curve — how much score each further round buys on the curated seeds — not left
at a count set before the tail had a budget.

**What keeps it deterministic**, and every clause is load-bearing: perturbations are drawn from a
seeded stream in a fixed axis order; a round's proposals are scored independently and never in
completion order; the argmax runs over a **total** order with an explicit tie-break, so an exact
tie resolves the same way on every machine and at every thread count; and the incumbent is
replaced only on a **strict** improvement, so a tie leaves the incumbent standing rather than
churning between equals.

**Greedy is chosen knowing what it costs.** It will find a local optimum and not the global one —
which is acceptable here in a way it would not be elsewhere, because the objective is
*viable-but-uneven* rather than maximal. A landscape that is good enough and unevenly good is the
deliverable; a search that ground toward the single best landscape would be re-introducing exactly
the "most profitable" reading that point 4 rejects. The greedy walk also gives the search
something the alternatives do not: a **path**, so what a round changed and what it bought is
inspectable rather than being one draw among hundreds.

**Determinism is the binding constraint, and it survived the collapse of the budget argument.**
The parallelism was once load-bearing — six candidates at 53–71 s each is 5–7 minutes serially,
about one candidate's wall clock in parallel. The static ruling above deleted that arithmetic
along with the clock, so parallelism is now an optimisation and nothing rests on it. What does
**not** change is the constraint it imposed: each candidate must be a pure function of (shared
world, candidate seed, candidate parameters), and the winner chosen by a deterministic argmax
with an explicit tie-break — **never by which thread finished first**, and
never varying with thread count. BL-773 owns the budget as a whole.

**Two of the eight points needed new machinery rather than a reorder**, and are filed at that size
rather than as tweaks. Sampling real drift history has no time axis to sample (nothing integrates
plate motion), no frame in which ground moves (tiles do not ride plates — a tile's latitude *is*
its grid row, fixed for all time), and no per-tile past climate. And roads cannot be laid *inside*
the history sim, which is deliberately world-free and whose pathfinder returns a cost between
regions rather than a list of tiles — so they are **stamped from** the history's record instead.

---

## Three passes of simulated history (Ben, 2026-09-03)

> *"We have one pass to determine ancient borders and cultural doctrines, and then a second pass
> to determine the extent of colonisation by major powers, and market conditions upon game
> start."*

The continuous history above is produced by **three passes on two engines**, and the abstraction
problem the design has to solve is the **handoff** between them, not either engine. Generation is
being tuned to reach a described output — a functioning global trade network at the epoch — and
the rule for reaching it is unchanged from § Asymmetry is the deliverable: **tune the forces,
never the outcome**. Each pass has a scoreboard read over a seed sweep; no world is steered to a
target.

| Pass | Engine | Span | Produces |
|---|---|---|---|
| **1 — Ancient** | The polity sim (`history_sim`), the Empires round | **400 BCE → 1200 CE** | Ancient borders, cultural doctrines — who walked where |
| **2 — Exploration and Industrialisation** | The same polity sim, two further calls each resumed from the last handoff, sea legs open | **1200 → 1660 → 1960** | The extent of colonisation by major powers, which polities industrialised and when (and with them the campaign's recipe band, § The world descriptor), each nation's tariff posture — and it is an **economy-focused** pass, § Pass 2 is the economy pass |
| **3 — Settle** | The static candidate scorer, plus **one** validation run of `run_economy_step` on the winner | No calendar; the scorer has no clock and the validation run is short | Market conditions at game start: which buildings stand, what each market can close, the price field |

**Pass 1 and pass 2 are one engine, not two.** The works roster is cumulative across its four
bands and the unit roster is era-keyed, so each later span is the first continued with more rows
offered, not a second mechanism. What pass 2 adds is **reach across water** — a campaign or
settle target across a sea leg, staged from harbour works — because colonisation by a major is
reach played overseas, and it falls as every major does (`CIVILISATION.md` § How an empire actually falls).
The epoch still arrives multipolar; the non-hegemony invariant is not relaxed for the sea.

**The spans' years are fields, not facts, and none is the epoch.** Each span opens and closes on
its own `world_params` year (§ The world descriptor), so the campaign calendar moves no span. The
earlier single-call design put a **boundary year** 400 years before the epoch and capped the span
before it at the Medieval band; that design is superseded and retired outright, with no legacy
switch (Ben, 2026-09-18, NR-898).

### Pass 2 is the economy pass, and it is TWO phases (Ben, 2026-09-11)

**SUPERSEDED AND REPLACED (Ben, 2026-09-11): pass 2 SPLITS into Exploration and Industrialisation,
and the 1200 → 1560 coast is gone.** Exploration and Industrialisation are different subjects with
different terminating conditions, so they are two phases rather than one 400-year economy span.
`CIVILISATION.md` § The closure of the Empire era owns the arithmetic; **`EXPLORATION.md` and
`INDUSTRIALISATION.md` own the two phases themselves**; the rest of this section predates the split and
is read against that table.

| Phase | from | to | years |
|---|---|---|---|
| **Culture** — the migration | 2400 BCE | 400 BCE | 2,000 |
| **Empires** | 400 BCE | 1200 CE | 1,600 |
| **Exploration** | 1200 CE | 1660 CE | 460 |
| **Industrialisation** | 1660 CE | 1960 CE | 300 |

**1960 and 1200 are both unmoved**, so pass 1 and the epoch are untouched. What changed is that
the span between them is now SIMULATED rather than coasted, and that the exploration age is a
phase in its own right with the Empire closure as its input.

**The calendar is now stated rather than derived.** Pass 1 runs **3,600 years, 2400 BCE → 1200 CE**,
divided at **400 BCE** into the migration and empire rounds (Ben, 2026-09-09;
`CIVILISATION.md` § The span is 400 BCE to 1200 CE owns the arithmetic). The earlier figure here was
4000 years, before the boundary and the total were revised. Pass 1 ends at **1200 CE**;
pass 2 runs **1200 → 1660 → 1960** (Exploration, then Industrialisation); the epoch is **1960**.
The campaign's recipe band is not the epoch's to name: it is derived from the history's industry
state at the 1960 fold (§ The world descriptor, `epoch_year`; Ben, 2026-09-24), so an
industrial-band campaign is what a history that crossed the rung earns, never what the calendar
grants.

**SUPERSEDED — THE GAP IS GONE (Ben, 2026-09-11).** Exploration opens at 1200 CE, so there is no
coast to advance accumulators across; `EXPLORATION.md` owns the span. The paragraph below
records the reasoning that held while the coast existed.

**The 1200 → 1560 gap was deliberate and was the dark age.** Pass 1's arc ends in *a stable dark age*
(§ Round 4's arc), and a span whose defining property is that little changes is the one span not
worth simulating. It is a **coast**, not an omission: the world arrives at 1560 holding what 1200
left it. If that turns out to lose something — a slow assimilation, a decaying grudge — the honest
fix is to advance those accumulators across the gap cheaply, never to simulate it.

**Where pass 1 is a polity pass, pass 2 is an ECONOMY pass.** Same engine, different question. Pass
1 asks who holds what ground; pass 2 asks what that ground *produces and trades* — which polities
industrialised and when, what colonisation carried where, and what each nation's tariff posture is
by 1960. This is what makes pass 2 the bridge to phase 6: the substrate search selects an industrial
landscape over a world whose trade relationships already have a cause.

**Its output is round 6's**, exactly as pass 1's is round 4's: metros grown from the centres pass 1
sacked, reach across water, buildings and their charters, the market carve and its price field.

**Pass 3 SELECTS a landscape; it does not settle one.** The earlier design made pass 3 the warm
start promoted — the same undirected pre-game ticks, run longer, with firm spawn added and firm
exit as the cull. That is superseded: § The eight phases retires the warm start outright and
replaces it with phase 6's **directed static search**, and the two are not variations of one
another. A settle asks *what survives whatever generation happened to place*; a search asks *which
placement is worth handing over*. Keeping both would pay twice for the weaker answer.

So the acts of pass 3 are the scorer's: score every candidate landscape statically on the three
terms in § The eight phases, pick the winner by a deterministic argmax with an explicit tie-break,
and run **one** short validation tick-simulation on that winner alone to confirm the static proxy
held. The player still enters a field that has already been selected rather than one about to be —
which is the property the warm start was there for, and the one thing that must not be lost.

Two constraints bound it, and both survive the change of mechanism. **Stable is not saturated**:
the objective is viable-but-uneven, never every chain closed, and the chain-completeness *spread*
is scored rather than merely tolerated. And **a search can only select over a roster that can
pay**: on a roster that loses at base price, every candidate loses and the argmax ranks degrees of
failure. The recipe-margin anchor (`../economy/PRODUCTION.md`) is therefore a **precondition** of
pass 3 — which is precisely why margin is not one of the scoring terms. It is the gate the roster
passes before the search runs, not an axis the search trades against.

### What crosses each handoff

**Every handoff rides ONE cursor, and the world is built once (Ben, 2026-09-24).** The ladder
`make_hard_coded_world` runs is a composition of resumable stage functions over a single
`generation_cursor` — the world itself, with the report, the naming state, the RNG and the deposit
scalar, every homeworld intermediate the stages exchange (planetology, the ladder, creeds,
settlement, corridors, grudges, region ownership, polity treasuries, market shells) and the last
span's resume struct — and each stage takes the cursor its predecessor closed and moves it
forward. The world is built once, at the Life gate: Helios, Cinder and Kepler stand with their
tiles, deposits and rivers before the first person walks — the deposits sit downstream of the
biosphere's Legacy and Spend, so the ground a culture is coined over is the ground play is fought
over — and the Culture, Empires, Exploration and Industrialisation stages run over that world in
turn. Nothing downstream rebuilds it from the seed. The wizard's rounds cut the same ladder at the
same joints: the Life round builds the gate world and the globe is rastered from it; each later
round's worker takes the previous round's close and runs only its own span; Begin adopts the
Industrialisation round's close (`../ui/STARTUP.md` § The world cache — Begin adopts the wizard's
world). The composition is byte-identical to one uninterrupted call — a single invocation is what
every harness, fixture and seed-library pin reads — and the identity is checked at every round
boundary, not only at Begin. Selene and the asteroids stay in the finishing pass after the last
span: no round shows them, and moving them forward would shift every entity id (delegated
reading, 2026-09-24, NEEDS_REVIEW).

**A reroll re-seeds one span and touches nothing above it (Ben, 2026-09-24).** Each span — the
migration, Empires, Exploration, Industrialisation — draws from its own seed (`span_seed`, § The
world descriptor), so rerolling a round changes that round's history and leaves every earlier
round's world exactly as it was; a lean changed on a round invalidates that round and those after
it, never those before. The round resumes from its predecessor's held close where one is held, and
otherwise replays from the Life gate under the fixed per-span seeds — the same calculation by
determinism, so nothing a round displays is ever a different world from the one it stands on
(hold-or-replay: delegated reading, 2026-09-24, NEEDS_REVIEW). A serialised snapshot is not a
resume point: a save round trip reorders the unordered stores. Going back keeps every record and
every world, and recomputes nothing.

**What crosses each handoff, and nothing else.**

- Pass 1 → pass 2: the region table, cultures, works, the strain accumulators, the **grudges**,
  and the **provinces each polity holds**. Nothing is reset.

  **The list is a struct, not a promise, and the struct rides the cursor.** `pass_one_output` is
  the whole of what crosses between the sim's spans, and every consumer takes it rather than
  reaching into the sim's live state — so this clause and the struct's fields are the same list,
  and a validator checks them rather than a reader trusting the sentence. It is the cursor's
  sim-handoff half: the world rides the same cursor beside it, and the next span resumes from the
  pair. What that buys is the take-back: **cultures cross as SHARES**, a
  per-mille distribution over a small number of peoples rather than one index, so a conquest
  arrives half-digested and says how far; and **grudges cross as directed, decaying, named
  causes**, so a nation can be asked *why* it resents its neighbour rather than only *how much*.

  A grudge is an **input to sentiment at world setup**, never a fifth quantity beside sentiment,
  stance, reputation and standing (`../politics/RELATIONS.md`).

  **Cultural shares are also the first anti-hegemony lever that is a force rather than a cap.**
  Holding foreign ground shifts its shares toward the holder slowly, so the foreign-ground
  discount on a conquest fades over centuries instead of at the instant the border moves — a
  realm that expands fast carries a long tail of ground still charging it, and a realm that
  expands slowly does not. Nothing is clamped; the cost is in the world.
- Pass 2 → the political map: the same outputs `generate_nations` reads, plus the **polity map
  itself**, carried on the cursor from the Industrialisation span's close — which polity held
  each region at the epoch, so a realm arrives as one nation rather than as a Voronoi cell per
  region — plus a nation's **tariff posture**, enacted
  as an ordinary `import_tariff` law at world setup where pass 2's polity ended up protective.
  (Colonial ties no longer seed preferred-seller relationships: that half was superseded on
  2026-09-09, because nothing on the buy side emits orders — `EXPLORATION.md` § The colonial tie
  is a sea lane.)

  **The fold is what makes phase 5 a finalisation.** Before it, the political map was re-derived
  from the region anchors as though the history had not just drawn one, and every empire the sim
  built was dissolved back into its provinces at the handoff. The carve is unchanged and stays
  unchanged: it answers where the line between two of a realm's own regions falls, which is a
  geometric question the history never asked. What crosses is whose flag flies over both.

  **A city state crosses as itself.** A polity that reached the epoch holding one region with a
  city on it is exempt from the size floor that would otherwise absorb it — "it is fine to
  consider city states as population centres" (Ben, point 5) — and never absorbs anybody, since a
  city state that annexed its neighbours would stop being one. A world with no city state is a
  legitimate outcome; the exemption is a permission, never a quota.
- Pass 3 → play: the world state, searched and settled inside the Industrialisation round's
  worker and adopted whole at Begin — the cursor's last position (§ The eight phases;
  `../ui/STARTUP.md` § The world cache — Begin adopts the wizard's world). Pass 3 seeds no
  behaviour (§ Generation seeds no behaviour in `CORPORATION_GENERATION.md` still holds).

**Separate market conditions are produced by in-world forces with visible causes** — never by a
term inside an agent. Tariffs, because a nation that industrialised late relative to its
neighbours protects what it has; distance, because the landed price of a far competitor's good
is high on the real road and sea network; ties, because history routed a colony's trade through
its metropole. A nation's local industry's early sales are sheltered by the same three, and a player can read
why on the map.

**The cost is measured, and the second pass is not the expensive half (2026-09-09, `/O2`).** The
polity engine runs 400 years in 0.9 s and 4,000 in 66 s at the region counts of the day, so pass 1
is the expensive pass and a second pass on the same engine runs in the low seconds. What remains
expensive is the unwatched post-era bar. The affordability rungs in `CIVILISATION.md` § The long run
is paid for by the table apply to pass 1 and to the region count NR-809 measured, not to the shape of
the passes; the roster half of that reasoning moved to `../research/COLLAPSE_ROSTER.md` when
`COLLAPSE.md` was retired on 2026-09-16.

Merged late (2026-09-16): this paragraph was measured on 2026-09-09 against a design with ONE pass
after the dark age. Two ran in its place — Exploration and Industrialisation — so read "pass 2" as "a
span on the polity engine", and take the 0.9 s / 66 s figures as the engine's rate at that region
count, not as a budget for either round.

## Open cross-doc items

These are design questions that span more than one generation doc; each is also noted in the
owning doc's § Open items.

- **Building tiers / levels.** A level/tier axis for buildings — distinct from **production
  methods (recipes)**. A charter's footprint may be characterised as much by the
  *tier* of its assets as by their number. Unsettled; interacts with `PRODUCTION.md`.
- **International relations & corporate origin** — retired with the corporation (Ben, 2026-10-23):
  a nation builds only on its own ground, so no firm is shared or franchised across a border.
- **Post-WW2 industrial grounding.** The focus→asset-mix patterns should be grounded in research
  on the post-WW2 industries that led to space-related capability, so a charter's buildings
  read as a plausible pathway toward off-world reach rather than an arbitrary mix.
- **The Industry lens and the background** — retired with the lens (Ben, 2026-11-04: not
  informative); no map lens renders the background industry's aggregate.
