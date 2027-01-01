/*
 * The Direct3D core's pixel shader state (src\display32\d3d\d3d_ps.h):
 * the shader table, the constants, the per-stage terms a shader reads,
 * and the wide vertex. Step 5b of docs\plans\haswell-ddi8-pixel-shaders.md.
 */
#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_ps.h"
#include "velocity9x/r3d_vs11.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* D3DFVF bits (d3d8types.h). */
#define FVF_XYZRHW   0x004ul
#define FVF_DIFFUSE  0x040ul
#define FVF_SPECULAR 0x080ul
#define FVF_TEX(n)   ((v9x_u32)(n) << 8)
/* D3DFVF_TEXCOORDSIZEn(set): 3 floats 1, 4 floats 2, 1 float 3. */
#define FVF_SIZE3(set) (1ul << (16 + 2 * (set)))
#define FVF_SIZE4(set) (2ul << (16 + 2 * (set)))
#define FVF_SIZE1(set) (3ul << (16 + 2 * (set)))

static v9x_u32 bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

static void stage_tests(void)
{
    V9X_D3D_PS_STAGE stage;

    v9x_d3d_ps_stage_reset(&stage, 2u);
    CHECK(stage.texture == 0ul && stage.texcoord == 2ul &&
          stage.min_filter == 1ul && stage.mag_filter == 1ul &&
          stage.mip_filter == 0ul && stage.address_u == 1ul &&
          stage.address_v == 1ul && stage.bump[0] == 0.0f &&
          stage.lscale == 0.0f && stage.transform == 0ul);

    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_TEXTUREMAP, 7ul));
    /* SRGBTEXTURE, off until it is set and again by 0. */
    CHECK(stage.srgb == 0ul);
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_SRGBTEXTURE, 1ul) &&
          stage.srgb == 1ul);
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_SRGBTEXTURE, 0ul) &&
          stage.srgb == 0ul);
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVMAT00,
                                 bits(0.25f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVMAT01,
                                 bits(-0.5f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVMAT10,
                                 bits(0.125f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVMAT11,
                                 bits(2.0f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVLSCALE,
                                 bits(0.75f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BUMPENVLOFFSET,
                                 bits(0.1f)));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_TEXCOORDINDEX,
                                 0x00010003ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_ADDRESS, 3ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_ADDRESSV, 2ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_MINFILTER, 2ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_MAGFILTER, 2ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_MIPFILTER, 1ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_TRANSFORMFLAGS,
                                 0x102ul));
    CHECK(stage.texture == 7ul && stage.bump[0] == 0.25f &&
          stage.bump[1] == -0.5f && stage.bump[2] == 0.125f &&
          stage.bump[3] == 2.0f && stage.lscale == 0.75f &&
          stage.loffset == 0.1f && stage.texcoord == 0x00010003ul &&
          stage.address_u == 3ul && stage.address_v == 2ul &&
          stage.min_filter == 2ul && stage.mag_filter == 2ul &&
          stage.mip_filter == 1ul && stage.transform == 0x102ul);
    /* COLOROP and the like are the fixed-function path's, not read here. */
    CHECK(!v9x_d3d_ps_stage_state(&stage, 1ul, 4ul));
    /* 5f2: MIPMAPLODBIAS (19), a float's bits kept as sent; 0 after a
     * reset. */
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_MIPMAPLODBIAS,
                                 bits(-1.5f)));
    CHECK(stage.lod_bias == bits(-1.5f));
    /* 5f3: BORDERCOLOR (15) and MAXANISOTROPY (21) per stage; a reset
     * gives transparent black and 1. */
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_BORDERCOLOR,
                                 0xff2060a0ul));
    CHECK(v9x_d3d_ps_stage_state(&stage, V9X_D3D_PS_TSS_MAXANISOTROPY,
                                 16ul));
    CHECK(stage.border == 0xff2060a0ul && stage.max_aniso == 16ul);
    v9x_d3d_ps_stage_reset(&stage, 0u);
    CHECK(stage.lod_bias == 0ul && stage.border == 0ul &&
          stage.max_aniso == 1ul);
}

static void constant_tests(void)
{
    float c[8][4];
    v9x_u32 values[12];
    V9X_D3D_PS_STAGE stage[V9X_D3D_PS_STAGES];
    V9X_PS11_ENV env;
    v9x_u32 i;

    memset(c, 0, sizeof(c));
    for (i = 0ul; i < 12ul; ++i) {
        values[i] = bits(0.5f + (float)i);
    }
    /* c6 and c7 written; the third register (c8) is not kept. */
    v9x_d3d_ps_set_constants(c, 6ul, 3ul, values);
    CHECK(c[6][0] == 0.5f && c[6][3] == 3.5f && c[7][0] == 4.5f &&
          c[7][3] == 7.5f && c[5][3] == 0.0f);
    /* A first register past c7 writes nothing. */
    v9x_d3d_ps_set_constants(c, 9ul, 1ul, values);
    CHECK(c[0][0] == 0.0f);

    for (i = 0ul; i < V9X_D3D_PS_STAGES; ++i) {
        v9x_d3d_ps_stage_reset(&stage[i], i);
    }
    stage[1].bump[1] = -0.25f;
    stage[1].lscale = 0.5f;
    stage[1].loffset = 0.2f;
    stage[2].transform = V9X_D3D_PS_TTFF_PROJECTED | 3ul;
    v9x_d3d_ps_env(c, stage, 0x8ul, &env);
    CHECK(env.c[6][0] == 0.5f && env.c[7][3] == 7.5f);
    CHECK(env.bump[1][1] == -0.25f && env.luminance[1][0] == 0.5f &&
          env.luminance[1][1] == 0.2f);
    CHECK(env.cube == 0x8ul && env.projected == 0x4ul);
}

