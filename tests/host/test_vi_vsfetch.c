/*
 * Tests for the GCN fetch vertex shader (src\chipsets\ati\vi\vi_vsfetch.c)
 * and the plan that feeds it (src\display32\d3d\d3d_vp.c,
 * v9x_vp_wide9_plan): step 3 of docs\plans\ati-gcn-hardware-vertex-
 * processing.md. Each layout's vertices are read by the generated program
 * in the GCN model (gcn_sim.c), through V#s built as the engine will build
 * them, and what it exports must equal the wide vertex the CPU path
 * builds from the same bytes (v9x_d3d_ps9_wide_vertex). That ties the
 * fetch to the meaning the pixel shaders already draw with.
 */
#include <stdio.h>
#include <string.h>

#include "gcn_sim.h"
#include "velocity9x/vi_fetch.h"
#include "velocity9x/vi_vsfetch.h"
#include "velocity9x/cik_shader.h"
#include "../../src/display32/d3d/d3d_vp.h"
#include "../../src/display32/d3d/d3d_ps9.h"

static unsigned int vsf_failures;

#define SCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++vsf_failures; \
    } \
} while (0)

#define VSF_BUFFER_LOW  0x00100000ul
#define VSF_TABLE_LOW   0x00200000ul
#define VSF_VERTICES    3u

static v9x_u8 vsf_bytes[512];
static v9x_u32 vsf_table[4u * V9X_VI_VSFETCH_QUADS];
static v9x_u32 vsf_code[V9X_VI_VSFETCH_MAX];
static v9x_u32 vsf_si_code[V9X_VI_VSFETCH_MAX];
static struct v9x_gcn_sim vsf_sim;

static void put_float(v9x_u32 at, float value)
{
    memcpy(vsf_bytes + at, &value, sizeof(value));
}

static void put_u32(v9x_u32 at, v9x_u32 value)
{
    vsf_bytes[at] = (v9x_u8)value;
    vsf_bytes[at + 1u] = (v9x_u8)(value >> 8);
    vsf_bytes[at + 2u] = (v9x_u8)(value >> 16);
    vsf_bytes[at + 3u] = (v9x_u8)(value >> 24);
}

/* Fill every vertex's bytes with distinct values: floats where the
 * layout has floats, a colour's bytes where it has a D3DCOLOR. */
static void fill_vertices(const V9X_DP2_FVF *layout)
{
    v9x_u32 vertex;
    v9x_u32 at;

    memset(vsf_bytes, 0, sizeof(vsf_bytes));
    for (vertex = 0u; vertex < VSF_VERTICES; ++vertex) {
        for (at = 0u; at + 4u <= layout->stride; at += 4u) {
            put_float(vertex * layout->stride + at,
                      (float)(vertex * 100u + at) * 0.25f + 0.5f);
        }
        if (layout->diffuse != V9X_DP2_FVF_ABSENT &&
            layout->diffuse_floats == 0u) {
            put_u32(vertex * layout->stride + layout->diffuse,
                    0x80FF4010ul + vertex);
        }
        if (layout->specular != V9X_DP2_FVF_ABSENT &&
            layout->specular_floats == 0u) {
            put_u32(vertex * layout->stride + layout->specular,
                    0x7F2040C0ul + vertex);
        }
    }
}

/* Plan, build, run vertex `vertex` through the fetch in the model, and
 * compare its exports with the CPU's wide vertex. */
