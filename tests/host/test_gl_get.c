/*
 * Tests for the state queries (src\opengl\gl_get.c) and the held-state
 * commands they report (glHint, glPolygonMode, glDrawBuffer, glReadBuffer,
 * glLineWidth, glPointSize): initial values from the state tables, values
 * after the commands, and the 6.1.2 conversions between the four types.
 */
#include <stdio.h>
#include <stdlib.h>
#include "../../src/opengl/gl_get.h"

static unsigned int gl_get_failures;

#define GGCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++gl_get_failures; \
    } \
} while (0)

static void *get_alloc(v9x_u32 bytes) { return malloc(bytes); }
static void get_free(void *memory) { free(memory); }

static V9X_GL_STATE s;
static V9X_GL_PIPELINE p;
static V9X_GL_TEXTURES t;
static V9X_GL_ARRAYS a;

static void fresh(void)
{
    v9x_gl_state_init(&s);
    v9x_gl_state_drawable(&s, 320ul, 200ul, V9X_GL_TARGET_RGB565, 1);
    v9x_gl_pipeline_init(&p);
    v9x_gl_textures_init(&t, get_alloc, get_free);
    v9x_gl_arrays_init(&a);
}

/* A query of the context above, with two texture units. */
static void get(GLenum pname, int kind, void *out)
{
    v9x_gl_get(&s, &p, &t, &a, 2ul, pname, kind, out);
}

static GLint geti(GLenum pname)
{
    GLint value[16];

    value[0] = -12345;
    get(pname, V9X_GL_GET_INTEGER, value);
    return value[0];
}

static int near_value(double a, double b)
{
    double d = a - b;

    return d < 0.0001 && d > -0.0001;
}

static void test_initial_values(void)
{
    GLint v[4];
    GLboolean b[4];
    GLfloat f[16];

    fresh();
    GGCHECK(geti(0x0BA0u) == (GLint)V9X_GL_MODELVIEW);  /* MATRIX_MODE */
    GGCHECK(geti(0x0BA3u) == 1);            /* MODELVIEW_STACK_DEPTH */
    GGCHECK(geti(0x0D36u) == 32);           /* MAX_MODELVIEW_STACK_DEPTH */
    GGCHECK(geti(0x0D38u) == 2 && geti(0x0D39u) == 2);
    /* MAX_TEXTURE_SIZE: the card's once the ICD has told it. */
    GGCHECK(geti(0x0D33u) == 4096);
    v9x_gl_textures_set_size_max(&t, 512ul);
    GGCHECK(geti(0x0D33u) == 512 &&
            geti(V9X_GL_MAX_CUBE_MAP_TEXTURE_SIZE_ARB) == 512);
    GGCHECK(geti(0x0B74u) == (GLint)V9X_GL_LESS);        /* DEPTH_FUNC */
    GGCHECK(geti(0x0BE1u) == (GLint)V9X_GL_ONE);         /* BLEND_SRC */
    GGCHECK(geti(0x0BE0u) == (GLint)V9X_GL_ZERO);        /* BLEND_DST */
    GGCHECK(geti(0x0BC1u) == (GLint)V9X_GL_ALWAYS);
    GGCHECK(geti(0x0B45u) == (GLint)V9X_GL_BACK);        /* CULL_FACE_MODE */
    GGCHECK(geti(0x0B46u) == (GLint)V9X_GL_CCW);
    GGCHECK(geti(0x0B54u) == (GLint)V9X_GL_SMOOTH);
    GGCHECK(geti(0x8069u) == 0);            /* TEXTURE_BINDING_2D */
    GGCHECK(geti(0x0CF5u) == 4);            /* UNPACK_ALIGNMENT */
    GGCHECK(geti(0x0CF0u) == 0);            /* UNPACK_SWAP_BYTES */
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 7);
    GGCHECK(geti(0x0CF0u) == 1);
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 0);
    GGCHECK(geti(0x0D05u) == 4);            /* PACK_ALIGNMENT */
    GGCHECK(geti(0x0C01u) == (GLint)V9X_GL_BACK_BUFFER); /* DRAW_BUFFER */
    GGCHECK(geti(0x0C50u) == (GLint)V9X_GL_DONT_CARE);
    /* The pixel format this ICD offers: 565, 16-bit depth, nothing else. */
    GGCHECK(geti(0x0D52u) == 5 && geti(0x0D53u) == 6 && geti(0x0D54u) == 5);
    GGCHECK(geti(0x0D55u) == 0 && geti(0x0D56u) == 16 && geti(0x0D57u) == 0);
    /* On a 32 bpp desktop: eight bits a channel, still no alpha. */
    v9x_gl_state_drawable(&s, 320ul, 200ul, V9X_GL_TARGET_XRGB8888, 0);
    GGCHECK(geti(0x0D52u) == 8 && geti(0x0D53u) == 8 && geti(0x0D54u) == 8);
    GGCHECK(geti(0x0D55u) == 0 && geti(0x0D56u) == 16);
    v9x_gl_state_drawable(&s, 320ul, 200ul, V9X_GL_TARGET_RGB565, 0);
    /* The second format's deeper depth buffer: 24 bits on Intel, 32 on
     * the MGA-2164W. */
    v9x_gl_state_depth_bits(&s, 24ul);
    GGCHECK(geti(0x0D56u) == 24);
    v9x_gl_state_depth_bits(&s, 32ul);
    GGCHECK(geti(0x0D56u) == 32);
    v9x_gl_state_depth_bits(&s, 16ul);
    GGCHECK(geti(0x0D56u) == 16);
    GGCHECK(geti(0x0D50u) == 4);            /* SUBPIXEL_BITS */
    get(0x0C32u, V9X_GL_GET_BOOLEAN, b); /* DOUBLEBUFFER */
    GGCHECK(b[0] == 1);
    get(0x0BA2u, V9X_GL_GET_INTEGER, v); /* VIEWPORT */
    GGCHECK(v[0] == 0 && v[1] == 0 && v[2] == 320 && v[3] == 200);
    get(0x0B40u, V9X_GL_GET_INTEGER, v); /* POLYGON_MODE */
    GGCHECK(v[0] == (GLint)V9X_GL_FILL && v[1] == (GLint)V9X_GL_FILL);
    get(0x0C23u, V9X_GL_GET_BOOLEAN, b); /* WRITEMASK */
    GGCHECK(b[0] == 1 && b[3] == 1);
    get(0x0BA6u, V9X_GL_GET_FLOAT, f);   /* MODELVIEW */
    GGCHECK(f[0] == 1.0f && f[1] == 0.0f && f[15] == 1.0f);
    get(0x0B00u, V9X_GL_GET_FLOAT, f);   /* CURRENT_COLOR */
    GGCHECK(f[0] == 1.0f && f[3] == 1.0f);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    /* Every capability is a Boolean query too. */
    get(V9X_GL_DITHER, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 1);
    get(0x0B71u, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 0);
    v9x_gl_textures_release(&t);
}

