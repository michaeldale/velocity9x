/*
 * GFX9's SW_4KB_S layout (gfx9_standard.c), against a second port of
 * Mesa's addrlib (MIT, Copyright 2007-2026 Advanced Micro Devices, Inc.):
 * Gfx9Lib::HwlComputeSurfaceAddrFromCoordTiled for a thin standard mode
 * without XOR, which builds the offset from
 * Lib::ComputeSurface2DMicroBlockOffset and Morton generation rather than
 * from the equation gfx9_standard.c follows. The two must agree for every
 * element of a chain's blocks at each element size. The chains' level
 * offsets are worked by hand from HwlComputeSurfaceInfoTiled,
 * GetMipChainInfo and GetMipStartPos.
 *
 * Both are readings of the same source. Whether the sampler reads BC this
 * way is M-VEYK4N's to say (V9XD32 T19's Dxt rows), not this test's.
 */
#include <stdio.h>

#include "velocity9x/gfx9_standard.h"

static unsigned int standard_failures = 0u;

#define SCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++standard_failures; \
    } \
} while (0)

/* addrcommon.h MortonGen2d: y's bits on even positions, x's on odd. */
static v9x_u32 standard_morton(v9x_u32 x, v9x_u32 y, v9x_u32 num)
{
    v9x_u32 mort = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < num; ++i) {
        mort |= ((y >> i) & 1ul) << (2ul * i);
        mort |= ((x >> i) & 1ul) << (2ul * i + 1ul);
    }
    return mort;
}

/* Lib::ComputeSurface2DMicroBlockOffset's standard branch. */
static v9x_u32 standard_micro(v9x_u32 bytes_log2, v9x_u32 x, v9x_u32 y)
{
    v9x_u32 x_bits = x << bytes_log2;
    v9x_u32 offset = (x_bits & 0xful) | ((y & 0x3ul) << 4);

    if (bytes_log2 < 3ul) {
        offset |= (y & 0x4ul) << 4;
        if (bytes_log2 == 0ul) {
            offset |= (y & 0x8ul) << 4;
        } else {
            offset |= (x_bits & 0x10ul) << 3;
        }
    } else {
        offset |= (x_bits & 0x30ul) << 2;
    }
    return offset;
}

/* Lib::Block256_2d: the 256-byte micro block in elements. */
static const v9x_u32 standard_micro_w[5] = { 16ul, 16ul, 8ul, 8ul, 4ul };
static const v9x_u32 standard_micro_h[5] = { 16ul, 8ul, 8ul, 4ul, 4ul };

/* HwlComputeSurfaceAddrFromCoordTiled's thin non-Z branch, one sample,
 * no XOR, at a level's own coordinates from its start. */
static v9x_u32 standard_reference(v9x_u32 bytes_log2, v9x_u32 chain_pitch,
                                  v9x_u32 block_width, v9x_u32 block_height,
                                  v9x_u32 x, v9x_u32 y)
{
    v9x_u32 offset = standard_micro(bytes_log2, x, y);
    v9x_u32 index;

    offset |= standard_morton(x / standard_micro_w[bytes_log2],
                              y / standard_micro_h[bytes_log2], 12ul) << 8;
    offset %= V9X_GFX9_STANDARD_BLOCK_BYTES;
    index = (y / block_height) * (chain_pitch / block_width) +
            x / block_width;
    return offset | (index << 12);
}

static void test_standard_blocks(void)
{
    static const v9x_u32 width[5] = { 64ul, 64ul, 32ul, 32ul, 16ul };
    static const v9x_u32 height[5] = { 64ul, 32ul, 32ul, 16ul, 16ul };
    v9x_u32 w = 0ul;
    v9x_u32 h = 0ul;
    v9x_u32 log2;

    for (log2 = 0ul; log2 < 5ul; ++log2) {
        SCHECK(v9x_gfx9_standard_block(log2, &w, &h) == V9X_TRUE &&
               w == width[log2] && h == height[log2]);
    }
    SCHECK(v9x_gfx9_standard_block(5ul, &w, &h) == V9X_FALSE);
}

/* Every element of a three-block-wide, two-block-tall span, each size. */
static void test_standard_against_reference(void)
{
    v9x_u32 log2;

    for (log2 = 0ul; log2 < 5ul; ++log2) {
        v9x_u32 bw = 0ul;
        v9x_u32 bh = 0ul;
        v9x_u32 pitch;
        v9x_u32 x;
        v9x_u32 y;
        unsigned int mismatches = 0u;

        (void)v9x_gfx9_standard_block(log2, &bw, &bh);
        pitch = bw * 3ul;
        for (y = 0ul; y < bh * 2ul; ++y) {
            for (x = 0ul; x < pitch; ++x) {
                if (v9x_gfx9_standard_offset(log2, pitch, x, y) !=
                    standard_reference(log2, pitch, bw, bh, x, y)) {
                    ++mismatches;
                }
            }
        }
        SCHECK(bw != 0ul && mismatches == 0u);
    }
}

/* A few offsets by hand from the 8-byte table: bit 3 x0, 4 y0, 5 y1,
 * 6 x1, 7 x2, then 8 y2, 9 x3, 10 y3, 11 x4. */
