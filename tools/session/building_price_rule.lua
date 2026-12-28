-- tools/session/building_price_rule.lua - BL-1751 (building price rule).
--
-- Derives what PRODUCTION.md § What a building costs and earns asks of the authored tables:
-- at base prices and full staffing, a building pays back its cost in SIX YEARS (Ben, 2026-12-24).
--
-- Run from the repo root with any Lua 5.4. It reads scripts/world_gen.lua, economy.lua and
-- recipes.lua as they stand and prints, per good, its authored price, the price the rule gives
-- it, and what its building then nets a month against its cost. It writes nothing: the figures
-- it prints are authored by hand, and re-running it on the authored tables must print every
-- price as it stands.
--
-- Build costs are the given and prices the answer, so a change to a cost moves its good's price:
--   processing   72 months.
--   mines        72 months for iron ore; 60 for the richer goods, 96 for the bulk ones.
--   camps        72 months.
-- A good is priced on its cheapest opening route, and never below the break-even of any other
-- route to it, so no method loses at base prices.
if not world_gen then dofile("scripts/world_gen.lua") dofile("scripts/economy.lua") dofile("scripts/recipes.lua") end
local AUTH = world_gen.kepler_market.base_price
local P = {} for k, v in pairs(AUTH) do P[k] = v end
local B = economy.buildings
local ex, pf = B.extraction_site, B.processing_facility
local mm = economy.operating_cost.maintenance_mult
local rate = economy.operating_cost.running_cost_rate
local MONTHS = 72

local function val(t) local s = 0 for r, q in pairs(t or {}) do s = s + q * (P[r] or 0) end return s end
local function credits(b, key) return (b.credit_overrides and b.credit_overrides[key]) or b.build_cost end
local function opex(b, key) return b.maintenance * mm + b.base_wage + rate * credits(b, key) end

-- Extraction. Its price is the leaf of every chain, so it goes first. The whole bill is the
-- credits plus the materials, which are themselves priced here: a few passes settle the loop.
local payback = {
  iron_ore = 72, petroleum = 60, agricultural_produce = 60, copper_ore = 60, rare_earth_ore = 60,
  iron_nickel_ore = 60, coal = 96, silica = 96, water = 96, regolith = 96,
  stone = 72, timber = 72, sand = 72, clay = 72, peat = 72, hides = 72, fibre = 72,
}
-- platinum_group_metals is not here: the belt's trade good is priced above the rule to pay its haul.
local raws = {} for r in pairs(payback) do raws[#raws + 1] = r end table.sort(raws)

local by_good = {}
local function primary(rc)
  local best, bq
  for r, q in pairs(rc.outputs) do if not bq or q > bq or (q == bq and r < best) then best, bq = r, q end end
  return best
end
for _, rc in ipairs(recipes) do
  if rc.era ~= "ancient" and not rc.retired and not rc.extraction then
    local g = primary(rc)
    if not payback[g] then by_good[g] = by_good[g] or {} table.insert(by_good[g], rc) end
  end
end
local goods = {} for g in pairs(by_good) do goods[#goods + 1] = g end table.sort(goods)

-- A method research opens off another (an upgrade or a variant) that draws inputs is never the
-- anchor (Ben, 2026-12-12: "higher profit from these later tech unlocks"), nor is an airless route.
local function rank(rc, g)
  local late = rc.research_opened and (rc.upgrade_of or rc.variant_of) and next(rc.inputs or {}) ~= nil
  return (rc.air == "airless" and 2 or 0) + (late and 1 or 0)
end
local anchor = {}
local function price_for(rc, g, net)
  local q = rc.outputs[g]
  return ((net + opex(pf, rc.name)) / pf.base_rate + val(rc.inputs) - (val(rc.outputs) - q * P[g])) / q
end
local function cost(b, key, mats) return credits(b, key) + val(mats) end
local done
local function price(g)
  if done[g] or not by_good[g] then return end
  done[g] = true
  for _, rc in ipairs(by_good[g]) do for r in pairs(rc.inputs or {}) do price(r) end end
  local best
  for _, rc in ipairs(by_good[g]) do
    local k = { rank(rc, g), val(rc.inputs) / rc.outputs[g], rc.name }
    if not best or k[1] < best[1] or (k[1] == best[1] and (k[2] < best[2] - 1e-9
       or (math.abs(k[2] - best[2]) <= 1e-9 and k[3] < best[3]))) then best = k anchor[g] = rc end
  end
  local a = anchor[g]
  local p = price_for(a, g, cost(pf, a.name, pf.resource_costs) / MONTHS)
  for _, rc in ipairs(by_good[g]) do if rc ~= a then p = math.max(p, price_for(rc, g, 0)) end end
  P[g] = p
end
for _ = 1, 40 do
  for _, r in ipairs(raws) do
    local mats = (ex.material_overrides and ex.material_overrides[r]) or ex.resource_costs
    P[r] = (cost(ex, r, mats) / payback[r] + opex(ex, r)) / ex.base_rate
  end
  done = {}
  for _, g in ipairs(goods) do price(g) end
end

print("good\tauthored\trule\tnet_a_month\tcost\tpayback_years")
local function row(g, n, c) print(string.format("%s\t%.4f\t%.4f\t%.2f\t%.0f\t%.1f", g, AUTH[g] or 0, P[g], n, c, c / n / 12)) end
for _, r in ipairs(raws) do
  local mats = (ex.material_overrides and ex.material_overrides[r]) or ex.resource_costs
  row(r, ex.base_rate * P[r] - opex(ex, r), cost(ex, r, mats))
end
for _, g in ipairs(goods) do
  local a = anchor[g]
  row(g, pf.base_rate * (val(a.outputs) - val(a.inputs)) - opex(pf, a.name), cost(pf, a.name, pf.resource_costs))
  for _, rc in ipairs(by_good[g]) do if rc ~= a then
    print(string.format("  route %s\tnet %.2f", rc.name, pf.base_rate * (val(rc.outputs) - val(rc.inputs)) - opex(pf, rc.name))) end end
end
