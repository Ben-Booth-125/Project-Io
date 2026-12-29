-- BL-1808 (space lens roster), on BL-1796 (space lenses rework): the Circumplanetary
-- and Solar strips carry three lenses, Supply routes, Market and Survey (Ben, 2026-12-03, 2026-12-29).
-- Scarcity and Reach left the space strips: armed there by the keyboard
-- cycle they draw nothing and caption nothing. Supply routes is the convoy view:
-- the rockets in flight and the standing lanes draw under it, and not without it. Survey washes each body with ground by the player's
-- mapped and prospected shares and says so in its caption (LENSES.md § The space
-- rungs' answers).
--
-- Also captures BL-1795 (space assets orbit): two frames of the Circumplanetary
-- rung a few sim days apart, the near-space fixture's satellites and station
-- riding their orbits between them.
--
-- verify.space_lens() returns the armed lens, how many marks it drew on the space
-- rung's last primary frame and the caption it drew ("title | line") - what the
-- screen shows, nothing more.
--
-- Run with: ProjectIo --verify scripts/verify/space_lenses.lua

verify.goto_surface("home")
verify.frames(2)

-- The moon mapped whole and nothing prospected, and a rocket in flight between two
-- bodies (BL-1923).
local bp = verify.base_prospect_fixture()
verify.expect(bp.staged, "the base fixture staged the moon and its rovers")
verify.seed_convoy("home", "asteroid", "iron_ore", 50.0, 0.5, true)

verify.command("ascend")
verify.frames(2)
local staged = verify.near_space_fixture()
verify.expect(staged.satellites >= 1, "the near-space fixture staged satellites")
verify.mouse(-1, -1)
verify.frames(2)

local function arm(name)
    verify.set_overlay(name)
    verify.frames(2)
    local l = verify.space_lens()
    print(string.format("space_lenses: %-14s lens=%-13s marks=%-3d caption=%s", name, l.lens, l.marks,
                        l.caption))
    return l
end

local function has(s, needle)
    return string.find(s, needle, 1, true) ~= nil
end

-- The retired space lenses: no marks, no caption, on either rung.
local function retired_draw_nothing(rung)
    for _, name in ipairs({ "scarcity" }) do -- Reach, Supply-routes retired (BL-1831)
        local l = arm(name)
        verify.expect(l.marks == 0 and l.caption == "",
                      name .. " draws nothing on the " .. rung .. " rung (it left the space strip)")
    end
end

-- ── Circumplanetary ──
local none = arm("none")
verify.expect(none.marks == 0 and none.caption == "", "no lens: no convoy marks, no caption")
verify.capture("space_lenses_circum_none")

retired_draw_nothing("Circumplanetary")

local supply = arm("supply")
verify.expect(supply.lens == "supply", "Supply routes arms on the Circumplanetary rung")
verify.expect(has(supply.caption, "Supply routes |"), "Supply routes captions itself")
verify.expect(has(supply.caption, "1 rocket in flight"), "the staged rocket is counted")
verify.capture("space_lenses_circum_supply")

-- The near-space fixture's station has opened no market until a month closes.
local market = arm("market")
verify.expect(has(market.caption, "Orbital markets |"), "Market captions itself in space")
verify.capture("space_lenses_circum_market")

local survey = arm("survey")
verify.expect(survey.lens == "survey", "Survey arms on the Circumplanetary rung")
verify.expect(survey.marks >= 2, "Survey washes the home world and the mapped moon")
verify.expect(has(survey.caption, "Survey |"), "Survey captions itself")
verify.expect(has(survey.caption, "mapped in part, 0 prospected"), "the moon reads mapped, nothing prospected")
verify.capture("space_lenses_circum_survey")

-- stage_prospect acts on the ACTIVE body: stand on the moon, prospect one
-- province, and come back up to the home world's Circumplanetary rung.
verify.goto_surface(bp.body)
verify.frames(2)
local pro = verify.stage_prospect(1)
verify.expect(pro == 1, "one province of the moon prospected")
verify.goto_surface("home")
verify.command("ascend")
verify.mouse(-1, -1)
verify.frames(2)
survey = arm("survey")
verify.expect(has(survey.caption, "mapped in part, 1 prospected"), "the prospected moon reads in the caption")
verify.capture("space_lenses_circum_survey_prospected")

-- BL-1795: the assets ride their orbits with the date.
verify.set_overlay("none")
verify.frames(2)
local before = verify.circum_assets()
verify.capture("space_assets_orbit_t0")
verify.day_step(3)
verify.frames(2)
local after = verify.circum_assets()
verify.capture("space_assets_orbit_t3")
local moved = 0
for _, a in ipairs(before) do
    for _, b in ipairs(after) do
        if a.id == b.id and not a.in_transit and ((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2) > 1.0 then
            moved = moved + 1
        end
    end
end
print(string.format("space_lenses: %d of %d assets moved along their orbits in 3 days", moved, #before))
verify.expect(moved >= 1, "assets advance along their orbits with the date")

-- ── Solar ──
verify.command("ascend")
verify.frames(3)

none = arm("none")
verify.expect(none.marks == 0 and none.caption == "", "no lens on Solar: no convoy lines, no lanes, no caption")
verify.capture("space_lenses_solar_none")

retired_draw_nothing("Solar")

supply = arm("supply")
verify.expect(has(supply.caption, "Supply routes |"), "Supply routes captions itself on Solar")
verify.expect(has(supply.caption, "1 rocket in flight"), "the staged rocket is counted on Solar")
verify.expect(supply.marks >= 1, "Supply routes draws on the Solar rung")
verify.capture("space_lenses_solar_supply")

survey = arm("survey")
verify.expect(survey.marks >= 2, "Survey washes the home world and the moon on Solar")
verify.expect(has(survey.caption, "Survey |"), "Survey captions itself on Solar")
verify.capture("space_lenses_solar_survey")

verify.set_overlay("none")
