-- The wizard's SETUP round (BL-1279; STARTUP.md § Rounds, Ben 2026-10-10/11/13).
--
--   ProjectIo --verify scripts/verify/setup_round.lua
--
-- The setup round holds the world-wide inputs: the two nation targets (total,
-- majors) and the abundance radio, which moved here from the main menu. The SEED
-- IS HIDDEN (Ben, 2026-10-15): no entry, Roll or Copy. QUICK START IS THE ONLY WAY
-- IN, labelled New Game (Ben, 2026-11-18): no press opens the wizard, so the round-by-round
-- walk (System, Life and back) is no longer reachable from the menu and its claims
-- are withdrawn. Claims, each driven by a REAL PRESS where a press exists:
--
--   S1. The menu carries no seed, no abundance and no wizard press (capture).
--   S6. Quick Start opens the setup round ALONE: same round, flagged quick, the
--       counter replaced by "New Game" (capture).
--   S3. The wizard always sets both targets: on arrival they are the defaults
--       (30 nations, 4 majors; Ben, 2026-11-02), never unset.
--   S4. An illegal pair is refused whole (total > 40, majors > 6, majors >
--       total, zero) and moves nothing; a legal one lands.
--   S8. Back on Quick Start's setup round returns to the menu.
--   S9. The System size row lives here, not on the menu (BL-1827; Ben,
--       2026-12-03): Standard selected; a press on each radio selects it, and
--       the pane draws 5 / 12 / 20 bodies, the star included (captures).
--   S11. At each preset no two of the preview's discs or labels touch, and every
--       body but the star is a disc (BL-1834; Ben, 2026-12-04).
--   S10. Reroll draws another system: the labelled names change, the preset
--       and its body count do not (capture).
--
-- Quick Start's build straight through to the seat, and the census of the
-- world it lands on, are quick_start.lua's (slow: the cold build).

verify.window(1920, 1080)
verify.show_menu(true)
verify.frames(3)
verify.capture("setup_00_menu")

local function press(which)
    verify.frames(1)
    local _, _, bx, by, nx, ny = verify.wizard_buttons()
    if which == "back" then verify.click(bx, by) else verify.click(nx, ny) end
end

-- S1b -- the menu carries no System size row (BL-1827): no radio is drawn.
local msys = verify.wizard_system()
verify.expect(msys.presses[1].x < 0 and msys.presses[2].x < 0 and msys.presses[3].x < 0,
              "S1b: the main menu draws no System size row")

-- S6 -- Quick Start opens the setup round alone.
local qp = verify.escape_menu().main_quick_start
verify.expect(qp.x >= 0, "S1: the menu draws New Game (the Quick Start press)")
verify.click(qp.x, qp.y)
verify.frames(4)
local round, rounds, quick = verify.wizard_round()
verify.expect(verify.screen() == "generating" and round == 1 and quick,
              "Quick Start opens the setup round alone (screen " .. verify.screen()
              .. ", round " .. round .. ", quick " .. tostring(quick) .. ")")
verify.capture("setup_06_quick_start")

-- S3 -- the defaults.
local total, majors = verify.wizard_targets()
verify.expect(total == 30 and majors == 4,
              "the wizard always sets both targets: defaults 30 / 4 (got "
              .. total .. " / " .. majors .. ")")

-- S4 -- the pair is constrained, never clamped.
for _, bad in ipairs({ { 41, 4 }, { 20, 7 }, { 3, 4 }, { 0, 4 }, { 20, 0 } }) do
    local ok = verify.wizard_set_targets(bad[1], bad[2])
    local t, m = verify.wizard_targets()
    verify.expect(not ok and t == 30 and m == 4,
                  "an illegal pair " .. bad[1] .. " / " .. bad[2]
                  .. " is refused whole and moves nothing (now " .. t .. " / " .. m .. ")")
end
verify.expect(verify.wizard_set_targets(6, 6), "a legal pair 6 / 6 (total == majors) lands")
verify.frames(3)
verify.capture("setup_03_targets_6_6")
verify.expect(verify.wizard_set_targets(40, 1), "a legal pair 40 / 1 lands")
verify.frames(3)
verify.capture("setup_04_targets_40_1")
verify.wizard_set_targets(30, 4)
verify.frames(3)

