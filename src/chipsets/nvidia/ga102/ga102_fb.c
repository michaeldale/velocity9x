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
