/*
 * Tests for Direct3D 8 vertex shaders: the parser and interpreter
 * (src\display32\r3d\r3d_vs11.c) against hand-worked answers, and the
 * Haswell kernels (src\chipsets\intel\hsw_vs11.c) run in the host EU model
 * (hsw_eu_sim.c) against the interpreter, two vertices a thread as the
 * hardware dispatches them.
 *
 * Set V9X_VS11_CENSUS to a V9XVS.LOG (the HAL's V9X_D3D_VS_CENSUS) to run
 * every shader it holds through the same comparison as well.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ga102_vs_check.h"
#include "velocity9x/intel_hsw_vs11.h"
#include "velocity9x/r3d_vs11.h"
#include "hsw_eu_sim.h"

static unsigned int v11_failures = 0u;

#define V11CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++v11_failures; \
    } \
} while (0)

/* Token building. */
#define T_TEMP  0ul
#define T_IN    1ul
#define T_CONST 2ul
#define T_ADDR  3ul
#define T_RAST  4ul
#define T_ATTR  5ul
#define T_TEX   6ul
#define SW_XYZW 0xe4ul
#define SW(x, y, z, w) ((v9x_u32)(x) | ((v9x_u32)(y) << 2) | \
                        ((v9x_u32)(z) << 4) | ((v9x_u32)(w) << 6))

static v9x_u32 v11_code[512];
static v9x_u32 v11_n;

static void v11_begin(void)
{
    v11_n = 0u;
    v11_code[v11_n++] = 0xfffe0101ul;
}

static void v11_op(v9x_u32 opcode)
{
    v11_code[v11_n++] = opcode;
}

static void v11_dst(v9x_u32 file, v9x_u32 index, v9x_u32 mask)
{
    v11_code[v11_n++] = 0x80000000ul | (file << 28) | (mask << 16) | index;
}

static void v11_src(v9x_u32 file, v9x_u32 index, v9x_u32 swizzle,
                    int negate, int relative)
{
    v11_code[v11_n++] = 0x80000000ul | (file << 28) | (swizzle << 16) |
                        (negate ? 0x01000000ul : 0ul) |
                        (relative ? 0x00002000ul : 0ul) | index;
}

static void v11_end(void)
{
    v11_code[v11_n++] = 0x0000fffful;
}

/* A declaration: stream 0, v0-v(count-1) FLOAT4. */
static v9x_u32 v11_decl[32];

static v9x_u32 v11_decl_floats(v9x_u32 count)
{
    v9x_u32 n = 0u;
    v9x_u32 i;

    v11_decl[n++] = 0x20000000ul;   /* STREAM 0 */
    for (i = 0u; i < count; ++i) {
        v11_decl[n++] = 0x40000000ul | (V9X_VS11_FLOAT4 << 16) | i;
    }
    v11_decl[n++] = 0xfffffffful;
    return n;
}

/* The relative tolerance: the census's long polynomial chains (Nature's
 * swaying, from random constants) gather the float roundings of a mul
 * then add where the interpreter rounds once. */
static float v11_tolerance = 2.0e-4f;

static int v11_near(float actual, float expected)
{
    float difference = actual - expected;
    float scale = expected < 0.0f ? -expected : expected;

    if (actual != actual || expected != expected) {
        return actual != actual && expected != expected;
    }
    if (expected > 1.0e30f || expected < -1.0e30f) {
        return actual == expected ||
               (actual > 1.0e30f) == (expected > 1.0e30f);
    }
    if (difference < 0.0f) {
        difference = -difference;
    }
    if (scale < 1.0f) {
        scale = 1.0f;
    }
    return difference <= v11_tolerance * scale;
}

static float v11_c[V9X_VS_CONSTANTS_MAX][4];
static float v11_v[2][V9X_VS11_INPUTS][4];

static unsigned long v11_seed = 2468ul;

static float v11_random(float low, float high)
{
    v11_seed = v11_seed * 1103515245ul + 12345ul;
    return low + (high - low) *
                     (float)((v11_seed >> 8) & 0xffffu) / 65535.0f;
}

/* Parse the built program; INVALID when it does not. */
static v9x_status v11_parse(V9X_VS11_PROGRAM *p, v9x_u32 decl_dwords)
{
    return v9x_vs11_parse(v11_decl, decl_dwords, v11_code, v11_n, p);
}

/* Run the interpreter on vertex 0. */
static void v11_run(const V9X_VS11_PROGRAM *p, V9X_VS11_OUTPUT *out)
{
    v9x_vs11_run(p, (const float (*)[4])v11_c,
                 (const float (*)[4])v11_v[0], out);
}

static void v11_set(float *f, float x, float y, float z, float w)
{
    f[0] = x;
    f[1] = y;
    f[2] = z;
    f[3] = w;
}