-- S9 -- THE SYSTEM SIZE ROW (BL-1827; Ben, 2026-12-03). It lives on the screen
-- New Game opens, Standard selected, and the pane draws the system the preset
-- builds: 5 / 12 / 20 bodies, the star included. Each preset is reached by a
-- press on its radio as drawn.
local sys = verify.wizard_system()
verify.expect(sys.size == 1, "S9: the System size opens on Standard (got " .. sys.size .. ")")
for s = 1, 3 do
    verify.expect(sys.presses[s].x >= 0,
                  "S9: the setup round draws System size radio " .. s)
end
local want = { 5, 12, 20 }
local names = { "compact", "standard", "expansive" }
for _, s in ipairs({ 1, 3, 2 }) do
    local p = verify.wizard_system().presses[s]
    verify.click(p.x, p.y)
    verify.frames(3)
    local now = verify.wizard_system()
    verify.expect(now.size == s - 1,
                  "S9: a press on radio " .. s .. " selects it (size " .. now.size .. ")")
    verify.expect(now.bodies == want[s],
                  "S9: " .. names[s] .. " draws " .. want[s] .. " bodies, the star included (drew "
                  .. now.bodies .. ": " .. now.labels .. "; belt " .. now.belt_dots .. ")")
    verify.capture("setup_09_size_" .. names[s])
    -- S11 (BL-1834; Ben, 2026-12-04): no two of the pane's discs or labels touch.
    local discs, boxes = now.discs, now.label_boxes
    local clashes = {}
    local function joined()
        local s = ""
        for k, c in ipairs(clashes) do s = s .. (k > 1 and "; " or "") .. c end
        return s
    end
    for i = 1, #discs do
        for j = i + 1, #discs do
            local a, b = discs[i], discs[j]
            local d = math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2)
            if d < a.r + b.r then
                clashes[#clashes + 1] = string.format("disc (%.0f,%.0f) x disc (%.0f,%.0f)", a.x, a.y, b.x, b.y)
            end
        end
    end
    local function box_hit(a, b)
        return a.x0 < b.x1 and b.x0 < a.x1 and a.y0 < b.y1 and b.y0 < a.y1
    end
    for i = 1, #boxes do
        for j = i + 1, #boxes do
            if box_hit(boxes[i], boxes[j]) then
                clashes[#clashes + 1] = string.format("label (%.0f,%.0f) x label (%.0f,%.0f)",
                    boxes[i].x0, boxes[i].y0, boxes[j].x0, boxes[j].y0)
            end
        end
    end
    for _, d in ipairs(discs) do
        local db = { x0 = d.x - d.r, y0 = d.y - d.r, x1 = d.x + d.r, y1 = d.y + d.r }
        for _, b in ipairs(boxes) do
            if box_hit(db, b) then
                clashes[#clashes + 1] = string.format("disc (%.0f,%.0f) x label (%.0f,%.0f)", d.x, d.y, b.x0, b.y0)
            end
        end
    end
    print(string.format("setup_round: %s draws %d discs, %d labels, %d clashes",
        names[s], #discs, #boxes, #clashes))
    verify.expect(#discs == want[s] - 1 and #clashes == 0,
                  "S11: " .. names[s] .. ": no two discs or labels touch ("
                  .. #discs .. " discs; " .. joined() .. ")")
end

-- S10 -- Reroll draws another system: the names the pane labels change, the
-- preset and its body count do not.
local rx, ry = verify.wizard_buttons()
verify.expect(rx >= 0, "S10: New Game's setup round draws a Reroll")
local before = verify.wizard_system()
verify.click(rx, ry)
verify.frames(4)
local after = verify.wizard_system()
verify.expect(after.labels ~= before.labels,
              "S10: Reroll draws another system (" .. before.labels .. " -> " .. after.labels .. ")")
verify.expect(after.size == before.size and after.bodies == before.bodies,
              "S10: Reroll keeps the preset and its count (" .. after.bodies .. " bodies)")
verify.capture("setup_10_rerolled")

-- S8 -- Back returns to the menu.
press("back")
verify.frames(3)
round, rounds, quick = verify.wizard_round()
verify.expect(verify.screen() == "menu" and not quick,
              "Back on Quick Start's setup round returns to the menu (screen "
              .. verify.screen() .. ")")
