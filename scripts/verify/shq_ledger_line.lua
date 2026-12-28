-- The nation ledger's Balance card names what the SHQs bought (Ben, 2026-12-23: "Military goods").
-- Auto-supply the player's SHQ, step a month at a time until it buys, and check the card: the
-- segment is there, the column still totals, and earnings less expenses is still the net.
verify.window(1920, 1080)
verify.econ_step(1) -- the --verify world stands its SHQs on the first step
verify.goto_surface("home")
verify.clear_selection()
verify.mouse(-1, -1)
verify.frames(3)
local sx, sy = verify.nav_slot(7)
verify.click(sx, sy)
verify.mouse(-1, -1)
verify.frames(3)
local led = verify.military_ledger()
verify.click(led.tab_goods_x, led.tab_goods_y)
verify.mouse(-1, -1)
verify.frames(3)
led = verify.military_ledger()
verify.click(led.auto_x, led.auto_y)
verify.mouse(-1, -1)
verify.frames(3)
local goods, card = nil, nil
for month = 1, 6 do
    verify.econ_step(1)
    card = verify.corp_balance_card()
    goods = nil
    for _, seg in ipairs(card.expenses) do
        if seg.label == "Military goods" then goods = seg.value end
    end
    print(string.format("shq_ledger_line: month %d Military goods %s", month, tostring(goods)))
    if goods then break end
end
verify.expect(goods ~= nil and goods > 0, "an SHQ that bought shows a Military goods segment")
local out, came = 0, 0
for _, seg in ipairs(card.expenses) do
    print("  ", seg.label, seg.value)
    verify.expect(seg.value > 0, "a drawn segment is positive: " .. seg.label)
    out = out + seg.value
end
for _, seg in ipairs(card.earnings) do came = came + seg.value end
verify.expect(math.abs((came - out) - card.net) < 0.05, "earnings less expenses is the printed net")
verify.show_panel("military", false)
verify.mouse(-1, -1)
verify.show_panel("corporation", true)
verify.fold()
verify.frames(3)
verify.capture("shq_ledger_line")
verify.hover(145, 156, 3)
verify.capture("shq_ledger_line_hover")
