#!/usr/bin/env bash
# Recompile the title update 4 executable into generated/tu4.
#
# rexglue codegen rewrites generated/rexglue.cmake to point at the manifest's
# output directory. The disc v4 build reads that file, so it is saved before
# and restored after the run; the TU4 copy is kept as generated/rexglue-tu4.cmake.
#
# Needs private/game-tu4/default.xex (disc v4) and default.xexp (title update 4,
# from the TU package); the codegen loader applies the patch. Run through the lock:
#   experiments/lock.sh scripts/codegen-tu4.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

GLUE=generated/rexglue.cmake
for f in private/game-tu4/default.xex private/game-tu4/default.xexp mgr_manifest_tu4.toml "$GLUE"; do
  [[ -e "$f" ]] || { echo "missing $f" >&2; exit 1; }
done

BACKUP="$(mktemp)"
cp "$GLUE" "$BACKUP"
restore() {
  [[ -f "$GLUE" ]] && cp "$GLUE" generated/rexglue-tu4.cmake
  cp "$BACKUP" "$GLUE"
  rm -f "$BACKUP"
}
trap restore EXIT

tools/sdk/mac-arm64/bin/rexglue codegen mgr_manifest_tu4.toml --ignore-stamp "$@"
