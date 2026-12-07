# Termorola

**Android 15 (LineageOS 22.2) for the Sony Xperia Z1 Compact**, on the phone's original 3.4 kernel.

The Z1 Compact (D5503, codename `amami`, Snapdragon 800, 2 GB RAM) officially stopped at Android 5.1.
Termorola brings it to Android 15 by backporting the kernel features modern Android needs to its
original Linux 3.4 kernel, and by bridging the gaps between 2014-era Sony and Qualcomm blobs and
Android 15. The goal: a lean, usable daily system for a small phone with 2 GB of RAM.

<p align="center">
  <img src="docs/screenshots/home.png" width="200" alt="Home screen">
  <img src="docs/screenshots/quick-settings.png" width="200" alt="Quick settings">
  <img src="docs/screenshots/drawer.png" width="200" alt="App drawer">
  <img src="docs/screenshots/settings.png" width="200" alt="Settings">
</p>

> **Status: early alpha.** It boots to a usable Android 15 in under a minute, but it is young.
> Read [what works](#what-works) before flashing, and only flash a phone you can afford to experiment on.

## What works

| Area | State |
|---|---|
| Boot | Android 15 to the home screen in under 50 s |
| Display, touch, GPU | yes (Adreno 330) |
| Wi-Fi | connects (WPA2 and WPA2/WPA3-transition networks), DHCP, internet |
| Audio | speaker playback, ringtones and notification sounds, microphone |
| Camera | rear (20.7 MP) and front: preview at 30 fps, photos, autofocus, tap to focus, zoom, switching, flashlight; camera flash not tested yet |
| Sensors | accelerometer, proximity, light |
| Vibration | yes |
| Modem | RIL starts and talks to the modem; calls, SMS and mobile data are **not tested yet** |
| Bluetooth, GPS, FM radio | not tested yet |
| Video recording | 1080p H.264 with sound (hardware encoder) |
| Video playback | hardware H.264 decoding |
| Security | SELinux **enforcing**, adb off by default, signed with release keys |
| Google apps | not included; [microG](https://microg.org/) is planned |
| Google Camera | not supported (needs camera features Sony's driver stack does not expose) |

## How it works

Android 15 assumes a much newer kernel and newer drivers than this phone has. The interesting parts:

- **Kernel 3.4 with backports**: eBPF (the `bpf()` syscall, maps, bpffs, cgroup-bpf, `xt_bpf`, the
  SELinux `bpf` class) and a cgroup v2 compatibility layer, so Android's networking stack runs;
  FunctionFS asynchronous I/O (adb), `IFA_FLAGS` address messages (Wi-Fi DHCP), per-path SELinux
  labels on bpffs, OFD locks, `renameat2`, and fixes for Android 15's memory-pressure daemon.
- **Camera**: Sony's camera stack only speaks camera HAL1, which Android 15 no longer accepts.
  Termorola ships a HAL1 → HAL3 adapter that presents both cameras to Android as modern camera
  devices.
- **Graphics**: Skia's ES2-shader fallback lets Android 15's renderer work with the 2016 Adreno driver.
- **Boot time**: a small Rust daemon feeds the Snapdragon's hardware random generator (`msm_rng`)
  into the kernel's entropy pool; without it, Android 15's crypto library waits about five minutes
  at every boot.
- **SELinux**: enforcing, with the Sony device policies updated for Android 15 and every vendor
  service confined to its own domain.
- **Blobs**: Sony's 2014 libraries get their missing symbols from shims, written into the binaries
  at build time.

Android 15 is also the ceiling: from Android 16 on, the network BPF loader refuses to run on a 32-bit
kernel, and the Snapdragon 800 is 32-bit only.

## Installing

Requirements: an **unlocked bootloader** (see Sony's official unlock instructions for the Z1 Compact)
and a computer with `fastboot`.

1. Download the latest release from the [Releases](../../releases) page.
2. Boot the phone into fastboot mode: power it off, then hold **Volume Up** while plugging in the USB
   cable (the LED turns blue).
3. Flash recovery and the ROM as described in the release notes. **Important:** this phone's 2013
   bootloader hangs with recent `fastboot` versions; use platform-tools **29.0.6** (a copy is in
   [`prebuilt-host/`](prebuilt-host/)).

Your data will be erased. Back up first.

## Building

Termorola is a set of patches and local manifests on top of LineageOS 22.2. The source trees are
synced and patched by scripts; see [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) for the build
environment, the kernel workflow and testing.

```sh
scripts/sync.sh lineage-22.2
scripts/apply-patches.sh kernel lineage-22.2
scripts/kernel.sh defconfig && scripts/kernel.sh build && scripts/kernel.sh prebuilt
scripts/build22.sh
```

Patches live in [`patches/`](patches/) as reviewable series, one directory per project.

## Credits

Termorola builds on the work of many people:

- [LineageOS](https://lineageos.org/) and AOSP
- [lin18-microG](https://github.com/lin18-microG): the LineageOS 18.1 port for amami and its kernel
- [sony-togari-dev](https://github.com/sony-togari-dev): the LineageOS 21 rhine/msm8974 device trees
- LineageOS-UL (msm8974 CAF HALs), AICP, and everyone who kept the Sony rhine platform alive
- acroreiser's Lenovo A6010 kernel, the donor of the 32-bit eBPF backport

## License

This repository (scripts, documentation, tests and Termorola's own components) is licensed under
the [Apache License 2.0](LICENSE). The patches in [`patches/`](patches/) follow the licenses of the
projects they modify: GPL-2.0 for the kernel, Apache-2.0 for most of Android. Sony and Qualcomm
binaries remain the property of their owners.

## Disclaimer

This is an unofficial, experimental ROM. Flashing it can erase your data and, in the worst case,
leave your phone unusable. You flash it at your own risk.
