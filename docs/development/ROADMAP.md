# Project Io — Roadmap

> **Settles:** which theme comes next · what *finished* means for it · how milestones sequence
> against each other · what is still owed before a cut. The only place that says *when*.
> **Not here:** the individual items (the backlog, through its query tools) · how an item is
> delivered (DELIVERY) · what was built and when (the devlog).
> **Confused with:** DELIVERY.md, DEVELOPMENT_PRACTICES.md, economy/ERAS.md.

This document owns the **milestone sequence**: which theme comes next, and what *finished* means
for it. It does **not** list items — the backlog does — and it does **not** record what was built
or when — [`DEVLOG.md`](DEVLOG.md) and [`SPRINTS.md`](SPRINTS.md) do.

*Trimmed from 1,336 lines on 2026-08-24, on Ben's call that it had become a devlog with a version
number attached. The old text — including the done-definition written at every past cut and the
per-minor findings — is kept verbatim at
[`archive/ROADMAP-2026-08-24.md`](archive/ROADMAP-2026-08-24.md).*

> **Version numbers stay (Ben, 2026-10-22, settling NR-589).** Releases are versioned. The minor
> numbers name the industrial arc's milestones (§ The industrial arc's milestones); the patch
> numbers are the sprint cuts between them.

---

## The two arcs (2026-08-12, NR-177)

**Industrial — live (re-spanned 2026-09-16, NR-807).** A standalone commercial product set at the
**1960 epoch**, with the player as a **major nation that builds its own buildings** (Ben, 2026-10-23), built on the campaign engine as it
stands. It was specified at 0 CE until 2026-09-16; the 2026-09-08 calendar moved the epoch and
CONCEPT.md § Eras now names the industrial arc as live. The ancient span was not dropped — it became
the first of the generation passes that produce the 1960 world. The identity was ruled
separately: NR-885 (Ben, 2026-09-17) retired the mercenary company of 2026-08-12, and the
corporation layer retired in turn (Ben, 2026-10-23; `../CONCEPT.md` § Player identity). Three rulings
still shape it: the space work is **stashed, not re-anchored**; the grain is **tile
and fine tick**, with `history_sim` staying the *generator*; and the release bar is **commercial** —
Steam or itch, paid, polish and content depth required.

Why: *"our project is too grand to be able to really feel out the gameplay"* — and, on the method,
*"when making your ideal game, you should first focus on a smaller project with similar design."*
The ancient product is deliberate practice for the space game, not an abandonment of it.

**Near space is industrial (Ben, 2026-10-15).** Inside Era 1 (1960 → about 2040), nations run
space programmes in the industrial arc: satellites, rovers, crewed lunar missions and early orbital
stations, with their launch and ground infrastructure (`../economy/SPACE_ASSETS.md`).

