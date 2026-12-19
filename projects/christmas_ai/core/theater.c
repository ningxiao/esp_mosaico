#include "theater.h"
#include "jiangnan.h"
#include <string.h>

void theater_init(theater *s) {
    *s = (theater){ARRIVAL, 1, 1, 100, 0, 0, 45, 0};
}

int scene_frames(int scene) {
    const int length[] = {95, 91, 72, 199, 90, RIVER_FRAMES};
    return scene < 0 || scene > JIANGNAN ? 0 : length[scene];
}

bool theater_apply(theater *s, const char *action, int v) {
    if (!s || !action) return false;
    if (!strcmp(action, "fire") && v>=0 && v<=1) s->fire = v;
    else if (!strcmp(action, "lights") && v>=0 && v<=1) s->lights = v;
    else if (!strcmp(action, "brightness") && v>=15 && v<=100) s->brightness = v;
    else if (!strcmp(action, "volume") && v>=0 && v<=100) s->volume = v;
    else if (!strcmp(action, "pattern") && v>=0 && v<28) s->pattern = v;
    else if (!strcmp(action, "music") && v>=0 && v<4) { s->music = v; s->playing = 1; }
    else if (!strcmp(action, "play") && v>=0 && v<=1) s->playing = v;
    else if (!strcmp(action, "scene") && scene_frames(v)) s->scene = v;
    else if (!strcmp(action, "swipe")) {
        if (!scene_frames(s->scene) || (v != 1 && v != -1)) return false;
        const int count = JIANGNAN + 1;
        s->scene = (s->scene + count + v) % count;
    }
    else if (v != 0) return false;
    else if (!strcmp(action, "next")) {
        if (s->scene == ARRIVAL || s->scene == LIGHT_UP || s->scene == OUTSIDE) s->scene++;
        else if (s->scene == FIREWORKS) s->scene = CABIN;
    }
    else if (!strcmp(action, "replay")) s->scene = ARRIVAL;
    else if (!strcmp(action, "home")) s->scene = CABIN;
    else if (!strcmp(action, "outside")) s->scene = OUTSIDE;
    else if (!strcmp(action, "fireworks")) s->scene = FIREWORKS;
    else if (!strcmp(action, "jiangnan")) s->scene = JIANGNAN;
    else return !strcmp(action, "noop");
    return true;
}

/* Each row is expanded into a two-pixel wide stitch. */
static const uint8_t motifs[][8] = {
    {24,60,24,60,126,60,255,24}, {0,102,255,255,126,60,24,0},
    {24,90,60,255,255,60,90,24}, {24,24,255,126,60,126,102,66},
    {102,90,255,153,255,90,90,126}, {24,60,126,102,102,255,0,24},
    {60,126,36,60,90,126,90,60}, {60,60,20,20,30,31,31,14},
    {129,195,255,165,255,219,102,60}, {102,255,126,90,126,102,90,60},
    {60,66,165,129,165,153,66,60}, {165,102,36,255,126,90,60,24},
    {24,60,24,126,219,60,102,102}, {28,54,34,6,12,24,48,96},
    {8,24,60,24,0,60,60,126}, {0,126,219,165,90,36,24,0},
    {24,24,60,126,219,255,126,60}, {28,56,112,112,112,121,62,28},
    {60,126,231,195,195,231,126,102}, {24,60,90,126,90,126,60,24},
    {24,60,60,61,63,62,60,60}, {36,18,0,254,139,139,126,255},
    {16,58,126,255,66,90,90,126}, {15,9,9,9,57,123,114,32},
    {16,60,126,255,16,16,80,32}, {16,84,40,199,40,84,16,0},
    {0,255,195,165,153,129,255,0}, {0,66,231,255,126,102,36,0}
};
void theater_matrix(int pattern, int tick, uint16_t rows[16]) {
    memset(rows,0,16 * sizeof(*rows));
    if (pattern<0 || pattern>=28) return;
    for (int y=0; y<8; ++y) {
        unsigned bits=motifs[pattern][y];
        for (int x=0; x<8; ++x) {
            if (!(bits & (128u >> x))) continue;
            uint16_t mask=(uint16_t)(3u << (14-2*x));
            rows[y*2] |= mask;
            rows[y*2+1] |= mask;
            if (((unsigned)tick + (unsigned)(x*3+y*5)) % 11 == 0)
                rows[y*2] &= ~(mask & 0xaaaa);
        }
    }
}