static void wide_tests(void)
{
    V9X_DP2_FVF layout;
    V9X_D3D_PS_STAGE stage[V9X_D3D_PS_STAGES];
    v9x_u32 vertex[16];
    float out[V9X_D3D_PS_WIDE_FLOATS];
    v9x_u32 i;

    /* XYZRHW, diffuse, specular, set 0 two floats, set 1 three, set 2
     * four, set 3 one: 4 + 1 + 1 + 2 + 3 + 4 + 1 = 16 dwords. */
    CHECK(v9x_dp2_fvf_layout(FVF_XYZRHW | FVF_DIFFUSE | FVF_SPECULAR |
                                 FVF_TEX(4) | FVF_SIZE3(1) | FVF_SIZE4(2) |
                                 FVF_SIZE1(3),
                             &layout));
    CHECK(layout.stride == 64ul);
    vertex[0] = bits(10.0f);
    vertex[1] = bits(20.0f);
    vertex[2] = bits(0.5f);
    vertex[3] = bits(0.25f);
    vertex[4] = 0x80ff4000ul;   /* A 80h, R FFh, G 40h, B 00h */
    vertex[5] = 0x00102030ul;
    for (i = 6ul; i < 16ul; ++i) {
        vertex[i] = bits(0.1f * (float)i);
    }
    for (i = 0ul; i < V9X_D3D_PS_STAGES; ++i) {
        v9x_d3d_ps_stage_reset(&stage[i], i);
    }
    /* Stage 1 reads set 2, stage 2 reads a set the vertex lacks. */
    stage[1].texcoord = 2ul;
    stage[2].texcoord = 0x00010006ul;
    v9x_d3d_ps_wide_vertex(&layout, stage, (const v9x_u8 *)vertex, out);
    CHECK(out[0] == 10.0f && out[1] == 20.0f && out[2] == 0.5f &&
          out[3] == 0.25f);
    CHECK(out[4] == 1.0f && bits(out[5]) == bits(64.0f / 255.0f) &&
          out[6] == 0.0f && bits(out[7]) == bits(128.0f / 255.0f));
    CHECK(bits(out[8]) == bits(16.0f / 255.0f) &&
          bits(out[9]) == bits(32.0f / 255.0f) &&
          bits(out[10]) == bits(48.0f / 255.0f) && out[11] == 0.0f);
    /* Stage 0: set 0's two floats (dwords 6, 7), then 0 and 1. */
    CHECK(bits(out[12]) == vertex[6] && bits(out[13]) == vertex[7] &&
          out[14] == 0.0f && out[15] == 1.0f);
    /* Stage 1: set 2's four (dwords 11-14). */
    CHECK(bits(out[16]) == vertex[11] && bits(out[17]) == vertex[12] &&
          bits(out[18]) == vertex[13] && bits(out[19]) == vertex[14]);
    /* Stage 2: no set 6. */
    CHECK(out[20] == 0.0f && out[21] == 0.0f && out[22] == 0.0f &&
          out[23] == 1.0f);
    /* Stage 3: set 3's one float (dword 15). */
    CHECK(bits(out[24]) == vertex[15] && out[25] == 0.0f &&
          out[26] == 0.0f && out[27] == 1.0f);

    /* No colours: diffuse opaque white, specular black with alpha 1, the
     * FF000000h d3d_dp2.c gives the fixed-function vertex: no fog. */
    CHECK(v9x_dp2_fvf_layout(FVF_XYZRHW | FVF_TEX(1), &layout));
    v9x_d3d_ps_wide_vertex(&layout, stage, (const v9x_u8 *)vertex, out);
    CHECK(out[4] == 1.0f && out[5] == 1.0f && out[6] == 1.0f &&
          out[7] == 1.0f && out[8] == 0.0f && out[10] == 0.0f &&
          out[11] == 1.0f);
}

/* ps.1.1: tex t0; mov r0, t0. */
static const v9x_u32 shader_ok[] = {
    0xffff0101ul,
    66ul, 0xb00f0000ul,
    1ul, 0x800f0000ul, 0xb0e40000ul,
    0x0000fffful
};
/* ps.1.4: refused. */
static const v9x_u32 shader_14[] = { 0xffff0104ul, 0x0000fffful };

static void table_tests(void)
{
    static V9X_D3D_PS_SHADER table[3];
    v9x_u32 serial = 0ul;
    int a;
    int b;
    const V9X_D3D_PS_SHADER *found;
    v9x_u32 first;

    memset(table, 0, sizeof(table));
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 5ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_PS11_OK);
    found = v9x_d3d_ps_find(table, 3ul, &a, 5ul);
    CHECK(found != 0 && found->serial != 0ul && found->program.samples == 1ul);
    first = found != 0 ? found->serial : 0ul;
    /* The same handle on another context is another shader. */
    CHECK(v9x_d3d_ps_find(table, 3ul, &b, 5ul) == 0);
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &b, 5ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_PS11_OK);
    found = v9x_d3d_ps_find(table, 3ul, &b, 5ul);
    CHECK(found != 0 && found->serial != first);
    /* Refused programs create nothing. */
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 6ul, shader_14, 2ul) ==
          V9X_PS11_VERSION);
    CHECK(v9x_d3d_ps_find(table, 3ul, &a, 6ul) == 0);
    /* Re-creating a live handle replaces it with a new serial. */
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 5ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_PS11_OK);
    found = v9x_d3d_ps_find(table, 3ul, &a, 5ul);
    CHECK(found != 0 && found->serial != first);
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 7ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_PS11_OK);
    /* Three live shaders fill three slots. */
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 8ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_D3D_PS_FULL);
    v9x_d3d_ps_delete(table, 3ul, &a, 7ul);
    CHECK(v9x_d3d_ps_find(table, 3ul, &a, 7ul) == 0);
    CHECK(v9x_d3d_ps_create(table, 3ul, &serial, &a, 8ul, shader_ok,
                            sizeof(shader_ok) / 4u) == V9X_PS11_OK);
    v9x_d3d_ps_forget(table, 3ul, &a);
    CHECK(v9x_d3d_ps_find(table, 3ul, &a, 5ul) == 0 &&
          v9x_d3d_ps_find(table, 3ul, &a, 8ul) == 0 &&
          v9x_d3d_ps_find(table, 3ul, &b, 5ul) != 0);
}

/* D3DTEXTUREOP and D3DTA (d3d8types.h). */
#define TOP_DISABLE    1ul
#define TOP_SELECT1    2ul
#define TOP_SELECT2    3ul
#define TOP_MODULATE   4ul
#define TOP_MODULATE2X 5ul
#define TOP_ADD        7ul
#define TOP_ADDSIGNED  8ul
#define TOP_SUBTRACT   10ul
#define TOP_ADDSMOOTH  11ul
#define TOP_BLENDDIFFUSEALPHA 12ul
#define TOP_BLENDTEXTUREALPHA 13ul
#define TOP_BLENDCURRENTALPHA 16ul
#define TOP_MODALPHA_ADDCOLOR 18ul
#define TOP_BLENDFACTORALPHA 14ul
#define TOP_BLENDCURRENTALPHA 16ul
#define TOP_MODULATEALPHA_ADDCOLOR 18ul
#define TOP_BUMPENVMAP 22ul
#define TOP_BUMPENVMAPLUMINANCE 23ul
#define TOP_DOT3       24ul
#define TOP_MULTIPLYADD 25ul
#define TA_DIFFUSE     0ul
#define TA_CURRENT     1ul
#define TA_TEXTURE     2ul
#define TA_TFACTOR     3ul
#define TA_COMPLEMENT  0x10ul

static void ff_stage(V9X_D3D_STATE_STAGE *s, v9x_u32 cop, v9x_u32 c1,
                     v9x_u32 c2, v9x_u32 aop, v9x_u32 a1, v9x_u32 a2)
{
    s->color_op = cop;
    s->color_arg1 = c1;
    s->color_arg2 = c2;
    s->alpha_op = aop;
    s->alpha_arg1 = a1;
    s->alpha_arg2 = a2;
    /* Direct3D's default for both third arguments. */
    s->color_arg0 = TA_CURRENT;
    s->alpha_arg0 = TA_CURRENT;
}

/* Stages 0 and 1 through the generator's array form: `two` draws both. */
static v9x_u32 fixed2(const V9X_D3D_STATE_STAGE *s0,
                      const V9X_D3D_STATE_STAGE *s1, int two, int specular,
                      v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS])
{
    V9X_D3D_STATE_STAGE stages[2];

    stages[0] = *s0;
    stages[1] = *s1;
    return v9x_d3d_ps_fixed(stages, two ? 2ul : 1ul, specular, tokens);
}

static int needs2(const V9X_D3D_STATE_STAGE *s0,
                  const V9X_D3D_STATE_STAGE *s1, int two)
{
    V9X_D3D_STATE_STAGE stages[2];

    stages[0] = *s0;
    stages[1] = *s1;
    return v9x_d3d_ps_fixed_needs(stages, two ? 2ul : 1ul);
}

