/*
 * The GA102 pixel shader 1.x programs (src\chipsets\nvidia\ga102\
 * ga102_ps11.c), each run in a host model of the instructions the encoder
 * emits (ga102_sh_sim.c) and held to the reference interpreter
 * (src\display32\d3d\d3d_ps11_ref.c): r0 and the depth within a float
 * tolerance, and the same pixels killed. Each is also held to the chip's
 * scheduling rules, and to its header naming what it reads and does.
 *
 * What the model cannot show is the hardware disagreeing with Mesa.
 *
 * The shaders are test_nv50_ps11.c's and test_intel_hsw_ps11.c's, so the
 * translators answer to the same cases, with the same pixel planes and the
 * same smooth texture function.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_ps11.h"
#include "velocity9x/ga102_shader.h"
#include "velocity9x/ps11.h"
#include "ga102_sh_sim.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* Token builders, as test_d3d_ps11.c. */
#define VER(major, minor) (0xffff0000ul | ((major) << 8) | (minor))
#define END               0x0000fffful
#define COISSUE           0x40000000ul
#define DST(file, reg, mask, mod, shift) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(shift) << 24) | \
     ((v9x_u32)(mod) << 20) | ((v9x_u32)(mask) << 16) | (v9x_u32)(reg))
#define SRC(file, reg, swizzle, mod) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(mod) << 24) | \
     ((v9x_u32)(swizzle) << 16) | (v9x_u32)(reg))
#define R V9X_PS11_FILE_TEMP
#define V V9X_PS11_FILE_INPUT
#define C V9X_PS11_FILE_CONST
#define T V9X_PS11_FILE_TEXTURE
#define XYZW 0xe4u
#define AAAA 0xffu
#define ALL  0xfu
#define RGB  0x7u
#define A    0x8u

#define OP_MOV          1ul
#define OP_ADD          2ul
#define OP_SUB          3ul
#define OP_MAD          4ul
#define OP_MUL          5ul
#define OP_DP3          8ul
#define OP_DP4          9ul
#define OP_LRP          18ul
#define OP_TEXCOORD     64ul
#define OP_TEXKILL      65ul
#define OP_TEX          66ul
#define OP_TEXBEM       67ul
#define OP_TEXBEML      68ul
#define OP_TEXREG2AR    69ul
#define OP_TEXREG2GB    70ul
#define OP_TEXM3X2PAD   71ul
#define OP_TEXM3X2TEX   72ul
#define OP_TEXM3X3PAD   73ul
#define OP_TEXM3X3TEX   74ul
#define OP_TEXM3X3SPEC  76ul
#define OP_TEXM3X3VSPEC 77ul
#define OP_CND          80ul
#define OP_DEF          81ul
#define OP_TEXREG2RGB   82ul
#define OP_TEXDP3TEX    83ul
#define OP_TEXM3X2DEPTH 84ul
#define OP_TEXDP3       85ul
#define OP_TEXM3X3      86ul
#define OP_CMP          88ul

#define PROGRAM_WORDS 4096ul
#define TOLERANCE  2.0e-4f
#define PIXELS     8ul
#define ATTRIBUTES 6ul       /* v0, v1, then coordinate sets 0 to 3 */
/* 1 over w: a power of two, so that the program's division back is
 * exact. */
#define WEIGHT     0.5f
#ifndef DEPTH_REG          /* test_gf108_ps11.c has its own */
#define DEPTH_REG  5ul
#endif

static v9x_u32 words[128];
static v9x_u32 used;
static v9x_u32 program_words[PROGRAM_WORDS];
/* Programs run through the model, and the largest one's size. */
static v9x_u32 checked;
static v9x_u32 largest;
/* Fog after the shader for the next cases, and its colour. */
static v9x_u32 fog_on;
static float fog_rgb[3];
/* The lookups of the program being run, by stage. */
static v9x_u32 cube_stages;

static void put(v9x_u32 word)
{
    words[used++] = word;
}

