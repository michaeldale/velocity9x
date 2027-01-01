/*
 * The hardware pointer of the Radeons' display engines DCE 4 to 11, first
 * controller (docs\decisions\2027-01-01-dce-hardware-cursor.md). The registers are the same
 * in all of them: evergreen_reg.h, and dce_11_0_d.h, which counts dwords.
 *
 * MEASURED on W9QI0DAD's HD 5450, on its video output (2026-12-31, HWCUR): in
 * the mode of 24 bits and one, bit 31 of a pixel is the AND mask's bit and
 * the colour the XOR image's, as Windows has them - 0 shows the colour, 1
 * inverts the screen by it, and black then leaves it alone. On a 256-colour
 * screen too, where the pointer's colours do not go through the palette and
 * what it inverts is the colour shown. The t630's picture sums change with it.
 */
#ifndef VELOCITY9X_DCE_CURSOR_H
#define VELOCITY9X_DCE_CURSOR_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/flip_cursor.h"

#define V9X_DCE_CUR_CONTROL             0x6998u
#define V9X_DCE_CUR_SURFACE_ADDRESS     0x699cu
#define V9X_DCE_CUR_SIZE                0x69a0u
#define V9X_DCE_CUR_SURFACE_HIGH        0x69a4u
#define V9X_DCE_CUR_POSITION            0x69a8u
#define V9X_DCE_CUR_HOT_SPOT            0x69acu
#define V9X_DCE_CUR_UPDATE              0x69b8u

/* CUR_CONTROL: on, in the mode of 24 bits and one, not magnified. Its other
 * bits stay as the BIOS set them (04000010h on the t630). */
#define V9X_DCE_CUR_ENABLE              0x00000001ul
#define V9X_DCE_CUR_MODE_BITS           0x00010301ul
#define V9X_DCE_CUR_ON                  0x00000101ul
#define V9X_DCE_CUR_UPDATE_LOCK         0x00010000ul

/* Whose the screen is, for dce_cursor16.c, from shadow16.c's
 * v9x_pointer_screen: no device is enabled; a DOS box or DirectDraw has it
 * (the DIB Engine's BUSY); this driver's. */
#define V9X_POINTER_SCREEN_NONE         0u
#define V9X_POINTER_SCREEN_BUSY         1u
#define V9X_POINTER_SCREEN_OURS         2u

/* The page on screen, whose upper bits are the frame buffer's own address:
 * BAR0 is 256 MiB and so aligned (as the HAL has it, eng_vi.c). */
#define V9X_DCE_GRPH_PRIMARY            0x6810u
#define V9X_DCE_GRPH_PRIMARY_HIGH       0x681cu
#define V9X_DCE_FRAME_BUFFER_MASK       0xf0000000ul

/* The image: 64 rows of 4-byte pixels, on a page of its own behind the
 * screen; DirectDraw's heap starts after it. Its lines are 64 pixels long up
 * to DCE 6 and 128 from DCE 8 on, whatever CUR_SIZE says. MEASURED on the
 * t630 (DCE 11, 2026-12-31, PTRSCAN): with lines of 64, row 10 was shown as
 * row 5. DCE 8 is by Linux, whose pointers are 128 wide from there on
 * (CIK_CURSOR_WIDTH), and is set up as Linux does it. */
#define V9X_DCE_CURSOR_SIDE             64u
#define V9X_DCE_CURSOR_ROW_BYTES        256u
#define V9X_DCE_CURSOR_BYTES            0x8000ul
#define V9X_DCE_CURSOR_SIZE_VALUE       0x003f003ful
#define V9X_DCE_CURSOR_SIZE_WIDE        0x007f003ful

/* Where the image is for a screen of VISIBLE bytes. */
v9x_u32 V9X_LEAF_FAR v9x_dce_cursor_offset(v9x_u32 visible);

/*
 * Whether the pointer can show this shape, as v9x_flip_cursor_take left it:
 * any monochrome one, and a colour one of 16 (5:6:5) or 32 bits. An image of
 * 256 colours holds palette entries, which this pointer does not look up.
 */
v9x_u16 V9X_LEAF_FAR v9x_dce_cursor_can_show(
    const struct v9x_flip_cursor *shape);

/* One row of the image: V9X_DCE_CURSOR_SIDE pixels. Past the shape, clear. */
void V9X_LEAF_FAR v9x_dce_cursor_row(const struct v9x_flip_cursor *shape,
                                     v9x_u16 row, v9x_u32 *pixels);

/*
 * CUR_POSITION and CUR_HOT_SPOT for an image whose top left corner is at
 * (LEFT, TOP). The position has no sign: off the left or top edge it is 0
 * and the hot spot says how much of the image is cut off
 * (dce_v11_0_cursor_move_locked). Both 0 pixels at the far edges are the
 * chip's to clip.
 */
void V9X_LEAF_FAR v9x_dce_cursor_place(v9x_s16 left, v9x_s16 top,
                                       v9x_u32 *position, v9x_u32 *hot_spot);

#endif
