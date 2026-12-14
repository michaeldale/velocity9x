/*
 * Tests for the vertex pipeline (src\opengl\gl_prim.c): vertices in, render
 * interface vertices out, compared exactly for scenes whose answer is
 * arithmetic - the window-to-surface flip, the depth mapping, provoking
 * vertices, strip winding, culling, clipping against the frustum, batch
 * boundaries - and the GL-to-interface fragment state.
 */
#include <stdio.h>
#include "../../src/opengl/gl_prim.h"

static unsigned int gl_prim_failures;

#define V9X_GL_SCISSOR_TEST_CAP 0x0C11u

#define PCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++gl_prim_failures; \
    } \
} while (0)

/* Everything the sink was given, across batches. */
#define SINK_MAX 256u
static V9X_R3D_ABI_VERTEX sunk[3u * SINK_MAX];
static v9x_u32 sunk_triangles;
static v9x_u32 sunk_batches;

static GLfloat sunk_tex1[2u * 3u * SINK_MAX];
static v9x_u32 sunk_tex1_batches;

static int sink(void *user, const V9X_R3D_ABI_VERTEX *vertices,
                const GLfloat *texcoords1, v9x_u32 triangle_count)
{
    v9x_u32 i;

    (void)user;
    for (i = 0ul; i < triangle_count * 3ul && sunk_triangles * 3ul + i <
                                                  3ul * SINK_MAX; ++i) {
        sunk[sunk_triangles * 3ul + i] = vertices[i];
        if (texcoords1 != 0) {
            sunk_tex1[(sunk_triangles * 3ul + i) * 2ul] = texcoords1[i * 2ul];
            sunk_tex1[(sunk_triangles * 3ul + i) * 2ul + 1ul] =
                texcoords1[i * 2ul + 1ul];
        }
    }
    if (texcoords1 != 0) {
        ++sunk_tex1_batches;
    }
    sunk_triangles += triangle_count;
    ++sunk_batches;
    return 1;
}

/* Vertices captured so far, within the capture array. */
static v9x_u32 vsunk_count(void)
{
    return sunk_triangles * 3ul < 3ul * SINK_MAX ? sunk_triangles * 3ul
                                                 : 3ul * SINK_MAX;
}

static int near_value(float a, float b)
{
    float d = a - b;

    return d < 0.001f && d > -0.001f;
}

/* A context on a 320x200 drawable with an ortho projection that makes
 * window coordinates equal to object x and y, and z 0 at depth 0.5. */
static void scene(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    v9x_gl_state_init(s);
    v9x_gl_state_drawable(s, 320ul, 200ul, V9X_GL_TARGET_RGB565, 1);
    v9x_gl_pipeline_init(p);
    v9x_gl_pipeline_sink(p, sink, 0);
    v9x_gl_state_matrix_mode(s, V9X_GL_PROJECTION);
    v9x_gl_state_ortho(s, 0.0, 320.0, 0.0, 200.0, -1.0, 1.0);
    v9x_gl_state_matrix_mode(s, V9X_GL_MODELVIEW);
    sunk_triangles = 0ul;
    sunk_batches = 0ul;
    sunk_tex1_batches = 0ul;
}

static void vertex(V9X_GL_STATE *s, V9X_GL_PIPELINE *p, float x, float y)
{
    v9x_gl_prim_vertex(s, p, x, y, 0.0f, 1.0f);
}

static void test_triangle_to_surface(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    scene(&s, &p);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 0.0f, 0.0f);
    vertex(&s, &p, 320.0f, 0.0f);
    vertex(&s, &p, 0.0f, 200.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(sunk_triangles == 1ul && sunk_batches == 1ul);
    /* Window y up becomes surface y down: (0,0) is the bottom-left, row
     * 200. */
    PCHECK(near_value(sunk[0].sx, 0.0f) && near_value(sunk[0].sy, 200.0f));
    PCHECK(near_value(sunk[1].sx, 320.0f) && near_value(sunk[1].sy, 200.0f));
    PCHECK(near_value(sunk[2].sx, 0.0f) && near_value(sunk[2].sy, 0.0f));
    PCHECK(near_value(sunk[0].sz, 0.5f) && near_value(sunk[0].rhw, 1.0f));
    PCHECK(sunk[0].color == 0xffff0000ul && sunk[2].color == 0xffff0000ul);
    PCHECK((sunk[0].specular >> 24) == 0xfful);     /* unfogged */
}

static void test_provoking_vertex_and_quads(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    /* Flat: a quad's colour is its fourth vertex's, for both triangles. */
    scene(&s, &p);
    v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
    v9x_gl_prim_begin(&s, &p, V9X_GL_QUADS);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 50.0f, 50.0f);
    v9x_gl_prim_color(&p, 0.0f, 0.0f, 1.0f, 1.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 2ul);
    PCHECK(sunk[0].color == 0xff0000fful && sunk[5].color == 0xff0000fful);

    /* A polygon's is its first vertex's. */
    scene(&s, &p);
    v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
    v9x_gl_prim_begin(&s, &p, V9X_GL_POLYGON);
    v9x_gl_prim_color(&p, 0.0f, 1.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 50.0f, 50.0f);
    vertex(&s, &p, 30.0f, 70.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 3ul);
    PCHECK(sunk[0].color == 0xff00ff00ul && sunk[8].color == 0xff00ff00ul);

    /* Smooth keeps each vertex's own colour. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    v9x_gl_prim_color(&p, 0.0f, 1.0f, 0.0f, 1.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    v9x_gl_prim_color(&p, 0.0f, 0.0f, 1.0f, 1.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk[0].color == 0xffff0000ul && sunk[1].color == 0xff00ff00ul &&
           sunk[2].color == 0xff0000fful);

    /* An incomplete primitive draws nothing: two vertices of a triangle,
     * three of a quad. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_QUADS);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 50.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);
}

/* Twice the signed area of a sunk triangle in window orientation (y up):
 * positive is counter-clockwise on screen. */
static float window_area(v9x_u32 triangle)
{
    const V9X_R3D_ABI_VERTEX *v = &sunk[triangle * 3ul];
    float ax = v[1].sx - v[0].sx;
    float ay = -(v[1].sy - v[0].sy);
    float bx = v[2].sx - v[0].sx;
    float by = -(v[2].sy - v[0].sy);

    return ax * by - ay * bx;
}

static void test_strips_winding_and_culling(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    /* A strip of four is two triangles with the same facing: the second
     * takes its first two vertices swapped (2.6.1). */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLE_STRIP);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    vertex(&s, &p, 50.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 2ul);
    PCHECK(window_area(0ul) > 0.0f && window_area(1ul) > 0.0f);

    /* A fan of five is three triangles, all from the first vertex. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLE_FAN);
    vertex(&s, &p, 30.0f, 30.0f);
    vertex(&s, &p, 50.0f, 30.0f);
    vertex(&s, &p, 50.0f, 50.0f);
    vertex(&s, &p, 30.0f, 50.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 3ul);
    PCHECK(near_value(sunk[6].sx, 30.0f) && near_value(sunk[6].sy, 170.0f));

    /* Culling in window space: back faces, the default, removes a
     * clockwise triangle and keeps a counter-clockwise one; FRONT the
     * reverse; FRONT_AND_BACK both; glFrontFace(CW) swaps the meaning. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);           /* counter-clockwise */
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    vertex(&s, &p, 10.0f, 10.0f);           /* clockwise */
    vertex(&s, &p, 10.0f, 50.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul && window_area(0ul) > 0.0f);
    sunk_triangles = 0ul;
    v9x_gl_prim_cull_face(&s, &p, V9X_GL_FRONT);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);
    v9x_gl_prim_front_face(&s, &p, V9X_GL_CW);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    sunk_triangles = 0ul;
    v9x_gl_prim_cull_face(&s, &p, V9X_GL_FRONT_AND_BACK);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);
}

static void test_clipping(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    v9x_u32 i;
    int inside = 1;

    /* Past the right edge: cut at x = w, every output vertex on the
     * target, and more than one triangle for the resulting quadrilateral. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 160.0f, 20.0f);
    vertex(&s, &p, 480.0f, 100.0f);
    vertex(&s, &p, 160.0f, 180.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 2ul);
    for (i = 0ul; i < sunk_triangles * 3ul; ++i) {
        if (sunk[i].sx < -0.01f || sunk[i].sx > 320.01f) {
            inside = 0;
        }
    }
    PCHECK(inside);

    /* Wholly outside: nothing. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 400.0f, 20.0f);
    vertex(&s, &p, 480.0f, 100.0f);
    vertex(&s, &p, 400.0f, 180.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);

    /* Behind the eye under a perspective projection: the near plane cuts
     * it, and no vertex reaches the sink with a w that is not positive. */
    scene(&s, &p);
    v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
    v9x_gl_state_load_identity(&s);
    v9x_gl_state_frustum(&s, -1.0, 1.0, -1.0, 1.0, 1.0, 100.0);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_vertex(&s, &p, -1.0f, -1.0f, -5.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 1.0f, -1.0f, -5.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 0.0f, 1.0f, 5.0f, 1.0f);    /* behind */
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles >= 1ul);
    inside = 1;
    for (i = 0ul; i < sunk_triangles * 3ul; ++i) {
        if (!(sunk[i].rhw > 0.0f) || sunk[i].sz < -0.001f ||
            sunk[i].sz > 1.001f) {
            inside = 0;
        }
    }
    PCHECK(inside);
    /* The two unclipped vertices are at z = -5, so rhw 1/5; the clipper
     * may emit the cut vertices first, so look rather than index. */
    inside = 0;
    for (i = 0ul; i < sunk_triangles * 3ul; ++i) {
        if (near_value(sunk[i].rhw, 0.2f)) {
            ++inside;
        }
    }
    PCHECK(inside >= 2);
}

static void test_depth_range_and_batches(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int i;

    /* Reversed depth range: the near plane (z = 1 in ortho object space,
     * ndc -1) maps to 1. */
    scene(&s, &p);
    v9x_gl_prim_depth_range(&s, &p, 1.0, 0.0);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_vertex(&s, &p, 10.0f, 10.0f, 1.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 50.0f, 10.0f, 1.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 10.0f, 50.0f, 1.0f, 1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(near_value(sunk[0].sz, 1.0f));

    /* 70 triangles: one full batch of 64 as it fills, the rest at End. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    for (i = 0u; i < 70u; ++i) {
        vertex(&s, &p, 10.0f, 10.0f);
        vertex(&s, &p, 50.0f, 10.0f);
        vertex(&s, &p, 10.0f, 50.0f);
    }
    PCHECK(sunk_batches == 1ul && sunk_triangles == 64ul);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_batches == 2ul && sunk_triangles == 70ul);
}

static void test_errors_and_abi_state(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE a;

    scene(&s, &p);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_prim_begin(&s, &p, 0x000Au);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_prim_end(&s, &p);
    v9x_gl_prim_shade_model(&s, &p, 0x1234u);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_prim_depth_func(&s, &p, 0x0208u);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_ONE, 0x0308u); /* SATURATE as dst */
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);

    /* The interface's state: GL's numbers mapped onto D3D's. */
    scene(&s, &p);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.depth_enable == 0ul && a.blend_enable == 0ul &&
           a.alpha_test_enable == 0ul);
    PCHECK(a.depth_func == 2ul);                /* LESS */
    PCHECK(a.write_mask == 7ul && a.depth_write == 1ul);
    PCHECK(a.scissor_right == 320ul && a.scissor_bottom == 200ul);
    v9x_gl_state_enable(&s, 0x0B71u, 1);        /* DEPTH_TEST */
    v9x_gl_prim_depth_func(&s, &p, V9X_GL_LEQUAL);
    v9x_gl_state_enable(&s, V9X_GL_BLEND, 1);
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA, V9X_GL_ONE_MINUS_SRC_ALPHA);
    v9x_gl_state_enable(&s, V9X_GL_ALPHA_TEST, 1);
    v9x_gl_prim_alpha_func(&s, &p, 0x0204u, 0.666f);    /* GREATER */
    v9x_gl_state_depth_mask(&s, 0);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.depth_enable == 1ul && a.depth_func == 4ul && a.depth_write == 0ul);
    PCHECK(a.blend_enable == 1ul && a.src_blend == 5ul && a.dst_blend == 6ul);
    PCHECK(a.alpha_test_enable == 1ul && a.alpha_func == 5ul &&
           a.alpha_ref == 170ul);
    /* No pixel format here has alpha bits, so the destination's alpha is
     * 1 (GL 1.1 4.3.2): DST_ALPHA is ONE, ONE_MINUS_DST_ALPHA is ZERO, and
     * SRC_ALPHA_SATURATE's min(As, 1 - Ad) is 0, ZERO for the colour. The
     * engines are never handed a factor that reads alpha the target does
     * not hold. Quake 3's GL_DST_COLOR / GL_ONE_MINUS_DST_ALPHA pass was
     * refused for it on the HD 4600 (GitHub issue 11). */
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA_SATURATE, V9X_GL_ZERO);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 1ul && a.dst_blend == 1ul);
    v9x_gl_prim_blend_func(&s, &p, 0x0306u /* DST_COLOR */,
                           0x0305u /* ONE_MINUS_DST_ALPHA */);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 9ul && a.dst_blend == 1ul);
    v9x_gl_prim_blend_func(&s, &p, 0x0304u /* DST_ALPHA */,
                           0x0304u /* DST_ALPHA */);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 2ul && a.dst_blend == 2ul);
    v9x_gl_prim_blend_func(&s, &p, 0x0305u /* ONE_MINUS_DST_ALPHA */,
                           V9X_GL_ONE);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 1ul && a.dst_blend == 2ul);
    /* The application's factors are kept as it set them: only what the
     * engine is handed changes. */
    PCHECK(p.blend_src == 0x0305u && p.blend_dst == V9X_GL_ONE);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* GL 1.4's colour factors on the other side (NV_blend_square), which
     * Minecraft 1.5.2's enchanted-item glint sets on a 1.1 context: taken
     * and handed on as D3D's, not refused (report V9X-XAWBKC, 175
     * INVALID_ENUMs on an HD 2500). */
    v9x_gl_prim_blend_func(&s, &p, 0x0300u /* SRC_COLOR */, V9X_GL_ONE);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 3ul && a.dst_blend == 2ul);
    v9x_gl_prim_blend_func(&s, &p, 0x0301u /* ONE_MINUS_SRC_COLOR */,
                           0x0306u /* DST_COLOR */);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 4ul && a.dst_blend == 9ul);
    v9x_gl_prim_blend_func(&s, &p, 0x0306u /* DST_COLOR */,
                           0x0307u /* ONE_MINUS_DST_COLOR */);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 9ul && a.dst_blend == 10ul);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
}

