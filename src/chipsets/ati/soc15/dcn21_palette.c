/*
 * 256 colours on DCN 2.1 (dcn21_palette.h). Pure: no register access;
 * tests\host\test_dcn21_palette.c.
 */
#include "velocity9x/dcn21_palette.h"

/* 1.0 in the matrix's S2.13, and half a step of 1/256 in it: its offsets
 * have the format of its factors, by dpp.h's YCbCr matrices. */
#define V9X_DCN21_CSC_ONE       0x2000ul
#define V9X_DCN21_CSC_HALF_STEP 0x0010ul

/* The table's corners: 2^-10 with twelve bits of mantissa, 1.0 with ten.
 * Not 2^-9, where value 0 arrives: the chip takes the start itself as below
 * the table (M-VEYK4N, 2026-12-31: value 0 came out black). */
#define V9X_DCN21_CORNER_START  0x15000ul
#define V9X_DCN21_CORNER_END    0x07c00ul

/* Two regions: each one's first entry and the log2 of its segments. */
#define V9X_DCN21_REGION_PAIR(first0, log0, first1, log1) \
    ((v9x_u32)(first0) | ((v9x_u32)(log0) << 12) | \
     ((v9x_u32)(first1) << 16) | ((v9x_u32)(log1) << 28))

#define V9X_DCN21_FLOAT_BIAS     31u
#define V9X_DCN21_FLOAT_MANTISSA 12u

const struct v9x_dcn21_write
    v9x_dcn21_palette_setup[V9X_DCN21_PALETTE_SETUP_COUNT] = {
    /* Input matrix A: each channel itself, plus the half step. */
    { 0x10770ul, V9X_DCN21_CSC_ONE },                       /* C11, C12 */
    { 0x10774ul, V9X_DCN21_CSC_HALF_STEP << 16 },           /* C13, C14 */
    { 0x10778ul, V9X_DCN21_CSC_ONE << 16 },                 /* C21, C22 */
    { 0x1077cul, V9X_DCN21_CSC_HALF_STEP << 16 },           /* C23, C24 */
    { 0x10780ul, 0ul },                                     /* C31, C32 */
    { 0x10784ul, V9X_DCN21_CSC_ONE |
                 (V9X_DCN21_CSC_HALF_STEP << 16) },         /* C33, C34 */
    /* Start, slope and end, blue, green, red. Nothing lies below the
     * start or past the end, so the slopes and the end's level are 0. */
    { 0x107ecul, V9X_DCN21_CORNER_START },
    { 0x107f0ul, V9X_DCN21_CORNER_START },
    { 0x107f4ul, V9X_DCN21_CORNER_START },
    { 0x107f8ul, 0ul },
    { 0x107fcul, 0ul },
    { 0x10800ul, 0ul },
    { 0x10804ul, V9X_DCN21_CORNER_END },
    { 0x10808ul, 0ul },
    { 0x1080cul, V9X_DCN21_CORNER_END },
    { 0x10810ul, 0ul },
    { 0x10814ul, V9X_DCN21_CORNER_END },
    { 0x10818ul, 0ul },
    /* Regions 2^-10, which no value reaches, to 2^-1, then the unused ones
     * past the last entry. */
    { 0x1081cul, V9X_DCN21_REGION_PAIR(0u, 0u, 0u, 0u) },
    { 0x10820ul, V9X_DCN21_REGION_PAIR(1u, 0u, 2u, 1u) },
    { 0x10824ul, V9X_DCN21_REGION_PAIR(4u, 2u, 8u, 3u) },
    { 0x10828ul, V9X_DCN21_REGION_PAIR(16u, 4u, 32u, 5u) },
    { 0x1082cul, V9X_DCN21_REGION_PAIR(64u, 6u, 128u, 7u) },
    { 0x10830ul, V9X_DCN21_REGION_PAIR(256u, 0u, 256u, 0u) },
    { 0x10834ul, V9X_DCN21_REGION_PAIR(256u, 0u, 256u, 0u) },
    { 0x10838ul, V9X_DCN21_REGION_PAIR(256u, 0u, 256u, 0u) }
};

v9x_u32 v9x_dcn21_palette_level(v9x_u8 level)
{
    v9x_u32 scaled = level;
    v9x_u16 exponent = V9X_DCN21_FLOAT_BIAS;

    if (level == 0u) {
        return 0ul;
    }
    /* LEVEL / 255 as 1.f times a power of two. */
    while (scaled < 255ul) {
        scaled <<= 1;
        --exponent;
    }
    /* 1.f with its twelve bits as an integer, divided by 255 as 1/256 +
     * 1/256^2 + 1/256^3: this module goes into a 16-bit segment with no
     * divide. */
    scaled <<= V9X_DCN21_FLOAT_MANTISSA;
    scaled = (scaled + (scaled >> 8) + (scaled >> 16) + 128ul) >> 8;
    return ((v9x_u32)exponent << V9X_DCN21_FLOAT_MANTISSA) |
           (scaled & ((1ul << V9X_DCN21_FLOAT_MANTISSA) - 1ul));
}
