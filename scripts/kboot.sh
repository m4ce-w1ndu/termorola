#!/usr/bin/env bash
# RAM-boot the freshly built kernel on the phone (nothing is flashed) and wait for adb root.
#   scripts/kboot.sh [ref boot.img] [extra cmdline]   default ref: the 18.1 build's boot.img
#   e.g. scripts/kboot.sh "" "uname_release="        (report the real 3.4 release)
# Needs ANDROID_SERIAL when more than one device is attached.
# Fails if the phone comes up on another kernel (a boot failure there means init rebooted
# into the flashed kernel, so "booted" alone proves nothing).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
REF=${1:-}; REF=${REF:-$(ls -d "$ROOT"/src/lineage-18.1/out/target/product/amami/obj/PACKAGING/target_files_intermediates/*/IMAGES | head -1)/boot.img}
FASTBOOT=$ROOT/src/lineage-18.1/out/host/linux-x86/bin/fastboot
SERIAL=${ANDROID_SERIAL:-$(adb get-serialno)}

"$ROOT/scripts/mkboot.sh" "$REF" "${2:-}" >/dev/null
WANT=$(sed -n 's/^#define UTS_VERSION "\(.*\)"$/\1/p' "$ROOT/src/kernel-out/include/generated/compile.h")
adb shell sync 2>/dev/null || true   # pushed files may still be in the page cache
adb reboot bootloader
for _ in $(seq 1 30); do "$FASTBOOT" devices | grep -q "$SERIAL" && break; sleep 2; done
"$FASTBOOT" -s "$SERIAL" boot "$ROOT/out/bonsai-boot.img"
timeout 240 adb wait-for-device
for _ in $(seq 1 100); do
  [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 3
done
adb root >/dev/null; sleep 3; adb wait-for-device
GOT=$(adb shell cat /proc/version | tr -d '\r')
case "$GOT" in
  *"$WANT"*) adb shell uname -rv ;;
  *) echo "kboot: phone is NOT running the new kernel (want '$WANT'):" >&2; echo "  $GOT" >&2
     adb shell cat /proc/last_kmsg 2>/dev/null | grep -E 'Reboot start|reboot_on_failure|Kernel panic|Internal error' >&2 || true
     exit 1 ;;
esac
