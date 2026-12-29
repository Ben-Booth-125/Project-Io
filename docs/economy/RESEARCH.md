# Project Io — Research

> **Settles:** who holds technology and how every nation starts · where research points come from
> and what they buy · the shape every age's tech tree shares — four tiers, links that require,
> clusters, pairs, quests that key the next age, placeholders · how a node is priced · the research
> queue, and how an AI nation fills it · how an effect no system reads yet is carried.
> **Not here:** the nodes of one age's tree (tech/DIGITISATION_TREE) · what an Era is and what
> opens the next (ERAS) · what a recipe or building does once unlocked (PRODUCTION) · which centre
> may host a university (POPULATION) · the national budget (../politics/NATIONS), which buys no
> research.
> **Confused with:** ERAS.md, tech/DIGITISATION_TREE.md, ../generation/trees/TREES.md (retired).

Research is the loop that turns a nation's learning into **technology**: research points (RP)
accrue to a nation and buy nodes of the age's tech tree, one at a time, in the order the nation's
research queue names.

---

## Who holds technology, and where everyone starts

**The nation holds technology (Ben, 2026-10-10).** A nation's tech state is the set of nodes it
holds in the current age's tree, its research-point pool and its queue. What the nation holds, its
buildings may use: every building is the nation's (Ben, 2026-10-23).

**Every nation starts the campaign at the same tech level, holding nothing (Ben, 2026-10-10).**
Research is not part of generation: the pre-game history runs no tech trees and spends no research,
so no nation opens ahead of another in technology. A start is asymmetric through its geography, its
history, its population and its neighbours — never through its tech, and, for a major, never
through its opening kit (Ben, 2026-11-02; `../generation/CORPORATION_GENERATION.md` § A major's
opening kit). Every nation is playable,
and every nation opens on the industrial recipe band (`ERAS.md` § Where the ladder starts).

---

## Research points

**RP accrue to the nation each month and are spent only on nodes. Research is free; a research
building is what it costs (Ben, 2026-11-13).** Three sources, and no credit buys RP:

| Source | What it is |
|---|---|
| **A base** | Every nation earns **600 RP a month** (Ben, 2026-12-02; was 100), whatever its treasury or size. Every nation starts equal (§ Who holds technology) and reaches its power surges on its own |
| **Research institutes** | Each research institute the nation runs adds **5% of the base**, 30 RP a month |
| **Universities** | Each University the nation runs adds **10% of the base**, 60 RP a month. A University may stand only in a City (4)+ centre (`POPULATION.md` § Strata gate buildings), and it also adds to the nation's qualification score (`POPULATION.md` § Qualification) |

A building adds its share only while it runs: staffed and not idled, paying its maintenance and wages as
any building does.
**That upkeep is the price of research.** A building's share is small against its running bill, so
research stays expensive at the margin while the base keeps every nation on the tree.

**Why free, and why no economy source (Ben, 2026-11-13; superseding the 2026-10-10 square-root line
and the 2026-10-15 economy source).** RP bought with treasury drained majors that earned less than
their research line asked, so a nation ran its savings down on learning it could not afford. A free
base cannot drain a treasury. Wealth no longer buys a research lead at all: nations separate by the
research buildings they choose to keep, and by the techs that raise national research. The economy
source is dropped with the line, so a growing economy does not research faster (§ Cost).

A held node's research modifier (*+N% national research*) scales the total. RP never trade between
nations.

**Research consumes goods, not only credits** (Ben, 2026-08-26): research is a demand channel
([`MARKETS.md`](MARKETS.md) § Demand channels). RP accrual draws an era-banded basket of real goods,
which gives the top of the production chain a buyer and makes the tech ladder an economic decision
rather than a free accumulator. **A shortfall slows research; it does not void it** — the shortfall
shape every goods draw takes (`FINANCE.md`). The basket's design is BL-645 (research consumes
goods).

**Deterministic like everything else.** RP accrual, spending and the queue are seeded, pure and
replayable; an AI nation researches through the same verbs and the same arithmetic as the player.

---

## The shape of an age's tree

One tree per age, cut to one grammar (Ben, 2026-10-10). The Digitisation tree is the first
(`tech/DIGITISATION_TREE.md`); the next age's tree shares this grammar and is opened by the
Digitisation tree's quests.

