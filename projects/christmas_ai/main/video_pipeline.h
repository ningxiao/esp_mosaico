#pragma once

// Private to video.c. All LVGL calls and buffer ownership changes stay on
// the adapter task. One ticket reserves the *other* existing RGB565 buffer.
#ifdef ESP_PLATFORM
#ifdef MS_THEATRE_DIAGNOSTICS
#include "esp_timer.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#endif

typedef struct {
    theater state;
    int frame, buffer;
    const uint16_t *lantern;
} frame_ticket;

#ifdef MS_THEATRE_DIAGNOSTICS
typedef struct {
    uint32_t begin, end;
} river_time;
#endif

typedef struct {
    river_bounds bounds;
    esp_err_t status;
#ifdef MS_THEATRE_DIAGNOSTICS
    river_time time;
#endif
} frame_work;

static struct {
    bool partial, render, dirty, queued, have_front, schedule, enabled, hit;
    bool panel_sync;
    lv_area_t damage;
    frame_ticket front, job;
    river_bounds shown, prepared;
#ifdef MS_THEATRE_DIAGNOSTICS
    river_time flush;
    video_metrics metrics;
#endif
#ifdef ESP_PLATFORM
    QueueHandle_t requests, results;
#else
    frame_work simulated;
#endif
} pipeline;

// A small sky transfer after a water frame can finish a panel cycle early.
// Spend part of that slack before the sky frame, leaving at least 19 ms
// until the next absolute sample. No change to water or lantern deadlines.
unsigned video_next_offset_ms(void)
{
    if (!pipeline.panel_sync || !pipeline.partial || !pipeline.enabled ||
        !pipeline.have_front || pipeline.front.state.scene != JIANGNAN) return 0;
    int phase = pipeline.front.frame % RIVER_LANTERN_STEP;
    return phase == 1 || phase == 3 ? 14 : 0;
}

#ifdef MS_THEATRE_DIAGNOSTICS
static uint32_t pipeline_us(void)
{
#ifdef ESP_PLATFORM
    return (uint32_t)esp_timer_get_time();
#else
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (uint32_t)((uint64_t)time.tv_sec * 1000000 + time.tv_nsec / 1000);
#endif
}
#endif

// Called only on the display task. The back-buffer fence protects the
// read-only front until the worker returns, even on a discarded prediction.
static const uint16_t *matching_lantern(const frame_ticket *next)
{
    const frame_ticket *old = &pipeline.front;
    if (!pipeline.partial || !pipeline.have_front || old->state.scene != JIANGNAN ||
        next->state.scene != JIANGNAN || old->state.lights != next->state.lights ||
        old->state.pattern != next->state.pattern ||
        old->frame / RIVER_LANTERN_STEP != next->frame / RIVER_LANTERN_STEP) return NULL;
    return (const uint16_t *)player.pixels[old->buffer];
}

static frame_work render_ticket(const frame_ticket *t)
{
    frame_work work = {0};
#ifdef MS_THEATRE_DIAGNOSTICS
    work.time.begin = pipeline_us();
#endif
    work.status = draw_frame(&t->state, t->frame, t->buffer, true, &work.bounds, t->lantern);
#ifdef MS_THEATRE_DIAGNOSTICS
    work.time.end = pipeline_us();
#endif
    return work;
}

#ifdef ESP_PLATFORM
static void frame_worker(void *unused)
{
    (void)unused;
    frame_ticket ticket;
    for (;;) {
        if (xQueueReceive(pipeline.requests, &ticket, portMAX_DELAY) == pdTRUE) {
            frame_work work = render_ticket(&ticket);
            xQueueSend(pipeline.results, &work, portMAX_DELAY);
        }
    }
}
#endif

#ifdef MS_THEATRE_DIAGNOSTICS
// Both spans are short compared to a 32-bit timer wrap. This is overlap
// with the synchronous flush callback (including TE wait), not DMA-only time.
static uint32_t overlap_us(river_time work, river_time flush)
{
    int32_t begin = (int32_t)(work.begin - flush.begin);
    int32_t end = (int32_t)(work.end - flush.begin);
    int32_t limit = (int32_t)(flush.end - flush.begin);
    if (begin < 0) begin = 0;
    if (end > limit) end = limit;
    return end > begin ? (uint32_t)(end - begin) : 0;
}
#endif

// Every consumer, including gesture previews and JPEG, passes this fence
// before it can reuse the back buffer. Late results are never presented.
static esp_err_t acquire_back(const frame_ticket *want)
{
#ifdef MS_THEATRE_DIAGNOSTICS
    pipeline.metrics = (video_metrics){.partial = pipeline.partial, .worker = pipeline.enabled};
#endif
    pipeline.hit = false;
    pipeline.schedule = false;
    if (!pipeline.queued) return ESP_OK;
    frame_work work;
#ifdef ESP_PLATFORM
    if (xQueueReceive(pipeline.results, &work, pdMS_TO_TICKS(80)) != pdTRUE)
        return ESP_ERR_TIMEOUT;  // keep the front; next call still owes this fence
#else
    work = pipeline.simulated;
#endif
    pipeline.queued = false;
    const frame_ticket *job = &pipeline.job;
    pipeline.hit = work.status == ESP_OK && want->buffer == job->buffer &&
                   want->frame == job->frame && want->state.scene == job->state.scene &&
                   want->state.lights == job->state.lights &&
                   want->state.pattern == job->state.pattern &&
                   (job->state.scene != CABIN || want->state.fire == job->state.fire);
    if (pipeline.hit) pipeline.prepared = work.bounds;
#ifdef MS_THEATRE_DIAGNOSTICS
    pipeline.metrics.overlap_us = overlap_us(work.time, pipeline.flush);
    pipeline.metrics.hit = pipeline.hit;
    pipeline.metrics.discarded = !pipeline.hit;
#endif
    return ESP_OK;
}

