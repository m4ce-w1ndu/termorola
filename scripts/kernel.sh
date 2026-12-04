#!/usr/bin/env bash
# Standalone kernel build (inside the bonsai-build distrobox).
# Usage: scripts/kernel.sh [defconfig|menuconfig|build|clean]   (default: build)
# Output: src/kernel-out/arch/arm/boot/zImage + dts/*.dtb, compile_commands.json in the kernel tree.
set -eo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
KSRC=$ROOT/src/kernel-msm8974
KOUT=$ROOT/src/kernel-out
DEFCONFIG=lineageos_rhine_amami_row_defconfig
TC=$ROOT/src/lineage-18.1/prebuilts/gcc/linux-x86/arm/arm-linux-androideabi-4.9/bin
export ARCH=arm SUBARCH=arm CROSS_COMPILE=$TC/arm-linux-androideabi- KBUILD_BUILD_USER=bonsai KBUILD_BUILD_HOST=bonsai
export CCACHE_DIR=$ROOT/src/.ccache
M="make -C $KSRC O=$KOUT -j$(nproc) CC=ccache\ ${CROSS_COMPILE}gcc"
mkdir -p "$KOUT"
case "${1:-build}" in
  defconfig)  eval $M $DEFCONFIG ;;
  menuconfig) eval $M menuconfig ;;
  clean)      rm -rf "$KOUT" ;;
  build)
    [ -f "$KOUT/.config" ] || eval $M $DEFCONFIG
    if command -v bear >/dev/null; then
      bear --output "$KSRC/compile_commands.json" -- bash -c "$M zImage dtbs" 2>&1 | tee "$ROOT/kernel-build.log"
    else
      eval $M zImage dtbs 2>&1 | tee "$ROOT/kernel-build.log"
    fi
    ls -la "$KOUT/arch/arm/boot/zImage"; ls "$KOUT/arch/arm/boot/" | head ;;
esac
