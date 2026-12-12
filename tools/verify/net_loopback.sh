#!/usr/bin/env bash
# net_loopback.sh — the loopback proof for host-ordered lockstep (BL-1877, R8).
#
# Two ProjectIo instances on this machine: one `--host <port>`, one
# `--join 127.0.0.1:<port>`, both building the campaign world from the same
# --seed and --draw-seed, play >= TICKS economy ticks with commands from both
# seats (each side's seeded generator, plus time commands from both, plus the
# host's two-on-one-step time pair) and write one state_hash line per session
# step. The joiner also sends --net-probe's forged / truncated / overlong-TIME /
# bad-verb messages at step 3, which the host must refuse without moving a hash.
#
# PASS when: both exit 0; both logs are byte-identical; the last step ran at
# least TICKS economy ticks; entries from BOTH seats appear in the sets; and the
# host refused the probe's four messages.
#
#   bash tools/verify/net_loopback.sh                 # Release exe, seed 0, 100 ticks
#   IO_NET_EXE=build/ProjectIo.exe TICKS=24 bash tools/verify/net_loopback.sh
#   SEED=28 DRAW=5 PORT=47999 bash tools/verify/net_loopback.sh
#
# Run from anywhere; it runs the exe from the repo root (scripts/ resolve there).
# Writes build_gen/net_loopback/<stamp>/{host,join}.{log,out}. Kills only the two
# processes it started, by PID, and only on its own timeout.
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT" || exit 2

EXE="${IO_NET_EXE:-build_rel/ProjectIo.exe}"
PORT="${PORT:-47877}"
SEED="${SEED:-0}"
DRAW="${DRAW:-1877}"
TICKS="${TICKS:-100}"
TIMEOUT_S="${TIMEOUT_S:-5400}"

if [ -n "${CHECK_ONLY:-}" ]; then
    # Re-judge a finished run's folder without playing again (exits are taken as 0).
    OUT="$CHECK_ONLY"; HRC=0; JRC=0
    echo "net_loopback: judging $OUT (CHECK_ONLY)"
else
[ -x "$EXE" ] || { echo "net_loopback: no executable at $EXE"; echo "NET_LOOPBACK FAIL"; exit 2; }

OUT="build_gen/net_loopback/$(date +%Y%m%d-%H%M%S)-s${SEED}"
mkdir -p "$OUT"
echo "net_loopback: $EXE  seed $SEED  draw seed $DRAW  ticks $TICKS  port $PORT  -> $OUT"

"$EXE" --host "$PORT" --net-bind 127.0.0.1 --seed "$SEED" --draw-seed "$DRAW" --net-ticks "$TICKS" \
    --hash-log "$OUT/host.log" > "$OUT/host.out" 2>&1 &
HPID=$!
"$EXE" --join "127.0.0.1:$PORT" --seed "$SEED" --draw-seed "$DRAW" --net-ticks "$TICKS" \
    --hash-log "$OUT/join.log" --net-probe > "$OUT/join.out" 2>&1 &
JPID=$!
echo "net_loopback: host pid $HPID, join pid $JPID"

# A watchdog that kills only these two, by PID, if the run outlives TIMEOUT_S.
# It polls once a second and exits as soon as both are gone, with its output
# detached - a bare `sleep TIMEOUT_S` outlived the run and held a caller's pipe open.
( i=0
  while [ "$i" -lt "$TIMEOUT_S" ]; do
      sleep 1; i=$((i + 1))
      kill -0 "$HPID" 2>/dev/null || kill -0 "$JPID" 2>/dev/null || exit 0
  done
  kill "$HPID" "$JPID" 2>/dev/null; echo "net_loopback: TIMEOUT" >> "$OUT/watchdog.txt" ) >/dev/null 2>&1 &
WPID=$!

wait "$JPID"; JRC=$?
wait "$HPID"; HRC=$?
kill "$WPID" 2>/dev/null
fi

echo "net_loopback: host exit $HRC, join exit $JRC"
FAIL=0
[ "$HRC" = "0" ] || { echo "  FAIL host exit $HRC"; FAIL=1; }
[ "$JRC" = "0" ] || { echo "  FAIL join exit $JRC"; FAIL=1; }
[ -s "$OUT/host.log" ] && [ -s "$OUT/join.log" ] || { echo "  FAIL a hash log is missing"; FAIL=1; }

if [ "$FAIL" = "0" ]; then
    HL=$(grep -c '^step ' "$OUT/host.log"); JL=$(grep -c '^step ' "$OUT/join.log")
    LAST_ECON=$(grep '^step ' "$OUT/host.log" | tail -1 | awk '{print $4}')
    HOST_E=$(awk '/^step /{for(i=1;i<=NF;i++) if($i=="host") s+=$(i+1)} END{print s+0}' "$OUT/host.log")
    OTHER_E=$(awk '/^step /{for(i=1;i<=NF;i++) if($i=="other") s+=$(i+1)} END{print s+0}' "$OUT/host.log")
    PAUSED=$(awk '/^step /{for(i=1;i<=NF;i++) if($i=="paused" && $(i+1)=="1") n++} END{print n+0}' "$OUT/host.log")
    echo "  steps: host $HL, join $JL; last econ $LAST_ECON; entries host-seat $HOST_E, other-seat $OTHER_E; paused steps $PAUSED"
    if cmp -s "$OUT/host.log" "$OUT/join.log"; then
        echo "  hash logs IDENTICAL ($(sha256sum "$OUT/host.log" | cut -c1-16))"
    else
        echo "  FAIL hash logs DIFFER; first difference:"
        diff "$OUT/host.log" "$OUT/join.log" | head -4
        FAIL=1
    fi
    [ "${LAST_ECON:-0}" -ge "$TICKS" ] || { echo "  FAIL only $LAST_ECON econ ticks"; FAIL=1; }
    [ "$HOST_E" -gt 0 ] && [ "$OTHER_E" -gt 0 ] || { echo "  FAIL entries from only one seat"; FAIL=1; }
    # The probe's own refusals, by reason: one forged actor, three malformed
    # (truncated command, overlong TIME, bad verb), and nothing else refused.
    SUMMARY=$(grep '^\[net\] host: .* econ ticks in' "$OUT/host.out" | head -1)
    REFUSED=$(echo "$SUMMARY" | sed -n 's/.*; refused \([0-9]*\) .*/\1/p')
    FORGED=$(echo "$SUMMARY" | sed -n 's/.*forged_actor \([0-9]*\).*/\1/p')
    MALFORMED=$(echo "$SUMMARY" | sed -n 's/.*malformed \([0-9]*\).*/\1/p')
    grep -h '^\[net\]' "$OUT/host.out" "$OUT/join.out" | grep 'econ ticks in\|seated as\|welcomed\|probe' | sed 's/^/  /'
    if [ "${FORGED:-x}" != "1" ] || [ "${MALFORMED:-x}" != "3" ] || [ "${REFUSED:-x}" != "4" ]; then
        echo "  FAIL probe refusals: forged_actor ${FORGED:-?} (want 1), malformed ${MALFORMED:-?} (want 3), total ${REFUSED:-?} (want 4)"
        FAIL=1
    fi
fi

if [ "$FAIL" = "0" ]; then echo "NET_LOOPBACK PASS"; exit 0; fi
echo "NET_LOOPBACK FAIL (see $OUT)"
exit 1
