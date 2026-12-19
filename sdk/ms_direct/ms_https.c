#include "ms_private.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/platform_util.h"
#ifdef MS_SESSION_USB
#include "ms_session_usb.h"
#endif

#define KEY_PREFIX "Bearer "
#define IO_CHUNK 2048
#define MAX_AUDIO_BYTES (MS_DIRECT_PLAYBACK_HZ * 2 * 60)
#define REQUEST_BUDGET_US (90LL * 1000000)

#include "ms_credential_state.h"

static bool ready_for_tls(void)
{
    /* Check the clock before connecting; leave certificate validity to mbedTLS. */
    return ms_direct_online() && time(NULL) > 1704067200;
}

bool ms_direct_ready(void)
{
    return ready_for_tls() && ms_direct_has_key();
}

static esp_err_t set_auth(esp_http_client_handle_t client, unsigned *version)
{
    size_t len = sizeof(KEY_PREFIX) - 1 + sizeof(session_key);
    char *auth = malloc(len);
    if (!auth) {
        return ESP_ERR_NO_MEM;
    }
    memcpy(auth, KEY_PREFIX, sizeof(KEY_PREFIX) - 1);
    portENTER_CRITICAL(&key_lock);
    memcpy(auth + sizeof(KEY_PREFIX) - 1, session_key, sizeof(session_key));
    *version = key_version;
    portEXIT_CRITICAL(&key_lock);
    esp_err_t err = current_session(*version)
                        ? esp_http_client_set_header(client, "Authorization", auth)
                        : ESP_ERR_INVALID_STATE;
    mbedtls_platform_zeroize(auth, len);
    free(auth);
    return err;
}

static void remove_auth(esp_http_client_handle_t client)
{
    char *stored = NULL;
    if (esp_http_client_get_header(client, "Authorization", &stored) == ESP_OK && stored) {
        mbedtls_platform_zeroize(stored, strlen(stored));
        esp_http_client_delete_header(client, "Authorization");
    }
}

static esp_err_t on_header(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_HEADER && e->header_key && e->header_value &&
        !strcasecmp(e->header_key, "Content-Type")) {
        bool *is_pcm = e->user_data;
        *is_pcm = !strncasecmp(e->header_value, "audio/", 6) ||
                  !strncasecmp(e->header_value, "application/octet-stream", 24);
    }
    return ESP_OK;
}

static esp_err_t exchange(esp_http_client_handle_t client, const ms_request_t *r, bool *is_pcm)
{
    const int64_t deadline = esp_timer_get_time() + REQUEST_BUDGET_US;
    unsigned version = 0;
    const bool auth = r->content_type != NULL;
    int len = 0;
    for (size_t i = 0; i < r->count; ++i) {
        if (r->parts[i].len > (size_t)(INT_MAX - len)) {
            return ESP_ERR_INVALID_SIZE;
        }
        len += r->parts[i].len;
    }
    esp_err_t err;
    if (auth) {
        err = esp_http_client_set_header(client, "Content-Type", r->content_type);
        if (err != ESP_OK) {
            return err;
        }
        err = set_auth(client, &version);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = esp_http_client_open(client, len);
    if (auth) {
        remove_auth(client);
    }
    if (err != ESP_OK) {
        return err;
    }
    for (size_t i = 0; i < r->count; ++i) {
        const char *p = r->parts[i].data;
        size_t left = r->parts[i].len;
        while (left) {
            if (!current_session(version)) {
                return ESP_ERR_INVALID_STATE;
            }
            if (esp_timer_get_time() > deadline) {
                return ESP_ERR_TIMEOUT;
            }
            int n = esp_http_client_write(client, p, left > IO_CHUNK ? IO_CHUNK : left);
            if (n <= 0) {
                return ESP_FAIL;
            }
            p += n;
            left -= n;
        }
    }
    int64_t expected = esp_http_client_fetch_headers(client);
    if (expected < 0) {
        return expected == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_FAIL;
    }
    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        if (status == 401 || status == 403) {
            return ESP_ERR_NOT_ALLOWED;
        }
        return status == 429 ? ESP_ERR_NOT_FINISHED : ESP_ERR_INVALID_RESPONSE;
    }
    size_t limit = r->on_audio ? MAX_AUDIO_BYTES : MS_DIRECT_JSON_BYTES;
    if (expected > (int64_t)limit) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (r->on_audio && !*is_pcm) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    uint8_t *chunk = malloc(IO_CHUNK + 1);
    if (!chunk) {
        return ESP_ERR_NO_MEM;
    }
    size_t used = 0;
    int carry = 0;
    for (;;) {
        if (esp_timer_get_time() > deadline) {
            err = ESP_ERR_TIMEOUT;
            break;
        }
        int n = esp_http_client_read(client, (char *)chunk + carry, IO_CHUNK);
        if (auth && !current_session(version)) {
            err = ESP_ERR_INVALID_STATE;
            break;
        }
        if (n < 0) {
            err = n == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_FAIL;
            break;
        }
        if (!n) {
            if (!used || carry || !esp_http_client_is_complete_data_received(client)) {
                err = ESP_ERR_INVALID_RESPONSE;
            }
            break;
        }
        if (used + n > limit) {
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (r->on_audio) {
            int bytes = carry + n;
            if (!used && n >= 4 && !memcmp(chunk, "RIFF", 4)) {
                err = ESP_ERR_INVALID_RESPONSE; /* PCM requested, never play a WAV header */
                break;
            }
            if (bytes >= 2) {
                err = r->on_audio((const int16_t *)chunk, bytes / 2, r->ctx);
                if (err != ESP_OK) {
                    break;
                }
            }
            carry = bytes & 1;
            if (carry) {
                chunk[0] = chunk[bytes - 1];
            }
        } else {
            if (memchr(chunk, 0, n)) {
                err = ESP_ERR_INVALID_RESPONSE;
                break;
            }
            memcpy(r->json + used, chunk, n);
            r->json[used + n] = 0;
        }
        used += n;
    }
    mbedtls_platform_zeroize(chunk, IO_CHUNK + 1);
    free(chunk);
    return err;
}

esp_err_t ms_https(const ms_request_t *request)
{
    if (!ready_for_tls()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (request->content_type && strncmp(request->url, MS_DIRECT_URL "/", sizeof(MS_DIRECT_URL))) {
        return ESP_ERR_NOT_ALLOWED;
    }
    /* ESP-IDF's debug logging prints entire request headers, including Authorization. */
    if (esp_log_level_get("HTTP_CLIENT") >= ESP_LOG_DEBUG) {
        esp_log_level_set("HTTP_CLIENT", ESP_LOG_WARN);
        if (esp_log_level_get("HTTP_CLIENT") >= ESP_LOG_DEBUG) {
            return ESP_ERR_NOT_ALLOWED;
        }
    }
    bool is_pcm = false;
    esp_http_client_config_t config = {
        .url = request->url,
        .method = request->content_type ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .timeout_ms = 18000,
        .disable_auto_redirect = true,
        .event_handler = on_header,
        .user_data = &is_pcm,
        .buffer_size = IO_CHUNK,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = exchange(client, request, &is_pcm);
    esp_http_client_cleanup(client);
    return err;
}
