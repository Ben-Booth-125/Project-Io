-- The method control on the player's own extraction site (BL-1867; docs/ui/SELECTION.md
-- § A selected building; docs/economy/PRODUCTION.md § Extraction methods).
--
--   E1  before the technology: the card names the site's good, and the ledger's press is
--       refused as tech_locked, moving nothing.
--   E2  with the Digitisation tree held: the step applies once and the card names the method.
--   E3  the site's inputs join the card's rows, each with a figure hover, beside its output.
--   E4  it goes back: the hand method applies, and none of the steps cost anything.
--   E5  the Construction ledger's Buildings view: the dropdown beside a building steps it, and
--       the "All" row above the type's buildings steps every stack that can step, both ways.
--   E6  a steel mill's rows carry its methods the same way, its hover the same card.
--
-- The method's hover card (its goods in and out) and the open lists are CAPTURED, never asserted:
-- no read reports them, so a press is aimed a fixed way from a point the surface does publish.
--
-- Run with: ProjectIo --verify scripts/verify/extraction_method_card.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.set_balance(5000000.0)

local function close_ledgers()
    for _, p in ipairs({ "construction", "tile", "market", "balance", "corporation", "build", "tech_tree" }) do
        verify.show_panel(p, false)
    end
end

local site, id = nil, 0
for _, g in ipairs({ "iron_ore", "coal", "copper_ore" }) do
    local d = verify.find_deposit_tile(g)
    if d ~= nil and d.x ~= nil then
        id = verify.stage_building(d.x, d.y, "extraction", g)
        if id ~= 0 then site = { x = d.x, y = d.y, good = g } break end
    end
end
verify.expect(site ~= nil, "a site stands on a deposit")
if site == nil then return end

local function look()
    close_ledgers()
    verify.select_building(site.x, site.y)
    verify.frames(3)
    return verify.tile_card()
end

local c = look()
local hand_line = c.method
print("extraction_method_card: method '" .. c.method .. "' status '" .. c.status .. "'")
verify.expect(c.is_expanded and c.player, "the card is the player's own site")
verify.expect(c.card_scroll_max <= 0.5, string.format("the card fits (%.1f px over)", c.card_scroll_max))
verify.capture("extraction_method_locked")
local function capture_dropdown(name, up) -- `up`: px from the first row to the control
    local at = verify.tile_card().recipe_rows[1].cols[1]
    verify.click(at.x, at.y - up)
    verify.frames(3)
    verify.hover(at.x, at.y - up + 40, 40)
    verify.capture(name)
    verify.press_escape()
    verify.frames(2)
end
capture_dropdown("extraction_method_list_locked", 70)
look()
local r = verify.method_grid_press(id, "extraction_mechanised")
verify.expect(r == "tech_locked", "E1: the step waits on the technology: " .. r)
verify.expect(look().method == c.method, "E1: and nothing moved")

