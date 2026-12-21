# Discovery & Intelligence

> **Settles:** what the player is allowed to know and what must be earned · which
> fogs are layered, what each governs, and at what grain · how a body is mapped and prospected
> and what it reveals · what is readable about a rival and what is only inferable
> from the market · what a trade route contributes to what is known · how any of it
> survives a save.
> **Not here:** how the fog is drawn (SOLAR, PLANETARY, LENSES) · what a click on
> a revealed thing offers (SELECTION) · the market model (economy/MARKETS).
> **Confused with:** LENSES.md, PLANETARY.md, SELECTION.md.

The authority for how the player *learns about the world* — the two layered "fogs" that gate what
is known, and the competitor-information rules that make that knowledge a strategic resource. The
owning items are BL-067 (survey), BL-068 (competitor visibility), BL-088 (persistent trade
routes) and BL-089 (commercial fog).

The canvases that *render* this model are documented in [`SOLAR.md`](SOLAR.md),
[`PLANETARY.md`](PLANETARY.md) and [`SELECTION.md`](SELECTION.md); the glyph vocabulary is in
[`ICONS.md`](ICONS.md); the map-lens overlays are in [`LENSES.md`](LENSES.md). This document owns the
*model* — what is knowable, how it is earned, and why.

---

## The core idea

The player is **not omniscient**. They must spend to learn, and read markets to infer what rivals
are doing. Two independent fogs govern this, plus one visibility rule:

| Layer | Owns | Driver | Grain |
|---|---|---|---|
| **Geographic fog** (survey, BL-067) | a body's tile map + deposit bands | the nation maps it from orbit, then prospects it on the ground | per-region (mapped) / per-province (prospected) |
| **Activity fog** (commercial sphere, BL-089) | a body's Unknown/Known/Visible activity tier + coarse market pulse | the player's own trade routes + presence | per-body |
| **Competitor visibility** (BL-068) | what is readable about *rivals* | structural (buildings) vs market (signals) | per-building / per-market |

The two fogs are **independent axes**, deliberately *not* chained: a body can be **Known** (your
commerce reaches it, so you read its market) yet **unsurveyed** (you have no tile map for it), and
vice-versa. They render as two distinct badges on the Solar canvas and must stay visually tellable
apart (the survey badge sits at a body's upper-right; the activity badge at its lower-left).

---

## Geographic fog — the Survey system

Authority for the mechanic: `src/world/survey_system.{hpp,cpp}`; the badge rendering is in
[`SOLAR.md`](SOLAR.md), the region mask in [`PLANETARY.md`](PLANETARY.md).

**Mapping then prospecting is the one route to a body's ground** (Ben, 2026-11-10, NR-1179;
BL-1639 (retire survey probe)). Nothing is bought: no probe is dispatched, and there is no survey fee and
no survey verb. A body is revealed by the nation's own satellites, stations and rovers
(§ Mapping, then prospecting, below).

The player's view of a body, `body_component::survey`, reads one of three phases:

- **`hidden`** — the player knows only the body's *public* facts: type, orbital position, and grid
  size (an astronomy dot). No tiles, no deposits.
- **`scanning`** — the player's nation is mapping and prospecting it. The grid is partitioned into
  square super-cells (`survey_super_cell = 8` tiles); regions are mapped in raster (row-major)
  order, and a tile's terrain is readable iff its region is mapped. Deposits are readable on a tile
  only once its province is prospected. Deterministic — the partition is a pure function of grid
  dimensions; the prospecting draw is seeded (below).
- **`surveyed`** — every region is mapped and every province prospected: the whole tile map and
  deposit profile are readable.

`home_body` (and the star) begin `surveyed`; every other body begins `hidden`. Deposit richness is
revealed at prospecting as a **band** (rich / moderate / sparse); exact amounts confirm once an
extraction site is placed.

The exploration loop: spot a promising body by orbital position and type → put a Survey satellite
over it, or bring it into an Observatory's coverage, to map it → land a rover to
prospect it → decide whether the deposit profile justifies founding a base and building.

### Mapping, then prospecting (Ben, 2026-11-10)

**Off the home world, a survey reveals in two steps, in this order.** Ground is first **mapped**
— its tiles and terrain become readable — and only then **prospected** — its deposit bands become
readable.

- **Mapping is done from orbit**: by a Survey satellite at one of the body's nodes, or by a station
  Observatory with the body in its owner's comms coverage (`../economy/SPACE_ASSETS.md` § Satellites,
  § Comms coverage). It runs region by region, in raster order.
