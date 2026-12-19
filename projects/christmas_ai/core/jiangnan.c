#include "jiangnan.h"

#include <stdlib.h>
#include <string.h>

/* Geometry is in thousandths of the canvas, with 8 subpixels for fine
 * strokes. Opacity runs from 0 to 32, suitable for packed RGB565. */
typedef struct {
    uint16_t *pixels;
    int side;
    int t;
    bool lit;
    int8_t dx8, dy8;  // fractional translation in eighths of a canvas unit
    river_rect *flight;
} canvas;

static inline void include_rect(river_rect *r, int x0, int y0, int x1, int y1)
{
    if (x1 <= 0 || y1 <= 0 || x0 >= 320 || y0 >= 320 || x0 >= x1 || y0 >= y1) return;
    if (x0 < r->x0) r->x0 = x0 < 0 ? 0 : x0;
    if (y0 < r->y0) r->y0 = y0 < 0 ? 0 : y0;
    if (x1 > r->x1) r->x1 = x1 > 320 ? 320 : x1;
    if (y1 > r->y1) r->y1 = y1 > 320 ? 320 : y1;
}

#define RGB(c) ((((c) >> 8) & 0xf800) | (((c) >> 5) & 0x07e0) | (((c) >> 3) & 0x001f))

static inline uint16_t mix(uint16_t a, uint16_t b, unsigned opacity)
{
    const uint32_t mask = 0x07e0f81f;
    uint32_t x = (a | ((uint32_t)a << 16)) & mask;
    uint32_t y = (b | ((uint32_t)b << 16)) & mask;
    x = (x + ((y - x) * opacity >> 5)) & mask;
    return (uint16_t)(x | (x >> 16));
}

static int scale(canvas c, int x)
{
    return (x * c.side + 500) / 1000;
}

// Half ticks let the water sample the same eight-second paths at 12 Hz.
static int wave2(int t)
{
    int p = t % 144;
    int v = p * (144 - p) / 52;
    return (t / 144) % 2 ? -v : v;
}

static int wave(int t)
{
    return wave2(2*t);
}

static void backdrop(canvas c, const uint16_t *background)
{
    if (c.side == 320) {
        memcpy(c.pixels, background, 320 * 320 * sizeof(*background));
        return;
    }
    /* Use the same pixel-center map in both directions. */
    uint16_t map[384];
    for (int i = 0; i < c.side; ++i) {
        int q = ((2 * i + 1) * 320 * 16) / c.side - 16;
        map[i] = q < 0 ? 0 : q > 319 * 32 ? 319 * 32 : (uint16_t)q;
    }
    for (int y = 0; y < c.side; ++y) {
        int v = map[y] >> 5;
        const uint16_t *a = background + 320 * v;
        const uint16_t *b = v == 319 ? a : a + 320;
        for (int x = 0; x < c.side; ++x) {
            int u = map[x] >> 5, w = u == 319 ? u : u + 1;
            int fx = map[x] & 31;
            c.pixels[y * c.side + x] = mix(mix(a[u], a[w], fx), mix(b[u], b[w], fx), map[y] & 31);
        }
    }
}

static inline void paint(canvas c, int x, int y, uint16_t color, int opacity)
{
    if ((unsigned)x >= (unsigned)c.side || (unsigned)y >= (unsigned)c.side) return;
    if (c.flight && opacity) include_rect(c.flight, x, y, x+1, y+1);
    uint16_t *p = c.pixels + y * c.side + x;
    *p = opacity == 32 ? color : mix(*p, color, opacity);
}

static void disk(canvas c, int x, int y, int radius, uint16_t color, int alpha)
{
    int cx = scale(c, x * 8 + c.dx8), cy = scale(c, y * 8 + c.dy8);
    int r = scale(c, radius * 8);
    int edge = (r + 4) * (r + 4);
    // Pixel centers are 8*n+4. Only centers strictly inside the
    // antialiased radius r+4 can contribute.
    int left = (cx - r) / 8, right = (cx + r - 1) / 8;
    int top = (cy - r) / 8, bottom = (cy + r - 1) / 8;
    if (left < 0) left = 0;
    if (right >= c.side) right = c.side - 1;
    if (top < 0) top = 0;
    if (bottom >= c.side) bottom = c.side - 1;
    for (int j = top; j <= bottom; ++j) {
        int dy = j * 8 + 4 - cy;
        uint16_t *line = c.pixels + j * c.side;
        for (int i = left; i <= right; ++i) {
            int dx = i * 8 + 4 - cx;
            int coverage = edge - dy * dy - dx * dx;
            if (coverage <= 0) continue;
            int a = coverage >= r * 16 ? alpha : alpha * coverage / (r * 16);
            line[i] = a == 32 ? color : mix(line[i], color, a);
        }
    }
}

