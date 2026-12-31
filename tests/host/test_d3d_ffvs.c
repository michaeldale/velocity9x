/*
 * Fixed function as a vertex shader (d3d_ffvs.c) against the T&L
 * reference (r3d_tnl_ref.c): each key's program translated by vi_vs.c,
 * run in the host's GCN model on one vertex, and every output compared
 * with what the reference computes from the same vertex and constants.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gcn_sim.h"
#include "ga102_vs_check.h"
#include "velocity9x/vi_vs.h"
#include "velocity9x/vi_fetch.h"
#include "../../src/display32/d3d/d3d_ffvs.h"
#include "../../src/display32/r3d/r3d_tnl_ref.h"

static unsigned int ff_failures;
#define FCHECK(e) do { if (!(e)) { ++ff_failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define FF_TABLE_LOW     0x00400000ul
#define FF_CONSTS_AT     0x110ul
#define FF_VERTEX_AT     0x2000ul
#define FF_VERTEX_STRIDE 256ul
#define FF_DWORDS        0x1000ul
#define FF_FLOAT4        3ul

static v9x_u32 ff_memory[FF_DWORDS];
static v9x_u32 ff_code[V9X_VI_VS_WORDS_MAX];
static V9X_SM_INST ff_room[V9X_D3D_FFVS_INSTS];
static V9X_R3D_TNL_CONSTANTS ff_constants;
static V9X_R3D_TNL_INPUT ff_input;
static struct v9x_gcn_sim ff_sim;

static int ff_close(float got, float want)
{
    float d = got - want;
    float scale = want < 0.0f ? -want : want;

    if (scale < 1.0f) {
        scale = 1.0f;
    }
    return d <= 1.0e-4f * scale && d >= -1.0e-4f * scale;
}

static void ff_put(v9x_u32 at, float f)
{
    union {
        float f;
        v9x_u32 u;
    } x;

    x.f = f;
    ff_memory[at] = x.u;
}

/* Deterministic constants and a vertex: values that exercise the clamp
 * (colours past 1 and below 0) and a fog range that lands mid-way. */
static void ff_setup(void)
{
    float *block = (float *)&ff_constants;
    v9x_u32 i;

    for (i = 0u; i < V9X_R3D_TNL_VEC4S * 4u; ++i) {
        block[i] = 0.125f * (float)((i * 7u) % 13u) - 0.5f;
    }
    ff_constants.fog[0] = 1.0f;
    ff_constants.fog[1] = 9.0f;
    ff_constants.fog[2] = 0.2f;
    ff_constants.fog[3] = 1.0f / 8.0f;
    ff_constants.default_color[0][0] = 1.5f;
    ff_constants.default_color[0][1] = -0.25f;
    ff_constants.default_color[0][2] = 0.5f;
    ff_constants.default_color[0][3] = 1.0f;
    ff_constants.default_color[1][0] = 0.0f;
    ff_constants.default_color[1][1] = 0.75f;
    ff_constants.default_color[1][2] = 2.0f;
    ff_constants.default_color[1][3] = 0.0f;
    memset(&ff_input, 0, sizeof(ff_input));
    ff_input.position[0] = 1.0f;
    ff_input.position[1] = -2.0f;
    ff_input.position[2] = 3.5f;
    ff_input.position[3] = 1.0f;
    for (i = 0u; i < 4u; ++i) {
        ff_input.color[0][i] = 0.3f * (float)i - 0.2f;
        ff_input.color[1][i] = 1.25f - 0.4f * (float)i;
        ff_input.texture[0][i] = 0.5f + (float)i;
        ff_input.texture[1][i] = -1.0f + 0.25f * (float)i;
    }
}

/* Lighting constants that light the vertex: identity model-view and
 * normal rows, so the eye position is the vertex's (1, -2, 3.5) and its
 * normal (0, 0, 1); a material; a point light at (3, -1, 5); a spot at
 * (1, -2, 6) whose axis leans 37 degrees off the line to the vertex, so
 * rho is 0.8, part-way between its cone's cosines 0.9 and 0.7 (factor
 * ((0.8 - 0.7) x 5)^1 = 0.5); a directional light toward +z and +x. */
