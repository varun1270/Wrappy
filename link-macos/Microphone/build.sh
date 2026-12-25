#!/bin/sh
# Build "Wrappy Microphone.driver", in the folder given.
#
# Syntax: link-macos/Microphone/build.sh <folder>
#
# WRAPPY_SIGN is the certificate to use, as for link-macos/build.sh. It is installed by Wrappy Link.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
DRIVER="$1/Wrappy Microphone.driver"
rm -rf "$DRIVER"
mkdir -p "$DRIVER/Contents/MacOS"
clang -O2 -Wall -Werror -bundle -fvisibility=hidden -mmacosx-version-min=15.0 -arch arm64 -arch x86_64 \
    -framework CoreAudio -framework CoreFoundation "$HERE/Driver.c" -o "$DRIVER/Contents/MacOS/WrappyMicrophone"
cp "$HERE/Info.plist" "$DRIVER/Contents/"
codesign --force --sign "${WRAPPY_SIGN:--}" "$DRIVER" 2>/dev/null
codesign --verify --strict "$DRIVER"
printf '%s\n' "$DRIVER"
