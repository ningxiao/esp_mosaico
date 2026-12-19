#include "bsp/esp_mosaico.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "iris_ota_support.h"
#include "ms_direct.h"
#ifdef MS_SESSION_USB
#include "ms_session_usb.h"
#endif
#include "ms_keypad.h"
#include "ms_ui.h"
#include "nvs_flash.h"
#include "sound.h"
#include "video.h"
#include "jiangnan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef MS_THEATRE_DIAGNOSTICS
#ifdef MS_RIVER_PROBE
static void probe_complete(uint32_t now);
static void probe_flush(lv_event_t *event);
#endif
#include "playback_meter.h"
static inline bool meter_visible(void) { return meter.label != NULL; }
#else
static inline bool meter_visible(void) { return false; }
static inline void meter_restart(void) {}
#endif

static const char *TAG = "christmas";
static void start_theater(bool has_audio);

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    esp_err_t nvs = nvs_flash_init();
#ifdef MS_DEVICE_VAULT
    ms_direct_init_vault();
#endif
#ifdef MS_SESSION_USB
    if (nvs == ESP_OK) ms_session_usb_register();
#endif
    // Keep Recovery reachable even on display, configuration or resource failure.
    iris_ota_support_start();
    if (nvs == ESP_OK) {
        esp_err_t wifi = ms_direct_start();
        if (wifi != ESP_OK) ESP_LOGW(TAG, "Wi-Fi offline: %s", esp_err_to_name(wifi));
    } else {
        ESP_LOGW(TAG, "NVS unavailable, offline mode");
    }
    bsp_display_config_t cfg = BSP_DISPLAY_DEFAULT_CONFIG();
    cfg.task_stack_size = 12288;
    if (!bsp_display_start_with_config(&cfg)) {
        ESP_LOGE(TAG, "Display unavailable");
        return;
    }
    bool audio_ok = sound_init() == ESP_OK;
    if (!bsp_display_lock(-1)) return;
    start_theater(audio_ok);
    bsp_display_unlock();
}

LV_FONT_DECLARE(snow_han);
LV_FONT_DECLARE(snow_hud);
extern const char license[] asm("_binary_font_license_txt_start");

enum { GOLD = 0xffd18c, MILK = 0xfff1dc, INK = 0x271a15, WOOD = 0x4a3326 };
typedef enum {
    CLOSED, MUSIC, PATTERNS, LIGHTS, LETTER, SETTINGS, WEATHER, LICENSE, READER,
} panel_type;
typedef enum {
    OPEN, HOME, OUTDOOR, VISIT_JIANGNAN, SONG, SPRITE, TOGGLE_FIRE, TOGGLE_LIGHTS,
#ifdef MS_THEATRE_DIAGNOSTICS
    TOGGLE_METER,
#endif
    TOGGLE_NARRATION, CREDENTIALS, ASK_STORY, ASK_WISH, ASK_FIREWORKS, CITY, REPLAY, DISMISS,
    SEND_LANTERN, END_READING,
} control;
typedef enum { SPEECH, STORY, WISH, FESTIVAL, FORECAST } request_type;
typedef struct { request_type kind; int city, scene; } request;
typedef struct {
    esp_err_t error;
    ms_direct_reply_t answer;
    bool finished;
} response;

static const struct {
    const char *name;
    double lat, lon;
} cities[] = {
    {"北京", 39.90, 116.41}, {"上海", 31.23, 121.47},
    {"广州", 23.13, 113.26}, {"深圳", 22.54, 114.06},
    {"杭州", 30.27, 120.16}, {"成都", 30.57, 104.07},
};
static const char *songs[] = {"铃儿响叮当", "祝你圣诞快乐", "装饰大厅", "平安夜"};
static const char *const places[] = {"雪夜门前", "亮灯的木屋", "壁炉旁", "雪人身边", "烟花广场", "江南灯会"};

typedef enum { FREE_PLAY, PICK_ART, SNOW_WALK, SEE_FIREWORKS, LIGHT_WISH } journey;

static struct {
    theater room;
    lv_obj_t *screen, *dock, *top, *time, *panel, *toast, *back;
    lv_obj_t *outside, *home, *lights, *lantern, *mic, *wifi;
    lv_obj_t *holiday, *countdown, *remaining, *wish_button, *reading_action;
    journey trail;
    bool restore_lights;
    char letter[sizeof(((ms_direct_reply_t *)0)->text)];
    lv_obj_t *network_label, *key_hint, *key_action;
    lv_image_dsc_t motif[28];
    lv_font_t font, hud;
    uint32_t scene_start, interaction, toast_start, toast_ms, status, record_start;
    int last_frame, last_scene;
    lv_timer_t *film;
    struct {
        int scene, frame;
        uint32_t scene_start, at, reported_at;
        bool active, persistent, reported;
    } video_error;
    panel_type panel_type;
    struct {
        lv_point_t start;
        int scene;
        panel_type panel;
        bool held, dragged;
    } touch;
    struct {
        int direction, offset, goal;
        uint32_t paused, start, duration;
    } slide;
    QueueHandle_t requests, replies;
    bool redraw, decor_dirty, video, audio, gpio, busy, recording, on_glass;
    bool narration;
    atomic_bool dismissed, stop_speech;
} ui;

static void show_panel(panel_type panel);
static bool credentials_open(void);
static void click(lv_event_t *event);
static void touch_voice(lv_event_t *event);

