#!/bin/bash
# Test, package and sign an update feed. Publishes nothing: it ends by printing
# the command that creates a draft GitHub release.
#
#   MGR_VERSION=0.1.0 scripts/release.sh
#
# Once per project, create the signing key (stored in your login keychain):
#   tools/sdk/sparkle/2.10.1/bin/generate_keys
# Put the printed public key in cmake/macos/sparkle-public-key.txt, and back up
# the private key (generate_keys -x <file>) somewhere outside this repository.
# Losing it means installed copies can no longer be updated.
#
# MGR_ED_KEY_FILE=<file> signs with a key file instead of the keychain.
#
# Notarized release (players get no "Apple could not verify" block):
#   SIGN_IDENTITY="Developer ID Application: <name> (<team>)" MGR_VERSION=0.1.2 scripts/release.sh
# Once per Mac, store the notary login in the keychain (asks for an
# app-specific password from appleid.apple.com):
#   xcrun notarytool store-credentials mgr-notary --apple-id <email> --team-id <team>
# MGR_NOTARY_PROFILE names another stored profile.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${MGR_VERSION:?set MGR_VERSION, such as 0.1.0}"
SPARKLE="${MGR_SPARKLE_DIR:-$ROOT/tools/sdk/sparkle/2.10.1}"
REPO_URL="https://github.com/ginnfx/MGR-Recompiled"
NAME="MGR-Recompiled-$VERSION-macos-arm64.dmg"
MODTOOLS="MGR-Recompiled-$VERSION-modtools.zip"  # kept out of $FEED: appcast would list it
FEED="$ROOT/dist/feed-$VERSION"
# Plain notes for this version: shown in Sparkle's update window and on the
# GitHub release. Short lines, one change per line (see CONTRIBUTING.md).
NOTES="$ROOT/release-notes/$VERSION.md"
[[ -f "$NOTES" ]] || { echo "release: write $NOTES first" >&2; exit 1; }
# Checked before the long builds.
[[ -n "${DMGBUILD:-$(command -v dmgbuild || true)}" ]] ||
  { echo "release: dmgbuild not found: pip install dmgbuild==1.6.5, or set DMGBUILD" >&2; exit 1; }
if [[ "${SIGN_IDENTITY:--}" != "-" ]]; then
  xcrun notarytool history --keychain-profile "${MGR_NOTARY_PROFILE:-mgr-notary}" >/dev/null ||
    { echo "release: no notary login stored (see the top of this script)" >&2; exit 1; }
fi

MGR_VERSION="$VERSION" "$ROOT/scripts/package-modtools.sh"
MGR_REQUIRE_UPDATER=1 MGR_REQUIRE_DMGBUILD=1 "$ROOT/scripts/package-macos.sh"
# Stapling changes the disk image, so it comes before the feed signs it.
if [[ "${SIGN_IDENTITY:--}" != "-" ]]; then
  xcrun notarytool submit "$ROOT/dist/$NAME" --keychain-profile "${MGR_NOTARY_PROFILE:-mgr-notary}" --wait
  xcrun stapler staple "$ROOT/dist/$NAME"
  spctl -a -t open --context context:primary-signature -v "$ROOT/dist/$NAME"
else
  echo "release: warning: ad-hoc signed, not notarized; players must use Open Anyway" >&2
fi
cmake --build "$ROOT/build-release" --target mgr_tests --parallel "${MGR_BUILD_JOBS:-4}"
ctest --test-dir "$ROOT/build-release" --output-on-failure

rm -rf "$FEED" && mkdir -p "$FEED"
cp "$ROOT/dist/$NAME" "$FEED/"
# generate_appcast reads <archive name>.html next to the archive as its notes.
python3 -I "$ROOT/tools/release/notes_to_html.py" "$NOTES" "$FEED/${NAME%.dmg}.html"
KEY_ARGS=()
[[ -z "${MGR_ED_KEY_FILE:-}" ]] || KEY_ARGS=(--ed-key-file "$MGR_ED_KEY_FILE")
"$SPARKLE/bin/generate_appcast" ${KEY_ARGS[@]+"${KEY_ARGS[@]}"} --embed-release-notes \
  --download-url-prefix "$REPO_URL/releases/download/v$VERSION/" "$FEED"
grep -q 'sparkle:edSignature' "$FEED/appcast.xml" ||
  { echo "release: the update feed is unsigned (wrong or missing key)" >&2; exit 1; }
grep -q '<description>' "$FEED/appcast.xml" ||
  { echo "release: the update feed has no release notes" >&2; exit 1; }
rm -f "$FEED/${NAME%.dmg}.html"  # embedded in appcast.xml; not a release asset

echo
echo "Ready in $FEED. After testing, create a draft release (this uploads the files):"
echo "  gh release create v$VERSION --draft --notes-file \"$NOTES\" --target \"$(git -C "$ROOT" rev-parse HEAD)\" \\"
echo "    \"$FEED/$NAME\" \"$FEED/appcast.xml\" \"$ROOT/dist/$MODTOOLS\""
