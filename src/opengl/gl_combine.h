/*
 * A texture unit's GL environment as Direct3D's fixed-function stage ops,
 * for the render interface's shader draw (docs\decisions\
 * 2026-12-11-doom3-step2-shader-draw-design.md, decision 4). Pure: the
 * HAL hands the six values to v9x_d3d_ps_fixed (d3d_ps.c), which writes
 * the ps.1.1 program the engine draws.
 */
#ifndef VELOCITY9X_GL_COMBINE_H
#define VELOCITY9X_GL_COMBINE_H

#include "gl_texture.h"

/* D3DTEXTUREOP and D3DTA_ values (d3d8types.h), the ones mapped here. */
#define V9X_GL_D3DTOP_DISABLE     1ul
#define V9X_GL_D3DTOP_SELECTARG1  2ul
#define V9X_GL_D3DTOP_SELECTARG2  3ul
#define V9X_GL_D3DTOP_MODULATE    4ul
#define V9X_GL_D3DTOP_MODULATE2X  5ul
#define V9X_GL_D3DTOP_MODULATE4X  6ul
#define V9X_GL_D3DTOP_ADD         7ul
#define V9X_GL_D3DTOP_DOTPRODUCT3 24ul
#define V9X_GL_D3DTA_DIFFUSE  0ul
#define V9X_GL_D3DTA_CURRENT  1ul
#define V9X_GL_D3DTA_TEXTURE  2ul
#define V9X_GL_D3DTA_TFACTOR  3ul

/* D3DTSS_COLOROP, COLORARG1/2, ALPHAOP, ALPHAARG1/2, raw. */
typedef struct v9x_gl_stage {
    v9x_u32 color_op;
    v9x_u32 color_arg1;
    v9x_u32 color_arg2;
    v9x_u32 alpha_op;
    v9x_u32 alpha_arg1;
    v9x_u32 alpha_arg2;
} V9X_GL_STAGE;

/*
 * `unit` sampling a texture of base format `base` as one stage: 1 with
 * `out` filled, 0 when the environment is not one stage the program
 * draws (decision 4's list; the caller draws the batch otherwise and
 * counts it). COMBINE: REPLACE, MODULATE (scale 1, 2, 4), ADD (scale 1)
 * and DOT3_RGB (scale 1) for RGB, the first three for alpha; DOT3_RGBA is
 * DOTPRODUCT3 for both ops on the RGB arguments (decision 5). Sources
 * TEXTURE, PREVIOUS, PRIMARY_COLOR and CONSTANT are TEXTURE, CURRENT,
 * DIFFUSE and TFACTOR, read only where the function reads them, with
 * SRC_COLOR (RGB) or SRC_ALPHA (alpha) operands only. GL 1.1's MODULATE,
 * REPLACE and DECAL per table 3.18 where one stage op draws them.
 */
int v9x_gl_combine_stage(const V9X_GL_TEXUNIT *unit, GLenum base,
                         V9X_GL_STAGE *out);

#endif /* VELOCITY9X_GL_COMBINE_H */