static float as_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* The shared texture: test_intel_hsw_ps11.c's. */
static void texel(v9x_u32 stage, v9x_u32 count, const float *coords,
                  float rgba[4])
{
    float s = 0.0f;
    v9x_u32 k;

    for (k = 0ul; k < count; ++k) {
        s += coords[k] * (0.31f + 0.17f * (float)k);
    }
    for (k = 0ul; k < 4ul; ++k) {
        rgba[k] = 0.5f + 0.45f * (float)sin((double)(s + 0.7f * (float)k +
                                                     0.3f * (float)stage));
    }
}

static void interpreter_texel(void *user, v9x_u32 stage, v9x_u32 count,
                              const float *coords, float rgba[4])
{
    (void)user;
    texel(stage, count, coords, rgba);
}

/* The model's sampler: a cube's direction taken as it comes, so a program
 * that did not divide it would be caught (test_nv50_ps11.c says why). */
static void sim_texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                      const float *coords, float rgba[4])
{
    CHECK(lod == V9X_GA102_SH_LOD_AUTO);
    CHECK(handle < 4ul);
    CHECK((shape == V9X_GA102_SH_TEX_CUBE) ==
          ((cube_stages & (1ul << handle)) != 0ul));
    texel(handle, shape == V9X_GA102_SH_TEX_2D ? 2ul : 3ul, coords, rgba);
}

/* Attribute a, component c at pixel p: test_intel_hsw_ps11.c's planes
 * at its barycentrics, so the same pixels straddle a kill. */
static float attribute(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    float b1 = 0.05f + 0.11f * (float)p;
    float b2 = 0.9f - 0.1f * (float)p;
    float pp = 0.6f - 0.13f * (float)a + 0.07f * (float)c;
    float q = -0.4f + 0.11f * (float)c - 0.05f * (float)a;
    float r = 0.15f + 0.09f * (float)((a * 3ul + c) % 7ul) - 0.2f;

    return pp * b1 + q * b2 + r;
}

static void zero_env(V9X_PS11_ENV *env)
{
    memset(env, 0, sizeof(*env));
}

/* Drawn flat: the colours' eight floats, less v1's alpha, the fog. */
static v9x_u32 flat_on;
#define FLAT_END ((0x80ul + 7ul * 4ul) / 4ul)

/* The header names each varying the program reads as perspective or, of a
 * flat triangle's colours, as constant, and no other; and says whether it
 * discards and writes a depth. */
static void check_header(const char *name, const struct ga102_sim *sim,
                         const V9X_PS11_PROGRAM *program)
{
    v9x_u32 at;
    v9x_u32 code;
    int right = 1;

    for (at = 0x80ul / 4ul; at < 0xe0ul / 4ul; ++at) {
        code = (program_words[6ul + (at - 0x20ul) / 16ul] >>
                (((at - 0x20ul) % 16ul) * 2ul)) & 3ul;
        /* Read plainly 1 and flat 2; named perspective 2 and flat 1. */
        if (code != (sim->in_read[at] != 0ul ? 3ul - sim->in_read[at]
                                             : 0ul) ||
            (code != 0ul &&
             (code == 1ul) != (flat_on != 0ul && at < FLAT_END))) {
            right = 0;
        }
    }
    if (!right) {
        printf("FAIL %s: the header names other varyings\n", name);
        ++failures;
    }
    CHECK(((program_words[0] >> 15) & 1ul) ==
          (program->has_kill != 0ul ? 1ul : 0ul));
    CHECK((program_words[19] & 2ul) ==
          (program->depth != 0ul ? 2ul : 0ul));
    CHECK(program_words[18] == 0xful);
}