- **Prospecting is done on the ground**: by a **rover** at the body's surface
  (`../economy/SPACE_ASSETS.md`). It prospects mapped ground only, one province at a time, drawn at random.

**The unit of prospecting is the province** (Ben, 2026-12-02; BL-1798 (prospecting rework)).
Provinces are revealed one at a time, each with its resources. Mapping keeps the region as its unit.

**Prospecting comes before founding** (Ben, 2026-12-02: *"founding a permanent base happens after
the prospecting stage"*). A base may be founded only on a fully prospected province
(`../politics/NATIONS.md` § Off-world bases). The Space ledger carries a Prospecting tab
(`ledgers/space.md`).

A body is **surveyed** when it is wholly mapped and every province on it is prospected. Ground that
is mapped but not prospected draws its terrain with its deposits hidden. The home world begins
surveyed, as before.

**The rules of the two steps:**

- **Knowledge is the nation's own.** Mapping and prospecting are recorded per nation and per body:
  what one nation's satellite maps, or its rover prospects, reveals nothing to another. The home
  world is surveyed for every nation; the star is never surveyed.
- **Rates.** A Survey satellite maps **four regions every three months**; a working Observatory maps **two
  regions a month** on each body in its owner's coverage. **A rover prospects one
  province a month**, and **each Survey satellite a nation holds at the body adds one province a
  month** to that nation's rate there (Ben, 2026-12-03; BL-1820 (prospecting pace)). The satellites
  quicken prospecting; they do not replace it: with no rover on the ground the rate is
  nothing. Mapping comes first in the month, so ground
  mapped this month can be prospected in it.
- **Prospecting never runs ahead of mapping.** A province is prospectable once every tile in it is
  mapped; a body with no provinces is partitioned at its first prospect. A prospector with no
  wholly mapped province left to prospect does nothing that month. Prospecting needs no comms coverage: § Comms coverage
  (`../economy/SPACE_ASSETS.md`) gates only what an Observatory maps.
- **A random draw.** The next province prospected is a **seeded uniform draw** among the nation's
  wholly mapped, unprospected provinces on the body (Ben, 2026-12-03): every candidate is equally
  likely, and no landing site orders them. The draw is seeded from the world, the body, the nation,
  the month and how many provinces that nation has prospected there, so a replay draws the same
  provinces in the same order.
- **The player's map.** The player's mapping and prospecting are what its Planetary canvas draws.

---

## Competitor visibility

The intentional intelligence channel — what one nation can learn about another. The single
branch point is `is_player_owned(world, building)` (with `owner_corp_of` behind it,
`src/world/world.{hpp,cpp}`): everything not player-owned is treated uniformly as a rival.

- **Rival buildings are visible on-canvas** — they are physical structures, unambiguously present
  (subject to the *geographic* fog: a rival marker shows only on surveyed regions).
- **Rival internals are private** — production rates and stockpile quantities never appear. A rival
  hover card shows **type and owner only**.
- **That a plant is running, and what it consumes, is observable (Ben, 2026-10-08: "smoke from the
  chimney").** A working plant is visible as working, and which goods it takes in follows from it;
  how much it makes, what it holds and what it earns stay private. The rival scorer reads it as
  evidence of a buyer in that market (`../ai/AI_OPPONENT.md` § 2B, what counts as a bid); the
  player sees the same fact, not more.
- **Construction state is public** (ruled 2026-08-09, NR-090): a rival's under-construction
  buildings render with the same construction dimming as the player's own. Scaffolding is
  externally observable, so a rival's expansion frontier is readable at a glance — deliberate
  counterplay, not a leak. Tick counts / progress detail stay private (the hover card hides them).
- **Market supply/demand aggregates and prices are public** — the deliberate signal. The player
  *infers* rival state from market movement: a rising price in a good a rival is known to extract
  means their output is down, or demand is up elsewhere — not a fact read off a panel.

- **The ownership-class disclosure regime is retired** (Ben, 2026-10-23; `../GLOSSARY.md`
  § Ownership class). It said whether a firm published a monthly return; the return is now the
  nation's (`../GLOSSARY.md` § Monthly return). Whatever of it is published is published exact,
  never banded — a **disclosure regime, not a hole in the fog**. `docs/economy/FINANCE.md`
  § Disclosure owns what a nation publishes.

This rule is what makes decisions interesting rather than trivial: intelligence is *earned by
reasoning over public signals*, not handed over.

### Ships are found, not seen

**A ship is on the map only where its finder's side has found it** (`ledgers/military.md` § Ships on the
map; `../military/MILITARY.md` § Sea). It is the one thing on the ground the survey does not reveal, because
stealth is what a submarine is for. What is found is its class and owner, never its orders or condition.

### The operational fog is unchanged

**Ben, 2026-08-26: operational fog persists.** Retiring the banded standing read was a ruling about
**published financial** information only, and it does not reach any of the rest of this section.
Production rates, stockpile quantities, assigned recipes and workforce dials all stay private; a
rival hover card still shows type and owner only; and the principle above still governs everything
outside a filed return.

The line is worth stating in one sentence, because it is the line every future surface has to find:
**an open book tells you what an owner earned, never how it operates.** A return is an accounting
statement — flows, balance, holding count, book value. It is not a production report, and no
surface may reconstruct one from it.

### The spectator exemption — god view

Both fogs and the competitor rule protect a **competitive relationship**; spectator mode
(BL-409, spectator mode) has no player, so there is nobody being cheated. Under spectate — and
only there — a **god view** flag (BL-408, god view; `ui_state::god_view`, toggled from the system
menu, default off) lifts:

- **This rule's internals redaction**: the rival building hover/Selection cards open their
  Production row (same row, real values) and name the market the building sells into, the rival
  building card gains the read-only Profitability page, and a selected nation's facts column carries
  the full readout (cash, reserve floor, Should-Have buffer, trade points / reserve / manual
  trades, running production).
- **The geographic fog at draw time**: the Planetary canvas renders unsurveyed regions
  through a heavy lock-colour wash — the *tell* — rather than as ordinary ground, so where
  the nations' own blindness sits stays legible while the watcher sees through it. The
  header's `UNSURVEYED / Surveying n/m` suffix stays for the same reason.

The lift is **strictly presentational**: the flag lives in `ui_state`, is read at the draw
call only, and `world/*`, `survey_tile_visible`, `body_activity_visibility` and
`export_corp_blackboard` never see it — the AI stays exactly as visibility-honest as before
(Ben, 2026-08-06: *"No additional information for the AI."*). God view grants **sight,
never hands**: rival controls (Mothball / Dismantle / Auto) stay
disabled under it. With the flag off, every gated surface renders byte-identical to a
played session.

---

## Trade routes — the substrate the activity fog reads

Authority: `trade_route` in `src/world/components.hpp`; `world.trade_routes`; the upsert in
`credit_arrived_convoys` (`src/world/supply_system.cpp`). Fuller economy context in
[`../economy/SUPPLY.md`](../economy/SUPPLY.md).

Convoys are **transient** (auto-dispatched to fill a shortfall, erased on arrival), so they leave no
durable lane for a fog to read. A **`trade_route`** is that durable record: a body-pair lane a
nation's commerce has actually run.

```cpp
struct trade_route { entity_id body_a, body_b, corp; int last_tick, convoy_count; };
```

- Keyed on the **unordered body pair** + owner (the `corp` field; a body may host several markets; all collapse to one
  lane for visibility — `body_of_market` does the resolution).
- **Upserted** when a convoy completes an inter-body lane (`last_tick = ` completion day,
  `++convoy_count`); **one completed convoy establishes** a route. Intra-body lanes record nothing.
- **Never erased.** Aging to "stale" is a *read-time* concern (below), so there is no deletion logic
  and no flicker. Routes are part of the flat-binary serialisation seam, read and written
  symmetrically.
- Recording is done for **every** owner (cheap, and what rival-route intelligence would read); the
  fog reads only the **player's** routes.

---

## Activity fog — the commercial sphere

*The player's trade network is their intelligence network: where your goods flow, the world lights
up.* The fog keeps the spotlight on the player and makes commercial **reach** felt — it is **not** a
corporate-secrecy simulator (that framing was explicitly rejected).

### The per-body tier — a pure function

`body_activity_visibility(const world&, entity_id body, int now_tick, int route_fresh_ticks)` in
`src/world/world.{hpp,cpp}` — derived on demand from routes + live convoys + ownership + tick; no
stored state, nothing serialised.

```cpp
enum class activity_vis : uint8_t { unknown, known_stale, known, visible };
```

- **`visible`** — the player owns a building on the body, **or** a live player convoy is in transit
  on a lane touching it. The current, direct feed. (`home_body` is always visible.)
- **`known`** — a player `trade_route` reaches the body **and** `now − last_tick ≤ route_fresh_ticks`
  (default `route_fresh_ticks_default = 90` days — a calibration constant).
- **`known_stale`** — a player route endpoint exists but traffic has gone cold
  (`now − last_tick > route_fresh_ticks`). Greyed; **never** falls back to `unknown` (mild decay).
- **`unknown`** — none of the above: the public astronomy dot only.

Independent of survey phase: a surveyed-but-unrouted body is still `unknown` for *activity*; an
unsurveyed-but-routed body is `known`. (The read-side needs the current day; `world.current_day_tick`
mirrors it each frame so UI surfaces can age routes without threading the tick everywhere.)

### What each tier reveals

- **Unknown** — type + orbital position only.
- **Known / Visible** — a **coarse market pulse**: the body's *public* market (prices, supply/demand
  aggregates — already public under the competitor rule) plus a busy / steady / quiet activity level
  derived from market throughput. **No** per-building production or stockpiles — those stay private
  / survey-gated.
