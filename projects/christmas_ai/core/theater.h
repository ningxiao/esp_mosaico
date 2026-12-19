#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { ARRIVAL, LIGHT_UP, CABIN, OUTSIDE, FIREWORKS, JIANGNAN } scene_id;
typedef struct {
    int scene, fire, lights, brightness, pattern, music, volume, playing;
} theater;

void theater_init(theater *s);
void christmas_countdown(int64_t unix_seconds, char *out, size_t capacity);
bool theater_apply(theater *s, const char *action, int value);
int scene_frames(int scene);
/* 16 rows of a 16x16 sprite, MSB on the left. */
void theater_matrix(int pattern, int tick, uint16_t rows[16]);
/* Clock in mono samples at 24 kHz. */
int score_length(int music);
void score_play(int music, int position, int16_t *out, int count);
/* One-shot effects. Position is absolute, in 24 kHz mono samples.
   Mix onto an existing score block or a zeroed buffer. */
enum { CUE_NONE, CUE_OUTSIDE, CUE_HOME, CUE_ARRIVAL, CUE_LIGHT_UP };
/* Only for an active opening sequence. Browsing scenes does not start music. */
int opening_cue(int scene);
int scene_cue(int old_scene, int new_scene);
int cue_length(int cue);
void cue_mix(int cue, int position, int16_t *io, int count);
