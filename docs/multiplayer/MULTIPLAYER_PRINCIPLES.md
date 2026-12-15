# Project Io — Multiplayer

> **Settles:** how multiplayer is built (host-ordered deterministic lockstep, netcode in the
> engine) · what a lobby is, private and public · how humans are seated (a random draw) · what
> happens to a dropped seat · how a desync is caught and healed · which properties must not be
> traded away for a local convenience · where floating-point determinism could bite.
> **Not here:** the prototype scope itself (TECH_FOUNDATIONS) · the determinism rule as an
> in-force invariant (the standing rules) · the seat screen's history and the single-player
> start (ui/STARTUP) · the rival AI's grants (AI_OPPONENT § 11) · the seam an out-of-process
> actor speaks through (AI_OPPONENT).
> **Confused with:** tech/TECH_FOUNDATIONS.md, ai/AI_OPPONENT.md.

> **Multiplayer is in scope (Ben, 2026-12-11).** This doc is its authority. Four rulings were
> taken together that day, from a research pass over how Factorio, Paradox's games and Steam's
> lobbies do it: build it now; netcode in the engine, with the network rule amended; private
> lobbies first, public later; always-random seats, the pick screen retired; and the rival layer
> holds a dropped human's nation.

> **For an agent:** § Preserve now lists properties to protect in every change, multiplayer
> work or not. If a change would violate one for a local convenience, flag it as a determinism
> concern; do not silently take it.

---

## The headline

The stack does not preclude multiplayer — it is unusually well-shaped for it, and for the same
reason the single-player prototype is shaped the way it is: a **deterministic, fixed-timestep
simulation isolated from real time**. That property is the foundation the cheapest viable
multiplayer model is built on. Most prototypes have to be partly torn apart to retrofit network
play; this one would not, *provided the determinism is not eroded first*.

Vigilance is still the first discipline: every rule below assumes the determinism holds.

---

## The target model — deterministic lockstep

The model is **deterministic lockstep** (also
called synchronised simulation): every client runs the *identical* simulation and exchanges only
**player commands** (small, discrete intents) tagged with the tick they apply on, rather than
replicating full world state across the wire every tick.

This is the standard model for 4X / RTS-shaped games because the state is large (many tiles, many
buildings, many convoys) while the *input* is tiny. Replicating state every tick scales with the
world; replicating commands scales with the players. For Project Io's data sizes, lockstep is the
natural fit.

Three of the engine's settled decisions are exactly the primitives lockstep needs:

- **Fixed simulation tick, independent of frame rate** (`TECH_FOUNDATIONS.md` § Simulation tick
  architecture). Lockstep advances all clients in agreed tick steps; a real-time-coupled sim cannot
  do this.
- **Inputs batched as discrete actions applied at the step boundary.** The render loop accumulates
  input and applies it in batch at the start of each simulation step. Networked play replaces "local
  input" with "the set of all players' commands for tick N", applied at the same boundary — the same
  seam, a different source.
- **Full state snapshot at the economy-tick boundary** (the save model). The world half is
  `write_world_snapshot` / `read_world_snapshot` (`src/world/world_save.{hpp,cpp}`, magic `"IOSV"`
  plus a version word, mismatch rejected); the app-layer envelope lives in
  `src/core/save_game.{hpp,cpp}` (TECH_FOUNDATIONS.md § Save model). The snapshot doubles as the
  **resync / late-join / desync-recovery** payload, and the thing to checksum against it is the
  state hash — see § The deterministic state hash below.

In other words: the tick model, the input model and the snapshot are the load-bearing pieces
of lockstep; the netcode is the piece that wraps them.

### Host-ordered lockstep

**One instance hosts, and the host orders the commands.** Each client sends its commands to the
host. The host stamps each with the tick it applies on, a fixed input delay ahead of the
current tick, and broadcasts the ordered set for that tick to every client, itself included.
No client advances past a tick until it holds that tick's set. That is Factorio's shape: the
slowest instance sets the pace, and the delay hides ordinary latency.

