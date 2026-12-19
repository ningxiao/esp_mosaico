#include "ms_keypad.h"
#include "ms_direct.h"

#include <string.h>
#include "lvgl.h"
#include "mbedtls/platform_util.h"

/* No lv_textarea: even the last character must stay out of snapshots. */
static struct {
    lv_obj_t *panel;
    lv_obj_t *prompt;
    char draft[MS_DIRECT_KEY_MAX + 1];
    size_t length;
} keypad;

#define NUMBER_ROW "1","2","3","4","5","6","7","8","9","0","\n"
#define FOOTER "abc","ABC","#+=","Del","\n","Cancel","Clear key","Use key",""
static const char *const lower[] = {
    NUMBER_ROW
    "q","w","e","r","t","y","u","i","o","p","\n",
    "a","s","d","f","g","h","j","k","l","-","\n",
    "z","x","c","v","b","n","m","_","+",".","\n", FOOTER
};
static const char *const upper[] = {
    NUMBER_ROW
    "Q","W","E","R","T","Y","U","I","O","P","\n",
    "A","S","D","F","G","H","J","K","L","-","\n",
    "Z","X","C","V","B","N","M","_","+",".","\n", FOOTER
};
static const char *const symbols[] = {
    "!","@","#","$","%","^","&","*","(",")","\n",
    "-","_","=","+","[","]","{","}","/","\\","\n",
    ":",";","'","\"","<",">",",",".","?","|","\n",
    "~","`","_","-","+",".","=","/","@","#","\n", FOOTER
};

bool ms_keypad_is_open(void)
{
    return keypad.panel != NULL;
}

static void reset_on_close(lv_event_t *event)
{
    (void)event;
    mbedtls_platform_zeroize(&keypad, sizeof(keypad));
}

static void set_layout(lv_obj_t *keys, const char *const map[])
{
    lv_buttonmatrix_set_map(keys, map);
    lv_buttonmatrix_set_button_ctrl_all(keys, LV_BUTTONMATRIX_CTRL_NO_REPEAT |
                                               LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
}

static void input(lv_event_t *event)
{
    lv_obj_t *matrix = lv_event_get_target(event);
    uint32_t index = lv_buttonmatrix_get_selected_button(matrix);
    if (index == LV_BUTTONMATRIX_BUTTON_NONE) {
        return;
    }
    const char *key = lv_buttonmatrix_get_button_text(matrix, index);
    if (!key) {
        return;
    }
    if (!strcmp(key, "Cancel")) {
        lv_obj_delete(keypad.panel);
        return;
    }
    if (!strcmp(key, "Use key")) {
        esp_err_t result = ms_direct_set_key(keypad.draft);
        if (result == ESP_OK) {
            lv_obj_delete(keypad.panel);
        } else if (result != ESP_ERR_INVALID_ARG) {
            lv_label_set_text(keypad.prompt, "Save failed. Please try again.");
        } else {
            lv_label_set_text(keypad.prompt, "Enter your GLM API key first");
        }
        return;
    }
    if (!strcmp(key, "Clear key")) {
        esp_err_t result = ms_direct_clear_key();
        mbedtls_platform_zeroize(keypad.draft, sizeof(keypad.draft));
        keypad.length = 0;
        lv_label_set_text(keypad.prompt, result == ESP_OK ? "Key cleared" : "Clear failed. Please retry.");
        return;
    }
    if (!strcmp(key, "abc") || !strcmp(key, "ABC") || !strcmp(key, "#+=")) {
        set_layout(matrix, key[0] == 'a' ? lower : key[0] == 'A' ? upper : symbols);
        return;
    }
    if (!strcmp(key, "Del")) {
        if (keypad.length) {
            keypad.draft[--keypad.length] = 0;
        }
    } else if (keypad.length < MS_DIRECT_KEY_MAX && !key[1]) {
        keypad.draft[keypad.length++] = key[0];
    }
    lv_label_set_text_fmt(keypad.prompt, "********     %u / %u",
                          (unsigned)keypad.length, (unsigned)MS_DIRECT_KEY_MAX);
}

void ms_keypad_open(void)
{
    if (keypad.panel) {
        return;
    }
    lv_obj_t *panel = lv_obj_create(lv_layer_top());
    keypad.panel = panel;
    lv_obj_set_size(panel, LV_PCT(100), LV_PCT(100));
    lv_obj_center(panel);
    lv_obj_set_style_border_width(panel, 0, 0);
    lv_obj_set_style_radius(panel, 0, 0);
    lv_obj_set_style_pad_all(panel, 12, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x122c2a), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(panel, reset_on_close, LV_EVENT_DELETE, NULL);

    lv_obj_t *title = lv_label_create(panel);
#ifdef MS_DEVICE_VAULT
    lv_label_set_text(title, "GLM API key  /  set PIN in Settings to save");
#else
    lv_label_set_text(title, "GLM API key  /  this session only");
#endif
    lv_obj_set_style_text_color(title, lv_color_hex(0xffdfa3), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);
    keypad.prompt = lv_label_create(panel);
    lv_label_set_text(keypad.prompt, ms_direct_has_key() ? "Active key   /   enter replacement or clear"
                                                       : "Enter your standard API key");
    lv_obj_set_style_text_color(keypad.prompt, lv_color_hex(0xfff7e2), 0);
    lv_obj_align(keypad.prompt, LV_ALIGN_TOP_MID, 0, 40);

    lv_obj_t *keys = lv_buttonmatrix_create(panel);
    lv_obj_set_size(keys, LV_PCT(100), LV_PCT(84));
    lv_obj_align(keys, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(keys, 0, 0);
    lv_obj_set_style_pad_gap(keys, 5, 0);
    lv_obj_set_style_border_width(keys, 0, 0);
    lv_obj_set_style_bg_opa(keys, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(keys, lv_color_hex(0x294946), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keys, lv_color_hex(0xfff7e2), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_hex(0x936034), LV_PART_ITEMS | LV_STATE_PRESSED);
    set_layout(keys, lower);
    lv_obj_add_event_cb(keys, input, LV_EVENT_VALUE_CHANGED, NULL);
}
