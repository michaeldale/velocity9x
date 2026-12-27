/*
 * Tests for the Direct3D 7 T&L front end (src\display32\d3d\d3d_tnl.c):
 * the untransformed vertex formats, the DX7 records as the DDK lays them
 * out, and the key and constants they make - checked field by field and,
 * for the lit cases, through the reference evaluator against Direct3D 7's
 * equations worked by hand. Those equations are the specification note's,
 * marked recalled there; the guest comparison with the runtime's own T&L
 * is what confirms them.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_tnl.h"
#include "../../src/display32/d3d/d3d_tnl_cpu.h"
#include "../../src/display32/r3d/r3d_tnl_ref.h"

static unsigned int d3d_tnl_failures;

#define DCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++d3d_tnl_failures; \
    } \
} while (0)

static v9x_u8 rec[512];
static v9x_u32 rec_used;

static int d3d_near(float a, float b)
{
    float d = a - b;

    return d < 1.0e-4f && d > -1.0e-4f;
}

static void put32(v9x_u32 value)
{
    rec[rec_used] = (v9x_u8)value;
    rec[rec_used + 1u] = (v9x_u8)(value >> 8);
    rec[rec_used + 2u] = (v9x_u8)(value >> 16);
    rec[rec_used + 3u] = (v9x_u8)(value >> 24);
    rec_used += 4u;
}

static void putf(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    put32(bits);
}

/* A SETTRANSFORM entry: the type, then sixteen floats, identity plus a
 * translation in the fourth row (Direct3D's row-vector layout). */
static void put_transform(v9x_u32 type, float tx, float ty, float tz)
{
    unsigned int r;
    unsigned int c;

    put32(type);
    for (r = 0u; r < 4u; ++r) {
        for (c = 0u; c < 4u; ++c) {
            float value = r == c ? 1.0f : 0.0f;

            if (r == 3u) {
                value = c == 0u ? tx : c == 1u ? ty : c == 2u ? tz : 1.0f;
            }
            putf(value);
        }
    }
}

/* A D3DLIGHT7 of a type with white diffuse, its position and direction,
 * range 1000, attenuation 1, 0, 0, theta 0.5 and phi 1 radians. */
static void put_light(v9x_u32 type, float px, float py, float pz, float dx,
                      float dy, float dz)
{
    unsigned int k;

    put32(type);
    for (k = 0u; k < 4u; ++k) {
        putf(1.0f);                         /* diffuse */
    }
    for (k = 0u; k < 4u; ++k) {
        putf(k == 3u ? 1.0f : 0.5f);        /* specular */
    }
    for (k = 0u; k < 4u; ++k) {
        putf(0.0f);                         /* ambient */
    }
    putf(px); putf(py); putf(pz);
    putf(dx); putf(dy); putf(dz);
    putf(1000.0f);                          /* range */
    putf(1.0f);                             /* falloff */
    putf(1.0f); putf(0.0f); putf(0.0f);     /* attenuation */
    putf(0.5f);                             /* theta */
    putf(1.0f);                             /* phi */
}

