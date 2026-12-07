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
 * texld, texldp, texldb, texkill; oDepth. ps_1_2-1_4 are refused,
 * V9X_STATUS_UNSUPPORTED, until G3b.
 */
#ifndef VELOCITY9X_I9XX_PS20_H
#define VELOCITY9X_I9XX_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_I9XX_PS20_CONSTANTS 32u

struct v9x_i9xx_ps20_desc {
    v9x_u32 reserved;       /* fog comes with G4 */
};

/* Gen3 has eight texture units (i9xx_texture.c); ps_2_0 names sixteen
 * samplers. The program's samplers take units 0 up in the order they are
 * declared: unit_sampler[u] is the D3D sampler unit u reads, for the
 * first `units` units. More than eight declared is refused. */
#define V9X_I9XX_PS20_UNITS 8u

struct v9x_i9xx_ps20_info {
    v9x_u32 units;
    v9x_u32 unit_sampler[V9X_I9XX_PS20_UNITS];
};

/* The constant block: c0-c31 as float bits, four a register, each the
 * shader's def where it has one, else the application's (app, at least
 * V9X_I9XX_PS20_CONSTANTS registers). */
void v9x_i9xx_ps20_constants(const V9X_SM_PROGRAM *program,
                             const float (*app)[4],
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