/*
 * The stencil as the interface takes it (docs\plans\stencil-buffers.md,
 * step 9): only with STENCIL_TEST on and a stencil buffer; the function in
 * D3D's numbers; GL 1.1's INCR and DECR saturate (4.1.4), so INCRSAT and
 * DECRSAT; the reference clamped and the masks cut to the buffer's bits.
 */
static void test_abi_stencil(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE a;

    scene(&s, &p);
    v9x_gl_state_enable(&s, 0x0B90u, 1);         /* STENCIL_TEST */
    v9x_gl_state_stencil_func(&s, 0x0202u, 1, 0xffffffffu);  /* EQUAL */
    v9x_gl_state_stencil_op(&s, V9X_GL_KEEP, V9X_GL_INCR, V9X_GL_REPLACE);

    /* No stencil buffer: off whatever the enable says. */
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.stencil_enable == 0ul && a.stencil_write_mask == 0ul);

    v9x_gl_state_stencil_bits(&s, 8ul);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.stencil_enable == 1ul);
    PCHECK(a.stencil_func == 3ul);              /* EQUAL */
    PCHECK(a.stencil_ref == 1ul);
    PCHECK(a.stencil_fail == V9X_R3D_ABI_STENCILOP_KEEP);
    PCHECK(a.stencil_zfail == V9X_R3D_ABI_STENCILOP_INCRSAT);
    PCHECK(a.stencil_pass == V9X_R3D_ABI_STENCILOP_REPLACE);
    PCHECK(a.stencil_mask == 0xfful && a.stencil_write_mask == 0xfful);

    v9x_gl_state_stencil_op(&s, V9X_GL_STENCIL_ZERO, V9X_GL_DECR,
                            V9X_GL_INVERT);
    v9x_gl_state_stencil_func(&s, V9X_GL_STENCIL_ALWAYS, 300, 0x0fu);
    v9x_gl_state_stencil_mask(&s, 0x1f0u);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.stencil_fail == V9X_R3D_ABI_STENCILOP_ZERO);
    PCHECK(a.stencil_zfail == V9X_R3D_ABI_STENCILOP_DECRSAT);
    PCHECK(a.stencil_pass == V9X_R3D_ABI_STENCILOP_INVERT);
    PCHECK(a.stencil_func == 8ul && a.stencil_ref == 0xfful);
    PCHECK(a.stencil_mask == 0x0ful && a.stencil_write_mask == 0xf0ul);
    v9x_gl_state_stencil_func(&s, V9X_GL_STENCIL_ALWAYS, -4, 0x0fu);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.stencil_ref == 0ul);

    /* Disabled: nothing tested and nothing written (4.1.4). */
    v9x_gl_state_enable(&s, 0x0B90u, 0);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.stencil_enable == 0ul && a.stencil_write_mask == 0ul);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
}

/*
 * Destination alpha (render ABI 10, docs\plans\opengl-doom3-arb-path.md
 * step 3): with eight alpha bits in the pixel format the destination's
 * alpha is stored, so DST_ALPHA, ONE_MINUS_DST_ALPHA and SRC_ALPHA_SATURATE
 * go to the engine as they are, and the colour mask's alpha is the write
 * mask's fourth bit. Doom 3's ARB path writes its bump term with
 * glColorMask(0, 0, 0, 1) and blends the diffuse pass with DST_ALPHA.
 */
static void test_abi_dest_alpha(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE a;

    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_BLEND, 1);

    /* No alpha bits: the factors read alpha as one, no alpha written. */
    v9x_gl_prim_blend_func(&s, &p, 0x0304u /* DST_ALPHA */,
                           0x0305u /* ONE_MINUS_DST_ALPHA */);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 2ul && a.dst_blend == 1ul);
    PCHECK(a.write_mask == V9X_R3D_ABI_WRITE_RGB);

    v9x_gl_state_alpha_bits(&s, 8ul);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 7ul && a.dst_blend == 8ul);
    PCHECK(a.write_mask ==
           (V9X_R3D_ABI_WRITE_RGB | V9X_R3D_ABI_WRITE_ALPHA));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA_SATURATE, V9X_GL_ONE);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.src_blend == 11ul && a.dst_blend == 2ul);

    /* The alpha-only pass, and alpha masked under RGB. */
    v9x_gl_state_color_mask(&s, 0, 0, 0, 1);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.write_mask == V9X_R3D_ABI_WRITE_ALPHA);
    v9x_gl_state_color_mask(&s, 1, 1, 1, 0);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.write_mask == V9X_R3D_ABI_WRITE_RGB);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
}

/* A float's sign bit, read through its bytes (-0.0 compares equal to 0). */
static int sign_set(float value)
{
    union {
        float f;
        v9x_u32 u;
    } bits;

    bits.f = value;
    return (bits.u & 0x80000000ul) != 0ul;
}

/*
 * Clipped vertices land inside the viewport and the depth range, with no
 * negative zero: Gen3's stream builder refuses both a coordinate past the
 * surface and any sign bit, and float error in the clip or the mapping can
 * produce either at an edge. Skewed perspective triangles through every
 * plane, several shapes, every emitted vertex checked.
 */
static void test_clipped_vertices_stay_inside(void)
{
    static const float far_x[6] = { -1000.0f, -333.3f, -0.001f, 700.1f,
                                    1234.5f, 320.0001f };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    v9x_u32 i;
    unsigned int shape;
    int bad = 0;

    for (shape = 0u; shape < 6u; ++shape) {
        scene(&s, &p);
        v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
        v9x_gl_state_load_identity(&s);
        v9x_gl_state_frustum(&s, -1.0, 1.0, -1.0, 1.0, 1.0, 10.0);
        v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
        v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
        v9x_gl_prim_vertex(&s, &p, far_x[shape] / 100.0f, -3.0f, -1.3f,
                           1.0f);
        v9x_gl_prim_vertex(&s, &p, 7.0f, -0.1f, -3.1f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, -0.2f, 9.0f, -2.7f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, -5.0f, -5.0f, -0.5f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, 5.0f, 5.0f, -30.0f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, 0.3f, 0.2f, -2.0f, 1.0f);
        v9x_gl_prim_end(&s, &p);
        for (i = 0ul; i < vsunk_count(); ++i) {
            const V9X_R3D_ABI_VERTEX *v = &sunk[i];

            if (sign_set(v->sx) || sign_set(v->sy) || sign_set(v->sz) ||
                v->sx > 320.0f || v->sy > 200.0f || v->sz > 1.0f ||
                !(v->rhw > 0.0f)) {
                ++bad;
            }
        }
    }
    PCHECK(bad == 0);
    PCHECK(sunk_triangles != 0ul);
}

/* Which batches may be merged: equal state and texture only. */
/*
 * The scissor box and the drawable as clip planes: a triangle covering the
 * whole 320x200 drawable comes out inside a scissor of x 100..200, y
 * 50..150 (GL window coordinates, y up; surface rows 50..150 too), the
 * interface's scissor is the whole surface - so an engine without one
 * draws it - and a viewport larger than the drawable is cut to the
 * drawable. A triangle outside the box draws nothing.
 */
static void test_scissor_clips_geometry(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE a;
    v9x_u32 i;
    int outside = 0;

    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 1);
    v9x_gl_state_scissor(&s, 100, 50, 100, 100);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, -50.0f, -50.0f);
    vertex(&s, &p, 700.0f, -50.0f);
    vertex(&s, &p, -50.0f, 450.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles != 0ul);
    for (i = 0ul; i < sunk_triangles * 3ul && i < 3ul * SINK_MAX; ++i) {
        if (sunk[i].sx < 99.999f || sunk[i].sx > 200.001f ||
            sunk[i].sy < 49.999f || sunk[i].sy > 150.001f) {
            outside = 1;
        }
    }
    PCHECK(!outside);
    v9x_gl_prim_abi_state(&s, &p, &a);
    PCHECK(a.scissor_left == 0ul && a.scissor_top == 0ul &&
           a.scissor_right == 320ul && a.scissor_bottom == 200ul);

    /* Entirely outside the box: nothing. */
    sunk_triangles = 0ul;
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 0.0f, 0.0f);
    vertex(&s, &p, 50.0f, 0.0f);
    vertex(&s, &p, 0.0f, 40.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);

    /* No scissor, a viewport past the drawable on every side. */
    scene(&s, &p);
    v9x_gl_state_viewport(&s, -100, -100, 520, 400);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, -10.0f, -10.0f);
    vertex(&s, &p, 330.0f, -10.0f);
    vertex(&s, &p, -10.0f, 210.0f);
    v9x_gl_prim_end(&s, &p);
    outside = 0;
    PCHECK(sunk_triangles != 0ul);
    for (i = 0ul; i < sunk_triangles * 3ul && i < 3ul * SINK_MAX; ++i) {
        if (sunk[i].sx < 0.0f || sunk[i].sx > 320.0f ||
            sunk[i].sy < 0.0f || sunk[i].sy > 200.0f) {
            outside = 1;
        }
    }
    PCHECK(!outside);
}

static void test_same_draw(void)
{
    static v9x_u16 texels_a[4];
    static v9x_u16 texels_b[4];
    V9X_R3D_ABI_LEVEL level_a;
    V9X_R3D_ABI_LEVEL level_a2;
    V9X_R3D_ABI_LEVEL level_b;
    V9X_R3D_ABI_TEXTURE ta;
    V9X_R3D_ABI_TEXTURE tb;
    V9X_R3D_ABI_STATE sa;
    V9X_R3D_ABI_STATE sb;
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int i;

    scene(&s, &p);
    v9x_gl_prim_abi_state(&s, &p, &sa);
    v9x_gl_prim_abi_state(&s, &p, &sb);
    for (i = 0u; i < sizeof(ta); ++i) {
        ((v9x_u8 *)&ta)[i] = 0u;
        ((v9x_u8 *)&tb)[i] = 0u;
    }
    /* Untextured, same state. */
    PCHECK(v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));

    /* Textured: the same images through two level arrays still match -
     * the batch's own copy of the description is a different array. */
    level_a.pixels = texels_a;
    level_a.width = 2ul;
    level_a.height = 2ul;
    level_a2 = level_a;
    level_b = level_a;
    level_b.pixels = texels_b;
    ta.storage = V9X_R3D_ABI_TEXTURE_CPU;
    ta.format = V9X_R3D_ABI_FORMAT_RGB565;
    ta.levels = &level_a;
    ta.level_count = 1ul;
    ta.min_filter = V9X_R3D_ABI_FILTER_LINEAR;
    ta.mag_filter = V9X_R3D_ABI_FILTER_LINEAR;
    ta.mip = V9X_R3D_ABI_MIP_NONE;
    ta.address = V9X_R3D_ABI_ADDRESS_WRAP;
    ta.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    tb = ta;
    tb.levels = &level_a2;
    PCHECK(v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));
    /* Another texture's images, a filter, an op: different draws. */
    tb.levels = &level_b;
    PCHECK(!v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));
    tb = ta;
    tb.min_filter = V9X_R3D_ABI_FILTER_NEAREST;
    PCHECK(!v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));
    tb = ta;
    tb.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    PCHECK(!v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));
    tb = ta;
    tb.storage = V9X_R3D_ABI_TEXTURE_NONE;
    PCHECK(!v9x_gl_prim_same_draw(&ta, &sa, &tb, &sb));
    /* A fragment state difference: blending on. */
    v9x_gl_state_enable(&s, V9X_GL_BLEND, 1);
    v9x_gl_prim_abi_state(&s, &p, &sb);
    PCHECK(!v9x_gl_prim_same_draw(&ta, &sa, &ta, &sb));
}

static void test_fragment_alpha_used(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    scene(&s, &p);
    PCHECK(!v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_state_enable(&s, V9X_GL_BLEND, 1);
    /* ONE/ZERO, and Quake's lightmap pair ZERO/SRC_COLOR, read no alpha. */
    PCHECK(!v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_ZERO, 0x0300u /* SRC_COLOR */);
    PCHECK(!v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_prim_blend_func(&s, &p, 0x0304u, 0x0305u);   /* DST_ALPHA pair */
    PCHECK(!v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA,
                           V9X_GL_ONE_MINUS_SRC_ALPHA);
    PCHECK(v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_ONE, V9X_GL_ONE_MINUS_SRC_ALPHA);
    PCHECK(v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_prim_blend_func(&s, &p, V9X_GL_SRC_ALPHA_SATURATE, V9X_GL_ONE);
    PCHECK(v9x_gl_prim_fragment_alpha_used(&s, &p));
    /* The factors are held while blending is off, and read nothing. */
    v9x_gl_state_enable(&s, V9X_GL_BLEND, 0);
    PCHECK(!v9x_gl_prim_fragment_alpha_used(&s, &p));
    v9x_gl_state_enable(&s, V9X_GL_ALPHA_TEST, 1);
    PCHECK(v9x_gl_prim_fragment_alpha_used(&s, &p));
}

/*
 * Quake 2 leaves GL_ALPHA_TEST on (GREATER 0.666) for opaque 565 walls and
 * untextured fills. There the alpha tested is the vertex alpha, or one for
 * REPLACE, and a test every vertex passes by a margin discards nothing - so
 * the batch may be sent without it to an engine whose alpha test reads only
 * texel alpha (the Mach64).
 */
static void test_alpha_test_that_cannot_fail(void)
{
    V9X_R3D_ABI_STATE state;
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_VERTEX v[3];
    unsigned int i;

    for (i = 0u; i < sizeof(state); ++i) {
        ((unsigned char *)&state)[i] = 0u;
    }
    for (i = 0u; i < sizeof(texture); ++i) {
        ((unsigned char *)&texture)[i] = 0u;
    }
    for (i = 0u; i < sizeof(v); ++i) {
        ((unsigned char *)v)[i] = 0u;
    }
    state.alpha_test_enable = 1ul;
    state.alpha_func = 5ul;             /* GREATER */
    state.alpha_ref = 170ul;            /* 0.666 */
    texture.storage = V9X_R3D_ABI_TEXTURE_NONE;
    v[0].color = v[1].color = v[2].color = 0xFFFFFFFFul;
    PCHECK(v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));

    /* One vertex at or below the reference can fail inside the triangle. */
    v[2].color = 0xAAFFFFFFul;
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    v[2].color = 0xABFFFFFFul;          /* 171: one above, no margin */
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    v[2].color = 0xC0FFFFFFul;
    PCHECK(v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));

    /* A 565 texture: REPLACE's alpha is one whatever the vertices. */
    texture.storage = V9X_R3D_ABI_TEXTURE_HW;
    texture.format = V9X_R3D_ABI_FORMAT_RGB565;
    texture.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    v[0].color = v[1].color = v[2].color = 0x00FFFFFFul;
    PCHECK(v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));

    /* Texel alpha is not the ICD's to predict. */
    texture.format = V9X_R3D_ABI_FORMAT_ARGB4444;
    texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));

    /* EQUAL holds only for one constant alpha. */
    texture.storage = V9X_R3D_ABI_TEXTURE_NONE;
    state.alpha_func = 3ul;
    state.alpha_ref = 255ul;
    v[0].color = v[1].color = v[2].color = 0xFFFFFFFFul;
    PCHECK(v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    v[1].color = 0xFEFFFFFFul;
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    state.alpha_func = 1ul;             /* NEVER */
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));
    state.alpha_test_enable = 0ul;
    PCHECK(!v9x_gl_prim_alpha_test_passes(&state, &texture, v, 3ul));

    /* With the test gone, a blend may still read the source alpha. */
    PCHECK(!v9x_gl_prim_blend_reads_alpha(&state));
    state.blend_enable = 1ul;
    state.src_blend = 1ul;              /* ZERO */
    state.dst_blend = 3ul;              /* SRCCOLOR: Quake 2's lightmaps */
    PCHECK(!v9x_gl_prim_blend_reads_alpha(&state));
    state.src_blend = 5ul;              /* SRCALPHA */
    state.dst_blend = 6ul;
    PCHECK(v9x_gl_prim_blend_reads_alpha(&state));
    state.blend_enable = 0ul;
    PCHECK(!v9x_gl_prim_blend_reads_alpha(&state));
}

