# Handoff: desktop (state on 2026-12-10)

## Start here

The desktop is now the build machine: release keys are in `~/.android-certs/termorola` (cert checked),
`gh` is logged in, `src/` branches were recreated from `patches/` and are the source of truth again.

**Release 22.2-20261209** is a GitHub **draft** (not public yet; `updater/amami.json.next` holds its
entry). Built and signed on the desktop (`out/release/20261209/`, not in git). New in it:
- `credmgrd` starts (init creates `/data/credmgr`): Sony's autofocus and still capture work again.
  Rear 20.7 MP shot 1.5 s, front 0.5 s, tap-to-focus locks in ~0.4 s.
- Pixel-art character in the boot animation and setup wizard (`branding/README.md`).
- The full OTA no longer ends with "status 1": its last step mounted
  `/dev/block/bootdevice/...`, which recovery doesn't have. **22.2-20261208 has that bug too**
  (installs still complete: system and boot are written before the failing step).
  The broken first build is kept in `out/release/20261209-ota-status1/`.

To do before `scripts/monthly.sh publish 20261209`: confirm on the phone that sideloading the fixed zip
ends without "status 1" (`/cache/recovery/last_install` after boot; release builds need adb authorized).

Camera adapter cleanups (fewer `set_parameters`, no per-frame allocations, AF state fixes) are in
`out/camera-draft/*.patch`, deliberately not committed: measurements showed the adapter wasn't the
bottleneck.

## Moving builds to the desktop

Do these once, in order. All paths are relative to the repo root; host commands run on the desktop
itself, build commands inside the `bonsai-build` distrobox.

1. **Update the repo:** `git pull`.
2. **Don't run `scripts/export-patches.sh` yet.** The desktop's `src/` branches are older than
   `patches/`; exporting them now would overwrite the newer patches with old ones.
3. **Release keys** (needed to sign; never in git). Copy them from the laptop, then check the cert:
   ```sh
   rsync -a laptop:.android-certs/termorola/ ~/.android-certs/termorola/ && chmod 700 ~/.android-certs/termorola
   sha256sum ~/.android-certs/termorola/releasekey.x509.pem
   # must be a5da52aefce3f892474629ca81fdc656986b67851a1d4e5e7ec2292bc1fa24be
   ```
   A different key means installed phones can't take the update without a wipe. Keep a backup of
   this directory somewhere safe that isn't either computer.
4. **GitHub CLI:** `gh auth login` (needs push access to `m4ce-w1ndu/termorola`).
5. **Sync and recreate the branches from `patches/`** (inside the distrobox):
   ```sh
   scripts/sync.sh lineage-22.2
   scripts/apply-patches.sh kernel lineage-22.2
   ```
   `apply-patches.sh` rebuilds the `termorola` branch of every project in
   `patches/rom/lineage-22.2/projects.txt` (now including `bootable/recovery` and `build/make`) and the
   kernel's `bonsai` branch. It discards the desktop's old branches; everything they had is in
   `patches/` already. If a series doesn't apply because the sync moved LineageOS, fix it like a
   monthly rebase conflict (docs/RELEASING.md).
6. **Kernel** (inside the distrobox): `scripts/kernel.sh defconfig && scripts/kernel.sh build`, then
   `scripts/kernel.sh prebuilt`.
7. **Build a release:** `scripts/monthly.sh build` on the host. It picks `-j` from RAM (one job per
   2.5 GB, at most one per CPU: `-j12` on the 31 GB desktop). `TERMOROLA_JOBS=n` overrides.
   Output: `out/release/<YYYYMMDD>/`. Two builds on the same day share a folder: rename the old one
   first if you want to keep it.
8. From then on, the monthly routine in `docs/RELEASING.md` applies as written.

A dev build for debugging (adb on, insecure) is still `scripts/build22.sh` without `TERMOROLA_RELEASE`;
`release22.sh` refuses to sign it.

## Testing a release on the phone

- **The real user path** (recommended before publishing): follow `docs/INSTALL.md` steps 3 to 6
  (flash recovery to FOTAKernel, factory reset, `adb sideload`). It exercises the recovery's format
  and install, which is what broke on 2026-12-07.
- **`scripts/test-release22.sh`** flashes boot/system/recovery with fastboot, wipes data and cache,
  then RAM-boots the release with AOSP's debug ramdisk (adb on) to run checks. **Not yet proven:**
  every RAM boot of that debug copy on 2026-12-07 failed for other reasons (f2fs cache, recovery
  format, charger mode), so its checks have never completed. Treat a failure there as a possible
  bug in the script, and fall back to the real user path.
