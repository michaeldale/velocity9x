/*
 * The hardware pointer of DCN 2.1, the Cezanne's display engine, pipe 0. By
 * Linux v6.12's hubp2_cursor_set_attributes, hubp2_cursor_set_position and
 * dpp2_set_cursor_attributes; offsets as dcn21_scanout.h's.
 *
 * MEASURED by hand on M-VEYK4N (2027-01-01, DCNCUR to DCNCUR4): at 32 bpp
 * and, with the values v9x_dcn21_cursor_row makes, in 256 colours at
 * 640x480 and 320x240, the controller's picture sum with the pointer equals
 * the one with the same shape drawn by GDI, in the middle and cut off at
 * the edges, with a pixel as DCE has it (dce_cursor.h) and lines of 64. It is set in both units:
 * HUBP fetches it, the converter lays it over the plane, in front of the
 * table that makes colours of a 256-colour plane (dcn21_palette.h).
 */
#ifndef VELOCITY9X_DCN21_CURSOR_H
#define VELOCITY9X_DCN21_CURSOR_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/flip_cursor.h"

#define V9X_DCN21_CUR0_SETTINGS         0x0ec78ul
#define V9X_DCN21_CUR0_CONTROL          0x0ece0ul
#define V9X_DCN21_CUR0_ADDRESS          0x0ece4ul
#define V9X_DCN21_CUR0_HIGH             0x0ece8ul
#define V9X_DCN21_CUR0_SIZE             0x0ececul
#define V9X_DCN21_CUR0_POSITION         0x0ecf0ul
#define V9X_DCN21_CUR0_HOT_SPOT         0x0ecf4ul
#define V9X_DCN21_CUR0_DST_OFFSET       0x0ecfcul
#define V9X_DCN21_CNVC0_CUR_CONTROL     0x10680ul
#define V9X_DCN21_CNVC0_CUR_SCALE       0x1068cul

/* On, in the mode of 24 bits and one, lines of 64 pixels; chunks of eight
 * lines and their adjustment, as Linux sets them for this size. */
#define V9X_DCN21_CUR_ON                0x03000101ul
#define V9X_DCN21_CUR_OFF               0x03000100ul
#define V9X_DCN21_CUR_SETTINGS_MASK     0x000003fful
#define V9X_DCN21_CUR_SETTINGS_VALUE    0x00000300ul
#define V9X_DCN21_CUR_SIZE_64           0x00400040ul
/* The converter's half. CUR0_PIX_INV_MODE, bit 2, stays as the BIOS has it:
 * Linux leaves it alone. */
#define V9X_DCN21_CNVC_CUR_ENABLE       0x00000001ul
#define V9X_DCN21_CNVC_CUR_MODE_MASK    0x0000007bul
#define V9X_DCN21_CNVC_CUR_ON           0x00000011ul
/* 1.0, which the BIOS leaves too. */
#define V9X_DCN21_CUR_SCALE_ONE         0x00003c00ul

/* Controllers 2 to 4 are 200h on, one after another. */
#define V9X_DCN21_OTG_STEP              0x00000200ul
#define V9X_DCN21_OTG_COUNT             4u

/*
 * For a 256-colour screen: whether the pointer can show this shape, a
 * monochrome one or one of palette entries, as GDI passes them there, with
 * no pixel that inverts the screen. MEASURED: the entry is inverted there,
 * one too far: over entry 0 it runs off the table and shows black, over 7
 * it shows F9h, red. The DIB Engine draws those as before.
 */
v9x_u16 V9X_LEAF_FAR v9x_dcn21_cursor_can_show(
    const struct v9x_flip_cursor *shape);

/*
 * v9x_dce_cursor_row for a 256-colour screen, whose table the pointer's
 * pixels go through, a byte a channel. MEASURED: the value V looks up entry
 * V * 256 / 255, rounded, and FFh is past the end. So entries from 80h on are
 * asked for with one less (80h itself cannot be, and is asked for as 7Fh).
 */
void V9X_LEAF_FAR v9x_dcn21_cursor_row(const struct v9x_flip_cursor *shape,
                                       v9x_u16 row, v9x_u32 *pixels);

#endif