static void test_layout(void)
{
    V9X_D3D_TNL_LAYOUT layout;
    v9x_u8 source[64];
    v9x_u8 vertex[32];
    float normal[3];
    float uv1[2];
    float value;

    /* XYZ | NORMAL | DIFFUSE | TEX2: 12 + 12 + 4, two 2-float sets. */
    DCHECK(v9x_d3d_tnl_layout(0x0252ul, &layout) == 1);
    DCHECK(layout.normal == 12ul && layout.diffuse == 24ul &&
           layout.specular == V9X_D3D_TNL_ABSENT && layout.sets == 2ul &&
           layout.tex[0] == 28ul && layout.tex[1] == 36ul &&
           layout.stride == 44ul);
    /* XYZRHW is not taken; XYZB1 is, its beta before the rest; a last
     * beta of indices is not a weight. */
    DCHECK(v9x_d3d_tnl_layout(0x0144ul, &layout) == 0);
    DCHECK(v9x_d3d_tnl_layout(0x0116ul, &layout) == 1);
    DCHECK(layout.betas == 1ul && layout.normal == 16ul &&
           layout.tex[0] == 28ul && layout.stride == 36ul &&
           layout.indices == V9X_D3D_TNL_ABSENT);
    DCHECK(v9x_d3d_tnl_layout(0x1108ul, &layout) == 1);
    DCHECK(layout.betas == 1ul && layout.indices == 16ul &&
           layout.tex[0] == 20ul && layout.stride == 28ul);

    /* The vertex: w 1, the colour, set 1 for stage 0 and set 0 for 1. */
    memset(source, 0, sizeof(source));
    value = 2.0f; memcpy(source + 4, &value, 4);
    value = 0.5f; memcpy(source + 20, &value, 4);
    source[24] = 0x11u; source[27] = 0x80u;
    value = 0.25f; memcpy(source + 28, &value, 4);
    value = 0.75f; memcpy(source + 36, &value, 4);
    DCHECK(v9x_d3d_tnl_layout(0x0252ul, &layout) == 1);
    v9x_d3d_tnl_vertex(&layout, 1ul, 0ul, source, vertex, normal, uv1);
    memcpy(&value, vertex + 4, 4);
    DCHECK(value == 2.0f);
    memcpy(&value, vertex + 12, 4);
    DCHECK(value == 1.0f);
    DCHECK(vertex[16] == 0x11u && vertex[19] == 0x80u);
    DCHECK(vertex[20] == 0u && vertex[23] == 0u);
    memcpy(&value, vertex + 24, 4);
    DCHECK(value == 0.75f);
    DCHECK(uv1[0] == 0.25f && normal[2] == 0.5f);
}

/* The DX7 records as the DDK lays them out. */
static void test_records(void)
{
    V9X_D3D_TNL_STATE s;

    v9x_d3d_tnl_init(&s);
    DCHECK(s.lighting == 1ul && s.local_viewer == 1ul &&
           s.source[V9X_R3D_TNL_TERM_DIFFUSE] == 1ul &&
           s.source[V9X_R3D_TNL_TERM_SPECULAR] == 2ul && s.max_z == 1.0f);

    rec_used = 0u;
    put_transform(V9X_D3D_TNL_VIEW, 0.0f, 0.0f, 10.0f);
    put_transform(16ul, 9.0f, 9.0f, 9.0f);   /* a texture matrix: unused */
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 2ul, rec, rec_used) == 1);
    DCHECK(s.view[3][2] == 10.0f && s.world[3][2] == 0.0f);

    rec_used = 0u;
    put32(3ul); put32(2ul);
    put_light(3ul, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    put32(3ul); put32(0ul);
    put32(40ul); put32(0ul);                 /* past 31: slot 0 */
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 3ul, rec, rec_used) == 1);
    DCHECK(s.light[3].type == 3ul && s.light[3].direction[2] == 1.0f &&
           s.light[3].theta == 0.5f && s.light_enabled == 0x9ul &&
           s.light_id[0] == 40ul && s.ignored == 0ul);

    rec_used = 0u;
    putf(1.0f); putf(0.5f); putf(0.25f); putf(1.0f);     /* diffuse */
    putf(1.0f); putf(1.0f); putf(1.0f); putf(1.0f);      /* ambient */
    putf(0.0f); putf(0.0f); putf(0.0f); putf(0.0f);      /* specular */
    putf(0.0f); putf(0.0f); putf(0.0f); putf(0.0f);      /* emissive */
    putf(5.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 33ul, 1ul, rec, rec_used) == 1);
    DCHECK(s.material.diffuse[1] == 0.5f && s.material.power == 5.0f);

    rec_used = 0u;
    put32(10ul); put32(20ul); put32(300ul); put32(200ul);
    DCHECK(v9x_d3d_tnl_record(&s, 28ul, 1ul, rec, rec_used) == 1);
    rec_used = 0u;
    putf(0.25f); putf(0.75f);
    DCHECK(v9x_d3d_tnl_record(&s, 32ul, 1ul, rec, rec_used) == 1);
    DCHECK(s.viewport_set == 1ul && s.viewport[2] == 300ul &&
           s.min_z == 0.25f && s.max_z == 0.75f);
    DCHECK(v9x_d3d_tnl_record(&s, 42ul, 0ul, rec, 0ul) == 0);
}

