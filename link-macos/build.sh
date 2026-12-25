#!/bin/sh
# Build "Wrappy Link.app", which contains the wrappy binary given (or the one of build/).
#
# Syntax: link-macos/build.sh [<wrappy binary>]
#
# Set WRAPPY_SIGN to the certificate to use (see "security find-identity -v -p codesigning"):
# without it, macOS asks again for its permissions after each build.
#
# The app installs the webcam if Camera/build.sh was run before, with an Apple team.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
WRAPPY=${1:-$ROOT/build/app/wrappy}
APP="$ROOT/build/Wrappy Link.app"
if [ ! -x "$WRAPPY" ]; then
    echo "$WRAPPY does not exist: build Wrappy first" >&2
    exit 1
fi
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
PHONE3D=$("$ROOT/link-macos/phone3d.sh" "$WORK")
swiftc -swift-version 5 -target "$(uname -m)-apple-macos15.0" -parse-as-library -O \
    "$ROOT"/link-macos/Sources/*.swift $PHONE3D -o "$APP/Contents/MacOS/WrappyLink"
install -m 755 "$WRAPPY" "$APP/Contents/MacOS/wrappy"
cp "$ROOT/app/data/wrappy.png" "$ROOT/app/data/disconnected.png" "$ROOT/LICENSE" \
    "$ROOT"/link-macos/Resources/*.webp "$APP/Contents/Resources/"

WRAPPY_SIGN="${WRAPPY_SIGN:--}" "$ROOT/link-macos/Microphone/build.sh" "$APP/Contents/Resources" >/dev/null
CAMERA="$ROOT/build/camera/work/Build/Products/Release/Wrappy Camera Test.app"
if codesign --verify --strict "$CAMERA" 2>/dev/null; then
    ditto "$CAMERA" "$APP/Contents/Resources/Wrappy Camera Test.app"
else
    echo "Without the webcam: it is not built, or not signed" >&2
fi

ICONSET=$(mktemp -d)/link.iconset
mkdir "$ICONSET"
for size in 16 32 128 256; do
    sips -z $size $size "$ROOT/app/data/wrappy.png" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/link.icns"
rm -r "$(dirname "$ICONSET")"

cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.wrappy.link</string>
<key>CFBundleName</key><string>Wrappy Link</string>
<key>CFBundleDisplayName</key><string>Wrappy Link</string>
<key>CFBundleExecutable</key><string>WrappyLink</string>
<key>CFBundleIconFile</key><string>link</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.0</string>
<key>LSMinimumSystemVersion</key><string>15.0</string>
<key>NSHighResolutionCapable</key><true/>
<key>LSFileQuarantineEnabled</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>Wrappy Link connects to the phone you paired, on your local network.</string>
<key>NSCameraUsageDescription</key><string>macOS requires it to give the picture of your phone to Wrappy Camera. Wrappy Link does not use the camera of this Mac.</string>
<key>NSMicrophoneUsageDescription</key><string>macOS requires it to give the sound of your phone to Wrappy Microphone. Wrappy Link does not use the microphone of this Mac.</string>
<key>NSBluetoothAlwaysUsageDescription</key><string>Wrappy Link uses Bluetooth to estimate how close your phone is and to request its hotspot when Wi-Fi is unavailable.</string>
<key>NSLocationUsageDescription</key><string>macOS requires it to join the hotspot of your phone. Wrappy Link does not use your location.</string>
<key>NSLocationWhenInUseUsageDescription</key><string>macOS requires it to join the hotspot of your phone. Wrappy Link does not use your location.</string>
<key>NSBonjourServices</key><array><string>_wrappylink._tcp</string></array>
</dict></plist>
PLIST
codesign --force --sign "${WRAPPY_SIGN:--}" "$APP/Contents/MacOS/wrappy" 2>/dev/null
codesign --force --sign "${WRAPPY_SIGN:--}" "$APP" 2>/dev/null
codesign --verify --strict "$APP"
printf '%s\n' "$APP"
