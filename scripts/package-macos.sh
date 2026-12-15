#!/bin/bash
# Build a self-contained "MGR Recompiled.app" and a drag-to-Applications .dmg in
# dist/. Uses its own build-release/ tree (deployment target below, no host CPU
# tune), so build/ and scripts/run.sh are untouched. Never launches the game.
#
#   scripts/package-macos.sh                 # ad-hoc signed
#   SIGN_IDENTITY="Developer ID Application: ..." scripts/package-macos.sh
#   MGR_SETUP_BACKGROUND=art.jpg scripts/package-macos.sh   # other setup art
#   DMGBUILD=/path/to/dmgbuild scripts/package-macos.sh     # arranged installer window
#                                                           # (pip install dmgbuild==1.6.5)
#
# Game files are never packaged: the app installs them from the player's own
# disc image on first launch. Extra arguments are passed to the game's CMake.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
JOBS="${MGR_BUILD_JOBS:-4}"
MIN_MACOS="14.0"
APP_NAME="MGR Recompiled"
VERSION="${MGR_VERSION:-0.1.0}"
SIGN_IDENTITY="${SIGN_IDENTITY:--}"
BUILD="$ROOT/build-release"
BUILD_TU4="$ROOT/build-release-tu4"  # title update 4 executable, shipped as MacOS/mgr_tu4
DIST="$ROOT/dist"
APP="$DIST/$APP_NAME.app"
SPARKLE="${MGR_SPARKLE_DIR:-$ROOT/tools/sdk/sparkle/2.10.1}"
RELEASE_URL="${MGR_RELEASE_URL:-https://github.com/ginnfx/MGR-Recompiled/releases/download}"
FEED_URL="${MGR_FEED_URL:-https://github.com/ginnfx/MGR-Recompiled/releases/latest/download/appcast.xml}"
KEY_FILE="$ROOT/cmake/macos/sparkle-public-key.txt"
UPDATE_KEY="${MGR_UPDATE_PUBLIC_KEY:-}"
[[ -n "$UPDATE_KEY" || ! -f "$KEY_FILE" ]] || UPDATE_KEY="$(tr -d '[:space:]' < "$KEY_FILE")"
RUNTIME="$BUILD/rexruntime/librexruntimerd.dylib"
SDK_LIB="$ROOT/tools/sdk/mac-arm64/lib"

die() { echo "package-macos: $*" >&2; exit 1; }

NUMBER='(0|[1-9][0-9]*)'
[[ "$VERSION" =~ ^$NUMBER\.$NUMBER\.$NUMBER$ ]] ||
  die "MGR_VERSION must be MAJOR.MINOR.PATCH, such as 0.1.0 (got '$VERSION')"
if ! [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]; then die "MGR_BUILD_JOBS must be a positive integer"; fi
[[ -d "$ROOT/generated" ]] || die "missing generated/; run: tools/sdk/mac-arm64/bin/rexglue codegen mgr_manifest.toml"
[[ -f "$ROOT/generated/tu4/mgr_init.cpp" && -f "$ROOT/generated/rexglue-tu4.cmake" ]] ||
  die "missing generated/tu4; run scripts/codegen-tu4.sh (inside experiments/lock.sh where you have it)"
# codegen-tu4.sh points generated/rexglue.cmake at generated/tu4 while it runs.
! grep -q 'generated/tu4' "$ROOT/generated/rexglue.cmake" ||
  die "generated/rexglue.cmake points at the TU4 output: scripts/codegen-tu4.sh is running or was interrupted"
[[ -f "$ROOT/private/mgr_native_shaders.xrnb" ]] || die "missing private/mgr_native_shaders.xrnb (renderer shader cache)"
if [[ -n "$(git -C "$ROOT" status --porcelain --untracked-files=no)" ]]; then
  [[ "${MGR_REQUIRE_CLEAN:-0}" != 1 ]] || die "working tree has uncommitted changes (a release must be clean)"
  echo "package-macos: warning: working tree has uncommitted changes" >&2
fi