static void test_after_commands(void)
{
    GLint v[4];
    GLfloat f[16];
    GLdouble d[2];
    GLuint name = 0u;

    fresh();
    v9x_gl_state_translate(&s, 3.0f, 0.0f, 0.0f);
    get(0x0BA6u, V9X_GL_GET_FLOAT, f);
    GGCHECK(near_value(f[12], 3.0));
    v9x_gl_state_push_matrix(&s);
    GGCHECK(geti(0x0BA3u) == 2);
    v9x_gl_state_scissor(&s, 1, 2, 3, 4);
    get(0x0C10u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == 1 && v[1] == 2 && v[2] == 3 && v[3] == 4);
    v9x_gl_prim_depth_range(&s, &p, 0.25, 0.75);
    get(0x0B70u, V9X_GL_GET_DOUBLE, d);
    GGCHECK(near_value(d[0], 0.25) && near_value(d[1], 0.75));
    /* POLYGON_OFFSET_FACTOR and _UNITS (table 6.9). */
    v9x_gl_prim_polygon_offset(&s, &p, -1.5f, -2.0f);
    get(0x8038u, V9X_GL_GET_FLOAT, f);
    GGCHECK(near_value(f[0], -1.5));
    get(0x2A00u, V9X_GL_GET_FLOAT, f);
    GGCHECK(near_value(f[0], -2.0));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA,
                           V9X_GL_ONE_MINUS_SRC_ALPHA);
    GGCHECK(geti(0x0BE1u) == (GLint)V9X_GL_SRC_ALPHA);
    v9x_gl_tex_gen(&s, &t, 1, &name);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, name);
    GGCHECK(geti(0x8069u) == (GLint)name);

    /* The held-state commands and their queries. */
    v9x_gl_state_hint(&s, 0x0C50u, V9X_GL_FASTEST);
    GGCHECK(geti(0x0C50u) == (GLint)V9X_GL_FASTEST);
    v9x_gl_state_polygon_mode(&s, 0x0405u, V9X_GL_LINE);   /* BACK */
    get(0x0B40u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == (GLint)V9X_GL_FILL && v[1] == (GLint)V9X_GL_LINE);
    v9x_gl_state_draw_buffer(&s, V9X_GL_FRONT_BUFFER);
    GGCHECK(geti(0x0C01u) == (GLint)V9X_GL_FRONT_BUFFER);
    v9x_gl_state_line_width(&s, 2.5f);
    get(0x0B21u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 2.5f);
    v9x_gl_state_point_size(&s, 3.0f);
    GGCHECK(geti(0x0B11u) == 3);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* Their errors, each with no effect. */
    v9x_gl_state_hint(&s, 0x0C55u, V9X_GL_FASTEST);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_state_hint(&s, 0x0C50u, 0x1103u);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_state_polygon_mode(&s, 0x0404u, 0x1B03u);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_state_draw_buffer(&s, 0x0401u);          /* RIGHT: absent */
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_state_draw_buffer(&s, 0x0409u);          /* AUX0: absent */
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_state_draw_buffer(&s, 0x1234u);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_state_read_buffer(&s, 0u);               /* NONE: draw only */
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_state_line_width(&s, 0.0f);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_state_point_size(&s, -1.0f);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    GGCHECK(geti(0x0C01u) == (GLint)V9X_GL_FRONT_BUFFER);
    v9x_gl_textures_release(&t);
}

