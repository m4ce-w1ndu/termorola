#!/usr/bin/env bash
# Test a signed release on the test phone (wipes it). Run on the host after scripts/release22.sh.
#   scripts/test-release22.sh [version]        (default: newest out/release/<version>)
# Flow:
#   1. wait for the phone in fastboot (Power + Volume Up until it vibrates 3x, then hold
#      Volume Up while plugging USB in; or `adb reboot bootloader` from a dev build)
#   2. flash the signed boot, system (out/release/<v>/test-images) and recovery (FOTAKernel),
#      erase userdata and cache
#   3. RAM-boot the release boot image with AOSP's debug ramdisk (/force_debuggable +
#      adb_debug.prop, androidboot.verifiedbootstate=orange; androidboot.mode=normal because the S1
#      bootloader passes mode=charger after a USB-plug power-on): adb on, SELinux policy byte-identical
#      to the release (checked), nothing flashed
#   4. checks: SELinux, release props (adb off), branding, camera photo, SELinux denials;
#      screenshots go to out/release/<v>/test/
#   5. reboot into the plain release (adb off)
# The recovery + sideload install path is not repeated here; it is tested separately.
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
S=$ROOT/src/lineage-22.2
P=$S/out/target/product/amami
VER=${1:-$(ls -t "$ROOT/out/release" | grep -E '^[0-9]{8}$' | head -1)}
REL=$ROOT/out/release/$VER; N=termorola-22.2-$VER-amami; T=$REL/test
FB=("$ROOT/prebuilt-host/fastboot-29")
[ -n "${ANDROID_SERIAL:-}" ] && FB+=(-s "$ANDROID_SERIAL")
step() { echo; echo "$(date +%T) ==== test-release: $*"; }
fail() { echo "$(date +%T) TEST-RELEASE FAILED: $*"; exit 1; }
in_fastboot() { "${FB[@]}" devices | grep -q fastboot; }

step "release $VER"
(cd "$REL" && sha256sum -c SHA256SUMS) || fail checksums
[ -f "$REL/test-images/system.img" ] || fail "no test-images/system.img (rerun scripts/release22.sh)"
RS=$(stat -c %s "$REL/$N-recovery.img"); echo "recovery $RS bytes (FOTAKernel 16777216)"
[ "$RS" -le 16777216 ] || fail "recovery too large"
mkdir -p "$T"

step "test boot image (release boot.img + debug ramdisk, RAM only)"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; mkdir "$W/rd"
python3 "$ROOT/scripts/bootimg.py" unpack "$REL/$N-boot.img" "$W" >/dev/null || fail unpack
(cd "$W/rd" && { xz -dc ../ramdisk 2>/dev/null || gzip -dc ../ramdisk; } | cpio -idm 2>/dev/null)
[ -e "$W/rd/init.real" ] || fail "could not unpack the release ramdisk"
cmp "$P/debug_ramdisk/userdebug_plat_sepolicy.cil" "$P/system/etc/selinux/plat_sepolicy.cil" \
  || fail "debug policy differs from the release policy"
echo "debug policy == release policy"
cp "$P/debug_ramdisk/force_debuggable" "$P/debug_ramdisk/userdebug_plat_sepolicy.cil" "$P/debug_ramdisk/adb_debug.prop" "$W/rd/"
printf '\n# test boot only: adb on USB\npersist.sys.usb.config=mtp,adb\n' >> "$W/rd/adb_debug.prop"
chmod 644 "$W/rd/force_debuggable" "$W/rd/userdebug_plat_sepolicy.cil" "$W/rd/adb_debug.prop"
(cd "$W/rd" && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 2>/dev/null \
  | xz -f -c --format=lzma --lzma1=preset=9e,dict=8MiB > "$W/ramdisk-test")
python3 "$ROOT/scripts/bootimg.py" pack "$W" "$W/test-boot.img" --ramdisk "$W/ramdisk-test" \
  --cmdline-append "androidboot.verifiedbootstate=orange androidboot.mode=normal" >/dev/null || fail pack