static void visibility(lv_obj_t *obj, bool visible)
{
    if (visible) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void show_controls(bool visible)
{
    visible = visible && ui.panel_type == CLOSED;
    bool away = ui.room.scene == OUTSIDE || ui.room.scene == FIREWORKS;
    bool festival = ui.room.scene == JIANGNAN;
    visibility(ui.dock, visible && !away);
    visibility(ui.back, visible && away);
    visibility(ui.top, visible);
    visibility(ui.holiday, visible);
    visibility(ui.lights, !festival);
    visibility(ui.outside, !festival);
    // Keep the return button in place while the wish owns the light switch.
    bool awaiting_light = ui.trail == LIGHT_WISH;
    visibility(ui.lantern, festival && !awaiting_light);
    visibility(ui.home, festival);
    const uint32_t tint = festival ? MS_UI_COLOR_RIVER : MS_UI_COLOR_HUD;
    lv_obj_t *pills[] = {ui.top, ui.holiday};
    for (size_t i = 0; i < sizeof pills / sizeof *pills; ++i) {
        lv_obj_set_style_bg_color(pills[i], lv_color_hex(tint), 0);
        lv_obj_set_style_bg_opa(pills[i], festival ? 226 : 211, 0);
    }
    bool invite = ui.room.scene == CABIN || ui.trail == SEE_FIREWORKS || ui.trail == LIGHT_WISH;
    if (visible && invite) {
        ms_ui_set_title(ui.wish_button, ui.trail == SEE_FIREWORKS ? "去江南放灯" :
                        ui.trail == LIGHT_WISH ? "点亮心愿灯" : "送一盏心愿灯");
        lv_obj_set_y(ui.wish_button, meter_visible() ? 244 :
                     MS_UI_SIZE_SCREEN - MS_UI_SIZE_JOURNEY - MS_UI_SIZE_BUTTON);
    }
    visibility(ui.wish_button, visible && invite);
    ui.interaction = lv_tick_get();
}

static void toast(const char *message, uint32_t ms)
{
    lv_label_set_text(ui.toast, message);
    if (ui.room.scene == JIANGNAN && ui.panel_type == CLOSED && !meter_visible() &&
        ui.trail != LIGHT_WISH) lv_obj_align(ui.toast, LV_ALIGN_BOTTOM_MID, 0, -105);
    else lv_obj_align(ui.toast, LV_ALIGN_TOP_MID, 0, 77);
    ui.toast_start = lv_tick_get();
    ui.toast_ms = ms;
    visibility(ui.toast, true);
    lv_obj_move_foreground(ui.toast);
}

static void release_slide(bool commit)
{
    if (!ui.slide.direction) return;
    video_finish_slide(commit);
    // A committed swipe replaces the cue and releases the pause atomically
    // in sound_update(). Resume here only when returning to the old scene.
    if (ui.audio && !commit) sound_drag(false);
    // A return should continue the outgoing movie from its frozen position.
    ui.scene_start += lv_tick_elaps(ui.slide.paused);
    meter_restart();
    ui.slide.direction = 0;
    ui.slide.duration = 0;
    ui.touch.held = false;
    ui.touch.dragged = true;
}

static void apply(const char *command, int value)
{
    int old_scene = ui.room.scene;
    int fire = ui.room.fire, lights = ui.room.lights, pattern = ui.room.pattern;
    if (!theater_apply(&ui.room, command, value)) return;
    // The route is optional. Only the snowman's automatic cut carries the
    // wish through a scene change. Swiping, replaying or going home exits.
    bool delivered = ui.trail == LIGHT_WISH && !strcmp(command, "lights") && ui.room.lights;
    if (delivered) ui.trail = FREE_PLAY;
    if (ui.room.scene != old_scene || !strcmp(command, "replay")) {
        if (ui.trail == LIGHT_WISH) theater_apply(&ui.room, "lights", ui.restore_lights);
        if (ui.trail == SNOW_WALK && !ui.busy) visibility(ui.toast, false);
        ui.trail = ui.trail == SNOW_WALK && !strcmp(command, "next") &&
                   ui.room.scene == FIREWORKS ? SEE_FIREWORKS : FREE_PLAY;
    }
    // An external action (e.g. AI button replay) takes priority over a gesture.
    release_slide(false);
    if ((ui.room.scene == CABIN || ui.room.scene == JIANGNAN) &&
        (lights != ui.room.lights || pattern != ui.room.pattern ||
         (ui.room.scene == CABIN && fire != ui.room.fire))) ui.decor_dirty = true;
    if (ui.room.scene == JIANGNAN && (old_scene != JIANGNAN || !strcmp(command, "lights"))) {
        lv_obj_set_style_image_opa(lv_obj_get_child(ui.lantern, 0),
                                   ui.room.lights ? LV_OPA_COVER : LV_OPA_60, 0);
    }
    if (!strcmp(command, "brightness")) bsp_display_brightness_set(ui.room.brightness);
    if (ui.busy && !ui.room.volume) ui.stop_speech = true;
    if (ui.room.scene != old_scene || !strcmp(command, "replay")) {
        ui.touch.held = false;
        ui.touch.dragged = true;
        ui.decor_dirty = false;
        ui.last_frame = -1;
        ui.scene_start = lv_tick_get();
        meter_restart();
        if (ui.film) {
            lv_timer_set_period(ui.film, ui.room.scene == JIANGNAN ? 34 : 56);
            lv_timer_reset(ui.film);
        }
        show_controls(true);
    }
    if (ui.audio) sound_update(&ui.room, old_scene, command);
    if (delivered) {
        show_controls(true);
        toast("你的心愿灯亮了！\n愿这盏灯，照亮你回家的路。", 4900);
    }
}

static void cloud_task(void *arg)
{
    (void)arg;
    request job;
    while (xQueueReceive(ui.requests, &job, portMAX_DELAY) == pdTRUE) {
        response result = {0};
        ms_direct_reply_t *reply = &result.answer;
        if (ui.dismissed) {
            result.error = ESP_ERR_INVALID_STATE;
        } else if (job.kind == FORECAST) {
            ms_direct_weather_t info;
            result.error = ms_direct_weather(cities[job.city].lat, cities[job.city].lon, &info);
            if (result.error == ESP_OK) {
                const char *sky = info.code == 0 ? "晴" : info.code <= 3 ? "多云" :
                    info.code <= 48 ? "雾" : (info.code >= 71 && info.code <= 77) ||
                    info.code == 85 || info.code == 86 ? "雪" : info.code >= 95 ? "雷雨" : "雨";
                snprintf(reply->text, sizeof reply->text, "%s   %.1f °C   %s  /  %s",
                         cities[job.city].name, info.celsius, sky, info.day ? "白天" : "夜晚");
            }
        } else {
            char spoken[512] = {0};
            const char *prompt = job.kind == WISH ? "请送我一句温暖的圣诞祝福" :
                                 "带我去雪夜看烟花";
            if (job.kind == STORY) {
                snprintf(spoken, sizeof spoken,
                         "请讲一个发生在%s的完整圣诞故事，110至145字，结尾温暖。只讲故事，不操作设备。",
                         places[job.scene]);
                prompt = spoken;
            } else if (job.kind == SPEECH) {
                result.error = sound_transcribe(spoken, sizeof spoken);
                prompt = spoken;
            }
            if (!ui.dismissed && result.error == ESP_OK) result.error = ms_direct_chat(prompt, reply);
            if (job.kind == STORY) reply->action[0] = 0;
            memset(spoken, 0, sizeof spoken);
        }
        // The worker can reach the synthesizer before the UI applies a mute command.
        bool mute = !strcmp(reply->action, "volume") && reply->value == 0;
        bool speak = job.kind != FORECAST && !ui.stop_speech && !mute &&
                     result.error == ESP_OK && reply->text[0];
        result.finished = !speak;
        // A terminal response immediately permits another recording on the UI core.
        if (!speak && job.kind == SPEECH) sound_cancel();
        xQueueSend(ui.replies, &result, portMAX_DELAY);
        if (speak) {
            esp_err_t playback = sound_speak(reply->text, &ui.stop_speech);
            if (playback != ESP_OK) sound_cancel();
            // The text is already queued. A TTS failure must not replace it.
            result = (response){.finished = true};
            xQueueSend(ui.replies, &result, portMAX_DELAY);
        }
    }
}

static void update_cloud(void)
{
    response msg;
    if (!ui.busy || !ui.replies) return;
    while (xQueueReceive(ui.replies, &msg, 0) == pdTRUE) {
        if (!ui.dismissed) {
            if (msg.error != ESP_OK) {
                ESP_LOGW(TAG, "Service unavailable: %s", esp_err_to_name(msg.error));
                toast("服务暂不可用，请稍后重试。可继续手动操作", 3500);
            } else if (*msg.answer.text) {
                const char *cmd = msg.answer.action;
                if (ui.room.scene != JIANGNAN &&
                    (!strcmp(cmd, "lights") || !strcmp(cmd, "fire") || !strcmp(cmd, "pattern")))
                    apply("home", 0);
                if (*cmd) apply(cmd, msg.answer.value);
                lv_point_t bounds;
                lv_text_get_size(&bounds, msg.answer.text, &ui.font, 0, 0, 380, LV_TEXT_FLAG_NONE);
                if (bounds.y > 2 * ui.font.line_height) {
                    snprintf(ui.letter, sizeof ui.letter, "%s", msg.answer.text);
                    visibility(ui.toast, false);
                    show_panel(READER);
                } else toast(msg.answer.text, 10000);
            }
        }
        if (msg.finished) {
            ui.busy = false;
            if (ui.panel_type == READER && ui.reading_action)
                lv_label_set_text_static(ui.reading_action, "收好来信");
        }
    }
}

static bool ready(bool key)
{
    if (ui.busy) {
        toast("请等待当前请求结束", 1800);
    } else if (!ui.requests) {
        toast("网络服务未启动", 3000);
    } else if (!ms_direct_online()) {
        toast("离线模式，请在 Vibe Mode 设置 Wi-Fi", 4500);
    } else if (key && !ms_direct_has_key()) {
        show_panel(SETTINGS);
#ifdef MS_DEVICE_VAULT
        if (ms_direct_saved()) toast("请先解锁智谱", 2000);
        else
#endif
        toast("先输入你的智谱 API Key", 2800);
    } else if (time(NULL) < 1704067200 || (key && !ms_direct_ready())) {
        toast("正在同步时间，请稍后重试", 3000);
    } else {
        return true;
    }
    return false;
}

static void submit(request_type kind, int city)
{
    if (kind != SPEECH && !ready(kind != FORECAST)) return;
    request job = {.kind = kind, .city = city, .scene = ui.room.scene};
    // Only a new request can re-enable speech. Unmuting while waiting must
    // never revive a late reply. Publish both flags before queuing the job.
    ui.stop_speech = !ui.narration || !ui.audio || !ui.room.volume;
    ui.dismissed = false;
    ui.busy = true;
    if (xQueueSend(ui.requests, &job, 0) != pdTRUE) {
        ui.busy = false;
        if (kind == SPEECH) sound_cancel();
        toast("请稍后重试", 2000);
        return;
    }
    show_panel(CLOSED);
    toast(kind == FORECAST ? "正在查询天气..." : "正在等待圣诞来信...", 0);
}

static void begin_voice(bool on_glass)
{
    if (ui.recording || credentials_open() || !ready(true)) return;
    if (!ui.audio || sound_begin() != ESP_OK) {
        toast("麦克风不可用", 2500);
        return;
    }
    ui.on_glass = on_glass;
    release_slide(false);
    ui.recording = true;
    ms_ui_recording(ui.mic, true);
    ui.record_start = lv_tick_get();
    show_controls(true);
    toast("正在听，松开发送到智谱  /  最长 15 秒", 0);
}

static void end_voice(void)
{
    if (!ui.recording) return;
    ui.recording = false;
    ms_ui_recording(ui.mic, false);
    sound_end();
    submit(SPEECH, 0);
}

static void touch_voice(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_LONG_PRESSED) begin_voice(true);
    if (!ui.recording || !ui.on_glass) return;
    if (code == LV_EVENT_RELEASED) end_voice();
    else if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
        ui.recording = false;
        ms_ui_recording(ui.mic, false);
        sound_cancel();
        visibility(ui.toast, false);
    }
}

