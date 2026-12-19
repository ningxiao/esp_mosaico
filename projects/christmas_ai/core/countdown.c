#include "theater.h"
#include <stdio.h>
#include <string.h>

static int year_days(int year)
{
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return leap ? 366 : 365;
}

void christmas_countdown(int64_t unix_seconds, char *out, size_t capacity)
{
    if (!out || !capacity) return;
    out[0] = '\0';
    // Anchor at 2024-01-01 00:00:00 UTC+8. No system timezone or time_t dependency.
    const int64_t epoch = INT64_C(1704038400);
    const char *message = "等待校时";
    char text[40];
    if (unix_seconds >= epoch) {
        int64_t elapsed = unix_seconds - epoch;
        // Gregorian dates repeat every 400 years. Bound work even for INT64_MAX.
        int today = (int)((elapsed / 86400) % 146097);
        int year = 2024;
        while (today >= year_days(year)) {
            today -= year_days(year);
            ++year;
        }
        int christmas = year_days(year) - 7; // zero-based day of December 25
        if (today == christmas) {
            message = "圣诞快乐";
        } else {
            if (today > christmas) christmas += year_days(year + 1);
            int remaining = (christmas - today) * 86400 - (int)(elapsed % 86400);
            int n = snprintf(text, sizeof text, "距圣诞 %d天 %02d:%02d:%02d",
                             remaining / 86400, remaining / 3600 % 24,
                             remaining / 60 % 60, remaining % 60);
            if (n < 0 || (size_t)n >= sizeof text) return;
            message = text;
        }
    }
    // An undersized label stays empty. Never leave a partial UTF-8 character.
    size_t bytes = strlen(message) + 1;
    if (bytes <= capacity) memcpy(out, message, bytes);
}