local fx = verify.space_ledger_fixture()
verify.expect(fx.ok, "the Digitisation tree is held")
verify.set_balance(5000000.0)
local market = verify.market_at(site.x, site.y)
verify.stock_market(market, "engines", 1000.0)
verify.stock_market(market, "refined_fuel", 5000.0)
c = look()
capture_dropdown("extraction_method_list_open", 87) -- the refusal line above stands between
look()
r = verify.method_grid_press(id, "extraction_mechanised")
verify.expect(r == "applied", "E2: with the technology the step applies: " .. r)
c = look()
verify.expect(c.method:find("Mechanised", 1, true) ~= nil, "E2: the card names the method: " .. c.method)
local ins, outs = 0, 0
for _, row in ipairs(c.recipe_rows) do
    print(string.format("extraction_method_card: %s %-14s fig=%s shelf=%s mark=%s", row.input and "in " or "out",
                        row.good, row.figure, row.shelf, row.mark))
    if row.input then ins = ins + 1 else outs = outs + 1 end
    verify.expect(#row.cols >= 1 and row.cols[1].text ~= "", "E3: the row has a hover: " .. row.good)
end
verify.expect(ins >= 2 and outs >= 1, string.format("E3: inputs (%d) and output (%d) rows", ins, outs))
verify.expect(c.card_scroll_max <= 0.5, string.format("E3: the card fits (%.1f px over)", c.card_scroll_max))
verify.capture("extraction_method_mechanised")
local purse = verify.player_balance()
r = verify.method_grid_press(id, "extraction_hand")
verify.expect(r == "applied", "E4: the hand method applies: " .. r)
verify.expect(look().method == hand_line, "E4: and the card names the good alone again")
r = verify.method_grid_press(id, "extraction_mechanised")
verify.expect(r == "applied", "E4: and forward again, the same day: " .. r)
verify.expect(verify.player_balance() == purse, "E4: neither step cost anything")
verify.method_grid_press(id, "extraction_hand")

-- E5. A second site on the tile, so the type has an "All" row whatever else the nation owns.
local function open_group(bx, by)
    close_ledgers()
    verify.select_building(bx, by)
    verify.frames(3)
    local cc = verify.construction_controls()
    verify.expect(cc.open_ledger_ok, "E5: the card opens the ledger")
    verify.click(cc.open_ledger_x, cc.open_ledger_y)
    verify.frames(4)
    return verify.construction_controls()
end
-- The method column stands left of the net; the list's rows are one text line apart.
local COL, LINE = 250, 17
local function pick(y, n) -- the n-th method of the dropdown on the row at y
    verify.click(COL, y)
    verify.frames(3)
    verify.click(COL, y + LINE * n + 3)
    verify.frames(3)
end
local function running(gname)
    local n, mech = 0, 0
    for _, b in ipairs(verify.buildings()) do
        if b.player and b.group == gname then
            n = n + 1
            if verify.method_grid(b.id).active == "extraction_mechanised" then mech = mech + 1 end
        end
    end
    return n, mech
end

local second = verify.stage_building(site.x, site.y, "extraction", site.good)
print("extraction_method_card: a second site: " .. second)
local at = open_group(site.x, site.y)
verify.expect(at.member_ok, "E5: the type's rows draw")
local gname = verify.building_groups().expanded
local total = running(gname)
verify.hover(COL, at.member_y, 40)
verify.capture("method_row_hover")
pick(at.member_y, 2)
verify.expect(verify.method_grid(at.member).active == "extraction_mechanised", "E5: the row's dropdown steps its building")
verify.expect(verify.player_balance() == purse, "E5: for nothing")
verify.click(COL, at.member_y - LINE); verify.frames(3)
verify.hover(COL, at.member_y - LINE + LINE * 2 + 3, 40)
verify.capture("method_all_list")
verify.click(COL, at.member_y - LINE + LINE * 2 + 3); verify.frames(3) -- Escape would close the ledger
pick(at.member_y - LINE, 1)
pick(at.member_y - LINE, 2)
local n, mech = running(gname)
verify.expect(n == total and n > 1 and mech == n, string.format("E5: All steps every building of the type: %d of %d", mech, n))
pick(at.member_y - LINE, 1)
n, mech = running(gname)
verify.expect(mech == 0, string.format("E5: and back: %d of %d still on it", mech, n))

-- E6.
local other = nil
for _, g in ipairs({ "coal", "copper_ore", "stone", "silica" }) do
    local d = verify.find_deposit_tile(g)
    if d ~= nil and d.x ~= nil and (d.x ~= site.x or d.y ~= site.y) then other = d break end
end
local mill = other ~= nil and verify.stage_building(other.x, other.y, "processing", "steel") or 0
verify.expect(mill ~= 0, "E6: a steel mill stands")
if mill ~= 0 then
    at = open_group(other.x, other.y)
    verify.expect(at.member_ok, "E6: its rows draw")
    local mg = verify.method_grid(at.member)
    print("extraction_method_card: mill methods " .. mg.count .. " running " .. mg.active)
    verify.capture("method_mill_rows")
    verify.click(COL, at.member_y); verify.frames(3)
    verify.hover(COL, at.member_y + LINE * 2 + 3, 40)
    verify.capture("method_mill_list")
    verify.press_escape(); verify.frames(2)
end
print("extraction_method_card: done")
