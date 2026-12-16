# Project Io — Standing Rules

Load-bearing invariants that apply to **every session without exception**. This file is the
always-on rulebook extracted from `CLAUDE.md` and the design docs so the core constraints are
short and impossible to miss; the *map* of which doc owns what stays in `CLAUDE.md`. Where a
rule has a fuller authority, it is cited — this file does not redefine it.

## Scope & sequence

- Do **not** suggest or implement anything outside the prototype scope in
  `docs/tech/TECH_FOUNDATIONS.md`.
- Do **not** design or implement a milestone that depends on an earlier one not yet complete —
  flag it instead (`docs/development/ROADMAP.md` owns the sequence).
- Read the relevant design doc *before* responding; the docs are the authoritative source for
  all design and technical decisions (`CLAUDE.md` § Documents is the map).

## Determinism & data model

- The simulation is **deterministic**: seeded world generation (`make_hard_coded_world`), a
  fixed Tick model. Do not introduce non-determinism into the `world/*` logic.
- Do **not** expose individual tile data to Lua. **Scoped exception (Ben, 2026-08-28, ruling on
  NR-698):** the verify API may answer *where* a good is deposited —
  `verify.find_deposit_tile(good)` returns the grid position of ONE tile on the active body and
  nothing else. Not the magnitude, not terrain, not ownership; one tile in raster order, so it
  cannot be walked into a map of the resource field. The rule is otherwise unchanged. Reason for
  the grant: the Resource lens's deposit pivot is reachable only by pressing ground that carries
  the selected good, and a script had no way to find such ground — so that half of every lens check
  swept blindly or asserted nothing, and a check that cannot aim is not a check. Verify-only by
  construction (`src/core/verify_api.cpp`, bound behind `--verify`).
  **Second scoped exception (Ben, 2026-10-17):** the verify API may answer *which neighbours a road
  may legally reach* from one tile — `verify.road_admits(x, y, tier)` returns the admitted sides and
  their neighbour positions and nothing else. Not terrain, not ownership, not what the tile holds.
  Reason for the grant: the armed road flow highlights exactly the crossings
  `placement_rules::can_place_road` admits, and a check that read the highlight's *own* published
  set would let a wrong highlight agree with a wrong assertion — so the script needs the rules'
  answer built independently, which is the only way that check means anything. It reveals nothing
  the screen does not already draw. Verify-only by construction, bound behind `--verify`.
  **Third (Ben, 2026-10-17), the same family:** `verify.road_admits`'s sibling
  `verify.find_water_crossing()` may return the position of ONE existing crossing with a water end,
  so a capture can be aimed at an actual bridge rather than hoping one is on screen or hard-coding
  coordinates that rot when generation moves. One crossing, its position, and whether both ends are
  water; nothing else. Verify-only, behind `--verify`.
  **Fourth (Ben, 2026-10-18):** a verify-only STAGING call may report whether its own write landed -
  `verify.stage_road(col, row, tier)` lays a crossing for a fixture and returns whether that tile
  ended on the network. `components.hpp` already names "is this tile on the network" the one road
  question that stays legitimate, where "this tile's tier" does not. Verify-only, behind `--verify`.
  **Fifth (Ben, 2026-10-25):** `verify.site_finder()` may return the rows the site finder's ledger
  draws - each row's position, estimated profit, Logistic Point cover and no-logistics flag - and
  nothing else: nothing the screen does not already show. Reason for the grant: a check that a
  ledger row is a tile the build door accepts, that rows sort by profit, and that a capture aims at
  the player's own ground as generation moves, needs the rows the player sees. Verify-only, behind
  `--verify`.
  **Sixth (Ben, 2026-10-26):** the verify STAGING fixtures `verify.logistics_chain_fixture()` and
  `verify.logistics_shortage_fixture()` may return the positions of what they staged, and nothing
  else; `verify.trade_flow_routes()` may return counts plus one market centre's position; and
  `verify.lane_port_census()` returns counts only to Lua (positions go to the run log, never to the
  script). Reason for the grant: a capture must aim at the chain link, shortage road or routed flow
  it is checking. Verify-only, behind `--verify`.
  **Seventh (Ben, 2026-10-26, NR-1070):** the verify STAGING call `verify.fold_world` may run
  `fold_to_ground` on the `--verify` world, whose builder does not go through
  `finish_campaign_world`, and `verify.buildings()` may then list the nation buildings it folded.
  Verify-only, behind `--verify`.
  **Eighth (Ben, 2026-10-29):** the verify STAGING call `verify.offroad_unit_fixture()` may move
  player units off their nation's network - one 3-6 steps off, one past the 8-tile draw - and
  return their unit ids and which staged, nothing else; the script aims through `verify.units()`.
  Its read sibling `verify.logistics_dash(unit)` (Ben, 2026-10-29) returns that unit's dash flags
  (exists, past, forecast), its share and a drawn count - what the lens draws - never a position.
  Reason: the Logistics lens's off-road dash (BL-1456) can only be checked on a unit known to stand
  off the road, and generation's garrisons now open within the draw. Verify-only, behind `--verify`.
  **Ninth (Ben, 2026-11-07):** one grant for sprint 63's verify set: reads report what the surface draws
  and nothing else. `verify.site_finder` may add `picker_rows` and each row's `starved`, `runway_warn`,
  `runway_text` and `drawn.net_text`; `verify.site_options` its `group`; `verify.tile_card` the recipe card
  (`recipe_drawn`, `recipe_reported`, `recipe_heading`, `card_scroll_max`, `recipe_hover_cards`,
  `recipe_hover_who`, `recipe_hover_text`, `recipe_rows`); `verify.road_state` its `fold`, `h`, `fold_x`,
  `fold_y`; `verify.build_door` its `fold`; and the canvas and shell reads of unit glides, unit counters,
  convoy markers and alerts. The STAGING calls `verify.set_input_shelf` and `verify.stage_building_report`
  may write what they name for a fixture. A recipe row touches the no-tile-data rule, and it stands here
  because the card draws it for a tile the player already pressed. Reason: a check cannot aim at a convoy,
  a glide, an alert, a recipe row or a shelf reading it cannot find. Verify-only, behind `--verify`.
  **Tenth (Ben, 2026-11-09):** the site finder's reads may report the Site Finder tab's press
  position in the construction ledger, and the count and text of the Net labels drawn over map
  tiles, and nothing else: no tile position beyond what the ninth grant's rows already give. Reason:
  the finder moved to its own tab and draws its figures on the map, and a check cannot press a tab
  it cannot find, or test labels it cannot count. Verify-only, behind `--verify`.
  **Eleventh (Ben, 2026-11-10, NR-1208 and NR-1211):** the space surfaces' reads report what the
  canvas or card draws, screen positions included, and nothing else: `verify.circum_transits`,
  `circum_fleets`, `solar_fleets`, `circum_fleet_hovered`, `circum_debris`, `fleet_card` (its
  `presses` included), `space_designs`, the `storm` flag on `circum_assets` rows, `base_card` (each
  site row's label and the grid position the label already prints) and `prospect_mask` (counts
  only). The STAGING calls `verify.space_fleet_fixture`, `verify.base_prospect_fixture` and
  `verify.stage_prospect(n)` may write what they name for a fixture and return its ids or counts.
  Reason: a check cannot press a fleet mark, a base order or a site row it cannot find. Verify-only,
  behind `--verify`.
  **Twelfth (Ben, 2026-11-27):** the verify STAGING call `verify.war_fixture(per_class)` may put the
  player nation at war with its land neighbour across the longest shared front, fill both war chests
  (treasury, land recruits, every good on each home shelf), raise units of each land class per front
  on both sides through the hire verb, assign them to the facing fronts and set those fronts to Push.
  It returns counts and the neighbour's id only, never a position. Reason for the grant: a saturated,
  well-supplied front with a mixed army cannot otherwise be staged, and the battle model and viewer
  need to be seen at that scale. Verify-only, behind `--verify`.
  **Thirteenth (Ben, 2026-12-03, NR-1305):** the 3D space rungs' reads report what the canvas or
  locator draws, screen positions included, and nothing else: `verify.space_view` (tilt, zoom,
  each drawn body's brightness), the `foot_x`/`foot_y`/`head_x`/`head_y` fields on space marks,
  and `verify.station_model` (blocks and faces drawn). The STAGING calls `verify.set_space_zoom`
  and `verify.select_station` may set what they name for a fixture. Reason: a right-click must aim
  at a ring's drawn point, and the tilt and the prospect brightness can only be checked as drawn.
  Verify-only, behind `--verify`.
  **Fourteenth (Ben, 2026-12-06, NR-1324):** `verify.tile_card` may add `labour_drawn`,
  `labour_private`, `labour_headline`, `labour_short`, `labour_hover` and the two labour bars'
  segments (each segment's label, figure and screen position), and nothing else: what the province
  card draws. A rival nation's allocation stays private: its province shows the supplied bar and
  "Allocation private.", and the read reports no more. Reason: `province_labour.lua` cannot aim at
  a segment it cannot find. Verify-only, behind `--verify`.
  **Fifteenth (Ben, 2026-12-16, NR-1433):** the rocket and Lander surfaces' reads report what the
  screen draws, screen positions included, and nothing else: `verify.rocket_pad`,
  `verify.rocket_trade`, `verify.rocket_marks`, the `cargo`, `wait` and `lands` fields on
  `verify.convoy_journeys`, `topup` on `verify.tile_card`, and Launch Lander's presses and site rows
  on `verify.fleet_card` and `verify.base_card` (a site row gives the grid position its label already
  prints). The STAGING calls `verify.rocket_trade_fixture`, `verify.rocket_far_staffed`,
  `verify.stage_rocket_loss` and the rocket flag on `verify.seed_convoy` may write what they name for
  a fixture; the first and third return only whether they staged, the others nothing. The scroll
  names `market_rockets` and `building_money` and the fold name `rocket_trip` may be driven.
  Reason: a check cannot press a pad setting, an order row or a rocket it cannot find. Verify-only,
  behind `--verify`.
- Do **not** use unprotected sol2 calls where errors can occur.
- Do **not** add SQLite — flat binary serialisation is correct for the prototype.
- Do **not** build AI faction behaviour beyond the data-model minimum stub. A **register of
  dated, scoped exceptions** widens this — every non-player nation runs a deterministic
  scored-utility layer over its own economy (Ben, 2026-10-23: corporations and companies are
  retired); the player's own nation is never auto-acted on strategically, save one opt-out
  dial and a multiplayer human's nation while that human is disconnected (Ben, 2026-12-11), and
  nothing builds on its ground for it. Every grant is bound by the same constraints, and
  they are the whole basis on which each was given: **pure, seeded, deterministic and
  replayable, issuing only legal verbs, and never a planner.** No cloud model is ever in the
  loop. **The register lives in `docs/ai/AI_OPPONENT.md` § 11 — read it before touching
  `src/world/corp_ai.cpp`, and read it before assuming a grant covers your case.**
- **A NEW widening is RAISED, never assumed.** This is the gate, and it is not a formality:
  reading an existing grant as already covering a new subject is exactly the quiet precedent
  the prohibition exists to prevent (NR-517, and the register records where that was caught).
  If the subject is new — a different actor, a different grain, a relation rather than an
  action — it is a new grant and it is Ben's to give.
- Do **not** introduce a retained-mode UI framework in place of ImGui for the prototype.
- **An AI-facing seam is an untrusted input boundary (recorded 2026-08-14 with BL-387/BL-396/
  BL-397, after four instances of the pattern in one session; promotion to a standing rule is a
  delegated call — NR-234).** Validation written for a trusted
  in-process caller does not transfer to an external surface: the moment a seam takes wire input
  (`--serve`, the MCP server, any future agent transport), every field must be validated **as the
  value that lands in the destination** — range-checked against the real domain before any narrowing
  cast (a finite double can be an infinite float), with the whole command rejected on violation,
  never truncated, wrapped, or clamped silently. A rejection must mutate **nothing**. Actor
  authority is part of the same boundary: the protocol layer decides which corp a session may act
  as and read as; `apply_corp_command` stays permissive for the in-process scorer.

## Terms & docs

- Use the canonical terms in `docs/GLOSSARY.md` consistently; if a term is defined there, do
  not substitute an alternative.
- **Real history is a mechanism reference, never a name source (Ben, 2026-08-03).** The design
  leans on real history constantly and should keep doing so — the institutional ladder
  (`docs/lore/HISTORY.md`), the Era −1 sim's "use Rome as a sandbox" (BL-271), the mil-sim's
  calibration constants. What transfers is the **mechanism**: how a charter enforces a promise,
  how a frontier stalls, how a hegemony forms or fails to. What must **never** transfer is a
  proper noun. Every generated name in Io — nation, province, city, corporation, body, person —
  is **sci-fi / fantasy**, produced by the seeded template banks and phoneme tables, never drawn
  from an Earth list and never Earth-flavoured. If a doc says "Rome", it is naming an analogy
  for the reader, not content for the game. **Project-Rival is the one exception and only
  outside Io**: it plays an actual RTS with actual civilisations, and hands Io *numbers and
  doctrine*, never names.
- **Authority docs are state-independent (Ben, 2026-08-23).** A doc says what is true of the
  game's design — never whether a piece is built, when it landed, or which backlog item did it.
  A settled design is written into the subject's authority doc **the moment it is settled**;
  the backlog item points at it and carries only the work. Whether a thing is built is a
  backlog fact (`backlog_query.js --touches <doc>`), not a doc fact. Cite a `BL-` id in a doc
  only as the owner of a design, with its short handle; cite a dated ruling as provenance.
  Never write "landed", "not yet built", "shipped" or a build-status section into one (see
  `docs/development/DELIVERY.md` § Design state).

## Working method (see DELIVERY.md for the full lifecycle)

- **Match the effort (Rule 0).** State the mode. **Light** by default — a one-line fix, an
  obvious cleanup, a doc tweak: make it, check it, say what you did, no ceremony. **Full** is
  *earned* by work whose coordination cost it repays (touches the economy/save-format/integration
  seam, spans more than ~2 logic files, or carries determinism/reconciliation risk).
- **Ad-hoc ideas (Rule 0a).** When the user raises an unscoped idea with no explicit "do it
  now", offer two options before acting — **A) save to the backlog** or **B) implement now**
  (smoke-test, then ask before committing) — without first asking clarifying questions.
- **Sub-agent isolation.** Concurrent sub-agents run in **separate git worktrees** (the primary
  safety mechanism); the file collision map is a *splitting heuristic* for carving focused
  agents, no longer the hard gate. Keep each agent on a **tight block of code**, reading minimal
  documentation — a narrow, well-scoped agent is the unit that pays back. Integration, build, and
  commit stay in the main session (see DELIVERY.md
  § Sub-agents & worktrees).
- **An agent blocks on its own long waits and stops once it has a decision (2026-08-19).** A
  sub-agent running a long build or harness checks the result itself rather than yielding control
  mid-wait; once it reaches a stated conclusion it stops, rather than continuing to re-investigate
  a question it already answered. Brief this explicitly — it does not happen by default (see
  DELIVERY.md § Sub-agents & worktrees).
- **A UI requirement needs a live check (2026-08-19).** A scripted `verifier-visual` capture
  proves a surface renders; it does not prove a press on it is reachable. Before marking any
  `visual` requirement on an interactive surface `complete`, open the built app, click the thing,
  and look — a clean compile and a green harness are not sufficient on their own (see DELIVERY.md
  § The Delivery lifecycle, step 4).
- **Raise the novelty flag (Ben, 2026-08-20).** If the task in hand feels **novel** — no
  authority doc owns it, no saved role or established pattern fits, or it would quietly grow
  the project's scope — file a `kind: "novel-work"` entry in
  `docs/development/NEEDS_REVIEW.json` *at the moment the feeling arises*, then continue
  (pause first if the scope growth is large). Sub-agents flag it in their report; the main
  session files it. Novelty should be chosen, not accreted.
- **Save the tool.** When you build a check or helper, push it to a reusable skill or committed
  script (`CLAUDE.md` § Tool creation is skill creation), not a one-off — the saved check keeps
  paying; the loose one is forgotten.
- **Toggle rule (UI).** Any control whose active state is visible is a **toggle**: clicking it while
  active undoes it. A nav-rail menu icon toggles its ledger open/closed; re-clicking the
  *currently-active* sub-view tab **closes** the ledger (it does not collapse to an overview);
  switching between tabs is an ordinary view change. **Exempt:** cross-cutting selectors
  (body/market/resource combos), which switch a target rather than express an active state; and the
  Selection element, which is selection-driven with no rail slot.
- **Git writes from native only.** `git add`, `commit`, `merge`, `push` must run from native
  Claude Code or a native terminal — never the Cowork shell. The Cowork bridge mounts the Windows
  repo into a Linux VM; git writes cause CRLF diff churn and `.git` lock-file failures. File
  edits via the file tools (Read/Write/Edit) are safe from either context. (BL-058; dissolves
  once development moves fully to native Linux — BL-057.)

## Tone

- Every system should justify its existence by feeding into **Trade** or **Conflict**. Favour
  legible, composable solutions over locally-clever opaque ones — the legible solution reads as
  obvious in hindsight; the clever one is a debt.
- When the right approach is uncertain, state the uncertainty and present options with
  trade-offs rather than silently picking one. Stay the advisor; the developer makes the calls.