static void stroke(canvas c, int x, int y, int u, int v, int radius, uint16_t color)
{
    int dx = u - x, dy = v - y;
    int steps = (abs(dx) + abs(dy)) / 2 + 1;
    for (int i = 0; i <= steps; ++i)
        disk(c, x + i * dx / steps, y + i * dy / steps, radius, color, 32);
}

static void glow(canvas c, int x, int y, int radius, uint16_t color, int alpha, bool behind_silk)
{
    int cx = scale(c, x), cy = scale(c, y), r = scale(c, radius);
    if (alpha <= 0 || r <= 0) return;
    // Each opacity covers four mirrored pixels. Skip the rectangle fully
    // hidden by the silk window, and trim the zero-alpha outer ring.
    int shade_w = behind_silk ? scale(c, 116) : -1;
    int shade_h = behind_silk ? scale(c, 140) : -1;
    // Find the first radial weight whose integer alpha is nonzero.
    int edge = 1;
    while (alpha * edge * edge < 4096) ++edge;
    int cutoff = r * r * (64 - edge) / 64;
    int right = r;
    for (int j = 0; j * j <= cutoff; ++j) {
        while (right * right + j * j > cutoff) --right;
        int span = r * r - j * j;
        for (int i = j <= shade_h ? shade_w + 1 : 0; i <= right; ++i) {
            int a = (span - i * i) * 64 / (r * r);
            int opacity = alpha * a * a / 4096;
            paint(c, cx + i, cy + j, color, opacity);
            if (i) paint(c, cx - i, cy + j, color, opacity);
            if (j) paint(c, cx + i, cy - j, color, opacity);
            if (i && j) paint(c, cx - i, cy - j, color, opacity);
        }
    }
}

// One five-frame group: lantern, water, sky, water, sky. Sampling in
// half ticks keeps the two water steps equal even across a seek or wrap.
enum { TOWN, WATER, SKY };
_Static_assert(RIVER_LAYERS == SKY + 1 && RIVER_LANTERN_STEP == 5, "unexpected river cadence");

static int panel_tick(int frame, int layer)
{
    if (layer == TOWN) return frame / RIVER_LANTERN_STEP * 6;
    int offset = layer == WATER ? 2 : 1;
    return ((frame + offset) % RIVER_FRAMES) * 2 / RIVER_LANTERN_STEP * 3;
}

static void snow(canvas c, int frame, river_bounds *bounds)
{
    int ticks[RIVER_LAYERS];
    for (int i = 0; i < RIVER_LAYERS; ++i)
        ticks[i] = bounds ? panel_tick(frame, i) : 2*c.t;
    /* Flakes fade out before wrapping. Slow and fast layers share an
     * eight-second period without crossing the entire image in lockstep. */
    for (int i = 0; i < 86; ++i) {
        int x = (i * 197 + i * i * 23) % 1031 - 15;
        int y = (i * 373 + i * i * 17) % 1267 - 310;
        int speed = 8 + i % 9;
        int layer = TOWN;
        if (bounds) {
            // Keep a flake on one clock for its entire fall. Group distant
            // trajectories over the arch, away from the lower two corners.
            // Fine snow over the distant bridge should move by less than
            // two panel pixels per water sample, even on the fastest path.
            speed = (speed + 2) / 2;
            int end = y + 144 * speed / 4;
            if (i == 45) {
                // Keep a moonlit flake moving between water samples, even
                // while the sleigh is entirely off screen at the loop seam.
                layer = SKY;
                x = 575;
                y = 100;
            } else if (end > 665 || end < 300 || x >= 500) {
                layer = WATER;
                if (x < 325) x += 330;
                if (x > 720) x -= 300;
                if (end < 300) y += 300 - end + i % 5 * 36;
                if (y > 820) y -= 160;
            }
        }
        int t = (ticks[layer] + i * 106) % 288;
        int drift = wave2(t + i * 10);
        x += drift / 4 + t / 10;
        y += t * speed / 8;
        int a = t < 36 ? t/2 : t > 252 ? (288-t)/2 : 18;
        if (bounds && layer != SKY) {
            // Fade into the haze above the roofs and below the reflections.
            if (a > (y-220)/2) a = (y-220)/2;
            if (a > (910-y)/2) a = (910-y)/2;
        }
        if (a <= 0) continue;
        if (bounds) {
            c.dx8 = 2 * (drift % 4) + (t % 10) * 8 / 10;
            c.dy8 = t * speed % 8;
            int u = scale(c, x), v = scale(c, y);
            int r = i % 7 ? 2 : 3;
            include_rect(&bounds->layer[layer], u-r,v-r,u+r+1,v+r+1);
        }
        if (i % 7 == 0) disk(c, x, y, 7, RGB(0xd3eaff), a / 4);
        disk(c, x, y, 2 + i % 3, RGB(0xf8ffff), i % 7 ? a : a + a / 2);
    }
}

