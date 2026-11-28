#!/usr/bin/env bash
set -euo pipefail

# Sign and notarize Kestrel.app for macOS distribution.
# Usage: APPLE_DEVELOPER_ID="Developer ID Application: ..." APPLE_NOTARY_PROFILE="..." ./packaging/macos/sign-and-notarize.sh path/to/Kestrel.app

APP_PATH="${1:-target/release/bundle/Kestrel.app}"
DEV_ID="${APPLE_DEVELOPER_ID:?Set APPLE_DEVELOPER_ID}"
NOTARY_PROFILE="${APPLE_NOTARY_PROFILE:?Set APPLE_NOTARY_PROFILE}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

echo "Signing helper bundles..."
find "$APP_PATH/Contents/Frameworks" -name "*.app" -maxdepth 3 -print0 | while IFS= read -r -d '' helper; do
  codesign --force --options runtime --timestamp \
    --entitlements "$SCRIPT_DIR/entitlements.helper.plist" \
    --sign "$DEV_ID" "$helper"
done

echo "Signing main bundle: $APP_PATH"
codesign --force --deep --options runtime --timestamp \
  --entitlements "$SCRIPT_DIR/entitlements.plist" \
  --sign "$DEV_ID" "$APP_PATH"

codesign --verify --deep --strict --verbose=2 "$APP_PATH"

ZIP_PATH="${APP_PATH%.app}.zip"
rm -f "$ZIP_PATH"
ditto -c -k --keepParent "$APP_PATH" "$ZIP_PATH"

echo "Submitting for notarization..."
xcrun notarytool submit "$ZIP_PATH" --keychain-profile "$NOTARY_PROFILE" --wait

echo "Stapling notarization ticket..."
xcrun stapler staple "$APP_PATH"
spctl --assess --type execute --verbose=2 "$APP_PATH"

echo "Done: $APP_PATH is signed and notarized."
