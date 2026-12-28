/*
 * The Gen7.5 pixel shader 1.x kernels (src\chipsets\intel\hsw_ps11.c),
 * each run in the host EU model (hsw_eu_sim.c) on eight pixels and held to
 * the reference interpreter (src\display32\d3d\d3d_ps11_ref.c): r0 within
 * a float tolerance, and the same pixels killed.
 *
 * The inputs are linear planes the kernel interpolates itself, push
 * constants in the layout intel_hsw_ps11.h gives, and one texture lookup
 * both sides share: a smooth function of the coordinates, so a mismatch
 * is the program's logic, not a sampler's. The shaders are written for
 * these tests, after the instruction patterns 3DMark 2001 SE's use
 * (docs\decisions\2026-10-29-haswell-ddi8-step3-what-nature-asks.md).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "hsw_eu_sim.h"
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps11.h"
#include "velocity9x/ps11.h"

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
#define OP_LRP          18ul
#define OP_CND          80ul
#define OP_DEF          81ul
#define OP_TEXCOORD     64ul
#define OP_TEXKILL      65ul
#define OP_TEX          66ul
#define OP_TEXBEM       67ul
#define OP_TEXBEML      68ul
#define OP_TEXM3X3PAD   73ul
#define OP_TEXM3X3TEX   74ul
#define OP_TEXM3X3SPEC  76ul
#define OP_TEXM3X3VSPEC 77ul
#define OP_DP4          9ul
#define OP_CMP          88ul
#define OP_TEXREG2AR    69ul
#define OP_TEXREG2GB    70ul
#define OP_TEXM3X2PAD   71ul
#define OP_TEXM3X2TEX   72ul
#define OP_TEXREG2RGB   82ul
#define OP_TEXDP3TEX    83ul
#define OP_TEXDP3       85ul
#define OP_TEXM3X3      86ul
#define OP_TEXM3X2DEPTH 84ul

#define CONST_GRF  ((v9x_u8)4u)
#define SETUP_GRF  ((v9x_u8)11u)
#define KERNEL_DWORDS 2048ul
#define TOLERANCE  2.0e-4f

static v9x_u32 words[128];
/* Fog after the shader for the next check_case: off, or on with this
 * colour. */
static v9x_u8 fog_on;
static float fog_rgb[3];
static v9x_u32 used;
static v9x_u32 kernel[KERNEL_DWORDS];

static void put(v9x_u32 word)
{
    words[used++] = word;
}

/* The shared texture: smooth in every coordinate, different per stage
 * and channel, within [0, 1]. */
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

static void sim_texel(void *user, v9x_u32 sampler, v9x_u32 bti,
                      v9x_u32 count, const float *coords, float rgba[4])
{
    (void)user;
    /* Stage N is sampler N and binding table entry 1 + N. */
    if (bti != sampler + 1ul) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = -99.0f;
        return;
    }
    texel(sampler, count, coords, rgba);
}

/* Plane coefficients for attribute a, component c: p, q, r. */
static void plane(v9x_u32 a, v9x_u32 c, float pqr[3])
{
    pqr[0] = 0.6f - 0.13f * (float)a + 0.07f * (float)c;
    pqr[1] = -0.4f + 0.11f * (float)c - 0.05f * (float)a;
    pqr[2] = 0.15f + 0.09f * (float)((a * 3ul + c) % 7ul) - 0.2f;
}

/* tests\host\test_intel_hsw_ps20.c: the same shader through hsw_ps20.c,
 * which draws a DirectX 9 context's ps_1_1. */
unsigned int v9x_check_hsw_ps20_ps11(const char *name, const v9x_u32 *tokens,
                                     v9x_u32 count, const V9X_PS11_ENV *env,
                                     int fogged);

