-- BL-1225 (every lens on strip): every built lens sits in at least one rung row
-- of the minimap strip and carries its OWN glyph (Ben, 2026-10-07; LENSES.md
-- § The strip rotates with the rung).
--
-- Captures the strip at each of the three rungs, with each of the four new
-- glyphs (Company, Trade flow at Planetary; Supply routes, Survey at Solar) shown
-- once ACTIVE, so the highlighted cell names which glyph is which. The "zoomed"
-- reads are crops of these frames taken by eye: capture() is full-frame only.
--
-- The rung is changed by the ascend command — goto_surface resolves a body name
-- and always lands on Planetary (see lens_strip_and_fields.lua § 4).
--
-- Run with: ProjectIo --verify scripts/verify/lens_strip_glyphs.lua

verify.goto_surface("home")
verify.clear_selection()

-- Planetary: ten glyphs. Plain first, then each new glyph active.
verify.set_overlay("none")
verify.frames(2)
verify.capture("lens_glyphs_planetary")

-- BL-1406: the Corporation and Company lenses retired with the firms; "who owns
-- what" is the Nations lens (LENSES.md § Corporation and Company lenses - retired).
verify.set_overlay("nations")
verify.frames(2)
verify.expect(verify.overlay_name() == "nations", "Nations lens armed")
verify.capture("lens_glyphs_planetary_nations")
-- A retired lens name arms nothing (the slot is kept only for old saves).
verify.set_overlay("corporation")
verify.frames(1)
verify.expect(verify.overlay_name() == "none", "the retired Corporation lens arms nothing")

verify.set_overlay("trade_flow")
verify.frames(2)
verify.expect(verify.overlay_name() == "trade_flow", "Trade flow lens armed")
verify.capture("lens_glyphs_planetary_trade_flow")

-- Circumplanetary: Supply routes, Survey (BL-1808, space lens roster).
verify.set_overlay("none")
verify.command("ascend")
verify.frames(3)
verify.capture("lens_glyphs_circumplanetary")

-- Solar: Supply routes, Survey (BL-1808).
verify.command("ascend")
verify.frames(3)
verify.capture("lens_glyphs_solar")

verify.set_overlay("supply")
verify.frames(2)
verify.capture("lens_glyphs_solar_supply")

verify.set_overlay("survey")
verify.frames(2)
verify.capture("lens_glyphs_solar_survey")
