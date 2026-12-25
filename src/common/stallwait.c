/*
 * When a wait on a progress counter has stalled. See
 * include\velocity9x\stallwait.h for the case it was written for.
 */
#include "velocity9x/stallwait.h"

void v9x_stall_wait_begin(struct v9x_stall_wait *state, v9x_u32 value,
                          v9x_u32 budget)
{
    if (state == 0) {
        return;
    }

    state->value = value;
    state->budget = budget;
    state->left = budget;
}

int v9x_stall_wait_go_on(struct v9x_stall_wait *state, v9x_u32 value)
{
    if (state == 0) {
        return 0;
    }

    /* Any change is progress, a smaller value too: the counters wrap. */
    if (value != state->value) {
        state->value = value;
        state->left = state->budget;
        return 1;
    }

    if (state->left == (v9x_u32)0ul) {
        return 0;
    }
    --state->left;
    return state->left != (v9x_u32)0ul;
}
