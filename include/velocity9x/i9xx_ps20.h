/*
 * Gen3 (i915) fragment programs for DirectX 9 pixel shaders 2.0, from the
 * shared instruction list (velocity9x/shader9.h): steps G2 and G3 of
 * docs\plans\gen3-ps20-pixel-shaders.md, built with the encoder in
 * i9xx_fs.c.
 *
 * Pure. Each program is run in the host model of the fragment program
 * (tests\host\i9xx_fs_sim.c) against the shared reference interpreter
 * (tests\host\test_i9xx_ps20.c). Nothing has run on the hardware.
 *
 * What the program expects:
 *
 *   T0-T7      t0-t7, the coordinate sets the shader declares
 *   T8, T9     v0 and v1, the colours
 *   S0-S7      the samplers the shader declares, in declaration order
 *              (v9x_i9xx_ps20_info says which is which): Gen3 has eight
 *              texture units, ps_2_0 sixteen sampler numbers
 *   C0-C31     c0-c31: v9x_i9xx_ps20_constants' block, the shader's def
 *              values over the application's
 *   R0-R11     r0-r11
 *   R12-R15    this lowering's own: a second constant an instruction
 *              reads (the fragment program reads one), a texture
 *              address with a swizzle or a negate, a masked texture
 *              result, the absolute value rsq and log take
 *   U0-U3      the expansions' working values, and an oDepth result
 *
 * It writes oC0 to oC as the shader writes it, and oDepth's x to every
 * channel of OD.
 *
 * All of ps_2_0 (steps G2 and G3a): mov, add, sub, mad, mul, rcp, rsq,
 * dp3, dp4, min, max, slt, sge, exp, log, frc, cmp, dp2add, abs; lrp,
 * pow, nrm, crs, sincos (a series, about 1e-3) and the m#x# macros;
 * texld, texldp, texldb, texkill; oDepth.
 *
 * And ps_1_1-1_4 (G3b), which DDI 9 sends to this path; 1.0 and DDI 8's 1.1
 * stay on i9xx_ps11.c. For those the map differs: R0-R5 r0-r5; at 1.1,
 * 1.2 and 1.3 R6-R9 the texture registers t0-t3 and T N stage N's set; at
 * 1.4 T0-T5 the sets; R10 texm3x2/3x3's rows; R11 a co-issued pair's
 * first result; stage N on unit N; C0-C25 the 1.x block (below). The
 * result is r0, into oC.
 */
#ifndef VELOCITY9X_I9XX_PS20_H
#define VELOCITY9X_I9XX_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_I9XX_PS20_CONSTANTS 32u

/* What a ps_1_1-1_4 program takes from the texture stages (G3b): bit N
 * of cube says stage N holds a cube map, of projected that its tex and
 * texbem divide u and v by w; max1x is PixelShader1xMaxValue, the range
 * 1.x results are held to. 2.0 programs read none of it. */
struct v9x_i9xx_ps20_desc {
    v9x_u32 cube;
    v9x_u32 projected;
    float max1x;
    /* Every version's. Bit s of unbound: D3D sampler s (a 1.x program's
     * stage) has no texture, and reads (0, 0, 0, 1) with no unit. fog
     * nonzero: Direct3D's fog after the shader (info's fog_ fields). */
    v9x_u32 unbound;
    v9x_u32 fog;
    /* Bit N: a 1.x program's stage N holds a volume, which tex and
     * texreg2rgb read by three coordinates. */
    v9x_u32 volume;
};

/* Gen3 has eight texture units (i9xx_texture.c); ps_2_0 names sixteen
 * samplers. The program's samplers take units 0 up in the order they are
 * declared: unit_sampler[u] is the D3D sampler unit u reads, for the
 * first `units` units. More than eight declared is refused. */
#define V9X_I9XX_PS20_UNITS 8u

struct v9x_i9xx_ps20_info {
    v9x_u32 units;
    v9x_u32 unit_sampler[V9X_I9XX_PS20_UNITS];
    v9x_u32 samplers;       /* bit s: it reads sampler s, bound or not */
    /*
     * With desc's fog: the result held to [0, 1], then its colour
     * (c - fog) f + fog. f is x of coordinate set fog_set, one the shader
     * does not declare, and fog the x, y and z of constant fog_constant,
     * one it does not read: the caller fills both, w of the constant with
     * anything. A set and not v1's alpha, where the 1.1 programs have it:
     * a declaration may give fog an element of its own and v1 another
     * alpha, and a D3DCOLOR has 8 bits. A 2.0 shader that leaves no set,
     * constant or temporary free is refused.
     */
    v9x_u32 fog_set;
    v9x_u32 fog_constant;
};

/*
 * The constant block as float bits, four a register.
 *
 * 2.0: c0-c31, each the shader's def where it has one, else the
 * application's (app, at least V9X_I9XX_PS20_CONSTANTS registers).
 *
 * 1.1-1.4 (G3b), which read c0-c7 only, so the rest is the lowering's:
 *   C0-C7    c0-c7, def over the application's, held to [-1, 1] (the
 *            1.x registers page)
 *   C8 + N   stage N's bump matrix m00 m01 m10 m11 (texbem, bem)
 *   C16      (0.5, 2, 4, 8): bias, _bx2, _x2 and the result shifts
 *   C17      (0.25, 0.125, max1x, -max1x)
 *   C18 + N  stage N's luminance scale and offset, 0, 0 (texbeml)
 * stages may be null for a 2.0 program.
 */
#define V9X_I9XX_PS20_C1X_BUMP      8u
#define V9X_I9XX_PS20_C1X_FIXED     16u
#define V9X_I9XX_PS20_C1X_FIXED2    17u
#define V9X_I9XX_PS20_C1X_LUMINANCE 18u
#define V9X_I9XX_PS20_C1X_FOG       26u     /* a 1.x program's fog_constant */

void v9x_i9xx_ps20_constants(const V9X_SM_PROGRAM *program,
                             const float (*app)[4],
                             const V9X_SM_STAGES *stages, float max1x,
                             v9x_u32 out[V9X_I9XX_PS20_CONSTANTS * 4u]);

/* The program, header included, into out (capacity in dwords); *used its
 * dwords, and info its sampler units. V9X_STATUS_UNSUPPORTED for a
 * shader this does not lower yet or the fragment program cannot hold
 * (over 64 arithmetic or 32 texture instructions, 4 phases, or 8
 * samplers, once lowered); it is refused, not mistranslated. */
v9x_status v9x_i9xx_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const struct v9x_i9xx_ps20_desc *desc,
                               v9x_u32 *used,
                               struct v9x_i9xx_ps20_info *info);

#endif
