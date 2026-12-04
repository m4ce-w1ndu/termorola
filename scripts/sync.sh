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
  repo sync -c -j4 --no-tags --no-clone-bundle --optimized-fetch --force-sync --retry-fetches=5 && exit 0
  echo "sync attempt $i failed, waiting before retry" >&2; sleep $((i * 120))
done
exit 1
