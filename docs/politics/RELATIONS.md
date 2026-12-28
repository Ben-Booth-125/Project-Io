# Project Io — Relations

> **Settles:** which quantity answers which question — how A *feels* about B (sentiment, derived) ·
> what A has *declared* toward B (stance) · how an actor is rated at large (reputation) · who is
> refused trade outright (embargo) · how threatened A feels by B (Alarm) · what a surface reads back
> as standing · which of these may
> become hostility and which may never do so on its own · what
> each one gates · what a war is: its declaration, price, goals, score, exhaustion, and the
> peace that ends it and may cede ground.
> **Not here:** what hostility permits militarily — interdiction, engagement, the march queue
> (MILITARY) · what a nation holds and may enact (NATIONS) · how a rival *scores* a stance
> (AI_OPPONENT).
> **Confused with:** politics/NATIONS.md, military/MILITARY.md, ai/AI_OPPONENT.md.

**How actors in Io feel about, rate, and gate each other.** This document owns the whole relational
layer, and its first job is to say **which quantity answers which question** — because the code
carries several, and three of them share overlapping names.

Companion to [`NATIONS.md`](NATIONS.md). **Every actor in this layer is a nation** (Ben, 2026-10-23):
the corporations are retired, and with them every corporation grain — corp↔corp stance, corp
sentiment, and a nation's read of a corporation. Nation↔nation stays, and is the whole layer.

---

## The quantities, and the one that is not what its name suggests

This table is the reason the document exists. Read it before touching any of them.

| Quantity | Question it answers | Shape | Origin | Gates |
|---|---|---|---|---|
| **Stance** | *How does A feel about B?* | hostile (directed) / friend (symmetric) | **declared** | interdiction, battle, march; passage and immunity |
| **Sentiment** | *What has B's conduct earned with A?* | three floats (Access, Trust, Alarm) per (observer nation, subject nation) | **derived** | informs a declaration; never makes one |
| **Alarm** | *How threatened does A feel by B?* | **a third sentiment dimension**, per (observer nation, subject nation) | **derived** | informs a rival's embargo, coalition and war scoring; never makes one (§ 6) |
| **Reputation** | *Will B do business with A again?* | **a VIEW of sentiment's Trust**, not a store | **earned** | nothing — its procurement-quote consumer retired (§ 2) |
| **Embargo** | *Is A forbidden to trade in B's terms?* | a set of (author nation, embargoed nation) pairs | **authored** | B's goods entering A's markets (§ 3) |
| **Standing** | *How strong is A?* | five bands on three axes | **derived** | nothing — it is a readout |
| **War** | *Why are A and B fighting, and how does it end?* | a record per (declarer, defender): goals, score, exhaustion | **declared**, then **derived** | peace terms; cession (§ 7) |

**Settled 2026-08-22 (Ben, ruling on NR-520): sentiment is the substrate.** The model is **two
layers, not four quantities**, and the first two rows are the layers rather than siblings. See
§ The settled model directly below — read it before extending anything here. Reputation is listed
as its own row because it was the question procurement asked — but it is not a place anything
is stored, and there is no second table it can disagree with.

**Standing is the odd one and the naming is a known hazard.** It is not a relation at all: it is a
coarse public read of how powerful a nation is, with no second party anywhere in it. NR-304
records the collision being noticed when stance was named — *"called it 'stance', not 'standing' —
the latter is taken by the power read."*

The distinction that keeps them straight, after `stance.hpp`'s own header: **stance is how one
nation feels about another; standing is how strong it is.**

---

## The settled model — two layers

Ben's ruling on NR-520, 2026-08-22. Putting every quantity in one table made visible what none of
them showed individually: **three designs were converging on the same continuous derived quantity
and none knew about the other two** — CONCEPT.md's sentiment, the nation→corp Access/Trust read (retired, Ben 2026-10-23),
and procurement's reputation.

They converge deliberately:

    stance      DECLARED, discrete    — an act, always attributable to an ACTOR
    sentiment   DERIVED,  continuous  — a reading, attributable to CONDUCT

**Sentiment** is one directed, continuous, derived value from an **observer** nation to a
**subject** nation (Ben, 2026-10-23; the corporation grain retired). Directed, because every use
needs it — a grudge is asymmetric by nature; symmetry, where a consumer wants it, is a read that asks twice. Continuous, and if it is ever
presented in bands that is a *presentation* choice, never the storage.

**Stance sits on top as the declared layer**, unchanged by the substrate beneath it.

### The invariant: sentiment must never become hostility on its own

Ben ruled on 2026-08-17 that hostility is **a declared state an actor opts into** — a nation, since
2026-10-23 — and that a rival
*"may score and declare it, never acquire it ambiently."* That ruling stands, and the substrate must
not quietly overturn it.

So **sentiment informs a declaration; it never makes one.** A scorer may read sentiment and choose
to `declare_hostile`. **No threshold anywhere may flip a stance table by itself.** This is enforced
structurally: `sentiment.cpp` is never handed a `world&` — it operates on a `sentiment_table` and
nothing else, so it has no reach to `corp_hostile_pairs`, `corp_friend_pairs` or
`corp_friend_offers`. The signature is the claim. `sentiment_harness` R1 asserts it anyway, since a
structural argument nobody checks is one refactor from being false.

The one direction that *is* legal is the reverse: an observed declaration is an input to sentiment
(`sentiment_factor_kind::hostility_declared`). Declarations move sentiment; sentiment never moves
declarations.

### What one substrate dissolves

| Separate design | Becomes |
|---|---|
| procurement reputation, its own serialised map | a **view** of sentiment at buyer→supplier grain — retired with the named supplier (Ben, 2026-10-23) |
| nation→corp Access / Trust, a per-nation table | retired with the corporations (Ben, 2026-10-23) |
| Era −1 grudges, with nowhere to live | **seeded** nation→nation sentiment |
| CONCEPT.md's sentiment | **the layer itself** |

