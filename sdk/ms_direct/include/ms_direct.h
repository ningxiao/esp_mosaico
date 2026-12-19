#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MS_DIRECT_KEY_MAX 256
#define MS_DIRECT_RECORD_HZ 16000
#define MS_DIRECT_RECORD_SECONDS 15
#define MS_DIRECT_PLAYBACK_HZ 24000

typedef struct {
    char text[512];
    char action[16];
    int value;
} ms_direct_reply_t;

typedef struct {
    float celsius;
    int code; /* WMO weather code */
    bool day;
} ms_direct_weather_t;

/* Buffer valid only during the callback. Return a non-OK code to stop playback. */
typedef esp_err_t (*ms_direct_audio_cb)(const int16_t *pcm, size_t samples, void *ctx);

/* Call from app_main after Recovery and NVS. Networking is optional, errors are nonfatal. */
esp_err_t ms_direct_start(void);
bool ms_direct_online(void);
bool ms_direct_has_key(void);
bool ms_direct_ready(void); /* station has IP, clock usable and key present */

/* Volatile by default. Only the isolated personal build stores a protected copy. */
esp_err_t ms_direct_set_key(const char *key);
esp_err_t ms_direct_clear_key(void);
#ifdef MS_DEVICE_VAULT
/* Startup probes presence only. Expensive operations run on a separate worker. */
void ms_direct_init_vault(void);
bool ms_direct_saved(void);
esp_err_t ms_direct_store_session(const char *password);
esp_err_t ms_direct_unlock(const char *password);
void ms_direct_lock(void);
bool ms_direct_storage_error(void);
#endif

/* Blocking worker calls. One consumer task, never invoke from a render/ISR callback. */
esp_err_t ms_direct_prompt(const char *system, const char *user, bool reasoning, char *out, size_t capacity);
/* Christmas scene adapter. Always recheck the action in the local application. */
esp_err_t ms_direct_chat(const char *text, ms_direct_reply_t *reply);
/* Input signed little-endian PCM, 16 kHz mono. samples is a count, not a byte size. */
esp_err_t ms_direct_asr(const int16_t *pcm, size_t samples, char *text, size_t capacity);
/* Delivers signed little-endian PCM, 24 kHz mono. */
typedef enum { MS_DIRECT_VOICE_TONGTONG, MS_DIRECT_VOICE_XIAOCHEN } ms_direct_voice_t;
esp_err_t ms_direct_tts_voice(const char *text, ms_direct_voice_t voice, ms_direct_audio_cb cb, void *ctx);
/* Backwards compatible default for callers without a voice preference. */
esp_err_t ms_direct_tts(const char *text, ms_direct_audio_cb cb, void *ctx);
/* Only call after the user opts in to send these coordinates to Open-Meteo. */
esp_err_t ms_direct_weather(double latitude, double longitude, ms_direct_weather_t *out);

#ifdef __cplusplus
}
#endif
