// Dump what Sony's HAL1 camera reports on amami: camera_info and the full parameter string of
// each camera, opened through the device's camera module (the LineageOS wrapper in
// /system/lib/hw/camera.msm8974.so). Input for the HAL1 -> HAL3 adapter's static metadata.
// Build (seconds, no Android build): tests/camera/build.sh; run as root with cameraserver stopped:
//   adb shell 'stop cameraserver; /data/local/tmp/hal1_dump /system/lib/hw/camera.qcom.so'
// Sony's HAL1 needs what cameraserver normally provides: callbacks (request_memory allocates the
// HAL's buffers; ashmem-backed here) and a binder thread pool. Without them it crashes in
// excal:ExposureC.
#include <android/sharedmem.h>
#include <dlfcn.h>
#include <signal.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hardware/camera.h>
#include <hardware/hardware.h>

// debuggerd can't ptrace threads on this 3.4 kernel ("failed to fetch registers"), so report
// segfaults ourselves: fault address, pc and lr, each resolved to library + offset.
static void where(const char* what, uintptr_t a) {
    Dl_info di{};
    if (dladdr(reinterpret_cast<void*>(a), &di) && di.dli_fname)
        fprintf(stderr, "  %s %08zx  %s + 0x%zx  (%s)\n", what, (size_t)a, di.dli_fname,
                (size_t)(a - reinterpret_cast<uintptr_t>(di.dli_fbase)),
                di.dli_sname ? di.dli_sname : "?");
    else
        fprintf(stderr, "  %s %08zx  (unmapped)\n", what, (size_t)a);
}
static void on_crash(int sig, siginfo_t* si, void* ctx) {
    auto* uc = static_cast<ucontext_t*>(ctx);
    char name[32] = "?";
    FILE* f = fopen("/proc/thread-self/comm", "r");
    if (f) { if (fgets(name, sizeof(name), f)) name[strcspn(name, "\n")] = 0; fclose(f); }
    fprintf(stderr, "\n*** signal %d in thread %ld (%s), fault addr %p\n", sig, (long)syscall(SYS_gettid),
            name, si->si_addr);
    where("pc", uc->uc_mcontext.arm_pc);
    where("lr", uc->uc_mcontext.arm_lr);
    uintptr_t* sp = reinterpret_cast<uintptr_t*>(uc->uc_mcontext.arm_sp);
    fprintf(stderr, "  stack words that point into code:\n");
    for (int i = 0; i < 512; i++) {
        Dl_info di{};
        if (dladdr(reinterpret_cast<void*>(sp[i]), &di) && di.dli_fname && strstr(di.dli_fname, ".so"))
            where("  sp", sp[i]);
    }
    _exit(128 + sig);
}

struct Mem {
    camera_memory_t mem;
    int fd;
    size_t size;
};

static void mem_release(camera_memory_t* m) {
    Mem* x = reinterpret_cast<Mem*>(m->handle);
    munmap(m->data, x->size);
    close(x->fd);
    delete x;
}

// HAL1 request_memory: ashmem region, mapped, fd in handle-compatible form
static camera_memory_t* request_memory(int fd, size_t buf_size, unsigned int num_bufs, void*) {
    size_t size = buf_size * num_bufs;
    Mem* x = new Mem{};
    x->size = size;
    x->fd = fd >= 0 ? dup(fd) : ASharedMemory_create("hal1_dump", size);
    x->mem.data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, x->fd, 0);
    x->mem.size = size;
    x->mem.handle = x;
    x->mem.release = mem_release;
    return &x->mem;
}
static void notify_cb(int32_t msg, int32_t a, int32_t b, void*) {
    fprintf(stderr, "notify msg 0x%x %d %d\n", msg, a, b);
}
static void data_cb(int32_t msg, const camera_memory_t*, unsigned int, camera_frame_metadata_t*, void*) {
    fprintf(stderr, "data msg 0x%x\n", msg);
}
static void data_ts_cb(int64_t /* nsecs_t */, int32_t msg, const camera_memory_t*, unsigned int, void*) {
    fprintf(stderr, "data_ts msg 0x%x\n", msg);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    struct sigaction sa{};
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    // binder thread pool (platform-only API, not in the NDK: resolve it at runtime)
    if (void* b = dlopen("libbinder_ndk.so", RTLD_NOW)) {
        auto setmax = reinterpret_cast<bool (*)(uint32_t)>(
                dlsym(b, "ABinderProcess_setThreadPoolMaxThreadCount"));
        auto start = reinterpret_cast<void (*)()>(dlsym(b, "ABinderProcess_startThreadPool"));
        if (setmax) setmax(4);
        if (start) start();
    }
    // hal1_dump [module.so] [ids, e.g. "0,0,1"] [delay ms before each open] [-q: no params]
    const char* path = argc > 1 ? argv[1] : "/system/lib/hw/camera.qcom.so";
    const char* ids = argc > 2 ? argv[2] : nullptr;
    int delay_ms = argc > 3 ? atoi(argv[3]) : 0;
    bool quiet = argc > 4 && !strcmp(argv[4], "-q");
    void* h = dlopen(path, RTLD_NOW);
    if (!h) { fprintf(stderr, "dlopen %s: %s\n", path, dlerror()); return 1; }
    auto* mod = reinterpret_cast<camera_module_t*>(dlsym(h, HAL_MODULE_INFO_SYM_AS_STR));
    if (!mod) { fprintf(stderr, "no HMI in %s\n", path); return 1; }
    printf("module: %s, module_api 0x%x\n", mod->common.name, mod->common.module_api_version);
    int n = mod->get_number_of_cameras();
    printf("cameras: %d\n", n);
    int list[16], cnt = 0;
    if (ids) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s", ids);
        char* sv = nullptr;
        for (char* t = strtok_r(buf, ",", &sv); t && cnt < 16; t = strtok_r(nullptr, ",", &sv))
            list[cnt++] = atoi(t);
    } else {
        for (int id = 0; id < n && id < 16; id++) list[cnt++] = id;
    }
    for (int k = 0; k < cnt; k++) {
        int id = list[k];
        if (delay_ms) usleep(delay_ms * 1000);
        camera_info info{};
        mod->get_camera_info(id, &info);
        printf("\n== camera %d: facing %d orientation %d device_version 0x%x\n", id, info.facing,
               info.orientation, info.device_version);
        char name[8];
        snprintf(name, sizeof(name), "%d", id);
        hw_device_t* dev = nullptr;
        int rc = mod->common.methods->open(&mod->common, name, &dev);
        if (rc || !dev) { printf("open failed: %d\n", rc); continue; }
        printf("open OK\n");
        auto* cam = reinterpret_cast<camera_device_t*>(dev);
        cam->ops->set_callbacks(cam, notify_cb, data_cb, data_ts_cb, request_memory, nullptr);
        // HAL1_DUMP_WAIT_MS: wait after open before reading parameters (async pipeline init?)
        if (const char* w = getenv("HAL1_DUMP_WAIT_MS")) usleep(atoi(w) * 1000);
        char* params = quiet ? nullptr : cam->ops->get_parameters(cam);
        // one key=value per line
        char* save = nullptr;
        for (char* p = params ? strtok_r(params, ";", &save) : nullptr; p;
             p = strtok_r(nullptr, ";", &save))
            printf("%s\n", p);
        if (params && cam->ops->put_parameters) cam->ops->put_parameters(cam, params);
        cam->ops->release(cam);
        dev->close(dev);
    }
    return 0;
}
