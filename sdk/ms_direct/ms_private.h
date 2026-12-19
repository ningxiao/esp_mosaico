#pragma once

#include "ms_direct.h"

#define MS_DIRECT_URL "https://open.bigmodel.cn/api/paas/v4"
#define MS_DIRECT_BOUNDARY "----mosaico-voice-caa95c8737"
#define MS_DIRECT_JSON_BYTES 8192
#define MS_DIRECT_WAV_HEADER 44
#define MS_DIRECT_TEXT_BYTES 1024

typedef struct {
    const void *data;
    size_t len;
} ms_span_t;

typedef struct {
    const char *url;
    const char *content_type; /* NULL only for public weather GET */
    const ms_span_t *parts;
    size_t count;
    char *json; /* MS_DIRECT_JSON_BYTES + 1, or NULL for PCM */
    ms_direct_audio_cb on_audio;
    void *ctx;
} ms_request_t;

bool ms_action_allowed(const char *name, int value);
bool ms_key_valid(const char *key);
bool ms_wav_header(uint8_t *out, size_t samples);
esp_err_t ms_https(const ms_request_t *request);
