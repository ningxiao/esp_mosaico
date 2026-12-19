#include "ms_ui.h"
#include <string.h>

static lv_obj_t *target(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_button_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    return obj;
}

lv_obj_t *ms_ui_pill(lv_obj_t *parent, int x, int y, int w, int h, uint32_t rgb, lv_opa_t opa)
{
    lv_obj_t *obj = target(parent, x, y, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(rgb), 0);
    lv_obj_set_style_bg_opa(obj, opa, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(MS_UI_COLOR_RIM), 0);
    lv_obj_set_style_border_opa(obj, 55, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_PRESSED);
    return obj;
}

lv_obj_t *ms_ui_icon(lv_obj_t *parent, const lv_image_dsc_t *src, uint32_t rgb)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_image_set_src(img, src);
    lv_obj_set_style_image_recolor(img, lv_color_hex(rgb), 0);
    lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
    lv_obj_center(img);
    return img;
}

lv_obj_t *ms_ui_key(lv_obj_t *parent, int cx, int cy, int size, const lv_image_dsc_t *src, bool accent)
{
    lv_obj_t *btn = target(parent, cx - size/2, cy - size/2, size, size);
    lv_obj_set_style_bg_color(btn, lv_color_hex(accent ? MS_UI_COLOR_GOLD : MS_UI_COLOR_CREAM), 0);
    lv_obj_set_style_bg_opa(btn, accent ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(accent ? MS_UI_COLOR_START : MS_UI_COLOR_CREAM), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, accent ? LV_OPA_COVER : LV_OPA_20, LV_STATE_PRESSED);
    ms_ui_icon(btn, src, accent ? MS_UI_COLOR_INK : MS_UI_COLOR_CREAM);
    return btn;
}

void ms_ui_recording(lv_obj_t *key, bool active)
{
    lv_color_t color = lv_color_hex(active ? MS_UI_COLOR_RECORD : MS_UI_COLOR_GOLD);
    lv_obj_set_style_bg_color(key, color, 0);
    lv_obj_set_style_bg_color(key, active ? color : lv_color_hex(MS_UI_COLOR_START), LV_STATE_PRESSED);
    lv_obj_set_style_image_recolor(lv_obj_get_child(key, 0),
                                   lv_color_hex(active ? MS_UI_COLOR_CREAM : MS_UI_COLOR_INK), 0);
}

lv_obj_t *ms_ui_primary(lv_obj_t *parent, int x, int y, const lv_image_dsc_t *icon,
                        const char *title, const lv_font_t *font)
{
    lv_obj_t *btn = target(parent, x, y, MS_UI_SIZE_WISH, MS_UI_SIZE_BUTTON);
    lv_obj_set_style_bg_image_src(btn, &ms_ui_primary_bg, 0);
    lv_obj_set_style_bg_image_opa(btn, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(btn, MS_UI_SIZE_GAP, 0);
    if (icon) ms_ui_icon(btn, icon, MS_UI_COLOR_WISH);
    lv_obj_t *label = lv_label_create(btn);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(MS_UI_COLOR_WISH), 0);
    lv_label_set_text(label, title);
    return btn;
}

void ms_ui_set_title(lv_obj_t *button, const char *title)
{
    lv_obj_t *caption = lv_obj_get_child(button, -1);
    if (strcmp(lv_label_get_text(caption), title)) lv_label_set_text(caption, title);
}
