#include "theater.h"
#include <math.h>
#include <string.h>

/* Four hand-notated music-box phrases. Dashes sustain, spaces rest.
   C..B are one octave below c..b. */
static const char *const melodies[] = {
    "E-E-E---E-E-E---E-G-C--DE-------F-F-F--FF-E-E-EEE-D-D-E-D---G---"
    "E-E-E---E-E-E---E-G-C--DE-------F-F-F--FF-E-E-EEG-G-F-D-C-------",
    "G-c-cdcbA-A-A-d-dedcb-G-G-e-efedc-A-G-G-A-d-b-c---- "
    "G-c-c-c-b---b-c-b-A-G-----d-e-d-c-g-G-G-G-A-d-b-c-----",
    "G--FE-DC-D-E-C--D-E-F-D-E--DC-B A-B-C-F-EDC- "
    "G--FE-DC-D-E-C--D-E-F-D-E--DC-B A-B-C-F-EDC- ",
    "G--AG-E-----G--AG-E-----d---d-B-----c---c-G-----"
    "A---A-c--BAG--AG-E-----A---A-c--BAG--AG-E-----"
    "d---d-f--dBc-----e-----c--G-E-G--FD-C-----------"
};
static const int step[] = {3050,3500,3230,5250};
static const float hz[] = {523.25f,587.33f,659.25f,698.46f,783.99f,880,987.77f,
                          1046.5f,1174.66f,1318.51f,1396.91f,1567.98f,1760,1975.53f};

int score_length(int music) {
    return music<0 || music>3 ? 0 : (int)strlen(melodies[music])*step[music];
}

void score_play(int music, int position, int16_t *out, int count) {
    const int total = score_length(music);
    if (!total || position < 0 || count<=0) return;
    const char *notes="CDEFGABcdefgab";
    const char *song=melodies[music];
    int unit=step[music];
    /* One oscillator bank per note. Recompute envelopes per block, not per sample. */
    while(count>0) {
        position %= total;
        int offset=position%unit, index=position/unit;
        int n=unit-offset<count?unit-offset:count;
        memset(out,0,n*sizeof(*out));
        for(int tail=0;tail<6 && tail<=index;tail++) {
            const char *p=strchr(notes,song[index-tail]);
            if (!p) continue;
            for(int partial=0;partial<2;partial++) {
                const float w=6.2831853f*hz[p-notes]*(partial?2.012f:1.f)/24000;
                float age=(float)(offset+tail*unit);
                float gain=(partial?2900.f:8400.f)*expf(-age/(partial?1840.f:4520.f));
                float decay=partial?0.99945667f:0.99977879f;
                float a=sinf(w*(age-1)), b=sinf(w*age), k=2*cosf(w);
                for(int i=0;i<n;i++) {
                    float attack=(age+i<96)?(age+i)/96:1;
                    float release=(total-position-i<500)?(total-position-i)/500.f:1;
                    out[i]+=(int16_t)(b*gain*attack*release);
                    float next=k*b-a;
                    a=b; b=next; gain*=decay;
                }
            }
        }
        position+=n; out+=n; count-=n;
    }
}

/* One-shot scores at 18 fps. Each layer starts and ends in silence.
   Events are sorted by onset. The last one sets the end of the track. */
enum { FX_WOOD, FX_HINGE, FX_BOOT, FX_SNOW, FX_CLOTH, FX_BELL, FX_TINE, FX_SLEIGH };
typedef struct {
    uint16_t ms, length, instrument, hz, gain;
} effect;

