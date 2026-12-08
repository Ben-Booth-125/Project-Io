-- Visual verification for three rulings on the Logistics lens and the capital star
-- (Ben, 2026-10-25). LENSES.md § Logistics lens and PLANETARY.md § The capital star
-- own what they show; RENDERING.md § Roads and sea lanes owns the highlight on the paint.
--
--   C1  THE CAPITAL STAR. Every nation's capital carries a star in its nation's colour,
--       the player's larger and ringed - on the plain canvas and under most lenses;
--       NONE under Resource, Continent or Population. Asserted on the canvas's own
--       count of stars drawn (verify.capital_stars), captured wide and close.
--   R1  THE HIGHLIGHT RIDES THE PAINT (BL-1730, Ben 2026-11-22). The painted roads stay
--       under the Logistics lens and its colours are stroked along their own path, so
--       a toggle re-bakes nothing (the ROAD_LENS lines). Captured close and mid on the
--       same roads with the lens off and on: the highlight must lie on the painted road.
--   L1  THE COVER ON THE NETWORK (BL-1843). Roads the nation's depots cover read green,
--       deeper where they stack; a road no depot covers reads pale ash (K1); the track
--       draws in its ballast and the lanes in their blue.
--
-- Run with: ProjectIo --verify scripts/verify/logistics_chain.lua

verify.goto_surface("home")
verify.set_overlay("none")

-- Find the player's capital: the canvas's own star hook names where its seat is (a
-- public position, the star marks it), and the population centres say which centres
-- stand on a capital tile.
local home_body = nil
for _, b in ipairs(verify.buildings()) do
  if b.player then home_body = b.body break end
end
verify.frames(2)
local cs = verify.capital_stars()
local cap_x, cap_y = nil, nil
if cs.has_capital then cap_x, cap_y = cs.x, cs.y end
local capitals = 0
for _, pc in ipairs(verify.population_centres()) do
  if pc.capital and (home_body == nil or pc.body == home_body) then capitals = capitals + 1 end
end
print("[logistics_chain] player nation " .. tostring(cs.player_nation) .. ": "
      .. (cap_x and ("capital at " .. cap_x .. "," .. cap_y .. " on body " .. tostring(cs.body)
                     .. " (home body " .. tostring(home_body) .. ")") or "NO capital tile")
      .. "; centres on a capital tile on the home body: " .. capitals)
verify.expect(cap_x ~= nil, "C1: the player's nation has a capital to mark")

-- C1 - the plain canvas, whole grid, then close on the player's capital.
shot("capital_star_default_full")
local s0 = verify.capital_stars()
print("[logistics_chain] plain canvas: " .. s0.drawn .. " star(s) drawn, player's " .. tostring(s0.player))
verify.expect(s0.drawn > 0, "C1: the plain canvas draws capital stars (" .. s0.drawn .. ")")
if cap_x then
  frame_tile(cap_x, cap_y, 4)
  shot("capital_star_default_mid")
  local sm = verify.capital_stars()
  verify.expect(sm.player, "C1: the player's capital star is drawn, framed on the capital")
  frame_tile(cap_x, cap_y, 12)
  shot("capital_star_default_close")
end

-- C1 - shown under Market and Nations, hidden under Resource, Continent and Population.
for _, lens in ipairs({ "market", "nations", "resource", "continent", "population" }) do
  verify.set_overlay(lens)
  verify.frames(3)
  local s = verify.capital_stars()
  local hidden = (lens == "resource" or lens == "continent" or lens == "population")
  print("[logistics_chain] " .. lens .. ": " .. s.drawn .. " star(s)")
  if hidden then
    verify.expect(s.drawn == 0, "C1: no capital star under the " .. lens .. " lens (" .. s.drawn .. ")")
  else
    verify.expect(s.drawn > 0, "C1: capital stars under the " .. lens .. " lens (" .. s.drawn .. ")")
  end
end
verify.set_overlay("market")
shot("capital_star_market_mid")

-- R1 - the same frame on the roads round the capital, plain and under the lens, at
-- close and mid rungs. The paint stays under the lens and the highlight rides it
-- (BL-1730), so a toggle re-bakes NOTHING: the ROAD_LENS lines count it.
local function toggle(lens, label)
  local c0 = verify.ground_bake_counters()
  verify.set_overlay(lens)
  verify.frames(4)
  local c1 = verify.ground_bake_counters()
  local g  = verify.ground_stats()
  print(string.format("ROAD_LENS %s -> %s: draw_r %.1f px; re-bakes %d", label, lens, g.draw_r,
        c1.chunk_rebakes - c0.chunk_rebakes))
  return c1.chunk_rebakes - c0.chunk_rebakes
