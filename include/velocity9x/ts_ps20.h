/*
 * DirectX 9 pixel shaders 2.0 for TeraScale (Radeon HD 5000 to HD 7000, not
 * GCN): step 2 of docs\plans\ati-terascale-dx9.md. A program read by
 * v9x_sm_parse (velocity9x/shader9.h) becomes the list of ALU groups and
 * texture clauses that ts_ps11.h describes, which the generation's encoder
 * writes in its own words (v9x_eg_shader_from_ts, eg_shader.h).
 *
 * This step takes ps_2_0's arithmetic, texld on 2D samplers, c0-c31, t0-t7,
 * v0, v1 and oC0. Refused, not mistranslated: texldp, texldb, cube and
 * volume samplers, texkill, oDepth, oC1-oC3, and every other version.
 *
 * Pure. Each program is run in the host model of the shader core against
 * the reference interpreter (tests\host\test_ts_ps20.c). Nothing here has
 * run on a card yet.
 */
#ifndef VELOCITY9X_TS_PS20_H
#define VELOCITY9X_TS_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/ts_ps11.h"
#include "velocity9x/types.h"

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
 * own.
 */
#define V9X_TS_PS20_CONST          0u
#define V9X_TS_PS20_CONSTS         32u
#define V9X_TS_PS20_FOG            32u
#define V9X_TS_PS20_CONSTANTS      48u
#define V9X_TS_PS20_TABLE_DWORDS   (V9X_TS_PS20_CONSTANTS * 4u)

struct v9x_ts_ps20_desc {
    v9x_u32 unbound;        /* bit N: sampler N has no texture: its       */
                            /* lookups read (0, 0, 0, 1), unsampled       */
    v9x_u32 fog;            /* fog after the shader: oC0 clamped to       */
                            /* [0, 1], then (oC0 - fog) f + fog           */
};

/* The table's c0 to c31 for program over the application's c_count
 * constants at c (fewer read as zero), as float bits; the rest is left as
 * it is. */
void v9x_ts_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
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