/* Run program's kernel on eight pixels and the interpreter on each. */
static void check_case(const char *name, const V9X_PS11_ENV *env,
                       v9x_u32 expect_killed_some)
{
    static struct v9x_hsw_sim sim;
    V9X_PS11_PROGRAM program;
    struct v9x_hsw_ps11_desc desc;
    v9x_u32 where;
    v9x_u32 dwords = 0ul;
    v9x_u32 channel;
    v9x_u32 a;
    v9x_u32 c;
    v9x_u32 killed = 0ul;
    int bad = 0;

    if (v9x_ps11_parse(words, used, &program, &where) != V9X_PS11_OK) {
        printf("FAIL %s: does not parse at %lu\n", name,
               (unsigned long)where);
        ++failures;
        return;
    }
    desc.const_grf = CONST_GRF;
    desc.setup_grf = SETUP_GRF;
    desc.cube = env->cube;
    desc.projected = env->projected;
    desc.unbound = env->unbound;
    desc.fog = fog_on;
    for (c = 0ul; c < 3ul; ++c) {
        desc.fog_rgb[c] = v9x_hsw_sim_bits(fog_rgb[c]);
    }
    if (v9x_intel_hsw_ps11_build(kernel, KERNEL_DWORDS, &program, &desc,
                                 &dwords) != V9X_STATUS_OK) {
        printf("FAIL %s: does not build\n", name);
        ++failures;
        return;
    }

    memset(&sim, 0, sizeof(sim));
    sim.sample = sim_texel;
    for (channel = 0ul; channel < 8ul; ++channel) {
        sim.grf[2][channel] = v9x_hsw_sim_bits(0.05f + 0.11f * (float)channel);
        sim.grf[3][channel] = v9x_hsw_sim_bits(0.9f - 0.1f * (float)channel);
    }
    for (a = 0ul; a < V9X_HSW_PS11_ATTRIBUTES; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            float pqr[3];
            v9x_u32 *reg = sim.grf[SETUP_GRF + 2ul * a + c / 2ul];
            v9x_u32 at = 4ul * (c % 2ul);

            plane(a, c, pqr);
            reg[at + 0ul] = v9x_hsw_sim_bits(pqr[0]);
            reg[at + 1ul] = v9x_hsw_sim_bits(pqr[1]);
            reg[at + 3ul] = v9x_hsw_sim_bits(pqr[2]);
        }
    }
    for (a = 0ul; a < 8ul; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            float value = env->c[a][c];

            value = value > 1.0f ? 1.0f : (value < -1.0f ? -1.0f : value);
            sim.grf[CONST_GRF + a / 2ul][4ul * (a % 2ul) + c] =
                v9x_hsw_sim_bits(value);
        }
    }
    for (a = 0ul; a < 4ul; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            sim.grf[CONST_GRF + V9X_HSW_PS11_CONST_BUMP + a / 2ul]
                   [4ul * (a % 2ul) + c] = v9x_hsw_sim_bits(env->bump[a][c]);
        }
        sim.grf[CONST_GRF + V9X_HSW_PS11_CONST_LUMINANCE][2ul * a] =
            v9x_hsw_sim_bits(env->luminance[a][0]);
        sim.grf[CONST_GRF + V9X_HSW_PS11_CONST_LUMINANCE][2ul * a + 1ul] =
            v9x_hsw_sim_bits(env->luminance[a][1]);
    }

    if (!v9x_hsw_sim_run(&sim, kernel, dwords)) {
        printf("FAIL %s: the kernel did not run to its end (error %d, "
               "%lu executed)\n", name, sim.error,
               (unsigned long)sim.executed);
        ++failures;
        return;
    }

    for (channel = 0ul; channel < 8ul; ++channel) {
        V9X_PS11_PIXEL pixel;
        float b1 = v9x_hsw_sim_float(sim.grf[2][channel]);
        float b2 = v9x_hsw_sim_float(sim.grf[3][channel]);
        float out[4];
        float depth = -1.0f;
        int kept;

        for (a = 0ul; a < V9X_HSW_PS11_ATTRIBUTES; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                float pqr[3];
                float value;

                plane(a, c, pqr);
                value = pqr[0] * b1 + pqr[1] * b2 + pqr[2];
                if (a < V9X_HSW_PS11_ATTR_TEXCOORD) {
                    pixel.v[a][c] = value;
                } else {
                    pixel.tc[a - V9X_HSW_PS11_ATTR_TEXCOORD][c] = value;
                }
            }
        }
        kept = v9x_ps11_run_depth(&program, env, &pixel, interpreter_texel,
                                  0, out, &depth);
        if (!kept) {
            ++killed;
        }
        if (kept != (int)((sim.rt_mask >> channel) & 1ul)) {
            printf("FAIL %s: pixel %lu kill differs (interpreter %s)\n",
                   name, (unsigned long)channel, kept ? "kept" : "killed");
            bad = 1;
        }
        if (!kept) {
            continue;
        }
        /* Fog: the colour clamped, then (colour - fog) f + fog with f the
         * specular alpha, as Direct3D fogs a shader's result. */
        if (fog_on) {
            float f = pixel.v[1][3];

            for (c = 0ul; c < 4ul; ++c) {
                out[c] = out[c] < 0.0f ? 0.0f : out[c] > 1.0f ? 1.0f : out[c];
            }
            for (c = 0ul; c < 3ul; ++c) {
                out[c] = (out[c] - fog_rgb[c]) * f + fog_rgb[c];
            }
        }
        for (c = 0ul; c < 4ul; ++c) {
            float got = v9x_hsw_sim_float(sim.message[c][channel]);

            if (fabs((double)(got - out[c])) > (double)TOLERANCE) {
                printf("FAIL %s: pixel %lu channel %lu: kernel %f, "
                       "interpreter %f\n", name, (unsigned long)channel,
                       (unsigned long)c, (double)got, (double)out[c]);
                bad = 1;
            }
        }
        /* texm3x2depth: the depth, the register after the colour. */
        if (program.depth != 0ul) {
            float got = v9x_hsw_sim_float(sim.message[4][channel]);

            if (!(depth >= 0.0f && depth <= 1.0f) ||
                fabs((double)(got - depth)) > (double)TOLERANCE) {
                printf("FAIL %s: pixel %lu depth: kernel %f, interpreter "
                       "%f\n", name, (unsigned long)channel, (double)got,
                       (double)depth);
                bad = 1;
            }
        }
    }
    if (expect_killed_some && (killed == 0ul || killed == 8ul)) {
        printf("FAIL %s: the inputs killed %lu of 8; the test needs some "
               "of each\n", name, (unsigned long)killed);
        bad = 1;
    }
    CHECK(sim.message_length == (program.depth != 0ul ? 5ul : 4ul));
    if (bad) {
        ++failures;
    }
    /* The DirectX 9 path draws 1.x but not the instructions only the
     * PS 1.1 kernels run (`extended`, velocity9x\ps11.h). */
    if (!program.extended) {
        failures += v9x_check_hsw_ps20_ps11(name, words, used, env,
                                            fog_on != 0u);
    }
}

