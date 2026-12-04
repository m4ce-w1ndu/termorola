/*
 * Termorola kernel test: cgroup-bpf on cgroup2-lite (step 3).
 *
 * Hand-assembled CGROUP_SKB (ingress/egress) and CGROUP_SOCK programs are
 * attached to cgroups under /sys/fs/cgroup and observed through an array map:
 * propagation to existing and new descendants, drop / deny verdicts, detach,
 * the hierarchy attach rules, the socket uid/cookie helpers, __sk_buff and
 * bpf_sock context rewriting, and removing a cgroup that sockets still pin.
 *
 * Run as root (adb root) with cgroup2 mounted at /sys/fs/cgroup.
 * Exit status = number of failed checks.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/bpf.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <grp.h>
#include <unistd.h>

#define CG "/sys/fs/cgroup"
#define T  CG "/termorola_t"

static int fails;
#define CHECK(cond, ...) do { if (cond) printf("ok   " __VA_ARGS__); \
	else { fails++; printf("FAIL (errno=%d %s) ", errno, strerror(errno)); printf(__VA_ARGS__); } } while (0)

static long sys_bpf(int cmd, union bpf_attr *attr)
{
	return syscall(__NR_bpf, cmd, attr, sizeof(*attr));
}

/* ---- map: 16 x u64 ---- */
enum { M_EGRESS, M_INGRESS, M_UID, M_COOKIE, M_DROP, M_PROTO, M_DENY, M_UIDGID, M_SOCKS, M_DEVIF, M_N = 16 };
static int map_fd;

static uint64_t mget(uint32_t k)
{
	uint64_t v = ~0ull;
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = map_fd; a.key = (uintptr_t)&k; a.value = (uintptr_t)&v;
	sys_bpf(BPF_MAP_LOOKUP_ELEM, &a);
	return v;
}
static void mset(uint32_t k, uint64_t v)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = map_fd; a.key = (uintptr_t)&k; a.value = (uintptr_t)&v;
	sys_bpf(BPF_MAP_UPDATE_ELEM, &a);
}

/* ---- tiny eBPF assembler ---- */
static struct bpf_insn P[256];
static int n;
#define I(c, d, s, o, i) (P[n++] = (struct bpf_insn){ .code = (c), .dst_reg = (d), .src_reg = (s), .off = (o), .imm = (i) })
#define MOV_X(d, s)      I(BPF_ALU64 | BPF_MOV | BPF_X, d, s, 0, 0)
#define MOV_K(d, k)      I(BPF_ALU64 | BPF_MOV | BPF_K, d, 0, 0, k)
#define CALL(f)          I(BPF_JMP | BPF_CALL, 0, 0, 0, f)
#define EXIT()           I(BPF_JMP | BPF_EXIT, 0, 0, 0, 0)
#define LDX_W(d, s, o)   I(BPF_LDX | BPF_MEM | BPF_W, d, s, o, 0)
#define LDX_DW(d, s, o)  I(BPF_LDX | BPF_MEM | BPF_DW, d, s, o, 0)
#define STX_DW(d, s, o)  I(BPF_STX | BPF_MEM | BPF_DW, d, s, o, 0)
#define XADD_DW(d, s, o) I(BPF_STX | BPF_XADD | BPF_DW, d, s, o, 0)

/* r0 = &map[idx]; if the lookup fails, return `fail` from the program */
static void lookup(int idx, int fail)
{
	I(BPF_ST | BPF_MEM | BPF_W, BPF_REG_10, 0, -4, idx);
	I(BPF_LD | BPF_IMM | BPF_DW, BPF_REG_1, BPF_PSEUDO_MAP_FD, 0, map_fd);
	I(0, 0, 0, 0, 0);
	MOV_X(BPF_REG_2, BPF_REG_10);
	I(BPF_ALU64 | BPF_ADD | BPF_K, BPF_REG_2, 0, 0, -4);
	CALL(BPF_FUNC_map_lookup_elem);
	I(BPF_JMP | BPF_JNE | BPF_K, BPF_REG_0, 0, 2, 0);
	MOV_K(BPF_REG_0, fail);
	EXIT();
}
static void count(int idx)		/* map[idx]++ */
{
	lookup(idx, 1);
	MOV_K(BPF_REG_1, 1);
	XADD_DW(BPF_REG_0, BPF_REG_1, 0);
}
static void store_r7(int idx)		/* map[idx] = r7 */
{
	lookup(idx, 1);
	STX_DW(BPF_REG_0, BPF_REG_7, 0);
}
/* return map[idx] == 0 ? 1 : 0 */
static void verdict_unless(int idx)
{
	lookup(idx, 1);
	LDX_DW(BPF_REG_1, BPF_REG_0, 0);
	MOV_K(BPF_REG_0, 1);
	I(BPF_JMP | BPF_JEQ | BPF_K, BPF_REG_1, 0, 1, 0);
	MOV_K(BPF_REG_0, 0);
	EXIT();
}

