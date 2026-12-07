#!/usr/bin/env bash
# Monthly Termorola release: pull LineageOS 22.2 (which merges Google's monthly Android security
# bulletin), rebase our patches onto it, build, sign, and publish a GitHub release that phones see
# in Settings > System > Updater. Run on the host (not in the distrobox), from the repo root.
#
#   scripts/monthly.sh sync            export a patch snapshot, sync LineageOS, rebase termorola branches
#   scripts/monthly.sh build [ver]     release build + signing (scripts/release22.sh); ver = YYYYMMDD
#   scripts/monthly.sh draft [ver]     draft GitHub release with the files + updater/amami.json.next
#   scripts/monthly.sh publish [ver]   publish the draft, update updater/amami.json, commit, push
#   scripts/monthly.sh all             sync, build, draft (then test the zip, then publish)
#
# Everything is printed and appended to out/activity.log. A rebase conflict stops the run: fix it in
# that project (git status there), `git rebase --continue`, then run `scripts/monthly.sh sync` again.
# Between draft and publish: install the zip on the phone (see docs/RELEASING.md) and check it.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
V=lineage-22.2; S=$ROOT/src/$V; DEVICE=amami
LOG=$ROOT/out/activity.log; mkdir -p out
REPO=$(gh repo view --json nameWithOwner -q .nameWithOwner 2>/dev/null || echo m4ce-w1ndu/termorola)
# Parallel jobs: one per 2.5 GB of RAM, at most one per CPU (the desktop ran -j12 with 31 GB fine;
# that gives 12 there). Only the R8 (Java) steps are heavy, up to 4 GB each, so small machines can
# thrash if many run at once: the 14 GB laptop needs TERMOROLA_JOBS=3. TERMOROLA_JOBS overrides.
JOBS=${TERMOROLA_JOBS:-$(awk -v c="$(nproc)" '/MemTotal/ {j=int($2/1024/1024/2.5); if (j<2) j=2; if (j>c) j=c; print j}' /proc/meminfo)}
box() { distrobox enter bonsai-build -- bash -c "cd '$ROOT' && $*"; }
say() { echo; echo "$(date '+%F %T') ==== monthly: $*"; }
spl() { grep -oE '[0-9]{4}-[0-9]{2}-[0-9]{2}' "$S/build/release/flag_values/bp1a/RELEASE_PLATFORM_SECURITY_PATCH.textproto" 2>/dev/null || true; }
projects() { cat "$ROOT/patches/rom/$V/projects.txt"; }

do_sync() {
  say "checks"
  [ -z "$(git status --porcelain)" ] || { echo "commit or stash changes in this repo first"; exit 1; }
  for p in $(projects); do
    [ -z "$(git -C "$S/$p" status --porcelain --untracked-files=no)" ] || { echo "$p has uncommitted changes"; exit 1; }
    [ "$(git -C "$S/$p" rev-parse --abbrev-ref HEAD)" = termorola ] || [ -d "$S/$p/.git/rebase-merge" ] || \
      { echo "$p is not on branch termorola"; exit 1; }
  done
  say "snapshot of the current patches"; scripts/export-patches.sh
  git add -A patches && { git diff --cached --quiet || git commit -qm "patches: snapshot before monthly sync"; }
  OLD=$(spl); echo "security patch level before: ${OLD:-unknown}"
  say "detach patched projects so repo sync can move them (branches stay)"
  for p in $(projects); do git -C "$S/$p" checkout -q --detach; done
  say "repo sync $V"; box scripts/sync.sh "$V"
  say "rebase termorola branches onto the new LineageOS"
  for p in $(projects); do
    d=$S/$p; base=$(git -C "$d" rev-parse "m/$V")
    git -C "$d" checkout -q termorola
    if [ "$(git -C "$d" merge-base termorola "m/$V")" = "$base" ]; then echo "$p: up to date"; continue; fi
    n=$(git -C "$d" rev-list --count "m/$V..termorola")
    if git -C "$d" rebase -q "m/$V"; then echo "$p: rebased $n commits"; else
      echo "CONFLICT in $p: resolve, git rebase --continue, then rerun scripts/monthly.sh sync"; exit 1; fi
  done
  NEW=$(spl); echo "security patch level: ${OLD:-?} -> ${NEW:-?}"
  say "regenerate the Termorola string overlay from the new LineageOS texts"
  RC=$S/device/sony/rhine-common
  python3 scripts/mkoverlay.py "$S" "$RC/overlay-termorola"
  git -C "$RC" add -A overlay-termorola
  git -C "$RC" diff --cached --quiet || git -C "$RC" commit -qm "rhine-common: regenerate Termorola string overlay"
  say "export rebased patches"; scripts/export-patches.sh
  git add -A patches && { git diff --cached --quiet || git commit -qm "patches: rebased onto LineageOS 22.2 (security patch ${NEW:-?})"; }
}

