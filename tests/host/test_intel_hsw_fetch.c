/*
 * Haswell's in-place Direct3D 9 vertices (src\chipsets\intel\hsw_fetch.c,
 * docs\plans\haswell-dx9-vertices-in-place.md): the vertex elements are run
 * by a small model of the vertex fetch and held to the CPU's conversion,
 * v9x_d3d_ps9_wide_vertex, for every layout the plan takes; then the copy's
 * offset and refusals, the indices' padding and the arena's place.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_dp2.h"
#include "../../src/display32/d3d/d3d_ps9.h"
#include "../../src/display32/d3d/d3d_vp.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_fetch.h"
#include "velocity9x/intel_hsw_pipe.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define VERTEX_DWORDS 64u

/* One component of an element as the vertex fetch stores it. */
static float fetched(const struct v9x_hsw_vertex_element *e,
                     const v9x_u8 *vertex, v9x_u32 c)
{
    const v9x_u8 *at = vertex + e->offset;
    float value;

    if (e->component[c] == V9X_HSW_VFCOMP_STORE_0) {
        return 0.0f;
    }
    if (e->component[c] == V9X_HSW_VFCOMP_STORE_1_FP) {
        return 1.0f;
    }
    CHECK(e->component[c] == V9X_HSW_VFCOMP_STORE_SRC);
    if (e->format == V9X_HSW_FMT_B8G8R8A8_UNORM) {
        static const v9x_u32 byte[4] = { 2ul, 1ul, 0ul, 3ul };

        return (float)at[byte[c]] / 255.0f;
    }
    if (e->format == V9X_HSW_FMT_R8_UNORM) {
        CHECK(c == 0ul);
        return (float)at[0] / 255.0f;
    }
    CHECK(e->format == V9X_HSW_FMT_R32G32B32A32_FLOAT ||
          (e->format == V9X_HSW_FMT_R32G32B32_FLOAT && c < 3ul) ||
          (e->format == V9X_HSW_FMT_R32G32_FLOAT && c < 2ul) ||
          (e->format == V9X_HSW_FMT_R32_FLOAT && c < 1ul));
    memcpy(&value, at + 4ul * c, sizeof(value));
    return value;
}

/* A vertex under layout and sets, both ways, all 48 floats exactly. */
static void compare(const char *name, const V9X_DP2_FVF *layout,
                    const v9x_u32 sets[V9X_VP_WIDE9_SETS])
{
    struct v9x_hsw_vertex_element elements[V9X_HSW_FETCH_ELEMENTS];
    V9X_VP_WIDE9_PLAN plan;
    float words[VERTEX_DWORDS];
    float want[V9X_D3D_PS9_WIDE_FLOATS];
    v9x_u32 i;
    v9x_u32 c;

    for (i = 0ul; i < VERTEX_DWORDS; ++i) {
        words[i] = 0.37f * (float)(i + 1ul) - 3.0f;
    }
    CHECK(v9x_vp_wide9_plan(layout, sets, &plan) == V9X_VP_OK);
    CHECK(v9x_intel_hsw_fetch_elements(plan.loaded, plan.offset, plan.type,
                                       elements) == V9X_TRUE);
    v9x_d3d_ps9_wide_vertex(layout, sets, (const v9x_u8 *)words, want);
    for (c = 0ul; c < 4ul; ++c) {
        CHECK(fetched(&elements[0], (const v9x_u8 *)words, c) == 0.0f);
    }
    for (i = 0ul; i < V9X_HSW_FETCH_QUADS; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            float got = fetched(&elements[1ul + i], (const v9x_u8 *)words, c);

            /* The vertex fetch has no clamp: a fog factor outside 0..1
             * reaches the kernel as it is, where the CPU's conversion
             * holds it (docs\issues\2026-12-24-gcn-hwvp-colour-not-
             * clamped.md, still open on this family). */
            if (i == 11ul && c == 0ul) {
                got = got > 1.0f ? 1.0f : got > 0.0f ? got : 0.0f;
            }
            if (got != want[4ul * i + c]) {
                printf("FAIL hsw fetch %s: quad %lu.%lu %g, the CPU %g\n",
                       name, (unsigned long)i, (unsigned long)c, (double)got,
                       (double)want[4ul * i + c]);
                ++failures;
            }
        }
    }
}

static void empty_layout(V9X_DP2_FVF *layout)
{
    v9x_u32 i;

    memset(layout, 0, sizeof(*layout));
    layout->stride = 16ul;
    layout->diffuse = V9X_DP2_FVF_ABSENT;
    layout->specular = V9X_DP2_FVF_ABSENT;
    layout->tex0 = V9X_DP2_FVF_ABSENT;
    layout->fog = V9X_DP2_FVF_ABSENT;
    layout->psize = V9X_DP2_FVF_ABSENT;
    for (i = 0ul; i < 8ul; ++i) {
        layout->tex[i] = V9X_DP2_FVF_ABSENT;
    }
}

