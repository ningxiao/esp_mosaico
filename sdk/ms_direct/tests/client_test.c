#include "ms_private.h"
#include "cJSON.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define FIELD(x, y) cJSON_GetObjectItemCaseSensitive(x, y)
#define STRING(x, y) cJSON_GetStringValue(FIELD(x, y))

static const char query[] = "Snow \"globe\"\n关灯";
static const char story_query[] = "请讲一个发生在江南灯会的完整圣诞故事，110至145字，结尾温暖";
static const char *expected_query = query;
static const char *response;
static int calls;
static const char *expected_voice = "tongtong";

esp_err_t ms_https(const ms_request_t *r)
{
    ++calls;
    if (!r->content_type) {
        assert(!r->count && !r->parts && r->json);
        assert(strstr(r->url, "api.open-meteo.com/v1/forecast?latitude=-90.000&longitude=180.000"));
    } else if (!strcmp(r->url, MS_DIRECT_URL "/audio/transcriptions")) {
        assert(!strcmp(r->content_type, "multipart/form-data; boundary=" MS_DIRECT_BOUNDARY));
        assert(r->count == 4);
        assert(strstr(r->parts[0].data, "glm-asr-2512"));
        assert(r->parts[1].len == 44 && !memcmp(r->parts[1].data, "RIFF", 4));
        assert(r->parts[2].len == 4 && *(const int16_t *)r->parts[2].data == -200);
        assert(!strcmp(r->parts[3].data, "\r\n--" MS_DIRECT_BOUNDARY "--\r\n"));
    } else {
        assert(!strcmp(r->content_type, "application/json") && r->count == 1);
        cJSON *body = cJSON_ParseWithOpts(r->parts->data, NULL, true);
        assert(body && cJSON_IsFalse(FIELD(body, "stream")));
        if (r->on_audio) {
            assert(!strcmp(r->url, MS_DIRECT_URL "/audio/speech"));
            assert(!strcmp(STRING(body, "model"), "glm-tts"));
            assert(!strcmp(STRING(body, "voice"), expected_voice));
            assert(!strcmp(STRING(body, "response_format"), "pcm"));
            assert(!strcmp(STRING(body, "input"), query));
            cJSON_Delete(body);
            const int16_t pcm[] = {1, 2, -3};
            return r->on_audio(pcm, 3, r->ctx);
        }
        assert(!strcmp(r->url, MS_DIRECT_URL "/chat/completions"));
        if (FIELD(body, "response_format")) {
            assert(!strcmp(STRING(body, "model"), "glm-4-flash-250414"));
            assert(!strcmp(STRING(FIELD(body, "response_format"), "type"), "json_object"));
            const char *rules = STRING(cJSON_GetArrayItem(FIELD(body, "messages"), 0), "content");
            assert(rules && strstr(rules, expected_query == story_query ? "110至145字" : "不超过80字"));
        } else {
            assert(!strcmp(STRING(body, "model"), "glm-5.3-flash"));
            assert(!FIELD(body, "thinking"));
        }
        cJSON *message = cJSON_GetArrayItem(FIELD(body, "messages"), 1);
        assert(!strcmp(STRING(message, "content"), expected_query));
        cJSON_Delete(body);
    }
    if (!response) {
        return ESP_ERR_TIMEOUT;
    }
    assert(strlen(response) < MS_DIRECT_JSON_BYTES);
    strcpy(r->json, response);
    return ESP_OK;
}

static esp_err_t stop(const int16_t *pcm, size_t samples, void *ctx)
{
    assert(pcm[2] == -3 && samples == 3 && ctx == &calls);
    return ESP_ERR_INVALID_STATE;
}

static esp_err_t answer(const char *object, ms_direct_reply_t *reply)
{
    cJSON *item = cJSON_CreateString(object);
    char *content = cJSON_PrintUnformatted(item);
    cJSON_Delete(item);
    char body[2048];
    snprintf(body, sizeof(body), "{\"choices\":[{\"message\":{\"content\":%s,\"reasoning_content\":\"not for playback\"}}]}", content);
    cJSON_free(content);
    response = body;
    esp_err_t result = ms_direct_chat(expected_query, reply);
    response = NULL;
    return result;
}

