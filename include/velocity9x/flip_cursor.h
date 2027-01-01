/*
 * The Windows cursor over a full-screen program that flips its own pages
 * (docs\plans\pointer-over-flipped-games.md).
 *
 * Without a hardware cursor the DIB Engine draws GDI's cursor into GDI's
 * buffer, and a program that flips other pages never shows it: Age of
 * Mythology on the GeForce 9500 GT, none of six grabbed frames
 * (docs\issues\2026-12-01-g96-aom-pointer-missing.md). The 16-bit driver
 * keeps the cursor's shape and position here, in the DirectDraw shared
 * block, and the HAL draws it into each page as that page is flipped on
 * screen.
 *
 * Pure: types, the shape's capture and the drawing, no I/O, so the host
 * tests hold them (tests\host\test_flip_cursor.c). Both halves compile it.
 */
#ifndef VELOCITY9X_FLIP_CURSOR_H
#define VELOCITY9X_FLIP_CURSOR_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/leaf16.h"

/* Windows 9x cursors are 32x32; an AND mask row is 4 bytes, and a colour
 * XOR row at most 32 pixels of 4 bytes. */
#define V9X_FLIP_CURSOR_SIDE       32u
#define V9X_FLIP_CURSOR_ROW_BYTES  4u
#define V9X_FLIP_CURSOR_MASK_BYTES \
    (V9X_FLIP_CURSOR_SIDE * V9X_FLIP_CURSOR_ROW_BYTES)
#define V9X_FLIP_CURSOR_COLOR_ROW_BYTES (V9X_FLIP_CURSOR_SIDE * 4u)
#define V9X_FLIP_CURSOR_COLOR_BYTES \
    (V9X_FLIP_CURSOR_SIDE * V9X_FLIP_CURSOR_COLOR_ROW_BYTES)

/*
 * The cursor as the 16-bit driver last saw it. serial is odd while the
 * driver is writing the rest, and is bumped on both sides of every write;
 * the HAL draws only from an even one (the mouse interrupt can arrive in
 * the middle of the HAL's read, never the other way round, so a move can
 * still land during a draw). shown is nonzero when GDI has a shape
 * this can draw, at most 32x32. x and y are the hot spot's screen
 * position. bits_pixel is 1 for a monochrome shape, whose XOR mask is
 * xor_mask, or 8, 16 or 32 for a colour one, whose XOR image is color, in the
 * screen's own pixel format; the masks are 4 bytes a row and the colour
 * rows 128, whatever GDI's were. 4,392 bytes, 16-bit fields only after
 * the serial.
 */
struct v9x_flip_cursor {
    v9x_u32 serial;
    v9x_u16 shown;
    v9x_s16 x;
    v9x_s16 y;
    v9x_u16 hot_x;
    v9x_u16 hot_y;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 bits_pixel;
    /* For V9XCURSQ /peek: the shapes GDI set, how many of them were none
     * and how many this could not take, and the last header GDI passed
     * (CURSORSHAPE's 12 bytes as six words), taken or not. */
    v9x_u16 shapes;
    v9x_u16 nulls;
    v9x_u16 refused;
    v9x_u16 header[6];
    /* To a whole number of longs: the 32-bit compiler pads the struct to
     * 4 bytes and the 16-bit one to 2, and the shared block's dwSize is
     * checked on both sides, so an odd word count leaves no HAL at all
     * (M-KCC008 boot 34, 2026-12-01). */
    v9x_u16 reserved;
    v9x_u8 and_mask[V9X_FLIP_CURSOR_MASK_BYTES];
    v9x_u8 xor_mask[V9X_FLIP_CURSOR_MASK_BYTES];
    v9x_u8 color[V9X_FLIP_CURSOR_COLOR_BYTES];
};

/* Both compilers must lay it out alike: it sits in the shared block. */
typedef char v9x_flip_cursor_assert_size[
    sizeof(struct v9x_flip_cursor) == 4392 ? 1 : -1];

/*
 * The pixels a drawn cursor covered, to put back when its page leaves the
 * screen. A program need not redraw a whole page each frame: FS98's
 * cockpit is not redrawn under the pointer, and kept every arrow drawn into
 * it until there was a trail (M-P2BQPT's HD 7570, 2026-12-08). The whole
 * 32x32 cell at the drawn position, clipped to the page, so a shape GDI
 * changes during the draw is still covered. The page's geometry is kept to
 * refuse a restore after a mode change. offset is the HAL's, for finding
 * the page again; nothing here reads it. In the shared block, 4,136 bytes:
 * the 16-bit driver takes the cursor out of the page itself before the DIB
 * Engine moves its own there (shadow16.c), and clears saved.
 */
struct v9x_flip_cursor_under {
    v9x_u32 saved;
    v9x_u32 offset;
    v9x_u32 pitch;
    v9x_u32 bytes_per_pixel;
    v9x_u32 width;
    v9x_u32 height;
    v9x_s32 left;
    v9x_s32 top;
    v9x_u32 columns;
    v9x_u32 rows;
    v9x_u8 pixels[V9X_FLIP_CURSOR_SIDE * V9X_FLIP_CURSOR_SIDE * 4u];
};

