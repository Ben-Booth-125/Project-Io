# Project Io — Needs Review

**Ben's review queue.** Readable mirror of [`NEEDS_REVIEW.json`](NEEDS_REVIEW.json),
which is canonical — the JSON wins on any disagreement.

> **Generated file.** Produced by `node tools/session/render_needs_review.js`.
> Edit the JSON, then re-run; hand edits here are overwritten.

Things here are waiting on **your judgement**, not on work. Three kinds:

| Kind | Meaning |
|---|---|
| **question** | An open call nobody has made. Not blocking — a blocking item is a backlog entry with `blocked_on` set. |
| **decision-taken** | A call made **on your behalf** so work could continue. Recorded so it can be *overturned* rather than quietly becoming precedent. |
| **observation** | Something noticed in passing, too small or too cross-cutting to file, that a human should still see. |

**How this differs from the neighbours.** [`review.json`](review.json) is a *blocker* list —
items blocked on a visual artifact only you can produce; work there cannot proceed at all.
[`backlog.json`](backlog.json) is *work*. Entries here are neither: they are questions and
reversible calls. If an answer creates work, file a backlog item and resolve the entry with
that item's id.

This queue is **transient**: resolved entries are pruned promptly rather than kept for
posterity — the reasoning lands in code, an authority doc, or a backlog item at the moment
the work happens, and that is the durable record. What stays here is what is still open.

*282 entries — 115 open, 167 resolved.*

---

## Open

### NR-1082 — Two disclosure tensions the NR-1066 doc pass found
*question · raised 2026-10-26 · from NR-1066 doc pass*

(1) A rival's treasury is private (Ben, 2026-10-26), but DISCOVERY.md § The operational fog says an open book shows "flows, balance", and FINANCE.md § Surfaces gives the Profitability ledger one row per nation, so a rival's filed return could expose its treasury. Whether a rival's return is readable at all is unruled. (2) The Industry lens, kept, weights rival plants by output_quantity, against "production stays private" (DISCOVERY.md; TOOLTIP.md). Also: the seat screen lists every major's treasury before play.

**Why it matters.** Each decides what the player can see of a rival nation.

- (1) A: a rival's return is unreadable; B: readable without its balance line. (2) A: the Industry lens shows rival plant count or presence, not output; B: output is public through the lens.

> **Recommendation:** (1) B; (2) A. The seat screen is a pre-play pick, so it may show treasuries.

*Files: `docs/ui/DISCOVERY.md`, `docs/economy/FINANCE.md`, `docs/ui/LENSES.md`*

### NR-1086 — Why are strategic nuclear weapons never fired, now there is no catastrophe?
*question · raised 2026-10-26 · from era catastrophe retirement design pass*

Ben ruled tactical nuclear use permitted and strategic never fired (MILITARY.md § Missiles), the same day the Era catastrophe retired. The old reason - 'firing one is the catastrophe' - is gone. The rule stands as written, with the arsenal acting through Alarm alone.

**Why it matters.** A rule with no stated cause reads as arbitrary to the player, and the AI needs to know what an arsenal is for.

- A: keep the rule; the arsenal is pure deterrence through Alarm
- B: allow strategic use with ruinous consequences (sentiment collapse with every nation, climate strain, the target razed)
- C: strategic use only in answer to a strategic strike (second-strike only)

> **Recommendation:** A for v0.3.0: cheapest and legible; revisit B once war goals and peace exist.

*Files: `docs/military/MILITARY.md`*

### NR-1090 — "Refit" now names two things
*question · raised 2026-10-27 · from sprint 58 refit lane*

MILITARY.md § Land — equipment, refit and manpower already uses "refit" for refilling a wounded unit's HP. The new verb uses it for changing a unit's type. The doc says they are distinct, but GLOSSARY.md settles neither.

**Why it matters.** One word for two mechanics confuses the player and the action dictionary.

- A: "Refit" is the type change; the HP refill becomes "Replenish"
- B: keep "Refit" for HP; the type change becomes "Upgrade"
- C: leave both

> **Recommendation:** A. The button on the unit card already reads Refit, and replenish is the military term for refilling men and kit.

*Files: `docs/military/MILITARY.md`, `docs/GLOSSARY.md`*

### NR-1094 — A retired recipe slot is a new pattern
*novel-work · raised 2026-10-27 · from BL-1438 (retire construction capacity) lane*

Recipe ids are list positions saved in every building, so the five capacity-yard recipes cannot be deleted. They stay in recipes.lua with retired = true and no inputs or outputs; the loader refuses a retired recipe that names any; a building running one idles but still pays wages. The capacity resource keeps its enum slot, price and spoilage so old stock decays.

**Why it matters.** No doc owns retiring a recipe; the next retirement will copy this.

- A: write the pattern into PRODUCTION.md as the rule
- B: also demolish or refund retired-recipe buildings on load

> **Recommendation:** A now; B only if old saves matter before v1.0.

*Files: `scripts/recipes.lua`, `docs/economy/PRODUCTION.md`*

### NR-1107 — A front key may now sit across the border
*novel-work · raised 2026-10-31 · from Lane F report, sprint 61 (BL-1441 front edge cases), 2026-10-31*

A span whose every tile an earlier span already claimed used to be dropped, leaving a front unnamed. It is now keyed by the lowest unclaimed tile on the neighbour's side. The lane wrote the rule into MILITARY.md § Fronts. Rival front assignment also now skips a front no march can reach (front_reachable); a player-assigned unit with a refused march is still re-issued each tick.

**Why it matters.** An authority-doc rule changed inside a defect fix. Digests did not move.

> **Recommendation:** Accept; the key is an identity, not a place.

*Files: `docs/military/MILITARY.md`, `src/world/fronts.cpp`*

### NR-1112 — State port siting has no doc home
*novel-work · raised 2026-10-31 · from Lane G report, sprint 61 (BL-1420 lane and port defects), 2026-10-31*

A coastal capital's state port sits on the coastal tile nearest the capital, a rule stated only in a code comment. On seed 40 that tile lay in a sea pocket joined to open water only across a hex diagonal, which the four-step lane walk cannot cross, so no lane left it. The lane added a preference for open sea (the largest four-connected piece of the six-connected sea) in code only.

**Why it matters.** A generation rule with no authority doc. It moves D_land on every seed with such a pocket.

> **Recommendation:** Write the siting rule, open sea included, into LOGISTICS.md § 4b beside the harbour rules.

*Files: `src/world/state_industry.cpp`*

### NR-1113 — Alarm's new vocabulary: five factors, three modifier subjects
*novel-work · raised 2026-10-31 · from Lane S report, sprint 61 (BL-1458 sentiment emitters, BL-1432 Alarm as sentiment), 2026-10-31*

To make Alarm's RELATIONS § 6 causes emit, the lane added five sentiment factors (technology_visible, facility_visible, border_force, trade_severed, unrest_visible authored zero), three modifier subjects on the meta layer (alarm_toward multiply, alarm_tell add in points, alarm_decay multiply) read by nation_tech.cpp, and widened the tech-store audit grammar (a points subject; "N% faster" reads as +N). A large facility is a state asset costing at least 450 (launchpad, airbase; not the university). 14 Digitisation effect rows now write Alarm; six stay unread (no Nuclear Plant, no accord-partner store, "spike" and "drift" ambiguous, no capability-only scale, no world-wide decay scale).

**Why it matters.** New META_LAYER vocabulary and five enumerators no doc named. The emitter module sentiment_emitters.cpp has no owning doc section beyond RELATIONS § Who emits.

> **Recommendation:** Accept; write the five factors into RELATIONS § Who emits and the three subjects into META_LAYER at merge.

*Files: `src/world/sentiment_emitters.cpp`, `src/world/modifier_set.hpp`, `tools/session/tech_tree_store.js`*

### NR-1126 — Major opening kit: most processor slots fail Pass 3, and majors run near break-even
*question · raised 2026-11-03 · from BL-1473 lane, branch worktree-agent-a1fb67f8f6d2e0152 at 14aefef5; quick-tier census 2026-11-03*

Quick tier (seeds 0, 28, 46, 12; 20:4; 20 quarters). Parity improves: treasury spread median 21x -> 2.0x (Standard) / 1.7x (Rich-core); buildings 13x -> 2.3x. Workability falls: Standard median net +1 per quarter, 8 of 16 majors losing money (baseline median +910, about a quarter losing); Rich-core median +255, 6 of 16 losing, none broke. Cause: kit processors fail Pass 3. Steel, refined fuel and power fail the want bound, which is body-wide, so the minors' walk already covers them; food rations, refined copper and machinery fail spare input, since one extractor per raw does not cover a plant at t_idle. Standard places a median of about 2-3 of its 6 processors. Also unbuilt: the logistics slots, so majors keep 2-47 nodes and their bills.

**Why it matters.** The doc says each kit processor runs on day one; on these seeds it mostly does not stand. The kit is not merged to main until this is decided.

- Exempt kit processors from the want bound (keep chain-feasible and sized)
- Read want at the major's own markets rather than the body
- Size kit extraction to its processors (enough feed for each slot)
- Build the logistics slot cap as the doc says

> **Recommendation:** The first and third together, then the fourth; re-run the census on both kits.

*Files: `docs/generation/CORPORATION_GENERATION.md`, `src/world/opening_kit.cpp`*

### NR-1127 — Novel seam: generation helpers exposed through corporation_generation_detail.hpp
*novel-work · raised 2026-11-03 · from BL-1473 lane*

The kit reuses Pass 3 helpers, so they moved from an anonymous namespace into namespace corpgen behind a new detail header. No doc owns that seam.

**Why it matters.** It lets other TUs call generation internals directly.

> **Recommendation:** Accept as the kit's seam; note it in CORPORATION_GENERATION.md if kept.

*Files: `src/world/corporation_generation_detail.hpp`*

### NR-1128 — Kit logistics cap: hubs stacked at the capital stay outside the two hub slots
*decision taken on your behalf · raised 2026-11-03 · from BL-1473 cold review, finding 6*

The cap counts every node on the capital tile as the capital's source, outside the slots, and stack_logistics_hubs may still stack hubs at a capped major's capital. Kept that way: stacked capital hubs are read as the source's capacity (the doc's "4 + the source"), so the cap bounds the network's reach, not the capital's throughput.

**Why it matters.** A major can carry more than two hubs' bill if its capital stacks. Counting them against the slots would bound the bill but could starve the capital's Logistic Points.

> **Recommendation:** Keep; revisit if the census shows capital stacks driving a major's bill.

*Files: `src/world/opening_kit.cpp`, `src/world/logistic_points.cpp`*

### NR-1130 — Rival embargo bars and the offer cooldown: calls taken in the relations lane
*decision taken on your behalf · raised 2026-11-03 · from BL-1480 (war loose ends), BL-1481 (rival embargo)*

(1) Embargo enacts above utility 0.20 and repeals below 0.10 - no range was ruled; at 0.30 no rival ever embargoed (0.10: 713 pair-ticks, 0.20: 38, 0.30: 4). Census: 3 enacted, 3 repealed, none on the player. (2) The 4-tick peace-offer cooldown sits in offer_peace itself, so it binds the player too; the ledger disables Offer peace and names the quarters left. (3) War dispatches post to Field with no speaker.

**Why it matters.** An embargo can prop itself up: it cuts the target's cargo, which removes the author's trade-exposure cost and raises its own Alarm through trade_severed, until decay lifts it. All three census embargoes still lifted.

> **Recommendation:** Keep all three; revisit the bars if embargoes stop lifting once Trust can fall further (NR-1129).

*Files: `src/world/corp_ai.cpp`, `src/world/war.cpp`, `src/core/session_history.cpp`*

### NR-1131 — Rivals fortify any border-province tile their units stand on
*decision taken on your behalf · raised 2026-11-03 · from BL-1478 (bunker retune)*

'Widen to border posts' was read as any of the rival's own tiles with its units on them, in a province that holds a tile of a hostile front - so a garrison posted inside a border province is fortified where it stands. Written into AI_OPPONENT.md § 11's bunker entry as the ruling's widening. Rival bunkers over 16 seeds: 1 -> 15 (13 completed); none for the player.

**Why it matters.** Narrower reading (garrison post tiles only) would build fewer. The roughly 15x bunker spend moved seed 46's G1t50 85.7 -> 83.1.

> **Recommendation:** Keep.

*Files: `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1132 — Kit: a major's kept foundings no longer refund into the flat treasury
*decision taken on your behalf · raised 2026-11-03 · from BL-1473 fix round, release_kit_foundings*

The opening reserve refunded founding payments (state plants, ports) a major made from its history chest. With the flat treasury replacing that chest, every founding of a major is zeroed, kept or removed, so the reserve refunds nothing and every major enters the settle at exactly the kit treasury (seed 0: 1,442 credits of refunds gone on Rich-core). The brief named only removed foundings.

**Why it matters.** Without it a major that founded a kept port opens above the flat figure.

> **Recommendation:** Keep.

*Files: `src/world/opening_kit.cpp`*

### NR-1133 — Kit: refined fuel, power and ordnance slots are never wanted, so they substitute
*question · raised 2026-11-03 · from BL-1473 calibration, quick tier*

On every major the refined fuel, power and (Rich-core) ordnance slots fail the want bound and fall down the ladder to another processor. Nothing generation reads draws refined fuel; power want is per grid and grids read as fed; units' ordnance draw is not in the want reading. The doc says each kit processor runs on day one; these three never stand as named.

**Why it matters.** The kit's named energy and military-supply lines are absent from every major's opening; the slots become other plants.

- Count those real draws in the want reading (building fuel upkeep, unit ordnance, grid need)
- Replace the three slots in the kit with goods that are wanted
- Accept the substitution

> **Recommendation:** Count the real draws: the goods are wanted in play, and generation is blind to it.

*Files: `docs/generation/CORPORATION_GENERATION.md`, `src/world/opening_kit.cpp`*

### NR-1134 — Build times anchored at x2/3, so a mine takes 120 days
*decision taken on your behalf · raised 2026-11-05 · from BUILD_DAYS_SCALED (BL-1499)*

Ben chose "scale all down, keep the differences" without naming the anchor. Taken: extraction 180 to 120, the rest x2/3: bunker 60, processing 180, base 240, university 300, launchpad 360.

**Why it matters.** A processor at 120 instead would mean x4/9 and much faster builds overall.

### NR-1135 — Occupation defaults
*decision taken on your behalf · raised 2026-11-05 · from OCCUPATION_MOVES_FRONT (BL-1502)*

Taken: an empty tile is occupied on entry, with no stay needed; an occupied tile's output is denied to its owner and not gained by the occupier; occupation needs a war, in Ben's words "when at war", while push stays open under one-way hostility and without a war still stops at the first tile. Rivals' pushes take ground under the same rule with no new grant, since push is an existing verb.

**Why it matters.** Sets how fast wars move the map. Hostility without war taking no ground is the reading to confirm; the rival reading is the one to check against the AI register.

### NR-1136 — A convoy with no way round
*decision taken on your behalf · raised 2026-11-05 · from CONVOY_REROUTES_FRONTS (BL-1505)*

Ben chose re-route. Taken for the case with no route: dispatch refused with a surfaced reason; in-flight cargo returns to origin. A neutral third nation is not bound by the front.

**Why it matters.** Returning cargo is not captured, so war does not seize goods; capture was the other option on the form.

### NR-1137 — "Same amount" read as same at the handoff
*decision taken on your behalf · raised 2026-11-05 · from FLAT_HANDOFF_TREASURY (BL-1498)*

Today majors share 12,000 before the settle and reach 16,994-36,214 when play starts. Taken: one figure set at the handoff, after the settle.

**Why it matters.** Setting a value after the settle could read as a clamp; it is written as the kit's grant.

### NR-1138 — Small defaults on the UI list
*decision taken on your behalf · raised 2026-11-05 · from Sprint 63 playtest list*

Taken, stated to Ben before the form: scrub stays round; rail Track reads Railroad; drag-select is own units with shift to add; trades gate on the viewed market only; alerts are not dismissable; the side-by-side nation scan goes.

**Why it matters.** Each is a one-line reversal if he disagrees.

### NR-1139 — Schooling and University are not in the Build door
*question · raised 2026-11-05 · from CONSTRUCTION_FOLDS (BL-1513)*

Read from selection_panel.cpp:4764: the door lists Port, Marketplace, Launchpad, Hub and Station under Infrastructure, Base, Airbase, Bunker and Research Institute under Military, and no Schooling or University. The form did not ask.

**Why it matters.** If unintended, players cannot build them, and Research Institute under Military reads oddly. Fold them into the construction pass, or leave?

### NR-1140 — What 96 px does beyond the top rung
*decision taken on your behalf · raised 2026-11-05 · from TILE_RES_96 (BL-1523)*

Ben ruled the master at 96 px and the top rung lowered to about 96 px. Written beyond that: the lower zoom rungs halve from about 96; and a 4K-height window now magnifies the top rung about 2x (computed), where the 2026-10-10 ruling accepted about 1.7x. TECH_FOUNDATIONS.md keeps a benchmark measured at 128 px, labelled as such.

**Why it matters.** Halving lowers every zoom level, not only the closest, and 4K play looks softer than the accepted figure.

### NR-1145 — Novelty: research is priced as a share of the chest, so a smaller chest cuts research
*novel-work · raised 2026-11-07 · from Opening lane stage 1*

Research takes up to 14.3% of the chest per quarter, and points follow the square root of credits. A much smaller flat chest therefore also slows research, a coupling no doc states as an opening lever. The opening lane reads research per quarter on each chest rung.

**Why it matters.** The opening chest ruling may move the tech pace as well as construction.

### NR-1146 — Wind Power, Upkeep, University: the calls the small lane took
*decision · raised 2026-11-07 · from Sprint 63 small lane (WIND_TURBINE, RESEARCH_IN_RETURN, SCHOOLING_DOOR)*

WIND: a major at ring 2, cost 12, needing Fuel Economy III and V, the first node of each arm. Grammar says two minors, so this is a new shape; the alternative is a real cluster with two new minors you author. Rivals first differ at quarter 132 on seed 46, none within 40 quarters on seeds 0 and 46. UPKEEP: the Balance segment "Force" became "Upkeep", because one figure holds garrison and space; a separate line needs a new saved field. LAUNCH COST stays outside the return, as construction does. UNIVERSITY: 100 RP a quarter against an institute's 50, at 400 cr against 300, on a constant still marked unmeasured, and it also raises qualification, so it is better on both counts. No tree node gates Schooling or University, so both open on day one subject only to the stratum gate. On the verify world the player holds no City, so University mostly refuses. OLD SAVES: a queued Wind Power with Fuel Economy V not held waits forever and reads "not in 120 y"; a shift-click off and on recovers it, and a rival in that state stops picking. The state needs an old save.

**Why it matters.** University is now reachable on an unmeasured number, and wind is a new shape in the tree's grammar.

> **RESOLVED.** Ben, 2026-11-09: WIND keeps the new shape. The Upkeep, launch cost and University calls were not asked.

### NR-1148 — Rival march supply: the calibrations and readings inside your grant
*decision · raised 2026-11-07 · from BL-1540 (rival march supply)*

You allowed fall back on 2026-11-07. Taken inside the grant: plain ground is worth 500 and a goal 1000, so plain ground stops being worth a march at about share 590. A front stops being a reason once all of a nation's goals in that war are taken; a nation with no goals keeps its reason. A force with goals left but refused the push holds on hungry ground, because a fall back would re-assign straight back with no stored state. Liberation of own occupied ground is weighed as plain ground. The pool is not read, and 10 units starved on pool shortage at 20 quarters.

**Why it matters.** These set when a rival goes hungry for a prize, and at 20 quarters 6.2% of opening units still starve.

### NR-1149 — Novelty: the settle prices buildings separately from play
*novel-work · raised 2026-11-07 · from BL-1497 (opening cost curve)*

Foundings and every settle tick use the authored bills; play uses the raised curve, through a registry swap. That holds every kit identical, and it means 31 sites on 23 majors still building at handoff draw the live bill for their remaining days.

**Why it matters.** Two price tables for one building are a new seam, and first-quarter bills are not perfectly equal between majors.

### NR-1150 — Rival march supply: three calls after merge
*question · raised 2026-11-07 · from BL-1540 (rival march supply)*

CLOCK: rivals score fronts once a year, while a unit with no supply dies near day 210. Scoring fronts every quarter (and nothing else) takes men lost from 6.7% to 4.4% at 20 quarters, but the march-off-and-return loop count goes from 9 to 31. Not shipped. HOME LEAK: 5 of 21 fall backs at 20 quarters land in the capital province and are then posted home for good; telling them from the deliberate home garrison needs a new saved field. RANGE: ground within 8 straight hex steps of a goal is worth the goal; past it a hungry march holds, 7 refusals in 20 quarters across 16 seeds, all with a goal left.

**Why it matters.** Each sets how often rivals lose men to hunger against how steadily they hold a war.

> **RESOLVED.** Ben, 2026-11-09: CLOCK: score fronts quarterly. HOME LEAK and RANGE were not asked.

### NR-1151 — Opening climb: where it lands, and the calls taken inside it
*decision · raised 2026-11-08 · from BL-1497 (opening cost curve) and BL-1545..1549 (steel trade rulings)*

Measured on the merged lane, 16 seeds, 64 majors, 80 quarters: the reference mine costs 5.2 months of net at the opening and 3.9 at year 20; 10 of 64 majors reach 1 month; median 4 buildings completed by year 20; 7 majors never build; 1 below zero by q80. The target of about 1 month at year 20 is not met. Calls taken: the Logistic Point constant 3.98 was calibrated on the summed q20 draw (the median major draws 0); the dead corporation-era Marketplace estimate in corp_ai.cpp was converted to points, not deleted; settle-day construction arrears bill at the authored row. Late trade fell 17% and late stranded coal rose 8.0 -> 14.3 after the review fixes, cause untraced. The kit Marketplace laid a new building for only 4 majors.

**Why it matters.** The climb is the sprint's top item and lands at about a third of the target pace.

> **RESOLVED.** Ben, 2026-11-09: playtest the opening first, then decide.

### NR-1152 — Doc drift: two claims the code cannot settle
*question · raised 2026-11-08 · from BL-1525 (playtest doc drift)*

WATER: SELECTION.md and resolve_unit_order ignore every water tile on a right-click, but march_check accepts a land unit onto its own coastal water, naval types exist, and MILITARY.md says the owned-coast rule stands for marches. So a right-click can never order a march the verb allows. COMPETITION: MENU.md says competitors' buildings appear in the Market Ledger; the ledger only uses buildings to list which nations are present (nations_in_market), and ledgers/market.md has no such surface.

**Why it matters.** Each is either a doc to correct or code owed; the docs are the authority, so neither can be settled by reading the code.

> **RESOLVED.** Ben, 2026-11-09: WATER: right-click stays land only; the march verb and doc narrow to match. COMPETITION was not asked.

### NR-1153 — Elimination defaults: treasury to the conqueror, debt written off, a lost campaign spectates
*decision taken on your behalf · raised 2026-11-09 · from main session, designing elimination on Ben's form answer*

Ben asked to design elimination of a landless nation. Taken: wars close as white peace with no truce; relation rows clear; units disband; a positive treasury passes to the conqueror (conserves money); a debt is written off; the nation stays a flagged record; the player's end is a lost campaign, then spectate.

**Why it matters.** Each default moves what conquest pays and what losing means.

- Keep the defaults
- Treasury destroyed instead of passed
- Debt inherited by the conqueror
- Player's end returns to the menu instead of spectating

> **Recommendation:** Keep the defaults.

*Files: `docs/politics/NATIONS.md`, `docs/politics/RELATIONS.md`*

### NR-1141 — Naval design details I filled in behind your form
*decision taken on your behalf · raised 2026-11-05 · from SEA_THEATRE (BL-1430), MILITARY.md § Sea*

Your form settled the shape; I wrote these to make it whole. (1) A blockade closes the port for everyone, neutrals included, with no Alarm cost to the blockader. (2) Prize cargo goes to the raider's nearest own port in range, or is sunk. (3) An escort covers its own nation's cargo, not a friend's. (4) Submarines count for nothing in sea control. (5) Mission reach is a per-class range over water from any own port. (6) A landing is refused on a neutral's coast. (7) Ship hulls are one new good, made at the Arms Works. (8) Sea fights keep no battle record: a damaged ship breaks off home. (9) A ship's attack never reaches the shore, since you did not pick bombardment.

**Why it matters.** Items 1, 3 and 6 decide how third parties feel a sea war; item 8 means sea fights read differently from land battles.

### NR-1181 — Seven sea-day details taken inside the sea theatre core
*decision taken on your behalf · raised 2026-11-06 · from SEA_THEATRE (BL-1430)*

Taken so the core could land; each is one line to change. (1) A ship working a zone spreads its presence 1/N over the zone's provinces, as a wing's day does. (2) A ship fires when its side found a target even with no mission; a broken-off ship does not fire. (3) Refit at the home port costs goods only, no recruits. (4) A hire spends sea recruits and refunds them only if its port is lost before it stands. (5) A ship working a zone that holds its own mouth does not mend there; only a ship broken off or recalled does. (6) A ship that loses its home re-homes to the nearest own port BY WATER, and disbands if it can reach none, even with a port on another sea. (7) A blockade order is legal on any in-range water; its target and effect arrive with BL-1530 (sea control and blockade).

**Why it matters.** (1) makes a larger zone thinner, which is the trade-off the zone choice is meant to carry. (2) means a ship in transit can start a fight.

### NR-1182 — Ship refit: four calls taken inside the ship kit
*decision taken on your behalf · raised 2026-11-06 · from SHIP_KIT (BL-1527)*

Taken so the item could land; each is small to change. (1) A refitting ship is in dock: it neither fights nor can be hit. A land refit fights on its old kit, so this differs, and a ship can dodge fire by refitting, at the price of goods and its muster days. The alternative is hittable in dock. (2) In dock it still draws quarterly supply and does not mend. (3) A broken-off ship must be recalled to no mission before it can refit, as MILITARY.md says. (4) Base kit draws nothing beyond the hire goods, mirroring airframes, so ship hulls have no demand until the naval branch (BL-1528) opens later kit.

**Why it matters.** Call (1) sets how a blockaded fleet can behave once BL-1530 (sea control) counts presence: a docked ship would not count, and could not be sunk at its mouth.

### NR-1183 — Raid: calls taken inside BL-1529 (patrol escort raid)
*decision taken on your behalf · raised 2026-11-06 · from SHIP_KIT (BL-1527)*

Taken so the item could land; each is small to change. (1) A refitting ship is in dock: it neither fights nor can be hit. A land refit fights on its old kit, so this differs, and a ship can dodge fire by refitting, at the price of goods and its muster days. The alternative is hittable in dock. (2) In dock it still draws quarterly supply and does not mend. (3) A broken-off ship must be recalled to no mission before it can refit, as MILITARY.md says. (4) Base kit draws nothing beyond the hire goods, mirroring airframes, so ship hulls have no demand until the naval branch (BL-1528) opens later kit.

**Why it matters.** Call (1) sets how a blockaded fleet can behave once BL-1530 (sea control) counts presence: a docked ship would not count, and could not be sunk at its mouth.

### NR-1184 — Blockade: calls taken inside BL-1530 (sea control and blockade)
*decision taken on your behalf · raised 2026-11-06 · from SHIP_KIT (BL-1527)*

Taken so the item could land; each is small to change. (1) A refitting ship is in dock: it neither fights nor can be hit. A land refit fights on its old kit, so this differs, and a ship can dodge fire by refitting, at the price of goods and its muster days. The alternative is hittable in dock. (2) In dock it still draws quarterly supply and does not mend. (3) A broken-off ship must be recalled to no mission before it can refit, as MILITARY.md says. (4) Base kit draws nothing beyond the hire goods, mirroring airframes, so ship hulls have no demand until the naval branch (BL-1528) opens later kit.

**Why it matters.** Call (1) sets how a blockaded fleet can behave once BL-1530 (sea control) counts presence: a docked ship would not count, and could not be sunk at its mouth.

### NR-1185 — Landings: calls taken inside BL-1531 (troop landings)
*decision taken on your behalf · raised 2026-11-06 · from SHIP_KIT (BL-1527)*

Taken so the item could land; each is small to change. (1) A refitting ship is in dock: it neither fights nor can be hit. A land refit fights on its old kit, so this differs, and a ship can dodge fire by refitting, at the price of goods and its muster days. The alternative is hittable in dock. (2) In dock it still draws quarterly supply and does not mend. (3) A broken-off ship must be recalled to no mission before it can refit, as MILITARY.md says. (4) Base kit draws nothing beyond the hire goods, mirroring airframes, so ship hulls have no demand until the naval branch (BL-1528) opens later kit.

**Why it matters.** Call (1) sets how a blockaded fleet can behave once BL-1530 (sea control) counts presence: a docked ship would not count, and could not be sunk at its mouth.

### NR-1186 — Sea UI: calls taken inside BL-1534 (sea UI), and its live click is owed
*decision taken on your behalf · raised 2026-11-06 · from SHIP_KIT (BL-1527)*

Taken so the item could land; each is small to change. (1) A refitting ship is in dock: it neither fights nor can be hit. A land refit fights on its old kit, so this differs, and a ship can dodge fire by refitting, at the price of goods and its muster days. The alternative is hittable in dock. (2) In dock it still draws quarterly supply and does not mend. (3) A broken-off ship must be recalled to no mission before it can refit, as MILITARY.md says. (4) Base kit draws nothing beyond the hire goods, mirroring airframes, so ship hulls have no demand until the naval branch (BL-1528) opens later kit.

**Why it matters.** Call (1) sets how a blockaded fleet can behave once BL-1530 (sea control) counts presence: a docked ship would not count, and could not be sunk at its mouth.

### NR-1187 — Opening fleets: calls taken inside BL-1532 (opening fleets)
*decision taken on your behalf · raised 2026-11-07 · from OPENING_FLEETS (BL-1532)*

Taken inside your form answers so the item could build; each is one line of scripts/world_gen.lua or one rule to change. (1) Minors open with no ship: "fixed kit fleet" read as no history fleet at all, and the kit is a major's. Minors will raise fleets only through BL-1533 (rival fleets). (2) The fixed shares are two destroyers, one capital ship, one submarine, one transport: five ships, list value 7,200 credits at hire prices. (3) A port berths three opening ships; the rest spill to the next-nearest sea port. With the kit capped at one port, most majors berth all five at one port. (4) "Nearest the capital" is straight-line hex distance, tile id breaking ties. (5) The sea pool opens on 100 recruits, enough to raise one capital ship or three destroyers. (6) "Prefer the sea": the kit cap's LAST port slot admits only a sea-mouthed port while one stands on the major's ground and none is kept; kit cover still picks which. A lake port is still legitimate logistics (lanes cross lakes), so generation still places them. (7) Opening ships lie docked at their mouths with no mission, and a docked ship counts as present in its mouth's province, so two majors hostile at the opening that share a coastal sea province would fight from day one. None did in the 16 seeds' settle (no ship lost HP), but play may. Alternative: docked ships with no mission are not engaged until a war is declared in play.

**Why it matters.** Call (7) decides whether a fleet can be sunk in harbour before its owner has given an order. Measured: 16 seeds, 425 ships, 85 of 94 majors with a fleet, cover unchanged by the cap rule (76 -> 76).

### NR-1190 — Arms Works open unfed where steel or machinery is out of reach
*decision taken on your behalf · raised 2026-11-08 · from FORCE_EQUIPMENT (BL-1551)*

Most majors cannot feed an Arms Works at generation: their machinery slot itself fails for want of refined copper. The kit then substituted the arms slots into more steel, silicon or rations, so no major held a works. To honour "majors open with Arms Works" the arms recipes are exempt from the want and feed gates: the works stands idle until its inputs arrive, and pays its upkeep meanwhile.

### NR-1191 — Force sizing: income read as operating surplus; the landing hire sits outside the target
*decision taken on your behalf · raised 2026-11-08 · from FORCE_SIZING (BL-1552)*

Two calls. Income is the mean of the last four returns of income plus taxes less expenditure, maintenance and wages, floored at zero, so a nation is not sized on gross takings it has already spent. The landing force hired for a ready transport (Ben, 2026-11-08) stays outside the target, since it is a mission need rather than a standing force.

### NR-1192 — Minor income: floor applies to every nation; garrisons use the 0.50 ceiling; digests moved
*decision taken on your behalf · raised 2026-11-09 · from MINOR_PLANT_FLOOR (BL-1616), GARRISON_INCOME (BL-1617)*

Three calls. The plant floor visits every nation, because majors are not known until after the walk; the kit then replaces a major's floor firm. Garrisons are paid at the 0.50 force ceiling, not the threat-scaled share, so a minor is not stripped by its first reading. The opening chest cut now reserves only the 20-man token's pay. Measured on four seeds: 22 of 112 minors still open plantless, and 15 of the 23 broke rivals at tick 40 are among those. World digests moved and wait on the re-bless.

### NR-1215 — Missiles: a magazine assembled from kit goods, or a market good of its own?
*decision taken on your behalf · raised 2026-11-11 · from BL-1431 (missiles and satellites) lane*

MILITARY.md § Missiles says a missile is a good fired by a launcher and consumed. The lane built it instead as a per-nation magazine (up to 64 of each kind), stocked by buying kit goods off the nation's own shelves at posted prices. That avoids widening the resource arrays, an envelope bump and moved digests, but a missile is then never traded, priced or shipped. It also took two first-cut calls: tactical warheads need the Uranium Enrichment node, and the rival scorer prices nuclear Alarm at 100 credits a point.

**Why it matters.** A market good makes missiles a trade lever (embargo, scarcity, sale to a rival). A magazine keeps them a pure force cost. The doc now says both and must say one.

- Keep the magazine; reword the settled line
- Make missiles market goods (resource arrays widen; envelope bump; digests move)

> **Recommendation:** Keep the magazine for v0.3.0: the force cost is what the design leans on, and goods trade can follow. Uranium Enrichment and the Alarm price are in-band first cuts.

*Files: `docs/military/MILITARY.md`, `src/world/missiles.cpp`, `src/world/missile_params.hpp`*

### NR-1216 — UI scale: should the canvases shrink with the UI, or keep their size?
*decision taken on your behalf · raised 2026-11-11 · from BL-1495 (UI scale down) lane*

The 2026-11-05 mechanism drew the whole frame at 0.875, canvases and hit-testing included. Your 2026-11-10 ruling says the default is a 12 px font and everything in the chrome scales with it. The main session's brief added "canvas ground does not scale", which you did not say, and the lane removed the 0.875 frame scale on that line. So the map now draws at 1.0: about 14% larger on screen than before, while the chrome is 0.75 of its authored size and the canvas gains the room the chrome gave up.

**Why it matters.** Tile, unit and marker sizes on the map read about 14% larger than at your last playtest. That is a look call only you can make.

- Keep the canvas at 1.0 (the map gains room and keeps tile size)
- Scale the canvas with the UI factor too (the map shrinks with the chrome)
- Restore a separate canvas factor (e.g. 0.875) on its own dial

> **Recommendation:** Keep the canvas at 1.0: the map has its own zoom, so a smaller tile is a zoom-out away. Decide at the live look.

*Files: `docs/ui/LAYOUT.md`, `src/ui/ui_scale.cpp`, `src/core/app.cpp`*

### NR-1163 — v0.3.0 (military) is not cut and the naval branch is unmerged, while v0.5.0 builds space war
*question · raised 2026-11-10 · from space-mechanics session, standing rule on milestone order*

ROADMAP says the numbers are naming order, not build order, and you asked for v0.4.0 and v0.5.0 now. But space battles, blockade and war-on-every-body build on the campaign military, and sprint 64's naval system sits on claude/naval-warfare-system-b0d978, unmerged. Space combat is built standalone on the orbital graph, not on the sea theatre.

**Why it matters.** If the naval branch merges later it may want to share interdiction rules with space convoys.

- Fine as is
- Merge naval first and reconcile interdiction

> **Recommendation:** Fine as is; reconcile at v0.6.0.

*Files: `docs/military/SPACE_FLEETS.md`*

### NR-1203 — Launch goods sit on the wrong shelves: their trade routes rank too low to move (measured)
*question · raised 2026-11-10 · from BL-1630 lane report*

With a staffed pad bidding for its launch lot, plants appear (seed 0: 5 components, 10 propellant by 2000), but the goods pile on different markets of the one body: 2015, 47582 holds 1,468 components and 21 propellant; 47599 and 47665 hold 1,542 and 788 propellant. 0 launches through 2015. MEASURED (experiment lane, seed 0): the ceiling does silence some wants, but auto trade already sizes to them (BL-1547, dispatch_absorbable), and every route exists overland. What blocks is RANKING: auto trade ranks by margin per trade point, and launch goods move few units per point (components 0.13, propellant 0.6), so their routes rank #68-#141 of ~250 at the source and the points run out first (272 "no points left" against 3 sends in the sample). Logistic Points by value also bite: a component draws 77.9 LP, a propellant unit 16.1. EXPERIMENT (branch worktree-agent-a9f2b8a287ef3a8e6, 8aa5f49b, NOT merged): routes into a market with a silenced want rank first. Result: first rival launch 1992, 3 by 2005, 4 by 2015 (vs none). Cost: pads completed by 2000 fall 7 to 4; treasuries 2015 947k to 629k; market_viability quick G1 at tick 50 86.0 PASS to 80.8 FAIL (target 84). It moves every good from ~1970. OPTION D MEASURED (branch worktree-agent-a83d4ca4b411f9d7d, bbcb17b5, NOT merged; switch launch_draws_body_wide, off byte-identical): a good the home shelf cannot cover may come whole off another market on the home body where the nation owns ground, ascending market id, at that market's price, no haul charge. Seed 0 to 2010: first rival launch 1993; 4 launches by 2000 (Teishe: a comms satellite, then a station core; Thuamuas and Tososhei: comms satellites); none added 2000-2010; 7 of 11 padded nations still refused at the shelf, cause unprobed. Pads unchanged (7 by 2000, 11 by 2010). Treasury sum 2000: -87k. market_viability quick: identical (it ends ~1972, before Rocketry, so it cannot see D). RULING (Ben, 2026-11-10): D is rejected; no global pools for goods (written into SPACE_ASSETS.md). Measure B next. Ben also raised a fourth shape: a Launchpad produces boost, a good on its market, so the economic draw happens over time; a launch consumes boost by the distance in space. FORM (Ben, 2026-11-10): build boost now alongside the B measurement: a pad burns propellant and components into boost, which stays on the pad's market (SPACE_ASSETS.md § Boost). Work: BL-1637 (launch boost). B MEASURED 2026-11-16 (main 59663e5a, launch boost merged; space_launch_census --stage-space, seeds 0, 46, 7, 13 to 2030; data-only worktrees, not merged): spacecraft components and propellant raised from the table's ~40-credits-a-point line to 2.4x it (0.31 / 1.5, steel's precedent) and to 10x (1.3 / 6). Rival launches by 2030: seed 0 6 -> 8 -> 16 (first 2000 -> 1996 -> 1994); seeds 46, 7, 13 stay 0 at every dose. The probe says why: on 46, 7 and 13 no component plant is ever built through 2010 (0 plants, 0 units on any shelf), and on seed 0 plants appear only from 1985 (9 by 2010) and every unit sits on the one market that makes it. Capacity moves what is made; the wall on most worlds is that nothing makes components. Components carry no background demand (recipes.lua id 13, BL-365); a pad's intake want is their only buyer, and a plant needs alloys + electronics or machinery + steel on its own market.

**Why it matters.** The wall between rivals and space is a trade-ranking rule. The one lever tried works for space and hurts the wider economy.

- A) Ship the experiment (silenced-want routes first) and accept the G1t50 cost
- B) Give dense goods more trade capacity per point (the capacity table, TRADE.md)
- C) Relax the by-value Logistic Point draw at starved anchors
- D) Let a launch draw its lot from every market on its home body (a space rule, not a trade rule; SPACE_ASSETS.md says the home market)

> **Recommendation:** D first: it opens space without moving any other good, and its cost is one rule in SPACE_ASSETS.md. It stalls at 4 launches, so expect B (dense goods' trade capacity) to be wanted too; A fails a gate as it stands.

*Files: `src/world/trade.cpp`, `docs/economy/TRADE.md`, `docs/economy/SPACE_ASSETS.md`*

### NR-1205 — Experiment lane went past its brief: changed route ranking, not sizing
*novel-work · raised 2026-11-10 · from NR-1203 experiment lane*

Briefed to make auto trade size off the silenced want, the lane found that already built (BL-1547) and instead ranked silenced-want routes first, behind a tunable. It is on its own branch, unmerged. Ben, 2026-11-10: delete the D branch; keep A until B reads.

**Why it matters.** Recorded so the branch is not mistaken for a delivery.

- Keep the branch for reference
- Delete it

> **Recommendation:** Keep until NR-1203 is ruled.

*Files: `src/world/trade.cpp`*

### NR-1220 — Generated body mass: bands and four calls taken; the inner planet's air now varies by seed
*decision taken on your behalf · raised 2026-11-10 · from BL-1638 lane report*

Bands (PLANETOLOGY.md): planet R 0.30-0.50 R_E, moon 0.20-0.34, asteroid 0.010-0.075, core fragment 0.015-0.045; density from core mass fraction and mantle density for every kind. Seed 0: Cinder 0.059 M_E, Selene 0.0050, Pallas 0.0000054; seed 46: Cinder 0.113. Climbs on seed 20260911: home 12.16, Cinder 2.10, moon 1.89, Pallas 0.29 (all read 8.0 before). Calls: (1) bands live in a C++ table beside the chain's other ranges (no data/params file exists; Lua would split the wizard preview from the build); (2) one density rule for every kind, the planet included (its band reaches 0.12 M_E, where self-compression is a few percent); (3) logistics keeps its scale by reading 1.0 for a non-home body on a world with a home body, not by a saved field; (4) Selene's parent mass stays the authored 1.0 for tidal heating, not the homeworld's corridor mass (outside the brief). Moved: Cinder's atmosphere class now follows its rolled mass (seed 46 none to thin; seed 20260911 thin to none); world_determinism's printed digests move; the homeworld's tiles are byte-identical on three seeds. Low-orbit slots stay 8 on every non-home body (all under 0.25 M_E).

**Why it matters.** Call (4) leaves a moon's tidal heating keyed to a fixed parent mass while the homeworld's mass varies 0.66-1.48.

- Accept
- Feed Selene the homeworld's rolled mass as its parent

> **Recommendation:** Accept, and file (4) as a small follow-up.

*Files: `src/world/planetology.cpp`, `docs/generation/PLANETOLOGY.md`, `src/world/logistics.cpp`*

### NR-1221 — Space merge: five space-line save versions can no longer be read
*decision taken on your behalf · raised 2026-11-11 · from space merge (claude/space-mechanics-design onto main)*

Both lines wrote world saves v81..v89 with different layouts. The merge mints v93 (main's v89 sections, then every space section in the space line's order) and envelope v30 (main's v29 plus v28's pins). Still read: every main version, the space line's v84..v87 and v90..v92 (told apart by number), and envelopes v22..v30 including the space line's v28. NOT readable: space-line v81, v82, v83, v88 and v89 - each number is main's, so such a file is read as main's layout and refused or misread. The space harnesses' five pre-section writers for those shapes (pre_early_space, pre_space_nodes, pre_space_units, pre_space_bombard, pre_offworld_bases) now write main's v89, and their checks compare against v89 plus every space section.

**Why it matters.** A space-branch save made at one of those five versions will not load. Only saves made on the unmerged branch are affected.

- Accept: branch saves are disposable (seed is the save)
- Add a distinguishing marker and read them too

> **Recommendation:** Accept - the seed library is the save, and the readable space versions cover the branch's later saves.

*Files: `src/world/world_save.hpp`, `src/world/world_save.cpp`, `src/core/save_game.hpp`, `src/core/save_game.cpp`*

### NR-1222 — Space merge: main's naval quest Blue Water keys a new reserved Early Space branch, Orbital Fleet
*decision taken on your behalf · raised 2026-11-11 · from space merge (claude/space-mechanics-design onto main)*

The Early Space store's check requires every Digitisation quest to key an Early Space branch. Main added the naval quest DG-ST-NV-Q (Blue Water); the space line had no branch for it. The merge adds a seventh reserved branch, Orbital Fleet, keyed by Blue Water, so the check passes.

**Why it matters.** Which space branch a sea-power quest opens is a design call; the merge picked a placeholder.

- Keep a reserved Orbital Fleet branch
- Have Blue Water key the existing Space Force branch instead

> **Recommendation:** Keep the reserved branch until the Early Space tree is designed past its reserved rows.

*Files: `docs/economy/tech/early_space_tree.json`, `docs/economy/tech/EARLY_SPACE_TREE.md`*

### NR-1223 — Monthly tick: market price smoothing kept at 0.5 a tick, so prices settle three times faster in calendar time
*decision taken on your behalf · raised 2026-11-12 · from BL-1642 (monthly tick) lane and cold review*

k_price_smoothing was re-derived to 0.2063 a month (the quarter rate spread over three ticks). At that rate processors sat unbid over the fair-price ceiling, because monthly supply arrives in lumps. The lane kept 0.5 per tick: prices now close half the gap to target in a month, not a quarter. Measured: market_viability quick G1 86.8 / G1b 3.2 merged, against main 83.6 / 5.2.

**Why it matters.** Price speed is what the player reads as market volatility; the ruling said every per-tick flow becomes a third, and this one does not.

- Keep 0.5 a tick (faster calendar settling, measured better)
- Restore the calendar rate (0.2063) and fix the lumpy-supply bidding another way

> **Recommendation:** Keep 0.5 a tick; MARKETS.md states it once with the reason.

*Files: `src/world/market_clearing.hpp`, `docs/economy/MARKETS.md`*

### NR-1224 — Monthly tick: migration runs once a quarter; one recruits check uses fixture rates
*decision taken on your behalf · raised 2026-11-12 · from BL-1642 (monthly tick) lane and cold review*

Migration moves three months of its rate on the first month of each quarter, so its integer floor does not silence centres of 100-299k. recruits_harness mechanic rows run a fixture registry (50/20/20 a tick) while R0 checks the shipped monthly rates.

**Why it matters.** Migration arrives in quarterly lumps under a monthly tick.

- Keep the quarterly migration cadence
- Carry a fractional remainder monthly instead

> **Recommendation:** Keep it; heads are conserved and the calendar rate holds.

*Files: `src/world/economy_system.cpp`, `tools/verify/recruits_harness.cpp`*

### NR-1230 — A rival's new plant needs supply that arrives at its own market
*decision taken on your behalf · raised 2026-11-15 · from BL-1651 (majors hoard treasury) round 2, market_viability seed 0 trace*

With no build limit, the settle stacked steel mills on one market's coal: coal demand there rose from 27 to 257 a month, the shelf drained, the price sat at 1.4-2.7x base, and 57 mills on seed 0 starved at the handoff (input-starved pooled 4.9% -> 8.9%). The input gate (BL-1234) reads spare coal anywhere a leg reaches (3,469 on the body); the haul never brought it. I added one test for a NATION's new processor: its own market's last month of listed supply of each input must cover every plant's draw there (standing and building) plus its own. A first cut on price (under 1.25x base) lagged the mills still building and moved nothing. Written into NATIONS.md § 3. Measured: seed 46 input-starved 20.6% -> 0.6%; pooled quick G1 87.6, G1t50 84.2, G1b 3.9, G2 143.4, G3 100 - all five targets met. The same test also re-asks each later pick in one evaluation. Seed 0 still reads 11.2% (coal stocked but priced over the mills' ceiling).

**Why it matters.** It narrows what a rich rival may build, in the direction of build only what runs, on public market supply. The rule is new.

- Keep the arrivals test
- Read shortage from price instead (lags the plants still building)
- Fix the cause in the supply clause: count only spare the haul has actually delivered

> **Recommendation:** Keep it for now; the third option is the deeper fix and is backlog work if the price test proves too blunt.

### NR-1226 — Launch boost: a satellite move still buys propellant off the home shelf; a lane now needs a STAFFED pad
*decision taken on your behalf · raised 2026-11-14 · from BL-1637 (launch boost) build*

Two calls taken while building launch boost. (1) A satellite changing orbit climbs through no pad, so it spends no boost: it keeps buying the move's propellant off the home shelf (rejected_shelf now means only that). Written into SPACE_ASSETS.md § Boost. (2) The straight-line space lane used to open on any Launchpad on the source body; it now needs a staffed one holding a launch's boost, because only a staffed pad banks boost and a launch spends it. (3) A launch asset's recorded launch_cost, and what the rival AI's reserve check and cheapest-kind pick read, is now the credits alone: the goods were bought by the intake beforehand, so they are a sunk cost at launch (cold review). The launch_spend census and verify_api launch_cost under-read a launch by its goods value accordingly.

**Why it matters.** Call (1) leaves one lump shelf buy in space, outside the pad intake that § Boost names the only goods buyer. Call (2) can close a lane an unstaffed pad used to open.

- Keep both as built
- A satellite move spends boost from the home pad instead (one rule for every burn from the ground's goods)
- A satellite move burns nothing extra: its launch quote already covers its first node

> **Recommendation:** Keep both: a move is in space, and § Boost says a unit in space burns what it carries; a satellite carries no tank, so the shelf stands in for it.

*Files: `src/world/space_assets.cpp`, `src/world/supply_system.cpp`, `docs/economy/SPACE_ASSETS.md`*

### NR-1227 — Launch boost dials: 2.5 boost a day (75 a month), cap 1,500, one third components
*decision taken on your behalf · raised 2026-11-14 · from BL-1637 (launch boost) build*

boost_per_day 2.5 makes a pad bank one home-orbit satellite (25 components + 50 propellant = 75 boost) each monthly tick. boost_cap 1,500 is twenty satellites, above the largest single launch the classes and paths quote. boost_components_share 1/3 is the satellite lot's own ratio, so a satellite costs exactly the goods it did. All three are C++ defaults in space_asset_params, not yet authored in Lua.

**Why it matters.** The rate paces every nation's space programme and is a steady draw on two scarce goods at every pad market; too high drains a thin shelf, too low starves rivals of launches.

- Keep as built and read the spectated run
- Author them in scripts/economy.lua now
- Tie the rate to the pad's staffing

> **Recommendation:** Keep as built; re-read after the spectated run shows rival launch counts.

*Files: `src/world/space_assets.hpp`*

### NR-1228 — Does propellant carried up through a pad - a raise's tank, a refuel - spend boost?
*question · raised 2026-11-14 · from BL-1637 (launch boost) cold review*

Your 2026-11-14 ruling: every climb through a pad spends boost. As built, the climb of the HULL and of CARGO spends boost; the propellant a unit carries up (its tank at a raise, a refuel over the pad) is still bought off the shelf as goods. refuel_space_unit's own comment says that propellant "climbs through the pad", so the ruling arguably reaches it.

**Why it matters.** If the tank spends boost, a Hauler trade draws much more boost per trip and the cap and rate want re-reading; if not, the shelf still sees a lump propellant buy at every raise and refuel.

- Keep as built: the tank and a refuel are goods bought off the shelf; only the climb of hull and cargo is boost
- The tank and a refuel spend boost too (their propellant is the cargo of the climb)

> **Recommendation:** Keep as built: the tank is the unit's own fuel, bought as goods like its kit, and boost stays the launch's cost.

*Files: `src/world/space_units.cpp`, `src/world/space_convoy.cpp`, `docs/economy/SPACE_ASSETS.md`*

### NR-1229 — Launch boost is built but no rival launches: no nation reaches Rocketry by 2015, and staged, no pad market ever holds a spacecraft component
*question · raised 2026-11-14 · from BL-1637 (launch boost) spectated census (tools/verify/space_launch_census.cpp)*

MEASURED (space_launch_census, the app's own monthly tick). SHIPPED: seeds 0, 28, 11 to 2015 - no nation holds Rocketry; the leading nation holds 22, 19, 21 of 212 Digitisation nodes; no pad is ever built, so boost never engages. STAGED (--stage-space: every rival handed the near-space keys and their chains at the handover; replay deterministic on all three): pads are built and staffed (seed 0: 2 in 1965, 14 in 1980, 23 in 2000; seed 28: 10 by 2010; seed 11: 5 by 2010, 19 still building), but every pad banks 0 boost and no rival launches by 2010. Seed 0 probe: propellant reaches the pad markets (22 of 22 pads stocked, 7,826 units in 1995), but spacecraft_components stand at 0 on every pad market in every reading, and only 8 of 22 pads see components under the fair-price ceiling - so 14 pads' components want goes to the hauler-only register and is never bid. The intake draws in the recipe ratio, so no components means no boost at all. RE-MEASURED 2026-11-16 on main 763e603e (boost merged with BL-1651's uncapped rivals and monthly AI), seeds 0, 46, 7, 13 to 2030. SHIPPED: no nation holds Rocketry by 2030 on any seed; the leader holds 31, 28, 30, 29 of 212 nodes; no pad is built. STAGED: rival pads are built and staffed (seed 0: 21, 46: 27, 13: 23, 7: 7 by 2030) and propellant stands on nearly every pad market (2.8k-16k units), but spacecraft components stand on almost none (0 on seeds 46, 13 and 7 in every five-year read; 1-6 pads on seed 0). Seed 0 alone launches: first in 2000, 6 by 2030, none after 2005. Mean boost 0 on the other three. Two walls stand: research reaches Rocketry too slowly to see in 70 years, and components never reach a pad (NR-1203's ranking). TRACED 2026-11-16 (corp_ai.cpp's write-only component trace, read by space_launch_census --stage-space, seeds 0, 46, 7, 13, 1960-2000): every rival nation asks for a Spacecraft Assembly Plant on each of its own tiles every month - 257k to 575k method visits per seed - and on 46, 7 and 13 not one passes. No method is tech-locked or barred by the air. Of the visits: 51-64% die at the SUPPLY clause (no spare input anywhere a leg reaches), 7-12% at the fair-price ceiling on the plant's own shelf, 6-10% at the supply-that-arrives test (BL-1651), 22-32% on a tile already standing a processor. The short input is the chain beneath: alloys first (43-48% of first failures), then steel (29-44%), then machinery (8-28%). On seed 0, 33 methods reached the pick and 32 became candidates, all from 1980. So the wall is the chain beneath: no world holds spare alloys, steel or machinery for a plant to draw, and the chain start (BL-1227's refused-draw bid) does not raise them. CHAIN TRACED 2026-11-16 (the trace generalised to every product, armed only by the harness; staged, seeds 0, 46, 7, 13, 1960-1990). Plants by 1990, seeds 0/46/7/13: alloys 1/0/0/0, machinery 12/0/0/1, electronics 0 everywhere, REE alloy 10/1/3/1, refined copper 75/9/14/7, steel 98/68/11/47. Steel is built but drawn to the bone: the world's spare steel is 117/72/24/10 units a month on 2-5 markets, and alloys and machinery die on steel first (steel is the first failed input in 44-85% of their visits, REE alloy or copper the rest). One level down, REE alloy dies at the supply clause on rare-earth ore (28-63% of visits), at the supply-that-arrives test (BL-1651; 20-40%) and at the glut veto, no buyer for its output (1-20%); refined copper likewise on copper ore (supply 43-74%, arrive 8-32%). Steel itself dies on iron ore and coal not spare. READING: every level of the chain is starved of spare input, and demand does not travel down it - a pad's want reaches components only; alloys, machinery and REE alloy have no buyer until the plant above them stands, and that plant needs their spare already. BL-1227's chain start bridges one level, not four. NOT YET TRACED: why extraction never runs the raws (iron ore, coal, rare-earth ore, copper ore) spare.

**Why it matters.** The item's done-line (a spectated run shows rival launches without pooling, same goods per launch) is not met, and boost cannot meet it alone: two walls stand upstream - the research pace never reaches Rocketry inside a campaign, and spacecraft components are never made or moved to a pad.

- A) Close launch boost as built (its mechanism verified by harness) and file the two walls as their own items: research pace to Rocketry, and a spacecraft-components supply
- B) Bank each good separately, so a pad holds propellant boost and components boost and a launch spends both - shelves fill with propellant meanwhile, but no launch still happens while components are absent
- C) Keep launch boost open until a spectated run launches, and work the components supply under it

> **Recommendation:** A: the boost mechanism does what SPACE_ASSETS.md says; the walls are research pacing and components supply, each a design question of its own. Start with why spacecraft_components is never made: the over-ceiling price at zero stock silences its want at most pads.

*Files: `tools/verify/space_launch_census.cpp`, `src/world/economy_system.cpp`, `docs/economy/SPACE_ASSETS.md`*

### NR-1231 — Industry startups open space to the rivals but cost the tick-50 market gate 1.6 points: turn the switch on?
*question · raised 2026-11-16 · from BL-1673 (industry startups), measured behind its switch*

Built as ruled (Ben, 2026-11-16: start new industries though not the most profitable; waive supply and arrival; behind a switch). Off, the scorer is byte-identical: the 16 digests match the merge gate's exactly, and world_determinism passes. ON, staged (rivals handed Rocketry), space_launch_census to 2030: rival launches seed 0 6 -> 170 (first 2000 -> 1972), 46 0 -> 57 (1976), 13 0 -> 19 (1977), 7 0 -> 2 (1978); Spacecraft Assembly Plants by 2030 21 / 35 / 18 / 0 standing, through the heavy method (machinery + steel; alloys and electronics stay near 0). Shipped worlds still launch nothing: no nation reaches Rocketry by 2030 (the research wall, NR-1229). market_viability quick, off -> on: G1 87.6 -> 91.1, G1t50 84.2 -> 82.6 (FAILS its 84), G1b 3.9 -> 1.5, G2 143.4 -> 140.0, G3 100 -> 100. Seed 0 staged launches 157 comms satellites by 2030, which may be more than the design wants. TUNED (Ben, 2026-11-17: 'Tune it first'): a startup now needs a BUILDING's want for its product at its market - a plant drawing it (standing or building, starved or not), a ceiling-silenced plant bid, or a held off-book want (a pad's lump, upkeep); a household bid alone no longer admits one. Staged census to 2030, untuned -> tuned: seed 0 170 -> 71 launches (comms class 157 -> 57; first 1972 -> 1985), 46 57 -> 125 (1976 -> 1974), 13 19 -> 4 (1977 -> 1975), 7 2 -> 4 (1978 -> 1995); component plants 21/35/18/0 -> 23/33/6/2. market_viability quick (the quick tier is FOUR seeds, 0/28/46/12 - not sixteen, as first reported), off / untuned / tuned: G1 87.6 / 91.1 / 88.8, G1t50 84.2 / 82.6 / 82.9 (still FAILS 84), G1b 3.9 / 1.5 / 3.2, G2 143.4 / 140.0 / 136.3, G3 100. Per seed, G1t50 with the switch OFF already spans 76.9 to 89.6, so a 1.3-point pooled move on four seeds is inside the seed spread: the full tier would say whether the miss is real. FULL TIER (16 curated seeds, 2026-11-17, at b128d2ef), off -> tuned on: G1 82.2 -> 83.4 (both FAIL 85), G1t50 80.2 -> 77.5 (both FAIL 84), G1b 3.3 -> 3.2, G2 129.9 -> 133.3, G3 100 -> 100. Absolute: running at handoff 2371/2886 -> 2506/3004; running at tick 50 2543/3172 -> 2606/3361. So the miss is real and larger than four seeds showed (-2.7), and its shape is the design's: startups add 189 plants by tick 50 and 63 more running - a startup is built before its input exists, so it waits, and a ratio counts it as a failure while it does. NEW: with the switch OFF, main already fails both G1 gates at the full tier (82.2 and 80.2) - the gate BL-1442 (post-capacity starvation) closed has reopened since, independent of startups.

**Why it matters.** It is the first lever that opens space to the rivals at all; it fails one market gate by 1.6 points, and a failing gate is not weakened.

- Turn it on: more plants run in absolute terms, and the ratio drop is startups waiting for input as designed; carry the G1 gates as their own item, since main fails them already
- Count a startup outside G1 until its first input arrives (a gate definition change - Ben's call, never a quiet weakening)
- Tune further (one startup a year) and re-measure
- Keep it off; first answer why main fails G1 at the full tier with the switch off

> **Recommendation:** D then A: main fails G1 and G1t50 at the full tier without startups, so the reopened gate is the first question; startups only deepen a miss already there.

### NR-1234 — Shader seam: --verify captures stay on the software renderer, so they never show a shader pass
*decision taken on your behalf · raised 2026-11-14 · from BL-1655 (shader seam), sprint 68*

--verify forces the software renderer, and every shader pass (lens wash, border band, water glint) has a no-shader path that is what captures draw. The shader passes were checked by a live look in the GPU app, not a capture. IO_NO_GPU_EFFECTS=1 turns every pass off in the GPU app, for an A/B.

**Why it matters.** A green visual run proves the no-shader path, not the shader. A shader regression would pass every capture.

- Keep it: captures prove the fallback, live looks prove the shader
- File a GPU capture mode (read back the GPU target) as its own item

> **Recommendation:** Keep it for this sprint; file the GPU capture mode if a shader pass regresses unseen.

*Files: `src/core/gpu_effects.cpp`, `src/core/app.cpp`*

### NR-1235 — Borders: the shader measures the hex side analytically, with no distance field stored
*decision taken on your behalf · raised 2026-11-14 · from BL-1657 (SDF national borders), sprint 68*

The item named a signed distance field. The pass instead reads a one-texel-per-tile owner table and, per pixel, measures the distance to each of the six sides whose neighbour has a different owner. That is exact for a hex grid and needs no baked field or extra memory. The rule's width is set in screen pixels, so it holds across zoom.

**Why it matters.** It is cheaper and exact on hexes, but it cannot draw a border off the hex edges (a smoothed or river-following line would need a real field).

- Keep the analytic pass
- Bake a true distance field later if borders should leave the hex edges

> **Recommendation:** Keep it; the border rule follows hex edges by design (PLANETARY.md).

*Files: `src/shaders/border_band.frag.hlsl`, `docs/ui/PLANETARY.md`*

### NR-1238 — The G1 market gates fail on main because arms works stand unstaffed: no buyer posts a bid for arms
*question · raised 2026-11-18 · from NR-1231 (industry startups switch) full-tier reading; traced by bisect*

market_viability full tier, startups off: G1 82.2 (FAILS 85), G1t50 80.2 (FAILS 84); last green 94.5 / 84.7 at b2b2502b (BL-1442, post-capacity starvation, 2026-11-04). BISECT (seeds 17/27/31/0, handoff labour-short count, 6 then 5 steps): first bad on main is the naval merge 860c24d6; inside it, b8336a0d - BL-1551 (force equipment, 2026-11-08), which puts three Arms Works in each major's opening kit, exempt from the kit's want and feed gates ('opens, idle, and runs when they arrive'). On main at the handoff, 16 seeds: 374 arms works, 21 running (312 short of labour, 34 decommissioned); every other processor 2350 / 2512 running = 93.6%, back at the last green reading. MECHANISM: the workforce dial prices a works' output against posted demand (dial_bid = demand only, Ben 2026-10-09), and a refill buys arms off the shelves without posting a bid; the capital opens on an arms reserve besides (seed_arms_reserve), so the dial sees supply and no buyer and staffs the works at zero. OPEN: seed 0 holds exactly 3 per major (15 for 5), but seed 27 holds 68 for 11 majors and seed 17 30 for 6 - something besides the kit builds them, likely the rival scorer in the settle; not traced. The tick-50 gate is assumed to share the cause (not split by recipe yet). TRACED (2026-11-18, the extras): every Arms Works past the kit's three a major is a kit slot for ANOTHER good that fell to rung 3 of the substitution ladder (opening_kit.cpp place_processor, 'the feasible processor nearest its feed'). Rung 3 offers every processor recipe; BL-1551 (force equipment) exempts any arms recipe from the want gate and lifts it from chain_tier_none to chain_tier_none - 1 when unfed, so once no wanted, fed processor fits, Small Arms always wins. The kit report (print_opening_kit, in every market_viability log) accounts for every works exactly: seed 27, 11 majors x 3 + 35 rung-3 substitutions (steel 8, silicon 8, food rations 7, ordnance 6, power 3, machinery, refined copper, refined fuel) = 68; seed 17, 6 x 3 + 12 = 30; seed 0, 5 x 3 + 0 = 15. The BL-1551 comment names the exemption for 'the kit's arms slots', so a non-arms slot taking it is a defect: those slots should walk on to unbuilt (or the flex ladder), not stand as idle arms. FIXED (2026-11-18, Ben's go on option C): place_processor takes the arms exemption only for a slot whose good is an arms good; the leaked slots now stay unbuilt (seed 27: unbuilt 13 -> 48, arms works 68 -> 33). Full tier after: G1 82.2 -> 86.0 (PASSES 85); G1t50 80.2 -> 81.1 (FAILS 84); G1b 2.8; G2 132.3; G3 100. AT TICK 50 BY RECIPE: arms works 282 built, 6 running; every other processor 2511 / 2823 = 88.9%. So the tick-50 failure left is the kit's own three arms works a major, waiting on a buyer the dial cannot see. DIGESTS: the fix moves D_land, D_settle and D_seat on exactly the 12 seeds that leaked (0, 13, 29, 46 identical; D_search unmoved everywhere); main before the fix already failed those three on all 16 (the re-pin owed since the launch-boost merge). BEN RULED (2026-11-18): three changes replace options A/B - the shelf pricing cap to one month for every good (shelf_supply_ticks 3 -> 1, MARKETS.md), equipment wears 5% a month, rival forces at 1.5x the target share (base 0.30, ceiling 0.75). The 10x capital reserve first built from 'increase the stockpile' was a misreading and is reverted. ABLATION (16 seeds): cap alone G1 84.4 / G1t50 82.6 / G1b 2.2; wear + armies alone 86.6 / 84.5 / 8.1 (FAILS); all three 87.5 / 84.1 / 5.9 (FAILS G1b, steel short of coal the largest cause). Ben chose all three (2026-11-19) and then the stocks redesign, BL-1678 (stocks are bought), which carries the wear; its gate reading is NR-1239's.

**Why it matters.** Both G1 gates fail on main with nothing switched on, and NR-1231 (startups switch) cannot be read against a baseline that already fails. A failing gate is not weakened, so the cause needs a call.

- A: arms are wanted - a refill's arms draw is held as an unposted bid and the dial reads it for arms (widens the dial's buyer signal, Ben's 2026-10-09 narrowing; an AI-grant question)
- B: an Arms Works waiting for its first hire is a reserve, not a failure - G1 leaves it out until it has run once (a gate definition, never a quiet weakening)
- D: the kit opens arms works only where a hire will soon want them (undoes part of BL-1551 force equipment)

> **Recommendation:** C is done. Between A and B: A if the works should make arms ahead of war (the dial then staffs them on refill draw); B if BL-1551 meant them as a standing reserve that idles in peace. Either clears G1t50 by the reading above.

### NR-1252 — Upkeep x4 quadrupled the goods draw as well as the wage, to keep the value anchor
*decision · raised 2026-11-19 · from Playtest lane D, BL-1713 (armies cost more)*

Ben ruled upkeep x4 against the wage figure (Rifle Infantry 2.25 -> 9 cr/month). Quadrupling the wage alone put every roster row out of the value anchor's band (equipment about twice the wage, Ben 2026-08-22): value_anchor R1a, 26 of 26 rows out, ratio 0.20-0.27. TAKEN: the goods half (ordnance 0.00029167 -> 0.00116668, food_rations 0.00208333 -> 0.00833332 per head per tick) quadrupled with it, so upkeep is x4 in both halves and the anchor holds (26/26 in band). This also quadruples army demand for ordnance and rations on the markets. MEASURED with BL-1713 as a whole (rebless_shape_probe, 16 seeds at the seat): rival units -21%, nation treasuries -15%, rivals with a negative balance 0 -> 5; opening_parity 20:4 five years: majors losing money on average 1/64 -> 9/64, none under 100 cr.

**Why it matters.** The goods half moves market demand, which the wage alone did not. The alternative was to amend the anchor ruling.

- Keep: upkeep x4 in both halves, anchor holds (taken)
- Wage only x4 and restate the anchor ratio (about half, not twice)

> **Recommendation:** Keep. 'Upkeep x4' reads naturally as both halves, and the anchor is a standing ruling.

### NR-1260 — Tech tree trim: seven calls taken inside 'accept all as proposed', and one pacing miss to rule
*decision · raised 2026-11-19 · from BL-1712 (trim the tech tree) step 2, lane F of the 2026-11-19 playtest*

Ben accepted the scored trim whole (213 -> 132 nodes). Applying it needed calls the review page did not spell out. (1) A merged minor whose buff was a smaller copy of its survivor's was DROPPED, not stacked: Drill-Bit Metallurgy, Mine Ventilation, Hybrid Seed, Catalysts, Clean Rooms, Process Automation, Heat Recovery, Rocket-Fuel Chemistry, Guidance Systems, Commodity Futures, Pallet Standards, Trucking Fleets, Air Cargo Hubs, Helicopter Lift, Public Housing, Inspection Regimes. Kit items, space unlocks and two distinct effects (Telex Network's fresher rival prices onto Mainframe Computing; Just-in-Time Inventory's holding cost onto Packet Networks) were CARRIED. (2) Travel I/III/V absorb II/IV/VI at +2% and are renamed I/II/III; masteries stay +3%, so a branch walked whole still gives 9 points. (3) In Force, Processing and Signal & Orbit, Travel IV and VI sat after a kit cluster; they were spliced out (what needed them now needs the cluster's major), which keeps every kit chain in order. (4) Force's and Signal & Orbit's masteries still need only their left rim major; the right arm's kit run (Active Protection, Loitering Munitions) is not added as a requirement. (5) The world save version moves to v97 and the game refuses older saves: the store's node index is the save's identity, and 81 removals re-point it. (6) The kit catalogue allows one item per slot per node, so two carried items moved off their planned survivor: the light mortar (infantry weapon) to Modern Gun Barrels, not Fire-and-Forget Missiles; the radar-laid howitzer (artillery gun) to Precision Munitions, not Rocket Artillery. Both keep their ring. (7) One harness row was narrowed: nation_tech_harness R6h used to show home water sites FLIP the research AI's pick between two equal minors. In the trimmed tree Desalination wins with or without water sites (its life-support space key carries relief alone), and no remaining pair puts a read resource buff against an unread minor at equal cost. R6h now asserts the water term adds to the relief; the tie rule stays covered by R6r0. Nothing in the picker changed. (8) PACING MISS, NOT RULED: nation_tech_harness R0h now FAILS. The path to the first ring-2 major (Extraction: T1, A1, A) costs 15 units where it cost 18, so over 16 seeds / 480 nations the median nation reaches it in 93 quarters against the band's floor of 96 (p10 85, 99.2% within 96; R0g and R0i still pass). The row was left failing, not re-banded.

**Why it matters.** (1) decides whether early-game extraction and processing numbers drop: a nation that held Drill-Bit Metallurgy before held +5% oil on top of Offshore Drilling's +25%; now it is +25% alone. (5) means no save from before the trim opens.

- A) Re-price: raise the ring-1 travel or minor cost so the opening path is 18 units again (the trim keeps fewer, heavier nodes, so heavier costs fit).
- B) Move the band: accept a faster first major (median ~93) and lower R0h's floor.
- C) Leave the row failing until the playtest pacing re-measure.

> **Recommendation:** Calls 1-7: keep as built; re-price in play per the tree's placeholder-numbers rule (Ben, 2026-10-10). Call 8: A, since the trim's stated aim is fewer nodes each felt, not a faster climb.

*Files: `docs/economy/tech/digitisation_tree.json`, `docs/economy/RESEARCH.md`, `docs/economy/tech/DIGITISATION_TREE.md`, `src/world/world_save.hpp`, `src/core/save_game.cpp`*

### NR-1250 — EVENTS.md lost its default surface with the comms dock: an event now lands on the surface it concerns
*decision taken on your behalf · raised 2026-11-19 · from BL-1692 (retire comms dock), lane A doc sweep*

EVENTS.md held that an event lands with its message in the same change, and named the comms dock as the surface. With the dock retired outright (Ben, 2026-11-19), the rule was kept and its surface rewritten: the message lands on the alert strip (needs attention now), the war notice (a war on the player), or otherwise the ledger or card that owns the event's subject; an event with no owning surface is not ready to land. AI_OPPONENT.md § 7 keeps diplomacy-as-messaging as a principle a future diplomacy surface answers to, with no surface in the shell today.

### NR-1251 — Three things only the comms dock told the player now tell nobody: solar storm strikes and Observatory warnings, quick save/load outcome
*question · raised 2026-11-19 · from BL-1692 (retire comms dock)*

Retiring every comms feed (Ben's pick: retire everything outright) removed: (1) the solar storm notice when a storm strikes the player's satellites or stations; (2) an Observatory's warning of next month's storm - the Observatory's whole player-facing payoff (EVENTS.md § Solar storms still says the owner is told and warned); (3) the quick save (F5) and quick load outcome lines - a failed quick save is now silent except stderr. Named saves still report failure in their form, and the escape menu shows the last save date. Wars, battles and convoy losses already have other homes (war notice, alert strip, battle card, Convoys ledger Lost heading).

### NR-1239 — Stocks are bought (BL-1678): the calls taken inside the four rulings
*decision · raised 2026-11-19 · from BL-1678 (stocks are bought) build and its cold review*

Taken on Ben's behalf, each written into MILITARY.md § Carried supplies: (1) PAID IN ARREARS. A unit pays each month for what its stocks were DELIVERED - a month's camp drain plus a per-stock account of what a fight, march or refill was delivered beyond it. The cold review found the first build (buy what each stock lacks plus the peace drain) never billed a fight at full cover: the restock outpaced the spend, the stock stayed full, and the shells were free. The account fixes that without daily churn: a quiet unit at full never moves it. The bought share (met share of last month's bill) still caps the next month's refill rate, as ruled (lower of road and shelf). (2) FUEL CARRIERS are the energy-gated VEHICLE classes (motorised, mechanised, armour, light armour): a pre-modern row's energy gate stands in for saltpetre, so Line Infantry carries no tank. (3) THE FUEL GOOD is refined fuel only: a coal economy can hire armour (the energy axis takes coal) but cannot run it. (4) WEAR BUYS KIT GOODS ONLY (the class's equipment and the design's), not the hire's gated-axis costs (steel, rations, coal) - the ablation's steel/coal starvation came partly from wear buying those. (5) Calibration: ammunition fill 0.0035 ordnance a man (twelve months of the old training fire), fuel fill 0.1 refined fuel a man, fuel 2 a day in camp, +20 marching, +30 fighting. (6) NO SHELF IS AN OFF-WORLD EDGE ONLY. Every home-body tile belongs to a market (MARKETS.md: the off-road leg reaches every tile), so a home unit always has a shelf. An off-world body has no market until its first building completes; a unit standing there would buy nothing. No path sets a land unit down off-world today (units in transit ride aboard). (7) The rival march forecasts read min(road cover, food bought share) at the unit's tile - the same rule, read by the existing grant. (8) An empty tank holds its order and burns only camp fuel; a refit off the vehicles resets the tank.

**Why it matters.** Each is a design choice the rulings did not name. (3) makes supply harsher than before; (1) changes when war goods reach the market (a month late).

> **Recommendation:** Accept as built unless (3) or (6) reads wrong in play.

*Files: `src/world/carried_supplies.cpp`, `src/world/economy_system.cpp`, `docs/military/MILITARY.md`*

### NR-1261 — Bought stocks on top of costlier armies put 148 rival nations in the red at the seat (was 4)
*question · raised 2026-11-20 · from Playtest merge: BL-1678 (stocks are bought) on top of BL-1713 (armies cost more)*

BL-1678 was merged as complete (Ben, 2026-11-20) onto the playtest lanes, where BL-1713 had already raised hire x2 and upkeep x4. rebless_shape_probe, 16-seed sums, before -> after BL-1678: rivals in the red 4 -> 148, rival balance median 49469 -> 38780 (-22%), nation treasuries 3.34 M -> 2.83 M (-15%), processing 2951 -> 2568 (-13%), extraction -8.8%, under construction 594 -> 324, decommissioned 122 -> 174, rival units -6.5%; player balance -0.7%. The digests were re-pinned on it so the gate stays green.

**Why it matters.** The two cost rulings were made apart and compound. Rivals start the game short of money, and the build-out the settle leaves is thinner.

*Files: `src/world/carried_supplies.cpp`, `docs/military/MILITARY.md`, `tools/verify/player_seed_sweep.cpp`*

### NR-1265 — Army groups: four small calls taken in the build
*decision · raised 2026-11-22 · from BL-1737 (army groups), lane K of the second playtest*

Taken on your behalf while building army groups: (1) the name word is 'Army' - '1st Army', '2nd Army'; (2) a nation holds at most 99 groups, a bound the seam needs since an agent can send the verb; (3) a group may fall to one unit, and a one-unit group keeps its card (Split off is then off, Merge still works); (4) a group whose units are all aboard a transport stays alive but has no card until they land, since the card lists standing units only.

**Why it matters.** Each shows on screen or in the seam, and each is cheap to change now.

*Files: `src/world/army_groups.cpp`, `src/ui/selection_panel.cpp`, `docs/military/MILITARY.md`*

### NR-1262 — BL-1733 (province ceiling tech raised): the calls taken inside Ben's ruling
*decision · raised 2026-11-22 · from Lane J (opening economy), second playtest; branch claude/playtest2-lane-j-economy-8a55c5*

Ben ruled k/30, one Digitisation major, later trees too, and infrastructure buildings that raise it with later techs boosting them. Taken on his behalf: the major is Deep-Shaft Mining (it already carried a typed ceiling effect; now x1.5, type-agnostic). Off-World Bases x1.5 in Early Space. Infrastructure = port, Truck Depot, railway station, complete; each adds 10 room, scaled by Motorway Grid x1.5 and Transfer Network x2. The owner is the plurality of the province's claimed tiles. An infrastructure building is admitted while the province stands under ceiling + 10, so a full province can always take the depot that opens it.

**Why it matters.** At k/30 the median land province holds one building, so the depot grant decides where a nation can build outside its cities.

*Files: `src/world/province.cpp`, `docs/economy/PRODUCTION.md`, `docs/economy/tech/digitisation_tree.json`, `docs/economy/tech/early_space_tree.json`*

### NR-1263 — Generation reads the cut province ceiling only in part
*question · raised 2026-11-22 · from Lane J (opening economy), second playtest; branch claude/playtest2-lane-j-economy-8a55c5*

The kit's processors, civic buildings and Marketplaces go through can_place_in_world, so the cut ceiling binds them; the history, the charter walk and the kit's extraction slots do not read it. Provinces therefore open over their ceiling, and kit slots refused for room become substitutions or unbuilt slots (unbuilt kit slots rose 88 -> 132 over 64 majors once the ceiling and trim landed). PRODUCTION.md states the split as it stands.

**Why it matters.** BL-1500 ruled generation obeys the tile cap with no exemptions; the province ceiling now has no such ruling and is applied unevenly.

*Files: `src/world/opening_kit.cpp`, `docs/economy/PRODUCTION.md`*

### NR-1264 — BL-1735 (opening kit follows profit): what the measured re-weight added, and machinery still refused
*decision · raised 2026-11-22 · from Lane J (opening economy), second playtest; branch claude/playtest2-lane-j-economy-8a55c5*

Delegated by Ben. build_payback_census gained KIT rows (each opening building's mean monthly net over its first year). Added to rich_core: produce x3 and a third food line, copper ore x3 and a second copper line, water x2 and a clean-water works. Year-1 net median 450 -> 594 a month before BL-1734. The machinery slot still mostly substitutes: it stays short of spare refined copper by ~75 even with two copper lines; where it stands it earns ~320 a month, the best row.

**Why it matters.** Machinery is the single biggest earner the kit could carry; reaching it needs a much wider copper spread or a looser spare-input rule, which is Ben's rule.

*Files: `scripts/world_gen.lua`, `tools/verify/build_payback_census.cpp`*

### NR-1266 — Novelty: sound has no prior owner; SOUND.md is new, with delegated defaults
*novel-work · raised 2026-11-22 · from sound design session (BL-1746, sound cues and bed)*

No doc, code or backlog item owned sound. docs/ui/SOUND.md now does, from Ben's form answers. Calls taken on his behalf: confirm-never-inform (no sound-only information); trade silent beyond its alerts; alerts sound per severity tier, not per kind; a rival event that targets the player counts as own; shell sounds (presses, alerts, time) ignore the canvas filter; quiet on focus loss; merge window starts near 0.25 s. Added while building (2026-11-22): the escape menu pause plays time_pause; a ledger-to-ledger switch plays ledger_open; clicking a chart bar (an ImGui hover target) plays the plain press. Round 2 (Ben, 2026-11-22): battle won/lost dropped, so no battle results are collected; noise is allowed only for physical motion (clicks, thrusters); the synth gained a filter sweep (lp1).

**Why it matters.** Novelty should be chosen, not accreted (standing rules). Sound is a new layer, and these defaults set its grammar.

- Accept SOUND.md as written
- Amend any of the listed defaults

> **Recommendation:** Accept, and tune the palette by ear at the first live session.

*Files: `docs/ui/SOUND.md`, `CLAUDE.md`*

### NR-1267 — Virtual playtest: the target bands a healthy 1960-2040 run should hit (proposed)
*decision · raised 2026-11-25 · from virtual playtest (BL-1747, virtual playtest recorder)*

Ben asked for proposed expected figures to compare typical AI-played games against. They live as the TARGETS table in tools/session/playtest_pool.js, which grades every pooled run green/amber/red. Proposed: GDP real growth 2-4%/yr for majors; population 1-1.5%/yr; >=90% of major-years net positive; net margin 10-30%; <=10% of nation-years in the red, no major red 3+ years running; treasury 0.25-2x a year of income; capex 15-30% of income; buildings per major x2-5 by 2040; processors running >=85%, starved <=5%; tree held 40-60% by 2000 and >=90% at 2040, leader to laggard <=15 years at 50%; first Rocketry 1965-75 (Ben, 2026-12-02: re-banded from 1975-85, since a launch trails Rocketry by about 25 years), first launch 1985-95, half of majors launched by 2000, first station 2000-2020; upkeep 5-15% of outgoings; 1-3 wars a decade, median 1-4 years long; <=1 major ended; Discontent>0.5 in <=10% of nation-years; price index end/start 0.8-1.5; a new build finishes in <=2 years (median), <=10% of new sites unfinished at the end; >=50% of new buildings paid back by 5 years, <=15% losing money at 10 years; <=60 s wall per decade. Men under arms is shown, not banded: a unit count is fighting strength, not a headcount. Also found: --spectate-headless stepped four ticks a year after BL-1642 (monthly tick), so any spectator run made after 2026-11-11 read four months as a year; BL-1747 fixes it. Runs before that (the 2026-11-10 space handoff included) were on the quarterly tick and stand.

**Why it matters.** The bands decide what the playtest calls healthy. The pace bands (space dates) and the war band are the least anchored: they are guesses, and they set what counts as a slow or a violent game.

- Accept the bands as proposed
- Amend any band (the table moves with this entry)

> **Recommendation:** Accept as a first cut, then re-rule the pace and war bands after reading the first 16-seed run.

*Files: `tools/session/playtest_pool.js`, `docs/CONCEPT.md`, `docs/economy/ERAS.md`*

### NR-1270 — Building price rule: calibration calls taken inside the ruled ranges
*decision · raised 2026-11-25 · from BL-1751 (building price rule)*

Taken on Ben's behalf while repricing (PRODUCTION.md § What a building costs and earns). (1) THE RESCALE is exactly /3: an iron mine nets 10.2 a month, so a 200 mine earns twice its cost in 3.3 years; every credit figure in scripts/ and src/world moved together, every credits->X conversion x3 (wealth_scale, wage_weight, trade_conducted, count_per_credit, the survey score), the C++ bare-registry defaults left as they were (a harness world prices itself), and the history sim's own unit untouched (treasury_credit_per_mille carries it across). (2) HEAVY WORKS make twice the goods a batch from twice the inputs (recipes.lua), window 6 years, every heavy good cut to fit 2,500: 34-56% cheaper; machinery and consumer goods 13%, alloys 23%, propellant 15%. (3) SPACECRAFT COMPONENTS priced at the plain route's break-even (57.5) so it does not lose; the heavy route then pays back in 3.5 years, and the plain route goes red on M2 (floor price). (4) CAMPS priced at their rule cost on a 4-year window, at most 150 (stone/sand 85, clay/peat 105, fibre 115, timber 140, hides 150). (5) THE DEPOT's steel 30 -> 25: at 30 the steel alone topped its 150. (6) INFRASTRUCTURE UPKEEP raised to 1% of cost a month where under it (launchpad 25, silo 30, orbital battery 40, astronaut centre 12, university and institute 8, port 6), the two bases kept at none (BL-1463). (7) THE LARGE-FACILITY ALARM threshold is 700 of a building's own credits: launchpad, airbase and silo as before, now also the orbital battery, astronaut centre and university. (8) THE OPENING COST CURVE is retired (credit and material scale 1, curve_materials removed): one bill for live builds and foundings. Units' goods upkeep now reads 0.78x of twice their wage at base prices, inside the value anchor's +/-25% (tools/verify/value_anchor itself fails on main: it does not know small_arms).

### NR-1277 — Sub-unit battles and 1000-man units: the calls I made inside your rulings
*decision · raised 2026-11-25 · from combat and battle viewer design session (BL-1748 (land unit thousand men), BL-1749 (sub-unit battles), BL-1750 (battle viewer))*

You ruled: 1000-man units (population draw changes, costs and item draw do not); sub-units under today's totals; 2:1 about 30 days, 3:1 about 15, an empty line breaks at once; an attack does not set out, and the edge carries the viewer. I wrote these to make it whole, in MILITARY.md and SELECTION.md. (1) A military base makes 1000 land recruits a quarter, not 50, so a base still raises one unit a quarter; the opening pool is 4000, not 200. The alternative keeps 50 a quarter and makes a unit take five years of one base. (2) Logistic Points per recruit fall to a thousandth of a unit's refill, so a whole refill costs what it did. (3) Absolute-hit damage (air, missiles, bombardment) is rescaled with the unit, or it falls to a twentieth. (4) Fallen-back sub-units still fire: today's totals count every man. Making only the line fire is a natural first step toward the fully discrete round. (5) Deaths land front first, entrenched recovery rallies the rearmost fallen-back sub-unit first, and refit fills the emptiest sub-unit first. (6) Progress banked toward a hop is dropped when a hostile stack steps onto it, and the winner's advance is now an ordinary march hop rather than instant. (7) The viewer shows no forecast of the fight's length (the mockup's 'of ~50'), opens only for your own fights, and leaves Withdraw on the card. Added 2026-11-25 with the build, after your ruling that each class divides differently: (8) A land unit is sized by its class: rifle, motorised and mechanised 1000 men in ten sub-units of 100; light armour 50 vehicles and armour 50 tanks, five sub-units of 10; artillery 24 guns, four batteries of 6; air defence 12 launchers, four of 3. A vehicle draws 3 recruits, a tank 4, a gun 8, a launcher 6, so a tank hire takes 200 heads and a battery 192. Every full unit fights and costs as the old 50 did. (9) An old save (below v102) is not resized: its units keep counting reference men, so a rifle unit there reads 50 men and fights, costs and refills as before; units raised after it read their class's elements. The alternative resizes on load, which shows every unit in elements but leaves a garrison's or remnant's size to arithmetic. The recruit pools are not scaled either. Added 2026-11-25 with BL-1749 (sub-unit battles): (10) The ladder is set by moving the rout line from 1.5:1 to 3:1 of raw hits, cap unchanged. Measured (C4, one fight a ratio): parity 51 days, 1.5:1 92 (was 90), 1.75:1 49, 2:1 35, 2.5:1 23, 3:1 14, falling every step. With no rout term at all the battle already runs 2:1 about 35 and 3:1 about 14, so no gentler curve reaches 30 at 2:1 without dropping 3:1 under 15; 35 is the nearest. (11) A unit's deaths take its MEAN readiness from the sub-unit they land on, not that sub-unit's own. This keeps the unit's readiness exactly today's (C10a: every day equal at 1:1 to 3:1). Taking the sub-unit's own would raise the mean as a weak front dies, lengthening battles. One edge follows: when deaths land on a sub-unit fuller than the unit's mean, it cannot hold the surplus, so it goes to a fallen-back sub-unit (rallying it a sliver) to keep the unit's readiness exact. (12) The harness row C5 'a mountain costs an attacker: takes longer and costs more men' now FAILS, and is left failing for your call. With 2:1 weeks long, a 2:1 assault on a mountain takes 141 days and loses 14 men; on plains 35 days and 29 men (it was 12 days and 10). The ground halves the attacker's hits, pulling the fight toward the dug-in band where few die, so a mountain now costs time, not men. Either re-scope the row to time (twice as long), or make a mountain cost men too, which is work on the entrenchment band. Added 2026-11-26 with BL-1750 (battle viewer): (13) A unit in the surf of a contested landing still comes ashore at once on a won field; only a stack on land walks its advance, since the surf unit stands on its ship's water tile. (14) NEEDS YOUR CALL. A winner on a front or a defend-province order takes that order again before it walks its advance, since the advance is now an ordinary order. For a defender this is systematic: the defend pass sends it back to its post, so a won counter-attack no longer steps onto the won tile and no longer frees it from occupation. The tile stays occupied by the beaten nation with no one on it. A pushing front may also pick another tile first. Before, the advance put the unit there at once. Options: (a) the defend and front passes leave a unit alone while it walks an advance (a small saved flag on the unit); (b) the defend pass treats an enemy-occupied empty tile in its province as a target, so it walks back and frees it; (c) accept it. I have built none of them. (15) Every battle on a tile now draws its own mark on its own edge; before, a tile two fights shared drew one, the player's. (16) A verify read, verify.battle_viewer(), reports what the viewer draws (open, the day shown, ended, per side the sub-units in each state, whose fight it is) and the marks' screen positions. It names no tile. I took it under the reads-what-the-surface-draws pattern of the ninth and eleventh grants; yours to revoke. (17) The viewer's men lost are reference men, the dispatch's own count, so a tank unit's losses read in men, not tanks.

**Why it matters.** Item 1 decides how fast a nation can arm and how fast a province empties: a base now takes 1000 heads a quarter, so a 10,000-head centre gives ten quarters. Item 4 decides whether a failing line still hurts the enemy. Item 6 gives a defender a few days to re-take an emptied tile. Item 8 decides what a player reads on a card (50 tanks, 24 guns) and how many heads each arm costs; item 9 lets an old save mix "50 men" and "1000 men" rifle units.

- Accept as written
- Keep base output at 50 a quarter
- Only the line fires
- Keep the advance instant
- Change the class table
- C5: re-scope to time
- C5: a mountain should cost more men too

> **Recommendation:** Accept as written

*Files: `docs/military/MILITARY.md`, `docs/ui/SELECTION.md`*

### NR-1271 — Drawn targets, joiners, flanks and multi-battle units: the calls I made inside your rulings
*decision · raised 2026-11-27 · from combat and battle viewer design session (BL-1752 (sub-unit targeting), BL-1753 (battle join and flank))*

You ruled: a seeded draw picks each shot's target among the enemy's in-line sub-units; a fallen-back one neither fires nor is fired at, and a side breaks when its whole line has fallen back; units ordered in join on either side; a flank is any edge no attacker holds, +30% readiness on all attacker fire while held, no stacking; and a unit can be in several battles, its sub-units shared. I wrote these to make it whole, in MILITARY.md § Battles. (1) FLANK READING: the defender is flanked while the attacking units in the fight stand on two or more edges, read daily. That counts a stack beside the tile that joined on the opening day as a flank too, not only a later joiner. (2) VISIBILITY: the side's day is scaled by the enemy's visible share as before, and a sub-unit is drawn in proportion to its unit's visible share, so a half-seen unit is hit half as often; per-shot scaling instead lost most of each shot to rounding. (3) A DEFENDER JOINS whatever else it fights: every defending unit on the defended tile is in the defence, matching ruling 1's defending stack. (4) A UNIT IN TWO BATTLES FIRES IN FULL IN EACH, as the defending stack always has; it is worn in both. (5) NO RETUNE: with ten sub-units the lengths hold unchanged (parity 51 days, 2:1 34, 3:1 13), so day_damage and the rout term stay. (6) AN ATTACKER opens or joins only one attack at a time; only being attacked adds a battle. (7) TARGET WEIGHT (cold review): a sub-unit is drawn by the reference men in it the enemy sees, not one ticket per sub-unit. Uniform tickets made a 10-sub-unit rifle unit soak about twice the fire per man of a 5-sub-unit tank unit, and a depleted sub-unit as likely a target as a full one. (8) THE BREAKING DAY: deaths left when the line empties land on the sub-units still standing rather than being dropped.

**Why it matters.** (1) decides whether a stack waiting beside the tile when the fight opens already flanks; (4) decides whether holding a unit at a junction of two fronts doubles its fire, which favours wide fronts. (7) is the literal reading of 'randomly fires at one opponent' versus fire that finds men.

> **Recommendation:** Keep both as built: they are the legible readings, and the harness rows (campaign_battle C10m, battle_engagement B24c, B24f) will move with either change.

*Files: `docs/military/MILITARY.md`, `src/world/campaign_battle.cpp`, `src/world/battle_system.cpp`*

### NR-1275 — A capital taken at war moves, and does not move back at peace
*decision · raised 2026-11-28 · from BL-1772 (occupier owns ground)*

Occupation now moves ground through the cession's transfer, so a nation whose capital tile is occupied moves its capital the way a ceded capital does: to its remaining province with the largest population centre, its free hub with it. When the tile goes home at peace, the capital stays where it moved. I took that as the simplest reading.

**Why it matters.** Losing the capital is now a real, lasting cost of being overrun. If you want it to snap back at peace, the transfer needs a restore step for the generation capital and its hub.

- A: it stays where it moved (as built)
- B: it returns to its old tile at peace, hub and all

> **Recommendation:** A

*Files: `src/world/war.cpp`*

### NR-1276 — War stations rarely fire: poor treasuries, and armies on roadless ground
*decision · raised 2026-11-28 · from BL-1773 (war stations)*

Over 16 seeds x 20 quarters the pass found a short army 31 times and laid 2 chains. Two walls remain: (1) treasury - one hub costs 3k-21k, about a warring nation's whole treasury, so 10 checks refused even at 1x; (2) no chain - 19 checks found the army on roadless ground (a station needs a road on its tile), so no hub can stand in reach of it.

**Why it matters.** The stalemate fix only bites where an army stands near roads and its nation has cash. Laying a road to the army, or a cheaper wartime station, would each be a further grant.

- A: leave as built
- B: grant a road spur laid with the chain to an army past its roads
- C: fund it - war stations draw first on the war chest, ahead of other builds

> **Recommendation:** B

*Files: `src/world/corp_ai.cpp`*

### NR-1278 — Build queue: three calls taken while building it
*decision taken on your behalf · raised 2026-11-25 · from BL-1775 (build queue), from the Build here playtest*

(1) A site cancelled by '-' follows the standing cancel rule (Ben, 2026-10-25): its flat cost comes back in full, the materials it drew do not. (2) An order the tile no longer takes when its turn comes (ground lost, province full) is dropped with its cost returned, and the player gets a one-line notice; 'it waits' covers only a short treasury. (3) 'Population centres' was read as urban tiles: the urban cover's cap goes 24 -> 44. A city tile not yet urban keeps its ground's cap. Also: queued orders start the day the tile frees in the live game, and at the quarter's close on a headless run.

**Why it matters.** Each sets what a cancel or a full tile costs the player. With the credit refund, '-' on a site costs only the materials drawn so far.

- Accept all three
- Refund nothing on a cancelled site, so '-' is never close to free
- Raise the cap on every tile holding a population centre, not only urban

> **Recommendation:** Accept all three; revisit (1) if '-' on a site feels too cheap in play.

*Files: `docs/economy/PRODUCTION.md`, `docs/economy/TILES.md`, `src/world/construction.cpp`, `src/world/placement_rules.cpp`*

### NR-1279 — Centre promotion: the calibration and four calls taken while building it
*decision taken on your behalf · raised 2026-11-25 · from BL-1776 (centre promotion), from the Build here playtest*

(1) Price: an Outpost's founding is 150 cr, 15 timber and 15 stone over 90 days; a Settlement the same, a Town x2, a City x4, a Metropolis x8 in days and so in credits and goods (a Metropolis: 720 days). (2) An Outpost takes the province centre's spare people up to an Outpost's 10k and never takes the centre under its own rung. (3) The new Outpost is named in its body's own voice, the province-name fallback, since play keeps no record of whose people the ground holds. (4) A rival keeps one promotion in flight, promotes before it founds, and needs twice the capex uncommitted, the bunker's margin. (5) The scorer runs through the 36-tick settle too, as automatic promotion did; the player's nation is never promoted for it, so a player who never presses keeps the centres they opened with.

**Why it matters.** Promotion used to happen to every centre on its own. Now its pace is set by these prices and the scorer's appetite, so the world's urban shape at year 10 moves with them.

- Accept all five
- Price promotion flat (no tier factor)
- Let a rival found and promote at once (two in flight)

> **Recommendation:** Accept; read the urban shape in a 16-seed sweep before tuning the prices.

*Files: `scripts/economy.lua`, `src/world/construction.cpp`, `src/world/corp_ai.cpp`, `src/world/city_names.cpp`*

### NR-1309 — Rival roads may claim neutral ground, but no rival road ever aims there: widen to neutral extraction sites?
*question · raised 2026-12-03 · from BL-1832 (rival road claim) lane, 2026-12-03*

The claim now applies to every builder (place_road's player-only gate removed). Measured over 6 library seeds, 1-2 years live: 0 rival road lays onto neutral ground, 0 claims, world byte-identical. Cause: the rival road block aims only at extraction sites from rank_extraction_sites, which lists the nation's OWN ground, so a rival crossing never lands on a neutral tile. Generation lays roads by lay_road_edge, not place_road, so no claim fires there either.

**Why it matters.** Your grant is in force but inert. Making it bite means admitting neutral extraction sites next to a rival's roaded ground into its road block (not its build candidates). The lane judged that a new reason to go somewhere - close to 'a crossing laid for the claim alone' - and did not build it. Yours to rule: leave inert, or widen; widening is a world-mover with its own measurement.

### NR-1310 — Closer zoom, ship-model threshold and engine range: the values chosen
*decision · raised 2026-12-03 · from BL-1823..1826 lane (closer zoom, ship and module models), 2026-12-03*

Circumplanetary ceiling 16 (was 2.0 on the home planet), close zoom 4, body growth sqrt(zoom) capped 4x (was 2.5x). Solar ceiling a 0.1 AU framing (zoom 73 on the verify world, was 20), close zoom a 1 AU framing; Solar bodies now grow past close, up to 3x (new). Tilt holds 50 deg past zoom 2.8. Ship models replace the fleet mark past each rung's close zoom (26-52 px Circumplanetary, 12-24 px Solar; up to three ships in formation with a count badge). Engine bed measured against the close zoom: full at 0.7, silent at 1.0 (was 0.6/1.6), so it is silent until you pass close. The BL-1835 (ship model grows with zoom) linear growth was tried and rolled back (Ben, 2026-12-05): the model again grows with sqrt(zoom) past close, up to 2x.

**Why it matters.** Feel calls to judge in the live app.

### NR-1311 — Verify reads added for ship and module models, the wizard preview and the rover journey row: inside the thirteenth grant?
*question · raised 2026-12-03 · from BL-1823..1826 lane (closer zoom, ship and module models), 2026-12-03*

verify.space_view gains zoom_max and close_zoom; fleet rows gain models; verify.station_model gains kinds; new reads verify.station_module_models(), verify.ship_model(), verify.ship_hull_models() (what is drawn, or per-model signatures); new STAGING call verify.centre_space(rung, x, y[, zoom]) writes pan and zoom only. All report only what is drawn. Also (2026-12-04): verify.wizard_system() reports what the setup round's system preview draws - the chosen size, the body count and each drawn body - and never the seed (BL-1827, system size in wizard); verify.convoy_journeys() reports what each Convoys journey row draws - what, from, to, share, days left, bar text - and no id or position (BL-1830, rover journey progress). Also (2026-12-04, BL-1834, wizard preview spacing): verify.wizard_system() gains discs {x,y,r} and label_boxes {x0,y0,x1,y1}, screen px of what the preview draws, never the seed. Also (2026-12-04, BL-1836, prospecting body map): verify.space_ledger() gains prospect_combo_x/y (the combo's screen point), prospect_body_count, prospect_chosen (a body name), prospect_map_drawn/prospected/provinces (counts only) and a chosen flag per prospect row; a row's x/y is now its open-combo item point. No tile or province position.

**Why it matters.** Same family as the thirteenth grant you gave today; a verify read is still a widening, so it is yours to confirm. On yes, I add them to the grant's text.

### NR-1312 — A trade's Hauler still appears at once: delay it too?
*question · raised 2026-12-04 · from BL-1828/1829 lane (space raise build time, recruit table), 2026-12-04*

Raising by order now takes build time (Hauler 90, Lander 135, Tug 90, Frigate 180, Cruiser 360 days; anchored to land's 90/135/180 and sea's 360). The convoy system still readies a Hauler on the spot when a trade needs one. SPACE_FLEETS.md now says a trade's Hauler is readied, not raised by order.

**Why it matters.** Delaying convoy Haulers would move trade and the economy (a world-mover). Confirm the sentence, or file it as work.

### NR-1313 — Space build times, no upkeep while building, a Cruiser greyed at a pad
*decision · raised 2026-12-04 · from BL-1828/1829 lane (space raise build time, recruit table), 2026-12-04*

Build days per hull as in NR-1312. No upkeep is charged while a hull builds (land's muster queue charges none). A hull whose site is lost first is dropped and its crew return; the goods stay spent. A pad-built hull on a blockaded body waits until the orbit opens. A Cruiser at a pad stays listed, greyed 'Built at a Shipyard only.' A rival counts a hull under construction as held. Save v110 adds the raise queue.

**Why it matters.** Calibrations and edge rules taken on your behalf.

### NR-1314 — System size on the setup round: Reroll's reach, orbit spacing, the preview
*decision · raised 2026-12-04 · from BL-1827 lane (system size in wizard), 2026-12-04*

The size row sits on New Game's setup round, Standard primed on first entry; the main menu no longer carries it. Reroll draws the next seed (one splitmix32 step from the current one) and keeps the size; it sits on New Game's setup round only, not Quick Start's. The preview draws the bodies the chosen preset will add, from the same plan generation uses, with orbits on a log scale so 5, 12 and 20 bodies all fit; the belt bounds are now shared constants. A Debug cold build of a Standard system needs a 3300 s verify budget.

**Why it matters.** Placement and reach calls taken on your behalf; say if Reroll belongs on Quick Start too.

### NR-1315 — Rover journey row: days, not months, beside the convoys
*decision · raised 2026-12-04 · from BL-1830 lane (rover journey progress), 2026-12-04*

Rovers in flight get a row at the head of the Convoys ledger: route, a progress bar with the days left, launch cost paid. No button - no verb holds or recalls a rover. Journey rows count in days while cargo rows count in months, so one list mixes units. Crewed missions also travel but have no row yet.

**Why it matters.** The mixed units and the crewed-mission gap are your calls.

### NR-1317 — Rival roads lay only toward a deposit the build block would rank
*novel-work · raised 2026-12-04 · from BL-1837 (rival roads investigate), fix A lane, 2026-12-04*

Fix A as briefed laid 158-465 roads per seed in 60 months and opened only 1-6 sites; the census ran 2-7x slower, since every lay clears the logistics caches. The lane added one gate beyond the brief: a road is proposed only toward a deposit that rank_extraction_sites would keep once roaded. Gated: 42-123 lays, 6-13 sites opened per seed, about 1.5-2x the old runtime. A filter, not a planner. Off the home body: no rival holds any ground in any run, so the moon cannot be measured yet.

**Why it matters.** A new scoring filter you did not ask for, inside the BL-599 roads grant as read. Even gated, only ~10% of lays open a built site in 60 months.

- Keep the gate (as merged)
- Drop it: fix A as briefed, more roads, slower
- A different gate, e.g. the build block's glut and demand checks on the road's net

> **Recommendation:** Keep the gate.

*Files: `src/world/corp_ai.cpp`*

### NR-1318 — May a rival lay a road toward a deposit on neutral ground?
*question · raised 2026-12-04 · from BL-1837 (rival roads investigate), cold review of fix A, 2026-12-04*

Fix A as built also proposed neutral deposit tiles beside a rival's road, which place_road would then claim. The cold review held this is a new widening: the section 11 claim grant (BL-1832, rival road claim) admits a claim only on a road laid for reasons the scorer already scores, and before fix A the scorer scored no neutral tile. Merged with neutral sites counted, not proposed. No rival on the six home-body seeds borders neutral land, so nothing moves either way today; it would matter off-world.

**Why it matters.** Without it, rivals only claim neutral ground by passing over it; with it, a deposit on unheld ground draws a road and a claim. A new grant is yours to give.

- Leave neutral deposits out (as merged)
- Grant it: a rival may lay one crossing toward a neutral deposit, scored on that site's net

> **Recommendation:** Leave it out until a rival reaches another body, then decide with a measurement.

*Files: `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1322 — Monthly in-nation migration: heads split by largest remainder, and two dials left unread
*decision taken on your behalf · raised 2026-12-06 · from Sprint 75, BL-1840 (migration own nation monthly), 2026-12-06*

Migration now runs every month, inside each nation, with a per-centre carry. The carry is saved in a new trailing section, save v111 (reserved in save_version_reservations.jsonl). Three calls I took: (1) A donor's whole heads are split across receivers by largest remainder, so every head that leaves arrives somewhere. The old floor-per-receiver kept the remainder home, and a monthly pass would silence most flows that way. (2) The carry holds only the donor's fraction of a head. It is dropped when the pop-1 cap binds, and kept unchanged in a month the centre is not a donor. (3) The stance-gate and brain-drain dials (neutral_gate_permille, qualified_selectivity) are now unread. They stay in recipe_registry.hpp and the Lua loader, marked UNREAD in economy.lua, because this sprint may not stage recipe_registry.hpp.

**Why it matters.** (1) changes how many heads move compared with a straight monthly port of the old arithmetic. (3) leaves two dead dials until someone removes them. Sprint 74 is also near the save format: v111 is reserved, but a merge must check that nothing else took 111.

> **Recommendation:** Keep (1) and (2). Remove the two dials in a later pass that may touch recipe_registry.hpp.

*Files: `src/world/economy_system.cpp`, `src/world/components.hpp`, `src/world/world_save.cpp`, `src/world/world_save.hpp`, `src/world/world.cpp`, `scripts/economy.lua`, `tools/verify/population_dynamics.cpp`, `tools/verify/save_roundtrip.cpp`*

### NR-1323 — Distributed economy: 22 open calls the ruling left, grouped by item
*question · raised 2026-12-06 · from Sprint 75, distributed-economy design (BL-1841 markets found and close, BL-1842 road to centre, BL-1843 LP cost model), 2026-12-06*

Your ruling and its amendment are written into LOGISTICS.md, MARKETS.md, SUPPLY.md, TRADE.md, RESOURCES.md and LENSES.md. Each point it left open is an 'Open:' line in its section.

BL-1841 (markets found and close):
(1) What closing does to the closed centre's shelf stock and to trades set to or from it.
(2) Whose markets a nation may close: its own only, or any centre on its ground.
(3) Whether a rival nation closes markets. That would widen the AI grant, so it is raised here, not assumed.

BL-1842 (road to centre):
(4) How a tile picks among several centres: nearest by effective distance, or MARKETS.md's attraction rule (cost over pull, own nation x1.2).
(5) The road-tier distance factor: reuse § 1's 1/(1 + 0.5 x tier), or a ladder of its own.
(6) Whether a tile's off-road leg counts as an uncovered link.
(7) Whether a route takes the cheaper of road and rail by itself, or the player chooses.
(8) Whether a rail route's two road legs share one weakest link or take one each.
(9) Whether a port is a hub, as a station is, or must stand at both markets.
(10) Whether generation still joins every site to its capital's road component.

BL-1843 (LP cost model):
(11) The loading cost and the per-tile rate.
(12) Each good's haul weight.
(13) The depot and station level counts and each level's bonus.
(14) The port's cut.
(15) Whether upkeep goods and construction materials bought on the shelf pay the bill as inputs.
(16) What happens to a building whose nation cannot pay this tick.
(17) Whether a trade's bill replaces SUPPLY.md § Logistical cost or is charged beside it. Beside it, distance is billed twice.
(18) Whether a unit's haul is billed from the nearest road tile to the unit, or from its market centre by way of that road.
(19) What now triggers a rival at war to lay stations behind its armies. The AI_OPPONENT.md § 11 grant was written for a unit short of cover.
(20) How an offshore rig is billed.
(21) What the change to trade point upkeep is.
(22) The lens coverage ramp's stops, how an uncovered road and a road at the floor read, and what colours a dash within 6 tiles.

SIBLING DOCS still asserting the overturned claims, not edited in this pass: GLOSSARY.md (Truck depot makes points; Trade points calls LP a cap), MILITARY.md (the LP share/pool and the 8-tile rule), PRODUCTION.md ('A building needs a road' against 'roads are not mandatory'), NATION_GENERATION.md, CORPORATION_GENERATION.md, AI_OPPONENT.md § One pool, ACTIONS.md, ui/ledgers/construction.md, SELECTION.md, TOOLTIP.md, SYSTEMS.md. RULED 2026-12-06 (Ben), (1)-(3): (1) a closed market's stock is lost, its trades cancelled, its tiles join the nearest markets; (2) own nation only; (3) granted - written in MARKETS.md and AI_OPPONENT.md § 11. (4)-(22) stay open.

**Why it matters.** BL-1841 needs (1)-(3) before it builds, BL-1842 needs (4)-(10), BL-1843 needs (11)-(22). The sibling docs will contradict the ruling until they are swept. PRODUCTION.md's 'a building needs a road' is the sharpest case.

> **Recommendation:** Answer (1)-(3) first, so BL-1841 can start. For the rest, my readings are: (4) the attraction rule, since it already decides which market a tile clears in. (5) reuse § 1's factor. (7) the cheaper route by itself. (9) the port as a hub. (17) the bill replaces the old cost, never charged beside it. Sweep the sibling docs as part of BL-1841.

*Files: `docs/economy/LOGISTICS.md`, `docs/economy/MARKETS.md`, `docs/economy/SUPPLY.md`, `docs/economy/TRADE.md`, `docs/economy/RESOURCES.md`, `docs/ui/LENSES.md`*

### NR-1361 — Novelty flag: BL-1843 rebuilt the production gate and the trade haul
*novel-work · raised 2026-12-08 · from BL-1843 core lane*

The LP cost model replaced the production rationing gate and SUPPLY.md's trade haul cost, and reached into UI and harness files beyond the economy reading list. Owned by LOGISTICS.md § Logistic Points, so the scope was ruled; flagged because of its reach across the economy seam.

> **Recommendation:** Acknowledge.

### NR-1340 — A base founded by one Lander cannot staff one building
*question · raised 2026-12-06 · from Sprint 74, BL-1806 (space harness debt), the propellant loop's E2 row, 2026-12-06*

Labour follows the people (Ben, 2026-11-25): a centre supplies k_labour_share = 5 % of its heads. A passenger bay holds 6 thousand colonists, the founding minimum is 2 thousand and a rival boards 4 (economy.lua far_space_colonists). So a one-Lander base supplies 0.1 to 0.3 thousand workers, and a building at its seeded staffing claims 0.5 (recipe_margin_anchor typical_workforce). Measured in the propellant loop fixture: a 4-thousand base gave its Ice Extractor and Electrolysis Plant 0.2 of the 1.0 they claim; the extractor (the older id) took it all and the plant never ran. Running both needs 20 thousand colonists, four Landers. The harness now lands four full Landers; the rule itself is unchanged. The per-province labour ruling of 2026-12-06 will also confine a base's labour to its own province.

**Why it matters.** Every base the player or a rival founds runs at most 40 % of one building until it grows (3 % a year), so the propellant loop (ERAS.md) cannot close from a single landing. Rivals found with 4 thousand and one Lander.

- A) Keep the rule: a base is built up by several Landers before it works (fits 'one larger base over many small ones'); rivals board more Landers
- B) Let Landers land colonists into a base that already stands, so a base grows by landing (new work; no new figure)
- C) Give a base centre a higher labour share, its colonists being chosen workers (a new figure, and a special case off-world, which NATIONS.md § Off-world bases rules out)

> **Recommendation:** A with B: keep the 5 % rule everywhere, and file B as backlog work so a base grows by landing rather than only at founding. C breaks 'nothing about production is special off-world'.

*Files: `src/world/economy_system.hpp`, `src/world/offworld_base.cpp`, `scripts/economy.lua`, `tools/verify/propellant_loop_harness.cpp`*

### NR-1341 — A cession's withdrawal can walk the loser back onto its ceded base, which then counts as its capital again
*question · raised 2026-12-06 · from Sprint 74, BL-1806 (space harness debt), war_bodies W7 while re-aiming W6, 2026-12-06*

Found while re-aiming the moon-war harness. When Beta cedes its moon province mid-war, its units on the ceded ground withdraw 'by the retreat rule' (war.cpp cede_provinces, step 8). At war a retreat that walks onto the other side's ground occupies it (BL-1772), and in one battle course the withdrawal walked Beta's garrison onto its own former base tile. A base counts while its nation holds its tile (NATIONS.md § Off-world bases), so Beta had a moon capital again, on ground it had just ceded. The harness now keeps its original battle course, so W7 passes; the behaviour is unchanged and unexercised.

**Why it matters.** A peace or cession could leave the loser a capital, and its fronts, on ground it gave away, depending only on where its units happened to stand.

- A) Leave it: occupation is occupation, and the war goes on
- B) A unit withdrawing from ceded ground does not occupy what it walks over; it only leaves
- C) A base tile its nation has ceded never counts as its capital while only occupied

> **Recommendation:** B: a withdrawal is the opposite of an advance and should take nothing. It is war.cpp work, outside sprint 74.

*Files: `src/world/war.cpp`, `src/world/offworld_base.cpp`, `tools/verify/war_bodies_harness.cpp`*

### NR-1346 — Launch goods supply closed on measurement: two rival launches before 2000, no code change
*decision taken on your behalf · raised 2026-12-06 · from Sprint 74, BL-1630 (launch goods supply), spectate-headless seed 0 to 2000 on f69142b00 (state_hash EB7C0B239A851844)*

The row's done condition is met on the tree as it stands: Theim Mummeizai launched in 1995 and Zeimmei Memhe by 1998 (4,400 each). Rocketry: 22 nations in 1970, all 41 by 1993. Pads: first 1975, 9 by 2000. Of the 8 padded rivals in 1999, two have launched, two are refused for boost (rejected_boost: Muassua Thuamesso, Toko Momeimo, treasuries 39k and 69k) and four for treasury (rejected_insufficient_treasury, treasuries 67 to 2,691). One second pad site stands at build rate 0 (245 days left). No agent term and no new force was added; BL-1673 (industry startups) is not needed for the condition.

**Why it matters.** The walls NR-1229 measured (no Rocketry, no components) have moved since sprints 70-73, but boost still starves two rich pads and four rivals cannot pay a launch. Whether two launches is enough for v0.4.0 is your call.

- A) Close the row as met; the boost wall at rich pads is BL-1803's question (NR-1342: pads buy only while banking)
- B) Reopen it and work the boost wall at the two rich pads as an in-world force

> **Recommendation:** A, with NR-1342 ruled first: a sustained launch demand is what keeps the component plants running.

*Files: `src/world/space_assets.cpp`, `src/world/corp_ai.cpp`*

### NR-1343 — Survey probe retired: an older save's probe is recalled on load, no version bump
*decision taken on your behalf · raised 2026-12-06 · from Sprint 74, BL-1639 (retire survey probe), 2026-12-06*

survey_phase keeps its save bytes (hidden 0, scanning 2, surveyed 3); 1 was the probe's in_transit. The body reader (world_save.cpp r_body) takes a stream's phase 1 as hidden (the probe is recalled, nothing revealed) and a probe mid-scan as mapped from orbit, kept at what it had revealed, so the player's mapping takes it over. Every stream this build writes is byte-for-byte what it wrote before, so world_save_version stays 110. A probe already finished keeps its body surveyed.

**Why it matters.** A save with a probe in flight loses that probe and its fee without a word. The alternative is a v111 bump that refuses or converts older streams explicitly.

- A) Keep it: a read-side normalisation, no bump (taken)
- B) Bump to v111 and convert older streams in a versioned path

> **Recommendation:** A. No probe can exist in a save this build writes, and the fee was spent when it was dispatched.

*Files: `src/world/world_save.cpp`, `src/world/components.hpp`*

### NR-1344 — The public exploration budget line buys nothing now
*question · raised 2026-12-06 · from Sprint 74, BL-1639 (retire survey probe), 2026-12-06*

NATIONS.md's public_exploration line was a state-funded survey: a claim named a body and the dispatch spent the credit. With the probe retired nothing buys a survey, so a paid earmark is clawed back the same tick. No claimant files one (the survey candidate retired with the probe, and it ran only for corporations, which are retired too). nation_ai still weights the line, and the nation budget panel still lists it.

**Why it matters.** A line on the player's budget that can never spend reads as a broken control.

- A) Retire the line: drop public_exploration from the budget's lines and the weight vector (a save-format and AI-weights change)
- B) Repurpose it: the line funds the nation's Survey satellite launches and prospecting landings (new design, SPACE_ASSETS.md)
- C) Leave it dormant until the space budget is designed

> **Recommendation:** B if the space budget wants a home for survey spending; else A. C leaves a dead control on screen.

*Files: `src/world/nation_step.cpp`, `src/world/nation_budget.hpp`, `src/world/nation_ai.cpp`, `docs/politics/NATIONS.md`*

### NR-1372 — Sprint 77 defaults taken inside your rulings: overturn any you dislike
*decision taken on your behalf · raised 2026-12-10 · from Sprint 77 lanes (playtest QOL), 2026-12-10*

ROADS (BL-1862 roads all six sides): read narrowly - a road crosses any of six sides and a walk ON a road steps its diagonals; off-road walks stay four-way, so unroaded paths and distances do not move. CEILING (BL-1863 construction over ceiling): an over-ceiling construction good is bought at its posted price AND its want bids in the market, so a site's demand moves the price; the alternative kept the want silent. TECH (BL-1872 flat tier costs): the date price index is retired by setting its growth to 0 (the dial stays, the price no longer reads it); space_first_grant_rp keeps its meaning of two cost units, 1200 -> 3500 at the new RP unit. POWER (BL-1866 unpowered on card): the card blames power when the building's upkeep went unmet, its basket holds power and its tile is on a grid - it can blame power in a month timber or stone was the short good; an exact flag needs a saved report field (Full mode). LEVELS (BL-1858): items 5 and 9 merged into one item. MARKET (BL-1860): the Supply and Demand verify reads add world_supply / world_demand beside the existing world_shelf / world_price (market totals, not tile data).

**Why it matters.** Each is visible in play or in a gate, and each was small enough to take as a default inside a ruling you gave on 2026-12-10.

> **Recommendation:** Keep all; the one most worth a second look is the ROADS reading, since the wide reading would move every off-road path.

### NR-1374 — Sprint 77 digest re-bless: the world's shape since the 2026-12-01 pin, with one unexplained mover
*question · raised 2026-12-12 · from rebless_shape_probe, 16 library seeds at the seat, at the pin cb8b11a6e, three cut points and the tip 477c74140 (BL-1877 dark-grid plants asked for this re-bless)*

The 16 shipped digests (player_seed_sweep --digest-check) fail on all four digests on all 16 seeds. 66 world commits since the pin. Pooled 16-seed sums, pin -> tip, staged by cause: (1) pin -> f69142b00 (space sprint, rival roads BL-1837): nothing material; track roads +6%. (2) f69142b00 -> 0518fee92 (sprint 75 economy: labour per province BL-1745, migration within a nation BL-1840, Logistic Point bill BL-1843, markets found and close BL-1841, recipes seated only where inputs reach BL-1846): cities 3287 -> 2506 (-24%), metropolises 27 -> 14, villages +16%; markets 384 -> 471 (every major capital holds one); logistics hubs 1481 -> 1001 (the LP bill replaces the pool); extraction 5772 -> 4833 (-16%); processing 1821 -> 1459 (-20%), food rations 950 -> 666, consumer goods 11 -> 0; decommissioned 374 -> 1242 (x3.3); rival units +10%, military buildings 215 -> 246; nation treasuries +6%. (3) 0518fee92 -> 720784da8 (sprint 77 lanes: six-sided roads BL-1862, centre building grant BL-1871, flat tech costs BL-1872, construction over ceiling BL-1863): small; firms +3%, rival units +4%, treasuries +3%. (4) 720784da8 -> e6c823036 (BL-1874 power as an input, BL-1875 no fair-price ceiling, BL-1876 rivals power dark grids; not split, the probe at 8526029e6 hung at launch): power plants oil 45 -> 90, coal 8 -> 37; processing +15% (1494 -> 1711), food rations 685 -> 813; treasuries -7%, rival units -3%; and STONE and TIMBER pits 249 -> 17 and 260 -> 15 (-94%), extraction -10%. That last move has no cause found in the diffs. (5) e6c823036 -> tip (BL-1877 dark-grid plants): oil plants 90 -> 113, processing +2.3%, decommissioned -11%, firms -5%, treasuries -2.4%. Net pin -> tip: extraction -25%, processing -5%, logistics hubs -33%, decommissioned x3.1, cities -25%, villages +17%, markets +21%, rival units +11%, treasuries -1.6%, player balance +7.7%. Population, centres, ports, roads and lanes move under 2%; every row seats exactly one player.

**Why it matters.** The digests stay red until re-pinned, and DELIVERY.md asks Ben to authorise against shape, every cause named. One cause is not yet known: the stone and timber collapse in step (4).

- A) Find the stone/timber cause first (a probe at 8526029e6 once the machine is rebooted, then trace whichever item drops the pits), then re-pin
- B) Re-pin now on this description, with the stone/timber cause filed as a backlog investigation
- C) Hold the re-pin to sprint close, after the era-goods and qualification-ladder branches land (they move the world again)

> **Recommendation:** A, folded into C: the two branches in flight will move the digests again, so one re-pin at sprint close covers everything; find the stone/timber cause before then.

### NR-1390 — Qualification score refill rates: 0.25 a month per school, 0.5 per university
*decision · raised 2026-12-12 · from BL-1885 (qualification ladder), calibration with tools/verify/qualification_census over the 16 library seeds, 36 play months*

The ladder needs a refill rate per schooling building and university, in labour units of technical worker-months (0.25 = 250 technical worker-months a month). No ruling set a range. I set 0.25 and 0.5 so a major's opening schooling refills what its opening chains spend. Measured: opening qualified demand is tiny (400 to 1,400 technical workers world-wide); schooling adds about 2.4 times what is drawn; no nation is throttled in 36 months.

**Why it matters.** At the opening the rates barely matter: the seeded stock (tens of thousands of worker-months) dwarfs the draw. They start to matter when the later ages' advanced and expert recipes land and draw 2 to 3 a head. The rates then decide how many schools a deep economy needs.

- A) Keep 0.25 / 0.5 until the era goods land, then retune against their draw
- B) Lower them to match the old fraction's pace (a school moved the fraction 0.0005 a quarter, about 0.05 units a month in a typical nation)
- C) Something else

> **Recommendation:** A: nothing at the opening reads them, and the right number depends on recipes not yet written.

### NR-1416 — Mechanised opens at Offshore Drilling
*decision taken on your behalf · raised 2026-12-15 · from BL-1867 build, 2026-12-15 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

Ben ruled an early extraction technology. Offshore Drilling (DG-PR-EX-A) is the branch's first major, and the tree's grammar has majors open recipes.

**Why it matters.** The technology now opens two unrelated things: the sea rig and the mechanised land mine. It also covers wells and farms.

- A) Offshore Drilling, as built
- B) Seismic Survey, earlier but a minor
- C) Rename the major so it reads as both

> **Recommendation:** A.

### NR-1417 — Nobody builds an Engine Works
*decision taken on your behalf · raised 2026-12-15 · from BL-1867 build, 2026-12-15 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

Over 20 years on seeds 0 and 28 no nation built one; every engine is imported. Traced (extraction_methods --census prints the walk): two gates refuse it. The glut forecast compares the works' output over its six-month build and one month more with ONE month of demand, and the largest market bid 0.5 to 1.2 engines a month at year 20. Between 30% and 60% of the tiles asked on seed 0 could not be supplied, mostly with steel or copper. The smaller batch was told to go ahead (2026-12-15), tested, and NOT shipped, because it misses its aim. Seed 0, year 20: a quarter batch, 0 works; a tenth, 0 works; a twentieth (engines at 59.3, not 35.5), 21 works making 0.4 a month, but mechanised sites fall from 129 to 65 and run half fed. Seed 28, a tenth: 0 works and 6 mechanised sites, from 17. OPTION C TESTED 2026-12-16 in a side copy (a switch, nothing shipped), year 20. Alone: seed 0, 0 works (the engine price passes ten times base) and 186 mechanised of 1,783 sites, from 129 of 1,208; seed 28, 3 works and 190 of 1,118, from 17 of 421. With a quarter batch: 7 works and 23 works; the works make 8.0 and 16.0 engines a month against 5.0 and 10.2 wanted, and shelves pile up 181 and 726. Every other building moves too: more plants stand at play tick 50 on all four quick seeds. G1t50, target 80.1, seeds 0/12/28/46: 92.9/84.9/89.3/87.7 becomes 88.9/91.0/69.7/83.4, so seed 28 FAILS (11 plants unsupplied, from 1; 4 short of power; 6 closed, from 2). Income over play ticks 26 to 50 rises 34% to 72% on three seeds and falls 2% on seed 28. One opening major on seed 0 goes from no quarter in the red to 14 of 20. corp_ai_predictive_harness R3 (the taper row) fails under C: its fixture assumes the horizon.

**Why it matters.** The chain's first link is bought abroad, so mines become customers of imports and not of industry. The stated purpose is half met.

- A) Leave it: engines stay an import until markets grow, or the player builds the works
- B) A building may carry its own build time; a small works that stands in two months is forecast over three months, not seven (new data key, untested)
- C) The glut forecast compares a month of output with a month of demand, for every building (moves every world; an AI-reading change; tested, results above)

> **Recommendation:** A for this merge. C does get works built, but not as it stands: it overbuilds past what inputs and power can carry. It is an economy-wide change and has its own item, BL-1930 (month-for-month glut forecast; Ben, 2026-12-16: 'Yes, save it'), not this branch. The earlier advice to shrink the batch alone was wrong.

### NR-1418 — Cars have almost no buyers
*decision taken on your behalf · raised 2026-12-15 · from BL-1867 build, 2026-12-15 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

Only centres of scale 4 and up want cars: 2 to 8 of them in 20 years on seed 0, 0 or 1 on seed 28. They bid about 0.1 cars a month between them; one works makes 2.7.

**Why it matters.** Automobiles are a good no one makes.

- A) Leave it until cities grow
- B) Want cars from scale 3
- C) Raise the volume at scale 4

> **Recommendation:** B.

### NR-1419 — A method's input imports from an empty shelf
*decision taken on your behalf · raised 2026-12-15 · from BL-1867 build, 2026-12-15 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

Method inputs follow the import rule a works' inputs follow. Without it no mine could step before the first engine and no works would start before the first bid: 41 nations held the technology for years and none mechanised. A shelf that opened the month with some, but too little, still scales the mine back; a works tops up by import there. Evidence since: in the test where 21 small Engine Works stood, the 65 mechanised mines ran at half fill, because a little local supply on the shelf shuts the import off. Tested 2026-12-16 beside option C of NR-1417 and a quarter batch: with B, mines run 98% to 100% fed at year 20, against 76% and 96% without it.

**Why it matters.** It is what lets the first mine step, and it is why engines can stay imported.

- A) Keep
- B) Let a short shelf top up by import too, as a works does

> **Recommendation:** A while every engine is imported; B in the same change that first gets an Engine Works built, or local supply starves the mines it feeds.

### NR-1420 — How much engine and fuel a mine burns
*decision taken on your behalf · raised 2026-12-15 · from BL-1867 build, 2026-12-15 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

0.001 engines and 0.004 refined fuel per unit made. Rule: fed only by imports, the step costs half of what it adds on coal at base price. At twice that and more (0.002 and 0.01) it lost money on coal and iron, and 26 to 32 sites stepped against 129.

**Why it matters.** It sets who mechanises and how large the engine market is.

- A) Keep
- B) Dearer, so only rich ores step

> **Recommendation:** A.

### NR-1440 — SHQ: two calls taken in writing up the form
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) design form, 2026-12-18*

(1) You chose a new stockpile budget line. The existing strategic_reserve line already reads "buying goods to hold, off a market shelf" and has no consumer, so the SHQ intake takes it rather than adding an eleventh line. (2) Generation opening stock: every nation opens with a reserve of small arms, armoured vehicles and artillery on its shelves (CORPORATION_GENERATION.md). With units drawing only on SHQs, that reserve must open on the SHQ stockpiles instead, or every unit starves at the handoff. Not yet written into the doc; the build decides where.

**Why it matters.** (1) keeps the budget enum unchanged. (2) decides whether the opening armies are fed.

- A) Keep both
- B) Add a new line instead of strategic_reserve
- C) Leave the opening reserve on the shelves

> **Recommendation:** A.

*Files: `docs/economy/MARKETS.md`, `docs/politics/NATIONS.md`*

### NR-1456 — What does an oasis do?
*question · raised 2026-12-20 · from BL-1944 (OASIS), tile set rulings 2026-12-20*

You ruled to add an oasis: one tile of water and palms inside dunes. It was offered as needing rules, and none are written. Dune ground takes no Farm, and a Well only where a river or lake is beside it.

**Why it matters.** It is the one new tile type that changes play, so generation and placement wait on the answer. Dunes are about 2% of the home world's land, so there would be few.

- A) Fresh water: the Well can be built on it and on the tiles beside it
- B) A, and it is habitable ground: a farm works there and a population centre can stand on it
- C) Look only, no rules

> **Recommendation:** B. It makes one desert tile worth holding, and uses rules the game already has for river tiles and fertile ground.

*Files: `docs/economy/TILES.md`, `docs/economy/PRODUCTION.md`*

### NR-1457 — Tile sets: three calls taken in writing up your rulings
*decision taken on your behalf · raised 2026-12-20 · from BL-1959 (TILE_GROUPS), tile set rulings 2026-12-20*

(1) A large run of one type is split into several groups, or the widest plains would be one look for thousands of tiles. (2) Water drawn inside a tile set (a woodland lake, melt pools, a gorge's stream) is decoration: no rule reads it. (3) Savanna replaces the patchwork fields in the two warm bands, so fields appear only in cooler country.

**Why it matters.** (1) sets how often the look changes as you pan. (2) means a player may see a pool and find no Well can use it. (3) decides where farmland is seen.

- A) Keep all three
- B) Change one

> **Recommendation:** A.

*Files: `docs/ui/RENDERING.md`*

### NR-1441 — SHQ: the hire and gate goods that are not military stay on the shelf
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

The SHQ holds only the ten military goods (MARKETS.md: "Nothing else is a military supply"). A land hire's gate axes also name steel and iron ore, coal and petroleum, and agricultural produce; an air or sea hire names alloys, computers and steel. Those still come off the nation's shelves at the posted price, and the campaign gate reads them there. Rations and refined fuel on the same axes come off the SHQs. So a hire draws from two places.

**Why it matters.** The design says the SHQ is the only military source. Read strictly, the hire's steel is military too, and should be held at an SHQ.

- A) Keep: only the ten military goods are SHQ goods; the rest of a hire buys off the shelf
- B) Make the hire's non-military goods SHQ goods as well (widens what an SHQ holds)
- C) Drop the non-military goods from the hire and the gate

> **Recommendation:** A. It is what the doc's list says, and the shelf purchase is priced and purse-checked as before.

*Files: `src/world/corp_command.cpp`, `src/world/recruits.cpp`, `src/world/unit_roster.cpp`, `docs/economy/MARKETS.md`*

### NR-1442 — SHQ: "nearest" is the haul for monthly supply, grid distance for the rest
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

A unit's monthly supply takes each good from the SHQ with the cheapest haul quote over its nation's network, as the doc says, and pays that haul. A hire, a refit, a wing's and a ship's upkeep pick the nearest SHQ by grid distance on the same body instead, falling back to another body's SHQ for a hire or refit. Those verbs run outside the tick's route cache. A hire's recruits are still billed at the base haul quote. Two looser edges: the campaign gate and a hire's goods check read the nation's SHQ stock summed over every body, and a hire or refit with nothing on its own body draws from another body's SHQ, so stock can reach across bodies at a hire. A warship raise draws only from its market's body.

**Why it matters.** Two units at the same tile can rank SHQs differently for supply and for refit when roads bend. The haul paid is right; only the order differs.

- A) Keep the grid order and the cross-body fallback for the one-off draws
- B) Build a route cache for every hire and refit (slower verbs)
- C) Use the grid order everywhere (cheaper, but a unit no road reaches would still be fed)

> **Recommendation:** A.

*Files: `src/world/shq.cpp`, `src/world/corp_command.cpp`, `src/world/air_combat.cpp`, `src/world/sea_combat.cpp`*

### NR-1443 — SHQ: the defaults and the opening stock
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

Defaults chosen (economy.military.shq): target six months of the army's camp draw split over the SHQs, cap three times base price, the capital's SHQ adding 12 small arms, 8 armoured vehicles and 6 artillery pieces. The opening lays three months of rations, ordnance and fuel on the SHQs at generation, made from nothing as the old shelf reserve was. Ordnance's monthly basis is one full ammunition stock, since a unit in camp spends none. Measured against base d11cf169a, 16 seeds: market_viability pooled G1 81.6 -> 83.8, G1t50 82.7 -> 82.9, G1b 2.9 -> 2.1, G2 166.6 -> 172.8, G3 99.7 -> 99.8, all PASS both sides. Opening parity 20:4: majors losing money 4 -> 5 of 64, under 100 credits 4 -> 4, end treasury median 2931 -> 3359, minors' median treasury 93 -> 325. Rivals in the red at the seat (NR-1261) fall from 3-27 per seed to 0-1. Units starved to death in ticks 1-50 on seeds 0/12/28/46: 117 -> 161 (+38%), none hungry at the handoff on either side. After the cold-review fix that lets a capital SHQ feed its units by route: 163 (seeds 0/12/28/46: 43/39/30/51), so the rise was not routing; it was mostly the intake buying fuel before rations, since fixed (NR-1446). Gates were not rerun after that fix: it changes only capital-SHQ draws, and market-centre quotes are unchanged by construction. The parity harness's curve-materials FAIL is pre-existing (16/16 shards on both sides).

**Why it matters.** The opening stock is a gift outside the economy, and the target sets how much of the treasury the strategic reserve line pulls into goods.

- A) Keep these defaults
- B) Open with no consumables, only the kit reserve (units draw from day one's intake)
- C) Different months or cap multiple

> **Recommendation:** A.

*Files: `scripts/economy.lua`, `src/world/shq.cpp`, `docs/economy/MARKETS.md`*

### NR-1444 — SHQ: what the rivals tune, and the player's SHQs during the settle
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

Each month a rival nation re-reads its SHQs' defaults from its army's draw and scales the caps down when its treasury is under twelve months of the army's goods at base price (never below base price). It issues set_shq_intake only on a move of more than 5%. During the pre-game settle no seat is held, so the player's nation is tuned the same way; from the handoff it is never touched. An SHQ stood without settings (a new or captured centre, or a v123 save) takes the default settings at its first intake pass, for any owner, the player included; an owner's own setting is never overwritten.

**Why it matters.** The cap scaling is a judgement inside the 2026-12-18 grant (a rival sets its own intake). The defaults on a new SHQ touch the player's nation once, as a new building's settings do, so it does not sit unable to buy.

- A) Keep
- B) A new SHQ of the player's opens with no settings and buys nothing until set
- C) Rivals keep the defaults and never scale the cap

> **Recommendation:** A.

*Files: `src/world/nation_ai.cpp`, `src/world/shq.cpp`*

### NR-1455 — One SHQ per world: the calls taken while building it
*decision · raised 2026-12-21 · from BL-1956 (SHQ_PER_WORLD) build, 2026-12-21*

Built from the ruling on NR-1452. Calls taken: (1) a hire or refit takes its kit off the CAPITAL's SHQ wherever the unit stands, as its recruits come from the whole nation; only a unit's running supply comes off its own world's SHQ. (2) The capital's SHQ still sizes its defaults for the whole force; a base's SHQ for the units, wings and ships on its world. (3) A rival sets its base's SHQ under the existing grant to set its own SHQ's intake. (4) The settings alert clears when a good is set at any of the nation's SHQs. (5) The save layout is unchanged, so no version bump; the reader now allows one record per tile, not one per nation. (6) A base's SHQ buys off its base's market only; nothing orders rockets for it, so the player ships goods there with standing rocket orders, and a rival's off-world army eats only what its rocket trade happens to land. (7) The kit reserve is held only at the capital. (8) The 'Cap at N units' purse is one figure for the nation.

**Why it matters.** Call 6 means a rival's off-world army can starve, as no rival plans military shipments. Call 1 lets a far army re-equip without a launch.

- A) Keep all eight as built.
- B) Change named calls (say which).

> **Recommendation:** A. Call 6 is the one to watch once off-world war is played.

*Files: `src/world/shq.cpp`, `src/world/nation_ai.cpp`, `src/ui/military_ledger.cpp`, `src/world/world_save.cpp`, `docs/economy/MARKETS.md`*

### NR-1461 — Tech ages: two calls left open by the 2026-12-28 rulings
*question · raised 2026-12-28 · from Tech ages planning session, 2026-12-28*

Ben ruled the four ages, the five quests with any four opening Space Colonisation, open branches, and dead techs first. Of five calls recommended to him, (1) is ANSWERED (Ben, 2026-12-28): superconductors, fusion, nanotubes and quantum computing move to Space Industrialisation. (2) is ANSWERED the same day: four of the five quests sit at the ends of their branches. (3) is ANSWERED against the recommendation: the new gate binds running campaigns too, his own included. Two are open: (4) ask for any three of six quests to leave each later age, beside one large deed; (5) price later ages at 1.5 times the RP unit, about 45 years an age.

**Why it matters.** Both shape how long the later ages last. Neither blocks current work: they can wait until those ages are designed.

- A) Take the remaining two as recommended.
- B) Change named calls (say which).

> **Recommendation:** A. Calls 4 and 5 can wait until the later ages are designed.

*Files: `docs/research/TECH_AGES_PLAN.md`, `docs/economy/ERAS.md`, `docs/economy/RESEARCH.md`, `docs/economy/tech/EARLY_SPACE_TREE.md`*

### NR-1462 — Energy technologies cut power, not fuel
*decision · raised 2026-12-28 · from BL-1966 (dead techs, first half), 2026-12-28*

Four Energy nodes promised "fuel draw -2% (or -3%) at every building". No building draws fuel as an input any more: every one draws Power (PRODUCTION.md, Power is an input). Taken on Ben's behalf: they cut power draw, and the card says so. The node names (Fuel Economy I-III, Energy Security) are unchanged, and a power plant's own fuel is not cut.

**Why it matters.** A plant burning fuel for the grid is the only fuel draw left, so the literal reading would touch a handful of buildings.

- A) Keep power draw.
- B) Keep power draw and rename Fuel Economy.
- C) Cut power plants' fuel instead.

> **Recommendation:** A.

*Files: `docs/economy/PRODUCTION.md`, `docs/economy/tech/DIGITISATION_TREE.md`*

### NR-1464 — Mass Surveillance still does nothing
*question · raised 2026-12-28 · from BL-1966 (dead techs, first half), 2026-12-28*

Mass Surveillance promises Discontent -30% now for a floor that rises 5 points a year. Only the first half can be read today: the floor needs a figure saved per nation. Wiring the relief alone would make the trap a free 30%, so both halves stay unread. Its paired choice, Mass Television, works.

**Why it matters.** Until then the pair is not a real choice. The floor belongs in the per-province Discontent model (BL-1934, Discontent per province) on the politics branch, so building it before that merge would be thrown away.

- A) Build the floor after the politics branch merges, with BL-1971 (dead techs, the rest).
- B) Build a national floor now and move it later.

> **Recommendation:** A.

*Files: `docs/economy/tech/DIGITISATION_TREE.md`, `docs/politics/NATIONS.md`*

### NR-1466 — First Cargo to Orbit cannot be done before the age it opens
*question · raised 2026-12-29 · from Rival quest census, 2026-12-29*

A cargo rocket flies between two Launchpads of your own on two bodies. A pad off home needs a base, and a base needs Off-World Bases, a Space Colonisation technology. Once four quests guard that age, nobody can do this quest first, so any four of five means the other four, all of them. Today the technology can still be reached early, so the quest works until the gate goes in.

**Why it matters.** It must be settled before BL-1969 (four-quest gate) is built. In fifty years on two worlds no rival met more than three quests.

- A) Change the deed to a satellite of yours reaching another body. It needs only Rocketry and a Launchpad.
- B) Drop the quest and ask for any three of the four left.
- C) Keep it, and move Off-World Bases ahead of the gate.

> **Recommendation:** A. It keeps the quest's place and meaning, and any four of five stays a real choice.

*Files: `docs/economy/tech/DIGITISATION_TREE.md`, `docs/economy/ERAS.md`, `docs/research/TECH_AGES_PLAN.md`*

---

## Resolved

Kept, not pruned: the reasoning is the point. Prune only in a deliberate sweep, once the
answer has landed in an authority doc.

### NR-1088 — Should a rival's unit counter show its HP and readiness?
*question · raised 2026-10-27 · from BL-1425 (unit counter render)*

The counter and the unit card show HP, readiness and morale for the player's own units only. A rival's counter shows its owner colour and unit count, and its card shows no condition bars. This follows BL-068 (a rival's internals stay private) as the battle card already applies it. Your brief said units show HP and readiness, without saying whose.

**Why it matters.** Seeing a rival's spent units is how a player picks where to push, and fronts (BL-1427) will lean on it; but it is a widening of what the player sees of another nation, which is yours to rule.

- A: own units only (as built)
- B: everyone's bars always
- C: a rival's bars only where the player has units in contact or a recon satellite overhead (the intelligence layer, BL-1431)

> **Recommendation:** C, with A until satellites exist: it makes intelligence a thing worth buying.

> **RESOLVED.** Ben, 2026-11-27/28: C, by contact or recon - a rival's condition shows on its card and its counter once it is seen (beside one of the player's units, in a battle with them, or revealed by air recon). Done as BL-1771 (unit sighting).

*Files: `src/ui/body_surface_canvas.cpp`, `src/ui/selection_panel.cpp`, `docs/ui/DISCOVERY.md`*

### NR-1143 — Research spends outside net: should it count, and how does it share with construction?
*question · raised 2026-11-05 · from BUILD_PAYBACK_CENSUS (BL-1496)*

The research line takes a weighted share of the treasury, up to what the queue owes, as a direct expenditure the quarterly return does not carry. Mean 1,644 credits a major-quarter over 20 years, against net of 1,000-2,500. So the header NET and the Earnings chart overstate free cash, and "a mine costs six months of net" means different things before and after research. Recommended: book research in the return, so NET is the money left; the mine target then reads net after research.

**Why it matters.** A player with a research queue may have little left for construction under the new prices, and a share of treasury shrinks as the opening treasury falls. This sets how research and construction compete at the opening.

> **RESOLVED.** Ben: "Yes, count research." Research counts inside net; written into FINANCE § The quarterly return; the work is BL-1539 (research in return).

### NR-1144 — Sprint 63 defaults taken without a form question: overturn any you dislike
*decision · raised 2026-11-07 · from Sprint 63 lanes*

MARKET: pip rather than glyph on the Build door; name column 72 px. CANVAS: rival convoy card; Total force reads a unit count; no hover on a convoy marker. SHELL: UI scale 0.875; exit warnings; a single quicksave behind Load. WAR: stranded cargo rule; retreats occupy; muster allowed on occupied ground; no territory tint for occupation. ART: default framing off the ladder (zoom 4/3); top rung 2x at 4K; scrub round, forest fringe pointed. CONSTRUCTION: 0-cover rows never warn; a rising shelf gets no credit; a 7-good basket may scroll. GENERATION: seed 25 loses one station.

**Why it matters.** Each was small enough to take as a default, and each is visible in play.

> **RESOLVED.** Ben, 2026-11-09: defaults accepted, with one addition: fronts fit land tiles only, not coast.

### NR-1147 — Novelty: a major with no cluster of its own enters the tree grammar
*novel-work · raised 2026-11-07 · from Sprint 63 small lane*

docs/economy/RESEARCH.md gains a sentence for a major that needs one node of each arm rather than two minors. The wording is the lane's, not yours.

**Why it matters.** A grammar exception is how a tree loses its grammar.

> **RESOLVED.** Ben, 2026-11-09: keep the new shape (one node of each arm).

### NR-1154 — Elimination as built: five calls, and rivals may now end the player
*decision taken on your behalf · raised 2026-11-10 · from war lane building BL-1562 (war both hostile, elimination), commit 0eba4369*

Taken while building: (1) elimination fires on no LAND province; coastal-water provinces pass to the conqueror with the cession; (2) every truce naming the ended nation is erased, including the one just written with the conqueror; (3) sentiment rows to and from it are deleted, generation grudge seeds kept as history; (4) its live capital is cleared, its generation capital kept as identity; (5) a debt written off sets the treasury to 0, which creates money outside the money books. Consequence of the legal verb under the existing AI grant: a rival imposing peace at 100 can now cede the last province and end any nation, the player included. Rival defenders push from the declaration rather than after answering.

**Why it matters.** Call 5 breaks money conservation; the AI consequence means a campaign can be lost to a rival peace term.

- Keep all as built
- Debt passes to the conqueror (conserves money)
- Rivals may not impose a last-province cession on the player

> **Recommendation:** Keep 1-4. Ben to choose on 5 and on the rival ending the player.

> **RESOLVED.** Ben, 2026-11-10: keep as built. A debt is written off at elimination (money is created; accepted). A rival's imposed peace may end the player. The land-only trigger, erased truces, deleted sentiment and the cleared capital stand. Written into NATIONS.md § Elimination.

*Files: `src/world/war.cpp`, `docs/politics/NATIONS.md`*

### NR-1155 — Population growth as built: 1.18%/yr pooled, and centres demote on their first bad quarter
*question · raised 2026-11-10 · from population lane building POPULATION_GROWTH_RATE (growth as a rate), commit 317c6bfe*

16 seeds, 40 quarters: pooled growth -0.22 -> 1.18%/yr (target about 2%); a third of centre-ticks still fail a floor and shed 1.6%/yr. Seeds 92/17/27/13 grow 2.0-2.3%; seed 64 is flat. Handoff shape: centre heads +3.5%; villages 245 -> 305, towns 274 -> 249, cities 248 -> 212. Cause of the shift: generation seeds every centre at exactly its rung headcount, and the first failing quarter now sheds 0.4% and demotes at once (the old step waited 10 quarters). No nation reaches qualification 0.8 on any library seed.

**Why it matters.** The opening map loses a seventh of its cities to a rounding edge, and growth runs below the anchor.

- Add a demotion margin (demote below e.g. 90% of the rung)
- Seed centres above their rung at generation
- Calibrate growth: staples floor, decline rate or staple supply
- Accept as built

> **Recommendation:** A demotion margin first, then re-measure growth before touching the dials.

> **RESOLVED.** Ben, 2026-11-10: accept as built. Centres may demote on their first bad quarter; pooled growth 1.18%/yr stands; no demotion margin and no seeding headroom.

*Files: `src/world/economy_system.cpp`, `src/world/population_generation.cpp`, `docs/economy/POPULATION.md`*

### NR-1142 — Does offshore drilling join sprint 64?
*question · raised 2026-11-05 · from OFFSHORE_DRILLING (BL-1522)*

You ruled offshore drilling lands with the naval system, and it is parked on that. It is a separate build: new sea petroleum moves world generation, TILES.md must change, and shelf-only against open ocean is unruled. I left it out of sprint 64's plan.

**Why it matters.** Adding it enlarges an already five-difficulty sprint and adds a second world-mover to its re-bless.

> **RESOLVED.** Ben, 2026-11-05: keep it out of sprint 64. BL-1522 (offshore drilling) stays parked.

### NR-1188 — Opening fleets: the transport can berth where no land unit can reach it
*question · raised 2026-11-08 · from OPENING_FLEETS (BL-1532) live click*

Live click, Quick Start seat Keitoheim Meido, 1960 Jan 26. The kit lists the transport fifth, so with three ships to a berth it spills to the second sea port. Here that is Dutum, a small island port with no military base and no land unit. Boarding needs a land unit on or beside the transport's own port, a transport takes no order to sail to another port, and land units are raised only at a base. So this seat's transport can never be boarded, and the landing can never be clicked. Tukornom, the capital port and the only base, holds the three warships.

> **Recommendation:** A, cheapest and always legible; C is worth a backlog item on its own merits.

> **RESOLVED.** Ben, 2026-11-08: A, transport first. Both kits list the transport first, so it berths at the capital port; written into MILITARY.md § Sea.

### NR-1189 — Rival nations' land hire: MILITARY.md says the build scorer hires, the code hires only for corporations
*question · raised 2026-11-08 · from RIVAL_FLEETS (BL-1533) landing force*

MILITARY.md § The muster interface says rival nations hire land units through the build scorer, carried to the nation unchanged (Ben, 2026-10-23), under a soft cap of three. The scorer in src/world/corp_ai.cpp scores a hire only when the actor is not a nation (a BL-1401 comment: a corporation's only), and corporations are retired. So today no rival nation hires a land unit in the build pass. The landing force (Ben, 2026-11-08) now hires one for a ready transport, inside the sea pass; that is the only rival land hire running.

> **Recommendation:** A reads truest to the 2026-10-23 ruling, but it is a world-mover; B is a doc edit today. Your call.

> **RESOLVED.** Ben, 2026-11-08, by the force-sizing form: rival nations hire land units again, up to the income target (MILITARY.md § Force sizing). The work is BL-1552 (force sizing).

### NR-1156 — A blockade moves prices both ways: what it re-ships falls, what it imports rises
*question · raised 2026-11-10 · from NAVAL_WAR_READING (BL-1535)*

MILITARY.md § Blockade says the cost of a closed port lands on the blockaded market's prices. On the three library seeds where a blockade closed a port, it did not. Blockaded price against its own price the tick before closing, netted of the other markets' move over the same span: seed 0 0.998 vs 1.040, seed 31 1.038 vs 1.038, seed 60 1.055 vs 1.026 (110, 864, 880 readings). The blockaded markets read 14-24% below other markets, but they were cheap before closing. Likely cause, unconfirmed: each market has other ports or land routes, so one closed port reroutes trade without shortage. CORRECTED 2026-11-10 (Ben chose C, "Make closure bite"; the reading below came after, and changes the premise). The all-goods mean hid two opposite moves. Each closure shut 1 of its market's 5-7 ports. On seed 31 it cut landings 67% (sea 1041 -> 108 a tick) but cut the market's own buying faster: steel demand 73 -> 21 against supply 27 -> 11, all of it in the construction/upkeep/trade channel (no household, background or processor steel), so steel fell 20% against +8% elsewhere and silica's shelf grew 14 -> 34. Likely cause, unproven: the closed port's trade points went, so the owner's outbound trades stopped buying there. Pure imports did rise: seed 60 tobacco +88% against +53% elsewhere. Open oddity: seed 31 machinery fell 473 -> 370 with supply 1.7 -> 0.1 and demand flat; not yet explained.

### NR-1193 — Naval merge: an ended nation's fleet disbands with everyone aboard
*decision taken on your behalf · raised 2026-11-10 · from naval merge fix-up 2de15672 (elimination predates ships)*

When a nation ends (NATIONS.md Elimination), its ships are erased where they stand with everyone aboard, its sightings and every sighting of its ships go, and its ship designs clear. The save refuses an ended nation that still owns a ship, a sighting or a design.

**Why it matters.** A transport at sea when its nation ends loses its embarked army outright.

- Keep: the fleet ends with the nation
- Ships pass to the conqueror like other property
- Ships at sea return to the nearest friendly port first

> **Recommendation:** Keep; it matches units disbanding where they stand.

> **RESOLVED.** Ben, 2026-11-10: keep. An ended nation's ships disband where they stand, everyone aboard. Written into NATIONS.md § Elimination.

*Files: `src/world/war.cpp`, `docs/politics/NATIONS.md`*

### NR-1194 — Naval merge: MILITARY.md domain rows reworded where both lines changed them
*decision taken on your behalf · raised 2026-11-10 · from naval merge 62277745 (conflict in the MILITARY.md domain table)*

Main's land-only march ruling (Ben, 2026-11-09) and the naval branch's transport rows met in one table. Merged wording: coastal_water "No, bridges excepted (Ben, 2026-11-09); crossed only aboard a transport"; open_ocean "Only aboard a transport".

**Why it matters.** The table is the authority for where a land unit may stand.

- Keep the merged wording
- Reword

> **Recommendation:** Keep.

> **RESOLVED.** Ben, 2026-11-10: keep the merged MILITARY.md domain-row wording for coastal water and open ocean.

*Files: `docs/military/MILITARY.md`*

### NR-1160 — Near-space design filled in on your behalf: slot counts, signal delay of one quarter, data home only through coverage
*decision taken on your behalf · raised 2026-11-10 · from space-mechanics session (worktree claude/space-mechanics-design), writing your form answers into SPACE_ASSETS.md*

Your answers set the shape; I chose the rest. Nodes: surface, low, high per body, plus L1/L2/L4/L5 per pair (L3 left out). Slots: low 8 + 4 per Earth mass, high 4 (planet) or 2, L4/L5 3, L1/L2 2; first come, first held. Launch buys spacecraft_components + propellant off the home shelf. An order outside comms coverage waits one quarter; research, observation and survey data are earned only in coverage. An edge module (Dock, Shipyard) enclosed by a grid upgrade goes idle until refitted. Upgrades: 5x3 -> 7x5 -> 9x7. Budgets stop the newest module first. Solar power falls with the square of orbital radius.

**Why it matters.** These are the numbers and rules a first playtest of v0.4.0 will feel.

- Keep them
- Name the ones to change

> **Recommendation:** Keep them until the spectator run and your playtest say otherwise.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `docs/economy/SPACE_ASSETS.md`*

### NR-1161 — Far-space design written whole on your behalf (SPACE_FLEETS.md and six sibling sections)
*decision taken on your behalf · raised 2026-11-10 · from space-mechanics session, designing v0.5.0 so its lanes can run while you are away*

New doc docs/military/SPACE_FLEETS.md: five hull classes (Hauler, Lander, Tug, Frigate, Cruiser; Cruiser only from a Shipyard); a dv budget that refuses an unaffordable move, cargo adding mass; refuel at a Dock+Fuel depot or over an owned Launchpad; a Dock berths two; space convoys are Haulers on the cheapest path, interdicted by hostile armed fleets on it; daily deterministic battles at a node; blockade = hostile armed fleet in low orbit with none of the holder's; bombardment from low orbit and an orbital defence battery. Also: debris as wear and cascade (SPACE_ASSETS), mapping-then-prospecting (DISCOVERY), bases as capitals that partition a body into provinces on first landing (NATIONS), war across every body (MILITARY), war-placed front pins (LAYOUT), seeded solar storms (EVENTS), firsts with a research grant, the propellant loop and the next age's tree (ERAS).

**Why it matters.** It is a large design taken without a form. Each piece is in its owning doc, so a change is an edit there.

- Keep and build as written
- Pause v0.5.0 lanes for a design form when you are back

> **Recommendation:** Keep and build; your v0.6.0 playtest is the place to reshape it.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `docs/military/SPACE_FLEETS.md`, `docs/economy/SPACE_ASSETS.md`, `docs/ui/DISCOVERY.md`, `docs/politics/NATIONS.md`, `docs/military/MILITARY.md`, `docs/ui/LAYOUT.md`, `docs/EVENTS.md`, `docs/economy/ERAS.md`*

### NR-1162 — Space work is on its own branch, ids from BL-1580 and sprints 65 and 66
*observation · raised 2026-11-10 · from space-mechanics session*

All space work lands on branch claude/space-mechanics-design (worktree .claude/worktrees/space-mechanics-design), cut from local main and merged with main as it moves. It is not merged into main: main's checkout is shared, and other sessions commit there. Backlog ids start at BL-1580 (a gap above BL-1567) and NR ids at NR-1160, so a parallel session minting on main does not collide; sprints are numbered 65 (near space) and 66 (far space).

**Why it matters.** Merging the branch into main, and whether 65/66 clash with a sprint another session opened, are yours to decide.

- Merge into main when you are back
- Keep it on the branch until v0.6.0

> **Recommendation:** Merge at each version cut, after your look.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `docs/development/sprints.json`, `docs/development/backlog.json`*

### NR-1164 — Generated bodies other than the homeworld carry mass 1.0, so a moon's climb is cheap only because it has no air
*question · raised 2026-11-10 · from BL-1580 (orbital graph) lane report, confirmed by its harness WARN line on seed 20260911*

hard_coded_world.cpp sets mass_earths only on the homeworld; planetology's per-body masses are not copied onto body_component. On the generated world the moon climbs 8.0 dv against home's 12.16 (atmosphere does all the work), an asteroid climbs 8.0, and low-orbit slots read 12 for both instead of 8. Copying the masses fixes it but moves body_km_per_tile (logistics.cpp) and so very likely the digests.

**Why it matters.** Your item 7 wants smaller bodies cheaper to launch from; today the gap is half what it should be, and the asteroid is as heavy as the moon.

- Copy planetology masses in generation and re-bless the digests
- Keep body_km_per_tile on the old value and give the graph its own mass read
- Leave it until v0.6.0

> **Recommendation:** Copy the masses and re-bless at the v0.4.0 cut; you said continuity between releases is not a constraint.

> **RESOLVED.** Ben, 2026-11-10: generate each body's size and density, and derive its mass (PLANETOLOGY.md § The prototype body set); the orbital graph reads it. Work: BL-1638 (generated body mass).

*Files: `src/world/hard_coded_world.cpp`, `src/world/orbital_graph.cpp`, `src/world/logistics.cpp`*

### NR-1165 — Which Digitisation node unlocks each near-space thing, and the Early Space tree's first cut
*decision taken on your behalf · raised 2026-11-10 · from BL-1592 + BL-1607 lane report*

Every near-space unlock rides an existing Digitisation node as an added mechanic effect (no node added): e.g. Comms role on Communication Satellites, Navigation on Satellite Navigation, Observation on Thermal Imaging, Survey on Seismic Survey, astronaut training on Mass Higher Education, Dock on Gantry Cranes, Power on Photolithography, 7x5 grid on Numerical Control; the station core sits on Rocketry so a nation can found a station as soon as it can launch. The Early Space tree's first cut is three trees of one branch each (In-Situ Propellant, Interplanetary Convoys, Space Force; 54 nodes), keyed by the Digitisation quests named in keys_next_branch; the other six named branches are reserved. Kit item keys (two drives, two tanks, two armaments, two armours, a debris arm) were invented; quest deeds, advantage figures and Era 3 branch names are placeholders.

**Why it matters.** Where an unlock sits sets how soon a nation reaches each module, which is the opening of the space race.

- Keep
- Move named unlocks

> **Recommendation:** Keep until the spectator run shows how soon rivals reach each module.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `docs/economy/tech/DIGITISATION_TREE.md`, `docs/economy/tech/EARLY_SPACE_TREE.md`, `src/world/space_tech_keys.hpp`*

### NR-1166 — Novel work: per-tree research state so a nation can research the next age's tree
*novel-work · raised 2026-11-10 · from BL-1607 lane report*

The research queue has one held set and one queue, both sized to the Digitisation tree, and no Era 1 -> Era 2 gate query exists. Filed as BL-1612 (early space researchable): per-tree state with a save leg, the gate query, and branch keys by quest. All Digitisation quest deeds are declared unread, so no branch can be keyed today; the item reads them or lets the gate stand in.

**Why it matters.** It grows the research system from one age to two, which no doc had designed in code terms.

- Build it as filed
- Collapse far-space unlocks onto the Digitisation tree instead

> **Recommendation:** Build it as filed; it is the shape RESEARCH.md already describes.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `docs/economy/RESEARCH.md`, `src/world/nation_tech.cpp`*

### NR-1167 — Re-pin the player_seed_sweep digests at the v0.4.0 cut (the save format moved them, the world did not)
*question · raised 2026-11-10 · from BL-1583 lane report: save v80 -> v81*

Adding the station section bumped world_save_version 80 -> 81, and player_seed_sweep --digest-check fails seeds 46 and 31 on D_land, D_settle and D_seat (D_search unmoved). rebless_shape_probe on both trees: every ROW and MIX line identical, so the world is unchanged; only the stream moved, as with earlier version bumps. More space save legs land in sprint 65 (slots, roles, pending orders, per-tree research), each moving the stream again.

**Why it matters.** A failing digest gate hides any real world movement that lands beside it.

- Re-pin once at the v0.4.0 cut, with a shape probe either side
- Re-pin after each save leg

> **Recommendation:** Once at the v0.4.0 cut; I will run the shape probe and leave the re-pin for your go.

> **RESOLVED.** Ben, 2026-11-10: re-pin once, after the launch fix lands.

*Files: `tools/verify/player_seed_sweep.cpp`*

### NR-1168 — Station model calls: core costs, module numbers, which module stops, removal keeps crew
*decision taken on your behalf · raised 2026-11-10 · from BL-1583 + BL-1585 lane report*

Core launch 50,000 cr, upkeep 2,500; core gives power 4, crew room 2, life support 2, needs 1 crew. Module draw/crew: Research 3/1, Defence 2/1, Power 0/0 (+6), Dock 1/1, Habitation 1/0 (+4 room), Life support 2/0 (+4), Fuel depot 1/0, Shipyard 4/2, Factory 4/2, Observatory 2/1, Relay 1/0, Cargo 0/0, Market 1/1. On a shortfall the newest module drawing on the SHORT budget stops (a Power module is passed over in a crew shortfall). An upgrade grows the grid when ordered, its truss launched after. Removing an arrived module moves its crew onto the core; a lost core loses the whole station and its crew. Training: 2 astronauts per centre per quarter, pool cap 20 per running centre; the Astronaut Training Centre costs 300 cr, 240 days, 35 steel.

**Why it matters.** These set how fast a station grows and what a shortfall feels like.

- Keep
- Name the numbers to change

> **Recommendation:** Keep until the spectator run.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/stations.hpp`, `scripts/economy.lua`*

### NR-1169 — Early Space branches open on a stand-in until quest deeds are read: Rocketry alone keys Interplanetary Convoys
*decision taken on your behalf · raised 2026-11-10 · from BL-1612 lane report*

Every Digitisation quest deed is declared unread, so no quest can be held and no Early Space branch could ever open. Stand-in (one place, branch_keyed_in): a branch is keyed if its quest is held, or if the quest's deed is unread and its major prerequisite is held. Consequence: any nation that meets the Era 2 gate already holds Rocketry, so Interplanetary Convoys (hulls, landers, tugs, drives) opens with the gate; In-Situ Propellant needs DG-PR-EN-C, Space Force needs Proven Readiness's major. One research pool and one queue: Digitisation entries are paid first. New dial space_gate_min_propellant = 1.0 (one launch's draw), since ERAS.md names a Lua threshold that did not exist.

**Why it matters.** It decides how soon far space opens after the first launch.

- Keep the stand-in until deeds are read
- Read the space quest deeds now (first convoy to another body etc.)

> **Recommendation:** Keep; the firsts item (BL-1606, space firsts) reads the same deeds and can retire the stand-in.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/nation_tech.cpp`, `docs/economy/RESEARCH.md`*

### NR-1170 — A new near-space command seam (space_command.*) beside the nation command path
*novel-work · raised 2026-11-10 · from BL-1588 lane report*

Space verbs (launch, move, fit, retire, set role and so on; 11 gameplay.space_* entries in ACTIONS.json) go through a new space_command seam. It holds a pending-order queue for signal delay: an order outside comms coverage waits one quarter, then applies or is dropped if it is no longer legal. The seam validates as an untrusted boundary, but no --serve/MCP transport carries it yet.

**Why it matters.** It is a second command path; the AI and the wire must both use it.

- Keep it separate (space orders carry delay; ground orders do not)
- Fold it into the nation command path later

> **Recommendation:** Keep; file the --serve/MCP transport as v0.5.0 work.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_command.hpp`, `docs/ai/ACTIONS.json`*

### NR-1171 — Launch cost formula and slot use: base + 250 per dv + goods value; slots only for satellites and cores
*decision taken on your behalf · raised 2026-11-10 · from BL-1581/BL-1582 lane report*

Launch cost = base + 250 credits per unit of delta-v climbed + the market value of the goods bought off the home shelf. Only satellites and station cores take an orbital slot. A station core may launch to any orbital node, including L-points. Launch and move debits are paid but are not yet booked as a line in the nation return.

**Why it matters.** It sets how expensive space is, and the return under-reports the spend.

- Keep these numbers for v0.4.0 and tune after the spectator run
- Book the debits as a return line now

> **Recommendation:** Keep the numbers; book the return line with the Space ledger item, BL-1591 (space ledger and designer).

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_command.cpp`, `docs/economy/SPACE_ASSETS.md`*

### NR-1172 — Station and satellite effect dials and stand-ins taken by the effects lane
*decision taken on your behalf · raised 2026-11-10 · from BL-1584/BL-1586 lane report*

Life support keeps no memory: a station either buys its rations this quarter or starves. Electronics stands in as the factory module's output good. An Observation satellite lifts only the vision fog, not the activity fog. Survey satellites start the mapping, at a stand-in rate until prospecting lands (v0.5.0). Dials: navigation factor 0.9, research module 50 RP a quarter; the rest are in space_effects.hpp.

**Why it matters.** These are first numbers; the spectator run will show whether they matter.

- Accept as first cut
- Revisit any dial

> **Recommendation:** Accept; revisit after the spectator observation.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_effects.cpp`, `docs/economy/SPACE_ASSETS.md`*

### NR-1173 — Space units: an authored hull and item stat table, the rocket equation, and a depot that buys propellant on its own
*novel-work · raised 2026-11-10 · from BL-1594/BL-1595 lane report*

Delta-v is the rocket equation over propellant aboard (never a stored delta-v). Five hulls (Hauler 10 mass/20 hp, Lander 8/15, Tug 8/20, Frigate 14/40, Cruiser 40/120 and yard-only) and eleven items (chemical drive ve 10, nuclear thermal ve 20, tanks 20/45, kinetic and missile armament, Whipple and composite armour, cargo and passenger bays, capture arm) are a new numeric table no doc owns. A working Fuel depot fills itself each quarter off the owner home shelf (200 a depot). Raising draws goods market-direct and credits no seller. Docking is own-nation only. Dials: launch_propellant_per_dv 0.1, repair 1/day, quarters_to_loss 4, berths_per_dock 2. Space-unit verbs, UI and cargo loading are owed (BL-1596 onward).

**Why it matters.** The table sets how far and how cheaply fleets move; the depot is a new automatic buyer.

- Accept the table as a first cut and tune at the v0.6.0 playtest
- Move the table into SPACE_FLEETS.md as authority now

> **Recommendation:** Accept; the numbers live on recipe_registry::space_units() and can move to Lua later.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_units.cpp`, `docs/military/SPACE_FLEETS.md`*

### NR-1174 — Pinned panel: pins travel in the UI save (save_game v28); the lens key and the panel share the column
*decision taken on your behalf · raised 2026-11-10 · from BL-1603 lane report*

Player pins are saved in the ui_state slice (save_game_version 28; v27 opens with no pins). Front pins are derived each frame and never saved: one per (war, body) where both sides hold land. The panel stops one margin above a grown lens key (a new shell_metrics hand-off). The pin toggle sits left of the band header go-to button, or ends the tile heading row. New verify read verify.pinned_panel() reports only what the panel draws; it reads no tile data, so no grant was taken. Fronts off the home body wait on BL-1602 (interplanetary war).

**Why it matters.** A save-format change and a chrome hand-off grew past a UI-only brief; a live click is still owed.

- Accept
- Keep pins out of the save

> **Recommendation:** Accept.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/ui/pinned_panel.cpp`, `src/core/save_game.cpp`, `docs/ui/LAYOUT.md`*

### NR-1175 — Circumplanetary assets: L5 clamped above the band, first-cut mark sizes, a new space_asset selection kind
*decision taken on your behalf · raised 2026-11-10 · from BL-1590 lane report*

At 1280x720 the bottom band (~280 px) covers the moon outer orbit, so its L5 diamond is clamped above the band and floats off its orbit when zoomed. The alternative is to lift the rung centre so the whole system clears the band. Satellite plate radius 5.5 px; station 8.5 px plus 2 per grid ring; the player dark magenta reads dim on the satellite plate. A new selection_kind::space_asset (a station selects by its core) and its band card were added; SELECTION.md carries the row. New verify calls near_space_fixture (staging) and circum_assets report only what the canvas draws and touch no tile data, so no grant was taken. The transit segment needs an origin node and departure tick on a moving asset (a save change): filed as work.

**Why it matters.** A visual call, and whether verify staging calls need a dated grant when they carry no tile data.

- Keep the clamp
- Lift the rung centre above the band

> **Recommendation:** Lift the rung centre; a clamped L-point lies about where it is.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/ui/circum_nodes.cpp`, `src/ui/circum_assets.cpp`, `docs/ui/CIRCUMPLANETARY.md`*

### NR-1176 — Spectator finding: rivals reach Rocketry (first 1976, 14 of 41 by 2000) but launch nothing, because no Launchpad ever exists
*decision taken on your behalf · raised 2026-11-10 · from BL-1589 lane report (seed 0 spectate to 2000)*

Rocketry holders: 2 in 1977, 3 in 1978, 7 in 1988, 14 by 1994. Launches 0, space spend 0: every holder is blocked no_launchpad. Nothing builds a Launchpad (not generation, not the nation build scorer), and placement_rules.cpp allows ONE Launchpad per body world-wide, so on a shared home world only one nation could ever launch. SPACE_ASSETS.md says a staffed Launchpad on the nation home body, i.e. one per nation. Training centres are never built either, so every astronaut pool is 0. Treasuries: richest about 35.6k in 1975, about 108k-123k by 2000; a comms satellite quotes about 23.5k, a core about 60k. DECISION TAKEN: the doc wins, the cap becomes one Launchpad per nation per body; rivals build a Launchpad and an Astronaut Training Centre through the build scorer on their own ground. I read this as inside the 2026-10-23 build grant (what to build, own ground) and the 2026-11-10 space grant (which names astronaut training), not a new widening; filed as BL-1615 (rival space groundwork).

**Why it matters.** This is the first hurdle Ben asked about: without it no rival goes to space at all.

- Accept: per-nation pads, rivals build pads and centres
- Generation opens a pad for each major instead
- Keep one pad per body and make it a contested asset

> **Recommendation:** Accept; it matches the doc and the existing grants.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/placement_rules.cpp`, `src/world/nation_ai.cpp`, `docs/economy/SPACE_ASSETS.md`, `docs/ai/AI_OPPONENT.md`*

### NR-1177 — Rival space scorer dials: research relief 0.25 for near-space keys, half-treasury reserve, a fixed 14-module target
*decision taken on your behalf · raised 2026-11-10 · from BL-1589 lane report*

The research picker weighed only Rocketry among mechanic keys; every other near-space key now earns research_space_key_relief 0.25 (half of research_unlock_relief) x the space emphasis. That moves rival research picks after the handover in every campaign, so post-handover campaign digests are expected to move (not measured, nothing re-blessed). Reserve: one action spends at most half the treasury and keeps 8 quarters of space upkeep. A comms satellite first, then a core at the cheapest free home node, then modules toward a fixed order (power, research, habitation, life support, power, research, observatory, comms relay, power, habitation, life support, research, fuel depot, cargo hold). Home body only; no upgrades, retasks or crewed missions. Never the player nation, even under spectate.

**Why it matters.** These set how fast and how far rivals climb.

- Accept as first cut
- Tune after the groundwork rerun

> **Recommendation:** Accept; re-read after BL-1615 (rival space groundwork) lets them launch.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/nation_ai.cpp`*

### NR-1178 — Space battle dials and stand-ins: pooled armour can stall a battle, double-count across two battles at one node
*decision taken on your behalf · raised 2026-11-10 · from BL-1597 lane report*

Defence module firepower 12, armour 6, hull points 40, mass 6; core mass 20; 16 closed reports kept. Armour is spent once per target per day, so a side whose whole fire is at or below the front target armour lands nothing and the battle can stall with no forced end. Defence damage lives in the battle record (no repair rule). One battle per (node, nation pair): a nation hostile to two others at one node fires its whole firepower into both. Crew loss may be counted in both the battle and the station step reports. Withdrawn fleets can meet again where they withdraw to.

**Why it matters.** A stalled battle never ends; the double-count favours a side fighting two enemies.

- Accept and add a stall rule later
- Add a daily minimum damage now
- Split a nation fire across its battles

> **Recommendation:** Add a stall rule (a battle with no damage for N days ends as a standoff) with BL-1598 (debris).

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_battle.cpp`, `docs/military/SPACE_FLEETS.md`*

### NR-1179 — Mapping then prospecting: the old probe and the two-step model overlap; deposits still show on mapped ground
*question · raised 2026-11-10 · from BL-1600 lane report*

Other bodies do have tile grids (Cinder 180x84, Selene 90x42, asteroids 30x14), and survey regions are the existing 8-tile partition. Knowledge is now per (nation, body); the home world counts as surveyed for all. A dispatched probe still reveals tiles and deposits the old way, and a body being mapped from orbit refuses a probe. The Planetary canvas gates deposits on survey_tile_visible only, so mapped ground still shows deposits before prospecting (UI work, noted on BL-1610 (base and prospect UI)). corp_ai reads the player mirror body.survey for fog. Novel: per-nation geographic fog state. Dials: satellite 4 regions/quarter, Observatory 2, prospect 1/quarter; region 0 stands in for the landing site; prospecting needs no comms coverage.

**Why it matters.** Two routes to the same knowledge confuse the player; the AI reads the player view.

- Retire the probe in favour of mapping then prospecting
- Keep the probe as a second, cheaper route

> **Recommendation:** Retire the probe; one route reads cleaner.

> **RESOLVED.** Ben, 2026-11-10: retire the probe; mapping then prospecting is the one route. Work: BL-1639 (retire the survey probe).

*Files: `src/world/survey_system.cpp`, `docs/ui/DISCOVERY.md`*

### NR-1180 — Space convoys: the straight-line lane kept for nations with no Hauler design; a chemical Hauler cannot round-trip home to moon
*decision taken on your behalf · raised 2026-11-10 · from BL-1596 lane report*

A nation with a live Hauler design ships inter-body trades as Haulers; one without still uses the old straight-line space lane (kept so worlds without designs do not move; the backlog says Haulers replace it). Unescorted Haulers meeting an armed hostile are lost with cargo; escorted ones wait (battles now exist, so the wait should become a battle). Unloading uses the lowest-id staffed pad of ANY nation on the body. The cargo cap reserves fuel for the empty trip home, with no refuelling counted, so the default chemical Hauler cannot round-trip home-moon; interplanetary Hauler trade is effectively closed until refuelling at the destination is counted. Each hop takes at least a day. Novel: the first cross-store save check (each outbound haul matches its live convoy).

**Why it matters.** As built, Hauler trade rarely pays and the old lane still carries most space trade.

- Count destination refuelling in the cap
- Retire the old lane now

> **Recommendation:** Count destination refuelling where the owner has a pad there; retire the old lane once rivals hold Hauler designs (BL-1608 (rival far-space AI)).

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_convoy.cpp`, `src/world/supply_system.cpp`, `docs/military/SPACE_FLEETS.md`*

### NR-1217 — Solar storms are the first campaign event built ahead of the event system: hard-coded, derived from the seed, purely negative
*novel-work · raised 2026-11-10 · from BL-1605 lane report*

A storm is a pure function of the world seed and econ tick: one seeded draw per 12-quarter solar cycle (750 in 1000 carry a storm), so about three a decade and nothing saved. Every L-point and every asteroid orbit is exposed; planet and moon orbits are sheltered (binary; the doc names no strength or shielding). A struck satellite is dark for every role read; a struck station stops all modules for the quarter; nothing is worn or lost; astronauts untouched. A working Observatory warns its owner a quarter ahead; only the player row posts, on the Field channel. It is C++, not a Lua event on condition_set / modifier_set, because the general event system (BL-548) is not built; EVENTS.md says no event may be purely negative, and this one is. The canvas does not yet mark a dark satellite or stormed station.

**Why it matters.** It sets a precedent for events built before the event system.

- Accept as a hard-coded stand-in, migrate when the event system lands
- Give storms an upside now (e.g. research from an observed storm)

> **Recommendation:** Accept; add the upside and the canvas marker with BL-1609 (fleet UI).

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/solar_storm.hpp`, `docs/EVENTS.md`*

### NR-1218 — Space ledger: rail slot 9 renumbers History and the developer tail; a verify fixture writes the player tech, buildings and treasury
*decision taken on your behalf · raised 2026-11-10 · from BL-1591 lane report*

Space sits at rail slot 9 after Diplomacy, under MENU.md rule that curated systems go above the developer tail; History and the tail move down and the rail has 13 slots (nav_rail_fit passes at 1280x720 and 1920x1080). verify.space_ledger_fixture() stages the player nation with every Digitisation node, a staffed pad and training centre, 40 astronauts and 5M credits; it reveals no tile data. Gaps against ledgers/space.md: applying a template does not quote its total first; satellite Move has no control; the Assets list does not show per-module rows. A live click in the built app is still owed (the scripted run passes 39 checks).

**Why it matters.** Rail order is a layout call; verify staging calls are listed by date in the standing rules.

- Accept slot 9 and the fixture
- Move Space elsewhere on the rail

> **Recommendation:** Accept; record the staging fixtures (this and near_space_fixture) as a dated verify grant if you want them listed.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/ui/space_ledger.cpp`, `src/ui/nav_pane.cpp`, `docs/ui/MENU.md`, `src/core/verify_api.cpp`*

### NR-1219 — Debris and the battle stall: a standoff after 10 quiet days, settled in SPACE_FLEETS.md by the lane
*novel-work · raised 2026-11-10 · from BL-1598 lane report*

Debris per node grows from every orbital loss (battle, upkeep, wear), wears assets (0.004 a quarter per unit of debris) and damages units daily (0.002 hp per debris), decays by drag in low orbit only (0.08 a quarter), and an idle Tug with a capture arm clears 6 a quarter at its node (no new verb: moving the Tug there is the order). The cascade is emergent (wear reaches 1, the wreck raises the level), with no separate threshold. The battle stall answers NR-1178: a battle with no damage landed for stall_days = 10 ends as a standoff, and that pair does not re-engage at the node until one side could land fire. No doc owned the stall, so the lane wrote it into SPACE_FLEETS.md § Battles as settled design. No UI reads debris yet.

**Why it matters.** A rule written into an authority doc without a ruling.

- Confirm the stall rule
- Change the window or the re-engage condition

> **Recommendation:** Confirm.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/debris.cpp`, `src/world/space_battle.cpp`, `docs/military/SPACE_FLEETS.md`, `docs/economy/SPACE_ASSETS.md`*

### NR-1195 — Blockade and bombardment built with four calls taken on your behalf
*decision taken on your behalf · raised 2026-11-10 · from BL-1599 lane report*

(1) A bombardment strike charges the existing force_used Alarm path; there is no separate missile Alarm code. (2) The orbital defence battery is a new building type, number 15, opened by its own Early Space node; it fires at hostile units in its body's low orbit. (3) Strikes spend no munitions; the cost is the unit's upkeep and its exposure to the battery. (4) A unit the battery kills does not raise debris, unlike a battle loss. Save v89 carries the standing bombard orders; blockade is derived and adds no bytes.

**Why it matters.** Calls (1), (3) and (4) shape how costly orbital war is.

- Accept all four
- Give strikes a munitions cost
- Feed battery kills into debris

> **Recommendation:** Accept for v0.5.0; feeding battery kills into debris is a one-line follow-up if wanted.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_bombard.cpp`, `docs/military/SPACE_FLEETS.md`*

### NR-1196 — Rivals cannot bombard or blockade yet: no AI uses the new verbs
*novel-work · raised 2026-11-10 · from BL-1599 lane report*

The bombard order and the battery are player-and-script only. Rival use belongs to BL-1608 (rival far-space AI), which is open; the 2026-11-10 grant covers it.

**Why it matters.** The spectator check will show rivals never striking until BL-1608 lands.

- Leave it to BL-1608 (rival far-space AI)

> **Recommendation:** Leave it to BL-1608.

> **RESOLVED.** Resolved by BL-1608 (rival far-space AI), whose war pick bombards from low orbit. Ben, 2026-11-10: accepted.

*Files: `src/world/corp_ai.cpp`*

### NR-1197 — Grant reading: rivals building their own Launchpad and Training Centre
*decision taken on your behalf · raised 2026-11-10 · from BL-1615 lane report*

The lane read the 2026-11-10 space grant (which names astronaut training) together with the 2026-10-23 own-economy build grant as covering a rival building its own pad and centre, on its own ground, through the build verb, paid only with twice the capex uncommitted. Never for the player nation. Pads are placed nearest the capital.

**Why it matters.** A grant read as covering a new subject is the pattern AI_OPPONENT.md § 11 asks to be raised.

- Confirm the reading
- Write it into § 11 as its own dated line

> **Recommendation:** Confirm, and add one line to § 11 so the reading is on record.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1198 — Branch ids collide with main: BL-1580..1618 and NR-1181..1183, save v83..v88
*question · raised 2026-11-10 · from main session, merge prep*

This branch minted BL-1580..1615 and NR-1181..1183; main now holds BL ids up to 1618 and NR-1181..1194 (the naval merge), plus world save v83 (BL-1562) and v88 (naval) and envelope v29. New ids on this branch start at BL-1630 and NR-1195. Merging the branch into main needs a renumber pass of ids and save versions.

**Why it matters.** The merge is yours (NR-1162); this is its cost.

- Renumber this branch at the merge
- Renumber main's side

> **Recommendation:** Renumber this branch at the merge; its versions stack on top of main's.

> **RESOLVED.** Ben, 2026-11-10: merge after the launch fix; renumber this branch onto main's ids and save versions then.

*Files: `docs/development/backlog.json`, `src/world/world_save.hpp`*

### NR-1199 — Grant reading: the rival research picker also picks Early Space nodes
*decision taken on your behalf · raised 2026-11-10 · from BL-1613 lane report*

The research grant covers one frontier node at a time over the nation's own tree. Once a rival meets the gate into space, the picker also scores Early Space nodes it can queue alone (quests excluded), by the same rule; a tie keeps the Digitisation node. The lane read the second tree as the same verb on the same queue.

**Why it matters.** A second tree may be a new subject under AI_OPPONENT.md § 11.

- Confirm: same verb, same queue
- Treat it as a new grant and write it into § 11

> **Recommendation:** Confirm, with one dated line in § 11.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/nation_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1200 — Research age tabs: re-clicking the active tab closes the panel
*decision taken on your behalf · raised 2026-11-10 · from BL-1613 lane report*

The research canvas has Digitisation and Early Space tabs. Per the toggle rule, re-clicking the active tab closes the research panel. If the tabs count as a cross-cutting selector (exempt), that press should do nothing instead. The Early Space tree draws as three branch columns, not a ring (the lane's layout call).

**Why it matters.** A small UX call, and a layout you have not seen.

- Keep: toggle closes
- Exempt the tabs

> **Recommendation:** Keep; it matches every other sub-view tab.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/ui/tech_tree_panel.cpp`*

### NR-1201 — Off-world bases: colonists, the base kit and life support are stand-ins no doc defined
*novel-work · raised 2026-11-10 · from BL-1601 lane report*

Colonists are counted in thousands, one Lander passenger berth per thousand; a base needs 2. The base kit is 20 machinery carried as cargo on a landed Lander. Life support is 1 water and 1 food ration per thousand per quarter, scaled by the habitability the tile lacks (oxygen folded into water). An unfed quarter costs max(1, ceil(25%)) of the people; the base is razed at 0. Colonists come from the most populous home centre that keeps at least a thousand. All are dials in offworld_base_params. Founding lays one Track to a dry neighbour so the base can build at all. Save v90.

**Why it matters.** These numbers set how hard a base is to keep alive.

- Accept as first cut
- Retune any of them

> **Recommendation:** Accept for v0.5.0; tune in the v0.6.0 playtest.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/offworld_base.cpp`, `docs/politics/NATIONS.md`*

### NR-1202 — A fed base reads its province at habitability 1 (the building ceiling, labour and the hub source)
*decision taken on your behalf · raised 2026-11-10 · from BL-1601 lane report*

Five home-body assumptions were widened to a base: labour and workforce read the base habitability (1 when fed); the logistics chain anchor and the capital free source fall back to the base capital on that body; and measure_province_sustain, which capped an airless province at one building, reads a fed base province at habitability 1. The last is a design reading, not a bug fix.

**Why it matters.** It decides how much a base can grow.

- Accept: a fed base is habitable ground
- Keep the airless cap and let bases stay small

> **Recommendation:** Accept.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/province.cpp`, `src/world/economy_system.cpp`, `src/world/logistic_points.cpp`*

### NR-1204 — The BL-644 space-programme lumps are retired by data (authored at zero)
*decision taken on your behalf · raised 2026-11-10 · from BL-1630 lane report*

The lumps bought a whole launch lot off any shelf and consumed it with nothing launched; seed 0 1983-2000 bought 80 lumps and starved every launch. The real launch now buys the goods, so components_lump and propellant_lump are 0 in economy.lua and NATIONS.md says so. A staffed pad instead posts a standing bid (standing_lots = 1) on its home market, including the player's pad: a demand on the market, nothing bought or built for you. The state hash moves after 1980; no digest re-pinned.

**Why it matters.** Post-1960 pins will move at the next re-bless.

- Accept
- Limit the standing bid to rivals

> **Recommendation:** Accept.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `scripts/economy.lua`, `src/world/economy_system.cpp`, `docs/politics/NATIONS.md`*

### NR-1206 — Rival units at a moon base are not kept home: a scorer change, raised
*question · raised 2026-11-10 · from BL-1602 lane report*

corp_ai.cpp keeps the capital province's units at home, reading only the home capital. A rival's units at an off-world base would be sent to fronts. Treating a base province as a home to keep is a scorer change to land behaviour. The 2026-11-10 grant names space verbs; it is silent on land units at a base. Also taken by the lane: a cross-body front assignment is refused; the fallback war goal prefers the defender's base on that body; a ceded capital stays on its own body while land remains there (MILITARY.md § Space).

**Why it matters.** A rival base would be stripped of its garrison.

- Grant it: a base province is a home the scorer keeps
- Leave it for BL-1608 (rival far-space AI) to cover

> **Recommendation:** Grant it inside BL-1608; it is one line in the keep-home rule.

> **RESOLVED.** Ben, 2026-11-10: granted; a base province is a home the scorer keeps (the dial is switched on).

*Files: `src/world/corp_ai.cpp`*

### NR-1207 — Space firsts: five calls taken, and the player cannot see a first yet
*decision taken on your behalf · raised 2026-11-10 · from BL-1606 lane report*

(1) Ties go to the lowest nation id; firsts are judged by the day. (2) A flat 400 RP per first (economy.research.space_first_grant_rp), not scaled with the research price. (3) The convoy first counts on delivery to another body's market, not dispatch. (4) Crew in orbit includes crew aboard a station core, so a station core launch can take both firsts. (5) One public history entry per first, tagged with the taker. The player's dispatch shows only war entries, so no surface shows a first yet. Calls 1 and 2 are written into ERAS.md § Firsts. Save v91.

**Why it matters.** The grant size sets how much racing to space pays.

- Accept all
- Scale the grant with the research price
- Count the convoy at dispatch

> **Recommendation:** Accept; tune the 400 in playtest.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/space_firsts.cpp`, `docs/economy/ERAS.md`*

### NR-1208 — Fleet UI: nine calls taken, and seven new verify reads to grant
*decision taken on your behalf · raised 2026-11-10 · from BL-1609 / BL-1614 lane report*

Calls: (1) unit orders are not signal-delayed; (2) orders sit on the Selection card, not a right-click; (3) bombard targets whole provinces, listed where a building can be struck; (4) one fleet mark per (node, owner), a press selects the lowest-id lead, "Whole fleet" moves them all; (5) an asset's transit share is quarters gone plus day/90, a unit's from path days; (6) the card has two columns, destinations cheapest first; (7) the space designer expands rows in place; Recruit has no Space tab; (8) theatre_tabs became a template for four Design tabs; (9) a digest from a world with assets in transit may move (the origin is hashed). The space_command seam gained eight unit verbs (13-20) from a UI item. New verify reads, each reporting what the screen draws (screen positions included): verify.circum_transits, circum_fleets, solar_fleets, circum_fleet_hovered, circum_debris, fleet_card, space_designs; STAGING verify.space_fleet_fixture writes a Frigate design, four units and debris 25 (returns counts and the player id); circum_assets rows gain a storm flag. A solar storm cannot be staged (derived from the seed), so no capture shows the storm mark.

**Why it matters.** The verify reads touch the no-tile-data rule (io-standing-rules § Determinism & data model); each needs your grant like the ten before it.

- Grant the reads as an eleventh scoped exception
- Narrow them

> **Recommendation:** Grant: they report only what the canvas draws.

> **RESOLVED.** Ben, 2026-11-10: granted as a scoped exception (io-standing-rules.md, eleventh).

*Files: `src/core/verify_api.cpp`, `src/world/space_command.hpp`, `.claude/rules/io-standing-rules.md`*

### NR-1209 — Rival far-space AI: five calls taken; rivals design but raise nothing (the NR-1203 wall)
*decision taken on your behalf · raised 2026-11-10 · from BL-1608 lane report*

One far-space verb per rival per quarter, first wanted and legal of: design (best researched item per slot, redesign when a better one is researched), war (bombard from low orbit, move the fleet whole only when every unit there is armed, raise Frigates up to 2 per hostile, max 6), base (embark, load kit, move, found on the most-deposit prospected tile; max 1 base). Calls: (1) a base trip a full Lander cannot make with the 20-unit kit is refused (14.6 dv loaded vs 21.7 empty), so a heavy moon never gets a base; (2) once a rival holds a Hauler design the existing trade code ships its inter-body trade by Hauler, which moves the world from ~2020 (BL-1596's design); (3) Tugs and Cruisers get designs but are never raised; no shipyard or docking used; (4) the pick pays at the fair-price ceiling; (5) the pick's priority order is written only in nation_ai.hpp, not AI_OPPONENT.md. NR-1206 keep-home is wired behind far_space_keep_base_home = 0 (OFF). Spectate seed 0 to 2030: 9 designs held by three rivals by 2030, no unit raised (Teishe at war meets shelf_short for its Frigate), 1 launch all game.

**Why it matters.** The far-space AI exists and is correct in harness, but the world never lets it act: everything waits on NR-1203.

- Accept the calls
- Write the priority order into AI_OPPONENT.md

> **Recommendation:** Accept; rule NR-1203 first, then re-spectate (BL-1611).

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/nation_ai.cpp`, `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1210 — Propellant loop: the Electrolysis Plant keeps refined fuel as an input, against "water and power"
*decision taken on your behalf · raised 2026-11-10 · from BL-1604 lane report*

No new building types: the Ice Extractor is the extraction site on an ice deposit, the Electrolysis Plant the existing propellant_electrolysis route (water x3 + refined fuel x1). ERAS.md's ruling says water and power; the lane kept the recipe and wrote that the fuel half is shipped in or made locally. Also: the Ice Extractor key applies only off the builder's home body; the electrolysis key is read on the tile owner (so the propellant chain stays open to every nation at home); a Fuel depot over a base fills from the base shelf, else home; neither fill path checks blockade.

**Why it matters.** With refined fuel as an input a base still depends on home for half its propellant.

- Keep refined fuel (a base must import)
- Make it water and power only (a base is self-sufficient)

> **Recommendation:** Keep: it gives Haulers a reason to run; rule otherwise if bases should close the loop alone.

> **RESOLVED.** Ben, 2026-11-10: keep refined fuel as an input; a base imports half its propellant.

*Files: `scripts/recipes.lua`, `docs/economy/ERAS.md`*

### NR-1211 — Base and prospect UI: five calls taken, and four new verify reads to grant
*decision taken on your behalf · raised 2026-11-10 · from BL-1610 / BL-1633 lane report*

Calls: (1) the player picks the base site from a list, one row per province with mapped unclaimed land, at its most habitable tile, because a Lander lands at a surface node and no tile is behind it; (2) ground a dispatched probe is scanning keeps showing its deposits, and a fully surveyed body shows everything (DISCOVERY.md leaves a probed body to its probe); (3) the unprospected wash is 30% slate (palette::unprospected), subtle over grey regolith; (4) two deposit reads were left raw: the construction-suitability wash and the extraction candidates on the tile card, which could show bands on an unprospected base province; (5) Embark defaults to every free berth. BL-1633: Assign to front lists only fronts on the units' own body. New verify reads: verify.base_card() (the base orders as drawn, including each site row's label, grid col/row, chosen and prospected flags), verify.prospect_mask() (washed tile count, lens key goods, the title's mapped/prospected/total counts); STAGING verify.base_prospect_fixture() (grants the base_founding key, maps a moon, lands two player Landers with colonists and kit, idles an empty Lander in home low orbit; returns the moon name and three unit ids) and verify.stage_prospect(n) (prospects up to n regions by the real rule; returns the count); fleet_card().presses gains embark/confirm_embark/found_base/confirm_found.

**Why it matters.** The reads touch the no-tile-data rule; base_card returns site tile positions the card already prints. Call (4) is a small leak of deposit information on unprospected ground.

- Grant the reads; fix call (4) as a follow-up
- Narrow base_card to labels only

> **Recommendation:** Grant, since they report what the card draws; route the two raw reads through prospect_view.hpp.

> **RESOLVED.** Ben, 2026-11-10: granted as a scoped exception (io-standing-rules.md, eleventh).

*Files: `src/core/verify_api.cpp`, `src/ui/prospect_view.hpp`, `.claude/rules/io-standing-rules.md`*

### NR-1212 — Novelty: a base-site picker list, and a shared prospect-visibility test
*novel-work · raised 2026-11-10 · from BL-1610 lane report*

The design note expected a Lander "landed on a mapped tile"; a Lander lands at a surface node, so the lane built a site list the note did not anticipate. src/ui/prospect_view.hpp is a new shared piece every deposit-drawing surface now asks. Scope stayed small.

**Why it matters.** Novelty should be chosen, not accreted (standing rules).

- Accept the list as the base-site idiom
- Replace it with a press on the Planetary canvas

> **Recommendation:** Accept for v0.5.0; revisit in the v0.6.0 polish pass if it reads poorly in play.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/ui/circum_units.cpp`, `docs/ui/SELECTION.md`*

### NR-1213 — Garrison chase fix moves the campaign march; two harness re-aims taken
*decision taken on your behalf · raised 2026-11-10 · from BL-1634 / BL-1632 lane reports*

BL-1634 (garrison chase loop): units on a defend order now step last in the daily march, and re-aim at where the day's steps left the hostile stacks (economy_system.cpp run_unit_march; MILITARY.md § Defend province). Chosen over a swap/cross rule because the chase never swaps or crosses tiles. Side effect: a stack entering a province draws its defenders the same day, not the next. Any world where a defender steps beside other units moves, so play-path digests and sweeps may move; none of the harnesses run pins one. BL-1632 (stale tail harnesses): one helper, world_save_tail_bytes_after, replaces the hand sums; a static_assert breaks the build when the save version passes 92 until the new section joins its table. Calls: war_harness RF1 asserted ver == 76 and now asserts ver == world_save_version (as R4j and R9b do); tile_contact T13e and quarterly_return R5 passed only by corrupting the wrong section and are re-aimed at the bytes they name.

**Why it matters.** The march change is a world-mover folded into the pending digest re-pin (NR-1167).

- Accept the step rule
- Prefer a same-tile meeting rule instead

> **Recommendation:** Accept: one sentence, deterministic, reuses the existing targeting.

> **RESOLVED.** Ben, 2026-11-10: accepted with every call taken on your behalf in this stretch ("accept all, tune in playtest").

*Files: `src/world/economy_system.cpp`, `docs/military/MILITARY.md`, `src/world/world_save.cpp`*

### NR-1214 — Research pacing has drifted out of its pin (first research comes sooner and less evenly): re-pin, or treat it as a fold defect
*question · raised 2026-11-10 · from BL-1635 lane report*

nation_tech_harness R0h pins median quarters-to-first-research in [16,24]; R0i pins p10 >= 8. Pooled over the 16 library seeds: 10-15 db77bdde 20/11; 10-23 17/9; 10-24 17/7 (R0i first fails, the nations-own-everything wave); 10-25 15/5 (R0h first fails); 11-01 19/6; 11-03 15/5; HEAD 15/6. The largest single step on a two-seed probe (46/28) is f1d05dfc BL-1402 (fold to ground): 15/15 to 12/12, then small drops at the road-join, site-days and port-links commits. The seed re-curation is not the cause. Not re-pinned. Also from the same lane: well_gate shields its fixture from the rival dial with ai_cooldown = 8 (seating the player conflicts with the harness's seat move); railway R7/D now compares against a twin world with the track erased, since a nation may briefly run a negative treasury (BL-1482).

**Why it matters.** Research is reached faster and more unevenly than the pacing band intends; either the band or the fold is wrong.

- Re-pin the band to the post-fold reading (median 15, p10 6)
- Treat it as a fold defect and file the work

> **Recommendation:** Your call: the drift is the cost of nations owning their ground, and it is not obviously wrong.

> **RESOLVED.** Ben, 2026-11-10: re-pin the pacing band to the post-fold reading.

*Files: `tools/verify/nation_tech_harness.cpp`, `src/world/state_industry.cpp`*

### NR-1225 — Search placement-only: re-pin the shipped digests; rounds = 2 keeps 61% of the gain
*decision taken on your behalf · raised 2026-11-13 · from BL-1646 (search placement only) lane and cold review*

The search now walks placement alone over 2 rounds (1 seed + 2 evaluations), term 5 kept. Every row of player_seed_sweep k_shipped_digest_pins moves (D_search, D_land, D_settle, D_seat, 16 of 16): the path, the evaluation count and the winners change. Rounds = 2 was picked as the smallest count keeping >= 60% of the 6-round composite gain pooled over the 16 curated seeds (61.2%; k=1 53%, k=3 72%). world_determinism is unmoved (generation never calls the search).

**Why it matters.** The digest gate fails 16/16 until re-pinned, and the pin rule needs your go. Two rounds is a cost-for-quality trade inside the 60 s world budget.

- Re-pin the digests at the merged tree (after BL-1645 lands)
- Hold the re-pin for the v0.6.0 re-bless
- Take rounds = 3 (72% of the gain, about 3 s more on seed 0 with the fast field: 3.0-3.2 s an evaluation)

> **Recommendation:** Re-pin once BL-1645 (world under 60 s) lands, at one re-bless for both; keep rounds = 2.

> **RESOLVED.** Ben, 2026-11-13: option C. Rounds = 3 (72% of the six-round gain); slowest curated world 35.1 s against the 60 s budget. Digests re-pinned the same day after BL-1645 landed; the shape summary is in the pin comment (player_seed_sweep.cpp).

*Files: `src/world/finish_campaign_world.cpp`, `tools/verify/player_seed_sweep.cpp`*

### NR-1232 — Live grade shader: a draw-time grade needs a per-pixel land weight the chunks no longer hold
*question · raised 2026-11-14 · from BL-1659 (live grade shader), sprint 68*

The baked grade lifts land and leaves water, so a draw-time grade must know, per pixel, how much of it is land. The opaque master chunks are held as RGB since BL-1311 (master chunk RAM), so alpha cannot carry that weight. The baked grade also runs before the unsharp pass and the shadows; a draw-time grade after them is close, not exact.

**Why it matters.** Without a land weight the live grade lifts the sea too. Each way of carrying the weight costs ground memory that BL-1311 just won back.

- A) Hold opaque chunks as RGBA again: +33% master memory, exact weight
- B) A half-resolution one-byte land mask per chunk, sampled with filtering: about +8% of master memory, one extra texture bind, a softer shore in the grade
- C) Keep the grade baked; the live lever stays a re-bake, and the item closes unbuilt

> **Recommendation:** B. It keeps most of BL-1311's saving (a full-resolution byte would cost the same as RGBA), and the mask is reusable (shore fade, water glint). Accept that the grade then sits after unsharp, a visible but small change, with one re-bless.

> **RESOLVED.** Ben, 2026-11-15: try D (a per-tile land table, no stored weight), fall back to B (a half-resolution land mask) if the hex-side shore shows. D built: RENDERING.md § Art direction and palette, 'The lift at draw time'. Only the land lift moved to draw time; the near-future grade stays baked.

*Files: `src/ui/body_surface_canvas.cpp`, `docs/ui/RENDERING.md`*

### NR-1233 — Compressed ground textures: the GPU path can draw them, but measuring needs a vendored encoder
*question · raised 2026-11-14 · from BL-1662 (compressed ground textures) spike, sprint 68*

SDL 3.4's GPU renderer wraps an external SDL_GPUTexture (SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER), so a BC1 or BC7 chunk can be drawn on the GPU path. The software renderer (every --verify capture) cannot, so captures would keep the RGB chunk. The open cost is encode time per 512 px chunk at bake, which needs an encoder in the tree.

**Why it matters.** BC1 is 6:1 against RGB (BC7 3:1), the largest memory lever left for the ground. It adds a third-party dependency and a second chunk format beside the capture path.

- A) Vendor a single-file BC1 encoder (stb_dxt, public domain) and measure encode ms per chunk
- B) Vendor a BC7 encoder (bc7enc, MIT) for quality, slower to encode
- C) Defer: close the item unbuilt until ground memory binds again

> **Recommendation:** A for the measurement only; decide the format from the numbers.

> **RESOLVED.** Ben, 2026-11-16: option A. Vendor stb_dxt and measure BC1 encode time per 512 px chunk; decide the format from the numbers.

*Files: `src/core/gpu_effects.cpp`, `docs/ui/RENDERING.md`*

### NR-1236 — The flat ground stays on the software path: --verify captures still draw the squashed 2D map
*question · raised 2026-11-16 · from BL-1671 (flat ground retired), sprint 68*

On the GPU renderer the canvas now draws only the 3D ground: the squash is off, marks are draped, markers stand upright and clicks ray-pick. The software renderer (every --verify capture, and any machine without a GPU device) cannot run the 3D pass, so it still draws the flat, squashed map. Retiring that path too means moving --verify onto the GPU renderer, which moves every canvas golden and capture at once.

**Why it matters.** Until it moves, a green visual run proves the 2D map, not the 3D one the player sees. Moving it is a bulk re-bless, which the golden policy reserves for you.

- Keep the software path as the --verify map for now; check the 3D canvas by live click
- Move --verify to the GPU renderer and re-bless the canvas captures once
- Delete the 2D path and refuse to run the canvas without a GPU device

> **Recommendation:** Keep it for now, then take the one re-bless when the 3D defaults settle.

> **RESOLVED.** Ben, 2026-11-17 ("Let's work on BL-1671"): options B and C. --verify runs the GPU renderer and bakes the 3D ground; the flat ground draw, the squash camera and the fixed-angle ground shader are deleted; a renderer with no GPU device draws no ground and says so. The two ground goldens were re-blessed once on the GPU renderer.

*Files: `src/ui/body_surface_canvas.cpp`, `src/core/ground_slice_3d.cpp`, `docs/ui/RENDERING.md`*

### NR-1237 — Compressed ground textures: BC1 measures cheap and close to lossless - build the GPU path, or close the spike?
*question · raised 2026-11-16 · from BL-1662 (compressed ground textures) spike, sprint 68*

The spike measured BC1 with stb_dxt on 18 chunks of 512 px: a median 3.32 ms a chunk on one core, PSNR 41.1 dB median (38.8 worst); by eye the loss is the finest grain noise. A 2.9 GB chain would hold about 0.5 GB. The 3D ground draws only on the GPU renderer, which can take a BC1 texture; the software path and every --verify capture would keep RGB.

**Why it matters.** It is the largest memory lever left for the ground: a finer master, or many more resident chunks, in today's budget. The cost is a second chunk format beside the capture path, and a lossy one.

- A) Build it: BC1 chunks on the GPU renderer, RGB kept for software and captures
- B) Close the spike unbuilt; reopen when ground memory binds again
- C) Measure BC7 first (bc7enc), for quality, before deciding

> **Recommendation:** B for now: nothing binds on memory today, and the 3D ground has moved where the budget goes. The numbers stay in the item for when it does.

> **RESOLVED.** Ben, 2026-11-17: option B. Close the spike unbuilt; the BC1 measurements stay on BL-1662 (compressed ground textures) for when ground memory binds again.

*Files: `src/core/ground_slice_3d.cpp`, `docs/ui/RENDERING.md`*

### NR-1268 — Building price rule: which lever brings a 200-credit mine to ~11 a month
*question · raised 2026-11-25 · from BL-1751 (building price rule)*

PRODUCTION.md § What a building costs and earns asks a 200-credit mine to net ~11/month at base prices (twice its cost in 3 years). An iron mine nets ~31/month today. Options: (A) rescale the currency, every price, wage and credit figure about /2.8, goods volumes unchanged, touches the most figures and every credit-denominated gate; (B) keep prices, raise maintenance and wages until each building nets its band, more money leaves the economy; (C) keep prices, cut output rates, the world gets scarcer. Recommended A. Either way each product building needs its own cost and net figure: advanced and military recipes earn 5-10x their band today.

> **RESOLVED.** Ben, 2026-11-25: rescale the currency.

### NR-1269 — Heavy works: near break-even with a large goods surplus, or more output so they profit
*question · raised 2026-11-25 · from BL-1751 (building price rule)*

Ben, 2026-11-25: "heavy works provide a larger surplus of goods, since we will have to buy them directly, making these unprofitable buildings for the most part". Written into PRODUCTION.md as: rated for a large goods surplus for their cost, not for the rule return; most read unprofitable at base prices. Reading to confirm: (a) near break-even, high output per credit; or (b) raise output so they turn a profit. Today they net 250-950/month on a 6,132 capex, far above any band.

> **RESOLVED.** Ben, 2026-11-25: more output so they turn a profit.

### NR-1272 — A fresh joiner routs a starved defender in one day: the rout term's cliff, not the flank
*question · raised 2026-11-27 · from combat and battle viewer design session (BL-1753 (battle join and flank))*

You saw flanked battles end almost at once. The flank is a x1.3 multiplier on readiness damage only, as you meant it. The collapse comes from elsewhere. Traced on seed 22: one rifle unit against one, 48 days, both sides' carried stocks drained to about 14% (supply 124 and 146 permille), dug in, the defender losing about 1 readiness a day. On day 49 a second rifle unit joined from another edge with its stocks at 959. Its hits are about 8x either starved unit's, so attacker raw hits went 2,092 to 18,536 against 2,445. That 7.6:1 is past the rout line (3:1) and the cube hits the cap (x12). Entrenchment also ends. The defender's day damage went from 65 to 23,677 milli-hits, about 360x: readiness 989 to 391 in one day, 0 the next. The flank's own part is x1.3 of that.

**Why it matters.** Two things combine: (1) carried stocks drain to a seventh over a long fight even for a defender on its own ground in this world, so any fresh unit dwarfs a worn one; (2) the rout term jumps from x1 to x12 in one step when one joiner flips the ratio. Together a single reinforcement ends a 48-day fight in two days.

> **Recommendation:** (c) first, then decide (a) or (b). The starved stocks are the bigger lever, and I have not checked whether they are right for this tile.

> **RESOLVED.** Ben, 2026-11-27: 'Let's remove this. Battles with more attackers than defenders should be quicker just because there are more attackers.' The rout term is retired (BL-1755 (no rout term)); the length targets hold without it (parity 51, 2:1 35, 3:1 17 days). The supply drain question (option c) stays open as an observation, not filed.

*Files: `src/world/campaign_battle.cpp`, `src/world/battle_system.cpp`, `docs/military/MILITARY.md`*

### NR-1273 — Free break-off makes the priced Withdraw command redundant
*question · raised 2026-11-27 · from combat and battle viewer design session (BL-1768 (battle break-off))*

Under your ruling a unit leaves a battle by marching away, free, and a side whose last unit has gone concludes as withdrawn at no price. The Withdraw command (withdraw_from_battle) still charges the three-term price in men. A player can now march every unit of a side away and get the same ending for nothing, so the priced command is never the better choice.

**Why it matters.** The pursuit term was the brake on a losing side escaping. Free break-off removes it, so the priced command is now never the better choice.

- (a) Retire Withdraw and its price.
- (b) Keep Withdraw as a one-press whole-side break-off, made free to match.
- (c) Put a price on the march-away (your answer was free).

> **Recommendation:** (b): one press for a whole side is still useful, and it keeps one rule for leaving.

> **RESOLVED.** Ben, 2026-11-27: (a) - 'Retire withdraw'. Done as BL-1769 (withdraw retired). The verb keeps its wire number and is refused. Consequence raised as NR-1274: a unit in the surf now has no way to abort a landing.

*Files: `src/world/battle_system.cpp`, `src/world/corp_command.cpp`, `docs/military/MILITARY.md`*

### NR-1274 — With Withdraw retired, a landing in the surf cannot be called off
*question · raised 2026-11-27 · from combat and battle viewer design session (BL-1769 (withdraw retired))*

A unit in the surf of a contested landing takes no march, so it cannot break off. Withdraw was its one way back aboard before it breaks. Now it fights on until it is beaten, or its transport sails and leaves it.

**Why it matters.** A player who sees a landing going badly has no lever but losing the men or the unit.

- (a) Leave it: a landing is a commitment.
- (b) Let a surf unit's march back aboard count as breaking off, free.
- (c) Let the transport's own order recall its units in the surf.

> **Recommendation:** (b): it keeps one rule for leaving - march away, free.

> **RESOLVED.** Ben, 2026-11-27: (b) - 'March back aboard'. Done as BL-1770 (surf back aboard): a right-click on the units' own water.

*Files: `src/world/corp_command.cpp`, `src/world/battle_system.cpp`, `docs/military/MILITARY.md`*

### NR-1280 — Labour in people: the 5% share, and three digests moved
*decision taken on your behalf · raised 2026-11-25 · from BL-1777 (labour in people), from the centre promotion playtest*

(1) A twentieth of a centre's people work (k_labour_share 0.05; a labour unit is 1,000 workers). Measured on the verify world: 107,820k people against 5,502 scale-table units, 0.051 units per thousand, so the share keeps the world's labour total. Towns gain labour per head relative to the old table (10 units at ~200k becomes ~10), Outposts and Cities shift with their actual headcount. (2) The digest check after it: 13 of 16 seeds identical; seeds 2, 17 and 31 move D_settle and D_seat. Not re-pinned.

**Why it matters.** Labour now rises with growth inside a tier, so a growing Town staffs more before it is promoted; the share is the one dial.

- Accept 5% and re-pin the three seeds
- Pick another share (the total labour moves with it)

> **Recommendation:** Accept and re-pin.

> **RESOLVED.** Ben, 2026-11-25: "Yes, re-pin". The 5% share stands; seeds 2, 17 and 31 re-pinned, 16/16 pass.

*Files: `src/world/economy_system.hpp`, `tools/verify/player_seed_sweep.cpp`*

### NR-1281 — Station selection element: which layout?
*question · raised 2026-12-02 · from BL-1792 (space playtest, 2026-12-02)*

BL-1792 (station selection element). Proposals A/B/C are in the closing message of the 2026-12-02 session and the sprint 70 notes. Templates top left, grid below and the module list right are Ben's; the open choices are the element's height, whether the grid draws to scale, and where crew, power and life support read.

**Why it matters.** Gates a sprint 70 item: the work waits on this call.

> **RESOLVED.** Ben, 2026-12-02: A - band height, three columns (templates over grid / budgets / module list). Written into SELECTION.md § The station element.

### NR-1282 — Fleet selection element: which proposal?
*question · raised 2026-12-02 · from BL-1794 (space playtest, 2026-12-02)*

BL-1794 (fleet selection element), modelled on the land army element. Proposals A/B/C are in the closing message of the 2026-12-02 session.

**Why it matters.** Gates a sprint 70 item: the work waits on this call.

> **RESOLVED.** Ben, 2026-12-02: B - the army group frame with an orders column. Written into SELECTION.md § The space-unit element.

### NR-1283 — How is a moon partitioned as bases appear?
*question · raised 2026-12-02 · from BL-1797 (space playtest, 2026-12-02)*

BL-1797 (moon base siting). Options: (A) the moon is pre-partitioned into provinces at generation like any body, and a base claims the province it stands in; (B) a base claims a radius of tiles that grows with the base, provinces drawn only around bases; (C) the first base claims the province, later bases of other nations claim others, unclaimed provinces stay neutral and prospectable.

**Why it matters.** Gates a sprint 70 item: the work waits on this call.

> **RESOLVED.** Ben, 2026-12-02: C - the first base claims its province, the rest stay neutral and prospectable. Written into NATIONS.md § Off-world bases.

### NR-1284 — Signal delay: keep, cut or retire?
*question · raised 2026-12-02 · from BL-1801 (space playtest, 2026-12-02)*

BL-1801 (signal delay call). SPACE_ASSETS.md § Signal delay: an order to an asset outside comms coverage (home orbits, a Comms satellite's body, a relay's node and neighbours) waits one month, and research, observation and survey data earned out of coverage wait for a signal. Ben, 2026-12-02: 'I don't think we should have distant assets lag.' Options: (A) retire it whole, Comms satellites and the relay keep another job (B) keep only the data half: orders are instant, data waits for coverage (C) keep it.

**Why it matters.** Gates a sprint 70 item: the work waits on this call.

> **RESOLVED.** Ben, 2026-12-02: retire it whole. SPACE_ASSETS.md § Comms coverage keeps coverage as reach only (Observatory mapping, the Comms fog lift); no order or data waits.

### NR-1285 — The station element puts levers on the Selection centre
*question · raised 2026-12-02 · from BL-1792 (station selection element), space playtest 2026-12-02*

SELECTION.md § The centre presents; it does not operate (Ben, 2026-08-29) keeps levers off the Selection centre. Ben 2026-12-02 moved station management (templates, grid, module list) into the Selection element, which is all levers. The docs now say the older ruling gives way for the station element, newest-dated winning. Confirm, or say where the levers should sit (e.g. a fold-out from the element).

**Why it matters.** Sets whether the 08-29 rule is narrowed for stations only or retired; BL-1794 (fleet selection element) will ask the same question.

> **RESOLVED.** Ben, 2026-12-02: retire the rule. SELECTION.md § The centre may operate.

### NR-1286 — The ring-2 Frigate cannot reach the home moon: inflate the chemical drive, or cheapen the orbital paths?
*question · raised 2026-12-02 · from BL-1789 (space reach budget), census tools/verify/space_reach_census.cpp over the 16 library seeds*

Shipped: home low orbit to moon low orbit costs 8.37-9.88; the ring-2 Frigate holds 5.71, so 0/16 seeds (ring-2 Hauler also 0/16). Ring-3 kit (nuclear thermal) reaches 16/16. (A) drive.chemical exhaust 10 -> 18: Frigate 16/16, smallest blast radius, but the nuclear drive lead falls from 2x to 1.1x and its ring-3 node is nearly worthless (raise nuclear to 36 to keep 2x). (B) orbital_graph low_high_fraction 0.40 -> 0.20 and high_lagrange_fraction 0.25 -> 0.15: Frigate 16/16 and the ring-4 Lander gets home empty 16/16; brings the moon transfer to ~0.40 of a climb (real-world ~0.43, shipped 0.71); every non-climb path gets cheaper (satellite launches to high orbit, convoys, rival AI), digests likely move. Census lane leans B. Also: no laden Lander and no laden ring-2 Hauler gets home without a refuel - intended?

**Why it matters.** Until this is ruled, a Frigate is an Earth-orbit ship only for a whole ring of the tree.

> **RESOLVED.** Ben, 2026-12-02: A - drive.chemical exhaust 10 -> 18. The nuclear drive stays at its figure.

### NR-1287 — Partition C runs at a body's first prospect, not at its first base
*decision · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1798 (prospecting rework) made the province the prospecting unit, so a body must have provinces before anyone can prospect it. The lane partitions a body at its first prospect, and NATIONS.md § Off-world bases now says so. The first base still claims only its own province; the rest stay neutral.

**Why it matters.** Your ruling said 'the first base claims its province'. The claim rule is unchanged; only when the partition is drawn moved earlier. Overturn if you wanted no provinces drawn before a base lands.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1288 — Space assets orbit at 8 / 20 / 40 days a turn
*decision · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1795 (space assets orbit): a low orbit turns once in 8 days, a high orbit in 20, an L-point halo (26 px round the diamond) in 40; each node starts at its own fixed angle. At 1x speed a low orbit turns in about 48 s.

**Why it matters.** Picked by the lane, not ruled. Easy to retune in circum_nodes.cpp if it reads too fast or too slow in the click-through.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1289 — Every space lens draws an on-canvas caption counting what it drew
*novel-work · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1796 (space lenses rework) added a caption at the canvas's left edge for every space lens: what it drew, or that there is nothing. A press always changes the canvas, even with no data. Written into LENSES.md § The space rungs' answers.

**Why it matters.** A new on-canvas element that no doc owned before. It answers your 'I can't see any change' directly, but it is chrome the Planetary lenses do not have.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1290 — Space upkeep booking added a saved field and a save section (space_unbooked, v107)
*novel-work · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1802 (space upkeep booked) books four space charges into upkeep_unbooked and also into a new nation field space_unbooked, saved as a v107 section, so the overview's Space segment is exact. The hover's split by class is derived from live state, so a ship lost mid-month shows its paid upkeep under 'Rations and depot propellant' (the total stays exact).

**Why it matters.** Scope grew from 'book three charges' to a persistent field. Keep it, or drop the field and show the Space segment as asset upkeep only.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1291 — A space fleet has no Merge or Split off
*decision · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1794 (fleet selection element): a space fleet is one owner's units at one node, never stored, so there is nothing to merge or split. Moving the ticked ships splits them off. SELECTION.md § The space-unit element now says so; the ruled layout had listed Merge and Split off in the header.

**Why it matters.** Departs from the army frame you picked. Raise it if you want stored space fleets.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1292 — The rival AI founds an off-world base only on a fully prospected province
*decision · raised 2026-12-02 · from sprint 70 lanes, 2026-12-02*

BL-1798 (prospecting rework) applied 'bases only on surveyed ground' to rival nations too (nation_ai.cpp's site filter). Rival bases therefore land later than before.

**Why it matters.** The same rule for everyone is the default, but it slows the rivals' space expansion; overturn to let rivals skip it.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1293 — Expansive is 20 bodies and +64k tiles, not the estimated ~18 and +110k
*decision · raised 2026-12-03 · from sprint 70, BL-1822 (solar system size) lane, 2026-12-03*

The size caps (outer rock <= half home, giant moon <= a third) give Standard 12 bodies / +31k tiles and Expansive 20 / 16 landable / +64k. PLANETOLOGY.md's table now states the measured figures. Gen time at seed 0 (machine loaded): Compact ~14.6 s, Standard ~15.4 s, Expansive ~16.0 s.

**Why it matters.** If you want Expansive to feel bigger, the lever is the caps (larger moons) rather than more bodies; costs bake and generation time.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1294 — Code-built worlds default to Compact; only the New Game menu defaults to Standard
*decision · raised 2026-12-03 · from sprint 70, BL-1822 (solar system size) lane, 2026-12-03*

world_params::body_count became system_size (same save slot, 0/1/2; other values refused). Harnesses and goldens build Compact; scripts that press New Game build Standard.

**Why it matters.** Keeps every digest and golden stable; overturn if harnesses should exercise Standard by default.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1295 — Off-world provinces: seed spacing 5, target 22, cap 44 on every non-home body
*decision · raised 2026-12-03 · from sprint 70, BL-1822 (solar system size) lane, 2026-12-03*

BL-1821 (off-world province size): measured off-world mean 26.5 vs home 27.0 (6 seeds 26.4 vs 25.6). The moon goes from 443 to 148 provinces. province_partition_harness rows P5a, P5a2, D1, D1a rewritten from the old small-province band. Old saves keep their own partition; prospected ids not in a loaded partition are dropped, not remapped.

**Why it matters.** A contract change on a harness: rows asserted the old band.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1296 — Gas and ice giants: two body types with no grid, and a system_composition module
*novel-work · raised 2026-12-03 · from sprint 70, BL-1822 (solar system size) lane, 2026-12-03*

Giants run no planetology chain, roll only orbit and mass (gas 60-320, ice 12-18 Earth masses), carry 24 low-orbit and 4 high-orbit slots, have no surface node (launch, move and descend refuse: 'has no surface: a giant is orbit-only'). No doc owned a gridless body before; PLANETOLOGY.md § The system's size and SPACE_ASSETS.md now do.

**Why it matters.** New scope: giants are orbit-only places; anything later that wants giant mining (atmospheric skimming) is new design.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1297 — Any working pad can launch: the launch path takes a launch body
*novel-work · raised 2026-12-03 · from sprint 70 lanes, 2026-12-03*

BL-1807 (pad boost selector) reached past the UI: launch, station launch and station founding take from_body; a moon pad's launch to its parent counts as the moon tier. Station module and upgrade launches stay on the home pad. The selector draws only with 2+ working pads.

**Why it matters.** Moon-pad launch rules were not designed before; a Lander's greyed Embark still says 'no staffed Launchpad of yours on your home body' - should it name the pad's body?

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1298 — Space designs carry a name and an Obsolete mark (save v109)
*novel-work · raised 2026-12-03 · from sprint 70 lanes, 2026-12-03*

BL-1819 (space designer tidy): names up to 32 bytes; Obsolete only hides the design from the player's Recruit list (land idiom), no AI change. New verb gameplay.space_set_design_obsolete; trailing save section space_design_labels at v109, v108 loads. 'Second header' read as the hull picker, 'second row' as the figures line (now in the row's hover).

**Why it matters.** Overturn if you meant a different header or row.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1299 — Right-clicking a body sends ships to its low orbit, or its surface when all are Landers
*decision · raised 2026-12-03 · from sprint 70 lanes, 2026-12-03*

BL-1813 (right-click move): same budget check as Confirm move, sent with no preview; right-clicking a fleet or asset mark issues nothing; a refusal shows as a tooltip.

**Why it matters.** A preview or a confirm step would be safer; this is the faster read.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1300 — Reach and Supply-routes lenses sit on no strip after the space roster change
*question · raised 2026-12-03 · from sprint 70, BL-1808 (space lens roster) lane, 2026-12-03*

The space strips now carry Supply routes (the convoy lens, now also drawing the standing lanes) and Survey. Reach and the old Supply-routes lens are reachable only by the L / Shift+L cycle, breaking LENSES.md's rule that every lens has a strip glyph. Solar trade corridors now draw only under Supply routes. Opening the Market ledger on a space rung still arms Market, which draws nothing there.

**Why it matters.** Retire Reach and Supply-routes, or put them on the Planetary strip?

> **RESOLVED.** Ben, 2026-12-03: retire them. Reach and Supply-routes leave the roster and the keyboard cycle (LENSES.md § Reach and Supply-routes lenses — retired); the work is a backlog item.

### NR-1301 — Should rival roads claim neutral ground too?
*question · raised 2026-12-03 · from sprint 70, rules lane (BL-1816/1817/1820), 2026-12-03*

BL-1816 (neutral road claim): a new crossing onto neutral ground claims the tile for the PLAYER only. The rival road scorer (corp_ai.cpp ~6280) can already lay a crossing into an unowned site tile; making the claim universal would let rivals take territory by road, which is a new AI widening (AI_OPPONENT.md § 11). LOGISTICS.md and NATIONS.md state the rule as universal, so code and docs disagree until you rule.

**Why it matters.** Grant it (rivals claim, and decide whether they should aim roads at neutral ground), or keep it player-only and the docs change.

> **RESOLVED.** Ben, 2026-12-03: grant it. Rival roads claim neutral ground under the same rule (AI_OPPONENT.md § 11; LOGISTICS.md); the work is a backlog item.

### NR-1302 — Survey satellites add prospecting rate only while a prospector is on the body
*decision · raised 2026-12-03 · from sprint 70, rules lane (BL-1816/1817/1820), 2026-12-03*

BL-1820 (prospecting pace): satellites are a bonus to a body's rate, not prospectors of their own; with no rover or Lander the rate is 0. The draw is seeded by world, nation, body, month and count.

**Why it matters.** Overturn if a satellite alone should prospect.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1303 — The base limit is raised by three ring-4 Early Space nodes
*decision · raised 2026-12-03 · from sprint 70, rules lane (BL-1816/1817/1820), 2026-12-03*

BL-1817 (base limit by tech): limit 2 + 1 each for ES-PR-IP-Q Refuelled Off-World, ES-NE-IC-M Transfer Network, ES-ST-SF-B Orbital Defence Battery (max 5). A captured base counts for its captor. The rival AI's own far_space_bases_max = 1 is unchanged, so the limit never binds rivals at default settings.

**Why it matters.** The node picks are mine; Landers' node was avoided since every base needs it.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1304 — The 25% brightness floor draws an unprospected body at about 17-37 grey
*decision · raised 2026-12-03 · from sprint 70, the 3D lane (BL-1809/1810/1814), 2026-12-03*

BL-1809 (space views depth): brightness = 0.25 + 0.75 x prospected share, home world 1.0. On the near-black space background an unprospected moon reads close to invisible. The star and the gas/ice giants draw at full brightness (nothing to prospect).

**Why it matters.** Your rule, followed exactly; it may want a higher floor once seen live.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1305 — Standing-rules grant for the 3D lane's verify reads
*question · raised 2026-12-03 · from sprint 70, the 3D lane (BL-1809/1810/1814), 2026-12-03*

New reads verify.space_view, verify.station_model and the foot_x/foot_y/head_x/head_y fields on space marks, plus STAGING calls verify.set_space_zoom and verify.select_station. All report only what the surface draws (screen positions, tilt, brightness, face counts), the eleventh grant's pattern. Not yet named in io-standing-rules.md.

**Why it matters.** Any verify read is a widening of the no-tile-data rule's family; a grant is yours to give, not assumed.

> **RESOLVED.** Ben, 2026-12-03: grant these rules. Written as the thirteenth scoped exception in io-standing-rules.md.

### NR-1306 — CPU-shaded globes and a painter-sorted station model
*novel-work · raised 2026-12-03 · from sprint 70, the 3D lane (BL-1809/1810/1814), 2026-12-03*

The 3D is built on the CPU, not the GPU path: space_camera (projection arithmetic), space_globe (a shaded texture per body and size, cap 256 px, released after 120 unused frames), station_model (flat faces painted far to near). Captures under --verify therefore show what play shows. Written into RENDERING.md § The space rungs in 3D and SELECTION.md.

**Why it matters.** Two new rendering patterns with no prior owner.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1307 — The 3D lane's calibrations: tilt, pole lean, body growth, turning, engine bed
*decision · raised 2026-12-03 · from sprint 70, the 3D lane (BL-1809/1810/1814), 2026-12-03*

Tilt 0 deg at zoom 0.35 to 50 deg at zoom 2.8 (smoothstep, 35 deg FOV; Solar reaches 50 at zoom 4); the minimap looks straight down. The globe's pole leans 22 deg toward the eye at any tilt. Circumplanetary bodies grow with sqrt(zoom) up to 2.5x (not asked for). Globes turn once a game day from the sim date; the station model turns once a minute of app time. On Solar the prospect brightness replaces the activity fog's shadow wash (badge and label dimming stay). Engine bed: own ships only, full at 0.6, silent at 1.6 canvas short edges, gain 0.35; ships no longer play launch/arrival cues on the space rungs (Planetary keeps them; satellite and station launches keep theirs). The rival station model draws plain outlined blocks.

**Why it matters.** Each is a feel call made on your behalf; all are values in scripts/sounds.lua or space_camera.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1308 — Confirm found base moved above the site list
*decision · raised 2026-12-03 · from sprint 70, the 3D lane (BL-1809/1810/1814), 2026-12-03*

With the moon at 148 provinces fully prospected by the fixture, the Lander card's site list pushed Confirm below the card's visible height (base_prospect_ui failed 2 rows: the press landed off the card). Confirm now draws above 'Prospected provinces to found on:' once a site is chosen.

**Why it matters.** A layout move on a surface you have clicked before; overturn if you want it back under the list with a shorter list.

> **RESOLVED.** Ben, 2026-12-03: the calls in the review queue look good - stands as taken.

### NR-1316 — Rivals lay no roads: the road scorer never sees ground a road would open
*question · raised 2026-12-04 · from BL-1837 (rival roads investigate), 2026-12-04; harness tools/verify/rival_road_census on branch worktree-agent-ab511df5050c0554f*

Six seeds, 60 months: 0 rival road lays, 0 road candidates in ~222,600 site visits. Cause 1: the site ranking drops every tile without a road (corp_ai.cpp:1379, since a building there is refused), and the road block only looks through that list (:6186), so its neighbour-crossing branch is dead. Cause 2: the road block keeps a site only when the REACH budget is what refuses it (:6192), but the live refusal for a remote deposit is 'no road reaches this tile' (placement_rules.cpp:796). Also latent: place_road has no family in family_of (falls to dials, can be capped) and its spend omits the steel place_road charges. 1,575-4,553 unroaded own deposit tiles per seed are one legal crossing from the nation's network. No rival tile on any seed borders neutral land, so the BL-1832 claim cannot fire on the home body at all (answers NR-1309's '0 claims').

**Why it matters.** Fix option A - give the road block the unroaded own deposits, keep a site whose only refusal is needs-road or reach, give place_road the build family (or its own, one per evaluation) and price its steel - fits the existing section 11 roads grant (BL-599) and moves the world: every hash, golden and fingerprint. Option D leaves rivals expanding only where generation laid roads. Your call.

> **RESOLVED.** Ben, 2026-12-04: build fix A, and measure the moon too.

### NR-1319 — The road-lay cache repair also repairs the market catchment
*novel-work · raised 2026-12-05 · from Road-lay cache repair lane (Ben, 2026-12-05: measure, then update the caches in place), 2026-12-05*

Profiling showed the market catchment rebuild (market_clearing.cpp attraction_field) was the largest single cost after a road lay: 61.6 s of seed 0's 60 months, more than any logistics cache. The lane widened its scope to repair it in place too (MARKETS.md territory). It keeps each centre's cost array, about 180 KB per centre on bodies with two or more markets: several MB per body, copied with world copies. The world does not move: a from-scratch check at every lay finds 0 mismatches on seeds 0 and 46.

**Why it matters.** A change outside the brief's list, in the markets layer, with a memory cost.

- Keep it
- Drop the catchment half and keep only the logistics repairs (slower)

> **Recommendation:** Keep it.

> **RESOLVED.** Ben, 2026-12-06: keep it - the catchment repair and its memory cost (about 10-60 MB per body) are acceptable.

*Files: `src/world/market_clearing.cpp`, `src/world/components.hpp`*

### NR-1320 — LP seeding coverage: the M check now reads the seeding on its own world, and names every dark consumer's step
*decision taken on your behalf · raised 2026-12-06 · from Sprint 75, BL-1636 (LP seeding coverage gap), 2026-12-06*

lp_pool_harness M failed on seed 0: 3 consumers were dark at the gate. Seeding is not the cause. It reaches every consumer (0 dark when it ends, 0 counted unconnectable). Two ruled steps after it take the sources away. The kit's logistics cap leaves 2 dark on a major, and its own report says 2 buildings lose cover. The opening cut, stacked hubs and rail prune leave 1 dark on a minor that lost 4 buildings to the cut. I restated M in two parts. (1) Every consumer is reached when the seeding ends, read on that world. (2) Every consumer dark at the gate is attributed to the ruled step that took its source, and none to the seeding. The kit-cap count must not exceed what the kit itself reports. The finish pipeline and its harness mirror now record which consumers are dark after each step and print one line, '[lp] dark at the gate'.

**Why it matters.** The check used to fail on darkness that two of your rulings cause on purpose: the kit cap ('cover never re-added', 2026-11-03) and the opening cut (2026-10-29). Reading it as a seeding defect would have pushed toward re-seeding after the cut, which overturns both.

- Keep the restated M: seeding complete, dark consumers named against the cap and the cut
- Re-seed after the cut so nothing is dark at the gate (overturns 'cover never re-added')

> **Recommendation:** Keep the restated M. The distributed economy's cost model retires the capacity pool anyway, so this check is short-lived.

> **RESOLVED.** Ben, 2026-12-06: keep the restated M.

*Files: `src/world/logistic_points.cpp`, `src/world/logistic_points.hpp`, `src/world/finish_campaign_world.cpp`, `tools/verify/harness_params.hpp`, `tools/verify/lp_pool_harness.cpp`*

### NR-1321 — Labour per province: four edge cases settled while building it
*decision taken on your behalf · raised 2026-12-06 · from Sprint 75, BL-1745 (labour per province), 2026-12-06*

Measured first, as you asked. Across the 16 library seeds, 0 of 8,975 generated buildings stand in a province with no centre, so I built without stopping. Four edge cases your ruling did not cover: (1) A body with no population centre at all keeps its authored workforce_supply figure, as ONE pool for the owner on that body. Harness fixtures and bodies the centre model does not reach depend on this. (2) Ground in no province (province 0) is one pool per (owner, body). (3) A centre on an unclaimed tile supplies nobody, because a pool is its owner nation's. Before, it fed every nation on the body through the building-count share. (4) Owner means the building's economic owner: its nation's centres in the province staff it, and a rival nation's centre in the same province gives it nothing. The per-body figure the economy panel, the budget and trade read (workforce_contention) is kept as granted ÷ demand over the owner's province pools. A new per-province report row (supply, demand, granted) is there for the labour bars of BL-1727 (labour pool legible).

**Why it matters.** Each of these changes who staffs what on ground your ruling did not name. (3) can idle buildings that were staffed by stateless centres.

> **Recommendation:** Keep all four.

> **RESOLVED.** Ben, 2026-12-06: keep all four edge cases.

*Files: `src/world/economy_system.cpp`, `src/world/economy_system.hpp`*

### NR-1324 — Labour bars: a new verify read needs your grant, and a rival's allocation is shown as private
*question · raised 2026-12-06 · from Sprint 75, BL-1727 (labour pool legible), 2026-12-06*

The province card now draws the two labour bars and the Short line. Two calls need you.

(1) A new verify read. verify.tile_card gains labour_drawn, labour_private, labour_headline, labour_short, labour_hover and the two bars' segments: each segment's label, figure and screen position. It reports only what the card draws, the same shape as the ninth grant's recipe-card reads. Still, a new read is a new widening, so it is raised rather than assumed. Without it, scripts/verify/province_labour.lua cannot aim at a segment.

(2) A rival's province shows its supplied bar and the words 'Allocation private.' What a rival's buildings draw is commercial activity, and the activity fog hides it.

**Why it matters.** (1) The io-standing-rules grant register is where every verify read is recorded, and a read added without a grant is the quiet precedent the register exists to stop. (2) It decides what the player learns about a rival's industry from the card.

- Grant the labour reads and keep the rival's allocation private
- Grant the reads; show a rival's allocation too
- Refuse the reads (the capture-only check stays)

> **Recommendation:** Grant the reads, and keep a rival's allocation private.

> **RESOLVED.** Ben, 2026-12-06: grant the labour reads; a rival's allocation stays private. Written as the fourteenth verify grant in io-standing-rules.md.

*Files: `src/core/verify_api.cpp`, `src/ui/selection_panel.cpp`, `scripts/verify/province_labour.lua`, `docs/ui/SELECTION.md`*

### NR-1347 — Research pacing is back in band: close RESEARCH_PACING_REGRESSED and TECH_PACING_CALIBRATION?
*question · raised 2026-12-06 · from Sprint 75, BL-1714 (research pacing regressed) and BL-1561 (tech pacing calibration), 2026-12-06*

Re-measured on the sprint 75 branch. The pooled R0 sweep (node tools/verify/nation_tech_pool.js, 16 seeds, 577 nations): 577/577 reach DG-PR-EX-A within 96 quarters (100%); quarters to it p10 14, p50 16, p90 16. R0's thresholds are >= 90% in 96, median in [15, 21], p10 >= 12, so all three hold. nation_tech_harness on main (s75-base, single run) passes R0g, R0h and R0i, 76 passed, 0 failed. Research is flat (base 600 RP, economy 0 RP/credit), so this sprint's labour and migration changes cannot move it. Nodes held at the horizon, all nations: p10 14, p50 14, p90 18.

**Why it matters.** BL-1714's symptom is answered by the research base 600 ruling, but its bisect of 6f433135..47bb959f (naming the mover) was never done. BL-1561's own target is about MAJORS' completed nodes (median 16-24, p10 >= 8). The pool reports all nations together (p50 14), so it does not settle that target.

- A) Close both: R0g-i are the pacing contract and they hold.
- B) Close BL-1714 (the regression is gone); keep BL-1561 open until the pool splits majors and reads their node median against 16-24.
- C) Keep BL-1714 open for the bisect: name the commit that regressed pacing, even though the base change covers it.

> **Recommendation:** B. The regression is gone, so a bisect would explain history without changing behaviour. The majors' node band has not been read.

> **RESOLVED.** Ben, 2026-12-06: A - close both BL-1714 and BL-1561.

*Files: `tools/verify/nation_tech_pool.js`, `tools/verify/nation_tech_harness.cpp`*

### NR-1348 — Industry startups switch: the reading, on vs off (it ships off)
*question · raised 2026-12-06 · from Sprint 75, BL-1673 (industry startups), 2026-12-06*

Measured on the sprint 75 branch, switch off vs --startups. world_determinism: ALL PASS both ways, with digests identical to main (D98358EC277316E4). space_launch_census seed 0: first rival launch 2000 -> 1997; launches by 2015 5 -> 7; staffed rival pads at 2015 8 -> 11; nations banked >= 75 at 2015 6 -> 9. market_viability pooled over 16 seeds (off -> on): G1 83.7 -> 83.9 (target 85); G1t50 81.9 -> 80.5 (target 84); G1b 1.6 -> 1.4; G2 139.1 -> 138.4; G3 99.8 -> 99.8. G1 and G1t50 fail both ways. world_determinism gained a --startups flag to take this reading (1e5823000).

**Why it matters.** Switched on, the space race opens about three years earlier with more launches, and market viability is essentially unchanged. G1t50 drops 1.4 points. Whether to ship it on is Ben's call.

- A) Ship it on in a later sprint: the space gain is real and the market cost is inside the noise.
- B) Keep it off until G1 and G1t50 pass off; then re-read.
- C) Retire the switch.

> **Recommendation:** B. G1 fails either way, so judge the switch once the market baseline is in band.

> **RESOLVED.** Ben, 2026-12-06: A - ship the startups switch on, in a later sprint. BL-1673 stays open for that.

*Files: `tools/verify/world_determinism.cpp`, `tools/verify/space_launch_census.cpp`, `tools/verify/market_viability.cpp`*

### NR-1349 — LP seeding: island consumers no hub can connect fail M on seeds 2 and 7
*question · raised 2026-12-06 · from Sprint 75, BL-1636 (LP seeding coverage gap), all-seeds lp_pool_harness, 2026-12-06*

lp_pool_harness over the 16 library seeds: 14 pass, seeds 2 and 7 fail M. On both, the seeding itself leaves consumers dark: seed 7 has 7 'no hub could connect, 7 of them cut off' (2 still dark when seeding ends); seed 2 has 11 cut off. These are consumers on islands no hub's network reaches. The old M (gate uncovered == 0) failed those seeds too, so the restated M (NR-1320) does not cause it; it names the cause. Everywhere else, every consumer dark at the gate is attributed to the kit cap or the cut, summing exactly (e.g. seed 54: 35 = 27 kit cap + 8 cut).

**Why it matters.** M says the seeding reaches every consumer on a nation's ground. A consumer on an island with no port path breaks that by geography, not by a bug. Either the seeding must bridge it (a port), or M should exempt the counted-unconnectable. Exempting is a test change, so it is Ben's call.

- A) Seeding work: place a port hub to bridge any island that holds a nation's consumer.
- B) M exempts consumers the seeding counts unconnectable, and asserts that count is reported.
- C) Leave M failing on 2 and 7 as a known-geography marker.

> **Recommendation:** A. Ben prefers honest constraints over clamping, and a stranded building is a real defect for the player.

> **RESOLVED.** Ben, 2026-12-06: A - the seeding bridges a stranded island with a port; no exemption. Written in LOGISTICS.md § What generation must provide; work filed as BL-1845 (seeding bridges islands).

*Files: `src/world/logistic_points.cpp`, `tools/verify/lp_pool_harness.cpp`*

### NR-1350 — Minors open broke at the handoff: the reading for MINORS_OPEN_WHOLE, and which earning lever
*question · raised 2026-12-06 · from Sprint 75, BL-1648 (minors open whole), treasury_census and opening_parity over 16 library seeds, 2026-12-06*

treasury_census, 16 seeds, opening treasuries after finish. Main (f69142b00): 204 of 483 minors hold under 1 credit; 285 of 490 nations with a state bill are short of a year of it. Sprint 75 branch: 211 of 483 and 280 of 490. Per-seed minor medians run from -17 to 602 credits; every seed has minors in the red (min -95 to -891). After build (Pass 7) the same minors are solvent: only 0-6 per seed under 1 credit. The opening kit is identical on both trees. This sprint reconciled the wording only: the cut window is 48 monthly ticks (36 settle + 12), not sixteen (a2da0bb10). The earning lever is not built. opening_parity's minor medians agree: e.g. seed 0, minor treasury median 0, built median 8.

**Why it matters.** The ruled lever is earning, never a mint, and there is more than one place it could live. Minors do bank across the spans; they lose it between build and the handoff, through the settle ticks' state bills and the opening cut. Which lever to pull changes the history, so it is Ben's call.

- A) Earn more in the spans: raise the realm's endowment earn for minors in Exploration/Industrialisation, so their chests are larger going into the settle.
- B) Cost less in the settle: minors' state bill during the 48 settle ticks scales with their earning, so the settle cannot drive a chest below its reserve.
- C) Earn in the settle: minors' state buildings sell into the market during the settle ticks, so the chest refills as it pays.

> **Recommendation:** C. It is the most legible: the chest falls because buildings pay wages and upkeep before they sell, and the fix is the economy running, not a new dial. It needs a reading first: where in the settle the minor chest goes negative.

> **RESOLVED.** Ben, 2026-12-06: C - state buildings sell what they make through the settle. Written in NATION_GENERATION.md § Pass 7; BL-1648 carries the work.

*Files: `src/world/finish_campaign_world.cpp`, `src/world/state_industry.cpp`, `tools/verify/treasury_census.cpp`, `tools/verify/opening_parity.cpp`*

### NR-1351 — Labour per province fails the market viability gate: G1 88.7 to 83.7
*question · raised 2026-12-06 · from Sprint 75, BL-1745 (labour per province), market_viability pooled over 16 seeds, bisected 2026-12-06*

market_viability, 16 seeds pooled. Main (f69142b00): G1 88.5, G1t50 84.3, G1b 1.7, G2 150.3, G3 99.8 - all pass. After BL-1840 (migration own nation monthly, 697fef689): G1 88.7, G1t50 85.2, G1b 2.1, G2 147.0, G3 99.8 - all pass. After BL-1745 (d3d06cdb5) and on the branch tip: G1 83.7 (target 85), G1t50 81.9 (target 84), G1b 1.6, G2 139.1, G3 99.8 - G1 and G1t50 FAIL. The loss is not input starvation (G1b falls): processors idle for 'other' reasons rise from 211 to 270 at the handoff, and 93 fewer are built (1787 to 1694). The worst seeds: 7 (85.9 to 70.5), 17 (82.3 to 74.2), 60 (90.1 to 78.8, built 152 to 104), 63 (83.7 to 73.8), 27 (92.4 to 79.5). The census showed no building in a centreless province, so the loss is the border itself: a province's buildings can no longer draw on a neighbouring province's centre, and a stateless centre staffs nobody (NR-1321 (3)). world_determinism digests are unchanged, so its window does not reach the labour pass's effect. Nothing re-pinned.

**Why it matters.** Ben ruled the design (labour does not cross a province border), and the gate he set for the economy now fails because of it. Either the world must adapt to the ruling, or the ruling bends.

- A) Keep the ruling; make the world adapt: the AI and generation place processors where their own province's centre can staff them (placement reads the province pool, not the body's).
- B) Keep the ruling; let migration answer the shortfall: the per-province clearing wage already draws people toward short provinces, so raise the in-nation migration rate and re-read.
- C) Soften the ruling: a building may draw labour from an adjacent province of the same nation at a cost.
- D) Accept the lower G1 and re-pin the target.

> **Recommendation:** A, then re-read. A border-bound labour pool is only fair if siting knows about it. Before building, read the province labour rows on seeds 7, 17 and 60 to confirm the short provinces are where the idle processors stand.

> **RESOLVED.** Ben, 2026-12-06, overturning his form answer A the same day: "Accept, re-pin" (option B - keep no crossing, accept the drop as the honest cost, re-pin G1 and G1t50). BL-1844 (siting reads province pool) cancelled; POPULATION.md now says the border's cost is accepted. Ben confirmed the re-pin directly in the sprint 75 session ("Yes, re-pin both"): market_viability G1 0.85 -> 0.837, G1t50 0.84 -> 0.819, only those two.

*Files: `src/world/economy_system.cpp`, `tools/verify/market_viability.cpp`*

### NR-1352 — Station levels above the first cut nothing: +400% already meets the 25% floor
*question · raised 2026-12-06 · from Sprint 76 form (Ben, 2026-12-06), levels call on BL-1843 (LP cost model)*

Ben ruled unlimited levels: a truck depot +50% a level, a railway station +400% a level, with diminishing returns from the add-then-divide rule. But the floor holds every tile's factor at 25% of the base or above. A level-1 station's +400% gives 1/(1+4) = 20%, already under the floor, so the rail leg sits at 25% from level 1. Levels 2 and up (+800%, +1200%) cut nothing at all, and only buy their building-cap cost. Depots reach the floor at +300%, their sixth level stacked on one tile.

> **Recommendation:** A: it keeps the ruled +400% a level and the diminishing returns Ben named, with no new number. Calibration reads it either way.

> **RESOLVED.** Ben, 2026-12-07: no floor on road or rail. Every level cuts a little more, by 1/(1+sum) alone. Written into LOGISTICS.md (§ The bill, § Depots cover roads, § Rail) and LENSES.md.

### NR-1353 — Seed 7: five consumers on a full two-tile island no port can reach
*question · raised 2026-12-06 · from BL-1845 (seeding bridges islands), commit 936c7cec3*

The seeding now hops a stranded island home through the nation's own cut-off ground. Seed 2 passes lp_pool_harness M (11 cut off -> 0). Seed 7 goes 7 -> 5: those five consumers stand on tiles (14,1) and (14,2), a two-tile island inside the nation's own sea. Both tiles are at the building cap of 2 (processors, plus an extraction site on the second), and generation keeps the cap with no exemptions (BL-1500 ruling), so no port can stand there.

> **Recommendation:** A: it keeps both rules and puts the fix where the crowding is made. It touches industry generation, outside BL-1845's files, so it would be a follow-up slice.

> **RESOLVED.** Ben, 2026-12-08: close. Under NR-1362 the island's consumers wade (water is dear ground), so none is stranded: lp_pool_harness M passes on all 16 seeds, seed 7 included (527f58109). No port slot and no cap exemption.

### NR-1354 — BL-1841's capital-market guarantee costs G1 about 6 points (83.7 -> 77.7)
*question · raised 2026-12-07 · from BL-1841 (markets found and close), branch worktree-agent-ae89b507534c37f75 at 7d8f01cf4; diagnosis logs in that worktree's build_gen/verify/s76_1841/diag/*

The verbs and the guarantee pass their own harness on 16 seeds, plus determinism and the save round-trip. But market_viability's full 16-seed run reads G1 77.7 and G1t50 76.0, under the 83.7 and 81.9 floors. Cause, traced on seed 28: the guarantee opens 1-11 extra market centres before the opening kit and state industry run. Those passes read the market layout, so recipe picks change, including at sites far from any capital. On seed 28, plants that made food rations now make steel in a market the body's coal (330 units, both makers idle) never reaches: 6 mills input-starved. Tried on 4 seeds against a like-for-like baseline (B 93.0/87.2): as committed 89.1/83.1; premium 1.0, 85.9/84.1 (no fix, noisy per seed); carving stock into the new market changes nothing (every shelf is empty at that point); opening the markets last, 58.5/76.2 (plants lose their labour grant - much worse).

> **Recommendation:** B, with C if the verbs are wanted sooner. The guarantee is ruled design; the starved mills are a generation defect it exposes, not its cost. Re-pinning (A) would bake a starving opening into the floor.

> **RESOLVED.** Ben, 2026-12-07: B - fix the recipe picks first (BL-1846, reach-aware recipe picks), then re-measure BL-1841 on top. Then (Ben, 2026-12-07, sprint 76 market form, after BL-1846 measured): BL-1846 alone read G1 84.7 / G1t50 81.85 -> "Merge, re-pin G1t50 to 81.8"; BL-1846 + BL-1841 read 80.68 / 80.19 -> "A: accept and re-pin to 80.7 / 80.2", pinned one decimal down to 80.6 / 80.1 so the run that set them passes. The remaining loss is unstaffed and decommissioned plants (19 of 1408 starved), not recipe picks.

### NR-1355 — A capital that moves by cession loses its market guarantee
*question · raised 2026-12-07 · from Cold review of BL-1841 (markets found and close), finding 2*

MARKETS.md says a major's capital always holds a market. The guarantee runs at generation only. When a capital moves on cession (war.cpp, capital_after_cession), nothing opens a market on the new capital tile, and the old capital's market loses its protection: it now stands on the winner's ground, and the winner may close it.

> **Recommendation:** A: it keeps the ruling true in play and reuses the same call.

> **RESOLVED.** Ben, 2026-12-07: A - the new capital opens a market on cession (war.cpp calls ensure_major_capital_markets); the old capital market stands, closable by its owner. MARKETS.md § Market centres and seeding.

### NR-1356 — May an occupier found or close markets on ground it only occupies?
*question · raised 2026-12-07 · from Cold review of BL-1841 (markets found and close), finding 3*

found_market and close_market read the tile's owner through tile_to_nation, which names the OCCUPIER during a war. So B, occupying A's non-capital market centre, can close it and destroy A's shelf stock, or found a market on A's occupied town.

> **Recommendation:** A: 'only its own markets' reads as rightful ownership, and destroying an occupied market's stock is a war act the design has not granted.

> **RESOLVED.** Ben, 2026-12-07: A - rightful owner only; both verbs read tile_legal_owner. MARKETS.md § Closing a market.

### NR-1357 — Two close refusals the doc does not name: a space haul's market and a body's last market
*question · raised 2026-12-07 · from Cold review of BL-1841 (markets found and close), finding 4*

close_market refuses (1) any market a space haul names - including a HELD haul, which can sit indefinitely, so a market with an idle loaded Hauler can never be closed - and (2) the last market on its body. MARKETS.md § Closing a market names neither; it says every trade is cancelled with no exception.

> **Recommendation:** B: it matches 'trades are cancelled' and removes the unclosable-market trap; a body with no market cannot clear at all, so the last-market refusal stands.

> **RESOLVED.** Ben, 2026-12-07: A - keep both refusals (a market a space haul names; a body's last market) and write them into MARKETS.md § Closing a market.

### NR-1358 — Sprint 76's market changes leave more majors losing money (opening_parity 30:4: 4 -> 11 of 64)
*question · raised 2026-12-07 · from opening_parity before (786948f3c, sprint 76 start) vs after (BL-1845 + BL-1846 + BL-1841 merged), 16 seeds, pairs 20:4 and 30:4, 20 play quarters; pooled by scratchpad parity_pool.js*

Parity holds: building spread median 1.51 -> 1.47 (20:4), 1.43 -> 1.44 (30:4); treasuries open equal. Workability falls. 20:4: majors losing money 9 -> 12 of 64, ending under 100 credits 5 -> 6, any red quarter 37 -> 45, median net 97.7 -> 102.7. 30:4: losing money 4 -> 11, ending under 100 credits 4 -> 13, any red quarter 27 -> 45, median net 150.4 -> 92.1, median end treasury 1696 -> 1187. Both runs FAIL the same pre-existing 'curve materials' row (unrelated). Consistent with market_viability's G1 drop (83.8 -> 80.7): more idle plants, less income.

> **Recommendation:** B, cheaply: one seed trace says whether the new capital markets (empty catchments, 1.25 premium) are the loss; BL-1843's bill moves the same numbers, so a full re-tune now would be wasted.

> **RESOLVED.** Ben, 2026-12-08: close (A). The losers are tiny majors the generation shape makes, three of them losing before the LP bill; the pooled rows are at or better than the sprint start. No generation item filed.

### NR-1359 — A Logistic Point route may not use a station or port held by a nation at war with its owner
*decision · raised 2026-12-08 · from BL-1842 (road to centre) agent report, flag 3; BL-1843 (LP cost model) brief*

LOGISTICS.md does not say whose hubs a route may use. The convoy router lets any nation's station or port serve. Decided on Ben's behalf for BL-1843: any hub serves except one held by a nation at war with the route's owner, matching "a lane gives no route into a hostile port" (LOGISTICS.md, MILITARY.md § Sea, landings).

> **Recommendation:** A.

> **RESOLVED.** Ben, 2026-12-08: A. Any station or port serves a route except one held by a nation at war with its owner. Written into LOGISTICS.md § Rail: a hub at each end.

### NR-1360 — Five Logistic Point bill details decided in building BL-1843 (LP cost model)
*decision · raised 2026-12-08 · from BL-1843 core lane report (merge 1217a6724)*

The doc is silent on these; each was decided in the build. 1) Depots of every nation cut every route, a rival's or enemy's included; the war filter (NR-1359) covers stations and ports only. 2) A rail hop takes its WEAKER end station's levels. 3) The bill is reserved at a building's full planned run, so an input-short processor can idle for a reservation it would not have used. 4) A port's cut is flat (+400%), not per level. 5) Only the distance-best hub route is compared with the road on the cut bill; a longer but better-covered hub route is never searched. Constants (calibrated, in lp_bill.cpp pending a registry move): loading 0.02, rate 0.01 per effective distance; haul weights bulk 1.0, grain/crude 0.8, refined ~0.5, products 0.1-0.3, PGM 0.05, power 0. Seed 0 tick 1: extraction pays median 5.0% of output value, processing 0.8%.

> **Recommendation:** Keep 2, 4, 5. Revisit 3 if the gates show processors idled unpaid with money in the purse. 1: align with NR-1359 (no hostile depot cut).

> **RESOLVED.** Ben, 2026-12-08: change 1 - a depot held by a nation at war with the route's owner cuts nothing for it, matching NR-1359; keep 2, 3, 4 and 5 as built. Written into LOGISTICS.md § Rail: a hub at each end; the code is BL-1851 (LP rulings).

### NR-1362 — A haul may cross open sea with no port: the off-road leg prices water, so "no route" almost never happens
*question · raised 2026-12-08 · from Cold review of BL-1842/BL-1843 core (finding 7)*

The effective distance reuses the catchment walk (LOGISTICS.md § 3b, Ben 2026-10-23 NR-1050): an off-road step costs 3 x the ground weight, and water is crossable at the sea-leg weight. So a building on an island with no port still routes to a market across the sea, at an off-road price, with no port at either end. The bill is dear there, never refused. Consequences: "a port route needs a port at both ends" has an uncut bypass; no_haul_route fires only for unanchored markets, another body, or a rig with no port; NR-1349 (no consumer stranded, count must be zero) can no longer be measured, since nothing is stranded.

> **Recommendation:** B: it keeps "a port at both ends" true, and generation already bridges islands with a port (NR-1349). C moves every catchment and is a larger change.

> **RESOLVED.** Ben, 2026-12-08: A. Keep as is: water is dear ground on the off-road leg, and a port is a large cut, never a gate. Written into LOGISTICS.md § Rail: a hub at each end.

### NR-1363 — Generation lays almost no depots: one depot runs at ~5.3 cr/tick and cuts less than that
*question · raised 2026-12-08 · from BL-1843 generation lane (merge cf1f51f94)*

Generation now lays a capital depot, bridges islands with ports, then places a further depot only where its cut to the bill exceeds its running cost (state_building_cost_bound, ~5.3 cr/tick). A world's whole opening bill is 140-250 cr/tick, so on 14 of 16 seeds no further depot pays; seeds 92 and 54 get one each (cut 6.7 and 6.0). The opening network is therefore bare of depots, and the doc says each depot level should be "clearly worth building".

> **Recommendation:** Read the gates first (market_viability, opening_parity, haulage): the bill's size is calibrated against them, and A follows from them if traffic holds. Decide after the reading.

> **RESOLVED.** Ben, 2026-12-08: C. A bare opening network is right; depots come to pay as traffic grows. No recalibration. The final gates (527f58109) held: G1 82.6, far-trade haulage no collapse.

### NR-1364 — Island bridge ports are taken back by the kit cap: up to 12 buildings wade at the gate
*question · raised 2026-12-08 · from BL-1843 generation lane*

The seeding bridges every island building with a port pair (NR-1349: none stranded). The major kit cap then keeps one port slot, so bridge ports go and buildings fall back to wading (the off-road walk over water, ruled legal by NR-1362). Wading at the gate per seed: 0-12 (seed 27: 12). No building is without a route.

> **Recommendation:** B, since NR-1362 makes wading a priced route, not a stranding; revisit if the island bills read as punishing in the gates.

> **RESOLVED.** Ben, 2026-12-08: B. Wading after the kit cap is fine; NR-1362 makes it a priced route, not a stranding.

### NR-1365 — Novelty flag: generation places depots by a greedy cut-beats-cost planner
*novel-work · raised 2026-12-08 · from BL-1843 generation lane*

A new design decision, now written in LOGISTICS.md § What generation must provide: after a capital depot and island ports, a depot is laid only where its bill cut exceeds its running cost (greedy per nation, cap 64).

> **Recommendation:** Acknowledge.

> **RESOLVED.** Ben, 2026-12-08: acknowledged.

### NR-1366 — Unit supply bill: billed from the market its road clears in; a held port counts as road; fed is yes/no
*decision · raised 2026-12-08 · from BL-1843 army + rival lane (merge 0e2d0175c)*

Decided in the build. 1) A unit is billed from the market centre its nearest road tile clears in (the catchment, any nation), so a unit on occupied ground may be billed from an enemy's centre. 2) An open port its nation holds counts as that nation's road, so a landed army is fed through it; a neutral's port does not (retires sea_theatre L21h). 3) Within 6 tiles of a road a unit is fed whole, beyond it cover 0; the rival's march price and push break-even become yes/no. Calibrated: lp_recruit_haul_weight 0.5.

> **Recommendation:** 1: own nation's nearest centre reads truer (an enemy market does not feed your army). 2, 3: keep.

> **RESOLVED.** Ben, 2026-12-08: a unit is billed from its own nation's nearest market centre, never an enemy's; 2 (a held port is road) and 3 (fed within 6, yes or no) kept. Written into LOGISTICS.md § A unit pays its haul from the nearest road; the code is BL-1851 (LP rulings).

### NR-1367 — The war-hub grant still lays the pool-era chain: re-rule what a rival lays when its front's bill is high
*question · raised 2026-12-08 · from BL-1843 army + rival lane*

AI_OPPONENT.md § 11 "AI lays stations to feed its armies at war": the trigger is now the bill (a front's supply bill passes 2% of the nation's income, k_war_hub_bill_income_share, uncalibrated). What it lays is unchanged: the lp_plan_chain prefix, hubs placed for the retired pool, some off any road and cutting no bill. Changing what it lays would widen the grant, so it was left.

> **Recommendation:** A: under the bill, a hub off the road buys nothing.

> **RESOLVED.** Ben, 2026-12-08: A. A rival at war lays truck depots on the road tiles its front's haul crosses, the least-covered first, and stations where rail serves the front. Written into AI_OPPONENT.md § 11 (the war-hub grant) and LOGISTICS.md; the code is BL-1851 (LP rulings).

### NR-1368 — Novelty flag: the rival scorer lays one depot with a build when the depot cuts its bill
*novel-work · raised 2026-12-08 · from BL-1843 army + rival lane*

A new reading of the 2026-10-15 grant ("builds logistics sources where it builds") with LOGISTICS.md rule 3 (a rival must be able to build the cut): with a build it is placing, on its own ground, the rival lays one truck depot on the nearest own road tile within 6 if it lowers the bill and the score with it beats the score without. Never on the player's ground.

> **Recommendation:** Confirm.

> **RESOLVED.** Ben, 2026-12-08: acknowledged; it sits inside the 2026-10-15 grant.

### NR-1369 — Logistics lens under the bill: ramp stops chosen, within-reach dash colour still open, pale-ash contrast to check
*decision · raised 2026-12-08 · from BL-1843 lens + cards lane (merge f5f07f191)*

Chosen in band and written into LENSES.md: depot-cover ramp +50% (184,218,122), +100% (116,198,100), +150% (54,166,90), +200% and up (22,122,72), saturating at +200%; an uncovered road is pale ash (226,218,200). The key carries the haul bill (planned, charged, billed, unpaid/no-route). Still open in LENSES.md: the within-reach off-road dash colour, now drawn from the last paid supply share or green as a forecast. Pale ash sits close to the white province outline at mid zoom (capture logistics_uncovered_tile_card.png).

> **Recommendation:** Keep the ramp; the dash reads the unit's paid supply share (now the bill's share); judge pale ash at the live click.

> **RESOLVED.** Ben, 2026-12-08: keep the ramp; the within-reach dash reads the unit's paid supply share; judge pale ash at the live click (sprint-76 R11).

### NR-1370 — Units now claim after production's reserved bills, against NR-917's "units claim first"
*question · raised 2026-12-08 · from BL-1843 fix round (197e7933c)*

The fix round put each building's haul bill inside the state funding gate (plan_state_funding), so production reserves its bills before the tick. Unit supply bills are paid afterwards from what is left. NR-917 ruled that units claim first. Under the old pool that meant an army jumped the queue for points; LOGISTICS.md now says "guns and butter compete in credits... there is no queue for an army's supply to jump".

> **Recommendation:** B, to keep NR-917's intent that an army at war is not starved by its own factories; LOGISTICS.md's "no queue" reads as about rationing, not payment order. Your call.

> **RESOLVED.** Ben, 2026-12-08: B. Units are paid first, keeping NR-917: unit supply bills are met before the funding gate reserves production's haul. Written into LOGISTICS.md § A unit pays its haul from the nearest road; the code is BL-1851 (LP rulings).

### NR-1371 — Novelty flag: a per-tick derived cache slot on the world (world_derived_slot) shared across systems
*novel-work · raised 2026-12-08 · from BL-1843 fix round*

One route cache with a quote memo lives on the world from the funding gate to the end of run_trades and is shared by the gate, the economy pass, unit supplies, run_trades and trade quotes; the step table caches per body on catchment_generation. Derived, never saved; a continued and a loaded world answer alike. Cut the economy step on seed 0 from 2401 to 1444 ms (1979 ms with the other lanes).

> **Recommendation:** Acknowledge.

> **RESOLVED.** Ben, 2026-12-08: acknowledged.

### NR-1342 — Space goods margin: components sit at one route's break-even, and pads stop buying once full
*question · raised 2026-12-06 · from Sprint 74, BL-1803 (space goods margin), measured 2026-12-06 off the shipped registry and economy.lua*

(a) PRICE. Spacecraft components cost 57.5 a unit. The alloys+electronics route pays 4 x 21.733 + 2 x 13.867 = 114.67 for 2 units worth 115.0: net 0.33 a batch, under its popex of 1.78 a month, so it never clears. That is no accident: the building price rule cut the price off the heavy route (machinery 4 x 17.733 + steel 4 x 5.367 = 92.4) at about 52.87, then floored it at the alloys route's own break-even. The heavy route earns about 119 a month at full staffing; the alloys route earns nothing by authoring. Propellant at 18.233: the atmospheric route earns about 40 a month. (b) DEMAND. A pad draws 2.5 boost a day: 25 components and 50 propellant a month, but only while it banks toward its 1,500 cap (about 20 months from empty) and only after the research age opens (36 ticks). Then it stops. One plant at full staffing makes at most 10.67 batches a month: 21.3 components or 10.7 propellant (workforce target up to 2). So while banking, a pad wants more than one plant of each makes. The plants idle because full pads stop buying, nothing launches to empty them, and the workforce dial reads posted demand only.

**Why it matters.** The second components route is dead by construction, and every space plant falls idle once a programme's pads fill, which is the spine of v0.4.0 near space.

- (a)1) Alloys input 4 -> 3 on the alloys+electronics route. The rule re-derives the price to about 52.87; the heavy route earns about 69 a month and the alloys route about 67
- (a)2) Keep the recipes; lift the components price above the rule (about 59 gives the alloys route about 15 a month). Breaks the building price rule
- (a)3) Keep both: the alloys route is a fallback for a nation without machinery, and break-even is its honest price
- (b)1) Keep the intake. Sustained demand comes from launches spending boost (BL-1630, launch goods supply), not from a bigger pad
- (b)2) Raise boost_cap or boost_per_day so a pad banks longer. A new figure; it delays the stall, it does not cure it

> **Recommendation:** (a)1 and (b)1. Option (a)1 keeps the price rule whole and gives both routes a margin. Option (b)1 makes launches the standing buyer. No ruled range covers either figure, so nothing is built until Ben rules.

> **RESOLVED.** Ben, 2026-12-09: (a)1 and (b)1. Alloys 4 -> 3 on the alloys+electronics route; the components price re-derives to the heavy route's cut, 52.877 (heavy route about 69.4 a month, alloys route about 66.6). The pad's intake is kept: launches spending boost are the standing buyer.

*Files: `scripts/economy.lua`, `src/world/economy_system.cpp`, `tools/session/building_price_rule.lua`, `docs/economy/PRODUCTION.md`, `docs/economy/SPACE_ASSETS.md`*

### NR-1345 — Space design doors open on the site's first hull
*decision taken on your behalf · raised 2026-12-06 · from Sprint 74, BL-1805 (space design doors), 2026-12-06*

military.md names the doors but not the hull they open on. A Launchpad's card and a station with a Shipyard each carry a 'Design space units' line. Shut, it opens the canvas on the first hull the site can raise: the Hauler at a pad (the first surface-launch hull), the Hauler at a Shipyard (any hull). Open, it closes the canvas, whichever door opened it (the toggle rule). The hull is switched from the Military ledger's Design Space rows, since the canvas has no hull picker (BL-1819).

**Why it matters.** A pad or yard door that lands on the Hauler every time may not be the hull the player wanted.

- A) First hull the site can raise (taken)
- B) The hull last designed, if the site can raise it
- C) A small hull list on the door itself

> **Recommendation:** A until play shows the need; B is a one-line follow-up.

> **RESOLVED.** Ben, 2026-12-06 (live click): neither door is wanted - the pad card and the Shipyard station carry no design press; the canvas opens from the Design Space rows only. Both doors removed.

*Files: `src/ui/space_design_canvas.cpp`, `src/ui/selection_panel.cpp`, `src/ui/space_ledger.cpp`*

### NR-1373 — May rival nations pick extraction methods and level their buildings?
*question · raised 2026-12-11 · from Sketches for BL-1867 (engines and extraction methods) and BL-1858 (building levels), 2026-12-11*

Both designs add a choice the player makes over their own buildings: an extraction method step (Hand to Tooled or Mechanised) and a building level. The nation scorer's grant (AI_OPPONENT.md section 11) covers building, a processing method step (dial_recipe) and its budget. An extraction method step is close to dial_recipe; a level is a new verb on the nation's own economy.

**Why it matters.** The standing rules say a new widening is raised, never assumed. Without a grant, rivals never mechanise or level, and the player alone gets the density lever.

- A) Grant both: dial_recipe extends to extraction stacks, and the scorer may queue a level where its priced gain beats a new building's (pure, seeded, legal verbs)
- B) Grant the method step only (it is dial_recipe on a new stack kind); levels stay the player's for now
- C) Grant neither yet; revisit once the player's side is playtested

> **Recommendation:** A: both are legal verbs priced like the ones the scorer already weighs, and a rival that cannot use them falls behind for a reason the player cannot see.

> **RESOLVED.** Ben: "Grant both, option A." Written into AI_OPPONENT.md section 11.

### NR-1413 — Where does multiplayer sit on the roadmap?
*question · raised 2026-12-11 · from Multiplayer rulings, 2026-12-11*

Ben ruled "build it now" and eight items are filed (BL-1899..BL-1881) with no version goal. ROADMAP.md is the only place that says when.

**Why it matters.** Without a slot the items float; the twin-sim harness and N seats are cheap to start now and protect determinism for everything after.

- A) A sprint of its own next: seats, harness, random draw, netcode core
- B) Start with the random draw and the harness inside the current sprint; netcode in the next
- C) A later milestone after the economy work in flight

> **Recommendation:** B: the random draw and the harness are self-contained and land value alone; the netcode wants a sprint of its own.

> **RESOLVED.** Ben: "NR-1374 as proposed" (option B). BL-1900 (twin-sim harness) and BL-1901 (random seat draw) join sprint 77; BL-1899, BL-1902 and BL-1878 (seats, netcode core, join and resync) are slotted for sprint 78. The multiplayer milestone has no version yet. Re-slotted the same day (Ben): BL-1900 and BL-1901 open sprint 78, the seats, netcode core and join items move to sprint 79, all worked in the multiplayer worktree and merged when done.

*Files: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1375 — What does a player see of the nation drawn for them before play?
*question · raised 2026-12-11 · from Random seat ruling, 2026-12-11*

The pick screen is retired. Its nation card and briefing told the player which nation they are. With a random draw, play could open straight onto the home planet, or a reveal could show the drawn nation's card with one Begin press.

**Why it matters.** A player dropped into an unknown nation with no reading of it starts blind; a reveal keeps the card work alive.

- A) A reveal: the drawn nation's card and origin sentence, one Begin press
- B) Straight into play; the card lives in the Profile panel
- C) A reveal plus one reroll

> **Recommendation:** A: it keeps the card, costs one press, and adds no choice back.

> **RESOLVED.** Ben: "show a preview while the final steps are loading in generation." Written into STARTUP.md § The seat and MULTIPLAYER_PRINCIPLES.md § Seats: the draw is taken once the landscape search has chosen the world; the preview shows on whatever surface waits on the settle and texture bake; no reroll and no Confirm.

*Files: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1376 — Who controls game speed and pause in multiplayer?
*question · raised 2026-12-11 · from Multiplayer design, 2026-12-11*

Speed tiers I-V and pause become session commands so every client changes on the same tick. Paradox gives the host speed and lets anyone pause.

**Why it matters.** Decides the time-control surface in a lobby and whether a player can stall the session.

- A) Host sets speed; any player may pause
- B) Host alone controls speed and pause
- C) Speed by vote; any player may pause

> **Recommendation:** A: the Paradox convention, and the cheapest that stays fair.

> **RESOLVED.** Ben: "all players can control time and send pauses." Written into MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep: any player may set speed, pause or resume; same-tick time commands apply in host order.

*Files: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1377 — Three calls taken while writing the multiplayer design
*decision · raised 2026-12-11 · from MULTIPLAYER_PRINCIPLES.md and STARTUP.md, 2026-12-11*

The draw seed is rolled by the session at Begin and recorded in the save, so the world seed alone does not reveal the seat and a run stays reproducible. The session does not pause when a human drops; the rival layer holds the nation from the stamped tick. Same-build play only: the handshake refuses a different build, so Windows and Linux players in one session are not promised (floating-point results can differ across compilers).

**Why it matters.** Either reverses cheaply now, not once the netcode is built.

> **Recommendation:** Keep both; reverse either here if wrong.

> **RESOLVED.** Ben, 2026-12-14: keep all three.

*Files: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1378 — Transport library for the netcode: ENet, not GameNetworkingSockets
*decision · raised 2026-12-12 · from Sprint 79 open, BL-1902 (MP_NETCODE_CORE), 2026-12-12*

BL-1902 left the transport to be picked and recorded. ENet is taken: one small C library, fetched by CMake like SDL3 and Lua, with reliable ordered channels, which is all host-ordered lockstep needs. GameNetworkingSockets brings protobuf and OpenSSL into the Windows build, and its advantages (encryption, Steam relay) only pay once public lobbies need NAT traversal - a later call (BL-1881, public lobbies).

**Why it matters.** A transport swap later touches only the session layer if it stays behind one small interface, which the brief requires.

> **Recommendation:** Keep ENet for private lobbies; revisit at BL-1881 (public lobbies).

> **RESOLVED.** Ben, 2026-12-14: keep ENet; revisit at BL-1881 (public lobbies).

*Files: `CMakeLists.txt`, `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1407 — A resync reloads the host's CURRENT boundary, not the boundary of the diverged step
*decision · raised 2026-12-13 · from Sprint 79, BL-1878 (MP_JOIN_AND_RESYNC), 2026-12-13*

MULTIPLAYER_PRINCIPLES.md § Desync said the diverged client reloads the host's snapshot of that tick boundary. Built: the host serves its CURRENT boundary (at or after the diverged step, at most the input delay later) plus every set already closed past it, exactly the late-join path. Holding a snapshot per step to serve the diverged one would cost a full world serialisation every step. The outcome is the same world: the client stands where the host stands and replays the same sets. The desync folder therefore holds the host's boundary and the client's world as it stood when the resync arrived, which can be a few steps apart; report.txt names both steps and both hashes. The doc now says this.

**Why it matters.** A diagnosis that wants both worlds at the SAME step would need the host to keep the diverged step's snapshot, or the client to keep its previous boundary - a per-step cost.

> **Recommendation:** Keep it; revisit if desync diagnosis needs same-step pairs.

> **RESOLVED.** Ben, 2026-12-14: keep the current-boundary resync.

*Files: `src/core/net_headless.cpp`, `src/core/net_session.cpp`, `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`*

### NR-1408 — The private lobby is the paused game; Start is the first resume; each player is seated when admitted
*decision · raised 2026-12-14 · from Sprint 80, BL-1879 (MP_PRIVATE_LOBBY), 2026-12-14*

BL-1879 said the host's Start seats everyone on one stamped step and opens play paused. Built instead: Host Game builds a world as New Game does and hosts it as play opens; the session starts paused with the Lobby window over the world; each joiner is seated (drawn from the draw seed) the step the host admits them, exactly as a late joiner is; Start resumes the clock for everyone, and late join stays open. Two smaller calls: the snapshot an app sends is its SAVE (so the calendar, generation report and presentation caches arrive as a loaded save does), which a headless --join cannot read; and a press in a networked game returns applied when it is queued, since it lands two steps later on every instance (a refusal shows only as nothing happening).

**Why it matters.** Seating at admission keeps one path for early and late joiners and needed no new stream entry. A lobby where everyone is seated at once would need a pre-play phase the session does not have.

> **Recommendation:** Keep it; look at the Lobby in the live click and say if Start should do more than start the clock.

> **RESOLVED.** Ben, 2026-12-14: keep the lobby as the paused game, seated on admission, Start resumes.

*Files: `src/core/app_net.cpp`, `src/core/net_play.cpp`, `src/ui/startup_screens.cpp`*

### NR-1409 — Rivals read the first seat's survey; should each read its own nation's?
*question · raised 2026-12-14 · from Sprint 80, BL-1882 (per-seat views), 2026-12-14*

BL-1882 gave every seat its own survey. The rival layer's tile_surveyed still reads the first seat's survey, as before, so a one-seat world plays byte-identically. A side effect: only the first seat's surveying now moves rival builds; a second human's surveying no longer does.

**Why it matters.** Rivals reading the human's map was always an odd coupling. Fixing it (each rival reads its own nation's survey) changes one-seat play and moves the digests.

> **Recommendation:** Have rivals read their own nation's survey, in its own item with a re-bless; until then the coupling is to the first seat only.

> **RESOLVED.** Ben, 2026-12-14: fix now on this branch. Each rival reads its own nation's survey; one-seat play moves, so the digests are re-pinned with it.

*Files: `src/world/corp_ai.cpp`, `src/world/survey_system.cpp`*

### NR-1410 — A dropped seat's identity on rejoin, and what a leave or a desync drop hands to the AI
*question · raised 2026-12-14 · from Sprint 80, BL-1880 (dropped-seat AI), 2026-12-14*

Three readings taken by BL-1880: (1) a joiner is offered a rival-held nation first, so a brand-new joiner can take a dropped human's nation; nothing proves the rejoiner is the same person. (2) A seat that sends BYE (leaves for good) or is dropped after repeated desync is NOT handed to the scored AI; that nation stays seated with nobody playing it. (3) While held, other rivals see the nation as any rival.

**Why it matters.** The grant (AI_OPPONENT.md § 11) admits the AI only for a DISCONNECTED human. A leave is not a disconnect, so (2) follows the grant's letter but leaves an unplayed nation.

> **Recommendation:** (1) give each seat a rejoin token in the snapshot so the held nation goes back only to its holder; (2) widen the grant to cover a leave and a desync drop, which is your call.

> **RESOLVED.** Ben, 2026-12-14: (1) a rejoin token per seat, so a held nation goes back only to its holder; (2) widen the grant: a leave and a desync drop hand the nation to the rival layer. Written into AI_OPPONENT.md § 11 and MULTIPLAYER_PRINCIPLES.md § A dropped seat.

*Files: `src/core/net_session.cpp`, `src/world/spawn_seat.cpp`*

### NR-1411 — Re-pin player_seed_sweep D_land / D_settle / D_seat for the multiplayer save bumps
*question · raised 2026-12-14 · from Sprint 80, BL-1882 + BL-1880, 2026-12-14*

Both lanes bumped the save format (per-seat views, held seats). The three snapshot-byte digests fail 16/16 as a result; D_search passes. Each lane rebuilt the digest's snapshot in the old shape and got 16/16 PASS against the current pins, so play is unchanged and only the bytes moved.

**Why it matters.** A digest that hashes the snapshot bytes moves on every format bump, as the sprint 79 re-pin did.

> **Recommendation:** Re-pin once, after both merges, as a format-only re-pin.

> **RESOLVED.** Ben, 2026-12-14: "Yes, re-pin". Re-pinned once, format only, after the v116 bump (NR-1412) in player_seed_sweep.cpp.

*Files: `tools/verify/world_digest.hpp`*

### NR-1412 — Does the research the AI queued for a dropped seat carry to the human on rejoin?
*question · raised 2026-12-14 · from Sprint 80, BL-1880 cold review, 2026-12-14*

While a human is dropped, the research AI fills the nation's empty research queue, and enqueue_node can add a node plus its prerequisites. On rejoin those nodes stay at the head of the human's queue. The grant says nothing the layer queued carries as a plan.

**Why it matters.** A multi-node research chain the human did not choose spends their research after they return.

- A) On rejoin, clear the research the layer queued while it held the nation (needs one per-nation marker of where its queue began).
- B) Keep it: a queued node is an act the layer already took, like a raise order.

> **Recommendation:** A: clear it. The layer only queues into an empty queue, so everything after its first pick is its own.

> **RESOLVED.** Ben, 2026-12-14: "Clear research too" (A). The handover keeps the human's research queue with the held seat (world::rival_held_research, save v116); the rejoin drops every entry the layer added and keeps the human's in order; the pool stays. Written into MULTIPLAYER_PRINCIPLES.md § A dropped seat and AI_OPPONENT.md § 11.

*Files: `src/world/spawn_seat.cpp`, `src/world/nation_ai.cpp`*

### NR-1395 — A method research opens on top of another does not set its good's base price
*decision · raised 2026-12-12 · from BL-1891 INTERNET_BATTERIES_SOLAR build, 2026-12-12 (era goods side session)*

The building price rule (tools/session/building_price_rule.lua) prices each good off its cheapest route. The Internet methods, Lithium-Ion Cells and Battery-Electric Drones are cheaper per unit by design, so as anchors they would cut machinery 17%, alloys 18%, consumer goods 29% and drones 27%. I made a research-opened method built on another route (upgrade or variant) that draws inputs an alternate in the rule, so the opening route keeps pricing the good. No existing anchor moves (the input-free Wind Turbine stays power's anchor). recipe_margin is unchanged: its k bar is a floor, and every new method clears it.

**Why it matters.** Your note asked that later tech unlocks earn higher profit. Anchoring on the new method would hand the gain back as a lower price. PRODUCTION.md § The recipe margin anchor still says "the cheapest route"; if you keep this reading, that sentence gains the exception.

- A) Keep it: a method research opens on top of another, drawing inputs, is an alternate; the exception is written into PRODUCTION.md
- B) Anchor on the cheapest route as written, and let the new methods cut the base prices

> **Recommendation:** A: it is what makes the tech unlocks worth taking.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1396 — Batteries priced on lead-acid (10.4); the Appliance Line is a variant at 1.1
*decision · raised 2026-12-12 · from BL-1891 INTERNET_BATTERIES_SOLAR build, 2026-12-12 (era goods side session)*

Under NR-1395's reading batteries are priced at k = 1 on the open lead-acid route: 10.4. Lithium-ion then earns k = 2.2 on it. The Appliance Line is open from the start, so two checks bind it. The price rule: at the designed 1.3 it undercut the root consumer goods route (a 12% cut). chain_depth R2: an open method at the root's depth must not dominate it or be dominated by it on input cost. It is now a variant (food rations 0.75, steel 1, batteries 0.25), its basket costing the root's 9.00 to the digit at R2's reference prices, the precedent the steel frame and reinforced concrete set, and it yields 1.1 (k = 0.70). The Consumer Computers Line built on it yields 1.5, not 1.7. The Internet methods, Lithium-Ion and Battery-Electric Drones are variants, not upgrades: contact-grade computers add no chain depth (R8b).

**Why it matters.** Both are in-band calibrations off the design tables (PRODUCTION.md now reads 1.25).

- A) Keep all of it
- B) Gate the Appliance Line behind research, so neither check binds it, and restore 1.3

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1397 — Solar panels are rule-priced at 16.5
*decision · raised 2026-12-12 · from BL-1891 INTERNET_BATTERIES_SOLAR build, 2026-12-12 (era goods side session)*

Solar panels have one route, at k = 1 17.83. The Solar Panel Works would then cost over the advanced band's top, so the building rule cuts the price to 16.5 and the good joins rule_priced (anchor at k_alt), as machinery and alloys do.

**Why it matters.** In-band, by the rule as written.

- A) Keep 16.5
- B) Make the works heavy-family

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1398 — Household computers weigh 0.15 a scale point
*decision · raised 2026-12-12 · from BL-1891 INTERNET_BATTERIES_SOLAR build, 2026-12-12 (era goods side session)*

The gated household row (centres of scale 3 and up, nation holds the Internet) wants computers at 0.15, medical supplies' weight. POPULATION.md says rung volumes are measured against the recipe-margin anchor; no measurement exists yet for a rung that opens mid-campaign.

**Why it matters.** A first cut, not a measurement. It moves nothing at the 1960 start: no nation holds Packet Networks then.

- A) Keep 0.15 until a rung census measures it
- B) Set another first cut

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1399 — chain_depth R1 reads the play list: a good research alone makes counts as obtainable
*decision · raised 2026-12-12 · from BL-1891 INTERNET_BATTERIES_SOLAR build, 2026-12-12 (era goods side session)*

chain_depth R1 (no orphan resources) walked only the opening roster, so solar panels, which only the Wind Power method makes and only the Solar Array draws, read as unobtainable and unwanted. Every later era good (intelligence, helium-3, the quantum chain) stands on research-gated recipes alone, so the rule would refuse the design itself. I made R1 read the play list (opening plus research-opened recipes). A good still needs a real producer and a real consumer; the goods that stand on gated recipes alone are printed on two census lines, so the widening is never silent. Depth (R8, R1b bands) still reads the opening roster.

**Why it matters.** Every later era-goods wave depends on it; B means one exemption row per gated good.

- A) Keep it: R1 reads the play list, with the census lines
- B) Keep R1 on the opening roster and add a tracked exemption per research-only good

> **Recommendation:** A

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1400 — The Early Space tree opens recipes by unlock_recipe, not by mechanic keys
*decision · raised 2026-12-12 · from BL-1892 INTELLIGENCE_APPLIED_AI build, 2026-12-12 (era goods side session)*

The design I wrote this morning opened the goods branches' methods through mechanic keys, as Electrolysis Plants opens its recipe. Built that way, every Applied AI method sits on the OPENING list: offered at every Build door, placeable by generation, and judged by chain_depth R2 as dominated by its cheaper base. I instead taught nation_tech to fold the Early Space tree's unlock_recipe rows into the one recipe list (recipe_unlocked reads an ES node from the ES held set). The sixteen recipes are research_opened, as every Digitisation method is. EARLY_SPACE_TREE.md and PRODUCTION.md now say so; the goods keys left the key table, but the fusion drive's stays.

**Why it matters.** It is a small code widening (one bool on the unlock row, one branch in recipe_unlocked), but it is the path all of wave 4's goods will use too.

- A) Keep unlock_recipe for both trees
- B) Return to mechanic keys and exempt keyed methods from R2

> **Recommendation:** A: one way to open a method, and generation never places a research method.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1401 — Chain depth places a good only research makes (it was a raw at depth 0)
*decision · raised 2026-12-12 · from BL-1892 INTELLIGENCE_APPLIED_AI build, 2026-12-12 (era goods side session)*

recipe_registry::rebuild_depth settled over the opening list only, so a good no opening method makes (solar panels, now intelligence) seeded as a RAW at depth 0. R8b then judged every Applied AI method level with its base. A second pass now settles, over the play list, only the goods the opening list left unreached; a good the opening list settled keeps its depth. Solar panels move from depth 0 to their real depth; no other good moves.

**Why it matters.** depth_of feeds market_saturation and the BL-428 build gate, so solar panels' new depth is a (small) world mover. Generation's own chain is untouched by construction.

- A) Keep the second pass
- B) Leave depth on the opening list, and have R8b read a play-list depth of its own

> **Recommendation:** A: a raw is a good nothing makes, and these are made.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1402 — Intelligence priced 11.3 by the building rule; six AI methods are variants
*decision · raised 2026-12-12 · from BL-1892 INTELLIGENCE_APPLIED_AI build, 2026-12-12 (era goods side session)*

Intelligence is rule-priced as an advanced-family good: the Data Centre earns twice the band's top at 11.3 (k = 1 would ask 20). Each Applied AI method is an alternate, so no base price moves. Six methods cannot be deeper than their base, since the base already draws a depth-2 input: the Steel Mill's builds on the plain mill (an upgrade), and the Consumer, Pharmaceutical, Food, Ordnance and Spacecraft methods are variants (level, chain_depth R8b). PRODUCTION.md's Applied AI rows name which are which. recipe_margin M2 (the fixed-cost floor, W=0.5) gains two reds in the industrial band, 8 to 10: silicon_ai (-0.12) and clean_water_ai (-0.44). Their base methods already sit at the floor (silicon -0.00, clean_water -0.20); the +0.1 worker draw and the intelligence input push the AI method under. Not tuned: the call is whether the Applied AI uplift (x1.3 output) should be larger for thin-margin goods, or whether these two stay red like their bases.

**Why it matters.** In-band calibration and tagging; the margins all clear the anchor.

- A) Keep
- B) Price intelligence at k = 1 (20) as a basic-family good

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1403 — Three late-chain methods re-tagged by the depth test
*decision · raised 2026-12-12 · from BL-1893 LATE_EARLY_SPACE_CHAIN build, 2026-12-12 (era goods side session)*

PRODUCTION.md says each spreading method is an upgrade of the building's deepest method. Three cannot be: chain_depth R8b requires an upgrade to be deeper than its base. Crystal-Wafer computers: orbital crystals have no recipe, so the registry reads them as raw and the method sits level with `computers` (depth 1); it now upgrades the root `computers_contact_grade`, so a mill already on silicon computers cannot step to it. Storage Solar Array: batteries are no deeper than solar panels (depth 2); it now upgrades `wind_turbine`, so a Solar Array cannot step to it. Nanocomposite Assembly: nanomaterials sit at depth 2 like computers; it is a variant of `spacecraft_components`, switching both ways. PRODUCTION.md now states the rule (the depth test decides the tag) and names each base.

**Why it matters.** Which plants can step to the late methods. A Solar Array or silicon Computer Works stays on its method.

- A) Keep the re-tags
- B) Teach the depth registry station-made goods (crystals one step past silicon), restoring Crystal-Wafer as an upgrade of `computers`
- C) Allow an upgrade level with its base (weakens R8b; not recommended)

> **Recommendation:** A, with B as a follow-up if Crystal-Wafer should reach silicon mills.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built. The B follow-up (depth registry learns station-made goods) is not taken.

### NR-1404 — Crystal-Wafer opened by Industrial Robotics; fusion drive key unwired
*decision · raised 2026-12-12 · from BL-1893 LATE_EARLY_SPACE_CHAIN build, 2026-12-12 (era goods side session)*

Two tree calls in wave 4. (1) The design left Crystal-Wafer computers 'open' once crystals exist. An open research_opened method fails nation_tech T2y (every such method needs a naming node), so Digitisation's Industrial Robotics (DG-PR-PC-C) now opens it, and its advantage text says so. Crystals still need a station, so the gate is the station, not the node. (2) EARLY_SPACE_TREE.md's key table names `space_drive_fusion` on Helium-3 Fusion; the store carries it as an unread 'fusion drive' row. No code reads a drive key, so fusion drives do nothing yet.

**Why it matters.** Where Crystal-Wafer sits in the research order; whether fusion drives need a backlog item.

- A) Keep both; file fusion drives as work when space fleets want Δv tiers
- B) Move Crystal-Wafer to an Early Space node (Microgravity Crystals)

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built. Fusion drives wait for work when space fleets want delta-v tiers.

### NR-1405 — Late-chain prices: orbital crystals 12.9, helium-3 12.25 over the basic band
*decision · raised 2026-12-12 · from BL-1893 LATE_EARLY_SPACE_CHAIN build, 2026-12-12 (era goods side session)*

Prices set by building_price_rule.lua, every cut at 0%. Superconductors 19.70, nanomaterials 13.53, quantum processors 37.52 and fusion cells 23.81 are rule-priced (advanced family). Helium-3 is basic-family at k = 1: 20 regolith per unit makes the plant dear (cost 1269, credits 1134.83), above the basic band's usual cost. Orbital crystals have no ground recipe; 12.9 is a third of the 38.7 the Microgravity factory's sale was tuned on (space_effects F1 now prices the lot at 38.7), so a station's crystal sale earns what its computers sale did. recipe_margin M2 industrial reds go 10 to 11 (solar_array_storage, like solar_array).

**Why it matters.** In-band calibration; the anchor margins all clear.

- A) Keep
- B) Price crystals at the factory's own 38.7

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1406 — Antimatter placeholder: locked by its key, priced 2061, two chain_depth reads
*decision · raised 2026-12-13 · from BL-1894 ANTIMATTER_PLACEHOLDER build, 2026-12-13 (era goods side session)*

The Antimatter Works names `antimatter_containment`; no node of either tree carries it, and `nation_has_mechanic` reads an unnamed key closed, so no ground may place, run or switch to it. It is NOT research_opened: no node names it (nation_tech T2y), and the key is the lock. Price 2061.33 is the building rule run on the locked works: the band-top price at which an Antimatter Works costs 1200. chain_depth gains a placeholder table that checks its own claim (every recipe making the good names a key no node carries), and R1b now skips a recipe so locked, since it can never run; without that, the locked works made fusion cells read as wanted in the opening list.

**Why it matters.** Whether the R1b skip is the right reading, and whether antimatter should carry a price before Era 3 exists.

- A) Keep
- B) Leave antimatter unpriced until Era 3 (fails recipe_margin R5: every in-band input and output must be priced)

> **Recommendation:** A.

> **RESOLVED.** Ben (2026-12-13, era goods call form): option A, as built.

### NR-1391 — Qualification opening score: a fifth of the ceiling plus half the ceiling times the history fraction
*decision · raised 2026-12-13 · from BL-1885 (qualification ladder), Ben 2026-12-13: start relatively high, scaled by history*

Ben asked that the opening score start relatively high and scale with history, without a number. I set the opening to (0.2 + 0.5 x history fraction) x 3 x workforce: a never-industrialised nation opens at 20% of the ceiling, an early industrialiser at up to 70%. The range brackets the 20/35/50% levels offered in the form. Constants k_qualification_open_floor and k_qualification_open_history in economy_system.hpp.

**Why it matters.** The qualification fraction (heads plus unoccupied score, over the workforce) follows the score, and growth, the upper rungs and road ranking read the fraction. A floor of 0.2 x 3 = 0.6 workforce puts a raw nation at a fraction near 0.6; most nations seed at history fraction 0.05, so most open near 0.67.

- A) Keep 0.2 / 0.5 and accept slower growth: every nation reads as part-industrialised
- B) Lower floor so raw nations open clearly below industrialised ones (e.g. 0.05 / 0.6)
- C) Keep the high score but have growth read the history-seeded fraction or employed heads only, not the unoccupied score
- D) Something else

> **Recommendation:** C or B: the demographic transition was anchored on a 1960 fraction near 0.05 for most nations; a high opening score should not quietly halve every nation's birth rate.

> **RESOLVED.** Ben: "Lower the floor" (option B, 0.05 / 0.6). Written into POPULATION.md section Qualification. Measured after, 16 seeds x 36 months: fraction p10 0.22, p50 0.24, p90 1.0 (21% at 1.0); 0 nations short; market gates pass pooled (G1 81.9, G1t50 83.0, G1b 2.9, G2 164.8, G3 99.8). Shape probe vs base still moves all 16 seeds, about half as far as 0.2 / 0.5: cities seed 3 17 to 10, seed 13 229 to 198; centre population down 1-3%. The median nation grows near 2.3%/yr instead of 2.9%.

### NR-1431 — The home world under the import rule: nobody makes stone or timber
*decision · raised 2026-12-15 · from BL-1921 (real off-world demand)*

Ben ruled that every body, home included, imports only goods being made on it. In the home world traced, no quarry and no timber camp stands: both goods come only from imports. A quarry costs timber and a timber camp costs stone, so with imports gone neither can be built, ports and Marketplaces fall short of upkeep, and no trade ran in play ticks 1-50 on all four seeds read (0, 28, 46, 12). Processors running at handoff fell from 91.3% to 73.9%. The rule ships for every body but home, behind a dial, until this is answered.

**Why it matters.** The ruled design is not fully in force until the home world can stand on its own makers.

- A) Generation founds quarries and timber camps on the home world, so the rule can cover it
- B) Leave home imports as they are and keep the rule for other bodies

> **Recommendation:** A, once the trial's reading is in.

> **RESOLVED.** Ben, 2026-12-16: B for now - leave home imports as they are. The rule covers every other body. Founding home quarries and timber camps in generation was offered as the larger fix and not taken; the trial branch rocket/home-makers-trial is not for merge.

*Files: `src/world/import_rule.cpp`, `docs/economy/MARKETS.md`*

### NR-1432 — May rivals order food and water to their own off-world bases?
*decision · raised 2026-12-15 · from BL-1927 (rivals use rockets)*

The grant of 2026-12-15 keeps standing orders for the player. Trade rockets carry only what pays, and a small base's food is seldom worth a trip. In the staged seed 0 reading the one base a rival founded was gone within ten years; starvation is the likely cause and is not traced.

**Why it matters.** Without a way to supply a base, rivals' bases are unlikely to last.

- A) Grant it: a rival may set standing orders for life support to its own bases, nothing else
- B) Leave it: rivals' bases live on what trade happens to bring

> **Recommendation:** A.

> **RESOLVED.** Ben, 2026-12-15: A - yes, food and water. Granted in AI_OPPONENT.md § 11 and built as BL-1929 (rival base supply). A dropped human's orders are left as they stand.

*Files: `src/world/nation_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1433 — Verify reads for the rocket and Lander surfaces
*decision · raised 2026-12-15 · from BL-1925, BL-1926 (rocket trade UI, Launch Lander)*

New verify-only calls, each reporting what a surface draws or staging a fixture. Reads: verify.rocket_pad, rocket_trade, rocket_marks; cargo / wait / lands on convoy_journeys; topup on tile_card; Launch Lander's presses and site rows on fleet_card and base_card. Staging: rocket_trade_fixture, rocket_far_staffed, stage_rocket_loss, and the rocket flag on seed_convoy. Scroll and fold names market_rockets, building_money, rocket_trip.

**Why it matters.** Standing rules: a verify read outside the dated grants is raised, never assumed.

- A) Grant the set
- B) Name any to remove

> **Recommendation:** A.

> **RESOLVED.** Ben, 2026-12-16: A - approved. Written as the fifteenth grant in .claude/rules/io-standing-rules.md.

*Files: `src/core/verify_api.cpp`, `.claude/rules/io-standing-rules.md`*

### NR-1434 — May a rival step a mine back to Hand
*question · raised 2026-12-16 · from BL-1867, 2026-12-16 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

The extraction step is now free and goes both ways. The 2026-12-11 grant lets a rival take a legal step on its own sites, but it was given when the only step was forward. Built: rivals step forward free, never back.

**Why it matters.** A rival whose engines turn dear keeps paying for them. The loss is bounded, because a site never falls below its hand rate, but its inputs can cost more than they add.

- A) Allow the step back, priced the same way: when the hand method earns more
- B) Keep rivals forward only

> **Recommendation:** A, with a margin between the two so a mine does not flip each month.

> **RESOLVED.** Ben: "Yes, with a margin" (option A). Written into AI_OPPONENT.md section 11. Superseded the next day by the BL-1931 (building tiers) ruling: no building changes its method, so there is no step back to take.

### NR-1435 — Should a works' upgrades be free and reversible too
*question · raised 2026-12-16 · from BL-1867, 2026-12-16 (claude/extraction-methods-b67cf9; ids may be renumbered at the merge)*

Your change was read as the extraction methods you had just tried. A works' upgrade (Bessemer Converter, Computerised Mill) still costs 16.67 a building, locks for a month and does not go back. Variants still cost 4.

**Why it matters.** The two kinds of method now sit in the same dropdown under different rules. Freeing the works too also moves every rival's retooling.

- A) Keep the works' price and one way
- B) Free and reversible everywhere

> **Recommendation:** A: a works' deeper method is a real investment, and the label shows the price before the press.

> **RESOLVED.** Ben, 2026-12-17: neither - upgrades leave the recipe selection. "Upgrades generally should require building a new (more expensive) building, which is discounted if the previous level is present on the tile", then "let's make variants different buildings". No building changes its method; an upgrade is built over the tier below at 1.5x with a trade-in. Written into PRODUCTION.md § Upgrades are buildings and AI_OPPONENT.md § 11; built as BL-1931 (building tiers).

### NR-1445 — SHQ: a nation that holds no market centre has no SHQ, so nothing feeds its army
*question · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

An SHQ stands only where a nation holds a market centre. On seed 0, 22 of 41 nations hold none; 34 units in 22 nations had no SHQ to draw from. Before the SHQ, their units bought rations off the shelf of whatever market their tile cleared against, usually a neighbour's. Now they draw nothing, so they starve from the handoff, and they cannot hire or refit kit either. The build follows the doc and gives them nothing.

**Why it matters.** Most minor nations, and every nation that loses its last centre in a war, end up with an unfed army. Measured with no capital SHQ: those units starved from the handoff.

- A) A nation with no centre of its own gets one SHQ at the market its capital clears against (its own, private, lost if the capital falls)
- B) Keep: no centre, no supply - holding a market centre becomes a condition of keeping an army
- C) A nation with no SHQ buys its military goods off the shelf, as before (an exception to the only-source rule)

> **Recommendation:** A. It keeps the SHQ the only source and gives every nation one, at the cost of an SHQ that does not stand on its owner's own centre.

> **RESOLVED.** Ben, 2026-12-18: "Nations with no market centre should use their capital as the SHQ location." Built: an SHQ keyed by the capital tile, buying on the market the capital clears against; once the nation holds a centre it buys nothing more and closes when drawn empty (NR-1447), and is lost with the capital. Written into MARKETS.md § The one held stock.

*Files: `src/world/shq.cpp`, `docs/economy/MARKETS.md`*

### NR-1446 — SHQ: a nation with no free treasury buys no rations, and its garrisons starve
*question · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

The intake spends only the strategic_reserve line: the treasury above the reserve fraction, times the line's weight. A nation with nothing above its reserve gets a line of 0, so its SHQs buy nothing. Before the SHQ its units bought rations off the shelf with no purse check (NR-1438: nations opened in debt that way). Measured over ticks 1-50 after the handoff (carried_supplies_census, four seeds, base d11cf169a -> this branch): units starved to death 30->43, 29->36, 20->31, 38->51 (117->161, +38%); 163 after the capital-route fix; men alive at tick 60 31984->17252, 23242->15182, 8114->4000, 15769->17161. On seed 0 every hungry unit by month 12 belongs to a nation whose SHQs hold no rations, and every no-purse bind is the line, never the treasury.

**Why it matters.** The design makes army food money-backed, as written. Its cost is minor nations' garrisons starving in peace where they once ran into debt. That is a real change to the opening, and it is the player's neighbours who lose men.

- A) Keep: an army a nation cannot pay for starves (the honest constraint; minors trim garrisons through starvation)
- B) Rations, and only rations, may be bought into debt up to one month of the army's draw (the old behaviour, bounded)
- C) Raise the strategic_reserve line's default weight for nations with an army, so the line covers its ration draw before other lines
- D) Garrisons to income trims further at the handoff, so no minor opens with an army its free treasury cannot feed

> **Recommendation:** D, if the trim already exists for this purpose; else A. B reopens the debt path NR-1438 flags, and C is a handicap-shaped term inside the budget.

> **RESOLVED.** Ben, 2026-12-18 (relayed by the session that started this one): "Make both fixes". Option D built: `size_garrisons_to_income` also cuts a minor's garrisons to the most men its SHQs can buy a month's rations for (`shq_feeds`), on the strategic_reserve line at the handoff's prices. Written into MILITARY.md § Nation garrisons. THE DIAGNOSIS ABOVE WAS WRONG IN PART: most of the men lost beyond the base were the majors', and the cause was this build's own buying order - the line went on the fleet's fuel before the army's rations. The intake now buys rations first. What still starves men is the market: an empty ration shelf or a price over the cap, never the line.

*Files: `src/world/shq.cpp`, `docs/economy/MARKETS.md`, `docs/politics/NATIONS.md`*

### NR-1447 — SHQ: a capital SHQ's stock is lost when its nation takes its first market centre
*question · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, cold review, 2026-12-18*

A capital SHQ stands only while its nation holds no market centre (NR-1445). The moment the nation founds or captures one, sync_shqs erases the capital SHQ and its stock, and the new centre's SHQ opens empty. So a minor that wins its first centre in a war, or founds one, loses its whole reserve. MARKETS.md says capture destroys a stockpile; it does not say the captor loses its own.

**Why it matters.** Growing or winning reads as a punishment, and the minors who hold capital SHQs are the nations most likely to be short already (NR-1446).

- A) Keep: the capital SHQ is a stopgap and its stock goes when it does.
- B) Move the stock to the new centre's SHQ (one exception to stock never moving between SHQs).
- C) Keep the capital SHQ standing beside the new centre's until it is drawn empty, then erase it.

> **Recommendation:** C: no stock moves and nothing is lost, and the draw already takes the nearest SHQ holding a good. Built as A until ruled.

> **RESOLVED.** Ben, 2026-12-18 (relayed by the session that started this one): "Make both fixes". Option C built: the capital SHQ stands beside the new centre's, buys nothing and takes no setting, and closes once drawn empty (`shq_closing`); losing the capital still destroys the stock. Written into MARKETS.md § The one held stock. Worth knowing: the kit reserve (12 small arms, 8 armoured vehicles, 6 artillery pieces) is only drawn by units of those classes, so a closing SHQ can stand a long time.

*Files: `src/world/shq.cpp`, `docs/economy/MARKETS.md`*

### NR-1448 — SHQ: a minor that can feed nobody opens with no army, which overturns the 20-man token
*question · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

Two rulings meet. 2026-11-09: a minor with no income keeps a 20-man token garrison at its capital. 2026-12-18 (NR-1446): an opening army is sized to what it can be fed. Built to the newer one: a minor whose SHQs cannot buy a month of food for 20 men opens with no army.

**Why it matters.** Over seeds 0, 12, 28 and 46, 85 of 140 nations (all minors) open with no army; on the base none do. With the token kept none do, but 72,157 men starve over 60 months instead of 47,177, and by month 60 about as many nations are without an army either way (118 of 140 with the token, 116 without it; 117 on the base). Men alive at month 60: 71,250 with the token, 72,562 without.

- A) Keep as built: a nation that can feed nobody opens with nobody.
- B) Keep the unfed token: `nation_garrison_params::token_needs_food = false`.

> **Recommendation:** A. The token starves within the year anyway, so it only delays the same map. BL-1932 (WALK_LAYS_FARMS) is the better lever: it cuts the armless openings to 61 in trial. B if an undefended neighbour on day one reads badly.

> **RESOLVED.** Ben, 2026-12-21: A - keep as built. A nation that can feed nobody opens with nobody (a minor's fixed 4,000-man kit army is not cut by it).

*Files: `src/world/nation_generation.hpp`, `src/world/nation_generation.cpp`, `docs/military/MILITARY.md`*

### NR-1449 — SHQ: three calls taken in the intake and the trim
*decision taken on your behalf · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18*

1) The month's line buys rations at every SHQ first, then fuel, ordnance and kit. 2) An SHQ buys through the settle on the nation's whole uncommitted treasury less the garrison wage, not only on the settle's surplus, which is a cap on building. 3) The trim reads the price and the purse, never the shelf: a nation that could pay but whose market has no rations keeps its army.

**Why it matters.** Call 1 removed the majors' starvation the first build caused (45,926 men over the four seeds before it, 3,566 after; 11,058 on the base). Call 3 leaves the remaining starvation to ration supply: at the first live month on seed 0, 11 SHQs meet an empty or short shelf and 3 a price over the cap, and none lacks money.

- A) Keep all three.
- B) Also cut the opening army to what the shelf holds.

> **Recommendation:** A. The shelf at one moment is a noisy reading, and scarce rations are the market's to fix.

> **RESOLVED.** Ben, 2026-12-21: A - keep all three calls.

*Files: `src/world/shq.cpp`, `src/world/nation_generation.cpp`, `docs/economy/MARKETS.md`*

### NR-1450 — SHQ: a nation cut to what it can feed may hire the army straight back
*question · raised 2026-12-18 · from BL-1868 (MILITARY_STANDING_WANTS) build, 2026-12-18, cold review*

A rival's hiring (`score_nation_force`) reads income and surplus, never whether its SHQs can feed the men. A minor whose army was cut for food is under its income target by definition, so it hires when it has a base, the kit and the credits.

**Why it matters.** The trim is undone in play. Over 60 months minors raised or refilled 15,832 men on the four seeds, and most minors still end without an army.

- A) Keep: hiring an army it cannot feed is the nation's mistake to make.
- B) The scorer hires only what `shq_feeds` passes. This changes a rival's decision, so it needs Ben's word.

> **Recommendation:** B, as its own item.

> **RESOLVED.** Ben, 2026-12-21: B - a rival hires only what it can feed, as its own item: BL-1955 (FEED_BEFORE_HIRE); AI_OPPONENT.md § 11.

*Files: `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`*

### NR-1451 — The walk spends half its charters on stone and timber and gets neither
*question · raised 2026-12-18 · from BL-1932 (WALK_LAYS_FARMS) trace, 2026-12-18*

CORPORATION_GENERATION.md § Pass 6 says a charter for any raw but water and produce digs the richest deposit in reach. Since 2026-11-27 a site mines its target alone. So a charter bought for stone digs iron or fibre, stone stays short, and the walk buys it again. On seeds 0, 12, 28 and 46, 176 of 348 firm charters were for stone or timber; they laid 3 stone or timber sites for them, and mostly iron ore and fibre instead.

**Why it matters.** Minors open on iron mines nobody buys from. Trialled with the farm fix: minors' men alive at month 60 10,739 without this, 51,359 with it (2,118 today).

- A) Every raw charter digs the good it was bought for.
- B) Keep the richest-deposit rule, and stop counting stone and timber as short once the repair line lays them.

> **Recommendation:** A. The old rule rested on a site yielding every deposit on its tile, which ended on 2026-11-27.

> **RESOLVED.** Ben, 2026-12-18: "Build it", on the fix where every mine and farm digs the good it was bought for: A, at every site of the charter. Built as BL-1932 (WALK_LAYS_FARMS); CORPORATION_GENERATION.md § Pass 6 carries the rule.

*Files: `src/world/corporation_generation.cpp`, `docs/generation/CORPORATION_GENERATION.md`*

### NR-1452 — How is an army on another body fed from the one stockpile at the capital?
*question · raised 2026-12-19 · from BL-1942 (ONE_SHQ_AT_CAPITAL) build, 2026-12-19*

With an SHQ at each market centre, a unit on another body drew on the one at its nation's centre there. With one stockpile at the capital, nothing stands on that body. Built to keep the same units fed: the stock serves any body where the nation holds a market centre, the unit pays the haul from that centre, and the crossing between bodies costs nothing.

**Why it matters.** Supplying an army on another body is free of rockets and cannot be interdicted, while every other good sent there goes by rocket.

- A) Keep as built for now.
- B) Military goods travel by rocket to a pad there, as other cargo does, and wait at the base.

> **Recommendation:** A now, B as its own item when off-world war is worked on.

> **RESOLVED.** Ben, 2026-12-21: "Separate SHQs on other worlds' capitals (goods go by rocket)." Filed as BL-1956 (SHQ_PER_WORLD); MARKETS.md § The one held stock.

*Files: `src/world/shq.cpp`, `docs/economy/MARKETS.md`*

### NR-1453 — The starved-factory gate reads 5.3% against its 5% limit on the curated worlds
*question · raised 2026-12-20 · from BL-1942 (ONE_SHQ_AT_CAPITAL) gate run, 2026-12-20*

market_viability full tier, 16 curated seeds: input-starved processors at handoff 142/2703 (5.3%) with the one stockpile, 133/2711 (4.9%) on f1917099c; every other row passes. The extra plants make civilian goods, short of silica, coal, copper ore or farm produce, in clusters of one to four on one site. On 16 fresh seeds (101-116) the same row fell, 56/2445 (2.3%) to 48/2448 (2.0%). Over all 32 worlds it is 189/5156 against 190/5151.

**Why it matters.** The gate fails as written, and only Ben moves its limit. The fresh seeds say the worlds reshuffled rather than that the stockpile starves anyone; two curated worlds (92 and 22) carry 91 of the 142.

- A) Accept this reading; leave the limit at 5%.
- B) Hold the change until the curated worlds read under 5%.

> **Recommendation:** A.

> **RESOLVED.** Closed by work Ben asked for rather than by accepting the reading: BL-1947 (SETTLE_RESTART_FUNDS) and BL-1945 (MINOR_KIT_AND_ARMY) bring the row to 1.2% on the curated worlds and 0.3% on seeds 101-116. The limit stays at 5%.

*Files: `tools/verify/market_viability.cpp`*

### NR-1454 — A military base can recruit a small town down to nobody
*question · raised 2026-12-20 · from BL-1945 (minors open on a small kit and 4,000 men)*

A land base takes 1,000 recruits a quarter from the centres in its province, with nothing held back. One minor in the stockpile harness world opened on a town of 10,000 and stood at 0 after thirty months: no labour, and a centre at 0 never regrows.

**Why it matters.** Every minor opens with a capital base, so one on a small town can empty it by recruiting in about two and a half years. It also made the educated share 0 of 0, which the save refuses; that part is fixed (no workers reads 0).

- A) Stop recruiting at a share of the town, so a base takes only what growth replaces
- B) Stop at a floor, such as the village rung
- C) Leave it: a nation may spend its people

> **Recommendation:** A. It keeps a small nation small without killing it, and big ones never notice.

> **RESOLVED.** Ben, 2026-12-20: "Bases should draw from the entire pool at a proportional rate... Rather than limiting by a portion of production, we should limit by a portion of total population, and then we can only draw up to that limit." Built as BL-1949 (MANPOWER_BY_POPULATION): MILITARY.md § Recruits.

*Files: `src/world/recruits.cpp`*

### NR-1463 — Should rivals see what your forces' technology is worth?
*question · raised 2026-12-28 · from BL-1966 (dead techs, first half), 2026-12-28*

Strength technologies now scale battles, wings and ships, but not the strength figure rivals sum over an enemy's units when they weigh a war. A rival facing a researched army therefore underrates it, and the player reading a rival's unit sees it without technology too.

**Why it matters.** Adding it would let rivals read private research and changes how they pick wars, which needs a grant (AI_OPPONENT.md section 11).

- A) Leave technology out of the figure.
- B) Let every nation see it in the figure, player and rival alike.
- C) Rivals count only their own technology.

> **Recommendation:** A for now; C is the natural next step if rivals look too timid or too bold.

> **RESOLVED.** Ben, 2026-12-29: B, changing the same day's first answer (A, keep it hidden) - 'Military strength should be publicly visible alongside number of units in the nation ledger - this should be an estimate of the strength of forces, so it includes technology.' The Diplomacy ledger shows units and strength for any nation, and a rival weighs a war on the same strength. Taken on his behalf: air wings and ships are listed apart, by number with their worth on the hover; a rival's front pushes inside a war still read strength without technology; a rival's unit card carries no technology term.

*Files: `docs/military/MILITARY.md`, `docs/ai/AI_OPPONENT.md`*

### NR-1465 — Three quests ask for full staffing, which the player cannot order
*question · raised 2026-12-29 · from BL-1968 (nation deed record), 2026-12-29*

Strategic Reserve, Domestic Chips and Propellant at Scale count months at 100% workforce. The game moves the workforce target itself, one 25% step a quarter toward the best profit, and the player has no control over it. One step down in month 23 starts a 24-month count again. How often that happens to a Computer Works or a Propellant Plant is not known: in ten years over two seeds, no rival built either. For mines it is rare: 47 of 73 nations met Strategic Reserve at 100%, and 49 would have at any target.

**Why it matters.** A goal the player cannot act on reads as luck. Three of the five quests work this way, and four of the five will open the next age.

- A) Fully staffed means every worker the building asks for came, whatever its target. The player acts on it by where and how much it builds.
- B) Keep 100%, and let a building the player marks hold full staffing at a loss.
- C) Keep 100% as built, and judge it in play.

> **Recommendation:** A. It keeps the staffing goal, leaves the player something to do, and barely moves the mines count.

> **RESOLVED.** Ben, 2026-12-29: A - 'Yes, any level'. A building is fully staffed when every worker it asks for came, whatever its workforce target; one asking for none is not.

*Files: `docs/economy/tech/DIGITISATION_TREE.md`, `src/world/nation_deeds.cpp`*

### NR-1467 — Letting rivals build Computer Works costs them their space programme
*question · raised 2026-12-29 · from BL-1979 (demand test scale), 2026-12-29*

With the demand test corrected, 13 and 12 rivals meet Domestic Chips by 1995 on seeds 0 and 46, up from none. But they spend their money on plants, and a rival builds a Launchpad only with twice its cost in hand. Launchpads by 1995 fall from 13 and 12 to 2 and 2, and plants running at month 50 read 77.7% against your 80.1% target. A tighter cap on overfilling a market did not bring the Launchpads back.

**Why it matters.** Rivals need both to have any chance at four quests. The fix is built and held on its own branch.

- A) Let a rival with Rocketry and no Launchpad set money aside for one before building more plants. This is new rival behaviour, so it is yours to grant. It is untested, and the month-50 target must be read again with it.
- B) Take the fix alone, with a much later rival space race and a lower month-50 target.
- C) Leave the test as it is: rivals reach space but build almost no computers.

> **Recommendation:** A.

> **RESOLVED.** Ben, 2026-12-29: A - 'Yes, let them save'. Launchpads by 1995 are back to 14 and 19 with Computer Works kept. The month-50 target is still missed; that question is NR-1468.

*Files: `src/world/corp_ai.cpp`, `docs/ai/AI_OPPONENT.md`, `docs/research/TECH_AGES_PLAN.md`*

### NR-1468 — Plants running at month 50 now read 77.7% against your 80.1% target
*question · raised 2026-12-29 · from BL-1979 (demand test scale) and BL-1980 (rival saves for its Launchpad), 2026-12-29*

Rivals build more plants early on: at month 50, 3,201 of 4,122 run, against 2,790 of 3,467 before. More run in total, but a smaller share. Saving does not change this, because no rival is saving that early. Every other gate passes; G3 fell from 94.7% to 88.9% (target 70%). Separately, 22 of 57 saves ran past 36 months, and 12 of those built no Launchpad. CAUSE (2026-12-29): food plants. Rivals rush markets short of food; food falls below two thirds of its base price, farm produce nearly doubles, and the weakest plants close after a year of losses. Two stricter checks read 78.3% and 76.6%, so neither helps. TRIED (2026-12-29), option A, with plants building and queued counted. Price forecast alone: 78.7%, 3,207 of 4,073 running; by 1995, seeds 0 and 46, Domestic Chips 8 and 7 (10 and 11 without it), rivals with four quests 3 and 2 (3 and 3). Also asking a 35% profit margin: 79.8%, but Chips 0 and 3 and no rival with four quests. No setting passes month 50 and keeps the quests.

**Why it matters.** The branch is not merged. The gate stays red until this is settled. The forecast is held on claude/price-ahead (cad423424), its full gates not run at that setting.

- A) Leave the forecast out and lower the month-50 target to 77%. The quests stay as they are.
- B) Take the forecast with no margin and lower the target to 78%. One point more plants run; rivals reach slightly fewer quests.
- C) Take it with the 35% margin and lower the target to 79%. Rivals almost stop building Computer Works.

> **Recommendation:** A. The forecast is worth one point and costs some Computer Works. B if you want queued plants priced in regardless.

> **RESOLVED.** Ben, 2026-12-31: B - 'Use the forecast'. No margin; the month-50 target is 78%. Full gates at that setting: 78.7% on the sixteen library worlds and 80.9% on sixteen unseen ones, every other gate passing.

*Files: `src/world/corp_ai.cpp`, `docs/research/TECH_AGES_PLAN.md`*