// Distribute the end pixels of a reflection across adjacent columns.
static void ripple(canvas c, int left8, int right8, int y, uint16_t color, int a)
{
    int left = left8 / 8, right = right8 / 8;
    int l = ((left8 & 7)*a + 4)/8, r = ((right8 & 7)*a + 4)/8;
    paint(c, left, y, color, a-l);
    for (int x = left+1; x <= right; ++x) paint(c, x, y, color, a);
    if (r) paint(c, right+1, y, color, r);
}

static void lotus(canvas c, int x, int y, int r, int phase, river_rect *bounds)
{
    int t = c.t + 2*phase;
    int drift = wave2(t), bob = wave2(3*t);
    x += drift / 4;
    y += bob / 30;
    if (bounds) {
        c.dx8 = 2 * (drift % 4);
        c.dy8 = (bob % 30) * 8 / 30;
        int u = scale(c, x);
        // At peak alpha 21, glow needs radial weight >= 14, so the
        // nonzero radius is at most sqrt(50/64) < 0.884 of the nominal.
        // Include the last reflection and both rows of its feathered edge.
        int halo = c.lit ? 884 * scale(c, 2*r) / 1000 : scale(c, r + r/8) + 1;
        include_rect(bounds, u-halo, scale(c, y-r/3)-halo,
                     u+halo+1, c.lit ? scale(c, y+4+r*11/6)+2 : scale(c, y+r/8)+2);
    }
    if (c.lit) {
        /* Small broken strokes rather than distorting the riverbank. */
        for (int i = 1; i <= 11; ++i) {
            int dx = wave2(3 * t + i * 86) * r;
            int w = (120 + wave2(t * 2 + i * 62)) * r;
            int line = y + 4 + r * i / 6;
            int left8, right8, v8;
            if (bounds) {
                int center = 8*x + c.dx8 + 8*dx/270;
                left8 = scale(c, center - 8*w/370);
                right8 = scale(c, center + 8*w/370);
                v8 = scale(c, 8*line + c.dy8);
            } else {
                left8 = 8*scale(c, x + dx/270 - w/370);
                right8 = 8*scale(c, x + dx/270 + w/370);
                v8 = 8*scale(c, line);
            }
            int a = 22 - i, lower = ((v8 & 7)*a + 4)/8;
            uint16_t color = i % 3 ? RGB(0xff8732) : RGB(0xffdd75);
            ripple(c, left8, right8, v8/8, color, a-lower);
            if (lower) ripple(c, left8, right8, v8/8+1, color, lower);
        }
        glow(c, x, y - r / 3, 2 * r, RGB(0xff7b1b), 18 + wave2(4 * t) / 26, false);
        disk(c, x, y - r / 2, r / 3, RGB(0xff9a26), 32);
        disk(c, x, y - r / 2, r / 5, RGB(0xfff8ae), 32);
    }
    for (int d = -1; d <= 1; d += 2) {
        stroke(c, x, y, x + d * r, y - r / 2, r / 8, RGB(0xd94437));
        stroke(c, x, y, x + d * r / 2, y - r / 2, r / 7,
               c.lit ? RGB(0xffb75f) : RGB(0xb75a54));
    }
    stroke(c, x - r / 2, y, x + r / 2, y, r / 10, RGB(0x902333));
    disk(c, x, y - r / 6, r / 6, c.lit ? RGB(0xffde73) : RGB(0xb74f4c), 32);
}

