-- The seat as a reproducible game act (BL-1076, BL-1281; BL-1876: the seat is
-- DRAWN AT RANDOM and the nation selection screen is retired -- STARTUP.md
-- § The seat, Ben 2026-12-11: "Always random, pick screen retired").
--
--   ProjectIo --verify scripts/verify/seat_pick.lua
--
-- WHAT IT PROVES.
--   S1  the ranking offers the MAJORS, one row each, and no screen opens: the
--       verify API's screen read never names a seat screen;
--   S2  take_seat -- the seam a drawn seat, `--seat` and an agent all go
--       through -- seats the named major; a major whose ground the floor
--       MARKED is a legal seat;
--   S3  (seed, seat) REPRODUCES THE STATE: the same world and the same seat
--       give the same player and the same state hash; a different seat gives a
--       DIFFERENT state hash (the hash folds the seat, BL-1082);
--   S4  the seat is validated as an untrusted input: an id that names nothing,
--       a negative or fractional id, a corporation id and a MINOR nation are all
--       refused and move nothing;
--   S5  the DRAW is a pure function of (ranking, draw seed): drawing draw seed 0
--       twice names the same major. (Its SPREAD -- at least two majors over 16
--       draw seeds -- needs a searched world; the verify world is never searched,
--       so every major reads zero and the draw lands on the first-ranked one.
--       quick_start.lua asserts the spread on a real cold build.)
--
-- Determinism: measured in frames, never in sleeps.

verify.window(1920, 1080)

-- S1 -------------------------------------------------------------------------
local n, clear, player0 = verify.seat_rank()
local hash0 = verify.state_hash()
verify.expect(n >= 2, "the ranking offers the majors, one row each (" .. n .. " rows)")
verify.expect(clear <= n, "the floor counts at most every row (" .. clear .. " of " .. n .. ")")
verify.expect(verify.screen() ~= "choosing_seat", "no seat screen: the screen read is " .. verify.screen())
verify.expect(verify.show_seat_screen == nil and verify.seat_confirm == nil,
              "the retired screen's bindings are gone (no show_seat_screen, no seat_confirm)")

-- S2 -------------------------------------------------------------------------
local last = n - 1
local picked, marked = verify.seat_candidate(last)
local r = verify.take_seat(picked)
verify.frames(2)
verify.expect(r == "applied", "take_seat seats the named major (" .. r .. ")")
verify.expect(select(3, verify.seat_rank()) == picked,
              "the player is the named nation (" .. picked .. ")")
local _, kind = verify.seat_draw()
verify.expect(kind == "pinned", "a named seat is recorded as named, not drawn (" .. kind .. ")")
if marked then
  print("[seat_pick] S2 seated a major the floor MARKED -- and it seated")
end
verify.capture("seat_03_after_take_seat")

-- S3 -------------------------------------------------------------------------
-- The same world, rebuilt from its seed, and the same seat: the same state.
-- A nation id belongs to the world that generated it, so the seat is re-read
-- off each rebuilt world's own ranking, and the two must agree as the two
-- hashes must.
local seed = 1
local function seat_on_rebuilt(s)
    verify.new_world(s)
    local rows = verify.seat_rank()
    local nation = verify.seat_candidate(rows - 1)
    local res = verify.take_seat(nation)
    return nation, res, verify.state_hash()
end
local pick_a, a, hash_a = seat_on_rebuilt(seed)
local pick_b, b, hash_b = seat_on_rebuilt(seed)
verify.expect(a == "applied" and b == "applied", "the seat applies on the rebuilt world")
verify.expect(pick_a == pick_b, "the rebuilt world ranks the same last major ("
                                .. pick_a .. " == " .. pick_b .. ")")
verify.expect(hash_a == hash_b, "(seed, seat) reproduces the state: " .. hash_a .. " == " .. hash_b)
print("[seat_pick] seed " .. seed .. " seat " .. pick_a .. " state_hash " .. hash_a)

local other = verify.seat_candidate(0)
if other == pick_b then other = verify.seat_candidate(1) end
verify.new_world(seed)
local c = verify.take_seat(other)
verify.expect(c == "applied", "a different seat applies")
local hash_c = verify.state_hash()
verify.expect(other ~= pick_b and hash_c ~= hash_b,
              "a different seat is a different state, from the hash alone: "
              .. hash_c .. " ~= " .. hash_b)

-- S4 -------------------------------------------------------------------------
local before   = verify.state_hash()
local p_before = select(3, verify.seat_rank())
verify.expect(verify.take_seat(4000000000) ~= "applied", "an id naming nothing is refused")
verify.expect(verify.take_seat(-5) == "rejected_invalid", "a negative id is refused")
verify.expect(verify.take_seat(1.5) == "rejected_invalid", "a fractional id is refused")
local bg = verify.seat_background_firm()
if bg > 0 then
  verify.expect(verify.take_seat(bg) == "rejected_invalid", "a corporation id is refused")
end
local minor = verify.seat_minor_nation()
if minor > 0 then
  verify.expect(verify.take_seat(minor) == "rejected_invalid", "a minor nation is refused (" .. minor .. ")")
else
  print("[seat_pick] S4 this world holds no minor nation to offer")
end
verify.expect(verify.state_hash() == before, "every refusal moved nothing")
verify.expect(select(3, verify.seat_rank()) == p_before, "every refusal left the player")

-- S5 -------------------------------------------------------------------------
local distinct, first, again, from = verify.seat_draws(16)
verify.expect(again, "the same ranking and draw seed draw the same major (" .. first .. ")")
verify.expect(distinct >= 1 and first > 0, "the draw names a major (" .. distinct .. " distinct over 16 seeds, "
              .. "ranking read from the " .. from .. ")")
print("[seat_pick] S5 " .. distinct .. " distinct majors over 16 draw seeds on the unsearched verify world")
