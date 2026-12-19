#pragma once

// Private to ms_https.c. Only the HTTP client can read a credential.
// Storage and crypto must never execute inside the short RAM critical section.
static portMUX_TYPE key_lock = portMUX_INITIALIZER_UNLOCKED;
static char session_key[MS_DIRECT_KEY_MAX + 1];
static unsigned key_version;

static void replace_session(const char *key)
{
    size_t len = key ? strlen(key) : 0;
    portENTER_CRITICAL(&key_lock);
    mbedtls_platform_zeroize(session_key, sizeof(session_key));
    if (len) memcpy(session_key, key, len);
    ++key_version;
    portEXIT_CRITICAL(&key_lock);
}

bool ms_direct_has_key(void)
{
    portENTER_CRITICAL(&key_lock);
    bool present = session_key[0] != 0;
    portEXIT_CRITICAL(&key_lock);
    return present;
}

static bool current_session(unsigned version)
{
    portENTER_CRITICAL(&key_lock);
    bool current = session_key[0] != 0 && version == key_version;
    portEXIT_CRITICAL(&key_lock);
    return current;
}

#ifdef MS_DEVICE_VAULT
#include <stdatomic.h>
#include "ms_vault.h"

static atomic_bool vault_present, vault_error;

void ms_direct_init_vault(void)
{
    esp_err_t err = ms_vault_probe();
    atomic_store(&vault_present, err == ESP_OK);
    atomic_store(&vault_error, err != ESP_OK && err != ESP_ERR_NOT_FOUND);
}

bool ms_direct_saved(void)
{
    return atomic_load(&vault_present);
}

bool ms_direct_storage_error(void)
{
    return atomic_load(&vault_error);
}

static bool may_import(void)
{
    return !ms_direct_saved() && !ms_direct_storage_error();
}

// Only the modal can save, unlock, lock or clear. During these operations
// either a RAM key or a stored record prevents any new USB challenge.
esp_err_t ms_direct_store_session(const char *password)
{
    if (!may_import() || !ms_direct_has_key()) return ESP_ERR_INVALID_STATE;
    char key[sizeof(session_key)];
    portENTER_CRITICAL(&key_lock);
    memcpy(key, session_key, sizeof(key));
    portEXIT_CRITICAL(&key_lock);
    esp_err_t err = ms_vault_save(key, password);
    mbedtls_platform_zeroize(key, sizeof(key));
    ms_direct_init_vault();
    return err;
}

esp_err_t ms_direct_unlock(const char *password)
{
    if (!ms_direct_saved() || ms_direct_has_key()) return ESP_ERR_INVALID_STATE;
    char key[sizeof(session_key)] = {0};
    esp_err_t err = ms_vault_load(key, password);
    if (err == ESP_OK) replace_session(key);
    mbedtls_platform_zeroize(key, sizeof(key));
    return err;
}

void ms_direct_lock(void)
{
    replace_session(NULL);
}
#endif

#ifdef MS_SESSION_USB
bool ms_session_empty(unsigned *generation)
{
    portENTER_CRITICAL(&key_lock);
    bool empty = !session_key[0];
    *generation = key_version;
    portEXIT_CRITICAL(&key_lock);
#ifdef MS_DEVICE_VAULT
    return empty && may_import();
#else
    return empty;
#endif
}

esp_err_t ms_session_install(const char *key, unsigned generation)
{
    if (!ms_key_valid(key)) return ESP_ERR_INVALID_ARG;
#ifdef MS_DEVICE_VAULT
    if (!may_import()) return ESP_ERR_INVALID_STATE;
#endif
    size_t len = strlen(key);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&key_lock);
    if (!session_key[0] && key_version == generation) {
        memcpy(session_key, key, len + 1);
        ++key_version;
        result = ESP_OK;
    }
    portEXIT_CRITICAL(&key_lock);
    return result;
}
#endif

esp_err_t ms_direct_set_key(const char *key)
{
    if (!ms_key_valid(key)) return ESP_ERR_INVALID_ARG;
#ifdef MS_DEVICE_VAULT
    if (!may_import()) return ESP_ERR_INVALID_STATE;
#endif
    replace_session(key);
    return ESP_OK;
}

esp_err_t ms_direct_clear_key(void)
{
#ifdef MS_DEVICE_VAULT
    atomic_store(&vault_error, true);
    replace_session(NULL);
    esp_err_t err = ms_vault_clear();
    if (err == ESP_OK) atomic_store(&vault_present, false);
    atomic_store(&vault_error, err != ESP_OK);
    return err;
#else
    replace_session(NULL);
    return ESP_OK;
#endif
}
