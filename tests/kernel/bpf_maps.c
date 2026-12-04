/*
 * Termorola kernel test: eBPF core (step 2). Exercises bpf(2) on the 3.4 kernel:
 * HASH / ARRAY / PERCPU_ARRAY maps, lookup/update/delete/get_next_key, bpffs pin +
 * BPF_OBJ_GET, BPF_OBJ_GET_INFO_BY_FD. Exit status = number of failed checks.
 */
#include <errno.h>
#include <linux/bpf.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static int fails;
#define CHECK(cond, ...) do { if (cond) printf("ok   " __VA_ARGS__); \
	else { fails++; printf("FAIL (errno=%d %s) ", errno, strerror(errno)); printf(__VA_ARGS__); } } while (0)

static long sys_bpf(int cmd, union bpf_attr *attr) {
	return syscall(__NR_bpf, cmd, attr, sizeof(*attr));
}
static int map_create(int type, int ksz, int vsz, int max) {
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_type = type; a.key_size = ksz; a.value_size = vsz; a.max_entries = max;
	return sys_bpf(BPF_MAP_CREATE, &a);
}
static int map_op(int cmd, int fd, const void *k, void *v, uint64_t flags) {
	union bpf_attr a; memset(&a, 0, sizeof(a));
	a.map_fd = fd; a.key = (uintptr_t)k; a.value = (uintptr_t)v; a.flags = flags;
	return sys_bpf(cmd, &a);
}

int main(void) {
	uint32_t k = 1, nk = 0; uint64_t v = 42, out = 0;
	printf("__NR_bpf = %d\n", __NR_bpf);

	int h = map_create(BPF_MAP_TYPE_HASH, 4, 8, 16);
	CHECK(h >= 0, "hash map create fd=%d\n", h);
	CHECK(map_op(BPF_MAP_UPDATE_ELEM, h, &k, &v, BPF_ANY) == 0, "hash update\n");
	CHECK(map_op(BPF_MAP_LOOKUP_ELEM, h, &k, &out, 0) == 0 && out == 42, "hash lookup = %llu\n", (unsigned long long)out);
	CHECK(map_op(BPF_MAP_UPDATE_ELEM, h, &k, &v, BPF_NOEXIST) < 0 && errno == EEXIST, "hash NOEXIST -> EEXIST\n");
	CHECK(map_op(BPF_MAP_GET_NEXT_KEY, h, NULL, &nk, 0) == 0 && nk == 1, "hash get_next_key(NULL) = %u\n", nk);
	for (uint32_t i = 2; i <= 16; i++) map_op(BPF_MAP_UPDATE_ELEM, h, &i, &v, BPF_ANY);
	uint32_t extra = 99;
	CHECK(map_op(BPF_MAP_UPDATE_ELEM, h, &extra, &v, BPF_ANY) < 0 && errno == E2BIG, "hash full -> E2BIG\n");
	CHECK(map_op(BPF_MAP_DELETE_ELEM, h, &k, NULL, 0) == 0, "hash delete\n");
	CHECK(map_op(BPF_MAP_LOOKUP_ELEM, h, &k, &out, 0) < 0 && errno == ENOENT, "hash lookup deleted -> ENOENT\n");

	int a = map_create(BPF_MAP_TYPE_ARRAY, 4, 8, 4);
	uint32_t idx = 3; v = 7;
	CHECK(a >= 0, "array map create fd=%d\n", a);
	CHECK(map_op(BPF_MAP_LOOKUP_ELEM, a, &idx, &out, 0) == 0 && out == 0, "array lookup zero-init\n");
	CHECK(map_op(BPF_MAP_UPDATE_ELEM, a, &idx, &v, BPF_ANY) == 0, "array update\n");
	CHECK(map_op(BPF_MAP_LOOKUP_ELEM, a, &idx, &out, 0) == 0 && out == 7, "array lookup = %llu\n", (unsigned long long)out);
	idx = 4;
	CHECK(map_op(BPF_MAP_UPDATE_ELEM, a, &idx, &v, BPF_ANY) < 0 && errno == E2BIG, "array out of range -> E2BIG\n");

	int p = map_create(BPF_MAP_TYPE_PERCPU_ARRAY, 4, 8, 4);
	CHECK(p >= 0, "percpu array create fd=%d\n", p);

	struct bpf_map_info info; memset(&info, 0, sizeof(info));
	union bpf_attr ia; memset(&ia, 0, sizeof(ia));
	ia.info.bpf_fd = h; ia.info.info_len = sizeof(info); ia.info.info = (uintptr_t)&info;
	CHECK(sys_bpf(BPF_OBJ_GET_INFO_BY_FD, &ia) == 0 && info.type == BPF_MAP_TYPE_HASH &&
	      info.key_size == 4 && info.value_size == 8 && info.max_entries == 16,
	      "obj_get_info: type=%u id=%u key=%u val=%u max=%u\n", info.type, info.id,
	      info.key_size, info.value_size, info.max_entries);

	const char *pin = "/sys/fs/bpf/termorola_test_map";
	unlink(pin);
	union bpf_attr pa; memset(&pa, 0, sizeof(pa));
	pa.pathname = (uintptr_t)pin; pa.bpf_fd = h;
	CHECK(sys_bpf(BPF_OBJ_PIN, &pa) == 0, "pin %s\n", pin);
	memset(&pa, 0, sizeof(pa)); pa.pathname = (uintptr_t)pin;
	int h2 = sys_bpf(BPF_OBJ_GET, &pa);
	uint32_t k2 = 2;
	CHECK(h2 >= 0 && map_op(BPF_MAP_LOOKUP_ELEM, h2, &k2, &out, 0) == 0 && out == 42,
	      "obj_get from bpffs fd=%d, lookup via pinned map ok\n", h2);
	CHECK(unlink(pin) == 0, "unpin\n");

	printf("%s: %d failure(s)\n", fails ? "bpf_maps FAILED" : "bpf_maps: ALL PASS", fails);
	return fails;
}
