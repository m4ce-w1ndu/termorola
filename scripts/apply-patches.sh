#!/usr/bin/env bash
# Recreate the working branches on a fresh machine from the exported patches (the inverse of
# scripts/export-patches.sh). Run after scripts/sync.sh <ver> (inside the distrobox is fine).
# Usage: scripts/apply-patches.sh [kernel|lineage-22.2|lineage-18.1 ...]   (default: kernel lineage-22.2)
#   kernel: clones lin18-microG's 3.4 kernel into src/kernel-msm8974 (if missing) and builds the
#           `bonsai` branch from 40474c80922 + patches/kernel
#   rom:    for every project in patches/rom/<ver>/projects.txt, creates branch `termorola` at the
#           synced revision and `git am`s the series onto it
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
GIT="git -c user.name=termorola -c user.email=termorola@localhost"
for what in "${@:-kernel lineage-22.2}"; do for w in $what; do
  if [ "$w" = kernel ]; then
    K=$ROOT/src/kernel-msm8974
    [ -d "$K/.git" ] || git clone https://github.com/lin18-microG/android_kernel_sony_msm8974 "$K"
    git -C "$K" checkout -q -B bonsai 40474c80922
    $GIT -C "$K" am -q --committer-date-is-author-date "$ROOT"/patches/kernel/*.patch
    echo "kernel: bonsai = $(git -C "$K" log --oneline -1)"
  else
    S=$ROOT/src/$w; L=$ROOT/patches/rom/$w/projects.txt
    [ -f "$L" ] || { echo "no $L"; continue; }
    while read -r proj; do
      d=$S/$proj; p=$ROOT/patches/rom/$w/${proj//\//_}
      git -C "$d" checkout -q -B termorola "m/$w"
      $GIT -C "$d" am -q --committer-date-is-author-date "$p"/*.patch
      echo "$w $proj: $(ls "$p"/*.patch | wc -l) patches"
    done < "$L"
    # microG's APKs are too big for git: download them and check their SHA-256
    F=$S/device/sony/rhine-common/microg/fetch.sh; [ ! -x "$F" ] || "$F"
  fi
done; done
# 22.2 also needs: the msm8974 os_pickup links (scripts/sync.sh makes them) and the kernel prebuilt:
#   scripts/kernel.sh defconfig && scripts/kernel.sh build && scripts/kernel.sh prebuilt
