/*
 * The GA102 pixel shader 3.0, 2.0 and 1.x programs (src\chipsets\nvidia\
 * ga102\ga102_ps20.c), each run a quad at a time in a host model of the
 * instructions the encoder emits (ga102_sh_sim.c) and held to the reference
 * interpreter (d3d_shader9_ref.c): oC0 and the depth within the case's
 * tolerance, the same pixels killed, and every lookup with the coordinates,
 * bias, level and gradients the interpreter gave its own, since the texels
 * are made of them. Each is also held to the chip's scheduling rules and to
 * its header.
 *
 * The shaders are test_vi_ps20.c's and test_ts_ps20.c's, the random ones
 * included, which call v9x_ga102_check_ps20. Here are those that are this
 * translator's own: its limits, and how long a program gets.
 *
 * What the model cannot show is the hardware disagreeing with Mesa.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_shader.h"
#include "ga102_ps20_check.h"
#include "ga102_sh_sim.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* d3d_ga102.c's V9X_D3D_GA102_WORDS_MAX. */
#define PROGRAM_WORDS 32768ul
/* 1 over w: a power of two, so that the division back is exact. */
#define WEIGHT     0.5f
#ifndef DEPTH_REG          /* test_gf108_ps20.c has its own */
#define DEPTH_REG  5ul
#endif

static v9x_u32 program_words[PROGRAM_WORDS];
static struct ga102_sim quad_sim[V9X_SM_LANES];

static v9x_u32 programs;
static v9x_u32 refused;
static v9x_u32 most_words;
static v9x_u32 most_registers;
#ifdef GF108_TIGHT
static v9x_u32 too_tight;
#endif

/* The case being run, for the model's sampler. */
static const struct v9x_ts_ps20_case *sampled_with;
static v9x_u32 sampled_kind[V9X_GA102_PS20_SAMPLERS];
static struct v9x_ga102_ps20_samplers sampled_needs;
/* The ways the program gives a level: 1 its own texld, 2 texldl, 4 texldd. */
static v9x_u32 sampled_ways;
static const char *sampler_wrong;
/* The case drawn flat. */
static v9x_u32 sampled_flat;

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int finite(float value)
{
    return (as_bits(value) & 0x7f800000ul) != 0x7f800000ul;
}

static int near_to(float got, float want, float tolerance)
{
    double limit = (double)tolerance;

    if (!finite(got) || !finite(want)) {
        return as_bits(got) == as_bits(want) || (got != got && want != want);
    }
    /* Absolute for small values, relative for large. */
    if (fabs((double)want) > 1.0) {
        limit *= fabs((double)want);
    }
    return fabs((double)got - (double)want) <= limit;
}

static float held(float value)
{
    return value > 0.0f ? (value < 1.0f ? value : 1.0f) : 0.0f;
}

/* A cube's direction taken as it comes, so a program that did not divide it
 * would be caught. */
static void sim_texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                      const float *coords, float rgba[4])
{
#ifdef V9X_GA102_AS_GF108
    v9x_u32 n = handle;     /* a texture's number, not a place in c0 */
#else
    v9x_u32 n = handle - sampled_needs.handle;
#endif
    v9x_u32 want;
    v9x_u32 way = lod == V9X_GA102_SH_LOD_LEVEL ? 2ul :
                  lod == GA102_SIM_LOD_GRADIENTS ? 4ul : 1ul;
    float bias = coords[3];

    if (n >= V9X_GA102_PS20_SAMPLERS) {
        sampler_wrong = "a handle that is not a sampler's";
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
        return;
    }
    want = sampled_kind[n] == 2ul ? V9X_GA102_SH_TEX_2D :
           sampled_kind[n] == 3ul ? V9X_GA102_SH_TEX_CUBE :
                                    V9X_GA102_SH_TEX_3D;
    /* 1.x: a texm3x3tex of a stage that is no cube is a volume's. */
    if (shape != want && !(sampled_kind[n] == 2ul &&
                           shape == V9X_GA102_SH_TEX_3D)) {
        sampler_wrong = "another shape than the sampler's";
    }
    if (lod == V9X_GA102_SH_LOD_ZERO || (sampled_ways & way) == 0ul) {
        sampler_wrong = "a level the program does not ask for";
    }
    /* What test_vi_ps20.c and test_ts_ps20.c make of gradients. */
    if (lod == GA102_SIM_LOD_GRADIENTS) {
        bias = 0.3f * coords[4] + 0.5f * coords[6] + 0.7f * coords[5] +
               1.1f * coords[7];
    }
    if ((sampled_with->unbound & (1ul << n)) != 0ul) {
        sampler_wrong = "a lookup of no texture";
    }
    sampled_with->texel(n, shape == V9X_GA102_SH_TEX_2D ? 2ul : 3ul, coords,
                        bias, rgba);
}

static int taken(const V9X_SM_PROGRAM *program)
{
    v9x_u32 i;

    if (program->major == 1ul && program->minor >= 1ul) {
        return 1;
    }
    if (program->pixel == 0ul ||
        (program->major != 2ul && program->major != 3ul) ||
        program->minor != 0ul) {
        return 0;
    }
#ifdef V9X_GA102_AS_GF108
    if (program->major == 3ul) {
        return 0;
    }
#endif
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
            inst->dst.file == V9X_SM_FILE_COLOROUT &&
            inst->dst.index != 0u) {
            return 0;
        }
    }
    return 1;
}

