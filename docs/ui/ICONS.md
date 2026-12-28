# Project Io — Icon Vocabulary

> **Settles:** what the glyph vocabulary is for and what each family of glyph
> means · which conventions every glyph honours and where its colour is decided ·
> where a new glyph goes and which collisions it must avoid · which of doc, header
> contract and code wins when they disagree (`src/ui/icons.*` is the source of
> truth for shape and signature).
> **Not here:** identity colours (`presentation.hpp`) · what a lens shows once its
> glyph is pressed (LENSES) · where markers are drawn (CANVASES, PLANETARY).
> **Confused with:** LENSES.md, PLANETARY.md, design/GLOBAL_STYLE_SHEET.md.

The **icon set** is the project's library of small vector glyphs drawn directly
into ImGui draw lists — the building glyphs in ledgers and cards, the resource
pips in ledgers and strips, the navigation-rail glyphs, and the map-lens buttons.
They are hand-drawn vector primitives (no font, no image atlas) so they stay crisp
at any size and recolour freely.

**The Planetary canvas draws none of the entity or terrain glyphs** (Ben, 2026-10-08, the
sprint 51 visibility pass). Buildings, settlements and the dramatic landforms are baked into
the ground art and rivers are carved into it ([RENDERING.md](RENDERING.md) § Installations,
§ Mountains, rivers and terrain variety), so the building silhouette, the stack ring, the
`+N` badge, the owner emblem tag, the settlement and ruin skylines and the landform glyphs
leave that canvas. They stay in the vocabulary for every surface that still draws them —
ledgers, cards, the hover card, the Selection element — and the Selection element's zoomed
tile neighbourhood draws what the canvas draws, so it shows the baked ground, not the glyphs.

**Source of truth:** the `ui::icons` namespace.
- Declarations + the per-glyph visual contract: [`src/ui/icons.hpp`](../../src/ui/icons.hpp)
- Vector implementations: [`src/ui/icons.cpp`](../../src/ui/icons.cpp)

This document is the *design* reference — what each glyph means, where it is used,
and how colour is decided. When the two disagree, **the header's Doxygen contract
is authoritative for the signature and the code is authoritative for the actual
shape**; this doc should be corrected to match, not the reverse. Identity *colours*
are not defined here — they live in [`presentation.hpp`](../../src/ui/presentation.hpp)
(`presentation_of`, the `palette` namespace). See also
[CANVASES.md](CANVASES.md) (where markers are drawn), [SELECTION.md](SELECTION.md)
(the summaries that reuse swatches), and [LENSES.md](LENSES.md) (the lens glyphs
below feed it).

---

## Shared conventions

Every glyph function shares the same positional prefix; the trailing parameters
are per-glyph (type, tier, and/or colour):

```cpp
void glyph(ImDrawList* dl, ImVec2 centre, float r, /* trailing type/tier/colour per glyph */);
```

- **`dl`** — the draw list to render into (background list for canvases, window
  list for panels).
- **`centre`** — glyph centre in screen pixels. Glyphs are centre-anchored, not
  top-left.
- **`r`** — **half-extent** (think circumradius): the glyph is designed to fit a
  `2r × 2r` box centred on `centre`. Callers pass the radius, not the diameter.
- **colour** — either a caller-supplied `ImU32`, or *derived* (the `resource`
  glyph pulls its colour from `presentation_of`). See the catalogue for which.
- **trailing parameters** — most glyphs take a single colour; the multi-parameter
  cases are `building` (a `building_type` + a `resource_type` identity, § 1c, +
  `fill`), `settlement` (a `tier` + `colour`), `landform` (a
  `terrain_landform` + `colour`), `stat` (a `stat_glyph` + `colour`, § 2c) and `stack_ring` (an ARRAY of colours + a count —
  the one glyph whose colour parameter is plural, because it draws one mark per
  member of a set).

Two settled visual sub-conventions (2026-06-15):

- **Every canvas-placed filled marker carries the dark outline** (`IM_COL32(20, 22, 28, 255)`,
  the file-local `outline`) so it reads on any terrain colour — this covers the whole entity-marker
  family (`building`). The resource **pip** is the single documented exception: as a
  strip/swatch/deposit glyph it stays **outline-less**.
- **`colour` means fill or stroke per family, fixed:** the filled families
  (`building`, `country`, `corporation`, resource `pip`, `settlement`, `industry`) treat
  `colour` as the **fill**; the stroke families (`supply`, `convoy`, `market`, `ledger`,
  `placeholder`, `stack_ring`, resource-**lens**) treat it as the **stroke** line colour
  and have no fill;
  `hq` and `activity` span both — the one `colour` fills the core *and* strokes the ring.

---

## Catalogue

Glyphs fall into three families by role.

### 1. Entity markers — drawn on the canvases

