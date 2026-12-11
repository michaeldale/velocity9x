/*
 * gl_combine.h: a texture unit's GL environment as Direct3D stage ops,
 * for the render interface's shader draw (docs\decisions\
 * 2026-12-11-doom3-step2-shader-draw-design.md).
 */
#include "gl_combine.h"

/* A combiner source as a D3DTA_ value, or 0xffffffff for none. PREVIOUS
 * is CURRENT: on unit 0 both are the fragment's primary colour, as
 * Direct3D's stage 0 CURRENT is the diffuse colour. CONSTANT is the one
 * texture factor Direct3D has; the caller keeps the units' constants
 * alike. */
#define V9X_GL_COMBINE_NO_SOURCE 0xfffffffful

static v9x_u32 v9x_gl_combine_source(GLenum source)
{
    switch (source) {
    case V9X_GL_TEXTURE:           return V9X_GL_D3DTA_TEXTURE;
    case V9X_GL_PREVIOUS_ARB:      return V9X_GL_D3DTA_CURRENT;
    case V9X_GL_PRIMARY_COLOR_ARB: return V9X_GL_D3DTA_DIFFUSE;
    case V9X_GL_CONSTANT_ARB:      return V9X_GL_D3DTA_TFACTOR;
    default:                       return V9X_GL_COMBINE_NO_SOURCE;
    }
}

/* A scale of 1, 2 or 4 on MODULATE as MODULATE, 2X or 4X; 0 for any
 * other scale. */
static v9x_u32 v9x_gl_combine_modulate(GLfloat scale)
{
    if (scale == 1.0f) {
        return V9X_GL_D3DTOP_MODULATE;
    }
    if (scale == 2.0f) {
        return V9X_GL_D3DTOP_MODULATE2X;
    }
    if (scale == 4.0f) {
        return V9X_GL_D3DTOP_MODULATE4X;
    }
    return 0ul;
}

/*
 * One part's function as an op with its two arguments: `functions` the
 * GL function, `sources` and `operands` its three, `plain` the operand
 * that reads the source unmodified (SRC_COLOR for RGB, SRC_ALPHA for
 * alpha). 1 when mapped.
 */
static int v9x_gl_combine_part(GLenum function, GLfloat scale,
                               const GLenum *sources, const GLenum *operands,
                               GLenum plain, v9x_u32 *op, v9x_u32 *arg1,
                               v9x_u32 *arg2)
{
    unsigned int reads;
    unsigned int i;

    if (function == V9X_GL_REPLACE && scale == 1.0f) {
        *op = V9X_GL_D3DTOP_SELECTARG1;
        reads = 1u;
    } else if (function == V9X_GL_MODULATE) {
        *op = v9x_gl_combine_modulate(scale);
        reads = 2u;
    } else if (function == V9X_GL_ADD && scale == 1.0f) {
        *op = V9X_GL_D3DTOP_ADD;
        reads = 2u;
    } else if ((function == V9X_GL_DOT3_RGB_ARB ||
                function == V9X_GL_DOT3_RGBA_ARB) && scale == 1.0f) {
        *op = V9X_GL_D3DTOP_DOTPRODUCT3;
        reads = 2u;
    } else {
        return 0;
    }
    if (*op == 0ul) {
        return 0;
    }
    for (i = 0u; i < reads; ++i) {
        if (operands[i] != plain ||
            v9x_gl_combine_source(sources[i]) == V9X_GL_COMBINE_NO_SOURCE) {
            return 0;
        }
    }
    *arg1 = v9x_gl_combine_source(sources[0]);
    /* An argument the op does not read is CURRENT, Direct3D's default
     * for ARG2. */
    *arg2 = reads > 1u ? v9x_gl_combine_source(sources[1])
                       : V9X_GL_D3DTA_CURRENT;
    return 1;
}

/* GL 1.1's modes per table 3.18; 0 where one stage op does not draw it
 * (DECAL of an alpha-bearing format, BLEND). */
static int v9x_gl_combine_gl11(GLenum mode, GLenum base, V9X_GL_STAGE *out)
{
    int has_alpha = base != V9X_GL_RGB && base != V9X_GL_LUMINANCE;
    int has_colour = base != V9X_GL_ALPHA;

    out->color_arg1 = V9X_GL_D3DTA_TEXTURE;
    out->color_arg2 = V9X_GL_D3DTA_CURRENT;
    out->alpha_arg1 = V9X_GL_D3DTA_TEXTURE;
    out->alpha_arg2 = V9X_GL_D3DTA_CURRENT;
    out->alpha_op = has_alpha ? V9X_GL_D3DTOP_MODULATE
                              : V9X_GL_D3DTOP_SELECTARG2;
    if (mode == V9X_GL_MODULATE) {
        out->color_op = has_colour ? V9X_GL_D3DTOP_MODULATE
                                   : V9X_GL_D3DTOP_SELECTARG2;
        return 1;
    }
    if (mode == V9X_GL_REPLACE) {
        out->color_op = has_colour ? V9X_GL_D3DTOP_SELECTARG1
                                   : V9X_GL_D3DTOP_SELECTARG2;
        out->alpha_op = has_alpha ? V9X_GL_D3DTOP_SELECTARG1
                                  : V9X_GL_D3DTOP_SELECTARG2;
        return 1;
    }
    if (mode == V9X_GL_DECAL && !has_alpha) {
        out->color_op = V9X_GL_D3DTOP_SELECTARG1;
        out->alpha_op = V9X_GL_D3DTOP_SELECTARG2;
        return 1;
    }
    return 0;
}

int v9x_gl_combine_stage(const V9X_GL_TEXUNIT *unit, GLenum base,
                         V9X_GL_STAGE *out)
{
    const V9X_GL_COMBINE *combine = &unit->combine;

    if (unit->env_mode != V9X_GL_COMBINE_ARB) {
        return v9x_gl_combine_gl11(unit->env_mode, base, out);
    }
    if (combine->rgb == V9X_GL_DOT3_RGBA_ARB) {
        /* DOT3_RGBA: the dot product into all four channels, the alpha
         * combiner ignored (ARB_texture_env_dot3). */
        if (!v9x_gl_combine_part(combine->rgb, combine->rgb_scale,
                                 combine->source_rgb, combine->operand_rgb,
                                 V9X_GL_SRC_COLOR, &out->color_op,
                                 &out->color_arg1, &out->color_arg2)) {
            return 0;
        }
        out->alpha_op = out->color_op;
        out->alpha_arg1 = out->color_arg1;
        out->alpha_arg2 = out->color_arg2;
        return 1;
    }
    if (combine->alpha == V9X_GL_DOT3_RGB_ARB ||
        combine->alpha == V9X_GL_DOT3_RGBA_ARB) {
        return 0;
    }
    return v9x_gl_combine_part(combine->rgb, combine->rgb_scale,
                               combine->source_rgb, combine->operand_rgb,
                               V9X_GL_SRC_COLOR, &out->color_op,
                               &out->color_arg1, &out->color_arg2) &&
           v9x_gl_combine_part(combine->alpha, combine->alpha_scale,
                               combine->source_alpha,
                               combine->operand_alpha, V9X_GL_SRC_ALPHA,
                               &out->alpha_op, &out->alpha_arg1,
                               &out->alpha_arg2);
}
