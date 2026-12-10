/*
 * The Haswell pixel shader 2.0 kernels (src\chipsets\intel\hsw_ps20.c),
 * step H2 of docs\plans\haswell-ps20-ps30-pixel-shaders.md: each shader
 * parsed by the shared parser, lowered, run in the host EU model
 * (hsw_eu_sim.c) on eight pixels, one a channel, and held to the shared
 * reference interpreter (d3d_shader9_ref.c): oC0 within a float
 * tolerance, and the same pixels killed. The texture is one smooth
 * function of the coordinates, shared by both sides; it ignores the level
 * of detail, which the model does not compute. test_i9xx_ps20.c holds
 * Gen3's lowering to the same shaders.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hsw_eu_sim.h"
#include "velocity9x/intel_hsw_ps20.h"
#include "velocity9x/shader9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* Token builders (um\d3d9types.h): register type in 30:28 and 12:11. */
#define VER20      0xffff0200ul
#define VER14      0xffff0104ul
#define END        0x0000fffful
#define INS(op, n) ((v9x_u32)(op) | ((v9x_u32)(n) << 24))
#define REGT(file) ((((v9x_u32)(file) & 7ul) << 28) | \
                    ((((v9x_u32)(file) >> 3) & 3ul) << 11))
#define DST(file, reg, mask, mod) \
    (0x80000000ul | REGT(file) | ((v9x_u32)(mod) << 20) | \
     ((v9x_u32)(mask) << 16) | (v9x_u32)(reg))
#define SRC(file, reg, swizzle, mod) \
    (0x80000000ul | REGT(file) | ((v9x_u32)(mod) << 24) | \
     ((v9x_u32)(swizzle) << 16) | (v9x_u32)(reg))
#define DCL_T(n)   INS(31, 2), 0x80000000ul, DST(3, (n), 15, 0)
#define DCL_V(n)   INS(31, 2), 0x80000000ul, DST(1, (n), 15, 0)
#define DCL_2D(n)  INS(31, 2), 0x90000000ul, DST(10, (n), 15, 0)
#define DCL_CUBE(n) INS(31, 2), 0x98000000ul, DST(10, (n), 15, 0)
#define DEF(n, a, b, c, d) INS(81, 5), DST(2, (n), 15, 0), (a), (b), (c), (d)

#define R 0u
#define V 1u
#define C 2u
#define T 3u
#define S 10u
#define OC 8u
#define OD 9u
#define XYZW 0xe4u
#define XXXX 0x00u
#define YYYY 0x55u
#define ZZZZ 0xaau
#define WWWW 0xffu
#define YXWZ 0xb1u
#define ZWXY 0x4eu
#define WZYX 0x1bu
#define NEG  1u
#define ABS  11u
#define ABSNEG 12u
#define SAT  1u

/* Some float bits. */
#define F0_25 0x3e800000ul
#define F0_5  0x3f000000ul
#define F1    0x3f800000ul
#define F2    0x40000000ul
#define FM1   0xbf800000ul
#define FM0_5 0xbf000000ul
#define F0    0x00000000ul

#define PROGRAM_DWORDS 4096ul
#define TOLERANCE      2.0e-4f
#define PIXELS         8ul
#define CONST_GRF      4u
#define SETUP_GRF      20u

static V9X_SM_INST parsed[256];
static float app_c[32][4];

/* Fog after the shader (the desc's fog), its colour. */
static int fog_on;
static const float fog_rgb[3] = { 0.2f, 0.5f, 0.9f };

/* Pixel p's value for attribute a (0, 1 colours; 2 + k set k), channel
 * c: lines in p, so the setup's plane (p in the first barycentric, q 0)
 * gives it exactly; colours inside [0, 1], coordinates beside zero on
 * both sides so rsq, log and texkill see signs. */
static float slope(v9x_u32 a)
{
    return a < 2ul ? 0.05f : 0.17f;
}

static float base(v9x_u32 a, v9x_u32 c)
{
    if (a < 2ul) {
        return 0.1f + 0.15f * (float)c + 0.05f * (float)a;
    }
    return -0.6f + 0.23f * (float)c - 0.11f * (float)(a - 2ul);
}