/*
 * One directional light from the camera into the scene, direction +z, so
 * the vector toward it is -z; a face toward the camera has normal -z.
 * Diffuse = Ca Ga + Cd Ld (N.L) = (1, 1, 1) 64/255 + (1, 0.5, 0.25) 1,
 * clamped: (1, 0.750980, 0.500980), alpha Cd's 1.
 */
static void test_directional(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;

    v9x_d3d_tnl_init(&s);
    rec_used = 0u;
    put32(0ul); put32(2ul);
    put_light(3ul, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    put32(0ul); put32(0ul);
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 2ul, rec, rec_used) == 1);
    s.material.diffuse[0] = 1.0f;
    s.material.diffuse[1] = 0.5f;
    s.material.diffuse[2] = 0.25f;
    s.material.diffuse[3] = 1.0f;
    s.material.ambient[0] = s.material.ambient[1] = s.material.ambient[2] =
        1.0f;
    DCHECK(v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_AMBIENT,
                                    0x00404040ul, 1) == 1);
    /* The same value again changes nothing; a state the device does not
     * read is not its. */
    DCHECK(v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_AMBIENT,
                                    0x00404040ul, 0) == 0);
    /* Asked without applying, a new value says it would change and is
     * not kept. */
    DCHECK(v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_AMBIENT,
                                    0x00808080ul, 0) == 1 &&
           s.ambient == 0x00404040ul);
    DCHECK(v9x_d3d_tnl_render_state(&s, 7ul, 1ul, 1) == 0);
    /* XYZ | NORMAL: no colours, so the default sources fall back to the
     * material. */
    DCHECK(v9x_d3d_tnl_layout(0x0012ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);
    DCHECK(key.model == V9X_R3D_TNL_MODEL_D3D7 && key.light_count == 1ul &&
           V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 0u) ==
               V9X_R3D_TNL_LIGHT_DIRECTIONAL &&
           key.material_sources == 0ul &&
           key.inputs == V9X_R3D_TNL_IN_NORMAL &&
           (key.flags & V9X_R3D_TNL_LOCAL_VIEWER) != 0ul);
    DCHECK(c.light[0].position[2] == -1.0f && c.viewer[2] == -1.0f);

    memset(&in, 0, sizeof(in));
    in.position[3] = 1.0f;
    in.normal[2] = -1.0f;
    DCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    DCHECK(d3d_near(out.color[0][0], 1.0f) &&
           d3d_near(out.color[0][1], 0.750980f) &&
           d3d_near(out.color[0][2], 0.500980f) &&
           d3d_near(out.color[0][3], 1.0f));

    /* With the vertex's diffuse, COLOR1 is the diffuse source again. */
    DCHECK(v9x_d3d_tnl_layout(0x0052ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(V9X_R3D_TNL_SOURCE(key.material_sources,
                              V9X_R3D_TNL_TERM_DIFFUSE) ==
           V9X_R3D_TNL_SOURCE_COLOR0);
    /* COLORVERTEX off: the material for every term. */
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_COLORVERTEX, 0ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.material_sources == 0ul);
}

/* Transforms: world after view after projection, as rows for column
 * vectors; a light through the view matrix into eye space. */
