#!/usr/bin/env bash
# net_loopback.sh — the loopback proof for host-ordered lockstep (BL-1902, R8)
# and for the snapshot join and the resync (BL-1878, R9-R11).
#
# Two ProjectIo instances on this machine: one `--host <port>`, one
# `--join 127.0.0.1:<port>`. The host builds the campaign world from --seed and
# --draw-seed; the joiner builds none and takes the host's snapshot. They
# play >= TICKS economy ticks with commands from both
# seats (each side's seeded generator, plus time commands from both, plus the
# host's two-on-one-step time pair) and write one state_hash line per session
# step. The joiner also sends --net-probe's forged / truncated / overlong-TIME /
# bad-verb messages at step 3, which the host must refuse without moving a hash.
#
# PASS when: both exit 0; the joiner's step lines agree with the host's for every
# step both played, apart from the diverged span a resync replaces (a step the
# joiner replayed is judged by its LAST line); the last step ran at least TICKS economy ticks; entries from BOTH
# seats appear in the sets; and the host refused the probe's four messages.
#   SOLO=N      the host plays N steps alone first: the client joins LATE, at
#               boundary N, and its first step line must be step N (R9).
#   DESYNC_AT=S the joiner diverges once at step S (verify-only): the host must
#               name step S, the joiner must resync, its line for step S must
#               differ from the host's, and the desync folder must hold both
#               snapshots and a report (R10, R11). The resync reloads the host's
#               boundary B (at or a few steps past S, NR-1407) and replays from
#               B+1, so the joiner's lines for S..B are its diverged ones and are
#               left out of the agreement check; every step from B+1 must agree.
# With neither, the two logs' step lines must be identical outright (R8).
#
#   bash tools/verify/net_loopback.sh                 # Release exe, seed 0, 100 ticks
#   IO_NET_EXE=build/ProjectIo.exe TICKS=24 bash tools/verify/net_loopback.sh
#   SOLO=10 DESYNC_AT=25 TICKS=40 bash tools/verify/net_loopback.sh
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
SOLO="${SOLO:-0}"
DESYNC_AT="${DESYNC_AT:-}"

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
    --net-solo-steps "$SOLO" --hash-log "$OUT/host.log" > "$OUT/host.out" 2>&1 &
