#!/bin/bash
# The macOS download: PUDForge.app, signed, in a zip (ditto keeps the modes and the signature that a plain zip would
# lose), notarized by Apple and stapled when the secrets are there. After StarDraft's tools/ci/mac_dist.sh, without
# its disk image.
#
# usage: packaging/macos/mac_dist.sh <build/PUDForge.app> <out.zip>
#
# The environment gives the secrets (GitHub: the repository's secrets, docs/releasing.md "Signing for macOS"; all
# empty in a fork, a pull request or a preview):
#   APPLE_CERT_P12        the Developer ID Application certificate and its key, a .p12 file in base64
#   APPLE_CERT_PASSWORD   the .p12 file's password
#   APPLE_ID, APPLE_TEAM_ID, APPLE_APP_PASSWORD   the Apple ID, its team and an app-specific password, for notarytool
#   MAC_SIGN_IDENTITY     (a local build, without the secrets) a code signing identity of the user's keychain
# With the certificate: signed with the Developer ID, the hardened runtime and a timestamp; with the Apple ID too, the
# zip is notarized, the ticket stapled to the app and the zip made again. Without the certificate: signed ad hoc, and
# a line says that signing and notarization were skipped (macOS then asks before it opens the app the first time).
set -euo pipefail

src=$1
zip=$2
case "$zip" in /*) ;; *) zip="$PWD/$zip" ;; esac
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/pudforge-dist.XXXXXX")
app="$work/PUDForge.app"
keychain=""
cleanup() {
    if [ -n "$keychain" ]; then security delete-keychain "$keychain" >/dev/null 2>&1 || true; fi
    rm -rf "$work"
}
trap cleanup EXIT

ditto "$src" "$app"
"$app/Contents/MacOS/PUDForge" --version
plutil -lint "$app/Contents/Info.plist"
ls "$app/Contents/Resources/res/"atlas-*.png >/dev/null

# --- The certificate: a keychain of this run's own ---------------------------------------------------------------
identity="-"
local_identity=""
if [ -n "${APPLE_CERT_P12:-}" ] && [ -n "${APPLE_CERT_PASSWORD:-}" ]; then
    keychain="$work/signing.keychain-db"
    keychainPassword=$(uuidgen)
    security create-keychain -p "$keychainPassword" "$keychain"
    security set-keychain-settings -lut 3600 "$keychain"
    security unlock-keychain -p "$keychainPassword" "$keychain"
    printf '%s' "$APPLE_CERT_P12" | base64 --decode > "$work/cert.p12"
    security import "$work/cert.p12" -k "$keychain" -P "$APPLE_CERT_PASSWORD" -f pkcs12 -T /usr/bin/codesign
    rm -f "$work/cert.p12"
    security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$keychainPassword" "$keychain" >/dev/null
    # (codesign finds the identity in the search list)
    # shellcheck disable=SC2046
    security list-keychains -d user -s "$keychain" $(security list-keychains -d user | tr -d '"')
    identity=$(security find-identity -v -p codesigning "$keychain" | sed -nE 's/.*"(Developer ID Application:[^"]*)".*/\1/p' | head -n 1)
    if [ -z "$identity" ]; then
        echo "::error::APPLE_CERT_P12 has no Developer ID Application certificate"
        exit 1
    fi
    echo "Signing with: $identity"
elif [ -n "${MAC_SIGN_IDENTITY:-}" ]; then
    identity="$MAC_SIGN_IDENTITY"
    local_identity=1
    echo "Signing with the local identity: $identity"
else
    echo "Signing skipped: the secrets APPLE_CERT_P12 and APPLE_CERT_PASSWORD are not set. The app is signed ad hoc."
fi

# --- The app ---------------------------------------------------------------------------------------------------------
# (the linker signs only the program; the resources are copied in after it, so the bundle is signed as a whole here)
if [ "$identity" = "-" ]; then
    codesign --force --options runtime --timestamp=none --sign - "$app"
elif [ -n "$local_identity" ]; then
    codesign --force --options runtime --timestamp=none --sign "$identity" "$app"
else
    codesign --force --options runtime --timestamp --sign "$identity" --keychain "$keychain" "$app"
fi
codesign --verify --strict --deep --verbose=2 "$app"
codesign --display --verbose=2 "$app" 2>&1 | grep -E "^(Identifier|Authority|Signature|CodeDirectory)" || true

rm -f "$zip"
ditto -c -k --keepParent "$app" "$zip"

# --- Notarization ----------------------------------------------------------------------------------------------------
if [ "$identity" != "-" ] && [ -z "$local_identity" ]; then
    if [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ]; then
        xcrun notarytool submit "$zip" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD" \
            --wait --timeout 30m --output-format json | tee "$work/notary.json"
        status=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("status", ""))' "$work/notary.json")
        if [ "$status" != "Accepted" ]; then
            id=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1])).get("id", ""))' "$work/notary.json")
            if [ -n "$id" ]; then
                xcrun notarytool log "$id" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD" || true
            fi
            echo "::error::Apple did not notarize the app ($status)"
            exit 1
        fi
        # The ticket goes on the app (a zip cannot carry one), then the zip is made again with it.
        xcrun stapler staple "$app"
        xcrun stapler validate "$app"
        spctl --assess --type execute --verbose=2 "$app"
        rm -f "$zip"
        ditto -c -k --keepParent "$app" "$zip"
        echo "Notarized: $zip"
    else
        echo "Notarization skipped: the secrets APPLE_ID, APPLE_TEAM_ID and APPLE_APP_PASSWORD are not set."
    fi
else
    echo "Notarization skipped: the app is not signed with a Developer ID."
fi
ls -l "$zip"