static void ff_lights(void)
{
    static const float eye_rows[4][4] = {
        { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }
    };
    V9X_R3D_TNL_LIGHT *l;
    V9X_R3D_TNL_MATERIAL *m = &ff_constants.material[0];
    v9x_u32 i;
    v9x_u32 k;

    memcpy(ff_constants.model_view, eye_rows, sizeof(eye_rows));
    for (i = 0u; i < 3u; ++i) {
        for (k = 0u; k < 4u; ++k) {
            ff_constants.normal[i][k] = eye_rows[i][k];
        }
    }
    ff_input.normal[0] = 0.0f;
    ff_input.normal[1] = 0.0f;
    ff_input.normal[2] = 1.0f;
    ff_input.normal[3] = 0.0f;
    for (k = 0u; k < 4u; ++k) {
        m->ambient[k] = 0.2f;
        m->specular[k] = 1.0f;
        ff_constants.scene_ambient[k] = 0.1f;
    }
    m->diffuse[0] = 0.8f; m->diffuse[1] = 0.6f;
    m->diffuse[2] = 0.4f; m->diffuse[3] = 0.9f;
    m->emissive[0] = 0.05f; m->emissive[1] = 0.0f;
    m->emissive[2] = 0.0f; m->emissive[3] = 0.0f;
    m->power[0] = 8.0f;
    ff_constants.viewer[0] = 0.0f;
    ff_constants.viewer[1] = 0.0f;
    ff_constants.viewer[2] = 1.0f;
    for (i = 0u; i < 3u; ++i) {
        l = &ff_constants.light[i];
        memset(l, 0, sizeof(*l));
        for (k = 0u; k < 4u; ++k) {
            l->ambient[k] = 0.05f * (float)(i + 1u);
            l->diffuse[k] = 0.5f + 0.1f * (float)i;
            l->specular[k] = 0.7f;
        }
        l->attenuation[0] = 1.0f;
        l->attenuation[1] = 0.1f;
        l->attenuation[2] = 0.01f;
        l->attenuation[3] = 100.0f;
    }
    l = &ff_constants.light[0];
    l->position[0] = 3.0f; l->position[1] = -1.0f; l->position[2] = 5.0f;
    l = &ff_constants.light[1];
    l->position[0] = 1.0f; l->position[1] = -2.0f; l->position[2] = 6.0f;
    l->direction[0] = 0.6f; l->direction[2] = -0.8f;
    l->spot[0] = 0.9f; l->spot[1] = 0.7f; l->spot[2] = 1.0f;
    l->spot[3] = 5.0f;
    l = &ff_constants.light[2];
    l->position[0] = 0.6f; l->position[2] = 0.8f;
}

/* The input register a declared v_n reads. */
static const float *ff_register(v9x_u32 n)
{
    switch (n) {
    case 0u: return ff_input.position;
    case 1u: return ff_input.normal;
    case 2u: return ff_input.color[0];
    case 3u: return ff_input.color[1];
    case 4u: return ff_input.texture[0];
    case 5u: return ff_input.texture[1];
    default: return 0;
    }
}

/* Null, or the sets the next comparison builds with. */
static const V9X_D3D_FFVS_SETS *ff_sets;
/* Null, or the two sets the reference is given in place of ff_input's. */
static const float *ff_reference;

/* The program and the reference's outputs to the GA102's translator too. */
static void ff_ga102(const char *name, const V9X_SM_PROGRAM *program,
                     const V9X_R3D_TNL_OUTPUT *want,
                     const float (*texture)[4], v9x_u32 sets,
                     const float *const *more)
{
    struct v9x_ga102_fixed_case with;
    v9x_u32 n;

    memset(&with, 0, sizeof(with));
    for (n = 0u; n < 6u; ++n) {
        with.input[n] = ff_register(n);
    }
    for (n = 0u; more != 0 && n < 3u; ++n) {
        with.input[6u + n] = more[n];
    }
    with.clip = want->clip;
    with.color = (const float (*)[4])want->color;
    with.fog = &want->fog;
    with.texture = texture;
    with.sets = sets;
    ff_failures += v9x_ga102_check_fixed(
        name, program, (const float (*)[4])&ff_constants, V9X_R3D_TNL_VEC4S,
        &with, 1.0e-4f);
    ff_failures += v9x_gf108_check_fixed(
        name, program, (const float (*)[4])&ff_constants, V9X_R3D_TNL_VEC4S,
        &with, 1.0e-4f);
}