**The reputation deadlock (BL-391) stops existing rather than getting fixed.** A reputation floor
with only two writers — contract completion and cancellation — is unrecoverable, because the
recovery path runs: raise reputation → complete a contract → accept a quote → obtain a quote → *be
above the floor.* A cycle with no entry. A continuous quantity that **decays toward neutral has no
permanent floor by construction** — a burned relationship heals, and "wait" becomes a legitimate
strategic move. The fix is a property of the substrate, not a patch on procurement.

*Owned by BL-545 (sentiment substrate) and BL-546 (reputation migration). BL-541 (directional
tariffs) and BL-391 (reputation floor deadlock) are shaped onto it; BL-540 (nation→corp stance) is
retired (Ben, 2026-10-23).*

---

## The substrate — `src/world/sentiment.{hpp,cpp}`

`world::sentiment` is a `sentiment_table`: a `std::map` keyed on the ordered pair (observer,
subject), holding three floats per row. Four properties, all load-bearing:

1. **Directed.** A→B is not B→A.
2. **Three dimensions — Access, Trust and Alarm — at every grain** (Ben, NR-522: not one, not
   per-grain; Alarm added 2026-10-26, § 6). *A substrate whose shape varies by grain is not a
   substrate.* They move independently and decay independently. A further dimension must gate
   something before it is added.
3. **Derived from conduct, folded through authored factors.** A row is written only by
   `world::note_conduct(params, observer, subject, factor)`: one occurrence of one
   `sentiment_factor_kind`, multiplied by that factor's authored weight on each dimension. The
   factor is the unit of authorship — **a new way to affect sentiment is a table row, never a code
   branch**, because anything else makes Ben's *"tonnes of realistic ways to affect sentiment"*
   (2026-08-22) unaffordable.
4. **Decays toward neutral, and neutral is erased.** Each tick a dimension sheds an authored
   fraction of its remaining distance to zero; a row that reaches neutral (within an epsilon that
   makes neutral *reachable*) is removed, so a fully-forgotten pair is indistinguishable from one
   that never dealt.

### The factors

`sentiment_factor_kind`, append-only — it is the array bound the fold indexes with. A factor whose
conduct retired with the corporations keeps its enumerator and moves nothing (Ben, 2026-10-23):

| Factor | Conduct |
|---|---|
| `contract_completed` | a procurement contract delivered as promised — **retired** with the named-supplier contract (Ben, 2026-10-23) |
| `contract_cancelled` | a procurement contract cancelled by the counterparty — **retired** with it |
| `trade_conducted` | goods actually moved between the pair — commerce as its own slow warming |
| `equity_taken` | **retired** (Ben, 2026-10-23): it was the political cost of a **buyout** of a firm the observer wanted, and the buyout retired with the firms |
| `hostility_declared` | the subject declared hostility toward the observer |
| `friendship_accepted` | a friendship offer from the subject was accepted — both parties observe it, each in their own row |
| `levy_charged` | **retired** (Ben, 2026-10-23): it read the extraction levy at the corp→nation grain, and both retired |
| `embargo_imposed` | the subject refused to deal with the observer at all |
| `lobbied_against` | **retired** (Ben, 2026-10-23) with the lobbying channel |
| `force_used` | force was used against the observer's interest — the sharpest input, and still only an input |
| `historical_grudge` | an Era −1 grudge, seeded once at world setup — see § Where a grudge lands |
| `war_declared` | the subject declared war on a third nation — the world watching a declaration (§ 7) |
| `peace_concluded` | a war between the pair ended in peace, on any terms |
| `province_ceded` | the observer ceded provinces to the subject at a peace |

### Who emits each factor (Ben, 2026-10-30)

**Every live factor has an emitter, and each emitter is one call site.** With the opening grudge as
the only writer, its Trust would fade within about fourteen campaign years and every pair would then
read neutral. A factor's direction on each dimension is fixed below; its size is an authored weight in
`economy.sentiment.factors`, and an occurrence with a natural size passes it as the magnitude.

| Factor | Emitted by | Observer → subject | Access | Trust | Alarm |
|---|---|---|---|---|---|
| `trade_conducted` | the trade flow, once a tick per pair with cargo landed; magnitude is the value landed | each party → the other | + | + | − |
| `hostility_declared` | `declare_war` | defender → declarer | − | − | + |
| `war_declared` | `declare_war` | every other nation → declarer; magnitude doubled for a nation bordering either party, and raised per goal past the first (§ 7) | | − | + |
| `friendship_accepted` | `accept_friendship` | each party → the other | + | + | − |
| `embargo_imposed` | enacting the embargo law | the embargoed → the author | − | − | |
| `force_used` | a battle between the pair; magnitude is the strength the observer lost | the side that lost strength → the other | | − | + |
| `peace_concluded` | a peace, any terms | each party → the other | | + | − |
| `province_ceded` | a peace that cedes; magnitude is the provinces ceded | loser → winner | − | − | + |
| `nuclear_used` | `fire_missile` with a tactical warhead; magnitude is the warheads fired, doubled for the struck nation (`../military/MILITARY.md` § Missiles) | every other nation → firer | | − | + |

**Alarm's capability factors** are § 6's, emitted the same way — one call site each, and every one
but severed trade emitted every tick from the subject's standing state:

| Factor | Emitted by | Observer → subject | Alarm | Magnitude |
|---|---|---|---|---|
| `technology_visible` | each tick, from the subject's held nodes' public tell (`alarm_tell`) | **every other nation** → the holder | + | the summed tell, in Alarm points |
| `facility_visible` | each tick, from the subject's built large single-site facilities | every other nation → the owner | + | how many it owns |
| `border_force` | each tick, from where the subject's men stand | the observer → the nation standing men on their shared front **or anywhere inside the observer's ground** | + | thousands of men |
| `trade_severed` | the fold, through a **persistence window**: a pair that landed cargo at two consecutive folds (established), then landed nothing at two consecutive folds, severs — once, and not again until the trade is re-established for two folds. A convoy that misses a tick severs nothing | the **receiver → the shipper** (the one left short observes the one that stopped) | + | 1 |
| `unrest_visible` | nothing: unrest has no store | — | + | authored zero |

