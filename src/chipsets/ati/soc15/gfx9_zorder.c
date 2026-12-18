/*
 * GFX9's SW_4KB_Z layout (gfx9_zorder.h).
 *
 * Pure: no memory or register access. Ported from Mesa's addrlib (MIT,
 * Copyright 2007-2026 Advanced Micro Devices, Inc.),
 * Gfx9Lib::HwlComputeThinEquation and HwlComputeSurfaceInfoTiled, for a
 * single-level 2D surface in a Z-order mode without XOR.
 */
#include "velocity9x/gfx9_zorder.h"

/* A 4 KiB block's address bits, and the bit where the Z-order low part
 * (x first) gives way to the high part (y on even bits). */
#define V9X_ZORDER_BLOCK_BITS   12ul
#define V9X_ZORDER_LOW_BITS     6ul
/* Z-order modes take elements of at most 8 bytes (IsEquationSupported). */
#define V9X_ZORDER_MAX_LOG2     3ul
/* GFX9's largest 2D surface dimension. */
#define V9X_ZORDER_MAX_DIM      16384ul

/*
 * Counts the x and y bits the equation gives a block: the element's bytes
 * take bits 0 to bytes_log2 - 1, then each address bit below 12 is an x or
 * a y bit by the rule in v9x_gfx9_zorder_offset.
 */
static void v9x_zorder_bits(v9x_u32 bytes_log2, v9x_u32 *x_bits,
                            v9x_u32 *y_bits)
{
    v9x_u32 bit;

    *x_bits = 0ul;
    *y_bits = 0ul;
    for (bit = bytes_log2; bit < V9X_ZORDER_BLOCK_BITS; ++bit) {
        int is_x = bit < V9X_ZORDER_LOW_BITS ? ((bit - bytes_log2) & 1ul) == 0ul
                                             : (bit & 1ul) != 0ul;

        if (is_x) {
            ++*x_bits;
        } else {
            ++*y_bits;
        }
    }
}

v9x_u32 v9x_gfx9_zorder_block(v9x_u32 bytes_log2, v9x_u32 *width,
                              v9x_u32 *height)
{
    v9x_u32 x_bits;
    v9x_u32 y_bits;

    if (bytes_log2 > V9X_ZORDER_MAX_LOG2) {
        return V9X_FALSE;
    }
    v9x_zorder_bits(bytes_log2, &x_bits, &y_bits);
    *width = 1ul << x_bits;
    *height = 1ul << y_bits;
    return V9X_TRUE;
}

v9x_u32 v9x_gfx9_zorder_surface(v9x_u32 bytes_log2, v9x_u32 width,
                                v9x_u32 height, v9x_u32 *pitch,
                                v9x_u32 *aligned_height, v9x_u32 *bytes)
{
    v9x_u32 block_width;
    v9x_u32 block_height;

    if (width == 0ul || height == 0ul || width > V9X_ZORDER_MAX_DIM ||
        height > V9X_ZORDER_MAX_DIM ||
        v9x_gfx9_zorder_block(bytes_log2, &block_width, &block_height) ==
            V9X_FALSE) {
        return V9X_FALSE;
    }
    *pitch = (width + block_width - 1ul) & ~(block_width - 1ul);
    *aligned_height = (height + block_height - 1ul) & ~(block_height - 1ul);
    *bytes = (*pitch / block_width) * (*aligned_height / block_height) *
             V9X_GFX9_ZORDER_BLOCK_BYTES;
    return V9X_TRUE;
}

/*
 * HwlComputeThinEquation for a Z-order mode: from bit bytes_log2 up to bit
 * 5 the bits alternate x, y, x, ... starting with x; from bit 6 up to bit
 * 11 even bits take the next y bit and odd bits the next x bit. Bits 12
 * and up are the block's row-major index across the pitch.
 */
v9x_u32 v9x_gfx9_zorder_offset(v9x_u32 bytes_log2, v9x_u32 pitch,
                               v9x_u32 x, v9x_u32 y)
{
    v9x_u32 block_width;
    v9x_u32 block_height;
    v9x_u32 offset = 0ul;
    v9x_u32 x_index = 0ul;
    v9x_u32 y_index = 0ul;
    v9x_u32 bit;

    v9x_gfx9_zorder_block(bytes_log2, &block_width, &block_height);
    for (bit = bytes_log2; bit < V9X_ZORDER_BLOCK_BITS; ++bit) {
        int is_x = bit < V9X_ZORDER_LOW_BITS ? ((bit - bytes_log2) & 1ul) == 0ul
                                             : (bit & 1ul) != 0ul;

        if (is_x) {
            offset |= ((x >> x_index++) & 1ul) << bit;
        } else {
            offset |= ((y >> y_index++) & 1ul) << bit;
        }
    }
    return offset +
           ((y / block_height) * (pitch / block_width) + x / block_width) *
               V9X_GFX9_ZORDER_BLOCK_BYTES;
}