/* The header names each varying the program reads as perspective, and no
 * other; the position it reads; and whether it discards and writes a depth. */
static const char *header_wrong(const struct ga102_sim *sim, int kills,
                                int depth)
{
    v9x_u32 at;
    v9x_u32 code;

    if ((program_words[5] >> 28) !=
        (sim->in_read[0x70ul / 4ul] | (sim->in_read[0x74ul / 4ul] << 1) |
         (sim->in_read[0x78ul / 4ul] << 2) | 8ul)) {
        return "the header has the position wrong";
    }
    for (at = 0x80ul / 4ul; at < 0x130ul / 4ul; ++at) {
        code = (program_words[6ul + (at - 0x20ul) / 16ul] >>
                (((at - 0x20ul) % 16ul) * 2ul)) & 3ul;
        /* Read plainly 1 and flat 2; named perspective 2 and flat 1. */
        if (code != (sim->in_read[at] != 0ul ? 3ul - sim->in_read[at]
                                             : 0ul) ||
            (code == 1ul && (sampled_flat == 0ul || at >= 0xa0ul / 4ul))) {
            return "the header names other varyings";
        }
    }
    if (((program_words[0] >> 15) & 1ul) != (kills ? 1ul : 0ul)) {
        return "the header has the kill wrong";
    }
    if ((program_words[19] & 2ul) != (depth ? 2ul : 0ul)) {
        return "the header has the depth wrong";
    }
    return program_words[18] == 0xful ? 0 : "the header has no colour";
}

/* Varying a, in V9X_GA102_PS20_IN_* numbers. A 3.0 program's are in the quad
 * by the register its dcl gives them. */
static float input_of(const V9X_SM_PROGRAM *program, const V9X_SM_QUAD *quad,
                      const struct v9x_ts_ps20_case *with, v9x_u32 lane,
                      v9x_u32 a, v9x_u32 c)
{
    v9x_u32 usage = a < V9X_GA102_PS20_IN_TEXTURE ? 10ul : 5ul;
    v9x_u32 index = a < V9X_GA102_PS20_IN_TEXTURE ?
                    a : a - V9X_GA102_PS20_IN_TEXTURE;
    v9x_u32 i;

    if (a == V9X_GA102_PS20_IN_FOG) {
        return with->fog_factor[lane];
    }
    for (i = 0ul; program->major == 3ul && i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DCL &&
            inst->dst.file == V9X_SM_FILE_INPUT &&
            inst->imm[0] == usage && inst->imm[1] == index) {
            return quad->v[lane][inst->dst.index][c];
        }
    }
    return a < V9X_GA102_PS20_IN_TEXTURE ? quad->v[lane][index][c] :
                                           quad->t[lane][index][c];
}

static void load_lane(struct ga102_sim *sim, const V9X_SM_PROGRAM *program,
                      const V9X_SM_QUAD *quad,
                      const struct v9x_ts_ps20_case *with,
                      const v9x_u32 *constants, v9x_u32 lane)
{
    v9x_u32 a;
    v9x_u32 c;

    memset(sim, 0xcc, sizeof(*sim));    /* registers start as garbage */
    sim->killed = 0;
    memset(sim->pred, 0x55, sizeof(sim->pred));
    memset(sim->in_read, 0, sizeof(sim->in_read));
    memcpy(sim->c, constants, sampled_needs.words * 4ul);
    sim->in[0x70ul / 4ul] = as_bits(quad->pos[lane][0] + 0.5f);
    sim->in[0x74ul / 4ul] = as_bits(quad->pos[lane][1] + 0.5f);
    sim->in[0x7cul / 4ul] = as_bits(WEIGHT);
    sim->in[0x3fcul / 4ul] = quad->face > 0.0f ? 0xfffffffful : 0ul;
    for (a = 0ul; a < V9X_GA102_PS20_INPUTS; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            sim->in[V9X_GA102_ATTR_GENERIC(a) / 4ul + c] = as_bits(
                input_of(program, quad, with, lane, a, c) *
                (sampled_flat != 0ul && a < V9X_GA102_PS20_IN_TEXTURE
                     ? 1.0f : WEIGHT));
        }
    }
}

static unsigned int check_lane(const char *name, const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with,
                               v9x_u32 lane)
{
    const struct ga102_sim *sim = &quad_sim[lane];
    v9x_u32 c;
    float want;

    if (sim->in_read[0x3fcul / 4ul] == 1ul) {
        printf("FAIL ga102_ps20 %s: the face interpolated\n", name);
        return 1u;
    }
    if ((sim->killed != 0) != (((result->killed >> lane) & 1ul) != 0ul)) {
        printf("FAIL ga102_ps20 %s: pixel %lu killed %d\n", name,
               (unsigned long)lane, sim->killed);
        return 1u;
    }
    if (sim->killed) {
        return 0u;
    }
    if (((result->depth_written >> lane) & 1ul) != 0ul &&
        !near_to(ga102_sim_reg(sim, DEPTH_REG), held(result->depth[lane]),
                 with->tolerance)) {
        printf("FAIL ga102_ps20 %s: pixel %lu depth %g, interpreter %g\n",
               name, (unsigned long)lane,
               (double)ga102_sim_reg(sim, DEPTH_REG),
               (double)result->depth[lane]);
        return 1u;
    }
    for (c = 0ul; c < 4ul; ++c) {
        want = result->oc[lane][0][c];
        if (with->fog != 0ul) {
            want = held(want);
            if (c < 3ul) {
                want = (want - with->fog_rgb[c]) * with->fog_factor[lane] +
                       with->fog_rgb[c];
            }
        }
        if (!near_to(ga102_sim_reg(sim, c), want, with->tolerance)) {
            printf("FAIL ga102_ps20 %s: pixel %lu channel %lu: program %g, "
                   "interpreter %g\n", name, (unsigned long)lane,
                   (unsigned long)c, (double)ga102_sim_reg(sim, c),
                   (double)want);
            return 1u;
        }
    }
    return 0u;
}

