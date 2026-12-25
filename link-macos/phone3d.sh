#!/bin/sh
# Build the C part of the Mac app as a library: the 3D phones of Wrappy and the virtual display.
#
# Syntax: link-macos/phone3d.sh <folder>
#
# Print the options to give to swiftc.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
APP="$ROOT/app/src"
if [ ! -f "$ROOT/build/app/config.h" ]; then
    echo "$ROOT/build/app/config.h does not exist: build Wrappy first" >&2
    exit 1
fi
mkdir -p "$1/phone3d"
cd "$1/phone3d"
for file in "$ROOT/link-macos/Sources/PhoneBridge.c" "$APP"/phone3d_{backs,model,paint,skin}.c "$APP"/util/{thread,tick}.c; do
    # one after the other, to stop at the first error
    clang -std=c11 -O2 -Wall -mmacosx-version-min=15.0 -I"$APP" -I"$ROOT/build/app" $(pkg-config --cflags sdl3) -c "$file"
done
clang -fobjc-arc -O2 -Wall -mmacosx-version-min=15.0 -c "$ROOT/link-macos/Sources/VirtualDisplay.m"
rm -f libphone3d.a
ar rcs libphone3d.a ./*.o
echo "-import-objc-header $ROOT/link-macos/Sources/PhoneBridge.h -L$PWD -lphone3d $(pkg-config --libs-only-L --libs-only-l sdl3)"
