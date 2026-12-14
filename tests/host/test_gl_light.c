/*
 * Tests for OpenGL lighting state (src\opengl\gl_light.c): the initial
 * values of table 6.9, glLight's transforms and limits, glMaterial's faces,
 * glColorMaterial, the queries, and the key and constants a lit T&L draw
 * gets - checked by hand and, for one case, by running the result through
 * the reference evaluator against GL 1.1's equation worked by hand.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/opengl/gl_light.h"
#include "../../src/display32/r3d/r3d_tnl_ref.h"

static unsigned int gl_light_failures;

#define LCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++gl_light_failures; \
    } \
} while (0)

#define GL_FRONT_FACE_ 0x0404u
#define GL_BACK_FACE_  0x0405u
#define GL_BOTH_FACES_ 0x0408u

static V9X_GL_STATE s;
static V9X_GL_LIGHTING l;

static int light_near(float a, float b)
{
    float d = a - b;

    return d < 1.0e-5f && d > -1.0e-5f;
}

static void fresh(void)
{
    v9x_gl_state_init(&s);
    v9x_gl_lighting_init(&l);
}

/* Column-major: a translation by (tx, ty, tz) after a scale of 2, 4, 5. */
static void scale_translate(GLfloat *m, GLfloat tx, GLfloat ty, GLfloat tz)
{
    memset(m, 0, 16u * sizeof(GLfloat));
    m[0] = 2.0f;
    m[5] = 4.0f;
    m[10] = 5.0f;
    m[12] = tx;
    m[13] = ty;
    m[14] = tz;
    m[15] = 1.0f;
}

static void test_initial(void)
{
    GLfloat out[4];

    fresh();
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_DIFFUSE, out) ==
           4u && out[0] == 1.0f && out[3] == 1.0f);
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_SPECULAR,
                            out) == 4u && out[0] == 0.0f && out[3] == 1.0f);
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_POSITION, out) ==
           4u && out[2] == 1.0f && out[3] == 0.0f);
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_SPOT_CUTOFF,
                            out) == 1u && out[0] == 180.0f);
    LCHECK(v9x_gl_get_material(&s, &l, GL_FRONT_FACE_, V9X_GL_DIFFUSE,
                               out) == 4u && light_near(out[0], 0.8f));
    LCHECK(v9x_gl_get_material(&s, &l, GL_BACK_FACE_, V9X_GL_AMBIENT,
                               out) == 4u && light_near(out[1], 0.2f));
    LCHECK(l.color_material_face == GL_BOTH_FACES_ &&
           l.color_material_mode == V9X_GL_AMBIENT_AND_DIFFUSE);
    /* A material query names one face. */
    LCHECK(v9x_gl_get_material(&s, &l, GL_BOTH_FACES_, V9X_GL_DIFFUSE,
                               out) == 0u &&
           v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
}

/* POSITION through the whole matrix, SPOT_DIRECTION through its 3x3. */
static void test_light_transform(void)
{
    GLfloat m[16];
    GLfloat p[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    GLfloat d[3] = { 0.0f, 1.0f, -1.0f };
    GLfloat out[4];

    fresh();
    scale_translate(m, 10.0f, 20.0f, 30.0f);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 3u, V9X_GL_POSITION, p, 1, m);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 3u, V9X_GL_SPOT_DIRECTION, d, 1, m);
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0 + 3u, V9X_GL_POSITION,
                            out) == 4u &&
           out[0] == 12.0f && out[1] == 24.0f && out[2] == 35.0f &&
           out[3] == 1.0f);
    LCHECK(v9x_gl_get_light(&s, &l, V9X_GL_LIGHT0 + 3u,
                            V9X_GL_SPOT_DIRECTION, out) == 3u &&
           out[0] == 0.0f && out[1] == 4.0f && out[2] == -5.0f);
    LCHECK(v9x_gl_state_get_error(&s) == 0u);
}