unsigned int v9x_ga102_check_ps20(const char *name,
                                  const V9X_SM_PROGRAM *program,
                                  const V9X_SM_CONSTANTS *constants,
                                  const V9X_SM_QUAD *quad,
                                  const V9X_SM_RESULT *result,
                                  const struct v9x_ts_ps20_case *with)
{
    static v9x_u32 table[V9X_GA102_PS20_C_MOST];
    struct v9x_ga102_ps20_desc desc;
    struct v9x_ga102_program built;
    const char *wrong;
    v9x_status status;
    v9x_u32 hazard;
    v9x_u32 lane;
    v9x_u32 i;
    int kills = 0;
    int depth = 0;

    desc.unbound = with->unbound;
    desc.fog = with->fog;
    desc.cube = constants->stages != 0 ? constants->stages->cube : 0ul;
    desc.projected = constants->stages != 0 ? constants->stages->projected
                                            : 0ul;
    desc.max1x = as_bits(constants->ps1x_max);
    sampled_flat = programs & 1ul;
    desc.flat = sampled_flat;
    status = v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, program,
                                  &desc, &built);
    if (!taken(program)) {
        ++refused;
        if (status != V9X_STATUS_UNSUPPORTED) {
            printf("FAIL ga102_ps20 %s: status %lu, not refused\n", name,
                   (unsigned long)status);
            return 1u;
        }
        return 0u;
    }
#ifdef GF108_TIGHT
    if (status == V9X_STATUS_INVALID_ARGUMENT) {
        ++too_tight;
        return 0u;
    }
#endif
    if (status != V9X_STATUS_OK) {
        printf("FAIL ga102_ps20 %s: does not translate (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }
    ++programs;
    if (built.words > most_words) {
        most_words = built.words;
    }
    if (built.registers > most_registers) {
        most_registers = built.registers;
    }
    hazard = ga102_sh_hazard(program_words + V9X_GA102_SPH_WORDS,
                             built.words - V9X_GA102_SPH_WORDS);
    if (hazard != 0ul) {
        printf("FAIL ga102_ps20 %s: instruction %lu runs too early\n", name,
               (unsigned long)(hazard - 1ul));
        return 1u;
    }

    v9x_ga102_ps20_scan(program, &sampled_needs);
    v9x_ga102_ps20_constants(program, &sampled_needs, constants->c,
                             constants->c_count, constants->stages,
                             constants->i, constants->b, table);
    for (i = 0ul; i < 3ul && with->fog != 0ul; ++i) {
        table[sampled_needs.fog + i] = as_bits(with->fog_rgb[i]);
    }
    sampled_ways = 0ul;
    for (i = 0ul; i < V9X_GA102_PS20_SAMPLERS; ++i) {
        sampled_kind[i] = program->major == 1ul &&
                          (desc.cube & (1ul << i)) != 0ul ? 3ul : 2ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DCL &&
            inst->dst.file == V9X_SM_FILE_SAMPLER) {
            sampled_kind[inst->dst.index] = inst->imm[2];
        }
        sampled_ways |= inst->op == V9X_SM_OP_TEXLDL ? 2ul :
                        inst->op == V9X_SM_OP_TEXLDD ? 4ul :
                        inst->op == V9X_SM_OP_TEX ||
                                program->major == 1ul ? 1ul : 0ul;
        kills = kills || inst->op == V9X_SM_OP_TEXKILL;
        depth = depth || inst->op == V9X_SM_OP_TEXDEPTH ||
                inst->op == V9X_SM_OP_TEXM3X2DEPTH ||
                ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
                 inst->dst.file == V9X_SM_FILE_DEPTHOUT);
    }
    sampled_with = with;
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        load_lane(&quad_sim[lane], program, quad, with, table, lane);
    }
    sampler_wrong = 0;
    if (!ga102_sim_run_quad(quad_sim, program_words + V9X_GA102_SPH_WORDS,
                            built.words - V9X_GA102_SPH_WORDS, sim_texel)) {
        printf("FAIL ga102_ps20 %s: the model stopped at instruction %lu "
               "(%s)\n", name, (unsigned long)quad_sim[0].error_at,
               quad_sim[0].error);
        return 1u;
    }
    wrong = sampler_wrong != 0 ? sampler_wrong :
                                 header_wrong(&quad_sim[0], kills, depth);
    if (wrong != 0) {
        printf("FAIL ga102_ps20 %s: %s\n", name, wrong);
        return 1u;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if (check_lane(name, result, with, lane) != 0u) {
            return 1u;
        }
    }
    return 0u;
}

