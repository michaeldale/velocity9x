/*
 * Haswell blitter (BCS) packets shared by the Win16 GDI path
 * (src\display16\gdi_hsw.c) and the HAL's command builders
 * (src\chipsets\intel\hsw_3d.c). Pure packing into a caller's dwords:
 * callers validate surfaces, coordinates and colour depth first.
 *
 * Contributed by sdz with the Haswell GDI path (GitHub PR 54); the
 * definitions are in src\chipsets\intel\hsw_blt_pack.c so neither side
 * carries a function body in a header.
 */
#ifndef VELOCITY9X_HSW_BLT_PACK_H
#define VELOCITY9X_HSW_BLT_PACK_H

#include "velocity9x/types.h"

/* MI_FLUSH_DW's Post-Sync Operation 1h, write immediate data, in 15:14, and
 * its Destination Address Type GGTT in DW1 bit 2 (Vol 2b). */
#define V9X_HSW_MI_FLUSH_DW         ((v9x_u32)(0x26ul << 23))
#define V9X_HSW_MI_FLUSH_DW_WRITE   ((v9x_u32)(1ul << 14))
#define V9X_HSW_MI_FLUSH_DW_GGTT    ((v9x_u32)(1ul << 2))
#define V9X_HSW_MI_FLUSH_DW_DWORDS  4u

/* 2D client 2 at 31:29, opcode at 28:22, DWord Length in 7:0 (Vol 2b). */
#define V9X_HSW_XY_COLOR_BLT    ((v9x_u32)0x54000004ul) /* 2<<29|50h<<22|4 */
#define V9X_HSW_XY_PAT_BLT      ((v9x_u32)0x54400004ul) /* 2<<29|51h<<22|4 */
#define V9X_HSW_XY_MONO_PAT_BLT ((v9x_u32)0x54800007ul) /* 2<<29|52h<<22|7 */
#define V9X_HSW_XY_SRC_COPY_BLT ((v9x_u32)0x54c00006ul) /* 2<<29|53h<<22|6 */
#define V9X_HSW_XY_SRC_COPY_DWORDS 8u
/* The 32 bpp write-enable byte mask, 21:20 of DW0. */
#define V9X_HSW_BLT_BYTE_MASK   ((v9x_u32)0x00300000ul)
#define V9X_HSW_BLT_ROP_SRCCOPY ((v9x_u32)0xccul)
/* BR13: colour depth in 25:24, ROP in 23:16, pitch in 15:0. */
#define V9X_HSW_BR13_DEPTH_SHIFT 24
#define V9X_HSW_BR13_ROP_SHIFT   16
#define V9X_HSW_BR13_ROP_MASK    ((v9x_u32)0x00ff0000ul)
/* BR13 colour depth 11b: 32 bpp, the depth that needs the byte mask. */
#define V9X_HSW_BR13_DEPTH_32    3ul

/* MI_FLUSH_DW with a post-sync store of value at a GGTT address. Four
 * dwords; the last is MI_NOOP padding. */
void v9x_intel_hsw_pack_flush(v9x_u32 *dw, v9x_u32 ggtt_address,
                              v9x_u32 value);

/* XY_SRC_COPY_BLT, ROP SRCCOPY, in eight dwords. depth is BR13's code;
 * the destination rectangle is (dx1,dy1) inclusive to (dx2,dy2)
 * exclusive. */
void v9x_intel_hsw_pack_copy(v9x_u32 *dw, v9x_u32 depth,
                             v9x_u16 dst_pitch, v9x_u16 dx1, v9x_u16 dy1,
                             v9x_u16 dx2, v9x_u16 dy2, v9x_u32 dst_base,
                             v9x_u16 src_pitch, v9x_u16 sx1, v9x_u16 sy1,
                             v9x_u32 src_base);

#endif
