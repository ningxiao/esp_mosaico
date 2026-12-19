// Deterministic interleavings for the actual UI, cloud worker and audio states.
// No threads, I2S, microphones, sessions or sockets are started.
#pragma once

#include <math.h>

typedef void *SemaphoreHandle_t;
typedef uint32_t TickType_t;
typedef int esp_codec_dev_handle_t;
typedef struct { int sample_rate, bits_per_sample, channel; } esp_codec_dev_sample_info_t;
static bool audio_locked;
static TickType_t audio_time;
static void audio_wait(TickType_t ticks);
static int host_audio_write(esp_codec_dev_handle_t speaker, const int16_t *pcm, size_t bytes);
#define xSemaphoreCreateMutex() (&audio_locked)
#define xSemaphoreTake(...) do { CHECK(!audio_locked); audio_locked = true; } while (0)
#define xSemaphoreGive(...) do { CHECK(audio_locked); audio_locked = false; } while (0)
#define vSemaphoreDelete(...)
#define pdMS_TO_TICKS(ms) ((ms) / 10)
#define xTaskGetTickCount() audio_time
#define vTaskDelay(ticks) audio_wait(ticks)
#define heap_caps_calloc(n, size, flags) calloc(n, size)
#define heap_caps_free free
#define bsp_audio_codec_microphone_init() 1
#define bsp_audio_codec_speaker_init() 2
#define ESP_CODEC_DEV_OK 0
#define esp_codec_dev_open(handle, fmt) ((void)(fmt), ESP_CODEC_DEV_OK)
#define esp_codec_dev_close(...)
#define esp_codec_dev_set_in_gain(...) ESP_CODEC_DEV_OK
#define esp_codec_dev_set_out_vol(...) ESP_CODEC_DEV_OK
#define esp_codec_dev_read(...) ESP_FAIL
#define esp_codec_dev_write(handle, pcm, bytes) host_audio_write(handle, pcm, bytes)
#include "sound.c"

static void audio_wait(TickType_t ticks)
{
    audio_time += ticks;
    lock();
    advance_audio_state();
    unlock();
}

static struct {
    request job;
    response replies[2];
    unsigned count, chats, speaks;
    bool queued, full, fail_chat, dismiss_after_reply, long_speech;
    bool fail_speech, mute_action, mute_during_asr, toggle_during_speech;
} cloud;

// Synthetic codec and network data only. Retain counts, never audio or transcripts.
static struct {
    bool active;
    unsigned asr_calls;
    size_t played, stop_after;
} stream_probe;

static int host_audio_write(esp_codec_dev_handle_t speaker, const int16_t *pcm, size_t bytes)
{
    CHECK(!audio_locked && speaker == audio.speaker && pcm == audio.io);
    CHECK(bytes && bytes % sizeof(*pcm) == 0 && bytes <= BLOCK * sizeof(*pcm));
    if (stream_probe.active) {
        CHECK(audio.mode == SPEAKING && !audio.cancelled);
        for (size_t i = 0; i < bytes / sizeof(*pcm); ++i)
            CHECK(pcm[i] == (int16_t)(stream_probe.played++ % 997));
        if (stream_probe.stop_after && stream_probe.played >= stream_probe.stop_after)
            sound_cancel();
    }
    return ESP_CODEC_DEV_OK;
}

int host_send(QueueHandle_t queue, const void *item)
{
    if (queue == ui.requests) {
        // Observe the state a second core can see immediately on publication.
        CHECK(ui.busy && !ui.dismissed && !cloud.queued);
        CHECK(ui.stop_speech == (!ui.audio || !ui.narration || !ui.room.volume));
        if (cloud.full) return 0;
        cloud.job = *(const request *)item;
        cloud.queued = true;
    } else {
        CHECK(queue == ui.replies && cloud.count < 2);
        const response *reply = item;
        if (reply->finished) CHECK(audio.mode != THINKING && audio.mode != SPEAKING);
        cloud.replies[cloud.count++] = *reply;
        if (!reply->finished && cloud.dismiss_after_reply) {
            tap(240, 100);
            CHECK(ui.dismissed && ui.stop_speech);
        }
    }
    return pdTRUE;
}

