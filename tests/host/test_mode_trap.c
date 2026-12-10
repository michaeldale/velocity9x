/*
 * Tests for the 16-colour trap repair decision (velocity9x\mode_trap.h).
 *
 * The properties worth a table: a repair only after the driver's own Enable
 * failed, never over a 4 bpp the user chose while the driver worked, never
 * without a mode the driver has enabled before, and never for ever.
 */
#include <stdio.h>

#include "velocity9x/mode_trap.h"

static unsigned int trap_failures = 0u;

#define TRAPCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++trap_failures; \
    } \
} while (0)

/* M-08VNTK boot 11-12: the driver refused, Windows stored 4 bpp. */
static void test_trapped_after_a_failed_enable_is_repaired(void)
{
    TRAPCHECK(v9x_mode_trap_decide(4u, 0u, 0u, 1u) == V9X_MODE_TRAP_REPAIR);
    TRAPCHECK(v9x_mode_trap_decide(4u, 0u, 2u, 1u) == V9X_MODE_TRAP_REPAIR);
}

/* The driver enabled last time: 4 bpp is someone's choice. */
static void test_user_choice_is_left_alone(void)
{
    TRAPCHECK(v9x_mode_trap_decide(4u, 1u, 0u, 1u) == V9X_MODE_TRAP_NONE);
}

/* Nothing the driver ever enabled to go back to. */
static void test_no_target_no_repair(void)
{
    TRAPCHECK(v9x_mode_trap_decide(4u, 0u, 0u, 0u) == V9X_MODE_TRAP_NONE);
}

/* Not trapped: any other depth, or none recorded. */
static void test_other_depths_are_not_the_trap(void)
{
    TRAPCHECK(v9x_mode_trap_decide(16u, 0u, 0u, 1u) == V9X_MODE_TRAP_NONE);
    TRAPCHECK(v9x_mode_trap_decide(8u, 0u, 0u, 1u) == V9X_MODE_TRAP_NONE);
    TRAPCHECK(v9x_mode_trap_decide(0u, 0u, 0u, 1u) == V9X_MODE_TRAP_NONE);
}

/* Repairs stop at the limit, and a working Enable resets the count. */
static void test_repairs_are_bounded(void)
{
    TRAPCHECK(v9x_mode_trap_decide(4u, 0u, V9X_MODE_TRAP_REPAIR_LIMIT, 1u) ==
              V9X_MODE_TRAP_GIVE_UP);
    TRAPCHECK(v9x_mode_trap_decide(4u, 0u, 0xffffu, 1u) ==
              V9X_MODE_TRAP_GIVE_UP);
    TRAPCHECK(v9x_mode_trap_decide(16u, 1u, 2u, 1u) == V9X_MODE_TRAP_CLEAR);
    TRAPCHECK(v9x_mode_trap_decide(4u, 1u, 2u, 1u) == V9X_MODE_TRAP_CLEAR);
    TRAPCHECK(v9x_mode_trap_decide(16u, 1u, 0u, 1u) == V9X_MODE_TRAP_NONE);
}

unsigned int v9x_run_mode_trap_tests(void)
{
    test_trapped_after_a_failed_enable_is_repaired();
    test_user_choice_is_left_alone();
    test_no_target_no_repair();
    test_other_depths_are_not_the_trap();
    test_repairs_are_bounded();
    return trap_failures;
}