/* The interpreter's rules, worked by hand. */
static void v11_interpreter_tests(void)
{
    static V9X_VS11_PROGRAM p;
    V9X_VS11_OUTPUT out;
    v9x_u32 d = v11_decl_floats(4u);
    v9x_u8 bytes[16];
    float f[4];

    memset(v11_c, 0, sizeof(v11_c));
    memset(v11_v, 0, sizeof(v11_v));
    v11_set(v11_v[0][0], 1.0f, 2.0f, 3.0f, 1.0f);
    v11_set(v11_v[0][1], 4.0f, -9.0f, 0.25f, 2.0f);
    v11_set(v11_c[0], 1.0f, 0.0f, 0.0f, 10.0f);
    v11_set(v11_c[1], 0.0f, 1.0f, 0.0f, 20.0f);
    v11_set(v11_c[2], 0.0f, 0.0f, 1.0f, 30.0f);
    v11_set(v11_c[3], 0.0f, 0.0f, 0.0f, 1.0f);
    v11_set(v11_c[10], 5.0f, 6.0f, 7.0f, 8.0f);

    /* m4x4 oPos, v0, c0; rcp oT0, v1 (w: 2); rsq oT1.x, -v1.y (|-(-9)|);
     * dp3 oT2.y, v0, v1; mov oD0, c10 */
    v11_begin();
    v11_op(V9X_VS11_M4X4); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0); v11_src(T_CONST, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_RCP); v11_dst(T_TEX, 0u, 0xfu);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_RSQ); v11_dst(T_TEX, 1u, 0x1u);
    v11_src(T_IN, 1u, SW(1, 1, 1, 1), 1, 0);
    v11_op(V9X_VS11_DP3); v11_dst(T_TEX, 2u, 0x2u);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0); v11_src(T_IN, 1u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_ATTR, 0u, 0xfu);
    v11_src(T_CONST, 10u, SW_XYZW, 0, 0);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
    V11CHECK(p.count == 5ul && p.instructions == 8ul && p.const_limit == 11ul &&
             p.inputs_read == 3ul && p.relative == 0ul);
    v11_run(&p, &out);
    V11CHECK(v11_near(out.position[0], 11.0f) &&
             v11_near(out.position[1], 22.0f) &&
             v11_near(out.position[2], 33.0f) &&
             v11_near(out.position[3], 1.0f));
    V11CHECK(v11_near(out.texture[0][0], 0.5f) &&
             v11_near(out.texture[0][3], 0.5f));
    V11CHECK(v11_near(out.texture[1][0], 1.0f / 3.0f) &&
             out.texture[1][1] == 0.0f);
    V11CHECK(v11_near(out.texture[2][1], 4.0f - 18.0f + 0.75f) &&
             out.texture[2][0] == 0.0f);
    V11CHECK(out.color[0][2] == 7.0f && out.color[1][0] == 0.0f &&
             out.fog == 1.0f);

    /* mov a0.x, v1.w (2.7 floors to 2); mov oT3, c[a0.x + 8] (c10);
     * mov oT4, c[a0.x + 94] (96: past c95, zeros); expp oT5, c10.x (5);
     * logp oT6, -c10.zzzz (|-7|); lit oT7, v2; dst r0, v1, c10;
     * slt oD1.xy, v1, c10; sge oD1.zw, v1, c10 */
    v11_set(v11_v[0][1], 4.0f, -9.0f, 0.25f, 2.7f);
    v11_set(v11_v[0][2], 0.5f, 0.25f, 0.0f, 2.0f);
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_ADDR, 0u, 0x1u);
    v11_src(T_IN, 1u, SW(3, 3, 3, 3), 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 3u, 0xfu);
    v11_src(T_CONST, 8u, SW_XYZW, 0, 1);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 4u, 0xfu);
    v11_src(T_CONST, 94u, SW_XYZW, 0, 1);
    v11_op(V9X_VS11_EXPP); v11_dst(T_TEX, 5u, 0xfu);
    v11_src(T_CONST, 10u, SW(0, 0, 0, 0), 0, 0);
    v11_op(V9X_VS11_LOGP); v11_dst(T_TEX, 6u, 0xfu);
    v11_src(T_CONST, 10u, SW(2, 2, 2, 2), 1, 0);
    v11_op(V9X_VS11_LIT); v11_dst(T_TEX, 7u, 0xfu);
    v11_src(T_IN, 2u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DST); v11_dst(T_TEMP, 0u, 0xfu);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0); v11_src(T_CONST, 10u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_SLT); v11_dst(T_ATTR, 1u, 0x3u);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0); v11_src(T_CONST, 10u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_SGE); v11_dst(T_ATTR, 1u, 0xcu);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0); v11_src(T_CONST, 10u, SW_XYZW, 0, 0);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
    V11CHECK(p.relative == 1ul && p.relative_low == 8l &&
             p.relative_high == 94l);
    v11_run(&p, &out);
    V11CHECK(out.texture[3][0] == 5.0f && out.texture[3][3] == 8.0f);
    V11CHECK(out.texture[4][0] == 0.0f && out.texture[4][3] == 0.0f);
    V11CHECK(v11_near(out.texture[5][0], 32.0f) &&
             out.texture[5][1] == 0.0f &&
             v11_near(out.texture[5][2], 32.0f) && out.texture[5][3] == 1.0f);
    V11CHECK(v11_near(out.texture[6][0], 2.0f) &&
             v11_near(out.texture[6][1], 1.75f) &&
             v11_near(out.texture[6][2], 2.80735f) &&
             out.texture[6][3] == 1.0f);
    V11CHECK(out.texture[7][0] == 1.0f && out.texture[7][1] == 0.5f &&
             v11_near(out.texture[7][2], 0.0625f) &&
             out.texture[7][3] == 1.0f);
    V11CHECK(out.position[0] == 1.0f && v11_near(out.position[1], -54.0f) &&
             out.position[2] == 0.25f && out.position[3] == 8.0f);
    V11CHECK(out.color[1][0] == 1.0f && out.color[1][1] == 1.0f &&
             out.color[1][2] == 0.0f && out.color[1][3] == 0.0f);

    /* Refused: a version past 1.1, a modifier other than negate, a0 read
     * as a source, a relative input. */
    v11_begin();
    v11_code[0] = 0xfffe0200ul;
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_UNSUPPORTED);
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_code[v11_n++] = 0x82000000ul | (T_IN << 28) | (SW_XYZW << 16);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_UNSUPPORTED);
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_ADDR, 0u, SW_XYZW, 0, 0);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_UNSUPPORTED);
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_IN, 0u, SW_XYZW, 0, 1);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_UNSUPPORTED);
    /* No END: malformed. */
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_INVALID_ARGUMENT);

    /* A declaration: two streams, a skip, a colour and shorts, and two
     * constants of its own. */
    {
        v9x_u32 decl[] = {
            0x20000000ul,                                   /* stream 0 */
            0x40000000ul | (V9X_VS11_FLOAT3 << 16) | 0u,    /* v0 */
            0x50000000ul | (2ul << 16),                     /* skip 2 */
            0x40000000ul | (V9X_VS11_D3DCOLOR << 16) | 5u,  /* v5 */
            0x20000003ul,                                   /* stream 3 */
            0x40000000ul | (V9X_VS11_SHORT2 << 16) | 7u,    /* v7 */
            0x80000000ul | (2ul << 25) | 4u,                /* c4, c5 */
            0x3f800000ul, 0ul, 0ul, 0ul,
            0ul, 0x40000000ul, 0ul, 0ul,
            0xfffffffful
        };

        V11CHECK(v9x_vs11_parse(decl, sizeof(decl) / 4u, 0, 0ul, &p) ==
                 V9X_STATUS_OK);
        V11CHECK(p.elements == 3ul && p.streams == 0x9ul);
        V11CHECK(p.element[0].offset == 0ul && p.element[0].reg == 0ul);
        V11CHECK(p.element[1].offset == 20ul && p.element[1].reg == 5ul &&
                 p.element[1].stream == 0ul);
        V11CHECK(p.element[2].stream == 3ul && p.element[2].offset == 0ul);
        V11CHECK(p.stream_bytes[0] == 24ul && p.stream_bytes[3] == 4ul);
        V11CHECK(p.defined[0] == 0x30ul && p.value[4][0] == 1.0f &&
                 p.value[5][1] == 2.0f && p.version == 0ul);
    }
    bytes[0] = 0x10u; bytes[1] = 0x20u; bytes[2] = 0xffu; bytes[3] = 0x00u;
    v9x_vs11_fetch(V9X_VS11_D3DCOLOR, bytes, f);
    V11CHECK(f[0] == 1.0f && v11_near(f[1], 32.0f / 255.0f) &&
             v11_near(f[2], 16.0f / 255.0f) && f[3] == 0.0f);
    bytes[0] = 0xfeu; bytes[1] = 0xffu; bytes[2] = 0x03u; bytes[3] = 0x00u;
    v9x_vs11_fetch(V9X_VS11_SHORT2, bytes, f);
    V11CHECK(f[0] == -2.0f && f[1] == 3.0f && f[2] == 0.0f && f[3] == 1.0f);
    v9x_vs11_fetch(V9X_VS11_UBYTE4, bytes, f);
    V11CHECK(f[0] == 254.0f && f[1] == 255.0f && f[2] == 3.0f &&
             f[3] == 0.0f);
}

#define V11_WORDS 16384u
static v9x_u32 v11_words[V11_WORDS];

static float v11_sat(float x)
{
    if (!(x > 0.0f)) {
        return 0.0f;
    }
    return x > 1.0f ? 1.0f : x;
}

/*
 * The kernel for p against the interpreter over `pairs` pairs of random
 * vertices: the URB message (header, VUE header, position, colours, the
 * four texture slots) for both vertices. inputs_fn may fill the inputs
 * (whole-number indices for a0, say); null for random floats.
 */
typedef void (*v11_inputs_fn)(float (*v)[4], v9x_u32 vertex);

/* A pulling kernel's constants (2026-12-22): texel u = base + k is ck,
 * read by ld with v, r and lod 0; anything else counted as a fault. */
#define V11_PULL_BASE 37u
static v9x_u32 v11_pull_faults;
static v9x_u32 v11_pull_count;

static void v11_pull_sample(void *user, v9x_u32 sampler, v9x_u32 bti,
                            v9x_u32 count, const float *coords,
                            float rgba[4])
{
    struct v9x_hsw_sim *sim = (struct v9x_hsw_sim *)user;
    v9x_u32 u = v9x_hsw_sim_bits(coords[0]);
    v9x_u32 j;

    if (sim->sample_type != 7u || bti != V9X_HSW_VS11_PULL_ENTRY ||
        sampler != 0u || count != 4u || v9x_hsw_sim_bits(coords[1]) != 0u ||
        v9x_hsw_sim_bits(coords[2]) != 0u ||
        v9x_hsw_sim_bits(coords[3]) != 0u || u < V11_PULL_BASE ||
        u - V11_PULL_BASE >= v11_pull_count) {
        ++v11_pull_faults;
        for (j = 0u; j < 4u; ++j) {
            rgba[j] = 0.0f;
        }
        return;
    }
    for (j = 0u; j < 4u; ++j) {
        rgba[j] = v11_c[u - V11_PULL_BASE][j];
    }
}