**Space comes into the product (Ben, 2026-11-10).** The space game is no longer parked for DLC:
near space is v0.4.0 and far space v0.8.0 (§ The industrial arc's milestones). The paragraph below
keeps the parked bundle's record; only the playable space game leaves it.

**Space — parked for DLC.** The AI opponent, the national private militia, politics + the Era →
Filter rename, and the playable space game were parked whole. They were numbered v0.2.0, v0.3.0,
v0.4.0 and v1.0.0 until 2026-10-22, when those numbers passed to the industrial arc (§ The
industrial arc's milestones); the DLC is renumbered when it resumes. They are parked their designs intact, so the DLC resume is a re-triage rather than an archaeology
dig. Do not build against them; do not delete them. Their combined bar, in one line: a player
contesting **both Trade and Conflict** against AI rivals doing the same, where **procurement of
force from private suppliers** is the mechanism coupling the two pillars. The full parked design is
in the archived roadmap and in `archive/backlog-purged-2026-08-23.json`.

The generation layer is shared by both arcs and is never parked.

---

## The industrial arc's milestones (Ben, 2026-10-22)

The minor versions name what the industrial product can do, in order. Each is a capability a
player can feel, not a list of items.

- **v0.2.0 — the economy functions.** Production, markets, trade and finance run as one
  economy, and **logistics is part of it**: Logistic Points made by hubs, stations and ports,
  carried along roads, rail and water, routed to the buildings that need them along a chain
  to their nation's capital (`../economy/LOGISTICS.md`). Ben judged it reached on 2026-10-22,
  with the routing work of sprint 55; it is cut when that sprint closes.
- **v0.3.0 — a working military system.** The campaign's force (`../military/MILITARY.md`)
  working as a system a player uses. Its done-definition is **the systems work** (Ben,
  2026-11-10): land, air and sea forces are raised, paid, supplied and fought, and a war runs from
  declaration to a peace that can end a nation. Ben judged it reached on 2026-11-10, with the war
  at sea of sprint 64. A long playtest is not part of it.
- **v0.4.0 — near space** (Ben, 2026-11-10). A nation reaches orbit and works the bodies near
  its home world: orbits, prospecting, modular stations, space units and the convoys between
  bodies and orbits (`../economy/SPACE_ASSETS.md`).
- **v0.5.0 — the economy holds** (Ben, 2026-12-06, inserted between near and far space). The
  economy's open faults are fixed and its open calibrations ruled: labour is held per province
  and the player can see where it comes from and goes, research paces inside its band, rivals
  start the industries a deep chain needs, and Logistic Point seeding and coverage agree.
- **v0.6.0 — politics** (Ben, 2026-12-18, inserted before multiplayer). A nation answers to its own
  population: Discontent is felt province by province, and each law is a choice between stances,
  changed by spending Mandate (`../politics/NATIONS.md` § Laws, stances and Mandate). Climate
  comes with it (Ben, 2026-12-18): industry puts Load on a body, Load moves where farming pays, and
  the Industry and climate law answers it (`../CLIMATE.md` § 3).
- **v0.7.0 — multiplayer** (Ben, 2026-12-11, inserted before far space: *"Own version first"*;
  renumbered from v0.6.0 on 2026-12-18).
  Humans play one world together: host-ordered lockstep with the netcode in the engine, private
  lobbies joined by address or code, a seat per human drawn at random, and the rival layer holding a
  dropped human's nation (`../multiplayer/MULTIPLAYER_PRINCIPLES.md`). Public lobbies may follow
  inside it or after it.
- **v0.8.0 — far space** (Ben, 2026-11-10; renumbered from v0.5.0 on 2026-12-06, from v0.6.0
  on 2026-12-11 and from v0.7.0 on 2026-12-18). The whole
  solar system with the next Eras' technology: bases on other bodies run like the home world, and
  wars span every body a nation holds.
- **v0.9.0 — another pass on generation** (Ben, 2026-11-12, replacing the polish of
  2026-11-10; renumbered from v0.6.0 on 2026-12-06, from v0.7.0 on 2026-12-11 and from v0.8.0 on
  2026-12-18). Generation takes too long, and the world it
  hands over opens poorly balanced: the pass makes generation fast and the opening balanced
  (`../generation/GENERATION_STRATEGY.md`).

**Speed over continuity (Ben, 2026-11-10).** v0.4.0 and far space are expected to build quickly.
A release between them need not keep continuity with the last: the generation pass is where it
is restored.

---

## The grain

One minor carries **one coherent theme**, taken end to end and cut as a release (see
[`DEVELOPMENT_PRACTICES.md`](DEVELOPMENT_PRACTICES.md) § Cutting a release). A minor is not a fixed
quantum of work; it is a theme that reads as one thing. It may prove too large and **split at
promotion** — that is expected, not a roadmap failure.

**The numbers are naming order, not build order.** Minors were numbered as they were named and cut
in whatever order was ready; pre-1.0 numbering is advisory, and each tag documents its own theme.

**Every cut carries a done-definition, written at the cut** (NR-103). A theme with no test for
*finished* absorbs items indefinitely — that is exactly what happened to v0.1.1, and it is the one
piece of ceremony this document keeps. It is deliberately **not** written ahead of the work:
authoring a test for finished before knowing what finishing looks like is invention, not planning.

---

## The live band — themes not yet cut

Ordered by subject, not by number or by date. One line each; the design behind each lives in the
authority doc for its subject, and the work in whichever sprint opens it.

| Theme | What it means |
|---|---|
| **The watch** | An agent plays a rendered session and a human watches — the live agent control seam, the spectator god view, the emergent-strategy readout, the attention director. |
| **Economy breadth** | The growth spine is **research**: what a nation may build is a consequence of what it has unlocked, not of what it has produced. Past 20 building types, with alternate production methods that trade off rather than upgrade. |
| **The economy tells the truth** | The measured pathologies, fixed — processing underearns extraction, the economy mines one resource, co-extraction is invisible, intra-catchment distance is free. |
| **Ancient conflict & seams** | The Era −1 machinery graduates from generator to gameplay: era-keyed rosters, the strategic layer, the diplomacy seam and its battery, myth and theology. |
| **Stance & force** | Who may fight whom, and the verbs to do it — the unit verb family, the stance surface, formations. *(Logistic Points left this theme: pulled forward and shipped by Sprint 18 — see Cut so far.)* |
| **The credible rival** | The scorer behaves like a competitor and every verb is reachable: build scoring, equipment buying, demolition and roading, the processor and mine-siting blind spots. |
| **Harness truth** | The instruments measure the sim that ships — lazy-sim cost, the stale-exe gate, the world-snapshot cache, seed-invariant settlement counts. |
| **Policy, tech meta, the nation as actor** | The player is the author of its own nation's law and its population sets the price; abroad it is *subject to* a law someone else enacts. The tech effect union and shared modifier vocabulary; a law author over a real nation treasury, so a levy is a conserved transfer. |
| **Who answers to whom** | The channel between a nation and the parties it answers to — a weighted national budget, sentiment as one derived relational quantity under declared stance. |
| **The channel becomes visible** | Those subsystems ship with no surface at all, and sentiment cannot work without one: its invariant is that it *informs a declaration and may never make one*, so the player is the only thing it can act through. |
| **Generation visibility + UI alignment** | Every generation step earns a surface it can be watched through, and the UI is walked against everything the band added. Shared by both arcs. |
| **Logistics modes** | Distance costs something in more than one way — haul-weighted payout, rail as its own mode, coastal ports and sea trade — and the Supply lens reads as *flow* rather than a uniform arrow field. |
| **Markets & materials** | The market stops being fixed at world-gen, the goods it trades deepen, and the save format learns to say no (magic + version header). |
| **Politics stub** | The one axis that never dissolved into another item: inter-nation relationships, built **with a consumer** — a stub nothing reads is indistinguishable from no stub. |
| **Military tail** | Out-of-supply unit decay beyond the logistics reach field — designed, and explicitly not required by the military cut. |

---

## Cut so far

**The network gets its ceiling (Sprint 18, 2026-08-24/25).** Logistic Points landed with both
consumers, pulled forward from the Stance & force theme: cities generate a per-tick throughput rate,
a march draws it in march points and pays credits, a convoy draws it in cargo units and is refused
outright over the cap. Guns and butter compete for one anchor rate, which is what makes goods-versus-
force priority an explicit design rather than an accident of tick order. With it: the Throughput
lens, the scorer's road/hub and directed-convoy verbs, the market Selection card's dispatch form, a
Port gate on the sea leg, and unit upkeep turned off zero. The draw formula is the thing to remember —
it must measure *what moves*, never *how far*; a distance draw cut real convoy traffic by 73% while
every golden held steady (NR-620), and only `haulage_measure` could see it.

Tags `v0.0.4` → `v0.1.15`. The done-definition written at each of those cuts, and the findings each
one recorded, are in [`archive/ROADMAP-2026-08-24.md`](archive/ROADMAP-2026-08-24.md); the per-item
record is [`DEVLOG.md`](DEVLOG.md) via [`DEVLOG_INDEX.md`](DEVLOG_INDEX.md), and the
sprint-by-sprint account with retros is [`SPRINTS.md`](SPRINTS.md).

`v0.1.0` remains the **prototype cut** — the economy loop, validated and playable end to end. Its
scope and exclusions (Conflict, Research, Policy, and Diplomacy beyond a data-model stub) are owned
by [`../tech/TECH_FOUNDATIONS.md`](../tech/TECH_FOUNDATIONS.md), not by this document.

---

## Owed

- **The product's own done-definition** — the commercial bar (Steam or itch, paid, polish and
  content depth) that a v1.0.0 cut must meet.
- **The product's name.** Io is a moon of Jupiter.

---

## Sequencing

Live sequencing does not belong here. **Which sprint cuts which theme** is
[`SPRINTS.md`](SPRINTS.md); the active worklist is [`REFINED.md`](REFINED.md); the method — the
delivery lifecycle, batch delivery, worktrees — is [`DELIVERY.md`](DELIVERY.md); the constraints
and tone that govern *how* the work is done are
[`DEVELOPMENT_PRACTICES.md`](DEVELOPMENT_PRACTICES.md).

The one rule this document exists to hold: a theme named here and a sprint opened there must not
drift apart silently. That drift is NR-102, and this file has recorded it twice.