/* Stage 0's texel and stage 1's, distinct in every channel. */
static void ff_sample(void *user, v9x_u32 stage, v9x_u32 count,
                      const float *coords, float rgba[4])
{
    (void)user;
    (void)count;
    (void)coords;
    if (stage == 0ul) {
        rgba[0] = 0.25f; rgba[1] = 0.5f; rgba[2] = 0.75f; rgba[3] = 0.5f;
    } else {
        rgba[0] = 0.5f; rgba[1] = 0.125f; rgba[2] = 0.375f; rgba[3] = 0.25f;
    }
}

/* Generate, parse and run on one pixel: diffuse (0.5, 0.25, 1, 0.75),
 * specular (0.125, 0.25, 0.5, 1). 0 when nothing was generated or the
 * parser refused it. */
static int ff_run(const V9X_D3D_STATE_STAGE *s0,
                  const V9X_D3D_STATE_STAGE *s1, int two, int specular,
                  float out[4])
{
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    v9x_u32 dwords;
    v9x_u32 where;

    dwords = fixed2(s0, s1, two, specular, tokens);
    if (dwords == 0ul ||
        v9x_ps11_parse(tokens, dwords, &program, &where) != V9X_PS11_OK) {
        return 0;
    }
    memset(&env, 0, sizeof(env));
    env.cube = 1ul;
    memset(&pixel, 0, sizeof(pixel));
    pixel.v[0][0] = 0.5f; pixel.v[0][1] = 0.25f;
    pixel.v[0][2] = 1.0f; pixel.v[0][3] = 0.75f;
    pixel.v[1][0] = 0.125f; pixel.v[1][1] = 0.25f;
    pixel.v[1][2] = 0.5f; pixel.v[1][3] = 1.0f;
    pixel.tc[0][0] = 1.0f;
    pixel.tc[1][1] = 1.0f;
    return v9x_ps11_run(&program, &env, &pixel, ff_sample, 0, out);
}

static int ff_is(const float out[4], float r, float g, float b, float a)
{
    return out[0] == r && out[1] == g && out[2] == b && out[3] == a;
}

/* A sampler that fails the test if it is called: a stage with no texture
 * must sample nothing. */
static int ff_sampled;

static void ff_no_sample(void *user, v9x_u32 stage, v9x_u32 count,
                         const float *coords, float rgba[4])
{
    (void)user;
    (void)stage;
    (void)count;
    (void)coords;
    ++ff_sampled;
    rgba[0] = rgba[1] = rgba[2] = 0.0f;
    rgba[3] = 1.0f;
}

/*
 * v9x_d3d_ps_fixed_white: stages with no texture read TEXTURE as white.
 * MODULATE(TEXTURE, DIFFUSE) on stage 0 is then the diffuse colour, as
 * fixed function draws an untextured triangle (V9XD9 /hwvs's HwvsFf drew
 * black on the t630 before this); ADD(TEXTURE, CURRENT) on stage 1
 * saturates to one. Nothing is sampled. Stage 0's texture present (white
 * bit clear) samples as before.
 */
static void fixed_white_tests(void)
{
    V9X_D3D_STATE_STAGE st[2];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    float out[4];
    v9x_u32 dwords;
    v9x_u32 where;
    v9x_u32 i;
    int has_tex = 0;

    ff_stage(&st[0], TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE,
             TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&st[1], TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    memset(&env, 0, sizeof(env));
    memset(&pixel, 0, sizeof(pixel));
    pixel.v[0][0] = 0.5f; pixel.v[0][1] = 0.25f;
    pixel.v[0][2] = 1.0f; pixel.v[0][3] = 0.75f;

    dwords = v9x_d3d_ps_fixed_white(st, 2ul, 0, 1ul, tokens);
    CHECK(dwords != 0ul);
    for (i = 1ul; i < dwords; ++i) {
        if (tokens[i] == 66ul) {        /* tex */
            has_tex = 1;
        }
    }
    CHECK(!has_tex);
    ff_sampled = 0;
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK &&
          v9x_ps11_run(&program, &env, &pixel, ff_no_sample, 0, out) &&
          ff_is(out, 0.5f, 0.25f, 1.0f, 0.75f));
    CHECK(ff_sampled == 0);

    /* Stage 1 adds a missing texture: white, saturated. */
    ff_stage(&st[1], TOP_ADD, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    dwords = v9x_d3d_ps_fixed_white(st, 2ul, 0, 3ul, tokens);
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK &&
          v9x_ps11_run(&program, &env, &pixel, ff_no_sample, 0, out) &&
          ff_is(out, 1.0f, 1.0f, 1.0f, 0.75f));
    CHECK(ff_sampled == 0);

    /* Stage 0 textured: the texel times diffuse, as fixed_tests has it;
     * the mask's clear bit leaves it be. */
    st[1].color_op = TOP_DISABLE;
    dwords = v9x_d3d_ps_fixed_white(st, 2ul, 0, 2ul, tokens);
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK &&
          v9x_ps11_run(&program, &env, &pixel, ff_sample, 0, out) &&
          ff_is(out, 0.125f, 0.125f, 0.75f, 0.375f));
}

/*
 * Fixed-function stages as a ps.1.1 program (v9x_d3d_ps_fixed), judged by
 * the reference interpreter against D3D's stage arithmetic: each stage
 * saturated, CURRENT the diffuse colour on stage 0, specular added last.
 * UT2004's environment maps on the 4570 (boot 236, the d3d8 proxy): stage
 * 0 selects its cube's texel, stage 1 passes CURRENT.
 */
