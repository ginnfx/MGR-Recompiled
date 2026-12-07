#!/bin/bash
# Build the optional mod tools download: the PC mod converter (tools/mods) frozen
# with its own Python, numpy and the CRILAYLA helper, so players need nothing
# installed. The app downloads it from the release when a player converts a mod.
#
#   MGR_VERSION=0.1.0 scripts/package-modtools.sh
#   MODTOOLS_PYTHON=/path/to/python3.12 ...   # another python.org-style Python
#
# Writes dist/MGR-Recompiled-$VERSION-modtools.zip and a .sha256 beside it.
# package-macos.sh reads that checksum into the app. PyInstaller and numpy are
# installed into a throwaway venv under build-modtools/ (needs network once).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${MGR_VERSION:-0.1.0}"
PYTHON="${MODTOOLS_PYTHON:-/Library/Frameworks/Python.framework/Versions/3.12/bin/python3.12}"
MIN_MACOS="14.0"
NUMPY_VERSION="2.4.6"
PYINSTALLER_SPEC="pyinstaller>=6.10,<7"
SIGN_IDENTITY="${SIGN_IDENTITY:--}"
WORK="$ROOT/build-modtools"
DIST="$ROOT/dist"
NAME="MGR-Recompiled-$VERSION-modtools.zip"
TOOL="mgr-modconv"

die() { echo "package-modtools: $*" >&2; exit 1; }

NUMBER='(0|[1-9][0-9]*)'
[[ "$VERSION" =~ ^$NUMBER\.$NUMBER\.$NUMBER$ ]] ||
  die "MGR_VERSION must be MAJOR.MINOR.PATCH, such as 0.1.0 (got '$VERSION')"
[[ -x "$PYTHON" ]] || die "no Python at $PYTHON (install python.org 3.12 or set MODTOOLS_PYTHON)"
# A Homebrew Python is built for this Mac's macOS only; the download must run on $MIN_MACOS.
TARGET="$("$PYTHON" -c 'import sysconfig; print(sysconfig.get_config_var("MACOSX_DEPLOYMENT_TARGET") or "")')"
[[ -n "$TARGET" && "${TARGET%%.*}" -le "${MIN_MACOS%%.*}" ]] ||
  die "$PYTHON targets macOS '$TARGET'; it must run on $MIN_MACOS (use a python.org build)"

rm -rf "$WORK" && mkdir -p "$WORK" "$DIST"
"$PYTHON" -m venv "$WORK/venv"
VPY="$WORK/venv/bin/python"
"$VPY" -m pip install --quiet --disable-pip-version-check "numpy==$NUMPY_VERSION" "$PYINSTALLER_SPEC"

export MACOSX_DEPLOYMENT_TARGET="$MIN_MACOS"
cc -O2 -shared -fPIC -arch arm64 -mmacosx-version-min="$MIN_MACOS" \
   -o "$WORK/crilayla.so" "$ROOT/tools/mods/modconv/cri/crilayla.c"
codesign --force --sign "$SIGN_IDENTITY" "$WORK/crilayla.so"

# modconv loads its format modules by name, so name every module as a hidden
# import (--collect-submodules finds nothing for a package on --paths).
HIDDEN=()
while IFS= read -r module; do HIDDEN+=(--hidden-import "$module"); done < <(
  cd "$ROOT/tools/mods" && find modconv -name '*.py' ! -name '__init__.py' | sed -e 's/\.py$//' -e 's#/#.#g' | sort)
"$VPY" -m PyInstaller --noconfirm --clean --onedir --name "$TOOL" \
  --distpath "$WORK/dist" --workpath "$WORK/build" --specpath "$WORK" \
  --paths "$ROOT/tools/mods" --paths "$ROOT/tools/assets" \
  "${HIDDEN[@]}" --hidden-import mgr_cpk \
  --add-binary "$WORK/crilayla.so:." \
  --add-data "$ROOT/tools/mods/modconv/cri/crilayla.c:modconv/cri" \
  --codesign-identity "$SIGN_IDENTITY" \
  "$ROOT/tools/mods/mgr_modconv.py" >"$WORK/pyinstaller.log" 2>&1 ||
  { tail -20 "$WORK/pyinstaller.log" >&2; die "PyInstaller failed (log: $WORK/pyinstaller.log)"; }

# The python.org framework keeps its own team signature, and macOS refuses to load
# it into a differently signed executable: sign every Mach-O with one identity.
while IFS= read -r f; do
  file -b "$f" | grep -q '^Mach-O' && codesign --force --sign "$SIGN_IDENTITY" "$f" 2>/dev/null
done < <(find "$WORK/dist/$TOOL" -type f ! -name "$TOOL")
find "$WORK/dist/$TOOL" -name '*.framework' -type d -prune \
  -exec codesign --force --sign "$SIGN_IDENTITY" {} \;
codesign --force --sign "$SIGN_IDENTITY" "$WORK/dist/$TOOL/$TOOL"

# Smoke test without any Python on PATH: start, then --self-test loads every format (numpy), the
# bundled CRILAYLA helper and converts one synthetic texture, as a real conversion does.
env -i PATH=/usr/bin:/bin HOME="$WORK" "$WORK/dist/$TOOL/$TOOL" --help >/dev/null ||
  die "the frozen converter does not start"
env -i PATH=/usr/bin:/bin HOME="$WORK" "$WORK/dist/$TOOL/$TOOL" --self-test ||
  die "the frozen converter failed its self-test (missing numpy, helper or format module?)"

rm -f "$DIST/$NAME" "$DIST/$NAME.sha256"
ditto -c -k --keepParent "$WORK/dist/$TOOL" "$DIST/$NAME"
shasum -a 256 "$DIST/$NAME" | cut -d' ' -f1 > "$DIST/$NAME.sha256"
echo "package-modtools: $DIST/$NAME ($(du -h "$DIST/$NAME" | cut -f1), sha256 $(cat "$DIST/$NAME.sha256"))"
