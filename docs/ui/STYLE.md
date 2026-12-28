# Project Io — Chrome Style

> **Settles:** what every shell panel's frame looks like and how it is drawn · the chrome
> palette and which job each accent does · the type faces and the type scale · how a button,
> tab, table row and card show idle, hover, pressed, active and disabled · where the tokens
> live in code.
> **Not here:** where panels sit (LAYOUT) · what the hover card says and when it shows
> (TOOLTIP) · the glyph shapes (ICONS) · data colours on the canvas — goods, fronts, orders,
> lenses (`src/ui/presentation.hpp`, LENSES) · the ground art (RENDERING).
> **Confused with:** LAYOUT.md, TOOLTIP.md, design/GLOBAL_STYLE_SHEET.md.

The chrome is one frame, drawn the same way on every shell panel, in one palette and one
type pair. A surface never invents its own border, panel tone or title face: it asks for the
frame and reads the tokens. Settled by Ben on 2026-12-02 from the Io Chrome Board (palette A,
Chakra Petch titles, Plex Sans body, chamfer 8, bezel 4, wear 50, scanlines 80, notches on);
the exploration that led here is `design/GLOBAL_STYLE_SHEET.md` § Shell chrome sub-track.

## 1. Which surfaces take the frame

Every shell panel: the header strip, the nav rail, the fold-out ledgers, the Selection
element, the time panel, the minimap, and the hover cards (in the card form,
§ 2.6). A full-canvas takeover (the tech tree) sits inside the canvas rect and draws its own
background (§ 6); its own cards take the card form.

## 2. The frame

Drawn procedurally into the panel's draw list — no texture atlas. All lengths are UI pixels
and scale with the UI scale (`ui::px`), so the frame looks the same at every scale.

### 2.1 Outline

A rectangle with all four corners cut at 45°: **chamfer 8 px**. The chamfer is clamped to
half the shorter side, so a thin strip never inverts.

### 2.2 Bezel

A solid ring **4 px** wide in `bezel`, between the outline and the inner **well**. The well
is the same octagon inset by the bezel, its chamfer reduced by 0.6 × bezel. Content lays out
inside the well; the bezel is the panel's padding floor, not its padding.

Three hairlines give it depth, flat and hard-edged — no gradient, no blur:

