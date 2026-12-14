/* BCS packet layout shared by the Win16 GDI and Win32 DirectDraw paths.
 * Callers validate surfaces, coordinates and colour depth before packing. */
#ifndef VELOCITY9X_HSW_BLT_PACK_H
#define VELOCITY9X_HSW_BLT_PACK_H

/* MI_FLUSH_DW's Post-Sync Operation 1h, write immediate data, in 15:14, and
 * its Destination Address Type GGTT in DW1 bit 2 (Vol 2b). */
#define V9X_HSW_MI_FLUSH_DW         ((v9x_u32)(0x26ul << 23))
#define V9X_HSW_MI_FLUSH_DW_WRITE   ((v9x_u32)(1ul << 14))
#define V9X_HSW_MI_FLUSH_DW_GGTT    ((v9x_u32)(1ul << 2))
#define V9X_HSW_XY_COLOR_BLT ((v9x_u32)0x54000004ul) /* 2<<29|50h<<22|4 */
#define V9X_HSW_XY_PAT_BLT ((v9x_u32)0x54400004ul) /* 2<<29|51h<<22|4 */
#define V9X_HSW_XY_MONO_PAT_BLT ((v9x_u32)0x54800007ul) /* 2<<29|52h<<22|7 */
#define V9X_HSW_XY_SRC_COPY_BLT ((v9x_u32)0x54c00006ul) /* 2<<29|53h<<22|6 */
#define V9X_HSW_BLT_BYTE_MASK ((v9x_u32)0x00300000ul)
#define V9X_HSW_BLT_ROP_SRCCOPY ((v9x_u32)0xccul)

static void v9x_hsw_pack_flush(v9x_u32 *dw, v9x_u32 ggtt_address, v9x_u32 value)
{
    dw[0] = V9X_HSW_MI_FLUSH_DW | V9X_HSW_MI_FLUSH_DW_WRITE | 1ul;
    dw[1] = ggtt_address | V9X_HSW_MI_FLUSH_DW_GGTT;
    dw[2] = value;
    dw[3] = 0ul;
}

static void v9x_hsw_pack_copy(v9x_u32 *dw, v9x_u32 depth,
                              v9x_u16 dst_pitch, v9x_u16 dx1, v9x_u16 dy1,
                              v9x_u16 dx2, v9x_u16 dy2, v9x_u32 dst_base,
                              v9x_u16 src_pitch, v9x_u16 sx1, v9x_u16 sy1,
                              v9x_u32 src_base)
{
    dw[0] = V9X_HSW_XY_SRC_COPY_BLT;
    if (depth == 3ul) {
        dw[0] |= V9X_HSW_BLT_BYTE_MASK;
    }
    dw[1] = (depth << 24) | (V9X_HSW_BLT_ROP_SRCCOPY << 16) |
            (v9x_u32)dst_pitch;
    dw[2] = ((v9x_u32)dy1 << 16) | (v9x_u32)dx1;
    dw[3] = ((v9x_u32)dy2 << 16) | (v9x_u32)dx2;
    dw[4] = dst_base;
    dw[5] = ((v9x_u32)sy1 << 16) | (v9x_u32)sx1;
    dw[6] = (v9x_u32)src_pitch;
    dw[7] = src_base;
}

#endif