static void v11_compare(const char *name, const V9X_VS11_PROGRAM *p,
                        const struct v9x_hsw_vs11_options *o,
                        v9x_u32 pairs, v11_inputs_fn inputs_fn)
{
    struct v9x_hsw_vs11_kernel k;
    struct v9x_hsw_sim sim;
    v9x_u32 pair;
    v9x_u32 failed = 0u;

    if (v9x_intel_hsw_vs11_build(p, o, v11_words, V11_WORDS, &k) !=
        V9X_STATUS_OK) {
        printf("FAIL %s: does not build\n", name);
        ++v11_failures;
        return;
    }
    for (pair = 0u; pair < pairs && failed == 0u; ++pair) {
        V9X_VS11_OUTPUT want[2];
        v9x_u32 vtx;
        v9x_u32 i;
        v9x_u32 j;

        for (vtx = 0u; vtx < 2u; ++vtx) {
            for (i = 0u; i < V9X_VS11_INPUTS; ++i) {
                for (j = 0u; j < 4u; ++j) {
                    v11_v[vtx][i][j] = v11_random(-2.0f, 2.0f);
                }
            }
            if (inputs_fn != 0) {
                inputs_fn(v11_v[vtx], vtx);
            }
            v9x_vs11_run(p, (const float (*)[4])v11_c,
                         (const float (*)[4])v11_v[vtx], &want[vtx]);
            /* The same for the GeForce RTX 3080's translation, and the
             * GT 630's. */
            v11_failures += v9x_gf108_check_vs11(
                name, p, (const float (*)[4])v11_c,
                (const float (*)[4])v11_v[vtx], o->texture_from, o->fog,
                v11_tolerance);
            v11_failures += v9x_ga102_check_vs11(
                name, p, (const float (*)[4])v11_c,
                (const float (*)[4])v11_v[vtx], o->texture_from, o->fog,
                v11_tolerance);
        }
        memset(&sim, 0, sizeof(sim));
        sim.mask = 0xffu;
        sim.grf[0][0] = 0x11u;
        sim.grf[0][1] = 0x22u;
        sim.grf[0][5] = 0x5u;
        for (i = 0u; i < k.constants; ++i) {
            for (j = 0u; j < 4u; ++j) {
                sim.grf[1u + i / 2u][(i % 2u) * 4u + j] =
                    v9x_hsw_sim_bits(v11_c[k.packed ? k.map[i] : i][j]);
            }
        }
        if (k.pull) {
            sim.grf[1u + k.pull_slot / 2u][(k.pull_slot % 2u) * 4u] =
                V11_PULL_BASE;
            sim.sample = v11_pull_sample;
            sim.sample_user = &sim;
            v11_pull_count = k.pull_constants;
            v11_pull_faults = 0u;
        }
        for (i = 0u; i < k.inputs; ++i) {
            for (vtx = 0u; vtx < 2u; ++vtx) {
                for (j = 0u; j < 4u; ++j) {
                    sim.grf[1u + k.constant_grfs + i][vtx * 4u + j] =
                        v9x_hsw_sim_bits(v11_v[vtx][i][j]);
                }
            }
        }
        if (v9x_hsw_sim_run(&sim, v11_words, k.dwords) != 1 ||
            sim.error || sim.urb_slots != k.outputs ||
            (k.pull && v11_pull_faults != 0u)) {
            printf("FAIL %s: the kernel did not run to its end (error %d)\n",
                   name, sim.error);
            ++v11_failures;
            return;
        }
        for (vtx = 0u; vtx < 2u; ++vtx) {
            for (j = 0u; j < 4u; ++j) {
                float got[14];
                float exp8[14];
                v9x_u32 s;

                /* Slot 0 the VUE header, 1 the position, then the clip
                 * distances' two when there are planes. */
                v9x_u32 a0 = o->clip != 0u ? 4u : 2u;

                got[0] = v9x_hsw_sim_float(sim.urb[1][vtx * 4u + j]);
                exp8[0] = want[vtx].position[j];
                got[1] = v9x_hsw_sim_float(sim.urb[a0][vtx * 4u + j]);
                exp8[1] = v11_sat(want[vtx].color[0][j]);
                got[2] = v9x_hsw_sim_float(sim.urb[a0 + 1u][vtx * 4u + j]);
                exp8[2] = v11_sat(o->fog && j == 3u &&
                                          o->wide != V9X_HSW_VS11_WIDE9
                                      ? want[vtx].fog
                                      : want[vtx].color[1][j]);
                got[11] = 0.0f;
                exp8[11] = 0.0f;
                if (o->wide == V9X_HSW_VS11_WIDE9) {
                    got[11] = v9x_hsw_sim_float(
                        sim.urb[a0 + 10u][vtx * 4u + j]);
                    exp8[11] = o->fog ? v11_sat(want[vtx].fog) : 1.0f;
                }
                for (s = 0u; s < 8u; ++s) {
                    if (s + 4u >= k.outputs ||
                        (s >= 4u && o->wide != V9X_HSW_VS11_WIDE9)) {
                        got[3u + s] = 0.0f;
                        exp8[3u + s] = 0.0f;
                        continue;
                    }
                    got[3u + s] = v9x_hsw_sim_float(
                        sim.urb[a0 + 2u + s][vtx * 4u + j]);
                    exp8[3u + s] = o->texture_from[s] < V9X_VS11_TEXCOORDS
                        ? want[vtx].texture[o->texture_from[s]][j] : 0.0f;
                }
                if (o->clip != 0u) {
                    /* Distance k, oPos . plane k, in slot 2 + k / 4. */
                    for (s = 0u; s < 6u; ++s) {
                        float d = 0.0f;
                        v9x_u32 c;

                        if (((o->clip >> s) & 1u) == 0u || j != s % 4u) {
                            continue;
                        }
                        for (c = 0u; c < 4u; ++c) {
                            d += want[vtx].position[c] *
                                 v9x_hsw_sim_float(o->plane[s][c]);
                        }
                        if (!v11_near(v9x_hsw_sim_float(
                                          sim.urb[2u + s / 4u][vtx * 4u + j]),
                                      d)) {
                            printf("FAIL %s: clip distance %u\n", name,
                                   (unsigned int)s);
                            ++failed;
                        }
                    }
                }
                for (s = 0u; s < 12u; ++s) {
                    if (!v11_near(got[s], exp8[s])) {
                        if (failed < 4u) {
                            printf("FAIL %s: pair %u vertex %u output %u.%c "
                                   "%g, the interpreter %g\n",
                                   name, (unsigned int)pair,
                                   (unsigned int)vtx, (unsigned int)s,
                                   "xyzw"[j], (double)got[s],
                                   (double)exp8[s]);
                        }
                        ++failed;
                    }
                }
            }
        }
    }
    if (failed != 0u) {
        ++v11_failures;
    }
}

/* Whole-number indices in v3 and v4 for the skinning programs: 0, 3, 6
 * up to 27, as three-row matrices. */
static void v11_indices(float (*v)[4], v9x_u32 vertex)
{
    v9x_u32 j;

    (void)vertex;
    for (j = 0u; j < 4u; ++j) {
        v[3][j] = (float)(3u * (v9x_u32)v11_random(0.0f, 9.99f)) +
                  v11_random(0.0f, 0.9f);
        v[4][j] = (float)(3u * (v9x_u32)v11_random(0.0f, 9.99f));
    }
}

/* Small non-negative inputs, for programs whose a0 any input may set:
 * c[a0.x + n] past c0-c95 is the interpreter's zeros but the kernel's
 * clamped constant, and Direct3D leaves it undefined. */
static void v11_small(float (*v)[4], v9x_u32 vertex)
{
    v9x_u32 i;
    v9x_u32 j;

    (void)vertex;
    for (i = 0u; i < V9X_VS11_INPUTS; ++i) {
        for (j = 0u; j < 4u; ++j) {
            v[i][j] = v11_random(0.0f, 2.9f);
        }
    }
}

static void v11_random_constants(void)
{
    v9x_u32 i;
    v9x_u32 j;

    for (i = 0u; i < V9X_VS_CONSTANTS_MAX; ++i) {
        for (j = 0u; j < 4u; ++j) {
            v11_c[i][j] = v11_random(-1.5f, 1.5f);
        }
    }
}