- **Reading logs from a phone that won't boot** (release builds have adb off): RAM-boot the release
  recovery with `ro.adb.secure=0` in its `prop.default` (unpack with `scripts/bootimg.py`, repack the
  ramdisk as LZMA, `fastboot boot`). In it, `adb shell cat /proc/last_kmsg` has the kernel log of the
  previous boot, `/tmp/recovery.log` the recovery's. Power the phone off with the cable unplugged
  before entering fastboot, or `last_kmsg` holds a charger boot instead of the failed one.

## What went wrong on 2026-12-07 (so it doesn't again)

- **f2fs:** Android 15's f2fs features break the 3.4 driver. `/data` was ext4-only since 12-05; the
  identical f2fs `/cache` line was missed until a wipe exposed it. Now every partition is ext4.
- **Recovery formatter:** the recovery's `mke2fs` couldn't find its config (installed as
  `mke2fs.conf.recovery`), formatted with `metadata_csum`/`64bit`, and the 3.4 kernel refused to
  mount the result (`unsupported optional features (400)`). Fixed in `bootable/recovery`
  (`MKE2FS_CONFIG`). Android's own format path was always fine.
- **Charger mode:** after entering fastboot by plugging USB into an off phone, the S1 bootloader
  passes `androidboot.mode=charger` to the next `fastboot boot`. The test script appends
  `androidboot.mode=normal`.
- **Big images:** the bootloader refuses the 1.7 GB system image in one transfer; flash with
  `fastboot -S 256M`.
- **Process:** change one thing at a time between on-device boots, and keep the last release that
  booted (don't reuse a version folder) so there's always something to roll back to.

## Next

1. Verify the fixed OTA on the phone, then publish 22.2-20261209.
   Smoothness/RAM changes (2026-12-10, compile-checked only, not in 20261209): lmkd zoneinfo fix,
   CPU boosts via the interactive governor, lmkd minfree levels, 768 MiB zram. On the phone, run
   `scripts/collect-perf.sh bench` on 20261209 first, then on a build with them, and compare.
   Also open: why lmkd doesn't use the in-kernel killer on 22.2 (it did on 18.1); lmk.txt in the
   archive shows minfree's owner and label.
2. Camera: an intermittent cameraserver hang at startup (seen once, not analysed); metering areas
   are 0, so a tap doesn't move exposure; hardware JPEG (Sony's encoder libs are missing).
3. Make `test-release22.sh`'s debug RAM boot work end to end (or replace it with the user path).
4. microG: `docs/plans/microg.md` (not started).
5. Older follow-ups: netmgrd `fs_bpf_netd_shared`, rename leftover "bonsai" names to termorola,
   calls/SMS/data/Bluetooth/GPS testing, RAM baseline.

---

# History

# Handoff: LineageOS 22.2 bring-up (state on 2026-12-06)

## Start here (2026-12-06 23:10): 22.2 boots to the setup wizard

`sys.boot_completed=1` 55 s after reboot, adb (root) up after 24 s, setup wizard on screen.
Flashed: `boot` = kernel `f80d047aa7f` content (branch head `e20de55d411`), `system` from tonight's build.
Debug loop now: plain `adb` (logcat live). Everything a session runs is streamed to `out/activity.log`.

Fixed tonight (each found from logs on the phone):
- kernel `6b64c929ff9` f_fs AIO: Android 11+ adbd only uses io_submit; adb was `offline`.
- `frameworks/native` RenderEngine: Adreno 330 lacks `GL_OES_EGL_image_external_essl3`, SurfaceFlinger
  aborted on every layer (black screen). Skia's ESSL 1.00 fallback, enabled by
  `ro.surface_flinger.prefer_external_images_over_es3=true` (msm8974-common systemprop.mk).
- kernel `673b00aa6ba` SELinux genfs labels on bpffs (upstream 4ca54d3d): system_server's ClatCoordinator
  aborted on `fs_bpf` instead of `fs_bpf_net_shared`.
- `hardware/interfaces` audio service: don't shrink the running vndbinder threadpool (old devices only);
  its abort took audioserver and then system_server (ExternalCaptureStateTracker) down.