static void check_shaded(const char *name, const V9X_PS11_PROGRAM *program,
                         const V9X_PS11_ENV *env, v9x_u32 expect_killed_some)
{
    static struct ga102_sim sim;
    struct v9x_ga102_ps11_desc desc;
    struct v9x_ga102_program built;
    v9x_u32 constants[V9X_GA102_PS11_C_WORDS];
    v9x_u32 hazard;
    v9x_u32 p;
    v9x_u32 a;
    v9x_u32 c;
    v9x_u32 killed = 0ul;
    v9x_status status;
    int bad = 0;

    desc.cube = env->cube;
    desc.projected = env->projected;
    desc.unbound = env->unbound;
    desc.fog = fog_on;
    desc.flat = flat_on;
    cube_stages = env->cube;
    status = v9x_ga102_ps11_build(program_words, PROGRAM_WORDS, program,
                                  &desc, &built);
    if (status != V9X_STATUS_OK) {
        printf("FAIL %s: does not build (status %lu)\n", name,
               (unsigned long)status);
        ++failures;
        return;
    }
    ++checked;
    if (built.words > largest) {
        largest = built.words;
    }
    CHECK(built.registers <= 66ul && built.registers >= 4ul);
    hazard = ga102_sh_hazard(program_words + V9X_GA102_SPH_WORDS,
                             built.words - V9X_GA102_SPH_WORDS);
    if (hazard != 0ul) {
        printf("FAIL %s: instruction %lu runs too early\n", name,
               (unsigned long)(hazard - 1ul));
        ++failures;
    }
    v9x_ga102_ps11_constants(program, env, constants);
    for (c = 0ul; c < 3ul; ++c) {
        constants[V9X_GA102_PS11_C_FOG + c] = as_bits(fog_rgb[c]);
    }

    for (p = 0ul; p < PIXELS; ++p) {
        V9X_PS11_PIXEL pixel;
        float out[4];
        float depth = -1.0f;
        int kept;

        memset(&sim, 0xcc, sizeof(sim));  /* registers start as garbage */
        sim.killed = 0;
        memset(sim.pred, 0, sizeof(sim.pred));
        memset(sim.in_read, 0, sizeof(sim.in_read));
        memcpy(sim.c, constants, sizeof(constants));
        sim.in[0x7cul / 4ul] = as_bits(WEIGHT);
        for (a = 0ul; a < ATTRIBUTES; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                float value = attribute(p, a, c);

                if (a < 2ul) {
                    pixel.v[a][c] = value;
                } else {
                    pixel.tc[a - 2ul][c] = value;
                }
                /* A flat one comes as it is. */
                sim.in[V9X_GA102_ATTR_GENERIC(a) / 4ul + c] = as_bits(
                    flat_on != 0ul && 4ul * a + c < 7ul ? value
                                                        : value * WEIGHT);
            }
        }
        kept = v9x_ps11_run_depth(program, env, &pixel, interpreter_texel, 0,
                                  out, &depth);
        if (!kept) {
            ++killed;
        }
        /* Fog: r0 clamped, then (c - fog) f + fog with f v1.w. */
        if (fog_on) {
            float f = pixel.v[1][3];

            for (c = 0ul; c < 4ul; ++c) {
                out[c] = out[c] < 0.0f ? 0.0f : out[c] > 1.0f ? 1.0f : out[c];
            }
            for (c = 0ul; c < 3ul; ++c) {
                out[c] = (out[c] - fog_rgb[c]) * f + fog_rgb[c];
            }
        }
        if (!ga102_sim_run(&sim, program_words + V9X_GA102_SPH_WORDS,
                           built.words - V9X_GA102_SPH_WORDS, sim_texel)) {
            printf("FAIL %s: the model stopped at instruction %lu (%s)\n",
                   name, (unsigned long)sim.error_at, sim.error);
            ++failures;
            return;
        }
        if (p == 0ul) {
            check_header(name, &sim, program);
        }
        if (kept != !sim.killed) {
            printf("FAIL %s: pixel %lu kill differs (interpreter %s)\n",
                   name, (unsigned long)p, kept ? "kept" : "killed");
            bad = 1;
        }
        if (!kept) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            float got = ga102_sim_reg(&sim, c);

            if (!(fabs((double)(got - out[c])) <= (double)TOLERANCE)) {
                printf("FAIL %s: pixel %lu channel %lu: program %f, "
                       "interpreter %f\n", name, (unsigned long)p,
                       (unsigned long)c, (double)got, (double)out[c]);
                bad = 1;
            }
        }
        if (program->depth != 0ul &&
            !(fabs((double)(ga102_sim_reg(&sim, DEPTH_REG) - depth)) <=
              (double)TOLERANCE)) {
            printf("FAIL %s: pixel %lu depth: program %f, interpreter %f\n",
                   name, (unsigned long)p,
                   (double)ga102_sim_reg(&sim, DEPTH_REG), (double)depth);
            bad = 1;
        }
    }
    if (expect_killed_some && (killed == 0ul || killed == PIXELS)) {
        printf("FAIL %s: the inputs killed %lu of %lu; the test needs some "
               "of each\n", name, (unsigned long)killed,
               (unsigned long)PIXELS);
        bad = 1;
    }
    if (bad) {
        ++failures;
    }
}