static void poll_button(void)
{
    static bool last, hold;
    static uint32_t down;
    if (!ui.gpio) return;
    bool pressed = gpio_get_level(BSP_BUTTON_AI_GPIO) == BSP_BUTTON_ACTIVE_LEVEL;
    if (credentials_open() || (ui.recording && ui.on_glass)) {
        last = pressed;
        hold = true;
        return;
    }
    if (pressed && !last) {
        down = lv_tick_get();
        hold = false;
    } else if (pressed && !hold && lv_tick_elaps(down) >= 450) {
        hold = true;
        begin_voice(false);
    } else if (!pressed && last) {
        if (ui.recording && !ui.on_glass) end_voice();
        else if (!hold && lv_tick_elaps(down) >= 35) {
            show_panel(CLOSED);
            apply("replay", 0);
        }
    }
    last = pressed;
}

static lv_obj_t *surface(lv_obj_t *parent, int x, int y, int w, int h, int radius)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(card, w, h);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_style_radius(card, radius, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(INK), 0);
    lv_obj_set_style_bg_opa(card, 232, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(GOLD), 0);
    lv_obj_set_style_border_opa(card, 90, 0);
    return card;
}

static lv_obj_t *label(lv_obj_t *parent, int x, int y, const char *text, int color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_text_font(obj, &ui.font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    return obj;
}

static lv_obj_t *detail(lv_obj_t *parent, int x, int y, const char *text, int color)
{
    lv_obj_t *obj = label(parent, x, y, text, color);
    lv_obj_set_style_text_font(obj, &ui.hud, 0);
    return obj;
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, const char *text,
                        control cmd, int value, bool active)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_radius(btn, h/2, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(active ? GOLD : WOOD), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(active ? 0xf5ae5c : 0x82583c), LV_STATE_PRESSED);
    if (text) {
        lv_obj_t *caption = label(btn, 0, 0, text, active ? INK : MILK);
        lv_obj_center(caption);
    }
    uintptr_t action = ((uintptr_t)cmd << 8) | (uint8_t)value;
    lv_obj_add_event_cb(btn, click, LV_EVENT_SHORT_CLICKED, (void *)action);
    return btn;
}

#ifdef MS_DEVICE_VAULT
#include "pin_panel.h"
#endif
static bool credentials_open(void)
{
#ifdef MS_DEVICE_VAULT
    if (pin.panel) return true;
#endif
    return ms_keypad_is_open();
}

// Only this adapter knows the theatre commands. Icon and label children
// are passive, so the entire visible control shares one pointer target.
static void bind_control(lv_obj_t *target, control cmd, int value)
{
    uintptr_t action = ((uintptr_t)cmd << 8) | (uint8_t)value;
    lv_obj_add_event_cb(target, click, LV_EVENT_SHORT_CLICKED, (void *)action);
}