static char log_buf[65536];
static int load(int type, const char *what)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.prog_type = type; a.insns = (uintptr_t)P; a.insn_cnt = n;
	a.license = (uintptr_t)"GPL";
	a.log_buf = (uintptr_t)log_buf; a.log_size = sizeof(log_buf); a.log_level = 1;
	log_buf[0] = 0;
	int fd = sys_bpf(BPF_PROG_LOAD, &a);
	CHECK(fd >= 0, "load %s (%d insns) fd=%d\n", what, n, fd);
	if (fd < 0)
		printf("---- verifier log ----\n%s\n----\n", log_buf);
	n = 0;
	return fd;
}

static int prog_egress(void)
{
	MOV_X(BPF_REG_6, BPF_REG_1);
	count(M_EGRESS);
	MOV_X(BPF_REG_1, BPF_REG_6); CALL(BPF_FUNC_get_socket_uid);    MOV_X(BPF_REG_7, BPF_REG_0); store_r7(M_UID);
	MOV_X(BPF_REG_1, BPF_REG_6); CALL(BPF_FUNC_get_socket_cookie); MOV_X(BPF_REG_7, BPF_REG_0); store_r7(M_COOKIE);
	LDX_W(BPF_REG_7, BPF_REG_6, offsetof(struct __sk_buff, protocol)); store_r7(M_PROTO);
	verdict_unless(M_DROP);
	return load(BPF_PROG_TYPE_CGROUP_SKB, "cgroup_skb egress");
}
static int prog_ingress(void)
{
	count(M_INGRESS);
	MOV_K(BPF_REG_0, 1);
	EXIT();
	return load(BPF_PROG_TYPE_CGROUP_SKB, "cgroup_skb ingress");
}
static int prog_sock(void)
{
	MOV_X(BPF_REG_6, BPF_REG_1);
	count(M_SOCKS);
	LDX_W(BPF_REG_7, BPF_REG_6, offsetof(struct bpf_sock, bound_dev_if)); store_r7(M_DEVIF);
	CALL(BPF_FUNC_get_current_uid_gid); MOV_X(BPF_REG_7, BPF_REG_0); store_r7(M_UIDGID);
	verdict_unless(M_DENY);
	return load(BPF_PROG_TYPE_CGROUP_SOCK, "cgroup_sock inet_create");
}

static int attach(const char *cg, int prog, int type, int flags)
{
	int cfd = open(cg, O_RDONLY | O_DIRECTORY);
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.target_fd = cfd; a.attach_bpf_fd = prog; a.attach_type = type; a.attach_flags = flags;
	int r = sys_bpf(BPF_PROG_ATTACH, &a);
	int e = errno;
	close(cfd);
	errno = e;
	return r;
}
static int detach(const char *cg, int type)
{
	int cfd = open(cg, O_RDONLY | O_DIRECTORY);
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.target_fd = cfd; a.attach_type = type;
	int r = sys_bpf(BPF_PROG_DETACH, &a);
	int e = errno;
	close(cfd);
	errno = e;
	return r;
}

static void enter(const char *cg)
{
	char p[256], pid[16];
	snprintf(p, sizeof(p), "%s/cgroup.procs", cg);
	int fd = open(p, O_WRONLY);
	int len = snprintf(pid, sizeof(pid), "%d", getpid());
	if (fd < 0 || write(fd, pid, len) != len) {
		printf("FAIL cannot enter %s: %s\n", cg, strerror(errno));
		fails++;
	}
	close(fd);
}

