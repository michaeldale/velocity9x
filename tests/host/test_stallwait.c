/*
 * Tests for the stalled-wait rule (src\common\stallwait.c): a counter that
 * moves is waited for however long the whole takes, and one that stops is
 * given up after the budget, no sooner and no later.
 */
#include <stdio.h>

#include "velocity9x/stallwait.h"

static unsigned int stallwait_failures = 0u;

#define SWCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++stallwait_failures; \
    } \
} while (0)

/* Reads of an unchanged value until the wait ends. */
static v9x_u32 reads_until_stalled(struct v9x_stall_wait *state,
                                   v9x_u32 value)
{
    v9x_u32 reads = 1ul;

    while (reads < 1000ul && v9x_stall_wait_go_on(state, value)) {
        ++reads;
    }
    return reads;
}

static void test_a_still_counter_ends_at_the_budget(void)
{
    struct v9x_stall_wait state;

    v9x_stall_wait_begin(&state, 7ul, 16ul);
    SWCHECK(reads_until_stalled(&state, 7ul) == 16ul);
    SWCHECK(!v9x_stall_wait_go_on(&state, 7ul));
}

/* The R3E's case: 64 batches, each most of a budget long. */
static void test_a_moving_counter_is_waited_for(void)
{
    struct v9x_stall_wait state;
    v9x_u32 fence;
    v9x_u32 read;
    int going = 1;

    v9x_stall_wait_begin(&state, 0ul, 16ul);
    for (fence = 1ul; fence <= 64ul; ++fence) {
        for (read = 0ul; read < 15ul; ++read) {
            going = going && v9x_stall_wait_go_on(&state, fence);
        }
    }
    SWCHECK(going);
    /* And once it stops, the budget again. */
    SWCHECK(reads_until_stalled(&state, 65ul) == 17ul);
}

static void test_a_wrap_is_progress(void)
{
    struct v9x_stall_wait state;

    v9x_stall_wait_begin(&state, 0xfffffffful, 2ul);
    SWCHECK(v9x_stall_wait_go_on(&state, 0xfffffffful));
    SWCHECK(v9x_stall_wait_go_on(&state, 0ul));
    SWCHECK(v9x_stall_wait_go_on(&state, 0ul));
    SWCHECK(!v9x_stall_wait_go_on(&state, 0ul));
}

static void test_no_budget_and_null_end_at_once(void)
{
    struct v9x_stall_wait state;

    v9x_stall_wait_begin(&state, 1ul, 0ul);
    SWCHECK(!v9x_stall_wait_go_on(&state, 1ul));
    v9x_stall_wait_begin(0, 1ul, 1ul);
    SWCHECK(!v9x_stall_wait_go_on(0, 1ul));
}

unsigned int v9x_run_stallwait_tests(void)
{
    test_a_still_counter_ends_at_the_budget();
    test_a_moving_counter_is_waited_for();
    test_a_wrap_is_progress();
    test_no_budget_and_null_end_at_once();
    return stallwait_failures;
}