A factor emitted every tick is authored as the Alarm it **settles at** per unit of magnitude
(`alarm_settles_at`); its per-tick weight is that level times `alarm_decay_per_tick`, since
decay-then-fold settles where the two balance. A retuned decay therefore keeps the authored level.
The subject's "Alarm toward you" nodes scale the level, and its "decays N% faster" nodes divide it.
A factor whose emitter retired, or has none yet, is authored at zero.

**The settle is not conduct.** Through the settle's ticks (the validation run that closes generation,
`../generation/GENERATION_STRATEGY.md`) no emitter gathers and nothing folds: nobody is seated and nothing done there
was chosen by a nation, so the opening world carries generation's grudges (§ Where a grudge lands)
and no other sentiment. Conduct starts at the handoff.

### Where a grudge lands

The Era −1 sim records a **directed, sparse, decaying grudge** between polities, raised by named
events that each carry a place and a date (`docs/lore/HISTORY.md`; the record's own rules live at
`history_sim_state::grudges`). It is a **record, never a decision input**: no Era −1 scorer reads
one, because a grudge inside an actor is an agent term rather than an in-world force.

It becomes consequential here instead. At world setup, once the political map exists, every
grudge is converted into **seeded nation→nation sentiment** — the row this doc's table above has
always named as its destination. Five rules settle what that means:

1. **Direction is preserved.** The **aggrieved** polity's successor nation is the **observer**;
   the resented polity's is the subject. A resents B is not B resents A, which is why both
   quantities are directed.
2. **The sign is negative, and Access takes the larger share.** A grudge is what one people will
   not *let* another do, more than what it will not believe — so the hit lands mostly on Access,
   with a smaller share on Trust. The two decay independently afterwards, so a later contract can
   mend Trust without reopening the border.
3. **The magnitude is a fraction of a full grudge**, `score / grudge_cap`, clamped. Monotone by
   construction: a bitterer history opens worse.
4. **A polity with no successor nation is dropped, never redirected.** The mapping is not 1:1 —
   realms below the size floor are absorbed — and attaching an orphaned quarrel to whoever now
   holds the ground would be id arithmetic standing in for a successor concept the generation
   layer deliberately does not have. A quarrel with no heir is over. Two polities that folded into
   one nation likewise seed nothing: a nation has no sentiment about itself.
5. **It seeds, it does not overwrite.** The write goes through the ordinary event fold, so it
   accumulates and everything computed later by conduct moves the same row from wherever
   generation left it.

**The seeded value is traceable to its cause.** Each seeded row carries the largest contributing
event — what was done, in which region, in which year — so the opening sentiment between two
nations can be read back to the war that produced it rather than presented as a bare number. That
is the condition on which an inherited grudge is admissible at all.

**A seeded grudge FADES, and that is correct (Ben, 2026-09-16, NR-829).** `historical_grudge` takes no exemption from the authored trust decay, so Trust's eighteen-tick half-life (§ The authored numbers) puts an opening grudge of −8.8 under −1 within about 56 ticks, fourteen campaign years. Ben ruled that shape correct rather than defective: **a starting condition should fade, because a history the player did not live through should not bind them forever.** The grudge is what the world hands the player on the first tick, not a standing fact they must play around for a campaign. It decays like any other sentiment because, once the campaign opens, conduct is what moves a relationship.

**What that ruling does NOT weaken, and the distinction was being blurred here until 2026-09-16.** `docs/generation/CIVILISATION.md` § What the dark age must leave asks that who colonises whom not be a fresh roll. That requirement is discharged **inside generation**, by `pass_one_output::grudges` being carried across the span boundary and read by the Exploration and Industrialisation spans while they run — not by this row. Campaign sentiment is seeded once, at the END of generation, for the player's opening map; it is a consequence of the quarrel, never the mechanism that carried it. A decay on the campaign row therefore says nothing about whether the dark age's quarrels shaped the colonial map, because by then they already have.

*Owned by BL-898 (grudges must bite).*

### The authored numbers

Decay lives in `scripts/economy.lua` § `economy.sentiment`, as a **rate, not a half-life** —
deriving it in-engine would put a `std::pow` on the tick. Ben's anchor (NR-568, 2026-08-23): *a
cancellation is forgotten in nine quarters.* One tick is one month, so that is a half-life of
twenty-seven ticks, and

    rate = 1 − 2^(−1 / 27) = 0.025345

is `access_decay_per_tick` and `alarm_decay_per_tick`. **Trust decays on its own, slower
half-life of eighteen quarters, fifty-four monthly ticks** (Ben, 2026-11-03, NR-1129):

    rate = 1 − 2^(−1 / 54) = 0.012754

is `trust_decay_per_tick`. A betrayal is remembered longer than it is feared: at nine quarters no
conduct between two nations ever reached the grievance edge (§ 7). What counts as a *large* single-site facility for
§ 6 is authored beside them, as `alarm_large_facility_cost`: a building whose authored build cost
reaches it. The loader (`recipe_registry.cpp`) rejects either rate unless it is a finite number in
[0, 1]; an authored rate is never clamped silently.

The factor weights for `contract_completed` and `contract_cancelled` are **seeded from the
procurement rates** (`seed_procurement_sentiment`, `recipe_registry.hpp`: `reputation_on_complete`
1.0, `reputation_on_cancel` −2.0 on Trust) and may be overridden by `economy.sentiment.factors`.
Every other factor's weight is authored per § Who emits each factor; a factor with no emitter is
authored at zero and moves nothing. The Trust-negative weights are **double the first cut**
(Ben, 2026-11-03, NR-1129), so that a sustained offence reaches the grievance edge.

