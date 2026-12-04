-- The space playtest save (Ben, 2026-12-02): a mock campaign around the year 2000 with
-- the player nation already in space, written to space_playtest.iosave for a live
-- click-through (load it with --load and play on). The click list is
-- docs/development/drafts/SPACE_PLAYTEST.md.
--
-- Seed 0, epoch 2000, folded to the nation-owned ground (the war_saturated pattern).
-- Staged straight into the stores by the existing space fixtures, nothing simulated:
--
--   space_ledger_fixture  every Digitisation node (the space side of each pick-one pair),
--                         40 astronauts, a 5M treasury floor, a launch pad and astronaut
--                         training centre on the capital, a deep shelf of spacecraft
--                         components and propellant at the home market.
--   hold_early_space(3)   Early Space rings 1-3 held; the ring-4 majors (Landers, Orbital
--                         Tugs, Cruisers, Ice Extraction, Electrolysis Plants, Orbital
--                         Defence Battery) left to research live.
--   near_space_fixture    two satellites in home low orbit, a station core with a research
--                         module in high orbit, a rival navigation satellite, and a survey
--                         satellite in transit to the moon's L4.
--   space_fleet_fixture   a Frigate design, two Frigates idle in home low orbit, one in
--                         transit to the moon, a rival Frigate in high orbit, debris there.
--   base_prospect_fixture the moon mapped; a passenger lander (with colonists) and a cargo
--                         lander (with a base kit) landed on it; a passenger lander idle in
--                         home low orbit.
--
-- BL-1791 (space playtest economy) then makes it a programme that runs: space_economy_fixture
-- banks the pads, crews to the astronaut cap, fits the station a Dock, a Fuel depot, Power,
-- Habitation and Life support through the real fit verb, refits every hull to its best
-- researched drive and tanks (Frigates at half tank), stands the space industry on admitted
-- ground by the capital and stocks its shelf. The world then runs a year through the day loop
-- (opening 1999, saved on 2000 Jan 1st), so prices, the pad intake and the module launches are
-- live, and the pads are re-banked before the save.
--
-- A mock, not a history: the year names the calendar only, and nothing here ran forty years.

local SEED, EPOCH, ES_RING, RUN_DAYS = 0, 1999, 3, 365 -- 1999 + 365 days opens on 2000 Jan 1st

verify.new_world(SEED, EPOCH)
verify.fold_world()
verify.goto_surface("home")
verify.set_overlay("none")

local led = verify.space_ledger_fixture()
print(string.format("space_playtest: ledger fixture ok %s, staged %d, pad %s, astronauts %d",
                    tostring(led.ok), led.staged or 0, tostring(led.pad), led.astronauts or 0))
assert(led.ok, "space_ledger_fixture refused (no pad or no home shelf)")

local es = verify.hold_early_space(ES_RING)
print(string.format("space_playtest: Early Space nodes held %d (rings <= %d)", es, ES_RING))

local ns = verify.near_space_fixture()
print(string.format("space_playtest: near space - satellites %d, stations %d",
                    ns.satellites or 0, ns.stations or 0))

local fl = verify.space_fleet_fixture()
print(string.format("space_playtest: fleets - units %d (%d in transit), debris %s",
                    fl.units or 0, fl.in_transit or 0, tostring(fl.debris)))

local bp = verify.base_prospect_fixture()
print(string.format("space_playtest: moon base kit staged %s on %s", tostring(bp.staged), tostring(bp.body)))

assert((ns.satellites or 0) > 0 and (fl.units or 0) > 0 and bp.staged,
       "a space fixture staged nothing")

local ec = verify.space_economy_fixture()
print(string.format("space_playtest: economy - modules %d, designs %d, units refit %d, plants %d, pads %d, astronauts %d",
                    ec.modules or 0, ec.designs or 0, ec.units or 0, ec.plants or 0, ec.pads or 0, ec.astronauts or 0))
assert(ec.ok, "space_economy_fixture refused")

local ran = verify.day_step(RUN_DAYS)
print(string.format("space_playtest: ran %d days", ran))
print(string.format("space_playtest: pads re-banked %d", verify.bank_pads()))

assert(verify.save("space_playtest.iosave"), "save failed")
assert(verify.load("space_playtest.iosave"), "the save does not load back")
print("space_playtest: saved space_playtest.iosave")

