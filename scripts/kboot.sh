#!/usr/bin/env bash
# RAM-boot the freshly built kernel on the phone (nothing is flashed) and wait for adb root.
#   scripts/kboot.sh [ref boot.img]     default ref: the 18.1 build's boot.img
# Needs ANDROID_SERIAL when more than one device is attached.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
REF=${1:-$(ls -d "$ROOT"/src/lineage-18.1/out/target/product/amami/obj/PACKAGING/target_files_intermediates/*/IMAGES | head -1)/boot.img}
FASTBOOT=$ROOT/src/lineage-18.1/out/host/linux-x86/bin/fastboot
SERIAL=${ANDROID_SERIAL:-$(adb get-serialno)}

"$ROOT/scripts/mkboot.sh" "$REF" >/dev/null
adb reboot bootloader
for _ in $(seq 1 30); do "$FASTBOOT" devices | grep -q "$SERIAL" && break; sleep 2; done
"$FASTBOOT" -s "$SERIAL" boot "$ROOT/out/bonsai-boot.img"
timeout 240 adb wait-for-device
for _ in $(seq 1 100); do
  [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 3
done
adb root >/dev/null; sleep 3; adb wait-for-device
adb shell uname -v
