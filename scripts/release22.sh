#!/usr/bin/env bash
# Sign a release build with Termorola's release keys and make the files for a GitHub release.
# Run inside the bonsai-build distrobox, after:
#   TERMOROLA_RELEASE=1 scripts/build22.sh target-files-package otatools
# Usage: scripts/release22.sh [version]       (default: date-based, e.g. 20261207)
# Keys: $TERMOROLA_KEYS (default ~/.android-certs/termorola), generated once with
#   development/tools/make_key for releasekey platform shared media networkstack sdk_sandbox
#   bluetooth nfc. Keep them backed up and private: every future release must be signed with them,
#   or users can't update without wiping.
# Output (out/release/<version>/):
#   termorola-22.2-<version>-amami.zip       signed full OTA, flash in recovery (adb sideload)
#   termorola-22.2-<version>-amami-recovery.img, -boot.img   for fastboot
#   SHA256SUMS
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); ROOT=${ROOT#/run/host}
S=$ROOT/src/lineage-22.2
K=${TERMOROLA_KEYS:-$HOME/.android-certs/termorola}
VER=${1:-$(date +%Y%m%d)}
OUT=$ROOT/out/release/$VER
for c in releasekey platform shared media networkstack sdk_sandbox bluetooth nfc; do
  [ -f "$K/$c.pk8" ] && [ -f "$K/$c.x509.pem" ] || { echo "missing key $K/$c"; exit 1; }
done
TF=$(ls -t "$S"/out/target/product/amami/obj/PACKAGING/target_files_intermediates/*-target_files*.zip 2>/dev/null | head -1)
[ -n "$TF" ] || { echo "no target-files zip: build with target-files-package first"; exit 1; }
if unzip -p "$TF" SYSTEM/build.prop | grep -q '^ro.adb.secure=0'; then
  echo "refusing: $TF is a dev build (insecure adb); rebuild with TERMOROLA_RELEASE=1"; exit 1
fi
mkdir -p "$OUT"
export PATH=$S/out/host/linux-x86/bin:$PATH
cd "$S"
NAME=termorola-22.2-$VER-amami
echo "== signing $(basename "$TF") with $K"
sign_target_files_apks -o -d "$K" "$TF" "$OUT/$NAME-signed-target_files.zip"
echo "== building the OTA zip"
ota_from_target_files -k "$K/releasekey" --block "$OUT/$NAME-signed-target_files.zip" "$OUT/$NAME.zip"
echo "== extracting boot and recovery images"
unzip -p "$OUT/$NAME-signed-target_files.zip" IMAGES/boot.img > "$OUT/$NAME-boot.img"
unzip -p "$OUT/$NAME-signed-target_files.zip" IMAGES/recovery.img > "$OUT/$NAME-recovery.img"
rm -f "$OUT/$NAME-signed-target_files.zip"
(cd "$OUT" && sha256sum "$NAME.zip" "$NAME-boot.img" "$NAME-recovery.img" > SHA256SUMS)
ls -la "$OUT"
cat "$OUT/SHA256SUMS"
