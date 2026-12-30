/*
 * Fixed function as a vertex shader program (step 6 of docs\plans\ati-
 * gcn-hardware-vertex-processing.md): a T&L key (r3d_tnl.h) as a
 * V9X_SM_PROGRAM of vs_1_1 instructions, which the GCN translator
 * (vi_vs.h) runs as it runs an application's vertex shader. Pure, and
 * held to the T&L reference (r3d_tnl_ref.c) in the host tests.
 *
 * The program's constants are the key's constant block as vec4s, c_k the
 * block's vec4 k (V9X_R3D_TNL_VEC4_*), then the program's own defs from
 * c90 (V9X_D3D_FFVS_DEF_FIRST). Its inputs are declared by usage, so a
 * declaration maps them (v9x_vp_vs_inputs): v0 POSITION, v1 NORMAL, v2
 * COLOR0, v3 COLOR1, v4 TEXCOORD0, v5 TEXCOORD1, each only when the key
 * reads it; a wide key (V9X_R3D_TNL_WIDE) has v6 and v7 for sets 2 and 3
 * too, and one with sized points v8 PSIZE. Its outputs are oPos, oD0, oD1
 * (each colour clamped to 0..1), oT0-oT1 or oT0-oT3, a set passed or
 * generated from the eye position, normal or reflection, oFog (1 when the
 * key has no fog) and oPts, not held to its bounds, which the engine does.
 * The key's texture_divide is applied only where sets asks: elsewhere the
 * pixel shader divides.
 *
 * Lighting is Direct3D's (MODEL_D3D7): point, spot and directional lights,
 * material sources, specular, a local or infinite viewer, normalisation.
 * OpenGL's model and two-sided lighting are refused (the D3D front end
 * makes neither). The spot falloff and the specular power go through
 * lit, which holds its power to +-127.9961 where the reference does not.
 */
#ifndef VELOCITY9X_D3D_FFVS_H
#define VELOCITY9X_D3D_FFVS_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/shader9.h"
#include "velocity9x/r3d_tnl.h"

#define V9X_D3D_FFVS_DEF_FIRST V9X_R3D_TNL_VEC4S
/* Instructions the longest key takes, with room. */
#define V9X_D3D_FFVS_INSTS     384u

/* Where each unit's set comes from when it is not generated: the TEXCOORD
 * usage index, and the components it has, 1 to 4. Short of four it goes
 * through a matrix with a 1 after the last and zeros after that, as
 * Direct3D extends it (d3d_tnl_cpu.c's rule): two components take their
 * offset from the matrix's third row. */
#define V9X_D3D_FFVS_SETS_MOST 4u

typedef struct v9x_d3d_ffvs_sets {
    v9x_u32 set[V9X_D3D_FFVS_SETS_MOST];
    v9x_u32 floats[V9X_D3D_FFVS_SETS_MOST];
    v9x_u32 divide;         /* 1: by the key's texture_divide, a vertex */
} V9X_D3D_FFVS_SETS;

/* The input a unit's set is in, and the point size. */
#define V9X_D3D_FFVS_V_TEXTURE(unit) (4u + (unit))
#define V9X_D3D_FFVS_V_PSIZE         8u

/* key into program (its inst pointing at room for V9X_D3D_FFVS_INSTS), its
 * coordinates from sets; null is unit n from set n, four components.
 * V9X_STATUS_OK, or V9X_STATUS_UNSUPPORTED for a key this does not build
 * (OpenGL's model or two-sided lighting, or one that fails
 * v9x_r3d_tnl_key_check). */
v9x_status v9x_d3d_ffvs_build(const V9X_R3D_TNL_KEY *key,
                              const V9X_D3D_FFVS_SETS *sets,
                              V9X_SM_PROGRAM *program);

#endif
