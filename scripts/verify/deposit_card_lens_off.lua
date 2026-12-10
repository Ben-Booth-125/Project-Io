-- BL-1864 (DEPOSIT_CARD_STICKS): a deposit selected under the Resource lens must
-- not outlive the lens. Ben's repro (2026-12-10): Resource lens on, press a tile
-- carrying the good (the deposit card opens), turn the lens off, press a tile -
-- the deposit card stayed and the tile card never came. The band's dispatcher
-- draws the deposit channel before the entity, so a stale deposit hid the tile.
--
-- Uses only existing verify calls: find_deposit_tile (NR-698's grant) aims the
-- deposit press; pointer_target reads the channels.

verify.goto_surface("home")
verify.econ_step(6)

local function press(col, row)
    verify.center_tile(col, row, 8)
    verify.click_tile(col, row)
    return verify.pointer_target()
end

verify.set_overlay("resource")

local probed = { "iron_ore", "stone", "timber", "clay", "coal" }
local at, good = nil, nil
for _, g in ipairs(probed) do
    local t = verify.find_deposit_tile(g)
    if t.ok then at, good = t, g; break end
end
verify.expect(at ~= nil, "a probed good is deposited on this body - the repro is exercised")

if at ~= nil then
    verify.set_lens_resource(good)
    local dep = press(at.x, at.y)
    verify.expect(dep.selected_deposit_resource >= 0,
                  "under the Resource lens a press on the deposit selects the deposit")

    -- Lens off. A frame passes before the next press, as it does for a player.
    verify.set_overlay("none")
    verify.frames(2)
    local after_off = verify.pointer_target()
    verify.expect(after_off.selected_deposit_resource < 0,
                  "turning the Resource lens off drops the deposit selection")

    -- The repro proper: a ground press with no lens reaches the tile card.
    local tile = press(at.x, at.y)
    verify.expect(tile.selected_deposit_resource < 0,
                  "a no-lens press leaves no deposit selected")
    verify.expect(tile.selection_kind == "tile",
                  "a no-lens press selects the tile (got " .. tostring(tile.selection_kind) .. ")")
    verify.capture("deposit_card_lens_off_tile")

    -- Once more with no explicit frame between lens-off and the press: whichever
    -- of the two clears fires first (the shell's per-frame guard or the press path),
    -- the press must land on the tile.
    verify.set_overlay("resource")
    press(at.x, at.y)
    verify.set_overlay("none")
    local same = press(at.x, at.y)
    verify.expect(same.selected_deposit_resource < 0 and same.selection_kind == "tile",
                  "the press path clears a stale deposit itself")
end

verify.set_overlay("none")
verify.clear_selection()
