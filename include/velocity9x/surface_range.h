/*
 * Does a surface's footprint lie wholly in one range the engine may write:
 * stolen memory, or the texture pool where the engine allows it?
 *
 * A render target was bounded by fb.vram_bytes alone, so one in the Gen3
 * texture pool resolved to nothing and was never drawn, and 3DMark 2001 SE
 * stopped at its first render-target texture at 1024x768x32 on an 8 MiB
 * GMA 900 (docs\plans\gen3-render-targets-in-the-pool.md). The pool is
 * graphics memory through the GTT as stolen memory is, but it is a second
 * range: a footprint that starts in one and runs into the other is refused,
 * even where the two are adjacent in the aperture, because each was
 * allocated and is owned as its own heap.
 *
 * Pure arithmetic, so it is tested on the host (tests\host\
 * test_surface_range.c) rather than reasoned about.
 */
#ifndef VELOCITY9X_SURFACE_RANGE_H
#define VELOCITY9X_SURFACE_RANGE_H

#include "velocity9x/types.h"

/*
 * V9X_TRUE when [offset, offset + footprint) lies in [0, stolen_bytes), or,
 * with pool_allowed non-zero and a pool, in [pool_offset, pool_offset +
 * pool_bytes). Offsets are from the frame buffer's linear base and compared
 * unsigned, so a pool below the frame buffer (VMware's) is at a wrapped
 * offset and still bounded. A zero footprint is refused.
 */
v9x_u16 v9x_surface_range_fits(v9x_u32 offset, v9x_u32 footprint,
                               v9x_u32 stolen_bytes, v9x_u32 pool_offset,
                               v9x_u32 pool_bytes, v9x_u32 pool_allowed);

#endif
