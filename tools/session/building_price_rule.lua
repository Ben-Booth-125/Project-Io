-- tools/session/building_price_rule.lua - BL-1751 (building price rule).
--
-- Derives what PRODUCTION.md § What a building costs and earns asks of the authored tables:
-- a building earns twice its cost over its window, at base prices and full staffing.
--
--   lua tools/session/building_price_rule.lua [heavy_batch_mult]
--
-- Run from the repo root with any Lua 5.4. It reads scripts/world_gen.lua, economy.lua and
-- recipes.lua as they stand and prints, per product building, the anchor route's net a month,
-- the price its good needs, the cost the rule gives the building and its window. It writes
-- nothing: the figures it prints are authored by hand, and re-running it on the authored
-- tables must print every cut as 0% and every cost as authored.
--
-- The rule, per family (Ben, 2026-11-25):
--   basic    400-600,     5 years: never cut; under the band, priced at the rule cost.
--   advanced 800-1,200,   5 years: over the band's top, the good's price is cut to fit it.
--   heavy    1,500-2,500, 6 years: the same, on a batch `heavy_batch_mult` x a processor's
--                                  (the recipes author it; pass 1 once they do).
-- A second route that would lose at a cut price sets the price at its own break-even.
-- Camps are priced at their rule cost on a 4-year window, at most 150; mines cost 200.
dofile("scripts/world_gen.lua") dofile("scripts/economy.lua") dofile("scripts/recipes.lua")
local P = {} for k, v in pairs(world_gen.kepler_market.base_price) do P[k] = v end
local HEAVY = tonumber(arg and arg[1]) or 1.0
local B = economy.buildings
local mm = economy.operating_cost.maintenance_mult
local pf = B.processing_facility
local popex = pf.maintenance * mm + pf.base_wage

local family = {
  steel = "basic", refined_fuel = "basic", food_rations = "basic", refined_copper = "basic",
  silicon = "basic", clean_water = "basic", power = "basic", hydroponics = "basic",
  machinery = "adv", alloys = "adv", computers = "adv", consumer_goods = "adv",
  medical_supplies = "adv", ree_alloy = "adv", propellant = "adv",
  ordnance = "heavy", small_arms = "heavy", armoured_vehicles = "heavy", artillery_pieces = "heavy",
  guided_weapons = "heavy", drones = "heavy", airframes = "heavy", ship_hulls = "heavy",
  spacecraft_components = "heavy", rockets = "heavy", -- rockets: BL-1922 (Ben, 2026-12-15)
  batteries = "adv", solar_panels = "adv", -- BL-1891 (Ben, 2026-12-12): the era goods
  intelligence = "adv", -- BL-1892: the Data Centre, priced as the Computer Works it draws on
  -- BL-1893: the late Early Space chain; the Helium-3 Plant sieves bulk like a refinery
  helium_3 = "basic", superconductors = "adv", nanomaterials = "adv",
  quantum_processors = "adv", fusion_cells = "adv", antimatter = "adv",
  engines = "adv", automobiles = "adv", -- BL-1867 (Ben, 2026-12-11)
}
local band = { basic = { 400, 600, 60 }, adv = { 800, 1200, 60 }, heavy = { 1500, 2500, 72 } }

local function val(t) local s = 0 for r, q in pairs(t or {}) do s = s + q * (P[r] or 0) end return s end
local function primary(rc) local best, bq for r, q in pairs(rc.outputs) do if not bq or q > bq then best, bq = r, q end end return best end
local function key(rc) local g = primary(rc) if rc.name == "hydroponics_bay" then g = "hydroponics" end return g end

local by_good = {}
for _, rc in ipairs(recipes) do
  if rc.era ~= "ancient" and not rc.retired and not rc.extraction then
    local g = key(rc)
    by_good[g] = by_good[g] or {}
    table.insert(by_good[g], rc)
  end