**A session step is not an economy tick.** The stream runs in steps. Each step applies its set,
then advances one economy tick unless the session is paused. A paused session still runs steps,
because the resume travels in a step's set; were the step the tick, a pause would stop the stream
that carries its own end. "The tick a command is stamped with" means that step throughout this
doc. The host stalls a step until every connected client has applied the step one input delay
behind it.

**In the app, a step is a turn of wall time, and a press is near instant (Ben, 2026-12-14).**
A press must land in a fraction of a second at any game speed, paused included. So the app's
step is not a day or a month: the host closes one every 50 ms of wall time. Each set ends with
the host's **clock entry**, the sim tick every clock may run to, grown by that turn's wall time
at the session's speed and not at all while paused. Every instance applies the set's presses,
then runs its clock straight to that tick and stands there. A press therefore lands one input
delay of turns after it is made, about 100 ms plus the network's own delay, at the same clock
point on every instance. The headless runner keeps the coarser step above; the two never share a
session.

**The netcode lives in the engine (Ben, 2026-12-11).** Ben weighed it against a sidecar process
speaking stdio and chose the engine: *"In engine, amend rule."* It connects Io instances to each
other and nothing else (`../tech/TECH_FOUNDATIONS.md` § Agent interface). Every message is wire
input, so the untrusted-boundary standing rule applies to every field: validate as the value that
lands, reject the whole message on a violation, mutate nothing on a rejection. The host decides
which nation each connection may command, as `--serve` does for its actor.

**Every instance must run the same build.** The join handshake compares the build identity, the
protocol version and the save-stream versions, and refuses a mismatch rather than playing on. Same binary is the
guarantee; cross-compiler play is not promised (§ The one sleeper risk).

**Time belongs to the session, and every player controls it (Ben, 2026-12-11, NR-1376).** The
speed tiers and pause (`../ui/TIME_CONTROLS.md`) are session commands in the same stream, so every
client changes speed or pauses on the same tick. Any player may set the speed, pause or resume.
Two time commands stamped for one tick apply in the host's order, so the last one stands.

### Lobbies

**A lobby is a session before play: a host, its world, and the seats.** The host runs the New
World wizard alone; the world is built once, on the host. The world reaches each joining client
as the tick-boundary snapshot, not as a seed to rebuild: generation is slow, and a snapshot is
the payload late join and resync already need.

**Private lobbies come first (Ben, 2026-12-11).** A client joins by the host's address or by a
join code the host's lobby shows. Nothing lists a private lobby; a player learns of it from the
host. **Public lobbies follow:** a lobby a directory lists, which any player can find and join.
The directory is the one party beside another Io instance the netcode may reach, and which
directory it is stays open.

### Seats — a random draw

**Every human is seated as a major nation drawn at random (Ben, 2026-12-11).** The pick screen is
retired, in multiplayer and single player alike (`../ui/STARTUP.md` § The seat). Up to six humans
sit in one world, one major each; the majors no human holds run under the rival AI. Two humans are
never drawn the same major. The draw is reproducible from the world and the draw seed. Every seat is taken through the
command stream: a seat entry the host stamps when it admits a human, so every client applies the
same seats on the same tick. The seat set is world state, hashed and saved; which nation a screen
shows is each instance's own and is never hashed. Each
human sees a preview of their drawn nation while generation's final steps load
(`../ui/STARTUP.md` § The seat).

### A dropped seat

**While a human is disconnected, the rival layer holds that human's nation (Ben, 2026-12-11).**
It is a new grant, registered in `../ai/AI_OPPONENT.md` § 11 with its terms. The host stamps the
drop and the rejoin into the command stream as ticks, so every client hands the nation over and
back on the same tick. The session does not pause for a drop. A rejoining client takes the
snapshot, as a late joiner does.

**A dead seat is noticed in seconds (BL-1898, drop detection).** The host drops a client the
session is waiting on that has acknowledged no step for ten seconds of wall time, and stamps its
unseat at the next set, so the others play on. A client loading a snapshot it was just sent is
exempt until it has loaded, at most two minutes. A client waiting on a host that has sent
nothing for twenty-five seconds ends. A long pause on the measuring machine itself restarts
every clock rather than counting as the others going quiet. The lobby lists a nation the AI
holds for a dropped player, marked as the AI's, on every instance.

