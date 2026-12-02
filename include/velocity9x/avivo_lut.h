#ifndef VELOCITY9X_AVIVO_LUT_H
#define VELOCITY9X_AVIVO_LUT_H

/*
 * The AVIVO display controller's colour table (R500 class: the RV515
 * X1300 and the RS690 X1200), as Linux radeon's avivo_crtc_load_lut loads
 * it (radeon_display.c, 4.19). Offsets in the register BAR, from
 * r500_reg.h (build\external\rs690\linux-radeon).
 */
#define V9X_AVIVO_D1GRPH_LUT_SEL            0x6108u
#define V9X_AVIVO_DC_LUT_RW_SELECT          0x6480u
#define V9X_AVIVO_DC_LUT_RW_MODE            0x6484u
#define V9X_AVIVO_DC_LUT_RW_INDEX           0x6488u
#define V9X_AVIVO_DC_LUT_30_COLOR           0x6494u
#define V9X_AVIVO_DC_LUT_WRITE_EN_MASK      0x649cu
#define V9X_AVIVO_DC_LUTA_CONTROL           0x64c0u
#define V9X_AVIVO_DC_LUTA_BLACK_OFFSET_BLUE 0x64c4u
#define V9X_AVIVO_DC_LUTA_BLACK_OFFSET_GREEN 0x64c8u
#define V9X_AVIVO_DC_LUTA_BLACK_OFFSET_RED  0x64ccu
#define V9X_AVIVO_DC_LUTA_WHITE_OFFSET_BLUE 0x64d0u
#define V9X_AVIVO_DC_LUTA_WHITE_OFFSET_GREEN 0x64d4u
#define V9X_AVIVO_DC_LUTA_WHITE_OFFSET_RED  0x64d8u

/* What Linux writes: the white offsets at FFFFh, all three channels
 * enabled for write, and LUT_SEL's bit 0 the CRTC (0 for D1, which the
 * VBE desktop scans through on both chips). */
#define V9X_AVIVO_LUT_WHITE                 0x0000fffful
#define V9X_AVIVO_LUT_WRITE_ALL             0x0000003ful
#define V9X_AVIVO_LUT_SEL_CRTC              0x00000001ul

/* A channel of the 8-bit ramp as 10 bits, its top two bits repeated
 * below so that FFh reaches 3FFh. */
#define V9X_AVIVO_LUT_10(c) \
    ((((unsigned long)(c) & 0xfful) << 2) | (((unsigned long)(c) & 0xfful) >> 6))

/* One entry of DC_LUT_30_COLOR: red 29:20, green 19:10, blue 9:0. */
#define v9x_avivo_lut_entry(r, g, b) \
    ((V9X_AVIVO_LUT_10(r) << 20) | (V9X_AVIVO_LUT_10(g) << 10) | \
     V9X_AVIVO_LUT_10(b))

#endif
