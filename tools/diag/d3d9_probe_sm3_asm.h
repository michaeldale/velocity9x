/*
 * V9XD9's hand-assembled Shader Model 3.0 tokens, for checks an HLSL
 * compiler will not hold to (scripts\compile-sm3-effects.ps1 writes the
 * compiled ones, d3d9_probe_sm3.h). tests\host\test_vi_ps20.c runs the
 * same tokens against the interpreter. Token layout: um\d3d9types.h
 * (D3DSIO_*, D3DSPR_*, D3DSP_*).
 */
#ifndef V9X_D3D9_PROBE_SM3_ASM_H
#define V9X_D3D9_PROBE_SM3_ASM_H

/*
 * Sm3Temps (slice 5e of docs\plans\directx9c-shader-model-3.md): r11 is
 * TEXCOORD0, then each of r12-r31 is the last swizzled .yzwx, halved,
 * plus TEXCOORD0; r31.xy gains r12.wz; oC0 = r31 / 16 + 1 / 2.
 *
 *   ps_3_0
 *   dcl_texcoord0 v0
 *   def c0, 0.5, 0.0625, 0.5, 0
 *   mov r11, v0
 *   mad r12, r11.yzwx, c0.x, v0     ... to r31 from r30
 *   add r31.xy, r31, r12.wzyx
 *   mad r0, r31, c0.y, c0.z
 *   mov oC0, r0
 */
#define D9_SM3_TEMP_MAD(n) \
    0x04000004ul, 0x800f0000ul | (n), 0x80390000ul | ((n) - 1ul), \
    0xa0000000ul, 0x90e40000ul

static const DWORD d9_sm3_temps_ps[] = {
    0xffff0300ul,
    0x0200001ful, 0x80000005ul, 0x900f0000ul,
    0x05000051ul, 0xa00f0000ul,
        0x3f000000ul, 0x3d800000ul, 0x3f000000ul, 0x00000000ul,
    0x02000001ul, 0x800f000bul, 0x90e40000ul,
    D9_SM3_TEMP_MAD(12ul), D9_SM3_TEMP_MAD(13ul), D9_SM3_TEMP_MAD(14ul),
    D9_SM3_TEMP_MAD(15ul), D9_SM3_TEMP_MAD(16ul), D9_SM3_TEMP_MAD(17ul),
    D9_SM3_TEMP_MAD(18ul), D9_SM3_TEMP_MAD(19ul), D9_SM3_TEMP_MAD(20ul),
    D9_SM3_TEMP_MAD(21ul), D9_SM3_TEMP_MAD(22ul), D9_SM3_TEMP_MAD(23ul),
    D9_SM3_TEMP_MAD(24ul), D9_SM3_TEMP_MAD(25ul), D9_SM3_TEMP_MAD(26ul),
    D9_SM3_TEMP_MAD(27ul), D9_SM3_TEMP_MAD(28ul), D9_SM3_TEMP_MAD(29ul),
    D9_SM3_TEMP_MAD(30ul), D9_SM3_TEMP_MAD(31ul),
    0x03000002ul, 0x8003001ful, 0x80e4001ful, 0x801b000cul,
    0x04000004ul, 0x800f0000ul, 0x80e4001ful, 0xa0550000ul, 0xa0aa0000ul,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/*
 * Sm3Long's 512-slot program (the 512-slot storage before the PS 3.0
 * claim), ps_3_0's least maximum and what the claim's caps say:
 *
 *   dcl_texcoord0 v0
 *   def c0, 0.0625, 0.5, 0, 0
 *   mov r0, v0 ... mov r11, v0                       12 slots
 *   mad r(n mod 12), r(n + 1 mod 12).yzwx, c_k, v0  499 slots, n 0-498,
 *                                                   k = 1 + 37 n mod 223
 *   mad oC0, r0, c0.x, c0.y                           1 slot
 *
 * c1-c223 are the application's; the row works the colour out on the CPU
 * the same way (d9_sm3_long512_want). Into out, D9_SM3_LONG512_DWORDS;
 * returns the count.
 */
#define D9_SM3_LONG512_MADS   499ul
#define D9_SM3_LONG512_DWORDS (1ul + 3ul + 6ul + 12ul * 3ul + \
                               D9_SM3_LONG512_MADS * 5ul + 5ul + 1ul)

