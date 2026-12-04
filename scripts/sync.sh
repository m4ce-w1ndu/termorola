#!/usr/bin/env bash
# Usage (inside the bonsai-build distrobox): scripts/sync.sh <lineage-branch>
set -euo pipefail
BR=${1:?branch, e.g. lineage-18.1}
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
SRC=$ROOT/src/$BR
mkdir -p "$SRC" && cd "$SRC"
export PATH=$HOME/.local/bin:$PATH
[ -d .repo ] || repo init -u https://github.com/LineageOS/android.git -b "$BR" --git-lfs --depth=1 --no-clone-bundle
mkdir -p .repo/local_manifests
if [ -f "$ROOT/manifests/$BR/bonsai.xml" ]; then cp "$ROOT/manifests/$BR/bonsai.xml" .repo/local_manifests/; fi
# googlesource rate-limits (HTTP 429): few jobs, retry fetches, rerun sync until clean
for i in 1 2 3 4 5; do
  if repo sync -c -j4 --no-tags --no-clone-bundle --optimized-fetch --force-sync --retry-fetches=5; then
    # Termorola 22.2: msm8974 HALs are not in Lineage's manifest, so link the os_pickup
    # makefiles from hardware/qcom-caf/common ourselves (repo linkfiles can't point outside a project)
    if [ -d hardware/qcom-caf/msm8974 ]; then
      ln -sfn ../common/os_pickup.mk hardware/qcom-caf/msm8974/Android.mk
      ln -sfn ../common/os_pickup.bp hardware/qcom-caf/msm8974/Android.bp
    fi
    exit 0
  fi
  echo "sync attempt $i failed, waiting before retry" >&2; sleep $((i * 120))
done
exit 1
