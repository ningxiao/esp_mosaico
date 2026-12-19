#pragma once

#include "ms_direct.h"

/* Private build only. Serialize callers after nvs_flash_init(). Run the
 * password operations on a worker. The caller must wipe its input buffers
 * and the loaded key. Missing records are safe to clear. */
esp_err_t ms_vault_probe(void);
esp_err_t ms_vault_save(const char *key, const char *password);
esp_err_t ms_vault_load(char key[MS_DIRECT_KEY_MAX + 1], const char *password);
esp_err_t ms_vault_clear(void);