/* ---- This translator's own. ---- */

#define PS_2_0      0xffff0200ul
#define END         0x0000fffful
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define FILE_BITS(file) ((((v9x_u32)(file) & 7ul) << 28) | \
                         (((v9x_u32)(file) >> 3) << 11))
#define DST(file, n, mask) (0x80000000ul | FILE_BITS(file) | \
                            ((v9x_u32)(mask) << 16) | (v9x_u32)(n))
#define SRC(file, n, swizzle) (0x80000000ul | FILE_BITS(file) | \
                               ((v9x_u32)(swizzle) << 16) | (v9x_u32)(n))
#define XYZW        0xe4ul

static v9x_u32 token[1024];
static v9x_u32 used;
static V9X_SM_INST parsed[256];

static void put(v9x_u32 value)
{
    token[used++] = value;
}

static int parse(V9X_SM_PROGRAM *program)
{
    v9x_u32 where;

    memset(program, 0, sizeof(*program));
    program->inst = parsed;
    program->room = sizeof(parsed) / sizeof(parsed[0]);
    return v9x_sm_parse(token, used, program, &where) == V9X_SM_OK;
}

static void declare(v9x_u32 samplers, v9x_u32 kind)
{
    v9x_u32 i;

    used = 0ul;
    put(PS_2_0);
    for (i = 0ul; i < 8ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul);
        put(DST(V9X_SM_FILE_TEXTURE, i, 15ul));
    }
    for (i = 0ul; i < samplers; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul | (kind << 27));
        put(DST(V9X_SM_FILE_SAMPLER, i, 15ul));
    }
}

#ifdef V9X_GA102_AS_GF108
/*
 * Three temporaries that change places: each a constant, a sum or a lookup by
 * another, over what it was; the colour from one of them, swizzled, while the
 * others are still wanted; and last a depth. Random, and held to the same
 * sums done here.
 */
#define MIXED_PROGRAMS 4000ul
#define MIXED_TEMPS    3ul
#define MIXED_STEPS    14ul
static v9x_u32 mixed_state = 0x2f6e2b1ul;

static v9x_u32 mixed_pick(v9x_u32 below)
{
    mixed_state = (mixed_state * 1103515245ul + 12345ul) & 0xfffffffful;
    return ((mixed_state >> 16) & 0x7ffful) % below;
}

static void mixed_texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                        const float *coords, float rgba[4])
{
    v9x_u32 c;

    (void)handle;
    (void)shape;
    (void)lod;
    for (c = 0ul; c < 4ul; ++c) {
        rgba[c] = coords[0] * 0.5f - coords[1] * 0.25f + (float)c * 0.375f;
    }
}