int host_receive(QueueHandle_t queue, void *item)
{
    if (queue == ui.requests) {
        if (!cloud.queued) return 0;
        *(request *)item = cloud.job;
        cloud.queued = false;
    } else {
        CHECK(queue == ui.replies);
        if (!cloud.count) return 0;
        *(response *)item = cloud.replies[0];
        if (--cloud.count) cloud.replies[0] = cloud.replies[1];
    }
    return pdTRUE;
}

esp_err_t ms_direct_asr(const int16_t *pcm, size_t samples, char *out, size_t capacity)
{
    CHECK(!audio_locked && pcm == audio.record && samples >= MS_DIRECT_RECORD_HZ / 10);
    if (stream_probe.active) {
        ++stream_probe.asr_calls;
        CHECK(audio.mode == ASR && samples == MS_DIRECT_RECORD_HZ);
        // First half is a 1 kHz tone (16 samples/period). The 10 kHz tone in
        // the second half must be filtered out before resampling to 16 kHz.
        int peak = 0;
        for (size_t i = RECORD_BLOCK; i < samples / 2; ++i) {
            CHECK(pcm[i] == pcm[i-16]);
            if (pcm[i] > peak) peak = pcm[i];
        }
        CHECK(peak > 11700 && peak < 12300);
        for (size_t i = samples / 2 + RECORD_BLOCK; i < samples; ++i)
            CHECK(abs(pcm[i]) < 30);
    }
    if (cloud.mute_during_asr) {
        int level = ui.room.volume;
        apply("volume", 0);
        apply("volume", level);
        CHECK(ui.stop_speech && !ui.dismissed && !audio.cancelled);
    }
    snprintf(out, capacity, "test");
    return ESP_OK;
}

esp_err_t ms_direct_chat(const char *input, ms_direct_reply_t *reply)
{
    CHECK(!audio_locked && *input);
    ++cloud.chats;
    if (cloud.fail_chat) return ESP_FAIL;
    strcpy(reply->text, "test");
    strcpy(reply->action, cloud.mute_action ? "volume" : "noop");
    return ESP_OK;
}

esp_err_t ms_direct_tts_voice(const char *text, ms_direct_voice_t voice,
                              ms_direct_audio_cb cb, void *ctx)
{
    CHECK(!audio_locked && !strcmp(text, "test") && audio.mode == SPEAKING && !audio.cue);
    CHECK(voice == MS_DIRECT_VOICE_XIAOCHEN && audio.volume > 0);
    if (stream_probe.active) {
        // Network spans intentionally straddle 10 ms codec boundaries.
        int16_t chunk[997];
        for (size_t i = 0; i < 997; ++i) chunk[i] = (int16_t)i;
        size_t remaining = 36 * MS_DIRECT_PLAYBACK_HZ;
        while (remaining) {
            size_t count = remaining > 997 ? 997 : remaining;
            esp_err_t rc = cb(chunk, count, ctx);
            if (rc != ESP_OK) {
                size_t played = stream_probe.played;
                CHECK(cb(chunk, count, ctx) == ESP_ERR_INVALID_STATE);
                CHECK(stream_probe.played == played);
                return rc;
            }
            remaining -= count;
        }
        return ESP_OK;
    }
    CHECK(!ui.stop_speech);
    ++cloud.speaks;
    if (cloud.fail_speech) return ESP_FAIL;
    const int16_t pcm[BLOCK] = {0};
    if (cloud.toggle_during_speech) {
        CHECK(cb(pcm, BLOCK, ctx) == ESP_OK);
        tap(240, 420);
        CHECK(ui.panel_type == LETTER);
        tap(142, 412);
        CHECK(!ui.narration && ui.stop_speech && !ui.dismissed);
        tap(142, 412);
        tap(410, 175);
        CHECK(ui.narration && ui.stop_speech && cb(pcm, BLOCK, ctx) != ESP_OK);
        return ESP_ERR_INVALID_STATE;
    }
    if (cloud.long_speech) {
        update_cloud();
        advance(10100);
        CHECK(ui.busy && !lv_obj_has_flag(ui.toast, LV_OBJ_FLAG_HIDDEN));
        tap(240, 100);
        CHECK(ui.stop_speech && cb(pcm, BLOCK, ctx) != ESP_OK);
        return ESP_ERR_INVALID_STATE;
    }
    return cb(pcm, BLOCK, ctx);
}

