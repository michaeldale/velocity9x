/*
 * Masked 32-bit fills. See include\velocity9x\blt_mask.h.
 */
#include "velocity9x/blt_mask.h"

void v9x_blt_fill_masked32(v9x_u8 *destination, v9x_s32 pitch,
                           v9x_u32 width, v9x_u32 height,
                           v9x_u32 value, v9x_u32 mask)
{
    v9x_u32 row;
    v9x_u32 column;

    if (destination == 0 || mask == 0ul) {
        return;
    }

    value &= mask;
    for (row = 0ul; row < height; ++row) {
        v9x_u32 *pixel = (v9x_u32 *)(destination + (v9x_s32)row * pitch);

        /* A read, then a write of the whole dword: a byte write of only
         * the stencil would be fewer bytes, but a partial GL write mask
         * needs the read anyway, and one loop is one thing to test. */
        for (column = 0ul; column < width; ++column) {
            pixel[column] = (pixel[column] & ~mask) | value;
        }
    }
}
