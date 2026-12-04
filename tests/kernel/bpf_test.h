/*
 * Termorola kernel tests: shared bpf(2) wrapper, check macro and a tiny eBPF
 * assembler (the tests hand-assemble their programs; no BPF toolchain needed).
 */
#ifndef TERMOROLA_BPF_TEST_H
#define TERMOROLA_BPF_TEST_H

#include <errno.h>
#include <stdint.h>
#include <linux/bpf.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static int fails;
#define CHECK(cond, ...) do { if (cond) printf("ok   " __VA_ARGS__); \
	else { fails++; printf("FAIL (errno=%d %s) ", errno, strerror(errno)); printf(__VA_ARGS__); } } while (0)

static inline long sys_bpf(int cmd, union bpf_attr *attr)
{
	return syscall(__NR_bpf, cmd, attr, sizeof(*attr));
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

/* ---- one u64 array map per test ---- */
static int map_fd;

static inline uint64_t mget(uint32_t k)
{
	uint64_t v = ~0ull;
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = map_fd; a.key = (uintptr_t)&k; a.value = (uintptr_t)&v;
	sys_bpf(BPF_MAP_LOOKUP_ELEM, &a);
	return v;
}
static inline void mset(uint32_t k, uint64_t v)
{
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = map_fd; a.key = (uintptr_t)&k; a.value = (uintptr_t)&v;
	sys_bpf(BPF_MAP_UPDATE_ELEM, &a);
}

/* r0 = &map[idx]; if the lookup fails, return `fail` from the program */
static inline void lookup(int idx, int fail)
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
static inline void count(int idx)		/* map[idx]++ */
{
	lookup(idx, 1);
	MOV_K(BPF_REG_1, 1);
	XADD_DW(BPF_REG_0, BPF_REG_1, 0);
}
static inline void store_r7(int idx)		/* map[idx] = r7 */
{
	lookup(idx, 1);
	STX_DW(BPF_REG_0, BPF_REG_7, 0);
}
/* return map[idx] == 0 ? 1 : 0 */
static inline void verdict_unless(int idx)
{
	lookup(idx, 1);
	LDX_DW(BPF_REG_1, BPF_REG_0, 0);
	MOV_K(BPF_REG_0, 1);
	I(BPF_JMP | BPF_JEQ | BPF_K, BPF_REG_1, 0, 1, 0);
	MOV_K(BPF_REG_0, 0);
	EXIT();
}

static char log_buf[65536];
static inline int load(int type, const char *what)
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

#endif
