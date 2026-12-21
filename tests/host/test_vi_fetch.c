/*
 * Tests for the GCN vertex fetch table (src\chipsets\ati\vi\vi_fetch.c):
 * each Direct3D declaration type's buffer resource word 3. The expected
 * words are built here from the fields, so a test failure names the field
 * rather than a hex constant. The table itself is recalled from Mesa and
 * unmeasured on a card (vi_fetch.h).
 */
#include <stdio.h>

#include "velocity9x/vi_fetch.h"
#include "../../src/display32/d3d/d3d_vp.h"

static unsigned int fetch_failures;

#define FCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++fetch_failures; \
    } \
} while (0)

static v9x_u32 word3(v9x_u32 x, v9x_u32 y, v9x_u32 z, v9x_u32 w,
                     v9x_u32 num, v9x_u32 data)
{
    return x | (y << 3) | (z << 6) | (w << 9) | (num << 12) | (data << 15);
}

static v9x_u32 fetched(v9x_u32 type)
{
    v9x_u32 value = 0xDEADBEEFul;

    if (!v9x_vi_fetch_word3(type, &value)) {
        return 0xFFFFFFFFul;
    }
    return value;
}

static void test_floats(void)
{
    FCHECK(fetched(V9X_VP_TYPE_FLOAT1) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_0, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32));
    FCHECK(fetched(V9X_VP_TYPE_FLOAT2) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32));
    FCHECK(fetched(V9X_VP_TYPE_FLOAT3) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32_32));
    FCHECK(fetched(V9X_VP_TYPE_FLOAT4) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32_32_32));
    FCHECK(fetched(V9X_VP_TYPE_FLOAT16_2) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_16_16));
    FCHECK(fetched(V9X_VP_TYPE_FLOAT16_4) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_16_16_16_16));
}

static void test_colour_and_bytes(void)
{
    /* D3DCOLOR is B, G, R, A in memory and x = red: X reads byte 2. */
    FCHECK(fetched(V9X_VP_TYPE_D3DCOLOR) ==
           word3(V9X_VI_SEL_Z, V9X_VI_SEL_Y, V9X_VI_SEL_X, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_8_8_8_8));
    FCHECK(fetched(V9X_VP_TYPE_UBYTE4) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_USCALED, V9X_VI_BUF_DATA_8_8_8_8));
    FCHECK(fetched(V9X_VP_TYPE_UBYTE4N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_8_8_8_8));
}

static void test_shorts(void)
{
    FCHECK(fetched(V9X_VP_TYPE_SHORT2) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SSCALED, V9X_VI_BUF_DATA_16_16));
    FCHECK(fetched(V9X_VP_TYPE_SHORT4) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_SSCALED, V9X_VI_BUF_DATA_16_16_16_16));
    FCHECK(fetched(V9X_VP_TYPE_SHORT2N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_16_16));
    FCHECK(fetched(V9X_VP_TYPE_SHORT4N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_16_16_16_16));
    FCHECK(fetched(V9X_VP_TYPE_USHORT2N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_16_16));
    FCHECK(fetched(V9X_VP_TYPE_USHORT4N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_16_16_16_16));
}

static void test_packed_and_refused(void)
{
    /* x in bits 9:0, y 19:10, z 29:20, the top two ignored: w is 1. */
    FCHECK(fetched(V9X_VP_TYPE_UDEC3) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_USCALED, V9X_VI_BUF_DATA_2_10_10_10));
    FCHECK(fetched(V9X_VP_TYPE_DEC3N) ==
           word3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_2_10_10_10));
    FCHECK(fetched(V9X_VP_TYPE_UNUSED) == 0xFFFFFFFFul);
    FCHECK(fetched(99u) == 0xFFFFFFFFul);
    FCHECK(!v9x_vi_fetch_word3(V9X_VP_TYPE_FLOAT1, 0));
}

unsigned int v9x_run_vi_fetch_tests(void)
{
    fetch_failures = 0u;
    test_floats();
    test_colour_and_bytes();
    test_shorts();
    test_packed_and_refused();
    if (fetch_failures == 0u) {
        printf("vi_fetch: all passed\n");
    }
    return fetch_failures;
}
