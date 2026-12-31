# Diplomacy — design Q&A

> **Working design doc** for the ledger-mockup pass. Settled where marked; strawman elsewhere.
> Menu slot: **rail slot 8**, under the Diplomacy glyph (`../MENU.md`) · Source: `src/ui/diplomacy_ledger.cpp` ·
> Mock table(s): none yet.
> Host: shell fold-out column, ~380px @1720 (derived — `shell_column_width(disp.x)`, 380–460 by resolution).

Asked for by Ben (2026-10-30): *"the basic diplomacy ledger and mechanics for declaring war. We want
to score nations sentiments to each other, and display them for diplomacy."* The model it serves is
`../../politics/RELATIONS.md` — the sentiment substrate, stance (§ 1), embargo (§ 3), standing (§ 4),
Alarm (§ 6) and war (§ 7).

## 1. Top question — the one thing this answers at first glance

**"Who could I fight, who might fight me, and what would it cost?"**

It earns a rail slot under `../MENU.md` § Menus are broad ledgers: every nation is in its selector, and every
war in the world is listed. This slot held the corporation stance surface until the corporations retired
(Ben, 2026-10-23); this is its subject at the nation grain.

**What it is NOT.** It does not answer "where are my units": the canvas and the unit cards do. It
does not show a rival's treasury, which is private (`../../economy/FINANCE.md` § Disclosure). Nor
does it hold any law but the embargo press, which is a door onto the law verb (§ 4).

## 2. Sub-levels — views & default

Two views behind a `nav_button` strip, inside `foldout_begin("Diplomacy")`.

| View | Answers (one question) | Content |
|---|---|---|
| **Nations** *(default)* | "How does each nation stand with me, and what would a war with it cost?" | A **dropdown selector of nations (Ben, 2026-11-05)**, with the chosen nation's detail and presses open below it. A press on a nation under the Nations lens chooses it here (§ 3). |
| **Wars** | "Who is fighting whom, and how is each war going?" | Every war in the world, the player's first, then truces with their time left. |

**Why Nations is the default.** The ledger exists to inform a choice about a nation; Wars is the
world's state.

### Nations — the chosen nation's summary

- **Name and stance chips**: *you → them* (hostile, friend, offer pending) and *them → you*.
- **Their sentiment toward you**: Access, Trust and Alarm, each a signed bar with a trend arrow
  over the last four ticks. Hovering a bar names its largest contributing conduct; a seeded row names
  the war that seeded it, with its region and year (RELATIONS § Where a grudge lands).

The selector lists hostile nations first, then by Alarm toward you, highest first.

### Nations — the chosen nation's detail (extras ruled by Ben, 2026-10-30)

- **Your sentiment toward them** — the same three bars, the other direction.
- **Power comparison** — their reach and market share (public), their GDP (public), beside yours.
  Then **forces (Ben, 2026-12-29)**: the number of land units and an estimate of their **military
  strength**, technology included and shown to two figures; then air wings and ships by number, each
  with its worth in full wings or full ships on the hover, because neither shares a scale with a land
  unit. Then **front strength**: your summed strength on the fronts you share against theirs, on the
  same terms, or "no border". A treasury and what a nation has researched stay private.
- **Trade exposure** — the share of your imports that come from them, and of your exports that go
  to them. This is what a war would cut, since hostile cargo is intercepted (RELATIONS § 1).
- **Friendship** — Offer, Withdraw, or Accept an offer they made, read from the offer table.
- **Embargo** — Embargo or Lift. The press enacts or repeals the embargo law against this nation
  (RELATIONS § 3: an embargo's author is a law). It is a door onto the law verb, not a second path.
- **Declare war** — opens the declaration (below). Disabled with its reason during a truce, or when
  already at war. While at war, the row shows the war's score instead and offers **Offer peace**.

### The declaration (RELATIONS § 7)

Pressing Declare war turns the chosen nation's detail into the declaration, in place:

- **Goals.** The canvas marks the target's provinces, every one a possible goal, its capital
  included (Ben, 2026-10-30). Clicking one toggles it, to at most three.
- **Justifications** — every opening justification, each marked as holding or not.
- **The price** — the Trust fall and Alarm rise with every other nation, summed, updated as goals
  change.
- **Whose opinion turns (Ben, 2026-11-19; RELATIONS § 7, "The preview says whose opinion turns").**
  One row per nation whose Trust or Alarm band toward you would change, as words (*Kesh: Favourable
  → Wary*), band changes toward the hostile end first, neighbours marked. The row's hover gives the
  figures. Below them, **May join them** and **May join you**, a nation per row. A nation whose band
  holds and who would join neither side has no row.
- **Declare** commits through `declare_war`; **Cancel** leaves everything as it was.

The right-click declare-and-attack opens this same declaration, with the attacked province chosen.

### Wars — the rows

A front pin's press opens this tab on its war (`../LAYOUT.md` § Pinned items). Each war shows its two sides and the war score as a centred bar. Every war is public (Ben,
2026-10-30).

