/* CPU time for in-memory passes. The default mode uses the host JPEG path. */
#define _POSIX_C_SOURCE 200809L
#include "jiangnan.h"
#include "theater.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef BENCH_FLIGHT
#include "ports.h"
#endif

enum { SIDE = 320, FRAMES = 547, LOOP = RIVER_FRAMES, WARMUP = 2, RUNS = 10 };
static uint16_t pixels[SIDE * SIDE];

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "bench: %s failed\n", #c); exit(1); } } while (0)

static size_t read_file(const char *dir, const char *name, void *buf, size_t capacity)
{
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/%s", dir, name);
    CHECK(n > 0 && (size_t)n < sizeof path);
    FILE *file = fopen(path, "rb");
    if (!file) { perror(path); exit(1); }
    size_t bytes = fread(buf, 1, capacity, file);
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    return bytes;
}

static double cpu_ms(void)
{
    struct timespec t;
    CHECK(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) == 0);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

#ifdef BENCH_FLIGHT
void jiangnan_static_scene(uint16_t *, int, const uint16_t *, int, bool, const uint16_t *);

static uint16_t background[SIDE * SIDE], motif[LOOP][16];
static struct {
    double cycle_ms[RUNS], frame_ms[RUNS * LOOP];
    uint32_t fingerprint[LOOP];
} flight[2];

static void measure(int enabled, int round)
{
    void (*render)(uint16_t *, int, const uint16_t *, int, bool, const uint16_t *) =
        enabled ? jiangnan_render : jiangnan_static_scene;
    double start = cpu_ms(), previous = start;
    for (int i = 0; i < LOOP; ++i) {
        render(pixels, SIDE, background, i, true, motif[i]);
        __asm__ volatile("" : : "m"(pixels));
        if (round == -WARMUP) {
            /* Confirm the two builds differ, outside the recorded runs. */
            uint32_t value = 0;
            for (int p = 0; p < SIDE * SIDE; ++p) value = value * 31u + pixels[p];
            flight[enabled].fingerprint[i] = value;
        } else if (round >= 0) {
            double now = cpu_ms();
            flight[enabled].frame_ms[round * LOOP + i] = now - previous;
            previous = now;
        }
    }
    if (round >= 0) flight[enabled].cycle_ms[round] = previous - start;
}
#else
typedef struct {
    uint8_t snow[0x900000];
    uint16_t background[SIDE * SIDE];
    uint32_t offset[FRAMES], length[FRAMES], largest, payload;
    size_t bytes;
    double jpeg[RUNS], river[RUNS];
} input;

static input pair[2];
static tjhandle decoder;

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

static void load(input *s, const char *dir)
{
    s->bytes = read_file(dir, "snow.bin", s->snow, sizeof s->snow);
    CHECK(s->bytes >= 4480 && !memcmp(s->snow, "SNW1", 4) && le32(s->snow + 4) == FRAMES);
    uint32_t end = 4480;
    for (int i = 0; i < FRAMES; ++i) {
        uint32_t pos = s->offset[i] = le32(s->snow + 8*i + 8);
        uint32_t len = s->length[i] = le32(s->snow + 8*i + 12);
        CHECK(pos >= end && !(pos & 15) && pos <= s->bytes &&
              len >= 128 && len <= 128 * 1024 && len <= s->bytes - pos);
        end = pos + len;
        if (len > s->largest) s->largest = len;
        s->payload += len;
    }
    CHECK(read_file(dir, "jiangnan.rgb565", s->background, sizeof s->background) == sizeof s->background);
}