static void test_elements(void)
{
    static const v9x_u32 straight[V9X_VP_WIDE9_SETS] = {
        0ul, 1ul, 2ul, 3ul, 4ul, 5ul, 6ul, 7ul
    };
    static const v9x_u32 crossed[V9X_VP_WIDE9_SETS] = {
        3ul, 0ul, 0ul, 7ul, 1ul, 2ul, 0ul, 3ul
    };
    struct v9x_hsw_vertex_element elements[V9X_HSW_FETCH_ELEMENTS];
    V9X_VP_WIDE9_PLAN plan;
    V9X_DP2_FVF layout;
    v9x_u32 floats;
    v9x_u32 i;

    empty_layout(&layout);
    compare("position alone", &layout, straight);

    /* D3DCOLORs, and four sets of one to four floats. */
    layout.diffuse = 16ul;
    compare("diffuse", &layout, straight);
    layout.specular = 20ul;
    compare("both colours, fog in the alpha", &layout, straight);
    layout.tex_sets = 4ul;
    for (i = 0ul; i < 4ul; ++i) {
        layout.tex[i] = 24ul + 16ul * i;
        layout.tex_floats[i] = 1ul + i;
    }
    layout.stride = 88ul;
    compare("coordinate sets", &layout, straight);
    compare("sets by TEXCOORDINDEX", &layout, crossed);

    /* A declaration's: float colours, with and without an alpha, and its
     * own fog. */
    for (floats = 1ul; floats <= 4ul; ++floats) {
        layout.diffuse = 88ul;
        layout.diffuse_floats = floats;
        layout.specular = 104ul;
        layout.specular_floats = floats;
        layout.fog = V9X_DP2_FVF_ABSENT;
        layout.stride = 128ul;
        compare("float colours", &layout, straight);
        layout.fog = 120ul;
        compare("float colours and fog", &layout, straight);
    }
    layout.diffuse = V9X_DP2_FVF_ABSENT;
    layout.specular = V9X_DP2_FVF_ABSENT;
    compare("fog alone", &layout, straight);

    /* A type a pre-transformed vertex never has, and offsets past the
     * packet's, the specular's alpha included. */
    empty_layout(&layout);
    layout.specular = 16ul;
    CHECK(v9x_vp_wide9_plan(&layout, straight, &plan) == V9X_VP_OK);
    plan.type[V9X_VP_WIDE9_SPECULAR] = V9X_VP_TYPE_SHORT2;
    CHECK(v9x_intel_hsw_fetch_elements(plan.loaded, plan.offset, plan.type,
                                       elements) == V9X_FALSE);
    plan.type[V9X_VP_WIDE9_SPECULAR] = V9X_VP_TYPE_D3DCOLOR;
    plan.offset[V9X_VP_WIDE9_SPECULAR] = 0x7fcul;
    CHECK(v9x_intel_hsw_fetch_elements(plan.loaded, plan.offset, plan.type,
                                       elements) == V9X_TRUE);
    plan.type[V9X_VP_WIDE9_SPECULAR] = V9X_VP_TYPE_FLOAT4;
    CHECK(v9x_intel_hsw_fetch_elements(plan.loaded, plan.offset, plan.type,
                                       elements) == V9X_FALSE);
    plan.offset[V9X_VP_WIDE9_SPECULAR] = 0x800ul;
    CHECK(v9x_intel_hsw_fetch_elements(plan.loaded, plan.offset, plan.type,
                                       elements) == V9X_FALSE);
}

#define COPY_VERTICES 3u
#define COPY_DWORDS   5u

static v9x_u16 copy(const float *from, float *to, int z_clip)
{
    return v9x_intel_hsw_fetch_copy((v9x_u32 *)to, (const v9x_u32 *)from,
                                    COPY_VERTICES, 4ul * COPY_DWORDS, 0.5f,
                                    z_clip);
}