static void mixed(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 0ul, 0ul, 0ul,
                                                     0ul };
    static struct ga102_sim sim;
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    v9x_status status;
    float temp[MIXED_TEMPS][4];
    float next[4];
    float colour[4];
    v9x_u32 tried;
    v9x_u32 fits = 0ul;
    v9x_u32 wrong = 0ul;
    v9x_u32 step;
    v9x_u32 to;
    v9x_u32 from;
    v9x_u32 other;
    v9x_u32 swizzle;
    v9x_u32 drawn;
    v9x_u32 c;

    for (tried = 0ul; tried < MIXED_PROGRAMS; ++tried) {
        declare(1ul, 2ul);
        memset(&sim, 0xcc, sizeof(sim));
        sim.killed = 0;
        sim.in[0x7cul / 4ul] = as_bits(1.0f);
        for (c = 0ul; c < 128ul; ++c) {
            sim.c[c] = as_bits((float)(c * 7ul % 64ul) * 0.03125f);
        }
        drawn = MIXED_TEMPS + mixed_pick(MIXED_STEPS - MIXED_TEMPS);
        for (step = 0ul; step < MIXED_STEPS; ++step) {
            if (step == drawn) {
                from = mixed_pick(MIXED_TEMPS);
                swizzle = mixed_pick(256ul);
                put(OP(V9X_SM_OP_MOV, 2ul));
                put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
                put(SRC(V9X_SM_FILE_TEMP, from, swizzle));
                for (c = 0ul; c < 4ul; ++c) {
                    colour[c] = temp[from][(swizzle >> (2ul * c)) & 3ul];
                }
                continue;
            }
            to = step < MIXED_TEMPS ? step : mixed_pick(MIXED_TEMPS);
            from = mixed_pick(MIXED_TEMPS);
            other = mixed_pick(MIXED_TEMPS);
            swizzle = mixed_pick(256ul);
            switch (step < MIXED_TEMPS ? 0ul : mixed_pick(4ul)) {
            case 0ul:
                put(OP(V9X_SM_OP_MOV, 2ul));
                put(DST(V9X_SM_FILE_TEMP, to, 15ul));
                put(SRC(V9X_SM_FILE_CONST, step, swizzle));
                for (c = 0ul; c < 4ul; ++c) {
                    memcpy(&next[c], &sim.c[step * 4ul +
                                            ((swizzle >> (2ul * c)) & 3ul)],
                           sizeof(next[c]));
                }
                break;
            case 1ul:
                put(OP(V9X_SM_OP_TEX, 3ul));
                put(DST(V9X_SM_FILE_TEMP, to, 15ul));
                put(SRC(V9X_SM_FILE_TEMP, from, XYZW));
                put(SRC(V9X_SM_FILE_SAMPLER, 0ul, XYZW));
                mixed_texel(0ul, 0ul, 0ul, temp[from], next);
                break;
            default:
                put(OP(V9X_SM_OP_ADD, 3ul));
                put(DST(V9X_SM_FILE_TEMP, to, 15ul));
                put(SRC(V9X_SM_FILE_TEMP, from, swizzle));
                put(SRC(V9X_SM_FILE_TEMP, other, XYZW) | 0x01000000ul);
                for (c = 0ul; c < 4ul; ++c) {
                    next[c] = temp[from][(swizzle >> (2ul * c)) & 3ul] -
                              temp[other][c];
                }
                break;
            }
            memcpy(temp[to], next, sizeof(next));
        }
        /* The depth wants a channel of each. */
        put(OP(V9X_SM_OP_ADD, 3ul));
        put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_TEMP, 0ul, 0x1bul));
        put(SRC(V9X_SM_FILE_TEMP, 1ul, XYZW));
        put(OP(V9X_SM_OP_ADD, 3ul));
        put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_TEMP, 0ul, 0x1bul));
        put(SRC(V9X_SM_FILE_TEMP, 2ul, XYZW));
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_DEPTHOUT, 0ul, 1ul));
        put(SRC(V9X_SM_FILE_TEMP, 0ul, 0ul));
        put(END);
        next[0] = held(temp[0][0] + temp[1][3] + temp[2][0]);
        CHECK(parse(&program));
        status = v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program,
                                      &desc, &built);
        if (status != V9X_STATUS_OK) {
#ifndef GF108_TIGHT
            ++wrong;
#endif
            continue;
        }
        ++fits;
        if (!ga102_sim_run(&sim, program_words + V9X_GA102_SPH_WORDS,
                           built.words - V9X_GA102_SPH_WORDS, mixed_texel) ||
            !near_to(ga102_sim_reg(&sim, DEPTH_REG), next[0], 0.001f)) {
            ++wrong;
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            if (!near_to(ga102_sim_reg(&sim, c), colour[c], 0.001f)) {
                ++wrong;
                break;
            }
        }
    }
    printf("INFO gf108_ps20 mixed: %lu of %lu fit, %lu wrong\n",
           (unsigned long)fits, MIXED_PROGRAMS, (unsigned long)wrong);
    CHECK(wrong == 0ul && fits > MIXED_PROGRAMS / 10ul);
}
#endif

#ifndef GF108_TIGHT
/* The longest a 2.0 program gets: 32 biased cube lookups and 64 arithmetic
 * slots of what takes the most instructions, each result clamped apart. It
 * must fit what the HAL sets aside, with fog and twelve temporaries. */
#ifdef V9X_GA102_AS_GF108
/* What nothing reads is left out there: each reads the one before, and the
 * colour the last. Instructions are shorter too. */
#define LONGEST_READS 11ul
#define LONGEST_LAST  2ul
#define LONGEST_LEAST 1500ul
#else
#define LONGEST_READS 0ul
#define LONGEST_LAST  0ul
#define LONGEST_LEAST 4096ul
#endif
static void longest(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 1ul, 0ul, 0ul,
                                                     0ul };
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    v9x_u32 i;

    declare(16ul, 3ul);
    for (i = 0ul; i < 32ul; ++i) {
        put(OP(V9X_SM_OP_TEX, 3ul) | (2ul << 16));
        put(DST(V9X_SM_FILE_TEMP, i % 12ul, 15ul) | 0x00100000ul);
        put(SRC(V9X_SM_FILE_TEXTURE, i % 8ul, XYZW));
        put(SRC(V9X_SM_FILE_SAMPLER, i % 16ul, XYZW));
    }
    for (i = 0ul; i < 63ul; ++i) {
        /* cmp_sat r, -c, -c, -c, each channel of the one before. */
        put(OP(V9X_SM_OP_CMP, 4ul));
        put(DST(V9X_SM_FILE_TEMP, i % 12ul, 15ul) | 0x00100000ul);
        put(SRC(V9X_SM_FILE_CONST, i % 32ul, 0x93ul) | 0x01000000ul);
        put(SRC(V9X_SM_FILE_CONST, (i + 1ul) % 32ul, 0x93ul) | 0x01000000ul);
        put(SRC(V9X_SM_FILE_TEMP, (i + LONGEST_READS) % 12ul, 0x93ul) |
            0x01000000ul);
    }
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, LONGEST_LAST, XYZW));
    put(END);
    CHECK(parse(&program));
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_OK);
    printf("INFO ga102_ps20: the longest 2.0 program is %lu words of %lu\n",
           (unsigned long)built.words, (unsigned long)PROGRAM_WORDS);
    CHECK(built.words > LONGEST_LEAST && built.words <= PROGRAM_WORDS);
    CHECK(ga102_sh_hazard(program_words + V9X_GA102_SPH_WORDS,
                          built.words - V9X_GA102_SPH_WORDS) == 0ul);
    /* A word less is no room. */
    CHECK(v9x_ga102_ps20_build(program_words, built.words - 1ul, &program,
                               &desc, &built) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* Which samplers the HAL must bind, and of what kind. */
static void samplers(void)
{
    struct v9x_ga102_ps20_samplers found;
    V9X_SM_PROGRAM program;
    v9x_u32 i;

    declare(3ul, 2ul);
    /* s5 a cube, s6 a volume, s7 declared and not read. */
    for (i = 5ul; i < 8ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul | ((i == 6ul ? 4ul : 3ul) << 27));
        put(DST(V9X_SM_FILE_SAMPLER, i, 15ul));
    }
    for (i = 0ul; i < 3ul; ++i) {
        put(OP(V9X_SM_OP_TEX, 3ul));
        put(DST(V9X_SM_FILE_TEMP, i, 15ul));
        put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
        put(SRC(V9X_SM_FILE_SAMPLER, i == 0ul ? 1ul : 4ul + i, XYZW));
    }
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(END);
    CHECK(parse(&program));
    v9x_ga102_ps20_scan(&program, &found);
    CHECK(found.used == 0x62ul && found.cube == 0x20ul &&
          found.volume == 0x40ul);
    CHECK(found.words == V9X_GA102_PS20_C_WORDS &&
          found.handle == V9X_GA102_PS20_C_HANDLE &&
          found.fog == V9X_GA102_PS20_C_FOG);
}

