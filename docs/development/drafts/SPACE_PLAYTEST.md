# Space playtest — round six click list (2026-12-04)

A draft, not authority. Round six checks round five's five items (BL-1834..1838). Calls taken on
your behalf are in NEEDS_REVIEW (NR-1309..1317).

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua` on this
build (save v110).

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

Seed 0 opens in 1999, is staged, runs a year through the day loop, and saves in **early 2000**.
It is a Compact world: the save script builds through code, not the New Game screen.

## A — New Game

1. Press **New Game** and switch System size to Expansive: the preview's 20 bodies no longer
   overlap, and their labels sit on two rows (BL-1834, wizard preview spacing).

## B — The 3D ship model

2. Zoom in on one of your ships past the close-zoom mark: the 3D model now grows as you zoom
   further, up to about an eighth of the screen (BL-1835, ship model grows with zoom).

## C — Prospecting

3. Space ledger → **Prospecting**: a dropdown of every body that can be prospected. Pick one: a
   flat map of that body draws, showing only the provinces already prospected, in terrain colour
   (BL-1836, prospecting body map).
4. Pick a **second** body in the dropdown: the map changes to that body. No script has pressed
   this; it is yours to try.

## D — Cost

5. Military → Recruit → **Space**: every hull costs three times its old goods; a Hauler's line
   shows the tripled figures (BL-1838, space hulls cost triple).

## E — Rival roads

6. Look over a rival's ground near its network: rivals now lay roads to deposits one crossing
   from a road (BL-1837, rival roads investigate). Seed 0 lays about 120 in 60 months. No rival
   holds ground off its home body, so you will see none on the moon (NR-1317). Rivals do not
   lay roads toward neutral deposits; that waits on your call (NR-1318).

## F — Known, not in this build

- A trade's Hauler still appears at once; only raises wait (NR-1312).
- No door to the design canvas from the pad card or station yet (BL-1805, space design doors).
- Space plants may sit idle at base prices (BL-1803, space goods margin).
- The Military ledger's Raise check prints a failure on every run (BL-1833).

## Notes

Round five, Ben, 2026-12-04: everything else passed; the five items above came from it.

Round six, Ben, 2026-12-05: clicks 1, 3, 5 and 6 passed.

- **Click 2:** the in-step growth looked a little off → rolled back to the round-four square-root
  growth capped at 2× (BL-1835, ship model grows with zoom, cancelled).
- **Click 4:** only the moon appeared → the dropdown listed mapped bodies only; it now lists every
  body that can be prospected, mapped or not (a fix to BL-1836, prospecting body map).
