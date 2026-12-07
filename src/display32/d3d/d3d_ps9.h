/*
 * Pixel shaders 2.0 in the Direct3D core: step 4a of
 * docs\plans\directx9c-shader-model-3.md. What a DDI 9 context keeps for
 * them and what a draw under one hands an engine, beside d3d_ps.h's PS
 * 1.1 state, which stays as it is:
 *
 *   - the shader table: CREATEPIXELSHADER's ps_2_0 programs, parsed by
 *     v9x_sm_parse (velocity9x/shader9.h), found by owner and handle,
 *     each with a serial that names its kernel to an engine's cache;
 *   - the constants c0-c223 (3.0's; 2.0 reads c0-c31) as
 *     SETPIXELSHADERCONST wrote them;
 *   - the wide vertex an engine draws: sx sy sz rhw, v0 (diffuse) and v1
 *     (specular) as four floats each, t0-t7 four floats each, then the
 *     fog factor.
 *
 * The 16 samplers' state is d3d_ps.h's V9X_D3D_PS_STAGE, one per sampler;
 * which coordinate set each t register reads is a separate array, so the
 * samplers and the coordinate sets do not limit each other.
 *
 * Pure, host-tested in tests\host\test_d3d_ps9.c.
 */
#ifndef VELOCITY9X_D3D_PS9_H
#define VELOCITY9X_D3D_PS9_H

#include "velocity9x/shader9.h"
#include "velocity9x/types.h"
#include "d3d_dp2.h"

/* The register files (um\d3dhal.h 2424-2494): ps_3_0's 224 float
 * constants (slice 5e), which hold ps_2_0's 32. */
#define V9X_D3D_PS9_CONSTANTS   224u
#define V9X_D3D_PS9_SAMPLERS    16u
#define V9X_D3D_PS9_TEXCOORDS   8u

/* The wide vertex, in floats. */
#define V9X_D3D_PS9_WIDE_V0     4u
#define V9X_D3D_PS9_WIDE_V1     8u
#define V9X_D3D_PS9_WIDE_T      12u
#define V9X_D3D_PS9_WIDE_FOG    44u
/* Three floats of padding (0) after the fog factor, so a vertex is
 * twelve whole 16-byte loads (si_shader.h's wide9 VS). */
#define V9X_D3D_PS9_WIDE_FLOATS 48u

/*
 * One XYZRHW vertex of layout as the wide vertex. Diffuse absent is
 * opaque white and specular absent black with alpha 1, as d3d_ps.h's PS
 * 1.1 vertex; the fog factor is the specular alpha, 1 (no fog) without
 * one. t N reads coordinate set set[N] (its stage's TEXCOORDINDEX, as the
 * PS 1.1 vertex has it); a set the vertex lacks, or a missing component,
 * is 0 with w 1.
 */
void v9x_d3d_ps9_wide_vertex(const V9X_DP2_FVF *layout,
                             const v9x_u32 set[V9X_D3D_PS9_TEXCOORDS],
                             const v9x_u8 *source,
                             float out[V9X_D3D_PS9_WIDE_FLOATS]);

/* SETPIXELSHADERCONST: count four-float registers from first, values as
 * float bits read four a register. Registers past c31 are not written.
 * Returns how many were. */
v9x_u32 v9x_d3d_ps9_set_constants(float c[V9X_D3D_PS9_CONSTANTS][4],
                                  v9x_u32 first, v9x_u32 count,
                                  const v9x_u32 *values);

/*
 * The shader table. owner is the context a shader was created on, so two
 * contexts' handles never meet; serial is unique while the HAL is loaded
 * and never 0. A shader's instructions live in a pool the caller shares
 * between the table's entries: create parses into the largest free run
 * of it and keeps the entries the program took (program.inst, count and
 * room), so a pool sized as 16 of ps_2_0's programs once were holds one
 * ps_3_0 of 512 slots beside many short ones. Entries never move: an
 * engine may hold program.inst while the shader lives. A run is free
 * when no live shader's program covers it.
 *
 * V9X_D3D_PS9_PROGRAM_MAX is what one program may take: ps_3_0's 512
 * instruction slots (MaxPixelShader30InstructionSlots as the PS 3.0 caps
 * claim it; a matrix form is one entry but several slots), with up to 28
 * dcls (v0-v9, vPos, vFace, s0-s15) and 256 defs (c0-c223, i0-i15,
 * b0-b15). A full table or pool, or a program the parser refuses,
 * creates nothing; a live handle created again is replaced, its run
 * freed first.
 */
#define V9X_D3D_PS9_PROGRAM_MAX 800u

typedef struct v9x_d3d_ps9_shader {
    const void *owner;
    v9x_u32 handle;
    v9x_u32 serial;
    V9X_SM_PROGRAM program;
} V9X_D3D_PS9_SHADER;

#define V9X_D3D_PS9_FULL 16u    /* beside the V9X_SM_* statuses */

/* The lowest version token the table takes: ps_2_0; and ps_1_2 to 1_4,
 * which it takes too (step 4e: an engine's 2.0 lowering runs them by
 * the 1.x rules). 1.0 and 1.1 keep d3d_ps.h's table. */
#define V9X_D3D_PS9_VERSION_MIN 0xffff0200ul
#define V9X_D3D_PS9_VERSION_12  0xffff0102ul
#define V9X_D3D_PS9_VERSION_14  0xffff0104ul

v9x_u32 v9x_d3d_ps9_create(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                           V9X_SM_INST *pool, v9x_u32 pool_size,
                           v9x_u32 *serial, const void *owner,
                           v9x_u32 handle, const v9x_u32 *tokens,
                           v9x_u32 dwords);

const V9X_D3D_PS9_SHADER *v9x_d3d_ps9_find(const V9X_D3D_PS9_SHADER *table,
                                           v9x_u32 slots, const void *owner,
                                           v9x_u32 handle);

void v9x_d3d_ps9_delete(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                        const void *owner, v9x_u32 handle);

/* Every shader of a context that is going away. */
void v9x_d3d_ps9_forget(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                        const void *owner);

#endif