- **Stale** — the last-seen pulse, greyed with an age.

### Illumination (Solar canvas)

Rendered in `src/ui/solar_system_canvas.cpp` (see [`SOLAR.md`](SOLAR.md) for the chrome table):

- **Activity badge** per body — a concentric "pulse" glyph (`ui::icons::activity`) at the body's
  **lower-left**, coloured by tier (`palette::activity_known` / `_stale` / `_visible`), deliberately
  offset from the survey badge (upper-right) so the two fogs read apart. Unknown and home bodies show
  no badge (home carries its presence halo, BL-085).
- **Corridors** — the player's persistent routes drawn as lit lanes between endpoint bodies (fresh
  routes glow, stale routes fade to grey), so commercial reach is felt on the map. They draw under
  the Supply routes lens ([LENSES.md](LENSES.md) § The space rungs' answers; Ben, 2026-12-03); the
  activity badge carries the commercial fog on the plain canvas.
- **Proximity glimpse** (BL-099, proximity glimpse) — a body a completed player lane merely *passes
  near* — not an endpoint, and with no route of its own — is marked `known_stale`: a faint, decaying
  "peek", the third illumination geometry that completes the endpoint / corridor / proximity trio.
  Sampled once at the convoy's discrete completion tick (`record_proximity_glimpses`, from live
  orbital positions), never a per-frame test, so it cannot flicker with orbital drift; it feeds the
  same lower-left activity badge at the stale tier. A glimpse never rises above `known_stale` (a
  peek, not a data feed) and a body's own route always outranks it. **Sample-and-store** is the
  design because position is not a pure function of tick (`orbital_angle_rad` is mutated), so a
  glimpse could not be reconstructed at a later read: the closest-approach set is sampled at the
  completion tick — when orbits have already advanced for that frame, so the live positions *are*
  the completion-tick positions — and the glimpse tick is stored (`world.body_last_glimpse_tick`);
  the fog reads the stamp and never recomputes geometry. Calibration constants:
  `glimpse_radius_au_default` (0.25 AU) and `glimpse_fresh_ticks_default` (90 ticks).
