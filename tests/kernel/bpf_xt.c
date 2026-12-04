/*
 * Termorola kernel test: xt_bpf and the tc program types (step 4).
 *
 *  - xt_bpf revision 1 with a pinned eBPF SOCKET_FILTER program, driven through
 *    real iptables / ip6tables rules (mangle POSTROUTING, as netd) on loopback: match / no match, the socket
 *    uid and cookie helpers, __sk_buff len / ifindex, bpf_skb_load_bytes;
 *  - classic --bytecode filters (classic BPF via sk_unattached_filter_create);
 *  - pinned programs of the wrong type and invalid bytecode are refused;
 *  - SCHED_CLS / SCHED_ACT programs load: direct packet access (read + write,
 *    which adds the unclone prologue) and every tc helper Android 15 calls.
 *
 * Run as root (adb root). Exit status = number of failed checks.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <net/if.h>

#include "bpf_test.h"

#define PIN       "/sys/fs/bpf/termorola_xt"
#define PIN_WRONG "/sys/fs/bpf/termorola_xt_wrong"

enum { X_HITS, X_UID, X_COOKIE, X_LEN, X_IFINDEX, X_PROTO, X_NOMATCH, X_N = 8 };

#define LDX_B(d, s, o)  I(BPF_LDX | BPF_MEM | BPF_B, d, s, o, 0)
#define STX_B(d, s, o)  I(BPF_STX | BPF_MEM | BPF_B, d, s, o, 0)
#define ST_DW(d, o, k)  I(BPF_ST | BPF_MEM | BPF_DW, d, 0, o, k)
#define ADD_K(d, k)     I(BPF_ALU64 | BPF_ADD | BPF_K, d, 0, 0, k)

static int prog_xt(void)
{
	MOV_X(BPF_REG_6, BPF_REG_1);
	count(X_HITS);
	MOV_X(BPF_REG_1, BPF_REG_6); CALL(BPF_FUNC_get_socket_uid);    MOV_X(BPF_REG_7, BPF_REG_0); store_r7(X_UID);
	MOV_X(BPF_REG_1, BPF_REG_6); CALL(BPF_FUNC_get_socket_cookie); MOV_X(BPF_REG_7, BPF_REG_0); store_r7(X_COOKIE);
	LDX_W(BPF_REG_7, BPF_REG_6, offsetof(struct __sk_buff, len));     store_r7(X_LEN);
	LDX_W(BPF_REG_7, BPF_REG_6, offsetof(struct __sk_buff, ifindex)); store_r7(X_IFINDEX);
	/* bpf_skb_load_bytes(skb, 9, fp-16, 1): IPv4 protocol (data is at L3 in netfilter) */
	ST_DW(BPF_REG_10, -16, 0);
	MOV_X(BPF_REG_1, BPF_REG_6);
	MOV_K(BPF_REG_2, 9);
	MOV_X(BPF_REG_3, BPF_REG_10); ADD_K(BPF_REG_3, -16);
	MOV_K(BPF_REG_4, 1);
	CALL(BPF_FUNC_skb_load_bytes);
	LDX_B(BPF_REG_7, BPF_REG_10, -16); store_r7(X_PROTO);
	verdict_unless(X_NOMATCH);	/* 1 = match */
	return load(BPF_PROG_TYPE_SOCKET_FILTER, "socket_filter for xt_bpf");
}

/* ---- loopback UDP ---- */
struct pair { int rx, tx, family; struct sockaddr_storage to; socklen_t len; };