static void test_light_limits(void)
{
    GLfloat m[16];
    GLfloat v[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    GLfloat bad;

    fresh();
    scale_translate(m, 0.0f, 0.0f, 0.0f);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 8u, V9X_GL_DIFFUSE, v, 1, m);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_DIFFUSE, v, 0, m);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    bad = 129.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_SPOT_EXPONENT, &bad, 0, m);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    bad = 91.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_SPOT_CUTOFF, &bad, 0, m);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    bad = 180.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_SPOT_CUTOFF, &bad, 0, m);
    LCHECK(v9x_gl_state_get_error(&s) == 0u);
    bad = -0.5f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_LINEAR_ATTENUATION, &bad, 0,
                 m);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    bad = 0.25f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0, V9X_GL_QUADRATIC_ATTENUATION, &bad,
                 0, m);
    LCHECK(l.light[0].attenuation[2] == 0.25f);
}

static void test_material_faces(void)
{
    GLfloat v[4] = { 0.1f, 0.2f, 0.3f, 0.4f };
    GLfloat shine = 200.0f;

    fresh();
    v9x_gl_material(&s, &l, GL_BACK_FACE_, V9X_GL_EMISSION, v, 1);
    LCHECK(l.material[1].emission[2] == 0.3f &&
           l.material[0].emission[2] == 0.0f);
    v9x_gl_material(&s, &l, GL_BOTH_FACES_, V9X_GL_AMBIENT_AND_DIFFUSE, v, 1);
    LCHECK(l.material[0].ambient[0] == 0.1f &&
           l.material[1].diffuse[3] == 0.4f);
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SHININESS, &shine, 0);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    shine = 64.0f;
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SHININESS, &shine, 0);
    LCHECK(l.material[0].shininess == 64.0f &&
           l.material[1].shininess == 0.0f);
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_DIFFUSE, v, 0);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_color_material(&s, &l, GL_FRONT_FACE_, V9X_GL_POSITION);
    LCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_color_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SPECULAR);
    LCHECK(l.color_material_face == GL_FRONT_FACE_ &&
           l.color_material_mode == V9X_GL_SPECULAR);
}

static void key_from(V9X_R3D_TNL_KEY *key, V9X_R3D_TNL_CONSTANTS *c,
                     const GLfloat *mv)
{
    unsigned int r;
    unsigned int col;

    memset(key, 0, sizeof(*key));
    memset(c, 0, sizeof(*c));
    key->model = V9X_R3D_TNL_MODEL_GL11;
    key->inputs = V9X_R3D_TNL_IN_COLOR0 | V9X_R3D_TNL_IN_COLOR1;
    for (r = 0u; r < 4u; ++r) {
        for (col = 0u; col < 4u; ++col) {
            c->model_view[r][col] = mv[col * 4u + r];
            c->model_view_projection[r][col] = mv[col * 4u + r];
        }
    }
    v9x_gl_lighting_tnl(&s, &l, key, c);
}

/* The key's lights, in LIGHT0..7 order of the enabled ones, their types
 * and constants, and the flags. */
