# Project Io — the action dictionary

> **Settles:** which controls exist at all · what pressing one does and what it
> needs first · which of them a rival may issue as a `corp_verb` and which are
> view-only · what arguments a press takes · how an AI player names an action.
> **Not here:** how the surface holding a control looks or behaves (the `ui/` docs)
> · what a rival *chooses* to press and why (AI_OPPONENT) · what the underlying
> system does with the press (the system's own doc).
> **Confused with:** ai/AI_OPPONENT.md, ui/LAYOUT.md, ui/SELECTION.md.

Every control in the game: what pressing it does, and why you would. Readable
mirror of [`ACTIONS.json`](ACTIONS.json), which is canonical — the JSON is the
machine-consumable half an AI player reads (BL-270). Pair it with the corp
blackboard export (BL-206, the read channel) and the corp-command seam
(`src/world/corp_command.hpp`, the write channel) and an LLM has the word
interface to play through.

**What that does and does not cover.** Every entry in the *gameplay* family is
issuable as a `corp_verb` — true since BL-293 (2026-08-08) closed the last three
gaps, and worth restating here because this line claimed it for a while before it
was so. The other four families are view controls that were never on the command
seam by design, and the order book's buy side has a save format but no verb yet.

> **Generated file.** Produced by `node tools/session/render_actions.js`.
> Edit the JSON, then re-run; hand edits here are overwritten.

*335 entries — 95 gameplay · 47 canvas · 15 lens · 126 ledger · 52 chrome.*

---

## Gameplay — presses that mutate the world

### `gameplay.accept_quote` — RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. No surface issues it. The corp_verb slot survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam (--serve COMMAND, the MCP server, the live seam) and in-process alike the verb is REFUSED (rejected_invalid), mutating nothing.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid) and mutates nothing.

**Expected output.** rejected_invalid, always. RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. 

**Reason to select.** Never.

### `gameplay.build` — Tile construction ledger (fold-out column), opened from the Selection band of a selected tile; a shortcut lives on a selected owned building ('Build another here').

**Press.** Single-click a tile on the Planetary canvas (the Selection band appears), click 'Construct Buildings' in the band's action grid, then click 'Build' on a candidate row in the ledger. SINCE BL-1365 a candidate row is ONE LINE of a fixed-column grid and reads in glyphs: building glyph | name | cost in credits (abbreviated) | a resource pip for what it makes | the stack as n/N | a state mark (grey it will build, amber it will stretch, red it will stall or the tile refuses it) | the expected-net bar | the Build press, which sits in the SAME column on every row and is DISABLED (never replaced) when the tile refuses it or the balance is short. Every sentence the line dropped - the materials with their quantities, what the building makes in words, the stack's own sentence, the stall's named good, the refusal with the rules' own counts, 'Can't afford' - is on the row's HOVER CARD. Rows are one per extractable resource deposited on the tile (plus a Fishing Wharf row on a land tile bordering the sea with no produce deposit - never on the water itself - and a Well row on a land tile with no ice deposit that a river runs along or a lake borders), one per processing recipe, then Port, Planetary Marketplace, Launchpad, Truck Depot, Military Base, Airbase, Bunker, Research Institute, Schooling, University. Alternate press: with an owned building selected, 'Build another here' repeats its type/target on the same tile, gated by the tile's stack capacity. Rows are filed in folds: Extraction, Infrastructure (Port, Planetary Marketplace, Launchpad, Truck Depot, Railway Station, Schooling, University and the Power Generation recipes), Military (Military Base, Airbase, Bunker, Research Institute), Processing, then the Road fold.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id` | The selected tile the building goes on. |
| `type` | `building_type` | Which building — extraction_site, processing_facility, port, launchpad, inland_logistics_hub, military_base, airbase, bunker, missile_silo, research_institute, schooling, university. Set by which row is pressed. A missile silo (BL-1643, MILITARY.md § Missiles) stands on any land tile of the nation's own ground and fires long-range and tactical nuclear missiles from the magazine at 90 tiles while above half condition. A bunker (BL-1426, MILITARY.md § Fortifications) stands one to a tile on any land tile of the nation's own ground; its owner's units defending that tile gain defence and hardness by its condition. Schooling and university (BL-615) are passive education buildings: each has a row in the ledger's Infrastructure fold (Ben, 2026-11-07), and the stratum gate below decides where they may stand. |
| `target` | `resource_type` | Extraction rows only: the deposited resource the site extracts. Ignored for other types. |
| `recipe` | `uint16 recipe id` | Processing rows only: the recipe the facility is seeded with (the row it was priced on). no_recipe elsewhere; a recipe-less processor seeds the default steel recipe. Forwarded through the seam since BL-388 (2026-08-13): the built facility carries exactly the recipe named. A recipe on any non-processing type, or an id the registry does not resolve, is rejected_invalid — stated-but-wrong is refused, never silently coerced. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The tile entity exists (rejected_invalid otherwise).
- A stated recipe (anything but no_recipe) requires type = processing_facility AND an id the recipe registry resolves (rejected_invalid otherwise, checked before placement — BL-388).
- placement_rules::can_place_in_world accepts (type, target) on this tile — ocean, missing deposit, a port off the coast, or a full per-body slot cap (Launchpad: one per nation per body) all refuse (rejected_placement).
- BL-1522 (Ben, 2026-11-10; TILES.md § Water kinds): the ONE building on water is an Oil Platform - type extraction_site, target petroleum - on a SHELF tile (coast water) carrying petroleum, on the acting nation's own water, once the nation holds Offshore Drilling (DG-PR-EX-A; tech_locked -> rejected_tech_locked otherwise). Open ocean and lakes refuse it (ocean), as they refuse every other type and target. A rig is asked no road, reach-field or province-ceiling test; it is supplied only through a standing port of its own nation within 6 water tiles (LOGISTICS.md § Logistic Points, 'A rig is supplied through its own port'), and one with no such port places but produces nothing until one is built.
- The BL-615 stratum gate accepts the SPECIFIC named building's authored placement_gate (POPULATION.md § Strata gate buildings): schooling must stand ON a population-centre tile (needs_centre otherwise), a university on a centre of stratum City (4)+ (centre_too_small below it), and a heavy processor recipe (the steel-mill class: steel, steel_from_iron_nickel, steel_bessemer) within 6 grid steps of some centre (far_from_centre beyond). All three surface as rejected_placement through the seam; the reason codes are distinct at the placement layer.
- The building type is UNLOCKED for the acting corporation's nation, AND, if a recipe is stated, that RECIPE is separately unlocked. Technology is held by the NATION (BL-1273, RESEARCH.md): a node of the Digitisation tree that unlocks a structure or recipe gates it for every corporation of a nation that does not hold it. No node carries a machine unlock effect yet, so today NOTHING is tech-locked -- the four old per-corp gates (military_base, Toolmaker, Bessemer Converter, refined_copper) retired with BL-1273 (NR-1022) and are open to every nation. When a node does lock something, the two locks show two different ways: a locked STRUCTURE still appears as a row, with a DISABLED Build press and "Locked - the technology that permits this has not been researched" on its hover card (before BL-1365 the text stood in place of the button), while a tech-locked RECIPE is filtered OUT of the ledger entirely (BL-593, 2026-08-24, Ben's ruling: "the door not showing what the gate would refuse", the same treatment era_locked already had), so it never appears as a row at all, locked or otherwise. Either way construct_building refuses with tech_locked, which the corp-command seam reports as rejected_tech_locked -- an agent driving construct_building/corp_command directly (rather than reading rows off the ledger) sees the SAME refusal code for both, since the door's filtering is a UI convenience, not a second gate.
- The corporation's balance covers the full capex: registry build_cost plus the material costs priced at the tile's local market, times the tile's site multiplier (landform x reach x stack, rounded to whole ticks — a hard site draws more; PRODUCTION.md § Construction site time) (rejected_funds). The UI shows this one credit total and disables Build with 'Can't afford' when short.
- ONE SITE PER TILE (Ben, 2026-10-26; PRODUCTION.md § One site under construction per tile): the tile holds no building under construction. A tile with a site still building refuses a second building of ANY type until that site completes - placement_rules::can_place_in_world returns site_under_construction ('A building is already under construction on this tile - one site at a time'), construct_building returns site_busy, and the seam reports rejected_placement. A completed building still drawing materials it owes does not block the tile.
- A processing recipe — stated, or the default a recipe-less processor is seeded with — must run on the tile body's air (Ben, 2026-10-09; PRODUCTION.md § Propellant Plant): propellant_electrolysis only on an airless body (atmosphere none or thin), propellant_atmospheric only on a body with an atmosphere (rejected_wrong_air otherwise; construction_result::wrong_air). The ledger never offers a row this refuses.
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).
- BL-1406 (NATIONS.md § Own ground): the press and the canvas ghost ask placement with the player's NATION named, so the Construct button is enabled, a row's Build press offered and the ghost green only on the nation's own ground; ground another nation holds, or ground no nation holds, refuses (not_own_ground -> rejected_placement). Any building type a nation may build is built AS the nation - the state door's strategic-recipe rule no longer narrows a nation acting as itself.
- A disabled Construct button says why on hover (Ben, 2026-11-09; SELECTION.md § the action grid): its tooltip reads 'Nothing can be built here: ' plus the placement rules' own refusal text - the tile's shared gate where one refused (not_own_ground, site_under_construction, needs_road 'No road reaches this tile - lay one to it before building here', province_full, out_of_logistics_range), else the first type's refusal. Every cell of the tile, building and unit action grids carries a hover tooltip, disabled or not.

**Expected output.** The press enqueues a construction request; the app's mutable pass executes construct_building the same frame. On success a building entity exists immediately — staffed at 50% workforce (0 for a port), a processing facility seeded with the pressed row's recipe — and the WHOLE flat build cost (build_cost x the site multiplier) is debited from the treasury at once (Ben, 2026-10-25); no later tick pays credits, and a site demolished before it completes refunds that credit cost in full. Construction is then DURATIVE and material-gated: construction is measured in DAYS (Ben, 2026-10-24; PRODUCTION.md § Construction is measured in days). The site builds from the placement day; each economy tick (one month) draws, in arrears, the materials for the days built since the last tick (a shortfall stays owed and is drawn first next tick), then sets the month-ahead rate in [0,1] - how much of that month's material need the local market's SHELF can still offer after every debt and earlier claim on it (the market's persistent inventory, only at or under the fair-price ceiling) - which sets how many days of progress it makes over the month. It completes on a DAY, and its first month of output is prorated by the share of the month it stood complete. Scarce materials stretch the ETA and a total shortage pauses it, and both readings NAME THE GOOD since BL-1342 - 'Building... ~810 days (short of Steel)', 'Paused - no Steel at the market', 'Paused - Steel is priced above the build ceiling' - on the queue row, the tile card's stack row and the expanded site card alike, each of which is now ONE LINE in the same grid with the sentence on its hover card (BL-1365). The site's own card and its stack button carry a PROGRESS BAR of the days of work done against the site's whole days (a credit fraction would open at the flat cost's share on the placement day, so it does not measure progress). Management controls unlock only when construction completes. A rejected attempt mutates nothing; the reason string appears at the top of the ledger (construction.last_message), and an invalid row keeps its disabled Build press with the reason-coded text on its hover card ('Cannot build on water', 'A port must sit on the coast', ...).

NOTE (BL-389): through `ProjectIo --serve` the world is generated WITHOUT scripts/world_gen.lua, so only 16 of 37 resources carry a market price and coal is not among them. Since steel's recipe needs coal, a processing facility built through the seam has never produced a unit in any recorded session. Extraction works; processing does not, and the cause is configuration rather than the verb. Before the press, a row's bar column hover opens with the shelf runway warning when a recipe input has under 12 months left on the tile market's shelf, naming the good and the months.

**Reason to select.** The only way to add productive capacity. Extraction turns a tile deposit into pool stock to sell; processing turns inputs into higher-margin outputs; ports/hubs move goods cheaper, a launchpad gates space access, and a military base is where units muster (BL-325; hire moves onto it in S2 — until then it is positioning ahead of that change). Each candidate row states its cost BOTH WAYS - the credits the gate charges (construction_capex: the flat cost plus the materials priced at this market) and the materials themselves - then what the building GIVES (its output resource, or its effect in one phrase where it has none), then its expected net per month as a magnitude bar, then how many of that type already stand on this tile and how many more fit. Since BL-1365 the row says all of that in ONE LINE of a grid, with each figure in its own fixed column and the sentences on the hover card; since BL-1368 that card is PER COLUMN - hovering the cost explains the cost and names the materials, the pip says what it makes, the stack figure says which cap it counts against (this deposit's, or the ground's aggregate), the state mark names the good that would stall it, the bar gives the net estimate with its 50% staffing caveat, and the Build press explains a refusal or 'can't afford'. PAYBACK IS GONE (Ben, 2026-10-16): it divided a capex by a per-month net the first auto-staffing tick invalidates. A tile that already carries one of a type still offers the row, and says 'Build adds another' - a stacked building is one MORE building with its own (decayed) output, never an upgrade of the one standing; the road and rail rows below ARE upgrades in place. A refused row names what filled the tile with the rules' own counts (the aggregate non-extraction stack cap, the per-deposit extraction cap, or the province ceiling).

### `gameplay.cancel_contract` — RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. No surface issues it. The corp_verb slot survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam (--serve COMMAND, the MCP server, the live seam) and in-process alike the verb is REFUSED (rejected_invalid), mutating nothing.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid) and mutates nothing.

**Expected output.** rejected_invalid, always. RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. 

**Reason to select.** Never.

### `gameplay.demolish` — Selection band, the expanded building card's right-hand 2x3 action grid (select the building on the canvas, or press its button in the tile card - the band then draws the host tile's card with that building expanded, and the grid retargets to it): 'Dismantle' (a simple X glyph).

**Press.** Select the owned building (or press its stack button in the tile card), click 'Dismantle', then confirm 'Dismantle' in the popup ('Keep' backs out). The popup exists because the act is irreversible.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The selected building to remove. Must be owned by the acting corporation. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The building entity exists (rejected_invalid otherwise).
- The corporation owns the building (rejected_not_owner otherwise).
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** Enqueued at confirm; executed against the mutable world after the draw. The building's components are erased, its id is removed from the corporation's assets, and the tile slot is freed for something else. NO refund — the build cost is not returned; demolition destroys the asset outright. A rejected attempt changes nothing and shows nothing beyond the world staying identical.

**Reason to select.** Frees a capacity-capped tile for a better use — the press when the tile is worth more re-purposed than the building is worth running. For a merely loss-making building, idle is the better press: demolition is irreversible and refundless.

### `gameplay.hire_unit` — The 'Hire' block of the Selection info element, shown when the selected tile carries the player's own COMPLETED military base (src/ui/selection_panel.cpp), and the Military ledger's Raise press (nav rail slot 7, Recruit tab; ledger.military_raise). Also a corp_verb, so an agent issues it against the corp-command seam and a rival corp's scorer issues it too (BL-324, widened by the standing-rules exception).

**Press.** Select a tile carrying your completed military base. The Selection band shows a 'Hire' list, one row per roster row currently available to your corporation under the campaign roster band (industrial). Click 'Hire' on a row. The button queues a corp_command applied at the frame's end through apply_corp_command — the same call an agent makes, with the same re-validation.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id` | The muster tile — must carry the acting corporation's own completed, non-decommissioned military_base. Carried in the command's `tile` field, the build/place_road convention. |
| `unit_type` | `uint16 (index into unit_roster_table())` | Which roster row to raise. Validated against the LIVE availability list, not a caller's cached one. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `unit_type` is a valid index into unit_roster_table() (rejected_invalid otherwise).
- That row is currently available to this corporation under the campaign roster band — re-checked against available_rows() at apply time, so a stale list is refused (rejected_invalid otherwise).
- `tile` names a real tile (rejected_invalid otherwise).
- That tile carries a military_base owned by the acting corporation, COMPLETE (ticks_remaining <= 0) and not decommissioned. A base still under construction does not qualify — BL-325 S2 moved hire onto the base and superseded BL-324's hire-anywhere (rejected_placement otherwise).
- BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30): the nation's LAND recruit pool holds the hire's recruits - its class's establishment x recruits per element, 1000 for a rifle unit and 200 for a tank unit (row_hire_recruits, BL-1748) - or the hire is refused rejected_no_recruits BEFORE any money moves, and nothing is mutated. The Military ledger's Raise is disabled with the shelf's words ('Needs 1000 recruits; the pool holds 200.'), and a refused press says the same. Read-only twin: hire_unit_check (corp_command.hpp), which runs every check before the payment legs in the seam's order. Recruits are made by the nation's military bases, 1000 a quarter each (granted month by month), from the people of each base's province, into one land pool capped at fifteen quarters of output.
- The nation can pay the row's hire cost, BOTH legs (rejected_funds otherwise): a credit cost of hire_base_cost + hire_cost_per_power × the row's power_mod (economy.lua § military, BL-394 — a floor, so even an ungated row is never free), plus a flat resource draw per gated axis of the row's gate and its design's kit. BL-1868 (MARKETS.md § The one held stock): a MILITARY good (kit goods, ordnance, food rations, refined fuel) is taken off the nation's Strategic Headquarters, nearest the hire tile first, at no further price - the SHQ bought it; any other good (steel, ore, coal, produce) is bought off the nation's shelves at the posted price. A refusal on either leg leaves the nation wholly uncharged.

**Expected output.** The hire is PAID NOW and QUEUED (BL-1435; MILITARY.md § The muster interface): the credit cost is debited, each gated axis draws its flat resource cost and the land recruit pool gives the unit's recruits (BL-1463; row_hire_recruits, BL-1748), and a muster_order joins world::musters at the base with the row's muster days (90 for infantry, motorised and light armour, 135 for artillery and air defence, 180 for mechanised and armour). No unit exists yet and the out-param is null_entity. Each economy tick takes 90 days off; at zero a unit appears on the base's tile, owned by the acting nation, with count and establishment its class's (row_establishment, BL-1748: 1000 men, 50 tanks, 24 guns, 12 launchers) and `type` the roster index. An order whose base is demolished or decommissioned is dropped with no unit, and its recruits return to the land pool, not held to the pool's cap; the credits are not returned (Ben, 2026-10-31). An agency_event::kind::hired is reported.

**Reason to select.** You want force in the field, and this is the only verb that creates it. Units now FIGHT: a march onto a tile a nation you are hostile to holds opens a battle over it (MILITARY.md § Battles; the soft/hard land round), so force decides who holds a province. Weigh three costs: the base it needs (a completed military_base on your own ground), the wait (three to six months before the unit stands), and the recruits it spends: 50 from the land pool, which your bases refill from their provinces' people at 17 a month each (MILITARY.md § Recruits). A unit below its full men refills from the same pool as it stands, at 1 Logistic Point a recruit at its road - none past 8 tiles off it. Raise modern types: every pre-modern row starts obsolete (gameplay.set_unit_obsolete).

### `gameplay.idle` — Selection band, the expanded building card's right-hand 2x3 action grid (select the building on the canvas, or press its button in the tile card - the band then draws the host tile's card with that building expanded, and the grid retargets to it): 'Mothball' (a box with a line through it). A toggle: the same button reads 'Reopen' once mothballed.

**Press.** Select the owned, running building, click 'Mothball'. No confirmation - the act is reversible.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The building to idle. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The corporation owns the building (rejected_not_owner otherwise).
- The building is not already idled (rejected_state — a no-op in current state).
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** decommissioned := true immediately. From the next economy tick production stops and wages stop; material upkeep CONTINUES, and the building keeps occupying its tile. Status surfaces read 'Decommissioned' / 'Idled - producing nothing'. Fully reversible via resume. Rejected attempts change nothing.

**Reason to select.** A persistently loss-making building burns wages and maintenance every month; idling stops the wage bleed while keeping the asset and its tile for when prices recover. The reversible alternative to demolition — pay a small upkeep to keep the option open.

### `gameplay.place_road` — The Road fold of the tile construction ledger, below the building folds: three road-tier rows (Track / Road / Highway), each one row of the shared construction grid (glyph, name, cost, empty pip and stack columns, state mark, empty bar column, press), followed by Railroad (gameplay.lay_track) - plus the Planetary canvas, which is the second half of the control: the row ARMS and the canvas is where the crossing is aimed (BL-1370; docs/ui/ledgers/construction.md 'A road is built from a road to a tile, in two presses').

**Press.** TWO PRESSES, because a road is an EDGE and the request has to name which neighbour it crosses to. (1) Select a tile, open the Construction view (the Selection band's Construct button or nav-rail slot 3), scroll the building list to the Road fold, and press 'Build' on a tier: this ARMS the tier for that tile and does not build. The press then reads 'Stop', and pressing it again disarms - the armed state is visible, so it is a toggle. Closing the Road fold disarms too, since it hides that press. (2) Every tile the crossing may legally reach is outlined on the Planetary canvas, and a press on one of them lays THAT crossing and charges it. A press anywhere else on the canvas disarms and lays nothing. A TILE WITH NOWHERE LEFT TO GO HAS NO LIVE PRESS AT ALL: where `can_place_road` admits no side out of the selected tile at that tier, the 'Build' press is MUTED and unpressable (BL-1379, Ben 2026-10-18; construction.md 'A tile with nowhere to go mutes the press'), and its own hover card is the ONLY place the reason lives - 'Nowhere left to cross to from this tile at this tier: every side is either already roaded to this standard or one no crossing may take', or, where the tile carries no road to build out of, 'A road is laid from a road: this tile carries none, so there is nowhere to cross from. Bring one to a neighbour first.' The first cut left the press live and said the refusal by lighting nothing; Ben overruled it - a press that arms and then does nothing teaches nothing about why. THE MONEY REFUSAL MUTES THE SAME PRESS AND SHARES NO PHRASE WITH IT: it reads 'Can't afford it: the crossing charges N cr.' and nothing else. The highlighted set is exactly what `can_place_road` admits, side by side, so the offer and the gate cannot disagree. No UI press sends `road_side` 255 any more; the seam may still.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id` | One END of the crossing: a road is an EDGE between two tile centres (BL-1340, LOGISTICS.md § 4), never a property of one. Either end may be WATER — a run of such crossings is a bridge (Ben, 2026-10-17). |
| `road_side` | `uint8 [0, 5] or 255` | The hex side of `tile` the road crosses: 0=E, 1=NE, 2=NW, 3=W, 4=SW, 5=SE (odd-r offsets). The UI now always names one - it is the tile the second press landed on, resolved back to its side (BL-1370). Only a side a cost walk can CROSS may carry a road (Ben, 2026-10-17): the walks are 4-cardinal, so an even row takes 0/1/3/5 and an odd row 0/2/3/4, and the other two are refused - a road there would be bought and billed and crossed by nothing. 255 means NO SIDE NAMED and is a SEAM-ONLY value now: the verb then UPGRADES the crossing the tile already has (its highest below the pressed tier, ties to the lower side index), or lays the cheapest crossing if the tile has none at all. That guess is what made a tile the player was building OUT of answer 'this tile already has an equal or better road', which is why no player surface passes it. Any value outside 0-5 and 255 rejects the whole command at the wire boundary. |
| `road_tier` | `uint8 [1, 3]` | 1 = Track, 2 = Road, 3 = Highway. Higher tiers cost more and cut the crossing's traversal cost further. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The tile entity exists (rejected_invalid otherwise).
- `road_side` is 0-5 or 255; any other value rejects the command whole, mutating nothing (the untrusted-seam rule).
- Any of the six sides may be named (Ben, 2026-12-10, BL-1862: every side may carry a road); the walks step a road diagonal wherever one is laid.
- can_place_road accepts the resolved side: the side HAS a neighbour on the grid (a road to nowhere cannot be expressed - the top and bottom rows do not wrap), the crossing does not have WATER AT BOTH ENDS (a crossing the player lays must touch land at one end), and the tier is strictly above what that crossing already holds. One end in water is fine: the crossing is a bridge.
- From the UI this is never a refusal the player meets as text: the armed canvas offers only the sides can_place_road admits, so an illegal crossing has nothing to press - and where it admits NOTHING the press never arms at all, because it is muted (BL-1379). The seam is unaffected: it may still issue a command the gate then rejects.
- With no side named (seam only), a tile whose every crossing already stands at or above the tier is refused rather than quietly given a second crossing on a fresh side.
- The balance covers the tier's build cost plus materials priced at the tile's local market (rejected_funds; the row disables Build with 'Can't afford').
- BL-1406: a road is never built OUT of ground that is not the player's nation's. The row's muted explainer says which: 'Another nation holds this tile' for foreign ground, 'No nation holds this tile' for unowned ground (both are the rules' foreign_ground refusal).

**Expected output.** INSTANT, unlike building construction: on execution the CROSSING rises to the tier - both halves, `road_side` of the tile and the facing side of the neighbour, so the two always agree - the full cost is debited ONCE, and the world's A* cost cache is invalidated so freight dispatch immediately sees the lower cost of that step. The UI disarms on the same press, so one aim lays one crossing; another crossing out of the same tile is another two presses. The discount belongs to the edge, not to either tile (BL-1340), and it is the same price in both directions, unlike a river's. A crossing over WATER is a bridge and is paid at its road tier's price rather than the sea leg's, so it beats the water it spans (Ben, 2026-10-17). A road is an edge mutation, not a building - it occupies no build slot. BL-1816 (Ben, 2026-12-03; LOGISTICS.md § 4): a NEW crossing the player's nation lays onto NEUTRAL ground - a tile no nation owns, in a province no nation holds - CLAIMS that tile: it becomes the nation's own ground (owner, tile list, deposit profile), so the next crossing may be laid from it. Raising the tier of a crossing that already reaches neutral ground claims nothing. A rival nation's road claims nothing yet (an AI widening, raised with Ben). Rejected attempts change nothing and cost nothing.

**Reason to select.** Lowers the intra-body haul cost of one step, cheapening every supply run that crosses it — the press that tightens the chain between extraction sites, processors and the market. Worth it on the boundaries real freight crosses; a crossing nothing uses is pure spend.

### `gameplay.place_sell_order` — RETIRED (BL-1265, 2026-10-10: the order book retired with corporation pools — no corporation holds goods; production lands on its market's shelf and is sold at the clearing price (MARKETS.md § The shelf economy), so there is nothing for a sell order to hold back or list). No surface issues it: the press was removed from the UI with the system it drove. The corp_verb slot `place_sell_order` survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam or --serve the verb is still ACCEPTED AS A NUMBER and REJECTED (rejected_invalid), mutating nothing. To move goods to a better market use gameplay.set_trade; there is no longer a way to hold goods off a market.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid), for every corporation, and mutates nothing.

**Expected output.** rejected_invalid, always. BL-1265, 2026-10-10: the order book retired with corporation pools — no corporation holds goods; production lands on its market's shelf and is sold at the clearing price (MARKETS.md § The shelf economy), so there is nothing for a sell order to hold back or list

**Reason to select.** Never. To move goods to a better market use gameplay.set_trade; there is no longer a way to hold goods off a market.

### `gameplay.remove_sell_order` — RETIRED (BL-1265, 2026-10-10: the order book retired with corporation pools (MARKETS.md § The shelf economy); there are no standing sell orders to remove). No surface issues it: the press was removed from the UI with the system it drove. The corp_verb slot `remove_sell_order` survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam or --serve the verb is still ACCEPTED AS A NUMBER and REJECTED (rejected_invalid), mutating nothing. To stop a trade use gameplay.clear_trade.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid), for every corporation, and mutates nothing.

**Expected output.** rejected_invalid, always. BL-1265, 2026-10-10: the order book retired with corporation pools (MARKETS.md § The shelf economy); there are no standing sell orders to remove

**Reason to select.** Never. To stop a trade use gameplay.clear_trade.

### `gameplay.request_quote` — RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. No surface issues it. The corp_verb slot survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam (--serve COMMAND, the MCP server, the live seam) and in-process alike the verb is REFUSED (rejected_invalid), mutating nothing.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid) and mutates nothing.

**Expected output.** rejected_invalid, always. RETIRED (BL-1407 (Ben, 2026-10-23: corporations and companies are retired; named-supplier procurement with them - docs/economy/CONTRACTS.md, docs/GLOSSARY.md)): there is no supplier firm to ask. 

**Reason to select.** Never.

### `gameplay.resume` — Selection band, the expanded building card's right-hand 2x3 action grid (select the building on the canvas, or press its button in the tile card - the band then draws the host tile's card with that building expanded, and the grid retargets to it): the 'Mothball' button, which reads 'Reopen' (an open-box glyph) while the building is mothballed - pressing it again undoes the mothball (Toggle rule).

**Press.** Select the owned, mothballed building, click the Mothball/Reopen button.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The idled building to restart. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The corporation owns the building (rejected_not_owner otherwise).
- The building is currently idled (rejected_state otherwise — resuming a running building is a no-op).
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** decommissioned := false immediately; production and wages restart on the next economy tick at the building's existing workforce target and recipe. Rejected attempts change nothing.

**Reason to select.** The idled asset now reads profitable again — prices recovered or inputs cheapened — so resuming captures margin with zero capex. The AI's own dial_resume fires on exactly this signal.

### `gameplay.set_recipe` — The method DROPDOWN (`draw_method_combo`), one control in three places (Ben, 2026-12-16). On the player's own processing building's or extraction site's Selection card it is the card's one lever. In the Construction ledger's Buildings view it stands beside each building of the expanded type, and once more on that type's 'All' row, where one choice steps every stack of the type that can take it. The list holds the running method and each legal step: a step that costs money is labelled with what it is and its price for the whole stack ('Upgrade to Bessemer Converter - 100 cr for the 2 buildings here, one way'); a free one by its name ('Mechanised'); a site's method research has not opened is listed locked ('Mechanised - needs Offshore Drilling'). Each row's hover is the method card: its inputs and outputs, glyph, good and figure a month. The same steps are the Method grid under the Buildings view (`draw_production_method_section`, processing only): one row per step with its expected profit and a Switch glyph. The profit is the Build door's quote asked for this running plant (`quote_site` with the building): obtainable inputs, the output's settling price, the tile's Logistic Point cover, the plant's real staffing, supply factor and condition, against a market with its own last month taken out; a method it could not feed reads upkeep alone. Only the building's own methods are ever offered, and a recipe research opens (Wind Turbine, by Wind Power) only once the nation holds its node.

**Press.** Select the building and choose from the dropdown on its card. Or open the Construction ledger (nav rail slot 3, or the card's 'Open in ledger' button), expand the building's type, and choose from the dropdown on its row, or on the 'All' row for the whole type. Or select it there and press Switch on the method grid's row. Every press is one function (`method_grid_press`), one per stack.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The building whose recipe changes. |
| `recipe` | `uint16 recipe id` | The method to run: another method of the SAME product building (recipe::group), and a legal step from the running one - a variant, or the running method's upgrade. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The corporation owns the building (rejected_not_owner otherwise).
- The recipe is a method of the building's own product building (one building per product, Ben 2026-11-11 - another building's method is refused outright as cross_group, so it is never offered: rejected_invalid), AND a legal step from the running method: a VARIANT (different raws, same depth, both ways) or the UPGRADE that names it (the deeper method, one way). The step back down from an upgrade is refused as one_way (rejected_invalid) and never offered. An extraction site's methods are the exception: any step between two of the era goes both ways.
- ONE METHOD PER STACK: the step moves every building of the product on the tile at once, none of which may be on cooldown (rejected_cooldown), and costs the step's price for each (rejected_funds if the treasury's uncommitted part cannot cover all of them). An extraction step costs nothing and sets no cooldown; a step forward is still rejected_funds where the uncommitted treasury cannot cover the rise in the month's bill, and the step back never is.
- The actor's nation holds the node that opens the recipe, if one does (RESEARCH.md; a locked recipe is never offered, and try_switch_recipe refuses it as tech_locked).
- Construction is complete - the ledger draws 'Under construction.' instead of the levers while ticks_remaining > 0.
- The building is a processing facility or an extraction site (nothing else has a method to choose: rejected_invalid). On an extraction site the recipe is an EXTRACTION METHOD of the era (PRODUCTION.md § Extraction methods): Hand and Mechanised (industrial; opened by Offshore Drilling) or Hand and Tooled (ancient), both ways and free, over every site of the stack on that deposit. `extraction_hand` is the id that steps back. A method id on a processing building, or a processing recipe on a site, is rejected_invalid. The dropdown lists a step research has not opened as locked, naming its technology.
- The recipe runs on the building's body's air (Ben, 2026-10-09; PRODUCTION.md § Propellant Plant): propellant_electrolysis only on an airless body, propellant_atmospheric only on a body with an atmosphere (rejected_wrong_air otherwise; try_switch_recipe returns wrong_air). The Method grid never offers a wrong-air row.
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** On success, an immediate write to EVERY building of the product stack on the tile, gated by economy.recipe_switch: a one-off credit cost per building - switch_cost for a variant, upgrade_cost for an upgrade, nothing at an extraction site - debited from the nation's treasury, and a cooldown on each before the stack may step again. From the next economy tick the stack consumes the new method's inputs and makes the same product; its profit readout and its input demand on the local market change with it. Re-selecting the method already active, another building's method, the step back down a works' upgrade, a step on cooldown, or one without enough credit all reject and change nothing. A press the seam still refuses is said beneath the card's control in the grid's status line and under the building's ledger row rather than discarded.

**Reason to select.** The lever on a processor's input bill, free of new capex: a variant chases cheaper or nearer raws for the same product, and an upgrade takes the deeper method once its extra good is reachable (it is not always cheaper: it depends on what that good costs where the stack stands). It never changes what the building makes - a different product is a different building, dismantled and rebuilt. On an extraction site Mechanised doubles the output and the drain on the deposit with the same labour, for engines and refined fuel per unit; short of either it works between the two rates, never below the hand rate. It is free to try and free to undo.

### `gameplay.set_workforce` — No UI (BL-1322, Ben 2026-10-13: the player has no workforce control). The workforce slider on the expanded building card and in the Construction ledger's Buildings view is retired; both now show the target as a read-only bar. A RIVAL-ONLY corp_verb: the background scorer's workforce dial issues it under its grant (AI_OPPONENT.md § 11), and the command seam refuses it for the player's corporation.

**Press.** None for the player. `COMMAND corp=<rival> verb=3 subject=<building> workforce=<0-200>` on the --serve line protocol reaches it only for a corporation that is not the player's; for the player's corporation it is rejected_invalid and mutates nothing.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The building whose staffing target changes. |
| `workforce` | `int [0, 200]` | Internal staffing target, 0-200; shown to the player as target/2 % of full employment (Ben, 2026-10-13: 100 % is the label for full employment). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The acting corporation is NOT the player's (rejected_invalid otherwise - the game sets the player's workforce, PRODUCTION.md § Workforce target and the auto-solver).
- The corporation owns the building (rejected_not_owner otherwise).
- The value is inside [0, 200] (rejected_invalid otherwise).
- The building is a PRODUCER - extraction or processing (rejected_invalid otherwise). Infrastructure (port, truck depot, railway station, marketplace, launchpad, military base, research and education) is authored at full employment, 200 internal, and stays there (Ben, 2026-10-26; PRODUCTION.md § Labour demand and the shortfall).
- Construction is complete - the ledger draws 'Under construction.' instead of the levers while ticks_remaining > 0.
- The building is not ALREADY at that target AND already pinned (rejected_state otherwise). Setting the value the auto-solver happens to be holding is NOT a no-op - it takes control away from the solver, which is a real change.
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** A rival's workforce_target is set AND its workforce_auto flag is cleared (the flag records that the dial, not the solver, holds the value - `dial_idled` reads it). Actual staffing is the target mediated by body-level labour contention. Wages scale with assigned workforce; output scales with effective workforce. For the player's corporation the verb is refused and nothing changes: the economy tick moves each of the player's producing buildings one 25 % step a quarter (every third month) toward the solver's most profitable target on the grid 0/25/50/75/100.

**Reason to select.** A rival's lever, scored by its workforce dial: throttle to cut losses without idling, or staff to 0 to park a building cheaply. Not a player action - the player's staffing follows the market one step a quarter.

### `gameplay.set_workforce_auto` — No UI (BL-1322, Ben 2026-10-13): the building card's Auto control is retired with player workforce control; its action-grid cell is Reserved. The corp_verb remains in the enum (append-only) and the command seam refuses it for the player's corporation.

**Press.** None for the player. On the --serve line protocol it is rejected_invalid for the player's corporation and mutates nothing; no scorer emits it.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | The building handed back to the auto-solver. Carried in the command's `subject`. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The acting corporation is NOT the player's (rejected_invalid otherwise).
- `subject` names a real building (rejected_invalid otherwise).
- The corporation owns the building (rejected_not_owner otherwise).
- The building is not ALREADY on auto (rejected_state otherwise — a genuine no-op).
- Construction is complete (the UI hides the controls until then; the seam does not itself gate on this).
- BL-1296 (state industry): with `as_nation` set (wire key `nation=`) the verb acts on that NATION's state buildings instead of the corporation's own, paid from its treasury — see gameplay.state_industry_command for the preconditions that then apply (the acting corporation must be the nation's champion; the building must be the nation's; money is the treasury's uncommitted part).

**Expected output.** For a non-player corporation: workforce_auto := true, which only clears the dial-idled record (`dial_idled`); the auto-solver runs on the player's corporation alone. For the player's corporation: refused, nothing changes - the game sets the player's workforce every month regardless of the flag.

**Reason to select.** None for the player: the opt-out it undid is retired (AI_OPPONENT.md § 11, amended 2026-10-13).

### `gameplay.state_industry_command` — The command seam only (--serve / MCP `issue_command` with `nation`, and the verify API's `corp_command{as_nation=...}`). No ledger or card control yet: a state building's card names its nation as owner ("Owner: <nation> (state industry)") and offers no levers.

**Press.** Issue one of a corporation's building verbs — build (0), demolish (1), set_recipe (2), set_workforce (3), idle (4), resume (5), set_workforce_auto (11) — with `corp` = your corporation and `nation` = your corporation's home nation. The champion's blackboard lists the nation's `treasury` and every state building (`state_building_*` facts, including `state_building_idle`).

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (wire key `nation`; corp_command::as_nation)` | The nation whose state industry the command acts on. 0 / omitted = the corporation's own book (every other command). |
| `verb args` | `as the underlying verb` | subject / workforce / recipe exactly as the corporation verb reads them; build reads tile, type (must be 2, processing_facility) and recipe (must be NAMED and strategic). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- Wire: `nation` parses as an entity id (rejected_invalid otherwise); unless the session runs `--as any`, it must equal the session corporation's home nation (rejected_not_owner otherwise) — actor authority reaches the session's nation and no other.
- The nation exists (rejected_invalid) and the acting corporation is its CHAMPION — the seated corporation for the player's nation, else the nation's lowest-id specialist (rejected_not_owner).
- The verb is one of the seven building verbs (rejected_invalid otherwise — no survey, trade, unit or stance verb acts for a state).
- A named building exists (rejected_invalid) and is in the nation's state industry (rejected_not_owner).
- build: type processing_facility on a recipe the state runs — one making steel, power, refined fuel, ordnance, spacecraft components or propellant (rejected_invalid otherwise); on a tile of the nation's own territory, plus every ordinary placement, era, tech and air gate (rejected_placement / rejected_tech_locked / rejected_wrong_air); its whole capex within the treasury's UNCOMMITTED part — the treasury less what this tick's funded state buildings are owed (rejected_funds).
- set_recipe: the ordinary gates - the recipe a method of the building's own product building and a legal step (variant, or upgrade one way), the whole stack off cooldown, tech and air; the step's cost per building of the stack comes from the treasury's uncommitted part (rejected_funds).
- A rejection mutates nothing.

**Expected output.** The underlying verb's effect on a STATE building: a build joins the nation's state_assets, its whole flat build cost paid from the treasury at placement and its materials billed in arrears each tick; a dial, retool, idle or resume changes the state building exactly as it would a corporation's. Each tick the funding gate runs first: a state building whose whole cost this tick (maintenance, wages at full staffing, a full run of inputs, upkeep goods, and the construction materials it owes in arrears) does not fit in what is left of the treasury IDLES for the tick — it produces, draws and pays nothing. At an empty treasury a building that earns more than its bill still runs (FINANCE.md § The money loop, earners keep running), and a sale short of the posted-price estimate leaves the treasury briefly below zero. A running state building's sales land in the treasury at the clearing price and its inputs, wages and maintenance are paid from it.

**Reason to select.** The player runs its nation's strategic sectors — steel, energy, arms, space — beside its champion's private book (NATIONS.md § State industry). Build a state plant where the nation needs strategic capacity its firms will not supply; dial or idle one whose costs the treasury should not carry; demolish one to dispose of it (there is no privatisation verb).

### `gameplay.lay_track` — Select a tile (Planetary canvas click), then Construction ledger > Construction view > the tile's building list > Road fold (after Highway) > 'Railroad' row > 'Build'. NO ARMED TOOL, and that is a real difference from the ROAD rows it sits under: a road is a crossing between two tiles and so arms and is then aimed at a neighbour (BL-1370, gameplay.place_road), while rail track is laid ON a tile and names no side at all (LOGISTICS.md 4c) - so this press builds where the road presses arm. Also the command seam (--serve / MCP `issue_command` verb `lay_track` with `nation`; the verify API's `corp_command{verb=lay_track, as_nation=...}`).

**Press.** UI: select the tile on the map; in the Construction view's building list for it, the Railroad row (rail track, at the foot of the Road fold) is ONE LINE of the same construction grid as every building row above it (BL-1366): glyph, name, cost, an empty pip column, the stack as 0/1, the state mark, an empty bar column and the 'Build' press. The sentences are on its per-column hover cards - the credits and the steel bought at the tile market and the treasury behind them on the cost column, the upkeep per mo on the bar column, and the refusal on the press, which is MUTED (BeginDisabled) rather than replaced when the tile refuses it - the same mechanism and the same contract as the road rows above it (BL-1379). THE GROUND REFUSAL AND THE MONEY ONE SHARE NO PHRASE: the ground reads 'Not your nation's ground' / 'Nowhere to lay it from: a line starts at one of your nation's cities, or touches track you already own' / 'Nowhere to lay it from: this tile does not touch the run's last one' / 'Already carries track', and the money reads 'Can't afford it: no Steel on this market's shelf' or 'Can't afford it: the treasury cannot cover the track'. Press 'Build' - it BUILDS, it does not arm, unlike the road rows above it: the UI issues ONE corp_verb 36 (`lay_track`) for that tile, `corp` = the seat, `nation` = the seat's home nation, and words the outcome under the Railroad row. A line is laid tile by tile: select the next tile touching the line and press Build again. Seam: issue corp_verb 36 with `corp`, `nation` and `tile` directly.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id` | The tile to lay one tile of rail track on. |
| `nation` | `entity_id (wire key `nation`; corp_command::as_nation)` | The nation laying (and paying for) the track: the seat's home nation. Omitted = the corporation's own book, which lays no track (rejected_invalid). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- Wire: every field parses into its real domain (rejected_invalid otherwise); unless the session runs `--as any`, `corp` is the session corporation and `nation` its home nation (rejected_not_owner otherwise).
- `corp` is the SEAT (world::player_entity) and the nation's CHAMPION (rejected_not_owner): the player's nation lays track; no rival does (no AI_OPPONENT.md § 11 grant covers rail).
- The tile exists (rejected_invalid), is land, carries no track yet, and is the nation's own ground (rejected_placement).
- The tile EXTENDS one of the nation's own lines (a cardinal neighbour is its track) or OPENS a line at a city (rejected_placement otherwise).
- The railway exists in the campaign's era (rejected_era_locked).
- The treasury's UNCOMMITTED part covers `rail.track_build_cost` + `rail.track_steel_per_tile` x the tile market's steel price (rejected_funds).
- A rejection mutates nothing.

**Expected output.** The tile carries the nation's rail track at once, and the price leaves the treasury up front (like a road). From the next settlement the tile bills `rail.track_upkeep_per_tile` a tick to the treasury (never below zero). Rail track carries goods only between STATIONS: a haul boards at a station, rides connected track no hostile unit stands on, and leaves at another, chosen by the router only where road -> rail -> road is cheaper than the road alone.

**Reason to select.** Cheapen the nation's long land hauls: a line between two cities with stations moves goods at a fraction of the road's cost per tile, so markets far apart overland trade where they could not.

### `gameplay.set_logistics_shares` — RETIRED (BL-1405, Ben 2026-10-23: after the fold every building on a nation's ground is the nation's, so a nation's Logistic Point pool serves its own buildings as ONE class; the state / champion / other split has no subject (LOGISTICS.md § Logistic Points, "One pool")). No surface issues it. The corp_verb slot `set_logistics_shares` (37) survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering); a rule stored in an old save still loads and is ignored.

**Press.** None. Over the command seam or --serve the verb is still ACCEPTED AS A NUMBER and REJECTED (rejected_invalid), from every actor, mutating nothing. Every claim on a nation's pool is one queue: met in full while points suffice, served nearest-first when they do not.

**Valid when:**
- None can be met: every call is rejected (rejected_invalid), for every actor, and mutates nothing.

**Expected output.** rejected_invalid, always. BL-1405, Ben 2026-10-23: after the fold every building on a nation's ground is the nation's, so a nation's Logistic Point pool serves its own buildings as ONE class; the state / champion / other split has no subject (LOGISTICS.md § Logistic Points, "One pool")

**Reason to select.** Never. There is nothing to share: the pool is one class.

### `gameplay.build_station` — Select a city tile (Planetary canvas click), then Construction ledger > Construction view > the tile's building list > Infrastructure fold > 'Railway Station' row > 'Build'. Also the command seam (--serve / MCP `issue_command` verb `build` with `type` 11 and `nation`).

**Press.** UI: select the tile on the map; the Infrastructure fold's Railway Station row is ONE LINE of the construction grid, in the same columns as the Port and Hub rows beside it (BL-1366): its cost, the stack as 0/1, the state mark and the 'Build' press, with the treasury, the upkeep per mo and the refusal (a station stands in a city / must touch track / a station stands here / 'Can't afford it: the treasury cannot cover the station') on its per-column hover cards. The press is MUTED on a refusal rather than replaced by it, and the money refusal shares no phrase with the ground ones (BL-1379). Press 'Build': the UI issues corp_verb 0 (`build`) with `type` = 11 (railway_station), `tile`, `corp` = the seat and `nation` = the seat's home nation, and words the outcome under the Railroad row. Seam: issue the same command directly.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id` | A city tile with rail track on it or on a cardinal neighbour. |
| `type` | `building_type` | 11 (railway_station). |
| `nation` | `entity_id (wire key `nation`)` | The seat's home nation; a station is state industry and is never built on a corporation's own book (rejected_invalid). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- As gameplay.lay_track's wire, seat and champion rules (rejected_invalid / rejected_not_owner); no recipe is named (rejected_invalid).
- The tile is the nation's own ground, a CITY (a population centre) touching track, and holds no station yet (rejected_placement), plus the ordinary era and reach gates.
- Its whole capex fits the treasury's uncommitted part (rejected_funds).
- A rejection mutates nothing.

**Expected output.** A Railway Station site joins the nation's state industry (zero staff, built pay-as-you-build from the treasury, maintenance once standing). Complete, it is where goods board and leave the rail network.

**Reason to select.** A line with no station carries nothing: put a station at each city the line should serve.

### `gameplay.dispatch_convoy` — RETIRED (BL-1266, 2026-10-10: trade is the only way goods move between markets (TRADE.md); a convoy is now the SHIPMENT of a trade, created by the trade pass, never dispatched on its own. The market Selection card's Dispatch convoy form is gone; the card's Trade section carries a "Trades" door onto the Market Ledger's Trades tab instead). No surface issues it: the press was removed from the UI with the system it drove. The corp_verb slot `dispatch_convoy` survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam or --serve the verb is still ACCEPTED AS A NUMBER and REJECTED (rejected_invalid), mutating nothing. To move goods between markets use gameplay.set_trade (a standing route the trade pass ships every tick). gameplay.hold_convoy still stops or releases a trade's shipment in transit.

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): REFUSED ON THE WIRE (rejected_invalid, before the seam, mutating nothing) once the world is folded - which is every campaign start. It is a firm's verb and the seam admits no nation acting as itself on it; the seat corporation it would need holds nothing after the fold. An unfolded world (a fixture) keeps the corporation actor.
- None can be met: every call is rejected (rejected_invalid), for every corporation, and mutates nothing.

**Expected output.** rejected_invalid, always. BL-1266, 2026-10-10: trade is the only way goods move between markets (TRADE.md); a convoy is now the SHIPMENT of a trade, created by the trade pass, never dispatched on its own. The market Selection card's Dispatch convoy form is gone; the card's Trade section carries a "Trades" door onto the Market Ledger's Trades tab instead

**Reason to select.** Never. To move goods between markets use gameplay.set_trade (a standing route the trade pass ships every tick). gameplay.hold_convoy still stops or releases a trade's shipment in transit.

### `gameplay.set_trade` — The 'Trades' tab of the Market Ledger (nav rail slot 5 -> tab 'Trades'; or a market's Selection card -> 'Trades', which opens the ledger aimed at that market). Issued the same way against the corp-command seam, or over --serve; a rival corporation's scorer issues it too under the AI_OPPONENT.md § 11 grant (a rival may set its own trades).

**Press.** In the Trades tab, open the 'Add a trade' fold under 'My trades', pick a Good (the source market's goods that trade carries: base price > 0 there and a trade capacity > 0), a From market and a To market (every market, by city name), enter Points, and press 'Add trade'. A 'Potential trades' row's '+' fills the form with that route (good, its source market, its destination) and opens the fold; rows list exports from and imports to this market in one list whatever trade points the nation has, highest profit per trade point first, and the '+' is disabled, with the reason on hover, where the nation makes no points at the route's source. The form shows 'Ships up to N units a tick' (points x the good's capacity) before the press. The seam's answer prints under the fold ('Trade set.' or why it was refused). Over the seam: verb set_trade with target = good, subject = from market, counterparty = to market, quantity = points, order = 0 to ADD; a nonzero order CHANGES the caller's own trade with that id in place (same id, same place in the spending order) — the UI has no change press; it removes and re-adds.

| Arg | Type | Meaning |
|---|---|---|
| `resource` | `resource_type` | The good to move, carried in the command's `target` field. Must be a good trade carries (capacity > 0 in economy.trade) and not a grid good. |
| `from_market` | `entity_id` | The market the trade BUYS on, carried in `subject`. Each tick the trade buys off this market's SHELF at its posted price, under the fair-price ceiling, like any bid. |
| `to_market` | `entity_id` | The market the goods LAND and SELL on, carried in `counterparty` (as for the retired dispatch_convoy, counterparty names a market here, not a corporation). Must differ from from_market. |
| `points` | `float > 0` | Trade points assigned per tick, carried in `quantity`. Each tick the trade ships up to points x capacity(resource) units. Finite, > 0 and <= max_trade_points (1e6); refused whole otherwise, never clamped. |
| `trade_id` | `uint32 (0 = add)` | Carried in `order`. 0 adds a new trade; nonzero names one of the caller's own trades to change in place. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- Both markets stand on ONE BODY (rejected_placement otherwise, with the words 'goods cross between bodies by rocket, from a Launchpad'): trade points never move goods between bodies (BL-1923; TRADE.md § Trade between bodies: rockets).
- The trade is well-formed (`trade_is_valid`; rejected_invalid otherwise): two distinct existing markets, a good trade carries (capacity > 0, not a grid good), finite points > 0 and <= 1e6.
- The destination market's nation does not embargo the actor when ADDING a trade or RAISING one (more points, or a change that re-points it) - rejected_embargo otherwise; BL-1418, RELATIONS.md § 3. Shrinking an existing trade on its own route, or clearing it, is never refused. A trade already standing when an embargo is enacted is kept and ships nothing while it holds.
- When changing (nonzero order): the id names one of the caller's OWN trades. Another corporation's trade and a nonexistent one both answer rejected_invalid — no existence oracle (BL-397).
- When adding: the corporation holds fewer than max_trades_per_corp (64) trades (rejected_state otherwise — the list is capped and a trade past the cap is refused, not dropped).
- NOT checked at set time, by design: whether the source shelf holds the good, or whether the corporation makes any trade points. A trade that cannot ship this tick simply ships nothing; it stands until its owner changes it.

**Expected output.** A STANDING trade in WORLD state — `world::trades` (a standing_trade: id, owner, resource, from_market, to_market, points), appended, so placement order is the order the owner's reserve is spent in; serialised (save v46). The response does not carry the id; the Trades tab's 'My trades' rows (and world::trades) show it. Each economy tick the TRADE PASS (run_trades, after production lands and before clearing) spends the corporation's RESERVED trade points (gameplay.set_trade_reserve, clamped to the points its Planetary Marketplaces and Ports made) on its manual trades in order: each ships up to points x capacity units — bought off the source shelf at the posted price (billed by the clear, read by the fair-price ceiling), the haul paid from the balance (price_trade_leg: the network's cost), and the cargo travels as a convoy for the leg's travel time (visible in the Convoys ledger, interdictable, holdable), landing on and SELLING at the destination's clearing price. The trader keeps the margin (destination price - source price - haul) and pays the haul; A TRADE THAT LOSES MONEY STILL RUNS until its owner changes it. Points the manual trades do not use are not spent by them; the unreserved rest goes to AUTO trade. A rejected command mutates nothing.

**Reason to select.** The only way to move goods between markets on purpose. Auto trade already spends the unreserved points on the best-margin routes leaving each market where you hold a trade building, out of that market's own points, so a manual trade earns its points when you want something auto would not choose: feeding your own processors' market, pre-positioning a good before a project, holding a route open through a dip, or supplying a market auto cannot see as best. Weigh it against the points it takes from auto and the fact that it runs at a loss without complaint.

### `gameplay.clear_trade` — The 'Trades' tab of the Market Ledger (nav rail slot 5 -> tab 'Trades'; or a market's Selection card -> 'Trades', which opens the ledger aimed at that market). Issued the same way against the corp-command seam, or over --serve; a rival corporation's scorer issues it too under the AI_OPPONENT.md § 11 grant (a rival may set its own trades).

**Press.** In the Trades tab's 'My trades' table, press the row's 'x'. The table lists the player's trades that leave or land on the selected market (placement order), so a trade elsewhere is cleared from either of its markets' tabs. Over the seam: verb clear_trade with order = the trade's id.

| Arg | Type | Meaning |
|---|---|---|
| `trade_id` | `uint32 > 0` | Which trade to erase, by its stable `standing_trade::id` (carried in `order`) — never reused, unaffected by the erase of any other trade. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The id is nonzero and names one of the caller's OWN trades (rejected_invalid otherwise; another corporation's trade and a nonexistent one answer alike — BL-397, no existence oracle).

**Expected output.** The trade is erased from `world::trades` immediately, at no cost; every surviving trade keeps its id and its place in the spending order. From the next trade pass it ships nothing; its points return to the pool the reserve covers (and, unreserved, to auto). Shipments already in flight are NOT recalled — they land and sell as committed. A rejected command mutates nothing.

**Reason to select.** Stop a route that has stopped earning, or free its points for another trade or for auto. Cheap and immediate; the only lag is cargo already on the lane.

### `gameplay.found_market` — The tile element's 'Build here' column (Selection band, a tile selected): a 'Found market' press at the head of the column, drawn on any land tile that carries a population centre. Issued the same way against the corp-command seam, or over --serve.

**Press.** Select a tile carrying a population centre (click it on the Planetary canvas) and press 'Found market' in the Build here column. Under the press a line names the materials (40 Steel, 80 Timber, 120 Stone), a good the shelves hold too little of in the loss colour; its hover card says what it does, or why it is dimmed, and lists each material against what the nation holds. The press is never hidden on such a tile: it dims with the reason. Over the seam: verb found_market with subject = the population centre.

| Arg | Type | Meaning |
|---|---|---|
| `centre` | `entity_id` | The population centre the market is centred on, carried in `subject`. The market's centre tile is that centre's tile. |

**Valid when:**
- BL-1407 (the player IS its nation): the press files as the seat and app::player_command re-points it to the nation (corp == as_nation); on the wire `COMMAND corp=<nation> nation=<nation> ...`. Any nation may issue it for itself, a rival under AI_OPPONENT.md § 11.
- The centre exists and has a tile (rejected_invalid).
- The tile stands on the body the carve priced (rejected_placement): 'A market cannot be founded on this body.'
- The centre is scale 2 or larger (rejected_placement): 'A <scale> is too small: a market is founded on a Settlement or larger.'
- The tile is the actor's RIGHTFUL ground, not ground it only occupies in a war (rejected_placement): 'Not your ground' / 'Occupied ground'.
- No standing market is centred on that tile (rejected_state): 'A market is already centred here.'
- The world recorded carve pricing (rejected_state).
- The shelves hold found_market_goods() (40 steel, 80 timber, 120 stone), and their price bound fits the treasury's uncommitted part (rejected_funds): 'Short of the materials on your shelves.' / 'The treasury cannot cover the materials.'
- Spectating: the press is dimmed.

**Expected output.** A new market in `world::markets`, centred on the centre's tile, priced as the carve priced its own markets; the materials are bought off the nation's shelves at their posted prices. Its catchment is won on cost from the ground around it, so the nation's nearby tiles stop leaking toward a neighbour's market. The new market appears in the Market Ledger's Market combo. A refusal mutates nothing.

**Reason to select.** Where the haul to the nearest market is dear, or a border leaks catchment to a neighbour's market. Weigh a thinner shelf and sharper price swings, and goods between your own markets paying loading twice plus a trade leg (MARKETS.md § How many markets).

### `gameplay.close_market` — The Market Ledger (nav rail slot 5), under the market's top section and above the Goods / Trades tabs: a 'Close market' press, drawn when the selected market is centred on ground the player holds or rightfully owns. Issued the same way against the corp-command seam, or over --serve.

**Press.** Pick the market in the ledger's Body and Market combos (or select it on the canvas) and press 'Close market'. The press expands in place into what is lost - 'Close <market>? <X> units of stock lost, <N> trades cancelled' (and convoys bound there, when any) - with 'Confirm' and 'Cancel'. 'Confirm' issues the verb; 'Cancel', or pressing 'Close market' again (a toggle while the confirm is open), folds it. The press is never hidden on such a market: it dims with the refusal on its hover card. Over the seam: verb close_market with subject = the market.

| Arg | Type | Meaning |
|---|---|---|
| `market` | `entity_id` | The market to close, carried in `subject`. |

**Valid when:**
- BL-1407 (the player IS its nation): the press files as the seat and app::player_command re-points it to the nation (corp == as_nation); on the wire `COMMAND corp=<nation> nation=<nation> ...`. Any nation may issue it for itself, a rival under AI_OPPONENT.md § 11.
- The market stands (rejected_invalid).
- Its centre tile is the actor's RIGHTFUL ground (rejected_not_owner): 'Occupied ground: you close only markets on your own rightful ground.'
- It is not a major nation's capital market (rejected_state): 'A major nation's capital market is never closed.'
- It is not the last market on its body (rejected_state): 'The last market on this body: its ground would have nowhere to clear.'
- No space haul or space convoy names it (rejected_state): 'A space haul names this market: it stays open until the haul is gone.'
- Spectating: the press is dimmed.

**Expected output.** The market is erased. Its shelf stock is LOST; every trade to or from it is cancelled; cargo in flight to it is lost (cargo sent from it lands where bound). It leaves no routing record, so its tiles join the nearest remaining markets by the ordinary catchment. A refusal mutates nothing.

**Reason to select.** Where a shelf is too thin to hold a price, or a market's catchment is better served pooled into a neighbour's deeper shelf. Sell down the shelf first: its stock is lost on closing.

### `gameplay.set_trade_reserve` — The 'Trades' tab of the Market Ledger (nav rail slot 5 -> tab 'Trades'; or a market's Selection card -> 'Trades', which opens the ledger aimed at that market). Issued the same way against the corp-command seam, or over --serve; a rival corporation's scorer issues it too under the AI_OPPONENT.md § 11 grant (a rival may set its own trades). The 'Trade points' section heads the tab.

**Press.** In the Trades tab's 'Trade points' section, type a value in the reserve field and press 'Set reserve' (disabled while the field equals the reserve already held). The line above reads 'Made X pts · manual Y · auto Z' (the points made on the last pass, the reserve as used, and the rest), and warns when the reserve is above what you make or your manual trades ask for more than it covers. Over the seam: verb set_trade_reserve with quantity = points.

| Arg | Type | Meaning |
|---|---|---|
| `points` | `float >= 0` | Trade points held back each tick for the corporation's MANUAL trades, carried in `quantity`. 0 = everything is auto. Finite, >= 0 and <= 1e6; refused whole otherwise. Any value in range is legal: it is clamped at use to what the corporation makes that tick. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- The acting corporation exists (rejected_no_corp otherwise).
- The value is finite, >= 0 and <= max_trade_points (1e6) (rejected_invalid otherwise).

**Expected output.** `corporation_component::trade_reserve` := points (serialised, save v46). From the next trade pass, min(reserve, points made) is spent on the manual trades in placement order and the rest goes to auto trade — the best margin-per-point routes leaving each market where the corporation holds a trade building, out of that market's own points, until the points run out or no route earns. Trade points are a RATE made each tick by completed, active Planetary Marketplaces (per unit of effective workforce) and Ports (flat) whose fuel and building-material upkeep was met; never banked. A rejected command mutates nothing.

**Reason to select.** Decide how much of your trade capacity you steer and how much the market steers for you. Raise it to fund manual trades (they ship nothing past the reserve); lower it to hand points back to auto when your routes are idle.

### `gameplay.hold_convoy` — The 'Hold' / 'Release' button on each row of the Market Ledger's Convoys tab (BL-453); also a corp_verb, issuable directly against the seam.

**Press.** Open the Market Ledger, switch to the Convoys tab; each in-flight convoy of the player's corp renders as a row — cargo and quantity, source and destination market, mode, a progress bar carrying its TICKS TO ARRIVAL, and the haul cost already paid — with a small 'Hold' button, reading 'Release' when the convoy is already held. Immediate, no confirmation. The row queues a corp_command naming the convoy's id, which the frame's end applies through apply_corp_command — the same call an agent makes.

| Arg | Type | Meaning |
|---|---|---|
| `convoy` | `uint32 convoy id` | Which convoy to stop or release, by its stable `convoy_component::id` — NOT its index in world::convoys, which an arrival re-points by erasing from the middle of the vector. THIS IS A TRANSIENT SUBJECT, the dictionary's first: unlike a sell_order id or a building entity, a convoy id is valid for only a handful of ticks. It is minted at dispatch and gone the moment the cargo lands, and ids are never reused, so a command composed against a convoy that has since arrived is refused rather than silently re-aimed at whichever convoy inherited its slot. An agent must read the live convoy list and act on it in the same tick; a convoy id carried across a long deliberation is worthless. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): REFUSED ON THE WIRE (rejected_invalid, before the seam, mutating nothing) once the world is folded - which is every campaign start. It is a firm's verb and the seam admits no nation acting as itself on it; the seat corporation it would need holds nothing after the fold. An unfolded world (a fixture) keeps the corporation actor.
- The acting corporation exists (rejected_no_corp otherwise).
- `convoy` is nonzero and names a convoy in the ACTING CORP'S OWN fleet (rejected_invalid otherwise). Another corp's convoy and a nonexistent one are deliberately indistinguishable — both answer rejected_invalid, for the same reason remove_sell_order collapses its two cases (BL-397): convoy ids are one global monotonic sequence, so a distinguishable rejection would let an id sweep map every rival's cargo in flight, precisely the intelligence the BL-068 competitor-visibility rule keeps private.
- The convoy has not already arrived (rejected_state otherwise — there is nothing left to hold).
- BL-1406: KNOWN GAP - in the app the press is still filed as the seat corporation, but the fold re-owned the convoy / unit / battle side to the nation, so the seam refuses it until the verb admits a nation acting as itself (world-side work, after BL-1407).

**Expected output.** The convoy's `held` flag flips. A held convoy is SKIPPED by advance_convoys — it stops dead on its lane rather than slowing, makes no progress, does not arrive, and costs nothing further, because the haul was paid once at dispatch. Issuing the verb again releases it and it resumes from exactly the progress it stopped at, at its original speed. This is a TOGGLE, and it is deliberately NOT a cancel: the cargo left the source pool at dispatch, so a cancel would have to invent a return leg or mint the goods back at the source. Neither exists and no verb offers one. A rejected command mutates nothing.

**Reason to select.** Stop a delivery that has stopped being the right one — the destination market's price collapsed, the stock turns out to be wanted at the source, a better destination appeared — without losing the cargo. The honest limit, and the thing to weigh before dispatching rather than after: holding does NOT bring the goods back. The stock is out of the pool either way; hold only stops it arriving somewhere you no longer want it, and buys time to decide. Release when the reason passes.

### `gameplay.declare_hostile` — No control issues it: between nations a war's hostility is written by gameplay.declare_war (the declarer's row) and gameplay.answer_war (the defender's), and the right-click attack opens the Diplomacy ledger's declaration instead. In-process callers only: the verb is not in the wire allow-list, so over the command seam (--serve COMMAND, the MCP server) it is refused (rejected_invalid) before the seam, mutating nothing.

**Press.** None in the UI. In-process (apply_corp_command): corp=<nation> verb=declare_hostile counterparty=<nation>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation the actor declares hostility toward. |

**Valid when:**
- The actor and counterparty are distinct, known nations (rejected_invalid otherwise).
- The actor is not already hostile toward the counterparty (rejected_state).
- No war stands between the pair in either direction (rejected_state): between a war's parties hostility is the war verbs' to write (BL-1459).
- No truce stands between the pair (rejected_state; BL-1428, RELATIONS.md § 7): a bare hostility may not walk around a truce. A refusal mutates nothing.

**Expected output.** The actor's directed hostility row toward the counterparty is written (world::corp_hostile_pairs); any friendship between them dissolves and pending offers either way are withdrawn, in the same mutation. It opens no war, names no goals and charges no declaration price; every hostility consumer (interception of hostile cargo, the march queue, the battle trigger) reads it.

**Reason to select.** Rarely: a bare hostility with no war and no goals. To fight for ground, declare war instead (gameplay.declare_war), which carries goals, a score and a peace.

### `gameplay.offer_friendship` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Offer friendship' press (ledger.diplomacy_offer_friendship). In-app only: Over the command seam (--serve COMMAND, the MCP server) the verb is not in the wire allow-list and is refused (rejected_invalid) before the seam, mutating nothing.

**Press.** Choose a nation in the Diplomacy ledger and press 'Offer friendship'.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation offered friendship. |

**Valid when:**
- The actor is the player nation.
- The pair are not already friends, the actor is not hostile toward the counterparty, no identical offer is pending (rejected_state otherwise).
- No war stands between the pair (the ledger disables the press: 'At war: only peace ends a war.').

**Expected output.** A PENDING offer is recorded (world::corp_friend_offers); it is not a friendship until the counterparty accepts. The row's you-chip reads 'Offer sent'; the ledger head reads 'Friendship offered to <nation>.'.

**Reason to select.** Court a nation: an accepted friendship raises Access and Trust each way (friendship_accepted) and lowers Alarm.

### `gameplay.accept_friendship` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Accept friendship' press, shown when that nation has offered (ledger.diplomacy_accept_friendship). In-app only: Over the command seam (--serve COMMAND, the MCP server) the verb is not in the wire allow-list and is refused (rejected_invalid) before the seam, mutating nothing.

**Press.** Expand the row of a nation whose them-chip reads 'Offer pending' and press 'Accept friendship'.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation whose offer is accepted. |

**Valid when:**
- The counterparty has a pending friendship offer to the actor (rejected_state otherwise).

**Expected output.** The pair are friends (world::corp_friend_pairs) and the pending offer is cleared; friendship_accepted is conduct each way. Both chips read 'Friend'.

**Reason to select.** Take a friendship offered: Access and Trust rise each way and Alarm falls.

### `gameplay.return_to_neutral` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Withdraw' press, shown while a friendship or the player's own offer stands (ledger.diplomacy_withdraw). In-app only: Over the command seam (--serve COMMAND, the MCP server) the verb is not in the wire allow-list and is refused (rejected_invalid) before the seam, mutating nothing.

**Press.** Expand the row of a nation you are friends with, or have offered friendship to, and press 'Withdraw'.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation. |

**Valid when:**
- Something stands to clear: the actor's hostility toward the counterparty, a friendship, or a pending offer either way (rejected_state otherwise).
- No war stands between the pair (rejected_state; the ledger disables the press).

**Expected output.** Clears the actor's own hostility toward the counterparty, the friendship between them and any pending offer either way, in one mutation. The ledger head reads 'Withdrawn.'.

**Reason to select.** End a friendship or take back an offer.

### `gameplay.march_unit` — The unit card's March press in the Selection element (BL-575, unit marker + march UI, landed 2026-08-23 — BL-471 was the placeholder item name; this batch folded it in). Select a unit (its own on-canvas marker, BL-575, or the repeat-click cycle), press March. Also a corp_verb, so an agent issues it against the corp-command seam (ProjectIo --serve, COMMAND opcode) without going through the card.

**Press.** Select a unit, press 'March' — this ARMS destination-picking mode (the button shows the accent-ring 'primed' state the tile card's Construct press uses; pressing March again while armed CANCELS the pick, per the standing toggle rule), then click a tile on the Planetary canvas to send the unit there. A click that misses every tile is ignored and the mode stays armed. Once the march is accepted, a unit assigned to a front is also sent gameplay.assign_front with a null tile (unassigned), as the right-click does (canvas.unit_right_click_move); a refused march leaves it on its front. Over the seam: COMMAND corp=<id> verb=21 subject=<unit id> tile=<tile id>. The command is applied through apply_corp_command, which recomputes every precondition itself — a stale destination or a unit that has since been disbanded is refused, not applied.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit to order. Must exist in world.units and be owned by the acting nation. |
| `tile` | `entity_id (tile)` | The DESTINATION TILE (Ben, 2026-10-27: "all marches go to a tile"); the march ends on it. The province grain BL-511 gave the verb is retired: `province` is ignored, and a command naming only a province names no tile and is refused. The wire range-checks the id as an entity_id; only the world's tile store decides whether it is a tile. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `subject` names a real unit (rejected_invalid otherwise).
- That unit is owned by the acting nation (rejected_not_owner otherwise).
- BREAKING OFF (Ben, 2026-11-27; MILITARY.md § Battles, "Breaking off"): a unit in a live battle may march only out of it, free - an attacking unit anywhere but onto (or through) the defended tile; a defending unit only by a path whose first step is onto ground its nation controls (rejected_state otherwise). A unit that broke off may not march onto or through that battle's tile until a march of its arrives (rejected_state).
- The unit is not refitting (rejected_state otherwise).
- A fuelled class (one its roster row gates on energy) has fuel left (rejected_state otherwise; BL-1678, Ben 2026-11-19) - an order in flight holds where it stands while the tank is empty, until fuel arrives. The player's status line names it (BL-1679, fuel on the stat grid): the March press answers 'Can't march — out of fuel. It moves again once fuel arrives.', and a right-click order adds 'out of fuel' (with a count when only some units are dry) to its line; the unit card's Fuel cell reads 0% and its hover says the tank is empty.
- `tile` is a real tile (rejected_invalid otherwise) — the null default of an omitted field included.
- The unit's type may enter the tile's domain (MILITARY.md § Domains and traversal): a land type marches on land only, no coast or lake tile, its own included; a roaded water tile counts as land, a bridge being a road (rejected_invalid otherwise).
- The tile is on the SAME BODY as the unit — intra-body path march only, BL-470's ruling 1 (rejected_invalid otherwise).
- The unit is not already on the tile — halt_unit is the stop verb (rejected_state otherwise).
- The unit is not SPENT (readiness 0) while the tile is held by a nation the actor is hostile to — a spent unit starts no fight, so that attack is refused (rejected_state). A spent unit may still march onto empty ground or onto a non-hostile stack (a block).
- The tile is reachable by a path that steps on no tile another nation's units stand on, save the destination itself (rejected_invalid otherwise).
- TERRAIN AND THE CLASSES (Ben, 2026-10-29; MILITARY.md § Terrain and the classes; BL-1455, terrain class modifiers): the unit's land class may ENTER the tile - a class row that blocks it unless roaded (light and medium armour, artillery and air defence on mountain, canyon, rift and marsh; motorised and mechanised infantry on marsh; medium armour in desert) is a wall on a tile with no road - and the path reaches it without crossing such a wall; the tile the unit stands on is never a wall to it. A march with no legal route because of the walls is refused rejected_terrain; a destination unreachable regardless stays rejected_invalid.
- A unit in the surf of a landing (BL-1531) takes one march only: onto its own water, the tile its transport stands on, while it fights - BACK ABOARD (Ben, 2026-11-27). It leaves the fight at once, free, with no order, and the day's surf pass embarks it. Any other march in the surf is refused (rejected_state).

**Expected output.** The unit's movement_order is REPLACED (not queued behind an existing one): dest is the commanded tile, path the solved route with path[0] the tile the unit stands on, next_index 1, progress 0 - unless the unit already held an order whose next hop is the new path's first, when its banked progress carries over (a re-issue toward the same next tile, as a front in push mode makes daily, does not reset the bank). The route is solved around every tile another nation's units stand on, save the destination. Movement then resolves DAY BY DAY in run_unit_march (BL-1445, MILITARY.md § Marching): the unit crosses a plains tile in its land class's authored days (foot infantry 3, motorised 1, mechanised 1, light armour 1, medium armour 1.5, towed artillery 2, air defence 1.5; a pre-modern row by its cls), terrain multiplying the days by the hop's traversal cost and a road dividing them, partial progress banked from day to day. The class's own terrain row multiplies a hop's days again by the destination tile's move multiplier (MILITARY.md § Terrain and the classes: e.g. medium armour x1.5 in forest), and motorised and mechanised infantry on mountain, canyon or rift dismount and march at foot infantry's days; the route is solved around the class's walls. MOVEMENT TAKES NO LOGISTIC POINTS and no per-hop price (Ben, 2026-10-28): an order given mid-month moves at once, with nothing but the ground to halt it. What the unit costs the network is its SUPPLY, drawn once a month at the tile it stands on (MILITARY.md § Upkeep): a unit marched past its nation's roads is granted less of its supply request and its supply factor decays toward that share. ONE NATION PER TILE: a step onto a tile another nation's units hold is never taken as a move — toward a nation the marcher has declared hostility to it is an ATTACK (the march stops on the tile it stands on and a battle opens over the defender's tile on the day the march reaches it, once every unit has moved that day; the order is spent only by the battle it opens — if the open is refused, because the stack walked off the same day or the unit was pulled into another battle first, the unit gets its order back and carries on the next day), toward any other nation the step is blocked and the march re-paths round it, clearing if no path remains. The order clears itself when the unit reaches its tile. A rejection mutates nothing at all. BREAKING OFF (Ben, 2026-11-27): a march accepted for a unit in a battle takes it out of every fight it is in at once, free, and its order carries the battle's tile as a bar (kept through a re-issue and a halt, cleared when a march arrives). A side left with no units concludes as withdrawn on the next day's pass, at no price; a defender gone forfeits the tile to the attacker's advance.

**Reason to select.** The only verb that moves a unit, and since 2026-10-27 the only way a fight starts: marching onto a tile a nation you are hostile to holds is an attack, wherever on the path you meet it. Standing next to an enemy starts nothing, and nor does sharing its province. Movement is not free of the economy: a unit beyond the reach field loses supply each tick, which weakens it in the resolver. It is also how a unit breaks off a fight, free (Ben, 2026-11-27): an attacker anywhere but the defended tile, a defender onto its own ground; withdraw_from_battle is the priced way out for a whole side.

### `gameplay.halt_unit` — The unit card's Halt press in the Selection element (BL-575, unit marker + march UI, landed 2026-08-23). Select a unit, press Halt. Also a corp_verb, so an agent issues it against the corp-command seam (ProjectIo --serve, COMMAND opcode) without going through the card.

**Press.** Select a unit, press 'Halt'. Takes effect immediately — no province pick, no confirm popup (unlike Disband). Over the seam: COMMAND corp=<id> verb=22 subject=<unit id>. No other field is read.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit whose standing movement order is to be cleared. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `subject` names a real unit (rejected_invalid otherwise).
- That unit is owned by the acting corporation (rejected_not_owner otherwise).
- That unit currently holds a live order — order.dest is not null (rejected_state otherwise). Halting an already-halted unit is a no-op and is reported as such rather than answering applied.

**Expected output.** The unit's movement_order is reset to its default: no destination, no province, no path, no banked progress. The unit stays exactly where it is, on the tile it had reached. Nothing else about the unit changes.

**Reason to select.** You gave an order you no longer want, and the alternative — waiting for arrival — costs supply every tick out of reach. Note there is no 'resume': halting discards the path, so restarting means a fresh march_unit and a fresh route solve.

### `gameplay.disband_unit` — The unit card's Disband press in the Selection element (BL-575, unit marker + march UI, landed 2026-08-23). Select a unit, press Disband, confirm in the popup. Also a corp_verb, so an agent issues it against the corp-command seam (ProjectIo --serve, COMMAND opcode) without going through the card.

**Press.** Select a unit, press 'Disband' to open a confirm popup ('No refund. This cannot be undone.'), then press 'Disband' again to erase the unit or 'Keep' to back out — the same confirm-popup shape as the building card's Dismantle press. Over the seam: COMMAND corp=<id> verb=23 subject=<unit id>. No other field is read.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit to erase. Irreversible. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): REFUSED ON THE WIRE (rejected_invalid, before the seam, mutating nothing) once the world is folded - which is every campaign start. It is a firm's verb and the seam admits no nation acting as itself on it; the seat corporation it would need holds nothing after the fold. An unfolded world (a fixture) keeps the corporation actor.
- `subject` names a real unit (rejected_invalid otherwise) — including a unit already disbanded, which is simply gone.
- That unit is owned by the acting corporation (rejected_not_owner otherwise).
- BL-1406: KNOWN GAP - in the app the press is still filed as the seat corporation, but the fold re-owned the convoy / unit / battle side to the nation, so the seam refuses it until the verb admits a nation acting as itself (world-side work, after BL-1407).

**Expected output.** The unit entity is erased from world.units outright. NO REFUND — neither the credit hire cost nor the gated resource draw comes back; manpower walks away (BL-470). Nothing else is touched.

**Reason to select.** The only way to stop paying a unit's upkeep. Since BL-454 a unit draws upkeep goods every tick and weakens when that draw goes unmet, so a force you cannot supply is a running cost with a falling return. Weigh it against the sunk hire cost, which you do not get back — and against the fact that hiring again means a completed military_base and the full gate chain a second time.

### `gameplay.withdraw_from_battle` — RETIRED (Ben, 2026-11-27): no control issues it. A battle is left by marching away, free (gameplay.march_unit; MILITARY.md § Battles, "Breaking off"). The verb keeps its wire number (24, append-only) and is refused.

**Press.** None. Over the seam: COMMAND corp=<id> verb=24 is refused (rejected_invalid).

**Valid when:**
- None admits it: every request is refused (rejected_invalid), mutating nothing.

**Expected output.** Nothing. The request is refused and the world is unchanged; a withdrawal pending in an older save is dropped on load.

**Reason to select.** Never: to leave a battle, march the unit away (gameplay.march_unit).

### `gameplay.raze_centre` — Seam-only for now (BL-616, centre promotion and decline): a corp_verb issued against the corp-command seam (ProjectIo --serve, COMMAND opcode). No UI press exists yet — the occupation surface that would host one belongs to the conquest consequence item (BL-518).

**Press.** Over the seam: COMMAND corp=<id> verb=27 subject=<centre id>. No other field is read.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The population centre to raze. Demotes to the razed tier (BL-624, razed settlement tier) — population zeroed and the razed state set, but the entity, its name, its tile and the urban ground it stamped (BL-612) all persist. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): REFUSED ON THE WIRE (rejected_invalid, before the seam, mutating nothing) once the world is folded - which is every campaign start. It is a firm's verb and the seam admits no nation acting as itself on it; the seat corporation it would need holds nothing after the fold. An unfolded world (a fixture) keeps the corporation actor.
- `subject` names a real population centre with a tile record (rejected_invalid otherwise).
- `subject` is not already razed (rejected_state — a ruin cannot be razed again).
- OCCUPATION: the acting corp owns at least one unit positioned on the centre's body (rejected_state otherwise) — the deliberate-destruction act is only reachable with military presence, per POPULATION.md § Growth, decline and razing.

**Expected output.** The centre is DEMOTED, never erased (BL-624): population 0, scale 1, razed set; entity, name, tile record and urban land-use stamp all kept — razed ground reads as historied, and the extraction it blocked stays blocked. The centre still anchors its province (a ruin can be captured, so razing never deletes a conquest handle); the live province holder is not rewritten — the conquest consequence belongs to BL-518. While razed it contributes no labour, demand, agglomeration or habitability weight; the ordinary growth pass re-settles it at a reduced gate (half the promotion window) back to scale 1 with a small seed population.

**Reason to select.** The strongest act against a settlement: passive decline only shrinks (scale floors at 1), and razing knocks it to the razed tier. An occupier razes to null the centre's economy without deleting the province's capture anchor — rare by design, because occupying is almost always worth more than ash, and the ruin re-settles cheaply if conditions return.

### `gameplay.buy_corporation` — RETIRED (BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): the buyout, the ownership class and the firms are retired; ground and what stands on it change hands only by conquest (docs/politics/NATIONS.md § Own ground). The Acquisitions ledger (rail slot 5, whose slot then left the rail, Ben 2026-10-24) and the Company lens that reached it retired with it). No surface issues it. The corp_verb slot survives only because the verb enum is append-only (stored commands and wire callers agree on its numbering).

**Press.** None. Over the command seam (--serve COMMAND, the MCP server, the live seam) the verb is REFUSED (rejected_invalid) before the seam, mutating nothing. There is no way to buy a holding; take ground by conquest. BL-1407: the seam itself refuses it too, on every path (the corporation type is deleted).

**Valid when:**
- None can be met: every wire call is rejected (rejected_invalid) and mutates nothing.

**Expected output.** rejected_invalid, always. BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): the buyout, the ownership class and the firms are retired; ground and what stands on it change hands only by conquest (docs/politics/NATIONS.md § Own ground). The Acquisitions ledger (rail slot 5) and the Company lens that reached it retired with it.

**Reason to select.** Never. There is no way to buy a holding; take ground by conquest.

### `gameplay.take_seat` — Pre-play, no screen: the seat is DRAWN AT RANDOM (STARTUP.md section The seat; Ben, 2026-12-11: 'Always random, pick screen retired'). The nation selection screen that offered every major is retired; the session rolls a draw seed at Begin (recorded in the save, save_game_version 31), the weighted, floor-shortlisted draw names a major as soon as the majors are fixed (before the settle), and the drawn nation is previewed while the settle and the texture bake run. The seat is then taken through THIS verb, so a drawn seat is the same recorded game act an agent issues. The ONE pre-play entry in this dictionary: the wizard's rounds have none (NR-804), but the seat decides which nation the player IS, so an agent must be able to take it. It is a corp_verb (29) sent AS THE NATION (corp == as_nation == the nation), and it is taken ONCE, BEFORE PLAY: the in-play agent hosts (--serve's COMMAND and the live --host-agent seam) refuse it with rejected_state, and an agent names the seat at launch with `--seat <nation-id>` (every new-campaign path, --autostart included) or reproduces a drawn one with `--draw-seed <N>`. NOTE FOR A PLANNER: the draw is weighted toward majors whose ground clears the viability floor; a major below the floor is a harder opening, never an illegal seat.

**Press.** No press: the seat is drawn. At launch, `ProjectIo --seat <nation-id>` names it (the nation's entity id, as the `[seat] major <nation> champion <nation>` log lines print it - BL-1407: the champion column repeats the nation), or `ProjectIo --draw-seed <N>` pins the draw seed so the same world deals the same seat (the `[seat] the session's draw seed is rolled: <N>` line prints the seed a session rolled).

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id` | The MAJOR nation to become (`--seat`). The nation itself is seated (BL-1407: the player IS its nation). A minor nation, or any other entity, is refused. |
| `draw_seed` | `uint32` | `--draw-seed`: the seed the weighted draw is keyed by. The same world and the same draw seed seat the same nation in the same state; the world seed alone does not fix the seat. |

**Valid when:**
- Before play: the settle is over and no seat has been taken. In play the verb is refused whole (rejected_state) by every agent host, before the seam.
- `--seat` range-checks the id against entity_id's domain before any narrowing and refuses the launch outright on a malformed, negative or out-of-range token - never truncated into some other entity. `--draw-seed` likewise refuses anything but a whole number in 0..4294967295.
- `nation` is a MAJOR of this world (`nation_component::is_major`) the ranking offers (rejected_invalid otherwise - a minor nation, or an id naming no nation). A major below the viability floor IS a legal seat.
- A refused `--seat` mutates nothing and seats nobody: a headless run fails rather than falling back to the draw; the interactive path falls back to the draw and says so in the log.
- `--spectate` on the interactive path seats nobody (chrome.spectate_cli); the autostart paths with no `--draw-seed` keep their world-seed draw after the settle, unchanged.
- BL-1899 (a seat per human; MULTIPLAYER_PRINCIPLES.md § Seats): the verb re-points the FIRST seat only. It is refused (rejected_state) when `nation` is held by another human, and refused whole once a second human is seated - a multiplayer seat arrives through the session stream's seat entry, which the host stamps when it admits a human, never through this verb.

**Expected output.** `world::player_entity` re-points onto the NATION (BL-1407), its unfinished construction is cancelled and refunded to its treasury, its opening force goes (the nation it leaves is armed), the player-scoped balance series opens at the treasury, and play opens framed on its buildings - in the live app after the "Loading textures" step if the home body's ground master has not yet landed, with the drawn nation's preview (name, territory lit on the map, origin sentence, neighbours, and treasury and GDP once the settle lands) on the loading bar and that step (STARTUP.md section The seat and section Handoff; the wait never counts as game days, and the headless --autostart and --verify paths do not wait). Nothing else moves: the same world and the same seat give the same player and the same state hash; the same world and the same draw seed give the same seat (scripts/verify/seat_pick.lua, scripts/verify/quick_start.lua). world::state_hash folds the seat, so a different seat on the same world is a different state hash. The save records the draw seed and how the seat was taken (save_game_version 31). The log prints `[seat] drawn <nation> (<name>) by draw seed <N> before the settle` when the draw is taken, then `[seat] drawn <nation-id> by draw seed <N> (take_seat, nation <nation-id>)` when it is seated; `--seat` prints `[seat] picked <nation-id> (take_seat, nation <nation-id>)`; an autostart path with no `--draw-seed` prints `[seat] drawn <id> - no player to ask (autostart)`.

**Reason to select.** An agent takes the seat at launch to play a chosen nation (`--seat`), or to replay the seat a human session was dealt (`--draw-seed`). A human is dealt a seat; there is nothing to select.

### `gameplay.queue_research` — The research panel's ring: SHIFT + left click on a node (Ben, 2026-10-10; there is no Plan mode - a plain click or a hover only inspects). A corp_verb (33, `queue_research`), so an agent issues it through the same seam.

**Press.** Hold Shift and left-click a node on the ring. Holding Shift over a node first rings what the click would queue; the hover card says the count and RP, or why it is refused.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32` | The node: its INDEX in io::dg::nodes - store order of docs/economy/tech/digitisation_tree.json, generated into src/world/digitisation_tree_data.hpp, where each row carries its index. 0..159. The MCP server refuses anything else before the wire; the seam range-checks it again (rejected_invalid). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `corp` is the SEAT (world::player_entity): the player reaches its nation's queue as the nation's operating champion. Any other corporation is refused (rejected_state) - a rival does not plan its nation's research.
- The seat has a home nation (rejected_state otherwise).
- The node is not already held (rejected_state) and not already queued (a shift-click on a queued node is the unqueue toggle, gameplay.unqueue_research, not this verb).
- Neither the node nor every route to it crosses a pick-one pair whose other side is held or queued (rejected_state; the panel says which pair). A refusal queues nothing.

**Expected output.** The nation's queue gains the node with its unheld requirements AHEAD of it - every requirement group, the cheapest member where a group offers a choice (RESEARCH.md § The research queue). RP flow to the head each month; a quest whose deed is unmet is passed over, not blocking. The panel lists each entry's arrival month at the nation's current RP rate.

**Reason to select.** Plan a route to a technology far out: one press queues the whole path, and the arrival column says when each step lands.

### `gameplay.unqueue_research` — The research panel: SHIFT + left click on a QUEUED node (the toggle rule, NR-1033), or the 'Remove last' button under the queue. A corp_verb (34, `unqueue_research`).

**Press.** Hold Shift and left-click a queued node on the ring (it carries a white ring and its queue position); or click 'Remove last' under the queue.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32` | The queued node to take off: its INDEX in io::dg::nodes (0..159, as queue_research). The sentinel 4294967295 (`unqueue_last`; -1 at the MCP server, which is also its default) means the LAST entry instead - what 'Remove last' sends. Any other value outside the tree is rejected_invalid. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `corp` is the SEAT (world::player_entity): the player reaches its nation's queue as the nation's operating champion. Any other corporation is refused (rejected_state) - a rival does not plan its nation's research.
- The seat has a home nation (rejected_state otherwise).
- The named node is queued, or (for the last-entry sentinel) the queue is not empty (rejected_state otherwise; nothing touched).

**Expected output.** The node comes off the nation's research queue together with every LATER entry that needs it - an entry with a requirement group that loses its only queued-or-held member (so a press on Field Practice II also takes off Seismic Survey behind it, and keeps Field Practice I ahead of it). The rest of the queue keeps its order. RP in hand stay: the pool is the head's progress, so nothing researched is stranded. With the last-entry sentinel, only the last entry comes off. BL-1613: the last-entry sentinel drops the last entry of the ONE queue - the Early Space tail's last when it has one (gameplay.unqueue_space_research), else the Digitisation queue's.

**Reason to select.** Undo part of the plan: the toggle on the node you queued takes its dependents with it, so the queue never holds an entry that can no longer open.

### `gameplay.clear_research` — The research panel's column: the 'Clear' button under the queue (always shown while the seat's nation exists). A corp_verb (35, `clear_research`).

**Press.** Click 'Clear' under the queue.

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `corp` is the SEAT (world::player_entity): the player reaches its nation's queue as the nation's operating champion. Any other corporation is refused (rejected_state) - a rival does not plan its nation's research.
- The seat has a home nation (rejected_state otherwise).
- The queue - Digitisation entries or the Early Space tail - is not empty (rejected_state; the button is disabled).

**Expected output.** The nation's research queue is emptied - the Early Space tail with it (BL-1613: one queue). RP in hand stay and keep accruing; with nothing queued the research line spends nothing.

**Reason to select.** Start the plan over.

### `gameplay.set_unit_obsolete` — The Military ledger's Design tab (nav rail slot 7), 'Unit types': one checkbox per modern unit type. Also a corp_verb (corp_verb::set_unit_obsolete, 39) on the command seam.

**Press.** Open the Military ledger, Design tab. Tick a unit type to mark it obsolete, untick to mark it live. The press queues the command, applied through apply_corp_command at the frame's end.

| Arg | Type | Meaning |
|---|---|---|
| `unit_type` | `uint16 (index into unit_roster_table())` | The roster row to mark. |
| `order` | `uint32 (0 or 1)` | 1 marks the row obsolete, 0 marks it live. |

**Valid when:**
- The actor is the seat (the player's nation); any other nation is rejected_not_owner. An AI nation's scorer reads the flags and their defaults and never sets them.
- `unit_type` indexes a modern row of unit_roster_table() - a pre-modern type is no campaign type (Ben, 2026-12-19) - and `order` is 0 or 1 (rejected_invalid otherwise).
- The row does not already read that way (rejected_state otherwise — a repeated press changes nothing).

**Expected output.** The nation's obsolete state for that row flips (nation_component::roster_obsolete_flips holds the rows that differ from the default; every type starts live). Recruit and the base tile card hide obsolete rows; units already raised are untouched. Saved (world_save_version 60).

**Reason to select.** Keep Recruit to the types you raise. Mark a type obsolete once a better one replaces it.

### `gameplay.refit_unit` — The unit card's Refit press in the Selection element (the fifth action slot), for the player's own unit: a menu of the newer types it can refit to - led, when the unit's recorded design differs from its class's live design, by its own type marked '(live design)', a design refit. Also a corp_verb (corp_verb::refit_unit, 40) on the command seam.

**Press.** Select your unit, press Refit, and pick a type from the menu (each row shows its credit price, '+ kit' when a type refit also buys the target row's gated goods, then '+ <qty> <good>' for each good the changed design slots buy, and its days; a disabled row says why; the '(live design)' row stays first even when its row is obsolete). The press queues the command, applied through apply_corp_command at the frame's end. Over the seam: COMMAND corp=<nation> verb=40 subject=<unit id> unit_type=<roster row>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit to refit: one of the actor's own. |
| `unit_type` | `uint16 (index into unit_roster_table())` | The newer roster row to refit it to. |

**Valid when:**
- The unit exists (rejected_invalid otherwise) and is the actor's own (rejected_not_owner otherwise).
- `unit_type` is a newer model of the unit's land class - the same `land_class_for`, a later band or the same band with a higher power_mod - that the actor fields now (`available_rows`); rejected_invalid otherwise. An obsolete row is allowed.
- The unit is not in a battle and not already refitting (rejected_state otherwise).
- The unit stands on its own nation's ground (rejected_placement otherwise).
- The actor can pay: the hire price difference (hire_cost_per_power x the power_mod difference, floored at 0) from its uncommitted treasury, and the goods off the shelves of its markets - the target row's gated goods (none for a design refit) plus the kit goods of each slot the live design changes - checked by quantity AND by price: the credits plus the goods at their highest posted price must fit the uncommitted treasury, all before any is taken (rejected_funds otherwise; BL-1447).
- Rival nations' scorers never issue it: no AI grant covers a refit.

**Expected output.** Paid at once (credits and goods; no refund). The unit records the target and the target's muster days (90, 135 or 180 by class) and keeps its old type, fighting as it, until each economy tick has taken a month's days off; then its type becomes the target, keeping its men, establishment, readiness and morale. A standing march order is cleared, and march_unit refuses it (rejected_state) while it refits. Saved (world_save_version 61). A unit whose recorded design differs from its class's live design may also refit to its OWN row (a design refit, no credits, no row goods); every refit brings the unit to the live design and buys the kit goods of each slot that changes (BL-1434).

**Reason to select.** Upgrade the force you have instead of disbanding and re-hiring: the unit keeps its men and condition, and pays only the difference in price. Refit out of contact and at home, and weigh the days it cannot march.

### `gameplay.assign_front` — Assign to front on the unit card (and the stack panel for a stack) in the Selection element, for the player's own unit: the fronts of its nation, each named by its neighbour and span. Also a corp_verb (corp_verb::assign_front, 41) on the command seam.

**Press.** Select your unit, press Assign to front, and pick a front (or Unassign). The press queues the command, applied through apply_corp_command at the frame's end. Over the seam: COMMAND corp=<nation> verb=41 subject=<unit id> tile=<a tile of the front's span, normally its key; 0 unassigns>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit to assign: one of the actor's own. |
| `tile` | `entity_id (tile)` | Names the front: its key, or any tile of its span (the front keyed by the tile wins where a tile is in two spans). null_entity (0) unassigns. |

**Valid when:**
- The unit exists (rejected_invalid otherwise) and is the actor's own (rejected_not_owner otherwise).
- A non-null `tile` lies in one of the actor's own fronts (rejected_invalid otherwise).
- That front lies on the body the unit stands on: a land unit never marches between bodies (rejected_invalid otherwise; MILITARY.md § Space, 'A war spans every body').
- The assignment changes something: not the same front again, not unassigning an unassigned unit (rejected_state otherwise).
- No terrain precondition: a unit is assigned whatever the ground of the span. Its slots then skip ground its land class cannot enter (see the output; BL-1455, terrain class modifiers).

**Expected output.** The unit stores the front's key (unit_component::front). From the next day the front moves it (fronts issue their orders daily, BL-1445): onto an evenly spaced slot TILE along the span under hold (it is on its slot when it stands on it), or under push onto the neighbour's weakest adjacent land tile (an empty tile weakest, then nearest its slot, ties to the lower tile id — marching onto a held tile is an attack), each move a legal march_unit. A front's span holds land tiles only, bridges excepted (Ben, 2026-11-09), so no water tile is ever a slot and a border that runs only along water carries no front. TERRAIN AND THE CLASSES (Ben, 2026-10-29; MILITARY.md § Terrain and the classes; BL-1455, terrain class modifiers): a front routes as a march does - a slot or target the unit's land class cannot enter (blocked unless roaded, no road) is never chosen. A walled slot gives way to the nearest unwalled span tile by slot index (ties to the lower index); a unit with no unwalled slot on the span holds where it stands, halted once and not re-ordered daily; under push a walled target, or one every route to which crosses the class's walls (rejected_terrain), gives way to the next in the push's order, and with none left the unit holds its slot. The assignment itself is never refused for the ground. A manual march on an assigned unit is overridden; unassign to march by hand. The assignment follows the front as the border moves and drops when the front is gone. Saved (world_save_version 62). Rival nations' scorers issue it for their own units (AI_OPPONENT.md § 11, 'Rival nations use fronts').

**Reason to select.** Hold a border without placing every unit by hand: the front spreads its units along the span and refills gaps as units die or fall back.

### `gameplay.defend_province` — Defend province: a cell of the unit card's action grid (the shield glyph) and the Defend press on the unit group's bar, in the Selection element, for the player's own units. Also a corp_verb (corp_verb::defend_province, 54) on the command seam.

**Press.** Select your unit and press the Defend province cell (or a group's Defend press); each unit defends the province it stands in, and pressing it again while they all do clears the order. Over the seam: COMMAND corp=<nation> verb=54 subject=<unit id> province=<province id>; an omitted province clears the order.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit: one of the actor's own. |
| `province` | `uint32 (province id)` | The province to defend. no_province (the omitted default) clears the order. |

**Valid when:**
- The unit exists (rejected_invalid otherwise) and is the actor's own (rejected_not_owner otherwise).
- The order changes something: not the same province again, not clearing a unit with no order (rejected_state otherwise).
- The unit is a land class (rejected_invalid otherwise).
- The province exists and holds land the actor owns: the tile the unit stands on, or one a march reaches (rejected_invalid otherwise).

**Expected output.** The unit stores the province and its post, and leaves any front. From the next day it reacts inside the province: it marches to the nearest stack there of a nation its own nation is hostile to, and otherwise returns to its post. It does not pursue out of the province. A hand march clears the order, and so does assigning the unit to a front. A major's units in its capital province open on this order at the handoff.

**Reason to select.** Cover ground a front does not, such as a landing from the sea, without watching it: the unit stays home until something hostile stands in the province.

### `gameplay.set_front_order` — The front card's Hold and Push presses in the Selection element, after clicking one of the player's fronts on the canvas. Also a corp_verb (corp_verb::set_front_order, 42) on the command seam.

**Press.** Click a front's line on the canvas and press Hold or Push on its card. Over the seam: COMMAND corp=<nation> verb=42 tile=<the front's key, or any tile of its span> order=<0 hold, 1 push>.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id (tile)` | Names the front: its key, or any tile of its span. |
| `order` | `uint32 (0 or 1)` | 0 hold, 1 push. |

**Valid when:**
- `tile` lies in one of the actor's own fronts and `order` is 0 or 1 (rejected_invalid otherwise).
- Push only toward a neighbour the actor has declared hostility to, one direction (is_hostile(actor, neighbour)); rejected_state otherwise.
- The order changes (rejected_state otherwise).
- No terrain precondition: the order is stored whatever the ground. The front's units then read their land class's walls when they move (MILITARY.md § Terrain and the classes; BL-1455, terrain class modifiers): a push target the class cannot enter, or cannot reach without crossing ground it cannot enter, is skipped for the next in the push's order.

**Expected output.** Push is stored in world::front_orders under the front's key; hold erases the entry, since hold is the default and never stored. Under push each of the front's units marches onto the neighbour's land tile with a hex side onto the span whose standing stack is weakest (the summed unit_strength of the units on it, an empty tile weakest of all), nearest its own slot, ties to the lower tile id; marching onto a held tile is an attack. A target its units would not be fed on (the nation's cover there below break-even, MILITARY.md § Fronts) is skipped: the decision is each unit's, so a unit with no fed ground ahead holds its slot while the rest of the front pushes, and the front is never marked halted; a unit's own march_unit is not bound by it. A unit that marches past the front occupies the ground it enters, and the ground passes to its nation for the war, buildings and all; at peace every tile not ceded goes home to its rightful owner (MILITARY.md § Occupation, Ben 2026-11-28). If the hostility ends, the stored push acts as hold. Saved (world_save_version 62). Rival nations' scorers issue it for their own fronts.

**Reason to select.** Push where your assigned force clearly outweighs the weakest tile across the border; hold everywhere else.

### `gameplay.set_unit_design` — The unit designer, a full-canvas takeover opened from a land class row in the Military ledger's Design tab (ledger.military_open_designer) or from the type name on the player's unit card (ledger.selection_unit_type_designer): per land class, one choice of kit per slot. Also a corp_verb (corp_verb::set_unit_design, 43) on the command seam.

**Press.** Open the designer for a class, press a slot's box, draft an item from its list (canvas.designer_slot_pick), then Save (canvas.designer_save) - one command per changed slot; locked kit is shown but cannot be chosen. Over the seam: COMMAND corp=<nation> verb=43 order=<land class> recipe=<slot> unit_type=<kit catalogue id>.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32 (a land_class: 0 infantry, 1 motorised, 2 mechanised, 3 armour, 4 light armour, 5 artillery, 6 air defence)` | The class whose live design changes. |
| `recipe` | `uint16 (0-based slot index, < kit_slot_count(class))` | The slot: infantry Weapon/Armour; motorised and mechanised Weapon/Armour/Vehicle; light armour Armament/Armour/Wheels; armour Armament/Armour/Tracks; artillery Gun/Munitions/Tow; air defence Launcher/Fire control/Vehicle. |
| `unit_type` | `uint16 (index into kit_catalogue(), unit_designs.hpp)` | The kit item to fit. A slot's base item puts it back to its base kit. |

**Valid when:**
- The actor is the seat (the player's nation); any other nation is rejected_not_owner. No grant lets a rival design, so rival nations keep base kit and their scorers never issue it.
- The class has slots, the slot is one of them, and the item is a catalogue item that fits that (class, slot) (rejected_invalid otherwise).
- The item is researched: base kit always is; a later item when the nation holds its research node (rejected_tech_locked otherwise). The kit nodes are not yet in the age tree, so every later item is locked.
- The slot does not already hold the item (rejected_state otherwise — a repeated press changes nothing).

**Expected output.** The nation's live design for that class fits the item (nation_component::unit_design_kit holds the non-base items; base kit is stored as nothing). New hires of the class are raised to it and buy its kit goods; units already raised keep the design they recorded until refitted to it (gameplay.refit_unit to their own row). A design's stats are its class's plus its kit's. Saved (world_save_version 64).

**Reason to select.** Fit the best researched kit in each slot of the classes you raise, weighing its goods against what your shelves hold: a design whose kit cannot be bought cannot be hired.

### `gameplay.hire_wing` — The Military ledger's air rows (nav rail slot 7, Recruit tab, Air theatre tab; ledger.military_air_raise). Also a corp_verb (corp_verb::hire_wing, 44) on the command seam, which rival nations' scorers issue too.

**Press.** UI: open the Military ledger on Recruit, press the Air theatre tab, choose an airbase in its 'Raise at' picker, and click 'Raise' on an air row. Over the seam: COMMAND corp=<nation> nation=<nation> verb=44 tile=<the airbase's tile> unit_type=<air roster row: 0 Interceptor Wing (fighter), 1 Strike Wing (multirole), 2 Strategic Bomber Wing, 3 Attack Helicopter Wing, 4 Strike Drone Wing, 5 Airborne Early Warning Wing (recon)>.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id (tile)` | The tile of one of the actor's own completed airbases (building_type::airbase, 12). |
| `unit_type` | `uint16 air roster row` | Which air class to raise (air_roster_table, src/world/air_combat.hpp). |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- unit_type names an air row (rejected_invalid otherwise) the nation's shelves can field now — the land rows' binary gate: steel-or-ore and fuel on the shelves of the markets its buildings sit in (rejected_invalid otherwise).
- tile is a tile (rejected_invalid) carrying the actor's OWN completed, not decommissioned airbase (rejected_placement otherwise). A military base hosts no wings.
- BL-1463 (MILITARY.md § Recruits, Ben 2026-10-30): the nation's AIR recruit pool holds the class's crew - fighter 20, multirole 24, bomber 40, helicopter 12, drone 6, recon 30 (economy.military.air.classes.*.crew) - or the hire is refused rejected_no_recruits before any money moves, mutating nothing. hire_wing_check (air_combat.hpp, now taking the registry) makes this check, so the ledger's Raise is disabled with 'Needs 20 recruits; the pool holds 8.' and rival scorers skip the row. Air recruits are made by the nation's airbases, 20 a quarter each (granted month by month), from each airbase's province, into one air pool capped at fifteen quarters of output.
- The treasury's uncommitted part covers the class's hire credits, and the shelves hold the class's hire goods plus its live air design's kit goods (rejected_funds otherwise). Both legs are checked before either is taken; a refusal mutates nothing.

**Expected output.** A wing is created in world::wings (never world::units) at that airbase, owned by the nation, on its class's live air design, with the class's muster days to run before it flies (fighter 135, multirole 135, bomber 180, helicopter 90, drone 90, recon 135); its id is returned as `building=`. The credits and goods are paid now, and the crew is taken from the air recruit pool (BL-1463). A wing records its airbase and is disbanded when the airbase goes. A wing below full HP refills each month from the air pool (Ben, 2026-10-31): one recruit restores one crew's share of its HP, at 1 Logistic Point a recruit paid at its airbase's road, in whole recruits, none past 8 tiles off it. Saved (world_save_version 65). Rival nations' scorers issue it for their own airbases (AI_OPPONENT.md § 11, 'Rival nations fly air wings').

**Reason to select.** Raise air power: fighters to hold the air over a front, strike wings and helicopters to hit enemy units, bombers to wear down an enemy's industry, drones and early-warning aircraft to spot.

### `gameplay.assign_air_mission` — The wing card on the Selection band (ledger.selection_wing_mission, ledger.selection_wing_remove_province) and a right-click on a province of the Planetary canvas with the wing selected (canvas.wing_assign_province). Also a corp_verb (corp_verb::assign_air_mission, 45) on the command seam.

**Press.** UI: select a wing (canvas.wing_select or ledger.military_select_wing), set its mission on its card, then right-click provinces on the Planetary canvas; the card's 'x' beside a province removes it. Each press sends the WHOLE list. Over the seam: COMMAND corp=<nation> nation=<nation> verb=45 subject=<wing id> order=<0 none, 1 superiority, 2 tactical, 3 strategic, 4 recon> provinces=<id>,<id>,... (1 to 8 province ids; omitted for none).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (wing)` | One of the actor's own wings. |
| `order` | `uint32 air_mission` | The mission: 0 none (ground it), 1 air superiority, 2 tactical bombing, 3 strategic bombing, 4 recon. A class flies only its own missions: fighter superiority; multirole tactical and superiority (its air attack counts at 60 %); bomber strategic; helicopter tactical; drone tactical and recon; recon recon. |
| `provinces` | `up to 8 province ids (corp_command::air_provinces; on the wire a comma list)` | The provinces it flies over, in any order; it divides each day evenly across them. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The wing exists (rejected_invalid) and is the actor's own (rejected_not_owner).
- The mission is one of the five (rejected_invalid) and one the wing's class flies (rejected_invalid).
- none names no province; every other mission names 1 to 8 distinct, real provinces (rejected_invalid otherwise). On the wire, a malformed provinces list (more than 8, a non-number, a negative or no_province value) refuses the whole command before the seam.
- Each province is IN RANGE: the straight-line hex distance from the wing's airbase tile to the province's nearest tile is within the class's range plus its kit (fighter 15, multirole 12, bomber 40, helicopter 6, drone 10, recon 20 tiles) (rejected_placement otherwise).
- A STRATEGIC mission only over provinces held by a nation the actor has declared hostile toward (rejected_state otherwise). A TACTICAL mission may fly over any province in range - the actor's own, a third nation's, the sea - because it hits only units of nations the actor is hostile to.
- The assignment changes something (rejected_state otherwise). A refusal mutates nothing.

**Expected output.** The wing stores the mission and the sorted provinces (air_wing::mission, ::provinces). Each day it is raised and its airbase stands complete it flies: superiority adds its air attack to its nation's superiority over each province (world::air_superiority) and shoots hostile wings there; tactical hits enemy units in the province, units in battle first, by the land soft/hard arithmetic with no terrain divisor; strategic lowers the condition of an enemy building there whose throughput the condition scales - producers, ports, hubs, stations, marketplaces, Universities, research institutes, bunkers (whose condition scales the cover they give) and missile silos (which fire only above half condition), never military bases or airbases (condition repairs by drawing goods); recon raises its side's bombing hits there (up to +50 %) and spots. The side lacking superiority in a province bombs less there, marches slower through it and has its units revealed to the holder (world::air_revealed). Ground air defence shoots every hostile mission flown over its province. Saved (world_save_version 65).

**Reason to select.** Put a raised wing to work: contest the air over a front, strike the enemy's units or industry, or spot for your own.

### `gameplay.set_air_design` — The designer opened on an air class (ledger.military_open_air_designer; canvas.air_designer_slot_pick). Also a corp_verb (corp_verb::set_air_design, 46) on the command seam.

**Press.** UI: Military ledger > Design > Air > an air class row; in the designer press a slot box (Airframe, Armament, Avionics) and a live row of its list. Over the seam: COMMAND corp=<nation> nation=<nation> verb=46 order=<air class 0..5> recipe=<slot: 0 airframe, 1 armament, 2 avionics> unit_type=<air kit catalogue id>.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32 air_class` | 0 fighter, 1 multirole, 2 bomber, 3 helicopter, 4 drone, 5 recon. |
| `recipe` | `uint16 slot` | The slot: 0 airframe, 1 armament, 2 avionics. |
| `unit_type` | `uint16 air kit id` | An air_kit_catalogue() id (src/world/unit_designs.hpp) that fits that class and slot; the slot's base item puts it back to base kit. |

**Valid when:**
- The actor is the seat's nation (rejected_not_owner otherwise): no grant lets a rival design, so rivals fly base kit.
- The class, slot and item exist and the item fits that class and slot (rejected_invalid otherwise).
- The item is researched (rejected_tech_locked otherwise); base kit always is. The air kit's research nodes are not in the age tree yet, so every later item reads locked.
- The slot does not already hold it (rejected_state otherwise). A refusal mutates nothing.

**Expected output.** The class's live air design holds the item (nation_component::air_design_kit). The next wing hired of that class records the design and buys its kit goods; wings already flying keep the design they were raised to. Saved (world_save_version 65).

**Reason to select.** Field better aircraft as research opens new airframes, weapons and avionics.

### `gameplay.declare_war` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md): the declaration's 'Declare' press (ledger.diplomacy_declare), opened by the row's 'Declare war' (ledger.diplomacy_declare_open) or by a right-click attack on a nation the player is not hostile to (canvas.unit_right_click_attack), with the goals picked on the canvas (canvas.diplomacy_goal_pick). Also a corp_verb (corp_verb::declare_war, 47) on the command seam.

**Press.** UI: open the declaration, click 1 to 3 of the target's provinces on the canvas, press 'Declare'. Over the seam: COMMAND corp=<nation> nation=<nation> verb=47 counterparty=<nation> provinces=<id>[,<id>[,<id>]].

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The defender. |
| `provinces` | `1 to 3 province ids (corp_command::air_provinces; on the wire a comma list)` | The war goals: any of the defender's provinces, its capital included (Ben, 2026-10-30, NR-1101), any order. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The counterparty is another nation (rejected_invalid).
- 1 to 3 distinct goals, each a land province the defender owns (rejected_invalid). On the wire a malformed list (a gap, a 0, a fourth id) refuses the whole command before the seam.
- No war stands between the pair in either direction, and no truce (rejected_state). A refusal mutates nothing.
- Its price is previewable first (war.hpp declaration_price): which justifications hold and every nation's Trust delta.

**Expected output.** BOTH hostility rows are written, the actor's toward the defender and the defender's toward the actor (Ben, 2026-11-09: a declaration of war makes both sides hostile, so the defender may push, intercept and fight from the first day; any friendship between them dissolves, pending offers withdrawn), and a war record opens (world::wars): goals, the opening tick and day, unanswered. The declaration is CONDUCT: hostility_declared on the defender's row toward the declarer, and war_declared on every other nation's — doubled for a nation bordering either party, +50% per goal past the first, halved when any justification holds (grievance: the declarer's Trust toward the defender is adverse; embargo: the defender embargoes the declarer; lost ground: a goal the declarer ceded to the defender at an earlier peace; a friend attacked: the defender declared war on the declarer's friend). Saved (world_save_version 69).

**Reason to select.** Go to war for named ground: the goals are what the war score counts and what a peace can cede.

### `gameplay.answer_war` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md): the Wars tab's 'Answer' press on a war declared on the player (ledger.diplomacy_answer), or a right-click attack on the declarer, which opens the same goal picker. Also a corp_verb (corp_verb::answer_war, 48) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=48 counterparty=<declarer> provinces=<id>[,<id>[,<id>]].

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The declarer of the war on the actor. |
| `provinces` | `1 to 3 province ids` | The defender's goals: any of the declarer's provinces. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- 1 to 3 distinct goals, each a land province the declarer owns (rejected_invalid).
- A war the counterparty declared on the actor stands, and the actor has not answered it (rejected_state). A refusal mutates nothing.

**Expected output.** Free: no sentiment moves. The war records the defender's goals and that it answered. Its hostility row toward the declarer already stands (the declaration wrote both, Ben 2026-11-09), so answering adds goals, not the right to fight.

**Reason to select.** Name ground of your own once war is declared on you: an unanswered defender can fight and win its ground back, but takes none at a peace.

### `gameplay.offer_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is party to (ledger.diplomacy_offer_peace). A corp_verb (corp_verb::offer_peace, 49) on the command seam. A separate peace, the player a joiner or a leader answering one: ledger.diplomacy_separate_peace.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=49 counterparty=<nation> order=<0|1|2> [provinces=<id>,...].

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The other party to the war. |
| `order` | `uint32 terms` | 0 white peace (nothing changes hands; no provinces); 1 a cession of `provinces` to the actor; 2 a cession of `provinces` to the counterparty. |
| `provinces` | `up to 3 province ids (corp_command::air_provinces; on the wire a comma list)` | A cession's provinces: goals of the gaining side's that it holds (province_holder) and the losing side owns. Omitted for white peace. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- White peace names no province; a cession names 1 to 3 distinct provinces, a contiguous list (rejected_invalid otherwise, the whole command, before anything is read).
- A cession's provinces are each a goal of the GAINING side, held by it now (world::province_holder) and owned by the losing side (rejected_state otherwise).
- A cession may take every province the loser owns, its last included (Ben, 2026-11-09, overturning NR-1102): the loser's nation then ends (NATIONS.md § Elimination).
- A war stands between the pair and carries no pending offer (one per war) (rejected_state).
- The actor's last offer in this war was not refused within the last 4 economy ticks (k_war_offer_cooldown_ticks; Ben, 2026-11-03, NR-1120) (rejected_state). A refusal mutates nothing.
- BL-1706 (RELATIONS.md § Joining a war): between the war's two LEADERS this is the war's peace; between a JOINER and the other side's leader it is a SEPARATE peace (world::separate_peace_offers, one per joiner): white, or a cession of 1 to 3 goals the gainer itself named on the other's ground, held by the gainer's side. Between any other pair across, rejected_state. A leaders' cession may name any goal its side named (the leader's or a joiner's), held by any member of its side, on the ground of any member across.

**Expected output.** The offer is filed (world::peace_offers, keyed by the war); a pending offer is not a peace. The counterparty accepts (gameplay.accept_peace) or refuses (gameplay.refuse_peace). Saved (world_save_version 69).

**Reason to select.** End a war on terms: white peace to stop the bleeding, or a cession of goals you hold.

### `gameplay.accept_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is party to (ledger.diplomacy_accept_peace). A corp_verb (corp_verb::accept_peace, 50) on the command seam. A separate peace, the player a joiner or a leader answering one: ledger.diplomacy_separate_peace.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=50 counterparty=<offerer>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation whose pending offer the actor accepts. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The counterparty has a pending offer on its war with the actor (rejected_state).
- Its terms still hold now — every ceded province still held by the gainer and owned by the loser (rejected_state, the offer kept). A refusal mutates nothing.

**Expected output.** The peace concludes: both hostility rows clear, the war record closes into world::war_history, any pending offer is erased, and a truce of 16 ticks (four years) bars either party declaring on the other. peace_concluded warms each party's row toward the other; a cession emits province_ceded on the loser's row toward the winner (magnitude = provinces ceded), records each province in world::province_cessions (a later LOST GROUND justification for the loser) and sets its holder to the gainer — the territorial move (tile_to_nation follows) is BL-1460's. A white peace hands every occupied goal's holder back to its owner. The loser's residual exhaustion carries out of the war and decays at peace. A cession that leaves the loser owning no land province ENDS its nation (war.hpp eliminate_nation; NATIONS.md § Elimination): its remaining ground (coastal water) passes to the gainer, its other wars close as white peace with no truce, its offers, hostility, friendship, embargo, sentiment rows and laws are removed, its units, wings, musters, convoys and trades end, a positive treasury passes to the gainer (a debt is written off), it is flagged ended (saved, world_save_version 83) and one history entry is written; an ended nation is refused as an actor by every verb (rejected_no_corp) and as a counterparty. Saved (world_save_version 69). BL-1706: the leaders' peace ends the war for EVERY member: each ceded goal passes to the member of the winning side that NAMED it; every pair that stood across is truced and its hostility cleared (unless another open war keeps the pair across); pending join requests lapse. A separate peace takes the joiner alone out: truced with every member across, its hostility cleared, the goals named on its ground dropped from the war.

**Reason to select.** Take the terms on the table.

### `gameplay.refuse_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is party to (ledger.diplomacy_refuse_peace). A corp_verb (corp_verb::refuse_peace, 51) on the command seam. A separate peace, the player a joiner or a leader answering one: ledger.diplomacy_separate_peace.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=51 counterparty=<offerer>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation whose pending offer the actor refuses. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The counterparty has a pending offer on its war with the actor (rejected_state). A refusal mutates nothing.

**Expected output.** The offer is erased and the refusal tick recorded (world::peace_refusals, keyed (offerer, receiver); saved, world_save_version 75); the war goes on. The refusing side may offer at once; the refused offerer may not offer again in this war for 4 economy ticks (NR-1120). BL-1706: a separate peace offer (joiner and the other side's leader) is refused the same way.

**Reason to select.** The terms are not good enough.

### `gameplay.impose_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is party to (ledger.diplomacy_impose_peace). A corp_verb (corp_verb::impose_peace, 52) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=52 counterparty=<nation> order=<0|1|2> [provinces=<id>,...].

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The other party to the war. |
| `order` | `uint32 terms` | 0 white peace (nothing changes hands; no provinces); 1 a cession of `provinces` to the actor; 2 a cession of `provinces` to the counterparty. |
| `provinces` | `up to 3 province ids (corp_command::air_provinces; on the wire a comma list)` | A cession's provinces: goals of the gaining side's that it holds (province_holder) and the losing side owns. Omitted for white peace. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- White peace names no province; a cession names 1 to 3 distinct provinces, a contiguous list (rejected_invalid otherwise, the whole command, before anything is read).
- A cession's provinces are each a goal of the GAINING side, held by it now (world::province_holder) and owned by the losing side (rejected_state otherwise).
- A cession may take every province the loser owns, its last included (Ben, 2026-11-09, overturning NR-1102): the loser's nation then ends (NATIONS.md § Elimination).
- A war stands between the pair and its score stands at 100 in the actor's favour (+100 for the declarer, -100 for the defender; war.hpp war_score) (rejected_state). A refusal mutates nothing.
- BL-1706: the war's two leaders only; a joiner may not impose (rejected_state).

**Expected output.** As gameplay.accept_peace, without the other side's acceptance; any pending offer is erased.

**Reason to select.** The war is won outright: dictate the terms.

### `gameplay.request_join_war` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is not in: 'Ask to join' (ledger.diplomacy_ask_to_join). A corp_verb (corp_verb::request_join_war, 66) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=66 counterparty=<leader of the side joined> subject=<leader of the other side> provinces=<id>[,<id>[,<id>]].

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The leader (declarer or defender) of the side the actor asks to join. |
| `subject` | `entity_id (nation)` | The leader of the other side. The two leaders name the war. |
| `provinces` | `1 to 3 province ids (corp_command::air_provinces; on the wire a comma list)` | The joiner's goals: land provinces owned by members of the other side (any member, leader or joiner), any order. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- 1 to 3 distinct goals, each a land province a member of the other side owns (rejected_invalid). On the wire a malformed list refuses the whole command before the seam.
- The two named nations lead an open war (rejected_state).
- The actor is not a member of that war, is at war with no member of it on either side, and no truce stands between it and any member across (rejected_state).
- No goal is one its side already named, no request of the actor's on that war is pending, and its last request there was not refused within 12 economy ticks (k_war_offer_cooldown_ticks) (rejected_state). A refusal mutates nothing.

**Expected output.** The request is filed (world::join_requests, keyed (war, asker)); a pending request is not membership. The side's leader accepts (gameplay.accept_join) or refuses (gameplay.refuse_join). A request lapses when the war closes or the asker can no longer join (checked each tick). Its price is previewable (war.hpp join_price). Saved (world_save_version 97).

**Reason to select.** Fight a nation already at war by joining the side against it, rather than declaring a smaller war of your own (RELATIONS.md § Joining a war).

### `gameplay.accept_join` — Diplomacy ledger, Wars tab, 'Accept' under a request to join the side the player leads (ledger.diplomacy_join_request). A corp_verb (corp_verb::accept_join, 67) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=67 counterparty=<asker>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation whose pending request to join the actor's side is accepted. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The actor leads the side the counterparty asked to join, and the request is pending (the first in war order, if several) (rejected_state).
- The request still holds now, by every check gameplay.request_join_war makes (rejected_state, the request kept; the tick's sweep lapses it). A refusal mutates nothing.

**Expected output.** The joiner is written into the war (war_record::joiners, in join order): both hostility rows between it and every member across (friendships and offers between them dissolve). The join is CONDUCT, exactly war.hpp join_price: hostility_declared on each member across toward the joiner, and war_declared on every other nation, as a declaration on the opposing leader is priced (doubled bordering the joiner or that leader, +50% per goal past the first, halved when a justification holds; joining the defender's side as its friend holds 'a friend attacked'). The joiner is then at war with every member across (at_war), scores for its side (war_score: occupation and battles per side) and tires as a party (its own exhaustion). Saved (world_save_version 97).

**Reason to select.** Take an ally into your war: its goals add to your side's, and its army fights the other side.

### `gameplay.refuse_join` — Diplomacy ledger, Wars tab, 'Refuse' under a request to join the side the player leads (ledger.diplomacy_join_request). A corp_verb (corp_verb::refuse_join, 68) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=68 counterparty=<asker>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation whose pending request to join the actor's side is refused. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The actor leads the side the counterparty asked to join, and the request is pending (rejected_state). A refusal mutates nothing.

**Expected output.** The request is erased and the refusal tick recorded (world::join_refusals; saved, world_save_version 97): the asker may not ask again in that war for 12 economy ticks, a year.

**Reason to select.** Keep a war yours: an ally's goals and conduct come with it.

### `gameplay.capitulate` — Diplomacy ledger, Wars tab, 'Capitulate' on a war the player is in, leader or joiner (ledger.diplomacy_capitulate). A corp_verb (corp_verb::capitulate, 69) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=69 counterparty=<any member across>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | Any nation the actor stands across from in the war it gives up (names the war). |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- The actor and the counterparty stand on opposite sides of an open war (rejected_state). A refusal mutates nothing.
- Unilateral: nobody accepts it.

**Expected output.** Every goal the other side named on the actor's ground, HELD OR NOT, passes to the member that named it (cede_provinces; province_ceded on the actor's row toward each namer). A leader's capitulation closes the war (world::war_history end 'capitulation', with what it ceded); its side's joiners leave with a white peace. A joiner's takes only it out. Truces follow as at any peace (16 ticks between every pair that stood across); peace_concluded warms the rows. A capitulation that hands over the actor's last province ends its nation (NATIONS.md § Elimination).

**Reason to select.** The war is lost: give up the ground it was fought for and stop the bleeding now.

### `gameplay.set_army_group` — The army group card's Merge and Split off and a stack's Form group (ledger.selection_army_form_group, ledger.selection_army_merge, ledger.selection_army_split); each sends this verb once per unit. A corp_verb (corp_verb::set_army_group, 70) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=70 subject=<unit> counterparty=<group or 0> order=<0|1>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (unit)` | One of the actor's standing land units. |
| `counterparty` | `entity_id (army group) or null` | The actor's army group to put the unit in; null with order 1 for a new group, with order 0 to take it out of any. |
| `order` | `0 or 1` | 1: into a NEW group (counterparty must be null). 0: into counterparty, or out of any when counterparty is null. |

**Valid when:**
- The actor is the SEAT (the player's nation, corp == as_nation); any other nation is rejected_not_owner - no grant lets a rival group its units (AI_OPPONENT.md § 11), so no scorer issues this verb.
- subject is a unit in world::units the actor owns (rejected_invalid unknown, rejected_not_owner another's).
- counterparty, when named, is an army group the actor owns (rejected_invalid unknown, rejected_not_owner another's).
- rejected_invalid for order above 1, or order 1 with a group named. rejected_state when the unit is already in that group, when leaving while in none, or when the nation already holds 99 groups. A refusal mutates nothing.

**Expected output.** The unit sits in one army group at most: joining moves it out of the group it was in. A new group takes the lowest ordinal its nation does not use and is named by it ('1st Army', '2nd Army', ...); its id comes back through out_building. A group left with no unit is removed at once, and any group whose last unit dies or disbands is removed in the day's pass. Groups are saved (world save v101) and hashed only when any exist. No order is given: a group's orders are its units' own (MILITARY.md § Army groups).

**Reason to select.** Gather units into an army that keeps its shape across tiles, so it can be found again, watched and sent as one.

### `gameplay.set_embargo` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's Embargo / Lift toggle (ledger.diplomacy_embargo). A corp_verb (corp_verb::set_embargo, 53) on the command seam; a rival nation's scorer issues the same verb for itself (score_nation_embargo; AI_OPPONENT.md § 11, Ben 2026-11-03, NR-1117).

**Press.** UI: expand a nation's row and press 'Embargo' (or 'Lift' while one stands). Over the seam: COMMAND corp=<nation> nation=<nation> verb=53 counterparty=<nation> order=<0|1>.

| Arg | Type | Meaning |
|---|---|---|
| `counterparty` | `entity_id (nation)` | The nation embargoed: none of its cargo lands in a market on the actor's ground. |
| `order` | `uint32 on/off` | 1 enacts the embargo; 0 repeals it. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner (BL-1406).
- order is 0 or 1 (rejected_invalid otherwise, the whole command, before anything is read).
- counterparty is a nation other than the actor (rejected_invalid otherwise).
- Enacting: no embargo of counterparty by the actor stands; repealing: one does (rejected_state otherwise). A refusal mutates nothing.

**Expected output.** Enacted: the pair (actor, counterparty) joins world::nation_embargoes. From then no cargo counterparty owns lands in a market on the actor's ground: a shipment there is never bought, a manual trade naming such a market is refused (rejected_embargo), and cargo already in flight is refused at the border and destroyed. counterparty's sentiment toward the actor takes embargo_imposed (Access -, Trust -). It is one-way: the actor's goods still enter counterparty's markets. Repealed: the pair is erased and trade resumes; a repeal moves no sentiment.

**Reason to select.** Shut a rival's goods out of your markets: protect your producers or punish its conduct, at the cost of its regard and of what its goods would have supplied.

### `gameplay.space_launch` — The Space ledger (nav rail slot 9): ledger.space_launch. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=0 launch, cls, role, node_body, node_kind, from_body}).

| Arg | Type | Meaning |
|---|---|---|
| `cls` | `uint8 space_asset_class` | 0 satellite, 1 rover, 2 crewed mission. Station cores and modules go through space_found_station / space_fit_module (3 and 4 are rejected_invalid here). |
| `role` | `uint8 space_satellite_role` | A satellite's role: 1 comms, 2 navigation, 3 observation, 4 survey (its key must be held). 0 for a rover or crewed mission. |
| `node_body` | `entity_id (body)` | The body whose orbital node is named. Never the star. |
| `node_kind` | `uint8 orbital_node_kind` | 0 surface, 1 low orbit, 2 high orbit, 3 L1, 4 L2, 5 L4, 6 L5 (an L-point keyed on the pair's smaller body). |
| `from_body` | `entity_id (body)` | BL-1807 (pad selector): the body whose working pad the launch rises from - its boost is spent, the path and reach run from its surface, its blockade refuses, and its own surface is no destination. Optional: null (0) = the home body. A body not in the world, or the star, is rejected_invalid; a body with no staffed pad of the nation's is refused rejected_no_launchpad. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The class may go to the node: a satellite any orbital node; a rover a surface node off the launch body; a crewed mission that or any orbital node (rejected_illegal_destination).
- A satellite's role key is held (space_role_comms / _navigation / _observation / _survey).
- A satellite needs a free slot at the node (orbital_slot_capacity; rejected_no_slot).
- The launch gate (BL-1582, BL-1637): the nation holds Rocketry (space_dispatch), owns a STAFFED Launchpad on the launch body (from_body, else its home body), and that pad has banked the launch's boost (components_lot per class + propellant_per_dv per class x the path's Δv; SPACE_ASSETS.md § Boost); the treasury pays the class's base credits plus the path's thrust credits. Nothing is bought off a shelf at launch: the pad's intake bought the goods as it banked them. Any shortfall refuses the launch whole (rejected_refused, with the launch result: rejected_tech_locked / rejected_no_launchpad / rejected_boost / rejected_insufficient_treasury).

**Expected output.** applied: a space asset in transit to the node (arrival after the path's months, never sooner than the old per-reach floor), the goods gone from the home shelf, the cost gone from the treasury. A satellite holds one slot of its node while in transit or in place.

**Reason to select.** Put a satellite where its role pays (comms coverage, navigation, observation, survey), or reach another body with a rover or a crew.

### `gameplay.space_found_station` — The Space ledger (nav rail slot 9): ledger.space_launch (class Station core). In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=1 found_station, node_body, node_kind, from_body}).

| Arg | Type | Meaning |
|---|---|---|
| `node_body` | `entity_id (body)` | The body whose orbital node is named. Never the star. |
| `node_kind` | `uint8 orbital_node_kind` | 0 surface, 1 low orbit, 2 high orbit, 3 L1, 4 L2, 5 L4, 6 L5 (an L-point keyed on the pair's smaller body). |
| `from_body` | `entity_id (body)` | BL-1807 (pad selector): the body whose working pad the launch rises from - its boost is spent, the path and reach run from its surface, its blockade refuses, and its own surface is no destination. Optional: null (0) = the home body. A body not in the world, or the star, is rejected_invalid; a body with no staffed pad of the nation's is refused rejected_no_launchpad. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The node is an orbital node (not a surface) with a free slot (the core holds one).
- The nation holds space_station_core (Rocketry) and its astronaut pool can crew the core (rejected_no_crew).
- The launch gate (BL-1582, BL-1637): the nation holds Rocketry (space_dispatch), owns a STAFFED Launchpad on the launch body (from_body, else its home body), and that pad has banked the launch's boost (components_lot per class + propellant_per_dv per class x the path's Δv; SPACE_ASSETS.md § Boost); the treasury pays the class's base credits plus the path's thrust credits. Nothing is bought off a shelf at launch: the pad's intake bought the goods as it banked them. Any shortfall refuses the launch whole (rejected_refused, with the launch result: rejected_tech_locked / rejected_no_launchpad / rejected_boost / rejected_insufficient_treasury).

**Expected output.** applied: a station core in transit to the node, opening a 5x3 grid with the core central; its crew leave the pool.

**Reason to select.** Open a crewed platform: the frame every module is fitted into.

### `gameplay.space_fit_module` — The Space ledger (nav rail slot 9): ledger.selection_station_fit_module. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=2 fit_module, subject=station, slot, module}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (station)` | The nation's own station (its core asset's id). |
| `slot` | `int32 grid slot` | row * width + col of the station's grid; must be empty. |
| `module` | `uint8 station_module_kind` | 0 research … 12 market (13 truss is refused). Dock and Shipyard only on the outer ring. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The slot is empty and in range; an edge-only module sits on the outer ring (rejected_edge_only).
- The module kind's key is held (space_module_*; the Shipyard's is far space's and closed in Era 1) — rejected_tech_locked.
- The astronaut pool crews the module.
- The launch gate (BL-1582, BL-1637): the nation holds Rocketry (space_dispatch), owns a STAFFED Launchpad on its home body, and that pad has banked the launch's boost (components_lot per class + propellant_per_dv per class x the path's Δv; SPACE_ASSETS.md § Boost); the treasury pays the class's base credits plus the path's thrust credits. Nothing is bought off a shelf at launch: the pad's intake bought the goods as it banked them. Any shortfall refuses the launch whole (rejected_refused, with the launch result: rejected_tech_locked / rejected_no_launchpad / rejected_boost / rejected_insufficient_treasury).
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: a module launched into the slot (it rides inside the core's orbital slot).

**Reason to select.** Give a station power, crew room, research, a dock — whatever its role needs.

### `gameplay.space_remove_module` — The Space ledger (nav rail slot 9): ledger.selection_station_remove_module. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=3 remove_module, subject=station, slot}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (station)` | The nation's own station (its core asset's id). |
| `slot` | `int32 grid slot` | A slot holding a module (never the core). |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The slot holds a module (rejected_slot_empty otherwise).
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: the module asset is removed and its slot freed; nothing is refunded; an arrived module's crew stay aboard on the core.

**Reason to select.** Free a slot for a better module, or shed a module's upkeep.

### `gameplay.space_refit_module` — The Space ledger (nav rail slot 9): ledger.selection_station_move_module. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=4 refit_module, subject=station, slot=from, slot_to=to}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (station)` | The nation's own station (its core asset's id). |
| `slot` | `int32 grid slot` | The module's slot (in place, not the core). |
| `slot_to` | `int32 grid slot` | An empty slot; an edge-only module's must be on the outer ring. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- from != to, both in range; the module has arrived; the destination is empty.
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: launch-free — the module moves and works again three months later.

**Reason to select.** Bring an enclosed Dock back to the edge after an upgrade, or rearrange a layout.

### `gameplay.space_apply_template` — The Space ledger (nav rail slot 9): ledger.selection_station_apply_template. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=5 apply_template, subject=station, name}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (station)` | The nation's own station (its core asset's id). |
| `name` | `string (1..64 bytes)` | One of the nation's saved templates. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The template exists (rejected_unknown_template).
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: one fit per slot the station has not filled to match the template, each its own launch, ascending slot; slots that differ or cannot be filled are skipped and counted.

**Reason to select.** Build a station out to a saved plan in one order.

### `gameplay.space_save_template` — The Space ledger (nav rail slot 9): ledger.selection_station_save_template. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=6 save_template, name, layout}).

| Arg | Type | Meaning |
|---|---|---|
| `name` | `string (1..64 bytes)` | The template's name; an existing one is overwritten. |
| `layout` | `station_template` | A grid level (0..2) and one module kind (or none) per slot, the centre empty. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- At most 64 templates per nation (rejected_template_full).

**Expected output.** applied: the template is stored under its name.

**Reason to select.** Keep a station layout to apply again.

### `gameplay.space_delete_template` — The Space ledger (nav rail slot 9): ledger.selection_station_apply_template (Delete). In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=7 delete_template, name}).

| Arg | Type | Meaning |
|---|---|---|
| `name` | `string (1..64 bytes)` | A saved template. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The template exists (rejected_unknown_template).

**Expected output.** applied: the template is forgotten.

**Reason to select.** Tidy away a layout no longer wanted.

### `gameplay.space_upgrade_station` — The Space ledger (nav rail slot 9): ledger.selection_station_upgrade. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=8 upgrade_station, subject=station}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (station)` | The nation's own station (its core asset's id). |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- Below the last level (rejected_max_level).
- The upgrade's key is held: 5x3 -> 7x5 needs space_grid_7x5; 7x5 -> 9x7 needs space_grid_9x7, far space's (closed in Era 1).
- The launch gate (BL-1582, BL-1637): the nation holds Rocketry (space_dispatch), owns a STAFFED Launchpad on its home body, and that pad has banked the launch's boost (components_lot per class + propellant_per_dv per class x the path's Δv; SPACE_ASSETS.md § Boost); the treasury pays the class's base credits plus the path's thrust credits. Nothing is bought off a shelf at launch: the pad's intake bought the goods as it banked them. Any shortfall refuses the launch whole (rejected_refused, with the launch result: rejected_tech_locked / rejected_no_launchpad / rejected_boost / rejected_insufficient_treasury).
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: a truss segment launches and the grid grows one ring, the core central and every module keeping its place.

**Reason to select.** Make room for more modules.

### `gameplay.space_retask_satellite` — The Space ledger (nav rail slot 9): ledger.space_retask. In-process: apply_space_command (src/world/space_command.hpp), the near-space command seam — a sibling of corp_command, because the template verbs carry a name and a layout the fixed corp_command record cannot. Not yet on the --serve / MCP transport (a SPACE line beside COMMAND is owed).

**Press.** In-process: apply_space_command({nation, verb=9 retask_satellite, subject=satellite, role}).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (space asset)` | The nation's own satellite (not lost). |
| `role` | `uint8 space_satellite_role` | 1 comms, 2 navigation, 3 observation, 4 survey; not its current role. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands — each enum range-checked as a raw byte, each entity id checked to exist and to be the nation's own, each slot index against the station's grid — and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing.
- The role's key is held (rejected_tech_locked).
- Applies at once wherever the target is: signal delay is retired (SPACE_ASSETS.md § Comms coverage, Ben 2026-12-02, NR-1284).

**Expected output.** applied: the satellite's role changes, free.

**Reason to select.** Repurpose a satellite already in a scarce slot.

### `gameplay.space_bombard` — No UI surface yet (the circumplanetary canvas's fleet controls are the UI lane's). In-process: src/world/space_bombard.hpp, the space-unit seam beside order_space_unit. Not on apply_space_command or the --serve / MCP transport yet (a SPACE line beside COMMAND is owed).

**Press.** In-process: order_space_bombard(world, nation, unit, kind, target, clear).

| Arg | Type | Meaning |
|---|---|---|
| `unit` | `entity_id (space unit)` | The nation's own warship carrying the orbital-missile armament (armament.missile) - the munition it fires. |
| `kind` | `u8 (space_bombard_target)` | 0 a building, 1 a province; any other value is rejected_invalid before it is read as a kind. |
| `target` | `u32` | The building id (kind 0) or the province id (kind 1); 0, or an id naming nothing, is rejected_invalid. |
| `clear` | `bool` | true clears the unit's standing order instead (rejected_invalid when it has none); kind and target are then ignored. |

**Valid when:**
- The seam validates every field as the value that lands: the unit id must name a live space unit (rejected_unknown_unit) of the acting nation (rejected_not_owner); a refusal of any kind mutates nothing.
- The nation holds the Early Space tree's Orbital Bombardment mechanic, orbital_bombardment (rejected_tech_locked).
- The unit carries the orbital-missile armament (rejected_not_armed), is not in transit (rejected_busy), and stands in the LOW ORBIT of the body the target lies on (rejected_wrong_node).
- There is something there it may strike (rejected_target): the building, or for a province the building in best condition there (ties to the lowest id), must be standing, completed, of a type whose condition bites (condition_bites - the strategic mission's targets: producers, the marketplace, ports, hubs, stations, research houses, bunkers, orbital defence batteries, missile silos; NOT a Launchpad or a base) and owned by a nation the acting nation is hostile to, either direction.

**Expected output.** ok: a STANDING order (world::space_bombard_orders, keyed by unit; saved, world_save_version 89). Each day, after the battle day, it fires once: the unit's firepower x bombard_condition_per_firepower (1.0) comes off the struck building's condition per-mille (its throughput scales with condition; the daily repair pass mends it), and the building's owner observes force_used toward the bomber, magnitude bombard_force_per_permille (0.1) x the condition lost - the Trust and Alarm a battle's force carries (RELATIONS.md § 6). A province order re-picks its building each day. The order is DROPPED the first day its unit, target or hostility is gone, or the unit has left that low orbit; peace drops it. The munition is not consumed (first cut). An enemy Orbital Defence Battery on the body fires back each day.

**Reason to select.** Wear down a hostile nation's industry, trade or defences on a body your fleet holds the orbit of - at the price of Trust and Alarm in the nation struck.

### `gameplay.queue_space_research` — The research panel's Early Space tree (the 'Early Space' tab, top-right of the research canvas): SHIFT + left click on a node. A corp_verb (55, `queue_space_research`), so an agent issues it through the same seam.

**Press.** Open the research panel (nav slot 4 or F9), press the 'Early Space' tab, then hold Shift and left-click a node. Holding Shift over a node first rings what the click would queue; the hover card says the count and RP, or why it is refused.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32` | The Early Space node: its INDEX in io::es::nodes - store order of docs/economy/tech/early_space_tree.json, generated into src/world/early_space_tree_data.hpp, where each row carries its index. 0..53. The MCP server refuses anything else before the wire; the seam range-checks it again (rejected_invalid). |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `corp` is the SEAT (world::player_entity): the player reaches its nation's queue as the nation's operating champion. Any other corporation is refused (rejected_state) - a rival does not plan its nation's research.
- The seat has a home nation (rejected_state otherwise).
- The gate into space is met (ERAS.md § Era 1 -> Era 2 gate): the nation holds Rocketry, owns a completed, staffed Launchpad on its home body, and a market on that body holds the gate's propellant on its shelf. Unmet: rejected_state, nothing queued; the tree draws locked and its caption names what the gate still needs.
- The node's branch is keyed: the nation holds the Digitisation quest that names it (RESEARCH.md § Quests key the next age) - or, while that quest's deed is unread, the quest's own major. Unkeyed: rejected_state; the branch header reads 'Needs <node>'.
- The node is not already held or queued (rejected_state; a shift-click on a queued node is the unqueue toggle, gameplay.unqueue_space_research). A refusal queues nothing.

**Expected output.** The nation's ONE research queue gains the node with its unheld requirements ahead of it, on the Early Space tail - behind every Digitisation entry, so the pool reaches it only once no Digitisation entry waits on funding (RESEARCH.md § The research queue). The column lists it after the Digitisation entries, numbered on, with its arrival month at the nation's current RP rate. A quest (every Early Space deed is unread) waits in the queue.

**Reason to select.** Plan into the next age once the nation has reached space: one press queues the whole path to a far-space technology.

### `gameplay.unqueue_space_research` — The research panel's Early Space tree: SHIFT + left click on a QUEUED node (the toggle rule). A corp_verb (56, `unqueue_space_research`). 'Remove last' (gameplay.unqueue_research's last-entry form) also drops the Early Space tail's last entry first, since it is the last of the one queue.

**Press.** Hold Shift and left-click a queued node on the Early Space tree (it carries a white ring and its queue position).

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32` | The queued Early Space node to take off: its INDEX in io::es::nodes (0..53, as queue_space_research). There is no last-entry form; any value outside the tree is rejected_invalid. |

**Valid when:**
- BL-1406 (Ben, 2026-10-23: the player IS its nation; corporations and companies are retired - docs/CONCEPT.md § Player identity, docs/GLOSSARY.md): THE ACTOR IS THE NATION. On the wire a session acts as its nation - `COMMAND corp=<nation> nation=<nation> ...` (the seam's nation-self form, corp_command::as_nation == corp). The session corporation's id is still accepted as the actor's NAME and, once the world is folded (every campaign start), re-pointed to its nation before the seam; any other actor is rejected_not_owner. The app files the player's press the same way (app::player_command). Money is the treasury's UNCOMMITTED part - a nation never runs into debt (rejected_funds past it) - and what the verb makes or moves is the nation's (its state_assets, units, trades).
- `corp` is the SEAT (world::player_entity): the player reaches its nation's queue as the nation's operating champion. Any other corporation is refused (rejected_state) - a rival does not plan its nation's research.
- The seat has a home nation (rejected_state otherwise).
- The named node is on the Early Space tail (rejected_state otherwise; nothing touched).

**Expected output.** The node comes off the Early Space tail together with every LATER tail entry that needs it (a press on Cryogenics II also takes off Remote Prospecting behind it, and keeps Cryogenics I). The rest of the queue keeps its order; RP in hand stay.

**Reason to select.** Undo part of an Early Space plan without touching the Digitisation queue ahead of it.

### `gameplay.space_launch_lander` — The near-space command seam, in-process: apply_space_command (src/world/space_command.hpp); the verb is offworld_base.hpp's launch_lander, and its pure twin quote_lander prices it.

**Press.** In-process: apply_space_command({nation, verb=26 launch_lander, subject=the Launchpad it leaves from, target=the tile it lands on}). quote_lander(world, registry, nation, pad, tile) returns every cost, what is held of each and the one reason it is refused, and writes nothing. found_base (verb 11) and embark_colonists (verb 12), the flow this replaces, are always refused (rejected_retired). In the app: the body element's Launch (ledger.selection_lander_launch).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (building)` | A Launchpad of the nation's, on a body other than the one it lands on. |
| `target` | `uint32 (tile)` | The landing tile: land, in a fully prospected province no nation holds. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise). The seam validates every field as the value that lands and rejects the whole command on any violation (rejected_invalid / rejected_not_owner), mutating nothing. A refusal by the verb itself is rejected_refused, with `base` naming the reason; it too mutates nothing.
- The nation holds base_founding (the Early Space tree's Off-World Bases) - rejected_tech_locked.
- Its off-world bases and its Landers in flight together are fewer than its limit: 2, plus 1 for each held Early Space node carrying the offworld_base_limit modifier; a razed base does not count - rejected_base_limit (NATIONS.md § Off-world bases).
- The tile is land on a gridded body other than the star and the home world (rejected_invalid), mapped by the nation (rejected_unmapped), its province fully prospected by it (rejected_unprospected) and held by nobody (rejected_claimed), with no other Lander of the nation flying there (rejected_in_flight).
- The pad is complete, staffed and not idled (rejected_no_pad), on another body (rejected_same_body) that is not blockaded for the nation (rejected_blockaded); a route joins the two (rejected_no_route) within a rocket's range one way (rejected_range).
- One of the nation's centres on the pad's body holds more than the 10 thousand colonists it carries (rejected_no_people); the most populous is drawn from, ties to the lower id.
- The market the pad trades at can sell the lot whole under the fair-price ceiling (rejected_no_market, rejected_goods_short): a Launchpad's construction basket and the starter goods, 20 water, 20 food rations, 10 machinery, 10 propellant.
- The pad holds one whole rocket (rejected_no_rocket) and the boost for the path one way at the Lander's weight, 100 (rejected_boost_short); the treasury covers the goods at the posted price and the Launchpad's build credits (rejected_treasury).

**Expected output.** applied: the goods leave the shelf, the credits the treasury, one rocket and the boost the pad, and the colonists their centre; a one-way flight of kind lander stands in world::rocket_flights. The day it comes down it founds the base: the province becomes the nation's, a population centre with every colonist stands on the tile, the body's market is founded if it had none, a Track is laid, the Launchpad stands complete at Round trip only, and the starter goods are on the base's shelf. If the province was claimed on the way it takes the nearest province that still qualifies; with none it is lost with all aboard. On a body where the nation already has a Launchpad the parts land on the shelf as goods.

**Reason to select.** Open ground on another body: build, extract and trade there as at home.

### `gameplay.set_pad_arrivals` — The Launchpad's card in the Selection element: select a Launchpad of your own (its tile, then its row). SELECTION.md § The Launchpad's card.

**Press.** Under 'Rockets landing here', press 'Round trip only' or 'One way trip'. The lit one is the setting; pressing a lit 'One way trip' again goes back to 'Round trip only', the resting setting. In-process: apply_space_command({nation, verb=22 set_pad_arrivals, subject=the pad, target=0 round trip | 1 one way}).

| Arg | Type | Meaning |
|---|---|---|
| `target` | `0 | 1` | 0 Round trip only, 1 One way trip. |

**Valid when:**
- The player's nation holds the pad (rejected_not_owner otherwise); a Launchpad (rejected_invalid otherwise). A refusal mutates nothing.

**Expected output.** The setting moves at once. Round trip only: a rocket landing here buys a return load and flies home, and the pad it left spends boost for both ways at launch. One way trip: the rocket stays, sold to this pad's market, and only the boost to get here is spent. A rocket already flying keeps the setting it left under.

**Reason to select.** One way where the far pad is short of rockets or boost is dear; round trip where there is a load worth carrying back.

### `gameplay.set_boost_method` — The Launchpad's card in the Selection element: select a Launchpad of your own (its tile, then its row). SELECTION.md § The Launchpad's card.

**Press.** Open the 'Boost: <method>' list and choose a method. Each row gives the goods one boost takes, what they cost at the pad's market and the most boost a day; a method whose technology is not held is disabled and names it. In-process: apply_space_command({nation, verb=23 set_boost_method, subject=the pad, target=the method's index}).

| Arg | Type | Meaning |
|---|---|---|
| `target` | `0..3` | 0 Expendable stages, 1 Dense propellants, 2 Propellant only, 3 Reusable stages (space_assets.hpp boost_method_at). |

**Valid when:**
- The player's nation holds the pad (rejected_not_owner otherwise); a Launchpad (rejected_invalid otherwise). A refusal mutates nothing.
- The nation holds the technology that opens the method (rejected_refused): Storable Propellants, Electrolysis Plants, Reusable Boosters for 1, 2, 3.

**Expected output.** The pad makes its boost by that method from the next day; the boost it holds is kept.

**Reason to select.** Cheaper or faster boost, or boost from propellant alone where spacecraft components are not to be had.

### `gameplay.set_rocket_order` — The Market Ledger's 'Rockets' tab (nav rail slot 5 -> 'Rockets', or 'Rocket trade' on a Launchpad's card), under 'Standing orders' of an opened pair of pads.

**Press.** Add: pick a good, type its units a month, press 'Add' (disabled with the reason on hover when there is none to carry, no amount, or the nation holds the most orders). Edit: type another amount in an order's row. In-process: apply_space_command({nation, verb=24 set_rocket_order, subject=the leaving pad, target=the receiving pad, slot=the good, amount=units a month}). A second order for the same good and pair replaces the first.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (building)` | The Launchpad it leaves. |
| `target` | `entity_id (building)` | The Launchpad it flies to, on another body. |
| `slot` | `resource_type` | The good; one that has a haul weight. |
| `amount` | `float > 0` | Units a month; finite, at most 1e9. |

**Valid when:**
- The player's nation holds the pad (rejected_not_owner otherwise); a Launchpad (rejected_invalid otherwise). A refusal mutates nothing.
- Both pads are the nation's and stand on different bodies (rejected_pad). At most 64 standing orders a nation (rejected_limit).

**Expected output.** The order stands until cleared. Each month the rockets on that pair load its good first, whatever it earns, up to the amount; other goods fill the weight left. It waits while the pad lacks a rocket or the boost.

**Reason to select.** To supply a base with what it needs, not only what pays.

### `gameplay.clear_rocket_order` — The Market Ledger's 'Rockets' tab, an order's row under 'Standing orders' of an opened pair of pads.

**Press.** Press the row's 'x'. In-process: apply_space_command({nation, verb=25 clear_rocket_order, target=the order's id}).

| Arg | Type | Meaning |
|---|---|---|
| `target` | `uint32` | The order's id (rocket_order::id). |

**Valid when:**
- The order exists (rejected_invalid) and is the nation's (rejected_not_owner).

**Expected output.** The order is gone. Rockets already flying keep their cargo.

**Reason to select.** To give the weight back to whatever pays best.

### `gameplay.space_unit_move` — The Selection band's space-unit card (SELECTION.md § The space-unit element): the Move press, the fleet card's ship tick boxes, the destination list, the 'Move costs delta-v x of y' line and Confirm move; and a right-click on a node or body of the Circumplanetary or Solar canvas (CIRCUMPLANETARY.md § Right-click to move).

**Press.** Press Move: a TOGGLE - lit, it lists every node the unit can be sent to with the path's delta-v and days (greyed '(over budget)' where the budget cannot pay); pressing it again while lit disarms it. Press a destination row (a toggle: the chosen row un-picks) to see the move's delta-v against the budget, then Confirm move. On the fleet card the move takes the ticked ships, or the whole fleet when none is ticked: the whole fleet goes as one move_fleet; ticked ships go as one move_unit each; either way the list and the preview are held to the weakest budget among them. OR, with the player's own ships selected, RIGHT-CLICK a node on the Circumplanetary canvas (a ring, a diamond or its slot row; a body there means its low orbit) or a body on the Solar canvas (its low orbit): the same move on the same ships, sent at once with no preview step. A refusal (already there, no route, a surface, over budget with its delta-v x of y, in transit) shows as a tooltip at the pointer and sends nothing; with no own ship selected a right-click is no order. Applied through apply_space_command (src/world/space_command.hpp, the near-space seam the Space ledger's presses take), validated whole as the value that lands; every verb applies at once. Not yet on the --serve wire. Verb move_unit (13) or move_fleet (14), subject = the unit, node = the destination.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit; for the fleet form, any unit of it (its nation's units at its node, not in transit). |
| `node` | `orbital node (body, kind)` | The destination. No unit still built goes to a surface. |

**Valid when:**
- The unit is the player nation's own and not in transit (a unit in transit cannot be ordered until it arrives).
- The path exists on the default orbital graph and its delta-v fits every moving unit's budget (refused whole otherwise: rejected_insufficient_dv).

**Expected output.** The unit (or the fleet) leaves at once: propellant burned for the path, in transit with the path's days; on the canvas it draws on a dashed segment from where it was, its mark advancing each day. A unit engaged in a battle does not leave at once: the move is recorded as its withdrawal and flies after the next day's fire (SPACE_FLEETS.md § Battles). A refusal answers on the card's message line with the seam's reason.

**Reason to select.** Reposition a fleet - to escort, contest an orbit, lift a blockade or reach a target - knowing before the press what the trip costs the tanks.

### `gameplay.space_unit_dock` — The Selection band's space-unit card: the Dock press (Undock while docked).

**Press.** Press Dock to berth the unit at the player's station at its node; press Undock to release a docked unit. One-shot verbs, not toggles: the card's state line says which it is. On the fleet card they take the ticked ships, or the whole fleet when none is ticked, one command per ship: Undock shows when every one of them is docked, else Dock berths those that are not. Applied through apply_space_command (src/world/space_command.hpp, the near-space seam the Space ledger's presses take), validated whole as the value that lands; every verb applies at once. Not yet on the --serve wire. Verb dock_unit (15), target = the station; undock_unit (16).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit. |
| `target` | `entity_id (station)` | Dock: the station, the player's own at the unit's node. |

**Valid when:**
- The unit is the player nation's own and not in transit (a unit in transit cannot be ordered until it arrives).
- Dock: a station of the player's at the unit's node with a working Dock and a free berth (two a Dock). Off when no such station stands there ('No station of yours at this node.').

**Expected output.** Docked: the unit berths (it may refuel from a Fuel depot, unload into a Cargo hold, and is repaired a little each day). Undocked: it is idle at the node.

**Reason to select.** Berth a ship for repair and refuelling at your own station.

### `gameplay.space_unit_refuel` — The Selection band's space-unit card: the Refuel press.

**Press.** Press Refuel. On the fleet card it takes the ticked ships, or the whole fleet when none is ticked, one command per ship; a ship whose tank is already full is skipped (no command sent). Applied through apply_space_command (src/world/space_command.hpp, the near-space seam the Space ledger's presses take), validated whole as the value that lands; every verb applies at once. Not yet on the --serve wire. Verb refuel_unit (17).

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit. |

**Valid when:**
- The unit is the player nation's own and not in transit (a unit in transit cannot be ordered until it arrives).
- Docked at a station with a working Fuel depot holding stock, or idle in a body's low orbit over a staffed Launchpad of the player's there (bought off that body's shelf; refused whole when the shelf or treasury is short, or the body is blockaded).

**Expected output.** The tanks fill (to full where the stock and money allow); the card's delta-v budget rises. The card's message line answers with ONE line for the press: 'Refuel: done.' for one ship; for several, 'Refuel: N ships filled', then '; M ships refused - <the first reason>' and '; K tanks already full' where they apply; 'Refuel: tank full.' (one ship) or 'Refuel: every tank is full.' when nothing needed filling. A full tank refused at the seam answers rejected_tank_full ('tank full'), never 'no propellant to draw'.

**Reason to select.** Restore a ship's reach before a long move.

### `gameplay.space_unit_bombard` — The Selection band's space-unit card: the Bombard press and its list of hostile ground below.

**Press.** Press Bombard: a TOGGLE - lit, it lists the hostile ground on the body below ('<Nation> ground: <building>'); press a row to set the standing order. While an order stands the button stays lit, and pressing it lifts the order. On the fleet card it takes the ticked ships, or the whole fleet when none is ticked: a row sets the order on each of them armed with orbital missiles, and the lit press lifts every standing order among them. Applied through apply_space_command (src/world/space_command.hpp, the near-space seam the Space ledger's presses take), validated whole as the value that lands; every verb applies at once. Not yet on the --serve wire. Verb bombard (18), target_kind 1 (province), target = the province; clear = lift.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id` | The unit. |
| `target` | `province id` | The ground struck: each day the hostile building in best condition there. |

**Valid when:**
- The unit is the player nation's own and not in transit (a unit in transit cannot be ordered until it arrives).
- The unit carries the orbital-missile armament and stands in the body's low orbit; the nation holds the Orbital Bombardment key; something hostile stands below (SPACE_FLEETS.md § Bombardment and fire at orbit). Off otherwise.

**Expected output.** A standing order: once a day the unit strikes the hostile building in best condition in the province, lowering its condition; the struck owner's Alarm rises. The order lapses when the unit leaves, the target or the hostility is gone.

**Reason to select.** Wear an enemy's ground from orbit while your fleet holds it.

### `gameplay.space_set_design_obsolete` — The Military ledger's Design tab, Space theatre, 'Obsolete designs' checkboxes (ledger.military_space_design). In-process: apply_space_command (src/world/space_command.hpp).

**Press.** In-process: apply_space_command({nation, verb=21 set_design_obsolete, cls, target}).

| Arg | Type | Meaning |
|---|---|---|
| `cls` | `uint8 space_hull` | 2 Tug, 3 Frigate, 4 Cruiser; 0 Hauler and 1 Lander are retired (rejected_retired). |
| `target` | `uint32` | 1 = mark the design obsolete, 0 = live again. Any other value is rejected_invalid. |

**Valid when:**
- The actor is a nation (rejected_unknown_nation otherwise); cls is a hull and target 0 or 1 (rejected_invalid otherwise, the whole command, nothing mutated).
- The nation holds a saved design for the hull (rejected_refused with the unit result rejected_no_design otherwise).

**Expected output.** applied: the hull's design reads obsolete (or live) in world::space_design_labels, saved with the nation's designs (save v109). The player's Recruit Space tab hides an obsolete design behind 'Show obsolete (n)'. Nothing is refused because a design is obsolete: a raise to it still lands. The answer reads 'Mark obsolete: done.'

**Reason to select.** Retire a superseded hull design from the Recruit list without deleting it.

### `gameplay.hire_ship` — The Military ledger's Sea tab (ledger.military_sea_raise). Also a corp_verb (corp_verb::hire_ship, 55) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=55 tile=<the port's tile> unit_type=<sea roster row: 0 Attack Submarine, 1 Fleet Destroyer, 2 Capital Ship, 3 Fleet Transport>.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `entity_id (tile)` | The tile of one of the actor's own completed ports. |
| `unit_type` | `uint16 sea roster row` | Which ship class to raise (ship_roster_table, src/world/sea_combat.hpp). |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner.
- unit_type names a sea row (rejected_invalid otherwise) the nation's shelves can field now, by the land rows' binary gate (rejected_invalid otherwise).
- tile is a tile (rejected_invalid) carrying the actor's own completed port with water at its mouth (rejected_placement).
- The nation's sea pool holds the class's crew (rejected_no_recruits).
- Its uncommitted treasury covers the class's credits with the hire goods and its live design's kit goods, and its shelves hold those goods (rejected_funds).

**Expected output.** The credits, goods and crew are spent and the ship is created at the port's mouth with the class's muster days to run, doing nothing until they end. Its id returns through out_building. The ship records the class's live design. Saved (world_save_version 80).

**Reason to select.** Raise a ship: submarines to raid, destroyers to find them, capital ships to hold water, transports to carry an army.

### `gameplay.assign_sea_mission` — The ship card on the Selection band (ledger.selection_ship_mission, ledger.selection_ship_remove_province) and a right-click on water of the Planetary canvas with a warship selected (canvas.ship_order). Also a corp_verb (corp_verb::assign_sea_mission, 56) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=56 subject=<ship> order=<0 none, 1 patrol, 2 escort, 3 raid, 4 blockade> provinces=<id>,<id>,...

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (ship)` | One of the actor's own ships. |
| `order` | `uint32 sea_mission` | The mission. 0 recalls the ship home and names no province. |
| `provinces` | `province ids` | The zone: 1 to 8 distinct sea provinces, any order. |

**Valid when:**
- The actor is the nation (corp == as_nation, or as_nation unnamed); on the wire `COMMAND corp=<nation> nation=<nation> ...`, any other actor rejected_not_owner.
- subject is a ship (rejected_invalid) of the actor (rejected_not_owner).
- order is a mission (rejected_invalid) its class works: a submarine raids; a destroyer and a capital ship patrol, escort, raid and blockade; a transport works no mission (rejected_invalid).
- none names no province and every other mission 1 to 8 distinct real provinces (rejected_invalid).
- Each province is water, within the class's range over water of an own port, and reachable by this ship (rejected_placement).
- The assignment changes something (rejected_state).

**Expected output.** The ship sets its course: it sails tile by tile to the zone's nearest tile and works it, its day spread over the provinces; on none it sails home. A ship that has broken off keeps its course home and takes the mission up once mended. Saved (world_save_version 80).

**Reason to select.** Put a raised ship to work: hunt hostile ships, cover or raid sea lanes, or stand off a hostile port.

### `gameplay.set_ship_design` — The ship designer (ledger.military_open_ship_designer), its Save. Also a corp_verb (corp_verb::set_ship_design, 57) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=57 order=<ship class> recipe=<slot> unit_type=<ship kit id>.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32 ship_class` | 0 submarine, 1 destroyer, 2 capital ship, 3 transport. |
| `recipe` | `uint16 slot` | The slot: 0 hull, 1 armament, 2 sensors. A transport has no armament. |
| `unit_type` | `uint16 ship kit id` | A ship_kit_catalogue() id (src/world/unit_designs.hpp) that fits that class and slot; the slot's base item puts it back to base kit. |

**Valid when:**
- The actor is a nation, designing its own (rejected_not_owner otherwise). BL-1533 (AI_OPPONENT.md § 11, the fleet grant read 2026-11-08): a rival designs too, fitting before it hires.
- The class, slot and item exist and the item fits that class and slot (rejected_invalid otherwise).
- The item is researched (rejected_tech_locked otherwise); base kit always is.
- The slot does not already hold it (rejected_state otherwise). A refusal mutates nothing.

**Expected output.** The class's live ship design holds the item (nation_component::ship_design_kit). The next ship hired of that class records the design and buys its kit goods; ships already at sea keep their kit until refitted. Saved (world_save_version 81).

**Reason to select.** Field better ships as research opens new hulls, armament and sensors.

### `gameplay.refit_ship` — The ship card's Refit press (ledger.selection_ship_refit). Also a corp_verb (corp_verb::refit_ship, 58) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=58 subject=<ship id>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (ship)` | The ship to refit to its class's live design. |

**Valid when:**
- The ship exists (rejected_invalid) and is the actor's (rejected_not_owner).
- Its kit differs from the live design, it is not raising or refitting, and it holds no mission, a broken-off ship's included (rejected_state).
- It lies at the mouth of its home port, still its nation's standing port, with no course (rejected_placement).
- Its uncommitted treasury covers the changed slots' goods and its shelves hold them (rejected_funds). A refusal mutates nothing.

**Expected output.** The goods of each changed slot are spent, the ship records the live design, and it is out of action for its class's muster days. Its hull share is kept.

**Reason to select.** Bring a ship in port up to the design research has opened since it was raised.

### `gameplay.embark_unit` — A transport's card, Board beside a unit (ledger.selection_ship_board). Also a corp_verb (corp_verb::embark_unit, 59) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=59 subject=<unit id> order=<ship id>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (unit)` | The land unit that boards. |
| `order` | `entity_id (ship)` | The transport it boards. |

**Valid when:**
- The unit exists (rejected_invalid), is the actor's (rejected_not_owner), has men and is a land row (rejected_invalid).
- The ship exists (rejected_invalid), is the actor's (rejected_not_owner) and is a transport (rejected_invalid).
- The unit is in no battle, not refitting and not in the surf; the ship is raised, not broken off, has no course or landing order, and has room (rejected_state).
- The unit stands on or beside the actor's own standing, open port that no enemy occupies, and the ship lies at that port's mouth (rejected_placement). A refusal mutates nothing.

**Expected output.** The unit leaves the land and goes aboard, keeping its carried supplies. Its order, front, post and muster base end. It draws no goods and its wage is still paid.

**Reason to select.** Load an army for a crossing no road can make.

### `gameplay.land_units` — A right-click on land of the Planetary canvas with a transport selected (canvas.ship_order), and the card's Recall (ledger.selection_ship_recall). Also a corp_verb (corp_verb::land_units, 60) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=60 subject=<ship id> tile=<coast tile>. A null tile recalls a landing.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (ship)` | The transport. |
| `tile` | `entity_id (tile), or null` | The coast tile to land on; null sails it home. |

**Valid when:**
- The ship exists (rejected_invalid), is the actor's (rejected_not_owner) and is a transport (rejected_invalid).
- No unit of it is in the surf (rejected_state). A recall needs a landing under way (rejected_state).
- It is raised, not broken off, and has units aboard (rejected_state).
- The tile is land touching the sea, on own, friend's, hostile or no one's ground and never a neutral's, with water beside it the ship can reach, in its class's range of an own port (rejected_placement).
- Every unit aboard may stand on the tile (rejected_terrain). A refusal mutates nothing.

**Expected output.** The transport sails to the water beside the tile and lands its units over the authored days. On hostile ground those days run only while its side holds that sea province. A hostile stack on the tile opens the ordinary campaign battle, fought from the surf.

**Reason to select.** Put an army ashore where the road does not go, once the water is won.

### `gameplay.set_shq_intake` — Military ledger, Goods tab: a good's Target and Cap inputs. Issued the same way against the corp-command seam, or over --serve; a rival nation's scorer issues it for its own SHQ under the AI_OPPONENT.md § 11 grant (2026-12-18).

**Press.** Type a value in a good's Target or Cap input and leave it (Enter, Tab or a click away); the edit issues the verb with both figures. Over the seam: verb set_shq_intake with subject = the capital tile, target = the good, quantity = the target stock, floor_price = the price cap.

| Arg | Type | Meaning |
|---|---|---|
| `site` | `entity_id (tile)` | The actor's capital tile, its SHQ's site, carried in `subject`. |
| `good` | `resource_type` | A military good (small arms, armoured vehicles, artillery pieces, guided weapons, drones, airframes, ship hulls, ordnance, food rations, refined fuel), carried in `target`. |
| `target` | `float in [0, 1e7]` | The stock the SHQ buys toward, carried in `quantity`. |
| `cap` | `float in [0, 1e7]` | The highest price it pays, carried in `floor_price`. 0 buys nothing. |

**Valid when:**
- BL-1407 (the player IS its nation): the input files as the seat and app::player_command re-points it to the nation; on the wire `COMMAND corp=<nation> nation=<nation> ...`.
- The tile is the actor's own capital, with a live SHQ (rejected_invalid; no oracle says whether another nation's exists).
- The good is a military good (rejected_invalid).
- Target and cap are finite and in [0, 1e7] (rejected_invalid). The whole command is refused; nothing is clamped.

**Expected output.** That SHQ's target and cap for the good are set. From the next economy tick it buys toward the target at a rate of (cap - price) / cap of the gap: nothing at or over the cap, the whole gap at a price of nothing; at most the good's monthly limit (gameplay.set_shq_limit); its spend is bounded by the nation's purse - a player's is its cap in units supplied, when set (gameplay.set_army_supply), a rival's its strategic_reserve line's share - and by the treasury. A refusal mutates nothing.

**Reason to select.** Raise a target for a good the army draws, lower one that sits idle; raise a cap when the army is short and the price is high, lower it to stop buying in a dear market.

### `gameplay.set_shq_limit` — Military ledger, Goods tab: a good's Max input. Issued the same way against the corp-command seam, or over --serve.

**Press.** Type a value in a good's Max input and leave it; clear the box for no limit. Over the seam: verb set_shq_limit with subject = the capital tile, target = the good, order = 1 and quantity = the limit, or order = 0 to clear it.

| Arg | Type | Meaning |
|---|---|---|
| `site` | `entity_id (tile)` | The actor's capital tile, its SHQ's site, carried in `subject`. |
| `good` | `resource_type` | A military good, carried in `target`. |
| `limit` | `float in [0, 1e7]` | The most that SHQ buys of the good in a month, carried in `quantity`. 0 buys none. |
| `set` | `0 or 1` | 1 sets the limit, 0 clears it; carried in `order`. |

**Valid when:**
- As gameplay.set_shq_intake: the actor's own live SHQ; a military good; the figure finite and in range (rejected_invalid). Nothing is clamped.

**Expected output.** From the next economy tick that SHQ buys no more than the limit of the good in a month, and bids for no more. A refusal mutates nothing.

**Reason to select.** Spread a purchase over several months, or stop one dear good taking the month's purse.

### `gameplay.set_army_supply` — Military ledger, Goods tab: the Cap at N units input at its head. Issued the same way against the corp-command seam, or over --serve.

**Press.** Type a number of units and leave the box; clear it for no cap. Over the seam: verb set_army_supply with order = the units, or 4294967295 for no cap.

| Arg | Type | Meaning |
|---|---|---|
| `units` | `integer in [0, 10000], or 4294967295` | The units the month's purse pays for, carried in `order`. |

**Valid when:**
- The actor is a seated nation: a rival's purse is its strategic_reserve line's share (rejected_invalid).
- The figure is in range (rejected_invalid). Nothing is clamped.

**Expected output.** The nation's SHQ spends no more in a month than a month of supply for that many of its units costs at the posted prices. 0 spends nothing; no cap leaves the treasury as the bound. A refusal mutates nothing.

**Reason to select.** Cap what the army's supply may cost: raise it to rebuild stock after a war or before a raise, lower it when the treasury is short.

### `gameplay.stock_missiles` — A launcher's card, Buy beside a missile kind (ledger.selection_missile_buy). Also a corp_verb (corp_verb::stock_missiles, 61) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=61 order=<kind> unit_type=<count>.

| Arg | Type | Meaning |
|---|---|---|
| `order` | `uint32 (missile kind)` | 0 short range, 1 long range, 2 tactical nuclear. 3, a strategic weapon, is never stocked. |
| `unit_type` | `uint16` | How many, 1..16. |

**Valid when:**
- The actor is a nation that has not ended; the kind is 0..2 and the count 1..16 (rejected_invalid).
- A tactical warhead needs Uranium Enrichment held (rejected_tech_locked).
- The magazine has room: 64 of a kind (rejected_state).
- The actor's shelves hold the goods and its purse room covers their price bound (rejected_funds). A refusal mutates nothing.

**Expected output.** The kind's goods are bought off the actor's shelves at posted prices and the missiles join its magazine.

**Reason to select.** Arm the launchers before a strike is wanted.

### `gameplay.stock_interceptors` — An air defence unit's card, Stock 4 beside its interceptors (ledger.selection_missile_intercept). Also a corp_verb (corp_verb::stock_interceptors, 62) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=62 subject=<unit id> unit_type=<count>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (unit)` | The actor's air defence unit. |
| `unit_type` | `uint16` | How many, 1..16. |

**Valid when:**
- The unit exists (rejected_invalid), is the actor's (rejected_not_owner), is air defence with men (rejected_invalid); the count is 1..16 (rejected_invalid).
- The stock has room: 24 a unit (rejected_state).
- The actor's shelves hold the goods and its purse room covers them (rejected_funds). A refusal mutates nothing.

**Expected output.** Interceptors (2 guided weapons and 3 computers each) are bought off the shelves into the unit's stock. A missile strike on its province draws two for each incoming missile.

**Reason to select.** Thin a short-range strike on a province you hold; it costs more than what it stops.

### `gameplay.fire_missile` — A launcher's card, a target and Fire beside a missile kind (ledger.selection_missile_fire). Also a corp_verb (corp_verb::fire_missile, 63) on the command seam.

**Press.** Over the seam: COMMAND corp=<nation> nation=<nation> verb=63 subject=<launcher id> order=<kind> unit_type=<salvo> province=<province id> counterparty=<building id or 0>.

| Arg | Type | Meaning |
|---|---|---|
| `subject` | `entity_id (ship, wing or building)` | The actor's launcher: destroyer, capital ship or submarine; multirole or bomber wing; a missile silo (BL-1643). Artillery fires shells and is no launcher. |
| `order` | `uint32 (missile kind)` | 0 short range, 1 long range, 2 tactical nuclear. 3, a strategic weapon, is always refused. |
| `unit_type` | `uint16` | Salvo, 1..8. |
| `province` | `uint32 (province id)` | The province struck. |
| `counterparty` | `entity_id (building), or null` | A building in the province to strike; null strikes its hostile units. |

**Valid when:**
- The launcher exists (rejected_invalid) and is the actor's (rejected_not_owner).
- The kind is 0..2 and one the launcher carries; the salvo is 1..8; the province exists; a named building stands completed in it and its condition matters (rejected_invalid).
- The launcher is raised: a ship not mustering or sunk; a wing has its own standing airbase; a silo is complete, not decommissioned, above half condition and its nation alive (rejected_state).
- The target belongs to a nation the actor has declared hostile: the building's owner, or the province's holder or a unit standing in it; a province strike needs a hostile unit standing there, a tactical warhead's a hostile unit or building (rejected_state).
- It lies within reach: the kind's range, plus a wing's own range; a silo's reach is 90 tiles (rejected_placement).
- The actor sees the province: its ground, a unit or ship of its within 4 tiles, a wing of its flying there, or a hostile unit or ship it revealed there (rejected_state).
- The magazine holds the salvo (rejected_funds). A refusal mutates nothing.

**Expected output.** The salvo leaves the magazine. Hostile air defence standing in the province (not aboard or in the surf) spends two interceptors on each missile; what lands kills men and readiness of one hostile unit (in battle first) or lowers the building's condition. A tactical warhead hits every hostile unit and building in the province and raises every nation's Alarm toward the firer by 30 a warhead, the struck nation's by 60.

**Reason to select.** Strike a sighted enemy stack or a factory beyond the front without risking a unit.

---

## Canvas — looking around: navigation, selection, hover, time

### `canvas.ascend_key` — Keyboard.

**Press.** Press Backspace.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.
- The primary rung is not already Solar (top of the ladder).

**Expected output.** The primary ascends one rung: Planetary -> Circumplanetary -> Solar. Same effect as clicking the minimap. The minimap updates accordingly. Selection, lens, and sim speed are untouched; at the Solar rung the press does nothing.

**Reason to select.** Step out for context from the keyboard — pair with Enter to ride the ladder without the mouse.

### `canvas.body_next` — Keyboard.

**Press.** Press ] (right bracket).

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The next body (by entity id) becomes the navigation anchor (active_body) and the current rung re-frames around it — the Circumplanetary view centres on its planet, the Planetary view draws its surface. The rung itself does not change, and neither does the selection (Active and Selection are independent states).

**Reason to select.** Cycle through the system's bodies at your current altitude — tour surfaces or local views one body at a time.

### `canvas.body_prev` — Keyboard.

**Press.** Press [ (left bracket).

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The previous body (by entity id) becomes active_body and the current rung re-frames around it. Rung, selection, lens, and sim speed unchanged — the mirror of canvas.body_next.

**Reason to select.** Step the body cycle backwards — retrace to the body you just left.

### `canvas.descend_key` — Keyboard.

**Press.** Press Enter.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus (bindings are suppressed while ImGui captures the keyboard).
- The primary rung is not already Planetary (bottom of the ladder).

**Expected output.** The primary descends one rung, framing the current active_body: Solar -> Circumplanetary -> Planetary. The minimap updates to the new rung's zoom-out neighbour. Selection, lens, and sim speed are untouched. At the Planetary rung the press does nothing.

**Reason to select.** Keyboard equivalent of drilling in — reach the surface of the currently anchored body without picking it out with the mouse.

### `canvas.deselect` — The primary canvas (any rung).

**Press.** Single left-click on empty space (no entity under the cursor).

**Valid when:**
- The app is in-game.
- The pointer is over the primary canvas, not the minimap inset or an ImGui panel.
- No entity resolves under the cursor.

**Expected output.** The selection clears and the Selection band hides (it is hidden whenever nothing is selected). No view change of any kind — rung, pan, zoom, lens, and active_body all stay as they were.

**Reason to select.** Dismiss the Selection band and reclaim the bottom strip when you are done acting on the current selection.

### `canvas.help_overlay_key` — Keyboard.

**Press.** Press F1.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** Toggles the key-bindings cheat-sheet overlay — a table generated from the same binding table the keys route through, so it can never drift from the real bindings (it also lists the off-table F11/F12 entries). Pressing F1 while the overlay is up closes it (toggle rule: its active state is visible). The sim, view, and selection are untouched.

**Reason to select.** Look up what the keys do without leaving the game — the authoritative in-app copy of this binding table.

### `canvas.hover` — The Planetary surface canvas (tiles and buildings; a market centre has no hover target of its own since its glyph retired, (Ben, 2026-10-10: 'We should remove the HQ glyph and market center glyphs')). The Solar and Circumplanetary rungs still use a lightweight ad-hoc tooltip (name, type, orbital radius) — the full card has not migrated there yet.

**Press.** Hold the pointer over a tile or marker without clicking.

| Arg | Type | Meaning |
|---|---|---|
| `target` | `entity` | The hovered tile or building (resolved by the same stack-and-lens rule as clicks). |
| `dwell` | `duration` | How long the hover is held: ~0.5 s of stable hover opens the glance card; ~2.5 s total sticks it. |

**Valid when:**
- The app is in-game with the Planetary surface primary.
- The pointer rests over an entity; moving off it before ~0.5 s means no card appears.
- No hover card is already up, and construction placement mode is not active (the placement ghost owns that moment).
- If a lens is active, it resolves a structure for the ground under the pointer — a lens with no answer there raises no card (BL-664).

**Expected output.** Glance phase: after ~0.5 s a small chrome-free card appears above the cursor and tracks it like a tooltip; leaving the entity dismisses it. Stick phase: after ~2.5 s total the card freezes in place and is dismissed only when the cursor leaves the card's rect plus a 26 px pad, so long lines can be read to the end. Content is keyed on the active lens (e.g. terrain header + habitability by default; deposit richness under Resource; rival buildings show type + owner only). The card never captures the pointer, never opens the Selection band (clicking is the only opener), and changes no selection or view state. UNDER A LENS (BL-664, Ben 2026-08-28) the card is gated by the same one-tier rule the click obeys: a marker takes no part, the card's subject is the ground, and where the active lens has NO structure for that ground NO CARD APPEARS AT ALL. Population and Industry have no structure grain, so the card is absent across the whole body while one of them is active; Logistics resolves its own nation's ground to the GROUND and shows a card, though a press there is still inert (Ben, 2026-10-20, BL-1353 (LP lens rework)). Note the card's content still describes the TILE rather than the structure the click would select — draw_hover_content has no branch for a corporation, company, catchment or plate (NR-701).

**Reason to select.** Read a thing before committing a click — check a tile's landform and movement cost, a deposit's richness, or a price signal, and learn the glyph vocabulary at the point of looking.

### `canvas.hover_orbital_node` — The Circumplanetary canvas (primary view only): the low and high orbit rings around the anchor and each moon, the L1/L2/L4/L5 diamonds of every anchor-moon pair, and the slot-pip row beside each node (CIRCUMPLANETARY.md § Orbital nodes and what sits at them).

**Press.** Hold the pointer over a node: on a diamond, on a ring's line, or on a node's row of slot pips. A satellite or station mark under the pointer wins, then a body: over either, its own card shows instead.

| Arg | Type | Meaning |
|---|---|---|
| `node` | `orbital_node` | The hovered node: a body's low or high orbit, or an L1/L2/L4/L5 of an anchor-moon pair, named "<body> low orbit", "<moon> L4". |

**Valid when:**
- The app is in-game with the Circumplanetary rung primary.
- No satellite, station or body disc is under the pointer.

**Expected output.** The shared hover card appears at once, beside the cursor: the node's name, its free slots out of its capacity, and the thrust cost (∆v) and travel days from the player's home surface along the cheapest route. A press on a node changes nothing: a node is not a selectable entity, so the selection is kept rather than cleared. Pips are hollow for a free slot and filled for a held one, in the identity colour of the nation whose satellite or station holds it. An L-point whose place falls under the bottom strip is held just above it.

**Reason to select.** Compare where around a planet there is room to place an orbital asset, and what reaching each place costs from home, before committing to one.

### `canvas.hover_rocket` — The Circumplanetary and Solar canvases (primary view only), under the Supply routes lens: the player's rocket marks.

**Press.** Hold the pointer over a rocket's mark. A fleet mark under the pointer wins; the rocket then wins over the asset, body or node it stands at.

| Arg | Type | Meaning |
|---|---|---|
| `flight` | `a rocket or Lander in flight` | The mark nearest the pointer; the card counts the others there. |

**Valid when:**
- The Supply routes lens is armed and the player has a rocket in flight.

**Expected output.** The hover card: Rocket, Rocket going home or Lander; from > to; each good aboard; the day it lands, or 'Waiting:' and why (a battle, a blockade, the Launchpad it is bound for gone or not running). Presses nothing.

**Reason to select.** To read one flight without opening the Convoys ledger, which lists them all.

### `canvas.space_asset_select` — The Circumplanetary canvas (primary view only): a satellite mark (a small round plate in its owner nation's colour, a solar wing out of each side, its role's mark on the plate) or a station mark (a larger square core on a truss between two solar panels, in its owner's colour, larger for a larger grid), drawn on the orbit of the node it occupies - its ring, or a small halo round an L-point's diamond - and advancing along it with the sim date, as a moon does (a pure function of the date: paused, it holds still). The hover and press target is wherever the mark is drawn this frame. One in transit draws at its destination at half strength, with a dashed segment back to the node it left and a solid marker at its share of the way when that node is on the rung (CIRCUMPLANETARY.md § Orbital nodes and what sits at them).

**Press.** Hover a mark for its card; left-click it to select it.

| Arg | Type | Meaning |
|---|---|---|
| `asset` | `entity_id` | The satellite, or the station (whose id is its core's), under the pointer. A station's modules are not selectable on their own. |

**Valid when:**
- The app is in-game with the Circumplanetary rung primary.
- Every nation's satellites and stations at the rung's nodes draw, the player's and rivals' alike.

**Expected output.** Hover: the shared hover card - the title ("Observation satellite", "Station"), the owner nation in its colour, the role (a satellite) or modules of the grid's slots and crew (a station), the node, and the state (in place; decaying with the unpaid months; in transit with the node it left and the months to arrival). Press: the asset becomes the selection and its mark is ringed. Your own station opens the Selection band's station element, where it is managed (ledger.selection_station_slot); your own satellite shows the same summary as the hover card. A rival's station or satellite opens the station element's incognito frame: the owner, the class, the node and - for a station - the grid with each held slot as an outline only; no levers, and no crew, stock or output. No world change.

**Reason to select.** See who holds which place around a planet and what each satellite there does, before choosing where to launch or move your own.

### `canvas.construction_site_card` — Planetary canvas: the build-progress circle drawn over each of the player's sites under construction.

**Press.** Point at the circle (no dwell, no click).

| Arg | Type | Meaning |
|---|---|---|
| `site` | `entity` | The building under construction whose circle is under the pointer. |

**Valid when:**
- The app is in-game with the Planetary surface primary, zoomed in far enough that a tile is drawn at 5 px or more.
- The player owns a building on the active body with ticks_remaining > 0.

**Expected output.** Every one of the player's sites under construction carries a ring over its tile, filling clockwise from twelve o'clock with the DAYS of work built over the days the build takes, inked green on schedule, amber stretched, red paused - under any lens (Ben, 2026-10-26). Pointing at a ring opens the site card at once: the building's name, 'Day D of T built', the status line, and every material still to draw (the days left plus the days built and not yet drawn, run_construction's own row) each with the site market's current posted price (what the draw pays, in arrears at the tick), with '!' beside any good the market's shelf holds less of than this month's draw needs - the draw's own shortage test. The entity glance card does not open over the ring. Changes nothing.

**Reason to select.** See what a build still needs, and which good is holding it, from the map - before the market runs dry rather than after the build stalls.

### `canvas.lens_clear` — Keyboard.

**Press.** Press 0.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The overlay lens clears to none: the canvas returns to its unskinned terrain render (the baked ground, with the dramatic landforms as relief forms and rivers as carved courses) (the state the app opens in — no lens is active on load). Always-on chrome (the landform relief tint, civic markers, player-presence ring) is not lens-gated and stays. The minimap bar shows no active glyph. Selection, framing, and speed unchanged.

**Reason to select.** Get back to plain terrain in one press from any lens, on-bar or keyboard-only, instead of cycling to the null state.

### `canvas.lens_next` — Keyboard (the minimap's 8-glyph lens bar mirrors the result for on-bar lenses).

**Press.** Press L.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The overlay lens advances to the next mode in cycle order. The keyboard cycle covers the FULL live lens roster on every rung, including lenses the current rung's strip does not carry; retired lens slots (Corporation, Company, Industry, Reach, Supply-routes) are stepped over. The active lens re-skins the canvas per that lens's semantics (owned elsewhere) and highlights its glyph on the minimap bar when it is an on-bar lens. Selection, view framing, and sim speed are untouched.

**Reason to select.** Walk the lens family in order — including the keyboard-only lenses — to change which question the map is answering.

### `canvas.lens_prev` — Keyboard.

**Press.** Press Shift+L.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The overlay lens steps backward through the same full cycle canvas.lens_next walks forward. Everything else as for lens_next: canvas re-skins per the new lens, bar glyph highlight updates for on-bar lenses, no selection/view/speed change.

**Reason to select.** Step back to the lens you just passed instead of cycling all the way around.

### `canvas.minimap_ascend` — The minimap inset canvas, bottom-right corner of the shell (the middle tier of the minimap box, between its title bar and the lens mode bar).

**Press.** Single left-click anywhere on the inset canvas.

**Valid when:**
- The app is in-game.
- The primary rung is Planetary or Circumplanetary. When Solar is primary the minimap is a non-interactive branding placeholder (game name, plain fill) — there is no rung above to ascend to.
- The pointer is over the minimap inset (input goes to the minimap, not the primary, when the mouse is over it).

**Expected output.** The zoom-out neighbour the minimap is showing is promoted to primary: Planetary -> Circumplanetary, Circumplanetary -> Solar. The minimap then shows the next rung out (or the branding placeholder once Solar is primary), and its title updates (planet name -> star name -> game name). This is a single click, not a double — the minimap has no selection semantics. Selection, lens, and sim speed are untouched.

**Reason to select.** Step out one level for context — see where the body you are looking at sits in the bigger picture, or start navigating somewhere else entirely.

### `canvas.navigate` — The primary canvas (Solar or Circumplanetary rung; the Planetary rung is the bottom of the ladder).

**Press.** Double left-click on a body.

| Arg | Type | Meaning |
|---|---|---|
| `target` | `entity` | The body to navigate to (planet or moon). Resolved the same way as a single-click select. |

**Valid when:**
- The app is in-game.
- The pointer is over the primary canvas with a body under the cursor.
- There is a rung below or a body to re-target: on the Planetary surface, tile double-clicks do not descend (bottom rung).

**Expected output.** The canvas sets active_body and primary_level inline (not via focus_on_entity), re-anchoring the ladder. Solar rung: double-click a planet and its Circumplanetary view becomes primary; double-click a moon and the parent planet's Circumplanetary view becomes primary with the moon selected. Circumplanetary rung: double-click the planet or a moon and that body's Planetary surface becomes primary. The minimap updates to show the new rung's zoom-out neighbour. Any existing selection persists (Selection is independent of Active); the sim speed and lens are untouched.

**Reason to select.** Drill down the zoom ladder toward a body's surface — the load-bearing navigation gesture for going somewhere rather than merely inspecting it.

### `canvas.options_key` — Keyboard.

**Press.** Press F10.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** Toggles the Options window (display/UI settings; changes apply live). Pressing F10 while it is open closes it (toggle rule). Sim, view, and selection untouched — though settings changed inside it (e.g. UI scale) can re-layout the shell.

**Reason to select.** Adjust display or UI settings mid-session without going through a menu.

### `canvas.pan_drag` — The primary canvas (all three rungs).

**Press.** Hold the middle mouse button and drag.

| Arg | Type | Meaning |
|---|---|---|
| `delta` | `vector2` | The drag displacement in screen pixels; the view translates with the cursor. |

**Valid when:**
- The app is in-game.
- The pointer is over the primary canvas, not the minimap inset or an ImGui panel.

**Expected output.** The current rung's pan offset shifts so the world moves with the cursor (on the tilted Solar and Circumplanetary rungs, the plane point under the cursor moves with it). Pan state is per-rung — panning the Planetary surface does not move the Solar view. No selection, zoom, rung, lens, or sim-speed change; releasing the button simply stops the pan.

**Reason to select.** Reposition the viewport to look at a different part of the current rung without changing what is selected or how far in you are.

### `canvas.pan_keys` — Keyboard.

**Press.** Press an arrow key (Left / Right / Up / Down).

| Arg | Type | Meaning |
|---|---|---|
| `direction` | `enum: left | right | up | down` | Which arrow was pressed; the view pans one step that way. |

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The current rung's view pans by one step in the given direction (same per-rung pan state the middle-mouse drag writes). Nothing else changes — no selection, zoom, rung, lens, or speed effect.

**Reason to select.** Nudge the viewport precisely, or pan at all when driving keyboard-only (this is the limited-access surface the verification harness also drives).

### `canvas.pause_button` — The leftmost button of the time-control row in the time panel (right chrome column, above the minimap).

**Press.** Left-click the pause button.

**Valid when:**
- The app is in-game.

**Expected output.** Identical to Space (they route through the same seam): toggles pause, remembering the running tier and restoring it on resume. The button's own face is the state readout — a filled square while running, a > play glyph while paused — so this is a toggle under the toggle rule: clicking it while paused resumes. Its tooltip names the Space binding. No view or selection change.

**Reason to select.** The mouse-side pause: stop or restart time while the cursor is already in the chrome column.

### `canvas.pause_key` — Keyboard (mirrors the on-screen pause button).

**Press.** Press Space.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** Toggles pause. Running -> paused: the sim clock stops (orbits freeze, no economy ticks; the rate label reads Paused) and the tier you were at is remembered. Paused -> running: resumes at the remembered tier, not a fixed default. The on-screen pause button's glyph flips (filled square while running, > play glyph while paused) — the visible active state that makes this a toggle.

**Reason to select.** Stop time to read the world or line up decisions, then resume at exactly the pace you had.

### `canvas.select` — The primary canvas (Solar, Circumplanetary, or Planetary rung — whichever fills the window).

**Press.** Single left-click on an entity: a body on the Solar/Circumplanetary rungs, a TILE or marker on the Planetary surface. A LIVE BATTLE OUTRANKS ALL OF THEM (BL-469): if a fight stands in the clicked tile's province, the click selects the battle. UNDER A LENS THIS ALL CHANGES (BL-664, Ben 2026-08-28). A lens collapses selection to ONE TIER: the press resolves to the active lens's structure or to NOTHING, markers take no part ('markers do not outrank lenses'), and there is no repeat-click cycle. Corporation resolves the owner's tile group on this body, Company the same for a background firm, Resource the deposit, Market and Scarcity the catchment, Continent the plate. Population, Industry and Logistics draw a value field with no structure grain and are INERT to a press (Logistics alone still raises a hover card over its own nation's ground, BL-1353 (LP lens rework)) — a press does nothing and clears the Selection band to resting, as does a press on any ground the active lens has no answer for (unowned ground under Corporation, a tile without the selected resource under Resource). The national border band is NOT an exception: it is suppressed while any lens is up (Ben, 2026-08-28, reaffirmed 2026-09-07), and its hit corridor goes with it - the corridor is built in the same pass as the stroke, and a border that is invisible but still clickable is worse than either state. Everything above this sentence describes the canvas with NO lens active. ON THE PLAIN CANVAS a press on a built hex selects the TILE, never the building, whether the hex carries one building or several (Ben, 2026-10-13, BL-1312 (tile card split) round 2 - reversing the 2026-07-22 rule that a lone building owned its whole hex): the Selection band opens the tile's building grid, one press from any building on it. A unit counter still outranks the tile, and is ringed in the hover colour while the pointer is on it. A press on a counter of ONE unit opens that unit's card; on a counter of SEVERAL (the units of one owner on one tile) it opens the unit GROUP in the Selection band — one row per unit, a row press opens that unit's card, and the card's '< Group (N)' press returns to the group (Ben, 2026-10-27). A counter can overhang the hex below it; a press on it takes the counter, never a repeat-click step on the ground beneath. The press resolves in ground space, so at the one 22.5-degree camera angle (every rung, every lens) an off-centre press lands where hover points. ZOOMED OUT (the far map more than half faded in), a press on ground no counter answers selects the NATION holding that ground, not the tile; unclaimed ground still selects its tile, and with no lens the hover outline traces the whole hovered nation (Ben, 2026-11-20).

| Arg | Type | Meaning |
|---|---|---|
| `target` | `entity` | The entity under the cursor. WITH NO LENS ACTIVE, overlapping candidates resolve to one entity: the stack UNIT > TILE > body is walked most-specific first (a building hit resolves to its tile, BL-1312 round 2) (no market rung: the market-centre glyph and its hit zone retired (Ben, 2026-10-10: 'We should remove the HQ glyph and market center glyphs'), so a press on a market's centre tile resolves as any tile or building press, and a market is selected through the Market lens's catchment or from the Market ledger) (BL-575 put the unit marker ahead of the building — a unit standing on a built tile must be reachable on the FIRST click). A building draws NO marker (BL-1241: it is a structure baked into the ground); a press on its hex resolves to the TILE however many buildings stand there (BL-1312 round 2); hover still names the installation. The ground itself resolves to the TILE, which carries its province as a set of sections in the Selection element (BL-598 dissolved the separate province rung: a rung of its own selected the same ground twice). A unit counter is drawn once per (tile, owner) — the units of one owner standing on that tile (BL-1425) — and its lowest-id unit is what a press on it resolves to; with more than one unit there the Selection band shows the group rather than that unit's card. WATER IS GROUND FOR THIS PURPOSE (BL-785): a press on coastal water, a lake or open ocean resolves to that TILE like any other, and the Selection band's centre column answers OWNER and DOMAIN rather than the five ground sections — the owning nation on owned water, and the word 'Unowned' on water no nation holds (open ocean is unowned structurally). No deposit, workforce, population or building reading is offered there, because those questions are about ground. UNDER A LENS none of this stack applies; see the press field. |

**Valid when:**
- The app is in-game (not the main menu or New World wizard).
- The pointer is over the primary canvas, not over the minimap inset or any ImGui panel (panels capture the mouse).
- An entity is under the cursor (empty space is a different press — see canvas.deselect).

**Expected output.** selected_entity becomes the target and the Selection band (fixed strip at the bottom of the screen) appears or re-points, showing that kind's action and facts; a new selection resets any drill-down stack in the band. Nothing else changes: same rung, same pan, same zoom, active_body untouched, no lens change, the canvas is not re-skinned. A single click never navigates. BATTLE GRAIN (BL-469): when a live battle stands in the clicked tile's province the Selection element shows the BATTLE instead — the phase word, per-unit strength bars for both sides, and the withdrawal price with its base / per-round / pursuit terms separated, plus the 'Break off' press (see gameplay.withdraw_from_battle). Which battle, when several stand in one province: the acting corp's own first, then sorted (tile, attacker, defender) order. REPEAT-CLICK CYCLE, NO LENS ONLY (Ben 2026-08-21; cut to FOUR rungs by BL-598 and confined to the plain canvas by BL-664): clicking the same spot again walks BATTLE > UNIT > BUILDING > TILE, skipping any rung with nothing on it. The FIRST click on a built hex selects the TILE (BL-1312 round 2), so a repeat click is what reaches the building rung; the tile card's own building buttons reach any building in one press. On bare ground with no unit, no building and no battle exactly one rung is live, so a repeat click re-selects the same tile. UNDER A LENS a repeat press re-resolves to the same structure — one tier, and it does not move. A LENS PRESS MAY ALSO OPEN A LEDGER, because the lens that resolves the structure also routes it: Resource and Market and Scarcity open the Market ledger, Continent the History ledger (the Corporation and Company lenses, which routed to the corporations table and the Company ledger, retired with the firms - BL-1406).

**Reason to select.** Inspect a thing and surface its one primary move — an unsurveyed body's Survey section (how it is mapped), a tile's building grid and Construct door — without losing your current framing.

### `canvas.speed_buttons` — The five buttons labelled I, II, III, IV, V beside the pause button in the time panel's control row.

**Press.** Left-click a speed-tier button.

| Arg | Type | Meaning |
|---|---|---|
| `tier` | `int 1-5` | The clicked button: I = 0.25x, II = 1x, III = 5x, IV = 10x, V = 16x. The panel's rate label shows the multiplier. |

**Valid when:**
- The app is in-game.

**Expected output.** The sim runs at the clicked tier and that tier becomes the remembered resume tier; clicking a tier while paused resumes directly at it. The active tier is visibly highlighted, but the row is a single-select selector, NOT a toggle — re-clicking the active tier leaves the speed unchanged (it does not pause; the pause button/Space is the toggle). No view or selection change.

**Reason to select.** Set the sim pace by eye against the rate label — the mouse equivalent of the 1-5 keys.

### `canvas.speed_keys` — Keyboard (mirrors the on-screen speed buttons I-V).

**Press.** Press a digit 1-5.

| Arg | Type | Meaning |
|---|---|---|
| `tier` | `int 1-5` | Speed tier: 1 = I (0.25x), 2 = II (1x), 3 = III (5x), 4 = IV (10x), 5 = V (16x). |

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** The sim runs at the chosen tier's multiplier, and that tier becomes the remembered resume tier. Pressing a digit while paused unpauses directly to that tier. Pressing the digit of the already-active tier changes nothing — speed is a selector, not a toggle; pause (Space) is the toggle. No view or selection change.

**Reason to select.** Set the pace to the decision density: crawl at 0.25x through a delicate moment, run at 16x through quiet months.

### `canvas.tech_tree_key` — Keyboard.

**Press.** Press F9.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** Toggles the research panel (the same flag as nav rail slot 4). The research panel: the Digitisation tree drawn as three trees in a ring (Production, Network, State; three branches each and a fourth, Naval, in State; four cost rings inside out; no centre node) on the canvas, and in the fold-out column the seat's nation with its RP a month, RP in hand and held count, and its research queue with each entry's arrival month, Remove last and Clear - always shown while the seat's nation exists. A plain left click on a node makes it the research target: the queue is rebuilt with that node and its unheld requirements first and the old entries behind it (Ben, 2026-11-11). Shift + left click on a node adds it to the queue; shift-click on a queued node takes it off with the entries that need it. Every node, every requirement link (an AND link - a node with two or more requirement groups - in the accent), pick-one pairs outlined in red with a dashed tie, quests as amber diamonds, placeholders dashed and muted; held nodes green, queued nodes ringed with their queue position. Hovering a node opens the shared hover card: name, tier, ring, RP cost, exact advantage, "Requires: A + B" (groups joined by +, members by or), a quest's deed and the next-age branch it keys, a pair's sibling, and the node's state. Opening it closes any other ledger; pressing F9 again closes it (toggle rule). Sim, view, and selection untouched. BL-1613: the canvas carries an age switch (canvas.tech_tree_age_tab) between the Digitisation ring and the Early Space tree; the column adds an Early Space line (held count when the gate into space is met, else what the gate needs) and lists ONE queue - the Digitisation entries, then the Early Space tail behind them, numbered on, each with its arrival month.

**Reason to select.** Read which technologies the nation can reach and what each gives, click a node to research it next, and shift-click nodes to plan its research queue.

### `canvas.zoom_keys` — Keyboard.

**Press.** Press = (or +) to zoom in, - to zoom out.

| Arg | Type | Meaning |
|---|---|---|
| `direction` | `enum: in | out` | = / + zooms in one step; - zooms out one step. On the PLANETARY rung a step is one rung of the fixed x2 zoom ladder (matching the wheel; Ben, 2026-09-01); on the other rungs it is the continuous x1.1 factor. |

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.
- The current rung is not at its zoom bound in that direction.

**Expected output.** The view zooms about the canvas centre. On the Planetary rung a press lands on the next rung of the fixed x2 ladder (same ladder as the wheel; the baked ground reads the next level of the body's one master at once — detail does not change with zoom, only scale; the land is a 3D surface under a camera whose tilt follows the zoom; the drawn zoom glides to it over 0.18 s about the canvas centre, and under --verify lands at once, BL-1653); on the other rungs it is a continuous x1.1 change. No selection or lens state changes.

**Reason to select.** Zoom without the mouse — the keyboard leg of the pan/zoom pair for keyboard-only driving.

### `canvas.zoom_wheel` — The primary canvas (all three rungs).

**Press.** Scroll the mouse wheel (up = zoom in, down = zoom out).

| Arg | Type | Meaning |
|---|---|---|
| `direction` | `enum: in | out` | Wheel-up zooms in, wheel-down zooms out, one increment per notch. On the PLANETARY rung a notch steps a fixed x2 zoom ladder (5 rungs spanning the old continuous range; Ben, 2026-09-01) each rung reading one level of the body's one baked ground master; the Solar and Circumplanetary rungs stay continuous (x1.1 per notch). |

**Valid when:**
- The app is in-game.
- The pointer is over the primary canvas, not the minimap inset or an ImGui panel.
- The current rung is not already at its zoom bound in that direction (zoom is clamped per rung).

**Expected output.** The view zooms about the cursor (the point under the mouse stays fixed). On the Planetary rung the zoom lands on the next rung of the fixed x2 ladder and the baked ground reads that rung's level of the body's one master, final on arrival (every level is a downsample of the same 96 px/hex image, so detail does not change with zoom, only scale). The land is a 3D surface under a camera whose tilt follows the zoom, and a lens toggle never moves the map; fractional wheel deltas accumulate and a rung fires per whole notch, at most one rung per frame. The drawn zoom glides to the new rung over 0.18 s, holding the point under the cursor; the rung itself (the zoom state) changes at once, and under --verify the step is instant (BL-1653). On the Solar and Circumplanetary rungs zoom is continuous (x1.1 per notch), and those rungs too are drawn through a perspective camera whose tilt follows the zoom: straight down at zoom 0.35 and wider, 50 degrees from straight down at zoom 2.8 and closer (BL-1809); the plane point under the cursor stays under it across the zoom and the tilt it brings, and a rendered body grows with the square root of the zoom on Circumplanetary (up to 4x). The ceilings come close (BL-1823): Circumplanetary to zoom 16 (or max_moon_au / 0.15 where deeper), Solar to a framing 0.1 AU across the short edge (never less than 20x). Past each rung's CLOSE zoom (Circumplanetary 4; Solar a 1 AU framing) a fleet mark draws as its ships' 3D models (BL-1825) - pressed, hovered and right-clicked exactly as the mark - Solar bodies grow (up to 3x), and the engine bed is heard near a moving ship of the player's (BL-1824). No selection or lens state changes.

**Reason to select.** Move closer to or further from a specific spot — cursor anchoring means you aim the zoom at the thing you are interested in.

### `canvas.border_band_select` — The national border band on the Planetary canvas — plain-canvas chrome, not a lens, and suppressed while any lens is up. A nation's border is a hard edge only (Ben, 2026-10-10): an inset stroke in its muted identity colour on its own side of every boundary it holds, with no wash inside the territory.

**Press.** Single left-click on or beside the border stroke, on the boundary between two territories (or between a territory and unclaimed ground) — the stroke carries a click corridor wider than it is drawn.

**Valid when:**
- Planetary rung only; the band is a surface-canvas mark.
- The tile must be revealed — the band is gated on survey exactly as terrain is, so a boundary is never drawn through the mask.
- A marker under the pointer WINS: buildings and units outrank the band, because a marker is a specific thing the player aimed at. The band in turn outranks the ground it runs across.
- The clickable corridor is capped at 0.18 of the drawn hex radius, so at coarse zoom it narrows with the hex rather than swallowing it. The centre of a hex always selects the hex.

**Expected output.** The NATION is selected — `selection_kind` becomes `nation` and the Selection element shows its card, which is the route to a nation's ledger. The province mirror clears, as it does for every entity selection. Hovering the corridor names the nation at the cursor immediately, well short of the hover card's dwell delay, so the target is readable before the click commits.

**Reason to select.** This is the ONLY route to a nation. It replaced the Country lens, which used to own it: under that lens a hovered tile resolved to its owning nation. Ben, 2026-08-24 — 'National borders should not diffuse together, instead they should borders extending their colour inwards. With this, we can drop the nation lens' and, on what replaces the route, 'click the border itself'. The border is what carries the nation on screen now, so it is the thing that opens it.

### `canvas.designer_slot_pick` — The unit designer (full canvas): a slot's box, and the item list it opens beside it.

**Press.** Click a slot's box to open its item list (click it again to close the list). The list holds the slot's kit, base first: each row names the item, its stat change against the item the draft fits, its goods per unit, and - when your nation lacks its research node - a LOCKED badge with the node named. Click a live row to draft it. Hovering a row previews the design's stats and goods with it fitted.

| Arg | Type | Meaning |
|---|---|---|
| `slot` | `0-based slot index` | The box pressed. |
| `item` | `kit catalogue id` | The row pressed. |

**Valid when:**
- The designer is open on a class, and its close prompt is not up.
- A row is live when unit_design_check would apply it against the live design (the item is researched and not the live item), or when it is the live item and the draft has moved off it (picking it returns the slot to the live design). The draft's own item is disabled and badged 'Fitted'; the live item, when the draft differs, is badged 'Saved'. A locked row is disabled with 'Locked: needs research <node>'. Every later item is locked until its kit node is in the age tree.

**Expected output.** A pick DRAFTS (Ben, 2026-10-28, NR-1096): it changes only the open design's draft and issues nothing. The slot's box shows the drafted item, marked 'Changed' with an amber edge while it differs from the live design; the summary shows the draft's stats and goods; the Save row reads 'N slot(s) changed, not saved.' Picking the live item again clears that slot's change. The world is unchanged until canvas.designer_save.

**Reason to select.** Try kit in each slot of the classes you raise, weighing its stats against its goods, before saving the design.

### `canvas.designer_save` — The unit designer (full canvas): the Save design and Revert buttons under the summary, and the close prompt ('Unsaved changes to the <class> design' - Save / Discard / Keep editing) that a close with an unsaved draft raises.

**Press.** Click Save design to commit the draft, or Revert to drop it. Closing the designer (its class press - ledger.military_open_designer or ledger.selection_unit_type_designer -, its top-left return control, Esc, or opening another full-canvas view) while a slot is changed keeps it open and raises the prompt: Save commits and closes, Discard drops the draft and closes, Keep editing dismisses the prompt.

| Arg | Type | Meaning |
|---|---|---|
| `button` | `one of save, revert, prompt_save, prompt_discard, prompt_keep` | The button pressed. |

**Valid when:**
- The designer is open on a class.
- Save design and Revert are live only while at least one slot's draft differs from the live design, and not while the prompt is up.
- The prompt's buttons exist only while the prompt is up.

**Expected output.** Save issues gameplay.set_unit_design {order = class, recipe = slot, unit_type = item} once per changed slot at the frame's end through the player's seat, then drops the draft: the saved design is the class's live design at once (new hires are raised with it and buy its kit goods; units in the field keep their recorded design until refitted - gameplay.refit_unit to their own row). The designer then shows 'Saved: new units are raised with this design.', or 'Saved N of M changes; the rest were refused: <reason>.' Revert and Discard issue nothing; the boxes return to the live design. A refused slot stays in the draft, still marked Changed, with the message beside the Save row. The prompt's Discard, and its Save once every slot landed, carry the interrupted close on to where it was going (the ledger or card the designer was opened from, or the other view). A prompt Save with any refusal keeps the designer open on the refused slots.

**Reason to select.** Save once the draft is the design you want new hires raised to; Revert to abandon it.

### `canvas.front_select` — A front line on the Planetary canvas: the player nation's fronts, drawn along the shared hex edges between each span and the neighbour's ground, in the colour of the player's stance toward that neighbour (hostile red, neutral gold, friendly green), with the number of units assigned on a small plate at the span's middle edge. Plain canvas only, like the border band.

**Press.** Single left-click on the line. Hovering it first lights the line and names the front at the cursor (Front: <neighbour> - <N> tiles - <n> units).

**Valid when:**
- Planetary rung, no lens active (a lens owns the pointer, BL-664).
- A unit counter under the pointer WINS: the press takes the counter.
- The corridor is the edge's own half of the border corridor: 0.09 of the hex radius either side of the edge, 3 px minimum. Beyond it, on the nation's inset rule, the press takes the nation (canvas.border_band_select).
- Only the PLAYER nation's fronts are drawn; a rival's fronts have no line.

**Expected output.** The FRONT is selected - pointer_target().selection_kind becomes 'front' - and the Selection band shows the front card (neighbour, span, assigned units, Hold / Push). Every other selection channel clears. Nothing in the world changes.

**Reason to select.** The only route to a front: the card it opens is where its order is set and its assigned units are read back.

### `canvas.unit_right_click_move` — The Planetary canvas, with the player's own unit or unit group selected (BL-1443, tile contact orders; SELECTION.md § Right-click orders).

**Press.** Hover a land tile: it outlines green and the cursor line reads 'Right-click: move'. Right-click it. Every unit of the selection (one unit, or the whole group) is sent gameplay.march_unit to that tile, in ascending id; once a unit's march is accepted, a unit assigned to a front is then sent gameplay.assign_front with a null tile (unassigned) — a hand order overrides the front. A refused march leaves the unit on its front.

**Valid when:**
- The player's own unit is selected (its card), the group of the player's units on one tile (the unit group element), or a dragged group across tiles (canvas.unit_drag_select). A rival's unit or group, or no unit, orders nothing.
- The tile is land, and not the tile the units already stand on (water and the units' own tile show no outline and the press does nothing) - save BACK ABOARD (Ben, 2026-11-27): when every unit of the selection is in the surf of a landing, their own water outlines green, reads 'Right-click: break off, back aboard', and the press sends march_unit onto it.
- No other nation's units stand on the tile (else canvas.unit_right_click_attack).
- The March cell is not armed (an armed March pick takes the left-click instead).
- Placement mode and an armed road are off.
- The verb's own preconditions apply per unit (gameplay.march_unit); a refusal mutates nothing for that unit.

**Expected output.** Each unit's movement order is set toward the tile. Status line: 'N marching', 'N marching, M refused', or 'Can't march there.' when every unit was refused.

**Reason to select.** The quickest way to move a unit or a whole stack: point at the ground.

### `canvas.unit_right_click_attack` — The Planetary canvas, with the player's own unit or unit group selected, hovering another nation's stack (BL-1443; SELECTION.md § Right-click orders).

**Press.** Hover a tile another nation's units stand on. Toward a nation the player is hostile to, it outlines red with the battle glyph and the cursor line reads 'Right-click: attack <nation>'; right-click it to march every unit of the selection onto that tile — the attack (the world opens the battle on contact; there is no attack verb). Toward a nation the player is not hostile to it outlines orange and reads 'Right-click: declare hostility and attack <nation>'; the right-click opens the Diplomacy ledger's declaration against that nation (ledger.diplomacy_declare_open), with the attacked tile's province already chosen as a goal (its capital province when the stack stands off its own ground) and the attack attached, instead of sending anything.

**Valid when:**
- The player's own unit is selected (its card), or the group of the player's units on one tile (the unit group element). A rival's unit or group, or no unit, orders nothing.
- Another nation's units stand on the hovered land tile (one nation per tile, so the stack names one nation).
- The March cell is not armed; placement mode and an armed road are off.
- The march preconditions apply per unit (gameplay.march_unit).

**Expected output.** Hostile target: each unit marches onto the tile (a front-assigned unit is unassigned once its march is accepted). Status line: 'N attacking', 'N attacking, M refused', or 'Can't attack there.'. Not hostile: the declaration opens with the attack attached; its 'Declare' (ledger.diplomacy_declare) first checks every unit's march read-only (march_check, reading the nation as hostile already) and declares nothing if none would be accepted, then sends declare_war with the chosen goals (answer_war when that nation declared on the player and the player has not answered), then the marches, in one frame. Cancel or Escape sends nothing.

**Reason to select.** Attack an enemy stack directly from the map.

### `canvas.unit_press_marching` — The Planetary canvas: a marching unit's counter, drawn apart from its tile's stack on the hop it is walking (BL-1507; MILITARY.md § Land — on the canvas).

**Press.** Left-click the marching counter where it is drawn.

**Valid when:**
- A unit holds a march and is not held by a battle.
- No lens is active (under a lens a press resolves to the lens's structure).

**Expected output.** Selects that counter's lowest-id unit, with its card on the Selection band. The counter's units stand apart from the stack on the tile they are leaving. No world state changes.

**Reason to select.** Reach a unit already on the move, to redirect it.

### `canvas.battle_mark_press` — The Planetary canvas: a battle mark (two crossed blades on a dark disc) at the midpoint of the edge between the attacking stack's tile and the defended tile, one per live battle (BL-1750; SELECTION.md § The battle element, § The battle viewer). A white ring round it while its viewer is open.

**Press.** Left-click the mark. A second press on the same mark closes the viewer (the toggle rule).

**Valid when:**
- A battle is live on the active body.
- No lens is active, no construction tool or march pick is armed (those presses take their own branches first).
- Zoomed in to at least the unit counters' draw (a hex radius of 6 px).

**Expected output.** Selects the battle: its card (phase and both sides) on the Selection band. On a fight the player is in it also opens the battle viewer popup over the canvas (ui.battle_viewer), or closes it when it is already open on that fight. A rival-vs-rival mark opens the card alone, under its redaction, unless the spectator god view is on. No world state changes; the game does not pause.

**Reason to select.** See how a fight of yours is going, sub-unit by sub-unit, and how it got there, before deciding whether to stay.

### `canvas.battle_viewer_controls` — The battle viewer popup (BL-1750; SELECTION.md § The battle viewer): a header (province, ground, attack or defend, phase word, day n), the two sides' units as blocks of sub-unit tiles (yours left) as they stand today, and the timeline with both readiness curves over the whole fight and the dug-in days shaded. Live only (Ben, 2026-11-27): no scrub, step or play.

**Press.** Hover a sub-unit tile to name its unit, its index, its elements and its readiness. The close box closes the viewer.

**Valid when:**
- The viewer is open (canvas.battle_mark_press on a fight the player is in, or any fight under the spectator god view).

**Expected output.** View state only: a hover card on the tile. The viewer always shows the latest recorded day and redraws as each new day is fought; a sub-unit hit that day puffs smoke from its corner. The figures read each side's readiness and men lost today. After the battle concludes the viewer stays open on its last day, saying who holds the field, until closed. Nothing is sent to the world; the Withdraw press stays on the card.

**Reason to select.** Read how a fight stands sub-unit by sub-unit, and how it wore down to here, to judge whether staying in it is worth the men.

### `canvas.convoy_select` — The Planetary canvas: a convoy marker at a lane's head: a rectangle holding the convoy chevron in the owner's colour and the count of convoys on that tile, a lone convoy's reading 1; the press answers on the rectangle (BL-1506; Ben 2026-11-10; SELECTION.md § The convoy element).

**Press.** Left-click the marker. A repeat press on a marker holding several walks to the next.

**Valid when:**
- A convoy is in flight with a lane on the active body.
- The Trade Flow or Supply lens is active: convoy markers draw only under those two (BL-1729 (convoys on trade flow lens), Ben 2026-11-22), and there the press answers on the marker before the lens's own press.
- Another nation's convoy has a marker only on ground the player's vision lights.
- Zoomed in to at least the unit counters' draw (a hex radius of 6 px).

**Expected output.** Selects the convoy. The Selection band shows its card: the player's own (or under the spectator's god view) with cargo and quantity, owner, route and an arrival bar in months; another nation's with its owner and mode, and 'Its cargo and route are private.' A press elsewhere retires it, and it clears itself on arrival. No world state changes; a counter under the pointer outranks the marker.

**Reason to select.** See what a shipment on the map is carrying and when it lands.

### `canvas.unit_drag_select` — The Planetary canvas, with no lens and nothing armed (BL-1508; SELECTION.md § The dragged group).

**Press.** Press the left button on the canvas, drag past six pixels, release. Hold Shift at the press to add to the group held; a shift-press with no drag adds the counter under it.

**Valid when:**
- No lens is active.
- Placement mode, an armed road, the armed March pick and an open declaration are off: each takes the press itself.
- At least one of the player's counters lies inside the box (a drag over nothing of the player's leaves what the press selected).

**Expected output.** The player's own units inside the box become the selection: two or more show the unit group element with the number of tiles they span, and their counters carry the selection outline. One is that unit's card. A rival's units are never gathered. canvas.unit_right_click_move, canvas.unit_right_click_attack and the group card's Assign to front then act on every unit in it. Any plain press retires the group; a group row opens one unit and its '< Group' press returns. No world state changes.

**Reason to select.** Order a line of units across tiles in one gesture.

### `canvas.air_designer_slot_pick` — The unit designer opened on an air class (full canvas; the same designer as the land classes', with the slots Airframe, Armament and Avionics): a slot's box, and the item list it opens beside it.

**Press.** Click a slot's box to open its list (click it again to close it). The list holds the slot's air kit, base first: each row names the item, its stat change against the item the draft fits, its goods per wing, and - when your nation lacks its research node - a LOCKED badge naming the node. Click a live row to draft it. Hovering a row previews the design's numbers with it fitted.

| Arg | Type | Meaning |
|---|---|---|
| `slot` | `0 airframe, 1 armament, 2 avionics` | The box pressed. |
| `item` | `air kit catalogue id` | The row pressed. |

**Valid when:**
- The designer is open on an air class, and its close prompt is not up.
- A row is live when air_design_check would apply it against the live design (researched and not the live item), or when it is the live item and the draft has moved off it (picking it returns the slot to the live design). The draft's own item is disabled and badged 'Fitted'; the live item, when the draft differs, is badged 'Saved'. A locked row is disabled with 'Locked: needs research <node>'. The air kit's research nodes are not in the age tree yet, so every later item reads locked.

**Expected output.** A pick DRAFTS (NR-1096, the land designer's rule): it changes only the open design's draft and issues nothing. The box shows the drafted item, marked 'Changed' with an amber edge; the summary shows the draft's HP, air attack, soft and hard attack, strategic, recon and range and its kit goods per wing; the Save row reads 'N slot(s) changed, not saved.' The world is unchanged until canvas.air_designer_save.

**Reason to select.** Try air kit in each slot, weighing its numbers against its goods, before saving the design.

### `canvas.air_designer_save` — The unit designer opened on an air class: the Save design and Revert buttons under the summary, and the close prompt ('Unsaved changes to the <class> design' - Save / Discard / Keep editing) a close with an unsaved draft raises. One draft at a time across land and air: opening the other theatre's designer is a close like any other.

**Press.** Click Save design to commit the draft, or Revert to drop it. Closing the designer (its class press - ledger.military_open_air_designer -, its top-left return control, Esc, or opening another full-canvas view, a land class's designer included) while a slot is changed keeps it open and raises the prompt: Save commits and closes, Discard drops the draft and closes, Keep editing dismisses the prompt.

| Arg | Type | Meaning |
|---|---|---|
| `button` | `one of save, revert, prompt_save, prompt_discard, prompt_keep` | The button pressed. |

**Valid when:**
- The designer is open on an air class.
- Save design and Revert are live only while at least one slot's draft differs from the live design, and not while the prompt is up.
- The prompt's buttons exist only while the prompt is up.

**Expected output.** Save issues gameplay.set_air_design {order = air class, recipe = slot, unit_type = air kit item} once per changed slot at the frame's end through the player's seat, then drops the draft: the saved design is the class's live design at once - the next wing hired of the class records it and buys its kit goods; wings already flying keep the design they were raised to. The designer then shows 'Saved: new wings are raised with this design.', or 'Saved N of M changes; the rest were refused: <reason>.' A refused slot stays in the draft, still marked Changed, with the message beside the Save row; a prompt Save with any refusal keeps the designer open on it. Revert and Discard issue nothing.

**Reason to select.** Save once the draft is the air design you want new wings raised to; Revert to abandon it.

### `canvas.wing_select` — Planetary canvas: the wing marker - a round plate with the aircraft, at the upper right of the hex of each of your airbases that bases a wing, with the number of wings based there when more than one.

**Press.** Left-click the marker. A repeat click walks to the next wing based at that airbase, in id order, and wraps. The hover card names the wing the press would select.

| Arg | Type | Meaning |
|---|---|---|
| `airbase tile` | `tile on the canvas` | The marker pressed. |

**Valid when:**
- Plain canvas (no lens); the hex drawn at a radius of 6 px or more.
- Only your own wings draw a marker: a wing never stands on a tile, and a rival's air is not on the ground to be seen.

**Expected output.** Selects the wing: its card on the Selection band, its provinces outlined on the canvas, its marker ringed. No world change.

**Reason to select.** Pick up a wing from the map at the airbase it flies from.

### `canvas.wing_assign_province` — Planetary canvas with one of your wings selected: the hovered hex is outlined in the air colour with a line at the cursor saying what a right-click would do, or in red with why it is refused.

**Press.** Right-click a tile: its province is added to the wing's provinces on the wing's current mission (the one it flies, or the one its card holds while it flies none).

| Arg | Type | Meaning |
|---|---|---|
| `province` | `the province of the right-clicked tile` | Appended to the wing's list. |

**Valid when:**
- Your own wing is selected; no construction or road tool is armed, no march pick is armed, no lens is on.
- The hover line reads from air_mission_check, so it cannot disagree with the press. It refuses - and the right-click does nothing - when: the card holds no mission ('Choose the wing's mission on its card first'); the province is already assigned; eight are already assigned ('Eight provinces already assigned: remove one on the wing card'); the province is out of range ('Out of range: <place> is N tiles away, range R' - the straight-line distance from the airbase to the province's nearest tile against the class's range plus its kit); or the mission is STRATEGIC bombing and the province is not held by a nation you are hostile to ('Strategic bombing only over a nation you are hostile to: <place> is not'). Tactical bombing, superiority and recon may be assigned over any province in range, your own included: tactical bombing's hostility rule is on its targets, not the ground.

**Expected output.** Issues gameplay.assign_air_mission {subject = wing, order = mission, provinces = the wing's list plus this one} at the frame's end through the player's seat. The wing card's list grows and the province is outlined; the card shows 'Mission assigned.', or the seam's refusal: 'Out of range.', 'Strategic bombing only over a nation you are hostile to.', 'Nothing to change.' or 'The wing can't fly that.'.

**Reason to select.** Send a wing where it is needed: over a front for superiority, over an enemy's units or industry to bomb, over ground you want spotted.

### `canvas.diplomacy_goal_pick` — The Planetary canvas while the Diplomacy ledger's declaration (or answer) is open: the target's provinces outlined orange, chosen goals red and thicker. A mode of the declaration, not a lens.

**Press.** Hover one of the outlined provinces (the cursor line reads 'Click: make this province a goal', 'Click: remove this goal', or 'Three goals already: remove one first') and left-click it.

| Arg | Type | Meaning |
|---|---|---|
| `province` | `the clicked province` | A province the target owns, its capital included. |

**Valid when:**
- The declaration or the answer picker is open.
- The clicked province is one of the target's (any other click falls through to ordinary selection and leaves the declaration open).

**Expected output.** Toggles the province as a goal, at most three; the click is consumed (no selection). The declaration's goal list, justifications and price update on the next frame. Nothing is sent.

**Reason to select.** Name the ground the war is for: the goals are what the war score counts and what a peace can cede.

### `canvas.tech_tree_age_tab` — The research canvas's age switch: two tabs top-right, 'Digitisation' and 'Early Space' (read 'Early Space (locked)' while the gate into space is unmet).

**Press.** Click a tab. Clicking the tab already shown closes the research panel (the toggle rule: re-clicking the active sub-view tab closes it).

| Arg | Type | Meaning |
|---|---|---|
| `age` | `one of Digitisation | Early Space` | Which age's tree the canvas draws. |

**Valid when:**
- The research panel is open (nav slot 4 or F9).

**Expected output.** Digitisation: the ring (as canvas.tech_tree_key describes). Early Space: the next age's tree on the same ring (Ben, 2026-12-10), its three branches (In-Situ Propellant at the top, Interplanetary Convoys, Space Force) as wedges round the centre with depth running outward, the same glyphs, links, basin and press idiom as the Digitisation ring; each branch's header on the rim names its branch and what keys it ('Keyed: <node> held' in green, or 'Needs <node>' in red). Before the gate into space is met every node draws locked and the caption reads 'Locked: the gate into space needs ...' naming the missing conditions (Rocketry; a staffed Launchpad on the home body; propellant on a home-body market's shelf); the tree stays readable by hover. The camera resets on a switch. Sim untouched.

**Reason to select.** Read the next age: what reaching space opens, what keys each branch, and whether the gate is met.

### `canvas.space_fleet_select` — The Circumplanetary canvas (primary view only): a fleet mark - a pointed hull in its owner nation's colour carrying the lead unit's hull mark, the fleet's size as a badge - one per nation per node, riding the node's orbit (its ring, or the halo round an L-point's diamond) and advancing along it with the sim date, the target following the mark; a unit in transit on a dashed segment from the node it left to its destination, at its share of the way. The Solar canvas (primary view only): one mark per nation per body at the body's upper left, and an inter-body move on a segment between the two bodies (CIRCUMPLANETARY.md, SOLAR.md § Space fleets).

**Press.** Hover a fleet mark for its card; left-click it to select its lead unit (the lowest id). A fleet mark wins the pointer over a satellite or station, which wins over a body.

| Arg | Type | Meaning |
|---|---|---|
| `unit` | `entity_id` | The lead unit of the fleet under the pointer: the lowest id of one nation's units at that node (or travelling together). |

**Valid when:**
- In-game with the Circumplanetary or Solar rung primary.
- Every nation's space units draw, the player's and rivals' alike.

**Expected output.** Hover: the shared hover card - the hull ('Frigate'), the owner nation in its colour, the node (or the node it left and the one it is bound for, with the days to go), the delta-v budget against its capacity, propellant, hull points, cargo, firepower and armour, and a standing bombard order. Press: the lead unit becomes the selection and its mark is ringed. A fleet of more than one opens the FLEET CARD (SELECTION.md § The space-unit element): a header (the lead's hull, the owner, 'N ships', the node or the transit, and '>' go to the body's Circumplanetary rung); the fleet mark drawn large; the fleet's stat grid, each stat its mean with its range beneath; one row per ship with a tick box, its hull, its delta-v as a bar against a full tank, propellant, hull points and cargo - a row's name opens that ship's own card, whose '< Fleet' press leads back; and, for the player's own fleet, the orders column, which applies to the ticked ships or to the whole fleet when none is ticked. A single ship's own card (or a fleet of one) takes the same frame over its one ship: the header with its state (and '< Fleet' when opened from a fleet), its mark drawn large, its own stat grid, its row with no tick box, the modules it is fitted with and the kit each is raised from, and its orders column. No world change.

**Reason to select.** See whose ships are where, how far each can still go, and pick one up to order it.

### `canvas.ship_select` — Planetary canvas: the ship marker - a diamond with the class's silhouette in its owner's colour, on each water tile holding a ship you can see, with the number there when more than one.

**Press.** Left-click the marker. A repeat click walks to the next ship on the tile, in id order, and wraps.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `tile on the canvas` | The marker pressed. |

**Valid when:**
- The hex surveyed and drawn at a radius of 6 px or more. Your own ships always; another nation's only on a day your side finds it, or on water it holds.

**Expected output.** Selects the ship: its card on the Selection band. A rival's shows its class and owner only. No world change.

**Reason to select.** Pick up a ship from the map, or see what a found ship is.

### `canvas.ship_order` — Planetary canvas with one of your ships selected: the hovered hex is outlined in the sea colour with a line at the cursor saying what a right-click would do, or in red with why it is refused.

**Press.** Right-click. A warship: water, adding its sea province on its current mission. A transport: land, ordering its landing on that tile.

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `the right-clicked tile` | Its sea province joins the zone, or it is where the landing goes. |

**Valid when:**
- Your own ship is selected; no construction or road tool is armed, no march pick is armed, no lens is on.
- The line reads sea_mission_check and land_units_check, so it cannot disagree with the press. A warship over land and a transport over water say nothing and the press does nothing.
- A warship refuses with no mission held, a province already assigned, eight assigned, out of range, or a blockade away from a hostile port's mouth. A transport refuses with nothing aboard, ground it may not land on, or a unit aboard that cannot stand there.

**Expected output.** Issues gameplay.assign_sea_mission with the whole list, or gameplay.land_units, at the frame's end through the seam.

**Reason to select.** Send a ship to work water, or put an army ashore.

---

## Lenses — re-skinning the map to answer a question

### `lens.clear` — Minimap lens bar — the glyph of whichever lens is currently active (shown highlighted)

**Press.** Single left-click on the currently-active (highlighted) lens glyph. This is the family's one toggle behaviour, stated here once: the strip is single-select with a null state, so re-selecting the active lens clears to no-lens (overlay_mode::none). Each lens entry references this. A lens armed by the keyboard cycle while its glyph is not on the current rung's strip is cleared via the cycle or the clear hotkey (controls family).

**Valid when:**
- A bar lens must currently be active — with no lens active there is no highlighted glyph and this press does not exist.
- Selecting a different lens is an ordinary switch, not a clear; only re-clicking the active one clears.
- Every built lens has a glyph on at least one rung's strip (Ben, 2026-10-07). The minimap lens strip is keyed on the canvas rung (LENSES.md § The strip rotates with the rung): Planetary carries Resource, Market, Scarcity, Population, Continent, Logistics, Trade flow, Nations; Circumplanetary and Solar Supply, Survey. Opportunity, Production, Country, Corporation, Company, Industry, Reach and Supply-routes (the last two Ben, 2026-12-03, NR-1300) were strip lenses until retired; a press on any of them no longer exists.

**Expected output.** The canvas returns to plain terrain (overlay_mode::none) — the state the campaign opens in. All lens tints, marks, and keys disappear. Always-on chrome survives, now at FULL strength rather than the 0.45 a lens attenuates it to (BL-520): the substrate grain and cover pattern that texture the ground, selection outlines and unit markers are not lens-dependent. The plain canvas does NOT mark the player's own buildings (Ben, 2026-10-24): no identity wash and no outline - the home-cluster ring draws under a lens only. EVERY NATION'S CAPITAL carries a filled five-point star in its nation's identity colour, the player's 1.3x larger inside a pale ring (Ben, 2026-10-25; PLANETARY.md § The capital star) - the star also shows under every lens except Resource, Continent and Population. No HQ star and no market-centre marker draw on this canvas (Ben, 2026-10-10: 'We should remove the HQ glyph and market center glyphs'). Pointer clicks revert to resolving the lowest drawn entity (marker, else tile), routing to the Tile Ledger.

**Reason to select.** Return to the unskinned terrain read — when the current lens's tint is obscuring terrain, markers, or colours you need, or when a plain click should select the thing under the pointer rather than the lens's unit of meaning.

### `lens.continent` — Minimap lens bar, Planetary rung, slot 8 (the two-interlocking-plates-split-by-a-diagonal-seam glyph)

**Press.** Single left-click on the Continent glyph in the lens bar.

**Valid when:**
- Always pressable; Planetary-only.
- Needs the active body's generation-report plate record (matched by body name); a body with no record gets an honest 'no plate record' key instead of a tint.
- Re-clicking while active clears the lens (see lens.clear).

**Expected output.** Each tectonic plate tints a categorical colour from a dedicated ten-colour earthy table at 0.80 opacity (deliberately not the nation wheel — plates are substrate, not identity). Boundary tiles — any neighbour on another plate — get a separate white lift at 0.45, so plate seams read pale. The key explains that pale tiles are boundaries and reports the plate count; a stagnant-lid body says 'one immobile plate' rather than drawing a meaningless single tint. Terrain texture (BL-520) survives this lens at 0.45 strength, with each mark's ink derived from the tile's own lens-tinted fill — so it reads as shading on the lens colour, never as a second, competing colour. HOVER AND SELECTION (BL-660, 2026-08-28): hovering lights the whole tectonic PLATE under the pointer, and clicking selects it and opens the History Ledger. Like the deposit, a plate is not an entity — it travels in ui_state::selected_plate. The History ledger's dedicated tectonic section, describing that plate's convergent (collision) and divergent (rift) boundaries, is BL-660's second half and is NOT yet built: the click currently opens the ledger without aiming it. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Why is the land shaped like that? Shows the plates that drifted the terrain into place, and above all where they meet — the seams the mountain ranges, rifts, and boundary-formed deposits came from. Honestly informational/orientational: it explains the map rather than driving an economic decision.

### `lens.nations` — Minimap lens strip, Planetary rung, last slot (the shield glyph, icons::country).

**Press.** Single left-click on the Nations (shield) glyph in the lens strip, or cycle with L / Shift+L until Nations is active.

**Valid when:**
- The app is in-game on a body surface; the glyph is on the Planetary strip only.
- Re-clicking while active clears the lens (see lens.clear).

**Expected output.** Every tile a nation owns (world::tile_to_nation) is filled in that nation's identity colour (palette::nation_colour) — the one pinned per-world table the national border band, the seat map and every nation swatch also read. Unowned ground and open ocean take no fill. No two bordering nations share a similar colour: at Begin and on load a deterministic pass re-slots the smaller of any two bordering nations closer than palette::nation_min_colour_distance (CIE76 delta-E 20). The national border band is suppressed under this lens like every lens; the plain map keeps it. The key lists each nation holding ground on the active body with its swatch. SELECTION: a press anywhere on a nation's territory selects that nation (structure_kind::nation — the same selection a press on its border band makes on the plain map); a press on unowned ground or ocean selects nothing.

**Reason to select.** Whose ground is this, all of it at once — the map-wide answer the border band gives one edge at a time. Use it to read the political map before expanding, trading across a border, or choosing whom to court.

### `lens.good_selector` — The lens chrome region — the minimap's header, top right (BL-602). One region hosts the selector and whichever key the active lens draws; the selector sits directly above that key while the Market or Scarcity lens is active. One shared combo bound to a single shared lens_resource value, not two separate controls. The Resource lens does NOT use it: it has its own toggled checklist (lens.resource_toggle). It is NOT on the minimap's lens bar, which carries glyphs only.

**Press.** Open the combo in the lens legend and pick a good from the list.

| Arg | Type | Meaning |
|---|---|---|
| `good` | `resource name` | The good the active lens interrogates: which good the Market legend names (Market), whose shortfall tints the catchments (Scarcity). |

**Valid when:**
- The Market or Scarcity lens must be active — the combo only exists inside those lenses' chrome.
- This is a cross-cutting selector, exempt from the toggle rule: it switches a target rather than expressing an active state, so re-picking the current good is a no-op, not a clear.

**Expected output.** The active lens's surface re-skins immediately for the newly selected good — new highlighted price row (Market) or new shortfall blocks (Scarcity) — and the legend swatch/name update. The lens itself stays active. Because the value is shared, switching between the two lenses carries the same good across.

**Reason to select.** Change the question's subject without changing the question: which good is this market pricing high, what is each market short of — by flipping the good while the lens holds.

### `lens.key_toggle` — The lens chrome region's header bar — the minimap's header, top right (BL-602). The bar carries a caret, the key's title, and its row count, e.g. '^ Countries (44)'. Its foot rests on the minimap's top edge and stays there whether the list is open or shut.

**Press.** Single left-click anywhere on the header bar. Only the COUNT-DRIVEN keys have one — Market and Nations, whose row list grows with the world. The fixed-height gradient keys (Resource, Scarcity, Population, Continent) have nothing to overflow and draw open, so they carry no toggle.

**Valid when:**
- Market or Nations must be active — with no lens, or with a gradient-key lens, there is no header bar to press.
- Collapsed by default on every lens switch, so changing lens never throws a forty-row list across the column.
- Toggle rule: the bar shows its own open/shut state, so pressing it while open closes it.

**Expected output.** The row list opens UPWARD out of the minimap's header, filling the right chrome column and stopping one margin below the time panel; a list longer than that space scrolls inside the box (wheel or drag) rather than overrunning it. Long labels wrap rather than widening the box. The header bar itself does not move — that is why the body grows upward from it — so the second press lands on the same pixels as the first. The press does NOT reach the canvas behind the region: the selection is unchanged by opening or closing a key.

**Reason to select.** Read the lens's colour code by name — which nation is which tint, which market is which catchment. The collapsed header already reports how many rows are hiding, so open it when the count itself is not the answer you wanted.

### `lens.market` — Minimap lens strip — Planetary rung slot 2, Circumplanetary rung slot 1, Solar rung slot 1 — the three-ascending-vertical-bars glyph (icons::market).

**Press.** Single left-click on the Market glyph in the lens bar.

| Arg | Type | Meaning |
|---|---|---|
| `good` | `resource name (optional)` | The good the Planetary legend's selector names (lens.good_selector). The catchment tint itself is per-market, not per-good. The space rungs carry no Market lens (BL-1808). |

**Valid when:**
- Always pressable. Surfaces on all three rungs.
- Prices must have resolved (the economy has ticked) for the strip to show meaningful numbers.
- Re-clicking while active clears the lens (see lens.clear).

**Expected output.** Planetary: a catchment tint — one colour per market, so market boundaries read as colour boundaries — with a city-name swatch key and the shared good selector in the legend. Circumplanetary and Solar: nothing; Market left the space strips (Ben, 2026-12-03; BL-1808). Terrain shows through the tint. A press on a catchment selects its MARKET and opens the Market ledger aimed at it (BL-664, one tier under a lens; markers take no part) - this is how a market is selected from the map, since the plain canvas carries no market-centre glyph or hit zone (Ben, 2026-10-10: 'We should remove the HQ glyph and market center glyphs'). Ground in no catchment answers nothing. Terrain texture (BL-520) survives this lens at 0.45 strength, with each mark's ink derived from the tile's own lens-tinted fill — so it reads as shading on the lens colour, never as a second, competing colour. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Which market does a tile clear against, and where do market boundaries fall? Decide which catchment to build in (your output sells to the nearest centre) and read per-body prices on the Circumplanetary rung to pick where a good is dear enough to sell.

### `lens.population` — Minimap lens bar, Planetary rung, slot 7 (the small figure glyph: round head over tapered torso)

**Press.** Single left-click on the Population glyph in the lens bar.

**Valid when:**
- Always pressable; Planetary-only. No selector — a whole-body surface with no per-good pick.
- Re-clicking while active clears the lens (see lens.clear).

**Expected output.** Every buildable tile gets a small per-tile red-to-green value mark keyed by workforce efficiency — the same habitability-to-labour curve the economy applies (full 1.0x efficiency at habitability >= 0.6, ramping down to 0.5x at habitability 0). Tiles keep their terrain hue; the marks carry the signal. A gradient key labelled 'Workforce efficiency' labels the bar's ends 'low' and 'high' (the underlying curve spans 0.5x to 1.0x, but the key does not print the numbers). Note: this is the labour consequence, not raw habitability, and not population density (that lives on the population-centre markers). Terrain texture (BL-520) survives this lens at 0.45 strength, with each mark's ink derived from the tile's own lens-tinted fill — so it reads as shading on the lens colour, never as a second, competing colour. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Where does labour run at full efficiency? Site buildings where the marks read green (habitability >= 0.6 = full workforce), because the same wages buy less output on the red end. The siting complement to Resource's material read.

### `lens.resource` — Minimap lens bar, slot 3 (the three-stacked-strata glyph)

**Press.** Single left-click on the Resource glyph in the lens bar.

| Arg | Type | Meaning |
|---|---|---|
| `resources` | `set of resource names (optional)` | The extractable goods whose deposits the lens draws — up to six at once. Set via the lens's own checklist in the on-canvas legend (lens.resource_toggle), not on this press; the lens opens showing the current toggled set. |

**Valid when:**
- Always pressable; Planetary-only. No simulation dependency — deposit data exists from tile generation, so it works from turn one.
- Re-clicking while active clears the lens (see lens.clear).

**Expected output.** Ground without a toggled good takes a white wash that keeps a ghost of its terrain (off-white on land, pale blue-grey on water so the coastline survives), and the intra-body activity fog is lifted (a deposit is survey knowledge); unsurveyed ground stays masked. Every surveyed tile carrying one toggled good fills solid with that good's identity colour, and each deposit blob is ringed with a dark outline on sides facing ground with no toggled good — the shape of the deposit, not a magnitude gradient. A tile carrying two or more toggled goods splits into equal pie wedges from the hex centre, one per good in toggle order (below the coarse level of detail it shows the first). The key — in the lens chrome region, the minimap's header at top right — is a search box over a checklist of the extractable goods present on this body, with a '(n/6)' count; a checked row shows its swatch. Deposit magnitude lives in tile detail and the hover card, which lists each toggled good on the tile with its richness. HOVER AND SELECTION (BL-659; split rule Ben 2026-10-04): the pointer resolves to the wedge under it, and hovering lights every tile carrying that good on this body. Clicking selects that deposit and opens the Market Ledger on its Prices view, aimed at that resource. The deposit is not an entity: it travels in ui_state::selected_deposit_resource, not selected_entity. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Where can chosen goods be extracted, and where do they coincide? The pre-economy siting lens: toggle iron and coal and read where they share ground before placing extraction. Answers 'where is the iron' by shape; how rich each tile is comes from hovering or clicking it.

### `lens.resource_toggle` — The Resource lens's key in the lens chrome region — the minimap's header, top right: a search box over a checklist of the extractable goods present on the active body.

**Press.** Type in the search box to filter the checklist by name; tick or untick a row's checkbox to add or remove that good.

| Arg | Type | Meaning |
|---|---|---|
| `good` | `resource name (extractable, present on this body)` | The good to toggle in or out of the Resource lens's drawn set. |

**Valid when:**
- The Resource lens must be active — the checklist only exists inside its chrome.
- Only extractable goods with a deposit somewhere on the active body are listed; a manufactured good is never on a body's surface and is not offered.
- At most six goods may be toggled at once (one per hex edge). When six are on, the unchecked rows are greyed and cannot be ticked.
- A toggle under the toggle rule: ticking a checked row unticks it.

**Expected output.** The map re-draws for the new set at once: the good's deposits gain or lose their colour, and tiles shared with other toggled goods re-split into equal pie wedges. The header count '(n/6)' updates.

**Reason to select.** Compare or overlay deposits: see where two inputs to one recipe sit together, or narrow the map back to one good, without leaving the lens.

### `lens.scarcity` — Minimap lens strip — Planetary rung slot 3, Circumplanetary rung slot 2, Solar rung slot 2 — the hollow downward-triangle glyph (icons::scarcity).

**Press.** Single left-click on the Scarcity glyph in the lens strip, or cycle with L / Shift+L (those hotkeys are catalogued in the controls family).

| Arg | Type | Meaning |
|---|---|---|
| `resource` | `resource name (optional)` | The good whose shortfall is shown — scarcity of what? Set via the shared good selector (lens.good_selector), which appears in the on-canvas legend once the lens is active. |

**Valid when:**
- Planetary per-market shortfall blocks; nothing on the Circumplanetary and Solar rungs (BL-1808). The economy must have ticked so market supply/demand arrays are populated.
- Re-clicking while active clears the lens (see lens.clear); the keyboard cycle (L / Shift+L) also reaches it from any rung.

**Expected output.** A market-level field, not per-tile: every tile in a market's catchment reads as one solid block, composited toward a hot red hue at opacity proportional to that market's supply shortfall of the selected good (max(0, demand - supply), normalised to the body's worst market). A met market keeps plain terrain; a short one reads hot. With one market per body the whole body is a single block — honest to the market structure. On the Circumplanetary and Solar rungs: a hot red halo round every body whose markets fell short of the selected good, sized and strengthened by its shortfall against the worst body shown, with a 'short' tag and the figure; a calm ring and a 'met' tag on a body whose markets were met. On the Circumplanetary and Solar rungs every space lens also names what it shows in a caption at the canvas's left edge, saying so honestly when there is nothing (LENSES.md § The space rungs' answers). Planetary: an abundant-to-scarce key plus the selected resource's swatch and the shared selector. A press on a catchment selects its MARKET and opens the Market ledger aimed at it (BL-664, one tier under a lens; markers take no part) - this is how a market is selected from the map, since the plain canvas carries no market-centre glyph or hit zone (Ben, 2026-10-10: 'We should remove the HQ glyph and market center glyphs'). Ground in no catchment answers nothing. Terrain texture (BL-520) survives this lens at 0.45 strength, with each mark's ink derived from the tile's own lens-tinted fill — so it reads as shading on the lens colour, never as a second, competing colour. BEING RE-MADE (BL-662, Ben 2026-08-28): the lens keeps the name Scarcity, is re-cut to tint MARKETS, takes the retired Opportunity lens's glyph, and will route to a new Market-ledger sub-view. Until that re-cut, the lens is the per-market shortfall field described above. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Where did demand outrun supply for a chosen good last tick? The inverse of the Resource lens — gaps, not concentrations. Pick a good you can produce and find the hot markets: that is where to sell into or build supply for.

### `lens.supply` — Minimap lens strip — Circumplanetary rung slot 1 and Solar rung slot 1 — the two-parallel-lines glyph (icons::supply); its tooltip reads 'Supply routes'.

**Press.** Single left-click on the Supply routes glyph in the lens strip, or cycle with L / Shift+L.

**Valid when:**
- Surfaces on all three canvases (its glyph sits on the Solar and Circumplanetary strips; Planetary by the keyboard cycle). On the space rungs it is the only view of space traffic: with it off, the Solar and Circumplanetary canvases draw no convoy line, standing lane, trade corridor or convoy badge (Ben, 2026-12-03; BL-1808).
- Shows the player's convoys only; with none in flight the space rungs' caption says so.
- Re-clicking while active clears the lens (see lens.clear); the keyboard cycle (L / Shift+L) also reaches it from any rung.

**Expected output.** Solar: a route line per player convoy in transit between bodies, with a dot at its share of the way, and every standing lane of the player's as the trade corridor plus a line weighted by its convoys (log-scaled, capped), fresh lanes blue, cold ones grey, the convoy count tagged at the midpoint. Circumplanetary: a convoy-count badge beside each body's label. On both space rungs, every player rocket and Lander in flight: the lane it flies between the two low orbits, a chevron toward where it goes (fainter on the way home), and a mark on its hop with a cargo tag, or 'N rockets' where several stand at one spot. Hovering a mark opens its card: cargo, from, to, the day it lands, or why it waits (canvas.hover_rocket). On the Circumplanetary and Solar rungs the lens names what it shows in a caption at the canvas's left edge headed 'Supply routes', counting rockets in flight (and on Solar the standing lanes), saying so honestly when there is nothing (LENSES.md § The space rungs' answers). Planetary: a convoy glyph on the active body's tiles while a player convoy touches them. Lines and badges use a single neutral logistics hue — flow, not ownership. Tiles are not re-tinted; supply annotates, it does not re-skin terrain. The throughput scale-key is still owed. Terrain texture (BL-520) survives this lens at 0.45 strength, with each mark's ink derived from the tile's own lens-tinted fill — so it reads as shading on the lens colour, never as a second, competing colour. National borders are NOT drawn while any lens is active (2026-08-28) — the inset border stroke is suppressed, and the border's click corridor goes with it. The plain canvas is the only place the national read appears.

**Reason to select.** Where are my goods moving right now, and along which standing lanes? Verify dispatched convoys are actually in flight and see the live shape of your logistics; on the Solar rung the carved lanes and their traffic weight draw beside them. In space this is the one view of traffic: the canvases do not draw convoys without it.

### `lens.throughput` — Minimap lens strip, Planetary rung, slot 6 (draw_overlay_controls, src/ui/overlay.cpp): the LOGISTICS lens (named Logistics, Ben 2026-10-24; the action id and overlay_mode::throughput keep the old name, and a verify script arms it as "logistics" or "throughput"). Its glyph is a TRUCK in profile (icons::throughput).

**Press.** Click the truck glyph on the lens strip, or cycle with L / Shift+L (Trade-flow is the LAST lens in the family, so one Shift+L from no lens lands on Trade-flow, not Logistics). Re-clicking the active glyph clears to overlay_mode::none, per the strip toggle rule. Planetary rung only.

**Valid when:**
- Planetary only.
- The lens is player-facing (BL-1353 (LP lens rework)): it colours, rings and hovers only the PLAYER'S OWN NATION's roads, truck depots, railway stations and ports; a rival's network and ground are not drawn, and a city is never a mark. With no depot, station or port of the nation on the body the key's ring row says so.
- BL-1843 (LP cost model; LOGISTICS.md § Logistic Points): Logistic Points are a credit BILL, not a pool. The road colour reads the bill's own depot cover (build_lp_cover: each running truck depot covers the road tiles within 6 steps along the road, +50% a level, summed per tile); the key's bill reads the last economy tick's bill rows (the report's logistic_points.buildings: need = planned credits, granted = charged). Before the first economy tick the key says the bill is not drawn yet.
- Re-clicking while active clears the lens (see lens.clear); the keyboard cycle (L / Shift+L) also reaches it from any rung.

**Expected output.** Over the Planetary surface, for the PLAYER NATION ONLY (a rival's roads, marks and ground keep their ordinary look - not coloured or hovered). NO GROUND TINT (Ben, 2026-10-24): neither the vector fill nor the baked ground is shaded by this lens. THE HIGHLIGHT RIDES THE PAINT (BL-1730 (logistics lens on drawn roads)): the painted roads, rail beds and lane wakes stay on the ground, and each road of the player's nation is stroked on top of its own paint along the same path; arming re-bakes nothing. ROADS COLOURED BY DEPOT COVER (Ben, 2026-12-06; BL-1843 (LP cost model)): each road tile of the player's nation takes the SUMMED bonus of every truck depot covering it (any nation's, as the bill counts them), greener for more - +50% (184, 218, 122), +100% (116, 198, 100), +150% (54, 166, 90), +200% or more (22, 122, 72), interpolated between and saturating at +200% - and a road NO depot covers reads PALE ASH (226, 218, 200): the stretch where every haul through it loses its cut, a route's cut being its weakest road tile's. Roads keep their tier's stroke weight (1 : 1.5 : 2) and alpha. Rail track draws in ballast (92, 86, 80); sea lanes keep their sea blue and end in their ports. Other nations' roads keep the ordinary sand colour. No numbers draw on tiles. MARKS: each tile carrying the player nation's running truck depots, railway stations or ports carries ONE ring (near-white cyan over a dark backing), brighter for more levels stacked there. OFF-ROAD UNITS (BL-1456): each player unit standing off its nation's roads is joined by a dashed line to the nearest road of the nation within its reach (long dash, coloured by its last supply share where that resolve paid it at the same road, else green as a forecast); past its reach, a RED short dash to the nearest road within 32 tiles. KEY: a fixed-height key flush-left of the minimap on ImGui's FOREGROUND list with an opaque fill - titled 'Logistics', the Both / Rail / Road toggle (lens.logistics_network_view), five swatches (none, +50%, +100%, +150%, +200%) labelled none / +100% / +200% and captioned 'depot cover on your roads', the two dash rhythms when a dash draws, the ring row 'depot, station, port: N' (or 'no depot, station or port here'), then the nation's HAUL BILL off the last economy tick: 'Haul bill B cr, charged C', 'N building(s) billed this tick', 'idle: U unpaid, R no route' (in the loss colour when either is above 0); before the first tick 'Haul bill: not drawn yet'. HOVER, NO CLICK (BL-1353 option A): over the player nation's ground the pointer resolves to the GROUND (pointer_target hovered_structure_kind 'ground'); over a road the card reads 'Depots: N levels' and 'Bonus +X%' (or 'No depot covers it' / 'Hauls through lose their cut'), then 'Transport: Y% of base' (the cost left after the cut); off the road 'Off the road' / 'No depot cut here'; a station tile adds its levels and rail cut. A PRESS SELECTS THE TILE (Ben, 2026-10-26): the tile under the pointer, one tier. Pure rendering: it mutates nothing; everything is rebuilt each frame and never persisted. The capital star shows under this lens. National borders are NOT drawn while any lens is active.

**Reason to select.** Select to answer 'where do my roads keep their depot cut, and where does a haul lose it?' - the bill a building pays to haul its cargo to its market centre is cut by the depot cover on its route, and a route keeps only its WEAKEST road tile's cut, so a pale stretch says exactly where one more truck depot (or a stack) would cut every bill through it. The key says what the nation's haul bill came to last tick and how many buildings idled because it could not be paid or had no route. It is the surface half of the bill (LOGISTICS.md § Rules a cut keeps, 6): a bill nobody can see is a silent tax.

### `lens.logistics_network_view` — The Logistics lens's key (legend home, above the minimap): a three-segment toggle 'Both | Rail | Road' under the key's title (draw_logistics_network_toggle, src/ui/body_surface_canvas.cpp). BL-1732 (logistics lens rail/road toggle), Ben 2026-11-22.

**Press.** Click Both, Rail or Road. Clicking the active Rail or Road returns to Both (the toggle rule); clicking Both while active does nothing.

**Valid when:**
- The Logistics lens (lens.throughput) is active on the Planetary rung and the seat holds a nation (the key shows its ramp).
- Every arming of the lens opens on Both.

**Expected output.** Filters the lens to one network. Both: as lens.throughput describes. Rail: only the rail track and the railway stations' rings, with ports; no road is coloured and no unit dash draws. Road: only the roads in their depot cover, the truck depots' rings and the units' dashes, with ports; no track is drawn. Sea lanes and ports show in every view. The painted ground is unchanged; only the highlight and the rings filter. View state only; nothing is saved and the world is not touched.

**Reason to select.** Select Rail to see the railways on their own - where lines run and whether a rail link is carrying, idle or short - without the road web over them; Road to read the road network alone.

### `lens.survey` — Minimap lens strip — Circumplanetary rung slot 2 and Solar rung slot 2 — the part-known-body glyph (icons::survey_lens): a disc three-quarters filled under its rim. Tooltip 'Survey (mapped and prospected)'.

**Press.** Single left-click on the Survey glyph in the lens strip, or cycle with L / Shift+L.

**Valid when:**
- In-game on the Circumplanetary or Solar canvas. It draws nothing on the Planetary rung, where the survey mask already shows the same knowledge per tile.
- Reads the player nation's own survey knowledge only.
- Re-clicking while active clears the lens (see lens.clear); the keyboard cycle (L / Shift+L) also reaches it from any rung.

**Expected output.** Every body with ground washed by the player's survey of it: a disc round the body, grey where unmapped, its mapped share of regions filled teal from 12 o'clock, its prospected share of provinces gold over that, and a tag reading 'N% mapped, p/P prospected'. The home world reads 'home world, known', whole; a body whose survey is complete reads whole. Bodies with no ground (the star, the giants) draw nothing. A caption at the canvas's left edge headed 'Survey' counts how many bodies off the home world are mapped in part and how many prospected, or says none is mapped yet (LENSES.md § Survey lens).

**Reason to select.** What do I know of each body's ground? See at a glance where a Survey satellite still has regions to map and where a rover has mapped ground left to prospect, without descending to each body.

### `lens.trade_flow` — Minimap lens strip, Planetary rung, slot 7 — the exchange glyph (icons::trade_flow, ⇄). LENSES.md § Trade-flow lens.

**Press.** Single left-click on the Trade flow glyph in the lens strip, or cycle with L / Shift+L -- it is the LAST mode in the cycle, so one Shift+L from no lens lands on it. Planetary rung.

**Valid when:**
- In-game on the Planetary canvas (the glyph is on the Planetary strip; the lens-cycle keys reach it from any rung).
- Reads the dispatcher record of the corporation the player holds NOW: each pass is tagged with the corporation it was taken for, and the record is never saved. So the lens draws nothing until that corporation's first dispatch pass -- after a load, and after a seat change (the corporation left behind is never shown) -- and its key then reads 'no shipments'.
- Player's flows only (DISCOVERY.md § Competitor visibility): no rival shipment, no market's own shelf export and no rival refusal appears.
- Re-clicking while active clears the lens (see lens.clear); the keyboard cycle (L / Shift+L) also reaches it from any rung.

**Expected output.** No tile re-skin. FLOWS: one path per (source market, destination market, good) the player shipped within the last four dispatch passes with both ends on the active body, drawn ALONG THE ROUTE the newest such shipment was priced on (Ben, 2026-10-26) - its roads overland, or land -> port -> sea lane -> port -> land, or road -> rail -> road - offset a few px right of the route so the two directions read apart, with dark chevrons down its length for direction and a head ON the destination market's centre tile (Ben, 2026-10-26: the right-of-travel offset tapers to nothing over the last hop and a half, the path is not trimmed at its destination end, and the head is sized to the drawn hex - at most 0.7 of its radius long - so tip and base lie inside that one tile at every rung), in a neutral pale-steel logistics hue (a flow whose route can no longer be walked falls back to the straight arrow between the market centres); stroke width from the window's mean units per tick against the body's heaviest flow (1.5 px trickle to 7 px). REFUSALS: a filled dot up-right of each market centre on the active body that is short of a good (last clear's demand above its supply) the player held in surplus and did not send there this pass, coloured by the best refusal class over that market's goods -- the corporation dispatcher's own rules, worst to best: grey no lane (another body, no viable leg), violet price gate (the destination's price does not clear the dispatch margin over the source's), red no route (same body, no viable leg), orange costly (routed, but the haul eats the margin), brown no propellant (a space lane, but the pool cannot fuel the launch), yellow no room (cannot absorb more at the landed cost), blue no funds (the rule would send, but the corporation cannot pay for the convoy), green room (the rule would send; held by the one-destination-per-pass rule or the passive-LP cap). HOVER: an immediate card at the cursor -- over a path: good, units per tick, landed price (the destination price the dispatcher netted against its haul), source -> destination; over a marker: the market and each short good with its class (or 'sent'). KEY: a fixed-height key in the minimap header -- the eight classes with their colours, and three flow-width samples labelled in units per tick. Pointer clicks fall through to the ground; nothing is selectable on the lens.

**Reason to select.** Where is my surplus going, and why is it not going where it is short? Select it when a market is short of a good you produce and nothing is arriving: the marker names the dispatcher's own reason -- a missing lane or road, a price that does not clear the margin, a haul too costly, or a market already full -- so the fix (build a port, a road, move the surplus, wait) is the one that reason points at.

---

## Ledgers & panels — opening and steering the information surfaces

### `ledger.budget_tax_tier` — Balance Ledger (Budget), 'Taxes' tier control, with the nation's Discontent beside it. Also the command seam (--serve / MCP `issue_command` verb `set_tax_tier` with `nation`; the verify API's `corp_command{verb=set_tax_tier, as_nation=...}`).

**Press.** UI: click '-' / '+' to step, or a Roman numeral I-V to set, the tier; the press issues corp_verb 38 (`set_tax_tier`) with `corp` = the seat, `nation` = the seat's home nation and `order` = the tier. Seam: issue the same command directly.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (wire key `nation`; corp_command::as_nation)` | The nation whose tax tier is set: the seat's home nation. Omitted = the corporation's own book (rejected_invalid). |
| `tier` | `uint 1-5 (wire key `order`)` | The tax tier I-V. The rate each tier takes of home firms' monthly operating profit is a dial (economy.tax: I 0%, II 5%, III 10%, IV 15%, V 20%). |

**Valid when:**
- BL-1406 (the player IS its nation): on the wire the session may name its nation as the actor (corp=<nation> nation=<nation>); the session corporation id is re-pointed to its nation once the world is folded. The seat check is unchanged: only the player's own nation may set its tier.
- Balance Ledger is open (UI). Under spectate the row is shown but not pressable: the seat's nation is scored like any nation.
- Wire: every field parses into its real domain (rejected_invalid otherwise); unless the session runs `--as any`, `corp` is the session corporation and `nation` its home nation (rejected_not_owner otherwise).
- `corp` is the SEAT (world::player_entity) and the nation's CHAMPION (rejected_not_owner): an AI nation's tier is set by its own tax scorer, never through this verb.
- `order` is 1..5 (rejected_invalid otherwise).
- A rejection mutates nothing.

**Expected output.** The nation's tier changes at once and the active numeral highlights green. From the next month the nation takes the tier's rate of the operating profit (money-loop income less every outflow, when positive) of every firm headquartered on its ground, into its treasury — a transfer, the firm debited what the treasury is credited. Each month Discontent moves by the tier's pressure: IV +2.08%, V +4.17%, III holds, II -6.25%, I -12.5%, within 0-100%. Above 50% every building on the nation's ground (any owner) loses output in proportion, up to 15% at 100% — the readout beside the control shows the reading and the cut. Tier IV bites after two years, V after one.

**Reason to select.** Fund the nation's budget (research, the space programme, works) from its own firms' profits; the price is Discontent, which costs the nation's ground output two years on at IV, sooner at V. Cut the tier to let Discontent ebb.

### `ledger.budget_wage_tier` — Balance Ledger (Budget), 'Wages' tier control

**Press.** Click '-' / '+' to step, or a Roman numeral I-V to set, the wage tier

| Arg | Type | Meaning |
|---|---|---|
| `tier` | `int 1-5` | Target wage tier |

**Valid when:**
- Balance Ledger is open

**Expected output.** The displayed tier changes and highlights. HONESTLY: a stub with NO economic effect yet (BL-155); distinct from the per-building workforce target, which the game sets one 25% step a month (BL-1322) and no control writes.

**Reason to select.** Will eventually set corporate wage policy; today it is display-only.

### `ledger.construction_queue_cancel` — Construction ledger, CONSTRUCTION view, the Queue section (open): under the sites in flight, one row per queued order of the player's nation, in start order - an 'x' press then the building's name; the name's hover gives the province and the held cost

**Press.** Click a queued order's 'x'

| Arg | Type | Meaning |
|---|---|---|
| `order` | `index` | The queued order, by its row |

**Valid when:**
- The Queue section is open
- The player's nation has at least one queued order

**Expected output.** Cancels the order (cancel_queued_build): its held flat cost returns to the treasury and it leaves the queue. The tile's later orders keep their places. Non-toggling.

**Reason to select.** Takes back an order queued behind a busy tile, cost and all, to spend it elsewhere.

### `ledger.construction_promote_tier` — Construction ledger, CONSTRUCTION view, the tile build bar's 'Population Centres' fold: five rows named by tier alone, 'Outpost', 'Settlement', 'Town', 'City', 'Metropolis', each with the grid's cost, stack, state, bar and Build press; only the tile's next tier is pressable

**Press.** Click the Build press on the tile's next-tier row

| Arg | Type | Meaning |
|---|---|---|
| `tier` | `int` | The row: 1 founds an Outpost, 2-5 promote to that tier |

**Valid when:**
- A tile of the player's own ground is selected, a road reaches it, and no other promotion stands or waits on it
- The row is the tile's next tier; a tier held reads 'already reached', one further reads 'one tier at a time'
- Promote: the centre on the tile has reached the tier's headcount (POPULATION.md § Promotion is a build). Found: no centre stands on the tile, and the province's centre holds its own rung and an Outpost's more
- The treasury covers the capex

**Expected output.** Places a Centre Works site on the tile through the build door (or queues it behind the tile's site), the flat cost charged now and the goods drawn as it builds. The day it completes the centre rises one tier, or an Outpost is founded with people moved from the province's centre; the works come down at the next economy step. A refused press changes nothing and its hover names the reason. Non-toggling.

**Reason to select.** The only way a centre grows a tier: promote a centre that has the people for it, or seed a new Outpost from a crowded province.

### `ledger.construction_view_tab` — Construction ledger, view tab strip

**Press.** Click the 'Buildings', 'Construction' or 'Site Finder' tab button

| Arg | Type | Meaning |
|---|---|---|
| `view` | `enum` | 'Buildings' (the estate by type; the default), 'Construction' (the build queue and the tile build bar: manual construction) or 'Site Finder' (the building grid and the site ledger) |

**Valid when:**
- Construction ledger is open

**Expected output.** Switches the view. Re-clicking the currently-active tab CLOSES the whole ledger (toggle rule) rather than collapsing to an overview; switching to another tab is an ordinary view change.

**Reason to select.** Buildings answers 'what do I operate and how is each doing?'; Construction answers 'what is on the way, what does it cost, and what could I put on this tile?'; Site Finder answers 'what would earn most on my ground, and where would it go?'

### `ledger.construction_site_pick` — Construction ledger, Site Finder view, the 'Find a site' building grid

**Press.** Press a cell of the 'Find a site' grid. There is one cell per building the door offers - one per extractable good (by its building's name - 'Iron Mine', 'Farm', ...), one per processing recipe (its display name), then Port, Planetary Marketplace, Launchpad, Truck Depot, Military Base, Airbase, Bunker, Research Institute, Schooling, University - whichever the era and tech allow. Each cell shows the building glyph, its name, the best estimated net per month among the tiles the table would list for it, and how many such sites there are, with no building chosen first. Pressing the CHOSEN cell again clears it. Cells are ordered by best net descending, then those with sites and no figure (a building that makes nothing to sell), then those with no site at all, dimmed, with the reason on hover. While the grid is first being searched (and after the scope, body or building set changes) no cells are drawn: a bar reading 'Searching... N of M buildings' stands in their place, and the whole ordered grid appears when every building is priced; a re-search for a moved treasury or a new month leaves the last grid standing until the new one replaces it. A selected tile restricts the grid, its figures, the table and the lens to that tile's province; the line above the grid names the province, and its Clear press clears the selected tile, returning the whole body. A press on a table row selects its tile without narrowing.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `enum` | A building in the Build door's vocabulary - an extraction good, a processing recipe, or an infrastructure / military type |

**Valid when:**
- The Construction ledger is open on its Site Finder view
- The grid has finished searching (no cell is drawn while 'Searching... N of M buildings' shows)

**Expected output.** Arms the site finder on that building. The site ledger beneath lists every tile of the player's own ground on the active body, or in the selected tile's province, that the Build door would accept it on (placement rules with the player's actor, the recipe's air, and the treasury against the capex), sorted by its '3 yr' column descending - the projected earnings over three years (Ben, 2026-11-12): the estimated net per day times the days of three game years (360-day years) left after the build's days, less the build's cost (credits plus its goods at posted prices), a build longer than three years scoring minus its cost - unpriced rows last, ties by tile id; a 'Net' column keeps the estimated net per month where the table has room (at a narrow width it steps out first); lines above the table count the ones with no Logistic Points operating and the ones that would fit but cost more than the treasury. On the Planetary rung the placement lens marks the same tiles on the map: green for a site, amber with a struck-truck flag where no Logistic Point source reaches it, everything else dimmed. Each site also carries its estimated Net per month over the tile, in green with its sign, where the figure fits the hex (Ben, 2026-11-09). Pure view state - nothing is built or charged. The choice clears when the ledger closes, on a second press of the chosen cell, or on Esc while it owns the map press; switching to another view leaves the map plain while it lasts. A row whose recipe input has under 12 months left on its market's shelf (shelf over this plant's use plus the shelf's net fall) carries an amber mark beside its Net figure, and that column's hover opens by naming the good and the months; a row that would likely stand idle carries no second warning.

**Reason to select.** Answers 'what would earn most on my ground, and where?' without choosing a building first or sweeping the map tile by tile; selecting a tile narrows the same question to its province. The estimate is today's prices with each tile's Logistic Point cover applied - one input among several, not the move.

### `ledger.construction_site_construct` — Construction ledger, Site Finder view, the 'Find a site' building grid: the Construct press on the right half of each cell's lower line, drawn as the Construct hammer glyph (the Selection element's) with no word (the left half carries 'Cr <best Net>' and the site count)

**Press.** Press the hammer glyph (Construct) on a cell of the 'Find a site' grid; its hover is the build's cost. No cell need be chosen first, and the press does not choose or clear one.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `enum` | The cell's building, in the Build door's vocabulary - an extraction good, a processing recipe, or an infrastructure / military type |

**Valid when:**
- The Construction ledger is open on its Site Finder view
- The grid has finished searching (no cell is drawn while 'Searching... N of M buildings' shows)
- The cell lists at least one site: some tile of the player's own ground (in the selected tile's province, where one is selected) passes the Build door's gates and the treasury covers its capex. Otherwise the press is disabled and its hover says why - the treasury short of every site, or the commonest refusal

**Expected output.** Queues the building at the cell's best site (Ben, 2026-11-10): the listed tile with the highest estimated Net per month in whole credits (a priced site before an unpriced one), ties to the highest Logistic Point cover, then the lowest tile id. It runs the map press's own path - the pending construction app::render executes through construct_nation, with that path's own treasury test - so a refused build changes nothing and names the reason in the ledger. The live press's hover names the tile it will build on. Nothing stays lit: a door, not a toggle.

**Reason to select.** One press from 'what would earn most on my ground' to building it, at the single best site, without choosing the building and then a tile on the map.

### `ledger.construction_site_sort` — Construction ledger, Site Finder view, the site ledger's column headers (Place, Net, Cost, Market, LP, Yield)

**Press.** Click a column header; click it again to reverse the direction

| Arg | Type | Meaning |
|---|---|---|
| `column` | `enum` | Place (the named population centre whose province holds the tile, or the nearest one: 'near X'), Net (est. net / mo, with Logistic Point cover), Cost (credits plus materials at the local market), Market (the market the tile clears in), LP (Logistic Point cover 0-100%), Yield (units / mo, extraction) |

**Valid when:**
- A building is chosen in the site finder and at least one site is listed

**Expected output.** Re-orders the rows by that column. Net, LP and Yield open descending, the others ascending; every tie is broken by tile id ascending in either direction, and an unpriced row sorts last on Net. The default on choosing a building is Net, descending. Every header reads in full at every supported width - each column is sized to its header (the sort arrow reserved only on the sorted column, the one place it draws), and the table carries no grid-position column (Ben, 2026-10-26). Pure view state.

**Reason to select.** Compare sites on the axis that matters to this decision - the cheapest, the best served, the richest deposit - rather than only the estimated net.

### `ledger.construction_site_row` — Construction ledger, Site Finder view, a site ledger row (its Place cell; the press spans the row)

**Press.** Click a row

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `tile` | The listed site |

**Valid when:**
- A building is chosen in the site finder and the row is listed

**Expected output.** Selects that tile (the tile Selection element and the province outline follow, exactly as a map click) and centres the Planetary canvas on it at the current zoom. The selected site KEEPS its placement-lens wash - green, or amber where no Logistic Points operate - with the selection mark drawn over it (Ben, 2026-10-26). The row press builds nothing; a press on the tile on the map places the chosen building (ledger.construction_site_place).

**Reason to select.** Takes a site from the comparison to the map, framed, in one press.

### `ledger.construction_site_place` — Planetary canvas, while the Site Finder view has a building chosen (the placement lens is up)

**Press.** Left-press a tile the placement lens marks (green, or amber with the struck truck). The press does not select or cycle: it builds the chosen building on that tile. Press another tile to place another; press the chosen cell again or Esc to disarm (Ben, 2026-11-09).

| Arg | Type | Meaning |
|---|---|---|
| `tile` | `tile` | A site the placement lens marks |

**Valid when:**
- A building is chosen in the site finder and the Planetary canvas is showing the site's body
- The tile is a listed site; any other tile places nothing and says why on the line above the table

**Expected output.** Places the chosen building through the same construction request and construct_nation as the Build door, charged the same: the flat cost at placement and the materials in arrears. The selection is untouched and the choice stays armed, so several can be placed. A press on an unmarked tile builds nothing and leaves the selection alone; the reason appears on the line above the table: the placement gate's refusal, the recipe's air, the treasury shortfall, or that the tile is outside the selected province. Esc disarms before it closes the ledger.

**Reason to select.** Builds where the comparison pointed, without going through the tile's Build door one tile at a time.

### `ledger.corp_card_expand` — Nation overview (rail slot 1), the Balance card's title row

**Press.** Click the full-canvas control on the Balance card's title row

**Valid when:**
- The Nation overview is open

**Expected output.** Gives the Balance card the canvas region: the same two-column chart (earnings against stacked expenses) at screen size, with the ledger column still visible beside it. Only one thing can be expanded at a time. Clicking the return control top-left (or pressing Esc) folds it back. There is no expand-in-place control on this card - it already shows its chart at rest, so the gutter's left slot is empty.

**Reason to select.** The column chart is legible at rest; the takeover is for reading the segment proportions and hovering individual flows with room to work.

### `ledger.corp_balance_segment_hover` — Nation overview (rail slot 1), a segment of the Balance card's columns

**Press.** Hover a segment of the stacked Expenses column

**Valid when:**
- The Nation overview is open
- At least one economy month has been measured (the nation has a state-ledger row this tick)

**Expected output.** Names that flow and its figure for the month. For the player's NATION (BL-1406): Earnings are Income (its buildings' sales onto the shelf) and Taxes (the tier's share of its buildings' wages, back to the treasury); Expenses are Inputs, Maintenance and Wages. A flow that is zero this month is ABSENT from the stack rather than drawn flat. There is no Interest, Levies or Subsidies segment for a nation: it never runs into debt, the levy retired, and no nation pays another's industry. (On an unfolded world the card still reads the seat corporation's monthly budget, as before.)

**Reason to select.** The chart says which side is bigger at a glance; the hover says WHICH outflow is the one to act on.

### `ledger.nav_generation` — Nav rail, slot 11 (plate/continent glyph)

**Press.** Click the plate glyph in the developer tail of the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Generation Ledger open in the fold-out column; re-click closes; opening closes any other ledger. Open, it explains why the body generated as it did: ONE FLAT PANEL of six collapsing sections over tables - Profile, Thresholds, Latitude bands, and the Substrate / Cover / Landform distributions - behind a Body combo (Ben, 2026-08-30). There is no tab strip and no per-tile view: each section header toggles its own section, and the rail slot is the only press that closes the surface. Every distribution names its denominator in its header, and they do not all share one - Substrate and Cover are taken over the whole grid, ocean included; Landform over land alone, since water carries no landform (Ben, 2026-08-30). Opening or switching body REGENERATES that body's per-pass record from the recorded tile-pass inputs - a deterministic replay costing one tile pass, cached while the body stays the subject. Nothing it shows is stored on the world or in the save. A Body/Tile tab strip and a Tile view (the per-tile derivation breadcrumb) were retired 2026-08-30 with the reshaping; a press on either no longer exists.

**Reason to select.** A DEVELOPER TUNING surface, not a play read: it answers why a whole body came out the shape it did, and which input made it that shape. An AI player has no strategic use for it - the deposits and terrain it would act on are already on the tile.

### `ledger.generation_body_selector` — Generation Ledger, 'Body' combo

**Press.** Open the Body combo and pick a body

| Arg | Type | Meaning |
|---|---|---|
| `body` | `entity` | Which body to explain |

**Valid when:**
- Generation Ledger is open

**Expected output.** Repoints both views at the chosen body and regenerates its per-pass record (one deterministic tile pass, then cached). Defaults to the canvas's active body. Cross-cutting selector - exempt from the toggle rule.

**Reason to select.** Chooses which body's generation to inspect.

### `ledger.history_body_selector` — History ledger, 'Body' combo (Story view only)

**Press.** Open the Body combo and pick a body

| Arg | Type | Meaning |
|---|---|---|
| `body` | `entity` | Which body's story to show |

**Valid when:**
- History ledger is open
- Active view is Story (Chain has no per-body selector)

**Expected output.** Repoints the Story prose at the chosen body. Cross-cutting selector - exempt from the toggle rule.

**Reason to select.** Chooses which body's generation record to read - e.g. checking a prospective mining body's deposit story before committing.

### `ledger.history_chain_round_tab` — History ledger, Chain view's round strip

**Press.** Click the 'System', 'Life', or 'Legacy' button

| Arg | Type | Meaning |
|---|---|---|
| `round` | `enum` | Which generation round to chart: System (physical), Life (biosphere), or Legacy (aftermath) |

**Valid when:**
- History ledger is open
- Chain view is active

**Expected output.** Switches the Chain charts to that round's question (a caption states it). This strip is a plain selector - it does NOT close the ledger on re-click (no close flag is wired), unlike the top-level view tabs.

**Reason to select.** Each round answers a different comparison - which bodies are physically viable, which grew life, what remains - stepping through them builds the whole system picture.

### `ledger.history_view_expand` — History ledger, chevron on the tab row (Story view only)

**Press.** Click the fold chevron at the right end of the tab row

**Valid when:**
- History ledger is open
- Active view is Story (Chain carries no view-level chevron; its stages carry their own)

**Expected output.** Opens the Story view as a full-screen overlay, giving the biography prose the width the 380 px column breaks every line of. Re-clicking the chevron (or Esc) folds back to the in-column view.

**Reason to select.** A long body biography is unreadable as wrapped fragments in the column; expanding is how to read it as continuous prose.

### `ledger.history_view_tab` — History ledger, view tab strip

**Press.** Click the 'Story' or 'Chain' tab button

| Arg | Type | Meaning |
|---|---|---|
| `view` | `enum` | 'Story' (body biography prose) or 'Chain' (generation chain charts across all bodies) |

**Valid when:**
- History ledger is open

**Expected output.** Switches the view. Re-clicking the currently-active tab closes the whole History ledger (toggle rule); switching tabs is an ordinary view change. Story is about one body (see the Body selector); Chain compares every body side by side and hides the selector. A third tab, Tiles, was retired 2026-08-03 (BL-281) - it was a current-state readout in a ledger about the past; its buildings list is on the canvas and in the Selection element, its market data in the market surfaces.

**Reason to select.** Story answers 'what is this body's biography?'; Chain answers 'how do the bodies compare through the generation stages?' - the two halves of how this world came to be.

### `ledger.market_body_selector` — Market Ledger, 'Body' combo

**Press.** Open the Body combo and pick a body

| Arg | Type | Meaning |
|---|---|---|
| `body` | `entity` | Which body's markets to view; defaults to the home body |

**Valid when:**
- Market Ledger is open
- The body has at least one market

**Expected output.** Repoints the ledger at the chosen body; the Market selector refills with that body's markets and the price/order tables refresh. A cross-cutting target selector - exempt from the toggle rule (re-picking the same body is a no-op, it never closes anything).

**Reason to select.** Prices differ per body; this chooses WHERE the price question is being asked - essential for comparing sale destinations.

### `ledger.market_market_selector` — Market Ledger, 'Market' combo

**Press.** Open the Market combo and pick a market centre on the selected body

| Arg | Type | Meaning |
|---|---|---|
| `market` | `entity` | Which market centre (city) on the selected body |

**Valid when:**
- Market Ledger is open
- Selected body has more than zero markets (auto-selects the first)

**Expected output.** Repoints the price and sell-order tables at that market centre. Cross-cutting selector - exempt from the toggle rule.

**Reason to select.** A body can host several market centres with different books; this picks the exact venue for a trade.

### `ledger.market_top_section` — Market Ledger, the market's top section (below the Body/Market selectors, above the tab strip; ~2/7 of the column)

**Press.** Read-only. Scroll the left list (mouse wheel over it) when the nations overrun it; hover an elided nation name for the full name; hover a metric showing an em dash for why it has no figure.

**Valid when:**
- Market Ledger is open

**Expected output.** Left 3/5: one row per nation operating in the selected market, ascending nation id, each a nation_colour swatch and the nation's full name ("No national presence." when none). Presence is derived: a nation appears when a building stands on a tile whose catchment market (market_for_tile) is this one. Right 2/5, stacked, each label and figure on one line, labelled on screen Sold / In / Out: Sold here (value of the newest month's sales onto this market's shelf, from the exchange record), Traded in (every corporation's trade cargo landed here that month x this market's last resolved price) and Traded out (trade cargo bought here for dispatch that month x the posted price), from the market's trade value record. The trade value record is not saved, so before a month completes (a loaded game) Traded in and Traded out show an em dash with the tooltip "No month completed yet".

**Reason to select.** Answers "which nations operate in this market, and how much is sold here each month?". A price is not readable without knowing whose ground feeds it and how much clears there: a market served by one nation and a market four nations compete over look identical on a price line and mean entirely different things for embargo risk, tariffs and stance.

### `ledger.market_view_tab` — Market Ledger, view tab strip at the top

**Press.** Click the 'Goods', 'Trades' or 'Rockets' tab button

| Arg | Type | Meaning |
|---|---|---|
| `view` | `enum` | 'Goods' (default, index 0), 'Trades' (index 1) or 'Rockets' (index 2, the trips between the player's own Launchpads: ledger.market_rocket_trip). Index 1 was labelled 'Sell Orders' until the tab widened, and read the order book until the order book retired (BL-1265); it reads trade since BL-1269. Convoys is its own ledger at nav rail slot 6. An index outside 0..2 reads as Goods. |

**Valid when:**
- Market Ledger is open

**Expected output.** Switches the ledger to that view. Re-clicking the CURRENTLY-ACTIVE tab closes the whole Market Ledger (toggle rule on tab strips); clicking the other tab is an ordinary view change.

Goods shows one row per traded good at the selected market -- a thin SHELF bar (the market's stock against one month of demand; the exact figure on hover), the good's own item glyph, name, price, price vs base, SUPPLY and DEMAND (last month's flow), every figure to three significant figures (1.23k at 1000 and above), and an 8-QUARTER price/base graph flattened into the row, each row scaled to its own range with the 1.0 base line kept in view.

TRADES (BL-1269; TRADE.md) shows FIVE headed sections in one scroller, the long ones bounded and scrolling inside themselves so every head stays on screen: (0) TRADE POINTS -- 'Made X pts · manual Y · auto Z' for the acting corp (points its Planetary Marketplaces and Ports made last pass; the reserve as used; the rest, auto), the reserve field with its 'Set reserve' press (gameplay.set_trade_reserve), and warnings when the reserve exceeds what is made or the manual trades ask for more than it covers; (1) MY TRADES -- the acting corp's manual trades that leave or land on the selected MARKET, in placement order (the order the reserve is spent in), columns Good / Route (from > to, by city) / Pts, units a tick on hover, each with an 'x' press (gameplay.clear_trade); a count of the corp's trades elsewhere; then the 'Add a trade' fold (gameplay.set_trade) and the seam's answer to the last trade press; (2) AUTOMATIC TRADES -- every nation's auto-trade cargo in transit to or from this market, one row per owner, route and good, largest first, columns Good / Holder / Route / Units, convoys on hover; a route with a manual trade standing on it is not listed; GATED on the player owning a building on the market's body (the section says so in words when the gate is shut, which is a different answer from an empty list); (3) POTENTIAL TRADES -- exports from AND imports to this market in ONE list (Ben, 2026-11-19), columns Good / Dir (Out or In) / With (the far market) / Profit / '+'; listed whatever trade points the acting nation has; where it makes none at the route's SOURCE (market_trade_points zero there: this market for an export, the far market for an import) the row's '+' is disabled and its hover says why (and a line under the section says so for this market), so a live '+' is never an offer gameplay.set_trade refuses; the trade pass's own route ranking (rank_trade_routes) read from either end: posted buy price at the source, the destination's price, the haul trade_haul_per_unit charges, only goods trade carries and shelves the fair-price ceiling admits, margins above dispatch_margin(), ordered by Profit, the margin per trade point, highest first, the terms in the row's hover, and a '+' press that fills the Add-a-trade form with the route; (4) RECENT EXCHANGES -- the exchange record filtered to this market, newest first, columns mo / good / counterparty / REVENUE. The revenue column is quantity * unit_price and is NOT a profit: no cost basis exists anywhere in the model. A counterparty that is the market itself renders as 'Market' -- it is not unknown.

**Reason to select.** Goods answers 'what is each good worth here, and which way is it moving?'; Trades answers 'what am I moving in and out of this market, how much of my trade capacity do I steer, and what could I be moving?'. Convoys is no longer here: 'what is on its way to me' is a logistics question and has its own rail slot (ledger.nav_convoys). Rockets answers 'what would a rocket between my Launchpads carry and earn, and what do I want carried every month?'.

### `ledger.market_rocket_trip` — The Market Ledger's 'Rockets' tab: one row for each ordered pair of the player's Launchpads on different bodies, whatever market is picked above.

**Press.** Press a row's caret to open the trip in place (again to fold it), or its arrow for the full canvas.

| Arg | Type | Meaning |
|---|---|---|
| `pair` | `leaving pad, receiving pad` | One pad stands for each body: the running one, else the oldest. |

**Valid when:**
- The player's nation holds Launchpads on two bodies; with fewer the tab says what is needed.

**Expected output.** Folded: from > to, and 'Flies, +N cr' or why none flies. Open: round or one way and the days each way, the load by good (units, weight, cost) with its weight against the payload, the boost it needs against the boost held, the profit (its hover splits cargo, return load, boost and rocket wear), and the standing orders (gameplay.set_rocket_order, gameplay.clear_rocket_order). The figures are quote_rocket_trip's, the quote the month's launch executes.

**Reason to select.** To see whether a rocket would fly, what it would carry and what stops it.

### `ledger.selection_pad_rocket_trade` — The Launchpad's card in the Selection element: select a Launchpad of your own (its tile, then its row). SELECTION.md § The Launchpad's card.

**Press.** Press 'Rocket trade'.

**Valid when:**
- A Launchpad of the player's is selected.

**Expected output.** Opens the Market Ledger on its Rockets tab, arming its lens; pressed again while it stands there, closes it.

**Reason to select.** From a pad to the trips it flies.

### `ledger.market_goods_sort` — Market Ledger, Goods view, the table headings (Shelf, Good, Price, v.Base, Supply, Demand, 2 yr; the Shelf heading is the unlabelled one over the thin bar in column 0)

**Press.** Click a heading; click it again to reverse the direction; click it a third time to take the sort off

| Arg | Type | Meaning |
|---|---|---|
| `column` | `enum` | Shelf (the market's stock of the good), Good (name), Price, v.Base (price over base price), Supply and Demand (the good's flow through this market last month), 2 yr (the good's change across the graph's 8-quarter window, last sample over first) |

**Valid when:**
- Market Ledger is open on the Goods view

**Expected output.** Re-orders the rows by that heading. Shelf, Price, v.Base, Supply, Demand and 2 yr open high to low, Good opens A to Z; the second press flips it and the third returns to the roster order the table rests in (toggle rule). Every tie keeps roster order. The headings stay frozen while the rows scroll, and the sort survives leaving the tab. Nothing in the simulation changes.

**Reason to select.** Find the goods this market actually holds (Shelf), the dearest, the furthest above base, the most supplied or most demanded, or the fastest moving, rather than reading all of them in roster order.

### `ledger.nav_budget` — Nav rail, slot 2 (Budget icon)

**Press.** Click the ledger glyph on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Balance Ledger (Budget) open in the fold-out column; re-click closes it; opening closes any other open ledger. Open, it shows the money loop: income, costs, where the money went, a profit-per-tick line chart, a per-building profit rank table, and the stubbed Taxes/Wages tier controls. Single view - no sub-tabs.

**Reason to select.** Answers 'am I making or losing money, and which flow or building is responsible?' - feeds every spend/expand/cut decision.

### `ledger.nav_construction` — Nav rail, slot 3 (Construction icon)

**Press.** Click the industry/factory glyph on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Construction ledger open in the fold-out column; re-click closes; opening closes any other ledger. It opens on BUILDINGS - the player's estate grouped by building type, one row per type with a count and a total profit - because the queue is empty most of the time and the player always owns buildings. The other tab, Construction, holds the build queue and the tile build bar.

**Reason to select.** Answers 'what do I own, and what is each kind of it earning me?' - the broad estate overview, and the route to a single building's levers (expand its type, press the building).

### `ledger.nav_research` — Nav rail, slot 4 (Research icon)

**Press.** Click the branching-node glyph on the left icon rail (or press F9).

**Valid when:**
- In-game

**Expected output.** Toggles the research panel open; re-click closes; opening closes any other ledger. The research panel: the Digitisation tree drawn as three trees in a ring (Production, Network, State; three branches each and a fourth, Naval, in State; four cost rings inside out; no centre node) on the canvas, and in the fold-out column the seat's nation with its RP a month, RP in hand and held count, and its research queue with each entry's arrival month, Remove last and Clear - always shown while the seat's nation exists. A plain left click on a node makes it the research target: the queue is rebuilt with that node and its unheld requirements first and the old entries behind it (Ben, 2026-11-11). Shift + left click on a node adds it to the queue; shift-click on a queued node takes it off with the entries that need it. Every node, every requirement link (an AND link - a node with two or more requirement groups - in the accent), pick-one pairs outlined in red with a dashed tie, quests as amber diamonds, placeholders dashed and muted; held nodes green, queued nodes ringed with their queue position. Hovering a node opens the shared hover card: name, tier, ring, RP cost, exact advantage, "Requires: A + B" (groups joined by +, members by or), a quest's deed and the next-age branch it keys, a pair's sibling, and the node's state. BL-1613: the canvas carries an age switch (canvas.tech_tree_age_tab) between the Digitisation ring and the Early Space tree; the column adds an Early Space line (held count when the gate into space is met, else what the gate needs) and lists ONE queue - the Digitisation entries, then the Early Space tail behind them, numbered on, each with its arrival month.

**Reason to select.** Answers "which technologies can my nation reach, what does each give, and when will my plan arrive?"

### `ledger.nav_corporation` — Nav rail, slot 1 (Nation overview; the corporation glyph)

**Press.** Click the slot-1 glyph on the left icon rail

**Valid when:**
- In-game (the rail is permanent chrome)

**Expected output.** Toggles the Nation overview open in the fold-out column (window 'Nation overview'). Opening it closes whichever other ledger was open (accordion). If it is already open, clicking again closes it (toggle rule). Open, it shows ONE card, Balance, about the player's NATION (BL-1406; ledgers/corporation.md § Slot 1): a verdict line ('+X/mo, treasury Y') over a two-column chart - the month's earnings (sales, and the tax that returns to the treasury) against its expenses stacked by flow (inputs, maintenance, wages) - read off the nation's own row of the state ledger, and the month's net beneath it. Production and Workforce are answered by the Construction ledger's Buildings tab, Trade by the Market and Convoys ledgers. The Balance card charts Earnings over stacked Expenses as two horizontal bars; each segment names itself and its figure on hover. Under it, Standing ranks the nation among nations on GDP, market share, reach and total force, each a bar against the leader's figure, the leader named on hover. A rival's total force counts its units on surveyed ground; a rival's treasury is never shown.

**Reason to select.** Answers 'how well is my nation doing?' - the treasury and the month's money, which is the honest answer to that question today.

### `ledger.nav_history` — Nav rail, slot 10 (History icon)

**Press.** Click the history glyph on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the History ledger open in the fold-out column; re-click closes; opening closes any other ledger. Open, it shows how the world was generated, split into Story and Chain views. Entering its Tectonics view arms the Continent lens; closing the ledger disarms it if it is still the Continent lens.

**Reason to select.** Answers 'why is this world the way it is?' - the body's biography and the generation chain behind it; feeds site-selection and understanding of deposit placement.

### `ledger.nav_market` — Nav rail, slot 5 (Market Ledger icon)

**Press.** Click the market glyph on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Market Ledger open in the fold-out column; re-click closes; opening closes any other ledger. Opening arms the Market lens; closing disarms it if it is still the Market lens. Open, it shows one market on one body (chosen by the Body and Market selectors), a top section listing the nations that operate there by full name beside its Sold here / Traded in / Traded out figures, and the Goods / Trades views.

**Reason to select.** Answers 'what does this good trade for, where?' - the price signal behind every sell-order, extraction and routing decision.

### `ledger.nav_convoys` — Nav rail, slot 6 (Convoys icon), directly after Market

**Press.** Click the convoy chevron on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Convoys ledger open in the fold-out column; re-click closes; opening closes any other ledger AND ARMS THE trade_flow LENS (BL-1729 (convoys on trade flow lens), Ben 2026-11-22) -- the lens convoys draw under is the map twin of this list. Closing disarms it if it is still the trade_flow lens; a lens the player chose meanwhile is kept. Open, it lists one row per convoy of your corp in flight, soonest arrival first: cargo and quantity, origin -> destination and mode, a progress bar carrying the ETA in mo (or 'held' / 'stalled'), and the haul cost already paid. Above the convoys, each of your nation's rovers in transit to another body gets a SPACE JOURNEY row (BL-1830 (rover journey progress), Ben 2026-12-03): 'Rover', from body -> to body (Space), a progress bar at its share of the journey carrying the DAYS LEFT (it advances each game day and reaches zero the day the rover lands; 'lands today' if drawn at zero), and the launch cost already paid; no press, and the row leaves the list when the rover lands. One flat view; NO Body/Market selectors, because a convoy is a route between two places and is not scoped by the market you are looking at.

**Reason to select.** Answers 'what is on its way, and what is it costing me?'. It is the only surface reporting TICKS TO ARRIVAL: convoys are drawn on three canvases and listed nowhere else, and since travel time became load-bearing a long haul takes several months, with the cargo out of your pool for all of it. Read it before planning a build against stock you think you have.

### `ledger.nav_military` — Nav rail, slot 7 (the filled shield - the military base's own glyph), after Convoys. Slot 7 was the reserved Corp. Strategy, retired with the corporations (Ben, 2026-10-27).

**Press.** Click the shield on the left icon rail

**Valid when:**
- In-game

**Expected output.** Toggles the Military ledger open in the fold-out column; re-click closes; opening closes any other ledger. No lens is armed. Two tabs, Recruit (default) and Design; re-clicking the ACTIVE tab closes the ledger (toggle rule), the other tab is a view change. RECRUIT: a base picker listing your nation's completed military bases, each named by the place its province holds with the count of your units standing on its tile (the first is chosen by default; choosing one is a target selection, not a toggle); your treasury room; under the Recruit / Design tabs a row of THEATRE TABS, Land / Air / Sea, each with its count (ledger.military_theatre_tab; Land by default), one theatre shown at a time. The recruit pools are NOT in the ledger: they are the header's recruit readouts (chrome.header_recruit_hover); a Raise needs its men (50) or a wing its crew from the theatre's pool, and a Raise the pool cannot fill says so in its tooltip. Land: the roster - every unit type the campaign band admits, newest band first, each with its price in credits, its land class and numbers (soft, hard, hardness, defence) and a Raise press; a type your nation cannot field is listed dimmed, the goods or port it lacks on its Raise press's tooltip; and the muster queue ('Nothing mustering.' when empty) - one row per muster order of yours with the unit type, its base and a progress bar of days left. With no completed base Recruit says 'No military base' and offers 'Find a site for a base' (why is the tooltip of both). Explanation is never ledger text: every refusal reason and intro sentence is the hover tooltip of the control it explains (Ben, 2026-10-30). Air: the airbase picker, the six air rows and your wings. Sea: your nation's ports under a picker, the four ship rows and your ships. DESIGN (the same theatre tabs; Sea lists the four ship classes, each opening the designer): Land - one row per land class (infantry, motorised, mechanised, armour, light armour, artillery, air defence) with its live design's numbers; pressing a class opens the unit designer on the full canvas (ledger.military_open_designer). Below, every unit type with its obsolete toggle (gameplay.set_unit_obsolete). Closing the ledger by any path (this icon, the active tab's re-press, another ledger opening) also closes an open unit designer, through its close catch: an unsaved draft asks Save or Discard first.

**Reason to select.** Answers 'what force can I raise, where, at what cost - and what is it raised with?'. It is the broad door to every hire: every base and every unit type on one surface, where the tile card's Hire list shows one base's rows only.

### `ledger.military_raise` — Military ledger (nav rail slot 7), Recruit tab, a roster row's 'Raise' press

**Press.** Choose a base in the picker, then click 'Raise' on a roster row. Hovering 'Raise' shows what the hire takes: credits and each good, needed against held, a short one red. Hovering the row's NAME shows its card: the type, its class, and the stat grid of what it raises; held 2 s the card freezes and its cells name their stats on hover.

| Arg | Type | Meaning |
|---|---|---|
| `unit_type` | `uint16 (index into unit_roster_table())` | The row pressed. |
| `tile` | `entity_id` | The chosen base's tile. |

**Valid when:**
- A completed military base of yours is chosen in the picker (Raise is disabled otherwise; its tooltip reads 'No military base to raise it at.')
- Your nation can field the row (dimmed otherwise; the Raise tooltip names the goods or port it lacks)
- The row's credit price is within your treasury room (Raise disabled otherwise; its tooltip reads 'The treasury cannot cover it.'), and the hire's goods are on your shelves as the verb plans them (disabled otherwise; its tooltip names each short good, held of needed: 'Short of steel (0 of 6) and machinery (0 of 2).'), and the goods' price bound fits the room with the credits ('The treasury cannot cover it and its goods.'). Every theatre's Raise checks the same legs. A disabled Raise shows its reason only on hover, never as ledger text.

**Expected output.** Issues gameplay.hire_unit with {tile, unit_type} - the same pending request the tile card's Hire press makes, executed at the frame's end through the corp-command seam with its full live re-validation. Not a second hire path. A landed press shows its result above the roster: 'Unit mustering.'. A refusal - 'Can't afford or supply it.' (either payment leg) or 'Hiring failed.' - is not ledger text: it is the pressed row's Raise tooltip (Ben, 2026-10-30).

**Reason to select.** You want a unit and know where it should stand: Raise from the ledger rather than hunting for the base on the canvas. See gameplay.hire_unit for the verb's gates and the honest caveats about what a unit does today.

### `ledger.military_find_base_site` — Military ledger (nav rail slot 7), Recruit tab, 'Find a site for a base' - shown only when your nation has no completed military base

**Press.** Click 'Find a site for a base'

**Valid when:**
- Your nation holds no completed, non-decommissioned military base

**Expected output.** Closes the Military ledger and opens the Construction ledger on its Construction view with the site finder armed on the Military Base: every tile of your ground that takes one, ranked, and the site lens on the canvas. No world change.

**Reason to select.** A base is the door to every hire, so with none the next move is to place one.

### `ledger.selection_body_goto_surface` — Selection band, body kind's action column, 'Go to surface' button

**Press.** Click 'Go to surface'

**Valid when:**
- A body (not the star) is selected
- The body is surveyed (an unsurveyed body shows its Survey section instead: how it is mapped, then mapping and prospecting progress; no press)

**Expected output.** Descends the canvas to the body's planetary tile surface (the most informative rung). Equivalent to the header's '>' for a body. No world change.

**Reason to select.** Surveying is done; the move now is to look at the ground - tiles, deposits, and rival footprints.

### `ledger.selection_close` — Selection band header (kinds that keep the header; the tile element has none), 'x' button

**Press.** Click the 'x' button at the right of the band's header row

**Valid when:**
- Something is selected and the band is visible

**Expected output.** Hides the band for this selection. It is not destroyed: the next selection (clicking any entity) reopens it. There is no other way to reopen it - the band has no nav-rail slot; selection is its only opener.

**Reason to select.** Clears the bottom band to see the canvas; costs nothing since any click re-summons it.

### `ledger.selection_construct_open` — Selection band, tile element's third column, Build here (shown while no building is expanded): the ledger glyph at the right end of its 'Build here' heading

**Press.** Click the ledger glyph button at the end of the Build here heading

**Valid when:**
- A tile is selected and no building is expanded
- Always enabled: the construction ledger is an alternate door to the same buildings, and it opens whether or not this tile takes any (Ben, 2026-11-24)

**Expected output.** Opens the Construction ledger on its CONSTRUCTION view for THIS tile - the same view the nav rail's slot 3 opens, so the two doors cannot show two different build bars. Opening it is non-mutating; the Build presses inside it belong to the construction action family. The button carries an accent ring ('primed') when the tile takes at least one building and the player has nothing under construction anywhere.

**Reason to select.** The full build door for a tile - recipes, the full quote and the road ladder - when the Build here list's one figure per building is not enough.

### `ledger.selection_goto` — Selection band header, '>' (go-to) button

**Press.** Click the '>' button at the right of the band's header row

**Valid when:**
- Something is selected and the band is visible
- Selection kind is not a tile or a building: the tile element (which also draws a selected building, expanded) carries NO header row and so no go-to (BL-1312 (tile card split); a tile's go-to was a no-op)

**Expected output.** Navigates to the selection - exactly equivalent to double-clicking it. A unit or building centres the Planetary canvas on its tile; a market on its capital (the population centre it is named for); a nation on its capital tile (Ben, 2026-11-20); a body descends to its planetary surface. A go-to never changes the zoom: on a surface the current zoom carries over; arriving from space the surface opens at its default framing (Ben, 2026-11-20). The band itself stays; an open fold-out ledger is untouched.

**Reason to select.** The bridge from 'I am reading about it' to 'take me to where it lives' - the Host axis of the disclosure model.

### `ledger.selection_locate` — Selection band, market kind's action column, 'Go to' button; the unit group's and the stack's '>' bar press

**Press.** Click 'Go to', or the '>' press on a unit group or stack

**Valid when:**
- A market, unit group or stack is selected

**Expected output.** Navigates the canvas to the entity's position via the same focus routing as the header '>' button: a market to its body's surface, a unit to its own tile, centred. No world change.

**Reason to select.** Places the abstract row on the map - where IS this market or unit, and what surrounds it?

### `ledger.selection_tile_building` — Selection band, tile element, the TILE CARD (second column): a headed grid, one row per stack on the tile (grouped by type, what it makes and owner; a rival's by type and owner only). Columns: the type glyph, Building (the name), Here (how many of the stack stand on this tile, a plain number on every row - no x mark, Ben 2026-11-24), what it makes (a resource pip), Net per month coloured by sign (a dash on a rival's; empty while it builds), and the state mark (its hover names the good a building site waits on, with how far it has got).

**Press.** Click a building row (the press spans the row).

| Arg | Type | Meaning |
|---|---|---|
| `stack` | `entity_id` | Implicit - the button's stack; the press selects its oldest member |

**Valid when:**
- A tile is selected and no building is expanded (an unbuilt tile reads 'Nothing built here' and has no buttons)

**Expected output.** Selects a building of that stack. The band redraws the SAME tile's card with that stack EXPANDED in the tile column - a header of an unlabelled '‹' back control, the building name and the stack count (×N); the production method (active recipe, or the good an extraction site extracts; a building with no recipe names what it does - a Port its trade points, a hub its haul discount) and a status line (running state with its reason, or the construction ETA with the good holding it where it is short or priced out), always - and, while it is still building, a 'Built' progress bar of the capex already paid; then, for the player's own completed building, a profit row (a short 'Net, 6 mo.' chart beside net profit per month and expenses per month, expenses splitting into input cost / maintenance / wages on hover; a building with no output reads its negative net and expenses) and a READ-ONLY workforce bar with its percentage (the game sets it; BL-1322). A rival's card shows owner and 'private'. The action grid retargets to the building's Mothball / Dismantle / Open in ledger (Auto's cell is Reserved, BL-1322). The repeat-click cycle's Building rung and a ledger row reach the identical view. Pure re-selection - nothing in the world changes.

**Reason to select.** The route from ground to operator: read what each stack on this tile earns at a glance, then open the one that needs attention.

### `ledger.selection_tile_build_here` — Selection band, tile element, the third column, Build here (Ben, 2026-11-24): a sortable grid of every building this tile takes by the Build door's own gates (the body's air, placement with the player's actor named). Columns: the type glyph, Name, Owned (how many the player's nation holds of that building nationwide, standing and under way), what it makes, Net (the estimated net per month a new one would earn on THIS tile - the Site Finder's quote at the tile's Logistic Point cover; a dash where it sells nothing or no market prices it; amber where it would stand idle short of an input), and a '-' and a '+' press side by side (Ben, 2026-11-25). Headers Name, Owned and Net sort; pressing the active header flips its order; it opens on Net, highest first, unpriced rows last. While a site builds on the tile the rows stay, gated as a queued order (the one-site rule passed, queued orders counted in the tile's room); a kind already on the tile keeps its row though the tile takes no more, its '+' disabled. A tile that takes nothing reads the placement rules' own refusal instead of rows. A search box above the rows (hint 'Search buildings') keeps only the rows whose name holds the typed text, any case.

**Press.** Press a row's '+' to build that building on this tile (or queue it behind the tile's site); its '-' to remove one of that kind here; Name, Owned or Net in the header to sort.

| Arg | Type | Meaning |
|---|---|---|
| `building` | `enum` | The row's building, in the Build door's vocabulary - an extraction good, a processing recipe, or an infrastructure / military type |

**Valid when:**
- A tile is selected and no building is expanded
- '+': the row's building passes the Build door's gates on the tile (as an order, while a site builds there) and the treasury covers its capex; otherwise it is disabled and its hover names why
- '-': at least one of that kind stands, builds or waits on this tile; otherwise disabled

**Expected output.** '+' runs construct_or_queue_nation through the map press's path: on a free tile it places the building (the treasury pays its flat cost, materials in arrears); on a tile whose site still builds, or with orders waiting, it QUEUES the order, the flat cost leaving the treasury now and held, and the order starts the day the tile frees (PRODUCTION.md § The build queue). A refusal changes nothing and names the reason. '-' runs reduce_on_tile: it cancels the newest queued order of that kind here (its cost returned), else cancels a site of that kind still building, else demolishes a standing one. A header press re-sorts the rows and changes nothing in the world. Nothing stays lit: both presses are doors, not toggles.

**Reason to select.** Answers 'what should I build here?' in one press, and 'one fewer here' in the other - the way to free a full tile's room for something worth more.

### `ledger.selection_tile_build_road` — Selection band, tile element, the Build here column: a full-width 'Build a Road' button under the heading, shown on the player's own land tile where no road meets the tile

**Press.** Click 'Build a Road'

**Valid when:**
- A land tile of the player's own ground is selected, no building expanded
- No road meets the tile (it carries no crossing)

**Expected output.** Opens the Construction ledger on its CONSTRUCTION view for this tile, scrolled to the bottom with the Road fold (Track, Road, Highway, Railroad) open. It lays nothing: a road is laid outward from a roaded tile toward its neighbour, so the fold's rows on a roadless tile name that refusal. Non-mutating; a door, not a toggle.

**Reason to select.** A roadless tile takes no building (a building needs a road); this is the shortest route to the road rows.

### `ledger.selection_building_back` — Selection band, tile element, the expanded building card's header: the unlabelled '‹' control at its left (tooltip 'Back to the buildings on this tile')

**Press.** Click '‹'.

**Valid when:**
- A building is selected (its tile's card is drawn with the building expanded)

**Expected output.** Selects the host tile again: the tile card returns to its grid of building buttons and the action grid to the tile's actions. The preview and province card do not change. Nothing in the world changes.

**Reason to select.** Done with this building; back to comparing the tile's other stacks, or to building something else here.

### `ledger.decision_feed_open` — Navigation rail slot 12, "AI decisions"

**Press.** Click nav rail slot 12 to open the AI decision feed; click it again to close

**Valid when:**
- In game (not the menu or the generation screen)

**Expected output.** The AI decision feed opens in the shell fold-out column, closing whatever ledger was open (the column holds one occupant). It lists recent strategic decisions newest-first: date, corporation, verb and target, reason, and the winning/runner-up score pair. Clicking the slot while the feed is already open closes it (standing toggle rule).

**Reason to select.** To read WHY the rival corporations did what they did, and how close each call was - the only surface that exposes the scorer's rationale. A near-tied margin means the tuning could have gone the other way; a wide one means conviction.

### `ledger.decision_feed_filter_corp` — AI decision feed, corporation filter

**Press.** Select a corporation from the feed's corp selector, or "All"

| Arg | Type | Meaning |
|---|---|---|
| `corp` | `entity id or "all"` | Which corporation's decisions to show; "all" clears the filter |

**Valid when:**
- AI decision feed is open

**Expected output.** The list narrows to that corporation's decisions. The filter persists across selection changes elsewhere in the game - clicking a tile does not clear it.

**Reason to select.** To follow ONE competitor's run rather than the whole field. Reading a single corp's decisions in order is how a strategy becomes visible as a sequence rather than as noise.

### `ledger.decision_feed_filter_reason` — AI decision feed, reason filter

**Press.** Select a decision reason from the feed's reason selector, or "All"

| Arg | Type | Meaning |
|---|---|---|
| `reason` | `corp_decision_reason or "all"` | best_build / dial_workforce / dial_recipe / dial_idle / dial_resume / survey_expand / hire_available / trade_surplus |

**Valid when:**
- AI decision feed is open

**Expected output.** The list narrows to decisions taken for that reason, across every corporation unless the corp filter is also set.

**Reason to select.** To ask a specific question of the run rather than scroll it. 'Every solvency-defence idle' and 'every build' are different questions, and the reason code is what separates them.

### `ledger.strategy_readout_open` — Navigation rail slot 13, "Strategy readout"

**Press.** Click nav rail slot 13 to open the Strategy readout; click it again to close

**Valid when:**
- In game (not the menu or the generation screen)

**Expected output.** The Strategy readout opens in the shell fold-out column, closing whatever ledger was open (the column holds one occupant). It aggregates each corporation's strategic decisions over a rolling 64-month window: with no corp selected, one must-have/should-have/nice-to-have bucket-split bar per corporation; with a corp selected, its bucket split month by month (a stacked band), its verb mix, and its reason tally. Score and margin figures are deliberately absent (candidates sort by priority bucket before score, so raw margins do not aggregate honestly). Clicking the slot while the readout is already open closes it (standing toggle rule).

**Reason to select.** To see WHAT STRATEGY IS EMERGING rather than the individual moves - the decision feed lists the moves; this shows the shape of a run. A corp living in must-have is defending its solvency; one living in nice-to-have is expanding unopposed.

### `ledger.strategy_readout_select_corp` — Strategy readout, corporation selector

**Press.** Select a corporation from the readout's corp selector, or "All"

| Arg | Type | Meaning |
|---|---|---|
| `corp` | `entity id or "all"` | "all" shows the per-corp bucket-split comparison; a corporation shows its full profile (bucket band by month, verb mix, reason tally) |

**Valid when:**
- Strategy readout is open

**Expected output.** The view switches between the all-corporations comparison and one corporation's full profile. The selection persists across selection changes elsewhere in the game - clicking a tile does not clear it.

**Reason to select.** The comparison answers 'who is winning the run and how'; the single-corp profile answers 'what is this corp's strategy made of'. Two different questions over the same window.

### `ledger.construction_queue_toggle` — Construction ledger, Construction view, the 'Queue - N cr / mo' collapsing header

**Press.** Click the header

**Valid when:**
- Construction ledger is open on the Construction view

**Expected output.** Expands or collapses the build queue. Collapsed (the default) it is one line carrying the estimated per-month cost of everything in progress, and the tile build bar sits directly below it. Expanded it is one two-line grid row per player building with ticks_remaining > 0, NEAREST DONE FIRST: the building glyph and name (press to select it), Done (a bar of the DAYS of work built over the days the whole build takes, coloured dim < 25 % / mid 25-75 % / high > 75 %), Days (the days left at its CURRENT rate, a dash while paused), Cost (the credits left) and a state mark naming the good holding it. Pointing at the row's name or its Done bar opens the SITE CARD (Ben, 2026-10-26): the days built, the status line, and every material still to draw with the site market's current posted price (what the draw pays, in arrears at the tick) - with '!' beside any good the market's shelf holds less of than this month's draw needs (the construction draw's own shortage test). The other columns explain themselves on their own hover. A toggle by construction - the same press undoes it.

**Reason to select.** The queue is empty most of the time, so it stays out of the way; open it when something is actually building and the question is when it lands.

### `ledger.construction_buildings_group` — Construction ledger, Buildings view, a type-group header row (name, count, total profit)

**Press.** Click the group header

| Arg | Type | Meaning |
|---|---|---|
| `group` | `string` | The building type's display name - the same words the build door offers ('Quarry', 'Metal Foundry', 'Port') |

**Valid when:**
- Construction ledger is open on the Buildings view
- The player owns at least one building of that type (a type with none has no row)

**Expected output.** Expands the group to list its own buildings, one line each carrying the tile and that building's own net per month - visibly summing to the total on the header. One group is open at a time (an accordion), and re-pressing the open header closes it. Nothing in the world changes.

**Reason to select.** The step from 'which part of my estate pays' to 'which building in it' - and the only route to a specific building's levers that does not go via the map.

### `ledger.construction_buildings_select` — Construction ledger, Buildings view, a building row inside an expanded type group

**Press.** Click the row

| Arg | Type | Meaning |
|---|---|---|
| `building` | `entity_id` | Implicit - the building the row names |

**Valid when:**
- Construction ledger is open on the Buildings view
- A type group is expanded

**Expected output.** Selects that building (the shared selection, so the Selection band follows it too) and draws its LEVERS below the roster: the production-method grid for a processing facility, and a read-only workforce bar for any building (the game sets workforce, BL-1322). Pure re-selection - the method dropdown beside the name is a separate press (gameplay.set_recipe).

**Reason to select.** Reaches a building's operating controls by name rather than by hunting it on the map.

### `ledger.selection_open_in_buildings` — Selection band, the expanded building card's right-hand 2x3 action grid (select the building on the canvas, or press its button in the tile card - the band then draws the host tile's card with that building expanded, and the grid retargets to it): 'Open in ledger' (a panel outline with one row picked out)

**Press.** Click the icon button

**Valid when:**
- A building is selected
- The building is the PLAYER'S - the button is absent on a rival's card, because the Buildings view is the player's estate and aiming a rival building at it would open an empty aim

**Expected output.** Opens the Construction ledger on its Buildings view AIMED at this building: its type group expanded and the building selected, so its method lever and its workforce reading are on screen in one press. A DOOR, not a toggle - a second press does not close it, because the button carries no visible active state. Nothing in the world changes.

**Reason to select.** The route from a building found on the MAP to its operating controls. The card's centre presents data and never holds levers, so this is how a map selection reaches them.

### `ledger.military_open_designer` — Military ledger (nav rail slot 7), Design tab: a land class row (Infantry, Motorised infantry, Mechanised infantry, Armour, Light armour, Artillery, Air defence), its name a press with its live design's numbers under it.

**Press.** Click the class name. Clicking the lit row of the class the designer is open on closes it (the toggle rule); clicking another class switches the designer to it. Either one, while a slot's draft is unsaved, keeps the designer on its class and asks Save or Discard first (canvas.designer_save); the switch or close goes on once answered.

| Arg | Type | Meaning |
|---|---|---|
| `class` | `land_class (0 infantry .. 6 air defence)` | The row pressed. |

**Valid when:**
- The Military ledger is open on Design.

**Expected output.** The unit designer takes the canvas region (the full-canvas rung; the ledger column, header, Selection band and minimap stay). The class's image fills the middle; one box per kit slot (infantry 2, every other class 3) sits beside it with a leader line to the slot's point on the image; each box shows the slot, the fitted item and its stat change. Under the image: the design's soft attack, hard attack, defence, breakthrough and hardness, its kit goods per unit, and how many of your units in the field are on an older design. It closes on the same press, its top-left return control, Esc, or the Military ledger closing - unless a slot's draft is unsaved, when it stays open and asks Save or Discard (canvas.designer_save). Nothing in the world changes.

**Reason to select.** Answers 'what is this kind of unit carrying, and what can it carry instead?'. Open it to see what each slot holds, what research would open, and to change the class's live design.

### `ledger.selection_unit_type_designer` — Selection band, the unit card's centre column: the unit type's name at its head, above the stat grid, for the player's own unit (BL-1454: the card is one page; its Roster page retired).

**Press.** Click the type name. Clicking it again while the designer is open on that unit's class closes it (the toggle rule) - unless a slot's draft is unsaved, when the designer stays open and asks Save or Discard (canvas.designer_save).

**Valid when:**
- A unit of your own nation is selected (its own card, not its group). A rival's unit shows its type as plain text: the designer edits your own designs.

**Expected output.** Opens the unit designer on the full canvas for the land class the unit fights as (as ledger.military_open_designer). When the unit's recorded design differs from the class's live design, the line under the stat grid says it is on an older design and the Refit menu offers its own type as '(live design)'. Nothing in the world changes.

**Reason to select.** To see or change what this kind of unit carries, straight from a unit in front of you.

### `ledger.military_show_obsolete` — The Military ledger's Recruit tab (nav rail slot 7): the 'Show obsolete (N)' checkbox above the roster, drawn while a type is marked obsolete.

**Press.** Tick it to list obsolete unit types (dimmed, '(obsolete)') among the roster; untick to hide them. A view filter for this session, not saved and not a command.

**Valid when:**
- The Military ledger is open on Recruit.

**Expected output.** Obsolete roster rows appear (or disappear) in Recruit. Nothing in the world changes.

**Reason to select.** To raise a type you have marked obsolete without un-marking it.

### `ledger.selection_front_order` — Selection band, the front card's right-hand Order block: two buttons, 'Hold' and 'Push', the active one lit in the front's stance colour.

**Press.** Click 'Push' to order the front to push, or 'Hold' to return it to hold. Clicking the lit 'Push' again returns the front to hold (the toggle rule); the lit 'Hold' does nothing. Sends gameplay.set_front_order (corp_verb 42) with `tile` = the front's key (a tile of its span) and `order` 0 or 1, through the player's seat.

**Valid when:**
- A front of the player nation is selected (canvas.front_select).
- Push is DISABLED toward a neighbour the nation is not hostile to; the card reads 'Not hostile' beneath the pair, or 'War unanswered' with an 'Answer' press (ledger.diplomacy_answer) when that neighbour declared on the player's nation and has not been answered. A front already pushing keeps its Push enabled so it can be returned to hold.
- The verb's own preconditions apply (gameplay.set_front_order); a refusal mutates nothing and is worded on the status line.

**Expected output.** The front's order is set; the lit button moves. Status line: 'Front ordered to push.' / 'Front ordered to hold.', or 'Can't push there: not hostile.' / 'No such front.' on a refusal.

**Reason to select.** Push marches the front's units onto the neighbour's weakest adjacent tile (marching onto a held tile is an attack); hold keeps them spread along the span (MILITARY.md § Fronts).

### `ledger.selection_assign_front` — Selection band: the unit card's action grid, sixth cell (a flag glyph, tooltip 'Assign to front'), and the unit group's header button 'Assign to front' (the player's own groups only).

**Press.** Click it to open the menu: one entry per front of the unit's own nation on the body the unit stands on (a front on another body is never offered: the assignment would be refused, MILITARY.md § Space; with none there the menu reads 'This nation has no fronts on this body.'), named '<neighbour> - <N> tiles' (with '(north)'/'(south)', '(west)'/'(east)' or '(n of m)' where one neighbour has more than one front), in its stance colour, then 'Unassign'. The current front is checked; pick another to move the unit there, pick the checked one again or 'Unassign' to unassign. The menu's last entry, 'Defend this province', sends gameplay.defend_province per unit for the province it stands in; checked when every unit already defends it, and pressing it then clears the order. From the group, the pick applies to every unit of the stack. Sends one gameplay.assign_front (corp_verb 41) per unit with `subject` = the unit and `tile` = the front's key, or null to unassign.

**Valid when:**
- A unit of the player nation is selected, or the group of the player's units on one tile.
- A rival's unit card shows the cell disabled ('Competitor unit - intel only'); a rival group has no button.
- The verb's own preconditions apply (gameplay.assign_front); a refusal mutates nothing.

**Expected output.** Each unit's front is set (or cleared); the cell wears the primed ring while the unit is assigned and the Strength page reads 'Front: <label>'. The front line's count plate moves. Status line: 'Assigned to the front.' / 'Unassigned.', or how many were refused.

**Reason to select.** A front does nothing without units on it: assigned units spread along the span, fill gaps and push when ordered.

### `ledger.selection_army_form_group` — Selection band, the unit group element (a stack of two or more of the player's units, or a dragged group): 'Form group' in the header, left of Defend and Assign to front (docs/ui/SELECTION.md § The dragged group).

**Press.** Press 'Form group'.

**Valid when:**
- The band shows a stack or dragged group of two or more of the player's own units, not an army group (an army group's card shows Merge and Split off instead).

**Expected output.** Sends gameplay.set_army_group once per unit shown, ascending id: the first with order 1 (a new group), the rest into it. The band then shows the new group's card (ledger.selection_army_group_card); the line reads '<Nth> Army formed.' A unit that was in another group leaves it, and a group so emptied ends.

**Reason to select.** Keep a gathered force as one army after the selection moves on.

### `ledger.selection_army_group_card` — Selection band, the army group element: the group's name ('1st Army'), 'N units · K tiles', Merge, Split off, Defend, Assign to front and go-to in the header (the pin's width reserved at its end); the counter, the group's stat grid, and one row per unit with a tick box at its start (docs/ui/SELECTION.md § The army group element).

**Press.** Open it from a Groups row (ledger.military_select_group), a pinned group (chrome.pin_press), a unit card's 'In the <Nth> Army' line, or Form group / Split off / Merge.

**Valid when:**
- The group has at least one standing unit.

**Expected output.** selected_entity is the group's lowest-id unit and selected_units its units, so right-click orders (canvas.unit_right_click_move / canvas.unit_right_click_attack), Assign to front and Defend reach every unit, one command each in ascending id. Members are re-derived every frame: a fallen unit drops off; the last gone, the card closes. A row's name opens that unit's card, whose 'In the <Nth> Army' line comes back. No world change.

**Reason to select.** Read and order a named army as one.

### `ledger.selection_army_merge` — Selection band, army group card header: 'Merge', opening a list of the player's other army groups, each 'Name (N units)'.

**Press.** Press 'Merge', then press a group in the list.

| Arg | Type | Meaning |
|---|---|---|
| `group` | `entity_id (army group)` | The other group whose units come into this one. |

**Valid when:**
- The band shows one of the player's army groups. Disabled when the player has no other group (its tooltip says so).

**Expected output.** Sends gameplay.set_army_group once per unit of the picked group, ascending id, into the shown group. The picked group, left empty, ends; the band shows the merged group; the line reads 'Merged into the <Nth> Army.'

**Reason to select.** Two armies have met and should fight as one.

### `ledger.selection_army_tick` — Selection band, army group card: the tick box at the start of each unit row.

**Press.** Click a row's tick box; click again to untick.

| Arg | Type | Meaning |
|---|---|---|
| `unit` | `entity_id (unit)` | The row's unit. |

**Valid when:**
- The band shows one of the player's army groups.

**Expected output.** Marks the unit for Split off. Ticks belong to the group shown and clear when another group is shown or the unit falls. No world change.

**Reason to select.** Pick which units leave in the next Split off.

### `ledger.selection_army_split` — Selection band, army group card header: 'Split off'.

**Press.** Tick the units to move (ledger.selection_army_tick), then press 'Split off'.

**Valid when:**
- The band shows one of the player's army groups, with at least one row ticked and at least one left unticked; otherwise disabled, its tooltip saying why.

**Expected output.** Sends gameplay.set_army_group once per ticked unit, ascending id: the first into a new group (the lowest free ordinal), the rest into it. The unticked units stay. The band shows the new group; the line reads 'Split off as the <Nth> Army.'

**Reason to select.** Detach part of an army to hold other ground.

### `ledger.military_theatre_tab` — Military ledger (nav rail slot 7), Recruit and Design tabs: the row of theatre tabs under them, 'Land N', 'Air N', 'Sea N' and 'Space N' - each names its theatre and counts its rows (Recruit Land: the land types shown; Recruit Air and Design Air: the six air classes; Design Land: the seven land classes; Sea: the four ship classes; Space: the five hulls). The active one is lit.

**Press.** Click a theatre tab. A SELECTOR, not a toggle (ledgers/military.md § Grouped by theatre, Ben 2026-11-02): re-pressing the active tab does nothing. Each of Recruit and Design keeps its own theatre; Land by default.

| Arg | Type | Meaning |
|---|---|---|
| `tab` | `0 Recruit, 1 Design` | The tab the theatre row sits under. |
| `theatre` | `0 Land, 1 Air, 2 Sea, 3 Space` | The theatre tab pressed. |

**Valid when:**
- The Military ledger is open (nav rail slot 7).

**Expected output.** The view lists that theatre alone. Recruit's Land holds the military-base picker, the land roster and the muster queue; Recruit's Air holds the airbase picker, the six air rows and the player's wings; Recruit's Sea holds one row per completed port of your nation under a picker (the first chosen; choosing one is a target selection with no other effect), or 'No port', the four ship rows and your ships; Recruit's Space lists each Launchpad and each station with a Shipyard and the hulls each can raise (ledger.military_space_raise), or 'No Launchpad or Shipyard'. Design's Land holds the land classes and the obsolete toggles; Design's Air the six air classes; Design's Sea the four ship classes; Design's Space lists the five space hulls (ledger.military_space_design). No world change.

**Reason to select.** Work one theatre at a time: the ledger column is narrow, and land and air together are long.

### `ledger.military_air_raise` — Military ledger, Recruit tab, with the Air theatre tab chosen: the airbase picker ('Raise at' - one row per completed airbase of your nation, with the wings based there) and one row per air class (Interceptor Wing, Strike Wing, Strategic Bomber Wing, Attack Helicopter Wing, Strike Drone Wing, Airborne Early Warning Wing), each with its class, the missions it flies, its live design's numbers (air, soft, hard, strategic, recon, range), its price and a 'Raise' press. With no airbase the theatre reads 'No airbase' and offers 'Find a site for an airbase'.

**Press.** Click an airbase in the picker to choose it (a target selector: pressing the chosen one keeps it), then click 'Raise' on an air row. 'Find a site for an airbase' opens the Construction ledger's site finder armed on the Airbase.

| Arg | Type | Meaning |
|---|---|---|
| `airbase` | `entity_id (building)` | The chosen airbase; the press sends its tile. |
| `row` | `uint16 air roster row` | The row pressed (0..5). |

**Valid when:**
- The Military ledger is open (nav rail slot 7).
- Raise is DISABLED, its reason the press's hover tooltip (never ledger text), when: the nation's shelves cannot field the row ('Needs steel or iron ore and coal or fuel on the shelf.' - available_air_rows), there is no airbase ('No airbase to raise it at.'), hire_wing_check refuses the airbase, or the treasury's uncommitted part is below the class's hire credits. The goods leg is the seam's answer on the press. A military base hosts no wings: only airbases are listed.

**Expected output.** Issues gameplay.hire_wing {tile = the airbase's tile, unit_type = row} at the frame's end through the player's seat. A landed press shows its result above the theatres: 'Wing mustering.'. A refusal - 'Can't afford or supply it.', 'No airbase of yours there.' or 'Raising the wing failed.' - is the pressed row's Raise tooltip instead (Ben, 2026-10-30). A raised wing appears under 'Your wings' with its muster days left.

**Reason to select.** Raise air power at an airbase: fighters to hold the air, strike wings and helicopters to hit units, bombers for industry, drones and early warning to spot.

### `ledger.military_find_airbase_site` — Military ledger, Recruit tab, Air theatre tab: 'Find a site for an airbase' - shown only when your nation has no completed airbase.

**Press.** Click 'Find a site for an airbase'.

**Valid when:**
- Your nation holds no completed, non-decommissioned airbase.

**Expected output.** Closes the Military ledger and opens the Construction ledger on its Construction view with the site finder armed on the Airbase. No world change.

**Reason to select.** The airbase is the one door every wing is hired at, so with none the next move is to place one.

### `ledger.military_select_wing` — Military ledger, Recruit tab, Air theatre tab, 'Your wings': one row per wing of your nation - its type and what it is doing ('mustering, N d left', 'no mission', or '<mission> over N provinces').

**Press.** Click a wing's row.

| Arg | Type | Meaning |
|---|---|---|
| `wing` | `entity_id (wing)` | The row pressed. |

**Valid when:**
- The Military ledger is open (nav rail slot 7).

**Expected output.** Selects the wing: the Selection band shows its card (ledger.selection_wing_mission), the canvas outlines the provinces it flies over and rings its marker at the airbase. No world change.

**Reason to select.** Reach any wing from one list, wherever its airbase stands.

### `ledger.military_open_air_designer` — Military ledger, Design tab, Air theatre tab: one row per air class (Fighter, Strike / multirole, Strategic bomber, Attack helicopter, Strike drone, Recon / AWACS), its name a press with the missions it flies and its live design's numbers under it.

**Press.** Click the class name. Clicking the lit row of the class the designer is open on closes it (the toggle rule); clicking another class switches it. Either one, while a slot's draft is unsaved, keeps the designer open and asks Save or Discard (canvas.air_designer_save).

| Arg | Type | Meaning |
|---|---|---|
| `class` | `air_class (0 fighter .. 5 recon)` | The row pressed. |

**Valid when:**
- The Military ledger is open on Design, the Air theatre tab chosen.

**Expected output.** The unit designer takes the canvas region on the air class: the aircraft in the middle (a placeholder image until air art lands), one box per slot - Airframe, Armament, Avionics - beside it with a leader line, each showing the slot, the drafted item and its change; under it the design's HP, air attack, soft and hard attack, strategic, recon and range, its kit goods per wing, how many of your wings fly an older design, and the Save design / Revert row. Closes on the same press, its return control, Esc, or the Military ledger closing - asking first when a draft is unsaved. No world change.

**Reason to select.** See what each air slot holds, what research would open, and change the class's live design.

### `ledger.selection_wing_mission` — Selection band, the wing card: header (aircraft, the wing's type, its class and its airbase); left, its HP, morale, supply, muster days left, range and numbers; middle, the Mission buttons - None and only the missions its class flies - the active one lit; right, 'Provinces (n of 8)'.

**Press.** Click a mission. With provinces assigned it re-flies them on that mission; with none it is held on the card until a right-click names one. Clicking the lit mission stands the wing down - back to None, its provinces cleared (the toggle rule); the lit None does nothing.

| Arg | Type | Meaning |
|---|---|---|
| `mission` | `air_mission (0 none, 1 superiority, 2 tactical, 3 strategic, 4 recon)` | The button pressed. |

**Valid when:**
- A wing of yours is selected. A rival's card names its type, class, airbase and owner and stops there: no condition, no mission, no provinces, no presses (BL-068).
- A mission is DISABLED, with the seam's reason on hover, when air_mission_check would refuse it over the provinces already assigned: Strategic bombing while a province is held by a nation you are not hostile to ('Strategic bombing only over a nation you are hostile to: <place> is not').

**Expected output.** Issues gameplay.assign_air_mission at the frame's end (or, with no province yet, holds the choice on the card and sends nothing; a held choice is dropped once the wing flies a mission or is gone). The card shows 'Mission assigned.', 'Wing stood down.', 'Strategic bombing only over a nation you are hostile to.', 'Nothing to change.' or 'The wing can't fly that.'.

**Reason to select.** Choose what the wing does before naming where.

### `ledger.selection_wing_remove_province` — Selection band, the wing card's 'Provinces' column: one row per assigned province (its population centre's name, or 'Province N', and who holds it) with an 'x' press.

**Press.** Click 'x' beside a province.

| Arg | Type | Meaning |
|---|---|---|
| `province` | `province id` | The province removed. |

**Valid when:**
- A wing of yours is selected and flies at least one province.

**Expected output.** Issues gameplay.assign_air_mission with the rest of the list on the same mission; removing the last one stands the wing down, the mission staying held on the card for the next right-click.

**Reason to select.** Pull a wing back off a province, or make room under the eight-province cap.

### `ledger.nav_diplomacy` — Nav rail, slot 8 (the Diplomacy glyph), after Military.

**Press.** Click the Diplomacy glyph on the left icon rail.

**Valid when:**
- In-game

**Expected output.** Toggles the Diplomacy ledger open in the fold-out column; re-click closes; opening closes any other ledger. Opening on Nations arms the Nations lens, and closing the ledger, or leaving Nations for Wars, disarms it if it is still armed; a lens the player chose meanwhile stands. The lens paints only on the Planetary canvas: on Solar or Circumplanetary it stays armed and paints when the player descends. Two tabs, Nations (default) and Wars; re-clicking the ACTIVE tab closes the ledger (toggle rule), the other tab is a view change (ledger.diplomacy_tab). NATIONS: a dropdown of the nations holding ground, hostile first then by Alarm toward you (ledger.diplomacy_choose_nation), with the chosen nation below it - its colour swatch, an 'At war' or 'Truce' chip, the stance chips you -> them (Hostile, Friend, Offer sent, Neutral) and them -> you (Hostile, Friend, Offer pending, Neutral), and its Access, Trust and Alarm toward you as signed bars over [-100, 100] with the figure and a trend arrow over the last four ticks (green when the move is good for you; Alarm's bar is amber above zero). Hovering a bar shows the value, its band (adverse, wary, neutral, favourable, trusted), the four-tick change, its largest cause - the conduct with the largest decayed share of that value on its side, e.g. 'Largest cause: trade (+12.0)' - and, while the nation still carries an inherited grudge, the war that seeded it with its region and year ('Seeded by an old war: the seat sacked at <region>, 1196 CE'; RELATIONS.md § Where a grudge lands), then the war that links the pair, if any (the open war, else the last one). Its detail and presses follow (ledger.diplomacy_choose_nation). Closing the ledger by any path closes an open declaration without effect. Explanation is a tooltip: a disabled press says why on hover.

**Reason to select.** Answers 'who could I fight, who might fight me, and what would it cost?'. Read it before declaring war, and to see who is alarmed by you.

### `ledger.nav_space` — Nav rail, slot 9 (the satellite glyph), after Diplomacy.

**Press.** Click the satellite glyph on the left icon rail.

**Valid when:**
- In-game

**Expected output.** Toggles the Space ledger open in the fold-out column; re-click closes; opening closes any other ledger. No lens on open. Five tabs - Launch (default), Assets, Stations, Prospecting, Crew; re-clicking the ACTIVE tab closes the ledger (toggle rule), another tab is a view change (ledger.space_tab).

**Reason to select.** Answers 'what does my nation have in space, and what can it launch next?'.

### `ledger.space_tab` — Space ledger (nav rail slot 9; docs/ui/ledgers/space.md), the Launch / Assets / Stations / Prospecting / Crew tab strip.

**Press.** Click a tab.

**Valid when:**
- The Space ledger is open.

**Expected output.** Shows that view. Re-clicking the active tab closes the ledger. LAUNCH: the class picker, the destination picker and the quote (ledger.space_launch). ASSETS: one row per satellite, station core, crewed mission and rover of yours that is not lost - class (and a satellite's role), node, state (in transit with its arrival month / active / decaying), upkeep per month, 'in coverage' or 'out of coverage' (coverage is reach only: every order lands at once). A station row selects that station (the Selection band's station element, ledger.selection_station_slot); a satellite row expands in place (ledger.space_retask). STATIONS: the inventory - one row per station you hold, 'Station - <node> (WxH, N modules)'; a row press selects that station and the Selection band manages it (ledger.selection_station_slot). A selector: re-pressing the selected row keeps it selected. PROSPECTING (BL-1836, ledgers/space.md § The Prospecting view): a body combo heads the view (ledger.space_prospect_body) - every body that can be prospected (any body with ground other than the home world), mapped or not; the chosen body is drawn as a flat map fit to the column, its prospected provinces in their terrain colours with province borders and unprospected ground dark (hovering a prospected province names it; a press on the map opens that body's Planetary canvas - a door, not a toggle). Under the map: 'p of n provinces prospected' (or 'Nothing prospected yet'), 'Mapped m / r regions from orbit', 'Found: <goods>' (the goods its prospected provinces hold), then (BL-1815, ledgers/space.md § Prospecting: how, and who) who prospects there and how to start: 'Prospecting: <n rover(s)>[, <n Survey satellite(s)>] - p provinces a month' naming the nation's active rovers on the body's surface and their combined rate (read from the prospecting rule, space_prospect_rate); with none, 'Nothing prospects here.' and what to send - 'Send a rover: Launch view, class Rover, to this body's surface.'; when every mapped province is prospected, 'Prospecting waits for mapping: a Survey satellite at this body, or an Observatory with it in coverage, maps more.'; 'Every province prospected.' when the body is done. Then 'N provinces open to a base' (fully prospected, held by no nation). CREW: the astronaut pool, its cap (per running Astronaut Training Centre), the centres built and running, astronauts trained per month (0 at the cap), then each station's crew aboard against crew needed and each crewed mission's crew.

**Reason to select.** Move between the five questions the ledger answers.

### `ledger.space_prospect_body` — Space ledger (nav rail slot 9; docs/ui/ledgers/space.md § The Prospecting view), the body combo heading the Prospecting tab.

**Press.** Open the combo and press a body.

| Arg | Type | Meaning |
|---|---|---|
| `body` | `a body with ground other than the home world, by name` | The body the Prospecting view shows. The combo lists every body that can be prospected (any body with ground other than the home world, mapped or not), ascending body id, each item '<body> - p of n provinces prospected' (or '<body> - nothing prospected yet'). |

**Valid when:**
- The Space ledger is open on its Prospecting tab.
- At least one body off the home world has ground (otherwise the view reads 'No body off the home world has ground to prospect.').

**Expected output.** The view shows that body: its flat map (prospected provinces in their terrain colours with province borders, unprospected ground dark), then its lines - provinces prospected of the total, regions mapped, goods found, who prospects there and at what rate or what to send, and the provinces open to a base (ledger.space_tab, PROSPECTING). A SELECTOR, exempt from the toggle rule: re-pressing the chosen body keeps it chosen. The choice holds while the ledger is open and across reopenings; a body the combo no longer offers falls back to the first. Default: the first body offered.

**Reason to select.** See which provinces of a body are prospected and where the known ground lies, to decide where a rover goes next or where a base can be founded.

### `ledger.space_launch` — Space ledger (nav rail slot 9; docs/ui/ledgers/space.md), Launch view: the pad selector (BL-1807; drawn when the nation holds two or more working pads), the boost header ('Boost b / cap  (+r a day)': what the chosen pad has banked, its cap and its daily intake; 'Boost - no staffed Launchpad on this body.' without one), the class picker (Satellite, Station core, Crewed mission, Rover), the satellite's Role picker (Comms, Navigation, Observation, Survey), the destination list, the quote and the Launch press.

**Press.** Pick a pad when the selector shows, pick a class (and a role for a satellite), press a destination row, then press Launch.

| Arg | Type | Meaning |
|---|---|---|
| `pad` | `a working Launchpad of the nation's, by its body` | BL-1807 (pad selector; ledgers/space.md § Choosing the pad): with two or more working pads (completed, staffed, not idle), the view heads with one row per pad - '<body> pad - boost b / cap', the home pad first, then ascending body id - and the lit row is the pad the launch rises from. A SELECTOR: re-pressing the lit row does nothing; pressing another switches the origin and clears the chosen destination. Default: the home pad; a chosen pad that stops working falls back to it. One working pad draws no selector. The boost header, the destination rows (their boost, delta-v and days, measured from the chosen pad's surface; that surface is no destination), the quote and the press all follow the chosen pad. |
| `class` | `Satellite | Station core | Crewed mission | Rover` | The class picker - a selector: re-pressing the active class does nothing. Changing class clears the destination. |
| `role` | `Comms | Navigation | Observation | Survey` | A satellite's role; a role not researched says so on hover. |
| `node` | `orbital node` | A destination row: every node the class may go to (space_launch_legal_node), each with its free slots of capacity (a slot-holding class - satellite, station core - lists only nodes with a slot free), the boost a launch there needs (plain when the chosen pad holds it; greyed with '~n d' when short, its hover 'Needs N boost; the pad holds B - ready in ~n days at full intake'), and the path's thrust cost and days from the chosen pad's surface. Pressing the chosen row again un-chooses it. |

**Valid when:**
- A destination is chosen (Launch is disabled with 'Choose a destination first.' otherwise).
- The quote (quote_space_launch; for a station core also quote_found_station) is clear. A refused quote disables Launch and prints the refusal beside it, in the seam's own reasons: not researched (Rocketry or the payload's key), no staffed Launchpad on the body it launches from, every slot at the node held, no path, the home shelf cannot fill the goods, the treasury cannot pay, or for a core not enough astronauts. A pad short of boost refuses with what it holds, what the launch needs and the wait: 'The launchpad holds B of the N boost this launch needs: ready in ~n days at full intake.' (the wait assumes the pad's full daily intake; a short shelf or treasury slows it).

**Expected output.** The quote above the press: the whole cost; the boost the launch spends against what the chosen pad has banked; launch and thrust credits; travel in months and days; for a station core the crew drawn. Launch issues, with from_body = the chosen pad's body, gameplay.space_launch (satellite, crewed mission, rover) or gameplay.space_found_station (station core). The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the ledger's message line under the tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Put a satellite, a station core, a crew or a rover into space, knowing its price first.

### `ledger.space_retask` — Space ledger (nav rail slot 9; docs/ui/ledgers/space.md), Assets view: a satellite row, expanded in place, and its Retask role presses.

**Press.** Click a satellite row to expand it (click again to fold it), then click a role under 'Retask'.

| Arg | Type | Meaning |
|---|---|---|
| `role` | `Comms | Navigation | Observation | Survey` | The role pressed. |

**Valid when:**
- The role is not the satellite's own (disabled: 'It already holds this role.') and its key is held (disabled: 'Not researched yet.').

**Expected output.** Issues gameplay.space_retask_satellite. It lands at once, in coverage or out (signal delay is retired, NR-1284). The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the ledger's message line under the tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Give a satellite the job its node needs now.

### `ledger.selection_station_slot` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). The grid: 5x3, 7x5 or 9x7 slots drawn as they are, each sized to fit the column, the core ('Core') at the centre, each fitted module by its short tag (where the cell is wide enough), edge slots outlined, a module stopped by a shortfall outlined red, an edge-only module off the edge outlined amber. The budgets in the centre column: Power, Crew room, Life support, Crew, each supply / demand, red when short.

**Press.** Click a grid slot. Click the picked slot again to un-pick it.

| Arg | Type | Meaning |
|---|---|---|
| `slot` | `grid slot` | row * width + col; the core's centre slot does nothing. |

**Valid when:**
- The selected station is yours (a rival's opens incognito: no levers).
- Not spectating (a spectator sees the station without levers).

**Expected output.** An EMPTY slot reads 'Slot N: choose a module' over the module list, whose rows are now live (ledger.selection_station_fit_module). A FILLED slot reads its module's name with Remove and Move (ledger.selection_station_remove_module, ledger.selection_station_move_module). With nothing picked the list reads 'Press a slot to fit, remove or move.' and its rows are greyed. Hovering a slot names its module and state (working, stopped - a budget falls short, idle - needs an edge slot, refitting, in transit) and whether it is an edge slot.

**Reason to select.** See the station as it is and choose what goes where.

### `ledger.selection_station_fit_module` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). The right column's module list: every module research has unlocked, one row each with its power, crew, life support and room, and its boost and credit quote; the list heads with the module launch's boost need.

**Press.** Pick an empty slot (ledger.selection_station_slot), then click a module's name.

| Arg | Type | Meaning |
|---|---|---|
| `module` | `station_module_kind` | The row pressed; only researched kinds are listed. |

**Valid when:**
- Disabled with its reason on hover: 'Press an empty slot first.', 'Needs an edge slot.' (Dock, Shipyard on an inner slot), 'Not enough astronauts to crew it.', or the module launch's refusal - a pad short of boost says what it holds, what the launch needs and 'ready in ~n days at full intake'. The list heads with 'Needs N boost; B banked', greyed with the wait when short.

**Expected output.** Issues gameplay.space_fit_module. The module launches to the station's node and takes the slot; it counts in the budgets once it arrives. The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Give a station power, crew room, research, a dock - whatever its role needs.

### `ledger.selection_station_remove_module` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). A filled slot picked: Remove, beside the module's name at the head of the right column.

**Press.** Click Remove.

**Valid when:**
- A module (not the core) is in the picked slot.

**Expected output.** Issues gameplay.space_remove_module: the slot frees, nothing is refunded. The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Free a slot for a module the station needs more.

### `ledger.selection_station_move_module` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). A filled slot picked: Move, beside Remove at the head of the right column, then an empty grid slot.

**Press.** Click Move (it reads 'Moving - press an empty slot'; click it again to disarm), then click an empty grid slot.

**Valid when:**
- The module has arrived.

**Expected output.** Issues gameplay.space_refit_module from the picked slot to the pressed one: a launch-free refit, working again three months later. The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Put an edge module back on the edge after an upgrade, or rearrange a station.

### `ledger.selection_station_save_template` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). The template row, top left: the name field and 'Save layout'.

**Press.** Type a name, then click Save layout.

| Arg | Type | Meaning |
|---|---|---|
| `name` | `string, 1..64 bytes` | The template's name; an existing name is overwritten. |

**Valid when:**
- A name is typed (Save is disabled with 'Name the template first.' otherwise).

**Expected output.** Issues gameplay.space_save_template with the station's current layout (each slot's module kind, the centre empty) at its grid size. The template appears on the template row as 'Apply <name>' with its 'x' (delete). The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Keep a working layout to repeat on the next station.

### `ledger.selection_station_apply_template` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). The template row, top left: each saved template's 'Apply <name>' and its 'x' (delete); hovering Apply gives the template's grid size and module count.

**Press.** Click 'Apply <name>' (or its 'x' to delete it).

**Valid when:**
- The template is yours.

**Expected output.** Apply issues gameplay.space_apply_template on the selected station: a launch per slot not yet filled to match; the message says how many launched and how many were skipped. Delete issues gameplay.space_delete_template. The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Fit a station to a known layout in one press.

### `ledger.selection_station_upgrade` — Selection band, the station element (SELECTION.md § The station element): select your station - press its mark on the Circumplanetary canvas, or its row in the Space ledger's Stations view - and the band shows it in three columns: the template row over the grid (left), the budgets, node, upkeep and Upgrade (centre), the module list (right). The centre column, under the budgets, node and upkeep: 'Upgrade to 7x5' / 'Upgrade to 9x7' with the truss launch's cost.

**Press.** Click Upgrade.

**Valid when:**
- The grid is not at its largest; the upgrade's key is held ('Not researched yet.'); the truss launch's quote is clear (its refusal on hover; a pad short of boost says what it holds, what the launch needs and 'ready in ~n days at full intake'). Under the press: 'Needs N boost; B banked', greyed with the wait when short.

**Expected output.** Issues gameplay.space_upgrade_station: the grid grows one ring, the core still central and every module keeping its place; an edge module no longer on the edge goes idle. The press queues a space_command that app::render sends through apply_space_command (src/world/space_command.hpp) - the same seam an agent's command takes, with its full validation; not a second write path. The seam's answer is the message line at the foot of the element's centre column, and the Space ledger's under its tabs ('<verb>: done.' or '<verb>: refused - <why>').

**Reason to select.** Room for more modules.

### `ledger.diplomacy_tab` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), the 'Nations' / 'Wars' tab strip.

**Press.** Click 'Nations' or 'Wars'.

| Arg | Type | Meaning |
|---|---|---|
| `tab` | `enum (nations|wars)` | The view. |

**Valid when:**
- The Diplomacy ledger is open.

**Expected output.** Switches the view; re-clicking the active tab closes the ledger. WARS: every open war in the world, the player's first. Each side is its leader then its joiners ('Arn, Bel  vs  Kesh'), with the war score as a centred bar (from your side on your war, else the declarer's); the bar's hover gives the score, the days since the war opened and every member's exhaustion. A war the player is not in is ONE LINE, its sides and its score bar; pressing the sides expands it (ledger.diplomacy_war_expand). The player's war, and an expanded one, list the goals as rows (ledger.diplomacy_goal_row): on the player's war under 'Taking' (its side's goals) and 'Defending' (the other side's), on any other under each '<leader>'s side'; 'Not yet answered.' for an unanswered defender. On the player's wars: Answer (ledger.diplomacy_answer); as a side's leader, requests to join its side (ledger.diplomacy_join_request), separate peace offers from joiners across, and the peace presses (ledger.diplomacy_offer_peace / ledger.diplomacy_impose_peace) or a pending offer's terms with Accept / Refuse; as a joiner, the separate peace (ledger.diplomacy_separate_peace); and Capitulate (ledger.diplomacy_capitulate). On an expanded war the player is not in: Ask to join (ledger.diplomacy_ask_to_join). Then every standing truce with its ticks left.

**Reason to select.** Wars answers 'who is fighting whom, and how is each war going?'; Nations is the default.

### `ledger.diplomacy_choose_nation` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the nation dropdown at the head of the view. A cross-cutting selector, exempt from the toggle rule. A press on a nation under the Nations lens makes the same choice.

**Press.** Open the dropdown and click a nation. Or, with the Nations lens active, click a nation's ground or border on the Planetary canvas: this opens the ledger on Nations if it is closed.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The nation chosen. |

**Valid when:**
- For the dropdown, the Diplomacy ledger is open on Nations.
- For the canvas press, the Nations lens is active, the nation is not the player's own (that press only selects it), and no declaration is open (a press on a goal province is its pick, and any other leaves the ledger where it is).

**Expected output.** Shows the chosen nation (choosing another closes an open declaration on the last one without effect): your Access / Trust / Alarm toward them (the same bars); Power - their reach (bodies with a building), market share and GDP a year beside yours (public figures; a rival's treasury is never shown); front strength - the summed unit strength each side stands on the fronts you share, or 'no border'; trade exposure - the share of your imports landed from them and of your exports landed to them over the last four ticks this session watched ('No ticks watched yet' before two samples); the friendship press (ledger.diplomacy_offer_friendship, ledger.diplomacy_withdraw or ledger.diplomacy_accept_friendship); the Embargo press (ledger.diplomacy_embargo); and Declare war (ledger.diplomacy_declare_open) - or, at war, the war score from your side with 'Offer peace', which opens the Wars tab's composer for that war.

**Reason to select.** Weigh a nation before acting on it: how it feels about you and you about it, what you would face, and what a war would cut.

### `ledger.diplomacy_declare_open` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Declare war' press. The canvas right-click attack on a nation the player is not hostile to opens the same declaration (canvas.unit_right_click_attack).

**Press.** Choose a nation and press 'Declare war'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The target. |

**Valid when:**
- No war stands between you (the row shows the score and Offer peace instead).
- No truce stands (the press is disabled: 'A truce stands for N more ticks.').

**Expected output.** The row turns into THE DECLARATION in place: 'Declare war on <nation>'; Goals (n of 3) with each chosen province named by the population centre it holds and an x to remove it; Justifications - Grievance, Embargo, Lost ground, Friend attacked - each marked holding (+, green) or not (-); the Price - the Trust every other nation loses toward you and the Alarm it gains, summed ('Justified: the price is halved.' when one holds); then the Declare and Cancel presses (ledger.diplomacy_declare, ledger.diplomacy_cancel), placed under the sum so they stay on screen at the 1280x720 floor; then 'Whose opinion turns': one row per nation whose Trust or Alarm band toward you the price would move, as words ('<nation>: Trust favourable -> wary, Alarm neutral -> wary'; the target marked '(target)', a neighbour '*'), larger moves first, neighbours first among equals; a row's hover gives the figures before and after ('No nation's band would change.' when none). Then 'May join them' (the target's friends, and each nation whose sentiment toward you would hold a declaration's motive once the price is charged) and 'May join you' (each nation hostile to the target or at war with it), a nation per row, 'None.' when empty. Public facts only. The price is war.hpp's declaration_price, exactly what declare_war charges, recomputed as goals change. While it is open the canvas outlines every province of the target in orange and the chosen ones in red, thicker (canvas.diplomacy_goal_pick); the column scrolls the declaration's head to its top. Sends nothing.

**Reason to select.** See what a war would cost before it is declared.

### `ledger.diplomacy_declare` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), the declaration's 'Declare' press.

**Press.** With 1 to 3 goals chosen, press 'Declare'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The target. |
| `goals` | `1 to 3 province ids` | The goals chosen on the canvas. |

**Valid when:**
- At least one goal (disabled otherwise: 'Choose at least one goal on the map.').
- The declaration would be accepted - declaration_price is valid (disabled otherwise: 'A truce stands.', 'A war already stands between you.' or 'The declaration would be refused.').

**Expected output.** Issues gameplay.declare_war with the chosen goals and closes the declaration. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. Landed: 'War declared on <nation>.', the row reads At war with the score, and the Wars tab lists the war. Opened by a right-click attack, it instead files the unit-order request: every march is checked first, then declare_war (or answer_war) with these goals, then the marches (canvas.unit_right_click_attack); that outcome, a refusal included ('Can't attack there.', 'Couldn't declare war...'), is also the ledger's result line.

**Reason to select.** Go to war for named ground, having seen the price.

### `ledger.diplomacy_cancel` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), the declaration's 'Cancel' press; Escape does the same.

**Press.** Press 'Cancel', or Escape.

**Valid when:**
- The declaration or the answer picker is open.

**Expected output.** Closes it with no effect: no goal kept, no attack filed, nothing sent; the canvas outlines go. On Escape's ladder it comes after the exit confirm and an open system menu (Escape closes those first), and before the menu's own opening. The declaration also closes by itself, with no effect, the moment it can no longer be seen: switching tab (including Offer peace's jump to Wars), expanding another row, folding its row, or closing the ledger.

**Reason to select.** Back out of a declaration.

### `ledger.diplomacy_offer_friendship` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Offer friendship' press (neither friends nor an offer either way).

**Press.** Press 'Offer friendship'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The row. |

**Valid when:**
- Not at war ('At war: only peace ends a war.') and not hostile toward them ('You are hostile toward them.') - the press is disabled with that reason.

**Expected output.** Issues gameplay.offer_friendship. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** Court a nation.

### `ledger.diplomacy_withdraw` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Withdraw' press (you are friends, or your offer is pending).

**Press.** Press 'Withdraw'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The row. |

**Valid when:**
- Not at war (disabled: 'At war: only peace ends a war.').

**Expected output.** Issues gameplay.return_to_neutral, ending the friendship or taking back the offer. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** End a friendship or take back an offer.

### `ledger.diplomacy_accept_friendship` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's 'Accept friendship' press (they have offered).

**Press.** Press 'Accept friendship'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The row. |

**Valid when:**
- Their offer is pending.

**Expected output.** Issues gameplay.accept_friendship. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** Take a friendship offered.

### `ledger.diplomacy_embargo` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Nations tab, the chosen nation's Embargo / Lift press - a toggle (diplomacy.md § 5): it reads 'Embargo' while none stands, and 'Lift' in the active button colour while your embargo of that nation stands.

**Press.** Press 'Embargo' to enact; press 'Lift' (the same control, active) to repeal.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The row: the nation embargoed. |

**Valid when:**
- Always live. The verb's own refusals (an embargo already standing, none to lift, not a nation) come back as the ledger's result line.

**Expected output.** Issues gameplay.set_embargo with order 1 (Embargo) or 0 (Lift). The press queues a corp_command that app::render sends at the frame's end through player_command. Landed: 'Embargo on <nation> in force.' and the press reads Lift; or 'Embargo on <nation> lifted.' and it reads Embargo again. Refused: 'Refused: an embargo on <nation> already stands.', 'Refused: no embargo on <nation> stands.' or 'Refused: <nation> is not a nation you can embargo.'.

**Reason to select.** Shut a nation's goods out of your markets (see gameplay.set_embargo), or lift it to let them back in.

### `ledger.diplomacy_answer` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, 'Answer' on a war declared on the player that it has not answered. The front card's 'Answer' and the war notice's 'Answer' open the same flow.

**Press.** Press 'Answer', click 1 to 3 of the declarer's provinces on the canvas (canvas.diplomacy_goal_pick), then press the picker's 'Answer'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The declarer. |
| `goals` | `1 to 3 province ids` | The declarer's provinces you name as goals. |

**Valid when:**
- The war is unanswered.
- At least one goal (the picker's Answer is disabled otherwise).

**Expected output.** The first press opens the goal picker in place ('Answer <nation>', 'Answering is free.'); the second issues gameplay.answer_war with the goals. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. Landed: 'You answered <nation>.'. Cancel or Escape closes the picker without effect.

**Reason to select.** Name ground of your own: until you answer you have no goals, so a peace can cede you nothing (you may already push and fight).

### `ledger.diplomacy_offer_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is party to with no offer pending: 'Offer peace' opens the composer; 'Offer white peace' and 'Offer cession' send.

**Press.** Press 'Offer peace'. Then either press 'Offer white peace', or tick provinces under 'They cede to you' (your goals you hold that are still theirs) or 'You cede to them' (their goals they hold that are still yours) - one side at a time, at most three - and press 'Offer cession'. 'Close' shuts the composer.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The other party. |
| `terms` | `white | cession(provinces, to you or to them)` | The terms. |

**Valid when:**
- A province that would be the loser's last stays enabled (Ben, 2026-11-09); its tooltip says ceding it ends the loser, and once the ticked terms take every province the loser owns the composer says so ('These terms cede <nation>'s last province: its nation ends.' / 'These terms cede your last province: your nation ends and the campaign is lost.'). A pending offer whose terms would end a nation says so beside Accept / Refuse.
- Offer cession is disabled until the ticked terms are legal (check_peace_terms; 'Tick the provinces to be ceded.' / 'Those terms are not legal now.').
- For 12 months after the other side refuses the player's offer, 'Offer peace' is disabled ('Your last offer was refused: you may offer again in N months.'; NR-1120).

**Expected output.** Issues gameplay.offer_peace (order 0 white, 1 cession to you, 2 cession to them). The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. The war then shows 'Your offer stands: <terms>.'.

**Reason to select.** End a war: only peace ends one.

### `ledger.diplomacy_impose_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war whose score stands at 100 in the player's favour: 'Impose peace' replaces 'Offer peace'; 'Impose white peace' and 'Impose cession' send.

**Press.** As ledger.diplomacy_offer_peace, with Impose in place of Offer.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The other party. |
| `terms` | `white | cession` | The terms. |

**Valid when:**
- The war score stands at 100 from your side.
- As ledger.diplomacy_offer_peace.

**Expected output.** Issues gameplay.impose_peace: the peace concludes on your terms without acceptance. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** Take what the war has won.

### `ledger.diplomacy_accept_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, 'Accept' under a peace offer the other party made ('<nation> offers <terms>.').

**Press.** Press 'Accept'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The offerer. |

**Valid when:**
- Their offer is pending.

**Expected output.** Issues gameplay.accept_peace; the war closes on its terms (refused if they no longer hold). The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** Take the peace offered.

### `ledger.diplomacy_refuse_peace` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, 'Refuse' under a peace offer the other party made.

**Press.** Press 'Refuse'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The offerer. |

**Valid when:**
- Their offer is pending.

**Expected output.** Issues gameplay.refuse_peace; the offer is erased and the war goes on. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head.

**Reason to select.** Fight on for better terms.

### `ledger.diplomacy_ask_to_join` — Diplomacy ledger (nav rail slot 8; docs/ui/ledgers/diplomacy.md), Wars tab, on a war the player is not in: 'Ask to join' opens the request composer; '<leader>'s side' chooses the side; 'Ask' sends, 'Cancel' closes.

**Press.** Expand the war (ledger.diplomacy_war_expand), press 'Ask to join'. Press one side's '<leader>'s side' (pressing the chosen side again clears it), tick 1 to 3 provinces under 'Goals', read the price, press 'Ask'.

| Arg | Type | Meaning |
|---|---|---|
| `side` | `enum (declarer's | defender's)` | The side to join, named by its leader. |
| `goals` | `1 to 3 province ids` | Land provinces of the other side's members that the chosen side has not named, each listed with its owner. |

**Valid when:**
- The player is not a member of the war.
- No request of the player's on this war is pending (the row reads 'Your request to join <leader>'s side waits on its answer.' instead).
- For 12 months after the leader refuses, 'Ask to join' is disabled ('Your last request was refused: you may ask again in N months.').
- 'Ask' is disabled until a side and a goal are chosen ('Choose a side.', 'Tick at least one goal.'), and while the join would be refused ('You are already at war with <nation>.', 'A truce stands with <nation>.', 'You are at war with <nation>, on that side.', 'The request would be refused.').

**Expected output.** The composer shows the join's price before anything is sent: the summed Trust every other nation loses toward you and the Alarm it gains ('Justified: the price is halved.' when a justification holds) - war.hpp join_price, exactly what accepting charges. 'Ask' issues gameplay.request_join_war (counterparty the chosen side's leader, subject the other's) and closes the composer. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. Landed: 'You asked <leader> to take you into the war.'.

**Reason to select.** Fight a nation already at war by joining the side against it, having seen the price.

### `ledger.diplomacy_join_request` — Diplomacy ledger, Wars tab, on a war whose side the player leads: '<nation> asks to join your side, naming <goals>.' with 'Accept' and 'Refuse'.

**Press.** Press 'Accept' or 'Refuse' under the request.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The asker. |

**Valid when:**
- The player leads the side asked for, and the request is pending.

**Expected output.** 'Accept' issues gameplay.accept_join (the asker joins your side, at war with every member across, and pays a declaration's price); 'Refuse' issues gameplay.refuse_join (it may not ask again in this war for a year). The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. Landed: '<nation> joined your side.' / 'You turned <nation> away.'.

**Reason to select.** Take an ally into your war, or keep the war yours.

### `ledger.diplomacy_separate_peace` — Diplomacy ledger, Wars tab. On a war the player joined: 'Separate peace' opens the composer ('They cede to you', 'You cede to them', 'Offer white peace', 'Offer cession', 'Close'); a pending offer from the other side's leader shows its terms with 'Accept' / 'Refuse'. On a war whose side the player leads: '<joiner> offers a separate peace: <terms>.' with 'Accept' / 'Refuse'.

**Press.** As a joiner: press 'Separate peace', then 'Offer white peace', or tick provinces on one side (at most three) and press 'Offer cession'. Under a pending offer: press 'Accept' or 'Refuse'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The other party: the other side's leader (the player a joiner), or the joiner across (the player a leader). |
| `terms` | `white | cession(provinces, to you or to them)` | White, or a cession of goals the gainer itself named on the other's ground, held by the gainer's side. |

**Valid when:**
- The player and the other party are a joiner and the other side's leader in one open war.
- One pending separate offer per joiner; while the player's own stands the row reads 'Your separate peace offer stands: <terms>.'.
- For 12 months after the other party refuses the player's offer, 'Separate peace' is disabled ('Your last offer was refused: you may offer again in N months.').
- 'Offer cession' is disabled until a province is ticked.

**Expected output.** Issues gameplay.offer_peace (order 0 white, 1 cession to you, 2 cession to them), gameplay.accept_peace or gameplay.refuse_peace with the other party. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. A concluded separate peace takes the joiner alone out of the war; it goes on for everyone else.

**Reason to select.** Leave a war that is not yours to win without ending it for your side.

### `ledger.diplomacy_capitulate` — Diplomacy ledger, Wars tab, on a war the player is in (leader or joiner), beside the peace presses: 'Capitulate' opens the confirm; its 'Capitulate' sends, 'Cancel' closes.

**Press.** Press 'Capitulate', read what it cedes, press the confirm's 'Capitulate'.

| Arg | Type | Meaning |
|---|---|---|
| `nation` | `entity_id (nation)` | The other side's leader (names the war). |

**Valid when:**
- The player is a member of the war.
- Hidden while the peace or separate-peace composer is open.

**Expected output.** The confirm lists every goal the other side named on your ground, held or not, each 'to <namer>' and '(held by them)' where they hold it ('No goal is named on your ground: nothing is ceded.' when none); says the war ends with your side's members leaving at a white peace (a leader) or that you alone leave (a joiner); and warns 'This cedes your last province: your nation ends and the campaign is lost.' when it would. The confirm issues gameplay.capitulate. The press queues a corp_command that app::render sends at the frame's end through player_command - the same apply_corp_command an agent reaches, with its full re-validation; the result is the line at the ledger's head. Landed: 'You capitulated.'.

**Reason to select.** The war is lost: give up the ground it was fought for and stop the bleeding now.

### `ledger.diplomacy_war_expand` — Diplomacy ledger, Wars tab: the sides line of a war the player is not in.

**Press.** Press the sides ('<declarer side>  vs  <defender side>').

| Arg | Type | Meaning |
|---|---|---|
| `war` | `the war's two leaders` | The war. |

**Valid when:**
- The player is not a member of the war (its own war is always drawn whole).

**Expected output.** A toggle: expands the war in place to its goal rows under each '<leader>'s side' and its Ask to join press; pressing it again folds it to one line (and closes an open request composer on it). Sends nothing.

**Reason to select.** See what another war is being fought for, before joining it or not.

### `ledger.diplomacy_goal_row` — Diplomacy ledger, Wars tab: a goal's row - its province, a state word and a progress bar - under 'Taking' / 'Defending' or a '<leader>'s side'.

**Press.** Press the province's name.

| Arg | Type | Meaning |
|---|---|---|
| `province` | `province id` | The goal. |

**Valid when:**
- The war is the player's, or is expanded.

**Expected output.** Centres the Planetary canvas on the province (its anchor tile; the canvas descends to that body's surface). The row reads 'Held' (green) when the side that named it holds the province (province_holder, the war score's read), 'Contested' (amber) when that side controls some of its tiles, 'Not held' otherwise; the bar and its percentage are the share of the province's tiles that side controls (tile_controller: the occupier, else the owner). The hover names who named it, on whose ground, and the tiles held of the total. Sends nothing.

**Reason to select.** See how each goal stands and go to it.

### `ledger.selection_launch_lander` — Selection band, a body's element, beside its Survey section: the Launch Lander press (docs/ui/SELECTION.md § The body element's order is Launch Lander).

**Press.** Select a body, then press 'Launch Lander'. It is a toggle: a second press folds the order away, as Esc does and as selecting anything else does.

**Valid when:**
- App is in game, a nation is seated and not spectating, and the selected body is neither the star nor the home world.
- Off, with one line saying the first thing missing: the Off-World Bases technology; the body mapped from orbit; a province prospected there (a rover does that) and still free; a Launchpad of the player's on another body; room under the base limit, Landers in flight counted.

**Expected output.** Unfolds the order in the element and opens the body's surface canvas with every province a base could stand in washed. Issues no command.

**Reason to select.** To see what a base on this body would cost, from which Launchpad, and to order it.

### `ledger.selection_lander_pad` — The unfolded Launch Lander order: the From dropdown of the player's Launchpads on other bodies.

**Press.** Open the dropdown and press a Launchpad. A selector: the chosen row stays chosen.

| Arg | Type | Meaning |
|---|---|---|
| `pad` | `entity_id (building)` | A Launchpad of the player's, named by body and place. One that cannot launch is listed with its reason. |

**Valid when:**
- The Launch Lander order is unfolded.

**Expected output.** The order is priced from that pad: its market, rockets, boost, people and travel days. Issues no command.

**Reason to select.** To launch from the pad that holds the rocket, the boost and the goods.

### `ledger.selection_lander_site` — The unfolded Launch Lander order: the landing-site list, and the washed provinces on the body's surface canvas.

**Press.** Press a row, or any ground of a washed province on the map. A toggle: pressing the chosen one un-picks it.

| Arg | Type | Meaning |
|---|---|---|
| `site` | `province` | A fully prospected province no nation holds. The row gives its landing tile and the goods in its ground. |

**Valid when:**
- The Launch Lander order is unfolded.
- No Lander of the player's is already flying to that province (its row is greyed).

**Expected output.** The Lander will come down there: the row lights, the province is washed brighter, and a row press frames it on the map. Issues no command.

**Reason to select.** The base claims the whole province it lands in, so pick the ground worth holding.

### `ledger.selection_lander_launch` — The unfolded Launch Lander order: the Launch press above the price.

**Press.** Press 'Launch'.

**Valid when:**
- A landing site is picked.
- Everything gameplay.space_launch_lander requires: the press is off with the quote's one reason otherwise, and the short costs read red.

**Expected output.** Issues gameplay.space_launch_lander for the chosen pad and site. Every cost is spent, the order folds, and the element says the Lander is on its way and the day it is due. A notice follows when it lands or is lost (chrome.war_notice).

**Reason to select.** Found the base.

### `ledger.military_space_design` — Military ledger (nav rail slot 7), Design tab, Space theatre: one LINE per hull class a nation may build - Tug, Frigate, Cruiser - reading the hull and its saved design's name when it has one ('Frigate: Lancer'); a hull with no saved design is dimmed. The design's delta-v, cargo, firepower, armour and hull points (or 'No saved design', the Cruiser 'built at a Shipyard only') are the row's HOVER, not a second line (BL-1819). Under the rows, 'Obsolete designs': a checkbox per hull with a saved design, labelled with its title.

**Press.** Press a hull row: a TOGGLE that opens the space design canvas on that hull (ledger.space_design_canvas); pressing the row of the hull the canvas is open on closes it. Tick or untick an Obsolete designs checkbox: queues gameplay.space_set_design_obsolete for that hull (a spectator's checkboxes are disabled).

| Arg | Type | Meaning |
|---|---|---|
| `hull` | `2 Tug, 3 Frigate, 4 Cruiser; 0 Hauler and 1 Lander are retired (rejected_retired)` | The hull the canvas opens on. |
| `obsolete` | `bool, per hull with a saved design` | BL-1819: the checkbox's new state - ticked marks the design obsolete (Recruit's Space tab hides it behind 'Show obsolete (n)'), unticked makes it live again. It refuses nothing: an obsolete design can still be raised when shown. |

**Valid when:**
- The Military ledger is open on Design, Space theatre.

**Expected output.** A row press: the canvas region shows the space design canvas on that hull; the ledger stays open beside it; no world change. A checkbox press: the design's obsolete mark flips through the space seam, and the Recruit Space tab hides or shows its rows.

**Reason to select.** Open a hull's design to trade reach against payload and armour before raising a ship.

### `ledger.space_design_canvas` — The space design canvas: a full-canvas takeover on one space hull (title 'Space design - <hull>'), opened from a Design Space row. No hull picker (BL-1819: the Design Space rows list the hulls; the title is the canvas's one header). The hull drawn with its slots on it stern to bow - Drive, Tanks, then Armour and Armament (Frigate, Cruiser) or Debris arm (Tug) - each a box naming the module fitted or '(empty)', a changed box marked; the open slot's module list at the right; a stats strip - delta-v empty and laden, mass dry and with a full tank, upkeep a month, tank, cargo, berths, crew, firepower, armour, hull points, kit goods; the design's name field (BL-1819; its hint the hull's name, holding the saved name), Save design and Revert. A hull not researched still opens, the line under its drawing naming the node.

**Press.** Press a slot box: a TOGGLE that opens that slot's module list (the lit box folds it). Press a module row: fits it in the hull's draft (a one-of-n selector; the fitted row does nothing; a module not researched is disabled and names the node that opens it). Hover a module row: the stats strip previews the design with it fitted. Type in the name field: the design's name (at most 32 characters; blank = no name, the design reads as its hull). Save design queues set_unit_design through apply_space_command (verb 13, cls = the hull, design = an item per slot, name = the field's text; a name over 32 bytes or with a control byte is rejected_invalid). Revert drops the hull's draft and the edited name. The return control, Escape, the opening press again, or closing the Military ledger closes the canvas.

| Arg | Type | Meaning |
|---|---|---|
| `name` | `text, at most 32 bytes` | BL-1819: the design's name, given at Save. Editing it is a change Save commits (Save enables on a name change alone); Revert restores the saved name. |
| `hull` | `2 Tug, 3 Frigate, 4 Cruiser; 0 Hauler and 1 Lander are retired (rejected_retired)` | The hull the canvas shows. |
| `slot` | `0 Drive, 1 Tanks, 2 Armament, 3 Armour, 4 Bay, 5 Debris arm` | The slot box pressed; only the hull's own slots are drawn. |
| `module` | `a catalogue item id that fits the slot and the hull` | The module row pressed. |

**Valid when:**
- The canvas is open (a Design Space row).
- A module row: the nation holds the module's research key; a spectator picks nothing.
- Save design: every slot holds a module, the nation holds the hull's key and every module's key, and the draft or the name differs from the saved design (refused whole otherwise: rejected_tech_locked / rejected_invalid). Disabled with its reason as the tooltip.

**Expected output.** A pick changes the hull's draft only: the slot box names the new module and is marked changed, and the stats strip reads the draft. Save makes the draft the hull's one saved design, under the field's name (the Design Space row and the Recruit Space row then read 'Hull: Name'): units raised from now take it; a unit keeps the design it was raised to. The seam's answer shows under Save. Leaving the canvas keeps the draft for the session.

**Reason to select.** Trade reach against payload and armour before raising a ship: read the delta-v empty and laden as the parts change.

### `ledger.military_space_raise` — Military ledger (nav rail slot 7), Recruit tab, Space theatre, laid out as the land, air and sea theatres (BL-1829): 'Astronauts N'; the site picker 'Raise at' - one selectable row per completed Launchpad the nation holds ('Launchpad - <place>, <body>  -  boost N banked') then per station of the nation's with a Shipyard ('Station - <node>  -  Shipyard N of M working'), the chosen one lit; a 'Show obsolete (n)' checkbox (BL-1819); then one line per hull raising at the chosen site - its design's title ('Frigate: Lancer'), its build days ('90 d'), its cost, and Raise at the right edge (no Design press); a hull the site cannot raise (a Cruiser at a pad) stays listed, greyed. Under them 'Under construction' (BL-1828): each of the nation's hulls being built - its title, 'at <site>', and a progress bar '<N> d left' ('built - the orbit is blockaded' when held), or 'Nothing under construction.'. 'No Launchpad or Shipyard' when there is no site. Unticked Show obsolete (the default) hides an obsolete design's rows; ticked, they show dimmed as '<title> (obsolete)' and can still be raised.

**Press.** Press a site row: picks the site the rows raise at (a target selector, exempt from the toggle rule; pressing the chosen row keeps it). Press Raise on a hull row: queues raise_unit through apply_space_command (verb 14, cls = the hull; at a pad node_body = the pad's body; at a Shipyard subject = the station). Hover the hull's name: its design's delta-v, cargo, firepower, armour and hull points, and its build days. Hover Raise: the boost the climb spends against the banked (a pad), what the raise buys off the shelf (kit goods, a full tank of propellant) and the crew it draws, or why it is off.

| Arg | Type | Meaning |
|---|---|---|
| `site` | `a Launchpad building id or a station id` | The site row pressed; the hull rows raise there. |
| `hull` | `2 Tug, 3 Frigate, 4 Cruiser; 0 Hauler and 1 Lander are retired (rejected_retired)` | The hull raised. Build days: Tug 90, Frigate 180, Cruiser 360. |

**Valid when:**
- The Military ledger is open on Recruit, Space theatre, with a site chosen (the first by default).
- The hull has a saved design and the nation holds its research and every module's (else 'No saved design' / 'Not researched: <node>').
- A pad: the hull launches from a surface (else 'Built at a Shipyard only.'); the pad is the body's working (staffed, not idled) pad; the body is not blockaded; the pad has banked the climb's boost.
- A Shipyard: at least one of the station's Shipyards is working.
- The shelf sells the kit and a full tank (a pad: the pad's market; a Shipyard: the home shelf), the treasury pays, and the astronaut pool holds the crew. BL-1868: a warship's ordnance is a military good, taken off the nation's SHQ at no price, when it serves that market's body (MARKETS.md § The one held stock); with too little held there the raise is refused as shelf-short. Each failing check greys Raise with its reason.

**Expected output.** BL-1828: the raise is checked and paid whole now - kit and tank off the shelf, the climb's boost off the pad, the crew drawn from the pool - and the hull is UNDER CONSTRUCTION at the site for its build days: it shows under 'Under construction' with its days left, and is no unit yet (not drawn, not orderable, no upkeep). The tab's result line reads 'Raise: under construction, joins in N days.'; a refusal is the pressed row's Raise tooltip. On its last build day it joins to the hull's saved design: at a pad, idle in the body's low orbit with a full tank; at a Shipyard, docked at the station. A pad-built hull whose body is blockaded that day waits, built, until the orbit opens; a site lost first drops it and returns its crew to the pool.

**Reason to select.** Put a hauler, lander, tug or warship into space where it is cheapest to raise: a moon's pad climbs for a fraction of the home world's boost. Order warships ahead of need: a Frigate takes 180 days, a Cruiser 360.

### `ledger.military_sea_raise` — Military ledger, Recruit, Sea tab: one row per ship type with its price and a Raise press, under the port picker.

**Press.** Choose a port in the picker, then click Raise on a row.

| Arg | Type | Meaning |
|---|---|---|
| `row` | `sea roster row` | The ship raised. |
| `port` | `the picker's port` | Where it is raised. |

**Valid when:**
- Reads hire_ship_check: the row is fieldable, the port is yours and complete with water at its mouth, the sea pool holds its crew. The credit leg is checked here and the goods leg answers on the press. Why a Raise is off is its tooltip.

**Expected output.** Issues gameplay.hire_ship at the frame's end; the ledger shows "Ship mustering." or the refusal is the row's tooltip.

**Reason to select.** Raise a ship at a port.

### `ledger.military_select_ship` — Military ledger, Recruit, Sea tab: "Your ships", one row per ship with what it is doing.

**Press.** Click a row.

| Arg | Type | Meaning |
|---|---|---|
| `ship` | `row` | The ship selected. |

**Valid when:**
- Your own ships only.

**Expected output.** Selects the ship: its card on the Selection band, its zone outlined on the canvas, its marker ringed. No world change.

**Reason to select.** Pick up a ship from the list.

### `ledger.military_groups_tab` — Military ledger (nav rail slot 7): the 'Groups' tab, third after Recruit and Design (docs/ui/ledgers/military.md § Groups).

**Press.** Click 'Groups'. Re-clicking it while active closes the ledger (the toggle rule).

**Valid when:**
- The Military ledger is open.

**Expected output.** Lists 'Army groups (N)' then one row per army group of the player's, in ordinal order: the name on the first line; '<units> units · <men> / <establishment> men · <tiles> tiles', and '· <front>' when every unit holds one front, on the second; a pin toggle as the row's last cell. With none, the heading alone, its tooltip saying how to form one. No world change.

**Reason to select.** Find every army wherever it stands, and compare their strength.

### `ledger.military_select_group` — Military ledger, Groups tab: an army group's row.

**Press.** Click a row to select the group; double-click to also go to it.

| Arg | Type | Meaning |
|---|---|---|
| `group` | `entity_id (army group)` | The row pressed. |

**Valid when:**
- The Military ledger is open on Groups.

**Expected output.** The Selection band shows the group's card (ledger.selection_army_group_card); the row is lit while it does. A double-click also frames the canvas on the group's lowest-id unit (focus_on_entity). No world change.

**Reason to select.** Reach an army from one list to order or reshape it.

### `ledger.military_group_pin` — Military ledger, Groups tab: the pushpin square at the end of each row, its width reserved before the row's text.

**Press.** Click the pin. A toggle: pressing it on a pinned group unpins it.

| Arg | Type | Meaning |
|---|---|---|
| `group` | `entity_id (army group)` | The row's group. |

**Valid when:**
- The Military ledger is open on Groups.

**Expected output.** Pins the group to the pinned-items panel as a watch card: 'Army group', its name, units and tiles, men over establishment and its front; pressed again, unpins it. The same list as chrome.pin_toggle's, so the band's pin on the group's card reads the same state. Pins travel in the save; a group that ends drops off. Issues no command.

**Reason to select.** Watch an army's strength while working elsewhere.

### `ledger.military_goods_tab` — Military ledger (nav rail slot 7): the 'Goods' tab, fourth after Recruit, Design and Groups (docs/ui/ledgers/military.md § Goods).

**Press.** Click 'Goods'. Re-clicking it while active closes the ledger (the toggle rule).

**Valid when:**
- The Military ledger is open.

**Expected output.** Shows the player's one Strategic Headquarters, at its capital: Auto, 'Cap at [ ] units', then one row per military good: its item glyph (the name on hover), Stock, Target, Cap and Max (inputs), the market's Price, and In/out '+bought -drawn' for last month (drawn by units, refits and hires). A stock under last month's draws, and a price at or over the cap, read in the loss colour. With no capital, the heading alone. No rival's SHQ is ever shown. No world change.

**Reason to select.** See whether the army's goods are held, and whether the headquarters is buying enough.

### `ledger.military_goods_auto` — Military ledger, Goods tab: the Auto button at its head.

**Press.** Click Auto. It issues gameplay.set_shq_intake then gameplay.set_shq_limit for each good the army draws.

**Valid when:**
- The Military ledger is open on Goods.
- The nation has an army (the button is off without one).

**Expected output.** Each good the army draws is set to hold 6 months of it, to buy at most 2 months' worth a month, and to pay at most twice its base price (three times for rations); the Army supplies not set alert clears. A good the army does not draw keeps its setting. It sets once: a larger army wants another press.

**Reason to select.** Supply the army at one press, then trim the goods that cost too much.

### `ledger.military_open_ship_designer` — Military ledger, Design, Sea tab: one row per ship class with its numbers.

**Press.** Click a class row; click it again to close (the toggle rule).

| Arg | Type | Meaning |
|---|---|---|
| `class` | `ship class` | The class opened. |

**Valid when:**
- None. Locked kit is listed with the Naval node that opens it. A transport has no armament box.

**Expected output.** Opens the full-canvas designer on the class: hull, armament, sensors. A pick drafts; Save sends gameplay.set_ship_design per changed slot.

**Reason to select.** Choose what a class of ship is raised with.

### `ledger.selection_ship_mission` — Selection band, a warship's card, its Mission column: None and only the missions its class works.

**Press.** Click a mission. The lit one recalls the ship (the toggle rule).

| Arg | Type | Meaning |
|---|---|---|
| `mission` | `sea_mission` | The mission set. |

**Valid when:**
- Your own ship. A mission the seam would refuse over the zone it has is disabled with the reason as its tooltip.

**Expected output.** Issues gameplay.assign_sea_mission at the frame's end, or with no zone yet holds the choice on the card and sends nothing.

**Reason to select.** Choose what a ship does before naming where.

### `ledger.selection_ship_remove_province` — Selection band, a warship's card, its Zone column: each sea province with an x.

**Press.** Click x beside a province.

| Arg | Type | Meaning |
|---|---|---|
| `province` | `row` | The province removed. |

**Valid when:**
- Your own ship.

**Expected output.** Issues gameplay.assign_sea_mission with the rest of the list; removing the last recalls the ship, the mission staying held on the card.

**Reason to select.** Pull a ship off a stretch of water.

### `ledger.selection_ship_refit` — Selection band, any of your ships' cards: Refit.

**Press.** Click Refit.

**Valid when:**
- Reads refit_ship_check: on an older design, raised, no mission, lying at its home port. Why it is off is its tooltip; when on, the tooltip names the goods.

**Expected output.** Issues gameplay.refit_ship: it buys each changed slot's goods and is out of action for its muster days.

**Reason to select.** Bring a ship up to the live design.

### `ledger.selection_ship_board` — Selection band, a transport's card, "Ready to board": each land unit embark_check would take, with a Board press.

**Press.** Click Board beside a unit.

| Arg | Type | Meaning |
|---|---|---|
| `unit` | `row` | The land unit that boards. |

**Valid when:**
- Listed only while the seam would take it: on or beside your open port, the transport at that port's mouth with room, the unit out of battle.

**Expected output.** Issues gameplay.embark_unit; the unit moves to the Aboard list and leaves the map.

**Reason to select.** Load an army for a crossing.

### `ledger.selection_ship_recall` — Selection band, a transport's card with a landing ordered: Recall.

**Press.** Click Recall.

**Valid when:**
- Disabled while its units are in the surf: the fight decides it.

**Expected output.** Issues gameplay.land_units with a null tile: the landing is off and it sails home, its units still aboard.

**Reason to select.** Call off a landing the water has turned against.

### `ledger.selection_missile_buy` — The Missiles section of the player's own launcher card (destroyer, capital ship, submarine, multirole or bomber wing, or a missile silo's building card): one row per kind it carries with the magazine count and Buy.

**Press.** Click Buy (Buy 4; Buy 1 for tactical warheads).

**Valid when:**
- The card is the player's own launcher.

**Expected output.** Issues gameplay.stock_missiles at the frame's end; the answer shows under the section.

**Reason to select.** Fill the magazine from the card that will fire it.

### `ledger.selection_missile_fire` — The Missiles section of the player's own launcher card: a target list (forces or a building in a province) and Fire, per kind it carries. The list is every target the seam would accept but for the stock.

**Press.** Pick a target in the list, then click Fire.

**Valid when:**
- The card is the player's own launcher with a sighted hostile target in reach; Fire is dimmed with an empty magazine.

**Expected output.** Issues gameplay.fire_missile with a salvo of one at the frame's end; the answer shows under the section.

**Reason to select.** Strike what the launcher can reach now.

### `ledger.selection_missile_intercept` — The Missiles section of the player's own air defence unit card: its interceptor count and Stock 4.

**Press.** Click Stock 4.

**Valid when:**
- The card is the player's own air defence unit with room in its stock.

**Expected output.** Issues gameplay.stock_interceptors at the frame's end.

**Reason to select.** Harden a province against missile strikes.

---

## Chrome — startup, the system menu, settings, F-keys

### `chrome.esc` — Keyboard, in-game only

**Press.** Press Esc.

**Valid when:**
- App is in game. On the main menu and the wizard, Esc does nothing (the key handler returns before Esc handling on those screens).
- Works even while an ImGui panel holds keyboard focus — Esc is handled before the ImGui keyboard guard.

**Expected output.** Exactly one rung fires, highest first (SELECTION.md § Layout & chrome): an overwrite prompt goes back to the save's name; an open name form goes back to the menu; then (1) an exit warning backs out; (2) an open escape menu closes, restoring the remembered speed; (3) an open declaration backs out; (4) a drilled roll-up returns to the roll-up; (5) a full-canvas overlay folds up; (6) an armed tool disarms (a road's two presses, a march awaiting its tile); (7) the open ledger closes; (8) the Selection clears to the resting nation; (9) with nothing open, the escape menu opens and pauses. One press never does two of these.

**Reason to select.** The universal step-out key: close the Menu, then the Ledger, then the Selection, one press at a time - or, with nothing open, reach the escape menu.

### `chrome.alert_press` — Alert strip, top centre of the canvas area just below the header. Each alert is one press; the strip draws nothing with nothing to say.

**Press.** Click an alert.

| Arg | Type | Meaning |
|---|---|---|
| `alert` | `one of the alerts on the strip` | Research not set; Army supplies not set; N idle buildings; At war / N wars; Runway Nmo; N sites stalled; N deposits exhausted; Trades exceed trade points; N units low on supplies; Rocket lost / N rockets lost; Lander lost / N Landers lost. |

**Valid when:**
- App is in game; the alert is on the strip. Recomputed from the live world: an alert leaves when its cause does, and cannot be dismissed. The lost-rocket alert reports an event, so it leaves once the Convoys ledger has shown the loss.

**Expected output.** Opens the surface that answers the alert, closing any other ledger: Research not set opens Research; Army supplies not set opens the Military ledger on Goods; idle buildings and exhausted deposits open the Construction ledger on Buildings; a stalled site opens it on Construction; a war opens the Diplomacy ledger on Wars; low runway (under 24 months) opens the Budget; trades exceeding trade points opens the Market ledger on Trades, arming its lens; units low on supplies (food, or fuel where carried, under the 667 per mille break-even cover, so draining) opens the Military ledger; a lost rocket or Lander opens the Convoys ledger, whose Lost heading says from where, to where and at which node. Nothing is acted on: the press only opens a surface. Hovering says why it is up.

**Reason to select.** To go straight from what wants attention to where it is answered. Offers of peace or friendship are not alerts (Ben, 2026-11-05).

### `chrome.war_notice` — War notice, top centre of the canvas area below the alert strip: one per war the player's nation has become party to, by either side's declaration, naming both parties; and one per Lander of the player's that landed or was lost (docs/ui/LAYOUT.md § War notice).

**Press.** Press 'Dismiss', or 'Answer' on a war declared on the player and not yet answered, 'Open Wars' on any other war, or 'Go to base' on a Lander that landed.

**Valid when:**
- App is in game, a nation is seated, and a war the player's nation is party to has opened since the world was created or loaded; or a Lander of the player's ended its flight since then.

**Expected output.** Dismiss removes that notice. Answer opens the Diplomacy ledger's answer flow (ledger.diplomacy_answer) on that war; Open Wars opens the Wars tab; both also remove the notice. Go to base frames the new base on its surface canvas, selects its tile and removes the notice. The notice leaves by itself if the war ends. It issues no command, and neither pauses nor changes the simulation.

**Reason to select.** To learn that a war has begun where the eye already is, and step straight to answering it.

### `chrome.pin_toggle` — The pin toggle: a small pushpin square at the Selection band's top-right corner, over the band's header row, shown whenever the band shows an entity - a body, tile, building, market, unit, nation, air wing or army group (the group, not its leading unit) (docs/ui/LAYOUT.md § Pinned items).

**Press.** Press the pin toggle. It is a toggle: pressing it while the subject is pinned unpins it.

**Valid when:**
- App is in game and the Selection band shows an entity (not the resting state, and not a province, front, battle, deposit, plate or convoy).

**Expected output.** Pins the band's entity to the pinned-items panel (the right chrome column between the time panel and the minimap), at the end of the list, as a watch card: kind glyph, kind, and the shared entity_summary stat block. Pressed again, removes it. The toggle reads gold while its subject is pinned. Pins travel in the save; a pin whose entity is gone drops off. Issues no command and changes nothing in the simulation.

**Reason to select.** To keep an entity's figures in view while working elsewhere, without holding the Selection band on it.

### `chrome.pin_press` — A card in the pinned-items panel, the right chrome column between the time panel and the minimap: front pins first (one per body where a war the player's nation is party to has a front, placed by the war), then the player's own pins in pin order (docs/ui/LAYOUT.md § Pinned items).

**Press.** Single-click a card to select; double-click it to navigate.

**Valid when:**
- App is in game and the panel shows at least one card: the player has pinned something, or the player's nation is at war with a nation that holds provinces on a body where it holds provinces too.

**Expected output.** A player pin: single-click selects its entity (the Selection band shows it; a pinned army group shows its card, ledger.selection_army_group_card); double-click also frames the canvas on it (focus_on_entity; a tile or a nation's capital tile on the Planetary view, centred). A front pin: single-click selects the player's land front toward that enemy on that body (the front card), or the enemy nation where no land front exists; double-click also takes the canvas to that body's Planetary view centred on the front (else a contested province, else the enemy's province nearest the player's ground). The front pin's card shows the body, the enemy, provinces each side holds, provinces occupied either way, and the war score from the player's side. Issues no command.

**Reason to select.** To return to a watched entity, or to reach a front of a war on any body, in one double-click.

### `chrome.f10_options` — Keyboard; opens the centred Options window

**Press.** Press F10 (press again, click Close, or click the window's X to dismiss).

**Valid when:**
- App is in game.
- Not while an ImGui widget owns the keyboard.

**Expected output.** Toggles the Options window: two tabs. Display holds the Display section (Resolution preset combo, Fullscreen, VSync), the Map section (Brightness) and a live window-size readout; Audio holds Mute, Master and the Interface / Events / Background volumes (SOUND.md § 8). Close sits below both. Every change applies live and persists to options.cfg.

**Reason to select.** To adjust display, map or sound settings mid-session.

### `chrome.options_tab_display` — Options window, tab bar

**Press.** Click the Display tab.

**Valid when:**
- The Options window is open (chrome.f10_options, chrome.escape_options or chrome.menu_options).

**Expected output.** Shows the Display tab: resolution, fullscreen, VSync, brightness, the window-size readout.

**Reason to select.** To reach the display and map settings.

### `chrome.options_tab_audio` — Options window, tab bar

**Press.** Click the Audio tab.

**Valid when:**
- The Options window is open (chrome.f10_options, chrome.escape_options or chrome.menu_options).

**Expected output.** Shows the Audio tab: Mute and the four volume sliders, or a line saying no audio device is open.

**Reason to select.** To reach the sound settings.

### `chrome.options_mute` — Options window, Audio tab

**Press.** Tick or untick Mute.

**Valid when:**
- The Options window is open (chrome.f10_options, chrome.escape_options or chrome.menu_options).

**Expected output.** Silences every sound at once, or restores it; the sliders keep their values and grey out while muted. Persists to options.cfg.

**Reason to select.** To silence the game without losing the chosen levels.

### `chrome.options_set_volume` — Options window, Audio tab, the four sliders

**Press.** Drag the Master, Interface, Events or Background slider.

| Arg | Type | Meaning |
|---|---|---|
| `group` | `enum(master|interface|events|background)` | Which slider. |
| `percent` | `int 0..100` | The level. |

**Valid when:**
- The Options window is open (chrome.f10_options, chrome.escape_options or chrome.menu_options).

**Expected output.** Sets that level live while dragging; saves to options.cfg on release. Interface covers presses and time controls, Events the game events and alerts, Background the bed (SOUND.md § 8).

**Reason to select.** To turn a kind of sound up or down.

### `chrome.f11_frame_hud` — Keyboard; works on every screen (menu, wizard, and in game)

**Press.** Press F11 (press again, or use the HUD's own close button, to put it away).

**Valid when:**
- None — handled before the screen guard, so the frame budget can be watched on the menu and the generation screen too.

**Expected output.** Toggles the frame-budget HUD, the per-frame timing instrument. In game it first anchors top-left of the canvas area (movable after); on the pre-play screens it insets from the top-left corner. In game on the planetary ground, it also opens the '3D slice (BL-1665)' window: a 'Show on the canvas' checkbox (the 3D ground replaces the flat ground on the canvas, its camera following the canvas pan and zoom; the map's marks and clicks stay flat; it stays on with the HUD closed), a 'Render here' checkbox, a Fit button and sliders (tilt, turn, distance, field of view, height, bumps, rolling) over a rendered heightmesh of the visible ground chunks, with its vertex, triangle and CPU-cost figures - a measurement for judging true 3D, read by nothing else. Honest status: this is a dev/audit instrument (the v0.1.0 performance audit tool), not shipped player chrome, and it sits outside the shared canvas command vocabulary.

**Reason to select.** To watch build/submit/present frame costs while reproducing a performance concern.

### `chrome.f12_capture` — Keyboard; works on every screen and regardless of focus

**Press.** Press F12.

**Valid when:**
- None — handled first in the key handler, before the screen guard and the ImGui keyboard guard.

**Expected output.** The exact composited frame (captured before present) is written as a PNG to screenshots/io_<ticks>.png in the working directory, creating the screenshots/ folder if needed. In interactive play there is no golden comparison — named captures and golden diffing belong to the --verify harness, not F12.

**Reason to select.** To record what is on screen — evidence for a bug report, a layout question, or a state worth keeping.

### `chrome.f1_help` — Keyboard; opens a centred Key Bindings window

**Press.** Press F1 (press again, or click the window's X, to close).

**Valid when:**
- App is in game (the binding table is gated off on the menu and wizard).
- Not while an ImGui widget owns the keyboard (typing in a text field suppresses it).

**Expected output.** Toggles a two-column Action/Key cheat-sheet, generated from the same binding table the key handler loops over, so it can never drift from the real bindings. F11 and F12 sit outside that table and are appended to the sheet by hand.

**Reason to select.** To look up every keyboard shortcut without leaving the game.

### `chrome.f9_tech_tree` — Keyboard; opens the research panel

**Press.** Press F9 (press again to close).

**Valid when:**
- App is in game.
- Not while an ImGui widget owns the keyboard.

**Expected output.** Toggles the research panel (nav slot 4) and its fold-out column. The research panel: the Digitisation tree drawn as three trees in a ring (Production, Network, State; three branches each and a fourth, Naval, in State; four cost rings inside out; no centre node) on the canvas, and in the fold-out column the seat's nation with its RP a month, RP in hand and held count, and its research queue with each entry's arrival month, Remove last and Clear - always shown while the seat's nation exists. A plain left click on a node makes it the research target: the queue is rebuilt with that node and its unheld requirements first and the old entries behind it (Ben, 2026-11-11). Shift + left click on a node adds it to the queue; shift-click on a queued node takes it off with the entries that need it. Every node, every requirement link (an AND link - a node with two or more requirement groups - in the accent), pick-one pairs outlined in red with a dashed tie, quests as amber diamonds, placeholders dashed and muted; held nodes green, queued nodes ringed with their queue position. Hovering a node opens the shared hover card: name, tier, ring, RP cost, exact advantage, "Requires: A + B" (groups joined by +, members by or), a quest's deed and the next-age branch it keys, a pair's sibling, and the node's state. Opening it closes any other ledger; F9 again closes it. BL-1613: the canvas carries an age switch (canvas.tech_tree_age_tab) between the Digitisation ring and the Early Space tree; the column adds an Early Space line (held count when the gate into space is met, else what the gate needs) and lists ONE queue - the Digitisation entries, then the Early Space tail behind them, numbered on, each with its arrival month.

**Reason to select.** Answers "which technologies can my nation reach, what does each give, and when will my plan arrive?" - the route to the queue_research press.

### `chrome.gear_toggle` — In-game chrome, the gear at the right end of the time panel's speed row, right of the speed buttons

**Press.** Click the gear.

**Valid when:**
- App is in game (app_screen::in_game).

**Expected output.** Toggles the full-window escape menu, lit while it is open; the menu redraws the gear in place, so a second press closes it. Opening it pauses the game; closing it restores the remembered speed, and a clock that was already stopped stays stopped. Closing it also takes back an exit warning. While the menu is open the speed buttons are disabled, and the only hotkeys that answer are F5, F1 and F10.

**Reason to select.** Mouse route to the session controls (Save, Options, Exit to Menu, Exit Game); Esc is the keyboard parity.

### `chrome.menu_quick_start` — Main menu, primary button column, above Load

**Press.** Click New Game (Quick Start: the only new-world press, Ben 2026-11-18).

**Valid when:**
- App is on the main menu screen.

**Expected output.** Opens the New World wizard on its setup round alone (STARTUP.md section Rounds, Ben 2026-10-13): the system size (Compact / Standard / Expansive, Standard selected; Ben, 2026-12-03), the nation targets and the abundance, which the main menu no longer carries, beside a drawing of the system the preset builds. The seed is drawn hidden (no entry, Roll or Copy; Ben, 2026-10-15); the round's Reroll draws another one. The setup round's Begin then builds the world straight through with no other wizard round drawn: the loading bar (app_screen::building) while the cold build runs (make_hard_coded_world, then finish_campaign_world, the same calls the wizard's Begin makes), then play on the major nation the seat draw dealt (STARTUP.md section The seat; Ben, 2026-12-11: always random, the pick screen retired): the draw is taken as soon as the majors are fixed, and the loading bar shows the drawn nation's preview (its name, its territory lit on a map of the home body, its origin sentence, its neighbours; treasury and GDP once the settle lands) while the settle and the texture bake finish. No reroll, no pick, no Confirm. The same settings give the same world the wizard would have built. Back on that round returns to the menu.

**Reason to select.** To start play on chosen settings without walking the wizard's rounds; the seat is drawn at random, as on every new game.

### `chrome.menu_load` — Main menu, primary button column, between New Game and Quit

**Press.** Click Load.

**Valid when:**
- App is on the main menu screen.
- A save exists: the press is disabled, with the tooltip Nothing saved yet, until one does.

**Expected output.** Replaces the button with the list of saves by name, newest first, and a Back press; pressing a row opens that save. Opening one shows the loading screen (Loading the save) while the home world's ground bakes, then enters play. A save that cannot be read leaves the list up with the reason beneath it.

**Reason to select.** To go back to a saved campaign from the entry screen, after Exit to Menu or a fresh launch.

### `chrome.menu_host_game` — Main menu, the row under New Game, left half

**Press.** Click Host.

**Valid when:**
- App is on the main menu screen.

**Expected output.** Opens New Game's setup exactly as New Game does and builds the world; when play opens the game hosts it on port 47877 and the Lobby stands over the paused game, showing the join code, the players and their drawn nations. A port already in use says so in the Lobby log and play goes on unhosted.

**Reason to select.** To start a private multiplayer game that friends join by code or address (MULTIPLAYER_PRINCIPLES.md § Lobbies).

### `chrome.menu_join_game` — Main menu, the row under New Game, right half, beside Host

**Press.** Click Join, type the host's join code or address into the box, then click Connect (or press Enter).

| Arg | Type | Meaning |
|---|---|---|
| `target` | `string` | The host's ten-letter join code, or an address as host or host:port (port 47877 when none is given). |

**Valid when:**
- App is on the main menu screen and not already in a networked game.

**Expected output.** Connects to the host (up to 5 s), shows "Receiving the host's world" in the Lobby, then opens the host's world as a loaded save does and seats this player as a major drawn at random; the Lobby stands over the paused game until the host presses Start. A code or address that cannot be read, a host that does not answer, or a host on another build says so beneath the box. Cancel, or a second press on Join, closes the box.

**Reason to select.** To join a friend's private multiplayer game.

### `chrome.lobby_start` — Lobby window over the paused game, host only

**Press.** Click Start.

**Valid when:**
- This instance hosts a networked game and the session is paused.

**Expected output.** Resumes the session's clock for every player on the same step and closes the Lobby on every instance as play begins. Players may still join afterwards.

**Reason to select.** Every expected player is in the Lobby and the game should begin.

### `chrome.lobby_close` — Lobby window

**Press.** Click Close.

**Valid when:**
- The Lobby is open in a networked game.

**Expected output.** Closes the Lobby on this instance only; the session goes on as it was (paused or running).

**Reason to select.** To look at the world while waiting for players.

### `chrome.lobby_leave` — Lobby window

**Press.** Click Leave.

**Valid when:**
- The Lobby is open, joining or in a networked game.

**Expected output.** A client leaves the session and returns to the main menu. The host stops hosting and plays on alone, unnetworked.

**Reason to select.** To leave a multiplayer game.

### `chrome.speed_networked` — Time controls and the pause keys, in a networked game

**Press.** Press a speed or pause control, as in single player.

**Valid when:**
- The app is in a networked game.

**Expected output.** Nothing changes on the press itself: it is sent to the session as a time command and every player's clock changes on the same step, about two steps later. Every player may set speed, pause and resume (NR-1376); the Esc menu does not pause a networked game.

**Reason to select.** Same reasons as in single player; in a networked game the choice is everyone's.

### `chrome.menu_options` — Main menu, primary button column, between Load and Quit

**Press.** Click Options (click again to close it).

**Valid when:**
- App is on the main menu screen.

**Expected output.** Toggles the Options window beside the menu, the press lit while it is open (toggle rule). Nothing else changes; settings persist to options.cfg as they change.

**Reason to select.** To set the volume or display before starting or loading a game.

### `chrome.menu_quit` — Main menu, primary button column

**Press.** Click Quit.

**Valid when:**
- App is on the main menu screen.

**Expected output.** The application requests quit and exits. No confirmation is asked here (nothing exists to lose on the menu). Settings were already persisted to options.cfg as they changed.

**Reason to select.** To leave the application from the entry screen.

### `chrome.options_close` — Options window, bottom

**Press.** Click Close.

**Valid when:**
- Options window open.

**Expected output.** The Options window closes. All changes were already applied and saved as they were made; Close commits nothing.

**Reason to select.** To put the window away after adjusting settings.

### `chrome.options_fullscreen` — Options window, Display section

**Press.** Click the Fullscreen checkbox.

| Arg | Type | Meaning |
|---|---|---|
| `on` | `bool` | Target state; the press toggles the current one. |

**Valid when:**
- Options window open.

**Expected output.** Fullscreen applies live and persists to options.cfg immediately. While on, the Resolution combo is disabled; the stored windowed size is set first so leaving fullscreen restores it.

**Reason to select.** To switch between fullscreen and windowed play.

### `chrome.options_set_resolution` — Options window, Display section, Resolution combo

**Press.** Open the combo and click a preset.

| Arg | Type | Meaning |
|---|---|---|
| `preset` | `enum: 1280x720 | 1600x900 | 1720x1080 | 1920x1080 | 2560x1440` | Windowed size preset. A free drag-resize of the frame shows as 'Custom' in the combo. |

**Valid when:**
- Options window open; Fullscreen is off (the combo is disabled while fullscreen).

**Expected output.** The SDL window resizes immediately, un-maximising it first if it was maximised, and the choice persists to options.cfg at once.

**Reason to select.** To fit the window to the display or to a capture-friendly size.

### `chrome.options_set_ground_lightness` — Options window, Map section, Brightness combo

**Press.** Open the combo and click a level.

| Arg | Type | Meaning |
|---|---|---|
| `level` | `enum: Off | +15% | +30% | +45%` | The land lift (RENDERING.md § Art direction and palette): how far the baked map's land is lightened, by roughly that share of its median luminance. Stored as index 0-3 (default 2, +30%); a corrupt config clamps back into this range. |

**Valid when:**
- Options window open.

**Expected output.** The planetary map's land takes the chosen brightness at once, drawn by the 3D ground pass per tile (a river's water on a land tile lifts with it); nothing re-bakes. Persists to options.cfg immediately. Sim, view and selection untouched.

**Reason to select.** To make the map's land read brighter or darker on this display.

### `chrome.options_vsync` — Options window, Display section

**Press.** Click the VSync checkbox.

| Arg | Type | Meaning |
|---|---|---|
| `on` | `bool` | Target state; the press toggles the current one. |

**Valid when:**
- Options window open.

**Expected output.** Vertical sync applies live to the renderer and persists to options.cfg immediately.

**Reason to select.** To trade tearing against frame latency, or to uncap frames when measuring with the F11 HUD.

### `chrome.escape_exit_menu` — Escape menu, third press

**Press.** Click Exit to Menu.

**Valid when:**
- App is in game; the escape menu is open; no exit warning is up.

**Expected output.** Raises the warning 'Unsaved progress will be lost.' with Exit to Menu (chrome.escape_exit_confirm) and Cancel (chrome.escape_exit_cancel) in place of the presses. Nothing leaves yet.

**Reason to select.** First step of returning to the main menu, with a guard against a stray click.

### `chrome.escape_exit_game` — Escape menu, fourth press

**Press.** Click Exit Game.

**Valid when:**
- App is in game; the escape menu is open; no exit warning is up.

**Expected output.** Raises the warning 'Unsaved progress will be lost.' with Exit Game (chrome.escape_exit_confirm) and Cancel (chrome.escape_exit_cancel) in place of the presses. Nothing exits yet.

**Reason to select.** First step of closing the game, with a guard against a stray click.

### `chrome.escape_exit_cancel` — Escape menu, exit warning

**Press.** Click Cancel (or press Esc, the highest rung of chrome.esc).

**Valid when:**
- App is in game; the exit warning is up.

**Expected output.** The warning goes and the four presses return. The menu stays open and the game stays paused.

**Reason to select.** To back out of an exit started by mistake.

### `chrome.escape_exit_confirm` — Escape menu, exit warning

**Press.** Click Exit to Menu or Exit Game, whichever the warning names.

**Valid when:**
- App is in game; the exit warning is up.

**Expected output.** Exit to Menu ends the campaign and opens the main menu: workers joined, the play log and the agent seam closed, the world and every ledger and selection dropped. Exit Game quits the application. Neither saves; display settings already live in options.cfg.

**Reason to select.** To leave the campaign for good.

### `chrome.escape_save` — Escape menu, first press

**Press.** Click Save.

**Valid when:**
- App is in game; the escape menu is open; no exit warning is up.

**Expected output.** Opens the name form on the menu: a name field offering the last saved or loaded name, or quicksave, with Save and Cancel. Save writes <name>.iosave beside the executable, updates the 'Last saved' line and returns to the presses; the menu stays open. A name the file system could not hold exactly is refused with the reason and Save is disabled. A name already on disk asks first (Overwrite / Cancel).

**Reason to select.** To keep the campaign before leaving it.

### `chrome.escape_options` — Escape menu, second press

**Press.** Click Options.

**Valid when:**
- App is in game; the escape menu is open; no exit warning is up.

**Expected output.** Toggles the Options window (chrome.f10_options) over the menu, the press lit while it is open.

**Reason to select.** To change display settings or the UI scale from the pause screen.

### `chrome.sysmenu_god_view` — Escape menu, spectate-only checkbox beneath the presses

**Press.** Toggle the God view checkbox. Rendered only while spectating (corp_ai_params::spectating); unreachable in a played session by construction.

**Valid when:**
- App is in game; the escape menu is open; the session is spectating (BL-409).

**Expected output.** While on, competitor-visibility redactions lift for the WATCHER only: rival building internals (production, the market it sells into, profitability read-only page), corp cash/reserve facts and trade points / reserve / manual-trade count, and the survey tell (unsurveyed tiles render through a lock-colour wash so the corp's own blindness stays visible). Off restores the BL-068 redactions with no residue. Never changes what any AI reads; the rival action grid stays disabled - sight, never hands.

**Reason to select.** To audit a watched corp's decisions against what it actually knew, held and ran - honest watching vs omniscient watching is a deliberate, visible state (BL-408).

### `chrome.wizard_back` — New World wizard, footer button row

**Press.** Click Back.

**Valid when:**
- App is on the wizard screen.

**Expected output.** On any round after the first: steps back one round, keeping every round's record and world it passes (STARTUP.md section The world cache), so Back then Next recomputes nothing. On round 1: returns to the main menu and releases every world the wizard held. Preferences survive the trip, so re-entering resumes the same leans from round 1.

**Reason to select.** To revise an earlier round's preferences, or to abandon world setup and return to the menu.

### `chrome.wizard_begin` — New World wizard, footer button row (right edge), final round

**Press.** Click Begin.

**Valid when:**
- App is on the wizard screen, on the last round (round 3 of 3).

**Expected output.** The one and only generation call (start_new_game): the sim clock is rebased, the world is built from the pending parameters, the economy loads, a pre-game warm start runs 36 monthly ticks (~3 in-game years) so play opens onto live markets and non-empty pools, the clock is rebased again, and the screen transitions to in_game. Play opens on the corporation's home planet at the Planetary rung with the home body selected.

**Reason to select.** To commit the chosen preferences and start the campaign (the seed is hidden; Reroll draws another world).

### `chrome.wizard_continue` — New World wizard, footer button row (right edge)

**Press.** Click Next.

**Valid when:**
- App is on the wizard screen, on any round except the last (the last round carries Begin).
- Next is enabled: on the Life round, its world has finished building; on a pass round (Culture, Empires, Exploration), that round's run has landed. While it is disabled its hover names what it waits on (Ben, 2026-09-25: Next waits for the round on screen).

**Expected output.** Advances to the next round. Arriving on a pass round starts its run on the world the round before closed (nothing is rebuilt; STARTUP.md section The world cache), and Next stays disabled until that run lands. Back then Next onto a round that has already landed recomputes nothing.

**Reason to select.** To accept this round's roll and preferences and move to the next batch of decisions.

### `chrome.wizard_reroll` — New World wizard, footer button row

**Press.** Click Reroll.

**Valid when:**
- App is on the wizard screen.

**Expected output.** The current round is re-drawn from a fresh number under the same preferences, and — because the chain is causal — everything downstream of it re-draws too. Charts refresh; nothing is generated. Rounds already behind the player are not re-rolled by this press.

**Reason to select.** To get a different concrete roll for this round's stages without changing any stated preference.

### `chrome.wizard_set_lean` — New World wizard, the preference block at the bottom of the current round

**Press.** Click one of the four segmented options on a preference row: Any, or the row's low/mid/high named lean.

| Arg | Type | Meaning |
|---|---|---|
| `axis` | `enum by round` | Round 1 rows: Star (Dimmer / Sun-like / Brighter), World (Small / Earth-like / Large), Interior (Old and cold / Moderate / Young and vigorous), Metal (Metal-poor / Normal / Metal-rich). Round 2 rows: Ocean (Continental / Balanced / Oceanic), Oxygen (Oxygenated early / Balanced / Oxygenated late), Coal basins (Seasonal / Mixed / Everwet). Round 3 row: Drawdown (Barely touched / Worked / Stripped). |
| `lean` | `enum: any | low | mid | high` | A named lean, not a parameter: it narrows the range the seed is sampled from and never pins a value. No raw generated number is editable or shown in the decision area. |

**Valid when:**
- App is on the wizard screen, on the round that owns the row.

**Expected output.** The preview chain re-runs as a pure throwaway (resolve_preferences + preview_system); the charts above update to show the new roll. The world itself (m_world) is untouched. Resolution internally rerolls until the homeworld clears the Earth-like floor; if it took more than one draw the screen says 'Found on attempt N', and if no draw cleared the floor it says so and shows the closest world found. The Oxygen row carries the one spelled-out trade: oxygenated early is coal-rich and iron-lean, oxygenated late is iron-rich and coal-lean.

**Reason to select.** To bias the generated world along a named axis — resource character, land/ocean split, remaining untapped deposits — while keeping generation seed-driven.

### `chrome.wizard_stage_fold` — New World wizard, the charts area of the current round

**Press.** Click a stage's fold row (its one-line verdict) to expand it; click again to fold it back to the verdict line.

| Arg | Type | Meaning |
|---|---|---|
| `stage` | `chain stage within the current round` | Which of the round's Planetology stages to open. Round 1 covers the star/world/interior/metal stages, round 2 the ocean/oxygen/coal stages, round 3 the drawdown stage. |

**Valid when:**
- App is on the wizard screen (app_screen::generating).

**Expected output.** The stage expands from its verdict line into its full chart-and-explanation view, or folds back. Purely presentational; no preference or preview state changes. This is the same fold idiom the in-game ledgers use — the wizard is where it is taught.

**Reason to select.** To inspect what the current roll actually produced for a stage before setting or judging a preference; the charts are the only honest feedback (no raw values are printed).

### `chrome.quick_save_key` — Keyboard.

**Press.** Press F5.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.

**Expected output.** Writes the whole campaign to the quick-save slot — a single file `quicksave.iosave` beside the executable, overwritten each time without a prompt. The file carries the world snapshot (every component store, the order book, procurement, stance, laws, research, battles in progress, the province partition and the history log) plus the app envelope (sim clock, world_params, the full generation report, the per-tick histories, and the view slice: rung, framing, lens, selection). No line reports the outcome: the comms dock that carried it is retired (Ben, 2026-11-19). The sim, view and selection are otherwise untouched.

**Reason to select.** Fix a point to come back to before doing something irreversible, or before a long run whose outcome you may want to compare against a re-run from here.

### `chrome.quick_load_key` — Keyboard.

**Press.** Press F6.

**Valid when:**
- The app is in-game and no ImGui text field has keyboard focus.
- A quick-save exists (F5 has been pressed at least once in some session).

**Expected output.** Replaces the live campaign with the quick-save slot's contents, restoring the world, the clock, the generation report, the histories and the view exactly as saved. NO CONFIRMATION PROMPT — the current campaign is discarded. If the file is missing, corrupt, or written by a build with a different save-format version, the load is REFUSED and the running campaign is left completely untouched; a refused load costs nothing. Panel open/closed state is not restored, deliberately.

**Reason to select.** Return to the last fixed point — undo a run of decisions wholesale, or re-open the same starting position to try a different line from it.

### `chrome.load_cli` — Command line.

**Press.** Launch with `ProjectIo --load <path>`.

| Arg | Type | Meaning |
|---|---|---|
| `path` | `string` | undefined |

**Valid when:**
- The named file exists and was written by a build with the same save-format version.

**Expected output.** Opens straight into the saved campaign, skipping the main menu, the New World wizard, and the world generation plus pre-game warm start that follow them (~30-45 s). A failed load falls through to the main menu with the reason printed, rather than exiting — a missing file must not look like a crash.

**Reason to select.** Resume a campaign directly, or open a fixed world for a capture run without paying generation on every launch — the reason the save format exists (BL-536).

### `chrome.spectate_cli` — Command line. The one route into spectator mode for a human, at the start of a session (the nation selection screen's Spectate press retired with the screen; Ben, 2026-12-11). Before BL-695 the mode was reachable solely from `verify.spectate()` behind --verify, i.e. it was a headless-script capability and not something a person could do.

**Press.** Launch with `ProjectIo --spectate`. Composes with --autostart-play, --autostart-windowed, --autostart, --load and --host-agent.

**Valid when:**
- Set at the start of a session only. There is no in-game control that enters or leaves spectate — see expected_output.

**Expected output.** Opens the session with NOBODY SEATED (AI_OPPONENT.md § 10i): corp_ai_params::spectating is true for every economy tick, so the scored-utility layer evaluates the corp at world::player_entity on the same staggered cadence as every rival, and that field degrades to a camera and ledger anchor carrying no ownership meaning. The watcher sees a full field of seven-plus corporations all playing flat out. Also unlocks the spectate-only God view checkbox in the system menu (chrome.sysmenu_god_view), which is rendered only while this flag is set. ENTRY AT START AND ONLY AT START: § 10i removes the standing prohibition's SUBJECT rather than excepting the rule, which is a property of the whole session — a mid-run flip would change, halfway through, which corps the scorer may legally act on, so no control clears it. Off by default: an unspectated session is unchanged, which tools/verify/spectator_determinism.cpp asserts as its load-bearing property.

**Reason to select.** To WATCH the AI play rather than play against it — see what strategies the scored-utility layer actually produces, and whether coalitions brake a runaway leader (AI_OPPONENT.md § Where restraint comes from), which is a question no seated session can answer because a seated corp is excluded from the scorer.

### `chrome.spectate_headless_cli` — Command line, no window. Dispatched before any SDL window, renderer or ImGui context exists, like --serve and --export-blackboard.

**Press.** Launch with `ProjectIo --spectate-headless [--until YEAR] [--seed N] [--out DIR]`.

| Arg | Type | Meaning |
|---|---|---|
| `until` | `int` | undefined |
| `seed` | `int` | undefined |
| `out` | `string` | undefined |

**Valid when:**
- Launch-time only; does not compose with the rendered entry paths. --epoch does not reach it (the default 1960 world).

**Expected output.** Builds the world the app opens on (world_gen.lua's config, make_hard_coded_world, finish_campaign_world, the seat draw), then runs the app's live month — orbits aged 30 days, then run_settle_tick — with spectating true and nobody seated (AI_OPPONENT.md § 10i), uncapped, until the calendar reaches YEAR. Writes DIR/run_<seed>.json: one record per in-game year with each nation's treasury, population, corp sales, tech held and majors held, the final state_hash, and a separate timing object (wall seconds per decade). Prints one line per decade. Deterministic: two runs of one seed differ only inside timing.

**Reason to select.** To run a spectated campaign to a horizon fast, for balance and pacing checks, without paying for rendering or the 16x speed cap.

### `chrome.epoch_cli` — Command line. The only route to a start other than the default 1960 one (BL-705 opened the flag; epoch 0 is retired, NR-920).

**Press.** Launch with `ProjectIo --epoch <year>`. Composes with --autostart-play, --autostart-windowed, --autostart, --spectate and --host-agent.

| Arg | Type | Meaning |
|---|---|---|
| `year` | `int` | undefined |

**Valid when:**
- Applies to a NEW world only. --load carries the save's own epoch, which overrides this flag.
- Does NOT reach --verify, --verify-all or --serve: those dispatch above the parse and their goldens are all taken against the default world.

**Expected output.** Sets world_params::epoch_year — the calendar the clock rebases to at Begin — and nothing else. Default 1960. Generation runs the history 2400 BCE → 1960 whatever the epoch (the migration, the Empires, the Exploration and Industrialisation spans on one engine), so every epoch builds the same world; the flag names the date it is met on. The recipe band is NOT the epoch's: every nation opens on the industrial band whatever the epoch (Ben, 2026-10-10; docs/economy/ERAS.md § Where the ladder starts). Epoch 0 is retired (Ben, 2026-09-25, NR-920): no band override and no ancient-roster sandbox. The UI calendar follows it: ui::fmt::campaign_epoch_year() is published from the live world_params, so a 1960 campaign renders 1960-based dates and a 1900 campaign renders 1900-based ones. That is display only and never enters `world` — the serialised history datum (::history_datum_year) is a separate fixed constant and does not move with the epoch.

**Reason to select.** To date the campaign in a year other than 1960: the world is the same, only the calendar moves. The default 1960 start needs no flag.

### `chrome.stat_grid_cell_hover` — The stat grid (BL-1454; ledgers/military.md § The stat grid): on the unit card and the unit group card in the Selection band, on the wing card, and at the bottom right of the land and air designers. Labelled bands - Condition, Supply, Combat, Field for a land unit; Condition, Combat, Field for a wing - of cells, each a stat glyph with its value right-aligned and no text label.

**Press.** Hover a cell. A read, not a command: nothing is pressed.

**Valid when:**
- A unit, a unit group or a wing is selected, or the designer is open.
- A rival unit's internals (HP, readiness, morale, food, ammunition, equipment) read a dash; its design stats read a dash unless it stands in a live battle opposite one of your units. A rival wing's every cell reads a dash.

**Expected output.** A tooltip names the stat and says in one line what it does, with a dim line beneath where one applies (a unit's men over establishment; a group's 'Mean of N units'; why a cell reads a dash). On a group's card each cell is the mean, its lowest-to-highest range beneath. In the designer each design stat carries a signed delta against the live design - for the draft, or for the kit item hovered in an open slot list, previewed fitted. Nothing in the world changes.

**Reason to select.** To learn what a number on a unit or design means, or to compare a stack's spread before sending it.

### `chrome.header_recruit_hover` — The header strip's top right (HEADER.md § Contents, Recruits): three recruit readouts, land, air and sea in that order - each the theatre's glyph (soldier, aircraft, anchor), the nation's recruits held against the pool's cap ('120 / 750') and a thin bar of held over cap beneath. A narrow window shows the held figure alone, then the glyph and bar only (HEADER.md § Fit and degradation); the bars never drop.

**Press.** Hover a readout. A read, not a command: nothing is pressed.

| Arg | Type | Meaning |
|---|---|---|
| `theatre` | `land, air or sea` | The readout hovered. |

**Valid when:**
- In-game (the header is always drawn).

**Expected output.** A tooltip: '<Theatre> recruits: held / cap', what the pool is for and where it comes from (the military bases, airbases or ports of your nation, from their provinces' people), the output every 3 months as sources x rate (1000 a military base, 20 an airbase), the theatre's share of the people, how many serve now and what the pool can hold (MILITARY.md § Recruits), that a full pool takes none, and 'Full now' or 'nothing fills it' where either holds. A theatre with no source holds 0 against its cap. Nothing in the world changes.

**Reason to select.** Before raising: is there the manpower, how fast does it come back, and has a full pool stopped your bases making any? A hire the pool cannot fill is refused before money moves (MILITARY.md § Recruits).

### `chrome.header_money_hover` — Header strip: TREASURY and its figure, the net in brackets beside it, CARGO and its figure

**Press.** Hover a money figure.

**Valid when:**
- App is in game. A graph needs two months of history; before that the tooltip is words alone.

**Expected output.** A tooltip says what the figure is and shows the graph of recent treasury values, one point a month. When the strip has no room for the runway, the treasury's and the net's tooltips carry its arithmetic. Nothing changes.

**Reason to select.** To see which way the treasury has been going, not just where it stands.

