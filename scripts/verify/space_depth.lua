-- BL-1809 (space views depth): the Circumplanetary and Solar rungs drawn through one
-- perspective camera whose tilt follows zoom, each body a rendered globe turning once a game
-- day, its brightness the player's prospected share of its provinces (docs/ui/RENDERING.md
-- § The space rungs in 3D, CIRCUMPLANETARY.md, SOLAR.md).
--
-- Asserts, from what the canvas drew (verify.space_view):
--   * every body's brightness = 0.25 + 0.75 x its prospected share; the home world full;
--   * the camera's tilt changes with zoom, on both rungs;
--   * a right-click still moves a selected ship, picked through a steeper camera.
-- Captures: the Circumplanetary rung at rest and close in, the Solar rung at rest and close in.

local function check_bodies(rung)
    local v = verify.space_view(rung)
    verify.expect(v.drawn, rung .. ": the rung drew as the primary view")
    print(string.format("space_depth: %s zoom %.2f tilt %.1f deg, %d bodies", rung, v.zoom, v.tilt_deg, #v.bodies))
    local home_seen = false
    for _, b in ipairs(v.bodies) do
        local want = 0.25 + 0.75 * b.share
        print(string.format("  %-20s share %.3f brightness %.3f r %.1f at (%.0f,%.0f)",
            b.name, b.share, b.brightness, b.r, b.x, b.y))
        verify.expect(math.abs(b.brightness - want) < 1e-4,
            rung .. ": " .. b.name .. " draws at 0.25 + 0.75 x its prospected share")
        verify.expect(b.brightness >= 0.25 - 1e-6 and b.brightness <= 1.0 + 1e-6,
            rung .. ": " .. b.name .. " brightness within [0.25, 1]")
        if b.id == v.home then
            home_seen = true
            verify.expect(b.brightness > 0.999, rung .. ": the home world draws at full brightness")
        end
    end
    return v, home_seen
end

verify.goto_surface("home")
verify.command("ascend")
verify.mouse(-1, -1)
verify.frames(2)

-- ── Circumplanetary: brightness, then the tilt at two zooms ──
verify.set_space_zoom("circum", 1.0)
verify.frames(2)
local c1, home_c = check_bodies("circum")
verify.expect(home_c, "circum: the home world is among the drawn bodies")
verify.capture("space_depth_circum_rest")

verify.set_space_zoom("circum", 3.0)
verify.frames(2)
local c3 = verify.space_view("circum")
print(string.format("space_depth: circum tilt %.1f deg at zoom %.2f, %.1f deg at zoom %.2f",
    c1.tilt_deg, c1.zoom, c3.tilt_deg, c3.zoom))
verify.expect(c3.tilt_deg > c1.tilt_deg + 5, "circum: the camera tilts further as the view zooms in")
verify.capture("space_depth_circum_close")

-- BL-1823 (space zoom closer): the wheel's ceiling is zoom 16 or deeper, and the
-- anchor keeps growing to it (the square root of the zoom, up to 4x).
print(string.format("space_depth: circum zoom ceiling %.2f, close at %.2f", c3.zoom_max, c3.close_zoom))
verify.expect(c3.zoom_max >= 16 - 1e-3, "circum: the zoom ceiling is at least 16")
verify.expect(c3.close_zoom > 1 and c3.close_zoom < c3.zoom_max, "circum: close lies inside the zoom range")
local function home_r(v)
    for _, b in ipairs(v.bodies) do if b.id == v.home then return b.r end end
    return 0
end
verify.set_space_zoom("circum", c3.zoom_max)
verify.frames(2)
local cmax = verify.space_view("circum")
print(string.format("space_depth: circum home r %.1f at zoom 1, %.1f at the ceiling (zoom %.2f, tilt %.1f)",
    home_r(c1), home_r(cmax), cmax.zoom, cmax.tilt_deg))
verify.expect(home_r(cmax) > home_r(c1) * 2.5, "circum: the home world grows toward the ceiling")
verify.expect(math.abs(cmax.tilt_deg - 50) < 0.5, "circum: the ceiling holds the steepest tilt")
verify.capture("space_depth_circum_ceiling")

verify.set_space_zoom("circum", 0.3)
verify.frames(2)
local c0 = verify.space_view("circum")
print(string.format("space_depth: circum tilt %.1f deg at zoom %.2f", c0.tilt_deg, c0.zoom))
verify.expect(c0.tilt_deg < 0.5, "circum: zoomed far out, the camera looks straight down")

-- ── A right-click still moves, through the steeper camera ──
verify.set_space_zoom("circum", 3.0)
verify.frames(2)
local staged = verify.space_fleet_fixture()
verify.frames(2)
local me = staged.player or 0
local mine = nil
for _, f in ipairs(verify.circum_fleets()) do
    if not f.in_transit and f.owner == me then mine = f end
end
verify.expect(mine ~= nil, "the staged fleet draws at zoom 3")
if mine ~= nil then
    verify.click(mine.x, mine.y)
    verify.frames(2)
    verify.expect(verify.circum_selected() == mine.lead, "a press on the fleet selects it through the camera")
    local high_name = (string.gsub(mine.node, "low orbit", "high orbit"))
    local high = nil
    for _, n in ipairs(verify.circum_nodes()) do
        if n.name == high_name then high = n end
    end
    verify.expect(high ~= nil and high.ring_r > 0, "the high orbit draws as a ring")
    if high ~= nil then
        -- The ring's drawn top: close in, its foot can fall under the Selection band.
        verify.hover(high.head_x, high.head_y, 2)
        print("space_depth: hovering " .. verify.circum_node_hovered() .. " for a right-click")
        verify.expect(verify.circum_node_hovered() == high_name, "the ring's drawn top picks its node")
        verify.click(high.head_x, high.head_y, "right")
        verify.frames(3)
        local card = verify.fleet_card()
        print(string.format("space_depth: right-click moves %d, refusal '%s'",
            card.right_click_moves or 0, card.right_click_refusal or ""))
        verify.expect((card.right_click_moves or 0) >= 1, "a right-click on the ring sends the fleet")
    end
end
verify.mouse(-1, -1)
verify.frames(2)

-- ── BL-1825 (ship 3D models): close in, a fleet mark gives way to its ships' models ──
local function my_fleet()
    for _, f in ipairs(verify.circum_fleets()) do
        if f.owner == me then return f end
    end
    return nil
end
local far_mark = my_fleet()
verify.expect(far_mark ~= nil and far_mark.models == 0, "short of close, the fleet draws as its glyph mark")
local cz = verify.space_view("circum").close_zoom
if far_mark ~= nil then
    verify.centre_space("circum", far_mark.x, far_mark.y, cz * 2.0)
end
verify.frames(2)
local near_mark = my_fleet()
verify.expect(near_mark ~= nil and near_mark.models >= 1,
    "past close, the fleet draws as its ships' models (" .. tostring(near_mark and near_mark.models) .. ")")
if near_mark ~= nil then
    print(string.format("space_depth: close-in fleet %s x%d, %d models, r %.1f at (%.0f,%.0f)",
        near_mark.hull, near_mark.count, near_mark.models, near_mark.r, near_mark.x, near_mark.y))
    verify.click(near_mark.x, near_mark.y)
    verify.frames(3)
    verify.expect(verify.circum_selected() == near_mark.lead, "a press on the ships' models selects the fleet")
    verify.mouse(-1, -1)
    verify.frames(2)
    local sm = verify.ship_model()
    print(string.format("space_depth: locator ship model unit %d hull %s ships %d faces %d",
        sm.unit, sm.hull, sm.ships, sm.faces))
    verify.expect(sm.unit == near_mark.lead and sm.ships >= 1 and sm.faces >= 6,
        "the locator stands the selected fleet up as its ships' models")
    verify.capture("space_depth_circum_ship_models")
    verify.frames(30)
    verify.expect(math.abs(verify.ship_model().turn - sm.turn) > 1e-4, "the locator's ship model turns")
end
-- BL-1835 (ship model grows with zoom; Ben, 2026-12-04): past close the model circle
-- grows in proportion to the zoom over close, continuous at close (no pop), capped at
-- 0.12 of the canvas's short edge.
local function model_r_at(z)
    local m = my_fleet()
    if m == nil then return nil end
    verify.centre_space("circum", m.x, m.y, z)
    verify.frames(2)
    m = my_fleet()
    if m == nil or m.models < 1 then return nil end
    return m.r
end
if near_mark ~= nil then
    local zmax = verify.space_view("circum").zoom_max
    local r_hand = model_r_at(cz)
    local r_just = model_r_at(cz * 1.01)
    local r_2x   = model_r_at(cz * 2.0)
    local r_max  = model_r_at(zmax)
    print(string.format("space_depth: model r %.1f at close, %.1f at 1.01x, %.1f at 2x, %.1f at the ceiling (%.1f)",
        r_hand or -1, r_just or -1, r_2x or -1, r_max or -1, zmax))
    verify.expect(r_hand ~= nil and r_just ~= nil and r_2x ~= nil and r_max ~= nil,
        "the fleet draws as its models at close, 2x close and the ceiling")
    if r_hand and r_just and r_2x and r_max then
        verify.expect(r_just >= r_hand and r_just <= r_hand * 1.02,
            "the model is continuous at close: no pop just past the hand-off")
        verify.expect(r_2x > r_hand * 1.5, "the model grows with the zoom past close")
        verify.expect(r_max >= r_2x, "the model keeps growing (or holds at its cap) to the ceiling")
    end
    verify.capture("space_depth_circum_ship_model_ceiling")
end
-- Every hull has a model of its own.
local sigs = verify.ship_hull_models()
local distinct = true
for i = 1, #sigs do
    for j = i + 1, #sigs do
        if math.abs(sigs[i].signature - sigs[j].signature) < 1e-3 then distinct = false end
    end
end
verify.expect(#sigs == 5 and distinct, "each of the five hulls has its own model")
verify.clear_selection()
verify.frames(1)

-- ── Solar ──
verify.set_space_zoom("circum", 1.0)
verify.command("ascend")
verify.set_space_zoom("solar", 1.0)
verify.frames(2)
local s1, home_s = check_bodies("solar")
verify.expect(home_s, "solar: the home world is among the drawn bodies")
verify.capture("space_depth_solar_rest")
verify.set_space_zoom("solar", 4.0)
verify.frames(2)
local s4 = verify.space_view("solar")
print(string.format("space_depth: solar tilt %.1f deg at zoom %.2f, %.1f deg at zoom %.2f",
    s1.tilt_deg, s1.zoom, s4.tilt_deg, s4.zoom))
verify.expect(s4.tilt_deg > s1.tilt_deg + 5, "solar: the camera tilts further as the view zooms in")
verify.capture("space_depth_solar_close")
-- BL-1823: the Solar ceiling frames 0.1 AU across, never shallower than the old 20x.
print(string.format("space_depth: solar zoom ceiling %.2f, close at %.2f", s4.zoom_max, s4.close_zoom))
verify.expect(s4.zoom_max >= 20 - 1e-3, "solar: the zoom ceiling is at least the old 20x")
verify.expect(s4.close_zoom < s4.zoom_max, "solar: close lies inside the zoom range")
local hx, hy = nil, nil
for _, b in ipairs(s4.bodies) do if b.id == s4.home then hx, hy = b.x, b.y end end
verify.expect(hx ~= nil, "solar: the home world draws at zoom 4")
verify.expect(verify.centre_space("solar", hx or 0, hy or 0, s4.zoom_max), "solar: the view centres on the home world")
verify.frames(2)
local smax = verify.space_view("solar")
print(string.format("space_depth: solar home r %.1f at zoom 1, %.1f at the ceiling", home_r(s1), home_r(smax)))
verify.expect(home_r(smax) > home_r(s1) * 1.5, "solar: the home world grows past close")
-- BL-1825: past the Solar rung's close framing, the player's fleets draw as models too.
local solar_models = 0
for _, f in ipairs(verify.solar_fleets()) do
    if f.owner == me then solar_models = solar_models + f.models end
end
verify.expect(solar_models >= 1, "solar: past close, the player's fleets draw as their ships' models")
verify.capture("space_depth_solar_ceiling")
-- BL-1835: the Solar model circle grows with the zoom too - larger at the ceiling than
-- just past close.
local function my_solar_model_r()
    for _, f in ipairs(verify.solar_fleets()) do
        if f.owner == me and f.models >= 1 then return f.r end
    end
    return nil
end
local sr_ceiling = my_solar_model_r()
local hx2, hy2 = nil, nil
for _, b in ipairs(verify.space_view("solar").bodies) do
    if b.id == smax.home then hx2, hy2 = b.x, b.y end
end
if hx2 ~= nil then verify.centre_space("solar", hx2, hy2, s4.close_zoom * 1.01) end
verify.frames(2)
local sr_close = my_solar_model_r()
print(string.format("space_depth: solar model r %.1f just past close, %.1f at the ceiling",
    sr_close or -1, sr_ceiling or -1))
verify.expect(sr_close ~= nil and sr_ceiling ~= nil and sr_ceiling > sr_close * 1.5,
    "solar: the model grows with the zoom past close")
verify.set_space_zoom("solar", 1.0)
verify.frames(1)