/* The pages that can hold a drawn cursor at once: the one a flip shows and
 * the one it takes off the screen (v9x_flip_cursor_retire). */
#define V9X_FLIP_CURSOR_PAGES 2u

/*
 * GDI's CURSORSHAPE (Win16 windows.h, tagCURSORSHAPE; the CURSORICONINFO
 * USER hands a C1_COLORCURSOR driver): hot spot, size in pixels, bytes an
 * XOR row, planes and bits a pixel, then the monochrome AND mask, its rows
 * padded to a 16-bit word, then the XOR image, width_bytes a row: 1 bit a
 * pixel for a monochrome shape (whose AND rows are then width_bytes too),
 * or the screen's own format for a colour one. masks is where the AND
 * mask starts. Into cursor, shown set: V9X_STATUS_OK. Anything else - 8
 * or 24 bits a pixel, more than 32x32, an XOR row too short for the width
 * - V9X_STATUS_UNSUPPORTED, with shown cleared and nothing else touched.
 * The masks are read only after the size checks. Far in the 16-bit
 * driver, which calls it from the screen shadow's segment (leaf16.h).
 */
v9x_status V9X_LEAF_FAR v9x_flip_cursor_take(struct v9x_flip_cursor *cursor,
                                             v9x_s16 hot_x, v9x_s16 hot_y,
                                             v9x_s16 width, v9x_s16 height,
                                             v9x_s16 width_bytes,
                                             v9x_u8 planes,
                                             v9x_u8 bits_pixel,
                                             const v9x_u8 *masks);

/*
 * Draw cursor into a page of width x height pixels, bytes_per_pixel 1, 2 or 4
 * (at 1 black is palette entry 0 and white FFh, as the DIB Engine has them),
 * rows pitch bytes apart, with the hot spot at (x, y). Monochrome: where
 * AND is 0 the pixel becomes black (XOR 0) or white (XOR 1); where AND is 1
 * it is kept (XOR 0) or inverted (XOR 1). Colour: where AND is 0 the pixel
 * becomes the image's; where AND is 1 it is XORed with it (kept where the
 * image is 0). A colour shape is drawn only on a page of its own pixel
 * size. Clipped to the page. Returns the pixels written; 0 for a cursor
 * not shown, another pixel size, or nothing on the page. The HAL's alone:
 * not built into the 16-bit driver.
 */
#if !(defined(__WATCOMC__) && defined(_M_I86))
v9x_u32 v9x_flip_cursor_draw(const struct v9x_flip_cursor *cursor,
                             v9x_u8 *page, v9x_u32 pitch,
                             v9x_u32 bytes_per_pixel, v9x_u32 width,
                             v9x_u32 height);

/*
 * v9x_flip_cursor_draw, with the covered cell copied into under first and
 * the position read once for both. Returns what the draw returns; under is
 * held (saved nonzero) only when that is not 0. Whatever under held before
 * is dropped, not put back: restore it first.
 */
v9x_u32 v9x_flip_cursor_draw_saving(const struct v9x_flip_cursor *cursor,
                                    struct v9x_flip_cursor_under *under,
                                    v9x_u8 *page, v9x_u32 pitch,
                                    v9x_u32 bytes_per_pixel, v9x_u32 width,
                                    v9x_u32 height);

/*
 * Put back what under holds into page, which must be the page it was taken
 * from, with the same geometry; another geometry is a mode change since,
 * and nothing is written. Either way under no longer holds anything.
 * Returns the pixels written.
 */
v9x_u32 v9x_flip_cursor_restore(struct v9x_flip_cursor_under *under,
                                v9x_u8 *page, v9x_u32 pitch,
                                v9x_u32 bytes_per_pixel, v9x_u32 width,
                                v9x_u32 height);

/*
 * Two pages can hold a drawn cursor at once: the one a flip shows, and the
 * one it takes off the screen, which the monitor is still being sent until
 * the flip is done. So kept is V9X_FLIP_CURSOR_PAGES of the above, *newest
 * the one last drawn, the other the page leaving.
 *
 * v9x_flip_cursor_retire, at a flip to the page at offset: what *newest
 * holds becomes the leaving page's, its cursor left where it is, and *newest
 * is free for the page at offset. Anything still kept there, or kept for
 * that same page, is put back first. v9x_flip_cursor_settle, once the flip
 * is done and before anything draws into the page that left: its cursor is
 * taken out. frame_buffer is the address offsets count from.
 */
void v9x_flip_cursor_retire(struct v9x_flip_cursor_under *kept,
                            v9x_u32 *newest, v9x_u8 *frame_buffer,
                            v9x_u32 offset, v9x_u32 pitch,
                            v9x_u32 bytes_per_pixel, v9x_u32 width,
                            v9x_u32 height);
v9x_u32 v9x_flip_cursor_settle(struct v9x_flip_cursor_under *kept,
                               v9x_u32 newest, v9x_u8 *frame_buffer,
                               v9x_u32 pitch, v9x_u32 bytes_per_pixel,
                               v9x_u32 width, v9x_u32 height);
#endif

#endif
