/*
 * The vertex shader reference interpreter (v9x_sm_run_vs, shader9.h) on
 * hand-assembled vs_1_1 programs, each expected value worked by hand from
 * the instruction's page (the rules at the top of d3d_shader9_vs_ref.c).
 */
#include <stdio.h>
#include <string.h>
#include "velocity9x/shader9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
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
#define XYZW 0xe4ul
#define XXXX 0x00ul
#define YYYY 0x55ul
#define WWWW 0xfful
#define WZYX 0x1bul
#define NEGATE (1ul << 24)
#define REL 0x00002000ul
/* Files. */
#define R 0u
#define V 1u
#define C 2u
#define A 3u
#define RAST 4u
#define ATTR 5u
#define TEX 6u
/* Opcodes. */
#define MOV 1u
#define ADD 2u
#define MAD 4u
#define MUL 5u
#define RCP 6u
#define RSQ 7u
#define DP3 8u
#define DP4 9u
#define MIN 10u
#define MAX 11u
#define SLT 12u
#define SGE 13u
#define EXPF 14u
#define LOGF 15u
#define LIT 16u
#define DSTOP 17u
#define FRC 19u
#define M4X4 20u
#define M3X3 23u
#define DCL 31u
#define EXPP 78u
#define DEF 81u
/* Float bits. */
#define F0 0x00000000ul
#define F1 0x3f800000ul
#define F2 0x40000000ul
#define F3 0x40400000ul
#define F4 0x40800000ul
#define F05 0x3f000000ul
#define FM1 0xbf800000ul
#define F25 0x40200000ul        /* 2.5 */
#define FM15 0xbfc00000ul       /* -1.5 */
/* dcl_position v0, dcl_color v1 (usage 10), no length field at 1.1. */
#define DCL_V(n, usage) OP(DCL, 0), (0x80000000ul | (usage)), DST(V, n, 0xf)

static V9X_SM_INST room[64];
static V9X_SM_PROGRAM program;
static V9X_SM_VS_INPUT input;
static V9X_SM_VS_OUTPUT out;

static int close_to(float got, float want)
{
    float d = got - want;
    float scale = want < 0.0f ? -want : want;

    if (scale < 1.0f) {
        scale = 1.0f;
    }
    return d <= 1.0e-5f * scale && d >= -1.0e-5f * scale;
}

static int quad_is(const float *got, float x, float y, float z, float w)
{
    return close_to(got[0], x) && close_to(got[1], y) &&
           close_to(got[2], z) && close_to(got[3], w);
}

static v9x_u32 run(const v9x_u32 *tokens, v9x_u32 count,
                   const V9X_SM_CONSTANTS *k)
{
    v9x_u32 where = 0u;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 64u;
    if (v9x_sm_parse(tokens, count, &program, &where) != V9X_SM_OK) {
        printf("FAIL %s: parse stopped at token %lu\n", __FILE__,
               (unsigned long)where);
        ++failures;
        return V9X_SM_MALFORMED;
    }
    return v9x_sm_run_vs(&program, k, &input, &out);
}

#define COUNT(a) ((v9x_u32)(sizeof(a) / sizeof((a)[0])))

