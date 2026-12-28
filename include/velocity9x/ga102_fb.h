/*
 * How the driver splits the GeForce RTX 3080's video memory between
 * DirectDraw's heap and the copy engine's channel. Pure arithmetic, shared
 * by the 16-bit row (ga102_hw16.c), the HAL (engines\eng_ga102.c) and the
 * host tests.
 *
 * Only the 16 MiB the BIOS reports is used. The first MiB past it holds data
 * the driver did not write: the BIOS points the display's instance memory
 * there (610010h), and a survey of the first 128 MiB found words in use at
 * 010E0000h (docs\decisions\2026-12-27-ga102-copy-engine.md).
 */
#ifndef VELOCITY9X_GA102_FB_H
#define VELOCITY9X_GA102_FB_H

#include "velocity9x/leaf16.h"

/* What is mapped, and what the engine's page directory reaches. */
#define V9X_GA102_FB_BYTES      0x01000000ul
/* The channel's region (ga102_chan.h) and its scratch: the last 2 MiB. */
#define V9X_GA102_REGION_START  0x00e00000ul
#define V9X_GA102_REGION_BYTES  0x00200000ul
/* Overlapping copies go through this, past the structures and the method
 * words. */
#define V9X_GA102_REGION_SCRATCH 0x00020000ul
#define V9X_GA102_SCRATCH_BYTES (V9X_GA102_REGION_BYTES - \
                                 V9X_GA102_REGION_SCRATCH)

/* The region's start, which is also the heap's end; 0 when the memory is
 * too small or the screen reaches into it, and there is no engine then. */
unsigned long V9X_LEAF_FAR v9x_ga102_region_start(
    unsigned long usable_bytes, unsigned long visible_bytes);

/*
 * DirectDraw's second heap in the mode Windows started in, for textures and
 * for a Z buffer the first has no room for: a 1920x1080x32 desktop leaves
 * that one 5.7 MiB, and Hitman's 1280x1024x32 window took 5 for its back
 * buffer and was refused its Z buffer (docs\decisions\
 * 2026-12-28-ga102-hitman-memory.md). It lies past the BIOS's data at
 * 010E0000h; MiB 17 to 127 read zero (docs\decisions\
 * 2026-12-27-ga102-copy-engine.md). MAP_BYTES of BAR1 reach its end.
 */
#define V9X_GA102_MAP_BYTES     0x04000000ul
#define V9X_GA102_POOL_START    0x02000000ul
#define V9X_GA102_POOL_BYTES    0x02000000ul

/* The mini-VDD's block of system memory for the 3D start-up (ga102_start.h),
 * here because the 16-bit side publishes its size and cannot take a header
 * with structures past 64 KiB. */
#define V9X_GA102_BUFFER_BYTES       0x00020000ul

#endif
