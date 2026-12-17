-- BL-1926 (LANDER_UI): Launch Lander on a body's Selection element, beside its survey
-- section (docs/ui/SELECTION.md § The body element; docs/politics/NATIONS.md § Off-world
-- bases; docs/ui/LAYOUT.md § War notice, which its landing and its loss share).
--
-- Every state is staged by the existing space fixtures, and every press is a REAL press
-- through ImGui's hit-test. Reads: fleet_card's presses and message, and base_card's site
-- rows and canvas counts - the same published rows the body element fills.
--
-- Frames, in the order a player meets them: locked by technology; not mapped; nothing
-- prospected; no Launchpad; refused for a missing rocket (and the Launchpad dropdown);
-- ready; a site picked on the map; on its way; landed; the base's ground; lost.
--
-- Run: ProjectIo --verify scripts/verify/lander_ui.lua

verify.window(1920, 1080)
verify.mouse(-1, -1)

local function press(name)
    for _, p in ipairs(verify.fleet_card().presses) do
        if p.name == name then return p end
    end
    return nil
end
local function tell(tag)
    for _, p in ipairs(verify.fleet_card().presses) do
        print(string.format("lander_ui: %-14s %-16s %s %s", tag, p.name, p.enabled and "on " or "off", p.reason))
    end
end
local function click(p)
    verify.click(p.x, p.y)
    verify.hover(960, 20, 3) -- the header: no tooltip over the element or the map
    verify.frames(3)
end
local function missing(tag, words)
    verify.frames(3)
    tell(tag)
    local p = press("launch_lander")
    verify.expect(p ~= nil and not p.enabled and string.find(p.reason, words, 1, true) ~= nil,
        tag .. ": Launch Lander is off and says '" .. words .. "', got '" .. (p and p.reason or "no press") .. "'")
    verify.capture("lander_ui_" .. tag)
end

verify.fold_world()
verify.goto_surface("home")
verify.command("ascend")
verify.frames(2)

-- ── The home world offers none ──
verify.select_body("home")
verify.frames(3)
verify.expect(press("launch_lander") == nil, "the home world offers no Lander")

-- ── 1. Locked by technology ──
verify.select_body("moon")
missing("1_locked_by_tech", "Off-World Bases technology")

-- ── 2. The technology held, a body nobody has mapped ──
local staged = verify.base_prospect_fixture()
assert(staged.staged, "base_prospect_fixture staged nothing")
local other, home_id = nil, nil
for _, b in ipairs(verify.body_airs()) do
    if b.home then home_id = b.body
    elseif b.name ~= staged.body and other == nil then other = b.name end
end
verify.select_body(other)
missing("2_not_mapped", "mapped from orbit")

-- ── 3. Mapped, nothing prospected ──
verify.select_body(staged.body)
missing("3_not_prospected", "prospected province")

-- ── 4. Provinces prospected, no Launchpad ──
verify.goto_surface(staged.body)
verify.stage_prospect(24)
verify.select_body(staged.body)
missing("4_no_launchpad", "Launchpad of yours")

-- ── 5. A Launchpad with everything but a rocket ──
-- The shelf first: the pad staged after it is the one thing no fixture has banked.
verify.space_economy_fixture()
for _, m in ipairs(verify.markets_on_body(home_id)) do
    for _, g in ipairs({"food_rations", "water", "machinery", "propellant", "steel", "alloys", "computers",
                        "stone", "timber", "cement", "concrete", "refined_copper", "glass"}) do
        verify.stock_market(m, g, 5000)
    end
end
verify.goto_surface("home")
verify.frames(2)
local cap = verify.capital_stars()
verify.stage_building(cap.x, cap.y, "launchpad")
verify.goto_surface(staged.body)
verify.select_body(staged.body)
verify.frames(3)
tell("5 folded")
local p = press("launch_lander")
verify.expect(p ~= nil and p.enabled, "with a Launchpad, Launch Lander is on")
click(p)
tell("5 open")
p = press("lander_launch")
verify.expect(p ~= nil and not p.enabled and string.find(p.reason, "rocket", 1, true) ~= nil,
    "Launch is off for the missing rocket: " .. (p and p.reason or "no press"))
