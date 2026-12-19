// Host-only probe. Advance the regular LVGL timers, never force a render.
// In full-buffer mode, a flush snapshots the frame ID and position that
// actually reached the simulated screen, even when timers fire out of order.
#pragma once

static struct {
    int flushes, scene, frame, x;
    bool sliding;
} visible;

static void perf_flush(lv_display_t *d, const lv_area_t *area, uint8_t *data)
{
    if (lv_display_flush_is_last(d)) {
        ++visible.flushes;
        visible.scene = ui.last_scene;
        visible.frame = ui.last_frame;
        visible.x = lv_obj_get_x(player.image);
        visible.sliding = ui.slide.direction != 0;
    }
    flush(d, area, data);
}

typedef struct {
    int n;
    uint32_t samples[1024];
} perf_series;

static perf_series cpu, gaps;

static void perf_add(perf_series *s, uint32_t v)
{
    CHECK(s->n < (int)(sizeof s->samples / sizeof s->samples[0]));
    s->samples[s->n++] = v;
}

static int perf_order(const void *a, const void *b)
{
    uint32_t u = *(const uint32_t *)a, v = *(const uint32_t *)b;
    return (u > v) - (u < v);
}

static void perf_report(void)
{
    CHECK(cpu.n && gaps.n);
    qsort(cpu.samples, cpu.n, sizeof cpu.samples[0], perf_order);
    qsort(gaps.samples, gaps.n, sizeof gaps.samples[0], perf_order);
    printf(" gap_ms(p95/max)=%u/%u active=%d cpu_us(p50/p95/max)=%u/%u/%u\n",
           gaps.samples[(gaps.n * 95 - 1) / 100], gaps.samples[gaps.n - 1], cpu.n,
           cpu.samples[(cpu.n - 1) / 2], cpu.samples[(cpu.n * 95 - 1) / 100], cpu.samples[cpu.n - 1]);
    cpu.n = gaps.n = 0;
}

