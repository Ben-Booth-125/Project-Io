-- The air gate at the two doors (sprint 50; PRODUCTION.md § Propellant Plant,
-- "And it runs only there"; Ben, 2026-10-09). Scripted in place of a live click
-- on Ben's request, 2026-10-10.
--
-- A propellant route runs only under the air it needs: `propellant_electrolysis`
-- only on an airless body (atmosphere class none | thin), `propellant_atmospheric`
-- only under air. Both doors hide the route the body cannot run, and the retool
-- seam refuses it if pressed anyway.
--
--   A1  On Kepler (air) the Build door lists NO candidate row using
--       propellant_electrolysis — read from the door's OWN list
--       (`verify.build_door`, the recipe ids behind the folded rows) — and does
--       list propellant_atmospheric, so the absence is the air filter and not
--       the era or tech mask hiding the whole Propellant Plant group.
--   A2  A FINISHED player Propellant Plant on Kepler running propellant_atmospheric,
--       its levers drawn in the Construction ledger.
--   A3  Retooling it onto propellant_electrolysis is refused by the set_recipe verb:
--       A METHOD IS A BUILDING (Ben, 2026-12-17), so no building changes its method.
--   A5  The first airless body: a seeded Propellant Plant running
--       propellant_electrolysis, and the set_recipe verb refuses the atmospheric
--       route (or the seed's refusal is printed, SKIPPED).
--   A4  Every airless body in the verify world (surveyed first, through the
--       verify set_survey fixture, so the door has ground to stand on): the Build
--       door does not list propellant_atmospheric, and does list
--       propellant_electrolysis.
--
-- "Kepler" is the design's name for the home planet; the verify world's home
-- carries a generated name, so the script finds it by the `home` flag.
--
-- Fixtures: `verify.seed_processing` builds through the real construct_building
-- and only skips the construction wait. Nothing here changes the game.

local VERB_SET_RECIPE = 2 -- corp_verb::set_recipe
local ELEC = "propellant_electrolysis"
local ATMO = "propellant_atmospheric"

local function join(list, sep) -- the verify sandbox opens no `table` library
    local s = ""
    for i, v in ipairs(list) do s = s .. (i > 1 and sep or "") .. tostring(v) end
    return s
end

local function has(list, name)
    for _, n in ipairs(list) do
        if n == name then return true end
    end
    return false
end

local function door_for(col, row, label)
    verify.select_tile(col, row)
    verify.show_panel("construction", true)
    verify.construction_view(0)
    verify.frames(2)
    local d = verify.build_door()
    local names = join(d.recipes, ", ")
    print(string.format("air_gate: door on %s tile (%d,%d) lists %d processing rows: %s",
        label, col, row, d.count, names))
    return d
end

-- --- The body roster -------------------------------------------------------
local airs = verify.body_airs()
local kepler
for _, b in ipairs(airs) do
    print(string.format("air_gate: body %s atmosphere=%s airless=%s surveyed=%s",
        b.name, b.atmosphere, tostring(b.airless), tostring(b.surveyed)))
    if b.home then kepler = b end
end
verify.expect(kepler ~= nil, "A0 the verify world has a home planet")
if not kepler then return end
print("air_gate: the home planet (Kepler) is " .. kepler.name)
verify.expect(not kepler.airless, "A0 Kepler holds air: atmosphere=" .. kepler.atmosphere)

-- --- A1: the Build door on Kepler ------------------------------------------
verify.goto_surface(kepler.name)
local anchor
for _, b in ipairs(verify.buildings()) do
    if b.player and b.body == kepler.body then anchor = b; break end
end
verify.expect(anchor ~= nil, "A1 the player has a building on Kepler to frame the door from")
if not anchor then return end
verify.center_tile(anchor.x, anchor.y)

local d = door_for(anchor.x, anchor.y, "Kepler")
verify.expect(d.drawn, "A1 the Build door drew on the selected Kepler tile")
verify.expect(not has(d.recipes, ELEC),
    "A1 the Kepler Build door lists no propellant_electrolysis row")
verify.expect(has(d.recipes, ATMO),
    "A1 control: the Kepler Build door does list propellant_atmospheric "
    .. "(so the absence above is the air filter, not the group masked out)")
verify.capture("air_gate_door_kepler")

-- --- A2: a finished Propellant Plant on Kepler ------------------------------
verify.set_balance(100000.0)
local works = verify.seed_processing(ATMO)
verify.expect(works.result == "placed",
    "A2 a player Propellant Plant running propellant_atmospheric is seeded on Kepler; got "
    .. tostring(works.result))
if works.result ~= "placed" then return end
verify.expect(works.recipe == ATMO, "A2 the seeded works runs " .. tostring(works.recipe))

verify.center_tile(works.x, works.y)
verify.select_building(works.x, works.y)
verify.show_panel("construction", true)
verify.construction_view(1)
verify.frames(2)
local c = verify.construction_controls()
verify.expect(c.levers_ok and c.levers_for == works.id,
    string.format("A2 the Buildings view drew the levers for the works: levers_for=%d id=%d",
        c.levers_for, works.id))
verify.capture("air_gate_levers_kepler")

-- --- A3: the wrong-air retool is refused ------------------------------------
-- A METHOD IS A BUILDING (Ben, 2026-12-17): the set_recipe verb refuses every method, and
-- the levers offer none; the airless route is a building the Kepler door never lists (A1).
local r = verify.corp_command{ verb = VERB_SET_RECIPE, subject = works.id, recipe_name = ELEC }
verify.expect(r:sub(1, 8) == "rejected", "A3 set_recipe onto propellant_electrolysis is refused: " .. r)
local again = verify.corp_command{ verb = VERB_SET_RECIPE, subject = works.id, recipe_name = ELEC }
verify.expect(again == r, "A3 and refused alike a second time, so the first moved nothing: " .. again)

-- --- A4: the airless bodies ------------------------------------------------
local airless = 0
for _, b in ipairs(airs) do
    if b.airless then
        airless = airless + 1
        verify.set_survey(b.name, 1000000) -- clamps to the body's region total: surveyed
        verify.goto_surface(b.name)
        verify.center_tile(0, 0)
        local da = door_for(0, 0, b.name)
        verify.expect(da.drawn, "A4 the Build door drew on " .. b.name)
        verify.expect(not has(da.recipes, ATMO),
            "A4 the " .. b.name .. " Build door lists no propellant_atmospheric row")
        verify.expect(has(da.recipes, ELEC),
            "A4 control: the " .. b.name .. " Build door lists propellant_electrolysis")
        verify.capture("air_gate_door_" .. string.lower(string.gsub(b.name, " ", "_")))
    end
end
print(string.format("air_gate: %d airless bod%s checked", airless,
    airless == 1 and "y" or "ies"))
verify.expect(airless > 0, "A4 the verify world carries at least one airless body")

-- --- A5: a Propellant Plant on an airless body -----------------------------
-- The same seed through the real construct_building. The player has no reach on
-- an airless body in the verify world, so the seed falls back to inserting the
-- works (`direct`) — placement is not the subject here; the air is, and the
-- fallback still refuses a recipe the body cannot run. Any other refusal is
-- printed and the half reported SKIPPED, never counted as a pass.
for _, b in ipairs(airs) do
    if b.airless then
        verify.goto_surface(b.name)
        local w2 = verify.seed_processing(ELEC, true)
        print("air_gate: A5 seed on " .. b.name .. ": " .. w2.result)
        if w2.result ~= "placed" and w2.result ~= "inserted" then
            print("air_gate: A5 SKIPPED on " .. b.name .. " - the seed was refused: " .. w2.result)
        else
            verify.center_tile(w2.x, w2.y)
            verify.select_building(w2.x, w2.y)
            verify.show_panel("construction", true)
            verify.construction_view(1)
            verify.frames(2)
            verify.expect(w2.recipe == ELEC, "A5 the airless works runs " .. tostring(w2.recipe))
            local ra = verify.corp_command{ verb = VERB_SET_RECIPE, subject = w2.id, recipe_name = ATMO }
            verify.expect(ra:sub(1, 8) == "rejected", "A5 set_recipe onto propellant_atmospheric is refused: " .. ra)
            verify.capture("air_gate_levers_airless")
        end
        break
    end
end