static void test_transforms(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;

    v9x_d3d_tnl_init(&s);
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLD, 1.0f, 2.0f, 3.0f);
    put_transform(V9X_D3D_TNL_VIEW, 0.0f, 0.0f, 10.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 2ul, rec, rec_used) == 1);
    rec_used = 0u;
    put32(1ul); put32(2ul);
    put_light(1ul, 4.0f, 5.0f, 6.0f, 0.0f, 0.0f, 1.0f);
    put32(1ul); put32(0ul);
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 2ul, rec, rec_used) == 1);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_LIGHTING, 0ul, 1);
    DCHECK(v9x_d3d_tnl_layout(0x0002ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.flags == 0ul && key.light_count == 0ul && key.inputs == 0ul);
    memset(&in, 0, sizeof(in));
    in.position[3] = 1.0f;
    DCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    DCHECK(out.clip[0] == 1.0f && out.clip[1] == 2.0f &&
           out.clip[2] == 13.0f && out.clip[3] == 1.0f);
    /* Unlit without colours: white and transparent black. */
    DCHECK(out.color[0][0] == 1.0f && out.color[0][3] == 1.0f &&
           out.color[1][0] == 0.0f && out.color[1][3] == 0.0f);

    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_LIGHTING, 1ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.light_count == 1ul &&
           V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 0u) ==
               V9X_R3D_TNL_LIGHT_POINT);
    DCHECK(c.light[0].position[0] == 4.0f &&
           c.light[0].position[2] == 16.0f &&
           c.light[0].attenuation[3] == 1000.0f);
}

/* A spot's cone constants from theta 0.5 and phi 1 radians. */
static void test_spot(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;

    v9x_d3d_tnl_init(&s);
    rec_used = 0u;
    put32(0ul); put32(2ul);
    put_light(2ul, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f);
    put32(0ul); put32(0ul);
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 2ul, rec, rec_used) == 1);
    DCHECK(v9x_d3d_tnl_layout(0x0012ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 0u) ==
           V9X_R3D_TNL_LIGHT_SPOT);
    /* cos 0.25 = 0.968912, cos 0.5 = 0.877583, and 1 / their difference
     * 10.94933. */
    DCHECK(d3d_near(c.light[0].spot[0], 0.968912f) &&
           d3d_near(c.light[0].spot[1], 0.877583f) &&
           c.light[0].spot[2] == 1.0f &&
           d3d_near(c.light[0].spot[3] / 10.94933f, 1.0f));
    DCHECK(c.light[0].direction[2] == 1.0f);
}

/* Fog: vertex fog by its mode and distance; table fog only under a
 * W-friendly projection, by eye depth; otherwise none, counted. */
static void test_fog(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;

    v9x_d3d_tnl_init(&s);
    DCHECK(v9x_d3d_tnl_layout(0x0002ul, &layout) == 1);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_FOGENABLE, 1ul, 1);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_FOGVERTEXMODE, 3ul, 1);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_RANGEFOGENABLE, 1ul, 1);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_FOGSTART,
                                   0x40000000ul, 1);   /* 2.0 */
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_FOGEND,
                                   0x41200000ul, 1);   /* 10.0 */
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.fog_mode == V9X_R3D_TNL_FOG_LINEAR &&
           key.fog_distance == V9X_R3D_TNL_FOG_RANGE &&
           c.fog[0] == 2.0f && c.fog[1] == 10.0f &&
           d3d_near(c.fog[3], 0.125f));

    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_FOGTABLEMODE, 1ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.fog_mode == V9X_R3D_TNL_FOG_NONE && s.ignored == 1ul);
    s.projection[2][3] = 1.0f;
    s.projection[3][3] = 0.0f;
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.fog_mode == V9X_R3D_TNL_FOG_EXP &&
           key.fog_distance == V9X_R3D_TNL_FOG_DEPTH);
}

/* DirectX 8's world matrix (256), a texture matrix with its flags, a
 * projected count, and generation; the sets' key and constants. */
