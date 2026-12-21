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

/* ---- vs_2_0 ---------------------------------------------------------- */

#define I 7u
#define B 14u
#define AL 15u
#define L 18u
#define CALL 25u
#define CALLNZ 26u
#define LOOP 27u
#define RET 28u
#define ENDLOOP 29u
#define LABEL 30u
#define POW 32u
#define CRS 33u
#define SGN 34u
#define ABSOP 35u
#define NRM 36u
#define SINCOS 37u
#define REP 38u
#define ENDREP 39u
#define IF 40u
#define ELSE 42u
#define ENDIF 43u
#define MOVA 46u
#define DEFB 47u
#define DEFI 48u
#define LRP 18u
#define NOT (13ul << 24)
/* 2.0's relative address token: a0's component, or aL. */
#define ADDR(comp) (0x80000000ul | FILEBITS(A) | ((v9x_u32)(comp) << 16))
#define LOOPREG (0x80000000ul | FILEBITS(AL))
#define DCL2(n, usage) OP(DCL, 2), (0x80000000ul | (usage)), DST(V, n, 0xf)
/* Integer bits. */
#define N(x) ((v9x_u32)(x))

static V9X_SM_INST flat_room[512];
static V9X_SM_PROGRAM flat;
static V9X_SM_VS_OUTPUT flat_out;

/* program (parsed by run) unrolled under k, and the unrolled program run
 * to the same outputs, with no flow control left in it. */
static void check_flatten(const char *name, const V9X_SM_CONSTANTS *k)
{
    v9x_u32 n;
    int same = 1;

    memset(&flat, 0, sizeof(flat));
    flat.inst = flat_room;
    flat.room = 512u;
    if (v9x_sm_vs_flatten(&program, k, &flat) != V9X_SM_OK) {
        printf("FAIL %s: not unrolled\n", name);
        ++failures;
        return;
    }
    for (n = 0u; n < flat.count; ++n) {
        v9x_u32 op = flat.inst[n].op;

        CHECK(op != IF && op != ELSE && op != ENDIF && op != LOOP &&
              op != ENDLOOP && op != REP && op != ENDREP && op != CALL &&
              op != CALLNZ && op != RET && op != LABEL);
        CHECK(flat.inst[n].src[0].rel == 0u ||
              flat.inst[n].src[0].rel_file != AL);
    }
    CHECK(v9x_sm_run_vs(&flat, k, &input, &flat_out) == V9X_SM_OK);
    for (n = 0u; n < 4u; ++n) {
        v9x_u32 t;

        same &= close_to(flat_out.pos[n], out.pos[n]);
        same &= close_to(flat_out.d[0][n], out.d[0][n]);
        same &= close_to(flat_out.d[1][n], out.d[1][n]);
        for (t = 0u; t < 8u; ++t) {
            same &= close_to(flat_out.t[t][n], out.t[t][n]);
        }
    }
    same &= flat_out.written == out.written;
    if (!same) {
        printf("FAIL %s: the unrolled program differs\n", name);
        ++failures;
    }
}

