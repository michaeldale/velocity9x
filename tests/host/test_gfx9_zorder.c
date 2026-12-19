/*
 * GFX9's SW_4KB_Z layout (gfx9_zorder.c), against a second port of
 * Mesa's addrlib (MIT, Copyright 2007-2026 Advanced Micro Devices, Inc.):
 * Gfx9Lib::HwlComputeSurfaceAddrFromCoordTiled for a thin Z-order mode
 * without XOR, which builds the offset by Morton generation rather than
 * from the equation table gfx9_zorder.c follows. The two routes must agree
 * for every element of surfaces at each element size; a few offsets are
 * also pinned by hand from the bit order.
 *
 * Both are readings of the same source. Whether the DB lays depth out
 * this way is the HAL's check on M-VEYK4N (eng_soc15.c), not this test.
 */
#include <stdio.h>

#include "velocity9x/gfx9_zorder.h"

static unsigned int zorder_failures = 0u;

#define ZCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++zorder_failures; \
    } \
} while (0)

/* addrcommon.h MortonGen2d: y's bits on even positions, x's on odd. */
static v9x_u32 zorder_morton(v9x_u32 x, v9x_u32 y, v9x_u32 num)
{
    v9x_u32 mort = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < num; ++i) {
        mort |= ((y >> i) & 1ul) << (2ul * i);
        mort |= ((x >> i) & 1ul) << (2ul * i + 1ul);
    }
    return mort;
}

/* HwlComputeSurfaceAddrFromCoordTiled's thin Z-order branch, one sample,
 * one slice, one level, no XOR: the block offset, then the row-major
 * macro block index. */
static v9x_u32 zorder_reference(v9x_u32 bytes_log2, v9x_u32 pitch,
                                v9x_u32 block_width, v9x_u32 block_height,
                                v9x_u32 x, v9x_u32 y)
{
    v9x_u32 offset;
    v9x_u32 index;

    if (bytes_log2 == 0ul || bytes_log2 == 2ul) {
        v9x_u32 low_bits = 6ul - bytes_log2;
        v9x_u32 mort_bits = low_bits / 2ul;

        offset = zorder_morton(y, x, mort_bits) |
                 (zorder_morton(x >> mort_bits, y >> mort_bits, 9ul)
                  << low_bits);
    } else {
        offset = zorder_morton(y, x, 13ul);
    }
    offset <<= bytes_log2;
    offset %= V9X_GFX9_ZORDER_BLOCK_BYTES;
    index = (y / block_height) * (pitch / block_width) + x / block_width;
    return offset | (index << 12);
}

static void test_zorder_blocks(void)
{
    v9x_u32 w = 0ul;
    v9x_u32 h = 0ul;

    ZCHECK(v9x_gfx9_zorder_block(0ul, &w, &h) == V9X_TRUE && w == 64ul &&
           h == 64ul);
    ZCHECK(v9x_gfx9_zorder_block(1ul, &w, &h) == V9X_TRUE && w == 64ul &&
           h == 32ul);
    ZCHECK(v9x_gfx9_zorder_block(2ul, &w, &h) == V9X_TRUE && w == 32ul &&
           h == 32ul);
    ZCHECK(v9x_gfx9_zorder_block(3ul, &w, &h) == V9X_TRUE && w == 32ul &&
           h == 16ul);
    ZCHECK(v9x_gfx9_zorder_block(4ul, &w, &h) == V9X_FALSE);
}

static void test_zorder_surface(void)
{
    v9x_u32 pitch = 0ul;
    v9x_u32 height = 0ul;
    v9x_u32 bytes = 0ul;

    /* The HAL's 64x16 check target: Z16 one 64x32 block, Z24 (32-bit
     * cells) two 32x32 blocks side by side. */
    ZCHECK(v9x_gfx9_zorder_surface(1ul, 64ul, 16ul, &pitch, &height,
                                   &bytes) == V9X_TRUE);
    ZCHECK(pitch == 64ul && height == 32ul && bytes == 4096ul);
    ZCHECK(v9x_gfx9_zorder_surface(2ul, 64ul, 16ul, &pitch, &height,
                                   &bytes) == V9X_TRUE);
    ZCHECK(pitch == 64ul && height == 32ul && bytes == 8192ul);
    /* 1024x768 Z16: 16 x 24 blocks. 800x600 Z32: 25 x 19 blocks. */
    ZCHECK(v9x_gfx9_zorder_surface(1ul, 1024ul, 768ul, &pitch, &height,
                                   &bytes) == V9X_TRUE);
    ZCHECK(pitch == 1024ul && height == 768ul && bytes == 384ul * 4096ul);
    ZCHECK(v9x_gfx9_zorder_surface(2ul, 800ul, 600ul, &pitch, &height,
                                   &bytes) == V9X_TRUE);
    ZCHECK(pitch == 800ul && height == 608ul && bytes == 475ul * 4096ul);
    ZCHECK(v9x_gfx9_zorder_surface(1ul, 0ul, 16ul, &pitch, &height,
                                   &bytes) == V9X_FALSE);
    ZCHECK(v9x_gfx9_zorder_surface(1ul, 16385ul, 16ul, &pitch, &height,
                                   &bytes) == V9X_FALSE);
    ZCHECK(v9x_gfx9_zorder_surface(5ul, 64ul, 16ul, &pitch, &height,
                                   &bytes) == V9X_FALSE);
}