/*
 * glBegin's per-primitive setup follows every input it is taken from when
 * that input changes between primitives of one context: the scissor box
 * and its enable, the viewport, the drawable and the depth range. From
 * 2026-10-01 the setup is kept while they are unchanged, which this holds
 * to recomputing them.
 */
static void begin_triangle(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    sunk_triangles = 0ul;
    v9x_gl_prim_begin(s, p, V9X_GL_TRIANGLES);
    vertex(s, p, 0.0f, 0.0f);
    vertex(s, p, 320.0f, 0.0f);
    vertex(s, p, 0.0f, 200.0f);
    v9x_gl_prim_end(s, p);
}

static int sunk_within(float left, float top, float right, float bottom)
{
    v9x_u32 i;

    if (sunk_triangles == 0ul) {
        return 0;
    }
    for (i = 0ul; i < vsunk_count(); ++i) {
        if (sunk[i].sx < left - 0.001f || sunk[i].sx > right + 0.001f ||
            sunk[i].sy < top - 0.001f || sunk[i].sy > bottom + 0.001f) {
            return 0;
        }
    }
    return 1;
}

static void test_begin_follows_state_changes(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    scene(&s, &p);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul && sunk_within(0.0f, 0.0f, 320.0f, 200.0f));
    PCHECK(near_value(sunk[1].sx, 320.0f));

    /* The scissor box, enabled and then moved. */
    v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 1);
    v9x_gl_state_scissor(&s, 100, 50, 100, 100);
    begin_triangle(&s, &p);
    PCHECK(sunk_within(100.0f, 50.0f, 200.0f, 150.0f));
    v9x_gl_state_scissor(&s, 0, 0, 50, 50);
    begin_triangle(&s, &p);
    PCHECK(sunk_within(0.0f, 150.0f, 50.0f, 200.0f));
    v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 0);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[1].sx, 320.0f));

    /* The viewport: object x 320 is the viewport's right edge. */
    v9x_gl_state_viewport(&s, 0, 0, 160, 100);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[1].sx, 160.0f));
    v9x_gl_state_viewport(&s, 0, 0, 320, 200);

    /* The depth range: z 0 maps to its midpoint. */
    v9x_gl_prim_depth_range(&s, &p, 0.0, 0.5);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[0].sz, 0.25f));
    v9x_gl_prim_depth_range(&s, &p, 0.0, 1.0);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[0].sz, 0.5f));

    /* The drawable: a smaller one cuts the same viewport. */
    v9x_gl_state_drawable(&s, 160ul, 100ul, V9X_GL_TARGET_RGB565, 1);
    begin_triangle(&s, &p);
    PCHECK(sunk_triangles != 0ul && sunk_within(0.0f, 0.0f, 160.0f, 100.0f));
}

/*
 * Every emitted byte, against the pipeline as it was before the 2026-10-01
 * vertex-path work (outcode-limited clipping, the inline inside test, the
 * vertex ring), which was to change no output. A fixed pseudo-random
 * stream of perspective vertices - many off screen, some behind the eye -
 * through every assembled mode, smooth and flat, culled and not, scissored
 * and not, with projective texture coordinates, hashed FNV-1a over each
 * sunk vertex. The golden values were taken from 1366659's pipeline.
 */
static v9x_u32 golden_hash;
static v9x_u32 golden_vertices;
static v9x_u32 golden_seed;
static v9x_u32 golden_counts[V9X_GL_PRIM_PROF_DWORDS];

static int golden_sink(void *user, const V9X_R3D_ABI_VERTEX *vertices,
                       const GLfloat *texcoords1, v9x_u32 triangle_count)
{
    const unsigned char *bytes = (const unsigned char *)vertices;
    v9x_u32 count = triangle_count * 3ul * (v9x_u32)sizeof(*vertices);
    v9x_u32 i;

    (void)user;
    (void)texcoords1;
    for (i = 0ul; i < count; ++i) {
        golden_hash = (golden_hash ^ bytes[i]) * 16777619ul;
    }
    golden_vertices += triangle_count * 3ul;
    return 1;
}

/* -range..range from a 32-bit LCG. */
static float golden_random(float range)
{
    golden_seed = golden_seed * 1664525ul + 1013904223ul;
    return ((float)(golden_seed >> 8) / 8388608.0f - 1.0f) * range;
}

static void test_pipeline_output_unchanged(void)
{
    static const GLenum modes[6] = {
        V9X_GL_TRIANGLES, V9X_GL_TRIANGLE_STRIP, V9X_GL_TRIANGLE_FAN,
        V9X_GL_QUADS, V9X_GL_QUAD_STRIP, V9X_GL_POLYGON
    };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int pass;
    unsigned int prim;
    unsigned int k;

    golden_hash = 2166136261ul;
    golden_vertices = 0ul;
    golden_seed = 12345ul;
    for (k = 0u; k < V9X_GL_PRIM_PROF_DWORDS; ++k) {
        golden_counts[k] = 0ul;
    }
    for (pass = 0u; pass < 8u; ++pass) {
        v9x_gl_state_init(&s);
        v9x_gl_state_drawable(&s, 320ul, 200ul, V9X_GL_TARGET_RGB565, 1);
        v9x_gl_pipeline_init(&p);
        v9x_gl_pipeline_sink(&p, golden_sink, 0);
        p.profile = golden_counts;
        v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
        v9x_gl_state_frustum(&s, -1.0, 1.0, -0.625, 0.625, 1.0, 400.0);
        v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
        v9x_gl_state_translate(&s, 0.0f, 0.0f, -60.0f);
        v9x_gl_state_rotate(&s, 17.0f + 11.0f * (GLfloat)pass, 0.3f, 1.0f,
                            0.2f);
        if ((pass & 1u) != 0u) {
            v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
        }
        if ((pass & 2u) != 0u) {
            v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
        }
        if ((pass & 4u) != 0u) {
            v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 1);
            v9x_gl_state_scissor(&s, 40, 30, 200, 120);
        }
        for (prim = 0u; prim < 60u; ++prim) {
            unsigned int count = 3u + (unsigned int)(golden_seed % 7u);
            /* Alternately on screen and spread past every plane. */
            float spread = (prim & 1u) != 0u ? 1.0f : 0.15f;

            v9x_gl_prim_begin(&s, &p, modes[prim % 6u]);
            for (k = 0u; k < count; ++k) {
                v9x_gl_prim_color(&p, 0.5f + golden_random(0.5f),
                                  0.5f + golden_random(0.5f),
                                  0.5f + golden_random(0.5f), 1.0f);
                v9x_gl_prim_texcoord(&p, golden_random(4.0f),
                                     golden_random(4.0f), 0.0f,
                                     (k & 3u) == 3u ? 2.0f : 1.0f);
                v9x_gl_prim_vertex(&s, &p, golden_random(90.0f * spread),
                                   golden_random(60.0f * spread),
                                   golden_random(80.0f * spread), 1.0f);
            }
            v9x_gl_prim_end(&s, &p);
        }
        v9x_gl_prim_flush(&p);
    }
    printf("golden pipeline hash 0x%08lx over %lu vertices; fast %lu "
           "clipped %lu culled %lu\n", golden_hash, golden_vertices,
           golden_counts[V9X_GL_PRIM_PROF_FAST],
           golden_counts[V9X_GL_PRIM_PROF_CLIPPED],
           golden_counts[V9X_GL_PRIM_PROF_CULLED]);
    PCHECK(golden_hash == 0x0ed372e9ul && golden_vertices == 5763ul);
    /* The stream reaches every path it is meant to hold steady. */
    PCHECK(golden_counts[V9X_GL_PRIM_PROF_FAST] > 100ul);
    PCHECK(golden_counts[V9X_GL_PRIM_PROF_CLIPPED] > 100ul);
    PCHECK(golden_counts[V9X_GL_PRIM_PROF_CULLED] > 100ul);
}

/*
 * GL_SGIS_multitexture's second coordinate: carried beside the vertex, in
 * the vertex's order, through the fast path and the clipper, and not
 * touching a byte of the 32-byte vertices. A run of the golden stream with
 * q = 1 and a unit-1 coordinate that is an affine function of unit 0's -
 * (2s + 1, t - 3) - must sink the same vertices as the same run with one
 * unit, and every vertex's unit-1 coordinate must be that function of its
 * emitted tu/tv, because clipping interpolates both linearly.
 */
static v9x_u32 pair_hash;
static v9x_u32 pair_vertices;
static v9x_u32 pair_tex1_batches;
static v9x_u32 pair_tex1_wrong;

static int pair_sink(void *user, const V9X_R3D_ABI_VERTEX *vertices,
                     const GLfloat *texcoords1, v9x_u32 triangle_count)
{
    const unsigned char *bytes = (const unsigned char *)vertices;
    v9x_u32 count = triangle_count * 3ul * (v9x_u32)sizeof(*vertices);
    v9x_u32 i;

    (void)user;
    for (i = 0ul; i < count; ++i) {
        pair_hash = (pair_hash ^ bytes[i]) * 16777619ul;
    }
    if (texcoords1 != 0) {
        ++pair_tex1_batches;
        for (i = 0ul; i < triangle_count * 3ul; ++i) {
            float s1 = 2.0f * vertices[i].tu + 1.0f;
            float t1 = vertices[i].tv - 3.0f;
            float ds = texcoords1[i * 2ul] - s1;
            float dt = texcoords1[i * 2ul + 1ul] - t1;

            if (ds > 0.001f || ds < -0.001f || dt > 0.001f || dt < -0.001f) {
                ++pair_tex1_wrong;
            }
        }
    }
    pair_vertices += triangle_count * 3ul;
    return 1;
}

static void pair_run(v9x_u32 units)
{
    static const GLenum modes[6] = {
        V9X_GL_TRIANGLES, V9X_GL_TRIANGLE_STRIP, V9X_GL_TRIANGLE_FAN,
        V9X_GL_QUADS, V9X_GL_QUAD_STRIP, V9X_GL_POLYGON
    };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int pass;
    unsigned int prim;
    unsigned int k;

    pair_hash = 2166136261ul;
    pair_vertices = 0ul;
    pair_tex1_batches = 0ul;
    pair_tex1_wrong = 0ul;
    golden_seed = 12345ul;
    for (pass = 0u; pass < 8u; ++pass) {
        v9x_gl_state_init(&s);
        v9x_gl_state_drawable(&s, 320ul, 200ul, V9X_GL_TARGET_RGB565, 1);
        v9x_gl_pipeline_init(&p);
        v9x_gl_pipeline_sink(&p, pair_sink, 0);
        v9x_gl_pipeline_units(&p, units);
        v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
        v9x_gl_state_frustum(&s, -1.0, 1.0, -0.625, 0.625, 1.0, 400.0);
        v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
        v9x_gl_state_translate(&s, 0.0f, 0.0f, -60.0f);
        v9x_gl_state_rotate(&s, 17.0f + 11.0f * (GLfloat)pass, 0.3f, 1.0f,
                            0.2f);
        if ((pass & 1u) != 0u) {
            v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
        }
        if ((pass & 2u) != 0u) {
            v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
        }
        if ((pass & 4u) != 0u) {
            v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 1);
            v9x_gl_state_scissor(&s, 40, 30, 200, 120);
        }
        for (prim = 0u; prim < 60u; ++prim) {
            unsigned int count = 3u + (unsigned int)(golden_seed % 7u);
            float spread = (prim & 1u) != 0u ? 1.0f : 0.15f;

            v9x_gl_prim_begin(&s, &p, modes[prim % 6u]);
            for (k = 0u; k < count; ++k) {
                GLfloat ts;
                GLfloat tt;

                v9x_gl_prim_color(&p, 0.5f + golden_random(0.5f),
                                  0.5f + golden_random(0.5f),
                                  0.5f + golden_random(0.5f), 1.0f);
                ts = golden_random(4.0f);
                tt = golden_random(4.0f);
                v9x_gl_prim_texcoord(&p, ts, tt, 0.0f, 1.0f);
                v9x_gl_prim_texcoord1(&p, 2.0f * ts + 1.0f, tt - 3.0f);
                v9x_gl_prim_vertex(&s, &p, golden_random(90.0f * spread),
                                   golden_random(60.0f * spread),
                                   golden_random(80.0f * spread), 1.0f);
            }
            v9x_gl_prim_end(&s, &p);
        }
        v9x_gl_prim_flush(&p);
    }
}

