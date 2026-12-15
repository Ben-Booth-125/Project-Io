-- The method control on the player's own extraction site (BL-1867; docs/ui/SELECTION.md
-- § A selected building; docs/economy/PRODUCTION.md § Extraction methods).
--
--   E1  before the technology: the card names the site's good, and the ledger's press is
--       refused as tech_locked, moving nothing.
--   E2  with the Digitisation tree held: the step applies once and the card names the method.
--   E3  the site's inputs join the card's rows, each with a figure hover, beside its output.
--   E4  it does not go back: the hand method is refused.
--
-- The open dropdown (the locked or priced step, naming the technology) is CAPTURED, never asserted:
-- no read reports where it stands, so the press is aimed a fixed way above the card's first row.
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
r = verify.method_grid_press(id, "extraction_hand")
verify.expect(r ~= "applied", "E4: the hand method is refused: " .. r)
print("extraction_method_card: done")
