#pragma once

#include "esp_err.h"
#include "lvgl.h"
#include "theater.h"

#ifdef MS_THEATRE_DIAGNOSTICS
typedef struct {
    uint32_t overlap_us;
    bool partial, worker, hit, discarded;
} video_metrics;
video_metrics video_last_metrics(void);
#ifdef MS_RIVER_PROBE
const uint16_t *video_probe_front(void);
#endif
#endif

/* LVGL thread only. Retains its frame buffers for the application lifetime. */
esp_err_t video_open(lv_obj_t *screen);
esp_err_t video_present(const theater *state, int frame);
unsigned video_next_offset_ms(void);
/* During a drag the front and back buffers are both on screen. Pause
 * video_present until video_finish_slide releases one of them. */
esp_err_t video_preview(const theater *neighbor);
void video_slide(int offset, int direction);
void video_finish_slide(bool commit);
