/*
 * The vs_1_1 translator (vi_vs.c) against the reference (v9x_sm_run_vs):
 * each program parsed once, run by the reference, translated and run in
 * the host's GCN model, and every exported channel compared. The table
 * and the vertex live in one block of the model's memory, which its s_load
 * and its buffer loads both read.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gcn_sim.h"
#include "ts_vs_check.h"
#include "velocity9x/vi_vs.h"
#include "velocity9x/cik_shader.h"
#include "velocity9x/vi_fetch.h"

static unsigned int vs_failures;
#define VCHECK(e) do { if (!(e)) { ++vs_failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define VS(major, minor) (0xfffe0000ul | ((major) << 8) | (minor))
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define END 0x0000fffful
#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define SAT (1ul << 20)
#define XYZW 0xe4ul
#define XXXX 0x00ul
#define YYYY 0x55ul
#define WWWW 0xfful
#define WZYX 0x1bul
#define NEGATE (1ul << 24)
#define REL 0x00002000ul
#define R 0u
#define V 1u
#define C 2u
#define A 3u
#define RAST 4u
#define ATTR 5u
#define TEX 6u
#define F0 0x00000000ul
#define F1 0x3f800000ul
#define F2 0x40000000ul
#define F3 0x40400000ul
#define F4 0x40800000ul
#define F05 0x3f000000ul
#define FM1 0xbf800000ul
#define F25 0x40200000ul
#define FM15 0xbfc00000ul
#define DCL_V(n, usage) OP(31, 0), (0x80000000ul | (usage)), DST(V, n, 0xf)

/* The model's memory: the table at TABLE_LOW, the vertices from
 * VERTEX_AT, each input at 16 bytes a register, a vertex VERTEX_STRIDE. */
#define TABLE_LOW      0x00400000ul
#define VERTEX_AT      0x2000ul
/* The constant block, after the table's nineteen entries (vi_vs.h). */
#define CONSTS_AT      0x130ul
#define VERTEX_STRIDE  256ul
#define MEMORY_DWORDS  0x1000ul
#define D3DDECLTYPE_FLOAT4 3ul

static v9x_u32 memory[MEMORY_DWORDS];
static v9x_u32 code[V9X_VI_VS_WORDS_MAX];
/* The same program in GCN 1's words: held to rewriting whole, which is
 * all the model can say of it (gcn_sim.h runs GCN 3). */
static v9x_u32 si_code[V9X_VI_VS_WORDS_MAX];
static V9X_SM_INST room[128];
static V9X_SM_PROGRAM program;
/* A 2.0 program unrolled for the translator (v9x_sm_vs_flatten). */
static V9X_SM_INST flat_room[512];
static V9X_SM_PROGRAM flat;
/* The integer and boolean constants a 2.0 comparison runs under. */
static V9X_SM_CONSTANTS vs_ints;
/* Inputs the declaration has no element for (struct v9x_vi_vs_desc). */
static v9x_u32 vs_defaulted;
/* Point mode: the desc's points, the corner (v0 for vertex 0), and the
 * table's entries 17 and 18 (sx, sy, min, max; default size). */
static v9x_u32 vs_points;
static v9x_u32 vs_corner;
static float vs_point_fig[5];
/* Table fog: the desc's fog and entry 18's a and b. */
static v9x_u32 vs_fog;
static float vs_fog_fig[2];
static V9X_SM_VS_INPUT input;
static V9X_SM_VS_OUTPUT want;
static struct v9x_gcn_sim sim;

static int vs_close(float got, float expect)
{
    float d = got - expect;
    float scale = expect < 0.0f ? -expect : expect;

    if (scale < 1.0f) {
        scale = 1.0f;
    }
    return d <= 1.0e-4f * scale && d >= -1.0e-4f * scale;
}

static void vs_float_put(v9x_u32 at, float f)
{
    union {
        float f;
        v9x_u32 u;
    } x;

    x.f = f;
    memory[at] = x.u;
}