static void test_second_texture_coordinate(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    v9x_u32 one_hash;
    v9x_u32 one_vertices;
    v9x_u32 i;

    pair_run(1ul);
    one_hash = pair_hash;
    one_vertices = pair_vertices;
    PCHECK(pair_tex1_batches == 0ul && one_vertices > 1000ul);
    pair_run(2ul);
    PCHECK(pair_hash == one_hash && pair_vertices == one_vertices);
    PCHECK(pair_tex1_batches != 0ul && pair_tex1_wrong == 0ul);

    /* A triangle half off the left edge: the cut vertices' unit-1
     * coordinates are the edge's interpolation, (x + 160) / 320 in s and
     * y / 100 in window t, as for any attribute under an ortho view. */
    scene(&s, &p);
    v9x_gl_pipeline_units(&p, 2ul);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_texcoord1(&p, 0.0f, 0.0f);
    vertex(&s, &p, -160.0f, 0.0f);
    v9x_gl_prim_texcoord1(&p, 1.0f, 0.0f);
    vertex(&s, &p, 160.0f, 0.0f);
    v9x_gl_prim_texcoord1(&p, 0.0f, 1.0f);
    vertex(&s, &p, -160.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles >= 1ul && sunk_tex1_batches == sunk_batches);
    for (i = 0ul; i < vsunk_count(); ++i) {
        PCHECK(near_value(sunk_tex1[i * 2ul], (sunk[i].sx + 160.0f) / 320.0f));
        PCHECK(near_value(sunk_tex1[i * 2ul + 1ul],
                          (200.0f - sunk[i].sy) / 100.0f));
    }

    /* Inside: the three as given, in order. */
    scene(&s, &p);
    v9x_gl_pipeline_units(&p, 2ul);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_texcoord1(&p, 0.25f, 0.5f);
    vertex(&s, &p, 10.0f, 10.0f);
    v9x_gl_prim_texcoord1(&p, 0.75f, 0.5f);
    vertex(&s, &p, 50.0f, 10.0f);
    v9x_gl_prim_texcoord1(&p, 0.25f, 1.5f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul && sunk_tex1_batches == 1ul);
    PCHECK(sunk_tex1[0] == 0.25f && sunk_tex1[1] == 0.5f &&
           sunk_tex1[2] == 0.75f && sunk_tex1[3] == 0.5f &&
           sunk_tex1[4] == 0.25f && sunk_tex1[5] == 1.5f);

    /* One unit sends none. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 50.0f, 10.0f);
    vertex(&s, &p, 10.0f, 50.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul && sunk_tex1_batches == 0ul);
}

/*
 * glPolygonOffset (GL 1.1 3.5.5): with POLYGON_OFFSET_FILL, every window
 * depth of a triangle moves by factor * m + units * r, m the larger of
 * |dz/dx| and |dz/dy| in window coordinates and r one step of the 16-bit
 * depth buffer, clamped to [0, 1]. Under this scene's ortho a vertex at
 * object z has window depth 0.5 - z / 2.
 */
#define V9X_GL_POLYGON_OFFSET_FILL_CAP 0x8037u

static void offset_triangle(V9X_GL_STATE *s, V9X_GL_PIPELINE *p, float x0,
                            float z1)
{
    v9x_gl_prim_begin(s, p, V9X_GL_TRIANGLES);
    v9x_gl_prim_vertex(s, p, x0, 0.0f, 0.0f, 1.0f);
    v9x_gl_prim_vertex(s, p, x0 + 100.0f, 0.0f, z1, 1.0f);
    v9x_gl_prim_vertex(s, p, x0, 100.0f, 0.0f, 1.0f);
    v9x_gl_prim_end(s, p);
}

static void test_polygon_offset(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    const float step = 1.0f / 65535.0f;
    v9x_u32 i;

    /* Off: the depths as they are, whatever the offset says. */
    scene(&s, &p);
    v9x_gl_prim_polygon_offset(&s, &p, 2.0f, 8.0f);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(p.offset_factor == 2.0f && p.offset_units == 8.0f);
    offset_triangle(&s, &p, 10.0f, 0.5f);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[0].sz, 0.5f) &&
           near_value(sunk[1].sz, 0.25f) && near_value(sunk[2].sz, 0.5f));

    /* The slope: z falls 0.25 over 100 pixels, so m is 0.0025 and a
     * factor of two moves every corner by 0.005. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL_CAP, 1);
    v9x_gl_prim_polygon_offset(&s, &p, 2.0f, 0.0f);
    offset_triangle(&s, &p, 10.0f, 0.5f);
    PCHECK(sunk_triangles == 1ul && near_value(sunk[0].sz, 0.505f) &&
           near_value(sunk[1].sz, 0.255f) && near_value(sunk[2].sz, 0.505f));

    /* Units on a level triangle: four depth steps nearer, exactly. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL_CAP, 1);
    v9x_gl_prim_polygon_offset(&s, &p, 0.0f, -4.0f);
    offset_triangle(&s, &p, 10.0f, 0.0f);
    for (i = 0ul; i < 3ul; ++i) {
        float d = sunk[i].sz - (0.5f - 4.0f * step);

        PCHECK(d < 0.0000005f && d > -0.0000005f);
    }

    /* The same through the clipper: a triangle half off the left edge is
     * offset in every piece. */
    sunk_triangles = 0ul;
    offset_triangle(&s, &p, -50.0f, 0.0f);
    PCHECK(sunk_triangles >= 1ul);
    for (i = 0ul; i < vsunk_count(); ++i) {
        float d = sunk[i].sz - (0.5f - 4.0f * step);

        PCHECK(d < 0.0000005f && d > -0.0000005f);
    }

    /* A 24-bit depth buffer's step is 1 / (2^24 - 1); a 32-bit one's
     * is the same, since the vertex carries depth as a float, whose 24-bit
     * mantissa cannot resolve finer steps near 1. */
    scene(&s, &p);
    v9x_gl_state_depth_bits(&s, 24ul);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL_CAP, 1);
    v9x_gl_prim_polygon_offset(&s, &p, 0.0f, -64.0f);
    offset_triangle(&s, &p, 10.0f, 0.0f);
    for (i = 0ul; i < 3ul; ++i) {
        float d = sunk[i].sz - (0.5f - 64.0f / 16777215.0f);

        PCHECK(d < 0.0000001f && d > -0.0000001f);
    }
    scene(&s, &p);
    v9x_gl_state_depth_bits(&s, 32ul);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL_CAP, 1);
    v9x_gl_prim_polygon_offset(&s, &p, 0.0f, -64.0f);
    offset_triangle(&s, &p, 10.0f, 0.0f);
    for (i = 0ul; i < 3ul; ++i) {
        float d = sunk[i].sz - (0.5f - 64.0f / 16777215.0f);

        PCHECK(d < 0.0000001f && d > -0.0000001f);
    }

    /* Clamped to the depth range's ends, the low end as +0.0 (Gen3's
     * stream builder refuses a sign bit). */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL_CAP, 1);
    v9x_gl_prim_polygon_offset(&s, &p, 0.0f, -100000.0f);
    offset_triangle(&s, &p, 10.0f, 0.0f);
    {
        union { float f; v9x_u32 u; } bits;

        bits.f = sunk[0].sz;
        PCHECK(bits.u == 0ul);
    }
    v9x_gl_prim_polygon_offset(&s, &p, 0.0f, 100000.0f);
    sunk_triangles = 0ul;
    offset_triangle(&s, &p, 10.0f, 0.0f);
    PCHECK(sunk[1].sz == 1.0f);

    /* Inside Begin/End it is INVALID_OPERATION and changes nothing. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_polygon_offset(&s, &p, 1.0f, 1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    PCHECK(p.offset_factor == 0.0f && p.offset_units == 0.0f);
}

static void fog_vertex(V9X_GL_STATE *s, V9X_GL_PIPELINE *p, float x,
                       float y, float z)
{
    v9x_gl_prim_vertex(s, p, x, y, z, 1.0f);
}

/* One triangle whose corners are at eye distances 0.25, 0 and 0.75: the
 * scene's modelview is the identity, so c = |z|. */
static void fog_triangle(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    v9x_gl_prim_begin(s, p, V9X_GL_TRIANGLES);
    fog_vertex(s, p, 10.0f, 10.0f, -0.25f);
    fog_vertex(s, p, 100.0f, 10.0f, 0.0f);
    fog_vertex(s, p, 10.0f, 100.0f, -0.75f);
    v9x_gl_prim_end(s, p);
}

static v9x_u32 fog_of(v9x_u32 vertex)
{
    return sunk[vertex].specular >> 24;
}

static void test_fog(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE abi;
    GLfloat value[4];
    v9x_u32 i;

    /* Table 6.8's initial values. */
    scene(&s, &p);
    PCHECK(p.fog_mode == V9X_GL_EXP && p.fog_density == 1.0f &&
           p.fog_start == 0.0f && p.fog_end == 1.0f &&
           p.fog_index == 0.0f);
    PCHECK(p.fog_color[0] == 0.0f && p.fog_color[1] == 0.0f &&
           p.fog_color[2] == 0.0f && p.fog_color[3] == 0.0f);

    /* Disabled: every vertex unfogged and the draw says so, whatever the
     * fog state. */
    value[0] = 4.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_DENSITY, value, 0);
    fog_triangle(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(fog_of(0) == 255ul && fog_of(1) == 255ul && fog_of(2) == 255ul);
    v9x_gl_prim_abi_state(&s, &p, &abi);
    PCHECK(abi.fog_enable == 0ul);

    /* LINEAR from 0 to 1: f = 1 - c, so 0.75, 1 and 0.25. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_FOG, 1);
    value[0] = (GLfloat)V9X_GL_LINEAR;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 0);
    PCHECK(p.fog_mode == V9X_GL_LINEAR);
    fog_triangle(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(fog_of(0) == 191ul && fog_of(1) == 255ul && fog_of(2) == 64ul);
    /* Fog is not shaded: the colour stays as it was. */
    PCHECK(sunk[0].color == 0xfffffffful);

    /* EXP with density 2: e^-0.5 and e^-1.5. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_FOG, 1);
    value[0] = 2.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_DENSITY, value, 0);
    fog_triangle(&s, &p);
    PCHECK(fog_of(0) == 155ul && fog_of(1) == 255ul && fog_of(2) == 57ul);

    /* EXP2 with density 2: e^-0.25 and e^-2.25. */
    value[0] = (GLfloat)V9X_GL_EXP2;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 1);
    sunk_triangles = 0ul;
    fog_triangle(&s, &p);
    PCHECK(fog_of(0) == 199ul && fog_of(1) == 255ul && fog_of(2) == 27ul);

    /* The factor itself, clamped to [0, 1]: LINEAR outside its range, a
     * start equal to the end, and EXP far away. */
    value[0] = (GLfloat)V9X_GL_LINEAR;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 0);
    value[0] = 10.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_START, value, 0);
    value[0] = 20.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_END, value, 0);
    PCHECK(v9x_gl_prim_fog_factor(&p, 5.0f) == 1.0f);
    PCHECK(near_value(v9x_gl_prim_fog_factor(&p, 15.0f), 0.5f));
    PCHECK(v9x_gl_prim_fog_factor(&p, 25.0f) == 0.0f);
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_START, value, 0);
    PCHECK(v9x_gl_prim_fog_factor(&p, 25.0f) == 1.0f);
    value[0] = (GLfloat)V9X_GL_EXP;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 0);
    value[0] = 1.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_DENSITY, value, 0);
    PCHECK(near_value(v9x_gl_prim_fog_factor(&p, 1.0f), 0.367879f));
    PCHECK(near_value(v9x_gl_prim_fog_factor(&p, 7.0f), 0.000912f));
    PCHECK(v9x_gl_prim_fog_factor(&p, 1000.0f) == 0.0f);
    value[0] = 0.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_DENSITY, value, 0);
    PCHECK(v9x_gl_prim_fog_factor(&p, 1000.0f) == 1.0f);

    /* A clipped vertex is fogged at its own distance: the triangle runs
     * from c = 0 at x = -100 to c = 0.8 at x = 100, so the corners the
     * left edge makes are at c = 0.4. LINEAR 0..2 gives 0.8 there and
     * 0.6 at the right. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_FOG, 1);
    value[0] = (GLfloat)V9X_GL_LINEAR;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 0);
    value[0] = 2.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_END, value, 0);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    fog_vertex(&s, &p, -100.0f, 10.0f, 0.0f);
    fog_vertex(&s, &p, 100.0f, 10.0f, -0.8f);
    fog_vertex(&s, &p, 100.0f, 100.0f, -0.8f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles >= 1ul);
    for (i = 0ul; i < vsunk_count(); ++i) {
        if (near_value(sunk[i].sx, 0.0f)) {
            PCHECK(fog_of(i) == 204ul);
        } else {
            PCHECK(fog_of(i) == 153ul);
        }
    }

    /* The draw carries the enable and the colour, clamped when given. */
    value[0] = 1.0f;
    value[1] = 0.5f;
    value[2] = -1.0f;
    value[3] = 2.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_COLOR, value, 1);
    PCHECK(p.fog_color[0] == 1.0f && p.fog_color[1] == 0.5f &&
           p.fog_color[2] == 0.0f && p.fog_color[3] == 1.0f);
    v9x_gl_prim_abi_state(&s, &p, &abi);
    PCHECK(abi.fog_enable == 1ul && abi.fog_color == 0x00ff8000ul);

    /* Errors, each changing nothing: a colour through a scalar form, an
     * unknown name or mode, a negative density, inside Begin/End. */
    scene(&s, &p);
    value[0] = 1.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_COLOR, value, 0);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    PCHECK(p.fog_color[0] == 0.0f);
    v9x_gl_prim_fog(&s, &p, 0x0B67u, value, 1);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    value[0] = (GLfloat)V9X_GL_FLAT;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, value, 0);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    PCHECK(p.fog_mode == V9X_GL_EXP);
    value[0] = -0.5f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_DENSITY, value, 0);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    PCHECK(p.fog_density == 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    value[0] = 5.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_END, value, 0);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    PCHECK(p.fog_end == 1.0f);

    /* The index is held; negative start and end are legal. */
    value[0] = 3.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_INDEX, value, 0);
    value[0] = -2.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_START, value, 0);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(p.fog_index == 3.0f && p.fog_start == -2.0f);
}