static const effect outside[] = {
    {  85,  48, FX_WOOD,  1240,  6400},     // Brass latch, then pine door
    { 126, 126, FX_WOOD,   341, 12400},
    { 175, 270, FX_HINGE,  425,  3100},
    { 490, 305, FX_BOOT,   172, 10900},
    { 825, 284, FX_BOOT,   194,  9700},
    {1150, 319, FX_BOOT,   167, 10500},
    {1500, 297, FX_BOOT,   187,  9400},
    {1860, 333, FX_BOOT,   174,  9900},
    {2320, 566, FX_CLOTH,    0,  8300},     // Gather and roll the base
    {2400, 218, FX_SNOW,   124,  7100},
    {2610, 205, FX_SNOW,   136,  8000},
    {2825, 264, FX_SNOW,   183, 12000},     // Three pats at frames 51, 57, 63
    {3150, 233, FX_SNOW,   221, 11600},
    {3480, 198, FX_SNOW,   253, 11300},
    {4030, 386, FX_CLOTH,    0,  7100},     // Wrap scarf
    {4650, 120, FX_WOOD,   296,  5700},     // Hat lands, G major arpeggio
    {4670, 582, FX_BELL,   784,  6300},
    {4800, 580, FX_BELL,   988,  6400},
    {4940, 765, FX_BELL,  1175,  6400},
    {5740, 339, FX_BELL,  1568,  3300},     // A little jingle on each wave
    {5860, 394, FX_BELL,  1976,  2200},
    {6380, 415, FX_BELL,  1568,  2700},
    {6500, 440, FX_BELL,  1175,  2200},
    {7400, 681, FX_CLOTH,    0,  4950},     // Pass through the doorway
    {7920, 790, FX_BELL,   784,  3200}
};

static const effect home[] = {
    {   0, 193, FX_CLOTH,    0,  4600},
    { 105, 209, FX_WOOD,   204, 14600},
    { 180,  79, FX_WOOD,   624,  7600},
    { 262, 550, FX_BELL,   659,  6500},
    { 432, 658, FX_BELL,   523,  7000}
};

/* Jingle Bells, eight bars in cut time. Each half note lasts 625 ms.
   A short sleigh pickup puts the second phrase on the lighting cut.
   Keep the final chord inside the clip so it can ring out before the cabin. */
static const effect arrival[] = {
    {   0, 220, FX_SLEIGH, 2381, 2100},
    { 140, 201, FX_SLEIGH, 2733, 1400},
    // C major. Leave a little space for a sparkle after each triplet.
    { 276, 920, FX_TINE,    262, 2250},
    { 276, 492, FX_TINE,    659, 6600},
    { 588, 518, FX_TINE,    659, 5850},
    { 901, 736, FX_TINE,    659, 7150},
    { 901, 620, FX_TINE,    392, 1850},
    { 920, 224, FX_SLEIGH, 2497, 2100},
    {1214, 425, FX_BELL,   1047, 1820},
    {1526, 815, FX_TINE,    330, 1880},
    {1526, 505, FX_TINE,    659, 6350},
    {1838, 472, FX_TINE,    659, 5650},
    {2151, 716, FX_TINE,    659, 7050},
    {2151, 565, FX_TINE,    392, 1850},
    {2170, 214, FX_SLEIGH, 2381, 2010},
    {2464, 408, FX_BELL,   1319, 1430},
    // E G C D E. The high bells answer the held E across the last bar.
    {2776, 750, FX_TINE,    262, 2260},
    {2776, 510, FX_TINE,    659, 6450},
    {3088, 610, FX_TINE,    784, 6720},
    {3401, 591, FX_TINE,    523, 7120},
    {3401, 629, FX_TINE,    392, 1770},
    {3420, 225, FX_SLEIGH, 2507, 1820},
    {3870, 341, FX_TINE,    587, 4880},
    {4026, 884, FX_TINE,    262, 2120},
    {4026, 974, FX_TINE,    659, 6920},
    {4339, 571, FX_TINE,    392, 1720},
    {4651, 547, FX_BELL,   1047, 2460},
    {4660, 234, FX_SLEIGH, 2409, 1780},
    {4964, 306, FX_BELL,   1319, 1870}
};

