#!/bin/bash
# Run recompiled MGR. Usage: scripts/run.sh [extra cvars...]
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/private/logs" "$ROOT/private/user" "$ROOT/private/cache"
# Timestamp and pid in the name: deleting an old log never reuses a number, concurrent runs never share a file.
LOG="$ROOT/private/logs/run-$(date +%Y%m%d-%H%M%S)-$$.log"
echo "log: $LOG"
# MGR_BUILD_DIR / MGR_GAME_ROOT: run another build (e.g. build-tu4) on another game root.
cd "${MGR_BUILD_DIR:-$ROOT/build}" || { echo "run.sh: no build dir ${MGR_BUILD_DIR:-$ROOT/build}" >&2; exit 1; }
# Native (offline XenosRecomp) pixel shaders; MGR_NATIVE_PS=0 forces Xenia shaders.
export MGR_NATIVE_SHADERS="${MGR_NATIVE_SHADERS:-$ROOT/private/mgr_native_shaders.xrnb}"
# MGR_RUNTIME_DIR (scripts/run-variant.sh): load librexruntimerd.dylib from there.
# Exported here rather than inherited: SIP strips DYLD_* when /bin/bash starts.
if [ -n "${MGR_RUNTIME_DIR:-}" ]; then
  export DYLD_LIBRARY_PATH="$MGR_RUNTIME_DIR"
  echo "runtime override: $MGR_RUNTIME_DIR"
fi
./mgr \
  --gpu_plugin="${MGR_GPU_PLUGIN:-xenos}" \
  --game_data_root="${MGR_GAME_ROOT:-$ROOT/private/game}" \
  --user_data_root="${MGR_USER_DATA_ROOT:-$ROOT/private/user}" \
  --cache_root="${MGR_CACHE_ROOT:-$ROOT/private/cache}" \
  --vulkan_nonblocking_guest_present=true \
  --log_file="$LOG" \
  "$@"
echo "exit: $?" | tee -a "$LOG"