static void measure(int variant, int round)
{
    input *s = &pair[variant];
    const jpeg_decode_cfg_t cfg = {JPEG_DECODE_OUT_FORMAT_RGB565, JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
                                   JPEG_YUV_RGB_CONV_STD_BT601};
    double start = cpu_ms();
    for (int i = 0; i < FRAMES; ++i) {
        uint8_t *src = s->snow + s->offset[i];
        uint32_t n = s->length[i], actual = 0;
        jpeg_decode_picture_info_t info;
        CHECK(jpeg_decoder_get_info(src, n, &info) == ESP_OK && info.width == SIDE && info.height == SIDE);
        CHECK(jpeg_decoder_process(decoder, &cfg, src, n, (uint8_t *)pixels, sizeof pixels, &actual) == ESP_OK);
        CHECK(actual == sizeof pixels);
        __asm__ volatile("" : : "m"(pixels)); // Keep the full RGB565 conversion observable.
    }
    double middle = cpu_ms();
    for (int i = 0; i < LOOP; ++i) {
        uint16_t rows[16];
        theater_matrix(0, i * 6 / RIVER_FPS, rows);
        jiangnan_render(pixels, SIDE, s->background, i, true, rows);
    }
    double end = cpu_ms();
    if (round >= 0) {
        s->jpeg[round] = middle - start;
        s->river[round] = end - middle;
    }
}
#endif

static int compare(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *values)
{
    qsort(values, RUNS, sizeof *values, compare);
    return (values[(RUNS-1)/2] + values[RUNS/2]) / 2;
}

int main(int argc, char **argv)
{
#ifdef BENCH_FLIGHT
    (void)argc;
    (void)argv;
    CHECK(read_file("artifacts/media", "jiangnan.rgb565", background, sizeof background) == sizeof background);
    for (int i = 0; i < LOOP; ++i) theater_matrix(0, i * 6 / RIVER_FPS, motif[i]);
#else
    if (argc != 1 && argc != 3) { fputs("Usage: bench.sh [--flight | before_dir after_dir]\n", stderr); return 2; }
    load(&pair[0], argc == 3 ? argv[1] : "artifacts/quality/before");
    load(&pair[1], argc == 3 ? argv[2] : "artifacts/media");
    decoder = tjInitDecompress();
    CHECK(decoder);
#endif
    for (int i = 0; i < WARMUP + RUNS; ++i) {
        measure(i % 2, i - WARMUP);
        measure(1 - i % 2, i - WARMUP);
    }
    printf("Host CPU, %dx%d RGB565, memory only, AB/BA, %d warmups + %d runs each\n",
           SIDE, SIDE, WARMUP, RUNS);
#ifdef BENCH_FLIGHT
    int changed = 0;
    for (int i = 0; i < LOOP; ++i)
        changed += flight[0].fingerprint[i] != flight[1].fingerprint[i];
    printf("Jiangnan lit, frames=%d bg_bytes=%zu changed_frames=%d\n", LOOP, sizeof background, changed);
    if (!changed) fputs("Warning: no flight differences detected in the rendered loop.\n", stderr);
    double cycle[2];
    for (int i = 0; i < 2; ++i) {
        cycle[i] = median(flight[i].cycle_ms);
        const int count = RUNS * LOOP;
        qsort(flight[i].frame_ms, count, sizeof(double), compare);
        double p95 = flight[i].frame_ms[(95 * count + 99) / 100 - 1];
        printf("flight=%s median_ms=%.3f us/frame=%.3f p95_us=%.3f\n",
               i ? "on" : "off", cycle[i], cycle[i] * 1000 / LOOP, p95 * 1000);
    }
    double delta = cycle[1] - cycle[0];
    printf("on-off median_ms=%+.3f us/frame=%+.3f change=%+.2f%%\n",
           delta, delta * 1000 / LOOP, delta * 100 / cycle[0]);
#else
    tjDestroy(decoder);
    for (int i = 0; i < 2; ++i) {
        input *s = &pair[i];
        double jpeg = median(s->jpeg), river = median(s->river);
        printf("%s SNW1 frames=%d bytes=%zu jpeg_bytes=%u max_jpeg=%u median_ms=%.3f us/frame=%.3f\n",
               i ? "after" : "before", FRAMES, s->bytes, s->payload, s->largest, jpeg, jpeg*1000/FRAMES);
        printf("%s Jiangnan frames=%d bg_bytes=%zu median_ms=%.3f us/frame=%.3f\n",
               i ? "after" : "before", LOOP, sizeof s->background, river, river*1000/LOOP);
    }
#endif
    return 0;
}
