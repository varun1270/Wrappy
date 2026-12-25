#!/bin/sh
# Test and build the APK. Requires a JDK 17 and the Android SDK.
set -eu
cd "$(dirname "$0")"
: "${JAVA_HOME:=/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home}"
: "${ANDROID_HOME:=$HOME/Library/Android/sdk}"
export JAVA_HOME ANDROID_HOME
GRADLE=${GRADLE:-$(ls "$HOME"/.gradle/wrapper/dists/gradle-8.14*/*/gradle-8.14*/bin/gradle | head -1)}
"$GRADLE" -q testDebugUnitTest assembleDebug "$@"
echo "$PWD/build/outputs/apk/debug/WrappyLink-debug.apk"
