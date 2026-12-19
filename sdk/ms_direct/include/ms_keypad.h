#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* LVGL thread only. The modal owns no persistent state. */
void ms_keypad_open(void);
bool ms_keypad_is_open(void);

#ifdef __cplusplus
}
#endif
