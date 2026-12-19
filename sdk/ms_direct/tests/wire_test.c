#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ms_private.h"

int main(void)
{
    assert(!ms_key_valid(NULL));
    assert(!ms_key_valid(""));
    assert(!ms_key_valid("broken\nheader"));
    assert(!ms_key_valid("leading space"));
    assert(ms_key_valid("first.second-_012"));
    char token[MS_DIRECT_KEY_MAX + 2];
    memset(token, 'a', sizeof(token));
    token[MS_DIRECT_KEY_MAX + 1] = 0;
    assert(!ms_key_valid(token));
    token[MS_DIRECT_KEY_MAX] = 0;
    assert(ms_key_valid(token));

    assert(ms_action_allowed("noop", 0));
    assert(ms_action_allowed("jiangnan", 0));
    assert(!ms_action_allowed("jiangnan", 1));
    assert(ms_action_allowed("pattern", 0));
    assert(ms_action_allowed("pattern", 27));
    assert(ms_action_allowed("music", 3));
    assert(ms_action_allowed("brightness", 15));
    assert(ms_action_allowed("volume", 100));
    assert(!ms_action_allowed("volume", 101));
    assert(!ms_action_allowed("brightness", 14));
    assert(!ms_action_allowed("fire", 2));
    assert(!ms_action_allowed("pattern", -1));
    assert(!ms_action_allowed("pattern", 28));
    assert(!ms_action_allowed("music", 4));
    assert(!ms_action_allowed("write_credentials", 0));
    assert(!ms_action_allowed(NULL, 0));

    uint8_t header[MS_DIRECT_WAV_HEADER];
    assert(!ms_wav_header(header, 0));
    assert(!ms_wav_header(header, MS_DIRECT_RECORD_SECONDS * MS_DIRECT_RECORD_HZ + 1));
    assert(ms_wav_header(header, MS_DIRECT_RECORD_SECONDS * MS_DIRECT_RECORD_HZ));
    /* Python's wave reader verifies every header field. */
    assert(fwrite(header, sizeof(header), 1, stdout) == 1);
    return 0;
}
