# AGENTS.md: working on Termorola

Instructions for coding agents (and humans) working in this repository. Read `README.md` for what the
project is and `patches/kernel/PLAN.md` for the kernel design before changing anything.

## Ground rules

- **Never write to device-unique partitions**: TA, LTALabel, modemst1/2, fsg, DDR, or the bootloader chain
  (sbl1, aboot, rpm, tz, s1sbl, dbi and their `alt_*`). Only `boot`, `system`, `userdata`, `cache` and
  `FOTAKernel` (recovery) are ever flashed. Read-only backups live in `backup/` (gitignored, never publish).
- The phone is a blank test device: flashing, wiping and rebooting it is fine without asking.
- Pin adb/fastboot to the phone when more than one device may be attached (an emulator often is):
  `export ANDROID_SERIAL=<phone serial>` (from `adb devices`), and `fastboot -s <serial>`.
- **Flashing uses the 18.1-built fastboot** (`src/lineage-18.1/out/host/linux-x86/bin/fastboot`).
  Platform-tools fastboot 37+ hangs on this bootloader (`fetch super`).
- Prefer `fastboot boot` (RAM only) for kernel testing; flash only when testing the ROM itself.
- Don't `pkill -f` on strings that also appear in your own command line (it kills your own shell).
  Use explicit PIDs.
- **Release notes & testing claims**: never write "has not been tested on a phone yet", "Testing build",
  or similar wording in release notes on your own initiative. If you do not know whether a build has
  been tested on the phone, ask the user before publishing. Likewise, never claim a build has been
  tested unless the user confirmed it.

## Environment

- Build host tools run inside the distrobox **`bonsai-build`** (Ubuntu 22.04, OpenJDK 11, `repo` in
  `~/.local/bin`): `distrobox enter bonsai-build -- bash -c 'cd /mnt/library/Projects/BonsaiROM && ...'`.
  Scripts strip the `/run/host` prefix distrobox puts on paths; keep using absolute
  `/mnt/library/...` paths.
- Kernel toolchain: GCC 4.9 from `src/lineage-18.1/prebuilts/gcc/linux-x86/arm/arm-linux-androideabi-4.9`.
- On-device test binaries: NDK clang, `armv7a-linux-androideabi30-clang`, **dynamically linked**
  (static NDK bionic aborts on kernels older than 4.14 with `MADV_WIPEONFORK failed`).
- Googlesource rate-limits syncs (HTTP 429): `scripts/sync.sh` uses `-j4` and retries. Don't raise it.
- GitHub refuses bursts of anonymous HTTPS fetches (`could not read Username`). The global git config
  rewrites `https://github.com/` to SSH (`url.git@github.com:.insteadOf`), which works in the distrobox too.
- 22.2: `lunch lineage_amami-bp1a-userdebug`. Run `scripts/kernel.sh prebuilt` (on the host) after each
  kernel build so the 22.2 tree picks up the new zImage/dt.img. `m nothing` checks the build graph fast.

## Where code lives

| What | Where | Branch |
|---|---|---|
| Kernel | `src/kernel-msm8974` (full history; remotes `origin`, `a6010`) | `bonsai` |
| ROM changes | `src/lineage-<ver>/<project>` | `termorola` |
| Exported, reviewable patches | `patches/kernel/`, `patches/rom/<ver>/<project>/` | this repo |

Workflow: commit in the working tree, run `scripts/export-patches.sh`, commit the refreshed `patches/` here.
`src/` is gitignored; this repository versions scripts, manifests, tests, docs and the patch exports.

## Kernel conventions (3.4 backport work)

- Classic BPF is left untouched; eBPF lives beside it (`include/linux/bpf_ebpf.h`). `CONFIG_BPF_JIT`
  means the **classic** JIT; the eBPF JIT symbol is `CONFIG_BPF_EBPF_JIT` and is never set.
- 3.4 API gaps go in `include/linux/bpf_compat.h`, one documented shim each. Prefer a shim over editing
  imported code; when imported code must change, keep the change minimal and explain it.
- Import donor code **verbatim in its own commit**, then adapt in a separate commit, so every adaptation
  is reviewable as a diff.
- Treat new compiler warnings in imported code as bugs until proven otherwise (pointer-type warnings in
  `hashtab.c` were a real nulls-list bug).
- Commit messages: `subsys: summary` in kernel style, with a body that explains *why* and how it was tested.
- Every kernel step must still boot LineageOS 18.1 (`fastboot boot`) and pass `tests/kernel/*`.

## Testing

```sh
scripts/kernel.sh build
scripts/kboot.sh                    # RAM-boot under 18.1 (kernel reports 4.14), waits for adb root
tests/kernel/android-netd.sh        # Android's bpfloader + netd running on our eBPF (needs this mode)

scripts/kboot.sh "" uname_release=  # same kernel reporting the real 3.4: netd stays off the root cgroup
tests/kernel/cg2-lite.sh            # cgroup2-lite
# C tests: build with the NDK (see Environment), push to /data/local/tmp, run; exit code = failures
#   tests/kernel/bpf_maps.c     maps, bpffs
#   tests/kernel/bpf_cgroup.c   cgroup-bpf (hand-assembled programs; uses /sys/fs/cgroup/termorola_t)
#   tests/kernel/bpf_xt.c       xt_bpf via iptables/ip6tables + tc program loads (adds/removes its own rules)
#   tests/kernel/bpf_selinux.c  SELinux bpf class (switches itself to untrusted_app; either boot mode)
#   tests/kernel/ofd_locks.c    F_OFD_* locks incl. 22.2's mapLockTest() sequence (either mode)
#   tests/kernel/renameat2.c    renameat2 RENAME_NOREPLACE, also on bpffs (either mode)
#   shared helpers (bpf(2), CHECK, tiny eBPF assembler): tests/kernel/bpf_test.h
```

The kernel-only suites need the `uname_release=` boot: with the 4.14 report netd attaches its programs
to the root cgroup without `BPF_F_ALLOW_OVERRIDE`, which (correctly) forbids attaching below it.
`bpf_cgroup` detects this and says so. Run every suite in both modes before committing a kernel step.

Without `su` on userdebug builds, `tests/kernel/asuid.c` runs a command as another uid.

Android 15 userspace check (real 22.2 binaries on the 18.1 system, RAM boot only):

```sh
distrobox enter bonsai-build -- tests/kernel/android15/build-modules.sh   # netbpfload + BPF .o (~4 min)
scripts/kboot.sh "" uname_release=
NBL_UNAME=4.14.0 tests/kernel/android15/netbpfload.sh   # 22.2 netbpfload must exit 0
# then build tests/kernel/android15/netd22.c like the C tests and run it: 22.2 netd init + accounting
```

Record memory numbers in `baseline/<build>/` (`dumpsys meminfo`, `/proc/meminfo`, `ps -A -o RSS,PID,NAME`)
when a change could affect RAM use.
