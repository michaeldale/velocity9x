#ifndef VELOCITY9X_DCE_LUT_H
#define VELOCITY9X_DCE_LUT_H

/*
 * The colour table of the Radeons' display engines DCE 4 to 11, the first
 * controller's, as Linux loads it: dce4_crtc_load_lut and
 * dce5_crtc_load_lut (radeon_display.c, 6.6) for the HD 5000 to HD 8000,
 * dce_v11_0_crtc_load_lut (dce_v11_0.c, 6.6) for Carrizo. The offsets in the
 * register BAR are the same in all of them (evergreen_reg.h; dce_11_0_d.h
 * counts dwords).
 *
 * MEASURED on W9QI0DAD's HD 5450 at 16 bpp and W9QI1ED7's t630 at 32
 * (2026-12-31, EGLUT): after the VBE's mode set both read as Linux leaves
 * them - input gamma from the table, no black offset, white at FFFFh,
 * every channel writable - with a straight ramp in the table, and
 * the stages after it bypassed. So the stages are left alone here.
 *
 * An entry is packed as the AVIVO table's (avivo_lut.h).
 */
#define V9X_DCE_GRPH_ENABLE             0x6800u
#define V9X_DCE_CRTC_CONTROL            0x6e70u
#define V9X_DCE_ENABLED                 0x00000001ul
/* The second controller's registers from the first's. */
#define V9X_DCE_SECOND_CONTROLLER       0x0c00u
#define V9X_DCE11_SECOND_CONTROLLER     0x0800u
/* GRPH_CONTROL's depth, 0 for 8 bpp, and format, 0 for indexed there;
 * GRPH_UPDATE's lock holds the plane's new state until it is let go. */
#define V9X_DCE_GRPH_CONTROL            0x6804u
#define V9X_DCE_GRPH_DEPTH              0x00000003ul
#define V9X_DCE_GRPH_FORMAT             0x00000700ul
#define V9X_DCE_GRPH_PITCH              0x6818u  /* pixels */
#define V9X_DCE_GRPH_X_END              0x6834u
#define V9X_DCE_GRPH_Y_END              0x6838u
#define V9X_DCE_GRPH_UPDATE             0x6844u
#define V9X_DCE_GRPH_UPDATE_LOCK        0x00010000ul

/* The part of the plane that fills the picture, width high; the scaler
 * works its ratio out by itself as the VBE leaves it. Its own lock.
 * MEASURED on both PCs: half of each shows a quarter of the desktop
 * over the whole screen (2026-12-31, SCLTRY). */
#define V9X_DCE_VIEWPORT_SIZE           0x6d74u
#define V9X_DCE_SCL_UPDATE              0x6d44u

#define V9X_DCE_DC_LUT_RW_MODE          0x69e0u
#define V9X_DCE_DC_LUT_RW_INDEX         0x69e4u
#define V9X_DCE_DC_LUT_30_COLOR         0x69f0u
#define V9X_DCE_DC_LUT_WRITE_EN_MASK    0x69f8u
#define V9X_DCE_DC_LUT_CONTROL          0x6a00u
#define V9X_DCE_DC_LUT_BLACK_OFFSET_BLUE 0x6a04u
#define V9X_DCE_DC_LUT_WHITE_OFFSET_BLUE 0x6a10u

#define V9X_DCE_LUT_WHITE               0x0000fffful
#define V9X_DCE_LUT_WRITE_ALL           0x00000007ul

#endif