static void zero_env(V9X_PS11_ENV *env)
{
    memset(env, 0, sizeof(*env));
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

    /* The same from a cube. */
    env.cube = 1ul;
    check_case("tex cube", &env, 0ul);

    /* Only t2 sampled, the stages' own program for a texture on stage 2
     * alone (V9XD32 T18 Stage2, 2026-12-19): tex t2; mov r0, v0;
     * mov r0.rgb, t2 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 2, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 2, XYZW, 0));
    put(END);
    check_case("tex t2 alone", &env, 0ul);

    /* tex t0; texkill t1; mov r0, t0: the planes put t1 either side of
     * zero across the eight pixels. */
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
     * t0 (a volume, not a cube); mul r0, t3, t0 */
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

    /* cnd both ways: r0.a from v0.a, which the planes put either side of
     * 0.5. */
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
    fog_on = 1u;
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
    fog_on = 0u;

    /* A stage with no texture reads (0, 0, 0, 1) on both sides: 3DMark
     * 2001 SE's Advanced Pixel Shader test draws its reflection pass with
     * every stage cleared and tex t0 (the 4570, boot 144). texkill t1 still
     * kills. */
    zero_env(&env);
    env.unbound = 1ul;
    check_case("texkill unbound", &env, 1ul);
    {
        V9X_PS11_PROGRAM program;
        V9X_PS11_PIXEL pixel;
        v9x_u32 where;
        float out[4];

        used = 0ul;
        put(VER(1ul, 0ul));
        put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
        put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
        put(END);
        check_case("tex unbound", &env, 0ul);
        memset(&pixel, 0, sizeof(pixel));
        pixel.tc[0][0] = 0.3f;
        pixel.tc[0][1] = 0.6f;
        CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
        CHECK(v9x_ps11_run(&program, &env, &pixel, interpreter_texel, 0,
                           out) == 1);
        CHECK(out[0] == 0.0f && out[1] == 0.0f && out[2] == 0.0f &&
              out[3] == 1.0f);
    }
}

