// Probe HAL1 video recording on amami: does Sony's HAL deliver 3840x2160 through start_recording,
// at what rate, in which buffer layout, and how fast can the CPU copy it into an encoder buffer?
// Input for 4K recording in the HAL1 -> HAL3 adapter. Build: tests/camera/build.sh. Run as root
// with cameraserver and the camera provider stopped:
//   rec4k_probe <module.so> <WxH> <metadata 0|1> <seconds> [frame dump file]
#include <android/sharedmem.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <hardware/camera.h>
#include <hardware/gralloc.h>
#include <hardware/hardware.h>
typedef int64_t nsecs_t;

static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
struct Mem { camera_memory_t mem; int fd; size_t size, buf; };
static void mem_release(camera_memory_t* m) {
    Mem* x = (Mem*)m->handle; munmap(m->data, x->size); close(x->fd); delete x;
}
static camera_memory_t* request_memory(int fd, size_t bs, unsigned n, void*) {
    Mem* x = new Mem{}; x->buf = bs; x->size = bs * n;
    x->fd = fd >= 0 ? dup(fd) : ASharedMemory_create("rec4k", x->size);
    x->mem.data = mmap(nullptr, x->size, PROT_READ | PROT_WRITE, MAP_SHARED, x->fd, 0);
    if (x->mem.data == MAP_FAILED) { printf("request_memory(fd %d, %zu x %u): mmap failed\n", fd, bs, n); close(x->fd); delete x; return nullptr; }
    if (bs > 1000000) printf("request_memory(fd %d, %zu x %u)\n", fd, bs, n);
    x->mem.size = x->size; x->mem.handle = x; x->mem.release = mem_release; return &x->mem;
}
// --- preview window backed by gralloc
static alloc_device_t* gAlloc; static gralloc_module_t* gGr;
struct Win { preview_stream_ops_t ops; };
struct Buf { buffer_handle_t h; int stride; bool out; };
static std::mutex gW; static std::vector<Buf> gB; static int gC = 8, gWd, gHt, gF, gU, gPrev;
static int dq(preview_stream_ops*, buffer_handle_t** b, int* s) {
    std::lock_guard<std::mutex> l(gW);
    if (gB.empty()) { gB.resize(gC); for (auto& x : gB) { x = {}; int rc = gAlloc->alloc(gAlloc, gWd, gHt, gF, gU | GRALLOC_USAGE_HW_CAMERA_WRITE | GRALLOC_USAGE_SW_READ_OFTEN, &x.h, &x.stride); if (rc) { printf("preview alloc %d\n", rc); return -12; } } }
    for (auto& x : gB) if (!x.out) { x.out = true; *b = &x.h; *s = x.stride; return 0; }
    return -16;
}
static int ret(buffer_handle_t* b) { for (auto& x : gB) if (&x.h == b) x.out = false; return 0; }
static int enq(preview_stream_ops*, buffer_handle_t* b) { std::lock_guard<std::mutex> l(gW); gPrev++; return ret(b); }
static int can(preview_stream_ops*, buffer_handle_t* b) { std::lock_guard<std::mutex> l(gW); return ret(b); }
static int cnt(preview_stream_ops*, int c) { gC = c + 2; return 0; }
static int geo(preview_stream_ops*, int w, int h, int f) { gWd = w; gHt = h; gF = f; printf("preview %dx%d fmt 0x%x\n", w, h, f); return 0; }
static int crop(preview_stream_ops*, int, int, int, int) { return 0; }
static int usage(preview_stream_ops*, int u) { gU = u; return 0; }
static int swp(preview_stream_ops*, int) { return 0; }
static int mun(const preview_stream_ops*, int* c) { *c = 2; return 0; }
static int lck(preview_stream_ops*, buffer_handle_t*) { return 0; }
static int tst(preview_stream_ops*, int64_t) { return 0; }
// --- recording frames: queued to a worker, released there
struct Fr { const camera_memory_t* m; unsigned i; nsecs_t ts; };
static std::mutex gQ; static std::condition_variable gQc; static std::deque<Fr> gFr;
static void notify(int32_t m, int32_t a, int32_t b, void*) { printf("notify msg 0x%x %d %d\n", m, a, b); }
static void data(int32_t, const camera_memory_t*, unsigned, camera_frame_metadata_t*, void*) {}
static void data_ts(nsecs_t ts, int32_t msg, const camera_memory_t* m, unsigned i, void*) {
    if (!(msg & CAMERA_MSG_VIDEO_FRAME) || !m) return;
    std::lock_guard<std::mutex> l(gQ); gFr.push_back({m, i, ts}); gQc.notify_all();
}
static std::string setp(std::string p, const char* k, const char* v) {
    std::string key = std::string(k) + "="; size_t s = p.rfind(key, 0) == 0 ? 0 : p.find(";" + key);
    if (s != std::string::npos) { if (p[s] == ';') s++; size_t e = p.find(';', s); p.erase(s, e == std::string::npos ? e : e - s + 1); }
    if (!p.empty() && p.back() != ';') p += ';';
    return p + key + v;
}
static void par(uint8_t* d, const uint8_t* s, size_t n, int t) {
    std::vector<std::thread> v; size_t c = (n / t + 4095) & ~size_t(4095);
    for (int k = 1; k < t; k++) { size_t o = k * c; if (o < n) v.emplace_back([=] { memcpy(d + o, s + o, std::min(c, n - o)); }); }
    memcpy(d, s, std::min(c, n)); for (auto& x : v) x.join();
}
int main(int argc, char** argv) {
    if (argc < 5) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0); alarm(atoi(argv[4]) + 25);
    int W = 0, H = 0; sscanf(argv[2], "%dx%d", &W, &H); bool meta = atoi(argv[3]); int secs = atoi(argv[4]);
    if (void* b = dlopen("libbinder_ndk.so", RTLD_NOW)) { auto f = (void (*)())dlsym(b, "ABinderProcess_startThreadPool"); if (f) f(); }
    void* gl = dlopen("/vendor/lib/hw/gralloc.msm8974.so", RTLD_NOW); if (!gl) { printf("gralloc: %s\n", dlerror()); return 1; }
    gGr = (gralloc_module_t*)dlsym(gl, HAL_MODULE_INFO_SYM_AS_STR); hw_device_t* ad = nullptr;
    if (gGr->common.methods->open(&gGr->common, GRALLOC_HARDWARE_GPU0, &ad)) { printf("gralloc open\n"); return 1; }
    gAlloc = (alloc_device_t*)ad;
    void* ml = dlopen(argv[1], RTLD_NOW); if (!ml) { printf("%s\n", dlerror()); return 1; }
    auto* mod = (camera_module_t*)dlsym(ml, HAL_MODULE_INFO_SYM_AS_STR);
    printf("cameras: %d\n", mod->get_number_of_cameras()); camera_info ci{}; mod->get_camera_info(0, &ci);
    hw_device_t* dev = nullptr; int rc = mod->common.methods->open(&mod->common, "0", &dev);
    if (rc || !dev) { printf("open: %d\n", rc); return 1; }
    auto* cam = (camera_device_t*)dev; auto* o = cam->ops;
    o->set_callbacks(cam, notify, data, data_ts, request_memory, nullptr);
    char* cp = o->get_parameters(cam); std::string p = cp ? cp : ""; if (cp && o->put_parameters) o->put_parameters(cam, cp);
    p = setp(p, "preview-size", "1280x720"); p = setp(p, "video-size", argv[2]); p = setp(p, "recording-hint", "true");
    p = setp(p, "preview-fps-range", "30000,30000"); p = setp(p, "focus-mode", "continuous-video");
    rc = o->set_parameters(cam, p.c_str()); printf("set_parameters: %d\n", rc);
    if (rc) { p = setp(p, "preview-fps-range", "1000,30000"); printf("retry 1000,30000: %d\n", o->set_parameters(cam, p.c_str())); }
    static Win w{}; w.ops.dequeue_buffer = dq; w.ops.enqueue_buffer = enq; w.ops.cancel_buffer = can; w.ops.set_buffer_count = cnt; w.ops.set_buffers_geometry = geo; w.ops.set_crop = crop; w.ops.set_usage = usage; w.ops.set_swap_interval = swp; w.ops.get_min_undequeued_buffer_count = mun; w.ops.lock_buffer = lck; w.ops.set_timestamp = tst;
    o->set_preview_window(cam, &w.ops); printf("start_preview: %d\n", o->start_preview(cam)); sleep(1);
    printf("store_meta_data(%d): %d\n", meta, o->store_meta_data_in_buffers(cam, meta));
    o->enable_msg_type(cam, CAMERA_MSG_VIDEO_FRAME | CAMERA_MSG_ERROR);
    buffer_handle_t eh = nullptr; int es = 0; void* ep = nullptr;
    rc = gAlloc->alloc(gAlloc, W, H, HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, GRALLOC_USAGE_HW_VIDEO_ENCODER | GRALLOC_USAGE_HW_CAMERA_WRITE | GRALLOC_USAGE_SW_WRITE_OFTEN, &eh, &es);
    if (!rc) { gGr->lock(gGr, eh, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, W, H, &ep); printf("encoder buffer: stride %d ints", es); for (int i = 0; i < eh->numInts && i < 12; i++) printf(" %d", eh->data[eh->numFds + i]); printf(" ptr %p\n", ep);
        android_ycbcr y{}; if (gGr->lock_ycbcr && !gGr->lock_ycbcr(gGr, eh, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, W, H, &y)) printf("encoder layout: ystride %zu cstride %zu step %zu cb-y %td cr-y %td\n", y.ystride, y.cstride, y.chroma_step, (char*)y.cb - (char*)y.y, (char*)y.cr - (char*)y.y); }
    else printf("encoder alloc: %d\n", rc);
    gPrev = 0; double t0 = now(); printf("start_recording: %d\n", o->start_recording(cam));
    int n = 0; nsecs_t first = 0, last = 0, maxgap = 0; std::map<int, std::pair<uint8_t*, size_t>> maps; double ct[4] = {}; int cn[4] = {}; double tr = 0;
    while (now() - t0 < secs) {
        Fr f; { std::unique_lock<std::mutex> l(gQ); if (!gQc.wait_for(l, std::chrono::seconds(2), [] { return !gFr.empty(); })) { printf("no frame for 2 s\n"); break; } f = gFr.front(); gFr.pop_front(); }
        Mem* x = (Mem*)f.m->handle; uint8_t* base = (uint8_t*)f.m->data + f.i * x->buf; const uint8_t* src = base; size_t len = x->buf;
        if (meta) { int type = *(int*)base; auto* h = *(native_handle_t**)(base + 4);
            if (n < 3) { printf("meta: size %zu type %d handle %p", x->buf, type, h); if (h) { printf(" fds %d ints %d:", h->numFds, h->numInts); for (int i = 0; i < h->numFds + h->numInts && i < 14; i++) printf(" %d", h->data[i]); } printf("\n"); }
            src = nullptr; if (h && h->numFds >= 1) { int fd = h->data[0]; auto it = maps.find(fd); if (it == maps.end()) { off_t sz = lseek(fd, 0, SEEK_END); if (sz <= 0) sz = h->data[h->numFds + 1]; void* q = mmap(nullptr, sz, PROT_READ, MAP_SHARED, fd, 0); printf("mmap fd %d size %ld: %s\n", fd, (long)sz, q == MAP_FAILED ? "FAILED" : "ok"); it = maps.insert({fd, {q == MAP_FAILED ? nullptr : (uint8_t*)q, (size_t)sz}}).first; } src = it->second.first; len = it->second.second; }
        } else if (n < 2) printf("frame: buf size %zu index %u\n", x->buf, f.i);
        if (src && ep && n > 10) { int k = n % 4; if (k) { double a = now(); par((uint8_t*)ep, src, std::min(len, size_t(W) * H * 3 / 2), k); ct[k] += now() - a; cn[k]++; } }
        if (src && n == 60 && argc > 5) { FILE* fo = fopen(argv[5], "wb"); if (fo) { fwrite(src, 1, len, fo); fclose(fo); printf("dumped %zu bytes\n", len); } }
        if (first && f.ts - last > maxgap && n != 61 && n > 5) maxgap = f.ts - last;
        if (!first) first = f.ts; last = f.ts; n++; double a = now(); o->release_recording_frame(cam, base); tr += now() - a;
    }
    double el = now() - t0; printf("RESULT %s meta %d: %d frames, %.2f fps by timestamp, max gap %.1f ms, preview %.1f fps, release %.2f ms\n", argv[2], meta, n, n > 1 ? (n - 1) * 1e9 / (last - first) : 0, maxgap / 1e6, gPrev / el, n ? tr * 1e3 / n : 0);
    for (int k = 1; k < 4; k++) if (cn[k]) printf("RESULT copy %d thread: %.1f ms\n", k, ct[k] * 1e3 / cn[k]);
    o->disable_msg_type(cam, CAMERA_MSG_VIDEO_FRAME); o->stop_recording(cam); o->stop_preview(cam); o->set_preview_window(cam, nullptr); o->release(cam); dev->close(dev); printf("closed\n"); _exit(0);
}
