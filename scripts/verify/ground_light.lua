-- The 3D ground's light and edges (RENDERING.md § The 3D ground, "Sky light and contact
-- shade", "Smooth edges and soft highlights", "Haze and cloud shade").
--
-- What to look for at the two closest rungs: south and east walls distinct from their roofs;
-- no tree black against its canopy; a slope away from the sun dim and cool, not black; roof,
-- tree and road edges smooth; far ground hazed. At rung 2 the towns must still read as dark
-- roofs on a pale pad, not blank discs; at rung 0 the flat map must carry no haze or shade.
--
-- And ("Forests are massed trees", "Towns have streets, lots and windows"): a wood's floor
-- hidden under crowns, its edge ragged; no tree on water, a road or a farm's fields; borders
-- unbroken across a wood; a town's outline its own blocks, not a disc; window rows on walls.
--
-- And ("Water lies level", "Water moves in its own light", "Steep ground is bare rock"): the
-- sea one flat sheet, shelving from pale at the shore with no hex steps in it, and calm: no
-- stripes, no grid, bluer far out, smoother in a lee; land rising out
-- of it along the painted shore, sheer where it is rock; surf on the shore and none up a
-- cliff; a sea lane, a bridge and a border still plain on the water; rock, not streaks, on a
-- steep face.
--
-- Run: ProjectIo --verify scripts/verify/ground_light.lua

local kMinZoom = 1.06875 -- body_surface_canvas.cpp kMinZoom

verify.window(1720, 1080)
verify.clear_selection()
verify.goto_surface("home")
verify.set_overlay("none")

local aims = {
    { "town",     43, 24 },
    { "mountain", 232, 85 },
    { "shore",    10, 25 },
    { "forest",   38, 29 },
    { "cliff",    202, 94 },
    { "strait",   251, 57 },
}
for _, a in ipairs(aims) do
    for k = 3, 4 do
        verify.center_tile(a[2], a[3], kMinZoom * (2 ^ k))
        verify.frames(3)
        verify.capture(string.format("ground_light_%s_rung%d", a[1], k))
    end
end
for _, k in ipairs({ 0, 2 }) do
    verify.center_tile(232, 85, kMinZoom * (2 ^ k))
    verify.frames(3)
    verify.capture(string.format("ground_light_far_rung%d", k))
end

-- A lens is draped over the finished frame: its colour must lie on solids and ground alike.
verify.set_overlay("nations")
verify.center_tile(43, 24, kMinZoom * 16)
verify.frames(3)
verify.capture("ground_light_lens")
verify.set_overlay("none")
