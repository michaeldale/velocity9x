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
 *   S0-S15     s0-s15 as declared (2D, cube, volume)
 *   C0-C31     c0-c31: v9x_i9xx_ps20_constants' block, the shader's def
 *              values over the application's
 *   R0-R11     r0-r11
 *   R12-R15    this lowering's own: a second constant an instruction
 *              reads (the fragment program reads one), a texture
 *              address with a swizzle or a negate, a masked texture
 *              result, the absolute value rsq and log take
 *
 * It writes oC0 to oC as the shader writes it.
 *
 * Step G2 lowers straight-line ps_2_0: mov, add, sub, mad, mul, rcp, rsq,
 * dp3, dp4, min, max, slt, sge, exp, log, frc, cmp, dp2add and abs;
 * texld, texldp and texldb; texkill. Anything else (the expansions,
 * oDepth, 1.x programs) is refused, V9X_STATUS_UNSUPPORTED, until G3.
 */
#ifndef VELOCITY9X_I9XX_PS20_H
#define VELOCITY9X_I9XX_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_I9XX_PS20_CONSTANTS 32u

struct v9x_i9xx_ps20_desc {
    v9x_u32 reserved;       /* fog and the sampler remap come with G3-G4 */
};

/* The constant block: c0-c31 as float bits, four a register, each the
 * shader's def where it has one, else the application's (app, at least
 * V9X_I9XX_PS20_CONSTANTS registers). */
void v9x_i9xx_ps20_constants(const V9X_SM_PROGRAM *program,
                             const float (*app)[4],
                             v9x_u32 out[V9X_I9XX_PS20_CONSTANTS * 4u]);

/* The program, header included, into out (capacity in dwords); *used its
 * dwords. V9X_STATUS_UNSUPPORTED for a shader this does not lower yet or
 * the fragment program cannot hold (over 64 arithmetic or 32 texture
 * instructions, or 4 phases, once lowered); it is refused, not
 * mistranslated. */
v9x_status v9x_i9xx_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const struct v9x_i9xx_ps20_desc *desc,
                               v9x_u32 *used);

#endif
