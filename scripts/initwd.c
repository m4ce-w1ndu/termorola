/* Termorola diagnostic: RAM-boot-only /init wrapper. Forks a child that warm-reboots after
 * WD_SECS into the bootloader (fastboot; a warm reset, so the RAM console survives), then
 * execs the real chain (/bin/init_sony). Read the log by `fastboot boot`ing a recovery with adb
 * and `cat /proc/last_kmsg`. Freestanding: raw ARM EABI syscalls, no libc.
 * Build/pack: scripts/wdboot.sh */
#define WD_SECS 180
static long sc(long n, long a, long b, long c, long d) {
    register long r7 asm("r7") = n; register long r0 asm("r0") = a; register long r1 asm("r1") = b;
    register long r2 asm("r2") = c; register long r3 asm("r3") = d;
    asm volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2), "r"(r3) : "memory");
    return r0;
}
struct ts { long s, ns; };
static void kmsg(const char *m, long n) {
    long fd = sc(5 /*open*/, (long)"/dev/kmsg", 1 /*O_WRONLY*/, 0, 0);
    if (fd >= 0) { sc(4 /*write*/, fd, (long)m, n, 0); sc(6 /*close*/, fd, 0, 0, 0); }
}
void _start(void) {
    sc(14 /*mknod*/, (long)"/dev/kmsg", 020000 | 0600, (1 << 8) | 11, 0);
    if (sc(2 /*fork*/, 0, 0, 0, 0) == 0) {
        struct ts t = { WD_SECS, 0 };
        while (sc(162 /*nanosleep*/, (long)&t, (long)&t, 0, 0) != 0) {}
        kmsg("<0>termorola-wd: boot did not finish, warm reboot\n", 51);
        sc(36 /*sync*/, 0, 0, 0, 0);
        sc(88 /*reboot*/, 0xfee1dead, 672274793, 0xa1b2c3d4 /*RESTART2*/, (long)"bootloader");
        for (;;) {}
    }
    kmsg("<0>termorola-wd: armed, exec /bin/init_sony\n", 45);
    static char *argv[] = { "/init", 0 }, *envp[] = { 0 };
    sc(11 /*execve*/, (long)"/bin/init_sony", (long)argv, (long)envp, 0);
    kmsg("<0>termorola-wd: exec failed\n", 29);
    for (;;) {}
}