static void check_program(const char *name, const V9X_PS11_PROGRAM *program,
                          const V9X_PS11_ENV *env, v9x_u32 expect_killed_some)
{
    check_shaded(name, program, env, expect_killed_some);
    flat_on = 1ul;
    check_shaded(name, program, env, expect_killed_some);
    flat_on = 0ul;
}

static void check_case(const char *name, const V9X_PS11_ENV *env,
                       v9x_u32 expect_killed_some)
{
    V9X_PS11_PROGRAM program;
    v9x_u32 where;

    if (v9x_ps11_parse(words, used, &program, &where) != V9X_PS11_OK) {
        printf("FAIL %s: does not parse at %lu\n", name,
               (unsigned long)where);
        ++failures;
        return;
    }
    check_program(name, &program, env, expect_killed_some);
}

static void cases(void)
{
    V9X_PS11_ENV env;
    v9x_u32 k;

    /* tex t0; mov r0, t0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("tex", &env, 0ul);
    env.cube = 1ul;
    check_case("tex cube", &env, 0ul);
    env.cube = 0ul;
    env.projected = 1ul;
    check_case("tex projected", &env, 0ul);

    /* tex t0; texkill t1; mov r0, t0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 1, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("texkill", &env, 1ul);

    /* tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3vspec t3, t0
     * (a cube); mov r0.rgb, t3; mov r0.a, v0.a */
    zero_env(&env);
    env.cube = 0x8ul;
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3VSPEC); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, AAAA, 0));
    put(END);
    check_case("texm3x3vspec", &env, 0ul);

    /* tex t0; texbem t1, t0; tex t2; tex t3; mul r0.rgb, t1, c0;
     * + mul r0.a, t2, t3 */
    zero_env(&env);
    env.c[0][0] = 0.9f; env.c[0][1] = 0.6f; env.c[0][2] = 0.3f;
    env.c[0][3] = 1.0f;
    env.bump[1][0] = 0.25f; env.bump[1][1] = -0.1f;
    env.bump[1][2] = 0.05f; env.bump[1][3] = 0.3f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXBEM); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEX); put(DST(T, 2, ALL, 0, 0));
    put(OP_TEX); put(DST(T, 3, ALL, 0, 0));
    put(OP_MUL); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(SRC(C, 0, XYZW, 0));
    put(OP_MUL | COISSUE); put(DST(R, 0, A, 0, 0)); put(SRC(T, 2, XYZW, 0));
    put(SRC(T, 3, XYZW, 0));
    put(END);
    check_case("texbem co-issued", &env, 0ul);

    /* tex t0; texbeml t1, t0_bx2 on a projected stage; mov r0, t1 */
    env.projected = 0x2ul;
    env.luminance[1][0] = 0.7f;
    env.luminance[1][1] = 0.2f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXBEML); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(END);
    check_case("texbeml projected", &env, 0ul);

    /* texcoord t0; texm3x3pad t1, t0_bx2; texm3x3pad t2, t0_bx2;
     * texm3x3spec t3, t0_bx2, c4 (a cube); mov r0, t3 */
    zero_env(&env);
    env.cube = 0x8ul;
    env.c[4][0] = 0.2f; env.c[4][1] = -0.6f; env.c[4][2] = 0.75f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEXCOORD); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_TEXM3X3SPEC); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(SRC(C, 4, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(END);
    check_case("texm3x3spec", &env, 0ul);

    /* texcoord t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3tex t3,
     * t0 (a 3D texture, not a cube); mul r0, t3, t0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEXCOORD); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3TEX); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MUL); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("texm3x3tex", &env, 0ul);

    /* Every arithmetic instruction and modifier, a def among them. */
    zero_env(&env);
    for (k = 0ul; k < 8ul; ++k) {
        env.c[k][0] = 0.1f * (float)k - 0.3f;
        env.c[k][1] = 1.5f - 0.2f * (float)k;    /* some clamp at 1 */
        env.c[k][2] = -1.25f + 0.25f * (float)k; /* some clamp at -1 */
        env.c[k][3] = 0.45f;
    }
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_DEF); put(DST(C, 1, ALL, 0, 0));
    put(0x3f400000ul); put(0xbf000000ul); put(0x3e800000ul);
    put(0x3fc00000ul);                       /* 0.75 -0.5 0.25 1.5 */
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(OP_MAD); put(DST(R, 1, ALL, 1, 1)); put(SRC(C, 1, XYZW, 4));
    put(SRC(V, 1, XYZW, 6)); put(SRC(R, 0, AAAA, 1));
    put(OP_DP3); put(DST(R, 0, RGB, 0, 15)); put(SRC(R, 1, XYZW, 2));
    put(SRC(C, 2, XYZW, 3));
    put(OP_LRP | COISSUE); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(SRC(R, 1, XYZW, 0)); put(SRC(C, 2, XYZW, 0));
    put(OP_CND); put(DST(R, 1, ALL, 0, 0)); put(SRC(R, 0, AAAA, 0));
    put(SRC(R, 0, XYZW, 0)); put(SRC(V, 1, XYZW, 5));
    put(OP_ADD); put(DST(R, 0, ALL, 0, 0)); put(SRC(R, 1, XYZW, 0));
    put(SRC(C, 3, XYZW, 1));
    put(OP_SUB); put(DST(R, 0, RGB, 0, 0)); put(SRC(R, 0, XYZW, 0));
    put(SRC(C, 1, XYZW, 0));
    put(OP_MUL); put(DST(R, 0, ALL, 0, 2)); put(SRC(R, 0, XYZW, 0));
    put(SRC(V, 0, XYZW, 0));
    put(END);
    check_case("arithmetic", &env, 0ul);

    /* Two constants in one instruction, and r1 read before it is
     * written (it is zero). */
    zero_env(&env);
    env.c[2][0] = 0.3f; env.c[2][1] = -0.4f; env.c[2][2] = 0.5f;
    env.c[2][3] = 0.6f;
    env.c[5][0] = 0.25f; env.c[5][1] = 0.5f; env.c[5][2] = -0.75f;
    env.c[5][3] = 1.0f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_MAD); put(DST(R, 0, ALL, 0, 0)); put(SRC(C, 2, XYZW, 0));
    put(SRC(C, 5, XYZW, 0)); put(SRC(R, 1, XYZW, 0));
    put(OP_ADD); put(DST(R, 0, RGB, 0, 0)); put(SRC(R, 0, XYZW, 0));
    put(SRC(C, 5, XYZW, 6));
    put(END);
    check_case("two constants", &env, 0ul);

    /* cnd both ways: r0.a from v0.a + v1.a, either side of 0.5. */
    zero_env(&env);
    env.c[0][0] = 0.2f; env.c[0][1] = 0.4f; env.c[0][2] = 0.6f;
    env.c[0][3] = 0.8f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_ADD); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, AAAA, 0));
    put(SRC(V, 1, AAAA, 0));
    put(OP_CND); put(DST(R, 0, ALL, 0, 0)); put(SRC(R, 0, AAAA, 0));
    put(SRC(C, 0, XYZW, 0)); put(SRC(V, 1, XYZW, 0));
    put(END);
    check_case("cnd", &env, 0ul);

    /* The same fogged: some channels leave [0, 1] and are clamped first. */
    fog_on = 1ul;
    fog_rgb[0] = 0.25f; fog_rgb[1] = 0.5f; fog_rgb[2] = 1.0f;
    check_case("cnd fog", &env, 0ul);

    /* Fog with texkill: the kept pixels fogged, the rest still killed. */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 1, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("texkill fog", &env, 1ul);
    fog_on = 0ul;

    /* An unbound stage reads (0, 0, 0, 1); texkill still kills. */
    zero_env(&env);
    env.unbound = 1ul;
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 1, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("texkill unbound", &env, 1ul);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("tex unbound", &env, 0ul);

    /* A shader that reads nothing and writes nothing outputs r0's zero. */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_MOV); put(DST(R, 1, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(END);
    check_case("r0 never written", &env, 0ul);
}

/* What 1.1 has beyond the GeForce 210's set, and 1.2 and 1.3. */
static void more_cases(void)
{
    V9X_PS11_ENV env;
    v9x_u32 k;

    /* 1.1's texreg2ar and texreg2gb (2026-12-20): tex t0; texreg2ar t1,
     * t0; texreg2gb t2, t0; texreg2ar t3, t0 (a cube: b third);
     * mul r0, t1, t2; mad r0, t3, c0, r0 */
    zero_env(&env);
    env.cube = 0x8ul;
    env.c[0][0] = 0.5f; env.c[0][1] = -0.25f; env.c[0][2] = 0.75f;
    env.c[0][3] = 0.3f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXREG2AR); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXREG2GB); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXREG2AR); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MUL); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(SRC(T, 2, XYZW, 0));
    put(OP_MAD); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(SRC(C, 0, XYZW, 0)); put(SRC(R, 0, XYZW, 0));
    put(END);
    check_case("texreg2ar texreg2gb", &env, 0ul);

    /* texm3x2: tex t0; texm3x2pad t1, t0_bx2; texm3x2tex t2, t0_bx2;
     * mov r0, t2 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X2PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_TEXM3X2TEX); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 2, XYZW, 0));
    put(END);
    check_case("texm3x2tex", &env, 0ul);

    /* 1.3's texm3x2depth: texcoord t0; texm3x2pad t1, t0;
     * texm3x2depth t2, t0; mov r0, v0 - and with t0_bx2, some depths
     * held at 0 or 1 - and under a texkill. */
    zero_env(&env);
    for (k = 0ul; k < 3ul; ++k) {
        used = 0ul;
        put(VER(1ul, 3ul));
        put(OP_TEXCOORD); put(DST(T, 0, ALL, 0, 0));
        if (k == 2ul) {
            put(OP_TEXKILL); put(DST(T, 3, ALL, 0, 0));
        }
        put(OP_TEXM3X2PAD); put(DST(T, 1, ALL, 0, 0));
        put(SRC(T, 0, XYZW, k == 1ul ? 4 : 0));
        put(OP_TEXM3X2DEPTH); put(DST(T, 2, ALL, 0, 0));
        put(SRC(T, 0, XYZW, k == 1ul ? 4 : 0));
        put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
        put(END);
        check_case(k == 0ul ? "ps.1.3 texm3x2depth" :
                   k == 1ul ? "ps.1.3 texm3x2depth bx2" :
                              "ps.1.3 texm3x2depth texkill", &env, 0ul);
    }

    /* 1.2: tex t0; texreg2rgb t1, t0; texdp3tex t2, t0; texdp3 t3, t0;
     * dp4 r0, t1, t2; cmp r1, r0_bias, t3, v0; add r0, r1, r0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 2ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXREG2RGB); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXDP3TEX); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXDP3); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_DP4); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(SRC(T, 2, XYZW, 0));
    put(OP_CMP); put(DST(R, 1, ALL, 0, 0)); put(SRC(R, 0, XYZW, 2));
    put(SRC(T, 3, XYZW, 0)); put(SRC(V, 0, XYZW, 0));
    put(OP_ADD); put(DST(R, 0, ALL, 0, 0)); put(SRC(R, 1, XYZW, 0));
    put(SRC(R, 0, XYZW, 0));
    put(END);
    check_case("ps.1.2 texreg2rgb texdp3 dp4 cmp", &env, 0ul);

    /* The same on a cube stage 1 (texreg2rgb's three coordinates). */
    env.cube = 0x2ul;
    check_case("ps.1.2 texreg2rgb cube", &env, 0ul);

    /* 1.2's texm3x3: texcoord t0; texm3x3pad t1, t0; texm3x3pad t2, t0;
     * texm3x3 t3, t0; dp3 r0, t3, c1; cmp r0.a, v0.a_bias... as
     * mov r0.a, t3.a */
    zero_env(&env);
    env.c[1][0] = 0.4f; env.c[1][1] = 0.5f; env.c[1][2] = -0.6f;
    used = 0ul;
    put(VER(1ul, 3ul));
    put(OP_TEXCOORD); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_DP3); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(SRC(C, 1, XYZW, 0));
    put(OP_CMP | COISSUE); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, AAAA, 2));
    put(SRC(T, 3, XYZW, 0)); put(SRC(C, 1, XYZW, 0));
    put(END);
    check_case("ps.1.3 texm3x3", &env, 0ul);

    /* cmp on a def constant, as V9XTNLP's PsDp4Cmp: def c0 0.25;
     * def c1 (1, -1, 1, -1); tex t0; dp4 r1, t0, c0; cmp r0, c1, r1, t0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 2ul));
    put(OP_DEF); put(DST(C, 0, ALL, 0, 0));
    put(0x3e800000ul); put(0x3e800000ul); put(0x3e800000ul);
    put(0x3e800000ul);
    put(OP_DEF); put(DST(C, 1, ALL, 0, 0));
    put(0x3f800000ul); put(0xbf800000ul); put(0x3f800000ul);
    put(0xbf800000ul);
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_DP4); put(DST(R, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(SRC(C, 0, XYZW, 0));
    put(OP_CMP); put(DST(R, 0, ALL, 0, 0)); put(SRC(C, 1, XYZW, 0));
    put(SRC(R, 1, XYZW, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("ps.1.2 cmp on def", &env, 0ul);
}

/* What is not translated is refused. */
static void refusals(void)
{
    V9X_PS11_PROGRAM program;
    struct v9x_ga102_ps11_desc desc;
    struct v9x_ga102_program built;
    v9x_u32 where;

    memset(&desc, 0, sizeof(desc));
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXBEM); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    CHECK(v9x_ga102_ps11_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_OK);

    /* texbem on a cube stage. */
    desc.cube = 0x2ul;
    CHECK(v9x_ga102_ps11_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_UNSUPPORTED);
    desc.cube = 0ul;

    /* Too little room, for the header or for the code. */
    CHECK(v9x_ga102_ps11_build(program_words, 16ul, &program, &desc,
                               &built) == V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(v9x_ga102_ps11_build(program_words, 64ul, &program, &desc,
                               &built) == V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* The constant block's layout (ga102_ps11.h). */
static void constants(void)
{
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    v9x_u32 out[V9X_GA102_PS11_C_WORDS];
    v9x_u32 where;

    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_DEF); put(DST(C, 3, ALL, 0, 0));
    put(0x3f400000ul); put(0xbf000000ul); put(0x3e800000ul);
    put(0x3fc00000ul);                       /* 0.75 -0.5 0.25 1.5 */
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(C, 3, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);

    zero_env(&env);
    env.c[0][0] = 0.25f;
    env.c[3][0] = -0.125f;          /* the def wins */
    env.c[7][1] = 2.0f;             /* clamped      */
    env.bump[2][3] = -0.75f;
    env.luminance[1][1] = 0.5f;
    v9x_ga102_ps11_constants(&program, &env, out);

    CHECK(out[0] == 0ul && out[3] == 0ul);
    CHECK(as_float(out[4]) == 0.25f);
    CHECK(as_float(out[16]) == 0.75f && as_float(out[19]) == 1.0f);
    CHECK(as_float(out[33]) == 1.0f);
    CHECK(as_float(out[V9X_GA102_PS11_C_BUMP + 2ul * 4ul + 3ul]) == -0.75f);
    CHECK(as_float(out[V9X_GA102_PS11_C_LUMINANCE + 1ul * 2ul + 1ul]) ==
          0.5f);
}

unsigned int v9x_run_ga102_ps11_tests(void)
{
    failures = 0u;
    checked = 0ul;
    largest = 0ul;
    fog_on = 0ul;
    cases();
    more_cases();
    printf("INFO ga102_ps11: %lu programs held to the interpreter, the "
           "largest %lu words\n", (unsigned long)checked,
           (unsigned long)largest);
    refusals();
    constants();
    return failures;
}