static void fixed_tests(void)
{
    V9X_D3D_STATE_STAGE s0;
    V9X_D3D_STATE_STAGE s1;
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    float out[4];

    /* UT2004's: the texel, colour and alpha; stage 1 passing. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_SELECT2, TA_DIFFUSE, TA_CURRENT,
             TOP_SELECT2, TA_DIFFUSE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.25f, 0.5f, 0.75f, 0.5f));
    /* The same with stage 1 disabled, and with the vertex's alpha. */
    s1.color_op = TOP_DISABLE;
    s0.alpha_op = TOP_SELECT2;
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.25f, 0.5f, 0.75f, 0.75f));
    /* Alpha disabled under an enabled colour passes the vertex's. */
    s0.alpha_op = TOP_DISABLE;
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.25f, 0.5f, 0.75f, 0.75f));

    /* MODULATE2X saturated per channel: 2 x 0.75 x 1 clamps at one. */
    ff_stage(&s0, TOP_MODULATE2X, TA_TEXTURE, TA_DIFFUSE,
             TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.25f, 0.25f, 1.0f, 0.375f));

    /* Two stages: stage 1 adds its texel to stage 0's result, saturated;
     * alpha from stage 0. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_ADD, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.75f, 0.625f, 1.0f, 0.5f));
    /* Without a second stage on the engine, stage 1 is not drawn. */
    CHECK(ff_run(&s0, &s1, 0, 0, out) &&
          ff_is(out, 0.25f, 0.5f, 0.75f, 0.5f));

    /* Specular added after the stages, colour only, saturated. */
    s1.color_op = TOP_DISABLE;
    CHECK(ff_run(&s0, &s1, 1, 1, out) &&
          ff_is(out, 0.375f, 0.75f, 1.0f, 0.5f));

    /* Stage 0's colour disabled: the vertex colour, nothing sampled. */
    s0.color_op = TOP_DISABLE;
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.5f, 0.25f, 1.0f, 0.75f));

    /* DDI 7's wider set (2026-12-19), D3D's arithmetic on texel
     * (0.25, 0.5, 0.75, 0.5) and diffuse (0.5, 0.25, 1, 0.75). A
     * complemented argument: (1 - texel) diffuse. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE | TA_COMPLEMENT, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.375f, 0.125f, 0.25f, 0.5f));
    /* BLENDDIFFUSEALPHA: texel 0.75 + diffuse 0.25. */
    ff_stage(&s0, TOP_BLENDDIFFUSEALPHA, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.3125f, 0.4375f, 0.8125f, 0.5f));
    /* ADDSIGNED, colour and alpha: texel + diffuse - 0.5, saturated. */
    ff_stage(&s0, TOP_ADDSIGNED, TA_TEXTURE, TA_DIFFUSE,
             TOP_ADDSIGNED, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.25f, 0.25f, 1.0f, 0.75f));
    /* SUBTRACT, clamped at zero. */
    ff_stage(&s0, TOP_SUBTRACT, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.0f, 0.25f, 0.0f, 0.5f));
    /* ADDSMOOTH: texel + diffuse (1 - texel). */
    ff_stage(&s0, TOP_ADDSMOOTH, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.625f, 0.625f, 1.0f, 0.5f));
    /* MODULATEALPHA_ADDCOLOR: texel + texel alpha x diffuse. */
    ff_stage(&s0, TOP_MODALPHA_ADDCOLOR, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.5f, 0.625f, 1.0f, 0.5f));
    /* ... which is a colour op only. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_MODALPHA_ADDCOLOR, TA_TEXTURE, TA_DIFFUSE);
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);
    /* Both arguments complemented leave ADDSIGNED's half nowhere. */
    ff_stage(&s0, TOP_ADDSIGNED, TA_TEXTURE | TA_COMPLEMENT,
             TA_DIFFUSE | TA_COMPLEMENT, TOP_SELECT1, TA_TEXTURE,
             TA_DIFFUSE);
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);
    /* BLENDCURRENTALPHA on stage 1: its texel (0.5, 0.125, 0.375) and
     * stage 0's, half each by stage 0's alpha. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_BLENDCURRENTALPHA, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.375f, 0.3125f, 0.5625f, 0.5f));
}

/* Stage 0's texel a (du, dv) pair; stage 1's its own coordinates, so a
 * perturbed lookup shows where it read. */
static void ffb_sample(void *user, v9x_u32 stage, v9x_u32 count,
                       const float *coords, float rgba[4])
{
    (void)user;
    (void)count;
    if (stage == 0ul) {
        rgba[0] = 0.5f; rgba[1] = 0.25f; rgba[2] = 0.0f; rgba[3] = 1.0f;
    } else {
        rgba[0] = coords[0]; rgba[1] = coords[1];
        rgba[2] = 0.5f; rgba[3] = 1.0f;
    }
}

/* As ffb_sample, the bump texel carrying a luminance of 0.75 third. */
static void ffl_sample(void *user, v9x_u32 stage, v9x_u32 count,
                       const float *coords, float rgba[4])
{
    ffb_sample(user, stage, count, coords, rgba);
    if (stage == 0ul) {
        rgba[2] = 0.75f;
    }
}

/* Three stages: the base texel, a (du, dv) pair, and stage 2's own
 * coordinates. */
static void ff3_sample(void *user, v9x_u32 stage, v9x_u32 count,
                       const float *coords, float rgba[4])
{
    if (stage == 0ul) {
        ff_sample(user, stage, count, coords, rgba);
    } else {
        ffb_sample(user, stage == 1ul ? 0ul : 1ul, count, coords, rgba);
    }
}

/* As ff_run, with the environment a fixed-function draw is given
 * (v9x_d3d_ps_fixed_env): the texture factor, and `stages`' bump terms.
 * Stage 1's coordinates are (0, 0.5). */
static int ffe_run(const V9X_D3D_STATE_STAGE *s0,
                   const V9X_D3D_STATE_STAGE *s1,
                   const V9X_D3D_PS_STAGE stages[V9X_D3D_PS_STAGES],
                   v9x_u32 factor, v9x_ps11_sample_fn sample, float out[4])
{
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    float none[8][4];
    v9x_u32 dwords;
    v9x_u32 where;

    dwords = fixed2(s0, s1, 1, 0, tokens);
    if (dwords == 0ul ||
        v9x_ps11_parse(tokens, dwords, &program, &where) != V9X_PS11_OK) {
        return 0;
    }
    memset(none, 0, sizeof(none));
    v9x_d3d_ps_env(none, stages, 0ul, &env);
    env.unbound = 0ul;
    v9x_d3d_ps_fixed_env(&program, stages, factor, &env);
    memset(&pixel, 0, sizeof(pixel));
    pixel.v[0][0] = 0.5f; pixel.v[0][1] = 0.25f;
    pixel.v[0][2] = 1.0f; pixel.v[0][3] = 0.75f;
    pixel.tc[1][1] = 0.5f;
    return v9x_ps11_run(&program, &env, &pixel, sample, 0, out);
}

/*
 * DOT3, environment bump mapping and the texture factor as fixed-function
 * stage ops, through the same generator. DOT3 reads both arguments as
 * signed (2x - 1), saturates the sum and writes the colour channels only;
 * a BUMPENVMAP stage passes CURRENT and moves the next stage's lookup by
 * its own matrix times its texel's (du, dv).
 */
