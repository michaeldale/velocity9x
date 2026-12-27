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
 *                         v0, v1, t0-t7, then the fog factor (x), each
 *                         four components (the SBE's order)
 *   binding table         entry 0 the render target, 1 + s sampler s's
 *                         texture; sampler state s for sampler s
 *
 * It writes oC0 to the render target (SIMD8 single source) and ends. A
 * shader with texkill writes only the pixels it keeps, by predicate, as
 * Haswell's PS 1.1 kernels do (2026-10-30-haswell-ps11-step5a-probe.md).
 * With fog, oC0 is saturated and blended towards the fog colour by the
 * fog factor, attribute 10 (V9X_HSW_PS20_ATTR_FOG): the DirectX 9 wide
 * vertex keeps it apart, where the PS 1.1 one has it in specular alpha.
 *
 * All of ps_2_0 (steps H2 and H3a): mov, add, sub, mad, mul, rcp, rsq,
 * dp3, dp4, dp2add, min, max, slt, sge, exp, log, frc, cmp, abs; lrp,
 * pow, nrm, crs, sincos (the EU's sine and cosine) and the m#x# macros;
 * texld, texldp and texldb on 2D, cube and volume samplers; texkill;
 * oDepth (a fifth register in the write, info.depth set); the NEG and
 * ABS source modifiers; _sat.
 *
 * And ps_1_2-1_4 (H3b), which DDI 9 sends to the 2.0 path; 1.0 and 1.1
 * stay on hsw_ps11.c. For those: r0-r5 as above; at 1.2 and 1.3 the
 * texture registers t0-t3 in r6-r9's registers, coordinate set N for
 * stage N; at 1.4 t0-t5 the sets; stage N on sampler N; every arithmetic
 * result shifted, then saturated or held to [-max1x, max1x]; the result
 * is r0. texm3x2depth and texdepth write the depth as oDepth does.
 *
 * oC1-oC3, ps_1_0 and ps_1_1 are refused with
 * V9X_STATUS_UNSUPPORTED, never mistranslated.
 */
#ifndef VELOCITY9X_INTEL_HSW_PS20_H
#define VELOCITY9X_INTEL_HSW_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_HSW_PS20_CONSTANTS   32u
#define V9X_HSW_PS20_CONST_GRFS  ((v9x_u8)16u)
#define V9X_HSW_PS20_CONST_DWORDS (8u * 16u)
#define V9X_HSW_PS20_ATTRIBUTES  ((v9x_u8)11u)
#define V9X_HSW_PS20_ATTR_TEXCOORD ((v9x_u8)2u)
#define V9X_HSW_PS20_ATTR_FOG    ((v9x_u8)10u)
#define V9X_HSW_PS20_SAMPLERS    16u

/*
 * ps_3_0 constants past the push block's 32 slots (H5e2) are pulled: the
 * kernel reads c_k with an ld (SIMD8, u k, lod 0, v 0) from binding
 * table entry V9X_HSW_PS20_PULL_ENTRY, which the draw binds to a
 * V9X_HSW_PS20_PULL_WIDTH x 1 R32G32B32A32_FLOAT 2D surface holding
 * v9x_intel_hsw_ps20_pulled's block: c_k at texel k.
 */
#define V9X_HSW_PS20_PULL_ENTRY  17u
#define V9X_HSW_PS20_PULL_WIDTH  256u
#define V9X_HSW_PS20_PULL_DWORDS (4u * 224u)

struct v9x_hsw_ps20_desc {
    v9x_u8 const_grf;       /* first push constant register         */
    v9x_u8 setup_grf;       /* first setup register                 */
    v9x_u32 unbound;        /* bit s: sampler s has no texture: its */
                            /* lookups read (0, 0, 0, 1), unsent    */
    v9x_u8 fog;             /* fog after the shader                 */
    v9x_u32 fog_rgb[3];     /* its colour, float bits; read with fog */
    /* What a ps_1_2-1_4 program takes from the texture stages (H3b);
     * 2.0 programs read none of it. Bit N of cube: stage N holds a cube
     * map; of projected: its tex and texbem divide u and v by w. max1x
     * is PixelShader1xMaxValue, the range 1.x results are held to. */
    v9x_u32 cube;
    v9x_u32 projected;
    float max1x;
    /* ps_3_0's i0-i15 and b0-b15 as the application set them (bit n of
     * bools for b n), before the shader's defi and defb (H5b). The
     * kernel takes them as built: if b#, callnz b# and a rep or loop's
     * count are decided when it is built, so the kernel is described by
     * their values, and a change needs another kernel. */
    v9x_s32 ints[16][4];
    v9x_u32 bools;
};

/* The 1.x push block's own registers (H3b): stage N's bump matrix m00
 * m01 m10 m11 at C8 + N, its luminance scale and offset at C16 + N. */
#define V9X_HSW_PS20_C1X_BUMP      8u
#define V9X_HSW_PS20_C1X_LUMINANCE 16u

/* What the kernel reads, for whoever binds it: bit s of samplers for
 * sampler s, bit a of attributes for setup attribute a (v0 0, v1 1, t_k
 * 2 + k). */
struct v9x_hsw_ps20_info {
    v9x_u32 samplers;
    v9x_u32 attributes;
    v9x_u32 depth;          /* 1: the write carries oDepth, and the     */
                            /* pixel shader state must say it computes  */
                            /* depth                                    */
    v9x_u32 kill;           /* 1: a texkill: the write is predicated,   */
                            /* and the WM must know the kernel discards */
    v9x_u32 pulled;         /* 1: an ld from the pull entry: the draw   */
                            /* binds v9x_intel_hsw_ps20_pulled's block  */
};

/* The push block as float bits, c_k at dwords 4k to 4k + 3: the shader's
 * def where it has one, else the application's (app, at least
 * V9X_HSW_PS20_CONSTANTS registers, 224 for a ps_3_0 program). At 3.0 the
 * constants the program reads are packed into the 32 slots in ascending
 * order (H5e), so k is the slot, not the register. For a 1.x program
 * c0-c7 are then held to [-1, 1] and C8 on are the stages' terms
 * (above); stages may be null for a 2.0 or 3.0 program. */
void v9x_intel_hsw_ps20_constants(const V9X_SM_PROGRAM *program,
                                  const float (*app)[4],
                                  const V9X_SM_STAGES *stages,
                                  v9x_u32 out[V9X_HSW_PS20_CONST_DWORDS]);

/* The samplers program's kernel sends to (bit s), as its info.samplers
 * will say, before it is built: the draw needs them to know which have
 * no texture, which is part of the kernel's description (unbound). 2.0:
 * each texld's sampler; 1.2-1.3: each sampling texture instruction's
 * stage; 1.4: each texld's stage. */
v9x_u32 v9x_intel_hsw_ps20_samplers(const V9X_SM_PROGRAM *program);

/* The pulled constants' block (H5e2) as float bits, c_k at dwords 4k to
 * 4k + 3 for k 0-223: the shader's def where it has one, else the
 * application's (app, 224 registers). A ps_3_0 kernel whose info says
 * pulled reads it at V9X_HSW_PS20_PULL_ENTRY. */
void v9x_intel_hsw_ps20_pulled(const V9X_SM_PROGRAM *program,
                               const float (*app)[4],
                               v9x_u32 out[V9X_HSW_PS20_PULL_DWORDS]);

/* Nonzero on Ivy Bridge: a texkill goes through the render target
 * write's header, not a predicated write (hsw_ps20.c). */
void v9x_intel_hsw_ps20_set_ivb(int ivb);

/* The kernel for program into out (capacity in dwords); *used its
 * dwords and info what it reads. V9X_STATUS_UNSUPPORTED (and *used 0)
 * for a shader this does not lower yet. */
v9x_status v9x_intel_hsw_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_SM_PROGRAM *program,
                                    const struct v9x_hsw_ps20_desc *desc,
                                    v9x_u32 *used,
                                    struct v9x_hsw_ps20_info *info);

#endif
