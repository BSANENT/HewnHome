#!/usr/bin/env bash
# Builds HewnHome.dmg from a Release build of HewnHome.app.
#
#   packaging/macos/make-dmg.sh <path/to/HewnHome.app> <output.dmg>
#
# Signing and notarizing happen only when these are set (for example as
# GitHub Actions secrets); without them you get an ad-hoc signed .dmg that
# opens with right-click > Open:
#   MACOS_SIGN_IDENTITY   "Developer ID Application: Your Name (TEAMID)"
#   APPLE_ID              the Apple ID email used for notarizing
#   APPLE_TEAM_ID         10-character team id
#   APPLE_APP_PASSWORD    an app-specific password for that Apple ID
set -euo pipefail

APP="$1"
DMG="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"

# Copy Qt's frameworks and plugins into the bundle.
macdeployqt "$APP" -always-overwrite

if [[ -n "${MACOS_SIGN_IDENTITY:-}" ]]; then
  echo "Signing with $MACOS_SIGN_IDENTITY"
  codesign --force --deep --timestamp --options runtime \
    --entitlements "$HERE/entitlements.plist" \
    --sign "$MACOS_SIGN_IDENTITY" "$APP"
else
  echo "No signing identity; signing ad hoc"
  codesign --force --deep --sign - "$APP"
fi
codesign --verify --deep --strict --verbose=2 "$APP"

# A plain disk image with the app and a shortcut to Applications.
STAGE="$(mktemp -d)"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
rm -f "$DMG"
hdiutil create -volname "HewnHome" -srcfolder "$STAGE" -ov -format UDZO "$DMG"
rm -rf "$STAGE"

if [[ -n "${MACOS_SIGN_IDENTITY:-}" ]]; then
  codesign --force --timestamp --sign "$MACOS_SIGN_IDENTITY" "$DMG"
fi

if [[ -n "${MACOS_SIGN_IDENTITY:-}" && -n "${APPLE_ID:-}" && -n "${APPLE_TEAM_ID:-}" && -n "${APPLE_APP_PASSWORD:-}" ]]; then
  echo "Notarizing"
  xcrun notarytool submit "$DMG" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" \
    --password "$APPLE_APP_PASSWORD" --wait
  xcrun stapler staple "$DMG"
  spctl --assess --type open --context context:primary-signature --verbose=2 "$DMG"
else
  echo "Not notarized (Apple ID secrets not set)"
fi
echo "Made $DMG"
