#!/bin/sh
# Check the Mac side with a simulated phone. A Wrappy window is open for some
# seconds, but not on the screen.
#
# Syntax: link-macos/test.sh [<seconds>]
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
clang -fobjc-arc -Wall -mmacosx-version-min=15.0 -c "$ROOT/link-macos/Sources/VirtualDisplay.m" -o "$WORK/display.o"
swiftc -swift-version 5 -target "$(uname -m)-apple-macos15.0" -o "$WORK/tests" \
    "$ROOT"/link-macos/Sources/{Identity,Connection,Transfer,FileTransfers,Hotspot,Bluetooth,Mirror,Cable,Webcam,Framing,Microphone,PhoneCamera,Display,Pen,Phone,Pairing,MacStatus,CameraInstall}.swift \
    "$ROOT"/link-macos/Tests/main.swift \
    -import-objc-header "$ROOT/link-macos/Sources/VirtualDisplay.h" "$WORK/display.o"
"$ROOT/link-macos/Microphone/build.sh" "$WORK" >/dev/null
clang -Wall -Wno-nonnull -framework CoreAudio -framework CoreFoundation "$ROOT/link-macos/Tests/microphone.c" -o "$WORK/microphone"
"$WORK/microphone" "$WORK/Wrappy Microphone.driver"
SDL_VIDEO_DRIVER=dummy "$WORK/tests" "$WORK" "$ROOT/build/app/wrappy" "$ROOT/app/data" "${1:-6}" || { cat "$WORK"/*.log; exit 1; }
