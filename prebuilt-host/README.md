Binaries needed on a machine without the 18.1 tree (committed so a fresh checkout can flash and debug):
- `fastboot-29`: Linux x86-64 fastboot built by the 18.1 tree. Platform-tools 37+ hangs on amami's
  bootloader (`fetch super`). Alternative: platform-tools r29.0.6 from Google.
- `recovery-18.1-amami.img`: Lineage 18.1 recovery for amami. RAM-boot it (`fastboot boot`) to read
  `/proc/last_kmsg` and the persisted logcat after a failed 22.2 boot; its adb works on the 3.4 kernel
  after one `adb reconnect offline` (22.2 recovery's adb does not). See HANDOFF.md.