**`historical_grudge` is the one factor with no Lua row, and that is its definition rather than a
gap.** It fires exactly once, at world setup, before the first tick, and nothing in the campaign
raises it again. Generation runs with no Lua state, so its weight lives beside the conversion that
uses it (`grudge_sentiment_params`) rather than in `economy.sentiment.factors`, where there would
be nothing at runtime for it to weigh.

The table crosses the serialisation seam in full: `write_sentiment` / `read_sentiment` for the
substrate's own stream, and the per-pair record in the world snapshot. The procurement stream
carries no reputation of its own — a copy there would be the second store the substrate exists to
delete.

---

## The quantities in turn

### 1. Stance — declared, and it gates

`src/world/stance.{hpp,cpp}` (BL-448, corp stance). Three tables on `world`, four verbs on the
command seam. **Stance is between nations** (Ben, 2026-10-23): the tables keep their `corp_` names,
but every row's parties are nations, and so is every owner of a unit.

**The hybrid reading is the design, settled by Ben on 2026-08-17 (NR-302):**

- **Hostility is DIRECTED.** `corp_hostile_pairs`, keyed `(from, to)`. You can be attacked without
  agreeing — *an actor can be at war and not know it yet*. That ambush property is not incidental; it
  is what interdiction needs to be a threat rather than a negotiation.
- **Friendship is SYMMETRIC.** `corp_friend_pairs`, keyed canonical `(min id, max id)`. You cannot
  be befriended without agreeing, so a friendship row is always evidence **both** nations chose it.

**Three invariants hold the shape together**, and none is optional:

1. **A pending offer is not a stance.** `corp_friend_offers` is its own table, so no consumer that
   checks friendship can accidentally read an unaccepted offer as one.
2. **Declaring hostility dissolves friendship atomically**, in the same call — a nation is never left
   readable as both hostile and friendly toward one target.
3. **Consumers ask the right table.** `is_hostile` is directional, `are_friends` is not, and the two
   are deliberately **never** collapsed behind one `stance_between()` accessor that would hide
   which is which.

A rejected mutation leaves every table untouched — the command-seam rule from
`.claude/rules/io-standing-rules.md`: validate before mutating, reject the whole command, never
partial-apply. Stance is in the world snapshot (`w_enum` / `r_enum` against a named maximum, so an
out-of-range byte is rejected rather than cast): a declared war outlives the session.

**What hostility gates:**

| Consumer | What hostility does |
|---|---|
| `supply_system.cpp` | A hostile unit on a convoy's tile **intercepts it** (BL-458, interdiction) |
| `battle_system.cpp` | Hostile pairs are what **open a battle** (BL-467, engagement trigger) |
| `economy_system.cpp` | War **flips the march queue** (BL-470, NR-344) |

Note the care taken in the interdiction check: it tests `is_hostile(unit_owner, cargo_owner)`, in
that direction only. *"An actor that has been declared against but has not answered is a victim, not
a raider."* That holds for a bare `declare_hostile`; a declaration of **war** writes both rows
(§ 7, Ben, 2026-11-09), so both sides of a war intercept.

**What friendship permits — two things** (Ben, 2026-08-22): **passage through territory** and
**immunity from interdiction**. Both consumers read an existing predicate at an existing site.
Immunity is the cheap half and the invariant makes it safe: `declare_hostile` dissolves a
friendship row atomically, so a friendship check in the interception path is not a competing
predicate but an early-out on a pair hostility has already excluded. Passage is the larger half and
needs a reading: a friend's anchors counting toward your reach field (recommended — it makes
friendship a *logistics* fact, and cannot be confused with Access), or placement permission (which
overlaps Access at a different grain). *Owned by BL-549 (friendship permits two things).*

**Who declares.** A rival nation scores stance and may declare hostility toward any nation, the
player's included — BL-450 (rivals score stance), granted 2026-08-18 on the standing terms and
carried to the nation unchanged (Ben, 2026-10-23; `../ai/AI_OPPONENT.md` § 11): deterministic,
seeded, scored-utility, legal verbs only. Hostility stays a declared state a nation opts into; a
rival may score and declare it, never acquire it ambiently. **That grant covers a rival declaring
war (Ben, 2026-10-30)** — `declare_war` with its goals (§ 7), toward a rival or the player alike.
Whether it also covers a rival answering, offering and accepting peace, and so ceding ground, is
raised as its own question and granted on the same terms (Ben, 2026-10-30, NR-1100): a rival
answers, offers, accepts or refuses peace, imposes at 100 — the player's nation included (NR-1119)
— and so may cede ground (`../ai/AI_OPPONENT.md` § 11).

**A rival declares war only on a supplied front (Ben, 2026-11-14).** Three tests, in a chain, on
the front it shares with the target:

1. **Supplied units.** A unit of the declarer counts only while its tile stands on the declarer's
   own network at or past break-even cover, so it would not starve where it stands
   (`../military/MILITARY.md` § Carried supplies).
2. **Front coverage.** Its supplied units standing on its own front tiles must reach a minimum
   share of those tiles. Units reach the front only by marching, and stay fed there only where
   roads and Logistic Points reach, so a war cannot open on a border its network does not serve.
3. **The edge.** Its supplied strength against the target's strength across the front must reach
   **2:1**.

A front that fails any test offers no declaration, however strong the motive. The tests read only
the declarer's own network; of the target it reads the standing strength it already read.

**Staging: a rival musters supplied units, then declares (Ben, 2026-11-15).** Toward a neighbour it
holds a declaration's motive against, at peace and with no truce, a rival sends units to its front
before any war: idle capital defenders may leave their post, keeping half of them home, until its units
on that front reach one and a half times what the coverage test needs. A unit joins only where it
would stand fed, so a front its network does not feed is never staged, and never declared on. The
chain is legible from the map: grievance, then troops on a supplied border, then the declaration.