static void fixed_bump_tests(void)
{
    V9X_D3D_STATE_STAGE s0;
    V9X_D3D_STATE_STAGE s1;
    V9X_D3D_PS_STAGE stages[V9X_D3D_PS_STAGES];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    float out[4];
    v9x_u32 s;

    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        v9x_d3d_ps_stage_reset(&stages[s], s);
    }

    /* DOT3 of the texel and the vertex colour: (-0.5, 0, 0.5) .
     * (0, -0.5, 1) is 0.5 in every colour channel; alpha the vertex's. */
    ff_stage(&s0, TOP_DOT3, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT2, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) && ff_is(out, 0.5f, 0.5f, 0.5f, 0.75f));
    CHECK(needs2(&s0, &s1,1));

    /* On stage 1 against CURRENT, a negative sum saturating to zero:
     * (0, -0.75, -0.25) . (-0.5, 0, 0.5) is -0.125. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_DOT3, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) && ff_is(out, 0.0f, 0.0f, 0.0f, 0.5f));
    CHECK(needs2(&s0, &s1,1));
    /* Stage 1 is not drawn on a one-stage engine, so nothing needs it. */
    CHECK(!needs2(&s0, &s1,0));

    /* DOT3 against the texture factor, the light vector of the usual
     * setup: factor (0, 128, 255) is (-1, 1/255, 1), the sum exactly 1. */
    ff_stage(&s0, TOP_DOT3, TA_TEXTURE, TA_TFACTOR,
             TOP_SELECT2, TA_TEXTURE, TA_DIFFUSE);
    s1.color_op = TOP_DISABLE;
    CHECK(ffe_run(&s0, &s1, stages, 0xff0080fful, ff_sample, out) &&
          ff_is(out, 1.0f, 1.0f, 1.0f, 0.75f));
    /* And the factor unsigned in an ordinary combine: texel times
     * (1, 0, 1), alpha the factor's 0. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE, TA_TFACTOR,
             TOP_SELECT2, TA_TEXTURE, TA_TFACTOR);
    CHECK(ffe_run(&s0, &s1, stages, 0x00ff00fful, ff_sample, out) &&
          ff_is(out, 0.25f, 0.0f, 0.75f, 0.0f));
    /* The kernels have no constant for it, so a factor alone is enough
     * (fixed_texture_factor_tests); until 2026-12-16 it was not. */
    CHECK(needs2(&s0, &s1,1));

    /* DOT3 as an alpha op has no 1.1 instruction (dp3 cannot write alpha
     * alone). */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_DOT3, TA_TEXTURE, TA_DIFFUSE);
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);
    /* Except as the colour op's twin, on the same arguments: one dp3 into
     * all four channels, GL's DOT3_RGBA (docs\decisions\
     * 2026-12-11-doom3-step2-shader-draw-design.md, decision 5). The
     * first case's 0.5 lands in alpha too. Different arguments are still
     * refused. */
    ff_stage(&s0, TOP_DOT3, TA_TEXTURE, TA_DIFFUSE,
             TOP_DOT3, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) && ff_is(out, 0.5f, 0.5f, 0.5f, 0.5f));
    ff_stage(&s0, TOP_DOT3, TA_TEXTURE, TA_DIFFUSE,
             TOP_DOT3, TA_TEXTURE, TA_TFACTOR);
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);

    /* Environment bump: stage 0's matrix (0.5, 0, 0, 0.5) times its texel
     * (0.5, 0.25) moves stage 1's (0, 0.5) to (0.25, 0.625). The matrix
     * is the bump stage's; texbem reads the sampled stage's, which
     * v9x_d3d_ps_fixed_env fills from it. */
    stages[0].bump[0] = 0.5f;
    stages[0].bump[3] = 0.5f;
    stages[1].bump[0] = 8.0f;
    stages[1].bump[3] = 8.0f;
    ff_stage(&s0, TOP_BUMPENVMAP, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    ff_stage(&s1, TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    CHECK(ffe_run(&s0, &s1, stages, 0ul, ffb_sample, out) &&
          ff_is(out, 0.25f, 0.625f, 0.5f, 1.0f));
    CHECK(needs2(&s0, &s1,1));
    /* The bump stage itself passes the vertex colour: stage 1 adding its
     * texel shows it under the sum, alpha passed through. */
    ff_stage(&s1, TOP_ADD, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ffe_run(&s0, &s1, stages, 0ul, ffb_sample, out) &&
          ff_is(out, 0.75f, 0.875f, 1.0f, 0.75f));
    /* With no stage after it there is nothing to move: the vertex colour. */
    s1.color_op = TOP_DISABLE;
    CHECK(ffe_run(&s0, &s1, stages, 0ul, ffb_sample, out) &&
          ff_is(out, 0.5f, 0.25f, 1.0f, 0.75f));

    /* Three stages as 3DMark 2001 SE's bump test sets them (the 4570,
     * boot 247): the base map, the bump map, the environment times
     * CURRENT. Stage 1's matrix moves stage 2's (0, 0.5) to (0.25,
     * 0.625); stage 2's texel is those coordinates, times the base
     * texel (0.25, 0.5, 0.75, 0.5). */
    {
        V9X_D3D_STATE_STAGE three[3];
        V9X_PS11_PROGRAM program;
        V9X_PS11_ENV env;
        V9X_PS11_PIXEL pixel;
        float none[8][4];
        v9x_u32 dwords;
        v9x_u32 where;

        ff_stage(&three[0], TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
                 TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
        ff_stage(&three[1], TOP_BUMPENVMAP, TA_TEXTURE, TA_CURRENT,
                 TOP_MODULATE, TA_TEXTURE, TA_CURRENT);
        ff_stage(&three[2], TOP_MODULATE, TA_TEXTURE, TA_CURRENT,
                 TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
        stages[0].bump[0] = 8.0f;
        stages[0].bump[3] = 8.0f;
        stages[1].bump[0] = 0.5f;
        stages[1].bump[3] = 0.5f;
        CHECK(v9x_d3d_ps_fixed_needs(three, 3ul));
        dwords = v9x_d3d_ps_fixed(three, 3ul, 0, tokens);
        CHECK(dwords != 0ul &&
              v9x_ps11_parse(tokens, dwords, &program, &where) ==
                  V9X_PS11_OK);
        memset(none, 0, sizeof(none));
        v9x_d3d_ps_env(none, stages, 0ul, &env);
        env.unbound = 0ul;
        v9x_d3d_ps_fixed_env(&program, stages, 0ul, &env);
        memset(&pixel, 0, sizeof(pixel));
        pixel.v[0][3] = 1.0f;
        pixel.tc[2][1] = 0.5f;
        CHECK(v9x_ps11_run(&program, &env, &pixel, ff3_sample, 0, out) &&
              ff_is(out, 0.0625f, 0.3125f, 0.375f, 0.5f));
        /* Two stages only: the bump stage has nothing to move, and the
         * base texel passes. */
        dwords = v9x_d3d_ps_fixed(three, 2ul, 0, tokens);
        CHECK(dwords != 0ul &&
              v9x_ps11_parse(tokens, dwords, &program, &where) ==
                  V9X_PS11_OK &&
              v9x_ps11_run(&program, &env, &pixel, ff3_sample, 0, out) &&
              ff_is(out, 0.25f, 0.5f, 0.75f, 0.5f));
        /* A bump stage moving a bump stage is not drawn. */
        three[2].color_op = TOP_BUMPENVMAP;
        CHECK(v9x_d3d_ps_fixed(three, 3ul, 0, tokens) == 0ul);
    }

    /* The luminance form: as BUMPENVMAP, and stage 1's colour times the
     * bump texel's third channel scaled and offset by the bump stage's
     * own terms (0.75 x 0.5 + 0.25 is 0.625), alpha left alone. Stage 1's
     * own terms are not read. */
    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        v9x_d3d_ps_stage_reset(&stages[s], s);
    }
    stages[0].bump[0] = 0.5f;
    stages[0].bump[3] = 0.5f;
    stages[0].lscale = 0.5f;
    stages[0].loffset = 0.25f;
    stages[1].lscale = 8.0f;
    stages[1].loffset = 8.0f;
    ff_stage(&s0, TOP_BUMPENVMAPLUMINANCE, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    ff_stage(&s1, TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    CHECK(ffe_run(&s0, &s1, stages, 0ul, ffl_sample, out) &&
          ff_is(out, 0.15625f, 0.390625f, 0.3125f, 1.0f));
    CHECK(needs2(&s0, &s1, 1));
    /* A luminance bump stage moving another bump stage is not drawn. */
    s1.color_op = TOP_BUMPENVMAP;
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);

    /* Ordinary stages need no shader. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_ADD, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(!needs2(&s0, &s1,1));
}

/* Three stages through ff3_sample with the texture factor; the vertex
 * colour (0.5, 0.5, 1, 0.5). 0 when nothing was generated or parsed. */
static int ff3_run(const V9X_D3D_STATE_STAGE three[3], v9x_u32 factor,
                   float out[4])
{
    V9X_D3D_PS_STAGE stages[V9X_D3D_PS_STAGES];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    float none[8][4];
    v9x_u32 dwords;
    v9x_u32 where;
    v9x_u32 s;

    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        v9x_d3d_ps_stage_reset(&stages[s], s);
    }
    dwords = v9x_d3d_ps_fixed(three, 3ul, 0, tokens);
    if (dwords == 0ul ||
        v9x_ps11_parse(tokens, dwords, &program, &where) != V9X_PS11_OK) {
        return 0;
    }
    memset(none, 0, sizeof(none));
    v9x_d3d_ps_env(none, stages, 0ul, &env);
    env.unbound = 0ul;
    v9x_d3d_ps_fixed_env(&program, stages, factor, &env);
    memset(&pixel, 0, sizeof(pixel));
    pixel.v[0][0] = 0.5f; pixel.v[0][1] = 0.5f;
    pixel.v[0][2] = 1.0f; pixel.v[0][3] = 0.5f;
    return v9x_ps11_run(&program, &env, &pixel, ff3_sample, 0, out);
}

/*
 * BLENDFACTORALPHA: Arg1 x Af + Arg2 x (1 - Af), Af the texture factor's
 * alpha. Age of Mythology's sea on the 9500 GT (2026-12-01, stage census):
 * stage 0 the first water texel, stage 1 BLENDFACTORALPHA of its texel
 * over CURRENT in colour and alpha, stage 2 that times the vertex colour.
 * The unit pair has no op for it, so it needs the stages' program.
 */
/* DDI 8's fourth blend stage (2026-12-19): every stage's texel is
 * (0.5, 0.5, 0.5, 1) under ff4_sample; stage 0 the texel, stages 1 to 3
 * each times their own, so four stages give 0.0625 in colour and three
 * 0.125. */
static void ff4_sample(void *user, v9x_u32 stage, v9x_u32 count,
                       const float *coords, float rgba[4])
{
    (void)user;
    (void)count;
    (void)coords;
    rgba[0] = rgba[1] = rgba[2] = 0.5f;
    rgba[3] = 1.0f;
    (void)stage;
}

static void fixed_four_tests(void)
{
    V9X_D3D_STATE_STAGE four[4];
    V9X_D3D_PS_STAGE stages[V9X_D3D_PS_STAGES];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    float none[8][4];
    float out[4];
    v9x_u32 dwords;
    v9x_u32 where;
    v9x_u32 s;

    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        v9x_d3d_ps_stage_reset(&stages[s], s);
    }
    ff_stage(&four[0], TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    for (s = 1ul; s < 4ul; ++s) {
        ff_stage(&four[s], TOP_MODULATE, TA_TEXTURE, TA_CURRENT,
                 TOP_SELECT1, TA_CURRENT, TA_CURRENT);
    }
    dwords = v9x_d3d_ps_fixed(four, 4ul, 0, tokens);
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK);
    memset(none, 0, sizeof(none));
    v9x_d3d_ps_env(none, stages, 0ul, &env);
    env.unbound = 0ul;
    v9x_d3d_ps_fixed_env(&program, stages, 0ul, &env);
    memset(&pixel, 0, sizeof(pixel));
    CHECK(v9x_ps11_run(&program, &env, &pixel, ff4_sample, 0, out) &&
          ff_is(out, 0.0625f, 0.0625f, 0.0625f, 1.0f));
    /* Three stages of the same still the same program's first three. */
    dwords = v9x_d3d_ps_fixed(four, 3ul, 0, tokens);
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK &&
          v9x_ps11_run(&program, &env, &pixel, ff4_sample, 0, out) &&
          ff_is(out, 0.125f, 0.125f, 0.125f, 1.0f));
}

static void fixed_blend_factor_tests(void)
{
    V9X_D3D_STATE_STAGE three[3];
    float out[4];

    ff_stage(&three[0], TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    ff_stage(&three[1], TOP_BLENDFACTORALPHA, TA_TEXTURE, TA_CURRENT,
             TOP_BLENDFACTORALPHA, TA_TEXTURE, TA_CURRENT);
    ff_stage(&three[2], TOP_MODULATE, TA_CURRENT, TA_DIFFUSE,
             TOP_MODULATE, TA_CURRENT, TA_DIFFUSE);
    CHECK(v9x_d3d_ps_fixed_needs(three, 3ul));
    /* Factor alpha 1: stage 1's texel (0.5, 0.25, 0, 1), times the
     * vertex colour. */
    CHECK(ff3_run(three, 0xff000000ul, out) &&
          ff_is(out, 0.25f, 0.125f, 0.0f, 0.5f));
    /* Factor alpha 0: stage 0's (0.25, 0.5, 0.75, 0.5), times it. */
    CHECK(ff3_run(three, 0x00fffffful, out) &&
          ff_is(out, 0.125f, 0.25f, 0.75f, 0.25f));

    /* A texture on stage 2 only (V9XD32 T18 Stage2, 2026-12-19): stage 0
     * the vertex colour, stage 1 passing it on, stage 2 its texel at
     * (0, 0), (0, 0, 0.5), in colour, the vertex alpha kept; then that
     * texel times the vertex colour (0.5, 0.5, 1). */
    ff_stage(&three[0], TOP_SELECT1, TA_DIFFUSE, TA_CURRENT,
             TOP_SELECT1, TA_DIFFUSE, TA_CURRENT);
    ff_stage(&three[1], TOP_SELECT1, TA_CURRENT, TA_CURRENT,
             TOP_SELECT1, TA_CURRENT, TA_CURRENT);
    ff_stage(&three[2], TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_CURRENT, TA_CURRENT);
    CHECK(ff3_run(three, 0ul, out) && ff_is(out, 0.0f, 0.0f, 0.5f, 0.5f));
    three[2].color_op = TOP_MODULATE;
    CHECK(ff3_run(three, 0ul, out) && ff_is(out, 0.0f, 0.0f, 0.5f, 0.5f));
    fixed_four_tests();
}

/*
 * BLENDTEXTUREALPHA: Arg1 x At + Arg2 x (1 - At), At the stage's own
 * texel's alpha, whichever arguments it takes. Every device claims the op,
 * and a draw on the GPU vertex path has only the stages' program: without
 * a translation it was dropped (AquaMark 3 on the t630, 2026-12-26).
 */
static void fixed_blend_texture_tests(void)
{
    V9X_D3D_STATE_STAGE st[2];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    v9x_u32 dwords;
    v9x_u32 where;
    float out[4];

    /* Stage 0's texel (0.25, 0.5, 0.75, 0.5) over the vertex colour
     * (0.5, 0.25, 1, 0.75), half and half. */
    ff_stage(&st[0], TOP_BLENDTEXTUREALPHA, TA_TEXTURE, TA_DIFFUSE,
             TOP_BLENDTEXTUREALPHA, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&st[1], TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&st[0], &st[1], 1, 0, out) &&
          ff_is(out, 0.375f, 0.375f, 0.875f, 0.625f));

    /* Stage 1's texel (0.5, 0.125, 0.375, 0.25) over stage 0's. */
    ff_stage(&st[0], TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&st[1], TOP_BLENDTEXTUREALPHA, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&st[0], &st[1], 1, 0, out) &&
          ff_is(out, 0.3125f, 0.40625f, 0.65625f, 0.5f));

    /* Neither argument the texture: it is sampled for its alpha alone.
     * The vertex colour, a quarter, over stage 0's texel. */
    ff_stage(&st[1], TOP_BLENDTEXTUREALPHA, TA_DIFFUSE, TA_CURRENT,
             TOP_SELECT2, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&st[0], &st[1], 1, 0, out) &&
          ff_is(out, 0.3125f, 0.4375f, 0.8125f, 0.5f));

    /* No texture: white, alpha 1, so Arg1 whole, and nothing sampled. */
    dwords = v9x_d3d_ps_fixed_white(st, 2ul, 0, 3ul, tokens);
    memset(&env, 0, sizeof(env));
    memset(&pixel, 0, sizeof(pixel));
    pixel.v[0][0] = 0.5f; pixel.v[0][1] = 0.25f;
    pixel.v[0][2] = 1.0f; pixel.v[0][3] = 0.75f;
    ff_sampled = 0;
    CHECK(dwords != 0ul &&
          v9x_ps11_parse(tokens, dwords, &program, &where) == V9X_PS11_OK &&
          v9x_ps11_run(&program, &env, &pixel, ff_no_sample, 0, out) &&
          ff_is(out, 0.5f, 0.25f, 1.0f, 1.0f));
    CHECK(ff_sampled == 0);
}