static void refusals(void)
{
    V9X_PS11_PROGRAM program;
    struct v9x_hsw_ps11_desc desc;
    v9x_u32 where;
    v9x_u32 dwords;

    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    desc.const_grf = CONST_GRF;
    desc.setup_grf = SETUP_GRF;
    desc.cube = 0ul;
    desc.projected = 0ul;
    desc.unbound = 0ul;
    desc.fog = 0u;
    /* Too little room, and registers that would overlap the kernel's. */
    CHECK(v9x_intel_hsw_ps11_build(kernel, 8ul, &program, &desc, &dwords) ==
          V9X_STATUS_INVALID_ARGUMENT);
    desc.setup_grf = 40u;
    CHECK(v9x_intel_hsw_ps11_build(kernel, KERNEL_DWORDS, &program, &desc,
                                   &dwords) == V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Sandy Bridge's kernel (v9x_intel_snb_ps11_build): Gen7's instruction for
 * instruction, except that each send first moves its payload to m1 on,
 * NoMask, and reads it from there with Gen6's function control. Two
 * stages, one sampled with three coordinates (texm3x3-style payloads are
 * not needed: tex on a cube does it), and texkill. Gen7 predicates the
 * write on the kill flag; Gen6 instead ANDs the flag into g1.7's pixel
 * mask and sends a two-register header (g0, g1) before the colours, the
 * write unpredicated.
 */
#define SNB_MRF_FILE 2ul
#define SNB_OPCODE(w)   ((w)[0] & 0x7ful)
#define SNB_DST_FILE(w) ((w)[1] & 3ul)
#define SNB_SRC0_FILE(w) (((w)[1] >> 5) & 3ul)
#define SNB_OP_MOV  0x01ul
#define SNB_OP_AND  0x05ul
#define SNB_OP_SEND 0x31ul
/* DW3 31 is EOT, outside the descriptor (hsw_eu.c). */

static void gen6_kernel(void)
{
    static v9x_u32 gen7[KERNEL_DWORDS];
    V9X_PS11_PROGRAM program;
    struct v9x_hsw_ps11_desc desc;
    v9x_u32 where;
    v9x_u32 gen7_used = 0ul;
    v9x_u32 gen6_used = 0ul;
    v9x_u32 i = 0ul;
    v9x_u32 j = 0ul;
    v9x_u32 moves = 0ul;
    v9x_u32 sends = 0ul;
    v9x_u32 ands = 0ul;
    v9x_u32 expect_moves[3];
    v9x_u32 expect_desc[3];
    v9x_u32 function;
    v9x_u32 k;

    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEX); put(DST(T, 1, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 2, ALL, 0, 0));
    put(OP_MUL); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(SRC(T, 1, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    desc.const_grf = CONST_GRF;
    desc.setup_grf = SETUP_GRF;
    desc.cube = 2ul;        /* stage 1 a cube: u v r */
    desc.projected = 0ul;
    desc.unbound = 0ul;
    desc.fog = 0u;
    CHECK(v9x_intel_hsw_ps11_build(gen7, KERNEL_DWORDS, &program, &desc,
                                   &gen7_used) == V9X_STATUS_OK);
    CHECK(v9x_intel_snb_ps11_build(kernel, KERNEL_DWORDS, &program, &desc,
                                   &gen6_used) == V9X_STATUS_OK);

    /* Two coordinates for stage 0, three for the cube, the header's two
     * and four colours. */
    expect_moves[0] = 2ul;
    expect_moves[1] = 3ul;
    expect_moves[2] = 6ul;
    for (k = 0ul; k < 2ul; ++k) {
        CHECK(v9x_intel_snb_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u,
                                          (v9x_u8)k, (v9x_u8)(1ul + k),
                                          &function) == V9X_STATUS_OK);
        CHECK(v9x_intel_hsw_eu_send_desc((v9x_u8)expect_moves[k], 4u, 0u,
                                         function, &expect_desc[k]) ==
              V9X_STATUS_OK);
    }
    CHECK(v9x_intel_snb_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                       &function) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_eu_send_desc(6u, 0u, 1u, function,
                                     &expect_desc[2]) == V9X_STATUS_OK);

    while (i < gen7_used && j < gen6_used) {
        if (SNB_OPCODE(&kernel[j]) == SNB_OP_AND) {
            /* and(1) g1.14<0;1,0>:UW f0.0:UW g1.14:UW {NoMask}: exec size
             * 1, NoMask, g1 the destination, the flag (ARF 30h, file 0)
             * src0 as Mesa's Gen6 discard has it, g1 src1. */
            CHECK(((kernel[j] >> 21) & 7ul) == 0ul &&
                  (kernel[j] & 0x00000200ul) != 0ul);
            CHECK(((kernel[j + 1ul] >> 21) & 0xfful) == 1ul);
            CHECK(((kernel[j + 2ul] >> 5) & 0xfful) == 0x30ul &&
                  SNB_SRC0_FILE(&kernel[j]) == 0ul);
            CHECK(((kernel[j + 3ul] >> 5) & 0xfful) == 1ul);
            ++ands;
            j += 4ul;
            continue;
        }
        if (SNB_OPCODE(&kernel[j]) == SNB_OP_MOV &&
            SNB_DST_FILE(&kernel[j]) == SNB_MRF_FILE) {
            /* m1 + n, in order. */
            CHECK(((kernel[j + 1ul] >> 21) & 0xfful) == 1ul + moves);
            ++moves;
            j += 4ul;
            continue;
        }
        if (SNB_OPCODE(&gen7[i]) == SNB_OP_SEND) {
            CHECK(SNB_OPCODE(&kernel[j]) == SNB_OP_SEND);
            CHECK(SNB_SRC0_FILE(&kernel[j]) == SNB_MRF_FILE);
            CHECK(((kernel[j + 2ul] >> 5) & 0xfful) == 1ul);  /* m1 */
            if (sends < 3ul) {
                CHECK(moves == expect_moves[sends]);
                CHECK((kernel[j + 3ul] & 0x7ffffffful) ==
                      expect_desc[sends]);
            }
            /* The samples as Gen7's; the write unpredicated (Gen7's is
             * predicated on the kill flag), EOT both. */
            if (sends < 2ul) {
                CHECK((kernel[j] & 0x000f0000ul) ==
                      (gen7[i] & 0x000f0000ul));
            } else {
                CHECK((gen7[i] & 0x000f0000ul) != 0ul &&
                      (kernel[j] & 0x000f0000ul) == 0ul &&
                      (kernel[j + 3ul] & 0x80000000ul) != 0ul);
            }
            ++sends;
            moves = 0ul;
        } else {
            CHECK(kernel[j] == gen7[i] && kernel[j + 1ul] == gen7[i + 1ul] &&
                  kernel[j + 2ul] == gen7[i + 2ul] &&
                  kernel[j + 3ul] == gen7[i + 3ul]);
        }
        i += 4ul;
        j += 4ul;
    }
    CHECK(i == gen7_used && j == gen6_used && sends == 3ul && ands == 1ul);
    CHECK(gen6_used == gen7_used + 4ul * (2ul + 3ul + 6ul + 1ul));
}

/*
 * Ivy Bridge's kernel (v9x_intel_ivb_ps11_build): Haswell's instruction
 * for instruction, except at a texkill's write. Predicating the EOT write
 * on the kill flag kills nothing on the HD 2500: V9XD32 T19 Kill drew all
 * 335 killed pixels (M-KCC008, boot 65). So, as Gen6 does: the flag ANDed
 * into g1.7's pixel mask, g0 and g1 copied to the two registers before the
 * colours (GRFs: Gen7 has no MRFs), and a six-register write with header,
 * unpredicated. Without texkill the kernel is Haswell's exactly.
 */
#define IVB_HEADER_GRF 110ul
#define IVB_GRF_FILE   1ul

static void ivb_kernel(void)
{
    static v9x_u32 gen7[KERNEL_DWORDS];
    V9X_PS11_PROGRAM program;
    struct v9x_hsw_ps11_desc desc;
    v9x_u32 where;
    v9x_u32 hsw_used = 0ul;
    v9x_u32 ivb_used = 0ul;
    v9x_u32 expect_desc;
    v9x_u32 function;
    v9x_u32 i;
    v9x_u32 j;

    desc.const_grf = CONST_GRF;
    desc.setup_grf = SETUP_GRF;
    desc.cube = 0ul;
    desc.projected = 0ul;
    desc.unbound = 0ul;
    desc.fog = 0u;

    /* No texkill: Haswell's kernel. */
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    CHECK(v9x_intel_hsw_ps11_build(gen7, KERNEL_DWORDS, &program, &desc,
                                   &hsw_used) == V9X_STATUS_OK);
    CHECK(v9x_intel_ivb_ps11_build(kernel, KERNEL_DWORDS, &program, &desc,
                                   &ivb_used) == V9X_STATUS_OK);
    CHECK(ivb_used == hsw_used);
    for (i = 0ul; i < hsw_used && i < ivb_used; ++i) {
        CHECK(kernel[i] == gen7[i]);
    }

    /* texkill: the same up to the write, then and, two movs, the write. */
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 1, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    CHECK(v9x_intel_hsw_ps11_build(gen7, KERNEL_DWORDS, &program, &desc,
                                   &hsw_used) == V9X_STATUS_OK);
    CHECK(v9x_intel_ivb_ps11_build(kernel, KERNEL_DWORDS, &program, &desc,
                                   &ivb_used) == V9X_STATUS_OK);
    CHECK(ivb_used == hsw_used + 4ul * 3ul);
    if (ivb_used != hsw_used + 4ul * 3ul || hsw_used < 4ul) {
        return;
    }
    for (i = 0ul; i + 4ul < hsw_used; ++i) {
        CHECK(kernel[i] == gen7[i]);
    }
    j = hsw_used - 4ul;

    /* and(1) g1.14<0;1,0>:UW f0.0:UW g1.14:UW {NoMask}, as Gen6's. */
    CHECK(SNB_OPCODE(&kernel[j]) == SNB_OP_AND);
    CHECK(((kernel[j] >> 21) & 7ul) == 0ul &&
          (kernel[j] & 0x00000200ul) != 0ul);
    CHECK(((kernel[j + 1ul] >> 21) & 0xfful) == 1ul);
    CHECK(((kernel[j + 2ul] >> 5) & 0xfful) == 0x30ul &&
          SNB_SRC0_FILE(&kernel[j]) == 0ul);
    CHECK(((kernel[j + 3ul] >> 5) & 0xfful) == 1ul);
    j += 4ul;

    /* mov(8) g110:UD g0:UD, mov(8) g111:UD g1:UD, NoMask, GRF to GRF. */
    for (i = 0ul; i < 2ul; ++i) {
        CHECK(SNB_OPCODE(&kernel[j]) == SNB_OP_MOV);
        CHECK((kernel[j] & 0x00000200ul) != 0ul);
        CHECK(SNB_DST_FILE(&kernel[j]) == IVB_GRF_FILE);
        CHECK(((kernel[j + 1ul] >> 21) & 0xfful) == IVB_HEADER_GRF + i);
        CHECK(((kernel[j + 2ul] >> 5) & 0xfful) == i);
        j += 4ul;
    }

    /* The write from g110, header and six registers, EOT, unpredicated;
     * Haswell's is predicated. */
    CHECK(v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                       &function) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_eu_send_desc(6u, 0u, 1u, function, &expect_desc) ==
          V9X_STATUS_OK);
    i = hsw_used - 4ul;
    CHECK(SNB_OPCODE(&kernel[j]) == SNB_OP_SEND);
    CHECK(SNB_SRC0_FILE(&kernel[j]) == IVB_GRF_FILE);
    CHECK(((kernel[j + 2ul] >> 5) & 0xfful) == IVB_HEADER_GRF);
    CHECK((kernel[j + 3ul] & 0x7ffffffful) == expect_desc);
    CHECK((kernel[j + 3ul] & 0x80000000ul) != 0ul);
    CHECK((gen7[i] & 0x000f0000ul) != 0ul &&
          (kernel[j] & 0x000f0000ul) == 0ul);
}