static void v11_kernel_tests(void)
{
    static V9X_VS11_PROGRAM p;
    struct v9x_hsw_vs11_options o;
    v9x_u32 d = v11_decl_floats(8u);
    v9x_u32 op;

    memset(&o, 0, sizeof(o));
    o.texture_from[0] = 0u;
    o.texture_from[1] = 1u;
    o.texture_from[2] = 2u;
    o.texture_from[3] = 3u;
    o.wide = 1u;
    v11_random_constants();

    /* Every two-source arithmetic instruction into oT0, with a negated and
     * swizzled source, and a masked write over a default. */
    for (op = V9X_VS11_ADD; op <= V9X_VS11_SGE; ++op) {
        char name[32];

        if (op == V9X_VS11_MAD || op == V9X_VS11_RCP ||
            op == V9X_VS11_RSQ) {
            continue;
        }
        v11_begin();
        v11_op(V9X_VS11_M4X4); v11_dst(T_RAST, 0u, 0xfu);
        v11_src(T_IN, 0u, SW_XYZW, 0, 0); v11_src(T_CONST, 0u, SW_XYZW, 0, 0);
        v11_op(op); v11_dst(T_TEX, 0u, 0xbu);
        v11_src(T_IN, 1u, SW(2, 0, 3, 1), 0, 0);
        v11_src(T_CONST, 7u, SW_XYZW, 1, 0);
        v11_op(op); v11_dst(T_TEMP, 3u, 0xfu);
        v11_src(T_IN, 2u, SW_XYZW, 1, 0); v11_src(T_IN, 3u, SW(1, 1, 2, 0), 0, 0);
        v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 1u, 0xfu);
        v11_src(T_TEMP, 3u, SW_XYZW, 0, 0);
        v11_end();
        V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
        sprintf(name, "binary %u", (unsigned int)op);
        v11_compare(name, &p, &o, 8u, 0);
    }

    /* mad and the scalar and special instructions; each source replicated
     * or swizzled, one result per texture slot, the same register as
     * source and destination. */
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MAD); v11_dst(T_TEMP, 0u, 0x7u);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0); v11_src(T_CONST, 4u, SW(3, 2, 1, 0), 1, 0);
    v11_src(T_IN, 2u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MAD); v11_dst(T_TEMP, 0u, 0xfu);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0); v11_src(T_IN, 3u, SW_XYZW, 0, 0);
    v11_src(T_TEMP, 0u, SW(1, 1, 1, 1), 1, 0);
    v11_op(V9X_VS11_RCP); v11_dst(T_TEX, 0u, 0x3u);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_RSQ); v11_dst(T_TEX, 0u, 0xcu);
    v11_src(T_IN, 4u, SW(2, 2, 2, 2), 1, 0);
    v11_op(V9X_VS11_EXPP); v11_dst(T_TEX, 1u, 0xfu);
    v11_src(T_IN, 5u, SW(1, 1, 1, 1), 0, 0);
    v11_op(V9X_VS11_LOGP); v11_dst(T_TEX, 2u, 0xfu);
    v11_src(T_IN, 5u, SW_XYZW, 1, 0);
    v11_op(V9X_VS11_LIT); v11_dst(T_TEX, 3u, 0xfu);
    v11_src(T_IN, 6u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DST); v11_dst(T_ATTR, 0u, 0xfu);
    v11_src(T_IN, 6u, SW_XYZW, 0, 0); v11_src(T_IN, 7u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_FRC); v11_dst(T_ATTR, 1u, 0x7u);
    v11_src(T_TEMP, 0u, SW(3, 0, 1, 2), 0, 0);
    v11_op(V9X_VS11_EXP); v11_dst(T_RAST, 1u, 0x1u);
    v11_src(T_IN, 7u, SW(0, 0, 0, 0), 1, 0);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
    v11_compare("special", &p, &o, 8u, 0);
    o.wide = 0u;
    v11_compare("special, four attributes", &p, &o, 4u, 0);
    o.wide = 1u;
    o.fog = 1u;
    v11_compare("special, fog", &p, &o, 4u, 0);
    /* The DirectX 9 form: eleven attributes and a pad, with fog and
     * without, the sets shuffled; not with clip planes or points. */
    {
        struct v9x_hsw_vs11_options w = o;
        struct v9x_hsw_vs11_kernel k;
        v9x_u32 s;

        w.wide = V9X_HSW_VS11_WIDE9;
        for (s = 0u; s < 8u; ++s) {
            w.texture_from[s] = (v9x_u8)(7u - s);
        }
        v11_compare("special, wide9 fog", &p, &w, 6u, 0);
        w.fog = 0u;
        v11_compare("special, wide9", &p, &w, 6u, 0);
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &w, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_OK &&
                 k.outputs == 14u);
        /* With user planes: sixteen slots in two writes. */
        w.clip = 0x23u;
        for (s = 0u; s < 6u; ++s) {
            v9x_u32 c;

            for (c = 0u; c < 4u; ++c) {
                w.plane[s][c] = v9x_hsw_sim_bits(v11_random(-1.0f, 1.0f));
            }
        }
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &w, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_OK &&
                 k.outputs == 16u);
        v11_compare("special, wide9 clip", &p, &w, 6u, 0);
        w.fog = 1u;
        v11_compare("special, wide9 clip fog", &p, &w, 6u, 0);
        w.fog = 0u;
        w.clip = 0u;
        w.points = 1u;
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &w, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_UNSUPPORTED);
    }
    o.fog = 0u;

    /* The macros, into the source register of the matrix (aliased) and
     * not, from constants and from temporaries. */
    v11_begin();
    v11_op(V9X_VS11_M4X4); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0); v11_src(T_CONST, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEMP, 4u, 0xfu);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEMP, 5u, 0xfu);
    v11_src(T_IN, 2u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEMP, 6u, 0xfu);
    v11_src(T_IN, 3u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_M4X3); v11_dst(T_TEX, 0u, 0x7u);
    v11_src(T_IN, 1u, SW_XYZW, 0, 0); v11_src(T_CONST, 4u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_M3X4); v11_dst(T_TEX, 1u, 0xfu);
    v11_src(T_IN, 2u, SW_XYZW, 1, 0); v11_src(T_CONST, 8u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_M3X3); v11_dst(T_TEMP, 5u, 0x7u);
    v11_src(T_IN, 3u, SW_XYZW, 0, 0); v11_src(T_TEMP, 4u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_M3X2); v11_dst(T_TEX, 2u, 0x3u);
    v11_src(T_TEMP, 5u, SW_XYZW, 0, 0); v11_src(T_CONST, 20u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 3u, 0xfu);
    v11_src(T_TEMP, 5u, SW_XYZW, 0, 0);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
    v11_compare("macros", &p, &o, 8u, 0);

    /* Skinning by a0 as the benchmarks write it: two bones from v3's x
     * and y, three rows each, the weights in v2; a far offset (c[a0.x +
     * 60], past the address immediate) and a texture slot remapped. */
    v11_begin();
    v11_op(V9X_VS11_MOV); v11_dst(T_ADDR, 0u, 0x1u);
    v11_src(T_IN, 3u, SW(0, 0, 0, 0), 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 0u, 0x1u);
    v11_src(T_CONST, 0u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 0u, 0x2u);
    v11_src(T_CONST, 1u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 0u, 0x4u);
    v11_src(T_CONST, 2u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_ADDR, 0u, 0x1u);
    v11_src(T_IN, 3u, SW(1, 1, 1, 1), 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 1u, 0x1u);
    v11_src(T_CONST, 0u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 1u, 0x2u);
    v11_src(T_CONST, 1u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_DP4); v11_dst(T_TEMP, 1u, 0x4u);
    v11_src(T_CONST, 2u, SW_XYZW, 0, 1); v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MUL); v11_dst(T_TEMP, 0u, 0x7u);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0); v11_src(T_IN, 2u, SW(0, 0, 0, 0), 0, 0);
    v11_op(V9X_VS11_MAD); v11_dst(T_TEMP, 0u, 0x7u);
    v11_src(T_TEMP, 1u, SW_XYZW, 0, 0); v11_src(T_IN, 2u, SW(1, 1, 1, 1), 0, 0);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEMP, 0u, 0x8u);
    v11_src(T_IN, 0u, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_M4X4); v11_dst(T_RAST, 0u, 0xfu);
    v11_src(T_TEMP, 0u, SW_XYZW, 0, 0); v11_src(T_CONST, 30u, SW_XYZW, 0, 1);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 5u, 0xfu);
    v11_src(T_CONST, 60u, SW(3, 2, 1, 0), 1, 1);
    v11_op(V9X_VS11_MOV); v11_dst(T_TEX, 0u, 0xfu);
    v11_src(T_CONST, 1u, SW_XYZW, 0, 1);
    v11_end();
    V11CHECK(v11_parse(&p, d) == V9X_STATUS_OK);
    o.texture_from[2] = 5u;
    o.texture_from[3] = V9X_HSW_VS11_NO_TEXTURE;
    v11_compare("skinning", &p, &o, 12u, v11_indices);
}

/* V9XVS.LOG's shaders, when V9X_VS11_CENSUS names one. */
/* Direct3D 9's halves of a 1.1 shader (v9x_vs11_parse9). */
static v9x_u8 v11_elements[8 * 8];
static v9x_u32 v11_element_n;

static void v11_element(v9x_u32 stream, v9x_u32 offset, v9x_u32 type,
                        v9x_u32 usage, v9x_u32 index)
{
    v9x_u8 *e = v11_elements + 8u * v11_element_n++;

    e[0] = (v9x_u8)stream;
    e[1] = 0u;
    e[2] = (v9x_u8)offset;
    e[3] = (v9x_u8)(offset >> 8);
    e[4] = (v9x_u8)type;
    e[5] = 0u;
    e[6] = (v9x_u8)usage;
    e[7] = (v9x_u8)index;
}

static void v11_dcl(v9x_u32 usage, v9x_u32 index, v9x_u32 reg)
{
    v11_op(31ul);
    v11_code[v11_n++] = 0x80000000ul | usage | (index << 16);
    v11_dst(T_IN, reg, 15ul);
}

/* oPos = c4 * v0, oD0 = v5, oT0 = v7 + c[a0.x + 8]. */
static void v11_shader9_body(void)
{
    v11_op(V9X_VS11_MOV);
    v11_dst(T_ADDR, 0ul, 1ul);
    v11_src(T_CONST, 5ul, SW(0, 0, 0, 0), 0, 0);
    v11_op(V9X_VS11_MUL);
    v11_dst(T_RAST, 0ul, 15ul);
    v11_src(T_IN, 0ul, SW_XYZW, 0, 0);
    v11_src(T_CONST, 4ul, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_MOV);
    v11_dst(T_ATTR, 0ul, 15ul);
    v11_src(T_IN, 5ul, SW_XYZW, 0, 0);
    v11_op(V9X_VS11_ADD);
    v11_dst(T_TEX, 0ul, 15ul);
    v11_src(T_IN, 7ul, SW_XYZW, 0, 0);
    v11_src(T_CONST, 8ul, SW_XYZW, 0, 1);
    v11_end();
}

static v9x_status v11_parse9(V9X_VS11_PROGRAM *p)
{
    static v9x_u32 scratch[512];

    return v9x_vs11_parse9(v11_elements, v11_element_n, v11_code, v11_n,
                           scratch, 512u, p);
}

