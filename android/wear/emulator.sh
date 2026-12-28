#!/bin/sh
# Akıllı saat öykünücüsünü açar: emulator.sh [small|large] [emulator seçenekleri]. Saatin verisi build/android/avd'dedir.
set -eu
size=${1:-large}
[ $# -gt 0 ] && shift
name=vakit-$size-$WATCH_API
image=$(cd "$ANDROID_HOME" && echo system-images/android-"$WATCH_API"/*/x86_64 | tr / ';')
export ANDROID_AVD_HOME="$PWD/build/android/avd"
mkdir -p "$ANDROID_AVD_HOME"
[ -d "$ANDROID_AVD_HOME/$name.avd" ] || echo no | avdmanager create avd -n "$name" -k "$image" -d "wearos_${size}_round"
exec emulator -avd "$name" -no-snapshot -no-boot-anim -no-audio "$@"