| Glyph | Function | Shape | Colour | Drawn for / where |
|---|---|---|---|---|
| **Extraction site** | `building(…, extraction_site, identity, fill)` | Faceted ore/mineral silhouette + outline — an angular eight-sided crystal chunk (wider than tall, corner-cut facets), distinct from the regular gem-diamond pip and the port triangle. The generic fallback when `identity` names no bespoke shape (see § 1c) | Caller `fill` | Building marker, Planetary canvas |
| **Processing facility** | `building(…, processing_facility, identity, fill)` | Filled square + outline. The generic fallback when `identity` names no bespoke shape (see § 1c) | Caller `fill` | Building marker, Planetary canvas |
| **Port** | `building(…, port, identity, fill)` | Filled upward triangle + outline (`identity` ignored) | Caller `fill` | Building marker, Planetary canvas |
| **Marketplace** | `building(…, planetary_marketplace, identity, fill)` | Market stall — a filled awning (a trapezoid flaring out over its counter) on a narrower filled stall block, both outlined, with one dark counter line across the block (`identity` ignored). The flared awning is the silhouette no other marker has, so it never reads as the port's triangle, the hub's hexagon, the shield's point or the processing square | Caller `fill` | Building marker, Planetary canvas; build-front-door row |
| **Truck depot** | `building(…, inland_logistics_hub, identity, fill)` | Filled flat-top hexagon + outline with a small dark hub dot at the centre — a six-sided network-node silhouette (BL-149, truck depot), distinct from the launchpad/none circle and the port triangle | Caller `fill` | Building marker, Planetary canvas; build-front-door row |
| **Military base** | `building(…, military_base, identity, fill)` | Filled shield + outline — flat top, shoulders tapering to a bottom point (BL-325, military base); the martial building, **filled** like every building glyph, so it never reads as the port's upward triangle or the hub's hexagon | Caller `fill` | Building marker, Planetary canvas; build-front-door row |
| **Bunker** | `building(…, bunker, identity, fill)` → `shield(…, fill)` | The military base's **shield**, borrowed until a glyph of its own is drawn; told apart by its concrete identity colour (`building_kind_colour`) | Caller `fill` | Building marker; build-front-door row |
| **Airbase** | `building(…, airbase, identity, fill)` → `aircraft(…, fill)` | The **aircraft** — a top-down silhouette, nose up: a narrow fuselage, swept main wings and a small tailplane, filled and outlined dark on its outside edge only (each convex part is outlined, then every part filled over every outline). The one building glyph with wings, so it never reads as the military base's shield it once borrowed (MILITARY.md § Air: the airbase is its own building). Identity colour ultramarine (`building_kind_colour`), clear of the hover blue and the university's periwinkle | Caller `fill` | Building marker; build-front-door row; the air designer's placeholder image, large |
| **Building (none/other)** | `building(…, none, identity, fill)` | Filled circle (dot) — also the fallback for `launchpad` | Caller `fill` | Fallback building marker |
| **Resource pip** | `resource(…, res)` | Filled diamond (no outline) | **Derived** — `presentation_of(res).colour` | Resource strips, deposit markers |
| **Under construction** | `under_construction(…, colour)` | Crane silhouette — a mast, an angled boom, a back-stay brace, and a short hook line, four strokes with the same shadow-then-colour pass as `convoy`; stroke-only (BL-327, construction glyph), echoing the landform family's "not yet installed" convention — a filled glyph would claim the site already IS its type, and a desaturated silhouette reads as "faded", not "being built" | Caller `colour` | Off the Planetary canvas, which bakes a site under construction as scaffolding (RENDERING.md § Installations); kept for surfaces that name a site in a row or card |
| **Construct** | `construct(…, colour)` | A hammer — a filled square head and one stroked handle, filled like the chrome's press glyphs rather than stroke-only, since it names an action, not a site | Caller `colour` (the button's text colour) | The Construct press everywhere a build is opened or started: the Selection element's Construct action and the Site Finder's Construct press (Ben, 2026-11-22: "a hammer the same as the construction button in the selection element") |
| **Convoy** | `convoy(…, colour)` | Rightward chevron (→) — two stroke lines meeting at a right point (goods in transit); points *right*, distinct from the filled port triangle | Caller stroke | Supply-lens on-canvas convoy marker — drawn on tiles a player convoy passes through, Planetary canvas |
| **Unit** | `unit_counter(…, fill, count, hp, readiness, show_bars, hovered)` | A counter, not a figure (BL-1425; MILITARY.md § Land — on the canvas): a dark plate 2.2r wide and 1.5r tall, the owner's colour as a band down its left edge, the number of units on the tile in the middle, and — when `show_bars` — two VERTICAL bars at the right edge, each filling bottom-up: HP (`palette::unit_hp`, green, men over establishment) then readiness (`palette::unit_readiness`, orange) (Ben, 2026-10-27). The count prints only where it can be read, shrinking to its slot. `hovered` rings the plate just outside its edge in `palette::hover`. `unit_marker` (the humanoid silhouette) is off the canvas, and the unit card keeps its own `glyph_soldier` | Caller `fill` (the owning nation's identity colour); bar colours from `palette` | Drawn once per (tile, owner) on the Planetary canvas, within the hex below its centre (ur = 0.36 r), side by side when owners share a tile. Bars for the player's own units, and for a rival's once every unit of it is seen - beside one of the player's units, in a battle with them, or by recon (Ben, 2026-11-28; `ledgers/military.md` § The stat grid); unseen, none (BL-068). Hit-tested AHEAD of building, so a unit standing on a built tile is reachable on the first click; ringed while it is what the pointer resolves to. The Selection band's unit group element draws the same counter, large, in its left quarter |
| **Ship** | `ship(…, cls, colour)` | A ship in **profile**, bow to the right, one silhouette per class: a low rounded hull with a sail and periscope (submarine); a thin pointed hull, one small house and a mast (destroyer); a heavy hull, a stepped house and guns fore and aft (capital ship); a flat hull, a cargo box and a bridge (transport). In profile where the aircraft is top-down, because a ship's class reads in its upperworks | Caller `colour` | The ship marker; the ship card's header; the ship designer's placeholder image, large |
| **Ship marker** | `ship_marker(…, cls, fill, count, hovered)` | A **diamond** dark plate ringed in the owner's colour with the class's silhouette on it; `count` (> 1) prints as a badge at its lower right; `hovered` rings it in `palette::hover`. A diamond where the land counter is square and the wing marker round, so the three domains never read alike | Caller `fill` (the owning nation's identity colour) | Drawn once per water tile holding a ship the player can see, at the hex's centre. Hit-tested ahead of the ground; a press selects a ship and a repeat press walks the ships there |
| **Closed port** | `closed_port_mark(…)` | A no-entry sign: a red ring with a bar across, on a dark disc. Red is its meaning, so it takes no caller colour | Fixed | Upper left of the hex of a port under blockade |
| **Taken cargo** | `interception_mark(…, colour)` | A cross in a ring on a dark disc | Caller `colour`: `palette::air_refused` for the player's cargo lost, `palette::selection` for one the player took | Lower right of the hex, for the few ticks after a convoy is cut or raided there (`../economy/LOGISTICS.md` § 7) |
| **Air wing** | `wing_marker(…, fill, count, hovered)` | A **round** dark plate ringed in the owner's colour with the aircraft on it in that colour; `count` (> 1) prints as a badge at its lower right; `hovered` rings it in `palette::hover`. Round where the land counter is square, because a wing is based, not standing (MILITARY.md § Air: it never stands on a tile) | Caller `fill` (the owning nation's identity colour) | Drawn once per airbase tile on the Planetary canvas, at the hex's upper right (clear of the land counter below the centre and of the battle glyph on its edges), for the player's own wings. Hit-tested ahead of building; a press selects a wing and a repeat press walks the wings based there. Ringed while selected or hovered. The wing card's header draws the bare `aircraft` |
| **Satellite** | `satellite_marker(…, fill, in_transit)` | A **round** dark plate ringed in the owner's colour, a short solar wing out of each side, and a dish (a feed dot under two signal arcs) on the plate in that colour. The wings keep it apart from the air wing's plain round plate. `in_transit` draws ring, wings and mark at half alpha | Caller `fill` (the owning nation's identity colour) | The Circumplanetary canvas, at the orbital node it occupies (CIRCUMPLANETARY.md § Orbital nodes and what sits at them); at its destination while in transit |
| **Station** | `station_marker(…, fill, in_transit)` | A filled **square** core with a dark hatch, on a truss running out to a solar panel at each side, all outlined dark. Square-cored and larger, so it never reads as a satellite; the caller sizes r by the station's grid | Caller `fill` (the owning nation's identity colour) | The Circumplanetary canvas, at the station's node |
| **Space fleet** | `space_fleet_marker(…, hull, fill, count, in_transit)` | A **pointed hull** — a kite, nose up — filled in the owner's colour on a dark outline, carrying the lead unit's hull mark in the outline colour: Tug a claw arc, Frigate one stripe, Cruiser two. `count` (> 1) prints as a badge at its lower right; `in_transit` draws the hull at half alpha. Pointed where the satellite is round and the station square, so the three never read alike | Caller `fill` (the owning nation's identity colour) | The Circumplanetary canvas, one per nation per node, and on its transit segment at its share; the Solar canvas, one per nation per body, and on an inter-body segment (CIRCUMPLANETARY.md, SOLAR.md) |
| **Debris** | `debris(…, colour)` | Three small angular shards around the centre, filled and outlined dark. Holds at r = 4 px | Caller — `palette::space_debris` (rust-grey) | Beside an orbital node holding debris, Circumplanetary canvas; the caller sizes r by the level |
| **Storm bolt** | `storm_bolt(…, colour)` | A zig-zag lightning bolt, two filled halves on a dark outline | Caller — `palette::space_storm` (storm yellow) | At the upper right of a satellite the month's solar storm darkens, or a station whose modules it stops, Circumplanetary canvas (EVENTS.md § Solar storms) |
| **Settlement** | `settlement(…, tier, colour)` | Tiered skyline — 1–5 filled towers (count = `tier`, clamped) on a baseline + per-tower outline, the middle tallest, heights tapering to the edges; an outpost reads as a lone tower, a metropolis as a dense cluster | Caller `colour` — civic-neutral `palette::settlement` (parchment) under every lens; ownership is carried by the national border band (PLANETARY.md § The national border band), never by the marker's colour, so the host-nation tint has no live gate now that the Country lens is retired | Population-centre glyph off the Planetary canvas, which bakes settlements as structures (RENDERING.md § Installations) |
| **Settlement (razed)** | `settlement_razed(…, colour)` | Ruin — two hollow, outline-only tower shells of unequal height on a faint rubble baseline; no fill (the skyline's silhouette with the life taken out) | Caller `colour`, dimmed inside the glyph so every ruin reads identically | Razed population centre (BL-624) off the Planetary canvas, which bakes a ruin (RENDERING.md § Installations) |
| **Unknown** | `unknown(…, colour)` | Question mark — a top hook arc, a short stem, and a dot | Caller stroke (dimmed) | Survey badge for an **unsurveyed** body, Solar canvas (BL-067, survey) |
| **Survey badge** | `survey_badge(…, colour)` | Magnifying glass — a lens circle with a diagonal handle (scan motif) | Caller stroke | Survey badge for an **in-progress** survey, Solar canvas; the canvas overlays a `k∕N` region count |
| **HQ** | `hq(…, colour)` | Ringed eight-point star — a diamond overlaid with an axis-aligned square, enclosed by a ring, with a dark centre dot so it reads against a same-colour ownership fill | Caller `colour` | **Unassigned — no caller.** It marked a corporation's seat; the HQ retired with the corporation (Ben, 2026-10-23; `../GLOSSARY.md` § Headquarters), and the Seat screen picks a nation. Never drawn on the Planetary canvas (Ben, 2026-10-10: "We should remove the HQ glyph and market center glyphs") |
| **Capital** | `capital(…, colour)` | Filled **five-point star**, point up, inner vertices at 0.45 r, with the family's dark outline (stroke 0.12 r, at least 1 px). Five points and filled keep it apart from the retired `hq` (an eight-point star in a ring) and from every building silhouette; the outline carries it on any ground | Caller fill — the nation's identity colour (`palette::nation_colour`) | Every nation's capital tile on the Planetary canvas (Ben, 2026-10-25), on the plain canvas and every lens but Resource, Continent and Population; the caller draws each over a pale `capital` 1.22× its size (a casing that follows the star, not a plate) and the player's at 1.3× inside a pale ring (PLANETARY.md § The capital star) |
| **Pin** | `pin(…, colour)` | A **pushpin** leaning right: a filled round head (0.42 r) up and right of centre, a short collar bar square to the needle under it, and one needle stroke down-left to the point (stroke 0.14 r, at least 1 px) | Caller fill and stroke — `palette::pinned` while its subject is pinned, a muted grey otherwise | The pin toggle at the Selection band's top-right corner, and the badge on every player pin card in the pinned-items panel (LAYOUT.md § Pinned items) |
| **Corp emblem** | `corp_emblem(…, shape, fill)` | One of six geometric primitives (circle / square / triangle / diamond / hexagon / pentagon) chosen by `shape`; names *whose* an entity is, not *what* it is | Caller `fill` — the owner's identity colour | **Unassigned — no caller.** Its corporation subject retired (Ben, 2026-10-23), and it is not re-keyed to the nation: a nation carries no emblem until one is designed (Ben, 2026-10-26; PROFILE.md). The canvas building tag already retired (PLANETARY.md § Building markers) |
| **Activity** | `activity(…, colour)` | Concentric pulse — a filled core ringed by a signal ring (commercial-beacon motif; deliberately distinct from the survey magnifier and the unknown "?") | Caller `colour` — per activity tier (`palette::activity_known` / `activity_stale` / `activity_visible`) | Commercial-activity fog badge, Solar canvas — lower-left of the body, offset from the survey badge's upper-right so the two fogs read apart (BL-089, commercial fog; see [DISCOVERY.md](DISCOVERY.md)) |
| **Value mark** | `value_mark(…, colour)` | Single filled dot | Caller fill — the caller's red→green ramp sample (`ryg_colour`) | Per-tile magnitude mark for the Workforce (Population) and Opportunity lenses (BL-135, lens value marks): drawn on every buildable tile while either lens is active, in place of a full-tile tint and, on occupied tiles, of the building glyph. See LENSES.md § Population / § Opportunity |
| **Rail line** | `rail_line(…, colour)` | Two parallel diagonal rails crossed by sleepers — the line, distinct from the railway station's hub node | Caller stroke | The Railroad row of the Road fold in the Selection element's building list (BL-1255, rail construction) |
| **No-logistics flag** | `no_logistics(…, colour)` | The Logistics lens's **truck** (`throughput`) at 0.8 r, struck by **one** diagonal, lower-left to upper-right, drawn dark under-stroke then colour like `convoy`'s strokes. One strike, never two: an X is the chrome's close affordance (§ Settled collisions). The truck makes it read as *logistics* with no decoding; the strike says *none operating here* | Caller — `palette::site_no_logistics` (amber) | The placement lens (LENSES.md § The placement lens): on every site the chosen building could take that no Logistic Point source reaches, at a drawn radius of 8 px or more; and the site ledger's LP column and caption (`ledgers/construction.md` § The site ledger), Ben 2026-10-25 |
| **Battle** | `battle(…, colour)` | Two crossed blades, each a stroked shaft with a short cross-guard bar near its base, meeting at the centre. Deliberately **not** a bare X: the X is already the "close this" affordance throughout the chrome, and a mark meaning *a fight is here* must never read as a button meaning *dismiss this*. Stroke-only — a battle is an event on the ground, not a thing installed on it | Caller stroke | Drawn once per live battle at the **midpoint of the edge between the attacking stack's tile and the defended tile** (Ben, 2026-11-25; SELECTION.md § The battle element), Planetary canvas (BL-469, battle marker). A press opens the battle viewer. One mark per fight, so scattering it across every participating tile would say the opposite |
| **Stack ring** | `stack_ring(…, kind_colours, kinds)` | A **segmented circle** inset to 0.76 r — one arc per building KIND on the tile, separated by a gap of 20 % of each segment's slot, each arc drawn as a dark under-stroke then the kind's colour (the `convoy` / `under_construction` shadow-then-colour idiom applied to an arc). Read **clockwise from the top**: the 12 o'clock segment is the dominant kind, the one the centre glyph depicts. Draws nothing below two kinds | Caller-supplied array, dominant **first** — sourced from `palette::building_kind_colour` | Retired from the Planetary canvas (PLANETARY.md § Building markers): a stacked tile stands a cluster of structures instead. Kept for any small-space surface that names a tile's building kinds |
| **Stack-count badge** | inlined in `body_surface_canvas.cpp` (no shared `icons::` helper) | A dark-filled circle carrying `+N` text (N = additional buildings/units beyond the first) — the same k/N text-overlay idiom the Solar-canvas survey badge uses for region progress, not a new glyph shape | Fixed light text on a dark disc, no owner tint | On a built tile carrying more than one building (BL-367, stacked tiles), staggered lower-right past the owner-identity tag (which also sits lower-right) so the two never overlap. Only the dominant (lowest-id) building's silhouette draws. The badge answers HOW MANY; the **stack ring** above it answers WHICH KINDS, and the two compose — a tile holding three extraction sites is one kind standing three times, so it draws `+2` and no ring at all. BL-575 reuses the SAME inline idiom, independently, for the unit marker's own group count (N = additional units of that owner in the province beyond the first) |
| **Build-progress ring** | inlined in `body_surface_canvas.cpp` (no shared `icons::` helper) | A dark disc under a grey track circle, with an arc stroked over the track **clockwise from twelve o'clock** for the share of the build done — the same arc-from-the-top reading the stack ring uses, one arc rather than segments. Radius 0.42 of the drawn hex, 5-13 px | `construction_status_colour` of the month's rate: green on schedule, amber stretched, red paused | Over each of the player's own sites under construction on the Planetary canvas, at a drawn hex radius of 5 px or more, under any lens (`ledgers/construction.md` § The progress circle and the site card, Ben 2026-10-26). Pointing at it opens the site card. The fill is days built over days total, never credits |

Where the **building** glyph is drawn, its `fill` encodes the *owning nation* — always the
nation whose ground the building stands on (Ben, 2026-10-23) — so the silhouette reads the
building **type** and the fill reads **who owns it**.

**It draws over live ground, on no backing of its own** (BL-596, buildings over the hex).
The tile keeps its terrain hue, texture, relief and lens wash under and around the glyph,
so legibility is the glyph's own job: a pale owner-tinted fill inside the filled family's
dark outline, a pair that is self-balancing across a palette running from near-white ice
to near-black forest. **When a glyph proves illegible over some terrain, the fix is in the
glyph** — its weight, or an outline/halo on the stroke itself — never a plate reinstated
behind it. See [PLANETARY.md](PLANETARY.md) § Building markers.

### 1b. Landform glyphs — terrain shape, off the Planetary canvas

The Planetary canvas bakes these forms into the ground instead (§ above); the glyphs remain
for any surface that names a landform in a small space.

A family apart from the entity markers above: these say what the tile *is*, not what is
*on* it. Accordingly they are **stroke-only** and none carries the filled family's dark
`outline` — a filled silhouette would read as "something is installed here", which is the
one thing a landform is not. One entry point, `landform(…, terrain_landform, colour)`,
dispatching by landform. The channel model is BL-231 (landform channels); the bridged
runs are BL-232 (bridged runs).

| Glyph | Function | Shape | Colour | Drawn for / where |
|---|---|---|---|---|
| **Mountain** | `landform(…, mountain, colour)` | Twin peaks sharing a saddle, open at the feet — no baseline, which is what separates it from the *filled* port triangle and the production up-triangle (both sit **on** a line) | Caller stroke — `ui::contrast_ink(fill)` | A surface naming a landform in a small space — not the Planetary canvas or the Selection neighbourhood, which show the baked form |
| **Canyon** | `landform(…, canyon, colour)` | Two level rim shoulders split by a narrow incision cutting below them; the gorge is the **gap**, and the level rims distinguish it from the Continent lens's diagonal seam | Caller stroke | As above |
| **Crater** | `landform(…, crater, colour)` | A flattened bowl — a wide, low ellipse with a raised near rim arc inside its lower half. The squashed aspect is load-bearing: it is deliberately **not** concentric circles (the `activity` pulse) nor a circle-plus-cross (the retired market-centre mark) | Caller stroke | As above |
| **Rift** | `landform(…, rift, colour)` | A single jagged fissure running top to bottom — the only zigzag in the vocabulary, so it cannot be read as a chevron (which meets at one point) or as the canyon's paired rims | Caller stroke | As above |

**Contiguous runs are bridged into one marker** — the span idiom below was the canvas's; the
canvas now bakes a run as one relief form by the same half-edge rule (RENDERING.md § Mountains,
rivers and terrain variety), and no surface draws a span. A tile with a same-landform cardinal
neighbour draws `landform_span(…)` toward each such neighbour instead of its centred glyph —
this tile's half of the shared edge, from centre to edge-midpoint, so the neighbour's half
meets it exactly and a run reads as **one** feature. This is the road span/symmetry idiom
(BL-172, road rendering) reused wholesale, including its survey-fog behaviour (a masked
neighbour draws nothing) and its centre-cap role, which the lone tile's centred glyph plays.

| Span | Shape | Echoes |
|---|---|---|
| **Mountain** | One peak per half-edge, all deflecting to the canonical side — a tile-to-tile span reads as two summits, a three-tile run as four | the twin-peak glyph |
| **Rift** | A jagged crack crossing its own axis at higher frequency, thinner stroke — the only span that crosses its axis, so it never reads as a ridge | the fissure glyph |
| **Canyon** | Two straight parallel rims with the gorge between | the paired-rim glyph |

**Crater never spans** — a basin is a blob, not a line, and its bowl glyph already says so.
Two constraints the implementation encodes: the waveform's perpendicular is **canonicalised**
rather than derived from the direction of travel, or the two halves of one span would deflect to
opposite sides and meet in a kink; and roads use this exact geometry in warm tan, so the spans
must stay non-smooth and take the contrasting ink or the map gains two look-alike span families.

The mountain profile is **one peak per half-edge**, not two: at four per span the teeth are
fine enough that a cluster reads as a jagged **outline** rather than a ridge — the one thing
bridging exists to fix.

**Plains, highland and valley draw nothing.** They are the common ground — plains and
valley alone measure ~95 % of land tiles (`world_audit` § S3) — and are carried by the
**relief tint** (`ui::landform_relief`), not by a glyph. Putting an icon on nearly every
tile would be far denser than any other glyph family and would fight the building
silhouette for the hex centre. See [PLANETARY.md](PLANETARY.md) § Terrain channels for the
two-channel split and why the relief composites *after* the lens tints.

Because the terrain palette spans near-white ice to dark forest, and any lens may
composite over it, these glyphs take their stroke from `ui::contrast_ink(fill)` — chosen
by the finished fill's luminance — rather than a fixed colour that would vanish somewhere
in that range.

### 1c. Named-building identity glyphs

`building(…, extraction_site | processing_facility, identity, fill)` takes a fourth
parameter — `resource_type identity` — that dispatches to a bespoke shape for the
**named** ancient buildings the Build door shows (BL-429, named buildings): an
extraction site's `identity` is its target resource, a processing facility's is its
recipe's **primary output** (`primary_output_resource`, `recipe_registry.hpp`).
Anything `identity` names with no bespoke shape below falls through: an extraction site to
the generic ore-chunk, a processing facility to its product's **item glyph** (§ 2b) in the
building's colour, so no works draws a blank block (Ben, 2026-12-03) — always safe to pass.
The power plants (oil, coal, wind) share the power glyph; the arms, hull and parts works each
draw their own product. Only a processing facility naming no product falls back to the square.

**Two or more named buildings that reach the same resource share one glyph, by
design.** The glyph identifies WHAT a site makes or works, not which specific
recipe — the same way two Iron Mines on different tiles share one glyph
regardless of tile. So the Charcoal Burner and the Peat Kiln (both `-> charcoal`)
read the same, as do the Potter & Weaver and the Glassworks (both
`-> trade_goods_misc`), and Smithy/Miller share their glyph with the industrial
Smelter/Food Processor — it genuinely is the same steel, the same rations.

| Named building(s) | Resource key | Shape |
|---|---|---|
| Quarry | `stone` | An irregular five-sided boulder — taller and more asymmetric than the generic ore-chunk crystal |
| Woodcutter's Camp | `timber` | Two crossed logs with round end-caps — the only X silhouette in the building family |
| Sand Pit | `sand` | A low, wide dune with three grain dots above the crest |
| Clay Pit | `clay` | A narrow-necked raw vessel — a plain rim, unlike the tied goods bundle below |
| Peat Cutting | `peat` | Three stacked, alternately-offset turf bricks |
| Iron Mine | `iron_ore` | Crossed pick handles with small wedge heads |
| Copper Mine | `copper_ore` | A pointy-top hexagon nugget — the truck depot glyph's hexagon rotated 30° with its centre dot removed |
| Water Extractor | `water` | A teardrop — a pointed cap over a rounded base, the only rounded-and-pointed silhouette |
| Farm, Fishing Wharf | `agricultural_produce` | Three stalks fanning from a base point, each capped with a grain-head dot. Farm and Fishing Wharf (BL-168, fishing wharf) share the glyph — they work the same resource, distinguished by placement, not by what they visibly produce |
| Charcoal Burner, Peat Kiln | `charcoal` | A squat earthen mound with a smoke vent — the only dome silhouette |
| Bloomery | `iron_blooms` | A cluster of three rough lumps |
| Smithy (+ the industrial Smelter) | `steel` | A flat trapezoid ingot bar |
| Potter & Weaver, Glassworks | `trade_goods_misc` | A cinched sack — round body, tied neck |
| Miller (+ the industrial Food Processor) | `food_rations` | A rounded, strapped ration pack — two binding lines across a loaf shape |
| *(extraction target, no named building)* | `hides` | A raw hide stretched on a frame — a squat, irregular quadrilateral with four short peg lines at its corners |
| *(extraction target, no named building)* | `fibre` | A bundle of reed/flax stalks gathered and tied at the base — converging lines with a cinch band, distinct from the Farm's fanning grain-headed stalks |
| Tannery | `leather` | The cured counterpart of the raw hide glyph — a smoother, rounder silhouette with a single fold crease, no peg lines |
| Weaver | `cloth` | Three stacked fabric folds — a zigzag ribbon read as draped cloth |
| Shipwright | `rigging` | A coiled rope — two concentric rings sharing a gap, with a free end trailing out from the outer ring |

The remaining `k_extractable` targets outside the ancient roster's names — coal,
petroleum, silica, rare-earth ore, iron-nickel ore, platinum-group metals,
regolith — fall through to the generic ore-chunk: `extraction_building_name()`
(`selection_panel.cpp`) gives them a text name without a matching glyph (NR-239).

**Centre works** (BL-1776) draws the settlement it raises: a two-tower skyline with an
up-chevron over it.

### 2. UI-affordance glyphs — drawn in chrome

| Glyph | Function | Shape | Colour | Used by |
|---|---|---|---|---|
| **Ledger** | `ledger(…, colour)` | Ruled-table outline (box + two rules) | Caller stroke | Nav rail slot 2 (Budget) |
| **Placeholder** | `placeholder(…, colour)` | Hollow rounded square | Caller stroke | Nav rail — fallback only; **no slot draws it** (see the legibility rule below) |
| **History** | `history(…, colour)` | Hourglass — a down-taper over an up-taper meeting at a centre waist, both ends capped; the *meeting* is what distinguishes it from the scarcity and production single triangles | Caller stroke | Nav rail slot 10 (History). Its own glyph, not a second `ledger`, which would make slot 10 indistinguishable from slot 2 (Budget) |
| **Research** | `research(…, colour)` | Branching tree — a stem rising to a fork, then two diagonals out to filled terminal nodes; the only branching glyph in the vocabulary | Caller stroke | Nav rail slot 4 (Research) |
| **Strategy** | `strategy(…, colour)` | Pennant on a pole — a vertical staff with a filled right-triangle flag at its head; the flag hangs off the staff top rather than resting on a baseline, so it stays clear of the production up-triangle | Caller stroke + fill | Nav rail slot 7 (Corp. Strategy) — **reserved slot**, drawn dim; borrowed lit by slot 12 (AI decisions), whose subject is exactly the strategic decision slot 7 is reserved for |
| **Diplomacy** | `diplomacy(…, colour)` | Two overlapping circle outlines — a two-parties-meeting motif; the overlap is the point, so it never reads as a single circle or the concentric activity pulse | Caller stroke | Nav rail slot 8 (Diplomacy) |
| **Satellite** | `satellite(…, colour)` | A small filled square body on a boom between two outlined solar-panel wings, each wing split by one cell line, the whole figure tilted 30 degrees. The tilt keeps it clear of the level market bars and the hourglass; the outlined wings with a filled centre keep it clear of the two-circle diplomacy mark | Caller stroke + fill | Nav rail slot 9 (Space; `ledgers/space.md`) — the thing the ledger launches |
| **Readout** | `readout(…, colour)` | A left axis stroke with three left-anchored horizontal tally bars of descending length — "counts compared". The axis anchor keeps it distinct from the supply route pair and the resource strata (both anchorless); the horizontal bars keep it clear of the market lens's vertical ones | Caller stroke + fill | Nav rail slot 13 (Strategy readout, BL-411, emergent strategy readout) — the feed's aggregate companion; its own glyph rather than a second borrow of `strategy`, since slot 12 already lights that pennant and two lit slots must not share a silhouette |
| **Contract** | `contract(…, colour)` | A page with its top-right corner cut off (a dog-ear fold) plus a short check mark near the bottom — a signed-document motif. The fold distinguishes it from `ledger` (a plain ruled box, no fold); the rectangle baseline distinguishes it from `history`'s hourglass | Caller stroke | **Unassigned — no caller.** It drew the Contracts ledger's rail slot; the mercenary contract is retired (`../economy/CONTRACTS.md`) and the slot with it. Kept in the vocabulary because the shape is still the right one for a signed promise, and procurement — the live buy side — has no surface of its own |
| **Recruit theatres** | land `helmet(…, colour)` · air `aircraft(…, colour)` · sea `anchor(…, colour)` | One glyph per theatre, at r = 6: the **helmet** (Ben, 2026-11-02) — a filled dome taller than it is round, over a brim a little wider, a thin chin strap hanging from the brim — the **aircraft** (§ 1, Airbase) and the **anchor** — a small ring at the head, a vertical shank, a crossbar stock beneath the ring, and arms curving up from the shank's foot to two short flukes, stroke-only. The anchor is the one stroke-only figure of the three, and nothing else in the vocabulary is anchored on a ring | Caller stroke / fill — `palette::text_secondary`, `palette::selection` while hovered | The header's recruit readouts, land / air / sea at its top right (HEADER.md § Contents, Recruits), each glyph followed by its numbers with a thin bar beneath; at the fit ladder's last step the glyph and bar stand alone |
| **Acquisition** | `acquisition(…, colour)` | Two OUTLINED squares of different sizes with a short arrow running from the small one INTO the large one, its head ending *inside* the acquirer rather than on its edge — "one firm absorbed whole". The PAIR is the silhouette: no other rail slot draws two boxes, which is what keeps it clear of `corporation` (one *filled* square with a centred dot), `ledger` (one ruled box) and `industry` (the factory). The arrow gives the pair a direction, because a buyout has a buyer and a target and a symmetric pair would read as a merger — which the model does not have. **The head must end inside the large square**: the first draft put it on the outline and the stroke swallowed it at rail radius, collapsing the glyph into one blob near enough to the corporation seal to be the very collision this catalogue exists to prevent | Caller stroke | **Unassigned — no caller.** It drew rail slot 5, the Acquisitions ledger, which retired with the buyout (Ben, 2026-10-23); the slot itself left the rail (Ben, 2026-10-24) |
| **Coin** | `coin(…, colour)` | A stroked circle with a short vertical bar through its centre, the bar overrunning the rim top and bottom — a struck coin, money. The overrun bar keeps it clear of the activity pulse's plain rings and the market's circle-and-cross | Caller stroke | Tooltip `{cr}` token (TOOLTIP.md § The symbols) |
| **Clock** | `clock(…, colour)` | A stroked circle with two hands from the centre, one to twelve o'clock and a shorter one to three — time, a duration. Hands, not ticks, keep it clear of the soft-attack reticle | Caller stroke | Tooltip `{t}` token (TOOLTIP.md § The symbols) |
| **Tech trees** | Production `tree_production(…, colour)` · Network `tree_network(…, colour)` · Military `tree_state(…, colour)` | One glyph per tree of an age's tech tree, straight lines and hard angles only (STYLE.md's L3 rule). **Production**: a hex nut — a flat-topped hexagon outline around a square bore, the machined part. **Network**: three filled square nodes at a triangle's corners, joined edge to edge. **State**: a triangular pediment over three columns on a stepped base. The squared nodes keep Network clear of `research`'s round terminals; the pediment's columns keep State clear of `industry`'s filled sawtooth factory, and the stroke-only nut keeps Production off it too. A node on no tree (a joint) draws `research` | Caller stroke — `style::ink` | The tech card (STYLE.md § 7): the glyph in its amber-outlined square beside the node's name. One mark per **tree**, not per branch: the tech card names the branch in text |

The rail's other slots borrow lens and marker glyphs: slot 1 (Nation overview) draws
`corporation`, slot 3 (Construction) `industry`, slot 5 (Market Ledger) `market`, slot 6 (Convoys) `convoy`,
slot 11 (Generation Ledger) `continent` — see MENU.md.

**A Convoys ledger draws `convoy`, which already exists** (§ 1, entity markers). Convoys leaving
the Market ledger for a surface of their own (Ben, 2026-08-29) therefore needs no new rail glyph —
the marker the canvas already draws for cargo in transit is the slot's silhouette, which is the
pairing this catalogue prefers wherever a slot has a canvas twin. Its rail position is a MENU.md
curation question and not an icon one.

### 2b. The item glyph — one shape per good

**One glyph per good, the full set (Ben, 2026-11-05, overturning the four track silhouettes of
2026-08-29).** Every good in the roster has its own item glyph, `item(dl, centre, r, resource_type)`,
in its identity colour (derived, like the pip). Forty-two identical marks beside forty-two names say
nothing the names do not, and the column earns its width by letting the eye find a good without
reading. The 2026-08-29 design held that a per-good set was more than a player could keep in mind; Ben
overturned that, so a set of four shapes that discriminated by value track is not what this is.

**The pip is not replaced.** `resource(…, resource_type)` stays the deposit marker and the resource
strip's mark, where one small colour-keyed dot is exactly right. The item glyph is a table-column
glyph and a second entry, on the same rule that gave `readout` its own shape rather than a second
borrow of `strategy`.

**Built to read at a row's height.** A Goods row names its good at about one em, so a glyph is drawn
at a radius of about half an em, 5 to 8 px, and scales with the font. Each is one bold silhouette with
at most a little dark interior detail, and its strokes scale with `r` and never fall under a pixel.
**Under r = 8.5 a glyph drops its dark edge**, since four pixels of shard with a 1 px edge each side
is two pixels of colour, and on dark chrome the edge separates nothing. **A near-black identity is
raised for chrome** (`palette::readable_on_chrome`, hue kept, to a luma of 118): Coal, Peat and
Charcoal are near-black on purpose and all but vanish on a ledger row, and the row's name wears the
same raised colour so the pair still match. The
`item_glyphs` check draws the set on a contact sheet at r = 4, 5, 6, 8 and 16 and fails if two goods
share a shape.

**The goods with a building identity (§ 1c) wear that same shape**, so a Quarry and the stone it cuts
agree. Two do not, because their building shape fails at a row's size. The rest:

| Good | Shape |
|---|---|
| Iron Ore | One upright pick with a curved head. The building's crossed picks and the timber's crossed logs are one X in a row |
| Steel | The building's ingot, taller. At its own proportions a row's size draws a dash |
| Coal | A heaped mine cart on two wheels |
| Petroleum | A derrick: an open lattice tower on a base line |
| Silica | Three quartz points standing together |
| Rare Earth Ore | A rock with three dark specks |
| Iron-Nickel Ore | A meteorite: a round body low on the left, streaks trailing up to the right |
| Platinum Group | A cut stone, flat table up, with a girdle line and two facets. The flat top keeps it off the pip's diamond |
| Regolith | Loose rubble: six separate grains, three-two-one |
| Tobacco | A broad pointed leaf on the diagonal, dark midrib, a stem |
| Spices | A mortar with its pestle standing in it |
| Coffee | A bean: a fat tilted oval split by an S-curve |
| Furs | A paw print: four toes over a pad |
| Refined Fuel | A jerrycan: a slab with a chamfered shoulder, a spout and a struck X |
| Propellant | A tank on a nozzle bell, burning |
| Silicon | A wafer: a disc with its flat cut, ruled into dies |
| Refined Copper | A spool of wire: two flanges and a wound core |
| REE Alloy | A horseshoe magnet with dark pole bands |
| Machinery | A gear: eight teeth around a dark bore |
| Alloys | Three ingots stacked two under one, against steel's single bar |
| Computers | A chip: a square body, pins on all four sides, a dark die |
| Spacecraft Components | A satellite: a small bus between two solar wings, an antenna on top |
| Clean Water | A tap with a drop falling from it, against water's bare teardrop |
| Consumer Goods | A carrier bag: a flaring body under a looped handle |
| Medical Supplies | A filled Greek cross. The stat grid's HP is the same cross in outline, and the two never share a surface |
| Ordnance | A shell standing on its base, one driving band. The stat grid's ammunition is a pair of outlines |
| Ceramics | A two-handled amphora, against clay's plain vessel |
| Dressed Stone | A squared block seen from above a corner, its three faces shaded |
| Planks | Three sawn boards leaning together, against peat's short level bricks |
| Tools | A hammer: one handle, one square head |
| Power | A lightning bolt |
| Small Arms | A rifle in profile, muzzle right |
| Armoured Vehicles | A tank in profile: gun, turret, hull, a track with rounded ends |
| Artillery Pieces | A field gun: a raised barrel, one wheel, a trail to the ground |
| Guided Weapons | A missile on the diagonal with swept fins. Ordnance's shell stands upright and has none |
| Drones | A quadcopter from above: four rotor rings on a crossed frame |
| Airframes | The `aircraft` (§ 1, Airbase), the airbase's own shape |
| Batteries | A cell standing upright: a tall body, a terminal nub on top, one charge line across |
| Solar Panels | A panel tilted toward the sky, on one short stand, a cross of cell lines |
| Intelligence | Four nodes about a filled centre, each joined to it, the top and bottom pairs joined across |
| Orbital Crystals | Two long hexagonal prisms leaning together |
| Superconductors | A bar floating above a ring: a magnet levitating over a cold conductor |
| Helium-3 | A nucleus of three, two above one, inside one orbit |
| Nanomaterials | A tube of hexagon rings seen side on |
| Quantum Processors | A square die with pins above and below, a ring and a dot at its heart |
| Fusion Cells | A squat capped canister with an eight-point star on its face |
| Engines | An engine block: a low body under three cylinder heads, a flywheel at one end |
| Automobiles | A car in side view: body, cabin and two wheels |
| Antimatter | A ring holding a dot at its centre, two short bars outside it: a particle in a trap |
| Rockets | An upright rocket: a nose, a body, two fins, and a flame bar beneath |
| Construction Capacity | The `under_construction` crane. A retired slot no market prices; drawn only so no id is left blank |

A good's building (§ 1c) keeps its generic ore chunk or processing square where it has no bespoke
shape: the item set does not change what the `building` glyph draws.

**No nation flags exist, and the presence row must not imply otherwise.** A "list of nations who
operate in that market" (Ben, same day) has `nation_colour(entity_id)` behind it — a per-nation
palette colour — and nothing else. Nations carry a colour. The row is
therefore **coloured chips** with the nation's initials, named on hover. Real per-nation emblem
artwork would be a generated identity system, which is a feature of its own and not a row on a
ledger; do not stub one glyph and call it a flag.

**Nav-rail legibility rule (BL-174, nav-rail legibility).** Every rail slot draws its **own**
glyph — the shape says *which system the slot is for*, and **colour alone** carries availability
(the bright stroke for a live slot, the dim stroke for a reserved one). A column of identical
hollow squares tells a new player nothing; a tooltip cannot be seen without hovering, and never
appears in a capture. A slot with no glyph *and* no tooltip is uninterpretable and does not exist
on the rail. Reserved slots stay `BeginDisabled`.

### 2c. Stat glyphs — the stat grid's cells

`stat(…, stat_glyph which, colour)` draws one glyph per number a land unit or an air wing fights
with: the icon at the left of each stat grid cell (`ledgers/military.md` § The stat grid,
`src/ui/stat_grid.*`). A cell carries **no text label** — its name is the hover tooltip — so the
glyph is the only name a glance gets, and each must read apart from its row-mates at a cell's
6–8 px radius. All are **line glyphs in the stroke family**: `colour` is the stroke; only a pupil,
a pip or an inner plate is filled. Drawn in chrome (the Selection band, the designer), never on a
canvas, so the outline rule does not apply.

| Stat | `stat_glyph` | Shape | Read against |
|---|---|---|---|
| HP | `hp` | An outlined Greek (medic's) cross | The market's circle-and-cross: no circle here, and the cross is an outline with width |
| Readiness | `readiness` | A gauge: the upper half-dial on a baseline, its needle near full | — |
| Morale | `morale` | An outlined heart | The capital's filled five-point star (a star was the first thought and collides) |
| Food | `food` | A wheat ear: a stem with three pairs of grains angled up | — |
| Ammunition | `ammunition` | Two shells side by side, each a banded case under a pointed nose | — |
| Equipment | `equipment` | A helmet: a dome over a brim, a chin strap | — |
| Soft attack | `soft_attack` | A reticle: a ring and four ticks | Air attack's ring holds a chevron, not ticks |
| Hard attack | `hard_attack` | An arrow striking a thick plate | Breakthrough's arrow passes *through* a gap |
| Defence | `defence` | A shield outline | — |
| Breakthrough | `breakthrough` | An arrow through a gap in a two-piece wall | Hard attack's arrow stops at the plate |
| Hardness | `hardness` | A hexagonal plate outline with a filled inner plate | — |
| Recon | `recon` | An open eye: two arcs and a filled pupil | — |
| Stealth | `stealth` | The recon eye struck through | — |
| Speed | `speed` | A double open chevron | The convoy's single chevron |
| Air attack | `air_attack` | An upward chevron inside a ring | Soft attack's ticked reticle |
| Strategic | `strategic` | A finned bomb, nose down, over a ground line | — |
| Range | `range` | A point at the lower left with three month-rings out from it | The activity pulse's full concentric rings |
| Supply (a wing's) | `supply` | The `supply` route pair (§ 1), reused | — |
| Capacity (a transport's) | `capacity` | Two boxes on a deck line: what it carries, not how much it holds of a stock | — |
| Fuel (a fuelled vehicle's) | `fuel` | A jerrycan: a can with its upper left shoulder cut away, a spout rising from the cut, a cross on its face | Equipment's helmet: square-cornered, not a dome |
| Power (a station's) | `power` | An outlined lightning bolt | — |
| Crew (astronauts) | `crew` | A head over shoulders | Equipment's helmet: a separate head |
| Crew room (a station's) | `crew_room` | A bunk: a mattress on two legs, a pillow at its head | Capacity's boxes |
| Life support (a station's) | `life_support` | A droplet with a highlight | — |
| Boost (a launch's) | `boost` | A rocket: a nosed body, two fins, a flame | Strategic's bomb: nose up, no ground line |

### 3. Map-lens glyphs — the overlay control strip

| Glyph | Function | Shape | Colour | Lens |
|---|---|---|---|---|
| **Supply** | `supply(…, colour)` | Two parallel horizontal lines (route shorthand) | Caller stroke | `overlay_mode::supply` |
| **Market** | `market(…, colour)` | Three ascending bars (price chart), outlined | Caller stroke | `overlay_mode::market`; also the **market label** on the Planetary canvas — drawn before the name of the city a market is named for, in the settlement label's ink with its shadow (`PLANETARY.md` § Market labels) |
| **Nations** | `country(…, colour)` | Downward-pointing shield silhouette + dark outline — the retired Country lens's glyph, re-worn by the Nations lens (BL-1323, nations lens) | Caller fill | `overlay_mode::nations` |
| **Corporation** | `corporation(…, colour)` | Filled square + dark inner dot ("seal") | Caller fill | `overlay_mode::corporation` |
| **Resource** | `resource(…, colour)` | Three stacked horizontal strata, widening + deepening top-to-bottom (gradient / density motif) | Caller fill (per-stratum alpha) | `overlay_mode::resource` |
| **Population** | `population(…, colour)` | Small figure: round head over a tapered torso (people / habitability motif) | Caller fill | `overlay_mode::population` |
| **Session gear** | `gear(…, colour)` | A ring with eight short teeth (stroke only) — the session control | Caller stroke | The time panel's escape menu control (`MENU.md`) |
| **Opportunity** | `opportunity(…, colour)` | Open circle with an inner "+" (stroke only) — a "potential gain / margin" motif (where value could be made) | Caller stroke | `overlay_mode::opportunity` |
| **Production** | `production(…, colour)` | Filled upward-pointing triangle over a short baseline (output / throughput rising motif); distinct from the market bars and the scarcity hollow down-triangle | Caller fill | `overlay_mode::production` |
| **Scarcity** | `scarcity(…, colour)` | Hollow downward-pointing triangle (empty / depleted motif; inverse of the filled resource pip) | Caller stroke | `overlay_mode::scarcity` |
| **Industry** | `industry(…, colour)` | Factory silhouette — a filled body block with a two-tooth sawtooth roof and a left chimney rising above the roofline; distinct from the production up-triangle and the market bars | Caller fill | **No lens** — the Industry lens retired (Ben, 2026-11-04: not informative); the glyph stays as rail slot 3 (Construction) |
| **Continent** | `continent(…, colour)` | Two filled, deliberately asymmetric quads split by a diagonal **gap** — the seam is the shape that carries the meaning, and it is a gap rather than a drawn hairline so it survives at strip size. Reads "the crust is in pieces, and this is where they meet"; distinct from the Country shield (a bordered *territory*) and from any solid landmass blob, because the lens shows the *boundary*, not the area (BL-226, continent lens) | Caller fill | `overlay_mode::continent` |
| **Logistics** | `throughput(…, colour)` | A **truck** in profile facing right — long cargo box, stepped-down cab with a raked windscreen, two wheels on the axle line; filled with the family's dark outline, hubs picked out in the outline colour so the undercarriage survives at strip size. Ben, 2026-08-25: *"just use a truck as the glyph."* Two abstract cuts were tried first and both failed at ~21px — a funnel narrowing to a node read as a bowtie (an X, already the *closed* affordance here) and a ringed node with flow stubs read as a lone ring; a truck needs no decoding, which beats metaphorical fidelity on a strip. Distinct from `convoy` (a bare chevron) and `supply` (two parallels) by being a *thing* rather than a mark, which matters because it borrowed the convoy chevron while it was keyboard-only (BL-605) | Caller fill | `overlay_mode::throughput` |
| **Company** | `company(…, colour)` | A **briefcase** — a filled landscape case with the family's dark outline, a stroked carry handle standing on the lid, and a dark clasp band with a centred clasp. The retired Company lens's glyph (background firms, the Corporation lens's mirror), so the mark is a *thing* rather than a variant of the corporation seal-square; the landscape proportion and the handle keep it apart from every square on the strip | Caller fill (handle in the same colour) | `overlay_mode::company` |
| **Survey** | `survey_lens(…, colour)` | A **part-known body** — a disc three-quarters filled from 12 o'clock under its rim, the open quarter the load-bearing part: the lens's own mapped-share wash in miniature (BL-1808, space lens roster). Distinct from `survey_badge` (a magnifier) and `unknown` (a "?"), the per-body survey marks, and from every strip glyph by being a round disc with a bite out of it | Caller fill + stroke | `overlay_mode::survey` |
| **Trade flow** | `trade_flow(…, colour)` | An **exchange mark** (⇄) — an upper arrow pointing right and a lower arrow pointing left, each with a solid head; the lens draws market-to-market arrows, so the mark is the lens's own drawing. The solid heads keep it apart from `supply` (two bare parallels) | Caller stroke + fill | `overlay_mode::trade_flow` |

> **Five rows above are stale** and are left rather than quietly deleted: **Country**,
> **Opportunity** and **Production** name lenses Sprint 17b retired, and **Corporation** and
> **Company** name lenses that retired with the corporation (Ben, 2026-10-23). The glyph functions
> still exist in `icons.cpp`; what no longer exists is the lens each one claims. Whether
> the functions go with them is a separate call from whether the lenses did.

In the strip ([`overlay.cpp`](../../src/ui/overlay.cpp), `draw_overlay_controls`)
each lens is an invisible button with its glyph drawn over the rect; the active
lens gets a highlighted backing and the `palette::selection` glyph colour, inactive
lenses use `palette::neutral`. The lens **name** is supplied as a hover tooltip via
`overlay_mode_name`.

The strip is keyed on the rung (LENSES.md § The strip rotates with the rung): Planetary
carries resource / market / scarcity / population /
continent / logistics / trade flow / nations; Circumplanetary and Solar supply / survey. The
Reach and Supply-routes glyphs retired with their lenses (Ben, 2026-12-03, NR-1300). Every lens carries its **own** glyph — none borrows
another lens's mark (Ben, 2026-10-07). Note `resource` is **overloaded**: `resource(…, resource_type)` is the
identity-coloured *pip* (a diamond), while `resource(…, ImU32)` is the *lens* glyph
(the strata motif) — same name, disambiguated by the final argument type and by
context (strip vs. canvas pip).

---

## Adding a new glyph

1. Declare it in `icons.hpp` with a `///` Doxygen block following the existing
   contract (`@param dl/centre/r/colour`), naming the shape and where it is used.
2. Implement in `icons.cpp`, designed to fit the `2r × 2r` box and centred on
   `centre`. Reuse the file-local `diamond` / `square` / `triangle` helpers and the
   `outline` constant where it fits the family.
3. Keep the **silhouette distinct** from existing glyphs in the same family — a
   glance should disambiguate without relying on colour alone (see the settled
   collisions below).
4. Add a row to the catalogue above and, for a lens glyph, cross-reference
   LENSES.md.

---

## Settled collisions and rules

Design calls that shaped the vocabulary, kept because each one is a rule a new glyph
must still obey:

1. **No two filled diamonds (2026-06-15).** The *extraction-site* building marker is a
   **faceted ore/mineral silhouette** so it never reads as the gem-diamond *resource pip*.
   The pip keeps the diamond (gem = resource).

2. **No two triangles (2026-06-15).** The *port* is the only filled upward triangle among
   the markers; anything chevron-shaped is an **open** chevron (the convoy's rightward →),
   and the production lens's up-triangle sits *on a baseline* the port lacks.

3. **Outline rule (2026-06-15).** *Every canvas-placed filled marker carries the dark
   outline*; the resource **pip** is the documented exception (strip/swatch glyph,
   outline-less). See § Shared conventions.

4. **Fill-vs-stroke is fixed per family (2026-06-15).** Documented in § Shared
   conventions.

5. **A marker never paints its own background (2026-08-24).** Ben: *"Remove building
   background. Buildings should be drawn over the hex, not completely on top."* No
   canvas-placed glyph fills a plate behind itself; the ground it stands on keeps
   rendering. Contrast is carried by the family's outline rule (3 above) and, for stroke
   families, by the shadow-then-colour pass. A glyph that cannot hold its shape over some
   terrain is a glyph to redraw, not a glyph to back.

6. **The rim belongs to borders — a mark placed there must not read as one (2026-08-24).**
   The hex rim already carries the province edge stroke, the player-footprint outline and
   the national border band's inset boundary stroke (PLANETARY.md § The national border
   band), all of which are **hexagonal, continuous and thin**. The `stack_ring` earns its place there by being none of those: a **circle**,
   **inset** clear of the edges and their midpoints, **broken** by a gap between every
   segment, and **thicker**. Any future rim mark owes the same four-way separation.

7. **Nation colour, no corp emblem.** The political layer conveys nations by colour
   (`palette::nation_colour`), glyph-less. The **`corp_emblem`** glyph identified a
   corporation; with the corporation retired (Ben, 2026-10-23) a building's owner is its
   ground's nation, read from the nation's colour. The emblem is not re-keyed to the
   nation: a nation carries no emblem until one is designed (Ben, 2026-10-26; PROFILE.md).
