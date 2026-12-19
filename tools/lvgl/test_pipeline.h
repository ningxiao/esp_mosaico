// Reconstruct the panel from actual LVGL rectangles and compare with
// an independent full render, bypassing tickets and partial updates.
static void check_river_pixels(const theater *state, int frame)
{
    static uint16_t source[320 * 320];
    uint16_t rows[16];
    current_motif(state, frame, rows);
    jiangnan_panel(source, jiangnan_bg, frame, state->lights, rows);
    // Static parts of the bridge and water must stay at their original
    // coordinates even when the rest of a large rectangle is animated.
    const lv_area_t fixed[] = {{198,240,218,284}, {288,316,305,333}, {348,301,369,332}};
    for (unsigned i = 0; i < sizeof fixed / sizeof *fixed; ++i)
        for (int y = fixed[i].y1; y <= fixed[i].y2; ++y)
            for (int x = fixed[i].x1; x <= fixed[i].x2; ++x)
                CHECK(canvas[y][x] == jiangnan_bg[((2*y+1)/3)*320+(2*x+1)/3]);
    for (int y = 0; y < 480; ++y) {
        for (int x = 0; x < 480; ++x) {
            if (canvas[y][x] == source[((2*y+1)/3)*320+(2*x+1)/3]) continue;
            fprintf(stderr, "River mismatch lights=%d frame=%d x=%d y=%d\n", state->lights,frame,x,y);
            CHECK(false);
        }
    }
}

// Use a fresh JPEG decoder, raw indexed data and direct coordinate sampling.
// This reference never uses the worker buffers or previous screen contents.
static void check_cabin_pixels(const theater *state, int frame)
{
    static uint8_t jpeg[MAX_JPEG];
    static uint16_t src[320*320], expected[480][480];
    frame_ref ref = player.index.refs[scene_frames(ARRIVAL)+scene_frames(LIGHT_UP)+frame];
    CHECK(ref.size <= sizeof jpeg && esp_partition_read(player.flash,ref.offset,jpeg,ref.size)==ESP_OK);
    tjhandle decoder = tjInitDecompress();
    const jpeg_decode_cfg_t cfg = {.output_format=JPEG_DECODE_OUT_FORMAT_RGB565,
                                   .rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
                                   .conv_std=JPEG_YUV_RGB_CONV_STD_BT601};
    uint32_t bytes = 0;
    CHECK(decoder && jpeg_decoder_process(decoder,&cfg,jpeg,ref.size,(uint8_t *)src,
                                          sizeof src,&bytes)==ESP_OK && bytes==sizeof src);
    CHECK(tjDestroy(decoder)==0);
    decorate_cabin(state, src, 320);
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 480; ++x)
            expected[y][x] = src[((2*y+1)/3)*320+(2*x+1)/3];
    draw_plaque(state, frame, &expected[0][0], 480);
    CHECK(!memcmp(canvas, expected, sizeof expected));
}

static unsigned cabin_step(const theater *state, int frame)
{
    host_flushes = host_pixels = 0;
    CHECK(video_present(state, frame) == ESP_OK);
    lv_refr_now(display);
    CHECK(host_flushes == 1 && (!pipeline.queued || pipeline.job.buffer != player.current));
    check_cabin_pixels(state, frame);
    return host_pixels;
}

static void test_cabin_pipeline(void)
{
    theater state = {.scene=CABIN, .lights=1, .fire=1, .pattern=0};
    unsigned screen = 480*480, count = scene_frames(CABIN);
    pipeline.enabled = true;
    CHECK(cabin_step(&state, count-1) == screen);
    for (unsigned i = 0; i < count; ++i) {
        int before = jpeg_decodes;
        CHECK(cabin_step(&state,i) == screen && pipeline.hit);
        CHECK(jpeg_decodes == before+1); // one prediction, no duplicate foreground decode
    }
    state.pattern = 2;
    CHECK(pipeline.queued);
    unsigned dots = cabin_step(&state, count-1);
    CHECK(dots < screen/40 && !pipeline.hit);
    state.fire = 0;
    unsigned fire = cabin_step(&state, count-1);
    CHECK(fire < screen/8);
    state.fire = 1;
    state.pattern = 4;
    CHECK(cabin_step(&state,count-1) < screen/4);
    state.lights = 0;
    CHECK(cabin_step(&state,count-1) == screen);
    state.fire = 0;
    CHECK(pipeline.queued && cabin_step(&state,0) == screen && !pipeline.hit);
    CHECK(pipeline.queued && cabin_step(&state,7) == screen && !pipeline.hit);
    // Make the next speculative decode fail. Retry from the source on demand.
    CHECK(video_present(&state,8) == ESP_OK);
    fail_decode = true;
    lv_refr_now(display);
    fail_decode = false;
    CHECK(pipeline.queued && cabin_step(&state,9) == screen && !pipeline.hit);
    theater neighbor = {.scene=JIANGNAN, .lights=1};
    CHECK(video_preview(&neighbor)==ESP_OK && !pipeline.queued);
    video_slide(110, -1);
    lv_refr_now(display);
    video_finish_slide(false);
    lv_refr_now(display);
    check_cabin_pixels(&state,9);
    pipeline.enabled = false;
    CHECK(cabin_step(&state,10) == screen && !pipeline.queued);
    printf("Cabin: %u exact frames, same-frame motif %.2f%% fireplace %.2f%%, stale/error/rollback OK\n",
           count,100.0*dots/screen,100.0*fire/screen);
}