static void test_vs20_ops(void)
{
    /* c0 (-2.5 0 3 4), c1 (3 0 4 7), c2 (2 ...), c3 (1 2 3 0),
     * c4 (4 5 6 0), c5 (0.25 ...), c6 (1 ...), c9 (1.5 -0.4 ...).
     * abs oT0, c0            (2.5 0 3 4)
     * sgn oT1, c0            (-1 0 1 1)
     * nrm oT2, c1            /5: (0.6 0 0.8 1.4)
     * pow oT3, c1.x, c2.x    9
     * crs oT4.xyz, c3, c4    (-3 6 -3), w left 1
     * lrp oT5, c5, c1, c0    0.25 c1 + 0.75 c0: (-1.125 0 3.25 4.75)
     * sincos oT6.xy, c6.x    (cos 1, sin 1)
     * mova a0.xy, c9         x round(1.5) 2, y round(-0.4) 0
     * mov oT7, c[a0.y + 3]   c3; mov oD1, c[a0.x + 2] c4 */
    static const v9x_u32 t[] = {
        VS(2, 0),
        OP(DEF, 5), DST(C, 0, 0xf), 0xc0200000ul, F0, F3, F4,
        OP(DEF, 5), DST(C, 1, 0xf), F3, F0, F4, 0x40e00000ul,
        OP(DEF, 5), DST(C, 2, 0xf), F2, F2, F2, F2,
        OP(DEF, 5), DST(C, 3, 0xf), F1, F2, F3, F0,
        OP(DEF, 5), DST(C, 4, 0xf), F4, 0x40a00000ul, 0x40c00000ul, F0,
        OP(DEF, 5), DST(C, 5, 0xf), 0x3e800000ul, 0x3e800000ul,
            0x3e800000ul, 0x3e800000ul,
        OP(DEF, 5), DST(C, 6, 0xf), F1, F1, F1, F1,
        OP(DEF, 5), DST(C, 9, 0xf), 0x3fc00000ul, 0xbecccccdul, F0, F0,
        OP(ABSOP, 2), DST(TEX, 0, 0xf), SRC(C, 0, XYZW),
        OP(SGN, 4), DST(TEX, 1, 0xf), SRC(C, 0, XYZW), SRC(R, 10, XYZW),
            SRC(R, 11, XYZW),
        OP(NRM, 2), DST(TEX, 2, 0xf), SRC(C, 1, XYZW),
        OP(POW, 3), DST(TEX, 3, 0xf), SRC(C, 1, XXXX), SRC(C, 2, XXXX),
        OP(CRS, 3), DST(TEX, 4, 0x7), SRC(C, 3, XYZW), SRC(C, 4, XYZW),
        OP(LRP, 4), DST(TEX, 5, 0xf), SRC(C, 5, XYZW), SRC(C, 1, XYZW),
            SRC(C, 0, XYZW),
        OP(SINCOS, 4), DST(TEX, 6, 0x3), SRC(C, 6, XXXX), SRC(C, 7, XYZW),
            SRC(C, 8, XYZW),
        OP(MOVA, 2), DST(A, 0, 0x3), SRC(C, 9, XYZW),
        OP(MOV, 3), DST(TEX, 7, 0xf), SRC(C, 3, XYZW) | REL, ADDR(1),
        OP(MOV, 3), DST(ATTR, 1, 0xf), SRC(C, 2, XYZW) | REL, ADDR(0),
        END
    };

    memset(&input, 0, sizeof(input));
    CHECK(run(t, COUNT(t), 0) == V9X_SM_OK);
    CHECK(quad_is(out.t[0], 2.5f, 0.0f, 3.0f, 4.0f));
    CHECK(quad_is(out.t[1], -1.0f, 0.0f, 1.0f, 1.0f));
    CHECK(quad_is(out.t[2], 0.6f, 0.0f, 0.8f, 1.4f));
    CHECK(quad_is(out.t[3], 9.0f, 9.0f, 9.0f, 9.0f));
    CHECK(quad_is(out.t[4], -3.0f, 6.0f, -3.0f, 1.0f));
    CHECK(quad_is(out.t[5], -1.125f, 0.0f, 3.25f, 4.75f));
    CHECK(close_to(out.t[6][0], 0.54030231f) &&
          close_to(out.t[6][1], 0.84147098f));
    CHECK(quad_is(out.t[7], 1.0f, 2.0f, 3.0f, 0.0f));
    CHECK(quad_is(out.d[1], 4.0f, 5.0f, 6.0f, 0.0f));
}

/*
 * Static flow control. defi i0 (3 2 1 0): three turns, aL from 2 step 1;
 * defb b0 true. The application's i1 (2 0 0 0) and b1 false.
 *   loop aL, i0: add r0, r0, c[aL]   c2 + c3 + c4
 *   rep i1: add r1, r1, c1           2 c1
 *   if b0 / else                     oT2 c1
 *   if b1 / else                     oT3 c2
 *   if !b1                           oD1 c3
 *   callnz l1, b0                    oT4 c4
 *   callnz l2, b1                    not called: oT5 (0 0 0 1)
 *   call l2                          oT6 c5
 */
