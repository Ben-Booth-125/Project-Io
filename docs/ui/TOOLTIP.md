# Project Io — Hover Card

> **Settles:** what the shared hover card is and which pointer state it serves ·
> how long any tooltip may be and which quantities it writes as a symbol ·
> when it appears, how long it stays, and what makes it stick · what draws its
> frame and what fills its content under a given lens · which surfaces get a hover
> readout and which answer hovering some other way.
> **Not here:** the click model and the three states themselves (SELECTION) · what
> a lens overlays on the canvas (LENSES) · the glyphs the card reuses (ICONS).
> **Confused with:** SELECTION.md, LENSES.md, LAYOUT.md.

Authoritative spec for the **shared hover-card primitive** — the transient popup
that shows a compact readout of whatever the player is hovering. It is the
**Focus**-state surface in the three-state pointer model (see
[SELECTION.md](SELECTION.md)): where the Selection info element answers "what is
this thing I clicked?", the hover card answers "what is this thing under my
cursor right now?".

The frame is `src/ui/hover_card.{hpp,cpp}`, the content dispatch is
`src/ui/hover_content.cpp`, and the host is the Planetary surface
(`body_surface_canvas.cpp`). The reveal model is **glance, then stick**
(BL-228/BL-230, hover card). The design it replaced — instant-vs-delayed reveal
and the dwell-to-open bar — is preserved under § Superseded, with the reasons.

See also: [LAYOUT.md](LAYOUT.md) (where the card sits in the shell),
[SELECTION.md](SELECTION.md) (the three pointer states and the click model),
[CANVASES.md](CANVASES.md) (the canvases), `src/ui/presentation.hpp`,
`src/ui/format.hpp`, `src/ui/icons.hpp` (the metadata/formatter/glyph helpers).

---

## Where hover readouts live

- **Planetary surface** — the shared hover card, glance-then-stick, serving
  tiles and buildings (a market centre is no hover target since its glyph
  retired, Ben 2026-10-10) through the lens-keyed
  `draw_hover_content` dispatch (below).
- **Solar / Circumplanetary** (`solar_system_canvas.cpp`,
  `circumplanetary_canvas.cpp`) — a lightweight `SetTooltip` on the hovered
  body: name, type, orbital radius. Body hover migrates onto the card when those
  canvases carry entity readouts worth a why-line; the unit/convoy/route kinds
  join it then.
- **Overlay strip** (`overlay.cpp`) — a one-line `SetTooltip` naming the lens;
  the nav rail's slot tooltips (`nav_pane.cpp`) are the same class of
  lightweight chrome tooltip. Instant identity labels on chrome, not entity
  readouts — the instant-vs-delayed split survives exactly here.

**On a built tile the card is about the STRUCTURE under the pointer** (Ben, 2026-11-20). A tile
shows one building's structure, and a settled tile its town's (RENDERING.md § Installations). The
hover over the structure shows that building. The tile's other buildings draw no structure and
have no hover; the tile card's building grid reaches them. This is the hover only: a press still
selects the tile (SELECTION.md § Multi-building tiles).

**Under a lens the card is about the LENS'S STRUCTURE, not the tile.** Owned by BL-673 (per-lens
hover cards). The card reads `hovered_structure` / `hovered_structure_kind` — what the resolver
already decided this frame — so its subject cannot disagree with what a click at the same pixel
would select. Nations names the nation; Market and Scarcity name the catchment and
differ in whether it is about price or shortfall; Continent names the plate. Resource is the
exception: its structure *is* the deposit on the hovered tile, so the tile card already answers the
lens's question.

Each is a **declared placeholder** — it names the structure and says what the press opens, and
carries none of the reading that would make it worth dwelling on. Those are per-lens content
designs, not a consequence of the resolution rule.

