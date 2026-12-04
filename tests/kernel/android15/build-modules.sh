#!/usr/bin/env bash
# Build the Android 15 (LineageOS 22.2) eBPF userspace that netbpfload.sh runs on the phone:
# netbpfload and the Tethering module's BPF objects, for the 32-bit ARM GSI target. Run inside
# the bonsai-build distrobox. (~4 min once soong has bootstrapped.)
set -e
cd "$(cd "$(dirname "$0")/../../.." && pwd)/src/lineage-22.2"
source build/envsetup.sh >/dev/null
lunch lineage_gsi_arm-bp1a-userdebug
m netbpfload clatd.o dscpPolicy.o netd.o offload.o offload@mainline.o test.o test@mainline.o
