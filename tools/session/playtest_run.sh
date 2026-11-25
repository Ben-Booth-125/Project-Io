#!/usr/bin/env bash
# tools/session/playtest_run.sh - BL-1747 (virtual playtest recorder).
#
# Runs `--spectate-headless` on the Release build over the sixteen library
# seeds (or the seeds given), JOBS at a time, then pools them.
#
#   bash tools/session/playtest_run.sh <label> [until_year] [jobs] [seed ...]
#
# Output: playtest_runs/<label>/run_<seed>.json, log_<seed>.txt, pool.json.
# Holds the PC awake while the run.lock file exists (tools/session/keepawake.ps1).
# Rebuild build_rel first: this runs whatever exe is there.
set -u
cd "$(dirname "$0")/../.."
label=${1:?label}; until=${2:-2040}; jobs=${3:-8}; shift $(( $# < 3 ? $# : 3 ))
seeds=("$@")
if [ ${#seeds[@]} -eq 0 ]; then
    seeds=($(node -e 'console.log(require("./docs/generation/seed_library.json").seeds.map(s=>s.seed).join(" "))'))
fi
out="playtest_runs/$label"
mkdir -p "$out"
lock="$PWD/$out/run.lock"; : > "$lock"
powershell -NoProfile -ExecutionPolicy Bypass -File tools/session/keepawake.ps1 -WhileFile "$(cygpath -w "$lock" 2>/dev/null || echo "$lock")" > "$out/keepawake.log" 2>&1 &
echo "[playtest] ${#seeds[@]} seeds to $until, $jobs at a time -> $out ($(stat -c %y build_rel/ProjectIo.exe))"
run_one() {
    local s=$1
    (cd build_rel && ./ProjectIo.exe --spectate-headless --until "$until" --seed "$s" --out "../$out" > "../$out/log_$s.txt" 2>&1)
    echo "[playtest] seed $s exit $? $(grep -o 'reached.*' "$out/log_$s.txt" | head -1)"
}
hold=$!
pids=()
for s in "${seeds[@]}"; do
    run_one "$s" &
    pids+=($!)
    # Throttle on our runs only: a bare `wait` would also wait on the holder.
    while [ "$(jobs -rp | grep -vx "$hold" | wc -l)" -ge "$jobs" ]; do sleep 5; done
done
for p in "${pids[@]}"; do wait "$p"; done
rm -f "$lock"
node tools/session/playtest_pool.js "$out"
