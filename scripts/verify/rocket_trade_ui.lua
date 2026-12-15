-- BL-1925 (rocket trade UI): rockets on screen - the Launchpad's card, the Market
-- ledger's Rockets tab, a flight's mark, card and Convoys row, the lost-rocket alert and
-- the Rocket Works' top-up (docs/economy/TRADE.md § Trade between bodies: rockets;
-- docs/ui/ledgers/market.md § Rockets; docs/ui/SELECTION.md § The Launchpad's card).
--
-- EVERY SETTING IS PRESSED ON SCREEN, at the point the surface published, and read back
-- off the surface after app::render sent it through apply_space_command.
--
-- Run with: ProjectIo --verify scripts/verify/rocket_trade_ui.lua

local function has(s, needle) return string.find(s or "", needle, 1, true) ~= nil end
local function press(p) verify.click(p.x, p.y); verify.frames(3) end
local function park() verify.hover(2, 2, 2); verify.mouse(-1, -1); verify.frames(2) end

local function rockets_tab()
    verify.show_panel("market", true)
    verify.panel_view("market", 2)
    verify.frames(3)
    return verify.rocket_trade()
end

-- The player's Launchpad on the active body, its card opened by the tile's own button.
local function open_pad()
    for _, b in ipairs(verify.buildings()) do
        if b.player and b.type == "Launchpad" then
            verify.center_tile(b.x, b.y, 14)
            verify.select_building(b.x, b.y)
            verify.frames(3)
            if not verify.rocket_pad().drawn then
                local c = verify.tile_card()
                verify.click(c.back_x, c.back_y)
                verify.frames(3)
                for _, btn in ipairs(verify.tile_card().buttons) do
                    if btn.label == "Launchpad" then press(btn) break end
                end
            end
            park()
            return verify.rocket_pad()
        end
    end
    return verify.rocket_pad()
end

verify.goto_surface("home")
verify.frames(2)