static void test_standard_pinned(void)
{
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 1ul, 0ul) == 8ul);
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 0ul, 1ul) == 16ul);
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 2ul, 0ul) == 64ul);
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 0ul, 4ul) == 256ul);
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 8ul, 0ul) == 512ul);
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 16ul, 0ul) == 2048ul);
    /* The next block down, a 32-wide chain one block across. */
    SCHECK(v9x_gfx9_standard_offset(3ul, 32ul, 0ul, 16ul) == 4096ul);
    /* 16-byte: 4 y0, 5 y1, 6 x0, 7 x1, 8 y2, 9 x2, 10 y3, 11 x3. */
    SCHECK(v9x_gfx9_standard_offset(4ul, 16ul, 1ul, 0ul) == 64ul);
    SCHECK(v9x_gfx9_standard_offset(4ul, 16ul, 0ul, 1ul) == 16ul);
    SCHECK(v9x_gfx9_standard_offset(4ul, 16ul, 4ul, 0ul) == 512ul);
}

static void test_standard_chains(void)
{
    v9x_u32 offsets[V9X_GFX9_STANDARD_LEVELS_MAX];
    v9x_u32 pitch = 0ul;
    v9x_u32 field = 0ul;
    v9x_u32 slice = 0ul;

    /* One level, BC1-sized elements, 40 x 20: a 64 x 32 surface. */
    SCHECK(v9x_gfx9_standard_chain(3ul, 40ul, 20ul, 1ul, offsets, &pitch,
                                   &field, &slice) == V9X_TRUE);
    SCHECK(offsets[0] == 0ul && pitch == 64ul && field == 64ul &&
           slice == 64ul * 32ul * 8ul);

    /* 256 x 256 DXT1 (64 x 64 blocks), nine levels. Level 2 (16 x 16)
     * is the first in the 16 x 16 tail; Y-major (2 x 4 blocks), so level
     * 1 sits right of level 0 and the chain is 64 + 32 wide; the tail at
     * block (2, 2) of three across, its levels at 2048, 1536, ... 256. */
    SCHECK(v9x_gfx9_standard_chain(3ul, 64ul, 64ul, 9ul, offsets, &pitch,
                                   &field, &slice) == V9X_TRUE);
    SCHECK(pitch == 96ul && field == 96ul && slice == 96ul * 64ul * 8ul);
    SCHECK(offsets[0] == 0ul && offsets[1] == 2ul * 4096ul);
    SCHECK(offsets[2] == 8ul * 4096ul + 2048ul &&
           offsets[3] == 8ul * 4096ul + 1536ul &&
           offsets[4] == 8ul * 4096ul + 1280ul &&
           offsets[5] == 8ul * 4096ul + 1024ul &&
           offsets[6] == 8ul * 4096ul + 768ul &&
           offsets[7] == 8ul * 4096ul + 512ul &&
           offsets[8] == 8ul * 4096ul + 256ul);

    /* 16 x 16 DXT1 (4 x 4 blocks), five levels: the whole chain in the
     * tail of one block, the T# pitch field its height. */
    SCHECK(v9x_gfx9_standard_chain(3ul, 4ul, 4ul, 5ul, offsets, &pitch,
                                   &field, &slice) == V9X_TRUE);
    SCHECK(pitch == 32ul && field == 16ul && slice == 4096ul);
    SCHECK(offsets[0] == 2048ul && offsets[1] == 1536ul &&
           offsets[2] == 1280ul && offsets[3] == 1024ul &&
           offsets[4] == 768ul);

    /* 64 x 64 DXT5 (16 x 16 blocks of 16 bytes), seven levels: X-major
     * (1 x 1 block), level 1 the first in the 8 x 16 tail, one block
     * below level 0; the chain two blocks tall. */
    SCHECK(v9x_gfx9_standard_chain(4ul, 16ul, 16ul, 7ul, offsets, &pitch,
                                   &field, &slice) == V9X_TRUE);
    SCHECK(pitch == 16ul && field == 32ul && slice == 16ul * 32ul * 16ul);
    SCHECK(offsets[0] == 0ul && offsets[1] == 4096ul + 2048ul &&
           offsets[2] == 4096ul + 1536ul && offsets[6] == 4096ul + 512ul);

    /* 32 x 128 elements of 8 bytes, eight levels: Y-major (1 x 8
     * blocks) with level 1 one block wide and the tail three levels on,
     * so addrlib widens the chain by two blocks; levels at blocks (1, 0),
     * (1, 4), and the tail at (2, 4). */
    SCHECK(v9x_gfx9_standard_chain(3ul, 32ul, 128ul, 8ul, offsets, &pitch,
                                   &field, &slice) == V9X_TRUE);
    SCHECK(pitch == 96ul && field == 96ul && slice == 96ul * 128ul * 8ul);
    SCHECK(offsets[1] == 4096ul && offsets[2] == 13ul * 4096ul &&
           offsets[3] == 14ul * 4096ul + 2048ul);

    SCHECK(v9x_gfx9_standard_chain(3ul, 0ul, 4ul, 1ul, offsets, &pitch,
                                   &field, &slice) == V9X_FALSE);
    SCHECK(v9x_gfx9_standard_chain(3ul, 4ul, 4ul, 0ul, offsets, &pitch,
                                   &field, &slice) == V9X_FALSE);
    SCHECK(v9x_gfx9_standard_chain(5ul, 4ul, 4ul, 1ul, offsets, &pitch,
                                   &field, &slice) == V9X_FALSE);
}

unsigned int v9x_run_gfx9_standard_tests(void)
{
    test_standard_blocks();
    test_standard_against_reference();
    test_standard_pinned();
    test_standard_chains();
    if (standard_failures == 0u) {
        printf("gfx9_standard: all tests passed\n");
    }
    return standard_failures;
}
