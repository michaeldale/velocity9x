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
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps20.h"
#include "velocity9x/ps11.h"
#include "velocity9x/shader9.h"

/* V9XD9's SM3 shaders as fxc compiled them, as test_vi_ps20.c takes them. */
#define DWORD v9x_u32
#include "../../tools/diag/d3d9_probe_sm3.h"
#include "../../tools/diag/d3d9_probe_sm3_asm.h"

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
#define DCL_VOL(n) INS(31, 2), 0xa0000000ul, DST(10, (n), 15, 0)
/* ps_3_0 (H5a): v n declared with a D3DDECLUSAGE and its index
 * (test_vi_ps20.c's DCL_IN). */
#define VER30      0xffff0300ul
#define DCL_IN(usage, index, n) \
    INS(31, 2), (0x80000000ul | (usage) | ((v9x_u32)(index) << 16)), \
    DST(1, (n), 15, 0)
#define U_TEXCOORD 5u
#define U_COLOR    10u
#define U_NORMAL   3u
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
#define XXYY_SWZ 0x50u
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

/* The HAL's kernel area: sixteen 4 KB slots less 128 bytes (d3d_hsw.c's
 * V9X_D3D_HSW_PS20_MAX_DWORDS), for 3.0's 512-slot programs (H5e2). */
#define PROGRAM_DWORDS 16352ul
#define TOLERANCE      2.0e-4f
#define PIXELS         8ul
#define CONST_GRF      4u
#define SETUP_GRF      20u

static V9X_SM_INST parsed[800];     /* d3d_ps9.h's PROGRAM_MAX (H5e2) */
/* The application's constants: 224, ps_3_0's (H5e). */
static float app_c[224][4];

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

/* dcl's sampler types (shader9.h); which samplers the shader under test
 * declares cube (bit s) and volume. */
#define TYPE_2D     2ul
#define TYPE_CUBE   3ul
#define TYPE_VOLUME 4ul
static v9x_u32 cube_samplers;
static v9x_u32 volume_samplers;
static v9x_u32 unbound_samplers;
static int lookup_by_count;

/* The texture stages a 1.x program reads (H3b): cube and projected
 * stages, bump matrices and luminance; and PixelShader1xMaxValue. */
static V9X_SM_STAGES stages;

/* ps_3_0's application i# and b# (H5b): the kernel is built for them. */
static v9x_s32 app_i[16][4];
static v9x_u32 app_b[16];
/* The pixels' places and the primitive's face (H5c): quad q's upper-left
 * pixel, which the payload carries as subspan q's X and Y (g1.4-g1.7),
 * and back_face, g0.0 bit 15 (one primitive per thread). */
static const v9x_u32 quad_x[2] = { 10ul, 37ul };
static const v9x_u32 quad_y[2] = { 20ul, 3ul };
static int back_face;
#define MAX1X 8.0f

/*
 * Sampler s's texel: each sampler its own, so a send to the wrong one
 * shows. A cube's direction is taken over its largest magnitude, so the
 * kernel's own division and the interpreter's raw direction meet; a
 * volume's and a cube's r counts; texldb's bias moves alpha, so a bias in
 * the wrong place shows. texldl's level and texldd's gradients (H5d) move
 * it by their kind too (bias 1, level 2, gradients 3: `bias` is the value
 * times the kind), so one sent as another shows. Implicit level of detail
 * is ignored.
 */
#define LOD_KIND_LEVEL 2.0f
#define LOD_KIND_GRADIENTS 3.0f

/* texldd's gradients made one number, each term its own weight
 * (test_vi_ps20.c's). */
static float gradient_term(float ddx_s, float ddx_t, float ddy_s,
                           float ddy_t)
{
    return 0.3f * ddx_s + 0.5f * ddx_t + 0.7f * ddy_s + 1.1f * ddy_t;
}

static void texel(v9x_u32 s, v9x_u32 type, const float coord[4], float bias,
                  float rgba[4])
{
    float c[3];
    float m = 0.0f;
    v9x_u32 k;

    for (k = 0ul; k < 3ul; ++k) {
        c[k] = coord[k];
    }
    if (type == TYPE_CUBE) {
        for (k = 0ul; k < 3ul; ++k) {
            float a = c[k] < 0.0f ? -c[k] : c[k];

            m = a > m ? a : m;
        }
        for (k = 0ul; k < 3ul; ++k) {
            c[k] = c[k] / m;
        }
    }
    rgba[0] = 0.5f + 0.25f * c[0] + 0.03f * (float)s;
    rgba[1] = 0.25f + 0.5f * c[1] - 0.125f * c[0];
    rgba[2] = 0.75f - 0.25f * c[0] * c[1];
    rgba[3] = 0.6f + 0.1f * c[1] + 0.01f * bias;
    if (type != TYPE_2D) {
        rgba[2] += 0.2f * c[2];
    }
}