/* 3.0's constants: as many as the program reads, a matrix's rows with them;
 * the turns held to what Direct3D allows, aL's start and step as they are,
 * and booleans 1 or 0. */
static void constants30(void)
{
    static v9x_u32 table[V9X_GA102_PS20_C_MOST];
    static float c[1][4];
    static v9x_s32 ints[16][4];
    static v9x_u32 bools[16];
    struct v9x_ga102_ps20_samplers found;
    V9X_SM_PROGRAM program;
    const v9x_u32 *at;

    used = 0ul;
    put(0xffff0300ul);
    put(OP(V9X_SM_OP_M4X4, 3ul));
    put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_CONST, 9ul, XYZW));
    put(SRC(V9X_SM_FILE_CONST, 200ul, XYZW));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(END);
    CHECK(parse(&program));
    v9x_ga102_ps20_scan(&program, &found);
    CHECK(found.words == V9X_GA102_PS30_C_CONST + 204ul * 4ul &&
          (found.words & 3ul) == 0ul);
    c[0][2] = 5.0f;
    ints[0][0] = 300l;
    ints[0][1] = -5l;
    ints[0][2] = 7l;
    ints[15][0] = -1l;
    bools[1] = 0x80ul;
    memset(table, 0xcc, sizeof(table));
    v9x_ga102_ps20_constants(&program, &found, (const float (*)[4])c, 1ul, 0,
                             (const v9x_s32 (*)[4])ints, bools, table);
    at = table + V9X_GA102_PS30_C_INT;
    CHECK(at[0] == as_bits(255.0f) && at[1] == as_bits(-5.0f) &&
          at[2] == as_bits(7.0f) && at[60] == 0ul);
    at = table + V9X_GA102_PS30_C_BOOL;
    CHECK(at[0] == 0ul && at[1] == as_bits(1.0f));
    at = table + V9X_GA102_PS30_C_CONST;
    CHECK(at[2] == as_bits(5.0f) && at[815] == 0ul && at[816] == 0xccccccccul);
}

/* A 3.0 program of 512 slots, all in a branch: op_sat of negated and swizzled
 * constants and temporaries. mad fits what the HAL sets aside. cmp, which
 * takes the most, does not and is refused: no program is known to be like
 * that. */
static void longest30(v9x_u32 op, v9x_status want)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 1ul, 0ul, 0ul,
                                                     0ul };
    static v9x_u32 long_token[4096];
    static V9X_SM_INST long_parsed[640];
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    v9x_u32 where;
    v9x_u32 n = 0ul;
    v9x_u32 i;

    long_token[n++] = 0xffff0300ul;
    long_token[n++] = OP(V9X_SM_OP_IF, 1ul);
    long_token[n++] = SRC(V9X_SM_FILE_CONSTBOOL, 0ul, XYZW);
    for (i = 0ul; i < 507ul; ++i) {
        long_token[n++] = OP(op, 4ul);
        long_token[n++] = DST(V9X_SM_FILE_TEMP, i % 32ul, 15ul) |
                          0x00100000ul;
        long_token[n++] = SRC(V9X_SM_FILE_CONST, i % 224ul, 0x93ul) |
                          0x01000000ul;
        long_token[n++] = SRC(V9X_SM_FILE_CONST, (i + 1ul) % 224ul, 0x93ul) |
                          0x01000000ul;
        long_token[n++] = SRC(V9X_SM_FILE_TEMP, i % 32ul, 0x93ul) |
                          0x01000000ul;
    }
    long_token[n++] = OP(V9X_SM_OP_ENDIF, 0ul);
    long_token[n++] = OP(V9X_SM_OP_MOV, 2ul);
    long_token[n++] = DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul);
    long_token[n++] = SRC(V9X_SM_FILE_TEMP, 0ul, XYZW);
    long_token[n++] = END;
    memset(&program, 0, sizeof(program));
    program.inst = long_parsed;
    program.room = sizeof(long_parsed) / sizeof(long_parsed[0]);
    CHECK(v9x_sm_parse(long_token, n, &program, &where) == V9X_SM_OK);
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == want);
    if (want != V9X_STATUS_OK) {
        return;
    }
    printf("INFO ga102_ps20: the longest 3.0 program is %lu words of %lu, "
           "%lu registers\n", (unsigned long)built.words,
           (unsigned long)PROGRAM_WORDS, (unsigned long)built.registers);
    CHECK(ga102_sh_hazard(program_words + V9X_GA102_SPH_WORDS,
                          built.words - V9X_GA102_SPH_WORDS) == 0ul);
}