- the outer edge in `bezel_hi`, 1 px (the lit lip);
- the well's edge in `bezel_lo`, 1.5 px (the step down);
- one `rule` line 1.5 px inside the well (the well's own rim).

### 2.3 Edge notches

Short recessed slots set into the bezel: 28 px long, `max(2, 0.38 × bezel)` deep, filled
`bezel_lo` with a `bezel_hi` hairline at 35%. On a horizontal edge longer than 160 px, two
slots sit at 22% and 78% of its length, top and bottom; on a vertical edge longer than
160 px, two at 30% and 70%, left and right. Shorter edges carry none.

### 2.4 Wear

Specks and scratches on the bezel ring only — never on the well, never over content.
**Wear 50:** one speck per 120 px² of bezel area (`area / 60 × 0.5`), radius 0.4–1.7 px,
half in `bezel_hi` and half in `bezel_lo`, opacity 35–85%; one short scratch (3–17 px,
0.7 px wide, 55%) per nine specks. Positions come from a generator seeded by the panel's
own stable id, so a panel's wear is identical every frame and every run — the frame is
deterministic chrome, not noise. Wear is clipped to the bezel ring.

### 2.5 Scanlines

Horizontal 1 px black lines every 3 px across the well, at **44%** opacity (scanlines 80 on
the board's 0.55 ceiling). They sit under the content and over the well fill.

### 2.6 The card form

Hover cards and any floating card (the tech card, § 7) take a lighter form of the same
frame: no bezel, notches or wear. Chamfer 0.7 × the panel chamfer (≈ 6 px); the well at 96%
opacity; a 1.2 px **amber** hairline outline; a 2 px amber tick along the top edge from the
first chamfer, up to 90 px or 40% of the width; scanlines at half the panel strength.

### 2.7 The screen edge

A side of a panel that lies on the edge of the screen carries no frame: no bezel, no
chamfer at its corners, no notches, no wear. The well runs to the last pixel, so the shell
closes against the screen with no gap and no border around the outside of the window; the
frame shows only on a panel's sides that face the canvas or another panel (Ben,
2026-12-03).

## 3. Palette

The ground under everything is `#0F0F14` (the settled clear colour).

| Token | Hex | Job |
|---|---|---|
| `bezel` | `#2A2D33` | The frame ring. |
| `bezel_hi` | `#4A4F58` | Lit edge, light wear, control hover border. |
| `bezel_lo` | `#15171B` | Step-down edge, dark wear, notch slots, pressed fill. |
| `well` | `#14161B` | Panel body. |
| `well_alt` | `#1A1D23` | Controls and insets inside a panel. |
| `rule` | `#2C3038` | Dividers, table rules, control borders. |
| `ink` | `#E6E2D8` | Primary text: bone, not white. |
| `mute` | `#8F949E` | Labels and secondary text. |
| `faint` | `#5C616B` | Disabled text, placeholders. |
| `amber` | `#E8A33D` | The active, the chosen, the earned: active slot, active tab, selection, a researched tech, the card outline. |
| `cyan` | `#3FC9E8` | The live data channel and the locked tech: rates, network status, effect figures. |
| `positive` | `#6EC878` | Gain, surplus, healthy. |
| `negative` | `#D86460` | Loss, deficit, refused. |

**Two accents only.** Amber and cyan are the chrome's only hues; positive and negative are
semantic, not accents. A chrome control's hover is a brightened frame (`bezel_hi`), never a
third hue. Data colours on the canvas keep their own palette and are not chrome.

## 4. Type

Three faces, bundled with the game under `assets/fonts/` with their OFL licences:

| Role | Face | Treatment |
|---|---|---|
| Titles and labels | **Chakra Petch** (Medium) | Capitals, tracked +0.16 em (labels +0.14 em). |
| Body | **IBM Plex Sans** | Sentence case. |
| Figures | **IBM Plex Mono** | Tabular digits, so columns line up. |

The scale is set from the UI base size `B` (the size the UI-scale setting resolves to), so
the restyle never shrinks text below what the player chose:

| Step | Size | Face |
|---|---|---|
| Panel title | 1.23 B | Chakra Petch, caps |
| Section title | 1.0 B | Chakra Petch, caps |
| Label | 0.9 B | Chakra Petch, caps, `mute` |
| Body | 1.0 B | Plex Sans, `ink` |
| Figure | 0.96 B | Plex Mono, tabular |

Every face loads at **1.12 ×** its step, so text reads large against the panels without
the panels growing: the UI scale, and every chrome length that follows it, stay at `B`. The
two Plex faces draw a smaller letter than the size says, so body and figures take a further
1.06 ×. At `B` = 16 px: body 19.0, figures 18.2, labels 16.1, section titles 17.9, panel
titles 22.0 px (Ben, 2026-12-03). A fallback face takes its step × 1.12 only.

## 5. Controls

A button is a `well_alt` plate with a 1 px `rule` border, its top-left and bottom-right
corners cut at 6 px. Label in Chakra Petch caps.

| State | Treatment |
|---|---|
| Idle | `well_alt` fill, `rule` border, `ink` label. |
| Hover | `bezel_hi` border, fill lifted 9% toward `ink`. |
| Pressed | `bezel_lo` fill and border, content 1 px down. |
| Active | `amber` border and label, no fill. |
| Disabled | `faint` label, border at 60%; a glyph at 38% opacity. |

- **Nav slot active** is the one filled control: solid `amber` with the glyph knocked out in
  dark (the settled filled-on-select slot). The toggle rule is unchanged.
- **Tabs** are buttons; the active tab takes the Active state.
- **Table rows**: header in label type over a `rule` line; row dividers `rule` at 60%; a
  hovered row is lifted 6% toward `ink`; a selected row is tinted 12% `amber`.

## 6. The tech tree background

The research ring sits in a **terraced basin**, after wide8: each cost ring is a flat filled
disc, a step lighter than the one outside it, from near the ground colour at the rim toward
`bezel` at the core. Each step carries a `bezel_hi` hairline on its lip and a 2 px
`bezel_lo` shadow line just outside it, so the rings read as plates stepping down, not as
guide lines. No third hue: the basin is greys only, and amber and cyan stay the node
states'. Links draw as a dark groove (`bezel_lo`, 3 px) under a 1 px `mute` line.

## 7. The tech card

Hovering a node shows a full **tech card** in the card form (§ 2.6), wider than the shared
hover card. It carries, top to bottom:

- an ID plate (the node id in figure type, amber-outlined) and the **tier marks** — one
  slanted amber tick per cost ring, outlined ticks for the rings it does not reach;
- the **branch glyph** in an amber-outlined square, beside the name (panel title) and the
  tree and branch (label);
- the **RP cost** as a figure in amber;
- what it **unlocks** (Ben, 2026-12-28: "rename advantage to unlocks"), grouped by theme - buildings,
  output bonuses, military kit, station parts, satellites, spaceship parts, launch and rocket
  bonuses, other effects, not in the game yet. A theme of one draws its row; a theme of several
  folds into one underlined line ("6 buildings") whose hover lists them in a nested card. A row: the figure in cyan, the subject in body type. A
  multiplier within ±50% reads as a percentage (×1.25 → +25%), a larger one as a factor
  (×1.5); one modifier over a list of goods is one row naming them; a mechanic effect has
  no figure, only its sentence; an effect whose system does not exist yet draws faint;
  a node with no effect rows shows its authored sentence split at each ';';
- what the node **leads to** — the nodes whose requirements it completes.

How the card appears, sticks and leaves is the shared card's (TOOLTIP.md); this section
owns only what it shows and how it looks.

## 8. Where the tokens live

One header, `src/ui/style.hpp`, holds every value in this doc — palette, frame metrics,
type ratios, control states — and the ImGui theme is built from it in place of ImGui's stock
dark theme. A surface that needs a chrome colour or size reads it from there; a literal
colour in a panel is a defect. Data colours stay in `presentation.hpp`.