/* Run tokens (with c_count constants c) both ways and compare. */
static void vs_compare(const char *name, const v9x_u32 *tokens,
                       v9x_u32 count, const float (*c)[4], v9x_u32 c_count)
{
    struct v9x_vi_vs_desc desc;
    struct v9x_vi_vs_info info;
    struct v9x_ts_vs_case ts;
    V9X_SM_CONSTANTS k;
    v9x_u32 where = 0u;
    v9x_u32 word3 = 0u;
    v9x_u32 n;
    v9x_u32 ch;
    int same = 1;
    const V9X_SM_PROGRAM *built = &program;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 128u;
    VCHECK(v9x_sm_parse(tokens, count, &program, &where) == V9X_SM_OK);
    /* An input with no element reads (0, 0, 0, 1) (d3d_vp.h). The
     * model's memory holds other values there, so a fetch would show. */
    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        if ((vs_defaulted & (1ul << n)) != 0ul) {
            input.v[n][0] = 0.0f;
            input.v[n][1] = 0.0f;
            input.v[n][2] = 0.0f;
            input.v[n][3] = 1.0f;
        }
    }
    k = vs_ints;
    k.c = c;
    k.c_count = c_count;
    VCHECK(v9x_sm_run_vs(&program, &k, &input, &want) == V9X_SM_OK);

    /* Point mode's corner, worked from the reference's vertex by the
     * rule vi_vs.h states: the size (oPts or the default) held to min
     * then max; x moved (2u - 1) size sx W, y (1 - 2v) size sy W; with
     * sprites every oT# takes (u, v). */
    if (vs_points != 0ul) {
        float u = (float)(long)(vs_corner & 1ul);
        float v = (float)(long)((vs_corner >> 1) & 1ul);
        float size = (want.written & V9X_SM_VS_WROTE_PTS) != 0u
                         ? want.pts : vs_point_fig[4];

        size = size < vs_point_fig[2] ? vs_point_fig[2] : size;
        size = size > vs_point_fig[3] ? vs_point_fig[3] : size;
        want.pos[0] += (2.0f * u - 1.0f) * size * vs_point_fig[0] *
                       want.pos[3];
        want.pos[1] += (1.0f - 2.0f * v) * size * vs_point_fig[1] *
                       want.pos[3];
        if ((vs_points & V9X_VI_VS_SPRITE) != 0ul) {
            for (n = 0u; n < 8u; ++n) {
                want.t[n][0] = u;
                want.t[n][1] = v;
            }
        }
    }

    /* Table fog's factor, by the rule vi_vs.h states, whatever the
     * program wrote to oFog. */
    if (vs_fog != 0ul) {
        double d = (vs_fog & V9X_VI_VS_FOG_W) != 0ul
                       ? (double)want.pos[3]
                       : (double)want.pos[2] / (double)want.pos[3];
        double f = (double)vs_fog_fig[0] + (double)vs_fog_fig[1] * d;

        if ((vs_fog & V9X_VI_VS_FOG_MODE) == V9X_VI_VS_FOG_EXP) {
            f = pow(2.0, f);
        } else if ((vs_fog & V9X_VI_VS_FOG_MODE) == V9X_VI_VS_FOG_EXP2) {
            f = pow(2.0, -f * f);
        }
        want.fog = (float)(f < 0.0 ? 0.0 : f > 1.0 ? 1.0 : f);
    }

    /* A 2.0 program: its flow control unrolled under the same
     * constants, as the draw path does, and that translated. */
    if (program.major == 2u) {
        memset(&flat, 0, sizeof(flat));
        flat.inst = flat_room;
        flat.room = 512u;
        if (v9x_sm_vs_flatten(&program, &k, &flat) != V9X_SM_OK) {
            printf("FAIL %s: not unrolled\n", name);
            ++vs_failures;
            return;
        }
        built = &flat;
    }

    /* TeraScale's translation of it, held to the same. */
    ts.defaulted = vs_defaulted;
    ts.points = vs_points;
    ts.corner = vs_corner;
    ts.point_fig = vs_point_fig;
    ts.fog = vs_fog;
    ts.fog_fig = vs_fog_fig;
    vs_failures += v9x_ts_check_vs(name, built, c, c_count, &input, &want,
                                   &ts);

    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        desc.offset[n] = 16u * n;
    }
    desc.defaulted = vs_defaulted;
    desc.points = vs_points;
    desc.fog = vs_fog;
    memset(&info, 0, sizeof(info));
    if (v9x_vi_vs_build(code, V9X_VI_VS_WORDS_MAX, built, &desc,
                        &info) != V9X_STATUS_OK) {
        printf("FAIL %s: not translated\n", name);
        ++vs_failures;
        return;
    }

    memcpy(si_code, code, info.words * sizeof(code[0]));
    if (v9x_si_vertex_from_vi(si_code, info.words, info.sgprs, &n) !=
        V9X_STATUS_OK) {
        printf("FAIL %s: word %lu (%08lx) has no GCN 1 form\n", name,
               (unsigned long)n, (unsigned long)code[n]);
        ++vs_failures;
        same = 0;
    }

    /* The table: a V# per input over the one vertex, the constants' V#,
     * the constants; then the vertex. */
    memset(memory, 0, sizeof(memory));
    VCHECK(v9x_vi_fetch_word3(D3DDECLTYPE_FLOAT4, &word3));
    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        memory[4u * n] = TABLE_LOW + VERTEX_AT;
        memory[4u * n + 1u] = VERTEX_STRIDE << 16;
        memory[4u * n + 2u] = 1u;
        memory[4u * n + 3u] = word3;
        for (ch = 0u; ch < 4u; ++ch) {
            vs_float_put(VERTEX_AT / 4u + 4u * n + ch,
                         (vs_defaulted & (1ul << n)) != 0ul ? 7.0f
                                                          : input.v[n][ch]);
        }
    }
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP] =
        TABLE_LOW + CONSTS_AT;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 1u] = 0u;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 2u] = 16u * c_count;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 3u] = word3;
    /* The rows info says the code can read; every one past them junk, so
     * a program that reads further is seen to. */
    VCHECK(info.constants <= V9X_VI_VS_CONSTANTS);
    VCHECK(info.relative == 0u || info.constants == V9X_VI_VS_CONSTANTS);
    for (n = 4u * info.constants; n < 4u * V9X_VI_VS_CONSTANTS; ++n) {
        vs_float_put(CONSTS_AT / 4u + n, 7777.0f);
    }
    v9x_vi_vs_constants(built, c, c_count,
                        memory + CONSTS_AT / 4u, info.constants);
    for (n = 0u; n < 5u; ++n) {
        vs_float_put(4u * V9X_VI_VS_TABLE_POINT + n, vs_point_fig[n]);
    }
    vs_float_put(V9X_VI_VS_TABLE_FOG, vs_fog_fig[0]);
    vs_float_put(V9X_VI_VS_TABLE_FOG + 1u, vs_fog_fig[1]);

    v9x_gcn_sim_reset(&sim);
    sim.v[0][0] = vs_points != 0ul ? vs_corner : 0u;
    sim.s[0] = TABLE_LOW;
    sim.s[1] = 0u;
    sim.s[2] = TABLE_LOW + CONSTS_AT;
    sim.s[3] = 0u;
    sim.memory = memory;
    sim.memory_low = TABLE_LOW;
    sim.memory_high = 0u;
    sim.memory_dwords = MEMORY_DWORDS;
    sim.buffer = (const v9x_u8 *)memory;
    sim.buffer_low = TABLE_LOW;
    sim.buffer_high = 0u;
    sim.buffer_bytes = sizeof(memory);
    if (!v9x_gcn_sim_run(&sim, code, info.words)) {
        printf("FAIL %s: the model stopped at word %lu: %s\n", name,
               (unsigned long)sim.error_at,
               sim.error != 0 ? sim.error : "?");
        ++vs_failures;
        return;
    }
    VCHECK(sim.done);
    VCHECK((sim.pos_exported & 1ul) != 0ul);
    VCHECK(sim.params_exported[0] == 0x7FFul);
    VCHECK(info.vgprs <= 256u);

    for (ch = 0u; ch < 4u; ++ch) {
        float fog = ch == 0u ? want.fog : 0.0f;

        if (!vs_close(sim.pos[0][ch], want.pos[ch])) {
            printf("FAIL %s: oPos.%lu %f, reference %f\n", name,
                   (unsigned long)ch, (double)sim.pos[0][ch],
                   (double)want.pos[ch]);
            same = 0;
        }
        for (n = 0u; n < 2u; ++n) {
            if (!vs_close(sim.param[0][n][ch], want.d[n][ch])) {
                printf("FAIL %s: oD%lu.%lu %f, reference %f\n", name,
                       (unsigned long)n, (unsigned long)ch,
                       (double)sim.param[0][n][ch], (double)want.d[n][ch]);
                same = 0;
            }
        }
        for (n = 0u; n < 8u; ++n) {
            if (!vs_close(sim.param[0][2u + n][ch], want.t[n][ch])) {
                printf("FAIL %s: oT%lu.%lu %f, reference %f\n", name,
                       (unsigned long)n, (unsigned long)ch,
                       (double)sim.param[0][2u + n][ch],
                       (double)want.t[n][ch]);
                same = 0;
            }
        }
        if (!vs_close(sim.param[0][10][ch], fog)) {
            printf("FAIL %s: fog.%lu %f, reference %f\n", name,
                   (unsigned long)ch, (double)sim.param[0][10][ch],
                   (double)fog);
            same = 0;
        }
    }
    if (!same) {
        ++vs_failures;
    }
}