static float attribute(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    return slope(a) * (float)p + base(a, c);
}

/* Sampler s's texel: each sampler its own, so a send to the wrong one
 * shows. */
static void texel(v9x_u32 s, const float coord[4], float rgba[4])
{
    rgba[0] = 0.5f + 0.25f * coord[0] + 0.03f * (float)s;
    rgba[1] = 0.25f + 0.5f * coord[1] - 0.125f * coord[0];
    rgba[2] = 0.75f - 0.25f * coord[0] * coord[1];
    rgba[3] = 0.6f + 0.1f * coord[1];
}

static void interpreter_sample(void *user, const V9X_SM_TEXREQ *req,
                               float rgba[4])
{
    (void)user;
    texel(req->sampler, req->coord, rgba);
}

/* The model's sends: two coordinates, binding table entry 1 + s. */
static int bad_send;

static void model_sample(void *user, v9x_u32 sampler, v9x_u32 bti,
                         v9x_u32 count, const float *coords, float rgba[4])
{
    float c[4];

    (void)user;
    if (bti != sampler + 1u || count != 2u) {
        bad_send = 1;
    }
    c[0] = coords[0];
    c[1] = count > 1u ? coords[1] : 0.0f;
    c[2] = 0.0f;
    c[3] = 0.0f;
    texel(sampler, c, rgba);
}

static float tolerance = TOLERANCE;

static int parse(const char *name, const v9x_u32 *tokens, v9x_u32 count,
                 V9X_SM_PROGRAM *program)
{
    v9x_u32 where = 0ul;

    memset(program, 0, sizeof(*program));
    program->inst = parsed;
    program->room = (v9x_u32)(sizeof(parsed) / sizeof(parsed[0]));
    if (v9x_sm_parse(tokens, count, program, &where) != V9X_SM_OK) {
        printf("FAIL %s: does not parse (token %lu)\n", name,
               (unsigned long)where);
        ++failures;
        return 0;
    }
    return 1;
}

static int near_value(float a, float b)
{
    float d = a - b;
    float size = b < 0.0f ? -b : b;
    float m = size > 1.0f ? size : 1.0f;

    return d < tolerance * m && d > -tolerance * m;
}

