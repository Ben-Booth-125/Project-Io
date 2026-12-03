-- BL-1796 (space lenses rework): every lens on the Circumplanetary and Solar strips
-- draws an answer that changes the canvas at a glance (LENSES.md § The space rungs'
-- answers), and a lens with no answer on a rung draws nothing there.
--
-- Also captures BL-1795 (space assets orbit): two frames of the Circumplanetary
-- rung a few sim days apart, the near-space fixture's satellites and station
-- riding their orbits between them.
--
-- verify.space_lens() returns the armed lens and how many marks it drew on the
-- space rung's last primary frame - counts only.
--
-- Run with: ProjectIo --verify scripts/verify/space_lenses.lua

verify.goto_surface("home")
verify.command("ascend")
verify.frames(2)

local staged = verify.near_space_fixture()
verify.expect(staged.satellites >= 1, "the near-space fixture staged satellites")
verify.mouse(-1, -1)
verify.frames(2)

-- Circumplanetary: Market, Scarcity, Supply, Reach.
local function arm(name)
    verify.set_overlay(name)
    verify.frames(2)
    local l = verify.space_lens()
    print(string.format("space_lenses: %-14s lens=%s marks=%d", name, l.lens, l.marks))
    return l
end

verify.set_overlay("none")
verify.frames(2)
verify.capture("space_lenses_circum_none")

local reach = arm("reach")
verify.expect(reach.lens == "reach", "Reach arms on the Circumplanetary rung")
verify.expect(reach.marks == #verify.circum_nodes(), "Reach marks every node, covered or not")
verify.capture("space_lenses_circum_reach")

local market = arm("market")
verify.expect(market.marks >= 1, "Market tags at least the home body's markets")
verify.capture("space_lenses_circum_market")

local scarcity = arm("scarcity")
verify.expect(scarcity.marks >= 1, "Scarcity reads at least the home body's markets")
verify.capture("space_lenses_circum_scarcity")

arm("supply")
verify.capture("space_lenses_circum_supply")

-- Supply-routes has no answer on this rung: it draws nothing here.
local routes = arm("supply_routes")
verify.expect(routes.marks == 0, "Supply-routes draws nothing on the Circumplanetary rung")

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

-- Solar: Market, Scarcity, Supply, Reach, Supply-routes.
verify.command("ascend")
verify.frames(3)

reach = arm("reach")
verify.expect(reach.marks >= 1, "Reach rings at least the home body on the Solar rung")
verify.capture("space_lenses_solar_reach")

market = arm("market")
verify.expect(market.marks >= 1, "Market tags at least the home body on the Solar rung")
verify.capture("space_lenses_solar_market")

scarcity = arm("scarcity")
verify.expect(scarcity.marks >= 1, "Scarcity reads at least the home body on the Solar rung")
verify.capture("space_lenses_solar_scarcity")

arm("supply")
verify.capture("space_lenses_solar_supply")

arm("supply_routes")
verify.capture("space_lenses_solar_supply_routes")

verify.set_overlay("none")