static void check_text_reply(unsigned expected_speech)
{
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && !ui.dismissed && cloud.speaks == expected_speech);
    CHECK(!lv_obj_has_flag(ui.toast, LV_OBJ_FLAG_HIDDEN) && !strcmp(lv_label_get_text(ui.toast), "test"));
    CHECK(audio.mode == IDLE && audio.playing && !audio_locked);
}

static void test_narration(void)
{
    unsigned speaks = cloud.speaks;
    int level = ui.room.volume;
    show_controls(true);
    tap(240, 420);
    CHECK(ui.panel_type == LETTER && ui.narration);
    tap(142, 412);
    CHECK(!ui.narration && ui.room.volume == level && ui.room.playing);
    tap(240, 280);
    CHECK(ui.busy && ui.stop_speech && !ui.dismissed);
    check_text_reply(speaks);
    tap(240, 420);
    tap(142, 412);
    CHECK(ui.narration);
    tap(332, 412);
    CHECK(ui.panel_type == SETTINGS);
    tap(410, 175);

    // Neither an unmute nor a late ASR result may re-enable this request.
    apply("volume", 0);
    submit(WISH, 0);
    apply("volume", level);
    check_text_reply(speaks);
    cloud.mute_during_asr = true;
    begin_voice(true);
    audio.samples = MS_DIRECT_RECORD_HZ / 10;
    end_voice();
    check_text_reply(speaks);
    cloud.mute_during_asr = false;
    cloud.mute_action = true;
    submit(WISH, 0);
    check_text_reply(speaks);
    CHECK(ui.room.volume == 0);
    cloud.mute_action = false;
    apply("volume", level);
    ui.audio = false;
    submit(WISH, 0);
    check_text_reply(speaks);
    ui.audio = true;

    cloud.toggle_during_speech = true;
    submit(WISH, 0);
    check_text_reply(++speaks);
    cloud.toggle_during_speech = false;
    cloud.fail_speech = true;
    submit(WISH, 0);
    check_text_reply(++speaks);
    cloud.fail_speech = false;
    submit(WISH, 0);
    check_text_reply(++speaks);
    puts("LVGL narration passed: Xiaochen, toggle, mute, ASR, late PCM, text fallback and music state");
}

static void test_speech_stream(void)
{
    CHECK(audio.mode == IDLE && audio.playing && audio.volume);
    stream_probe.active = true;
    stream_probe.asr_calls = 0;
    char transcript[16];
    // Feed the same 24 kHz input blocks the real recorder receives after preroll.
    CHECK(sound_begin() == ESP_OK);
    for (int b = 0; b < 100; ++b) {
        int cycles = b < 50 ? 10 : 100;
        for (int i = 0; i < BLOCK; ++i)
            audio.io[HISTORY + i] = (int16_t)lround(12000 * sin(6.283185307179586 * cycles * i / BLOCK));
        store_block();
    }
    sound_end();
    CHECK(sound_transcribe(transcript, sizeof transcript) == ESP_OK && !strcmp(transcript, "test"));
    CHECK(stream_probe.asr_calls == 1 && audio.mode == THINKING && !audio.samples);
    for (int i = 0; i < MS_DIRECT_RECORD_HZ; ++i) CHECK(!audio.record[i]);

    atomic_bool stop = false;
    stream_probe.played = stream_probe.stop_after = 0;
    CHECK(sound_speak(transcript, &stop) == ESP_OK);
    CHECK(stream_probe.played == 36 * MS_DIRECT_PLAYBACK_HZ);
    CHECK(audio.mode == IDLE && audio.playing && !audio_locked);
    stream_probe.played = 0;
    stream_probe.stop_after = 17 * MS_DIRECT_PLAYBACK_HZ;
    CHECK(sound_speak(transcript, &stop) == ESP_ERR_INVALID_STATE);
    CHECK(stream_probe.played >= stream_probe.stop_after &&
          stream_probe.played < stream_probe.stop_after + BLOCK);
    CHECK(audio.mode == IDLE && audio.playing && !audio_locked);
    for (int i = 0; i < HISTORY + BLOCK; ++i) CHECK(!audio.io[i]);
    // A new recording can start immediately. A single short block stays local.
    CHECK(sound_begin() == ESP_OK);
    store_block();
    sound_end();
    CHECK(sound_transcribe(transcript, sizeof transcript) == ESP_ERR_INVALID_SIZE);
    CHECK(stream_probe.asr_calls == 1 && !*transcript && !audio.samples && audio.mode == IDLE);
    stream_probe.active = false;
    puts("LVGL speech stream passed: 24->16 kHz, 36s PCM, 17s interruption, late data, cleanup");
}

