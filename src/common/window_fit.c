/* See velocity9x\window_fit.h. Pure; tests\host\test_window_fit.c. */
#include "velocity9x/window_fit.h"

v9x_u32 v9x_window_inside_stale(v9x_u32 style, v9x_s32 left, v9x_s32 top,
                                v9x_s32 width, v9x_s32 height,
                                v9x_s32 inside_width, v9x_s32 inside_height,
                                v9x_s32 screen_width, v9x_s32 screen_height)
{
    if ((style & V9X_WINDOW_FRAME_STYLES) != 0ul) {
        return 0ul;
    }
    if (left != 0l || top != 0l || width != screen_width ||
        height != screen_height || screen_width <= 0l ||
        screen_height <= 0l) {
        return 0ul;
    }
    return inside_width < width || inside_height < height ? 1ul : 0ul;
}