static const effect light_up[] = {
    // F major, then C. Quieter sixteenths lead into the next accent.
    {   0, 872, FX_TINE,    349, 2200},
    {   0, 502, FX_TINE,    698, 6890},
    {  20, 260, FX_SLEIGH, 2311, 1960},
    { 312, 480, FX_TINE,    698, 5750},
    { 625, 690, FX_TINE,    440, 1680},
    { 625, 544, FX_TINE,    698, 6370},
    {1094, 288, FX_TINE,    698, 4510},
    {1250, 824, FX_TINE,    262, 2130},
    {1250, 453, FX_TINE,    698, 6420},
    {1562, 491, FX_TINE,    659, 6020},
    {1875, 525, FX_TINE,    659, 6240},
    {1875, 630, FX_TINE,    392, 1820},
    {1895, 217, FX_SLEIGH, 2441, 2050},
    {2344, 265, FX_TINE,    659, 4450},
    // G7 to C. A rising music-box arpeggio resolves on the octave.
    {2500, 984, FX_TINE,    196, 2230},
    {2500, 508, FX_TINE,    784, 6840},
    {2812, 475, FX_TINE,    784, 6090},
    {3125, 624, FX_TINE,    247, 1820},
    {3125, 511, FX_TINE,    698, 6190},
    {3140, 215, FX_SLEIGH, 2321, 1910},
    {3438, 520, FX_TINE,    587, 5880},
    {3750,1100, FX_TINE,    262, 2350},
    {3750,1210, FX_TINE,    523, 7180},
    {3770, 327, FX_SLEIGH, 2511, 1650},
    {3921, 876, FX_TINE,    659, 2960},
    {4089, 847, FX_TINE,    784, 2690},
    {4280, 720, FX_BELL,   1047, 2700}
};

int opening_cue(int scene) {
    if (scene == ARRIVAL) return CUE_ARRIVAL;
    if (scene == LIGHT_UP) return CUE_LIGHT_UP;
    return CUE_NONE;
}

int scene_cue(int old_scene, int new_scene) {
    if (old_scene < ARRIVAL || old_scene > JIANGNAN || old_scene == new_scene) return CUE_NONE;
    if (new_scene == OUTSIDE) return CUE_OUTSIDE;
    if (new_scene == CABIN &&
        (old_scene == OUTSIDE || old_scene == FIREWORKS || old_scene == JIANGNAN))
        return CUE_HOME;
    return CUE_NONE;
}

static const effect *track_for(int cue, int *size) {
    if (cue == CUE_OUTSIDE) {
        *size = sizeof outside / sizeof *outside;
        return outside;
    }
    if (cue == CUE_HOME) {
        *size = sizeof home / sizeof *home;
        return home;
    }
    if (cue == CUE_ARRIVAL) {
        *size = sizeof arrival / sizeof *arrival;
        return arrival;
    }
    if (cue == CUE_LIGHT_UP) {
        *size = sizeof light_up / sizeof *light_up;
        return light_up;
    }
    *size = 0;
    return NULL;
}

int cue_length(int cue) {
    int n;
    const effect *track = track_for(cue, &n);
    return n ? 24 * (track[n-1].ms + track[n-1].length) : 0;
}

/* Stateless oscillators keep full WAV rendering and short ESP audio blocks
   sample-identical, including when playback resumes in the middle of a cue.
   Phase wraps once per turn. Approximate a sine with two corrected parabolas. */
static inline int tone(uint32_t phase) {
    int x = (phase >> 16) & 32767;
    int y = (x * (32768 - x)) >> 13;
    y = (y * (25395 + ((y * 7373) >> 15))) >> 15;
    return phase >> 31 ? -y : y;
}

static inline int random_knot(uint32_t i) {
    i *= 0x9e3779b1u;
    i = (i ^ (i >> 16)) * 0x7feb352du;
    return (int)(i >> 16) - 32768;
}

/* Interpolate irregular pressure changes at several time scales instead of
   running a broadband noise source throughout the scene. */
