/*
 * DCN 2.1 flip arithmetic (dcn21_scanout.h). Pure: no register access;
 * tests\host\test_dcn21_scanout.c.
 */
#include "velocity9x/dcn21_scanout.h"

int v9x_dcn21_flip_address(const struct v9x_soc15_addr *heap, v9x_u32 bytes,
                           v9x_u32 offset, struct v9x_soc15_addr *out)
{
    if ((offset & (V9X_DCN21_SURFACE_ALIGN - 1ul)) != 0ul ||
        (heap->lo & (V9X_DCN21_SURFACE_ALIGN - 1ul)) != 0ul ||
        offset >= bytes) {
        return 0;
    }

    out->lo = heap->lo + offset;
    out->hi = heap->hi + (out->lo < heap->lo ? 1ul : 0ul);
    return (out->hi & ~V9X_DCN21_ADDRESS_HIGH_MASK) == 0ul;
}

int v9x_dcn21_scans_heap(const struct v9x_soc15_addr *heap, v9x_u32 bytes,
                         v9x_u32 low, v9x_u32 high)
{
    /* The heap never straddles a 4 GiB line (eng_soc15.c checks), so one
     * high half and a low-half range decide it. */
    if ((high & V9X_DCN21_ADDRESS_HIGH_MASK) != heap->hi) {
        return 0;
    }
    return low >= heap->lo && low - heap->lo < bytes;
}

int v9x_dcn21_flip_pending_state(v9x_u32 flip_control, v9x_u32 inuse_low,
                                 v9x_u32 inuse_high,
                                 const struct v9x_soc15_addr *requested)
{
    if ((flip_control & V9X_DCN21_SURFACE_FLIP_PENDING) != 0ul) {
        return 1;
    }
    return inuse_low != requested->lo ||
           (inuse_high & V9X_DCN21_ADDRESS_HIGH_MASK) != requested->hi;
}
