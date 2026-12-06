-- BL-1727 (labour pool legible): the province card's two labour bars.
-- SELECTION.md § The tile element's layout (the province card); POPULATION.md
-- § The labour pool. Ben, 2026-11-22: above the resource table, bar 1 "supplied"
-- split by population centre, bar 2 "allocated" split by building type (top four
-- plus other) with an idle segment, one line naming the most short-staffed
-- building, and a hover on each segment. Figures in workers ("7.1k").
--
-- Captures:
--   province_labour_bars       a player building's province: both bars drawn.
--   province_labour_source_tip bar 1's first segment hovered.
--   province_labour_use_tip    bar 2's first segment hovered.
--
-- Run with: ProjectIo --verify scripts/verify/province_labour.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.econ_step(6) -- the pool is derived each tick: a report must exist

local site = nil
for _, b in ipairs(verify.buildings()) do
    if b.player then site = b; break end
end
assert(site, "province_labour.lua: the player owns no building on the home body")

verify.select_tile(site.x, site.y)
frame_tile(site.x, site.y, 18)
verify.frames(3)
local c = verify.tile_card()
verify.expect(c.drawn, "the tile element drew")
verify.expect(c.labour_drawn, "the province card drew its labour bars")
verify.expect(not c.labour_private, "the player's own province shows its allocation")
print("province_labour: " .. tostring(c.labour_headline))
for _, s in ipairs(c.labour_supplied) do
    print(string.format("province_labour:   supplied %s %s", s.label, s.figure))
    verify.expect(string.match(s.figure, "^%d+%.?%d*k$") ~= nil, "a supplied figure is in workers (" .. s.figure .. ")")
end
for _, s in ipairs(c.labour_allocated) do
    print(string.format("province_labour:   allocated %s %s", s.label, s.figure))
end
verify.expect(#c.labour_allocated <= 6, "allocated: at most four types, other and idle")
print("province_labour: " .. tostring(c.labour_short))
verify.expect(c.labour_short ~= "", "the short-staffed line drew")
verify.expect(c.province_scroll_max == 0, "the province card's own window still does not scroll")
verify.capture("province_labour_bars")

if #c.labour_supplied > 0 then
    local s = c.labour_supplied[1]
    verify.hover(s.x, s.y, 3)
    local h = verify.tile_card()
    print("province_labour: source hover - " .. tostring(h.labour_hover))
    verify.expect(h.labour_hover ~= "", "a supplied segment's hover opened")
    verify.capture("province_labour_source_tip")
end
if #c.labour_allocated > 0 then
    local s = c.labour_allocated[1]
    verify.hover(s.x, s.y, 3)
    local h = verify.tile_card()
    print("province_labour: use hover - " .. tostring(h.labour_hover))
    verify.expect(h.labour_hover ~= "", "an allocated segment's hover opened")
    verify.capture("province_labour_use_tip")
end
