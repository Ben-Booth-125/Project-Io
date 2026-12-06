-- Verify fuel on the stat grid (BL-1679; docs/ui/ledgers/military.md § The stat grid;
-- MILITARY.md § Carried supplies).
--
-- A fuelled vehicle - a motorised, mechanised, armour or light armour row its roster
-- gates on energy - carries a fourth stock. Its unit card's Supply band shows Food,
-- Ammunition, Equipment and Fuel (the fourth on a second row), Fuel barred; a unit that
-- carries no tank shows the three only. The Fuel cell's hover names the bought share.
--
-- Staging: the player's own units are read first; if none carries a tank, a fuelled row
-- (Motor Rifles 20, Mechanised Infantry 21, Medium Armour 22, Light Armour 23) is hired
-- at a player base through the real hire verb, as unit_counter.lua hires, and the
-- economy stepped until it stands. The empty-tank refusal is not staged (no verify
-- call writes a unit's fuel): it is the live click.

verify.goto_surface("home")
verify.clear_selection()
verify.set_overlay("none")
verify.mouse(-1, -1)
verify.frames(3)

local fails = 0
local function fail(msg) fails = fails + 1; verify.expect(false, "stat_grid_fuel: " .. msg) end
local function ok(msg)   verify.expect(true, "stat_grid_fuel: " .. msg) end
local function settle(n) verify.mouse(-1, -1); verify.frames(n or 3) end

local function find(cells, stat)
    for _, c in ipairs(cells or {}) do if c.stat == stat then return c end end
    return nil
end

local function supply_of(cells)
    local s = ""
    for _, c in ipairs(cells or {}) do
        if c.band == "Supply" then s = s .. (s == "" and "" or ",") .. c.stat end
    end
    return s
end

-- The player's first unit of a fuelled modern row (roster 20-23: Motor Rifles,
-- Mechanised Infantry, Medium Armour, Light Armour) and its first Rifle Infantry (19,
-- ungated: no tank). The rows are the roster's; the grid's cells are what is asserted.
local function scan()
    local fuelled, dry = nil, nil
    for _, u in ipairs(verify.units()) do
        if u.player and u.col ~= nil and u.count > 0 then
            if u.type >= 20 and u.type <= 23 then fuelled = fuelled or u end
            if u.type == 19 then dry = dry or u end
        end
    end
    return fuelled, dry
end

local fuelled, dry = scan()
print("stat_grid_fuel: opening scan - fuelled " .. tostring(fuelled and fuelled.type)
      .. ", tankless " .. tostring(dry and dry.type))

if fuelled == nil then
    local VERB_HIRE_UNIT = 8 -- corp_verb::hire_unit
    local function base_tile()
        for _, b in ipairs(verify.buildings()) do
            if b.player and b.type == "Military Base" and b.complete then return b.tile end
        end
        return nil
    end
    local tile = base_tile()
    if tile == nil then
        local corp = nil
        for _, b in ipairs(verify.buildings()) do
            if b.player then corp = b.corp; break end
        end
        raise_player_force(corp)
        verify.place_mode("none")
        tile = base_tile()
    end
    assert(tile, "no completed player military base to hire at")
    local LOAN = 500000.0
    verify.set_balance(verify.player_balance() + LOAN)
    verify.grant_recruits("land", 5000)
    local before = {}
    for _, u in ipairs(verify.units()) do before[u.id] = true end
    -- The hire buys its gated goods and its design's kit off the home shelf: stock the
    -- manufactured goods a vehicle row can ask for.
    for _, good in ipairs({ "iron_ore", "steel", "coal", "petroleum", "refined_fuel",
                            "agricultural_produce", "machinery", "food_rations", "ordnance",
                            "alloys", "electronics", "small_arms", "tools", "armoured_vehicles",
                            "artillery_pieces", "guided_weapons", "consumer_goods", "power" }) do
        verify.grant_stock(good, 2000)
    end
    local last = "none"
    for row = 20, 23 do
        last = verify.corp_command{ verb = VERB_HIRE_UNIT, tile = tile, unit_type = row }
        print("stat_grid_fuel: hire row " .. row .. ": " .. tostring(last))
        if last == "applied" then break end
    end
    verify.set_balance(verify.player_balance() - LOAN)
    -- The hire musters; step until the new unit stands on the map, then read it.
    for _ = 1, 24 do
        local new = nil
        for _, u in ipairs(verify.units()) do
            if u.player and not before[u.id] and u.col ~= nil and u.count > 0
               and u.type >= 20 and u.type <= 23 then new = u end
        end
        if new ~= nil then fuelled = new; break end
        verify.econ_step(1)
    end
    print("stat_grid_fuel: hired unit " .. tostring(fuelled and fuelled.id) .. " type " .. tostring(fuelled and fuelled.type))
end

if fuelled == nil then
    fail("no player unit carries a tank, and a fuelled row could not be hired")
else
    verify.center_tile(fuelled.col, fuelled.row, 10.0)
    assert(verify.select_unit(fuelled.id, false), "select_unit refused the fuelled unit")
    settle()
    local g = verify.stat_grids()["unit_card"]
    local sup = supply_of(g)
    if sup == "Food,Ammunition,Equipment,Fuel" then ok("a fuelled unit's Supply band carries Fuel fourth")
    else fail("fuelled Supply band: " .. sup) end
    local f = find(g, "Fuel")
    if f and f.bar then ok("the Fuel cell is barred, reading " .. f.value) else fail("the Fuel cell carries no bar") end
    verify.capture("stat_grid_fuel_unit")
    if f then verify.hover(f.x, f.y, 3) end
    verify.capture("stat_grid_fuel_tooltip")
    settle()
end

if dry ~= nil then
    verify.center_tile(dry.col, dry.row, 10.0)
    verify.clear_selection()
    verify.select_unit(dry.id, false)
    settle()
    local sup = supply_of(verify.stat_grids()["unit_card"])
    if sup == "Food,Ammunition,Equipment" then ok("a unit with no tank shows no Fuel cell")
    else fail("tankless Supply band: " .. sup) end
else
    print("stat_grid_fuel: every player unit carries a tank; the tankless check is not taken")
end

print(string.format("stat_grid_fuel: %d failure(s)", fails))
verify.clear_selection()
