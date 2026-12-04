#!/usr/bin/env bash
# Run Android 15's (LineageOS 22.2) netbpfload and BPF programs against the kernel, on the
# LineageOS 18.1 test system. Needs: adb root, a RAM boot (it bind-mounts over the Tethering apex),
# and the 22.2 modules built (see build-modules.sh). Exit code: netbpfload's (0 = everything loaded).
#   tests/kernel/android15/netbpfload.sh           (kernel reports 4.14: the default)
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/../../.." && pwd); ROOT=${ROOT#/run/host}
O=$ROOT/src/lineage-22.2/out
NDK=${NDK:-$(ls -d ~/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1)}
CLANG=$(sed -n 's/.*ClangDefaultVersion *= *"\(clang-r[0-9a-z]*\)".*/\1/p' "$ROOT/src/lineage-22.2/build/soong/cc/config/global.go")
S=$ROOT/out/nbl; rm -rf "$S"; mkdir -p "$S/lib" "$S/etc"
cp "$O"/soong/.intermediates/packages/modules/Connectivity/bpf/loader/netbpfload/android_arm_armv7-a-neon_apex30/netbpfload "$S/" &&
cp "$O"/soong/.intermediates/system/libbase/libbase/android_arm_armv7-a-neon_shared_apex30/libbase.so "$S/lib/" &&
cp "$ROOT/src/lineage-22.2/prebuilts/clang/host/linux-x86/$CLANG/android_libc++/platform/arm/lib/libc++.so" "$S/lib/" &&
cp -r "$O"/target/product/generic/system/etc/bpf "$S/etc/" || { echo "22.2 modules missing: run build-modules.sh"; exit 100; }
"$NDK/armv7a-linux-androideabi30-clang" -shared -fPIC -O2 -o "$S/nbl_shim.so" "$ROOT/tests/kernel/android15/nbl_shim.c" || exit 100

adb shell 'umount /apex/com.android.tethering 2>/dev/null; rm -rf /data/local/tmp/nbl' 
adb push "$S" /data/local/tmp/ >/dev/null
adb shell 'mount --bind /data/local/tmp/nbl /apex/com.android.tethering && chmod 755 /data/local/tmp/nbl/netbpfload && dmesg -c >/dev/null
  cd /data/local/tmp/nbl && LD_LIBRARY_PATH=$PWD/lib LD_PRELOAD=$PWD/nbl_shim.so NBL_UNAME="'"${NBL_UNAME:-}"'" ./netbpfload; echo "rc=$?" > /data/local/tmp/nbl/rc'
RC=$(adb shell cat /data/local/tmp/nbl/rc | tr -d '\r'); RC=${RC#rc=}
LOG=$(adb shell dmesg | tr -d '\r' | grep 'NetBpfLoad')
echo "$LOG" | grep -E 'NetBpfLoad v|requires kernel|Unsupported kernel'
echo "$LOG" | sed -nE 's/.*BPF_PROG_LOAD call for .*\/([^/]+\.o) \(([^)]+)\) returned .*fd: -?[0-9]+ \((.*)\)$/  \3  \1 \2/p'
echo "$LOG" | grep -E 'failed|Failed|CRITICAL|optional' | grep -v 'NetBpfLoad v'
echo "programs pinned: $(adb shell 'ls /sys/fs/bpf/tethering /sys/fs/bpf/netd_shared /sys/fs/bpf/net_shared /sys/fs/bpf/netd_readonly /sys/fs/bpf/net_private 2>/dev/null' | grep -c '^prog_')" \
     "maps: $(adb shell 'ls /sys/fs/bpf/tethering /sys/fs/bpf/netd_shared /sys/fs/bpf/net_shared /sys/fs/bpf/netd_readonly /sys/fs/bpf/net_private 2>/dev/null' | grep -c '^map_')" \
     "mainline_done: $(adb shell 'test -d /sys/fs/bpf/netd_shared/mainline_done && echo yes || echo no' | tr -d '\r')"
echo "netbpfload exit: $RC"
exit "${RC:-1}"
