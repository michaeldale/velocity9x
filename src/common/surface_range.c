/*
 * A surface's footprint against stolen memory and the texture pool. See
 * include\velocity9x\surface_range.h.
 */
#include "velocity9x/surface_range.h"

/*
 * [start, start + footprint) inside [base, base + length), unsigned and
 * without forming start + footprint, which can wrap: the offset relative to
 * the range first, then the room left after it.
 */
static v9x_u16 v9x_surface_range_inside(v9x_u32 start, v9x_u32 footprint,
                                        v9x_u32 base, v9x_u32 length)
{
    v9x_u32 relative = start - base;

    if (length == 0ul || relative >= length) {
        return V9X_FALSE;
    }
    if (footprint > length - relative) {
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

v9x_u16 v9x_surface_range_fits(v9x_u32 offset, v9x_u32 footprint,
                               v9x_u32 stolen_bytes, v9x_u32 pool_offset,
                               v9x_u32 pool_bytes, v9x_u32 pool_allowed)
{
    if (footprint == 0ul) {
        return V9X_FALSE;
    }

    /* Stolen memory starts at offset zero, so its test needs no wrap. */
    if (offset < stolen_bytes) {
        return v9x_surface_range_inside(offset, footprint, 0ul,
                                        stolen_bytes);
    }

    /* Past stolen memory only the pool is left, and only where the engine
     * renders into it. Each range is its own heap: a footprint that began
     * in stolen memory was answered above and never reaches here. */
    if (pool_allowed == 0ul) {
        return V9X_FALSE;
    }
    return v9x_surface_range_inside(offset, footprint, pool_offset,
                                    pool_bytes);
}

v9x_u32 v9x_surface_page_rows(v9x_u32 pitch, v9x_u32 height)
{
    v9x_u32 step = V9X_SURFACE_PAGE_BYTES;

    if (pitch == 0ul || (pitch & 7ul) != 0ul) {
        return height;
    }
    /* The page over what it shares with the pitch, both powers of two as far
     * as they share: the rows between two that end on a page. */
    while (step > 1ul && ((pitch * (step >> 1)) &
                          (V9X_SURFACE_PAGE_BYTES - 1ul)) == 0ul) {
        step >>= 1;
    }
    return (height + step - 1ul) & ~(step - 1ul);
}