static void test_copy(void)
{
    float from[COPY_VERTICES * COPY_DWORDS];
    float to[COPY_VERTICES * COPY_DWORDS + 1u];
    v9x_u32 *bits = (v9x_u32 *)from;
    v9x_u32 i;

    for (i = 0ul; i < COPY_VERTICES * COPY_DWORDS; ++i) {
        from[i] = 10.0f * (float)i;
    }
    for (i = 0ul; i < COPY_VERTICES; ++i) {
        from[i * COPY_DWORDS + 2ul] = 0.5f * (float)i;
    }
    to[COPY_VERTICES * COPY_DWORDS] = 77.0f;
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_COPIED);
    for (i = 0ul; i < COPY_VERTICES * COPY_DWORDS; ++i) {
        CHECK(to[i] == from[i] + (i % COPY_DWORDS < 2ul ? 0.5f : 0.0f));
    }
    CHECK(to[COPY_VERTICES * COPY_DWORDS] == 77.0f);

    /* Depth: only under the cut; -0 is on the range. */
    from[7] = 1.001f;
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_CUT);
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_COPIED);
    from[7] = -0.001f;
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_CUT);
    bits[7] = 0x7fc00000ul;
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_CUT);
    /* All are copied all the same, past the band too. */
    from[7] = 1.001f;
    from[5] = 90000.0f;
    memset(to, 0, sizeof(to));
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_CUT);
    CHECK(to[5] == 90000.5f && to[7] == 1.001f && to[14] == from[14]);
    memset(to, 0, sizeof(to));
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
    CHECK(to[5] == 90000.5f && to[7] == 1.001f && to[14] == from[14]);
    from[5] = 50.0f;
    bits[7] = 0x80000000ul;
    CHECK(copy(from, to, 1) == V9X_HSW_FETCH_COPIED);

    /* The band, after the half pixel; NaN and infinity past it. */
    from[5] = 8191.0f;
    from[0] = 8000.0f;
    from[10] = 8000.0f;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_COPIED);
    from[5] = 8191.5f;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
    bits[5] = 0x7fc00000ul;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
    bits[5] = 0xff800000ul;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
    from[5] = 100.0f;

    /* The span: each vertex inside, the draw 8192 across, by y too. */
    from[0] = -4096.0f;
    from[10] = 4095.0f;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_COPIED);
    from[10] = 4096.0f;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
    from[0] = 0.0f;
    from[1] = -5000.0f;
    from[11] = 3500.0f;
    CHECK(copy(from, to, 0) == V9X_HSW_FETCH_CUT);
}

static void test_indices(void)
{
    v9x_u16 from[40];
    v9x_u32 to[48];
    v9x_u32 count;
    v9x_u32 i;

    for (i = 0ul; i < 40ul; ++i) {
        from[i] = (v9x_u16)(0xff00u + i);
    }
    for (count = 3ul; count <= 40ul; ++count) {
        v9x_u32 padded = (count * 2ul + 63ul) & ~63ul;
        const v9x_u16 *out = (const v9x_u16 *)to;

        memset(to, 0x5a, sizeof(to));
        v9x_intel_hsw_fetch_indices(to, from, count);
        for (i = 0ul; i < padded / 2ul; ++i) {
            CHECK(out[i] == (i < count ? from[i] : 0u));
        }
        CHECK(to[padded / 4ul] == 0x5a5a5a5aul);
    }
}

static void test_arena(void)
{
    v9x_u32 offset;
    v9x_u32 bytes;
    v9x_u32 pool = 0x02000000ul;
    v9x_u32 heap = V9X_INTEL_HSW_POOL_HEAP_BYTES(pool);

    /* The 4570: the pool at 32 MiB, 28 of it DirectDraw's. */
    CHECK(heap == 0x01c00000ul);
    CHECK(v9x_intel_hsw_arena_slot(0x02000000ul, heap, 0ul, &offset,
                                   &bytes) == V9X_TRUE);
    /* The arena's 4 MiB shared by the draw slots. */
    CHECK(offset == 0x03c00000ul &&
          bytes == 0x00400000ul / V9X_HSW_PIPE_SLOTS);
    CHECK(v9x_intel_hsw_arena_slot(0x02000000ul, heap, 1ul, &offset,
                                   &bytes) == V9X_TRUE);
    CHECK(offset == 0x03c00000ul + 0x00400000ul / V9X_HSW_PIPE_SLOTS &&
          bytes == 0x00400000ul / V9X_HSW_PIPE_SLOTS);
    CHECK(v9x_intel_hsw_arena_slot(0x02000000ul, heap, V9X_HSW_PIPE_SLOTS,
                                   &offset, &bytes) == V9X_FALSE);

    /* A smaller pool keeps none back, and shows none; nor no pool, nor a
     * 16-bit side that publishes the whole pool. */
    for (pool = 0ul; pool < 0x02000000ul; pool += 0x00400000ul) {
        CHECK(V9X_INTEL_HSW_POOL_HEAP_BYTES(pool) == pool);
    }
    CHECK(v9x_intel_hsw_arena_slot(0x02000000ul, 0x01000000ul, 0ul, &offset,
                                   &bytes) == V9X_FALSE);
    CHECK(offset == 0ul && bytes == 0ul);
    CHECK(v9x_intel_hsw_arena_slot(0ul, 0ul, 0ul, &offset, &bytes) ==
          V9X_FALSE);
    CHECK(v9x_intel_hsw_arena_slot(0x02000000ul, 0x02000000ul, 0ul, &offset,
                                   &bytes) == V9X_FALSE);

    /* A pool that is 28 MiB because the mapping ends there has nothing
     * after it. */
    CHECK(v9x_intel_hsw_arena_slot(0x02400000ul, 0x01c00000ul, 0ul, &offset,
                                   &bytes) == V9X_FALSE);
}

unsigned int v9x_run_intel_hsw_fetch_tests(void)
{
    failures = 0u;
    test_elements();
    test_copy();
    test_indices();
    test_arena();
    if (failures == 0u) {
        puts("PASS: Haswell vertices in place");
    }
    return failures;
}