**A lens can suppress the card entirely.** Under an active lens the pointer resolves to the lens's
own structure or to nothing, and where it resolves to nothing **no card appears at all** (Ben,
2026-08-28; [SELECTION.md](SELECTION.md) § A lens collapses selection to ONE TIER owns the rule).
Two lenses — Population and Industry — draw a value field with no structure grain, so the card is
absent across the whole body while one of them is active. The card answers the question the lens
is asking; a lens with no question about this ground gets no answer. **Logistics is the
exception:** its field resolves to the ground, so it shows a card and still takes no click (Ben,
2026-10-20; SELECTION.md owns the rule).

---

## The budget (Ben, 2026-11-19)

**A tooltip names and measures; it does not explain.** Every tooltip is held to one budget. It
covers the lightweight chrome tooltip on a control, and every line of the hover card and the
freezable tooltip. Owned by BL-1703 (terse tooltips).

- **At most two lines, at most eight words a line.** A number with its glyph counts as one word.
- **Line one is what it is, or what the press does**, verb first for a control ("Fire one
  warhead."). **Line two, if any, is the one consequence, cost or blocker.**
- **A blocked control says what it lacks in one line**: `Needs: X, Y`.
- **A per-tier row may run long** (Ben, 2026-11-20): a line giving one value per tier — the tax
  rate or Discontent's pace at each of I–V — states every tier rather than summarising, since the
  tiers the player can press are the comparison it exists for.
- **Numbers over words.** "▲6%" rather than "raises it 6%"; "{cr} 120" rather than "costs 120
  credits".
- **What does not fit is cut, not moved** (Ben, 2026-11-19). A rule's mechanics, its history and
  its rationale are not a tooltip's job; they are not re-homed into a second band or the manual.
- **The hover card keeps its shape** — a title, one or two stat lines, one dimmed why-line — with
  each line inside the eight words. Its title line counts toward nothing.
- **Exempt:** a freezable tooltip's glyph grid (each cell is already a glyph and a number); its
  nested glyph-name tooltips are one line by construction. The method card, below.

### The method card (Ben, 2026-12-16)

*"Instead of text describing the method, we should render just the method with item glyphs and a
list of inputs and outputs."* Every hover on a production method is one card (`draw_method_card`):
the method's **name**, then **In** and **Out**, each a list of rows of item glyph (ICONS.md § 2b),
good and figure a month. It carries no sentence about the method.

- **The figures are at full supply**, for every building of the stack it describes, and a count
  beside the name says how many when it is more than one. A site's deposit running thin is counted. A
  building not working yet, or mothballed, is read as if it were.
- **One closing line at most**, and only where it says what the list cannot: on the levers' method
  line, that a better method is a building of its own (Ben, 2026-12-17).
- **It stands beside the line that opened it**, level with the row.

### The symbols

A quantity in a tooltip is written as its **symbol and its number**. Five are drawn glyphs from
the icon vocabulary ([ICONS.md](ICONS.md)), placed inline by a `{token}` in the string; three are
font characters typed as they are.

| Quantity | Write | Draws |
|---|---|---|
| Money | `{cr}` | The coin (ICONS.md § 2) |
| Time | `{t}` | The clock (ICONS.md § 2) |
| Labour | `{lab}` | The Population lens's figure |
| A good | `{good:<name>}` | That good's item glyph (ICONS.md § 2b); `<name>` is its code name, `iron_ore` |
| Logistic Points | `{lp}` | The Logistics lens's truck |
| Rise / fall | `▲` `▼` | Font characters |
| Warning | `⚠` | Font character |
| Met / unmet | `✓` `✗` | Font characters |

**The writer is `glyph_text` / `glyph_tooltip`** (`hover_card.hpp`): `glyph_tooltip` is the
drop-in for `ImGui::SetTooltip` — a printf format, then the tokens drawn inline at text height in
the text colour, a good's glyph in its own colour. A token it does not know prints as written, so
a typo is visible rather than silent. The font loads the Geometric Shapes, Miscellaneous Symbols
and Dingbats blocks so the font characters render.

---

## The model — glance, then stick

Hovering **never opens the Selection band** — opening is the click's job alone,
one gesture, one meaning. What hover does instead has **two phases**, driven by
three constants in `hover_card.hpp` and the hover state in `ui_state.hpp`
(`hover_card_entity` / `hover_card_stuck` / `hover_card_anchor` /
`hover_card_min` / `hover_card_max`, fed by `hovered_entity` + `hover_ticks`):

- **Glance** — after `kHoverAppearDelaySec` (0.5 s) of stable hover, the card
  appears and **tracks the live cursor** like an ordinary tooltip. Leaving the
  entity dismisses it.
- **Stick** — after `kHoverStickDelaySec` (2.5 s total from the same start,
  i.e. 2 s after appearing), the card **freezes** at its current position and
  stops following the pointer. It is dismissed only once the cursor leaves the
  card's reported rect inflated by `kHoverCardExitPadPx` (26 px — spans the gap
  between the anchor and the card drawn above it), so a long line can be read
  to its end without the card sliding away.

