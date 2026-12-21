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
 * reads it. Its outputs are oPos, oD0, oD1 (each colour clamped to 0..1),
 * oT0-oT1 and oFog (1 when the key has no fog).
 *
 * This slice takes keys without lighting; a lit key is refused.
 */
#ifndef VELOCITY9X_D3D_FFVS_H
#define VELOCITY9X_D3D_FFVS_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/shader9.h"
#include "velocity9x/r3d_tnl.h"

#define V9X_D3D_FFVS_DEF_FIRST V9X_R3D_TNL_VEC4S
/* Instructions the longest key takes, with room. */
#define V9X_D3D_FFVS_INSTS     64u

/* key into program (its inst pointing at room for V9X_D3D_FFVS_INSTS).
 * V9X_STATUS_OK, or V9X_STATUS_UNSUPPORTED for a key this does not build
 * (lit, or one that fails v9x_r3d_tnl_key_check). */
v9x_status v9x_d3d_ffvs_build(const V9X_R3D_TNL_KEY *key,
                              V9X_SM_PROGRAM *program);

#endif
