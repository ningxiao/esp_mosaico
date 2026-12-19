#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Isolated USB builds only. Register once, before iris_ota_support_start(). */
void ms_session_usb_register(void);

/* A manual entry or clear must invalidate an outstanding USB challenge. */
bool ms_session_empty(unsigned *generation);
esp_err_t ms_session_install(const char *key, unsigned generation);

#ifdef __cplusplus
}
#endif
