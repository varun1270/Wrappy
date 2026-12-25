#!/bin/sh
# Save a picture of every page of the Mac app, with a simulated phone.
#
# Syntax: link-macos/screens.sh <folder>
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$1" "$WORK/src"
cp "$ROOT/link-macos/Tests/screens.swift" "$WORK/src/main.swift"
sed -i '' "s|#filePath|\"$ROOT/link-macos/Tests/screens.swift\"|" "$WORK/src/main.swift"
cp "$ROOT"/link-macos/Resources/*.webp "$WORK"
PHONE3D=$("$ROOT/link-macos/phone3d.sh" "$WORK")
swiftc -swift-version 5 -target "$(uname -m)-apple-macos15.0" -o "$WORK/wrappy-link-screens" \
    "$ROOT"/link-macos/Sources/{Identity,Connection,Transfer,FileTransfers,Hotspot,Bluetooth,Mirror,Cable,Webcam,Framing,Microphone,PhoneCamera,Display,Pen,Phone,Pairing,MacStatus,Model,Theme,Drag,Leaves,Motion,Phone3D,PhoneScreen,PhoneStage,CameraInstall,CameraPage,Views}.swift \
    "$WORK/src/main.swift" $PHONE3D
"$WORK/wrappy-link-screens" "$WORK" "$1"
