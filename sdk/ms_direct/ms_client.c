#include "ms_private.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

static const char system_prompt[] =
    "你是雪夜木屋的圣诞老人。用中文自然回答，不虚构联网数据。仅输出单个 JSON 对象，"
    "严格为 text 纯文字回答（不超过80字），action 动作名，value 整数。仅在用户明确要求时控制设备。"
    "普通对话 action=noop。fire 炉火、lights 灯光用0关1开。brightness 亮度15至100。"
    "volume 音量0至100。music 曲目0至3依次为铃儿响叮当、祝你圣诞快乐、装饰大厅、平安夜。"
    "pattern 点阵0至27依次为树、爱心、雪花、星星、礼盒、铃铛、雪人、袜子、猫、小熊、笑脸、驯鹿、"
    "姜饼人、拐杖糖、蜡烛、宝石、彩球、月亮、花环、松果、手套、茶杯、木屋、音符、雨伞、烟花、信封、蝴蝶结。"
    "outside 出门、home 回屋、replay 重播、fireworks 看烟花、jiangnan 去江南灯会、noop 无操作均用 value=0。"
    "例：我想看烟花 → {\"text\":\"抬头看，烟花开了！\",\"action\":\"fireworks\",\"value\":0}。";

/* This request comes from the scene-story button. Keep the normal command
 * prompt short and independent of the story's length and narrative. */
static const char story_prompt[] =
    "你是圣诞老人。以指定场景为开头，用适合朗读的中文讲一个完整的圣诞故事。"
    "让一盏心愿灯串起小小的意外和温暖的结局。直接讲故事，不加标题、表情或说明。"
    "只输出一个 JSON 对象，text 是含标点110至145字的故事，尽量写120字，"
    "action 必须是 noop，value 必须是整数0。不要执行任何设备操作。";

static char *quote_text(const char *text)
{
    cJSON *item = cJSON_CreateString(text);
    char *quoted = item ? cJSON_PrintUnformatted(item) : NULL;
    cJSON_Delete(item);
    return quoted;
}

