/*
 * The Radeons' hardware pointer (dce_cursor.h). Pure, and in LEAFCODE in the
 * 16-bit driver (leaf16.h); tests\host\test_dce_cursor.c. And DCN 2.1's
 * (dcn21_cursor.h), which differs in what a pixel is on a 256-colour screen.
 */
#include "velocity9x/dce_cursor.h"
#include "velocity9x/dcn21_cursor.h"

#define V9X_DCE_CURSOR_PAGE_MASK 0x00000ffful
#define V9X_DCE_CURSOR_KEEP      0x80000000ul
#define V9X_DCE_CURSOR_WHITE     0x00fffffful

/* A mask bit, most significant first, in a 4-byte row. */
#define V9X_DCE_CURSOR_BIT(mask, at, col) \
    (((mask)[(at) + ((col) >> 3)] >> (7u - ((col) & 7u))) & 1u)

v9x_u32 V9X_LEAF_FAR v9x_dce_cursor_offset(v9x_u32 visible)
{
    return (visible + V9X_DCE_CURSOR_PAGE_MASK) & ~V9X_DCE_CURSOR_PAGE_MASK;
}

v9x_u16 V9X_LEAF_FAR v9x_dce_cursor_can_show(
    const struct v9x_flip_cursor *shape)
{
    return shape->shown != 0u &&
           (shape->bits_pixel == 1u || shape->bits_pixel == 16u ||
            shape->bits_pixel == 32u) ? 1u : 0u;
}

/* A 5:6:5 pixel at eight bits a channel, its upper bits repeated below. */
static v9x_u32 v9x_dce_cursor_565(v9x_u16 pixel)
{
    v9x_u16 red = (v9x_u16)((pixel >> 11) & 0x1fu);
    v9x_u16 green = (v9x_u16)((pixel >> 5) & 0x3fu);
    v9x_u16 blue = (v9x_u16)(pixel & 0x1fu);

    red = (v9x_u16)((red << 3) | (red >> 2));
    green = (v9x_u16)((green << 2) | (green >> 4));
    blue = (v9x_u16)((blue << 3) | (blue >> 2));
    return ((v9x_u32)red << 16) | (v9x_u32)(v9x_u16)((green << 8) | blue);
}

v9x_u16 V9X_LEAF_FAR v9x_dcn21_cursor_can_show(
    const struct v9x_flip_cursor *shape)
{
    v9x_u16 row;
    v9x_u16 col;
    v9x_u16 at;
    v9x_u16 image;

    if (shape->shown == 0u ||
        (shape->bits_pixel != 1u && shape->bits_pixel != 8u)) {
        return 0u;
    }
    for (row = 0u; row < shape->height && row < V9X_FLIP_CURSOR_SIDE; ++row) {
        at = (v9x_u16)(row * V9X_FLIP_CURSOR_ROW_BYTES);
        image = (v9x_u16)(row * V9X_FLIP_CURSOR_COLOR_ROW_BYTES);
        for (col = 0u; col < shape->width && col < V9X_FLIP_CURSOR_SIDE;
             ++col) {
            if (V9X_DCE_CURSOR_BIT(shape->and_mask, at, col) != 0u &&
                (shape->bits_pixel == 1u
                     ? V9X_DCE_CURSOR_BIT(shape->xor_mask, at, col)
                     : shape->color[image + col]) != 0u) {
                return 0u;
            }
        }
    }
    return 1u;
}

/* The pixel that looks up a palette entry (dcn21_cursor.h). */
static v9x_u32 v9x_dcn21_cursor_entry(v9x_u16 entry)
{
    if (entry >= 0x80u) {
        --entry;
    }
    return ((v9x_u32)entry << 16) | (v9x_u32)(v9x_u16)((entry << 8) | entry);
}

/* One row; PALETTE: entries for dcn21_cursor.h, not colours. */
static void v9x_dce_cursor_fill(const struct v9x_flip_cursor *shape,
                                v9x_u16 row, v9x_u32 *pixels,
                                v9x_u16 palette)
{
    const v9x_u8 *image;
    v9x_u16 col;
    v9x_u16 at;
    v9x_u32 value;

    for (col = 0u; col < V9X_DCE_CURSOR_SIDE; ++col) {
        pixels[col] = V9X_DCE_CURSOR_KEEP;
    }
    if (row >= shape->height || row >= V9X_FLIP_CURSOR_SIDE) {
        return;
    }
    at = (v9x_u16)(row * V9X_FLIP_CURSOR_ROW_BYTES);
    image = shape->color + (v9x_u16)(row * V9X_FLIP_CURSOR_COLOR_ROW_BYTES);
    for (col = 0u; col < shape->width && col < V9X_FLIP_CURSOR_SIDE; ++col) {
        if (shape->bits_pixel == 1u) {
            value = V9X_DCE_CURSOR_BIT(shape->xor_mask, at, col) != 0u
                        ? V9X_DCE_CURSOR_WHITE : 0ul;
            if (palette != 0u) {
                /* Entries 0 and FFh, as the DIB Engine draws it. */
                value = v9x_dcn21_cursor_entry((v9x_u16)(value & 0xfful));
            }
        } else if (shape->bits_pixel == 8u) {
            value = v9x_dcn21_cursor_entry((v9x_u16)image[0]);
            ++image;
        } else if (shape->bits_pixel == 16u) {
            value = v9x_dce_cursor_565(
                (v9x_u16)(image[0] | ((v9x_u16)image[1] << 8)));
            image += 2;
        } else {
            value = ((v9x_u32)image[2] << 16) |
                    (v9x_u32)(v9x_u16)(image[0] | ((v9x_u16)image[1] << 8));
            image += 4;
        }
        if (V9X_DCE_CURSOR_BIT(shape->and_mask, at, col) != 0u) {
            value |= V9X_DCE_CURSOR_KEEP;
        }
        pixels[col] = value;
    }
}

void V9X_LEAF_FAR v9x_dce_cursor_row(const struct v9x_flip_cursor *shape,
                                     v9x_u16 row, v9x_u32 *pixels)
{
    v9x_dce_cursor_fill(shape, row, pixels, 0u);
}

void V9X_LEAF_FAR v9x_dcn21_cursor_row(const struct v9x_flip_cursor *shape,
                                       v9x_u16 row, v9x_u32 *pixels)
{
    v9x_dce_cursor_fill(shape, row, pixels, 1u);
}

/* One axis: where the image starts on the screen, and how much of it is cut
 * off before that. */
static v9x_u16 v9x_dce_cursor_axis(v9x_s16 at, v9x_u16 *cut)
{
    if (at >= 0) {
        *cut = 0u;
        return (v9x_u16)at;
    }
    *cut = at <= -(v9x_s16)V9X_DCE_CURSOR_SIDE
               ? (v9x_u16)(V9X_DCE_CURSOR_SIDE - 1u)
               : (v9x_u16)-at;
    return 0u;
}

void V9X_LEAF_FAR v9x_dce_cursor_place(v9x_s16 left, v9x_s16 top,
                                       v9x_u32 *position, v9x_u32 *hot_spot)
{
    v9x_u16 cut_x;
    v9x_u16 cut_y;
    v9x_u16 x = v9x_dce_cursor_axis(left, &cut_x);
    v9x_u16 y = v9x_dce_cursor_axis(top, &cut_y);

    *position = ((v9x_u32)x << 16) | y;
    *hot_spot = ((v9x_u32)cut_x << 16) | cut_y;
}
