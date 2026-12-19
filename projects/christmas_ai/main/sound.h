#pragma once
#include <stddef.h>
#include <stdatomic.h>
#include "esp_err.h"
#include "theater.h"

/* Once from app_main. All commands require task context. */
esp_err_t sound_init(void);
/* Publish the accepted theater action and any committed cut together. */
void sound_update(const theater *s, int previous_scene, const char *action);
void sound_drag(bool paused);

/* UI thread, nonblocking capture. Keep only one utterance in flight. */
esp_err_t sound_begin(void);
void sound_end(void);
void sound_cancel(void);

/* One network worker. After successful ASR call sound_speak or sound_cancel. */
esp_err_t sound_transcribe(char *text, size_t capacity);
esp_err_t sound_speak(const char *text, const atomic_bool *cancelled);
