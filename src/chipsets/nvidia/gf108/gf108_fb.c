/* See include\velocity9x\gf108_fb.h. */
#include "velocity9x/gf108_fb.h"

/* The largest partition believed: 2 GiB, past any GF108 board. A refused
 * read (BADFxxxxh) and all ones are far above it. */
#define V9X_GF108_PART_MIB_MAX 2048ul

static unsigned long v9x_gf108_part_mib(unsigned long value)
{
    return value > V9X_GF108_PART_MIB_MAX ? 0ul : value;
}

unsigned long V9X_LEAF_FAR v9x_gf108_region_start(
    unsigned long usable_bytes, unsigned long visible_bytes)
{
    if (usable_bytes < V9X_GF108_MAP_BYTES ||
        visible_bytes > V9X_GF108_REGION_START) {
        return 0ul;
    }
    return V9X_GF108_REGION_START;
}

unsigned short V9X_LEAF_FAR v9x_gf108_surface_fits(unsigned long offset,
                                                   unsigned long bytes)
{
    return bytes != 0ul && offset < V9X_GF108_REGION_START &&
           bytes <= V9X_GF108_REGION_START - offset;
}

unsigned long V9X_LEAF_FAR v9x_gf108_heap_bytes(
    unsigned long mapped_bytes)
{
    return mapped_bytes > V9X_GF108_MAP_BYTES ? V9X_GF108_MAP_BYTES
                                              : mapped_bytes;
}

unsigned long V9X_LEAF_FAR v9x_gf108_vram_bytes(
    unsigned long part0_mib, unsigned long part1_mib)
{
    unsigned long mib = v9x_gf108_part_mib(part0_mib) +
                        v9x_gf108_part_mib(part1_mib);

    /* 4096 MiB is 0 in 32 bits. */
    if (mib >= 4096ul) {
        return 0ul;
    }
    return mib << 20;
}
