-- A Research Institute and a University say how many research points they make (Ben, 2026-12-24;
-- SELECTION.md § The building element's layout): on the building's card, as its method line.
verify.window(1920, 1080)
verify.econ_step(1)
local home
for _, b in ipairs(verify.buildings()) do
    if b.player and b.complete and not home then home = b end
end
verify.expect(home ~= nil, "the player has a building to stage beside")
local function check(kind, name, opts, want, shot)
    local id = verify.stage_building(home.x, home.y, kind, "", opts)
    verify.expect(id ~= 0, "staged a " .. kind)
    verify.clear_selection()
    verify.select_tile(home.x, home.y)
    verify.frames(3)
    -- Press the building's own row in the tile's list, the real press.
    for _, b in ipairs(verify.tile_card().buttons) do
        if b.label:find(name, 1, true) then verify.click(b.x, b.y); break end
    end
    verify.mouse(-1, -1)
    verify.frames(4)
    local c = verify.tile_card()
    print("research_building_points: " .. kind .. ": " .. tostring(c.method))
    verify.expect(c.method == want, kind .. " says '" .. want .. "'")
    verify.capture(shot)
end
check("research_institute", "Research Institute", {}, "Makes 30 research points / mo", "research_points_institute")
check("university", "University", {}, "Makes 60 research points / mo", "research_points_university")
