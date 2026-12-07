#!/bin/bash
# Boot -> title -> gameplay walk; report fps. Usage: bench.sh <tag> [run.sh args...]
# Focus-free: hidden window and a scripted pad route (src/mgr_test_script.cpp), like
# bench-postfx.sh. Stops only the game it started. Env vars (e.g. MVK_CONFIG_*) pass through.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BENCH_PREFIX=bench
. "$ROOT/scripts/bench-lib.sh"
TAG="$1"; shift
RUN_TIMEOUT=420
start_run "$TAG" 6000 "$@"
for _ in $(seq "$RUN_TIMEOUT"); do kill -0 "$RUN_PID" 2>/dev/null || break; sleep 1; done
stop_run
python3 -I "$ROOT/tools/analysis/fps_summary.py" "$OUT"