**Three trees in a ring, no centre.** An age's tree is three trees — *Production*, *Network*,
*Military* — each a sector of the ring, each split into **branches**: three, five and three (Ben,
2026-12-28; the third tree was State until its civil branches, Accord and Order, moved to Network). Rings run from the inside
out and stand for depth: an outer node sits behind more of its branch. They do not price it — every
node of a tier costs the same, wherever it stands (Ben, 2026-12-10; § Cost). There is no central
node; every branch's first travel node is open from the start.

### Four tiers

| Tier | What it is | Base cost |
|---|---|---|
| **Travel** | A small stacking buff themed to its branch — *+2% extraction rate at every extraction building* — that lengthens the paths between clusters. Masteries are travel nodes too | 1 |
| **Minor** | A narrower buff or a small utility, beside a major — or a kit item (Ben, 2026-11-03) | 2 |
| **Major** | A named technology: unlocks a building, a recipe, a unit, a mechanic or a cluster's surge kit item. The power surge | 6 |
| **Quest** | A deed-gated node: a small bonus, and one of the few that open the next age | 3 |

**Few nodes, and each one felt (Ben, 2026-11-19).** A node earns its place by changing what the
nation can do or by moving a number the player will notice; a smaller copy of its neighbour's buff
does not. So a branch carries three travel nodes, not six, each at the strength two used to have,
and a minor that only repeats its major's buff at a smaller size is folded into that major. A
branch's travel nodes carry the same buff, so a nation that walks a branch still feels it stack.

**A minor that helps production raises throughput (Ben, 2026-12-28).** It makes its buildings run
faster: a processing building works through more batches a month, taking more inputs and making more
output in step, with the same workers and power; an extraction site draws its deposit faster. A
minor never makes a recipe cheaper and never makes more from the same inputs. **Every other node that
helps production raises throughput too, and by small steps (Ben, 2026-12-28)**: throughput stacks, and
a building's wages do not grow with it, so a large stack makes a works earn more than its price
assumes. A travel node gives 1%, a mastery 2%, a minor or a quest 3 to 5%, a major 5 to 10%.

### Links require

**A link is a requirement, and a node with several requirement groups needs all of them (Ben,
2026-10-10).** A node's requirements are groups; each group is satisfied by holding any one of its
members, and every group must be satisfied. So:

- **A major needs its minors — one or two (Ben, 2026-11-19).** The weight of an important node is
  the paths into it. A cluster has two minors where each minor is a choice worth making on its own,
  and one where the second would only be a smaller copy of the major. A major off the spine with no
  cluster of its own takes two paths from the branch's two arms, both of their first nodes, and
  needs both. Wind Power is the one such major. Orbital Stations is the one major that needs only another
  major, Rocketry, so a nation that can launch is one step from a working station (Ben, 2026-12-28).
- **A mastery needs both of its branch's rim majors**, and caps the branch with its travel buff at
  one and a half times a travel node's strength.
- Everything else hangs off one parent.

**No joints (Ben, 2026-11-19).** Nothing sits between two branches: a node that only glued two
neighbours' small buffs together was never a decision.

**Branches fan out.** A branch runs travel → its first **cluster** (one or two minors feeding a
major) → two arms → a cluster at the end of each arm → its mastery. The outer rings hold twice the
majors of the inner, so the tree is widest at the rim.

**Kit clusters lengthen the arms (Ben, 2026-11-03).** A branch that carries military kit is wider
than the common spine — the Digitisation tree's Force holds 21 nodes and Air & Signals 18. Each kit cluster is one or two minors feeding a major, laid in line along an existing
arm: its minors hang off the arm node before them, and the arm's next node hangs off its major, so
the arm's rim cluster sits later. A kit cluster is never a pair. **Kit minors on one subject are one
node (Ben, 2026-11-19)** — a technology's armour for the tank and for the soldier, a ship's
surface and submarine sensors — and a single item rides its cluster's major rather than a minor of
its own. **No kit node requires a node of another branch**: the tie between kit branches is
economic, later kit drawing computers off the shelf. A kit node opens one technology's item in
every class it fits.

### Pairs

