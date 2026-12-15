-- BL-1610 (base and prospect UI): watching prospecting on the Planetary canvas and in
-- the Space ledger (docs/ui/PLANETARY.md, the Survey region mask row; docs/ui/DISCOVERY.md
-- § Mapping, then prospecting; docs/ui/ledgers/space.md).
--
-- verify.base_prospect_fixture() stages, straight into the stores (no launch or
-- research verb), on the home body's first gridded moon: the player nation's
-- Off-World Bases key; the moon MAPPED whole for the player and prospected nowhere;
-- two of the player's rovers active on it. verify.stage_prospect(n) prospects n
-- provinces by the prospecting rule itself.
--
-- Frames: the moon mapped and unprospected (the slate wash everywhere, the
-- Resource lens offering nothing), part-prospected, and the Prospecting view.

-- BL-1836 (prospecting body map): the Prospecting view shows one body, chosen in
-- its combo. Choose @p name through the combo (open it, press the body's item) and
-- return the ledger read after.
local function choose_prospect_body(name)
    local l = verify.space_ledger()
    if l.prospect_chosen ~= name and l.prospect_combo_x >= 0 then
        verify.click(l.prospect_combo_x, l.prospect_combo_y); verify.mouse(-1, -1); verify.frames(3)
        l = verify.space_ledger()
        for _, r in ipairs(l.prospect_rows) do
            if r.body == name and r.x >= 0 then
                verify.click(r.x, r.y); verify.mouse(-1, -1); verify.frames(3)
            end
        end
        l = verify.space_ledger()
    end
    print(string.format("base_prospect_ui: combo offers %d bodies, chosen %s; map drawn=%s %d/%d provinces",
        l.prospect_body_count, l.prospect_chosen, tostring(l.prospect_map_drawn),
        l.prospect_map_prospected, l.prospect_map_provinces))
    verify.expect(l.prospect_chosen == name, "the Prospecting combo chooses " .. name)
    verify.expect(l.prospect_map_drawn, "the chosen body's prospecting map is drawn")
    return l
end

verify.goto_surface("home")
verify.frames(2)
local staged = verify.base_prospect_fixture()
verify.expect(staged.staged, "the fixture staged the moon, its rovers and the key")
if not staged.staged then return end
print(string.format("base_prospect_ui: staged on %s: %d rovers", staged.body, staged.rovers))

-- ── The two-step mask: mapped, nothing prospected ──
verify.goto_surface(staged.body)
verify.mouse(-1, -1)
verify.frames(3)
local pm = verify.prospect_mask()
print(string.format("base_prospect_ui: mapped %d/%d, prospected %d, washed %d tiles, all=%s",
    pm.mapped, pm.total, pm.prospected, pm.washed, tostring(pm.all)))
verify.expect(not pm.all, "the moon reads the two-step mask, not 'everything known'")
verify.expect(pm.mapped == pm.total and pm.total > 0, "the moon is mapped whole")
verify.expect(pm.prospected == 0, "nothing is prospected yet")
verify.expect(pm.washed > 0, "mapped, unprospected ground draws under the slate wash")
verify.capture("base_prospect_mapped")

verify.set_overlay("resource")
verify.frames(3)
pm = verify.prospect_mask()
print(string.format("base_prospect_ui: resource lens key offers %d goods before prospecting", pm.key_rows))
verify.expect(pm.key_rows == 0, "the Resource lens offers no good on unprospected ground")
verify.capture("base_prospect_lens_unprospected")

-- ── BL-1815 (prospecting tab actions): the moon's Prospecting row names its
--    prospectors - the two active rovers - and their rate, read from the rule ──
do
    local px, py = verify.nav_slot(9)
    if px then
        verify.click(px, py); verify.mouse(-1, -1); verify.frames(3)
        local l = verify.space_ledger()
        if l.tabs[5] and l.tabs[5].x >= 0 and l.view ~= 4 then
            verify.click(l.tabs[5].x, l.tabs[5].y); verify.mouse(-1, -1); verify.frames(3)
        end
        l = choose_prospect_body(staged.body)
        local row = nil
        for _, r in ipairs(l.prospect_rows) do if r.body == staged.body then row = r end end
        verify.expect(row ~= nil, "Prospecting offers the moon before any prospect")
        verify.expect(l.prospect_map_prospected == 0, "the map draws no prospected province before any prospect")
        if row ~= nil then
            print(string.format("base_prospect_ui: prospectors rovers %d, rate %d | %s | %s | %s",
                row.rovers, row.rate, row.state_text, row.action_text, row.wait_text))
            verify.expect(row.rovers == staged.rovers, "the row counts the two active rovers")
            verify.expect(row.rate > 0 and row.rate % 2 == 0, "the row reads their combined rate: " .. row.rate)
            verify.expect(row.state_text:find("2 rovers") ~= nil and row.state_text:find(" a month") ~= nil,
                "the row names its prospectors and the rate: " .. row.state_text)
            verify.expect(row.action_text == "", "a body being prospected names no action")
        end
        verify.capture("base_prospect_ledger_prospectors")
        -- Leave on the Launch view, then close by the rail, so the later section's
        -- Prospecting press opens the tab rather than toggling the ledger shut.
        l = verify.space_ledger()
        verify.click(l.tabs[1].x, l.tabs[1].y); verify.mouse(-1, -1); verify.frames(2)
        verify.click(px, py); verify.mouse(-1, -1); verify.frames(2)
    end
    verify.goto_surface(staged.body)
    verify.frames(2)
end

-- ── Part-prospected: one province at a time (BL-1798 (prospecting rework)) ──
-- The first prospect partitions a body that has no provinces yet, so the province
-- total is read after it.
local first = verify.stage_prospect(1)
local provinces = verify.prospect_mask().provinces
local half = math.max(1, math.floor(provinces / 2))
local done = first + verify.stage_prospect(half - first)
verify.frames(3)
local pm2 = verify.prospect_mask()
print(string.format("base_prospect_ui: prospected %d of %d provinces (asked %d): washed %d tiles, key offers %d goods",
    pm2.prospected, pm2.provinces, half, pm2.washed, pm2.key_rows))
verify.expect(provinces > 1, "the moon holds more than one province to prospect")
verify.expect(done == half and pm2.prospected == half, "the staged provinces read prospected, one by one")
verify.expect(pm2.washed < pm.washed, "prospected ground leaves the wash")
verify.capture("base_prospect_lens_partial")

-- Everything prospected: the wash is gone and the body reads surveyed.
verify.stage_prospect(pm2.provinces)
verify.frames(3)
local pm3 = verify.prospect_mask()
print(string.format("base_prospect_ui: all prospected: washed %d, key offers %d goods, all=%s",
    pm3.washed, pm3.key_rows, tostring(pm3.all)))
verify.expect(pm3.washed == 0, "no wash once every region is prospected")
verify.expect(pm3.key_rows >= pm2.key_rows, "the key offers at least what it did part-prospected")
verify.set_overlay("none")
verify.frames(2)

-- ── The Space ledger's Prospecting tab (BL-1798 (prospecting rework)) ──
local sx, sy = verify.nav_slot(9)
if sx then
    verify.click(sx, sy); verify.mouse(-1, -1); verify.frames(3)
    local led = verify.space_ledger()
    local tab = led.tabs[5]
    verify.expect(tab ~= nil and tab.x >= 0, "the Space ledger draws a Prospecting tab")
    if tab ~= nil and tab.x >= 0 then
        verify.click(tab.x, tab.y); verify.mouse(-1, -1); verify.frames(3)
        led = choose_prospect_body(staged.body)
        local row = nil
        for _, r in ipairs(led.prospect_rows) do
            print(string.format("  prospecting %-20s provinces %d/%d, regions %d/%d, sites %d, found: %s",
                r.body, r.prospected, r.provinces, r.mapped, r.regions, r.sites, r.goods))
            if r.body == staged.body then row = r end
        end
        verify.expect(led.view == 4 and row ~= nil, "Prospecting lists the moon")
        verify.expect(row ~= nil and led.prospect_map_provinces == row.provinces
                      and led.prospect_map_prospected == row.provinces,
            "the map draws every one of the moon's provinces prospected")
        verify.expect(row ~= nil and row.provinces > 0 and row.prospected == row.provinces,
            "the moon's row reads every province prospected")
        verify.expect(row ~= nil and row.sites > 0, "the moon's row counts provinces open to a base")
        verify.expect(row ~= nil and row.state_text == "Every province prospected." and row.action_text == "",
            "a wholly prospected body says so and names no action")
        verify.capture("base_prospect_ledger_prospecting")
        verify.click(tab.x, tab.y); verify.mouse(-1, -1); verify.frames(2)
        verify.expect(not verify.space_ledger().open, "re-pressing the active Prospecting tab closes the ledger")
    end
end
verify.goto_surface(staged.body)
verify.frames(2)

