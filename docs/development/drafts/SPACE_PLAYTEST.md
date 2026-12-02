# Space playtest — round two click list (2026-12-02)

A draft, not authority. Round one's findings are filed as BL-1785..1791 and BL-1802 (fixes) and
sprint 70, BL-1792..1801 (space you can play). This round re-runs what round one could not reach,
and checks each fix.

## The save

`space_playtest.iosave` in the repo root, written by `scripts/verify/space_playtest.lua`.

```powershell
.\build_rel\ProjectIo.exe --load space_playtest.iosave
```

**What changed since round one** (BL-1791, space playtest economy). Seed 0 opens in 1999, is staged,
then runs a year through the day loop, and saves on **2000 Jan 1st**:

- **Pad boost banked to its cap** (1,500). It refills at 2.5 a day.
- **Astronauts at the cap** of your training centres, not over it.
- **The station** carries a Dock, a Fuel depot, Power, Habitation and Life support, fitted through
  the real verb, beside its Research module.
- **Every space unit refit** to its best researched drive and tanks. The Frigates sit at half tank,
  so Refuel has work.
- **Space industry** on your ground by the capital: 3 Propellant Plants, 2 Spacecraft Assembly
  Plants, 2 Fuel Refineries, an Alloy Works, an Electronics Lab and a Steel Mill. Their inputs are
  stocked deep; propellant and components are left thin, so the plants have a market.
- The year ran live, so prices, the pad's intake, the rival nations and the module launches are
  the world's own, not staged.

## A — Fixes to check

1. **Zoom slider gone** (BL-1785): no scale bar or slider at the bottom of Circumplanetary or Solar.
   The wheel still zooms.
2. **Bigger marks** (BL-1786): satellites, the station and fleets read at a glance on
   Circumplanetary, and are easier to hover and press.
3. **Boost readout** (BL-1788): Space ledger → Launch opens with `Boost b / cap (+2.5 a day)`. Each
   destination row shows the boost it needs, greyed with `~n days` when short.
4. Launch a satellite. It should now go. Then launch until boost runs short, and read the refusal:
   it names what the pad holds, what the launch needs, and the wait.
5. **Stations view:** the module list and Upgrade show `Needs N boost; B banked`.
6. **Satellites hold their orbit** (BL-1787): no way to move a satellite anywhere.
7. **Space upkeep line** (BL-1790): nation overview → the expenditure bar has a **Space** segment.
   Hover it for each class's monthly sum. (Round one: asset upkeep sat under **Upkeep**, not
   Inputs. Inputs holds the pad's daily boost buying.)

## B — Blocked last round, try again

8. Launch a **satellite**, a **station core**, a **crewed mission** and a **rover**. What happens on
   each arrival?
9. **Fit a module** to the station, then **Upgrade to 7x5**.
10. **Dock** a Frigate at your station (it is in home high orbit), then **Refuel** it there.
11. **Refuel** a Frigate in home low orbit, off the pad below.
12. **Move** a Frigate to the moon's low orbit. **Expect it greyed (over budget)**: the reach census
    puts the ring-2 Frigate at 5.7 of the 8.4-9.9 the trip costs, on every seed (NR-1286, A or B).
13. **Lander:** embark colonists on the Lander in home low orbit, fly it to the moon, land it. Its
    tank is full now; round one's was part-empty from the staging.

## C — The economy

14. Run a few months at speed. **Expect the Propellant and Spacecraft Assembly plants idle**: the
    save's year left all five at zero staff. Assembly has no margin at base prices, and one pad's
    draw (~50 propellant, ~25 components a month) cannot keep a plant busy (BL-1803, space goods
    margin). Confirm what the cards say about why.
15. Watch the propellant and components price at the home market as the pad draws.
16. Does the treasury hold up, with the space programme and the plants running?
17. **Second pass on the rivals (F40):** over a year, does any rival launch or build a pad?

## D — Known, not in this build

- The station and fleet Selection elements, space design canvas, Space recruit tab, prospecting
  rework, base siting, orbiting-body marks and lens rework are sprint 70. Their layouts wait on
  NR-1281..1285.
- Space units' upkeep, life-support rations and fuel-depot fills leave the treasury without
  showing in the return yet (BL-1802, space upkeep booked). The Space segment's hover says so.
- The reach census (BL-1789) may change hull figures after this save.

## Notes

(Space for Ben's findings.)
