#!/bin/bash
# Boot -> gameplay, then 12s `sample` + GPU utilization. Usage: profile.sh <tag> [run.sh args]
# Focus-free scripted run (see bench.sh). PROFILE_DELAY seconds after launch (default 150, long
# enough to be walking in gameplay) the game it started is sampled; no other mgr is touched.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BENCH_PREFIX=profile
. "$ROOT/scripts/bench-lib.sh"
TAG="$1"; shift
P="$ROOT/private/prof"
mkdir -p "$P"
start_run "$TAG" 9000 "$@"
sleep "${PROFILE_DELAY:-150}"
PID=$(mgr_pid)
if [ -z "$PID" ]; then
  echo "profile.sh: the game is not running (see $OUT)" >&2
  exit 1
fi
(for _ in $(seq 12); do ioreg -r -d 1 -c IOAccelerator -w0 | grep -oE '"Device Utilization %"=[0-9]+' | head -1 | cut -d= -f2; sleep 1; done > "$P/gpu-util-$TAG.txt") &
GPU_JOB=$!
sample "$PID" 12 -file "$P/sample-$TAG.txt" >/dev/null 2>&1
wait "$GPU_JOB"
stop_run
echo "GPU util: $(tr '\n' ' ' < "$P/gpu-util-$TAG.txt")"
python3 -I "$ROOT/tools/analysis/fps_summary.py" "$OUT"
python3 -I "$ROOT/tools/analysis/thread_busy.py" "$P/sample-$TAG.txt"
