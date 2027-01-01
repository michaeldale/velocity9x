/*
 * Tests for which part of DirectDraw's own mapping is write-combined. The
 * rows are the HD 4600's as read on the i5-4570
 * (docs\probe\hd4600-lock-alias-2027-01-01\).
 */
#include <stdio.h>

#include "velocity9x/heap_alias.h"

static unsigned int alias_failures = 0u;

#define HACHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++alias_failures; \
    } \
} while (0)

static const struct v9x_heap_alias_row hd4600[4] = {
    { 0x000a0000ul, 0x83185000ul, 0x00010000ul },
    { 0x000b0000ul, 0x83195000ul, 0x00010000ul },
    { 0xf7800000ul, 0x831a5000ul, 0x00400000ul },   /* the registers */
    { 0xe0000000ul, 0x93782000ul, 0x10000000ul }
};

static void test_pick(void)
{
    struct v9x_heap_alias_row row = { 0xe0000000ul, 0x93782000ul,
                                      0x10000000ul };
    v9x_u32 linear = 1ul;
    v9x_u32 bytes = 1ul;

    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 4ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_TRUE);
    HACHECK(linear == 0x93782000ul && bytes == 0x10000000ul);
    /* A frame buffer part of the way into its range. */
    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 4ul, 0xe1000000ul, &linear,
                                &bytes) == V9X_TRUE);
    HACHECK(linear == 0x94782000ul && bytes == 0x0f000000ul);

    /* Mapped to the dummy page, no address, no row that holds it. */
    HACHECK(v9x_heap_alias_pick(2ul, hd4600, 4ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    HACHECK(linear == 0ul && bytes == 0ul);
    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 4ul, 0ul, &linear, &bytes) ==
            V9X_FALSE);
    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 4ul, 0xf0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 3ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    /* Not a record. */
    HACHECK(v9x_heap_alias_pick(1ul, hd4600, 17ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    HACHECK(v9x_heap_alias_pick(1ul, 0, 4ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);

    /* One process's arena, a part page, a range past 4 GiB. */
    row.linear = 0x00782000ul;
    HACHECK(v9x_heap_alias_pick(1ul, &row, 1ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    row.linear = 0x93782800ul;
    HACHECK(v9x_heap_alias_pick(1ul, &row, 1ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    row.linear = 0xf8000000ul;
    HACHECK(v9x_heap_alias_pick(1ul, &row, 1ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
    row.linear = 0x93782000ul;
    row.bytes = 0x00000800ul;
    HACHECK(v9x_heap_alias_pick(1ul, &row, 1ul, 0xe0000000ul, &linear,
                                &bytes) == V9X_FALSE);
}

static void test_due(void)
{
    struct v9x_heap_alias_state state = { 0ul, 0ul, 0ul, 0ul };

    HACHECK(v9x_heap_alias_due(&state, 0ul, 7ul, 50ul) == V9X_FALSE);
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0294ul, 7ul, 50ul) == V9X_TRUE);
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0294ul, 7ul, 1049ul) ==
            V9X_FALSE);
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0294ul, 7ul, 1050ul) ==
            V9X_TRUE);
    /* A new record, or the same one in the next program. */
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0438ul, 7ul, 1051ul) ==
            V9X_TRUE);
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0438ul, 8ul, 1052ul) ==
            V9X_TRUE);
    /* Across the tick count's wrap. */
    state.tick = 0xffffff00ul;
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0438ul, 8ul, 0x10ul) ==
            V9X_FALSE);
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0438ul, 8ul, 0x300ul) ==
            V9X_TRUE);
    state.off = 1ul;
    HACHECK(v9x_heap_alias_due(&state, 0x82ff0294ul, 9ul, 0x9000ul) ==
            V9X_FALSE);
}

unsigned int v9x_run_heap_alias_tests(void)
{
    alias_failures = 0u;
    test_pick();
    test_due();
    return alias_failures;
}
