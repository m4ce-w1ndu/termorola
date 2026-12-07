#!/usr/bin/env bash
# NDK build of the audio tests (seconds). Dynamically linked (see AGENTS.md).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CC=$(ls -d ~/Android/Sdk/ndk/*/ | tail -1)toolchains/llvm/prebuilt/linux-x86_64/bin/armv7a-linux-androideabi30-clang
OUT=$ROOT/out/tests; mkdir -p "$OUT"
"$CC" -O1 -Wall -Werror -o "$OUT/tone" "$(dirname "$0")/tone.c" -laaudio -lm
echo "$OUT/tone"
