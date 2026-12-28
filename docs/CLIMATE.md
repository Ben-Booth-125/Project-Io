# Project Io — Climate

> **Settles:** what climate state a body carries and what moves it during play · what pressure the
> commons puts on the people and nations under it · which era it defines · how the change is made
> legible.
> **Not here:** how a body's scalars were generated in the first place (generation/PLANETOLOGY) ·
> the era ladder itself (economy/ERAS).
> **Confused with:** generation/PLANETOLOGY.md, economy/ERAS.md, EVENTS.md.

Authority doc for **climate**: the state of a body's habitability as it changes during play, what
changes it, and what that does to the people and nations living under it.

**Scope, stated first.** Climate is **Era 2's defining pressure** — Space Colonisation — not Era 1's. Ben,
2026-08-31: *"I am not against climate change being a large problem for Era 2, but our prototype
works solely on Era 1 for now."* **Climate is in prototype scope (Ben, 2026-12-12)**: *"Let's mark climate as in scope now, although we won't do anything to build it immediately."* That overturns the 2026-08-31 placement: climate is a
prototype system, still Era 2's pressure, and other docs may design against it.

That placement is also the right one on its own terms: climate state is per body (§ 5), so the
pressure only has its full shape once more than one body is reachable — which is Era 2's
territory.

---

## 1. The shape it inherits

`docs/economy/ERAS.md` § The point of an Era makes every Era the same kind of object: **opened by an
achievement**, with a defining pressure — a quantity the player can watch and act on, raised by
attractive technologies whose real cost is not on their own stat line. There is no catastrophe test
(Ben, 2026-10-26): the pressure is a continuous cost, never a pass/fail.

Climate is that pattern with a different quantity. Era 1's pressure is **Alarm** — how threatened
other nations feel. Era 2's is **Load** — how hard a body is being pushed.

The parallel is deliberate and load-bearing. It is what makes the Era ladder a **system** rather
than a series of unrelated set-pieces, and it means the machinery built for the first rung — a
watched accumulating scalar, red herrings with tells, deed-gated capstones — is the machinery the
second rung reuses.

| | Era 1 — Digitisation | Era 2 — Space Colonisation |
|---|---|---|
| Watched scalar | **Alarm** — how threatened others feel | **Load** — how hard a body is pushed |
| Raised by | Visible capability, severed trade, posture, unrest | Extraction and processing at scale |
| Relieved by | Trade interdependence, disclosure, inspection | Reduced draw; remediation; moving load off-world |
| Bites on | How other nations treat you | The ground the population lives on |

---

## 2. The surface — planetology's scalars, unfrozen

Io already has a detailed, physically grounded climate model. `docs/generation/PLANETOLOGY.md` runs
the carbonate–silicate thermostat, the greenhouse budget, insolation, oxygenation and the arable
calculation, then deposits the result in `planetology_state` (`src/world/planetology.hpp`) — where
it is computed **once, at generation, and never changes**.

**Climate change is a defined subset of those scalars being allowed to move.** No parallel model, no
invented vocabulary, and the physics is already written down.

| Scalar | Meaning | Under climate |
|---|---|---|
| `instellation` | S — sunlight reaching the surface | **Moves** |
| `surface_temp_k` | Surface temperature | **Moves** |
| `arable_share` | Fraction of land that can be farmed | **Moves.** The number players feel |
| `life_stage` / `peak` | Biosphere attainment | **Fixed.** Load suppresses what living land yields; it never ends a biosphere, since all of it recovers (§ 3) |
| `o2_fraction` | Atmospheric oxygen | **Moves slowly**, if at all |
| `endowment` | Per-resource deposit multiplier | **Fixed.** Deposits are geology |
| `mass`, `orbit_au`, `v_esc_kms`, `mobile_lid` | Planetary facts | **Fixed** |

The dividing line: **climate moves what a world can currently support, never what it is made of.** A
ruined world still has its iron.

**Not `hazard`** (Ben, 2026-08-31): *"we will use a more detailed surface than hazard. Hazard is
mostly just a tangible benefit for larger settlements on other bodies."* One number per tile with one
meaning cannot carry a body-scale state with several, and hazard's design job is the off-world
settlement calculus.

**Why these scalars are the right surface.** They are what generation reasoned in when it laid the
ground, so a climate expressed in them agrees with the world it changes. Their consumers are
generation's, which reads them once. In play the change is therefore applied **where the result is
read** — a farm's output, a centre's habitability — and no tile is rewritten (§ 3).

---

## 3. What actually happens

### The loop

**Load is a stock each body carries**, moved once a month. It rises by what its industry emits and
falls by what its land absorbs.

- **What adds it.** Every production method states a Load figure per batch, beside its inputs and
  outputs. Burning fuel is most of it: coal steel and coal power are high, wind, solar and fusion
  near zero. Extraction adds a little. What a nation emits is the sum over its own buildings, so its
  share is always known.
- **What removes it.** Living land absorbs a share of the Load each month. Industry small enough for
  its land to keep up does no lasting harm.
- **What it moves.** Load warms the body: `surface_temp_k` rises with it, and the growing bands shift
  poleward. Farm output and centre habitability are scaled by how far a tile's band has moved from
  the one it was generated in, better or worse.