static void v11_parse9_tests(void)
{
    static V9X_VS11_PROGRAM eight;
    static V9X_VS11_PROGRAM nine;
    static v9x_u32 decl[] = {
        0x20000000ul,                                   /* STREAM 0 */
        0x40000000ul | (V9X_VS11_FLOAT3 << 16) | 0ul,
        0x40000000ul | (V9X_VS11_D3DCOLOR << 16) | 5ul,
        0x20000001ul,                                   /* STREAM 1 */
        0x50000000ul | (2ul << 16),                     /* skip 8 bytes */
        0x40000000ul | (V9X_VS11_FLOAT2 << 16) | 7ul,
        0x82000004ul, 0x3f800000ul, 0x40000000ul, 0xbf800000ul, 0ul,
        0xfffffffful
    };
    static const v9x_u32 tail[] = { 0x0002fffeul, 0x80000000ul, 0x1234ul };
    v9x_u32 i;

    v11_begin();
    v11_shader9_body();
    V11CHECK(v9x_vs11_parse(decl, sizeof(decl) / sizeof(decl[0]), v11_code,
                            v11_n, &eight) == V9X_STATUS_OK);

    /* The same shader as Direct3D 9 gives it: the elements in another
     * order with one the shader does not read, a comment, the inputs named
     * by usage, c4 by a def whose second float has bit 31. */
    v11_element_n = 0u;
    v11_element(1ul, 8ul, V9X_VS11_FLOAT2, 5ul, 0ul);       /* TEXCOORD0 */
    v11_element(0ul, 16ul, V9X_VS11_FLOAT3, 3ul, 0ul);      /* NORMAL */
    v11_element(0ul, 0ul, V9X_VS11_FLOAT3, 0ul, 0ul);       /* POSITION */
    v11_element(0ul, 12ul, V9X_VS11_D3DCOLOR, 10ul, 0ul);   /* COLOR0 */
    v11_element(0xfful, 0ul, 17ul, 0ul, 0ul);               /* END */
    v11_begin();
    for (i = 0u; i < 3u; ++i) {
        v11_code[v11_n++] = tail[i];
    }
    v11_dcl(0ul, 0ul, 0ul);
    v11_dcl(10ul, 0ul, 5ul);
    v11_dcl(5ul, 0ul, 7ul);
    v11_op(81ul);
    v11_dst(T_CONST, 4ul, 15ul);
    v11_code[v11_n++] = 0x3f800000ul;
    v11_code[v11_n++] = 0x40000000ul;
    v11_code[v11_n++] = 0xbf800000ul;
    v11_code[v11_n++] = 0ul;
    v11_shader9_body();
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_OK);
    V11CHECK(memcmp(&eight, &nine, sizeof(eight)) == 0);

    /* Direct3D 9's UBYTE4N (8) is taken since the vs_3_0 claim
     * (2026-12-22); UDEC3 (13) is not; and a method. */
    v11_elements[8 * 3 + 4] = 8u;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_OK);
    v11_elements[8 * 3 + 4] = 13u;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_UNSUPPORTED);
    {
        static const v9x_u8 half[4] = { 0x00u, 0x3cu, 0x00u, 0xc0u };
        static const v9x_u8 shorts[8] = { 0xffu, 0x7fu, 0x01u, 0x80u,
                                          0x00u, 0x00u, 0x00u, 0x00u };
        float f[4];

        v9x_vs11_fetch(V9X_VS11_FLOAT16_2, half, f);
        V11CHECK(f[0] == 1.0f && f[1] == -2.0f && f[2] == 0.0f &&
                 f[3] == 1.0f);
        v9x_vs11_fetch(V9X_VS11_SHORT2N, shorts, f);
        V11CHECK(f[0] == 1.0f && f[1] == -1.0f && f[3] == 1.0f);
        v9x_vs11_fetch(V9X_VS11_UBYTE4N, shorts, f);
        V11CHECK(f[0] == 1.0f && v11_near(f[1], 127.0f / 255.0f) &&
                 v11_near(f[3], 128.0f / 255.0f));
    }
    v11_elements[8 * 3 + 4] = (v9x_u8)V9X_VS11_D3DCOLOR;
    v11_elements[8 * 3 + 5] = 1u;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_UNSUPPORTED);
    v11_elements[8 * 3 + 5] = 0u;
    /* An input the shader reads that no element gives. */
    v11_elements[8 * 3 + 7] = 1u;                           /* COLOR1 */
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_UNSUPPORTED);
    v11_elements[8 * 3 + 7] = 0u;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_OK);
    /* Cut short, and 2.0. */
    --v11_n;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_INVALID_ARGUMENT);
    ++v11_n;
    v11_code[0] = 0xfffe0200ul;
    V11CHECK(v11_parse9(&nine) == V9X_STATUS_UNSUPPORTED);
}

/* vs_2_0 tokens: an instruction carries its length; a relative constant
 * is followed by its address register. */
static v9x_u32 v20_at;

static void v20_begin(void)
{
    v11_n = 0u;
    v11_code[v11_n++] = 0xfffe0200ul;
}

static void v20_op(v9x_u32 opcode)
{
    v20_at = v11_n;
    v11_code[v11_n++] = opcode;
}

/* The instruction's length, once its operands are in. */
static void v20_done(void)
{
    v11_code[v20_at] |= (v11_n - v20_at - 1u) << 24;
}

/* A register of any file: the type's high bits are at 12:11. */
static void v20_reg(v9x_u32 file, v9x_u32 index, v9x_u32 field)
{
    v11_code[v11_n++] = 0x80000000ul | ((file & 7ul) << 28) |
                        ((file >> 3) << 11) | (field << 16) | index;
}

static void v20_dst(v9x_u32 file, v9x_u32 index, v9x_u32 mask)
{
    v20_reg(file, index, mask);
}

static void v20_src(v9x_u32 file, v9x_u32 index, v9x_u32 swizzle, int negate)
{
    v20_reg(file, index, swizzle | (negate ? 0x100ul : 0ul));
}

/* c[file 0.component + index]: file a0 (3) or aL (15). */
static void v20_rel(v9x_u32 index, v9x_u32 swizzle, v9x_u32 file,
                    v9x_u32 component)
{
    v20_reg(T_CONST, index, swizzle);
    v11_code[v11_n - 1u] |= 0x2000ul;
    v20_reg(file, 0ul, component * 0x55ul);
}

static void v20_dcl(v9x_u32 usage, v9x_u32 index, v9x_u32 reg)
{
    v20_op(31ul);
    v11_code[v11_n++] = 0x80000000ul | usage | (index << 16);
    v20_dst(T_IN, reg, 15ul);
    v20_done();
}

/* One instruction of one or two sources, registers unswizzled. */
static void v20_two(v9x_u32 opcode, v9x_u32 file, v9x_u32 index,
                    v9x_u32 mask, v9x_u32 a_file, v9x_u32 a,
                    v9x_u32 b_file, v9x_u32 b)
{
    v20_op(opcode);
    v20_dst(file, index, mask);
    v20_src(a_file, a, SW_XYZW, 0);
    if (b_file != 0xfful) {
        v20_src(b_file, b, SW_XYZW, 0);
    }
    v20_done();
}

static V9X_VS20_FLOW v20_flow;

static v9x_status v20_parse(V9X_VS11_PROGRAM *p)
{
    static V9X_SM_INST work[640];
    v9x_u32 i;

    v11_element_n = 0u;
    for (i = 0u; i < 4u; ++i) {
        v11_element(0ul, 16u * i, V9X_VS11_FLOAT4, 5ul, i);
    }
    return v9x_vs20_parse9(v11_elements, v11_element_n, v11_code, v11_n,
                           &v20_flow, work, 640u, p);
}

static void v20_inputs(void)
{
    v9x_u32 i;

    for (i = 0u; i < 4u; ++i) {
        v20_dcl(5ul, i, i);
    }
}

#define NOSRC 0xfful, 0ul