end
local order, seen = {}, {}
local function visit(g)
  if seen[g] then return end
  seen[g] = true
  for _, rc in ipairs(by_good[g] or {}) do for r in pairs(rc.inputs or {}) do if by_good[r] then visit(r) end end end
  table.insert(order, g)
end
local gs = {} for g in pairs(by_good) do gs[#gs + 1] = g end table.sort(gs)
for _, g in ipairs(gs) do visit(g) end

local function batches(g) return pf.base_rate * ((family[g] == "heavy") and HEAVY or 1) end
local function net(rc, g) return batches(g) * (val(rc.outputs) - val(rc.inputs)) - popex end
local function price_for(rc, g, pg, target_net)
  local q = rc.outputs[pg]
  local other = val(rc.outputs) - q * P[pg]
  return ((target_net + popex) / batches(g) + val(rc.inputs) - other) / q
end

print(string.format("heavy batch x%.1f, processor opex %.3f a month", HEAVY, popex))
print("good\tfamily\tanchor\tprice\tnew_price\tcut%\tnet_m\tcost\twindow_y")
for _, g in ipairs(order) do
  local fam = family[g]
  if fam then
    local lo, hi, win = table.unpack(band[fam])
    local rcs = by_good[g]
    -- the anchor route: the cheapest a HOME body can run (an airless-only route is always an
    -- alternate, PRODUCTION.md § The recipe margin anchor)
    -- A method research opens off another (an upgrade or a variant) that draws inputs is an
    -- alternate too (Ben, 2026-12-12, the era goods: "higher profit from these later tech
    -- unlocks"): the opening route prices the good, and the later method earns the better
    -- margin on it. The input-free Wind Turbine still prices power.
    table.sort(rcs, function(a, b)
      local ha, hb = a.air ~= "airless", b.air ~= "airless"
      if ha ~= hb then return ha end
      local function later(r) return r.research_opened and (r.upgrade_of or r.variant_of) and next(r.inputs or {}) ~= nil end
      local la, lb = not later(a), not later(b)
      if la ~= lb then return la end
      return val(a.inputs) / a.outputs[primary(a)] < val(b.inputs) / b.outputs[primary(b)]
    end)
    local rc, pg = rcs[1], primary(rcs[1])
    local old = P[pg]
    local cost = net(rc, g) * win / 2
    if cost > hi and fam ~= "basic" then
      P[pg] = price_for(rc, g, pg, 2 * hi / win)
      for i = 2, #rcs do -- no other route may lose at the cut price
        local a = rcs[i]
        if net(a, g) < 0 then P[pg] = math.max(P[pg], price_for(a, g, pg, 0)) end
      end
      cost = math.min(hi, net(rc, g) * win / 2)
      if net(rc, g) * win / 2 > hi then cost = hi end
    end
    local n = net(rc, g)
    print(string.format("%s\t%s\t%s\t%.4f\t%.4f\t%.0f\t%.2f\t%.0f\t%.1f", g, fam, rc.name, old, P[pg],
      100 * (1 - P[pg] / old), n, cost, cost > 0 and cost / n * 2 / 12 or 0))
    for i = 2, #rcs do
      local a = rcs[i]
      print(string.format("  route %s\tnet %.2f", a.name, net(a, g)))
    end
  end
end

local ex = B.extraction_site
local exopex = ex.maintenance * mm + ex.base_wage
print("\nextraction\tnet_m\tcost\twindow_y")
local raws = { "iron_ore", "coal", "petroleum", "water", "agricultural_produce", "silica", "copper_ore",
  "rare_earth_ore", "iron_nickel_ore", "platinum_group_metals", "regolith",
  "stone", "timber", "sand", "clay", "peat", "hides", "fibre" }
for _, r in ipairs(raws) do
  local n = ex.base_rate * P[r] - exopex
  local camp = ex.material_overrides and ex.material_overrides[r]
  local c = camp and math.min(150, n * 24) or 200
  print(string.format("%s\t%.3f\t%.0f\t%.1f", r, n, c, 2 * c / n / 12))
end
