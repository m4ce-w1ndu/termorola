# Kernel plan

## Baseline (what runs on the phone today)

`lin18-microG/android_kernel_sony_msm8974@mse_v1`, HEAD `40474c80922` (3.4.113 + CVE backports to 2024-07).
Defconfig `lineageos_rhine_amami_row_defconfig`. Full-history clone: `src/kernel-msm8974`.

Gap analysis from `/proc/kallsyms` on the device (baseline/lin18-18.1-20260512/feature-syms.txt):

| Feature | Present | Needed by |
|---|---|---|
| `bpf()` syscall, maps, verifier | no | netd, netbpfload, Tethering (Android 12+) |
| cgroup v2 + cgroup-bpf (`cgroup_skb`, `cgroup_sock`, `sock_addr` hooks) | no | netd attaches programs to the cgroup2 root |
| PSI (`/proc/pressure`) | no | lmkd PSI mode (in-kernel LMK still present, deprecated) |
| pidfd_open / pidfd_send_signal | no | lmkd kill path (has fallback) |
| renameat2, finit_module, execveat, membarrier, statx, copy_file_range, userfaultfd | no | assorted; bionic falls back for most |
| memfd_create, seccomp, getrandom | **yes** (backported) | |
| binder: 64-bit ABI, binder/hwbinder/vndbinder, SG, SEC_CTX, CONTEXT_MGR_EXT | **yes** | |
| binder: FREEZE, oneway spam detection, extended error, binderfs | no | mostly optional on 12+ |

Highest occupied ARM syscall slot: 385 (`memfd_create`), `__NR_syscalls = 388`.

## Donor: 32-bit 3.10 kernel with eBPF that boots Android 15/16

`acroreiser/android_kernel_lenovo_a6010` (remote `a6010` in `src/kernel-msm8974`, branch `lineage-22.2`).
3.10.108, msm8916, ARM32. Contains:
- full `kernel/bpf/` (verifier, hashtab, arraymap, lpm_trie, devmap, cgroup, inode/bpffs, ...)
  ~812 bpf-related commits in history
- **cgroup v2 backport** (`cgrp_dfl_root`), needed for cgroup-bpf attach
- cgroup-bpf hooks incl. sock_addr (bind/connect/sendmsg)
- uname spoofing for netbpfload/bpfloader (`f08945c89e8`, `b17894c6db1`)

## Two paths: **decided 2026-12-04: path A** (stay on 3.4, port eBPF down)

**A. Stay on 3.4 (mse_v1) and port the donor's eBPF + cgroup2 stack down.**
- + Keeps the exact kernel ABI the 2014 stock blobs (camera, MDSS, audio) work with today
- + Keeps 7 years of CVE backports
- - 3.4 → 3.10 infrastructure gap under the bpf code (cgroup core, RCU/percpu APIs, anon inodes, net core)

**B. Move amami to Sony's Open Devices 3.10.99 (`sonyxperiadev/kernel@aosp/LA.BF64.1.2.2_rb4.7`).**
- has `msm8974-v2.2-rhine_amami_row.dts` and `aosp_rhine_amami_defconfig`; last commit 2017-01
- + donor eBPF work is 3.10 → 3.10, mostly cherry-picks
- - different camera/MDSS/audio kernel interfaces: the stock-blob userspace from the 18.1 port will not just work;
  Sony's own AOSP camera on rhine was weak
- - no CVE backports since 2017 (would need to merge 3.10.108 + later fixes)

## Donor series

The donor's eBPF work came in as one branch: `Merge branch 'lineage-20-bpf'` = `5fc6156dca1`
(series = `5fc6156dca1^1..5fc6156dca1^2`, 1632 commits, 525 files, +61k/-18k), plus 67 bpf/cgroup
commits after the merge. The classified list is in `donor-lineage-20-bpf-series.txt`:

| area | commits |
|---|---|
| cgroup (core rewrite toward v2) | 566 |
| bpf core (kernel/bpf, filter.c, uapi) | 427 |
| kernfs/sysfs (cgroup v2 sits on kernfs) | 196 |
| misc | 166 |
| net/sched (cls_bpf, act_bpf) | 77 |
| net other (hooks in af_inet, sock, udp...) | 60 |
| other arch / tools / samples (skip) | 49 |
| arch/arm (JIT, syscall table) | 35 |
| security (selinux bpf hooks) | 29 |
| tracing | 27 |

