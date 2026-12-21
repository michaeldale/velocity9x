/*
 * Vertex shader 1.1 as a GCN 3 vertex shader (step 4 of docs\plans\ati-
 * gcn-hardware-vertex-processing.md), held to the vs_1_1 reference
 * (v9x_sm_run_vs, shader9.h): same results within the hardware's
 * transcendental error, same defaults for what the program leaves
 * unwritten.
 *
 * Interface. v0 is the vertex index. User SGPRs s0:s1 hold the address of
 * a table, each entry 16 bytes:
 *   entry n (0-15)   input v_n's V#, for each v_n the program reads: the
 *                    stream's base, its stride, the records, and
 *                    vi_fetch.h's word 3 for the element's type. The
 *                    element's byte offset in the vertex is desc->offset[n]
 *                    (below 4096), the load's OFFSET.
 *   entry 16         the constants' V#, a buffer without a stride over the
 *                    constants at V9X_VI_VS_TABLE_CONSTANTS, NUM_RECORDS
 *                    the constants' bytes (16 a register): read only by
 *                    relative addressing, c[a0.x + n], whose index past
 *                    the registers reads 0 through the buffer's range check
 *                    (recalled, unmeasured on a card).
 *   from byte 110h   c0, c1, ... as four floats each, the shader's def
 *                    already over the application's (the engine's to
 *                    write; v9x_vi_vs_constants does it).
 * Exports: POS0, oPos in clip space; PARAM0-10 in the PS 2.0 wide
 * vertex's order (si_shader.h): oD0, oD1, oT0-oT7, then (oFog, 0, 0, 0).
 * oPts is computed and not exported (points are step 9).
 *
 * GCN 3 words, which GFX9 runs as they are. GFX6's rewrite is not done.
 */
#ifndef VELOCITY9X_VI_VS_H
#define VELOCITY9X_VI_VS_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/shader9.h"

#define V9X_VI_VS_INPUTS             16u
#define V9X_VI_VS_TABLE_CONST_SHARP  16u
#define V9X_VI_VS_TABLE_CONSTANTS    0x110u
#define V9X_VI_VS_CONSTANTS          256u
#define V9X_VI_VS_USER_SGPRS         2u
/* Words a vs_1_1 can take: 128 instructions, the macros four rows, each
 * channel a VOP3 or two, relative reads four loads a row. */
#define V9X_VI_VS_WORDS_MAX          8192u

struct v9x_vi_vs_desc {
    v9x_u32 offset[V9X_VI_VS_INPUTS];
};

struct v9x_vi_vs_info {
    v9x_u32 words;
    v9x_u32 vgprs;          /* for RSRC1 */
    v9x_u32 sgprs;
    v9x_u32 inputs;         /* bit n: v_n read, its V# needed */
    v9x_u32 relative;       /* nonzero: the constants' V# needed */
};

/* program, a vs_1_1, into words (capacity of them); V9X_STATUS_OK, or
 * V9X_STATUS_UNSUPPORTED for a program it does not take, or
 * V9X_STATUS_INSUFFICIENT_MEMORY for one that does not fit. */
v9x_status v9x_vi_vs_build(v9x_u32 *words, v9x_u32 capacity,
                           const V9X_SM_PROGRAM *program,
                           const struct v9x_vi_vs_desc *desc,
                           struct v9x_vi_vs_info *info);

/* The constant block the table carries from V9X_VI_VS_TABLE_CONSTANTS:
 * count registers from c (zeros past c_count), then the program's def
 * over them. */
void v9x_vi_vs_constants(const V9X_SM_PROGRAM *program, const float (*c)[4],
                         v9x_u32 c_count, v9x_u32 *table, v9x_u32 count);

#endif
