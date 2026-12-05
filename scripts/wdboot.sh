#!/usr/bin/env bash
# Wrap a boot.img's ramdisk /init with the watchdog (scripts/initwd.c) for RAM-only test boots.
# Usage: scripts/wdboot.sh [boot.img] [seconds]   -> out/boot-watchdog.img
#   fastboot boot out/boot-watchdog.img ; if the boot hangs or init aborts, the phone lands in
#   fastboot with the RAM console intact: fastboot boot <a recovery with adb>, adb shell cat /proc/last_kmsg
# Needs: 22.2 tree built (clang, mkbootfs). Never flash the result.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
L=$ROOT/src/lineage-22.2; IMG=${1:-$L/out/target/product/amami/boot.img}; SECS=${2:-180}
CL=$(ls -d "$L"/prebuilts/clang/host/linux-x86/clang-r* | tail -1)/bin
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
sed "s/^#define WD_SECS .*/#define WD_SECS $SECS/" "$ROOT/scripts/initwd.c" > "$W/initwd.c"
"$CL/clang" --target=armv7a-linux-eabi -marm -O2 -ffreestanding -fno-stack-protector -nostdlib -static \
  -fuse-ld=lld -Wl,-e,_start -o "$W/initwd" "$W/initwd.c"
python3 -I "$ROOT/scripts/bootimg.py" unpack "$IMG" "$W/u" >/dev/null
gzip -dc "$W/u/ramdisk" > "$W/rd.cpio"
python3 -I "$ROOT/scripts/cpio_replace.py" "$W/rd.cpio" "$W/rd2.cpio" init "$W/initwd" 750
gzip -9 < "$W/rd2.cpio" > "$W/rd.img"
mkdir -p "$ROOT/out"
python3 -I "$ROOT/scripts/bootimg.py" pack "$W/u" "$ROOT/out/boot-watchdog.img" --ramdisk "$W/rd.img" >/dev/null
echo "$ROOT/out/boot-watchdog.img (watchdog ${SECS}s)"
