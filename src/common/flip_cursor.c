/*
 * The Windows cursor drawn into flipped pages; see velocity9x\flip_cursor.h.
 *
 * The capture runs in the 16-bit driver, from the cursor thunks, so it uses
 * 16-bit arithmetic only (a 32-bit multiply there is a near call into the C
 * library, which LEAFCODE cannot reach; leaf16.h). The drawing is the HAL's.
 */
#include "velocity9x/flip_cursor.h"

/* A mask bit, most significant first, in a 4-byte row. */
#define V9X_FLIP_CURSOR_BIT(mask, row, col) \
    (((mask)[(row) * V9X_FLIP_CURSOR_ROW_BYTES + ((col) >> 3)] >> \
      (7u - ((col) & 7u))) & 1u)

#define V9X_FLIP_CURSOR_WHITE8  0xffu
#define V9X_FLIP_CURSOR_WHITE16 0xffffu
#define V9X_FLIP_CURSOR_WHITE32 0x00fffffful

v9x_status V9X_LEAF_FAR v9x_flip_cursor_take(struct v9x_flip_cursor *cursor,
                                             v9x_s16 hot_x, v9x_s16 hot_y,
                                             v9x_s16 width, v9x_s16 height,
                                             v9x_s16 width_bytes,
                                             v9x_u8 planes,
                                             v9x_u8 bits_pixel,
                                             const v9x_u8 *masks)
{
    const v9x_u8 *image;
    v9x_u16 row;
    v9x_u16 col;
    v9x_u16 needed;
    v9x_u16 image_needed;
    v9x_u16 and_row_bytes;
    v9x_u16 xor_row_bytes;
    v9x_u16 from;
    v9x_u16 to;

    /* One plane of 1, 8, 16 or 32 bits, at most 32x32, mask rows long enough
     * for the width: what the arrays below hold. */
    if (masks == 0 || planes != 1u ||
        (bits_pixel != 1u && bits_pixel != 8u && bits_pixel != 16u &&
         bits_pixel != 32u) ||
        width <= 0 || height <= 0 ||
        width > (v9x_s16)V9X_FLIP_CURSOR_SIDE ||
        height > (v9x_s16)V9X_FLIP_CURSOR_SIDE || width_bytes <= 0 ||
        (v9x_u16)width_bytes * 8u < (v9x_u16)width) {
        cursor->shown = 0u;
        return V9X_STATUS_UNSUPPORTED;
    }
    /* width_bytes is the monochrome row, the AND mask's, for a colour
     * shape too: Age of Mythology's 32x32 pointer at 16 bits a pixel came
     * with 4, not the 64 its image rows take (M-KCC008, V9XCURSQ /peek,
     * 2026-12-01). The XOR image follows the AND mask, its rows the
     * width at bits_pixel, padded to a word as a DDB's are. */
    and_row_bytes = (v9x_u16)width_bytes;
    xor_row_bytes = bits_pixel == 1u
                        ? (v9x_u16)width_bytes
                        : (v9x_u16)(((((v9x_u16)width *
                                       (v9x_u16)bits_pixel) + 15u) >> 4) << 1);
    image = masks + and_row_bytes * (v9x_u16)height;
    needed = (v9x_u16)(((v9x_u16)width + 7u) >> 3);
    image_needed = (v9x_u16)(((v9x_u16)width * (v9x_u16)bits_pixel) >> 3);

    for (row = 0u; row < V9X_FLIP_CURSOR_SIDE; ++row) {
        for (col = 0u; col < V9X_FLIP_CURSOR_ROW_BYTES; ++col) {
            to = (v9x_u16)(row * V9X_FLIP_CURSOR_ROW_BYTES + col);
            /* Past the shape: AND 1, XOR 0, the screen kept. */
            cursor->and_mask[to] = 0xffu;
            cursor->xor_mask[to] = 0x00u;
            if (row < (v9x_u16)height && col < needed) {
                cursor->and_mask[to] =
                    masks[(v9x_u16)(row * and_row_bytes + col)];
                if (bits_pixel == 1u) {
                    cursor->xor_mask[to] =
                        image[(v9x_u16)(row * (v9x_u16)width_bytes + col)];
                }
            }
        }
        for (col = 0u; col < V9X_FLIP_CURSOR_COLOR_ROW_BYTES; ++col) {
            to = (v9x_u16)(row * V9X_FLIP_CURSOR_COLOR_ROW_BYTES + col);
            cursor->color[to] = 0x00u;
            if (bits_pixel != 1u && row < (v9x_u16)height &&
                col < image_needed) {
                from = (v9x_u16)(row * xor_row_bytes + col);
                cursor->color[to] = image[from];
            }
        }
    }
    cursor->hot_x = (v9x_u16)hot_x;
    cursor->hot_y = (v9x_u16)hot_y;
    cursor->width = (v9x_u16)width;
    cursor->height = (v9x_u16)height;
    cursor->bits_pixel = bits_pixel;
    cursor->shown = 1u;
    return V9X_STATUS_OK;
}