static uint64_t perf_us(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static bool perf_step(void)
{
    int count = visible.flushes, decodes = jpeg_decodes, buffer = player.current;
    uint64_t start = perf_us();
    advance(1);
    uint64_t elapsed = perf_us() - start;
    bool flushed = count != visible.flushes;
    if (flushed || decodes != jpeg_decodes || buffer != player.current)
        perf_add(&cpu, elapsed);
    return flushed;
}

// Count a full cycle from the first visible sample until the next cycle
// or automatic cut. Ignore redraws of the same video frame (e.g. a label).
static void perf_scene(int scene, const char *name)
{
    int total = scene_frames(scene), seen = 0, progress = 0, last = -1;
    int fps = scene == JIANGNAN ? RIVER_FPS : DEMO_FPS;
    uint32_t first = 0, prev = 0, start = lv_tick_get();
    for (;;) {
        CHECK(lv_tick_elaps(start) < 1000u * total / fps + 1000);
        if (!perf_step() || visible.frame < 0) continue;
        if (visible.scene != scene) {
            if (seen) break;
            continue;
        }
        if (visible.frame == last) continue;
        if (seen) {
            progress += (total + visible.frame - last) % total;
            if (progress >= total) break;
            perf_add(&gaps, lv_tick_elaps(prev));
        } else first = lv_tick_get();
        prev = lv_tick_get();
        last = visible.frame;
        ++seen;
    }
    perf_add(&gaps, lv_tick_elaps(prev));
    uint32_t observed = lv_tick_elaps(first);
    // A deterministic clock is suitable for regression limits. Host CPU time
    // varies by machine, and is intentionally reported without a pass limit.
    CHECK(seen == total && observed);
    for (int i=0; i<gaps.n; ++i)
        CHECK(gaps.samples[i] <= (scene == JIANGNAN ? 40u : 60u));
    printf("%-17s source=%d visible=%d/%d missed=%d observed_ms=%u fps=%.2f", name,
           fps, seen, total, total - seen, observed, seen * 1000.0 / observed);
    perf_report();
}

static void perf_drag(bool commit)
{
    CHECK(ui.room.scene == JIANGNAN && ui.panel_type == CLOSED);
    show_controls(true);
    finger.point = (lv_point_t){360, 240};
    finger.state = LV_INDEV_STATE_PRESSED;
    for (int i = 0; i < 100; ++i) advance(1);
    int before = jpeg_decodes, last_x = 0, moves = 0;
    uint32_t first = 0, prev = 0;
    // A 480 ms drag to halfway, optionally retreat to 48 px before release.
    for (int t = 1; t <= (commit ? 480 : 864); ++t) {
        finger.point.x = 360 - (t <= 480 ? t : 960 - t) / 2;
        if (!perf_step() || visible.x == last_x) continue;
        if (moves) perf_add(&gaps, lv_tick_elaps(prev));
        else first = t;
        prev = lv_tick_get();
        last_x = visible.x;
        ++moves;
    }
    CHECK(moves > 1 && visible.sliding && ui.room.scene == JIANGNAN);
    finger.state = LV_INDEV_STATE_RELEASED;
    uint32_t released = lv_tick_get();
    int settling = 0;
    for (;;) {
        CHECK(lv_tick_elaps(released) < 1000);
        if (!perf_step()) continue;
        if (visible.x != last_x) {
            perf_add(&gaps, lv_tick_elaps(prev));
            prev = lv_tick_get();
            last_x = visible.x;
            ++settling;
        }
        if (!visible.sliding) break;
    }
    CHECK(!visible.x && settling && visible.scene == (commit ? ARRIVAL : JIANGNAN));
    CHECK(first <= 65 && lv_tick_elaps(released) <= 300 && jpeg_decodes == before+1);
    printf("%-17s moves=%d settle_updates=%d first_move_ms=%u release_to_rest_ms=%u jpeg=%d",
           commit ? "drag-commit" : "drag-return", moves, settling, first,
           lv_tick_elaps(released), jpeg_decodes - before);
    perf_report();
}

// Match the hardware measurement protocol separately from the unoccluded
// pixel checks. Include the 2 s diagnostics repaint in the total bus load.
static void perf_meter_load(void)
{
    apply("jiangnan", 0);
    apply("lights", 1);
    show_panel(CLOSED);
    show_controls(true);
    advance(100);
    tap(430,40);
    CHECK(ui.panel_type == SETTINGS);
    tap(240,398);
    CHECK(meter.label && ui.panel_type == CLOSED && ui.room.lights);
    pipeline.enabled = true;
    for (int i = 0; i < 8000; ++i) advance(1);
    CHECK(lv_obj_has_flag(ui.dock,LV_OBJ_FLAG_HIDDEN));
    unsigned screen = 480*480, submissions = 0, large = 0, full = 0, peak = 0;
    uint64_t sum = 0;
    for (int ms = 0; ms < 80000; ++ms) {
        host_flushes = host_pixels = 0;
        advance(1);
        if (!host_flushes) continue;
        CHECK(host_flushes == 1 && host_pixels <= screen);
        ++submissions;
        large += host_pixels * 100 > screen * 72;
        full += host_pixels == screen;
        sum += host_pixels;
        if (host_pixels > peak) peak = host_pixels;
    }
    CHECK(submissions >= 10*RIVER_FRAMES && strstr(meter.line,"scene=5 "));
    printf("jiangnan-meter    cycles=10 submissions=%u mean=%.2f%% peak=%.2f%% over72=%u full=%u\n",
           submissions,100.0*sum/(screen*submissions),100.0*peak/screen,large,full);
    CHECK(!full && large < 50 && sum < (uint64_t)screen*submissions/3);
}

static void measure_performance(void)
{
    static const char *names[] = {"arrival", "light-up", "cabin", "outside", "fireworks", "jiangnan"};
    puts("LVGL standard build");
    puts("1 ms virtual steps, FPS/gaps from distinct frames at flush. Host process CPU per active handler"
         " (flush or frame preparation). No panel I/O, hardware JPEG or audio tasks.");
    lv_display_set_flush_cb(display, perf_flush);
    for (int scene = ARRIVAL; scene <= JIANGNAN; ++scene) {
        // A previous automatic cut can have already entered the desired scene.
        if (ui.room.scene == scene) apply("replay", 0);
        apply("scene", scene);
        perf_scene(scene, names[scene]);
    }
    show_panel(PATTERNS);
    perf_scene(JIANGNAN, "jiangnan-patterns");
    show_panel(CLOSED);
    advance(50);
    perf_drag(false);
    perf_drag(true);
    perf_meter_load();
}
