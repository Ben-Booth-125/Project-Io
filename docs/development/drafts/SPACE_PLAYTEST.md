# Space playtest — round three click list (2026-12-03)

A draft, not authority. Round two's fixes are re-checked in A; sprint 70 (space you can play) is
B–F. Known gaps are in G.

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua` on the
sprint 70 build (save v108; older saves still load).

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

Seed 0 opens in 1999, is staged, runs a year through the day loop, and saves in **early 2000**:
pad boost banked to its cap, astronauts at the cap, a fitted station in home high orbit, every unit
refit to its best drive and tanks (Frigates at half tank), ten space-industry plants by the capital,
and two Landers on the moon (Zair Huhaidar) that spent the year prospecting it: **8 of its 443
provinces are prospected**.

## A — Round two, re-check

1. No zoom slider on Circumplanetary or Solar; the wheel zooms.
2. Space ledger → Launch: `Boost b / cap (+2.5 a day)`; launch a satellite; launch until short and
   read the refusal.
3. Nation overview → expenditure bar → **Space** segment. Hover it: assets, stations, space units,
   and "Rations and depot propellant". No "not in this bar" caveat any more (BL-1802, space upkeep
   booked).
4. Satellites cannot be moved.

## B — Space assets on their orbits, and the lenses

5. **Orbiting marks** (BL-1795): satellites, the station and idle fleets sit on their orbit ring and
   move along it as days pass, the way the moons do. Run at speed and watch them. Hover and press a
   moving mark.
6. **Lenses** (BL-1796): on Circumplanetary press Market, Scarcity, Supply, Reach in turn; on Solar
   also Supply routes. Each should change the canvas at a glance, and a caption at the left edge says
   what it drew (or that there is nothing).
   - Market and Scarcity use the good picked on the **Planetary** rung; there is no picker on the
     space rungs yet (BL-1804, space lens good picker).

## C — The station element

7. Press your station (home high orbit), or Space ledger → **Stations** → its row. The Selection band
   opens the station element (BL-1792): templates and the grid on the left, the budgets in the
   centre, the module list on the right. The Stations view is now just the list.
8. Press an empty slot, then a module: it fits (Dock and Shipyard only on an edge slot). Remove and
   Move a filled one. Save a layout as a template and apply it. **Upgrade to 7x5.**
9. Press a **rival's** station and a rival's satellite (BL-1793): the same frame, no levers, no crew
   or output shown. Hover a rival station: its card shows no crew.

## D — The fleet element and orders

10. Press your two Frigates in home low orbit (BL-1794): header, the fleet mark, the stat grid, a row
    per ship with a tick box and a Δv bar, the orders column on the right.
11. Tick one ship: orders now act on it alone. Untick: back to the whole fleet. Press a ship's name:
    its own card; **< Fleet** goes back.
12. **Refuel** both Frigates in home low orbit, off the pad below. They start at half tank (Δv 5.2);
    a full tank holds 10.3.
13. **Move** both to the moon's low orbit (about 9 Δv). **It should now go**: with the chemical drive
    at exhaust 18 the ring-2 Frigate reaches the moon on 16 of 16 seeds. Before refuelling, the move
    is greyed "(over budget)".
    - Separately: move one Frigate to home high orbit, **Dock** at your station, Refuel, Undock.
14. Orders land **at once**, anywhere: no "pending - no signal" line, no month's wait (BL-1801,
    signal delay retired).

## E — Prospecting and founding a base

15. Space ledger → **Prospecting** tab (BL-1798; the tab row wraps to a second line): the moon, its
    provinces prospected / total, the goods found. Press its row: the moon's Planetary canvas opens.
16. On the moon, the title reads `Prospected 8/443 provinces`.
17. Select the two Landers on the moon's surface → **Found base** (BL-1797). Only fully prospected
    provinces are offered. The canvas lights the candidate provinces; their deposits read before you
    found. Press one to pick its site, then found.
18. After founding: the base claims **its province only**; the rest of the moon stays neutral
    (NATIONS.md § Off-world bases). Zoom out: your territory on the moon is washed in your colour.

## F — Designing and raising ships

19. Military → **Recruit → Space** (BL-1800): the pad (and any station with a Shipyard) as
    candidates, the hulls each can raise, cost, boost or propellant need, and Raise — greyed with its
    reason where it cannot.
20. Press **Design** on a row, or Military → Design → a Space row (BL-1799): the space design canvas
    opens full-screen. Pick a hull, press a slot on the hull, choose a module, watch Δv empty/laden,
    mass and upkeep move. Save design.
21. Raise a unit from the pad.

## G — Known, not in this build

- No door to the design canvas from the pad card or the station element yet (BL-1805, space design
  doors).
- The space plants may still sit idle: assembly has no margin at base prices (BL-1803, space goods
  margin, waits on your figures).
- Prospecting runs one province a quarter; the moon has 443, so "fully surveyed" is far off.
  DISCOVERY.md still calls the rate open.
- A moon base's Electrolysis Plant may get no labour (BL-1806, space harness debt: a failing
  harness row older than sprint 70).
- Calls taken on your behalf are in NEEDS_REVIEW (NR-1287..1292): partition at first prospect, the
  orbit speeds, the lens caption, the saved space books, no Merge/Split on a space fleet, rivals
  found only on prospected ground.

## Notes

(Space for Ben's findings.)