end
verify.set_overlay("none")
if cap_x then frame_tile(cap_x, cap_y, 14) end
shot("roads_plain_close")
local n_on = toggle("logistics", "close")
verify.expect(n_on == 0, "R1: arming the Logistics lens re-bakes nothing - the paint stays (" .. n_on .. ")")
shot("roads_lens_close")
local n_off = toggle("none", "close")
verify.expect(n_off == 0, "R1: disarming it re-bakes nothing (" .. n_off .. ")")
if cap_x then frame_tile(cap_x, cap_y, 5) end
shot("roads_plain_mid")
toggle("logistics", "mid")
shot("roads_lens_mid")
toggle("none", "mid")
if cap_x then frame_tile(cap_x, cap_y, 14) end
verify.set_overlay("logistics") -- the cover checks below read the armed lens
verify.frames(3)

-- L1 - THE COVER ON THE NETWORK (BL-1843; LENSES.md § Logistics lens), whole grid and
-- close. This seat's nation opens with no depot on the home body, so the network is
-- STAGED: depots out from the capital, a rail leg to a centre, a sea leg to a far coast
-- (verify.logistics_chain_fixture - positions back, no tile data). Roads the depots
-- cover read green, deeper where they stack; the rest read pale ash; the track draws in
-- its ballast and the lanes in their blue.
local fx = verify.logistics_chain_fixture()
print(string.format("[logistics_chain] fixture: ok %s, rail %s, sea %s", tostring(fx.ok),
      tostring(fx.rail), tostring(fx.sea)))
verify.expect(fx.ok, "L1: the chain fixture stages on the player's capital")
verify.econ_step(2)
verify.frames(3)
shot("logistics_chain_full")
local r = verify.logistics_roads()
print(string.format("[logistics_chain] roads: %d; covered %d (+50%% %d, +100%% %d, +150%% %d, +200%%+ %d), "
      .. "uncovered %d; track cells %d", r.roads, r.covered, r.stop1, r.stop2, r.stop3, r.stop4,
      r.uncovered, r.rail))
verify.expect(r.roads > 0, "L1: the player nation has roads on the home body")
verify.expect(r.covered + r.uncovered == r.roads, "L1: every road is covered or uncovered")
verify.expect(r.covered > 0, "L1: the staged depots cover some road (" .. r.covered .. ")")
if cap_x then
  frame_tile(cap_x, cap_y, 6)
  shot("logistics_chain_capital_mid")
  frame_tile(cap_x, cap_y, 14)
  shot("logistics_chain_capital_close")
end

