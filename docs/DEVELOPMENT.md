# Termorola: development notes

A pruned, memory-lean LineageOS for the Sony Xperia Z1 Compact (D5503, `amami`, Sony
`rhine` platform, MSM8974 / Snapdragon 800 (32-bit Krait), 2 GB RAM, 16 GB eMMC).

The goal is the newest Android this phone can run (**LineageOS 22.2 / Android 15**) on its
original 3.4 kernel, with the missing kernel features backported and the system slimmed down
for 2 GB of RAM.

> The working folder is called `BonsaiROM/` (build outputs and ccache hold absolute paths to it),
> and some identifiers in code and patches still say "BonsaiROM". Code name: `termorola`.

## Status

| Area | State |
|---|---|
| LineageOS 18.1 baseline (lin18-microG trees) | builds from source, flashed and running on the device |
| Dev builds: adb on at boot, no auth, `adb root` | done (`patches/rom/lineage-18.1/system_core/`) |
| Kernel: cgroup v2 for Android 12+ (`CONFIG_CGROUP2_LITE`) | done, tested on device |
| Kernel: eBPF core (`bpf()` syscall, maps, bpffs) | done, tested on device |
| Kernel: cgroup-bpf (CGROUP_SKB/CGROUP_SOCK on cgroup2-lite), socket uid/cookie helpers | done, tested on device |
| Kernel: xt_bpf (iptables `-m bpf`), tc program types (SCHED_CLS/ACT, load only) | done, tested on device |
| Kernel: SELinux `bpf` class, reports 4.14; 18.1 runs its full eBPF networking stack on it | done, tested on device |
| Kernel: Android 15's netbpfload + BPF programs + netd init run on it (OFD locks, renameat2) | done, tested on device |
| Kernel: attaching tc programs (cls_bpf, act_bpf, clsact) | optional, later |
| LineageOS 22.2 device bring-up | in progress: userspace up on device (SurfaceFlinger, boot animation, zygote); adb + crash loops next (see `HANDOFF.md`) |
| microG (instead of GApps) | after 22.2 boots |
| Slimming / memory tuning | todo |

Details and reasoning: [`patches/kernel/PLAN.md`](patches/kernel/PLAN.md).

## Why 22.2 is the ceiling

| Branch | Android | On a 32-bit 3.4 kernel |
|---|---|---|
| 18.1 | 11 | Working unofficial port (lin18-microG). **Baseline.** |
| 19.x–21 | 12–14 | Needs eBPF and forward-ported msm8974 HALs. |
| **22.2** | **15** | netbpfload's kernel-version gates are *warnings* in Lineage, so 3.4 is tolerated; eBPF still required. |
| 23.x / 24.0 | 16+ | **Impossible**: netbpfload hard-fails with `"Android 25Q2 requires 64 bit kernel"`, and Krait is ARMv7-only. |

Source: `packages/modules/Connectivity/bpf/loader/NetBpfLoad.cpp` on each branch.

## Repository layout

```
manifests/<branch>/bonsai.xml   local manifest for that Lineage branch (device/kernel/vendor + Sony deps)
patches/kernel/                 kernel patch series (exported from the `bonsai` branch), PLAN.md
patches/rom/<branch>/<project>/ ROM-side patch series (exported from `termorola` branches)
scripts/                        sync, build, kernel build, boot image tools, patch export
tests/kernel/                   on-device kernel tests (cgroup2-lite, eBPF, SELinux, Android netd)
baseline/                       memory/process snapshots to measure slimming against
src/                            (gitignored) synced Lineage trees and the kernel working tree
backup/                         (gitignored) device-unique partition backups, never published
```

The working trees under `src/` are the source of truth for code. Run `scripts/export-patches.sh` after
committing there to refresh `patches/`, then commit `patches/` here.

| Working tree | Branch | Base |
|---|---|---|
| `src/kernel-msm8974` | `bonsai` | `lin18-microG/android_kernel_sony_msm8974` `mse_v1` @ `40474c80922` (3.4.113) |
| `src/lineage-18.1/system/core` | `termorola` | LineageOS `lineage-18.1` |
| `src/lineage-22.2/<project>` (device trees, `hardware/ril`, qcom-caf) | `termorola` | revisions in `manifests/lineage-22.2/bonsai.xml` |

