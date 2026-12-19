#include "theater.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK = 240, MS = 24 };

static int peak(const int16_t *p, int n) {
    int high = 0;
    for (int i = 0; i < n; ++i)
        if (abs(p[i]) > high) high = abs(p[i]);
    return high;
}

// Measure a short sustained passage, ignoring the initial hammer transient.
static void check_pitch(const int16_t *p, int ms, int hz) {
    double x = 0, y = 0;
    const int samples = 90 * MS;
    for (int i = 0; i < samples; ++i) {
        double angle = 6.283185307 * i * hz / 24000;
        double value = p[(ms + 10) * MS + i];
        x += value * cos(angle);
        y += value * sin(angle);
    }
    assert(2 * hypot(x, y) / samples > 2800);
}

static void check_track(int cue, int duration_ms) {
    int n = cue_length(cue);
    assert(n == duration_ms * MS && n % BLOCK == 0);
    int16_t *fx = calloc(n, sizeof *fx), *music = malloc(n * sizeof *music);
    assert(fx && music);
    cue_mix(cue, 0, fx, n);
    assert(fx[0] == 0 && fx[n-1] == 0 && peak(fx, n) < 18000);
    if (cue == CUE_OUTSIDE) {
        // Latch, footsteps, rolling, three pats, scarf, hat, wave and street.
        const int times[] = {85,490,825,1150,1500,1860,2320,2825,3150,3480,4030,4670,5740,7400};
        for (size_t i = 0; i < sizeof times / sizeof *times; ++i)
            assert(peak(fx + times[i]*MS, 150*MS) > 1100);
        assert(peak(fx, 80*MS) == 0);
        assert(peak(fx + 3700*MS, 320*MS) == 0);
        assert(peak(fx + 6960*MS, 420*MS) == 0);
    } else if (cue == CUE_HOME) {
        assert(peak(fx + 105*MS, 120*MS) > 4500);
        assert(peak(fx + 430*MS, 120*MS) > 3000);
    } else {
        int scene = cue == CUE_ARRIVAL ? ARRIVAL : LIGHT_UP;
        int left = scene_frames(scene) * 24000 / 18 - n;
        assert(left >= 0 && left < 70 * MS);
        assert(peak(fx + n - 15*MS, 15*MS) < 30);
        if (cue == CUE_ARRIVAL) {
            assert(peak(fx, 200*MS) > 800);
            for (int i = 0; i < 3; ++i) check_pitch(fx, 276 + 312*i, 659);
            check_pitch(fx, 3088, 784);
            check_pitch(fx, 4026, 659);
        } else {
            check_pitch(fx, 0, 698);
            check_pitch(fx, 3125, 698);
            check_pitch(fx, 3438, 587);
            check_pitch(fx, 3750, 523);
        }
    }
    // Firmware blocks and arbitrary cuts must agree with a complete WAV.
    for (int block = BLOCK; block <= BLOCK+1; ++block) {
        for (int i = 0; i < n; i += block) {
            int16_t buf[BLOCK+1] = {0};
            cue_mix(cue, i, buf, block);
            int len = n - i < block ? n - i : block;
            assert(!memcmp(buf, fx + i, len * sizeof *fx));
            assert(peak(buf + len, block - len) == 0);
        }
    }
    int mixed_peak = 0;
    for (int song = 0; song < 4; ++song) {
        score_play(song, 0, music, n);
        for (int i = 0; i < n; i += BLOCK) {
            int16_t block[BLOCK];
            memcpy(block, music + i, sizeof block);
            cue_mix(cue, i, block, BLOCK);
            for (int k = 0; k < BLOCK; ++k)
                assert(block[k] == (int)music[i+k] + fx[i+k]);
            int p = peak(block, BLOCK);
            if (p > mixed_peak) mixed_peak = p;
        }
    }
    assert(mixed_peak < INT16_MAX);
    printf("cue %d samples=%d peak=%d mixed_peak=%d\n", cue, n, peak(fx,n), mixed_peak);
    free(music);
    free(fx);
}

int main(void) {
    for (int from = -1; from <= JIANGNAN + 1; ++from) {
        assert(opening_cue(from) == (from == ARRIVAL ? CUE_ARRIVAL :
                                     from == LIGHT_UP ? CUE_LIGHT_UP : CUE_NONE));
        for (int to = -1; to <= JIANGNAN + 1; ++to) {
            bool valid = from >= ARRIVAL && from <= JIANGNAN;
            bool out = valid && to == OUTSIDE && from != OUTSIDE;
            bool home = valid && to == CABIN && from >= OUTSIDE;
            assert(scene_cue(from, to) == (out ? CUE_OUTSIDE : home ? CUE_HOME : CUE_NONE));
        }
    }
    check_track(CUE_OUTSIDE, 8710);
    check_track(CUE_HOME, 1090);
    check_track(CUE_ARRIVAL, 5270);
    check_track(CUE_LIGHT_UP, 5000);
    int16_t sample = 456;
    assert(!cue_length(CUE_NONE) && !cue_length(-1) && !cue_length(INT_MAX));
    cue_mix(CUE_NONE, 0, &sample, INT_MAX);
    cue_mix(CUE_HOME, -1, &sample, 1);
    cue_mix(CUE_HOME, INT_MAX, &sample, INT_MAX);
    cue_mix(CUE_HOME, cue_length(CUE_HOME), &sample, 1);
    cue_mix(CUE_HOME, 120*MS, NULL, 1);
    assert(sample == 456);
    // Deliberately overdrive the isolated latch in both directions.
    bool loud = false, quiet = false;
    for (int i = 90*MS; i < 118*MS; ++i) {
        int16_t v = 0;
        cue_mix(CUE_OUTSIDE, i, &v, 1);
        sample = v < 0 ? INT16_MIN : INT16_MAX;
        cue_mix(CUE_OUTSIDE, i, &sample, 1);
        assert(sample == (v < 0 ? INT16_MIN : INT16_MAX));
        loud |= v > 0;
        quiet |= v < 0;
    }
    assert(loud && quiet);
    puts("Cues passed: transitions, timing, silence, block equivalence, music and saturation");
}