// Fully opaque at 320px, including the frame's inner rails and every dot.
// Leave the translucent corners, moving tassels and outer glow live.
enum { PANE_LEFT = 31, PANE_RIGHT = 110, PANE_TOP = 66, PANE_BOTTOM = 150 };

/* The silk window stays still so the motif and its browser overlay
 * share the same [130,310) x [250,430) placement at every resolution. */
static void silk(canvas c, const uint16_t *rows, bool reuse)
{
    uint16_t center = c.lit ? RGB(0xaa2420) : RGB(0x551729);
    uint16_t edge = c.lit ? RGB(0x670c1b) : RGB(0x2e1022);
    uint16_t bright = c.lit ? RGB(0xff9e32) : RGB(0x8b2830);
    uint16_t dark = c.lit ? RGB(0xcc1016) : RGB(0x4e1520);
    uint16_t pane[33], rim[33];
    for (int i = 0; i <= 32; ++i) {
        pane[i] = mix(center, edge, i);
        rim[i] = mix(bright, dark, i);
    }
    // Convert the horizontal silk coordinates once per column.
    int left = scale(c, 74), width = scale(c, 366) - left;
    uint8_t column[(384 * (366 - 74) + 999) / 1000];
    for (int i = 0; i < width; ++i)
        column[i] = abs(((i + left) * 1000 + 500) / c.side - 220);
    for (int j = scale(c, 196); j < scale(c, 484); ++j) {
        int v = abs((j * 1000 + 500) / c.side - 340);
        int outer = 144 - v * v / 900;
        uint16_t *out = c.pixels + j * c.side + left;
        bool skip = reuse && j >= PANE_TOP && j < PANE_BOTTOM;
        for (int i = 0; i < width; ++i) {
            if (skip && i == PANE_LEFT-left) i = PANE_RIGHT-left;
            int u = column[i];
            if (u > outer) continue;
            if (u <= 99 && v <= 99) {
                out[i] = pane[(u * u + v * v) / 620];
            } else {
                int a = abs(u - 117) + v / 9;
                if (u <= 99) a = abs(v - 113) + u / 8;
                out[i] = u >= outer - 5 ? RGB(0x6d1420) : rim[a > 32 ? 32 : a];
            }
        }
    }
    if (!rows || reuse) return;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            if (!(rows[y] & (0x8000u >> x))) continue;
            int u = 130 + (x * 180 + 90 + 8) / 16;
            int v = 250 + (y * 180 + 90 + 8) / 16;
            disk(c, u, v, 5, c.lit ? RGB(0xffef86) : RGB(0xefbb77), 32);
            if (c.lit) disk(c, u, v, 3, RGB(0xfffbc1), 32);
        }
    }
}

/* A brass-capped silk tassel. Swing increases from the rigid bead down
 * to the individual filaments, without moving its attachment point. */
static void tassel(canvas c, int x, int y, int length, int phase)
{
    int swing = wave(c.t * 2 + phase) * length / 920;
    int knot = x + swing / 3, top = y + length / 3;
    int radius = length / 13;
    stroke(c, x, y, knot, top, 2, RGB(0xd7812b));
    disk(c, knot, top - radius, radius, RGB(0x791627), 32);
    disk(c, knot, top - radius, radius * 3 / 4, RGB(0xdf3520), 32);
    disk(c, knot - radius / 3, top - radius * 4 / 3, radius / 3, RGB(0xffda83), 32);
    for (int i = -3; i <= 3; ++i) {
        int u = x + swing + i * radius / 2 + wave(3 * c.t + i * 9 + phase + 36) / 32;
        int v = y + length - abs(i) * 3;
        uint16_t shade = i == -1 ? RGB(0xffedab) : i % 2 ? RGB(0xce5216) : RGB(0xffb82e);
        stroke(c, knot + i * radius / 5, top, u, v, radius / 4, shade);
    }
    stroke(c, knot - radius / 2, top + 4, knot + radius / 2, top + 4, 4, RGB(0xac511c));
    stroke(c, knot - radius / 2, top + 3, knot + radius / 2, top + 3, 2, RGB(0xffce54));
}

static int lantern_halo(canvas c)
{
    return c.lit ? 19 + wave(c.t * 2) / 33 : 0;
}

