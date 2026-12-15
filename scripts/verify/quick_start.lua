-- Quick Start on the main menu; loading bars in a top band (Ben, 2026-10-08).
--
--   ProjectIo --verify scripts/verify/quick_start.lua --verify-budget 3300
--
-- The budget: a Debug cold build of a Standard system runs past the default
-- 600 s watchdog once the wizard builds the system size it shows (BL-1827).
--
-- STARTUP.md § Main menu and § Rounds. Claims, each driven by a REAL PRESS:
--
--   Q1. Quick Start is a button on the menu, and a press on it opens the
--       wizard's SETUP round alone (BL-1279; Ben, 2026-10-13) -- the one place
--       the nation targets, the seed and the abundance are set.
--   Q1b. A press on the Total slider moves the nation total, and the pair
--       stays legal (the slider's range is cut by the majors).
--   Q1c. The setup round's Begin leaves for the loading bar
--       (app_screen::building) -- no other wizard round drawn.
--   Q2. The cold build behind that bar (Begin's own cold case,
--       launch_cold_build: make_hard_coded_world, then finish_campaign_world --
--       not a second generation path) DRAWS THE SEAT AT RANDOM (BL-1901; Ben,
--       2026-12-11: "Always random, pick screen retired"): the drawn nation's
--       preview appears on the loading screen WHILE the build is still running
--       (the draw is taken before the settle), and the build lands in PLAY on
--       that nation -- no seat screen, no pick. The seat is recorded as the
--       session's draw, with the draw seed the preview showed.
--   Q2b. The draw spreads: over 16 draw seeds, the ranking the session's draw
--       walked deals at least two different majors (R5), and the same draw
--       seed deals the same one.
--   Q3. The params flow: the world built was built from the setup round's
--       targets, and lands on them (nations alive on the homeworld == the
--       total; major nations == the majors). nation_targets_harness owns the
--       sim's half across seeds; this is the wizard-to-world seam.
--
-- And one visual: the loading bar sits ~15% of the window's height from the
-- top, horizontally centred (ui::loading_bar_y). The building capture is for
-- inspection, never a golden: the bars stand wherever the worker has got to.
--
-- The press is a pointer click at the button's centre on the fixed 1920x1080
-- verify window. The menu is a centred auto-sized card, so the point is fixed
-- for this layout; if the menu grows a row, Q1 fails loudly (the screen stays
-- "menu") rather than the script testing nothing.
--
-- SLOW: the cold build runs the whole generation, the landscape search and the
-- settle (minutes in Debug). The loop polls by frames against a wall deadline.

verify.window(1920, 1080)
verify.as_interactive() -- a person at the keyboard (the seat is drawn early), init.lua loaded
verify.show_menu(true)
verify.frames(3)
verify.capture("quick_start_00_menu")

-- The Quick Start press as drawn (the menu's only new-world press; Ben, 2026-11-18).
local qp = verify.escape_menu().main_quick_start
verify.expect(qp.x >= 0, "the menu draws New Game (the Quick Start press)")
verify.click(qp.x, qp.y)
verify.frames(4)
local s = verify.screen()
local round, rounds, quick = verify.wizard_round()
verify.expect(s == "generating" and round == 1 and quick,
              "Quick Start opens the setup round alone (screen " .. s .. ", round "
              .. round .. ", quick " .. tostring(quick) .. ")")
verify.capture("quick_start_00b_setup")

-- Q1b -- a press a third of the way along the Total slider (Quick Start's
-- setup round draws it at y~179, x 248..720 at 1920x1080, below the System size
-- row, BL-1827).
local t0, m0 = verify.wizard_targets()
verify.click(400, 179)
verify.frames(3)
local total, majors = verify.wizard_targets()
verify.expect(total ~= t0 and total >= majors and total <= 40 and majors == m0,
              "a press on the Total slider moves the total and keeps the pair legal ("
              .. t0 .. " / " .. m0 .. " -> " .. total .. " / " .. majors .. ")")
verify.capture("quick_start_00c_setup_moved")

-- The setup round's Begin under Quick Start, read off the footer (it follows
-- the round's content, so no fixed coordinate holds; Ben, 2026-10-15).
local _, _, _, _, BEGIN_X, BEGIN_Y = verify.wizard_buttons()
verify.click(BEGIN_X, BEGIN_Y)
verify.frames(2)
s = verify.screen()
verify.expect(s == "building",
              "the setup round's Begin leaves for the loading bar, no other round (screen: " .. s .. ")")
verify.frames(30)
verify.capture("quick_start_01_building")

-- No wall clock in the verify Lua state (no `os`), so the cap is a frame
-- count; the loop ends the moment the build lands.
local polls = 0
local preview = nil
while verify.screen() == "building" and polls < 200000 do
    verify.frames(10)
    polls = polls + 1
    if polls == 300 then
        verify.capture("quick_start_02_building_later")
    end
    if preview == nil then
        local p = verify.seat_preview()
        if p.ready and verify.screen() == "building" then
            preview = p
            verify.frames(2)
            verify.capture("quick_start_02b_preview")
            print(string.format("[quick_start] preview while building: %d %s, draw seed %d, %d tiles, "
                                .. "%d neighbours; %s", p.nation, p.name, p.draw_seed, p.tiles,
                                p.neighbours, p.origin))
        end
    end
end
s = verify.screen()
verify.expect(preview ~= nil,
              "the drawn nation's preview showed on the loading screen while the build ran")
verify.expect(s == "in_game",
              "the cold build lands in play on the drawn nation, no seat screen (screen: " .. s .. ")")
local _, _, player = verify.seat_rank()
local draw_seed, kind = verify.seat_draw()
if preview ~= nil then
    verify.expect(player == preview.nation,
                  "the player is the previewed nation (" .. tostring(player) .. " == " .. preview.nation .. ")")
    verify.expect(draw_seed == preview.draw_seed and kind == "session",
                  "the seat is recorded as the session's draw (" .. kind .. ", draw seed " .. draw_seed .. ")")
    verify.expect(#preview.name > 0 and preview.map_w > 0 and preview.tiles > 0,
                  "the preview named the nation and lit its territory on a map")
end
local settled = verify.seat_preview()
verify.expect(settled.ready and settled.settled and settled.nation == player,
              "the preview takes the settle's figures once the world lands (treasury "
              .. tostring(settled.treasury) .. ")")
-- Q2b -- the spread, over the ranking the session's draw walked.
local distinct, first, again, from = verify.seat_draws(16)
verify.expect(from == "preview", "the draws read the session's own ranking (" .. from .. ")")
verify.expect(distinct >= 2,
              "16 draw seeds on this world deal at least two different majors (" .. distinct .. ")")
verify.expect(again, "the same draw seed deals the same major (" .. first .. ")")
verify.frames(3)
verify.capture("quick_start_03_play")

-- Q3 -- the targets flowed from the setup round into the built world.
local n_total, n_majors, p_total, p_majors = verify.nation_census()
verify.expect(p_total == total and p_majors == majors,
              "the world was built from the setup round's targets (" .. p_total .. " / "
              .. p_majors .. " vs " .. total .. " / " .. majors .. ")")
verify.expect(n_total == total,
              "the homeworld holds the target total (" .. n_total .. " nations, target "
              .. total .. ")")
verify.expect(n_majors == majors,
              "the homeworld holds the target majors (" .. n_majors .. " majors, target "
              .. majors .. ")")
