/*
 * DirectX 8 and 9 vertex shaders, 1.1 and 2.0, for TeraScale (Radeon HD
 * 5000 to HD 7000, not GCN): docs\plans\ati-terascale-vertex.md. A program
 * read by v9x_sm_parse, a 2.0's flow control unrolled (v9x_sm_vs_flatten),
 * becomes a list as a pixel shader does (ts_ps11.h), held to the reference
 * (v9x_sm_run_vs) in the host model. In ts_ps20.c, whose arithmetic it is.
 *
 * What the program expects: register 0's x the vertex's number; vertex
 * buffer s the stream s, and buffer CONST_BUFFER the constants, sixteen
 * bytes apart, starting V9X_TS_VS_A0_BYTES before c0, which a0 is kept 256
 * above so that a negative one is still a place; constant buffer 0 the table
 * below. It exports its position in clip space and the wide vertex's eleven
 * parameters, V9X_TS_PS20_PARAM_* in order.
 */
#ifndef VELOCITY9X_TS_VS_H
#define VELOCITY9X_TS_VS_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/ts_ps11.h"
#include "velocity9x/ts_ps20.h"
#include "velocity9x/types.h"

#define V9X_TS_VS_INPUTS       16u
#define V9X_TS_VS_TYPES        17u      /* D3DDECLTYPE less UNUSED */
#define V9X_TS_VS_CONST_BUFFER 16u
#define V9X_TS_VS_A0_BYTES     4096u
/* The registers a vertex shader may have: SQ_GPR_RESOURCE_MGMT_1's share
 * (eg_3d.c, EG_SQ_GPR_1_VALUE). */
#define V9X_TS_VS_GPRS_MAX     46u

/* The table: c0 to c255, then a point's figures, 1 / the viewport's width
 * and height and the least and the most size, then the size of a point
 * whose shader gives none and table fog's a and b. In lines of 16. */
#define V9X_TS_VS_CONSTS       256u
#define V9X_TS_VS_POINT        256u
#define V9X_TS_VS_SIZE         257u
#define V9X_TS_VS_CONSTANTS    272u
#define V9X_TS_VS_TABLE_DWORDS (V9X_TS_VS_CONSTANTS * 4u)

/* The outputs: the parameters, then the position and oPts. */
#define V9X_TS_VS_OUT_COLOR    V9X_TS_PS20_PARAM_COLOR
#define V9X_TS_VS_OUT_TEXTURE  V9X_TS_PS20_PARAM_TEXTURE
#define V9X_TS_VS_OUT_FOG      V9X_TS_PS20_PARAM_FOG
#define V9X_TS_VS_OUT_POS      11u
#define V9X_TS_VS_OUT_SIZE     12u
#define V9X_TS_VS_OUTPUTS      13u

struct v9x_ts_vs_desc {
    /* Input v_n's stream, bytes into its vertex and D3DDECLTYPE. */
    v9x_u32 stream[V9X_TS_VS_INPUTS];
    v9x_u32 offset[V9X_TS_VS_INPUTS];
    v9x_u32 type[V9X_TS_VS_INPUTS];
    v9x_u32 defaulted;      /* bit n: v_n has none, and is (0, 0, 0, 1) */
    /* Points: the number is vertex * 8 + corner (vi_vs.h's point mode). */
    v9x_u32 points;
    /* Table fog, replacing oFog: with d z / w, or w, and t = a + b d,
     * t, 2^t or 2^(-t t), held to 0 to 1. */
    v9x_u32 fog;
};

#define V9X_TS_VS_POINTS     1u
#define V9X_TS_VS_SPRITE     2u
#define V9X_TS_VS_FOG_LINEAR 1u
#define V9X_TS_VS_FOG_EXP    2u
#define V9X_TS_VS_FOG_EXP2   3u
#define V9X_TS_VS_FOG_MODE   3u
#define V9X_TS_VS_FOG_W      4u

struct v9x_ts_vs_info {
    v9x_u32 inputs;         /* bit n: v_n is read */
    v9x_u32 streams;        /* bit s: stream s is */
    v9x_u32 relative;       /* nonzero: CONST_BUFFER is */
    v9x_u32 constants;      /* the table's rows it can read, from c0 */
};

/* V9X_STATUS_UNSUPPORTED for a program this does not translate,
 * V9X_STATUS_INSUFFICIENT_MEMORY if out is too small for it. */
v9x_status v9x_ts_vs_build(const V9X_SM_PROGRAM *program,
                           const struct v9x_ts_vs_desc *desc,
                           struct v9x_ts_vs_info *info,
                           struct v9x_ts_program *out);

/* The table's first rows, 256 at most, from the application's constants as
 * float bits, c_count of them and zero after, the program's def over them. */
void v9x_ts_vs_constants(const V9X_SM_PROGRAM *program,
                         const v9x_u32 (*c)[4], v9x_u32 c_count,
                         v9x_u32 rows, v9x_u32 *table);

#endif