static void test_cloud(void)
{
    host_online = true;
    apply("home", 0);
    submit(STORY, 0);
    advance(50);
    CHECK(ui.busy && !lv_obj_has_flag(ui.toast, LV_OBJ_FLAG_HIDDEN));
    tap(240, 100);
    CHECK(ui.stop_speech);
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && !cloud.chats);

    // Cancel after the reply is published but before sound_speak takes ownership.
    cloud.dismiss_after_reply = true;
    submit(WISH, 0);
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && !cloud.speaks && cloud.chats == 1);
    cloud.dismiss_after_reply = false;
    apply("outside", 0);
    apply("home", 0);
    CHECK(audio.playing && audio.cue == CUE_HOME);
    submit(WISH, 0);
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && !ui.stop_speech && cloud.speaks == 1 && audio.mode == IDLE && !audio.cue);

    cloud.long_speech = true;
    submit(STORY, 0);
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && ui.stop_speech && cloud.speaks == 2 && audio.mode == IDLE);
    cloud.long_speech = false;
    apply("play", 0);
    apply("replay", 0);
    CHECK(audio.opening && audio.cue == CUE_ARRIVAL);
    submit(WISH, 0);
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && cloud.speaks == 3 && !audio.opening && !audio.cue);
    apply("next", 0);
    CHECK(!audio.cue);
    apply("home", 0);
    apply("play", 1);
    test_narration();

    begin_voice(true);
    CHECK(ui.recording);
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(ui.mic, 0), lv_color_hex(MS_UI_COLOR_RECORD)));
    lv_obj_send_event(ui.mic, LV_EVENT_PRESS_LOST, NULL);
    CHECK(!ui.recording && !cloud.queued && audio.cancelled);
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(ui.mic, 0), lv_color_hex(MS_UI_COLOR_GOLD)));
    audio_wait(1);
    cloud.full = true;
    begin_voice(true);
    audio.samples = CAPACITY;
    audio.record[CAPACITY - 1] = 1;
    audio_wait(1);
    sound_end();
    audio_wait(1);
    end_voice();
    CHECK(!ui.busy && audio.mode == DISCARD && audio.samples == CAPACITY);
    audio_wait(1);
    CHECK(audio.mode == IDLE && !audio.samples && !audio.record[CAPACITY - 1]);

    cloud.full = false;
    cloud.fail_chat = true;
    begin_voice(true);
    audio.samples = MS_DIRECT_RECORD_HZ / 10;
    end_voice();
    cloud_task(NULL);
    update_cloud();
    CHECK(!ui.busy && !cloud.count && audio.mode == IDLE && !audio_locked);
    test_speech_stream();
    host_online = false;
    puts("LVGL cloud passed: cancel, retry, TTS handoff, long speech, lost touch, queue full, ASR cleanup");
}