static inline int grain(uint32_t t, unsigned shift) {
    uint32_t k = t >> shift;
    int width = 1 << shift, f = t & (width - 1);
    return (random_knot(k) * (width-f) + random_knot(k+1) * f) >> shift;
}

static int effect_voice(const effect *e, uint32_t t, int remaining) {
    uint32_t phase = t * 178957u * e->hz;  // 2^32 / 24000
    uint32_t seed = t + e->ms * 12347u;
    switch (e->instrument) {
    case FX_WOOD:
        return (tone(phase) + tone(phase*2 + t*9300000u)/2 + grain(seed, 3) +
                grain(seed, 6) + grain(seed, 1)/2) / 3;
    case FX_HINGE:
        phase += t*t*920u + (uint32_t)grain(seed, 8)*23000u;
        return (tone(phase) + tone(phase*2)/2 + grain(seed, 4) + grain(seed, 2)) / 3;
    case FX_BOOT: {
        // The heel sinks first, followed by the crackle of the toe sliding.
        int heel = tone(phase - t*t*1410u)/3 + grain(seed, 6)/2 + grain(seed, 4)/3;
        int grit = (grain(seed, 3) + grain(seed, 2)/2 + grain(seed, 1)/3);
        int toe = 32768 - 2 * (remaining > 19660 ? remaining - 19660 : 19660 - remaining);
        if (toe < 0) toe = 0;
        int pressure = (toe * (19000 + grain(seed, 8)/3)) >> 15;
        return ((heel * remaining) >> 15) + ((grit * pressure) >> 15);
    }
    case FX_SNOW: {
        int grit = (grain(seed, 4) + grain(seed, 2)/2 + grain(seed, 1)/4);
        int pressure = 12100 + grain(seed, 8)/3;
        int impact = tone(phase - t*t*2200u) * remaining >> 15;
        return (grit * pressure >> 15) + grain(seed, 6)/4 + impact/2;
    }
    case FX_CLOTH:
        return (grain(seed, 5) + grain(seed, 3)/2 + grain(seed, 2)/3) / 2;
    case FX_BELL:
        return (2*tone(phase) + tone(phase*2 + t*1970000u)/2 +
                tone(phase*3 + t*16100000u)/3) / 3;
    case FX_TINE: {
        // The higher partials of a plucked steel tine die away first.
        int bright = tone(phase*2 + t*930000u)/4 + tone(phase*4 + t*5310000u)/9;
        return tone(phase) + ((bright * remaining) >> 15);
    }
    case FX_SLEIGH:
        // Loose pellets hitting several differently sized shells.
        return (tone(phase) + tone(phase + t*18147000u) + tone(phase*2 + t*99000000u)
                + grain(seed, 0)) / 4;
    default:
        return 0;
    }
}

void cue_mix(int cue, int position, int16_t *io, int count) {
    if (!io || position < 0 || count <= 0) return;
    int n;
    const effect *track = track_for(cue, &n);
    static const uint8_t attack_ms[] = {2, 36, 17, 7, 90, 4, 5, 11};
    for (int j = 0; j < n; ++j) {
        const effect *e = track + j;
        int start = 24 * e->ms - position;
        if (start >= count) break;
        int length = 24 * e->length, end = start + length;
        if (end <= 0) continue;
        if (end > count) end = count;
        uint32_t step = UINT32_MAX / (length - 1);
        int rise = 32768 / (24 * attack_ms[e->instrument]);
        for (int i = start > 0 ? start : 0; i < end; ++i) {
            int t = i - start;
            int left = 32767 - (int)((step * (uint32_t)t) >> 17);
            int envelope = left * left >> 15;
            if (t * rise < 32768) envelope = (envelope * (t*rise)) >> 15;
            int gain = (envelope * e->gain) >> 15;
            int v = io[i] + ((gain * effect_voice(e, t, left)) >> 15);
            io[i] = v > INT16_MAX ? INT16_MAX : v < INT16_MIN ? INT16_MIN : v;
        }
    }
}