static void test_rect_edge_flag_and_index(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    v9x_u32 i;

    /* (10,10)-(50,40): a counter-clockwise quad as two triangles, every
     * corner one of the four. */
    scene(&s, &p);
    v9x_gl_prim_rect(&s, &p, 10.0f, 10.0f, 50.0f, 40.0f);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(sunk_triangles == 2ul && !s.in_begin);
    for (i = 0ul; i < 6ul; ++i) {
        PCHECK((near_value(sunk[i].sx, 10.0f) ||
                near_value(sunk[i].sx, 50.0f)) &&
               (near_value(sunk[i].sy, 190.0f) ||
                near_value(sunk[i].sy, 160.0f)));
    }
    PCHECK(near_value(sunk[0].sx, 10.0f) && near_value(sunk[0].sy, 190.0f));
    PCHECK(near_value(sunk[1].sx, 50.0f) && near_value(sunk[1].sy, 190.0f));

    /* Front-facing: culling the back leaves it, culling the front takes
     * it; reversed corners make it a back face. */
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    sunk_triangles = 0ul;
    v9x_gl_prim_rect(&s, &p, 10.0f, 10.0f, 50.0f, 40.0f);
    PCHECK(sunk_triangles == 2ul);
    sunk_triangles = 0ul;
    v9x_gl_prim_rect(&s, &p, 50.0f, 10.0f, 10.0f, 40.0f);
    PCHECK(sunk_triangles == 0ul);

    /* Inside Begin/End: an error, and the primitive being built gets no
     * vertices from it. */
    scene(&s, &p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 0.0f, 0.0f);
    v9x_gl_prim_rect(&s, &p, 10.0f, 10.0f, 50.0f, 40.0f);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    PCHECK(s.in_begin && p.count == 1ul);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 0ul);

    /* The edge flag and index: TRUE and 1, then what was set, legal
     * inside Begin/End. */
    scene(&s, &p);
    PCHECK(p.edge_flag == 1u && p.index == 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_edge_flag(&p, 0u);
    v9x_gl_prim_index(&p, 7.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(p.edge_flag == 0u && p.index == 7.0f);
}

/*
 * Texgen in the pipeline (gl_texgen.c): with TEXTURE_GEN_S on and an
 * object plane s = x / 320, each emitted vertex carries its own s, T keeps
 * the current coordinate, and the current coordinate is unchanged after
 * the primitive. Enabling texgen after Begin does not reach that
 * primitive (the mask is read at Begin).
 */
static void test_texgen_in_pipeline(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    GLfloat plane[4] = { 1.0f / 320.0f, 0.0f, 0.0f, 0.0f };
    GLfloat mode = (GLfloat)V9X_GL_OBJECT_LINEAR;

    scene(&s, &p);
    v9x_gl_texgen_set(&s, &p.texgen, V9X_GL_S, V9X_GL_TEXTURE_GEN_MODE,
                      &mode, v9x_gl_matrix_top(&s.matrices,
                                               V9X_GL_MODELVIEW));
    v9x_gl_texgen_set(&s, &p.texgen, V9X_GL_S, V9X_GL_OBJECT_PLANE, plane,
                      v9x_gl_matrix_top(&s.matrices, V9X_GL_MODELVIEW));
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_GEN_S, 1);
    v9x_gl_prim_texcoord(&p, 0.25f, 0.75f, 0.0f, 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 0.0f, 0.0f);
    vertex(&s, &p, 320.0f, 0.0f);
    vertex(&s, &p, 160.0f, 200.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(near_value(sunk[0].tu, 0.0f) && near_value(sunk[0].tv, 0.75f));
    PCHECK(near_value(sunk[1].tu, 1.0f) && near_value(sunk[1].tv, 0.75f));
    PCHECK(near_value(sunk[2].tu, 0.5f) && near_value(sunk[2].tv, 0.75f));
    PCHECK(p.tex[0] == 0.25f && p.tex[1] == 0.75f);

    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_GEN_S, 0);
    sunk_triangles = 0ul;
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 0.0f, 0.0f);
    vertex(&s, &p, 320.0f, 0.0f);
    vertex(&s, &p, 160.0f, 200.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(near_value(sunk[1].tu, 0.25f));
}

/* A depth-tested, depth-writing opaque draw, Quake's world. */
static void split_state(V9X_R3D_ABI_STATE *state)
{
    unsigned int i;

    for (i = 0u; i < sizeof(*state); ++i) {
        ((unsigned char *)state)[i] = 0u;
    }
    state->depth_enable = 1ul;
    state->depth_write = 1ul;
    state->depth_func = 4ul;            /* LESSEQUAL */
    state->src_blend = 2ul;
    state->dst_blend = 1ul;
    state->alpha_func = 8ul;
    state->write_mask = V9X_R3D_ABI_WRITE_RGB;
    state->scissor_right = 640ul;
    state->scissor_bottom = 480ul;
}

static void split_texture(V9X_R3D_ABI_TEXTURE *texture, v9x_u32 color_op,
                          v9x_u32 alpha_op)
{
    unsigned int i;

    for (i = 0u; i < sizeof(*texture); ++i) {
        ((unsigned char *)texture)[i] = 0u;
    }
    texture->storage = V9X_R3D_ABI_TEXTURE_HW;
    texture->format = V9X_R3D_ABI_FORMAT_ARGB4444;
    texture->color_op = color_op;
    texture->alpha_op = alpha_op;
}

static void test_split_into_passes(void)
{
    V9X_R3D_ABI_STATE state;
    V9X_R3D_ABI_TEXTURE texture1;
    V9X_GL_SPLIT_PASS passes[V9X_GL_SPLIT_PASSES_MAX];
    unsigned int i;

    /* MODULATE: pass 0 as it stands, then Cd * Ct over the same pixels,
     * EQUAL against the depth pass 0 wrote, writing none. */
    split_state(&state);
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_MODULATE,
                  V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[0].unit == 0ul && passes[0].env_colour == 0ul);
    PCHECK(passes[0].state.depth_func == 4ul &&
           passes[0].state.depth_write == 1ul &&
           passes[0].state.blend_enable == 0ul);
    PCHECK(passes[1].unit == 1ul && passes[1].env_colour == 0ul);
    PCHECK(passes[1].color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
           passes[1].alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    PCHECK(passes[1].state.blend_enable == 1ul &&
           passes[1].state.src_blend == 9ul &&
           passes[1].state.dst_blend == 1ul);
    PCHECK(passes[1].state.depth_enable == 1ul &&
           passes[1].state.depth_func == 3ul &&
           passes[1].state.depth_write == 0ul);
    PCHECK(passes[1].state.write_mask == V9X_R3D_ABI_WRITE_RGB &&
           passes[1].state.scissor_right == 640ul);

    /* REPLACE: Ct, unblended. */
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_REPLACE,
                  V9X_R3D_ABI_ALPHAOP_REPLACE);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[1].state.blend_enable == 0ul &&
           passes[1].color_op == V9X_R3D_ABI_COLOROP_REPLACE);

    /* DECAL by texel alpha: the texel's alpha weighs it over Cd. */
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_DECALALPHA,
                  V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[1].color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
           passes[1].alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    PCHECK(passes[1].state.blend_enable == 1ul &&
           passes[1].state.src_blend == 5ul &&
           passes[1].state.dst_blend == 6ul);

    /* BLEND: Cd(1-Ct), then Cc Ct added, the vertex colour Cc. */
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_BLEND,
                  V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    texture1.env_color = 0x000000FFul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 3ul);
    PCHECK(passes[1].color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
           passes[1].state.src_blend == 1ul &&
           passes[1].state.dst_blend == 4ul && passes[1].env_colour == 0ul);
    PCHECK(passes[2].unit == 1ul &&
           passes[2].color_op == V9X_R3D_ABI_COLOROP_MODULATE &&
           passes[2].env_colour == 1ul &&
           passes[2].state.src_blend == 2ul &&
           passes[2].state.dst_blend == 2ul);
    for (i = 1u; i < 3u; ++i) {
        PCHECK(passes[i].state.depth_func == 3ul &&
               passes[i].state.depth_write == 0ul &&
               passes[i].state.alpha_test_enable == 0ul);
    }
    /* BLEND with GL's default black environment adds nothing: QuakeWorld's
     * lightmaps (unit 1 BLEND, colour never set) are Cd(1-Ct) alone. The
     * environment's alpha is not part of the packed RGB. */
    texture1.env_color = 0ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[1].state.src_blend == 1ul &&
           passes[1].state.dst_blend == 4ul);
    texture1.env_color = 0x000000FFul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 3ul);

    /* Without depth writes the later passes repeat pass 0's test against
     * the buffer pass 0 left alone; without depth, none. */
    state.depth_write = 0ul;
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_MODULATE,
                  V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[1].state.depth_func == 4ul &&
           passes[1].state.depth_write == 0ul);
    state.depth_enable = 0ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[1].state.depth_enable == 0ul);

    /* The application's own blend needs the blender the passes use. */
    split_state(&state);
    state.blend_enable = 1ul;
    state.src_blend = 5ul;
    state.dst_blend = 6ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);

    /* Fog applies to the two units' combined colour, which no pass
     * holds. */
    split_state(&state);
    state.fog_enable = 1ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);

    /* An alpha test: kept on pass 0 only, which needs depth writes to
     * confine the rest to what it kept, and unit 1 must not change the
     * alpha it tests. */
    split_state(&state);
    state.alpha_test_enable = 1ul;
    state.alpha_func = 5ul;
    state.alpha_ref = 128ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 2ul);
    PCHECK(passes[0].state.alpha_test_enable == 1ul &&
           passes[1].state.alpha_test_enable == 0ul);
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_MODULATE,
                  V9X_R3D_ABI_ALPHAOP_MODULATE);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);
    split_texture(&texture1, V9X_R3D_ABI_COLOROP_MODULATE,
                  V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    state.depth_write = 0ul;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);

    /* No second texture, or an unknown combine: nothing to split. */
    split_state(&state);
    split_texture(&texture1, 9ul, V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);
    texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
    texture1.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    PCHECK(v9x_gl_prim_split(&state, &texture1, passes) == 0ul);
}

/* ---- Hardware T&L capture (docs\plans\hardware-tnl.md, step 3) ------ */

static V9X_R3D_ABI_VERTEX tnl_sunk[3u * SINK_MAX];
static v9x_u32 tnl_sunk_triangles;
static v9x_u32 tnl_sunk_batches;
static int tnl_take;

static v9x_u32 tnl_sunk_vertices;
static V9X_R3D_ABI_VERTEX tnl_capture_vertices[V9X_GL_TNL_VERTICES];
static v9x_u16 tnl_capture_indices[V9X_GL_TNL_INDICES];
static V9X_GL_TNL_ELEMENT tnl_elements[V9X_GL_TNL_ELEMENTS];
static int tnl_index_out_of_range;
/* Step 4: the capture's normals, and the sunk ones in list order. */
static GLfloat tnl_capture_normals[V9X_GL_TNL_VERTICES * 3u];
static GLfloat tnl_sunk_normals[3u * 3u * SINK_MAX];

/* The indexed batch expanded back into a list, so the checks below read
 * triangles as the engine draws them; the vertices sent are counted. */
static int tnl_sink(void *user, const V9X_R3D_ABI_VERTEX *object,
                    const GLfloat *normals, v9x_u32 vertex_count,
                    const v9x_u16 *indices, v9x_u32 index_count)
{
    v9x_u32 i;

    (void)user;
    tnl_sunk_vertices += vertex_count;
    for (i = 0ul; i < index_count &&
                  tnl_sunk_triangles * 3ul + i < 3ul * SINK_MAX; ++i) {
        v9x_u32 at = tnl_sunk_triangles * 3ul + i;

        if (indices[i] >= vertex_count) {
            tnl_index_out_of_range = 1;
            continue;
        }
        tnl_sunk[at] = object[indices[i]];
        if (normals != 0) {
            tnl_sunk_normals[at * 3ul] = normals[indices[i] * 3ul];
            tnl_sunk_normals[at * 3ul + 1ul] = normals[indices[i] * 3ul + 1ul];
            tnl_sunk_normals[at * 3ul + 2ul] = normals[indices[i] * 3ul + 2ul];
        }
    }
    tnl_sunk_triangles += index_count / 3ul;
    ++tnl_sunk_batches;
    return tnl_take;
}

static void tnl_scene(V9X_GL_STATE *s, V9X_GL_PIPELINE *p, int take)
{
    scene(s, p);
    v9x_gl_pipeline_tnl(p, tnl_sink, 1, tnl_capture_vertices,
                        tnl_capture_indices, tnl_elements, 0);
    tnl_take = take;
    tnl_sunk_triangles = 0ul;
    tnl_sunk_batches = 0ul;
    tnl_sunk_vertices = 0ul;
    tnl_index_out_of_range = 0;
}

static void tnl_triangle(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    v9x_gl_prim_begin(s, p, V9X_GL_TRIANGLES);
    vertex(s, p, 10.0f, 10.0f);
    vertex(s, p, 100.0f, 10.0f);
    vertex(s, p, 10.0f, 100.0f);
    v9x_gl_prim_end(s, p);
}

/*
 * A captured triangle reaches the T&L sink in object space, and the CPU
 * makes no screen batch of it (step 3b); declined, it is lost and counted
 * as a refused screen batch is. The object vertex carries x y z w, the
 * packed colour, an unfogged specular and s t.
 */
static void test_tnl_capture_and_decline(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_color(&p, 0.0f, 1.0f, 0.0f, 1.0f);
    v9x_gl_prim_texcoord(&p, 0.25f, 0.75f, 0.0f, 1.0f);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && tnl_sunk_triangles == 1ul);
    PCHECK(sunk_triangles == 0ul);
    PCHECK(near_value(tnl_sunk[1].sx, 100.0f) &&
           near_value(tnl_sunk[1].sy, 10.0f) &&
           near_value(tnl_sunk[1].sz, 0.0f) &&
           near_value(tnl_sunk[1].rhw, 1.0f));
    PCHECK(tnl_sunk[0].color == 0xff00ff00ul &&
           tnl_sunk[0].specular == 0xff000000ul);
    PCHECK(near_value(tnl_sunk[2].tu, 0.25f) &&
           near_value(tnl_sunk[2].tv, 0.75f));
    PCHECK(p.tnl_taken == 1ul && p.tnl_declined == 0ul);

    tnl_scene(&s, &p, 0);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && sunk_triangles == 0ul);
    PCHECK(p.tnl_taken == 0ul && p.tnl_declined == 1ul &&
           p.sink_failures == 1ul);

    /* Not allowed: the screen path only, the T&L sink never called. */
    tnl_scene(&s, &p, 1);
    v9x_gl_pipeline_tnl(&p, tnl_sink, 0, tnl_capture_vertices,
                        tnl_capture_indices, tnl_elements, 0);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);
}

/*
 * Indexed capture: a fan of six vertices is four triangles over the six
 * vertices sent once, the shared first vertex named by every triangle;
 * a fan of 300 vertices crosses the 256-vertex batch, and the first vertex
 * is sent again in the second batch rather than named across it.
 */