static void v20_tests(void)
{
    static V9X_VS11_PROGRAM p;
    struct v9x_hsw_vs11_options o;
    struct v9x_hsw_vs11_kernel k;
    V9X_VS11_OUTPUT out;
    v9x_u32 i;

    memset(&o, 0, sizeof(o));
    memset(&v20_flow, 0, sizeof(v20_flow));
    o.wide = V9X_HSW_VS11_WIDE9;
    for (i = 0u; i < 8u; ++i) {
        o.texture_from[i] = (v9x_u8)i;
    }
    v11_random_constants();

    /* The instructions 1.1 lacks, one a coordinate set, two of them onto
     * their own source; c200 past what 1.1 reads. */
    v20_begin();
    v20_inputs();
    v20_two(V9X_VS11_MOV, T_RAST, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v20_two(V9X_VS11_ABS, T_TEX, 0ul, 15ul, T_IN, 1ul, NOSRC);
    v20_two(V9X_VS11_CRS, T_TEX, 1ul, 7ul, T_IN, 1ul, T_IN, 2ul);
    v20_op(V9X_VS11_LRP);
    v20_dst(T_TEX, 2ul, 15ul);
    v20_src(T_IN, 0ul, SW(3, 2, 1, 0), 0);
    v20_src(T_IN, 1ul, SW_XYZW, 1);
    v20_src(T_CONST, 200ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_NRM, T_TEX, 3ul, 15ul, T_IN, 2ul, NOSRC);
    v20_two(V9X_VS11_POW, T_TEX, 4ul, 15ul, T_IN, 1ul, T_IN, 2ul);
    v20_op(V9X_VS11_SGN);
    v20_dst(T_TEX, 5ul, 15ul);
    v20_src(T_IN, 3ul, SW_XYZW, 0);
    v20_src(T_TEMP, 8ul, SW_XYZW, 0);
    v20_src(T_TEMP, 9ul, SW_XYZW, 0);
    v20_done();
    v20_op(V9X_VS11_SINCOS);
    v20_dst(T_TEMP, 1ul, 3ul);
    v20_src(T_IN, 3ul, SW(1, 1, 1, 1), 0);
    v20_src(T_CONST, 10ul, SW_XYZW, 0);
    v20_src(T_CONST, 11ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 6ul, 15ul, T_TEMP, 1ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEMP, 2ul, 15ul, T_IN, 1ul, NOSRC);
    v20_two(V9X_VS11_CRS, T_TEMP, 2ul, 7ul, T_TEMP, 2ul, T_CONST, 201ul);
    v20_two(V9X_VS11_NRM, T_TEMP, 2ul, 15ul, T_TEMP, 2ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEX, 7ul, 15ul, T_TEMP, 2ul, NOSRC);
    /* From 2.0 expp is exp: one value in every component. */
    v20_two(V9X_VS11_EXPP, T_ATTR, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v11_end();
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK);
    V11CHECK(p.version == 0x200ul && p.constants == 256ul &&
             p.const_limit == 202ul && p.bools_used == 0ul &&
             p.ints_used == 0ul);
    v11_compare("vs_2_0 instructions", &p, &o, 12u, 0);
    V11CHECK(v9x_intel_hsw_vs11_build(&p, &o, v11_words, V11_WORDS, &k) ==
                 V9X_STATUS_OK &&
             k.packed == 1u && k.constants == 2u && k.map[0] == 200u &&
             k.map[1] == 201u);
    /* A zero vector's nrm is zero. */
    memset(v11_v, 0, sizeof(v11_v));
    v11_run(&p, &out);
    V11CHECK(out.texture[3][0] == 0.0f && out.texture[3][2] == 0.0f &&
             out.color[0][0] == 1.0f && out.color[0][3] == 1.0f);

    /* Static flow: a loop of i1 (3 turns, aL from 20 by 2) summing c[aL],
     * a rep of defi i0 (2) doubling, if !b3 and its else, a subroutine
     * called always and one by b5. */
    v20_begin();
    v20_inputs();
    v20_op(48ul);                       /* defi i0, 2, 0, 0, 0 */
    v20_dst(7ul, 0ul, 15ul);
    v11_code[v11_n++] = 2ul;
    v11_code[v11_n++] = 0ul;
    v11_code[v11_n++] = 0ul;
    v11_code[v11_n++] = 0ul;
    v20_done();
    v20_two(V9X_VS11_MOV, T_RAST, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEMP, 0ul, 15ul, T_IN, 1ul, NOSRC);
    v20_op(27ul);                       /* loop aL, i1 */
    v20_src(15ul, 0ul, SW_XYZW, 0);
    v20_src(7ul, 1ul, SW_XYZW, 0);
    v20_done();
    v20_op(V9X_VS11_ADD);
    v20_dst(T_TEMP, 0ul, 15ul);
    v20_src(T_TEMP, 0ul, SW_XYZW, 0);
    v20_rel(20ul, SW_XYZW, 15ul, 0ul);
    v20_done();
    v20_op(29ul);                       /* endloop */
    v20_done();
    v20_op(38ul);                       /* rep i0 */
    v20_src(7ul, 0ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_ADD, T_TEMP, 0ul, 15ul, T_TEMP, 0ul, T_TEMP, 0ul);
    v20_op(39ul);                       /* endrep */
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 0ul, 15ul, T_TEMP, 0ul, NOSRC);
    v20_op(40ul);                       /* if !b3 */
    v20_src(14ul, 3ul, SW_XYZW | 0xd00ul, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 1ul, 15ul, T_CONST, 1ul, NOSRC);
    v20_op(42ul);                       /* else */
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 1ul, 15ul, T_CONST, 2ul, NOSRC);
    v20_op(43ul);                       /* endif */
    v20_done();
    v20_op(25ul);                       /* call l0 */
    v20_src(18ul, 0ul, SW_XYZW, 0);
    v20_done();
    v20_op(26ul);                       /* callnz l1, b5 */
    v20_src(18ul, 1ul, SW_XYZW, 0);
    v20_src(14ul, 5ul, SW_XYZW, 0);
    v20_done();
    v20_op(28ul);                       /* ret */
    v20_done();
    v20_op(30ul);                       /* label l0 */
    v20_src(18ul, 0ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 2ul, 15ul, T_IN, 2ul, NOSRC);
    v20_op(28ul);
    v20_done();
    v20_op(30ul);                       /* label l1 */
    v20_src(18ul, 1ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_ADD, T_TEX, 3ul, 15ul, T_IN, 3ul, T_CONST, 3ul);
    v20_op(28ul);
    v20_done();
    v11_end();
    v20_flow.i[1][0] = 3;
    v20_flow.i[1][1] = 0;
    v20_flow.i[1][2] = 2;
    v20_flow.i[0][0] = 9;               /* the shader's defi stands */
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK);
    V11CHECK(p.bools_used == 0x28ul && p.ints_used == 0x2ul);
    v11_compare("vs_2_0 flow", &p, &o, 6u, 0);
    memset(v11_v, 0, sizeof(v11_v));
    v11_set(v11_v[0][1], 1.0f, 2.0f, 3.0f, 4.0f);
    v11_run(&p, &out);
    V11CHECK(v11_near(out.texture[0][1],
                      4.0f * (2.0f + v11_c[20][1] + v11_c[22][1] +
                              v11_c[24][1])));
    V11CHECK(out.texture[1][0] == v11_c[1][0] && out.texture[3][0] == 0.0f);
    v20_flow.b[3] = 1ul;
    v20_flow.b[5] = 1ul;
    v20_flow.i[1][0] = 0;
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK);
    v11_compare("vs_2_0 flow, the other way", &p, &o, 6u, 0);
    v11_run(&p, &out);
    V11CHECK(v11_near(out.texture[0][1], 4.0f * v11_v[0][1][1]));
    V11CHECK(out.texture[1][0] == v11_c[2][0] &&
             v11_near(out.texture[3][0], v11_v[0][3][0] + v11_c[3][0]));

    /* mova into three of a0's components, rounding, and constants by each:
     * the interpreter alone - 256 constants reached by a0 are more than
     * the kernel pushes. */
    v20_begin();
    v20_inputs();
    v20_two(V9X_VS11_MOV, T_RAST, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v20_two(V9X_VS11_MOVA, T_ADDR, 0ul, 7ul, T_IN, 1ul, NOSRC);
    for (i = 0u; i < 3u; ++i) {
        v20_op(V9X_VS11_MOV);
        v20_dst(T_TEX, i, 15ul);
        v20_rel(100ul + i, SW_XYZW, T_ADDR, i);
        v20_done();
    }
    v11_end();
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK && p.relative == 1ul);
    v11_set(v11_v[0][1], 1.6f, -3.4f, 140.0f, 0.0f);
    v11_run(&p, &out);
    V11CHECK(out.texture[0][0] == v11_c[102][0] &&
             out.texture[1][1] == v11_c[98][1] &&
             out.texture[2][2] == v11_c[242][2]);
    /* All 256 pulled (2026-12-22): nothing named directly, the base
     * alone pushed. */
    V11CHECK(v9x_intel_hsw_vs11_build(&p, &o, v11_words, V11_WORDS, &k) ==
                 V9X_STATUS_OK &&
             k.pull == 1u && k.pull_slot == 0u && k.constants == 1u &&
             k.pull_constants == 256u);
    v11_compare("mova, pulled", &p, &o, 8u, v11_small);
    /* Told the draws hold c0-c119 (options.reach): those pushed, and the
     * same answers while a0 stays inside them. */
    {
        struct v9x_hsw_vs11_options r = o;

        r.reach = 120u;
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &r, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_OK &&
                 k.constants == 120u && k.packed == 0u);
        v11_compare("mova, reach 120", &p, &r, 8u, v11_small);
        r.reach = 200u;
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &r, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_OK &&
                 k.pull == 1u && k.pull_constants == 200u);
        v11_compare("mova, reach 200 pulled", &p, &r, 8u, v11_small);
    }
    /* A skinning shader's shape, as 3DMark03's Mother Nature: bones by
     * a0.x from c150 up past the pushed 128, a matrix, constants named
     * directly beside them (pushed, packed), and a0 reloaded mid-way. */
    v20_begin();
    v20_inputs();
    v20_two(V9X_VS11_MOVA, T_ADDR, 0ul, 1ul, T_IN, 1ul, NOSRC);
    v20_op(V9X_VS11_M4X3);
    v20_dst(T_TEMP, 0ul, 7ul);
    v20_src(T_IN, 0ul, SW_XYZW, 0);
    v20_rel(150ul, SW_XYZW, T_ADDR, 0ul);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEMP, 0ul, 8ul, T_CONST, 4ul, NOSRC);
    v20_two(V9X_VS11_M4X4, T_RAST, 0ul, 15ul, T_TEMP, 0ul, T_CONST, 0ul);
    v20_op(V9X_VS11_MAD);
    v20_dst(T_TEX, 0ul, 15ul);
    v20_rel(190ul, SW_XYZW, T_ADDR, 0ul);
    v20_src(T_IN, 2ul, SW_XYZW, 0);
    v20_src(T_CONST, 5ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOVA, T_ADDR, 0ul, 1ul, T_IN, 3ul, NOSRC);
    v20_op(V9X_VS11_ADD);
    v20_dst(T_TEX, 1ul, 15ul);
    v20_rel(120ul, SW_XYZW, T_ADDR, 0ul);
    v20_src(T_CONST, 200ul, SW_XYZW, 0);
    v20_done();
    v11_end();
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK && p.relative == 1ul);
    {
        struct v9x_hsw_vs11_options r = o;

        r.reach = 201u;
        V11CHECK(v9x_intel_hsw_vs11_build(&p, &r, v11_words, V11_WORDS,
                                          &k) == V9X_STATUS_OK &&
                 k.pull == 1u && k.packed == 1u && k.constants == 8u &&
                 k.pull_slot == 7u && k.pull_constants == 201u);
        v11_compare("skinning, pulled", &p, &r, 12u, v11_small);
    }
    /* The same held to 96 constants, which it does push: a0's components
     * in turn, as a skinning shader's bones. */
    p.constants = 96ul;
    p.relative_low = 0;
    p.relative_high = 2;
    for (i = 0u; i < 3u; ++i) {
        p.inst[2u + i].src[0].index = (v9x_u8)i;
    }
    v11_compare("mova", &p, &o, 8u, v11_small);

    /* A saturated result is 3.0's; a loop past the program's room. */
    v20_begin();
    v20_inputs();
    v20_op(V9X_VS11_MOV);
    v20_dst(T_RAST, 0ul, 15ul | 0x10ul);
    v20_src(T_IN, 0ul, SW_XYZW, 0);
    v20_done();
    v11_end();
    V11CHECK(v20_parse(&p) != V9X_STATUS_OK);
    v20_begin();
    v20_inputs();
    v20_op(38ul);
    v20_src(7ul, 1ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_ADD, T_RAST, 0ul, 15ul, T_IN, 0ul, T_IN, 0ul);
    v20_op(39ul);
    v20_done();
    v11_end();
    v20_flow.i[1][0] = 255;
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK && p.count == 255ul);
    v20_flow.i[1][0] = 2000;
    V11CHECK(v20_parse(&p) == V9X_STATUS_UNSUPPORTED);
}

