#pragma once

// Opt-in LVGL thread measurements. Flush time covers synchronous callbacks
// only. Driver waits outside those callbacks remain part of LVGL time.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

typedef struct {
    uint64_t sum;
    unsigned peak;
} playback_stage;

typedef struct {
    uint32_t gap, prep, lvgl, flush, pixels, prev_pixels;
    bool hit;
} playback_slowest;

typedef struct {
    uint32_t start, last, gaps[64];
    playback_stage prep, lvgl, flush;
    playback_slowest slow;
    unsigned count, submits, subframes, hits, drops;
    uint32_t pixels, overlap, last_pixels;
    bool started;
} playback_window;

typedef struct {
    uint32_t prep, start, flush_at, flush;
    int scene;
    uint32_t pixels, submits;
    video_metrics video;
    bool pending, active, flushing, submitted;
} playback_frame;

static struct {
    lv_obj_t *label;
    playback_window window;
    playback_frame frame;
    char text[160];
    char line[320];
    char slow_line[192];
} meter;

static uint32_t playback_us(void)
{
#ifdef ESP_PLATFORM
    return (uint32_t)esp_timer_get_time();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000);
#endif
}

static void meter_restart(void)
{
    if (!meter.label) return;
    meter.window = (playback_window){0};
    meter.frame = (playback_frame){0};
    meter.line[0] = 0;
    meter.slow_line[0] = 0;
    lv_label_set_text_static(meter.label, "正在测量播放帧率…");
}

static void meter_prepared(uint32_t elapsed, int scene)
{
    // Multiple preparations can precede one refresh. Only the last image is shown.
    meter.frame = (playback_frame){.prep = elapsed, .scene = scene, .pending = true,
                                   .video = video_last_metrics()};
}

static void meter_sample(playback_stage *stage, uint32_t elapsed)
{
    stage->sum += elapsed;
    if (elapsed > stage->peak) stage->peak = elapsed;
}

static int gap_order(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

// Count at most one new movie frame per completed refresh. Repainting the
// clock, labels and controls cannot inflate the value. Unsigned tick wrap is OK.
static void meter_complete(uint32_t now, uint32_t refresh_us)
{
#ifdef MS_RIVER_PROBE
    probe_complete(now);
#endif
    playback_window *w = &meter.window;
    const playback_frame *frame = &meter.frame;
    uint32_t previous = w->last_pixels;
    w->last_pixels = frame->pixels;
    if (!w->started) {
        w->started = true;
        w->start = w->last = now;
        return;
    }
    if (now == w->last) return;
    meter_sample(&w->prep, frame->prep);
    meter_sample(&w->lvgl, refresh_us - frame->flush);
    meter_sample(&w->flush, frame->flush);
    w->pixels += frame->pixels;
    w->submits += frame->submits;
    w->subframes += frame->pixels < 480u * 480;
    w->hits += frame->video.hit;
    w->drops += frame->video.discarded;
    w->overlap += frame->video.overlap_us;
    uint32_t gap = now - w->last;
    w->gaps[w->count++] = gap;
    // Keep the first longest interval and its actual frame, before sorting.
    if (gap > w->slow.gap) {
        w->slow = (playback_slowest){
            .gap=gap, .prep=frame->prep, .lvgl=refresh_us - frame->flush, .flush=frame->flush,
            .pixels=frame->pixels, .prev_pixels=previous, .hit=frame->video.hit
        };
    }
    w->last = now;
    uint32_t duration = now - w->start;
    if (duration < 2000 && w->count < 64) return;
    qsort(w->gaps, w->count, sizeof(w->gaps[0]), gap_order);
    unsigned fps10 = (10000u * w->count + duration/2) / duration;
    unsigned p95 = w->gaps[(w->count * 95 - 1)/100], worst = w->gaps[w->count-1];
    unsigned peak10 = w->prep.peak / 100;
    unsigned ram = 0, psram = 0;
    char memory[56];
#ifdef ESP_PLATFORM
    ram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024;
    psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) / 1024;
    snprintf(memory, sizeof memory, "RAM %uK   PSRAM %uK", ram, psram);
#else
    snprintf(memory, sizeof memory, "LVGL 模拟");
#endif
    snprintf(meter.text, sizeof meter.text,
             "FPS %u.%u    P95 %u ms    最长 %u ms\n准备峰值 %u.%u ms    %s",
             fps10/10, fps10%10, p95, worst, peak10/10, peak10%10, memory);
    lv_label_set_text_static(meter.label, meter.text);
    // Preserve the existing summary format. Each stage pair is mean/peak.
    snprintf(meter.line, sizeof meter.line,
             "scene=%d n=%u fps=%u.%u p95_ms=%u max_ms=%u "
             "prep_us=%u/%u lvgl_us=%u/%u flush_us=%u/%u ram_kb=%u psram_kb=%u",
             frame->scene, w->count, fps10/10, fps10%10, p95, worst,
             (unsigned)(w->prep.sum / w->count), w->prep.peak,
             (unsigned)(w->lvgl.sum / w->count), w->lvgl.peak,
             (unsigned)(w->flush.sum / w->count), w->flush.peak, ram, psram);
    if (w->submits) {
        size_t len = strlen(meter.line);
        snprintf(meter.line + len, sizeof meter.line - len,
                 " area_pct=%u sub=%u calls=%u hits=%u drops=%u overlap_us=%u path=%u/%u",
                 (unsigned)(w->pixels * 100 / (480u * 480 * w->count)), w->subframes, w->submits,
                 w->hits, w->drops, (unsigned)(w->overlap / w->count),
                 (unsigned)frame->video.partial, (unsigned)frame->video.worker);
    }
    // Iris splits records at 240 bytes. Keep this once-per-window detail on
    // its own tagged line so filtering by theatre_perf retains all fields.
    const playback_slowest *slow = &w->slow;
    snprintf(meter.slow_line, sizeof meter.slow_line,
             "slow scene=%d n=%u max_ms=%u prep_us=%u lvgl_us=%u flush_us=%u "
             "area_pct=%u prev_pct=%u hit=%u",
             frame->scene, w->count, (unsigned)slow->gap, (unsigned)slow->prep,
             (unsigned)slow->lvgl, (unsigned)slow->flush,
             (unsigned)(slow->pixels * 100 / (480u * 480)),
             (unsigned)(slow->prev_pixels * 100 / (480u * 480)), (unsigned)slow->hit);
#ifdef ESP_PLATFORM
    ESP_LOGI("theatre_perf", "%s", meter.line);
    ESP_LOGI("theatre_perf", "%s", meter.slow_line);
#endif
    *w = (playback_window){.started=true, .start=now, .last=now, .last_pixels=frame->pixels};
}