local bc = verify.base_card()
print(string.format("lander_ui: %d site rows drawn; canvas washes %d provinces, %d tiles",
    #bc.sites, bc.canvas_candidates, bc.canvas_candidate_tiles))
verify.expect(bc.found_armed and #bc.sites > 0, "unfolded, the element lists landing sites")
verify.expect(bc.canvas_candidates >= #bc.sites and bc.canvas_candidate_tiles > 0,
    "the map washes the same provinces the list offers")
verify.capture("lander_ui_5_no_rocket")

-- The dropdown: the pad stays listed with its reason.
click(press("lander_from"))
tell("5 pads")
p = press("lander_pad_row")
verify.expect(p ~= nil and not p.enabled and p.reason ~= "", "a Launchpad that cannot launch stays listed, with why")
verify.capture("lander_ui_5b_pads")
if p ~= nil then click(p) end

-- The toggle rule: the lit press folds the order away.
click(press("launch_lander"))
verify.expect(not verify.base_card().found_armed and press("lander_launch") == nil, "a second press folds the order")

-- ── 6. Ready ──
verify.bank_pads()
click(press("launch_lander"))
p = press("lander_launch")
verify.expect(p ~= nil and not p.enabled and string.find(p.reason, "Pick where", 1, true) ~= nil,
    "with everything held, only the site is missing: " .. (p and p.reason or "no press"))
verify.capture("lander_ui_6_pick_a_site")

-- A row press picks, and a second un-picks.
local row = verify.base_card().sites[2]
click(row)
verify.expect(press("lander_launch").enabled, "a site picked from the list, Launch is on")
verify.capture("lander_ui_7_ready")
for _, s in ipairs(verify.base_card().sites) do if s.chosen then row = s end end
click(row)
verify.expect(not press("lander_launch").enabled, "pressing the chosen row un-picks it")

-- The map picks too: the last row drawn, pressed on its ground.
local sites = verify.base_card().sites
row = sites[#sites]
verify.center_tile(row.col, row.row)
verify.frames(3)
local at = verify.tile_screen(row.col, row.row)
click(at)
local on_map = nil
for _, s in ipairs(verify.base_card().sites) do if s.chosen then on_map = s end end
verify.expect(on_map ~= nil and on_map.col == row.col and on_map.row == row.row and press("lander_launch").enabled,
    "pressing a washed province on the map picks its site, and the list shows it")
verify.capture("lander_ui_8_picked_on_map")

-- ── 7. Launched ──
local before = verify.player_balance()
click(press("lander_launch"))
verify.frames(3)
print("lander_ui: after Launch: " .. (verify.fleet_card().message or ""))
verify.expect(verify.player_balance() < before, "the launch took its credits")
verify.expect(not verify.base_card().found_armed, "the order folds once given")
verify.capture("lander_ui_9_on_its_way")

-- ── 8. Landed ──
verify.day_step(60)
verify.frames(4)
verify.capture("lander_ui_10_landed")
-- The notice's first press, Go to base, where the fixed 1920x1080 window draws it.
local body_sel = verify.circum_selected()
verify.click(795, 158)
verify.mouse(-1, -1)
verify.frames(3)
verify.expect(verify.circum_selected() ~= body_sel, "Go to base selects the new base's tile")
verify.capture("lander_ui_11_base_ground")

-- ── 9. Lost: a rival's Frigate on the road out, at war with the player ──
verify.goto_surface("home")
verify.command("ascend")
verify.frames(2)
local fl = verify.space_fleet_fixture()
verify.frames(4)
local rival = nil
for _, f in ipairs(verify.circum_fleets()) do if f.owner ~= fl.player then rival = f.owner end end
if rival ~= nil then
    verify.goto_surface("home")
    verify.center_tile(cap.x, cap.y, 8.0)
    verify.frames(3)
    local c = verify.tile_screen(cap.x, cap.y)
    verify.hover(c.x, c.y, 2)
    local pid = verify.pointer_target().hovered_province
    verify.mouse(-1, -1)
    print("lander_ui: rival declares: " .. tostring(verify.corp_command(
        {verb = 47, corp = rival, counterparty = fl.player, provinces = {pid}})))
    verify.bank_pads()
    verify.select_body(staged.body)
    verify.frames(3)
    tell("9 folded")
    p = press("launch_lander")
    if p ~= nil and p.enabled then
        click(p)
        local s = verify.base_card().sites[4]
        if s ~= nil then click(s) end
        tell("9 open")
        p = press("lander_launch")
        verify.expect(p ~= nil and p.enabled, "a second Lander may launch while at war")
        if p ~= nil then click(p) end
        verify.day_step(60)
        verify.frames(4)
    end
    verify.capture("lander_ui_12_lost")
else
    verify.expect(false, "the fleet fixture drew no rival to be at war with")
end

-- ── The narrow shell: the same element at 1280x720 ──
verify.window(1280, 720)
verify.select_body(staged.body)
verify.frames(4)
p = press("launch_lander")
if p ~= nil and p.enabled then click(p) end
verify.hover(640, 20, 3)
verify.frames(3)
verify.capture("lander_ui_13_narrow")
print("lander_ui: done")
