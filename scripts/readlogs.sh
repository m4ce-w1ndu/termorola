#!/usr/bin/env bash
# Read the logs of a failed boot without adb on the booted system (the handoff's "read-the-log loop").
# Usage: scripts/readlogs.sh [serial]
#   Waits (up to 30 min) for the phone in fastboot (watchdog, init abort, or Power+Vol Up warm reset),
#   RAM-boots the 18.1 amami recovery (its adbd works on the 3.4 USB gadget), and saves into
#   out/logs-<time>/: last_kmsg, dmesg, /data/termorola-bootlog (logcat), /data/tombstones.
#   Leaves the phone in that recovery (adb works; `adb reboot bootloader` for the next flash).
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
S=${1:-${ANDROID_SERIAL:-}}
FB=$ROOT/prebuilt-host/fastboot-29
REC=$ROOT/prebuilt-host/recovery-18.1-amami.img
D=$ROOT/out/logs-$(date +%Y%m%d-%H%M%S); mkdir -p "$D"
ts() { date +%H:%M:%S; }

if [ "${FOTA:-}" = 1 ]; then
  # FOTA=1: don't use fastboot; the phone is started into the recovery in FOTAKernel by hand
  # (power on, press Vol Up while the LED is lit). Wait up to 30 min for its adb.
  echo "$(ts) FOTA mode: waiting for the FOTAKernel recovery's adb"; N=600
else
echo "$(ts) waiting for fastboot ${S:+(serial $S)}"
for _ in $(seq 1 360); do
  if [ -z "$S" ]; then S=$("$FB" devices | awk 'NR==1{print $1}'); fi
  [ -n "$S" ] && "$FB" devices | grep -q "^$S" && break
  sleep 5
done
"$FB" devices | grep -q "^${S:-none}" || { echo "$(ts) no phone in fastboot, giving up"; exit 1; }
echo "$(ts) fastboot: $S; booting the 18.1 recovery"
"$FB" -s "$S" boot "$REC" || exit 1
echo "$(ts) waiting for recovery adb"; N=60
fi
[ -n "$S" ] && export ANDROID_SERIAL=$S

for _ in $(seq 1 $N); do
  st=$(adb devices | awk -v s="$S" '$1==s{print $2}')
  [ "$st" = recovery ] && break
  [ "$st" = offline ] && adb reconnect offline >/dev/null 2>&1
  sleep 3
done
[ "$(adb get-state 2>/dev/null)" = recovery ] || { echo "$(ts) recovery adb did not come up"; exit 1; }
echo "$(ts) recovery adb up"

adb shell cat /proc/last_kmsg > "$D/last_kmsg.txt"
adb shell dmesg > "$D/recovery-dmesg.txt"
adb shell 'mkdir -p /data; mount -t ext4 /dev/block/platform/msm_sdcc.1/by-name/userdata /data' || echo "$(ts) mounting /data failed"
adb pull /data/termorola-bootlog "$D/bootlog" 2>&1 | tail -1
adb pull /data/tombstones "$D/tombstones" 2>&1 | tail -1
echo "$(ts) saved in $D:"
ls -la "$D" "$D"/bootlog 2>/dev/null
wc -l "$D/last_kmsg.txt"