#ifdef MS_THEATRE_DIAGNOSTICS
video_metrics video_last_metrics(void)
{
    return pipeline.metrics;
}
#endif

static void request_next(uint32_t pixels)
{
    if (!pipeline.enabled || !pipeline.schedule || pipeline.queued) return;
    pipeline.schedule = false;
    frame_ticket t = pipeline.front;
    // Full transfers can span two 30 Hz flight ticks. The 18 Hz cabin
    // uses the next JPEG. A missed prediction is redrawn synchronously.
    int step = t.state.scene == JIANGNAN && pixels >= PANEL_SIDE * PANEL_SIDE * 3 / 4 ? 2 : 1;
    t.frame = (t.frame + step) % scene_frames(t.state.scene);
    t.buffer = 1 - player.current;
    t.lantern = matching_lantern(&t);
    pipeline.job = t;
#ifdef MS_THEATRE_DIAGNOSTICS
    pipeline.flush.begin = pipeline.flush.end = pipeline_us();
#endif
#ifdef ESP_PLATFORM
    // The adapter reserves its task-notification slot for DMA completion.
    pipeline.queued = xQueueSend(pipeline.requests, &t, 0) == pdTRUE;
#else
    // Deterministic queue completion for the host interleaving tests.
    pipeline.simulated = render_ticket(&t);
    pipeline.queued = true;
#endif
}

static void extend_area(lv_area_t *r, lv_area_t other)
{
    if (r->x1 > other.x1) r->x1 = other.x1;
    if (r->y1 > other.y1) r->y1 = other.y1;
    if (r->x2 < other.x2) r->x2 = other.x2;
    if (r->y2 < other.y2) r->y2 = other.y2;
}

// TE sync waits once per rectangle. Make invalidations nested so LVGL
// coalesces status, controls and video into one packed, aligned rectangle.
static void pipeline_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_INVALIDATE_AREA) {
        if (pipeline.render) return; // LVGL also probes max rows during rendering
        lv_area_t *r = lv_event_get_param(e);
        r->x1 &= ~3;
        r->x2 |= 3;
        // Keep the same row phase as a full refresh. Expand before LVGL
        // draws so the extra rows are populated and match the panel window.
        r->y1 &= ~1;
        r->y2 |= 1;
        if (pipeline.dirty) extend_area(r, pipeline.damage);
        pipeline.damage = *r;
        pipeline.dirty = true;
    } else if (code == LV_EVENT_RENDER_START) {
        pipeline.render = true;
        pipeline.dirty = false;
    } else if (code == LV_EVENT_FLUSH_START) {
        request_next(lv_area_get_size(lv_event_get_param(e)));
#ifdef MS_THEATRE_DIAGNOSTICS
    } else if (code == LV_EVENT_FLUSH_FINISH && pipeline.queued &&
               pipeline.flush.begin == pipeline.flush.end) {
        pipeline.flush.end = pipeline_us();
#endif
    } else if (code == LV_EVENT_REFR_READY) {
        pipeline.render = false;
    }
}

static void open_pipeline(lv_display_t *display)
{
    lv_draw_buf_t *b = lv_display_get_buf_active(display);
    if (!b || b->data_size < PANEL_SIDE * PANEL_SIDE * 2 ||
        lv_display_get_horizontal_resolution(display) != PANEL_SIDE ||
        lv_display_get_vertical_resolution(display) != PANEL_SIDE ||
        lv_display_get_color_format(display) != LV_COLOR_FORMAT_RGB565 ||
        lv_display_get_render_mode(display) != LV_DISPLAY_RENDER_MODE_FULL ||
        player.picture[0].header.w != PANEL_SIDE) return;
#ifdef ESP_PLATFORM
#if !CONFIG_BSP_CO5300_ENABLE_TE
    return;
#endif
    pipeline.panel_sync = true;
    pipeline.requests = xQueueCreate(1, sizeof(frame_ticket));
    pipeline.results = xQueueCreate(1, sizeof(frame_work));
    if (pipeline.requests && pipeline.results &&
        xTaskCreate(frame_worker, "frame_draw", 6144, NULL, 3, NULL) == pdPASS) {
        pipeline.enabled = true;
    } else {
        if (pipeline.requests) vQueueDelete(pipeline.requests);
        if (pipeline.results) vQueueDelete(pipeline.results);
        ESP_LOGW("christmas", "Frame prefetch unavailable, drawing synchronously");
    }
#endif
    // Keep the BSP's full-capacity allocation, area rounder, flush callback,
    // TE synchronization and final DMA wait. Change only LVGL's damage policy.
    lv_display_add_event_cb(display, pipeline_event, LV_EVENT_ALL, NULL);
    lv_display_set_render_mode(display, LV_DISPLAY_RENDER_MODE_PARTIAL);
    pipeline.partial = true;
    lv_obj_invalidate(lv_display_get_screen_active(display));
}