static void test_key(void)
{
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    GLfloat m[16];
    GLfloat p[4] = { 0.0f, 3.0f, 4.0f, 0.0f };
    GLfloat q[4] = { 2.0f, 4.0f, 6.0f, 2.0f };
    GLfloat cutoff = 60.0f;
    GLfloat white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

    fresh();
    memset(m, 0, sizeof(m));
    m[0] = m[5] = m[10] = m[15] = 1.0f;

    /* Lighting off: nothing. */
    key_from(&key, &c, m);
    LCHECK(key.flags == 0ul && key.light_count == 0ul);

    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0 + 1u, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0 + 4u, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0 + 6u, 1);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_POSITION, p, 1, m);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 4u, V9X_GL_POSITION, q, 1, m);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 6u, V9X_GL_POSITION, q, 1, m);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 6u, V9X_GL_SPOT_CUTOFF, &cutoff, 0,
                 m);
    key_from(&key, &c, m);
    LCHECK(key.flags == V9X_R3D_TNL_LIGHTING);
    LCHECK(key.light_count == 3ul);
    LCHECK(V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 0u) ==
           V9X_R3D_TNL_LIGHT_DIRECTIONAL);
    LCHECK(V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 1u) ==
           V9X_R3D_TNL_LIGHT_POINT);
    LCHECK(V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 2u) ==
           V9X_R3D_TNL_LIGHT_SPOT);
    LCHECK((key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul);
    LCHECK(v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);
    /* Directional (0, 3, 4) to its unit vector; positional over w. */
    LCHECK(light_near(c.light[0].position[1], 0.6f) &&
           light_near(c.light[0].position[2], 0.8f));
    LCHECK(c.light[1].position[0] == 1.0f && c.light[1].position[2] == 3.0f &&
           c.light[1].position[3] == 1.0f);
    LCHECK(c.light[1].attenuation[0] == 1.0f &&
           c.light[1].attenuation[3] > 1.0e38f);
    /* cos 60 = 0.5; the default direction (0, 0, -1). */
    LCHECK(light_near(c.light[2].spot[0], 0.5f) && c.light[2].spot[1] == 0.0f &&
           c.light[2].direction[2] == -1.0f);

    /* Specular from a light and the material: then the flag. */
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 4u, V9X_GL_SPECULAR, white, 1, m);
    key_from(&key, &c, m);
    LCHECK((key.flags & V9X_R3D_TNL_SPECULAR) == 0ul);
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SPECULAR, white, 1);
    key_from(&key, &c, m);
    LCHECK((key.flags & V9X_R3D_TNL_SPECULAR) != 0ul);

    /* Colour material: the front, and the mode's terms from colour 0. */
    v9x_gl_state_enable(&s, V9X_GL_COLOR_MATERIAL, 1);
    key_from(&key, &c, m);
    LCHECK(V9X_R3D_TNL_SOURCE(key.material_sources,
                              V9X_R3D_TNL_TERM_AMBIENT) ==
               V9X_R3D_TNL_SOURCE_COLOR0 &&
           V9X_R3D_TNL_SOURCE(key.material_sources,
                              V9X_R3D_TNL_TERM_DIFFUSE) ==
               V9X_R3D_TNL_SOURCE_COLOR0 &&
           V9X_R3D_TNL_SOURCE(key.material_sources,
                              V9X_R3D_TNL_TERM_EMISSIVE) ==
               V9X_R3D_TNL_SOURCE_MATERIAL);
    v9x_gl_color_material(&s, &l, GL_BACK_FACE_, V9X_GL_EMISSION);
    key_from(&key, &c, m);
    LCHECK(key.material_sources == 0ul);

    /* Flags from the model and NORMALIZE; two-sided is not expressible. */
    v9x_gl_state_enable(&s, V9X_GL_NORMALIZE, 1);
    l.local_viewer = 1u;
    key_from(&key, &c, m);
    LCHECK((key.flags & V9X_R3D_TNL_NORMALIZE) != 0ul &&
           (key.flags & V9X_R3D_TNL_LOCAL_VIEWER) != 0ul);
    LCHECK(v9x_gl_lighting_expressible(&s, &l));
    l.two_side = 1u;
    LCHECK(!v9x_gl_lighting_expressible(&s, &l));
}

/* The normal matrix: the inverse transpose of the model-view's 3x3. For a
 * scale of 2, 4, 5 that is 1/2, 1/4, 1/5 on the diagonal. */
static void test_normal_matrix(void)
{
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    GLfloat m[16];

    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    scale_translate(m, 7.0f, 8.0f, 9.0f);
    key_from(&key, &c, m);
    LCHECK(light_near(c.normal[0][0], 0.5f) && light_near(c.normal[1][1], 0.25f) &&
           light_near(c.normal[2][2], 0.2f) && c.normal[0][1] == 0.0f &&
           c.normal[2][0] == 0.0f);
}

