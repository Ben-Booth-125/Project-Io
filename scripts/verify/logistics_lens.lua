-- Visual verification for the Logistics lens (BL-598; named Logistics, Ben 2026-10-24 -
-- it was the Throughput lens). LENSES.md § Logistics lens owns what it shows; BL-1843
-- (LP cost model) made Logistic Points a credit BILL, so the lens shows DEPOT COVER on
-- the roads and the key carries the nation's haul bill (LOGISTICS.md § Logistic Points).
--
-- The claims this check photographs and asserts:
--   T1  NO GROUND TINT, AND THE ROADS CARRY THE COLOUR. The whole grid: the ground is the
--       plain canvas's, and every road of the player's nation is coloured by its summed
--       truck-depot bonus - greener for more, pale ash where no depot covers it. Other
--       nations' roads keep their ordinary colour.
--   T2  every truck depot, railway station and port of the player's nation carries a
--       ring. A CITY IS NOT ONE and must carry no ring.
--   T3  the key is READABLE over an open Selection band (foreground list, BL-376).
--   T4  the tile card's Logistics cells: the road's depot cut and the tile's haul bill.
--   T5  the key's bill: billed after an economy tick, charged never above planned.
--   T6  a second depot staged: the key counts it, and the cover never falls.
--   T7  THE ROAD CENSUS: every road of the nation lands in exactly one ramp class
--       (uncovered, or one of the four stops), and some road is covered.
--   T8  THE OFF-ROAD LEG (BL-1456): a player unit staged off its nation's roads is joined
--       to the nearest road by a dash; one past its reach by a red dash. Counts only.
--
-- Run with: ProjectIo --verify scripts/verify/logistics_lens.lua

verify.goto_surface("home")
verify.set_overlay("logistics")
verify.expect(verify.overlay_name() == "logistics", "the lens arms by its name, logistics")

-- T1 - the whole grid: the network in its cover colours, no tint.
shot("logistics_lens_full")

