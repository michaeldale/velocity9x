/*
 * The Radeons' hardware pointer (dce_cursor.c): the image's pixels from GDI's
 * masks, its place in memory, and the position registers.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/dce_cursor.h"
#include "velocity9x/dcn21_cursor.h"

static unsigned int dcecur_failures = 0u;

#define DCCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++dcecur_failures; \
    } \
} while (0)

#define CLEAR 0x80000000ul

static struct v9x_flip_cursor dcecur_shape;
static v9x_u32 dcecur_row[V9X_DCE_CURSOR_SIDE];

/* 4 x 2, AND then XOR in 2-byte rows: row 0 black, white, kept, inverted;
 * row 1 kept but for white at the end. */
static void test_dce_cursor_mono(void)
{
    static const v9x_u8 masks[8] = {
        0x3f, 0xff, 0xef, 0xff,
        0x50, 0x00, 0x10, 0x00
    };
    v9x_u16 at;

    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 1, 1, 4, 2, 2, 1u, 1u,
                                 masks) == V9X_STATUS_OK);
    DCCHECK(v9x_dce_cursor_can_show(&dcecur_shape) == 1u);
    v9x_dce_cursor_row(&dcecur_shape, 0u, dcecur_row);
    DCCHECK(dcecur_row[0] == 0x00000000ul && dcecur_row[1] == 0x00fffffful);
    DCCHECK(dcecur_row[2] == CLEAR && dcecur_row[3] == 0x80fffffful);
    for (at = 4u; at < V9X_DCE_CURSOR_SIDE; ++at) {
        DCCHECK(dcecur_row[at] == CLEAR);
    }
    v9x_dce_cursor_row(&dcecur_shape, 1u, dcecur_row);
    DCCHECK(dcecur_row[0] == CLEAR && dcecur_row[2] == CLEAR &&
            dcecur_row[3] == 0x00fffffful);
    /* Rows past the shape, within the kept masks and past them. */
    v9x_dce_cursor_row(&dcecur_shape, 2u, dcecur_row);
    DCCHECK(dcecur_row[0] == CLEAR && dcecur_row[63] == CLEAR);
    v9x_dce_cursor_row(&dcecur_shape, 63u, dcecur_row);
    DCCHECK(dcecur_row[0] == CLEAR && dcecur_row[63] == CLEAR);
}

static void test_dce_cursor_colour(void)
{
    /* 2 x 1 at 5:6:5: red shown, then the screen inverted by green. */
    static const v9x_u8 at16[2 + 4] = {
        0x7f, 0xff, 0x00, 0xf8, 0xe0, 0x07
    };
    static const v9x_u8 at32[2 + 4] = {
        0x7f, 0xff, 0x33, 0x22, 0x11, 0xee
    };
    static const v9x_u8 at8[2 + 2] = { 0x7f, 0xff, 0x20, 0x00 };

    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 2, 1, 2, 1u, 16u,
                                 at16) == V9X_STATUS_OK);
    DCCHECK(v9x_dce_cursor_can_show(&dcecur_shape) == 1u);
    v9x_dce_cursor_row(&dcecur_shape, 0u, dcecur_row);
    DCCHECK(dcecur_row[0] == 0x00ff0000ul && dcecur_row[1] == 0x8000ff00ul &&
            dcecur_row[2] == CLEAR);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 1, 1, 2, 1u, 32u,
                                 at32) == V9X_STATUS_OK);
    DCCHECK(v9x_dce_cursor_can_show(&dcecur_shape) == 1u);
    v9x_dce_cursor_row(&dcecur_shape, 0u, dcecur_row);
    /* The image's own top byte is not the mask. */
    DCCHECK(dcecur_row[0] == 0x00112233ul && dcecur_row[1] == CLEAR);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 2, 1, 2, 1u, 8u,
                                 at8) == V9X_STATUS_OK);
    DCCHECK(v9x_dce_cursor_can_show(&dcecur_shape) == 0u);
    dcecur_shape.shown = 0u;
    dcecur_shape.bits_pixel = 1u;
    DCCHECK(v9x_dce_cursor_can_show(&dcecur_shape) == 0u);
}

