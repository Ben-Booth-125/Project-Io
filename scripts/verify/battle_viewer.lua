-- Verify the battle viewer (BL-1750; docs/ui/SELECTION.md § The battle viewer).
--
-- The staging is battle_card.lua's (the player's nearest unit marched onto a rival
-- stack, hostility both ways, days stepped until contact): getting a battle to exist
-- is the hard part, and that script owns why. Then the check this one exists for:
--
--   1. the battle mark draws on the CONTACT EDGE, and a press on it - a real click,
--      through the input path - opens the viewer on the fight (the toggle rule's
--      first half), with the card selected;
--   2. the viewer replays the day record: mid-fight it follows today, and a capture
--      shows both sides' sub-units, the readiness curves and the scrubber;
--   3. once the battle concludes the viewer stays open on its last day;
--   4. a second press on the mark closes it (the toggle rule's second half) - taken
--      mid-fight, before the conclusion, since a concluded fight's mark is gone.
--
-- Scrubbing and play are the live click's (BL-1750's CHECK): the timeline is a drag.
-- Nothing here hard-codes a grid coordinate.

local VERB_DECLARE_HOSTILE = 17
local VERB_MARCH_UNIT      = 21

verify.goto_surface("home")

-- Who is the player? Read it from the units table's own `player` flag rather
-- than assuming an id — ids are generation-dependent (corporations are retired;
-- every unit is a nation's).
local player_corp = nil
for _, u in ipairs(verify.units()) do
    if u.player then player_corp = u.owner; break end
end
assert(player_corp, "no player-owned unit found; cannot identify the player nation")

-- Pick the NEAREST (player unit, rival unit) pair. BL-1444 (battle card march stall):
-- this used to take the player's first unit and the FIRST rival unit in the units
-- table, wherever it stood. On the verify world that rival stood ~150 tiles away
-- ((250,76) -> (102,18)): the march was accepted and walked every day, but 720 days
-- covered only ~80 tiles of it, so no contact ever came. (The older stall - a march
-- that never left its tile - went when movement stopped drawing Logistic Points,
-- MILITARY.md § Marching.) Hex steps on the odd-r grid, no cylinder wrap: a
-- deterministic "near", not an exact one. Ties go to the earlier pair in table order.
-- The next pair is tried only after a refusal, so on the verify world the first one wins.
local function hex_steps(a, b)
    local function cube(col, row)
        local x = col - (row - (row % 2)) / 2
        return x, row, -x - row
    end
    local ax, ay, az = cube(a.col, a.row)
    local bx, by, bz = cube(b.col, b.row)
    return math.max(math.abs(ax - bx), math.abs(ay - by), math.abs(az - bz))
end
local own, rivals = {}, {}
for _, u in ipairs(verify.units()) do
    if u.col ~= nil then
        if u.owner == player_corp then own[#own + 1] = u else rivals[#rivals + 1] = u end
    end
end
assert(#own > 0,    "the player has no unit on the surface (BL-331 seeds one)")
assert(#rivals > 0, "no rival unit on the surface (BL-476: named rivals are armed)")
local candidates = {} -- every (player unit, rival unit) pair, in (own, rival) table order
for _, m in ipairs(own) do
    for _, t in ipairs(rivals) do
        candidates[#candidates + 1] = { d = hex_steps(m, t), mine = m, theirs = t }
    end
end

-- The nearest untried pair, by a min-scan (the verify state opens no `table`
-- library); ties to the earlier pair. Scanned again only after a refusal.
local function nearest_untried()
    local best = nil
    for _, p in ipairs(candidates) do
        if not p.tried and (best == nil or p.d < best.d) then best = p end
    end
    return best
end

-- The march onto the rival's tile first (BL-1443: contact is the attack), then
-- hostility BOTH WAYS toward that rival, and only that one: a refused pair (another
-- landmass, a class wall) declares nothing and gives way to the next nearest. The
-- battle opens on contact, days later, by which time both stances stand. Hostility
-- is a directed state, and making the intent explicit beats relying on discovery's
-- "at least one direction" rule holding forever.
local mine, theirs, march_result = nil, nil, nil
local p = nearest_untried()
while p ~= nil do
    p.tried = true
    march_result = verify.corp_command{ verb = VERB_MARCH_UNIT, corp = player_corp,
                                        subject = p.mine.id, col = p.theirs.col, row = p.theirs.row }
    print(string.format("battle_viewer: march %s from (%d,%d) onto (%d,%d), %d hex steps",
                        tostring(march_result), p.mine.col, p.mine.row, p.theirs.col, p.theirs.row, p.d))
    if march_result == "applied" then mine, theirs = p.mine, p.theirs; break end
    p = nearest_untried()
end
assert(march_result == "applied", "every march onto a rival stack was refused: " .. tostring(march_result))
verify.corp_command{ verb = VERB_DECLARE_HOSTILE, corp = player_corp,  counterparty = theirs.owner }
verify.corp_command{ verb = VERB_DECLARE_HOSTILE, corp = theirs.owner, counterparty = player_corp }

local target_province = verify.select_province(theirs.col, theirs.row)
assert(target_province ~= 0, "the rival's unit stands on an unpartitioned tile")
verify.clear_selection()

-- Step DAYS until contact (BL-1453, NR-587's fix): verify.day_step walks the day
-- loop's own path, so the battle is seen live on the day it opens rather than
-- opening and closing inside a ninety-day econ_step. A generous budget: how long
-- the march takes is a function of the generated ground, not a constant.
local in_battle = false
for _ = 1, 720 do
    verify.day_step(1)
    if verify.select_battle(theirs.col, theirs.row) then in_battle = true; break end
    for _, u in ipairs(verify.units()) do
        if u.id == mine.id and (_G.__bv_n or 0) % 10 == 0 then
            print(string.format("battle_viewer: tick at (%s,%s) marching=%s", tostring(u.col), tostring(u.row), tostring(u.marching)))
        end
    end
    _G.__bv_n = (_G.__bv_n or 0) + 1
end
assert(in_battle, "no battle opened within 720 days of marching into contact")

-- 1. THE MARK ON THE CONTACT EDGE, AND THE PRESS. Centre the defended tile (tile_screen
-- moves the view) at the counters' zoom - marks draw from a 6 px hex radius, as counters
-- do - draw a frame so the marks are registered, and press the player's own.
verify.center_tile(theirs.col, theirs.row, 10.0)
local defended = verify.tile_screen(theirs.col, theirs.row)
assert(defended.ok, "the defended tile is not on the Planetary canvas")
verify.frames(2)
local function my_mark()
    for _, m in ipairs(verify.battle_viewer().marks) do
        if m.mine then return m end
    end
    return nil
end
local mark = my_mark()
assert(mark, "no battle mark of the player's fight was drawn")
-- On the edge, not the centre: half a hex from the defended tile's centre.
local off = math.sqrt((mark.x - defended.x) ^ 2 + (mark.y - defended.y) ^ 2)
print(string.format("battle_viewer: mark at (%.0f,%.0f), %.1f px from the defended tile's centre (%.0f,%.0f)",
                    mark.x, mark.y, off, defended.x, defended.y))
assert(off > 4.0, "the battle mark sits on the defended tile's centre, not its contact edge")
verify.click(mark.x, mark.y)
verify.frames(2)
local v = verify.battle_viewer()
assert(v.open, "a press on the player's battle mark did not open the viewer")
assert(v.attacker_is_player, "the viewer opened on a fight the player is not attacking in")
assert(v.following, "a freshly opened viewer does not follow today")

-- 2. MID-FIGHT: a few days on, so the record holds days and the sub-units have moved.
verify.day_step(6)
verify.frames(2)
v = verify.battle_viewer()
print(string.format("battle_viewer: day %d of %d; attacker %d in line / %d back / %d destroyed; "
                    .. "defender %d / %d / %d", v.shown, v.days,
                    v.attacker.in_line, v.attacker.fallen_back, v.attacker.destroyed,
                    v.defender.in_line, v.defender.fallen_back, v.defender.destroyed))
assert(v.open and not v.concluded and v.days >= 2, "the fight ended or recorded nothing in six days")
assert(v.shown == v.days, "the viewer does not show today while following it")
assert(v.attacker.in_line + v.attacker.fallen_back + v.attacker.destroyed > 0, "the attacker's sub-units are not drawn")
verify.capture("battle_viewer_mid")

-- 4. THE SECOND PRESS CLOSES IT, and a third reopens it (the toggle rule).
mark = my_mark()
assert(mark, "the battle mark is gone mid-fight")
verify.click(mark.x, mark.y)
verify.frames(2)
assert(not verify.battle_viewer().open, "a second press on the battle mark did not close the viewer")
verify.click(mark.x, mark.y)
verify.frames(2)
assert(verify.battle_viewer().open, "a third press did not reopen the viewer")

-- 3. TO THE END: step until the battle concludes; the viewer stays open on its last day.
local ended = false
for _ = 1, 400 do
    verify.day_step(1)
    verify.frames(1)
    v = verify.battle_viewer()
    if v.concluded then ended = true; break end
end
assert(ended, "the battle did not conclude within 400 days")
assert(v.open and v.days >= 2 and v.shown == v.days, "a concluded fight's viewer is not open on its last day")
print(string.format("battle_viewer: concluded after %d days recorded", v.days))
verify.capture("battle_viewer_concluded")
print("battle_viewer: OK")
