# Project Io — Sprints

> **Generated file.** Produced by `node tools/session/render_sprints.js` from
> [`sprints.json`](sprints.json) (canonical, open sprints) and `archive/sprints-*.json`
> (completed sprints, cold). Edit the JSON, then re-run; hand edits here are overwritten.

A lightweight rhythm layered over the backlog/Delivery system: a **goal** stated at the start, a **retro** at the close comparing what landed against it. This is feedback *for Ben* — pacing and priority signal, not a new authority (backlog.json/REFINED.md/DEVLOG stay the source of truth for what’s actually true about an item).

Entries are one per **sprint** — a sprint is a themed span of work, not a fixed calendar week; it closes when its goal is settled (landed or deliberately descoped), not on a clock. A gap with no entry means no sprint goal was set — that’s fine, skip it rather than backfilling.

**Fully in JSON since 2026-08-24** (Ben: move sprints into JSON; archive them once complete). Drained from prose 2026-08-19; the last hand-kept surface — this file’s status table — retired 2026-08-24 after NR-598 caught it drifting. `sprints.json` holds the open/proposed/gated sprints; every completed sprint lives whole in `archive/sprints-*.json`, moved by `tools/session/archive_sprints.js`.

## Format

```
## Sprint N — theme (opened YYYY-MM-DD)

**Goal.** 1-2 sentences: the outcome this sprint is aiming for, referencing backlog item ids
and/or a version goal (v0.1.1 etc.).

**Planned.** BL-ids targeted, one line each.

**Retro** (filled in at close).
- Landed: ...
- Slipped: ... (+ why — scope grew, blocked on a dependency, deprioritized)
- Feedback: anything worth Ben knowing about how the sprint actually went — a pattern, a
  misjudged estimate, a design call that needed more/less discussion than expected.
```

(The old **Runtime** line — total session time vs. items delivered — is dropped from the template. It went uncollected for seven-plus consecutive entries; see Sprint 19’s retro in the archive for the reasoning. If the pacing signal is wanted again later, derive it from commit timestamps rather than reviving an unstarted timer.)

---

**Active-sprint cap (Ben, 2026-08-23).** No more than 3 sprints open/proposed at once — enough that a session doesn’t have to weigh a long tail of undocumented parallel work.

**Sprint-number ceiling (Ben, 2026-08-24): keep sprints 18 and below.** Nothing is planned or authored past sprint 18 — narrower than the count cap above, this bounds *how far ahead* the sprint horizon is allowed to reach at all.

**Unstarted plans are DELETED, not archived (Ben, 2026-08-24).** A sprint that was only ever open/proposed and never really executed is a stale reference once dropped — closing it and keeping its prose around just to reopen the same number later isn’t worth the upkeep. On adopting the cap, 27 open/proposed sprints (plus Sprint 32, authored and dropped same-day on the ceiling above) were removed outright from `sprints.json`, freeing their numbers rather than retiring them: 20, 21, 22, 22-24 preamble, 23, 24, 25, 26-33, 26a, 26b, 27, 28, 29, 30, 31, 32, B1, B2, B3, C1, C2, C3, D2, D3, D4, N3, N4, ST1, W1. This is narrower than it looks: a sprint that actually **landed work** — even a partial or unsatisfying result (Sprint 19’s goal NOT met, P1’s rendering debt) — is a real historical fact and stays in the status table as closed. Only the never-executed ones were deleted. A freed number picked back up is authored fresh against the current docs, never resurrected under its old prose.

**Also deleted 2026-08-24, same basis:** six orphaned backlog items (BL-579–BL-584) a concurrent review-queue-purge session had filed with no sprint attached, plus Sprint 32’s own three items (BL-595–BL-597, Logistic Points / Throughput lens) — all unstarted, all removed from `backlog.json` outright rather than archived.

**Sprint 25b deleted 2026-08-24, same policy** (the Sprint 18 design form verdict): never opened, gated on a sequence (25a → 21 → 23 → 25b) whose middle numbers the purge had already freed. Its undelivered half — interception narration, the out_cuts sink — is unowned until re-filed (NR-599); the interdiction core itself landed 2026-08-21 and is unaffected.

**Sprint-number ceiling advanced to 19 (Ben, 2026-08-25: 'Open sprint 19 with these items').** The 2026-08-24 ceiling stands in spirit - author no sprint past the one Ben opens - with 19 now the horizon.

**Sprint-number ceiling advanced to 20 (Ben, 2026-08-26: 'Write this up as sprint 20').** The 2026-08-24 ceiling stands in spirit - author no sprint past the one Ben opens - with 20 now the horizon.

**Sprint-number ceiling advanced to 21 (Ben, 2026-08-26: 'A, and open it as sprint 21').** The 2026-08-24 ceiling stands in spirit - author no sprint past the one Ben opens - with 21 now the horizon. Two sprints are open (20, 21), inside the three-sprint cap.

**Sprint-number ceiling advanced to 22 (Ben, 2026-08-27, corrected 2026-08-28 00:16).** The 2026-08-24 ceiling stands in spirit - author no sprint past the one Ben opens - with 22 now the horizon. Two sprints open (21 demand, 22 UI visibility), inside the three-sprint cap. Ben has named 23 for the new UI elements he will describe once Sprint 22's improvements land, so 23 is spoken for but NOT yet authored.

**A sprint was renumbered and un-renumbered across the 2026-08-27/28 midnight; both moves are recorded because neither lost anything.** The demand sprint was moved 21 -> 22 to free the number for a UI visibility pass, then moved back at 00:16 on 2026-08-28 when Ben clarified that 'sprint 21' means the demand sprint to him. What made the round trip safe is that the demand sprint had LANDED WAVE 0 and was therefore moved WHOLE both times, never deleted under the 2026-08-24 unstarted-plans rule. The lesson worth keeping: a number is cheap to move and expensive to be wrong about, so confirm which sprint a bare number refers to before renumbering anything - the pre-move records (the DEVLOG heading, the NEEDS_REVIEW sources, the `sprint-21-wave-0` requirements batch key) all said 21, and they were right.

