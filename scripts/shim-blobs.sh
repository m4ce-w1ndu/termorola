#!/usr/bin/env bash
# Apply TARGET_LD_SHIM_LIBS to the vendor blobs with patchelf --add-needed.
# LineageOS 22.2's linker no longer has LD_SHIM_LIBS, so the shim lists in the BoardConfigs are
# dead: the blobs must name their shims themselves (what extract-files' blob_fixup does on newer
# devices). The shims go first in DT_NEEDED, in list order, so their symbols win over the
# libraries they replace. Idempotent; run after (re-)extracting blobs, then commit the vendor tree.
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
# group the shims per blob, keeping BoardConfig order
declare -A shims; order=()
for p in $pairs; do
  blob=${p%%|*}; shim=$(basename "${p#*|}")
  [ -n "${shims[$blob]+x}" ] || order+=("$blob")
  shims[$blob]="${shims[$blob]:-} $shim"
done
for blob in "${order[@]}"; do
  want=(${shims[$blob]})
  rel=${blob#/system/}                        # vendor/bin/x, lib/hw/x, ...
  f=""; for v in $VENDOR; do [ -f "$v/$rel" ] && f=$v/$rel && break; done
  if [ -z "$f" ]; then echo "skip (no blob): $blob"; continue; fi
  have=($("$RE" -d "$f" | awk '/NEEDED/{gsub(/[][]/,"",$NF); print $NF}'))
  # the shims must come first, in list order: they override what later libraries define
  # (e.g. libshim_cald's old-layout SensorManager over Android 15's libsensor)
  if [ "${have[*]:0:${#want[@]}}" = "${want[*]}" ]; then echo "ok   $rel <- ${want[*]}"; continue; fi
  for s in "${want[@]}"; do
    printf '%s\n' "${have[@]}" | grep -qx "$s" && "$PE" --remove-needed "$s" "$f"
  done
  # patchelf --add-needed prepends: add in reverse to end up in list order
  for ((i=${#want[@]}-1; i>=0; i--)); do "$PE" --add-needed "${want[$i]}" "$f"; done
  echo "set  $rel <- ${want[*]}"
done
