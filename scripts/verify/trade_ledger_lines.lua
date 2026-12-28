-- The nation ledger's Balance card draws trade as ONE segment (Ben, 2026-12-28): Trade profit on the
-- earnings bar in a month trade made money, Trade losses on the expenses bar in a month it lost it,
-- never both, and no separate sales, purchases or tariffs-paid segment. Month by month, check that.
verify.window(1920, 1080)
verify.goto_surface("home")
verify.clear_selection()
verify.mouse(-1, -1)
local function seg(list, label)
    for _, s in ipairs(list) do
        if s.label == label then return s.value end
    end
end
-- The seat opens with no trade building: give it a Marketplace at the body's busiest market.
verify.econ_step(6)
verify.show_panel("market", true)
verify.panel_view("market", 1)
verify.frames(2)
local best, rows = nil, -1
for _, m in ipairs(verify.markets_on_body(verify.trades_market().body)) do
    local n = verify.exchange_ring_span(m).rows_here
    if n > rows then best, rows = m, n end
end
verify.expect(verify.grant_marketplace(best) ~= 0, "fixture: the player holds a Marketplace")
verify.show_panel("market", false)
local card
local saw_profit, saw_loss, wrong, off = false, false, 0, 0
local function check_card()
    card = verify.corp_balance_card()
    local up, down = seg(card.earnings, "Trade profit"), seg(card.expenses, "Trade losses")
    if up and down then wrong = wrong + 1 end
    for _, old in ipairs({ "Trade sales", "Trade purchases" }) do
        if seg(card.earnings, old) or seg(card.expenses, old) then wrong = wrong + 1 end
    end
    if seg(card.expenses, "Tariffs") then wrong = wrong + 1 end
    local out, came = 0, 0
    for _, e in ipairs(card.earnings) do came = came + e.value end
    for _, e in ipairs(card.expenses) do out = out + e.value end
    if math.abs((came - out) - card.net) >= 0.05 then off = off + 1 end
    return up, down
end
for month = 1, 36 do
    verify.econ_step(1)
    local up, down = check_card()
    if down and not saw_loss then
        saw_loss = true
        verify.show_panel("corporation", true); verify.fold(); verify.frames(3)
        verify.capture("trade_ledger_losses")
        verify.show_panel("corporation", false)
    end
    saw_profit = saw_profit or up ~= nil
    if saw_profit and saw_loss and up then break end
end
for _, e in ipairs(card.earnings) do print("  +", e.label, e.value) end
for _, e in ipairs(card.expenses) do print("  -", e.label, e.value) end
verify.expect(saw_loss, "a month of buying ahead of landings shows Trade losses")
verify.expect(saw_profit, "a month trade made money shows Trade profit")
verify.expect(wrong == 0, "trade is one segment every month (" .. wrong .. " wrong)")
verify.expect(off == 0, "earnings less expenses is the printed net every month (" .. off .. " off)")
verify.show_panel("corporation", true)
verify.fold()
verify.frames(3)
verify.capture("trade_ledger_lines")
-- The axis tops out at a round figure, so the bars are aimed at by the scale they are drawn to
-- (150 across 212 px in the ledger's fixed column): the capture shows which segment answered.
local at = 101
for _, s in ipairs(card.expenses) do
    local w = s.value * 212 / 150
    if s.label == "Haulage" then
        verify.hover(math.floor(at + w / 2), 156, 3)
        verify.capture("trade_ledger_lines_haulage")
    end
    at = at + w
end