- kernel `ec0aa744e1e` vmpressure used `CONFIG_MEMCG` (3.4: `CONFIG_CGROUP_MEM_RES_CTLR`): lmkd's
  memory.pressure_level registration panicked the kernel.
- kernel `f80d047aa7f` `CONFIG_IKCONFIG_PROC`: system_server aborts without `/proc/config.gz`.
- `termorola_rngd` (msm8974-common/termorola): BoringSSL (no getrandom on 3.4) waited ~320 s for 256 bits of
  pool entropy inside KeyMint at earlyBootEnded. The daemon credits /dev/hw_random. A kernel-side hwrng
  filler (`c85173df755`) hung the kernel before userspace and is reverted (`e20de55d411`); cause unknown.
- configstore@1.1-service overridden away (msm8974-common/termorola/Android.mk).

Later the same night (2026-12-07 00:00):
- Crash loops fixed: LineageOS 22.2's linker dropped `LD_SHIM_LIBS`, so `TARGET_LD_SHIM_LIBS` was dead.
  `scripts/shim-blobs.sh` now writes the shims into the blobs (`patchelf --add-needed`, vendor/sony
  `5622070`); `libshim_cald` exports `Singleton<SensorManager>::sLock`; stub `libcnefeatureconfig` for
  netmgrd. rild (qcril talks to the modem), mm-qcamera-daemon, netmgrd, media stay up.
- Wi-Fi: kernel `68e84b26212` adds `IFA_FLAGS` to RTM_NEWADDR (NetworkStack dropped every address
  message, so DHCP leases never completed provisioning); `pmf=0` in the supplicant overlay (rhine-common
  `132c13a`: WPA2/WPA3-transition APs rejected the association). Connects to a Pixel hotspot with
  working DNS/internet. On the old WPA2 repeater "Entrata" traffic was very lossy at driver level
  (laptop->phone pings 80-90% lost), untested with pmf=0 / against 18.1.

Next:
1. Wi-Fi: recheck the home network with pmf=0; vibration: motor and kernel work (direct
   `timed_output` write buzzes), Android path unclear (HIDL 1.0 HAL knows only CLICK).
2. Sony logo: the bootloader passes no `mdss_mdp.panel=` arg, so continuous splash is off and the kernel
   re-inits the panel 1.5 s in (logo gone, black until the boot animation, now ~20 s).
   Also: lmkd logs `/proc/zoneinfo parse error` (3.4 format), adbd restarts can take ~2 min.
3. Kernel test suites (`tests/kernel/*`) on tonight's kernel need the 18.1 system (not run yet).
4. Later: rename leftover "bonsai" (kernel build user/host, branch, distrobox) to termorola;
   compare `TARGET_CPU_VARIANT := krait` against `generic`; microG, RAM baseline, slimming.

## Previous state (2026-12-05)

## Start here (end of session, 2026-12-05 16:15)

**Status:** 22.2 builds and boots into Android 15 userspace on the phone: first-stage init, SELinux
policy, ext4 /data, keystore2 + software KeyMint, APEXes, SurfaceFlinger with the display on, boot
animation started, zygote preloading. Not yet: `sys.boot_completed`, working adb, audio HAL.

**Phone right now:** flashed with 22.2 `system.img` + `out/boot-watchdog.img` as boot (180 s watchdog
that drops into fastboot), /data is ext4 with logs in `/data/termorola-bootlog/` and 56 tombstones.
It sits in the RAM-booted 18.1 recovery. It is a blank test device: reflash freely.

**Pick up with, in order:**
1. Rebuild (nothing pending is uncommitted; all trees are exported in `patches/`), then boot with a
   long watchdog: `scripts/wdboot.sh "" 900`, flash `out/boot-watchdog.img` as boot, reboot, watch USB.
   Read logs via the 18.1 recovery loop below.
2. adb `offline` (22.2 system and 22.2 recovery): adbd/FunctionFS on the 3.4 `android_usb` gadget.
3. Audio HAL abort in `ProcessState::setThreadPoolMaxThreadCount` (binder on 3.4).
4. Drop the still-installed `android.hardware.configstore@1.1-service` package (crash loop).
5. Then microG, RAM baseline, slimming (`README.md`).

