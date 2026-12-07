# Releasing Termorola

Termorola ships once a month, after LineageOS merges Google's Android security bulletin into 22.2.
Everything runs locally; `scripts/monthly.sh` drives it and logs to `out/activity.log`.

## Once per machine

- Release keys in `~/.android-certs/termorola` (`releasekey platform shared media networkstack
  sdk_sandbox bluetooth nfc`). Back them up somewhere safe: every release must be signed with the
  same keys, or installed phones can't take the update without a wipe. Never commit them.
- `gh auth login` on the host, with push access to the repository.
- The `bonsai-build` distrobox (see [DEVELOPMENT.md](DEVELOPMENT.md)).

## Every month

```sh
scripts/monthly.sh sync      # snapshot patches, repo sync, rebase every termorola branch
scripts/monthly.sh build     # TERMOROLA_RELEASE=1 build + scripts/release22.sh (version = today)
scripts/monthly.sh draft     # draft GitHub release + updater/amami.json.next
scripts/test-release22.sh   # flash it on the test phone (wipes it) and run the checks
scripts/monthly.sh publish   # publish the draft, update updater/amami.json, commit, push
```

`scripts/monthly.sh all` runs sync, build and draft in one go. Pass the same version (`YYYYMMDD`)
to `build`, `draft` and `publish` if they don't all run on the same day.

`sync` prints the security patch level before and after. If LineageOS hasn't merged a new bulletin
yet, the level doesn't move; wait a few days and sync again.

### Rebase conflicts

`sync` stops at the first project whose patches don't apply. In that project: fix the files,
`git add`, `git rebase --continue`, then run `scripts/monthly.sh sync` again; projects already
rebased are skipped.

### Checking a release before publishing

Install it the way users do, on the test phone, with data wiped:

1. Phone in fastboot (Power + Volume Up until it vibrates three times, then hold Volume Up while
   plugging in USB).
2. `fastboot flash FOTAKernel termorola-…-recovery.img` (platform-tools 29, `prebuilt-host/`).
3. Boot recovery, *Factory reset*, *Apply update > Apply from ADB*, `adb sideload termorola-….zip`.
4. Check: first boot reaches the setup wizard; Wi-Fi, calls, camera, audio; Settings > About shows
   the new security patch level. A release has adb off; for deeper checks RAM-boot the release
   boot image with AOSP's debug ramdisk (`/force_debuggable`, `androidboot.verifiedbootstate=orange`),
   which turns adb on without changing the SELinux policy.

## How phones find updates

The ROM sets `lineage.updater.uri` to
`https://raw.githubusercontent.com/m4ce-w1ndu/termorola/main/updater/{device}.json`.
`publish` writes that file only after the GitHub release is public, so phones never see an update
they can't download. An entry is offered when its `datetime` is newer than the phone's build, its
`romtype` matches `ro.lineage.releasetype` and its `version` is `22.2`.

Both the JSON and the release files must be publicly readable, so the repository (or a separate
releases repository) has to be public.

## What monthly updates do and don't cover

They bring Android's userspace security fixes (the framework, media, Bluetooth stack and so on)
through LineageOS. The 3.4 kernel and Sony's/Qualcomm's 2014 binaries get no upstream fixes;
kernel fixes are backported by hand in `patches/kernel/` when they matter.