/*
 * The default state lit, through the reference evaluator: LIGHT0 is white
 * diffuse from +z (directional), the material ambient 0.2 and diffuse 0.8,
 * the model ambient 0.2. A normal +z gives (2.13.1)
 *   e + a_cm a_cs + d_cm d_cl (n.L) = 0 + 0.04 + 0.8 = 0.84,
 * alpha d_cm's 1. A normal at 60 degrees from +z gives 0.04 + 0.8 * 0.5.
 */
static void test_default_lit(void)
{
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;
    GLfloat m[16];

    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    memset(m, 0, sizeof(m));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    key_from(&key, &c, m);
    memset(&in, 0, sizeof(in));
    in.position[3] = 1.0f;
    in.normal[2] = 1.0f;
    LCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    LCHECK(light_near(out.color[0][0], 0.84f) && light_near(out.color[0][2], 0.84f) &&
           light_near(out.color[0][3], 1.0f));
    in.normal[1] = 0.8660254f;
    in.normal[2] = 0.5f;
    LCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    LCHECK(light_near(out.color[0][1], 0.44f));
}

/*
 * GL 1.2's RESCALE_NORMAL (0x803A), which Minecraft 1.5 enables around each
 * entity it draws: an enable without an error, a query that reads it, and
 * a normal that a uniform scale of 2 halved back at unit length. The
 * default light on a +z normal is then 0.84 again (test_default_lit), not
 * 0.04 + 0.8 * 0.5 = 0.44.
 */
static void test_rescale_normal(void)
{
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;
    GLfloat m[16];

    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    memset(m, 0, sizeof(m));
    m[0] = m[5] = m[10] = 2.0f;
    m[15] = 1.0f;
    memset(&in, 0, sizeof(in));
    in.position[3] = 1.0f;
    in.normal[2] = 1.0f;

    key_from(&key, &c, m);
    LCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    LCHECK(light_near(out.color[0][0], 0.44f));

    v9x_gl_state_enable(&s, V9X_GL_RESCALE_NORMAL, 1);
    LCHECK(v9x_gl_state_get_error(&s) == 0u);
    LCHECK(v9x_gl_state_cap(&s, V9X_GL_RESCALE_NORMAL));
    key_from(&key, &c, m);
    LCHECK((key.flags & V9X_R3D_TNL_NORMALIZE) != 0ul);
    LCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    LCHECK(light_near(out.color[0][0], 0.84f));

    v9x_gl_state_enable(&s, V9X_GL_RESCALE_NORMAL, 0);
    LCHECK(v9x_gl_state_get_error(&s) == 0u);
    LCHECK(!v9x_gl_state_cap(&s, V9X_GL_RESCALE_NORMAL));
}

/*
 * The CPU path's lighting (docs\plans\opengl-cpu-lighting.md, step 1):
 * v9x_gl_light_vertex against the reference evaluator for one vertex,
 * front colour and, under a two-sided key, back colour, within 1/512 a
 * channel - under half of the 1/255 an 8-bit colour keeps. The eye
 * position is the model-view's rows against the object position, as
 * v9x_gl_prim_cpu_vertex makes it.
 */
#define LIGHT_CPU_TOLERANCE (1.0f / 512.0f)

static int light_cpu_close(const GLfloat *a, const float *b)
{
    unsigned int k;

    for (k = 0u; k < 4u; ++k) {
        float d = a[k] - b[k];

        if (d > LIGHT_CPU_TOLERANCE || d < -LIGHT_CPU_TOLERANCE) {
            printf("  channel %u: cpu %f reference %f\n", k, (double)a[k],
                   (double)b[k]);
            return 0;
        }
    }
    return 1;
}