static float saturate(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static void describe(struct v9x_hsw_ps20_desc *desc)
{
    v9x_u32 c;

    memset(desc, 0, sizeof(*desc));
    desc->const_grf = CONST_GRF;
    desc->setup_grf = SETUP_GRF;
    desc->fog = fog_on ? 1u : 0u;
    for (c = 0ul; c < 3ul; ++c) {
        desc->fog_rgb[c] = v9x_hsw_sim_bits(fog_rgb[c]);
    }
}

/* Lower, run the eight pixels in the model and the interpreter, compare. */
static void check(const char *name, const v9x_u32 *tokens, v9x_u32 count)
{
    static v9x_u32 words[PROGRAM_DWORDS];
    static v9x_u32 block[V9X_HSW_PS20_CONST_DWORDS];
    static struct v9x_hsw_sim sim;
    struct v9x_hsw_ps20_desc desc;
    struct v9x_hsw_ps20_info info;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 0ul;
    v9x_u32 quad;
    v9x_u32 p;
    v9x_u32 a;
    v9x_u32 c;
    v9x_status status;
    int bad = 0;

    if (!parse(name, tokens, count, &program)) {
        return;
    }
    describe(&desc);
    status = v9x_intel_hsw_ps20_build(words, PROGRAM_DWORDS, &program, &desc,
                                      &used, &info);
    if (status != V9X_STATUS_OK || used == 0ul) {
        printf("FAIL %s: does not lower (status %u)\n", name,
               (unsigned int)status);
        ++failures;
        return;
    }
    v9x_intel_hsw_ps20_constants(&program, (const float (*)[4])app_c, block);

    /* The model: barycentrics (p, 0), the push block, the planes. */
    memset(&sim, 0, sizeof(sim));
    for (p = 0ul; p < PIXELS; ++p) {
        sim.grf[2][p] = v9x_hsw_sim_bits((float)p);
        sim.grf[3][p] = v9x_hsw_sim_bits(0.0f);
    }
    for (a = 0ul; a < V9X_HSW_PS20_CONST_DWORDS; ++a) {
        sim.grf[CONST_GRF + a / 8ul][a % 8ul] = block[a];
    }
    for (a = 0ul; a < V9X_HSW_PS20_ATTRIBUTES; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u32 *plane = sim.grf[SETUP_GRF + 2ul * a + c / 2ul] +
                             4ul * (c % 2ul);

            plane[0] = v9x_hsw_sim_bits(slope(a));
            plane[1] = v9x_hsw_sim_bits(0.0f);
            plane[3] = v9x_hsw_sim_bits(base(a, c));
        }
    }
    sim.sample = model_sample;
    bad_send = 0;
    if (!v9x_hsw_sim_run(&sim, words, used)) {
        printf("FAIL %s: the model stopped (error %d, %lu run)\n", name,
               sim.error, (unsigned long)sim.executed);
        ++failures;
        return;
    }
    if (bad_send) {
        printf("FAIL %s: a send to the wrong binding table entry\n", name);
        ++failures;
        return;
    }

    for (quad = 0ul; quad < PIXELS / V9X_SM_LANES; ++quad) {
        V9X_SM_QUAD in;
        V9X_SM_RESULT out;
        V9X_SM_CONSTANTS constants;
        v9x_u32 lane;

        memset(&in, 0, sizeof(in));
        memset(&out, 0, sizeof(out));
        memset(&constants, 0, sizeof(constants));
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            p = quad * V9X_SM_LANES + lane;
            for (c = 0ul; c < 4ul; ++c) {
                in.v[lane][0][c] = attribute(p, 0ul, c);
                in.v[lane][1][c] = attribute(p, 1ul, c);
                for (a = 0ul; a < 8ul; ++a) {
                    in.t[lane][a][c] = attribute(p, 2ul + a, c);
                }
            }
        }
        constants.c = (const float (*)[4])app_c;
        constants.c_count = 32ul;
        if (v9x_sm_run(&program, &constants, &in, interpreter_sample, 0,
                       &out) != V9X_SM_OK) {
            printf("FAIL %s: the interpreter does not run it\n", name);
            ++failures;
            return;
        }
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            int killed = (out.killed & (1ul << lane)) != 0ul;
            int written;

            p = quad * V9X_SM_LANES + lane;
            written = (sim.rt_mask & (1ul << p)) != 0ul;
            if (written == killed) {
                printf("FAIL %s: pixel %lu written %d, interpreter killed "
                       "%d\n", name, (unsigned long)p, written, killed);
                bad = 1;
                continue;
            }
            if (killed) {
                continue;
            }
            for (c = 0ul; c < 4ul; ++c) {
                float want = out.oc[lane][0][c];
                float got = v9x_hsw_sim_float(sim.message[c][p]);

                if (fog_on) {
                    want = saturate(want);
                    if (c < 3ul) {
                        want = (want - fog_rgb[c]) * attribute(p, 1ul, 3ul) +
                               fog_rgb[c];
                    }
                }
                if (!near_value(got, want)) {
                    printf("FAIL %s: pixel %lu channel %lu %g, "
                           "interpreter %g\n", name, (unsigned long)p,
                           (unsigned long)c, (double)got, (double)want);
                    bad = 1;
                }
            }
        }
    }
    if (bad) {
        ++failures;
    }
}

static void refused(const char *name, const v9x_u32 *tokens, v9x_u32 count)
{
    static v9x_u32 words[PROGRAM_DWORDS];
    struct v9x_hsw_ps20_desc desc;
    struct v9x_hsw_ps20_info info;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 1ul;

    if (!parse(name, tokens, count, &program)) {
        return;
    }
    describe(&desc);
    if (v9x_intel_hsw_ps20_build(words, PROGRAM_DWORDS, &program, &desc,
                                 &used, &info) != V9X_STATUS_UNSUPPORTED ||
        used != 0ul) {
        printf("FAIL %s: not refused\n", name);
        ++failures;
    }
}

#define CHECK_PS(name, t) check((name), (t), \
    (v9x_u32)(sizeof(t) / sizeof((t)[0])))
