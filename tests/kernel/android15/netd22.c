/*
 * What Android 15's netd does with the programs netbpfload pinned (BpfHandler.cpp
 * initPrograms() + initMaps() on a >= 4.14 kernel), then a traffic check through the real
 * 22.2 cgroup programs. Run after netbpfload.sh, on a boot whose root cgroup is free
 * (scripts/kboot.sh "" uname_release=, netbpfload.sh with NBL_UNAME=4.14.0). Exit code = failures.
 */
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../bpf_test.h"

#define NETD "/sys/fs/bpf/netd_shared/"
#define F_OFD_SETLK 37

static int obj_get(const char *path, unsigned flags)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.pathname = (uintptr_t)path; a.file_flags = flags;
	return sys_bpf(BPF_OBJ_GET, &a);
}
static int attach(int cg, const char *prog, int type)
{
	int p = obj_get(prog, BPF_F_RDONLY);
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.target_fd = cg; a.attach_bpf_fd = p; a.attach_type = type;
	int r = p < 0 ? -1 : sys_bpf(BPF_PROG_ATTACH, &a);
	if (p >= 0) close(p);
	return r;
}
static int detach(int cg, int type)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.target_fd = cg; a.attach_type = type;
	return sys_bpf(BPF_PROG_DETACH, &a);
}
static int bpf_lock(int fd, short type)	/* BpfSyscallWrappers.h */
{
	if (fd < 0) return fd;
	struct bpf_map_info info; memset(&info, 0, sizeof(info));
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.info.bpf_fd = fd; a.info.info_len = sizeof(info); a.info.info = (uintptr_t)&info;
	if (sys_bpf(BPF_OBJ_GET_INFO_BY_FD, &a) || !info.id) { close(fd); return -1; }
	struct flock64 fl = { .l_type = type, .l_whence = SEEK_SET, .l_start = info.id, .l_len = 1 };
	if (!fcntl(fd, F_OFD_SETLK, &fl)) return fd;
	close(fd);
	return -1;
}
#define RW_EXCL(p) bpf_lock(obj_get(p, 0), F_WRLCK)
#define RW(p)      bpf_lock(obj_get(p, 0), F_RDLCK)
#define RO(p)      obj_get(p, BPF_F_RDONLY)
#define WO(p)      bpf_lock(obj_get(p, BPF_F_WRONLY), F_WRLCK)

struct stats { uint64_t rxPackets, rxBytes, txPackets, txBytes; };	/* netd.h StatsValue */
static struct stats uid_stats(int map, uint32_t uid)
{
	struct stats v; memset(&v, 0, sizeof(v));
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = map; a.key = (uintptr_t)&uid; a.value = (uintptr_t)&v;
	sys_bpf(BPF_MAP_LOOKUP_ELEM, &a);
	return v;
}

int main(void)
{
	int cg = open("/sys/fs/cgroup", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
	CHECK(cg >= 0, "open /sys/fs/cgroup (U+ mandates this mount point)\n");

	/* initPrograms() */
	const char *xt[] = { "prog_netd_skfilter_allowlist_xtbpf", "prog_netd_skfilter_denylist_xtbpf",
			     "prog_netd_skfilter_egress_xtbpf", "prog_netd_skfilter_ingress_xtbpf" };
	char p[128];
	for (unsigned i = 0; i < 4; i++) {
		snprintf(p, sizeof(p), NETD "%s", xt[i]);
		int fd = RO(p);
		CHECK(fd >= 0, "checkProgramAccessible %s\n", xt[i]);
		close(fd);
	}
	CHECK(attach(cg, NETD "prog_netd_cgroupskb_egress_stats", BPF_CGROUP_INET_EGRESS) == 0, "attach egress_stats\n");
	CHECK(attach(cg, NETD "prog_netd_cgroupskb_ingress_stats", BPF_CGROUP_INET_INGRESS) == 0, "attach ingress_stats\n");
	CHECK(attach(cg, NETD "prog_netd_cgroupsock_inet_create", BPF_CGROUP_INET_SOCK_CREATE) == 0, "attach inet_create (4.14+)\n");

	/* initMaps(): mapLockTest() on netd's own test maps, then BpfMap init (mapRetrieveRW) */
	const char *m1 = NETD "map_netd_lock_array_test_map", *m2 = NETD "map_netd_lock_hash_test_map";
	int fd0 = RW_EXCL(m1), fd1 = RW_EXCL(m2), fd2 = RW_EXCL(m2), fd3 = RO(m2), fd4 = RW(m2);
	CHECK(fd0 >= 0 && fd1 >= 0 && fd2 < 0 && fd3 >= 0 && fd4 < 0, "mapLockTest part 1\n");
	close(fd1);
	int fd5 = RO(m2), fd6 = RW(m2), fd7 = RO(m2), fd8 = RW_EXCL(m2);
	CHECK(fd5 >= 0 && fd6 >= 0 && fd7 >= 0 && fd8 < 0, "mapLockTest part 2\n");
	close(fd0);
	int fd9 = WO(m1);
	CHECK(fd9 >= 0, "mapLockTest part 3\n");
	const char *maps[] = { "map_netd_stats_map_A", "map_netd_stats_map_B", "map_netd_configuration_map",
			       "map_netd_uid_permission_map", "map_netd_cookie_tag_map" };
	for (unsigned i = 0; i < 5; i++) {
		snprintf(p, sizeof(p), NETD "%s", maps[i]);
		int fd = RW(p);
		CHECK(fd >= 0, "BpfMap init (mapRetrieveRW) %s\n", maps[i]);
		close(fd);
	}

	/* the real 22.2 programs count traffic: 3 pings as uid 2000 over lo */
	int st = RO(NETD "map_netd_app_uid_stats_map");
	CHECK(st >= 0, "open app_uid_stats_map\n");
	struct stats b = uid_stats(st, 2000);
	if (!fork()) { execl("/data/local/tmp/asuid", "asuid", "2000", "ping", "-c", "3", "-W", "1", "127.0.0.1", (char *)0); _exit(127); }
	int ws; wait(&ws);
	CHECK(WIFEXITED(ws) && WEXITSTATUS(ws) == 0, "ping as uid 2000\n");
	struct stats a = uid_stats(st, 2000);
	CHECK(a.txPackets - b.txPackets == 3 && a.txBytes - b.txBytes == 252, "egress counted: +%llu packets +%llu bytes (want 3 / 252)\n",
	      (unsigned long long)(a.txPackets - b.txPackets), (unsigned long long)(a.txBytes - b.txBytes));
	CHECK(a.rxPackets - b.rxPackets == 3 && a.rxBytes - b.rxBytes == 252, "ingress counted: +%llu packets +%llu bytes (want 3 / 252)\n",
	      (unsigned long long)(a.rxPackets - b.rxPackets), (unsigned long long)(a.rxBytes - b.rxBytes));

	/* leave the root cgroup as we found it */
	detach(cg, BPF_CGROUP_INET_EGRESS); detach(cg, BPF_CGROUP_INET_INGRESS); detach(cg, BPF_CGROUP_INET_SOCK_CREATE);
	printf(fails ? "netd22 FAILED: %d failure(s)\n" : "netd22: ALL PASS: %d failure(s)\n", fails);
	return fails;
}
