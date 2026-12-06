#!/usr/bin/env bash
# Standalone kernel build (inside the bonsai-build distrobox).
# Usage: scripts/kernel.sh [defconfig|menuconfig|build|clean|prebuilt]   (default: build)
# Output: src/kernel-out/arch/arm/boot/zImage + dts/*.dtb, compile_commands.json in the kernel tree.
# prebuilt: copy zImage + a Qualcomm dt.img into src/lineage-22.2/kernel/sony/termorola-prebuilt/,
#           where the 22.2 device tree picks them up (TARGET_PREBUILT_KERNEL; 22.2 has no GCC for 3.4).
set -eo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
KSRC=$ROOT/src/kernel-msm8974
KOUT=$ROOT/src/kernel-out
DEFCONFIG=lineageos_rhine_amami_row_defconfig
# GCC 4.9 (3.4 does not build with clang): the 18.1 tree's copy, else a standalone clone
TC=$ROOT/src/lineage-18.1/prebuilts/gcc/linux-x86/arm/arm-linux-androideabi-4.9/bin
if [ ! -x "$TC/arm-linux-androideabi-gcc" ]; then
  TC=$ROOT/src/gcc-4.9/bin
  [ -x "$TC/arm-linux-androideabi-gcc" ] || git clone --depth 1 -b lineage-18.1 \
    https://github.com/LineageOS/android_prebuilts_gcc_linux-x86_arm_arm-linux-androideabi-4.9 "$ROOT/src/gcc-4.9"
fi
export ARCH=arm SUBARCH=arm CROSS_COMPILE=$TC/arm-linux-androideabi- KBUILD_BUILD_USER=bonsai KBUILD_BUILD_HOST=bonsai
export CCACHE_DIR=$ROOT/src/.ccache
M="make -C $KSRC O=$KOUT -j$(nproc) CC=ccache\ ${CROSS_COMPILE}gcc"
mkdir -p "$KOUT"
case "${1:-build}" in
  defconfig)  eval $M $DEFCONFIG ;;
  menuconfig) eval $M menuconfig ;;
  clean)      rm -rf "$KOUT" ;;
  prebuilt)
    P=$ROOT/src/lineage-22.2/kernel/sony/termorola-prebuilt; mkdir -p "$P" "$ROOT/tools"
    [ -x "$ROOT/tools/dtbToolLineage" ] || gcc -O2 -o "$ROOT/tools/dtbToolLineage" "$ROOT/scripts/dtbtool/dtbtool.c"
    W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; cp "$KOUT"/arch/arm/boot/*.dtb "$W/"
    "$ROOT/tools/dtbToolLineage" -s 2048 -p "$KOUT/scripts/dtc/" -o "$P/dt.img" "$W/" >/dev/null
    cp "$KOUT/arch/arm/boot/zImage" "$P/zImage"
    # kernel source for Lineage's generated uapi headers (TARGET_KERNEL_SOURCE in msm8974-common)
    ln -sfn ../../../kernel-msm8974 "$ROOT/src/lineage-22.2/kernel/sony/msm8974"
    # grep -m1 closes the pipe early: SIGPIPE for strings must not fail the step under pipefail
    { strings "$KOUT/arch/arm/boot/Image" | grep -m1 "^Linux version"; } || true; ls -la "$P" ;;
  build)
    [ -f "$KOUT/.config" ] || eval $M $DEFCONFIG
    if command -v bear >/dev/null; then
      bear --output "$KSRC/compile_commands.json" -- bash -c "$M zImage dtbs" 2>&1 | tee "$ROOT/kernel-build.log"
    else
      eval $M zImage dtbs 2>&1 | tee "$ROOT/kernel-build.log"
    fi
    ls -la "$KOUT/arch/arm/boot/zImage"; ls "$KOUT/arch/arm/boot/" | head ;;
esac
