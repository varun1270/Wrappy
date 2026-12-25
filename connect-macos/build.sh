#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
APP="$ROOT/build/Wrappy Connect.app"
mkdir -p "$APP/Contents/MacOS"
swiftc -swift-version 5 -target "$(uname -m)-apple-macos13.0" -parse-as-library -O "$ROOT/connect-macos/WrappyConnect.swift" -o "$APP/Contents/MacOS/WrappyConnect"
cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.wrappy.connect</string>
<key>CFBundleName</key><string>Wrappy Connect</string>
<key>CFBundleDisplayName</key><string>Wrappy Connect</string>
<key>CFBundleExecutable</key><string>WrappyConnect</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.1</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>Wrappy finds your Android phone on your local network.</string>
</dict></plist>
PLIST
codesign --force --sign - "$APP" >/dev/null
printf '%s\n' "$APP"
