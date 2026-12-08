-- BL-1841 (markets found and close): the two player presses.
-- MARKETS.md § Markets are founded and closed, § Closing a market.
--
--   Found market - the tile element's Build here column, on a tile carrying a
--                  population centre: the press, the materials line under it.
--   Close market - the Market Ledger, under the market's top section, on a
--                  market centred on the player's ground.
--
-- Captures (inspect them: the press states are read off the frame, the script
-- adds no verify read for them):
--   market_found_capital  the player's capital tile (no market is opened there on the
--                         --verify world, which skips finish_campaign_world): Found dims
--                         on materials until they are granted.
--   market_found_town     a Settlement-or-larger centre in the player's own province,
--                         materials granted: Found live.
--   market_found_pressed  after the press: the market is founded (asserted by count).
--   market_found_outpost  an Outpost in the player's own province: Found dims, too small.
--   market_close_capital  the market the capital clears in, in the ledger: a rival's
--                         centre, so no Close press is drawn.
--   market_close_founded  the founded market in the ledger: Close live.
--   market_close_confirm  Close pressed: the confirm expanded in place.
--   market_close_folded   Close pressed again: the confirm folded, nothing closed.
--
-- Run with: ProjectIo --verify scripts/verify/market_found_close.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.econ_step(2)

-- Where the Build here column draws the Found market press, and the Market Ledger
-- the Close market press, at this window (measured off this script's captures).
local FOUND_X, FOUND_Y = 1217, 876
local CLOSE_X, CLOSE_Y = 90, 196
local founded = 0

local cap = verify.capital_stars()
assert(cap.has_capital, "market_found_close.lua: the player nation names no capital")

-- 1. The capital: a market is always centred there, so Found dims.
verify.select_tile(cap.x, cap.y)
frame_tile(cap.x, cap.y, 18)
verify.frames(3)
verify.expect(verify.tile_card().drawn, "the tile element drew on the capital")
verify.capture("market_found_capital")

-- 2. A centre in the player's own province (the province card shows its allocation
-- only for the player's own ground): one Settlement or larger, one Outpost.
local town, outpost = nil, nil
for _, pc in ipairs(verify.population_centres()) do
    if pc.body == cap.body and not pc.capital and (town == nil or outpost == nil) then
        local want = (pc.scale >= 2 and town == nil) or (pc.scale < 2 and outpost == nil)
        if want then
            verify.select_tile(pc.x, pc.y)
            verify.frames(2)
            local c = verify.tile_card()
            if c.drawn and c.labour_drawn and not c.labour_private then
                if pc.scale >= 2 then town = pc else outpost = pc end
            end
        end
    end
end
print("market_found_close: town " .. tostring(town and (town.x .. "," .. town.y .. " scale " .. town.scale))
      .. ", outpost " .. tostring(outpost and (outpost.x .. "," .. outpost.y)))

if town then
    verify.grant_stock("steel", 40)
    verify.grant_stock("timber", 80)
    verify.grant_stock("stone", 120)
    verify.select_tile(town.x, town.y)
    frame_tile(town.x, town.y, 18)
    verify.frames(3)
    verify.capture("market_found_town")

    -- THE PRESS, through ImGui's own hit-test. No verify read publishes the press's
    -- position (that would be a new read, Ben's to grant), so it is aimed at where the
    -- Build here column draws it at this fixed 1720x1080 window, measured off the
    -- capture above. The assertion is the world's own: one more market on the body.
    local before = #verify.markets_on_body(cap.body)
    verify.click(FOUND_X, FOUND_Y)
    verify.frames(3)
    local after = #verify.markets_on_body(cap.body)
    print("market_found_close: markets on the body " .. before .. " -> " .. after)
    verify.expect(after == before + 1, "the Found market press founded one market")
    founded = verify.market_at(town.x, town.y)
    verify.capture("market_found_pressed")
else
    print("market_found_close: no Settlement-or-larger centre found on the player's own ground")
end
if outpost then
    verify.select_tile(outpost.x, outpost.y)
    frame_tile(outpost.x, outpost.y, 18)
    verify.frames(3)
    verify.capture("market_found_outpost")
end

-- 3. The Market Ledger: the capital's market, then the market a player town clears in.
verify.clear_selection()
local cap_market = verify.market_at(cap.x, cap.y)
verify.expect(cap_market ~= 0, "the capital's tile clears in a market")
verify.show_panel("market", true)
verify.select_market(cap_market)
verify.frames(3)
verify.capture("market_close_capital")

if founded ~= 0 then
    verify.clear_selection()
    verify.show_panel("market", true)
    verify.select_market(founded)
    verify.frames(3)
    print("market_found_close: founded market " .. verify.market_name(founded))
    verify.capture("market_close_founded")
    -- Close opens its confirm in place; the press again folds it (the toggle rule);
    -- Confirm is not pressed, so the world is left as it was.
    verify.click(CLOSE_X, CLOSE_Y)
    verify.frames(3)
    verify.hover(CLOSE_X, CLOSE_Y + 150, 3) -- off the press, so its hover card does not cover the confirm
    verify.capture("market_close_confirm")
    local n = #verify.markets_on_body(cap.body)
    verify.click(CLOSE_X, CLOSE_Y)
    verify.frames(3)
    verify.expect(#verify.markets_on_body(cap.body) == n, "opening and folding the confirm closes nothing")
    verify.hover(CLOSE_X, CLOSE_Y + 150, 3)
    verify.capture("market_close_folded")
else
    print("market_found_close: no founded market to close")
end
