-- The header's money hovers each graph their own figure (HEADER.md § Contents; Ben, 2026-12-22):
-- the net's tooltip plots the monthly net, the treasury's plots the treasury.
-- Run with: ProjectIo --verify scripts/verify/header_net_hover.lua
-- Captures for a reader: the figures are left-aligned after the strip's edge, so the sweep
-- finds each one by position rather than by name.
verify.econ_step(6)
for i, x in ipairs({ 310, 365, 420, 516 }) do
    verify.hover(x, 36, 3)
    verify.capture("header_hover_" .. i)
end
