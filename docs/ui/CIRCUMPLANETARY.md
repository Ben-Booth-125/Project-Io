# Project Io — Circumplanetary Screen

> **Settles:** what the middle rung shows and which body it anchors on · how the
> anchor is resolved when the selection is a moon rather than a planet · whether a
> moonless planet still has this view · how local positions map to the screen ·
> which reference a distance on this rung is measured from · what this rung's
> default framing is.
> **Not here:** the ladder, the click model, the descend and ascend rules, the
> shared view controls and the shared state (CANVASES) · which lenses draw at which
> rung (LENSES) · the rungs either side (SOLAR, PLANETARY) · the inset's chrome
> (MINIMAP).
> **Confused with:** SOLAR.md, CANVASES.md, MINIMAP.md, LENSES.md.

The Circumplanetary screen is the **middle rung** of the canvas ladder: a
top-down view of a single planet and the space immediately around it — its
moons, and stations and local traffic as overlays. It sits between the Solar
screen (the whole system) and the Planetary screen (one body's surface). See
[CANVASES.md](CANVASES.md) for the layout rules, view controls and click model
shared across the three canvases.

---

## What the user sees

The **anchor** planet sits at the centre. Its moons orbit it at positions
derived from their `orbital_radius_au` and live `orbital_angle_rad`, with an
orbital ring per moon. The anchor and its moons are labelled. The **selected**
body carries the highlight — `selected_entity`, not the `active_body` anchor, so
a moon the player picked out on the rung above stays marked here while the view
frames its parent.

A planet with **no moons** is still a valid circumplanetary view: the planet sits
alone at the centre. The rung is the deliberate stepping stone between picking a
planet out of the system and dropping to its surface, so it always exists for any
descendable body.

This canvas communicates:

- Which planet is in focus and what moons it has
- Which body is currently selected (the Planetary screen target)
- Body type at a glance via colour

Stations, local traffic, and orbital infrastructure are overlays on this base.

---

## The anchor

The view centres on the **circumplanetary anchor** resolved from `active_body`:

- If `active_body` orbits the star directly (a planet or belt asteroid), the
  anchor is that body.
- If `active_body` is a **moon**, the anchor is its **parent** planet, and the
  moon is shown highlighted in orbit.

This is the free function `circumplanetary_anchor(const world&, entity_id)`,
shared with `app::render()` (which uses it to title the minimap with the anchor's
name). If `active_body` is unknown, the canvas shows a "No body selected" notice.

---

## Visual elements

| Element | Description |
|---|---|
| Background | Near-black, a touch warmer than the Solar screen: `(10, 12, 22)` |
| The camera | The rung is drawn through **one perspective camera** over the orbital plane, its **tilt following zoom**: straight down at zoom 0.35 and wider, 50° from straight down at zoom 2.8 and closer ([RENDERING.md](RENDERING.md) § The space rungs in 3D). Rings and orbits draw as their projected outlines; bodies and every mark stand upright at their projected centres; every hit test measures against what was drawn. |
| Anchor planet | A **rendered globe** at the centre (RENDERING.md § The space rungs in 3D): its own surface, lit from the star along the anchor's line to it, **turning once a game day**; sized from the body style for its type, enlarged relative to its solar-view size so the local view reads as "zoomed in", and growing with the square root of the zoom up to 4x, reached at the zoom ceiling. Its **brightness is the player's prospected share** of its provinces, `0.25 + 0.75 x share` (the home world full). |
| Moon | A rendered globe at its orbital position, turning and lit the same way, at the same brightness rule; the shared moon style sizes it. The nearer of two overlapping bodies covers the farther. |
| Orbital rings | Thin projected outline at each moon's `orbital_radius_au` from the anchor. Colour `(38, 42, 52)` — structural only. |
| Body label | Anchor and moon names in the small default font, below each circle. White. |
| Selection indicator | Unfilled circle around `selected_entity`, 3 px larger than its radius, through the shared highlight convention (`src/ui/highlight.hpp`). White. When a moon overlaps the anchor under the cursor, **only one** highlights — the nearest centre wins (anchor on an exact tie); a hit-test pass resolves the single hovered body before drawing, matching the Solar canvas. |
| Hover tooltip | Body name, type string, and orbital radius (from the anchor for moons). |

Moon orbital radii are **not** true scale — real moon distances would render on
top of the planet — they use a visible offset, consistent with how moons are
drawn on the Solar screen.

**Reference distance is rung-relative.** On the Circumplanetary rung the distance
reference is the **parent body — 0 AU at the parent** — so a moon's surfaced distance is its
distance *from its parent*, the meaningful figure when the view is framed on the parent. This
holds for the hover tooltip and for the **body stat block**: the canvas-aware
`draw_body_summary(const world&, const ui_state&, entity_id)` overload in `entity_summary.cpp`
switches on `ui_state::primary_level` and prints `Dist from <parent>` on this rung (the
single-argument overload keeps the star-referenced line). See SOLAR.md for the Solar-rung
reference.

---

## Coordinate mapping

```
canvas_centre  = top_left + size * 0.5          // the anchor sits here
max_moon_au    = maximum moon orbital_radius_au about the anchor (>= a small floor)
scale          = (min(size.x, size.y) * 0.40) / max_moon_au   // 0.40 leaves margin

moon_screen_pos.x = canvas_centre.x + cos(orbital_angle_rad) * orbital_radius_au * scale
moon_screen_pos.y = canvas_centre.y - sin(orbital_angle_rad) * orbital_radius_au * scale
```

The y-axis is negated so angle 0 is to the right and angles increase
counter-clockwise, matching the Solar screen's orientation. Pan and zoom compose
on top of this framing (CANVASES.md § Shared view controls).

These are positions on the **orbital plane**. The screen point is that plane point
through the rung's camera (RENDERING.md § The space rungs in 3D): a click is turned
back into a plane point through the same camera, so a press lands on what was drawn.
The wheel keeps the plane point under the cursor there across the zoom and the tilt it
brings; a middle-drag moves the plane under the cursor with it.

---

## Interaction

The click model, the descend and ascend rules, the shared view controls and input
precedence are settled once for the whole ladder in [CANVASES.md](CANVASES.md)
§ Navigation — the zoom ladder; `circumplanetary_canvas.cpp` is this rung's half
of them. What is particular to this rung:

- **Hover** a body circle: tooltip with the body's name, type, and — for a moon —
  its orbital radius measured from the anchor, not from the star (§ Visual
  elements).
- **A selected moon or planet offers Launch Lander** on its Selection element (`SELECTION.md` § The
  body element's order is Launch Lander). The landing site is not picked on this rung: the press
  opens the body's surface canvas, where the ground is (`PLANETARY.md`, Base candidate sites).
- **A press with no anchor has nothing to act on.** When `active_body` is unknown
  the canvas shows a "No body selected" notice instead of a view (§ The anchor).
- **Default framing** fits the anchor's moons — `max_moon_au` about the anchor
  with a small floor, so a **moonless** planet still frames sensibly rather than
  dividing by nothing (§ Coordinate mapping). This rung's pan/zoom lives in
  `circum_zoom` and `circum_pan_x/y` (`ui_state`).
- **The view comes close** (Ben, 2026-12-03; BL-1823, space zoom closer): the wheel's
  ceiling is zoom 16 - or the ~0.3 AU framing, `max_moon_au / 0.15`, where that is deeper -
  so the player can sit beside a ship on the anchor's low orbit. Zoom 4 and closer is
  **close**: a fleet mark gives way to its ships' models (RENDERING.md § The space rungs in
  3D) and the engine bed is heard (SOUND.md § The engine bed).

---

## What is deferred on this rung

**Lenses are not a Circumplanetary question.** [LENSES.md](LENSES.md) § Rung
applicability holds the whole Lens × rung table, this rung's column included, and
it is not restated here — a column copied into a rung doc drifts from the table it
was copied out of.

A **true-scale or selectable orbit framing** stays out: moon radii here use a
visible offset rather than their real distances (§ Visual elements), and the
orbital nodes below are named places, not measured ones.

---

## Orbital nodes and what sits at them (Ben, 2026-11-10)

The rung draws the anchor's part of the orbital graph
(`../economy/SPACE_ASSETS.md` § The orbital graph):

| Element | Description |
|---|---|
| Low and high orbit | Two thin rings around the anchor and around each moon, inside the moon-orbit spacing, the high ring wider. Structural colour, a touch brighter than the moon-orbit rings. |
| Lagrange points | A small diamond at each L1, L2, L4 and L5 of every planet–moon pair shown, placed from the pair's live angles, so it moves with the moon. Labelled on hover. |
| Slot occupancy | Beside each node, a row of small pips — one per slot, filled for a held slot in its holder's identity colour, hollow for a free one. |
| Satellites | A small glyph riding its node's orbit, in its owner's colour, with its role's icon. |
| Stations | A larger glyph riding its node's orbit, in its owner's colour, sized by its grid. |
| In transit | A short dashed segment along the link the asset travels, with a marker at its share of the way. |
| Fleets | One mark per nation per node: a pointed hull in the owner's colour carrying the lead unit's hull mark, the fleet's size as a badge. Idle, riding its node's orbit. In transit, on its segment at its share of the way. |
| Debris | A small cluster of shards beside a node whose debris level is above the floor, larger for more; the level is on the node's hover card. |
| Solar storm | A bolt at the upper right of a satellite the month's storm darkens, or a station whose modules it stops (`../EVENTS.md` § Solar storms). |

**Space assets are bodies on their orbits** (Ben, 2026-12-02: *"render space assets as orbiting
bodies, the same as the moons"*; BL-1795 (space assets orbit)). A satellite, a station or an idle
fleet is placed on its node's orbit and advances along it with the date, as a moon does. The slot
pips and the Lagrange diamonds stay as the node's anchors.

- **The orbit.** A low or high orbit's occupants ride its ring. A Lagrange point has no ring, so its
  occupants ride a **halo** — a fixed 26 px circle round its diamond, which moves with the moon as the
  diamond does.
- **The motion.** Every occupant turns counter-clockwise, as the moons do. A low orbit turns once in
  8 days, a high orbit once in 20, a halo once in 40, each from a start angle fixed by its node, so
  neighbouring orbits do not turn in step. The angle is a pure function of the node and the sim date:
  a paused game holds still, and the same date draws the same sky.
- **Order on the orbit.** Several occupants of one node keep their order and spacing along it and turn
  together: satellites and stations from the low orbit's right equator, the high orbit's left and a
  halo's foot; fleets from the low orbit's upper left, the high orbit's upper right and a halo's top.
- **Hover and press follow the mark.** The target is wherever the mark is drawn this frame.
- **What does not orbit.** A fleet landed on a surface stands beside its body, and a fleet in transit
  draws on its segment. A satellite or station in transit rides its destination's orbit at half
  strength, its segment ending on it. Debris stays beside its node.

**Hover** a node: its name, its free slots, and the thrust cost and days from the player's home
surface. **Hover** a satellite or station: its owner, class or role, and state. **Press** a satellite
or station: it becomes `selected_entity`, and the Selection band shows its card; a station's card is
where it is managed (`SELECTION.md` § The station element). A node is not a selectable entity.

**Mark floor (Ben, 2026-12-02, space playtest).** Satellite, station and fleet marks are drawn at a
constant pixel size that never falls below a legible floor, so a role's or a hull's glyph reads at a
glance: a satellite at an 11 px radius, a station core at 17 px (its grid enlarges it from there), a
fleet at 13 px — about twice the Solar rung's fleet mark. The hover and press target is the drawn
mark, so it grows with the floor.

**Space units** draw at nodes and in transit in the same idiom (`../military/SPACE_FLEETS.md`).
**Hover** a fleet: the lead unit's card — hull, owner, node or transit, Δv budget, propellant, hull
points. **Press** it: the lead unit becomes `selected_entity`, and the Selection band carries its
orders (`SELECTION.md` § The space-unit element). A fleet wins the pointer over a satellite or
station, which wins over a body.

**Right-click to move** (Ben, 2026-12-03, BL-1813 (space right-click move)). With the player's own
ships selected, a **right-click on a node** sends them there: the same move the card's destination
list confirms, on the same ships — the ticked ones, else the whole fleet, or a ship's own card's
ship — held to the same weakest budget. A right-click on a **body** means its low orbit;
no ship goes to a surface. A move the budget cannot pay, a node it is already at,
or a node no route reaches is refused, and the reason shows as a tooltip at the pointer until it
moves on. With no own ship selected a right-click is no order. The right-click asks only which node
is under the pointer, so any drawing of this rung that can name one routes it the same way.
