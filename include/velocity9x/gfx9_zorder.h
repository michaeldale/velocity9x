/*
 * GFX9's SW_4KB_Z surface layout (src\chipsets\ati\soc15\gfx9_zorder.c,
 * pure): where element (x, y) of a single-level 2D surface lives, for the
 * Cezanne's depth buffers.
 *
 * GFX9's DB does not take a linear depth surface: on M-VEYK4N (boots
 * 201-202) a SW_MODE 0 Z buffer kept every row in one row's space, and
 * Mesa's addrlib refuses linear for depth (Gfx9Lib::ValidateSwModeParams).
 * SW_4KB_Z (swizzle mode 4) is the smallest Z-order mode addrlib allows for
 * depth, and it has no pipe or bank XOR, so its layout does not depend on
 * GB_ADDR_CONFIG.
 *
 * Ported from Mesa's addrlib (MIT, Copyright 2007-2026 Advanced Micro
 * Devices, Inc.), Gfx9Lib::HwlComputeThinEquation for a Z-order mode
 * without XOR: in a 4 KiB block the bytes of an element take the low
 * bits, then x and y alternate (x first) up to bit 5, then y and x
 * alternate (y on even bits) up to bit 11. Blocks are row-major across a
 * pitch aligned to the block width; the height is aligned to the block
 * height (Gfx9Lib::HwlComputeSurfaceInfoTiled). The host test checks the
 * equation against a port of addrlib's other route,
 * HwlComputeSurfaceAddrFromCoordTiled's Morton generation.
 */
#ifndef VELOCITY9X_GFX9_ZORDER_H
#define VELOCITY9X_GFX9_ZORDER_H

#include "velocity9x/types.h"

/* DB_Z_INFO / CB / T# SW_MODE value (addrtypes.h ADDR_SW_4KB_Z). */
#define V9X_GFX9_SW_4KB_Z               4ul
#define V9X_GFX9_ZORDER_BLOCK_BYTES     4096ul

/*
 * The block's width and height in elements for 1, 2, 4 or 8-byte elements
 * (bytes_log2 0 to 3): 64x64, 64x32, 32x32, 32x16. V9X_FALSE for any other
 * size, which addrlib refuses for a Z-order mode.
 */
v9x_u32 v9x_gfx9_zorder_block(v9x_u32 bytes_log2, v9x_u32 *width,
                              v9x_u32 *height);

/*
 * The surface's pitch and height in elements, each aligned up to the
 * block's, and its size in bytes. V9X_FALSE for a bad element size, a
 * zero dimension, or one past 16384.
 */
v9x_u32 v9x_gfx9_zorder_surface(v9x_u32 bytes_log2, v9x_u32 width,
                                v9x_u32 height, v9x_u32 *pitch,
                                v9x_u32 *aligned_height, v9x_u32 *bytes);

/*
 * The byte offset of element (x, y) from the surface's base, for a surface
 * whose aligned pitch v9x_gfx9_zorder_surface gave. The caller keeps x
 * below the pitch; the element size is not checked again.
 */
v9x_u32 v9x_gfx9_zorder_offset(v9x_u32 bytes_log2, v9x_u32 pitch,
                               v9x_u32 x, v9x_u32 y);

/*
 * One row of blocks (the block height's rows of pitch elements, pitch as
 * v9x_gfx9_zorder_surface aligned it) from src to dst, which must not
 * overlap: to linear rows when to_linear is non-zero, else into Z order.
 * A row of blocks and its rows of elements fill the same bytes, so a
 * surface converts in place a band at a time through a copy (a Lock of a
 * Z buffer, d3d_vi.c). bytes_log2 1 or 2; nothing done for another.
 */
void v9x_gfx9_zorder_band(v9x_u32 bytes_log2, v9x_u32 pitch,
                          const void *src, void *dst, int to_linear);

/*
 * A D24S8's two surfaces for width x height pixels: the depth's 32-bit
 * cells as v9x_gfx9_zorder_surface lays them out, then the stencil plane,
 * a byte a pixel in the same mode (Mesa ac_surface.c sets the stencil's
 * swizzle mode to the depth's; its 64x64 blocks), at *offset bytes from
 * the depth's base, which is the depth's size (whole 4 KiB blocks, so on
 * the stencil's block too); *pitch the stencil's in pixels (its EPITCH
 * plus one), *total both. V9X_FALSE as v9x_gfx9_zorder_surface refuses.
 */
v9x_u32 v9x_gfx9_zorder_stencil(v9x_u32 width, v9x_u32 height,
                                v9x_u32 *offset, v9x_u32 *pitch,
                                v9x_u32 *total);

#endif
