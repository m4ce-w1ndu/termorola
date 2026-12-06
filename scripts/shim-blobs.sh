#!/usr/bin/env bash
# Apply TARGET_LD_SHIM_LIBS to the vendor blobs with patchelf --add-needed.
# LineageOS 22.2's linker no longer has LD_SHIM_LIBS, so the shim lists in the BoardConfigs are
# dead: the blobs must name their shims themselves (what extract-files' blob_fixup does on newer
# devices). Idempotent; run after (re-)extracting blobs, then commit the vendor tree.
# Usage: scripts/shim-blobs.sh [lineage-22.2]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
S=$ROOT/src/${1:-lineage-22.2}
PE=$S/prebuilts/extract-tools/linux-x86/bin/patchelf-0_18
RE=$S/prebuilts/clang/host/linux-x86/llvm-binutils-stable/llvm-readelf
VENDOR="$S/vendor/sony/rhine-common/proprietary $S/vendor/sony/msm8974-common/proprietary $S/vendor/sony/amami/proprietary"
# "blob|shim" pairs, as written in the BoardConfigs (continuation lines joined)
pairs=$(cat "$S/device/sony/rhine-common/BoardConfigCommon.mk" "$S/device/sony/msm8974-common/BoardConfigCommon.mk" |
  sed -n '/^TARGET_LD_SHIM_LIBS/,/^[^[:space:]]*$/p' | tr -d '\\' | grep -oE '/system/[^ |]+\|[^ ]+')
for p in $pairs; do
  blob=${p%%|*}; shim=$(basename "${p#*|}")
  rel=${blob#/system/}                        # vendor/bin/x, lib/hw/x, ...
  f=""; for v in $VENDOR; do [ -f "$v/$rel" ] && f=$v/$rel && break; done
  if [ -z "$f" ]; then echo "skip (no blob): $blob"; continue; fi
  if "$RE" -d "$f" | grep -q "NEEDED.*\[$shim\]"; then echo "ok   $rel <- $shim"; continue; fi
  "$PE" --add-needed "$shim" "$f"
  echo "add  $rel <- $shim"
done