- **An airless body has no climate to harm.** Load emitted there does nothing, so moving heavy
  industry to one is a real way out.
- **Who answers for it.** Poor harvests become shortages, and shortages raise Discontent in the
  provinces that went without (`politics/NATIONS.md` § Taxes and Discontent). Climate reaches
  politics through that door and needs no rule of its own.

**Load is always recoverable (Ben, 2026-12-18).** No part of it is ever permanent, at any level: cut
the emissions and the bands come back. **What delay costs is time.** The land absorbs slowly, so a
body pushed hard for decades takes decades to mend, and its people live with the poor harvests until
it does.

### What a player meets, in order

**1. Food fails first, and food is a chain.** A falling `arable_share` cuts agricultural output.
`docs/economy/POPULATION.md` centres demand food rations every tick and already carry **decline and
razing**. So the first thing a player sees is not a weather readout — it is their workforce
shrinking because the centres feeding it are starving.

**2. The growing bands move, and that is a trade event.** Endemic goods are pinned to **latitude
bands** — the climate a good wants — and their whole economic point is being *valuable for being
somewhere else* (`docs/economy/RESOURCES.md` § Mercantile). When bands migrate, a cash crop's home
moves, shrinks, or ceases to exist. A trade route built on an endemic good is one climate can end.

**3. The coast is a real place.** Population footprints are already coastal-clipped and ports sit on
water access. The slowest channel, and the slowest to mend.

**4. The point is redistribution, not penalty.** Climate change does not make everything worse for
everyone by the same amount — **it moves where value is.** Ground that was too cold becomes arable;
a band that fed a continent stops. A nation holding the right ground gains; one holding the
wrong ground must trade for what it lost, since it builds only on its own ground (Ben, 2026-10-23). That is what makes climate a **Trade** system rather than a tax,
and it is what satisfies `docs/SYSTEMS.md`'s test: it changes what the nation must answer to.

---

## 4. Red herrings — the same discipline

Per `docs/economy/ERAS.md`, the technologies that raise the watched scalar must be the ones that look
best, and **every trap carries a tell that precedes commitment.** The herring kinds transfer
directly; only their content changes. Sketched, not settled:

- **Escalator** — a genuinely better extraction or processing method whose throughput is the load.
- **Brittle optimisation** — a method that is dominant in a stable climate and fails as bands move.
- **Contextual dud** — advanced, and wrong for *this* body's chemistry.
- **Interdependence severer** — local substitution that removes the trade which would have fed you
  when your own bands failed.
- **Tempo trap** — a fine technology that costs the clock while load accumulates.
- **Inverse herring** — at least one that looks dirty and is stabilising, so "looks industrial"
  cannot become the tell.

---

## 5. Grain — per body

Climate state is held **per body**. Not per tile — that is a pollution puddle: local to the ground
that caused it, dodgeable by moving, and a brake on nobody. Not per world — the game's territory is
a solar system of genuinely different atmospheres, and a shared figure would have an asteroid's
extraction degrading a homeworld's air.

Per body is the commons that matters, and it scales correctly: spreading production across bodies is
also **spreading load**, which is why this pressure belongs to an Era where more than one body is
reachable.

---

## 6. Legibility is part of the mechanism

Same rule Alarm carries. The body's climate state is **visible as a number and a trend**;
every nation's **contribution** is visible; the consequence is **attributable**. A player
who experiences climate as "my output got worse for no stated reason" has been cheated, however
correct the arithmetic.

---

## 7. The constraint on pressure (Ben, 2026-08-31)

> *"'how far restraint goes' should never exclude extension and construction. If a player loses out,
> they should be able to see that the world doesn't wait for them."*

Climate makes operating **costly** and **relocates value**. It never makes operating impossible — no
vetoed construction, no tile removed from play, no gated building type. A degraded body is a worse
place to operate, never a closed one.

---

## 8. What this document does not settle

1. **The sizes** — each method's Load, the pace of absorption, and the warming per unit of Load. They
   are dials, measured over a whole campaign: Load builds from 1960 and should bite around Era 2.
2. **Whether remediation is buildable**, which would make it a market rather than only a cost.
3. **How far the Industry and climate law reaches** — the law itself is settled (Ben, 2026-12-18;
   `politics/NATIONS.md` § Laws, stances and Mandate): Limits cuts a nation's Load and raises its
   costs. How much of each waits on item 1.

---

## 9. Where the parts live

| Subject | Doc |
|---|---|
| The Era model this inherits — achievement, pressure, herrings | `docs/economy/ERAS.md` § The point of an Era |
| The physical model and its scalars | `docs/generation/PLANETOLOGY.md` |
| Climate bands as a terrain and deposit input | `docs/generation/TILE_GENERATION.md`, `docs/economy/TILES.md` |
| Endemic goods and their latitude bands | `docs/generation/PLANETOLOGY.md` § Endemism |
| Centres, habitability, decline and razing | `docs/economy/POPULATION.md` |
| Hazard as the off-world settlement calculus | `docs/economy/PRODUCTION.md` |
| The drafted first-rung tree and herring roster | `docs/research/ERA1_TECH_LANDSCAPE.md` (research) |
