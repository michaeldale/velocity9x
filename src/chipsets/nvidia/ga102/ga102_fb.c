/* See include\velocity9x\ga102_fb.h. */
#include "velocity9x/ga102_fb.h"

unsigned long V9X_LEAF_FAR v9x_ga102_region_start(
    unsigned long usable_bytes, unsigned long visible_bytes)
{
    if (usable_bytes < V9X_GA102_FB_BYTES ||
        visible_bytes > V9X_GA102_REGION_START) {
        return 0ul;
    }
    return V9X_GA102_REGION_START;
}

unsigned short V9X_LEAF_FAR v9x_ga102_surface_fits(unsigned long offset,
                                                   unsigned long bytes)
{
    unsigned long end = V9X_GA102_REGION_START;

    if (offset >= V9X_GA102_HEAP_START) {
        end = V9X_GA102_HEAP_START + V9X_GA102_HEAP_BYTES;
    }
    return bytes != 0ul && offset < end && bytes <= end - offset;
}