/*
 * A pixel shader's four sets (V9X_R3D_TNL_WIDE): the reference has two, so
 * sets 2 and 3 are what it gives for the same vertex with them, and their
 * matrices, in the first two's place.
 */
static void ff_wide(const char *name, const V9X_R3D_TNL_KEY *narrow,
                    v9x_u32 matrix, v9x_u32 gen)
{
    static const float later[2][4] = {
        { 3.0f, -0.5f, 0.25f, 1.0f }, { -2.0f, 1.5f, 4.0f, 0.5f }
    };
    static V9X_R3D_TNL_CONSTANTS moved;
    const float *more[3];
    V9X_R3D_TNL_KEY wide = *narrow;
    V9X_R3D_TNL_KEY second = *narrow;
    V9X_R3D_TNL_INPUT input = ff_input;
    V9X_R3D_TNL_OUTPUT want;
    V9X_R3D_TNL_OUTPUT want23;
    V9X_SM_PROGRAM program;
    float texture[4][4];

    wide.flags |= V9X_R3D_TNL_WIDE;
    wide.texture_matrix |= matrix << 2;
    wide.texture_gen |= gen << 8;
    second.texture_matrix = matrix;
    second.texture_gen = gen;
    memset(&program, 0, sizeof(program));
    program.inst = ff_room;
    program.room = V9X_D3D_FFVS_INSTS;
    FCHECK(v9x_d3d_ffvs_build(&wide, 0, &program) == V9X_STATUS_OK);
    FCHECK(v9x_r3d_tnl_ref_vertex(narrow, &ff_constants, &input, &want) ==
           V9X_STATUS_OK);
    moved = ff_constants;
    memcpy(moved.texture, ff_constants.texture23, sizeof(moved.texture));
    memcpy(input.texture, later, sizeof(later));
    FCHECK(v9x_r3d_tnl_ref_vertex(&second, &moved, &input, &want23) ==
           V9X_STATUS_OK);
    memcpy(texture, want.texture, sizeof(want.texture));
    memcpy(texture + 2, want23.texture, sizeof(want23.texture));
    more[0] = later[0];
    more[1] = later[1];
    more[2] = 0;
    ff_ga102(name, &program, &want, (const float (*)[4])texture, 4u, more);
}

/* oPts, run by the vertex reference: size, or the vertex's own, and under
 * POINT_SCALE Direct3D's height * size * sqrt(1 / (A + B d + C d d)). */
static void ff_points(void)
{
    static const V9X_R3D_TNL_KEY plain = { V9X_R3D_TNL_MODEL_D3D7,
                                           V9X_R3D_TNL_POINT_SIZE };
    V9X_R3D_TNL_KEY key;
    V9X_SM_PROGRAM program;
    V9X_SM_CONSTANTS constants;
    V9X_SM_VS_INPUT input;
    V9X_SM_VS_OUTPUT out;
    v9x_u32 way;

    ff_constants.point[0] = 6.0f;
    ff_constants.point[1] = 1.0f;
    ff_constants.point[2] = 64.0f;
    ff_constants.point[3] = 480.0f;
    ff_constants.point_scale[0] = 1.0f;
    ff_constants.point_scale[1] = 0.5f;
    ff_constants.point_scale[2] = 0.25f;
    memset(&constants, 0, sizeof(constants));
    constants.c = (const float (*)[4])&ff_constants;
    constants.c_count = V9X_R3D_TNL_VEC4S;
    memset(&input, 0, sizeof(input));
    memcpy(input.v[0], ff_input.position, sizeof(ff_input.position));
    input.v[8][0] = 2.5f;
    for (way = 0u; way < 4u; ++way) {
        float size = (way & 1u) != 0u ? 2.5f : 6.0f;
        float eye[3];
        float d2 = 0.0f;
        v9x_u32 row;
        v9x_u32 c;

        key = plain;
        key.inputs = (way & 1u) != 0u ? V9X_R3D_TNL_IN_PSIZE : 0ul;
        key.flags |= (way & 2u) != 0u ? V9X_R3D_TNL_POINT_SCALE : 0ul;
        memset(&program, 0, sizeof(program));
        program.inst = ff_room;
        program.room = V9X_D3D_FFVS_INSTS;
        FCHECK(v9x_d3d_ffvs_build(&key, 0, &program) == V9X_STATUS_OK);
        FCHECK(v9x_sm_run_vs(&program, &constants, &input, &out) ==
               V9X_SM_OK);
        if ((way & 2u) != 0u) {
            for (row = 0u; row < 3u; ++row) {
                eye[row] = 0.0f;
                for (c = 0u; c < 4u; ++c) {
                    eye[row] += ff_constants.model_view[row][c] *
                                ff_input.position[c];
                }
                d2 += eye[row] * eye[row];
            }
            size *= 480.0f * (float)(1.0 / sqrt(
                1.0 + 0.5 * sqrt((double)d2) + 0.25 * (double)d2));
        }
        FCHECK(ff_close(out.pts, size));
    }
}