/* The push block as the kernels read it (intel_hsw_ps11.h), packed from an
 * environment: c_k clamped in register k / 2, half k % 2; stage s's bump
 * matrix in register 4 + s / 2, half s % 2; its luminance terms in
 * register 6, dwords 2s and 2s + 1; the rest zero. */
static void constants(void)
{
    V9X_PS11_ENV env;
    v9x_u32 out[V9X_HSW_PS11_CONST_DWORDS];
    v9x_u32 k;

    zero_env(&env);
    for (k = 0ul; k < 8ul; ++k) {
        env.c[k][0] = 0.1f * (float)k;
        env.c[k][3] = -0.2f * (float)k;
    }
    env.c[7][1] = 2.0f;
    env.c[6][2] = -3.0f;
    env.bump[3][1] = 0.5f;
    env.bump[0][3] = -0.25f;
    env.luminance[2][0] = 0.75f;
    env.luminance[2][1] = 0.125f;
    for (k = 0ul; k < V9X_HSW_PS11_CONST_DWORDS; ++k) {
        out[k] = 0xdeadbeeful;
    }
    v9x_intel_hsw_ps11_constants(&env, out);
    CHECK(out[0] == v9x_hsw_sim_bits(0.0f));
    CHECK(out[4] == v9x_hsw_sim_bits(0.1f));
    CHECK(out[3 * 8 + 4 + 0] == v9x_hsw_sim_bits(0.7f));
    CHECK(out[3 * 8 + 4 + 3] == v9x_hsw_sim_bits(-1.0f));    /* -1.4 */
    CHECK(out[3 * 8 + 4 + 1] == v9x_hsw_sim_bits(1.0f));     /* 2.0 */
    CHECK(out[3 * 8 + 0 + 2] == v9x_hsw_sim_bits(-1.0f));    /* -3.0 */
    CHECK(out[(4 + 1) * 8 + 4 + 1] == v9x_hsw_sim_bits(0.5f));
    CHECK(out[4 * 8 + 0 + 3] == v9x_hsw_sim_bits(-0.25f));
    CHECK(out[6 * 8 + 4] == v9x_hsw_sim_bits(0.75f) &&
          out[6 * 8 + 5] == v9x_hsw_sim_bits(0.125f));
    CHECK(out[6 * 8 + 0] == 0ul && out[6 * 8 + 7] == 0ul);
}

unsigned int v9x_run_intel_hsw_ps11_tests(void)
{
    failures = 0u;
    cases();
    refusals();
    gen6_kernel();
    ivb_kernel();
    constants();
    return failures;
}
