/*
 * SELinux "bpf" class (step 5): bpf() is mediated by the policy, not only by
 * capabilities. Run as root from adb (su domain). Exit code = failures.
 *
 * As su, creating a map and loading a program must work. Then the process
 * switches its own context to untrusted_app (dyntransition, which only the
 * permissive su domain may do) and must get EACCES for both: Android's policy
 * never grants map_create / prog_load outside bpfloader, and with
 * kernel.unprivileged_bpf_disabled=0 (what netbpfload sets) DAC alone would
 * allow them, so EACCES can only come from SELinux. An fd opened before the
 * switch keeps working (upstream semantics: checks happen when an fd is made
 * or received, not on every use).
 */
#include <fcntl.h>
#include <unistd.h>
#include "bpf_test.h"

#define APP "u:r:untrusted_app:s0:c512,c768"

static int mk_map(void)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_type = BPF_MAP_TYPE_ARRAY; a.key_size = 4; a.value_size = 8; a.max_entries = 1;
	return sys_bpf(BPF_MAP_CREATE, &a);
}

static int mk_prog(void)
{
	n = 0; MOV_K(0, 0); EXIT();
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.prog_type = BPF_PROG_TYPE_SOCKET_FILTER; a.insns = (uintptr_t)P; a.insn_cnt = n;
	a.license = (uintptr_t)"GPL";
	return sys_bpf(BPF_PROG_LOAD, &a);
}

static int write_file(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY), r = -1;
	if (fd >= 0) { r = write(fd, s, strlen(s)) == (ssize_t)strlen(s) ? 0 : -1; close(fd); }
	return r;
}

int main(void)
{
	char ctx[128] = "";
	int fd = open("/proc/self/attr/current", O_RDONLY);
	if (fd >= 0) { ssize_t l = read(fd, ctx, sizeof(ctx) - 1); ctx[l > 0 ? l : 0] = 0; close(fd); }
	printf("context: %s\n", ctx);
	CHECK(write_file("/proc/sys/kernel/unprivileged_bpf_disabled", "0\n") == 0,
	      "kernel.unprivileged_bpf_disabled=0 (as netbpfload sets it)\n");

	int m = mk_map(), p = mk_prog();
	CHECK(m >= 0, "map_create as %s\n", ctx);
	CHECK(p >= 0, "prog_load as %s\n", ctx);
	map_fd = m;

	if (write_file("/proc/self/attr/current", APP)) {
		printf("FAIL (errno=%d %s) cannot switch to %s (needs adb root on a userdebug build)\n",
		       errno, strerror(errno), APP);
		return fails + 1;
	}
	printf("context: %s\n", APP);
	int m2 = mk_map();
	CHECK(m2 < 0 && errno == EACCES, "map_create as untrusted_app -> EACCES\n");
	int p2 = mk_prog();
	CHECK(p2 < 0 && errno == EACCES, "prog_load as untrusted_app -> EACCES\n");
	mset(0, 42);
	CHECK(mget(0) == 42, "fd opened before the switch still usable\n");

	printf(fails ? "bpf_selinux FAILED: %d failure(s)\n" : "bpf_selinux: ALL PASS: %d failure(s)\n", fails);
	return fails;
}
