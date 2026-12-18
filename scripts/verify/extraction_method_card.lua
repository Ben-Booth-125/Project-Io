-- A mine's method is its building (BL-1867, re-ruled Ben 2026-12-17; docs/economy/PRODUCTION.md
-- § Extraction methods, § A method is a building; docs/ui/SELECTION.md § A selected building).
--
--   E1  a hand-dug site on the player's deposit: its card names the good, and draws no method
--       control - no building changes its method.
--   E2  before the technology, the Build door on its tile lists no Mechanised row.
--   E3  with the Digitisation tree held, it does: the "Mechanised <site>" row, whose hover says
--       it trades in the hand-dug site, which works on until it is built.
--   E4  the set_recipe verb refuses the step on the site itself, and nothing moves.
--
-- The rows' hovers and the card are CAPTURED; the asserts read what the door publishes.
--
-- Run with: ProjectIo --verify scripts/verify/extraction_method_card.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.set_balance(5000000.0)

local VERB_SET_RECIPE = 2 -- corp_verb::set_recipe

local function close_ledgers()
    for _, p in ipairs({ "construction", "tile", "market", "balance", "corporation", "build", "tech_tree" }) do
        verify.show_panel(p, false)
    end
end

-- A trade-in is the nation's own building on its own ground, so the check aims at one of the
-- player's own finished mines (generation opens with some); a staged one is the fallback.
local site, id = nil, 0
for _, b in ipairs(verify.buildings()) do
    if b.player and b.complete and b.type == "Extraction Site" then
        site, id = { x = b.x, y = b.y }, b.id
        break
    end
end
for _, g in ipairs(site == nil and { "iron_ore", "coal", "copper_ore" } or {}) do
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

local function door()
    close_ledgers()
    verify.select_tile(site.x, site.y)
    verify.show_panel("construction", true)
    verify.construction_view(0)
    verify.frames(3)
    return verify.build_door()
end

-- The site's own: "Mechanised <its name>" (a coastal tile also offers a Mechanised wharf).
local function mechanised_row(d)
    for _, row in ipairs(d.rows or {}) do
        if row.name == "Mechanised " .. site.name then return row end
    end
    return nil
end

-- E1.
local c = look()
site.name = c.title or ""
print("extraction_method_card: site '" .. site.name .. "' at " .. site.x .. "," .. site.y)
print("extraction_method_card: method '" .. c.method .. "' status '" .. c.status .. "'")
verify.expect(c.is_expanded and c.player, "E1: the card is the player's own site")
verify.expect(c.card_scroll_max <= 0.5, string.format("E1: the card fits (%.1f px over)", c.card_scroll_max))
verify.capture("extraction_method_card")

-- E2.
local d = door()
verify.expect(d.drawn, "E2: the Build door drew on the site's tile")
verify.expect(mechanised_row(d) == nil, "E2: before the technology the door lists no Mechanised row")
verify.capture("extraction_method_door_locked")

-- E3.
local fx = verify.space_ledger_fixture()
verify.expect(fx.ok, "the Digitisation tree is held")
verify.set_balance(5000000.0)
d = door()
local row = mechanised_row(d)
verify.expect(row ~= nil, "E3: with the technology the door lists a Mechanised row")
if row ~= nil then
    -- The sentence is the "makes" cell's: the pip says what the building does.
    local makes = nil
    for _, col in ipairs(row.cols or {}) do
        if col.key == "makes" then makes = col end
    end
    local said = makes ~= nil and makes.text or ""
    print("extraction_method_card: row '" .. row.name .. "' makes '" .. said .. "'")
    for _, col in ipairs(row.cols or {}) do print("  col " .. col.key .. ": " .. col.text) end
    verify.expect(said:find("trades in", 1, true) ~= nil,
        "E3: its hover says it trades in the hand-dug site: " .. said)
    if makes ~= nil then verify.hover(makes.x, makes.y, 40) else verify.hover(row.x + 20, row.y + row.h * 0.5, 40) end
    verify.capture("extraction_method_door_row")
end

-- E4.
local r = verify.corp_command{ verb = VERB_SET_RECIPE, subject = id, recipe_name = "extraction_mechanised" }
verify.expect(r:sub(1, 8) == "rejected", "E4: the set_recipe verb refuses the step: " .. r)
verify.expect(look().method == c.method, "E4: and the card names what it did before")
print("extraction_method_card: done")