static void test_texture_sets(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT out;

    v9x_d3d_tnl_init(&s);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_LIGHTING, 0ul, 1);
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLDMATRIX(0ul), 1.0f, 2.0f, 3.0f);
    put_transform(V9X_D3D_TNL_TEXTURE0 + 1ul, 0.25f, 0.5f, 0.0f);
    put_transform(V9X_D3D_TNL_WORLDMATRIX(2ul), 7.0f, 0.0f, 0.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 3ul, rec, rec_used) == 1);
    DCHECK(s.world[3][0] == 1.0f && s.world[3][2] == 3.0f);
    DCHECK(s.texture[1][3][1] == 0.5f && s.world_blend[1][3][0] == 7.0f);

    /* XYZ | TEX1: nothing named for the sets yet. */
    DCHECK(v9x_d3d_tnl_layout(0x0102ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.texture_count == 1ul && key.texture_matrix == 0ul &&
           key.texture_gen == 0ul && key.texture_divide == 0ul);
    DCHECK(c.model_view[0][3] == 1.0f && c.model_view[2][3] == 3.0f);

    /* Stage 1 transformed with COUNT2: the key names set 1, and its rows
     * are the matrix's columns - (u, v, 1, 0) picks up row 3's
     * translation only through w, so 2D scrolls use row 2 (_31, _32). */
    DCHECK(v9x_d3d_tnl_stage_state(&s, 1ul, 24ul, 2ul, 0) == 1);
    DCHECK(v9x_d3d_tnl_stage_state(&s, 1ul, 24ul, 2ul, 1) == 1);
    DCHECK(v9x_d3d_tnl_stage_state(&s, 1ul, 24ul, 2ul, 1) == 0);
    DCHECK(v9x_d3d_tnl_stage_state(&s, 8ul, 24ul, 2ul, 1) == 0);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.texture_count == 2ul && key.texture_matrix == 2ul &&
           key.texture_divide == 0ul);
    DCHECK(c.texture[1][0][3] == 0.25f && c.texture[1][1][3] == 0.5f &&
           c.texture[1][0][0] == 1.0f && c.texture[0][2][2] == 1.0f);
    DCHECK(v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);

    /* Stage 0 projected over three: divided by z. */
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 24ul, 0x103ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.texture_matrix == 3ul &&
           V9X_R3D_TNL_DIVIDE(key.texture_divide, 0u) == 2ul &&
           V9X_R3D_TNL_DIVIDE(key.texture_divide, 1u) == 0ul);
    memset(&in, 0, sizeof(in));
    in.position[3] = 1.0f;
    in.texture[0][0] = 3.0f;
    in.texture[0][1] = 6.0f;
    in.texture[0][2] = 1.5f;
    in.texture[0][3] = 1.0f;
    DCHECK(v9x_r3d_tnl_ref_vertex(&key, &c, &in, &out) == V9X_STATUS_OK);
    DCHECK(out.texture[0][0] == 2.0f && out.texture[0][1] == 4.0f);

    /* Stage 0 generates the reflection: unlit, it still names the local
     * viewer Direct3D defaults to; a sphere map is counted, not named. */
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 24ul, 0ul, 1);
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 11ul, 0x30000ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(V9X_R3D_TNL_GEN(key.texture_gen, 0u) ==
               V9X_R3D_TNL_GEN_REFLECTION &&
           (key.flags & V9X_R3D_TNL_LOCAL_VIEWER) != 0ul &&
           (key.flags & V9X_R3D_TNL_LIGHTING) == 0ul);
    DCHECK(v9x_r3d_tnl_key_check(&key) == V9X_STATUS_OK);
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 11ul, 0x40000ul, 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.texture_gen == 0ul &&
           (s.ignored_reasons & V9X_D3D_TNL_IGNORED_TEXGEN) != 0ul);
}

/* The CPU path: one vertex through world, a perspective projection and
 * the viewport; its colour, a set chosen by index, a generated set through
 * a matrix; and a triangle clipped at the near plane. */