static void test_tnl_indexed_fan(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int i;

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLE_FAN);
    vertex(&s, &p, 100.0f, 100.0f);
    vertex(&s, &p, 150.0f, 100.0f);
    vertex(&s, &p, 140.0f, 130.0f);
    vertex(&s, &p, 110.0f, 150.0f);
    vertex(&s, &p, 80.0f, 140.0f);
    vertex(&s, &p, 60.0f, 110.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && tnl_sunk_triangles == 4ul);
    PCHECK(tnl_sunk_vertices == 6ul && !tnl_index_out_of_range);
    for (i = 0u; i < 4u; ++i) {
        PCHECK(near_value(tnl_sunk[i * 3u].sx, 100.0f) &&
               near_value(tnl_sunk[i * 3u].sy, 100.0f));
    }
    PCHECK(near_value(tnl_sunk[3u * 3u + 2u].sx, 60.0f));

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLE_FAN);
    vertex(&s, &p, 160.0f, 100.0f);
    for (i = 0u; i < 299u; ++i) {
        vertex(&s, &p, 160.0f + 50.0f * (float)(i % 2u),
               100.0f + 0.1f * (float)i);
    }
    v9x_gl_prim_end(&s, &p);
    /* Each later batch sends the first vertex once more, and its two
     * other corners when the cut fell between them: at most two extra a
     * batch. */
    PCHECK(tnl_sunk_triangles == 298ul && !tnl_index_out_of_range);
    PCHECK(tnl_sunk_batches >= 2ul && tnl_sunk_vertices <= 300ul + 2ul *
                                                         tnl_sunk_batches);
    for (i = 0u; i < SINK_MAX; ++i) {
        PCHECK(near_value(tnl_sunk[i * 3u].sx, 160.0f) &&
               near_value(tnl_sunk[i * 3u].sy, 100.0f));
    }
}

/*
 * The capture's own cull (step 3b): a back face under CULL_FACE, and a
 * triangle wholly past one frustum plane, are not sent, nor are vertices
 * only they name; a batch left empty is not sent at all. A triangle across
 * a plane, or with a corner behind the eye, goes to the engine whole.
 */
static void test_tnl_cpu_cull(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);      /* clockwise: a back face */
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 0ul);
    PCHECK(p.tnl_culled == 1ul && p.tnl_declined == 0ul);

    /* The same with a front face after it: only the front face and its
     * three vertices are sent. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && tnl_sunk_triangles == 1ul);
    PCHECK(tnl_sunk_vertices == 3ul && p.tnl_culled == 1ul);
    PCHECK(near_value(tnl_sunk[1].sx, 100.0f) &&
           near_value(tnl_sunk[1].sy, 10.0f));

    /* Without CULL_FACE the back face is sent. */
    tnl_scene(&s, &p, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 1ul && p.tnl_culled == 0ul);

    /* Past the right edge (x > w for every corner): culled. Across it:
     * sent whole, the engine clips it. Behind the near plane (z > w,
     * ortho -z): culled. */
    tnl_scene(&s, &p, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 330.0f, 10.0f);
    vertex(&s, &p, 400.0f, 10.0f);
    vertex(&s, &p, 330.0f, 100.0f);
    vertex(&s, &p, 300.0f, 10.0f);
    vertex(&s, &p, 400.0f, 10.0f);
    vertex(&s, &p, 300.0f, 100.0f);
    v9x_gl_prim_vertex(&s, &p, 10.0f, 10.0f, -2.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 100.0f, 10.0f, -3.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 10.0f, 100.0f, -2.0f, 1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 1ul && p.tnl_culled == 2ul);
    PCHECK(near_value(tnl_sunk[0].sx, 300.0f));

    /* Under a perspective projection a triangle with a corner behind the
     * eye (w < 0) keeps its facing for the engine to decide: sent, though
     * its corners would wind clockwise if w were ignored. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
    v9x_gl_state_load_identity(&s);
    v9x_gl_state_frustum(&s, -1.0, 1.0, -1.0, 1.0, 1.0, 10.0);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_vertex(&s, &p, -1.0f, -1.0f, -2.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, -1.0f, 1.0f, -2.0f, 1.0f);
    v9x_gl_prim_vertex(&s, &p, 1.0f, -1.0f, 2.0f, 1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 1ul && p.tnl_culled == 0ul);
}

/*
 * Step 4: a lit primitive is captured with somewhere to keep normals, each
 * vertex's normal the current one when it was given, sent beside it; the
 * key is lit and reads them. A fogged one's key fogs over |z_e|, and a
 * linear fog with start equal to end does not fog at all.
 */
static void test_tnl_lit_and_fogged(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS constants;
    GLfloat value;

    tnl_scene(&s, &p, 1);
    v9x_gl_pipeline_tnl(&p, tnl_sink, 1, tnl_capture_vertices,
                        tnl_capture_indices, tnl_elements,
                        tnl_capture_normals);
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_normal(&p, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    v9x_gl_prim_normal(&p, 0.0f, 1.0f, 0.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_normal(&p, 1.0f, 0.0f, 0.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && sunk_triangles == 0ul);
    PCHECK(tnl_sunk_normals[2] == 1.0f && tnl_sunk_normals[4] == 1.0f &&
           tnl_sunk_normals[6] == 1.0f && tnl_sunk_normals[0] == 0.0f);
    v9x_gl_prim_tnl_constants(&s, &p, &key, &constants);
    PCHECK((key.flags & V9X_R3D_TNL_LIGHTING) != 0ul &&
           (key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul &&
           key.light_count == 1ul);
    PCHECK(v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);

    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_FOG, 1);
    value = (GLfloat)V9X_GL_EXP2;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, &value, 0);
    tnl_triangle(&s, &p);
    v9x_gl_prim_tnl_constants(&s, &p, &key, &constants);
    PCHECK(key.fog_mode == V9X_R3D_TNL_FOG_EXP2 &&
           key.fog_distance == V9X_R3D_TNL_FOG_DEPTH &&
           constants.fog[2] == 1.0f);
    value = (GLfloat)V9X_GL_LINEAR;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_MODE, &value, 0);
    tnl_triangle(&s, &p);
    v9x_gl_prim_tnl_constants(&s, &p, &key, &constants);
    PCHECK(key.fog_mode == V9X_R3D_TNL_FOG_LINEAR &&
           constants.fog[3] == 1.0f);
    value = 1.0f;
    v9x_gl_prim_fog(&s, &p, V9X_GL_FOG_START, &value, 0);
    tnl_triangle(&s, &p);
    v9x_gl_prim_tnl_constants(&s, &p, &key, &constants);
    PCHECK(key.fog_mode == V9X_R3D_TNL_FOG_NONE);
}

/* What step 3 leaves to the CPU is not captured, nor is a primitive begun
 * with q other than 1; one that meets such a q part way through is
 * captured up to it and drawn by the CPU from there, its kept vertices
 * made again from their object copies. */
static void test_tnl_not_captured(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    /* Step 4: fog is captured now; lighting too, but only with somewhere
     * to keep normals, which tnl_scene gives none. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_FOG, 1);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && sunk_triangles == 0ul);

    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);

    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL, 1);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);

    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_cull_face(&s, &p, V9X_GL_FRONT_AND_BACK);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 0ul);

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_texcoord(&p, 0.5f, 0.5f, 0.0f, 2.0f);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);
    PCHECK(p.tnl_declined == 0ul && p.tnl_abandoned == 0ul);

    /* A fan of five: the first two triangles captured, then q 2 at the
     * fifth vertex - the third triangle and its two kept corners, the
     * centre and the fourth vertex, drawn by the CPU, colours intact. */
    tnl_scene(&s, &p, 1);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLE_FAN);
    vertex(&s, &p, 100.0f, 100.0f);
    vertex(&s, &p, 150.0f, 100.0f);
    vertex(&s, &p, 150.0f, 150.0f);
    vertex(&s, &p, 100.0f, 150.0f);
    v9x_gl_prim_texcoord(&p, 0.5f, 0.5f, 0.0f, 2.0f);
    vertex(&s, &p, 50.0f, 150.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 2ul && p.tnl_abandoned == 1ul);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(near_value(sunk[0].sx, 100.0f) &&
           near_value(sunk[0].sy, 100.0f) &&
           near_value(sunk[1].sx, 100.0f) &&
           near_value(sunk[1].sy, 50.0f) &&
           near_value(sunk[2].sx, 50.0f));
    PCHECK(sunk[0].color == 0xffff0000ul && sunk[1].color == 0xffff0000ul);
    PCHECK(near_value(sunk[2].tu, 0.25f) && near_value(sunk[0].tu, 0.0f));
}

/*
 * Texgen on unit 1 (ARB_multitexture makes texgen per unit; step 1 of
 * docs\plans\opengl-doom3-arb-path.md): its own planes and enables, set
 * by the front end, read at Begin. s = x / 100 on unit 1 alone leaves
 * unit 0's coordinates as given; then a generated q of 2 halves s, since
 * unit 1 carries s and t divided by q; then unit 1's texture matrix
 * applies after its texgen. Without the enables nothing is generated.
 */
static void test_texgen_unit1(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    GLfloat plane_s[4] = { 0.01f, 0.0f, 0.0f, 0.0f };
    GLfloat plane_q[4] = { 0.0f, 0.0f, 0.0f, 2.0f };
    GLfloat mode = (GLfloat)V9X_GL_OBJECT_LINEAR;

    tnl_scene(&s, &p, 1);
    v9x_gl_pipeline_units(&p, 2ul);
    v9x_gl_texgen_set(&s, &p.texgen1, V9X_GL_S, V9X_GL_TEXTURE_GEN_MODE,
                      &mode, v9x_gl_matrix_top(&s.matrices,
                                               V9X_GL_MODELVIEW));
    v9x_gl_texgen_set(&s, &p.texgen1, V9X_GL_S, V9X_GL_OBJECT_PLANE,
                      plane_s, v9x_gl_matrix_top(&s.matrices,
                                                 V9X_GL_MODELVIEW));
    v9x_gl_texgen_set(&s, &p.texgen1, V9X_GL_Q, V9X_GL_TEXTURE_GEN_MODE,
                      &mode, v9x_gl_matrix_top(&s.matrices,
                                               V9X_GL_MODELVIEW));
    v9x_gl_texgen_set(&s, &p.texgen1, V9X_GL_Q, V9X_GL_OBJECT_PLANE,
                      plane_q, v9x_gl_matrix_top(&s.matrices,
                                                 V9X_GL_MODELVIEW));
    v9x_gl_prim_texcoord(&p, 0.5f, 0.25f, 0.0f, 1.0f);
    v9x_gl_prim_texcoord1(&p, 7.0f, 0.75f);

    /* Not enabled: unit 1 as given. */
    tnl_triangle(&s, &p);
    PCHECK(sunk_tex1_batches == 1ul);
    PCHECK(near_value(sunk_tex1[2], 7.0f) && near_value(sunk_tex1[3], 0.75f));

    /* S on unit 1: x / 100 (the second vertex is at x 100). */
    v9x_gl_pipeline_texgen1(&p, 1ul);
    sunk_tex1_batches = 0ul;
    sunk_triangles = 0ul;
    tnl_triangle(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(sunk_tex1_batches == 1ul);
    PCHECK(near_value(sunk_tex1[0], 0.1f) && near_value(sunk_tex1[1], 0.75f));
    PCHECK(near_value(sunk_tex1[2], 1.0f) && near_value(sunk_tex1[3], 0.75f));
    PCHECK(near_value(sunk[1].tu, 0.5f) && near_value(sunk[1].tv, 0.25f));
    PCHECK(p.tex1[0] == 7.0f && p.tex1[1] == 0.75f);

    /* S and Q: s / 2, t / 2. */
    v9x_gl_pipeline_texgen1(&p, 9ul);
    sunk_tex1_batches = 0ul;
    sunk_triangles = 0ul;
    tnl_triangle(&s, &p);
    PCHECK(near_value(sunk_tex1[2], 0.5f) &&
           near_value(sunk_tex1[3], 0.375f));

    /* Then unit 1's matrix: s scaled by 4 after texgen. */
    v9x_gl_state_matrix_mode(&s, V9X_GL_TEXTURE);
    v9x_gl_matrices_texture_unit(&s.matrices, 1u);
    v9x_gl_state_scale(&s, 4.0f, 1.0f, 1.0f);
    v9x_gl_matrices_texture_unit(&s.matrices, 0u);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    sunk_tex1_batches = 0ul;
    sunk_triangles = 0ul;
    tnl_triangle(&s, &p);
    PCHECK(near_value(sunk_tex1[2], 2.0f) &&
           near_value(sunk_tex1[3], 0.375f));

    /* One unit: unit 1's texgen is not read. */
    v9x_gl_pipeline_units(&p, 1ul);
    sunk_tex1_batches = 0ul;
    sunk_triangles = 0ul;
    tnl_triangle(&s, &p);
    PCHECK(sunk_tex1_batches == 0ul);
}

/*
 * Both units' s t r q undivided, for the render interface's shader draw
 * (slice 4a of docs\plans\opengl-doom3-arb-path.md): with the wide array
 * on, each emitted vertex has eight floats there, unit 0's then unit 1's,
 * interpolated by the clipper with everything else. Unit 1's r and q come
 * from glMultiTexCoord4; the two-float array still gets s/q and t/q.
 * Here r on unit 1 runs 0 at x -160 to 1 at x 160, so where the viewport
 * cuts the triangle at x 0 it is 0.5.
 */
static void test_wide_coordinates(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int v;
    unsigned int at_edge = 0u;
    unsigned int at_right = 0u;

    scene(&s, &p);
    v9x_gl_pipeline_units(&p, 2ul);
    v9x_gl_pipeline_wide(&p, 1);
    v9x_gl_prim_texcoord(&p, 0.25f, 0.5f, 0.75f, 2.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    v9x_gl_prim_texcoord1_4(&p, 1.0f, 2.0f, 0.0f, 2.0f);
    vertex(&s, &p, -160.0f, 0.0f);
    v9x_gl_prim_texcoord1_4(&p, 1.0f, 2.0f, 1.0f, 2.0f);
    vertex(&s, &p, 160.0f, 0.0f);
    vertex(&s, &p, 160.0f, 200.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(sunk_triangles >= 1ul);
    for (v = 0u; v < sunk_triangles * 3u; ++v) {
        const GLfloat *w = &p.batch_wide[v * 8u];

        /* Unit 0 as given, undivided; unit 1's s, t, q as given. */
        PCHECK(near_value(w[0], 0.25f) && near_value(w[1], 0.5f) &&
               near_value(w[2], 0.75f) && near_value(w[3], 2.0f));
        PCHECK(near_value(w[4], 1.0f) && near_value(w[5], 2.0f) &&
               near_value(w[7], 2.0f));
        /* The two-float array: s / q and t / q. */
        PCHECK(near_value(sunk_tex1[v * 2u], 0.5f) &&
               near_value(sunk_tex1[v * 2u + 1u], 1.0f));
        if (near_value(sunk[v].sx, 0.0f)) {
            ++at_edge;
            PCHECK(near_value(w[6], 0.5f));
        }
        if (near_value(sunk[v].sx, 160.0f)) {
            ++at_right;
            PCHECK(near_value(w[6], 1.0f));
        }
    }
    PCHECK(at_edge > 0u && at_right > 0u);
    /* The current coordinate keeps r and q (2.7). */
    PCHECK(p.tex1[2] == 1.0f && p.tex1[3] == 2.0f);

    /* A one-unit triangle T&L would capture is not captured with the
     * wide array on: it goes to the screen sink, where the shader draw is
     * made (V9XGLP's cube scene drew untextured until this, the 4570,
     * 2026-12-11). */
    tnl_scene(&s, &p, 1);
    v9x_gl_pipeline_wide(&p, 1);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);
    v9x_gl_pipeline_wide(&p, 0);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul);
}

/*
 * The texture matrices (2.10.2) transform each unit's coordinates, after
 * texgen. Minecraft's lightmap: unit 1 coordinates 0 to 240 scaled by
 * 1/256 and moved by 8, which without the matrix clamp to the lightmap's
 * brightest texel (issue 29). Unit 0 here halves s and adds a quarter to
 * t. A matrix on unit 0 keeps the primitive on the CPU path, whose answer
 * is the one checked.
 */
static void test_texture_matrix_in_pipeline(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    tnl_scene(&s, &p, 1);
    v9x_gl_pipeline_units(&p, 2ul);
    v9x_gl_state_matrix_mode(&s, V9X_GL_TEXTURE);
    v9x_gl_matrices_texture_unit(&s.matrices, 1u);
    v9x_gl_state_scale(&s, 0.00390625f, 0.00390625f, 0.00390625f);
    v9x_gl_state_translate(&s, 8.0f, 8.0f, 8.0f);
    v9x_gl_matrices_texture_unit(&s.matrices, 0u);
    v9x_gl_state_translate(&s, 0.0f, 0.25f, 0.0f);
    v9x_gl_state_scale(&s, 0.5f, 1.0f, 1.0f);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    v9x_gl_prim_texcoord(&p, 0.5f, 0.25f, 0.0f, 1.0f);
    v9x_gl_prim_texcoord1(&p, 240.0f, 16.0f);
    tnl_triangle(&s, &p);
    PCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);
    PCHECK(near_value(sunk[0].tu, 0.25f) && near_value(sunk[0].tv, 0.5f));
    PCHECK(sunk_tex1_batches == 1ul);
    PCHECK(near_value(sunk_tex1[0], 0.96875f) &&
           near_value(sunk_tex1[1], 0.09375f));
    /* The current coordinates are as given (2.7), not as transformed. */
    PCHECK(p.tex[0] == 0.5f && p.tex[1] == 0.25f);
    PCHECK(p.tex1[0] == 240.0f && p.tex1[1] == 16.0f);

    /* A one-unit draw with unit 0's matrix set: not captured (the kernel
     * takes s and t as given), drawn by the CPU, transformed. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_matrix_mode(&s, V9X_GL_TEXTURE);
    v9x_gl_state_scale(&s, 0.5f, 1.0f, 1.0f);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    v9x_gl_prim_texcoord(&p, 0.5f, 0.25f, 0.0f, 1.0f);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 0ul && sunk_triangles == 1ul);
    PCHECK(near_value(sunk[2].tu, 0.25f) && near_value(sunk[2].tv, 0.25f));

    /* Unit 1's matrix alone leaves a one-unit draw capturable. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_matrix_mode(&s, V9X_GL_TEXTURE);
    v9x_gl_matrices_texture_unit(&s.matrices, 1u);
    v9x_gl_state_scale(&s, 0.5f, 0.5f, 0.5f);
    v9x_gl_matrices_texture_unit(&s.matrices, 0u);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    tnl_triangle(&s, &p);
    PCHECK(tnl_sunk_batches == 1ul && sunk_triangles == 0ul);
}

/*
 * A triangle across a plane stays one triangle for the engine. These 140,
 * each cut by the near plane, fill a batch at 128 (384 indices) and go as
 * 128 and 12, three vertices each, with nothing for the screen.
 */
static void test_tnl_clipped_and_batches(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int i;

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    for (i = 0u; i < 140u; ++i) {
        v9x_gl_prim_vertex(&s, &p, 10.0f, 10.0f, -2.0f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, 100.0f, 10.0f, 0.0f, 1.0f);
        v9x_gl_prim_vertex(&s, &p, 10.0f, 100.0f, 0.0f, 1.0f);
    }
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 140ul && tnl_sunk_batches == 2ul);
    PCHECK(tnl_sunk_vertices == 420ul && !tnl_index_out_of_range);
    PCHECK(sunk_triangles == 0ul && p.tnl_culled == 0ul);
}