static DWORD d9_sm3_long512_k(DWORD n)
{
    return 1ul + (37ul * n) % 223ul;
}

static DWORD d9_sm3_long512(DWORD *out)
{
    DWORD at = 0ul;
    DWORD n;

    out[at++] = 0xffff0300ul;
    out[at++] = 0x0200001ful;
    out[at++] = 0x80000005ul;
    out[at++] = 0x900f0000ul;
    out[at++] = 0x05000051ul;
    out[at++] = 0xa00f0000ul;
    out[at++] = 0x3d800000ul;           /* 0.0625 */
    out[at++] = 0x3f000000ul;           /* 0.5 */
    out[at++] = 0ul;
    out[at++] = 0ul;
    for (n = 0ul; n < 12ul; ++n) {
        out[at++] = 0x02000001ul;
        out[at++] = 0x800f0000ul | n;
        out[at++] = 0x90e40000ul;
    }
    for (n = 0ul; n < D9_SM3_LONG512_MADS; ++n) {
        out[at++] = 0x04000004ul;
        out[at++] = 0x800f0000ul | (n % 12ul);
        out[at++] = 0x80390000ul | ((n + 1ul) % 12ul);
        out[at++] = 0xa0e40000ul | d9_sm3_long512_k(n);
        out[at++] = 0x90e40000ul;
    }
    out[at++] = 0x04000004ul;
    out[at++] = 0x800f0800ul;
    out[at++] = 0x80e40000ul;
    out[at++] = 0xa0000000ul;
    out[at++] = 0xa0550000ul;
    out[at++] = 0x0000fffful;
    return at;
}

/* The application's c_k for it, k 1-223: small, so the chain stays
 * bounded and the colour on [0, 1]. */
static void d9_sm3_long512_constant(DWORD k, float c[4])
{
    c[0] = (float)(k % 5ul) * 0.05f;
    c[1] = (float)(k % 7ul) * 0.03f;
    c[2] = -(float)(k % 3ul) * 0.04f;
    c[3] = 0.1f;
}

/* Its oC0 for TEXCOORD0 t, worked out as the program does it. */
static void d9_sm3_long512_want(const float t[4], float want[4])
{
    float r[12][4];
    float c[4];
    float next[4];
    DWORD n;
    DWORD i;

    for (n = 0ul; n < 12ul; ++n) {
        for (i = 0ul; i < 4ul; ++i) {
            r[n][i] = t[i];
        }
    }
    for (n = 0ul; n < D9_SM3_LONG512_MADS; ++n) {
        d9_sm3_long512_constant(d9_sm3_long512_k(n), c);
        for (i = 0ul; i < 4ul; ++i) {
            next[i] = r[(n + 1ul) % 12ul][(i + 1ul) & 3ul] * c[i] + t[i];
        }
        for (i = 0ul; i < 4ul; ++i) {
            r[n % 12ul][i] = next[i];
        }
    }
    for (i = 0ul; i < 4ul; ++i) {
        want[i] = r[0][i] * 0.0625f + 0.5f;
    }
}

/*
 * Sm3LodDeriv's probes (2026-12-11): the row's red says only that one of
 * its five derivative checks failed. These write the derivatives out,
 * each scaled into [0, 1], so the pixel says which, and where in the
 * subspan.
 *
 * d9_sm3_deriv_vpos_ps, wants (0.75, 0.75, 0.5):
 *
 *   def c1, 0.25, 0.5, 0, 1
 *   dcl vPos.xy
 *   dsx r0.x, vPos.x        1
 *   dsy r0.y, vPos.y        1
 *   dsx r0.z, vPos.y        0
 *   mov r0.w, c1.w
 *   mad oC0, r0, c1.x, c1.y
 *
 * d9_sm3_deriv_input_ps, with Sm3LodDeriv's vertex shader (TEXCOORD4 the
 * position, 2 / 64 a pixel, down for y), wants (0.75, 0.25, 0.5):
 *
 *   def c1, 8, 0.5, 0, 1
 *   dcl_texcoord4 v4.xy
 *   dsx r0.x, v4.x          1 / 32
 *   dsy r0.y, v4.y          -1 / 32
 *   dsy r0.z, v4.x          0
 *   mov r0.w, c1.w
 *   mad oC0, r0, c1.x, c1.y
 */