**A leave and a desync drop count as a drop (Ben, 2026-12-14).** A human who leaves the session
for good, and a human the host drops after repeated desyncs, hand their nation to the rival layer
exactly as a lost connection does. Nothing distinguishes the three once the nation is held.

**Only the holder takes a held nation back (Ben, 2026-12-14).** Each seat carries a rejoin token,
issued to its human when they are seated. A joiner is offered a held nation only if it presents
that nation's token; any other joiner is seated afresh by the draw.

**On rejoin, the research the layer queued is cleared (Ben, 2026-12-14).** The research queue the
human left at the drop is kept with the held seat. When the human returns, every entry the layer
added is dropped and the human's own stay in their order. Progress on the head stays, as on any
unqueue. A node the layer already researched stays researched: it is an act, not a plan.

### Desync — caught and healed

**Clients exchange `world::state_hash` at every economy tick** (§ The deterministic state hash).
Each client reports its hash after every session step, and the host compares it with its own for
the same step, whichever arrives first. A mismatch names the step. The host then sends the
diverged client its snapshot of the host's current boundary, which stands at or a few steps past
the diverged one, and the sets already closed past it; the client reloads it and replays them, the
same path as a late join. Each snapshot a client is sent opens a new epoch, so reports still in
flight from the diverged world are told apart from reports from the healed one. Each desync also
saves both worlds for diagnosis, as Factorio's desync report does: the host's boundary snapshot,
the client's own world as it stood when the resync arrived, and a report naming the step and both
hashes. The cause is a bug, never latency.

**A joining client receives the world, never builds it.** The host welcomes a client at its
current boundary and sends that boundary's snapshot in framed pieces, then the sets already closed
past it. The client checks that the loaded world's `state_hash` matches the host's before it plays
a step. The snapshot stream does not carry the world's economy and day counters, or the session's
own clock (speed, pause, economy ticks played); those travel beside it.

---

## Preserve now

These are the properties to protect during ordinary prototype work. They cost nothing extra to
maintain today and are expensive to recover once lost. They are framed as constraints, not tasks.

1. **Determinism in `world/*` is the whole game.** Lockstep means every client re-derives identical
   state from identical inputs; any divergence desyncs. This is already a standing rule
   (`.claude/rules/io-standing-rules.md` § Determinism). Multiplayer raises its stakes from "saves
   are reproducible" to "clients stay in sync" — so treat any new non-determinism in the simulation
   as a correctness bug, not a cosmetic one.

2. **Keep player actions expressed as discrete, serialisable commands.**
   **`corp_command`** (`src/world/corp_command.hpp`) is exactly the lockstep primitive —
   `{tick, actor, verb, args}` over an append-only `corp_verb` enum, with rejections returned as
   data (`corp_command_result`) rather than thrown. The actor is a nation (Ben, 2026-10-23); the
   type keeps its old name. Its sibling `canvas_command` is
   **navigation-only**; `corp_command` is the sim-mutating one (AI_OPPONENT.md § 6). Route any
   new player action through that seam rather than mutating simulation state ad hoc.

3. **Keep the C++/Lua boundary narrow, hot-path simulation in C++.** Cross-machine determinism of
   scripted logic is fragile; data-definition Lua is fine. This is already the settled boundary
   (`TECH_FOUNDATIONS.md` § Language and scripting) — multiplayer is another reason not to let
   simulation logic drift into Lua.

4. **Keep the tick-boundary snapshot reproducible and tick-tagged.** Anything that makes the
   snapshot depend on wall-clock time, frame timing, or render state weakens both saves and the
   future resync path.

5. **Key new state by nation, never by "the player".** The world carries one seat
   (`world::player_entity`, the one-`is_player` invariant), and that is the single-player fact
   multiplayer would have to widen to N seats. Every surface that reads the seat directly adds to
   that widening. When adding player-facing state — a dial, a flag, a cache, a notification queue —
   store it per nation and *read* it through the seat, so the seat stays a lookup
   rather than a shape baked into the data.