static void setup_controls(void)
{
    const int width = MS_UI_SIZE_SCREEN;
    ui.top = ms_ui_pill(ui.screen, width - MS_UI_SIZE_EDGE - MS_UI_SIZE_STATUS,
                        MS_UI_SIZE_TOP, MS_UI_SIZE_STATUS, MS_UI_SIZE_HUD, MS_UI_COLOR_HUD, 211);
    bind_control(ui.top, OPEN, SETTINGS);
    ui.wifi = ms_ui_icon(ui.top, &ms_ui_icon_wifi, MS_UI_COLOR_HONEY);
    lv_obj_align(ui.wifi, LV_ALIGN_CENTER, -48, 0);
    ui.time = label(ui.top, 0, 0, "", MS_UI_COLOR_HONEY);
    lv_obj_center(ui.time);
    lv_obj_t *gear = ms_ui_icon(ui.top, &ms_ui_icon_gear, MS_UI_COLOR_HONEY);
    lv_obj_align(gear, LV_ALIGN_CENTER, 48, 0);

    ui.holiday = ms_ui_pill(ui.screen, MS_UI_SIZE_EDGE, MS_UI_SIZE_TOP, MS_UI_SIZE_DAYS,
                            MS_UI_SIZE_HUD, MS_UI_COLOR_HUD, 211);
    lv_obj_remove_flag(ui.holiday, LV_OBJ_FLAG_CLICKABLE);
    ui.countdown = detail(ui.holiday, 0, 0, "", MS_UI_COLOR_HONEY);
    lv_obj_center(ui.countdown);
    ui.remaining = label(ui.holiday, 0, 0, "", MS_UI_COLOR_HONEY);
    lv_obj_set_style_text_letter_space(ui.remaining, 1, 0);
    lv_obj_align(ui.remaining, LV_ALIGN_RIGHT_MID, -8, 0);
    visibility(ui.remaining, false);

    ui.dock = ms_ui_pill(ui.screen, (width-MS_UI_SIZE_DOCK)/2,
                         width-MS_UI_SIZE_BOTTOM-MS_UI_SIZE_BAR, MS_UI_SIZE_DOCK, MS_UI_SIZE_BAR,
                         MS_UI_COLOR_DOCK, 198);
    // The border takes one pixel on each side of the content area.
    const int x = MS_UI_SIZE_DOCK/2 - 1, y = MS_UI_SIZE_BAR/2 - 1;
    const int key = MS_UI_SIZE_KEY, gap = MS_UI_SIZE_SPACING;
    const int inner = (MS_UI_SIZE_MIC + key)/2 + gap, outer = inner + key + gap;
    bind_control(ms_ui_key(ui.dock, x-outer, y, key, &ms_ui_icon_music, false), OPEN, MUSIC);
    bind_control(ms_ui_key(ui.dock, x-inner, y, key, &ms_ui_icon_grid, false), OPEN, PATTERNS);
    ui.mic = ms_ui_key(ui.dock, x, y, MS_UI_SIZE_MIC, &ms_ui_icon_mic, true);
    bind_control(ui.mic, OPEN, LETTER);
    lv_obj_add_event_cb(ui.mic, touch_voice, LV_EVENT_ALL, NULL);
    ui.lights = ms_ui_key(ui.dock, x+inner, y, key, &ms_ui_icon_bulb, false);
    bind_control(ui.lights, OPEN, LIGHTS);
    ui.outside = ms_ui_key(ui.dock, x+outer, y, key, &ms_ui_icon_snow, false);
    bind_control(ui.outside, OUTDOOR, 0);
    ui.lantern = ms_ui_key(ui.dock, x+inner, y, key, &ms_ui_icon_bulb, false);
    bind_control(ui.lantern, TOGGLE_LIGHTS, 0);
    ui.home = ms_ui_key(ui.dock, x+outer, y, key, &ms_ui_icon_back, false);
    bind_control(ui.home, HOME, 0);

    ui.back = ms_ui_pill(ui.screen, (width-140)/2, width-MS_UI_SIZE_BOTTOM-key,
                         140, key, 0x120f0b, 211);
    lv_obj_t *arrow = ms_ui_icon(ui.back, &ms_ui_icon_back, MS_UI_COLOR_CREAM);
    lv_obj_align(arrow, LV_ALIGN_CENTER, -34, 0);
    lv_obj_align(label(ui.back, 0, 0, "回木屋", MS_UI_COLOR_CREAM), LV_ALIGN_CENTER, 14, 0);
    bind_control(ui.back, HOME, 0);
    ui.wish_button = ms_ui_primary(ui.screen, (width-MS_UI_SIZE_WISH)/2,
                                   width-MS_UI_SIZE_JOURNEY-MS_UI_SIZE_BUTTON,
                                   &ms_ui_icon_stars, "送一盏心愿灯", &ui.font);
    bind_control(ui.wish_button, SEND_LANTERN, 0);
}

static void slider_changed(lv_event_t *e)
{
    const char *action = lv_event_get_user_data(e);
    int value = lv_slider_get_value(lv_event_get_target(e));
    apply(action, value);
    lv_obj_t *caption = lv_obj_get_child(ui.panel, -2);
    lv_label_set_text_fmt(caption, "%d%%", value);
}

static void slider(const char *name, const char *action, int min, int value)
{
    label(ui.panel, 24, 223, name, MILK);
    lv_label_set_text_fmt(label(ui.panel, 343, 223, "", GOLD), "%d%%", value);
    lv_obj_t *sl = lv_slider_create(ui.panel);
    lv_obj_set_size(sl, 350, 12);
    lv_obj_set_ext_click_area(sl, 18);
    lv_obj_set_pos(sl, 33, 265);
    lv_obj_set_style_bg_color(sl, lv_color_hex(WOOD), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(GOLD), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(MILK), LV_PART_KNOB);
    lv_slider_set_range(sl, min, 100);
    lv_slider_set_value(sl, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, slider_changed, LV_EVENT_VALUE_CHANGED, (void *)action);
}

static void setup_motifs(void)
{
    // Thumbnails are shared across openings. Keep the 56 KiB allocation out of internal RAM.
    uint16_t *pixels = heap_caps_malloc(28 * 32 * 32 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pixels) return; // Numbered buttons still work.
    for (int n = 0; n < 28; n++, pixels += 32 * 32) {
        uint16_t rows[16];
        theater_matrix(n, 0, rows);
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 32; ++x)
                pixels[y*32+x] = (rows[y/2] & (0x8000u >> (x/2))) ? 0xfecf : 0x2122;
        }
        ui.motif[n] = (lv_image_dsc_t){
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                       .w = 32, .h = 32, .stride = 64},
            .data_size = 32 * 32 * 2, .data = (uint8_t *)pixels,
        };
    }
}

static void show_panel(panel_type panel)
{
    release_slide(false);
    if (ui.panel_type == READER && panel != READER) {
        if (ui.busy && !ui.stop_speech) {
            ui.stop_speech = true;
            sound_cancel();
        }
        ui.reading_action = NULL;
        memset(ui.letter, 0, sizeof ui.letter);
    }
    if (ui.trail == PICK_ART && panel != PATTERNS) ui.trail = FREE_PLAY;
    ui.panel_type = panel;
#ifdef MS_THEATRE_DIAGNOSTICS
    if (meter.label) lv_obj_set_y(meter.label, panel == CLOSED ? 307 : 74);
#endif
    ui.redraw = true;
    if (panel == CLOSED) visibility(ui.panel, false);
    show_controls(panel == CLOSED);
}