/* The captured batch's scissor is the draw rectangle on the target: the
 * drawable, cut to the scissor box when the test is on, y down. */
static void test_tnl_scissor(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_ABI_STATE out;

    scene(&s, &p);
    v9x_gl_prim_tnl_scissor(&s, &out);
    PCHECK(out.scissor_left == 0ul && out.scissor_top == 0ul &&
           out.scissor_right == 320ul && out.scissor_bottom == 200ul);
    v9x_gl_state_scissor(&s, 10, 20, 100, 50);
    v9x_gl_state_enable(&s, V9X_GL_SCISSOR_TEST_CAP, 1);
    v9x_gl_prim_tnl_scissor(&s, &out);
    PCHECK(out.scissor_left == 10ul && out.scissor_top == 130ul &&
           out.scissor_right == 110ul && out.scissor_bottom == 180ul);
    v9x_gl_state_scissor(&s, 400, 20, 100, 50);
    v9x_gl_prim_tnl_scissor(&s, &out);
    PCHECK(out.scissor_left == out.scissor_right);
}

/* The fallback test's frame: an offset viewport, a scissor box inside it,
 * a narrowed depth range, a perspective projection and a rotated
 * model-view. */
static void tnl_screen_setup(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    v9x_gl_state_viewport(s, 10, 20, 200, 100);
    v9x_gl_state_scissor(s, 40, 30, 150, 80);
    v9x_gl_state_enable(s, V9X_GL_SCISSOR_TEST_CAP, 1);
    v9x_gl_prim_depth_range(s, p, 0.25, 0.75);
    v9x_gl_state_matrix_mode(s, V9X_GL_PROJECTION);
    v9x_gl_state_load_identity(s);
    v9x_gl_state_frustum(s, -1.0, 1.0, -0.75, 0.75, 1.0, 10.0);
    v9x_gl_state_matrix_mode(s, V9X_GL_MODELVIEW);
    v9x_gl_state_translate(s, 0.1f, -0.2f, -2.0f);
    v9x_gl_state_rotate(s, 30.0f, 0.3f, 1.0f, 0.2f);
}

/* The CPU's triangles for a list, through the ordinary pipeline. */
static void tnl_cpu_list(V9X_GL_STATE *s, V9X_GL_PIPELINE *p,
                         const GLfloat (*corner)[3], unsigned int count)
{
    unsigned int i;

    v9x_gl_prim_begin(s, p, V9X_GL_TRIANGLES);
    for (i = 0u; i < count; ++i) {
        v9x_gl_prim_color(p, 0.1f * (float)i, 1.0f - 0.1f * (float)i,
                          0.5f, 1.0f);
        v9x_gl_prim_texcoord(p, 0.1f * (float)i, 0.2f, 0.0f, 1.0f);
        v9x_gl_prim_vertex(s, p, corner[i][0], corner[i][1], corner[i][2],
                           1.0f);
    }
    v9x_gl_prim_end(s, p);
}

/*
 * The fallback for a refused batch (v9x_gl_prim_tnl_screen) draws what
 * the CPU path draws: the same triangles, pieces and window positions
 * within float rounding, under a perspective projection, a rotated
 * model-view, an offset viewport, a narrowed depth range, the scissor
 * test, a back-face cull and a triangle cut by the near plane.
 */
