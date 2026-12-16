/*
 * SVGA3D in the HAL: what engines\eng_svga.c, which owns the FIFO and the
 * object tables, and d3d\d3d_svga.c, which owns the surfaces, give each
 * other. Every call runs under the Win16 mutex.
 */
#ifndef VELOCITY9X_D3D_SVGA_H
#define VELOCITY9X_D3D_SVGA_H

#include "ddhal_internal.h"
#include "velocity9x/svga3d_cmd.h"

/* Ids: MOB and surface ids share numbers, a surface's MOB being its own.
 * The surfaces d3d_svga.c makes are V9X_SVGA_SID_FIRST up to the tables'
 * 1024. */
#define V9X_SVGA_CID           1ul
#define V9X_SVGA_MOB_CONTEXT   1ul
#define V9X_SVGA_SID_VERTICES  2ul
#define V9X_SVGA_MOB_PROGRAMS  3ul
#define V9X_SVGA_SID_FIRST     4ul
#define V9X_SVGA_SID_LIMIT     1024ul

/* The most vertex bytes one v9x_svga_vertices call takes. */
#define V9X_SVGA_SEGMENT_BYTES 0x00020000ul

/* Pixel shaders the host may hold at once, in the pages of the MOB that
 * lies last in the reserved ones. One takes a page, or six for the longest
 * ps_3_0. */
#define V9X_SVGA_PROGRAMS      64ul
#define V9X_SVGA_PROGRAM_PAGES 96ul

/* eng_svga.c. The tables stand and the descriptor is whole; makes them
 * after a mode set. */
int v9x_svga_validate(void);
/* The stream being gathered, with room for `words` more. */
struct v9x_svga3d_stream *v9x_svga_stream(DWORD words);
/* The fence of the batch being gathered: passed once everything said so
 * far is done. */
DWORD v9x_svga_fence(void);
/* Until that fence is passed, submitting it if need be. 0 when the host
 * stopped; the engine is then off. */
int v9x_svga_wait(DWORD fence);
/* Room for vertices in the vertex surface: where to write them, and their
 * offset in it. Null when the host stopped. */
BYTE *v9x_svga_vertices(DWORD bytes, DWORD *offset_out);

/* d3d_svga.c. New tables: no surface stands, and the context's states are
 * said again. `reserved` of the block's `pages` are eng_svga.c's. */
void v9x_d3d_svga_reset(DWORD pages, DWORD reserved);
/* The page at `offset`, written back, copied to the visible one. */
int v9x_d3d_svga_show(DWORD offset);
/* Clears a rectangle of a render target or a Z buffer on the host; `mask`
 * is fill_masked's, 0 for the whole cell. A V9X_BLT_* outcome. */
int v9x_d3d_svga_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                      DWORD value, DWORD mask);

#endif