**The tech card sticks sooner and shows it (Ben, 2026-12-28).** Its unlock lines open tooltips of
their own, so it sticks after 1 s of hover rather than 2.5 s, and carries the freezable tooltip's
progress wheel (§ The freezable tooltip): full once the card holds still.

**Z-order is constant across both phases.** The window carries
`ImGuiWindowFlags_NoInputs` plus the `Tooltip` flag: it draws above every other
window but never captures the pointer, so canvas hover/click always resolves to
the tile or marker beneath it. A new card is never summoned while one is up, or
while construction placement mode is active (the ghost owns that moment).

---

## The freezable tooltip (Ben, 2026-11-07)

**A tooltip whose content has its own tooltips freezes, then takes the pointer.** The hover card
never takes the pointer, so nothing inside it can be hovered. A tooltip carrying glyphs — the stat
grid on a Military ledger row's card — needs its glyphs named, so it uses
`freezable_tooltip(id, dt, content)` (`hover_card.hpp`) instead:

- **Glance.** While its item is hovered it is an ordinary tooltip, shown at once and tracking the
  pointer.
- **The wheel (Ben, 2026-11-07).** A small progress wheel at the tooltip's top right fills clockwise
  as the hover runs toward the freeze, and stays full once frozen, so the player sees the freeze coming
  and knows when the card will hold still.
- **Freeze.** After `kFreezableTooltipFreezeSec` (2 s) of hover it freezes where it stands, as a
  plain window held in front, which takes the pointer. Its items are hoverable, so each carries its
  own tooltip: a nested one.
- **Close.** A frozen tooltip closes once the pointer is off its item and outside its rect
  inflated by `kHoverCardExitPadPx` (26 px). One freezes at a time.

Its dwell runs on the same clock as the hover card's: the fixed 1/60 s step under `--verify`,
else the frame's time capped at `kHoverMaxFrameSeconds`.

## The frame — `draw_hover_card`

`draw_hover_card(ImVec2 anchor, content, ImVec2* out_min, ImVec2* out_max)`
(`hover_card.hpp`) is an **anchor + content frame, nothing more**: an ImGui
window with no title bar, 200 px wide (`kHoverCardWidthPx`; a wider card such as the
tech card passes its own width), drawn in the card form of the chrome frame
(`docs/ui/STYLE.md` § 2.6) just above `anchor`, invoking the caller-supplied
`content` closure for its body and reporting the rect it occupied so the caller
can hit-test dismissal next frame. The caller passes the live cursor as `anchor`
while glancing and the frozen position once stuck.

The card has **no chrome** — no title bar, no close button, no 'go to'. Any
action belongs to the click that follows, not the hover.

## The content — `draw_hover_content` (lens-keyed)

Dispatch lives in `src/ui/hover_content.cpp`, not in the frame. It resolves the
hovered entity by probing the world maps (tile / building / market) and then
keys the **variant on the active lens**, so the card answers the question the
lens is asking:

