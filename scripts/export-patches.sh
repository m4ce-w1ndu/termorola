#!/usr/bin/env bash
# Regenerate patches/ from the working branches (the branches are the source of truth;
# patches/ is the reviewable, versioned export that lives in this repo).
#   kernel: src/kernel-msm8974  branch bonsai     on top of lin18-microG mse_v1 (40474c80922)
#   rom:    src/lineage-18.1/<project> branch termorola, on top of the synced revision
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
K=$ROOT/src/kernel-msm8974
KBASE=40474c80922
rm -f "$ROOT"/patches/kernel/*.patch
git -C "$K" format-patch -q --no-signature --no-numbered -o "$ROOT/patches/kernel" "$KBASE..bonsai"
echo "kernel: $(ls "$ROOT"/patches/kernel/*.patch | wc -l) patches"
for proj in system/core; do
  d=$ROOT/src/lineage-18.1/$proj
  out=$ROOT/patches/rom/lineage-18.1/${proj//\//_}
  rm -rf "$out"; mkdir -p "$out"
  base=$(git -C "$d" merge-base termorola "$(git -C "$d" rev-parse --abbrev-ref --symbolic-full-name '@{u}' 2>/dev/null || echo m/lineage-18.1)")
  git -C "$d" format-patch -q --no-signature --no-numbered -o "$out" "$base..termorola"
  echo "rom $proj: $(ls "$out"/*.patch | wc -l) patches"
done
