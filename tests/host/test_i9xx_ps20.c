/*
 * The Gen3 pixel shader 2.0 programs (src\chipsets\intel\i9xx_ps20.c),
 * step G2 of docs\plans\gen3-ps20-pixel-shaders.md: each shader parsed by
 * the shared parser, lowered, run in the host model of the fragment
 * program (i9xx_fs_sim.c) on eight pixels and held to the shared
 * reference interpreter (d3d_shader9_ref.c): oC0 within a float
 * tolerance, and the same pixels killed. The texture is one smooth
 * function of the coordinates, shared by both sides; it ignores the level
 * of detail, which the model does not compute.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "i9xx_fs_sim.h"
#include "velocity9x/i9xx_fs.h"
#include "velocity9x/i9xx_ps20.h"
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
#define NEG  1u
#define SAT  1u

/* Some float bits. */
#define F0_25 0x3e800000ul
#define F0_5  0x3f000000ul
#define F1    0x3f800000ul
#define F2    0x40000000ul
#define FM1   0xbf800000ul
#define FM0_5 0xbf000000ul

#define PROGRAM_DWORDS 1024ul
#define TOLERANCE      2.0e-4f
#define PIXELS         8ul

static V9X_SM_INST parsed[256];
static float app_c[32][4];
/* The texture stages a 1.x program reads (G3b): cube and projected
 * stages, bump matrices and luminance; and PixelShader1xMaxValue. */
static V9X_SM_STAGES stages;
#define MAX1X 8.0f

/* Pixel p's value for attribute a (0, 1 colours; 2 + k set k), channel
 * c: planes over the pixels, colours inside [0, 1], coordinates beside
 * zero on both sides so rsq, log and texkill see signs. */
static float attribute(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    float x = (float)p;

    if (a < 2ul) {
        return 0.1f + 0.1f * x * 0.5f + 0.15f * (float)c + 0.05f * (float)a;
    }
    return -0.6f + 0.17f * x + 0.23f * (float)c - 0.11f * (float)(a - 2ul);
}

/* Sampler s's texel: each sampler its own, so a unit that reads the wrong
 * sampler shows (G3's remap). */
static void texel(v9x_u32 s, const float coord[4], float rgba[4])
{
    rgba[0] = 0.5f + 0.25f * coord[0] + 0.03f * (float)s;
    rgba[1] = 0.25f + 0.5f * coord[1] - 0.125f * coord[0];
    rgba[2] = 0.75f - 0.25f * coord[0] * coord[1];
    /* Not z: a 1.x 2D lookup reaches the interpreter with z zeroed and
     * the hardware with z as computed, which a 2D sampler ignores. */
    rgba[3] = 0.6f + 0.1f * coord[1];
}

/* What the state adds to a program (step 6 of docs\plans\gen3-vertex-
 * buffers.md): samplers with no texture, which read (0, 0, 0, 1), and
 * vertex fog. */
static v9x_u32 unbound;
static v9x_u32 fog_on;
static const float fog_rgb[3] = { 0.2f, 0.7f, 0.45f };

/* The lowering's unit for each D3D sampler, from the last build. */
static struct v9x_i9xx_ps20_info last_info;