static void refresh_settings(void)
{
    // Updates come from Wi-Fi and the optional USB worker. Only the UI
    // thread touches the labels, and no credential is read into this view.
    if (ui.panel_type != SETTINGS || !ui.key_hint) return;
    bool ready = ms_direct_has_key();
    const char *network = ms_direct_online() ? LV_SYMBOL_WIFI "  Wi-Fi 已连接" :
                          "离线 · 请在 Vibe Mode 配网";
#ifdef MS_DEVICE_VAULT
    const char *hint = "USB 导入或手输 · 可设口令保存";
    const char *action = "手动输入智谱密钥";
#elif defined(MS_SESSION_USB)
    const char *hint = "USB 免输入 · Mac 双击“导入智谱”";
    const char *action = "手动输入智谱密钥";
#else
    const char *hint = "使用自己的智谱密钥，重启后清除";
    const char *action = "输入智谱密钥";
#endif
    if (ready) {
#ifdef MS_DEVICE_VAULT
        hint = ms_direct_saved() ? LV_SYMBOL_OK "  已加密保存 · 本次已解锁" :
                                   "密钥仅本次有效 · 设口令后可保存";
#else
        hint = LV_SYMBOL_OK "  智谱密钥已设置 · 重启后清除";
#endif
        action = "更换或清除智谱密钥";
    }
#ifdef MS_DEVICE_VAULT
    if (ready) action = ms_direct_saved() ? "锁定或清除智谱密钥" : "设置口令并保存";
    else if (ms_direct_saved()) {
        hint = "密钥已锁定 · 请输入本机口令";
        action = "解锁智谱";
    }
    if (ms_direct_storage_error()) {
        hint = "密钥存储异常 · 请清除后重新导入";
        action = "更换或清除智谱密钥";
    }
#endif
    if (strcmp(lv_label_get_text(ui.network_label), network))
        lv_label_set_text_static(ui.network_label, network);
    if (strcmp(lv_label_get_text(ui.key_hint), hint)) lv_label_set_text_static(ui.key_hint, hint);
    if (strcmp(lv_label_get_text(ui.key_action), action)) lv_label_set_text_static(ui.key_action, action);
}

