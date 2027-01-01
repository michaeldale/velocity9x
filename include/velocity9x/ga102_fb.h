/*
 * How the driver splits the GeForce RTX 3080's video memory between the
 * screen, the copy engine's channel and DirectDraw's surfaces. Pure
 * arithmetic, shared by the 16-bit row (ga102_hw16.c), the HAL
 * (engines\eng_ga102.c) and the host tests.
 *
 * The screen and the channel are in the 16 MiB the BIOS reports. The first
 * MiB past it holds data the driver did not write: the BIOS points the
 * display's instance memory there (610010h), and a survey of the first
 * 128 MiB found words in use at 010E0000h (docs\decisions\
 * 2026-12-27-ga102-copy-engine.md).
 */
#ifndef VELOCITY9X_GA102_FB_H
#define VELOCITY9X_GA102_FB_H

#include "velocity9x/leaf16.h"

/* What the BIOS reports. */
#define V9X_GA102_FB_BYTES      0x01000000ul
/* The channel's region (ga102_chan.h) and its scratch: the last 2 MiB. */
#define V9X_GA102_REGION_START  0x00e00000ul
#define V9X_GA102_REGION_BYTES  0x00200000ul
/* Overlapping copies go through this, past the structures and the method
 * words. */
#define V9X_GA102_REGION_SCRATCH 0x00020000ul
#define V9X_GA102_SCRATCH_BYTES (V9X_GA102_REGION_BYTES - \
                                 V9X_GA102_REGION_SCRATCH)

/* The region's start, which is also the end of a heap behind the screen
 * (a mapping too short for the one below); 0 when the memory is
 * too small or the screen reaches into it, and there is no engine then. */
unsigned long V9X_LEAF_FAR v9x_ga102_region_start(
    unsigned long usable_bytes, unsigned long visible_bytes);

/*
 * DirectDraw's heap in the mode Windows started in, every kind of surface:
 * past the BIOS's data, to the end of the mapping. MiB 17 to 127 read zero
 * (docs\decisions\2026-12-27-ga102-copy-engine.md). It was the space between
 * the screen and the region above, 5.7 MiB under a 1920x1080x32 desktop,
 * where a back buffer of the desktop's own size does not fit (docs\
 * decisions\2026-12-28-ga102-hitman-memory.md), then 46 MiB: at that size
 * four pages, targets and depth buffers take 32, and Half-Life 2 uploaded its
 * textures again every frame for want of the rest (docs\issues\
 * 2026-12-29-rtx3080-half-life-2-waits-for-the-card.md). 94 MiB now, as far
 * as the graphics channel's addresses go round (ddhal_internal.h).
 */
#define V9X_GA102_MAP_BYTES     0x07000000ul
#define V9X_GA102_HEAP_START    0x01200000ul
#define V9X_GA102_HEAP_BYTES    (V9X_GA102_MAP_BYTES - V9X_GA102_HEAP_START)

/* Non-zero when the copy engine may touch these bytes: the screen's side of
 * the region, or the heap. The engine's page directory maps nothing between
 * the region and the heap. */
unsigned short V9X_LEAF_FAR v9x_ga102_surface_fits(unsigned long offset,
                                                   unsigned long bytes);

/* The mini-VDD's block of system memory for the 3D start-up (ga102_start.h),
 * here because the 16-bit side publishes its size and cannot take a header
 * with structures past 64 KiB. 64 KiB, then the page list of a block of
 * system memory, a dword a page for 256 MiB. */
#define V9X_GA102_BUFFER_BYTES       0x00050000ul

#endif
