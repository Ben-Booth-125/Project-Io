# Project Io — AI Opponent

> **Settles:** what plays a rival nation and how it decides · where the boundary sits on what
> a rival may legally do to a nation a human plays · which seam a rival acts through and what it may
> read · why no cloud model sits in the runtime loop · how the word interface is assembled —
> dictionary, blackboard, command seam, transport · what a rival may say and on what terms.
> **Not here:** the control dictionary itself (ACTIONS) · whether a language policy compresses and
> runs locally (LANGUAGE_POLICY_FEASIBILITY, research) · the meta a rival might play (STRATEGIES,
> research) · how force resolves once a rival commits to it (MILITARY) · what a nation holds and
> may enact, and its budget scorer (NATIONS).
> **Confused with:** ai/ACTIONS.md, ai/STRATEGIES.md, politics/NATIONS.md.

Authority doc for the AI-opponent thread (BL-199, AI opponent research). Ben's 2026-07-23 call:
AI-opponent development proceeds **alongside** the basic mechanics rather than waiting. This
document opens with the **state-of-the-art research** BL-199 mandates as its first activity; the
architecture, data strategy, and decomposition build on it.

**The rival is a nation (Ben, 2026-10-23).** The corporations and companies are retired: every
non-player nation, major and minor, builds, runs and trades its own economy on its own ground
(`../politics/NATIONS.md` § What a nation owns), under the last grant in § 11.
This document's scorer is that nation's **build scorer**; its budget scorer is `nation_ai`'s
(NATIONS). The code keeps its corp names — `corp_ai.cpp`, `corp_command`, `corp_verb` — and where
this document names them it means the nation's faculty.

**The architecture is accepted (Ben, 2026-07-26 — § 5):** the A → B utility core — a
deterministic scored-utility layer over the command seam, then Victoria-3-style predictive
spending — is the rival. The standing-rule relaxation is earned **for the scoped path only**: a
rival nation's strategic actions via the command seam (`src/world/corp_ai.cpp`); the player's
nation stays untouched beyond the workforce dial, and nothing builds on its ground for it.

**The direction above the core (Ben, 2026-08-03 — § 10):** the interface to any language model is
**MCP** (an out-of-process protocol wrapper over the three legs Io has: blackboard export, action
dictionary, command seam); the runtime model is **small and local**; **cloud inference is a
corpus generator, not a runtime**, producing the supervised traces a small model is fine-tuned on.
**The model occupies Stage C — a dialogue layer over the scorer's decisions — and never the
action-generating seat (Ben, 2026-08-08 — § 10g).** Read § 10 before any work on the language
layer.

**The goal (Ben, 2026-08-31).** A computer opponent that plays like a **person**, not like an
optimiser. Three properties: **skilled**, **diplomatic**, and **restrained** — it knows when to
hold back.

**Skilled.** A genuine rival across Io's loop — extraction, trade, conflict — whose moves are
**legible**: they read as sensible, not alien and not scripted. Skill is never dialled down. The
scorer plays as well as it knows how.

**Diplomatic.** It deals rather than merely competes. Stance, treaties and tariffs are positions
it takes toward named nations, for reasons it can state (§ 7). Lobbying is retired (Ben,
2026-10-23).

**Restrained.** No nation runs away with the game. The intended shape of a campaign is a
**close race** — a leader ahead by a slim margin, not by an era.

### Where restraint comes from — the world, not the agent (Ben, 2026-08-31)

This is the load-bearing decision in this document, and it **supersedes the objective-term framing
first written on the same day**. Ben's ruling:

> *"The angle we are taking here is a literal handicap. I prefer to consider it as always a force
> from within the game system. With 7 corporations, we have plenty of room for alliances to form
> against leaders, and we haven't built a critical system which is climate. Therefore, I prefer if
> an agent's decision to slow down can be framed as usually motivated by systems."*

The seven corporations Ben counted are retired (Ben, 2026-10-23); the field is now the rival
nations, and the argument stands on them.

**A term in the scorer that says "ease off, I am ahead" is a handicap wearing a costume.** It is
invisible, the player cannot interact with it, cannot counter it, cannot cause it, and cannot be
its beneficiary in any way they could name. It also earns its slim margin by making the AI *worse*,
which is the one thing § "The goal" says it must not do.

**So the agent does not hold back. The world holds it back.** Every rival nation plays flat out for
its own position. The margin stays slim because **leading is expensive** — a fact about the world
that applies to whoever leads, the player included, and that the player can see, use and suffer.

The margin is therefore an **emergent property of a healthy system, not a target any actor aims
at**. Nothing in the scorer knows what the margin is.

**The brake in the prototype is coalitions, and it carries this alone.**

**Coalitions form against the leader.** The field of nations is enough room for this to be real. A
nation's stance scoring reads *who is winning*, so the leader accumulates enemies and the field
accumulates each other — the brake is applied **to** the leader **by others**, never by the leader to
itself. This is diplomacy doing the load-bearing work rather than decorating it, and it is the reason
§ 7's medium matters: a coalition that forms in a channel the player can read is a coalition the
player can join, split, or provoke.

**A second brake exists in the design, and this design does not lean on it.** Climate is a commons
that the largest operator strains most, and it would brake a runaway without naming anyone. Climate
is **Era 2's pressure** (`docs/economy/ERAS.md` § The point of an Era; `docs/CLIMATE.md`) and is in
prototype scope (Ben, 2026-12-12), but no rival rule here reads it. Stated plainly because it changes
what this design is claiming: while no rule reads climate, if coalitions do not brake a runaway,
**nothing else does**, and that is a finding about coalitions rather than an argument for reaching
for the opt-in dial.

**Alarm** is a genuine second pressure and a different one — it is felt per pair, toward whoever
is visibly threatening rather than toward the leader as such (`../politics/RELATIONS.md` § 6). It
can feed a coalition, but it is not a brake on standing. Do not conflate them.

Coalitions are legible, have a cause, and **feed Trade or Conflict** — which an objective term
does not, and which every system in Io is required to do.

### The constraint on restraint (Ben, 2026-08-31)

> *"'how far restraint goes' should never exclude extension and construction. If a player loses
> out, they should be able to see that the world doesn't wait for them."*

**A pressured nation still builds, still expands, still extends.** No brake in either mode may
veto construction or extension outright. Pressure makes leading *costly*; it never makes the world
*stop*. A player who falls behind must find a world that carried on without them — that is the
honest consequence the whole design is protecting, and a frozen leader destroys it.

So a brake scales what a nation does. It never forbids a category of what it does.

### The second mode, kept but not the default

The scorer-side margin term is **retained as an explicit, opt-in mode** — Ben, 2026-08-31: *"we can
keep both modes."* Where it applies, it applies as an **even scaling across every candidate**, never
as a carve-out that exempts or forbids one family of action, per the constraint above.

It is a **difficulty knob**, and it is named as one: this is exactly § 1 Area 4's "small,
transparent economic handicap", which that section permits as a knob and rejects as a foundation.
The systemic route is the foundation. This is the dial on top of it.

### Standing — what the margin is measured in

A nation's standing is a **composite**, not its treasury (Ben, 2026-08-31: *"an aggregate
of net worth, research, military strength… maybe others too"*):

| Component | Quantity |
|---|---|
| Economic | Net worth — treasury plus the assessed value of buildings and held stock |
| Research | Zero. It was zero because a corporation held no technology (Ben, 2026-10-10); the actor is now the nation that holds it (Ben, 2026-10-23), and whether the slot reads its held nodes is open. The slot stays so that lands as data |
| Military | Summed `unit_strength` over the nation's fielded units |

Balance alone is the wrong measure and would misread the game constantly — a nation that has just
spent its treasury on a smelter is not behind, and a nation hoarding cash while its rivals arm is not
ahead. The composite is what a coalition scores against, and what the skill harness bands.

**The list is open, so the shape must let it grow.** A component is an entry in
`standing_component`, its weight an entry in `corp_ai_params::standing_weights`, and the total a
loop over the two — so a fourth component is an addition and never a rewrite, and **tuning the
composite is a data change** (the `trade_hold_threshold` discipline).

**Denominated in credits.** Three components in three unrelated units cannot be added without a
conversion, and a conversion nobody can state is a magic number. Each weight is therefore *credits
per unit of its component*, anchored on something the world already prices: research on a research
institute's per-tick running cost (a weight that multiplies zero while the component reads zero), military on what a

fielded regiment costs **to keep** — its `unit_upkeep` draw, wages plus the goods half
`value_anchor` holds at ~2 × wage, over a campaign-length service life. Net worth is already
credits, so its weight is 1 by definition.

**Sustained cost, not raise cost, and the difference is the whole component.** Pricing an army at
`hire_unit`'s one-off ticket says what buying it took, not what holding it commits the nation to —
and it makes military a rounding error by construction, because raising a regiment costs tens of
credits where net worth runs to five and six figures. A component that cannot move an ordering is
not in the index except on paper.

**A component must be able to disagree with cash, or the composite is cash.** This is the
property the composite exists for, so it is the one to check when a weight is tuned: does an armed
nation ever outrank a cash-richer unarmed one? Where it does not, the index restates net worth under
another name, and a coalition scoring against it forms against the richest nation while appearing to
weigh three things — the failure this section opens by naming, and the one that still looks like
diplomacy from the outside. **Weight and spread are separate causes of it**: a component that reads
the *same* on every nation separates nobody however heavily weighted, so a uniform component is a
finding about the world rather than about the weight.

**Read at the tick boundary, never inside the scorer's walk.** Standing is read after the budget
pass has written balances and clearing has resolved the prices that value held stock, and *before*
any nation's strategic evaluation mutates the world. `run_corp_strategic_step` walks the actors in
sorted id order and applies as it goes, so a standing read from inside that walk answers differently
for the first actor than for the last — the evaluation cadence would become the tiebreak of every
comparison built on it. A consumer that needs the whole field snapshots it once at the boundary
and scores against the snapshot.

**Not the panel's `corp_standing`** (`src/world/standing.hpp`), which is a published
*profile* — reach, capital, market share (`../politics/RELATIONS.md` § 4). That answers what a player may READ about a rival. This answers who is
ahead, from full world state, and is not player-facing.

**What follows.** A rout is a failure of the design, in the same way a collapse is. Superhuman play
is a regression, not an achievement. And the measure of this AI is the **spread across the field** —
not an absolute wealth band, which says nothing about whether anyone was played with.

---

## 1. SOTA map

