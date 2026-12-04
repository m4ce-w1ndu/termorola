#!/usr/bin/env bash
# Pack src/kernel-out (zImage + DTBs) with the ramdisk/header of a reference boot.img.
# Usage: scripts/mkboot.sh [reference boot.img] [extra cmdline]
#   default reference: backup/partitions-20261204/boot.img (lin18 18.1 as installed)
# Output: out/bonsai-boot.img   ->  test with: fastboot boot out/bonsai-boot.img  (RAM only, not flashed)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
REF=${1:-$ROOT/backup/partitions-20261204/boot.img}
KOUT=$ROOT/src/kernel-out
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
[ -x "$ROOT/tools/dtbToolLineage" ] || gcc -O2 -o "$ROOT/tools/dtbToolLineage" "$ROOT/src/lineage-18.1/system/tools/dtbtool/dtbtool.c"
mkdir -p "$W/dtbs" "$ROOT/out"
cp "$KOUT"/arch/arm/boot/*.dtb "$W/dtbs/"
"$ROOT/tools/dtbToolLineage" -s 2048 -p "$KOUT/scripts/dtc/" -o "$W/dt.img" "$W/dtbs/" >/dev/null
python3 -I "$ROOT/scripts/bootimg.py" unpack "$REF" "$W/ref" >/dev/null
python3 -I "$ROOT/scripts/bootimg.py" pack "$W/ref" "$ROOT/out/bonsai-boot.img" \
  --kernel "$KOUT/arch/arm/boot/zImage" --dt "$W/dt.img" --cmdline-append "${2:-}"
strings "$KOUT/arch/arm/boot/Image" | grep -m1 '^Linux version' || true
