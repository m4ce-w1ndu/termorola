#!/usr/bin/env bash
# Collect memory, low-memory-killer, zram and CPU boost state from a phone running Termorola,
# plus optional smoothness numbers, into one archive to send back.
#
#   scripts/collect-perf.sh            state and logs only (a few seconds)
#   scripts/collect-perf.sh bench      also scrolls Settings and cold-starts a few apps (~2 min)
#
# Needs only USB debugging (Settings > System > Developer options), no root. The archive holds
# the phone's logs: they can name installed apps and Wi-Fi networks, so share it privately.
set -uo pipefail

MODE=${1:-}
STAMP=$(date +%Y%m%d-%H%M%S)
OUT=${TMPDIR:-/tmp}/termorola-perf-$STAMP
mkdir -p "$OUT"

if ! adb get-state >/dev/null 2>&1; then
  echo "No phone on adb. Plug it in, enable USB debugging and tap Allow on the phone." >&2
  exit 1
fi

sh_() { adb shell "$@" 2>&1 | tr -d '\r'; }
save() { local f=$1; shift; echo "  $f"; sh_ "$@" > "$OUT/$f"; }

echo "Collecting into $OUT"
save version.txt 'getprop ro.lineage.version; getprop ro.build.fingerprint; uname -a; uptime'
save getprop.txt 'getprop | grep -v -i serial'
save meminfo.txt 'cat /proc/meminfo'
save vmstat.txt 'cat /proc/vmstat'
save swaps.txt 'cat /proc/swaps'
save zoneinfo.txt 'cat /proc/zoneinfo'
save zram.txt 'cd /sys/block/zram0 && for f in disksize comp_algorithm orig_data_size compr_data_size mem_used_total mm_stat; do [ -e $f ] && echo "$f: $(cat $f)"; done'
save lmk.txt 'cd /sys/module/lowmemorykiller/parameters && ls -lZ && for f in minfree adj enable_adaptive_lmk; do echo "$f: $(cat $f)"; done; getprop | grep -E "lmk|low_ram"'
save cpu.txt 'ls -lZ /sys/devices/system/cpu/cpufreq/interactive/; for f in hispeed_freq go_hispeed_load boostpulse_duration target_loads; do echo "$f: $(cat /sys/devices/system/cpu/cpufreq/interactive/$f)"; done; cat /sys/devices/system/cpu/online; for c in 0 1 2 3; do echo "cpu$c: $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_governor 2>&1) $(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq 2>&1)"; done; cat /sys/devices/system/cpu/cpu0/cpufreq/stats/time_in_state'
save dumpsys-meminfo.txt 'dumpsys meminfo'
save ps.txt 'ps -A -o RSS,PID,USER,NAME'

if [ "$MODE" = bench ]; then
  echo "Benchmark: keep the phone unlocked and don't touch it."
  sh_ 'input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard' >/dev/null
  read -r W H < <(sh_ wm size | sed -n 's/.*: \([0-9]*\)x\([0-9]*\).*/\1 \2/p' | tail -1)
  X=$((W / 2)); Y1=$((H * 3 / 4)); Y2=$((H / 4))
  for pkg in com.android.settings org.lineageos.aperture com.android.contacts org.lineageos.jelly; do
    act=$(sh_ "cmd package resolve-activity --brief $pkg" | tail -1)
    case $act in */*) ;; *) continue ;; esac
    for run in 1 2 3; do
      sh_ "am force-stop $pkg" >/dev/null; sleep 2
      echo "$pkg cold start $run: $(sh_ "am start -W -n $act" | sed -n 's/^TotalTime: //p') ms"
    done
    sh_ 'input keyevent KEYCODE_HOME' >/dev/null
  done | tee "$OUT/bench-launch.txt"

  sh_ 'am force-stop com.android.settings; am start -W -a android.settings.SETTINGS' > /dev/null; sleep 3
  sh_ 'dumpsys gfxinfo com.android.settings reset' > /dev/null
  for i in 1 2 3 4 5 6 7 8 9 10; do
    sh_ "input swipe $X $Y1 $X $Y2 150" >/dev/null; sleep 0.4
    sh_ "input swipe $X $Y2 $X $Y1 150" >/dev/null; sleep 0.4
  done
  save bench-scroll-gfxinfo.txt 'dumpsys gfxinfo com.android.settings'
  sh_ 'input keyevent KEYCODE_HOME' >/dev/null
  grep -E 'Total frames|Janky frames|percentile' "$OUT/bench-scroll-gfxinfo.txt" | head -6
fi

echo "  logcat.txt"
adb logcat -d -b all > "$OUT/logcat.txt" 2>&1

ARCHIVE=$PWD/termorola-perf-$STAMP.tar.gz
tar -C "$(dirname "$OUT")" -czf "$ARCHIVE" "$(basename "$OUT")" && rm -rf "$OUT"
echo
echo "Done: $ARCHIVE"
grep -h -E 'zoneinfo parse error|Failed to get free memory' -c <(tar -xzOf "$ARCHIVE" --wildcards '*/logcat.txt') \
  | sed 's/^/lmkd zoneinfo errors in the log: /'