static void interpreter_sample(void *user, const V9X_SM_TEXREQ *req,
                               float rgba[4])
{
    (void)user;
    if ((unbound & (1ul << req->sampler)) != 0ul) {
        rgba[0] = 0.0f;
        rgba[1] = 0.0f;
        rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    texel(req->sampler, req->coord, rgba);
}

static void model_sample(void *user, v9x_u32 unit, v9x_u32 type,
                         v9x_u32 opcode, const float coord[4],
                         float rgba[4])
{
    (void)user;
    (void)type;
    (void)opcode;
    texel(unit < V9X_I9XX_PS20_UNITS ? last_info.unit_sampler[unit] : 99ul,
          coord, rgba);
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

/* Lower, run on PIXELS pixels in the model and the interpreter, compare. */
static void check_variant(const char *name, const v9x_u32 *tokens,
                          v9x_u32 count)
{
    static v9x_u32 words[PROGRAM_DWORDS];
    static v9x_u32 block[V9X_I9XX_PS20_CONSTANTS * 4u];
    struct v9x_i9xx_ps20_desc desc;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 0ul;
    v9x_u32 quad;
    v9x_status status;
    int bad = 0;

    if (!parse(name, tokens, count, &program)) {
        return;
    }
    memset(&desc, 0, sizeof(desc));
    desc.cube = stages.cube;
    desc.projected = stages.projected;
    desc.max1x = MAX1X;
    desc.unbound = unbound;
    desc.fog = fog_on;
    status = v9x_i9xx_ps20_build(words, PROGRAM_DWORDS, &program, &desc,
                                 &used, &last_info);
    if (status != V9X_STATUS_OK || used == 0ul) {
        printf("FAIL %s: does not lower (status %u)\n", name,
               (unsigned int)status);
        ++failures;
        return;
    }
    v9x_i9xx_ps20_constants(&program, (const float (*)[4])app_c, &stages,
                            MAX1X, block);

    for (quad = 0ul; quad < PIXELS / V9X_SM_LANES; ++quad) {
        V9X_SM_QUAD in;
        V9X_SM_RESULT out;
        V9X_SM_CONSTANTS constants;
        v9x_u32 lane;

        memset(&in, 0, sizeof(in));
        memset(&out, 0, sizeof(out));
        memset(&constants, 0, sizeof(constants));
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            v9x_u32 p = quad * V9X_SM_LANES + lane;
            v9x_u32 a;
            v9x_u32 c;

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
        constants.stages = &stages;
        constants.ps1x_max = MAX1X;
        if (v9x_sm_run(&program, &constants, &in, interpreter_sample, 0,
                       &out) != V9X_SM_OK) {
            printf("FAIL %s: the interpreter does not run it\n", name);
            ++failures;
            return;
        }
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            struct v9x_i9xx_fs_sim sim;
            v9x_u32 k;
            v9x_u32 c;
            int killed = (out.killed & (1ul << lane)) != 0ul;

            memset(&sim, 0, sizeof(sim));
            for (c = 0ul; c < 4ul; ++c) {
                for (k = 0ul; k < 8ul; ++k) {
                    sim.t[k][c] = in.t[lane][k][c];
                }
                sim.t[8][c] = in.v[lane][0][c];
                sim.t[9][c] = in.v[lane][1][c];
            }
            for (k = 0ul; k < 32ul; ++k) {
                for (c = 0ul; c < 4ul; ++c) {
                    memcpy(&sim.c[k][c], &block[4ul * k + c], 4u);
                }
            }
            if (fog_on != 0ul) {
                float f = 0.1f + 0.1f * (float)(quad * V9X_SM_LANES + lane);

                CHECK(last_info.fog_set < 8ul &&
                      last_info.fog_constant < 32ul);
                sim.t[last_info.fog_set][0] = f;
                for (c = 0ul; c < 3ul; ++c) {
                    sim.c[last_info.fog_constant][c] = fog_rgb[c];
                }
                /* The rule: the result held to [0, 1], then its colour
                 * alone between the fog's and itself. */
                for (c = 0ul; c < 4ul; ++c) {
                    float value = out.oc[lane][0][c];

                    value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
                    out.oc[lane][0][c] = c == 3ul ? value :
                        (value - fog_rgb[c]) * f + fog_rgb[c];
                }
            }
            sim.sample = model_sample;
            v9x_i9xx_fs_sim_reset(&sim);
            if (!v9x_i9xx_fs_sim_run(&sim, words, used)) {
                printf("FAIL %s: the model stopped at dword %lu\n", name,
                       (unsigned long)sim.error_at);
                bad = 1;
                break;
            }
            if (sim.killed != killed) {
                printf("FAIL %s: pixel %lu killed %d, interpreter %d\n",
                       name, (unsigned long)(quad * 4ul + lane),
                       sim.killed, killed);
                bad = 1;
                continue;
            }
            if (killed) {
                continue;
            }
            /* oDepth: every OD channel the depth, which channel the
             * hardware reads being unknown. Not with samplers unbound:
             * their (0, 0, 0) makes texm3x2depth's divisor 0, where the
             * lowering does not give the reference's 1 (i9xx_ps20.c). */
            for (c = 0ul; c < 4ul && unbound == 0ul &&
                          (out.depth_written & (1ul << lane)) != 0ul; ++c) {
                if (!near_value(sim.od[c], out.depth[lane])) {
                    printf("FAIL %s: pixel %lu depth channel %lu %g, "
                           "interpreter %g\n", name,
                           (unsigned long)(quad * 4ul + lane),
                           (unsigned long)c, (double)sim.od[c],
                           (double)out.depth[lane]);
                    bad = 1;
                }
            }
            for (c = 0ul; c < 4ul; ++c) {
                if (!near_value(sim.oc[c], out.oc[lane][0][c])) {
                    printf("FAIL %s: pixel %lu channel %lu %g, "
                           "interpreter %g\n", name,
                           (unsigned long)(quad * 4ul + lane),
                           (unsigned long)c, (double)sim.oc[c],
                           (double)out.oc[lane][0][c]);
                    bad = 1;
                }
            }
        }
        if (bad) {
            break;
        }
    }
    if (bad) {
        ++failures;
    }
}

/* Each shader as it is, fogged, and with samplers unbound: every one, and
 * each half of them. */
static void check(const char *name, const v9x_u32 *tokens, v9x_u32 count)
{
    static const v9x_u32 without[4] = { 0ul, 0xfffful, 0x5555ul, 0xaaaaul };
    v9x_u32 n;

    for (n = 8ul; n-- != 0ul; ) {       /* last as it is */
        unsigned int before = failures;

        unbound = without[n >> 1];
        fog_on = n & 1ul;
        check_variant(name, tokens, count);
        if (failures != before) {
            printf("  with unbound %04lx, fog %lu\n", (unsigned long)unbound,
                   (unsigned long)fog_on);
        }
    }
    unbound = 0ul;
    fog_on = 0ul;
}

static void refused(const char *name, const v9x_u32 *tokens, v9x_u32 count)
{
    static v9x_u32 words[PROGRAM_DWORDS];
    struct v9x_i9xx_ps20_desc desc;
    struct v9x_i9xx_ps20_info info;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 1ul;

    if (!parse(name, tokens, count, &program)) {
        return;
    }
    memset(&desc, 0, sizeof(desc));
    desc.cube = stages.cube;
    desc.projected = stages.projected;
    desc.max1x = MAX1X;
    desc.unbound = unbound;
    desc.fog = fog_on;
    if (v9x_i9xx_ps20_build(words, PROGRAM_DWORDS, &program, &desc,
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

/* ---- The shaders --------------------------------------------------- */

/* mov add sub mul mad: swizzles, negates, masks, _sat, a def beside an
 * application constant, and a mad reading three constants (two moved
 * to R12 and R13). */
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

/* Lookups: texld from t0, a dependent texld from r0 (a second phase),
 * one through a swizzled address, a masked and saturated result, texldp
 * and texldb. */
static const v9x_u32 ps_texture[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_2D(0), DCL_2D(3),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 0, XYZW, 0),
    INS(66, 3), DST(R, 1, 15, 0), SRC(R, 0, XYZW, 0), SRC(S, 3, XYZW, 0),
    INS(66, 3), DST(R, 2, 3, SAT), SRC(T, 1, YXWZ, 0), SRC(S, 0, XYZW, 0),
    INS(66 | 0x10000ul, 3), DST(R, 3, 15, 0), SRC(T, 1, XYZW, 0),
        SRC(S, 3, XYZW, 0),
    INS(66 | 0x20000ul, 3), DST(R, 4, 15, 0), SRC(T, 0, XYZW, 0),
        SRC(S, 0, XYZW, 0),
    INS(2, 3), DST(R, 5, 15, 0), SRC(R, 1, XYZW, 0), SRC(R, 2, XYZW, 0),
    INS(4, 4), DST(R, 5, 15, 0), SRC(R, 3, XYZW, 0), SRC(R, 4, XYZW, 0),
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
 * read zero. */
static const v9x_u32 ps_partial[] = {
    VER20,
    DCL_V(1),
    INS(1, 2), DST(R, 9, 5, 0), SRC(V, 1, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 9, XYZW, 0),
    END
};

/* G3: the expansions. lrp, pow (|x|^y), nrm, crs (into .xyz). */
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

/* sincos with Direct3D's D3DSINCOSCONST1 and 2 in c10 and c11, on x and
 * y apart and together: a series, so held to 2e-3, not 2e-4. */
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

/* The matrix macros, rows from c20 on (the application's). */
static const v9x_u32 ps_matrix[] = {
    VER20,
    DCL_T(0), DCL_T(1),
    INS(20, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(C, 20, XYZW, 0),
    INS(21, 3), DST(R, 1, 7, 0), SRC(T, 1, XYZW, 0), SRC(C, 21, XYZW, 0),
    INS(22, 3), DST(R, 2, 15, 0), SRC(T, 1, YXWZ, 0), SRC(C, 22, XYZW, 0),
    INS(23, 3), DST(R, 3, 7, 0), SRC(R, 0, XYZW, 0), SRC(C, 24, XYZW, 0),
    INS(24, 3), DST(R, 4, 3, 0), SRC(R, 2, XYZW, 0), SRC(C, 26, XYZW, 0),
    INS(1, 2), DST(R, 1, 8, 0), SRC(R, 4, XXXX, 0),
    INS(1, 2), DST(R, 3, 8, 0), SRC(R, 4, YYYY, 0),
    INS(2, 3), DST(R, 5, 15, 0), SRC(R, 0, XYZW, 0), SRC(R, 1, XYZW, 0),
    INS(4, 4), DST(R, 5, 15, 0), SRC(R, 2, XYZW, 0), SRC(R, 3, XYZW, 0),
        SRC(R, 5, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 5, XYZW, 0),
    END
};

/* oDepth from a computed value, saturated. */
static const v9x_u32 ps_depth[] = {
    VER20,
    DCL_T(0), DCL_V(0),
    INS(2, 3), DST(OD, 0, 15, SAT), SRC(T, 0, ZZZZ, 0), SRC(V, 0, YYYY, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

/* Samplers s3, s9 and s15, onto three of Gen3's eight units. */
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

/* Nine samplers: more than Gen3's eight units. */
static const v9x_u32 ps_nine_samplers[] = {
    VER20,
    DCL_T(0), DCL_2D(0), DCL_2D(1), DCL_2D(2), DCL_2D(3), DCL_2D(4),
    DCL_2D(5), DCL_2D(6), DCL_2D(7), DCL_2D(8),
    INS(66, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(S, 8, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* 32 lrps: 64 of ps_2_0's slots, but 2 each here too, and the mov: 65
 * of the fragment program's 64. */
#define LRP_R0 INS(18, 4), DST(R, 0, 15, 0), SRC(T, 0, XXXX, 0), \
    SRC(R, 0, XYZW, 0), SRC(V, 0, XYZW, 0)
#define LRP_X4 LRP_R0, LRP_R0, LRP_R0, LRP_R0
static const v9x_u32 ps_too_long[] = {
    VER20,
    DCL_T(0), DCL_V(0),
    INS(1, 2), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0),
    LRP_X4, LRP_X4, LRP_X4, LRP_X4, LRP_X4, LRP_X4, LRP_X4, LRP_X4,
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* ---- Pixel shaders 1.2-1.4 (G3b), test_vi_ps20.c's 1.x set -------- */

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

/* A stage bound to a volume: tex reads it by three coordinates, so its
 * sampler is VOLUME and nothing is divided by w; texbem, which has two, is
 * refused. */
static const v9x_u32 ps12_tex[] = {
    VER12,
    OP1(66), DST(T, 0, 15, 0),
    OP1(1), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0),
    END
};

static void test_volume_stage(void)
{
    static v9x_u32 words[PROGRAM_DWORDS];
    struct v9x_i9xx_ps20_desc desc;
    struct v9x_i9xx_ps20_info info;
    V9X_SM_PROGRAM program;
    v9x_u32 used = 0ul;
    v9x_u32 at;
    v9x_u32 volume = 0ul;
    v9x_u32 lookups = 0ul;

    if (!parse("ps_1_2 tex", ps12_tex,
               (v9x_u32)(sizeof(ps12_tex) / sizeof(ps12_tex[0])),
               &program)) {
        return;
    }
    memset(&desc, 0, sizeof(desc));
    desc.max1x = MAX1X;
    desc.projected = 1ul;
    desc.volume = 1ul;
    CHECK(v9x_i9xx_ps20_build(words, PROGRAM_DWORDS, &program, &desc, &used,
                              &info) == V9X_STATUS_OK);
    for (at = 1ul; at + 2ul < used; at += 3ul) {
        if (words[at] == (V9X_I9XX_FS_D0_DCL |
                          (V9X_I9XX_FS_REG_TYPE_S << V9X_I9XX_FS_TYPE_SHIFT) |
                          V9X_I9XX_FS_D0_SAMPLE_VOLUME)) {
            ++volume;
        }
        if ((words[at] & 0x1f000000ul) == V9X_I9XX_T0_TEXLD) {
            ++lookups;
        }
    }
    CHECK(volume == 1ul && lookups == 1ul);

    if (!parse("ps_1_2 texbem", ps12_bem_cube,
               (v9x_u32)(sizeof(ps12_bem_cube) / sizeof(ps12_bem_cube[0])),
               &program)) {
        return;
    }
    desc.projected = 0ul;
    desc.volume = 2ul;
    CHECK(v9x_i9xx_ps20_build(words, PROGRAM_DWORDS, &program, &desc, &used,
                              &info) == V9X_STATUS_UNSUPPORTED);
}

/* All eight sets declared: no room for the fog factor. */
static const v9x_u32 ps_eight_sets[] = {
    VER20,
    DCL_T(0), DCL_T(1), DCL_T(2), DCL_T(3), DCL_T(4), DCL_T(5), DCL_T(6),
    DCL_T(7),
    INS(2, 3), DST(R, 0, 15, 0), SRC(T, 0, XYZW, 0), SRC(T, 7, XYZW, 0),
    INS(1, 2), DST(OC, 0, 15, 0), SRC(R, 0, XYZW, 0),
    END
};

/* 1.0, which stays on the 1.1 table. */
static const v9x_u32 ps10[] = {
    0xffff0100ul,
    OP1(1), DST(R, 0, 15, 0), SRC(V, 0, XYZW, 0),
    END
};

unsigned int v9x_run_i9xx_ps20_tests(void)
{
    v9x_u32 k;
    v9x_u32 c;

    failures = 0u;
    for (k = 0ul; k < 32ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            app_c[k][c] = 0.1f * (float)k - 0.3f * (float)c + 0.05f;
        }
    }
    CHECK_PS("ps_2_0 arithmetic, swizzles, three constants", ps_arith);
    CHECK_PS("ps_2_0 scalar and comparing instructions", ps_scalar);
    CHECK_PS("ps_2_0 texld, dependent, swizzled, masked, texldp, texldb",
             ps_texture);
    CHECK_PS("ps_2_0 texkill", ps_texkill);
    CHECK_PS("ps_2_0 texkill does not test w", ps_texkill_w);
    CHECK_PS("ps_2_0 a partial first write", ps_partial);
    CHECK_PS("ps_2_0 lrp, pow, nrm, crs", ps_lrp);
    tolerance = 2.0e-3f;
    CHECK_PS("ps_2_0 sincos (a series: 2e-3)", ps_sincos);
    tolerance = TOLERANCE;
    CHECK_PS("ps_2_0 m4x4, m4x3, m3x4, m3x3, m3x2", ps_matrix);
    CHECK_PS("ps_2_0 oDepth", ps_depth);
    CHECK_PS("ps_2_0 s3, s9, s15 on three units", ps_samplers);
    CHECK(last_info.units == 3ul);
    REFUSED("ps_2_0 nine samplers on eight units", ps_nine_samplers);
    REFUSED("ps_2_0 past 64 arithmetic instructions", ps_too_long);
    check_variant("ps_2_0 eight sets", ps_eight_sets,
                  (v9x_u32)(sizeof(ps_eight_sets) / sizeof(ps_eight_sets[0])));
    fog_on = 1ul;
    REFUSED("ps_2_0 fog with no set free", ps_eight_sets);
    fog_on = 0ul;
    REFUSED("ps_1_0", ps10);

    /* Pixel shaders 1.2-1.4 (G3b), held to +-8. */
    CHECK_PS("ps_1_4 arithmetic", ps14_arithmetic);
    CHECK_PS("ps_1_4 texture", ps14_texture);
    stages.bump[1][0] = 0.5f;
    stages.bump[1][1] = 0.25f;
    stages.bump[1][2] = -0.5f;
    stages.bump[1][3] = 1.0f;
    CHECK_PS("ps_1_4 bem", ps14_bem);
    CHECK_PS("ps_1_4 hold", ps14_hold);
    CHECK_PS("ps_1_4 co-issued pair", ps14_coissue);
    stages.cube = 0x4ul;
    CHECK_PS("ps_1_4 cube, texkill, texdepth", ps14_depth);
    memset(&stages, 0, sizeof(stages));
    CHECK_PS("ps_1_3 texreg2ar, gb, rgb", ps13_reg2);
    CHECK_PS("ps_1_2 texm3x2tex, texkill", ps12_m3x2);
    CHECK_PS("ps_1_3 texm3x2depth", ps13_depth);
    CHECK_PS("ps_1_2 texdp3, texdp3tex, cmp pair", ps12_dp3);
    CHECK_PS("ps_1_2 texm3x3, dp4", ps12_m3x3);
    CHECK_PS("ps_1_2 texcoord, arithmetic into t", ps12_texreg_arith);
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
    CHECK_PS("ps_1_2 texbeml projected, texbem", ps12_bem);
    memset(&stages, 0, sizeof(stages));
    stages.cube = 0x8ul;
    CHECK_PS("ps_1_2 texm3x3tex", ps12_m3x3tex);
    CHECK_PS("ps_1_2 texm3x3spec", ps12_m3x3spec);
    CHECK_PS("ps_1_2 texm3x3vspec", ps12_m3x3vspec);
    memset(&stages, 0, sizeof(stages));
    stages.cube = 0x2ul;
    REFUSED("ps_1_2 texbem on a cube stage", ps12_bem_cube);
    memset(&stages, 0, sizeof(stages));
    test_volume_stage();
    if (failures == 0u) {
        puts("PASS: Gen3 pixel shader 2.0 lowering");
    }
    return failures;
}
