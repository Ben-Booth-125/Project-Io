-- BL-732 (ground bake renderer) + wave 2 — the baked painterly ground,
-- docs/ui/RENDERING.md. Requirement groups `ground-bake-renderer` and
-- `ground-wave-2`.
--
-- Under --verify the ground cache completes everything a frame draws before
-- the frame returns (app::m_ground_bake_all: the master chunks under the view
-- bake on the pool and are waited for), so no capture can race the pool. The
-- request -> bake -> publish loop is one frame behind the canvas, so every
-- zoom change settles with verify.frames(2) before its capture.
--
-- BL-1246 (one master): every capture reads one level of the body's ONE
-- 96 px/hex master, at the one camera angle (22.5 degrees, every rung, every
-- lens). Zooms below sit on (or near) the stepped x2 ladder's rungs —
-- kMinZoom * 2^k, k = 0..4 — so each capture reads one level: 6, 12, 24, 48
-- and 96 px/hex, each at about 1:1.

verify.goto_surface("home")
verify.set_overlay("none")

-- Rung 0, whole grid: the 6 px level. The wrap seam falls inside this frame;
-- nothing may mark it. Border band now the muted single-tile ring.
verify.set_zoom(1.07)
verify.frames(2)
verify.capture("ground_bake_wide")

-- Rung 1 (~12 px hexes): the 12 px level.
verify.set_zoom(2.14)
verify.frames(2)
verify.capture("ground_bake_mid")

-- Rung 2 (~24 px hexes): the 24 px level — the working play view.
verify.set_zoom(4.28)
verify.frames(2)
verify.capture("ground_bake_play")

-- Rung 3 (~48 px hexes): the 48 px level. The bake's own grain
-- carries the ground; the vector texture pass must NOT be drawing.
verify.set_zoom(8.55)
verify.frames(2)
verify.capture("ground_bake_close")

-- Rung 4 (~96 px hexes): the 96 px master, the top of the ladder:
-- height-displaced hills, standing trees, squashed chrome — at the same
-- 22.5 degrees as every other rung.
verify.set_zoom(17.1)
verify.frames(2)
verify.capture("ground_bake_closest")

-- Between rungs (free-form zoom 8): the same one angle; the level is the
-- coarsest at or above the drawn radius.
verify.set_zoom(8)
verify.frames(2)
verify.capture("ground_bake_midrung_tilt")

-- Wrap: back to the play tier, panned half a period so the cylinder seam
-- crosses mid-frame.
verify.set_zoom(5)
verify.add_pan(-2600, 0)
verify.frames(2)
verify.capture("ground_bake_seam")

-- Bare-ground judgement pair — national border band off (verify-only toggle)
-- so the ground is judged against it3 C-F without the chrome.
verify.add_pan(2600, 0)
verify.set_border_band(false)
verify.set_zoom(1.07)
verify.frames(2)
verify.capture("ground_bake_bare_wide")
verify.set_zoom(5)
verify.frames(2)
verify.capture("ground_bake_bare_play")
verify.set_border_band(true)

-- Fallback: a lens rung renders through the CLASSIC per-tile path — the
-- fallback is alive and lens rendering is BL-734's, not ours (lens over the
-- bake is NR-1003). Under BL-1246 the lens rides the same 22.5-degree camera.
verify.set_overlay("resource")
verify.frames(1)
verify.capture("ground_bake_lens_fallback")
verify.set_overlay("none")

-- BL-1241 (structures baked) — requirement group `structures-baked`.
-- What stands on a tile is baked into the ground: one procedural form per
-- depicted subject (RENDERING.md § Installations). verify.stage_gallery()
-- stages the whole roster around the player's HQ — every extraction family,
-- every recipe group, every other placeable type, a construction site, a rival
-- plant, a four-stack tile — and steps the six nearest population centres to a
-- settlement ladder (scale 1-5) plus a ruin. C++ picks the ground; the script
-- learns only where it staged. Captured at EVERY rung, the 6 px level included, with
-- the border band off so the structures are judged on bare ground.
verify.set_overlay("none")
verify.set_border_band(false)
local g = verify.stage_gallery()
verify.expect(g.staged >= 35, "stage_gallery staged the whole roster (" .. tostring(g.staged) .. ")")
verify.expect(g.centres == 6, "stage_gallery stepped six centres to the ladder (" .. tostring(g.centres) .. ")")

local rungs = { { 1.07, "far" }, { 2.14, "mid" }, { 4.28, "play" }, { 8.55, "close" }, { 17.1, "closest" } }
for _, r in ipairs(rungs) do
    verify.center_tile(g.col, g.row, r[1])
    verify.frames(3)
    verify.capture("structures_" .. r[2])
end

