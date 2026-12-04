#!/usr/bin/env bash
# On-device test for CONFIG_CGROUP2_LITE. Usage: tests/kernel/cg2-lite.sh   (needs adb root)
set -euo pipefail
# set ANDROID_SERIAL when more than one device/emulator is attached
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
NDK=${NDK:-$(ls -d ~/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1)}
# dynamic on purpose: static NDK bionic aborts on <4.14 kernels (MADV_WIPEONFORK)
"$NDK/armv7a-linux-androideabi30-clang" -O2 -o "$ROOT/out/cg2_events_poll" "$ROOT/tests/kernel/cg2_events_poll.c"
adb push "$ROOT/out/cg2_events_poll" /data/local/tmp/ >/dev/null
adb shell 'set -e; M=/data/local/tmp/cg2; mkdir -p $M; mount -t cgroup2 -o memory_recursiveprot none $M
fail() { echo "FAIL: $*"; exit 1; }
[ -z "$(cat $M/cgroup.controllers)" ] || fail controllers
mkdir -p $M/uid_1000/pid_99
sleep 1000 & P=$!; echo $P > $M/uid_1000/pid_99/cgroup.procs
grep -q "^0::/uid_1000/pid_99$" /proc/$P/cgroup || fail proc-cgroup
[ "$(head -1 $M/uid_1000/pid_99/cgroup.events)" = "populated 1" ] || fail populated-1
(sleep 2; kill $P) &
/data/local/tmp/cg2_events_poll $M/uid_1000/pid_99 5000 || fail poll-wakeup
[ "$(head -1 $M/uid_1000/cgroup.events)" = "populated 0" ] || fail parent-populated-0
rmdir $M/uid_1000/pid_99 $M/uid_1000 || fail rmdir
mkdir $M/t; sleep 1000 & Q=$!; echo $Q > $M/t/cgroup.procs
if /data/local/tmp/cg2_events_poll $M/t 1000; then fail spurious-wakeup; fi
kill $Q; sleep 1; rmdir $M/t; umount $M; echo "cg2-lite: ALL PASS"'