**A declaration is checked daily (Ben, 2026-11-14).** A rival weighs a declaration on every day its
military walks, as well as on its monthly turn; answers, impositions and peace stay on the monthly
turn.

**A declaration against the player is SIGNALLED** (Ben, 2026-08-22). This overturns NR-350, which
had a declaration *"stay silent, discovered on contact rather than announced"*; newest-dated wins,
and the reversal is recorded rather than quietly applied. The cost is real: directed hostility
exists so *"an actor can be at war and not know it yet"* — the ambush property interdiction was
designed around — and signalling removes that property *for the player*. Interdiction becomes a
known risk rather than a surprise. Directedness itself is untouched — hostility still needs no
reciprocation.

**Every declaration is public (Ben, 2026-10-30)** — between rivals as much as against the player.
So is every war that follows: its parties, goals, score and peace. Each derives from facts the
world already shows — who holds a province, how a battle ended — so nothing private is disclosed
(BL-068, competitor visibility). The surface is the Diplomacy ledger (`../ui/ledgers/diplomacy.md`).

### 2. Reputation — a view of sentiment

**Retired with the named supplier (Ben, 2026-10-23).** Procurement goods come off a market's shelf,
so no quote is asked of a supplier and no floor is read. What follows records the view as it was.

Reputation was the **Trust dimension of `world::sentiment` at (buyer, supplier) grain.** There is
one read point, `world::procurement_reputation(buyer, supplier)`, and two writes, both one
occurrence of authored conduct folded into the substrate — `contract_completed` from
`economy_system.cpp` on delivery, `contract_cancelled` from `corp_command.cpp` on cancellation.

**The floor is a temporary state, and every consumer must read it that way.** `request_quote`
declines a buyer below `reputation_floor` (−5.0), and treats "below the floor" as a condition of
today rather than a verdict: a −2 cancellation halves in eighteen ticks and its row is erased inside
~260, with no new verb, no reparations mechanic, no special case (`sentiment_harness` R3h–R3m;
`procurement_harness` R2 asserts both halves). That reading must hold for every later consumer of
the axis — BL-377's contract seam reads the same one.

**The floor and the current standing must be VISIBLE.** A player reasoning about a number they
cannot see is the deadlock's other half; the seam's read-back is BL-390 (the seam has no
read-back).

### 3. Embargo — an authored refusal

`world::nation_embargoes` — the pairs (author nation, embargoed nation), serialised in the world
snapshot. The author refuses the embargoed nation outright, and the refusal is conduct:
`embargo_imposed` is its sentiment factor, emitted on enactment. The store was once a corp-keyed
`condition_set` whose one consumer was `request_quote`, the named-supplier quote; both retired with
the corporations (Ben, 2026-10-23).

A nation enacts and repeals its own embargo through one verb, `set_embargo` (`../ai/ACTIONS.json`).
**A rival nation embargoes too** (Ben, 2026-11-03, NR-1117; `../ai/AI_OPPONENT.md` § 11): its scorer
enacts an embargo when its own hostility (Access and Trust below neutral) and Alarm toward a nation,
less the trade the embargo would cut, clear a bar, and repeals it once they fall under a lower one.
So the embargo justification for war (§ 7) can name a rival author, not only the player.
Cargo the bar refuses is never bought at dispatch; cargo already in flight when the embargo is
enacted is refused at the border and destroyed, as an intercepted cargo with nowhere to land is.

**An embargo bars a nation's goods from entering your markets (Ben, 2026-10-26).** When A embargoes
B, no cargo B owns lands in a market on A's ground. It is a one-way bar: it does not stop A's goods
entering B's markets, which would be B's embargo to author. It reads at the same border the import
tariff reads (`../economy/MARKETS.md` § Tariffs) — a tariff prices B's goods in; an embargo refuses them.

An embargo's **author** is a law — it is the relationship family of BL-155's four-family taxonomy.

### 4. Standing — a readout, read by one surface

