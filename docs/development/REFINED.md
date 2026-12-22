# REFINED — active worklist

## BL-1957 (layered tile assets) — filed 2026-12-21, not started

Ben, 2026-12-21: close-up tiles from authored assets in layers — ground with each road layout per tile set, a building asset per type and set — rendered offline by the mock painter and shipped. Design: RENDERING.md § Installations.

- [x] Mock one tile set (farmland) with its 13 road drawings and a few buildings for a ruling. Ben took all 17 (2026-12-21) and ruled a drawing per building per road layout.
- [x] Plot edges for every set ruled; one plot rectangle for every building, two ground forms per layout (454 images, about 8 MB at 256 px).
- [x] Building assets: 41 looks drawn to the rectangle, exported at 256 px (yard, solids, roof) into assets/tiles/buildings.
- [x] Ground set: 416 drawings exported at 256 px (colour, height, solids, roof) into assets/tiles/ground.
- [x] The bake lays each works tile's set plot and building (images and solids) at the road plan; the game keeps its roads, open ground and relief (Ben, 2026-12-22). ground_bake_check 174 PASS, the old P32 FAIL; depot capture checked.
- [x] Second ruling mocked on farmland (road tiers, river layer, settlements by size); Ben took all 32 (2026-12-22).
- [x] Every set's tier drawings, river layer and settlements; exported; the bake lays them (a tile with two tiers: the lower tier's drawing and the higher tier's overlay, Ben 2026-12-22). Built 2026-12-22: 3,600 assets exported, the bake lays them; bridges over a drawn river stand as solids, and the game's own standing road work keeps off drawn tiles.
- [ ] Ben's live look.

## BL-1962 (remaining building looks) — opened 2026-12-21

Ben, 2026-12-21, took all 29 mocks (tools/art/town_mocks, keys x_*) and ruled that buildings take about 70% of the space and blend into the ground. Requirements: remaining-building-looks.

- [x] The 29 looks ported (town_works.hpp); every type and family mapped; a port turned to its sea.
- [x] Soft yard edges, a worn-ground fringe, the country's trees among the buildings.
- [x] Captures and ground_bake_check; RENDERING.md.
- [ ] Ben's live look at the new buildings.

## BL-1954 (motorway junctions) — opened 2026-12-21

Ben, 2026-12-21: build the motorway junctions next. Requirements: motorway-junctions.

- [x] Slip pieces derived in each angle beside a motorway arm; painted one lane wide; off the Logistics lens.
- [x] A crossing route carried over the motorway on a deck in 3D; two motorways, the later over.
- [x] Captures of a T, a crossroads and a motorway over a motorway; ground_bake_check.
- [ ] Ben's live look at a junction.

## BL-1953 (routes as built) — opened 2026-12-21

Ben, 2026-12-21, ruled on the road mocks (tools/art/road_mocks): Track, Road, Highway and Rail each a built route, the same on every ground; three kinds of bridge, approaches raised; viaducts at cliffs. Requirements: routes-as-built.

- [x] Tier surfaces and one edge per tier in the bake; widths 0.025 / 0.035 / 0.07 / 0.13.
- [x] Hedges, walls, barriers, lamps, masts and wires close up; bridges, approach banks and viaducts in 3D.
- [x] Cliffs ease for rivers only; captures of each tier, bridges, rail and viaducts; ground_bake_check.
- [ ] Ben's live look at the routes close up.
- [x] Motorway slip roads at junctions: built as BL-1954 (motorway junctions).

## BL-1952 (towns in their ground) — opened 2026-12-20

Ben, 2026-12-20, ruled on the mocks: one building shown a tile, a settled tile its town alone, looks by ground. Requirements: towns-in-their-ground.

- [x] Town, city, airless and works looks ported from the mocks; roads, rivers and shore respected.
- [x] One structure a tile, chosen by the most levels; the town tile keeps its country’s set.
- [x] Captures, verify scripts and ground_bake_check; docs and the question log.
- [ ] Ben’s live hover and click on a one-structure tile.

## BL-1950 (biome regions) — opened 2026-12-20

Ben, 2026-12-20: neighbours choose their biome together and climate edges wander. Requirements: biome-regions.
The market dip at handoff accepted by Ben, 2026-12-21.

- [x] The regional pick in the biome tables; the wandering band edge; the ground view’s climate rows follow it.
- [x] Harness biome_patches (ad hoc); the census and tile harnesses with and without.
- [x] The world-mover gates old and new; exploration R3b and R3d.1 re-pinned with their cause.

## BL-1931 (building tiers) — opened 2026-12-17

Ben, 2026-12-17: a method is a building; an upgrade is built over the tier below at 1.5x, with a trade-in;
no building changes its method. Requirements: building-tiers. Answers NR-1435.

- [x] Tiers and the price in the registry; the trade-in site, its completion and cancel; save v124.
- [x] set_recipe refused; the retool, its cooldown and the reflex rescue retired; stacks per method.
- [x] Rivals build the upgrade (AI_OPPONENT.md § 11); the method dial retired.
- [x] Build-list rows per method and per mine method; the method dropdowns and grid removed.
- [x] Harnesses: extraction_methods (M6, M7, M12, W), recipe_switch_harness (T), corp_ai R8 and R9, save_roundtrip QF.
- [x] Cold review; the 16-seed gate; the visual run.
- [ ] Ben's live click on the build list's method and upgrade rows.

## BL-1867 (engines and extraction methods) — opened 2026-12-15

Ben, 2026-12-11, built 2026-12-15 on claude/extraction-methods-b67cf9: mines draw engines and fuel and dig
twice as fast. Mechanised waits for Offshore Drilling. Requirements: engines-extraction-methods. Calls NR-1416 to NR-1420.