# Without a public key the app could not verify an update, so it ships without
# the updater. A release must have one: set MGR_REQUIRE_UPDATER=1.
if [[ -n "$UPDATE_KEY" ]]; then
  [[ "$UPDATE_KEY" =~ ^[A-Za-z0-9+/]{43}=$ ]] || die "the update public key is not a base64 Ed25519 key"
  [[ -d "$SPARKLE/Sparkle.framework" ]] || die "missing Sparkle; run: scripts/fetch-sparkle.sh"
  [[ "$FEED_URL" == https://* ]] || die "MGR_FEED_URL must use https"
  SPARKLE_CMAKE="$SPARKLE"
else
  [[ "${MGR_REQUIRE_UPDATER:-0}" != 1 ]] || die "no update public key (see scripts/release.sh)"
  echo "package-macos: warning: no update public key; building without auto-updates" >&2
  SPARKLE_CMAKE=""
fi

# --- Build -------------------------------------------------------------------
# Source paths in __FILE__ and debug info become repo-relative, so the shipped
# binaries don't carry this machine's home folder. The runtime gets its own
# copy for that reason (it already targets macOS 13.3, runtime/CMakeLists.txt).
[[ "$ROOT" != *" "* ]] || die "the repo path must not contain spaces"
NO_PATHS="-ffile-prefix-map=$ROOT/="
PATH_FLAGS=(-DCMAKE_C_FLAGS="$NO_PATHS" -DCMAKE_CXX_FLAGS="$NO_PATHS"
            -DCMAKE_OBJC_FLAGS="$NO_PATHS" -DCMAKE_OBJCXX_FLAGS="$NO_PATHS")
cmake -S "$ROOT/runtime" -B "$BUILD/rexruntime" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
  -DCMAKE_OBJC_COMPILER=/usr/bin/clang -DCMAKE_OBJCXX_COMPILER=/usr/bin/clang++ \
  -DMGR_PGO_MODE=OFF "${PATH_FLAGS[@]}"
cmake --build "$BUILD/rexruntime" --target rexruntime --parallel "$JOBS"
cmake -S "$ROOT" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="$ROOT/tools/sdk/mac-arm64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS" -DMGR_CPU_TUNE= -DMGR_PGO_MODE=OFF \
  -DMGR_RUNTIME_LIB="$RUNTIME" -DMGR_SPARKLE_DIR="$SPARKLE_CMAKE" "${PATH_FLAGS[@]}" "$@"
cmake --build "$BUILD" --target mgr --parallel "$JOBS"
cmake -E copy_if_different "$RUNTIME" "$BUILD/"
# Same sources and options for the title update 4 executable; the app hands
# over to it when title update 4 is installed (MgrApp::SwitchBuildIfNeeded).
cmake -S "$ROOT" -B "$BUILD_TU4" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="$ROOT/tools/sdk/mac-arm64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS" -DMGR_CPU_TUNE= -DMGR_PGO_MODE=OFF \
  -DMGR_GAME_VARIANT=tu4 \
  -DMGR_RUNTIME_LIB="$RUNTIME" -DMGR_SPARKLE_DIR="$SPARKLE_CMAKE" "${PATH_FLAGS[@]}" "$@"
cmake --build "$BUILD_TU4" --target mgr --parallel "$JOBS"

# --- Assemble the bundle -----------------------------------------------------
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
# Code goes in MacOS/ (the GPU plugin loader looks beside the executable);
# data goes in Resources/, or codesign rejects the bundle.
for f in mgr librexruntimerd.dylib libTracyClientrd.dylib \
         librexgpu-xenosrd.dylib librexgpu-mgrnullrd.dylib; do
  [[ -f "$BUILD/$f" ]] || die "missing build output $f"
  cp "$BUILD/$f" "$APP/Contents/MacOS/"
done
cp "$BUILD_TU4/mgr" "$APP/Contents/MacOS/mgr_tu4"
# The Steam PC version's executable (pc/, src/mgr_pc_game.h), when it has been built: MGR_PC_BINARY=<path> or
# pc/build/MGRPC. It holds no game files; setup checks the player's own Steam copy.
PC_BINARY="${MGR_PC_BINARY:-$ROOT/pc/build/MGRPC}"
if [[ -f "$PC_BINARY" ]]; then
  cp "$PC_BINARY" "$APP/Contents/MacOS/MGRPC"
else
  echo "package-macos: no $PC_BINARY; the app ships without the Steam PC version" >&2
fi
cp -R "$BUILD/vulkan" "$APP/Contents/Resources/vulkan"
find "$APP/Contents/Resources/vulkan" -name .DS_Store -delete
cp "$BUILD/mgr_native_shaders.xrnb" "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES" \
   "$APP/Contents/Resources/"
# The standard About panel shows Credits.rtf.
textutil -convert rtf -output "$APP/Contents/Resources/Credits.rtf" "$ROOT/assets/Credits.txt"
# Setup screen fonts and art. The art lives outside git (private/), so a
# release without it fails here instead of shipping the fallback.
BACKGROUND="${MGR_SETUP_BACKGROUND:-$ROOT/private/setup_background.jpg}"
[[ -f "$BACKGROUND" ]] || die "missing setup art $BACKGROUND (set MGR_SETUP_BACKGROUND)"
cp -R "$BUILD/setup" "$APP/Contents/Resources/setup"
cp -R "$BUILD/options" "$APP/Contents/Resources/options"
# The setup draws it at most 1920 wide; ship it at that size.
sips -Z 1920 -s format jpeg -s formatOptions 90 "$BACKGROUND" \
     --out "$APP/Contents/Resources/setup/background.jpg" >/dev/null
if [[ -f "$ROOT/cmake/macos/AppIcon.icns" ]]; then
  cp "$ROOT/cmake/macos/AppIcon.icns" "$APP/Contents/Resources/"
fi
sed -e "s/@APP_NAME@/$APP_NAME/g" -e "s/@VERSION@/$VERSION/g" \
    -e "s/@BUILD_NUMBER@/$VERSION/g" -e "s/@MIN_MACOS@/$MIN_MACOS/g" \
    "$ROOT/cmake/macos/Info.plist.in" > "$APP/Contents/Info.plist"
if [[ -n "$UPDATE_KEY" ]]; then
  mkdir -p "$APP/Contents/Frameworks"
  ditto "$SPARKLE/Sparkle.framework" "$APP/Contents/Frameworks/Sparkle.framework"
  cp "$SPARKLE/LICENSE" "$APP/Contents/Resources/LICENSE-Sparkle"
  plutil -insert SUFeedURL -string "$FEED_URL" "$APP/Contents/Info.plist"
  plutil -insert SUPublicEDKey -string "$UPDATE_KEY" "$APP/Contents/Info.plist"
  plutil -insert SUEnableAutomaticChecks -bool true "$APP/Contents/Info.plist"
fi
# The optional mod tools download (scripts/package-modtools.sh, run first by
# release.sh). The app fetches it from the same release when a player converts a mod.
MODTOOLS_ZIP="MGR-Recompiled-$VERSION-modtools.zip"
if [[ -f "$DIST/$MODTOOLS_ZIP.sha256" ]]; then
  plutil -insert MGRModToolsURL -string "$RELEASE_URL/v$VERSION/$MODTOOLS_ZIP" "$APP/Contents/Info.plist"
  plutil -insert MGRModToolsSHA256 -string "$(cat "$DIST/$MODTOOLS_ZIP.sha256")" "$APP/Contents/Info.plist"
else
  echo "package-macos: warning: no $MODTOOLS_ZIP; the app ships without the mod tools download" >&2
fi
plutil -lint -s "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"

MACHO=()
while IFS= read -r f; do MACHO+=("$f"); done < <(
  find "$APP/Contents" -type f \( -name mgr -o -name mgr_tu4 -o -name MGRPC -o -name '*.dylib' \) | sort)

# --- Symbols -----------------------------------------------------------------
# Keep .dSYMs (for crash reports) out of the shipped app, then drop debug info.
SYMBOLS="$DIST/symbols-$VERSION"
rm -rf "$SYMBOLS" && mkdir -p "$SYMBOLS"
for f in "${MACHO[@]}"; do
  case "$f" in "$APP/Contents/Resources/"*) continue ;; esac  # prebuilt MoltenVK
  xcrun dsymutil "$f" -o "$SYMBOLS/$(basename "$f").dSYM" 2>/dev/null ||
    echo "package-macos: warning: no dSYM for $(basename "$f")" >&2
  xcrun strip -S "$f"
done

# --- Checks ------------------------------------------------------------------
version_le() { [[ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -1)" == "$1" ]]; }
for f in "${MACHO[@]}"; do
  name="${f#"$APP"/}"
  minos="$(otool -l "$f" | awk '/LC_BUILD_VERSION/{b=1} b&&/minos/{print $2; exit}')"
  [[ -n "$minos" ]] || die "$name has no LC_BUILD_VERSION (cannot check its minimum macOS)"
  version_le "$minos" "$MIN_MACOS" || die "$name requires macOS $minos (> $MIN_MACOS)"
  if otool -l "$f" | grep -E '^ +(path|name) ' | grep -Eq '/Users/|/opt/|/usr/local/'; then
    die "$name has a machine-specific rpath or load path"
  fi
  if LC_ALL=C grep -aqF -e "$ROOT" -e "$HOME/" "$f"; then
    die "$name contains a path from this machine"
  fi
  otool -L "$f" | tail -n +2 | awk '{print $1}' |
    grep -Ev '^(@rpath|@loader_path|@executable_path|/System/|/usr/lib/)' &&
    die "$name links a library outside the bundle and system"
done

# --- Sign --------------------------------------------------------------------
# Ad-hoc by default (what other recomps ship). A Developer ID adds the hardened
# runtime so the app can later be notarized without other changes.
SIGN_ARGS=(--force --sign "$SIGN_IDENTITY")
if [[ "$SIGN_IDENTITY" != "-" ]]; then SIGN_ARGS+=(--options runtime --timestamp); fi
# MGR_ENTITLEMENTS=<plist> adds entitlements to the game's own executables, only if
# the hardened runtime ever blocks something (the app needs none today).
APP_SIGN_ARGS=("${SIGN_ARGS[@]}")
if [[ -n "${MGR_ENTITLEMENTS:-}" ]]; then
  plutil -lint -s "$MGR_ENTITLEMENTS" || die "bad entitlements plist: $MGR_ENTITLEMENTS"
  APP_SIGN_ARGS+=(--entitlements "$MGR_ENTITLEMENTS")
fi
for f in "${MACHO[@]}"; do
  [[ "$f" == "$APP/Contents/MacOS/mgr" ]] || codesign "${APP_SIGN_ARGS[@]}" "$f"
done
# Sparkle's helpers are signed inside out, in the order its documentation gives.
if [[ -n "$UPDATE_KEY" ]]; then
  FRAMEWORK="$APP/Contents/Frameworks/Sparkle.framework"
  codesign "${SIGN_ARGS[@]}" "$FRAMEWORK/Versions/B/XPCServices/Installer.xpc"
  codesign "${SIGN_ARGS[@]}" --preserve-metadata=entitlements \
    "$FRAMEWORK/Versions/B/XPCServices/Downloader.xpc"
  codesign "${SIGN_ARGS[@]}" "$FRAMEWORK/Versions/B/Autoupdate"
  codesign "${SIGN_ARGS[@]}" "$FRAMEWORK/Versions/B/Updater.app"
  codesign "${SIGN_ARGS[@]}" "$FRAMEWORK"
fi
codesign "${APP_SIGN_ARGS[@]}" "$APP"
codesign --verify --deep --strict "$APP"

# --- Disk image --------------------------------------------------------------
DMG="$DIST/MGR-Recompiled-$VERSION-macos-arm64.dmg"
rm -f "$DMG"
# dmgbuild lays out the installer window by writing .DS_Store itself, so Finder
# never opens. Without it the image is still usable, just unarranged.
DMGBUILD="${DMGBUILD:-$(command -v dmgbuild || true)}"
# Releases need the arranged window (MGR_REQUIRE_DMGBUILD=1, set by release.sh).
if [[ -z "$DMGBUILD" && "${MGR_REQUIRE_DMGBUILD:-0}" == 1 ]]; then
  die "dmgbuild not found: pip install dmgbuild==1.6.5, or set DMGBUILD"
fi
if [[ -n "$DMGBUILD" ]]; then
  "$DMGBUILD" -s "$ROOT/tools/release/dmg_settings.py" -D "app=$APP" \
    -D "icon=$ROOT/cmake/macos/AppIcon.icns" "$APP_NAME" "$DMG" >/dev/null
else
  echo "package-macos: warning: dmgbuild not found; making a plain disk image" >&2
  STAGE="$DIST/dmg-stage"
  rm -rf "$STAGE" && mkdir -p "$STAGE"
  cp -R "$APP" "$STAGE/"
  ln -s /Applications "$STAGE/Applications"
  hdiutil create -quiet -volname "$APP_NAME" -srcfolder "$STAGE" -fs HFS+ -format ULFO "$DMG"
  rm -rf "$STAGE"
fi
[[ "$SIGN_IDENTITY" == "-" ]] || codesign --force --sign "$SIGN_IDENTITY" --timestamp "$DMG"

echo "App:     $APP"
echo "Image:   $DMG"
echo "Symbols: $SYMBOLS"
shasum -a 256 "$DMG"
