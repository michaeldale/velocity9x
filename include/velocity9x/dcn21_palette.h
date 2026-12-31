/*
 * 256 colours on DCN 2.1, the Cezanne's display engine, which has no
 * indexed plane format (navi10_enum.h SURFACE_PIXEL_FORMAT lists none and
 * Linux refuses SURFACE_PIXEL_FORMAT_GRPH_PALETA_256_COLORS there).
 *
 * Read from Linux v6.12 (dcn20_dpp_cm.c, dcn10_cm_common.c,
 * dcn10_dpp_dscl.c, dpp.h, dcn_2_1_0_offset.h and _sh_mask.h), and MEASURED
 * by hand on M-VEYK4N (2026-12-31, DCNPAL): 256 squares as bytes give the
 * controller's picture sum of the same squares in true colour through the
 * same table (docs\issues\2026-12-31-no-256-colours-on-newer-radeons.md).
 * The parts:
 *
 * - MONO_8 (78h) is an 8-bit grey plane: a pixel's byte arrives in red,
 *   green and blue alike. Linux never uses it. The plane and the converter
 *   both need it, and the converter must fill with zeroes.
 * - The degamma RAM has a table a channel, looked up by power-of-two
 *   regions of up to 128 even segments. A region from each of 2^-9 to 2^-1
 *   gives 1, 1, 2, 4 ... 128 entries: 256, one for each value, when the
 *   value V reaches it as (V + 1/2) / 256. The input matrix's offset adds
 *   the half. The table starts one region lower, as its start counts as
 *   outside. An entry's delta is written 0, so nothing is interpolated.
 * - The video BIOS runs the panel at one size and stretches every mode to it
 *   in pipe 0's scaler, which comes before the table (docs\decisions\
 *   2026-12-20-cezanne-dcn21-overlay-sequence.md): two mixed values would
 *   be a third colour. Its two taps are therefore given the weights 1 and 0
 *   at every phase, so that it repeats pixels.
 */
#ifndef VELOCITY9X_DCN21_PALETTE_H
#define VELOCITY9X_DCN21_PALETTE_H

#include "velocity9x/types.h"
#include "velocity9x/dcn21_scanout.h"

/* Plane format, in both places (offsets as dcn21_scanout.h's). */
#define V9X_DCN21_HUBP0_SURFACE_CONFIG      0x0ea94ul
#define V9X_DCN21_CNVC0_PIXEL_FORMAT        0x1063cul
#define V9X_DCN21_CNVC0_FORMAT_CONTROL      0x10640ul
#define V9X_DCN21_FORMAT_EXPAND_ZERO        0x00000001ul
#define V9X_DCN21_FORMAT_MASK               0x0000007ful
#define V9X_DCN21_FORMAT_RGB565             0x00000003ul
#define V9X_DCN21_FORMAT_MONO_8             0x00000078ul

/* The plane's line, in pixels, and the part of it the scaler stretches over
 * the panel, height high; its ratio it works out by itself, as the BIOS
 * leaves it (DSCL_AUTOCAL 1, ratios 0, M-VEYK4N). A part smaller than the
 * mode is by reading only. */
#define V9X_DCN21_HUBPREQ0_PITCH            0x0eb1cul
#define V9X_DCN21_HUBP0_VIEWPORT            0x0eaa8ul
#define V9X_DCN21_DSCL0_AUTOCAL             0x106f4ul
#define V9X_DCN21_AUTOCAL_SCALE             0x00000001ul

/* OTG0's update lock and its answer. */
#define V9X_DCN21_OTG0_UPDATE_LOCK          0x1412cul
#define V9X_DCN21_UPDATE_LOCK               0x00000001ul
#define V9X_DCN21_UPDATE_LOCKED             0x00000100ul

/* Pipe 0's scaler: the weights' RAM and the built-in two-tap weights. */
#define V9X_DCN21_DSCL0_COEF_SELECT         0x106a8ul
#define V9X_DCN21_DSCL0_COEF_DATA           0x106acul
#define V9X_DCN21_DSCL0_SCL_MODE            0x106b0ul
#define V9X_DCN21_DSCL0_TAP_CONTROL         0x106b4ul
#define V9X_DCN21_DSCL0_2TAP_CONTROL        0x106bcul
#define V9X_DCN21_SCL_COEF_RAM_SELECT       0x00000100ul
#define V9X_DCN21_SCL_COEF_RAM_CURRENT      0x00001000ul
#define V9X_DCN21_COEF_VERTICAL             0x00000000ul
#define V9X_DCN21_COEF_HORIZONTAL           0x00010000ul
/* 33 of the 64 phases are written; the rest are their mirror. */
#define V9X_DCN21_COEF_PHASES               33u
/* The even tap 1.0 (1000h, S1.12), the odd one 0, both enabled. */
#define V9X_DCN21_COEF_REPEAT               0x80009000ul

/* Pipe 0's colour path: input matrix A, then the degamma RAM A. */
#define V9X_DCN21_CM0_CONTROL               0x10768ul
#define V9X_DCN21_CM0_ICSC_CONTROL          0x1076cul
#define V9X_DCN21_CM0_DGAM_CONTROL          0x107dcul
#define V9X_DCN21_CM0_DGAM_INDEX            0x107e0ul
#define V9X_DCN21_CM0_DGAM_DATA             0x107e4ul
#define V9X_DCN21_CM0_DGAM_WRITE_EN         0x107e8ul
/* The later stages, which must be off, and the multiplier, 1.0. */
#define V9X_DCN21_CM0_GAMUT_REMAP           0x107a0ul
#define V9X_DCN21_CM0_BLNDGAM_CONTROL       0x1088cul
#define V9X_DCN21_CM0_HDR_MULTIPLIER        0x10984ul
#define V9X_DCN21_CM0_SHAPER_CONTROL        0x1099cul
#define V9X_DCN21_CM0_3DLUT_MODE            0x10a80ul
#define V9X_DCN21_HDR_ONE                   0x0001f000ul
#define V9X_DCN21_CM_BYPASS                 0x00000001ul
#define V9X_DCN21_ICSC_MODE_A               0x00000001ul
#define V9X_DCN21_DGAM_MODE_RAM_A           0x00000003ul
#define V9X_DCN21_DGAM_MODE_RAM_B           0x00000004ul
#define V9X_DCN21_DGAM_WRITE_RGB_RAM_A      0x00000007ul
#define V9X_DCN21_DGAM_WRITE_RAM_B          0x00000010ul

#define V9X_DCN21_PALETTE_SETUP_COUNT       26u
/* From this entry on they are RAM A's; RAM B's are as many bytes on. */
#define V9X_DCN21_PALETTE_SETUP_RAM         6u
#define V9X_DCN21_DGAM_RAM_B                0x00050ul

struct v9x_dcn21_write {
    v9x_u32 offset;
    v9x_u32 value;
};

/* The matrix and the table's regions: once before the palette is used. */
extern const struct v9x_dcn21_write
    v9x_dcn21_palette_setup[V9X_DCN21_PALETTE_SETUP_COUNT];

/* A palette byte as the table holds it: LEVEL / 255 as a float with a sign,
 * six exponent bits (bias 31) and twelve of mantissa, rounded to nearest. */
v9x_u32 v9x_dcn21_palette_level(v9x_u8 level);

#endif
