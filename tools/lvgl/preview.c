// Exercise the exact firmware callbacks without exposing internal UI state in the device API.
#include "ports.h"
#include "main.c"
static int jpeg_decodes;
static bool fail_decode;
#define jpeg_decoder_process(...) (++jpeg_decodes, fail_decode ? ESP_FAIL : jpeg_decoder_process(__VA_ARGS__))
#include "video.c"
#undef jpeg_decoder_process
#include "score.c"
#include <unistd.h>

const char license[] =
#include "font-license.inc"
;

#define CHECK(test) do { \
    if (!(test)) { \
        fprintf(stderr, "LVGL check failed on line %d: %s\n", __LINE__, #test); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static lv_display_t *display;
static uint16_t canvas[480][480], render_buffer[480][480];
static unsigned host_flushes, host_pixels;
static lv_indev_data_t finger;

static void flush(lv_display_t *d, const lv_area_t *area, uint8_t *data)
{
    // Emulate panel RAM. A partial buffer has a local origin and stride.
    int width = lv_area_get_width(area);
    CHECK(area->x1 >= 0 && area->x2 < 480 && area->y1 >= 0 && area->y2 < 480);
    if (pipeline.partial) CHECK(!(area->y1 & 1) && (area->y2 & 1));
    size_t stride = lv_display_get_buf_active(d)->header.stride;
    for (int y = area->y1; y <= area->y2; ++y) {
        memcpy(&canvas[y][area->x1], data, width * sizeof(uint16_t));
        data += stride;
    }
    ++host_flushes;
    host_pixels += lv_area_get_size(area);
    lv_display_flush_ready(d);
}

static void read_touch(lv_indev_t *input, lv_indev_data_t *data)
{
    (void)input;
    data->state = finger.state;
    data->point = finger.point;
}

static void advance(uint32_t ms)
{
    lv_tick_inc(ms);
    lv_timer_handler();
    CHECK(ui.video);
}

static void tap(int x, int y)
{
    finger.point = (lv_point_t){x, y};
    finger.state = LV_INDEV_STATE_PRESSED;
    advance(50);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    advance(50);
}

static void drag(int x0, int y0, int x1, int y1)
{
    int scene = ui.room.scene;
    finger.state = LV_INDEV_STATE_PRESSED;
    for (int i = 0; i <= 3; ++i) {
        finger.point = (lv_point_t){x0 + (x1 - x0)*i/3, y0 + (y1 - y0)*i/3};
        advance(50);
        CHECK(ui.room.scene == scene); // Preview only, no commit until finger-up.
        if (ui.panel_type != CLOSED || abs(x1 - x0) < abs(y1 - y0)) CHECK(!ui.slide.direction);
    }
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    advance(50);
    if (ui.slide.direction) advance(210);
    CHECK(!ui.slide.direction && lv_obj_has_flag(player.neighbor, LV_OBJ_FLAG_HIDDEN));
}

static void capture(const char *name)
{
    lv_refr_now(display);
    char path[128];
    snprintf(path, sizeof path, ".tools/lvgl-build/%s.raw", name);
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(canvas, sizeof canvas, 1, f) == 1);
    CHECK(fclose(f) == 0);
    // Opaque dialogs can cover both old sample points with the same color.
    unsigned contrast = 0;
    for (int y = 40; y < 440; y += 4)
        for (int x = 40; x < 440; x += 4)
            contrast += canvas[y][x] != canvas[40][40];
    CHECK(contrast > 100);
}

#include "test_plaque.h"

static void check_top(bool visible)
{
    CHECK(lv_obj_has_flag(ui.top, LV_OBJ_FLAG_HIDDEN) == !visible);
    CHECK(lv_obj_has_flag(ui.holiday, LV_OBJ_FLAG_HIDDEN) == !visible);
    if (!visible) return;
    lv_obj_update_layout(ui.screen);
    // At y=15 an R60 display starts at x=20. Check the entire bounding boxes.
    CHECK(lv_obj_get_x(ui.holiday) >= 20 && lv_obj_get_y(ui.holiday) >= 15);
    CHECK(lv_obj_get_x(ui.top) + lv_obj_get_width(ui.top) <= 460 && lv_obj_get_y(ui.top) >= 15);
    CHECK(lv_obj_get_width(ui.countdown) <= lv_obj_get_width(ui.holiday) - 8);
    CHECK(lv_obj_get_width(ui.holiday) == 208);
    if (!lv_obj_has_flag(ui.remaining, LV_OBJ_FLAG_HIDDEN)) {
        CHECK(lv_obj_get_x(ui.countdown) + lv_obj_get_width(ui.countdown) + 5 < lv_obj_get_x(ui.remaining));
    }
    CHECK(lv_obj_get_width(ui.top) == 160 && lv_obj_has_flag(ui.top, LV_OBJ_FLAG_CLICKABLE));
    CHECK(lv_obj_get_height(ui.top) >= 48);
    CHECK(lv_obj_get_width(ui.time) + lv_obj_get_x(ui.time) <= 110);
}

#include "test_controls.h"

static void test_countdown(void)
{
    time_t saved = host_epoch;
    host_epoch = 0;
    advance(1000);
    CHECK(!strcmp(lv_label_get_text(ui.countdown), "等待校时"));
    check_top(true);
    capture("countdown-wait");
    // Check a three-digit day count against the real font and R60 layout.
    host_epoch = 1766678400 - (lv_tick_get() / 1000 + 1);
    advance(1000);
    CHECK(!strcmp(lv_label_get_text(ui.countdown), "距圣诞 364天"));
    CHECK(!strcmp(lv_label_get_text(ui.remaining), "00:00:00"));
    check_top(true);
    int clock_x = lv_obj_get_x(ui.remaining), clock_width = lv_obj_get_width(ui.remaining);
    for (int s = 0; s < 60; ++s) {
        host_epoch = 1798128000 - lv_tick_get() / 1000 - 5 * 86400 - 5 * 3600 - 18 * 60 - s;
        update_time();
        check_top(true);
        CHECK(lv_obj_get_x(ui.remaining) == clock_x && lv_obj_get_width(ui.remaining) == clock_width);
        if (s == 10) capture("countdown-fixed");
    }
    tap(430, 40);
    CHECK(ui.panel_type == SETTINGS);
    check_top(false);
    // China Standard Time, 2026-12-24 23:59:59, then Christmas midnight.
    host_epoch = 1798127999 - (lv_tick_get() / 1000 + 1);
    advance(1000);
    CHECK(!strcmp(lv_label_get_text(ui.countdown), "距圣诞 0天"));
    CHECK(!strcmp(lv_label_get_text(ui.remaining), "00:00:01"));
    advance(1000);
    check_top(false);
    tap(410, 175);
    check_top(true);
    CHECK(!strcmp(lv_label_get_text(ui.countdown), "圣诞快乐"));
    CHECK(lv_obj_has_flag(ui.remaining, LV_OBJ_FLAG_HIDDEN));
    capture("countdown-christmas");
    host_epoch = saved;
}

#ifndef MS_THEATRE_DIAGNOSTICS
static void test_daily_settings(void)
{
    CHECK(ui.panel_type == SETTINGS);
    uint32_t callbacks = lv_display_get_event_count(display);
    tap(240, 398); // The old meter target is now the gap between two controls.
    CHECK(ui.panel_type == SETTINGS && lv_display_get_event_count(display) == callbacks);
    tap(274, 398);
    CHECK(ui.panel_type == LICENSE);
    tap(410, 175);
    tap(430, 40);
    CHECK(ui.panel_type == SETTINGS);
    puts("LVGL daily settings passed: no meter, license accessible");
}
#endif

#ifdef MS_DEVICE_VAULT
static void enter_test_pin(bool correct)
{
    tap(240, 340); // leading zero
    tap(104, 149);
    tap(240, 149);
    tap(correct ? 374 : 240, 149);
    CHECK(pin.count == 4 && !strstr(lv_label_get_text(pin.mask), "012"));
    tap(370, 416);
}
static void test_pin_panel(void)
{
    CHECK(!saved && ms_direct_has_key() && strstr(lv_label_get_text(ui.key_action), "设置口令"));
    capture("daily-temporary");
    tap(240, 270);
    CHECK(pin.panel && pin.mode == PIN_SETUP);
    capture("daily-pin");
    enter_test_pin(true);
    CHECK(pin.mode == PIN_REPEAT);
    enter_test_pin(false);
    CHECK(pin.mode == PIN_SETUP && !saved && !pin.count && !pin.first[0]);
    enter_test_pin(true);
    enter_test_pin(true);
    CHECK(saved && pin.mode == PIN_DONE && !pin_job.digits[0]);
    tap(370,312);
    CHECK(!pin.panel && ui.panel_type == SETTINGS && ms_direct_saved());
    capture("daily-saved");
    ms_direct_lock();
    ms_direct_init_vault();
    advance(1100);
    unsigned version;
    CHECK(!ms_session_empty(&version) && !ms_direct_has_key());
    CHECK(ms_session_install("occupied",version) != ESP_OK);
    CHECK(strstr(lv_label_get_text(ui.key_action), "解锁"));
    capture("daily-locked");
    tap(240, 270);
    CHECK(pin.panel && pin.mode == PIN_UNLOCK);
    for (int i=0; i<3; ++i) enter_test_pin(false);
    tap(240, 340);
    CHECK(!pin.count && !ms_direct_has_key() && saved);
    advance(30100);
    enter_test_pin(true);
    CHECK(pin.mode == PIN_DONE && ms_direct_has_key() && !pin_failures);
    tap(370, 312);
    tap(240, 270);
    CHECK(pin.mode == PIN_MANAGE);
    tap(225, 312);
    CHECK(pin.mode == PIN_FORGET && saved);
    storage_fault = true;
    tap(370, 312);
    CHECK(saved && !ms_direct_has_key() && pin.mode == PIN_FORGET && ms_direct_storage_error());
    capture("daily-error");
    storage_fault = false;
    tap(370, 312);
    CHECK(!saved && pin.mode == PIN_DONE);
    tap(370, 312);
    ms_direct_init_vault();
    CHECK(!ms_direct_saved() && !ms_direct_has_key() && !ms_direct_storage_error());
    puts("LVGL PIN passed: RAM only, repeat, leading zero, lock, cooldown, unlock, erase and errors");
}
#endif

#ifdef MS_SESSION_USB
static void test_session_panel(void)
{
    tap(430, 40);
    CHECK(ui.panel_type == SETTINGS && !ms_direct_has_key());
    test_daily_settings();
    CHECK(strstr(lv_label_get_text(ui.key_hint), "USB"));
    CHECK(strstr(lv_label_get_text(ui.key_action), "手动输入"));
    unsigned generation;
    CHECK(ms_session_empty(&generation));
#ifdef MS_DEVICE_VAULT
    capture("daily-empty");
    storage_fault = true;
    ms_direct_init_vault();
    CHECK(!ms_session_empty(&generation) && ms_direct_storage_error());
    storage_fault = false;
    ms_direct_init_vault();
#else
    capture("session-empty");
#endif
    CHECK(ms_session_install("fixture", generation) == ESP_OK);
    CHECK(ms_session_install("second", generation) != ESP_OK);
    host_online = true;
    advance(1100);
    CHECK(strstr(lv_label_get_text(ui.network_label), "已连接"));
#ifdef MS_DEVICE_VAULT
    test_pin_panel();
#else
    CHECK(strstr(lv_label_get_text(ui.key_action), "清除"));
    CHECK(strstr(lv_label_get_text(ui.key_hint), "已设置"));
    capture("session-ready");
    tap(240, 270);
    CHECK(ms_keypad_is_open() && ui.panel_type == CLOSED);
    tap(35, 119);
    CHECK(keypad.length == 1 && ms_direct_has_key());
    tap(240, 436);
    CHECK(!ms_direct_has_key() && !keypad.length && !keypad.draft[0]);
    CHECK(strstr(lv_label_get_text(keypad.prompt), "cleared"));
    tap(80, 436);
    CHECK(!ms_keypad_is_open());
    tap(430, 40);
#endif
    CHECK(ms_session_install("stale", generation) != ESP_OK);
    CHECK(ui.panel_type == SETTINGS);
    CHECK(strstr(lv_label_get_text(ui.key_hint), "USB"));
    tap(410, 175);
    CHECK(ui.panel_type == CLOSED && !ui.key_action);
    puts("LVGL session passed: offline, USB guide, live state, clear, close");
}
#endif

static void slide_to(int x)
{
    finger.point = (lv_point_t){x, 240};
    finger.state = LV_INDEV_STATE_PRESSED;
    advance(50);
    lv_refr_now(display);
}

static void test_slide_motion(void)
{
    apply("jiangnan", 0);
    advance(50);
    slide_to(360);
    int before = jpeg_decodes;
    slide_to(250);
    int frozen = player.current;
    CHECK(lv_obj_get_x(player.image) == -110 && lv_obj_get_x(player.neighbor) == 370);
    slide_to(120);
    CHECK(ui.room.scene == JIANGNAN && ui.slide.direction == 1);
    CHECK(lv_obj_get_x(player.image) == -240 && lv_obj_get_x(player.neighbor) == 240);
    CHECK(player.current == frozen && jpeg_decodes == before + 1);
    // Match the exposed half with the actual landed frame, including the seam.
    uint16_t strip[240];
    memcpy(strip, &canvas[270][240], sizeof strip);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    CHECK(ui.slide.duration && ui.room.scene == JIANGNAN);
    advance(70);
    lv_refr_now(display);
    int x = lv_obj_get_x(player.image);
    CHECK(x < -240 && x > -480 && lv_obj_get_x(player.neighbor) == x + 480);
    advance(160);
    lv_refr_now(display);
    CHECK(!ui.slide.direction && ui.room.scene == ARRIVAL && ui.last_frame == 0);
    CHECK(player.current != frozen && jpeg_decodes == before + 1);
    // Only the old LVGL stretch fallback can round clipped tiles differently.
    for (int i = 0; i < 240; ++i)
        CHECK(strip[i] == canvas[270][i] ||
              (player.picture[0].header.w == SOURCE_SIDE && strip[i] == canvas[270][i + 1]));
    CHECK(lv_obj_get_x(player.image) == 0 && lv_obj_has_flag(player.neighbor, LV_OBJ_FLAG_HIDDEN));

    // Reversal, followed by a short release. Resume the same clock on return.
    apply("jiangnan", 0);
    advance(50);
    slide_to(240);
    before = jpeg_decodes;
    slide_to(90);
    frozen = player.current;
    int frame = ui.last_frame;
    uint32_t paused = lv_tick_elaps(ui.scene_start);
    slide_to(380);
    CHECK(ui.slide.direction == -1 && lv_obj_get_x(player.neighbor) == -340);
    slide_to(288);
    CHECK(lv_obj_get_x(player.image) == 48 && jpeg_decodes == before + 2);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    advance(50);
    lv_refr_now(display);
    CHECK(lv_obj_get_x(player.image) > 0 && lv_obj_get_x(player.image) < 48);
    CHECK(player.current == frozen && ui.last_frame == frame);
    advance(150);
    lv_refr_now(display);
    CHECK(!ui.slide.direction && ui.room.scene == JIANGNAN && ui.panel_type == CLOSED);
    CHECK(lv_tick_elaps(ui.scene_start) == paused);
    CHECK(lv_obj_get_x(player.image) == 0 && lv_obj_has_flag(player.neighbor, LV_OBJ_FLAG_HIDDEN));
    frame = ui.last_frame;
    advance(80);
    CHECK(ui.last_frame != frame);

    slide_to(360);
    slide_to(120);
    lv_indev_reset(NULL, ui.screen);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(300);
    CHECK(!ui.slide.direction && ui.room.scene == JIANGNAN);

    // A second gesture during easing starts from the intended new scene.
    slide_to(360);
    slide_to(120);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    CHECK(ui.slide.duration);
    slide_to(120);
    CHECK(ui.room.scene == ARRIVAL && !ui.slide.direction);
    slide_to(360);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    advance(250);
    CHECK(ui.room.scene == JIANGNAN && !ui.slide.direction);

    // A damaged neighbor must not replace the current image or break input.
    frame_ref saved = player.index.refs[0];
    player.index.refs[0].size = 2;
    drag(360, 240, 120, 240);
    CHECK(ui.video && ui.room.scene == JIANGNAN && !ui.slide.direction);
    player.index.refs[0] = saved;
    slide_to(360);
    slide_to(120);
    CHECK(ui.slide.direction);
    apply("home", 0); // A non-gesture transition takes priority over this drag.
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(300);
    CHECK(!ui.slide.direction && ui.room.scene == CABIN && ui.panel_type == CLOSED);
    CHECK(lv_obj_get_x(player.image) == 0 && lv_obj_has_flag(player.neighbor, LV_OBJ_FLAG_HIDDEN));
    puts("LVGL motion passed: half screen, single decode, easing, reverse, return, reset, rapid input, bad preview and override");
}

#ifdef MS_THEATRE_DIAGNOSTICS
static void test_meter(void)
{
    CHECK(!meter.label);
    uint32_t callbacks = lv_display_get_event_count(display);
    apply("jiangnan", 0);
    show_panel(CLOSED);
    advance(100);
    tap(430,40);
    CHECK(ui.panel_type==SETTINGS);
    tap(240,398);
    CHECK(meter.label && ui.panel_type==CLOSED);
    CHECK(lv_display_get_event_count(display) == callbacks + 4);
    for (int i=0; i<2500; ++i) advance(1);
    const char *text = lv_label_get_text(meter.label);
    CHECK(strstr(text, "FPS 30.") || strstr(text, "FPS 29."));
    CHECK(strstr(text, "P95 34 ms") && strstr(text, "LVGL"));
    CHECK(strstr(meter.line, "scene=5 ") && strstr(meter.line, "lvgl_us="));
    CHECK(strstr(meter.slow_line, "slow scene=5 ") && strstr(meter.slow_line, " hit="));
    CHECK(lv_obj_get_height(meter.label) <= 68);
    capture("performance");
    int count=meter.window.count;
    lv_refr_now(display);
    CHECK(meter.window.count==count);

    // Two flushes per frame and both clock wraps. The longest interval
    // ends at frame 7, but all three stage peaks occur at frame 17.
    meter_restart();
    CHECK(!meter.slow_line[0] && !meter.window.last_pixels);
    meter_prepared(42, JIANGNAN);
    meter_event(LV_EVENT_REFR_START, 100, 0);
    meter_event(LV_EVENT_REFR_READY, 200, 1);
    CHECK(!meter.window.started && !meter.frame.pending);
    for (uint32_t i = 0; i <= 17; ++i) {
        uint32_t offset = i * 118 + (i == 7 ? 12 : 0);
        uint32_t ms = UINT32_MAX - 900 + offset;
        uint32_t us = UINT32_MAX - 158000 + offset * 1000;
        uint32_t extra = i == 17 ? 1700 : 0;
        meter_prepared(5600 + extra, JIANGNAN);
        meter.frame.video = (video_metrics){.partial=true, .worker=true, .hit=i == 7};
        meter.frame.pixels = 480u * 480 / (i == 6 ? 1 : i == 7 ? 4 : 2);
        meter.frame.submits = 2;
        meter_event(LV_EVENT_REFR_START, us, ms);
        meter_event(LV_EVENT_FLUSH_START, us + 35000, ms);
        meter_event(LV_EVENT_FLUSH_FINISH, us + 44000, ms);
        meter_event(LV_EVENT_FLUSH_START, us + 80000, ms);
        meter_event(LV_EVENT_FLUSH_FINISH, us + 91000 + extra, ms);
        meter_event(LV_EVENT_REFR_READY, us + 104000 + 3 * extra, ms);
        if (i < 17) CHECK(!meter.line[0] && !meter.slow_line[0]);
    }
    CHECK(!strcmp(meter.line, "scene=5 n=17 fps=8.5 p95_ms=130 max_ms=130 "
                  "prep_us=5700/7300 lvgl_us=84200/87400 flush_us=20100/21700 ram_kb=0 psram_kb=0 "
                  "area_pct=51 sub=16 calls=34 hits=1 drops=0 overlap_us=0 path=1/1"));
    CHECK(!strcmp(meter.slow_line, "slow scene=5 n=17 max_ms=130 prep_us=5600 lvgl_us=84000 "
                  "flush_us=20000 area_pct=25 prev_pct=100 hit=1"));
    CHECK(meter.window.count == 0 && !meter.window.prep.sum && !meter.window.flush.peak);
    CHECK(!meter.window.slow.gap && meter.window.last_pixels == 480u * 240);
    apply("home", 0);
    CHECK(!meter.window.started && !meter.line[0] && !meter.slow_line[0] && !meter.window.last_pixels);
    for (int i = 0; i < 2300; ++i) advance(1);
    CHECK(strstr(meter.line, "scene=2 ") && strstr(meter.slow_line, "slow scene=2 "));
    render_frame();
    lv_refr_now(display);
    count = meter.window.count;
    int frame = ui.last_frame;
    apply("fire", !ui.room.fire);
    CHECK(ui.decor_dirty);
    render_frame();
    CHECK(!ui.decor_dirty && ui.last_frame == frame && !meter.frame.pending);
    lv_refr_now(display);
    CHECK(meter.window.count == count);
    tap(430,40);
    tap(240,398);
    CHECK(!meter.label && ui.panel_type==CLOSED);
    CHECK(lv_display_get_event_count(display) == callbacks);
    advance(150);
    CHECK(!meter.line[0] && !meter.slow_line[0] && !meter.frame.pending && !meter.window.started);
    puts("LVGL meter passed: opt-in, cadence, multi-flush mean/peak, slowest frame, clock wrap, scene reset, close");
}
#endif

static void test_video_recovery(void)
{
    CHECK(valid_image_size(320, 320));
    CHECK(!valid_image_size(320, 304) && !valid_image_size(256, 256) && !valid_image_size(336, 336));
    apply("replay", 0);
    render_frame();
    CHECK(ui.last_frame == 0 && ui.last_scene == ARRIVAL);
    int before = jpeg_decodes, front = player.current;
    const void *displayed = lv_image_get_src(player.image);
    fail_decode = true;
    advance(60);
    render_frame(); // No immediate retry for the same failed frame.
    CHECK(jpeg_decodes == before + 1 && ui.last_frame == 0);
    CHECK(player.current == front && lv_image_get_src(player.image) == displayed);
    fail_decode = false;
    advance(60);
    CHECK(jpeg_decodes == before + 2 && player.current != front && ui.last_frame == 2);

    fail_decode = true;
    advance(60);
    advance(60);
    CHECK(ui.video_error.persistent && ui.last_frame == 2);
    uint32_t warning = ui.video_error.reported_at;
    before = jpeg_decodes;
    advance(60);
    advance(120);
    CHECK(jpeg_decodes == before && ui.last_frame == 2);
    advance(80);
    CHECK(jpeg_decodes == before + 1 && ui.video_error.reported_at == warning);
    apply("jiangnan", 0); // Independent renderer must work during JPEG backoff.
    advance(50);
    lv_refr_now(display);
    CHECK(ui.last_scene == JIANGNAN && !ui.video_error.active && jpeg_decodes == before + 1);
    fail_decode = false;
    apply("home", 0);
    advance(60);
    CHECK(ui.last_scene == CABIN && jpeg_decodes == before + 2);
    puts("LVGL media passed: dimensions, decoder failure, frame hold, backoff, scene switch and recovery");
}

static void test_swipes(void)
{
    test_slide_motion();
    apply("jiangnan", 0);
    apply("pattern", 7);
    apply("music", 2);
    apply("brightness", 54);
    apply("volume", 33);
    advance(50);
    for (int i = 0; i <= JIANGNAN; ++i) {
        drag(384, 220, 105, 220);
        CHECK(ui.room.scene == i && ui.panel_type == CLOSED);
        check_top(true);
    }
    for (int i = FIREWORKS; i >= -1; --i) {
        drag(105, 220, 384, 220);
        CHECK(ui.room.scene == (i < 0 ? JIANGNAN : i));
        check_top(true);
    }
    CHECK(ui.room.pattern == 7 && ui.room.playing && ui.room.music == 2);
    CHECK(ui.room.brightness == 54 && ui.room.volume == 33);
    apply("outside", 0);
    drag(255, 285, 196, 285);  // Below the 60 px threshold.
    drag(255, 285, 195, 244);  // Too steep by one pixel.
    drag(255, 130, 275, 340);
    CHECK(ui.room.scene == OUTSIDE);
    drag(255, 285, 195, 245);  // Exactly 60 px and 3:2.
    CHECK(ui.room.scene == FIREWORKS);
    tap(240, 240);
    CHECK(ui.room.scene == CABIN);
    drag(95, 420, 378, 420);   // A drag off a dock button cannot activate either button.
    CHECK(ui.room.scene == CABIN && ui.panel_type == CLOSED);
    tap(95, 420);
    drag(110, 410, 340, 410);
    CHECK(ui.room.scene == CABIN && ui.panel_type == MUSIC && ui.room.volume > 65);
    tap(410, 175);
    tap(430, 40);
    drag(320, 95, 95, 95);      // Outside a modal: no swipe and no dismiss.
    CHECK(ui.room.scene == CABIN && ui.panel_type == SETTINGS);
    tap(240, 95);
    CHECK(ui.panel_type == CLOSED);
    apply("replay", 0);
    advance(5130);
    drag(340, 240, 110, 240);  // Straddles the 95-frame automatic transition.
    CHECK(ui.room.scene == LIGHT_UP);
    advance(5300);
    CHECK(ui.room.scene == CABIN);
    puts("LVGL swipe passed: both wraps, release, tap, thresholds, auto cut, controls and panels");
}

static void test_festival(void)
{
    apply("home", 0);
    apply("fire", 0);
    apply("lights", 1);
    advance(80);
    tap(430, 40);
    CHECK(ui.panel_type == SETTINGS);
    check_top(false);
    tap(145, 332);
    CHECK(ui.panel_type == CLOSED);
    check_top(true);
    CHECK(ui.room.scene == JIANGNAN && !ui.room.fire && ui.room.lights);
    CHECK(scene_frames(JIANGNAN) == 240);
    int first = ui.last_frame;
    advance(8000);
    CHECK(ui.room.scene == JIANGNAN && ui.last_frame == first);
    CHECK(lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN));
    check_top(false);
    tap(230, 238);
    check_top(true);
    CHECK(!lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN));
    tap(106, 163);  // Touch the foreground lantern itself.
    CHECK(ui.panel_type == PATTERNS && ui.room.scene == JIANGNAN);
    tap(128, 235);
    CHECK(ui.room.pattern == 1 && ui.room.scene == JIANGNAN);
    capture("jiangnan");
    tap(305, 420);
    CHECK(!ui.room.lights && !ui.room.fire && ui.panel_type == CLOSED);
    tap(305, 420);
    CHECK(ui.room.lights && !ui.room.fire);
    tap(165, 420);  // The dock picker also stays in the festival.
    CHECK(ui.panel_type == PATTERNS && ui.room.scene == JIANGNAN);
    tap(183, 235);
    CHECK(ui.room.pattern == 2 && ui.room.scene == JIANGNAN);
    tap(380, 420);
    CHECK(ui.room.scene == CABIN && !ui.room.fire);
    puts("LVGL Jiangnan passed: independent entry, 240-frame loop, lantern touch, lights, return");
}

