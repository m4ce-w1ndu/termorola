#!/usr/bin/env bash
# Build the camera diagnostics with the NDK (seconds; no Android build). Headers from the 22.2 tree.
# Dynamically linked (static NDK bionic aborts on 3.4, see AGENTS.md).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd); S=$ROOT/src/lineage-22.2
CXX=$(ls -d ~/Android/Sdk/ndk/*/ | tail -1)toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi30-clang++
OUT=$ROOT/out/tests; mkdir -p "$OUT"
for t in hal1_dump rec4k_probe; do
  "$CXX" -O1 -g -Wall -Werror -std=c++17 \
    -isystem "$S/hardware/libhardware/include" -isystem "$S/system/media/camera/include" \
    -isystem "$S/system/core/libcutils/include" -isystem "$S/system/core/libsystem/include" \
    -o "$OUT/$t" "$(dirname "$0")/$t.cpp" -ldl -landroid -static-libstdc++
  echo "$OUT/$t"
done
CC=${CXX%++}
"$CC" -O1 -Wall -Werror -shared -fPIC -o "$OUT/libopenlog.so" "$(dirname "$0")/openlog.c" -ldl
echo "$OUT/libopenlog.so"