static int pair_open(struct pair *p, int family)
{
	memset(p, 0, sizeof(*p));
	p->family = family;
	if (family == AF_INET) {
		struct sockaddr_in *a = (struct sockaddr_in *)&p->to;
		a->sin_family = AF_INET;
		a->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		p->len = sizeof(*a);
	} else {
		struct sockaddr_in6 *a = (struct sockaddr_in6 *)&p->to;
		a->sin6_family = AF_INET6;
		a->sin6_addr = in6addr_loopback;
		p->len = sizeof(*a);
	}
	p->rx = socket(family, SOCK_DGRAM, 0);
	p->tx = socket(family, SOCK_DGRAM, 0);
	struct timeval tv = { 0, 200000 };
	setsockopt(p->rx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	if (p->rx < 0 || p->tx < 0 || bind(p->rx, (struct sockaddr *)&p->to, p->len))
		return -1;
	return getsockname(p->rx, (struct sockaddr *)&p->to, &p->len);
}
static int pair_port(struct pair *p)
{
	return ntohs(p->family == AF_INET ? ((struct sockaddr_in *)&p->to)->sin_port
					  : ((struct sockaddr_in6 *)&p->to)->sin6_port);
}
static int pair_ping(struct pair *p)
{
	char b[8] = "ping";
	if (sendto(p->tx, b, 4, 0, (struct sockaddr *)&p->to, p->len) != 4)
		return -errno;
	if (recv(p->rx, b, sizeof(b), 0) != 4)
		return -EAGAIN;
	return 0;
}

static int sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int sh(const char *fmt, ...)
{
	char cmd[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(cmd, sizeof(cmd), fmt, ap);
	va_end(ap);
	strncat(cmd, " 2>/dev/null", sizeof(cmd) - strlen(cmd) - 1);
	return system(cmd);
}

static void xt_tests(int prog)
{
	struct pair p4, p6;
	uint64_t before;

	unlink(PIN);
	union bpf_attr pa; memset(&pa, 0, sizeof(pa));
	pa.pathname = (uintptr_t)PIN; pa.bpf_fd = prog;
	CHECK(sys_bpf(BPF_OBJ_PIN, &pa) == 0, "pin socket_filter at %s\n", PIN);

	CHECK(pair_open(&p4, AF_INET) == 0 && pair_open(&p6, AF_INET6) == 0, "udp pairs (v4 port %d, v6 port %d)\n",
	      pair_port(&p4), pair_port(&p6));
	int port = pair_port(&p4), port6 = pair_port(&p6);

	/* ---- revision 1, pinned eBPF, in mangle POSTROUTING like netd (skb->dev is set there) ---- */
	CHECK(sh("iptables -w -t mangle -I POSTROUTING -o lo -p udp --dport %d -m bpf --object-pinned %s -j DROP", port, PIN) == 0,
	      "iptables -m bpf --object-pinned rule added\n");
	before = mget(X_HITS);
	CHECK(pair_ping(&p4) == -EPERM, "program returns 1 -> match -> DROP (sendto EPERM)\n");
	CHECK(mget(X_HITS) == before + 1, "program ran once per packet\n");
	CHECK(mget(X_UID) == getuid(), "bpf_get_socket_uid = %llu\n", (unsigned long long)mget(X_UID));
	CHECK(mget(X_COOKIE) != 0, "bpf_get_socket_cookie = %llu\n", (unsigned long long)mget(X_COOKIE));
	CHECK(mget(X_LEN) == 20 + 8 + 4, "__sk_buff.len = %llu (IPv4 + UDP + 4)\n", (unsigned long long)mget(X_LEN));
	CHECK(mget(X_IFINDEX) == if_nametoindex("lo"), "__sk_buff.ifindex = %llu (lo)\n",
	      (unsigned long long)mget(X_IFINDEX));
	CHECK(mget(X_PROTO) == IPPROTO_UDP, "bpf_skb_load_bytes(9) = %llu (UDP)\n", (unsigned long long)mget(X_PROTO));
	mset(X_NOMATCH, 1);
	CHECK(pair_ping(&p4) == 0, "program returns 0 -> no match -> delivered\n");
	mset(X_NOMATCH, 0);
	CHECK(sh("iptables -w -t mangle -D POSTROUTING -o lo -p udp --dport %d -m bpf --object-pinned %s -j DROP", port, PIN) == 0 &&
	      pair_ping(&p4) == 0, "rule deleted -> delivered\n");

	CHECK(sh("ip6tables -w -t mangle -I POSTROUTING -o lo -p udp --dport %d -m bpf --object-pinned %s -j DROP", port6, PIN) == 0,
	      "ip6tables rule with the same program\n");
	CHECK(pair_ping(&p6) == -EPERM && mget(X_LEN) == 40 + 8 + 4, "IPv6 match, len = %llu\n",
	      (unsigned long long)mget(X_LEN));
	sh("ip6tables -w -t mangle -D POSTROUTING -o lo -p udp --dport %d -m bpf --object-pinned %s -j DROP", port6, PIN);
	CHECK(pair_ping(&p6) == 0, "ip6tables rule deleted\n");

	/* ---- classic bytecode ---- */
	CHECK(sh("iptables -w -I OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '1,6 0 0 1' -j DROP", port) == 0 &&
	      pair_ping(&p4) == -EPERM, "classic 'ret #1' matches\n");
	sh("iptables -w -D OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '1,6 0 0 1' -j DROP", port);
	/* ldb [9]; jeq #17 -> ret 1 : ret 0 */
	const char *udp_bc = "4,48 0 0 9,21 0 1 17,6 0 0 1,6 0 0 0";
	CHECK(sh("iptables -w -I OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '%s' -j DROP", port, udp_bc) == 0 &&
	      pair_ping(&p4) == -EPERM, "classic 'ldb [9]; jeq #17' matches UDP\n");
	sh("iptables -w -D OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '%s' -j DROP", port, udp_bc);
	CHECK(sh("iptables -w -I OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '1,6 0 0 0' -j DROP", port) == 0 &&
	      pair_ping(&p4) == 0, "classic 'ret #0' doesn't match\n");
	sh("iptables -w -D OUTPUT -o lo -p udp --dport %d -m bpf --bytecode '1,6 0 0 0' -j DROP", port);
	CHECK(sh("iptables -w -I OUTPUT -o lo -m bpf --bytecode '1,21 0 5 17' -j DROP") != 0,
	      "invalid classic program (jump out of range) refused\n");

	/* ---- wrong program type ---- */
	MOV_K(BPF_REG_0, 1);
	EXIT();
	int wrong = load(BPF_PROG_TYPE_CGROUP_SKB, "cgroup_skb (wrong type for xt_bpf)");
	unlink(PIN_WRONG);
	memset(&pa, 0, sizeof(pa));
	pa.pathname = (uintptr_t)PIN_WRONG; pa.bpf_fd = wrong;
	sys_bpf(BPF_OBJ_PIN, &pa);
	int added = sh("iptables -w -I OUTPUT -o lo -m bpf --object-pinned %s -j DROP", PIN_WRONG) == 0;
	CHECK(!added, "pinned cgroup_skb program refused by xt_bpf\n");
	if (added)
		sh("iptables -w -D OUTPUT -o lo -m bpf --object-pinned %s -j DROP", PIN_WRONG);
	unlink(PIN_WRONG);
	unlink(PIN);
}

/* ---- tc program loads ---- */
static void tc_direct_access(int type, const char *what)
{
	/* r2 = data, r3 = data_end; if (r2 + 14 > r3) return; r5 = pkt[0]; pkt[0] = r5 */
	LDX_W(BPF_REG_2, BPF_REG_1, offsetof(struct __sk_buff, data));
	LDX_W(BPF_REG_3, BPF_REG_1, offsetof(struct __sk_buff, data_end));
	MOV_X(BPF_REG_4, BPF_REG_2);
	ADD_K(BPF_REG_4, 14);
	I(BPF_JMP | BPF_JGT | BPF_X, BPF_REG_4, BPF_REG_3, 2, 0);
	LDX_B(BPF_REG_5, BPF_REG_2, 0);
	STX_B(BPF_REG_2, BPF_REG_5, 0);
	MOV_K(BPF_REG_0, 0);
	EXIT();
	int fd = load(type, what);
	close(fd);
}

/* load a tc program that calls one helper with the given argument setup */
static void tc_call(int type, int helper, const char *name)
{
	char what[96];
	MOV_X(BPF_REG_6, BPF_REG_1);
	ST_DW(BPF_REG_10, -8, 0);
	switch (helper) {
	case BPF_FUNC_skb_store_bytes:	/* (skb, 0, fp-8, 4, 0) */
		MOV_K(BPF_REG_2, 0); MOV_X(BPF_REG_3, BPF_REG_10); ADD_K(BPF_REG_3, -8);
		MOV_K(BPF_REG_4, 4); MOV_K(BPF_REG_5, 0); break;
	case BPF_FUNC_l3_csum_replace:	/* (skb, 10, 0, 0, 2) */
	case BPF_FUNC_l4_csum_replace:
		MOV_K(BPF_REG_2, 10); MOV_K(BPF_REG_3, 0); MOV_K(BPF_REG_4, 0); MOV_K(BPF_REG_5, 2); break;
	case BPF_FUNC_csum_diff:	/* (fp-8, 8, fp-8, 8, 0) */
		MOV_X(BPF_REG_1, BPF_REG_10); ADD_K(BPF_REG_1, -8); MOV_K(BPF_REG_2, 8);
		MOV_X(BPF_REG_3, BPF_REG_10); ADD_K(BPF_REG_3, -8); MOV_K(BPF_REG_4, 8); MOV_K(BPF_REG_5, 0); break;
	case BPF_FUNC_csum_update:	/* (skb, 0) */
	case BPF_FUNC_skb_pull_data:
		MOV_K(BPF_REG_2, 0); break;
	case BPF_FUNC_redirect:		/* (ifindex 1, 0) */
		MOV_K(BPF_REG_1, 1); MOV_K(BPF_REG_2, 0); break;
	case BPF_FUNC_skb_change_proto:	/* (skb, htons(ETH_P_IPV6), 0) */
		MOV_K(BPF_REG_2, htons(0x86dd)); MOV_K(BPF_REG_3, 0); break;
	case BPF_FUNC_skb_change_head:	/* (skb, 14, 0) */
		MOV_K(BPF_REG_2, 14); MOV_K(BPF_REG_3, 0); break;
	case BPF_FUNC_skb_adjust_room:	/* (skb, 20, BPF_ADJ_ROOM_NET, 0) */
		MOV_K(BPF_REG_2, 20); MOV_K(BPF_REG_3, 0); MOV_K(BPF_REG_4, 0); break;
	default:			/* (skb) or no arguments */
		break;
	}
	CALL(helper);
	MOV_K(BPF_REG_0, 0);
	EXIT();
	snprintf(what, sizeof(what), "%s calling %s", type == BPF_PROG_TYPE_SCHED_CLS ? "sched_cls" : "sched_act", name);
	int fd = load(type, what);
	close(fd);
}

int main(void)
{
	union bpf_attr ma; memset(&ma, 0, sizeof(ma));
	ma.map_type = BPF_MAP_TYPE_ARRAY; ma.key_size = 4; ma.value_size = 8; ma.max_entries = X_N;
	map_fd = sys_bpf(BPF_MAP_CREATE, &ma);
	CHECK(map_fd >= 0, "array map fd=%d\n", map_fd);

	int xt = prog_xt();
	if (xt >= 0)
		xt_tests(xt);

	/* socket filters must not get the tc (packet-writing) helpers */
	tc_call(BPF_PROG_TYPE_SCHED_CLS, BPF_FUNC_skb_store_bytes, "skb_store_bytes");
	MOV_X(BPF_REG_6, BPF_REG_1); ST_DW(BPF_REG_10, -8, 0);
	MOV_K(BPF_REG_2, 0); MOV_X(BPF_REG_3, BPF_REG_10); ADD_K(BPF_REG_3, -8); MOV_K(BPF_REG_4, 4); MOV_K(BPF_REG_5, 0);
	CALL(BPF_FUNC_skb_store_bytes); MOV_K(BPF_REG_0, 0); EXIT();
	union bpf_attr la; memset(&la, 0, sizeof(la));
	la.prog_type = BPF_PROG_TYPE_SOCKET_FILTER; la.insns = (uintptr_t)P; la.insn_cnt = n;
	la.license = (uintptr_t)"GPL";
	CHECK(sys_bpf(BPF_PROG_LOAD, &la) < 0 && errno == EINVAL, "socket_filter calling skb_store_bytes refused\n");
	n = 0;

	tc_direct_access(BPF_PROG_TYPE_SCHED_CLS, "sched_cls direct packet read+write");
	tc_direct_access(BPF_PROG_TYPE_SCHED_ACT, "sched_act direct packet read+write");
	static const struct { int id; const char *name; } helpers[] = {
		{ BPF_FUNC_l3_csum_replace, "l3_csum_replace" },
		{ BPF_FUNC_l4_csum_replace, "l4_csum_replace" },
		{ BPF_FUNC_csum_diff, "csum_diff" },
		{ BPF_FUNC_csum_update, "csum_update" },
		{ BPF_FUNC_redirect, "redirect" },
		{ BPF_FUNC_skb_change_proto, "skb_change_proto" },
		{ BPF_FUNC_skb_change_head, "skb_change_head" },
		{ BPF_FUNC_skb_adjust_room, "skb_adjust_room" },
		{ BPF_FUNC_skb_pull_data, "skb_pull_data" },
		{ BPF_FUNC_ktime_get_boot_ns, "ktime_get_boot_ns" },
		{ BPF_FUNC_get_socket_cookie, "get_socket_cookie" },
		{ BPF_FUNC_get_hash_recalc, "get_hash_recalc" },
	};
	for (unsigned i = 0; i < sizeof(helpers) / sizeof(helpers[0]); i++)
		tc_call(BPF_PROG_TYPE_SCHED_CLS, helpers[i].id, helpers[i].name);
	tc_call(BPF_PROG_TYPE_SCHED_ACT, BPF_FUNC_skb_store_bytes, "skb_store_bytes");

	printf("%s: %d failure(s)\n", fails ? "bpf_xt FAILED" : "bpf_xt: ALL PASS", fails);
	return fails;
}