#if !(defined(__WATCOMC__) && defined(_M_I86))
/* Whether v9x_flip_cursor_draw would draw this cursor on a page of this
 * pixel size at all. A colour image is in the screen's format at the time
 * GDI set it: drawn only on a page of the same pixel size. */
static int v9x_flip_cursor_drawable(const struct v9x_flip_cursor *cursor,
                                    const v9x_u8 *page,
                                    v9x_u32 bytes_per_pixel)
{
    if (cursor == 0 || page == 0 || cursor->shown == 0u ||
        (bytes_per_pixel != 1ul && bytes_per_pixel != 2ul &&
         bytes_per_pixel != 4ul) ||
        cursor->width > V9X_FLIP_CURSOR_SIDE ||
        cursor->height > V9X_FLIP_CURSOR_SIDE) {
        return 0;
    }
    if (cursor->bits_pixel != 1u &&
        (v9x_u32)cursor->bits_pixel != bytes_per_pixel * 8ul) {
        return 0;
    }
    return 1;
}

/* The draw itself, with the shape's top-left at (left, top). */
static v9x_u32 v9x_flip_cursor_draw_at(const struct v9x_flip_cursor *cursor,
                                       v9x_s32 left, v9x_s32 top,
                                       v9x_u8 *page, v9x_u32 pitch,
                                       v9x_u32 bytes_per_pixel,
                                       v9x_u32 width, v9x_u32 height)
{
    v9x_s32 px;
    v9x_s32 py;
    v9x_u32 row;
    v9x_u32 col;
    v9x_u32 and_bit;
    v9x_u32 value;
    v9x_u32 written = 0ul;
    v9x_u32 white = bytes_per_pixel == 1ul ? V9X_FLIP_CURSOR_WHITE8
                    : bytes_per_pixel == 2ul ? V9X_FLIP_CURSOR_WHITE16
                                             : V9X_FLIP_CURSOR_WHITE32;
    const v9x_u8 *image;
    v9x_u8 *line;
    int mono = cursor->bits_pixel == 1u;

    for (row = 0ul; row < (v9x_u32)cursor->height; ++row) {
        py = top + (v9x_s32)row;
        if (py < 0 || (v9x_u32)py >= height) {
            continue;
        }
        line = page + (v9x_u32)py * pitch;
        for (col = 0ul; col < (v9x_u32)cursor->width; ++col) {
            px = left + (v9x_s32)col;
            if (px < 0 || (v9x_u32)px >= width) {
                continue;
            }
            /* The XOR value: white or black for a monochrome shape, the
             * image's pixel for a colour one. AND 0 puts it there; AND 1
             * XORs the screen with it, which a value of 0 leaves alone. */
            and_bit = V9X_FLIP_CURSOR_BIT(cursor->and_mask, row, col);
            if (mono) {
                value = V9X_FLIP_CURSOR_BIT(cursor->xor_mask, row, col) != 0u
                            ? white : 0ul;
            } else {
                image = cursor->color +
                        row * V9X_FLIP_CURSOR_COLOR_ROW_BYTES +
                        col * bytes_per_pixel;
                value = (v9x_u32)image[0];
                if (bytes_per_pixel != 1ul) {
                    value |= (v9x_u32)image[1] << 8;
                }
                if (bytes_per_pixel == 4ul) {
                    value |= ((v9x_u32)image[2] << 16) |
                             ((v9x_u32)image[3] << 24);
                }
            }
            if (and_bit != 0ul && value == 0ul) {
                continue;
            }
            if (bytes_per_pixel == 1ul) {
                v9x_u8 *pixel = line + (v9x_u32)px;

                *pixel = and_bit != 0ul ? (v9x_u8)(*pixel ^ value)
                                        : (v9x_u8)value;
            } else if (bytes_per_pixel == 2ul) {
                v9x_u16 *pixel = (v9x_u16 *)(line + (v9x_u32)px * 2ul);

                *pixel = and_bit != 0ul ? (v9x_u16)(*pixel ^ value)
                                        : (v9x_u16)value;
            } else {
                v9x_u32 *pixel = (v9x_u32 *)(line + (v9x_u32)px * 4ul);

                *pixel = and_bit != 0ul ? *pixel ^ value : value;
            }
            ++written;
        }
    }
    return written;
}