static void render_panel(void)
{
    static const char *titles[] = {"", "圣诞八音盒", "点阵壁画  /  16 x 16", "木屋灯光",
                                   "圣诞信箱", "剧场设置", "城市天气", "字体许可  /  SIL OFL 1.1",
                                   "圣诞来信"};
    lv_obj_t *p = ui.panel;
    ui.network_label = ui.key_hint = ui.key_action = NULL;
    lv_obj_clean(p);
    ui.redraw = false;
    if (ui.panel_type == CLOSED) return;
    visibility(p, true);
    label(p, 23, 19, ui.trail == PICK_ART ? "选个心愿图案，一起出门" :
              ui.panel_type == PATTERNS && ui.room.scene == JIANGNAN ?
              "花灯图案  /  16 x 16" : titles[ui.panel_type], GOLD);
    button(p, 351, 8, 48, 48, LV_SYMBOL_CLOSE, OPEN, CLOSED, false);
    switch (ui.panel_type) {
    case MUSIC:
        for (int i = 0; i < 4; ++i) {
            char text[48];
            bool playing = ui.room.music == i && ui.room.playing;
            snprintf(text, sizeof text, "%s  %s", playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY, songs[i]);
            button(p, 18 + i%2*196, 75 + i/2*65, 182, 54, text, SONG, i, playing);
        }
        slider("音量", "volume", 0, ui.room.volume);
        break;
    case PATTERNS:
        for (int i = 0; i < 28; ++i) {
            char text[4];
            snprintf(text, sizeof text, "%02d", i+1);
            bool active = ui.room.pattern == i;
            lv_obj_t *btn = button(p, 16 + i%7*55, 70 + i/7*56, 48, 48,
                                   ui.motif[i].data ? NULL : text, SPRITE, i, active);
            lv_obj_set_style_radius(btn, 12, 0);
            if (ui.motif[i].data) {
                lv_obj_t *thumb = lv_image_create(btn);
                lv_image_set_src(thumb, &ui.motif[i]);
                lv_obj_remove_flag(thumb, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_center(thumb);
            }
        }
        break;
    case LIGHTS:
        button(p, 22, 74, 366, 55, ui.room.fire ? "壁炉    开" : "壁炉    关",
               TOGGLE_FIRE, 0, ui.room.fire);
        button(p, 22, 141, 366, 55, ui.room.lights ? "房间灯光    开" : "房间灯光    关",
               TOGGLE_LIGHTS, 0, ui.room.lights);
        slider("屏幕亮度", "brightness", 15, ui.room.brightness);
        break;
    case LETTER:
        label(p, 22, 68, "长按 AI 键说话，松开发送到智谱", MILK);
        button(p, 22, 111, 366, 54, "听一段这里的故事", ASK_STORY, 0, true);
        button(p, 22, 180, 177, 52, "送一句祝福", ASK_WISH, 0, false);
        button(p, 211, 180, 177, 52, "我想看烟花", ASK_FIREWORKS, 0, false);
        button(p, 22, 244, 177, 50, ui.narration ?
               LV_SYMBOL_VOLUME_MAX "  回答播报  开" : LV_SYMBOL_MUTE "  回答播报  关",
               TOGGLE_NARRATION, 0, ui.narration);
        button(p, 211, 244, 177, 50, LV_SYMBOL_SETTINGS "  网络与智谱", OPEN, SETTINGS, false);
        break;
    case SETTINGS: {
        ui.network_label = detail(p, 119, 22, "", MILK);
        ui.key_hint = detail(p, 22, 67, "", GOLD);
        lv_obj_t *credentials = button(p, 22, 98, 366, 52, "", CREDENTIALS, 0, true);
        ui.key_action = lv_obj_get_child(credentials, 0);
        refresh_settings();
        button(p, 22, 163, 177, 54, "江南灯会", VISIT_JIANGNAN, 0, false);
        button(p, 211, 163, 177, 54, LV_SYMBOL_REFRESH "  重播开场", REPLAY, 0, false);
#ifdef MS_THEATRE_DIAGNOSTICS
        button(p, 22, 230, 114, 52, "查询天气", OPEN, WEATHER, false);
        button(p, 148, 230, 114, 52, "性能", TOGGLE_METER, 0, meter.label != NULL);
        button(p, 274, 230, 114, 52, "字体许可", OPEN, LICENSE, false);
#else
        button(p, 22, 230, 177, 52, "查询天气", OPEN, WEATHER, false);
        button(p, 211, 230, 177, 52, "字体许可", OPEN, LICENSE, false);
#endif
        break;
    }
    case READER: {
        detail(p, 226, 22, "上下滑动阅读", GOLD);
        lv_obj_t *box = surface(p, 18, 66, 374, 156, 12);
        lv_obj_set_style_pad_all(box, 11, 0);
        lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(box, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_ON);
        lv_obj_t *body = label(box, 0, 0, ui.letter, MILK);
        lv_obj_set_width(body, 342);
        lv_obj_set_style_text_line_space(body, 5, 0);
        lv_obj_t *action = button(p, 22, 244, 366, 50, ui.busy && !ui.stop_speech ?
                                  LV_SYMBOL_STOP "  停止播报" : "收好来信", END_READING, 0, true);
        ui.reading_action = lv_obj_get_child(action, 0);
        break;
    }
    case LICENSE: {
        lv_obj_t *box = surface(p, 16, 62, 378, 230, 12);
        lv_obj_set_style_pad_all(box, 12, 0);
        lv_obj_add_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(box, LV_DIR_VER);
        lv_obj_set_width(detail(box, 0, 0, license, MILK), 350);
        break;
    }
    case WEATHER:
        detail(p, 22, 67, "点击将城市坐标发送给 Open-Meteo", MILK);
        for (int i = 0; i < (int)(sizeof cities / sizeof cities[0]); ++i)
            button(p, 22 + i%2*189, 108 + i/2*63, 177, 52, cities[i].name, CITY, i, false);
        break;
    default: break;
    }
}

static void click(lv_event_t *event)
{
    uintptr_t action = (uintptr_t)lv_event_get_user_data(event);
    int value = action & 255;
    if (ui.recording || credentials_open()) return;
    // LVGL keeps a pressed button as the target even after dragging off it.
    lv_indev_t *input = lv_event_get_indev(event);
    if (input && lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER) {
        lv_point_t point;
        lv_indev_get_point(input, &point);
        if (!lv_obj_hit_test(lv_event_get_target(event), &point)) return;
    }
    ui.interaction = lv_tick_get();
    switch ((control)(action >> 8)) {
    case OPEN:
        if ((value == PATTERNS || value == LIGHTS) && ui.room.scene != JIANGNAN) apply("home", 0);
        show_panel(value);
        break;
    case END_READING:
        if (ui.busy && !ui.stop_speech) {
            ui.stop_speech = true;
            sound_cancel();
            lv_label_set_text_static(ui.reading_action, "收好来信");
        } else show_panel(CLOSED);
        break;
    case SEND_LANTERN:
        if (ui.room.scene == CABIN) {
            ui.trail = PICK_ART;
            show_panel(PATTERNS);
        } else if (ui.trail == SEE_FIREWORKS) {
            ui.restore_lights = ui.room.lights;
            apply("jiangnan", 0);
            apply("lights", 0);
            ui.trail = LIGHT_WISH;
            show_controls(true);
        } else if (ui.trail == LIGHT_WISH) {
            apply("lights", 1);
        }
        break;
    case HOME: apply("home", 0); break;
    case OUTDOOR: apply("outside", 0); break;
    case VISIT_JIANGNAN:
        show_panel(CLOSED);
        apply("jiangnan", 0);
        break;
    case SONG:
        if (!ui.audio) { toast("音频设备不可用", 2800); break; }
        if (ui.room.playing && ui.room.music == value) apply("play", 0);
        else apply("music", value);
        ui.redraw = true;
        break;
    case SPRITE:
        apply("pattern", value);
        if (ui.trail == PICK_ART) {
            apply("outside", 0);
            ui.trail = SNOW_WALK;
            toast("雪人带着你的心愿去看烟花了", 2700);
        }
        show_panel(CLOSED);
        break;
    case TOGGLE_FIRE:
        apply("fire", !ui.room.fire);
        ui.redraw = true;
        break;
    case TOGGLE_LIGHTS:
        apply("lights", !ui.room.lights);
        ui.redraw = true;
        break;
    case TOGGLE_NARRATION:
        ui.narration = !ui.narration;
        if (ui.busy && !ui.narration) ui.stop_speech = true;
        ui.redraw = true;
        break;
    case REPLAY:
        show_panel(CLOSED);
        apply("replay", 0);
        break;
#ifdef MS_THEATRE_DIAGNOSTICS
    case TOGGLE_METER:
        if (meter.label) {
            meter_disable();
        } else {
            meter.label = detail(ui.screen, 30, 307, "", MILK);
            lv_obj_set_width(meter.label, 420);
            lv_obj_set_style_text_align(meter.label, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_bg_opa(meter.label, LV_OPA_90, 0);
            lv_obj_set_style_bg_color(meter.label, lv_color_hex(INK), 0);
            lv_obj_set_style_pad_all(meter.label, 8, 0);
            lv_obj_set_style_radius(meter.label, 14, 0);
            lv_obj_remove_flag(meter.label, LV_OBJ_FLAG_CLICKABLE);
            meter_enable();
        }
        show_panel(CLOSED);
        break;
#endif
    case CREDENTIALS:
        if (ui.busy) { toast("请等待当前请求结束", 2500); break; }
        show_panel(CLOSED);
        visibility(ui.toast, false);
#ifdef MS_DEVICE_VAULT
        if (ms_direct_saved() || ms_direct_has_key() || ms_direct_storage_error()) {
            pin_open();
            break;
        }
#endif
        ms_keypad_open();
        break;
    case CITY: submit(FORECAST, value); break;
    case ASK_STORY: submit(STORY, 0); break;
    case ASK_WISH: submit(WISH, 0); break;
    case ASK_FIREWORKS: submit(FESTIVAL, 0); break;
    case DISMISS:
        visibility(ui.toast, false);
        if (ui.busy) {
            ui.stop_speech = true;
            ui.dismissed = true;
            sound_cancel();
        }
        break;
    }
}

static void follow_slide(int dx, bool horizontal)
{
    if (abs(dx) > 12 && horizontal) {
        int direction = dx < 0 ? 1 : -1;
        if (ui.slide.direction != direction) {
            theater adjacent = ui.room;
            if (!theater_apply(&adjacent, "swipe", direction) || video_preview(&adjacent) != ESP_OK) {
                release_slide(false);
                ui.touch.held = false;
                return;
            }
            if (!ui.slide.direction) {
                ui.slide.paused = lv_tick_get();
                if (ui.audio) sound_drag(true);
            }
            ui.slide.direction = direction;
        }
    }
    if (!ui.slide.direction) return;
    // On reversal through the dead zone, do not expose a gap or keep
    // decoding a different neighbor on each small touch fluctuation.
    ui.interaction = lv_tick_get();
    int width = lv_obj_get_width(ui.screen);
    int distance = -dx * ui.slide.direction;
    distance = distance < 0 ? 0 : distance > width ? width : distance;
    ui.slide.offset = -distance * ui.slide.direction;
    video_slide(ui.slide.offset, ui.slide.direction);
    // The pointer is already sampled at the display cadence.
    lv_timer_t *refresh = lv_display_get_refr_timer(lv_obj_get_display(ui.screen));
    if (refresh) lv_timer_ready(refresh);
}

static void settle_slide(bool commit)
{
    if (!ui.slide.direction || ui.slide.duration) return;
    int width = lv_obj_get_width(ui.screen);
    ui.slide.goal = commit ? -width * ui.slide.direction : 0;
    ui.slide.start = lv_tick_get();
    ui.slide.duration = 150 + 100 * abs(ui.slide.goal - ui.slide.offset) / width;
}

static void advance_slide(bool finish)
{
    int duration = ui.slide.duration;
    if (!duration) return;  // Still following the finger.
    uint32_t elapsed = lv_tick_elaps(ui.slide.start);
    if (!finish && elapsed < ui.slide.duration) {
        // Quadratic ease-out, based on elapsed time even after a slow refresh.
        int left = duration - (int)elapsed;
        int delta = (ui.slide.offset - ui.slide.goal) * left * left / (duration * duration);
        video_slide(ui.slide.goal + delta, ui.slide.direction);
        return;
    }
    int direction = ui.slide.direction;
    bool commit = ui.slide.goal != 0;
    release_slide(commit);
    if (commit) {
        apply("swipe", direction);
        ui.last_frame = 0;
        ui.last_scene = ui.room.scene;
    }
}

static void screen_drag(lv_event_t *event)
{
    if (lv_event_get_target(event) != ui.screen) return;
    lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
        settle_slide(false);
        ui.touch.held = false;
        ui.touch.dragged = true;
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED) return;
    lv_indev_t *input = lv_event_get_indev(event);
    if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t point;
    lv_indev_get_point(input, &point);
    if (code == LV_EVENT_PRESSED) {
        advance_slide(true);  // Finish any preceding release before the next press.
        ui.touch.start = point;
        ui.touch.scene = ui.room.scene;
        ui.touch.panel = ui.panel_type;
        ui.touch.held = !ui.recording && !credentials_open();
        ui.touch.dragged = !ui.touch.held;
        return;
    }
    if (!ui.touch.held) return;
    if (ui.recording || credentials_open() || ui.touch.scene != ui.room.scene ||
        ui.touch.panel != ui.panel_type) {
        release_slide(false);
        ui.touch.held = false;
        ui.touch.dragged = true;
        return;
    }
    int dx = point.x - ui.touch.start.x, dy = point.y - ui.touch.start.y;
    // Remember travel even if the pointer returns to its starting position.
    if (abs(dx) > 12 || abs(dy) > 12) ui.touch.dragged = true;
    bool horizontal = 2 * abs(dx) >= 3 * abs(dy);
    if (ui.video && ui.panel_type == CLOSED) follow_slide(dx, horizontal);
    if (code != LV_EVENT_RELEASED) return;
    ui.touch.held = false;
    settle_slide(horizontal && abs(dx) >= lv_obj_get_width(ui.screen) / 8);
}

static void screen_tap(lv_event_t *event)
{
    // LVGL sends SHORT_CLICKED immediately after RELEASED, including on a drag.
    if (lv_event_get_target(event) != ui.screen || credentials_open() ||
        ui.recording || ui.touch.dragged) return;
    if (ui.panel_type != CLOSED) {
        show_panel(CLOSED);
        return;
    }
    if (ui.room.scene == OUTSIDE || ui.room.scene == FIREWORKS) {
        if (ui.trail == SEE_FIREWORKS || ui.trail == SNOW_WALK) {
            show_controls(lv_obj_has_flag(ui.back, LV_OBJ_FLAG_HIDDEN));
            return;
        }
        apply("home", 0);
        return;
    }
    lv_indev_t *input = lv_event_get_indev(event);
    if ((ui.room.scene == CABIN || ui.room.scene == JIANGNAN) && input) {
        lv_point_t point;
        lv_indev_get_point(input, &point);
        int dx = point.x - 106, dy = point.y - 163;
        bool motif = ui.room.scene == JIANGNAN ? dx*dx + dy*dy <= 67*67 :
            point.x >= 61 && point.x < 61 + MS_UI_SIZE_PLAQUE &&
            point.y >= 86 && point.y < 86 + MS_UI_SIZE_PLAQUE;
        if (motif) {
            show_panel(PATTERNS);
            return;
        }
    }
    show_controls(lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN));
}

