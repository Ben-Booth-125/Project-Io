-- Verify the Space ledger (rail slot 9; docs/ui/ledgers/space.md).
--
-- 1. Slot 9 is Space: pressing it opens the ledger on Launch.
-- 2. Launch: the class picker, the destination list (free slots only for a
--    slot-holding class), the quote, and the Launch press - a station core to
--    the home low orbit, then a Comms satellite to the home high orbit, each
--    through the real press and the near-space seam.
-- 3. Assets: one row per launched asset, with coverage.
-- 4. Stations: the inventory - a row selects the station, and the Selection
--    band's station element (BL-1792) manages it: three columns, the grid 5x3
--    with the core at the centre and the edge marked; after a quarter the core is
--    in place and the budgets read its supply. A slot press makes the module list
--    live; picking Power fills the slot (the grid read changes), and a quarter
--    later the power budget carries it.
-- 5. Templates: Save layout (the element's template row) lists the template.
-- 6. Crew: the pool and the training centres.
-- 7. Toggle rule: re-pressing the active tab closes the ledger; the rail re-opens
--    it and re-pressing the rail closes it.
--
-- Staging: verify.space_ledger_fixture gives the player nation the technology, a
-- staffed Launchpad and training centre, astronauts, money and a stocked home
-- shelf - and nothing in space. Every launch is a press on the ledger, every fit
-- a press on the station element.

verify.goto_surface("home")
verify.clear_selection()
verify.set_overlay("none")
verify.mouse(-1, -1)
verify.frames(3)

local fails = 0
local function check(cond, msg)
    if cond then print("space_ledger: PASS " .. msg)
    else print("space_ledger: FAIL " .. msg); fails = fails + 1 end
    verify.expect(cond, msg)
end
local function press(x, y)
    verify.click(x, y)
    verify.mouse(-1, -1)
    verify.frames(3)
end
local function led() return verify.space_ledger() end

local function module_press(id)
    return function(l)
        for _, m in ipairs(l.module_presses) do if m.id == id then return m end end
        return nil
    end
end

local fx = verify.space_ledger_fixture()
check(fx.ok, "the fixture staged a pad and a stocked shelf (staged " .. tostring(fx.staged) .. ")")

-- 1. The rail.
local sx, sy = verify.nav_slot(9)
assert(sx, "rail slot 9 was not drawn")
press(sx, sy)
check(verify.pointer_target().open_panel == "space", "slot 9 opens the Space ledger")
check(led().view == 0, "it opens on Launch")

local function node_row(kind)
    for _, n in ipairs(led().node_rows) do
        if n.body == fx.home_body and n.kind == kind then return n end
    end
    return nil
end

-- 2. A station core to home low orbit (kind 1).
local l = led()
check(#l.class_presses == 4, "four launch classes drawn")
press(l.class_presses[2].x, l.class_presses[2].y)
check(led().launch_class == 1, "Station core chosen")
local low = node_row(1)
check(low ~= nil, "the home low orbit is a destination row")
if low then
    check(low.free > 0, "the row shows a free slot (" .. low.free .. "/" .. low.capacity .. ")")
    press(low.x, low.y)
end
l = led()
check(l.launch.enabled, "the core's quote is clear: " .. tostring(l.launch.reason))
check(l.launch_cost > 0, "the quote prices it: " .. tostring(l.launch_cost))
verify.capture("space_ledger_launch")
press(l.launch.x, l.launch.y)
check(led().message == "Found station: done.", "Found station: " .. led().message)

-- A Comms satellite to the home high orbit (kind 2).
l = led()
press(l.class_presses[1].x, l.class_presses[1].y)
l = led()
check(#l.role_presses == 4, "four roles drawn for a satellite")
press(l.role_presses[1].x, l.role_presses[1].y) -- Comms
local high = node_row(2)
check(high ~= nil, "the home high orbit is a destination row")
if high then press(high.x, high.y) end
l = led()
check(l.launch.enabled, "the satellite's quote is clear: " .. tostring(l.launch.reason))
press(l.launch.x, l.launch.y)
check(led().message == "Launch: done.", "Launch satellite: " .. led().message)

-- 3. Assets.
press(led().tabs[2].x, led().tabs[2].y)
l = led()
check(l.view == 1, "Assets view")
check(#l.asset_rows == 2, "two asset rows: " .. #l.asset_rows)
local covered = true
for _, a in ipairs(l.asset_rows) do covered = covered and a.covered end
check(covered, "both home-orbit assets read in coverage")
verify.capture("space_ledger_assets")

-- 4. Stations: the inventory; a row selects the station, and the Selection band's
-- station element manages it (SELECTION.md § The station element).
press(l.tabs[3].x, l.tabs[3].y)
l = led()
check(l.view == 2, "Stations view")
check(#l.station_rows == 1, "one station row: " .. #l.station_rows)
check(l.element == 0, "no station element before a row is pressed")
if #l.station_rows == 0 then
    print("space_ledger: " .. (fails + 1) .. " FAIL")
    return
end
local station_id = l.station_rows[1].id
press(l.station_rows[1].x, l.station_rows[1].y)
l = led()
check(l.element == station_id, "the row selects the station: the element shows " .. l.element)
check(not l.incognito, "your own station opens with its levers")
check(l.columns[1].top >= 0 and l.columns[2].top >= 0 and l.columns[3].top >= 0, "the element draws three columns")
check(l.grid_w == 5 and l.grid_h == 3, "the grid is 5x3 (" .. l.grid_w .. "x" .. l.grid_h .. ")")
check(#l.slots == 15 and l.slots[8].core, "fifteen slots, the core at the centre (slot 7)")
local edges = 0
for _, s in ipairs(l.slots) do if s.edge then edges = edges + 1 end end
check(edges == 12, "twelve edge slots marked on a 5x3 grid: " .. edges)
local in_left = true
for _, s in ipairs(l.slots) do
    in_left = in_left and s.y >= l.columns[1].top and s.y <= l.columns[1].bottom
end
check(in_left, "the whole grid fits the left column")
check(#l.module_presses > 0 and not l.module_presses[1].enabled,
    "the module list shows, greyed until an empty slot is picked: " .. tostring(l.module_presses[1] and l.module_presses[1].reason))

verify.econ_step(1) -- the core arrives
verify.frames(3)
l = led()
local b0 = l.budget
check(b0.drawn and b0.power_supply > 0, "the core supplies power: " .. b0.power_supply)
print(string.format("space_ledger: budget before fit power %.1f/%.1f room %d LS %d crew %d/%d",
    b0.power_supply, b0.power_draw, b0.crew_room, b0.life_support, b0.crew_aboard, b0.crew_needed))
verify.capture("space_ledger_designer")

-- Press slot 1 (top row), pick Power.
local slot = l.slots[2]
check(slot ~= nil, "slot 1 drawn")
if slot == nil then
    print("space_ledger: " .. fails .. " FAIL")
    return
end
press(slot.x, slot.y)
check(led().slot == 1, "slot 1 picked")
l = led()
local power = module_press(2)(l)
local on_screen = power ~= nil and power.y > l.columns[3].top and power.y < l.columns[3].bottom
check(power ~= nil and power.enabled and on_screen,
    "the module list offers Power, on screen: " .. tostring(power and power.reason))
check(#l.module_presses > 1, "the list holds the researched modules: " .. #l.module_presses)
verify.capture("space_ledger_module_list")
if power then press(power.x, power.y) end
l = led()
check(l.message == "Fit module: done.", "Fit module: " .. l.message)
check(l.slots[2].kind == 2, "the grid read changed: slot 1 holds Power (kind " .. l.slots[2].kind .. ")")
-- The module is on its way: its slot counts the months until it works (Ben, 2026-12-06).
verify.frames(2)
verify.capture("space_ledger_module_in_transit")
verify.econ_step(1) -- the module arrives
verify.frames(3)
l = led()
print(string.format("space_ledger: budget after fit power %.1f/%.1f, slot 1 '%s'",
    l.budget.power_supply, l.budget.power_draw, l.slots[2].state))
check(l.budget.power_supply > b0.power_supply, string.format("the power budget carries the module: %.1f -> %.1f",
    b0.power_supply, l.budget.power_supply))
check(l.slots[2].state == "working", "the Power module is working: " .. l.slots[2].state)
check(l.remove.x >= 0 and l.move.x >= 0, "the filled slot offers Remove and Move")

-- 5. Save the layout as a template (the template row, top left).
verify.capture("space_ledger_designer_fitted")
verify.space_template_name("Starter")
verify.frames(2)
local save = led().save
check(save.x >= 0 and save.enabled, "Save layout is live with a name")
if save.x >= 0 then press(save.x, save.y) end
l = led()
check(#l.template_presses == 1 and l.template_presses[1].reason == "Starter", "the template is listed")
verify.capture("space_ledger_designer_foot")

-- Un-pick: pressing the picked slot again.
l = led()
press(l.slots[2].x, l.slots[2].y)
check(led().slot == -1, "re-pressing the picked slot un-picks it")

-- 6. Crew.
l = led()
press(l.tabs[4].x, l.tabs[4].y)
l = led()
check(l.view == 3 and l.crew.drawn, "Crew view")
check(l.crew.centres >= 1, "a training centre counted: " .. l.crew.centres)
print(string.format("space_ledger: crew pool %d cap %d centres %d running %d rate %d aboard %d needed %d",
    l.crew.pool, l.crew.cap, l.crew.centres, l.crew.running, l.crew.rate, l.crew.aboard, l.crew.needed))
check(l.crew.aboard >= 1, "the core's crew is aboard")
verify.capture("space_ledger_crew")

-- 7. Toggle rule.
press(l.tabs[4].x, l.tabs[4].y)
check(not led().open, "re-pressing the active tab closes the ledger")
sx, sy = verify.nav_slot(9)
press(sx, sy)
check(led().open, "the rail re-opens it")
press(sx, sy)
check(not led().open, "re-pressing the rail closes it")

-- 8. BL-1807 (pad selector; ledgers/space.md § Choosing the pad): a second working
-- pad, staged on the moon, puts a selector at the Launch view's head. The rows name
-- each pad's body and boost; the chosen pad is what the quote spends and the paths
-- start from, and the press launches from it.
l = led()
check(#l.pad_rows == 0, "one working pad draws no selector (" .. #l.pad_rows .. " rows)")
verify.goto_surface("moon")
local pad2 = verify.stage_building(2, 2, "launchpad")
verify.goto_surface("home")
verify.bank_pads()
check(pad2 ~= 0, "a second pad staged on the moon")
sx, sy = verify.nav_slot(9)
press(sx, sy)
l = led()
if l.view ~= 0 then press(l.tabs[1].x, l.tabs[1].y) end
l = led()
check(l.view == 0, "back on Launch")
check(#l.pad_rows == 2, "two working pads draw the selector: " .. #l.pad_rows .. " rows")
if #l.pad_rows == 2 then
    local home_row, moon_row = l.pad_rows[1], l.pad_rows[2]
    print(string.format("space_ledger: pads %s %.0f/%.0f%s, %s %.0f/%.0f%s", home_row.name, home_row.held,
        home_row.cap, home_row.chosen and " (chosen)" or "", moon_row.name, moon_row.held, moon_row.cap,
        moon_row.chosen and " (chosen)" or ""))
    check(home_row.body == fx.home_body and home_row.chosen, "the home pad heads the list and is the default")
    check(l.pad_body == fx.home_body, "the view quotes from the home pad")
    verify.capture("space_ledger_pad_selector")
    -- Choose the moon pad: the origin switches, and re-pressing it does nothing.
    press(moon_row.x, moon_row.y)
    l = led()
    check(l.pad_body == moon_row.body and l.pad_rows[2].chosen, "the moon pad is chosen: the view quotes from it")
    press(l.pad_rows[2].x, l.pad_rows[2].y)
    check(led().pad_body == moon_row.body, "re-pressing the chosen pad keeps it (a selector)")
    -- A rover from the moon pad: the moon's own surface is no destination, the home surface is.
    l = led()
    press(l.class_presses[4].x, l.class_presses[4].y)
    local moon_surface, home_surface = false, false
    for _, n in ipairs(led().node_rows) do
        if n.kind == 0 and n.body == moon_row.body then moon_surface = true end
        if n.kind == 0 and n.body == fx.home_body then home_surface = true end
    end
    check(not moon_surface, "from the moon pad the moon's surface is not a destination")
    check(home_surface, "from the moon pad the home surface is a destination")
    -- A Survey satellite to the moon's low orbit, launched from the moon pad (it maps
    -- the moon for § 9 below).
    l = led()
    press(l.class_presses[1].x, l.class_presses[1].y)
    l = led()
    press(l.role_presses[4].x, l.role_presses[4].y)
    local target = nil
    for _, n in ipairs(led().node_rows) do
        if n.kind == 1 and n.body == moon_row.body then target = n end
    end
    check(target ~= nil, "the moon's low orbit is a destination row")
    if target then press(target.x, target.y) end
    l = led()
    check(l.launch.enabled, "the moon-pad quote is clear: " .. tostring(l.launch.reason))
    local before_home, before_moon = l.pad_rows[1].held, l.pad_rows[2].held
    verify.capture("space_ledger_pad_moon_quote")
    press(l.launch.x, l.launch.y)
    l = led()
    check(l.message == "Launch: done.", "Launch from the moon pad: " .. l.message)
    check(l.pad_rows[2].held < before_moon, string.format("the moon pad's boost was spent: %.0f -> %.0f",
        before_moon, l.pad_rows[2].held))
    check(l.pad_rows[1].held == before_home, string.format("the home pad's boost is untouched: %.0f -> %.0f",
        before_home, l.pad_rows[1].held))
    -- Back to the home pad for whatever follows.
    press(l.pad_rows[1].x, l.pad_rows[1].y)
    check(led().pad_body == fx.home_body, "the home pad chosen again")

    -- 9. BL-1815 (prospecting tab actions; ledgers/space.md § Prospecting: how, and
    -- who): the Survey satellite maps the moon; nothing of the nation's is on its
    -- surface, so the moon's Prospecting row says nothing prospects there and what to
    -- send, and where it comes from.
    verify.econ_step(1)
    verify.frames(3)
    l = led()
    press(l.tabs[5].x, l.tabs[5].y)
    l = led()
    check(l.view == 4, "Prospecting view")
    -- BL-1836 (prospecting body map): a body combo heads the view; choose the moon
    -- through it (open the combo, press the moon's item) and the map follows.
    check(l.prospect_combo_x >= 0, "the Prospecting view draws its body combo")
    print(string.format("space_ledger: prospect combo offers %d bodies, chosen %s; map drawn=%s %d/%d provinces",
        l.prospect_body_count, l.prospect_chosen, tostring(l.prospect_map_drawn),
        l.prospect_map_prospected, l.prospect_map_provinces))
    -- Always through the combo, even with the moon already chosen: pressing the
    -- chosen body keeps it chosen (a selector, exempt from the toggle rule).
    if l.prospect_combo_x >= 0 then
        press(l.prospect_combo_x, l.prospect_combo_y)
        l = led()
        local item = nil
        for _, r in ipairs(l.prospect_rows) do
            if r.body == moon_row.name and r.x >= 0 then item = r end
        end
        check(item ~= nil, "the open combo offers the moon as an item")
        if item then press(item.x, item.y) end
        l = led()
    end
    check(l.prospect_chosen == moon_row.name, "the combo has the moon chosen: " .. tostring(l.prospect_chosen))
    check(l.prospect_map_drawn, "the chosen body's map is drawn")
    local mrow = nil
    for _, r in ipairs(l.prospect_rows) do
        print(string.format("space_ledger: prospecting %s - regions %d/%d, provinces %d/%d, rovers %d, landers %d, rate %d | %s | %s | %s",
            r.body, r.mapped, r.regions, r.prospected, r.provinces, r.rovers, r.landers, r.rate,
            r.state_text, r.action_text, r.wait_text))
        if r.body == moon_row.name then mrow = r end
    end
    check(mrow ~= nil, "the mapped moon is offered in the Prospecting combo")
    if mrow then
        check(l.prospect_map_prospected == mrow.prospected and l.prospect_map_provinces == mrow.provinces,
            string.format("the map draws the moon's provinces: %d/%d against %d/%d",
                l.prospect_map_prospected, l.prospect_map_provinces, mrow.prospected, mrow.provinces))
    end
    if mrow then
        check(mrow.rovers == 0 and mrow.landers == 0 and mrow.state_text == "Nothing prospects here.",
            "no prospector on the moon: " .. mrow.state_text)
        check(mrow.action_text:find("rover") ~= nil and mrow.action_text:find("Lander") ~= nil
              and mrow.action_text:find("Launch") ~= nil and mrow.action_text:find("Launchpad") ~= nil,
            "the row says what to send and where it comes from: " .. mrow.action_text)
    end
    verify.capture("space_ledger_prospecting_none")

    -- Ben, 2026-12-05 (round six, click 4): the combo offers every body that can be
    -- prospected, mapped or not - not only the mapped moon - and picking a second body
    -- switches the map to it.
    check(l.prospect_body_count > 1,
        "the combo offers more than the mapped moon: " .. tostring(l.prospect_body_count) .. " bodies")
    if l.prospect_body_count > 1 and l.prospect_combo_x >= 0 then
        press(l.prospect_combo_x, l.prospect_combo_y)
        l = led()
        local other = nil
        for _, r in ipairs(l.prospect_rows) do
            if other == nil and r.body ~= moon_row.name and r.x >= 0 then other = r end
        end
        check(other ~= nil, "the open combo offers a body other than the moon")
        if other then
            press(other.x, other.y)
            l = led()
            check(l.prospect_chosen == other.body,
                "picking a second body chooses it: " .. tostring(l.prospect_chosen))
            check(l.prospect_map_drawn, "the second body's map is drawn")
            print(string.format("space_ledger: second body %s, map %d/%d provinces",
                other.body, l.prospect_map_prospected, l.prospect_map_provinces))
            verify.capture("space_ledger_prospecting_second_body")
        end
    end
end

-- BL-1810 (station 3D render): with the ledger closed, the selected station stands in the
-- locator tile as a small turning model (SELECTION.md § The station element).
verify.show_panel("space", false)
verify.select_station(station_id)
verify.mouse(-1, -1)
verify.frames(3)
local sm = verify.station_model()
print(string.format("space_ledger: station model station=%d blocks=%d faces=%d turn=%.2f",
    sm.station, sm.blocks, sm.faces, sm.turn))
check(sm.station == station_id, "the locator draws the selected station's model")
check(sm.blocks >= 2 and sm.faces >= sm.blocks * 2, "the model stands the core and its fitted modules as blocks")
-- BL-1826 (station module models): the own station's fitted Power module draws as its
-- kind's own model, and every fittable kind has a model of its own.
print(string.format("space_ledger: station model draws %d module kinds as their own models", sm.kinds))
check(sm.kinds >= 1, "the fitted module draws as its kind's own model")
local mods = verify.station_module_models()
local distinct = #mods == 13
for i = 1, #mods do
    for j = i + 1, #mods do
        if math.abs(mods[i].signature - mods[j].signature) < 1e-3 then distinct = false end
    end
end
check(distinct, "each of the thirteen module kinds has a model of its own")
verify.capture("space_ledger_station_model")
verify.frames(30)
local sm2 = verify.station_model()
check(math.abs(sm2.turn - sm.turn) > 1e-4, "the model turns from frame to frame")

print("space_ledger: " .. (fails == 0 and "ALL PASS" or (fails .. " FAIL")))
