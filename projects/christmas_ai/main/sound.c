#include "sound.h"

#include <string.h>
#include "bsp/audio.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ms_direct.h"

/* Both directions share the ES8311 clock. Playback stays at native GLM TTS
 * and music-box rate. Convert 10 ms of mic input per block for GLM ASR. */
enum {
    BLOCK = MS_DIRECT_PLAYBACK_HZ / 100,
    RECORD_BLOCK = MS_DIRECT_RECORD_HZ / 100,
    CAPACITY = MS_DIRECT_RECORD_SECONDS * MS_DIRECT_RECORD_HZ,
    HISTORY = 22,
    /* Discard pre-press samples in the BSP's six 240-frame RX descriptors. */
    PREROLL = 6,
};
_Static_assert(BLOCK == 240 && RECORD_BLOCK == 160, "PCM converter expects 24 to 16 kHz");

typedef enum { IDLE, RECORDING, RECORDED, DISCARD, ASR, THINKING, HANDOFF, SPEAKING } phase;
static struct {
    SemaphoreHandle_t lock;
    esp_codec_dev_handle_t mic, speaker;
    int16_t *record;
    int16_t io[HISTORY + BLOCK];
    size_t samples;
    esp_err_t record_error;
    phase mode;
    bool end, cancelled;
    int preroll;
    int music, volume;
    bool playing;
    int cue, cue_position;
    bool dragging, opening;
} audio;

/* Two windowed-sinc phases, 7.2 kHz cutoff at 24 kHz, Q15. Absolute coefficient
 * sums below 65536 keep the 16-bit input accumulation in signed 32 bits. */
static int16_t lowpass(const int16_t *p, unsigned half) {
    static const int16_t coeff[2][HISTORY] = {
        {0,-169,183,305,-784,0,1813,-1719,-2841,9732,19656,9732,-2841,-1719,
         1813,0,-784,305,183,-169,0,72},
        {68,-108,-73,405,-203,-828,1255,726,-3701,2058,16785,16785,2058,
         -3701,726,1255,-828,-203,405,-73,-108,68}
    };
    int32_t y = 0;
    for (int i = 0; i < HISTORY; i++) y += p[i] * coeff[half][i];
    y /= 32768;
    if (y > INT16_MAX) return INT16_MAX;
    if (y < INT16_MIN) return INT16_MIN;
    return (int16_t)y;
}

static void store_block(void) {
    for (size_t i = 0; i < BLOCK; i += 3) {
        audio.record[audio.samples++] = lowpass(audio.io + i, 0);
        audio.record[audio.samples++] = lowpass(audio.io + i + 1, 1);
    }
    memmove(audio.io, audio.io + BLOCK, HISTORY * sizeof(int16_t));
}

/* Only call when the recorder has yielded ownership. */
static void clear_record(void) {
    volatile int16_t *p = audio.record;
    for (size_t i = 0; i < audio.samples; ++i) p[i] = 0;
    audio.samples = 0;
    memset(audio.io, 0, sizeof audio.io);
}

