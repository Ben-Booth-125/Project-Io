-- Verify the Military ledger's Goods tab (BL-1868; docs/ui/ledgers/military.md § Goods;
-- docs/economy/MARKETS.md § The one held stock).
--
-- 1. Rail slot 7 opens the Military ledger; the Goods tab is drawn as its fourth tab.
-- 2. A press on Goods (at the point the ledger published) shows the player's own SHQ, at
--    its capital, with one row per military good (ten).
-- 2a. The player's SHQ opens unset, so the Army supplies not set alert stands; a press on
--    Auto sets every good the army draws and the alert leaves (Ben, 2026-12-19).
-- 3. The toggle rule: re-pressing the active Goods tab closes the ledger.
--
-- The tab shows the viewing nation's SHQ only; the read reports counts and the tab's
-- position, never a stockpile figure, so no rival's SHQ is reachable from here.

-- The --verify world is not built through finish_campaign_world and starts unstepped: one
-- economy step stands the SHQs (sync_shqs); the player's opens with no settings.
verify.econ_step(1)
verify.goto_surface("home")
verify.clear_selection()
verify.set_overlay("none")
verify.mouse(-1, -1)
verify.frames(3)

local function fail(msg) verify.expect(false, "military_goods: " .. msg) end
local function ok(msg)   verify.expect(true, "military_goods: " .. msg) end
local function open_panel() return verify.pointer_target().open_panel end

local sx, sy = verify.nav_slot(7)
assert(sx, "rail slot 7 was not drawn")
verify.click(sx, sy)
verify.mouse(-1, -1)
verify.frames(3)
if open_panel() == "military" then ok("slot 7 opens the Military ledger") else
    fail("slot 7 opened '" .. tostring(open_panel()) .. "', not military") end

local led = verify.military_ledger()
if led.tab_goods_x == nil or led.tab_goods_x < 0 then
    fail("the Goods tab was not drawn")
else
    ok("the Goods tab is drawn")
    verify.click(led.tab_goods_x, led.tab_goods_y)
    verify.mouse(-1, -1)
    verify.frames(3)
    led = verify.military_ledger()
    if led.view == 3 then ok("pressing Goods shows the Goods view") else
        fail("pressing Goods left view " .. tostring(led.view)) end
    print(string.format("military_goods: %d SHQ shown, %d good rows drawn", led.shq_count, led.goods_rows))
    if led.shq_count >= 1 then ok("the player's SHQ is shown") else
        fail("no SHQ shown: the capital should stand one") end
    if led.goods_rows == 10 then ok("the table draws the ten military goods") else
        fail("the table drew " .. tostring(led.goods_rows) .. " rows, not 10") end
    local function supplies_alert()
        for _, a in ipairs(verify.alerts()) do
            if a.text == "Army supplies not set" then return true end
        end
        return false
    end
    if supplies_alert() then ok("the alert stands while the army's goods are unset") else
        fail("no 'Army supplies not set' alert on an unset SHQ") end
    verify.capture("military_goods_unset")
    if led.auto_x == nil or led.auto_x < 0 then fail("the Auto press was not drawn") else
        verify.click(led.auto_x, led.auto_y)
        verify.mouse(-1, -1)
        verify.frames(20) -- the strip re-reads a few times a second
        if not supplies_alert() then ok("Auto sets every good and the alert leaves") else
            fail("the alert stands after Auto") end
    end
    verify.capture("military_goods_tab")

    -- 3. The toggle rule: the active tab closes the ledger.
    verify.click(led.tab_goods_x, led.tab_goods_y)
    verify.mouse(-1, -1)
    verify.frames(3)
    if open_panel() ~= "military" then ok("re-pressing the active Goods tab closes the ledger") else
        fail("re-pressing the active Goods tab left the ledger open") end
end
