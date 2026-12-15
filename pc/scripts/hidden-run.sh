#!/bin/bash
# A scripted, hidden run of the PC build: no focus taken, screenshots at set seconds, killed after a time limit.
# Runs through experiments/lock.sh (one build or game at a time on this machine).
# Usage: scripts/hidden-run.sh <seconds> [shot seconds, e.g. 10,20,40] [extra env assignments...]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SECONDS_LIMIT="${1:-60}"
SHOTS="${2:-10,20,40}"
shift 2 || shift $#
GAME="$HOME/Library/Application Support/Steam/steamapps/common/METAL GEAR RISING REVENGEANCE"
OUT="$ROOT/build/runs/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"
echo "run folder: $OUT"
run() {
    env RT_BACKGROUND=1 RT_LOG_STDERR=1 RT_SHOT_DIR="$OUT" RT_SHOT_AT="$SHOTS" "$@" \
        "$ROOT/build/MGRPC" "$GAME" --image "$ROOT/orig.exe" > "$OUT/log.txt" 2>&1 &
    local pid=$!
    local waited=0
    while kill -0 "$pid" 2>/dev/null && [ "$waited" -lt "$SECONDS_LIMIT" ]; do
        sleep 1
        waited=$((waited + 1))
    done
    if kill -0 "$pid" 2>/dev/null; then
        kill "$pid"
        echo "stopped after ${SECONDS_LIMIT}s"
    else
        wait "$pid" && echo "exited 0" || echo "exited with $?"
    fi
}
export -f run
"$ROOT/../experiments/lock.sh" bash -c "$(declare -f run); ROOT='$ROOT' GAME='$GAME' OUT='$OUT' SHOTS='$SHOTS' SECONDS_LIMIT='$SECONDS_LIMIT' run $*"
tail -n 40 "$OUT/log.txt"
ls "$OUT"