-- Find the home body. Never hard-coded coordinates — the world moves under a generation
-- change and a fixed pair silently frames empty ground (settlement_labels.lua's trap).
local home_body = nil
for _, b in ipairs(verify.buildings()) do
  if b.player then home_body = b.body break end
end
if not home_body then
  error("logistics_lens: no player building, so the home body cannot be identified")
end

-- A DEPOT ON THE CAPITAL, staged: the --verify world's builder never runs the campaign's
-- logistics seeding (`finish_campaign_world`), so the home body may carry no depot, and a
-- lens with nothing covered would photograph all-ash roads whether it worked or not. The
-- capital's tile carries the nation's market centre and its roads; it is the frame.
local sx, sy, stype = nil, nil, nil
local cs = verify.capital_stars()
if cs.has_capital and cs.body == home_body
   and verify.stage_building(cs.x, cs.y, "logistics_hub") ~= 0 then
  sx, sy, stype = cs.x, cs.y, "Truck Depot"
  print("[logistics_lens] staged a truck depot on the capital")
end
for _, b in ipairs(verify.buildings()) do
  if sx then break end
  if b.body == home_body and b.complete
     and (b.type == "Truck Depot" or b.type == "Port"
          or b.type == "Railway Station") then
    sx, sy, stype = b.x, b.y, b.type
    break
  end
end
if not sx then
  error("logistics_lens: the home body carries no depot, station or port, and none stages")
end
verify.frames(3)

-- A city, framed only to prove the NEGATIVE: it must carry no ring.
local cx, cy, cscale = nil, nil, -1
for _, pc in ipairs(verify.population_centres()) do
  if pc.body == home_body and pc.scale > cscale then
    cscale, cx, cy = pc.scale, pc.x, pc.y
  end
end

print("[logistics_lens] framing a " .. stype .. " at " .. sx .. "," .. sy)

-- T2 — in close on the depot: its ring, and the green roads round it.
frame_tile(sx, sy, 9)
shot("logistics_lens_anchor")

-- T2b — the same zoom on the largest CITY: no ring.
if cx then
  print("[logistics_lens] framing the largest city at " .. cx .. "," .. cy
        .. " (scale " .. cscale .. ") - it must carry NO ring")
  frame_tile(cx, cy, 9)
  shot("logistics_lens_city_no_source")
end

-- T3 — the key over an OPEN Selection band.
verify.select_tile(sx, sy)
shot("logistics_lens_key_over_selection")

-- T4 — the tile card's Logistics cells on the depot's tile. A depot on a road tile covers
-- its own tile, so a road there reads a cut of +50% or more; off the road, none (-1).
local card = verify.tile_card()
verify.expect(card.drawn and card.lp_drawn, "T4: the tile card draws its Logistics cells")
print(string.format("[logistics_lens] tile card: cut %.2f, bill %.2f (charged %.2f) over %d building(s), "
      .. "%d unpaid, %d no route, rivals hidden %d; route: %s", card.lp_cut, card.lp_bill, card.lp_charged,
      card.lp_billed, card.lp_unpaid, card.lp_no_route, card.lp_rivals_hidden, tostring(card.lp_route)))
if card.lp_cut >= 0 then
  verify.expect(card.lp_cut >= 0.5, "T4: a depot's own road tile carries its cover (+"
                .. tostring(card.lp_cut * 100) .. "%)")
end
verify.expect(card.lp_charged <= card.lp_bill + 0.001, "T4: a tile is never charged more than its bill")
verify.expect(card.lp_route ~= nil and card.lp_route ~= "", "T4: the card names the tile's haul route")

-- T5 - THE NATION'S BILL (LOGISTICS.md § Rules a cut keeps, 6: "Surfaced"). Stepped first
-- so the report carries a tick's bill rows.
verify.clear_selection()
verify.econ_step(4)
verify.frames(2)
local k = verify.throughput_key()
print(string.format("[logistics_lens] key: bill %.2f cr, charged %.2f, %d billed (%d unpaid, %d no route); "
      .. "%d depot level(s), %d mark(s)", k.bill, k.charged, k.billed, k.unpaid, k.no_route, k.depots, k.marks))
verify.expect(k.known, "T5: the key has the player's nation to show")
verify.expect(k.ready, "T5: after an economy tick the key carries a drawn bill")
verify.expect(k.billed > 0, "T5: the player nation's producers are billed (" .. k.billed .. ")")
verify.expect(k.charged <= k.bill + 0.01, "T5: charged (" .. k.charged .. ") never exceeds the bill ("
              .. k.bill .. ")")
verify.expect(k.unpaid + k.no_route <= k.billed, "T5: idle buildings are among those billed")
verify.expect(k.depots > 0 and k.marks > 0, "T5: the staged depot is counted and ringed")
frame_tile(sx, sy, 9)
local pt = verify.tile_screen(sx, sy)
if pt.ok then
  verify.mouse(pt.x, pt.y)
  verify.frames(40)
end
shot("logistics_lens_cover_card")

-- T6 - A SECOND DEPOT beside the first: the key counts one more depot level, and the
-- cover never falls (bonuses only add).
local r5 = verify.logistics_roads()
local hub = verify.stage_building(sx, sy - 1, "logistics_hub")
verify.expect(hub ~= 0, "T6: a truck depot stages beside the first")
verify.econ_step(1)
verify.frames(3)
local k6 = verify.throughput_key()
local r6 = verify.logistics_roads()
print(string.format("[logistics_lens] staged: depots %d -> %d; covered roads %d -> %d, bonus sum %.1f -> %.1f, "
      .. "max %.1f", k.depots, k6.depots, r5.covered, r6.covered, r5.bonus_sum, r6.bonus_sum, r6.bonus_max))
verify.expect(k6.depots == k.depots + 1, "T6: the key counts the staged depot")
verify.expect(r6.bonus_sum >= r5.bonus_sum - 1e-3, "T6: a depot added never lowers the cover")
frame_tile(sx, sy, 9)
local pt6 = verify.tile_screen(sx, sy - 1)
if pt6.ok then
  verify.mouse(pt6.x, pt6.y)
  verify.frames(40)
end
verify.capture("logistics_lens_staged_card")

-- T7 - THE ROAD CENSUS. Counts and totals only; no tile figure crosses the seam. The
-- chain fixture stages depots, a rail leg and a sea leg out from the capital, so the
-- census has covered road, track and lanes to count.
local chain = verify.logistics_chain_fixture()
verify.expect(chain.ok, "T7: the chain fixture stages on the player's ground")
verify.econ_step(1)
verify.clear_selection()
verify.mouse(-100, -100)
verify.frames(3)
local r = verify.logistics_roads()
print(string.format("[logistics_lens] roads: %d of the player's; covered %d (+50%% %d, +100%% %d, +150%% %d, "
      .. "+200%%+ %d), uncovered %d; other ground %d; track cells %d",
      r.roads, r.covered, r.stop1, r.stop2, r.stop3, r.stop4, r.uncovered, r.ground, r.rail))
verify.expect(r.roads > 0, "T7: the player nation has roads on the home body (" .. r.roads .. ")")
verify.expect(r.covered + r.uncovered == r.roads, "T7: every road is covered or uncovered")
verify.expect(r.stop1 + r.stop2 + r.stop3 + r.stop4 == r.covered,
              "T7: every covered road lands in exactly one ramp stop")
verify.expect(r.covered > 0, "T7: some road is covered by a depot (" .. r.covered .. ")")
frame_tile(sx, sy, 14)
shot("logistics_lens_cover_close")
local pt7 = verify.tile_screen(sx, sy - 1)
if pt7.ok then
  verify.mouse(pt7.x, pt7.y)
  verify.frames(40)
end
verify.capture("logistics_lens_cover_close_card")

-- T8 - THE OFF-ROAD LEG, DASHED (BL-1456; LENSES.md § Logistics lens, "A unit off the
-- road is joined to it by a dashed line"). The fixture moves the player's lowest-id unit
-- to own ground 3-6 steps off its nation's roads, and the next unit past its reach (a red
-- dash, when such ground exists within the 32-step display search). The census is COUNTS
-- ONLY; the capture aims at the near unit through verify.units(), which lists positions.
-- The within-reach dash's colour is open in LENSES.md, so only its presence and rhythm
-- are asserted; its share is printed.
local off = verify.offroad_unit_fixture()
verify.expect(off.ok, "T8: a player unit stages 3-6 steps off its nation's roads")
if not off.far then
  print("[logistics_lens] T8 NOTE: no far tile on this world (own land past its reach with a "
        .. "road within 32) - the past-its-roads dash is NOT exercised by this run")
end
verify.econ_step(1)
verify.frames(3)
local r8 = verify.logistics_roads()
print(string.format("[logistics_lens] off-road: near %s, far %s; dashes %d (%d red), drawn %d (%d red)",
      tostring(off.near), tostring(off.far), r8.dashes, r8.dashes_red, r8.dashes_drawn,
      r8.dashes_red_drawn))

local nd = off.near and verify.logistics_dash(off.near_unit) or { exists = false }
print(string.format("[logistics_lens] near unit %s: dash %s, past %s, forecast %s, share %.3f",
      tostring(off.near_unit), tostring(nd.exists), tostring(nd.past), tostring(nd.forecast),
      nd.share or -1))
verify.expect(nd.exists, "T8: the staged near unit is joined to its road by a dash")
verify.expect(nd.exists and not nd.past, "T8: the near unit's dash is the within-reach rhythm, not past its roads")
if off.far then
  local fd = verify.logistics_dash(off.far_unit)
  print(string.format("[logistics_lens] far unit %s: dash %s, past %s", tostring(off.far_unit),
        tostring(fd.exists), tostring(fd.past)))
  verify.expect(fd.exists and fd.past,
                "T8: the staged far unit draws the RED past-its-roads dash")
end

local ux, uy, fx, fy = nil, nil, nil, nil
for _, u in ipairs(verify.units()) do
  if off.near and u.id == off.near_unit then ux, uy = u.col, u.row end
  if off.far  and u.id == off.far_unit  then fx, fy = u.col, u.row end
end
if ux then
  frame_tile(ux, uy, 9)
  verify.frames(3)
  local d = verify.logistics_dash(off.near_unit)
  verify.expect(d.exists and d.drawn >= 1,
                "T8: framed on the near unit, the canvas strokes ITS dash (" .. tostring(d.drawn) .. ")")
  shot("logistics_lens_offroad_dash")
  frame_tile(ux, uy, 4)
  shot("logistics_lens_offroad_dash_far_zoom")
end
if fx then
  frame_tile(fx, fy, 6)
  verify.frames(3)
  local d = verify.logistics_dash(off.far_unit)
  verify.expect(d.exists and d.drawn >= 1,
                "T8: framed on the far unit, the canvas strokes ITS red dash (" .. tostring(d.drawn) .. ")")
  shot("logistics_lens_offroad_dash_red")
end