/* vs_3_0 (2026-12-22): its version, an output's dcl, and the files the
 * flow control names. */
#define T_PRED  19ul
#define T_LOOP  15ul
#define T_INT   7ul
#define T_LABEL 18ul
#define P_BIT   0x10000000ul
#define NOT_MOD 0xd00ul     /* a source's field: mod 13 at 27:24 */

static void v30_begin(void)
{
    v11_n = 0u;
    v11_code[v11_n++] = 0xfffe0300ul;
}

static void v30_out(v9x_u32 usage, v9x_u32 index, v9x_u32 reg,
                    v9x_u32 mask)
{
    v20_op(31ul);
    v11_code[v11_n++] = 0x80000000ul | usage | (index << 16);
    v20_dst(T_TEX, reg, mask);
    v20_done();
}

/* One comparison instruction: opcode with its control at 23:16. */
static void v30_cmp(v9x_u32 opcode, v9x_u32 cmp)
{
    v20_op(opcode | (cmp << 16));
}

/* The program below, in C, for one vertex: what its outputs must be. */
static void v30_expect(const float (*v)[4], V9X_VS11_OUTPUT *e)
{
    const float (*c)[4] = (const float (*)[4])v11_c;
    float r1[4];
    float r2[4];
    int p0[4];
    v9x_u32 i;
    v9x_u32 j;

    memset(e, 0, sizeof(*e));
    for (j = 0u; j < 4u; ++j) {
        p0[j] = v[2][j] < c[3][j];
    }
    for (j = 0u; j < 4u; ++j) {
        e->position[j] = v[0][j];
        e->color[0][j] = v11_sat(v[1][0] > c[0][0] ? c[1][j] : c[2][j]);
        e->color[1][j] = 0.0f;
        e->texture[2][j] = p0[j] ? c[5][j] : c[4][j];
        e->texture[4][j] = !p0[1] ? c[12][j] : c[11][j];
        r1[j] = c[6][j];
        r2[j] = c[10][j];
    }
    for (i = 0u; i < 4u; ++i) {
        for (j = 0u; j < 4u; ++j) {
            r1[j] += c[7][j];
        }
        if (r1[0] >= v[3][0]) {
            break;
        }
    }
    for (i = 0u; i < 3u && !(v[2][1] < c[8][0]); ++i) {
        for (j = 0u; j < 4u; ++j) {
            r2[j] += c[9][j];
        }
    }
    e->texture[0][0] = r1[0];
    e->texture[0][1] = r1[1];
    e->texture[1][0] = r1[2];
    e->texture[1][1] = r1[3];
    for (j = 0u; j < 4u; ++j) {
        e->texture[3][j] = r2[j];
    }
    e->fog = 1.0f;
}