// A new flight frame can leave the river untouched. Compare actual screen
// pixels in half-open panel regions, including the last-to-first transition.
typedef struct {
    const char *name;
    int x0, y0, x1, y1;
    int changes, first, last, max_gap;
} river_region;

static void sample_region(river_region *r, const uint16_t previous[480][480], int frame)
{
    for (int y = r->y0; y < r->y1; ++y) {
        if (!memcmp(&canvas[y][r->x0], &previous[y][r->x0],
                    (r->x1 - r->x0) * sizeof(uint16_t))) continue;
        if (!r->changes) r->first = frame;
        else if (frame - r->last > r->max_gap) r->max_gap = frame - r->last;
        r->last = frame;
        ++r->changes;
        break;
    }
}

// Exercise the panel schedule with the real film timer. The virtual
// clock checks request times, without pretending to model TE or DMA.
static void test_panel_clock(void)
{
    apply("home", 0);
    apply("jiangnan", 0);
    show_controls(false);
    pipeline.enabled = pipeline.panel_sync = true;
    render_frame();
    lv_refr_now(display);
    for (int i = 1; i <= RIVER_FRAMES; ++i) {
        uint32_t due = (i * 1000 + RIVER_FPS - 1) / RIVER_FPS;
        if (i % 5 == 2 || i % 5 == 4) due += 14;
        while (lv_tick_elaps(ui.scene_start) < due) {
            CHECK(ui.last_frame == i - 1);
            advance(1);
        }
        CHECK(ui.last_frame == i % RIVER_FRAMES);
    }
    CHECK(lv_tick_elaps(ui.scene_start) == 8000);
    pipeline.enabled = pipeline.panel_sync = false;
}