static int light_cpu_matches(const V9X_R3D_TNL_KEY *key,
                             const V9X_R3D_TNL_CONSTANTS *c,
                             const GLfloat *position, const GLfloat *normal,
                             const GLfloat *color)
{
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;
    GLfloat eye[4];
    GLfloat front[4];
    GLfloat back[4];
    unsigned int r;
    int same;

    memset(&in, 0, sizeof(in));
    for (r = 0u; r < 4u; ++r) {
        in.position[r] = position[r];
        in.color[0][r] = color[r];
        eye[r] = c->model_view[r][0] * position[0] +
                 c->model_view[r][1] * position[1] +
                 c->model_view[r][2] * position[2] +
                 c->model_view[r][3] * position[3];
    }
    in.normal[0] = normal[0];
    in.normal[1] = normal[1];
    in.normal[2] = normal[2];
    if (v9x_r3d_tnl_ref_vertex(key, c, &in, &out) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_gl_light_vertex(key, c, eye, normal, color, front, back);
    same = light_cpu_close(front, out.color[0]);
    if ((key->flags & V9X_R3D_TNL_TWO_SIDED) != 0ul) {
        same = light_cpu_close(back, out.back_color[0]) && same;
    } else {
        same = light_cpu_close(back, out.color[0]) && same;
    }
    return same;
}

/* Every case lights the same spread of vertices: normals toward, across
 * and away from the lights, at positions near and far. */
static void light_cpu_sweep(const char *name, const GLfloat *mv,
                            const GLfloat *color)
{
    static const GLfloat positions[4][4] = {
        { 0.0f, 0.0f, 0.0f, 1.0f },
        { 3.0f, -2.0f, -5.0f, 1.0f },
        { -1.5f, 4.0f, 2.0f, 1.0f },
        { 0.5f, 0.5f, -20.0f, 1.0f }
    };
    static const GLfloat normals[5][3] = {
        { 0.0f, 0.0f, 1.0f },
        { 0.0f, 0.0f, -1.0f },
        { 0.6f, 0.0f, 0.8f },
        { -0.48f, 0.6f, -0.64f },
        { 0.0f, 1.0f, 0.0f }
    };
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    unsigned int p;
    unsigned int n;
    unsigned int bad = 0u;

    key_from(&key, &c, mv);
    key.inputs |= V9X_R3D_TNL_IN_NORMAL;
    for (p = 0u; p < 4u; ++p) {
        for (n = 0u; n < 5u; ++n) {
            if (!light_cpu_matches(&key, &c, positions[p], normals[n],
                                   color)) {
                printf("  %s: position %u normal %u\n", name, p, n);
                ++bad;
            }
        }
    }
    LCHECK(bad == 0u);
}

static void test_cpu_lighting(void)
{
    static const GLfloat grey[4] = { 0.3f, 0.6f, 0.9f, 0.5f };
    GLfloat ident[16];
    GLfloat m[16];
    GLfloat v[4];
    GLfloat f;

    memset(ident, 0, sizeof(ident));
    ident[0] = ident[5] = ident[10] = ident[15] = 1.0f;
    scale_translate(m, 1.0f, -2.0f, -3.0f);

    /* The defaults: LIGHT0 directional from +z. */
    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    light_cpu_sweep("default", ident, grey);

    /* A positional light with all three attenuations, a specular
     * material, a local viewer, under a scaling model-view and
     * NORMALIZE. */
    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0 + 2u, 1);
    v9x_gl_state_enable(&s, V9X_GL_NORMALIZE, 1);
    v[0] = 2.0f; v[1] = 3.0f; v[2] = 4.0f; v[3] = 1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_POSITION, v, 1, ident);
    v[0] = 0.9f; v[1] = 0.7f; v[2] = 0.5f; v[3] = 1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_DIFFUSE, v, 1, ident);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_SPECULAR, v, 1, ident);
    v[0] = 0.1f; v[1] = 0.2f; v[2] = 0.05f; v[3] = 1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_AMBIENT, v, 1, ident);
    f = 0.5f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_CONSTANT_ATTENUATION,
                 &f, 0, ident);
    f = 0.1f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_LINEAR_ATTENUATION, &f,
                 0, ident);
    f = 0.02f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 2u, V9X_GL_QUADRATIC_ATTENUATION,
                 &f, 0, ident);
    v[0] = 1.0f; v[1] = 1.0f; v[2] = 1.0f; v[3] = 1.0f;
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SPECULAR, v, 1);
    f = 30.0f;
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SHININESS, &f, 0);
    f = 1.0f;
    v9x_gl_light_model(&s, &l, V9X_GL_LIGHT_MODEL_LOCAL_VIEWER, &f, 0);
    light_cpu_sweep("positional", m, grey);

    /* A spot: 30 degree cutoff, exponent 10, pointing down -z; and a
     * shininess of 0, where any lit N.H gives the whole specular. */
    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0 + 1u, 1);
    v[0] = 0.0f; v[1] = 0.0f; v[2] = 5.0f; v[3] = 1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_POSITION, v, 1, ident);
    v[0] = 1.0f; v[1] = 1.0f; v[2] = 1.0f; v[3] = 1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_DIFFUSE, v, 1, ident);
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_SPECULAR, v, 1, ident);
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_SPECULAR, v, 1);
    v[0] = 0.0f; v[1] = 0.0f; v[2] = -1.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_SPOT_DIRECTION, v, 1,
                 ident);
    f = 30.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_SPOT_CUTOFF, &f, 0,
                 ident);
    f = 10.0f;
    v9x_gl_light(&s, &l, V9X_GL_LIGHT0 + 1u, V9X_GL_SPOT_EXPONENT, &f, 0,
                 ident);
    light_cpu_sweep("spot", ident, grey);

    /* Colour material: ambient and diffuse follow the current colour. */
    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    v9x_gl_state_enable(&s, V9X_GL_COLOR_MATERIAL, 1);
    v9x_gl_color_material(&s, &l, GL_BOTH_FACES_,
                          V9X_GL_AMBIENT_AND_DIFFUSE);
    light_cpu_sweep("colour material", ident, grey);

    /*
     * Two-sided, 3D Flying Objects' arrangement (GitHub issue 49): a front
     * and a back material that differ, an emission on the back, the model
     * ambient raised. Normals facing away light the back.
     */
    fresh();
    v9x_gl_state_enable(&s, V9X_GL_LIGHTING_CAP, 1);
    v9x_gl_state_enable(&s, V9X_GL_LIGHT0, 1);
    v[0] = 0.8f; v[1] = 0.1f; v[2] = 0.1f; v[3] = 1.0f;
    v9x_gl_material(&s, &l, GL_FRONT_FACE_, V9X_GL_AMBIENT_AND_DIFFUSE, v,
                    1);
    v[0] = 0.1f; v[1] = 0.2f; v[2] = 0.9f; v[3] = 0.7f;
    v9x_gl_material(&s, &l, GL_BACK_FACE_, V9X_GL_AMBIENT_AND_DIFFUSE, v,
                    1);
    v[0] = 0.0f; v[1] = 0.1f; v[2] = 0.0f; v[3] = 1.0f;
    v9x_gl_material(&s, &l, GL_BACK_FACE_, V9X_GL_EMISSION, v, 1);
    v[0] = 0.3f; v[1] = 0.3f; v[2] = 0.3f; v[3] = 1.0f;
    v9x_gl_light_model(&s, &l, V9X_GL_LIGHT_MODEL_AMBIENT, v, 1);
    f = 1.0f;
    v9x_gl_light_model(&s, &l, V9X_GL_LIGHT_MODEL_TWO_SIDE, &f, 0);
    light_cpu_sweep("two-sided", m, grey);

    /* The key says two-sided once the model does. */
    {
        V9X_R3D_TNL_KEY key;
        V9X_R3D_TNL_CONSTANTS c;

        key_from(&key, &c, m);
        LCHECK((key.flags & V9X_R3D_TNL_TWO_SIDED) != 0ul);
    }
    LCHECK(v9x_gl_state_get_error(&s) == 0u);
}

unsigned int v9x_run_gl_light_tests(void)
{
    gl_light_failures = 0u;
    test_initial();
    test_light_transform();
    test_light_limits();
    test_material_faces();
    test_key();
    test_normal_matrix();
    test_default_lit();
    test_rescale_normal();
    test_cpu_lighting();
    return gl_light_failures;
}
