/*
 * DirectX 8 and 9 vertex shaders, 1.1 and 2.0, for the GA102 (GeForce RTX
 * 3080): slice 8 of docs\plans\nvidia-ga102-dx8-dx9.md. A program read by
 * v9x_sm_parse, a 2.0's flow control unrolled (v9x_sm_vs_flatten), becomes a
 * vertex program, header and all. The fixed function comes the same way, as
 * the program d3d_ffvs.c makes of it. In ga102_ps20.c, whose arithmetic it
 * is.
 *
 * Input v_n is generic attribute n, which the chip fetches and converts by
 * itself (v9x_ga102_d3d_attribute). It writes its position in clip space and
 * the eleven varyings a pixel program reads (V9X_GA102_PS20_IN_*).
 *
 * Pure. Each program is run in a host model of the instructions and held to
 * the reference interpreter (tests\host\test_ga102_vs.c).
 */
#ifndef VELOCITY9X_GA102_VS_H
#define VELOCITY9X_GA102_VS_H

#include "velocity9x/ga102_3d.h"
#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_GA102_VS_INPUTS          16ul
#define V9X_GA102_VS_CONSTANTS       256ul

/*
 * Constant buffer 0, rows of four words: the constants up to the last the
 * program can read, then its figures: 1 / the viewport's width and height and
 * the least and the most size of a point; the size of a point whose shader
 * gives none, and table fog's a and b. Then the user clip planes, a row each,
 * which the caller writes (info->planes).
 */
#define V9X_GA102_VS_FIGURES         2ul
#define V9X_GA102_VS_FIGURE_WORDS    7ul
#define V9X_GA102_VS_PLANES          6ul
#define V9X_GA102_VS_TABLE_WORDS \
    ((V9X_GA102_VS_CONSTANTS + V9X_GA102_VS_FIGURES + \
      V9X_GA102_VS_PLANES) * 4ul)
/* Where the chip takes the vertex's distance to plane 0, plane 1's a word on:
 * NVIDIA's system attribute for clip distances (nouveau's nvc0_program.c,
 * TGSI_SEMANTIC_CLIPDIST). */
#define V9X_GA102_VS_ATTR_DISTANCE   0x2c0ul

struct v9x_ga102_vs_desc {
    v9x_u32 defaulted;      /* bit n: v_n has no element: (0, 0, 0, 1) */
    v9x_u32 ones;           /* bit n: v_n's w is 1, whatever is fetched */
    /* A point's four corners, each a vertex: the attribute info->corner has
     * 1 for a right one and 1 for a bottom one. */
    v9x_u32 points;
    /* Table fog, replacing oFog: with d z / w, or w, and t = a + b d, t, 2^t
     * or 2^(-t t), held to 0 to 1. */
    v9x_u32 fog;
    /* Coordinate set s given is the program's oT of bits 4 s up. */
    v9x_u32 from;
    /* V9X_GA102_VS_GIVE_*: 0 for the eleven varyings above. */
    v9x_u32 give;
    /* How many user clip planes, in clip space, V9X_GA102_VS_PLANES at most.
     * A point's are its centre's, so it is kept or cut whole. */
    v9x_u32 planes;
};

#define V9X_GA102_VS_FROM_SAME       0x76543210ul
/* The fog factor as colour 1's alpha: ga102_ps11.h's programs and the
 * combines read it there. */
#define V9X_GA102_VS_GIVE_FOG_ALPHA  1ul
/* Sets 0 and 1's x and y in one varying, and no later one: a combine's
 * (ga102_d3d.h). */
#define V9X_GA102_VS_GIVE_PAIRS      2ul

/* The core's numbers (d3d_internal.h, V9X_D3D_VS9). */
#define V9X_GA102_VS_POINTS          1ul
#define V9X_GA102_VS_SPRITE          2ul
#define V9X_GA102_VS_FOG_LINEAR      1ul
#define V9X_GA102_VS_FOG_EXP         2ul
#define V9X_GA102_VS_FOG_EXP2        3ul
#define V9X_GA102_VS_FOG_MODE        3ul
#define V9X_GA102_VS_FOG_W           4ul

#define V9X_GA102_VS_NO_CORNER       0xfffffffful

struct v9x_ga102_vs_info {
    v9x_u32 inputs;         /* bit n: v_n is read */
    v9x_u32 rows;           /* the table's, at least one */
    v9x_u32 figures;        /* the row they start at, or rows for none */
    v9x_u32 corner;         /* a point's attribute, or NO_CORNER */
    v9x_u32 planes;         /* the row the clip planes start at */
};

/* V9X_STATUS_UNSUPPORTED for a program it does not take, or a point's that
 * reads all sixteen inputs; V9X_STATUS_INSUFFICIENT_MEMORY past max words. */
v9x_status v9x_ga102_vs_build(v9x_u32 *words, v9x_u32 max,
                              const V9X_SM_PROGRAM *program,
                              const struct v9x_ga102_vs_desc *desc,
                              struct v9x_ga102_vs_info *info,
                              struct v9x_ga102_program *out);

/* The table's info->rows: the application's c_count constants as float bits
 * (zero after), the program's def over them, then the figures. The planes'
 * rows, from info->planes, are left zero. */
void v9x_ga102_vs_constants(const V9X_SM_PROGRAM *program,
                            const struct v9x_ga102_vs_info *info,
                            const v9x_u32 (*c)[4], v9x_u32 c_count,
                            const v9x_u32 figures[V9X_GA102_VS_FIGURE_WORDS],
                            v9x_u32 *table);

#endif