#define REFUSED(name, t) refused((name), (t), \
    (v9x_u32)(sizeof(t) / sizeof((t)[0])))

/* ---- The shaders: test_i9xx_ps20.c's straight-line set ------------- */

/* mov add sub mul mad: swizzles, negates, masks, _sat, a def beside an
 * application constant, and a mad reading three constants. */
static const v9x_u32 ps_arith[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_V(0),
    DEF(0, F0_5, F2, FM1, F0_25),
    INS(1, 2), DST(R, 0, 15, 0), SRC(T, 0, YXWZ, 0),
    INS(2, 3), DST(R, 1, 15, 0), SRC(R, 0, XYZW, 0), SRC(C, 0, XYZW, 0),
    INS(3, 3), DST(R, 1, 3, 0), SRC(R, 1, XYZW, 0), SRC(T, 1, ZWXY, NEG),
    INS(5, 3), DST(R, 2, 15, SAT), SRC(R, 1, XYZW, 0), SRC(V, 0, XYZW, 0),
    INS(4, 4), DST(R, 3, 15, 0), SRC(C, 0, XYZW, 0), SRC(C, 1, YYYY, 0),
        SRC(C, 2, XYZW, NEG),
    INS(4, 4), DST(R, 4, 15, 0), SRC(R, 3, XYZW, 0), SRC(R, 2, XYZW, 0),
        SRC(R, 1, WWWW, NEG),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 4, XYZW, 0),
    END
};

/* The scalar and comparing ones: rcp, rsq and log of a negative (both
 * take |x|), exp, frc, dp3, dp4, dp2add, min, max, slt, sge, cmp, abs. */
static const v9x_u32 ps_scalar[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_T(2),
    DEF(5, F1, F0_5, FM0_5, F2),
    INS(6, 2), DST(R, 0, 1, 0), SRC(T, 0, ZZZZ, 0),
    INS(7, 2), DST(R, 0, 2, 0), SRC(T, 0, XXXX, 0),
    INS(15, 2), DST(R, 0, 4, 0), SRC(T, 1, XXXX, NEG),
    INS(14, 2), DST(R, 0, 8, 0), SRC(T, 1, YYYY, 0),
    INS(19, 2), DST(R, 1, 15, 0), SRC(T, 2, XYZW, 0),
    INS(8, 3), DST(R, 2, 1, 0), SRC(T, 0, XYZW, 0), SRC(T, 1, XYZW, 0),
    INS(9, 3), DST(R, 2, 2, 0), SRC(T, 0, XYZW, 0), SRC(C, 5, XYZW, 0),
    INS(90, 4), DST(R, 2, 4, 0), SRC(T, 1, XYZW, 0), SRC(T, 2, XYZW, 0),
        SRC(C, 5, WWWW, 0),
    INS(10, 3), DST(R, 2, 8, 0), SRC(T, 0, XXXX, 0), SRC(T, 2, YYYY, 0),
    INS(11, 3), DST(R, 3, 15, 0), SRC(T, 0, XYZW, 0), SRC(T, 1, XYZW, 0),
    INS(12, 3), DST(R, 4, 15, 0), SRC(T, 0, XYZW, 0), SRC(T, 1, XYZW, 0),
    INS(13, 3), DST(R, 5, 15, 0), SRC(T, 0, XYZW, 0), SRC(T, 2, XYZW, 0),
    INS(88, 4), DST(R, 6, 15, 0), SRC(T, 1, XYZW, 0), SRC(R, 3, XYZW, 0),
        SRC(R, 4, XYZW, 0),
    INS(35, 2), DST(R, 7, 15, 0), SRC(T, 2, XYZW, 0),
    INS(2, 3), DST(R, 8, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(4, 4), DST(R, 8, 15, 0), SRC(R, 2, XYZW, 0), SRC(C, 5, YYYY, 0),
        SRC(R, 8, XYZW, 0),
    INS(4, 4), DST(R, 8, 15, 0), SRC(R, 5, XYZW, 0), SRC(R, 6, XYZW, 0),
        SRC(R, 8, XYZW, 0),
    INS(4, 4), DST(R, 8, 15, 0), SRC(R, 7, XYZW, 0), SRC(C, 5, ZZZZ, 0),
        SRC(R, 8, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 8, XYZW, 0),
    END
};

/* The abs source modifiers, and log of 0 (-FLT_MAX, not minus infinity)
 * kept out of the colour by a cmp on its sign. */
static const v9x_u32 ps_modifiers[] = {
    VER20,
    DCL_T(0), DCL_T(1),
    DEF(3, F0, F0_5, FM1, F0_25),
    INS(1, 2), DST(R, 0, 15, 0), SRC(T, 0, WZYX, ABS),
    INS(2, 3), DST(R, 1, 15, 0), SRC(T, 1, XYZW, ABSNEG), SRC(R, 0, XYZW, 0),
    INS(15, 2), DST(R, 2, 1, 0), SRC(C, 3, XXXX, 0),
    INS(88, 4), DST(R, 2, 1, 0), SRC(R, 2, XXXX, 0), SRC(C, 3, YYYY, 0),
        SRC(C, 3, WWWW, 0),
    INS(4, 4), DST(OC, 0, 15, 0), SRC(R, 1, XYZW, 0), SRC(R, 2, XXXX, 0),
        SRC(R, 0, XYZW, 0),
    END
};

/* Lookups: texld from t0, a dependent texld from r0, one through a
 * swizzled address, a masked and saturated result, texldp. */
static const v9x_u32 ps_texture[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_2D(0), DCL_2D(3),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 0, XYZW, 0),
    INS(66, 3), DST(R, 1, 15, 0), SRC(R, 0, XYZW, 0), SRC(S, 3, XYZW, 0),
    INS(66, 3), DST(R, 2, 3, SAT), SRC(T, 1, YXWZ, 0), SRC(S, 0, XYZW, 0),
    INS(66 | 0x10000ul, 3), DST(R, 3, 15, 0), SRC(T, 1, XYZW, 0),
        SRC(S, 3, XYZW, 0),
    INS(2, 3), DST(R, 5, 15, 0), SRC(R, 1, XYZW, 0), SRC(R, 2, XYZW, 0),
    INS(4, 4), DST(R, 5, 15, 0), SRC(R, 3, XYZW, 0), SRC(R, 0, XYZW, 0),
        SRC(R, 5, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 5, XYZW, 0),
    END
};