static void test_cpu(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_D3D_TNL_CPU cpu;
    V9X_D3D_TNL_CPU_VERTEX v[3];
    V9X_D3D_TNL_CPU_VERTEX clipped[V9X_D3D_TNL_CPU_CLIP_MAX];
    v9x_u8 source[3][36];
    v9x_u8 out[V9X_D3D_TNL_CPU_STRIDE];
    float value;
    v9x_u32 n;
    v9x_u32 i;

    v9x_d3d_tnl_init(&s);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_LIGHTING, 0ul, 1);
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLDMATRIX(0ul), 0.0f, 0.0f, 5.0f);
    /* Texture 1: (u, v, 1, 0) picks up row 2 as a translation. */
    put32(V9X_D3D_TNL_TEXTURE0 + 1ul);
    for (i = 0u; i < 16u; ++i) {
        putf(i == 0u || i == 5u || i == 10u || i == 15u ? 1.0f
             : i == 8u ? 0.5f : i == 9u ? -0.25f : 0.0f);
    }
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 2ul, rec, rec_used) == 1);
    /* zn 1, zf 11: z' = 1.1 z - 1.1, w = z. */
    s.projection[2][2] = 1.1f;
    s.projection[2][3] = 1.0f;
    s.projection[3][2] = -1.1f;
    s.projection[3][3] = 0.0f;
    /* Stage 0 samples set 1; stage 1 set 0 through its matrix. */
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 11ul, 1ul, 1);
    (void)v9x_d3d_tnl_stage_state(&s, 1ul, 11ul, 0ul, 1);
    (void)v9x_d3d_tnl_stage_state(&s, 1ul, 24ul, 2ul, 1);

    /* XYZ | DIFFUSE | TEX2: 12 + 4 + 8 + 8. */
    DCHECK(v9x_d3d_tnl_layout(0x0242ul, &layout) == 1);
    DCHECK(layout.stride == 32ul);
    memset(source, 0, sizeof(source));
    value = 1.0f; memcpy(source[0], &value, 4);
    value = 2.0f; memcpy(source[0] + 4, &value, 4);
    source[0][14] = 0xffu;             /* red */
    source[0][15] = 0x80u;             /* alpha */
    value = 0.5f; memcpy(source[0] + 16, &value, 4);
    value = 0.125f; memcpy(source[0] + 20, &value, 4);
    value = 0.25f; memcpy(source[0] + 24, &value, 4);
    value = 0.75f; memcpy(source[0] + 28, &value, 4);
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 1.0f) && d3d_near(v[0].clip[1], 2.0f) &&
           d3d_near(v[0].clip[2], 4.4f) && d3d_near(v[0].clip[3], 5.0f));
    DCHECK(v[0].set[0][0] == 0.25f && v[0].set[0][1] == 0.75f &&
           v[0].set[0][2] == 1.0f && v[0].set[0][3] == 0.0f);
    DCHECK(d3d_near(v[0].set[1][0], 1.0f) &&
           d3d_near(v[0].set[1][1], -0.125f) &&
           d3d_near(v[0].set[1][2], 1.0f));
    v9x_d3d_tnl_cpu_emit(&cpu, &v[0], out);
    memcpy(&value, out, 4);
    DCHECK(d3d_near(value, 384.0f));
    memcpy(&value, out + 4, 4);
    DCHECK(d3d_near(value, 144.0f));
    memcpy(&value, out + 8, 4);
    DCHECK(d3d_near(value, 0.88f));
    memcpy(&value, out + 12, 4);
    DCHECK(d3d_near(value, 0.2f));
    memcpy(&value, out + 16, 4);
    DCHECK(value == 1.0f);                    /* POINTSIZE */
    DCHECK(out[20] == 0u && out[21] == 0u && out[22] == 0xffu &&
           out[23] == 0x80u);
    memcpy(&value, out + 28, 4);
    DCHECK(value == 0.25f);

    /* Generated: stage 0 the eye position. */
    (void)v9x_d3d_tnl_stage_state(&s, 0ul, 11ul, 0x20000ul, 1);
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].set[0][0], 1.0f) && d3d_near(v[0].set[0][2], 5.0f) &&
           v[0].set[0][3] == 1.0f);

    /* A triangle with one corner behind the eye (world z -5 + 5 = 0.5 -
     * ... ): clipped to four corners, all at z >= 0. */
    value = 0.0f;
    for (i = 1u; i < 3u; ++i) {
        memcpy(source[i], source[0], 32u);
    }
    value = -4.5f; memcpy(source[1] + 8, &value, 4);   /* z 0.5: behind zn */
    value = 3.0f; memcpy(source[2], &value, 4);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[1], &v[1]);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[2], &v[2]);
    DCHECK(v[1].clip[2] < 0.0f);
    n = v9x_d3d_tnl_cpu_clip(&cpu, &v[0], &v[1], &v[2], clipped);
    DCHECK(n == 4ul);
    for (i = 0u; i < n; ++i) {
        DCHECK(clipped[i].clip[2] >= -1.0e-5f &&
               clipped[i].clip[2] <= clipped[i].clip[3]);
    }
    /* All behind: nothing; all inside: the corners as they are. */
    n = v9x_d3d_tnl_cpu_clip(&cpu, &v[1], &v[1], &v[1], clipped);
    DCHECK(n == 0ul);
    n = v9x_d3d_tnl_cpu_clip(&cpu, &v[0], &v[2], &v[0], clipped);
    DCHECK(n == 3ul && clipped[1].clip[0] == v[2].clip[0]);

    /* Blending: XYZB1, world x + 2 and WORLD1 x + 4 weighted 0.25 and
     * 0.75, so x + 3.5; one weight only when VERTEXBLEND says so. */
    v9x_d3d_tnl_init(&s);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_LIGHTING, 0ul, 1);
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLDMATRIX(0ul), 2.0f, 0.0f, 0.0f);
    put_transform(V9X_D3D_TNL_WORLDMATRIX(1ul), 4.0f, 0.0f, 0.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 2ul, rec, rec_used) == 1);
    DCHECK(v9x_d3d_tnl_layout(0x0006ul, &layout) == 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 0ul);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_VERTEXBLEND, 1ul, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 1ul);
    memset(source, 0, sizeof(source));
    value = 1.0f; memcpy(source[0], &value, 4);
    value = 0.25f; memcpy(source[0] + 12, &value, 4);
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 4.5f) && d3d_near(v[0].clip[3], 1.0f));

    /* By index: XYZB2 with LASTBETA_UBYTE4, one weight and indices 200
     * and 7, matrices x + 10 and x + 6: 0.25 * 11 + 0.75 * 7 = 8. Off,
     * the weight blends the world and WORLD1 again. */
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLDMATRIX(200ul), 10.0f, 0.0f, 0.0f);
    put_transform(V9X_D3D_TNL_WORLDMATRIX(7ul), 6.0f, 0.0f, 0.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 2ul, rec, rec_used) == 1);
    DCHECK(v9x_d3d_tnl_layout(0x1008ul, &layout) == 1);
    source[0][16] = 200u;
    source[0][17] = 7u;
    DCHECK(!v9x_d3d_tnl_indexed(&s, &layout));
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 4.5f));
    (void)v9x_d3d_tnl_render_state(
        &s, V9X_D3D_TNL_RS_INDEXEDVERTEXBLENDENABLE, 1ul, 1);
    DCHECK(v9x_d3d_tnl_indexed(&s, &layout) && v9x_d3d_tnl_blends(&s, &layout));
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 8.0f) && d3d_near(v[0].clip[3], 1.0f));
    /* 0WEIGHTS: index 0's matrix alone, x + 10; a new matrix 200 is read
     * anew. Without the indices' format nothing is indexed. */
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_VERTEXBLEND,
                                   V9X_D3D_TNL_VBF_0WEIGHTS, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 0ul &&
           v9x_d3d_tnl_blends(&s, &layout));
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 11.0f));
    rec_used = 0u;
    put_transform(V9X_D3D_TNL_WORLDMATRIX(200ul), 20.0f, 0.0f, 0.0f);
    DCHECK(v9x_d3d_tnl_record(&s, 36ul, 1ul, rec, rec_used) == 1);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 21.0f));
    /* DirectX 8's runtime takes LASTBETA_UBYTE4 off the format it
     * sends: XYZB2 alone, its last beta the indices while indexed
     * blending is on, and a weight again once it is off. */
    DCHECK(v9x_d3d_tnl_layout(0x0008ul, &layout) == 1);
    DCHECK(v9x_d3d_tnl_indices(&s, &layout) == 16ul &&
           v9x_d3d_tnl_indexed(&s, &layout));
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 21.0f));
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_VERTEXBLEND, 1ul, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 1ul);
    v9x_d3d_tnl_cpu_setup(&cpu, &s, &layout, 0.0f, 0.0f, 640.0f, 480.0f);
    v9x_d3d_tnl_cpu_vertex(&cpu, source[0], &v[0]);
    DCHECK(d3d_near(v[0].clip[0], 0.25f * 21.0f + 0.75f * 7.0f));
    (void)v9x_d3d_tnl_render_state(
        &s, V9X_D3D_TNL_RS_INDEXEDVERTEXBLENDENABLE, 0ul, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 1ul &&
           v9x_d3d_tnl_indices(&s, &layout) == V9X_D3D_TNL_ABSENT);
    (void)v9x_d3d_tnl_render_state(&s, V9X_D3D_TNL_RS_VERTEXBLEND, 2ul, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 2ul);
    DCHECK(v9x_d3d_tnl_layout(0x0006ul, &layout) == 1);
    (void)v9x_d3d_tnl_render_state(
        &s, V9X_D3D_TNL_RS_INDEXEDVERTEXBLENDENABLE, 1ul, 1);
    DCHECK(v9x_d3d_tnl_weights(&s, &layout) == 0ul &&
           v9x_d3d_tnl_indexed(&s, &layout));
    DCHECK(v9x_d3d_tnl_layout(0x0002ul, &layout) == 1);
    DCHECK(!v9x_d3d_tnl_blends(&s, &layout));
}

