/*
 * SDMA 4.1 packets for Evergreen's DirectDraw plans; see
 * include\velocity9x\sdma41.h.
 *
 * Built as SDMA 3's (vi_sdma.c), whose row splitting is host-tested and
 * measured on Carrizo, then each packet's byte count lowered by one, the
 * only field SDMA 4 changed in these two packets.
 */
#include "velocity9x/sdma41.h"

/* One ring in bytes is 2^(log2 dwords + 2): the shift that turns laps into
 * the byte count's low half, and the one that leaves its high half. */
#define V9X_SDMA41_LAP_SHIFT     (V9X_VI_SDMA_RING_LOG2_DWORDS + 2ul)
#define V9X_SDMA41_LAP_HIGH_SHIFT (32ul - V9X_SDMA41_LAP_SHIFT)

/* The byte count's dword within each packet. */
#define V9X_SDMA41_FILL_COUNT_AT 4ul
#define V9X_SDMA41_COPY_COUNT_AT 1ul

v9x_u32 v9x_sdma41_plan_row(const struct v9x_eg_dma_plan *plan,
                            v9x_u32 index, v9x_u32 address_high,
                            v9x_u32 *out)
{
    v9x_u32 count;
    v9x_u32 at;
    v9x_u32 op;

    count = v9x_vi_sdma_plan_row(plan, index, address_high, out);

    /* Walk the packets just written: one copy, or one or two fills. */
    at = 0ul;
    while (at < count) {
        op = out[at] & 0xfful;
        if (op == V9X_VI_SDMA_OP_CONST_FILL) {
            out[at + V9X_SDMA41_FILL_COUNT_AT] -= 1ul;
            at += V9X_VI_SDMA_FILL_DWORDS;
        } else if (op == V9X_VI_SDMA_OP_COPY) {
            out[at + V9X_SDMA41_COPY_COUNT_AT] -= 1ul;
            at += V9X_VI_SDMA_COPY_DWORDS;
        } else {
            /* vi_sdma.c emits nothing else from a plan. */
            return 0ul;
        }
    }

    return count;
}

void v9x_sdma41_wptr(v9x_u32 laps, v9x_u32 position, v9x_u32 *low,
                     v9x_u32 *high)
{
    v9x_u32 base;

    base = laps << V9X_SDMA41_LAP_SHIFT;
    *low = base + position * 4ul;
    *high = (laps >> V9X_SDMA41_LAP_HIGH_SHIFT) + (*low < base ? 1ul : 0ul);
}
