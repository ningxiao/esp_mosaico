#include "ms_private.h"
#include <string.h>

bool ms_action_allowed(const char *name, int value)
{
    static const struct {
        const char *name;
        int min;
        int max;
    } rules[] = {
        {"noop", 0, 0}, {"fire", 0, 1}, {"lights", 0, 1}, {"brightness", 15, 100},
        {"pattern", 0, 27}, {"music", 0, 3}, {"volume", 0, 100},
        {"outside", 0, 0}, {"home", 0, 0}, {"replay", 0, 0}, {"fireworks", 0, 0}, {"jiangnan", 0, 0},
    };
    if (!name) {
        return false;
    }
    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); ++i) {
        if (!strcmp(name, rules[i].name)) {
            return value >= rules[i].min && value <= rules[i].max;
        }
    }
    return false;
}

bool ms_key_valid(const char *key)
{
    if (!key || !*key) {
        return false;
    }
    for (size_t i = 0; key[i]; ++i) {
        if (i >= MS_DIRECT_KEY_MAX || key[i] < '!' || key[i] > '~') {
            return false;
        }
    }
    return true;
}

static void put_le32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8 * i));
    }
}

bool ms_wav_header(uint8_t *out, size_t samples)
{
    if (!out || !samples || samples > MS_DIRECT_RECORD_SECONDS * MS_DIRECT_RECORD_HZ) {
        return false;
    }
    uint32_t bytes = samples * sizeof(int16_t);
    memcpy(out, "RIFF", 4);
    put_le32(out + 4, bytes + 36);
    memcpy(out + 8, "WAVEfmt ", 8);
    put_le32(out + 16, 16);
    put_le32(out + 20, 0x00010001); /* linear PCM, mono */
    put_le32(out + 24, MS_DIRECT_RECORD_HZ);
    put_le32(out + 28, 2 * MS_DIRECT_RECORD_HZ);
    put_le32(out + 32, 0x00100002); /* two-byte alignment, 16 bits */
    memcpy(out + 36, "data", 4);
    put_le32(out + 40, bytes);
    return true;
}
