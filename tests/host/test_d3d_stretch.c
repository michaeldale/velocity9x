/*
 * StretchRect with D3DTEXF_LINEAR (src\display32\d3d\d3d_stretch.h).
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_stretch.h"

static unsigned int failures;

#define CHECK(condition)                                                   \
    do {                                                                   \
        if (!(condition)) {                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

#define SIDE 16u

static v9x_u32 from[SIDE * SIDE];
static v9x_u32 to[SIDE * SIDE];

/* The rule in floats: pixel n of a row or column, held to the edge. */
static float place(v9x_u32 n, v9x_u32 have, v9x_u32 want)
{
    float at = ((float)n + 0.5f) * (float)have / (float)want - 0.5f;

    return at < 0.0f ? 0.0f
                     : at > (float)(have - 1ul) ? (float)(have - 1ul) : at;
}

static void against_floats(v9x_u32 fw, v9x_u32 fh, v9x_u32 tw, v9x_u32 th)
{
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 n;
    unsigned int wrong = 0u;

    for (n = 0ul; n < SIDE * SIDE; ++n) {
        from[n] = n * 2654435761ul;
        to[n] = 0x12345678ul;
    }
    v9x_d3d_stretch_linear((const v9x_u8 *)from, SIDE * 4, fw, fh,
                           (v9x_u8 *)to, SIDE * 4, tw, th,
                           V9X_D3D_STRETCH_8888);
    for (y = 0ul; y < SIDE; ++y) {
        for (x = 0ul; x < SIDE; ++x) {
            float u;
            float v;
            v9x_u32 i;
            v9x_u32 j;
            v9x_u32 i1;
            v9x_u32 j1;

            if (x >= tw || y >= th) {
                wrong += to[y * SIDE + x] != 0x12345678ul;
                continue;
            }
            u = place(x, fw, tw);
            v = place(y, fh, th);
            i = (v9x_u32)u;
            j = (v9x_u32)v;
            u -= (float)i;
            v -= (float)j;
            i1 = i + 1ul < fw ? i + 1ul : i;
            j1 = j + 1ul < fh ? j + 1ul : j;
            for (n = 0ul; n < 32ul; n += 8ul) {
#define AT(a, b) ((float)((from[(b) * SIDE + (a)] >> n) & 255ul))
                float want = (AT(i, j) * (1.0f - u) + AT(i1, j) * u) *
                                 (1.0f - v) +
                             (AT(i, j1) * (1.0f - u) + AT(i1, j1) * u) * v;
                float got = (float)((to[y * SIDE + x] >> n) & 255ul);

                /* 1/256 steps in each direction of up to 255. */
                wrong += got - want > 2.6f || want - got > 2.6f;
            }
        }
    }
    CHECK(wrong == 0u);
}

unsigned int v9x_run_d3d_stretch_tests(void)
{
    static const v9x_u16 pair[2] = { 0x0000u, 0xffffu };
    v9x_u16 four[4];

    failures = 0u;
    against_floats(16ul, 16ul, 16ul, 16ul);
    CHECK(memcmp(from, to, sizeof(from)) == 0);     /* one size: a copy */
    against_floats(8ul, 8ul, 16ul, 16ul);
    against_floats(16ul, 16ul, 4ul, 4ul);
    against_floats(5ul, 3ul, 13ul, 16ul);
    against_floats(1ul, 1ul, 16ul, 7ul);
    against_floats(16ul, 11ul, 1ul, 1ul);
    v9x_d3d_stretch_linear((const v9x_u8 *)pair, 4, 2ul, 1ul,
                           (v9x_u8 *)four, 8, 4ul, 1ul,
                           V9X_D3D_STRETCH_565);
    CHECK(four[0] == 0x0000u && four[3] == 0xffffu);
    CHECK(four[1] == ((8u << 11) | (16u << 5) | 8u));
    CHECK(four[2] == ((23u << 11) | (47u << 5) | 23u));
    if (failures == 0u) {
        puts("PASS: a rectangle stretched with a linear filter");
    }
    return failures;
}