**A pick-one pair is two majors in one cluster, each excluding the other.** Taking one closes the
other permanently. A pair cluster has one minor rather than two. Pairs are where an Era's traps live
(`ERAS.md` § Mistakes compound): the escalator against its stabilising twin, autarky against
interdependence, order now against Discontent later.

### Quests key the next age

**A quest counts toward the next age (Ben, 2026-12-28).** An age's tree carries a few quests, and holding enough of them
opens the next age's tree. The Digitisation tree carries **five, and any four open Space Colonisation**, beside reaching
space (`ERAS.md` § Era 1 → Era 2 gate). None is compulsory.

**The whole next tree opens at once.** No branch waits on a quest, so every nation that arrives has the same branches to
work. This supersedes the 2026-10-10 rule, under which each quest unlocked one branch of the next age.

**A later age has fewer branches than Digitisation**, all of them starting points (Ben, 2026-12-28). Space Colonisation has six.

A branch carries one quest at most. **A quest sits at the end of its branch and needs the branch's mastery (Ben,
2026-12-28)**, so passing an age means finishing most of the branches a nation chose. The one exception is *First Cargo to
Orbit*, which needs Rocketry. A quest also needs its RP cost and a **deed**: something the nation has
done or become, read from state the game already carries (`../META_LAYER.md`, `condition_set`).
Holding it gives a small bonus. A deed is visible before it is met, and so is the count toward the age.

**A deed is something the player can watch happen**: a building kept staffed for so many months, a rocket that lands, a war
won. It is never a counter invented to unlock a node.

**A nation keeps a deed record.** It holds two kinds of entry: a count of months in a row, and a mark for a thing done
once. The month passes before research flows, so a deed met this month completes its quest this month.

- **A month that falls short starts the count again**, from nothing.
- **A done deed stays done.** Losing the plant afterwards costs the quest nothing, even one not yet researched.
- **Counts start at zero in play.** No month of the settle counts, and a save from before the record loads at zero.
- **Every nation has a record, by the same rules.** A rival reads its own and never works toward a deed.

The research panel shows each quest's deed as it stands: how many hold this month, and how many months in a row.

### No placeholders

**A tree reserves no room for a system that does not exist (Ben, 2026-11-19; superseding the
2026-10-10 placeholder clusters).** A node that may be researched and does nothing is a cost with no
return. A system that lands — espionage, politics — brings its cluster into the tree with it, on the
arm it belongs to. A branch whose arm was held for such a system keeps its mastery on its other
arm's rim major alone; a kit run that now ends that arm is no requirement of the mastery.

### Cost