#define D9_SM3_DERIV_TAIL \
    0x02000001ul, 0x80080000ul, 0xa0ff0001ul, \
    0x04000004ul, 0x800f0800ul, 0x80e40000ul, 0xa0000001ul, 0xa0550001ul, \
    0x0000fffful

static const DWORD d9_sm3_deriv_vpos_ps[] = {
    0xffff0300ul,
    0x05000051ul, 0xa00f0001ul,
        0x3e800000ul, 0x3f000000ul, 0x00000000ul, 0x3f800000ul,
    0x0200001ful, 0x80000000ul, 0x90031000ul,
    0x0200005bul, 0x80010000ul, 0x90001000ul,
    0x0200005cul, 0x80020000ul, 0x90551000ul,
    0x0200005bul, 0x80040000ul, 0x90551000ul,
    D9_SM3_DERIV_TAIL
};

static const DWORD d9_sm3_deriv_input_ps[] = {
    0xffff0300ul,
    0x05000051ul, 0xa00f0001ul,
        0x41000000ul, 0x3f000000ul, 0x00000000ul, 0x3f800000ul,
    0x0200001ful, 0x80040005ul, 0x90030004ul,
    0x0200005bul, 0x80010000ul, 0x90000004ul,
    0x0200005cul, 0x80020000ul, 0x90550004ul,
    0x0200005cul, 0x80040000ul, 0x90000004ul,
    D9_SM3_DERIV_TAIL
};

/* Sm3Constants' smallest case: ps_3_0, mov oC0, c40 (a high constant
 * alone, which the application sets green). */
static const DWORD d9_sm3_c40_ps[] = {
    0xffff0300ul,
    0x02000001ul, 0x800f0800ul, 0xa0e40028ul,
    0x0000fffful
};

/*
 * Sm3Limits (after the PS 3.0 claim): the claimed flow-control depths
 * held to. Both draw green when right.
 *
 * d9_sm3_nest24_ps: 24 nested if_gt r1.x, c2.y (1 > 0), the
 * PS20DynamicFlowControlDepth claimed, green written only inside the
 * innermost, over red.
 *
 *   def c0, 0, 1, 0, 1     green
 *   def c1, 1, 0, 0, 1     red
 *   def c2, 1, 0, 0, 0
 *   mov r0, c1
 *   mov r1, c2
 *   if_gt r1.x, c2.y  (x24)
 *     mov r0, c0
 *   endif             (x24)
 *   mov oC0, r0
 *
 * d9_sm3_nest24_false_ps: the same over green, its 24th if_lt (1 < 0)
 * false, red written inside it: green unless the false branch runs.
 */
#define D9_SM3_IF_GT_R1X_C2Y 0x02010029ul, 0x80000001ul, 0xa0550002ul
#define D9_SM3_IF_LT_R1X_C2Y 0x02040029ul, 0x80000001ul, 0xa0550002ul
#define D9_SM3_ENDIF         0x0000002bul
#define D9_SM3_IF_GT_X4 \
    D9_SM3_IF_GT_R1X_C2Y, D9_SM3_IF_GT_R1X_C2Y, \
    D9_SM3_IF_GT_R1X_C2Y, D9_SM3_IF_GT_R1X_C2Y