-- The stacked tile up close (four stacks staged; three stand, dominant front).
verify.center_tile(g.stack_col, g.stack_row, 20)
verify.frames(3)
verify.capture("structures_stacked_closest")
verify.center_tile(g.stack_col, g.stack_row, 10)
verify.frames(3)
verify.capture("structures_stacked_close")

-- The press (SELECTION.md § Multi-building tiles, Ben 2026-10-13): a canvas
-- press on built ground selects the TILE, single building or stacked alike; the
-- Building rung comes by the repeat-click cycle (BATTLE > UNIT > BUILDING >
-- TILE, the first press seeding it at the TILE). So on the single-building tile
-- the first press is the tile and the repeat press is the next live rung - the
-- building, when no unit stands there and no battle is fought (the gallery is
-- staged on the player's own quiet ground; `single_next` below reads which).
local function unit_on(col, row)
    for _, u in ipairs(verify.units()) do
        if u.col == col and u.row == row then return true end
    end
    return false
end
local single_next = unit_on(g.single_col, g.single_row) and "unit" or "building"
verify.center_tile(g.single_col, g.single_row, 10)
verify.frames(2)
verify.click_tile(g.single_col, g.single_row)
verify.frames(2)
verify.expect(verify.pointer_target().selection_kind == "tile",
              "a press on a single-building tile selects the tile (got "
              .. verify.pointer_target().selection_kind .. ")")
local sp = verify.tile_screen(g.single_col, g.single_row)
verify.click(sp.x, sp.y)
verify.frames(2)
verify.expect(verify.pointer_target().selection_kind == single_next,
              "the repeat press on the single-building tile advances to the " .. single_next
              .. " rung (got " .. verify.pointer_target().selection_kind .. ")")
verify.center_tile(g.stack_col, g.stack_row, 10)
verify.frames(2)
verify.click_tile(g.stack_col, g.stack_row)
verify.frames(3)
verify.expect(verify.pointer_target().selection_kind == "tile",
              "a press on a stacked tile selects the tile (hit zone kept)")
-- The Selection band's neighbourhood view shows the baked ground.
verify.frames(3)
verify.capture("structures_neighbourhood")
verify.clear_selection()

-- The PRESS AREA (F34; SELECTION.md § Multi-building tiles): a press resolves
-- to the hex it falls in - not just at the centre but OFF-centre, on the tilted
-- rung (zoom 10) where the press must resolve in ground space as hover does, and
-- on the flat play rung (zoom 5). Presses at about +-0.6 drawn radius left/right
-- and up/down (the vertical offset rides the camera squash). Every first press
-- selects the TILE; on the single-building tile a REPEAT press at the same point
-- must then reach the building rung, which it can only do if both presses
-- resolved to that very hex (the cycle advances only on the tile it anchored).
-- Single and stacked presses ALTERNATE, so each first press is a first press
-- and not a cycle step from the previous one.
local function press_at(col, row, dx, dy, repeat_press)
    local p = verify.tile_screen(col, row)   -- centres the tile; returns its screen point
    if not p.ok then return "unresolved", "unresolved" end
    local s = verify.ground_stats()
    local r = s.draw_r
    local sy = (s.sy and s.sy > 0) and s.sy or 1
    verify.clear_selection()
    verify.click(p.x + dx * r, p.y + dy * r * sy)
    verify.frames(2)
    local first = verify.pointer_target().selection_kind
    local second = nil
    if repeat_press then
        verify.click(p.x + dx * r, p.y + dy * r * sy)
        verify.frames(2)
        second = verify.pointer_target().selection_kind
    end
    return first, second
end
local offsets = { { 0.6, 0 }, { -0.6, 0 }, { 0, 0.6 }, { 0, -0.6 } }
for _, z in ipairs({ 10, 5 }) do
    verify.center_tile(g.single_col, g.single_row, z)
    verify.frames(2)
    for _, o in ipairs(offsets) do
        local ks, ks2 = press_at(g.single_col, g.single_row, o[1], o[2], true)
        local kt = press_at(g.stack_col, g.stack_row, o[1], o[2], false)
        print(string.format("PRESS zoom %d offset (%+.1f, %+.1f) r: single -> %s then %s, stacked -> %s",
                            z, o[1], o[2], ks, tostring(ks2), kt))
        verify.expect(ks == "tile" and ks2 == single_next, string.format(
            "zoom %d: an off-centre press (%+.1f, %+.1f) r on a single-building tile selects the tile, "
            .. "and the repeat press there the %s (got %s then %s)",
            z, o[1], o[2], single_next, ks, tostring(ks2)))
        verify.expect(kt == "tile", string.format(
            "zoom %d: an off-centre press (%+.1f, %+.1f) r on a stacked tile selects the tile (got %s)",
            z, o[1], o[2], kt))
    end
end
verify.clear_selection()

verify.set_border_band(true)