## What Android 15 actually needs (from lineage-22.2 `Connectivity/bpf/progs/netd.c`)

The bpfloader picks programs by the kernel version it sees. Reporting **4.14** (instead of the donor's 4.19)
keeps the mandatory set smallest:

- maps: `HASH`, `ARRAY` (ringbuf/devmap only for 5.x / tethering offload)
- `cgroupskb/{ingress,egress}/stats$4_14`: `BPF_PROG_TYPE_CGROUP_SKB` attached to the **cgroup v2 root**
- `cgroupsock/inet_create` (min 4.14): `BPF_PROG_TYPE_CGROUP_SOCK`
- `skfilter/*/xtbpf`: `xt_bpf` match **revision 1** (pinned-object path mode, upstream 4.10)
- `schedact/ingress/account`: `act_bpf` (tc)
- helpers: `get_socket_cookie`, `get_socket_uid`, `skb_load_bytes`, `skb_load_bytes_relative`,
  `ktime_get_boot_ns` (may need a fallback to `ktime_get_ns`), map lookup/update/delete
- bpffs (`/sys/fs/bpf`) with pinning, plus selinux bpf hooks (`bpf`/`map_read`/`map_write`/`prog_run`)
- bind/connect/sendmsg/recvmsg hooks only load at >=4.19: **skip** at first

Tethering offload (`offload.c`, schedcls/xdp) is optional: tethering falls back to non-offloaded paths.

## Step order (each verified with `fastboot boot` on the running 18.1)

**Design change (2026-12-04): no kernfs port, no cgroup rewrite.** Android 15 only needs from cgroup2:
`uid_X/pid_Y` mkdir/rmdir, `cgroup.procs`, `cgroup.events` (populated + POLLPRI wakeups, used by
`KillProcessGroup`), `cgroup.controllers`, and `0::/path` in `/proc/<pid>/cgroup`. A controller-less
**named v1 hierarchy** already provides the hierarchy/migration part, so 3.4 gets a `cgroup2` fs type that
mounts one, plus the missing files. That replaces ~760 donor commits (kernfs 196 + cgroup 566) with
~200 lines. Userspace side: the device `cgroups.json` must drop `freezer` from `Cgroups2` (no v2
controllers; the cached-app freezer stays off).

1. ~~kernfs~~ / ~~cgroup core~~ → **cgroup2-lite: DONE** (patch 0001,
   `CONFIG_CGROUP2_LITE`, test `tests/kernel/cg2-lite.sh`: ALL PASS on device; 18.1 boots and already mounts it)
2. **eBPF core: DONE**: syscall (ARM 386), verifier, HASH/ARRAY/PERCPU_ARRAY/LPM maps, bpffs, obj info.
   Parallel to classic BPF, interpreter only (patches 0002-0007). Test `tests/kernel/bpf_maps.c`: 18/18 on device.
3. **cgroup-bpf: DONE** (patches 0008-0012): cgroup-bpf hosted by cgroup2-lite (pins separate from
   the css_set count, so rmdir works with live sockets; root pinned once mounted), socket cgroup
   recorded in sk_alloc, program types SOCKET_FILTER / CGROUP_SKB / CGROUP_SOCK
   (`net/core/filter_ebpf.c`), socket cookie (4.5) and uid helpers, hooks in sk_filter,
   ip(6)_finish_output, inet(6)_create. Test `tests/kernel/bpf_cgroup.c`: 42/42 on device.
   Gap vs upstream: removed cgroups don't see attaches made after their rmdir.
4. **xt_bpf + tc program types: DONE** (patches 0013-0020): SCHED_CLS / SCHED_ACT program types with
   the tc helpers Android 15 calls (they must *load*: several clatd/tethering/dscp programs have no
   kernel-version gate and netbpfload fails on non-optional load errors); `xt_bpf` revisions 0/1 with
   classic bytecode kept classic (`sk_unattached_filter_create`, 3.6) and pinned/fd eBPF socket
   filters. Fixed a donor bug: `bpf_prog_get_type_path()` ignored the program type.
   Test `tests/kernel/bpf_xt.c`: 40/40 on device, through real iptables/ip6tables rules.
   4b (optional, later): attaching tc programs (`cls_bpf`, `act_bpf`, `clsact` qdisc, 4.5). Android
   handles a failed tc attach by staying on its non-BPF paths (ClatCoordinator.maybeStartBpf,
   tethering offload, netd ingress rate limit), so this is a performance feature, not a blocker.
5. **SELinux bpf hooks, 4.14 version report: DONE** (patches 0021-0030).
   - LSM hooks + SELinux `bpf` class imported verbatim from a6010 (including its own later fix,
     0024), adapted in 0026 (security.h <-> bpf.h include cycle). `kernel.unprivileged_bpf_disabled`
     sysctl imported (the variable existed, the knob did not).
   - Version report: `CONFIG_UNAME_RELEASE_OVERRIDE="4.14.0-3.4.113-termorola"`, overridable at boot
     with `uname_release=` (empty = real 3.4). Made system-wide rather than "for bpfloader only":
     netd (`BpfHandler`: inet_create attach, map-lock test), tethering, clatd and libbpf all gate on
     `isAtLeastKernelVersion()` themselves, and they must agree with what netbpfload loaded.
   - Running LineageOS 18.1's real bpfloader against "4.14" found two more gaps, both fixed:
     the verifier refused unaligned packet loads (clatd/offload `rawip` programs; ARM 3.4 lacks
     `HAVE_EFFICIENT_UNALIGNED_ACCESS`, 0027), and `bpf_jit_enable`/`bpf_jit_kallsyms` were missing
     (no JIT here; 15's netbpfload treats a failed write as fatal on >= 4.14, 0028).
   - Result: 18.1 boots with its full eBPF networking stack on this kernel (netd "BPF support level:
     Extended [4.14]", xt_bpf chains, exact per-uid accounting; `tests/kernel/android-netd.sh`).
     Not supported: `tracepoint` programs (time_in_state.o, optional in 18.1 and 22.2: per-uid CPU
     time stats only).
   - Two test modes: with the 4.14 report netd owns the root cgroup (attached without
     `BPF_F_ALLOW_OVERRIDE`, so nothing can attach below it, upstream semantics), so the kernel-only
     suites need `kboot.sh "" uname_release=`; `android-netd.sh` needs the default.
6. **Android 15 userspace on this kernel: DONE** (patches 0031-0039). The real 22.2 netbpfload and
   BPF objects (built for `lineage_gsi_arm`, `tests/kernel/android15/build-modules.sh`) run on the
   18.1 test system (`android15/netbpfload.sh`: bind-mounted over the Tethering apex, preload shim
   for API level 35). Two more missing 3.15 syscalls surfaced, both fatal in Android 15:
   - **OFD locks** (`F_OFD_SETLK`): `bpfLock()` locks byte <map id> of every map fd netd,
     system_server and the network stack open read-write; netd's `mapLockTest()` aborts without
     them. Jeff Layton's series imported from a6010 (0031-0037) plus the close race fix (0038).
   - **`renameat2(RENAME_NOREPLACE)`**: netbpfload pins under a tmp name and moves it into place.
     Own backport, NOREPLACE only, checked in the syscall as upstream does since 4.9 (0039).
   Result: netbpfload v0.46 (API 35, "4.14") loads every program it selects (19 programs, 34 maps,
   `mainline_done`), exit 0; only 5.4+/5.8+/5.15+ variants are skipped by design. Emulating
   22.2 netd's init (`android15/netd22.c`): cgroup attach, xt_bpf program access, mapLockTest,
   BpfMap RW opens, and the real 22.2 programs count uid traffic exactly.
7. Next: LineageOS 22.2 device bring-up for amami (device/kernel trees, HAL forward ports,
   sepolicy, cgroups.json), then boot real 22.2. Kernel items that may still surface there:
   tc attach (4b), tracepoint programs (time_in_state), `uprobestats` (optional).