/* The Cezanne's 256 colours: palette entries, one less from 80h on. */
static void test_dcn21_cursor_palette(void)
{
    static const v9x_u8 mono[4] = { 0x3f, 0xff, 0x50, 0x00 };
    /* The same without the inverting pixel, but one past the width. */
    static const v9x_u8 plain[4] = { 0x3f, 0xff, 0x48, 0x00 };
    static const v9x_u8 plain8[2 + 6] = {
        0x0f, 0xff, 0x07, 0x7f, 0x80, 0xf9, 0x00, 0x33
    };
    /* 5 x 1: entries 7, 7Fh, 80h, F9h and FFh, the last inverting. */
    static const v9x_u8 at8[2 + 6] = {
        0x0f, 0xff, 0x07, 0x7f, 0x80, 0xf9, 0xff, 0x00
    };
    static const v9x_u8 at16[2 + 2] = { 0x7f, 0xff, 0x00, 0xf8 };

    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 4, 1, 2, 1u, 1u,
                                 mono) == V9X_STATUS_OK);
    DCCHECK(v9x_dcn21_cursor_can_show(&dcecur_shape) == 0u);
    v9x_dcn21_cursor_row(&dcecur_shape, 0u, dcecur_row);
    DCCHECK(dcecur_row[0] == 0ul && dcecur_row[1] == 0x00fefefeul &&
            dcecur_row[2] == CLEAR && dcecur_row[3] == 0x80fefefeul);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 5, 1, 2, 1u, 8u,
                                 at8) == V9X_STATUS_OK);
    DCCHECK(v9x_dcn21_cursor_can_show(&dcecur_shape) == 0u);
    v9x_dcn21_cursor_row(&dcecur_shape, 0u, dcecur_row);
    DCCHECK(dcecur_row[0] == 0x00070707ul && dcecur_row[1] == 0x007f7f7ful &&
            dcecur_row[2] == 0x007f7f7ful && dcecur_row[3] == 0x00f8f8f8ul &&
            dcecur_row[4] == 0x80fefefeul && dcecur_row[5] == CLEAR);
    v9x_dcn21_cursor_row(&dcecur_shape, 1u, dcecur_row);
    DCCHECK(dcecur_row[0] == CLEAR && dcecur_row[63] == CLEAR);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 4, 1, 2, 1u, 1u,
                                 plain) == V9X_STATUS_OK);
    DCCHECK(v9x_dcn21_cursor_can_show(&dcecur_shape) == 1u);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 5, 1, 2, 1u, 8u,
                                 plain8) == V9X_STATUS_OK);
    DCCHECK(v9x_dcn21_cursor_can_show(&dcecur_shape) == 1u);
    DCCHECK(v9x_flip_cursor_take(&dcecur_shape, 0, 0, 1, 1, 2, 1u, 16u,
                                 at16) == V9X_STATUS_OK);
    DCCHECK(v9x_dcn21_cursor_can_show(&dcecur_shape) == 0u);
}

static void test_dce_cursor_place(void)
{
    v9x_u32 position;
    v9x_u32 hot;

    v9x_dce_cursor_place(300, 20, &position, &hot);
    DCCHECK(position == 0x012c0014ul && hot == 0ul);
    v9x_dce_cursor_place(-5, 7, &position, &hot);
    DCCHECK(position == 0x00000007ul && hot == 0x00050000ul);
    v9x_dce_cursor_place(9, -31, &position, &hot);
    DCCHECK(position == 0x00090000ul && hot == 0x0000001ful);
    /* Further off than the image is wide. */
    v9x_dce_cursor_place(-200, -200, &position, &hot);
    DCCHECK(position == 0ul && hot == 0x003f003ful);

    DCCHECK(v9x_dce_cursor_offset(0x4b000ul) == 0x4b000ul);
    DCCHECK(v9x_dce_cursor_offset(64000ul) == 0x10000ul);
    DCCHECK(v9x_dce_cursor_offset(0x300000ul) == 0x300000ul);
}

unsigned int v9x_run_dce_cursor_tests(void)
{
    dcecur_failures = 0u;
    test_dce_cursor_mono();
    test_dce_cursor_colour();
    test_dcn21_cursor_palette();
    test_dce_cursor_place();
    if (dcecur_failures == 0u) {
        printf("dce_cursor: ok\n");
    }
    return dcecur_failures;
}
