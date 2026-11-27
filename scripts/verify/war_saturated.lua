-- The saturated-front scenario (Ben, 2026-11-27; the standing rules' twelfth grant).
--
-- A war at scale, to look at rather than to assert on: seed 22, folded to the
-- nation-owned ground, the player nation at war with its land neighbour across the
-- longest shared front. `verify.war_fixture` fills both war chests (treasury, land
-- recruits, every good on each home shelf), raises PER_CLASS units of each land class
-- per front on both sides at their nearest bases, assigns them to the facing fronts and
-- sets those fronts to Push. The world then runs DAYS days, saves to
-- war_saturated.iosave (load it with --load and play on), and captures the front and
-- up to three battle viewers of the player's fights.
--
-- Asserts only that the fixture staged a war and that battles opened; everything else
-- is printed for a reader.

local SEED, PER_CLASS, DAYS = 22, 5, 45

verify.new_world(SEED)
verify.fold_world()
verify.goto_surface("home")
verify.set_overlay("none")

local r = verify.war_fixture(PER_CLASS)
assert(r.ok, "war_fixture refused: " .. tostring(r.why))
print(string.format("war_saturated: enemy %d; declare %s, answer %s, enemy hostile %s",
                    r.enemy, r.declare, r.answer, r.b_hostile))
print(string.format("war_saturated: fronts %d (enemy %d); raised %d (enemy %d); assigned %d (enemy %d); pushes %d",
                    r.fronts, r.enemy_fronts, r.raised.player, r.raised.enemy,
                    r.assigned, r.enemy_assigned, r.pushes))
local class_names = { [0] = "infantry", "motorised", "mechanised", "armour", "light armour", "artillery" }
print(string.format("war_saturated: bases %d (enemy %d); first refusal '%s' (enemy '%s')",
                    r.raised.player_bases, r.raised.enemy_bases, r.raised.player_refusal, r.raised.enemy_refusal))
for _, side in ipairs({ "player_by_class", "enemy_by_class" }) do
    local line = ""
    for k = 0, 5 do
        local n = r.raised[side][tostring(k)]
        if n then line = line .. class_names[k] .. " " .. n .. "  " end
    end
    print("war_saturated: " .. side .. ": " .. line)
end
assert(r.raised.player > 0 and r.raised.enemy > 0, "the fixture raised no units on one side")

-- Run the war, reporting the units on fronts and in fights as it goes.
local function census()
    local mine, theirs, on_front = 0, 0, 0
    for _, u in ipairs(verify.units()) do
        if u.player then mine = mine + 1 elseif u.owner == r.enemy then theirs = theirs + 1 end
        if u.on_front and (u.player or u.owner == r.enemy) then on_front = on_front + 1 end
    end
    return mine, theirs, on_front
end
for d = 5, DAYS, 5 do
    verify.day_step(5)
    local mine, theirs, on_front = census()
    print(string.format("war_saturated: day %d - units %d vs %d, %d on fronts", d, mine, theirs, on_front))
end

verify.save("war_saturated.iosave")
print("war_saturated: saved war_saturated.iosave")

-- The front, and the viewers: walk the player's front units until a battle mark of
-- the player's fight is under the camera, then open it.
local captured, tried = 0, {}
for _, u in ipairs(verify.units()) do
    if captured >= 3 then break end
    if u.player and u.on_front then
        local key = u.col .. "," .. u.row
        if not tried[key] then
            tried[key] = true
            verify.clear_selection()
            verify.center_tile(u.col, u.row, 4.0)
            verify.frames(2)
            if captured == 0 then verify.capture("war_saturated_front") end
            -- A fight at least five days old, so the viewer has a history to show.
            for _, m in ipairs(verify.battle_viewer().marks) do
                if m.mine and captured < 3 then
                    verify.click(m.x, m.y)
                    verify.frames(2)
                    local v = verify.battle_viewer()
                    if v.open and v.days >= 5 then
                        captured = captured + 1
                        print(string.format("war_saturated: viewer %d - day %d", captured, v.days))
                        verify.capture("war_saturated_viewer_" .. captured)
                    end
                    if v.open then
                        verify.click(m.x, m.y) -- the toggle closes it
                        verify.frames(2)
                    end
                end
            end
        end
    end
end
print(string.format("war_saturated: %d viewer captures", captured))
assert(captured > 0, "no battle of the player's was under any front unit after " .. DAYS .. " days")
