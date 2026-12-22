/*
 * Haswell: Direct3D 9 vertices drawn from the runtime's own layout
 * (docs\plans\haswell-dx9-vertices-in-place.md). Pure decisions, host
 * tested in tests\host\test_intel_hsw_fetch.c: where the engine arena is,
 * the vertex elements a plan becomes, and the one copy the CPU makes.
 */
#ifndef VELOCITY9X_INTEL_HSW_FETCH_H
#define VELOCITY9X_INTEL_HSW_FETCH_H

#include "velocity9x/types.h"
#include "velocity9x/intel_hsw_3d.h"

/*
 * The engine arena: the last V9X_INTEL_HSW_ARENA_BYTES (intel_hsw.h) of a
 * full-size texture pool, which the 16-bit side leaves out of the pool size
 * it publishes. heap_bytes is that published size. The arena is there
 * exactly when it is the full pool less the arena and the arena still ends
 * inside the 64 MiB mapping; a pool that came out that size by itself ends
 * at the mapping's end, so it is not mistaken for one. V9X_FALSE, both
 * zero, without one.
 *
 * Each draw slot has half of it. A slot is written only once the batch that
 * last used it has been stored back (v9x_intel_hsw_pipe_may_write), so the
 * halves need no allocator and no state shared between processes.
 */
v9x_u16 v9x_intel_hsw_arena_slot(v9x_u32 pool_offset, v9x_u32 heap_bytes,
                                 v9x_u32 slot, v9x_u32 *offset,
                                 v9x_u32 *bytes);

/* The VUE header, the position and the eleven wide9 attributes. */
#define V9X_HSW_FETCH_ELEMENTS 13u
/* The plan's quads (d3d_vp.h's V9X_VP_WIDE9_QUADS), in its order:
 * position, diffuse, specular, eight coordinate sets, fog. */
#define V9X_HSW_FETCH_QUADS    12u

/*
 * The thirteen vertex elements that read a wide9 vertex out of the
 * application's: bit q of loaded says quad q is there, at offset[q] as
 * D3DDECLTYPE type[q]. What is absent takes the value the CPU's conversion
 * gives it (v9x_d3d_ps9_wide_vertex): missing components and coordinate
 * sets (0, 0, 0, 1), diffuse (1, 1, 1, 1), and fog the specular's alpha.
 * V9X_FALSE for a type the plan never makes here, or an offset past the
 * packet's field.
 */
v9x_u16 v9x_intel_hsw_fetch_elements(
    v9x_u32 loaded, const v9x_u32 *offset, const v9x_u32 *type,
    struct v9x_hsw_vertex_element *elements);

/* v9x_intel_hsw_fetch_copy's answers. */
#define V9X_HSW_FETCH_COPIED 0u
#define V9X_HSW_FETCH_CUT    1u  /* copied, to be cut before it is drawn  */

/* Vol 7's guard band, for d3d_cut.h: how far out x and y may be, and what
 * a triangle must span less than. */
#define V9X_HSW_FETCH_BAND 8192.0f

/*
 * The vertices copied as they are, centre added to x and y, and looked at
 * on the way. COPIED: every x and y is finite and inside +/-8192, the draw
 * spans less than 8192 each way, and with z_clip every z is on [0, 1]. CUT:
 * not so; all are copied, and triangles may have to be cut or dropped.
 * stride is a multiple of four, at least sixteen.
 */
v9x_u16 v9x_intel_hsw_fetch_copy(v9x_u32 *to, const v9x_u32 *from,
                                 v9x_u32 vertices, v9x_u32 stride,
                                 float centre, int z_clip);

/* Indices, then zeros to the end of the 64-byte line holding the last, as
 * Vol 2b's Haswell index-buffer note wants. */
void v9x_intel_hsw_fetch_indices(v9x_u32 *to, const v9x_u16 *from,
                                 v9x_u32 count);

#endif