#define COUNT(a) ((v9x_u32)(sizeof(a) / sizeof((a)[0])))

static void vs_inputs(void)
{
    v9x_u32 n;
    v9x_u32 ch;

    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        for (ch = 0u; ch < 4u; ++ch) {
            input.v[n][ch] = 0.25f * (float)(n + 1u) - 0.5f * (float)ch;
        }
    }
}

static void test_vs_transform(void)
{
    /* m4x4 oPos, v0, c0..c3; mov oD0, v1; mov oT0.xy, v0.wzyx; oT3
     * left to its default; m3x3 oT1.xyz, v2, c0 (a 3-row form). */
    static const float c[4][4] = {
        { 1.0f, 2.0f, 0.0f, 0.5f }, { 0.0f, 1.0f, 0.0f, 3.0f },
        { 0.0f, -1.0f, 2.0f, 0.0f }, { 0.25f, 0.0f, 0.0f, 1.0f }
    };
    static const v9x_u32 t[] = {
        VS(1, 1), DCL_V(0, 0u), DCL_V(1, 10u), DCL_V(2, 5u),
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        OP(1, 0), DST(ATTR, 0, 0xf), SRC(V, 1, XYZW),
        OP(1, 0), DST(TEX, 0, 0x3), SRC(V, 0, WZYX),
        OP(23, 0), DST(TEX, 1, 0x7), SRC(V, 2, XYZW), SRC(C, 0, XYZW),
        END
    };

    vs_inputs();
    vs_compare("transform", t, COUNT(t), c, 4u);
}

