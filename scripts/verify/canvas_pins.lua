-- Canvas pins (Ben, 2026-12-29; docs/ui/LAYOUT.md § Canvas pins). Real presses, by
-- position: the window is fixed at 1920x1080, so the minimap's top right and the first
-- row of pictures stand where the shell puts them.
--
--   1. The pin button keeps the home surface as a picture, and three views make a row.
--   2. A press on a picture goes back to its rung, body, zoom and pan.
--   3. The button on a view already pinned unpins it (the toggle rule).
--   4. A picture's x drops it; the last one gone, the panel goes.
--
-- Run:     ProjectIo --verify scripts/verify/canvas_pins.lua
-- Writes:  screenshots/canvas_pins_*.png

verify.window(1920, 1080)
verify.mouse(-1, -1)
verify.goto_surface("home")
verify.clear_selection()
verify.frames(3)

local BUTTON = { x = 1908, y = 845 }
local function press(x, y)
    verify.click(x, y)
    verify.mouse(-1, -1)
    verify.frames(3)
end
local function view()
    local p = verify.pinned_panel()
    return p.level, p.active_body, p.pan_x, p.pan_y, p.panel
end

local l0, b0, x0, y0, shown = view()
verify.expect(not shown, "nothing pinned: no panel")
press(BUTTON.x, BUTTON.y)
local p = verify.pinned_panel()
verify.expect(p.panel, "the pin button opens the panel with the view's picture")
verify.capture("canvas_pins_00_surface")

verify.command("ascend")
verify.frames(3)
press(BUTTON.x, BUTTON.y)
verify.command("ascend")
verify.frames(3)
press(BUTTON.x, BUTTON.y)
verify.capture("canvas_pins_01_three")

-- The pictures: three across the panel, under its heading.
p = verify.pinned_panel()
local inner, gap = p.w - 16, 6
local tw = (inner - 2 * gap) / 3
local th = tw * 96 / 160
local top = p.y + 28
local function pic(i) return p.x + 8 + (i - 1) * (tw + gap) + tw * 0.4, top + th * 0.45 end
local function cross(i) return p.x + 8 + (i - 1) * (tw + gap) + tw - 6, top + 5 end

press(pic(1))
local l1, b1, x1, y1 = view()
verify.expect(l1 == l0 and b1 == b0, "the first picture goes back to the home surface")
verify.expect(math.abs(x1 - x0) < 1 and math.abs(y1 - y0) < 1, "at the pan it was pinned at")
verify.capture("canvas_pins_02_back")
press(pic(2))
verify.expect(view() == 1, "the second picture goes to the orbits")
press(pic(3))
verify.expect(view() == 0, "the third picture goes to the system")

press(BUTTON.x, BUTTON.y) -- standing on the third: unpins it
verify.capture("canvas_pins_03_unpinned")
press(cross(2))
press(cross(1))
verify.expect(not verify.pinned_panel().panel, "both x's pressed: no pins, no panel")
verify.expect(view() == 0, "an x never moves the canvas")
