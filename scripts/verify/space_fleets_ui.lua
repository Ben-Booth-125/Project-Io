-- BL-1609 (fleet UI): space fleets drawn on the Circumplanetary and Solar rungs,
-- selected and ordered from the Selection band (move with its delta-v preview,
-- dock, refuel, bombard), debris drawn per node, and the Military ledger's Design
-- tab gaining space hulls (docs/ui/CIRCUMPLANETARY.md, SOLAR.md, SELECTION.md
-- § The space-unit element, docs/military/SPACE_FLEETS.md).
--
-- verify.space_fleet_fixture() stages, straight into the stores (no raise verb:
-- the pad, the shelf and the keys are not what the canvas check is about): a
-- player Frigate design; two player Frigates idle in the home low orbit, tanks
-- full; a player Frigate in transit from the home low orbit to the first moon's
-- low orbit, a third of the way; a rival Frigate idle in the home high orbit; and
-- debris at the home high orbit. Returns what it staged and nothing else.
--
-- Frames: the rung at rest, a fleet hovered, the fleet selected with Move armed
-- and a destination picked (the preview), after the move is confirmed, the Solar
-- rung, and the Design tab's Space theatre with a hull open.

-- BL-1819: a Launchpad (staged on the moon, out of the home rung's frames) gives
-- Recruit's Space tab a site, so its rows - and an obsolete design's - can draw.
verify.goto_surface("moon")
local recruit_pad = verify.stage_building(2, 2, "launchpad")
verify.goto_surface("home")
verify.command("ascend")
verify.frames(2)

local staged = verify.space_fleet_fixture()
print(string.format("space_fleets_ui: staged %d units (%d in transit), debris %s",
    staged.units or 0, staged.in_transit or 0, tostring(staged.debris)))
verify.expect((staged.units or 0) >= 3, "the fixture staged space units")

verify.mouse(-1, -1)
verify.frames(2)
verify.capture("space_fleets_rest")

-- ── The fleets drawn ──
local fleets = verify.circum_fleets()
print(string.format("space_fleets_ui: %d fleet marks", #fleets))
local mine, rival, moving = nil, nil, nil
local me = staged.player or 0
for _, f in ipairs(fleets) do
    print(string.format("  lead=%-6d owner=%-6d %-8s x%d at %-24s (%.1f,%.1f) r=%.1f%s share=%.2f",
        f.lead, f.owner, f.hull, f.count, f.node, f.x, f.y, f.r, f.in_transit and " transit" or "", f.share))
    if f.in_transit then moving = f
    elseif f.owner == me then mine = f
    else rival = f end
end
verify.expect(mine ~= nil and mine.count == 2, "the player's two idle Frigates draw as one fleet of two")
verify.expect(rival ~= nil, "the rival's Frigate draws as its own fleet")
verify.expect(moving ~= nil, "the travelling Frigate draws on its segment")
if moving ~= nil then
    verify.expect(moving.share > 0.05 and moving.share < 0.95, "the travelling mark sits part-way along its segment")
end

-- ── Debris ──
local deb = verify.circum_debris()
print(string.format("space_fleets_ui: %d debris marks", #deb))
for _, d in ipairs(deb) do print(string.format("  debris at %s level %.1f (%.1f,%.1f)", d.node, d.level, d.x, d.y)) end
if staged.debris then verify.expect(#deb >= 1, "the staged debris draws at its node") end

-- ── Storm marks: derived from the seed's quarter, so only reported ──
for _, a in ipairs(verify.circum_assets()) do
    if a.storm then print("space_fleets_ui: storm-struck " .. a.kind .. " " .. a.id) end
end

if mine == nil then return end

-- ── Hover, then select, the player's fleet ──
verify.hover(mine.x, mine.y, 3)
verify.expect(verify.circum_fleet_hovered() == mine.lead, "the fleet answers the hover")
verify.capture("space_fleets_hover")
verify.click(mine.x, mine.y)
verify.frames(2)
verify.expect(verify.circum_selected() == mine.lead, "a press on the fleet selects its lead unit")
verify.mouse(-1, -1)
verify.frames(2)
verify.capture("space_fleets_selected")

local card = verify.fleet_card()
local press = {}
for _, p in ipairs(card.presses) do
    press[p.name] = p
    print(string.format("  press %-12s (%.0f,%.0f) %s %s", p.name, p.x, p.y, p.enabled and "on" or "off", p.reason))
end
verify.expect(press.move ~= nil and press.dock ~= nil and press.refuel ~= nil and press.bombard ~= nil,
    "the card carries Move, Dock, Refuel and Bombard")
if press.dock ~= nil then verify.expect(not press.dock.enabled, "Dock is off with no station of the player's here") end

-- ── BL-1812 (refuel fleet message): the fixture's two Frigates sit at full tanks, so a
-- fleet Refuel sends nothing and answers with ONE line saying so - never "no propellant
-- to draw", which reads as an empty depot. ──
if press.refuel ~= nil then
    verify.click(press.refuel.x, press.refuel.y)
    verify.frames(2)
    local line = verify.fleet_card().message or ""
    print("space_fleets_ui: fleet refuel on full tanks: " .. line)
    verify.expect(line == "Refuel: every tank is full.", "a fleet Refuel on full tanks answers one 'every tank is full' line")
    verify.expect(string.find(line, "no propellant", 1, true) == nil, "a full tank is not worded as no propellant to draw")
end

-- ── BL-1794 (fleet selection element): the army group element's frame ──
print(string.format("space_fleets_ui: fleet card %s, %d ship rows, orders on %d",
    tostring(card.fleet_view), #card.ships, card.subjects or 0))
verify.expect(card.fleet_view and #card.ships == 2, "a fleet of two opens the fleet card, one row per ship")
verify.expect(card.subjects == 2, "with none ticked the orders apply to the whole fleet")
local grid = verify.stat_grids()["space_fleet"]
verify.expect(grid ~= nil and #grid > 0, "the fleet card draws the fleet's stat grid")
local row2 = card.ships[2]
if row2 ~= nil and row2.tick_x > 0 then
    verify.click(row2.tick_x, row2.tick_y)
    verify.frames(2)
    card = verify.fleet_card()
    verify.expect(card.subjects == 1 and card.ships[2].ticked, "a ticked ship takes the orders alone")
    verify.capture("space_fleets_ticked")
    verify.click(row2.tick_x, row2.tick_y)
    verify.frames(2)
    card = verify.fleet_card()
    verify.expect(card.subjects == 2, "unticking returns the orders to the whole fleet")
end
if row2 ~= nil then
    -- A row's name is the door to that ship's card; its header leads back.
    verify.click(row2.x, row2.y)
    verify.frames(2)
    card = verify.fleet_card()
    verify.expect(not card.fleet_view and card.ship_card == row2.unit and verify.circum_selected() == row2.unit,
        "a row's name opens that ship's card")
    verify.capture("space_fleets_ship_card")
    -- BL-1811 (ship card like fleet): the ship's card takes the fleet card's frame - its
    -- one row (no tick box), its own stat grid, and the orders on that ship alone.
    local sgrid = verify.stat_grids()["space_ship"]
    verify.expect(#card.ships == 1 and card.ships[1].unit == row2.unit and card.ships[1].tick_x < 0,
        "a ship's card draws its one row, with no tick box")
    verify.expect(sgrid ~= nil and #sgrid > 0, "a ship's card draws its own stat grid")
    verify.expect(card.subjects == 1, "a ship's card orders that ship alone")
    for _, p in ipairs(card.presses) do press[p.name] = p end
    verify.expect(press.fleet_back ~= nil, "a ship's card carries the way back to its fleet")
    if press.fleet_back ~= nil then
        verify.click(press.fleet_back.x, press.fleet_back.y)
        verify.frames(2)
        card = verify.fleet_card()
        verify.expect(card.fleet_view and verify.circum_selected() == mine.lead, "back returns to the fleet card")
    end
    press = {}
    for _, p in ipairs(card.presses) do press[p.name] = p end
end

-- ── BL-1813 (space right-click move): with the fleet selected, a right-click on a node
-- sends the ordered ships there - refused at the node it already holds, and sent when
-- one ship is ticked and the node is another. A ring's foot is a point on the ring
-- clear of the body disc (which would mean its low orbit) and of the marks. ──
do
    local nodes = verify.circum_nodes()
    local high_name = (string.gsub(mine.node, "low orbit", "high orbit"))
    local own, high = nil, nil
    for _, n in ipairs(nodes) do
        if n.name == mine.node then own = n end
        if n.name == high_name then high = n end
    end
    verify.expect(own ~= nil and high ~= nil and own.ring_r > 0 and high.ring_r > 0,
        "the fleet's low orbit and its body's high orbit are drawn as rings")
    if own ~= nil and high ~= nil then
        verify.hover(own.foot_x, own.foot_y, 2)
        print("space_fleets_ui: hovering " .. verify.circum_node_hovered() .. " for a right-click")
        verify.click(own.foot_x, own.foot_y, "right")
        verify.frames(2)
        card = verify.fleet_card()
        print("space_fleets_ui: right-click on its own node: '" .. (card.right_click_refusal or "") .. "'")
        verify.expect(card.right_click_refusal == "Already there." and card.right_click_moves == 0,
            "a right-click on the node the fleet holds is refused, with its reason")
        verify.capture("space_fleets_right_click_refused")

        -- Tick the second ship: the right-click takes it alone, as the card's Move would.
        local r2 = card.ships[2]
        if r2 ~= nil and r2.tick_x > 0 then
            verify.click(r2.tick_x, r2.tick_y)
            verify.frames(2)
        end
        local before = 0
        for _, f in ipairs(verify.circum_fleets()) do if f.in_transit then before = before + 1 end end
        verify.hover(high.foot_x, high.foot_y, 2)
        print("space_fleets_ui: hovering " .. verify.circum_node_hovered() .. " for a right-click")
        verify.click(high.foot_x, high.foot_y, "right")
        verify.frames(3)
        card = verify.fleet_card()
        local after_rc = 0
        for _, f in ipairs(verify.circum_fleets()) do if f.in_transit then after_rc = after_rc + 1 end end
        print(string.format("space_fleets_ui: right-click on %s: moves %d, refusal '%s', transit marks %d -> %d",
            high.name, card.right_click_moves or 0, card.right_click_refusal or "", before, after_rc))
        verify.expect(card.right_click_moves == 1 and card.right_click_refusal == "",
            "a right-click on another node sends the ticked ship")
        verify.expect(after_rc == before + 1, "the right-clicked ship is in transit (one more travelling mark)")
        verify.mouse(-1, -1)
        verify.frames(2)
        verify.capture("space_fleets_right_click_moved")
        -- The ship that left is no longer in the fleet: the card is the one ship left.
        card = verify.fleet_card()
        press = {}
        for _, p in ipairs(card.presses) do press[p.name] = p end
    end
end

-- ── Move: armed, a destination picked, the preview, confirmed ──
verify.click(press.move.x, press.move.y)
verify.frames(2)
card = verify.fleet_card()
print(string.format("space_fleets_ui: Move armed, %d destinations", #card.dest_rows))
verify.expect(card.move_armed and #card.dest_rows > 0, "Move lists destinations")
local pick = nil
for _, r in ipairs(card.dest_rows) do
    if r.affordable and (pick == nil or r.dv < pick.dv) then pick = r end
end
verify.expect(pick ~= nil, "a destination the budget can pay is listed")
if pick == nil then return end
verify.click(pick.x, pick.y)
verify.frames(2)
card = verify.fleet_card()
print(string.format("space_fleets_ui: picked %s, preview dv %.1f of %.1f", pick.node, card.preview_dv, card.preview_budget))
verify.expect(card.preview_dv > 0 and card.preview_budget >= card.preview_dv,
    "the preview shows the move's delta-v against the budget before confirming")
verify.capture("space_fleets_move_preview")

-- Toggle: re-pressing Move disarms it.
for _, p in ipairs(card.presses) do press[p.name] = p end
verify.click(press.move.x, press.move.y)
verify.frames(2)
card = verify.fleet_card()
verify.expect(not card.move_armed and #card.dest_rows == 0, "re-pressing the lit Move disarms it (the toggle rule)")

-- Arm again, pick, confirm.
for _, p in ipairs(card.presses) do press[p.name] = p end
verify.click(press.move.x, press.move.y)
verify.frames(2)
card = verify.fleet_card()
for _, r in ipairs(card.dest_rows) do if r.node == pick.node then pick = r end end
verify.click(pick.x, pick.y)
verify.frames(2)
card = verify.fleet_card()
for _, p in ipairs(card.presses) do press[p.name] = p end
verify.expect(press.confirm_move ~= nil and press.confirm_move.enabled, "Confirm move is offered")
if press.confirm_move ~= nil then
    verify.click(press.confirm_move.x, press.confirm_move.y)
    verify.frames(3)
end
card = verify.fleet_card()
print("space_fleets_ui: after confirm: " .. (card.message or ""))
local after = verify.circum_fleets()
local transit_marks = 0
for _, f in ipairs(after) do if f.in_transit then transit_marks = transit_marks + 1 end end
verify.expect(transit_marks >= 2, "the confirmed move puts the unit in transit (a second travelling mark)")
verify.mouse(-1, -1)
verify.frames(2)
verify.capture("space_fleets_moved")

-- ── Solar rung ──
verify.command("ascend")
verify.frames(3)
local solar = verify.solar_fleets()
print(string.format("space_fleets_ui: %d solar fleet marks", #solar))
for _, f in ipairs(solar) do
    print(string.format("  solar lead=%-6d owner=%-6d %s x%d at %s%s", f.lead, f.owner, f.hull, f.count, f.node,
        f.in_transit and " transit" or ""))
end
verify.expect(#solar >= 1, "the Solar rung draws the fleets at their body")
verify.capture("space_fleets_solar")

-- ── The Military ledger's Design tab: the Space theatre ──
-- BL-1819: Save re-checks every key, so hold the Early Space tree the Frigate's
-- staged modules come from (an existing staging call).
print(string.format("space_fleets_ui: Early Space nodes held %d", verify.hold_early_space(9)))
local sx, sy = verify.nav_slot(7) -- the Military ledger's rail slot (military_ledger.lua)
if sx then
    verify.click(sx, sy)
    verify.frames(3)
end
local led = verify.military_ledger()
if led.open and led.tab_design_x > 0 then
    verify.click(led.tab_design_x, led.tab_design_y)
    verify.frames(2)
    led = verify.military_ledger()
    local space_tab = nil
    for _, t in ipairs(led.theatre_tabs) do if t.tab == 1 and t.theatre == "space" then space_tab = t end end
    verify.expect(space_tab ~= nil, "Design offers a Space theatre")
    if space_tab ~= nil then
        verify.click(space_tab.x, space_tab.y)
        verify.frames(2)
        local d = verify.space_designs()
        print(string.format("space_fleets_ui: %d hull rows", #d.hull_rows))
        verify.expect(#d.hull_rows == 5, "the Space theatre lists the five hulls")
        local frig = nil
        for _, r in ipairs(d.hull_rows) do if r.name == "Frigate" then frig = r end end
        if frig ~= nil then
            verify.expect(frig.enabled, "the staged Frigate design reads as live")
            verify.click(frig.x, frig.y)
            verify.frames(2)
            d = verify.space_designs()
            -- BL-1799: the row opens the space design canvas on the Frigate.
            verify.expect(d.open_hull == 3 and d.drawn_hull == 3 and #d.design_presses >= 1,
                          "a hull row opens the space design canvas with a Save press")
            -- BL-1819 (space designer tidy): one header - the ledger's rows list the hulls.
            verify.expect(#d.hull_tabs == 0, "the canvas draws no hull picker (the ledger lists the hulls)")
            verify.expect(#d.slot_boxes == 4, "the Frigate draws four slots on its hull (drive, tanks, armour, armament)")
            verify.expect(d.valid and d.dv_empty > 0 and math.abs(d.dv_laden - d.dv_empty) < 0.01,
                          "the staged design reads live: a Frigate has no hold, so laden equals empty")
            local drive = nil
            for _, b in ipairs(d.slot_boxes) do if b.id == 0 then drive = b end end
            if drive ~= nil then
                verify.click(drive.x, drive.y)
                verify.frames(2)
                d = verify.space_designs()
                verify.expect(d.slot_open == 0 and #d.module_rows >= 1, "a slot box opens its module list")
                print(string.format("space_fleets_ui: drive list %d rows; dv empty %.1f, dry %.0f, wet %.0f, upkeep %.1f",
                                    #d.module_rows, d.dv_empty, d.dry_mass, d.wet_mass, d.upkeep))
            end
            verify.capture("space_fleets_designer")
            if drive ~= nil then
                verify.click(drive.x, drive.y)
                verify.frames(2)
                d = verify.space_designs()
                verify.expect(d.slot_open == -1, "re-pressing the lit slot box folds its list (the toggle rule)")
            end

            -- BL-1819: a design is named at Save; the row reads the name.
            verify.expect(verify.space_design_name("Lancer"), "the name field takes a name")
            verify.mouse(-1, -1)
            verify.frames(2)
            d = verify.space_designs()
            local save = nil
            for _, p in ipairs(d.design_presses) do if p.name == "save" then save = p end end
            print(string.format("space_fleets_ui: name '%s' (saved '%s') changed %s; Save %s %s", d.name_shown,
                d.name_saved, tostring(d.name_changed), save and (save.enabled and "on" or "off") or "absent",
                save and save.reason or ""))
            verify.expect(d.name_changed and save ~= nil and save.enabled, "a name change alone enables Save")
            verify.capture("space_fleets_designer_named")
            if save ~= nil and save.enabled then
                verify.click(save.x, save.y)
                verify.mouse(-1, -1)
                verify.frames(3)
            end
            d = verify.space_designs()
            local named = nil
            for _, r in ipairs(d.hull_rows) do if r.name == "Frigate" then named = r end end
            verify.expect(named ~= nil and named.reason == "Frigate: Lancer",
                "the Design row reads the hull and its name: " .. tostring(named and named.reason))
            verify.expect(d.name_saved == "Lancer" and not d.name_changed, "the name is saved with the design")

            -- BL-1819: Obsolete follows the land idiom - a checkbox per saved design.
            local function obsolete_row()
                for _, r in ipairs(verify.space_designs().obsolete_rows) do
                    if r.name == "Frigate" then return r end
                end
                return nil
            end
            local ob = obsolete_row()
            verify.expect(ob ~= nil and not ob.enabled and ob.reason == "Frigate: Lancer",
                "Obsolete designs lists the Frigate by its title, unticked")
            if ob ~= nil then
                verify.click(ob.x, ob.y)
                verify.mouse(-1, -1)
                verify.frames(3)
            end
            ob = obsolete_row()
            verify.expect(ob ~= nil and ob.enabled, "ticking marks the Frigate's design obsolete")
            verify.capture("space_fleets_design_rows")
            verify.click(frig.x, frig.y)
            verify.frames(2)
            d = verify.space_designs()
            verify.expect(d.open_hull == -1, "re-pressing the open hull row closes the canvas (the toggle rule)")
        end
    end
else
    print("space_fleets_ui: the Military ledger did not open; the designer leg is skipped")
end

-- ── BL-1800: the Military ledger's Recruit tab, Space theatre ──
led = verify.military_ledger()
if led.open and led.tab_recruit_x > 0 then
    verify.click(led.tab_recruit_x, led.tab_recruit_y)
    verify.frames(2)
    led = verify.military_ledger()
    local rspace = nil
    for _, t in ipairs(led.theatre_tabs) do if t.tab == 0 and t.theatre == "space" then rspace = t end end
    verify.expect(rspace ~= nil, "Recruit offers a Space theatre")
    if rspace ~= nil then
        verify.click(rspace.x, rspace.y)
        verify.frames(2)
        led = verify.military_ledger()
        verify.expect(led.recruit_theatre == "space", "the Space tab switches Recruit to the space sites")
        print(string.format("space_fleets_ui: Recruit Space lists %d sites, %d rows (staged pad %d)",
            led.space_sites, #led.space_raises, recruit_pad))
        verify.expect(led.space_sites > 0, "the staged pad gives Recruit Space a site")
        -- BL-1819: the obsolete Frigate is hidden behind "Show obsolete (n)".
        local function frigate_rows(l)
            local n, obs = 0, true
            for _, r in ipairs(l.space_raises) do
                if r.hull == 3 then n = n + 1; obs = obs and r.obsolete end
            end
            return n, obs
        end
        local fn = frigate_rows(led)
        verify.expect(led.space_obsolete_hidden == 1 and fn == 0,
            string.format("the obsolete Frigate is hidden (hidden %d, Frigate rows %d)", led.space_obsolete_hidden, fn))
        if led.space_show_obsolete_x >= 0 then
            verify.click(led.space_show_obsolete_x, led.space_show_obsolete_y)
            verify.mouse(-1, -1)
            verify.frames(2)
            led = verify.military_ledger()
            local fn2, obs2 = frigate_rows(led)
            print(string.format("space_fleets_ui: shown obsolete: %d Frigate rows", fn2))
            verify.expect(led.space_show_obsolete and fn2 > 0 and obs2,
                "Show obsolete lists the Frigate again, marked obsolete")
            verify.capture("space_fleets_recruit_obsolete")
            verify.click(led.space_show_obsolete_x, led.space_show_obsolete_y)
            verify.mouse(-1, -1)
            verify.frames(2)
            led = verify.military_ledger()
        end
        for _, r in ipairs(led.space_raises) do
            print(string.format("  site %-6d %s hull %d raise %s %s", r.site, r.at_station and "station" or "pad",
                r.hull, r.enabled and "live" or "off", r.reason))
            verify.expect(r.enabled or r.reason ~= "", "a greyed Raise names its reason")
        end
        -- BL-1829 (space recruit table): the land table's layout - a raising-site picker
        -- that lists the staged pad, one row per hull at the chosen site with its build
        -- days, and no Design press on a row (the designer opens from the Design tab).
        local pad_row = nil
        for _, sr in ipairs(led.space_site_rows) do
            print(string.format("  site row %-6d %s (%.0f,%.0f)", sr.site, sr.at_station and "station" or "pad", sr.x, sr.y))
            if sr.site == recruit_pad and not sr.at_station then pad_row = sr end
        end
        verify.expect(pad_row ~= nil, "the site picker lists the staged Launchpad")
        if pad_row ~= nil then
            verify.click(pad_row.x, pad_row.y)
            verify.frames(2)
            led = verify.military_ledger()
            verify.expect(led.space_site == recruit_pad, "pressing a site row picks it")
        end
        local designs = 0
        for _, r in ipairs(led.space_raises) do
            if r.design_x ~= nil then designs = designs + 1 end
            verify.expect(r.site == led.space_site, "every row raises at the chosen site")
            verify.expect((r.build_days or 0) > 0, "every row prints its build days")
        end
        verify.expect(designs == 0, "no row carries a Design press")
        verify.capture("space_fleets_recruit")
    end
end
