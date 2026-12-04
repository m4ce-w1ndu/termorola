#!/usr/bin/env bash
# Usage (inside the bonsai-build distrobox): scripts/build.sh <lineage-branch> [userdebug|eng|user]
set -eo pipefail
BR=${1:?branch}; VARIANT=${2:-userdebug}
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
cd "$ROOT/src/$BR"
export USE_CCACHE=1 CCACHE_EXEC=/usr/bin/ccache CCACHE_DIR=$ROOT/src/.ccache
ccache -M 50G >/dev/null
# BONSAI_DEV=1 (default): adb on at boot, no auth, adb root allowed (dev builds only)
[ "${BONSAI_DEV:-1}" = 1 ] && export WITH_ADB_INSECURE=true
source build/envsetup.sh
lunch "lineage_amami-$VARIANT"
mka bacon 2>&1 | tee "$ROOT/build-$BR.log"