do_build() {
  local ver=$1
  say "release build $ver (-j$JOBS)"
  box "TERMOROLA_RELEASE=1 scripts/build22.sh -j$JOBS target-files-package otatools"
  say "sign $ver"; box "scripts/release22.sh $ver"
}

meta() { unzip -p "$1" META-INF/com/android/metadata | sed -n "s/^$2=//p"; }

do_draft() {
  local ver=$1 rel=$ROOT/out/release/$1 name=termorola-22.2-$1-$DEVICE tag=22.2-$1
  [ -f "$rel/$name.zip" ] || { echo "no $rel/$name.zip: run build first"; exit 1; }
  (cd "$rel" && sha256sum -c SHA256SUMS)
  local zip=$rel/$name.zip ts spl type
  ts=$(meta "$zip" post-timestamp); spl=$(meta "$zip" post-security-patch-level)
  type=$(unzip -p "$S/out/target/product/$DEVICE/obj/PACKAGING/target_files_intermediates/"*-target_files*.zip SYSTEM/build.prop \
         | sed -n 's/^ro.lineage.releasetype=//p')
  say "updater entry ($type, security patch $spl)"
  mkdir -p updater
  python3 - "$zip" "$ts" "$type" "https://github.com/$REPO/releases/download/$tag/$name.zip" > "updater/$DEVICE.json.next" <<'EOF'
import hashlib, json, os, sys
zip, ts, rtype, url = sys.argv[1:]
h = hashlib.sha256()
with open(zip, "rb") as f:
    for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
print(json.dumps({"response": [{"datetime": int(ts), "filename": os.path.basename(zip),
    "id": h.hexdigest(), "romtype": rtype, "size": os.path.getsize(zip), "url": url,
    "version": "22.2"}]}, indent=2))
EOF
  cat "updater/$DEVICE.json.next"
  say "draft GitHub release $tag"
  cat > "$rel/NOTES.md" <<EOF
Termorola 22.2 for the Sony Xperia Z1 Compact (amami), Android security patch **$spl**.

**First install** (erases the phone): follow the
[installation guide](https://github.com/$REPO/blob/main/docs/INSTALL.md). In short: unlocked
bootloader, platform-tools 29.0.6, \`fastboot flash FOTAKernel $name-recovery.img\`, then in the
recovery *Factory reset > Format data/factory reset*, *Apply update > Apply from ADB* and
\`adb sideload $name.zip\`.

**Already on Termorola:** Settings > System > Updater, or sideload the zip from recovery without wiping.

Only for the Sony Xperia Z1 Compact (D5503, amami).

Checksums: SHA256SUMS. Signed with the Termorola release key.
EOF
  gh release create "$tag" --repo "$REPO" --draft --title "Termorola 22.2 · $ver" --notes-file "$rel/NOTES.md" \
    "$zip" "$rel/$name-recovery.img" "$rel/$name-boot.img" "$rel/SHA256SUMS"
  echo "draft ready: gh release view $tag --repo $REPO --web   (test the zip, then: scripts/monthly.sh publish $ver)"
}

do_publish() {
  local ver=$1 tag=22.2-$1
  [ -f "updater/$DEVICE.json.next" ] || { echo "no updater/$DEVICE.json.next: run draft first"; exit 1; }
  say "publish $tag"
  gh release edit "$tag" --repo "$REPO" --draft=false --latest
  mv "updater/$DEVICE.json.next" "updater/$DEVICE.json"
  scripts/export-patches.sh
  git add -A updater patches && git commit -qm "release 22.2-$ver" && git push
  echo "published; phones on Termorola will offer $tag in the Updater"
}

cmd=${1:-}; ver=${2:-$(date +%Y%m%d)}
{
  case "$cmd" in
    sync) do_sync ;;
    build) do_build "$ver" ;;
    draft) do_draft "$ver" ;;
    publish) do_publish "$ver" ;;
    all) do_sync; do_build "$ver"; do_draft "$ver" ;;
    *) sed -n '2,15p' "$0"; exit 2 ;;
  esac
} 2>&1 | tee -a "$LOG"
exit "${PIPESTATUS[0]}"
