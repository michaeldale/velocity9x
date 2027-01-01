/*
 * DirectDraw's own mapping of the frame buffer, and when to type it.
 *
 * DirectDraw maps each memory range of the card a second time and hands
 * Direct3D 8 and 9 addresses there (a lock with DDLOCK_NOSYSLOCK). An MTRR
 * covers that mapping as it covers ours. The page attribute table does not:
 * it goes by page-table entry, so on a PC that takes that route
 * (velocity9x\pat.h) every such write ran uncached, 98 cycles a byte
 * against 0.8 on the HD 4600
 * (docs\issues\2027-01-01-hd4600-dx9-dynamic-texture-writes-slow.md).
 *
 * This decides which range to ask the mini-VDD for, and how often. The
 * mini-VDD types only the pages that map memory the driver has already
 * write-combined, whatever it is asked (V9XMINI_DIOC_ALIAS in V9XMAPI.INC),
 * so a row misread here can waste a call and not mistype a register.
 */
#ifndef VELOCITY9X_HEAP_ALIAS_H
#define VELOCITY9X_HEAP_ALIAS_H

#include "velocity9x/types.h"

/* HEAPALIASINFO_MAPPEDREAL (DDRAWI.H, 98 DDK): mapped to the card's memory
 * and not to the dummy page a mode change puts there. */
#define V9X_HEAP_ALIAS_REAL ((v9x_u32)0x00000001ul)

/* More rows than any card has memory ranges; a count past it is not a
 * record. The HD 4600 has four. */
#define V9X_HEAP_ALIAS_ROWS_MAX ((v9x_u32)16ul)

/* The shared arena: below it a page table belongs to one process. */
#define V9X_HEAP_ALIAS_FLOOR ((v9x_u32)0x80000000ul)

/* How long a typed mapping is taken to stand. DirectDraw unmaps it with the
 * last object and maps it again at the same address, and nothing tells the
 * driver; a check that finds it typed changes nothing. */
#define V9X_HEAP_ALIAS_RECHECK_MS ((v9x_u32)1000ul)

/* HEAPALIAS. fpVidMem is the physical address (measured: the card's BARs). */
struct v9x_heap_alias_row {
    v9x_u32 physical;
    v9x_u32 linear;
    v9x_u32 bytes;
};

/* What was last typed: DirectDraw's record, the process, the time. */
struct v9x_heap_alias_state {
    v9x_u32 record;
    v9x_u32 process;
    v9x_u32 tick;
    v9x_u32 off;        /* no page-typed aperture here: never ask */
};

/* The part of a row from the frame buffer's physical address on, in whole
 * pages of the shared arena; V9X_FALSE when no row holds it. */
v9x_u16 v9x_heap_alias_pick(v9x_u32 flags,
                            const struct v9x_heap_alias_row *rows,
                            v9x_u32 count, v9x_u32 physical,
                            v9x_u32 *linear, v9x_u32 *bytes);

/* Whether to ask now; notes the asking when it says so. */
v9x_u16 v9x_heap_alias_due(struct v9x_heap_alias_state *state,
                           v9x_u32 record, v9x_u32 process, v9x_u32 tick);

#endif /* VELOCITY9X_HEAP_ALIAS_H */
