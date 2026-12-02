# Space playtest — click-through list (2026-12-02)

A live pass over the space surfaces on a staged save. A draft, not authority: the owning docs are
`economy/SPACE_ASSETS.md`, `military/SPACE_FLEETS.md`, `ui/CIRCUMPLANETARY.md`, `ui/SOLAR.md`,
`ui/SELECTION.md` § The space-unit element and `ui/ledgers/space.md`.

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua`.

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

Regenerate it with `.\build_rel\ProjectIo.exe --verify scripts/verify/space_playtest.lua`.

**What is staged** (seed 0, calendar opens 2000; a mock, nothing ran forty years):

- **Tech:** every Digitisation node held (the space side of each pick-one pair). Early Space rings
  1–3 held. Left to research: **Landers, Orbital Tugs, Cruisers, Ice Extraction, Electrolysis
  Plants, Orbital Defence Battery** and the ring-4 travel/quest nodes.
- **Ground:** a Launchpad and an Astronaut Training Centre on the capital tile. 40 astronauts.
  Treasury at least 5M. A deep home shelf of spacecraft components and propellant.
- **Near space:** observation and comms satellites in home low orbit. A station core in home high
  orbit with one research module. A rival navigation satellite in high orbit. A survey satellite
  in transit to the moon's L4.
- **Fleets:** a Frigate design. Two Frigates idle in home low orbit, one in transit to the moon. A
  rival Frigate in home high orbit, beside debris.
- **Moon:** mapped, not prospected. A passenger Lander (with colonists) and a cargo Lander (with a
  base kit) landed there. A passenger Lander idle in home low orbit.

Mark each line ✅ / ❌ / 🤔 with a note. "Probe" lines test a gap the docs already admit.

## A — Getting to space (the zoom ladder)

1. From the Planetary rung, zoom out to the Circumplanetary rung. The home world, its moons, low
   and high rings and the L-point diamonds draw.
2. Zoom out again to the Solar rung, and back down. The ladder is a toggle both ways.
3. Hover a ring line, a diamond and a slot-pip row. Each shows its node card.
4. Drag the bottom zoom slider on Circumplanetary and Solar.
5. Minimap lenses on Circumplanetary: Market, Scarcity, Supply. On Solar: Supply, Reach, Supply
   routes. Each one draws something legible.

## B — Satellites and stations (Space ledger, nav slot 9)

6. Open the Space ledger from the satellite glyph. Re-press it: it closes.
7. Tabs: Launch / Assets / Stations / Crew. Re-pressing the active tab closes the ledger.
8. **Assets:** the two satellites, the station and the in-transit survey satellite are listed.
9. Expand a satellite row and **Retask** its role. The canvas mark follows.
10. **Launch:** class Satellite, pick a role, a destination row, Launch. Treasury drops, the shelf
    drops, a new mark appears (in transit, then active).
11. Launch to a node whose slots are full. The refusal names why.
12. **Launch a Station core** to a free node. A second station appears.
13. **Launch a Crewed mission** and a **Rover** to the moon. What happens on arrival?
14. **Stations:** pick the station, pick an empty slot, **fit a module**. Then Remove one, and
    Move one to another slot.
15. **Templates:** save the layout by name, apply it to the second station, delete it.
16. **Upgrade to 7x5** — does the truss launch's cost show and land?
17. **Crew:** the 40 astronauts read sensibly against the station's crew.
18. On the canvas, click a satellite mark and the station mark. The Selection band shows each.
19. Hover a rival's navigation satellite. Its card names the owner, and says no more than it should.

## C — Fleets (Circumplanetary canvas + Selection band)

20. Click the Frigate fleet mark in home low orbit. The band shows the lead unit and a row per unit.
21. Press a unit row: that unit becomes the selection.
22. **Move:** arm it, read the destination list (Δv and days, cheapest first, over-budget greyed).
    Pick the moon's low orbit and read "Move costs Δv x of y". Confirm.
23. **Whole fleet** move: both Frigates go, held to the weaker budget.
24. Watch the in-transit Frigate arrive at the moon (run time forward).
25. **Dock** at your station's node, then **Undock**. **Refuel**, and where it is refused, read why.
26. Hover the rival Frigate and the debris at high orbit. Is debris legible on the node?
27. Move a Frigate into high orbit beside the rival. Does anything happen without a war? (Probe.)
28. Switch to the Solar rung with a Frigate in transit. Its mark draws there too.

## D — The moon base (Selection band, Lander cards)

29. Go to the moon's surface. Mapped ground draws terrain; deposits are hidden until prospected.
30. Select the landed passenger Lander. **Found base** lights: colonists and kit read against need.
31. Pick a province row (most habitable first), then **Confirm found base**. A base appears, and
    the moon's ground becomes yours.
32. Does the landed Lander prospect regions month by month? Check a region before and after.
33. Select the Lander idle in home low orbit. **Embark colonists** at home: the count, Confirm.
    Fly it to the moon and land it.

## E — Research and design

34. Open research (nav slot 4 or F9). The **Early Space** tab is open, not "(locked)".
35. Shift-click **Landers** to queue it; shift-click again to unqueue (the toggle).
36. Queue a ring-4 node and run time until it lands. The arrival notice reads right.
37. **Military ledger → Design → Space:** a row per hull (Hauler, Lander, Tug, Frigate, Cruiser).
    Expand Hauler, pick a drive, tanks and bay; unresearched items are greyed. **Save design.**

## F — Economy and time

38. Run a few months at speed. Upkeep for satellites, the station and the fleet lands in the
    monthly return (Finance), and nothing decays while paid.
39. The spacecraft components and propellant shelf drains on launch, and the price reacts.
40. Watch the rival nation. Does its AI take any space action of its own over a year?
41. Save (F5) and reload. Every staged asset, unit and base is where it was.

## G — Known gaps to probe (the docs say "no UI surface yet")

42. **Raise a new hull.** SPACE_FLEETS says hulls are raised at a pad or a shipyard. Look for the
    press on the Launchpad card. If none exists, that is a finding.
43. **Satellite Move.** No Space-ledger press yet: confirm it is absent rather than broken.
44. **Load / unload cargo** and **Bombard**: the band shows Bombard only on a missile-armed hull in
    low orbit. The staged Frigates carry the cheapest kit, so Bombard may never light.
45. **Signal delay:** is there any visible sign that a far asset lags?

## Notes

(Space for Ben's findings.)