static void lantern(canvas c, const uint16_t *rows, const uint16_t *front)
{
    const uint16_t gold = c.lit ? RGB(0xffca56) : RGB(0xbf803a);
    const uint16_t tip = c.lit ? RGB(0xffefa2) : RGB(0xe5aa5d);
    const uint16_t bronze = RGB(0x9e4019), wood = RGB(0x4c1120);
    if (c.lit) {
        glow(c, 220, 340, 263, RGB(0xff6920), lantern_halo(c), true);
        glow(c, 220, 340, 212, RGB(0xffb527), 20, true);
    }
    stroke(c, 220, 132, 220, 173, 5, wood);
    stroke(c, 219, 132, 219, 173, 2, gold);
    disk(c, 220, 132, 8, bronze, 32);
    disk(c, 218, 130, 4, tip, 32);
    for (int d = -1; d <= 1; d += 2) {
        stroke(c, 220, 141, 220 + d * 119, 197, 3, wood);
        stroke(c, 220, 140, 220 + d * 119, 196, 1, gold);
        tassel(c, 220 + d * 122, 451, 108, 70 + d * 16);
    }
    tassel(c, 220, 477, 179, 36);
    silk(c, rows, front != NULL);

    /* Dark lacquer roof rising at the corners, repeated on the base. */
    for (int x = scale(c, 67); x < scale(c, 373); ++x) {
        int u = abs((x * 1000 + 500) / c.side - 220);
        int rise = u * u / 880;
        int roof = 165 + u * 2 / 5 - rise;
        int floor = 504 - u / 4 - rise / 2;
        int eave = 222 - rise;
        int foot = 458 - rise / 3;
        for (int j = scale(c, roof); j <= scale(c, eave); ++j) {
            int v = (j * 1000 + 500) / c.side;
            uint16_t col = v < eave - 22 ? RGB(0x842623) : wood;
            if (v < roof + 5 || v > eave - 6) col = bronze;
            if (abs(v - roof - 4) < 2 || abs(v - eave + 17) <= 2) col = gold;
            if (abs(v - eave + 4) < 2) col = tip;
            paint(c, x, j, col, 32);
        }
        for (int j = scale(c, foot); j < scale(c, floor); ++j) {
            int v = (j * 1000 + 500) / c.side;
            uint16_t col = v > foot + 19 ? RGB(0x761826) : wood;
            if (v < foot + 5 || abs(v - foot - 16) <= 2 || v > floor - 5) col = gold;
            paint(c, x, j, col, 32);
        }
    }
    disk(c, 220, 163, 11, bronze, 32);
    disk(c, 218, 160, 8, gold, 32);
    disk(c, 215, 158, 3, tip, 32);
    for (int d = -1; !front && d <= 1; d += 2) {
        int x = 220 + d * 98;
        int y = 340 + d * 98;
        /* Framing rails with a narrow gilt inlay and inset fret corners. */
        stroke(c, x, 214, x, 458, 6, wood);
        stroke(c, x, 214, x, 458, 2, gold);
        stroke(c, 122, y, 318, y, 5, wood);
        stroke(c, 122, y, 318, y, 2, gold);
        for (int e = -1; e <= 1; e += 2) {
            int v = 340 + e * 98;
            stroke(c, x, v - e * 22, x + d * 12, v - e * 22, 2, bronze);
            stroke(c, x + d * 12, v - e * 22, x + d * 12, v, 2, bronze);
            disk(c, x, v, 7, bronze, 32);
            disk(c, x - 1, v - 2, 4, tip, 32);
        }
    }
    for (int d = -1; d <= 1; d += 2) {
        stroke(c, 220 + d * 140, 198, 220 + d * 152, 174, 5, bronze);
        disk(c, 220 + d * 152, 174, 6, tip, 32);
        for (int n = 1; n <= 3; ++n)
            stroke(c, 220 + d * n * 9, 168 + n * 3, 220 + d * n * 34, 200 - n * 4, 2, bronze);
        for (int i = -4; i <= 4; ++i) {
            int u = 220 + i * 28;
            int v = d < 0 ? 211 - i * i : 468 - i * i / 3;
            disk(c, u, v, 3, gold, 32);
        }
        int rib = 220 + d * 135;
        stroke(c, rib - d * 11, 201, rib + d * 4, 340, 2, gold);
        stroke(c, rib + d * 4, 340, rib - d * 11, 452, 2, gold);
        /* Openwork diamond over each narrow, illuminated side pane. */
        int axis = 220 + d * 119;
        for (int e = -1; e <= 1; e += 2) {
            int v = 340 + e * 32;
            stroke(c, axis - 11, 340, axis, v, 2, bronze);
            stroke(c, axis + 11, 340, axis, v, 2, bronze);
            stroke(c, axis, v, axis, v + e * 24, 1, gold);
            disk(c, axis, v + e * 24, 4, tip, 32);
        }
        disk(c, axis, 340, 5, tip, 32);
    }
    // Recover one exact sample per source pixel after the edge strokes.
    // The front is the expanded RGB565 image, without any LVGL overlays.
    if (front) {
        for (int y = PANE_TOP; y < PANE_BOTTOM; ++y) {
            const uint16_t *line = front + (3*y/2)*480;
            for (int x = PANE_LEFT; x < PANE_RIGHT; ++x)
                c.pixels[y*320+x] = line[3*x/2];
        }
    }
}

