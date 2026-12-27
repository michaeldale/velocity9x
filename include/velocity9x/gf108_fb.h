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