/* UDP round trip on loopback between two sockets created in the current cgroup */
struct pair { int rx, tx; struct sockaddr_in to; };
static int pair_open(struct pair *p)
{
	socklen_t l = sizeof(p->to);
	memset(&p->to, 0, sizeof(p->to));
	p->to.sin_family = AF_INET;
	p->to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	p->rx = socket(AF_INET, SOCK_DGRAM, 0);
	p->tx = socket(AF_INET, SOCK_DGRAM, 0);
	if (p->rx < 0 || p->tx < 0)
		return -1;
	struct timeval tv = { 0, 200000 };
	setsockopt(p->rx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	if (bind(p->rx, (struct sockaddr *)&p->to, sizeof(p->to)))
		return -1;
	return getsockname(p->rx, (struct sockaddr *)&p->to, &l);
}
/* returns 0 if the datagram was sent and received, else -errno of sendto / -EAGAIN */
static int pair_ping(struct pair *p)
{
	char b[8] = "ping";
	if (sendto(p->tx, b, 4, 0, (struct sockaddr *)&p->to, sizeof(p->to)) != 4)
		return -errno;
	if (recv(p->rx, b, sizeof(b), 0) != 4)
		return -EAGAIN;
	return 0;
}
static void pair_close(struct pair *p)
{
	close(p->rx);
	close(p->tx);
}

int main(void)
{
	struct pair p;
	uint64_t before;

	/* fresh tree: T, T/c1 (exists before attach) */
	rmdir(T "/c1"); rmdir(T "/c2"); rmdir(T);
	CHECK(mkdir(T, 0755) == 0 && mkdir(T "/c1", 0755) == 0, "mkdir %s/{,c1}\n", T);

	union bpf_attr ma; memset(&ma, 0, sizeof(ma));
	ma.map_type = BPF_MAP_TYPE_ARRAY; ma.key_size = 4; ma.value_size = 8; ma.max_entries = M_N;
	map_fd = sys_bpf(BPF_MAP_CREATE, &ma);
	CHECK(map_fd >= 0, "array map fd=%d\n", map_fd);

	int eg = prog_egress(), in = prog_ingress(), sk = prog_sock();
	if (eg < 0 || in < 0 || sk < 0)
		return 100;

	/* bad targets */
	int nfd = open("/dev/null", O_RDONLY);
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.target_fd = nfd; a.attach_bpf_fd = eg; a.attach_type = BPF_CGROUP_INET_EGRESS;
	CHECK(sys_bpf(BPF_PROG_ATTACH, &a) < 0 && errno == EBADF, "attach to /dev/null -> EBADF\n");
	close(nfd);
	CHECK(attach(T, in, BPF_CGROUP_INET_EGRESS, 0) == 0, "attach (prog type is not checked against skb direction) ok\n");
	CHECK(detach(T, BPF_CGROUP_INET_EGRESS) == 0, "detach it\n");
	CHECK(attach(T, sk, BPF_CGROUP_INET_EGRESS, 0) < 0 && errno == EINVAL, "cgroup_sock prog on egress -> EINVAL\n");

	/* attach to the parent; c1 already exists and must inherit */
	CHECK(attach(T, eg, BPF_CGROUP_INET_EGRESS, BPF_F_ALLOW_OVERRIDE) == 0, "attach egress to %s (override)\n", T);
	CHECK(attach(T, in, BPF_CGROUP_INET_INGRESS, 0) == 0, "attach ingress to %s\n", T);
	CHECK(attach(T "/c1", in, BPF_CGROUP_INET_INGRESS, 0) < 0 && errno == EPERM,
	      "child attach under non-overridable parent -> EPERM\n");

	enter(T "/c1");
	CHECK(pair_open(&p) == 0, "udp pair in c1, port %d\n", ntohs(p.to.sin_port));
	CHECK(pair_ping(&p) == 0, "ping through egress+ingress programs\n");
	CHECK(mget(M_EGRESS) >= 1 && mget(M_INGRESS) >= 1, "counted egress=%llu ingress=%llu\n",
	      (unsigned long long)mget(M_EGRESS), (unsigned long long)mget(M_INGRESS));
	CHECK(mget(M_UID) == getuid(), "bpf_get_socket_uid = %llu\n", (unsigned long long)mget(M_UID));
	uint64_t ck = mget(M_COOKIE);
	CHECK(ck != 0 && pair_ping(&p) == 0 && mget(M_COOKIE) == ck, "bpf_get_socket_cookie = %llu, stable\n",
	      (unsigned long long)ck);
	CHECK(mget(M_PROTO) == htons(0x0800), "__sk_buff.protocol = 0x%llx (ETH_P_IP, be)\n",
	      (unsigned long long)mget(M_PROTO));

	mset(M_DROP, 1);
	CHECK(pair_ping(&p) == -EPERM, "egress verdict 0 -> sendto EPERM\n");
	mset(M_DROP, 0);
	CHECK(pair_ping(&p) == 0, "verdict 1 again -> passes\n");

	/* override on the child replaces the parent's egress program there */
	CHECK(attach(T "/c1", in, BPF_CGROUP_INET_EGRESS, 0) == 0, "override egress on c1 with a counting-only prog\n");
	mset(M_DROP, 1);
	CHECK(pair_ping(&p) == 0, "c1's own program wins over the parent's dropping one\n");
	CHECK(detach(T "/c1", BPF_CGROUP_INET_EGRESS) == 0, "detach c1 egress\n");
	CHECK(pair_ping(&p) == -EPERM, "parent's program effective again -> EPERM\n");
	mset(M_DROP, 0);

	/* socket creation hook */
	CHECK(attach(T "/c1", sk, BPF_CGROUP_INET_SOCK_CREATE, 0) == 0, "attach inet_create to c1\n");
	before = mget(M_SOCKS);
	int s = socket(AF_INET6, SOCK_DGRAM, 0);
	CHECK(s >= 0 && mget(M_SOCKS) == before + 1, "socket(AF_INET6) runs the program\n");
	close(s);
	CHECK(mget(M_UIDGID) == ((uint64_t)getgid() << 32 | getuid()), "get_current_uid_gid = 0x%llx\n",
	      (unsigned long long)mget(M_UIDGID));
	CHECK(mget(M_DEVIF) == 0, "bpf_sock.bound_dev_if = %llu\n", (unsigned long long)mget(M_DEVIF));
	mset(M_DENY, 1);
	s = socket(AF_INET, SOCK_STREAM, 0);
	CHECK(s < 0 && errno == EPERM, "deny -> socket(AF_INET) EPERM\n");
	s = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(s >= 0, "AF_UNIX not affected\n");
	close(s);
	mset(M_DENY, 0);

	/* as an app-like uid/gid (keeping AID_INET for paranoid networking) */
	const uid_t app = 10123;
	pid_t pid = fork();
	if (pid == 0) {
		gid_t inet = 3003;
		struct pair c;
		if (setgroups(1, &inet) || setgid(app) || setuid(app))
			_exit(2);
		_exit(pair_open(&c) || pair_ping(&c) ? 1 : 0);
	}
	int st = -1;
	waitpid(pid, &st, 0);
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "uid %u child: socket + ping\n", app);
	CHECK(mget(M_UID) == app, "bpf_get_socket_uid = %llu for the app socket\n", (unsigned long long)mget(M_UID));
	CHECK(mget(M_UIDGID) == ((uint64_t)app << 32 | app), "get_current_uid_gid = 0x%llx for the app\n",
	      (unsigned long long)mget(M_UIDGID));

	CHECK(detach(T "/c1", BPF_CGROUP_INET_SOCK_CREATE) == 0, "detach inet_create\n");

	/* a cgroup created after the attach inherits too */
	CHECK(mkdir(T "/c2", 0755) == 0, "mkdir c2 after attach\n");
	enter(T "/c2");
	struct pair q;
	pair_open(&q);
	before = mget(M_EGRESS);
	CHECK(pair_ping(&q) == 0 && mget(M_EGRESS) > before, "new child c2 inherits egress\n");
	pair_close(&q);

	/* outside the subtree nothing runs */
	enter(CG);
	pair_open(&q);
	before = mget(M_EGRESS);
	CHECK(pair_ping(&q) == 0 && mget(M_EGRESS) == before, "root cgroup socket not counted\n");
	pair_close(&q);

	/* rmdir c1 while p's sockets still pin it: works, sockets keep running c1's programs */
	CHECK(rmdir(T "/c1") == 0, "rmdir c1 with live sockets\n");
	before = mget(M_EGRESS);
	CHECK(pair_ping(&p) == 0 && mget(M_EGRESS) > before, "socket of removed c1 still filtered\n");
	pair_close(&p);

	/* detach and tear down */
	CHECK(detach(T, BPF_CGROUP_INET_EGRESS) == 0 && detach(T, BPF_CGROUP_INET_INGRESS) == 0, "detach parent progs\n");
	CHECK(detach(T, BPF_CGROUP_INET_EGRESS) < 0 && errno == ENOENT, "detach again -> ENOENT\n");
	CHECK(rmdir(T "/c2") == 0 && rmdir(T) == 0, "rmdir c2, %s\n", T);

	printf("%s: %d failure(s)\n", fails ? "bpf_cgroup FAILED" : "bpf_cgroup: ALL PASS", fails);
	return fails;
}
