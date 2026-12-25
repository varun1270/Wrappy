#!/bin/bash
# Build Wrappy.app for this Mac, using the libraries installed by Homebrew.
#
# Syntax: release/build_macos_app.sh <wrappy-server>
set -ex
cd "$(dirname ${BASH_SOURCE[0]})"
cd .. # root project dir

if [[ $# != 1 ]]
then
    echo "Syntax: $0 <path to wrappy-server>" >&2
    exit 1
fi

SERVER="$1"
BUILD_DIR="build-macos-app"
APP="$BUILD_DIR/dist/Wrappy.app"

if [[ ! -f "$SERVER" ]]
then
    echo "The server \"$SERVER\" does not exist." >&2
    exit 1
fi

if [[ ! -d "$BUILD_DIR" ]]
then
    meson setup "$BUILD_DIR" --buildtype=release -Dcompile_server=false
fi
ninja -C "$BUILD_DIR"

VERSION="$(sed -n "s/^ *version: '\(.*\)',/\1/p" meson.build)"

rm -rf "$BUILD_DIR/dist"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
sed "s/@VERSION@/$VERSION/" app/data/wrappy-macos-Info.plist \
    > "$APP/Contents/Info.plist"
install -m 755 app/data/wrappy-macos-launcher.sh \
    "$APP/Contents/MacOS/wrappy-launcher"
install -m 755 "$BUILD_DIR/app/wrappy" "$APP/Contents/MacOS/wrappy"
cp app/data/wrappy.png app/data/disconnected.png LICENSE \
    "$APP/Contents/Resources/"
cp "$SERVER" "$APP/Contents/Resources/wrappy-server"

ICONSET="$BUILD_DIR/dist/wrappy.iconset"
mkdir -p "$ICONSET"
for size in 16 32 128 256
do
    sips -z $size $size app/data/wrappy.png \
        --out "$ICONSET/icon_${size}x${size}.png"
done
for size in 16 32 128
do
    sips -z $((size * 2)) $((size * 2)) app/data/wrappy.png \
        --out "$ICONSET/icon_${size}x${size}@2x.png"
done
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/wrappy.icns"
rm -r "$ICONSET"

codesign --force --sign - "$APP/Contents/MacOS/wrappy"
codesign --force --sign - "$APP"
codesign --verify --strict "$APP"

echo "Generated $APP"
