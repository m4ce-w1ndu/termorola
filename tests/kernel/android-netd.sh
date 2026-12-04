#!/usr/bin/env bash
# Android integration check for the eBPF backports: on a boot that reports >= 4.14 (the default,
# CONFIG_UNAME_RELEASE_OVERRIDE), Android's own bpfloader must load its programs and netd must run its
# eBPF traffic accounting and xt_bpf firewall chains on them. Usage: tests/kernel/android-netd.sh
# (needs adb root; set ANDROID_SERIAL when more than one device is attached)
set -uo pipefail
fails=0
ok()   { echo "ok   $*"; }
fail() { echo "FAIL $*"; fails=$((fails + 1)); }
check() { local what=$1; shift; if "$@" >/dev/null 2>&1; then ok "$what"; else fail "$what"; fi; }
sh() { adb shell "$@" | tr -d '\r'; }

ROOT=$(cd "$(dirname "$0")/../.." && pwd); ROOT=${ROOT#/run/host}
NDK=${NDK:-$(ls -d ~/Android/Sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin | tail -1)}
mkdir -p "$ROOT/out"
"$NDK/armv7a-linux-androideabi30-clang" -O2 -o "$ROOT/out/asuid" "$ROOT/tests/kernel/asuid.c" || exit 100
adb push "$ROOT/out/asuid" /data/local/tmp/ >/dev/null

REL=$(sh uname -r)
case "$REL" in 3.*) echo "android-netd: uname reports $REL; boot with the default release override"; exit 99;; esac
check "bpf.progs_loaded=1"                 test "$(sh getprop bpf.progs_loaded)" = 1
TC=$(sh dumpsys netd trafficcontroller)
check "netd: BPF module enabled"           grep -q 'BPF module status: enabled' <<<"$TC"
check "netd: support level Extended"       grep -q 'BPF support level: Extended' <<<"$TC"
check "netd: every map/program status OK"  bash -c '! grep -E "status: " <<<"$1" | grep -v "status: OK" | grep -v "module status: enabled"' _ "$TC"
for chain in 'raw bw_raw_PREROUTING ingress' 'mangle bw_mangle_POSTROUTING egress' 'filter bw_happy_box whitelist' 'filter bw_penalty_box blacklist'; do
  set -- $chain
  check "xt_bpf rule in $1 $2"             bash -c 'adb shell iptables -t $1 -S $2 | grep -q "object-pinned /sys/fs/bpf/prog_netd_skfilter_$3_xtbpf"' _ "$1" "$2" "$3"
done

# Accounting: 3 pings from uid 2000 over lo must add exactly 3 x 84 bytes each way.
stats() { sh dumpsys netd trafficcontroller | awk '/mAppUidStatsMap/{f=1} f && $1=="2000"{print $2, $3, $4, $5; exit}'; }
B=($(stats)); B=(${B[@]:-0 0 0 0})
sh '/data/local/tmp/asuid 2000 ping -c 3 -W 1 127.0.0.1' >/dev/null
A=($(stats))
check "uid 2000 rx +252 bytes / +3 packets" test "$(( ${A[0]:-0} - B[0] )) $(( ${A[1]:-0} - B[1] ))" = "252 3"
check "uid 2000 tx +252 bytes / +3 packets" test "$(( ${A[2]:-0} - B[2] )) $(( ${A[3]:-0} - B[3] ))" = "252 3"

check "no kernel oops/BUG" bash -c '! adb shell dmesg | grep -qE "Internal error|BUG:|Unable to handle"'
[ $fails = 0 ] && echo "android-netd: ALL PASS" || echo "android-netd: $fails failure(s)"
exit $fails
