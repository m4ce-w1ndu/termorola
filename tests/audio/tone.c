// Play a sine tone through AAudio (the full app path: AAudio -> audioserver -> AudioFlinger ->
// audio HAL -> speaker). Usage: tone [seconds] [hz]. NDK-built (tests/audio/build.sh).
#include <aaudio/AAudio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv) {
    double secs = argc > 1 ? atof(argv[1]) : 3.0, hz = argc > 2 ? atof(argv[2]) : 440.0;
    AAudioStreamBuilder* b;
    AAudioStream* s;
    AAudio_createStreamBuilder(&b);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setSampleRate(b, 48000);
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    if (r) { printf("openStream: %s\n", AAudio_convertResultToText(r)); return 1; }
    int rate = AAudioStream_getSampleRate(s);
    printf("stream: %d Hz, %d ch, burst %d, perf mode %d\n", rate, AAudioStream_getChannelCount(s),
           AAudioStream_getFramesPerBurst(s), AAudioStream_getPerformanceMode(s));
    AAudioStream_requestStart(s);
    int16_t buf[2 * 480];
    long total = (long)(secs * rate), done = 0;
    while (done < total) {
        for (int i = 0; i < 480; i++) {
            int16_t v = (int16_t)(12000 * sin(2 * M_PI * hz * (done + i) / rate));
            buf[2 * i] = buf[2 * i + 1] = v;
        }
        r = AAudioStream_write(s, buf, 480, 1000000000LL);
        if (r < 0) { printf("write: %s\n", AAudio_convertResultToText(r)); break; }
        done += r;
    }
    printf("wrote %ld frames, xruns %d\n", done, AAudioStream_getXRunCount(s));
    AAudioStream_requestStop(s);
    AAudioStream_close(s);
    return 0;
}