static void test_transform(void)
{
    /* m4x4 oPos, v0, c0 with c0-c3 the rows (1 2 0 0) (0 1 0 3)
     * (0 0 2 0) (0 0 0 1); v0 (1 2 3 1): x 1+4 = 5, y 2+3 = 5, z 6,
     * w 1. mov oD0, v1; mov oT0.xy, v0.wzyx: (1, 3). */
    static const v9x_u32 t[] = {
        VS(1, 1), DCL_V(0, 0u), DCL_V(1, 10u),
        OP(DEF, 0), DST(C, 0, 0xf), F1, F2, F0, F0,
        OP(DEF, 0), DST(C, 1, 0xf), F0, F1, F0, F3,
        OP(DEF, 0), DST(C, 2, 0xf), F0, F0, F2, F0,
        OP(DEF, 0), DST(C, 3, 0xf), F0, F0, F0, F1,
        OP(M4X4, 0), DST(RAST, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        OP(MOV, 0), DST(ATTR, 0, 0xf), SRC(V, 1, XYZW),
        OP(MOV, 0), DST(TEX, 0, 0x3), SRC(V, 0, WZYX),
        END
    };

    memset(&input, 0, sizeof(input));
    input.v[0][0] = 1.0f; input.v[0][1] = 2.0f;
    input.v[0][2] = 3.0f; input.v[0][3] = 1.0f;
    input.v[1][0] = 0.25f; input.v[1][1] = 0.5f;
    input.v[1][2] = 0.75f; input.v[1][3] = 1.0f;
    CHECK(run(t, COUNT(t), 0) == V9X_SM_OK);
    CHECK(quad_is(out.pos, 5.0f, 5.0f, 6.0f, 1.0f));
    CHECK(quad_is(out.d[0], 0.25f, 0.5f, 0.75f, 1.0f));
    CHECK(close_to(out.t[0][0], 1.0f) && close_to(out.t[0][1], 3.0f));
    CHECK(out.written == (V9X_SM_VS_WROTE_POS | V9X_SM_VS_WROTE_D0 |
                          V9X_SM_VS_WROTE_T0));
}

static void test_arithmetic(void)
{
    /* c0 (1 2 3 4), c1 (2 0.5 -1 0.5).
     * add r0, c0, c1        (3 2.5 2 4.5)
     * mul r1, c0, -c1       (-2 -1 3 -2)
     * mad r2, c0, c1, c0    (3 3 0 6)
     * min r3, c0, c1        (1 0.5 -1 0.5); max -> oT1 (2 2 3 4)
     * slt r4, c0, c1        (1 0 0 0); sge -> oT2 (0 1 1 1)
     * dp3 r5, c0, c1        2 + 1 - 3 = 0; dp4 -> oT3 2
     * mov oD1, r0; oT4 r1; oT5 r2; oT6 r3; oT7 r4; oFog r5.x */
    static const v9x_u32 t[] = {
        VS(1, 1),
        OP(DEF, 0), DST(C, 0, 0xf), F1, F2, F3, F4,
        OP(DEF, 0), DST(C, 1, 0xf), F2, F05, FM1, F05,
        OP(ADD, 0), DST(R, 0, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(MUL, 0), DST(R, 1, 0xf), SRC(C, 0, XYZW),
            SRC(C, 1, XYZW) | NEGATE,
        OP(MAD, 0), DST(R, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
            SRC(C, 0, XYZW),
        OP(MIN, 0), DST(R, 3, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(MAX, 0), DST(TEX, 1, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(SLT, 0), DST(R, 4, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(SGE, 0), DST(TEX, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(DP3, 0), DST(R, 5, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(DP4, 0), DST(TEX, 3, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(MOV, 0), DST(ATTR, 1, 0xf), SRC(R, 0, XYZW),
        OP(MOV, 0), DST(TEX, 4, 0xf), SRC(R, 1, XYZW),
        OP(MOV, 0), DST(TEX, 5, 0xf), SRC(R, 2, XYZW),
        OP(MOV, 0), DST(TEX, 6, 0xf), SRC(R, 3, XYZW),
        OP(MOV, 0), DST(TEX, 7, 0xf), SRC(R, 4, XYZW),
        OP(MOV, 0), DST(RAST, 1, 0x1), SRC(R, 5, XXXX),
        END
    };

    CHECK(run(t, COUNT(t), 0) == V9X_SM_OK);
    CHECK(quad_is(out.d[1], 3.0f, 2.5f, 2.0f, 4.5f));
    CHECK(quad_is(out.t[4], -2.0f, -1.0f, 3.0f, -2.0f));
    CHECK(quad_is(out.t[5], 3.0f, 3.0f, 0.0f, 6.0f));
    CHECK(quad_is(out.t[6], 1.0f, 0.5f, -1.0f, 0.5f));
    CHECK(quad_is(out.t[1], 2.0f, 2.0f, 3.0f, 4.0f));
    CHECK(quad_is(out.t[7], 1.0f, 0.0f, 0.0f, 0.0f));
    CHECK(quad_is(out.t[2], 0.0f, 1.0f, 1.0f, 1.0f));
    CHECK(quad_is(out.t[3], 2.0f, 2.0f, 2.0f, 2.0f));
    CHECK(close_to(out.fog, 0.0f));
    CHECK((out.written & V9X_SM_VS_WROTE_FOG) != 0u);
}

static void test_scalar(void)
{
    /* c0 (4 2.5 -1.5 0.5).
     * rcp oT0, c0.x            0.25
     * rsq oT1, c0.x            1/sqrt(4) = 0.5
     * exp oT2, c0.w            2^0.5 = 1.41421
     * log oT3, c0.x            2
     * frc oT4, c0              (0 0.5 0.5 0.5): -1.5 - (-2) = 0.5
     * expp oT5, c0.y           (2^2 = 4, 0.5, 2^2.5 = 5.65685, 1)
     * lit oT6, (0.5 2 0 3)     (1, 0.5, 2^3 = 8, 1)
     * dst oT7, (0 2 3 0), (0 4 0 5)  (1, 8, 3, 5) */
    static const v9x_u32 t[] = {
        VS(1, 1),
        OP(DEF, 0), DST(C, 0, 0xf), F4, F25, FM15, F05,
        OP(DEF, 0), DST(C, 1, 0xf), F05, F2, F0, F3,
        OP(DEF, 0), DST(C, 2, 0xf), F0, F2, F3, F0,
        OP(DEF, 0), DST(C, 3, 0xf), F0, F4, F0, 0x40a00000ul,
        OP(RCP, 0), DST(TEX, 0, 0xf), SRC(C, 0, XXXX),
        OP(RSQ, 0), DST(TEX, 1, 0xf), SRC(C, 0, XXXX),
        OP(EXPF, 0), DST(TEX, 2, 0xf), SRC(C, 0, WWWW),
        OP(LOGF, 0), DST(TEX, 3, 0xf), SRC(C, 0, XXXX),
        OP(FRC, 0), DST(TEX, 4, 0xf), SRC(C, 0, XYZW),
        OP(EXPP, 0), DST(TEX, 5, 0xf), SRC(C, 0, YYYY),
        OP(LIT, 0), DST(TEX, 6, 0xf), SRC(C, 1, XYZW),
        OP(DSTOP, 0), DST(TEX, 7, 0xf), SRC(C, 2, XYZW), SRC(C, 3, XYZW),
        END
    };

    CHECK(run(t, COUNT(t), 0) == V9X_SM_OK);
    CHECK(quad_is(out.t[0], 0.25f, 0.25f, 0.25f, 0.25f));
    CHECK(quad_is(out.t[1], 0.5f, 0.5f, 0.5f, 0.5f));
    CHECK(close_to(out.t[2][0], 1.41421356f));
    CHECK(quad_is(out.t[3], 2.0f, 2.0f, 2.0f, 2.0f));
    CHECK(quad_is(out.t[4], 0.0f, 0.5f, 0.5f, 0.5f));
    CHECK(quad_is(out.t[5], 4.0f, 0.5f, 5.65685425f, 1.0f));
    CHECK(quad_is(out.t[6], 1.0f, 0.5f, 8.0f, 1.0f));
    CHECK(quad_is(out.t[7], 1.0f, 8.0f, 3.0f, 5.0f));
}

static void test_relative(void)
{
    /* Constants from the application: c0 (1.5 0 0 0), c2 (7 7 7 7),
     * c3 (9 9 9 9). mov a0.x, c0.x floors to 1; mov oT0, c[a0.x + 1] is
     * c2; mov oT1, c[a0.x + 2] is c3; mov oT2, c[a0.x + 9] is past the
     * four given, so 0. m3x3 oT3, (1 1 1), c[a0.x + 1] reads c2, c3, c4
     * (0): (21, 27, 0). */
    static const float c[4][4] = {
        { 1.5f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f },
        { 7.0f, 7.0f, 7.0f, 7.0f }, { 9.0f, 9.0f, 9.0f, 9.0f }
    };
    static const v9x_u32 t[] = {
        VS(1, 1), DCL_V(0, 0u),
        OP(MOV, 0), DST(A, 0, 0x1), SRC(C, 0, XXXX),
        OP(MOV, 0), DST(TEX, 0, 0xf), SRC(C, 1, XYZW) | REL,
        OP(MOV, 0), DST(TEX, 1, 0xf), SRC(C, 2, XYZW) | REL,
        OP(MOV, 0), DST(TEX, 2, 0xf), SRC(C, 9, XYZW) | REL,
        OP(M3X3, 0), DST(TEX, 3, 0x7), SRC(V, 0, XYZW),
            SRC(C, 1, XYZW) | REL,
        END
    };
    V9X_SM_CONSTANTS k;

    memset(&k, 0, sizeof(k));
    k.c = c;
    k.c_count = 4u;
    memset(&input, 0, sizeof(input));
    input.v[0][0] = 1.0f; input.v[0][1] = 1.0f; input.v[0][2] = 1.0f;
    CHECK(run(t, COUNT(t), &k) == V9X_SM_OK);
    CHECK(quad_is(out.t[0], 7.0f, 7.0f, 7.0f, 7.0f));
    CHECK(quad_is(out.t[1], 9.0f, 9.0f, 9.0f, 9.0f));
    CHECK(quad_is(out.t[2], 0.0f, 0.0f, 0.0f, 0.0f));
    CHECK(close_to(out.t[3][0], 21.0f) && close_to(out.t[3][1], 27.0f) &&
          close_to(out.t[3][2], 0.0f));

    /* a0 from -0.5 floors to -1 (truncation would give 0): c[a0.x + 3]
     * is c2. */
    {
        static const float cn[4][4] = {
            { -0.5f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f },
            { 7.0f, 7.0f, 7.0f, 7.0f }, { 9.0f, 9.0f, 9.0f, 9.0f }
        };
        static const v9x_u32 tn[] = {
            VS(1, 1),
            OP(MOV, 0), DST(A, 0, 0x1), SRC(C, 0, XXXX),
            OP(MOV, 0), DST(TEX, 0, 0xf), SRC(C, 3, XYZW) | REL,
            END
        };

        k.c = cn;
        CHECK(run(tn, COUNT(tn), &k) == V9X_SM_OK);
        CHECK(quad_is(out.t[0], 7.0f, 7.0f, 7.0f, 7.0f));
    }
}

static void test_refused(void)
{
    /* A pixel shader, and a vs_2_0, are not this interpreter's. */
    static const v9x_u32 ps[] = { 0xffff0101ul, END };
    static const v9x_u32 vs2[] = { VS(2, 0), END };

    CHECK(run(ps, COUNT(ps), 0) == V9X_SM_UNSUPPORTED);
    CHECK(run(vs2, COUNT(vs2), 0) == V9X_SM_UNSUPPORTED);
}

unsigned int v9x_run_d3d_shader9_vs_ref_tests(void)
{
    failures = 0u;
    test_transform();
    test_arithmetic();
    test_scalar();
    test_relative();
    test_refused();
    printf("d3d_shader9_vs_ref: %s\n", failures == 0u ? "all passed"
                                                       : "FAILED");
    return failures;
}
