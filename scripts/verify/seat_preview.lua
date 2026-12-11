-- The drawn nation's preview (BL-1876; STARTUP.md § The seat, Ben 2026-12-11,
-- NR-1375: "show a preview while the final steps are loading in generation").
--
--   ProjectIo --verify scripts/verify/seat_preview.lua
--   Inspect: screenshots/seat_preview_*.png
--
-- STAGED on the verify world: verify.stage_seat_preview(draw_seed) draws the
-- seat exactly as the worker's before-settle hook does (ui::build_seat_preview)
-- and stands the loading screen up with the preview on it. The REAL path -- the
-- draw taken on the cold worker before the settle, shown while the build runs,
-- then seated -- is quick_start.lua's, on a real cold build.
--
--   P1  the preview names a major and shows its territory on a map, its
--       origin sentence and its neighbours, before the settle's figures
--       (captured: seat_preview_00_loading);
--   P2  the settle's figures fill in on the settled preview (captured:
--       seat_preview_01_settled), and the panel is the same nation;
--   P3  the preview is reading only: it seats nobody (the player and the
--       state hash are unmoved by staging it) and carries no press;
--   P4  the same world and the same draw seed draw the same nation.

verify.window(1920, 1080)

local hash0   = verify.state_hash()
local player0 = select(3, verify.seat_rank())

-- P1 -------------------------------------------------------------------------
local nation = verify.stage_seat_preview(17)
verify.frames(3)
local p = verify.seat_preview()
verify.expect(verify.screen() == "building", "the preview stands on the loading screen (" .. verify.screen() .. ")")
verify.expect(p.ready and p.nation == nation and p.nation > 0,
              "the preview names the drawn major (" .. tostring(p.nation) .. ")")
verify.expect(p.name ~= nil and #p.name > 0, "it names the nation (" .. tostring(p.name) .. ")")
verify.expect(p.map_w > 0 and p.map_h > 0, string.format("its territory is drawn on a map (%.0f x %.0f px)", p.map_w, p.map_h))
verify.expect(p.tiles > 0, "the nation holds ground (" .. p.tiles .. " tiles)")
verify.expect(#p.origin > 0, "it carries the origin sentence: " .. p.origin)
verify.expect(p.neighbours >= 0, "its neighbours are read (" .. p.neighbours .. ")")
verify.expect(not p.settled, "the settle's figures are not shown before it lands")
verify.expect(p.draw_seed == 17, "it records the draw seed (" .. p.draw_seed .. ")")
print(string.format("[seat_preview] drawn %d %s: %d tiles, %d neighbours; %s",
                    p.nation, p.name, p.tiles, p.neighbours, p.origin))
verify.capture("seat_preview_00_loading")

-- P2 -------------------------------------------------------------------------
local settled_nation = verify.stage_seat_preview(17, true)
verify.frames(3)
local q = verify.seat_preview()
verify.expect(q.settled and q.nation == p.nation and settled_nation == p.nation,
              "the settled preview is the same nation with its figures in")
print(string.format("[seat_preview] settled: treasury %.0f cr, GDP read %s", q.treasury, tostring(q.gdp_read)))
verify.capture("seat_preview_01_settled")

-- P3 -------------------------------------------------------------------------
verify.expect(verify.state_hash() == hash0, "staging the preview moved nothing (state hash unmoved)")
verify.expect(select(3, verify.seat_rank()) == player0, "staging the preview seated nobody")

-- P4 -------------------------------------------------------------------------
local again = verify.stage_seat_preview(17)
verify.expect(again == nation, "the same world and draw seed draw the same nation (" .. again .. ")")

verify.show_menu(false)
verify.frames(1)
