-- The Construction tab's Build press on a busy tile QUEUES (Ben, 2026-12-28: "The
-- construction ledger build button refuses if there's a construction underway. Instead it
-- should queue"). docs/economy/PRODUCTION.md § The build queue; docs/ui/ledgers/construction.md.
--   Q1  on free ground the door offers rows that start a build now.
--   Q2  one press later the tile is busy: rows say they wait, and none is refused for the site.
--   Q3  a second press, on a busy tile, really gives an order: the held cost leaves the treasury.
-- Run with: ProjectIo --verify scripts/verify/build_door_queues.lua

verify.window(1720, 1080)
verify.goto_surface("home")
verify.econ_step(2)
verify.set_balance(5000000.0)
verify.show_panel("build", true)
verify.clear_selection()
verify.frames(3)

local START, WAITS, BUSY = "Starts the build here", "this waits, and starts", "already under construction"

local function count(want)
  local n, first = 0, nil
  for _, r in ipairs(verify.build_door().rows) do
    for _, c in ipairs(r.cols) do
      if c.text:find(want, 1, true) then
        n = n + 1
        first = first or { name = r.name, x = c.x, y = c.y }
        break
      end
    end
  end
  return n, first
end

-- Ground of the player's that takes a Farm.
verify.construction_view(2)
verify.site_pick("Farm")
verify.frames(2)
local site = verify.site_finder().rows[1]
verify.expect(site ~= nil, "a tile of the player's takes a Farm")
if site == nil then return end
verify.site_clear()
verify.construction_view(0)
verify.select_tile(site.x, site.y)
verify.frames(3)
verify.show_panel("build", true)
verify.construction_view(0)
verify.frames(4)

local starts, press = count(START)
verify.expect(starts > 0, "Q1: a free tile offers builds that start now")
if press == nil then return end
verify.click(press.x, press.y - 4) -- the published point is the label foot, on the edge
verify.frames(4)

local waits, order = count(WAITS)
print(string.format("build_door_queues: starts %d, then waits %d, starts %d, refused as busy %d",
                    starts, waits, (count(START)), (count(BUSY))))
verify.expect(waits > 0, "Q2: a busy tile offers orders that wait")
verify.expect(count(START) == 0, "Q2: nothing claims to start on a busy tile")
verify.expect(count(BUSY) == 0, "Q2: no row is refused because a site is building")
if order == nil then return end

local before = verify.player_balance()
verify.click(order.x, order.y - 4)
verify.frames(4)
do
  verify.expect(verify.player_balance() < before, "Q3: the order's held cost left the treasury")
end
verify.capture("build_door_queues")
