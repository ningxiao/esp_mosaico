#pragma once
// Included only by the personal build. The LVGL thread owns the modal.
// A short-lived worker runs the KDF and flash operations without LVGL or Iris.
#include "mbedtls/platform_util.h"

enum { PIN_SETUP, PIN_REPEAT, PIN_UNLOCK, PIN_MANAGE, PIN_FORGET, PIN_DONE };
enum { PIN_BACK = 10, PIN_DELETE, PIN_SUBMIT, PIN_CLEAR };
static struct {
    lv_obj_t *panel, *title, *message, *mask, *submit, *grid, *forget, *back;
    int mode;
    unsigned count;
    char digits[5], first[5];
    bool waiting;
} pin;
static struct {
    int mode;
    char digits[5];
    esp_err_t result;
    atomic_bool done;
} pin_job;
static unsigned pin_failures;
static uint32_t pin_failed_at;

static void pin_wipe(void)
{
    mbedtls_platform_zeroize(pin.digits, sizeof(pin.digits));
    mbedtls_platform_zeroize(pin.first, sizeof(pin.first));
    pin.count = 0;
}

static void pin_mask(void)
{
    const char *masks[] = {"_    _    _    _", "*    _    _    _", "*    *    _    _",
                           "*    *    *    _", "*    *    *    *"};
    lv_label_set_text_static(pin.mask, masks[pin.count]);
}

static void pin_step(int mode, const char *message)
{
    static const char *const titles[] = {"设置四位口令", "再次输入口令", "解锁智谱",
                                         "本机密钥", "确认清除密钥", "本机密钥"};
    static const char *const actions[] = {"下一步", "保存", "解锁", "锁定", "确认清除", "完成"};
    pin.mode = mode;
    if (mode != PIN_REPEAT) pin_wipe();
    else {
        mbedtls_platform_zeroize(pin.digits, sizeof(pin.digits));
        pin.count = 0;
    }
    lv_label_set_text_static(pin.title, titles[mode]);
    lv_label_set_text_static(pin.message, message);
    lv_label_set_text_static(pin.submit, actions[mode]);
    bool entering = mode <= PIN_UNLOCK;
    lv_obj_align(pin.title, LV_ALIGN_TOP_MID, 0, entering ? 23 : 158);
    lv_obj_align(pin.message, LV_ALIGN_TOP_MID, 0, entering ? 59 : 207);
    lv_obj_set_y(lv_obj_get_parent(pin.submit), entering ? 389 : 284);
    lv_obj_set_y(pin.forget, entering ? 389 : 284);
    lv_obj_set_y(pin.back, entering ? 389 : 284);
    visibility(pin.forget, mode != PIN_DONE && mode != PIN_FORGET);
    visibility(pin.grid, entering);
    visibility(pin.mask, entering);
    pin_mask();
}

static void pin_work(void *unused)
{
    (void)unused;
    if (pin_job.mode == PIN_FORGET) pin_job.result = ms_direct_clear_key();
    else if (pin_job.mode == PIN_UNLOCK) pin_job.result = ms_direct_unlock(pin_job.digits);
    else pin_job.result = ms_direct_store_session(pin_job.digits);
    mbedtls_platform_zeroize(pin_job.digits, sizeof(pin_job.digits));
    atomic_store(&pin_job.done, true);
#ifdef ESP_PLATFORM
    vTaskDelete(NULL);
#endif
}

static void pin_poll(void)
{
    if (!pin.waiting || !atomic_load(&pin_job.done)) return;
    pin.waiting = false;
    if (pin_job.result == ESP_OK) {
        pin_failures = 0;
        pin_step(PIN_DONE, pin.mode == PIN_FORGET ? "已清除本机密钥" :
                 pin.mode == PIN_UNLOCK ? "已解锁，可以使用智谱" : "已加密保存，开机后用口令解锁");
    } else if (pin.mode == PIN_UNLOCK) {
        if (++pin_failures >= 3) pin_failed_at = lv_tick_get();
        pin_step(PIN_UNLOCK, pin_failures >= 3 ? "请等待 30 秒再试" : "口令不正确或密钥不可用");
    } else if (pin.mode == PIN_FORGET) {
        pin_step(PIN_FORGET, "清除失败，请重试");
    } else {
        pin_step(PIN_DONE, "保存失败，请返回设置检查");
    }
}