/* sincos of a constant, whose move to a register once came between an
 * immediate and the instruction it was for: the program was refused. */
static void constant_angle(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 0ul, 0ul, 0ul,
                                                     0ul };
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;

    declare(0ul, 2ul);
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_CONST, 0ul, XYZW));
    put(OP(V9X_SM_OP_SINCOS, 4ul));
    put(DST(V9X_SM_FILE_TEMP, 0ul, 3ul));
    put(SRC(V9X_SM_FILE_CONST, 1ul, 0ul));
    put(SRC(V9X_SM_FILE_CONST, 2ul, XYZW));
    put(SRC(V9X_SM_FILE_CONST, 3ul, XYZW));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(END);
    CHECK(parse(&program));
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_OK);
}

/* An undeclared sampler, and a register a program may not name. */
static void refusals(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 0ul, 0ul, 0ul,
                                                     0ul };
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;

    declare(1ul, 2ul);
    put(OP(V9X_SM_OP_TEX, 3ul));
    put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 0ul, XYZW));
    put(SRC(V9X_SM_FILE_SAMPLER, 1ul, XYZW));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(END);
    CHECK(parse(&program));
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_UNSUPPORTED);
    /* 2.x, whose limits are others. */
    program.minor = 1ul;
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_UNSUPPORTED);
}

/* What 3.0 has and the translator does not take: v0[aL] outside a loop, oC1,
 * texldd on a cube, and an input the vertex does not carry. */
static void refusals30(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 0ul, 0ul, 0ul,
                                                     0ul };
    static const v9x_u32 body[4][6] = {
        { OP(V9X_SM_OP_MOV, 3ul), DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW) | 0x00002000ul,
          SRC(V9X_SM_FILE_LOOP, 0ul, XYZW), 0ul, 0ul },
        { OP(V9X_SM_OP_MOV, 2ul), DST(V9X_SM_FILE_COLOROUT, 1ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW), 0ul, 0ul, 0ul },
        { OP(V9X_SM_OP_TEXLDD, 5ul), DST(V9X_SM_FILE_TEMP, 0ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW),
          SRC(V9X_SM_FILE_SAMPLER, 0ul, XYZW),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW),
          SRC(V9X_SM_FILE_INPUT, 0ul, XYZW) },
        { OP(V9X_SM_OP_MOV, 2ul), DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul),
          SRC(V9X_SM_FILE_INPUT, 1ul, XYZW), 0ul, 0ul, 0ul }
    };
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    v9x_u32 n;
    v9x_u32 i;

    for (n = 0ul; n < 4ul; ++n) {
        used = 0ul;
        put(0xffff0300ul);
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000005ul);
        put(DST(V9X_SM_FILE_INPUT, 0ul, 15ul));
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000003ul);                      /* NORMAL */
        put(DST(V9X_SM_FILE_INPUT, 1ul, 15ul));
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x98000000ul);                      /* s0 a cube */
        put(DST(V9X_SM_FILE_SAMPLER, 0ul, 15ul));
        for (i = 0ul; i <= ((body[n][0] >> 24) & 15ul); ++i) {
            put(body[n][i]);
        }
        put(OP(V9X_SM_OP_MOV, 2ul));
        put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_INPUT, 0ul, XYZW));
        put(END);
        CHECK(parse(&program));
        CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program,
                                   &desc, &built) == V9X_STATUS_UNSUPPORTED);
    }
}

#ifdef V9X_GA102_AS_GF108
/*
 * As many values alive at once as 2.0 has room for: all twelve temporaries
 * from ten inputs and eight constants, then fetched into one by one by
 * coordinates that are each other's, biased and through a cube, while the
 * rest wait; then all added up. With fog, a kill and a depth. Held to sums
 * done here, in the model.
 */
#define FULLEST_TEMPS 12ul

static void fullest_texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                          const float *coords, float rgba[4])
{
    v9x_u32 c;

    (void)handle;
    (void)shape;
    (void)lod;
    for (c = 0ul; c < 4ul; ++c) {
        rgba[c] = coords[0] * 0.5f + coords[1] * 0.25f + (float)c;
    }
}

