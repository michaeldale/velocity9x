/*
 * gl_combine.c: a texture unit's GL environment as Direct3D's stage ops,
 * for the render interface's shader draw (docs\decisions\
 * 2026-12-11-doom3-step2-shader-draw-design.md, decision 4).
 */
#include <stdio.h>
#include "../../src/opengl/gl_combine.h"

static unsigned int combine_failures;

#define CCHECK(x) do { if (!(x)) { printf("FAIL %s:%u: %s\n", __FILE__, \
    (unsigned int)__LINE__, #x); ++combine_failures; } } while (0)

/* A unit at GL's initial state with COMBINE chosen and its combiner at
 * the extension's defaults (MODULATE of TEXTURE and PREVIOUS). */
static void combine_unit(V9X_GL_TEXUNIT *unit)
{
    unsigned int i;

    for (i = 0u; i < sizeof(*unit); ++i) {
        ((unsigned char *)unit)[i] = 0u;
    }
    unit->env_mode = V9X_GL_COMBINE_ARB;
    unit->combine.rgb = V9X_GL_MODULATE;
    unit->combine.alpha = V9X_GL_MODULATE;
    unit->combine.source_rgb[0] = V9X_GL_TEXTURE;
    unit->combine.source_rgb[1] = V9X_GL_PREVIOUS_ARB;
    unit->combine.source_rgb[2] = V9X_GL_CONSTANT_ARB;
    for (i = 0u; i < V9X_GL_COMBINE_ARGS; ++i) {
        unit->combine.source_alpha[i] = unit->combine.source_rgb[i];
        unit->combine.operand_rgb[i] = V9X_GL_SRC_COLOR;
        unit->combine.operand_alpha[i] = V9X_GL_SRC_ALPHA;
    }
    unit->combine.operand_rgb[2] = V9X_GL_SRC_ALPHA;
    unit->combine.rgb_scale = 1.0f;
    unit->combine.alpha_scale = 1.0f;
}

static int stage_is(const V9X_GL_STAGE *s, v9x_u32 cop, v9x_u32 c1,
                    v9x_u32 c2, v9x_u32 aop, v9x_u32 a1, v9x_u32 a2)
{
    return s->color_op == cop && s->color_arg1 == c1 &&
           s->color_arg2 == c2 && s->alpha_op == aop &&
           s->alpha_arg1 == a1 && s->alpha_arg2 == a2;
}

/* Doom 3's bump pass: DOT3_RGBA of the cube texel and the previous
 * unit's colour, both ops DOTPRODUCT3 on the same arguments (decision
 * 5). DOT3_RGB keeps the alpha combiner's own op. */
static void test_dot3(void)
{
    V9X_GL_TEXUNIT unit;
    V9X_GL_STAGE stage;

    combine_unit(&unit);
    unit.combine.rgb = V9X_GL_DOT3_RGBA_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGB, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_DOTPRODUCT3, V9X_GL_D3DTA_TEXTURE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_DOTPRODUCT3,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_CURRENT));

    unit.combine.rgb = V9X_GL_DOT3_RGB_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_DOTPRODUCT3, V9X_GL_D3DTA_TEXTURE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_MODULATE,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_CURRENT));

    /* A scaled dot product is not one stage op. */
    unit.combine.rgb_scale = 2.0f;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
}

/* The functions and their scales, the sources, and what is not mapped. */
static void test_functions_and_sources(void)
{
    V9X_GL_TEXUNIT unit;
    V9X_GL_STAGE stage;

    combine_unit(&unit);
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_MODULATE, V9X_GL_D3DTA_TEXTURE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_MODULATE,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_CURRENT));

    unit.combine.rgb_scale = 2.0f;
    unit.combine.alpha_scale = 4.0f;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage.color_op == V9X_GL_D3DTOP_MODULATE2X &&
           stage.alpha_op == V9X_GL_D3DTOP_MODULATE4X);

    combine_unit(&unit);
    unit.combine.rgb = V9X_GL_REPLACE;
    unit.combine.source_rgb[0] = V9X_GL_PRIMARY_COLOR_ARB;
    unit.combine.alpha = V9X_GL_ADD;
    unit.combine.source_alpha[1] = V9X_GL_CONSTANT_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_SELECTARG1, V9X_GL_D3DTA_DIFFUSE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_ADD,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_TFACTOR));

    /* ADD scaled, INTERPOLATE, SUBTRACT and ADD_SIGNED: not mapped. */
    combine_unit(&unit);
    unit.combine.rgb = V9X_GL_ADD;
    unit.combine.rgb_scale = 2.0f;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.combine.rgb_scale = 1.0f;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage.color_op == V9X_GL_D3DTOP_ADD);
    unit.combine.rgb = V9X_GL_INTERPOLATE_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.combine.rgb = V9X_GL_SUBTRACT_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.combine.rgb = V9X_GL_ADD_SIGNED_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    combine_unit(&unit);
    unit.combine.alpha = V9X_GL_SUBTRACT_ARB;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);

    /* Operands other than a plain colour or alpha, on an argument the
     * function reads: not mapped. On one it does not read: ignored. */
    combine_unit(&unit);
    unit.combine.operand_rgb[1] = V9X_GL_ONE_MINUS_SRC_COLOR;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.combine.operand_rgb[1] = V9X_GL_SRC_ALPHA;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.combine.rgb = V9X_GL_REPLACE;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    combine_unit(&unit);
    unit.combine.operand_alpha[0] = V9X_GL_ONE_MINUS_SRC_ALPHA;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
}

/* GL 1.1's modes, as table 3.18 has them per base format. */
static void test_gl11_modes(void)
{
    V9X_GL_TEXUNIT unit;
    V9X_GL_STAGE stage;

    combine_unit(&unit);
    unit.env_mode = V9X_GL_MODULATE;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_MODULATE, V9X_GL_D3DTA_TEXTURE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_MODULATE,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_CURRENT));
    /* No texture alpha: the fragment's passes. */
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGB, &stage) == 1);
    CCHECK(stage.alpha_op == V9X_GL_D3DTOP_SELECTARG2 &&
           stage.alpha_arg2 == V9X_GL_D3DTA_CURRENT);

    unit.env_mode = V9X_GL_REPLACE;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 1);
    CCHECK(stage_is(&stage, V9X_GL_D3DTOP_SELECTARG1, V9X_GL_D3DTA_TEXTURE,
                    V9X_GL_D3DTA_CURRENT, V9X_GL_D3DTOP_SELECTARG1,
                    V9X_GL_D3DTA_TEXTURE, V9X_GL_D3DTA_CURRENT));
    /* REPLACE of an ALPHA texture keeps the fragment's colour. */
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_ALPHA, &stage) == 1);
    CCHECK(stage.color_op == V9X_GL_D3DTOP_SELECTARG2);

    unit.env_mode = V9X_GL_DECAL;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGB, &stage) == 1);
    CCHECK(stage.color_op == V9X_GL_D3DTOP_SELECTARG1 &&
           stage.alpha_op == V9X_GL_D3DTOP_SELECTARG2);
    /* DECAL of RGBA and BLEND need ops the program does not draw. */
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGBA, &stage) == 0);
    unit.env_mode = V9X_GL_BLEND_ENV;
    CCHECK(v9x_gl_combine_stage(&unit, V9X_GL_RGB, &stage) == 0);
}

unsigned int v9x_run_gl_combine_tests(void)
{
    combine_failures = 0u;
    test_dot3();
    test_functions_and_sources();
    test_gl11_modes();
    if (combine_failures == 0u) {
        printf("PASS: OpenGL combine to Direct3D stages\n");
    }
    return combine_failures;
}