static void check_layout(const char *name, const V9X_DP2_FVF *layout,
                         const v9x_u32 sets[V9X_VP_WIDE9_SETS],
                         v9x_u32 vertex)
{
    V9X_VP_WIDE9_PLAN plan;
    struct v9x_vi_vsfetch fetch;
    float cpu[V9X_D3D_PS9_WIDE_FLOATS];
    v9x_u32 words;
    v9x_u32 quad;
    v9x_u32 chan;
    int same = 1;

    fill_vertices(layout);
    SCHECK(v9x_vp_wide9_plan(layout, sets, &plan) == V9X_VP_OK);
    SCHECK(plan.stride == layout->stride);

    memset(&fetch, 0, sizeof(fetch));
    memset(vsf_table, 0, sizeof(vsf_table));
    fetch.loaded = plan.loaded;
    for (quad = 0u; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        v9x_u32 word3 = 0u;

        fetch.offset[quad] = plan.offset[quad];
        if ((plan.loaded & (1ul << quad)) == 0ul) {
            continue;
        }
        SCHECK(v9x_vi_fetch_word3(plan.type[quad], &word3));
        vsf_table[4u * quad] = VSF_BUFFER_LOW;
        vsf_table[4u * quad + 1u] = plan.stride << 16;
        vsf_table[4u * quad + 2u] = VSF_VERTICES;
        vsf_table[4u * quad + 3u] = word3;
    }
    words = v9x_vi_shader_vsfetch(&fetch, vsf_code);
    SCHECK(words != 0u && words <= V9X_VI_VSFETCH_MAX);
    /* And whole into GCN 1's words, the Oland's. */
    memcpy(vsf_si_code, vsf_code, words * sizeof(vsf_code[0]));
    SCHECK(v9x_si_shader_from_vi(vsf_si_code, words, 0) == V9X_STATUS_OK);

    v9x_gcn_sim_reset(&vsf_sim);
    vsf_sim.v[0][0] = vertex;
    vsf_sim.s[0] = VSF_TABLE_LOW;
    vsf_sim.s[1] = 0u;
    vsf_sim.memory = vsf_table;
    vsf_sim.memory_low = VSF_TABLE_LOW;
    vsf_sim.memory_high = 0u;
    vsf_sim.memory_dwords = 4u * V9X_VI_VSFETCH_QUADS;
    vsf_sim.buffer = vsf_bytes;
    vsf_sim.buffer_low = VSF_BUFFER_LOW;
    vsf_sim.buffer_high = 0u;
    vsf_sim.buffer_bytes = sizeof(vsf_bytes);
    if (!v9x_gcn_sim_run(&vsf_sim, vsf_code, words)) {
        printf("FAIL %s: the model stopped at word %lu: %s\n", name,
               (unsigned long)vsf_sim.error_at,
               vsf_sim.error != 0 ? vsf_sim.error : "?");
        ++vsf_failures;
        return;
    }
    SCHECK((vsf_sim.pos_exported & 1ul) != 0ul);
    SCHECK(vsf_sim.params_exported[0] == 0x7FFul);
    SCHECK(vsf_sim.done);

    v9x_d3d_ps9_wide_vertex(layout, sets,
                            vsf_bytes + vertex * layout->stride, cpu);
    /* The position is exported in clip space, W = 1 / rhw and x, y, z
     * times W, for the PA to clip and divide again: compared after that
     * division, with w against 1 / W, relative to the value's size. */
    for (quad = 0u; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        for (chan = 0u; chan < 4u; ++chan) {
            float gpu = quad == 0u ? vsf_sim.pos[0][chan]
                                   : vsf_sim.param[0][quad - 1u][chan];
            float want = cpu[4u * quad + chan];
            float d;
            float size;

            if (quad == 0u) {
                float w = vsf_sim.pos[0][3];

                gpu = chan == 3u ? 1.0f / w : gpu / w;
            }
            d = gpu - want;
            size = want < 0.0f ? -want : want;
            if (size < 1.0f) {
                size = 1.0f;
            }
            if (d > 1.0e-6f * size || d < -1.0e-6f * size) {
                if (same) {
                    printf("FAIL %s: quad %lu channel %lu: %f, CPU %f\n",
                           name, (unsigned long)quad, (unsigned long)chan,
                           (double)gpu, (double)want);
                }
                same = 0;
            }
        }
    }
    if (!same) {
        ++vsf_failures;
    }
}

