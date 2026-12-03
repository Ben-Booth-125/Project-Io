# Space playtest — round four click list (2026-12-03)

A draft, not authority. Round four checks round three's fifteen findings (BL-1807..1822). Calls
taken on your behalf are in NEEDS_REVIEW (NR-1293..1308).

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua` on this
build (save v109; older saves still load).

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

Seed 0 opens in 1999, is staged, runs a year through the day loop, and saves in **early 2000**.
It is a Compact world: the save script builds through code, not the New Game menu.

## A — New Game

1. Main menu → **New Game**: the System size row reads Compact / Standard / Expansive, Standard
   selected. "Bodies: 5 (fixed)" is gone (BL-1822, solar system size).
2. Start a Standard game. On Solar you should see a gas giant with moons. Press the giant: it
   offers orbits only, no surface.

## B — The 3D space canvases

3. **Circumplanetary**: the planet is a lit globe turning once a game day. Scroll the wheel: zoom
   rises and the camera tilts with it, flat at the far end to about 50° close in (BL-1809, space
   views depth). The node rings draw as tilted ellipses.
4. Moons and other bodies are dimmer the less you have prospected: an unprospected body sits at
   25% brightness. **Is the floor too dark?** (NR-1304.)
5. **Solar**: the same tilt with zoom; the star and the giants at full brightness.
6. Press the station: its 3D model turns in the bottom-left panel (BL-1810, station 3D render).
   A rival's station shows plain blocks.
7. With sound on, zoom close to one of your ships while it moves: a quiet engine hum that fades as
   you pull away (BL-1814, space engine sound). Ships no longer chirp on launch/arrival on the
   space rungs.

## C — Orders and fleets

8. Select your Frigates, **right-click** a body on Circumplanetary or Solar: they move to its low
   orbit (Landers only: its surface). Over budget, a tooltip says why (BL-1813, right-click move).
9. **Refuel** the Frigates twice: the second press reads "tank full", one line for the fleet
   (BL-1812, refuel fleet message).
10. Press a single ship's name: its card now has the fleet card's frame (BL-1811, ship card like
    fleet).
11. The Frigate's card shows its ordnance. Military → Recruit → Space → **Raise**: it should go
    now (BL-1818, frigate ordnance). Only hulls with a saved design raise; the others say "No saved
    design: open the design canvas".

## D — Space ledger and designer

12. Space ledger → Launch: with two or more working pads a **pad selector** appears; boost,
    destinations and quote follow it (BL-1807, pad boost selector).
13. Space ledger → **Prospecting**: each body row names its prospectors and their rate, or what to
    send (BL-1815, prospecting tab actions).
14. Military → Design → Space: one header, one line per design. Rename a design; mark one
    Obsolete and check it leaves the Recruit list (BL-1819, space designer tidy).

## E — Lenses, prospecting, bases, roads

15. Space lens strips now carry only **Supply routes** and **Survey** (BL-1808, space lens roster).
    Convoys and lanes draw only under Supply routes.
16. The moon now has **148 provinces**, sized like home's (BL-1821, off-world province size). The
    save's two Landers and one Survey satellite prospected **36 of them** in the year (3 a month).
17. Prospecting: a province a month per prospector, +1 per Survey satellite at the body, drawn at
    random (BL-1820, prospecting pace).
18. Found base: Confirm now sits **above** the site list (NR-1308). Try to found a third base: it is
    refused at the limit of 2 (BL-1817, base limit by tech).
19. Lay a road onto neutral moon ground: the tile becomes yours (BL-1816, neutral road claim).

## F — Known, not in this build

- Rival roads do not claim neutral ground: that widens the AI, NR-1301 asks you.
- No door to the design canvas from the pad card or station yet (BL-1805, space design doors).
- Space plants may sit idle at base prices (BL-1803, space goods margin).

## Notes

(Space for Ben's findings.)
