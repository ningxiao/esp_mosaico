// Cell centres on the web reference, scaled to the compact buffer if needed.
static int dot_center(int n, int side)
{
    return side == PANEL_SIDE ? 2 + (2*n + 1)*62/32 : 1 + (2*n + 1)*42/32;
}

static void test_plaque(void)
{
    // Keep the host test independent of playback, including the two frame buffers.
    unsigned char saved[sizeof plaque];
    memcpy(saved, &plaque, sizeof plaque);
    const int sides[] = { SOURCE_SIDE, PANEL_SIDE };
    for (int mode = 0; mode < 2; ++mode) {
        int side = sides[mode], width = mode ? 66 : 44;
        int top = mode ? 86 : 58, left = mode ? 61 : 41;
        uint16_t *scratch = calloc((top + width + 1) * side, sizeof *scratch);
        CHECK(scratch);
        uint16_t *board = scratch + top * side + left;
        int center = dot_center(7, side);
        theater state = {.scene = CABIN, .pattern = 0, .lights = 1};
        board[0] = board[-1] = board[width] = 0x1234;
        draw_plaque(&state, 0, scratch, side);
        CHECK(board[0] == 0x1234 && board[-1] == 0x1234 && board[width] == 0x1234);
        CHECK(board[center] == MS_UI_RGB565(MS_UI_COLOR_COPPER));
        CHECK(board[(width-1)*side + center] == MS_UI_RGB565(MS_UI_COLOR_COPPER));
        CHECK(board[dot_center(0, side)*side + center] == MS_UI_RGB565(MS_UI_COLOR_STAR));
        CHECK(board[dot_center(3, side)*side + center] == MS_UI_RGB565(MS_UI_COLOR_TREE));
        CHECK(board[dot_center(2, side)*side + dot_center(6, side)] == MS_UI_RGB565(MS_UI_COLOR_BERRY));
        CHECK(board[dot_center(15, side)*side + center] == MS_UI_RGB565(MS_UI_COLOR_TRUNK));
        if (mode) CHECK(board[2*side + 2] == MS_UI_RGB565(MS_UI_COLOR_PLAQUE));
        state.pattern = 1;
        draw_plaque(&state, 0, scratch, side);
        int heart = dot_center(5, side)*side + center;
        uint16_t rows[16];
        theater_matrix(1, 0, rows);
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                bool on = rows[y] & (0x8000u >> x);
                uint16_t color = on ? MS_UI_RGB565(MS_UI_COLOR_HEART) : MS_UI_RGB565(0x251e1a);
                CHECK(board[dot_center(y, side)*side + dot_center(x, side)] == color);
            }
        }
        state.lights = 0;
        draw_plaque(&state, 0, scratch, side);
        CHECK(board[heart] == ((MS_UI_RGB565(MS_UI_COLOR_HEART) & 0xf7de) >> 1));
        free(scratch);
    }
    memcpy(&plaque, saved, sizeof plaque);
}
