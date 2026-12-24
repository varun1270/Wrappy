#!/bin/bash
set -ex
cd "$(dirname ${BASH_SOURCE[0]})"
. build_common

cd "$OUTPUT_DIR"
sha256sum "wrappy-server-$VERSION" \
    "wrappy-linux-x86_64-$VERSION.tar.gz" \
    "wrappy-win32-$VERSION.zip" \
    "wrappy-win64-$VERSION.zip" \
    "wrappy-winarm64-$VERSION.zip" \
    "wrappy-macos-aarch64-$VERSION.tar.gz" \
    "wrappy-macos-x86_64-$VERSION.tar.gz" \
        | tee SHA256SUMS.txt
echo "Release checksums generated in $PWD/SHA256SUMS.txt"