/* A depth cap is needed before cJSON's recursive descent on the worker stack. */
static cJSON *parse_object(const char *json)
{
    if (!json || strstr(json, "\\u0000")) {
        return NULL;
    }
    bool quote = false;
    unsigned depth = 0;
    for (const char *p = json; *p; ++p) {
        if (quote && *p == '\\' && p[1]) {
            ++p;
        } else if (*p == '"') {
            quote = !quote;
        } else if (!quote && (*p == '[' || *p == '{')) {
            if (++depth > 12) {
                return NULL;
            }
        } else if (!quote && (*p == ']' || *p == '}')) {
            if (!depth) {
                return NULL;
            }
            --depth;
        }
    }
    if (depth || quote) {
        return NULL;
    }
    cJSON *root = cJSON_ParseWithOpts(json, NULL, true);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

static esp_err_t request_json(ms_request_t *request, cJSON **out)
{
    *out = NULL;
    char *json = calloc(1, MS_DIRECT_JSON_BYTES + 1);
    if (!json) {
        return ESP_ERR_NO_MEM;
    }
    request->json = json;
    esp_err_t err = ms_https(request);
    if (err == ESP_OK) {
        *out = parse_object(json);
        if (!*out) {
            err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    free(json);
    request->json = NULL;
    return err;
}

static cJSON *field(cJSON *object, const char *name)
{
    return cJSON_GetObjectItemCaseSensitive(object, name);
}

static const char *reply_content(cJSON *root)
{
    cJSON *choice = cJSON_GetArrayItem(field(root, "choices"), 0);
    const char *finish = cJSON_GetStringValue(field(choice, "finish_reason"));
    if (finish && strcmp(finish, "stop")) {
        return NULL;
    }
    return cJSON_GetStringValue(field(field(choice, "message"), "content"));
}

static esp_err_t parse_reply(cJSON *root, ms_direct_reply_t *out)
{
    cJSON *data = parse_object(reply_content(root));
    const char *text = cJSON_GetStringValue(field(data, "text"));
    const char *action = cJSON_GetStringValue(field(data, "action"));
    cJSON *value = field(data, "value");
    esp_err_t err = ESP_ERR_INVALID_RESPONSE;
    if (data && cJSON_GetArraySize(data) == 3 && text && *text && strlen(text) < sizeof(out->text)
        && cJSON_IsNumber(value) && value->valuedouble == value->valueint
        && ms_action_allowed(action, value->valueint) && strlen(action) < sizeof(out->action)) {
        memcpy(out->text, text, strlen(text) + 1);
        memcpy(out->action, action, strlen(action) + 1);
        out->value = value->valueint;
        err = ESP_OK;
    }
    cJSON_Delete(data);
    return err;
}

static esp_err_t completion(const char *system, const char *user, bool reasoning, bool json, cJSON **root)
{
    if (!system || strlen(system) > 2048 || !user || !*user || strlen(user) > MS_DIRECT_TEXT_BYTES) {
        return ESP_ERR_INVALID_ARG;
    }
    static const char format[] =
        "{\"stream\":false,%s%s\"messages\":[{\"role\":\"system\",\"content\":%s},"
        "{\"role\":\"user\",\"content\":%s}]}";
    const char *model = json
        ? "\"model\":\"glm-4-flash-250414\",\"max_tokens\":384,"
        : reasoning
        ? "\"model\":\"glm-5.3-flash\",\"max_tokens\":1200,"
        : "\"model\":\"glm-4.7-flash\",\"max_tokens\":384,\"thinking\":{\"type\":\"disabled\"},";
    const char *mode = json ? "\"response_format\":{\"type\":\"json_object\"}," : "";
    char *sys = quote_text(system);
    char *input = quote_text(user);
    size_t size = sys && input ? sizeof(format) + strlen(model) + strlen(mode) + strlen(sys) + strlen(input) : 0;
    char *body = size ? malloc(size) : NULL;
    if (body) {
        snprintf(body, size, format, model, mode, sys, input);
    }
    cJSON_free(sys);
    cJSON_free(input);
    if (!body) {
        return ESP_ERR_NO_MEM;
    }
    ms_span_t span = {body, strlen(body)};
    ms_request_t request = {
        .url = MS_DIRECT_URL "/chat/completions", .content_type = "application/json",
        .parts = &span, .count = 1,
    };
    esp_err_t err = request_json(&request, root);
    free(body);
    return err;
}

esp_err_t ms_direct_prompt(const char *system, const char *user, bool reasoning, char *out, size_t capacity)
{
    if (!out || !capacity) {
        return ESP_ERR_INVALID_ARG;
    }
    out[0] = 0;
    cJSON *root = NULL;
    esp_err_t err = completion(system, user, reasoning, false, &root);
    if (err == ESP_OK) {
        const char *text = reply_content(root);
        if (!text || !*text) {
            err = ESP_ERR_INVALID_RESPONSE;
        } else if (strlen(text) >= capacity) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            memcpy(out, text, strlen(text) + 1);
        }
    }
    cJSON_Delete(root);
    return err;
}

esp_err_t ms_direct_chat(const char *text, ms_direct_reply_t *reply)
{
    if (!reply) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(reply, 0, sizeof(*reply));
    cJSON *root = NULL;
    static const char prefix[] = "请讲一个发生在";
    bool story = text && !strncmp(text, prefix, sizeof(prefix) - 1) && strstr(text, "故事");
    esp_err_t err = completion(story ? story_prompt : system_prompt, text, false, true, &root);
    if (err == ESP_OK) {
        err = parse_reply(root, reply);
        if (err == ESP_OK && story) {
            // A character limit is separate from the existing UTF-8 byte limit.
            // Reject oversized answers rather than speaking a truncated ending.
            size_t characters = 0;
            for (const unsigned char *p = (const unsigned char *)reply->text; *p; ++p) {
                if ((*p & 0xc0) != 0x80) ++characters;
            }
            if (characters > 145) {
                memset(reply, 0, sizeof(*reply));
                err = ESP_ERR_INVALID_SIZE;
            } else {
                strcpy(reply->action, "noop");
                reply->value = 0;
            }
        }
    }
    cJSON_Delete(root);
    return err;
}

esp_err_t ms_direct_asr(const int16_t *pcm, size_t samples, char *text, size_t capacity)
{
    static const char prefix[] =
        "--" MS_DIRECT_BOUNDARY "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\nglm-asr-2512\r\n"
        "--" MS_DIRECT_BOUNDARY "\r\nContent-Disposition: form-data; name=\"stream\"\r\n\r\nfalse\r\n"
        "--" MS_DIRECT_BOUNDARY "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\n"
        "Content-Type: audio/wav\r\n\r\n";
    static const char suffix[] = "\r\n--" MS_DIRECT_BOUNDARY "--\r\n";
    if (!text || !capacity) {
        return ESP_ERR_INVALID_ARG;
    }
    text[0] = 0;
    uint8_t header[MS_DIRECT_WAV_HEADER];
    if (!pcm || !ms_wav_header(header, samples)) {
        return ESP_ERR_INVALID_ARG;
    }
    const ms_span_t spans[] = {
        {prefix, sizeof(prefix) - 1}, {header, sizeof(header)},
        {pcm, samples * sizeof(*pcm)}, {suffix, sizeof(suffix) - 1},
    };
    ms_request_t request = {
        .url = MS_DIRECT_URL "/audio/transcriptions",
        .content_type = "multipart/form-data; boundary=" MS_DIRECT_BOUNDARY,
        .parts = spans, .count = sizeof(spans) / sizeof(spans[0]),
    };
    cJSON *root;
    esp_err_t err = request_json(&request, &root);
    if (err == ESP_OK) {
        const char *transcript = cJSON_GetStringValue(field(root, "text"));
        if (!transcript || !*transcript) {
            err = ESP_ERR_INVALID_RESPONSE;
        } else if (strlen(transcript) >= capacity) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            memcpy(text, transcript, strlen(transcript) + 1);
        }
    }
    cJSON_Delete(root);
    return err;
}

esp_err_t ms_direct_tts(const char *text, ms_direct_audio_cb cb, void *ctx)
{
    return ms_direct_tts_voice(text, MS_DIRECT_VOICE_TONGTONG, cb, ctx);
}

esp_err_t ms_direct_tts_voice(const char *text, ms_direct_voice_t voice, ms_direct_audio_cb cb, void *ctx)
{
    if (!text || !*text || strlen(text) > MS_DIRECT_TEXT_BYTES || !cb) {
        return ESP_ERR_INVALID_ARG;
    }
    const char *name;
    switch (voice) {
        case MS_DIRECT_VOICE_TONGTONG: name = "tongtong"; break;
        case MS_DIRECT_VOICE_XIAOCHEN: name = "xiaochen"; break;
        default: return ESP_ERR_INVALID_ARG;
    }
    static const char format[] = "{\"model\":\"glm-tts\",\"input\":%s,\"voice\":\"%s\","
                                 "\"stream\":false,\"response_format\":\"pcm\"}";
    char *quoted = quote_text(text);
    if (!quoted) {
        return ESP_ERR_NO_MEM;
    }
    size_t size = sizeof(format) + strlen(quoted) + strlen(name);
    char *body = malloc(size);
    if (!body) {
        cJSON_free(quoted);
        return ESP_ERR_NO_MEM;
    }
    snprintf(body, size, format, quoted, name);
    cJSON_free(quoted);
    ms_span_t span = {body, strlen(body)};
    ms_request_t request = {
        .url = MS_DIRECT_URL "/audio/speech", .content_type = "application/json",
        .parts = &span, .count = 1, .on_audio = cb, .ctx = ctx,
    };
    esp_err_t err = ms_https(&request);
    free(body);
    return err;
}

esp_err_t ms_direct_weather(double latitude, double longitude, ms_direct_weather_t *out)
{
    if (!out || !isfinite(latitude) || !isfinite(longitude) || fabs(latitude) > 90 || fabs(longitude) > 180) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = (ms_direct_weather_t){0};
    char url[128];
    int len = snprintf(url, sizeof(url), "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
                       "&current=temperature_2m,weather_code,is_day", latitude, longitude);
    if (len < 0 || (size_t)len >= sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }
    ms_request_t request = {.url = url};
    cJSON *root;
    esp_err_t err = request_json(&request, &root);
    if (err == ESP_OK) {
        cJSON *current = field(root, "current");
        cJSON *temp = field(current, "temperature_2m");
        cJSON *code = field(current, "weather_code");
        cJSON *day = field(current, "is_day");
        if (cJSON_IsNumber(temp) && fabs(temp->valuedouble) <= 100 &&
            cJSON_IsNumber(code) && code->valuedouble == code->valueint && code->valueint >= 0 && code->valueint <= 99 &&
            cJSON_IsNumber(day) && (day->valuedouble == 0 || day->valuedouble == 1)) {
            out->celsius = (float)temp->valuedouble;
            out->code = code->valueint;
            out->day = day->valueint == 1;
        } else {
            err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    cJSON_Delete(root);
    return err;
}