22.2 bases (no maintained 22.x msm8974 tree exists): sony-togari-dev's lineage-21.0 rhine/msm8974
trees and blobs, LineageOS-UL's caf-msm8974 HALs and legacy qcom sepolicy, AICP's `device_sony_common`,
and the lin18 amami tree forward-ported. The kernel is the prebuilt from `scripts/kernel.sh prebuilt`.

Remotes in `src/kernel-msm8974`: `origin` (lin18-microG) and `a6010` (eBPF donor,
`acroreiser/android_kernel_lenovo_a6010`, 32-bit 3.10.108 with eBPF).

## Getting started

Everything builds inside a distrobox: `bonsai-build` (Ubuntu 22.04, OpenJDK 11, `repo` in `~/.local/bin`).

```sh
distrobox enter bonsai-build
scripts/sync.sh lineage-18.1           # repo init + sync + local manifest (~80 GB)
scripts/build.sh lineage-18.1          # lineage_amami-userdebug, dev props on by default
scripts/kernel.sh build                # standalone kernel -> src/kernel-out (+ compile_commands.json)
scripts/mkboot.sh <ref boot.img>       # kernel + reference ramdisk -> out/bonsai-boot.img
```

Kernel iteration loop: `scripts/kernel.sh build`, then `scripts/kboot.sh` (repacks with the 18.1 ramdisk,
`fastboot boot`s it — RAM only, nothing is flashed — waits for `adb root`, and fails if the phone came
back on another kernel), then run the tests in `tests/kernel/`.

The kernel reports release 4.14 to userspace (Android 15 picks its eBPF code by kernel version). Boot
with `scripts/kboot.sh "" uname_release=` to report the real 3.4 instead.

## Flashing (amami, s1 bootloader)

**Do not use platform-tools fastboot 37+ for `flash`**: it sends `fetch super` (dynamic partition
probe) first and the 2013 s1 bootloader never answers, so it hangs. Use the fastboot built by the
18.1 tree, `src/lineage-18.1/out/host/linux-x86/bin/fastboot` (29.0.6). `fastboot boot` works with either.

```sh
F=src/lineage-18.1/out/host/linux-x86/bin/fastboot
I=$(ls -d src/lineage-18.1/out/target/product/amami/obj/PACKAGING/target_files_intermediates/*/IMAGES)
adb reboot bootloader
$F flash boot $I/boot.img && $F -S 256M flash system $I/system.img   # -S: bootloader refuses it whole
$F erase userdata    # no partition sizes reported -> `format` fails; /data is `formattable`
$F reboot            # first boot formats /data as f2fs
```

Dev builds (`BONSAI_DEV=1`, the default in `scripts/build.sh`) come up with adb enabled, no auth
prompt, and `adb root` allowed.

## Browsing the source

The trees are huge, so open **subtrees** in VS Code with the clangd extension:

- Kernel: `code src/kernel-msm8974`; `scripts/kernel.sh build` writes `compile_commands.json` there
  (via `bear`), and a `.clangd` strips the GCC-only flags.
- Device trees: `code src/lineage-18.1/device/sony`.
- Platform C/C++: build with `SOONG_GEN_COMPDB=1 SOONG_GEN_COMPDB_DEBUG=1` and symlink
  `out/soong/development/ide/compdb/compile_commands.json` into the subtree you open.

For whole-tree searches, `rg` in a terminal beats any editor index.

## Credits

- [lin18-microG](https://codeberg.org/lin18-microG): the LineageOS 18.1 rhine/amami trees and the 3.4 kernel with CVE backports
- [acroreiser/android_kernel_lenovo_a6010](https://github.com/acroreiser/android_kernel_lenovo_a6010): the 32-bit 3.10 eBPF backport the kernel work draws on
- LineageOS, AICP and the Sony/rhine community
