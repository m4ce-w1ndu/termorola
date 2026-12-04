/*
 * cgroup2-lite test: emulates libprocessgroup's KillProcessGroup wait loop.
 * usage: cg2_events_poll <cgroup dir> <timeout ms>
 * Reads cgroup.events, then poll(POLLPRI) until "populated 0" or timeout.
 * Prints each wakeup and the elapsed time. Exit 0 if the group became empty.
 */
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int populated(int fd) {
    char buf[64] = {0};
    ssize_t n = pread(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) return -1;
    char *p = strstr(buf, "populated ");
    return p ? p[10] - '0' : -1;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s <cgroup dir> <timeout ms>\n", argv[0]); return 2; }
    char path[512];
    snprintf(path, sizeof(path), "%s/cgroup.events", argv[1]);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror(path); return 2; }
    long start = now_ms(), deadline = start + atol(argv[2]);
    int p;
    while ((p = populated(fd)) == 1 && now_ms() < deadline) {
        struct pollfd pfd = { .fd = fd, .events = POLLPRI };
        int r = poll(&pfd, 1, (int)(deadline - now_ms()));
        printf("poll -> %d revents=0x%x after %ld ms\n", r, pfd.revents, now_ms() - start);
    }
    printf("populated=%d after %ld ms\n", p, now_ms() - start);
    return p == 0 ? 0 : 1;
}