/* Z16 by hand: byte bit 1 x0, 2 y0, 3 x1, 4 y1, 5 x2, 6 y2, 7 x3, 8 y3,
 * 9 x4, 10 y4, 11 x5. */
static void test_zorder_pinned(void)
{
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 0ul, 0ul) == 0ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 1ul, 0ul) == 2ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 0ul, 1ul) == 4ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 2ul, 0ul) == 8ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 0ul, 4ul) == 64ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 32ul, 0ul) == 2048ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 0ul, 16ul) == 1024ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 64ul, 63ul, 31ul) == 4094ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 128ul, 64ul, 0ul) == 4096ul);
    ZCHECK(v9x_gfx9_zorder_offset(1ul, 128ul, 0ul, 32ul) == 8192ul);
    /* 32-bit cells: bit 2 x0, 3 y0, 4 x1, 5 y1, 6 y2, 7 x2, 8 y3, 9 x3,
     * 10 y4, 11 x4. */
    ZCHECK(v9x_gfx9_zorder_offset(2ul, 64ul, 1ul, 0ul) == 4ul);
    ZCHECK(v9x_gfx9_zorder_offset(2ul, 64ul, 0ul, 4ul) == 64ul);
    ZCHECK(v9x_gfx9_zorder_offset(2ul, 64ul, 4ul, 0ul) == 128ul);
    ZCHECK(v9x_gfx9_zorder_offset(2ul, 64ul, 32ul, 0ul) == 4096ul);
}

/* Every element of a three-by-two-block surface at each size, both
 * routes. */
static void test_zorder_against_morton(void)
{
    v9x_u32 bytes_log2;
    v9x_u32 w;
    v9x_u32 h;
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 pitch;
    v9x_u32 height;
    v9x_u32 bytes;
    unsigned int mismatches;

    for (bytes_log2 = 0ul; bytes_log2 < 4ul; ++bytes_log2) {
        mismatches = 0u;
        ZCHECK(v9x_gfx9_zorder_block(bytes_log2, &w, &h) == V9X_TRUE);
        ZCHECK(v9x_gfx9_zorder_surface(bytes_log2, 3ul * w - 5ul,
                                       2ul * h - 3ul, &pitch, &height,
                                       &bytes) == V9X_TRUE);
        ZCHECK(pitch == 3ul * w && height == 2ul * h);
        for (y = 0ul; y < height; ++y) {
            for (x = 0ul; x < pitch; ++x) {
                if (v9x_gfx9_zorder_offset(bytes_log2, pitch, x, y) !=
                    zorder_reference(bytes_log2, pitch, w, h, x, y)) {
                    ++mismatches;
                }
            }
        }
        if (mismatches != 0u) {
            printf("FAIL gfx9_zorder: %u mismatches at bytes_log2 %lu\n",
                   mismatches, (unsigned long)bytes_log2);
            ++zorder_failures;
        }
    }
}

/*
 * A row of blocks two blocks wide, Z16 and Z32: linear rows (element
 * y pitch + x, as its own value) to Z order puts each element at the
 * equation's offset, and back gives the rows again; the bytes past the
 * band are untouched both ways.
 */
#define ZBAND_BYTES  (2ul * V9X_GFX9_ZORDER_BLOCK_BYTES)
#define ZBAND_GUARD  16ul

static unsigned char zband_linear[ZBAND_BYTES + ZBAND_GUARD];
static unsigned char zband_swizzled[ZBAND_BYTES + ZBAND_GUARD];
static unsigned char zband_back[ZBAND_BYTES + ZBAND_GUARD];

static v9x_u32 zband_get(const unsigned char *at, v9x_u32 bytes_log2)
{
    if (bytes_log2 == 1ul) {
        return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8);
    }
    return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8) |
           ((v9x_u32)at[2] << 16) | ((v9x_u32)at[3] << 24);
}