**The active-sprint cap is deliberately exceeded, as PROPOSED not open (Ben, 2026-08-28: "Let's make a sprint for each batch").** The 3-sprint cap counts sprints being worked; 23-27 are a decomposition of one agreed body of work, authored together so the batch boundaries are settled once rather than re-argued five times. Only one is worked at a time. If that reads as cap-breaking later, close them back down to a single sprint with a batch list — the content is the value, not the numbering.

**Sprint-number ceiling advanced to 35 (Ben, 2026-09-08: “We will open sprint 35 looking at the startup budget”).** The 2026-08-24 ceiling stands in spirit — author no sprint past the one Ben opens — with 35 now the horizon. One sprint is open, well inside the three-sprint cap. This is the first sprint authored after the same day's board clear, and it is deliberately four items: the board was emptied because too many items hung off sprint plans that should have been better planned, so the corrective is fewer items with their preconditions stated, not the same list under a new number.

**The startup-budget chain is dropped outright (Ben, 2026-09-08): “drop it — a watched wait needs no budget”.** Sprint 35 was authored that morning around the 72–73 s warm start and re-authored the same day around generation visibility. BL-813/814/815 are deleted under the 2026-08-24 unstarted-plans policy. The ruling is not that startup time stopped mattering — it is that a wait the player is WATCHING is content rather than cost, so the obligation moves from a stopwatch to whether the thing on screen is worth looking at.

## Open now

### Sprint 65 — Near space (v0.4.0)
*Gated · opened 2026-11-10 · Claude (Ben, 2026-11-10: deliver v0.4.0 and v0.5.0 in lanes)*

**Goal.** A nation reaches orbit and works the bodies near its home world: the orbital graph and slots, stations fitted like a design, satellites with roles, astronauts and signal delay; and rivals do it too. Cuts v0.4.0.

**Planned.**
- BL-1580 (ORBITAL_GRAPH)
- BL-1581 (ORBITAL_SLOTS)
- BL-1582 (LAUNCH_GATE_AND_GOODS)
- BL-1583 (STATION_MODEL)
- BL-1584 (STATION_MODULE_EFFECTS)
- BL-1585 (ASTRONAUTS)
- BL-1586 (SATELLITE_ROLES)
- BL-1587 (SIGNAL_DELAY)
- BL-1588 (SPACE_VERBS_SEAM)
- BL-1589 (RIVAL_SPACE_AI)
- BL-1590 (CIRCUMPLANETARY_SPACE_DRAW)
- BL-1591 (SPACE_LEDGER_AND_DESIGNER)
- BL-1592 (SPACE_UNLOCKS)
- BL-1593 (SPACE_SPECTATOR_CHECK)
- BL-1615 (RIVAL_SPACE_GROUNDWORK)

### Sprint 66 — Far space (v0.7.0)
*Open · opened 2026-11-10 · Claude (Ben, 2026-11-10: deliver v0.4.0 and v0.5.0 in lanes)*

**Goal.** The whole solar system with the next age's technology: designed space units and fleets, convoys as Haulers, battles, debris, bases that run like the home world, prospecting, and wars across every body. Cuts v0.5.0.

**Planned.**
- BL-1594 (SPACE_UNIT_DESIGNS)
- BL-1595 (SPACE_UNIT_MOVEMENT)
- BL-1596 (SPACE_CONVOYS_AS_HAULERS)
- BL-1597 (SPACE_BATTLES)
- BL-1598 (DEBRIS)
- BL-1599 (BLOCKADE_AND_BOMBARDMENT)
- BL-1600 (MAPPING_THEN_PROSPECTING)
- BL-1601 (OFFWORLD_BASES)
- BL-1602 (WAR_SPANS_BODIES)
- BL-1603 (FRONT_PINS)
- BL-1604 (PROPELLANT_LOOP)
- BL-1605 (SOLAR_STORMS)
- BL-1606 (SPACE_FIRSTS)
- BL-1607 (EARLY_SPACE_TREE)
- BL-1608 (RIVAL_FAR_SPACE_AI)
- BL-1609 (FLEET_UI)
- BL-1610 (BASE_AND_PROSPECT_UI)
- BL-1611 (FAR_SPACE_SPECTATOR_CHECK)
- BL-1612 (EARLY_SPACE_RESEARCHABLE)
- BL-1613 (EARLY_SPACE_RESEARCH_SURFACES)
- BL-1614 (SPACE_TRANSIT_SEGMENT)