static void pin_start(void)
{
    pin_job.mode = pin.mode;
    memcpy(pin_job.digits, pin.digits, sizeof(pin.digits));
    pin_wipe();
    pin_mask();
    atomic_store(&pin_job.done, false);
    pin.waiting = true;
    lv_label_set_text_static(pin.message, "正在处理，请稍候");
#ifdef ESP_PLATFORM
    if (xTaskCreate(pin_work, "ms_pin", 12288, NULL, tskIDLE_PRIORITY, NULL) != pdPASS) {
        mbedtls_platform_zeroize(pin_job.digits, sizeof(pin_job.digits));
        pin.waiting = false;
        pin_step(PIN_DONE, "内存不足，请稍后重试");
    }
#else
    pin_work(NULL);
#endif
}

static void pin_event(lv_event_t *event)
{
    if (pin.waiting) return;
    int action = (int)(uintptr_t)lv_event_get_user_data(event);
    if (action == PIN_BACK || (action == PIN_SUBMIT && pin.mode == PIN_DONE)) {
        pin_wipe();
        lv_obj_delete(pin.panel);
        pin.panel = NULL;
        show_panel(SETTINGS);
        return;
    }
    if (action == PIN_CLEAR) {
        pin_step(PIN_FORGET, "本机密钥将删除，需要重新导入");
        return;
    }
    if (pin.mode == PIN_MANAGE && action == PIN_SUBMIT) {
        ms_direct_lock();
        pin_step(PIN_DONE, "已锁定，需要口令解锁");
        return;
    }
    if (pin.mode == PIN_FORGET && action == PIN_SUBMIT) { pin_start(); return; }
    if (pin.mode > PIN_UNLOCK) return;
    if (pin.mode == PIN_UNLOCK && pin_failures >= 3) {
        if (lv_tick_elaps(pin_failed_at) < 30000) {
            lv_label_set_text_static(pin.message, "请等待 30 秒再试");
            return;
        }
        pin_failures = 0;
    }
    if (action == PIN_SUBMIT) {
        if (pin.count != 4) {
            lv_label_set_text_static(pin.message, "请输入四位数字");
        } else if (pin.mode == PIN_SETUP) {
            memcpy(pin.first, pin.digits, sizeof(pin.first));
            pin_step(PIN_REPEAT, "确认后仅在这台设备加密保存");
        } else if (pin.mode == PIN_REPEAT && memcmp(pin.first, pin.digits, 4)) {
            pin_step(PIN_SETUP, "两次口令不一致，请重新设置");
        } else pin_start();
        return;
    }
    if (action == PIN_DELETE && pin.count) pin.digits[--pin.count] = 0;
    else if (action >= 0 && action < 10 && pin.count < 4) pin.digits[pin.count++] = '0' + action;
    pin_mask();
}

static lv_obj_t *pin_button(lv_obj_t *parent, int x, int y, int width, int h,
                            const char *text, int action)
{
    lv_obj_t *obj = button(parent, x, y, width, h, text, DISMISS, 0, action == PIN_SUBMIT);
    lv_obj_remove_event_cb(obj, click);
    lv_obj_add_event_cb(obj, pin_event, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)action);
    return obj;
}

static void pin_open(void)
{
    pin.panel = surface(lv_layer_top(), 0, 0, 480, 480, 0);
    lv_obj_set_style_bg_opa(pin.panel, LV_OPA_COVER, 0);
    pin.title = label(pin.panel, 0, 0, "", GOLD);
    pin.message = detail(pin.panel, 0, 0, "", MILK);
    pin.mask = label(pin.panel, 0, 0, "", GOLD);
    lv_obj_align(pin.mask, LV_ALIGN_TOP_MID, 0, 91);
    pin.grid = surface(pin.panel, 40, 124, 398, 252, 0);
    lv_obj_set_style_border_width(pin.grid, 0, 0);
    for (int i = 0; i < 9; ++i) {
        char digit[2] = {(char)('1'+i), 0};
        pin_button(pin.grid, 2 + i%3*134, 2 + i/3*63, 126, 55, digit, i+1);
    }
    pin_button(pin.grid, 136, 191, 126, 55, "0", 0);
    pin_button(pin.grid, 270, 191, 126, 55, "退格", PIN_DELETE);
    pin.back = pin_button(pin.panel, 41, 389, 112, 56, "返回", PIN_BACK);
    pin.forget = pin_button(pin.panel, 161, 389, 130, 56, "清除密钥", PIN_CLEAR);
    pin.submit = lv_obj_get_child(pin_button(pin.panel, 299, 389, 138, 56, "", PIN_SUBMIT), 0);
    if (ms_direct_storage_error()) pin_step(PIN_FORGET, "密钥存储异常，清除后再导入");
    else if (!ms_direct_saved()) pin_step(PIN_SETUP, "口令仅用于本机，请勿使用常用密码");
    else if (ms_direct_has_key()) pin_step(PIN_MANAGE, "已在本机加密保存，当前已解锁");
    else pin_step(PIN_UNLOCK, "请输入本机的四位数字口令");
}
