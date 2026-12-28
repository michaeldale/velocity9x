#ifndef VELOCITY9X_RS690_MEMORY_H
#define VELOCITY9X_RS690_MEMORY_H

/*
 * How much of the Radeon X1200's (RS690) carve-out to map and give to the
 * DirectDraw heap.
 *
 * The VBE reports 16 MiB on both PCs seen, whatever the BIOS carved out of
 * system memory: 128 MiB on M-GB8KRE, 32 MiB on an HP t5730 by its memory
 * map (docs\issues\2026-12-28-github-94-t5730-x1200-no-engine.md). A
 * constant, which the X600's row has, would run past the t5730's memory
 * and window, so the size comes from the chip's own registers.
 */
#include "velocity9x/leaf16.h"
#include "velocity9x/types.h"

/* What the family maps, and the answer whenever a register does not fit. */
#define V9X_RS690_MAP_FLOOR 0x01000000ul
/* 64 MiB: M-GB8KRE's CONFIG_APER_SIZE, and what the X600 maps. */
#define V9X_RS690_MAP_MAX   0x04000000ul

/*
 * The largest power of two from FLOOR to MAX that lies inside the memory
 * (CONFIG_MEMSIZE) and the CPU's window (CONFIG_APER_SIZE), and that
 * physical_base is aligned to. physical_base is the frame buffer the VBE
 * reported, and must be CONFIG_APER_0_BASE, the start of both.
 *
 * The alignment stands in for BAR0's own size, which only a write to it
 * would tell: a BAR is aligned to its size, so FA000000h cannot be the
 * base of more than 32 MiB, whatever CONFIG_APER_SIZE says. A power of two
 * also keeps the range one MTRR can cover.
 */
v9x_u32 V9X_LEAF_FAR v9x_rs690_map_bytes(v9x_u32 physical_base,
                                         v9x_u32 aperture_base,
                                         v9x_u32 aperture_bytes,
                                         v9x_u32 memory_bytes);

#endif