static void test_tnl_screen_matches_cpu(void)
{
    static const GLfloat corner[9][3] = {
        { 0.0f, 0.0f, 0.0f }, { 0.5f, -0.25f, 0.3f }, { -0.4f, 0.6f, -0.2f },
        { 0.0f, 0.0f, 0.0f }, { -0.4f, 0.6f, -0.2f }, { 0.5f, -0.25f, 0.3f },
        { 0.2f, 0.1f, 2.8f }, { 0.9f, -0.3f, 0.0f }, { -0.6f, -0.5f, 0.1f }
    };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_ABI_TNL_DRAW frame;
    V9X_R3D_ABI_STATE scissor;
    V9X_R3D_ABI_VERTEX object[9];
    V9X_R3D_ABI_VERTEX cpu[3u * 32u];
    V9X_R3D_ABI_VERTEX out[3u * 32u];
    v9x_u16 indices[9];
    v9x_u32 cpu_triangles;
    v9x_u32 next = 0ul;
    v9x_u32 written;
    unsigned int i;

    /* The CPU path's triangles. */
    scene(&s, &p);
    tnl_screen_setup(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    tnl_cpu_list(&s, &p, corner, 9u);
    cpu_triangles = sunk_triangles;
    PCHECK(cpu_triangles >= 2ul && cpu_triangles <= 32ul);
    for (i = 0u; i < cpu_triangles * 3u && i < 3u * 32u; ++i) {
        cpu[i] = sunk[i];
    }

    /* The same nine vertices captured, without the cull so all three
     * triangles are kept; then the fallback under the cull. */
    tnl_scene(&s, &p, 1);
    tnl_screen_setup(&s, &p);
    tnl_cpu_list(&s, &p, corner, 9u);
    PCHECK(tnl_sunk_triangles == 3ul);
    for (i = 0u; i < 9u; ++i) {
        object[i] = tnl_sunk[i];
        indices[i] = (v9x_u16)i;
    }
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_tnl_constants(&s, &p, &key, &c);
    v9x_gl_prim_tnl_viewport(&s, &p, &frame);
    frame.cull = v9x_gl_prim_tnl_cull(&s, &p);
    v9x_gl_prim_tnl_scissor(&s, &scissor);

    written = v9x_gl_prim_tnl_screen(&c, &frame, &scissor, object, indices,
                                     9ul, &next, out, 32ul);
    PCHECK(next == 9ul && written == cpu_triangles);
    for (i = 0u; i < written * 3u && i < 3u * 32u; ++i) {
        PCHECK(near_value(out[i].sx, cpu[i].sx) &&
               near_value(out[i].sy, cpu[i].sy) &&
               near_value(out[i].sz, cpu[i].sz));
        PCHECK(out[i].rhw > 0.999f * cpu[i].rhw &&
               out[i].rhw < 1.001f * cpu[i].rhw);
        PCHECK(near_value(out[i].tu, cpu[i].tu) &&
               near_value(out[i].tv, cpu[i].tv));
        PCHECK(out[i].specular == 0xff000000ul);
    }

    /* Room for fewer than a triangle's pieces: nothing done, next kept. */
    next = 0ul;
    PCHECK(v9x_gl_prim_tnl_screen(&c, &frame, &scissor, object, indices,
                                  9ul, &next, out, 10ul) == 0ul &&
           next == 0ul);
}

/*
 * The element cache: a list naming element 7 three times and element 9
 * twice fetches each once, sends each once, and the triangles still name
 * the right vertices; a new call starts empty.
 */
static void tnl_element(V9X_GL_STATE *s, V9X_GL_PIPELINE *p, v9x_u32 e)
{
    if (!v9x_gl_prim_element(s, p, e)) {
        v9x_gl_prim_texcoord(p, (float)e, 0.0f, 0.0f, 1.0f);
        v9x_gl_prim_vertex(s, p, 10.0f * (float)e, 5.0f * (float)(e % 3u),
                           0.0f, 1.0f);
    }
}

static void test_tnl_element_cache(void)
{
    static const v9x_u32 list[9] = { 7u, 8u, 9u, 7u, 9u, 10u, 7u, 10u, 11u };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    unsigned int i;

    tnl_scene(&s, &p, 1);
    v9x_gl_prim_tnl_call(&p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    for (i = 0u; i < 9u; ++i) {
        tnl_element(&s, &p, list[i]);
    }
    v9x_gl_prim_end(&s, &p);
    PCHECK(tnl_sunk_triangles == 3ul && p.tnl_cached == 4ul);
    PCHECK(tnl_sunk_vertices == 5ul && !tnl_index_out_of_range);
    for (i = 0u; i < 9u; ++i) {
        PCHECK(near_value(tnl_sunk[i].sx, 10.0f * (float)list[i]) &&
               near_value(tnl_sunk[i].tu, (float)list[i]));
    }

    /* A new call: element 7 is fetched again. */
    v9x_gl_prim_tnl_call(&p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    PCHECK(!v9x_gl_prim_element(&s, &p, 7ul));
    v9x_gl_prim_vertex(&s, &p, 1.0f, 2.0f, 0.0f, 1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(p.tnl_cached == 4ul);

    /* Outside a capture nothing is cached. */
    tnl_scene(&s, &p, 1);
    v9x_gl_state_enable(&s, V9X_GL_POLYGON_OFFSET_FILL, 1);
    v9x_gl_prim_tnl_call(&p);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    for (i = 0u; i < 9u; ++i) {
        tnl_element(&s, &p, list[i]);
    }
    v9x_gl_prim_end(&s, &p);
    PCHECK(p.tnl_cached == 0ul && sunk_triangles == 3ul);
}

/*
 * The engine's window position from the key's constants and the viewport,
 * by the render interface's formula, against the CPU path's for the same
 * vertices under a perspective projection, a rotated model-view, an offset
 * viewport and a narrowed depth range.
 */
static void test_tnl_window_matches_cpu(void)
{
    static const GLfloat object[4][3] = {
        { 0.0f, 0.0f, 0.0f }, { 0.5f, -0.25f, 0.3f },
        { -0.4f, 0.6f, -0.2f }, { 0.1f, 0.2f, 0.45f }
    };
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_ABI_TNL_DRAW tnl;
    unsigned int v;
    unsigned int row;

    scene(&s, &p);
    v9x_gl_state_viewport(&s, 10, 20, 200, 100);
    v9x_gl_prim_depth_range(&s, &p, 0.25, 0.75);
    v9x_gl_state_matrix_mode(&s, V9X_GL_PROJECTION);
    v9x_gl_state_load_identity(&s);
    v9x_gl_state_frustum(&s, -1.0, 1.0, -0.75, 0.75, 1.0, 10.0);
    v9x_gl_state_matrix_mode(&s, V9X_GL_MODELVIEW);
    v9x_gl_state_translate(&s, 0.1f, -0.2f, -3.0f);
    v9x_gl_state_rotate(&s, 30.0f, 0.3f, 1.0f, 0.2f);

    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    for (v = 0u; v < 3u; ++v) {
        v9x_gl_prim_vertex(&s, &p, object[v][0], object[v][1], object[v][2],
                           1.0f);
    }
    v9x_gl_prim_vertex(&s, &p, object[3][0], object[3][1], object[3][2],
                       1.0f);
    v9x_gl_prim_vertex(&s, &p, object[1][0], object[1][1], object[1][2],
                       1.0f);
    v9x_gl_prim_vertex(&s, &p, object[2][0], object[2][1], object[2][2],
                       1.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 2ul);

    v9x_gl_prim_tnl_constants(&s, &p, &key, &c);
    v9x_gl_prim_tnl_viewport(&s, &p, &tnl);
    PCHECK(key.model == V9X_R3D_TNL_MODEL_GL11 &&
           v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);
    PCHECK(near_value(tnl.viewport_x, 10.0f) &&
           near_value(tnl.viewport_y, 200.0f - 20.0f - 100.0f) &&
           near_value(tnl.viewport_width, 200.0f) &&
           near_value(tnl.viewport_height, 100.0f) &&
           near_value(tnl.depth_near, 0.25f) &&
           near_value(tnl.depth_far, 0.75f));

    for (v = 0u; v < 4u; ++v) {
        const V9X_R3D_ABI_VERTEX *cpu = &sunk[v == 3u ? 3u : v];
        float in[4];
        float clip[4];
        float x;
        float y;
        float z;

        in[0] = object[v][0];
        in[1] = object[v][1];
        in[2] = object[v][2];
        in[3] = 1.0f;
        for (row = 0u; row < 4u; ++row) {
            clip[row] = c.model_view_projection[row][0] * in[0] +
                        c.model_view_projection[row][1] * in[1] +
                        c.model_view_projection[row][2] * in[2] +
                        c.model_view_projection[row][3] * in[3];
        }
        /* Inside Direct3D's z: 0 <= z' <= w. */
        PCHECK(clip[2] >= 0.0f && clip[2] <= clip[3]);
        x = tnl.viewport_x +
            (clip[0] / clip[3] + 1.0f) * tnl.viewport_width * 0.5f;
        y = tnl.viewport_y +
            (1.0f - clip[1] / clip[3]) * tnl.viewport_height * 0.5f;
        z = tnl.depth_near + clip[2] / clip[3] *
                                 (tnl.depth_far - tnl.depth_near);
        PCHECK(near_value(x, cpu->sx) && near_value(y, cpu->sy) &&
               near_value(z, cpu->sz) &&
               near_value(1.0f / clip[3], cpu->rhw));
    }
}

/* Facing on the target (gl_prim.h): the same winding as in the window, so
 * a back cull of the counter-clockwise front discards CW. */
static void test_tnl_cull(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;

    scene(&s, &p);
    PCHECK(v9x_gl_prim_tnl_cull(&s, &p) == V9X_R3D_ABI_CULL_NONE);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    PCHECK(v9x_gl_prim_tnl_cull(&s, &p) == V9X_R3D_ABI_CULL_CW);
    v9x_gl_prim_front_face(&s, &p, V9X_GL_CW);
    PCHECK(v9x_gl_prim_tnl_cull(&s, &p) == V9X_R3D_ABI_CULL_CCW);
    v9x_gl_prim_cull_face(&s, &p, V9X_GL_FRONT);
    PCHECK(v9x_gl_prim_tnl_cull(&s, &p) == V9X_R3D_ABI_CULL_CW);
    v9x_gl_prim_front_face(&s, &p, V9X_GL_CCW);
    PCHECK(v9x_gl_prim_tnl_cull(&s, &p) == V9X_R3D_ABI_CULL_CCW);

    /* The CPU's own cull agrees: a triangle counter-clockwise in window
     * coordinates is the front and survives a back cull, and on the
     * target its corners have a negative signed area (y down), which is
     * counter-clockwise as Direct3D counts it. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_CULL_FACE, 1);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    PCHECK((sunk[1].sx - sunk[0].sx) * (sunk[2].sy - sunk[0].sy) -
           (sunk[2].sx - sunk[0].sx) * (sunk[1].sy - sunk[0].sy) < 0.0f);
}

/* ---- Lighting on the CPU path (docs\plans\opengl-cpu-lighting.md) ---- */

static V9X_GL_CPU_LIGHT cpu_light_store;
static V9X_GL_LIGHTING cpu_lighting;

/* A packed colour against the floats it should come from, a step either
 * way for the rounding. */
static int argb_near(v9x_u32 packed, const GLfloat *color)
{
    unsigned int k;
    static const unsigned int shift[4] = { 16u, 8u, 0u, 24u };

    for (k = 0u; k < 4u; ++k) {
        long want = (long)(color[k] * 255.0f + 0.5f);
        long got = (long)((packed >> shift[k]) & 0xfful);

        if (got - want > 1l || want - got > 1l) {
            printf("  channel %u: packed %ld expected %ld\n", k, got, want);
            return 0;
        }
    }
    return 1;
}

/* The scene, lit: LIGHT0 at its defaults, CPU lighting storage attached,
 * the given lighting state in use. */
static void lit_scene(V9X_GL_STATE *s, V9X_GL_PIPELINE *p)
{
    scene(s, p);
    v9x_gl_lighting_init(&cpu_lighting);
    p->lighting = &cpu_lighting;
    v9x_gl_pipeline_cpu_light(p, &cpu_light_store);
    v9x_gl_state_enable(s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(s, V9X_GL_LIGHT0, 1);
}

/* What the evaluator gives a vertex with this normal under the scene's
 * state, front and back. */
static void lit_expected(V9X_GL_STATE *s, V9X_GL_PIPELINE *p,
                         const GLfloat *normal, GLfloat *front,
                         GLfloat *back)
{
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    GLfloat eye[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

    v9x_gl_prim_tnl_constants(s, p, &key, &c);
    v9x_gl_light_vertex(&key, &c, eye, normal, p->color, front, back);
}

/*
 * LIGHTING with nothing the T&L path takes: each vertex's colour is the
 * lit one, not the current colour. The default state on a +z normal is
 * 0.84 grey (test_gl_light.c, test_default_lit); a normal 60 degrees off
 * gives 0.44.
 */
static void test_cpu_lit_triangle(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    static const GLfloat front_n[3] = { 0.0f, 0.0f, 1.0f };
    static const GLfloat tilted_n[3] = { 0.0f, 0.8660254f, 0.5f };
    GLfloat front[4];
    GLfloat back[4];
    GLfloat tilted[4];

    lit_scene(&s, &p);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    lit_expected(&s, &p, front_n, front, back);
    lit_expected(&s, &p, tilted_n, tilted, back);
    PCHECK(near_value(front[0], 0.84f) && near_value(tilted[0], 0.44f));

    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    PCHECK(!p.tnl_capture);
    v9x_gl_prim_normal(&p, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    v9x_gl_prim_normal(&p, 0.0f, 0.8660254f, 0.5f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_normal(&p, 0.0f, 0.0f, 1.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(argb_near(sunk[0].color, front) &&
           argb_near(sunk[1].color, tilted) &&
           argb_near(sunk[2].color, front));

    /* No storage from the front end: drawn unlit, as before. */
    scene(&s, &p);
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_prim_color(&p, 1.0f, 0.0f, 0.0f, 1.0f);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul && sunk[0].color == 0xffff0000ul);
}

/*
 * Two-sided lighting (2.13.1), 3D Flying Objects' arrangement: a red-lit
 * front material, a blue back one with an emission. One normal, +z,
 * toward LIGHT0. A counter-clockwise triangle faces the viewer and takes
 * the front colour; a clockwise one faces away and takes the back colour,
 * lit with the normal reversed (ambient and emission only here). The same
 * on the fast path, after clipping, and flat-shaded.
 */
static void two_sided_scene(V9X_GL_STATE *s, V9X_GL_PIPELINE *p,
                            GLfloat *front, GLfloat *back)
{
    static const GLfloat n[3] = { 0.0f, 0.0f, 1.0f };
    GLfloat red[4] = { 0.8f, 0.1f, 0.1f, 1.0f };
    GLfloat blue[4] = { 0.1f, 0.2f, 0.9f, 1.0f };
    GLfloat glow[4] = { 0.0f, 0.3f, 0.0f, 1.0f };
    GLfloat on = 1.0f;

    lit_scene(s, p);
    v9x_gl_material(s, &cpu_lighting, 0x0404u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    red, 1);
    v9x_gl_material(s, &cpu_lighting, 0x0405u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    blue, 1);
    v9x_gl_material(s, &cpu_lighting, 0x0405u, V9X_GL_EMISSION, glow, 1);
    v9x_gl_light_model(s, &cpu_lighting, V9X_GL_LIGHT_MODEL_TWO_SIDE, &on,
                       0);
    v9x_gl_prim_normal(p, 0.0f, 0.0f, 1.0f);
    lit_expected(s, p, n, front, back);
}

static void test_cpu_lit_two_sided(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    GLfloat front[4];
    GLfloat back[4];
    v9x_u32 i;

    two_sided_scene(&s, &p, front, back);
    PCHECK(front[0] > 0.5f && back[2] > front[2] && back[1] > 0.25f);

    /* Fast path: counter-clockwise, then clockwise. */
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    PCHECK(!p.tnl_capture);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 2ul);
    for (i = 0ul; i < 3ul; ++i) {
        PCHECK(argb_near(sunk[i].color, front));
        PCHECK(argb_near(sunk[3ul + i].color, back));
    }

    /* Clipped: the clockwise triangle half off the left edge. */
    two_sided_scene(&s, &p, front, back);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, -100.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles >= 1ul);
    for (i = 0ul; i < vsunk_count(); ++i) {
        PCHECK(argb_near(sunk[i].color, back));
    }

    /* Flat: the provoking (last) vertex's colour of the chosen face. */
    two_sided_scene(&s, &p, front, back);
    v9x_gl_prim_shade_model(&s, &p, V9X_GL_FLAT);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    for (i = 0ul; i < 3ul; ++i) {
        PCHECK(argb_near(sunk[i].color, back));
    }

    /* FRONT_FACE CW turns the same clockwise triangle to the front. */
    two_sided_scene(&s, &p, front, back);
    v9x_gl_prim_front_face(&s, &p, V9X_GL_CW);
    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 10.0f, 100.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul && argb_near(sunk[0].color, front));
}

/*
 * glMaterial between vertices (2.13.3 allows it inside Begin/End): the
 * vertices after it are lit with the new material, the ones before keep
 * the old. The front end tells the pipeline (v9x_gl_pipeline_lighting_
 * changed) after the call.
 */
static void test_cpu_lit_material_in_begin(void)
{
    V9X_GL_STATE s;
    V9X_GL_PIPELINE p;
    static const GLfloat n[3] = { 0.0f, 0.0f, 1.0f };
    GLfloat red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    GLfloat green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    GLfloat red_lit[4];
    GLfloat green_lit[4];
    GLfloat back[4];

    lit_scene(&s, &p);
    v9x_gl_prim_normal(&p, 0.0f, 0.0f, 1.0f);
    v9x_gl_material(&s, &cpu_lighting, 0x0408u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    red, 1);
    lit_expected(&s, &p, n, red_lit, back);
    v9x_gl_material(&s, &cpu_lighting, 0x0408u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    green, 1);
    lit_expected(&s, &p, n, green_lit, back);
    v9x_gl_material(&s, &cpu_lighting, 0x0408u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    red, 1);

    v9x_gl_prim_begin(&s, &p, V9X_GL_TRIANGLES);
    vertex(&s, &p, 10.0f, 10.0f);
    vertex(&s, &p, 100.0f, 10.0f);
    v9x_gl_material(&s, &cpu_lighting, 0x0408u, V9X_GL_AMBIENT_AND_DIFFUSE,
                    green, 1);
    v9x_gl_pipeline_lighting_changed(&p);
    vertex(&s, &p, 10.0f, 100.0f);
    v9x_gl_prim_end(&s, &p);
    PCHECK(sunk_triangles == 1ul);
    PCHECK(argb_near(sunk[0].color, red_lit) &&
           argb_near(sunk[1].color, red_lit) &&
           argb_near(sunk[2].color, green_lit));
}

unsigned int v9x_run_gl_prim_tests(void)
{
    gl_prim_failures = 0u;
    test_tnl_capture_and_decline();
    test_tnl_indexed_fan();
    test_tnl_cpu_cull();
    test_tnl_not_captured();
    test_texture_matrix_in_pipeline();
    test_texgen_unit1();
    test_wide_coordinates();
    test_tnl_lit_and_fogged();
    test_tnl_clipped_and_batches();
    test_tnl_window_matches_cpu();
    test_tnl_cull();
    test_tnl_scissor();
    test_tnl_screen_matches_cpu();
    test_tnl_element_cache();
    test_split_into_passes();
    test_alpha_test_that_cannot_fail();
    test_triangle_to_surface();
    test_provoking_vertex_and_quads();
    test_strips_winding_and_culling();
    test_clipping();
    test_depth_range_and_batches();
    test_errors_and_abi_state();
    test_abi_stencil();
    test_abi_dest_alpha();
    test_fragment_alpha_used();
    test_clipped_vertices_stay_inside();
    test_same_draw();
    test_scissor_clips_geometry();
    test_pipeline_output_unchanged();
    test_second_texture_coordinate();
    test_polygon_offset();
    test_fog();
    test_rect_edge_flag_and_index();
    test_texgen_in_pipeline();
    test_begin_follows_state_changes();
    test_cpu_lit_triangle();
    test_cpu_lit_two_sided();
    test_cpu_lit_material_in_begin();
    if (gl_prim_failures == 0u) {
        printf("PASS: OpenGL vertex pipeline\n");
    }
    return gl_prim_failures;
}