-- ── No pads, then one: the tab says what is needed ──
local t = rockets_tab()
verify.expect(t.drawn and #t.pairs == 0 and has(t.empty, "You hold none."), "no pads: the tab says so")
print("empty: " .. t.empty)
verify.capture("rocket_trade_none")
verify.show_panel("market", false)

local f = verify.space_ledger_fixture()
verify.expect(f.pad, "a staffed home Launchpad stands")
t = rockets_tab()
verify.expect(#t.pairs == 0 and has(t.empty, "You hold one, on ") and has(t.empty, "Lander"),
              "one pad: the tab names it and what the second needs")
print("empty: " .. t.empty)
verify.capture("rocket_trade_one")
verify.show_panel("market", false)

-- ── The Launchpad's card ──
verify.expect(verify.rocket_trade_fixture(), "a second pad stands on another body")
local p = open_pad()
verify.expect(p.drawn, "the Launchpad's card draws its section")
print("pad: " .. p.rockets .. " | " .. p.boost .. " | " .. p.method.label)
verify.expect(has(p.rockets, "Rockets 4.0 / 4") and has(p.boost, "/ 1500"), "rockets of storage, boost of its cap")
verify.expect(p.round_trip.active and not p.one_way.active, "round trip only is the opening setting")
verify.capture("rocket_pad_card")

press(p.one_way); park(); p = verify.rocket_pad()
verify.expect(p.one_way.active and not p.round_trip.active, "a press sets one way trip")
verify.capture("rocket_pad_one_way")
press(p.one_way); park(); p = verify.rocket_pad()
verify.expect(p.round_trip.active, "pressing it again undoes it")
press(p.round_trip); park(); p = verify.rocket_pad()
verify.expect(p.round_trip.active, "pressing the resting choice changes nothing")
verify.hover(p.one_way.x, p.one_way.y, 3)
verify.capture("rocket_pad_hover")

press(p.method); p = verify.rocket_pad()
verify.expect(#p.methods == 4, "the picker lists every method")
local shut = 0
for _, m in ipairs(p.methods) do
    print("method: " .. string.gsub(m.label, "\n", " / ") .. "  [" .. m.reason .. "]")
    if not m.enabled then
        shut = shut + 1
        verify.expect(has(m.reason, "Needs ") and has(m.label, m.reason), "a shut method names its technology")
    end
end
verify.expect(shut >= 1 and p.methods[1].enabled and p.methods[1].active, "the first method runs, later ones are shut")
verify.capture("rocket_pad_methods")
press(p.methods[1]); park()

-- ── The Rockets tab, through the pad's own door ──
p = verify.rocket_pad()
press(p.door); park()
t = verify.rocket_trade()
verify.expect(t.drawn and #t.pairs == 2, "the door opens the tab: one row for each way round")
for _, r in ipairs(t.pairs) do print("pair: " .. r.head .. " | " .. r.verdict) end
verify.capture("rocket_trade_folded")
local out = t.pairs[1]
press(out.fold); park(); out = verify.rocket_trade().pairs[1]
verify.expect(out.open and has(out.trip, "Round trip"), "the row opens on the trip: " .. out.trip)
verify.expect(#out.load >= 1 and has(out.weight, " of ") and has(out.boost, "held") and has(out.profit, "Profit"),
              "it lists the load, the weight, the boost and the profit")
for _, g in ipairs(out.load) do print("load: " .. g) end
print(out.weight .. " | " .. out.boost .. " | " .. out.profit .. " | " .. out.reason)
verify.expect(out.flies, "the staged trip pays and flies")
verify.capture("rocket_trade_open")

-- A standing order: add, edit, clear, each on its own control.
press(out.add); park(); out = verify.rocket_trade().pairs[1]
verify.expect(#out.orders == 1, "Add places a standing order")
print("message: " .. verify.rocket_trade().message)
verify.capture("rocket_trade_order")
local was = out.orders[1].qty
press(out.orders[1].clear); park(); out = verify.rocket_trade().pairs[1]
verify.expect(#out.orders == 0, "x clears it (" .. was .. " a month)")
press(out.add); park()

-- The same pair on the full canvas.
press(verify.rocket_trade().pairs[1].full); park()
verify.capture("rocket_trade_canvas")
verify.fold(); verify.frames(2)

-- ── A trip that does not fly says why ──
verify.rocket_far_staffed(false)
verify.frames(40)
t = verify.rocket_trade()
verify.expect(not t.pairs[1].flies and t.pairs[1].verdict == "The receiving pad is not running",
              "a stopped far pad: " .. t.pairs[1].verdict)
verify.capture("rocket_trade_refused")
verify.rocket_far_staffed(true)

-- ── In flight ──
verify.econ_step(1)
verify.day_step(3)
verify.show_panel("market", false)
verify.show_panel("convoys", true)
verify.frames(3)
local js = verify.convoy_journeys()
local rockets = 0
for _, j in ipairs(js) do
    if has(j.what, "Rocket") then
        rockets = rockets + 1
        print(string.format("flight: %s | %s | %s > %s | %s | %s", j.what, j.cargo, j.from, j.to, j.overlay, j.lands))
        verify.expect(j.cargo ~= "" and has(j.lands, "Lands "), "a rocket's row gives its cargo and its day")
    end
end
verify.expect(rockets >= 1, "the month launched at least one rocket")
verify.capture("rocket_convoys")
verify.show_panel("convoys", false)

verify.command("ascend")
verify.set_overlay("supply")
verify.frames(3)
local marks = verify.rocket_marks()
verify.expect(#marks >= 1, "the Supply lens marks it on the Circumplanetary canvas")
if #marks >= 1 then
    verify.hover(marks[1].x, marks[1].y, 4)
    local h = verify.rocket_marks().hover
    print("hover: " .. h)
    verify.expect(has(h, "Rocket") and has(h, " > "), "its card names the trip")
    verify.capture("rocket_circum_hover")
    park()
end
verify.command("ascend")
verify.frames(3)
marks = verify.rocket_marks()
verify.expect(#marks >= 1, "and on the Solar canvas")
if #marks >= 1 then
    verify.hover(marks[1].x, marks[1].y, 4)
    verify.expect(has(verify.rocket_marks().hover, "Rocket"), "where its card opens too")
    verify.capture("rocket_solar_hover")
    park()
end

-- Held off a stopped pad, it waits and says why.
verify.rocket_far_staffed(false)
verify.day_step(20)
verify.show_panel("convoys", true)
verify.frames(3)
local waits = 0
for _, j in ipairs(verify.convoy_journeys()) do
    if j.wait ~= "" then
        waits = waits + 1
        print("waiting: " .. j.overlay .. " | " .. j.wait)
        verify.expect(j.overlay == "waiting" and j.lands == "", "a waiting rocket promises no day")
    end
end
verify.expect(waits >= 1, "a rocket over a stopped pad waits")
verify.capture("rocket_convoys_waiting")
verify.show_panel("convoys", false)
verify.frames(2)

-- ── A loss: the alert, and the ledger it opens ──
verify.expect(verify.stage_rocket_loss(), "a rocket is destroyed on its way")
verify.frames(20)
local alert
for _, a in ipairs(verify.alerts()) do if a.text == "Rocket lost" then alert = a end end
verify.expect(alert ~= nil, "the alert strip says a rocket was lost")
verify.capture("rocket_lost_alert")
if alert then press(alert); park() end
verify.capture("rocket_lost_ledger")
verify.frames(20)
alert = nil
for _, a in ipairs(verify.alerts()) do if a.text == "Rocket lost" then alert = a end end
verify.expect(alert == nil, "reading the ledger clears the alert")
verify.show_panel("convoys", false)

-- ── The Rocket Works' top-up ──
verify.goto_surface("home")
verify.frames(2)
for _, b in ipairs(verify.buildings()) do
    if b.player and b.type == "Launchpad" then
        -- The settle's 36 months come first: no top-up is paid until the campaign opens.
        verify.econ_step(36)
        local id = verify.stage_building(b.x, b.y + 1, "processing", "Rocket Works")
        verify.expect(id ~= 0, "a Rocket Works stands")
        -- A glut on the shelf it sells to, so its month is a loss; the far pad runs again with
        -- no rocket on its own shelf, so a pad still has room and the nation covers the loss.
        verify.rocket_far_staffed(true)
        verify.stock_market(verify.market_at(b.x, b.y + 1), "rockets", 5000)
        verify.econ_step(2)
        verify.center_tile(b.x, b.y + 1, 14)
        verify.select_building(b.x, b.y + 1)
        verify.frames(3)
        local c = verify.tile_card()
        if c.title ~= "Rocket Works" and c.back_x > 0 then
            verify.click(c.back_x, c.back_y)
            verify.frames(3)
        end
        for _, btn in ipairs(verify.tile_card().buttons) do
            if btn.label == "Rocket Works" then press(btn) break end
        end
        park()
        break
    end
end
local c = verify.tile_card()
print("works: " .. c.title .. " | net " .. c.net .. " | top-up " .. c.topup)
verify.expect(c.topup ~= "" and c.topup ~= "Cr 0.00", "a works that loses is topped up, and its card says by how much")
verify.expect(c.net:sub(1, 2) == "+0" or c.net:sub(1, 1) ~= "-", "the top-up stops the loss at break-even")
verify.capture("rocket_works_card")
verify.scroll_panel("building_money", 1)
verify.frames(3)
verify.capture("rocket_works_card_foot")
-- The card forecasts next month; the Budget states the month just closed, so close three,
-- by when the glut has taken the price down.
verify.econ_step(3)
verify.show_panel("balance", true)
verify.scroll_panel("balance", 1)
verify.frames(3)
verify.expect_scrolled("the Budget, down to its Assets")
verify.capture("rocket_budget")
verify.scroll_panel("", 0)
verify.show_panel("balance", false)

-- The Space ledger's Launch view reads the pad's rockets beside its boost.
verify.show_panel("space", true)
verify.panel_view("space", 0)
verify.frames(3)
verify.capture("rocket_space_launch")

verify.expect_no_clipping("rocket trade UI")