enum { DEMO_SECONDS = 31, FESTIVAL_SECONDS = 24, DEMO_FPS = 18, MUSIC_BOX = 3 };
enum { WALK_SECONDS = 13, LEAVE_AT = DEMO_FPS, RETURN_AT = 11 * DEMO_FPS };
enum { FLIGHT_FRAMES = RIVER_FRAMES, MOON_FRAME = 143 };
_Static_assert(MOON_FRAME < FLIGHT_FRAMES, "Choose a frame in the eight-second loop");

// First integer millisecond that the firmware maps to frame n.
static int frame_ms(int n)
{
    return (n * 1000 + DEMO_FPS - 1) / DEMO_FPS;
}

static int river_ms(int n)
{
    return (n * 1000 + RIVER_FPS - 1) / RIVER_FPS;
}

static void flight_movie(FILE *stream)
{
    CHECK(scene_frames(JIANGNAN) == FLIGHT_FRAMES);
    apply("jiangnan", 0);
    apply("lights", 1);
    apply("pattern", 0);
    show_controls(false);
    // Host-only reference, read back one scanline at a time. Both loops must
    // come from LVGL, including the 239 -> 0 transition on the running clock.
    FILE *reference = tmpfile();
    CHECK(reference);
    for (int i = 0; i < 2 * FLIGHT_FRAMES; ++i) {
        if (i) advance(river_ms(i) - river_ms(i - 1));
        if (ui.redraw) render_panel();
        render_frame();
        CHECK(ui.video && ui.last_scene == JIANGNAN && ui.last_frame == i % FLIGHT_FRAMES);
        CHECK(ui.room.lights && ui.room.pattern == 0 && ui.panel_type == CLOSED);
        CHECK(lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(ui.top, LV_OBJ_FLAG_HIDDEN));
        lv_refr_now(display);
        if (i == MOON_FRAME) capture("flight");
        if (i < FLIGHT_FRAMES) {
            CHECK(fwrite(canvas, sizeof canvas, 1, reference) == 1);
        } else {
            if (i == FLIGHT_FRAMES) CHECK(fseek(reference, 0, SEEK_SET) == 0);
            uint16_t row[480];
            for (int y = 0; y < 480; ++y) {
                CHECK(fread(row, sizeof row, 1, reference) == 1);
                CHECK(!memcmp(row, canvas[y], sizeof row));
            }
        }
        CHECK(fwrite(canvas, sizeof canvas, 1, stream) == 1);
    }
    CHECK(fclose(reference) == 0 && fclose(stream) == 0);
    fprintf(stderr, "LVGL flight: both 240-frame RGB565 loops match, still at frame %d\n", MOON_FRAME);
}