static void render_frame(void)
{
    if (!ui.video) return;
    if (ui.slide.direction) {
        advance_slide(false);
        return;
    }
    int fps = ui.room.scene == JIANGNAN ? RIVER_FPS : 18;
    int frame = (int)((uint64_t)lv_tick_elaps(ui.scene_start) * fps / 1000);
    int count = scene_frames(ui.room.scene);
    if (frame >= count) {
        if (ui.room.scene == CABIN || ui.room.scene == JIANGNAN) {
            frame %= count;
            // Periodically restart the loop clock before the 32-bit tick counter wraps.
            if (frame == 0 && lv_tick_elaps(ui.scene_start) > 3600000) ui.scene_start = lv_tick_get();
        } else if (ui.touch.held && ui.touch.panel == CLOSED) {
            // At an automatic cut, let the release decide the next scene once.
            frame = count - 1;
        } else {
            apply("next", 0);
            frame = 0;
        }
    }
    bool repeat = frame == ui.last_frame && ui.last_scene == ui.room.scene;
    if (repeat && !ui.decor_dirty) return;
    // Keep showing the front buffer after a missed frame. Try the next
    // sample immediately, then back off if the decoder keeps failing.
    bool retry = ui.video_error.active && ui.video_error.scene == ui.room.scene &&
                 ui.video_error.scene_start == ui.scene_start;
    if (retry && (ui.video_error.frame == frame ||
                  (ui.video_error.persistent && lv_tick_elaps(ui.video_error.at) < 250))) return;
#ifdef MS_THEATRE_DIAGNOSTICS
    uint32_t started = meter.label ? playback_us() : 0;
#endif
    esp_err_t err = video_present(&ui.room, frame);
#ifdef MS_THEATRE_DIAGNOSTICS
    // A fire or motif repaint within the current sample is not a new movie frame.
    if (meter.label && err == ESP_OK && !repeat)
        meter_prepared(playback_us() - started, ui.room.scene);
#endif
    if (err != ESP_OK) {
        ui.video_error.active = true;
        ui.video_error.persistent = retry;
        ui.video_error.scene = ui.room.scene;
        ui.video_error.scene_start = ui.scene_start;
        ui.video_error.frame = frame;
        ui.video_error.at = lv_tick_get();
        if (retry && (!ui.video_error.reported || lv_tick_elaps(ui.video_error.reported_at) >= 5000)) {
            ui.video_error.reported = true;
            ui.video_error.reported_at = ui.video_error.at;
            ESP_LOGW(TAG, "Video retry: %s", esp_err_to_name(err));
            if (!ui.busy && !ui.recording && ui.panel_type == CLOSED &&
                lv_obj_has_flag(ui.toast, LV_OBJ_FLAG_HIDDEN))
                toast("画面读取失败，正在重试", 1800);
        }
        return;
    }
    ui.video_error.active = false;
    ui.decor_dirty = false;
    ui.last_frame = frame;
    ui.last_scene = ui.room.scene;
    // Avoid waiting another refresh interval after a just-completed decode.
    // Mark ready without forcing a synchronous refresh inside input callbacks.
    lv_timer_t *refresh = lv_display_get_refr_timer(lv_obj_get_display(ui.screen));
    if (refresh) lv_timer_ready(refresh);
}

