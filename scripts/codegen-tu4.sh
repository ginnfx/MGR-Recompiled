#!/usr/bin/env bash
# Recompile the title update 4 executable into generated/tu4.
#
# rexglue codegen rewrites generated/rexglue.cmake to point at the manifest's
# output directory. The disc v4 build reads that file, so it is saved before
# and restored after the run; the TU4 copy is kept as generated/rexglue-tu4.cmake.
#
# Needs private/game-tu4/default.xex (disc v4) and default.xexp (title update 4,
# from the TU package); the codegen loader applies the patch. Run through the lock:
#   experiments/lock.sh scripts/codegen-tu4.sh   (the lock script exists only in the working copy)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

GLUE=generated/rexglue.cmake
for f in private/game-tu4/default.xex private/game-tu4/default.xexp mgr_manifest_tu4.toml "$GLUE"; do
  [[ -e "$f" ]] || { echo "missing $f" >&2; exit 1; }
done

BACKUP="$(mktemp)"
cp "$GLUE" "$BACKUP"
RESTORE_FAILED=0
restore() {
  if [[ -f "$GLUE" ]] && grep -q 'generated/tu4' "$GLUE"; then
    # A rebuild must regenerate through this script, never the v4 manifest.
    sed 's#COMMAND $<TARGET_FILE:rex::rexglue> codegen ${CMAKE_CURRENT_SOURCE_DIR}/mgr_manifest.toml#COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/codegen-tu4.sh#' \
      "$GLUE" > generated/rexglue-tu4.cmake
    grep -q 'scripts/codegen-tu4.sh' generated/rexglue-tu4.cmake || {
      rm -f generated/rexglue-tu4.cmake
      echo "codegen-tu4: the codegen command in rexglue.cmake changed; update the sed pattern" >&2
      RESTORE_FAILED=1
    }
  fi
  cp "$BACKUP" "$GLUE"
  rm -f "$BACKUP"
  [[ "$RESTORE_FAILED" == 0 ]] || exit 1
}
trap restore EXIT

REXGLUE=build-tools/rexruntime/bin/rexglue  # patched recompiler (scripts/build-runtime.sh)
[[ -x "$REXGLUE" ]] || REXGLUE=tools/sdk/mac-arm64/bin/rexglue
"$REXGLUE" codegen mgr_manifest_tu4.toml --ignore-stamp "$@"
