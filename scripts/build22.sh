#!/usr/bin/env bash
# 22.2 build (inside the bonsai-build distrobox). Usage: scripts/build22.sh [make args]  e.g. -j12 -k
# Dev build (default): adb on at boot, no auth, adb root allowed (WITH_ADB_INSECURE).
# Release build: TERMOROLA_RELEASE=1 scripts/build22.sh target-files-package otatools
#   (userdebug like official LineageOS, without the insecure adb settings). Log: build22.log
# Memory: R8 dex jobs take up to 4 GB each; about one job per 2.5 GB of RAM overall (-j3 on the 14 GB
# laptop, -j12 was fine on the 31 GB desktop). scripts/monthly.sh picks it automatically.
set -o pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
cd "$ROOT/src/lineage-22.2" || exit 1
[ "${TERMOROLA_RELEASE:-}" = 1 ] || export WITH_ADB_INSECURE=true
# Neutral build user/host (they end up in ro.build.user/host and the build number)
export BUILD_USERNAME=termorola BUILD_HOSTNAME=termorola
source build/envsetup.sh >/dev/null
lunch lineage_amami-bp1a-userdebug >/dev/null 2>&1 || { echo LUNCH FAILED; exit 1; }
export USE_CCACHE=1 CCACHE_DIR=$ROOT/src/.ccache CCACHE_EXEC=/usr/bin/ccache
# The build date alone doesn't regenerate build.prop, and the Updater only offers newer dates
[ "${TERMOROLA_RELEASE:-}" != 1 ] || rm -f out/soong/.intermediates/build/soong/*-build.prop/android_common/build.prop
m "$@" 2>&1 | tee "$ROOT/build22.log"
exit ${PIPESTATUS[0]}
