/*
 * Source colour-keyed copies, pinned: the HAL's CPU path for DDBLT_KEYSRC
 * and DDBLT_KEYSRCOVERRIDE. Each depth skips exactly the key and copies
 * everything else, the bits a depth does not have play no part in the
 * match, and an overlapping copy within one surface lands as a plain
 * copy would, with the key applied to the source as it was before the
 * blit began.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/blt_key.h"

static unsigned int key_failures = 0u;

#define KEYCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++key_failures; \
    } \
} while (0)

/* 16 bpp: a 4x2 source with the key in two places onto a filled target. */
static void test_16bpp_skips_the_key(void)
{
    v9x_u16 source[8] = {
        0x1111u, 0xF81Fu, 0x2222u, 0x3333u,
        0xF81Fu, 0x4444u, 0x5555u, 0x6666u
    };
    v9x_u16 target[8];
    unsigned int i;

    for (i = 0u; i < 8u; ++i) {
        target[i] = 0xAAAAu;
    }
    v9x_blt_key_copy((v9x_u8 *)target, 8, (const v9x_u8 *)source, 8,
                     4ul, 2ul, 2ul, 0x0000F81Ful);
    KEYCHECK(target[0] == 0x1111u);
    KEYCHECK(target[1] == 0xAAAAu);
    KEYCHECK(target[2] == 0x2222u);
    KEYCHECK(target[3] == 0x3333u);
    KEYCHECK(target[4] == 0xAAAAu);
    KEYCHECK(target[5] == 0x4444u);
    KEYCHECK(target[6] == 0x5555u);
    KEYCHECK(target[7] == 0x6666u);
}

/* The key's bits above the depth are ignored: DirectDraw hands the key
 * as a DWORD, and a game that set 0xFFFF0000 | colour still means colour. */
static void test_key_masked_to_the_depth(void)
{
    v9x_u8 source[4] = { 0x10u, 0x20u, 0x30u, 0x20u };
    v9x_u8 target[4] = { 0u, 0u, 0u, 0u };

    v9x_blt_key_copy(target, 4, source, 4, 4ul, 1ul, 1ul, 0xFFFFFF20ul);
    KEYCHECK(target[0] == 0x10u);
    KEYCHECK(target[1] == 0x00u);
    KEYCHECK(target[2] == 0x30u);
    KEYCHECK(target[3] == 0x00u);
}

/* 24 bpp compares three bytes, little-endian, and nothing past them. */
static void test_24bpp(void)
{
    v9x_u8 source[9] = {
        0x01u, 0x02u, 0x03u,
        0xFFu, 0x00u, 0xFFu,
        0x04u, 0x05u, 0x06u
    };
    v9x_u8 target[9];

    memset(target, 0x77, sizeof(target));
    v9x_blt_key_copy(target, 9, source, 9, 3ul, 1ul, 3ul, 0x00FF00FFul);
    KEYCHECK(target[0] == 0x01u && target[1] == 0x02u && target[2] == 0x03u);
    KEYCHECK(target[3] == 0x77u && target[4] == 0x77u && target[5] == 0x77u);
    KEYCHECK(target[6] == 0x04u && target[7] == 0x05u && target[8] == 0x06u);
}

/* 32 bpp compares the whole DWORD. */
static void test_32bpp(void)
{
    v9x_u32 source[3] = { 0x00112233ul, 0x00FF00FFul, 0xFFFF00FFul };
    v9x_u32 target[3] = { 0ul, 0ul, 0ul };

    v9x_blt_key_copy((v9x_u8 *)target, 12, (const v9x_u8 *)source, 12,
                     3ul, 1ul, 4ul, 0x00FF00FFul);
    KEYCHECK(target[0] == 0x00112233ul);
    KEYCHECK(target[1] == 0ul);
    KEYCHECK(target[2] == 0xFFFF00FFul);
}

/* Pitches wider than the rectangle: the bytes between rows are untouched. */
static void test_pitch_gap_untouched(void)
{
    v9x_u16 source[6] = { 1u, 2u, 0x55u, 3u, 4u, 0x55u };
    v9x_u16 target[6] = { 9u, 9u, 9u, 9u, 9u, 9u };

    v9x_blt_key_copy((v9x_u8 *)target, 6, (const v9x_u8 *)source, 6,
                     2ul, 2ul, 2ul, 0x7777ul);
    KEYCHECK(target[0] == 1u && target[1] == 2u && target[2] == 9u);
    KEYCHECK(target[3] == 3u && target[4] == 4u && target[5] == 9u);
}

/*
 * Overlap, one row moving right by one pixel inside the same buffer. A
 * left-to-right loop would read pixels it had already written. The result
 * must be the source as it stood before the blit, keyed.
 */
static void test_overlap_right(void)
{
    v9x_u16 row[6] = { 1u, 2u, 0x7Fu, 4u, 5u, 6u };

    v9x_blt_key_copy((v9x_u8 *)(row + 1), 12, (const v9x_u8 *)row, 12,
                     4ul, 1ul, 2ul, 0x7Ful);
    KEYCHECK(row[0] == 1u);
    KEYCHECK(row[1] == 1u);
    KEYCHECK(row[2] == 2u);
    KEYCHECK(row[3] == 4u);     /* the key at source [2]: target [3] kept */
    KEYCHECK(row[4] == 4u);
    KEYCHECK(row[5] == 6u);
}

/* Overlap, two rows moving down by one row: bottom row first. */
static void test_overlap_down(void)
{
    v9x_u16 buf[6] = { 1u, 2u, 3u, 0x7Fu, 5u, 6u };

    v9x_blt_key_copy((v9x_u8 *)(buf + 2), 4, (const v9x_u8 *)buf, 4,
                     2ul, 2ul, 2ul, 0x7Ful);
    KEYCHECK(buf[0] == 1u && buf[1] == 2u);
    KEYCHECK(buf[2] == 1u && buf[3] == 2u);
    KEYCHECK(buf[4] == 3u);
    KEYCHECK(buf[5] == 6u);     /* the key at source [3]: target [5] kept */
}

/* Nothing to do is not an error and touches nothing. */
static void test_empty(void)
{
    v9x_u16 source[1] = { 1u };
    v9x_u16 target[1] = { 2u };

    v9x_blt_key_copy((v9x_u8 *)target, 2, (const v9x_u8 *)source, 2,
                     0ul, 1ul, 2ul, 0ul);
    v9x_blt_key_copy((v9x_u8 *)target, 2, (const v9x_u8 *)source, 2,
                     1ul, 0ul, 2ul, 0ul);
    KEYCHECK(target[0] == 2u);
}

unsigned int v9x_run_blt_key_tests(void)
{
    key_failures = 0u;
    test_16bpp_skips_the_key();
    test_key_masked_to_the_depth();
    test_24bpp();
    test_32bpp();
    test_pitch_gap_untouched();
    test_overlap_right();
    test_overlap_down();
    test_empty();
    return key_failures;
}