/*
 * The other ops AquaMark 3 sets on the GPU vertex path, logged on the
 * t630's boot 91 as draws with no program: MODULATEALPHA_ADDCOLOR,
 * Arg1 + Arg1's alpha x Arg2, and BLENDCURRENTALPHA; BLENDDIFFUSEALPHA is
 * the same lrp by the vertex colour's alpha.
 */
static void fixed_aquamark_tests(void)
{
    V9X_D3D_STATE_STAGE s0;
    V9X_D3D_STATE_STAGE s1;
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    float out[4];

    ff_stage(&s1, TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    /* The vertex colour (0.5, 0.25, 1) plus 0.75 of the texel (0.25, 0.5,
     * 0.75), saturated. */
    ff_stage(&s0, TOP_MODULATEALPHA_ADDCOLOR, TA_DIFFUSE, TA_TEXTURE,
             TOP_SELECT2, TA_DIFFUSE, TA_TEXTURE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.6875f, 0.625f, 1.0f, 0.5f));
    CHECK(needs2(&s0, &s1, 1));
    /* A colour op only. */
    s0.alpha_op = TOP_MODULATEALPHA_ADDCOLOR;
    CHECK(fixed2(&s0, &s1, 1, 0, tokens) == 0ul);

    /* Three quarters of the texel over a quarter of the vertex colour. */
    ff_stage(&s0, TOP_BLENDDIFFUSEALPHA, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.3125f, 0.4375f, 0.8125f, 0.5f));
    CHECK(needs2(&s0, &s1, 1));

    /* Stage 1's texel over stage 0's, by stage 0's alpha, one half; the
     * alpha written in the same step reads it before it changes. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_BLENDCURRENTALPHA, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    CHECK(ff_run(&s0, &s1, 1, 0, out) &&
          ff_is(out, 0.375f, 0.3125f, 0.5625f, 0.25f));
    CHECK(needs2(&s0, &s1, 1));
}

/*
 * MULTIPLYADD: Arg0 + Arg1 x Arg2, saturated. GTA San Andreas will not
 * start without the cap for it (with BLENDFACTORALPHA's): its car
 * renderer's caps test, 5D8980h in gta_sa.exe 1.0
 * (docs\issues\2026-12-19-cezanne-gta-sa-quits-before-menu.md). No unit
 * pair has the op, so it needs the stages' program.
 */
