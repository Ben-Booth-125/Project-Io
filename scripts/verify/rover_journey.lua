-- BL-1830 (rover journey progress; docs/ui/ledgers/convoys.md § Space journeys).
--
-- A rover launched to another body travels for months; the Convoys ledger gives it a
-- row - Rover, from body -> to body, a progress bar at its share of the journey and
-- the days left - that advances DAY BY DAY, and leaves the list when the rover lands.
--
-- Staging: verify.space_ledger_fixture (technology, a staffed pad with banked boost,
-- money, a stocked shelf). The launch itself is a press on the Space ledger, as the
-- player makes it; the row is read off verify.convoy_journeys, which reports what the
-- ledger drew this frame and nothing else.

verify.goto_surface("home")
verify.clear_selection()
verify.set_overlay("none")
verify.mouse(-1, -1)
verify.frames(3)

local fails = 0
local function check(cond, msg)
    if cond then print("rover_journey: PASS " .. msg)
    else print("rover_journey: FAIL " .. msg); fails = fails + 1 end
    verify.expect(cond, msg)
    -- A Debug run is long; flush so a log read mid-run shows how far it got.
    pcall(function() io.stdout:flush() end)
end
local function press(x, y)
    verify.click(x, y)
    verify.mouse(-1, -1)
    verify.frames(3)
end
local function led() return verify.space_ledger() end
local function journeys()
    verify.frames(2)
    return verify.convoy_journeys()
end

-- ONE ECON STEP FIRST. The --verify world is not settled, so before its first step the
-- world's tick (what a launch stamps as its departure) and the app's step counter (what
-- the next step stamps) disagree, and the first step jumps several ticks - landing any
-- transit at once. In play the settle leaves them in step; one step does the same here.
verify.econ_step(1)
verify.frames(2)

local fx = verify.space_ledger_fixture()
check(fx.ok, "the fixture staged a pad and a stocked shelf")

-- 0. Before any launch the ledger has no journey row.
verify.show_panel("convoys", true)
check(#journeys() == 0, "no journey rows before a launch")
verify.show_panel("convoys", false)
verify.frames(2)

-- 1. A rover to another body's surface, through the Space ledger's press.
local sx, sy = verify.nav_slot(9)
assert(sx, "rail slot 9 was not drawn")
press(sx, sy)
check(verify.pointer_target().open_panel == "space", "slot 9 opens the Space ledger")
local l = led()
press(l.class_presses[4].x, l.class_presses[4].y) -- Rover
-- The cheapest surface off the home body: the nearest climb, a moon where there is
-- one, so the journey runs months rather than a year of Debug day steps.
local target, best = nil, nil
local candidates = {}
for _, n in ipairs(led().node_rows) do
    if n.kind == 0 and n.body ~= fx.home_body then candidates[#candidates + 1] = n.body end
end
for _, body in ipairs(candidates) do
    for _, n in ipairs(led().node_rows) do
        if n.kind == 0 and n.body == body then
            press(n.x, n.y)
            local cost = led().launch_cost
            if best == nil or cost < best then best = cost; target = n end
            break
        end
    end
end
check(target ~= nil, "another body's surface is a rover destination")
if target == nil then
    verify.expect(false, "rover_journey: no destination; stopping")
    return
end
press(target.x, target.y)
l = led()
check(l.launch.enabled, "the rover's quote is clear: " .. tostring(l.launch.reason))
press(l.launch.x, l.launch.y)
check(led().message == "Launch: done.", "Launch rover: " .. tostring(led().message))
press(sx, sy) -- close the Space ledger (toggle)

-- 2. The Convoys ledger draws the journey.
verify.show_panel("convoys", true)
local j = journeys()
check(#j == 1, "one journey row after the launch (" .. #j .. ")")
if #j ~= 1 then return end
local r0 = j[1]
print(string.format("rover_journey: %s %s -> %s, share %.3f, %d days left, bar '%s'",
    r0.what, r0.from, r0.to, r0.share, r0.days_left, r0.overlay))
check(r0.what == "Rover", "the row names the rover")
check(r0.from ~= r0.to and r0.from ~= "?" and r0.to ~= "?", "the row names both bodies")
check(r0.days_left > 0, "a rover in flight has days left (" .. r0.days_left .. ")")
check(r0.share >= 0 and r0.share < 1, "the share starts short of the end")
check(r0.overlay:find("days") ~= nil, "the bar states the days left: " .. r0.overlay)
verify.capture("rover_journey_launched")

-- 3. Day by day: ten days on, the share rises and ten days fewer remain.
verify.day_step(10)
local j1 = journeys()
check(#j1 == 1, "the row stays while the rover travels")
if #j1 ~= 1 then return end
local r1 = j1[1]
print(string.format("rover_journey: +10 days: share %.3f, %d days left, bar '%s'", r1.share, r1.days_left, r1.overlay))
check(r1.share > r0.share, string.format("the share rose: %.3f -> %.3f", r0.share, r1.share))
check(r1.days_left == r0.days_left - 10,
    string.format("ten days fewer remain: %d -> %d", r0.days_left, r1.days_left))

-- One day more moves it one day.
verify.day_step(1)
local r2 = journeys()[1]
check(r2 ~= nil and r2.days_left == r1.days_left - 1, "one day on, one day fewer")
check(r2 ~= nil and r2.share > r1.share, "one day on, the bar moves")
verify.capture("rover_journey_midway")

-- 4. Day by day to the landing: every day the count falls by exactly one, it reaches
--    zero ("lands today") on the promised day - the day the last month's cursor reaches
--    its end - and the rover lands at that month's close. verify.day_step runs a close
--    at the START of the next day stepped (the live day loop runs it the same day), so
--    here the row is gone one step after the promised day. The count is the truth, not
--    an estimate. The walk is capped past the stated days.
local promised = r2.days_left
local prev, walked, steady, last_seen = r2.days_left, 0, true, nil
while walked < promised + 5 do
    verify.day_step(1)
    walked = walked + 1
    local jj = journeys()
    if #jj == 0 then break end
    if jj[1].days_left ~= prev - 1 then
        steady = false
        print(string.format("rover_journey: day %d: %d days left after %d", walked, jj[1].days_left, prev))
    end
    prev, last_seen = jj[1].days_left, jj[1].overlay
    if jj[1].days_left == 1 then verify.capture("rover_journey_last_day") end
end
print(string.format("rover_journey: promised %d days, landed at the close after day %d (last bar '%s')",
    promised, walked - 1, tostring(last_seen)))
check(steady, "each day the count fell by exactly one")
check(walked == promised + 1, string.format(
    "the rover landed at the close of the day the row promised (day %d vs %d)", walked - 1, promised))
check(last_seen ~= nil and last_seen:find("lands today") ~= nil,
    "on the promised day the bar read 'lands today' (" .. tostring(last_seen) .. ")")
check(#journeys() == 0, "the row is gone once the rover lands")
verify.capture("rover_journey_landed")

print(string.format("rover_journey: %d failure(s)", fails))
