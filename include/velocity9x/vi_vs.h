/*
 * Vertex shader 1.1 and 2.0 as a GCN 3 vertex shader (step 4 of
 * docs\plans\ati-gcn-hardware-vertex-processing.md), held to the
 * reference (v9x_sm_run_vs, shader9.h): same results within the
 * hardware's transcendental error, same defaults for what the program
 * leaves unwritten. A 2.0 program comes with its flow control unrolled
 * (v9x_sm_vs_flatten); one with flow control left is refused.
 *
 * Interface. v0 is the vertex index. User SGPRs s0:s1 hold the address of
 * a table, and s2:s3 the address of the constant block: c0, c1, ... as
 * four floats each, the shader's def already over the application's (the
 * engine's to write; v9x_vi_vs_constants does it), which direct reads
 * load from. The block is apart from the table so a draw can keep the
 * last one while the constants are unchanged; the table changes with
 * every draw's vertices. The table's entries are 16 bytes each:
 *   entry n (0-15)   input v_n's V#, for each v_n the program reads: the
 *                    stream's base, its stride, the records, and
 *                    vi_fetch.h's word 3 for the element's type. The
 *                    element's byte offset in the vertex is desc->offset[n]
 *                    (below 4096), the load's OFFSET.
 *   entry 16         the constants' V#, a buffer without a stride over the
 *                    constant block, NUM_RECORDS its bytes (16 a register):
 *                    read only by relative addressing, c[a0.x + n], whose
 *                    index past the registers reads 0 through the buffer's
 *                    range check (recalled, unmeasured on a card).
 * Exports: POS0, oPos in clip space; PARAM0-10 in the PS 2.0 wide
 * vertex's order (si_shader.h): oD0, oD1, oT0-oT7, then (oFog, 0, 0, 0).
 * oPts is computed and not exported (points are step 9).
 *
 * GCN 3 words, which GFX9 runs as they are; GFX6 through
 * v9x_si_vertex_from_vi (cik_shader.h), with one SGPR past info's.
 */
#ifndef VELOCITY9X_VI_VS_H
#define VELOCITY9X_VI_VS_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/shader9.h"

#define V9X_VI_VS_INPUTS             16u
#define V9X_VI_VS_TABLE_CONST_SHARP  16u
#define V9X_VI_VS_CONSTANTS          256u
#define V9X_VI_VS_USER_SGPRS         4u
/* Words a program can take: a vs_2_0 unrolled to 512 instructions
 * (d3d_core.c's V9X_D3D_VS9_FLAT_INSTS), the macros four rows, each
 * channel a VOP3 or two, relative reads four loads a row. A program past
 * it is refused (V9X_STATUS_INSUFFICIENT_MEMORY), not cut. */
#define V9X_VI_VS_WORDS_MAX          32768u

struct v9x_vi_vs_desc {
    v9x_u32 offset[V9X_VI_VS_INPUTS];
    /* Bit n: v_n has no element in the declaration; it is not fetched
     * and reads (0, 0, 0, 1) (d3d_vp.h's V9X_VP_VS_INPUTS), and is not
     * in info->inputs. */
    v9x_u32 defaulted;
    /* Point mode (V9X_VI_VS_POINTS; d3d_vp.h's v9x_vp_fetch_points_lines):
     * v0 is vertex * 8 + corner; inputs are fetched for the vertex; after
     * the program, the corner moves oPos by half the point's size in
     * pixels each way, in clip space (times its W), and with
     * V9X_VI_VS_SPRITE every oT# exported takes the corner's (u, v):
     * (0, 0) top left to (1, 1) bottom right. The size is oPts where the
     * program writes it, else the table's default, held to its min and
     * max. 0: an ordinary draw. */
    v9x_u32 points;
    /* Table fog (V9X_VI_VS_FOG_*): the fog parameter is worked from the
     * position the program wrote, in place of its oFog, which Direct3D
     * ignores under a fog table. With d the depth (z / W, or W with
     * V9X_VI_VS_FOG_W) and t = a + b d from the table's entry 18: t for
     * LINEAR, 2^t for EXP, 2^(-t t) for EXP2, held to [0, 1]. 0: the
     * program's oFog, or 1. */
    v9x_u32 fog;
};

#define V9X_VI_VS_POINTS 1u
#define V9X_VI_VS_SPRITE 2u
#define V9X_VI_VS_FOG_LINEAR 1u
#define V9X_VI_VS_FOG_EXP    2u
#define V9X_VI_VS_FOG_EXP2   3u
#define V9X_VI_VS_FOG_MODE   3u
#define V9X_VI_VS_FOG_W      4u
/* Point mode's table entries: 17 (1 / viewport width, 1 / viewport
 * height, size min, size max) and 18 (size default, table fog's a and b,
 * 0), floats. */
#define V9X_VI_VS_TABLE_POINT   17u
#define V9X_VI_VS_TABLE_ENTRIES 19u
/* Table fog's a, as a dword of the table; b follows it. */
#define V9X_VI_VS_TABLE_FOG     73u

struct v9x_vi_vs_info {
    v9x_u32 words;
    v9x_u32 vgprs;          /* for RSRC1 */
    v9x_u32 sgprs;
    v9x_u32 inputs;         /* bit n: v_n read, its V# needed */
    v9x_u32 relative;       /* nonzero: the constants' V# needed */
    v9x_u32 constants;      /* rows of the constant block it can read, from
                             * c0: all of them for a relative program */
};

/* program, a vs_1_1, into words (capacity of them); V9X_STATUS_OK, or
 * V9X_STATUS_UNSUPPORTED for a program it does not take, or
 * V9X_STATUS_INSUFFICIENT_MEMORY for one that does not fit. */
v9x_status v9x_vi_vs_build(v9x_u32 *words, v9x_u32 capacity,
                           const V9X_SM_PROGRAM *program,
                           const struct v9x_vi_vs_desc *desc,
                           struct v9x_vi_vs_info *info);

/* The constant block (s2:s3):
 * count registers from c (zeros past c_count), then the program's def
 * over them. */
void v9x_vi_vs_constants(const V9X_SM_PROGRAM *program, const float (*c)[4],
                         v9x_u32 c_count, v9x_u32 *table, v9x_u32 count);

#endif