static void test_pipeline(void)
{
    CHECK(pipeline.partial && !pipeline.queued);
#ifdef MS_THEATRE_DIAGNOSTICS
    CHECK(!meter.label);
    CHECK(overlap_us((river_time){UINT32_MAX - 5, 10}, (river_time){UINT32_MAX - 2, 4}) == 7);
    CHECK(overlap_us((river_time){110, 120}, (river_time){10, 90}) == 0);
#endif
    apply("jiangnan", 0);
    show_controls(false);
    visibility(ui.toast, false);
    lv_refr_now(display);
    pipeline.enabled = true;
    const unsigned screen = 480u * 480;
    unsigned hits = 0, dropped = 0, pixels = 0, sub = 0, reused = 0;
    for (int lit = 0; lit <= 1; ++lit) {
        theater state = ui.room;
        state.lights = lit;
        CHECK(video_present(&state, RIVER_FRAMES-1) == ESP_OK);
        lv_refr_now(display);
        river_region regions[] = {
            {"lake", 120, 320, 405, 465, 0, 0, 0, 0},
            {"bridge", 195, 218, 360, 300, 0, 0, 0, 0},
            {"far", 234, 322, 282, 337, 0, 0, 0, 0},
            {"middle", 330, 360, 385, 377, 0, 0, 0, 0},
            {"near", 130, 397, 202, 418, 0, 0, 0, 0},
        };
        const size_t count = sizeof regions / sizeof regions[0];
        static uint16_t previous[480][480];
        unsigned peak = 0, sum = 0, large = 0;
        for (int i = 0; i < RIVER_FRAMES; ++i) {
            memcpy(previous, canvas, sizeof previous);
            host_pixels = host_flushes = 0;
            CHECK(pipeline.queued);
            CHECK(video_present(&state, i) == ESP_OK);
            CHECK(video_next_offset_ms() == 0);
            lv_refr_now(display);
            CHECK(host_flushes == 1);
            check_river_pixels(&state, i);
            for (size_t j = 0; j < count; ++j) sample_region(&regions[j], previous, i);
            CHECK(pipeline.queued && pipeline.job.buffer != player.current);
            if (pipeline.job.lantern) {
                CHECK(pipeline.job.lantern == (const uint16_t *)player.pixels[player.current]);
                CHECK(i / RIVER_LANTERN_STEP == pipeline.job.frame / RIVER_LANTERN_STEP);
                ++reused;
            }
            if (host_pixels > peak) peak = host_pixels;
            sum += host_pixels;
            large += host_pixels * 100 > screen * 72;
            hits += pipeline.hit;
            dropped += !pipeline.hit;
#ifdef MS_THEATRE_DIAGNOSTICS
            video_metrics m = video_last_metrics();
            CHECK(m.hit == pipeline.hit && m.discarded == !pipeline.hit);
#endif
            pixels += host_pixels;
            sub += host_pixels < 480 * 480;
        }
        printf("River lit=%d mean=%.2f%% peak=%.2f%% over72=%u/%d\n", lit,
               100.0 * sum / (screen * RIVER_FRAMES), 100.0 * peak / screen, large, RIVER_FRAMES);
        for (size_t j = 0; j < count; ++j) {
            river_region *r = &regions[j];
            int wrap = RIVER_FRAMES - r->last + r->first;
            if (wrap > r->max_gap) r->max_gap = wrap;
            printf("  %s changes=%d/%d max_gap_frames=%d\n",
                   r->name, r->changes, RIVER_FRAMES, r->max_gap);
            // An individual lamp can stand still when reversing direction.
            // Neither the entire lake nor the bridge should freeze with it.
            CHECK(r->changes >= 8*10);
            if (j < 2) CHECK(r->max_gap <= 3);
        }
        CHECK(sum < screen * RIVER_FRAMES / 3 && large == 0);
    }
    CHECK(sub == 480 && hits > 400 && reused == 2 * RIVER_FRAMES * 4 / 5);
    // Predict a new tick, then switch the lamp and pattern before delivery.
    theater changed = ui.room;
    changed.lights = 0;
    changed.pattern = 1;
    CHECK(pipeline.queued && video_present(&changed, pipeline.job.frame) == ESP_OK && !pipeline.hit);
#ifdef MS_THEATRE_DIAGNOSTICS
    CHECK(video_last_metrics().discarded);
#endif
    lv_refr_now(display);
    CHECK(!memcmp(canvas, player.pixels[player.current], sizeof canvas));
    changed.pattern = 4;
    CHECK(video_present(&changed, 1) == ESP_OK);
    lv_refr_now(display);
    check_river_pixels(&changed, 1);
    // Same lantern tick, different stencil. A matching brightness alone
    // must not let either the worker or the immediate path reuse old dots.
    changed.pattern = 5;
    CHECK(video_present(&changed, 2) == ESP_OK && !pipeline.hit);
    lv_refr_now(display);
    check_river_pixels(&changed, 2);
    CHECK(pipeline.queued);
    changed.scene = CABIN;
    CHECK(video_preview(&changed) == ESP_OK && !pipeline.queued);
    video_slide(-90, 1);
    lv_refr_now(display);
    video_finish_slide(false);
    lv_refr_now(display);
    CHECK(!memcmp(canvas, player.pixels[player.current], sizeof canvas));
    // Simulated multi-frame advance under load with non-overlapping UI damage.
    pipeline.enabled = false;
    for (int frame = 1; frame < RIVER_FRAMES; frame += 3) {
        host_flushes = 0;
        CHECK(video_present(&ui.room, frame) == ESP_OK);
        lv_obj_invalidate_area(ui.screen, &(lv_area_t){41, 417, 76, 435});
        lv_refr_now(display);
        CHECK(host_flushes == 1 && !memcmp(canvas, player.pixels[player.current], sizeof canvas));
        check_river_pixels(&ui.room, frame);
    }
    // Exercise every two-sample transition, including a phase on each
    // side of a skipped sample. No adaptive resolution or stale pixels.
    theater lit = ui.room;
    lit.lights = 1;
    unsigned skipped_peak = 0, combined = 0;
    for (int start = 0; start < 2; ++start) {
        CHECK(video_present(&lit, RIVER_FRAMES-2+start) == ESP_OK);
        lv_refr_now(display);
        for (int frame = start; frame < RIVER_FRAMES; frame += 2) {
            host_flushes = host_pixels = 0;
            CHECK(video_present(&lit, frame) == ESP_OK);
            lv_refr_now(display);
            CHECK(host_flushes == 1);
            check_river_pixels(&lit, frame);
            if (host_pixels > skipped_peak) skipped_peak = host_pixels;
            combined += host_pixels == screen;
        }
    }
    printf("River step=2 peak=%.2f%% full=%u/%d\n",100.0*skipped_peak/screen,combined,RIVER_FRAMES);
    CHECK(combined == 0);
    printf("Panel replay passed: %u/480 partial, %.2f%% pixels, simulated ticket hits=%u discards=%u\n",
           sub, 100.0 * pixels / (480.*480*480), hits, dropped);
    test_cabin_pipeline();
    test_panel_clock();
}
