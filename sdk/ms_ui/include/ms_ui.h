#pragma once

#include "ms_ui_assets.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MS_UI_RGB565(rgb) ((((rgb) >> 8) & 0xf800u) | (((rgb) >> 5) & 0x07e0u) | (((rgb) >> 3) & 31u))

/** An unbound capsule. Pass a background color and opacity; callers own actions. */
lv_obj_t *ms_ui_pill(lv_obj_t *parent, int x, int y, int w, int h, uint32_t rgb, lv_opa_t opa);
/** Place an immutable A8 image in a control. Decorations never consume input. */
lv_obj_t *ms_ui_icon(lv_obj_t *parent, const lv_image_dsc_t *src, uint32_t rgb);
/** Circular touch target centered on (cx, cy), optionally with a gold fill. */
lv_obj_t *ms_ui_key(lv_obj_t *parent, int cx, int cy, int size,
                    const lv_image_dsc_t *src, bool accent);
/** Mark a voice key while recording. This only changes the visual state. */
void ms_ui_recording(lv_obj_t *key, bool active);
/** Create an accent pill, including its leading icon and centered title. */
lv_obj_t *ms_ui_primary(lv_obj_t *parent, int x, int y, const lv_image_dsc_t *icon,
                        const char *title, const lv_font_t *font);
/** The caption is copied by LVGL. Group centering follows the new text width. */
void ms_ui_set_title(lv_obj_t *button, const char *title);

#ifdef __cplusplus
}
#endif
