#include "jiangnan.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t background[320 * 320];
static uint16_t reference[384 * 384];
static uint16_t guarded[384 * 384 + 2];
static uint16_t *const picture = guarded + 1;

static int light(uint16_t c)
{
    return 2 * (c >> 11) + ((c >> 5) & 63) + (c & 31);
}

static void test_panel(int side, bool lit)
{
    uint16_t rows[16];
    for (int y = 0; y < 16; ++y) rows[y] = (uint16_t)(0x8000u >> y);
    jiangnan_render(reference, side, background, 0, lit, NULL);
    jiangnan_render(picture, side, background, 0, lit, rows);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            /* Check every cell center against the independently specified
             * 18%-wide panel, including MSB orientation and both corners. */
            int u = (130 * 16 + 180 * x + 90) * side / 16000;
            int v = (250 * 16 + 180 * y + 90) * side / 16000;
            int i = v * side + u;
            if (x == y) assert(light(picture[i]) > light(reference[i]) + 45);
            else assert(picture[i] == reference[i]);
        }
    }
    for (int i = 0; i < side * side; ++i) {
        if (picture[i] == reference[i]) continue;
        int x = i % side, y = i / side;
        assert(x >= side * 13 / 100 - 1 && x <= side * 31 / 100 + 1);
        assert(y >= side * 25 / 100 - 1 && y <= side * 43 / 100 + 1);
    }
}

static void test_loop(int side)
{
    const size_t bytes = side * side * sizeof(*picture);
    guarded[0] = guarded[side * side + 1] = 0xa55a;
    jiangnan_render(reference, side, background, 0, true, NULL);
    jiangnan_render(picture, side, background, RIVER_FRAMES, true, NULL);
    assert(!memcmp(reference, picture, bytes));
    jiangnan_render(picture, side, background, 0, false, NULL);
    int brighter = 0;
    for (int i = 0; i < side * side; ++i)
        if (light(reference[i]) > light(picture[i]) + 12) ++brighter;
    assert(brighter > side * side / 25);

    jiangnan_render(picture, side, background, 42, true, NULL);
    int water = 0, snow = 0;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            int i = y * side + x;
            if (picture[i] == reference[i]) continue;
            if (y > side * 2 / 3) ++water;
            if (y < side / 2 && x > side / 2) ++snow;
        }
    }
    assert(water > 200 && snow > 10);
    jiangnan_render(reference, side, background, RIVER_FRAMES-1, true, NULL);
    jiangnan_render(picture, side, background, -1, true, NULL);
    assert(!memcmp(reference, picture, bytes));
    assert(guarded[0] == 0xa55a && guarded[side * side + 1] == 0xa55a);
}

int main(void)
{
    for (int i = 0; i < 320 * 320; ++i) background[i] = 0x10c5;
    for (int side = 288; side <= 384; side += 32) {
        test_panel(side, false);
        test_panel(side, true);
        test_loop(side);
    }
    for (int t = 0; t < RIVER_FRAMES; ++t)
        jiangnan_render(picture, 320, background, t, true, NULL);
    for (int i = 0; i < 320 * 320; ++i) assert(background[i] == 0x10c5);
    picture[0] = 0xabcd;
    jiangnan_render(picture, 480, background, 0, false, NULL);
    jiangnan_render(picture, 320, NULL, 0, false, NULL);
    jiangnan_render(NULL, 320, background, 0, false, NULL);
    assert(picture[0] == 0xabcd);
    puts("Jiangnan 4 sizes, RGB565 loop, lantern, stencil, snow and river lights OK");
    return 0;
}
