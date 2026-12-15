#!/bin/bash
# Test only: hidden runs into chapters from the chapter menu (MGRPC_TEST_UNLOCK_CHAPTERS=1), one launch per chapter.
# Keys are timed from launch: title, slot 1, auto-save notice, STORY, CHAPTER (menu at ~111 s), RIGHT x N, confirm.
# Usage: scripts/chapter-runs.sh "1 2 3" [seconds per run]
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CHAPTERS="${1:-1 2 3 4 5 6 7}"
LIMIT="${2:-220}"
MENU_KEYS="55:ret/600,65:ret/600,75:ret/600,90:125,96:ret/600,105:ret/600"
for chapter in $CHAPTERS; do
    keys="$MENU_KEYS"
    at=114
    for ((i = 0; i < chapter; i++)); do keys="$keys,$at:124"; at=$((at + 2)); done
    keys="$keys,$((at + 2)):ret/600,$((at + 8)):ret/600,$((at + 14)):ret/600"
    echo "== R-0$chapter keys $keys"
    "$ROOT/scripts/hidden-run.sh" "$LIMIT" "$((at + 4)),$((at + 30)),$((at + 60)),$((LIMIT - 5))" \
        MGRPC_TEST_UNLOCK_CHAPTERS=1 RT_AUTOKEYS_INTERNAL=1 "RT_AUTOKEYS=$keys" > /dev/null 2>&1
    run="$(ls -td "$ROOT"/build/runs/*/ | head -1)"
    echo "run $run"
    grep -c -E 'unknown address|bad_insn' "$run/log.txt" | sed 's/^/  unknown-address|bad_insn lines: /'
    grep -E 'unknown address|bad_insn|\[rt\] .*fault|abort' "$run/log.txt" | head -3
done
