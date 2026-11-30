-- The saturated-front scenario (Ben, 2026-11-27; the standing rules' twelfth grant).
--
-- A war at scale, to look at and play on: seed 22, folded to the nation-owned
-- ground, the player nation at war with its land neighbour across the longest shared
-- front. `verify.war_fixture` fills both war chests (treasury, land recruits, every
-- good on each home shelf), raises PER_CLASS units of each land class per front on
-- both sides, assigns them to the facing fronts, sets those fronts to Push, and stands
-- every unit on its hold slot - a full, even line on both sides AS THE WAR IS DECLARED.
-- The world is saved at once, day 0, to war_saturated.iosave (load it with --load and
-- play on), and the front is captured.
--
-- Asserts only that the fixture staged a war and put both lines on the front.

local SEED, PER_CLASS = 22, 5

verify.new_world(SEED)
verify.fold_world()
verify.goto_surface("home")
verify.set_overlay("none")

local r = verify.war_fixture(PER_CLASS)
assert(r.ok, "war_fixture refused: " .. tostring(r.why))
print(string.format("war_saturated: enemy %d; declare %s, answer %s, enemy hostile %s",
                    r.enemy, r.declare, r.answer, r.b_hostile))
print(string.format("war_saturated: fronts %d (enemy %d); raised %d (enemy %d); assigned %d (enemy %d); placed %d (enemy %d); pushes %d",
                    r.fronts, r.enemy_fronts, r.raised.player, r.raised.enemy,
                    r.assigned, r.enemy_assigned, r.placed, r.enemy_placed, r.pushes))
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

assert(r.placed > 0 and r.enemy_placed > 0, "the fixture put no line on the front on one side")

verify.save("war_saturated.iosave")
print("war_saturated: saved war_saturated.iosave at day 0")

-- The front: centre on the player's first unit on it.
for _, u in ipairs(verify.units()) do
    if u.player and u.on_front then
        verify.clear_selection()
        verify.center_tile(u.col, u.row, 3.0)
        verify.frames(2)
        verify.capture("war_saturated_front")
        break
    end
end