6. **Derive what a viewer knows as a function of the viewer.** The two fogs, competitor visibility
   and anything else gated on knowledge (`docs/ui/DISCOVERY.md`) should be computed *for a given
   nation* from shared state, not stored as one global "what the player has seen". Under lockstep every
   client holds the whole world; what differs is only whose view is drawn. A per-viewer derivation is
   also what the `--serve` actor boundary already needs (`docs/ai/AI_OPPONENT.md` § 10).

---

## The one sleeper risk — floating-point determinism

The non-obvious hazard. Same-binary play (two copies of the identical build) is usually fine.
**Cross-platform or cross-compiler** lockstep can diverge on floating-point results — x87 vs SSE
code paths, fast-math reordering, and platform-specific transcendental functions (`sin`, `exp`,
`pow`) can each produce a last-bit difference, and lockstep amplifies a last-bit difference into a
full desync over time.

Project Io's price resolution, extraction yields, and supply calculations are float-based, so this
is real. **Same-build play is the answer, not fixed-point arithmetic:** the join handshake refuses a
different build (§ Host-ordered lockstep), so every instance runs the same machine code. Windows
and Linux players in one session are therefore not promised. The standing discipline:

- Do not enable fast-math (`/fp:fast`, `-ffast-math`) for the simulation translation units.
- Do not scatter transcendental calls through hot simulation paths gratuitously.

Both are good hygiene regardless of multiplayer, and cross-platform play would need both.

---

## The work — additive, not a rewrite

The pieces multiplayer needs. Each sits *beside* the simulation rather than requiring it to be
restructured:

- **A netcode layer** — transport, lockstep tick scheduling, input-delay buffering, and reconnection.
  Entirely additive: it wraps the existing sim loop, feeding it the merged command set per tick.
- **Save-schema versioning.** The prototype's flat-binary serialisation is correct for
  single-player (`TECH_FOUNDATIONS.md` § Tile and body data model). Every stream carries a magic
  plus a `uint32_t` version and rejects a mismatch rather than reinterpreting it (`"IOHL"`,
  `"IOOB"`, `"IOPC"`, `"IOSV"`). Networked clients must agree on the exact byte layout, so a
  protocol/schema version handshake becomes necessary — but migration and forward compatibility
  are a deliberately deferred decision, not a reversal of one.
- **Multiple simultaneous actors.** Multiplayer means several nations acting at once. The data
  model is already required not to preclude multi-faction play (`TECH_FOUNDATIONS.md` § Factions),
  and every nation is an equal actor acting through the same seam, so this
  extends the existing model rather than replacing it.

- **N seats.** The world carries one seat, `world::player_entity`; multiplayer widens it to as
  many as there are humans (§ Preserve now, 5).
- **Deterministic threaded passes.** Some simulation passes run across threads. Each one must
  combine its results in a fixed order, or two instances diverge on the same commands.

## What is open

- **The public directory:** Steam, Epic Online Services, or a small lobby server of Io's own.
- **Full-world knowledge:** under lockstep every client holds the whole world, so a modified
  client could read past the fogs. Acceptable among friends; a public lobby may want more.

---

## The deterministic state hash

**`world::state_hash(int tick)`** (`src/world/world.{hpp,cpp}`) folds the fields a tick may mutate,
plus the seat (`is_player` / `player_entity`, so two picks on one world hash apart), into one
`uint64_t`; it is sampled by `tools/verify/ai_skill_harness.cpp`, `determinism_harness.cpp`
and `save_roundtrip.cpp` among others. It has value in *both* worlds, which is why it is worth
recording here. As a single-player tool it is a save/regression aid: two runs of the same seed hash
identically. In a lockstep context it is exactly the **desync-detection** primitive — clients
exchange and compare the hash each tick, and a mismatch localises the divergence immediately.

Note what it hashes: live world state at a tick, not the serialised snapshot. The snapshot
serialises the authoritative containers and rebuilds derived caches on load, so the two agree on
what is authoritative; any field added to one should be weighed for the other.

---

## Cross-references

- `docs/tech/TECH_FOUNDATIONS.md` — the settled engine decisions this doc leans on (tick
  architecture, save model, scripting boundary, serialisation, factions).
- `.claude/rules/io-standing-rules.md` § Determinism & data model — the always-on determinism
  invariants that this doc reframes as multiplayer-load-bearing.
