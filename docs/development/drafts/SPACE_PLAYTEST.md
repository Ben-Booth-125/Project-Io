# Space playtest — round five click list (2026-12-04)

A draft, not authority. Round five checks round four's ten items (BL-1823..1832). Calls taken on
your behalf are in NEEDS_REVIEW (NR-1309..1315).

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua` on this
build (save v110, which adds the space raise queue; older saves still load).

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

Seed 0 opens in 1999, is staged, runs a year through the day loop, and saves in **early 2000**.
It is a Compact world: the save script builds through code, not the New Game screen.

## A — New Game

1. The main menu no longer carries the size row. Press **New Game**: the setup screen shows
   **System size** Compact / Standard / Expansive, Standard chosen (BL-1827, system size in
   wizard).
2. Beside it a drawing of the system: 5, 12 or 20 bodies as you switch the size. **Reroll** draws
   a new seed and keeps the size. Reroll is on New Game only, not Quick Start (NR-1314).

## B — The 3D space canvases

3. **Circumplanetary**: zoom in much further than before, to 16× (it was 4×). Bodies stop
   growing at 4× their size (BL-1823, space zoom closer).
4. **Solar**: zoom in until about a tenth of an AU fills the screen.
5. Zoom right in on one of your ships: past the close-zoom mark the fleet mark gives way to the
   ship's 3D model. Press a ship or fleet: its model turns in the bottom-left panel (BL-1825, ship
   3D models).
6. Press the station: each module draws its own model — tanks, shipyard frame, habitat ring,
   panels and so on — not plain blocks (BL-1826, station module models).
7. With sound on, the engine hum is now a close-in sound: full only at close zoom near a moving
   ship, silent a little further out (BL-1824, engine sound closer).

## C — Raising space units

8. Military → Recruit → **Space**: the same table as Land, Air and Sea — one line per hull with
   build days, cost and Raise, no Design button (BL-1829, space recruit table).
9. **Raise at**: pick the launch site — a working pad, or a station with a Shipyard — as Land
   picks a military base. A Cruiser at a pad stays listed, greyed "Built at a Shipyard only."
10. Raise a Hauler: it appears under **Under construction** with its days left and joins after
    90 days (BL-1828, space raise build time). Frigate 180 days, Cruiser 360 (NR-1313).

## D — Rover journeys

11. Space ledger → Launch a rover to the moon. Open **Convoys**: a Rover row heads the list, with
    the route, a bar and the days left, e.g. "11%  80 days". It moves each day and goes when the
    rover lands (BL-1830, rover journey progress). Rovers count days; cargo counts months
    (NR-1315).

## E — Lenses and roads

12. The **Reach** and **Supply-routes** lenses are gone, from the keys and the keyboard cycle too
    (BL-1831, retire Reach and Supply routes). Supply routes still draws the standing lanes.
13. Rival roads may now claim neutral ground (BL-1832, rival road claim). In six seeds no rival
    road chose to, so you will likely not see one (NR-1309).

## F — Known, not in this build

- A trade's Hauler still appears at once; only raises wait (NR-1312).
- No door to the design canvas from the pad card or station yet (BL-1805, space design doors).
- Space plants may sit idle at base prices (BL-1803, space goods margin).

## Notes

Ben, 2026-12-04. Everything else passed.

- **Click 2:** the preview's bodies overlap → BL-1834 (wizard preview spacing).
- **Click 5:** the ship model should grow with zoom → BL-1835 (ship model grows with zoom).
- **Click 11:** rework Prospecting as a body dropdown plus a 2D map of prospected ground → BL-1836
  (prospecting body map).
- **Click 13:** investigate why rivals build no roads → BL-1837 (rival roads investigate).
- **Separately:** space units should cost about 3× → BL-1838 (space hulls cost triple).
