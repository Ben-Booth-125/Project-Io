-- BL-1780 (chrome frame): the one procedural frame - chamfer, bezel, notches, seeded wear,
-- scanlines - and its card form (docs/ui/STYLE.md § 2).
--
-- Turns on the verify-only specimens (a 320x220 and a 700x160 framed window and one card,
-- at fixed UI-px positions) and captures them at the default UI scale and at a second step.
-- Determinism: run twice; chrome_frame_default.png must be byte-identical across runs.
--
-- Run:     ProjectIo --verify scripts/verify/chrome_frame.lua
-- Writes:  screenshots/chrome_frame_default.png, screenshots/chrome_frame_step2.png

verify.window(1280, 720)
verify.goto_surface("home")
verify.chrome_frame_specimen(true)
verify.capture("chrome_frame_default")

verify.ui_scale_step(2)
verify.capture("chrome_frame_step2")
verify.ui_scale_step()

verify.chrome_frame_specimen(false)
print("chrome_frame: PASS specimens captured")