/* Light indices past the slots: each gets a slot of its own, and a light
 * disabled frees its slot for a new index when every slot is taken. */
static void test_light_ids(void)
{
    V9X_D3D_TNL_STATE s;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS c;
    v9x_u32 i;

    v9x_d3d_tnl_init(&s);
    rec_used = 0u;
    put32(1000ul); put32(2ul);
    put_light(3ul, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
    put32(1000ul); put32(0ul);
    put32(70000ul); put32(2ul);
    put_light(1ul, 1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 1.0f);
    put32(70000ul); put32(0ul);
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 4ul, rec, rec_used) == 1);
    DCHECK(s.ignored == 0ul && s.light_enabled == 0x3ul);
    DCHECK(v9x_d3d_tnl_layout(0x0012ul, &layout) == 1);
    v9x_d3d_tnl_key(&s, &layout, &key, &c);
    DCHECK(key.light_count == 2ul &&
           V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 0u) ==
               V9X_R3D_TNL_LIGHT_DIRECTIONAL &&
           V9X_R3D_TNL_LIGHT_TYPE(key.light_types, 1u) ==
               V9X_R3D_TNL_LIGHT_POINT);

    /* Light 1000 disabled; 32 more indices fill the slots, the last one
     * into 1000's. */
    rec_used = 0u;
    put32(1000ul); put32(1ul);
    DCHECK(v9x_d3d_tnl_record(&s, 34ul, 1ul, rec, rec_used) == 1);
    rec_used = 0u;
    for (i = 0u; i < 31u; ++i) {
        put32(2000ul + i);
    }
    DCHECK(v9x_d3d_tnl_record(&s, 35ul, 31ul, rec, rec_used) == 1);
    DCHECK(s.ignored == 0ul && s.light_used == 0xfffffffful);
    rec_used = 0u;
    put32(3000ul);
    DCHECK(v9x_d3d_tnl_record(&s, 35ul, 1ul, rec, rec_used) == 1);
    DCHECK(s.ignored == 0ul && s.light_id[0] == 3000ul);
}

unsigned int v9x_run_d3d_tnl_tests(void)
{
    d3d_tnl_failures = 0u;
    test_layout();
    test_records();
    test_directional();
    test_transforms();
    test_spot();
    test_fog();
    test_texture_sets();
    test_cpu();
    test_light_ids();
    return d3d_tnl_failures;
}