- **Hover** — the Solar-canvas body tooltip carries a short activity read keyed on
  `body_activity_visibility` (unknown → outside network; known → market pulse; stale → gone cold;
  visible → live lane / presence), wording aligned with the Selection panel's
  `draw_activity_section`; the star is excluded. Pure read, no state.
- **Selection panel** — a body gains a "Commercial activity" section keyed on the tier (unknown →
  "outside your trade network"; known/visible → the market pulse; stale → a greyed note).

### Illumination (Planetary canvas) — the intra-body reach fog

The body-level tier above is a *coarse* per-body read on the Solar canvas. On the **Planetary
surface** the activity fog is a **per-tile** treatment (BL-151/BL-152/BL-154, intra-body reach
fog), rendered in `src/ui/body_surface_canvas.cpp`. It is a *third* visibility axis, independent
of both the survey fog and the body-level tier: it asks "where on **this** body does my commerce
actually reach?" The surface reads as **mostly unknown**, lit only where the player has presence —
so an own-territory home planet still carries fog of war.

- **Semantics (Ben's call):** commercial *reach*, not unknown terrain — the home planet is the
  player's own soil, so "fog" means *where your logistics operate*, not *where the land is unmapped*.
- **Substrate:** live-derived, **no stored state / no save-format change** (intra-body traffic records
  nothing persistent — the Solar fog's `trade_route` substrate is inter-body only).

Three vision layers, all derived VIEW state (`ui_state`, rebuilt each frame by `ui::update_body_vision`
for the active body — never serialised, no feedback into `world/*`). A tile's `vision` is `1` in the
permanent layers, else the moving beam's intensity; the fog wash scales with `1 − vision`, applied over
the lens fill so a fogged region's analytic read dims with it. **Its strength is 20%** at no vision (Ben, 2026-10-10:
*"lighten the fog to 20%, it's too dark"* — it was 50%, which over the darker it3 C-F ground left most of
the map in play near black): unseen ground is washed a fifth of the way toward near-black, enough to
read as unseen without hiding the ground. Survey owns the *unrevealed* tiles.

**The fog's edge is feathered (Ben, 2026-12-21).** Over the baked ground at the hex fill, a tile's
wash is its own at the centre and, at each corner, the mean of the three tiles meeting there, shaded
smoothly between. Lit ground ends in a soft edge across the side it shares with fogged ground, so a
lone unseen tile among seen ones reads as a dimmer hollow, never a dark hex laid on the land. At the
far rungs' coarse fill the fog stays the grid-step rect, where a tile is a few pixels across.

**Roads take the same wash (BL-185, roads under fog).** The lens fill and the road spans go through
a single `fog_dim` (`body_surface_canvas.cpp`), so the fog reads as one uniform wash — a road on an
unreached tile is never the one bright thing on a dark surface. A road edge spans **two** tiles, and
it is fogged by the **max** of the pair's vision — a road is lit if *either* end is reached. Max is
chosen because it is **symmetric**, so the two tiles' halves fog to the same value and the span
stays one continuous weight (the same no-from/to-asymmetry property the road geometry has); and
because reach is a flood outward from where the player operates, so an edge touching a reached
tile is inside that reach rather than one hop past its rim. A junction's centre cap takes the
brightest edge meeting there. Presentation only — no `world/*` change.

- **Permanent building pockets:** a radius-2 flood around each of the player's own building tiles —
  your installations are always visible.
- **Permanent centre → market corridors:** a **3-wide** corridor (the A* path flooded one hop
  to each side) from the **player's centre of operation** (the lowest-id player building tile on the
  body) to each **market centre** the player's nation operates in (the catchment markets of its buildings).
  Your trade spine is always lit.