> ### Sweep record
>
> The cut ritual runs a **diff against the last recorded sweep, never a from-scratch survey**
> (`DEVELOPMENT_PRACTICES.md` § Cutting a release; NR-167, ruled 2026-08-13). This block is the
> baseline the next one diffs against — keep it at the top, one entry per sweep, newest first.
>
> **2026-10-30 (v0.2.4).** Verdict: **the map below stands as written; no amendment required.** The
> window ran 2026-10-23 → 2026-10-30, seven days, and was nearly empty, as a week should be.
>
> Areas 1, 2 and 4: no material change. Victoria 3 1.15 (2026-10-22) was recorded by the last sweep;
> Stellaris 4.5 "Cygnus" is dated 2026-09-22, inside the last window - a date correction, still on
> aggregators. No Paradox AI diary in the window.
>
> Area 3: one finding, the last sweep's announced-only item now released. **NVIDIA Nemotron 3.5 Bolt
> E4B 4GB** (2026-10-23; open weights, data and recipes under OpenMDW-1.1; Hugging Face
> nvidia/NVIDIA-Nemotron-3.5-Bolt-E4B-4GB). 8B total, ~4B active, post-trained on Gemma 4 E4B, the
> third generation of NVIDIA ACE's NPC models: in-character conversation with tool calls, demoed on a
> Jetson Orin Nano 8GB. Its roleplay and EQ figures are vendor or secondhand, unverified here. It is
> the closest public match yet to § 10g's **Stage C** seat, near Cicero's 2.7B and inside C1/C2. It
> changes no decision: Stage A/B is the action generator for determinism and legibility, never
> capability, and Stage C's open problems (no Io dialogue corpus, no cross-hardware determinism) stand.
>
> MCP: no change in the window. The current specification is still 2026-07-28 (stateless core,
> `Mcp-Session-Id` removed, `server/discover` mandatory, HTTP+SSE deprecated). It predates both
> windows and is new only to this map; checking § 10e against it is work, not a finding.
>
> *Limits of the 2026-10-30 sweep, recorded because the next one inherits them.* The agent's
> knowledge cutoff (June 2026) again sat before the window; "new" was judged by published date alone.
> Unconfirmed or excluded: SpeedrunBench (Patronus AI, arXiv 2610.08076; date unconfirmed, action
> games); llama.cpp issue #23302 (draft-mtp committing tokens that differ from the baseline, which
> bears on Stage C replayability; undated, unread; MTP stays opt-in); Qwen 4 27B (no weights as of
> 2026-10-24); Civ VII (nothing in the window; the 1.5.0 gap stays open). arXiv new-submission
> listings still could not be enumerated; treat the empty areas as a quiet week, not proof of one.
>
> **2026-10-23 (v0.2.0).** Verdict: **the map below stands as written; no amendment required.** One
> optional sentence for Area 2 is offered below. The window ran 2026-08-26 → 2026-10-23, fifty-eight
> days, four times the last one, and it was not empty.
>
> Area 1: no material change. Nothing dated in the window on utility, HTN, GOAP or MCTS in a shipped
> strategy title.
>
> Area 2: the solvency failure mode got its clearest new evidence. Paradox ran a dedicated **Victoria 3
> "AI Update"** as the 1.14 open beta, folded into **1.15** (released 2026-10-22 with *State and
> Revolution*): DD #185 (2026-08-20, announcement), DD #186 (2026-09-02, beta start), open-beta
> updates 2026-09-08/16/23, and DD #191 (2026-10-07, "AI and War Support Open Beta Summary"). The
> developers' beta notes say they fixed cases where the AI **could not reduce its military spending**,
> naming it one cause of **AI cyclic bankruptcy**. The AI now sets government and military wages from
> budget, reserves, radicals and civil-war risk. They also say the economic and trade AI was **not
> finished in time** and moved to 1.15 and later patches. **Stellaris 4.5 "Cygnus"** carried a
> beta "Join War" AI overhaul to stop snowballing wars (DD #430, 2026-08-27). It also carried a "major
> AI economy overhaul" of resource management and colony specialisation (DD #432, 2026-09-10).
> Both Stellaris items are known only from an aggregator; the primary diary text was not read. This is
> the map's own lesson, re-confirmed by the studio whose design the map holds up as best:
> *"the hard part is making the AI actually solvent."* Optional Area 2 sentence: *"Victoria 3's 1.14/1.15
> AI Update (2026) still targeted cyclic AI bankruptcy and an AI unable to cut military spending."*
>
> Area 3: four findings, none changing a decision.
> - **CivBench (Civ VI)**, arXiv 2609.02459, 2026-09-02 (Andrews, Foerster, Ponte Costa et al.). Agents
>   play Civ VI over MCP: 76 tools, 300+ turns, 23 runs, four model families. The authors call it a
>   pilot, not a ranking. Agents carried out their **own stated near-term commitments** within ten
>   turns only 48.2–65.8% of the time (RAG@10). They checked victory state every 30–75 turns, not the
>   20 their playbook asked. The authors read this as "deviations under instruction", not lack of
>   capability. That is § 10g's argument: a model that drifts from its own plan should not emit
>   `corp_command`. It also bears on § 10h, since its MCP harness is the research use the server keeps.
> - **NVIDIA Nemotron 3.5 Bolt 74B-A9B 24GB**, open weights under OpenMDW-1.1, NVIDIA blog
>   2026-10-15 (TechCrunch 2026-10-19). It is a 74B mixture-of-experts with 9B active, natively
>   2-bit to fit in 24 GB, and NVIDIA says it runs on GeForce RTX PCs. The model cards disagree: the
>   GGUF card asks for 32 GB+. NVIDIA reports agentic-benchmark leads that were not checked here. It
>   widens the **C1/C2 margin** (`LANGUAGE_POLICY_FEASIBILITY.md`) again, as Qwen3.8-27B did last
>   time. A smaller **Bolt E4B 4GB** was announced for 2026-10-23 and is not yet datable as released.
> - **The dropped llama.cpp MTP item is now dated, and it is not in either window.** Secondary
>   sources put the multi-token-prediction merge at **2026-05-16** (PR #22673). It ships as a beta
>   behind `--mtp`, off by default, and only some model architectures support it. The reported speedups
>   are community benchmarks: Qwen3.6-27B ≈ 38 → 65 tok/s (~1.7×) on one card, and 2.17× on dual
>   3090s in Q8_0. The PR itself was not read. This is new to the map, not new: it predates the last
>   sweep's window too. It cuts measured decode time against § 10g's C2 budget and changes nothing.
> - **Bitwise-deterministic LLM inference.** *Vosti*, arXiv 2609.38981, 2026-09-30 (Qin, Zhuo et al.).
>   It specifies and formally verifies **bitwise-identical logits** across batch makeup, prompt
>   chunking, prefill/decode and KV-cache reuse. The guarantee holds for one fixed model and deployment
>   setup. Its authors report vLLM's batch-invariant mode and SGLang's deterministic mode still
>   diverge under some of those variations. It is the first finding to touch **a leg of § 10g's
>   ruling** rather than capability. It touches only part of the determinism leg. The guarantee holds
>   on one deployment, not across Ben's GPU and a player's, so it does not meet Io's replayable-seed
>   bar. The legibility leg and *"distilling `corp_ai.cpp` yields `corp_ai.cpp`"* are untouched. Its
>   real use is Stage C: reproducible dialogue on one machine would make BL-334 (Stage C dialogue
>   layer) traces replayable in diagnostics. Nothing found implies llama.cpp has a matching mode.
>
> Area 4: no material change. The 2026 work on dynamic difficulty found here is generic: VR,
> education, and a DDA review. None of it is about strategy-game opponents or seed exploitation.
>
> **No finding changes a decision.** § 10g stands for the reason it stood last time. Capability and
> speed were never load-bearing, and the one determinism result is per-deployment, not
> cross-hardware. Nothing found required a cloud model.
>
> *Limits of the 2026-10-23 sweep, recorded because the next one inherits them.* The agent's own
> knowledge cutoff (June 2026) also sat before this window. "New" was again judged by published
> date alone, and anything undatable was excluded. Excluded or unconfirmed:
> - **Civ VII 1.5.0** (2026-09-15) and its hotfix (2026-09-30): the official notes returned HTTP 403,
>   so no AI item could be confirmed or ruled out.
> - **Primary texts not read:** Victoria 3 DD #191 and Stellaris DD #432. Their claims rest on Steam
>   excerpts and one aggregator.
> - **Qwen 4 27B:** only announced (Apsara, 2026-09-22). There were no weights to weigh.
> - **Meta "Muse Glimmer" 30B** (reported 2026-08-10): falls between the two windows and rests on
>   one blog, so it was not carried.
> - **EU5's AI work** (1.2–1.3.11, May–July 2026): predates the window.
>
> Two blind spots carry over. arXiv new-submission listings again could not be enumerated. Keyword
> search still under-samples papers only weeks old. Treat the empty Areas 1 and 4 as consistent with
> a quiet span, not proof of one. Several Area 3 figures are vendor or community numbers, not checked
> here.
>
> **2026-08-26 (v0.1.20).** Verdict: **the map below stands as written; no amendment required.**
> Window 2026-08-13 → 2026-08-26, thirteen days, and a diff that short should mostly be empty — it
> was. Areas 1, 2 and 4: no material change. Area 3: one in-window finding, **Qwen3.8-27B** (released
> 2026-08-14/15, Apache 2.0, 27B dense, ~262K context, a 4-bit build ≈ 17 GB so it fits a single
> 24 GB consumer card; reported 61.7 SWE-bench Pro / 84.3 OSWorld-Verified / 73.0 Terminal-Bench 2.1
> — figures as reported by the sweep's sources, not independently verified here). It narrows § 10c.1's
> "120B → runs on Ben's machine" gap without fine-tuning and **widens the margin on the C1 gate**
> (`LANGUAGE_POLICY_FEASIBILITY.md`). It **changes no decision**: § 10g's ruling that Stage A/B stays
> the action generator rests on determinism, legibility and *"distilling `corp_ai.cpp` yields
> `corp_ai.cpp`"* — capability was never load-bearing for it, so a more capable local model does not
> make a non-deterministic action generator acceptable. Nothing found required a cloud model, so
> there were no out-of-scope-by-construction findings to weigh.
>
> *Limits of the 2026-08-26 sweep, recorded because the next one inherits them.* The agent's own
> knowledge cutoff sat before the window, so it distinguished "new" from "new to it" **by published
> date alone** and excluded anything it could not date — one candidate (a llama.cpp
> multi-token-prediction merge reported at ~2.2–2.4× on dense 27B locally) was dropped for exactly
> that reason and may belong in the next window. It could not enumerate arXiv new-submission listings
> directly, and keyword search is ranked toward well-cited material, which **structurally
> under-samples papers a fortnight old**. Read the emptiness of Areas 1, 2 and 4 with that in mind:
> it is consistent with a quiet fortnight, and it is not proof of one.


### Area 1 — the classical game-AI toolkit

The shipped-game consensus is blunt: **strategy games rarely use search-based planners for the
strategic layer.** The combinatorial explosion across economy, logistics, and combat makes
forward planning (GOAP, HTN) impractical at the top level; shipped titles use **prioritised
reactive scoring** — evaluate current needs, pick the highest-scoring action, repeat next tick.

| Technique | Good at | Bad at (for an economic 4X) |
|---|---|---|
| **Utility / scoring AI** | Cheap per-tick; degrades gracefully; tunable weights; legible ("built a refinery because refined-goods scored highest"); handles continuous trade-offs (workforce dial, recipe choice) | Weight-tuning is manual craft; can oscillate/thrash without hysteresis; no lookahead |
| **Behaviour trees** | Authoring, debugging, reactivity; good for *modes* and sequencing | Tree size explodes with combinatorial economic options; poor at "which of 50 build sites is best" (a scoring problem, not control-flow) |
| **GOAP** | Emergent action chains toward a goal | Combinatorial blow-up across domains; strategy games "rarely use GOAP" |
| **HTN** | Faster than GOAP in *well-structured* domains (decomposition prunes search) | "Can only find plans the author anticipated" — brittle to novel economic states |
| **Hierarchical strategic/operational/tactical decomposition** | The load-bearing idea; each layer uses the right tool | Needs clean layer interfaces; risk of layers fighting each other |
| **Scripted opening / build-order books** | Cheap, legible, human-like early game; sidesteps cold-start weakness | Exploitable once learned; doesn't generalise across seeds/bodies |

The **dominant shipped pattern is a hybrid**: a small state machine / BT for major modes, with
**utility-scored selectors inside**, and hierarchical decomposition (strategic desires →
operational goals → per-asset assignments). The canonical worked example for a *space 4X* is a
four-phase "generate tasks → enumerate viable assignments → score & sort → assign greedily"
loop, with a scoring formula like `score = (priority + context modifier) / distance`, and the
**same scoring machinery reused for the production/build queue**.

### Area 2 — what Paradox / Civ / Stellaris ship, and their documented failure modes

**What they ship:** weighted utility scoring, universally. Paradox's Clausewitz engine exposes
four primitives — *events, triggers, effects, data weights* — and the AI is "set the weights,
the rest handles itself." **Victoria 3** is the most transparent published economic-AI design:
three parallel **strategies** (Administrative / Political / Diplomatic) chosen by weighted
preference, plus a **Priority-and-Score** spending system — priority buckets ("Must-Have" …
"Should-not-Have") gate spending, scores tie-break within a bucket, and **Spending Variables**
predict economic trajectory so the AI knows a queued workshop will resolve a shortage rather
than over-building. Performance is managed via **tick tasks** — operations tagged with frequency
and dependencies so expensive updates don't run every tick.

**Documented failure modes:**
- **Can't run its own economy → gets handed resources.** Stellaris's AI is widely described as
  unable to build a functioning economy; the shipped remedy was flat resource bonuses and
  effectively spawning credits to launder via the market — "given unlimited alloys so players
  have something to shoot at."
- **Visible cheating breaks the illusion.** Civ's historical sins — free units under fog, instant
  Wonders — "broke the game's established mechanics."
- **Emergent-but-wrong behaviour.** Civ AIs formed apparent "tech-whoring cartels" via inter-AI
  trade; devs had to **intentionally cripple AI-to-AI trading** to stop it.
- **Stalling / difficulty-via-bonus.** Genre-wide, higher difficulty = bigger economic handicaps,
  not smarter play, because authoring genuinely competent economic play is hard.

**Lesson for Io:** the hard part is not the decision framework — it is making the AI actually
**solvent** in the same economy the human plays. Victoria 3's predictive-spending + priority-bucket
model is the directly transferable idea.

### Area 3 — modern learning approaches

- **Self-play deep RL (AlphaStar, OpenAI Five).** Reaches super-human play but is **prohibitively
  heavy for a solo dev** (AlphaStar: ~3,072 TPU + ~50k CPU cores, 44 days, ~$3M to replicate;
  OpenAI Five: 256 GPU + 128k CPU cores, 770+ PFlops/s-days). Both also aim at the *wrong target*
  for Io — alien, super-human, non-legible play. **Ruled out.**
- **Imitation / behavioural cloning.** Cheap and stable, but needs **expert demonstrations** (Io
  has none) and suffers **covariate shift → compounding errors** off-distribution; cannot exceed
  its demonstrator. Poor fit *now*; plausible *later* if a good heuristic AI generates trajectories.
- **Offline RL.** Extracts good policies even from **suboptimal** logged data and (e.g. CQL) beats
  BC. The learning family that fits Io's assets — a deterministic sim can generate huge logged
  datasets cheaply — but a significant engineering lift and research risk for a solo dev.
- **LLM-planner-over-scored-primitives / hybrid.** The most exciting recent direction and
  **directly aligned with Io's out-of-process-policy-over-compact-state architecture.**
  *Vox Deorum* (Civ V + Vox Populi) puts an LLM on *macro-strategic reasoning* and delegates
  tactics to algorithmic subsystems; across 2,327 games open-source LLMs reached "competitive
  end-game play" with **human-varied play styles**. Broader hybrid work (LLM planner over
  scored/skill primitives, with an **action knowledge base masking illegal transitions to prevent
  hallucination**) reports parity with hand-crafted behaviour trees while beating flat RL. Key
  constraint: **ground the LLM against an explicit set of legal primitives.**

### Area 4 — human-skill calibration & exploiting deterministic seeds

**Calibration (Soren Johnson's "playing to lose").** There is **no truly "fair" difficulty** where
the AI plays the identical game, so **perception is what matters.** Findings that transfer to Io:
- Players tolerate **small, gradual, invisible bonuses** but revolt at **rule-breaking cheats**
  (acting under fog, free stuff, instant results).
- **Transparency is the antidote** (Mario Kart's rubber-banding is accepted because explicit).
- Players **misattribute** ordinary luck to cheating; a statistically fair system can feel unfair.
- Fairness ordering for Io: **genuine skill > mild transparent economic bonus > information
  asymmetry > rule-breaking cheat.** Io's goal means leaning on genuine skill first, reserving
  small *transparent* handicaps as difficulty knobs — never fog cheats.

**Exploiting infinite deterministic seeds — Io's structural advantage.** `make_hard_coded_world(seed)`
+ fixed ticks + the headless verify harness enable: **scenario generation** (an inexhaustible,
reproducible corpus of economic situations); **bot-vs-bot rollouts** (AI-vs-AI across thousands of
seeds to measure solvency, survival, net-worth curves); **deterministic offline policy evaluation**
(same seed, two policies, exact A/B); and **skill-regression testing** — freeze a seed-set
benchmark and assert the AI still hits its solvency/net-worth/win-rate bands after each change, the
AI analogue of Io's `verifier-*` culture (with stochastic Pass/Fail/Inconclusive verdicts for the
non-deterministic parts).

---

## 2. Shortlist for THIS codebase

### A. Scored utility AI over the existing local-agency seam — **the first build**
Extend the background-corp per-building triggers (BL-079, background-corp agency) into a
**strategic scoring layer**: enumerate candidate actions (build X on tile T, switch recipe, set
workforce dial, set a trade), score each with tunable weighted heuristics, apply hysteresis,
execute top-N within a per-tick action budget.
- **Dev cost:** low–medium (natural extension of what exists). *(Written when the per-building
  triggers were a background corporation's; they are now every rival nation's, Ben 2026-10-23.)* **Determinism:** perfect (pure
  function of world state; seed the tie-break RNG). **Legibility:** excellent. **Skill ceiling:**
  medium — enough for a genuine, beatable rival with good weights + predictive spending.
  **Data needs:** none.

### B. Layered utility with a predictive economic model (Victoria-3-style) — **the second**
Add a **strategy layer** (extraction specialist vs trade arbitrageur), **priority buckets**
(Must-Have solvency vs Nice-to-Have expansion), and **spending variables** that forecast the
market impact of queued buildings before committing. This is what makes the AI *solvent* rather
than needing a cheat.
- **Dev cost:** medium. **Determinism:** perfect. **Legibility:** high. **Skill ceiling:** high
  for economic play. **Data:** none.

### C. Out-of-process language layer over scored primitives (Vox-Deorum-style) — **the differentiator**
The external policy reads Io's compact state export; the model works among an explicit
legal-primitive set (masked to prevent hallucination); the utility layer (A/B) executes
tactically. Gives varied, legible, human-like *personalities* per nation.
- **Dev cost:** medium glue, plus latency. **Determinism:** protected by keeping the model
  out-of-process, coarse-grained, replay-logged — never per-tick, never in the sim. **Legibility:**
  high (can self-explain). **Skill ceiling:** competitive end-game. **Data:** none for the
  zero-shot path; the direction *chooses* to collect data, to shrink the model (§ 10d).
- Transport is **MCP**, and the runtime target is **local** — cloud play is a corpus-generation
  activity (BL-279, trace corpus), not a per-decision dependency. Which seat the model occupies is
  § 10g's ruling: the dialogue layer, not the action generator.

### D. Offline RL over logged self-play — **furthest out; only if A–C plateau**
Deterministic seeds generate massive logged datasets; train an offline-RL policy (CQL-class) as an
out-of-process policy over the state export.
- **Dev cost:** high + research risk. **Determinism:** good (greedy inference). **Legibility:** low
  (the weakness — risks alien play). **Skill ceiling:** potentially super-human (must be *capped*).
  **Data:** large, but self-generable.

### The staged path
1. **A** — scored utility over the local-agency seam. The load-bearing 80%.
2. **B** — strategy selection + priority buckets + predictive spending, so the AI is genuinely
   solvent and needs no cheat, with a **seed-set skill-regression harness** (bot-vs-bot
   solvency/net-worth goldens) alongside.
3. **Difficulty knobs:** transparent, small, gradual economic multipliers only — never info/rule
   cheats.
4. **C** for personality and variety above the utility core; out-of-process, coarse-grained,
   replay-logged to protect determinism.
5. **Only if needed:** **D**, capped, as a top-difficulty tier.

---

## 3. Data strategy — exploiting infinite deterministic seeds

- **Benchmark seed-set (golden):** freeze N seeds spanning body/terrain/market diversity; the AI's
  economic outcomes become regression goldens (net-worth curve, survival rate, win-rate vs a
  reference AI). Re-run headlessly on every AI change — the direct analogue of `verifier-headless`.
  **The primary metric is the MARGIN, not the level.** § "The goal" makes a close race the
  intended shape of a campaign, and an absolute wealth band cannot score that: a run where every
  nation grew together and a run where one nation ran away both sit inside a generous net-worth band,
  and only the second is a failure. The banded quantity is therefore the **spread in composite
  standing between the leading nation and the field** — held narrow is a pass, a widening gap
  is the regression, and an absolute band survives only as a solvency floor underneath it.
  Note what this measures and what it does not: no actor aims at the margin, so the band is scoring
  whether the WORLD'S brakes work, not whether an agent obeyed an instruction.
  `tools/verify/ai_skill_harness.cpp` is that harness.
- **Bot-vs-bot rollouts** as the primary skill signal.
- **Deterministic offline policy evaluation:** same seed, two policies, exact A/B.
- **Scenario generation for weakness-hunting:** search seeds for insolvency/thrash; those become
  new regression fixtures.
- **Trajectory logging** turns every rollout into future BC/offline-RL training data at near-zero
  cost — banking data now keeps option **D** open later.

---

## 4. For Project Io specifically — the verdict

Io is **unusually well-suited to a strong *classical* AI.** Its decision surface (where to build,
what recipe, workforce dial, supply routing, order-book trading) is exactly the discrete/continuous
mix that **weighted utility scoring handles best**, and it already has the substrate — narrow
deterministic per-building actions (BL-079, background-corp agency; now every rival nation's). The correct move is to **grow that
seam into a scored strategic layer, not to bolt on a planner or a network.**

The single most important design import is **Victoria 3's predictive-spending + priority-bucket
model** — the documented answer to the genre's central failure (an AI that can't stay solvent and
therefore gets handed resources). It lets Io's AI hit its "beatable human rival, no fake handicap"
goal *honestly*.

Io's deterministic seeds + headless harness + golden-and-verify culture let it **regression-test AI
skill** better than any shipped 4X — a genuine advantage a solo dev should exploit from day one.
Legibility (an Io requirement) also favours utility scoring: every move is a top-scoring choice with
a readable reason, the opposite of AlphaStar's alien play.

The **LLM-over-scored-primitives** route (Vox Deorum) is the one modern approach worth keeping on
the roadmap — it maps cleanly onto Io's out-of-process-policy-over-state-export architecture and
adds legible *personality* — but it sits **on top of** a solid utility core, kept coarse-grained and
replay-logged, not as the first build.

**Bottom line:** build **A → B** with a seed-based skill-golden harness; reserve **C** for variety
and **D** (capped) for a top tier only if the heuristic core plateaus. Do **not** start with
learning; do **not** ship resource cheats as a substitute for competence.

---

## 5. Accepted architecture — the decision decomposition (Ben, 2026-07-26)

Ben accepted the **A → B staged path** (scored utility over the BL-079 seam, then Victoria-3-style
predictive spending). This section is the concrete decomposition, implemented in
`src/world/corp_ai.{hpp,cpp}` with its tunables in `corp_ai_params`. The evaluating actor is a
rival nation (Ben, 2026-10-23).

### Cadence — where the AI thinks

The AI evaluates at the **econ-tick boundary inside `run_economy_step`**, in the slot the BL-079
agency block occupies; that block is the scorer's **reflex tier** (tier 0: recipe rescue,
idle-a-loser). Strategic evaluation is **staggered**: actor `c` evaluates every `cadence_k` (1: every month, Ben 2026-11-14)
ticks when `tick % k == index(c) % k`, the index taken over the **sorted actor set** (Victoria-3's
tick-task idea — bounded per-tick cost, fully deterministic). Admitting or removing a nation from
evaluation never shifts another's slot, because the index is over the sorted set.

### The candidate-action set (legal primitives)

The AI's verbs are exactly the player's, through the same validation — **no bypass, no cheats by
construction**. Every verb is a `corp_verb` on the command seam (§ 6); the scorer's
candidate set is this subset of it:

| Candidate | Engine seam | Notes |
|---|---|---|
| `build(type, tile, target, recipe)` | `construct_building` (placement_rules, build cost, `stack_capacity`) | The big decision; three types — extraction site, processing facility, military base; candidate sites bounded (below) |
| `set_recipe(building, recipe)` | `apply_corp_command` → component write | Tier-0 rescue generalises to margin-chasing |
| `set_workforce(building, target)` | `solve_workforce_target` | The solver reports its own modelled gain, so the dial is scoreable in both directions |
| `idle(building)` / `resume` | `decommissioned` flag | Tier-0 loss-streak rule, reversible |
| `survey(body)` | survey_system | The AI pays for discovery like the player |
| `hire_unit(tile, unit_type)` | `hire_unit` at the nation's own completed `military_base` | Availability gated on stockpile/market access, never on cash; spend subject to the solvency gate |
| `set_trade(from, to, good, points)` / `clear_trade(id)` / `set_trade_reserve(points)` | the trade pass (`../economy/TRADE.md`) | § 2C; the nation's own manual trades on its own trade points |

**A plant the dial idled is not losing (Ben, 2026-10-08; BL-1235, dial hold outlasts reflex).**
When the workforce dial sets a plant to zero, the maintenance it pays while idle is the cost the
dial chose to carry, not a loss: the loss reflex counts no streak against it. And the dial's hold on
a plant it zeroed ends the moment that plant's own forecast recovers — the plant is dialled again
on the nation's next evaluation, not after the fixed hold. Measured: the dial zeroed 503
generation-built plants in the settle (178 on a start-up glut that had cleared by the handoff), and
the 8-tick reflex mothballed most of them before the 16-tick hold let the dial look again.
**At the handoff the seat's dial-idled plants return to auto (Ben, 2026-10-09; NR-986).** The
scorer stops acting on the nation the player takes, so a plant its dial left at zero would
otherwise stay at zero until the player touched it. Each such plant is handed over with its
workforce on auto, as every plant the player builds starts.

**The dial forecasts at base where no fact exists yet (Ben, 2026-10-09; BL-1217, G1 plants
running).** Where a plant's market lists none of its output and no bid for it has yet registered,
the dial forecasts the output at its base price, not the floor — the same "no clear yet: no
signal" reading the build veto takes (§ 2B): only on a market that has never cleared. An empty
shelf with no bidder before any clear is an unknown, not a glut; after a clear it is a dead
market. Otherwise the dial reads its buyer signal as usual (§ 11, the dial reads posted
demand).

**The reflex rescue reads an unpriced output as floored (Ben, 2026-10-09; BL-1217, inputs reach processors).** Tier 0's
recipe rescue switches a floored processor to the recipe whose outputs sell best against their
base price. An output with no base price is no evidence of health. It reads as floored, so the
rescue never switches a plant into a recipe it cannot price. Measured before the ruling:
floored refined-fuel plants switched into unpriced propellant 145 times in the settle, and the
dial then idled them.

The seam carries further verbs the scorer does not enumerate — `demolish`, `place_road`,
`hold_convoy`, the procurement triple (its named-supplier quote retired, Ben 2026-10-23), the stance verbs, the unit verbs and `withdraw_from_battle`
— which an agent on the seam (§ 10) issues directly. Scoring roads and demolition is BL-447
(scorer never demolishes or roads); scoring stance is BL-450 (rivals score stance).

**Candidate enumeration is bounded**: build sites come from **surveyed tiles of its own ground the nation can see**
(its own fog state; a nation builds only on its own ground, Ben 2026-10-23), pre-filtered to the top-M (`top_m_sites = 8`) by static suitability (terrain
affinity × deposit richness × an **input-demand pull**, `input_demand_pull`, that weights a
tile's extractable deposits by what the economy's recipes want and cannot get — divided by the
sites already targeting that resource, so the pull decays as the shortage is answered); recipes
and dials enumerate per owned building. Bounded enumeration is what keeps the per-tick cost flat.

**An extraction candidate is priced at the rank it would take (Ben, 2026-10-07; BL-1227, idle
mines).** A new site's build estimate reads its own stack rank, as BL-162's
`estimate_prospective_profit` models it. Every rank now yields in full (`PRODUCTION.md` § Building
stacks; Ben, 2026-10-26: "There's already depletion"), so the rank's scalar is 1; the read stays as
the one seam a stack's share is priced through. Priced at rank 1 under the retired 0.8 decay, the
scorer stacked up to 85 sites on one tile, the deep ones earning about a tenth of their running
cost, and the loss reflex then idled them. This corrects a wrong estimate inside the existing
scorer grant (§ 11); it adds no behaviour.

**A power-plant candidate is priced against its grid's shortfall (Ben, 2026-10-07; BL-1232, power
plants per grid).** Power moves only within its grid (`../economy/LOGISTICS.md` § 3a), so the
estimate reads the grid's need less its live output **and less the output of plants already under
construction on it**, and places nothing where that is not short. Blind to its own siblings under
construction, the settle scorer started 11–13 plants on a grid needing one, most of which stalled
and were decommissioned. Like the stack rank above, this is a corrected estimate inside the
existing scorer grant (§ 11), not a new behaviour.
**Own buildings live, every other building nominal (Ben, 2026-11-04; BL-1485, power grid
measure).** The nation reads its own buildings as the grid runs them: their need is their actual
draw, each at its output share, none for a building its funding gate idled or for the capital's
free depot (`../economy/LOGISTICS.md`, "The capital's source runs free"), and their output is each
of its generators at the rate its own staffing and supply run it, one under construction at the
staffing construction gives it. Every other nation's buildings on the grid are read only as what is
public of them — that they exist, their type and their recipe — at the nominal reading: a type's
upkeep once complete, a recipe's output at the nominal run. No new read of another nation's state is
taken. It is the same measure generation sizes power on (`../economy/PRODUCTION.md`). Read wholly
nominally, the measure called grids short whose power supply ran 3–4× their demand, priced at
0.55–0.73 of base. The candidate stands on its own nation's ground and asks only of the grid its own
listings would feed.
**A dark grid is short, and a generator's forecast is its grid (Ben, 2026-12-11; power is an input,
`../economy/PRODUCTION.md` § Power is an input).** Power is a hard input, so a grid that draws
and that no generator feeds runs every building on it at nothing. The candidate counts such a grid
short however small its need: the measure's "under half a plant waits for a road" rule spares only
a grid some generator already feeds. And a generator on a short grid is not asked the glut
forecast. That forecast sums listed supply and a run over a horizon against posted demand, a test
for a good that piles up on a shelf. Power stores only to a cap, so a plant whose grid draws less
than it makes runs down to the draw and burns fuel for that alone; the grid measure, plants under
construction included, is the whole forecast. Its profit, placement, materials and the solvency
gate are asked as for any processor. Measured on seed 28: the opening left each nation a second,
small grid with no plant, and the forecast vetoed every generator offered for it. Like the shortfall pricing above, this corrects an estimate inside the existing scorer grant (§ 11); it is not a new behaviour.

**The processing-facility candidate** (BL-439, AI builds processors) runs on the same score curve
and the same solvency, glut and reserve-floor gates as the extraction candidate, and differs only
where a processor genuinely differs from a mine:

- **Siting.** No deposit ranks a processor, so `ranked_sites` offers it nothing. It is sited on the
  **nation's own asset tiles** — the same tile, so the same market, and the same shelf its
  extraction lands on. Cheap (`O(assets)`, not another `O(tiles)` scan) and legible.
  One processor per tile, or a nation would stack them on its best tile every evaluation.
