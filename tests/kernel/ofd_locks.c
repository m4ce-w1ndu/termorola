/*
 * Open file description locks (F_OFD_*, 3.15), as Android 15 uses them on bpf
 * maps (BpfSyscallWrappers.h bpfLock(): an OFD lock on byte <map id> of the
 * map fd; netd's mapLockTest() aborts unless they behave). Exit code = failures.
 */
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include "bpf_test.h"

#ifndef F_OFD_GETLK
#define F_OFD_GETLK  36
#define F_OFD_SETLK  37
#define F_OFD_SETLKW 38
#endif

static int lk(int fd, short type, off_t start)
{
	struct flock64 fl = { .l_type = type, .l_whence = SEEK_SET, .l_start = start, .l_len = 1 };
	return fcntl(fd, F_OFD_SETLK, &fl);
}

/* --- the bpf part, a transcription of BpfSyscallWrappers.h + mapLockTest() --- */
static int map_id(int fd)
{
	struct bpf_map_info info; memset(&info, 0, sizeof(info));
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.info.bpf_fd = fd; a.info.info_len = sizeof(info); a.info.info = (uintptr_t)&info;
	return sys_bpf(BPF_OBJ_GET_INFO_BY_FD, &a) ? -1 : (int)info.id;
}
static int obj_get(const char *path, unsigned flags)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.pathname = (uintptr_t)path; a.file_flags = flags;
	return sys_bpf(BPF_OBJ_GET, &a);
}
static int bpf_lock(int fd, short type)
{
	if (fd < 0) return fd;
	int id = map_id(fd);
	if (id <= 0) { printf("     map id failed (errno=%d)\n", errno); close(fd); return -1; }
	if (!lk(fd, type, id)) return fd;
	close(fd);
	return -1;
}
#define RW_EXCL(p) bpf_lock(obj_get(p, 0), F_WRLCK)
#define RW(p)      bpf_lock(obj_get(p, 0), F_RDLCK)
#define RO(p)      obj_get(p, BPF_F_RDONLY)
#define WO(p)      bpf_lock(obj_get(p, BPF_F_WRONLY), F_WRLCK)

static void pin(int type, const char *path)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_type = type; a.key_size = 4; a.value_size = 4; a.max_entries = 1;
	int fd = sys_bpf(BPF_MAP_CREATE, &a);
	unlink(path);
	memset(&a, 0, sizeof(a)); a.pathname = (uintptr_t)path; a.bpf_fd = fd;
	CHECK(fd >= 0 && sys_bpf(BPF_OBJ_PIN, &a) == 0, "pin %s\n", path);
	close(fd);
}

int main(void)
{
	/* plain file semantics */
	const char *f = "/data/local/tmp/ofd_locks.tmp";
	int a = open(f, O_RDWR | O_CREAT | O_TRUNC, 0600), b = open(f, O_RDWR), c = dup(a);
	CHECK(lk(a, F_WRLCK, 0) == 0, "F_OFD_SETLK write lock\n");
	CHECK(lk(b, F_WRLCK, 0) < 0 && errno == EAGAIN, "other open file description, same process -> EAGAIN\n");
	CHECK(lk(c, F_WRLCK, 0) == 0, "dup of the same description -> same owner, ok\n");
	struct flock64 q = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = 0, .l_len = 1 };
	CHECK(fcntl(b, F_OFD_GETLK, &q) == 0 && q.l_type == F_WRLCK && q.l_pid == -1,
	      "F_OFD_GETLK reports the lock with l_pid -1 (got type %d pid %d)\n", q.l_type, (int)q.l_pid);
	int d = open(f, O_RDONLY); close(d);	/* classic POSIX locks would all drop here */
	CHECK(lk(b, F_WRLCK, 0) < 0 && errno == EAGAIN, "closing an unrelated fd keeps the lock\n");
	pid_t pid = fork();
	if (!pid) _exit(lk(c, F_WRLCK, 0) == 0 ? 0 : 1);	/* child shares the description */
	int st; waitpid(pid, &st, 0);
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "forked child owns the inherited lock too\n");
	close(a);
	CHECK(lk(b, F_WRLCK, 0) < 0, "still held while a dup is open\n");
	close(c);
	CHECK(lk(b, F_WRLCK, 0) == 0, "released on the last close of the description\n");
	close(b); unlink(f);
	CHECK(fcntl(open("/dev/null", O_RDONLY), F_OFD_SETLK, NULL) < 0 && errno == EFAULT,
	      "F_OFD_SETLK is a known command (NULL arg -> EFAULT, not EINVAL)\n");

	/* Android 15 netd mapLockTest(), on our own pinned maps */
	const char *m1 = "/sys/fs/bpf/termorola_lock_array", *m2 = "/sys/fs/bpf/termorola_lock_hash";
	pin(BPF_MAP_TYPE_ARRAY, m1);
	pin(BPF_MAP_TYPE_HASH, m2);
	int fd0 = RW_EXCL(m1); CHECK(fd0 >= 0, "fd0 exclusive RW m1\n");
	int fd1 = RW_EXCL(m2); CHECK(fd1 >= 0, "fd1 exclusive RW m2 (no conflict with fd0)\n");
	int fd2 = RW_EXCL(m2); CHECK(fd2 < 0, "fd2 exclusive RW m2 busy (fd1)\n");
	int fd3 = RO(m2);      CHECK(fd3 >= 0, "fd3 RO m2 (no lock)\n");
	int fd4 = RW(m2);      CHECK(fd4 < 0, "fd4 RW m2 busy (fd1)\n");
	close(fd1);
	int fd5 = RO(m2);      CHECK(fd5 >= 0, "fd5 RO m2\n");
	int fd6 = RW(m2);      CHECK(fd6 >= 0, "fd6 RW m2 now ok\n");
	int fd7 = RO(m2);      CHECK(fd7 >= 0, "fd7 RO m2\n");
	int fd8 = RW_EXCL(m2); CHECK(fd8 < 0, "fd8 exclusive RW m2 busy (fd6)\n");
	close(fd0);
	int fd9 = WO(m1);      CHECK(fd9 >= 0, "fd9 WO m1 (exclusive) after fd0 closed\n");
	unlink(m1); unlink(m2);

	printf(fails ? "ofd_locks FAILED: %d failure(s)\n" : "ofd_locks: ALL PASS: %d failure(s)\n", fails);
	return fails;
}