static void test_conversions(void)
{
    GLint v[4];
    GLboolean b[4];
    GLfloat f[4];
    GLdouble d[4];

    fresh();
    /* Colours and depths map linearly to the full integer range when read
     * as integers (6.1.2): 1.0 is 2^31 - 1, 0.5 half of it. */
    v9x_gl_state_clear_color(&s, 1.0f, 0.5f, 0.0f, 1.0f);
    get(0x0C22u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == 2147483647 && v[2] == 0);
    GGCHECK(v[1] >= 1073741823 && v[1] <= 1073741824);
    get(0x0B73u, V9X_GL_GET_INTEGER, v); /* DEPTH_CLEAR */
    GGCHECK(v[0] == 2147483647);
    /* Other floats round to nearest: a line width of 2.4 reads as 2 (a
     * half may go either way; 6.1.2 does not fix it). */
    v9x_gl_state_line_width(&s, 2.4f);
    GGCHECK(geti(0x0B21u) == 2);
    /* Booleans: non-zero is true, as a float or an integer. */
    get(0x0C22u, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 1 && b[1] == 1 && b[2] == 0);
    get(0x0B74u, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 1);
    /* Integers and Booleans to floats and doubles directly. */
    get(0x0D33u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 4096.0f);
    get(0x0C32u, V9X_GL_GET_DOUBLE, d);
    GGCHECK(d[0] == 1.0);

    /* Unknown, and inside Begin. */
    v[0] = 77;
    get(0x1234u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM && v[0] == 77);
    s.in_begin = 1;
    get(0x0D33u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    s.in_begin = 0;
    v9x_gl_textures_release(&t);
}

/* Fog (table 6.8), the current edge flag, index and normal (table 6.5),
 * and the index mask and clear value (tables 6.15, 6.16). */
static void test_fog_index_and_edge_queries(void)
{
    GLint v[4];
    GLfloat f[4];
    GLboolean b[4];
    GLfloat colour[4];

    fresh();
    GGCHECK(geti(0x0B65u) == (GLint)V9X_GL_EXP);        /* FOG_MODE */
    get(0x0B62u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 1.0f);                              /* FOG_DENSITY */
    GGCHECK(geti(0x0B63u) == 0 && geti(0x0B64u) == 1);  /* START, END */
    GGCHECK(geti(0x0B61u) == 0);                        /* FOG_INDEX */
    get(0x0B66u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 0.0f && f[3] == 0.0f);              /* FOG_COLOR */
    get(0x0B43u, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 1);                                 /* EDGE_FLAG */
    GGCHECK(geti(0x0B01u) == 1);                        /* CURRENT_INDEX */
    GGCHECK(geti(0x0C20u) == 0);                        /* INDEX_CLEAR_VALUE */
    GGCHECK(geti(0x0C21u) == -1);                       /* INDEX_WRITEMASK */
    get(0x0B02u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 0.0f && f[1] == 0.0f && f[2] == 1.0f); /* NORMAL */

    colour[0] = 1.0f;
    colour[1] = 0.5f;
    colour[2] = 0.0f;
    colour[3] = 1.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_COLOR, colour, 1);
    get(0x0B66u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == 2147483647 && v[2] == 0);
    colour[0] = 2.5f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_END, colour, 0);
    get(0x0B64u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 2.5f);
    v9x_gl_prim_edge_flag(&p, 0u);
    get(0x0B43u, V9X_GL_GET_BOOLEAN, b);
    GGCHECK(b[0] == 0);
    v9x_gl_prim_index(&p, 9.0f);
    GGCHECK(geti(0x0B01u) == 9);
    v9x_gl_state_index_mask(&s, 0x0Fu);
    GGCHECK(geti(0x0C21u) == 15);
    v9x_gl_state_clear_index(&s, 4.0f);
    get(0x0C20u, V9X_GL_GET_FLOAT, f);
    GGCHECK(f[0] == 4.0f);
    /* A normal reads as a mapped value through the integer query. */
    v9x_gl_prim_normal(&p, 1.0f, 0.0f, -1.0f);
    get(0x0B02u, V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == 2147483647 && v[1] == 0 && v[2] == -2147483647 - 1);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* The index state commands are INVALID_OPERATION inside Begin/End. */
    s.in_begin = 1;
    v9x_gl_state_index_mask(&s, 0u);
    v9x_gl_state_clear_index(&s, 1.0f);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    s.in_begin = 0;
    GGCHECK(geti(0x0C21u) == 15);
    v9x_gl_textures_release(&t);
}