- **Moving convoy beam:** a live player intra-body convoy lights a **radius-2** beam with a bright
  **head** and a dimming **tail**. `ui_state.convoy_beams` stores each convoy's tile path (from
  `intra_body_path`'s exposed sequence) + progress + speed; the canvas interpolates the head along
  the path by the fraction through the current econ tick (`fmod(sim_now_days, 90)/90`), so it
  **glides smoothly** between monthly steps, and trails a tail one econ tick's travel behind
  (intensity ramping `1 → 0` head → tail). This is the "things are moving" layer; the corridors +
  pockets are the "where I operate" layer.
- **Another nation's convoy (SELECTION.md § The convoy element):** its marker draws only on a tile
  this vision lights, and a press names its owner and how it travels. Its cargo and route stay
  private.

---

## Determinism, serialisation, scope

- Everything here is **deterministic**: the mapping order is a pure function of grid dimensions,
  and the prospecting draw is seeded from the world (§ Mapping, then prospecting); the
  activity tier is a pure function of routes + convoys + ownership + tick + the proximity-glimpse
  stamps (each written once at a discrete completion tick — no per-frame geometry, no reconstruction
  of past positions). No RNG, no Lua, no per-tile data exposed to Lua.
- **Serialisation:** `world.trade_routes` and the proximity-glimpse stamps
  (`world.body_last_glimpse_tick`) are part of the flat-binary seam, read and written symmetrically
  (the world snapshot is BL-536, world snapshot save). Both are held in `world` maps, off
  `body_component` (the `corp_body_pools` rationale), to keep the body's flat-binary layout
  untouched. The player's survey view rides on `body_component`; each nation's mapping and
  prospecting record is `world::survey_knowledge`. The activity tier and the market pulse are
  derived, so they need no persistence.
- **Verification:** headless — `tools/verify/survey_harness.cpp`, `prospecting_harness.cpp`,
  `visibility_harness.cpp`,
  `trade_routes_harness.cpp`, `commercial_fog_harness.cpp` (the last covering the glimpse
  geometry, tier, decay + determinism); visual — the `survey`, `visibility`, `commercial_fog`, and
  `proximity_glimpse` golden scripts under `scripts/verify/`.

## Extensions

- **Rival routes** surfaced to the player — the substrate already records every nation's routes;
  the read is gated on the competitor-visibility rule.
- Per-resource "where is X cheap" inference tooling; a persistent commercial-sphere minimap.