/* texkill on t0 (x, y or z negative on some pixels), and on r0, t0 with
 * w -1: w is not tested, so only the pixels t0 kills go. */
static const v9x_u32 ps_texkill[] = {
    VER20,
    DCL_T(0), DCL_V(0),
    DEF(1, F1, F1, F1, FM1),
    INS(65, 1), DST(T, 0, 15, 0),
    INS(1, 2), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0),
    INS(1, 2), DST(R, 0, 8, 0), SRC(C, 1, WWWW, 0),
    INS(65, 1), DST(R, 0, 15, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* texkill on a register whose x, y and z are never negative and whose w
 * always is: nothing is killed. */
static const v9x_u32 ps_texkill_w[] = {
    VER20,
    DCL_V(0),
    DEF(1, F1, F0_5, F0_25, FM1),
    INS(1, 2), DST(R, 0, 15, 0), SRC(C, 1, XYZW, 0),
    INS(65, 1), DST(R, 0, 15, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* A register written in part first, then read whole: its other channels
 * read zero; and oC0 written in part. */
static const v9x_u32 ps_partial[] = {
    VER20,
    DCL_V(1),
    INS(1, 2), DST(R, 9, 5, 0), SRC(V, 1, XYZW, 0),
    INS(1, 2), DST(OC, 0, 11, 0), SRC(R, 9, XYZW, 0),
    END
};

/* Samplers s3, s9 and s15: each to its own sampler state and binding
 * table entry. */
static const v9x_u32 ps_samplers[] = {
    VER20,
    DCL_T(0), DCL_2D(3), DCL_2D(9), DCL_2D(15),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 15, XYZW, 0),
    INS(66, 3), DST(R, 1, 15, 0), SRC(T, 0, YXWZ, 0), SRC(S, 3, XYZW, 0),
    INS(66, 3), DST(R, 2, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 9, XYZW, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(4, 4), DST(R, 0, 15, 0), SRC(R, 2, XYZW, 0), SRC(C, 1, XYZW, 0),
        SRC(R, 0, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* Every input: v0, v1 and t0-t7, summed (all ten attributes planed). */
static const v9x_u32 ps_inputs[] = {
    VER20,
    DCL_V(0), DCL_V(1), DCL_T(0), DCL_T(1), DCL_T(2), DCL_T(3), DCL_T(4),
    DCL_T(5), DCL_T(6), DCL_T(7),
    INS(2, 3), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0), SRC(V, 1, WZYX, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 0, XYZW, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 1, YXWZ, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 2, XYZW, NEG),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 3, ZWXY, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 4, XYZW, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 5, WWWW, 0),
    INS(2, 3), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 6, XYZW, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(T, 7, XXXX, 0),
    END
};

/* What H2 refuses. texldb (H3). */
static const v9x_u32 ps_texldb[] = {
    VER20,
    DCL_T(0), DCL_2D(0),
    INS(66 | 0x20000ul, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0),
        SRC(S, 0, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* A cube sampler (H3). */
static const v9x_u32 ps_cube[] = {
    VER20,
    DCL_T(0), DCL_CUBE(0),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 0, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* An expansion, lrp (H3). */
static const v9x_u32 ps_lrp[] = {
    VER20,
    DCL_T(0), DCL_V(0), DCL_V(1),
    INS(18, 4), DST(R, 0, 15, 0), SRC(T, 0, XXXX, 0), SRC(V, 0, XYZW, 0),
        SRC(V, 1, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* oDepth (H3). */
static const v9x_u32 ps_depth[] = {
    VER20,
    DCL_T(0), DCL_V(0),
    INS(2, 3), DST(OD, 0, 15, SAT), SRC(T, 0, ZZZZ, 0), SRC(V, 0, YYYY, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* A second render target (not in this plan's H2). */
static const v9x_u32 ps_oc1[] = {
    VER20,
    DCL_V(0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    INS(1, 2), DST(OC, 1, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* ps_1_4 (H3: 1.x on the 2.0 path). */
static const v9x_u32 ps14_mov[] = {
    VER14,
    1ul, DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

unsigned int v9x_run_intel_hsw_ps20_tests(void)
{
    v9x_u32 k;
    v9x_u32 c;

    failures = 0u;
    for (k = 0ul; k < 32ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            app_c[k][c] = 0.1f * (float)k - 0.7f + 0.3f * (float)c;
        }
    }

    CHECK_PS("hsw ps_2_0 arithmetic", ps_arith);
    CHECK_PS("hsw ps_2_0 scalar and comparing", ps_scalar);
    CHECK_PS("hsw ps_2_0 abs modifiers, log of 0", ps_modifiers);
    CHECK_PS("hsw ps_2_0 texld, dependent, masked, texldp", ps_texture);
    CHECK_PS("hsw ps_2_0 texkill", ps_texkill);
    CHECK_PS("hsw ps_2_0 texkill does not test w", ps_texkill_w);
    CHECK_PS("hsw ps_2_0 a partial first write", ps_partial);
    CHECK_PS("hsw ps_2_0 s3, s9, s15", ps_samplers);
    CHECK_PS("hsw ps_2_0 every input", ps_inputs);
    fog_on = 1;
    CHECK_PS("hsw ps_2_0 fog after the shader", ps_texture);
    CHECK_PS("hsw ps_2_0 fog after a texkill", ps_texkill);
    fog_on = 0;

    REFUSED("hsw ps_2_0 texldb", ps_texldb);
    REFUSED("hsw ps_2_0 cube sampler", ps_cube);
    REFUSED("hsw ps_2_0 lrp", ps_lrp);
    REFUSED("hsw ps_2_0 oDepth", ps_depth);
    REFUSED("hsw ps_2_0 oC1", ps_oc1);
    REFUSED("hsw ps_1_4", ps14_mov);

    if (failures == 0u) {
        puts("PASS: Haswell pixel shader 2.0 kernels");
    }
    return failures;
}
