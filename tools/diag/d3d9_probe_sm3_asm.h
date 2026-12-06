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

/* Sm3Constants' smallest case: ps_3_0, mov oC0, c40 (a high constant
 * alone, which the application sets green). */
static const DWORD d9_sm3_c40_ps[] = {
    0xffff0300ul,
    0x02000001ul, 0x800f0800ul, 0xa0e40028ul,
    0x0000fffful
};

#endif