if fx.rail then
  print("[logistics_chain] rail leg " .. fx.station_a_x .. "," .. fx.station_a_y .. " -> "
        .. fx.station_b_x .. "," .. fx.station_b_y)
  verify.expect(r.rail > 0, "L1: the staged track is drawn by the lens (" .. r.rail .. " cell(s))")
  frame_tile((fx.station_a_x + fx.station_b_x) // 2, (fx.station_a_y + fx.station_b_y) // 2, 5)
  shot("logistics_chain_rail_mid")
  frame_tile(fx.station_b_x, fx.station_b_y, 12)
  shot("logistics_chain_rail_close")
  frame_tile(fx.station_a_x, fx.station_a_y, 12)
  shot("logistics_one_colour_station_close")
end
if fx.sea then
  print("[logistics_chain] sea leg " .. fx.port_a_x .. "," .. fx.port_a_y .. " -> "
        .. fx.port_b_x .. "," .. fx.port_b_y)
  -- Framed on the near port, not the midpoint: a sea leg can cross the cylinder seam.
  frame_tile(fx.port_a_x, fx.port_a_y, 3)
  shot("logistics_chain_sea_mid")
  frame_tile(fx.port_b_x, fx.port_b_y, 10)
  shot("logistics_chain_sea_close")
end

-- K1 - THE UNCOVERED ROAD READS DISTINCTLY (LENSES.md § Logistics lens: pale ash, off the
-- green). A works staged on a road of the nation no depot covers (C++ picks it, position
-- back) gives a frame of the pale stretch; the census counts it among the uncovered.
local sf = verify.logistics_shortage_fixture()
print("[logistics_chain] uncovered-road fixture: " .. tostring(sf.ok)
      .. (sf.ok and (" at " .. sf.x .. "," .. sf.y) or ""))
verify.expect(sf.ok, "K1: a works stages on a road no depot covers")
verify.econ_step(1)
verify.frames(3)
local rk = verify.logistics_roads()
print(string.format("[logistics_chain] with the fixture: roads %d, covered %d, uncovered %d",
      rk.roads, rk.covered, rk.uncovered))
verify.expect(rk.uncovered > 0, "K1: an uncovered road is counted in its own class (" .. rk.uncovered .. ")")
if sf.ok then
  frame_tile(sf.x, sf.y, 14)
  shot("logistics_uncovered_road_close")
  frame_tile(sf.x, sf.y, 6)
  shot("logistics_uncovered_road_mid")
  -- The tile card on the works' own tile: the bill on an uncut route, the cut +0%.
  verify.select_tile(sf.x, sf.y)
  verify.frames(3)
  local c = verify.tile_card()
  print(string.format("[logistics_chain] uncovered tile card: cut %.2f, bill %.2f over %d; route: %s",
        c.lp_cut or -9, c.lp_bill or -9, c.lp_billed or -9, tostring(c.lp_route)))
  verify.expect(c.lp_drawn and c.lp_cut == 0, "K1: the card reads the uncovered road's cut as +0%")
  shot("logistics_uncovered_tile_card")
  verify.clear_selection()
end
-- The key, its five swatches drawn (the key draws at every framing).
if cap_x then frame_tile(cap_x, cap_y, 6) end
shot("logistics_key_ramp")

-- S1 - A PRESS UNDER THE LENS SELECTS THE TILE (Ben, 2026-10-26). It used to answer
-- nothing and clear the band to resting, which is the player's own nation - so a click
-- "selected the nation". The capital tile, then a road tile of the chain beside it.
if cap_x then
  frame_tile(cap_x, cap_y, 8)
  -- From a cleared band, so the press is what selects (not a selection left standing).
  verify.clear_selection()
  verify.frames(2)
  local pt0 = verify.pointer_target()
  verify.expect(not pt0.has_selection, "S1: the band starts cleared (" .. tostring(pt0.selection_kind) .. ")")
  verify.click_tile(cap_x, cap_y)
  verify.frames(3)
  local pt = verify.pointer_target()
  print("[logistics_chain] press on the capital under the lens: " .. tostring(pt.selection_kind))
  verify.expect(pt.has_selection and pt.selection_kind == "tile",
                "S1: a press under the Logistics lens selects the tile (" .. tostring(pt.selection_kind) .. ")")
  shot("logistics_press_selects_tile")
  verify.click_tile(cap_x, cap_y)
  verify.frames(3)
  local pt2 = verify.pointer_target()
  verify.expect(pt2.selection_kind == "tile", "S1: a repeat press re-selects the tile (one tier, no cycle)")
  verify.clear_selection()
end

-- P1 - A SEA LANE'S END GOES INTO ITS PORT (Ben, 2026-10-26). The census says how many
-- lane-to-port joins the canvas draws and, for the diagnosis, how lane ends and ports
-- sit on this body (counts; the positions go to the log from C++).
local lc = verify.lane_port_census()
print(string.format("[logistics_chain] lanes: %d tiles, %d ends - %d beside a standing port, %d beside an "
      .. "unfinished one, %d beside none (%d on a coast, %d with a port within 3); ports: %d standing, %d "
      .. "laned, %d dry, %d unlaned with a lane within 3; joins drawn %d",
      lc.lane_tiles, lc.ends, lc.ends_at_port, lc.ends_at_unstanding, lc.orphan_ends, lc.orphan_coastal,
      lc.orphan_port_near, lc.ports, lc.ports_laned, lc.ports_dry, lc.ports_unlaned_lane_near, lc.joins))
verify.expect(lc.joins > 0, "P1: the canvas joins some lane to its port (" .. lc.joins .. ")")
verify.expect(lc.joins >= lc.ports_laned, "P1: every laned port is joined (" .. lc.joins .. " joins, "
              .. lc.ports_laned .. " laned ports)")
if fx.sea then
  frame_tile(fx.port_a_x, fx.port_a_y, 14)
  shot("logistics_port_lane_end_close")
  frame_tile(fx.port_b_x, fx.port_b_y, 14)
  shot("logistics_port_lane_end_far_close")
  frame_tile(fx.port_a_x, fx.port_a_y, 6)
  shot("logistics_port_lane_end_mid")
end
verify.set_overlay("none")