/* ATTRIB_STACK_DEPTH and CLIENT_ATTRIB_STACK_DEPTH (table 6.30) read the
 * state's depths; STENCIL_CLEAR_VALUE (table 6.16) what glClearStencil
 * held, which is INVALID_OPERATION inside Begin/End. */
static void test_stack_depth_and_stencil_queries(void)
{
    GLuint name = 0u;

    fresh();
    /* ARB_texture_cube_map's queries: its binding, its largest face and
     * its enable as a Boolean, each the active unit's. */
    GGCHECK(geti(V9X_GL_TEXTURE_BINDING_CUBE_MAP_ARB) == 0);
    GGCHECK(geti(V9X_GL_MAX_CUBE_MAP_TEXTURE_SIZE_ARB) ==
            (GLint)V9X_GL_TEXTURE_SIZE_MAX);
    GGCHECK(geti(V9X_GL_TEXTURE_CUBE_MAP_ARB) == 0);
    v9x_gl_tex_gen(&s, &t, 1, &name);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, name);
    (void)v9x_gl_tex_enable_selected(&t, V9X_GL_TEXTURE_CUBE_MAP_ARB, 1);
    GGCHECK(geti(V9X_GL_TEXTURE_BINDING_CUBE_MAP_ARB) == (GLint)name);
    GGCHECK(geti(V9X_GL_TEXTURE_CUBE_MAP_ARB) == 1);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_textures_release(&t);

    fresh();
    GGCHECK(geti(0x0BB0u) == 0 && geti(0x0BB1u) == 0);
    s.attrib_depth = 3ul;
    s.client_attrib_depth = 2ul;
    GGCHECK(geti(0x0BB0u) == 3 && geti(0x0BB1u) == 2);
    GGCHECK(geti(0x0B91u) == 0);
    v9x_gl_state_clear_stencil(&s, 5);
    GGCHECK(geti(0x0B91u) == 5);
    s.in_begin = 1;
    v9x_gl_state_clear_stencil(&s, 9);
    s.in_begin = 0;
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    GGCHECK(geti(0x0B91u) == 5);

    /* The stencil test's state (table 6.15) as set, the defaults first;
     * the masks are bit patterns, all ones reading -1 as integers. */
    GGCHECK(geti(0x0B92u) == 0x0207 && geti(0x0B97u) == 0);
    GGCHECK(geti(0x0B93u) == -1 && geti(0x0B98u) == -1);
    GGCHECK(geti(0x0B94u) == 0x1E00 && geti(0x0B95u) == 0x1E00 &&
            geti(0x0B96u) == 0x1E00);
    v9x_gl_state_stencil_func(&s, 0x0203u, 2, 0x0fu);   /* LEQUAL */
    v9x_gl_state_stencil_op(&s, 0x1E01u, 0x1E02u, 0x150Au);
    v9x_gl_state_stencil_mask(&s, 0x3cu);
    GGCHECK(geti(0x0B92u) == 0x0203 && geti(0x0B97u) == 2 &&
            geti(0x0B93u) == 0x0f && geti(0x0B98u) == 0x3c);
    GGCHECK(geti(0x0B94u) == 0x1E01 && geti(0x0B95u) == 0x1E02 &&
            geti(0x0B96u) == 0x150A);
    /* STENCIL_BITS: the pixel format's. */
    GGCHECK(geti(0x0D57u) == 0);
    v9x_gl_state_stencil_bits(&s, 8ul);
    GGCHECK(geti(0x0D57u) == 8);
    /* ALPHA_BITS likewise (render ABI 10). */
    GGCHECK(geti(0x0D55u) == 0);
    v9x_gl_state_alpha_bits(&s, 8ul);
    GGCHECK(geti(0x0D55u) == 8);
    v9x_gl_textures_release(&t);
}

