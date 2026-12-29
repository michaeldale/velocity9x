/*
 * DirectX 9 pixel shaders 2.0 for TeraScale (Radeon HD 5000 to HD 7000, not
 * GCN): step 2 of docs\plans\ati-terascale-dx9.md. A program read by
 * v9x_sm_parse (velocity9x/shader9.h) becomes the list of ALU groups and
 * texture clauses that ts_ps11.h describes, which the generation's encoder
 * writes in its own words (v9x_eg_shader_from_ts, eg_shader.h).
 *
 * All of ps_2_0 but oC1-oC3 is taken, and ps_1_1 to ps_1_4, which DirectX 9
 * hands over in the same tokens. The rest is refused, not mistranslated.
 *
 * Pure. Each program is run in the host model of the shader core against
 * the reference interpreter (tests\host\test_ts_ps20.c). The HD 5450
 * draws them (docs\decisions\2026-12-29-terascale-ps20-draws-hd5450.md).
 */
#ifndef VELOCITY9X_TS_PS20_H
#define VELOCITY9X_TS_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/ts_ps11.h"
#include "velocity9x/types.h"

/* A sampler's dcl texture type (shader9.h, V9X_SM_TEXREQ's type). */
#define V9X_TS_PS20_DCL_2D     2u
#define V9X_TS_PS20_DCL_CUBE   3u
#define V9X_TS_PS20_DCL_VOLUME 4u

/* What an input is, vi_ps20.h's numbers: v0 and v1, then t0 to t7, then
 * the fog factor in x. */
#define V9X_TS_PS20_PARAM_COLOR    0u
#define V9X_TS_PS20_PARAM_TEXTURE  2u
#define V9X_TS_PS20_PARAM_FOG      10u
#define V9X_TS_PS20_PARAMS         11u

/*
 * The constant table, four floats a constant, in lines of 16: c0 to c31
 * (the shader's def, else the application's), which one clause locks
 * whole, then the fog colour, which the caller writes, in a line of its
 * own. A 1.x shader has c0 to c7 only, and what it takes from the texture
 * stages goes in the places of the rest: stage N's bump matrix m00 m01 m10
 * m11 at BUMP + N, its luminance scale and offset in x and y of LUMINANCE +
 * N.
 */
#define V9X_TS_PS20_CONST          0u
#define V9X_TS_PS20_CONSTS         32u
#define V9X_TS_PS20_CONSTS1X       8u
#define V9X_TS_PS20_BUMP           8u
#define V9X_TS_PS20_LUMINANCE      16u
#define V9X_TS_PS20_STAGES         8u
#define V9X_TS_PS20_FOG            32u
#define V9X_TS_PS20_CONSTANTS      48u
#define V9X_TS_PS20_TABLE_DWORDS   (V9X_TS_PS20_CONSTANTS * 4u)

struct v9x_ts_ps20_desc {
    v9x_u32 unbound;        /* bit N: sampler N has no texture: its       */
                            /* lookups read (0, 0, 0, 1), unsampled       */
    v9x_u32 fog;            /* fog after the shader: oC0 clamped to       */
                            /* [0, 1], then (oC0 - fog) f + fog           */
    /* 1.x only, vi_ps20.h's: the stages that are cubes (it declares no   */
    /* samplers), those whose tex and texbem divide by w (1.1 to 1.3),    */
    /* and PixelShader1xMaxValue's float bits, 0 for 1.0.                 */
    v9x_u32 cube;
    v9x_u32 projected;
    v9x_u32 max1x;
};

/* Whether a 1.x instruction looks its destination's stage up. */
int v9x_ts_ps20_samples1x(v9x_u32 op);

/* The table's c0 to c31 for program over the application's c_count
 * constants at c (fewer read as zero), as float bits; the rest is left as
 * it is. For a 1.x program the constants held to [-1, 1], as Direct3D has
 * them, and stages' matrices and luminances (zero when null). */
void v9x_ts_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
                           const V9X_SM_STAGES *stages,
                           v9x_u32 table[V9X_TS_PS20_TABLE_DWORDS]);

/*
 * program into out. V9X_STATUS_UNSUPPORTED for a shader this does not
 * translate, V9X_STATUS_INSUFFICIENT_MEMORY if out is too small. Either way
 * out is not to be used.
 */
v9x_status v9x_ts_ps20_build(const V9X_SM_PROGRAM *program,
                             const struct v9x_ts_ps20_desc *desc,
                             struct v9x_ts_program *out);

#endif