// Record the unmodified UI with a host-only touch marker. The input travels
// through the same LVGL pointer device used for the interaction tests.
static void swipe_movie(FILE *stream)
{
    apply("jiangnan", 0);
    apply("pattern", 0);
    show_controls(false);
    advance(3200);
    lv_obj_t *marker = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(marker);
    lv_obj_remove_flag(marker, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(marker, 34, 34);
    lv_obj_set_style_radius(marker, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(marker, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(marker, LV_OPA_40, 0);
    lv_obj_set_style_border_color(marker, lv_color_white(), 0);
    lv_obj_set_style_border_width(marker, 2, 0);
    // Peek and return, then cross the 6/1 boundary in both directions.
    for (int n=0; n<8*RIVER_FPS; ++n) {
        int x = -1;
        if (n>=30 && n<=52) {
            int t = n-30;
            x = 204 + (t<=11 ? 10*t : 110 - 7*(t-11));
        } else if (n>=75 && n<=96) {
            x = 358 - 12*(n-75);
        } else if (n>=131 && n<=152) {
            x = 116 + 12*(n-131);
        }
        if (x>=0) {
            finger.point = (lv_point_t){x, 262};
            lv_obj_set_pos(marker, x-17, 245);
        }
        visibility(marker, x>=0);
        finger.state = x>=0 ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        advance(river_ms(n+1) - river_ms(n));
        lv_refr_now(display);
        if (n==60 || n==165) CHECK(ui.room.scene==JIANGNAN && !ui.slide.direction);
        if (n==95) CHECK(lv_obj_get_x(player.image)==-240 && lv_obj_get_x(player.neighbor)==240);
        if (n==110) CHECK(ui.room.scene==ARRIVAL && !ui.slide.direction);
        CHECK(fwrite(canvas, sizeof canvas, 1, stream)==1);
    }
    CHECK(fclose(stream)==0);
}

// Stream the fourth melody from the same 24 kHz synthesizer as the firmware.
static void soundtrack(int seconds, bool opening_only)
{
    int16_t buf[240];
    const int cut = (scene_frames(ARRIVAL)*24000 + DEMO_FPS-1)/DEMO_FPS;
    const int cabin = (scene_frames(ARRIVAL)+scene_frames(LIGHT_UP))*24000/DEMO_FPS;
    const int samples = opening_only ? cabin : seconds*24000;
    CHECK(score_length(MUSIC_BOX) >= FESTIVAL_SECONDS * 24000);
    CHECK(cue_length(CUE_ARRIVAL) <= cut && cue_length(CUE_LIGHT_UP) <= cabin-cut);
    for (int position = 0; position < samples; position += 240) {
        bool walk = seconds == WALK_SECONDS;
        if (seconds == FESTIVAL_SECONDS) score_play(MUSIC_BOX, position, buf, 240);
        else memset(buf, 0, sizeof buf);
        // The frame cut falls inside a 10 ms audio block.
        if (seconds == DEMO_SECONDS && position < cabin) {
            if (position < cut) cue_mix(CUE_ARRIVAL, position, buf, 240);
            int skip = position < cut ? cut-position : 0;
            if (skip < 240) cue_mix(CUE_LIGHT_UP, position+skip-cut, buf+skip, 240-skip);
        }
        const int door = (walk ? LEAVE_AT : 269) * 24000 / DEMO_FPS;
        if (walk && position >= RETURN_AT * 24000 / DEMO_FPS) {
            cue_mix(CUE_HOME, position - RETURN_AT * 24000 / DEMO_FPS, buf, 240);
        } else if ((walk || seconds == DEMO_SECONDS) && position + 240 > door) {
            int skip = position < door ? door - position : 0;
            cue_mix(CUE_OUTSIDE, position + skip - door, buf + skip, 240 - skip);
        }
        size_t n = samples-position < 240 ? samples-position : 240;
        CHECK(fwrite(buf, sizeof *buf, n, stdout) == n);
    }
    CHECK(fflush(stdout) == 0);
}

static void demo_gesture(int frame, int start, int x, int y)
{
    if (frame == start) {
        finger.point = (lv_point_t){x, y};
        finger.state = LV_INDEV_STATE_PRESSED;
    } else if (frame == start + 4) {
        finger.state = LV_INDEV_STATE_RELEASED;
    }
}

// Exercise the same direct touch controls as the user, then clear the HUD.
static void festival_movie(FILE *stream)
{
    apply("home", 0);
    apply("lights", 1);
    apply("fire", 0);
    apply("music", MUSIC_BOX);
    for (int f = 0; f < FESTIVAL_SECONDS * RIVER_FPS; ++f) {
        demo_gesture(f, 12, 430, 40);   // Settings
        demo_gesture(f, 34, 145, 332);  // Visit Jiangnan
        demo_gesture(f, 94, 307, 416);  // Dim the lanterns
        demo_gesture(f, 155, 307, 416); // Light them again
        demo_gesture(f, 200, 106, 163); // Tap the hanging lantern
        demo_gesture(f, 241, 128, 235); // Pick the heart
        demo_gesture(f, 299, 230, 238); // Hide controls
        advance(river_ms(f+1)-river_ms(f));
        if (ui.redraw) render_panel();
        render_frame();
        if (f >= 45) CHECK(ui.room.scene == JIANGNAN && !ui.room.fire);
        if (f == 120) CHECK(!ui.room.lights);
        if (f == 170) CHECK(ui.room.lights);
        if (f == 210) CHECK(ui.panel_type == PATTERNS);
        if (f == 250) CHECK(ui.room.pattern == 1 && ui.panel_type == CLOSED);
        if (f == 310) CHECK(lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN));
        lv_refr_now(display);
        CHECK(fwrite(canvas, sizeof canvas, 1, stream) == 1);
    }
    CHECK(fclose(stream) == 0);
    CHECK(video_present(&ui.room, MOON_FRAME) == ESP_OK);
    capture("jiangnan-full");
}

static void demo(FILE *stream, bool walk)
{
    int local = 0;
    int shown[5] = {0};
    if (walk) apply("home", 0);
    int seconds = walk ? WALK_SECONDS : DEMO_SECONDS;
    for (int frame = 0; frame < seconds * DEMO_FPS; ++frame) {
        // Use actual LVGL input rather than substituting screenshots between scenes.
        if (walk) {
            demo_gesture(frame, LEAVE_AT - 4, 380, 420);
            demo_gesture(frame, RETURN_AT - 4, 240, 240);
        } else {
            demo_gesture(frame, 20, 220, 235);   // Hide the dock during the opening
            demo_gesture(frame, 106, 220, 235);
            demo_gesture(frame, 207, 165, 420);  // Open the pattern picker
            demo_gesture(frame, 235, 128, 235);  // Choose the heart
            demo_gesture(frame, 265, 380, 420);  // Leave the cabin
        }
        int scene = ui.room.scene;
        if (frame) {
            // Match the firmware's floor(elapsed * 18 / 1000), without drifting
            // after a scene change resets its local millisecond clock.
            advance(frame_ms(local + 1) - frame_ms(local));
            ++local;
        }
        if (ui.room.scene != scene) local = 0;
        if (ui.redraw) render_panel();
        render_frame();
        CHECK(ui.video);
        CHECK(ui.last_frame == local % scene_frames(ui.room.scene));
        if (walk) {
            CHECK(ui.room.scene == (frame >= LEAVE_AT && frame < RETURN_AT ? OUTSIDE : CABIN));
        } else {
            if (frame == 220) CHECK(ui.panel_type == PATTERNS);
            if (frame == 250) CHECK(ui.room.pattern == 1 && ui.panel_type == CLOSED);
        }
        lv_refr_now(display);
        CHECK(fwrite(canvas, sizeof canvas, 1, stream) == 1);
        ++shown[ui.room.scene];
    }
    if (!walk) {
        CHECK(shown[ARRIVAL] == 95 && shown[LIGHT_UP] == 91 && shown[CABIN] == 83);
        CHECK(shown[OUTSIDE] == 199 && shown[FIREWORKS] == 90);
    }
    CHECK(fclose(stream) == 0);
}

#ifdef MS_THEATRE_DIAGNOSTICS
#include "performance.h"
#endif
#include "test_cloud.h"

static void test_wish_lantern(void)
{
    apply("home", 0);
    show_panel(CLOSED);
    visibility(ui.toast, false);
    advance(80);
    CHECK(!host_online && !lv_obj_has_flag(ui.wish_button, LV_OBJ_FLAG_HIDDEN));
    CHECK(lv_obj_get_height(ui.wish_button) >= 48 && lv_obj_get_y(ui.wish_button) >= 310);
    tap(240, 345);
    CHECK(ui.trail == PICK_ART && ui.panel_type == PATTERNS);
    tap(410, 175);
    CHECK(ui.trail == FREE_PLAY && ui.room.scene == CABIN);
    for (int attempt = 0; attempt < 2; ++attempt) {
        tap(240, 345);
        tap(128, 235);
        CHECK(ui.room.scene == OUTSIDE && ui.trail == SNOW_WALK && ui.room.pattern == 1);
        advance(11100);
        CHECK(ui.room.scene == FIREWORKS && ui.trail == SEE_FIREWORKS);
        capture("wish-sky");
        advance(2300);
        tap(240, 230);
        CHECK(lv_obj_has_flag(ui.wish_button, LV_OBJ_FLAG_HIDDEN));
        tap(240, 230);
        CHECK(!lv_obj_has_flag(ui.wish_button, LV_OBJ_FLAG_HIDDEN));
        int previous = ui.room.lights;
        tap(240, 345);
        CHECK(ui.room.scene == JIANGNAN && ui.trail == LIGHT_WISH && !ui.room.lights);
        CHECK(ui.room.pattern == 1);
        if (!attempt) {
            drag(360, 235, 145, 235);
            CHECK(ui.room.scene == ARRIVAL && ui.trail == FREE_PLAY && ui.room.lights == previous);
            apply("home", 0);
            advance(80);
            continue;
        }
        capture("wish-dark");
        tap(173, 416);
        tap(73, 235);
        CHECK(ui.room.pattern == 0 && ui.trail == LIGHT_WISH && !ui.room.lights);
        tap(106, 163);
        tap(128, 235);
        CHECK(ui.room.pattern == 1 && ui.trail == LIGHT_WISH && !ui.room.lights);
        tap(240, 345);
        CHECK(ui.trail == FREE_PLAY && ui.room.lights && ui.room.pattern == 1);
        CHECK(!ui.busy && !ui.recording && !cloud.queued);
        CHECK(strstr(lv_label_get_text(ui.toast), "心愿灯亮了"));
        capture("wish-lit");
        tap(380, 420);
        CHECK(ui.room.scene == CABIN && !lv_obj_has_flag(ui.wish_button, LV_OBJ_FLAG_HIDDEN));
    }
    visibility(ui.toast, false);
    puts("LVGL wish passed: offline route, cancel, wake, pattern, dim, swipe, retry and home");
}

static void test_reader(void)
{
    const response letter = {.answer.text =
        "江南落雪的夜里，石桥下漂来一盏小小的鱼灯。小猫伸出爪子，轻轻拨开了水面上那片薄冰。"
        "鱼灯里藏着一张纸条，上面画着一座红房子。圣诞老人循着月光，和小猫一起把它送到窗前。"
        "睡眼惺忪的小女孩推开窗，看见一条金色的小鱼，在屋檐的雪花间游来游去。"
        "她许下心愿，愿每一个赶路的人，都能看见家里的灯。"};
    ui.busy = true;
    ui.stop_speech = ui.dismissed = false;
    host_send(ui.replies, &letter);
    advance(90);
    CHECK(ui.panel_type == READER && ui.reading_action);
    lv_obj_t *box = lv_obj_get_child(ui.panel, 3);
    CHECK(!strcmp(lv_label_get_text(lv_obj_get_child(box, 0)), letter.answer.text));
    CHECK(lv_obj_get_scroll_bottom(box) > 0);
    capture("story");
    drag(250, 331, 250, 228);
    CHECK(ui.panel_type == READER && lv_obj_get_scroll_y(box) > 0 && !ui.stop_speech);
    tap(240, 410);
    CHECK(ui.stop_speech && ui.panel_type == READER);
    host_send(ui.replies, &(response){.finished = true});
    advance(100);
    CHECK(!ui.busy && ui.panel_type == READER && !strcmp(lv_label_get_text(ui.reading_action), "收好来信"));
    tap(240, 410);
    CHECK(ui.panel_type == CLOSED && !ui.letter[0] && !ui.reading_action);
    puts("LVGL reader passed: full text, scrolling, stop, retained reply and dismissal");
}

static void test_opening(void)
{
    int offset, volume = ui.room.volume, song = ui.room.music;
    apply("play", 0);
    apply("replay", 0);
    CHECK(next_cue_block(&offset) == CUE_ARRIVAL && offset == 0);
    apply("replay", 0); // Restart even if already on the first frame.
    CHECK(next_cue_block(&offset) == CUE_ARRIVAL && offset == 0);
    sound_drag(true);
    CHECK(!next_cue_block(&offset) && offset == BLOCK);
    sound_drag(false);
    CHECK(next_cue_block(&offset) == CUE_ARRIVAL && offset == BLOCK);
    while (next_cue_block(&offset)) CHECK(offset < cue_length(CUE_ARRIVAL));
    CHECK(audio.opening && !audio.cue);
    apply("next", 0);
    CHECK(next_cue_block(&offset) == CUE_LIGHT_UP && !offset);
    apply("next", 0);
    CHECK(!audio.opening && !audio.cue && !audio.playing && audio.music == song);
    apply("replay", 0);
    apply("swipe", 1);
    CHECK(ui.room.scene == LIGHT_UP && !audio.opening && !audio.cue);
    apply("swipe", -1);
    CHECK(!audio.opening && !audio.cue);
    apply("replay", 0);
    apply("volume", 0);
    apply("volume", volume);
    apply("next", 0);
    CHECK(!audio.opening && !audio.cue);
    apply("replay", 0);
    CHECK(sound_begin() == ESP_OK && !audio.opening && !audio.cue);
    sound_cancel();
    audio_wait(1);
    apply("next", 0);
    CHECK(!audio.cue && audio.mode == IDLE);
    apply("replay", 0);
    apply("music", song);
    CHECK(audio.playing && !audio.opening && !audio.cue);
    apply("replay", 0);
    CHECK(audio.playing && !audio.cue);
    apply("play", 0);
    apply("next", 0);
    CHECK(!audio.playing && !audio.cue);
    apply("home", 0);
    puts("LVGL opening passed: restart, pause, ending, skipped cut, mute, microphone and selected track");
}

static void test_cue_transitions(void)
{
    int level = ui.room.volume, offset = 0;
    apply("play", 0);
    apply("volume", 45);
    apply("home", 0);
    show_controls(true);
    advance(80);
    tap(380, 420);
    CHECK(ui.room.scene == OUTSIDE && !audio.playing && audio.mode == IDLE);
    CHECK(next_cue_block(&offset) == CUE_OUTSIDE && !offset);
    slide_to(255);
    slide_to(196);
    CHECK(audio.dragging && next_cue_block(&offset) == CUE_NONE && offset == BLOCK);
    finger.state = LV_INDEV_STATE_RELEASED;
    advance(50);
    advance(210);
    CHECK(!audio.dragging && next_cue_block(&offset) == CUE_OUTSIDE && offset == BLOCK);
    apply("volume", 0);
    apply("volume", 45);
    CHECK(!audio.cue && !audio.playing);
    apply("home", 0);
    CHECK(audio.cue == CUE_HOME);
    CHECK(sound_begin() == ESP_OK && !audio.cue);
    apply("outside", 0);
    sound_cancel();
    audio_wait(1);
    CHECK(!audio.cue && audio.mode == IDLE);
    drag(105, 220, 384, 220);
    CHECK(ui.room.scene == CABIN && !audio.dragging && audio.cue == CUE_HOME);
    drag(384, 220, 105, 220);
    CHECK(!audio.dragging && audio.cue == CUE_OUTSIDE);
    apply("fireworks", 0);
    CHECK(!audio.cue);
    apply("play", 1);
    apply("volume", level);
    puts("LVGL cues passed: paused music, preview, rollback, mute, recording, swipe and departure");
}

#include "test_pipeline.h"

static void test_expansion(void)
{
    enum { N = 480 * 480 };
    uint16_t *frame = malloc((N + 2) * sizeof(*frame));
    CHECK(frame);
    frame[0] = 0xa55a;
    frame[N+1] = 0x5aa5;
    for (unsigned y = 0; y < 320; ++y)
        for (unsigned x = 0; x < 320; ++x)
            frame[1 + y*320 + x] = (uint16_t)(y*997 + x*73);
    expand_rgb565(frame + 1);
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 480; ++x) {
            unsigned v = (2*y + 1)/3, u = (2*x + 1)/3;
            CHECK(frame[1 + y*480 + x] == (uint16_t)(v*997 + u*73));
        }
    CHECK(frame[0] == 0xa55a && frame[N+1] == 0x5aa5);
    free(frame);
    puts("RGB565 expansion passed: 230400 samples, overlapping rows, guards");
}

int main(int argc, char **argv)
{
    FILE *stream = NULL;
    bool opening_only = argc == 2 && !strcmp(argv[1], "--opening-audio");
    if (argc == 2 && (opening_only || !strcmp(argv[1], "--demo-audio") || !strcmp(argv[1], "--walk-audio"))) {
        soundtrack(!strcmp(argv[1], "--walk-audio") ? WALK_SECONDS : DEMO_SECONDS, opening_only);
        return 0;
    }
    bool perf = argc == 2 && !strcmp(argv[1], "--perf");
    bool controls = argc == 2 && !strcmp(argv[1], "--controls");
    bool compact = argc == 2 && !strcmp(argv[1], "--compact");
    bool swipe = argc == 2 && !strcmp(argv[1], "--swipe");
    bool walk = argc == 2 && !strcmp(argv[1], "--walk");
    bool flight = argc == 2 && !strcmp(argv[1], "--flight");
    bool festival = argc == 2 && !strcmp(argv[1], "--jiangnan");
    if (argc == 2 && !strcmp(argv[1], "--jiangnan-audio")) {
        soundtrack(FESTIVAL_SECONDS, false);
        return 0;
    }
    if (swipe || flight || walk || festival || (argc == 2 && !strcmp(argv[1], "--demo"))) {
        // Keep any library diagnostics out of the raw RGB565 stream.
        stream = fdopen(dup(STDOUT_FILENO), "wb");
        CHECK(stream && dup2(STDERR_FILENO, STDOUT_FILENO) >= 0);
    } else if (argc != 1 && !perf && !compact && !controls) {
        fprintf(stderr, "Usage: preview [--demo | --demo-audio | --opening-audio | --walk | --walk-audio | --flight | --jiangnan | --jiangnan-audio | --swipe | --perf | --compact | --controls]\n");
        return 2;
    }
    media = fopen("artifacts/media/snow.bin", "rb");
    CHECK(media);
    FILE *background = fopen("artifacts/media/jiangnan.rgb565", "rb");
    CHECK(background && fread(jiangnan_bg, sizeof jiangnan_bg, 1, background) == 1);
    CHECK(fgetc(background) == EOF && !ferror(background) && fclose(background) == 0);
    lv_init();
    display = lv_display_create(480, 480);
    lv_display_set_buffers(display, render_buffer, NULL, sizeof render_buffer, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, flush);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_touch);
    if (compact) reject_output_number = 2;
    app_main();
    CHECK(ui.video && player.decoded_bytes == 320*320*2);
#ifdef MS_RIVER_PROBE
    for (int ms = 0; ms < 237000; ++ms) advance(1);
    CHECK(probe.phase == PROBE_DONE && !meter.label && !probe.previous);
    CHECK(probe.frame.count > 740 && probe.lake.count >= 295 && probe.bridge.count >= 420);
    CHECK(probe.lake.peak <= 101 && probe.bridge.peak <= 101);
    CHECK(probe.transfers > 730 && !probe.unaligned && probe.samples > 50000 && !probe.mismatches);
    fclose(media);
    return 0;
#endif
    for (int i = 0; i < 2; ++i) {
        const lv_image_dsc_t *pic = &player.picture[i];
        unsigned side = compact ? 320 : 480;
        CHECK(pic->data == player.pixels[i] && pic->header.w == side && pic->header.h == side);
        CHECK(pic->header.stride == side*2 && pic->data_size == side*side*2);
    }
    if (compact) {
        CHECK(!pipeline.partial && !pipeline.enabled);
        advance(80);
        test_slide_motion();
        test_video_recovery();
        fclose(media);
        return 0;
    }
    if (perf) {
#ifdef MS_THEATRE_DIAGNOSTICS
        measure_performance();
        fclose(media);
        return 0;
#else
        return 2;
#endif
    }
    if (stream) {
        if (swipe) swipe_movie(stream);
        else if (flight) flight_movie(stream);
        else if (festival) festival_movie(stream);
        else demo(stream, walk);
        fclose(media);
        return 0;
    }
    if (controls) {
        test_controls();
        fclose(media);
        return 0;
    }
    test_plaque();
    test_expansion();
    advance(80);
#ifdef MS_SESSION_USB
    test_session_panel();
    fclose(media);
    return 0;
#endif
    capture("arrival");
    CHECK(audio.opening && audio.cue == CUE_ARRIVAL && !audio.playing);
    test_countdown();
    advance(5400);
    CHECK(ui.room.scene == LIGHT_UP && audio.cue == CUE_LIGHT_UP);
    advance(5200);
    CHECK(ui.room.scene == CABIN && !audio.cue && !audio.opening);
    capture("cabin");
    uint16_t fire = canvas[304][85];

    tap(305, 420);
    CHECK(ui.panel_type == LIGHTS);
    tap(240, 240);
    CHECK(!ui.room.fire);
    capture("lights");
    tap(238, 410);
    CHECK(ui.room.brightness > 40 && ui.room.brightness < 75);
    tap(410, 175);
    CHECK(ui.panel_type == CLOSED);
    capture("cooled");
    CHECK(fire != canvas[304][85]);

    tap(95, 115);
    CHECK(ui.panel_type == PATTERNS);
    capture("motifs");
    tap(128, 235);
    CHECK(ui.room.pattern == 1 && ui.panel_type == CLOSED);
    tap(93, 420);
    CHECK(ui.panel_type == MUSIC);
    tap(315, 308);
    CHECK(ui.room.music == 3 && ui.room.playing);
    capture("player");
    tap(340, 410);
    CHECK(ui.room.volume >= 70 && ui.room.volume <= 85);
    tap(410, 175);

    tap(430, 40);
    CHECK(ui.panel_type == SETTINGS);
    CHECK(!strstr(lv_label_get_text(ui.key_hint), "USB"));
#ifndef MS_THEATRE_DIAGNOSTICS
    test_daily_settings();
#endif
    capture("settings");
    tap(130, 390);
    CHECK(ui.panel_type == WEATHER);
    capture("weather");
    tap(410, 175);
    tap(240, 420);
    CHECK(ui.panel_type == LETTER);
    CHECK(!strcmp(lv_label_get_text(lv_obj_get_child(ui.panel, 0)), "圣诞信箱"));
    capture("letter");
    tap(240, 280);
    CHECK(!ui.busy && strstr(lv_label_get_text(ui.toast), "离线"));
    capture("offline");
    tap(410, 175);
    advance(4700);

    tap(380, 420);
    CHECK(ui.room.scene == OUTSIDE);
    advance(6000);
    capture("outside");
    advance(5300);
    CHECK(ui.room.scene == FIREWORKS);
    advance(1500);
    capture("fireworks");
    advance(3450);
    CHECK(ui.room.scene == FIREWORKS);
    advance(100);
    CHECK(ui.room.scene == CABIN && audio.cue == CUE_HOME);
    apply("fireworks", 0);
    advance(200);
    tap(240, 415);
    CHECK(ui.room.scene == CABIN);
    apply("fireworks", 0);
    advance(4200);
    drag(365, 242, 90, 242);
    advance(1000);
    CHECK(ui.room.scene == JIANGNAN);
    apply("home", 0);
    puts("Fireworks passed: one 5s clip, early return, swipe and stale end");
    host_ai_down = true;
    advance(60);
    host_ai_down = false;
    advance(60);
    CHECK(ui.room.scene == ARRIVAL);
    host_ai_down = true;
    advance(60);
    advance(520);
    host_ai_down = false;
    advance(60);
    CHECK(!ui.recording && !ui.busy && !lv_obj_has_flag(ui.toast, LV_OBJ_FLAG_HIDDEN));
    CHECK(strstr(lv_label_get_text(ui.toast), "离线"));

    int frames = 0;
    for (int scene = ARRIVAL; scene <= FIREWORKS; ++scene) {
        apply("scene", scene);
        for (int i = 0; i < scene_frames(scene); ++i) {
            CHECK(video_present(&ui.room, i) == ESP_OK);
            ++frames;
        }
    }
    CHECK(frames == 547);
    test_festival();
    test_swipes();
    test_opening();
    test_cue_transitions();
    test_cloud();
    test_wish_lantern();
    test_reader();
    test_video_recovery();
#ifdef MS_THEATRE_DIAGNOSTICS
    test_meter();
#endif
    test_pipeline();
    fclose(media);
    puts("LVGL host passed: touch, offline fallback, short and long AI presses, 5 scenes, 547 frames");
    return 0;
}