**An age lasts about eighty years (Ben, 2026-10-10)**, and the tree is priced to it: the richest
nation, researching without pause, completes the whole tree inside the age, and the median nation
reaches its first ring-2 major in about a year and a third (16 months), inside a band of fifteen to
twenty-one months, with its fastest tenth no sooner than a year (Ben, 2026-12-02: re-pinned to the
600 base's measured pacing).

**The base is set so that rivals reach space inside the age (Ben, 2026-12-02).** At 100 RP a
month no nation held Rocketry before 2024 and none launched by 2040: the age ran at a fifth of its
designed pace. The base is 600, and the pacing it is held to is space, read by the virtual playtest
over the sixteen library seeds to 2040: the first launch about 1995, the first station about 2005,
and the median major holding half the tree by 2000 and four fifths of it at 2040.

**Research costs three times the 2026-10-10 price (Ben, 2026-11-11: *"the game's pacing is far too fast"*).** The RP unit is tripled in the same change that makes the tick a month; RP accrual keeps its per-year value. The age's length and the first-major interval are re-measured against the new price, and the figures in this section are the measured ones.

**Measured under the 600 base (2026-12-02, the sixteen library seeds, 96 live months; ring-priced costs at a 600 RP unit, before the flat rule below):** the median nation reaches its first ring-2 major in **16 months**, its fastest tenth in 14, and every nation reaches one inside eight years. At the 100 base the same reading was 112 months and 102. Nations bunch because wealth no longer buys RP: they separate only by the research buildings they run. The credit line had read 124 months, 50 for the fastest tenth, and a quarter of nations never reaching one.

**A node costs its tier's base × the RP unit, and nothing else (Ben, 2026-12-10).** Every travel
node costs 1 unit, every minor 2, every quest 3 and every major 6, on any ring and at any date: the
ring multiplier and the date price index are both gone. Ring pricing made the Digitisation tree
1,160 cost units; flat it is 398, so the RP unit rose from 600 to **1,750** (×2.9) to keep the
age's length. The unit is a dial, set so that a nation
spending a typical research share reaches a power surge — a major — at steady intervals through the
age. That pacing is the property the price is tuned to and the sweep measures (Ben, 2026-10-10:
*"surges in player perceived power levels at similar intervals"*); the node count is never changed
to meet it. **Kit makes an age slower, and is not priced away (Ben, 2026-11-03):** the RP unit is
not re-tuned to absorb the cost the kit clusters add.

**Prices do not move with the date (Ben, 2026-12-10; superseding the 2026-11-13 rising prices).**
A node costs the same in the age's first month as in its last. The RP base is fixed too, so a nation
speeds up only by adding research buildings or the techs that raise national research. Unlocks
still never speed up by the calendar alone: *"we don't really want unlocks to speed up for average
games"* (Ben, 2026-10-15).

### What technology is for

Three touchpoints the rest of the game already names: the space-access gate (*Rocketry research
purchased*, `ERAS.md` § Era 1 → Era 2 gate); recipe unlocks (the `unlock_recipe` tech arm); and
province-ceiling relief — deeper mines and denser facilities are the sanctioned reliever of the
building ceiling (`../generation/PROVINCES.md` § The building ceiling).

**Military kit is researched in the age tree (Ben, 2026-10-27)** — rifles, launchers, guns, armour,
sensors and drones are nodes of the tree like any other technology, not a ladder of their own
(`../military/MILITARY.md` § Land — the classes). A kit item is what a unit's design may take; a
node that opens one names it as its unlock (`unlock_kit`), and the kit catalogue names the node —
two records of one link, held equal by the tree's check (Ben, 2026-11-03).

---

## The research queue

**A nation researches from a queue it can plan ahead (Ben, 2026-10-10).**

- **Anything may be queued**, however far out. Queuing a node queues its unheld requirements ahead
  of it — every group, the cheapest member where a group offers a choice.
- **RP flow to the head of the queue**; a node completes when its cost is met, and the remainder
  flows on to the next entry. With nothing queued the pool accrues and waits. The pool *is* the
  head's progress — RP the head has not consumed stay in the pool — so reordering the queue never
  strands research.
- **A quest whose deed is unmet is passed over, not blocking**: RP flow past it to the next entry,
  and it completes when its deed is met and its cost is paid.
- **Pick-one pairs are guarded**: a queue holding one side refuses the other.
- **Every entry shows its arrival date** at the current research rate.
- **The next age's tree shares the one queue** (BL-1612, early space researchable). Once its gate
  is met, its nodes queue **behind every entry of the current age's
  tree**, and the one
  pool reaches them only when no current-age entry waits on funding. Remove last, Clear and the
  arrival dates read the whole queue, the next age's tail included. A next-age entry whose gate
  lapses is passed over, not blocking, like a quest waiting on its deed.

**An AI nation's queue is filled by its scorer (Ben, 2026-10-10).** The scorer appends one frontier
node at a time, chosen by the relief it gives the nation's binding terms; it plans nothing beyond the
next node and issues no verb but *queue*. Once the nation meets the next age's gate, that tree's open
nodes are weighed beside the current tree's by the same rule, and a tie keeps the current tree's
node. The grant is recorded in `../ai/AI_OPPONENT.md` § 11.

---

## Effects no system reads yet

**A node's effect is authored in a machine form or declared unread.** Each effect names the lever it
moves — a recipe unlock, a structure unlock, a modifier on a named scalar, a mechanic key. An effect
whose lever no system carries yet is **declared unread** in code, and a harness holds the store to
that declaration, so a node never silently does nothing: it moves its lever or is listed as waiting
for one. Placeholders are the deliberate case of the same rule.

---

## What is open

- The RP unit — a dial for the sweep, set against the pacing rule under the free base.
- The goods basket research draws, and which research building draws it.