/* The key's texture_divide, by each component, with and without a matrix. */
static void ff_divide(void)
{
    static const V9X_D3D_FFVS_SETS divided = { { 0u, 1u }, { 4u, 4u }, 1u };
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_OUTPUT want;
    V9X_SM_PROGRAM program;
    v9x_u32 by;

    for (by = 1u; by < 4u; ++by) {
        memset(&key, 0, sizeof(key));
        key.model = V9X_R3D_TNL_MODEL_D3D7;
        key.texture_count = 2u;
        key.texture_matrix = 2u;
        key.texture_divide = by | (((by % 3u) + 1u) << 4);
        memset(&program, 0, sizeof(program));
        program.inst = ff_room;
        program.room = V9X_D3D_FFVS_INSTS;
        FCHECK(v9x_d3d_ffvs_build(&key, &divided, &program) ==
               V9X_STATUS_OK);
        FCHECK(v9x_r3d_tnl_ref_vertex(&key, &ff_constants, &ff_input,
                                      &want) == V9X_STATUS_OK);
        ff_ga102("divided", &program, &want,
                 (const float (*)[4])want.texture, 2u, 0);
    }
}

static void ff_compare(const char *name, const V9X_R3D_TNL_KEY *key)
{
    V9X_SM_PROGRAM program;
    V9X_R3D_TNL_OUTPUT want;
    struct v9x_vi_vs_desc desc;
    struct v9x_vi_vs_info info;
    v9x_u32 word3 = 0u;
    v9x_u32 n;
    v9x_u32 ch;
    v9x_u32 unit;
    int same = 1;

    memset(&program, 0, sizeof(program));
    program.inst = ff_room;
    program.room = V9X_D3D_FFVS_INSTS;
    FCHECK(v9x_d3d_ffvs_build(key, ff_sets, &program) == V9X_STATUS_OK);
    {
        V9X_R3D_TNL_INPUT given = ff_input;

        if (ff_reference != 0) {
            memcpy(given.texture, ff_reference, 8u * sizeof(float));
        }
        FCHECK(v9x_r3d_tnl_ref_vertex(key, &ff_constants, &given, &want) ==
               V9X_STATUS_OK);
    }
    ff_ga102(name, &program, &want, (const float (*)[4])want.texture,
             key->texture_count, 0);
    desc.defaulted = 0u;
    desc.points = 0u;
    desc.fog = 0u;
    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        desc.offset[n] = 16u * n;
    }
    if (v9x_vi_vs_build(ff_code, V9X_VI_VS_WORDS_MAX, &program, &desc,
                        &info) != V9X_STATUS_OK) {
        printf("FAIL %s: not translated\n", name);
        ++ff_failures;
        return;
    }

    memset(ff_memory, 0, sizeof(ff_memory));
    FCHECK(v9x_vi_fetch_word3(FF_FLOAT4, &word3));
    for (n = 0u; n < V9X_VI_VS_INPUTS; ++n) {
        const float *reg = ff_register(n);

        ff_memory[4u * n] = FF_TABLE_LOW + FF_VERTEX_AT;
        ff_memory[4u * n + 1u] = FF_VERTEX_STRIDE << 16;
        ff_memory[4u * n + 2u] = 1u;
        ff_memory[4u * n + 3u] = word3;
        for (ch = 0u; ch < 4u && reg != 0; ++ch) {
            ff_put(FF_VERTEX_AT / 4u + 4u * n + ch, reg[ch]);
        }
    }
    ff_memory[4u * V9X_VI_VS_TABLE_CONST_SHARP] = FF_TABLE_LOW + FF_CONSTS_AT;
    ff_memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 2u] =
        16u * V9X_VI_VS_CONSTANTS;
    ff_memory[4u * V9X_VI_VS_TABLE_CONST_SHARP + 3u] = word3;
    v9x_vi_vs_constants(&program, (const float (*)[4])&ff_constants,
                        V9X_R3D_TNL_VEC4S, ff_memory + FF_CONSTS_AT / 4u,
                        V9X_VI_VS_CONSTANTS);

    v9x_gcn_sim_reset(&ff_sim);
    ff_sim.s[0] = FF_TABLE_LOW;
    ff_sim.s[2] = FF_TABLE_LOW + FF_CONSTS_AT;
    ff_sim.memory = ff_memory;
    ff_sim.memory_low = FF_TABLE_LOW;
    ff_sim.memory_dwords = FF_DWORDS;
    ff_sim.buffer = (const v9x_u8 *)ff_memory;
    ff_sim.buffer_low = FF_TABLE_LOW;
    ff_sim.buffer_bytes = sizeof(ff_memory);
    if (!v9x_gcn_sim_run(&ff_sim, ff_code, info.words)) {
        printf("FAIL %s: the model stopped at word %lu: %s\n", name,
               (unsigned long)ff_sim.error_at,
               ff_sim.error != 0 ? ff_sim.error : "?");
        ++ff_failures;
        return;
    }
    for (ch = 0u; ch < 4u; ++ch) {
        if (!ff_close(ff_sim.pos[0][ch], want.clip[ch])) {
            printf("FAIL %s: clip.%lu %f, reference %f\n", name,
                   (unsigned long)ch, (double)ff_sim.pos[0][ch],
                   (double)want.clip[ch]);
            same = 0;
        }
        for (n = 0u; n < 2u; ++n) {
            if (!ff_close(ff_sim.param[0][n][ch], want.color[n][ch])) {
                printf("FAIL %s: colour%lu.%lu %f, reference %f\n", name,
                       (unsigned long)n, (unsigned long)ch,
                       (double)ff_sim.param[0][n][ch],
                       (double)want.color[n][ch]);
                same = 0;
            }
        }
        for (unit = 0u; unit < key->texture_count; ++unit) {
            if (!ff_close(ff_sim.param[0][2u + unit][ch],
                          want.texture[unit][ch])) {
                printf("FAIL %s: texture%lu.%lu %f, reference %f\n", name,
                       (unsigned long)unit, (unsigned long)ch,
                       (double)ff_sim.param[0][2u + unit][ch],
                       (double)want.texture[unit][ch]);
                same = 0;
            }
        }
    }
    if (!ff_close(ff_sim.param[0][10][0], want.fog)) {
        printf("FAIL %s: fog %f, reference %f\n", name,
               (double)ff_sim.param[0][10][0], (double)want.fog);
        same = 0;
    }
    if (!same) {
        ++ff_failures;
    }
}

