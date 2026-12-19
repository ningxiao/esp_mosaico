#pragma once

// One bounded, hands-free pass in the explicitly selected lab build.
// Record completed refreshes, not timer calls. Never log individual frames.
#ifdef ESP_PLATFORM
#define PROBE_LOG(...) ESP_LOGI("river_probe", __VA_ARGS__)
#else
#define PROBE_LOG(...) do { printf(__VA_ARGS__); putchar('\n'); } while (0)
#endif

enum { PROBE_IDLE, PROBE_CABIN, PROBE_LIT, PROBE_DIM, PROBE_REGIONS, PROBE_DONE };
typedef struct {
    unsigned count, last, peak, over100;
    uint16_t bins[512];
} probe_gaps;

static struct {
    int phase;
    uint32_t start, first, last;
    bool started;
    probe_gaps frame, lake, bridge;
    unsigned transfers, unaligned, samples, mismatches;
    uint16_t *previous;
} probe;

// Inspect the packed rectangle before the BSP byte swap. Limit the
// sampling overhead to the separate region pass, off the main FPS path.
static void probe_flush(lv_event_t *event)
{
    if (probe.phase != PROBE_REGIONS || !probe.started) return;
    const lv_area_t *r = lv_event_get_param(event);
    ++probe.transfers;
    if ((r->y1 & 1) || !(r->y2 & 1)) ++probe.unaligned;
    const uint16_t *front = video_probe_front();
    const lv_draw_buf_t *buf = lv_display_get_buf_active(lv_event_get_target(event));
    if (!front || !buf || !buf->data) return;
    for (int y = 218; y <= r->y2 && y < 465; y += 7) {
        if (y < r->y1) continue;
        const uint16_t *row = (const uint16_t *)(buf->data + (y-r->y1)*buf->header.stride);
        for (int x = 120; x <= r->x2 && x < 405; x += 23) {
            if (x < r->x1) continue;
            ++probe.samples;
            probe.mismatches += row[x-r->x1] != front[y*480+x];
        }
    }
}

static void probe_sample(probe_gaps *s, uint32_t now)
{
    if (s->count++) {
        unsigned gap = now - s->last;
        ++s->bins[gap < 511 ? gap : 511];
        if (gap > s->peak) s->peak = gap;
        s->over100 += gap > 100;
    }
    s->last = now;
}

static void probe_report(const char *name, const probe_gaps *s)
{
    unsigned rank = s->count ? ((s->count-1)*95+99)/100 : 0;
    unsigned p95 = 0;
    while (p95 < 511 && rank > s->bins[p95]) rank -= s->bins[p95++];
    PROBE_LOG("phase=%d region=%s n=%u elapsed_ms=%u p95_ms=%u max_ms=%u over100=%u",
              probe.phase, name, s->count, (unsigned)(probe.last-probe.first),
              p95, s->peak, s->over100);
}

// Use the same half-open regions as test_pipeline.h. Read only the front
// video buffer, while the worker owns the other buffer. The extra copies
// are confined to a separate pass after the normal playback measurements.
static void probe_region(probe_gaps *s, uint32_t now, const uint16_t *front,
                         uint16_t *prev, int x0, int y0, int x1, int y1)
{
    size_t bytes = (x1-x0)*sizeof(*prev);
    bool changed = false;
    for (int y = y0; y < y1; ++y, prev += x1-x0) {
        const uint16_t *line = front + y*480 + x0;
        if (probe.started && !memcmp(prev, line, bytes)) continue;
        memcpy(prev, line, bytes);
        changed = true;
    }
    if (changed && probe.started) probe_sample(s, now);
}

enum { LAKE_PIXELS = (405-120)*(465-320), BRIDGE_PIXELS = (360-195)*(300-218) };

static void probe_complete(uint32_t now)
{
    if (probe.phase <= PROBE_IDLE || probe.phase >= PROBE_DONE || now-probe.start < 2000) return;
    if (!probe.started) probe.first = now;
    probe.last = now;
    probe_sample(&probe.frame, now);
    if (probe.phase == PROBE_REGIONS && probe.previous) {
        const uint16_t *front = video_probe_front();
        if (front) {
            probe_region(&probe.lake, now, front, probe.previous, 120,320,405,465);
            probe_region(&probe.bridge, now, front, probe.previous+LAKE_PIXELS, 195,218,360,300);
        }
    }
    probe.started = true;
}

static void probe_next(lv_timer_t *timer)
{
    int phase = probe.phase;
    if (phase != PROBE_IDLE) {
        bool valid = meter.label && ui.panel_type == CLOSED &&
                     ui.room.scene == (phase == PROBE_CABIN ? CABIN : JIANGNAN) &&
                     !!ui.room.lights == (phase != PROBE_DIM) &&
                     lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN);
        PROBE_LOG("end=%d valid=%d", phase, valid);
        probe_report("frame", &probe.frame);
        if (phase == PROBE_REGIONS) {
            probe_report("lake", &probe.lake);
            probe_report("bridge", &probe.bridge);
            PROBE_LOG("transfers=%u unaligned=%u samples=%u mismatches=%u",
                      probe.transfers, probe.unaligned, probe.samples, probe.mismatches);
            free(probe.previous);
            probe.previous = NULL;
        }
        if (meter.label) meter_disable();
        if (!valid) phase = PROBE_REGIONS;
    }
    if (phase == PROBE_REGIONS || ui.busy || ui.panel_type != CLOSED || meter.label) {
        probe.phase = PROBE_DONE;
        lv_timer_delete(timer);
        return;
    }
    memset(&probe, 0, sizeof probe);
    probe.phase = phase + 1;
    bool cabin = probe.phase == PROBE_CABIN;
    if (probe.phase == PROBE_REGIONS) {
        probe.previous = heap_caps_malloc((LAKE_PIXELS + BRIDGE_PIXELS)*sizeof(uint16_t),
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    apply(cabin ? "home" : "jiangnan", 0);
    apply("lights", probe.phase != PROBE_DIM);
    show_controls(false);
    meter.label = lv_label_create(ui.screen);
    lv_obj_add_flag(meter.label, LV_OBJ_FLAG_HIDDEN);
    meter_enable();
    probe.start = lv_tick_get();
    lv_timer_set_period(timer, cabin || probe.phase == PROBE_REGIONS ? 27000 : 83000);
    PROBE_LOG("begin=%d scene=%d lit=%d", probe.phase, ui.room.scene, ui.room.lights);
}
