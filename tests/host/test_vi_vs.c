/*
 * The vs_1_1 translator (vi_vs.c) against the reference (v9x_sm_run_vs):
 * each program parsed once, run by the reference, translated and run in
 * the host's GCN model, and every exported channel compared. The table
 * and the vertex live in one block of the model's memory, which its s_load
 * and its buffer loads both read.
 */
#include <stdio.h>
#include <string.h>
#include "gcn_sim.h"
#include "velocity9x/vi_vs.h"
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
/* The constant block, after the table's seventeen entries. */
#define CONSTS_AT      0x110ul
#define VERTEX_STRIDE  256ul
#define MEMORY_DWORDS  0x1000ul
#define D3DDECLTYPE_FLOAT4 3ul

static v9x_u32 memory[MEMORY_DWORDS];
static v9x_u32 code[V9X_VI_VS_WORDS_MAX];
static V9X_SM_INST room[64];
static V9X_SM_PROGRAM program;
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
    V9X_SM_CONSTANTS k;
    v9x_u32 where = 0u;
    v9x_u32 word3 = 0u;
    v9x_u32 n;
    v9x_u32 ch;
    int same = 1;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 64u;
    VCHECK(v9x_sm_parse(tokens, count, &program, &where) == V9X_SM_OK);
    memset(&k, 0, sizeof(k));
    k.c = c;
    k.c_count = c_count;
    VCHECK(v9x_sm_run_vs(&program, &k, &input, &want) == V9X_SM_OK);

    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        desc.offset[n] = 16u * n;
    }
    memset(&info, 0, sizeof(info));
    if (v9x_vi_vs_build(code, V9X_VI_VS_WORDS_MAX, &program, &desc,
                        &info) != V9X_STATUS_OK) {
        printf("FAIL %s: not translated\n", name);
        ++vs_failures;
        return;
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
            vs_float_put(VERTEX_AT / 4u + 4u * n + ch, input.v[n][ch]);
        }
    }
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP] =
        TABLE_LOW + CONSTS_AT;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 1u] = 0u;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 2u] = 16u * c_count;
    memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 3u] = word3;
    v9x_vi_vs_constants(&program, c, c_count,
                        memory + CONSTS_AT / 4u,
                        V9X_VI_VS_CONSTANTS);

    v9x_gcn_sim_reset(&sim);
    sim.v[0][0] = 0u;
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

static void test_vs_refused(void)
{
    struct v9x_vi_vs_desc desc;
    struct v9x_vi_vs_info info;
    v9x_u32 where = 0u;
    static const v9x_u32 vs2[] = { VS(2, 0), END };

    memset(&desc, 0, sizeof(desc));
    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 64u;
    VCHECK(v9x_sm_parse(vs2, COUNT(vs2), &program, &where) == V9X_SM_OK);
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
    test_vs_refused();
    printf("vi_vs: %s\n", vs_failures == 0u ? "all passed" : "FAILED");
    return vs_failures;
}
