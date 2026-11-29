/*
 * Masked 32-bit fills: the CPU path behind a depth-only or stencil-only
 * clear of a D24S8 cell (docs\plans\stencil-buffers.md, decision 2 and
 * step 3). Every depth fill used to write the whole cell, which zeroes
 * the stencil byte; on a stencil surface a depth clear writes the 24 depth
 * bits alone and a stencil clear the top byte, as the Gen3 blitter's
 * RGB-only and alpha-only writes do. Any bit mask is taken, so an OpenGL
 * clear under a partial stencil write mask is served too.
 */
#ifndef VELOCITY9X_BLT_MASK_H
#define VELOCITY9X_BLT_MASK_H

#include "velocity9x/types.h"

/* The two halves of a D24S8 cell, little-endian: depth low, stencil top. */
#define V9X_BLT_MASK_DEPTH24    ((v9x_u32)0x00fffffful)
#define V9X_BLT_MASK_STENCIL8   ((v9x_u32)0xff000000ul)

/*
 * Write width x height 32-bit pixels at destination, pitch in bytes: each
 * becomes (pixel & ~mask) | (value & mask). A zero mask or an empty
 * rectangle writes nothing. The destination is dword-aligned, as every
 * depth surface this driver allocates is.
 */
void v9x_blt_fill_masked32(v9x_u8 *destination, v9x_s32 pitch,
                           v9x_u32 width, v9x_u32 height,
                           v9x_u32 value, v9x_u32 mask);

#endif