-- The moon as the year left it: how many provinces the Landers prospected (BL-1798).
verify.goto_surface(bp.body)
verify.frames(3)
local pm = verify.prospect_mask()
print(string.format("space_playtest: %s - regions mapped %d/%d, provinces prospected %d/%d",
                    tostring(bp.body), pm.mapped or 0, pm.total or 0, pm.prospected or 0, pm.provinces or 0))
verify.capture("space_playtest_moon")
verify.goto_surface("home")
verify.frames(3)

-- BL-1818 (FRIGATE_ORDNANCE): the save raises a warship. The Military ledger's Recruit tab,
-- Space theatre, read as the year left it: no Frigate row may be refused for want of a
-- good on the shelf (the Frigate's armament is raised with ordnance).
do
    local sx, sy = verify.nav_slot(7) -- the Military ledger's rail slot
    if sx then
        verify.click(sx, sy)
        verify.frames(3)
    end
    local led = verify.military_ledger()
    if led.open and led.tab_recruit_x > 0 then
        if led.view ~= 0 then -- Recruit is the opening view; re-pressing it would close the ledger
            verify.click(led.tab_recruit_x, led.tab_recruit_y)
            verify.frames(2)
            led = verify.military_ledger()
        end
        for _, t in ipairs(led.theatre_tabs) do
            if t.tab == 0 and t.theatre == "space" then
                verify.click(t.x, t.y)
                verify.frames(2)
            end
        end
        led = verify.military_ledger()
        local frigates, short = 0, 0
        for _, r in ipairs(led.space_raises) do
            print(string.format("space_playtest: raise site %d %s hull %d %s %s", r.site,
                r.at_station and "station" or "pad", r.hull, r.enabled and "live" or "off", r.reason))
            if r.hull == 3 then
                frigates = frigates + 1
                if string.find(r.reason, "shelf cannot", 1, true) then short = short + 1 end
            end
        end
        verify.expect(frigates > 0, "the save offers a Frigate raise")
        verify.expect(short == 0, "no Frigate raise is refused for a good the shelf cannot sell (ordnance stocked)")
        verify.capture("space_playtest_recruit")
        if sx then
            verify.click(sx, sy) -- close the ledger again (the toggle)
            verify.frames(2)
        end
    else
        print("space_playtest: the Military ledger did not open; the raise check is skipped")
    end
end

-- BL-1815: the Space ledger's Prospecting view as the year left it - each row's
-- prospectors, rate, and what to send where none prospects.
do
    local px, py = verify.nav_slot(9)
    if px then
        verify.click(px, py); verify.mouse(-1, -1); verify.frames(3)
        local l = verify.space_ledger()
        if l.tabs[5] and l.tabs[5].x >= 0 and l.view ~= 4 then
            verify.click(l.tabs[5].x, l.tabs[5].y); verify.mouse(-1, -1); verify.frames(3)
        end
        l = verify.space_ledger()
        -- BL-1836 (prospecting body map): the combo offers every mapped body; the
        -- chosen one draws its map and says who prospects there. Step through each
        -- body by the combo and check the map follows.
        print(string.format("space_playtest: prospect combo offers %d bodies, chosen %s",
            l.prospect_body_count, tostring(l.prospect_chosen)))
        local names = {}
        for _, r in ipairs(l.prospect_rows) do names[#names + 1] = r.body end
        for i, name in ipairs(names) do
            if l.prospect_chosen ~= name and l.prospect_combo_x >= 0 then
                verify.click(l.prospect_combo_x, l.prospect_combo_y); verify.mouse(-1, -1); verify.frames(3)
                l = verify.space_ledger()
                for _, r in ipairs(l.prospect_rows) do
                    if r.body == name and r.x >= 0 then verify.click(r.x, r.y); verify.mouse(-1, -1); verify.frames(3) end
                end
                l = verify.space_ledger()
            end
            verify.expect(l.prospect_chosen == name, "the combo chooses " .. name)
            for _, r in ipairs(l.prospect_rows) do
                if r.chosen then
                    print(string.format("space_playtest: prospecting %s - provinces %d/%d, map %d/%d, rovers %d, landers %d, rate %d | %s | %s | %s",
                        r.body, r.prospected, r.provinces, l.prospect_map_prospected, l.prospect_map_provinces,
                        r.rovers, r.landers, r.rate, r.state_text, r.action_text, r.wait_text))
                    verify.expect(r.state_text ~= "", "the chosen body says who prospects there, or that none does")
                    verify.expect(l.prospect_map_drawn and l.prospect_map_prospected == r.prospected
                                  and l.prospect_map_provinces == r.provinces,
                        "the map follows the chosen body: " .. name)
                end
            end
            verify.capture("space_playtest_prospecting_" .. i)
        end
        if l.open then verify.click(px, py); verify.mouse(-1, -1); verify.frames(2) end
    end
end

-- Two frames for the record: the home rung and the solar rung.
verify.command("ascend")
verify.frames(3)
verify.capture("space_playtest_circum")
verify.command("ascend")
verify.frames(3)
verify.capture("space_playtest_solar")

-- BL-1828 (SPACE_RAISE_BUILD_TIME) and BL-1829 (SPACE_RECRUIT_TABLE): a Raise from Recruit >
-- Space puts the hull UNDER CONSTRUCTION at the chosen site with its days left; it joins the
-- home low orbit only once its build days have run. Runs after the save, so the save is the
-- year's as before.
do
    verify.goto_surface("home")
    verify.command("ascend")
    verify.frames(3)
    local me = fl.player or 0
    local function own_units()
        local n = 0
        for _, f in ipairs(verify.circum_fleets()) do
            if f.owner == me and not f.in_transit then n = n + 1 * f.count end
        end
        return n
    end
    local before = own_units()
    local sx, sy = verify.nav_slot(7)
    if sx then verify.click(sx, sy); verify.mouse(-1, -1); verify.frames(3) end
    local led = verify.military_ledger()
    if led.open and led.view ~= 0 then
        verify.click(led.tab_recruit_x, led.tab_recruit_y); verify.frames(2)
        led = verify.military_ledger()
    end
    for _, t in ipairs(led.theatre_tabs) do
        if t.tab == 0 and t.theatre == "space" then verify.click(t.x, t.y); verify.frames(2) end
    end
    led = verify.military_ledger()
    local pads = 0
    for _, sr in ipairs(led.space_site_rows) do if not sr.at_station then pads = pads + 1 end end
    print(string.format("space_playtest: Recruit Space - %d sites (%d pads), chosen %d, %d rows",
        #led.space_site_rows, pads, led.space_site, #led.space_raises))
    verify.expect(pads > 0, "the site picker lists the home Launchpad")
    -- The shortest live raise at a pad (a Hauler where one is live).
    local pick = nil
    for _, r in ipairs(led.space_raises) do
        verify.expect(r.design_x == nil, "no Recruit row carries a Design press")
        if r.enabled and not r.at_station and (pick == nil or r.build_days < pick.build_days) then pick = r end
    end
    if pick == nil then
        print("space_playtest: no live pad raise; the build-time leg is skipped")
    else
        verify.click(pick.x, pick.y)
        verify.mouse(-1, -1)
        verify.frames(3)
        led = verify.military_ledger()
        print(string.format("space_playtest: raised hull %d - %s", pick.hull, led.space_message))
        verify.expect(string.find(led.space_message, "under construction", 1, true) ~= nil,
            "the Raise answers that the hull is under construction")
        local row = nil
        for _, b in ipairs(led.space_building) do
            print(string.format("space_playtest: under construction unit %d hull %d at %d - %d of %d days left%s",
                b.unit, b.hull, b.site, b.days_left, b.days_total, b.waiting and " (waiting)" or ""))
            if b.hull == pick.hull and b.site == pick.site then row = b end
        end
        verify.expect(row ~= nil and row.days_left == pick.build_days and row.days_total == pick.build_days,
            "the hull shows under construction at its site with its build days left")
        verify.expect(own_units() == before, "the hull has not joined the orbit yet")
        verify.capture("space_playtest_under_construction")
        if row ~= nil then
            verify.day_step(row.days_left - 1)
            verify.frames(2)
            led = verify.military_ledger()
            local still = nil
            for _, b in ipairs(led.space_building) do if b.unit == row.unit then still = b end end
            verify.expect(still ~= nil and still.days_left == 1, "a day before its build ends it is still under construction")
            verify.day_step(1)
            verify.frames(2)
            led = verify.military_ledger()
            still = nil
            for _, b in ipairs(led.space_building) do if b.unit == row.unit then still = b end end
            verify.expect(still == nil, "on its last build day the hull leaves the construction list")
        end
        if led.open and sx then verify.click(sx, sy); verify.mouse(-1, -1); verify.frames(2) end
        local after = own_units()
        print(string.format("space_playtest: own units in the home rung %d -> %d", before, after))
        verify.expect(after == before + 1, "the built hull joined the home low orbit")
        verify.capture("space_playtest_joined")
    end
end