`src/world/standing.{hpp,cpp}`. Three axes: **reach** (distinct bodies with a building),
**capital** (treasury), **market share** (this nation's clearing income over the total). The actor
is a nation (Ben, 2026-10-23).

**The five bands are retired** (Ben, 2026-08-26: *"We don't need company information to be
invisible"*). Every axis reads as an exact figure, and what varies between actors is
not how coarse the number is but **whether there is one at all**:

- **Reach and market share are public for everyone.** Both are derived from facts already
  observable — buildings are visible on canvas, market supply/demand aggregates are the deliberate
  public signal (`DISCOVERY.md` § Competitor visibility). Nothing was ever hidden about them
  except by the banding, so nothing is lost by printing them.
- **Capital is exact for your own nation, and absent for every other.** A rival nation's treasury
  is private; its GDP is public (Ben, 2026-10-26; `../economy/FINANCE.md` § Disclosure). The capital
  axis reads a figure only for the reader's own nation.

**It is still deliberately NOT unified with the build scorer** (`corp_ai.cpp`). The AI optimises an internal
ground-truth quantity; this is a published read. Unifying them would make every rival directly
optimise the published number — **a Goodhart trap**, and the reason the duplication is correct
rather than lazy. Retiring the bands does not touch that property.

*Production is intentionally absent from the axes. A rival's true output needs their recipe and
workforce dial, and neither is a filed figure — there is no honest source for it, so the axis is
left out rather than faked.*

### 5. The nation's read of a corporation — **retired** (Ben, 2026-10-23)

BL-540 (nation→corp stance) was a nation's graded, derived Access/Trust read of a corporation.
It retired with the corporations; no actor is left for a nation to read at that grain.

---

### 6. Alarm — how threatened A feels by B (Ben, 2026-10-26)

**Alarm is a third dimension of sentiment**, beside Access and Trust, held per (observer nation,
subject nation). It moved here from the retired Era catastrophe (`../economy/ERAS.md` § The point
of an Era): the test is gone, the quantity stays, and its consequence is how other nations treat you.

**What moves it** — the subject's **visible** capability (a technology whose tell is public, a large
single-site facility, standing force on the observer's border, a strategic nuclear arsenal), trade
ties the subject severed, its military posture, and its domestic unrest. Where each is measured:

- **A public technology** — the subject's held nodes, through their `alarm_tell` modifier; seen by
  every other nation, since a tell is public by definition.
- **A large single-site facility** — the subject's built, standing state buildings whose authored
  build cost reaches `alarm_large_facility_cost`; seen by every other nation.
- **Standing force** — the subject's men on the tiles of a front it shares with the observer, and
  on any tile of the observer's own ground; seen by that observer.
- **Severed trade** — cargo the subject's convoys land in the observer's markets, fold by fold,
  through the persistence window (§ Who emits each factor).
- **A tactical nuclear warhead fired** — the `nuclear_used` conduct, every other nation toward
  the firer, per warhead and whether or not it was intercepted, the struck nation counting it
  twice; severe, above anything a declaration of war raises in one row
  (`../military/MILITARY.md` § Missiles).
- **Unrest** — the subject's national Discontent figure above its bite threshold
  (`NATIONS.md` § Taxes and Discontent; Ben, 2026-12-18); seen by every other nation.
- **A space programme's law** — the subject's Space programme stance scales the Alarm its space
  facilities raise (`NATIONS.md` § Laws, stances and Mandate).

Technology effects that read
*"Alarm toward you"* write to this dimension (`../economy/tech/DIGITISATION_TREE.md`). **What
relieves it** — decay toward neutral like every sentiment dimension, live trade between the pair, and
the nodes that cut it.

**Alarm is one-sided: its floor is 0** (Ben, 2026-11-03, NR-1115). Positive is alarmed and zero is
neutral; there is no reassured side. Relief cancels Alarm already raised and never takes it past
neutral, so live trade cannot bank a reserve that a later declaration or border force would first
have to spend. Reassurance is what Trust measures, and a signed Alarm would count it twice.

**What reads it.** A rival nation's scorer reads its own Alarm toward a nation when it weighs an
embargo, a coalition or a declaration of war (`../ai/AI_OPPONENT.md`). **The invariant holds
unchanged**: Alarm informs a declaration and never makes one; no Alarm threshold flips a stance
table (§ The invariant). The player reads every nation's Alarm toward them on a surface, because a
cost the player cannot watch is a gotcha, not a trade-off.

**What it is not.** It is not a per-world aggregate and it has no Ceiling to cross; both retired with
the test.

---

### 7. War — a declaration with goals, a score and a peace (Ben, 2026-10-30)

**A war is a record that a declaration opens.** Hostility stays the gate every consumer reads (§ 1);
the war gives it a purpose and an end. There is one war per pair, with a **declarer** and a
**defender**. The record holds both sides' goals, the war score, each side's exhaustion and the day
it opened, and it is in the world snapshot. A nation may be party to several wars at once. A war
has **two sides**, led by the declarer and the defender; other nations may **join** a side (§ Joining
a war, Ben, 2026-11-19). This overturns the 2026-10-30 rule that a friend is never drawn in; a
friend attacked is still a justification (below).

**Declaring.** `declare_war(declarer, defender, goals)` writes **both** hostility rows and opens the
record in one call: **a declaration of war makes both sides hostile (Ben, 2026-11-09).** The defender
can push, intercept and fight from the first day, without answering first. A bare `declare_hostile`,
with no war, stays directed (§ 1). It is refused — mutating nothing — when the pair is already at war, a truce
stands between them, or a goal is invalid. Friendship dissolves as § 1 says. While a war stands,
`return_to_neutral` between its parties is refused: **a war ends only in peace.** The right-click
declare-and-attack (`../military/MILITARY.md` § Marching) opens the same declaration, with the
attacked tile's province as its first goal.

**Goals are provinces (Ben, 2026-10-30, NR-1101).** The declarer names one to three of the
defender's provinces — **any** of them, with no reach rule, and the capital included.

**Ceding a capital moves it (Ben, 2026-10-30, NR-1102).** A nation whose capital province is ceded
takes as its new capital the remaining province with the largest population centre, ties to the
lower province id; the capital's free truck depot moves with it.

**A nation's last province may be ceded, and the nation ends (Ben, 2026-11-09).** This overturns
NR-1102's refusal; newest-dated wins. A peace may name every province the loser still owns, and
what follows is the loser's elimination (`NATIONS.md` § Elimination).

**The defender answers, for free.** Its hostility back is written by the declaration and costs
nothing — it is the act of being attacked. Answering names its own goals among the declarer's
provinces, by the same rule. An unanswered defender is hostile but has no goals, so it can win
ground back and fight, but cannot take any at a peace.

**The price of declaring.** A declaration is conduct (§ Who emits each factor):
`hostility_declared` on the defender's row, and `war_declared` on every other nation's — Trust
toward the declarer falls and Alarm rises. A nation bordering either party watches twice as hard,
and each goal past the first raises the price: greed is watched.

**A justification lowers the price.** It is derived, never authored by the declaring player: each is
a `condition_set` row (`../META_LAYER.md`), so a new one is a table row, never a code branch. The
opening set:

| Justification | Holds when |
|---|---|
| Grievance | the declarer's Trust toward the defender is in the hostile-leaning band, **Trust ≤ −15** (Ben, 2026-11-03, NR-1104: the adverse band, −50, was a rule conduct almost never met; NR-1129: −25 was never met either, so the edge is −15, with the Trust weights doubled and Trust's half-life eighteen ticks) |
| Embargo | the defender embargoes the declarer |
| Lost ground | a goal is a province the declarer ceded to the defender at an earlier peace |
| A friend attacked | the defender is the declarer in a war against the declarer's friend |

Any one that holds **halves** the third-party price (Ben, 2026-10-30). The declaration shows which
hold, and the price, before it is confirmed.

**The preview says whose opinion turns (Ben, 2026-11-19).** Before a declaration is confirmed it lists
each nation whose **band** of Trust or Alarm toward the declarer would change, as a shift in words
(*Favourable → Wary*), read from the same rows `declare_war` will charge. The figures are the row's
hover. It also lists the nations that **may join** either side under § Joining a war, read only from
what the declarer can see. *May join them*: the target's friends, and each nation whose sentiment
toward the declarer would hold a declaration's motive once the price is charged. *May join you*:
each nation hostile to the target or already at war with it. A nation in neither list and whose band
holds does not get a row. This reads sentiment to **price** a declaration; it
never makes one, so the invariant holds.

**War score.** One number from −100 to +100, positive in the declarer's favour, built from two parts:

- **Occupation** — each side normalised by its own goals (Ben, 2026-10-31): the share of the
  declarer's goals (the defender's ground, weighted by tiles) that the declarer holds by
  `province_holder`, less the share of the defender's answered goals that the defender holds. An
  unanswered war has no defender goals, so that term is 0. Holding every goal you named while losing
  none of your own is the full occupation half, for either side.
