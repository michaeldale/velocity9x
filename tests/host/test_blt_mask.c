/*
 * The masked 32-bit fill (src\common\blt_mask.c): a depth-only or
 * stencil-only clear of a D24S8 cell, or a GL clear under a stencil
 * write mask. docs\plans\stencil-buffers.md, step 3.
 */
#include <stdio.h>

#include "velocity9x/blt_mask.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++failures; \
    } \
} while (0)

/* Four rows of five pixels: a 20-byte pitch with the fifth pixel the
 * padding a fill three wide must not reach. */
#define MASK_ROWS     4ul
#define MASK_COLUMNS  5ul
#define MASK_BACK     0x11223344ul

static v9x_u32 mask_cells[MASK_ROWS * MASK_COLUMNS];

static void mask_reset(void)
{
    v9x_u32 index;

    for (index = 0ul; index < MASK_ROWS * MASK_COLUMNS; ++index) {
        mask_cells[index] = MASK_BACK;
    }
}

/* Fill three by two at (1, 1), then hold every cell to `inside` within
 * the rectangle and to the background outside it. */
static void mask_check(v9x_u32 value, v9x_u32 mask, v9x_u32 inside)
{
    v9x_u32 row;
    v9x_u32 column;

    mask_reset();
    v9x_blt_fill_masked32((v9x_u8 *)&mask_cells[MASK_COLUMNS + 1ul],
                          (v9x_s32)(MASK_COLUMNS * 4ul), 3ul, 2ul, value,
                          mask);
    for (row = 0ul; row < MASK_ROWS; ++row) {
        for (column = 0ul; column < MASK_COLUMNS; ++column) {
            v9x_u32 want = (row >= 1ul && row < 3ul &&
                            column >= 1ul && column < 4ul)
                               ? inside : MASK_BACK;

            CHECK(mask_cells[row * MASK_COLUMNS + column] == want);
        }
    }
}

unsigned int v9x_run_blt_mask_tests(void)
{
    /* Depth alone, the 24 low bits. */
    mask_check(0xaabbccddul, 0x00fffffful, 0x11bbccddul);
    /* Stencil alone, the top byte. */
    mask_check(0xaabbccddul, 0xff000000ul, 0xaa223344ul);
    /* Both: the plain fill. */
    mask_check(0xaabbccddul, 0xfffffffful, 0xaabbccddul);
    /* A GL stencil write mask of 0x0f: four stencil bits only. */
    mask_check(0xaabbccddul, 0x0f000000ul, 0x1a223344ul);
    /* Nothing written for a zero mask or an empty rectangle. */
    mask_check(0xaabbccddul, 0ul, MASK_BACK);
    mask_reset();
    v9x_blt_fill_masked32((v9x_u8 *)mask_cells, 20l, 0ul, 4ul,
                          0xfffffffful, 0xfffffffful);
    v9x_blt_fill_masked32((v9x_u8 *)mask_cells, 20l, 5ul, 0ul,
                          0xfffffffful, 0xfffffffful);
    CHECK(mask_cells[0] == MASK_BACK);
    return failures;
}
