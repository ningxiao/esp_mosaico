#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { RIVER_FPS = 30, RIVER_FRAMES = 8 * RIVER_FPS };

// Half-open 320px source bounds. Layers can advance on different samples.
enum { RIVER_LAYERS = 3, RIVER_LANTERN_STEP = RIVER_FPS / 6 };
typedef struct { int16_t x0, y0, x1, y1; } river_rect;
typedef struct {
    river_rect flight, layer[RIVER_LAYERS];
    uint8_t halo;
} river_bounds;
/* Panel path, 320px source, frame must be in [0, RIVER_FRAMES). */
river_bounds jiangnan_panel(uint16_t *out, const uint16_t *background, int frame,
                            bool lit, const uint16_t *rows);
/* As above, with a read-only 480px front frame of the same light and motif tick. */
river_bounds jiangnan_panel_reuse(uint16_t *out, const uint16_t *background, int frame,
                                  bool lit, const uint16_t *rows, const uint16_t *front);
river_rect jiangnan_damage(int before, river_bounds old, int after, river_bounds now);

/* Eight-second loop at RIVER_FPS. Separate native-endian RGB565 buffers:
 * background is 320x320, out is side x side (288, 320, 352 or 384).
 * rows may be NULL to leave the silk panel empty. Bit 15 is on the left. */
void jiangnan_render(uint16_t *out, int side, const uint16_t *background,
                     int frame, bool lit, const uint16_t *rows);

#ifdef __cplusplus
}
#endif
