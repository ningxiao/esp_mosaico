// Render the same 8-second cycle as on the board. The web canvas supplies the wall art.
#include <stdio.h>
#include <string.h>
#include "jiangnan.h"

static uint16_t paper[320 * 320];
static uint16_t frame[320 * 320];

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "lit") && strcmp(argv[1], "dim"))) return 2;
    if (fread(paper, sizeof paper, 1, stdin) != 1 || fgetc(stdin) != EOF) return 1;
    for (int i = 0; i < RIVER_FRAMES; ++i) {
        jiangnan_render(frame, 320, paper, i, !strcmp(argv[1], "lit"), NULL);
        if (fwrite(frame, sizeof frame, 1, stdout) != 1) return 1;
    }
    return fflush(stdout) == 0 ? 0 : 1;
}