**Goals are rows, one each (Ben, 2026-11-19).** A goal's row is its province, a state word and a
progress bar: the share of the province's tiles the side that named it holds. The word is **Held**
when that side holds the province, **Contested** when it holds some of its tiles, and **Not held**
otherwise. On a war the player is in, goals group under **Taking** (the player's side's goals) and
**Defending** (the other side's). Pressing a goal row centres the map on its province. Each side's
exhaustion and the days since the war opened are the score bar's hover, not lines. A war the player
is not in is one line, its sides and its score bar, and a press expands it to the same rows. Every
explanation is a tooltip (`military.md` § Explanation is a tooltip holds for this ledger too).

On a war the player is party to:

- **Offer peace** — white peace, or cession of named goals the receiving side holds. Terms that would
  take the loser's last province are allowed and marked: the loser's nation ends (RELATIONS § 7,
  Ben, 2026-11-09). **Impose**
  replaces Offer while the score is 100 in the player's favour. For four months after the other
  side refuses the player's offer, **Offer peace** is disabled, its tooltip naming the months left
  (RELATIONS § 7, the offer cooldown). The composer says what imposing would take, the score it
  stands at, and when the terms would end the loser's nation (Ben, 2026-11-09).
- **Answer** — on a war declared against the player that it has not yet answered: name goals among
  the declarer's provinces. Answering is free. The declaration already made the player hostile, so
  Answer adds goals, not the right to fight (Ben, 2026-11-09). The front card and the war notice both open it (Ben,
  2026-11-09; `../SELECTION.md` § The front element, `../LAYOUT.md` § War notice).
- A pending offer from the other side shows its terms with **Accept** and **Refuse**.

## 3. Lens on open

**Nations (Ben, 2026-11-05).** Opening the ledger's Nations view arms the Nations lens, and closing it
disarms the lens. A press on a nation with the lens active navigates this ledger to that nation,
opening it if it is closed (`../LENSES.md` § The Nations lens). The Wars view stays as it is, so
leaving Nations for Wars disarms the lens too. The lens paints only on the Planetary canvas: opened on
Solar or Circumplanetary it stays armed and paints when the player descends, and a press there navigates
nothing. A press on the player's own nation selects it and moves nothing here, since the selector holds
only other nations; an open declaration keeps the ledger where it is. During
the declaration only, the canvas marks the provinces that may be goals,
and the ones chosen. That is a mode of the declaration flow, as the placement lens is of the build
flow, not an `overlay_mode`.

## 4. Data sources

| Read | Source |
|---|---|
| Stance chips | `is_hostile` (each direction), `are_friends`, the offer table (`src/world/stance.hpp`) |
| Sentiment bars | `world::sentiment`, both directions; the largest contributor per row |
| Alarm | the Alarm dimension (RELATIONS § 6) |
| Power | `standing` reach and market share; GDP (`../../economy/FINANCE.md` § Disclosure) |
| Forces | `nation_military_estimate` (`../../military/MILITARY.md` § Technology and strength) |
| Front strength | the shared fronts (`../../military/MILITARY.md` § Fronts) and `public_unit_strength` of the units standing on them |
| Trade exposure | cargo landed between the pair over the last four ticks, as shares of the player's imports and exports |
| Embargo | `nation_embargoes`; the press is the `set_embargo` verb |
| Wars, offers, truces | the war record (RELATIONS § 7) |
| Presses | `declare_war`, the answer, the peace verbs, `offer_friendship` / `accept_friendship`, the embargo law — each an `ACTIONS.json` entry |

## 5. Toggle / close semantics

Standard: the rail icon toggles the ledger; re-clicking the active tab closes it; switching tabs is
a view change. The nation selector is a cross-cutting selector, exempt from the toggle rule. **Declare, Offer peace, Accept and Refuse are presses**:
they have no active state. **Embargo / Lift is a toggle** — its state is visible, and pressing it
while active lifts it. Cancel or Escape closes the declaration without effect.

## Settled (Ben, 2026-10-30)

- **War rules (NR-1101)**: any province may be a goal, capitals included; the score is half
  occupation and half battles; a side at 100 imposes; a truce lasts sixteen ticks; the defender's
  answer is free and names goals; only peace ends a war; a justification halves the price.
- **Rivals make peace too (NR-1100)**: they answer, offer, accept and impose, and so may cede ground.
- **The war is whole**: declaration with a price and justification, goals, score, exhaustion, white
  peace and cession (RELATIONS § 7).
- **Alarm is shown**, as the third sentiment bar.
- **Every declaration and war is public**, between rivals too.
- **Extras in the ledger**: power comparison with front strength, trade exposure, friendship offers in
  and out, the embargo press, and the active wars list. A per-factor "why this sentiment" panel was
  not chosen. Only the hover line remains, since an inherited grudge must name its cause.

## Open questions for Ben

1. The trend window (four ticks) and the trade-exposure window (four ticks) are strawman.
2. A declaration the player is party to raises the war notice (RELATIONS § 7, The public
   record; `../LAYOUT.md` § War notice). Should a pending peace offer *to* the player raise one
   too?
