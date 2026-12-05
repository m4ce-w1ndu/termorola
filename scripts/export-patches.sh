#!/usr/bin/env bash
# Regenerate patches/ from the working branches (the branches are the source of truth;
# patches/ is the reviewable, versioned export that lives in this repo).
#   kernel: src/kernel-msm8974  branch bonsai     on top of lin18-microG mse_v1 (40474c80922)
#   rom:    src/lineage-<ver>/<project> branch termorola, on top of the synced revision
#           (every repo project that has a termorola branch is exported)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
K=$ROOT/src/kernel-msm8974
KBASE=40474c80922
rm -f "$ROOT"/patches/kernel/*.patch
git -C "$K" format-patch -q --no-signature --no-numbered -o "$ROOT/patches/kernel" "$KBASE..bonsai"
echo "kernel: $(ls "$ROOT"/patches/kernel/*.patch | wc -l) patches"
for ver in lineage-18.1 lineage-22.2; do
  S=$ROOT/src/$ver; [ -f "$S/.repo/project.list" ] || continue
  rm -rf "$ROOT/patches/rom/$ver"; mkdir -p "$ROOT/patches/rom/$ver"
  while read -r proj; do
    d=$S/$proj
    git -C "$d" show-ref -q --verify refs/heads/termorola 2>/dev/null || continue
    base=$(git -C "$d" merge-base termorola "m/$ver")
    [ "$(git -C "$d" rev-list --count "$base..termorola")" -gt 0 ] || continue
    out=$ROOT/patches/rom/$ver/${proj//\//_}
    mkdir -p "$out"
    git -C "$d" format-patch -q --no-signature --no-numbered -o "$out" "$base..termorola"
    echo "$proj" >> "$ROOT/patches/rom/$ver/projects.txt"   # for scripts/apply-patches.sh
    echo "rom $ver $proj: $(ls "$out"/*.patch | wc -l) patches"
  done < "$S/.repo/project.list"
done
