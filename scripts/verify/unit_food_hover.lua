-- BL-1865 (unit food legible): the unit card's Food cell hover carries the road share,
-- the bought share, which half binds and the days to empty. A capture of the hover, so
-- the reading is seen where the player meets it.
--
-- Run:     ProjectIo --verify scripts/verify/unit_food_hover.lua
-- Writes:  screenshots/unit_food_hover*.png

verify.window(1280, 720)
verify.goto_surface("home")
verify.econ_step(2)
local mine = nil
for _, u in ipairs(verify.units()) do
    if u.col ~= nil and u.count > 0 and u.player then mine = u; break end
end
assert(mine, "the player has no unit")
verify.center_tile(mine.col, mine.row, 10.0)
assert(verify.select_unit(mine.id, false), "select_unit refused the player's unit")
verify.mouse(-1, -1)
verify.frames(3)
local food = nil
for _, c in ipairs(verify.stat_grids()["unit_card"] or {}) do
    if c.stat == "Food" then food = c end
end
verify.expect(food ~= nil, "unit_food_hover: the unit card draws a Food cell")
if food then
    print(string.format("unit_food_hover: Food cell '%s' at %.0f,%.0f", food.value, food.x, food.y))
    verify.hover(food.x, food.y, 3)
    verify.capture("unit_food_hover")
end
