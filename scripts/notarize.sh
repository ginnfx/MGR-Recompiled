#!/bin/bash
# Notarize and staple a release artifact: a .dmg, .zip or .app. Needs a Developer ID
# identity and a stored notary login, so it is a dry run until both exist.
#
#   scripts/notarize.sh dist/MGR-Recompiled-0.1.5-macos-arm64.dmg
#
#   SIGN_IDENTITY       "Developer ID Application: <name> (<team>)"; unset or "-" = dry run
#   MGR_NOTARY_PROFILE  keychain profile made once with
#                       xcrun notarytool store-credentials mgr-notary --apple-id <email> --team-id <team>
#                       (default mgr-notary). Or give APPLE_ID, TEAM_ID and APP_PASSWORD instead.
#   MGR_NOTARIZE_DRYRUN=1  check everything and print the steps, send nothing
#
# The dry run works with an ad-hoc build: it verifies the signature, says what the
# real run would change, and lists what is still missing.
set -euo pipefail
ARTIFACT="${1:?usage: scripts/notarize.sh <file.dmg|file.zip|App.app>}"
IDENTITY="${SIGN_IDENTITY:--}"
PROFILE="${MGR_NOTARY_PROFILE:-mgr-notary}"
DRYRUN="${MGR_NOTARIZE_DRYRUN:-0}"

die() { echo "notarize: $*" >&2; exit 1; }
note() { echo "notarize: $*"; }
missing=()

[[ -e "$ARTIFACT" ]] || die "no such file: $ARTIFACT"
case "$ARTIFACT" in
  *.dmg) KIND=dmg ;;
  *.zip) KIND=zip ;;
  *.app|*.app/) KIND=app ;;
  *) die "expected a .dmg, .zip or .app" ;;
esac
command -v xcrun >/dev/null || die "xcrun not found (install the Xcode command line tools)"
xcrun --find notarytool >/dev/null 2>&1 || die "notarytool not found (needs Xcode 13 or newer)"
xcrun --find stapler >/dev/null 2>&1 || die "stapler not found"

if [[ "$IDENTITY" == "-" ]]; then
  DRYRUN=1
  missing+=("a Developer ID Application identity (set SIGN_IDENTITY; only the Account Holder can create one)")
elif ! security find-identity -v -p codesigning | grep -qF "$IDENTITY"; then
  DRYRUN=1
  missing+=("the identity '$IDENTITY' in this keychain")
fi

NOTARY_ARGS=()
if [[ -n "${APPLE_ID:-}" && -n "${TEAM_ID:-}" && -n "${APP_PASSWORD:-}" ]]; then
  echo "notarize: warning: the password goes on notarytool's command line (visible in ps); a keychain profile avoids that" >&2
  NOTARY_ARGS=(--apple-id "$APPLE_ID" --team-id "$TEAM_ID" --password "$APP_PASSWORD")
else
  NOTARY_ARGS=(--keychain-profile "$PROFILE")
  if ! xcrun notarytool history "${NOTARY_ARGS[@]}" >/dev/null 2>&1; then
    DRYRUN=1
    missing+=("a stored notary login named '$PROFILE' (xcrun notarytool store-credentials, see the top of this script)")
  fi
fi

# What is signed now.
describe_signature() {
  local target="$1" info
  if ! info="$(codesign -dvv "$target" 2>&1)"; then
    note "$target is not signed"; return 1
  fi
  local kind="Developer ID"
  grep -q 'Signature=adhoc' <<<"$info" && kind="ad-hoc"
  local runtime="no" stamp="no"
  grep -q 'flags=.*runtime' <<<"$info" && runtime="yes"
  grep -q '^Timestamp=' <<<"$info" && stamp="yes"
  note "signature: $kind, hardened runtime: $runtime, secure timestamp: $stamp"
  if [[ "$kind" == "ad-hoc" ]]; then
    missing+=("a Developer ID signature (re-run scripts/package-macos.sh with SIGN_IDENTITY)")
  elif [[ "$runtime" == "no" || "$stamp" == "no" ]]; then
    missing+=("the hardened runtime and a secure timestamp on the signature (package-macos.sh adds both for a Developer ID)")
  fi
}

SIGN_ARGS=(--force --sign "$IDENTITY" --timestamp)
[[ "$IDENTITY" == "-" ]] || SIGN_ARGS+=(--options runtime)

SUBMIT="$ARTIFACT"
case "$KIND" in
  app)
    codesign --verify --deep --strict "$ARTIFACT" || die "the app signature does not verify"
    describe_signature "$ARTIFACT" || true
    SUBMIT="$(mktemp -d)/$(basename "${ARTIFACT%/}" .app).zip"
    ;;
  dmg)
    hdiutil verify -quiet "$ARTIFACT" || die "the disk image is damaged"
    describe_signature "$ARTIFACT" || true
    ;;
  zip) note "a zip carries the signatures of the files inside it" ;;
esac

if [[ "$DRYRUN" == 1 ]]; then
  note "DRY RUN, nothing is signed, sent or changed. A real run would:"
  [[ "$KIND" != dmg ]] || echo "  codesign ${SIGN_ARGS[*]} \"$ARTIFACT\""
  [[ "$KIND" != app ]] || echo "  ditto -c -k --keepParent \"$ARTIFACT\" \"$SUBMIT\""
  echo "  xcrun notarytool submit \"$SUBMIT\" <login: ${NOTARY_ARGS[0]#--} ...> --wait"
  [[ "$KIND" == zip ]] || echo "  xcrun stapler staple \"$ARTIFACT\""
  [[ "$KIND" == zip ]] || echo "  spctl -a -t $([[ $KIND == dmg ]] && echo 'open --context context:primary-signature' || echo exec) -v \"$ARTIFACT\""
  if ((${#missing[@]})); then
    note "still missing:"
    printf '  - %s\n' "${missing[@]}"
  else
    note "everything is in place: run again without MGR_NOTARIZE_DRYRUN"
  fi
  exit 0
fi

# --- Real run ----------------------------------------------------------------
[[ "$KIND" != dmg ]] || codesign "${SIGN_ARGS[@]}" "$ARTIFACT"
[[ "$KIND" != app ]] || ditto -c -k --keepParent "$ARTIFACT" "$SUBMIT"
RESULT="$(mktemp)"
if ! xcrun notarytool submit "$SUBMIT" "${NOTARY_ARGS[@]}" --wait --output-format plist >"$RESULT"; then
  cat "$RESULT" >&2
  die "notarytool submit failed"
fi
STATUS="$(/usr/libexec/PlistBuddy -c 'Print :status' "$RESULT")"
SUBMISSION="$(/usr/libexec/PlistBuddy -c 'Print :id' "$RESULT")"
if [[ "$STATUS" != "Accepted" ]]; then
  xcrun notarytool log "$SUBMISSION" "${NOTARY_ARGS[@]}" >&2 || true
  die "notarization was not accepted ($STATUS), log above"
fi
if [[ "$KIND" != zip ]]; then
  xcrun stapler staple "$ARTIFACT"
  xcrun stapler validate "$ARTIFACT"
  if [[ "$KIND" == dmg ]]; then
    spctl -a -t open --context context:primary-signature -v "$ARTIFACT"
  else
    spctl -a -t exec -v "$ARTIFACT"
  fi
fi
note "notarized: $ARTIFACT"