### Sprint 67 — Launch fix and space calls
*Open · opened 2026-11-10 · Claude (Ben's form, 2026-11-10)*

**Goal.** Rivals launch: launch goods reach a pad by trade and are drawn over time as boost, with no pooling of markets. Then the far-space spectate (BL-1611) and the re-pin.

**Planned.**
- BL-1637 (LAUNCH_BOOST)
- BL-1638 (GENERATED_BODY_MASS)
- BL-1639 (RETIRE_SURVEY_PROBE)
- BL-1630 (LAUNCH_GOODS_SUPPLY)
- BL-1611 (FAR_SPACE_SPECTATOR_CHECK)

### Sprint 70 — Space you can play
*Open · opened 2026-12-02 · Claude (Ben's space playtest, 2026-12-02)*

**Goal.** A player runs an early space programme from the surfaces they already use: stations and fleets managed from the Selection element, units designed on their own canvas and raised from Military > Recruit, moons prospected province by province before a base is founded on ground the player can see, and space drawn as bodies in motion with lenses that answer.

**Planned.**
- BL-1792 (STATION_SELECTION_ELEMENT)
- BL-1793 (RIVAL_STATION_INCOGNITO)
- BL-1794 (FLEET_SELECTION_ELEMENT)
- BL-1795 (SPACE_ASSETS_ORBIT)
- BL-1796 (SPACE_LENSES_REWORK)
- BL-1797 (MOON_BASE_SITING)
- BL-1798 (PROSPECTING_REWORK)
- BL-1799 (SPACE_DESIGN_CANVAS)
- BL-1800 (SPACE_RECRUIT_TAB)
- BL-1801 (SIGNAL_DELAY_CALL)
- BL-1803 (SPACE_GOODS_MARGIN)

Ahead of it, not in it: the fix round BL-1785 (zoom slider retire), BL-1786 (space mark floor), BL-1787 (satellite fixed orbit), BL-1788 (launch boost readout), BL-1789 (space reach budget), BL-1790 (space upkeep line), BL-1791 (space playtest economy).

Later, not planned: bombardment and the later-game space conflict (playtest G44); nothing happens when rival fleets share a node in peace (C27), which is the design.

### Sprint 73 — Military close (v0.3.0)
*Open · opened 2026-12-06 · Claude (Ben, 2026-12-06: group the open backlog into versions and open lanes)*

**Goal.** The military system reads true to the player and its checks assert what the rules now say: a fuelled unit shows its tank and why a march is refused, and every military and press check fails loudly when it should.

**Planned.**
- BL-1679 (FUEL_ON_THE_STAT_GRID)
- BL-1833 (MILITARY_LEDGER_RAISE_CHECK)
- BL-1674 (STALE_PRESS_CHECKS)

Cuts v0.3.0 when the three land; v0.3.0 was judged reached on 2026-11-10 and never tagged.

### Sprint 74 — Near space close (v0.4.0)
*Open · opened 2026-12-06 · Claude (Ben, 2026-12-06: group the open backlog into versions and open lanes)*

**Goal.** A space programme runs on its own economy: rivals launch, space goods plants earn and stay busy, a moon base staffs its plants, the survey probe is gone and the design canvas opens from every door.

**Planned.**
- BL-1630 (LAUNCH_GOODS_SUPPLY)
- BL-1803 (SPACE_GOODS_MARGIN)
- BL-1806 (SPACE_HARNESS_DEBT)
- BL-1805 (SPACE_DESIGN_DOORS)
- BL-1639 (RETIRE_SURVEY_PROBE)

Takes the open tail of sprints 65 (near space), 67 (launch fix) and 70 (space you can play); they close with it at the v0.4.0 cut.

### Sprint 76 — The distributed economy (v0.5.0)
*Open · opened 2026-12-06 · Claude (Ben, 2026-12-06: close sprint 75, open the distributed economy in the same session)*

**Goal.** The economy distributes onto market centres instead of the capital: markets are founded and closed in play, a tile is served by the nearest centre of any nation by road, and Logistic Points become a credit bill on hauled quantity that depots, stations and ports cut - with no island stranded by geography.

**Planned.**
- BL-1841 (MARKETS_FOUND_AND_CLOSE)
- BL-1845 (SEEDING_BRIDGES_ISLANDS)
- BL-1842 (ROAD_TO_CENTRE)
- BL-1843 (LP_COST_MODEL)

Built on claude/sprint-75-economy-126487 after sprint 75 closed, unmerged.

A world-mover sprint: market_viability, opening_parity, world_determinism, lp_pool_harness and haulage_measure read before and after; no re-pin without Ben.

### Sprint 77 — Playtest QOL (v0.5.0)
*Open · opened 2026-12-10 · Claude (Ben, 2026-12-10: file the playtest list as sprint 77 for QOL)*

**Goal.** Twenty playtest notes become a game that explains itself and stops getting stuck: units say why they starve, builds stop deadlocking, the market reads supply and demand, and the site finder never crashes.

**Planned.**
- BL-1853 (SITE_FINDER_ROUTE_RACE)
- BL-1854 (CONSTRUCTION_SITES_S4)
- BL-1855 (RETIRE_RESEARCH_CUE)
- BL-1856 (UNITS_LOW_SUPPLY_ALERT)
- BL-1857 (BUILDING_CARD_FORECAST)
- BL-1858 (BUILDING_LEVELS)
- BL-1859 (MARKET_GRAPH_ZOOM)
- BL-1860 (GOODS_ROW_SUPPLY_DEMAND)
- BL-1861 (CENTRE_NEXT_TIER_LABEL)
- BL-1862 (ROADS_ALL_SIX_SIDES)
- BL-1863 (CONSTRUCTION_OVER_CEILING)
- BL-1864 (DEPOSIT_CARD_STICKS)
- BL-1865 (UNIT_FOOD_LEGIBLE)
- BL-1866 (UNPOWERED_ON_CARD)
- BL-1867 (ENGINES_AND_EXTRACTION_METHODS)
- BL-1868 (MILITARY_STANDING_WANTS)
- BL-1869 (ROAD_LAY_COST_3X)
- BL-1870 (FINDER_QUEUES_BEHIND_SITE)
- BL-1871 (CENTRE_TIER_BUILDING_GRANT)
- BL-1872 (TECH_FLAT_TIER_COSTS)
- BL-1873 (EARLY_SPACE_TREE_CIRCLE)
- BL-1848 (LP_BILL_PERF)

World-movers (BL-1862, BL-1863, BL-1869, BL-1871, BL-1872) read market_viability before and after; no re-pin without Ben.

### Sprint 78 — Multiplayer groundwork (v0.6.0)
*Open · opened 2026-12-11 · Claude (Ben, 2026-12-11: multiplayer as v0.6.0, worked in the multiplayer worktree and merged once done)*

**Goal.** Seats are drawn at random with a preview while generation finishes loading, and a harness proves two worlds fed one command stream stay identical, threaded passes included.

**Planned.**
- BL-1875 (MP_TWIN_SIM_HARNESS)
- BL-1876 (RANDOM_SEAT_DRAW)

Rulings: NR-1374 (slot), NR-1375 (preview while loading), NR-1376 (every player controls time). BL-1876 owes a live click.

### Sprint 79 — Multiplayer netcode (v0.6.0)
*Gated · opened 2026-12-11 · Claude (Ben, 2026-12-11: multiplayer as v0.6.0, worked in the multiplayer worktree and merged once done)*

**Goal.** Two instances play one world: N seats, host-ordered lockstep in the engine, join and resync by snapshot, desyncs caught by state hash.

**Planned.**
- BL-1874 (MP_N_SEATS)
- BL-1877 (MP_NETCODE_CORE)
- BL-1878 (MP_JOIN_AND_RESYNC)

BL-1879 (private lobby), BL-1880 (dropped-seat AI) and BL-1881 (public lobbies) follow in v0.6.0, unslotted.

## Where things stand

| Sprint | Theme | State |
|---|---|---|
| 1 | Procedural generation v1 | Closed — goal met (food cluster landed 2026-08-02, see amendment) |
| 3 | Corp AI stage B + skill harness | Closed — BL-203, BL-204 both landed |
| 4 | Communication surface (BL-205 chat log) | Mostly landed — slice 1 complete 2026-07-26/28; only the C-route remainder (§7 Stage C) stays open, unstaffed |
| 2a | Close out the v0.1.0 cut set | Closed — all four planned items landed |
| 2b | BL-210 oral-history pivot (nations/corps rewrite) | Closed — all four rungs built (BL-217, BL-208, BL-218, BL-219) |
| 5 | Era −1 history sim, 0–2000 CE (BL-271–275) | Closed 2026-08-10 — four of five landed; BL-274 and BL-317 carried to v0.3.0 |
| 6 | The release sprint | Closed — five versions tagged; every cut minor now carries a done-definition |
| 7 | The stub minors become releases | Closed — v0.1.3 and v0.1.4 cut; post-v0.1.0 swept |
| 8 | Who the player is (design only) | Closed 2026-08-10 — BL-094 rewritten as the militia, BL-350 filed, v0.3.0 roster reconciled |
| 9 | The militia takes the field | Closed 2026-08-10 — v0.1.5 cut; BL-325/BL-331 landed, BL-332 designed and re-versioned |
| 10 | The living world | Closed 2026-08-11 — the living world: real firms produce and consume; market saturation made real, not injected |
| 11 | Procurement, and the goods it is about | Closed 2026-08-11 — all three landed in build order, each verified before the next; v0.1.14 cut |
| 15 | The 0 CE refocus | Closed 2026-08-12 — epoch 0, 3× map, Era −1 sim wired in, mercenary seam designed |
| 16 | The mercenary vertical slice | Closed 2026-08-24 — all ten (BL-569..BL-578) landed in six dependency waves; the loop live-clicked end to end; v0.1.15 cut |
| 12 | v0.1.11 reconciled | Superseded 2026-08-12 by the 0 CE refocus (NR-177), never opened |
| 13 | Generation visibility, and the owed timelapse | Superseded 2026-08-12 by the 0 CE refocus (NR-177), never opened |
| 14 | v0.2.0 (the AI opponent) | Superseded 2026-08-12 by the 0 CE refocus (NR-177), never opened |
| 17 | The ancient roster becomes a ladder | Closed 2026-08-24 — all ten items (BL-585..BL-594) landed. Cut v0.1.17, done-definition written at the cut |
| 18 | The military engagement surface | Superseded — the military-surface remainder subsumed into the re-planned Sprint 16 (2026-08-23) |
| 19 | The economy tells the truth | Closed 2026-08-17 — goal NOT met. The blame moved three times and landed on supply; goldens left red and unblessed |
| 18 retro | The growth gate, and four things measurement overturned | Retro-recorded 2026-08-16 — BL-428 complete; four plausible stories overturned by measurement |
| 18b | Roster invariants | Closed 2026-08-16 — BL-432 landed; BL-435 paused 4/6; BL-436 filed |
| 25a | The draw (upkeep, ordnance, convoy seam) | Closed 2026-08-18 — 6/6; goldens left red and attributed |
| 27 | The run is retained, and its failure is falsifiable | Closed 2026-08-20 — Lane A landed: the run retained, “the sim conquers nothing” a red assertion |
| D1 | A tech can express a buff | Closed 2026-08-19 — BL-479 complete same-day, 35/35; BL-443 rider deliberately not taken (NR-296 is Ben's) |
| P1 | The province becomes a thing you can see, and then a thing worth seeing | Closed 2026-08-21 — done_when met, then overshot by five items; owed: nothing was rendered |
| N1 | The two spines, landed inert | Closed 2026-08-23 — all three landed inert; two of the three were UNSOUND and were fixed in the closing pass (NR-546, NR-547) |
| N2 | The spines move | Closed — three lanes merged; one lane’s interpretation withdrawn after adversarial verification (NR-554) |
| 17b | The shell stops fighting the map | Closed 2026-08-24 — goal met. All nine items; 93 scripts / 4 failures, all four pre-existing (NR-606). Four doc fictions found, one fixed |
| 18 | Logistic Points land with their consumers | Closed 2026-08-25 — all eight landed (BL-596..BL-603, BL-606..BL-608); Sprint 17b merged alongside; v0.1.18 uncut pending Ben |
| 26 | Re-baseline (the gate; nothing else may open first) | Subsumed — split at execution into 26a/26b, themselves deleted in the 2026-08-24 purge |
| 19 | The world reads lived-in - population foundations | Closed 2026-08-25 - thirteen of fourteen items landed (BL-610..BL-618, BL-620, BL-621, BL-623, BL-624); v0.1.19 recut after the NR-640 verdict wave |
| 20 | The books open, and the start earns its way | Closed 2026-08-26 - GOAL MET AND PROVED. Fifteen items landed; BL-634 measured Ben's own criterion and it holds. Cuts v0.1.21. |
| 21 | The other half of the economy - demand | CLOSED 2026-08-31, wave 0 only (BL-648 guard, BL-649 census). Its remaining waves are RESUMED AS SPRINT 27 on Ben's call - "unpause demand. Let's work on this for sprint 27" - re-planned against sprint 26's census measurement rather than its own original ordering. |
| 22 | UI visibility - batch 1: lenses | Closed 2026-08-28 - the lens batch reviewed and reworked; the remaining element classes become their own sprints (23-27) |
| 23 | UI visibility - batch 2: selection & hover | Closed 2026-08-28 - goal met. Twelve items across three waves; every planned item landed |
| 25 | UI visibility - batch 5: canvases & the zoom ladder | Proposed 2026-08-28 as sprint 26; RENUMBERED to 25 on 2026-08-30 when Ben retired the shell-chrome and startup batches - "Sprint 25 and 27 don't need a revisit, UI items for these are working great." SUPERSEDED 2026-09-02 on Ben's call (archive all prior sprints): never opened. The canvas review it proposed ran instead as sprints 29-30, the baked ground. |
| 24a | UI visibility - batch 3: ledgers | Closed 2026-08-29 - batch 3, the ledgers; goal met and exceeded, and four designed mechanisms found never to have run |
| 24b | UI visibility - batch 3b: the ledgers not yet read | Closed 2026-08-30 - the six unread ledgers reviewed, three rebuilt, and the batch's review queue worked through rather than filed forward. |
| 26 | The world that brakes a leader - a rival worth watching | CLOSED 2026-08-31 AT WAVE 1 on Ben's call, GOAL MET. Spectator mode works and the feed reads; the measurement that wave 1 produced then made wave 2 not worth running, and demand takes priority as sprint 27. |
| 28 | The AI that holds back - the brake, once standing means something | PROPOSED 2026-08-31 on Ben's call, taking the three sprint-26 items whose tuning is blocked on demand. NOT open: it starts when sprint 27 has given standing a meaning. SUPERSEDED 2026-09-02 on Ben's call (archive all prior sprints): never opened. BL-697 landed under sprint 26's close; BL-698 and BL-699 were cancelled with it. |
| 27 | The other half of the economy - demand, resumed | CLOSED 2026-09-02 on Ben's call (archive all prior sprints, sprint 31 opens). Both buyers and the whole operating-loss block landed; what it measured is the reason sprint 31 exists. |
| 29 | The world gets a face - detailed canvas rendering | CLOSED 2026-09-02 on Ben's call (archive all prior sprints). The ground has a mechanism: baked painterly chunks in the C-F direction, stepped zoom with bake tiers, a threaded bake, muted borders. |
| 30 | Canvas texture update | CLOSED 2026-09-02 on Ben's call (archive all prior sprints) with wave 1 landed and merged to main the same day: edges back on the ground, the land tilts at the top rungs. |
| 31 | Long-term market viability - every recipe pays at base price | CLOSED 2026-09-02 on Ben's call, stage one a SUCCESS: the field ends the standard thirty-year lapse with a majority of corps operating-positive (46 of 61, 31 of 55) where it began with four and none, debtors a tenth of the field, median balances climbing, buildings running. The growth half - valued production still declines over the run - is sprint 33. |
| 33 | Long-term market viability, the growth half - the field that keeps producing | OPENED 2026-09-02 on Ben's call as sprint 31's second half. SUPERSEDED 2026-09-08, never worked: "remove sprint 33. Let's approach the next task with a fresh mindset." Its five planned items (BL-746, BL-745, BL-738, BL-726, BL-725) were cancelled into the backlog archive the day before, when the live backlog was cleared to zero. The baseline in `notes` is the measured state the field was in when it closed, and is the one thing here still worth reading. |
| 34 | Long-term market viability, the growth half - the field that keeps producing | OPENED 2026-09-02 as sprint 33; renumbered to 34 on 2026-09-07. SUPERSEDED 2026-09-08, never worked: Ben, "remove sprint 33. Let's approach the next task with a fresh mindset" - naming this sprint under its old number. Its five planned items (BL-746, BL-745, BL-738, BL-726, BL-725) were cancelled into the backlog archive the same day. The baseline in `notes` is the measured state the field was in on 2026-09-02, and is the one thing here still worth reading. |
| 32a | Gamified generation, 32a - the arc runs, and the instruments that measure it are honest | CLOSED 2026-09-06 at a natural boundary. Five items delivered - the two-span sim, the sweep that measures the real run, the continent time axis, the tick-length audit, and the saturation measure promoted where generation can call it. The remaining 29 carry to 32b, led by the water model. |
| 32b | Gamified generation, 32b - the water model, and the reorder that 32a built the instruments for | CLOSED 2026-09-06. ELEVEN ITEMS DELIVERED in three waves - the market batch (BL-774, BL-759, BL-760, BL-770 slices 1-2), wave 1 (BL-776, BL-766, BL-767, BL-748, BL-762, BL-764 slice 1) and wave 2 (BL-777, BL-783, BL-765, BL-750, BL-769, BL-768, BL-754 partial). The world CHANGED, on purpose, and the digests are moved and DELIBERATELY UNBLESSED - BL-780 owns that and now carries four attributed causes rather than one. The remaining 28 carry to 32c. |
| 32c | Gamified generation, 32c - the water model finishes, and phase 6 gets its search | CLOSED 2026-09-07. GOAL MET ON BOTH CHAINS. The water model is complete and blessed ONCE against a stated shape description; phase 6 has a real search WITH a generation caller. Nine items delivered. The remaining 28 were cut to 12 on Ben's call - sprint 29, 33 and ownerless items archived unstarted, to be revisited with a narrower focus. |
| 32c | Gamified generation, 32c - the water model finishes, and phase 6 gets its search | OPENED 2026-09-06 as the 32b continuation, carrying 28 items. Much of its water-model chain landed (BL-776 through BL-780, BL-783, BL-785, BL-786) and the phase 6 chain reached its search. SUPERSEDED 2026-09-08 on Ben's board-clearing call: the carried remainder was cancelled into the backlog archive rather than re-promoted. What landed under it is recorded in the devlog, not here. |
| 33 | Context economy - the corpus stops charging every session for what one session needs | OPENED 2026-09-07 and ran hard: THREE blocks, 16 items delivered, retro recorded below. CLOSED 2026-09-08 on Ben's call clearing the board - "let's approach the next task with a fresh mindset" - NOT because it failed. Its unfinished remainder (BL-807 the corpus citations, BL-808 the reach defect, BL-809 the red province assertions, plus BL-810 and BL-811 filed on the way past) was cancelled into the backlog archive the same day. The retro is the record of what this sprint actually delivered and stands unchanged. |
| 35 | Watching the world be made | CLOSED 2026-09-09 with its placeholder elements standing. The visibility scaffold landed and was verified live; the sim work it would show turned out to be much larger than the sprint assumed, and moves to 36. Three measurements refuted three assumptions, which is the sprint real output. |
| 36 | a revised look at ancient history | CLOSED 2026-09-09, REDIRECTED RATHER THAN FINISHED. Three of six items landed and are verified: the ancient pass is 5.4x/2.9x faster over 4,000 years and the dead-region ping-pong is gone at its cause. The four unbuilt items were empire-phase and went back to the pool when Ben observed that colonisation and empire want different rules. Sprint 37 takes that up. |
| 37 | how humanity spreads before it fights | CLOSED 2026-09-10. REOPENED 2026-09-09 for a design addendum, having been closed the same day. The gap found: the migration builds a family tree of peoples (BL-856) and DISCARDS it, so kinship -- the natural substrate for culture similarity -- is unrecoverable by the empire phase. BL-865 (the addendum's whole reason to reopen) LANDED 2026-09-09 and is verified on main -- culture now carries `parent`/`origin_farm_class`, walking every daughter back to a cradle. KEPT OPEN 2026-09-10 for seven owed items -- BL-849, BL-852, BL-853, BL-854, BL-855, BL-859, BL-861 -- ALL NOW DELIVERED (BL-859 cancelled and redirected to BL-888, also delivered). BL-861 (no conquest across the 4000-year span) resolved as a measured SIDE EFFECT of BL-849/852/855/888 together, not a direct fix to war logic -- history_sweep across 16 seeds now shows every seed fighting (median 61 battles, range 7-141; seed 0 specifically went from 0 to 61). Sprint 38's BL-868 is blocked on the same symptom and should be re-checked against this before further diagnosis. |
| 38 | empire — the whole phase | 8 of 9 items landed and verified on main (BL-873, BL-871, BL-866, BL-837, BL-867, BL-870, BL-869, BL-872). REFRAMED 2026-09-10 on Ben's call (option B): the sprint no longer closes on BL-868's harness, but on a DISTRIBUTIONAL reading of history_sweep. The sweep was run and the reading is in: conflict is fixed, asymmetry and volatility are not. BL-889, BL-890, BL-891 and BL-892 were added to the sprint on that basis; BL-868 is now blocked on BL-889. |
| 40 | three trees, one grammar | CLOSED 2026-09-10, the same day it opened, as a DESIGN sprint: the three trees, the grammar, the lint and the Empire scorer are written and linted; the six build items BL-881..BL-886 go to the pool. Ben: "I'm reluctant to push further when Empire and Industry have not landed yet" - the build waits on sprints 38 and 39. |
| 39 | the drama of the time-lapse | OPEN. Redefined 2026-09-11 (Ben) from "tighten the levers" to the DRAMA of generation: the political map is highly stable and empires never fragment back into city states, and the rounds render a computed record after the fact. Sixteen items filed off a holistic read of the generation layer (seven parallel readers, 67 stability claims adversarially checked); five design calls resolved on the form 2026-09-11 (NR-835..NR-839). Batch-delivered in one go. |
| 40 | exploration | CLOSED 2026-09-12. All fifteen planned items (BL-930..BL-944) built, independently verified and archived across six waves -- BL-945 stays parked for Digitisation. Every item rebuilt and reverified in the main session, not taken on a sub-agent self-report. |
| 41 | Exploration trade | COMPLETE 2026-09-14. Nine items built and merged; the wave world shape authorised at Alarm 525 (NR-867); the wants claim weakened in EXPLORATION.md (NR-865). |
| 42 | generation sharpened before Digitisation | CLOSED 2026-09-16. Twenty-five items delivered across two waves (wave 0: nine; wave 1: sixteen, one of them — BL-1000 — built but open on a live click). Every gate green on the integrated tree bar two knowns: the exploration R3b pin, held red as the wave re-bless NR-877 asks Ben to authorise, and era_world_harness's three reds, which pre-date the sprint (BL-1010). Five items moved the world and each was measured in isolation. Four design calls and one reading are in the queue as NR-878..881; four items of owed work are filed as BL-1007..1010. |
| 43 | the 1960 baseline | CLOSED 2026-09-17. Four items delivered in one day, one lane plus one worktree port; no shipped world moved (digests identical). The gate is NR-888: W1, W2 and the clock, on the 1960 baseline. |
| 44 | the corporate web's plumbing | CLOSED 2026-09-18. Four items: harness parity, a world-bytes pin, the charter-budget seam (off by default, 16/16 pins held), and the cost sweep. No shipped world moved. NR-889 (the density cap) carries the cost readings for Ben. |
| 45 | industrialisation makes the web real | OPEN 2026-09-18. Ten items in three waves: world copies, the span boundary, the Industry tree and the charter rules first, all behind switches; then the span, Beat 1 and the stockpile budget; then the real-stockpile sweep and one re-bless that turns it all on at epoch 0. |
| 46 | the generation reaches the game | CLOSED EARLY 2026-09-24 (Ben: cut v0.1.25, move to sprint 47). The core landed — the wizard plays the whole arc, Begin keeps the world it built, the player chooses the corporation — and the economy thread it exposed was rebuilt; the carry rows and the draft's unfiled rows go to the sprint 47 cut. |
| 47 | one history, told through the rounds | CLOSED 2026-09-25 (Ben: "I'll accept this as sprint 47 complete"; cut v0.1.26). The identity wave and each round's flair landed and passed two live-click walks; the one re-bless was taken once; BL-1084 (the world built once and moved) and the wave-3 stretch carried to sprint 48. |
| 48 | the world moves forward | CLOSED 2026-10-04 (Ben: "close out this sprint"). The world is built once and moves forward; roads are a tree, markets can die, centres consolidate and deepen, sea lanes ride currents and trade, fleets project power, and three late branches (charter by reach, far trade, the fair-price army) were ruled, cold-reviewed and merged. Ben walked every owed live click. BL-1119 (roads tree and detour) carries three rows to sprint 49. The second re-bless is PREPARED, awaiting Ben's authorisation against its shape; the version cut follows it. |
| 49 | market viability | CLOSED 2026-10-07 on main: 16-seed market_viability G1 54.7 (FAIL, target 70) / G2 54.4 (PASS) / G3 88.9 (PASS); baseline was G1 17.6 / G2 27.5 / G3 31.3. G1 carried to sprint 50 as BL-1217 (inputs reach processors); seat profit 15/16. |
| 50 | logistics and trade flow | CLOSED 2026-10-11, cut with sprint 52 as v0.1.30. The logistics goal met at its own gate (2026-10-09: G1 96.6, G1b 1.9), then the economy's spine was redesigned mid-close (Ben, 2026-10-10): pools retired for the market shelf, and trade became the only way goods cross markets (BL-1265..BL-1270). One re-bless, authorised against the shape. On main after sprints 51 and 52 joined it: G1 92.9, G1 t50 85.5, G1b 6.0 (over target; 5.7 was accepted at the merge), G2 111.7, G3 94.7; world_determinism and the seed sweep pass. |
| 51 | visibility: initial market conditions and the ground | CLOSED 2026-10-10, cut as v0.1.29: 20 items built (the six wave-1 lanes, BL-1243, and 12 grown on Ben's walks); ground_bake_check 137/137; world_determinism digests identical to main (0940087E0DA9E19A / A3F88D5EFA458544 / 7F722EFFCC288BA8); render-only beyond BL-1218 (wharf placed on shore). All five live clicks passed by Ben the same day (the wharf on a re-try in the Build section); every requirement group complete. Carried to sprint 52: BL-1247 (ground benchmark), BL-1293 (anchor rings clip), BL-1255 (rail rung). Ben called the sprint a SUCCESS (2026-10-10). |
| 52 | the Digitisation tech tree | CLOSED 2026-10-10 (Ben: "cut this sprint as a success on building the tech tree"). The Digitisation tree is designed, written down and checked; every nation holds a tech state, a research pool and a queue from an equal start, paced to an eighty-year age. Generation, effects, the panel, the nation AI, deed state and the re-bless carry to sprint 53 on their branches. |
| 53 | the player is a nation | CLOSED 2026-10-15, cut as v0.1.32. The player is a major nation operating its champion: nation counts hit as targets, one champion per major, state industry and state ports, the five history patterns, the setup round and the nation selection screen with history; the sprint-52 tech tail (effects, panel); railways; one-pool Logistic Points; the economy pass re-laddered to rate 1 (all five market_viability targets pass). |
| 54 | UI improvements | CLOSED 2026-10-14 (Ben: every live click passed, merge to main). Run beside sprint 53 from origin/main: the tile card split, the market pass, a Nations lens, the trade value record, the workforce stepped auto, the settle's readings handed to play. |
| 56 | trustworthy ground | CLOSED 2026-10-23 at the v0.2.0 cut. Merged into main at 903586b9 (integration bookkeeping 091a43bb). Ten items delivered; BL-1338's re-pin is the v0.2.0 re-bless. Handoff: docs/development/HANDOFF_SPRINT_56.md. |
| 55 | spectator to the end of Era 1 | CLOSED 2026-10-23 at the v0.2.0 cut (Ben: v0.2.0 is the economy functioning, logistics included). Opened as a spectator run to 2040 with space; it became the logistics arc. Delivered: the construction UI arc, roads as edges with bridges and placement rules, taxes and Discontent, the Life reroll, the space asset model, the headless spectator runner, nation research AI, then one Logistic Point system routed to the capital, port reach over water, trade drawing points, capital-first seeding and the opening node bill. The space waves (BL-1326..BL-1333) carry. |
| 57 | economy polish | CLOSED 2026-10-26 at the v0.2.1 cut. Opened as "nations own everything" and labelled economy polish (Ben, 2026-10-26). Corporations and companies are gone, every building is its ground nation's; then a long live-click round polished logistics, construction, ports and generation. One re-bless (BL-1408), authorised against its shape. |
| 58 | the land combat core | CLOSED 2026-10-28 at the v0.2.2 cut (Ben: v0.2.2, not v0.3.0; v0.3.0 is a working military system and its done-definition is still owed). Land units fight by soft and hard attack with HP, readiness and morale; the Military ledger, muster queue, fronts and tile-contact orders landed; construction capacity and the Era catastrophe retired. Cut with BL-1442 (post-capacity starvation) failing G1t50 79.8 against 85. One re-bless at the close. |
| 59 | unit designs and the designer | CLOSED 2026-10-28 at v0.2.3 (Ben: "Looks pretty good. We can close sprint 59 and cut a new version release."). Unit designs and the full-canvas unit designer landed: per-class kit slots, a 71-item kit catalogue, one live design per class. BL-1445 (move by days) is built on a branch and held for four calls; it carries to sprint 60 with BL-1442 (post-capacity starvation). One re-bless at the close, a save-format bump. |
| 60 | war in time and on the ground | CLOSED 2026-10-30 at v0.2.4 (Ben: cut a version; v0.3.0 waits for the naval system and a playtest with a few wars). Units move by the day, battles run for weeks with no cap and no randomness, armies carry supplies drawn up to 8 tiles off the road, recon is one-sided against named stealth, terrain shapes each class, and air combat arrives with rivals flying too. G1t50 84.6 (from 79.8). One re-bless at the close. |
| 61 | diplomacy and war | CLOSED 2026-11-05, no version cut (v0.3.0 still needs the naval system and a war playtest). Wars are records with goals, a score, exhaustion and a peace that may cede ground; rivals declare, answer, impose peace and embargo; Alarm is the third sentiment dimension; the Diplomacy ledger is slot 9. Military kit, recruits, refit, bunkers and the kit in the age tree. Seed library re-curated. Three re-pins. |
| 62 | equal starts for majors | CLOSED 2026-11-04, no version cut (sprint 61 targets v0.3.0). Every major opens on the Rich-core kit, 12,000 credits and a fixed eight-unit army; the logistics cap keeps the nodes that cover the kit and re-sites what it strands; the kit stocks its processors' inputs. Treasury spread at 20:4 21x -> 1.63x; men spread 1.00x; no major loses money; 569 of 578 kit processors run. Wizard default 30 nations. Three re-pins. |
| 63 | UI, QOL and the opening | CLOSED 2026-11-10; v0.2.5 cut with sprints 61 to 64. 42 of 46 items delivered and archived; four carried (UI scale, the clip it gates, the lighter tileset, tech pacing). The opening is a climb on equal credits; war ends in elimination; the save keeps its economy; population grows at an Earth-anchored rate; marches take their own fastest route on six sides. The naval branch merged onto main the same day. The one re-bless is owed on Ben's go. |
| 64 | The war at sea | CLOSED 2026-11-10; v0.2.5 cut with sprints 61 to 64. 16 of 17 items delivered and archived; one carried (price falls as supply vanishes). Ships patrol, escort, raid, blockade and land armies for every nation; forces are paid, equipped and sized from income. Merged onto main the same day (world save v88, envelope v29). The re-bless is set aside on Ben's word. |
| 68 | Map fidelity | CLOSED 2026-11-17. 20 of 21 items delivered, one closed unbuilt (compressed ground textures, NR-1237). The ground went 3D mid-sprint on Ben's word: a lit heightmesh under a camera whose tilt follows zoom, marks draped, markers standing, buildings and trees as geometry, and the flat ground retired with --verify capturing on the GPU renderer. On branch claude/rendering-sprint; not merged. |
| 69 | UI restyle: the chrome | CLOSED 2026-12-03. All six items delivered: the style standard, one chrome frame on every shell panel, the card form on every hover card and tooltip, the full tech card and the terraced basin. Live click passed in the Release build; merged onto main and pushed. |
| 75 | The economy holds (v0.5.0) | CLOSED 2026-12-06 on claude/sprint-75-economy-126487, unmerged and unpushed. Eight items delivered and two re-measured and closed; BL-1648 and BL-1673 left open, unscheduled. market_viability G1/G1t50 re-pinned 83.7/81.9 (Ben, NR-1351). |
| 65 | Near space (v0.4.0) | gated on NR-1203 (trade wall): every item built except BL-1630 (launch goods supply); spectate shows 0 rival launches (BL-1593, NEXT_SESSION.md) |
| 66 | Far space (v0.7.0) | open: every item built except BL-1611 (far-space spectator check), gated on NR-1203; four live clicks owed (NEXT_SESSION.md) |
| 67 | Launch fix and space calls | open: boost (BL-1637), generated body mass (BL-1638), probe retirement (BL-1639) in lanes; B measured for NR-1203 |
| 70 | Space you can play | open: designed from Ben's space playtest; four layout and rule calls (NR-1281..1284) gate the UI items; the fix round (BL-1785..1791) runs ahead of it |
| 73 | Military close (v0.3.0) | open: three items left; cuts v0.3.0 |
| 74 | Near space close (v0.4.0) | open: the near-space tail of sprints 65, 67 and 70; cuts v0.4.0 |
| 76 | The distributed economy (v0.5.0) | open: BL-1841 and BL-1845 unblocked; BL-1842 and BL-1843 wait on the Opens in LOGISTICS.md |
| 77 | Playtest QOL (v0.5.0) | open: rulings taken in the 2026-12-10 form; BL-1858, BL-1867 and BL-1868 owe design |
| 78 | Multiplayer groundwork (v0.6.0) | open on claude/multiplayer-lobbies-nations-92c630; merges to main once multiplayer is done |
| 79 | Multiplayer netcode (v0.6.0) | gated on sprint 78 |

**Next up.** SPRINT 75 CLOSED 2026-12-06 (branch claude/sprint-75-economy-126487, unmerged). SPRINT 76 (the distributed economy) OPEN 2026-12-06 on the same branch: BL-1841 and BL-1845 first; BL-1842 and BL-1843 wait on the LOGISTICS.md Opens.

**The standing debt out of P1**, worth repeating here because it spans four items: nothing built in that sprint was ever *rendered*. The session ran in a container that cannot build the GUI, so every UI half is compile-clean and arithmetically checked and visually unseen, and no golden was blessed. For a sprint whose own method note is *build it, look at it, then rule*, that is the thing to fix first.

*86 sprints archived cold; 10 open/gated in the hot store.*
