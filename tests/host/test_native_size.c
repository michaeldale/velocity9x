/*
 * Tests for the first-logon switch to the display's own size
 * (velocity9x\native_size.h).
 *
 * The properties worth a table: only a fresh install is switched, only
 * once, only to a size a published row offers, and an install that was
 * in use before keeps its mode.
 */
#include <stdio.h>

#include "velocity9x/native_size.h"

static unsigned int native_failures = 0u;

#define NATIVECHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++native_failures; \
    } \
} while (0)

/* The HD 4200 after a fresh install: 1024x768 by default, 1366x768 by
 * route P. */
static void test_fresh_install_switches(void)
{
    NATIVECHECK(v9x_native_size_decide(0u, 1u, 1u, 0u) == V9X_NATIVE_SWITCH);
}

/* Once decided, never again: the user's own later choice stands. */
static void test_decided_is_final(void)
{
    NATIVECHECK(v9x_native_size_decide(1u, 1u, 1u, 0u) == V9X_NATIVE_NONE);
    NATIVECHECK(v9x_native_size_decide(1u, 0u, 1u, 0u) == V9X_NATIVE_NONE);
}

/* A machine updated to this build keeps the mode its owner set. */
static void test_existing_install_is_only_marked(void)
{
    NATIVECHECK(v9x_native_size_decide(0u, 0u, 1u, 0u) ==
                V9X_NATIVE_MARK_EXISTING);
}

/* The X600's 1920x1200 monitor: nothing offers it. */
static void test_unoffered_size_is_only_marked(void)
{
    NATIVECHECK(v9x_native_size_decide(0u, 1u, 0u, 0u) ==
                V9X_NATIVE_MARK_UNOFFERED);
}

static void test_already_at_size_is_only_marked(void)
{
    NATIVECHECK(v9x_native_size_decide(0u, 1u, 1u, 1u) ==
                V9X_NATIVE_MARK_ALREADY);
}

static void test_depth_choice(void)
{
    /* The current depth when the size has it. */
    NATIVECHECK(v9x_native_size_depth(32u, 1u, 1u, 1u) == 32u);
    NATIVECHECK(v9x_native_size_depth(8u, 1u, 1u, 1u) == 8u);
    /* Else 16, else 32, else 8. */
    NATIVECHECK(v9x_native_size_depth(32u, 1u, 1u, 0u) == 16u);
    NATIVECHECK(v9x_native_size_depth(24u, 0u, 0u, 1u) == 32u);
    NATIVECHECK(v9x_native_size_depth(16u, 1u, 0u, 0u) == 8u);
    /* Nothing at that size, and vga.drv's 4 bpp never kept. */
    NATIVECHECK(v9x_native_size_depth(16u, 0u, 0u, 0u) == 0u);
    NATIVECHECK(v9x_native_size_depth(4u, 1u, 1u, 1u) == 16u);
}

unsigned int v9x_run_native_size_tests(void)
{
    test_fresh_install_switches();
    test_decided_is_final();
    test_existing_install_is_only_marked();
    test_unoffered_size_is_only_marked();
    test_already_at_size_is_only_marked();
    test_depth_choice();
    return native_failures;
}
