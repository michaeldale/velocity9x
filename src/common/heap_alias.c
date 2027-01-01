/*
 * Which part of DirectDraw's own mapping to write-combine, and when to ask.
 * Pure policy: see include\velocity9x\heap_alias.h.
 */
#include "velocity9x/heap_alias.h"

#define V9X_HEAP_ALIAS_PAGE ((v9x_u32)0x00001000ul)

v9x_u16 v9x_heap_alias_pick(v9x_u32 flags,
                            const struct v9x_heap_alias_row *rows,
                            v9x_u32 count, v9x_u32 physical,
                            v9x_u32 *linear, v9x_u32 *bytes)
{
    v9x_u32 index;

    *linear = 0ul;
    *bytes = 0ul;
    /* A screen in system memory has no physical address here (dd16.c). */
    if ((flags & V9X_HEAP_ALIAS_REAL) == 0ul || rows == 0 ||
        count > V9X_HEAP_ALIAS_ROWS_MAX || physical == 0ul) {
        return V9X_FALSE;
    }

    for (index = 0ul; index < count; ++index) {
        const struct v9x_heap_alias_row *row = &rows[index];
        v9x_u32 into = physical - row->physical;
        v9x_u32 left;

        if (physical < row->physical || into >= row->bytes) {
            continue;
        }
        left = (row->bytes - into) & ~(V9X_HEAP_ALIAS_PAGE - 1ul);
        if (left == 0ul || row->linear < V9X_HEAP_ALIAS_FLOOR ||
            ((row->linear + into) & (V9X_HEAP_ALIAS_PAGE - 1ul)) != 0ul ||
            row->linear + into < row->linear ||
            row->linear + into + left < row->linear) {
            return V9X_FALSE;
        }
        *linear = row->linear + into;
        *bytes = left;
        return V9X_TRUE;
    }
    return V9X_FALSE;
}

v9x_u16 v9x_heap_alias_due(struct v9x_heap_alias_state *state,
                           v9x_u32 record, v9x_u32 process, v9x_u32 tick)
{
    if (state->off != 0ul || record == 0ul) {
        return V9X_FALSE;
    }
    /* The difference, so the count's wrap after 49 days is one interval. */
    if (state->record == record && state->process == process &&
        tick - state->tick < V9X_HEAP_ALIAS_RECHECK_MS) {
        return V9X_FALSE;
    }
    state->record = record;
    state->process = process;
    state->tick = tick;
    return V9X_TRUE;
}