static void zband_put(unsigned char *at, v9x_u32 bytes_log2, v9x_u32 value)
{
    v9x_u32 i;

    for (i = 0ul; i < (1ul << bytes_log2); ++i) {
        at[i] = (unsigned char)(value >> (8ul * i));
    }
}

static void test_zorder_band(void)
{
    v9x_u32 bytes_log2;

    for (bytes_log2 = 1ul; bytes_log2 <= 2ul; ++bytes_log2) {
        v9x_u32 block_width;
        v9x_u32 block_height;
        v9x_u32 pitch;
        v9x_u32 x;
        v9x_u32 y;
        v9x_u32 i;
        v9x_u32 bad = 0ul;

        ZCHECK(v9x_gfx9_zorder_block(bytes_log2, &block_width,
                                     &block_height) == V9X_TRUE);
        pitch = 2ul * block_width;
        for (i = 0ul; i < ZBAND_BYTES + ZBAND_GUARD; ++i) {
            zband_linear[i] = 0xa5u;
            zband_swizzled[i] = 0x5au;
            zband_back[i] = 0x3cu;
        }
        for (y = 0ul; y < block_height; ++y) {
            for (x = 0ul; x < pitch; ++x) {
                zband_put(zband_linear + ((y * pitch + x) << bytes_log2),
                          bytes_log2, y * pitch + x);
            }
        }
        v9x_gfx9_zorder_band(bytes_log2, pitch, zband_linear, zband_swizzled,
                             0);
        v9x_gfx9_zorder_band(bytes_log2, pitch, zband_swizzled, zband_back,
                             1);
        for (y = 0ul; y < block_height; ++y) {
            for (x = 0ul; x < pitch; ++x) {
                v9x_u32 at = v9x_gfx9_zorder_offset(bytes_log2, pitch, x, y);

                if (zband_get(zband_swizzled + at, bytes_log2) !=
                    y * pitch + x) {
                    ++bad;
                }
            }
        }
        for (i = 0ul; i < ZBAND_BYTES; ++i) {
            if (zband_back[i] != zband_linear[i]) {
                ++bad;
            }
        }
        for (i = ZBAND_BYTES; i < ZBAND_BYTES + ZBAND_GUARD; ++i) {
            if (zband_swizzled[i] != 0x5au || zband_back[i] != 0x3cu) {
                ++bad;
            }
        }
        if (bad != 0ul) {
            printf("FAIL gfx9_zorder band, bytes_log2 %lu: %lu wrong\n",
                   (unsigned long)bytes_log2, (unsigned long)bad);
            ++zorder_failures;
        }
    }
}

/*
 * A D24S8's stencil plane: right after the depth surface (whole 4 KiB
 * blocks, so already on the stencil's block), a 1-byte SW_4KB_Z surface
 * of the same width and height, 64x64 blocks (Mesa ac_surface.c gives
 * the stencil the depth's swizzle mode). 640x480: depth 20 x 15 blocks,
 * stencil 10 x 8.
 */
static void test_zorder_stencil(void)
{
    v9x_u32 offset = 0ul;
    v9x_u32 pitch = 0ul;
    v9x_u32 total = 0ul;

    ZCHECK(v9x_gfx9_zorder_stencil(640ul, 480ul, &offset, &pitch, &total) ==
           V9X_TRUE);
    ZCHECK(offset == 20ul * 15ul * 4096ul);
    ZCHECK(pitch == 640ul);
    ZCHECK(total == offset + 10ul * 8ul * 4096ul);
    /* 100x37: depth 128 x 64 (4 x 2 blocks of 32x32), stencil pitch 128
     * (2 blocks of 64) x 64 rows (1 block). */
    ZCHECK(v9x_gfx9_zorder_stencil(100ul, 37ul, &offset, &pitch, &total) ==
           V9X_TRUE);
    ZCHECK(offset == 4ul * 2ul * 4096ul && pitch == 128ul &&
           total == offset + 2ul * 4096ul);
    ZCHECK(v9x_gfx9_zorder_stencil(0ul, 37ul, &offset, &pitch, &total) ==
           V9X_FALSE);
}

unsigned int v9x_run_gfx9_zorder_tests(void)
{
    test_zorder_stencil();
    test_zorder_blocks();
    test_zorder_surface();
    test_zorder_pinned();
    test_zorder_against_morton();
    test_zorder_band();
    if (zorder_failures == 0u) {
        printf("gfx9_zorder: all tests passed\n");
    }
    return zorder_failures;
}