static const v9x_u32 flow[] = {
    VS(2, 0), DCL2(0, 0u),
    OP(DEFI, 5), DST(I, 0, 0xf), N(3), N(2), N(1), N(0),
    OP(DEFB, 2), DST(B, 0, 0xf), N(1),
    OP(LOOP, 2), SRC(AL, 0, XYZW), SRC(I, 0, XYZW),
        OP(ADD, 4), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 0, XYZW) | REL,
            LOOPREG,
    OP(ENDLOOP, 0),
    OP(MOV, 2), DST(TEX, 0, 0xf), SRC(R, 0, XYZW),
    OP(REP, 1), SRC(I, 1, XYZW),
        OP(ADD, 3), DST(R, 1, 0xf), SRC(R, 1, XYZW), SRC(C, 1, XYZW),
    OP(ENDREP, 0),
    OP(MOV, 2), DST(TEX, 1, 0xf), SRC(R, 1, XYZW),
    OP(IF, 1), SRC(B, 0, XXXX),
        OP(MOV, 2), DST(TEX, 2, 0xf), SRC(C, 1, XYZW),
    OP(ELSE, 0),
        OP(MOV, 2), DST(TEX, 2, 0xf), SRC(C, 2, XYZW),
    OP(ENDIF, 0),
    OP(IF, 1), SRC(B, 1, XXXX),
        OP(MOV, 2), DST(TEX, 3, 0xf), SRC(C, 1, XYZW),
    OP(ELSE, 0),
        OP(MOV, 2), DST(TEX, 3, 0xf), SRC(C, 2, XYZW),
    OP(ENDIF, 0),
    OP(IF, 1), SRC(B, 1, XXXX) | NOT,
        OP(MOV, 2), DST(ATTR, 1, 0xf), SRC(C, 3, XYZW),
    OP(ENDIF, 0),
    OP(CALLNZ, 2), SRC(L, 1, XXXX), SRC(B, 0, XXXX),
    OP(CALLNZ, 2), SRC(L, 2, XXXX), SRC(B, 1, XXXX),
    OP(CALL, 1), SRC(L, 3, XXXX),
    OP(MOV, 2), DST(RAST, 0, 0xf), SRC(V, 0, XYZW),
    OP(RET, 0),
    OP(LABEL, 1), SRC(L, 1, XXXX),
        OP(MOV, 2), DST(TEX, 4, 0xf), SRC(C, 4, XYZW),
    OP(RET, 0),
    OP(LABEL, 1), SRC(L, 2, XXXX),
        OP(MOV, 2), DST(TEX, 5, 0xf), SRC(C, 5, XYZW),
    OP(RET, 0),
    OP(LABEL, 1), SRC(L, 3, XXXX),
        OP(MOV, 2), DST(TEX, 6, 0xf), SRC(C, 5, XYZW),
    OP(RET, 0),
    END
};

static const float flow_c[6][4] = {
    { 0.0f, 0.0f, 0.0f, 0.0f }, { 1.0f, 2.0f, 3.0f, 4.0f },
    { 10.0f, 20.0f, 30.0f, 40.0f }, { 100.0f, 200.0f, 300.0f, 400.0f },
    { 0.5f, 1.0f, 1.5f, 2.0f }, { -1.0f, -2.0f, -3.0f, -4.0f }
};