step "waiting for the phone in fastboot (Power+VolUp until 3 vibrations, then VolUp + plug USB)"
n=0; until in_fastboot; do sleep 5; n=$((n+5)); [ $((n % 300)) -eq 0 ] && echo "$(date +%T) still waiting ($((n/60)) min)"; done
"${FB[@]}" devices

step "flash boot, system, recovery; erase userdata and cache"
"${FB[@]}" flash boot "$REL/$N-boot.img" || fail "flash boot"
"${FB[@]}" -S 256M flash system "$REL/test-images/system.img" || fail "flash system"
"${FB[@]}" flash FOTAKernel "$REL/$N-recovery.img" || fail "flash recovery"
"${FB[@]}" erase userdata || fail "erase userdata"
"${FB[@]}" erase cache || fail "erase cache"

step "RAM-boot the test image (first boot formats data)"
T0=$(date +%s); "${FB[@]}" boot "$W/test-boot.img" || fail "fastboot boot"
for _ in $(seq 300); do [ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 2; done
[ "$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] || fail "no boot_completed"
echo "boot_completed after $(( $(date +%s) - T0 ))s"
adb root >/dev/null 2>&1; sleep 3; adb wait-for-device

step "checks"
adb shell '
echo "selinux: $(getenforce)   cmdline: $(grep -o "androidboot.selinux=[a-z]*" /proc/cmdline || echo "no selinux override")"
echo "build number: $(getprop ro.build.display.id)"
echo "lineage: $(getprop ro.lineage.version)  type=$(getprop ro.build.type) tags=$(getprop ro.build.tags)  security patch: $(getprop ro.build.version.security_patch)"
echo "build user/host: $(getprop ro.build.user)@$(getprop ro.build.host)"
echo "updater: $(getprop lineage.updater.uri)"
echo "test marker ro.force.debuggable=$(getprop ro.force.debuggable)"
echo "-- adb defaults shipped in the release:"
grep -H -E "^(ro.adb.secure|persist.sys.usb.config)=" /system/build.prop /system/etc/prop.default /vendor/build.prop /product/etc/build.prop /system_ext/etc/build.prop 2>/dev/null
echo "-- boot animation: $(md5sum /product/media/bootanimation.zip)"
echo "-- services in the init domain:"; ps -AZ | grep "u:r:init:s0" | grep -v " init$" || echo none
'
md5sum "$S/device/sony/rhine-common/bootanimation/bootanimation.zip"
adb shell settings put global device_provisioned 1; adb shell settings put secure user_setup_complete 1
adb shell input keyevent KEYCODE_WAKEUP; adb shell wm dismiss-keyguard; sleep 2
adb shell am start -W -a android.settings.DEVICE_INFO_SETTINGS >/dev/null; sleep 4
adb exec-out screencap -p > "$T/about.png"
adb shell am start -W -n org.lineageos.updater/.UpdatesActivity >/dev/null 2>&1; sleep 4
adb exec-out screencap -p > "$T/updater.png"
A=org.lineageos.aperture
for p in CAMERA RECORD_AUDIO ACCESS_FINE_LOCATION ACCESS_COARSE_LOCATION; do adb shell pm grant $A android.permission.$p 2>/dev/null; done
adb shell am start -W -a android.media.action.STILL_IMAGE_CAMERA >/dev/null; sleep 8
adb shell input keyevent KEYCODE_CAMERA; sleep 6
adb exec-out screencap -p > "$T/camera.png"
echo "-- photos:"; adb shell 'ls -la /sdcard/DCIM/Camera/ 2>/dev/null' || true
adb shell input keyevent KEYCODE_HOME
echo "-- SELinux denials this boot:"
adb shell 'dmesg | grep "avc:  denied" | sed -E "s/.*denied  \{([^}]*)\}.*scontext=u:r:([^:]*).*tcontext=u:object_r:([^:]*).*tclass=([a-z_]*).*/\2 -> \3 \4 {\1}/" | sort | uniq -c | sort -rn | head -30'
echo "screenshots: $T"

step "reboot into the plain release (adb off)"
adb reboot
echo "TEST-RELEASE DONE"
