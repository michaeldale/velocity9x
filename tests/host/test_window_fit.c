/* velocity9x\window_fit.h: the window Direct3D 9 leaves with a frame's
 * inside. The numbers are D9WIN's on the HD 5450. */
#include <stdio.h>

#include "velocity9x/window_fit.h"

static unsigned int window_fit_failures;

#define FITCHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL window_fit:%d: %s\n", __LINE__, #condition); \
            ++window_fit_failures; \
        } \
    } while (0)

unsigned int v9x_run_window_fit_tests(void)
{
    window_fit_failures = 0u;

    /* A 1024x768 game on a 1024x768 desktop, and the same at 800x600. */
    FITCHECK(v9x_window_inside_stale(0x94000000ul, 0l, 0l, 1024l, 768l,
                                     1016l, 741l, 1024l, 768l) == 1ul);
    FITCHECK(v9x_window_inside_stale(0x94000000ul, 0l, 0l, 800l, 600l,
                                     792l, 573l, 800l, 600l) == 1ul);

    /* The inside is the window: any other size, or a window without a frame
     * from the start. */
    FITCHECK(v9x_window_inside_stale(0x90000000ul, 0l, 0l, 1024l, 768l,
                                     1024l, 768l, 1024l, 768l) == 0ul);

    /* A window that has its frame by its style keeps the smaller inside. */
    FITCHECK(v9x_window_inside_stale(0x14cf0000ul, 0l, 0l, 1024l, 768l,
                                     1016l, 741l, 1024l, 768l) == 0ul);
    FITCHECK(v9x_window_inside_stale(0x14c00000ul, 0l, 0l, 1024l, 768l,
                                     1018l, 743l, 1024l, 768l) == 0ul);

    /* One that is not the whole screen is the program's own affair. */
    FITCHECK(v9x_window_inside_stale(0x94000000ul, 0l, 0l, 640l, 448l,
                                     632l, 421l, 1024l, 768l) == 0ul);
    FITCHECK(v9x_window_inside_stale(0x94000000ul, 20l, 20l, 1024l, 768l,
                                     1016l, 741l, 1024l, 768l) == 0ul);
    FITCHECK(v9x_window_inside_stale(0x94000000ul, 0l, 0l, 0l, 0l,
                                     0l, 0l, 0l, 0l) == 0ul);

    printf("window_fit: %s\n", window_fit_failures == 0u ? "ok" : "FAILED");
    return window_fit_failures;
}