static void test_vs_arithmetic(void)
{
    static const v9x_u32 t[] = {
        VS(1, 1),
        OP(81, 0), DST(C, 0, 0xf), F1, F2, F3, F4,
        OP(81, 0), DST(C, 1, 0xf), F2, F05, FM1, F05,
        OP(2, 0), DST(R, 0, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(5, 0), DST(R, 1, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW) | NEGATE,
        OP(4, 0), DST(R, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
            SRC(C, 0, XYZW),
        OP(10, 0), DST(R, 3, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(11, 0), DST(TEX, 1, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(12, 0), DST(R, 4, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(13, 0), DST(TEX, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(8, 0), DST(R, 5, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(9, 0), DST(TEX, 3, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(3, 0), DST(R, 6, 0xf), SRC(C, 1, XYZW), SRC(C, 0, WZYX),
        OP(1, 0), DST(ATTR, 1, 0xf) | SAT, SRC(R, 0, XYZW),
        OP(1, 0), DST(TEX, 4, 0xf), SRC(R, 1, XYZW),
        OP(1, 0), DST(TEX, 5, 0xf), SRC(R, 2, XYZW),
        OP(1, 0), DST(TEX, 6, 0xf), SRC(R, 3, XYZW),
        OP(1, 0), DST(TEX, 7, 0xf), SRC(R, 6, XYZW),
        OP(1, 0), DST(RAST, 1, 0x1), SRC(R, 5, XXXX),
        /* r0 = r0 + r0.wzyx: a destination that is also a source. */
        OP(2, 0), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 0, WZYX),
        OP(1, 0), DST(RAST, 0, 0xf), SRC(R, 0, XYZW),
        END
    };

    vs_inputs();
    vs_compare("arithmetic", t, COUNT(t), 0, 0u);
}

static void test_vs_scalar(void)
{
    static const v9x_u32 t[] = {
        VS(1, 1),
        OP(81, 0), DST(C, 0, 0xf), F4, F25, FM15, F05,
        OP(81, 0), DST(C, 1, 0xf), F05, F2, F0, F3,
        OP(81, 0), DST(C, 2, 0xf), F0, F2, F3, F0,
        OP(81, 0), DST(C, 3, 0xf), F0, F4, F0, 0x40a00000ul,
        OP(81, 0), DST(C, 4, 0xf), FM1, F2, F0, F3,
        OP(6, 0), DST(TEX, 0, 0xf), SRC(C, 0, XXXX),
        OP(7, 0), DST(TEX, 1, 0xf), SRC(C, 0, XXXX) | NEGATE,
        OP(14, 0), DST(TEX, 2, 0xf), SRC(C, 0, WWWW),
        OP(15, 0), DST(TEX, 3, 0xf), SRC(C, 2, XXXX),
        OP(19, 0), DST(TEX, 4, 0xf), SRC(C, 0, XYZW),
        OP(78, 0), DST(TEX, 5, 0xf), SRC(C, 0, YYYY),
        OP(16, 0), DST(TEX, 6, 0xf), SRC(C, 1, XYZW),
        OP(17, 0), DST(TEX, 7, 0xf), SRC(C, 2, XYZW), SRC(C, 3, XYZW),
        /* lit with x < 0: (1, 0, 0, 1). */
        OP(16, 0), DST(ATTR, 1, 0xf), SRC(C, 4, XYZW),
        OP(15, 0), DST(RAST, 1, 0x1), SRC(C, 0, XXXX),
        END
    };

    vs_inputs();
    vs_compare("scalar", t, COUNT(t), 0, 0u);
}

static void test_vs_relative(void)
{
    static const float c[8][4] = {
        { 1.5f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f },
        { 7.0f, 6.0f, 5.0f, 4.0f }, { 9.0f, 8.0f, 7.0f, 6.0f },
        { 1.0f, 2.0f, 3.0f, 4.0f }, { -1.0f, 0.5f, 0.0f, 1.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f }, { -0.5f, 0.0f, 0.0f, 0.0f }
    };
    /* a0 from 1.5 (1): c[a0+1] c2, c[a0+2] c3, c[a0+9] past the eight, 0;
     * m4x4 oPos over c[a0+3]..c[a0+6] = c4..c7. Then a0 from c7.x, -0.5,
     * floors to -1: c[a0+5] is c4. */
    static const v9x_u32 t[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(1, 0), DST(A, 0, 0x1), SRC(C, 0, XXXX),
        OP(1, 0), DST(TEX, 0, 0xf), SRC(C, 1, XYZW) | REL,
        OP(1, 0), DST(TEX, 1, 0xf), SRC(C, 2, WZYX) | REL,
        OP(1, 0), DST(TEX, 2, 0xf), SRC(C, 9, XYZW) | REL,
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
            SRC(C, 3, XYZW) | REL,
        OP(4, 0), DST(TEX, 3, 0xf), SRC(C, 1, XYZW) | REL, SRC(V, 0, XYZW),
            SRC(C, 2, XYZW) | REL,
        OP(1, 0), DST(A, 0, 0x1), SRC(C, 7, XXXX),
        OP(1, 0), DST(TEX, 4, 0xf), SRC(C, 5, XYZW) | REL,
        END
    };

    vs_inputs();
    vs_compare("relative", t, COUNT(t), c, 8u);
}

/* ---- vs_2_0 ---------------------------------------------------------- */

#define I 7u
#define B 14u
#define AL 15u
#define L 18u
#define NOT (13ul << 24)
#define ABSMOD (11ul << 24)
#define ADDR(comp) (0x80000000ul | FILEBITS(A) | ((v9x_u32)(comp) << 16))
#define LOOPREG (0x80000000ul | FILEBITS(AL))
#define DCL2(n, usage) OP(31, 2), (0x80000000ul | (usage)), DST(V, n, 0xf)
#define N(x) ((v9x_u32)(x))

static const float zeros[16][4];

/*
 * GTA San Andreas's two shadow programs, as the Cezanne recorded them
 * (docs\probe\gta-inverse-fog-2026-12-23): a position skinned by m4x3
 * over c5[a0.x], c5[a0.y], c5[a0.z] and, in the second, c5[a0.w], one
 * bone each. Every row of the constants differs, so a row read through
 * the wrong component shows.
 */
static void test_vs_gta_shadow(void)
{
    static const v9x_u32 three[] = {
        0xfffe0200ul, 0x0200001ful, 0x80000000ul, 0x900f0000ul, 0x0200001ful,
        0x80000001ul, 0x900f0001ul, 0x0200001ful, 0x80000002ul, 0x900f0002ul,
        0x0200001ful, 0x80000005ul, 0x900f0005ul, 0x0200002eul, 0xb0070000ul,
        0x90e40002ul, 0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul,
        0xb0000000ul, 0x03000005ul, 0x80070003ul, 0x90000001ul, 0x80a40005ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0550000ul,
        0x04000004ul, 0x80070003ul, 0x90550001ul, 0x80a40005ul, 0x80a40003ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0aa0000ul,
        0x04000004ul, 0x80070003ul, 0x90aa0001ul, 0x80a40005ul, 0x80a40003ul,
        0x02000001ul, 0x80080003ul, 0x90ff0000ul, 0x03000014ul, 0xc00f0000ul,
        0x80e40003ul, 0xa0e40000ul, 0x02000001ul, 0xd00f0000ul, 0xa0e40004ul,
        0x02000001ul, 0xe0030000ul, 0x90e40005ul, 0x0000fffful
    };
    static const v9x_u32 four[] = {
        0xfffe0200ul, 0x0200001ful, 0x80000000ul, 0x900f0000ul, 0x0200001ful,
        0x80000001ul, 0x900f0001ul, 0x0200001ful, 0x80000002ul, 0x900f0002ul,
        0x0200001ful, 0x80000005ul, 0x900f0005ul, 0x0200002eul, 0xb00f0000ul,
        0x90e40002ul, 0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul,
        0xb0000000ul, 0x03000005ul, 0x80070003ul, 0x90000001ul, 0x80a40005ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0550000ul,
        0x04000004ul, 0x80070003ul, 0x90550001ul, 0x80a40005ul, 0x80a40003ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0aa0000ul,
        0x04000004ul, 0x80070003ul, 0x90aa0001ul, 0x80a40005ul, 0x80a40003ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0ff0000ul,
        0x04000004ul, 0x80070003ul, 0x90ff0001ul, 0x80a40005ul, 0x80a40003ul,
        0x02000001ul, 0x80080003ul, 0x90ff0000ul, 0x03000014ul, 0xc00f0000ul,
        0x80e40003ul, 0xa0e40000ul, 0x02000001ul, 0xd00f0000ul, 0xa0e40004ul,
        0x02000001ul, 0xe0030000ul, 0x90e40005ul, 0x0000fffful
    };
    static float c[100][4];
    v9x_u32 n;
    v9x_u32 ch;

    for (n = 0u; n < 100u; ++n) {
        for (ch = 0u; ch < 4u; ++ch) {
            c[n][ch] = (float)(long)((n * 7u + ch * 13u) % 31u) * 0.125f -
                       1.5f;
        }
    }
    vs_inputs();
    /* The first vertex drawn: its place, weights and bones. */
    input.v[0][0] = 0.152f;
    input.v[0][1] = 0.0003f;
    input.v[0][2] = 0.0685f;
    input.v[0][3] = 1.0f;
    input.v[1][0] = 0.796f;
    input.v[1][1] = 0.102f;
    input.v[1][2] = 0.0625f;
    input.v[1][3] = 0.04f;
    input.v[2][0] = 6.0f;
    input.v[2][1] = 72.0f;
    input.v[2][2] = 84.0f;
    input.v[2][3] = 33.0f;
    vs_compare("gta shadow, three bones", three, COUNT(three),
               (const float (*)[4])c, 100u);
    vs_compare("gta shadow, four bones", four, COUNT(four),
               (const float (*)[4])c, 100u);
}

static void test_vs20_ops(void)
{
    /* The reference's vs_2_0 instructions (test_d3d_shader9_vs_ref.c's
     * values), and an abs modifier on a source, and nrm of a zero
     * vector (FLT_MAX times 0). */
    static const v9x_u32 t[] = {
        VS(2, 0), DCL2(0, 0u),
        OP(81, 5), DST(C, 0, 0xf), 0xc0200000ul, F0, F3, F4,
        OP(81, 5), DST(C, 1, 0xf), F3, F0, F4, 0x40e00000ul,
        OP(81, 5), DST(C, 2, 0xf), F2, F2, F2, F2,
        OP(81, 5), DST(C, 3, 0xf), F1, F2, F3, F0,
        OP(81, 5), DST(C, 4, 0xf), F4, 0x40a00000ul, 0x40c00000ul, F0,
        OP(81, 5), DST(C, 5, 0xf), 0x3e800000ul, 0x3e800000ul,
            0x3e800000ul, 0x3e800000ul,
        OP(81, 5), DST(C, 6, 0xf), F1, F1, F1, F1,
        OP(81, 5), DST(C, 9, 0xf), 0x3fc00000ul, 0xbecccccdul, F0, F0,
        OP(35, 2), DST(TEX, 0, 0xf), SRC(C, 0, XYZW),
        OP(34, 4), DST(TEX, 1, 0xf), SRC(C, 0, XYZW), SRC(R, 10, XYZW),
            SRC(R, 11, XYZW),
        OP(36, 2), DST(TEX, 2, 0xf), SRC(C, 1, XYZW),
        OP(32, 3), DST(TEX, 3, 0xf), SRC(C, 1, XXXX), SRC(C, 2, XXXX),
        OP(33, 3), DST(TEX, 4, 0x7), SRC(C, 3, XYZW), SRC(C, 4, XYZW),
        OP(18, 4), DST(TEX, 5, 0xf), SRC(C, 5, XYZW), SRC(C, 1, XYZW),
            SRC(C, 0, XYZW),
        OP(37, 4), DST(TEX, 6, 0x3), SRC(C, 6, XXXX), SRC(C, 7, XYZW),
            SRC(C, 8, XYZW),
        OP(46, 2), DST(A, 0, 0x3), SRC(C, 9, XYZW),
        OP(1, 3), DST(TEX, 7, 0xf), SRC(C, 3, XYZW) | REL, ADDR(1),
        OP(1, 3), DST(TEX, 6, 0xc), SRC(C, 2, XYZW) | REL, ADDR(0),
        OP(2, 3), DST(R, 0, 0xf), SRC(C, 0, XYZW) | ABSMOD, SRC(V, 0, XYZW),
        OP(36, 2), DST(R, 1, 0xf), SRC(C, 10, XYZW),
        OP(2, 3), DST(RAST, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
        OP(32, 3), DST(RAST, 1, 0x1), SRC(C, 10, XXXX), SRC(C, 10, XXXX),
        END
    };

    vs_inputs();
    memset(&vs_ints, 0, sizeof(vs_ints));
    vs_compare("vs20 ops", t, COUNT(t), zeros, 16u);
}

/* The reference test's static flow control: loop over c[aL], rep, if /
 * else on b#, callnz and call. */
static const v9x_u32 flow[] = {
    VS(2, 0), DCL2(0, 0u),
    OP(48, 5), DST(I, 0, 0xf), N(3), N(2), N(1), N(0),
    OP(47, 2), DST(B, 0, 0xf), N(1),
    OP(27, 2), SRC(AL, 0, XYZW), SRC(I, 0, XYZW),
        OP(2, 4), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 0, XYZW) | REL,
            LOOPREG,
    OP(29, 0),
    OP(1, 2), DST(TEX, 0, 0xf), SRC(R, 0, XYZW),
    OP(38, 1), SRC(I, 1, XYZW),
        OP(2, 3), DST(R, 1, 0xf), SRC(R, 1, XYZW), SRC(C, 1, XYZW),
    OP(39, 0),
    OP(1, 2), DST(TEX, 1, 0xf), SRC(R, 1, XYZW),
    OP(40, 1), SRC(B, 0, XXXX),
        OP(1, 2), DST(TEX, 2, 0xf), SRC(C, 1, XYZW),
    OP(42, 0),
        OP(1, 2), DST(TEX, 2, 0xf), SRC(C, 2, XYZW),
    OP(43, 0),
    OP(40, 1), SRC(B, 1, XXXX),
        OP(1, 2), DST(TEX, 3, 0xf), SRC(C, 1, XYZW),
    OP(42, 0),
        OP(1, 2), DST(TEX, 3, 0xf), SRC(C, 2, XYZW),
    OP(43, 0),
    OP(40, 1), SRC(B, 1, XXXX) | NOT,
        OP(1, 2), DST(TEX, 7, 0xf), SRC(C, 3, XYZW),
    OP(43, 0),
    OP(26, 2), SRC(L, 1, XXXX), SRC(B, 0, XXXX),
    OP(26, 2), SRC(L, 2, XXXX), SRC(B, 1, XXXX),
    OP(25, 1), SRC(L, 3, XXXX),
    OP(1, 2), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
    OP(28, 0),
    OP(30, 1), SRC(L, 1, XXXX),
        OP(1, 2), DST(TEX, 4, 0xf), SRC(C, 4, XYZW),
    OP(28, 0),
    OP(30, 1), SRC(L, 2, XXXX),
        OP(1, 2), DST(TEX, 5, 0xf), SRC(C, 5, XYZW),
    OP(28, 0),
    OP(30, 1), SRC(L, 3, XXXX),
        OP(1, 2), DST(TEX, 6, 0xf), SRC(C, 5, XYZW),
    OP(28, 0),
    END
};

static void test_vs20_flow(void)
{
    static const float c[6][4] = {
        { 0.0f, 0.0f, 0.0f, 0.0f }, { 1.0f, 2.0f, 3.0f, 4.0f },
        { 10.0f, 20.0f, 30.0f, 40.0f }, { 100.0f, 200.0f, 300.0f, 400.0f },
        { 0.5f, 1.0f, 1.5f, 2.0f }, { -1.0f, -2.0f, -3.0f, -4.0f }
    };

    vs_inputs();
    memset(&vs_ints, 0, sizeof(vs_ints));
    vs_ints.i[1][0] = 2;
    vs_compare("vs20 flow, b1 false", flow, COUNT(flow), c, 6u);
    vs_ints.b[1] = 1u;
    vs_ints.b[0] = 0u;
    vs_ints.i[1][0] = 0;
    vs_compare("vs20 flow, b1 true", flow, COUNT(flow), c, 6u);
    memset(&vs_ints, 0, sizeof(vs_ints));
}

/* An input the declaration lacks (dcl_texcoord6 v6 in 3DMark03): read
 * as (0, 0, 0, 1), not fetched. */
static void test_vs_defaulted(void)
{
    static const v9x_u32 t[] = {
        VS(2, 0), DCL2(0, 0u), DCL2(6, 5u | (6ul << 16)),
        OP(1, 2), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
        OP(2, 3), DST(TEX, 0, 0xf), SRC(V, 6, XYZW), SRC(V, 0, XYZW),
        OP(1, 2), DST(TEX, 1, 0xf), SRC(V, 6, WZYX),
        END
    };

    vs_inputs();
    memset(&vs_ints, 0, sizeof(vs_ints));
    vs_defaulted = 1ul << 6;
    vs_compare("defaulted input", t, COUNT(t), zeros, 16u);
    vs_defaulted = 0ul;
}

/*
 * Point mode: 3DMark03's contrail shader's shape (the vs_1_1 in
 * docs\probe\gcn-hwvp-claim-2026-12-21\3dmark03-exe-opts-shaders.txt):
 * oPos by a matrix whose W is not 1, oPts from v1.x over the eye depth,
 * held by the shader to c5's range; each corner, with and without
 * sprites. Then a program without oPts: the default size, held to the
 * table's min and max from both sides.
 */
static void test_vs_points(void)
{
    static const float c[6][4] = {
        { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.5f, 1.5f },
        { 0.0f, 0.0f, 1.0f, 0.0f }, { 1.0f, 64.0f, 32.0f, 0.0f }
    };
    static const v9x_u32 contrail[] = {
        VS(1, 1), DCL_V(0, 0u), DCL_V(1, 4u), DCL_V(2, 10u),
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        OP(9, 0), DST(R, 0, 0x4), SRC(V, 0, XYZW), SRC(C, 4, XYZW),
        OP(6, 0), DST(R, 0, 0x4), SRC(R, 0, 0xaaul),
        OP(5, 0), DST(R, 1, 0x1), SRC(V, 1, XXXX), SRC(R, 0, 0xaaul),
        OP(5, 0), DST(R, 1, 0x1), SRC(C, 5, 0xaaul), SRC(R, 1, XXXX),
        OP(11, 0), DST(R, 1, 0x1), SRC(R, 1, XXXX), SRC(C, 5, XXXX),
        OP(10, 0), DST(RAST, 2, 0x1), SRC(R, 1, XXXX), SRC(C, 5, YYYY),
        OP(1, 0), DST(ATTR, 0, 0xf), SRC(V, 2, XYZW),
        OP(1, 0), DST(TEX, 1, 0x3), SRC(V, 0, XYZW),
        END
    };
    static const v9x_u32 fixed[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        END
    };
    char name[48];
    v9x_u32 corner;

    vs_inputs();
    memset(&vs_ints, 0, sizeof(vs_ints));
    vs_point_fig[0] = 1.0f / 640.0f;
    vs_point_fig[1] = 1.0f / 480.0f;
    vs_point_fig[2] = 1.0f;
    vs_point_fig[3] = 64.0f;
    vs_point_fig[4] = 3.0f;
    for (corner = 0u; corner < 4u; ++corner) {
        vs_corner = corner;
        vs_points = V9X_VI_VS_POINTS;
        sprintf(name, "point corner %lu", (unsigned long)corner);
        vs_compare(name, contrail, COUNT(contrail), c, 6u);
        vs_points = V9X_VI_VS_POINTS | V9X_VI_VS_SPRITE;
        sprintf(name, "sprite corner %lu", (unsigned long)corner);
        vs_compare(name, contrail, COUNT(contrail), c, 6u);
    }
    vs_corner = 3u;
    vs_compare("sprite, default size", fixed, COUNT(fixed), c, 6u);
    vs_point_fig[4] = 100.0f;
    vs_compare("sprite, size past max", fixed, COUNT(fixed), c, 6u);
    vs_point_fig[4] = 0.25f;
    vs_compare("sprite, size under min", fixed, COUNT(fixed), c, 6u);
    vs_points = 0ul;
    vs_corner = 0ul;
}

/* Table fog over a program that writes oFog 0 and one that writes none,
 * at W and at z / W, and with point mode sharing its table entry. */
static void test_vs_fog(void)
{
    /* Position (v0.x, v0.y, 25, 50): z / W 0.5; c4 zero for oFog. */
    static const float c[5][4] = {
        { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f, 25.0f }, { 0.0f, 0.0f, 0.0f, 50.0f },
        { 0.0f, 0.0f, 0.0f, 0.0f }
    };
    static const v9x_u32 writes[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        OP(1, 0), DST(RAST, 1, 0xf), SRC(C, 4, XYZW),
        END
    };
    static const v9x_u32 none[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(20, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        END
    };
    static const struct {
        const char *name;
        v9x_u32 fog;
        float a;
        float b;
    } rows[] = {
        { "fog linear W", V9X_VI_VS_FOG_LINEAR | V9X_VI_VS_FOG_W,
          1.1f, -0.01f },
        { "fog linear W, near", V9X_VI_VS_FOG_LINEAR | V9X_VI_VS_FOG_W,
          2.0f, -0.01f },
        { "fog linear W, far", V9X_VI_VS_FOG_LINEAR | V9X_VI_VS_FOG_W,
          2.0f, -0.1f },
        { "fog linear z", V9X_VI_VS_FOG_LINEAR, 1.0f, -0.75f },
        { "fog exp W", V9X_VI_VS_FOG_EXP | V9X_VI_VS_FOG_W,
          0.0f, -0.0144f },
        { "fog exp z", V9X_VI_VS_FOG_EXP, -0.1f, -1.5f },
        { "fog exp2 W", V9X_VI_VS_FOG_EXP2 | V9X_VI_VS_FOG_W,
          0.0f, 0.024f },
        { "fog exp2 z", V9X_VI_VS_FOG_EXP2, 0.1f, 1.5f }
    };
    v9x_u32 n;

    vs_inputs();
    input.v[0][3] = 1.0f;
    memset(&vs_ints, 0, sizeof(vs_ints));
    for (n = 0u; n < COUNT(rows); ++n) {
        vs_fog = rows[n].fog;
        vs_fog_fig[0] = rows[n].a;
        vs_fog_fig[1] = rows[n].b;
        vs_compare(rows[n].name, writes, COUNT(writes), c, 5u);
        vs_compare(rows[n].name, none, COUNT(none), c, 5u);
    }
    vs_points = V9X_VI_VS_POINTS;
    vs_corner = 3u;
    vs_point_fig[0] = 1.0f / 640.0f;
    vs_point_fig[1] = 1.0f / 480.0f;
    vs_point_fig[2] = 1.0f;
    vs_point_fig[3] = 64.0f;
    vs_point_fig[4] = 3.0f;
    vs_compare("fog on a point", none, COUNT(none), c, 5u);
    vs_points = 0ul;
    vs_corner = 0ul;
    vs_fog = 0ul;
}

/* oD0, oD1 and oFog written outside 0..1 leave held to it; oT# do not.
 * The first is the rock of 3DMark03's Mother Nature, lit by an oD0 of
 * about -13 (docs\issues\2026-12-24-gcn-hwvp-colour-not-clamped.md),
 * whole and with one channel written. */
static void test_vs_output_range(void)
{
    static const float c[3][4] = {
        { -13.276f, -29.11f, -0.60887f, 0.0f },
        { 3.0f, -3.0f, 0.25f, 1.5f },
        { -2.0f, 2.0f, 0.5f, 0.0f }
    };
    static const v9x_u32 rock[] = {
        VS(1, 1), DCL_V(0, 0u), DCL_V(1, 3u),
        OP(1, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
        OP(8, 0), DST(ATTR, 0, 0x7), SRC(C, 0, XYZW), SRC(V, 1, XYZW),
        END
    };
    static const v9x_u32 over[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(1, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
        OP(1, 0), DST(ATTR, 0, 0xf), SRC(C, 1, XYZW),
        OP(1, 0), DST(ATTR, 1, 0xf), SRC(C, 2, XYZW),
        OP(1, 0), DST(RAST, 1, 0xf), SRC(C, 1, XXXX),
        OP(1, 0), DST(TEX, 0, 0xf), SRC(C, 0, XYZW),
        END
    };
    static const v9x_u32 under[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(1, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
        OP(1, 0), DST(RAST, 1, 0xf), SRC(C, 2, XXXX),
        END
    };

    vs_inputs();
    input.v[1][0] = 0.5431f;
    input.v[1][1] = 0.211f;
    input.v[1][2] = -0.8128f;
    memset(&vs_ints, 0, sizeof(vs_ints));
    vs_compare("range, a dark oD0", rock, COUNT(rock), c, 3u);
    VCHECK(want.d[0][0] == 0.0f && want.d[0][3] == 1.0f);
    vs_compare("range, both colours and oFog over", over, COUNT(over), c, 3u);
    VCHECK(want.d[0][0] == 1.0f && want.d[0][1] == 0.0f &&
           want.d[0][2] == 0.25f && want.d[1][1] == 1.0f &&
           want.fog == 1.0f && want.t[0][0] == -13.276f);
    vs_compare("range, oFog under", under, COUNT(under), c, 3u);
    VCHECK(want.fog == 0.0f);
}

static void test_vs_refused(void)
{
    struct v9x_vi_vs_desc desc;
    struct v9x_vi_vs_info info;
    v9x_u32 where = 0u;
    static const v9x_u32 vs3[] = { VS(3, 0), END };

    /* A 3.0, and a 2.0 with its flow control left in. */
    memset(&desc, 0, sizeof(desc));
    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 128u;
    VCHECK(v9x_sm_parse(vs3, COUNT(vs3), &program, &where) == V9X_SM_OK);
    VCHECK(v9x_vi_vs_build(code, V9X_VI_VS_WORDS_MAX, &program, &desc,
                           &info) == V9X_STATUS_UNSUPPORTED);
    VCHECK(v9x_sm_parse(flow, COUNT(flow), &program, &where) == V9X_SM_OK);
    VCHECK(v9x_vi_vs_build(code, V9X_VI_VS_WORDS_MAX, &program, &desc,
                           &info) == V9X_STATUS_UNSUPPORTED);
}

unsigned int v9x_run_vi_vs_tests(void)
{
    vs_failures = 0u;
    test_vs_transform();
    test_vs_arithmetic();
    test_vs_scalar();
    test_vs_relative();
    test_vs_gta_shadow();
    test_vs20_ops();
    test_vs20_flow();
    test_vs_defaulted();
    test_vs_points();
    test_vs_fog();
    test_vs_output_range();
    test_vs_refused();
    printf("vi_vs: %s\n", vs_failures == 0u ? "all passed" : "FAILED");
    return vs_failures;
}
