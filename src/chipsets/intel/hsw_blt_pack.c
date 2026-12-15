/*
 * Haswell blitter packets (velocity9x\hsw_blt_pack.h). Built into the
 * HAL beside hsw_3d.c and into the intel-gma 16-bit driver's LEAFCODE
 * beside gdi_hsw.c; every value is formed in 32 bits, so both models
 * produce the same dwords.
 */
#include "velocity9x/hsw_blt_pack.h"

void v9x_intel_hsw_pack_flush(v9x_u32 *dw, v9x_u32 ggtt_address,
                              v9x_u32 value)
{
    /* DWord Length 1: the header is followed by three dwords. */
    dw[0] = V9X_HSW_MI_FLUSH_DW | V9X_HSW_MI_FLUSH_DW_WRITE | 1ul;
    dw[1] = ggtt_address | V9X_HSW_MI_FLUSH_DW_GGTT;
    dw[2] = value;
    dw[3] = 0ul;
}

void v9x_intel_hsw_pack_copy(v9x_u32 *dw, v9x_u32 depth,
                             v9x_u16 dst_pitch, v9x_u16 dx1, v9x_u16 dy1,
                             v9x_u16 dx2, v9x_u16 dy2, v9x_u32 dst_base,
                             v9x_u16 src_pitch, v9x_u16 sx1, v9x_u16 sy1,
                             v9x_u32 src_base)
{
    dw[0] = V9X_HSW_XY_SRC_COPY_BLT;
    if (depth == V9X_HSW_BR13_DEPTH_32) {
        dw[0] |= V9X_HSW_BLT_BYTE_MASK;
    }
    dw[1] = (depth << V9X_HSW_BR13_DEPTH_SHIFT) |
            (V9X_HSW_BLT_ROP_SRCCOPY << V9X_HSW_BR13_ROP_SHIFT) |
            (v9x_u32)dst_pitch;
    dw[2] = ((v9x_u32)dy1 << 16) | (v9x_u32)dx1;
    dw[3] = ((v9x_u32)dy2 << 16) | (v9x_u32)dx2;
    dw[4] = dst_base;
    dw[5] = ((v9x_u32)sy1 << 16) | (v9x_u32)sx1;
    dw[6] = (v9x_u32)src_pitch;
    dw[7] = src_base;
}