- **Recipe choice.** Walks the **browse** space (this era's roster) and crosses to the **absolute**
  id through `recipe_id(name)` — the two id spaces `recipe_registry.hpp` keeps apart. The recipe
  travels **with** the command, because `construct_building` substitutes steel for `no_recipe`.
- **Reachability.** Two gates a mine never needs: the **tech** gate (asked here rather than
  discovered as a seam rejection — a candidate that can only ever be refused costs a build slot to
  learn nothing), and **input access** — every input must be **obtainable** at the candidate's
  market (§ Build only what runs), since a processor with no reachable input is an immediate
  loss-maker. The scorer **mirrors every lock the seam applies, and adds no lock of its own** —
  a rule the seam does not enforce would make the rival play by stricter rules than the player.
  Input access is not such a lock: the seam lets anyone build a plant that will starve, and the
  scorer declining to is a judgement inside its own **estimate** (§ Build only what runs; the
  supply rule below), the same judgement a sensible player makes, not a rule imposed on it.
  **A build is judged on supply, not stock (Ben, 2026-10-08; BL-1234, settle scorer starves).**
  For a NEW processor, an input is obtainable only when the spare reachable output of that input
  covers the plant's draw at `t_idle` — the supply clause alone, the same sized test generation
  places processors by (`../generation/CORPORATION_GENERATION.md` § Pass 3, "Sized to its
  inputs"). A shelf with nothing replacing it is opening stock being drawn down, not a supply: on
  seed 0 one steel shelf of 6,313 units with negative spare admitted 63 builds in eight ticks and
  was empty by the tenth, and 97% of the settle's starved processors were admitted that way. Stock
  still counts where a plant already stands and keeps its recipe — a resume — because there the
  question is whether to run what exists, not whether to add a draw (an upgrade adds one:
  below). **A plant under construction
  has already claimed its draw:** spare is net of every processor standing **or under
  construction** in reach, charged at the draw it will take when it stands, so nations deciding in
  the same ticks do not all count on the same spare; and a new plant is priced at the landed cost
  of the supply that admitted it, not at a local shelf it will eat through. The shared reading
  reaches every use of spare — a resume and an upgrade — so a rival's plant
  mid-build can hold back another's resume on the same producers, as the draw it has committed.
  **An upgrade is judged on supply too (Ben, 2026-10-09; BL-1217, G1b; carried to upgrades
  2026-12-17).** Building a deeper method over a plant adds a draw it did not have, exactly as a
  build does, so the upgrade's inputs are obtainable only by the supply clause; the opening shelf
  does not admit it. A resume keeps the stock clause: it runs the recipe the plant already drew for.
  Measured in 2026-10, when a plant could still switch its recipe: 121 of the 314 plants starved at
  the handoff had been switched in the settle (116 by the strategic chase, 70 of them onto consumer
  goods off a shelf households were already emptying; 5 by the rescue).
  **A new plant buys at its own market's price (BL-1442, post-capacity starvation).** The fair-price ceiling is retired (Ben, 2026-12-11; `MARKETS.md` § Settled: every draw BUYS), so every price passes the check this names. Spare in
  reach feeds a plant only through its own market's shelf, and a plant buys there only at or under
  the fair-price ceiling (`../economy/MARKETS.md`; `../economy/PRODUCTION.md` § Output and the
  shelf). So for a NEW processor an input is supplied only when, besides the supply clause, the
  input's posted price on the plant's own market is at or under the ceiling. Over it, that market
  is short of the input past what any plant pays, and a new plant only joins the plants already
  starving there. It reads one public price against the ceiling every draw reads. Measured at play
  tick 50 on the curated set before the rule: 268 of 344 input-starved plants had their scarcest
  input priced over the ceiling at their own market, while the supply clause still found spare in
  reach for most of them. Resume and upgrade keep their clauses unchanged: applied there too,
  the measured share of running plants fell.
  **A plant the treasury cannot run is not built (BL-1442, post-capacity starvation).** A nation
  funds its buildings each tick through the funding gate, in its list's order, and a building
  whose cost bound does not fit what is left idles (`../politics/NATIONS.md` § What a nation
  owns). A new plant stands last in that list. So a nation's build of an extraction site or a
  processor must leave, of its uncommitted treasury, the plant's own funding-gate bound for one
  running tick (its maintenance, wages, a full run's inputs and its upkeep goods at its market's
  posted prices — the gate's own reading of the plant as construction authors it), on top of the
  build's cost and what the evaluation's earlier builds reserved the same way. A build that does
  not leave it is foregone, as one the treasury cannot pay for is. Measured at play tick 50 on the
  curated set before the rule: 45 plants built in play stood unfunded, most on treasuries that had
  spent their last credits on the build and never funded the plant once.
- **Pricing.** Priced by `estimate_prospective_profit` rather than the extraction candidate's
  inline revenue-minus-wages sum. The inline model survives on the extraction side because
  switching it would move every blessed golden for no player-visible gain; a new candidate had no
  golden to protect and no reason to inherit the weaker model.

The candidate exposes the economy it runs in: processors realise far less than the estimator
predicts on the same buildings, which is a substrate defect owned by BL-436 (processing
under-earns extraction) and deliberately not hidden by the scorer.

### Build only what runs (BL-1187)

**A processor decision — build, upgrade, resume — is taken only on inputs the building can
obtain, and its margin is priced on what those inputs would cost it, not on a posted price it may
not be able to pay.**

An input *r* is **obtainable** at market *C* when any of three holds:

1. **Stock.** *C*'s shelf covers the run at the
   idle threshold. This is the production tick's own coverage question; a nation holds no
   stock of its own (`../economy/MARKETS.md` § The shelf economy).
2. **Supply.** The **spare output** of *r* over the producers **within reach** of *C* covers the
   run at the idle threshold. **Within reach** is auto trade's own test, so a lane called in
   reach is one a trade would actually run: the same market, or the market-to-market leg is
   viable **and** the margin clears the threshold (`../economy/TRADE.md` § Auto and reserved
   trade). In play that is `price_C − haul > (1 + dispatch_margin) × price_P`, on each market's
   current resolved price. In generation or a hand-built world, where no price has resolved, it is
   `reservation_mult × base_C − haul > (1 + dispatch_margin) × base_P` on each market's own base
   (the price band's `ceil_mult` when the ceiling is off): a trade ships because the
   destination is short, and a short market prices up to the ceiling. Equal bases and a cheap haul
   are in reach. This is the one reach rule; chain-feasible placement (BL-1185) calls it too once it
   merges onto the helper. The fair-price ceiling is retired (Ben, 2026-12-11); reach bounds a
   landed unit at the price band's cap instead. A producer market's spare is its output less the draw of
   every standing consumer it can reach, so one producer does not admit every consumer near it.
   In play the output is what the producer **actually made** on the tick being scored — a starved
   mill or an idle mine supplies nothing; without a report (generation) it is the nominal rate. A
   building that is idled, under construction or unstaffed never counts, and a mine whose primary
   deposit is spent yields nothing at all. The asking building's own output and draw are taken
   out first.
3. **Import (Ben, 2026-11-27).** *C*'s shelf holds none of *r* and *C*'s body makes it, so the draw imports it
   (`../economy/MARKETS.md` § An empty shelf imports). This holds for a new processor's inputs
   too, ahead of its supply, ceiling and arriving-supply tests, and for a build's materials.

The obtainable cost is the posted price where the stock clause holds, else the cheapest landed
cost (producer market's price plus haul) over the producers with spare, else the import's cost:
the ceiling price × 1.5. The definition lives in
`src/world/input_reach.hpp`, written to be the one generation's placement calls too: BL-1185
carries its own copy of the reach rule until it merges onto this helper.

- **Build** asks both clauses. Construction takes ticks; supply has that long to arrive.
- **Recipe switch** proposes a sibling only when each of its inputs is obtainable, and prices the
  incumbent and the siblings alike on obtainable cost. The incumbent is priced but not gated: a
  facility whose own inputs are out of reach may still move to a sibling that runs.
- **Resume** asks both clauses too. Stock alone is not enough: an idled processor posts no
  demand, so a trade-fed input may never restock its shelf, and a stock-only gate would leave it
  idled for good. The spare-supply clause brings it back when its input is genuinely being made
  within reach — not merely when a producer stands there.

Each nation in the scorer's walk sees the buildings as the nations before it left them: the
producer index is rebuilt for every evaluating nation.

This prices existing verbs better and adds none; it sits inside the scored-utility grant (§ 11).
Reach makes a chain *possible*, not *running*: goods still have to cross markets, which is
trade's question (`../economy/TRADE.md`), not the build scorer's.

### Selection must be scale-free (Ben, 2026-08-31)

**A pre-selection step that ranks candidates by an absolute quantity, in a domain whose values span
orders of magnitude, is a category exclusion rather than a ranking.**

Every quantity the scorer might pre-rank on — deposit magnitude, net margin, price — is long-tailed,
and for reasons unrelated to desirability. Ore deposits are physically larger numbers than clay
deposits. A high-value low-volume good carries a fatter margin than a cheap universal one. Neither
difference means *the world needs more of this*.

So an argmax or a global top-M over such a quantity does not rank the field; it deletes most of it
before scoring begins. The scorer then appears to be choosing correctly while never having been
offered a real choice, and the symptom surfaces far downstream — as processors built on inputs
nobody mines, or as a building type no rival ever constructs.

**The rule:** a pre-filter may narrow *within* a category; it may not decide *between* categories.
Rank scale-free — normalise within resource, within recipe family, within building class — or take a
per-category top-K rather than a global top-M, so every category reaches the scorer and **the scorer
decides**. That is what the scorer is for. And a top-K counts only entries the placement rule
admits: a slot held by a tile that is already full is the category taken away again, the moment its
best ground fills (2026-11-27, the build funnel: a resource's richest tiles kept their slots after
they filled, and richness never moves).

**A cheap good can never win an absolute contest, however badly the world needs it.** A good wanted
by every building on the map is precisely the profile of one with a thin per-unit margin, so any
selection that ranks on margin alone will refuse to produce exactly the goods the economy most
depends on.

This is the trap BL-440's own comment named — *"pre-selecting the richest was a TILE-LOCAL heuristic
answering a WORLD-level question"* — and the reason it is stated here as a rule rather than left as
that item's note is that fixing one instance does not prevent the next: the same sentence written at
a different altitude is the same defect.

### A dial tunes; it does not repurpose

**Becoming a different facility is a build decision, and it is scored as one.** Since Ben,
2026-12-17, so is every other method: no building changes its method, and the recipe chase this
section was written for is retired (`../economy/PRODUCTION.md` § No building changes its method).
The rule below stands for any dial that could reach past its seam.

`recipe::group` is what a processing facility IS — a Metal Foundry, a Power Generation plant, a
Refinery — and the seam has enforced this since Ben's BL-434 retraction (2026-08-16): a
switch that crosses a group is **refused outright**, because "switching methods can mean changing
to a different building type", and the only route to a different type is dismantle and rebuild.

The scorer must be told what the seam already decided. A margin chase that ranks every recipe in
the roster is the scale-free rule's defect (§ above) with an extra cost on top: because a facility
gets **one** switch proposal per evaluation, an argmax that lands out-of-group spends that proposal
on a command that cannot apply, and **starves the legal within-group switch that would have**. The
failure is silent — the refusal is a seam result, not a red row — and it looks from the outside
like a facility that simply never retools.

The general shape, and the reason this sits beside § Selection must be scale-free rather than
inside it: **a scorer that proposes what its seam forbids is not merely wasteful, it is blind.** It
cannot tell a refusal from an absence, so the candidate it should have offered is never scored at
all. Where a seam has a hard precondition, the candidate generator carries it too.

### One dial, one owner (Ben, 2026-08-31)

**No two agency tiers may write the same building state.** The reflex tier (§ the BL-079 grant) and
the strategic scorer both act on buildings, and where their authority overlaps on a single dial —
an operating/idle flag most obviously — neither can see what the other did, and the pair oscillates:
one tier switches a building off on its own criterion, the other switches it back on for its own,
indefinitely.

The cost is not only the churn. The strategic tier's action budget is finite, so decisions spent
undoing another layer's work are decisions not spent playing, and the oscillation is **invisible in
the decision log** — the reflex tier is not a scored decision and leaves no row, so the log shows
only the half that reverses it and reads as inexplicable indecision.

**The rule:** every dial has exactly one owner. Where both tiers have a legitimate interest, the
reflex tier's action must be a *state the strategic tier can read and respect*, not a silent write
it must discover by consequence.

### Scoring

**A build is scored by return on capital per tick — `net / capex` — and by nothing else.**

The terms are computed from **existing functions only** (`estimate_building_profit`, placement
affinities, live market prices, wage rate, logistics cost to nearest market, build-cost
amortisation) — no new oracles. `net / capex` carries a unit: credits per tick per credit of
capital, dimension 1/tick. A rival ranks builds by how fast capital comes back, not by how fat the
margin is. `focus_weight`, `jitter` and the glut multiplier are unitless and multiply onto it.

It was **`net² / capex`** — `expected_net_per_tick / payback_ticks` with `payback = capex / net`,
which reads as capital efficiency and behaves as a **margin bias**: doubling the margin quadruples
the score, doubling the cost only halves it. That is an **absolute contest**, and § Selection must
be scale-free condemns absolute contests in as many words — *a cheap good can never win one,
however badly the world needs it*. The rule applied to the score itself and the score was exempt
from it, which is the only reason the exemption survived as long as it did.

**What settled it was that two independent fixes hit the same wall one level down.** Per-category
recipe selection put `Power Generation` and `Construction` in front of the scorer for the first
time — 168 and 430 candidates against zero before — and the scorer refused them anyway, peaking at
31.9 and 105.3 against Advanced Fabrication's 1884. Per-resource extraction ranking produced the
same shape from the other side: peat reaches the scorer, both its slots are placeable, and it still
never gets a site. Putting the excluded categories in front of a scorer that ranks by absolute
margin does not un-exclude them.

The change costs a **golden reshuffle**, and that cost was why it was held rather than why it was
avoided: every previously blessed golden recorded a world evolved under the quadratic. Measured
over one industrial warm start, 15,549 build candidates — quadratic median 13.54, max 1884.33;
linear median 0.106, max 2.81.

**A road tracks the build curve by construction** and moves with it: it is priced *under* the curve
(`0.3 × net / build_cost`) because a road earns no revenue itself, it unlocks a future build's.

The `strategy_weight` biases toward the actor's **economic focus**, giving distinct-but-legible
personalities for free. The focus was once a corporation's specialist premise, the industrial
focus; with the corporations retired (Ben, 2026-10-23) the build scorer keeps its focus weight,
and the focus it reads is now the nation's economic focus (Ben, 2026-10-26) — the character field
`NATION_GENERATION.md` derives (extraction / processing / trade). A **solvency
gate** (cash − committed spend > reserve floor, `corp_reserve_floor`) vetoes any spend that breaks
the floor; stage B layers priority buckets and predictive spending over it (§ 2B).

### 2B. Stage B — strategy, priority buckets, predictive spending

- **Strategy layer.** `corp_strategy` is a named alias of `industrial_focus` — the actor's
  economic focus (extraction / processing / trade), read onto the same three values, IS its strategy, kept as its
  own concept so the bias is legible and can diverge from the generation-time focus later
  without a signature break. `focus_weight` biases build/survey scores by this strategy.
- **Priority buckets** (`corp_priority_bucket`: `must_have` / `should_have` / `nice_to_have`),
  derived deterministically from each candidate's `corp_decision_reason` via `bucket_for_reason`
  — `dial_idle` is Must-Have (stops a sustained loss's wage/maintenance bleed); `dial_recipe` /
  `dial_workforce` / `dial_resume` / `trade_surplus` are Should-Have (tune or restore a running
  asset, or bring cash in); `best_build` / `survey_expand` / `hire_available` are Nice-to-Have
  (expansion). Candidates sort bucket-ascending before score-descending, so a Must/Should-Have
  action is never starved by a higher-scoring Nice-to-Have one. Only Nice-to-Have candidates carry
  capex (dials are free), so the "never starve a higher bucket" rule is enforced by gating
  build/survey/hire spend against a **stricter** floor: `corp_should_have_buffer` sums
  `estimate_building_profit(...).input_cost` over the nation's own running processing facilities —
  the cash needed to keep feeding them this tick — and `nice_to_have_floor = reserve_floor +
  should_have_buffer` is the gate a build must clear, on top of (not instead of) the reserve
  floor.
- **Predictive spending.** `forecast_glut_multiplier` forecasts a candidate build's added supply
  (`base_rate × richness × workforce × (1 − hazard)`) over a horizon of
  `build_duration_ticks + forecast_clearing_ticks` (a quarter — "one clearing pass"), **read in
  quarters against the market's demand** (Ben, 2026-12-29), so a six-month plant is weighed as three
  quarters of output against one quarter's want, whatever a tick is. It reads the **local
  market's PUBLIC `supply`/`demand` aggregates only** — the same facts `export_corp_blackboard`
  would show a rival (BL-068, competitor visibility; DISCOVERY.md), never a private read. **A
  market with no bid is read by what it lists (Ben, 2026-10-07; BL-1227, idle mines).** No bid
  against listed supply is a glut, not a missing signal: the projected ratio is unbounded, so the
  build is vetoed (the scorer had built 1,745 fibre and 461 hide sites into markets with no buyer
  and hundreds of thousands of units listed). In play — once a market has cleared — no bid and
  nothing listed is a **dead market**, and the build is vetoed too. Only before a market has ever
  cleared is "no bid, nothing listed" no signal, and that yields no penalty (the AI cannot
  forecast against a fact it cannot see). **What counts as a bid (Ben, 2026-10-07, scoping the
  veto):** the market's demand **plus** the want the retired fair-price ceiling once silenced (the hauler-only
  register — an aggregate market fact, like demand; without it a mine is vetoed exactly when its
  processors are priced out and need it most), **plus** the off-book **want** on that market — what
  the space programme, network upkeep and procurement **wanted** there, filled or not (Ben,
  2026-10-08: a buyer exists before its supply does, or no rival could build the first spacecraft
  components or propellant plant; a record of draws alone only appears once the goods do), **plus**
  what a **running** processor in that market consumes off the shelf — a running plant and
  what it consumes are observable (`../ui/DISCOVERY.md` § Competitor visibility; Ben, 2026-10-08);
  an idled or decommissioned plant consumes nothing and is no buyer. **Where a want with no holder
  lands (2026-10-08, NR-984):** a nation's want for a good that no shelf yet holds is
  recorded at its **capital's** market — so a nation can start one such chain, at its capital,
  and the want follows the good to wherever it is first held. Each of these is held for
  the scorer's evaluation cadence, so a buyer is seen by every nation that evaluates between
  two of its draws, not only by one due on the next tick. Otherwise the projected supply/demand ratio is unpenalised at or below
  `glut_taper_ratio` (1.0), tapers the build's score linearly to zero at `glut_veto_ratio` (2.0),
  and vetoes (removes the candidate entirely) at or above it. The taper and veto apply only to
  build candidates; survey is unaffected (a body's total surveyed area doesn't glut a market). The
  workforce dial reads a narrower buyer signal — posted demand alone (§ 11, the dial reads posted
  demand) — and is not vetoed. **The glut forecast counts the plants already building (BL-1442,
  post-capacity starvation).** The projected supply is the market's listed supply **plus the
  nominal output of every extraction site and processor under construction on that market** —
  what those sites will list once they stand, at the staffing construction gives them — plus the
  candidate's own added supply over the horizon. Under-construction state is public
  (`../ui/DISCOVERY.md`), and the draw side already counts a pending processor's committed draw
  (§ Build only what runs), so this is the same corrected estimate on the supply side. Blind to
  its siblings mid-build, every nation due while they built read the same thin supply and built
  into one glut: on one curated seed 14 oil-fired plants were started on one market in 42 ticks,
  power priced at 0.55 of base by play tick 50, and the loss reflex then idled most of them.
- **Price ahead (Ben, 2026-12-29).** A new works is priced at the prices it will leave, not at
  today's: its output at the lower of the two, each input at the dearer. The price it will leave is
  the clearing's own target (`../economy/MARKETS.md` § Price resolution) once this works and every
  plant to come stand. **Plants to come are those under construction and those waiting in the
  nation's own build queue** (Ben: *"Pricing should include the buildings in the queue as well, not just its own
  price"*). Another nation's waiting orders are private and never read, the player's included
  (Ben, 2026-12-31). An upgrade counts by what it changes over the plant it replaces. The shelf is read where
  it is heading: a market that will list more than it wants fills its shelf, so a month's want on it
  counts as supply; one that will list less drains it, so it counts for nothing.
  - **Buyers answer the price.** Households and background buyers want more as a price falls, so the
    want is re-read at the price it leads to, on their own elasticity curve
    (`../economy/POPULATION.md` § Population demand).
  - **It must pay at those prices**, by `new_works_min_margin` of its revenue (0: any profit).
  - **Asked again after each pick**, so a nation's second works is priced behind its first.
  - **Where it does not apply.** A generator for a short grid is judged on its grid. A good nobody
    wants in public reads today's price, since its buyer may post no demand. An imported input keeps
    its import cost. Mines, upgrades and startups read today's prices.

Verified by `tools/verify/corp_ai_predictive_harness.cpp` (R1: the reason→bucket mapping; R2: the
Should-Have buffer is well-defined and never loosens the floor; R3: the forecast is
visibility-honest, monotone, tapers, and vetoes at the documented ratios; R4: an end-to-end
saturated-market scene vetoes a build the plain stage-A scorer would have taken) and
regression-checked against `corp_ai_harness.cpp`.

### 2C. Trading

Ben, 2026-08-07, resolving NR-083: *"Order book needs to be a background process, the AI must be
able to trade as a player does."* A player-only fence over the trade verbs was proposed and
explicitly rejected, so the scorer reaches trade exactly as it reaches build and survey — through
the player's own verbs on the command seam. The order book and its sell orders retired with
corporation pools (`../economy/MARKETS.md` § The shelf economy); what a nation trades is
the **manual trade** (`../economy/TRADE.md` § A trade), under the § 11 grant *a rival may set its
own trades* (Ben, 2026-10-10).

**Auto trade is not a decision.** A nation's unreserved trade points are spent by the trade
pass on the best-margin routes every tick, for every owner alike (`TRADE.md` § Auto and reserved
trade). The scorer decides only which routes to **pin** as manual trades, which to **clear**, and
how many points to **reserve** for them.

**One estimate, one code path.** The scorer ranks routes with the trade pass's own ranking
(`rank_trade_routes`): every route among the markets the nation's own Marketplaces and Ports
reach whose margin per unit — destination price less source price less the network's haul per
unit — beats `dispatch_margin` of the source price, ordered by **margin per point** (margin per
unit × the good's trade capacity), ties by source, destination and good. It reads public prices
and the network's haul only — never another nation's trades, points or plans.

- **Eligible**: a rival nation whose trade buildings made trade points on the last trade pass.
  Never the player's nation — not even under spectate, where every other family scores the
  seat (§ 11 names "nothing for the player's corp", carried to the nation, and that is not
  widened here).
- **Pin** (`set_trade`): the best-ranked route the nation does not already hold as a manual
  trade, sized to what the destination can absorb above the landed cost (`trade_room`) and the
  source shelf holds, and capped so its manual trades together hold at most `trade_pin_share`
  (0.5) of the points it makes — the rest stays with auto. **Score**: the expected cash per tick,
  margin per unit × the units its points move, × the personality jitter. **Spend**: one tick's
  outlay at the landed cost, under the solvency gate. Bucket Nice-to-Have: a route lays cash out
  at the source before its landing pays it back.
- **Unpin** (`clear_trade`): a manual trade of its own whose route now loses — margin per unit
  at or below zero at current prices and haul — or can no longer run. **Score**: the loss
  avoided per tick, −margin × the units its points move (zero for a route that cannot run: it
  ships nothing and costs nothing, and is cleared only to free its points). Bucket Must-Have, as
  an idle is: a losing trade runs until its owner changes it, so it is a standing bleed. The gap
  between the pin's margin floor and the unpin's zero is the hysteresis.
- **Reserve** (`set_trade_reserve`): after any pin or unpin, the reserve is set to the sum of the
  nation's manual trades' points in the same evaluation, so a new pin is supplied on the very
  next trade pass. Bookkeeping: no spend, outside the trade budget.
- **Budget**: at most `max_trades` (1) pin or unpin per evaluation. A trade command's subject is a
  market or a trade, never a building, so it takes no dial slot and records no building cooldown.

`trade_pin_share` and `max_trades` are `corp_ai_params` fields. The rule is a grant of reach, not
of skill: no price trend, no timing, no reading of a rival's shortage. Verified by
`tools/verify/ai_trade_harness.cpp`: a rival pins the ranking's best route within its share,
keeps its reserve equal to its manual points, unpins a route turned losing, never acts for the
player's nation, and two runs from one start issue the identical commands.
There is no directed dispatch: a rival does not name a one-off convoy. Every shipment is a trade's
(`../economy/SUPPLY.md` § A shipment).

### Hysteresis & action budget

- **Do-nothing bias**: a dial candidate must beat the incumbent (or doing nothing) by a relative
  margin `theta` (0.15) — the anti-thrash rule. Applied inside the **dial** enumeration only;
  build, survey and hire candidates pass through no hysteresis test.
- **Cooldowns**: a building that changed recipe/workforce/state holds for `cooldown_evals` (4)
  evaluations. **Both tiers set it** — the reflex tier idles a building directly on
  `building_component` and records the cooldown its state change warrants, so the strategic tier
  cannot reverse an eight-tick-loss idling on its next evaluation. Two tiers own the
  `decommissioned` flag; the cooldown is what keeps them from fighting.
- **One estimator for both directions.** Idle and resume score on the same model —
  `estimate_prospective_profit`, which also makes idled *processors* resumable. Three details make
  that call honest: it takes the **existing** building and reads its real workforce dial rather
  than pricing a fresh probe at construction defaults; it takes the **stack rank the building
  actually holds** rather than counting itself a second time in its stack's combined draw; and it
  credits only the **labour share** of maintenance as saved by idling, since the fixed material
  share survives decommissioning (the BL-049 wage/maintenance split). The idle side carries the
  mirror image. `ai_skill_harness` counts the reflex tier's idlings alongside commands, so
  idle/resume oscillation is readable from the instrument, and its dial-thrash ceilings are
  blessed from runs without it.
- **The workforce dial is scoreable both ways.** `solve_workforce_target` reports its own
  modelled gain (an out-param; it computes both endpoints), so a profitable building can be
  scored for cutting its target and a loss-maker for raising it; a sign taken from the building's
  current variable margin would only ever find one direction.
- **Budget**: per evaluation, at most `max_builds` (1) construction + `max_dials` (3) dial
  changes + `max_trades` (1) trade pin or unpin + one hire per nation (the trade reserve's
  correction is outside it); total committed spend capped
  by the solvency gate, each accepted candidate reserving its spend against the later ones in the
  same evaluation.
- **Determinism**: stable iteration (sorted `corp_ids`, stored asset order, tile-index order);
  ties break on lowest entity id; the only randomness is `corp_personality_jitter` — a per-actor
  hash of `personality_seed` in [0.9, 1.1] used as a fixed personality jitter on weights —
  constant per campaign, deterministic by construction.

**The decision record.** Each applied command is a `corp_decision` — `{tick, corp, command,
winning_score, runner_up, reason}` — in `corp_decision_ring`, a 256-entry ring that is derived
observability, not save-format state. `runner_up` is **the best candidate the nation did not take**
in that evaluation (rejected by a budget, the one-touch rule or the solvency gate) — the foregone
option belongs to the evaluation, not the command (NR-232).

**A command the seam refused is not a foregone option.** `apply_corp_command` mutates nothing on
refusal, so a refused candidate was never available to take, and it belongs in no counterfactual.
This is not a corner case: the recipe margin-chase is deliberately enumerated without the switch
cost and without the cooldown the seam applies, so the same high-scoring chases are proposed and
refused every evaluation — enough, on the shipped world, to make the top refusal the runner-up of
every decision a nation took.

**Scored within one budget family, never across.** The candidate families — build, dial, survey,
hire, trade — are the action budgets above, and each is scored by **one formula in
one unit**: a build by `net / capex`, a dial by the estimator's modelled per-tick gain, a trade
by the cash per tick a route pin earns or an unpin saves. Those scales are unrelated, so a
comparison across families states nothing, and an evaluation-wide maximum makes
`runner_up ≥ winning_score` the ordinary case — which is a decision surface that reports the same
thing about every decision. The runner-up is therefore **the best option foregone in the winner's
own family**: the competition this command actually won. Because candidates sort by bucket before
score, `runner_up` can still legitimately exceed `winning_score` within a family (NR-226) —
a Must-Have idle displacing a higher-scoring Should-Have dial; aggregators must not treat the two
as a contest.

---

## 6. The command seam & state export (shared with multiplayer)

The scorer does not mutate the world directly. It emits **`corp_command`** records —
`{tick, actor, verb, args}`, the actor a nation (the type keeps its corp name) — applied at the tick boundary through the player-grade validation
above. This is deliberate triple-duty:

- **AI**: the command stream *is* the decision log. The ring of commands + score rationale
  (winning score vs best foregone) is the AI's legibility surface, its replay artifact, and the
  skill-harness's input.
- **Multiplayer**: `MULTIPLAYER_PRINCIPLES.md` § Preserve now #2 — lockstep exchanges exactly
  this: small serialisable intents tagged with their tick. An AI nation is a local command source;
  a network player is a remote one; the seam is identical. (`canvas_command` stays
  navigation-only; `corp_command` is its sim-mutating sibling.)
- **Out-of-process policies (C/D)**: an external policy consumes the state export and returns
  commands — the same contract, across a process boundary.

**A command may be legal only before play (Ben, 2026-09-24).** Choosing the nation to play
(`take_seat`) is a game act, so it is a `corp_command` like any other and an agent can make it;
but it means nothing once play has begun. The **host** checks the phase — the in-play hosts
(`--serve`, the live agent seam) refuse a pre-play verb as `rejected_state` — and the seam
validates its arguments as untrusted input like every other verb. This is the pattern for any
act that belongs to setting up a game rather than playing it: one verb, one dictionary entry,
the phase gate at the host, never a second command path.

**State export** (`export_corp_blackboard`, `--export-blackboard <corp|all>`; BL-206, blackboard
export). A compact, tick-tagged, per-nation view of `corp_fact` records — `(tick, subject,
predicate, value, confidence, provenance)`, schema-versioned, deterministically ordered
(subject-kind section, then entity id, then predicate), emitted as JSONL — that is
**visibility-honest**: it contains only what that nation could see under the BL-068 rules and its
own fog state — own buildings, trades and cash in full; public market prices/aggregates; rival
*buildings* but not their internals; its own routes and survey state. The AI reads through the
same information asymmetry the player does; anything else is the fog cheat the calibration
research warns against.

**The session actor.** `--serve` turns this seam into an external input surface, and validation
written for the trusted in-process caller does not transfer to it. Authority lives at the
**protocol layer**, not in `apply_corp_command` (the in-process scorer legitimately commands every
rival and must keep doing so): a serve session has one **actor** (`--as <corp>`, default the
player's nation), `COMMAND` refuses any other actor with `rejected_not_owner`, and `BLACKBOARD` serves
only the actor's visibility-honest view. `--as any` is the explicit research opt-in (bot-vs-bot,
the trace corpus) — permissive mode exists but must be asked for and is visible in the
invocation. Every wire field is range-checked **as the value that lands in the destination**
before any narrowing cast, and a violation rejects the whole command with nothing mutated
(`verb=` is gated to `[0, corp_verb_count)`). The general rule lives in the standing rules: **an
AI-facing seam is an untrusted input boundary; validate the value that lands in the field, at the
boundary.**

---

## 6a. The action dictionary — the word interface's third leg

The seam above gives an out-of-process policy its **write** channel and the state export
its **read** channel. What neither states is *meaning*: which press to choose, and why.
**`docs/ai/ACTIONS.json`** (BL-270, action dictionary; readable mirror `ACTIONS.md`, generated by
`tools/session/render_actions.js`) closes that gap — every control in the game, catalogued
as `{press, typed args, preconditions, expected_output, reason_to_select}` across five
families (gameplay / canvas / lens / ledger / chrome).

Two properties matter for the AI use:

- **The gameplay entries are transcribed, not authored.** Their `args` and `preconditions`
  mirror `corp_command.hpp`'s verbs and `corp_command_result` rejections exactly; where the
  dictionary and the seam disagree, the dictionary is wrong and the fix is mechanical.
- **`reason_to_select` is the policy prior.** It states, in words, why a press exists —
  the design intent a language model conditions on before world state ever enters the picture.
  This is what makes word-based play (and word-driven generation, and the difficulty-level
  work — Ben, 2026-08-02) a prompt-assembly problem rather than a fine-tuning one: blackboard
  (read) + dictionary (meaning) + command seam (write).

The catalogue axes, for orientation: `user_stories.json` = player **intent**;
`question_log.json` (BL-260, UI justification store) = what a readout **answers**; `ACTIONS` =
what a press **does**.

**Consumption model (Ben, 2026-08-02).** A language agent never absorbs the store
whole: it holds the generated **`ACTIONS_INDEX.json`** (`[id, surface]` per action)
in context and fetches full entries on demand via
`tools/session/actions_query.js` (by id, family, or keyword) — the lookup the
MCP server wraps as the model's dictionary tool.

**Priority is NOT dictionary material (Ben, 2026-08-02).** Entries deliberately
carry no urgency or importance score. The live AI scores each *candidate* action
on a **2D urgency × importance map** at decision time, against blackboard state —
urgency (how much each tick of delay costs *now*) and importance (how much the
outcome matters to the strategy) are properties of the situation, not of the
verb. A static per-entry score was considered and rejected the same day: it
would claim `idle` is always urgent, when it is urgent only for a building
hemorrhaging cash. The dictionary supplies meaning; the policy supplies priority.

---

## 7. Communication & diplomacy — the chat principle (Ben, 2026-07-26)

Ben's steer: **since every rival is AI, coordination between rivals should happen in a communication
medium, not hidden state.** Rival nations message **publicly or in private groups** to form plans
(the rivals were corporations when this was ruled; they are nations since 2026-10-23);
diplomacy is *legible messaging*, not behind-the-scenes flags. This is a better diplomacy
principle than invisible opinion modifiers — and in multiplayer the same channels carry human
players, so the medium is actor-agnostic.

- **Surface**: **none in the shell.** The comms dock that carried the channels is retired
  outright, with every feed that posted to it, and nothing it carried moves to another surface
  (Ben, 2026-11-19; `../ui/LAYOUT.md` § The comms dock is retired). The medium below is the
  principle a future diplomacy surface answers to, not a panel the player has: channels are
  **Public** (every nation) plus **arbitrary groups** (any subset of nations).
- **Stage A**: messages are **templated, deterministic renderings of the decision log** — the
  reflex-tier agency events ("Meridian idled Ironworks — sustained losses") and the strategic
  tier's command stream. The world history log (§ 8a, `agency` and `decision` topics) is the
  AI-observability record; personality prose is Stage C's.
- **Stage C** (BL-334, Stage C dialogue layer): a small model speaks in-character in channels,
  conditioned on the scorer's decisions (§ 10g); AI↔AI private groups form plans the player
  cannot read — which is principled, because the *medium* is uniform and an intelligence mechanic
  (Discovery-model extension) can expose intercepts as content.
- **Determinism**: stage-A message text derives purely from deterministic events. Free-text model
  chat arrives only under the C-route rules (out-of-process, coarse-grained, replay-logged).
- **Player input**: when a diplomacy surface exists, a message posted to a channel has **no
  mechanical effect** — it is the hook Stage C consumes (the player negotiating with AI nations
  in language).

---

## 8. Decomposition

The build work of BL-199 is carried by:

| Item | Carries |
|---|---|
| **BL-202** (corp AI scored utility) | Stage A: the scorer, the corp-command seam + decision log, the state export |
| **BL-203** (corp AI predictive spending) | Stage B: strategy layer, priority buckets, spending forecast — the solvency answer (§ 2B) |
| **BL-204** (AI skill harness) | Seed-set skill-regression harness (bot-vs-bot goldens: solvency, net-worth curves) + the tick-boundary **state hash** (doubles as the multiplayer desync primitive) |
| **BL-205** (corp chat log) | The § 7 surface as first built: chat panel, channels + groups, agency-event feed — retired with the comms dock (Ben, 2026-11-19) |

Economics the scorer prices, settled alongside: **BL-153** (convoy pay by distance) and
**BL-193** (building stacks); **BL-160** (auto exchange policy) / **BL-161**
(counterparty allow/deny) are the AI's trade-policy primitives (their actor is now the nation) — the AI authors the same policy
objects via commands.

---

## 8a. The world history log

The project's first flat-binary serialisation seam (`src/world/history_log.{hpp,cpp}`; BL-208,
world history log): a **single interleaved, append-only, tagged, serialised** world log — not
per-body/per-actor logs, which fail the moment an actor acts on a body (every interesting
event) and would need a join with no shared ordering.

**The shape**, in `src/world/world.hpp`:

```cpp
enum class history_topic : uint8_t { genesis, checkpoint, decision, agency, trade_route, war };

struct world_history_entry {
    int64_t        timestamp;   // unit depends on topic — see below
    history_topic  topic;
    entity_id      body = null_entity;  // tag, null_entity if not applicable
    entity_id      corp = null_entity;  // tag, null_entity if not applicable
    std::string    event;
    std::string    consequence;         // may be empty
};

std::vector<world_history_entry> history_log;  // on `world`
```

**Timestamp is topic-scoped, deliberately.** `genesis`/`checkpoint` entries reuse
`history_event::years_before_epoch` exactly (positive = the deep/historical past, 0 = the 1960
epoch) — no conversion. `decision`/`agency`/`trade_route` entries — which only ever occur during
the live simulation, strictly after the genesis chapter's one-time bulk-insert at world setup —
instead carry the sim day tick. A reader branches on `topic` to know which clock it is reading;
nothing needs the two to compare numerically, because the vector's append order is already the
true chronological order end-to-end.

**The four sources, all additive to their existing consumers** (`ai_decisions`, `agency_events`
and `trade_routes` keep their own readers unchanged):

- **genesis** — `seed_genesis_history(world&, const generation_report&)` copies each body's dated
  `history_event` lines into the log at world setup (`app::setup_world`, right after
  `make_hard_coded_world`), tagged by that body's entity id. This is the bridge from
  `generation_report` (presentation-only; per `hard_coded_world.hpp` it never otherwise reaches
  `world`) into world state.
- **checkpoint** — the same call migrates `planetology_state::checkpoints` alongside genesis, per
  body, merged and stable-sorted into one chronological run. `checkpoint_record` carries no
  timestamp of its own; the resolution rule (a documented simplification, not an exact per-line
  pairing — `history_log.cpp`'s `resolve_checkpoint_timestamp`) takes the LAST dated history line
  at or before the checkpoint's own chain stage.
- **decision** — `corp_ai.cpp`'s strategic-tier push site logs a one-line narration of each
  applied `corp_decision` (verb + reason + score). `corp_decision_ring` is untouched.
- **agency** — both the reflex tier (`economy_system.cpp`'s recipe-rescue and idle-a-loser sites)
  and the strategic tier (`corp_ai.cpp`) log a narrated `agency` entry. The narration knows every
  verb, the procurement triple and the convoy pair included; no feed reads it.
- **trade_route** — `supply_system.cpp`'s `credit_arrived_convoys` logs only when a body-pair lane
  is **first established**, never on a repeat completion (which only bumps the existing
  `trade_route`). `world::trade_routes` and `body_activity_visibility` are untouched.

  **Two entries per establishment** (BL-282, route log tags both bodies). A new route is a
  *two-body* event but `world_history_entry` carries one body tag, so tagging only the
  destination would make a body-scoped "what happened at X" filter miss the route from its
  **source** side. The branch pushes **two** entries — one tagged `src_body`, one tagged
  `dest_body` — carrying the *same* narration naming both endpoints. Order within the tick is
  fixed **source then destination**, not iteration-dependent, so replays stay byte-identical.

  *Why not widen the struct.* A `body_b` field would change a struct four other call sites depend
  on, for one topic's need, and would leave every other topic carrying a field it never sets. Two
  tagged entries keep the one-body invariant and keep every existing reader correct unmodified.

  *The cost.* Route establishment doubles in log volume — bounded by **body-pair count**, not
  convoy traffic (a route is logged once, not per delivery), so the absolute growth is small: with
  *n* bodies the ceiling is `2 × n(n−1)/2` entries per actor instead of `n(n−1)/2`. The real price
  is duplicated narration: a reader rendering chronologically sees the same sentence twice with
  different body tags. Mitigation if that reads badly — keep the narration identical (it is) and
  let the renderer de-duplicate on `(tick, event)` when it is *not* filtering by body.
- **war** — `war.cpp`'s `declare_war` and every concluded peace (accepted or imposed) log the
  event (Ben, 2026-11-03, NR-1120; `../politics/RELATIONS.md` § 7, The public record). The same
  two-entry shape as a route, for the same reason: a war has two parties and the entry one tag, so
  one entry is pushed per party — declarer then defender — tagged by that party's nation in `corp`,
  carrying the same narration. The History ledger reads the entries tagged by the
  player's nation. Timestamp: the sim day tick.

**Serialisation** (`write_history_log`/`read_history_log`): a leading 4-byte magic (`"IOHL"`) plus
a `uint32_t` version (BL-107's magic-and-version rule), then an entry count, then each entry
length-prefixed. `read_history_log` rejects — rather than misreads — a wrong magic, an
unsupported version, an unknown topic byte, or a truncated stream, leaving the destination
world's `history_log` untouched on any rejection. Round-trip is field-identical. The whole-world
snapshot (`world_save.cpp`) embeds this stream whole, nested magic and all, rather than
re-defining its bytes. Verified by `tools/verify/history_log_harness.cpp` (built over the real
generated world, not hand-fabricated entries) and a determinism check in
`tools/verify/determinism_harness.cpp` (two identical-seed generations produce an identical
genesis+checkpoint chapter).

The nation and charter-building generation passes write into this same log — the substrate it exists
to hand them.

---

## 9. Citations

Sources gathered by the deep-research harness (2026-07-23). Each supports the claim noted.

- DeepMind — AlphaStar (Grandmaster StarCraft II): self-play RL ceiling + alien-play concern. https://deepmind.google/blog/alphastar-grandmaster-level-in-starcraft-ii-using-multi-agent-reinforcement-learning/
- OpenAI Five — Dota 2 with Large-Scale Deep RL: scale of self-play RL. https://arxiv.org/pdf/1912.06680
- Soren Johnson — "Game AI & Our Cheatin' Hearts": fair vs unfair cheats, transparency, playing-to-lose. https://www.gamedeveloper.com/game-platforms/analysis-game-ai-our-cheatin-hearts
- Victoria 3 Dev Diary #59 — AI: strategies + Priority-and-Score spending + predictive Spending Variables. https://www.paradoxinteractive.com/games/victoria-3/news/victoria-3-dev-diary-59-ai
- Victoria 3 Dev Diary #76 — Performance: tick-task model for budgeting economic updates. https://www.paradoxinteractive.com/games/victoria-3/news/dev-diary-76-performance
- Stellaris — "Is it true the AI cheats?" (Paradox forums): economy-failure-via-resource-handout. https://forum.paradoxplaza.com/forum/threads/is-it-true-that-the-ai-cheats.1139965/
- Game Developer — Designing AI Algorithms for Turn-Based Strategy Games: the 4X-space scoring loop. https://www.gamedeveloper.com/design/designing-ai-algorithms-for-turn-based-strategy-games
- Socratopia — Beyond State Machines (Utility AI / BT / GOAP): why strategy games avoid GOAP. https://www.socratopia.app/library/game-code-anatomy-en/chapter-12
- Tono — Game AI Planning (GOAP / Utility / Behavior Trees): comparative strengths/weaknesses. https://tonogameconsultants.com/game-ai-planning/
- Anbeeld — Designing AI for Strategy Games Through Modding: Clausewitz weighted-utility practice. https://anbeeld.com/articles/designing-ai-for-strategy-games-through-modding
- Vox Deorum — Hybrid LLM Architecture for 4X/Grand Strategy: LLM macro-strategy + subsystem tactics; 2,327 games. https://arxiv.org/abs/2512.18564
- Hierarchical Control in Multi-Agent Games (LLM planning + RL execution): action-KB masking to prevent illegal actions. https://arxiv.org/abs/2606.20014v1
- When Should We Prefer Offline RL Over Behavioral Cloning?: offline RL beats BC, tolerates suboptimal data. https://arxiv.org/abs/2204.05618
- Is Behavior Cloning All You Need? (horizon in imitation learning): covariate shift / compounding error. https://arxiv.org/pdf/2407.15007
- Metagame Autobalancing for Competitive Multiplayer Games: bot-vs-bot self-play to measure balance. https://arxiv.org/pdf/2006.04419
- Toward Automated Game Balance: self-play bots reduce manual testing / assess difficulty. https://www.researchgate.net/publication/355109124
- AgentAssay — Regression Testing for Non-Deterministic Agents: Pass/Fail/Inconclusive statistical verdicts. https://arxiv.org/pdf/2603.02601

**Two numbers the C-route sizing rests on.** Vox Deorum's per-decision latency and token cost are
published: **~1 minute per decision** (model-dependent) and **20.35M input / 555k output tokens per
complete game** for `gpt-oss-120b`. Paradox's per-tick AI CPU budget is not published (the
tick-task *mechanism* is) and is moot for the C-route — the model runs out-of-process and off the
sim's tick budget entirely.

---

## 10. MCP, the public field, and the small-local-model direction

A wide survey of publicly available LLM-grand-strategy work (2026-08-03), and the direction Ben
set on reading it. It answers NR-040's "what plumbing?" question.

### 10a. What MCP is, and why it is the answer here

**MCP (Model Context Protocol)** is an open protocol for connecting a language model to context
and actions. It is a *cable standard*, not a capability — it does not make a model smarter, it
standardises the socket a model plugs into.

The shape: a **server** exposes a resource (here, the game); a **client** is whatever agent
runtime is driving (Claude Code, Claude Desktop, a Gemini/Codex CLI, an Ollama-backed local
loop, or a bespoke harness). They speak **JSON-RPC 2.0 over stdio** (the server is a
subprocess) or over HTTP. The server offers three primitives:

- **tools** — functions the model may call, with typed arguments and enumerated failures.
- **resources** — read-only data the model may fetch by URI.
- **prompts** — reusable templates that tell the model how to use the above.

Four properties are what make it the right seam for Io:

1. **The model side stays entirely out of process.** `ProjectIo.exe` ships **no HTTP client, no
   API key, no cloud dependency**. The MCP server is a local process; with no client attached
   the game is byte-identical. This is the exact thing NR-039's walk-back rejected — a live API
   call inside the econ tick — avoided by construction rather than by discipline. The one
   network the engine does carry is multiplayer play between Io instances (Ben, 2026-12-11;
   `../tech/TECH_FOUNDATIONS.md` § Agent interface); it never reaches a model.
2. **Model-agnostic by design.** The same server serves a cloud frontier model and a
   locally-hosted small model, with no change on the Io side. That swap *is* the direction in
   § 10d, so the interface must not care which model is attached.
3. **Fair by construction.** Tools are the only write channel, so the model plays through the
   same validation and the same visibility rules as the player. The field converged on this
   independently — `civ6-mcp` routes every agent action through Civilization VI's own
   rule-enforcing Lua APIs rather than mutating state.
4. **It is the field standard.** Vox Deorum, `civ6-mcp`, `civStation` and CivBench all
   arrived at an MCP wrapper over a fixed verb list, separately. Adopting it costs nothing in
   originality and buys every existing client for free.

**Io's three legs fill the primitives near-mechanically:**

| MCP primitive | The Io asset that fills it |
|---|---|
| **tools** | `corp_command.hpp`'s verbs — typed, validated, rejection-enumerated (`corp_command_result`) |
| **resources** | `--export-blackboard` JSONL (BL-206) — visibility-honest, deterministic ordering, schema-versioned |
| **prompts** | `reason_to_select` in `ACTIONS.json` (BL-270) — the design-intent prior, in words |
| the lookup | `ACTIONS_INDEX.json` + `actions_query.js` — the hold-the-index, fetch-on-demand pattern an MCP tool wraps |

The plumbing NR-040 asked about is **one wrapper**, not a subsystem.

### 10b. The public field

| Project | What it is | The transferable lesson |
|---|---|---|
| **Cicero** (Meta, 2022) | LLM dialogue + strategic planner for full-press *Diplomacy*; top-10% on webDiplomacy | Language and planning as **separate modules** with the planner controlling the language model — still the reference architecture for negotiation |
| **Vox Deorum** | LLM macro-strategy over Civ V + Vox Populi; **2,327 full games** | The load-bearing result — see § 10c.1 |
| **civ6-mcp / CivBench (Civ VI)** | MCP server (76 tools) over Civ VI's FireTuner debug protocol; open benchmark over frontier models | Names the two dominant failure modes (§ 10c.3) |
| **CivBench (Civ V)** | A different project of the same name, from the Vox Deorum authors: victory-probability estimators trained on turn-level state across 307 games | Progress-based evaluation — scoring a game before it ends |
| **civStation** | Voice-commanded Civ VI agent over a layered MCP | Human-sets-strategy / agent-executes — the counsel model, not the autopilot model |
| **CivAgent** (fuxiAIlab) | LLM digital player inside *Unciv*; explicitly built as a **data flywheel** | The play-to-collect-traces pattern Io's § 10d adopts |
| **CivRealm** (BIGAI) | Freeciv-web env with a server-proxy-client harness, RL *and* LLM agent interfaces | Turn-based pacing suits LLM latency; a proxy is the clean isolation seam |
| **SAGA** | Scene-graph + tool-augmented planner + dual-horizon feedback, over CivRealm | The best-documented recipe for *fixing* long-horizon play (§ 10c.4) |
| **Richelieu** | Self-evolving Diplomacy agent: memory, reflection, self-play, **no human data** | Self-play as the corpus source when no expert demonstrations exist — Io's exact position |
| **Agents of Change / HexMachina** | Catan agents that rewrite their own prompts and player code | Separating environment *discovery* from strategy *refinement* |
| **DSGBench / WarAgent** | Six-game strategic benchmark; multi-agent WWI/WWII/Warring-States sim | Fine-grained per-dimension scoring beats a single win-rate number |

### 10c. What the research actually says about *strategy*

The question is **not** "can an AI beat a human" — that was settled by AlphaStar and is not Io's
goal (§ "The goal": roughly human skill, beatable, legible). The useful findings are about *how*
these agents play, what breaks, and what a **small, local, text-driven** model can be expected
to do.

**1. Open-weight models already reached parity with a tuned algorithmic 4X AI — with a simple
prompt and no fine-tuning.** Vox Deorum's 2,327 games ran **`gpt-oss-120b` and `GLM-4.6`**, not
frontier cloud models: **97.5% survival vs the algorithmic baseline's 97.3%**, with all observed
differences statistically non-significant. This is the single most encouraging result for Ben's
plan — the bar Io wants (a genuine, beatable rival) was cleared by open weights, out of the box.
**The caveat is size, not openness**: 120B-class weights are open but not *small*. The gap to
close is 120B → a model that runs on Ben's machine, and that is a distillation problem (§ 10c.6),
not a capability problem.

**2. The LLM should hold only the macro layer.** Every project that worked delegated tactics to
algorithmic subsystems. Vox Deorum "decapitates" the game's algorithmic AI — replaces its
top-level strategic module and leaves every micro-tactical system in place. This is the A → B
utility core with a coarse layer above it that § 2 recommends, with 2,327 games of evidence
behind it rather than one paper.

**3. Personality is emergent and free.** Vox Deorum's two models developed distinguishable
styles unprompted — `gpt-oss-120b` leaned domination (**+31.5% domination victories** vs
baseline), `GLM-4.6` weighted conquest and culture evenly. Io does not need to author
personalities; it needs to *not flatten* the ones that appear. That is a strong argument for
keeping the strategy prompt thin and letting `focus_weight` (§ 5) supply the bias.

**4. The failure modes are consistent everywhere, and none of them is about raw intelligence.**

- **Myopia / step-wise greed.** Step-by-step reasoning is structurally a *greedy* policy: fine
  over short horizons, and it makes early commitments that amplify over time and cannot be
  recovered from. The stated minimum fixes are **explicit future evaluation, backward value
  propagation, and limited commitment** — and even *one-step lookahead* escapes traps where all
  step-wise strategies provably fail.
- **The sensorium effect** (CivBench, Civ VI). Agents miss information they never think to query.
  A purely *pull*-based tool interface silently punishes an agent for not knowing what to ask.
- **The knowing-doing gap** (CivBench, Civ VI). Models articulate the right strategy and then fail
  to execute it. The worked example: Opus-controlled Portugal spent 50 turns planning and
  executing a nuclear campaign to stop a French cultural victory, struck twice — and lost anyway,
  to a *diplomatic* victory it had stopped tracking.
- **The observation-belief and belief-action gaps** (studied on Llama-3.1, Qwen3 and `gpt-oss` —
  precisely the open-weight class Io is targeting). Models' *internal* beliefs about hidden state
  are measurably **more accurate than their own verbal reports**; those beliefs degrade with
  multi-hop reasoning, show primacy and recency bias, and drift away from Bayesian coherence over
  long interactions. Practical reading: **never ask a small model to carry world state in its
  head across a campaign — hand it the state, every time.**
- **Spatial blindness.** Tile maps defeat flat text context. SAGA's fix is a **map-semantic scene
  graph** that renders typed spatial relations as short per-unit natural-language context,
  instead of inflating the global token budget with the whole map.

**5. What measurably improves play, cheapest first.** This is the actionable ranking:

1. **Push state to the model rather than making it pull** — kills the sensorium effect outright.
   Io's blackboard export is a push artifact; the MCP server leads with it rather than making the
   model discover it.
2. **Pre-render context into words**, including spatial relations (SAGA's scene graph). Io's
   `expected_output` / `reason_to_select` fields are this.
3. **Mask to legal primitives.** Universal across every project; Io gets it free from
   `corp_command`'s validation.
4. **Add goal persistence with periodic re-evaluation, plus cross-game post-mortem** — SAGA's
   dual-horizon loop, Richelieu's memory-and-reflection, Agents-of-Change's self-rewriting
   prompts. This is the documented answer to both myopia and the knowing-doing gap
   (`STRATEGIES.md` carries Io's version; a goal layer above the scorer is BL-336, goal layer /
   myopia mitigation, parked until the scorer is observed exhibiting the failure mode).
5. **Only then, a bigger model.** Every project reports the scaffolding mattering more than the
   model tier.

**6. Distilling to a small local model is now a routine recipe, and on-task specialists beat
generalists.** Reported results in this class: a **1.7B specialist trained from traces beating a
744B frontier model on its target task**; Llama-3.2-3B going from 0.76% to ~55% on GSM8K purely
from frontier-model traces; 7B/8B supervised fine-tunes reaching 60% accuracy within ~1,000 steps
on a card-selection task. The recipe is consistent — **collect teacher traces → have the teacher
expand them into ~10k in-domain synthetic examples → filter with rule-based validators for
format, schema and novelty → SFT**. Io's advantage is that the validator is already built and
free: `corp_command_result`'s typed rejections mechanically identify any trace containing an
illegal or invalid command.

**7. The cost number that sizes the data plan.** `gpt-oss-120b` averaged **20.35M input tokens
and 555k output tokens per complete Civ V game**. Read it twice: it is why per-tick cloud
inference is not a shipping architecture, *and* it is the yield — one game produces ~555k output
tokens of decision trace. A few hundred logged games is a serious supervised corpus.

### 10d. The accepted direction (Ben, 2026-08-03)

**MCP is sanctioned.** Io has an MCP server over the three legs — blackboard export (read),
action dictionary (meaning), command seam (write). This replaces the computer-use reading
NR-040 recorded as the interim plan.

**The runtime target is a small, local model.** Not a cloud dependency, not a frontier model —
a model that runs on Ben's own machine, playing through text. Cloud inference is **not** the
shipped runtime and never becomes one.

**Cloud's only role is corpus generation.** A frontier model plays Io through the *same* MCP
interface; every decision is logged as an input/output pair — the blackboard state and dictionary
slice that went in, the command and its rationale that came out. Those pairs are the supervised
fine-tuning corpus for the local model. This is CivAgent's data-flywheel pattern and Richelieu's
no-human-data self-play, applied to a game whose deterministic seeds can generate the scenarios
for free (§ 3). Which layer that corpus trains is § 10g's ruling.

**The goal remains "fair, beatable, legible", not "strong".** Note that § "The goal" puts the
ceiling somewhere a fine-tune cannot reach it either way: the close race is produced by the world's
brakes, not by the agent's restraint, so a model that played *harder* would be answered by the same
coalitions and the same commons as any other leader. § 10c.1 is what makes this
credible: parity with a tuned algorithmic 4X AI was reached *without any fine-tuning at all*, so
the fine-tune's job is to get a **small** model to that bar — not to exceed it. Superhuman play
is explicitly not the target and would be a regression against the § "The goal" statement.

**What this does not change.** The simulation stays deterministic: the model is out-of-process,
commands still apply at the tick boundary through player-grade validation, and NR-039's proposed
determinism carve-out stays reverted. Trace logging gives replay for free — the corpus and the
replay log are the same artifact.

### 10e. The MCP server and the serve protocol

Two items carry the direction: **BL-278** (Io MCP server) — the § 10a wrapper — and **BL-279**
(trace corpus) — trace logging, corpus format, and the play → SFT-dataset pipeline (§ 10d, as
rescoped by § 10g).

**The serve mode.** `ProjectIo --serve [--ticks N] [--as <corp-id|any>]` (`src/main.cpp`) is the
persistent headless mode: it builds the canonical world once, then reads one request per line
from stdin and writes one response per line. The opcodes — `TICK`, `BLACKBOARD corp=<id>
ticks=<n>`, `COMMAND corp=<id> verb=<n> ...`, `CORPS`, `BODIES`, `SHUTDOWN` — live in
`src/core/agent_protocol.{hpp,cpp}`, shared verbatim with the live seam (§ 10j), and reuse
`export_corp_blackboard`/`to_jsonl` and `apply_corp_command` (no bypass) underneath. `COMMAND`
parses every argument key every verb reads, and every `corp_command_result` has a name on the
wire, so a business decline ("the treasury cannot pay", "not your ground") is never
reported as a syntax error — typed, enumerated failure is the property § 10a leans on for
self-correction. A `TICK` runs the whole tick sequence, surveys included, so a dispatched survey
progresses and reveals tiles an agent can then build on.

**Enumeration.** `CORPS` returns one JSON line per actor (`id`, `name`, `is_player`,
`home_nation`) then `END`, because actor ids in a generated world are non-obvious (NR-061). The
actor is a nation (Ben, 2026-10-23); the opcode keeps its old name.
`BODIES` is its sibling: `survey` takes a body id as `subject`, while the
blackboard keys market facts — its own trades included — by **market** id. A market fact's
subject is therefore not a body to pass to those verbs: resolve it with the market's `body` (or
`BODIES`). Without `BODIES` an agent could never name a body it has no activity on, which is every
body worth surveying.

**The wrapper.** `tools/mcp/server.js` spawns that process and speaks MCP-over-stdio to it —
hand-rolled JSON-RPC 2.0 (no SDK dependency) covering `initialize`, `tools/list`, `tools/call`,
`resources/templates/list` and `resources/read` (`blackboard://<corp>`). Seven tools:
`get_blackboard`, `issue_command`, `advance_tick`, `lookup_action`, `list_actions`, `list_corps`,
`list_bodies`. `get_blackboard` always returns the full current-tick blackboard — the
push-not-pull call from § 10c.5. The `reason_to_select` leg is served through
`lookup_action`/`list_actions` rather than as MCP `prompts/*`. `server.js` resolves the binary
across the Linux (`ProjectIo`) and MSVC (`ProjectIo.exe`) layouts; `--attach <port>` connects to a
live session instead of spawning a child (§ 10j).

**The committed checks.** `tools/mcp/smoke.js` drives `--serve` over the raw line protocol and
asserts the *shape* rather than the economics: every opcode answers, every verb reaches the seam
and returns a code that is actually in `corp_command_result`, a well-formed command is
distinguishable from a malformed one, and `SHUTDOWN` is acknowledged. It asserts nothing about
whether a given command *should* succeed — that is the `tools/verify/` harnesses' business.
`tools/mcp/session.js` is its sibling for play (§ 10h). The rule both encode: **a seam nobody
exercises is a seam nobody can trust.**

### 10h. AI play as a bug-finding instrument (Ben, 2026-08-13)

Ben: *"It seems like pushing for AI play will expose more bugs and give us actionable
improvements now."*

**This is a reframe of why the word interface matters, and it is worth stating separately from
§ 10d's runtime argument.** § 10d justifies MCP and a local model as the road to a *rival*. This
says the interface pays before any of that ships, because **an agent playing the game is a test
oracle no harness replicates**. Three sources of defects, in ascending order of yield:

1. **Running an existing instrument** — the skill harness's action tally, once it names every
   verb, reads an oscillation that had been the AI's dominant behaviour.
2. **Reading the seam** — protocol defects that never fail a run because nothing re-runs it.
3. **Asking what a player would actually try** — how a verb whose effect never arrives, an
   unnameable body, or a collapsed decline code surfaces. Nobody had played it.

A harness asserts what its author already suspected. A player discovers what nobody thought to
assert — and an *agent* player does it repeatably, at machine speed, and writes down what it tried.
Io's determinism makes this unusually strong: the world rebuilds identically, so a play transcript
is a replay artifact, and "append a move and re-run" reproduces the whole session byte-for-byte
before extending it.

**The instrument is `tools/mcp/session.js`**, alongside `smoke.js`. The division is deliberate:
`smoke.js` asks whether the protocol *answers* (shape, every verb, typed results), `session.js`
asks what happens when someone *plays* (agenda, consequence, surprise). Both are committed.

**What this does NOT change.** The § 10g ruling stands: the deterministic scorer remains the
action generator for the shipped rival, and an agent playing a nation is the research use of the
MCP server that § 10g preserves. What changes is the *value* assigned to that research use — it
is diagnostics, not spectacle.

### 10i. Spectator mode — the seat, not the exception (BL-409, spectator mode)

Ben, 2026-08-14, asked for a way to **watch the AI play in real time** and discover what
strategies emerge — explicitly as a way to describe and explain the project's aims, not as
a feature. Most of what that needs exists: the clock runs to 16× (a month every ~11 real
seconds), rivals act through `corp_command`, and every decision records `winning_score` /
`runner_up` / `reason`. What it adds is a **window** (the decision feed, BL-407, and the Strategy
readout, BL-411), and one rule.

**The rule is not excepted; its subject is removed.** The item's draft asked whether the scorer
could be granted the player's corp (now its nation) under a spectate flag — a fourth narrow exception alongside
the reflex tier, the workforce dial and the rival tier. Ben rejected the framing: *"In spectator
mode, there is no need to mark a corp as played by a human. 'Who plays your corp' collapses as a
question."*

That is the better model and a smaller change. The standing prohibition protects a nation
**because a human plays it**. A spectated session has no human owner, so the precondition is
absent rather than waived. `world::player_entity` survives only as a camera and ledger
anchor — a **viewpoint**, carrying no ownership meaning. Concretely, `corp_ai_params
::spectating` makes the two guards in `corp_ai.cpp` conditional, and nothing else in the
evaluation loop distinguishes the player's nation, so past those guards it is simply another
nation on the same staggered cadence.

**Two properties keep it honest**, both asserted by `tools/verify/spectator_determinism.cpp`:

- The flag **defaults false**, and an unspectated run is byte-identical to a build without the
  guards — the harness carries the dated `state_hash` provenance, and a spectated run hashes
  differently, so "spectating moves the world" has teeth too.
- Admitting one more nation **shifts no rival's cadence slot**, because the cadence index is
  over the sorted actor set, which does not change.

**The way in is chosen before play, and only before play** (BL-695, live spectate route; Ben,
2026-10-15). `ProjectIo --spectate` opens the session with nobody seated; it composes with the
`--autostart` family, with `--load` and with `--host-agent`. The retired seat screen offered the same
choice as **Spectate** in place of a nation; with seats drawn at random (Ben, 2026-12-11), the flag
is the way in (`../ui/STARTUP.md` § The seat). There is deliberately **no
in-game control** that
enters or leaves the mode. The reason follows directly from the paragraph above: because the
prohibition's *precondition* is what spectate removes, having-no-owner is a property of the
**whole session**, not a view a watcher steps into and out of. A mid-run flip would change,
halfway through a campaign, which nations the scorer may legally act on — a different
argument, and one nobody has made. Off by default, so an ordinary played session never reaches
any of this.

Two companions complete the seat: player-press affordances (construction placement, order entry,
workforce dials) are disabled under spectate — BL-413 (spectate disables player presses) — and
the spectated viewpoint opens on a nation worth watching rather than whichever nation the player
would have been — BL-418 (spectate viewpoint default).

### 10j. The live agent control seam (BL-412, live agent control seam)

`--serve` is headless-only by construction: `main.cpp` branches to the line-protocol loop
*instead of* `app::run`, so an MCP-attached agent plays invisibly and the only way to observe its
play is to read a transcript afterwards. Spectating the deterministic scorer (§ 10i) and
spectating a *language model* are therefore different jobs. This seam is the second one: the
**rendered app hosts an agent**, so a human watches an external model play a nation on the live
canvas.

**Transport.** `ProjectIo --host-agent [port]` (default 7717, composes with
`--autostart-play`) opens a loopback TCP listener once a campaign is running —
`src/core/agent_seam.{hpp,cpp}`, polled non-blocking from the frame loop, no worker thread.
The engine only **listens**: no outbound connection, no HTTP client, no API key — the § 10
invariant, untouched. The protocol is `--serve`'s line protocol *verbatim*: both hosts
(`run_serve` for headless use, and the seam) call the same parser in `agent_protocol.cpp`, the
same field validation, the same actor gate. The session actor is the player's nation — the seat the
agent occupies (this is *not* § 10i's no-seat mode; the seat is occupied, just not by a human).
Client side, `tools/mcp/server.js --attach <port>` connects to a live session instead of spawning
a child.

**Clock ownership — the agent gates the clock.** Attaching pauses the sim; a `TICK` request
releases exactly one econ tick (`sim_loop::advance_days(90)` through the same
day/econ-boundary crossings live play uses). The session stalls while the model thinks —
honest, and right for watching. The human keeps override: the speed keys still work, and
with the clock running a `TICK` waits for the next natural boundary instead.

**Determinism — commands land at tick boundaries only.** A wall-clock session where commands
apply on whichever *day* the bytes arrive is not replayable, which forfeits § 10h's central
property. So the seam defers every `COMMAND` to the econ boundary: applied there in arrival
order, against the post-step world of the tick just completed, stamped with that tick, and
**recorded** — `(tick, corp, verb, args, result)` in memory and `agent_transcript.log` on
detach/exit. `tools/verify/agent_seam_harness.cpp` proves the contract headless: a
socket-delivered schedule hashes identically to the same schedule applied in-process, the
transcript replays to the same `state_hash`, and an out-of-domain command is rejected whole
with the hash untouched. Request order is preserved on the wire (reads answer immediately
only while nothing is deferred ahead of them; `TICK` is a sequence point), so a lockstep
client frames responses exactly as it does against `--serve`.

**Scope.** § 10g stands: the deterministic scorer remains the shipped rival's action
generator. This seam is the research and diagnostics configuration § 10h argues for —
frontier-or-local models playing a nation interactively, watchable.

### 10f. Sources for § 10

- Vox Deorum — hybrid LLM architecture for 4X, 2,327 games, open-weight parity, per-game token cost. https://arxiv.org/abs/2512.18564 · https://github.com/CIVITAS-John/vox-deorum
- CivBench (Civ VI, `civ6-mcp`) — MCP-driven Civ VI benchmark; the sensorium effect and the knowing-doing gap. https://tasolabs.com/blog/ai/introducing-civbench-season-001
- CivBench (Civ V) — *Progress-Based Evaluation for LLMs' Strategic Decision-Making in Civilization V*, from the Vox Deorum authors; a different project sharing the name. https://arxiv.org/html/2604.07733v1
- civ6-mcp — MCP server over Civ VI's FireTuner protocol; rule-enforcing API as the write channel. https://github.com/lmwilki/civ6-mcp
- civStation — layered MCP, human-sets-strategy/agent-executes. https://github.com/NomaDamas/civStation
- CivAgent — LLM digital player in Unciv; the data-flywheel framing. https://github.com/fuxiAIlab/CivAgent · https://arxiv.org/html/2502.20807v1
- CivRealm — Freeciv env with server-proxy-client harness for RL and LLM agents. https://github.com/bigai-ai/civrealm · https://arxiv.org/abs/2401.10568
- SAGA — scene graph, tool-augmented planner, dual-horizon feedback on CivRealm. https://arxiv.org/abs/2606.29932
- Richelieu — self-evolving Diplomacy agents; memory, reflection, self-play without human data. https://arxiv.org/abs/2407.06813
- Agents of Change / HexMachina — self-evolving agents rewriting their own prompts and code. https://arxiv.org/abs/2506.04651
- Why Reasoning Fails to Plan — step-wise greed, myopic deviation, and the three requirements for long-horizon coherence. https://arxiv.org/abs/2601.22311
- Why Do LLMs Struggle in Strategic Play? — observation-belief and belief-action gaps in open-weight models. https://arxiv.org/abs/2605.00226
- DSGBench — six-game strategic benchmark with per-dimension scoring. https://arxiv.org/abs/2503.06047
- WarAgent — LLM multi-agent simulation of historical conflicts. https://arxiv.org/abs/2311.17227
- Cicero — human-level full-press Diplomacy; controllable dialogue model + planning engine. https://ai.meta.com/research/cicero/ · https://github.com/facebookresearch/diplomacy_cicero
- Small Language Models for Efficient Agentic Tool Calling — targeted fine-tunes beating much larger models. https://arxiv.org/abs/2512.15943
- Model Context Protocol — the specification. https://modelcontextprotocol.io

### 10g. Ruling on the C-route feasibility note (Ben, 2026-08-08 — NR-094)

`docs/ai/LANGUAGE_POLICY_FEASIBILITY.md` ran the two feasibility gates § 10d implicitly set — can
the runtime model be compressed, and does it run in budget — and both pass (3–8B compresses to
Vox Deorum's already-open-weight-parity bar; the per-decision budget is ~90s at 1×, ~5.6s at 16×
for 8 rivals, computed from `sim_loop`'s own constants, against ~3–7s of measured 8B-Q4 decode).
Neither gate disqualifies the local-model runtime target.

**The note also fixed which seat the model occupies.** A "small local model plays through text"
framing reads as the model calling `issue_command` directly — the model AS Stage A/B, replacing
the scorer's action-emission. That was never the plan § 7 set: **Stage A/B (the deterministic
scorer) is the action generator; Stage C is the model speaking in-character in channels** — a
dialogue layer over the decision stream, not a replacement for it. MCP and the local-model target
both stand; the ruling is explicit about the Stage.

**Ruling: adopt the Cicero configuration the note recommends, as Stage C's concrete shape.**

- **Stage A/B stays the action generator, indefinitely.** `corp_ai.cpp`'s scored-utility core
  (or a future RL policy, § 8 of the note — not disqualified, just not chosen) keeps emitting
  `corp_command`. Distilling `corp_ai.cpp` yields, at best, `corp_ai.cpp` — there is no skill
  upside to buy, only legibility and determinism to lose, and both are named requirements
  (§ "The goal").
- **Stage C is a conditioned dialogue layer over the `corp_decision` ring**, not an independent
  planner. Cicero's shape exactly: the scorer's winning command + reason code IS the "intent" a
  small (Cicero's own reference point: 2.7B) model is conditioned on to speak in Public/private
  channels (§ 7). This is where the diplomacy capability lives — separable from action
  generation, per the note's § 7. BL-334 (Stage C dialogue layer) owns it.
- **A goal layer above the scorer stays a live, separate option** — BL-336 (goal layer, myopia
  mitigation), for when/if step-wise myopia (§ 10c.4's documented failure mode) is actually
  observed rather than assumed.
- **The constraint tax (the note's § 6) is the reason this isn't merely a style preference.**
  Small models measured dropping from 91.5% to 48.0% executable accuracy under a hard schema,
  with the damage entering where instructions suppress deliberation — exactly the failure mode a
  model-emits-`corp_command`-directly design sits on. Keeping the scorer as the action generator
  avoids the risk instead of mitigating it.
- **The trace corpus (BL-279) trains Stage C.** Its corpus is bootstrapped from `corp_ai.cpp`'s
  own decision ring first (free, no cloud spend, exactly the note's § 9 "bootstrap from the
  scorer" instruction) and trains the **dialogue layer**, not an action-emitting model. Cloud
  play through the MCP server remains valuable for a DIFFERENT reason: an external agent
  (frontier or otherwise) playing a nation interactively is the research and diagnostics use of the
  server (§ 10h), not the shipped rival AI's architecture.
- **MCP, the server, and the local-model-as-runtime-target all stand exactly as § 10d states.**
  This ruling changes which Stage the model occupies, not the transport or the
  no-cloud-dependency invariant.

**What this does not settle.** Whether Stage C ships before or after the AI-opponent arc
closes (the parked DLC milestone numbered v0.2.0 until 2026-10-22, ROADMAP.md), and the model size/quantisation for Stage C specifically (Cicero's 2.7B is a reference
point, not a spec) — both inside BL-334's remainder. The note's ~300-token-per-decision assumption
was measured separately (BL-335, measure decision token cost): a minimal decision round is
~19–20K input tokens, a naive one ~26K, with output under 300 tokens; the compact encoding that
brings a round to ~1.5–5K tokens is BL-481 (compact blackboard encoding).


## 11. The grant register — what a rival may legally do



The prohibition itself lives in `.claude/rules/io-standing-rules.md` § Determinism & data

model, and is short: **no AI faction behaviour beyond the data-model minimum stub, and a new

widening is raised, never assumed.** What follows is the register of every exception given,

verbatim as it was recorded, in the order it was given.



It sits here rather than in the always-on rules for one reason: it is load-bearing when work

touches `src/world/corp_ai.cpp` or the corp-command seam, and inert otherwise, so a session

doing anything else should not have to carry it. Moving it changes nothing about its force.



Read it two ways. Forwards, it says what a rival may do. Backwards — and this is the reading

that matters — it is a record of subjects that each needed their OWN grant: the corp, then the

player's own corp, then hiring, then the spectated corp, then stance, then the nation, then

the political action against a corp a human owns, then the network. None of those followed

from the one before it. The constraints repeat in every entry because they are the terms, not

boilerplate: pure, seeded, deterministic, replayable, legal verbs only, never a planner.



- Do **not** build AI faction behaviour beyond the data-model minimum stub. **Scoped


  exception (BL-079, landed 2026-07-07):** background (non-player) corporations may take


  *narrow, local, deterministic* per-building actions from mechanical triggers — idle a


  persistently loss-making building, switch a floored recipe, throttle extraction as a


  deposit depletes. The player's own corp is never auto-acted on **strategically**.


  See `src/world/economy_system.cpp` (run_economy_step § agency).


  **Rival-corp strategic exception (BL-202/BL-203, landed 2026-08-01/02; widened by


  BL-293, 2026-08-08):** background corporations run a **deterministic scored-utility**


  layer over the corp-command seam — build, dial, survey, hire and sell decisions scored


  each tick, plus predictive spending, **plus standing sell orders on the open market**


  (`src/world/corp_ai.cpp`). Determinism is the binding constraint, not simplicity: the


  scorer is pure, seeded and replayable, and it issues only legal `corp_command` verbs.


  The trading grant is Ben's, 2026-08-07: *"Order book needs to be a background process,


  the AI must be able to trade as a player does."* It is deliberately a grant of **reach,


  not of skill** — a rival lists surplus stock above a hold threshold at a floor over the


  market's rarity price, and that first-cut rule lives in `corp_ai_params` so tuning it is


  a data change. What stays deferred is **nation** behaviour (backlog.json § BL-054) and


  any planner that is not deterministic. Authority: `docs/ai/AI_OPPONENT.md`.


  *Current reading (Ben, 2026-10-10, the shelf economy).* The order book retired with corporation
  pools (`docs/economy/MARKETS.md` § The shelf economy): there are no standing sell orders to
  place, and a rival sells everything it makes on landing, as every owner does. The reach this
  entry granted — to trade as a player does — is now exercised through trades, under the
  2026-10-10 entry below (*a rival may set its own trades*); the sell-order candidate has no
  subject.


  **Player-corp exception (BL-181, landed 2026-07-15):** the *workforce target* of a


  player building may be auto-solved each tick to maximise that building's profit — a


  **narrow, local, deterministic, opt-out** convenience for a single micromanagement dial,


  not strategic agency. It is opt-out per building (`building_component.workforce_auto`; a


  manual target pins it — from the management UI *or* from the `set_workforce` command verb,


  which since BL-293 clears the flag exactly as the press always has), and the


  `set_workforce_auto` verb hands the dial back. It never places, relocates, retargets,


  or decommissions. This is the *only* sanctioned auto-action on the player's corp; anything


  beyond this one dial stays prohibited. See `solve_workforce_target` in economy_system.cpp.

  **Amended 2026-10-13 (Ben): the dial is no longer opt-out.** The player's workforce is set
  by the game alone — one 25 % step a quarter (every third month; shown; 50 internal) toward the solver's best target, up to full employment — shown as 100 %, the internal 200
  (`../economy/PRODUCTION.md` § Workforce target and the auto-solver). The slider, the Auto
  control and the player's `set_workforce` / `set_workforce_auto` verbs are retired. The grant
  is the same single dial under the same constraints — pure, seeded, deterministic, never a
  planner — and it still never places, relocates, retargets or decommissions; what changed is
  that the player cannot take it back.


  **Rival-corp hiring exception (BL-324, landed 2026-08-08):** background corporations may


  raise units through the same `hire_unit` corp_verb the player uses — scored alongside


  build/dial/survey/sell in `corp_ai.cpp`'s candidate list, capped at one hire per


  evaluation, gated on the corp's own stockpile/market access (never on cash). A deliberate


  widening of the BL-202/BL-203 exception, not a new category: hiring is one more legal verb


  on the same deterministic scored-utility layer, not a planner of its own.


  **"Never on cash" governs AVAILABILITY, not spend (Ben, 2026-08-13, ruling on NR-218).**


  Which roster rows are offered is decided by stockpile and market access alone — a


  cash-poor corp still sees every row it has the goods for. But since BL-394 gave


  `hire_unit` a real credit cost, that cost is subject to the **solvency gate like every


  other spend**: the scorer carries it in the candidate's `spend`, so a rival cannot hire


  itself below its own reserve floor, and a hire reserves its cash against later candidates


  in the same evaluation. Availability is cash-free; spending is not.


  **Spectator mode has NO SUBJECT for this rule (BL-409, landed 2026-08-14).** Every


  exception above widens *what may be done to a corp a human owns*. Spectator mode is


  not another such widening — it removes the owner. Ben, 2026-08-14: *"In spectator


  mode, there is no need to mark a corp as played by a human. 'Who plays your corp'


  collapses as a question."* The prohibition protects a corp **because** a human owns


  it, so under `corp_ai_params::spectating` its precondition is absent and every corp


  evaluates on the same staggered cadence, `world::player_entity` included — that field


  degrading to a camera/ledger anchor with no ownership meaning. Two properties keep


  this honest, both asserted by `tools/verify/spectator_determinism.cpp`: the flag


  **defaults false**, so an ordinary played session is byte-identical (verified against


  the genuine pre-BL-409 build, `state_hash 3CBAD1D44EE71EDE` — that was the value AT


  THE TIME; the golden has since been re-blessed as the world legitimately changed, and


  `spectator_determinism` carries the dated provenance log, so read the harness for the


  current constant and this line as the historical claim it is), and admitting one more


  corp **shifts no rival's cadence slot**, since the index is over the sorted corp set.


  Outside spectate the prohibition is unchanged and absolute. **These two properties are


  what the harness guarantees — not RNG-stream-identical behaviour across a content


  change (Ben, 2026-08-24, ruling on NR-596).** `spectator_determinism.cpp` also carried


  a third, stricter check (a seated+spectated corp reaches every verb family it reached


  as a rival) that a resource-roster widening (BL-586 slice 2) broke through simple


  RNG-stream drift, unrelated to the new content. Bit-identical RNG-stream determinism


  across a content change was ruled out of scope for this harness — saves carry the


  actual world state, not a replay-from-seed, and occasional randomness is a deliberate


  strategy lever, not a defect — so that check is retired, not the two properties above.


  **Nation and polity behaviour is GRANTED (Ben, 2026-08-18, ruling 4 of NR-331), in the


  BL-202/BL-203 shape.** This is the exception that BL-054 (nation behaviour) had deferred


  indefinitely, and it is granted for **both** grains Ben named: Era −1 polities inside the


  generation sim, and campaign-era nations. The binding constraints are unchanged and are the


  whole basis of the grant — the behaviour must be **pure, seeded, deterministic and replayable**,


  a scored-utility layer issuing only legal verbs, and **never a planner**. What it admits: a


  polity choosing among its sim verbs; a nation holding a treasury, setting a tariff or tax rate,


  and enacting a law; a polity carrying pair-state toward another. **A polity's colonial claim
  by PURCHASE (Ben, 2026-09-09) is recorded here as a new sim verb rather than read into the
  existing ones** — same actor, same grain, same constraints, raised because a verb that creates a
  relationship (a province bought, its customs kept) is the shape the prohibition says to raise;
  `docs/generation/EXPLORATION.md` § Two ways to claim ground across water owns it. What it does **not** admit:


  anything whose timing, latency or ordering can vary the generated world (`docs/lore/HISTORY.md`


  is the authority for what the ladder produces, not a licence to randomise it), and any cloud


  model in the loop — the no-cloud invariant in `docs/ai/AI_OPPONENT.md` § 10 is untouched.


  Reason for the grant: three of the four systems Ben's 2026-08-18 brief names — international


  trade, logistics and diplomacy — are nation-grain, and `GENERATION_STRATEGY.md`'s economic


  premise already assumes nations that act. See `docs/development/SPRINTS.md` § Sprints 26–33.


  **A rival acting POLITICALLY against the player's corp is granted (Ben, 2026-08-22,


  answering the design register), on the same terms as BL-450.** This is the newest widening


  and the one whose subject is furthest from the original prohibition: a rival may **lobby**


  a nation to shift its budget weights or its law (BL-539), and a nation's derived stance may


  **gate the player's corp** out of a territory (BL-540) — both being consequences imposed on


  a corp a human owns by an actor the player does not control. Same constraints, unchanged:


  deterministic, seeded, scored-utility, legal verbs only, never a planner. It was raised


  rather than assumed (NR-517) precisely because reading the 2026-08-18 nation grant as


  already covering it would have set the quiet precedent this section exists to prevent.


  What it does **not** admit: a rival *enacting* law (only a nation can), or influence


  acquired outside the `lobby` verb.





  **A rival scoring STANCE toward the player's corp is a separate, corp-grain widening


  (BL-450, rivals score stance) and is GRANTED on the same terms and date.** It is called out


  separately because every other widening above is dated and scoped, and because its subject is


  the one actor this prohibition exists to protect: it is the first time a rival takes a


  *relational* action against a corp a human owns. Same constraints — deterministic, seeded,


  scored-utility, legal verbs only. Hostility remains a **declared state a corp opts into**


  (Ben, 2026-08-17), so a rival may score and declare it, never acquire it ambiently.





  **Rivals may EXTEND THE NETWORK, and direct convoys on it (Ben, 2026-08-24, the Sprint 18


  design form).** Two verbs join the scorer's candidate list on the same terms as every grant


  above — deterministic, seeded, scored-utility, legal verbs only, never a planner. (1)


  `place_road`, plus port / truck-depot build candidates scored like any building: the


  generator half of Logistic Points' constraint 5 (`docs/economy/LOGISTICS.md` § Logistic


  Points — a rival must be able to build the generator), honouring Ben's 2026-08-22 "before


  LP lands" ordering. (2) `dispatch_convoy` in its directed form, through the same


  `price_convoy_leg`/`commit_convoy` seam auto-dispatch and the player use — a grant of reach


  to the player's own verb, no fourth code path, its spend under the solvency gate like every


  spend. Raised on the form rather than assumed (the NR-517 precedent); fresh authoring — the


  purged BL-447 prose is reference only. Owners: BL-599 (rival roads and depots), BL-600


  (rival directed dispatch).


  *Current reading (Ben, 2026-10-10, the shelf economy).* Half (1) stands. Half (2) has no
  subject: the corporation convoy and its directed dispatch retired with corporation pools, and
  every convoy is a trade's shipment (`docs/economy/SUPPLY.md` § A shipment). A rival moves goods
  between markets through the 2026-10-10 trade grant below, not through a directed convoy.

  *What half (1) scores (Ben, 2026-12-04; BL-1837, rival roads investigate).* A rival's road
  candidate is ONE legal crossing toward ONE extraction site on its own ground, the site its
  road would open: a deposit tile no road reaches yet, whose only placement refusal is the
  missing road (or the reach budget), and which would then rank among the sites of its good the
  build scorer is shown; or a roaded site beyond its reach. The crossing runs from
  a tile of its own that already carries a road, into the site or along it, through the road
  verb's own gate, scored by the site's estimated net and priced at what the verb charges
  (credits and goods). At most one road an evaluation. A site more than one crossing from the
  rival's road is not proposed: a chain is only ever the product of repeated scoring, never a
  route held. A deposit on neutral ground is not a road candidate: a road laid for a site the
  claim alone would open is a road laid for the claim.




  **The Era −1 scorer may read the GRUDGE LEDGER, scoped to fear of annihilation (Ben,
  2026-09-11).** This is the newest widening and it is the one that most needed raising, because
  the rule it moves is written at the field itself: `history_sim.hpp` § Grudges states that
  "nothing in this sim reads a grudge to make a decision... the moment it became an input to the
  scorer it would be an agent term rather than an in-world force" (BL-827). Reading that as
  already covered by any earlier grant would have been exactly the quiet precedent this section
  exists to prevent, so it was raised.

  **What it admits, and the scope is the whole of the grant.** The campaign scorer may ask *will
  others attack me for fear of being wiped out next* — reading grudges held **against a third
  party**, that is, what a polity has demonstrably done to peoples like the one deciding. Every
  standing constraint is unchanged: deterministic, seeded, replayable, legal verbs only, never a
  planner, no cloud model in the loop.

  **What it does NOT admit, and each exclusion is load-bearing.** It does not admit a polity
  reading *its own* grudges to pick a target — that is the revenge term BL-827 declined, and it
  is a term inside the actor rather than a fact about the world. It does not admit any reading of
  SIZE or RANK: "the largest polity" is not the trigger, "the polity that has been doing this to
  people like me" is, and a quiet reimplementation as a size coefficient would pass every test
  and violate the rule this grant exists to satisfy. It does not admit treaties, negotiation or
  alliance objects — this is a fear response inside a generation sim, not a diplomacy layer, and
  BL-827's unbuilt grudge kinds (*a union refused*, *an ally abandoned*) stay unbuilt.

  **Why it is admissible where a rank term is not.** A grudge is a directed, decaying record
  carrying named events with a place and a date, so a coalition forming against a riser is
  explicable **on the map**: the player can ask why and be handed a list of what that polity did
  to whom and when. That is the bar every in-world force in this project has to clear, and a bare
  size coefficient cannot clear it. The check that the scope held is behavioural rather than
  structural: **a large but peaceful polity must attract no coalition, while a smaller aggressive
  one does.** Owner: BL-838 (fear of being next); `docs/generation/CIVILISATION.md` and
  `docs/politics/RELATIONS.md` carry the design.


  **A rival may read its OWN refused processor as a bid for its own mine (Ben, 2026-10-07/08;
  BL-1227, idle mines — the chain start).** The dead-market veto (§ 2B) stops a mine where no one
  bids, and a processor cannot be built where no input is made, so without this a new
  intermediate chain could not start in play at all. The grant: when the scorer refuses one of
  the corporation's **own** processor candidates **only** because an input is not obtainable, that
  candidate's prospective draw counts as a bid on the input, for the **same corporation's** mine
  candidates in the veto test of the same evaluation — and nothing else.

  **What it admits, and the scope is the whole of the grant.** It removes an impossibility; it
  adds no motive. Ben (2026-10-08): *"If the problem is AI motivation, then ignore. This should
  just be statistically possible."* So the refused draw lifts the veto and nothing more: whether
  the mine is then built stays with the ordinary estimate, unboosted, and a chain that rarely
  starts is the intended outcome, not a defect to tune.

  **What it does NOT admit.** It is not a plan: no two-building candidate, no reserved site, no
  memory of the refused processor across evaluations. It is private to the corporation that
  refused — another firm's refused want is not a public signal (a public register was offered and
  declined). It does not touch the player's corp. Pure, seeded, deterministic, replayable, legal
  verbs only, never a planner. The player sees unmet want on a ledger or lens in the visibility
  pass, not through this grant.


  **The workforce dial may read the build veto's composite bid (Ben, 2026-10-09; BL-1217, G1
  plants running — the dial's buyer signal).** Without it, the dial (`solve_workforce_target`)
  forecasts a plant's output from its own market's posted demand alone. At the settle's start that
  register is empty for goods whose consumers draw on their opening stock first: 244 steel
  consumers were running and bidding nothing, so the dial zeroed the steel plants that fed them,
  and the hold outlasted the demand's arrival two ticks later. The grant as given read the **same
  composite bid** the build veto reads (§ 2B, "What counts as a bid").

  **Narrowed the same day (Ben, 2026-10-09, the dial form).** Read by the dial, the composite bid would not
  read as a per-tick rate: procurement and the space programme note a whole lump, a pool-fed draw
  can also sit in posted demand, and later writers overwrite earlier ones. The grant is therefore:
  the dial's buyer signal for an output is **posted demand plus what running processors drew from
  their owners' pools** of that good — each unit once, never a unit already posted as demand — on
  the plant's own market, held for the scorer's cadence. Nothing else of the composite bid reaches
  the dial: no silenced want, procurement, space programme, launch fuel, upkeep or nation want.

  **What it admits.** One input, already ruled observable (a running plant and what it consumes,
  `../ui/DISCOVERY.md` § Competitor visibility). It is not a visibility change and adds no new
  term to the estimate: the dial still weighs that signal against the shelf and the price exactly
  as it weighs demand today.

  **What it does NOT admit.** No veto on the dial; no read of another corporation's plan, stock,
  or refused candidates; no body-wide or cross-market pooling; nothing for the player's corp.
  Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  *Current reading (Ben, 2026-10-10, the shelf economy).* **The dial's buyer signal is posted
  demand alone.** With no corporation pool, no plant draws on its owner's stock: a processor buys
  its whole need off the shelf, and the whole need is posted want (`docs/economy/MARKETS.md`
  § Want and fill). The second term of the narrowed grant — what running processors drew from
  their owners' pools — is therefore empty by construction, and the register that carried it is
  gone. The grant is otherwise unchanged; it admits nothing new.


  **Spare supply counts what households and the background take (Ben, 2026-10-09; BL-1217, G1b —
  processors sized against every buyer).** The supply clause (§ Build only what runs) judged a
  processor's input by the producers' output in reach less the draw of the *processors* already
  standing there. Households and the background pull draw from the same shelves first, so the
  clause admitted plants into markets whose output those buyers already took: 138 of the 314
  plants starved at the handoff were outbid that way, with their input produced within reach. The
  grant: spare reachable supply is net also of the **household and background draw** on each
  market in reach — the draws those channels made at the last clear, an aggregate market fact like
  demand. It reaches every use of the supply clause: generation's sized rule
  (`../generation/CORPORATION_GENERATION.md` § Pass 3, "Sized to its inputs"), the scorer's build,
  and its upgrade.

  **What it admits.** One more term in a test the scorer already runs; no new verb, no motive, no
  read of another corporation's plan or stock. It is not a visibility change: households' and the
  background's draws are aggregate market facts.

  **What it does NOT admit.** No forecast of future household growth, no reservation against a
  rival's plan, nothing for the player's corp. Pure, seeded, deterministic, replayable, legal
  verbs only, never a planner.


  **A rival may set its own trades (Ben, 2026-10-10; `../economy/TRADE.md`).** Trade is the only
  way goods move between markets, and the player and every AI corporation trade. The grant: an AI
  corporation may set, change and clear **manual trades** with the trade points its own Planetary
  Marketplaces make — a route from one market's shelf to another's, a resource, and the points on
  it — chosen by the scorer's ordinary estimate (the route's margin per point: destination price
  less source price less the network's haul), and may set how much of its points it reserves from
  auto. Auto trade itself is a system rule, not an AI decision, and needs no grant.

  **What it admits.** One verb family — set, change, clear a trade; set the reserve — over the
  corporation's own points, read from public prices and the network's haul. No read of another
  corporation's trades, points or plans beyond what is observable on the map.

  **What it does NOT admit.** No coordination between corporations; no trade on another owner's
  points; nothing for the player's corp beyond its own opt-out dial. Pure, seeded,
  deterministic, replayable, legal verbs only, never a planner.

  **A rival may build a Marketplace (Ben, 2026-10-10; `../economy/TRADE.md`).**
  Without it a rival's trade capacity would be fixed at what generation retrofits and the Ports it
  holds. The grant: the scorer may propose building a Marketplace in a market where the
  corporation already holds ground and no trade building. **It is scored as every build is
  (Ben, 2026-10-10, superseding the flat score given the same day):** its net is the profit of
  the trades its points would carry — the trade pass's own route ranking (public prices, the
  network's haul), best first — less its maintenance, wage and upkeep goods, over its build
  cost. The estimate reads what the last tick actually left over, never the standing shelf: a
  good's spare on a market is what landed there less what its buyers wanted; a route on the body
  is filled no further than the Logistic Points the market's anchor had left after the last
  trade pass; and a market whose spare cannot carry the Marketplace's own upkeep is no site. Only
  one trade building is under construction at a time.

  **What it admits.** One build candidate through the ordinary build verb, sited at the free tile
  of that market's catchment nearest its centre, under the usual placement, reach and materials
  gates and the solvency gate.

  **What it does NOT admit.** No forecast of a rival's trade, no race for a market, nothing for the
  player's corp. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **An AI nation may fill its own research queue (Ben, 2026-10-10; `../economy/RESEARCH.md` § The
  research queue).** Every nation holds technology and researches from a queue. The grant: a
  non-player nation's scorer may append **one frontier node at a time** to its own queue — a node
  whose requirements it holds or has queued — chosen by the relief the node's effects give the
  nation's binding terms, less its cost. The player's nation is never queued for in a seated session.

  **What it admits.** One verb — *queue a node* — over the nation's own tree, read from the nation's
  own state and the tree's public shape. It may take a side of a pick-one pair by that same score.

  **What it does NOT admit.** No plan beyond the next node; no read of another nation's queue or
  holdings beyond what is observable; no deed pursued — a quest's deed is read, never acted toward.
  Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **What a node is worth, and how often it may be picked (Ben, 2026-10-15).** A major scores for
  what it unlocks — recipes, buildings, the space gate, the next cluster — weighted by the nation's
  budget lines, not only for its read modifiers; the two sides of a pick-one pair break a tie by the
  nation's seed, so nations diverge. After a node completes, the scorer may pick again in the same
  quarter while the pool covers the next node — still one node queued at a time, in a bounded loop.
  A node on the route to a major takes a share of that major's worth, read from the route the queue
  previews today; this scores the next pick and is not a plan, since nothing is kept between picks.

  **A node that opens kit is worth that kit — granted (Ben, 2026-11-04, on BL-1436, kit in the age
  tree).** A new subject, so it was raised, not read into the worth rule above: a node's
  `unlock_kit` effect (`../economy/RESEARCH.md`) opens catalogue items, and the scorer may count
  them in the node's worth, weighted by the nation's own `military_research` budget line
  (`../politics/NATIONS.md`) and the units it fields. **Not admitted:** reading another nation's kit, units or queue beyond what is observable;
  a kit route kept between picks. Pure, seeded, deterministic, replayable, legal verbs only, never a
  planner.

  **Under spectate, the seat's nation researches too — granted (Ben, 2026-10-15).** A new subject:
  with nobody seated (§ 10i), the nation at the seat is queued for exactly as any AI nation is.
  **Not admitted:** any pick for that nation in a seated session.
  Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **The player is a nation — a NARROWING, and one subject RAISED (Ben, 2026-10-10;
  `../CONCEPT.md` § Player identity).** The player plays a major nation and operates its champion.
  Two things follow without a new grant, because each takes behaviour away: the player's nation is
  **never scored** by `nation_ai` (`../politics/NATIONS.md` § What a nation does each tick), and
  its champion is the player's corp, never auto-acted on strategically, exactly as before. Minor
  nations run shallower than the 2026-08-18 nation grant allows (`../politics/NATIONS.md` § Major
  and minor nations), which is a narrowing too.

  **A rival may act toward a nation a human plays — granted (Ben, 2026-10-10, NR-1026).** Rival
  nations and rival corporations may use **the same verbs toward a human-played nation that they
  use toward any nation**: a stance declared at it, a tariff aimed at it, war, a lobby paid to it.
  It is a new subject, not a reading of NR-517, which reached only a corp a human owns.

  **What it admits.** Exactly the verb set already legal toward an AI nation, chosen by the same
  scorers on the same inputs; the human-played nation is scored as a counterparty like any other.

  **What it does NOT admit.** No verb that exists only because the target is human; no read of the
  player's private state beyond what any nation may observe; nothing that acts ON the player's
  nation or champion, which stay unscored. Pure, seeded, deterministic, replayable, legal verbs
  only, never a planner.

  **AI builds logistics sources where it builds — granted (Ben, 2026-10-15; `../economy/LOGISTICS.md`
  § One pool).** Rival corporations and AI nations may build a depot, station or port to bring a building
  they are placing into Logistic Point reach, scored like any build over the same legal verbs. **Not
  admitted:** any build for the player's nation or champion; any source built for reach the scorer
  does not itself need. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **AI lays a depot chain to reach the capital — granted (Ben, 2026-10-21, NR-1059;
  `../economy/LOGISTICS.md` § How a tile's points get to it).** A widening of the grant above, and
  its own subject: since BL-1356 a depot delivers only when it chains back to its nation's capital, so
  one depot beside a far site can cost upkeep and cover nothing. A rival corporation or AI nation may
  therefore price a build at the WHOLE chain of depots it needs to be covered, and lay that chain, as
  the same scored choice over the same legal verbs. **The chain is one decision:** priced and laid
  in the tick the build is chosen, from the world as it stands; nothing is carried to a later tick,
  and a chain the scorer cannot afford in that tick is not started. **Not admitted:** any chain for
  the player's nation or champion; a chain laid for ground the scorer is not building on; any depot
  on ground the builder may not build on. Pure, seeded, deterministic, replayable, legal verbs
  only, never a planner.

  **No rival builds on the player's nation's ground (Ben, 2026-10-23, NR-1060).** A narrowing,
  not a grant: it takes behaviour away. No rival corporation's scorer places anything on ground
  the player's nation owns — no production building, and no depot, station or port. So the
  exclusions above read as both **builder** and **ground**: a rival lays a chain only where it
  may build, and it may not build there.

  **AI lays stations to feed its armies at war — granted (Ben, 2026-11-28; `../economy/LOGISTICS.md`
  § A unit draws off the road; `../military/MILITARY.md` § Occupation).** A widening of the two hub
  grants above, and its own subject: those lay a chain for a BUILD; this one lays it for an ARMY.
  A non-player nation at war may lay the inland-hub chain that brings its worst-fed land army to
  full Logistic Point cover. **Who asks:** its own land units standing on ground it holds — its own
  or ground it occupies, which is its ground for the war — that draw less than full cover there;
  each such tile scores its units' shortfall summed. **What it lays:** the chain `lp_plan_chain`
  plans to the highest-scoring tile a chain can reach (ties to the lowest tile id), every hub on
  ground it holds, through the build verb. **How far each tick:** the whole chain is planned, and
  the tick lays its prefix — the hubs, in the plan's order, that the build door admits now (its
  reach runs from completed sources); the rest waits for those to stand. **When:** only while its
  uncommitted treasury holds that prefix's capex, and never while a hub of its own is still being
  built on that body. **Trigger re-ruled (Ben, 2026-12-06, sprint 76 form):** with Logistic Points a
  bill, a front no longer lacks cover, so the chain is laid when a front's supply bill passes a share
  of the nation's income (calibrated). **What it lays re-ruled (Ben, 2026-12-08, NR-1367):** not
  the pool-era chain but the cut — truck depots on the road tiles its front's haul crosses, the
  least-covered first, and railway stations where rail serves the front, every one on ground it
  holds, through the build verb. The rest of this grant is unchanged. **Each tick is one decision:** priced and laid in the tick it is chosen, the
  first refusal ending it; nothing is carried to a later tick, which plans again from the world.
  **Not admitted:** any chain for the player's nation; a chain at peace; a hub on ground it does not
  hold. Ground of the player's that it occupies is ground it holds — the 2026-10-23 narrowing above
  guards the ground the player's nation holds. Pure, seeded, deterministic, replayable, legal verbs
  only, never a planner.

  **A rival major's state industry runs under its champion's layer — granted (Ben, 2026-10-11;
  `../politics/NATIONS.md` § State industry).** State buildings are a new actor grain: buildings a
  nation owns with no corporation between. A rival major's state buildings may take the same
  scored decisions its champion's buildings take, over the same verbs, paid from its treasury.
  **What it does NOT admit:** no decision for the player's own state industry, which is the
  player's; no state building for a minor; no verb a corporation lacks. Pure, seeded,
  deterministic, replayable, legal verbs only, never a planner.

  **The budget scorer stands in for the player's budget — a dated stand-in (Ben, 2026-10-16,
  NR-1048).** The player's nation has no budget verbs yet, so `score_national_budgets` writes its
  weights like a rival's. **Not admitted:** any other faculty scored for the player's nation, or the
  stand-in surviving the budget verbs' arrival (`../politics/NATIONS.md` § What a nation does each tick).

  **AI nations run space programmes — granted (Ben, 2026-10-15; `../economy/SPACE_ASSETS.md` § Era 1
  near space).** A new subject: rival nations may launch satellites, rovers and
  station modules, and build the launch infrastructure they need, chosen by the scored-utility
  nation layer over the same legal verbs and paid from the treasury. **Not admitted:** any launch
  for the player's nation; any corporation owning a space asset; a mission sequence planned ahead
  of the next launch. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **Rival nations go to space as the player does — granted (Ben, 2026-11-10; `../economy/SPACE_ASSETS.md`,
  `../military/SPACE_FLEETS.md`).** Widens the 2026-10-15 grant from its four classes to every space
  verb the player holds: station cores and modules placed in slots, templates, grid upgrades,
  astronaut training, space-unit designs, fleets and their moves, space convoys,
  off-world bases and space combat. Each is chosen one at a time by the scored-utility nation layer,
  paid from the treasury, over the same legal verbs. A rival may hold **one live design per
  space-unit class**, picked from what it has researched — the land designer's restriction (no rival
  designs) does not carry to space, because a hull with no design cannot be raised at all. **Not
  admitted:** any space verb for the player's nation; a sequence of launches planned ahead of the
  next one (a template is a target the scorer fills one launch at a time, not a plan it commits
  to). Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **Rivals trade and settle by rocket — granted (Ben, 2026-12-15; `../economy/TRADE.md` § Trade between
  bodies: rockets, `../politics/NATIONS.md` § Off-world bases).** Carries the 2026-11-10 grant onto the
  rocket model, where Haulers and Lander hulls are retired: rival nations fly rocket trade by the same
  automatic rule, choose each pad's arrival setting and boost method, build Launchpads on any body they hold ground on, and launch Landers. **Not admitted:**
  a Lander, pad setting or standing order chosen for the player's nation; a sequence of missions planned
  ahead. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.

  **The rules the scorers follow under it.** Each is read afresh from the world, once a month.
  *Base:* a nation that may found bases and has fewer than its dial wants (Landers in flight count) takes
  the body it has mapped most of within its rockets' one-way range, then launches the one thing that body
  lacks: a satellite, a rover, or a Lander to the site with the most deposit, from the cheapest
  pad. Every launch leaves its space reserve standing. *Rocket Works:* a nation whose running home pad has
  room for rockets, with no works of its own and none supplying that pad's market, builds one there, and
  the decision log says why; the general build scorer asks for a profit, which a works topped up to
  break-even never shows. *Boost method:* the cheapest per boost at posted prices. *Arrivals:* "One way
  trip" on a pad away from home when rockets are priced there at no less than at home, and the round trip
  is out of range or the best return load would not pay its boost; otherwise, and always at home, "Round
  trip only". Both settings change only when the new reading beats the standing one by a margin. A pad
  that feeds a base and can only be reached one way takes one-way trips whatever rockets fetch there.

  **A rival saves for its Launchpad — granted (Ben, 2026-12-29, NR-1467: "Yes, let them save").** A rival nation
  that holds Rocketry and has no Launchpad on its home body may hold its extraction sites and processing plants
  back until it has the money for one. **Not admitted:** saving for anything else, a Rocket Works included; choosing a build
  for a later month; any saving for the player's nation. Pure, deterministic, replayable, legal verbs only, never a planner.
  *The rule:* read afresh each month and never stored. While its Launchpad waits on the treasury alone (it asks to
  see twice its cost uncommitted), the nation builds no extraction site and no processing plant, new or upgraded, at home or
  away. It saves only when its mean monthly net over the last year would close the gap within `launchpad_saving_months`, so a
  poor nation goes on building. A generator its grid is short of never waits, and neither does any other spending: a
  nation at war may spend its surplus as it comes in, and its Launchpad then waits longer than the limit.

  **A rival may order food and water to its own bases — granted (Ben, 2026-12-15, NR-1432).** A rival
  nation may set and clear standing orders (`../economy/TRADE.md` § What flies) for **water and food
  rations only**, from its own home Launchpad to its own pad beside its own off-world base. A trade
  rocket carries what pays, and a small base's food seldom does, so without this a rival's base lives on
  luck. **Not admitted:** an order for any other good; an order for anyone else's base; any order for the
  player's nation, or for a multiplayer human's nation, connected or not — a dropped human's orders stand
  as they were left. Pure, deterministic, replayable, legal verbs only, never a planner.
  *The rule:* each month, when either good on the base's shelf and in flight to it would run out within
  a few months of a rocket's arrival, at what everyone buying there takes and what rots, it orders
  enough of both to last most of a year. The order is cut to the rockets its own bases' month needs,
  never more for another nation's. It waits until a home shelf can sell a few months of the short good,
  so no rocket flies near empty. Once that is there or on its way, it clears the orders. They fly by
  the player's rule.

  **A rival keeps its off-world base garrisoned — granted (Ben, 2026-11-10, NR-1206).** The land
  scorer's keep-home rule, which holds a capital province's units at home, also holds the units in a
  rival's off-world base province. A scorer change to land behaviour, admitted for the base province
  only; nothing else about where a rival's land units go is widened.

  **Every AI nation builds its own economy — granted (Ben, 2026-10-23; `../politics/NATIONS.md`
  § What a nation owns).** A new actor grain, and the largest widening in this register: the
  corporations and companies are retired, and **every non-player nation, major and minor alike**,
  builds, runs and trades the whole of its own industry through one scored-utility build layer, paid
  from its treasury. Every grant above whose subject was a rival or background corporation's
  decision — what to build, which recipe, where to sell, hiring, the Marketplace, logistics sources
  and depot chains — **carries over to the nation unchanged in its terms**, and its corporation reading
  is retired. The nation is one actor: its budget scorer and its build scorer are two faculties of it,
  each over its own verbs.

  **What it admits.** The verbs a corporation's scorer issued, now issued by and for a nation, over
  its own buildings and its own treasury, **only on its own ground** (`../GLOSSARY.md` § Own ground;
  this subsumes the NR-1060 narrowing above).

  **What it does NOT admit.** No build, recipe, sale or any other decision for the **player's**
  nation, whose economy grows only by the player's builds; no placement on another nation's ground
  or on ground no nation owns; no verb that exists only because the actor is now a nation; no read of
  another nation's private state beyond what any nation may observe. Pure, seeded, deterministic,
  replayable, legal verbs only, never a planner.
  **Narrowed in the settle (Ben, 2026-10-29; `../generation/NATION_GENERATION.md` § Pass 7, "The
  settle builds only from surplus").** In the pre-game settle a nation's scorer builds only from what
  its treasury holds above the chest it entered the settle with, so building never spends that
  chest. Raising the staffing of a plant it already has is running, not building, and is paid from
  the whole treasury.

  **Fronts move the player's assigned units — granted (Ben, 2026-10-26; `../military/MILITARY.md`
  § Fronts).** A new subject on the player's own nation: units **the player assigns** to a front are
  spread along its border tiles, refill gaps, fall back on retreat, and under a **push** order advance
  onto the weakest adjacent enemy tile — every move a legal `march_unit`. **Not admitted:** any
  unit the player did not assign, save one it ordered to defend a province (the defend-province
  grant below); choosing a front, an order, a war or a target for the player's
  nation; a campaign planned beyond the next move. Pure, seeded, deterministic, replayable, legal
  verbs only, never a planner.

  **Rival nations use fronts — granted (Ben, 2026-10-27, resolving NR-1083; `../military/MILITARY.md`
  § Fronts).** A rival nation's scorer may assign its OWN units to its own fronts and choose each
  front's order — hold, or push toward a neighbour it is hostile to — over the same legal verbs the
  player's front card issues; its assigned units then move as the player's do, every move a legal
  `march_unit`. **Not admitted:** any unit or front of another nation, the player's included;
  declaring the hostility a push needs (that stays the stance scorer's, BL-450); a campaign planned
  beyond the next order. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **The order comes in waves (Ben, 2026-11-27).** Inside this grant's hold-or-push choice, a rival
  starts a push only when the front's line is rested — its strength-weighted readiness at least
  **750‰** of what it can recover to (each unit's morale, under its stock's cap) — and keeps a
  push it holds until the line's mean readiness falls under **400‰**; then it holds and refills.
  It reads only its own units and the order it already stored, so it is one more term of the
  same choice, not a plan.
  **Narrowed to live play (Ben, 2026-10-29; `../military/MILITARY.md` § Nation garrisons, "No unit
  is assigned to a front by default").** Neither generation nor the settle assigns any nation's units
  to a front; a rival's scorer assigns its own only after the handoff.
  **Rival nations fly air wings — granted (Ben, 2026-10-28; `../military/MILITARY.md` § Air).** A new
  subject: a rival nation's scorer may build airbases on its own ground, hire wings at them, and
  assign each of its OWN wings a mission over provinces in the wing's range — air superiority,
  tactical or strategic bombing, or recon — chosen by scored utility over the same legal verbs the
  player's right-click issues. Bombing missions target only a nation the rival is already hostile
  to. **Not admitted:** any wing, airbase or mission of another nation, the player's included;
  declaring the hostility a bombing mission needs (that stays the stance scorer's, BL-450); a
  campaign of missions planned beyond the next assignment. Pure, seeded, deterministic, replayable,
  legal verbs only, never a planner.
  **Rival nations sail fleets — granted (Ben, 2026-11-05; `../military/MILITARY.md` § Sea).** A new
  subject: a rival nation's scorer may hire ships at its own ports, design them as the player's designer
  does, assign each of its OWN ships a patrol, escort, raid or blockade mission over sea provinces in
  range, embark its OWN land units, and land them, by scored utility over the same legal verbs the player
  presses. Raids, blockades and opposed landings target only a nation the rival is already hostile to. A
  raid is scored on the prize taken and on the loss to the hostile owner, so a submarine's sunk cargo scores
  above zero. **Not admitted:** any ship, port or unit of another nation, the player's included; declaring
  the hostility a mission needs; reading a ship the rival has not detected; an invasion planned beyond the
  next verb. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **Read and bounded (Ben, 2026-11-08, four calls).** (1) The research scorer may read a nation's
  OWN ports and ships: ship kit is worth nothing to a nation with no standing port of its own, and
  is weighted by its own ships as land kit is by its own units. (2) A rival designs: the design
  door admits any nation for its own designs, not the seat's alone. (3) "Detected" means the
  nation's own **sightings** (`../military/MILITARY.md` § Sea), a saved per-nation record; the
  scorer reads no other ship of another nation. (4) A rival assigns only while mobilised (hiring is
  force sizing's, below); it lands only on a hostile coast whose water it holds. A raid zone is scored on the
  hostile cargo whose sea legs cross it — the prize and the owner's loss, so a submarine, which
  sinks what it takes, scores half a surface raider's and never zero.
  **The landing force and the goods (Ben, 2026-11-08, two calls).** (5) A transport with a target
  and room aboard raises its own landing force: it counts its own units already marching to its home
  port and its own musters under way, marches idle own units there, and past those hires ONE land
  unit an evaluation at its own military base — a row that may stand on the target, of the highest
  power, with twice the price and the goods' price bound in its treasury. It sails once full, or
  once nothing more is on its way. The sea pass runs before defence and the fronts, so a unit it
  marches is not idle when they look. (6) The scorer checks goods: a ship or land hire is scored only
  when the seam's own goods reading says the shelves hold its hull or row goods with its live
  design's kit. The economy is unchanged; a nation that cannot buy them hires nothing.
  **Rival nations hold larger forces — granted (Ben, 2026-11-18; `../military/MILITARY.md` § Force
  sizing).** *"Grant the AI to build more military units, increasing the army size and draw of
  equipment."* The sizing grant's base share and ceiling rise by half. Nothing it may read or do
  widens; it hires more under the same reading. The ceiling also caps a minor's generated garrison,
  so generated worlds move with it. Pure, seeded, deterministic, replayable, legal verbs only, never
  a planner.
  **Rival nations size their forces to income and threat — granted (Ben, 2026-11-08;
  `../military/MILITARY.md` § Force sizing).** A new subject, a relation rather than an action: the
  soft caps of three (land, wings, ships) are replaced by a target share of the nation's own income.
  A rival nation's scorer may hire land units, wings and ships in peace as in war up to that target,
  and **may read one number about another nation: the force value of each neighbour** (a nation that
  borders it or is hostile to it), through fog, with no position, type or count. **Not admitted:** any
  other read of another nation's force; disbanding to meet the target; sizing the player's nation;
  a plan beyond the next hire. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **A rival's declaration reads its own front's supply (Ben, 2026-11-14; `../politics/RELATIONS.md`
  § Who declares, "A rival declares war only on a supplied front").** A new reading for the stance
  grant's declaration: its OWN network's cover at each of its own units' tiles (the reading the march
  grant already admits), and how many of those supplied units stand on its own front tiles. **Not
  admitted:** the target's cover or network.
  **A rival may stage a supplied front — granted (Ben, 2026-11-15; `../politics/RELATIONS.md` § Who
  declares, "Staging").** Raised on the measurement: with the supplied-front rule, declarations fell from
  140 to 12 in ten years over sixteen worlds, because a rival at peace posted no supplied units on any
  front. His answer: *"Grant pre-war staging: muster supplied units, then declare."* A widening of the
  2026-10-27 fronts grant and the 2026-11-05 defence grant: toward a neighbour it holds the declaration's
  own motive against, at peace and with no truce, a rival may take its OWN idle capital defenders off
  their post (keeping half) and assign them to its OWN front toward that neighbour, until its units there
  reach one and a half times the fed units the declaration's cover test needs. The march's supply test
  is unchanged, so a staged unit stands only on fed ground; a front its network does not feed is never
  staged. It reads only what the declaration already reads. **Not admitted:** declaring (the war pass
  decides, on its own tests); building toward a front to supply it; staging against a neighbour with no
  motive; any plan past the next order. Pure, seeded, deterministic, replayable, legal verbs only, never
  a planner.
  **A rival's surplus may answer a glut — granted (Ben, 2026-11-15; `../politics/NATIONS.md` § 3).**
  His answer to *where a rich rival's surplus goes when its mines are refused for want of a buyer*:
  *"Processors that eat the glut; export to other markets."* A rival nation may build a second processor
  on a tile already standing one of its own, for a method whose input its own market holds in glut; and
  the standing Marketplace and manual-trade grants, carried to the nation on 2026-10-23, now run for it.
  Each of a turn's builds is asked of the world the turn's earlier builds left. **Not admitted:** reading
  another nation's trades, points or plans. Pure, seeded, deterministic, replayable, legal verbs only,
  never a planner.
  **Rivals decide monthly (Ben, 2026-11-14):** *"AI decisions take place over months rather than
  years."* Every pass the evaluation runs is on the monthly turn, national policy included (budget,
  reserve, tax, tariffs, law); an embargo's enactment or repeal is quarterly; a declaration is checked
  daily. Nothing in what may be done widens: the clock is not a grant.
  **A rich nation builds without limit (Ben, 2026-11-14; `../politics/NATIONS.md` § 3).** A rival
  nation takes every build its money admits each turn, best first; the per-evaluation build budget
  binds a corporation only.
  **A rival's force target may read its own treasury surplus — granted (Ben, 2026-11-14;
  `../military/MILITARY.md` § Force sizing, `../politics/NATIONS.md` § 3).** A widening of the
  2026-11-08 sizing grant, raised because it adds a reading: the target, set as a share of income,
  may also rise with the nation's OWN treasury above what its budget lines and running bills draw,
  so a rich nation spends its surplus on force as well as on buildings. **Not admitted:** reading
  another nation's treasury; sizing the player's nation; disbanding; a plan beyond the next hire.
  Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **A rival may start a new industry — granted (Ben, 2026-11-16; `../politics/NATIONS.md` § 3).**
  His words: *"We should encourage the AI to attempt to startup new industries even when they are not
  the most profitable."* A rival nation may build a plant for a product its own ground makes nowhere -
  a STARTUP - though it is not its best build, and though no spare input for it exists yet: for that
  plant the input-supply clause and the supply-that-arrives test are waived (Ben, 2026-11-16, "waive
  supply and arrival"). Standing, it posts its want like any plant, and that public want is the buyer
  the level beneath reads. Every other test holds: its output has a buyer, it stands on the nation's
  own ground, its materials are obtainable, the solvency gate admits its cost. **Not admitted:** a chain
  chosen in one turn; building for another nation; reading another nation's plans. Pure, seeded,
  deterministic, replayable, legal verbs only, never a planner.
  **Rival nations fire missiles — granted (Ben, 2026-11-10; `../military/MILITARY.md` § Missiles).**
  A new subject: a rival nation's scorer may buy missiles and interceptors onto its OWN shelves, fire
  a missile from one of its OWN launchers at a province or building of a nation it is already hostile
  to, and stock interceptors at its OWN air defence, by scored utility over the same legal verbs the
  player presses. A tactical nuclear warhead is a munition like any other, and the scorer weighs its
  Alarm cost (`../politics/RELATIONS.md` § 6) as the player meets it. **Not admitted:** a strategic
  nuclear launch, which no verb fires; any launcher or stock of another nation, the player's included;
  declaring the hostility a strike needs; aiming at a target the nation has not sighted; a strike
  planned beyond the next verb. Pure, seeded, deterministic, replayable, legal verbs only, never a
  planner.
  **Rival nations wage war whole — granted (Ben, 2026-10-30, resolving NR-1100;
  `../politics/RELATIONS.md` § 7).** The stance grant (BL-450) already covers a rival declaring
  war, and Ben confirmed it does, goals included. The rest of a war is a new subject — territory,
  not stance — and is granted on the same terms. A rival nation's scorer may answer a declaration
  against it (naming goals), offer, accept or refuse peace, and impose terms at a score of 100, so a
  peace it scores may cede its own ground or take another's, over the same legal verbs the player's
  Diplomacy ledger issues. **Not admitted:** a war, offer or peace that is not its own; acting for
  the player's nation, whose wars only the player answers and ends; a war planned beyond the next
  verb. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **Read and bounded (Ben, 2026-11-03, NR-1119 and NR-1120).** "Whose wars only the player answers
  and ends" means a rival never answers, offers or accepts **for** the player's nation; it does not
  make the player immune, and a rival at a score of 100 may **impose** on the player's nation as on
  any. Under spectate nobody holds the seat, so the war pass scores the player's nation like any
  rival (BL-409's rule) — a new subject, granted on the standing terms. A rival whose offer was
  refused may not offer again in that war for four ticks, the cooldown the world's own
  `offer_peace` enforces for every offerer (`../politics/RELATIONS.md` § 7). Every declaration and
  peace writes the history log, one entry per party (§ 8a). **Not admitted:** any verb for the
  player's nation in a seated session. Pure, seeded, deterministic, replayable, legal verbs only,
  never a planner.
  **Rival nations embargo — granted (Ben, 2026-11-03, resolving NR-1117; `../politics/RELATIONS.md`
  § 3).** A new subject — a relation a nation authors toward another, not an action on its own
  ground — so it was raised, not read into the war or stance grants. A rival nation's scorer may
  **enact or repeal its own embargo** against a nation through `set_embargo`, the legal verb the
  player's Diplomacy ledger issues, scored over **its own sentiment** toward that nation (Access and
  Trust below neutral), **its own Alarm** toward it, and the **trade exposure** an embargo would cut
  (cargo landing between the pair). Enactment needs the summed score past a bar and repeal waits
  until it falls under a lower one, so no single value enacts and a pair at the bar does not flip.
  At most one enactment or repeal an evaluation, in live play only. The target may be any nation,
  the player's included (the NR-1026 grant above); under spectate the seat's nation is scored like
  any rival (BL-409's rule). **Not admitted:** an embargo authored for another nation, the player's
  included in a seated session; any embargo in the settle; reading another nation's private state;
  an embargo planned beyond the next verb, or coordinated between nations. Pure, seeded,
  deterministic, replayable, legal verbs only, never a planner.
  **Rival nations build bunkers on their own ground — granted (Ben, 2026-10-31;
  `../military/MILITARY.md` § Fortifications).** A new subject, fortification rather than force,
  granted on the standing terms. A rival nation's scorer may build a bunker on a tile of its own
  ground, choosing the tile by scored utility over what it can see (its fronts, its own units, the
  build price), through the same legal build verb the player uses. **The tiles it may weigh
  (Ben, 2026-11-03, NR-1124):** its front toward a hostile neighbour where its own units stand,
  and a post on a hostile border — a tile of its own ground, in one of its provinces touching
  such a front, where its own units stand. Both are its own ground; the second widens what it
  weighs, not where it may build. **Not admitted:** building on
  another nation's ground, the player's included, or for the player; repairing or degrading another
  nation's bunker; a fortification line planned beyond the next build. Pure, seeded, deterministic,
  replayable, legal verbs only, never a planner.
  **Defend province moves units — granted (Ben, 2026-11-05; `../military/MILITARY.md` § Defend
  province).** A new subject, raised and given in the sprint 63 form. A unit under a defend-province
  order reacts inside that province: it marches to a hostile stack there and otherwise returns to its
  post, every move a legal `march_unit`. This covers **the player's units under the order the player
  gave, or the start order on its capital province**, and **rival nations' units**, whose scorer may
  also issue and clear the order for its own units. **Not admitted:** pursuit out of the province;
  ordering another nation's units, the player's included; choosing a province, war or target for the
  player's nation; a defence planned beyond the next move. Pure, seeded, deterministic, replayable,
  legal verbs only, never a planner.
  **A rival's march may weigh supply — granted (Ben, 2026-11-07; BL-1540, rival march supply;
  `../military/MILITARY.md` § Fronts, "A rival's fronts").** Raised on the measurement: rival marches
  starved 9-16% of their opening armies in 8 quarters. His answer: *"Grant it, scorer weighs supply."* A
  new reading, on the standing terms. **A rival scores its fronts on its monthly turn (Ben, 2026-11-14; every quarter from
  2026-11-09, when the rest kept a yearly clock).** A rival nation's scorer, weighing a march of its OWN units, may
  read its OWN network's **cover** at the destination (never the route, and not the pool), what that
  cover does to the unit's stock and men, and the days of the straight march. The price is how fast the
  ground would kill it, so every cover below break-even costs something; the brake is the hunger itself,
  with no handicap and no fixed cap on marches. A push is scored unit by unit at the tile that unit
  would march onto: strength x (what the ground is worth - its price). Plain ground is worth half a
  unit's men. A war goal, and the ground within 8 steps of it, is worth all of them, so a cover-0 price
  scores nothing against it and the war marches. The 8 steps are straight hex distance, ignoring water and
  walls, a cheap radial read and not a route. Past them the ground is plain. On that
  read it may also take its own unit off its own front (`assign_front` with a null tile) and march an idle
  unit from priced ground to its own nearest fed ground, the next order only; both are verbs it already
  holds. Asked about that fall back the same day, his answer: *"Yes, allow fall back."* **Fall back is a
  rule on the price, not a score:** a unit on priced ground that no front takes goes, nothing weighed
  against it. It holds for a nation with no front at all, and it never shares a tile: a tile with another
  nation's stack on it is not fed ground. It takes the capital province last, with its own asks, because a unit arriving there is
  posted home (the "Defend province moves units" grant) and is not taken for a later front. A rival still marches to war: a front at odds with it, hostile either
  way, stays a reason to go hungry. **So does a prize it holds:** a front keeps its reason while either
  side occupies ground of the other on that body, and hunger on a held prize is the prize's cost, until
  peace. A goal a third party holds, or that a merge removed, is not taken. **Two vetoes remain, and they
  are named here.** A front with no reason (at peace, or this nation holding every goal of its war with
  that neighbour and nothing occupied either way) refuses a unit on its own slot or on the sum: its slot is
  priced, or it respaces the others onto priced ground, and there is nothing to set against the hunger. The
  same test takes a unit already on that front off it, at its slot or, with no slot, where it stands. The
  3:2 stays a test, read on the men who arrive, at the cover of the tile they would take; the pool is not
  read here either. A unit that
  cannot stand fed, its own tile priced and no fed ground a march would take within reach, gets no veto
  from this grant and no free pass: it pays only what an order adds over where it stands. A unit a push
  would leave on the neighbour's ground, with no war to take it, is priced where it stands. **Under
  spectate** the seat's nation is scored like any rival, by § 10i's general lift, and this grant then acts
  on it as on any rival; never
  on a seated player's nation. **Not admitted:** any march, front or unit of a seated player's nation; a
  new verb; bending a front's slots to supply (§ Nation garrisons' ruling stands, and a rival meets it
  as a commander, by where it sends units); reading another nation's cover; a march planned beyond the
  next order. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **Rival nations join wars — granted (Ben, 2026-11-19; BL-1706, wars draw in allies;
  `../politics/RELATIONS.md` § Joining a war).** A new subject: a war that is not the rival's own,
  which the 2026-10-30 war grant excluded. Raised in the playtest-lane form and granted on the standing
  terms. A rival nation's scorer may **ask to join** an open war on a side, naming goals, where it holds
  a declaration's own motive against a member of the other side or is the defender's friend, reading
  only what a declaration reads (its own sentiment, its own front's supply, the price). Where it would
  have declared on a nation already at war, it asks to join instead. **As a side's leader** it may
  accept or refuse a nation asking to join its side, and as a joiner it may make a separate peace with
  the other side's leader, both over the same legal verbs the player's Diplomacy ledger issues. Ben
  chose that a leader must accept a joiner; a rival leader's accept-or-refuse is recorded here as part
  of this grant, not read into it. **Not admitted:** asking, accepting or refusing for the player's
  nation in a seated session; joining both sides; a war planned beyond the next verb. Pure, seeded,
  deterministic, replayable, legal verbs only, never a planner.
  **Rival nations promote their centres — granted (Ben, 2026-11-25; BL-1776, centre promotion is a
  build; `../economy/POPULATION.md` § Promotion is a build).** A new subject: a centre rose a tier
  on its own before, and once promotion became a build no rival could raise one. Raised in the
  promotion form and granted on the standing terms: *"rivals score promotion like a building."* A
  rival nation's scorer may build a **Centre Works** on its own ground through the build verb the
  player uses, paid from its treasury: on a centre of its own whose tile the door admits (the next
  tier's headcount reached), the most heads per credit first; else, to found an Outpost, in the
  province whose centre has the most heads to spare, on the admitted tile of its own ground with
  the best habitability. One promotion in flight at a time, at most one build an evaluation, and
  only with twice the capex uncommitted in its treasury. **Not admitted:** promoting the player's
  nation's centres, spectated or seated; another nation's centre; a sequence of promotions planned
  ahead. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **Rival roads claim neutral ground — granted (Ben, 2026-12-03; NR-1301; BL-1816, neutral road
  claim; `../economy/LOGISTICS.md` § roads onto neutral ground).** A new subject: a claim of ground,
  not an action on ground already held. Raised in the round-three review (*"should rival roads
  claim neutral ground too?"*) and granted: *"Grant it."* A rival nation's road, laid through the
  road verb the player uses for the reasons its road scorer already scores, may land on a neutral
  tile and claims it under the same per-tile rule. **Not admitted:** a crossing laid for the claim
  alone; a claim of the player's or another nation's ground; a walk of claims planned ahead. Pure,
  seeded, deterministic, replayable, legal verbs only, never a planner.
  **Rival nations close their markets — granted (Ben, 2026-12-06; NR-1323 (3); BL-1841, markets
  found and close; `../economy/MARKETS.md` § How many markets).** A new subject: removing a market
  centre, where a rival could found one but never close one. Raised with the distributed-economy
  calls and granted: *"Grant it."* A rival nation's scorer may close a market centre of its own
  through the verb the player uses, on the same terms the player meets (stock lost, trades
  cancelled, the catchment re-joined to the nearest markets). **Not admitted:** closing the
  player's or another nation's market; a major's capital market, which is never closed; a
  sequence of closings planned ahead. Pure, seeded, deterministic, replayable, legal verbs only,
  never a planner.
  **Rival nations mechanise their extraction and level their buildings — granted (Ben, 2026-12-11;
  NR-1373, option A; BL-1867, extraction methods; BL-1858, building levels;
  `../economy/PRODUCTION.md` § Extraction methods, § Building levels).** Two new subjects: a method
  step on an extraction stack, where `dial_recipe` stepped only processing stacks, and a building
  level, a verb no rival had. Raised with the two designs and granted: *"Grant both, option A."* A
  rival nation's `dial_recipe` may propose a legal method step on its own extraction stacks, priced
  as it prices a processing step. Its scorer may queue one level on a building of its own, through
  the verb the player's card press uses, where the level's priced gain beats a new building's, within
  its research cap and paid from its treasury. **Not admitted:** stepping or levelling the player's
  nation's buildings, spectated or seated; another nation's buildings; a sequence of levels planned
  ahead. Pure, seeded, deterministic, replayable, legal verbs only, never a planner. The extraction
  step became free and reversible for the player afterwards (Ben, 2026-12-16), and a rival takes it
  free too.
  **Widened: a rival may step a mine back to Hand — granted (Ben, 2026-12-17; NR-1434).** A new
  action: the grant above was given when no way back existed. Raised and granted: *"Yes, with a
  margin."* The step back is judged on the month just run: what the method's inputs cost against what
  its extra ore sold for, hauls included. A step either way must beat `theta` of the stack's own net,
  and the whole stack then rests for the cooldown, so it does not flip month by month. **Not admitted:** the
  step back down a works' upgrade, which no nation has; everything the grant above refuses.
  **Rivals build upgrades with the trade-in; method steps retired — granted (Ben, 2026-12-17;
  NR-1435; BL-1931, building tiers; `../economy/PRODUCTION.md` § Upgrades are buildings).** A new
  action: a build that trades in a building of the rival's own, where every build before it only
  added one. Raised with the design (*"Upgrades generally should require building a new (more
  expensive) building, which is discounted if the previous level is present on the tile"*) and
  granted with it: rivals get the same rule and the same discount. A rival nation's scorer may build
  an upgrade — a works' deeper method, or a deeper extraction method — over its own building of the
  tier below, through the build verb the player uses, at the price the player pays. It is proposed
  by the building it would trade in, scored on the net it adds against the bill left to pay, past
  the scorer's margin gate, and asked the glut, materials, supply and power questions any build
  asks. **Retired with it:** `dial_recipe`'s method steps on works and on extraction stacks (the
  2026-12-11 extraction step above, and NR-1434's step back to Hand), and the reflex rescue's
  variant switch: no building changes its method. **Not admitted:** an upgrade on the player's
  nation's buildings, seated or spectated; another nation's buildings; a chain of tiers planned
  ahead. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
  **A dropped human's nation is run by the rival layer — granted (Ben, 2026-12-11;
  `../multiplayer/MULTIPLAYER_PRINCIPLES.md` § A dropped seat).** A new subject: a nation a human
  holds, where every grant before it acted only on nations no human held. Raised with the
  multiplayer proposals and granted: *"Scored AI takes over (new AI grant)."* While a human's
  connection to a multiplayer session is lost, that human's nation runs under the same
  scored-utility layer and budget scorer as a rival major, through the same verbs, under every
  rival grant above and no other. The takeover begins and ends on a tick the host stamps into the
  command stream, so every client flips on the same tick. When the human rejoins, the human holds
  the nation again from the next stamped tick, and nothing the layer queued is carried as a plan.
  The research the layer queued is dropped on rejoin; the queue the human left at the drop stays,
  in order (Ben, 2026-12-14: "Clear research too").
  **Widened (Ben, 2026-12-14, NR-1410):** a human who leaves for good, and a human dropped by the
  host after repeated desyncs, hand their nation to the layer on the same terms as a lost
  connection: a stamped tick, the same scorers, the same verbs. A leaver who comes back rejoins as
  a dropped human does.
  **Not admitted:** acting on a nation whose human is connected; a single-player session, where
  there is no drop; a sequence of actions planned ahead. Pure, seeded, deterministic, replayable, legal verbs only,
  never a planner.
  **Rival nations set their SHQ intake — granted (Ben, 2026-12-18; BL-1868 (MILITARY_STANDING_WANTS);
  `../economy/MARKETS.md` § The one held stock).** A new subject: a held stock, where every grant
  before it spent at the posted price and held nothing. Raised in the SHQ design form and granted:
  *"rivals set their own SHQ intake, same verbs, never a planner."* A rival nation's scorer may set
  the target and price cap of each military good at its own SHQ, through the verb the player's
  Goods tab uses, priced from its own units' draw and its own treasury. **Not admitted:** setting
  the player's or another nation's intake; a
  stockpiling schedule planned ahead of a war. Pure, seeded, deterministic, replayable, legal verbs
  only, never a planner.
  **Rival nations call up conscripts — granted (Ben, 2026-12-29; `../military/MILITARY.md` § Conscripts).**
  A new action: a unit raised from the people at once, where every hire before it spent recruits and
  credits at a base. Raised with the design and granted: *"Yes, let rivals."* A rival nation's war pass
  may call up conscripts through the verb the player's press uses, only while it is at war, only when
  its force is worth no more than its enemies' together, and only as many as its SHQ could feed
  (`shq_feeds`, NR-1450). **Not admitted:** calling them up for the player's nation; a stock laid in
  for them ahead of a war (the SHQ grant above refuses it). Pure, seeded, deterministic, replayable,
  legal verbs only, never a planner.
  **Its conscripts go to the fronts of its war (Ben, 2026-12-31).** Ben: *"The AI seems to station its
  conscripts evenly across borders, even when it's only fighting one other nation."* Inside the fronts
  grant (2026-10-27): the same assign verb on its own units and fronts, with fewer fronts to choose from.
  The regular army's posting is unchanged.
  **A rival hires only men it can feed — ruled (Ben, 2026-12-21, NR-1450; BL-1955 (FEED_BEFORE_HIRE)).**
  Not a widening: a narrowing of the hiring grant. A rival nation's force scorer may raise or refill
  men only while its SHQ could feed them at the posted price and its treasury (`shq_feeds`), so an
  army trimmed to what it can feed is not hired straight back. Pure, seeded, deterministic,
  replayable, legal verbs only, never a planner.
  **A rival weighs a war on strength with technology in it — granted (Ben, 2026-12-29; NR-1463).** A
  widening of what the war scorer reads: both sides' strength on a shared front now carries what each
  nation's technology adds. Asked whether rivals should count it, he ruled strength public:
  *"Military strength should be publicly visible alongside number of units in the nation ledger - this
  should be an estimate of the strength of forces, so it includes technology."* The scorer reads the
  strength the ledger shows (`public_unit_strength`). **Not admitted:** reading which technologies a
  nation holds or is researching; a front's push inside a war, which still reads strength without
  technology. Pure, seeded, deterministic, replayable, legal verbs only, never a planner.
