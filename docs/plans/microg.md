# Plan: microG in Termorola

Status: included since 22.2-20261224c (`device/sony/rhine-common/microg`), one build for everyone.
Phase 1 was not needed: LineageOS 22.2 already accepts microG's signature for these two packages, on
userdebug builds. Still open: push while the phone sleeps, network location and maps (phase 4), and
the release check in `scripts/monthly.sh` (phase 5).

## Goal

Apps that need Google Play Services (push notifications, location, maps) work on Termorola, without
Google's code and without weakening the release's security (SELinux enforcing, release keys).

## Phase 1: signature spoofing limited to microG

- A `frameworks/base` patch (~100 lines) that lets a package present Google's signature only if:
  - its package name is `com.google.android.gms` (or `com.android.vending` for the Companion), and
  - it is signed with microG's own certificate, hard-coded in the patch.
- Stricter than the usual "any app with the FAKE_PACKAGE_SIGNATURE permission": no other app can
  ever impersonate Google.
- Lives in `patches/rom/lineage-22.2/frameworks_base/`; `scripts/monthly.sh sync` rebases it.
- Starting points: the Android 15 spoofing patches of LineageOS for microG
  (lineageos4microg/docker-lineage-cicd) and CalyxOS's microG-only variant.

## Phase 2: microG apps as prebuilts

- GmsCore and microG Companion from microG's official releases; version and SHA-256 pinned in the
  repo, signature checked against microG's certificate before inclusion.
- `LOCAL_CERTIFICATE := PRESIGNED`: they keep microG's signature, so users can update them from
  microG's F-Droid repository, and `sign_target_files_apks` leaves them alone.
- Check that the pinned GmsCore still ships armeabi-v7a native code (the Snapdragon 800 is 32-bit).

## Phase 3: system integration

- `privapp-permissions` allowlist and default permission grants for GmsCore and Companion.
- sysconfig: allow-in-power-save and allow-in-data-usage-save for GmsCore, so push messages arrive
  while the phone sleeps.
- Overlay: GmsCore as the network location provider.
- SELinux: confirm under enforcing that it runs as `priv_app` and needs no new rules.

## Phase 4: tests on the phone

- microG Self-Check all green; device registration.
- Push: an FCM app receives a message while the phone sleeps.
- Network location; an app using the Google Maps API shows a map.
- No new SELinux denials (`scripts/test-release22.sh` lists them).
- RAM before and after (`dumpsys meminfo`, `/proc/meminfo`, `ps -A -o RSS,PID,NAME`) saved in
  `baseline/`; GmsCore stays resident, so this matters on 2 GB.

## Phase 5: releases

- `scripts/monthly.sh` reports when microG publishes a newer release; updates are reviewed, not
  bumped automatically.
- README: what works and the limits (Play Integrity fails, so some banking apps refuse to run;
  network location uses microG's online services; a Google account is optional).

## Open decisions

1. One build with microG (recommended) or two builds each month (plain and microG, doubles build
   and test time, needs a second Updater channel).
2. Apps: GmsCore + Companion at minimum; optionally F-Droid preinstalled with microG's repository.
3. Timing: after the first public release, or as part of it.
