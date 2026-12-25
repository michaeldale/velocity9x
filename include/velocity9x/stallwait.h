/*
 * When a wait on a progress counter has stalled: the decision half.
 *
 * A bounded wait for the GPU's last fence cannot tell a stopped engine from
 * a slow one. The R3E (2 compute units) was given up with the fence 2 and 7
 * batches short of the last; waited for, the same draws finish (docs\
 * decisions\2026-12-26-mullins-hardware-vertices.md). So the budget is for
 * the time without movement: any change of the counter starts it again.
 * The wait still ends, because what is queued is finite.
 *
 * No I/O, no registers, no OS; tests\host\test_stallwait.c.
 */
#ifndef VELOCITY9X_STALLWAIT_H
#define VELOCITY9X_STALLWAIT_H

#include "velocity9x/types.h"

struct v9x_stall_wait {
    v9x_u32 value;      /* the counter as last read                 */
    v9x_u32 budget;     /* reads allowed without a change           */
    v9x_u32 left;       /* of them, those not yet spent             */
};

void v9x_stall_wait_begin(struct v9x_stall_wait *state, v9x_u32 value,
                          v9x_u32 budget);

/* The counter read again, the wait's condition not met: non-zero to go on,
 * zero once budget reads in a row have seen no change. */
int v9x_stall_wait_go_on(struct v9x_stall_wait *state, v9x_u32 value);

#endif