static void meter_event(lv_event_code_t code, uint32_t us, uint32_t ms)
{
    playback_frame *f = &meter.frame;
    if (!f->pending) return;
    if (code == LV_EVENT_REFR_START) {
        f->active = true;
        f->start = us;
    } else if (f->active && code == LV_EVENT_FLUSH_START) {
        f->flushing = true;
        f->flush_at = us;
    } else if (f->flushing && code == LV_EVENT_FLUSH_FINISH) {
        f->flush += us - f->flush_at;
        f->submitted = true;
        f->flushing = false;
    } else if (f->active && code == LV_EVENT_REFR_READY) {
        f->pending = false;
        uint32_t elapsed = us - f->start;
        if (f->submitted && !f->flushing && elapsed >= f->flush)
            meter_complete(ms, elapsed);
    }
}

static void meter_refresh(lv_event_t *event)
{
    if (meter.frame.pending && lv_event_get_code(event) == LV_EVENT_FLUSH_START) {
#ifdef MS_RIVER_PROBE
        probe_flush(event);
#endif
        meter.frame.pixels += lv_area_get_size(lv_event_get_param(event));
        ++meter.frame.submits;
    }
    if (meter.frame.pending)
        meter_event(lv_event_get_code(event), playback_us(), lv_tick_get());
}

static void meter_enable(void)
{
    meter_restart();
    lv_display_t *display = lv_obj_get_display(meter.label);
    lv_display_add_event_cb(display, meter_refresh, LV_EVENT_REFR_START, NULL);
    lv_display_add_event_cb(display, meter_refresh, LV_EVENT_FLUSH_START, NULL);
    lv_display_add_event_cb(display, meter_refresh, LV_EVENT_FLUSH_FINISH, NULL);
    lv_display_add_event_cb(display, meter_refresh, LV_EVENT_REFR_READY, NULL);
}

static void meter_disable(void)
{
    lv_display_remove_event_cb_with_user_data(lv_obj_get_display(meter.label), meter_refresh, NULL);
    lv_obj_delete(meter.label);
    memset(&meter, 0, sizeof meter);
}
