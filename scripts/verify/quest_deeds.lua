-- Verify a quest's deed progress on the research panel (BL-1968): the quest card shows how many
-- hold this month and how long the run is, and a queued quest's row shows its month.
--
-- Captures (screenshots/):
--   quest_deed_mines    Strategic Reserve after four months: the month count, the count now, a bar.
--   quest_deed_ready    Proven Readiness: two ways to meet it, a line each.
--   quest_deed_cargo    First Cargo to Orbit: a thing done once.
--   quest_deed_queue    Strategic Reserve queued: the row's Arrives column.

local function node(id)
    local x, y = verify.tech_tree_node(id)
    verify.expect(x ~= nil and x >= 0, "ring drew " .. id)
    return x, y
end

verify.window(1920, 1080)
verify.frames(2)
verify.fold_world() -- the ground is the nations', as a campaign opens it
verify.econ_step(4)
verify.frames(2)
verify.show_panel("tech_tree", true)
verify.frames(3)
for _, c in ipairs({ { "DG-PR-EX-Q", "quest_deed_mines" }, { "DG-ST-FO-Q", "quest_deed_ready" },
                     { "DG-NE-MK-Q2", "quest_deed_cargo" } }) do
    local x, y = node(c[1])
    verify.hover(x, y, 40)
    verify.capture(c[2])
    verify.hover(20, 20, 2)
end
local x, y = node("DG-PR-EX-Q")
verify.shift_click(x, y)
verify.frames(2)
verify.hover(20, 20, 2)
verify.capture("quest_deed_queue")
