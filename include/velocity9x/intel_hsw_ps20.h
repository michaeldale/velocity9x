/*
 * Haswell (Gen7.5) kernels for DirectX 9 pixel shaders 2.0, from the
 * shared instruction list (velocity9x/shader9.h): step H2 of
 * docs\plans\haswell-ps20-ps30-pixel-shaders.md, built with the encoder
 * in hsw_eu.c the way hsw_ps11.c builds 1.0 and 1.1: SIMD8 Align1, one
 * register a channel, eight pixels.
 *
 * Pure. Each kernel is run in the host EU model (tests\host\
 * hsw_eu_sim.c) against the shared reference interpreter
 * (d3d_shader9_ref.c) by tests\host\test_intel_hsw_ps20.c. Nothing has
 * run on the hardware.
 *
 * What the kernel expects:
 *
 *   g2-g3                 perspective barycentrics (payload)
 *   const_grf + 0 to 15   c0-c31: c_k in register k / 2, dwords 4 (k % 2)
 *                         to + 3 (v9x_intel_hsw_ps20_constants' block,
 *                         the shader's def values over the application's)
 *   setup_grf             the setup data, two registers an attribute:
 *                         v0, v1, then t0-t7, each four components (the
 *                         SBE's order)
 *   binding table         entry 0 the render target, 1 + s sampler s's
 *                         texture; sampler state s for sampler s
 *
 * It writes oC0 to the render target (SIMD8 single source) and ends. A
 * shader with texkill writes only the pixels it keeps, by predicate, as
 * Haswell's PS 1.1 kernels do (2026-10-30-haswell-ps11-step5a-probe.md).
 * With fog, oC0 is saturated and blended towards the fog colour by the
 * specular alpha, as hsw_ps11.c does.
 *
 * All of ps_2_0 (steps H2 and H3a): mov, add, sub, mad, mul, rcp, rsq,
 * dp3, dp4, dp2add, min, max, slt, sge, exp, log, frc, cmp, abs; lrp,
 * pow, nrm, crs, sincos (the EU's sine and cosine) and the m#x# macros;
 * texld, texldp and texldb on 2D, cube and volume samplers; texkill;
 * oDepth (a fifth register in the write, info.depth set); the NEG and
 * ABS source modifiers; _sat. oC1-oC3, ps_1_x and ps_3_0 are refused
 * with V9X_STATUS_UNSUPPORTED until H3b and H5, never mistranslated.
 */
#ifndef VELOCITY9X_INTEL_HSW_PS20_H
#define VELOCITY9X_INTEL_HSW_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_HSW_PS20_CONSTANTS   32u
#define V9X_HSW_PS20_CONST_GRFS  ((v9x_u8)16u)
#define V9X_HSW_PS20_CONST_DWORDS (8u * 16u)
#define V9X_HSW_PS20_ATTRIBUTES  ((v9x_u8)10u)
#define V9X_HSW_PS20_ATTR_TEXCOORD ((v9x_u8)2u)
#define V9X_HSW_PS20_SAMPLERS    16u

struct v9x_hsw_ps20_desc {
    v9x_u8 const_grf;       /* first push constant register         */
    v9x_u8 setup_grf;       /* first setup register                 */
    v9x_u32 unbound;        /* bit s: sampler s has no texture: its */
                            /* lookups read (0, 0, 0, 1), unsent    */
    v9x_u8 fog;             /* fog after the shader                 */
    v9x_u32 fog_rgb[3];     /* its colour, float bits; read with fog */
};

/* What the kernel reads, for whoever binds it: bit s of samplers for
 * sampler s, bit a of attributes for setup attribute a (v0 0, v1 1, t_k
 * 2 + k). */
struct v9x_hsw_ps20_info {
    v9x_u32 samplers;
    v9x_u32 attributes;
    v9x_u32 depth;          /* 1: the write carries oDepth, and the     */
                            /* pixel shader state must say it computes  */
                            /* depth                                    */
};

/* The push block as float bits, c_k at dwords 4k to 4k + 3: the shader's
 * def where it has one, else the application's (app, at least
 * V9X_HSW_PS20_CONSTANTS registers). */
void v9x_intel_hsw_ps20_constants(const V9X_SM_PROGRAM *program,
                                  const float (*app)[4],
                                  v9x_u32 out[V9X_HSW_PS20_CONST_DWORDS]);

/* The kernel for program into out (capacity in dwords); *used its
 * dwords and info what it reads. V9X_STATUS_UNSUPPORTED (and *used 0)
 * for a shader this does not lower yet. */
v9x_status v9x_intel_hsw_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_SM_PROGRAM *program,
                                    const struct v9x_hsw_ps20_desc *desc,
                                    v9x_u32 *used,
                                    struct v9x_hsw_ps20_info *info);

#endif