/* The shape's top-left is the position less the hot spot, as the DIB
 * Engine and the DDK's XGA sample place it. */
static void v9x_flip_cursor_origin(const struct v9x_flip_cursor *cursor,
                                   v9x_s32 *left, v9x_s32 *top)
{
    *left = (v9x_s32)cursor->x - (v9x_s32)cursor->hot_x;
    *top = (v9x_s32)cursor->y - (v9x_s32)cursor->hot_y;
}

v9x_u32 v9x_flip_cursor_draw(const struct v9x_flip_cursor *cursor,
                             v9x_u8 *page, v9x_u32 pitch,
                             v9x_u32 bytes_per_pixel, v9x_u32 width,
                             v9x_u32 height)
{
    v9x_s32 left;
    v9x_s32 top;

    if (!v9x_flip_cursor_drawable(cursor, page, bytes_per_pixel)) {
        return 0ul;
    }
    v9x_flip_cursor_origin(cursor, &left, &top);
    return v9x_flip_cursor_draw_at(cursor, left, top, page, pitch,
                                   bytes_per_pixel, width, height);
}

/* Copy the cell's rows between the page and under, either way. */
static void v9x_flip_cursor_cell(struct v9x_flip_cursor_under *under,
                                 v9x_u8 *page, int to_page)
{
    v9x_u32 row;
    v9x_u32 byte;
    v9x_u32 row_bytes = under->columns * under->bytes_per_pixel;
    v9x_u8 *line;
    v9x_u8 *kept;

    for (row = 0ul; row < under->rows; ++row) {
        line = page + ((v9x_u32)under->top + row) * under->pitch +
               (v9x_u32)under->left * under->bytes_per_pixel;
        kept = under->pixels + row * row_bytes;
        for (byte = 0ul; byte < row_bytes; ++byte) {
            if (to_page) {
                line[byte] = kept[byte];
            } else {
                kept[byte] = line[byte];
            }
        }
    }
}