**Files only on the old desktop** (not in git; copy if you need them):
- `prebuilt-host/` (in git): `fastboot-29` and `recovery-18.1-amami.img`, enough to flash and read logs.
- `out/flashkit/` (3 GB, desktop only): fastboot 29 (Linux), 18.1 boot/system/**recovery**, latest 22.2
  boot/system/recovery/boot-watchdog. The 18.1 recovery is what reads logs; without it you need an
  18.1 amami recovery from somewhere.
- Raw logs: `out/last_kmsg_22_*.txt`, `out/bootlog*/` (logcat + tombstones). Excerpts with the
  serial removed are in `docs/22.2-bringup-logs/`.

**Read-the-log loop** (no adb on 22.2 needed):
```sh
export ANDROID_SERIAL=<serial>; F="prebuilt-host/fastboot-29 -s $ANDROID_SERIAL"
# boot fails or watchdog fires -> phone lands in fastboot by itself (if it loops instead: hold Vol Up
# when the LED lights -> FOTAKernel recovery; if it is frozen: Power+Vol Up, let go at the 1st vibration)
$F boot prebuilt-host/recovery-18.1-amami.img
adb reconnect offline                       # once; then `adb devices` shows `recovery`
adb shell cat /proc/last_kmsg > last_kmsg.txt
adb shell 'mkdir -p /data; mount -t ext4 /dev/block/platform/msm_sdcc.1/by-name/userdata /data'
adb pull /data/termorola-bootlog; adb pull /data/tombstones
adb reboot bootloader                       # then flash/boot the next attempt
```
Always `fastboot -S 256M flash system ...`. Battery: a red LED after the Sony logo means charge it
(a flat battery looks exactly like a dead boot).


Read `README.md` and `AGENTS.md` first. This file is the state of the 22.2 work, how to set it up on a new
machine, and what to do next.

## Where it stands

- **22.2 builds completely** (`lineage_amami-bp1a-userdebug`): `boot.img` 9.4 MB, `system.img` 1.65 GB (the
  partition holds 2.4 GB). All changes are on `termorola` branches, exported under `patches/rom/lineage-22.2/`.
- **The kernel side of the boot works.** Captured with the watchdog (below), our kernel boots 22.2's ramdisk:
  `init_sony` runs, Android 15 first-stage init starts, reads `/fstab.qcom` from the ramdisk, mounts
  `/system` and switches root to it.
- **Not yet seen: second-stage init on the real 22.2 system.** In the captured run the flashed system was
  18.1, so it stopped at `Unable to move mount at '/second_stage_resources'` (18.1's system has no such dir;
  22.2's has it), then `InitFatalReboot` → bootloader. With 22.2's system flashed it gets past that point;
  where it fails next is unknown. An earlier full 22.2 flash showed a black screen and no USB, but the
  battery was nearly flat during those attempts (red LED), so they prove nothing.
- Phone state when handed off: 18.1 (`out/bonsai-boot.img` + 18.1 system) flashed, booting, battery ~50%.

## Latest (15:20)

- **Second-stage init runs on our kernel.** Captured log (`last_kmsg`, read from 22.2 recovery after
  `adb reconnect offline`): SELinux policy loads (unknown classes denied), init parses all rc files,
  `/cache` mounts as ext4, then the **kernel panicked in f2fs** (`update_sit_entry`, on fdatasync to
  `/data`): Android 15 formats f2fs with extra_attr/quota/verity/encrypt, which the 3.4 driver mounts
  anyway and corrupts. Fixed in rhine-common `187be5a` (ext4-only `/data`).
- Retested with that fix (watchdog boot image flashed as boot, 22.2 system, userdata erased, 15:16):
  no USB and no return to fastboot within 5 min, so either a fast panic/reboot loop (which never reaches
  the 180 s watchdog) or a kernel freeze. **Unknown which; the phone needs eyes/hands first.**
  If it is looping: hold Vol Up during the loop -> fastboot -> `fastboot boot` the 22.2 `recovery.img`
  -> `adb reconnect offline` (22.2 recovery's adb comes up offline) -> `adb shell cat /proc/last_kmsg`.
- 15:26: RAM-booted 22.2 `recovery.img` comes up, but its adbd never completes the handshake on the
  3.4 USB gadget (`offline`, even after `adb reconnect`, server restarts, replug), so the log of the
  ext4 retest was not read. The one time recovery adb worked, it was the recovery in **FOTAKernel**
  (reached through init_sony: hold **Vol Up while the LED is lit** during boot), most likely 18.1's,
  and it needed one `adb reconnect offline`. Use that path to read `/proc/last_kmsg` next time.
  (Making 22.2 recovery's adbd work on 3.4 USB is its own task: compare init.recovery.usb.rc / adbd
  FunctionFS setup with 18.1's.)
- Recovery fstab now lists ext4 /cache first (`8b10b19`; recovery mounts only the first entry).

## Latest (16:10)

Debug loop that works without adb on the phone: boot fails -> watchdog/abort lands in fastboot ->
`fastboot boot src/lineage-18.1/out/target/product/amami/recovery.img` (its adb works after one
`adb reconnect offline`) -> `cat /proc/last_kmsg`, and `mount -t ext4 .../by-name/userdata /data` to pull
`/data/termorola-bootlog/logcat.txt` (dev builds persist logcat from late-fs, rhine-common `486f4ed`).
Without an 18.1 tree, any Lineage 18.1 amami recovery.img will do; keep one in `out/flashkit`.

Fixed in this round (each found from that loop):
1. f2fs /data panic -> ext4 /data (`187be5a`).
2. Boot hung at `vdc keymaster earlyBootEnded`: keymaster 3.0 ran its software fallback and keystore2's
   emulation wrapper hung in `IKeyMintDevice::begin`. -> AOSP software KeyMint (`ceb708c`).
3. apexd: `verity: Invalid argument count: exactly 10 arguments required` (3.4 dm-verity has no
   optional args) for compressed APEXes unpacked to /data -> `PRODUCT_COMPRESSED_APEX := false`
   (amami `dfd4005`; system.img 1.79 GB of 2.4). Kernel-side alternative: backport dm-verity optional
   args (4.1+).

**16:12 boot (all three fixes): userspace is up.** SurfaceFlinger runs, HWComposer connects display 0
and powers it on, `bootanim` starts, zygote preloads classes, and the system brings up USB as
`18d1:4ee7` (adb). Logs: `out/bootlog3/` on the old machine (logcat + 56 tombstones). The 180 s
watchdog cut that boot off, probably while it was still progressing. Next:
- **Run without the watchdog, or longer** (`scripts/wdboot.sh "" 900`), to see whether it reaches
  `sys.boot_completed`.
- **adbd shows `offline`** (same in 22.2 recovery). No adbd log lines at all; check whether adbd starts,
  and its FunctionFS setup (`init.sony.usb.rc` / `init.usb.configfs.rc` vs our 3.4 `android_usb` gadget).
- Crash loops: `android.hardware.audio.service` aborts in `ProcessState::setThreadPoolMaxThreadCount`
  (binder: compare with what the 3.4 binder driver supports); `configstore@1.1-service` aborts with
  "Could not register ISurfaceFlingerConfigs" (removed from the manifest in `c6ebbf7` but still
  installed by some makefile: drop the package).

Seen in logs, not fixed yet: `LOOP_SET_BLOCK_SIZE` unsupported (warning only), no `/metadata`,
`/dev/console` missing, `init.boringssl.zygote32.rc` symlink loop, cpuset/blkio cgroups missing,
`binderfs` missing (falls back to /dev/binder). No Sony logo on warm restarts (cosmetic, check cold boot).

## Next steps

1. Find the second-stage failure with the 22.2 system:
   - flash the 22.2 `system.img` (keep anything you like on boot: the test boot is RAM only);
   - `scripts/wdboot.sh` → `out/boot-watchdog.img`; `fastboot boot out/boot-watchdog.img`;
   - if init aborts it reboots to the bootloader by itself; if it hangs, the watchdog does it after 180 s.
     Either way the phone lands in **fastboot with the RAM console intact**;
   - `fastboot boot` a recovery with adb (try 22.2's `recovery.img` first; 18.1's
     `src/lineage-18.1/out/target/product/amami/recovery.img` as fallback), then
     `adb shell cat /proc/last_kmsg`.
   - A kernel-level freeze would stop the watchdog too (needs Power+Vol Up, let go at the first vibration
     = warm restart). Not seen so far.
2. Fix what it shows, rebuild (`scripts/build22.sh -j12`), repeat until `sys.boot_completed`.
3. Likely next issues (educated guesses, unverified): SELinux policy load on 3.4 (the cmdline already has
   `androidboot.selinux=permissive`), vendor rc files under `/` (`init.qcom.rc` etc. are imported from
   the system root and use 18.1-era syntax), HIDL services built from 14/15 trees, `init_sony`'s LED paths.
4. Once it boots: microG (not GApps), record RAM in `baseline/`, then slim. See `README.md` status.

## Setting up on another machine

Space: a 22.2 checkout + build is ~200 GB (`.repo` 29 GB, `out/` ~70 GB after a full build, ccache ~8 GB);
the 18.1 tree (136 GB) is **not** needed. RAM: 16 GB works with `-j6` or so plus 16–32 GB swap/zram;
the R8 dex jobs take up to 4 GB each and are what ran a 31 GB machine out of memory at `-j26`.

```sh
git clone git@github.com:m4ce-w1ndu/termorola.git BonsaiROM && cd BonsaiROM
# distrobox `bonsai-build` (Ubuntu 22.04 + AOSP build deps, OpenJDK 11, repo in ~/.local/bin); see AGENTS.md
# GitHub fetches go over SSH: git config --global url."git@github.com:".insteadOf https://github.com/
scripts/sync.sh lineage-22.2                 # repo init --depth=1 + local manifest + sync
scripts/apply-patches.sh kernel lineage-22.2 # kernel `bonsai` branch + all ROM `termorola` branches
scripts/kernel.sh defconfig && scripts/kernel.sh build   # fetches GCC 4.9 into src/gcc-4.9 if no 18.1 tree
scripts/kernel.sh prebuilt                   # zImage + dt.img into the 22.2 tree, kernel source link
scripts/build22.sh -j6                       # -> src/lineage-22.2/out/target/product/amami/*.img
```

Flashing needs a **fastboot 29** (platform-tools 37+ hangs on this bootloader). The 18.1 tree built one;
without it, copy `out/flashkit/fastboot` (Linux x86-64) from the old machine or use platform-tools 29.0.6.
`system.img` must be sent in chunks: `fastboot -S 256M flash system system.img`.
`out/flashkit/` on the old machine also has 18.1 boot/system (known good) and the 22.2 images.

## Tools added for this

| Script | What |
|---|---|
| `scripts/build22.sh [m args]` | lunch + `m` for 22.2 (dev build: adb, no auth, adb root), log in `build22.log` |
| `scripts/apply-patches.sh` | inverse of `export-patches.sh`: rebuild the working branches on a fresh checkout |
| `scripts/wdboot.sh [boot.img] [secs]` | RAM-boot test image whose `/init` arms a watchdog (`scripts/initwd.c`) that reboots to fastboot, keeping `/proc/last_kmsg` |
| `scripts/cpio_replace.py` | swap one file in a ramdisk cpio without extracting (device nodes need root) |
| `scripts/dtbtool/dtbtool.c` | vendored so `mkboot.sh` / `kernel.sh prebuilt` work without the 18.1 tree |

## What the 22.2 port changed (see `patches/rom/lineage-22.2/*` for the diffs)

- `hardware/qcom-caf/common`: msm8974 (B family) back in the qcom board lists.
- `hardware/qcom-caf/msm8974/display`: `display_intf_headers`.
- `hardware/ril`: Sony rhine RIL struct layout + Sony's libril behaviour (the blob needs it).
- `device/qcom/sepolicy-legacy`: don't pull Lineage's modern-qcom policy; define `sysfs_disk_stat`.
- `device/sony/rhine-common`: no ANT+/CNE/NFC, bt namespace, shims ported to Android 15, unquoted recovery
  pixel format, **first-stage `/system` mount from the ramdisk fstab** (+ `androidboot.boot_devices`).
- `device/sony/msm8974-common`: shim rename, HAL package names, protobuf compat, 18.1 init_sony rule,
  FCM level 5, device framework matrix for legacy HIDL HALs, camera wrapper on Android 15.
- `device/sony/amami`: prebuilt kernel, Soong build.prop override keys.
- `external/sony/boringssl-compat`: EVP accessors (Android 15 BoringSSL is opaque).
- `packages/modules/adb`: adb root on by default on insecure dev builds.
- kernel: kbuild creates `O=` dirs; uapi `RENAME_*` guarded against bionic's `<stdio.h>`.

## Gotchas learned

- Low battery looks exactly like a dead boot (black screen, no USB). Red LED after the Sony logo = charge it.
- Don't run 22.2's `init.real` under adb on a live system: it mounts over `/dev`, `/proc` etc.
- `/proc/last_kmsg` survives warm resets only (panic reboot, `reboot bootloader`, Power+Vol Up released at
  the first vibration); a long-press power-off or going through a cold boot loses it.
- The phone lands in fastboot by itself when init aborts (`InitFatalReboot` → `bootloader`).