static void test_vs20_flow(void)
{
    V9X_SM_CONSTANTS k;

    memset(&k, 0, sizeof(k));
    k.c = flow_c;
    k.c_count = 6u;
    k.i[1][0] = 2;
    memset(&input, 0, sizeof(input));
    input.v[0][0] = 0.5f; input.v[0][1] = -0.5f;
    input.v[0][2] = 0.25f; input.v[0][3] = 1.0f;
    CHECK(run(flow, COUNT(flow), &k) == V9X_SM_OK);
    CHECK(quad_is(out.t[0], 110.5f, 221.0f, 331.5f, 442.0f));
    CHECK(quad_is(out.t[1], 2.0f, 4.0f, 6.0f, 8.0f));
    CHECK(quad_is(out.t[2], 1.0f, 2.0f, 3.0f, 4.0f));
    CHECK(quad_is(out.t[3], 10.0f, 20.0f, 30.0f, 40.0f));
    CHECK(quad_is(out.d[1], 100.0f, 200.0f, 300.0f, 400.0f));
    CHECK(quad_is(out.t[4], 0.5f, 1.0f, 1.5f, 2.0f));
    CHECK(quad_is(out.t[5], 0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(quad_is(out.t[6], -1.0f, -2.0f, -3.0f, -4.0f));
    CHECK(quad_is(out.pos, 0.5f, -0.5f, 0.25f, 1.0f));
    check_flatten("flow, b1 false", &k);

    /* b1 true: oT3 c1, oD1 left (0 0 0 0), oT5 c5; and a rep of no
     * turns leaves oT1 0. The shader's defb b0 holds whatever the
     * application sets. */
    k.b[1] = 1u;
    k.b[0] = 0u;
    k.i[1][0] = 0;
    CHECK(run(flow, COUNT(flow), &k) == V9X_SM_OK);
    CHECK(quad_is(out.t[3], 1.0f, 2.0f, 3.0f, 4.0f));
    CHECK(quad_is(out.d[1], 0.0f, 0.0f, 0.0f, 0.0f));
    CHECK(quad_is(out.t[5], -1.0f, -2.0f, -3.0f, -4.0f));
    CHECK(quad_is(out.t[1], 0.0f, 0.0f, 0.0f, 0.0f));
    CHECK(quad_is(out.t[2], 1.0f, 2.0f, 3.0f, 4.0f));
    check_flatten("flow, b1 true", &k);
}

static void test_vs20_flatten_refused(void)
{
    /* 2.x's ifc is dynamic: not unrolled. A vs_1_1 is not 2.0's. */
    static const v9x_u32 ifc[] = {
        VS(2, 1),
        OP(41, 2) | (1ul << 16), SRC(C, 0, XXXX), SRC(C, 1, XXXX),
        OP(MOV, 2), DST(TEX, 0, 0xf), SRC(C, 0, XYZW),
        OP(ENDIF, 0),
        END
    };
    static const v9x_u32 vs11[] = { VS(1, 1), END };

    memset(&flat, 0, sizeof(flat));
    flat.inst = flat_room;
    flat.room = 512u;
    (void)run(ifc, COUNT(ifc), 0);
    CHECK(v9x_sm_vs_flatten(&program, 0, &flat) == V9X_SM_UNSUPPORTED);
    (void)run(vs11, COUNT(vs11), 0);
    CHECK(v9x_sm_vs_flatten(&program, 0, &flat) == V9X_SM_UNSUPPORTED);

    /* More instructions than room: the loop's three turns into two. */
    {
        V9X_SM_CONSTANTS k;

        memset(&k, 0, sizeof(k));
        (void)run(flow, COUNT(flow), &k);
        flat.room = 4u;
        CHECK(v9x_sm_vs_flatten(&program, &k, &flat) == V9X_SM_FULL);
    }
}

static void test_refused(void)
{
    /* A pixel shader, and a vs_3_0, are not this interpreter's. */
    static const v9x_u32 ps[] = { 0xffff0101ul, END };
    static const v9x_u32 vs3[] = { VS(3, 0), END };

    CHECK(run(ps, COUNT(ps), 0) == V9X_SM_UNSUPPORTED);
    CHECK(run(vs3, COUNT(vs3), 0) == V9X_SM_UNSUPPORTED);
}

unsigned int v9x_run_d3d_shader9_vs_ref_tests(void)
{
    failures = 0u;
    test_transform();
    test_arithmetic();
    test_scalar();
    test_relative();
    test_vs20_ops();
    test_vs20_flow();
    test_vs20_flatten_refused();
    test_refused();
    printf("d3d_shader9_vs_ref: %s\n", failures == 0u ? "all passed"
                                                       : "FAILED");
    return failures;
}
