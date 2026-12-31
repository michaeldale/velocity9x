/*
 * The border round a scaled mode (src\common\image_fit.c). The register
 * values are M-P2BQPT's HD 7570 on a 4K monitor, 2026-12-31
 * (docs\probe\route-m-hd7570-4k-2026-12-31\).
 */
#include <stdio.h>

#include "velocity9x/image_fit.h"

static unsigned int fit_failures = 0u;

#define FITCHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            ++fit_failures; \
        } \
    } while (0)

static int fits(v9x_u16 active_width, v9x_u16 active_height, v9x_u16 width,
                v9x_u16 height, v9x_u16 left, v9x_u16 right, v9x_u16 top,
                v9x_u16 bottom)
{
    struct v9x_image_border border;

    return v9x_image_fit(active_width, active_height, width, height,
                         &border) == V9X_TRUE &&
           border.left == left && border.right == right &&
           border.top == top && border.bottom == bottom;
}

static void test_image_fit_keeps_the_shape(void)
{
    /* The monitor's own size: no border at all. */
    FITCHECK(fits(1920u, 1080u, 1920u, 1080u, 0u, 0u, 0u, 0u));
    /* 4:3 and 5:4, as ati-image-size.md's table has them. */
    FITCHECK(fits(1920u, 1080u, 1280u, 960u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 1024u, 768u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 800u, 600u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 512u, 384u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 1280u, 1024u, 285u, 285u, 0u, 0u));
    /* Wider than what is sent: bars above and below. */
    FITCHECK(fits(1600u, 1200u, 1920u, 1080u, 0u, 0u, 150u, 150u));
    /* The odd pixel goes right: 1280x1024 is 1311 wide on 1049 lines. */
    FITCHECK(fits(1600u, 1049u, 1280u, 1024u, 144u, 145u, 0u, 0u));
}

static void test_image_fit_gives_the_old_sizes_4_3(void)
{
    FITCHECK(fits(1920u, 1080u, 320u, 200u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 640u, 400u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 640u, 350u, 240u, 240u, 0u, 0u));
    FITCHECK(fits(1920u, 1080u, 720u, 400u, 240u, 240u, 0u, 0u));
    /* 1600x1200 sent: they fill it, as a 4:3 monitor showed them. */
    FITCHECK(fits(1600u, 1200u, 320u, 200u, 0u, 0u, 0u, 0u));
}

static void test_image_fit_refuses(void)
{
    struct v9x_image_border border = { 9u, 9u, 9u, 9u };

    FITCHECK(v9x_image_fit(0u, 1080u, 640u, 480u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(1920u, 0u, 640u, 480u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(1920u, 1080u, 0u, 480u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(1920u, 1080u, 640u, 0u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(4097u, 1080u, 640u, 480u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(1920u, 1080u, 4096u, 480u, &border) == V9X_FALSE);
    FITCHECK(v9x_image_fit(1920u, 1080u, 480u, 4096u, &border) == V9X_FALSE);
    FITCHECK(border.left == 9u && border.bottom == 9u);
}

static void test_image_fit_reads_the_hd7570(void)
{
    struct v9x_image_fit_state state;
    struct v9x_image_border border;

    /* 1280x960 sent as 1920x1080: the blanks say 1920 and 1080. */
    state.crtc_control = 0x10410311ul;
    state.h_blank = 0x00c00840ul;
    state.v_blank = 0x00290461ul;
    state.viewport_start = 0ul;
    state.viewport_size = 0x050003c0ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_TRUE);
    FITCHECK(border.left == 240u && border.right == 240u &&
             border.top == 0u && border.bottom == 0u);

    state.viewport_size = 0x07800438ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_TRUE);
    FITCHECK(border.left == 0u && border.right == 0u &&
             border.top == 0u && border.bottom == 0u);

    /* Off, panned, larger than what is sent, or no timing. */
    state.crtc_control = 0x10410310ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_FALSE);
    state.crtc_control = 0x10410311ul;
    state.viewport_start = 1ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_FALSE);
    state.viewport_start = 0ul;
    state.viewport_size = 0x064004b0ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_FALSE);
    state.viewport_size = 0x050003c0ul;
    state.h_blank = 0ul;
    FITCHECK(v9x_image_fit_registers(&state, &border) == V9X_FALSE);
}

unsigned int v9x_run_image_fit_tests(void)
{
    test_image_fit_keeps_the_shape();
    test_image_fit_gives_the_old_sizes_4_3();
    test_image_fit_refuses();
    test_image_fit_reads_the_hd7570();
    return fit_failures;
}
