-- Verify the research canvases' terraced basin (BL-1784, docs/ui/STYLE.md § 6): each cost
-- ring a flat plate a step lighter than the one outside it, with a lit lip and a shadow
-- line, and every link drawn into a dark groove.
--
-- Captures (screenshots/):
--   tech_basin_dg        the Digitisation ring at the default fit: four concentric plates,
--                        the core lightest, each node ring on its own plate.
--   tech_basin_es        the Early Space tree, past the gate, on the same ring (Ben,
--                        2026-12-10): four concentric plates, three branch wedges, each
--                        node ring on its own plate.
--   tech_basin_es_card   the tech card (BL-1783) on an Early Space node, over the basin.
--
-- The verify API has no wheel input, so the zoomed-in view is not captured here; the
-- zoom path is the same transform the nodes use (centre + r * k).

local function away() verify.hover(20, 20, 2) end

verify.window(1920, 1080)
verify.frames(2)
verify.show_panel("tech_tree", true)
verify.frames(3)
verify.expect(verify.tech_tree_age().age == 0, "the panel opens on the Digitisation ring")
local x, y = verify.tech_tree_node("DG-PR-EX-T1")
verify.expect(x ~= nil and x >= 0, "the ring drew its nodes over the basin")
away()
verify.capture("tech_basin_dg")

local fx = verify.space_ledger_fixture()
verify.expect(fx.ok, "the space fixture staged the gate")
verify.frames(2)
local a = verify.tech_tree_age()
verify.click(a.es_x, a.es_y)
verify.frames(3)
verify.expect(verify.tech_tree_age().age == 1, "the Early Space tab switched the canvas")
x, y = verify.tech_tree_node("ES-PR-IP-T1")
verify.expect(x ~= nil and x >= 0, "the Early Space tree drew its nodes over the basin")
away()
verify.capture("tech_basin_es")

-- The tech card on an Early Space node (BL-1783, STYLE.md § 7): the same head as the
-- Digitisation card - ID plate and tier marks, tree glyph, RP cost, advantage rows,
-- unlocks - read off the Early Space tables.
x, y = verify.tech_tree_node("ES-PR-IP-T1")
verify.hover(x, y, 40)
verify.capture("tech_basin_es_card")