static void v30_tests(void)
{
    static V9X_VS11_PROGRAM p;
    struct v9x_hsw_vs11_options o;
    struct v9x_hsw_vs11_kernel k;
    V9X_VS11_OUTPUT out;
    V9X_VS11_OUTPUT want;
    v9x_u32 n;
    v9x_u32 j;
    v9x_u32 bad = 0u;

    memset(&o, 0, sizeof(o));
    memset(&v20_flow, 0, sizeof(v20_flow));
    o.wide = V9X_HSW_VS11_WIDE9;
    for (j = 0u; j < 8u; ++j) {
        o.texture_from[j] = (v9x_u8)j;
    }
    v11_random_constants();

    /*
     * if_gt and else; mov_sat; setp_lt and a predicated mov, one under
     * !p0.y; a loop whose break_ge each vertex takes at its own turn; a
     * rep left by a break inside an if; texcoord 0 and 1 packed in o1, a
     * NORMAL in o4 nothing reads.
     */
    v30_begin();
    v20_inputs();
    v30_out(0ul, 0ul, 0ul, 15ul);       /* position o0 */
    v30_out(5ul, 0ul, 1ul, 3ul);        /* texcoord0 o1.xy */
    v30_out(5ul, 1ul, 1ul, 12ul);       /* texcoord1 o1.zw */
    v30_out(10ul, 0ul, 2ul, 15ul);      /* color0 o2 */
    v30_out(5ul, 2ul, 3ul, 15ul);       /* texcoord2 o3 */
    v30_out(3ul, 0ul, 4ul, 15ul);       /* normal o4 */
    v30_out(5ul, 3ul, 5ul, 15ul);       /* texcoord3 o5 */
    v30_out(5ul, 4ul, 6ul, 15ul);       /* texcoord4 o6 */
    v20_op(48ul);                       /* defi i0, 4, 0, 1, 0 */
    v20_dst(T_INT, 0ul, 15ul);
    v11_code[v11_n++] = 4ul;
    v11_code[v11_n++] = 0ul;
    v11_code[v11_n++] = 1ul;
    v11_code[v11_n++] = 0ul;
    v20_done();
    v20_op(48ul);                       /* defi i1, 3, 0, 0, 0 */
    v20_dst(T_INT, 1ul, 15ul);
    v11_code[v11_n++] = 3ul;
    v11_code[v11_n++] = 0ul;
    v11_code[v11_n++] = 0ul;
    v11_code[v11_n++] = 0ul;
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEX, 4ul, 15ul, T_IN, 1ul, NOSRC);
    v30_cmp(41ul, 1ul);                 /* if_gt v1.x, c0.x */
    v20_src(T_IN, 1ul, SW(0, 0, 0, 0), 0);
    v20_src(T_CONST, 0ul, SW(0, 0, 0, 0), 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEMP, 0ul, 15ul, T_CONST, 1ul, NOSRC);
    v20_op(42ul);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEMP, 0ul, 15ul, T_CONST, 2ul, NOSRC);
    v20_op(43ul);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 2ul, 15ul | 0x10ul, T_TEMP, 0ul, NOSRC);
    v30_cmp(94ul, 4ul);                 /* setp_lt p0, v2, c3 */
    v20_dst(T_PRED, 0ul, 15ul);
    v20_src(T_IN, 2ul, SW_XYZW, 0);
    v20_src(T_CONST, 3ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 3ul, 15ul, T_CONST, 4ul, NOSRC);
    v20_op(V9X_VS11_MOV | P_BIT);       /* (p0) mov o3, c5 */
    v20_dst(T_TEX, 3ul, 15ul);
    v20_src(T_PRED, 0ul, SW_XYZW, 0);
    v20_src(T_CONST, 5ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 6ul, 15ul, T_CONST, 11ul, NOSRC);
    v20_op(V9X_VS11_MOV | P_BIT);       /* (!p0.y) mov o6, c12 */
    v20_dst(T_TEX, 6ul, 15ul);
    v20_src(T_PRED, 0ul, SW(1, 1, 1, 1) | NOT_MOD, 0);
    v20_src(T_CONST, 12ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEMP, 1ul, 15ul, T_CONST, 6ul, NOSRC);
    v20_op(27ul);                       /* loop aL, i0 */
    v20_src(T_LOOP, 0ul, SW_XYZW, 0);
    v20_src(T_INT, 0ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_ADD, T_TEMP, 1ul, 15ul, T_TEMP, 1ul, T_CONST, 7ul);
    v30_cmp(45ul, 3ul);                 /* break_ge r1.x, v3.x */
    v20_src(T_TEMP, 1ul, SW(0, 0, 0, 0), 0);
    v20_src(T_IN, 3ul, SW(0, 0, 0, 0), 0);
    v20_done();
    v20_op(29ul);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 1ul, 15ul, T_TEMP, 1ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEMP, 2ul, 15ul, T_CONST, 10ul, NOSRC);
    v20_op(38ul);                       /* rep i1 */
    v20_src(T_INT, 1ul, SW_XYZW, 0);
    v20_done();
    v30_cmp(41ul, 4ul);                 /* if_lt v2.y, c8.x */
    v20_src(T_IN, 2ul, SW(1, 1, 1, 1), 0);
    v20_src(T_CONST, 8ul, SW(0, 0, 0, 0), 0);
    v20_done();
    v20_op(44ul);                       /* break */
    v20_done();
    v20_op(43ul);
    v20_done();
    v20_two(V9X_VS11_ADD, T_TEMP, 2ul, 15ul, T_TEMP, 2ul, T_CONST, 9ul);
    v20_op(39ul);
    v20_done();
    v20_two(V9X_VS11_MOV, T_TEX, 5ul, 15ul, T_TEMP, 2ul, NOSRC);
    v11_end();
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK && p.version == 0x0300ul);

    /* The interpreter against the program in C, on vertices that take
     * each side. */
    for (n = 0u; n < 64u; ++n) {
        v9x_u32 i;

        for (i = 0u; i < V9X_VS11_INPUTS; ++i) {
            for (j = 0u; j < 4u; ++j) {
                v11_v[0][i][j] = v11_random(-2.0f, 2.0f);
            }
        }
        v9x_vs11_run(&p, (const float (*)[4])v11_c,
                     (const float (*)[4])v11_v[0], &out);
        v30_expect((const float (*)[4])v11_v[0], &want);
        for (j = 0u; j < 4u; ++j) {
            v9x_u32 t;

            bad += !v11_near(out.position[j], want.position[j]);
            bad += !v11_near(out.color[0][j], want.color[0][j]);
            for (t = 0u; t < 5u; ++t) {
                if ((t == 0u || t == 1u) && j >= 2u) {
                    continue;
                }
                if (!v11_near(out.texture[t][j], want.texture[t][j])) {
                    if (bad < 4u) {
                        printf("FAIL vs_3_0 interpreter: vertex %u oT%u.%c "
                               "%g, want %g\n", (unsigned int)n,
                               (unsigned int)t, "xyzw"[j],
                               (double)out.texture[t][j],
                               (double)want.texture[t][j]);
                    }
                    ++bad;
                }
            }
        }
    }
    V11CHECK(bad == 0u);
    /* The GPU kernel against the interpreter: two vertices a thread,
     * each on its own side of every branch at times. */
    V11CHECK(v9x_intel_hsw_vs11_build(&p, &o, v11_words, V11_WORDS, &k) ==
             V9X_STATUS_OK);
    v11_compare("vs_3_0 flow", &p, &o, 32u, 0);

    /* callnz p0: a subroutine under a predicate. */
    v30_begin();
    v20_inputs();
    v30_out(0ul, 0ul, 0ul, 15ul);
    v30_out(5ul, 0ul, 1ul, 15ul);
    v20_two(V9X_VS11_MOV, T_TEX, 0ul, 15ul, T_IN, 0ul, NOSRC);
    v20_two(V9X_VS11_MOV, T_TEX, 1ul, 15ul, T_CONST, 1ul, NOSRC);
    v30_cmp(94ul, 1ul);                 /* setp_gt p0, v1, c0 */
    v20_dst(T_PRED, 0ul, 15ul);
    v20_src(T_IN, 1ul, SW_XYZW, 0);
    v20_src(T_CONST, 0ul, SW_XYZW, 0);
    v20_done();
    v20_op(26ul);                       /* callnz l1, p0.z */
    v20_src(T_LABEL, 1ul, SW_XYZW, 0);
    v20_src(T_PRED, 0ul, SW(2, 2, 2, 2), 0);
    v20_done();
    v20_op(28ul);                       /* ret */
    v20_done();
    v20_op(30ul);                       /* label l1 */
    v20_src(T_LABEL, 1ul, SW_XYZW, 0);
    v20_done();
    v20_two(V9X_VS11_ADD, T_TEX, 1ul, 15ul, T_IN, 2ul, T_CONST, 2ul);
    v20_op(28ul);
    v20_done();
    v11_end();
    V11CHECK(v20_parse(&p) == V9X_STATUS_OK);
    for (n = 0u; n < 16u; ++n) {
        v9x_u32 i;
        int taken;

        for (i = 0u; i < V9X_VS11_INPUTS; ++i) {
            for (j = 0u; j < 4u; ++j) {
                v11_v[0][i][j] = v11_random(-2.0f, 2.0f);
            }
        }
        v9x_vs11_run(&p, (const float (*)[4])v11_c,
                     (const float (*)[4])v11_v[0], &out);
        taken = v11_v[0][1][2] > v11_c[0][2];
        for (j = 0u; j < 4u; ++j) {
            V11CHECK(v11_near(out.texture[0][j],
                              taken ? v11_v[0][2][j] + v11_c[2][j]
                                    : v11_c[1][j]));
        }
    }
    v11_compare("vs_3_0 callnz p0", &p, &o, 16u, 0);
}

static void v11_census_tests(void)
{
    const char *path = getenv("V9X_VS11_CENSUS");
    static v9x_u32 decl[1024];
    static v9x_u32 code[4096];
    static V9X_VS11_PROGRAM p;
    struct v9x_hsw_vs11_options o;
    char line[256];
    FILE *f;
    v9x_u32 nd = 0u;
    v9x_u32 nc = 0u;
    v9x_u32 want_d = 0u;
    v9x_u32 want_c = 0u;
    v9x_u32 shaders = 0u;
    v9x_u32 refused = 0u;
    int open = 0;

    if (path == 0 || *path == '\0') {
        puts("SKIP vs11 census: V9X_VS11_CENSUS not set");
        return;
    }
    f = fopen(path, "r");
    if (f == 0) {
        printf("FAIL vs11 census: cannot open %s\n", path);
        ++v11_failures;
        return;
    }
    memset(&o, 0, sizeof(o));
    o.texture_from[0] = 0u;
    o.texture_from[1] = 1u;
    o.texture_from[2] = 2u;
    o.texture_from[3] = 3u;
    o.wide = 1u;
    v11_tolerance = 3.0e-3f;
    for (;;) {
        unsigned long w[4];
        char tag[32];
        int got = 0;
        int eof = fgets(line, sizeof(line), f) == 0;

        if (!eof) {
            got = sscanf(line, "%31s %lx %lx %lx %lx", tag, &w[0], &w[1],
                         &w[2], &w[3]);
        }
        if (open && (eof || (got >= 1 && strcmp(tag, "vs-decl") != 0 &&
                             strcmp(tag, "vs-code") != 0))) {
            char name[48];
            v9x_status s;

            s = v9x_vs11_parse(decl, want_d, code,
                               want_c < nc ? want_c : nc, &p);
            ++shaders;
            if (s != V9X_STATUS_OK || p.version == 0ul) {
                ++refused;
            } else {
                sprintf(name, "census shader %u", (unsigned int)shaders);
                v11_compare(name, &p, &o, 6u, v11_small);
            }
            open = 0;
        }
        if (eof) {
            break;
        }
        if (got == 5 && strcmp(tag, "vs-create") == 0) {
            open = 1;
            nd = 0u;
            nc = 0u;
            want_d = (v9x_u32)(w[1] / 4ul);
            want_c = (v9x_u32)(w[2] / 4ul);
        } else if (got == 5 && open && strcmp(tag, "vs-decl") == 0) {
            v9x_u32 k;

            for (k = 0u; k < 4u && nd < 1024u; ++k) {
                decl[nd++] = (v9x_u32)w[k];
            }
        } else if (got == 5 && open && strcmp(tag, "vs-code") == 0) {
            v9x_u32 k;

            for (k = 0u; k < 4u && nc < 4096u; ++k) {
                code[nc++] = (v9x_u32)w[k];
            }
        }
    }
    fclose(f);
    v11_tolerance = 2.0e-4f;
    printf("INFO vs11 census: %u shaders, %u refused\n",
           (unsigned int)shaders, (unsigned int)refused);
}

unsigned int v9x_run_intel_hsw_vs11_tests(void)
{
    v11_failures = 0u;
    v11_interpreter_tests();
    v11_parse9_tests();
    v20_tests();
    v30_tests();
    v11_kernel_tests();
    v11_census_tests();
    return v11_failures;
}