- [x] Goods, recipes, prices, weights, names, icons.
- [x] Methods in the tick, the estimates, the bill, the reach index, the save (world v123, envelope v37, after main's rockets took v122 and v36).
- [x] The gate at Offshore Drilling; the rival step; the card.
- [x] Harness extraction_methods M1-M12, --twin, --census; cold review, seven of its findings fixed and one hardened.
- [x] Ben's live click on the card (2026-12-16): the two works look good; three changes asked.
- [x] The extraction step free and both ways; harness M6 rewritten to the ruling.
- [x] The method dropdown on each Buildings-ledger row, and an All row for the type.
- [x] The method card: goods in and out as glyphs, on every method hover.
- [x] Ben's live click on those three (2026-12-16: "Looks good"). Call NR-1435 stays open.
- [x] Rivals step a mine back, with a margin (NR-1434, Ben 2026-12-17); cold review, three faults fixed.
- [x] At the merge: digest movers listed in the devlog (nothing pins them); saves renumbered to v123 and v37.

## Sprint 76 (the distributed economy, v0.5.0) — opened 2026-12-06

Ben, 2026-12-06: close sprint 75, build the distributed economy in the same session, on
claude/sprint-75-economy-126487. Calls ruled the same day (LOGISTICS.md; NR-1352 open). Requirements: sprint-76-economy.

- [ ] BL-1841 T1: a major's capital always holds a market on its own tile; twin and gravity folds never fold or absorb it.
- [ ] BL-1841 T2: found_market verb - a Town+ centre on the actor's own ground with no market; materials off the shelves; priced as a carve market.
- [ ] BL-1841 T3: close_market verb - own markets only, never a major's capital; stock lost, trades to/from cancelled, tiles re-route to the nearest markets; a refusal mutates nothing.
- [ ] BL-1841 T4: founded and closed markets round-trip the save.
- [ ] BL-1841 T5: ACTIONS.json entries; the market ledger's Found and Close controls; live click.
- [ ] BL-1841 T6: measured before/after - market_viability, opening_parity, world_determinism.
- [ ] BL-1845 (seeding bridges islands): a port bridges an unconnectable island; lp_pool_harness M passes all 16 seeds.
- HELD: BL-1842 (road to centre) after BL-1841; BL-1843 (LP cost model) after BL-1842, NR-1352 open.

## BL-1773 (war stations) — opened 2026-11-28

Ben, 2026-11-28: the AI builds truck stations in wartime, so pushes into taken ground stay fed.
Ruled the same day: 1x price, and the chain's prefix the door admits. Requirements: war-stations.

- [x] Grant written into AI_OPPONENT.md § 11; LOGISTICS.md pointer.
- [x] score_nation_war_hub; corp_ai_harness WH1-WH9; census columns and --no-war-hubs.
- [ ] Live look.

## BL-1772 (occupier owns ground) — opened 2026-11-28

Ben, 2026-11-28: taken land belongs to the occupier - LP on occupied roads, captured buildings produce
for it, it may build there; at peace the ground goes home, buildings and all. Requirements: occupier-owns-ground.

- [x] MILITARY.md § Occupation, RELATIONS.md § 7, LOGISTICS.md written first.
- [x] transfer_tiles out of cede_provinces; occupation, peace, elimination through it; denials removed; save v104.
- [x] Harness rows restated and swept; war_saturated scenario; cold review fixes (v103 front keys, defend posts).
- [ ] Live look.

## BL-1771 (unit sighting) — opened 2026-11-27

Ben, 2026-11-27: a unit adjacent to an enemy shows its strength, morale and readiness on the card.
Requirements: unit-sighting.

- [x] unit_seen_by_player reads adjacency; the card's Condition band and the group rows.
- [x] stat_grid.lua restated and the sighted row added; ledgers/military.md, SELECTION.md, MILITARY.md, question log.
- [ ] Live click.

## BL-1770 (surf back aboard) — opened 2026-11-27

Ben, 2026-11-27, ruling NR-1274 (b): a surf unit marches back aboard, free. Requirements: surf-back-aboard.

- [x] march_check and the march verb; the right-click on the units' own water.
- [x] sea_theatre L27; MILITARY.md, SELECTION.md, ACTIONS.json.
- [ ] Live click.

## BL-1769 (withdraw retired) — opened 2026-11-27

Ben, 2026-11-27, ruling NR-1273 (a): retire Withdraw. Requirements: withdraw-retired.

- [x] The verb refused; request_withdraw, quote_withdrawal and the honour branch gone; card and viewer.
- [x] Harness rows restated or retired; MILITARY.md, SELECTION.md, MANUAL.md, ACTIONS.json, question log.
- [ ] Live look.

## BL-1768 (battle break-off) — opened 2026-11-27

Ben, 2026-11-27: a battle ends early if a side moves away; a defender leaving forfeits the tile.
Free; one unit leaving leaves the rest; an attacker anywhere but the defended tile; a defender by
a first step onto its own ground; re-orders allowed, never back onto the tile. Requirements:
battle-break-off.

- [x] march_check and the march verb; the bar; the free withdrawn conclusion.
- [x] battle_engagement B27, B9 restated; MILITARY.md § Breaking off; ACTIONS.json.
- [ ] Live click.

## BL-1767 (gunfire layer) — opened 2026-11-27

Ben, 2026-11-27: the battle clip sounds like drums and repeats; make it continuous gunfire.
Requirements: gunfire-layer.

- [x] The mixer's battle layer; the battle table in sounds.lua; SOUND.md § 3.
- [ ] Live listen.

## BL-1766 (retreat walks) — opened 2026-11-27

Ben, 2026-11-27: retreat only into owned tiles; a beaten unit takes time to move back.
Requirements: retreat-walks.

- [x] Own ground only; the retreat is a walked order; marches wait for the tile to clear.
- [x] Harness rows restated and added; MILITARY.md § Retreat.
- [ ] Live look.

## BL-1765 (faster recovery) — opened 2026-11-27

Ben, 2026-11-27: readiness and morale recover faster out of battle, so wars are long attrition.
Requirements: faster-recovery.

- [x] readiness 200 a day, morale 25 a day; MILITARY.md's parameter row.
- [x] Harness set; B21b restated.

## BL-1764 (battle fought sound) — opened 2026-11-27

Ben, 2026-11-27: remove the won/lost sound; a longer sound while battles are fought.
Requirements: battle-fought-sound.

- [x] battle_fought in sounds.lua; the cue watcher repeats it while fought.
- [x] SOUND.md § 3 and the density line.
- [ ] Live listen.

## BL-1763 (advance supported) — opened 2026-11-27

Ben, 2026-11-27: bind the battle advance by the push's support rule. Requirements:
advance-supported.

- [x] push_tile_supported; the advance skips unsupported ground for a front unit.
- [x] battle_engagement B25a-c; MILITARY.md § Battles, The field.
- [ ] The scenario's breaks: not this rule; cause untraced.

## BL-1762 (rival push waves) — opened 2026-11-27

Ben, 2026-11-27: option 3 - the AI pushes while its line is fresh, then holds and refills.
Requirements: rival-push-waves.

- [x] corp_ai: the wave gate (start rested, stop worn) and its tally.
- [x] AI_OPPONENT.md § 11 and MILITARY.md § Fronts.
- [x] Harnesses and the scenario run (fronts F16a-d).

## BL-1761 (push keeps line) — opened 2026-11-27

Ben, 2026-11-27: fronts send units into enemy ground rather than consolidating; options 1 and 2.
Requirements: push-keeps-line.

- [x] push_supported and push_lane_order, in the step and the rival's two readings.
- [x] fronts F15a-g with a negative control; MILITARY.md § Fronts.
- [x] Harness set and a 30-day scenario run.

## BL-1760 (war line at declaration) — opened 2026-11-27

Ben, 2026-11-27: restart the scenario before the 45 days, with a saturated front as the war is
declared. Requirements: war-line-at-declaration.

- [x] war_fixture sets every facing front's units on their hold slots.
- [x] war_saturated.lua saves at day 0 and captures the front.
- [ ] Live look at war_saturated.iosave.

## BL-1759 (encircled loss) — opened 2026-11-27

Ben, 2026-11-27: a unit that cannot fall back and is encircled loses every soldier when it loses
the battle. Requirements: encircled-loss.

- [x] retreat_side: no retreat tile, count to 0, men into the day's record.
- [x] battle_engagement B18e-h; MILITARY.md § Retreat and its two siblings.
- [x] Harness set.

## BL-1758 (war fixture) — opened 2026-11-27

Ben, 2026-11-27: an example with fully saturated fronts, lots of supply, an active war and a more
diverse military; the staging call granted (the standing rules' twelfth). Requirements: war-fixture.

- [x] verify.war_fixture: neighbour, war chests, war, bases, six-class hires, fronts on Push.
- [x] war_saturated.lua: seed 22, 5 a class, 45 days, saved and captured.
- [ ] Live look at war_saturated.iosave.

## BL-1757 (no battle recovery) — opened 2026-11-27

Ben, 2026-11-27: units restock in battle (they already do), readiness recovers only outside one.
Requirements: no-battle-recovery.

- [x] The dug-in readiness recovery deleted; stocks refill unchanged.
- [x] C7, D6a, D6k restated; R9a retired; MILITARY.md rewritten.
- [x] Harness set: no retune needed.

## BL-1756 (battle viewer live) — opened 2026-11-27

Ben, 2026-11-27: the viewer opened paused at the battle's start; make it live only, with the history
included. Requirements: battle-viewer-live.

- [x] The day shown is always the latest record; scrub, step, play and speed deleted.
- [x] The timeline keeps the whole fight's curves; ACTIONS entry and SELECTION.md updated.
- [x] Capture.
- [ ] Live click: opens on today, follows each new day.

## BL-1755 (no rout term) — opened 2026-11-27

Ben, 2026-11-27: retire the rout term; more attackers make a battle quicker by their fire alone.
Requirements: no-rout-term.

- [x] day_scaled applies day_damage_permille alone; the rout params deleted.
- [x] MILITARY.md: the params table and the uneven-length dial rewritten.
- [x] The military harness set, determinism and save round-trip (war_harness F1e restated).

## BL-1754 (battle viewer smoke) — opened 2026-11-27

Ben, 2026-11-27: larger sub-units, and a small smoke animation in the bottom-right corner of a
sub-unit that takes damage. Requirements: battle-viewer-smoke.

- [x] Tiles a fifth of the side's width, 34-64 px; the window opens at 900 x 640.
- [x] Smoke on a sub-unit that lost readiness or men since the day before; restarts on each day shown.
- [x] battle_viewer.lua capture on the rebuilt release app.
- [ ] Live click: the smoke plays on a step and at the live end.

## BL-1753 (battle join and flank) — opened 2026-11-27

Ben, 2026-11-27: units join and leave a battle one at a time; a flank costs the defender 30% more
readiness; a unit can be in several battles, its sub-units shared. Requirements: battle-join-flank.

- [x] A late attacker joins the battle and its attacking stack; a defender arriving joins the defence.
- [x] The edges the attack holds, read daily; two or more flank (flank_readiness_permille 1300).
- [x] A unit in two battles: harness rows for both roles and the shared wear.
- [ ] Live click: a joiner in the viewer mid-fight.

## BL-1752 (sub-unit targeting) — opened 2026-11-27

Ben, 2026-11-27: each sub-unit fires at a drawn enemy sub-unit in the line; a fallen-back one stops
firing and is never a target; a side breaks when its whole line has fallen back. Overturns
2026-10-29's no-draw. Requirements: subunit-targeting.

- [x] side_hits counts the line only; shots carry exact shares of the side's day.
- [x] The seeded draw, weighted by the target unit's visible share; retargeting; deaths on the last target.
- [x] A unit's readiness is its sub-units' reading; reconcile keeps their spread.
- [x] C10 re-expressed for the new rule; lengths hold without a retune.
- [x] Verify capture of the viewer on the rebuilt app (battle_viewer.lua passes).
- [ ] Live click: the spread in the viewer.

## BL-1750 (battle viewer) — opened 2026-11-26

Ben, 2026-11-25: an attack never sets out; the contact edge carries a battle mark whose press opens a
viewer of the fight, sub-unit by sub-unit. Requirements: battle-viewer.

- [x] The advance is a march: the won hop as an order, held out of that day's march.
- [x] The day record carries the dug-in flag and each side's men lost (v103, unreleased).
- [x] The glide never sets out toward a contested hop; a stopped glide eases back.
- [x] The battle mark on the contact edge; a press selects the battle and toggles the viewer.
- [x] The viewer popup, fed by the record and the concluded dispatch.
- [x] Harnesses, verify script, ACTIONS entries, cold review, live click (passed 2026-11-27).

## BL-1749 (sub-unit battles) — opened 2026-11-25

Ben, 2026-11-25: hits land sub-unit to sub-unit under today's totals; 2:1 about 30 days, 3:1
about 15. Requirements: subunit-battles.

- [x] Sub-unit state on units and combatants (elements, readiness pool); v103 save; hashed when held.
- [x] The line: readiness and deaths front first, fallen back at zero, rally from the back, refit the emptiest.
- [x] Out of contact the sub-units level and rejoin the line.
- [x] The day record per battle, saved, copied onto the concluded dispatch.
- [x] Rout line 1500 → 3000: parity 51, 1.5:1 92, 2:1 35, 3:1 14 days.
- [x] Harnesses (C4, C10, D6c-e, save round trip PL, prefix sums), cold review and its fixes. C5 held failing for Ben (NR-1277 item 12).

## BL-1748 (land unit establishment) — opened 2026-11-25

Ben, 2026-11-25: a rifle unit is 1000 men in ten sub-units, a tank unit 50 tanks in five; costs and
item draws stay per unit, the people grow. Requirements: land-unit-establishment.

- [x] Class table: establishment, sub-units, recruits per element, element noun; reference men helper.
- [x] Hire, muster, opening unit, garrisons raise the class establishment; recruits per hire; base output 1000.
- [x] Per-head economy readers go through reference men (upkeep, fills, refill kit, LP, AI running cost, strength).
- [x] The round weights men by reference; outside damage converts reference men to elements.
- [x] Save: v102 records class-sized units; an older stream counts reference men (pools not scaled).
- [x] UI names elements; ACTIONS.json hire_unit entry.
 Live click passed 2026-11-27 (R7).
- [x] Harnesses: combat invariance, costs, recruits, save round trip, determinism; cold review.

## BL-1747 (virtual playtest recorder) — opened 2026-11-25

Ben, 2026-11-25: headless AI play over the seed library, gathered monthly.

- [x] `--spectate-headless` steps twelve monthly ticks a year (it stepped four after BL-1642).
- [x] Read-only monthly recorder: nations, world, building lives, wars, space firsts.
- [x] Release build; recorder reads only (hash equal with `IO_PLAYTEST_OFF`, seed 0 to 1963).
- [x] `tools/session/playtest_pool.js`: pool, scorecard against proposed bands, dashboard data.
- [x] Sixteen library seeds, 1960 → 2040 (`tools/session/playtest_run.sh`); pooled; dashboard published; bands filed as NR-1267.

## Sprint 67 — far space, the launch (opened 2026-11-14)

### BL-1637 (launch boost)

Scope calls (Ben, 2026-11-14): every climb through a pad spends boost, a Hauler's lift and the
straight-line lane included; a descent burns the Hauler's own tank.

- [x] Boost on the pad: `building_component::boost`, the v96 save section, the dials.
- [x] The pad's intake in the economy step; the standing launch-lot bid retired.
- [x] Launches spend boost, not a shelf lot; a satellite move keeps its home-shelf propellant (NR-1226).
- [x] Unit raises at a pad, Hauler lifts and the straight-line lane spend boost; descents burn the tank.
- [x] The rival AI's own quotes read boost.
- [x] Space ledger, ACTIONS.json, the docs.
- [ ] Harnesses updated; save round trip; spectated run; cold review.

## Sprint 64 — the war at sea (opened 2026-11-06)

Runs beside sprint 63. The core has no money dependency; the sea trade reading and the tuning wait on
63's economy wave.

### BL-1533 (rival fleets)

- [x] Sightings: per-nation found set, written by the sea day, saved in the v81 tail, hashed.
- [x] Design door open to any nation for its own designs; rival kit pick.
- [x] `score_nation_sea`: hire, missions, embark, land; wired after the air pass.
- [x] Research scorer: ship kit weighted by own ports and ships.
- [x] Harness `rival_fleet_census`: who raises, assigns, embarks, lands, over the library.
- [x] Cold review; fix round (no unit stranded aboard); ACTIONS.json / docs.
- [x] Ben's census calls (2026-11-08): the landing force (march, then one hire at the base); the scorer checks goods.
- [x] The ship cap: replaced by force sizing (Ben, 2026-11-08).

### BL-1550 (force pay)

- [x] Flat wage bill on the treasury; crews paid at the same wage; short payment weakens all.

### BL-1551 (force equipment)

- [x] Base-kit equipment per land class, drawn at hire and on refill.
- [x] A wing's recruit brings its equipment; check a ship's mend draws its share.
- [x] Majors open with three Arms Works; every nation opens with a reserve.

### BL-1552 (force sizing)

- [x] Running cost, income, threat, target share, shortfall share, split by position.
- [x] Hire one per theatre an evaluation; land hire restored; retire the caps.
- [x] Census: force against income and neighbours over the library; settle the numbers.

## Sprint 63 — UI, QOL and the opening (opened 2026-11-05)

Scoped by Ben's 24-item playtest. The opening climb leads. Seven lanes run in worktrees; the main
session merges them one at a time and takes one shared re-bless.

### BL-1536 (quote obtainable)

- [x] `world/site_quote`: price law on output, obtainable inputs, the plant's own bid under the reservation.
- [x] Door and finder through `quote_for_tile`; hover names the good a starved row lacks.
- [x] Census holdout: quoted when ordered, read a year after standing.
- [ ] Live click (Ben).

### Merged lanes (cold reviewed, on main; re-bless shared at the wave's end)

- [x] Construction lane: FINDER_BUILDING_GLYPHS, CONSTRUCTION_FOLDS, BUILDING_RECIPE_ROWS, SHELF_RUNWAY_WARNING.
- [x] Picker glyphs; arm a road and close its fold to disarm; recipe rows on an idle plant, a basket site and after load; door "Quoted for" and the after-load sentence.

### Rulings of 2026-11-07, in lanes

- [x] Opening lane: flat 4,500 chest, cost curve, five steel trade rulings. Merged after cold review.
- [ ] Playtest the opening (Ben): a mine at about 5 months of net; Build door bills; the first quarter's return opens on 4,500.
- [x] Rival marches weigh supply (new AI grant). Merged after three cold reviews.
- [x] Wind Power a major; space upkeep in net; Schooling and University in the Build door. Merged after cold review.
- [x] Live click: wind's links at zoom; press the Schooling and University rows; Balance card "Upkeep" at a nonzero figure.

- [x] Market lane: TRADE_OFFERS_SOURCED, GOODS_TABLE_STOCK_SORT, RESOURCE_GLYPHS.
- [ ] One glyph per good; sort cycles on goods-table headings; tabs; offers open and shut; trades from own markets within points.
- [x] Canvas lane: CONVOYS_ON_MAP, UNIT_SMOOTH_MARCH, DRAG_SELECT_UNITS, NATION_STANDING_BARS, DIPLOMACY_NATION_SELECTOR.
- [ ] Unit glide; convoy marker press and walk; drag band, shift and right-click; diplomacy dropdown and slot 8 lens; standing bars.
- [x] Shell lane: HEADER_NET_BRACKETS, ALERT_STRIP, ESCAPE_MENU, ESCAPE_QUEUE.
- [ ] Gear and Esc pause, Options, Save, Exit and Load twice, Exit to New Game Quick Start, Exit Game; each Esc rung; header hover; each alert kind; hit-testing through the UI scale.
- [x] War lane: OCCUPATION_MOVES_FRONT, HOLD_NOT_INTO_WATER, DEFEND_PROVINCE, CONVOY_REROUTES_FRONTS.
- [ ] Defend this province menu; a front moves under a push; Trade flow reads front closed; set_trade refusal text; a hand march on a defender.
- [x] Art lane: TILE_RES_96, POINTED_TREES.
- [x] Live look at 96 px through the zoom ladder; the zoom-out floor; firs at the closest rungs.
- [x] Generation lane: NODES_COUNT_TO_CAP, UNITS_START_SUPPLIED.
- [x] No click: world-side. Digests await the shared re-bless.
- [x] Money lane: RESEARCH_IN_RETURN, BUILD_DAYS_SCALED, WIND_TURBINE.
- [ ] Balance card Research segment; header NET; method grid with wind locked and open.

## Sprint 62 — equal starts for majors (opened 2026-11-02, CLOSED 2026-11-04)

**Closed.** Delivered BL-1475 (opening parity census), BL-1473 (major opening kit), BL-1474 (major
opening army), BL-1476 (wizard default thirty) and BL-1487 (kit processors idle). Requirement group
`major-opening-kit` closed with R4 failed; BL-1487 then brought kit processors running to 569 of 578.
Retro: archive/sprints-2026-Q4.json, record 62. Owed: Ben's live click on the setup round (30 / 4).

## Sprint 61 — diplomacy and war (designed 2026-10-30, beside sprint 60, CLOSED 2026-11-05)

**Closed.** No version cut; v0.3.0 still needs the naval system and a war playtest. 26 items
delivered and archived, BL-1471 (seat opening force leak) cancelled as superseded by BL-1474.
Ruling register sprint-61: 18 of 18 pass. Retro: archive/sprints-2026-Q4.json, record 61.
Carried open: BL-1470 (sentiment contributors) and BL-1490 (province resource clip), each owing
Ben's live click; BL-1491 (kit pull on pairs), BL-1492 (rescue grid gate, parked), BL-1493
(grudge G7f), BL-1494 (new-library tick-50 stall), BL-1414 (trade flow room, parked).

**Target.** v0.3.0. Opens once sprint 60 closes, or beside it on disjoint files. `sprints.json`
`next_up` still holds sprint 60's line.

**Design.** `docs/politics/RELATIONS.md` § Who emits each factor, § 6 (Alarm) and § 7 (War);
`docs/ui/ledgers/diplomacy.md`. Ruling register `tools/session/rulings/sprint-61.json`.

**Ruled 2026-10-30.** NR-1100 (rivals make peace and may cede, granted), NR-1101 (the war rules)
and NR-1102 (a ceded capital moves; a last province is never ceded). Nothing gates the build.

**Items, in build order.**
- BL-1458 (sentiment emitters): every live factor gets its one emitter.
- BL-1432 (Alarm as sentiment): the third dimension, its capability factors, the tree effects.
- BL-1459 (war record and declaration): `declare_war` with goals, the price, justifications, the free answer. Save bump.
- BL-1428 (war goals and peace): score, exhaustion, white peace, cession offers, imposing at 100, truce.
- BL-1460 (cession moves territory): `tile_to_nation` follows the holder at a ceding peace. The heaviest seam.
- BL-1461 (rivals declare war): the scorer declares, answers and makes peace under the stance grant (NR-1100).
- BL-1462 (diplomacy ledger): slot 9, Nations and Wars, the declaration and peace flows. Live click.

**Carried from sprint 60** (re-tagged in 81daeec5).
- BL-1442 (post-capacity starvation): G1t50 under its gate; measure the starving recipes, fix the cause, keep the gate.
- BL-1440 (R0b budget world): rival_military_seeding_harness R0b fails three rows.
- BL-1441 (front edge cases): no front without a free key tile; unreachable fronts.
- BL-1444 (battle card march stall): battle_card.lua's march is accepted but the unit never moves.
- BL-1457 (building element stale aim): building_element.lua aims at hard-coded coordinates.
- BL-1422 (land classes and kit): the roster half is done; kit as goods remains.
- BL-1423 (refit and retreat): wounded units refit from the shelf.
- BL-1424 (soldiers from labour): conscript or professional, from the labour pool.
- BL-1426 (bunkers): defence and hardness for the units on a tile.
- BL-1436 (kit in the age tree): name the research nodes that unlock the locked kit items.
- BL-1447 (kit goods priced): hire and refit check goods by price; the PNG inflate output cap.
- BL-1454 (unit stat grid): the grid on the unit card and in the designer, with signed deltas.
- BL-1413 (re-curate six seeds): six library seeds no longer serve their purpose.
- BL-1414 (Trade-flow room without rivals): no-room ignores rivals' cargo in flight.
- BL-1415 (header NET excludes refunds): the header shows operating net.
- BL-1416 (drop the identity wash): keep the outline.
- BL-1417 (no nation emblem): the profile and Selection header still draw it.
- BL-1418 (embargo bars goods): an embargo bars a nation's goods from your markets. The ledger's embargo press (BL-1462) needs it.
- BL-1419 (Industry lens fills): it shows other nations' plants.
- BL-1420 (lane and port defects and checks): five defects, two missing checks.

### Wave 1 — Delivery Full (requirements: groups `sentiment-emitters`, `alarm-as-sentiment`, `war-record-and-declaration`, `war-goals-and-peace`)

**Lane S — BL-1458 (sentiment emitters) + BL-1432 (Alarm as sentiment).** Save version 68.
- [ ] **S1** Alarm: third float on `sentiment_value`, factor weight and decay, erase-when-all-neutral, save v68 (old streams load Alarm 0). provides: `sentiment_value::alarm`, `sentiment_factor_weight::alarm`, `alarm_decay_per_tick`. (BL-1432 R1)
- [ ] **S2** Append `war_declared`, `peace_concluded`, `province_ceded` after `historical_grudge`. provides: those three enumerators.
- [ ] **S3** Emitters: trade flow, `accept_friendship`, embargo law, battles; Alarm capability factors; tree effects "Alarm toward you"; industrialisation reading [13] renamed. consumes: S1, S2. (BL-1458 R1-R3, BL-1432 R2-R4)

**Lane W — BL-1459 (war record and declaration) → BL-1428 (war goals and peace).** Save version 69.
- [ ] **W1** `war.{hpp,cpp}`: the war record, truce and peace-offer tables on `world`, snapshot v69. provides: `war_record`, `world::wars`, `world::truces`, `world::peace_offers`.
- [ ] **W2** `declare_war`, `answer_war`, justifications as condition rows, `declaration_price` preview, refusals; `return_to_neutral` refused in war; right-click path routed. consumes: S2 (appended identically in W's branch). provides: `declare_war`, `answer_war`, `declaration_price`. (BL-1459 R1-R5)
- [ ] **W3** War score, exhaustion and morale, peace offers (white, cession of held goals, never the last province), impose at 100, 16-tick truce, emit peace factors. The cession's territorial move is a stub call, `cede_provinces`, BL-1460's in wave 2. provides: `war_score`, `offer_peace`, `accept_peace`, `impose_peace`, `cede_provinces` (stub). (BL-1428 R1-R4)

### Wave 2 — after wave 1 merges
- BL-1460 (cession moves territory): fills `cede_provinces`. consumes: W3.
- BL-1461 (rivals declare war): consumes W2, W3, S1.
- BL-1462 (diplomacy ledger): consumes S1, W2, W3 and the stance verbs.

**Lanes.** BL-1458 and BL-1432 both touch `sentiment.*`, so one world lane. BL-1459 → BL-1428 →
BL-1460 is a chain on `war.*`. BL-1462 can start on stubs once BL-1459's verbs are fixed. Every lane
is Delivery Full: the save format and the territory seam move.

**Carried from sprint 60 (closed 2026-10-30 at v0.2.4; re-tagged sprint 61 in the backlog).** BL-1442 (post-capacity starvation) leads, G1t50 84.6 against 85. BL-1454 (unit stat grid) waits on Ben's mock pick (2026-10-30). Then BL-1413..BL-1420, BL-1422, BL-1423, BL-1463 (recruits; supersedes BL-1424, designed 2026-10-30 in MILITARY.md § Recruits), BL-1426, BL-1436, BL-1440, BL-1441, BL-1444 (battle card march stall), BL-1447, BL-1457 (building_element stale aim).

## Sprint 60 — war in time and on the ground (opened 2026-10-28, CLOSED 2026-10-30 at v0.2.4)

**Closed.** Delivered BL-1445, BL-1448, BL-1449, BL-1450, BL-1451, BL-1452, BL-1453, BL-1455, BL-1456; Ben's live clicks passed. Retro: archive/sprints-2026-Q4.json, record 60.

- BL-1447 (kit goods priced): hire and refit check goods by price; PNG inflate cap; refit menu wording (cold review of unit designs, 2026-10-28).

**Target.** v0.2.4. `sprints.json` `next_up` holds the line.

**Carried from sprint 59.**
- BL-1445 (move by days): built on `worktree-agent-a4b3adc73d38bd51c` @ 96fab14f, held unmerged on four calls Ben has not answered: mid-quarter orders waiting up to a quarter for a Logistic Point grant; the march's Logistic Point cost to G1t50 (quick 85.0 -> 80.2); recovery quarterly or daily; dead units removed daily. Group `move-by-days` pending.
- BL-1442 (post-capacity starvation): G1t50 79.8 against 85; measure the starving recipes, fix the cause, keep the gate.
- BL-1440 (R0b budget world): rival_military_seeding_harness R0b fails three rows.
- BL-1441 (front edge cases): no front without a free key tile; unreachable fronts.
- BL-1422 (land classes and kit): the roster half is done; kit as goods remains.
- BL-1423 (refit and retreat): wounded units refit from the shelf.
- BL-1424 (soldiers from labour): conscript or professional, from the labour pool.
- BL-1426 (bunkers): defence and hardness for the units on a tile.
- BL-1436 (kit in the age tree): name the research nodes that unlock the 51 locked kit items.
- BL-1444 (battle card march stall): battle_card.lua's march is accepted but the unit never moves.
- BL-1413 (re-curate six seeds): six library seeds no longer serve their purpose.
- BL-1414 (Trade-flow room without rivals): no-room ignores rivals' cargo in flight.
- BL-1415 (header NET excludes refunds): the header shows operating net.
- BL-1416 (drop the identity wash): keep the outline.
- BL-1417 (no nation emblem): the profile and Selection header still draw it.
- BL-1418 (embargo bars goods): an embargo bars a nation's goods from your markets.
- BL-1419 (Industry lens fills): it shows other nations' plants.
- BL-1420 (lane and port defects and checks): five defects, two missing checks.

## Sprint 59 (opened 2026-10-28, CLOSED 2026-10-28 at v0.2.3)

### BL-1445 (move by days) — Delivery Full, group `move-by-days`
- [ ] **T1** (carried to sprint 60; built on worktree-agent-a4b3adc73d38bd51c @ 96fab14f, held for four calls) World lane: the daily march and battle pass, class speeds in economy.lua, quarterly LP grant spent daily, `move_by_days_harness`, re-pointed battle and march harnesses. (R1-R3)
- [ ] **T2** (carried to sprint 60) Merge, cold review, gates, Ben's live click. (R4)

### BL-1434 (unit designs) + BL-1446 (unit designer) — Delivery Full, group `unit-designer`
- [x] **T1** World lane: the design store, kit catalogue per class slot, `set_unit_design`, hires and refit read the design, save, `unit_designs_harness`. (R1-R2)
- [x] **T2** UI lane: the full-canvas designer, placeholder class PNGs with slot anchors, entry from the Design tab and the unit card. (R3)
- [x] **T3** Merge, cold review, Ben's live click (release build, 2026-10-28).

**Target.** v0.2.3 (Ben, 2026-10-28). `sprints.json` `next_up` holds the line.

**Carried from sprint 58.**
- BL-1442 (post-capacity starvation): G1t50 79.8 against 85; measure the starving recipes, fix the cause, keep the gate.
- BL-1440 (R0b budget world): rival_military_seeding_harness R0b fails three rows.
- BL-1441 (front edge cases): no front without a free key tile; unreachable fronts.
- BL-1422 (land classes and kit): the roster half is done; kit as goods remains.
- BL-1423 (refit and retreat): wounded units refit from the shelf.
- BL-1424 (soldiers from labour): conscript or professional, from the labour pool.
- BL-1426 (bunkers): defence and hardness for the units on a tile.
- BL-1434 (unit designs): a land class with researched kit per slot.
- BL-1436 (kit in the age tree): about forty kit items in the Digitisation tree.
- BL-1444 (battle card march stall): battle_card.lua's march is accepted but the unit never moves.
- BL-1413 (re-curate six seeds): six library seeds no longer serve their purpose.
- BL-1414 (Trade-flow room without rivals): no-room ignores rivals' cargo in flight.
- BL-1415 (header NET excludes refunds): the header shows operating net.
- BL-1416 (drop the identity wash): keep the outline.
- BL-1417 (no nation emblem): the profile and Selection header still draw it.
- BL-1418 (embargo bars goods): an embargo bars a nation's goods from your markets.
- BL-1419 (Industry lens fills): it shows other nations' plants.
- BL-1420 (lane and port defects and checks): five defects, two missing checks.

**New themes, design pending (no ids yet; filed when the design lands).**
- Day-grained unit movement by speed: days per tile by class or kit; trucks and tanks are faster.
- A full-canvas unit designer, opened from a unit type.

## Sprint 58 — the land combat core (opened 2026-10-26, CLOSED 2026-10-28 at v0.2.2)

**Goal.** The campaign's land fight runs on MILITARY.md § The campaign force model: per-unit HP,
readiness and morale; soft and hard attack against hardness; retreat on spent readiness.

**Gates.** The item's harnesses (`campaign_battle_harness`, `battle_engagement_harness`),
`world_determinism`, `save_roundtrip`. A world mover only where battles occur: `market_viability`
quick tier before and after. A cold `code-reviewer` pass with a fix round budgeted.
**Re-bless held to sprint end** (Ben, 2026-10-27): BL-1422's Rifle Infantry seeding moves the
world digests (D_land onward); they stay red until the sprint's one re-bless.

### BL-1443 (tile contact orders) — Delivery Full, group `tile-contact-orders`
- [x] **T1** World lane: tile-grain march_unit, one nation per tile, hostile contact opens a tile battle, adjacent stacks join, advance on a win, fronts on tiles, rival tile marches, save, `tile_contact_harness`. (R1-R4)
- [x] **T2** UI lane: right-click move/attack, the declare-hostility offer, stack orders, the March button picks a tile, battle mark on the defended tile. (R5)
- [x] **T3** Merge, cold review, gates, Ben's live click (2026-10-28).

### BL-1442 (post-capacity starvation) — Delivery Full
- [ ] **T1** (carried to sprint 59, Ben 2026-10-28; own-market ceiling rule merged, G1t50 79.8) Economy lane: measure which recipes starve and why, fix the cause; market_viability FULL G1t50 >= 85 without lowering the gate.

### BL-1427 (fronts) — Delivery Full, group `fronts`
Starts after the refit lane merges (both move the unit record, the save version and the verb enum).
- [x] **T1** Contract on main: `fronts.hpp` (front, derive_fronts, front_key), the assignment on the unit, the order store, the two verbs' enum slots, the save section. (R1, R2)
- [x] **T2** World lane (worktree): derivation, the verbs, the per-tick slot and push step, re-anchoring, rival front scoring, `fronts_harness`. (R1-R4)
- [x] **T3** UI lane (worktree): front lines on the canvas, the front selection kind and card, Assign to front on the unit card and stack panel, `scripts/verify/fronts.lua`. (R5)
- [x] **T4** Merge, cold review, gates, Ben's live click (2026-10-28).

### BL-1437 (obsolete unit types) — Delivery Full, group `obsolete-unit-types`
- [x] **T1** Per-nation flips, `roster_row_obsolete`, the `set_unit_obsolete` verb (39), save v60, hash; `obsolete_units` harness.
- [x] **T2** Recruit and the tile card hide obsolete rows; the Design tab's toggles; the scorer skips them; ACTIONS entries.
- [x] **T3** Ben's live click (2026-10-27).

### BL-1433 (military ledger) + BL-1435 (muster queue) — Delivery Full, groups `military-ledger`, `muster-queue`
- [x] **T1** The muster contract: `muster_order`, `world::musters`, save v59, hash (f4d31c12).
- [x] **T2** hire_unit queues; `advance_musters` raises; the scorer's cap counts the queue; `muster_queue` harness (08648aca).
- [x] **T3** Rail slot 7, the Recruit and Design tabs, `military_ledger.lua` (8a04fc72).
- [x] **T4** Integrated build, captures, Ben's live click (2026-10-27).

### BL-1425 (unit counter render) — Delivery Full, group `unit-counter-render`
- [x] **T1** `icons::unit_counter` — the rectangle: owner band, count, HP bar, readiness bar (`icons.{hpp,cpp}`, ICONS.md). (R1, R3)
- [x] **T2** The canvas groups units per (tile, owner) with men, establishment and readiness, and draws the counter; hit zone on it (`body_surface_canvas.cpp`, `ui_state.hpp`). (R1, R3)
- [x] **T3** The unit card: HP, readiness, morale bars; the land class and its stats (`selection_panel.cpp`). (R2)
- [x] **T4** `scripts/verify/unit_counter.lua` capture; question_log entry; live click (Ben, 2026-10-27). (R1-R3)

### BL-1421 (soft hard resolver) — Delivery Full, group `land-combat-core`
Carries BL-1422 (land classes and kit) T1 — the class stat table — and BL-1423 (refit and retreat)
T1 — readiness and morale recovery — because a fight cannot be scored without stats, nor repeated
without recovery. Kit goods, refit and the labour pool stay with their items.
- [x] **T1** `unit_component` gains `establishment`, `readiness_permille`, `morale_permille`; the three
  writers set them; save v58 appends them (v57 reads full); `state_hash` folds them only off-default. (R6)
- [x] **T2** `land_class` and its stat table; `land_class_for(roster_row)`; stats scaled by the row's
  quality (`unit_roster.{hpp,cpp}`). (R3)
- [x] **T3** The pure land round: `land_combatant`, `step_campaign_battle` over combatants; the
  withdrawal cost charged in men; `resolve_battle` no longer called (`campaign_battle.{hpp,cpp}`). (R1, R2, R5)
- [x] **T4** `run_battles` builds combatants from units, writes men and readiness back, retires spent
  units to a tile away, moves morale at the end, recovers units out of contact (`battle_system.cpp`). (R2, R4, R5)
- [x] **T5** Re-point `campaign_battle_harness`, `battle_engagement_harness`, `save_roundtrip`; the card and
  dispatch read the new strength. (R1-R6)

## Sprint 57 — nations own everything, then economy polish (opened 2026-10-23, CLOSED 2026-10-26 at v0.2.1)

**Goal.** `sprints.json` holds it. The corporation and company layer is deleted: every nation owns and
builds every building on its own ground, every non-player nation builds through the scorer, the
player builds its own. Rulings: GLOSSARY.md, CONCEPT.md § Player identity, NATIONS.md § What a nation
owns / § Own ground, AI_OPPONENT.md § 11 last entry (Ben, 2026-10-23).

**Gates.** Every merge: the item's harness, `world_determinism`, `save_roundtrip`. World movers add
`market_viability` FULL (par_seeds) and `history_sim_harness`, measured on the commit before and after.
Digests are NOT re-pinned per item: BL-1408 (sprint 57 re-bless) is the wave's one re-bless. A cold
`code-reviewer` pass per item with a fix round budgeted. UI: Ben's live click.

**Lanes.** Wave 1 is serial in the main session (the seam). Wave 2 runs four lanes in worktrees on
disjoint files; BL-1404 owns `world_save.cpp` until BL-1407. Wave 3 is serial.

### BL-1399 (nation builds own ground) — Delivery Full, group `own-ground`
- [x] **T1** `construct_state_*` drop the champion gate; tech and placement read the nation's own id
  (`construction.cpp`, `placement_rules.cpp`, `nation_tech.cpp`). (R3)
- [x] **T2** The own-ground test in placement for every builder; unowned ground refused; `can_place_road`
  keeps the one crossing in (`placement_rules.cpp`). (R1, R2)
- [x] **T3** `as_nation` accepts the nation itself (`corp_command.cpp`; the wire half moves to BL-1406). Fix round after the cold review: seat verbs and the BL-1322 lock key on the seat, a retool reads the nation's own tree with no sector limit, `verify.build_first_valid` asks as the player. (R3)
- [x] **T4** `tools/verify/nation_actor_seam.cpp`, registered. (R1-R3)

### BL-1401 (nation AI actor) — Delivery Full, group `nation-ai-actor`
- [x] **T1** `ai_actor` view: treasury, `state_assets`, nation focus, owner-keyed books (`corp_ai.{hpp,cpp}`). (R1)
- [x] **T2** Every non-player nation acts; champion state branch retires; player skipped, spectate kept. (R1, R2)
- [x] **T3** Sorted walks; stagger and jitter keyed on the new actor set. (R3)
- [x] **T4** `tools/verify/nation_ai_builds.cpp`. (R1, R2)

### BL-1402 (fold to ground) — Delivery Full, group `fold-to-ground`
An audit (2026-10-24) found twelve subsystems that walk corporations only; folding first would freeze
research and education, stop inter-body and manual trade, refuse hires, surveys, roads and demolition,
and leak treasury money into empty corporations. So the PORT lands first, the fold last.
- [x] **T0** `purse_of` / `purse_room_of` / `owner_holds`, the money twin of `assets_of` (ad810329).
- [x] **T1 lane E** research count and economy term, education, processing yield, market shelf helpers,
  conditions, standings, the march credit cost read any owner.
- [x] **T2 lane T** inter-body lanes, manual trades, trade reserve and points, interception, survey serve any owner.
- [x] **T3 lane M** budget payees and claw-backs, hire / muster / naval gates, roads, demolition, trade and
  research verbs for a nation acting as itself; procurement refuses a nation.
- [x] **T4** `fold_to_ground` replaces `hand_over_state_industry`: every building to its ground nation in
  (firm id, asset order); balances to treasuries; units and rail re-owned; HQ cleared. (R1, R2)
- [x] **T5** units join their base's nation (garrison upkeep, a budget claim, covers them); `is_player_owned` / `player_present_on` read the nation. (R1)
- [x] **T6** `tools/verify/fold_census.cpp`. (R1-R3)
- [ ] **T7** re-apply the BL-1403 patch (the parked patch (applied 2026-10-24)) once the fold is in, and measure both.
- [x] **T9 fix round (cold review)** the loader admits a nation trade owner; a nation's trade reserve is not carried or set until BL-1407 saves it; the seat compares owners and opens unarmed on a folded world; the app builds, lays roads and demolishes as the player's nation; the census reads the shipped fold through a probe and checks money exactly; units follow their base; duplicate routes merge; firm exit is inert on a folded world; market_viability G2/G3 re-pointed (NR-1068); the scorer's floor reads the treasury before this tick's costs.

### BL-1403 (nation money flows) — lane M, group `nation-money-flows`
- [x] **T1** Tax from wages (`nation_tax.hpp`, `budget_system.cpp`, `nation_step.cpp`). (R1)
- [x] **T2** Tariff on the foreign seller nation (`market_clearing.cpp`, `trade.cpp`). (R2)
- [x] **T3** No levy seeded; `public_works` / `charters` reserved; debt interest retires (`law.cpp`, `nation_budget.hpp`). (R3)
- [x] **T4** Re-point `tax_discontent_harness`, `nation_budget_harness`, `money_conservation`. (R1-R3)

### BL-1404 (generation buys for nations) — lane G, group `generation-for-nations`
- [x] **T1** `generate_corporations` and its fallbacks retire (`landscape_search.cpp`, `corporation_generation.cpp`). (R1)
- [x] **T2** The charter web, firms and Marketplace retrofit build into the ground nation, own ground only. (R1)
- [x] **T3** `major_centres` feeds saved `nation_component::is_major` (save v55, v54 derives it). (R2)
- [x] **T4** `reconcile_majors` folds ground with its buildings; the seat lists majors (`spawn_seat.cpp`). (R2, R3)
- [x] **T5** RNG audit of the by-reference streams; measure market_viability FULL. (R4)

### BL-1405 (LP one class) — lane L, group `lp-one-class`
- [x] **T1** One share class; the share rule and `set_logistics_shares` retire (`logistic_points.cpp`). (R1)

### BL-1406 (UI and protocol as nation) — lane U, group `ui-as-nation`
- [x] **T1** Seat screen lists majors; header shows the treasury. (R1)
- [x] **T2** Corporation and Company lenses and the corporation/company/acquisition ledgers retire or re-subject. (R1)
- [x] **T3** `as_corp`, `buy_corporation`, `lobby` leave the wire; ACTIONS.json regenerated; question_log and ui_elements updated. (R2)
- [x] **T4** verifier-visual captures, then Ben's live click. (R1)

### BL-1407 (delete corporation_component) — Delivery Full, group `delete-corporation`
- [x] **T1** Delete the type, `world::corporations`, `owner_kind::corporation`, corp-only verbs, balance branches. (R1)
- [x] **T2** Save v56 with a v54/v55 reader through `fold_to_ground`. (R2)
- [x] **T3** Harnesses: `harness_params.hpp` first; gates re-pointed; mechanism tests retired. (R1, R3)

### BL-1408 (sprint 57 re-bless) — group `sprint-57-rebless`
- [x] **T1** Attribute every mover, re-pin on Ben's go, ruling-check against `rulings/sprint-57.json`. (R1)
  Prepared on the lane branch: shipped arc re-pinned at 71e32545, the shape in the commit message;
  merges on Ben's go. The legacy arc is left red: it seats nobody since BL-1404 (Ben's call).

## Sprint 55 — spectator to the end of Era 1 (opened 2026-10-15, continuing 2026-10-18)

**Goal.** `sprints.json` holds it. The dependency spine is BL-1346 -> BL-1352 -> BL-1353/BL-1354 ->
BL-1360 -> BL-1356/BL-1361; `NEXT_SESSION.md` holds the order and the measurement traps. Ben's four
blocking calls were taken 2026-10-18 and are written in their owning docs.

**Gates.** Every merge: the item's harnesses, `world_determinism`, `save_roundtrip`; world-movers add
`market_viability` (FULL, par_seeds) and `haulage_measure` measured on the COMMIT before and after,
never a probe-off. A cold `code-reviewer` pass with a fix round budgeted. UI items: Ben's live click.

### BL-1346 (market attraction) — Delivery Full

Requirement group `market-attraction` (requirements.json, R1-R6). Catchment stops being the
nearest centre by grid distance and becomes the cheapest by LOGISTICS cost over the centre's
pull, so a road moves a market's edge and a technology or a building can widen it.

- [x] **T1** `market_pull` appended to `modifier_subject` (append only - the enum's rule), read
  through `nation_scalar` off the centre's nation; 1 where nothing raises it. BL-1349 and BL-1350
  are the items that raise it. Files: `modifier_set.hpp`. (R1)
- [x] **T2** The attraction field: per body, a Dijkstra per market over the ROADED network on
  `edge_traversal_cost` (read_river false, as the reach field does), markets walked in ascending
  id, folded centres included and mapped to their absorber. Files: `market_clearing.cpp`. (R1)
- [x] **T3** The off-road leg: one multi-source BFS from every roaded tile giving each tile its
  anchor and its 4-cardinal step count (column wrapped); an unroaded tile's cost is its anchor's
  plus `k_offroad_leg_per_tile` x steps. Files: `logistics.{hpp,cpp}`, `market_clearing.cpp`. (R2)
- [x] **T4** The same-nation 1.2 on the (tile, centre) PAIR, and the census of how many tiles it
  actually flips. consumes: T2, T3. (R3)
- [x] **T5** The raster's signature folds what the field reads - the market set, the road
  generation and the pull values - so it rebuilds on a change and never on a clock, and nothing
  is saved. Files: `market_clearing.cpp`, `world.hpp` if the digest moves. (R4)
- [x] **T6** `tools/verify/market_attraction_harness.cpp` for R1-R4 (16/0), registered in
  CMakeLists, plus the before/after world-mover measurement (baseline on the commit before any
  edit). (R1-R4, R6)
- [x] **T7 (fix round, cold review)** The off-road walk became ONE Dijkstra per centre instead of
  a centre-independent anchor that could discard a reachable network; the cadence became its own
  `catchment_generation` instead of the logistics counter that fires per idling port; ownership
  writes go through `world::set_tile_nation` so the stamp cannot be forgotten; A3 and A5 assert
  what their banners claim and the banner stops claiming a pull fixture that does not exist;
  MARKETS.md says asking per tile now costs a field. NR-1050 carries the in-band readings.
- [x] **T8** `haulage_measure --far-trade` after the change: window E 771 / 3543.5 -> 1112 / 6282.9,
  window Y 841 / 4188.6 -> 1159 / 6733.7. Trade rose sharply, which is the item working - a tile
  clears where its goods can reach - and is flagged for Ben as the move no golden can see.

### BL-1352 (one Logistic Point system) — Delivery Full

Requirement group `lp-one-system` (requirements.json, R1-R5). Two LP systems are live at once: the
real per-nation pool made by hubs, stations and ports, and a retired flat 20/tick pool at every
population centre that the marches and the Throughput lens still read. One system remains.

- [x] **T1** The march's claim enters the resolve: `resolve_logistic_points` takes each nation's
  marching claim first, so production's grants are computed on what is left, and hands back a
  per-unit allowance. Files: `logistic_points.{hpp,cpp}`. provides: the allowance map. (R2, R3)
- [x] **T2** `run_unit_march` spends that allowance instead of the anchor pools; a refusal still
  mutates nothing and the order stays mobilised-first then ascending unit id. Files:
  `economy_system.cpp`. consumes: T1. (R2, R3)
- [x] **T3** Retire the legacy model: `active_lp_anchor_pools`, the `lp_pool_map` march plumbing and
  the authored `active_lp_per_anchor_tick`; keep `collect_anchor_tile_set`, which the PLACEMENT reach
  rule owns, and keep the passive-LP remains BL-1361 revives. Files: `logistics.{hpp,cpp}`,
  `recipe_registry.{hpp,cpp}`, `economy_system.hpp`, the harnesses that set the authored value. (R1)
- [x] **T4** The Throughput lens's anchors become the real sources with the points they really make,
  so no city appears. The surface rework is BL-1353's. Files: `body_surface_canvas.{hpp,cpp}`. (R5)
- [x] **T5** Harness rows for R1-R3 in `logistic_points_harness` (REWRITTEN onto the nation pool,
  34/0: a city makes no points, a granted march moves and pays, a refused one mutates nothing,
  whose pool (the mover's - unowned ground does not strand, an invader pays its own), contention in
  the march's order, the march claims first);
- [x] **T6 (fix round, cold review)** Three call sites the retirement missed (demand_census,
  chain_conversion_probe, lp_anchor_field_check) fixed and all 18 touched harnesses compiled; the
  claim's nation became the MOVER's, not the ground's; the price moved out of the gate; a tile-less
  unit falls through again; the lens skips sources on nobody's ground, reads `lp_source_row::made`
  and sums per tile; LENSES.md and ACTIONS.json updated; `throughput_lens.lua` re-aimed at a real
  source with the city as the negative; `lp_anchor_field_check`'s F1 reports honestly (BL-1384). `market_viability` FULL and
  `haulage_measure` before (on f96ad172) and after, movement explained. (R1-R4)

## Sprint 53 — the player is a nation; the history written on purpose (opened 2026-10-11)

**Goal.** Generation first (Ben): measure the patterns, land the tech tail's generation lane, then hit
the nation-count targets and one champion per major. Designs ruled 2026-10-11 and written in their
owning docs (NATION_GENERATION, CIVILISATION, EXPLORATION, INDUSTRIALISATION, NATIONS, STARTUP,
MILITARY, TREES). Handoff: `NEXT_SESSION.md`.

**Gates.** Every merge: the item's harnesses, `world_determinism`, `history_sim_harness` (R3a2/R3a3
baseline), `exploration_sim_harness`; world-movers add `player_seed_sweep --guard 12`,
`market_viability`, `history_patterns`, `realm_names_check`, and report movement (one re-bless per
wave, Ben's go). A cold `code-reviewer` pass with a fix round budgeted. UI items: Ben's live click.

### Done this sprint
- [x] BL-1286 (history pattern detectors) — measure first: `tools/verify/history_patterns.cpp`; 0/16
  on the three targets, civil war 16/16, revolution 0/16. (The src/ detectors and tags remain.)
- [x] BL-1272 (generation without research) — merged bdaf1947; sea legs at the P90 free navy with a
  hull; gates green; movement recorded. Archive at close.
- [x] BL-1280 (Life round 2D map) — merged e3f049d7 after a cold-review fix round. Ben's live click passed 2026-10-11.

### BL-1278 (nation count targets) + BL-1283 (one champion per major) — Delivery Full

Requirement (item-spanning): every library seed lands on both targets across a grid of target pairs
(total 6/20/40 x majors 1/3/6, total >= majors), each correction recorded as a history event dated
inside Industrialisation; unset targets (0) leave every world byte-identical to today.

- [x] **A1 (lane A)** Targets on the descriptor: `world_params::nation_total_target`,
  `major_target` (0 = unset), validated (total <= 40, majors 1..6, total >= majors, else rejected);
  carried by the save (`save_game_version` 22 -> 23; older saves read unset). Files:
  hard_coded_world.hpp, core/save_game.{hpp,cpp}. Gate: world_determinism byte-equal, save round-trip.
- [x] **A2 (lane A)** `tools/verify/nation_targets_harness.cpp`: `--natural` prints each library
  seed's total, majors, and planned/chartered specialists; the grid mode checks both counts after
  `finish_campaign_world` and that each correction has a dated event. Expected to FAIL until B/C land.
- [ ] **B1 (lane B, after A1)** The size floor as closing-round absorptions in Industrialisation
  (history_sim, era_minus_one / hard_coded_world `run_industrialisation`), events recorded; Pass 2c
  stays for worlds with no history.
- [ ] **B2 (lane B)** Total reconciliation in the same closing rounds: conquest/absorption (too many),
  freed subject / secession (too few), each an event with a cause; bounded iterations, fixed tie order.
- [ ] **B3 (lane B)** The total's lean: conquest appetite and secession pressure keyed on the target.
- [ ] **C1 (lane C, after A1)** BL-1283: one specialist per major, in its richest affording centre;
  none in a minor (corporation_generation `plan_charters_by_nation` + the charter walk, landscape search).
- [ ] **C2 (lane C)** Majors reconciled after the search's winner is applied (finish_campaign_world):
  champion chartered in the richest championless minor by industry points (a **state charter** when
  its treasury makes up the price gap); buy-out by the richest champion of the poorest major's
  specialist at charter price; events dated back into Industrialisation's close.
- [ ] **D1** Docs follow-through (CORPORATION_GENERATION Pass 1, STARTUP setup round fields), the
  re-bless with Ben's go.


## Sprint 52 — the Digitisation tech tree (opened 2026-10-10, CLOSED 2026-10-10)

**Closed (Ben: "cut this sprint as a success on building the tech tree").** Wave 0 and lane C
(BL-1273) landed. Every unticked task below CARRIES to sprint 53 on its branch; the checkpoints
and resume steps are in `HANDOFF_TECH_TREE.md`.

**Goal.** Every nation researches the Digitisation tree from an equal start — a research pool, a
queue it can plan, 160 nodes — and the history no longer researches at all. The sprint row in
`sprints.json` carries waves, risk and done-when. Built on `claude/tech-trees-game-eras-8036ed`.

**Gates.** Every merge: the item's harnesses, `world_determinism` twice, `save_roundtrip` if the
save moves, a cold `code-reviewer` pass with a fix round budgeted. World-movers report movement and
never re-bless; BL-1277 owns the one re-bless. Ben's live click for BL-1276.

### Wave 0 — the docs (main session)

**BL-1271 (Digitisation tree store).**
- [x] D1 RESEARCH.md: holder, equal start, RP sources, the grammar, the queue, unread effects.
- [x] D2 DIGITISATION_TREE.md + `digitisation_tree.json` (160 nodes) + `tools/session/tech_tree_store.js`.
- [x] D3 TREES.md retired with the gate table; the four generation tree docs bannered; ERAS.md band
  fixed industrial; AI_OPPONENT.md § 11 research-queue grant.
- [x] D4 Sibling sweep of the generation, economy, politics and UI docs (agent, in place).

### Wave 1 — two lanes (worktrees)

**Lane G — BL-1272 (generation without research).** `generation-dev`. Files: `history_sim.*`,
`era_minus_one.cpp`, `tree_effect.hpp`, `*_tree_data.hpp`, the tree generator/lint, the sim
harnesses.
- [ ] G1 Measure, on the blessed history (16 seeds): the median acquisition year of sea legs, the
  Post Roads key and each coastal sea-tech node. Record the numbers.
- [ ] G2 Remove the three invested trees from Invest and every reader; tree modifiers and the
  industry-tree industry-points credit go; replace the three gates with the measured dates
  (`history_sim_params`).
- [ ] G3 Retire `gen_empire_tree_table.js` outputs and generation `tree_lint.js` targets; harness
  assertions updated with a stated cause each.
- [ ] G4 Report movement: `history_sweep` 16 seeds before/after, `world_determinism` x2.
  provides: `history_sim_params::{sea_legs_year, post_roads_year, coastal_naval_ramp}`; removes
  `polity::{empire_,exploration_,industry_}*`, `tree_mod_q`, `apply_tree_effects`.
  consumes: nothing from lane C.

**Lane C — BL-1273 (nation tech state).** `economy-dev`. Files: new `nation_tech.*`,
`digitisation_tree_data.hpp` + `tools/session/gen_tech_tree_table.js`, `world.hpp`,
`components.hpp`, `nation_step.cpp`, `world_save.*`, `tech_gate.*`, `condition_set.cpp`, the band
call sites, `economy_system.cpp` (science), new `tools/verify/nation_tech_harness.cpp`.
- [x] C1 Generator: store JSON → `digitisation_tree_data.hpp` (ids, tier, ring, cost units,
  requirement groups, excludes, deed key, effect slots).
- [x] C2 `nation_tech_state` per nation: held bitset, pool, queue, in-progress remainder; saved at a
  bumped `world_save_version` (`next_save_version.js`).
- [x] C3 Accrual: budget line + staffed Universities + research institutes → pool, per quarter;
  corp `science` folds in (NR-1023).
- [x] C4 Queue: enqueue-with-prerequisites, head funding, overflow, deed-waiting quests, pair guard.
- [x] C5 Retire `earned_techs`/gates/Lua tree (NR-1022); every consumer reads the nation's tree;
  band fixed `industrial` (ERAS.md).
- [x] C6 `nation_tech_harness`: R0–R3 rows; `save_roundtrip`; `world_determinism` x2.
  provides: `nation_tech_state`, `nation_holds(w, nation, node)`, `enqueue_node`,
  `advance_research(w)`, `dg::nodes[]`, `dg::effect` slots.
  consumes: nothing from lane G.

### Wave 2 — on the core (after lane C merges)

- [ ] E1 BL-1274 (tech effects wired): machine effects in the store; wired levers; declared-unread
  register + audit. consumes: `dg::effect`, `nation_holds`.
- [ ] A1 BL-1275 (nation research AI): scorer appends one frontier node. consumes: `enqueue_node`.
- [ ] D1 BL-1285 (quest deed state): per-nation deed history; deed_met wired where the quantity exists. consumes: `dg::effect`, `deed_met`.
- [ ] U1 BL-1276 (tech tree panel): ring render, inspect, plan mode, ACTIONS/question log/ui_elements,
  verify script; Ben's live click. consumes: `nation_tech_state`, `enqueue_node`, `dg::nodes[]`.

### Close

- [ ] X1 BL-1277 (tech wave re-bless): per-cause before/after in world shape; Ben authorises.

## Sprint 50 — logistics and trade flow (opened 2026-10-07)

**Goal.** Goods that exist reach the markets and processors that want them: BL-1217 (inputs
reach processors) to G1 >= 70% pooled on 16 seeds, with flows and refusals visible. The sprint
row in `sprints.json` carries the waves, risk and done-when. Ben's cut (2026-10-07): all nine
items, measure-led, diagnostic lens, extend rather than cut. Built on `worktree-sprint-50`.

**Gates.** Every merge: the item's harnesses, `world_determinism` twice, `save_roundtrip` if the
save moves, a cold `code-reviewer` pass with a fix round budgeted, and the market-viability skill
before/after for any world-mover (multi-tick rows; baselines read by the main session). Ben's
live click for any UI item. One re-bless, last.

### Wave 0 — the instrument

**Gate — BL-1223 (gate logistics row).** Lane: `tools/verify/` only.
- [x] G1 Factor water_pair_probe's dispatcher-order classifier into one shared reader; the
  probe's water rows read identically (R1).
- [x] G2 market_viability's logistics row over every good, multi-tick, with the
  processor-input block (R2), pure reader (R3).
- [x] G3 SKILL.md section (R4).
- [x] G4 Main session: read the 16-seed baseline on this branch; it is BL-1217's R1 input.

**Lens — BL-1222 (trade-flow lens).** Settled (Ben, the lens form, 2026-10-07): player lens,
own flows only; LENSES.md § Trade-flow lens. Lane: `supply_system.*` (a transient record only),
`body_surface_canvas.cpp`, the overlay enum, `question_log.json`.
- [x] L1 The dispatcher's transient player record: shipments + best class per (good, market),
  never read by the sim, never saved; world bit-identical (R1).
- [x] L2 `trade_flow` overlay: arrows, markers, hover, class and width keys (R2, R3).
- [x] L3 question_log entry; ACTIONS entry if the cycle changed (R4).
- [x] L4 Ben's live walk 2026-10-07: glyphs liked (BL-1225 complete); lens did not show him what he looks for - BL-1222 moved to sprint 51. Roads: keep the current schema (Ben).

### Wave 1 — BL-1217 (inputs reach processors), the ceiling lock

Baseline (16 seeds, thin tested first): 47% of input-starved processors have enough of their
input on their own shelf to run, priced over the 2x ceiling. Trace (`ceiling_trace`, cold-checked):
a draw-and-silence PULSE (ores, steel) and PHANTOM background demand (ree alloy, refined copper).
Ben (2026-10-07, the ceiling-lock form): try A and D, each ALONE on 5 seeds, then rule.
Both behind a registry switch, default OFF; no doc changes before the ruling.
- [x] A Lane PRICE (b9480859, unmerged): no G1 lift - 57.0 / A1 56.5 / A2 56.2 on 5 seeds; the ceiling share moves to contended. Inflow is the constraint.
- [x] D Lane PHANTOM (a9019c35): G1 57.0 -> 60.9, G2 52.8 -> 64.4, G3 90.0 -> 91.9 on 5 seeds. Ben ADOPTED it switch on, after cold review (running). A dropped (Ben). BL-1226 (background pull per doc) filed.
- [x] M Main session: readings side by side; Ben's ruling form; write the ruling into MARKETS.md. - ruled (D adopted, A dropped) and written: MARKETS.md step 3 "The pull consumes what it buys".

### Wave 2 — raw supply (widened, Ben, the supply lever form, 2026-10-07)

`inflow_probe` (merged 69c4d56b): processors want 2-4x the raw silica / copper ore / rare earth ore
produced; not staffing, not over-building. Each item diagnosed first (read-only), then fixed and
measured alone on the market-viability skill. G1 70% stays.
- [x] S1 BL-1227 (idle mines): f5cbcde7 merged (4670c7b4) - idle 1588 -> 371, G3 91.8 -> 95.7, G1 flat. Ranking round ee4c10ca HELD: fresh tiles set off a fibre/hides building boom (2949 new sites in play).
- [x] S2 BL-1228 (mine upkeep supply): power never crossed markets - BL-1230 merged 88391b7f; mines at the floor 40.7% -> 21%.
- [x] S3 BL-1229 (steel stays home): merged f785d832 - order is a floor, not a hold. Steel-starved 249 -> 163; G1 flat.
- [x] B BL-1226 merged (split, razed; electronics kept - NR-981); D ON; 16 seeds G1 54.7 -> 55.4, G2 54.4 -> 52.3, G3 88.9 -> 88.7, starved 47.0 -> 35.0. The 5-seed 65.2 was electronics removal moving generation.

### Wave 2b — G1 plants running (BL-1217; IDLE16 rounds 1-4, Ben's round 5 form 2026-10-09)

Targets G1 >= 85% at handoff, G1b <= 5%; sprint extends. Rulings in bb09107e. G1 at t50 deferred with long-term viability (Ben, 2026-10-09).
- [x] D1 DIALHOLD: BL-1235 (dial hold outlasts reflex) - merged 3bca733a.
- [x] D2 PROPELLANT: priced 64.0 on the air route; pad keeps its propellant; seat plants back to auto (NR-986) - rework building (route gate, save v41). - MERGED 2aeb48ef (v41).
- [x] D3 Dial reads stock-fed consumers (grant narrowed 2026-10-09) + base forecast on never-cleared markets - narrowed rework building. - MERGED 6d04dfe1 (v40).
- [x] D4 Rescue reads an unpriced output as floored (AI_OPPONENT, reflex tier). With D3. - MERGED 6d04dfe1.
- [x] D5 Opening stock held, not listed, until the market bids (CORPORATION_GENERATION Pass 4b). - MERGED 54a22ff7 (v39).
- [x] D6 No processor placed beyond its output's want - trace the ~34 refined-fuel plants per seed first. - MERGED 54a22ff7.
- [x] D7 Diagnose t50 mid-chain starvation - probe merged f98d43df; findings deferred with long-term viability.
- [x] D8 16-seed gate after D2-D6 merge (order D5/D6, D3/D4, D2); absolute running/built counts. - integrated gate 39907baf all pass (G1 96.6, G1b 1.9).

### Close — the doc check (Ben, 2026-10-08: "make sure all the various decisions are documented")

Run once every lane has merged, before the re-bless. For each ruling below: (1) it is written in
its owning doc, in state-independent words; (2) the code matches it; (3) no sibling doc still
asserts the overturned claim — grep the OLD wording across docs/ (the same-day-ruling trap);
(4) a backlog item owns any part not yet built. One NEEDS_REVIEW entry per gap found.
Run 2026-10-10. Repeat checks (1) and (3): `node tools/session/ruling_check.js --register
tools/session/rulings/sprint-50.json`; list every dated ruling: `--since 2026-10-07`.
- [x] Sprint cut: all nine items, measure-led, extend rather than cut (sprints.json row 50) — goal line updated to the raised targets
- [x] Trade-flow lens: player lens over own flows; classes; record tagged by corp (LENSES.md)
- [x] Every lens has its own glyph on the strip (LENSES.md § strip; ICONS.md)
- [x] Lever D: background demand consumes; numbers at the split pull (MARKETS.md step 3, 12)
- [x] Background pull split by catchment; electronics stays until the household rung (MARKETS.md)
- [x] Power rides the province grid; market shelf on its centre's grid (LOGISTICS.md § 3a) — grid-level shelf cap added to LOGISTICS § 3a
- [x] An order is a floor, not a hold (MARKETS.md step 4; ACTIONS place_sell_order; NR-982) — SUPPLY § A shipment now says it too
- [x] A mine candidate is priced at its stack rank (AI_OPPONENT.md)
- [x] A processor needs spare reachable supply at t_idle (CORPORATION_GENERATION.md Pass 3)
- [x] A refused processor's draw enters derived demand, tied to reach (CORPORATION_GENERATION.md)
- [x] Generation sized per power grid (PRODUCTION.md § Power)
- [x] The scorer's power estimate reads the grid's shortfall — HELD (AI_OPPONENT.md; mark held) — HELD: code does not do it; no open owner -> NR-991
- [x] The solver prices inputs at the posted price; power read on the grid (PRODUCTION.md) — code reads power pooled only as an OUTPUT of a processing facility - reported
- [x] No bid vs listed supply, and a dead market in play, veto a build; what counts as a bid (AI_OPPONENT.md § 2B)
- [x] Grant: a rival reads its own refused processor as a bid for its own mine (AI_OPPONENT.md § 11)
- [x] A new processor is judged on supply, not stock (AI_OPPONENT.md, processing-facility candidate)
- [x] Targets: G1 >= 85%, G1b <= 5% (market-viability SKILL.md; BL-1217; sprint row)
- [x] G1 at tick 50 deferred with long-term viability (Ben 2026-10-09; sprint row; SKILL.md) — BL-1217 R2 requirement no longer gates t50; owner BL-1248 (plants survive to t50)
- [x] Propellant priced from its inputs (RESOURCES.md, PRODUCTION.md "What is exempt")
- [x] A dial-idled plant is not losing; the hold ends on recovery (AI_OPPONENT.md; BL-1235)
- [x] Grant: the dial reads stock-fed consumers - narrowed same day (AI_OPPONENT.md § 11; § 2B "dial" sentence)
- [x] The dial forecasts at base where no fact exists; rescue reads unpriced as floored (AI_OPPONENT.md)
- [x] Opening stock held until bid; no processor beyond its output's want (CORPORATION_GENERATION.md)
- [x] Road generation schema kept (no doc change; confirm nothing claims otherwise)
- [x] Quick Start; loading bars in a top band (STARTUP.md) — built and merged 7c39a626; Ben's live click passed 2026-10-08 ("Quick Start looks good")
- [x] Unmet want visible to the player in sprint 51 (BL-1222) — written into LENSES.md § Trade-flow lens; owner BL-1222
- [x] Wrap it as a reusable check (a script listing each sprint's dated rulings against their docs) if the pattern holds — ask Ben before adding a skill — tools/session/ruling_check.js + tools/session/rulings/sprint-50.json; a skill is Ben's call
- [x] ADDED: Re-ruled - the background pull leaves one tick of processor want, silenced want included (MARKETS.md step 3, step 12)
- [x] ADDED: What counts as a bid also: off-book want held for the cadence, launch fuel, own-pool upkeep, running consumers; nation want at the capital (AI_OPPONENT.md § 2B; DISCOVERY.md; NR-984)
- [x] ADDED: Generation serves unpowered grids first; an unreachable grid never holds up the others (PRODUCTION.md § Power; NR-985)
- [x] ADDED: Every recipe switch (chase and rescue) is judged on supply; a resume keeps stock (AI_OPPONENT.md)
- [x] ADDED: Grant - spare supply net of household and background draws; generation charges both baskets whole at base, accepted as built (AI_OPPONENT.md § 11; CORPORATION_GENERATION.md Pass 3)
- [x] ADDED: Propellant anchors at 64.0 on the air route; electrolysis only airless, atmospheric only under air (RESOURCES.md; PRODUCTION.md § Chemical Plant; ACTIONS)
- [x] ADDED: A pad's pool keeps its propellant from auto-surplus (MARKETS.md step 4; PRODUCTION.md § Launchpad; SUPPLY.md); rival drain owned by BL-1249 (pad fuel drained)
- [x] ADDED: The seat's dial-idled plants return to auto at the handoff (AI_OPPONENT.md; NR-986)
- [x] ADDED: A recipe-less processor with an unwanted default is not placed; the authored installation and a chartered firm's second works excepted (CORPORATION_GENERATION.md Pass 6)
- [x] ADDED: Roads - a route is priced on the field its destination's flood was built on; the snap bounded at 1.75x (LOGISTICS.md § 4; BL-1252, no parallel roads) — detour-test sentence no longer claims no second road on the raster

### Wave 3 — the shelf economy and trade (extended 2026-10-10; HANDOFF_SHELF_TRADE.md)

Branch `claude/shelf-economy-trade-42f8f4`, cut from `worktree-sprint-50`; merges back there.
Design: TRADE.md, MARKETS.md § The shelf economy. Save v46 (claimed). Calls taken on Ben's
behalf: NR-1029, NR-1012..NR-1017 (NR-1013 is a question: may a rival build a Marketplace).
Baseline on this tip (16 seeds, 50 ticks): G1 96.7, G1b 1.7, G1 t50 87.3, G2 95.6, G3 100;
run/built at handoff 1739/1798.
- [x] S1 BL-1265 (shelf economy) core, main session: pools, held stock, dial draw register, order
  book, auto-surplus, processor and pad reservations retire; every landing (production, arrival,
  capture, procurement) sells at the clear; every buyer buys off the shelf; opening stock placed
  on the shelves; tariff charged at arrival (MARKETS § Tariffs); save v46. World + core compile.
- [x] S2 BL-1266 (trade core), main session: Planetary Marketplace (type, economics, upkeep);
  trade points (Marketplace staffed, Port flat; none on unmet upkeep); capacity table (first
  proposal); manual trades + reserve + verbs; auto trade; `run_trades` in the tick; shipments
  buy at the source, pay the haul, pass the LP cap, land and sell; space lane buys propellant.
- [x] S3 Core harnesses: save_roundtrip (80 PASS), money_conservation (ALL PASS),
  determinism_harness (PASS); world_audit / world_determinism / spectator / history_sim running.
- [x] S4 Harness sweep lane (economy-dev): every other tools/verify harness adapted or retired.
- [x] S5 BL-1269 (trade UI) lane (ui-dev): app compiles; trade surface; Marketplace in Build;
  ACTIONS.json; question_log; scripts. Ben's live click.
- [x] S6 BL-1268 (trade in generation) lane (generation-dev): the history's trade record and the
  Marketplace retrofit at the charter walk; rates proposed by measurement; Part B (points replace
  the Exploration flows) as a plan for Ben.
- [x] S7 BL-1267 (AI trades) lane (economy-dev): pin / unpin / reserve under the § 11 grant.
- [x] S8 Docs lane: sibling docs rewritten to the shelf model; ruling-check.
- [x] S9 BL-1270 (trade capacity table): measured (NR-1030: G1b 5.3 FAIL, the rest pass); awaiting Ben. Put capacity, point rates and
  upkeep to Ben.
- [ ] S10 (all lanes merged and cold-reviewed with fix rounds; 16-seed gate run; air_gate, sea_lane, trades_tab pass; ruling register 0 MISS. OWED: Ben's live clicks, his calls on NR-1012..1019, NR-1021, NR-1029, NR-1030, the re-bless, the merge back.) Integrate every lane; cold code-reviewer round per lane; 16-seed gate; scripted visual
  checks (air_gate, sea_lane); ruling-check; then the one re-bless with Ben's go.

## Sprint 48 — the world moves forward (opened 2026-09-25, CLOSED 2026-10-04)

**Goal.** The world is built once at the Life gate and moves forward through the rounds; Next waits
for its round and nothing is built twice; roads are a tree and round 6's tail lands inside 35 s; a
legend on every lapse round and sea lanes a player can find; a world that never hands the player
too many markets. The sprint row in `sprints.json` carries the waves, the risk and the done-when.
Wave 2's tasks are written here when its lanes open, behind BL-1084's merge.

**Lanes, by file (keep them disjoint):**
- **Cursor** — `hard_coded_world.*`, `world_gen_config.hpp`, `harness_params.hpp`, a new
  `tools/verify/world_cursor_equivalence.cpp`; then the wizard: `app.*`, `startup_screens.cpp`,
  `generation_preview.cpp`. BL-1084 (world built once and moved). Serial inside the lane.
- **Roads** — `road_generation.cpp`, `road_generation_harness.cpp`, `gen_step_costs.cpp`:
  BL-1119 (roads tree and detour), BL-1077's target folded in.
- **Settle** — the economy step's clocks (`economy_system.cpp`, `finish_campaign_world.*`), then
  wherever S1 points: BL-1117 (settle tick one).
- **UI** — `history_lapse.*`, `scripts/verify/sea_lanes.lua`, new legend scripts,
  `question_log.json`: BL-1118 (round legends) + BL-1124 (sea lanes seen).
- **Census** — a new `tools/verify/market_census.cpp`, read-only over `world/*`: BL-1125 (markets
  can die) R1, BL-1003 (pools per market) R6.
- **Main session** — BL-1114 (epoch 0 retired): the flag, `era_band.hpp`, `era_roster.cpp`, the
  harness rows.

**Gates.** Every merge: Release build, `world_determinism` twice (bit-identical),
`save_roundtrip`, the item's harnesses, a cold `code-reviewer` pass, then Ben's live click for
any UI item. World-movers measure their own before/after in their worktree and land behind the
sprint's ONE re-bless, taken last. Save versions: one world bump for the sprint (BL-1098's
`lane_level`, and BL-1125's if its rule reaches the save), claimed by the first lane that needs it
(`next_save_version.js --kind world --claim`). Check `BUILD_REL_EXIT` and `tasklist` before trusting
a Release script's result (a running app locks `build_rel`).

### Wave 1

**Cursor — BL-1084 (world built once and moved).** The item's line anchors predate sprint 47;
the file is 3,027 lines now. Re-read before trusting any `:NNN`.
- [ ] K1 The cursor. `make_hard_coded_world` becomes the composition of resumable stage functions
  over one `generation_cursor` holding what the tail reads as locals today (world, report, naming,
  the Kepler tiles/planet/history/creeds/settlement, corridors, grudges, region polity, treasuries,
  capital market shells, the last span's resume struct). The `stop_after_*` flags become "run the
  composition up to stage N". Byte-identical: every pin holds (R1).
  provides: `generation_cursor`, `gen_life_gate`, `gen_culture`, `gen_empires`,
  `gen_exploration`, `gen_industrialisation`, `gen_tail`, `run_generation_to(stage)`.
  consumes: —.
- [ ] K2 The staged proof. `world_cursor_equivalence`: on the 16 curated seeds, run each stage on a
  faithful copy of the previous stage's cursor and compare to the one-call composition at every
  round boundary (owner_changes, polities, world digest) (R2). consumes: K1's cursor and a cursor
  copy (the world's faithful copy, BL-1034).
- [ ] K3 The reroll path, measured. Release, seeds 0 and 28: holding and copying a closed round's
  cursor against replaying from the Life gate with the fixed span seeds. The cheaper ships (R3).
  consumes: K1.
- [x] K4 The wizard moves the world. The Life round builds the real gate world into slot 0;
  `launch_wizard_history_run(i)` runs only stage i from slot i-1; `invalidate_wizard_rounds_below`
  drops and stale-marks; **Next waits** (disabled while the round runs, a hover naming what it waits
  on); Begin adopts round 6's slot; round 6 plays at the tap's final publish (R4-R7). Selene and
  Pallas move into Finishing; report any digest that shift moves. consumes: K1, K3's choice.
  DONE 2026-09-25 (a0e9c9a2, merged b7aeee9a): held-copy slots [0..3] (gate + each round's close),
  one build at a time, Next disabled with a hover while a round builds, one reroll function;
  the cursor review's three fixes folded in (per-run progress plan, no in-stage flag reads,
  resume_sea_legs nulled, content folds + negative controls). Lane readings: autostart-adopt
  state hash EF627D3AA20F98C8 == cold; peak memory 3.4 GB, dominated by round 6's settled world
  (slots ~118 MB). Selene/Pallas were already in the tail: no shift. begin_adopts_check's two
  "finished ONCE" rows failed on main too (it counted every finish log line) — the checker now
  counts the summary line only. Owed: a question_log entry for round 6's tail caption; the live
  click (R4-R7). Main-session gates and a cold review running.
- [x] D5 BL-1119 round 3 (6177cb83, merged 2775ef57): only layable links enter the tree (NR-945);
  a village is on the network only when its road reaches a town (25-40% had not); R5f live, R5g
  new; road_generation_harness 21 of 21. NR-944 grew (seed 46: 83 of 174 pairs lay no border
  link). Loading-bar weights applied in the main session: roads 38,000 -> 7,500, old-road stamp
  5,500 -> 8,000, the settle 90,000 -> 18,000, `kBorderUnitsPerNation` 12 -> 24.
- [ ] K5 Cold review and its fix round (R8).

**Roads — BL-1119 (roads tree and detour).**
- [x] D1 The floor, measured. Road tiles, spur count and road pass time per village-size floor
  candidate on the 16 curated seeds, Release (R1). The lane stops and reports; the main session
  fixes the floor.
  DONE 2026-09-25 (branch commit e0267b2b; table in scratchpad lane-roads/d1_table.md): THE
  "LATTICE" IS STREET TILES. Population centres cover 49-100% of land (seed 46: 15,240 centres on
  15,240 land tiles) and every centre is a street, so road tiles barely move under any rule (tree
  at floor 0 = old lattice on 15 of 16 seeds). The floor removes the spur mesh (off-street road
  tiles, median 470 -> 25 at 40,000 heads). Size is the population step's key in heads (every
  village's `population` is exactly 10k when roads are laid). Pass time, indicative: old 82 s
  median; tree @40,000 18 s (1 of 16 seeds under 10 s); no spurs 13 s (4 of 16). Border-link
  probes are 56-68% of the remaining searches. Provisional floor 40,000 (~p90). Digests move
  (world_determinism seedA/on 0570E3900D0BD53F -> D356F1A2E9148EDE). road_generation_harness:
  connectivity and determinism pass; "R2 highway tier reachable when qualified" FAILS (0 of 8
  seeds), identically on unmodified b03fd52e — pre-existing, not weakened.
  CALLS FOR BEN: street density (below-floor villages lose their street / the lens draws streets
  apart / fix centre density upstream in POPULATION.md); the floor; border links ending on a
  bare village street (106 of 151 on seed 46 at 40,000).
- [ ] D2 The tree. Kruskal MST, then the detour test (`kDetourRatio`, 2.0: a link only where the
  network route costs more than twice the direct A* route); the percentile rationing applies to the
  loops it admits; the border link rule unchanged; spurs above the fixed floor only (R2, R3).
  provides: `kDetourRatio`, the floor constant. consumes: D1's floor.
- [ ] D3 Old -> new per seed: road tiles, pass time, spurs; `generate_roads` under ~10 s Release,
  else BL-1077's bound as a second step; haulage read against the baseline (R4, R6).
- R5 (the whole tail inside 35 s) closes in the main session with S2.

**Settle — BL-1117 (settle tick one).**
- [x] S1 Time tick 1 by phase inside `run_economy_step` (write-only clocks; the corp AI cadence is
  the first suspect), seeds 0 and 28, Release. Name the phase with its milliseconds (R1). The lane
  stops and reports.
  DONE 2026-09-25 (branch commit 4e7d3cb4, indicative on a loaded machine): NOT the corp AI. Tick
  1 is the settle's FIRST CONVOY COMMIT: `passive_lp_admit` -> `nearest_lp_anchor` loops every LP
  anchor on the body and, on a double miss, floods the whole body from each one (9,038 floods on
  seed 0, 6,079 on seed 28, ~10 ms each; lap 1 ~93 s and ~70 s). Tick 0 commits nothing (no clear
  yet); ticks 2-11 reuse the fields. The fields stay on the world: ~1.7 GB on seed 28, est. ~2.5 GB
  on seed 0. A loaded game's first commit should pay it again (caches clear on load; inferred).
- [ ] S2 The fix (Ben's cut: in this sprint). One per-body multi-source field answers
  `nearest_lp_anchor` (nearest anchor and cost per tile), cached and cleared with the other
  logistics caches, a pure function of tiles and anchors (a harness row asserts warm = cold); the
  clock declaration moves to `economy_system.hpp`. Measure tick 1, the fields alive, and digest
  movement (a named re-bless cause). Check, not fix: whether cache-dependent path costs make a
  save/load continuation diverge. Then the whole-tail reading with D3 (BL-1119 R5).
  provides: the per-body nearest-anchor field. consumes: —.

**UI — BL-1118 (round legends) + BL-1124 (sea lanes seen).**
- [x] U1 A legend per lapse round (Culture, Empires, Exploration, Industrialisation) listing the
  layers that round draws, read from the painter's own predicates, glyphs by the painter's calls;
  its question-log entry; a capture per round (BL-1118 R1, R2).
  provides: the legend's layer predicates. consumes: —.
  DONE 2026-09-25 (736a38aa, merged e4a6370b): one `lapse_layers_drawn(h)` decides per record
  what each round draws; every map pass, the fleets reading and the legend read it; swatches are
  the map's own `paint_*` calls. The Empires cut moved into it. Seed 32 keys: Culture 8 rows,
  Empires 16, Exploration 25, Industrialisation 26. Also fixed: every lapse map clipped its east
  120 px at 1920x1080 (`lapse_map_frame`). round_legends.lua and sea_lanes.lua re-run on main's
  Release build (19:31): exit 0, 0 golden failures. UI-121 catalogued in ui_elements.json.
  FOR BEN: the Empires map draws "Furnaces lit" squares that STARTUP.md § Round 4 neither lists
  nor cuts; four labels drafted where the glossary is silent ("Merchant sail", "Treasury, 1200
  CE", "Seat; slides if moved", "Kin line across water").
- [x] U2 Three lane forms on seed 32's close frame: a brighter core line inside the band, a
  shipping glyph at each end, an arc bowed away from the tie; one capture each, and a temporary
  selector so the live app can show each (BL-1124 R1). The legend names the lane. consumes: U1.
  DONE 2026-09-25 (same commit): a radio row above the Exploration and Industrialisation maps,
  "Sea lane form (temporary, for the pick)", default (a). FOR BEN BEFORE HE PICKS: 13 of seed 32's
  16 lanes draw under 8 px (short hops inside one archipelago); only three are long (136, 81, 36
  px), and only form (b) marks the short ones.
- [x] U3 Ben picks at the live app; the other two forms and the selector are removed; the walk
  (BL-1124 R2, R3; BL-1118 R3).
  DONE 2026-09-25 (70cb329d, merged 9313e35a): Ben picked the bowed arc; (a), (b) and the
  selector removed. Same commit: BL-1134 (roads carried at both seams; roads_carried.lua) and
  BL-1135 (the Culture round's words as the record — a draft for the next walk). BL-1124 R3
  ("finds a lane without a pointer") is read at the next walk.

**Census — BL-1125 (markets can die), BL-1003 (pools per market).**
- [ ] M1 `market_census` on the flipped 1960 world, 16 curated seeds: markets by source (capital
  shell, carve, junction-lowered), shells standing where the polity died after 1200, catchment
  tiles and population per market, the share that clear nothing in the first play year. Read-only
  over `world/*` (BL-1125 R1).
- [ ] M2 BL-1003 R6: generated firms that straddle a catchment line, and whether the landscape
  search winner still validates, on the same world.
- [ ] M3 Ben rules BL-1125's mechanism against M1 (BL-1125 R2); its build joins wave 2.

**Main session — BL-1114 (epoch 0 retired).**
- [x] E1 `--epoch 0` refused with a message; no path maps an epoch to a band; harnesses, verify
  scripts and the seed library moved to 1960; `world_determinism`'s epoch row re-scoped (R1-R3).
  DONE 2026-09-25: refused with exit 1 and a message (Release, 18:00 build); the band path was
  already gone (BL-1101); centre_region_bind and chain_conversion_probe moved to 1960; R3.8 now
  compares epoch 1900 to 1960; world_determinism ALL PASS twice, digests unmoved; save_roundtrip OK.

### Wave 2a (opened 2026-09-25, after Ben's density form)

Ben ruled: markets die by twins, gravity (aim ~20-40 a world) and conquest; centres consolidate
upstream this sprint (BL-1130); the spur floor 40,000 and border links on the network (BL-1119);
the path-cost cache dependence fixed this sprint (BL-1126). Docs: MARKETS.md, POPULATION.md,
LOGISTICS.md §§ 1, 4, 6.

- [x] P1 BL-1126 (path cost reads the cache): `intra_body_path` pure in the ordered pair, the
  destination's field only; L1 matches without the control; plus BL-1117's S2 review fix round
  (tie contract restated, F1 non-vacuous, stale comments). Files: `logistics.*`,
  `lp_anchor_field_check.cpp`. The settle lane.
  DONE 2026-09-25 (a2b3e948, merged f6c87707): L1 MATCHES on ticks 2-11, seeds 0 and 28, no
  control. Each hop is priced toward the anchor, so a destination's field holds O -> D. F2
  reports 2 exact-tie cells on seed 28 (costs identical; within the restated contract).
  Generation floods +50% on seed 0, step 15 doubled -> D6. Cold review running.
- [x] D6 BL-1119 round 4: road generation asks its directed path queries so each destination's
  flood is reused (one deterministic direction per unordered town pair, stated). The roads lane.
  DONE 2026-09-25 (8b921ee6, merged 1364a0ba): town pairs lower tile id -> higher (n-1 floods
  per nation), spurs village -> target, border probes toward the side with fewer endpoints,
  history corridors toward their busier end. History-corridor floods 2,531 -> 288 (seed 0);
  step 15 21.7 -> 2.0 s (seed 0), 37.7 -> 4.2 s (seed 46), indicative; road tiles unchanged
  within 4; harness 21 of 21; its weight 8,000 -> 1,500. Finish on seed 0 (loaded): search 19 s
  + settle 24.5 s — the whole-tail 35 s reading (R5) is owed quiet.
- [x] D4 BL-1119 round 2: the floor constant; border links only on towns and spurring villages;
  `invalidate_logistics_caches` in road generation; the loading-bar weights measured (applied by
  the main session after K4); the highway-tier row's cause. Files: `road_generation.*`, its
  harness, `gen_step_costs.cpp`. The roads lane.
  DONE 2026-09-25 (15ef577a, merged bbf89652): road_generation_harness ALL OK (the Highway row's
  cause was the harness banding nations by id); border links on a bare street 106 -> 0 (seed
  46), but 49 of 174 pairs now have no network endpoint and lay no link -> NR-944. Road pass
  (indicative) seed 0 10.1 s, 28 6.6 s, 46 21.7 s. TO APPLY AFTER K4 MERGES (hard_coded_world.cpp
  progress weights): roads step 38,000 -> ~7,500; step 15 (history roads) 5,500 -> ~8,000;
  `kBorderUnitsPerNation` 12 -> ~24. Cold review running.
- [ ] C1 BL-1130 (centres consolidate): a committed centre census old -> new; villages merge into
  towns; no region carries more centres than its cell holds. Files: `settlement.*`,
  `population_generation.*`, `history_sim.cpp` (urban growth only). A new lane.
  BUILT, NOT MERGED (ad38e422, stopped for Ben 2026-09-25): a rank-size hierarchy inside each
  region, capped to its cell's land; two-pass placement. Pooled over 16 seeds: land under centres
  70.4% -> 31.2% (seed 46 100% -> 40.2%), centres 164,982 -> 73,115, road tiles 168,050 ->
  87,243, markets 4,984 -> 5,643 (more towns pass the carve's gate). What remains: settled cores
  packed one region per tile, province anchors grown 2-3x. THE HISTORY MOVED (synthetic R1 battles
  7 -> 98; seed 40 regions 1,461 -> 2,703), cause not isolated. Calls put to Ben (the BL-1130
  form).
  ROUND 2 (db75a1c2, not merged): the move is three readers of region::centres, measured by
  switching each back to main's count — the campaign prize's centres x 200 term (P) and the
  reach relay's 150/centre rebate (R) look like scale artefacts (sized for the old count); the
  re-settlement gate on razed centres (Z) is a legitimate consequence; the four "stands a centre"
  gates are inert. Water-anchored regions carry no centre: spills 127,226 -> 0. Pooled 16 seeds:
  centres 164,982 -> 69,447, land under centres 70.4% -> 29.6%, road tiles 168,582 -> 86,383,
  markets 4,984 -> 5,329. P and R's reading put to Ben before the merge.
  ROUNDS 3-4 and MERGED (fa6de123, merged 85fc03a1): Ben ruled P and R read urban heads, a
  settled place is worth at least a village, and a razing is counted in people. Seed 40 then
  reproduces main exactly and the synthetic run is 8 battles against 7; the rest is the
  groundless and freeze classes, both from rulings. Pooled: centres 164,982 -> 66,034, land under
  centres 70.4% -> 28.2%, spills 127,226 -> 0, road tiles 168,582 -> 82,543, markets 4,984 ->
  5,180. Still ~4,100 a seed against the ~500 aim: BL-1137, BL-1132 and BL-1133 now running on it.
  Cold review and main's gates running.
- [ ] M4 BL-1125 build, after C1 lands: twins fold and gravity fold at the carve (the reach
  calibrated on the consolidated world), conquest consolidates in the history (`history_sim.cpp`,
  the market marking). The markets lane, opened when C1 reports.

### Wave 3 — the chains (opened 2026-09-25, after the live walk and Ben's two forms)

Ben at the app and after Begin: "massive road networks with population centres on every tile";
centres aim at ~500 a world; more migration in the Industrialisation span; shrinking centres
abandoned below a village's worth (history and play); roads pull toward markets; sea lanes as
currents and inter-continental trade; the lane a bowed arc. The chains run in this order; items
slip to sprint 49 from the END of a chain, never the middle.

- **Density (serial on `settlement.*` / `history_sim.cpp` / `population_generation.*`):**
  C2 BL-1130 round 2 (explain the history move; water regions carry no centre) -> merge ->
  BL-1137 (industrial urbanisation + abandonment; the ~500 lever) with BL-1132 (settle spacing)
  and BL-1133 (anchors join a neighbour) [BL-1133 RE-RULED and MERGED 2026-09-26, 5cab560b: a
  province is its centre's ground; provinces 45,199 -> 30,894, anchors 20,505 -> 6,856; NR-954
  open. BL-1136 two threads MERGED fc884257. BL-1120 + BL-1140 MERGED; BL-1098 MERGED 7238f8ef.
  BL-1132 MERGED 2026-09-26 (89d3bb4b; group `settle-spacing`): spacing 3 tiles and Settle
  scored only where there is room. Pooled: regions 43,130 -> 15,194, one-tile cells 26,290 ->
  371, centres 52,552 -> 42,251, land under centres 22.4% -> 18.0%, land provinces 31,029 ->
  33,749; Settle picks with no room 624/2,161/3,274 -> 0/0/0. War rises (Empires battles
  155,226 -> 247,547, conquests +66%, foundings -65%; Exploration and Industrialisation battles
  about double): a consequence of the freed Settle rounds, a named cause in the re-bless. Main's
  gates and the cold review running. BL-1141 (deepen) and BL-1142 (far pairs) told to merge
  main before measuring] -> BL-1125 (markets: twins, gravity, conquest,
  calibrated on the thinned world) -> BL-1138 (roads pull to markets) -> NR-944's re-read ->
  BL-1107 (culture ground profile) -> BL-1139 (centres abandoned in play).
  BL-1141 (centres deepen) MERGED b591d1e9 (group `centres-deepen`): centres 42,251 -> 22,521
  pooled, land under centres 18.0% -> 9.6%, the history identical. BL-1137 (urbanisation) merged
  with it and REVERTED on main 8cbdbc9d after its cold review (the stream created carrying
  capacity: population 6.08B -> 10.92B; a sack deleted ~40% of a city silently). Rebuild in the
  centres lane under NR-958 (a migrant carries its food; a sack never lowers a ceiling), with
  BL-1141's fixes. BL-1125 (the market folds) waits for it: it calibrates on the thinned world.
  From the 2026-09-26 cold reviews: BL-1146 (the two-firm cap on the grown provinces) is being
  MEASURED now (before BL-1133 -> main; re-read after BL-1141), then Ben's call on the cap;
  BL-1145 (readers of a province's lowest-id tile take its centre's; the census gate) runs after
  BL-1141 lands. Review fix rounds queued in their lanes: spacing (pending ground, a too-close
  count, the cost), search (the six-round proof, sweep labels, the bar weight), sea (a four-way
  lane walk, harness gates, unpriced colonial gates, the cursor digest). Filed for later sprints:
  BL-1143 (the asymmetric hex table) and BL-1144 (the colonial distance gates never bind).
- **Sea (`ocean_currents.*`, history_sim's sea-leg cost and trade record):** BL-1120 (ocean
  currents) -> BL-1140 (sea lanes from trade) -> BL-1098 (the lane tier stamped).
  BL-1120 stage 1 MERGED 2026-09-26 (b80a5b5d): the field, weight 500, wet crossings priced;
  lanes barely move because tribute writes ~90% of uses -- currents bite through trade (BL-1140,
  running) and the stamp's walker (BL-1098). BL-1142 (far pairs across water, cargo against the
  current) and the sea review fixes (a four-way lane walk) BUILT on the lane branch, NOT MERGED:
  cross-water pairs bound 53 -> 538, trade lanes 27 -> 297; its cold review found the ladder
  stale after the landmass change and a seat move that breaks a bound pair -- fix round running
  (NR-959 waits on its ladder). THEN BL-1147 (naval points carry over; Ben 2026-09-26: the
  navy carries, superseding "starts at zero") in the same lane. realm_identity's ratchet expect failed after
  BL-1130 moved the history -> the UI lane is finding whether script or ratchet.
- **UI (`history_lapse.*`, text in `startup_screens.cpp`):** U3 (the bowed arc only), BL-1134
  (roads carried across rounds), BL-1135 (the Culture round worded as the record).
- **Search (`landscape_search.*`):** BL-1136's curve -> Ben picks the round count -> BL-1086
  (search inside generation). BL-1086 and the BL-1136 review fixes MERGED 2026-09-26
  (15da1bd2; group `carve-counts-planned-firms`): markets +0.3% on the spaced world, the six-round
  proof 16/16 with two negative controls, the search bar weight 20000 -> 6000 ms. Open: NR-957
  (firms, specialists or both), the loading screen's charter list now empty on a budget world
  (R4, a UI fix after the cold review). THE SETTLE WEIGHT IS STALE: gen_step_costs read settle
  49.6 s on seed 0 and 10.9 s on seed 28 under load, against ~18 s after BL-1117 -- a quiet
  re-read is owed with BL-1119 R5 (the 35 s tail) before anything is concluded.

### Wave 3b (opened 2026-09-27, after Ben's density calls and fleet forms)

- **Density:** BL-1149 (scale credit from the works) on the centres lane's branch -> BL-1137's
  rate ladder (6 / 9 / 12 / 18 per mille) -> Ben picks the rung -> BL-1137 merges. Parallel on
  main: BL-1150 (a centre's province fill crosses the settled line, NR-954 B; measured first).
  Then BL-1125 (market folds) on the thinned world, and the chain as above.
- **Firms:** BL-1146 (the firm cap scales with the centre's rung, NR-960 B). NR-957 ruled B (the
  carve counts firms and specialists, as built; doc only). After it and BL-1137: BL-1151 (the
  seat menu re-anchored; not this sprint unless Ben pulls it).
- **Sea:** BL-1142 and BL-1147 MERGED and gated (572a0afb; carry-over at 0). BL-1152 (fleets
  project power, NR-961): a fleet bounds its army, the target and its mutual-defence partners
  project power that falls with distance from their ports, and an out-projected crossing never
  sails; measured first; then the carry-over ladder again and Ben picks its rung.

Then the one re-bless, each cause named with its own before/after (split it before any cause
goes unmeasured).

## Sprint 47 — one history, told through the rounds (opened 2026-09-24)

**CLOSED 2026-09-25 (Ben: "I'll accept this as sprint 47 complete"; v0.1.26).** Every task below
is terminal; the groups and delivered rows are archived. BL-1084 (the world built once and moved)
and the wave-3 stretch carried to sprint 48 (`NEXT_SESSION.md`).

**Goal.** The wizard reads as one history: the world is built once at the Life gate and moves
forward through every round with nothing recomputed; rerolls are per stage; round 6 absorbs
Begin's work and closes on the map the campaign opens on; a realm keeps its colour, shade and name
from the Empires round to the seat card; each round carries its flair (arrows, hard borders,
fleets, works chartered). The rulings record is `drafts/sprint-47-rulings.md`; the sprint row in
`sprints.json` carries the waves, the risk and the done-when. Items are promoted here as each lane
opens; a lane's tasks are written by the main session before its agent is briefed.

**Lanes, by file (keep them disjoint):**
- **Generation seams** — `hard_coded_world.*`, `era_minus_one.cpp`, `world_gen_config.hpp`,
  `startup_screens.cpp` (the worker/slots only): BL-1083 (one seed per span) then BL-1084 (the
  world built once and moved). Serial; the cursor proof gates every UI lane below.
- **Core / Begin** — `app.cpp`, `app.hpp`, new `world/finish_campaign_world.*`,
  `world/campaign_settle.*`, `harness_params.hpp`: BL-1085 (Begin retired into round six),
  BL-1108 (quit-during-build crash, Light). Then BL-1086 (search inside generation, stretch).
- **World-movers** — `history_sim.*` (the subjection block; the end-of-run block), `era_band.hpp`,
  `law.cpp`: BL-1096 (purchase verb) + BL-1097 (sea legs recorded) in one lane; BL-1101 (band from
  history); BL-1102 (tariff posture derived). Then BL-1098 (lane stamp, stretch).
- **Identity (UI)** — `history_lapse.*`, `presentation.cpp`, `nation_generation.*`,
  `seat_screen.cpp`, `tile_inspector.cpp`: BL-1087 (colour) → BL-1088 (name) → BL-1089 (nation);
  BL-1090 (hard borders), BL-1094 (marks), BL-1106 (names and voice) beside them.
- **Rounds' flair (UI + record kinds)** — `history_lapse.*`, `era_timelapse.hpp`,
  `save_game.cpp`, `generation_charts.cpp`, `settlement.*`: BL-1091 (from Life to people) →
  BL-1092 (routes and splits); BL-1095 (fleets and ties); BL-1099 (works chartered events);
  BL-1100 (rung crossing); BL-1104 (Culture record saved); BL-1107 (ground profile, stretch).

**Gates.** Every merge: Release build, `world_determinism` twice (bit-identical), `save_roundtrip`,
`save_envelope_roundtrip`, the item's harnesses, a cold `code-reviewer` pass, then Ben's live
click for any UI item. World-movers land behind the sprint's ONE re-bless, taken once after the
last of them. Save versions: one envelope bump and one world bump for the whole sprint, each
claimed by the first lane that needs it (`next_save_version.js --kind envelope|world --claim`).

**Owed live clicks carried in:** BL-1068, BL-1072, BL-1073, BL-1076, BL-1080 (round 6, the wait,
Begin adopts, select company, industry heat). BL-1078 closes with BL-1085.

### Close-form tasks (Ben, 2026-09-25) — owed before the live clicks

Ben's close form carried BL-1084 and wave 3 to sprint 48 and ruled the open calls; four rulings
change built sprint-47 surfaces. Each is small; each is done before its item's live click.

- [x] C1 BL-1083 (span seeds per round): remove the Culture round's Reroll (NR-931 C, STARTUP.md
  § Each pass round is rerollable); `span_seed[0]` stays folded, zero-neutral. R3 is re-read as
  "the Culture round offers no reroll" and `span_seed_isolation` S0 re-scoped to assert the walk is
  seed-free; R7 closes with it (the per-span rule is written).
  DONE 2026-09-25: the Reroll row carries "The migration follows the ground. Reroll the Life round
  to change it." at the button's height; `verify.wizard_span_seed(k)` added; span_seed_isolation
  ALL PASS (S0 re-read), history_lapse_press.lua 0 golden failures; R3 and R7 complete, R6's live
  text re-read.
- [x] C2 BL-1090 (hard borders by people share): the heavy stroke draws on edges between two
  different realms only, never the coast (NR-937 B); the 10% on / 6% off pin is unchanged. Re-run
  its capture scripts.
  DONE 2026-09-25: both frontier passes gate the heavy stroke on both keys >= 0;
  history_lapse_hard.lua 0 golden failures; the 1000 CE capture shows heavy strokes between realms
  and thin coasts. R2 re-read; R3 (live) pending.
- [x] C3 BL-1099 (works chartered events): the origin sentence collapses on agreement — "under
  <nation>, its own realm since <year>" (NR-941 A) — and "since" walks back through the earlier
  records while the same polity id holds the region (NR-939 B); `seat_screen.cpp`, with
  `seat_pick.lua` and `history_lapse_works.lua` re-read. Before R5's live click.
  DONE 2026-09-25: seat_pick.lua and history_lapse_works.lua 0 golden failures; the verify
  world's briefing reads "…under Guashe These, its own realm since 400 BCE." (was "…the realm of
  Guashe These since 1660 CE").
- [x] C4 BL-1085 (Begin retired into round six): a per-tick progress tap on the settle so the
  round-6 bar moves through tick 1 (NR-932 C; the cost itself is BL-1117, settle tick one cost).
  PARTIAL 2026-09-25: the inner bar counts laps (12 x 6), not ticks, and the finish names the
  slowest tick's laps. gen_step_costs --finish 0 (Release): LONGEST STILL 38.38 s (NR-932 read
  90.91 s), and tick 1's 38.5 s is ALL `run_economy_step` (38453 ms; the other laps 33 ms). The
  bar still holds for that one lap. ACCEPTED at lap grain (Ben, 2026-09-25): the stop is a real
  cost and BL-1117 (settle tick one cost) removes it; no tap is threaded into `run_economy_step`.

### Wave 0, lane G (generation seams) — BL-1083 (one seed per span). Group `span-seeds-per-round`.

MERGED 2026-09-25 (7bf2bac0, fix round 8889487a): gates green, R3 fails by design (NR-931), R5/R6 owe Ben's click.

- [ ] T1 `world_params::span_seed[4]` after `era_seed` (hard_coded_world.hpp:40-63), zero by default,
  the fold rule in its comment; the stale `era_seed` comment rewritten. provides: the field.
  consumes: nothing. (R1)
- [x] T2 each span folds ONLY its own counter, additively with an odd multiplier so zero is neutral:
  `era_minus_one_sim_seed` / `exploration_sim_seed` / `industrialisation_sim_seed`
  (era_minus_one.cpp:315, :382, :446) take span_seed[1..3]; the `run_settlement` seed
  (hard_coded_world.cpp:919) folds span_seed[0]. provides: the folds. consumes: T1. (R1, R2, R3)
- [x] T3 `same_world_params` compares the four (app.cpp:514-534); the reroll handler bumps
  `span_seed[lapse_index]` instead of `era_seed` (startup_screens.cpp:1647); invalidation unchanged.
  consumes: T1. (R4)
- [x] T4 the save envelope writes and reads the four under a claimed envelope version
  (`next_save_version.js --kind envelope --claim "BL-1083 span seeds"`; save_game.cpp:88-111);
  `save_roundtrip` and `save_envelope_roundtrip` green. consumes: T1. (R4)
- [x] T5 the turbulence lean's own dirty path: invalidate Empires onward and relaunch round 4 at
  once, no `m_wiz_dirty` (startup_screens.cpp:1573-1585; app.hpp:287-321). (R5)
- [x] T6 a headless check that span_seed[2]=1 leaves the migration and Empires records identical and
  changes Exploration, and span_seed[0]=1 changes the migration (a `tools/verify` harness or a
  `--verify` script; name it in the group). (R2, R3)
- [x] T7 seed library entries and harness fixtures that set `era_seed` still build; STARTUP.md's two
  sections re-read against the built behaviour; Release build; `world_determinism` twice; Ben's
  live click (R6, R7).

### Wave 0, lane C (core / Begin) — BL-1085 (Begin retired into round six). Group `begin-retired-into-round-six`.

- [x] T1 promote the settle tick body from `tools/verify/harness_params.hpp:569-639` into
  `src/world/campaign_settle.{hpp,cpp}` (`run_settle_tick`, `run_settle`); `app::step_economy`'s
  world half and the harness mirror call it; `begin_adopts_check.js` PASS and the 16-seed
  `--digest-check` unchanged before anything else moves. provides: the one settle function. (R1)
  DONE 2026-09-24: `run_settle_tick` / `run_settle` (k_campaign_settle_ticks = 12); step_economy,
  run_app_validation_tick, run_app_live_window all call it; begin_adopts_check 12/12 PASS. The
  `--digest-check` is OWED to the main session (the brief bars player_seed_sweep in a lane).
- [x] T2 `src/world/finish_campaign_world.{hpp,cpp}`: the world-only setup halves, the band (from the
  epoch until BL-1101 lands), `assign_default_recipes`, the stockpile budget, the search, the winner
  apply, the recipe pass, the twelve-tick settle; returns the winner score and the charter report.
  consumes: T1. (R2) DONE 2026-09-24: `finish_campaign_world(w, report, reg, params, cfg, progress)`
  — the report is a sixth argument (seed_genesis_history reads it); `campaign_band_from_epoch` is
  the one band body BL-1101 replaces; `campaign_search_params` is the search's one keying.
- [x] T3 the registry loaded from Lua on the main thread before the round-6 launch (the `m_works`
  pattern) and a copy handed to the worker; `wizard_world_cache` carries the banded copy, the score
  and the report; Begin moves them out. consumes: T2. (R3) DONE 2026-09-24: `load_recipe_registry`
  + `slot->registry = m_registry` at both launches; seat_pick_check 13/13 PASS on 19575BBC3B912558.
- [x] T4 the round-6 lambda calls `finish_campaign_world` after `make_hard_coded_world`; the label
  table widened past 16 with "Searching the landscape" / "Proving the field" and measured weights
  (re-measure the search in Release first and write the number into the item). consumes: T2. (R6)
  DONE 2026-09-24: labels 16/17, `generation_step_slot_count` 18, `weight_after` on the sink;
  `gen_step_costs --finish 0 28` (Release): search 28,801 / 12,623 ms, settle 113,922 / 68,832 ms
  → weights 20,000 / 90,000; the search reports per evaluation on the inner bar. ONE settle tick
  (tick 1) runs 44-62 s on seed 0 — the bar holds still through it (NEEDS_REVIEW, main session).
- [x] T5 Begin: waits on round 6's future (never a second build); adopt path moves everything;
  the cold worker calls the same function; the twelve ticks' presentation half dropped;
  `m_econ_steps = 12`; STARTUP.md § Handoff re-read against it. consumes: T3. (R4, R5)
  DONE 2026-09-24: `m_begin_waits_round6`, `try_adopt_wizard_world`, `launch_cold_build`; the
  balance series is seeded from the seated corp's filed returns in finish_new_game; the validation
  members and the `[validation phases]` print are gone; the doc reads as built.
- [x] T6 `run_serve` adopts; `run_verify` unchanged; `--autostart-windowed` waits on the future;
  `harness_params.hpp` mirrors call the promoted functions; `begin_adopts_check.js`'s log proof
  re-pointed; `seat_pick_check.js` PASS. consumes: T5. (R7) DONE 2026-09-24: `--serve --ticks 1`
  prints state_hash=19575BBC3B912558 == `--autostart`'s; the windowed walk now launches each lapse
  round on arrival (it never had) and logs "round 6 is still building: waiting" → "adopted".
- [x] T7 Release build; `world_determinism` twice; both check scripts; Ben's live click — Begin after
  the playback opens the seat with no freeze. (R8) BL-1078 closes here. 2026-09-24: Release build
  green; world_determinism 17/17 twice, digests identical; save_roundtrip 63/0;
  save_envelope_roundtrip 34/0; both scripts PASS. OWES Ben's live click (R8).

### Wave 0, lane W1 (world-movers, the subjection block) — BL-1096 (purchase verb) then BL-1097 (sea legs recorded). Groups `purchase-verb`, `sea-legs-recorded`.

MERGED 2026-09-25 (747a5bf4) with the producer line and the Empires-span gate added on merge; T7 (the round trips, the fidelity harness, Ben's click on the lane line) closes with the wave-0 gate run and the click.

- [x] T1 `purchase_price_q(native_seat, params)` beside `choose_subjection_native`; params
  `subjection_purchase_rate_q` / `subjection_purchase_floor` on `history_sim_params`, validated,
  zero-disabled. (1096 R1, R2) — plus `subjection_verb` (the pure fork) and
  `subjection_purchase_params_valid`; pinned 2000‰ / 400 after the 16-seed grid.
- [x] T2 the fork inside the BL-934 block (history_sim.cpp:3817-3918): BUY when the native seat
  has a port window and the price is affordable — debit/credit, `subject_kind = 0`, no grudge,
  shares untouched, `province_bought` noted, counters; else TAKE as today; the header comment at
  history_sim.hpp:2718-2731 rewritten. (1096 R1, R3, R4)
- [x] T3 `province_bought` on `lapse_event_kind` (append-only) and its ticker caption; the
  envelope bump claimed (`next_save_version.js --kind envelope --claim "BL-1096/1097 kinds"`) or
  shared with BL-1083's claim if it landed first. (1096 R4) — v22 claimed by this lane.
- [x] T4 exploration_sim_harness: the price-fork case and the control equality; exploration_sweep:
  the bought/taken split; the 16-seed reading written into the item. (1096 R2, R3) — T9, R3d,
  R3e; R3b moves by one purchase (tribute +400) and is left for the sprint's re-bless.
- [x] T5 `sea_leg{a,b,uses}` on the sim state and the two span outputs (folded, sorted, validated);
  `note_sea_leg` at the three sites; `sea_lane_opened` at `sea_lane_tier1_uses` (default 4).
  (1097 R1, R2) — the generation wiring `dp.resume_sea_legs` in hard_coded_world.cpp:1502 is
  the main session's line (lanes G/W2 own the file).
- [x] T6 round 5's lane bake and draw, its own water layer; the sweep column; EXPLORATION.md re-read
  against the build. (1097 R3, R4, R5) — a dashed sea-blue stroke; no colonial tie is drawn
  today, so "distinct from a tie" is by hue and idiom, not against a drawn tie.
- [x] T7 Release build; `world_determinism` twice; `save_envelope_roundtrip`;
  `industrialisation_sim_harness --fidelity`; cold review; Ben's live click on the lane line.
  — no app build in the worktree (FetchContent); `save_envelope_roundtrip` pulls ImGui and is not
  buildable by the Lua harness script; the rest ran on the branch; cold review and the live
  click are the main session's and Ben's.

### Wave 0, lane W2 (world-movers, the band) — BL-1101 (band from history). Group `band-from-history`.

MERGED 2026-09-25 (f954a0fc): the one band body is campaign_band_from_world; all 16 library seeds derive industrial (NR-934); R4 closes with this tree's gate run.

- [x] T1 derive `world::campaign_band` at the Industrialisation fold (after the validator,
  hard_coded_world.cpp:~1571) from the polities' materials capacity; persist it (world save
  version claimed, `--kind world --claim "BL-1101 campaign_band"`). (R1)
- [x] T2 `load_economy` and `load_game_from` apply the world's band; retire
  `industrial_band_from_year` / `era_band_for_epoch`; the ten harness call sites read the world's
  band through `harness_params`. Touch app.cpp in the two application sites only (lane C is in
  the same file). (R2)
- [x] T3 history_sweep column: polities crossed / max materials capacity / derived band per seed
  across the 16 curated seeds; the reading written into the item. (R3)
- [x] T4 `begin_adopts_check.js` PASS; `--epoch 0` vs `--epoch 1960` opening hashes reported;
  `save_roundtrip`; Release build; `world_determinism` twice; the docs re-read. (R4, R5)

### Wave 0, lane W3 (world-movers, the end-of-run block) — BL-1102 (tariff posture derived). Group `tariff-posture-derived`.

MERGED 2026-09-25 (cc5e51d1); T3 closes with the wave-0 gate run; the stale enactment comment at hard_coded_world.cpp:~1936 is fixed after the gates.

- [x] T1 the stated formula for `protection_q` from scarcity_q, trade_flows and culture_preference
  at the end-of-run block (history_sim.cpp:~7857), independent of `boundary_year`; the comment and
  INDUSTRIALISATION.md § What crosses into play carry the arithmetic. (R1)
- [x] T2 `seed_national_tariffs` writes at least one LAW-IMPORT-TARIFF-* law on the verify seed;
  the posture spread across the 16 seeds reported and written into the item. (R2, R3)
- [x] T3 Release build; `world_determinism` twice; digests recorded for the re-bless. (R4)

### Wave 0, Light — BL-1108 (quit during a build crashes). Folded into lane C (same file).

### Wave 1 (opens when BL-1083 lands), lane I1 (identity) — BL-1087 (colour) → BL-1088 (name) → BL-1089 (nation). Groups `realm-keeps-its-colour`, `realm-keeps-its-name`, `realm-becomes-nation`.

- [x] T1 (1087) pinned slots on the record and in `assign_polity_colours` (history_lapse.cpp:~640-760):
  pins set at launch from the predecessor's slots and re-pinned at its landing; greedy for the
  rest; the clash and dead-slot rules; a history_sweep column counting pinned clashes on the 16
  seeds, read before the rules are fixed. (1087 R1, R5)
- [x] T2 (1087) the lineage palette built for every lapse (startup_screens.cpp:~181-224); polity hue
  from the founding family's wedge with a greedy within-wedge offset (presentation.cpp:~416-447
  replaced); the polity's culture from the founded region's plurality; the CVD check recorded.
  (1087 R2, R5)
- [x] T3 (1087) the culture base under the fill on rounds 4-6 from `culture_changes` plurality; the
  carry fade lands on it; the shade ratchet (civilisation_formed / ROSE) carried by id. (1087 R3, R4)
- [x] T4 (1088) `polity::name` coined at `founded` via `coin_lexicon` over the founding region's
  speech; a `polity_name` table on the record beside `region_name`, carried by id; board and ticker
  print it. (1088 R1, R2)
- [x] T5 (1088) the UI-side capital-at-year fold (founded + capital_moved) placing the seat dot and
  the 1200 burst; the resume re-emit → a ticker-silent `inherited` kind (append-only; the envelope
  bump); 'A people settle at X' for an ownerless founding. (1088 R3, R4, R5) DONE 2026-09-25: the
  fold is `polity_capital_moves` / `polity_capital_at` (world/polity_identity.*) baked at record
  time and BL-1094's `rest_seat` widened to `founded` + `inherited`; the seat dot, the 1200 burst
  and the marks read it. Kind 20 `inherited` (era_timelapse.hpp, save_game.hpp's v22 list) replaces
  the `founded` re-emit on the resume path only, the ticker filters it, and
  `industrialisation_sim_harness`'s resumed-open check counts both kinds. Prose: "X rises at Y" /
  "A people settle at X". Headless: `realm_names_check` N3 — seed 0's exploration open states 46
  realms inherited and the industrialisation open 45, 0 founded at either open.
- [x] T6 (1089) `polity_names` on `nation_params`; Pass 5 follows the fold representative through
  the Pass 2c merge and inherits the realm's name; merge rule A; ownerless ground coined; the
  headless check that every nation with a founding realm carries its name. (1089 R1) DONE
  2026-09-25: `nation_params::polity_names` filled by `polity_names_at_close` span by span;
  `merge_undersized_nations` records `absorbed_into` and the compaction; Pass 5 coins for every
  nation as before (name_rng untouched) then copies the surviving seed's realm name over it; the
  fold record (`nation_fold_record`) rides the report. The headless check is NEW
  `tools/verify/realm_names_check.cpp` (built with build_lua_harness): on seed 0 ALL PASS — 227
  polities named on each of the three records, 454 shared ids and 0 renamed, 38 nations all of a
  realm carrying its coined name verbatim, 7 absorbed realms listed, 0 ownerless.
- [x] T7 (1089) the per-world nation → slot table set at Begin/load from the saved report and read in
  `nation_colour` (hash as fallback): the border band, the seat map, the carve and the Ages view
  agree; the seat card lists absorbed realms and cites the city's region; the nation-count line.
  (1089 R2, R3) DONE 2026-09-25: `app::pin_nation_colours_from_report` (startup_screens.cpp) at
  Begin (adopt and cold) and on load sets `ui::palette`'s nation table from the wizard's last
  landed round, else re-derived from the report over `polity_identity`'s own walk; `nation_colour`
  reads it first; the carve colours by realm off the tap's `nation_polity`; the Ages view reads
  `realm_colour`; the seat card's nation line names the realm / lists what it absorbed, the HQ line
  cites the region, the header counts realms / absorbed / ownerless. The resumed session found the
  UI half had never compiled (a missing `ui/presentation.hpp` include and `wizard_lapse_round_count`
  reached from a free function) — fixed, Release build green.
- [ ] T8 Release build; `world_determinism` twice; `save_envelope_roundtrip`; `begin_adopts_check.js`;
  the verify captures named in the groups; cold review; Ben's live click across the 1200/1660 seams
  and into the seat. (all R6/R5) 2026-09-25, the headless half DONE: Release build green in the
  worktree (two compile faults fixed, see T7); `world_determinism` twice ALL PASS and identical run to
  run — seedA/on 6DBC0094F0B6B0EF, seedB/on 95EEAD1204FD31AC, seedA/off 4834366D19271E5F; the A/B
  with the inheritance line off returns main's own 5BA2EE1EE993C201 / 4F7BBD76AEEF3431 /
  4834366D19271E5F, so BL-1089's name inheritance is the only mover (recorded for the sprint's
  re-bless); `save_envelope_roundtrip` PASS with the two v22 blocks pinned to literals;
  `begin_adopts_check` 12/12, adopted == cold; `realm_identity.lua` (new) and `seat_pick.lua` PASS
  with the captures eyeballed (both seams, 800 CE, the ratchet pair, the re-seat, the seat canvas
  with the realm line and the header count); `realm_names_check` (new) ALL PASS;
  `industrialisation_sim_harness --seeds 0 --through 1960` exit 0. OWES the cold review (no reviewer
  agent is reachable from this lane) and Ben's live click across the 1200/1660 seams and into the
  seat (1087 R6, 1088 R6, 1089 R5).
  COLD REVIEW DONE and its FIX ROUND landed 2026-09-25 (main merged at 1889f642 first; both name
  tables sit at the record's tail, BL-1106's three then BL-1088's `polity_name`, in `w_timelapse`
  and `r_timelapse` alike; `inherited` is silent under the tiered ticker). Six findings, six fixes,
  one commit each: (high) a landed round is derived on demand at the hand-over
  (`derive_lapse_for_handover`) and an already-open successor is re-pinned when its predecessor
  lands, so Next-during-the-wait keeps the seam; (medium) every record rasters over its own
  regions (`lapse_from_report` cuts the anchors to `region_stride`) in the wizard, the Begin/load
  derivation and the sweep, and the adopt path prints how many realms the wizard's table and the
  derivation disagree on; (medium) a load checks the wizard's record against the loaded report
  before trusting its table, and a cold build after a wizard run wears none; (low) STARTUP.md and
  the item say pinned/pinned as the code does; (low) ROSE reads the founding size carried by id
  (`rose_start` / `rose_fired`), once per life; (low) the requirement rows name their scripts.
  GATES on the fixed tree: Release build green; `save_envelope_roundtrip` and `save_roundtrip`
  PASS; `world_determinism` twice ALL PASS, digests unmoved (6DBC0094F0B6B0EF / 95EEAD1204FD31AC /
  4834366D19271E5F); `begin_adopts_check` 12/12, adopt == cold BB0457AAD5205D34;
  `realm_identity.lua` 24/24 (1200 seam 64 shared / 63 kept / 1 re-slot; 1660 seam 53 / 52 / 1),
  `seat_pick.lua` and `names_and_voice.lua` green, captures re-eyeballed; `realm_names_check`
  ALL PASS. Still OWED: Ben's live click (1087 R6, 1088 R6, 1089 R5). The sweep's pinned-clash
  column RE-READ on main with I1 merged (2026-09-25, 16 seeds, per-record raster): 75 clashes
  at 1200, 5 at 1660, on 13 of 16 worlds; 80 re-slotted, 590 dead-slot, 0 spills (was 101 / 18
  over the 1960 raster) -- written into 1087 R5.

### Wave 1, lane I2 (frontier and marks) — BL-1090 (hard borders) then BL-1094 (marks). Groups `hard-borders-by-people-share`, `marks-that-earn-their-place`.

- [x] T1 (1090) history_sweep column: the people-share distribution per world on the 16 seeds and the
  count a candidate threshold bolds; the threshold and hysteresis fixed from it and written into the
  item. (1090 R1) DONE 2026-09-25: the BL-1090 block (distribution, five candidates, dips, hysteresis
  margins, and the PINNED pair walked as the map walks it); 16-seed reading in the item's design —
  20%+ bolds nothing anywhere, 15% one realm on one world, 10% on 6 of 16 worlds and none on the
  city-state worlds; deepest single-step dip 39‰. Pinned on 100 / off 60 (history_lapse.hpp).
- [x] T2 (1090) the per-owner hard flag with hysteresis; both frontier passes (history_lapse.cpp:~979-985,
  ~1000-1013) draw 2 px dark + 1 px inner stroke in the realm's colour; the board bolds; the flag
  carries by id into round 5. (1090 R2) DONE 2026-09-25: `lapse_hard_walk` bakes a per-step bitmap
  at finish (seeded from `hard_carry`), both passes read it per edge, the board faux-bolds the seat
  and share (one face only); the carry is set at launch, at landing and on the `--verify` adopted
  path (startup_screens.cpp, beside the slot inheritance). Capture history_lapse_hard.lua: at
  1000 CE on seed 0, Zeihei Meize (10.5%) and Tume Memma (9.0%, held by hysteresis) draw hard and
  bold; Ruke Rate at 9.5% stays plain; round 5 opens at 1200 with three rows bold by the carry alone
  (none above 10% at that step). The pinned pair walked on the six bolding worlds agrees with the
  captures (seed 0: 2 at 1000 CE, 3 at the close).
- [x] T3 (1094) the four marks with their glyphs, the capital-moved slide (on I1's fold — if I1 has
  not landed, slide old → new from the event's `other` region directly), the Post Road pulse; no
  other kind marks; STARTUP.md § Identity across the rounds matches. (1094 R1, R2) DONE 2026-09-25:
  pass 3f in draw_lapse_map (ring / crack / diamond / slide table) and the pulse in 3b; I1's fold was
  not on the base, so the slide's endpoints are the event's `other` → `region` and the crack's parent
  end is `polity_seat` (one lookup, `seat_region_of`, to re-point when the fold lands); the marker
  switch comment restated; the doc's list matches the built set, no edit needed.
- [ ] T4 captures per kind on a library seed; Release build; cold review; Ben's live click. (R3s)
  2026-09-25: Release build green in the lane's worktree; `history_lapse_hard.lua` (round 4 at
  1000 CE and the close, round 5's opening) and `history_lapse_marks.lua` (every kind on seed 0 at
  the event and half a window later, the diamond two windows on, the Post Road on round 6) both
  PASS with the clipping ledger clean; the marks are eyeballed on the crops (ring / crack / diamond /
  pulse; the slide's mid-frame is captured but not identified by eye). OWES the cold review and
  Ben's live click (1090 R3, 1094 R3). Note for the click: at 1920x1080 the map's right 116 px sit
  past the pane's clip (`map_nudge_x`), so a mark there is off-screen on that layout.

### Wave 2 (opens as wave 1's lanes land), lane F1 (Culture) — BL-1091 (from Life to people) → BL-1092 (routes and splits). Groups `from-life-to-people`, `routes-and-splits-on-the-map`.

- [x] T1 (1091) the chain table: Life = water..legacy, Spend alone in a third group captioned for the
  History ledger (generation_charts.cpp:~30-43); the Legacy panel as the round's closing fold; the
  Drawdown lean row moves from Culture (startup_screens.cpp:~1555-1558) to Life under it. (1091 R1)
  DONE 2026-09-25 (lane F1): the ledger's third tab reads Spend; round 1's globe draws the drawdown
  so the lean shows on the round that takes it.
- [x] T2 (1091) `cradle` on the enum (append-only; the envelope bump); cradle names and packages as
  two pure-output records on `settlement_state` (settlement.cpp:~859-875 coins them), resolved
  read-side in `build_migration_timelapse`; the ticker's opening lines. (1091 R2)
  DONE 2026-09-25: kind 23 (21/22 held for F3); the records ride w_settlement's tail under
  version 22 with a roundtrip fixture; world_determinism twice, digests unmoved.
- [x] T3 (1091) the globe held through the Culture wait and cross-faded into the map under a 2400 BCE
  stamp (startup_screens.cpp wait branch ~:1325-1365 and the carry gate ~:473); the body name on
  every lapse header. (1091 R3)
  DONE 2026-09-25: a true cross-fade over the opening tenth of the span (`lapse_globe_fade`),
  framed by the one `lapse_map_frame` rule; the stamp reads "<body>  <year>" on every lapse round.
- [x] T4 (1092) region-grain kin arrows baked from the change list and `culture_split` parents,
  dashed over water by the kin bake's own `crosses_water` sampler (`k_kin_dash_water_tiles`, two
  interior tiles; not `lapse_corridor_over_water`'s majority rule); parent-then-daughter changes per
  `culture_recultured` entry in the fold; the board census in place of folded-daughter lines; the
  400 BCE playhead clamp and caption. (1092 R1-R4)
  DONE 2026-09-25: the kin bake is its own pass with its own two-tile water sampler (the road
  sampler's majority rule reads a strait as land); `region_reculture` carries the anchor so the
  fold finds the live region; the fold reads each region's founder, not the drifted plurality;
  the clamp is `world_params::empires_start_year`, captured on library seed 9 (143 years over).
- [ ] T5 the verify captures named in the groups; Release build; `world_determinism` twice;
  `save_envelope_roundtrip`; cold review; Ben's live click. (R5s)
  PART DONE 2026-09-25: life_to_people.lua, routes_and_splits.lua (seed 13 for the hop) and
  culture_overrun.lua (seed 9) green on the lane's Release build; world_determinism twice, digests
  unmoved; save_envelope_roundtrip PASS. COLD REVIEW DONE 2026-09-25 (fix-round: R4's seed re-pinned, the
  dash threshold named + NR-942, the cradle-line bound made honest; the re-review returned merge,
  `cddf6c08` merged `23bc50b3`). OWED: Ben's live click (the R5s).
  FOUND ON THE WAY: `verify.new_world` had been a no-op since BL-1085 (setup_world builds only
  into an empty world); restored, and seat_pick.lua's S5 re-reads its pick on the rebuilt world.
  MAIN 2026-09-25: the other script on that binding, recipe_workforce.lua, went red on the real
  rebuild (out=0.0 at 100 %); measured over twelve ticks on both worlds the facility had no inputs
  (the old pass was one tick of leftover settle stock), so the script now stocks its inputs itself
  through the new verify.stock_building_inputs and is green (0 % -> 0.0, 100 % -> 15.2) -- `b7726c90`.

### Wave 2, lane F2 (Exploration) — BL-1095 (fleets and ties). Group `fleets-and-ties`.

- [x] T1 `navy_stock` and the capital's `port_stock_q` sampled onto `polity_sample`; `sea_leg_campaign`
  at the wet launch (history_sim.cpp:~5695-5708; append-only; the envelope bump). (R1) DONE 2026-09-25:
  kind 24 (21/22 lane F3, 23 lane F1 left as a numbered gap); the two fields at the tail of the sample's
  wire form under LAYOUT 22, no bump; world_determinism twice bit-identical and unmoved against main
  (6DBC0094F0B6B0EF / 95EEAD1204FD31AC / 4834366D19271E5F); save_envelope_roundtrip and save_roundtrip
  green; span_seed_isolation's hasher folds the pair.
- [x] T2 ties and treaty arcs baked from events with endpoints from the capital fold (BL-1088, else the
  seat region); the hull glyph, the harbour mark, the sail crossing, the landing for an over-water
  `seat_captured`; the lane line (BL-1097) kept as its own layer. (R2, R3) DONE 2026-09-25:
  `bake_lapse_fleets` at the tail of `finish_history_lapse` (after the fold), `lapse_fleets_at` (one
  derivation the pass and the verify API share) and pass 3g in `draw_lapse_map` -- its own block, 3f and
  3c' untouched. Ties open on `subject_bound` OR `province_bought` (the sim notes the purchase instead of
  the binding and sets the same overlord link); "a treaty follows" is bounded to one marker window; arcs
  stand for the sim's term (read from `history_sim_params`) and were thinned to a hairline after the
  first capture buried the borders under 90 of them. The 3f ring still draws under a landing: one
  `continue` owed in 3f once the lanes that edited it have merged.
- [ ] T3 captures; Release build; `world_determinism` twice; cold review; Ben's live click. (R4)
  2026-09-25: Release build green (bash wrapper at build_gen/rel_build.sh in the worktree);
  `world_determinism` twice bit-identical and unmoved; `save_envelope_roundtrip` and `save_roundtrip`
  green; `scripts/verify/fleets_and_ties.lua` PASS on the reference world (0 golden failures, no
  clipping) with `history_fleets` / `history_ties` / `history_tie_state` / `history_landing_year` as its
  readout. NOTE: `verify.new_world(N)` cannot pin seed 13 / 41 -- `app::setup_world` builds only when no
  world exists (BL-1085), so the call is a no-op on the harness's built world; seed 0 carries 11 ties, 112
  arcs, 34 sails and 3 landings, so every glyph is photographed. COLD REVIEW DONE 2026-09-25 (fix-round:
  landings gated to a record that sails, one trade line per pair, the renewal slack read off the sim's
  band, the hull check at the navy's peak, the 1660 seam gap documented -> BL-1112; `3eea9af0` merged
  `88a080f1`; the re-review's one medium -- a re-binding cut a standing treaty's line for good -- fixed
  on main by the main session, `year_trade_due` carried at the refusal). OWES Ben's live click.

### Wave 2, lane F3 (Industrialisation) — BL-1099 (works chartered) with BL-1100 (rung crossing) and BL-1104 (Culture record saved). Groups `works-chartered-events`, `rung-crossed-narrated`, `culture-record-saved`.

- [x] T1 (1099) `works_chartered` in the span loop after the accrual (history_sim.cpp:~3532-3546
  region), the running price from the world stock so far over the charter divisor, a loop-local
  per-region counter, the per-round cap, `works_event_fraction_q` validated and zero-disabled;
  the harness rows (control equality, bounded/monotone count, events vs firms per seed). (1099 R1, R2)
  DONE 2026-09-25: kind 21; `charter_price.hpp` holds the divisor for both readers; cap 4/region;
  `industrialisation_sim_harness --through 1960 --works-fractions ...` prints notes, regions at the
  cap, first/last year, charters dated in-span per fraction, control EQUAL / monotone / bounded
  (all 16 seeds EQUAL, monotone, bounded). PINNED f = 2 (`works_event_fraction_q` 2000) off the
  16-seed reading: f=1 8798 notes / 938 of 1297 charters dated; f=2 3233 / 894; f=4 1087 / 554;
  the notes' dawn cluster is NR-940.
- [x] T2 (1099) `founded_year` / `origin_region` on `corporation_component` (world save bump), set in
  `charter_web_from_budget`; the briefing's origin sentence (seat_screen.cpp:~478-512). (1099 R3)
  DONE 2026-09-25: world save 27 (claimed); `date_chartered_firms` pairs the k-th charter with the
  k-th note after the winner's apply; `save_roundtrip` P1 origin row green; `seat_pick.lua`'s
  `seat_02_briefing` capture reads "Chartered from Guagua's industry, in Gesher Nehua, under
  Tuarthuage Thuathe, the realm of Gesher Nehua since 1660 CE" (the 'since' floor is NR-939).
- [x] T3 (1099) the in-span flash marker and, on BL-1085's charter report, the closing-frame flash of
  the real charters dated by pairing. (1099 R4)
  DONE 2026-09-25: the works glyph (bright block, furnace stack) in 3f per note and in 3g at the
  close from `works_close`, filled by `fill_works_close` on the wizard landing and on the
  `--verify` adopt path from the dated seed-candidate spend; `history_lapse_works.lua`: 40 of 40
  charters on the home body, 40 close marks, 587 notes on the record, no clipping.
- [x] T4 (1100) the polity crossing noted at history_sim.cpp:~7029 and narrated; the ember layer marks
  the capital; crossings per seed reported. (1100 R1)
  DONE 2026-09-25: `rung_crossed` = 22 (its own kind, documented on the enum); the bake marks the
  capital from its year; the ticker's "The realm of Y lights its furnaces at X" at priority 0;
  the harness's RUNG CROSSED column (46: 21 realms first 1672; 28: 2 first 1896; 11: 11 first
  1692); the capture's lit = 9 and the line named; digests unchanged on both runs.
- [x] T5 (1104) `body_entry::migration_timelapse` on every full run (hard_coded_world.cpp:~1134 vs
  ~1670-1673), serialised in the envelope bump. (1104 R1, R2)
  DONE 2026-09-25: the fold lifted above the stop branch (built where a report or the stop will
  hold it), written onto the cradle's entry on both paths, `w_/r_body_entry` tail under v22;
  `save_envelope_roundtrip` S3 row green; `world_determinism` ALL PASS twice, both runs
  identical. RE-PINNED on the merged tree (main session 2026-09-25): seedA/on 6DBC0094F0B6B0EF,
  seedB/on 95EEAD1204FD31AC, seedA/off 4834366D19271E5F -- main's post-I1 digits, the lane moves nothing.
- [ ] T6 harness rows; captures; Release build; `world_determinism` twice; the round trips; cold review;
  Ben's live click. (R5, R2)
  2026-09-25: harness rows, captures, Release build, determinism x2, both round trips DONE; a
  self-review (7 findings: 4 fixed, NR-939 filed, 2 noted); COLD REVIEW DONE 2026-09-25 in two rounds
  (the branch's fix round, then main's `b596747c` re-pinning the rows and dating a corp-less report
  row); Ben's live click (R5, 1100 R2) OWED.

### Wave 1, lane I3 (voice) — BL-1106 (names and voice). Group `names-and-voice`.

- [x] T1 the Culture board 'peoples / Homeland', no battle cells; the civilisation/creed name table on
  the report (record-only, the envelope bump); schism prose naming both parties and the creed;
  'Something happens' gone. (R1) DONE 2026-09-25: `era_timelapse::civilisation_name` / `creed_name` /
  `polity_creed` (the schism's creed is the parent's, on no event), filled by `as_timelapse` and the
  live tap; save_envelope_roundtrip PASS; names_and_voice.lua green on seed 0.
- [x] T2 in-world footers (startup_screens.cpp:~1510-1518); ticker priority by kind
  (history_lapse.cpp:~2028-2035); the lagged-slice clamp (startup_screens.cpp:~1151-1153); the
  quiet-age sentence. (R2) DONE 2026-09-25: three tiers (rarest / arc / churn) in a 4 x rows window —
  two tiers lost the 1156 civilisation to six same-year break-aways; `lapse_lagged_year` shared by the
  draw and `verify.history_board_marks`; 0 marks at 1200 on round 5.
- [ ] T3 captures; Release build; cold review; Ben's live click. (R3) Lane's halves DONE 2026-09-25:
  scripts/verify/names_and_voice.lua (six captures, all expects green, no clipping), Release build
  clean, world_determinism ALL PASS. COLD REVIEW DONE 2026-09-25 (the wave-1 review, fix round
  `84baaa65`). OWED: Ben's live click on the Culture board and a schism line.

- [x] T1 join every in-flight worker at the top of `~app` (and on the quit path) with a
  "finishing the build before quitting" line on the wait surface. Verification: start a cold Begin
  build in a Release run and close the window mid-build — exit 0, no exception line; the same during
  a wizard round's wait. DONE 2026-09-24: `app::join_workers` (all six futures) at the end of
  `run()` with the line drawn, and first in `~app`; WM_CLOSE at +25 s of `--autostart-play`:
  cold build — exit 0, "workers joined after 131961 ms"; a wizard round's wait — exit 0,
  "workers joined after 115675 ms"; no exception line either time.

### Re-bless riders — BL-1082 (STATE_HASH_FOLDS_SEAT). Group `state-hash-folds-seat`.

A digest mover BY DESIGN (Ben, 2026-09-24: it rides the one re-bless): every pinned world hash
moves once, structurally. The lane reports old -> new and re-pins nothing; the main session takes
the re-bless after the merge.

- [x] T1 fold each corp's `is_player` inside `world::state_hash`'s sorted corp walk and
  `player_entity` once after it, integer-only; the declaration comment names the seat as the one
  folded field a tick never moves and why. (R1)
  DONE 2026-09-25: world.cpp:~45-71 (`fnv1a_i32(h, cc.is_player ? 1 : 0)` per corp, then
  `fnv1a_u32(h, player_entity)`); world.hpp's `state_hash` comment carries the seat and the
  ruling. Release build clean (108 steps, world.cpp recompiled, no error lines).
- [x] T2 `seat_pick_check.js` asserts "a different pick is a different seat" from the state hash
  alone (the `[seat] picked` id stays a diagnostic print); `seat_pick.lua` S5 likewise, with
  `other` guarded against the reproducibility pick. (R2)
  DONE 2026-09-25: 13 of 13 PASS, exit 0 -- "draw : seat 61248  EF627D3AA20F98C8", "pick X: seat 61248  EF627D3AA20F98C8" (pick of the drawn firm == the drawn state hash), "pick Y: seat 61231  C8CDEE309F88B7CB" twice (run 1 hash == run 2 hash), "PASS  a different pick is a different seat (from the state hash alone)" (C8CDEE309F88B7CB != EF627D3AA20F98C8); seat_pick.lua: every expect PASS, 0 golden failure(s), exit 0 -- "(seed, pick) reproduces the seat: BDFEC590611D1E46 == BDFEC590611D1E46" (pick 56807) and "a different pick is a different seat, from the state hash alone: BC31BFBDE966D16D ~= BDFEC590611D1E46" (pick 56800 vs 56807 on the rebuilt seed-1 world); S3 "Back changed nothing (state hash unmoved)" and S6 "every refusal moved nothing" still hold.
- [x] T3 the readers that must still hold: `begin_adopts_check` (adopted == cold), `save_roundtrip`
  P2; src/ and tools/ grepped for a hash compared across a seat change. (R3)
  DONE 2026-09-25: begin_adopts_check.js on build_rel/ProjectIo.exe: 12 of 12 PASS, exit 0 -- "adopt: EF627D3AA20F98C8", "cold : EF627D3AA20F98C8", "PASS  adopted == cold state hash" (both paths seat the same drawn firm 61248; the same opening hash seat_pick_check's draw run printed); save_roundtrip: "PASS P2 state_hash agrees across the round trip at the same tick"; SAVE ROUND TRIP OK, exit 0; the grep found no reader that hashes before and after a
  re-seat (every hash harness sets the seat at fixture time; `order_book_harness`'s three worlds
  are never hash-compared; `exploration_sim_harness` reads neither the hash nor the digest, so its
  pinned counters cannot move). Two docs asserted the old coverage and were corrected:
  `ACTIONS.json` gameplay.take_seat (mirror regenerated) and MULTIPLAYER_PRINCIPLES.md § the hash.
- [x] T4 `world_determinism` twice, bit-identical; the moved digests recorded old -> new. (R4)
  DONE 2026-09-25: world_determinism run 1 and run 2 (build_gen/verify/world_determinism.exe, Release /O2 /MD): both ALL PASS (0 failures); both print "digest seedA/on  = 0570E3900D0BD53F and 0570E3900D0BD53F", "digest seedB/on  = D5616442F561DDD3", "digest seedA/off = B89B87C393B06FC9", "digest seedA/on/epoch0 = 0570E3900D0BD53F" -- bit-identical run to run. OLD (main, 6855a3cf): seedA/on 6DBC0094F0B6B0EF, seedB/on 95EEAD1204FD31AC, seedA/off 4834366D19271E5F. NEW: seedA/on 0570E3900D0BD53F, seedB/on D5616442F561DDD3, seedA/off B89B87C393B06FC9 (all three moved).
- [x] T5 main session: merge, the one re-bless (player_seed_sweep pins), cold review. (R4)
  2026-09-25: MERGED `14cd0004` (cold review: merge, one low -- the fold comment's re-bless wording
  trimmed on main); BL-1049 merged `67993f80` beside it (cold review: merge, four lows applied on
  main: the fidelity gate now demands the carried civilisation AND creed prefixes, the DATA CONTRACT
  row, the two dated-object comments softened; NR-943 and BL-1113 filed from its open questions).
  DONE 2026-09-25 (13:38): the final measurement on `d6558647` (`main_session_rebless_final.sh`)
  re-pinned both tables, 16/16 rows each; `seed_library.js --bless` took seeds 25 and 38; rebuilt,
  `--digest-check` 16/16 PASS shipped and 16/16 PASS legacy, none threw -- one commit.
### Re-bless riders

#### BL-1049 (civilisation index reuse at 1200) — a digest mover by design. Group `civilisation-index-reuse-at-1200`.

- [x] T1 `pass_one_output` carries `civilisations` / `universal_creeds` (folded by
  `make_pass_one_output`, as `make_exploration_output` folds them at 1660); the 1200 resume in
  hard_coded_world.cpp sets `resume_civilisations` / `resume_universal_creeds` from it; the KNOWN
  GAP comments rewritten. (R1) DONE 2026-09-25: two lines beside the four BL-931 pointers; the
  fold copies both tables whole; the three comments (the resume pointer, `exploration_output`'s
  field, `civilisations_formed`) now say every resumed span sets both.
- [x] T2 `era_minus_one_fixture::pre_exploration_civilisations` / `_universal_creeds` captured at the
  1200 resume, and every fixture re-run of the Exploration span passes them (industrialisation
  fidelity's C and its 1660 control, exploration_sim_harness's three sites, exploration_sweep's
  two), so a re-run is still generation's own span. (R3) DONE 2026-09-25: all 11 `resume_corridors`
  setters in src/ and tools/ carry the pair.
- [x] T3 `industrialisation_sim_harness --fidelity`: per seed, indices at or past the table on the
  1660 handoff and the 1960 close (civilisation; region and polity creed), and member pairs recorded
  twice over the 1200 table followed by what the 1660 table adds beyond its carried prefix; printed,
  folded into gate 1. BEFORE the fix recorded, AFTER 0 / 0 on 16/16. (R2) DONE 2026-09-25: BEFORE
  (harness built before the fix, one 16-seed run, 1018.6 s) gate 1 0 of 16 -- e.g. seed 46: the
  62-row 1200 table restarts as 11 rows, 238 regions past the civilisation table, 2019 creed indices
  past theirs, 11 pairs recorded twice; seed 31: 57 -> 11, 221 / 3129 / 8; seed 0: 38 -> 4,
  244 / 1593 / 3. AFTER: carried prefix = the whole 1200 table on every seed, 0 / 0 / 0, gates
  1-3 16/16, FIDELITY PASS. Smoke `--seeds 0 --through 1960` runs clean (report only).
- [x] T4 history_sim_harness at baseline (2 pre-existing failures), exploration_sim_harness (R3b's
  counters reported if moved, not re-pinned), world_determinism twice (bit-identical; old -> new
  digests recorded), save_envelope_roundtrip (the lapse name tables reach the envelope), Release
  build. (R4) DONE 2026-09-25: history_sim_harness 2 failures (R3a2/R3a3, the baseline);
  exploration_sim_harness 1 failure, R3b, exactly main's own +400 tribute (228427744 vs the pin
  228427344; a bisect with both tables, each alone and neither reads the same tribute -- the item
  moves none of the nine counters; its footprint there is 2 duplicate coinings gone); world_determinism
  ALL PASS twice, digests bit-identical and UNMOVED against main -- seedA/on 6DBC0094F0B6B0EF,
  seedB/on 95EEAD1204FD31AC, seedA/off 4834366D19271E5F -- because that harness never seeds
  `world::history_log` (make_hard_coded_world alone) and folds no record table; the shipped seed A
  does drop five duplicate coinings (fidelity on 2882400001: 5 pairs recorded twice -> 0), so the
  library sweep's digests are the ones to watch at the re-bless; save_envelope_roundtrip PASS (0
  failures); Release build clean.
- [x] T5 CIVILISATION.md § A civilisation is what mixing makes: the record crosses every span
  boundary whole; EXPLORATION.md § What this phase hands Industrialisation: the records are on the
  list ("nothing else crosses" was false for two tables BL-1036 crosses). (R5) DONE 2026-09-25.

## Drained 2026-09-16

Three finished blocks were cleared at the session close; each one's record lives in the
DEVLOG entry for its session, its requirement group, and the archived backlog rows.

- **Sprint 41 — Exploration trade** (COMPLETE 2026-09-14). Nine items; world shape authorised
  at Alarm 525. Plan and collision map in `cacd27dc`.
- **Post-sprint-40 review block** (opened 2026-09-13). Its last open task was the lapse pace
  control, which landed 2026-09-16 at 30 s / 1 m / 1 m 30 s after Ben watched the first cut.
- **Sprint 42 wave 0** (COMPLETE 2026-09-15). Instruments and gates; re-blessed on NR-875.
- **Sprint 42 wave 1** (COMPLETE 2026-09-16). Sixteen items; re-blessed on NR-877 the same day.
- **Backlog wave A** (CLOSED 2026-09-16). Twelve lanes, sixteen items: twelve delivered, four archived unmerged; re-blessed in 32e04a19. Waves B-D never ran -- Ben stopped at wave A and archived the rest. Record in the DEVLOG entry of the same date.
- **Sprint 44 — the corporate web's plumbing** (CLOSED 2026-09-18). BL-1030..1033 delivered; the retro is archived with the sprint; NR-889 carries the cost readings.

## Sprint 45 — industrialisation makes the web real (opened 2026-09-18)

**CLOSED 2026-09-23.** All seventeen items delivered, one re-bless spent; the retro is in
sprints.json. What the sprint raised and did not answer: NR-915 (the tick tail), BL-1065 (the
CTest tier), BL-1066 (the player cannot build) and the sprint 46 draft DENSITY_FOLLOWS_CITIES.

Three waves. Every world-mover lands behind a switch and turns on together in BL-1044, so the sprint
spends one re-bless. Memory caps concurrency (15.5 GB; a sweep holds ~2.9 GB): lanes run their own
harnesses one at a time and never `player_seed_sweep`; the main session runs the 16-seed
`--digest-check` on the integrated tree after each merge. Requirement groups:
`world-copy-ticks-exact`, `span-boundary-resume`, `resume-road-tier`, `industry-tree-wired`,
`charter-spend-rules`; later waves get theirs when promoted.

**Wave 0 — neutral, parallel worktrees**

- [x] **BL-1034 (world copies diverge)** — DELIVERED 2026-09-18: merged d61b6ae8, cold-reviewed, --digest-check 16/16 on 26c8ec6e. files: src/world/faithful_unordered_map.hpp (new), world.hpp, province.hpp, tools/verify/world_copy_determinism.cpp (new), world_digest.hpp (new).
  provides: a faithful world copy; the reproduction harness. consumes: harness_params.hpp's app-order build and settle (landed).
- [x] **BL-1036 (span boundary resume)** then **BL-1037 (resume road tier)** — DELIVERED 2026-09-18: merged 614a02e5, follow-ups 58193812, --digest-check 16/16. BL-1036 R6 partial (BL-1049). Lane A, generation-dev. files: src/world/history_sim.hpp/.cpp, era_minus_one.cpp, tools/verify/digitisation_sim_harness.cpp.
  provides: resume_dated_objects, consolidation_year, near_home_cutoff_year, resume_seeds_corridor_tier (off), the fidelity mode. consumes: exploration_output (landed).
- [x] **BL-1038 (Industry tree wired)** — DELIVERED 2026-09-18: merged 29b74f69, fix round 191c212b, --digest-check 16/16. Lane B, generation-dev. files: src/world/industry_tree_data.hpp (generated), history_sim.hpp/.cpp, tools/session/tree_lint.js, tools/verify/exploration_sim_harness.cpp. Shares history_sim.* with lane A in disjoint regions; the main session resolves the merge.
  provides: industry_tree_enabled (off), industry_open_year, the Industry mask triple and fold, the urban-mass rate, the fork-reachability lint. consumes: the amended industry_tree.json (this cut).
- [x] **BL-1039 (charter spend rules)** — DELIVERED 2026-09-19: timed rows on a quiet machine (runs.bl1039_sqrt), ceiling 120 (NR-902), --digest-check 16/16 and empty/zero/refused 3/3 on be5b3d72 (chain 11). files: src/world/charter_budget.hpp, corporation_generation.cpp, budget_system.hpp, tools/verify/player_seed_sweep.cpp, harness_params.hpp, charter_cost_sweep.json.
  provides: the sqrt cap rule, density_ceiling reason (filling goods in turn), per-good tallies; the unspent-points capital rule was built and reverted (NR-895). consumes: charter_budget / charter_spend_params (landed, BL-1032).

**Wave 1 — the span and Beat 1, still behind switches**

- [x] **BL-1040 (Digitisation span)** — DELIVERED 2026-09-19: merged 70923856, cold-reviewed, --digest-check 16/16 on 849a358d (chain 8). files: era_minus_one.*, hard_coded_world.*, world_gen_config.hpp, history_sim.hpp, src/ui/startup_screens.cpp, digitisation_sim_harness.cpp, exploration_sweep.cpp.
- [x] **BL-1051 (span open survey)** — DELIVERED 2026-09-19: merged 44545123, cold-reviewed, --digest-check 16/16 on 849a358d (chain 8). Every region surveyed for fuel and forest at the span open; ground_forest and furnace_lit read from it (NR-891, NR-892). files: settlement.hpp/.cpp, hard_coded_world.cpp, history_sim.*, exploration_sim_harness.cpp, digitisation_sim_harness.cpp.
- [x] **BL-1041 (industry points)** — DELIVERED 2026-09-19: merged f8137b8d, fix round 849a358d, --digest-check 16/16 (chain 8), readings 8 and 9 on 849a358d. files: settlement.hpp, history_sim.*, hard_coded_world.cpp, digitisation_sim_harness.cpp.
- [x] **BL-1053 (setup reads span close)** — DELIVERED 2026-09-19: merged 9725ee79, --digest-check 16/16 (chain 8), cold review clean (two low findings in BL-1058). When the span runs, world setup reads the 1960 close (treasuries, grudges, roads, junction markets); plus the BL-1040 review's harness and validator tightening and the loading-bar count. Must land before BL-1043. files: hard_coded_world.cpp, nation_generation.cpp, history_sim.*, app.cpp, startup_screens.cpp, digitisation_sim_harness.cpp.
- [x] **BL-1056 (points size-neutral)** — DELIVERED 2026-09-19: merged acc81398, fix round 2867cdaa, --digest-check 16/16 (chain 9). The resulting Fuel Doctrine split (coke 142 / charcoal 373) is NR-899, Ben's call before BL-1043 measures. files: history_sim.*, settlement.hpp, digitisation_sim_harness.cpp, exploration_sim_harness.cpp.
- [x] **BL-1059 (top-third bar)** — DELIVERED 2026-09-19: three rounds (NR-900, NR-904 in the build), --digest-check 16/16 on be5b3d72 (chain 11). files: history_sim.*, settlement.*, digitisation_sim_harness.cpp, exploration_sim_harness.cpp.
- [x] **BL-1042 (stockpile to budget)** — DELIVERED 2026-09-19: merged c9431b0b, fix round 587b5657 (NR-901), --digest-check 16/16, stockpile accounts close on 0/28/46 (chain 11).
- [x] **BL-1060 (charter spend hardening)** — DELIVERED 2026-09-20: four rounds (NR-902, NR-903, NR-905, NR-906), --digest-check 16/16 and the budget modes 3/3 on 9a39152a (chain 12). Round 3's review caught a refusal that would have switched the charter web off on a data tune.

**Wave 2 — measure, then Ben's calls**

- [ ] **BL-1043 (real-stockpile charter sweep)** — STAGE 2 IN (2026-09-21, serial, runs.real_stockpile_bl1043_stage2): seats median 1/3/4 at d/m 113/163/225 against the anchor's 9; no-specialist worlds at every d/m; 650:4 runs the live tick at x0.91 legacy. R3 and R6 complete; the seat curve read (d/m 162-1300) and every call ruled (NR-910), R5 complete; owed: R7 (the sprint-wide cold review, at BL-1044). STAGE 1 IN (2026-09-21): 16 seeds x 3 firm prices in three parallel shards, folded as runs.real_stockpile_bl1043_a/_b/_c; R1, R2 and R4 complete. It found that no fixed price holds the seat menu (NR-907, ruled: the price is a share of the world's stockpile), so stage 2 sweeps BL-1064's divisor instead. Owed: stage 2, the serial timing pass (R3), the province-cap reading, the remaining calls (R5), R6 and R7.
- [x] **BL-1064 (derived charter price)** — DELIVERED 2026-09-21: main session, two cold-review rounds, --digest-check 16/16 (2620 s), world_determinism digests unchanged, stockpile_budget_check --r8 ALL PASS. Ben 2026-09-21 (NR-907): a charter's price is the world's own stockpile divided by a constant, fixed at build; the specialist keeps its price in firm charters. Built before BL-1043 stage 2, which reads the divisor. Requirement group `derived-charter-price`. Built in the main session (2026-09-21), cold review after. files: stockpile_budget.*, harness_params.hpp, app.cpp, player_seed_sweep.cpp, stockpile_budget_check.cpp, world_determinism.cpp (the fold carries the price; span-on only).
  - [x] T1 derive the price in the builder; the divisor constant; the spend reads it (R1, R2).
  - [x] T2 the mirror and the app pass the derived spend; the harness records the spend it charged (R1).
  - [x] T3 the sweep's --price-divisors axis, the charged price per row, the seat-menu close (R3).
  - [x] T4 stockpile_budget_check's derivation and 5x cases, part 2's price (R4).
  - [x] T5 build, run the checks, world_determinism, digest-check 16/16, cold review (R5, R6).
  - STAGE 2, RE-AIMED (Ben, 2026-09-21, NR-908): the divisor answers live-play cost, the specialist price m answers the seat menu, which turns on d/m alone (the handoff's "150" was d/m, direction inverted). Five rows per seed as --price-pairs: 450:4, 650:4, 900:4 (seat menu at d/m 112/162/225) and 325:2, 1300:8 (density at 162).

**Wave 3 — ship**

- [ ] **BL-1050 (order-dependent reads)** — BUILT and VERIFIED on branch worktree-agent-ab112b1821025f551 (2026-09-20): seven readers ordered, fix round 3c9c5792 after a cold review; --copy-by snapshot 16/16 PASS (4166 s); the 16-seed --digest-check on the branch fails on D_settle and D_seat ONLY, never D_search or D_land, so the re-bless is tick-only (NR-894). R1-R6 complete; R7 (the re-pin) is BL-1044's. MERGED ONLY WITH BL-1044.
- [ ] **BL-1044 (Beat 1 ships)** — waits on BL-1037, BL-1043, BL-1050 and Ben's rulings. The one re-bless, the 1960 readings, the cold review.

  **INTEGRATION PLAN (drafted 2026-09-21 while BL-1043 stage 2 ran; read the item's design text first).**
  Three gates, in order: Ben's calls, then the build and the measurement, then Ben authorises the
  re-bless against the shape. Main session throughout; the machine quiet for Step 2.

  *Gate 0 — RULED 2026-09-21 (NR-908, NR-909, NR-910): m = 2 with the divisor tuned so the median
  library world opens 9 seats (near 580, from the seat curve); the seat spread accepted; the
  no-specialist world falls back to the no-budget world; province cap 2; sqrt base 8; the search-less
  paths spend the budget on the seed candidate. The list below is the call record.*
  - C1 the DIVISOR, against live-play cost (NR-908): stage 2's density pairs 325:2 / 650:4 / 1300:8
    at d/m 162 and their tick ratio against the legacy row.
  - C2 m, the specialist price in firm charters, against the seat menu. EARLY STAGE 2 (6 seeds): at
    d/m 162 the median is ~2.5 seats against a legacy 8, and 225 gives ~3.5 — the anchor's 9 sits
    ABOVE the bracket. Seats do turn on d/m alone (the three d/m-162 pairs agree on 5 of 6 seeds), so
    a supplementary SEAT-CURVE reading is owed before C2: seats at d/m 300 / 450 / 650. Cheap if
    built as a budget-only instrument (centres affording a specialist, from `build_stockpile_budget`
    alone — no search, no settle), else a stage 2b row set (seats are deterministic, so shards may
    run in parallel).
  - C3 THE NO-SPECIALIST WORLD — now real: seed 46 opens no seat at four of five pairs, seed 37 none
    at 450:4. Today the budget path leaves the player NULL (corporation_generation.cpp:3907-3926) and
    spawn_seat returns early (spawn_seat.cpp:118), against world.hpp:300's "exactly one is_player".
  - C4 the per-province cap (PROPOSED held at 2): read `prov` unspent off stage 2.
  - C5 the sqrt base c = 8 (`k_stockpile_per_resource_firm_cap`, still in the PROVISIONAL block).
  - C6 NR-909: the search-less paths on a span world (below).

  *Step 1 — integrate (on main, committed in increments; `git merge-tree` shows the merge CLEAN).*
  BUILT 2026-09-22 (6fddf614 merge, 99b8d1ce, 49a6deb1); each task's verification is in Step 2.
  Requirement group `beat-one-ships` (R1-R11, 2026-09-22). Step 2 is R8, Gate 2 is R9-R11.
  - [x] T1 (R1) merge BL-1050 (3c9c5792). Its eight files are untouched on main since the merge-base
    1dc8332b, so no conflict. It moves the legacy world's D_settle and D_seat only (NR-894).
  - [x] T2 (R2) flip `digitisation_span_enabled` (hard_coded_world.hpp:181) and `resume_seeds_corridor_tier`
    (history_sim.hpp:1962; the struct default, which also covers Exploration's resume) on by default;
    rewrite both "OFF BY DEFAULT" comments and era_minus_one.cpp:470. DONE, plus a
    `world_params::resume_seeds_corridor_tier` (not saved) so the legacy arc stays buildable.
  - [x] T3 (R3) pin C1, C2, C4, C5 in stockpile_budget.hpp and drop PROVISIONAL.
  - [x] T4 (R4) C3's ruling, and the invariant stated where it binds: print it on the seat line
    (app.cpp:970) and count it per seed in player_seed_sweep. DONE: `charter_budget_affords_specialist`
    in the search and the apply, reason `no_specialist`, guard S7; the walk's residual is NR-911.
  - [x] T5 (R5) C6: verify_api.cpp:529, main.cpp:148 and main.cpp:258 call `generate_background_firms`
    directly and only warn when the stockpile is non-empty — once T2 lands, EVERY `--verify`,
    `--serve` and headless world is a span world whose budget they ignore. DONE:
    `spend_stockpile_on_seed_candidate` (stockpile_budget.hpp).
  - [x] T6 (R6) harness re-points: exploration_sim_harness.cpp:812 (R6.6 reads the 1660 grudges; setup reads
    the 1960 close with the span on, BL-1053); haulage_measure run with `--epoch 0` (its default is
    1960, :178); player_seed_sweep's pins gain an ARC field — legacy rows keep BL-1031's D_search
    and D_land and take BL-1050's D_settle/D_seat under NR-894, recorded old -> new; the shipped
    rows are new; `--digest-check` checks the arc it builds, and a legacy mode keeps the span-off
    pins a live check. DONE: `world_arc` in harness_params.hpp, `--arc`; also era_world_harness R1/R7,
    digitisation_sim_harness's 1660/--continued/--fidelity/--resume-tier modes (they assumed the old
    default).
  - [x] T7 (R7) the rulings into DIGITISATION.md § 1 and CORPORATION_GENERATION.md; nothing else in a doc. Both already
    carried them (0b2e42f4); no edit.

  *Step 2 — measure (Release, serial, keep-awake; roughly 5-6 h of machine time).*
  world_determinism old -> new (A/A records); stockpile_budget_check --r8; charter_refusal_probe;
  world_copy_determinism --copy-by snapshot 16/16 (BL-1050's owed re-run, ~70 min);
  player_seed_sweep --digest then --digest-check on the shipped arc, and the legacy arc's check;
  exploration_sweep --out then seed_library.js --check --from (fingerprints may move ONLY through
  BL-1037's tier) then --bless; history_sim_harness (its 2-failure baseline), exploration_sim_harness,
  digitisation_sim_harness; haulage_measure --epoch 0 against the 1055/802 baseline; story_check
  (2 pre-existing US-016 failures); the 1960 readings per library seed (density follows cities:
  rho(firms, urban) against rho(firms, goods), BL-1029's 0.431 vs 0.460; industrialisation);
  setup cost per seed in Release AND the Debug app; the nation treasury credit rate against its two
  stated scales (BL-1053 (1)); the ctest suite — world-building rows may breach the 60 s default
  now that setup takes 21 -> 51 s on seed 28; the visual verify suite if C6 routes verify through
  the budget.

  *Step 2 RAN 2026-09-22 (5 h 20, serial, keep-awake).* Every determinism check held
  (world_determinism A/A twice; world_copy_determinism --copy-by snapshot 16/16; --fidelity and
  --resume-tier 16/16; the legacy arc kept D_search/D_land on 16/16 and moved D_settle/D_seat on
  16/16, NR-894's shape). haulage 2035 dispatches / 1627 market-to-market against the 1055/802
  floor. history_sim (2), story_check (2 US-016) and era_world (R5, BL-1010) sat at their known
  baselines; world_determinism R3.7, era_world R1/R7 and the digitisation modes were stale checks,
  re-pointed. FOUR FINDINGS went to Ben as NR-911 to NR-914.

  *Gate 2 — RULED 2026-09-22 (Ben, two forms). NR-911 the residual is reported and counted; NR-912
  the treasury rate stands and § Pass 7 is restated from the shipped world; NR-914 the divisor is
  re-pinned to the shipped world's nine-seat value, 650 (580 was its tier-off reading); NR-913
  pooling was built and measured (region/market/nation lift rho(firms, urban) 0.139 -> 0.186-0.211,
  the 120 ceiling binds, seats move) and NOT shipped — the web ships unpooled, the done-when is
  restated as taken-and-reported, density becomes the sprint 46 draft DENSITY_FOLLOWS_CITIES, and
  the pool stays an off-by-default switch. THE RE-BLESS is authorised and taken: the shipped arc's
  16 pins at 650:2 (every row one player, none fell back), the legacy rows' D_settle/D_seat moved
  (old -> new in the DEVLOG), the seed library blessed (6 of 16; the tier-off control reproduced all
  16, so the tier is the only mover). TWO COLD-REVIEW ROUNDS: eight findings, all fixed — the
  heaviest, the launch view framed world-gen's player whom the search replaces (latent since
  BL-977, on every world here).*

  *OWED before BL-1050 and BL-1044 close: the 650:2 live-play cost row (the tick against legacy and
  setup cost per seed), the ctest suite, the visual suite, and the requirement rows' results. Then
  sprint 45's retro and the sprint 46 cut.*

## Sprint 46 — the generation reaches the game (opened 2026-09-23)

BL-1066 (the player cannot build) opens it, and Ben's rulings on it (2026-09-23) put BL-1003
(pools per market) first. The cut from `drafts/sprint-46-items.json` follows. Requirement groups:
`pools-per-market`; BL-1066's gets written when BL-1003 has landed and capacity can be measured.

- [ ] **BL-1003 (pools per market)** — economy-dev in a worktree; main session merges, verifies, cold-reviews. Digest mover: reported, not re-pinned.
  - [ ] T1 rename the pool map; key (corp, market) with the body-level fallback and absorb-on-spawn (R1).
  - [ ] T2 production, processing, construction and upkeep draw and deposit at the tile's market; wants, purchases, upkeep_wants key the market (R1, R2).
  - [ ] T3 clearing: auto-surplus and standing orders per (corp, market); retire market_for_corp_on_body from goods flow (R2).
  - [ ] T4 convoys: source and destination market pools; the dispatcher's source walk (R3).
  - [ ] T5 every other reader: a body-aggregate helper or a stated market (R4).
  - [ ] T6 save format, state hash, the new pools_per_market harness (R1-R3, R5).
  - [ ] T7 main session: merge, build, world_determinism, the straddle count, the BL-1066 probe re-read, cold review (R5-R8).
**The sprint's core characteristic (Ben, 2026-09-24): the wizard plays the whole arc.** BL-1068
(round 6 plays the span) is the centre of sprint 46, not one row of the cut: the generation reaching
the game is first something the player WATCHES. Order: BL-1067 (the rename) -> BL-1068 -> Begin
adopts the wizard's world. The economy thread (BL-1066 and the steel collapse) runs alongside.

**The one re-bless** (Ben, 2026-09-24: "Ok"): authorised in principle, taken ONCE after sprint 46's
world-movers have landed (BL-1003, BL-995, BL-1066's slices, BL-1049, the epoch flip). Until then every
digest movement is reported old -> new in its commit and nothing is re-pinned. BL-1082 (the hash folds in
the seat) lands in the same re-bless.

- [ ] **BL-1067 (rename to Industrialisation)** — agent in a worktree; digests must not move.
- [ ] **BL-1068 (round 6 plays the span)** — after BL-1067; a live click-through is its done-when.
- [ ] **BL-995 (trade reaches for price)** — restored 2026-09-23 on Ben's BL-1066 ruling; economy-dev in a worktree; requirement group `trade-reaches-for-price`. Dispatch moves before the clear.
  - [ ] T1 the net-price rule and its quantity, the shortfall scan retired (R2, R3).
  - [ ] T2 the tick order at every replicating site; the margin threshold authored (R1, R4).
  - [ ] T3 directed verb parity; the scorer's home-price valuation (R5, R6).
  - [ ] T4 trade_reaches_for_price harness (R7); main session: determinism, far trade, the BL-1066 probe, cold review (R8-R10).
- [ ] **BL-1066 (the player cannot build)** — after BL-1003: price the site multiplier at placement (gate, Build door preview, rival scorer); construction capacity where the player stands (measure first); the fixture places near home and waits out the tech gate.

## Sprint 51 — visibility: initial market conditions and the ground (opened 2026-10-08, CLOSED 2026-10-10, v0.1.29)

Ben's design form (2026-10-08); the design is in SELECTION.md, LENSES.md, RENDERING.md and
PLANETARY.md. Base: `claude/parallel-sprints-collision-check-b5090c`, which carries sprint 50 through
68c8d209. Requirement groups: `tile-production-section`, `owner-multi-select`,
`ground-never-magnified`, `structures-baked`, `landforms-and-rivers-baked`, `wharf-placed-on-shore`,
`refunds-flow-shown`. Every item is render-side except BL-1218, so world digests must not move.

**Wave 1 — six lanes in parallel, each a ui-dev agent in its own worktree.** The main session merges
in the order L6, L1, L2, L3, L4, L5 (the bake lanes last, L3 first among them), builds, verifies, and
takes a cold review per item. **Wave 2:** BL-1243 (terrain variant families) after L5 merges.

- [x] **L1 — BL-1239 (tile production section).** Files: `selection_panel.cpp`, `hover_content.cpp`, `ui_state.hpp`, `question_log.json`.
  - [x] T1 extract the building running-state classification from `hover_building_detail` into one shared function. provides: `classify_building_state` (name the lane's choice).
  - [x] T2 the Production section (stack rows, then the catchment market rows, the unbuilt and rival cases); the nav at six (R1-R4). consumes: T1.
  - [x] T3 the Status page reads T1 (R5); question_log entry; a `scripts/verify/tile_production.lua` check (R6).
- [x] **L2 — BL-1240 (owner multi-select).** Files: `body_surface_canvas.cpp` (fill, key, click), `ui_state.hpp`, `presentation.hpp`, `overlay.cpp`, `ACTIONS.json`, `question_log.json`.
  - [x] T1 `ui_state::lens_corps` / `lens_companies` with their defaults; `palette::owned_grey`. provides: both sets, the grey.
  - [x] T2 the fill, the HQ gate and the hover rule (R1, R3). consumes: T1.
  - [x] T3 the checklist key and shift-click picking (R2); ACTIONS and question_log (R4); verify API hooks to pick an owner if needed.
- [x] **L3 — BL-1244 (ground never magnified).** Files: `src/core/ground_layer.*`, the bake entry in `ground_bake.cpp`, the stand-in in `body_surface_canvas.cpp`.
  - [x] T1 measure the HUD texel/px per rung and bake time per tier on the base (R1, R3 before).
  - [-] T2 (cancelled: superseded by one master, BL-1246) the chooser rule and the 192 px tier (R2); the next-tier-down stand-in (R4).
  - [-] T3 (cancelled: 2x rejected on cost) 2x supersample and box-downsample, unsharp re-tuned (R3); measure after (R1, R3).
- [x] **L4 — BL-1241 (structures baked).** Files: `ground_bake.*`, `ground_layer.cpp` (hash), `body_surface_canvas.cpp` (glyph removal), `selection_panel.cpp` (neighbourhood view only), `scripts/verify/ground_bake.lua`.
  - [x] T1 the stamp seam and the installation pass with one form per type, the cluster, settlements, ruins, scaffolding, oblique standing (R1, R2). provides: the stamp seam (`structure_stamp` or the lane's name).
  - [x] T2 the chunk hash folds installations (R3).
  - [x] T3 retire the canvas building, ring, badge, emblem, settlement, ruin and density-dot draws; the neighbourhood view reads the bake (R4); bake time before and after (R5).
- [x] **L5 — BL-1242 (landforms and rivers baked).** Files: `ground_bake.cpp`, `body_surface_canvas.cpp` (strokes), `hex_render.cpp`, `scripts/verify/landform_relief.lua`.
  - [x] T1 the landform relief pass and contiguous runs (R1).
  - [x] T2 the river pass along `river_edges`, curved, widening (R2).
  - [x] T3 retire the landform glyphs, spans, river strokes and chevrons (R3).
- [x] **L6 — BL-1218 (wharf placed on shore) + BL-1215 (refunds flow shown).** Files: the construction offer path and `placement_rules` if the rule is wrong; the corporation dashboard and selection panel return lines.
  - [x] T1 find which side disagrees (offer or rule) for the wharf and the well; fix it; world_determinism before and after (BL-1218 R1, R2).
  - [x] T2 the refunds line (BL-1215 R1, R2).
- [x] **Main session.** Merge, the review barrier (`verifier-review`), the integrating build, world_determinism, the visual checks, a cold review per item, Ben's live walk, one commit per item.
- [x] **Wave 2 — L7, BL-1243 (terrain variant families)** — launched 2026-10-08 on top of 8bfad073 (all six wave-1 lanes merged). Group `terrain-variant-families`.

**Closed 2026-10-10.** Every lane merged. Grown on Ben's walks: BL-1246 (ground one master), BL-1250 (lens washes ground), BL-1251 (tiles hold their own ground), BL-1253 (roads painted), BL-1254 (ground crisper), BL-1256 (ground look C-F), BL-1257 (roads thin lens), BL-1258 (towns denser), BL-1259 (ground disk cache), BL-1260 (canvas wide-rung build), BL-1291 (roads as tile sets), BL-1292 (borders hard edges). Carried to sprint 52: BL-1247 (ground benchmark), BL-1293 (anchor rings clip), BL-1255 (rail rung). Live clicks still owed are the pending rows in requirements.json.

## Sprint 78 — multiplayer groundwork (opened 2026-12-11, v0.7.0)

Ben's multiplayer rulings (2026-12-11); the design is in `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md`
and `docs/ui/STARTUP.md` § The seat. Base: `claude/multiplayer-lobbies-nations-92c630` at 28af3d568;
worked there and merged to main once multiplayer is done. Requirement group
`sprint-78-multiplayer-groundwork`. Two lanes in parallel, each in its own worktree; the main
session merges L1 first (it moves no world digest), then L2, builds, verifies and takes a cold
review per item.

- [x] **L1 — BL-1900 (twin-sim harness).** Files: `tools/verify/lockstep_twin.cpp` (new), a thread-cap seam in `src/world/` (one small header + `logistics.cpp`, `market_clearing.cpp`), the harness build lists.
  - [x] T1 the thread cap: a process-wide `world/*` worker cap, default the current behaviour (R2). provides: the cap setter, named by the lane.
  - [x] T2 the harness: app-order build, snapshot copy, one command stream, digest every tick, first divergence named (R1). consumes: T1 for the cap-1 vs cap-N run.
  - [x] T3 late join at tick k (R3); the perturbation control and the command count (R4); the threaded-pass audit in the header (R2).
- [x] **L2 — BL-1901 (random seat draw).** Files: `src/core/app.{hpp,cpp}`, `src/ui/seat_screen.cpp` (retired), the loading/round-6 surfaces, `src/core/save_game.*` (draw seed), `src/core/verify_api.cpp`, `docs/ai/ACTIONS.json`, `docs/ui/ui_elements.json`, `docs/ui/question_log.json`, `scripts/verify/*`.
  - [x] T1 the draw seed: rolled at Begin, recorded in the save (format bump), the draw issued as `take_seat` (R5, R6). provides: the draw entry point.
  - [x] T2 retire `app_screen::choosing_seat` and the Spectate press; `--seat` and `--spectate` unchanged (R6).
  - [x] T3 the preview on the waiting surface (R7). consumes: T1.
  - [x] T4 dictionary, surface inventory, question log and verify scripts (R8).
- [x] **Main session.** Merge L1 then L2, `verifier-review`, the integrating build, save_roundtrip / world_determinism / spectator_determinism, lockstep_twin, the visual capture, a cold review per item, a live look at the preview, one commit per item.
  - [x] merged (L1 ef0e46cfe, L2 e7cc2cda1), integrating build OK, harness gate green bar the base-identical spectator_determinism rows, cold review per item (findings fixed).
  - [x] live look at the preview: Ben, release build, 2026-12-12 ("Preview looks good"; heading drops "drawn at random").

## Sprint 79 — multiplayer netcode (opened 2026-12-12, v0.7.0)

Design: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md` (§ Host-ordered lockstep, § Seats, § Desync, § Preserve now 5).
Base: `claude/multiplayer-lobbies-nations-92c630` after the sprint 78 close. Requirement group
`sprint-79-multiplayer-netcode`. BL-1899 and BL-1902 run in parallel, each in its own worktree;
the seat set and the session layer meet only in the main session's integration. BL-1878 follows
on the merged branch, since it needs both.

- [x] **L1 — BL-1899 (N seats).** Files: `src/world/world.{hpp,cpp}`, `src/world/world_save.cpp`, the `world/*` readers of `player_entity` / `is_player`, `src/core` and `src/ui` readers through a viewing-nation lookup, `tools/verify/lockstep_twin.cpp` (a two-seat run).
  - [x] T1 audit every reader of `player_entity` / `is_player` and sort it: simulation (membership of the seat set) or view (the viewing nation). The audit goes in the commit message.
  - [x] T2 the seat set on `world`, hashed and saved (bump); a one-seat world hashes as before (R1).
  - [x] T3 simulation readers to set membership; a two-seat harness run (R2).
  - [x] T4 view readers to an app-side viewing nation; `--spectate` intact (R3); gate harnesses (R4).
- [x] **L2 — BL-1902 (netcode core).** Files: `CMakeLists.txt` (ENet FetchContent at a pinned tag), `src/core/net_transport.{hpp,cpp}` (the only file that includes ENet), `src/core/net_session.{hpp,cpp}`, `src/core/sim_loop.*` (the stall), `src/main.cpp` (`--host`, `--join`), a harness.
  - [x] T1 ENet in the build, behind the transport interface (R5).
  - [x] T2 the session: stamping, the per-tick set, the stall, time as session commands (R6).
  - [x] T3 the handshake and the wire validation, with a malformed-message harness (R7).
  - [x] T4 the loopback proof: two headless instances, same world seed and draw seed, >=100 econ ticks, identical hash logs (R8). Before seats exist the session table, not the world, says which nation a connection commands.
- [x] **Main session.** Merge L1 then L2; wire the session's connection table to the seat set; build; gate harnesses; cold review per item.
- [x] **L3 — BL-1878 (join and resync)**, on the merged branch: snapshot join in framed pieces (R9), per-tick hash exchange (R10), reload and replay with a desync folder (R11).

## Sprint 80 — multiplayer you can play (opened 2026-12-13, v0.7.0)

Ben, 2026-12-13: "Begin on these" (BL-1879, BL-1880, BL-1882; BL-1881 public lobbies stays
blocked on the directory call). Design: `docs/multiplayer/MULTIPLAYER_PRINCIPLES.md` § Lobbies,
§ Seats, § A dropped seat, § Preserve now 5-6; the dropped-seat grant in `docs/ai/AI_OPPONENT.md`
§ 11. Base: `claude/multiplayer-lobbies-nations-92c630` at 2900648b2. Requirement group
`sprint-80-multiplayer-play`. Two lanes in their own worktrees; BL-1879 in the main session, since
it is the integration (the app's frame loop on the session).

- [ ] **L1 — BL-1882 (per-seat views).** Files: `src/world/{survey_system,supply_system,sea_combat,market_clearing,trade}.cpp`, `world.hpp`, `world_save.cpp` (bump), `tools/verify/lockstep_twin.cpp`. A one-seat world hashes as today (the 16 digests unmoved, R12); seat B's survey, sightings and exchanges are B's (R13).
- [ ] **L2 — BL-1880 (dropped-seat AI).** Files: `src/core/net_session.*` (unseat and reseat entries), `src/core/net_headless.cpp`, `src/world/corp_ai.cpp`, `src/world/nation_ai.cpp`, a held flag in world state (bump), `net_wire_harness`, `lockstep_twin`. Drop and rejoin stamped on one step; between them the scorer acts for the nation, after it does not (R14); no drop hashes as today (R12).
- [ ] **Main — BL-1879 (private lobby).** Files: `src/core/app.{hpp,cpp}`, a new `src/core/net_play.{hpp,cpp}`, `src/ui/startup_screens.cpp` (Host, Join, the lobby), `src/main.cpp`, `docs/ai/ACTIONS.json`, `docs/ui/ui_elements.json`, `docs/ui/question_log.json`.
  - [ ] T1 the app on the session: at each economy boundary the frame loop waits for the step's set and applies it before `step_economy`; presses and the time controls route to the session in a networked game (R15).
  - [ ] T2 each joiner's major drawn from the draw seed, never two the same (R16).
  - [ ] T3 menu Host and Join; the lobby screen lists the humans and their drawn seats; a join code; Start opens play paused (R17).
  - [ ] T4 dictionary, surface inventory, question log; a live click with two instances (R17).
- [ ] **Main session.** Merge L1 then L2; build; gate harnesses (net_wire, lockstep_twin, save_roundtrip, world_determinism, the digest check, the loopbacks); cold review per item; one commit per item.