unsigned int v9x_run_d3d_ffvs_tests(void)
{
    V9X_R3D_TNL_KEY key;
    V9X_SM_PROGRAM program;
    v9x_u32 n;

    ff_failures = 0u;
    ff_setup();

    /* Position only: defaults for both colours (clamped), no fog. */
    memset(&key, 0, sizeof(key));
    key.model = V9X_R3D_TNL_MODEL_D3D7;
    ff_compare("defaults", &key);

    /* Both colours, two sets (the second through its matrix), linear fog
     * over |z|. */
    key.inputs = V9X_R3D_TNL_IN_COLOR0 | V9X_R3D_TNL_IN_COLOR1;
    key.texture_count = 2u;
    key.texture_matrix = 2u;
    key.fog_mode = V9X_R3D_TNL_FOG_LINEAR;
    key.fog_distance = V9X_R3D_TNL_FOG_DEPTH;
    ff_compare("colours-textures-linear", &key);

    /* One set through its matrix; exp fog over the range. */
    key.inputs = V9X_R3D_TNL_IN_COLOR0;
    key.texture_count = 1u;
    key.texture_matrix = 1u;
    key.fog_mode = V9X_R3D_TNL_FOG_EXP;
    key.fog_distance = V9X_R3D_TNL_FOG_RANGE;
    ff_compare("exp-range", &key);

    /* exp2 over |z|. */
    key.fog_mode = V9X_R3D_TNL_FOG_EXP2;
    key.fog_distance = V9X_R3D_TNL_FOG_DEPTH;
    ff_compare("exp2-depth", &key);

    ff_divide();
    memset(&key, 0, sizeof(key));
    key.model = V9X_R3D_TNL_MODEL_D3D7;
    key.texture_count = 2u;
    key.texture_matrix = 1u;
    ff_wide("wide", &key, 0u, 0u);
    ff_wide("wide-matrices", &key, 3u, 0u);
    ff_wide("wide-generated", &key, 1u,
            V9X_R3D_TNL_GEN_POSITION | (V9X_R3D_TNL_GEN_REFLECTION << 4));
    ff_points();

    /* Sets of one and two components through their matrices, each with a 1
     * after its last: the reference is given them so, the program as the
     * fetch gives them, (u, 0, 0, 1) and (u, v, 0, 1). */
    {
        static const V9X_D3D_FFVS_SETS shorts = { { 0u, 1u }, { 1u, 2u } };
        static const float set[2][2][4] = {
            { { 0.75f, 0.0f, 0.0f, 1.0f }, { -1.5f, 2.25f, 0.0f, 1.0f } },
            { { 0.75f, 1.0f, 0.0f, 0.0f }, { -1.5f, 2.25f, 1.0f, 0.0f } }
        };
        V9X_R3D_TNL_INPUT kept = ff_input;

        memset(&key, 0, sizeof(key));
        key.model = V9X_R3D_TNL_MODEL_D3D7;
        key.texture_count = 2u;
        key.texture_matrix = 3u;
        memcpy(ff_input.texture, set[0], sizeof(set[0]));
        ff_reference = &set[1][0][0];
        ff_sets = &shorts;
        ff_compare("short-sets", &key);
        ff_sets = 0;
        ff_reference = 0;
        ff_input = kept;
        /* Both units from set 0: the declarations name it twice. */
        {
            static const V9X_D3D_FFVS_SETS shared = { { 0u, 0u },
                                                      { 2u, 2u } };
            v9x_u32 named = 0u;

            memset(&program, 0, sizeof(program));
            program.inst = ff_room;
            program.room = V9X_D3D_FFVS_INSTS;
            FCHECK(v9x_d3d_ffvs_build(&key, &shared, &program) ==
                   V9X_STATUS_OK);
            for (n = 0u; n < program.count; ++n) {
                if (program.inst[n].op == V9X_SM_OP_DCL &&
                    program.inst[n].imm[0] == 5u) {
                    FCHECK(program.inst[n].imm[1] == 0u);
                    ++named;
                }
            }
            FCHECK(named == 2u);
        }
    }

    /* Coordinates made from the vertex (D3DTSS_TCI_*), unlit: the eye
     * position through a matrix, as the Far Cry demo's ground has its
     * surface pattern, and the eye normal; then the reflection, with an
     * infinite viewer and a local one, the normal normalised. */
    memset(&key, 0, sizeof(key));
    key.model = V9X_R3D_TNL_MODEL_D3D7;
    key.inputs = V9X_R3D_TNL_IN_NORMAL;
    key.texture_count = 2u;
    key.texture_matrix = 1u;
    key.texture_gen = V9X_R3D_TNL_GEN_POSITION |
                      (V9X_R3D_TNL_GEN_NORMAL << 4);
    ff_input.normal[0] = 0.3f;
    ff_input.normal[1] = -0.8f;
    ff_input.normal[2] = 1.7f;
    ff_compare("generated-position-normal", &key);
    key.texture_gen = V9X_R3D_TNL_GEN_REFLECTION;
    key.flags = V9X_R3D_TNL_NORMALIZE;
    ff_compare("generated-reflection", &key);
    key.flags |= V9X_R3D_TNL_LOCAL_VIEWER;
    ff_compare("generated-reflection-local", &key);
    /* A generated set reads none of the vertex's own. */
    memset(&program, 0, sizeof(program));
    program.inst = ff_room;
    program.room = V9X_D3D_FFVS_INSTS;
    key.texture_count = 1u;
    FCHECK(v9x_d3d_ffvs_build(&key, 0, &program) == V9X_STATUS_OK);
    for (n = 0u; n < program.count; ++n) {
        FCHECK(program.inst[n].op != V9X_SM_OP_DCL ||
               program.inst[n].dst.index < 4u);
    }

    /* Lit, Direct3D's model. One directional light, a normal, the
     * material for every term, no specular. */
    ff_lights();
    memset(&key, 0, sizeof(key));
    key.model = V9X_R3D_TNL_MODEL_D3D7;
    key.flags = V9X_R3D_TNL_LIGHTING;
    key.inputs = V9X_R3D_TNL_IN_NORMAL;
    key.light_count = 1u;
    key.light_types = V9X_R3D_TNL_LIGHT_DIRECTIONAL;
    ff_compare("lit-directional", &key);

    /* The same with a generated reflection beside the lighting. */
    key.texture_count = 1u;
    key.texture_gen = V9X_R3D_TNL_GEN_REFLECTION;
    ff_compare("lit-reflection", &key);
    key.texture_count = 0u;
    key.texture_gen = 0u;

    /* Point, spot and directional with specular, a local viewer,
     * normalisation, colours as the diffuse and specular sources, fog. */
    key.flags = V9X_R3D_TNL_LIGHTING | V9X_R3D_TNL_SPECULAR |
                V9X_R3D_TNL_LOCAL_VIEWER | V9X_R3D_TNL_NORMALIZE;
    key.inputs = V9X_R3D_TNL_IN_NORMAL | V9X_R3D_TNL_IN_COLOR0 |
                 V9X_R3D_TNL_IN_COLOR1;
    key.light_count = 3u;
    key.light_types = V9X_R3D_TNL_LIGHT_POINT |
                      (V9X_R3D_TNL_LIGHT_SPOT << 2) |
                      (V9X_R3D_TNL_LIGHT_DIRECTIONAL << 4);
    key.material_sources = V9X_R3D_TNL_SOURCE_COLOR0 |
                           (V9X_R3D_TNL_SOURCE_COLOR1 << 2);
    key.fog_mode = V9X_R3D_TNL_FOG_LINEAR;
    ff_compare("lit-three-specular", &key);

    /* An infinite viewer; a colour source the vertex lacks (its default);
     * the point light past its range, and a spot from outside its cone. */
    key.flags = V9X_R3D_TNL_LIGHTING | V9X_R3D_TNL_SPECULAR;
    key.inputs = V9X_R3D_TNL_IN_NORMAL;
    key.material_sources = V9X_R3D_TNL_SOURCE_COLOR1 << 4;
    key.fog_mode = V9X_R3D_TNL_FOG_NONE;
    /* A fourth light behind the surface, (0.8, 0, -0.6): n.l < 0, so the
     * reference adds neither its diffuse nor its specular, though with
     * the infinite viewer n.h is 0.45. */
    key.light_count = 4u;
    key.light_types |= V9X_R3D_TNL_LIGHT_DIRECTIONAL << 6;
    memset(&ff_constants.light[3], 0, sizeof(ff_constants.light[3]));
    ff_constants.light[3].position[0] = 0.8f;
    ff_constants.light[3].position[2] = -0.6f;
    ff_constants.light[3].diffuse[0] = 0.5f;
    ff_constants.light[3].specular[0] = 0.9f;
    ff_constants.light[3].specular[1] = 0.9f;
    ff_constants.light[0].attenuation[3] = 0.5f;
    ff_constants.light[1].spot[0] = 0.999f;
    ff_constants.light[1].spot[1] = 0.998f;
    ff_compare("lit-out-of-range", &key);

    /* OpenGL's model and two-sided lighting are refused. */
    key.model = V9X_R3D_TNL_MODEL_GL11;
    memset(&program, 0, sizeof(program));
    program.inst = ff_room;
    program.room = V9X_D3D_FFVS_INSTS;
    FCHECK(v9x_d3d_ffvs_build(&key, 0, &program) == V9X_STATUS_UNSUPPORTED);

    printf("d3d_ffvs: %s\n", ff_failures == 0u ? "all passed" : "FAILED");
    return ff_failures;
}