#ifndef JIANGNAN_NO_FLIGHT
#include "flight.h"
#endif

static void render_layers(uint16_t *out, int side, const uint16_t *background,
                          int sample, int ambience, int water_tick, bool lit,
                          const uint16_t *rows, river_bounds *bounds, const uint16_t *front)
{
    if (!out || !background || (side != 288 && side != 320 && side != 352 && side != 384))
        return;
    (void)sample;
    canvas c = {.pixels=out, .side=side, .t=ambience, .lit=lit};
    backdrop(c, background);
#ifndef JIANGNAN_NO_FLIGHT
    if (bounds) {
        c.flight = &bounds->flight;
        bounds->halo = lantern_halo(c);
    }
    fly(c, sample);
    c.flight = NULL;
#endif
    c.t = water_tick;
    river_rect *water = bounds ? &bounds->layer[WATER] : NULL;
    lotus(c, 537, 693, 19, 96, water);
    lotus(c, 744, 776, 26, 16, water);
    lotus(c, 346, 861, 42, 50, water);
    c.t = ambience;
    snow(c, sample, bounds);
    lantern(c, rows, front);
}

void jiangnan_render(uint16_t *out, int side, const uint16_t *background,
                     int frame, bool lit, const uint16_t *rows)
{
    int sample = (frame % RIVER_FRAMES + RIVER_FRAMES) % RIVER_FRAMES;
    int tick = sample * 144 / RIVER_FRAMES;
    render_layers(out, side, background, sample, tick, 2*tick, lit, rows, NULL, NULL);
}

#ifndef JIANGNAN_NO_FLIGHT
river_bounds jiangnan_panel(uint16_t *out, const uint16_t *background, int frame,
                            bool lit, const uint16_t *rows)
{
    return jiangnan_panel_reuse(out, background, frame, lit, rows, NULL);
}

river_bounds jiangnan_panel_reuse(uint16_t *out, const uint16_t *background, int frame,
                                  bool lit, const uint16_t *rows, const uint16_t *front)
{
    // The tassels and motif move on every lantern tick. Its halo is
    // handled separately because the light level often stays constant.
    const river_rect empty = {320,320,0,0};
    river_bounds bounds = {.flight=empty};
    for (int i = 0; i < RIVER_LAYERS; ++i) bounds.layer[i] = empty;
    bounds.layer[TOWN] = (river_rect){22,78,120,212};
    render_layers(out, 320, background, frame, panel_tick(frame,TOWN)/2,
                  panel_tick(frame,WATER), lit, rows, &bounds, front);
    return bounds;
}

static void merge(river_rect *box, river_rect r)
{
    include_rect(box, r.x0, r.y0, r.x1, r.y1);
}

river_rect jiangnan_damage(int before, river_bounds old, int after, river_bounds now)
{
    river_rect box = old.flight;
    merge(&box, now.flight);
    for (int i = 0; i < RIVER_LAYERS; ++i) {
        if (panel_tick(before, i) == panel_tick(after, i)) continue;
        merge(&box, old.layer[i]);
        merge(&box, now.layer[i]);
    }
    if (old.halo != now.halo) include_rect(&box, 0,35,145,184);
    return box;
}
#endif
