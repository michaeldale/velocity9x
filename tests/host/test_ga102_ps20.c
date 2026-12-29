/*
 * The GA102 pixel shader 2.0 and 1.x programs (src\chipsets\nvidia\ga102\
 * ga102_ps20.c), each run in a host model of the instructions the encoder
 * emits (ga102_sh_sim.c) and held to the reference interpreter
 * (d3d_shader9_ref.c): oC0 and the depth within the case's tolerance, the
 * same pixels killed, and every lookup with the coordinates and bias the
 * interpreter gave its own, since the texels are made of them. Each is also
 * held to the chip's scheduling rules and to its header.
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
#define PROGRAM_WORDS 16384ul
/* 1 over w: a power of two, so that the division back is exact. */
#define WEIGHT     0.5f
#define DEPTH_REG  5ul

static v9x_u32 program_words[PROGRAM_WORDS];
static struct ga102_sim sim;

static v9x_u32 programs;
static v9x_u32 refused;
static v9x_u32 most_words;
static v9x_u32 most_registers;

/* The case being run, for the model's sampler. */
static const struct v9x_ts_ps20_case *sampled_with;
static v9x_u32 sampled_kind[V9X_GA102_PS20_SAMPLERS];
static const char *sampler_wrong;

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
    v9x_u32 n = handle - V9X_GA102_PS20_C_HANDLE;
    v9x_u32 want;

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
    if (lod != V9X_GA102_SH_LOD_AUTO && lod != V9X_GA102_SH_LOD_BIAS) {
        sampler_wrong = "a level 2.0 does not ask for";
    }
    if ((sampled_with->unbound & (1ul << n)) != 0ul) {
        sampler_wrong = "a lookup of no texture";
    }
    sampled_with->texel(n, shape == V9X_GA102_SH_TEX_2D ? 2ul : 3ul, coords,
                        coords[3], rgba);
}