- **Battles** — strength destroyed in battles between the pair: the declarer's share less the
  defender's, over the war.

**Each part carries half (Ben, 2026-10-30).** The score is public because both parts are.

**Exhaustion.** Each party carries 0–100. It rises with its own strength lost, each day its units
stand in the field, and each of its provinces the enemy holds. It decays once the nation is at peace.
It moves the morale of the nation's units (`../military/MILITARY.md` § Land — the unit's stats). Unrest has no
store yet; when it has one, exhaustion feeds it too.

**Peace.** Either party offers terms; the other accepts or refuses. A pending offer is not a peace,
and lives in its own table as friendship offers do (§ 1). There is one pending offer per war.

- **White peace** — nothing changes hands.
- **Cession** — named goals the receiving side holds pass to it. Only goals, and only held ones.

**Capitulation (Ben, 2026-11-19).** A party may **capitulate**: it gives up every goal the other side
named on its ground, **held or not**, and leaves the war at once, with no acceptance. Each goal passes
to the member that named it, as a cession does, and with the same conduct (`province_ceded`). A
leader's capitulation ends the war: it hands over the goals named on its own ground only, and its
side's joiners leave with a white peace. A joiner's capitulation takes only it out of the war,
handing over the goals named on its ground. Truces follow as at any peace. A capitulation that
names a nation's last province ends it, as a cession would. A rival capitulates when its war is
going badly and its last offer was refused; the threshold is the war scorer's calibration
(`../ai/AI_OPPONENT.md` § 11, "Rival nations wage war whole").

**A refused offer may not be repeated for four ticks** (Ben, 2026-11-03, NR-1120). Once the receiver
refuses, the offerer may make no offer in that war for four ticks — one year; the side that refused
may still offer. The refusal tick is world state and is saved. Without it a refused offer returns
every evaluation, an endless offer-and-refuse.

A side whose score stands at 100 in its favour may **impose** its terms without acceptance — against
any nation, the player's included (Ben, 2026-11-03, NR-1119). Imposing is the war's one forcing
outcome; a player immune to it could lose ground only by accepting. At
peace, both hostility rows clear and the record closes into the nation's history. A **truce** then
bars either party declaring on the other for **sixteen ticks — four years** (Ben, 2026-10-30). `peace_concluded` warms both rows;
`province_ceded` lands hard on the loser's row toward the winner. Each ceded province becomes a
*lost ground* justification for the loser, so revanchism is a loop with a visible cause.

**Cession moves the territory.** For each ceded province, `tile_to_nation` follows `province_holder`.
The ground changes nation, and with it everything the ground decides. That covers the buildings on
it (a nation owns every building on its ground, `NATIONS.md`), its population centre, the
jurisdiction of law, its roads' network and the fronts, which re-derive. The loser's units on ceded
ground withdraw by the retreat rule. A white peace hands every occupied goal's holder back to its
owner, and the occupying units withdraw the same way.

**Occupation moves the ground for the war (Ben, 2026-11-28).** At war, marching past a front occupies
ground, and the tile passes to the occupier through the same transfer a cession uses
(`../military/MILITARY.md` § Occupation), with its rightful owner remembered. At peace, a ceded
province keeps its new owner and every other occupied tile goes home, buildings and all. The war score
reads the province holder, never the tile. Occupying most of a province with no enemy unit left in it
makes the occupier its holder (Ben, 2026-12-23), so an undefended goal scores as a fought-for one does.

**Who scores a war.** The player declares, answers and makes peace through the Diplomacy ledger. A
rival declares, answers and makes peace under the stance grant (§ 1), on its standing terms. "Only
the player answers and ends" its wars means no rival answers, offers or accepts **for** the player;
it does not stop a rival imposing on it at 100 (NR-1119). **While spectating**, nobody holds the seat,
so the war pass scores the player's nation like any rival (Ben, 2026-11-03, NR-1120; BL-409's rule) —
otherwise a war against it would never be answered and never end.

**The public record** (Ben, 2026-11-03, NR-1120). Every declaration and every peace writes an entry
in the world history log (`../ai/AI_OPPONENT.md` § 8a), one per party, tagged by its nation. When
the player's nation is a party, a declaration on or by the player raises a notice on the canvas
and the alert strip's **Wars** alert (Ben, 2026-11-09; `../ui/LAYOUT.md` § War notice, § Alert
strip), so the player learns of a war on them there, not only from the ledger. There is no chat
feed: the comms dock is retired (Ben, 2026-11-19).

### Joining a war (Ben, 2026-11-19)

**A war grows by joining, not by a second declaration.** A nation may ask to join an open war on
either side, making the conflict larger, rather than declaring its own smaller war on a party
already fighting one.