static const v9x_u32 identity_sets[V9X_VP_WIDE9_SETS] = {
    0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u
};

static void test_fvf_layouts(void)
{
    static const v9x_u32 swapped[V9X_VP_WIDE9_SETS] = {
        1u, 0u, 7u, 7u, 7u, 7u, 7u, 7u
    };
    V9X_DP2_FVF layout;

    /* XYZRHW alone: every other quad the CPU's default. */
    SCHECK(v9x_dp2_fvf_layout(0x004ul, &layout));
    check_layout("xyzrhw", &layout, identity_sets, 1u);

    /* XYZRHW, DIFFUSE, TEX1 (FLOAT2): the commonest 2D layout. */
    SCHECK(v9x_dp2_fvf_layout(0x144ul, &layout));
    check_layout("diffuse-tex1", &layout, identity_sets, 2u);

    /* DIFFUSE, SPECULAR (fog from its alpha), TEX2 with set 1 FLOAT3,
     * the stages' sets swapped and the rest past the layout's. */
    SCHECK(v9x_dp2_fvf_layout(0x0002C4ul | 0x40000ul, &layout));
    check_layout("specular-tex2", &layout, swapped, 0u);
}

static void put_element(v9x_u8 *at, v9x_u32 offset, v9x_u32 type,
                        v9x_u32 usage, v9x_u32 index)
{
    at[0] = 0u;
    at[1] = 0u;
    at[2] = (v9x_u8)offset;
    at[3] = (v9x_u8)(offset >> 8);
    at[4] = (v9x_u8)type;
    at[5] = 0u;
    at[6] = (v9x_u8)usage;
    at[7] = (v9x_u8)index;
}

static void test_declaration_layout(void)
{
    /* POSITIONT FLOAT4, COLOR0 FLOAT4 (floats unclamped), FOG FLOAT1,
     * TEXCOORD0 FLOAT2: what software processing sends for a shader's
     * outputs (2026-12-06 SM3 record). */
    v9x_u8 elements[4u * 8u];
    V9X_DP2_FVF layout;

    put_element(elements, 0u, V9X_VP_TYPE_FLOAT4, 9u, 0u);
    put_element(elements + 8u, 16u, V9X_VP_TYPE_FLOAT4, 10u, 0u);
    put_element(elements + 16u, 32u, V9X_VP_TYPE_FLOAT1, 11u, 0u);
    put_element(elements + 24u, 36u, V9X_VP_TYPE_FLOAT2, 5u, 0u);
    SCHECK(v9x_dp2_decl_layout(elements, 4u, &layout));
    check_layout("declaration-fog", &layout, identity_sets, 2u);
}

static void test_refused(void)
{
    struct v9x_vi_vsfetch fetch;
    V9X_DP2_FVF layout;
    V9X_VP_WIDE9_PLAN plan;

    /* No position fetched: nothing to export a vertex from. */
    memset(&fetch, 0, sizeof(fetch));
    SCHECK(v9x_vi_shader_vsfetch(&fetch, vsf_code) == 0u);

    /* An offset past MUBUF's 12 bits. */
    fetch.loaded = 1ul;
    fetch.offset[0] = 4096u;
    SCHECK(v9x_vi_shader_vsfetch(&fetch, vsf_code) == 0u);

    /* A stride past them refused at the plan. */
    SCHECK(v9x_dp2_fvf_layout(0x144ul, &layout));
    layout.stride = 5000u;
    SCHECK(v9x_vp_wide9_plan(&layout, identity_sets, &plan) ==
           V9X_VP_UNSUPPORTED);
}

unsigned int v9x_run_vi_vsfetch_tests(void)
{
    vsf_failures = 0u;
    test_fvf_layouts();
    test_declaration_layout();
    test_refused();
    if (vsf_failures == 0u) {
        printf("vi_vsfetch: all passed\n");
    }
    return vsf_failures;
}
