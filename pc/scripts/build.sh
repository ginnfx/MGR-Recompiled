#!/bin/bash
#
# Builds MGR-PC from YOUR copy of the game. Nothing from the game is stored in this repository.
#
# Usage: scripts/build.sh [path/to/METAL GEAR RISING REVENGEANCE]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
die() { echo "error: $*" >&2; exit 1; }
step() { echo "==> [$1/6] $2"; }

GAME_FILE="METAL GEAR RISING REVENGEANCE.exe"
# SHA-256 of the release this project is written against; empty: any build is accepted
GAME_SHA256="7174741f46ab4c222304b0f1b9291a2281d53368016347e65d2ea404ff07ad34"

# every Steam library listed in libraryfolders.vdf ("path" lines), the default one first
find_game() {
    local steam="$HOME/Library/Application Support/Steam"
    local library
    { echo "$steam"; sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' \
        "$steam/steamapps/libraryfolders.vdf" 2>/dev/null; } | while IFS= read -r library; do
        if [[ -f "$library/steamapps/common/METAL GEAR RISING REVENGEANCE/$GAME_FILE" ]]; then
            echo "$library/steamapps/common/METAL GEAR RISING REVENGEANCE"
            break
        fi
    done
    return 0
}
GAME="${1:-$(find_game)}"
[[ -n "$GAME" ]] || die "the game was not found. Pass the folder that contains $GAME_FILE"

step 1 "Checking requirements"
for tool in clang make python3 git; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' was not found. Install them: xcode-select --install"
done
[[ "$(uname -m)" == "arm64" ]] || die "this build targets Apple Silicon Macs"

step 2 "Verifying your copy of the game"
[[ -f "$GAME/$GAME_FILE" ]] || die "$GAME/$GAME_FILE was not found"
if [[ -n "$GAME_SHA256" ]]; then
    sha="$(shasum -a 256 "$GAME/$GAME_FILE" | awk '{print $1}')"
    [[ "$sha" == "$GAME_SHA256" ]] || die "$GAME_FILE is not the supported release (SHA-256 $sha)"
fi

step 3 "Preparing the tools"
[[ -x "$ROOT/.venv/bin/python" ]] || python3 -m venv "$ROOT/.venv"
"$ROOT/.venv/bin/python" -m pip install --quiet --disable-pip-version-check \
    "capstone==5.0.6" "lief==0.16.6" meson ninja cmake
export PATH="$ROOT/.venv/bin:$PATH"

cd "$ROOT"
# the framework is a git submodule (pc/framework), pinned to the commit our patches are made against
[[ -f framework/win32/win32.mk ]] || git submodule update --init --depth 1 framework || die "could not fetch framework/"
# the project's changes to the framework (patches/): applied once, skipped when they already are
for patch in patches/*.patch; do
    if git -C framework apply -R --check "$ROOT/$patch" 2>/dev/null; then
        continue
    fi
    git -C framework apply "$ROOT/$patch" || die "$patch does not apply to framework/"
done
ln -sf "$GAME/$GAME_FILE" orig.exe
step 4 "Translating the game's code to C"
make -s gen PYTHON=.venv/bin/python

step 5 "Compiling the game's shaders"
# needs Apple's Metal compiler (Xcode); without it the game compiles each shader the first time it is used
if xcrun -sdk macosx -f metal >/dev/null 2>&1; then
    make -s game-shaders GAME_DATA="$GAME/GameData" PYTHON=.venv/bin/python
else
    echo "    the Metal compiler was not found (it comes with Xcode): shaders compile while the game runs instead"
fi

step 6 "Compiling and packaging"
make -s -j"$(sysctl -n hw.ncpu)" build PYTHON=.venv/bin/python
make -s package PYTHON=.venv/bin/python
# another graphics choice builds into a folder of its own, which the SDK names in MAKEFLAGS (BUILD=build-<name>)
build_folder=build
for flag in ${MAKEFLAGS:-}; do
    case "$flag" in
    BUILD=*) build_folder="${flag#BUILD=}" ;;
    esac
done
echo "Done: the app is in $build_folder/"
