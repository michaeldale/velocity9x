/*
 * 16 bpp modes on a card whose BIOS has none: the pure half.
 *
 * GeForce RTX 3080's VBE list holds 8 and 32 bpp modes and no 16 bpp one
 * (docs\probe\rtx3080-gt630-vbe-2026-12-27), and many Windows 98 games ask
 * for 640x480x16 and nothing else. The driver then offers a 16 bpp mode
 * for each 32 bpp one the BIOS has ("a converted mode"). The card is set to
 * the 32 bpp mode; GDI and DirectDraw are given a 5:6:5 frame buffer in
 * locked system memory; and what changes on the page being shown is
 * converted to the screen (docs\plans\nvidia-ga102-rtx3080.md, Phase 2).
 *
 * Which rows to add, how much memory to ask for, which page GDI's drawing
 * belongs to and the pixel conversion are here, host-tested. The state is in
 * src\display16\shadow16.c and the HAL's in src\display32\ddhal_core.c.
 */
#ifndef VELOCITY9X_CONVERT16_H
#define VELOCITY9X_CONVERT16_H

#include "velocity9x/leaf16.h"
#include "velocity9x/vbe_modes.h"

/*
 * A row's publication flag beside V9X_MODE_PUB_PUBLISHED: a converted mode.
 * Its vbe_mode is the 32 bpp mode the card is set to, and its pitch is the
 * system memory frame buffer's.
 */
#define V9X_MODE_PUB_CONVERT ((v9x_u8)0x04u)

/*
 * Add a 16 bpp row for every published 8:8:8 32 bpp row, when the scan is
 * trusted and publishes no 16 bpp row at all. A hidden 16 bpp row of the same
 * size keeps its slot and is published again; the others are appended while
 * there is room. Returns the new row count; the caller counts the published
 * rows again.
 *
 * ignore_native, for testing on a card that has 16 bpp modes, hides them
 * first, whether or not the scan is trusted. Nothing is hidden or added when there is no 32 bpp row to stand in.
 */
v9x_u16 V9X_LEAF_FAR v9x_convert_add_rows(
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u8 *publication, v9x_u16 count, v9x_u16 capacity,
    v9x_u16 scan_trusted, v9x_u16 ignore_native);

/* The 32 bpp row the card is set to for the converted row at `index`;
 * `count` when that row is not a converted one. */
v9x_u16 V9X_LEAF_FAR v9x_convert_screen_row(
    const V9X_HW16_MODE *table, const v9x_u8 *publication, v9x_u16 count,
    v9x_u16 index);

/*
 * The most system memory to ask for on a machine with this much RAM: a
 * quarter of it, because the block is locked, and never more than `most`.
 * 0 bytes of RAM means it could not be read.
 *
 * most is V9X_CONVERT_BLOCK_BYTES, which a family's manifest may set: 16 MiB
 * unless its engine draws from the block and is shown more of it.
 */
#ifndef V9X_CONVERT_BLOCK_BYTES
#define V9X_CONVERT_BLOCK_BYTES 0x01000000ul
#endif
#define V9X_CONVERT_BLOCK_UNKNOWN_RAM 0x00400000ul
v9x_u32 V9X_LEAF_FAR v9x_convert_block_limit(v9x_u32 ram_bytes,
                                             v9x_u32 most);

/*
 * The system memory to ask for, first attempt 0: `limit`, for the visible
 * page and DirectDraw's back buffers, Z buffers and textures. Each refusal
 * halves it, the last attempt is the visible page alone, and 0 says there is
 * nothing left to try.
 */
v9x_u32 V9X_LEAF_FAR v9x_convert_block_bytes(v9x_u32 visible_bytes,
                                             v9x_u32 limit, v9x_u16 attempt);

/*
 * A copied mode: the same block and the same copies out, at the depth the
 * card shows, for a card whose display start the driver cannot move. A flip
 * it declines shows every other frame while it is being drawn
 * (docs\issues\2026-12-15-declined-flips-show-every-other-frame.md).
 * Without room for one back buffer the mode is better left in the card's
 * memory, so this says whether a block is worth having.
 */
v9x_u16 V9X_LEAF_FAR v9x_convert_room_to_flip(v9x_u32 visible_bytes,
                                              v9x_u32 block_bytes);

/*
 * Whether the mode Windows started in is a copied one as well, where a row
 * asks for that (V9X_HW16_SCREEN_SHADOW_COPY_FIRST). The CPU draws 3D about
 * ten times as fast in system memory
 * (docs\decisions\2026-12-29-copied-modes-software-3d-ten-times.md), but the
 * block is then locked for as long as Windows runs, so only on a machine sold
 * with 128 MiB or more. The bar is under that: Windows is told less RAM than is
 * fitted, by some KiB for the BIOS and by MiB for a chipset's own video.
 * ram_bytes of 0 means it could not be read.
 */
#define V9X_CONVERT_FIRST_MODE_RAM 0x07800000ul
v9x_u16 V9X_LEAF_FAR v9x_convert_in_first_mode(v9x_u32 ram_bytes);

/*
 * Whether what GDI drew into its own page, at offset 0, is on the screen.
 * hold and front are the HAL's (V9X_DD_SHARED.shadow_hold,
 * present_front_offset); redirect_page is v9x_shadow_redirect_draw's
 * answer, not 0 when GDI is drawing on under a program that has stopped
 * flipping. There is one screen, so a page not being shown is not converted.
 */
v9x_u16 V9X_LEAF_FAR v9x_convert_gdi_shows(v9x_u32 hold, v9x_u32 front,
                                           v9x_u16 redirect_page);

#if !(defined(__WATCOMC__) && defined(_M_I86))
/* One 5:6:5 pixel as 8:8:8, each channel's top bits repeated below it so
 * that full intensity stays full. V9xShadowConvert (runtime.asm) is the same
 * arithmetic for the 16-bit driver. */
v9x_u32 v9x_convert_565(v9x_u16 pixel);

/*
 * The screen rectangle that a rectangle of a surface covers, as byte offsets
 * into the page being shown and into the screen, clipped to both.
 * V9X_FALSE when nothing of it is on that page.
 */
struct v9x_convert_span {
    v9x_u32 source;     /* offset in the frame buffer       */
    v9x_u32 screen;     /* offset in the screen           */
    v9x_u32 width;      /* pixels                         */
    v9x_u32 rows;
};

/* The page being shown and the screen behind it. */
struct v9x_convert_page {
    v9x_u32 front;          /* offset of the page being shown */
    v9x_u32 pitch;          /* the frame buffer's             */
    v9x_u32 screen_pitch;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 bytes;          /* a pixel in the frame buffer    */
    v9x_u32 screen_bytes;   /* and on the screen: 4 when it is 5:6:5
                             * and converted, else the same   */
};

v9x_u16 v9x_convert_rect_span(const struct v9x_convert_page *page,
                              v9x_u32 surface_offset, long left, long top,
                              long right, long bottom,
                              struct v9x_convert_span *span);

/* Show a span: converted when the two pixel sizes differ, else copied.
 * source and screen are the two frame buffers' bases. */
void v9x_convert_copy(const v9x_u8 *source, v9x_u8 *screen,
                      const struct v9x_convert_page *page,
                      const struct v9x_convert_span *span);
#endif

#endif