static void interpreter_sample(void *user, const V9X_SM_TEXREQ *req,
                               float rgba[4])
{
    float bias = 0.0f;

    (void)user;
    /* No texture: (0, 0, 0, 1), and the kernel sends nothing. */
    if ((unbound_samplers & (1ul << req->sampler)) != 0ul) {
        rgba[0] = 0.0f;
        rgba[1] = 0.0f;
        rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    if (req->lod == V9X_SM_LOD_BIASED) {
        bias = req->value;
    } else if (req->lod == V9X_SM_LOD_EXPLICIT) {
        bias = LOD_KIND_LEVEL * req->value;
    } else if (req->lod == V9X_SM_LOD_GRADIENTS) {
        bias = LOD_KIND_GRADIENTS *
               gradient_term(req->ddx[0], req->ddx[1], req->ddy[0],
                             req->ddy[1]);
    }
    texel(req->sampler, req->type, req->coord, bias, rgba);
}

/* The model's sends: binding table entry 1 + s; u v for 2D, u v r for a
 * cube or a volume; sample_b's bias first. */
static int bad_send;

/* The pulled constants' block the draw binds at the pull entry (H5e2):
 * c_k at texel k, as v9x_intel_hsw_ps20_pulled makes it. */
static v9x_u32 pull_block[V9X_HSW_PS20_PULL_DWORDS];

static void model_sample(void *user, v9x_u32 sampler, v9x_u32 bti,
                         v9x_u32 count, const float *coords, float rgba[4])
{
    const struct v9x_hsw_sim *sim = (const struct v9x_hsw_sim *)user;
    v9x_u32 type = (cube_samplers & (1ul << sampler)) != 0ul ? TYPE_CUBE :
                   (volume_samplers & (1ul << sampler)) != 0ul ? TYPE_VOLUME
                                                               : TYPE_2D;
    /* sample_b and sample_l lead with their value; sample_d (H5d, 2D)
     * interleaves u dudx dudy v dvdx dvdy. */
    v9x_u32 biased = sim->sample_type == V9X_HSW_SAMPLE_B ||
                     sim->sample_type == V9X_HSW_SAMPLE_L ? 1u : 0u;
    v9x_u32 want;
    float c[4];
    v9x_u32 k;

    /* ld from the pull entry (H5e2): u the constant, lod and v 0, all
     * integers; the texel is the pulled block's. */
    if (sim->sample_type == V9X_HSW_SAMPLE_LD) {
        v9x_u32 u = v9x_hsw_sim_bits(coords[0]);

        if (bti != V9X_HSW_PS20_PULL_ENTRY || count != 3u ||
            u >= V9X_HSW_PS20_PULL_DWORDS / 4u ||
            v9x_hsw_sim_bits(coords[1]) != 0u ||
            v9x_hsw_sim_bits(coords[2]) != 0u) {
            bad_send = 1;
            rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
            return;
        }
        for (k = 0ul; k < 4ul; ++k) {
            rgba[k] = v9x_hsw_sim_float(pull_block[4ul * u + k]);
        }
        return;
    }
    if (sim->sample_type == V9X_HSW_SAMPLE_D) {
        if (bti != sampler + 1u || count != 6u || type != TYPE_2D) {
            bad_send = 1;
            rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
            return;
        }
        c[0] = coords[0];
        c[1] = coords[3];
        c[2] = 0.0f;
        c[3] = 0.0f;
        texel(sampler, type, c,
              LOD_KIND_GRADIENTS *
                  gradient_term(coords[1], coords[4], coords[2], coords[5]),
              rgba);
        return;
    }

    /* 1.x: a stage that is not a cube is 2D for two coordinates and a
     * volume for three (texm3x3tex and the reflections), as the
     * interpreter's lookup types them. */
    if (lookup_by_count && type == TYPE_2D && count == 3u + biased) {
        type = TYPE_VOLUME;
    }
    want = (type == TYPE_2D ? 2u : 3u) + biased;

    if (bti != sampler + 1u || count != want ||
        sim->sample_type > V9X_HSW_SAMPLE_L) {
        bad_send = 1;
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
        return;
    }
    for (k = 0ul; k < 4ul; ++k) {
        c[k] = k + biased < count ? coords[k + biased] : 0.0f;
    }
    /* A cube's direction arrives over its largest magnitude, as
     * hsw_ps11.c's cubes were sampled on the 4570: one of u v r is +-1,
     * none larger. */
    if (type == TYPE_CUBE) {
        float m = 0.0f;

        for (k = 0ul; k < 3ul; ++k) {
            float a = c[k] < 0.0f ? -c[k] : c[k];

            m = a > m ? a : m;
        }
        if (m < 0.99999f || m > 1.00001f) {
            bad_send = 1;
        }
    }
    texel(sampler, type, c,
          !biased ? 0.0f
          : sim->sample_type == V9X_HSW_SAMPLE_L ? LOD_KIND_LEVEL * coords[0]
                                                 : coords[0],
          rgba);
}

static float tolerance = TOLERANCE;

/* The largest kernel built, in dwords, against H4's 4 KB slots. */
static v9x_u32 largest;
static const char *largest_name = "";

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
    desc->unbound = unbound_samplers;
    desc->cube = stages.cube;
    desc->projected = stages.projected;
    desc->max1x = MAX1X;
    memcpy(desc->ints, app_i, sizeof(desc->ints));
    for (c = 0ul; c < 16ul; ++c) {
        if (app_b[c] != 0ul) {
            desc->bools |= 1ul << c;
        }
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
    /* What the draw computes before the build (H4) is what the build
     * sends to. */
    if (v9x_intel_hsw_ps20_samplers(&program) != info.samplers) {
        printf("FAIL %s: samplers %08lx before the build, %08lx sent\n",
               name, (unsigned long)v9x_intel_hsw_ps20_samplers(&program),
               (unsigned long)info.samplers);
        ++failures;
    }
    if (used > largest) {
        largest = used;
        largest_name = name;
    }
    v9x_intel_hsw_ps20_constants(&program, (const float (*)[4])app_c, &stages,
                                 block);
    v9x_intel_hsw_ps20_pulled(&program, (const float (*)[4])app_c, pull_block);

    /* The model: barycentrics (p, 0), the push block, the planes. */
    memset(&sim, 0, sizeof(sim));
    /* The card's registers hold whatever the last thread left (H5e): every
     * GRF starts as a pattern, not 0, so a register read before the
     * kernel writes it shows. The payload and the push block are set
     * below. */
    for (a = 0ul; a < V9X_HSW_SIM_GRFS; ++a) {
        for (c = 0ul; c < 8ul; ++c) {
            sim.grf[a][c] = v9x_hsw_sim_bits(37.0f + (float)(a * 8ul + c));
        }
    }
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
    sim.grf[1][2] = quad_x[0] | (quad_y[0] << 16);
    sim.grf[1][3] = quad_x[1] | (quad_y[1] << 16);
    sim.grf[0][0] = back_face ? 0x00008000ul : 0ul;
    sim.grf[1][7] = 0x000000fful;   /* the dispatch's pixel mask, all eight */
    sim.sample = model_sample;
    sim.sample_user = &sim;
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
            in.pos[lane][0] = (float)(quad_x[quad] + (lane & 1ul));
            in.pos[lane][1] = (float)(quad_y[quad] + (lane >> 1));
            /* 3.0 reads its inputs by register, each the attribute its
             * dcl's semantic names: COLORk attribute k, TEXCOORDk 2 + k
             * (test_vi_ps20.c's harness; the lowering must find it). */
            if (program.major == 3ul) {
                v9x_u32 i;

                for (i = 0ul; i < program.count; ++i) {
                    const V9X_SM_INST *d = &program.inst[i];
                    v9x_u32 at;

                    if (d->op != 31u || d->dst.file != V ||
                        d->dst.index >= 10u) {
                        continue;
                    }
                    at = d->imm[0] == U_COLOR ? d->imm[1] : 2ul + d->imm[1];
                    for (c = 0ul; c < 4ul; ++c) {
                        in.v[lane][d->dst.index][c] = attribute(p, at, c);
                    }
                }
            }
        }
        in.face = back_face ? -1.0f : 1.0f;
        constants.c = (const float (*)[4])app_c;
        constants.c_count = 224ul;
        constants.stages = &stages;
        constants.ps1x_max = MAX1X;
        memcpy(constants.i, app_i, sizeof(constants.i));
        memcpy(constants.b, app_b, sizeof(constants.b));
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
            /* oDepth: the register after the colour, written when the
             * interpreter wrote it, and the kernel says so. */
            if (((out.depth_written >> lane) & 1ul) != info.depth ||
                (info.depth != 0ul && sim.message_length != 5u)) {
                printf("FAIL %s: pixel %lu depth written %lu, kernel %lu "
                       "(%lu registers)\n", name, (unsigned long)p,
                       (unsigned long)((out.depth_written >> lane) & 1ul),
                       (unsigned long)info.depth,
                       (unsigned long)sim.message_length);
                bad = 1;
            } else if (info.depth != 0ul &&
                       !near_value(v9x_hsw_sim_float(sim.message[4][p]),
                                   out.depth[lane])) {
                printf("FAIL %s: pixel %lu depth %g, interpreter %g\n", name,
                       (unsigned long)p,
                       (double)v9x_hsw_sim_float(sim.message[4][p]),
                       (double)out.depth[lane]);
                bad = 1;
            }
            for (c = 0ul; c < 4ul; ++c) {
                float want = out.oc[lane][0][c];
                float got = v9x_hsw_sim_float(sim.message[c][p]);

                if (fog_on) {
                    want = saturate(want);
                    if (c < 3ul) {
                        want = (want - fog_rgb[c]) * attribute(p, 10ul, 0ul) +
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

/* tokens as a ps_1_1, for the shaders written as 1.2 that use nothing 1.1
 * lacks: a DirectX 9 context's ps_1_1 is built here too, its vertices then
 * read in place (docs\plans\haswell-dx9-vertices-in-place.md, step 4). */
static const v9x_u32 *as_ps11(const v9x_u32 *tokens, v9x_u32 count)
{
    static v9x_u32 copy[128];

    CHECK(count <= 128ul);
    if (count > 128ul) {
        return tokens;
    }
    memcpy(copy, tokens, count * sizeof(copy[0]));
    copy[0] = 0xffff0101ul;
    return copy;
}
#define COUNT_OF(t) ((v9x_u32)(sizeof(t) / sizeof((t)[0])))
#define CHECK_PS11(name, t) \
    check((name), as_ps11((t), COUNT_OF(t)), COUNT_OF(t))

/*
 * One of test_intel_hsw_ps11.c's shaders, the 1.1 translator's own corpus,
 * through this one and held to the interpreter under the same constants,
 * stages and fog; a 1.0 as 1.1, which has all its instructions. The number
 * of failures.
 */
unsigned int v9x_check_hsw_ps20_ps11(const char *name, const v9x_u32 *tokens,
                                     v9x_u32 count, const V9X_PS11_ENV *env,
                                     int fogged)
{
    unsigned int before = failures;
    v9x_u32 k;
    v9x_u32 c;

    memset(app_c, 0, sizeof(app_c));
    memset(&stages, 0, sizeof(stages));
    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            app_c[k][c] = env->c[k][c];
        }
    }
    for (k = 0ul; k < 4ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            stages.bump[k][c] = env->bump[k][c];
        }
        stages.luminance[k][0] = env->luminance[k][0];
        stages.luminance[k][1] = env->luminance[k][1];
    }
    stages.projected = env->projected;
    stages.cube = env->cube;
    cube_samplers = env->cube;
    volume_samplers = 0ul;
    unbound_samplers = env->unbound;
    lookup_by_count = 1;
    fog_on = fogged;
    check(name, as_ps11(tokens, count), count);
    fog_on = 0;
    lookup_by_count = 0;
    unbound_samplers = 0ul;
    cube_samplers = 0ul;
    memset(&stages, 0, sizeof(stages));
    return failures - before;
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

/* ---- H3a: the rest of ps_2_0 --------------------------------------- */

/* texldb on a 2D sampler (bias from w, first in sample_b's payload), and
 * a plain texld after it on the same sampler. */
static const v9x_u32 ps_texldb[] = {
    VER20,
    DCL_T(0), DCL_T(3), DCL_2D(2),
    INS(66 | 0x20000ul, 3), DST(R, 0, 15, 0), SRC(T, 3, XYZW, 0),
        SRC(S, 2, XYZW, 0),
    INS(66, 3), DST(R, 1, 15, 0), SRC(T, 0, YXWZ, 0), SRC(S, 2, XYZW, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, NEG),
    END
};

/* A cube (s1) by texld, texldp and texldb from coordinates of both signs,
 * and a volume (s4) by texld; each with its own r. */
static const v9x_u32 ps_cube_volume[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_T(4), DCL_CUBE(1), DCL_VOL(4),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 1, XYZW, 0),
    INS(66 | 0x10000ul, 3), DST(R, 1, 15, 0), SRC(T, 4, ZWXY, 0),
        SRC(S, 1, XYZW, 0),
    INS(66 | 0x20000ul, 3), DST(R, 2, 15, 0), SRC(T, 1, YXWZ, NEG),
        SRC(S, 1, XYZW, 0),
    INS(66, 3), DST(R, 3, 15, 0), SRC(T, 1, XYZW, 0), SRC(S, 4, XYZW, 0),
    INS(2, 3), DST(R, 4, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(4, 4), DST(R, 4, 15, 0), SRC(R, 2, XYZW, 0), SRC(C, 3, XYZW, 0),
        SRC(R, 4, XYZW, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(R, 4, XYZW, 0), SRC(R, 3, XYZW, 0),
    END
};

/* lrp, pow (|x|^y, y negative too), nrm, crs (into .xyz), from
 * test_i9xx_ps20.c. */
static const v9x_u32 ps_lrp[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_V(0), DCL_V(1),
    INS(18, 4), DST(R, 0, 15, 0), SRC(T, 0, XXXX, 0), SRC(V, 0, XYZW, 0),
        SRC(V, 1, XYZW, 0),
    INS(32, 3), DST(R, 1, 1, 0), SRC(T, 1, YYYY, 0), SRC(T, 0, ZZZZ, 0),
    INS(32, 3), DST(R, 1, 2, 0), SRC(V, 0, XXXX, 0), SRC(T, 1, WWWW, NEG),
    INS(36, 2), DST(R, 2, 15, 0), SRC(T, 1, XYZW, 0),
    INS(33, 3), DST(R, 3, 7, 0), SRC(T, 0, XYZW, 0), SRC(T, 1, YXWZ, 0),
    INS(1, 2), DST(R, 3, 8, 0), SRC(V, 1, WWWW, 0),
    INS(4, 4), DST(R, 4, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XXXX, 0),
        SRC(R, 2, XYZW, 0),
    INS(4, 4), DST(R, 4, 15, 0), SRC(R, 3, XYZW, 0), SRC(R, 1, YYYY, 0),
        SRC(R, 4, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 4, XYZW, 0),
    END
};

/* The edges: pow(0, 0) = 1, pow(0, 2) = 0, nrm of a zero vector (0, by
 * FLT_MAX), crs into w (0). */
static const v9x_u32 ps_edges[] = {
    VER20,
    DCL_V(0),
    DEF(2, F0, F0, F2, F0_5),
    INS(32, 3), DST(R, 0, 1, 0), SRC(C, 2, XXXX, 0), SRC(C, 2, YYYY, 0),
    INS(32, 3), DST(R, 0, 2, 0), SRC(C, 2, XXXX, 0), SRC(C, 2, ZZZZ, 0),
    INS(36, 2), DST(R, 1, 15, 0), SRC(C, 2, XXYY_SWZ, 0),
    INS(33, 3), DST(R, 2, 15, 0), SRC(V, 0, XYZW, 0), SRC(C, 2, WZYX, 0),
    INS(2, 3), DST(R, 0, 12, 0), SRC(R, 1, XYZW, 0), SRC(R, 2, XYZW, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 2, WWWW, 0),
    END
};

/* sincos with Direct3D's D3DSINCOSCONST1 and 2 in c10 and c11 (read by
 * the interpreter's exact rule, not by the kernel), on x and y apart and
 * together. */
static const v9x_u32 ps_sincos[] = {
    VER20,
    DCL_T(0), DCL_T(1),
    DEF(10, 0xb5d00d01ul, 0xb7b60b61ul, 0x3b2aaaabul, 0x39888889ul),
    DEF(11, 0xbcaaaaabul, 0xbe000000ul, 0x3f800000ul, 0x3f000000ul),
    DEF(12, 0x40400000ul, 0x3f400000ul, 0xbe800000ul, 0x3fc00000ul),
    INS(5, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(C, 12, XXXX, 0),
    INS(37, 4), DST(R, 1, 3, 0), SRC(R, 0, XXXX, 0), SRC(C, 10, XYZW, 0),
        SRC(C, 11, XYZW, 0),
    INS(37, 4), DST(R, 2, 1, 0), SRC(R, 0, YYYY, 0), SRC(C, 10, XYZW, 0),
        SRC(C, 11, XYZW, 0),
    INS(37, 4), DST(R, 2, 2, 0), SRC(T, 1, ZZZZ, NEG), SRC(C, 10, XYZW, 0),
        SRC(C, 11, XYZW, 0),
    INS(1, 2), DST(R, 1, 12, 0), SRC(R, 2, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 1, XYZW, 0),
    END
};

/* The matrix macros, rows from c20 on (the application's) and from
 * temporaries. */
static const v9x_u32 ps_matrix[] = {
    VER20,
    DCL_T(0), DCL_T(1),
    INS(20, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(C, 20, XYZW, 0),
    INS(21, 3), DST(R, 1, 7, 0), SRC(T, 1, XYZW, 0), SRC(C, 21, XYZW, 0),
    INS(22, 3), DST(R, 2, 15, 0), SRC(T, 1, YXWZ, 0), SRC(C, 22, XYZW, 0),
    INS(23, 3), DST(R, 3, 7, 0), SRC(R, 0, XYZW, 0), SRC(C, 24, XYZW, 0),
    INS(24, 3), DST(R, 4, 3, 0), SRC(R, 2, XYZW, 0), SRC(C, 26, XYZW, 0),
    INS(23, 3), DST(R, 5, 7, 0), SRC(T, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(1, 2), DST(R, 1, 8, 0), SRC(R, 4, XXXX, 0),
    INS(1, 2), DST(R, 3, 8, 0), SRC(R, 4, YYYY, 0),
    INS(2, 3), DST(R, 6, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(4, 4), DST(R, 6, 15, 0), SRC(R, 2, XYZW, 0), SRC(R, 3, XYZW, 0),
        SRC(R, 6, XYZW, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(R, 6, XYZW, 0), SRC(R, 5, XYZW, 0),
    END
};

/* oDepth from a computed value, saturated, after a texkill (the write
 * both predicated and five registers long). */
static const v9x_u32 ps_depth[] = {
    VER20,
    DCL_T(0), DCL_V(0),
    INS(65, 1), DST(T, 0, 15, 0),
    INS(2, 3), DST(OD, 0, 15, SAT), SRC(T, 0, ZZZZ, 0), SRC(V, 0, YYYY, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* ---- Pixel shaders 1.2-1.4 (H3b): test_i9xx_ps20.c's 1.x set ----- */

/* 1.x tokens carry no length; a destination shift is bits 27:24. */
#define VER12      0xffff0102ul
#define VER13      0xffff0103ul
#define OP1(op)    ((v9x_u32)(op))
#define COISSUE    0x40000000ul
#define PHASE      0x0000fffdul
#define DSHIFT(s)  ((v9x_u32)(s) << 24)
#define FX0        0x00000000ul
#define FX2        0x40000000ul
#define FXM3       0xc0400000ul
#define FXHALF     0x3f000000ul
#define FXQ        0x3e800000ul
#define FX3Q       0x3f400000ul
#define FXMH       0xbf000000ul
#define FX1        0x3f800000ul
#define FXM1       0xbf800000ul
#define XYWW       0xf4u
#define BIAS 2u
#define BX2  4u
#define COMP 6u
#define X2   7u
#define DZ   9u
#define DW   10u

/* Arithmetic and every 1.x modifier: shifts _x8 _d8 _d4 _x4 _d2, _sat,
 * sources _x2 _bx2 1- _bias and negation, constants past [-1, 1], cnd
 * per component, dp3 into alpha. */
static const v9x_u32 ps14_arithmetic[] = {
    VER14,
    OP1(81), DST(C, 0, 15, 0), FX2, FXM3, FXHALF, FXQ,
    OP1(81), DST(C, 1, 15, 0), FXQ, FX3Q, FXMH, FX1,
    OP1(64), DST(R, 1, 7, 0), SRC(T, 0, XYZW, 0),
    OP1(64), DST(R, 2, 7, 0), SRC(T, 1, XYZW, 0),
    OP1(2), DST(R, 3, 15, 0) | DSHIFT(3), SRC(R, 1, XYZW, X2),
        SRC(R, 2, XYZW, BX2),
    OP1(5), DST(R, 4, 15, 0) | DSHIFT(13), SRC(R, 3, XYZW, 0),
        SRC(R, 1, XYZW, COMP),
    OP1(4), DST(R, 5, 15, 0) | DSHIFT(14), SRC(R, 2, XYZW, BIAS),
        SRC(R, 1, XYZW, NEG), SRC(C, 1, XYZW, 0),
    OP1(80), DST(R, 1, 15, 0), SRC(R, 2, XYZW, 0), SRC(R, 4, XYZW, 0),
        SRC(R, 5, XYZW, 0),
    OP1(3), DST(R, 0, 15, 0) | DSHIFT(2), SRC(R, 4, XYZW, 0),
        SRC(C, 0, XYZW, 0),
    OP1(2), DST(R, 0, 15, 0) | DSHIFT(15), SRC(R, 0, XYZW, 0),
        SRC(R, 1, XYZW, 0),
    OP1(8), DST(R, 0, 8, SAT), SRC(R, 5, XYZW, 0), SRC(C, 1, XYZW, 0),
    END
};

/* texld from t, with _dw.xyw, and dependent on r after the phase with
 * _dz; the phase zeroes the alpha of r0 and r4. */
static const v9x_u32 ps14_texture[] = {
    VER14,
    OP1(66), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(66), DST(R, 1, 15, 0), SRC(T, 1, XYZW, 0),
    OP1(64), DST(R, 2, 7, 0), SRC(T, 2, XYZW, 0),
    OP1(66), DST(R, 4, 15, 0), SRC(T, 3, XYWW, DW),
    PHASE,
    OP1(66), DST(R, 3, 15, 0), SRC(R, 2, XYZW, DZ),
    OP1(5), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    OP1(4), DST(R, 0, 15, 0), SRC(R, 3, XYZW, 0), SRC(R, 4, XYZW, 0),
        SRC(R, 0, XYZW, 0),
    END
};

/* bem from a looked-up normal (_bx2) and t1, then the dependent lookup
 * on stage 1 at its result. */
static const v9x_u32 ps14_bem[] = {
    VER14,
    OP1(66), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(64), DST(R, 2, 7, 0), SRC(T, 1, XYZW, 0),
    OP1(89), DST(R, 1, 3, 0), SRC(R, 0, XYZW, BX2), SRC(R, 2, XYZW, 0),
    PHASE,
    OP1(66), DST(R, 1, 15, 0), SRC(R, 1, XYZW, 0),
    OP1(5), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    END
};

/* Results past the hold: _x8 of 2 and -2 held to 8 and -8. */
static const v9x_u32 ps14_hold[] = {
    VER14,
    OP1(81), DST(C, 1, 15, 0), FX1, FX1, FXM1, FXM1,
    OP1(66), DST(R, 1, 15, 0), SRC(T, 2, XYZW, 0),
    OP1(2), DST(R, 3, 15, 0) | DSHIFT(3), SRC(C, 1, XYZW, 0),
        SRC(C, 1, XYZW, 0),
    OP1(5), DST(R, 0, 15, 0), SRC(R, 1, XYZW, 0), SRC(R, 3, XYZW, 0),
    END
};

/* A co-issued pair: the alpha half reads r0 and r1 as they were before
 * the colour half writes them. */
static const v9x_u32 ps14_coissue[] = {
    VER14,
    OP1(81), DST(C, 0, 15, 0), FXQ, FXHALF, FX3Q, FX1,
    OP1(64), DST(R, 0, 7, 0), SRC(T, 0, XYZW, 0),
    OP1(64), DST(R, 1, 7, 0), SRC(T, 1, XYZW, 0),
    OP1(64), DST(R, 3, 15, 0), SRC(T, 2, XYZW, 0),
    OP1(1), DST(R, 0, 8, 0), SRC(R, 3, XYZW, 0),
    OP1(4), DST(R, 0, 7, 0), SRC(R, 0, WWWW, 0), SRC(R, 1, XYZW, 0),
        SRC(R, 0, XYZW, 0),
    OP1(2) | COISSUE, DST(R, 0, 8, 0), SRC(R, 0, XXXX, 0),
        SRC(C, 0, XYZW, 0),
    END
};

/* A cube stage (2), texkill on t1, texdepth from r5 after the phase. */
static const v9x_u32 ps14_depth[] = {
    VER14,
    OP1(66), DST(R, 2, 15, 0), SRC(T, 2, XYZW, 0),
    OP1(64), DST(R, 5, 7, 0), SRC(T, 3, XYZW, 0),
    OP1(65), DST(T, 1, 15, 0),
    PHASE,
    OP1(87), DST(R, 5, 15, 0),
    OP1(1), DST(R, 0, 15, 0), SRC(R, 2, XYZW, 0),
    END
};

/* 1.2-1.3: t N is the texture register stage N writes. texreg2ar, gb,
 * rgb from a looked-up register; _bias, _x2 shift, a constant. */
static const v9x_u32 ps13_reg2[] = {
    VER13,
    OP1(81), DST(C, 0, 15, 0), FX3Q, FXHALF, FXQ, FX1,
    OP1(66), DST(T, 0, 15, 0),
    OP1(69), DST(T, 1, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(70), DST(T, 2, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(82), DST(T, 3, 15, 0), SRC(T, 1, XYZW, 0),
    OP1(5), DST(R, 1, 15, 0) | DSHIFT(1), SRC(T, 2, XYZW, 0),
        SRC(T, 3, XYZW, 0),
    OP1(4), DST(R, 0, 15, 0), SRC(R, 1, XYZW, 0), SRC(C, 0, XYZW, 0),
        SRC(T, 0, XYZW, BIAS),
    END
};

/* texm3x2pad and texm3x2tex on _bx2 of a lookup; texkill of set 3. */
static const v9x_u32 ps12_m3x2[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(71), DST(T, 1, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(72), DST(T, 2, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(65), DST(T, 3, 15, 0),
    OP1(5), DST(R, 0, 15, 0), SRC(T, 2, XYZW, 0), SRC(V, 0, XYZW, 0),
    END
};

/* texm3x2depth (1.3), texcoord. */
static const v9x_u32 ps13_depth[] = {
    VER13,
    OP1(66), DST(T, 0, 15, 0),
    OP1(71), DST(T, 1, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(84), DST(T, 2, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(64), DST(T, 3, 15, 0),
    OP1(2), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(T, 3, XYZW, 0),
    END
};

/* texdp3, texdp3tex, cmp co-issued with a mov into alpha. */
static const v9x_u32 ps12_dp3[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(85), DST(T, 1, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(83), DST(T, 2, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(64), DST(T, 3, 15, 0),
    OP1(88), DST(R, 0, 7, 0), SRC(T, 3, XYZW, BIAS), SRC(T, 1, XYZW, 0),
        SRC(T, 2, XYZW, 0),
    OP1(1) | COISSUE, DST(R, 0, 8, 0), SRC(T, 2, XYZW, 0),
    END
};

/* texm3x3: the three rows written, w 1; dp4. */
static const v9x_u32 ps12_m3x3[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(73), DST(T, 1, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(73), DST(T, 2, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(86), DST(T, 3, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(1), DST(R, 0, 7, 0), SRC(T, 3, XYZW, 0),
    OP1(9), DST(R, 0, 8, 0), SRC(T, 3, XYZW, 0), SRC(T, 0, XYZW, 0),
    END
};

/* texm3x3tex, texm3x3spec (eye c0), texm3x3vspec: stage 3 a cube. */
#define M3X3_PADS \
    OP1(66), DST(T, 0, 15, 0), \
    OP1(73), DST(T, 1, 15, 0), SRC(T, 0, XYZW, BX2), \
    OP1(73), DST(T, 2, 15, 0), SRC(T, 0, XYZW, BX2)
static const v9x_u32 ps12_m3x3tex[] = {
    VER12,
    M3X3_PADS,
    OP1(74), DST(T, 3, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(1), DST(R, 0, 15, 0), SRC(T, 3, XYZW, 0),
    END
};
static const v9x_u32 ps12_m3x3spec[] = {
    VER12,
    OP1(81), DST(C, 0, 15, 0), FXQ, FXMH, FX1, FX0,
    M3X3_PADS,
    OP1(76), DST(T, 3, 15, 0), SRC(T, 0, XYZW, BX2), SRC(C, 0, XYZW, 0),
    OP1(1), DST(R, 0, 15, 0), SRC(T, 3, XYZW, 0),
    END
};
static const v9x_u32 ps12_m3x3vspec[] = {
    VER12,
    M3X3_PADS,
    OP1(77), DST(T, 3, 15, 0), SRC(T, 0, XYZW, BX2),
    OP1(1), DST(R, 0, 15, 0), SRC(T, 3, XYZW, 0),
    END
};

/* texbem and texbeml (stage 1 projected), on a looked-up register. */
static const v9x_u32 ps12_bem[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(68), DST(T, 1, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(67), DST(T, 2, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(2), DST(R, 0, 15, 0), SRC(T, 1, XYZW, 0), SRC(T, 2, XYZW, 0),
    END
};

/* texcoord, then arithmetic into texture registers: lrp_sat t0.rgb with a
 * co-issued mov t0.a, then cnd on r0.a and a 1-c source, _x4 and _d2. */
static const v9x_u32 ps12_texreg_arith[] = {
    VER12,
    OP1(81), DST(C, 0, 15, 0), FXQ, FX3Q, FXHALF, FXQ,
    OP1(81), DST(C, 1, 15, 0), FX1, FXQ, FX0, FX3Q,
    OP1(64), DST(T, 0, 15, 0),
    OP1(64), DST(T, 1, 15, 0),
    OP1(18), DST(T, 0, 7, SAT), SRC(T, 1, XYZW, 0), SRC(T, 0, XYZW, 0),
        SRC(C, 0, XYZW, 0),
    OP1(1) | COISSUE, DST(T, 0, 8, 0), SRC(C, 1, XYZW, 0),
    OP1(1), DST(R, 0, 8, 0) | DSHIFT(2), SRC(T, 1, ZZZZ, 0),
    OP1(80), DST(R, 0, 7, 0), SRC(R, 0, WWWW, 0), SRC(T, 0, XYZW, 0),
        SRC(C, 1, XYZW, 0),
    OP1(5), DST(R, 1, 15, 0) | DSHIFT(15), SRC(T, 0, XYZW, 0),
        SRC(C, 1, XYZW, COMP),
    OP1(2), DST(R, 0, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    END
};

/* Refused: texbem on a cube stage. */
static const v9x_u32 ps12_bem_cube[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(67), DST(T, 1, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(1), DST(R, 0, 15, 0), SRC(T, 1, XYZW, 0),
    END
};

/* A second render target (not in this plan before H5). */
static const v9x_u32 ps_oc1[] = {
    VER20,
    DCL_V(0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    INS(1, 2), DST(OC, 1, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* Divisors of 0: texcrd's _dz of a zero z and texdepth of a zero r5.g,
 * each 1 by the interpreter's rule. */
static const v9x_u32 ps14_zero[] = {
    VER14,
    OP1(81), DST(C, 0, 15, 0), FXHALF, FX0, FX0, FX0,
    OP1(1), DST(R, 5, 15, 0), SRC(C, 0, XYZW, 0),
    PHASE,
    OP1(64), DST(R, 2, 7, 0), SRC(R, 5, XYZW, DZ),
    OP1(87), DST(R, 5, 15, 0),
    OP1(2), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0), SRC(R, 2, XYZW, 0),
    END
};

/* ---- H5a: ps_3_0 straight-line, test_vi_ps20.c's 5a set ---------- */

/* Inputs out of semantic order in the registers: v0 TEXCOORD3, v1 COLOR1,
 * v2 TEXCOORD0, v5 COLOR0. */
static const v9x_u32 ps30_inputs[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 3, 0),
    DCL_IN(U_COLOR, 1, 1),
    DCL_IN(U_TEXCOORD, 0, 2),
    DCL_IN(U_COLOR, 0, 5),
    DEF(0, F0_5, F0_25, 0x3f400000ul, F1),
    INS(4, 4), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0), SRC(C, 0, XYZW, 0),
        SRC(V, 1, XYZW, 0),
    INS(2, 3), DST(R, 0, 3, 0), SRC(R, 0, XYZW, 0), SRC(V, 2, XYZW, 0),
    INS(5, 3), DST(R, 1, 15, 0), SRC(R, 0, XYZW, 0), SRC(V, 5, WZYX, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 1, XYZW, 0),
    END
};

/* A lookup through an input that is not v0 (v3 TEXCOORD5), a cmp, and
 * oDepth from an input. */
static const v9x_u32 ps30_texture[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 5, 3),
    DCL_IN(U_TEXCOORD, 1, 0),
    DCL_2D(2),
    INS(66, 3), DST(R, 1, 15, 0), SRC(V, 3, XYZW, 0), SRC(S, 2, XYZW, 0),
    INS(88, 4), DST(R, 2, 15, 0), SRC(V, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
        SRC(V, 3, 0x39u, 0),
    INS(1, 2), DST(OD, 0, 1, 0), SRC(V, 0, ZZZZ, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 2, XYZW, 0),
    END
};

/* Refused in H5a: a semantic the vertex does not carry (NORMAL), an
 * undeclared input, r12, c32, and texldl (H5d). */
static const v9x_u32 ps30_normal[] = {
    VER30,
    DCL_IN(U_NORMAL, 0, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};
static const v9x_u32 ps30_undeclared[] = {
    VER30,
    DCL_IN(U_COLOR, 0, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 1, XYZW, 0),
    END
};
static const v9x_u32 ps30_r12[] = {
    VER30,
    DCL_IN(U_COLOR, 0, 0),
    INS(1, 2), DST(R, 12, 15, 0), SRC(V, 0, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 12, XYZW, 0),
    END
};
/* A shader marked 2.0 with more than r0-r11 (docs\issues\2026-12-30-portal-
 * pixel-shaders-refused.md); a channel read unwritten, r14.w, is 0. */
static const v9x_u32 ps20_r12[] = {
    VER20,
    DCL_T(0), DCL_T(1),
    DEF(0, F0_5, F2, FM1, F0_25),
    INS(2, 3), DST(R, 12, 15, 0), SRC(T, 0, XYZW, 0), SRC(C, 0, XYZW, 0),
    INS(5, 3), DST(R, 31, 15, 0), SRC(R, 12, YXWZ, 0), SRC(T, 1, XYZW, 0),
    INS(1, 2), DST(R, 14, 7, 0), SRC(R, 31, ZWXY, 0),
    INS(4, 4), DST(R, 2, 15, 0), SRC(R, 14, XYZW, 0), SRC(C, 0, XYZW, 0),
        SRC(R, 12, XYZW, NEG),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 2, XYZW, 0),
    END
};
static const v9x_u32 ps30_c32[] = {
    VER30,
    DCL_IN(U_COLOR, 0, 0),
    INS(2, 3), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0), SRC(C, 32, XYZW, 0),
    END
};
static const v9x_u32 ps30_texldl_plain[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_2D(0),
    INS(95, 3), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0), SRC(S, 0, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* ---- H5b: ps_3_0 flow control, test_vi_ps20.c's 5b set ----------- */

/* test_vi_ps20.c writes its shaders with three-argument DST and SRC and
 * named opcodes; these carry them onto this file's tokens unchanged. */
#define G3DST(f, n, mask) DST((f), (n), (mask), 0)
#define G3SRC(f, n, swz)  SRC((f), (n), (swz), 0)
#define OPC(op, length, ctl) (INS(op, length) | ((v9x_u32)(ctl) << 16))
#define NEGATE (1ul << 24)
#define MOV 1u
#define ADD 2u
#define MAD 4u
#define MUL 5u
#define FHALF F0_5
#define FQ    F0_25

/* Pixel shader 3.0 flow control (slice 5b). Files: I 7 (i#), B 14 (b#),
 * AL 15, LB 18 (labels), P 19 (p0). D3DSPC compares: GT 1, EQ 2, GE 3,
 * LT 4, NE 5, LE 6. */
#define I3  7u
#define B3  14u
#define AL3 15u
#define LB3 18u
#define P3  19u
#define PRED3   0x10000000ul
#define NOTP    (13ul << 24)
#define DEFI(n, x, y, z, w) INS(48, 5), G3DST(I3, n, 0xf), x, y, z, w
#define DEFB(n, v) INS(47, 2), G3DST(B3, n, 0x1), v
#define IFC(cmp) OPC(41, 2, cmp)
#define ELSE3   INS(42, 0)
#define ENDIF3  INS(43, 0)
#define REP3(n) INS(38, 1), G3SRC(I3, n, XYZW)
#define ENDREP3 INS(39, 0)
#define BREAK3  INS(44, 0)
#define BREAKC(cmp) OPC(45, 2, cmp)

/* if/else nested and divergent: v0 crosses zero inside the quads. */
static const v9x_u32 ps30_if[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, FHALF, F0, F1, FM1),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 0, YYYY),
    IFC(1), G3SRC(V, 0, XXXX), G3SRC(C, 0, YYYY),
        INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 1, XYZW),
        IFC(4), G3SRC(V, 0, YYYY), G3SRC(C, 0, XXXX),
            INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 0, ZZZZ),
        ENDIF3,
    ELSE3,
        INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 1, XYZW) | NEGATE,
    ENDIF3,
    /* Each compare on equal operands: GE LE EQ hold, GT LT NE do not. */
    INS(MOV, 2), G3DST(R, 1, 0xf), G3SRC(C, 0, YYYY),
    IFC(1), G3SRC(V, 1, XXXX), G3SRC(V, 1, XXXX),
        INS(ADD, 3), G3DST(R, 1, 0x1), G3SRC(R, 1, XXXX), G3SRC(C, 0, ZZZZ),
    ENDIF3,
    IFC(3), G3SRC(V, 1, XXXX), G3SRC(V, 1, XXXX),
        INS(ADD, 3), G3DST(R, 1, 0x1), G3SRC(R, 1, XXXX), G3SRC(C, 0, XXXX),
    ENDIF3,
    IFC(4), G3SRC(V, 1, YYYY), G3SRC(V, 1, YYYY),
        INS(ADD, 3), G3DST(R, 1, 0x2), G3SRC(R, 1, YYYY), G3SRC(C, 0, ZZZZ),
    ENDIF3,
    IFC(6), G3SRC(V, 1, YYYY), G3SRC(V, 1, YYYY),
        INS(ADD, 3), G3DST(R, 1, 0x2), G3SRC(R, 1, YYYY), G3SRC(C, 0, XXXX),
    ENDIF3,
    IFC(2), G3SRC(V, 1, ZZZZ), G3SRC(V, 1, ZZZZ),
        INS(ADD, 3), G3DST(R, 1, 0x4), G3SRC(R, 1, ZZZZ), G3SRC(C, 0, XXXX),
    ENDIF3,
    IFC(5), G3SRC(V, 1, ZZZZ), G3SRC(V, 1, ZZZZ),
        INS(ADD, 3), G3DST(R, 1, 0x4), G3SRC(R, 1, ZZZZ), G3SRC(C, 0, ZZZZ),
    ENDIF3,
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* rep loops: a breakc, a break inside an if, an inner rep. */
static const v9x_u32 ps30_loop[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEFI(0, 6ul, 0ul, 1ul, 0ul),
    DEFI(1, 3ul, 0ul, 1ul, 0ul),
    DEF(0, F0, FQ, F1, F2),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 0, XXXX),
    REP3(0),
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(V, 0, XYZW),
        BREAKC(1), G3SRC(R, 0, XXXX), G3SRC(C, 0, YYYY),
        INS(ADD, 3), G3DST(R, 0, 0x8), G3SRC(R, 0, WWWW), G3SRC(C, 0, ZZZZ),
        IFC(4), G3SRC(R, 0, YYYY), G3SRC(V, 1, XXXX),
            BREAK3,
        ENDIF3,
        REP3(1),
            INS(ADD, 3), G3DST(R, 0, 0x4), G3SRC(R, 0, ZZZZ), G3SRC(C, 0, YYYY),
        ENDREP3,
    ENDREP3,
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* setp, predicated writes (!p0 too), if p0, callnz on p0 and on b0, call. */
static const v9x_u32 ps30_pred[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, F0, FHALF, F1, FM1),
    DEF(1, FQ, FQ, FQ, FQ),
    OPC(94, 3, 1), G3DST(P3, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 0, XXXX),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 1, XYZW),
    INS(ADD, 4) | PRED3, G3DST(R, 0, 0xf), G3SRC(P3, 0, XYZW),
        G3SRC(R, 0, XYZW), G3SRC(C, 0, ZZZZ),
    INS(MUL, 4) | PRED3, G3DST(R, 0, 0x2), G3SRC(P3, 0, XXXX) | NOTP,
        G3SRC(R, 0, XYZW), G3SRC(C, 0, WWWW),
    INS(40, 1), G3SRC(P3, 0, YYYY),
        INS(ADD, 3), G3DST(R, 0, 0x8), G3SRC(R, 0, WWWW), G3SRC(C, 1, XXXX),
    ENDIF3,
    INS(26, 2), G3SRC(LB3, 0, XYZW), G3SRC(P3, 0, ZZZZ),
    INS(26, 2), G3SRC(LB3, 1, XYZW), G3SRC(B3, 0, XXXX),
    INS(25, 1), G3SRC(LB3, 1, XYZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    INS(28, 0),
    INS(30, 1), G3SRC(LB3, 0, XYZW),
        INS(MUL, 3), G3DST(R, 0, 0x7), G3SRC(R, 0, XYZW), G3SRC(C, 0, YYYY),
    INS(28, 0),
    INS(30, 1), G3SRC(LB3, 1, XYZW),
        INS(ADD, 3), G3DST(R, 0, 0x1), G3SRC(R, 0, XXXX), G3SRC(C, 1, YYYY),
    INS(28, 0),
    END
};

/* The application's i# and b#: rep i2 (4 turns), rep i3 (-2, so none),
 * if b1 (false), if b2 (defb true over the application's false). */
static const v9x_u32 ps30_consts[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DEFB(2, 1ul),
    DEF(0, F0, F1, FHALF, F0),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 0, XXXX),
    REP3(2),
        INS(ADD, 3), G3DST(R, 0, 0x1), G3SRC(R, 0, XXXX), G3SRC(C, 0, YYYY),
    ENDREP3,
    REP3(3),
        INS(ADD, 3), G3DST(R, 0, 0x2), G3SRC(R, 0, YYYY), G3SRC(C, 0, YYYY),
    ENDREP3,
    INS(40, 1), G3SRC(B3, 1, XXXX),
        INS(MOV, 2), G3DST(R, 0, 0x4), G3SRC(C, 0, YYYY),
    ELSE3,
        INS(MOV, 2), G3DST(R, 0, 0x4), G3SRC(C, 0, ZZZZ),
    ENDIF3,
    INS(40, 1), G3SRC(B3, 2, XXXX),
        INS(ADD, 3), G3DST(R, 0, 0x8), G3SRC(V, 0, XXXX), G3SRC(C, 0, YYYY),
    ENDIF3,
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* ps_1_1 is built here; ps_1_0 stays hsw_ps11.c's and is refused. */
/* vPos and vFace (H5c), test_vi_ps20.c's slice 5c shaders: the misc
 * file (17) declared with no usage; vPos read whole (z and w 0), scaled,
 * its fraction and through cmp; vFace through cmp and if. */
#define MISC3 17u
#define XYXY  0x44u
#define FRC3  19u
#define CMP3  88u
#define DCL_VPOS  INS(31, 2), 0x80000000ul, G3DST(MISC3, 0, 0x3)
#define DCL_VFACE INS(31, 2), 0x80000000ul, G3DST(MISC3, 1, 0x1)
static const v9x_u32 ps30_vpos[] = {
    VER30,
    DCL_VPOS,
    DEF(0, 0x3c800000ul, 0x3d000000ul, F1, FM1),    /* 1/64, 1/32 */
    INS(MUL, 3), G3DST(R, 0, 0x3), G3SRC(MISC3, 0, XYZW), G3SRC(C, 0, XYZW),
    INS(MOV, 2), G3DST(R, 0, 0xc), G3SRC(MISC3, 0, XYZW),
    INS(FRC3, 2), G3DST(R, 1, 0x3), G3SRC(MISC3, 0, XYZW),
    INS(ADD, 3), G3DST(R, 1, 0x4), G3SRC(MISC3, 0, XXXX), G3SRC(C, 0, WWWW),
    INS(CMP3, 4), G3DST(R, 1, 0x8), G3SRC(R, 1, ZZZZ), G3SRC(C, 0, ZZZZ),
        G3SRC(C, 0, WWWW),
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    END
};
static const v9x_u32 ps30_vface[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_VFACE,
    DEF(0, FHALF, F0, F1, FM1),
    INS(CMP3, 4), G3DST(R, 0, 0xf), G3SRC(MISC3, 1, XXXX), G3SRC(V, 0, XYZW),
        G3SRC(C, 0, XXXX),
    IFC(1), G3SRC(MISC3, 1, XXXX), G3SRC(C, 0, YYYY),
        INS(ADD, 3), G3DST(R, 0, 0x2), G3SRC(R, 0, YYYY), G3SRC(C, 0, ZZZZ),
    ELSE3,
        INS(MUL, 3), G3DST(R, 0, 0x4), G3SRC(MISC3, 1, XXXX),
            G3SRC(V, 0, ZZZZ),
    ENDIF3,
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_vpos_vface[] = {
    VER30,
    DCL_VFACE,
    DCL_IN(U_TEXCOORD, 2, 0),
    DCL_VPOS,
    DEF(0, 0x3c800000ul, FHALF, F1, FM1),
    INS(MAD, 4), G3DST(R, 0, 0xf), G3SRC(MISC3, 0, XYXY), G3SRC(C, 0, XXXX),
        G3SRC(V, 0, XYZW),
    INS(MUL, 3), G3DST(R, 0, 0x8), G3SRC(R, 0, WWWW), G3SRC(MISC3, 1, XXXX),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* ---- H5d: test_vi_ps20.c's slice 5d set ---------------------------- */
#define YXZW 0xe1u

/* dsx and dsy of inputs, swizzled and of a temporary with a modifier and
 * a partial mask; texldl on a 2D and a cube sampler (the level from w),
 * with a sampler swizzle; texldd with gradients from dsx/dsy and from
 * constants; texldl on a volume. texldd on a cube or a volume refused. */
#define DSX3    91u
#define DSY3    92u
#define TEXLDD3 93u
#define TEXLDL3 95u
#define FMQ     0xbe800000ul
#define F1H     0x3fc00000ul
static const v9x_u32 ps30_dsxy[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, FHALF, F2, F1, FM1),
    INS(DSX3, 2), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW),
    INS(DSY3, 2), G3DST(R, 1, 0xf), G3SRC(V, 1, 0x39u),
    INS(MUL, 3), G3DST(R, 2, 0xf), G3SRC(V, 0, XYZW), G3SRC(V, 1, WZYX),
    INS(DSX3, 2), G3DST(R, 3, 0x3), G3SRC(R, 2, XYZW) | NEGATE,
    INS(DSY3, 2), G3DST(R, 3, 0xc), G3SRC(R, 2, ZZZZ),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    INS(MAD, 4), G3DST(OC, 0, 0xf), G3SRC(R, 3, XYZW), G3SRC(C, 0, YYYY),
        G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldl[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL_2D(0),
    DCL_CUBE(1),
    INS(TEXLDL3, 3), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(S, 0, XYZW),
    INS(TEXLDL3, 3), G3DST(R, 1, 0xf), G3SRC(V, 1, XYZW), G3SRC(S, 1, 0x39u),
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    END
};
static const v9x_u32 ps30_texldd[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL_2D(2),
    DEF(0, FQ, FMQ, F0, F0),
    DEF(1, FHALF, F1H, F0, F0),
    INS(DSX3, 2), G3DST(R, 2, 0xf), G3SRC(V, 0, XYZW),
    INS(DSY3, 2), G3DST(R, 3, 0xf), G3SRC(V, 0, XYZW),
    INS(TEXLDD3, 5), G3DST(R, 0, 0xf), G3SRC(V, 1, XYZW), G3SRC(S, 2, XYZW),
        G3SRC(R, 2, XYZW), G3SRC(R, 3, XYZW),
    INS(TEXLDD3, 5), G3DST(R, 1, 0xf), G3SRC(V, 0, YXZW), G3SRC(S, 2, WZYX),
        G3SRC(C, 0, XYZW), G3SRC(C, 1, XYZW),
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    END
};
static const v9x_u32 ps30_texldl_volume[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_VOL(0),
    INS(TEXLDL3, 3), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(S, 0, XYZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldd_volume[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_VOL(0),
    DEF(0, FQ, FMQ, F0, F0),
    INS(TEXLDD3, 5), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(S, 0, XYZW),
        G3SRC(C, 0, XYZW), G3SRC(C, 0, YXZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldd_cube[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_CUBE(0),
    DEF(0, FQ, FMQ, F0, F0),
    INS(TEXLDD3, 5), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(S, 0, XYZW),
        G3SRC(C, 0, XYZW), G3SRC(C, 0, YXZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* v#[aL], inside the declared run v0-v2 (TEXCOORD0-2): a loop of three
 * from 0; a rep inside it, which leaves aL alone, reading v0[aL]
 * swizzled; an inner loop of two from 1 with its own aL; then the outer
 * aL again after it. Outside a loop it is refused. */
#define REL3    0x00002000ul
#define LOOP3(n) INS(27, 2), G3SRC(AL3, 0, XYZW), G3SRC(I3, n, XYZW)
#define ENDLOOP3 INS(29, 0)
static const v9x_u32 ps30_rel[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL_IN(U_TEXCOORD, 2, 2),
    DEFI(0, 3ul, 0ul, 1ul, 0ul),
    DEFI(1, 2ul, 1ul, 1ul, 0ul),
    DEFI(2, 2ul, 0ul, 0ul, 0ul),
    DEF(0, F0, FHALF, F2, F1),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 0, XXXX),
    LOOP3(0),
        INS(ADD, 4), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW),
            G3SRC(V, 0, XYZW) | REL3, G3SRC(AL3, 0, XXXX),
        REP3(2),
            INS(MAD, 5), G3DST(R, 0, 0xf), G3SRC(V, 0, 0x39u) | REL3,
                G3SRC(AL3, 0, XXXX), G3SRC(C, 0, YYYY), G3SRC(R, 0, XYZW),
        ENDREP3,
        LOOP3(1),
            INS(ADD, 4), G3DST(R, 0, 0x3), G3SRC(R, 0, XYZW),
                G3SRC(V, 0, WZYX) | REL3, G3SRC(AL3, 0, XXXX),
        ENDLOOP3,
        INS(MAD, 5), G3DST(R, 0, 0xc), G3SRC(V, 0, XYZW) | REL3,
            G3SRC(AL3, 0, XXXX), G3SRC(C, 0, ZZZZ), G3SRC(R, 0, XYZW),
    ENDLOOP3,
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_rel_outside[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    INS(MOV, 3), G3DST(OC, 0, 0xf), G3SRC(V, 0, XYZW) | REL3,
        G3SRC(AL3, 0, XXXX),
    END
};

/* ---- H5e: test_vi_ps20.c's slice 5e set ---------------------------- */

/* c32-c223 by several instructions, one defined, an m4x4's rows
 * c200-c203, inside a rep, beside low ones; thirty distinct high
 * constants; r11-r31 each written from the last and read back. */
#define DP4OP  9u
#define M4X4OP 20u
static const v9x_u32 ps30_high_consts[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DEFI(0, 3ul, 0ul, 0ul, 0ul),
    DEF(150, F2, FHALF, FM1, FQ),
    INS(MUL, 3), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 32, XYZW),
    INS(MAD, 4), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 223, WZYX),
        G3SRC(C, 100, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 150, XYZW),
    INS(DP4OP, 3), G3DST(R, 1, 0x1), G3SRC(R, 0, XYZW), G3SRC(C, 5, XYZW),
    INS(M4X4OP, 3), G3DST(R, 2, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 200, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 2, XYZW),
    REP3(0),
        INS(MAD, 4), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 64, XXXX),
            G3SRC(C, 33, XYZW),
    ENDREP3,
    INS(MAD, 4), G3DST(OC, 0, 0xf), G3SRC(R, 1, XXXX), G3SRC(C, 31, XYZW),
        G3SRC(R, 0, XYZW),
    END
};
#define ADDC(n) INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), \
                G3SRC(C, n, XYZW)
static const v9x_u32 ps30_many_consts[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW),
    ADDC(40), ADDC(41), ADDC(42), ADDC(43), ADDC(44), ADDC(45), ADDC(46),
    ADDC(47), ADDC(48), ADDC(49), ADDC(50), ADDC(51), ADDC(52), ADDC(53),
    ADDC(54), ADDC(55), ADDC(56), ADDC(57), ADDC(58), ADDC(59), ADDC(60),
    ADDC(61), ADDC(62), ADDC(63), ADDC(64), ADDC(65), ADDC(66), ADDC(67),
    ADDC(40), ADDC(67), ADDC(1), ADDC(222),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
#define NEXTR(n) INS(MAD, 4), G3DST(R, n, 0xf), G3SRC(R, (n) - 1u, 0x39u), \
                 G3SRC(C, 0, XXXX), G3SRC(V, 0, XYZW)
static const v9x_u32 ps30_high_temps[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DEF(0, FHALF, F0, F1, FM1),
    INS(MOV, 2), G3DST(R, 11, 0xf), G3SRC(V, 0, XYZW),
    NEXTR(12), NEXTR(13), NEXTR(14), NEXTR(15), NEXTR(16), NEXTR(17),
    NEXTR(18), NEXTR(19), NEXTR(20), NEXTR(21), NEXTR(22), NEXTR(23),
    NEXTR(24), NEXTR(25), NEXTR(26), NEXTR(27), NEXTR(28), NEXTR(29),
    NEXTR(30), NEXTR(31),
    INS(ADD, 3), G3DST(R, 31, 0x3), G3SRC(R, 31, XYZW), G3SRC(R, 12, WZYX),
    INS(MAD, 4), G3DST(OC, 0, 0xf), G3SRC(R, 20, XYZW), G3SRC(C, 0, XXXX),
        G3SRC(R, 31, XYZW),
    END
};
/* Thirteen temporaries live at once, one more than the blocks: refused
 * (H5e1; the measured limit, not D3D's). */
#define LIVE(n) INS(MUL, 3), G3DST(R, n, 0xf), G3SRC(V, 0, XYZW), \
                G3SRC(C, n, XYZW)
#define SUMR(n) INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), \
                G3SRC(R, n, XYZW)
static const v9x_u32 ps30_thirteen_live[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    LIVE(0), LIVE(1), LIVE(2), LIVE(3), LIVE(4), LIVE(5), LIVE(6),
    LIVE(7), LIVE(8), LIVE(9), LIVE(10), LIVE(11), LIVE(12),
    SUMR(1), SUMR(2), SUMR(3), SUMR(4), SUMR(5), SUMR(6), SUMR(7),
    SUMR(8), SUMR(9), SUMR(10), SUMR(11), SUMR(12),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_twelve_live[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    LIVE(0), LIVE(1), LIVE(2), LIVE(3), LIVE(4), LIVE(5), LIVE(6),
    LIVE(7), LIVE(8), LIVE(9), LIVE(10), LIVE(31),
    SUMR(1), SUMR(2), SUMR(3), SUMR(4), SUMR(5), SUMR(6), SUMR(7),
    SUMR(8), SUMR(9), SUMR(10), SUMR(31),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};

/* The allocator's rules (H5e1). A temporary first written in a loop
 * after another's last read there: given that one's block, the next turn
 * would read it clobbered. One first written in a divergent if, after
 * another died: given that one's block, the channels that skip it would
 * read the dead one's values, not 0. */
static const v9x_u32 ps30_alloc_loop[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DEFI(0, 3ul, 0ul, 0ul, 0ul),
    INS(MUL, 3), G3DST(R, 1, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 0, XYZW),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 1, XYZW),
    REP3(0),
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
        INS(MUL, 3), G3DST(R, 2, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 2, XYZW),
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 2, XYZW),
    ENDREP3,
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_alloc_branch[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(C, 0, XYZW),
    INS(MUL, 3), G3DST(R, 5, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 3, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 5, XYZW),
    IFC(1), G3SRC(V, 0, XXXX), G3SRC(C, 1, XXXX),
        INS(MUL, 3), G3DST(R, 3, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 2, XYZW),
    ENDIF3,
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 3, XYZW),
    END
};

/* A temporary first written in x and y alone, after another died: its z
 * and w read 0 (the interpreter's), not the dead one's. */
static const v9x_u32 ps30_alloc_partial[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    INS(MUL, 3), G3DST(R, 5, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 3, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 5, XYZW), G3SRC(C, 0, XYZW),
    INS(MUL, 3), G3DST(R, 3, 0x3), G3SRC(V, 0, XYZW), G3SRC(C, 2, XYZW),
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 3, XYZW),
    END
};

/* A subroutine called before the main program first writes the
 * temporary it reads: there it reads 0, so the temporary's block is its
 * own from the start, not one a dead temporary left. */
static const v9x_u32 ps30_alloc_call[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    INS(MUL, 3), G3DST(R, 5, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 3, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 5, XYZW), G3SRC(C, 0, XYZW),
    INS(25, 1), G3SRC(LB3, 0, XYZW),
    INS(MUL, 3), G3DST(R, 7, 0xf), G3SRC(V, 0, XYZW), G3SRC(C, 2, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 7, XYZW),
    INS(MOV, 2), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW),
    INS(28, 0),
    INS(30, 1), G3SRC(LB3, 0, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 7, XYZW),
    INS(28, 0),
    END
};

/* Pulled constants (H5e2): c0-c35 read, so c32-c35 past the slots;
 * pulled ones as texld coordinates, in both branches of a dynamic if,
 * and in a rep after a texld that takes the answer registers (one read
 * just before it); c35 defined. */
#define TEX3 66u
static const v9x_u32 ps30_pull_flow[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_2D(0),
    DEFI(0, 3ul, 0ul, 0ul, 0ul),
    DEF(35, F0_25, FM0_5, F1, F0_5),            /* pulled, defined */
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW),
    ADDC(0), ADDC(1), ADDC(2), ADDC(3), ADDC(4), ADDC(5), ADDC(6),
    ADDC(7), ADDC(8), ADDC(9), ADDC(10), ADDC(11), ADDC(12), ADDC(13),
    ADDC(14), ADDC(15), ADDC(16), ADDC(17), ADDC(18), ADDC(19), ADDC(20),
    ADDC(21), ADDC(22), ADDC(23), ADDC(24), ADDC(25), ADDC(26), ADDC(27),
    ADDC(28), ADDC(29), ADDC(30), ADDC(31), ADDC(32), ADDC(33), ADDC(34),
    ADDC(35),
    INS(TEX3, 3), G3DST(R, 1, 0xf), G3SRC(C, 34, XYZW), G3SRC(S, 0, XYZW),
    IFC(1), G3SRC(V, 0, XXXX), G3SRC(C, 1, XXXX),
        INS(MAD, 4), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 33, XYZW),
            G3SRC(C, 35, XYZW),
    ELSE3,
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 33, WZYX),
    ENDIF3,
    /* No pixel takes this if (c2.x is below c3.x): its load never runs,
     * so the read after its endif must load again. */
    IFC(1), G3SRC(C, 2, XXXX), G3SRC(C, 3, XXXX),
        ADDC(34),
    ENDIF3,
    ADDC(34),
    ADDC(32),                       /* pulled just before the loop */
    REP3(0),
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(C, 32, XYZW),
        INS(TEX3, 3), G3DST(R, 2, 0xf), G3SRC(R, 0, XYZW), G3SRC(S, 0, XYZW),
        INS(MAD, 4), G3DST(R, 0, 0xf), G3SRC(R, 2, XYZW), G3SRC(C, 32, YYYY),
            G3SRC(R, 0, XYZW),
        /* The turn ends on a send: the next turn's c32 loads again. */
        INS(TEX3, 3), G3DST(R, 3, 0xf), G3SRC(R, 0, XYZW), G3SRC(S, 0, XYZW),
        INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 3, XYZW),
    ENDREP3,
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 1, XYZW),
    END
};

/*
 * What the source registers hold, kept across instructions (H5e3), and
 * results in place. mov r0, v0 leaves v0.x-w in g94-g97. add r1, c32,
 * c33 reads two pulled constants, so it copies them out, over v0.x and
 * v0.y: the add after it must interpolate v0 again. dp3 reads v0.yzwx in
 * operand slot 0: v0.y is in g95, operand slot 1's register, which the
 * pln of v1.x then takes, so it must interpolate v0.y into g94. The last
 * add reads r0.yzwx into r0: channel w reads x after x is written, so it
 * cannot compute in place.
 */
#define YZWX 0x39u
#define DP3  8u
static const v9x_u32 ps30_keep_inputs[] = {
    VER30,
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    INS(MOV, 2), G3DST(R, 0, 0xf), G3SRC(V, 0, XYZW),
    ADDC(0), ADDC(1), ADDC(2), ADDC(3), ADDC(4), ADDC(5), ADDC(6),
    ADDC(7), ADDC(8), ADDC(9), ADDC(10), ADDC(11), ADDC(12), ADDC(13),
    ADDC(14), ADDC(15), ADDC(16), ADDC(17), ADDC(18), ADDC(19), ADDC(20),
    ADDC(21), ADDC(22), ADDC(23), ADDC(24), ADDC(25), ADDC(26), ADDC(27),
    ADDC(28), ADDC(29), ADDC(30), ADDC(31),
    INS(ADD, 3), G3DST(R, 1, 0xf), G3SRC(C, 32, XYZW), G3SRC(C, 33, XYZW),
    INS(ADD, 3), G3DST(R, 2, 0xf), G3SRC(V, 0, XYZW), G3SRC(R, 1, XYZW),
    INS(DP3, 3), G3DST(R, 3, 0xf), G3SRC(V, 0, YZWX), G3SRC(V, 1, XYZW),
    INS(ADD, 3), G3DST(R, 0, 0xf), G3SRC(R, 0, YZWX), G3SRC(R, 2, XYZW),
    INS(ADD, 3), G3DST(OC, 0, 0xf), G3SRC(R, 0, XYZW), G3SRC(R, 3, XYZW),
    END
};

static const v9x_u32 ps10_mov[] = {
    0xffff0100ul,
    1ul, DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* texreg2ar and texreg2gb, 1.1's half of ps13_reg2. */
static const v9x_u32 ps11_reg2[] = {
    0xffff0101ul,
    OP1(66), DST(T, 0, 15, 0),
    OP1(69), DST(T, 1, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(70), DST(T, 2, 15, 0), SRC(T, 0, XYZW, 0),
    OP1(5), DST(R, 0, 15, 0) | DSHIFT(1), SRC(T, 1, XYZW, 0),
        SRC(T, 2, XYZW, 0),
    END
};

/* ---- H5b1: the EU model's flow control, on hand-built kernels ------ */

static v9x_u32 flow_words[256];
static v9x_u32 flow_used;

static struct v9x_hsw_eu_operand flow_reg(v9x_u8 nr)
{
    struct v9x_hsw_eu_operand op;

    memset(&op, 0, sizeof(op));
    op.file = V9X_HSW_EU_FILE_GRF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.nr = nr;
    op.vstride = V9X_HSW_EU_VSTRIDE_8;
    op.width = V9X_HSW_EU_WIDTH_8;
    op.hstride = V9X_HSW_EU_HSTRIDE_1;
    return op;
}

static struct v9x_hsw_eu_operand flow_imm(float x)
{
    struct v9x_hsw_eu_operand op;

    memset(&op, 0, sizeof(op));
    op.file = V9X_HSW_EU_FILE_IMM;
    op.type = V9X_HSW_EU_TYPE_F;
    op.imm = v9x_hsw_sim_bits(x);
    return op;
}

static void flow_emit(const struct v9x_hsw_eu_inst *inst)
{
    CHECK(v9x_intel_hsw_eu_encode(inst, flow_words + flow_used) ==
          V9X_STATUS_OK);
    flow_used += 4ul;
}

/* add/mov/cmp dst a b (float, SIMD8), predicated on f0.0 when pred. */
static void flow_alu(v9x_u8 opcode, v9x_u8 cond, v9x_u8 dst,
                     struct v9x_hsw_eu_operand a,
                     struct v9x_hsw_eu_operand b)
{
    struct v9x_hsw_eu_inst inst;

    memset(&inst, 0, sizeof(inst));
    inst.opcode = opcode;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.cond_mod = cond;
    inst.dst = flow_reg(dst);
    if (opcode == V9X_HSW_EU_OP_CMP) {
        inst.dst.file = V9X_HSW_EU_FILE_ARF;
        inst.dst.nr = 0u;
    }
    inst.src0 = a;
    inst.src1 = b;
    flow_emit(&inst);
}

/* A flow instruction: null destination and src0, the jumps in src1;
 * predicated on f0.0 (inverted when inv) when pred. */
static void flow_jump(v9x_u8 opcode, v9x_s32 jip, v9x_s32 uip, int pred,
                      int inv)
{
    struct v9x_hsw_eu_inst inst;

    memset(&inst, 0, sizeof(inst));
    inst.opcode = opcode;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.pred_ctrl = pred ? 1u : 0u;
    inst.pred_inv = inv ? 1u : 0u;
    inst.dst.file = V9X_HSW_EU_FILE_ARF;
    inst.dst.type = V9X_HSW_EU_TYPE_D;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_ARF;
    inst.src0.type = V9X_HSW_EU_TYPE_D;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_W;
    inst.src1.imm = v9x_intel_hsw_eu_jumps(jip, uip);
    flow_emit(&inst);
}

/* The render target write that ends a kernel, from g112. */
static void flow_end(void)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function = 0ul;
    v9x_u32 desc = 0ul;

    CHECK(v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                       &function) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_eu_send_desc(4u, 0u, 0u, function, &desc) ==
          V9X_STATUS_OK);
    memset(&inst, 0, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_SEND;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.sfid = V9X_HSW_SFID_DP_RC;
    inst.eot = 1u;
    inst.desc = desc;
    inst.dst.file = V9X_HSW_EU_FILE_ARF;
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0 = flow_reg(112u);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    flow_emit(&inst);
}

#define G_LANE  10u     /* the channel's number, 0-7  */
#define G_A     20u
#define G_COUNT 21u
#define G_SUM   23u
#define G_IN    24u

static int flow_run(struct v9x_hsw_sim *sim)
{
    v9x_u32 c;

    memset(sim, 0, sizeof(*sim));
    for (c = 0ul; c < 8ul; ++c) {
        sim->grf[G_LANE][c] = v9x_hsw_sim_bits((float)c);
    }
    return v9x_hsw_sim_run(sim, flow_words, flow_used);
}

static float flow_at(const struct v9x_hsw_sim *sim, v9x_u32 nr, v9x_u32 c)
{
    return v9x_hsw_sim_float(sim->grf[nr][c]);
}

static void flow_model_tests(void)
{
    static struct v9x_hsw_sim sim;
    v9x_u32 c;

    /* if (lane < 3.5) a = 1 else a = 2; then for k = 1, 2, ...:
     * break when !(k < lane); sum += a; and inside, if (k > 2) in += 1.
     * Lane c: a 1 or 2, sum a (c - 1) for c > 1, in max(0, c - 3). The
     * IF inside the loop closes after some lanes broke: its ENDIF must
     * not turn them back on. */
    flow_used = 0ul;
    flow_alu(V9X_HSW_EU_OP_CMP, V9X_HSW_EU_COND_L, 0u, flow_reg(G_LANE),
             flow_imm(3.5f));                                     /* 0  */
    flow_jump(V9X_HSW_EU_OP_IF, 3, 4, 1, 0);                      /* 1  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_A, flow_imm(1.0f),
             flow_imm(0.0f));                                     /* 2  */
    flow_jump(V9X_HSW_EU_OP_ELSE, 2, 2, 0, 0);                    /* 3  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_A, flow_imm(2.0f),
             flow_imm(0.0f));                                     /* 4  */
    flow_jump(V9X_HSW_EU_OP_ENDIF, 1, 1, 0, 0);                   /* 5  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_COUNT, flow_imm(0.0f),
             flow_imm(0.0f));                                     /* 6  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_SUM, flow_imm(0.0f),
             flow_imm(0.0f));                                     /* 7  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_IN, flow_imm(0.0f),
             flow_imm(0.0f));                                     /* 8  */
    /* loop: */
    flow_alu(V9X_HSW_EU_OP_ADD, 0u, G_COUNT, flow_reg(G_COUNT),
             flow_imm(1.0f));                                     /* 9  */
    flow_alu(V9X_HSW_EU_OP_CMP, V9X_HSW_EU_COND_L, 0u, flow_reg(G_COUNT),
             flow_reg(G_LANE));                                   /* 10 */
    flow_jump(V9X_HSW_EU_OP_BREAK, 6, 6, 1, 1);                   /* 11 */
    flow_alu(V9X_HSW_EU_OP_ADD, 0u, G_SUM, flow_reg(G_SUM),
             flow_reg(G_A));                                      /* 12 */
    flow_alu(V9X_HSW_EU_OP_CMP, V9X_HSW_EU_COND_G, 0u, flow_reg(G_COUNT),
             flow_imm(2.0f));                                     /* 13 */
    flow_jump(V9X_HSW_EU_OP_IF, 2, 2, 1, 0);                      /* 14 */
    flow_alu(V9X_HSW_EU_OP_ADD, 0u, G_IN, flow_reg(G_IN),
             flow_imm(1.0f));                                     /* 15 */
    flow_jump(V9X_HSW_EU_OP_ENDIF, 1, 1, 0, 0);                   /* 16 */
    flow_jump(V9X_HSW_EU_OP_WHILE, -8, -8, 0, 0);                 /* 17 */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, 112u, flow_reg(G_SUM),
             flow_imm(0.0f));                                     /* 18 */
    flow_end();                                                   /* 19 */
    CHECK(flow_run(&sim));
    for (c = 0ul; c < 8ul && sim.error == 0; ++c) {
        float a = c < 4ul ? 1.0f : 2.0f;
        float sum = c > 1ul ? a * (float)(c - 1ul) : 0.0f;
        float in = c > 3ul ? (float)(c - 3ul) : 0.0f;

        if (flow_at(&sim, G_A, c) != a || flow_at(&sim, G_SUM, c) != sum ||
            flow_at(&sim, G_IN, c) != in) {
            printf("FAIL flow model: lane %lu a %g sum %g in %g, want %g "
                   "%g %g\n", (unsigned long)c,
                   (double)flow_at(&sim, G_A, c),
                   (double)flow_at(&sim, G_SUM, c),
                   (double)flow_at(&sim, G_IN, c), (double)a, (double)sum,
                   (double)in);
            ++failures;
        }
    }
    CHECK(sim.rt_mask == 0xffu && sim.depth == 0u);

    /* An IF no lane takes jumps to the ELSE + 1, every lane into the
     * else branch; one every lane takes runs the then branch and the
     * ELSE, finding no lane left, jumps to the ENDIF. */
    flow_used = 0ul;
    flow_alu(V9X_HSW_EU_OP_CMP, V9X_HSW_EU_COND_G, 0u, flow_reg(G_LANE),
             flow_imm(100.0f));                                   /* 0  */
    flow_jump(V9X_HSW_EU_OP_IF, 3, 4, 1, 0);                      /* 1  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_A, flow_imm(1.0f),
             flow_imm(0.0f));                                     /* 2  */
    flow_jump(V9X_HSW_EU_OP_ELSE, 2, 2, 0, 0);                    /* 3  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_A, flow_imm(2.0f),
             flow_imm(0.0f));                                     /* 4  */
    flow_jump(V9X_HSW_EU_OP_ENDIF, 1, 1, 0, 0);                   /* 5  */
    flow_alu(V9X_HSW_EU_OP_CMP, V9X_HSW_EU_COND_L, 0u, flow_reg(G_LANE),
             flow_imm(100.0f));                                   /* 6  */
    flow_jump(V9X_HSW_EU_OP_IF, 3, 4, 1, 0);                      /* 7  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_SUM, flow_imm(3.0f),
             flow_imm(0.0f));                                     /* 8  */
    flow_jump(V9X_HSW_EU_OP_ELSE, 2, 2, 0, 0);                    /* 9  */
    flow_alu(V9X_HSW_EU_OP_MOV, 0u, G_SUM, flow_imm(4.0f),
             flow_imm(0.0f));                                     /* 10 */
    flow_jump(V9X_HSW_EU_OP_ENDIF, 1, 1, 0, 0);                   /* 11 */
    flow_end();                                                   /* 12 */
    CHECK(flow_run(&sim));
    for (c = 0ul; c < 8ul; ++c) {
        CHECK(flow_at(&sim, G_A, c) == 2.0f && flow_at(&sim, G_SUM, c) == 3.0f);
    }
    /* Two jumps: the first IF's and the second ELSE's. */
    if (sim.jumps != 2ul) {
        printf("FAIL flow model: %lu jumps, error %d\n",
               (unsigned long)sim.jumps, sim.error);
        ++failures;
    }

    /* A JIP one instruction long (to the ENDIF, not the ELSE + 1) skips
     * the else branch: no lane writes a, which the pixels show. (One
     * short, onto the ELSE itself, is the same program: the ELSE turns
     * the lanes on as the jump past it would.) */
    flow_words[4ul * 1ul + 3ul] = v9x_intel_hsw_eu_jumps(4, 4);
    CHECK(flow_run(&sim) && flow_at(&sim, G_A, 0ul) == 0.0f);
}

unsigned int v9x_run_intel_hsw_ps20_tests(void)
{
    v9x_u32 k;
    v9x_u32 c;

    failures = 0u;
    for (k = 0ul; k < 224ul; ++k) {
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

    /* H3a. */
    CHECK_PS("hsw ps_2_0 texldb", ps_texldb);
    cube_samplers = 0x2ul;
    volume_samplers = 0x10ul;
    CHECK_PS("hsw ps_2_0 cube (texld, texldp, texldb) and volume",
             ps_cube_volume);
    cube_samplers = 0ul;
    volume_samplers = 0ul;
    CHECK_PS("hsw ps_2_0 lrp, pow, nrm, crs", ps_lrp);
    CHECK_PS("hsw ps_2_0 pow(0, 0), nrm of 0, crs into w", ps_edges);
    CHECK_PS("hsw ps_2_0 sincos", ps_sincos);
    CHECK_PS("hsw ps_2_0 m4x4, m4x3, m3x4, m3x3, m3x2", ps_matrix);
    CHECK_PS("hsw ps_2_0 oDepth after a texkill", ps_depth);

    /* Ivy Bridge: a texkill through the write's header (hsw_ps20.c's
     * v9x_hsw_ps20_kill_header), the kept pixels from its g1.14 mask. */
    v9x_intel_hsw_ps20_set_ivb(1);
    CHECK_PS("ivb ps_2_0 texkill", ps_texkill);
    CHECK_PS("ivb ps_2_0 texkill does not test w", ps_texkill_w);
    fog_on = 1;
    CHECK_PS("ivb ps_2_0 fog after a texkill", ps_texkill);
    fog_on = 0;
    CHECK_PS("ivb ps_2_0 oDepth after a texkill", ps_depth);
    CHECK_PS("ivb ps_2_0 arithmetic, no texkill", ps_arith);
    v9x_intel_hsw_ps20_set_ivb(0);

    CHECK_PS("hsw ps_2_0 with r12 to r31", ps20_r12);
    REFUSED("hsw ps_2_0 oC1", ps_oc1);
    REFUSED("hsw ps_1_0 (hsw_ps11.c's)", ps10_mov);

    /* H5b1: the EU model's flow control. */
    flow_model_tests();

    /* H5a: ps_3_0 straight-line, inputs by semantic. */
    CHECK_PS("hsw ps_3_0 inputs by semantic", ps30_inputs);
    CHECK_PS("hsw ps_3_0 lookup, cmp, oDepth from inputs", ps30_texture);
    REFUSED("hsw ps_3_0 NORMAL input", ps30_normal);
    REFUSED("hsw ps_3_0 undeclared input", ps30_undeclared);
    CHECK_PS("hsw ps_3_0 r12", ps30_r12);
    CHECK_PS("hsw ps_3_0 c32", ps30_c32);
    CHECK_PS("hsw ps_3_0 texldl on a 2D sampler", ps30_texldl_plain);

    /* H5b: flow control and predication, the Oland's 5b set. */
    CHECK_PS("hsw ps_3_0 if, else, nested", ps30_if);
    CHECK_PS("hsw ps_3_0 rep, breakc, break in if, inner rep", ps30_loop);
    app_b[0] = 1ul;
    CHECK_PS("hsw ps_3_0 setp, predicates, if p0, call, callnz", ps30_pred);
    app_i[2][0] = 4;
    app_i[3][0] = -2;
    app_b[1] = 0ul;
    app_b[2] = 0ul;
    CHECK_PS("hsw ps_3_0 application i# and b#, defb", ps30_consts);
    memset(app_i, 0, sizeof(app_i));
    memset(app_b, 0, sizeof(app_b));
    /* fxc's ps_3_0 for V9XD9's Sm3Flow row: rep i0 with a break in an
     * if, if/else on an input, if b0 around a nested rep, as the row sets
     * them (i0 8, b0 true), then b0 false. */
    app_i[0][0] = 8;
    app_i[0][2] = 1;
    app_b[0] = 1ul;
    check("hsw fxc ps_3_0 Sm3Flow, b0 true", d9_sm3_flow_ps,
          (v9x_u32)(sizeof(d9_sm3_flow_ps) / sizeof(d9_sm3_flow_ps[0])));
    app_b[0] = 0ul;
    check("hsw fxc ps_3_0 Sm3Flow, b0 false", d9_sm3_flow_ps,
          (v9x_u32)(sizeof(d9_sm3_flow_ps) / sizeof(d9_sm3_flow_ps[0])));
    memset(app_i, 0, sizeof(app_i));
    memset(app_b, 0, sizeof(app_b));
    check("hsw fxc ps_3_0 Sm3Outputs", d9_sm3_outputs_ps,
          (v9x_u32)(sizeof(d9_sm3_outputs_ps) /
                    sizeof(d9_sm3_outputs_ps[0])));

    /* vPos and vFace (H5c): from the payload's subspan X/Y and g0.0's
     * back-facing bit, each shader for a front and a back primitive. */
    for (back_face = 0; back_face < 2; ++back_face) {
        CHECK_PS(back_face ? "hsw ps_3_0 vPos, back" : "hsw ps_3_0 vPos",
                 ps30_vpos);
        CHECK_PS(back_face ? "hsw ps_3_0 vFace through cmp and if, back"
                           : "hsw ps_3_0 vFace through cmp and if",
                 ps30_vface);
        CHECK_PS(back_face ? "hsw ps_3_0 vPos, vFace and an input, back"
                           : "hsw ps_3_0 vPos, vFace and an input",
                 ps30_vpos_vface);
        {
            /* fxc's ps_3_0 for V9XD9's Sm3VposVface, c0 the target's
             * size (test_vi_ps20.c's). */
            float kept[2];

            kept[0] = app_c[0][0];
            kept[1] = app_c[0][1];
            app_c[0][0] = 64.0f;
            app_c[0][1] = 64.0f;
            check(back_face ? "hsw fxc ps_3_0 Sm3VposVface, back"
                            : "hsw fxc ps_3_0 Sm3VposVface",
                  d9_sm3_vpos_ps,
                  (v9x_u32)(sizeof(d9_sm3_vpos_ps) /
                            sizeof(d9_sm3_vpos_ps[0])));
            app_c[0][0] = kept[0];
            app_c[0][1] = kept[1];
        }
    }
    back_face = 0;

    /* dsx/dsy, texldl, texldd and v#[aL] (H5d). */
    CHECK_PS("hsw ps_3_0 dsx and dsy", ps30_dsxy);
    cube_samplers = 0x2ul;
    CHECK_PS("hsw ps_3_0 texldl on 2D and a cube, sampler swizzle",
             ps30_texldl);
    cube_samplers = 0ul;
    CHECK_PS("hsw ps_3_0 texldd from dsx/dsy and from constants",
             ps30_texldd);
    volume_samplers = 0x1ul;
    CHECK_PS("hsw ps_3_0 texldl on a volume", ps30_texldl_volume);
    REFUSED("hsw ps_3_0 texldd on a volume", ps30_texldd_volume);
    volume_samplers = 0ul;
    REFUSED("hsw ps_3_0 texldd on a cube", ps30_texldd_cube);
    CHECK_PS("hsw ps_3_0 v#[aL] in loops, a rep between", ps30_rel);
    REFUSED("hsw ps_3_0 v#[aL] outside a loop", ps30_rel_outside);
    {
        /* fxc's ps_3_0 for V9XD9's Sm3LodDeriv: c0 the target's size, i0
         * the loop's count of four from 0 (test_vi_ps20.c's). */
        float kept = app_c[0][0];

        app_c[0][0] = 64.0f;
        app_i[0][0] = 4;
        app_i[0][2] = 1;
        check("hsw fxc ps_3_0 Sm3LodDeriv", d9_sm3_lod_ps,
              (v9x_u32)(sizeof(d9_sm3_lod_ps) / sizeof(d9_sm3_lod_ps[0])));
        app_c[0][0] = kept;
        memset(app_i, 0, sizeof(app_i));
    }
    CHECK_PS("V9XD9's hand ps_3_0 Sm3DerivVpos probe", d9_sm3_deriv_vpos_ps);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3DerivInput probe",
             d9_sm3_deriv_input_ps);

    /* c32-c223 and r12-r31 (H5e1): constants packed into the push
     * block's slots, temporaries into g42-g89 by live range. */
    CHECK_PS("hsw ps_3_0 c32-c223: def, m4x4 rows, in a rep, beside low",
             ps30_high_consts);
    CHECK_PS("hsw ps_3_0 thirty distinct high constants", ps30_many_consts);
    CHECK_PS("hsw ps_3_0 r11-r31 each from the last", ps30_high_temps);
    CHECK_PS("hsw ps_3_0 twelve temporaries live at once", ps30_twelve_live);
    REFUSED("hsw ps_3_0 thirteen temporaries live at once (H5e1)",
            ps30_thirteen_live);
    CHECK_PS("hsw ps_3_0 a temporary first written in a loop",
             ps30_alloc_loop);
    CHECK_PS("hsw ps_3_0 a temporary first written in a divergent if",
             ps30_alloc_branch);
    CHECK_PS("hsw ps_3_0 a temporary first written in part",
             ps30_alloc_partial);
    CHECK_PS("hsw ps_3_0 a subroutine reading a temporary not yet written",
             ps30_alloc_call);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Temps: r11-r31", d9_sm3_temps_ps);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Constants smallest: mov oC0, c40",
             d9_sm3_c40_ps);
    /* Sm3Limits: 24 dynamic ifs deep and 4 loops of 13 (28561 turns). */
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 24 nested ifs, true",
             d9_sm3_nest24_ps);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 24 nested ifs, last false",
             d9_sm3_nest24_false_ps);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 4 nested loops of 13",
             d9_sm3_loop4_ps);
    /* Constants past the push block's slots, pulled (H5e2). */
    CHECK_PS("hsw ps_3_0 pulled constants across a send, an if, a rep",
             ps30_pull_flow);
    CHECK_PS("hsw ps_3_0 inputs kept, copied over, read from another slot; "
             "a swizzled read of the destination", ps30_keep_inputs);
    /* fxc's Sm3Constants: every fifth of c0-c220, and c223. */
    CHECK_PS("hsw fxc ps_3_0 Sm3Constants", d9_sm3_constants_ps);
    {
        /* fxc's Sm3Long (about 234 slots, every one of c0-c223) and
         * V9XD9's generated 512-slot program, its c1-c223 as the row sets
         * them; looser, as the Oland's test holds them. */
        static v9x_u32 long512[D9_SM3_LONG512_DWORDS];
        static float kept[224][4];
        v9x_u32 count = d9_sm3_long512(long512);
        v9x_u32 n;

        tolerance = 1.0e-3f;
        check("hsw fxc ps_3_0 Sm3Long: c0-c223, 234 slots", d9_sm3_long_ps,
              (v9x_u32)(sizeof(d9_sm3_long_ps) / sizeof(d9_sm3_long_ps[0])));
        memcpy(kept, app_c, sizeof(kept));
        for (n = 1ul; n < 224ul; ++n) {
            d9_sm3_long512_constant(n, app_c[n]);
        }
        printf("INFO hsw_ps20: fxc's Sm3Long lowers to %lu dwords\n",
               (unsigned long)largest);
        /* In the HAL's kernel area since H5e3 (46,484 dwords at H5e2, past
         * it): check() builds into PROGRAM_DWORDS. */
        check("hsw V9XD9's generated ps_3_0 Sm3Long: 512 slots", long512,
              count);
        printf("INFO hsw_ps20: Sm3Long's 512 slots lower to %lu dwords "
               "(the kernel area holds %lu)\n", (unsigned long)largest,
               (unsigned long)PROGRAM_DWORDS);
        memcpy(app_c, kept, sizeof(kept));
        tolerance = TOLERANCE;
    }

    /* The vertex shaders are the card rows'; nothing here runs them. */
    (void)d9_sm3_outputs_vs;
    (void)d9_sm3_flow_vs;
    (void)d9_sm3_vpos_vs;
    (void)d9_sm3_lod_vs;
    (void)d9_sm3_constants_vs;
    (void)d9_sm3_long_vs;
    (void)d9_sm3_long512_want;

    /* H3b: pixel shaders 1.2-1.4, held to +-8, with Gen3's stage setups.
     * A stage not a cube is a volume for a three-coordinate lookup. */
    lookup_by_count = 1;
    CHECK_PS("hsw ps_1_4 arithmetic", ps14_arithmetic);
    CHECK_PS("hsw ps_1_4 texture", ps14_texture);
    stages.bump[1][0] = 0.5f;
    stages.bump[1][1] = 0.25f;
    stages.bump[1][2] = -0.5f;
    stages.bump[1][3] = 1.0f;
    CHECK_PS("hsw ps_1_4 bem", ps14_bem);
    CHECK_PS("hsw ps_1_4 hold", ps14_hold);
    CHECK_PS("hsw ps_1_4 co-issued pair", ps14_coissue);
    CHECK_PS("hsw ps_1_4 _dz and texdepth over 0", ps14_zero);
    stages.cube = 0x4ul;
    cube_samplers = stages.cube;
    CHECK_PS("hsw ps_1_4 cube, texkill, texdepth", ps14_depth);
    memset(&stages, 0, sizeof(stages));
    cube_samplers = 0ul;
    CHECK_PS("hsw ps_1_3 texreg2ar, gb, rgb", ps13_reg2);
    CHECK_PS("hsw ps_1_2 texm3x2tex, texkill", ps12_m3x2);
    CHECK_PS("hsw ps_1_3 texm3x2depth", ps13_depth);
    CHECK_PS("hsw ps_1_2 texdp3, texdp3tex, cmp pair", ps12_dp3);
    CHECK_PS("hsw ps_1_2 texm3x3, dp4", ps12_m3x3);
    CHECK_PS("hsw ps_1_2 texcoord, arithmetic into t", ps12_texreg_arith);
    CHECK_PS11("hsw ps_1_1 mov", ps10_mov);
    CHECK_PS("hsw ps_1_1 texreg2ar, gb", ps11_reg2);
    CHECK_PS11("hsw ps_1_1 texm3x2tex, texkill", ps12_m3x2);
    CHECK_PS11("hsw ps_1_1 texcoord, arithmetic into t", ps12_texreg_arith);
    stages.bump[1][0] = 0.5f;
    stages.bump[1][1] = 0.25f;
    stages.bump[1][2] = -0.5f;
    stages.bump[1][3] = 1.0f;
    stages.bump[2][0] = -0.25f;
    stages.bump[2][1] = 0.75f;
    stages.bump[2][2] = 0.5f;
    stages.bump[2][3] = 0.125f;
    stages.luminance[1][0] = 0.5f;
    stages.luminance[1][1] = 0.25f;
    stages.projected = 0x2ul;
    CHECK_PS("hsw ps_1_2 texbeml projected, texbem", ps12_bem);
    CHECK_PS11("hsw ps_1_1 texbeml projected, texbem", ps12_bem);
    memset(&stages, 0, sizeof(stages));
    stages.cube = 0x8ul;
    cube_samplers = stages.cube;
    CHECK_PS("hsw ps_1_2 texm3x3tex", ps12_m3x3tex);
    CHECK_PS("hsw ps_1_2 texm3x3spec", ps12_m3x3spec);
    CHECK_PS("hsw ps_1_2 texm3x3vspec", ps12_m3x3vspec);
    CHECK_PS11("hsw ps_1_1 texm3x3tex", ps12_m3x3tex);
    CHECK_PS11("hsw ps_1_1 texm3x3spec", ps12_m3x3spec);
    CHECK_PS11("hsw ps_1_1 texm3x3vspec", ps12_m3x3vspec);
    memset(&stages, 0, sizeof(stages));
    cube_samplers = 0ul;
    CHECK_PS("hsw ps_1_2 texm3x3tex on a volume", ps12_m3x3tex);
    stages.cube = 0x2ul;
    REFUSED("hsw ps_1_2 texbem on a cube stage", ps12_bem_cube);
    memset(&stages, 0, sizeof(stages));
    lookup_by_count = 0;

    if (failures == 0u) {
        puts("PASS: Haswell pixel shader 2.0 kernels");
        printf("INFO hsw_ps20: the largest kernel %lu bytes (%s), a PS kernel "
               "slot holds 3968\n", (unsigned long)(4ul * largest),
               largest_name);
    }
    return failures;
}
