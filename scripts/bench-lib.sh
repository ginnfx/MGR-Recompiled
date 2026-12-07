# Shared by bench.sh and profile.sh (sourced). Starts one focus-free scripted run and tracks its PID,
# so a script only ever stops the processes it started.

descendants() {
  local child
  for child in $(pgrep -P "$1" 2>/dev/null); do
    descendants "$child"
    echo "$child"
  done
}

stop_run() {
  local pid
  [ -n "${RUN_PID:-}" ] || return 0
  for pid in $(descendants "$RUN_PID") "$RUN_PID"; do kill "$pid" 2>/dev/null; done
}

# start_run <tag> <last frame> [run.sh args...]: sets RUN_PID and OUT (the log).
start_run() {
  local tag="$1" last="$2"; shift 2
  local prof="$ROOT/private/prof" user="$ROOT/private/user-bench" locker=""
  OUT="$prof/$BENCH_PREFIX-$tag.txt"
  mkdir -p "$prof"
  [ -d "$user" ] || cp -R "$ROOT/private/user" "$user"
  cp "${MGR_BENCH_CONFIG:-$ROOT/build/mgr.toml}" "$prof/$BENCH_PREFIX-$tag-mgr.toml"
  cat > "$prof/$BENCH_PREFIX-$tag-script.txt" <<SCRIPT
1800 mark title-window
3000 press START 6
3300+300*4 press A 6
4600 mark gameplay-window
4600 stick 0 32767 2000
$last quit
SCRIPT
  [ -x "$ROOT/experiments/lock.sh" ] && locker="$ROOT/experiments/lock.sh"
  trap stop_run EXIT
  MGR_USER_DATA_ROOT="$user" MGR_CONFIG_PATH="$prof/$BENCH_PREFIX-$tag-mgr.toml" \
    SDL_MAC_BACKGROUND_APP=1 MGR_TEST_HIDDEN=1 MGR_TEST_SCRIPT="$prof/$BENCH_PREFIX-$tag-script.txt" \
    MGR_CAPTURE_DIR="$prof" $locker "$ROOT/scripts/run.sh" "$@" > "$OUT" 2>&1 &
  RUN_PID=$!
}

# mgr_pid: the game process started by this run, or empty.
mgr_pid() {
  local pid
  for pid in $(descendants "$RUN_PID"); do
    [ "$(ps -o comm= -p "$pid" 2>/dev/null | xargs basename 2>/dev/null)" = mgr ] && { echo "$pid"; return; }
  done
}