HPID=$!
DESYNC_ARGS=""
[ -n "$DESYNC_AT" ] && DESYNC_ARGS="--net-desync-at $DESYNC_AT"
# shellcheck disable=SC2086
"$EXE" --join "127.0.0.1:$PORT" --seed "$SEED" --net-ticks "$TICKS" $DESYNC_ARGS \
    --net-desync-dir "$OUT/desync" --hash-log "$OUT/join.log" --net-probe > "$OUT/join.out" 2>&1 &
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
    # The step lines only (the joiner's log also carries its resume lines), the
    # joiner's judged by the LAST line per step, over the steps both played.
    grep '^step ' "$OUT/host.log" > "$OUT/host.steps"
    awk '/^step /{last[$2]=$0} END{for (s in last) print last[s]}' "$OUT/join.log" | sort -k2,2n > "$OUT/join.final"
    HMAX=$(tail -1 "$OUT/host.steps" | awk '{print $2}')
    JMIN=$(head -1 "$OUT/join.final" | awk '{print $2}')
    # The diverged span a resync replaced: S up to the replay's first step.
    XLO=-1; XHI=-1
    if [ -n "$DESYNC_AT" ]; then
        REPLAY=$(sed -n 's/.*replaying from step \([0-9]*\).*/\1/p' "$OUT/join.out" | head -1)
        [ -n "$REPLAY" ] && { XLO="$DESYNC_AT"; XHI=$((REPLAY - 1)); echo "  diverged span replaced by the resync: steps $XLO..$XHI"; }
    fi
    awk -v lo="$JMIN" -v hi="$HMAX" -v xlo="$XLO" -v xhi="$XHI" '$2>=lo && $2<=hi && !($2>=xlo && $2<=xhi)' "$OUT/host.steps" > "$OUT/host.both"
    awk -v hi="$HMAX" -v xlo="$XLO" -v xhi="$XHI" '$2<=hi && !($2>=xlo && $2<=xhi)' "$OUT/join.final" > "$OUT/join.both"
    if [ -s "$OUT/host.both" ] && cmp -s "$OUT/host.both" "$OUT/join.both"; then
        echo "  hash logs AGREE over steps $JMIN..$HMAX ($(wc -l < "$OUT/host.both") steps, $(sha256sum "$OUT/host.both" | cut -c1-16))"
    else
        echo "  FAIL hash logs DIFFER over steps $JMIN..$HMAX; first difference:"
        diff "$OUT/host.both" "$OUT/join.both" | head -4
        FAIL=1
    fi
    if [ "$SOLO" = "0" ] && [ -z "$DESYNC_AT" ]; then
        # R8 as it stood: the joiner played every step, once, exactly as the host.
        grep '^step ' "$OUT/join.log" > "$OUT/join.steps"
        cmp -s "$OUT/host.steps" "$OUT/join.steps" && echo "  step lines IDENTICAL outright" \
            || { echo "  FAIL step lines are not identical outright"; FAIL=1; }
    fi
    if [ "$SOLO" != "0" ]; then
        # R9: the late join takes boundary SOLO and plays from step SOLO.
        if [ "$JMIN" = "$SOLO" ] && grep -q "^resume first_step $SOLO epoch 1 reason join" "$OUT/join.log"; then
            echo "  late join: snapshot of boundary $SOLO, first step $SOLO"
        else
            echo "  FAIL late join: first step $JMIN, want $SOLO"; FAIL=1
        fi
    fi
    if [ -n "$DESYNC_AT" ]; then
        # R10: the host names the injected step; R11: a resync, both snapshots saved.
        grep -q "DESYNC on connection [0-9]* at step $DESYNC_AT " "$OUT/host.out" \
            && echo "  host caught the desync at step $DESYNC_AT" \
            || { echo "  FAIL host did not name step $DESYNC_AT"; FAIL=1; }
        grep -q "RESYNC epoch 2: desync at step $DESYNC_AT" "$OUT/join.out" \
            && echo "  joiner resynced (epoch 2)" || { echo "  FAIL no resync on the joiner"; FAIL=1; }
        FIRST_J=$(awk -v s="$DESYNC_AT" '$1=="step" && $2==s {print; exit}' "$OUT/join.log")
        HOST_S=$(awk -v s="$DESYNC_AT" '$2==s' "$OUT/host.steps")
        [ -n "$FIRST_J" ] && [ "$FIRST_J" != "$HOST_S" ] && echo "  the injected step diverged (its line differs from the host's)" \
            || { echo "  FAIL the injected step did not diverge"; FAIL=1; }
        D=$(ls -d "$OUT"/desync/step"$DESYNC_AT"_epoch2 2>/dev/null)
        if [ -n "$D" ] && [ -s "$D/client.iosv" ] && [ -s "$D/host.iosv" ] && [ -s "$D/report.txt" ]; then
            echo "  desync folder $D: client $(wc -c < "$D/client.iosv") B, host $(wc -c < "$D/host.iosv") B"
        else
            echo "  FAIL no desync folder with both snapshots"; FAIL=1
        fi
    fi
    [ "${LAST_ECON:-0}" -ge "$TICKS" ] || { echo "  FAIL only $LAST_ECON econ ticks"; FAIL=1; }
    [ "$HOST_E" -gt 0 ] && [ "$OTHER_E" -gt 0 ] || { echo "  FAIL entries from only one seat"; FAIL=1; }
    # The probe's own refusals, by reason: one forged actor, three malformed
    # (truncated command, overlong TIME, bad verb), and nothing else refused.
    SUMMARY=$(grep '^\[net\] host: .* econ ticks in' "$OUT/host.out" | head -1)
    REFUSED=$(echo "$SUMMARY" | sed -n 's/.*; refused \([0-9]*\) .*/\1/p')
    FORGED=$(echo "$SUMMARY" | sed -n 's/.*forged_actor \([0-9]*\).*/\1/p')
    MALFORMED=$(echo "$SUMMARY" | sed -n 's/.*malformed \([0-9]*\).*/\1/p')
    grep -h '^\[net\]' "$OUT/host.out" "$OUT/join.out" | grep 'econ ticks in\|seated as\|welcomed\|probe\|snapshot\|DESYNC\|RESYNC\|INJECTED' | sed 's/^/  /'
    if [ "${FORGED:-x}" != "1" ] || [ "${MALFORMED:-x}" != "3" ] || [ "${REFUSED:-x}" != "4" ]; then
        echo "  FAIL probe refusals: forged_actor ${FORGED:-?} (want 1), malformed ${MALFORMED:-?} (want 3), total ${REFUSED:-?} (want 4)"
        FAIL=1
    fi
fi

if [ "$FAIL" = "0" ]; then echo "NET_LOOPBACK PASS"; exit 0; fi
echo "NET_LOOPBACK FAIL (see $OUT)"
exit 1