/* GL_ARB_multitexture's queries: the active unit and the client's, the
 * unit count the engine offers, and the current coordinates of the
 * active unit (unit 1 carries s and t; r and q read 0 and 1). */
static void test_multitexture_queries(void)
{
    GLfloat f[4];
    GLint v[4];

    fresh();
    GGCHECK(geti(V9X_GL_ACTIVE_TEXTURE_ARB) == (GLint)V9X_GL_TEXTURE0_ARB);
    GGCHECK(geti(V9X_GL_CLIENT_ACTIVE_TEXTURE_ARB) ==
            (GLint)V9X_GL_TEXTURE0_ARB);
    GGCHECK(geti(V9X_GL_MAX_TEXTURE_UNITS_ARB) == 2);
    v9x_gl_get(&s, &p, &t, &a, 1ul, V9X_GL_MAX_TEXTURE_UNITS_ARB,
               V9X_GL_GET_INTEGER, v);
    GGCHECK(v[0] == 1);

    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE1_ARB);
    v9x_gl_arrays_client_active(&s, &a, V9X_GL_TEXTURE1_ARB);
    GGCHECK(geti(V9X_GL_ACTIVE_TEXTURE_ARB) == (GLint)V9X_GL_TEXTURE1_ARB);
    GGCHECK(geti(V9X_GL_CLIENT_ACTIVE_TEXTURE_ARB) ==
            (GLint)V9X_GL_TEXTURE1_ARB);

    v9x_gl_prim_texcoord(&p, 0.5f, 0.25f, 0.125f, 2.0f);
    v9x_gl_prim_texcoord1(&p, 3.0f, 4.0f);
    get(0x0B03u, V9X_GL_GET_FLOAT, f);
    GGCHECK(near_value(f[0], 3.0) && near_value(f[1], 4.0) &&
            near_value(f[2], 0.0) && near_value(f[3], 1.0));
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_ARB);
    get(0x0B03u, V9X_GL_GET_FLOAT, f);
    GGCHECK(near_value(f[0], 0.5) && near_value(f[1], 0.25) &&
            near_value(f[2], 0.125) && near_value(f[3], 2.0));
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
}

/* GL_EXT_compiled_vertex_array's state: initial 0 and 0, then the locked
 * range, and 0 and 0 again once unlocked. */
static void test_lock_queries(void)
{
    fresh();
    GGCHECK(geti(V9X_GL_ARRAY_ELEMENT_LOCK_FIRST_EXT) == 0);
    GGCHECK(geti(V9X_GL_ARRAY_ELEMENT_LOCK_COUNT_EXT) == 0);
    v9x_gl_arrays_lock(&s, &a, 3, 7);
    GGCHECK(geti(V9X_GL_ARRAY_ELEMENT_LOCK_FIRST_EXT) == 3);
    GGCHECK(geti(V9X_GL_ARRAY_ELEMENT_LOCK_COUNT_EXT) == 7);
    v9x_gl_arrays_unlock(&s, &a);
    GGCHECK(geti(V9X_GL_ARRAY_ELEMENT_LOCK_COUNT_EXT) == 0);
    GGCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
}

unsigned int v9x_run_gl_get_tests(void)
{
    gl_get_failures = 0u;
    test_initial_values();
    test_after_commands();
    test_conversions();
    test_fog_index_and_edge_queries();
    test_stack_depth_and_stencil_queries();
    test_multitexture_queries();
    test_lock_queries();
    if (gl_get_failures == 0u) {
        printf("PASS: OpenGL state queries\n");
    }
    return gl_get_failures;
}