static int taken(const V9X_SM_PROGRAM *program)
{
    v9x_u32 i;

    if (program->major == 1ul && program->minor >= 1ul) {
        return 1;
    }
    if (program->pixel == 0ul || program->major != 2ul ||
        program->minor != 0ul) {
        return 0;
    }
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
 * other; and says whether it discards and writes a depth. */
static const char *header_wrong(int kills, int depth)
{
    v9x_u32 at;
    v9x_u32 code;

    for (at = 0x80ul / 4ul; at < 0x130ul / 4ul; ++at) {
        code = (program_words[6ul + (at - 0x20ul) / 16ul] >>
                (((at - 0x20ul) % 16ul) * 2ul)) & 3ul;
        if (code != (sim.in_read[at] != 0ul ? 2ul : 0ul)) {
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

static unsigned int check_lane(const char *name, const V9X_SM_QUAD *quad,
                               const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with,
                               const v9x_u32 *constants, v9x_u32 lane,
                               v9x_u32 words, int kills, int depth)
{
    const char *wrong;
    v9x_u32 a;
    v9x_u32 c;
    float value;
    float want;

    memset(&sim, 0xcc, sizeof(sim));    /* registers start as garbage */
    sim.killed = 0;
    memset(sim.pred, 0, sizeof(sim.pred));
    memset(sim.in_read, 0, sizeof(sim.in_read));
    memcpy(sim.c, constants, V9X_GA102_PS20_C_WORDS * 4ul);
    sim.in[0x7cul / 4ul] = as_bits(WEIGHT);
    for (a = 0ul; a < V9X_GA102_PS20_INPUTS; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            value = a < V9X_GA102_PS20_IN_TEXTURE ? quad->v[lane][a][c] :
                    a < V9X_GA102_PS20_IN_FOG ?
                        quad->t[lane][a - V9X_GA102_PS20_IN_TEXTURE][c] :
                        with->fog_factor[lane];
            sim.in[V9X_GA102_ATTR_GENERIC(a) / 4ul + c] =
                as_bits(value * WEIGHT);
        }
    }
    sampler_wrong = 0;
    if (!ga102_sim_run(&sim, program_words + V9X_GA102_SPH_WORDS,
                       words - V9X_GA102_SPH_WORDS, sim_texel)) {
        printf("FAIL ga102_ps20 %s: the model stopped at instruction %lu "
               "(%s)\n", name, (unsigned long)sim.error_at, sim.error);
        return 1u;
    }
    wrong = sampler_wrong != 0 ? sampler_wrong : header_wrong(kills, depth);
    if (wrong != 0) {
        printf("FAIL ga102_ps20 %s: %s\n", name, wrong);
        return 1u;
    }
    if ((sim.killed != 0) != (((result->killed >> lane) & 1ul) != 0ul)) {
        printf("FAIL ga102_ps20 %s: pixel %lu killed %d\n", name,
               (unsigned long)lane, sim.killed);
        return 1u;
    }
    if (sim.killed) {
        return 0u;
    }
    if (((result->depth_written >> lane) & 1ul) != 0ul &&
        !near_to(ga102_sim_reg(&sim, DEPTH_REG), held(result->depth[lane]),
                 with->tolerance)) {
        printf("FAIL ga102_ps20 %s: pixel %lu depth %g, interpreter %g\n",
               name, (unsigned long)lane,
               (double)ga102_sim_reg(&sim, DEPTH_REG),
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
        if (!near_to(ga102_sim_reg(&sim, c), want, with->tolerance)) {
            printf("FAIL ga102_ps20 %s: pixel %lu channel %lu: program %g, "
                   "interpreter %g\n", name, (unsigned long)lane,
                   (unsigned long)c, (double)ga102_sim_reg(&sim, c),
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
    static v9x_u32 table[V9X_GA102_PS20_C_WORDS];
    struct v9x_ga102_ps20_desc desc;
    struct v9x_ga102_program built;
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

    v9x_ga102_ps20_constants(program, constants->c, constants->c_count,
                             constants->stages, table);
    for (i = 0ul; i < 3ul && with->fog != 0ul; ++i) {
        table[V9X_GA102_PS20_C_FOG + i] = as_bits(with->fog_rgb[i]);
    }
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
        kills = kills || inst->op == V9X_SM_OP_TEXKILL;
        depth = depth || inst->op == V9X_SM_OP_TEXDEPTH ||
                inst->op == V9X_SM_OP_TEXM3X2DEPTH ||
                ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
                 inst->dst.file == V9X_SM_FILE_DEPTHOUT);
    }
    sampled_with = with;
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if (check_lane(name, quad, result, with, table, lane, built.words,
                       kills, depth) != 0u) {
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

/* The longest a 2.0 program gets: 32 biased cube lookups and 64 arithmetic
 * slots of what takes the most instructions, each result clamped apart. It
 * must fit what the HAL sets aside, with fog and twelve temporaries. */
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
        put(SRC(V9X_SM_FILE_TEMP, i % 12ul, 0x93ul) | 0x01000000ul);
    }
    put(OP(V9X_SM_OP_MOV, 2ul));
    put(DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(SRC(V9X_SM_FILE_TEMP, 0ul, XYZW));
    put(END);
    CHECK(parse(&program));
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_OK);
    printf("INFO ga102_ps20: the longest program is %lu words of %lu\n",
           (unsigned long)built.words, (unsigned long)PROGRAM_WORDS);
    CHECK(built.words > 4096ul && built.words <= PROGRAM_WORDS);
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
    program.major = 3ul;
    CHECK(v9x_ga102_ps20_build(program_words, PROGRAM_WORDS, &program, &desc,
                               &built) == V9X_STATUS_UNSUPPORTED);
}

/* After test_vi_ps20.c's and test_ts_ps20.c's, whose shaders are most of
 * this. */
unsigned int v9x_run_ga102_ps20_tests(void)
{
    failures = 0u;
    longest();
    samplers();
    refusals();
    printf("INFO ga102_ps20: %lu programs, %lu refused; at most %lu words, "
           "%lu registers\n", (unsigned long)programs,
           (unsigned long)refused, (unsigned long)most_words,
           (unsigned long)most_registers);
    CHECK(programs > 3000ul && refused > 10ul);
    CHECK(most_registers <= 255ul);
    return failures;
}
