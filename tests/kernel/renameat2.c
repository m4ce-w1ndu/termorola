/*
 * renameat2(2) with RENAME_NOREPLACE (3.15 syscall, here NOREPLACE only).
 * Android 15's netbpfload pins every map/program under a temporary name and
 * moves it into place with renameat2(..., RENAME_NOREPLACE). Exit code = failures.
 */
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "bpf_test.h"

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1 << 0)
#define RENAME_EXCHANGE  (1 << 1)
#endif
#define NR_renameat2 382	/* ARM */

static long r2(const char *a, const char *b, unsigned flags)
{
	return syscall(NR_renameat2, AT_FDCWD, a, AT_FDCWD, b, flags);
}
static void mk(const char *p, const char *s)
{
	int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	write(fd, s, strlen(s)); close(fd);
}
static int is(const char *p, const char *s)
{
	char b[16] = ""; int fd = open(p, O_RDONLY);
	if (fd < 0) return 0;
	read(fd, b, sizeof(b) - 1); close(fd);
	return !strcmp(b, s);
}

int main(void)
{
	const char *a = "/data/local/tmp/r2_a", *b = "/data/local/tmp/r2_b", *c = "/data/local/tmp/r2_c";
	unlink(a); unlink(b); unlink(c);
	mk(a, "A"); mk(b, "B");
	CHECK(r2(a, b, RENAME_NOREPLACE) < 0 && errno == EEXIST, "NOREPLACE onto an existing file -> EEXIST\n");
	CHECK(is(a, "A") && is(b, "B"), "both files untouched\n");
	CHECK(r2(a, c, RENAME_NOREPLACE) == 0 && is(c, "A") && access(a, F_OK) < 0, "NOREPLACE to a new name moves it\n");
	CHECK(r2(c, b, 0) == 0 && is(b, "A"), "flags 0 still replaces (plain rename)\n");
	CHECK(r2(b, c, RENAME_EXCHANGE) < 0 && errno == EINVAL, "RENAME_EXCHANGE -> EINVAL (not supported)\n");
	CHECK(r2(b, c, 1u << 7) < 0 && errno == EINVAL, "unknown flag -> EINVAL\n");
	CHECK(r2("/data/local/tmp/r2_none", c, RENAME_NOREPLACE) < 0 && errno == ENOENT, "missing source -> ENOENT\n");
	unlink(b); unlink(c);

	/* the netbpfload pattern on bpffs: pin as tmp in one dir, move into another */
	const char *d1 = "/sys/fs/bpf/termorola_r2a", *d2 = "/sys/fs/bpf/termorola_r2b";
	const char *tmp = "/sys/fs/bpf/termorola_r2a/tmp_map", *dst = "/sys/fs/bpf/termorola_r2b/map";
	unlink(tmp); unlink(dst); rmdir(d1); rmdir(d2);
	CHECK(mkdir(d1, 0700) == 0 && mkdir(d2, 0700) == 0, "bpffs dirs\n");
	union bpf_attr at; memset(&at, 0, sizeof(at));
	at.map_type = BPF_MAP_TYPE_ARRAY; at.key_size = 4; at.value_size = 4; at.max_entries = 1;
	int fd = sys_bpf(BPF_MAP_CREATE, &at);
	memset(&at, 0, sizeof(at)); at.pathname = (uintptr_t)tmp; at.bpf_fd = fd;
	CHECK(fd >= 0 && sys_bpf(BPF_OBJ_PIN, &at) == 0, "pin %s\n", tmp);
	CHECK(r2(tmp, dst, RENAME_NOREPLACE) == 0, "bpffs: renameat2 NOREPLACE across directories\n");
	memset(&at, 0, sizeof(at)); at.pathname = (uintptr_t)dst;
	int g = sys_bpf(BPF_OBJ_GET, &at);
	CHECK(g >= 0, "pinned map reachable under its new name\n");
	memset(&at, 0, sizeof(at)); at.pathname = (uintptr_t)tmp; at.bpf_fd = fd;
	sys_bpf(BPF_OBJ_PIN, &at);
	CHECK(r2(tmp, dst, RENAME_NOREPLACE) < 0 && errno == EEXIST, "bpffs: second pin onto it -> EEXIST\n");
	unlink(tmp); unlink(dst); rmdir(d1); rmdir(d2);

	printf(fails ? "renameat2 FAILED: %d failure(s)\n" : "renameat2: ALL PASS: %d failure(s)\n", fails);
	return fails;
}