static void fullest(void)
{
    static const struct v9x_ga102_ps20_desc desc = { 0ul, 0ul, 0ul, 0ul,
                                                     0ul };
    static struct ga102_sim sim;
    struct v9x_ga102_program built;
    V9X_SM_PROGRAM program;
    float temp[FULLEST_TEMPS][4];
    float texel[4];
    float want;
    v9x_u32 i;
    v9x_u32 c;

    declare(1ul, 2ul);
    for (i = 0ul; i < 2ul; ++i) {
        put(OP(V9X_SM_OP_DCL, 2ul));
        put(0x80000000ul);
        put(DST(V9X_SM_FILE_INPUT, i, 15ul));
    }
    for (i = 0ul; i < FULLEST_TEMPS; ++i) {
        put(OP(V9X_SM_OP_ADD, 3ul));
        put(DST(V9X_SM_FILE_TEMP, i, 15ul));
        put(i < 2ul ? SRC(V9X_SM_FILE_INPUT, i, XYZW)
                    : SRC(V9X_SM_FILE_TEXTURE, (i - 2ul) % 8ul, XYZW));
        put(SRC(V9X_SM_FILE_CONST, i, XYZW));
    }
    for (i = 0ul; i < FULLEST_TEMPS; ++i) {
        put(OP(V9X_SM_OP_TEX, 3ul));
        put(DST(V9X_SM_FILE_TEMP, i, 15ul));
        put(SRC(V9X_SM_FILE_TEMP, (i + 5ul) % FULLEST_TEMPS, 0xe1ul));
        put(SRC(V9X_SM_FILE_SAMPLER, 0ul, XYZW));
    }
    for (i = 1ul; i < FULLEST_TEMPS; ++i) {
        put(OP(V9X_SM_OP_ADD, 3ul));
        put(DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
        put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
        put(SRC(V9X_SM_FILE_TEMP, i, XYZW));
    }
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_DEPTHOUT, 0ul, 1ul));
    put(SRC(V9X_SM_FILE_TEXTURE, 7ul, 0ul));
    put(END);
    CHECK(parse(&program));
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_OK);
    printf("INFO gf108_ps20: twelve temporaries alive take %lu registers\n",
           (unsigned long)built.registers);
    CHECK(built.registers <= 63ul);

    memset(&sim, 0xcc, sizeof(sim));
    sim.killed = 0;
    sim.in[0x7cul / 4ul] = as_bits(1.0f);
    for (i = 0ul; i < V9X_GA102_PS20_INPUTS; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            sim.in[V9X_GA102_ATTR_GENERIC(i) / 4ul + c] =
                as_bits((float)(i * 4ul + c) * 0.0625f);
        }
    }
    for (i = 0ul; i < 32ul; ++i) {
        for (c = 0ul; c < 4ul; ++c) {
            sim.c[i * 4ul + c] = as_bits((float)(i + c * 3ul) * 0.125f);
        }
    }
    for (i = 0ul; i < FULLEST_TEMPS; ++i) {
        v9x_u32 input = i < 2ul ? i : 2ul + (i - 2ul) % 8ul;

        for (c = 0ul; c < 4ul; ++c) {
            temp[i][c] = (float)(input * 4ul + c) * 0.0625f +
                         (float)(i + c * 3ul) * 0.125f;
        }
    }
    for (i = 0ul; i < FULLEST_TEMPS; ++i) {
        float coords[2];

        coords[0] = temp[(i + 5ul) % FULLEST_TEMPS][1];
        coords[1] = temp[(i + 5ul) % FULLEST_TEMPS][0];
        fullest_texel(0ul, 0ul, 0ul, coords, texel);
        memcpy(temp[i], texel, sizeof(texel));
    }
    CHECK(ga102_sim_run(&sim, program_words + V9X_GA102_SPH_WORDS,
                        built.words - V9X_GA102_SPH_WORDS, fullest_texel));
    for (c = 0ul; c < 4ul; ++c) {
        want = 0.0f;
        for (i = 0ul; i < FULLEST_TEMPS; ++i) {
            want += temp[i][c];
        }
        CHECK(near_to(ga102_sim_reg(&sim, c), want, 0.001f));
    }
    CHECK(near_to(ga102_sim_reg(&sim, DEPTH_REG), 1.0f, 0.001f));
}
#endif

#endif

/* After test_vi_ps20.c's and test_ts_ps20.c's, whose shaders are most of
 * this. */
unsigned int v9x_run_ga102_ps20_tests(void)
{
    failures = 0u;
#ifdef GF108_TIGHT
    printf("INFO gf108_tight: %lu programs, %lu do not fit 11 registers\n",
           (unsigned long)programs, (unsigned long)too_tight);
    CHECK(programs > 2500ul && too_tight > 0ul);
    mixed();
    CHECK(most_registers <= 63ul);
#else
    constant_angle();
    longest();
    samplers();
    constants30();
#ifdef V9X_GA102_AS_GF108
    fullest();
    mixed();
    longest30(V9X_SM_OP_MAD, V9X_STATUS_UNSUPPORTED);
#else
    longest30(V9X_SM_OP_MAD, V9X_STATUS_OK);
    longest30(V9X_SM_OP_CMP, V9X_STATUS_INSUFFICIENT_MEMORY);
#endif
    refusals();
    refusals30();
    printf("INFO ga102_ps20: %lu programs, %lu refused; at most %lu words, "
           "%lu registers\n", (unsigned long)programs,
           (unsigned long)refused, (unsigned long)most_words,
           (unsigned long)most_registers);
#ifdef V9X_GA102_AS_GF108
    CHECK(programs > 3300ul);
    CHECK(most_registers <= 63ul);
#else
    CHECK(programs > 4500ul);
    CHECK(most_registers <= 255ul);
#endif
#endif
    return failures;
}