static void update_time(void)
{
    ui.status = lv_tick_get();
    time_t now = time(NULL);
    char text[48];
    christmas_countdown(now, text, sizeof text);
    // Reserve the clock's own track even when the day count loses a digit.
    // Source Han's ten digits have the same advance with kerning disabled.
    char *clock = strrchr(text, ' ');
    if (clock) {
        *clock++ = '\0';
        if (strcmp(lv_label_get_text(ui.remaining), clock)) lv_label_set_text(ui.remaining, clock);
    }
    bool hidden = lv_obj_has_flag(ui.remaining, LV_OBJ_FLAG_HIDDEN);
    if (hidden == (clock != NULL)) {
        visibility(ui.remaining, clock != NULL);
        lv_obj_align(ui.countdown, LV_ALIGN_CENTER, clock ? -46 : 0, 0);
    }
    if (strcmp(lv_label_get_text(ui.countdown), text)) lv_label_set_text(ui.countdown, text);
    refresh_settings();
    bool online = ms_direct_online();
    lv_opa_t strength = online ? LV_OPA_COVER : LV_OPA_40;
    if (lv_obj_get_style_image_opa(ui.wifi, 0) != strength)
        lv_obj_set_style_image_opa(ui.wifi, strength, 0);
    if (now >= 1704067200) {
        now += 8 * 3600;
        struct tm beijing;
        gmtime_r(&now, &beijing);
        snprintf(text, sizeof text, "%02d:%02d", beijing.tm_hour, beijing.tm_min);
    } else {
        snprintf(text, sizeof text, "%s", online ? "校时中" : "离线");
    }
    if (strcmp(lv_label_get_text(ui.time), text)) lv_label_set_text(ui.time, text);
}

// Schedule against the original start time. A fixed 33 ms tick repeats a
// sample every 3.3 seconds, and a 20 ms polling loop aliases both frame rates.
static void film_tick(lv_timer_t *timer)
{
    if (!ui.video || credentials_open() || ui.slide.direction) return;
    uint32_t elapsed = lv_tick_elaps(ui.scene_start);
    int scene = ui.room.scene;
    render_frame();
    if (scene != ui.room.scene) return;
    unsigned rate = ui.room.scene == JIANGNAN ? RIVER_FPS : 18;
    // The timer runs from callback entry, so drawing time is already included.
    unsigned phase = (elapsed % 1000) * rate % 1000;
    unsigned delay = (1000 - phase + rate - 1) / rate;
    if (scene == JIANGNAN && ui.panel_type == CLOSED && !ui.video_error.active &&
        lv_obj_has_flag(ui.dock, LV_OBJ_FLAG_HIDDEN))
        delay += video_next_offset_ms();
    // Bound catch-up work when a stall ends very close to a sample boundary.
    lv_timer_set_period(timer, delay < 16 ? 16 : delay);
}

static void tick(lv_timer_t *timer)
{
    (void)timer;
    poll_button();
#ifdef MS_DEVICE_VAULT
    if (pin.panel) { pin_poll(); return; }
#endif
    if (credentials_open()) return;
    if (ui.recording && lv_tick_elaps(ui.record_start) >= MS_DIRECT_RECORD_SECONDS * 1000)
        end_voice();
    update_cloud();
    if (ui.redraw) render_panel();
    // The reply is also the stop button during long speech.
    if (ui.toast_ms && (!ui.busy || ui.stop_speech) && lv_tick_elaps(ui.toast_start) >= ui.toast_ms) {
        visibility(ui.toast, false);
        ui.toast_ms = 0;
    }
    if (!ui.recording && ui.panel_type == CLOSED && lv_tick_elaps(ui.interaction) > 6500)
        show_controls(false);
    if (lv_tick_elaps(ui.status) >= 1000) update_time();
#ifdef MS_THEATRE_DIAGNOSTICS
    if (meter.label && meter.window.started && lv_tick_elaps(meter.window.last) >= 1000) {
        meter_restart();
        lv_label_set_text_static(meter.label, "等待下一帧…");
    }
#endif
    if (ui.slide.direction || !ui.film || ui.last_frame < 0 || ui.decor_dirty) render_frame();
}

#ifdef MS_RIVER_PROBE
#include "river_probe.h"
#endif

static void start_theater(bool has_audio)
{
    theater_init(&ui.room);
    ui.last_frame = -1;
    ui.audio = has_audio;
    ui.narration = true;
    gpio_config_t button_cfg = {
        .pin_bit_mask = 1ULL << BSP_BUTTON_AI_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ui.gpio = gpio_config(&button_cfg) == ESP_OK;
    ui.requests = xQueueCreate(1, sizeof(request));
    ui.replies = xQueueCreate(2, sizeof(response));
    if (!ui.requests || !ui.replies ||
        xTaskCreate(cloud_task, "theater_cloud", 16384, NULL, 4, NULL) != pdPASS) {
        if (ui.requests) vQueueDelete(ui.requests);
        if (ui.replies) vQueueDelete(ui.replies);
        ui.requests = ui.replies = NULL;
        ESP_LOGW(TAG, "Cloud task unavailable");
    }

    ui.screen = lv_screen_active();
    ui.font = snow_han;
    ui.font.fallback = &lv_font_montserrat_16;
    ui.hud = snow_hud;
    ui.hud.fallback = &lv_font_montserrat_16;
    lv_obj_remove_flag(ui.screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ui.screen, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(ui.screen, screen_drag, LV_EVENT_ALL, NULL);
    lv_obj_set_style_bg_color(ui.screen, lv_color_hex(INK), 0);
    lv_obj_add_event_cb(ui.screen, screen_tap, LV_EVENT_SHORT_CLICKED, NULL);
    esp_err_t err = video_open(ui.screen);
    ui.video = err == ESP_OK;
    if (!ui.video) {
        ESP_LOGE(TAG, "Video unavailable: %s", esp_err_to_name(err));
        lv_obj_center(label(ui.screen, 0, 0, "未找到剧场资源，请安装完整固件", GOLD));
    }
    setup_motifs();

    setup_controls();
    ui.panel = surface(ui.screen, 34, 142, 412, 314, 25);
    ui.toast = label(ui.screen, 0, 0, "", MILK);
    lv_obj_set_width(ui.toast, 410);
    lv_obj_set_style_max_height(ui.toast, 106, 0);
    lv_obj_set_style_text_align(ui.toast, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_all(ui.toast, 12, 0);
    lv_obj_set_style_radius(ui.toast, 20, 0);
    lv_obj_set_style_bg_opa(ui.toast, 235, 0);
    lv_obj_set_style_bg_color(ui.toast, lv_color_hex(INK), 0);
    lv_obj_add_flag(ui.toast, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui.toast, click, LV_EVENT_SHORT_CLICKED, (void *)((uintptr_t)DISMISS << 8));
    visibility(ui.toast, false);
    show_panel(CLOSED);
    update_time();
    ui.scene_start = lv_tick_get();
    render_frame();
    if (ui.audio && ui.video) sound_update(&ui.room, ARRIVAL, "replay");
    ui.film = lv_timer_create(film_tick, 1000 / 18 + 1, NULL);
    lv_timer_create(tick, 20, NULL);
#ifdef MS_RIVER_PROBE
    if (ui.video) lv_timer_create(probe_next, 16000, NULL);
#endif
}