v9x_u32 v9x_flip_cursor_draw_saving(const struct v9x_flip_cursor *cursor,
                                    struct v9x_flip_cursor_under *under,
                                    v9x_u8 *page, v9x_u32 pitch,
                                    v9x_u32 bytes_per_pixel, v9x_u32 width,
                                    v9x_u32 height)
{
    v9x_s32 left;
    v9x_s32 top;
    v9x_s32 right;
    v9x_s32 bottom;
    v9x_u32 written;

    under->saved = 0ul;
    if (!v9x_flip_cursor_drawable(cursor, page, bytes_per_pixel)) {
        return 0ul;
    }
    /* Read once: the mouse interrupt may move it during the draw, and the
     * cell kept must be the cell drawn. */
    v9x_flip_cursor_origin(cursor, &left, &top);

    /* The whole cell, clipped to the page. */
    right = left + (v9x_s32)V9X_FLIP_CURSOR_SIDE;
    bottom = top + (v9x_s32)V9X_FLIP_CURSOR_SIDE;
    under->left = left < 0 ? 0 : left;
    under->top = top < 0 ? 0 : top;
    if (right > (v9x_s32)width) {
        right = (v9x_s32)width;
    }
    if (bottom > (v9x_s32)height) {
        bottom = (v9x_s32)height;
    }
    if (right <= under->left || bottom <= under->top) {
        return 0ul;
    }
    under->columns = (v9x_u32)(right - under->left);
    under->rows = (v9x_u32)(bottom - under->top);
    under->pitch = pitch;
    under->bytes_per_pixel = bytes_per_pixel;
    under->width = width;
    under->height = height;
    v9x_flip_cursor_cell(under, page, 0);

    written = v9x_flip_cursor_draw_at(cursor, left, top, page, pitch,
                                      bytes_per_pixel, width, height);
    under->saved = written != 0ul ? 1ul : 0ul;
    return written;
}

v9x_u32 v9x_flip_cursor_restore(struct v9x_flip_cursor_under *under,
                                v9x_u8 *page, v9x_u32 pitch,
                                v9x_u32 bytes_per_pixel, v9x_u32 width,
                                v9x_u32 height)
{
    if (under->saved == 0ul) {
        return 0ul;
    }
    under->saved = 0ul;
    if (page == 0 || under->pitch != pitch ||
        under->bytes_per_pixel != bytes_per_pixel ||
        under->width != width || under->height != height) {
        return 0ul;
    }
    v9x_flip_cursor_cell(under, page, 1);
    return under->columns * under->rows;
}

/* Put back what one of the kept pages covers; its page is in it. */
static v9x_u32 v9x_flip_cursor_restore_at(struct v9x_flip_cursor_under *under,
                                          v9x_u8 *frame_buffer,
                                          v9x_u32 pitch,
                                          v9x_u32 bytes_per_pixel,
                                          v9x_u32 width, v9x_u32 height)
{
    if (under->saved == 0ul) {
        return 0ul;
    }
    return v9x_flip_cursor_restore(under, frame_buffer + under->offset, pitch,
                                   bytes_per_pixel, width, height);
}

void v9x_flip_cursor_retire(struct v9x_flip_cursor_under *kept,
                            v9x_u32 *newest, v9x_u8 *frame_buffer,
                            v9x_u32 offset, v9x_u32 pitch,
                            v9x_u32 bytes_per_pixel, v9x_u32 width,
                            v9x_u32 height)
{
    struct v9x_flip_cursor_under *leaving = &kept[*newest];

    *newest ^= 1ul;
    (void)v9x_flip_cursor_restore_at(&kept[*newest], frame_buffer, pitch,
                                     bytes_per_pixel, width, height);
    /* The same page again: it is drawn into next, not left. */
    if (leaving->offset == offset) {
        (void)v9x_flip_cursor_restore_at(leaving, frame_buffer, pitch,
                                         bytes_per_pixel, width, height);
    }
}

v9x_u32 v9x_flip_cursor_settle(struct v9x_flip_cursor_under *kept,
                               v9x_u32 newest, v9x_u8 *frame_buffer,
                               v9x_u32 pitch, v9x_u32 bytes_per_pixel,
                               v9x_u32 width, v9x_u32 height)
{
    return v9x_flip_cursor_restore_at(&kept[newest ^ 1ul], frame_buffer,
                                      pitch, bytes_per_pixel, width, height);
}

#endif
