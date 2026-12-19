#include "theater.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(int64_t when, const char *expected)
{
    char text[48];
    memset(text, '?', sizeof text);
    size_t n = strlen(expected) + 1;
    assert(n < sizeof text);
    christmas_countdown(when, text, n);
    assert(!strcmp(text, expected) && text[n] == '?');
    for (size_t capacity = 0; capacity < n; ++capacity) {
        memset(text, '?', sizeof text);
        christmas_countdown(when, text, capacity);
        assert(text[capacity] == '?');
        if (capacity) assert(text[0] == '\0');
    }
}

int main(void)
{
    // All civil times are Beijing time, including the validity cutoff.
    christmas_countdown(0, NULL, 32);
    check(INT64_MIN, "等待校时");
    check(0, "等待校时");
    check(1704038399, "等待校时");
    check(1704038400, "距圣诞 359天 00:00:00");  // 2024-01-01
    check(1709135999, "距圣诞 300天 00:00:01");
    check(1709136000, "距圣诞 300天 00:00:00");  // 2024-02-29
    check(1709222400, "距圣诞 299天 00:00:00");
    check(1735055999, "距圣诞 0天 00:00:01");    // 2024-12-24 23:59:59
    check(1735056000, "圣诞快乐");
    check(1735142399, "圣诞快乐");
    check(1735142400, "距圣诞 364天 00:00:00");  // 2024-12-26
    check(1735660799, "距圣诞 358天 00:00:01");
    check(1735660800, "距圣诞 358天 00:00:00");  // 2025-01-01
    check(1797670140, "距圣诞 5天 07:11:00");    // 2026-12-19 16:49
    check(1829750400, "距圣诞 365天 00:00:00");  // next year is leap
    check(INT64_C(4101897600), "距圣诞 364天 00:00:00");  // 2100 is common
    check(INT64_C(13568918400), "距圣诞 365天 00:00:00"); // 2400 is leap
    check(INT64_C(14326819200), "距圣诞 359天 00:00:00"); // 400-year wrap
    puts("Beijing Christmas countdown, leap years, rollover and UTF-8 limits OK");
}