static void fixed_multiply_add_tests(void)
{
    V9X_D3D_STATE_STAGE three[3];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    float out[4];

    ff_stage(&three[0], TOP_SELECT1, TA_TEXTURE, TA_CURRENT,
             TOP_SELECT1, TA_TEXTURE, TA_CURRENT);
    ff_stage(&three[1], TOP_MULTIPLYADD, TA_TEXTURE, TA_DIFFUSE,
             TOP_MULTIPLYADD, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&three[2], TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    CHECK(v9x_d3d_ps_fixed_needs(three, 3ul));
    /* Arg0 CURRENT, stage 0's texel (0.25, 0.5, 0.75, 0.5), plus stage
     * 1's (0.5, 0.25, 0, 1) times the vertex colour (0.5, 0.5, 1, 0.5). */
    CHECK(ff3_run(three, 0ul, out) &&
          ff_is(out, 0.5f, 0.625f, 0.75f, 1.0f));
    /* Arg0 the texture factor: black with alpha 1, the alpha saturated. */
    three[1].color_arg0 = TA_TFACTOR;
    three[1].alpha_arg0 = TA_TFACTOR;
    CHECK(ff3_run(three, 0xff000000ul, out) &&
          ff_is(out, 0.25f, 0.125f, 0.0f, 1.0f));
    /* Arg0 1 - CURRENT, (0.75, 0.5, 0.25): modifiers are the program's
     * too (v9x_d3d_psf_arg). */
    three[1].color_arg0 = TA_CURRENT | TA_COMPLEMENT;
    CHECK(ff3_run(three, 0xff000000ul, out) &&
          ff_is(out, 1.0f, 0.625f, 0.25f, 1.0f));
    /* An argument with an unknown bit has no translation: refused whole. */
    three[1].color_arg0 = TA_CURRENT | 0x40ul;
    CHECK(v9x_d3d_ps_fixed(three, 3ul, 0, tokens) == 0ul);
}

/*
 * DirectX 8's MIPFILTER numbering (D3DTEXF_NONE 0, POINT 1, LINEAR 2,
 * ANISOTROPIC 3, FLATCUBIC 4, GAUSSIANCUBIC 5; d3d8types.h) into DirectX 7's
 * (D3DTFP_NONE 1, POINT 2, LINEAR 3; d3dtypes.h), which the core's fold
 * reads. docs\issues\2026-11-19-ddi8-mip-filter-read-as-dx7.md.
 */
static void mip_filter_tests(void)
{
    CHECK(v9x_d3d_ps_mip_filter_dx7(0ul) == 1ul);
    CHECK(v9x_d3d_ps_mip_filter_dx7(1ul) == 2ul);
    CHECK(v9x_d3d_ps_mip_filter_dx7(2ul) == 3ul);
    CHECK(v9x_d3d_ps_mip_filter_dx7(3ul) == 3ul);
    CHECK(v9x_d3d_ps_mip_filter_dx7(5ul) == 3ul);
    CHECK(v9x_d3d_ps_mip_filter_dx7(0xfffffffful) == 3ul);
}

/*
 * DirectX 8's MAGFILTER numbering into DirectX 5's D3DFILTER_NEAREST 1 or
 * LINEAR 2, which every engine's sampler mapping reads. The fixed-function
 * stages fold it so (d3d_core.c); a shader stage handed the raw value on,
 * and ANISOTROPIC (3) read as MIPNEAREST, a filter no magnification has:
 * the GeForce 9500 GT refused AoM's shader draws for it
 * (docs\issues\2026-11-29-g96-age-of-mythology-4-fps.md).
 */
static void mag_filter_tests(void)
{
    CHECK(v9x_d3d_ps_mag_filter(0ul) == 1ul);
    CHECK(v9x_d3d_ps_mag_filter(1ul) == 1ul);
    CHECK(v9x_d3d_ps_mag_filter(2ul) == 2ul);
    CHECK(v9x_d3d_ps_mag_filter(3ul) == 2ul);
    CHECK(v9x_d3d_ps_mag_filter(5ul) == 2ul);
    CHECK(v9x_d3d_ps_mag_filter(0xfffffffful) == 2ul);
}

/*
 * The texture factor read by a plain select or modulate: no unit op reads
 * it, so the stage is the program's. Madagascar's prints (GitHub issue 50,
 * M-KCC008 boot 94): colour SELECTARG2 of TFACTOR, alpha the texel's times
 * the vertex's. An argument the op does not read asks for nothing.
 */
static void fixed_texture_factor_tests(void)
{
    V9X_D3D_STATE_STAGE s0;
    V9X_D3D_STATE_STAGE s1;

    ff_stage(&s1, TOP_DISABLE, TA_TEXTURE, TA_CURRENT,
             TOP_DISABLE, TA_TEXTURE, TA_CURRENT);
    ff_stage(&s0, TOP_SELECT2, TA_TEXTURE, TA_TFACTOR,
             TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE);
    CHECK(needs2(&s0, &s1, 1));
    CHECK(needs2(&s0, &s1, 0));
    /* In the alpha alone. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE,
             TOP_MODULATE, TA_TEXTURE, TA_TFACTOR);
    CHECK(needs2(&s0, &s1, 1));
    /* Named but not selected. */
    ff_stage(&s0, TOP_SELECT1, TA_TEXTURE, TA_TFACTOR,
             TOP_SELECT2, TA_TFACTOR, TA_DIFFUSE);
    CHECK(!needs2(&s0, &s1, 1));
    /* A disabled alpha op reads neither of its arguments. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE,
             TOP_DISABLE, TA_TFACTOR, TA_TFACTOR);
    CHECK(!needs2(&s0, &s1, 1));
    /* On a stage past the first, and not past the cascade's end. */
    ff_stage(&s0, TOP_MODULATE, TA_TEXTURE, TA_DIFFUSE,
             TOP_SELECT1, TA_TEXTURE, TA_DIFFUSE);
    ff_stage(&s1, TOP_MODULATE, TA_CURRENT, TA_TFACTOR,
             TOP_SELECT1, TA_CURRENT, TA_CURRENT);
    CHECK(needs2(&s0, &s1, 1));
    CHECK(!needs2(&s0, &s1, 0));
    s0.color_op = TOP_DISABLE;
    CHECK(!needs2(&s0, &s1, 1));
}

/* A vertex shader's constants: where they are put, every bit kept, none
 * past the last. */
static void vs_constant_tests(void)
{
    static v9x_u32 all[V9X_VS_CONSTANTS_MAX + 1u][4];
    v9x_u32 values[12];
    v9x_u32 i;

    for (i = 0ul; i < 12ul; ++i) {
        /* Signalling NaNs: a float copy would change them. */
        values[i] = 0x7fa00000ul + i;
    }
    memset(all, 0, sizeof(all));
    v9x_vs11_set_constants((float (*)[4])all, 5ul, 2ul, values);
    CHECK(memcmp(all[5], values, 8u * sizeof(values[0])) == 0);
    CHECK(all[4][3] == 0ul && all[7][0] == 0ul);
    /* Three from the last but one: two fit. */
    v9x_vs11_set_constants((float (*)[4])all, V9X_VS_CONSTANTS_MAX - 2ul,
                           3ul, values);
    CHECK(all[V9X_VS_CONSTANTS_MAX - 1u][3] == values[7]);
    CHECK(all[V9X_VS_CONSTANTS_MAX][0] == 0ul);
    v9x_vs11_set_constants((float (*)[4])all, V9X_VS_CONSTANTS_MAX, 1ul,
                           values);
    v9x_vs11_set_constants((float (*)[4])all, 0xfffffffful, 2ul, values);
    CHECK(all[V9X_VS_CONSTANTS_MAX][0] == 0ul && all[0][0] == 0ul);
}

/* The kept answers are the writer's own, whatever was asked in between:
 * more setups than are kept, stages past the count differing, and setups
 * that do not translate. */
static void fixed_kept_tests(void)
{
    static V9X_D3D_PS_KEPT kept;
    /* 17 is PREMODULATE, which the writer does not translate. */
    static const v9x_u32 ops[8] = { 1ul, 2ul, 3ul, 4ul, 5ul, 17ul, 13ul,
                                    25ul };
    unsigned long seed = 4242ul;
    unsigned long refused = 0ul;
    unsigned long hits = 0ul;
    unsigned int step;

    for (step = 0u; step < 20000u; ++step) {
        V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
        v9x_u32 want[V9X_D3D_PS_FIXED_DWORDS];
        v9x_u32 got[V9X_D3D_PS_FIXED_DWORDS];
        v9x_u32 filled = kept.next;
        v9x_u32 count;
        v9x_u32 dwords;
        v9x_u32 i;
        int specular;
        v9x_u32 white;

        seed = (seed * 1103515245ul + 12345ul) & 0x7ffffffful;
        for (i = 0ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
            ff_stage(&stages[i], ops[(seed >> (8ul + i)) % 8ul], TA_TEXTURE,
                     (seed >> (12ul + i)) % 3ul, ops[(seed >> (9ul + i)) % 4ul],
                     TA_TEXTURE, TA_DIFFUSE);
        }
        count = (seed >> 16) % 4ul + 1ul;
        specular = (int)((seed >> 18) & 1ul);
        white = (seed >> 19) & 1ul;
        /* Not read, and not to matter. */
        for (i = count; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
            stages[i].color_arg1 = step;
        }
        dwords = v9x_d3d_ps_fixed_white(stages, count, specular, white,
                                        want);
        /* Twice: the second from what was kept. */
        for (i = 0ul; i < 2ul; ++i) {
            memset(got, 0xff, sizeof(got));
            CHECK(v9x_d3d_ps_fixed_kept(&kept, stages, count, specular,
                                        white, got) == dwords);
            CHECK(memcmp(got, want, (size_t)dwords * sizeof(want[0])) == 0);
        }
        refused += dwords == 0ul ? 1ul : 0ul;
        hits += kept.next == filled ? 1ul : 0ul;
    }
    /* Both kinds were met, and some setups were found kept at once. */
    CHECK(refused > 100ul && refused < 19900ul);
    CHECK(hits > 20ul);
}

unsigned int v9x_run_d3d_ps_tests(void)
{
    failures = 0u;
    mip_filter_tests();
    mag_filter_tests();
    stage_tests();
    constant_tests();
    wide_tests();
    table_tests();
    fixed_tests();
    fixed_white_tests();
    fixed_kept_tests();
    vs_constant_tests();
    fixed_bump_tests();
    fixed_blend_factor_tests();
    fixed_blend_texture_tests();
    fixed_aquamark_tests();
    fixed_multiply_add_tests();
    fixed_texture_factor_tests();
    return failures;
}
