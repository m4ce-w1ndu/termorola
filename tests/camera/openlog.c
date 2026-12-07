// LD_PRELOAD file-access logger: ptrace (strace) doesn't work on this 3.4 kernel, so log failed
// open/openat/fopen/access/stat calls from inside the process. Output: stderr.
//   LD_PRELOAD=/data/local/tmp/libopenlog.so <command>
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <unistd.h>

static void report(const char* fn, const char* path, int err) {
    if (!path || !strncmp(path, "/proc/", 6) || !strncmp(path, "/dev/__properties__", 19)) return;
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "[openlog] %s(%s) -> %s\n", fn, path, strerror(err));
    if (n > 0) write(2, buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
}
#define REAL(ret, name, ...) static ret (*real)(__VA_ARGS__); \
    if (!real) real = __loader_dlsym(RTLD_NEXT, name, (const void*)&report)

// dlopen/dlsym: forward through the loader with the *caller's* address, so namespace decisions
// are the same as without the preload, and log failures with the linker's message.
extern void* __loader_dlopen(const char* filename, int flags, const void* caller_addr);
extern void* __loader_dlsym(void* handle, const char* symbol, const void* caller_addr);
extern char* __loader_dlerror(void);

void* dlopen(const char* filename, int flags) {
    void* r = __loader_dlopen(filename, flags, __builtin_return_address(0));
    if (!r) {
        char buf[600];
        const char* e = __loader_dlerror();
        int n = snprintf(buf, sizeof(buf), "[openlog] dlopen(%s) -> %s\n", filename ? filename : "NULL",
                         e ? e : "?");
        if (n > 0) write(2, buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
    }
    return r;
}
void* dlsym(void* handle, const char* symbol) {
    void* r = __loader_dlsym(handle, symbol, __builtin_return_address(0));
    if (!r && handle != RTLD_NEXT) {
        char buf[400];
        int n = snprintf(buf, sizeof(buf), "[openlog] dlsym(%s) -> not found\n", symbol ? symbol : "NULL");
        if (n > 0) write(2, buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
    }
    return r;
}

// failed ioctls: device path, request, errno (V4L2 / msm_camera / ion problems show up here)
int ioctl(int fd, int request, ...) {
    REAL(int, "ioctl", int, int, ...);
    va_list ap; va_start(ap, request); void* arg = va_arg(ap, void*); va_end(ap);
    int r = real(fd, request, arg);
    if (r < 0) {
        int e = errno;
        char link[64], path[256] = "?";
        snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
        ssize_t n = readlink(link, path, sizeof(path) - 1);
        if (n > 0) path[n] = 0;
        if (strncmp(path, "socket:", 7) && strncmp(path, "anon_inode:", 11) && strstr(path, "binder") == NULL) {
            char buf[400];
            int m = snprintf(buf, sizeof(buf), "[openlog] ioctl(%s, 0x%08x) -> %s\n", path,
                             (unsigned)request, strerror(e));
            if (m > 0) write(2, buf, m < (int)sizeof(buf) ? m : (int)sizeof(buf) - 1);
        }
        errno = e;
    }
    return r;
}

int open(const char* path, int flags, ...) {
    REAL(int, "open", const char*, int, ...);
    va_list ap; va_start(ap, flags); int mode = va_arg(ap, int); va_end(ap);
    int r = real(path, flags, mode);
    if (r < 0) { int e = errno; report("open", path, e); errno = e; }
    return r;
}
int openat(int dirfd, const char* path, int flags, ...) {
    REAL(int, "openat", int, const char*, int, ...);
    va_list ap; va_start(ap, flags); int mode = va_arg(ap, int); va_end(ap);
    int r = real(dirfd, path, flags, mode);
    if (r < 0) { int e = errno; report("openat", path, e); errno = e; }
    return r;
}
FILE* fopen(const char* path, const char* m) {
    REAL(FILE*, "fopen", const char*, const char*);
    FILE* f = real(path, m);
    if (!f) { int e = errno; report("fopen", path, e); errno = e; }
    return f;
}
int access(const char* path, int mode) {
    REAL(int, "access", const char*, int);
    int r = real(path, mode);
    if (r < 0) { int e = errno; report("access", path, e); errno = e; }
    return r;
}
int stat(const char* path, struct stat* st) {
    REAL(int, "stat", const char*, struct stat*);
    int r = real(path, st);
    if (r < 0) { int e = errno; report("stat", path, e); errno = e; }
    return r;
}