static void test_story(void)
{
    ms_direct_reply_t reply;
    char object[1024], words[146 * 3 + 1] = {0};
    expected_query = story_query;
    for (int i = 1; i <= 146; ++i) {
        strcat(words, "灯");
        if (i != 110 && i != 145 && i != 146) continue;
        snprintf(object, sizeof(object), "{\"text\":\"%s\",\"action\":\"volume\",\"value\":73}", words);
        if (i == 146) {
            assert(answer(object, &reply) == ESP_ERR_INVALID_SIZE);
            assert(!*reply.text && !*reply.action);
        } else {
            assert(answer(object, &reply) == ESP_OK);
            assert(!strcmp(reply.text, words) && !strcmp(reply.action, "noop") && !reply.value);
        }
    }
    // An ordinary spoken command mentioning a story still uses action validation.
    expected_query = "故事听完了，带我去江南灯会";
    assert(answer("{\"text\":\"出发吧！\",\"action\":\"jiangnan\",\"value\":0}", &reply) == ESP_OK);
    assert(!strcmp(reply.action, "jiangnan"));
    expected_query = query;
}

int main(void)
{
    ms_direct_reply_t reply;
    test_story();
    assert(answer("{\"text\":\"好\",\"action\":\"fire\",\"value\":0}", &reply) == ESP_OK);
    assert(!strcmp(reply.text, "好") && !strcmp(reply.action, "fire") && reply.value == 0);
    const char *bad[] = {
        "{\"text\":\"ok\",\"action\":\"fire\",\"value\":-1}",
        "{\"text\":\"ok\",\"action\":\"fire\",\"value\":0.5}",
        "{\"text\":\"ok\",\"action\":\"fire\",\"value\":false}",
        "{\"text\":\"ok\",\"action\":\"fire\\u0000x\",\"value\":1}",
        "{\"text\":\"ok\",\"action\":\"fire\",\"value\":1,\"value\":0}",
        "{\"text\":\"ok\",\"action\":\"unknown\",\"value\":1}",
        "{\"text\":\"ok\",\"action\":\"noop\",\"value\":0} junk",
        "{}", "[]", "[[[[[[[[[[[[[[[[[[[[[[", ""
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        assert(answer(bad[i], &reply) == ESP_ERR_INVALID_RESPONSE);
        assert(!*reply.action && !*reply.text);
    }
    assert(ms_direct_chat(query, &reply) == ESP_ERR_TIMEOUT);
    const int16_t pcm[] = {-200, 100};
    char text[20];
    response = "{\"choices\":[{\"message\":{\"content\":\"snow\",\"reasoning_content\":\"not for playback\"}}]}";
    assert(ms_direct_prompt("answer", query, true, text, sizeof(text)) == ESP_OK);
    assert(!strcmp(text, "snow"));
    assert(ms_direct_prompt("answer", query, true, text, 3) == ESP_ERR_INVALID_SIZE && !text[0]);
    response = "{\"text\":\"开灯\"}";
    assert(ms_direct_asr(pcm, 2, text, sizeof(text)) == ESP_OK && !strcmp(text, "开灯"));
    assert(ms_direct_asr(pcm, 2, text, 2) == ESP_ERR_INVALID_SIZE && !text[0]);
    assert(ms_direct_tts(query, stop, &calls) == ESP_ERR_INVALID_STATE);
    expected_voice = "xiaochen";
    assert(ms_direct_tts_voice(query, MS_DIRECT_VOICE_XIAOCHEN, stop, &calls) == ESP_ERR_INVALID_STATE);
    ms_direct_weather_t weather;
    response = "{\"current\":{\"is_day\":1,\"temperature_2m\":-1.5,\"weather_code\":75}}";
    assert(ms_direct_weather(-90, 180, &weather) == ESP_OK);
    assert(weather.day && weather.code == 75 && weather.celsius == -1.5f);
    response = "{\"current\":{}}";
    assert(ms_direct_weather(-90, 180, &weather) == ESP_ERR_INVALID_RESPONSE);
    int before = calls;
    assert(ms_direct_weather(NAN, 0, &weather) == ESP_ERR_INVALID_ARG);
    assert(ms_direct_weather(0, 181, &weather) == ESP_ERR_INVALID_ARG);
    assert(ms_direct_chat("", &reply) == ESP_ERR_INVALID_ARG);
    assert(ms_direct_tts(query, NULL, NULL) == ESP_ERR_INVALID_ARG);
    assert(ms_direct_tts_voice(query, (ms_direct_voice_t)90, stop, &calls) == ESP_ERR_INVALID_ARG);
    assert(ms_direct_asr(pcm, 240001, text, sizeof(text)) == ESP_ERR_INVALID_ARG);
    assert(before == calls);
    printf("PASS ms_direct: %d mocked chat, ASR, TTS and weather requests\n", calls);
    return 0;
}
