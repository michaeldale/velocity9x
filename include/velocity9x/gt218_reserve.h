/*
 * Where the GT218's 2D engine keeps its channel: a reserve at the top of
 * the driver's BAR1 mapping, taken off the DirectDraw heap. Pure
 * arithmetic, shared by the 16-bit row (gt218_hw16.c) and the host tests.
 */
#ifndef VELOCITY9X_GT218_RESERVE_H
#define VELOCITY9X_GT218_RESERVE_H

#include "velocity9x/leaf16.h"

/*
 * The reserve's size: nv50_chan.h's region (E0000h bytes: instance block,
 * page tables, runlist, IB ring, pushbuffer, context image, the three
 * alias windows' page tables) with room for the 3D engine's programs and
 * tables: 2 MiB, Michael's choice on 2026-11-14
 * (docs\plans\nvidia-gt218-3d-z.md). It starts on a 2 MiB boundary, so it
 * is 64 KiB aligned as the page tables need.
 */
#define V9X_GT218_RESERVE_BYTES 0x00200000ul
/*
 * The 3D engine's part of the reserve, after the channel's region
 * (nv50_chan.h, V9X_NV50_REGION_BYTES, E0000h): the scratch for programs
 * and texture tables (nv50_3d.h's layout, 5000h), then the push area a
 * Direct3D batch is built in, apart from the 16 KiB pushbuffer GDI and
 * DirectDraw's 2D kicks reuse. 768 KiB holds about 3,600 triangles of
 * the widest vertex (nv50_d3d.h, 18 words). Offsets from the reserve's
 * start.
 */
#define V9X_GT218_RESERVE_3D_SCRATCH    0x000e0000ul
/* The scratch ends at E5000h. The one-unit fragment variants past the
 * scratch's twelve (nv50_d3d.h V9X_NV50_D3D_FP_RGB_FIRST, 4000h past the
 * code base) take E5000h to E5400h of the gap after it. */
/* Direct3D's two-unit fragment programs, built on demand (nv50_d3d.h
 * V9X_NV50_D3D_FP2_*): 64 slots of 200h from 7000h past the scratch's
 * code base (its FP area at +1000h), so E8000h to F0000h, inside the
 * gap before the push area. */
#define V9X_GT218_RESERVE_3D_FP2        0x000e8000ul
#define V9X_GT218_RESERVE_3D_FP2_BYTES  0x00008000ul
/* Translated pixel shaders (nv50_d3d.h V9X_NV50_D3D_PS_*): 16 slots of
 * 4 KiB from F000h past the code base, so F0000h up to the push area. */
#define V9X_GT218_RESERVE_3D_PS         0x000f0000ul
#define V9X_GT218_RESERVE_3D_PS_BYTES   0x00010000ul
#define V9X_GT218_RESERVE_3D_PUSH       0x00100000ul
#define V9X_GT218_RESERVE_3D_PUSH_BYTES 0x000c0000ul
/* The channel's VM maps the first 512 MiB of video memory, and the
 * reserve must lie inside it (nv50_chan.h, V9X_NV50_VM_BYTES). */
#define V9X_GT218_RESERVE_VM_BYTES 0x20000000ul

/*
 * The offset in video memory at which the reserve starts, which is also
 * where the heap must end, given the bytes usable through the mapping and
 * the bytes the visible screen takes. 0 when there is no room: the
 * mapping is smaller than the reserve, the reserve would overlap the
 * screen, or it would fall outside the channel's VM. The caller then
 * leaves the heap whole and claims no engine.
 */
unsigned long V9X_LEAF_FAR v9x_gt218_reserve_start(
    unsigned long usable_bytes, unsigned long visible_bytes);

/*
 * The tiled texture pool for mipmapped textures
 * (docs\plans\nvidia-gt218-mipmaps.md): V9X_GT218_POOL_BYTES directly below
 * the reserve, off the heap as the reserve is, Michael's choice of size on
 * 2026-11-25. The HAL finds it between the heap's end (fb.vram_bytes) and
 * the reserve.
 *
 * v9x_gt218_heap_end: where the heap ends - the pool's start when the pool
 * fits above the visible screen, else the reserve's start, else (no
 * reserve) the whole mapping.
 */
#define V9X_GT218_POOL_BYTES 0x02000000ul
unsigned long V9X_LEAF_FAR v9x_gt218_heap_end(
    unsigned long usable_bytes, unsigned long visible_bytes);

/*
 * The card's video memory from PFB 10020Ch, by nouveau's nv50 ram rule:
 * bits 31:8 are the size in bytes, bits 7:0 its bits 39:32. Read 20000000h
 * (512 MiB) on M-BXMFA8's GT218 and 10000000h (256 MiB) on M-Z2T02D's G96
 * (docs\decisions\2026-11-11-gt218-register-probe.md, 2026-11-28-g96-
 * register-probe.md). 0 for a size that does not fit 32 bits, for 0, and
 * for all ones, which a read from a card that is not there returns.
 */
#define V9X_GT218_PFB_MEM_SIZE 0x0010020cul
unsigned long V9X_LEAF_FAR v9x_gt218_vram_bytes(
    unsigned long pfb_mem_size);

#endif