static void lock(void) { xSemaphoreTake(audio.lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(audio.lock); }

/* Called by the audio task with the mutex held, between codec operations. */
static void advance_audio_state(void) {
    if (audio.mode == HANDOFF) audio.mode = SPEAKING;
    if (audio.mode == RECORDING && audio.end)
        audio.mode = audio.cancelled ? DISCARD : RECORDED;
    if (audio.mode == DISCARD) {
        // Keep ownership while scrubbing up to 480 kB of PSRAM, never the UI lock.
        unlock();
        clear_record();
        lock();
        audio.mode = IDLE;
    }
}

/* Natural tail silence keeps the second phrase armed. An interruption
 * cancels both phrases, even in that short gap. Caller holds the lock. */
static void cancel_cue(void) {
    audio.cue = CUE_NONE;
    audio.opening = false;
}

/* Reserve a single block under the lock. Never advance a new scene's
 * cursor after the codec yields or keep the UI waiting during mixing. */
static int next_cue_block(int *offset) {
    *offset = audio.cue_position;
    if (!audio.cue || audio.mode != IDLE || audio.dragging) return CUE_NONE;
    int cue = audio.cue;
    audio.cue_position += BLOCK;
    if (audio.cue_position >= cue_length(cue)) audio.cue = CUE_NONE;
    return cue;
}

/* Audio task owns the codec except while SPEAKING, when the network worker
 * streams PCM. All I/O is outside the state lock. */
static void audio_task(void *arg) {
    (void)arg;
    int track = -1, position = 0, volume = -1;
    for (;;) {
        lock();
        advance_audio_state();
        phase mode = audio.mode;
        bool play = audio.playing;
        int song = audio.music, level = audio.volume;
        int offset, cue = next_cue_block(&offset);
        unlock();

        if (mode == RECORDING) {
            int rc = esp_codec_dev_read(audio.mic, audio.io + HISTORY, BLOCK * sizeof(int16_t));
            lock();
            if (rc != ESP_CODEC_DEV_OK) {
                audio.record_error = ESP_FAIL;
                audio.end = true;
            } else if (audio.preroll > 0) {
                audio.preroll--;
                memset(audio.io, 0, sizeof audio.io);
            } else if (!audio.end) {
                store_block();
                if (audio.samples >= CAPACITY) audio.end = true;
            }
            unlock();
        } else if (mode == IDLE && (play || cue)) {
            bool music = play && score_length(song) > 0;
            if (music && track != song) {
                track = song;
                position = 0;
            }
            if (volume != level) {
                if (esp_codec_dev_set_out_vol(audio.speaker, level) == ESP_CODEC_DEV_OK) volume = level;
            }
            if (music && level && level == volume) score_play(track, position, audio.io, BLOCK);
            else memset(audio.io, 0, BLOCK * sizeof(int16_t));
            if (cue && level && level == volume) cue_mix(cue, offset, audio.io, BLOCK);
            if (esp_codec_dev_write(audio.speaker, audio.io, BLOCK * sizeof(int16_t)) == ESP_CODEC_DEV_OK) {
                if (music) position = (position + BLOCK) % score_length(track);
            } else {
                // Don't replay late snow impacts after an output stall.
                lock();
                if (audio.cue == cue && audio.cue_position == offset + BLOCK)
                    cancel_cue();
                unlock();
                vTaskDelay(pdMS_TO_TICKS(50));
            }
        } else {
            volume = -1;  /* Reapply after TTS. */
            vTaskDelay(pdMS_TO_TICKS(10) + 1);
        }
    }
}

esp_err_t sound_init(void) {
    if (audio.lock) return ESP_ERR_INVALID_STATE;
    audio.lock = xSemaphoreCreateMutex();
    if (!audio.lock) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_ERR_NO_MEM;
    audio.record = heap_caps_calloc(CAPACITY, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!audio.record) goto fail;
    err = ESP_FAIL;
    audio.mic = bsp_audio_codec_microphone_init();
    audio.speaker = bsp_audio_codec_speaker_init();
    if (!audio.mic || !audio.speaker) goto fail;
    esp_codec_dev_sample_info_t fmt = {
        .sample_rate = MS_DIRECT_PLAYBACK_HZ, .bits_per_sample = 16, .channel = 1
    };
    if (esp_codec_dev_open(audio.mic, &fmt) != ESP_CODEC_DEV_OK) goto fail;
    if (esp_codec_dev_open(audio.speaker, &fmt) != ESP_CODEC_DEV_OK) goto close_mic;
    audio.volume = 45;
    if (esp_codec_dev_set_in_gain(audio.mic, 30.0f) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_set_out_vol(audio.speaker, audio.volume) != ESP_CODEC_DEV_OK) goto close_spk;
    if (xTaskCreate(audio_task, "music", 4096, NULL, 6, NULL) == pdPASS) return ESP_OK;
    err = ESP_ERR_NO_MEM;
close_spk:
    esp_codec_dev_close(audio.speaker);
close_mic:
    esp_codec_dev_close(audio.mic);
fail:
    heap_caps_free(audio.record);
    vSemaphoreDelete(audio.lock);
    audio.lock = NULL;
    return err;
}

void sound_update(const theater *s, int previous_scene, const char *action) {
    if (!audio.lock || !s || !action) return;
    bool restart = !strcmp(action, "replay");
    bool segue = previous_scene == ARRIVAL && s->scene == LIGHT_UP && !strcmp(action, "next");
    bool manual = s->playing || !strcmp(action, "play");
    lock();
    audio.playing = s->playing;
    audio.music = s->music;
    audio.volume = s->volume;
    if (!audio.volume || (audio.opening && manual)) cancel_cue();
    if (restart || previous_scene != s->scene) {
        bool opening = !manual && (restart || (segue && audio.opening));
        cancel_cue();
        if (audio.mode == IDLE && audio.volume) {
            audio.opening = opening;
            audio.cue = opening ? opening_cue(s->scene) : scene_cue(previous_scene, s->scene);
        }
        audio.cue_position = 0;
        audio.dragging = false;
    }
    unlock();
}

void sound_drag(bool paused) {
    if (!audio.lock) return;
    lock();
    audio.dragging = paused;
    unlock();
}

esp_err_t sound_begin(void) {
    if (!audio.lock) return ESP_ERR_INVALID_STATE;
    lock();
    bool available = audio.mode == IDLE;
    if (available) {
        cancel_cue();
        audio.mode = RECORDING;
        audio.preroll = PREROLL;
        audio.cancelled = audio.end = false;
        audio.record_error = ESP_OK;
    }
    unlock();
    return available ? ESP_OK : ESP_ERR_INVALID_STATE;
}

void sound_end(void) {
    if (!audio.lock) return;
    lock();
    if (audio.mode == RECORDING) audio.end = true;
    unlock();
}

void sound_cancel(void) {
    if (!audio.lock) return;
    lock();
    audio.cancelled = audio.end = true;
    if (audio.mode == RECORDED) audio.mode = DISCARD;
    if (audio.mode == THINKING) audio.mode = IDLE;
    unlock();
}

esp_err_t sound_transcribe(char *text, size_t capacity) {
    if (!audio.lock) return ESP_ERR_INVALID_STATE;
    if (!text || !capacity) return ESP_ERR_INVALID_ARG;
    *text = 0;
    TickType_t now = xTaskGetTickCount();
    lock();
    while (audio.mode == RECORDING) {
        unlock();
        if (xTaskGetTickCount() - now >= pdMS_TO_TICKS((MS_DIRECT_RECORD_SECONDS + 1) * 1000)) {
            sound_cancel();
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
        lock();
    }
    if (audio.mode != RECORDED) {
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    audio.mode = ASR;
    esp_err_t rc = audio.record_error;
    unlock();
    if (rc == ESP_OK && audio.samples < MS_DIRECT_RECORD_HZ / 10) rc = ESP_ERR_INVALID_SIZE;
    if (rc == ESP_OK) rc = ms_direct_asr(audio.record, audio.samples, text, capacity);
    clear_record();
    lock();
    if (audio.cancelled) rc = ESP_ERR_INVALID_STATE;
    if (rc != ESP_OK) *text = 0;
    audio.mode = rc == ESP_OK ? THINKING : IDLE;
    unlock();
    return rc;
}

static esp_err_t speak_chunk(const int16_t *pcm, size_t n, void *ctx) {
    const atomic_bool *cancelled = ctx;
    while (n) {
        lock();
        bool stop = audio.cancelled;
        unlock();
        if (stop || *cancelled) return ESP_ERR_INVALID_STATE;
        size_t count = n > BLOCK ? BLOCK : n;
        /* The codec is allowed to modify its input for software volume. */
        memcpy(audio.io, pcm, count * sizeof(int16_t));
        if (esp_codec_dev_write(audio.speaker, audio.io, count * sizeof(int16_t)) != ESP_CODEC_DEV_OK)
            return ESP_FAIL;
        pcm += count;
        n -= count;
    }
    return ESP_OK;
}

esp_err_t sound_speak(const char *text, const atomic_bool *cancelled) {
    if (!audio.lock) return ESP_ERR_INVALID_STATE;
    if (!text || !*text || !cancelled) {
        sound_cancel();
        return ESP_ERR_INVALID_ARG;
    }
    lock();
    // Dismiss may have run between publishing the answer and taking this lock.
    if (*cancelled || (audio.mode != THINKING && audio.mode != IDLE)) {
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    cancel_cue();
    audio.mode = HANDOFF;
    audio.cancelled = false;
    TickType_t start = xTaskGetTickCount();
    while (audio.mode == HANDOFF && !audio.cancelled) {
        unlock();
        vTaskDelay(1);
        lock();
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS(1000)) {
            audio.mode = IDLE;
            unlock();
            return ESP_ERR_TIMEOUT;
        }
    }
    if (audio.cancelled || *cancelled) {
        audio.mode = IDLE;
        unlock();
        return ESP_ERR_INVALID_STATE;
    }
    int level = audio.volume;
    unlock();
    esp_err_t rc = ESP_FAIL;
    if (esp_codec_dev_set_out_vol(audio.speaker, level) == ESP_CODEC_DEV_OK)
        rc = *cancelled || !level ? ESP_ERR_INVALID_STATE :
             ms_direct_tts_voice(text, MS_DIRECT_VOICE_XIAOCHEN, speak_chunk, (void *)cancelled);
    lock();
    memset(audio.io, 0, sizeof audio.io);
    audio.mode = IDLE;
    unlock();
    return rc;
}
