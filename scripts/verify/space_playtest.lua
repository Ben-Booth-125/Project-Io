-- The space playtest save (Ben, 2026-12-02): a mock campaign around the year 2000 with
-- the player nation already in space, written to space_playtest.iosave for a live
-- click-through (load it with --load and play on). The click list is
-- docs/development/drafts/SPACE_PLAYTEST.md.
--
-- Seed 0, epoch 2000, folded to the nation-owned ground (the war_saturated pattern).
-- Staged straight into the stores by the existing space fixtures, nothing simulated:
--
--   space_ledger_fixture  every Digitisation node (the space side of each pick-one pair),
--                         40 astronauts, a 5M treasury floor, a launch pad and astronaut
--                         training centre on the capital, a deep shelf of spacecraft
--                         components and propellant at the home market.
--   hold_early_space(3)   Early Space rings 1-3 held; the ring-4 majors (Landers, Orbital
--                         Tugs, Cruisers, Ice Extraction, Electrolysis Plants, Orbital
--                         Defence Battery) left to research live.
--   near_space_fixture    two satellites in home low orbit, a station core with a research
--                         module in high orbit, a rival navigation satellite, and a survey
--                         satellite in transit to the moon's L4.
--   space_fleet_fixture   a Frigate design, two Frigates idle in home low orbit, one in
--                         transit to the moon, a rival Frigate in high orbit, debris there.
--   base_prospect_fixture the moon mapped; a passenger lander (with colonists) and a cargo
--                         lander (with a base kit) landed on it; a passenger lander idle in
--                         home low orbit.
--
-- A mock, not a history: the year names the calendar only, and nothing here ran forty years.

local SEED, EPOCH, ES_RING = 0, 2000, 3

verify.new_world(SEED, EPOCH)
verify.fold_world()
verify.goto_surface("home")
verify.set_overlay("none")

local led = verify.space_ledger_fixture()
print(string.format("space_playtest: ledger fixture ok %s, staged %d, pad %s, astronauts %d",
                    tostring(led.ok), led.staged or 0, tostring(led.pad), led.astronauts or 0))
assert(led.ok, "space_ledger_fixture refused (no pad or no home shelf)")

local es = verify.hold_early_space(ES_RING)
print(string.format("space_playtest: Early Space nodes held %d (rings <= %d)", es, ES_RING))

local ns = verify.near_space_fixture()
print(string.format("space_playtest: near space - satellites %d, stations %d",
                    ns.satellites or 0, ns.stations or 0))

local fl = verify.space_fleet_fixture()
print(string.format("space_playtest: fleets - units %d (%d in transit), debris %s",
                    fl.units or 0, fl.in_transit or 0, tostring(fl.debris)))

local bp = verify.base_prospect_fixture()
print(string.format("space_playtest: moon base kit staged %s on %s", tostring(bp.staged), tostring(bp.body)))

assert((ns.satellites or 0) > 0 and (fl.units or 0) > 0 and bp.staged,
       "a space fixture staged nothing")

assert(verify.save("space_playtest.iosave"), "save failed")
print("space_playtest: saved space_playtest.iosave")

-- Two frames for the record: the home rung and the solar rung.
verify.command("ascend")
verify.frames(3)
verify.capture("space_playtest_circum")
verify.command("ascend")
verify.frames(3)
verify.capture("space_playtest_solar")