| Entity | Lens | Content |
|---|---|---|
| **Tile** | Resource | composition · landform header, the selected resource's deposit richness, a richness-band why-line |
| **Ground** | Logistics | on a road of the player's nation, the depot levels covering it and their summed bonus (*No depot covers it* where none does), then the transport cost left after the cut as a share of its base; off the road, *Off the road*; a station's levels where one stands — the why behind the road's colour (`LENSES.md` § Logistics lens) |
| **Tile** | *(default)* | header, habitability, and the landform's movement-cost multiplier (`landform_logistics_cost`) when not plains |
| **Building** (player) | any | type, target/recipe line, workforce, an operational why-line (idle / understaffed / active) |
| **Building** (rival) | any | type + owner nation only — production/stockpile stay private (the competitor-visibility rule, DISCOVERY.md) |

Every tile variant shares the **terrain header** — `composition · landform`,
with plains left unnamed as the baseline — so the baked landform forms are
learnable at the point of looking (PLANETARY.md § Terrain
channels).

Each variant is a title line, one or two stat lines, then a dimmed **"why"
annotation** interpreting the figure — the card's distinctive value over the
click-to-inspect path. A fourth band (sectioned detail) is available in the
shape but no variant needs it.

---

## The Selection band (the click surface)

The click-opened counterpart is the **Selection band** (BL-195/BL-213, selection
band): `ui::draw_selection_band` (`src/ui/selection_card.{hpp,cpp}`) frames a
**fixed bottom rect** and calls `draw_selection_content` (`selection_panel.cpp`)
— the full per-kind Selection layout, **not** the hover content. SELECTION.md
§ Layout & chrome is the authority for the band.

Same content family, opposite lifetimes: the band **persists** and carries
actions ('go to', close, drill-down); the hover card is **transient** and
carries none.

---

## Owner's calls

**Reveal delay:** 0.5 s to appear, 2.5 s to stick (the constants above).
**Rich-by-default:** resolved by the lens-keyed dispatch — depth follows the
active lens, not the entity kind. **"Why" verbosity:** one dimmed line per
variant.

---

## Superseded

### Dwell-to-open bar

BL-200's dwell-to-open — holding the pointer still filled a thin progress bar at
the card's foot, then opened the Selection surface on the hovered entity — is
**retired**, not merely superseded. Hovering never opens the Selection band;
clicking is the only opener. The original design, for the record: a
*pre-open indicator* hosted by this transient tooltip rather than the opened
card's header (Ben, 2026-07-23), shown only mid-dwell (strictly between empty
and full).

### Reveal-timing design

The pre-implementation design proposed **instant reveal for lightweight cards,
a ~450 ms delay for rich cards**, with depth (lightweight vs rich) a per-kind
hint on one primitive. The two-phase glance→stick model above replaces it: one
delay to appear, a second to stick, and depth keyed on the **lens** rather than
a caller hint. The instant-vs-delayed split survives only as chrome tooltips
(instant) vs the entity card (delayed).

### `selection_kind` dispatch through the shared builders

The original design called for `draw_hover_card(const world&, entity_id hovered)`
to classify by `selection_kind_of` and dispatch to the `entity_summary.hpp`
builders (`draw_body_summary`, `draw_tile_summary`, …) — the same content source
as the then-stat-block Selection element, serving a seven-kind table (body,
tile, building, market, resource pip, unit/convoy, route/lane) across every
canvas and ledger. Two things moved under it: the Selection element **stopped
being a stat block** (SELECTION.md § Removed), and the card keys content on the
**lens**, which the builders do not see. The dispatch is `draw_hover_content`
(above); the `entity_summary` builders remain the Tile Ledger's content.

---

## Notes

- The card has no spec-level styling beyond `palette` and the shell's ImGui
  theme; the production shell's retained-mode equivalent is a later concern.
- Text-wrap behaviour inside the 200 px card is within scope of BL-215
  (text-wrap render audit) — see LAYOUT.md § Container vocabulary.
