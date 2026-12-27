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

static float v11_c[V9X_VS11_CONSTANTS][4];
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
        }
        memset(&sim, 0, sizeof(sim));
        sim.mask = 0xffu;
        sim.grf[0][0] = 0x11u;
        sim.grf[0][1] = 0x22u;
        sim.grf[0][5] = 0x5u;
        for (i = 0u; i < k.constants; ++i) {
            for (j = 0u; j < 4u; ++j) {
                sim.grf[1u + i / 2u][(i % 2u) * 4u + j] =
                    v9x_hsw_sim_bits(v11_c[i][j]);
            }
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
            sim.error || sim.message_length != 1u + k.outputs) {
            printf("FAIL %s: the kernel did not run to its end (error %d)\n",
                   name, sim.error);
            ++v11_failures;
            return;
        }
        for (vtx = 0u; vtx < 2u; ++vtx) {
            for (j = 0u; j < 4u; ++j) {
                float got[8];
                float exp8[8];
                v9x_u32 s;

                got[0] = v9x_hsw_sim_float(sim.message[2][vtx * 4u + j]);
                exp8[0] = want[vtx].position[j];
                got[1] = v9x_hsw_sim_float(sim.message[3][vtx * 4u + j]);
                exp8[1] = v11_sat(want[vtx].color[0][j]);
                got[2] = v9x_hsw_sim_float(sim.message[4][vtx * 4u + j]);
                exp8[2] = v11_sat(o->fog && j == 3u ? want[vtx].fog
                                                    : want[vtx].color[1][j]);
                for (s = 0u; s < 4u; ++s) {
                    if (s + 4u >= k.outputs) {
                        got[3u + s] = 0.0f;
                        exp8[3u + s] = 0.0f;
                        continue;
                    }
                    got[3u + s] = v9x_hsw_sim_float(
                        sim.message[5u + s][vtx * 4u + j]);
                    exp8[3u + s] = o->texture_from[s] < V9X_VS11_TEXCOORDS
                        ? want[vtx].texture[o->texture_from[s]][j] : 0.0f;
                }
                for (s = 0u; s < 7u; ++s) {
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

    for (i = 0u; i < V9X_VS11_CONSTANTS; ++i) {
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
    v11_kernel_tests();
    v11_census_tests();
    return v11_failures;
}
