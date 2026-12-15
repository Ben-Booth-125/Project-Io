-- The building card's money table draws each maintenance good as a goods row
-- (Ben, 2026-12-15; docs/ui/SELECTION.md § The building element's layout).
-- Frames: a processor's card and a Planetary Marketplace's or Port's basket is the same path.
--   Look for: rows for Timber and Stone directly under Maintenance, each with a
--   quantity that is not 0.0, a price and a negative total; Haul beneath them.
-- Asserts the card still fits with no scroll once the rows are in.
-- Run with: ProjectIo --verify scripts/verify/maintenance_goods_rows.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.set_balance(5000000.0)
local works = verify.seed_processing("refined_copper")
verify.expect(works.result == "placed", "the fixture stood a plant: " .. tostring(works.result))
if works.result ~= "placed" then return end
for _, p in ipairs({ "construction", "tile", "market", "balance", "corporation", "build" }) do
    verify.show_panel(p, false)
end
verify.econ_step(1)
verify.select_building(works.x, works.y)
verify.frames(3)
local c = verify.tile_card()
verify.expect(c.card_scroll_max <= 0.5,
              string.format("the card fits with no scroll (%.1f px over)", c.card_scroll_max))
verify.capture("maintenance_goods_rows")
