/*
 * The GF108's (GeForce GT 630) video memory as this driver uses it: how much
 * of BAR1 is DirectDraw's heap, and how much memory the card has. Pure
 * arithmetic, shared by the 16-bit row (gf108_hw16.c, nvidia_hw16.c) and the
 * host tests.
 */
#ifndef VELOCITY9X_GF108_FB_H
#define VELOCITY9X_GF108_FB_H

#include "velocity9x/leaf16.h"

/*
 * How much of BAR1 is mapped: the span read on M-WR8B90, where BAR1 showed
 * the BIOS's framebuffer at the same offsets and no wrap. BAR1 there is at
 * most 128 MiB and the rest of it has not been read; the card's last MiB,
 * where PRAMIN sits, is far above (docs\decisions\
 * 2026-12-27-gf108-register-probe.md).
 */
#define V9X_GF108_MAP_BYTES 0x04000000ul

/*
 * Each memory partition's size in MiB (nouveau ramgf100.c, 11020Ch + the
 * partition x 1000h). The GF108 has at most two; both read 200h on M-WR8B90.
 */
#define V9X_GF108_PART0_MIB 0x0011020cul
#define V9X_GF108_PART1_MIB 0x0011120cul

/*
 * The graphics engine's own memory: the last 6 MiB of those 64. The first
 * MiB is the channel's (gf108_chan.h), the second the engine's buffers
 * (gf108_gr.h), a channel's drawing state and, in what is left, the scratch
 * for the overlapping copies that need one. Then Direct3D's (gf108_d3d.h):
 * the words, tables and vertices of its draws, its programs, and the page
 * tables for the memory past these 64 MiB. DirectDraw's heap ends where it
 * starts. The two fault buffers lie on multiples of their size, as nouveau
 * places them.
 */
#define V9X_GF108_REGION_BYTES  0x00600000ul
#define V9X_GF108_REGION_START  (V9X_GF108_MAP_BYTES - V9X_GF108_REGION_BYTES)
#define V9X_GF108_REGION_FAULT_WRITE 0x00100000ul
#define V9X_GF108_REGION_FAULT_READ  0x00120000ul
#define V9X_GF108_REGION_STATE       0x00140000ul
#define V9X_GF108_STATE_BYTES        0x00020000ul
#define V9X_GF108_REGION_ATTRIBUTE   0x00160000ul
#define V9X_GF108_REGION_PAGEPOOL    0x0017a000ul
#define V9X_GF108_REGION_BUNDLE      0x00182000ul
#define V9X_GF108_REGION_LIST        0x00184000ul
#define V9X_GF108_REGION_SCRATCH     0x00185000ul
#define V9X_GF108_SCRATCH_BYTES      0x0007b000ul
#define V9X_GF108_REGION_STREAM      0x00200000ul
#define V9X_GF108_REGION_CODE        0x00400000ul
#define V9X_GF108_CODE_BYTES         0x00080000ul
#define V9X_GF108_REGION_TABLES      0x00480000ul
/* What Direct3D 9's queries are answered with; the tables are seven of
 * 128 KiB. */
#define V9X_GF108_REGION_REPORTS     0x00560000ul

/* V9X_GF108_REGION_START, or 0 when less than the whole span is mapped or
 * the screen needs part of the region: then no engine. */
unsigned long V9X_LEAF_FAR v9x_gf108_region_start(
    unsigned long usable_bytes, unsigned long visible_bytes);

/* Whether bytes from offset on, at least one, lie below the region. */
unsigned short V9X_LEAF_FAR v9x_gf108_surface_fits(unsigned long offset,
                                                   unsigned long bytes);

/* The DirectDraw heap's end for a mapping of mapped_bytes: never past the
 * span that was read, however much a caller mapped. */
unsigned long V9X_LEAF_FAR v9x_gf108_heap_bytes(
    unsigned long mapped_bytes);

/*
 * The card's memory in bytes from the two partition registers. A partition
 * that is not there reads 0 or a refusal (BADFxxxxh) and adds nothing; 0
 * when neither reads a size, or the sum does not fit 32 bits.
 */
unsigned long V9X_LEAF_FAR v9x_gf108_vram_bytes(
    unsigned long part0_mib, unsigned long part1_mib);

#endif