**Sides and leaders.** The declarer leads one side and the defender the other. A **joiner** belongs
to one side. Every member of a side is at war with every member of the other: acceptance writes
hostility both ways between the joiner and each member across, as a declaration does. A nation is a
member of a war at most once, and never of both sides.

**A war may be joined at any point while it stands (Ben, 2026-11-19)**, not only at its opening: a
nation drawn in midway asks and is accepted exactly as one at the start.

**Asking and accepting.** `request_join_war(war, side, goals)` names the side and one to three goals
among the provinces of the other side's members. The request waits, one per nation per war, in its
own table as a peace offer does. **The side's leader accepts or refuses.** Accepting writes the
joiner in. A refused nation may not ask again in that war for twelve ticks, a year, as a refused
peace offer may not be repeated. A request lapses when the war ends or the asker can no longer
join. It is refused, mutating nothing, when the asker is already a member, a truce stands between
it and any member across, or a goal is invalid.

**Who asks.** A nation that holds a declaration's motive against a party already at war asks to
join the other side, instead of declaring a war of its own. A friend of a war's defender may ask to
join the defender's side. A rival declares a new war only on a nation at peace.

**The price of joining.** Acceptance charges the conduct a declaration would: `hostility_declared`
on each member across, toward the joiner, and `war_declared` on every other nation. Joining the
defender's side holds the *a friend attacked* justification when the joiner is the defender's
friend, and halves the price as it does for a declaration.

**Score.** The war score is one number per war, built per **side**. Occupation is each side's goals
held by that side, weighted by tiles, less the share of the other side's goals it holds. Battles are
the strength each side destroyed of the other's, over the war. Exhaustion stays per nation.

**Peace.** The leaders' peace ends the war for every member. At a cession, each goal the winning side
holds passes to the member that named it. **A joiner may leave early** by a separate peace with the
other side's leader, on the terms of any peace between the two: white, or cession of the goals one of
them named on the other's ground that it holds. A nation already at war with a member across may not
join; its own war goes on. Truces follow every peace between each pair that was across, and a
separate peace truces the joiner with every member across. A leader whose nation ends hands its side
to the member that joined earliest.

**Who scores a joined war.** The player asks, accepts, refuses and makes a separate peace through the
Diplomacy ledger. A rival does the same under the join grant (`../ai/AI_OPPONENT.md` § 11). No rival
asks, accepts or refuses **for** the player's nation.

## Open questions

1. **How many dimensions does sentiment carry?** (NR-522) Three — Access, Trust and Alarm — at
   every grain; the open half is the admission rule for a fourth, which must gate something before
   it is added.

2. **Which reading does passage take** — reach-field contribution (recommended) or placement
   permission? Owned by BL-549 (friendship permits two things).

3. **Can a nation ever leave the map?** Yes, by a peace that cedes its last province (§ 7, Ben,
   2026-11-09); `NATIONS.md` § Elimination owns what follows.

---

## Where the parts live

| Concern | File |
|---|---|
| Stance tables, verbs, invariants | `src/world/stance.{hpp,cpp}` |
| The three tables on the world | `src/world/world.hpp` § `corp_hostile_pairs`, `corp_friend_pairs`, `corp_friend_offers` |
| The relational substrate | `src/world/sentiment.{hpp,cpp}`; the table on `world.hpp` § `sentiment` |
| Reputation (a **view**) | `src/world/world.hpp` § `procurement_reputation` / `note_conduct`; written from `economy_system.cpp` (completion) and `corp_command.cpp` (cancellation) |
| The authored factor weights and decay | `src/world/recipe_registry.hpp` § `seed_procurement_sentiment`, `sentiment()`; loaded from `economy.sentiment` in `scripts/economy.lua` |
| Embargo | `src/world/world.hpp` § `nation_embargoes`; `src/world/embargo.{hpp,cpp}`; the bar reads at a market's arrival border (`../economy/MARKETS.md` § Tariffs) and at dispatch |
| Standing bands | `src/world/standing.{hpp,cpp}` |
| Interdiction gate | `src/world/supply_system.cpp` |
| Battle engagement gate | `src/world/battle_system.cpp` |
| The war record, peace offers, truces | `src/world/war.{hpp,cpp}` (proposed); the tables on `world.hpp` |
| The Diplomacy ledger | `../ui/ledgers/diplomacy.md` (slot 9) |
| Checks | `tools/verify/sentiment_harness.cpp`, `stance_determinism.cpp`, `procurement_harness.cpp` |

**Related authorities.** [`NATIONS.md`](NATIONS.md) (the nation as an actor), `docs/military/MILITARY.md` (what hostility permits militarily),
`docs/ui/DISCOVERY.md` (BL-068, the competitor-visibility rule both stance and standing obey),
`docs/economy/CONTRACTS.md` (§ Procurement — the buy side, where reputation was spent),
`docs/ai/AI_OPPONENT.md` (the scorer that declares).

**Owning items.** BL-545 (sentiment substrate) is the spine; BL-546 (reputation migration) is the
view. BL-541 (directional tariffs) and BL-391 (reputation floor deadlock) sit on it; BL-540
(nation→corp stance) is retired. BL-450 (rivals score stance) owns the rival's declaration; BL-449 (stance
needs a surface) is the UI half; BL-390 (the seam has no read-back) owns making the value visible;
BL-549 (friendship permits two things) owns passage and immunity. The war (§ 7) is owned by BL-1459
(war record and declaration), BL-1428 (war goals and peace) and BL-1460 (cession moves territory);
BL-1458 (sentiment emitters) owns § Who emits each factor; BL-1432 (Alarm as sentiment) owns § 6;
BL-1461 (rivals declare war) the rival's war; BL-1462 (diplomacy ledger) the surface. BL-1479
(grievance and Alarm floor) owns the grievance edge and Alarm's floor; BL-1480 (war loose ends) the
imposition on the player, spectate, the offer cooldown and the public record; BL-1481 (rival
embargo) the rival's embargo.