#define D9_SM3_ENDIF_X4 D9_SM3_ENDIF, D9_SM3_ENDIF, D9_SM3_ENDIF, D9_SM3_ENDIF
#define D9_SM3_NEST_HEAD \
    0xffff0300ul, \
    0x05000051ul, 0xa00f0000ul, \
        0x00000000ul, 0x3f800000ul, 0x00000000ul, 0x3f800000ul, \
    0x05000051ul, 0xa00f0001ul, \
        0x3f800000ul, 0x00000000ul, 0x00000000ul, 0x3f800000ul, \
    0x05000051ul, 0xa00f0002ul, \
        0x3f800000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul

static const DWORD d9_sm3_nest24_ps[] = {
    D9_SM3_NEST_HEAD,
    0x02000001ul, 0x800f0000ul, 0xa0e40001ul,
    0x02000001ul, 0x800f0001ul, 0xa0e40002ul,
    D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4,
    D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4,
    0x02000001ul, 0x800f0000ul, 0xa0e40000ul,
    D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4,
    D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

static const DWORD d9_sm3_nest24_false_ps[] = {
    D9_SM3_NEST_HEAD,
    0x02000001ul, 0x800f0000ul, 0xa0e40000ul,
    0x02000001ul, 0x800f0001ul, 0xa0e40002ul,
    D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4,
    D9_SM3_IF_GT_X4, D9_SM3_IF_GT_X4,
    D9_SM3_IF_GT_R1X_C2Y, D9_SM3_IF_GT_R1X_C2Y, D9_SM3_IF_GT_R1X_C2Y,
    D9_SM3_IF_LT_R1X_C2Y,
    0x02000001ul, 0x800f0000ul, 0xa0e40001ul,
    D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4,
    D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4, D9_SM3_ENDIF_X4,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/*
 * d9_sm3_loop4_ps: four loops nested, the PS20StaticFlowControlDepth
 * claimed, each 13 times (defi i0, 13, 0, 1), counting the innermost
 * body: 13^4 = 28561 adds and as many endloops, under the 65535
 * instructions executed claimed. Green if the count is exact, else red.
 *
 *   def c0, 0, 1, 0, 1
 *   def c1, 1, 0, 0, 1
 *   def c3, 1, 28561, 0, 0
 *   defi i0, 13, 0, 1, 0
 *   mov r0, c1
 *   mov r2, c3.z
 *   loop aL, i0  (x4)
 *     add r2.x, r2.x, c3.x
 *   endloop      (x4)
 *   if_eq r2.x, c3.y
 *     mov r0, c0
 *   endif
 *   mov oC0, r0
 */
#define D9_SM3_LOOP_I0  0x0200001bul, 0xf0e40800ul, 0xf0e40000ul
#define D9_SM3_ENDLOOP  0x0000001dul
#define D9_SM3_LOOP4_COUNT 28561ul

static const DWORD d9_sm3_loop4_ps[] = {
    0xffff0300ul,
    0x05000051ul, 0xa00f0000ul,
        0x00000000ul, 0x3f800000ul, 0x00000000ul, 0x3f800000ul,
    0x05000051ul, 0xa00f0001ul,
        0x3f800000ul, 0x00000000ul, 0x00000000ul, 0x3f800000ul,
    0x05000051ul, 0xa00f0003ul,
        0x3f800000ul, 0x46df2200ul, 0x00000000ul, 0x00000000ul,
    0x05000030ul, 0xf00f0000ul, 13ul, 0ul, 1ul, 0ul,
    0x02000001ul, 0x800f0000ul, 0xa0e40001ul,
    0x02000001ul, 0x800f0002ul, 0xa0aa0003ul,
    D9_SM3_LOOP_I0, D9_SM3_LOOP_I0, D9_SM3_LOOP_I0, D9_SM3_LOOP_I0,
    0x03000002ul, 0x80010002ul, 0x80000002ul, 0xa0000003ul,
    D9_SM3_ENDLOOP, D9_SM3_ENDLOOP, D9_SM3_ENDLOOP, D9_SM3_ENDLOOP,
    0x02020029ul, 0x80000002ul, 0xa0550003ul,
    0x02000001ul, 0x800f0000ul, 0xa0e40000ul,
    D9_SM3_ENDIF,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

#endif
