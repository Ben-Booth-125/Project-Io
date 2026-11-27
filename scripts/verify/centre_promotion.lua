-- Centre promotion is a build (Ben, 2026-11-25; docs/economy/POPULATION.md § Promotion is a
-- build; docs/ui/ledgers/construction.md § Population Centres — one row per tier).
--
-- What this check reads: the rows the Build door drew this frame, on the player's capital.
--   P1 the door draws a Population Centres fold of five rows, Outpost to Metropolis
--   P2 at most one of them presses - the tile's next tier - and every other names why not
--   P3 every row's pip names its threshold in people
--
-- Run with: ProjectIo --verify scripts/verify/centre_promotion.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.set_balance(5000000.0)

local cap = nil
for _, c in ipairs(verify.population_centres()) do
    if c.player_capital then cap = c end
end
verify.expect(cap ~= nil, "the player's capital is found")
if not cap then return end
print(string.format("centre_promotion: capital at (%d,%d), scale %d, %dk people",
                    cap.x, cap.y, cap.scale, cap.population))

verify.show_panel("build", true)
verify.select_tile(cap.x, cap.y)
verify.construction_view(0)
verify.frames(3)

local rows = {}
local door = verify.build_door()
for _, r in ipairs(door.rows) do
    if r.fold == "Population Centres" then rows[#rows + 1] = r end
end
verify.expect(#rows == 5, "P1 the Population Centres fold draws five rows: " .. #rows)

local presses = 0
for _, r in ipairs(rows) do
    local act, makes = "", ""
    for _, c in ipairs(r.cols) do
        if c.key == "act" then act = c.text end
        if c.key == "makes" then makes = c.text end
    end
    print(string.format("  %-24s | %s", r.name, act))
    if act:find("^Starts") or act:find("^Can't afford") then presses = presses + 1 end
    verify.expect(makes:find("%d+k people") ~= nil, "P3 '" .. r.name .. "' names its threshold: " .. makes)
end
verify.expect(presses <= 1, "P2 at most one tier presses: " .. presses)

-- The fold sits below the middle of the list; capture it.
for _, f in ipairs({ 0.45, 0.6, 0.75 }) do
    verify.scroll_panel("build_list", f)
    verify.frames(3)
    verify.capture(string.format("centre_promotion_%02d", math.floor(f * 100)))
end
